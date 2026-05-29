#include "Audio.h"
#include "LittleFS.h"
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
unsigned long debounceDelay =
    150; // Adjust this value (in ms) to vary debounce sensitivity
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

// AUDIO
Audio audio;
// --- MULTI-CORE AUDIO CONFIGURATION ---
TaskHandle_t AudioTask;
volatile bool audioTriggered = false;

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
void AudioLoopTask(void *pvParameters); // Worker function for Core 0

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

  // 1. Initialize the internal Flash File System (LittleFS)
  if (!LittleFS.begin(true)) {
    Serial.println("An Error has occurred while mounting LittleFS");
    return;
  }
  // Diagnostic check to print files in LittleFS
  File root = LittleFS.open("/");
  File file = root.openNextFile();
  if (!file) {
    Serial.println(
        "LittleFS is EMPTY! The flash upload failed or image was blank.");
  }
  while (file) {
    Serial.print("Found File: ");
    Serial.println(file.name());
    file = root.openNextFile();
  }
  // 2. Configure I2S speaker pins
  audio.setPinout(I2S_BCLK, I2S_LRCK, I2S_DOUT);
  audio.setVolume(12); // 0 to 21

  // 3. Spawns the Audio task worker onto Core 0
  xTaskCreatePinnedToCore(
      AudioLoopTask, /* Task function. */
      "AudioTask",   /* Name of task. */
      10000,         /* Stack size of task (in bytes) */
      NULL,          /* Parameter of the task */
      2,             /* Priority of the task */
      &AudioTask,    /* Task handle to keep track of created task */
      0              /* Pin task to core 0 */
  );

  Serial.println("Game Setup Complete. Audio task assigned to Core 0.");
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

// THIS THREAD RUNS CONTINUOUSLY ON CORE 0
void AudioLoopTask(void *pvParameters) {
  for (;;) {
    // If a game event requests audio, handle the slow file open operations here
    if (audioTriggered) {
      audio.connecttoFS(LittleFS, "/sound.wav");
      audioTriggered = false;
    }

    audio.loop(); // Keeps feeding I2S DMA buffers smoothly

    // A minor delay yields control back to FreeRTOS so the Core 0 watchdog
    // doesn't panic
    vTaskDelay(1 / portTICK_PERIOD_MS);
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
  unsigned long currentTime = millis();
  if (currentTime - lastRedTime > debounceDelay) {
    redTriggered = true;
    lastRedTime = currentTime;
  }
}

void IRAM_ATTR triggerGreen() {
  unsigned long currentTime = millis();
  if (currentTime - lastGreenTime > debounceDelay) {
    greenTriggered = true;
    lastGreenTime = currentTime;
  }
}

void IRAM_ATTR triggerBlue() {
  unsigned long currentTime = millis();
  if (currentTime - lastBlueTime > debounceDelay) {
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
  audioTriggered = true;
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