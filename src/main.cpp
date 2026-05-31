#include "AudioFileSourcePROGMEM.h"
#include "AudioGeneratorWAV.h"
#include "AudioOutputI2S.h"
#include "sounds.h"
#include <Arduino.h>
#include <FastLED.h>
#include <TickTwo.h>

#define COLOR_ORDER GRB // Standard color sequence for most WS2812B strips

// --- HARDWARE CONFIGURATION (ESP32 SPECIFIC) ---
const byte DATA_PIN = 13;
const byte RED_PIN = 5;
const byte GREEN_PIN = 18;
const byte BLUE_PIN = 19;
const byte NUM_LEDS = 20;

// Define I2S pins for MAX98357A
const byte I2S_LRCK = 25;
const byte I2S_BCLK = 26;
const byte I2S_DOUT = 33;

// --- DATA STRUCTURES ---
struct object {
  int position;
  CRGB color;
  bool active; // Used to track if the object should be processed/drawn
};

// --- GAME OBJECTS ---
const byte NUM_TARGETS = 4;
const byte NUM_BULLETS = 3;
volatile bool redTriggered = false;
volatile bool greenTriggered = false;
volatile bool blueTriggered = false;
byte health = 5;
int score = 0;

// --- VARIABLE DEBOUNCE CONFIGURATION ---
const unsigned long DEBOUNCE_DELAY_US = 500000;
volatile unsigned long lastRedTime =
    0; // Tracks last valid trigger time for Red
volatile unsigned long lastGreenTime =
    0; // Tracks last valid trigger time for Green
volatile unsigned long lastBlueTime =
    0; // Tracks last valid trigger time for Blue

// Targets are staggered so they "enter" the 0-19 strip range one by one
object targets[] = {{20, CRGB::Red, true},
                    {22, CRGB::Red, true},
                    {24, CRGB::Red, true},
                    {26, CRGB::Red, true}};

// Bullets are initialized as inactive and black
object bullets[] = {
    {0, CRGB::Black, false}, {0, CRGB::Black, false}, {0, CRGB::Black, false}};

CRGB leds[NUM_LEDS]; // The memory buffer for the physical LEDs

// --- NEW: UNIVERSAL AUDIO REQUEST STRUCTURE ---
struct AudioRequest {
  const unsigned char *sampleArray; // Pointer to any sound PROGMEM array
  uint32_t sampleLength;            // Size of that array
  volatile bool pending;            // Flag indicating a new sound needs to play
};

// Global instance of our audio tracking structure
volatile AudioRequest nextAudio = {nullptr, 0, false};

// --- AUDIO OBJECT POINTERS ---
AudioGeneratorWAV *wav = nullptr;
AudioFileSourcePROGMEM *file = nullptr;
AudioOutputI2S *out = nullptr;

TaskHandle_t AudioTask;
volatile bool audioTriggered = false;

// Spinlock to guarantee Core 0 and Core 1 never touch audio memory at the same
// time
portMUX_TYPE audioMux = portMUX_INITIALIZER_UNLOCKED;

// --- FUNCTION PROTOTYPES ---
void updateTarget();
void updateBullet();
void updateLeds();
void IRAM_ATTR triggerRed();   // Added IRAM_ATTR attribute
void IRAM_ATTR triggerGreen(); // Added IRAM_ATTR attribute
void IRAM_ATTR triggerBlue();  // Added IRAM_ATTR attribute
void fire(CRGB color);
void generateTarget();
CRGB randomTargetColor();
void AudioLoopTask(void *pvParameters);
void playSound(const unsigned char *soundArray,
               uint32_t soundLen); // Universal trigger function

// --- TIMING ENGINE (TickTwo) ---
TickTwo targetTicker(updateTarget, 400, 0, MILLIS);
TickTwo bulletTicker(updateBullet, 50, 0, MILLIS);
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);
TickTwo targetGeneratorTicker(generateTarget, 1000, 0, MILLIS);

void setup() {
  Serial.begin(115200); // Upgraded baud rate for ESP32
  delay(500);

  // Configure buttons with internal pullup; triggers ISR when pressed
  // Note: INPUT_PULLUP is usually safer for buttons wired directly to GND
  pinMode(RED_PIN, INPUT_PULLUP);
  pinMode(GREEN_PIN, INPUT_PULLUP);
  pinMode(BLUE_PIN, INPUT_PULLUP);

  // ESP32 maps interrupts directly to GPIO pins without digitalPinToInterrupt
  // Changed to FALLING assuming buttons connect pin to GND when pressed
  attachInterrupt(RED_PIN, triggerRed, FALLING);
  attachInterrupt(GREEN_PIN, triggerGreen, FALLING);
  attachInterrupt(BLUE_PIN, triggerBlue, FALLING);

  // Initialize FastLED library
  FastLED.addLeds<NEOPIXEL, DATA_PIN>(leds, NUM_LEDS);
  FastLED.setBrightness(64);

  // Start all asynchronous timers
  targetTicker.start();
  bulletTicker.start();
  ledTicker.start();
  targetGeneratorTicker.start();

  for (int i = 0; i < NUM_TARGETS; i++) {
    targets[i].color = randomTargetColor();
  }
  // FIXED: Build the audio pipeline once at startup. No runtime heap
  // modifications!
  out = new AudioOutputI2S();
  out->SetPinout(I2S_BCLK, I2S_LRCK, I2S_DOUT);

  file = new AudioFileSourcePROGMEM(nullptr, 0);
  wav = new AudioGeneratorWAV();

  // Pin the loop background engine to Core 0
  xTaskCreatePinnedToCore(AudioLoopTask, "AudioTask", 4096, NULL, 3, &AudioTask,
                          0);

  Serial.println(
      "System initialized safely. Static memory architecture active.");
  playSound(startSound, startSoundLen);
}

void loop() {
  // Update tickers
  targetTicker.update();
  bulletTicker.update();
  ledTicker.update();
  targetGeneratorTicker.update();

  if (redTriggered)
    fire(CRGB::Red);
  if (greenTriggered)
    fire(CRGB::Green);
  if (blueTriggered)
    fire(CRGB::Blue);
}

// --- UNIVERSAL TRIGGER FUNCTION (Call this anywhere on Core 1) ---
void playSound(const unsigned char *soundArray, uint32_t soundLen) {
  portENTER_CRITICAL(&audioMux);
  nextAudio.sampleArray = soundArray;
  nextAudio.sampleLength = soundLen;
  nextAudio.pending = true;
  portEXIT_CRITICAL(&audioMux);
}

// --- CORE 0 BACKEND ENGINE (Generalized) ---
void AudioLoopTask(void *pvParameters) {
  // Local copies to handle playback safely on Core 0
  const unsigned char *currentTrack = nullptr;
  uint32_t currentLen = 0;

  for (;;) {
    bool localTrigger = false;

    // Critical section only to read and copy shared structure pointers
    portENTER_CRITICAL(&audioMux);
    if (nextAudio.pending) {
      currentTrack = nextAudio.sampleArray;
      currentLen = nextAudio.sampleLength;
      nextAudio.pending = false; // Reset request flag
      localTrigger = true;
    }
    portEXIT_CRITICAL(&audioMux);

    if (localTrigger && currentTrack != nullptr) {
      if (wav->isRunning()) {
        wav->stop();
      }
      file->close();

      // Open the dynamic tracking array passed from Core 1
      file->open(currentTrack, currentLen);
      wav->begin(file, out);
    }

    bool running = false;
    portENTER_CRITICAL(&audioMux);
    running = wav->isRunning();
    portEXIT_CRITICAL(&audioMux);

    if (running) {
      if (!wav->loop()) {
        wav->stop();
      }
    } else {
      vTaskDelay(2 / portTICK_PERIOD_MS);
    }
  }
}

// LOGIC: Move targets from right to left
void updateTarget() {
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active == true) {
      if (targets[i].position > 0)
        targets[i].position--; // Move left
      else {
        targets[i].active = false;
      }
    }
  }
}

// LOGIC: Move active bullets from left to right
void updateBullet() {
  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active == true && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS) {

      if (leds[bullets[i].position] != CRGB::Black) {
        for (int j = 0; j < NUM_TARGETS; j++) {
          if (targets[j].position == bullets[i].position ||
              targets[j].position == bullets[i].position - 1) {
            if (targets[j].color == bullets[i].color) {
              targets[j].active = false;
              targets[j].color = CRGB::Black;
              targets[j].position = NUM_LEDS;
              bullets[i].position = 0;
              bullets[i].active = false;
            } else {
              bullets[i].position = 0;
              bullets[i].active = false;
            }
          }
        }
      }
      bullets[i].position++; // Move
    } else {
      bullets[i].active = false;
    }
  }
}

void updateLeds() {
  FastLED.clear();

  // 1. DRAW TARGETS
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active && targets[i].position > 0 &&
        targets[i].position < NUM_LEDS)
      leds[targets[i].position] = targets[i].color;
  }

  // 2. DRAW BULLETS
  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS) {
      leds[bullets[i].position] = bullets[i].color;
    }
  }

  // PLAYER INDICATOR
  leds[0] = CRGB::White;

  FastLED.show();
}

// --- DEBOUNCED INTERRUPT SERVICE ROUTINES (WITH IRAM_ATTR) ---
void IRAM_ATTR triggerRed() {
  unsigned long currentTime = esp_timer_get_time();
  if (currentTime - lastRedTime > DEBOUNCE_DELAY_US) {
    redTriggered = true;
    lastRedTime = currentTime;
  }
}

void IRAM_ATTR triggerGreen() {
  unsigned long currentTime = esp_timer_get_time();
  if (currentTime - lastGreenTime > DEBOUNCE_DELAY_US) {
    greenTriggered = true;
    lastGreenTime = currentTime;
  }
}

void IRAM_ATTR triggerBlue() {
  unsigned long currentTime = esp_timer_get_time();
  if (currentTime - lastBlueTime > DEBOUNCE_DELAY_US) {
    blueTriggered = true;
    lastBlueTime = currentTime;
  }
}

void fire(CRGB color) {
  int i = 0;
  bool found = false;

  while (i < NUM_BULLETS && !found) {
    if (!bullets[i].active) {
      bullets[i].position = 1;
      bullets[i].color = color;
      bullets[i].active = true;
      found = true;
    }
    i++;
  }
  if (color == CRGB::Red)
    redTriggered = false;
  if (color == CRGB::Green)
    greenTriggered = false;
  if (color == CRGB::Blue)
    blueTriggered = false;

  // PASS ANY ARRAY ROUTED FROM "sounds.h" DYNAMICALLY HERE
  playSound(shootingSound, shootingSoundLen);
}

void generateTarget() {
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (!targets[i].active) {
      targets[i].position = NUM_LEDS + 2;
      targets[i].color = randomTargetColor();
      targets[i].active = true;
      break;
    }
  }
}

CRGB randomTargetColor() {
  CRGB colors[] = {CRGB::Red, CRGB::Green, CRGB::Blue};
  // Use ESP32 true hardware random generator instead of pseudo-random random()
  uint32_t r = esp_random() % 3;
  return colors[r];
}