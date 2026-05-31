// 1. Core Arduino framework first
#include <Arduino.h>
// 2. FastLED MUST come before the display/audio libraries
#include <FastLED.h>
// 3. Everything else
#include "AudioFileSourcePROGMEM.h"
#include "AudioGeneratorWAV.h"
#include "AudioOutputI2S.h"
#include "sounds.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <TickTwo.h>

#define COLOR_ORDER GRB // Color sequence config for WS2812B LED strip

// --- HARDWARE CONFIGURATION (ESP32) ---
const byte DATA_PIN = 13;  // WS2812B Data Pin
const byte RED_PIN = 5;    // Red button input pin
const byte GREEN_PIN = 18; // Green button input pin
const byte BLUE_PIN = 19;  // Blue button input pin
const byte NUM_LEDS = 20;  // Total length of physical LED strip

// MAX98357A I2S Pin definitions
const byte I2S_LRCK = 25;
const byte I2S_BCLK = 26;
const byte I2S_DOUT = 33;

// SSD1306 I2C definitions
#define I2C_SDA 21
#define I2C_SCL 22
#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels

// Declaration for an SSD1306 display connected to I2C (SDA, SCL pins)
// The parameter -1 indicates that the OLED doesn't have a shared reset pin
#define OLED_RESET -1
#define SCREEN_ADDRESS                                                         \
  0x3C /// 0x3C is common for 128x64, try 0x3D if it doesn't work

// --- DATA STRUCTURES ---
struct object {
  int position;
  CRGB color;
  bool active; // Flags whether the entity should update and render
};

// --- GAME OBJECTS & STATE ---
const byte NUM_TARGETS = 4;
const byte NUM_BULLETS = 3;
volatile bool redTriggered = false;
volatile bool greenTriggered = false;
volatile bool blueTriggered = false;
byte health = 5;
int score = 0;

// --- DEBOUNCE CONFIGURATION (MICROSECONDS) ---
const unsigned long DEBOUNCE_DELAY_US = 500000; // 500ms debounce window
volatile unsigned long lastRedTime =
    0; // Stores last execution timestamp for Red ISR
volatile unsigned long lastGreenTime =
    0; // Stores last execution timestamp for Green ISR
volatile unsigned long lastBlueTime =
    0; // Stores last execution timestamp for Blue ISR

// Target array initialization (Spawning buffers positioned outside active 0-19
// rendering zone)
object targets[] = {{20, CRGB::Red, true},
                    {22, CRGB::Red, true},
                    {24, CRGB::Red, true},
                    {26, CRGB::Red, true}};

// Bullet pool initialization
object bullets[] = {
    {0, CRGB::Black, false}, {0, CRGB::Black, false}, {0, CRGB::Black, false}};

CRGB leds[NUM_LEDS]; // FastLED frame buffer

// --- AUDIO MULTICORE CONTROL STRUCTURE ---
struct AudioRequest {
  const unsigned char
      *sampleArray;      // Pointer to target audio payload in PROGMEM
  uint32_t sampleLength; // Byte size of the payload array
  volatile bool pending; // Flag notifying Core 0 that a new sound is requested
};

// Shared audio command pipeline instance
volatile AudioRequest nextAudio = {nullptr, 0, false};

// --- ESP32-AUDIO-I2S OBJECT POINTERS ---
AudioGeneratorWAV *wav = nullptr;
AudioFileSourcePROGMEM *file = nullptr;
AudioOutputI2S *out = nullptr;

TaskHandle_t AudioTask;

// Mutex spinlock to prevent concurrent resource access across Core 0 and Core 1
portMUX_TYPE audioMux = portMUX_INITIALIZER_UNLOCKED;

// Defining the display
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// --- FUNCTION PROTOTYPES ---
void updateTarget();
void updateBullet();
void updateLeds();
void IRAM_ATTR triggerRed();
void IRAM_ATTR triggerGreen();
void IRAM_ATTR triggerBlue();
void fire(CRGB color);
void generateTarget();
CRGB randomTargetColor();
void AudioLoopTask(void *pvParameters);
void playSound(const unsigned char *soundArray, uint32_t soundLen);

// --- ASYNCHRONOUS TIMING ENGINE (TickTwo) ---
TickTwo targetTicker(updateTarget, 400, 0, MILLIS);
TickTwo bulletTicker(updateBullet, 50, 0, MILLIS);
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);
TickTwo targetGeneratorTicker(generateTarget, 1000, 0, MILLIS);

void setup() {
  Serial.begin(115200);
  delay(500);

  // Configure input buttons with internal pullups to hold lines HIGH until
  // pressed
  pinMode(RED_PIN, INPUT_PULLUP);
  pinMode(GREEN_PIN, INPUT_PULLUP);
  pinMode(BLUE_PIN, INPUT_PULLUP);

  // Attach interrupts targeting falling edge transitions (GND connection on
  // press)
  attachInterrupt(RED_PIN, triggerRed, FALLING);
  attachInterrupt(GREEN_PIN, triggerGreen, FALLING);
  attachInterrupt(BLUE_PIN, triggerBlue, FALLING);

  // Initialize FastLED hardware driver configuration
  FastLED.addLeds<NEOPIXEL, DATA_PIN>(leds, NUM_LEDS);
  FastLED.setBrightness(64);

  // Start asynchronous scheduler tickers
  targetTicker.start();
  bulletTicker.start();
  ledTicker.start();
  targetGeneratorTicker.start();

  // Randomize initial target color properties
  for (int i = 0; i < NUM_TARGETS; i++) {
    targets[i].color = randomTargetColor();
  }

  // Instantiate persistent, static audio architecture structures at startup
  out = new AudioOutputI2S();
  out->SetPinout(I2S_BCLK, I2S_LRCK, I2S_DOUT);

  file = new AudioFileSourcePROGMEM(nullptr, 0);
  wav = new AudioGeneratorWAV();

  // Allocate and spin up the background audio loop task locked entirely to Core
  // 0
  xTaskCreatePinnedToCore(AudioLoopTask, "AudioTask", 4096, NULL, 3, &AudioTask,
                          0);

  Serial.println(
      "System initialized safely. Static memory architecture active.");
  playSound(startSound, startSoundLen);

  // Set up display
  // Initialize the I2C bus with your explicit pins BEFORE calling display.begin
  bool i2c_initialized = Wire.begin(I2C_SDA, I2C_SCL);
  if (!i2c_initialized) {
    Serial.println(F("Failed to initialize I2C bus pins!"));
    for (;;)
      ;
  }

  // Slow down the clock for stability
  Wire.setClock(100000);
  // SSD1306_SWITCHCAPVCC = generate display voltage from 3.3V internally
  if (!display.begin(SSD1306_EXTERNALVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 allocation failed. Checking wiring..."));
    for (;;)
      ; // Don't proceed, loop forever
  }
  Serial.println(F("SSD1306 initialized successfully!"));

  // Clear the library's buffer (it starts with an Adafruit splash screen)
  display.clearDisplay();

  // Draw static layout text
  display.setTextSize(1);              // Normal 1:1 pixel scale
  display.setTextColor(SSD1306_WHITE); // Draw white text
  display.setCursor(0, 0);             // Start at top-left corner
  display.println(F("ESP32 + PlatformIO"));

  display.display(); // Push everything drawn above to the actual screen
  delay(2000);
}

void loop() {
  // Service the scheduler to evaluate task execution timing
  targetTicker.update();
  bulletTicker.update();
  ledTicker.update();
  targetGeneratorTicker.update();

  // Process deferred button interactions flagged by hardware ISRs
  if (redTriggered)
    fire(CRGB::Red);
  if (greenTriggered)
    fire(CRGB::Green);
  if (blueTriggered)
    fire(CRGB::Blue);
}

// --- AUDIO DISPATCHER (Thread-Safe API running on Core 1) ---
void playSound(const unsigned char *soundArray, uint32_t soundLen) {
  portENTER_CRITICAL(&audioMux);
  nextAudio.sampleArray = soundArray;
  nextAudio.sampleLength = soundLen;
  nextAudio.pending = true;
  portEXIT_CRITICAL(&audioMux);
}

// --- CORE 0 AUDIO TASK RUNTIME ---
void AudioLoopTask(void *pvParameters) {
  // Thread-local references tracking active track context within Core 0
  // execution loop
  const unsigned char *currentTrack = nullptr;
  uint32_t currentLen = 0;

  for (;;) {
    bool localTrigger = false;

    // Enter critical section briefly to extract safely from shared multicore
    // variables
    portENTER_CRITICAL(&audioMux);
    if (nextAudio.pending) {
      currentTrack = nextAudio.sampleArray;
      currentLen = nextAudio.sampleLength;
      nextAudio.pending = false; // Acknowledge dynamic request
      localTrigger = true;
    }
    portEXIT_CRITICAL(&audioMux);

    // Swap audio pipeline assets smoothly when a new trigger registers
    if (localTrigger && currentTrack != nullptr) {
      if (wav->isRunning()) {
        wav->stop();
      }
      file->close();

      // Open memory block reference received via data structure dispatch
      file->open(currentTrack, currentLen);
      wav->begin(file, out);
    }

    bool running = false;
    portENTER_CRITICAL(&audioMux);
    running = wav->isRunning();
    portEXIT_CRITICAL(&audioMux);

    // Yield control loops cleanly when decoding audio or waiting idle
    if (running) {
      if (!wav->loop()) {
        wav->stop();
      }
    } else {
      vTaskDelay(
          2 /
          portTICK_PERIOD_MS); // Guard watchdog triggers and lower CPU overhead
    }
  }
}

// GAMEPLAY MECHANIC: Advance active targets towards the player baseline (index
// 0)
void updateTarget() {
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active == true) {
      if (targets[i].position > 0)
        targets[i].position--;
      else {
        targets[i].active = false; // Flag objective missed or processed
      }
    }
  }
}

// GAMEPLAY MECHANIC: Advance project bullets up the array indices and evaluate
// collision events
void updateBullet() {
  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active == true && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS) {

      // Optimize check: Only process deep tracking matching logic if target LED
      // element is occupied
      if (leds[bullets[i].position] != CRGB::Black) {
        for (int j = 0; j < NUM_TARGETS; j++) {
          // Check current position index or adjacent cell for reliable
          // fast-moving overlap checks
          if (targets[j].position == bullets[i].position ||
              targets[j].position == bullets[i].position - 1) {
            // Verify structural color criteria matching rules
            if (targets[j].color == bullets[i].color) {
              targets[j].active = false;
              targets[j].color = CRGB::Black;
              targets[j].position = NUM_LEDS;
              bullets[i].position = 0;
              bullets[i].active = false;
            } else {
              // Terminate bullet entity if color check comparison resolves
              // false
              bullets[i].position = 0;
              bullets[i].active = false;
            }
          }
        }
      }
      bullets[i].position++;
    } else {
      bullets[i].active = false;
    }
  }
}

// RENDERING PIPELINE: Flatten entity properties down to final structural layout
// buffer array
void updateLeds() {
  FastLED.clear();

  // 1. Draw Target Layer
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active && targets[i].position > 0 &&
        targets[i].position < NUM_LEDS)
      leds[targets[i].position] = targets[i].color;
  }

  // 2. Draw Bullet Layer
  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS) {
      leds[bullets[i].position] = bullets[i].color;
    }
  }

  // 3. Render Static Player Unit Base Reference Element
  leds[0] = CRGB::White;

  FastLED.show();
}

// --- INTERRUPT SERVICE ROUTINES (Cached via IRAM_ATTR for maximum execution
// speed) ---
void IRAM_ATTR triggerRed() {
  unsigned long currentTime = esp_timer_get_time(); // Microseconds timestamp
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

// ACTION LOGIC: Consume and allocate a bullet from the object pool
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

  // Clear the loop flags processing the trigger events
  if (color == CRGB::Red)
    redTriggered = false;
  if (color == CRGB::Green)
    greenTriggered = false;
  if (color == CRGB::Blue)
    blueTriggered = false;

  // Dispatch play request for sound assets compiled in "sounds.h"
  playSound(shootingSound, shootingSoundLen);
}

// GENERATOR MECHANIC: Recycle and reset an inactive target node
void generateTarget() {
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (!targets[i].active) {
      targets[i].position =
          NUM_LEDS + 2; // Position outside rendering screen window limits
      targets[i].color = randomTargetColor();
      targets[i].active = true;
      break; // Allocate only one per pass invocation
    }
  }
}

// HELPER: Generate a game-color state asset using the hardware RNG engine
CRGB randomTargetColor() {
  CRGB colors[] = {CRGB::Red, CRGB::Green, CRGB::Blue};
  // Leverage internal hardware cryptographic noise layer generator instead of
  // pseudo-random algorithms
  uint32_t r = esp_random() % 3;
  return colors[r];
}