// 1. Core Arduino framework first
#include <Arduino.h>

// --- SK6812 MULTI-CHANNEL ADAPTER ---
// Place this BEFORE FastLED to set up the 4-byte footprint
struct CRGBW {
  union {
    struct {
      uint8_t g;
      uint8_t r;
      uint8_t b;
      uint8_t w;
    };
    uint8_t raw[4];
  };
};

#define FASTLED_RMT_BUILTIN_DRIVER 1
// 2. FastLED MUST come before the display/audio libraries
#include <FastLED.h>
// 3. Everything else
#include "AudioFileSourcePROGMEM.h"
#include "AudioGeneratorWAV.h"
#include "AudioOutputI2S.h"
#include "data.h"
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <TickTwo.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <vector>

// JSON file source
const char *JSON_FILE = "/data.json";

#define COLOR_ORDER GRB // Color sequence config for SK6812 LED strip

// --- HARDWARE CONFIGURATION (ESP32) ---
const byte DATA_PIN = 13;  // SK6812 Data Pin
const byte RED_PIN = 17;   // Red button input pin
const byte GREEN_PIN = 18; // Green button input pin
const byte BLUE_PIN = 19;  // Blue button input pin
const byte NUM_LEDS = 71;  // Total length of physical LED strip

// MAX98357A I2S Pin definitions
const byte I2S_LRCK = 25;
const byte I2S_BCLK = 26;
const byte I2S_DOUT = 33;

// SSD1306 I2C definitions
const byte I2C_SDA = 21;
const byte I2C_SCL = 22;

// --- DATA STRUCTURES ---
struct object {
  int position;
  CRGB color;
  bool active; // Flags whether the entity should update and render
};

// --- GAME OBJECTS & STATE ---
const byte NUM_TARGETS = 10;
const byte NUM_BULLETS = 10;
byte health = 5;
byte nukes = 1;
int lastNukeScore = 0;
int score = 0;
int record = 0;
bool gameOver = false;
uint16_t speedDivider = 10;
unsigned long lastSpeedUpdate = 0;
unsigned long speedUpDelay = 10000000;

// Target array initialization
object targets[NUM_TARGETS];

// Bullet pool initialization
object bullets[NUM_BULLETS];

// FastLED frame buffer
CRGBW leds[NUM_LEDS];

// --- INPUT HANDLING
volatile bool redTriggered = false;
volatile bool greenTriggered = false;
volatile bool blueTriggered = false;
// DEBOUNCE CONFIGURATION (MICROSECONDS) ---
const unsigned long DEBOUNCE_DELAY_US = 250000;
volatile unsigned long lastRedTime =
    0; // Stores last execution timestamp for Red ISR
volatile unsigned long lastGreenTime =
    0; // Stores last execution timestamp for Green ISR
volatile unsigned long lastBlueTime =
    0; // Stores last execution timestamp for Blue ISR

// DUAL-PRESS CONFIGURATION ---
const unsigned long HOLD_DURATION_US = 500000;
const unsigned long POST_NUKE_LOCKOUT_US = 500000; // Cooldown after nuke
unsigned long dualPressStartTime = 0;
bool dualPressActive = false;
volatile unsigned long inputLockoutUntil = 0;

// --- AUDIO MULTICORE CONTROL STRUCTURE ---
struct AudioRequest {
  const unsigned char *sampleArray = nullptr;
  uint32_t sampleLength = 0;
  bool isInterruptible = true;
  volatile bool pending = false;
};

// Shared audio command pipeline instance
volatile AudioRequest nextAudio;
volatile bool isCurrentInterruptible = true;

// --- ESP32-AUDIO-I2S OBJECT POINTERS ---
AudioGeneratorWAV *wav = nullptr;
AudioFileSourcePROGMEM *file = nullptr;
AudioOutputI2S *out = nullptr;

TaskHandle_t AudioTask;

// Mutex spinlock to prevent concurrent resource access across Core 0 and Core 1
portMUX_TYPE audioMux = portMUX_INITIALIZER_UNLOCKED;

// Display
// Constructor for an SH1106 128x64 display over Hardware I2C
// Change driver constructor to U8G2_SSD1306_128X64_NONAME_F_HW_I2C for genuine
// SSD1306 displays
U8G2_SH1106_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /* reset=*/U8X8_PIN_NONE);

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
void playSound(const unsigned char *soundArray, uint32_t soundLen,
               bool interruptible);
void setTargetSpeed(uint16_t divider);
int loadHighScore();
bool saveHighScore(int newScore);
void drawGameStats(int record, int score, int health, int nukes);
void drawGameOverScreen(int finalScore);
void updateSpeed();
void setNewGame();
void newRecord();
void checkDualButtonPress();
void nukeThemFromOrbit();

// --- ASYNCHRONOUS TIMING ENGINE (TickTwo) ---
const uint32_t BASE_INTERVAL_MS = 30;

TickTwo targetTicker(updateTarget, BASE_INTERVAL_MS, 0, MILLIS);
TickTwo bulletTicker(updateBullet, 35, 0, MILLIS);
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);
TickTwo targetGeneratorTicker(generateTarget, 400, 0, MILLIS);

void setup() {
  Serial.begin(115200);
  delay(500);

  // Mount LittleFS (formatOnFail = true)
  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS Mount Failed");
    return;
  }

  // Configure input buttons with internal pullups to hold lines HIGH until
  // pressed
  pinMode(RED_PIN, INPUT);
  pinMode(GREEN_PIN, INPUT);
  pinMode(BLUE_PIN, INPUT);

  // Attach interrupts targeting falling edge transitions (GND connection on
  // press)
  attachInterrupt(RED_PIN, triggerRed, FALLING);
  attachInterrupt(GREEN_PIN, triggerGreen, FALLING);
  attachInterrupt(BLUE_PIN, triggerBlue, FALLING);

  // Initialize FastLED hardware driver configuration
  // Hack to drive 4-byte SK6812 (RGBW) LEDs using FastLED's 3-byte driver.
  // Casts the 4-byte buffer to CRGB* and scales length by 4/3.
  // "+ 2" forces ceiling division to round up, ensuring no trailing bytes are
  // lost.
  FastLED.addLeds<WS2812B, DATA_PIN, RGB>((CRGB *)&leds[0],
                                          ((NUM_LEDS * 4) + 2) / 3);
  FastLED.setBrightness(60);

  // Start asynchronous scheduler tickers
  targetTicker.start();
  bulletTicker.start();
  ledTicker.start();
  targetGeneratorTicker.start();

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
  playSound(startSound, startSoundLen, false);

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

  Serial.println(F("Initializing SH1106 Display..."));
  u8g2.begin();

  // Test pattern to see if memory maps correctly
  u8g2.clearBuffer(); // Clear internal memory buffer

  // Select a large, readable font (height: ~24px)
  u8g2.setFont(u8g2_font_ncenB18_tr);

  // Line 1: "Color" (Centered dynamically)
  const char *line1 = "Color";
  int line1Width = u8g2.getStrWidth(line1);
  int line1X = (128 - line1Width) / 2;
  u8g2.drawStr(line1X, 28, line1);

  // Line 2: "Shooter" (Centered dynamically)
  const char *line2 = "Shooter";
  int line2Width = u8g2.getStrWidth(line2);
  int line2X = (128 - line2Width) / 2;
  u8g2.drawStr(line2X, 54, line2);

  // // Draw a frame box around the border edges to verify layout scaling
  u8g2.drawFrame(0, 0, 128, 64);

  u8g2.sendBuffer(); // Push data from RAM to physical display
  Serial.println("Display refresh complete.");

  delay(2000);
  setNewGame();
}

void loop() {

  // Corrected condition: Game is over when health reaches 0 or below
  bool gameOver = (health <= 0);
  if (!gameOver) {
    // Service the scheduler to evaluate task execution timing
    targetTicker.update();
    bulletTicker.update();
    ledTicker.update();
    targetGeneratorTicker.update();

    // Evaluate simultaneous dual-button hold state
    checkDualButtonPress();

    // Process deferred button interactions flagged by hardware ISRs
    if (redTriggered)
      fire(CRGB::Red);
    if (greenTriggered)
      fire(CRGB::Green);
    if (blueTriggered)
      fire(CRGB::Blue);
  } else {

    if (record < score) {
      newRecord();
    } else
      drawGameOverScreen(score);

    if (digitalRead(GREEN_PIN) == LOW) {
      unsigned long currentTime = esp_timer_get_time();
      if (currentTime - lastGreenTime > DEBOUNCE_DELAY_US) {
        setNewGame();
      }
    }
  }
  updateSpeed();
  setTargetSpeed(speedDivider);
}

// --- AUDIO DISPATCHER (Thread-Safe API running on Core 1) ---
void playSound(const unsigned char *soundArray, uint32_t soundLen,
               bool interruptible = true) {
  portENTER_CRITICAL(&audioMux);

  // Block new sounds if a non-interruptible sound is queued or currently
  // running
  if (!isCurrentInterruptible && (nextAudio.pending || wav->isRunning())) {
    portEXIT_CRITICAL(&audioMux);
    return;
  }

  nextAudio.sampleArray = soundArray;
  nextAudio.sampleLength = soundLen;
  nextAudio.isInterruptible = interruptible;
  nextAudio.pending = true;

  portEXIT_CRITICAL(&audioMux);
}

// --- CORE 0 AUDIO TASK RUNTIME ---
void AudioLoopTask(void *pvParameters) {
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
      isCurrentInterruptible =
          nextAudio.isInterruptible; // Lock/unlock interruptibility
      nextAudio.pending = false;     // Acknowledge dynamic request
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

    bool running = wav->isRunning();

    // Yield control loops cleanly when decoding audio or waiting idle
    if (running) {
      if (!wav->loop()) {
        wav->stop();

        // Playback finished naturally: re-allow future sounds to interrupt
        portENTER_CRITICAL(&audioMux);
        isCurrentInterruptible = true;
        portEXIT_CRITICAL(&audioMux);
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
        health--;
        drawGameStats(record, score, health, nukes);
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

      for (int j = 0; j < NUM_TARGETS; j++) {
        // Check current position index or adjacent cell for reliable
        // fast-moving overlap checks
        if ((targets[j].position == bullets[i].position ||
             targets[j].position == bullets[i].position - 1) &&
            targets[j].active) {
          // Verify structural color criteria matching rules
          if (targets[j].color == bullets[i].color) {
            targets[j].active = false;
            targets[j].color = CRGB::Black;
            targets[j].position = NUM_LEDS;
            bullets[i].position = 0;
            bullets[i].active = false;
            score += 10 / speedDivider;
            while (score - lastNukeScore >= 300 / speedDivider) {
              if (nukes <= 4)
                nukes++;
              lastNukeScore += 300; // Advance threshold by 50
            }
            drawGameStats(record, score, health, nukes);
          } else {
            // Terminate bullet entity if color check comparison resolves
            // false
            bullets[i].position = 0;
            bullets[i].active = false;
            targets[j].color = randomTargetColor();
          }
        }
      }
      bullets[i].position++;
    } else
      bullets[i].active = false;
  }
}

// RENDERING PIPELINE: Flatten entity properties down to final structural layout
// buffer array
void updateLeds() {
  // Clear layout by wiping all channels, including our custom white channel
  // bytes
  memset(leds, 0, sizeof(leds));

  // 1. Draw Target Layer
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active && targets[i].position > 0 &&
        targets[i].position < NUM_LEDS) {
      leds[targets[i].position].r = targets[i].color.r;
      leds[targets[i].position].g = targets[i].color.g;
      leds[targets[i].position].b = targets[i].color.b;
    }
  }

  // 2. Draw Bullet Layer
  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS) {
      leds[bullets[i].position].r = bullets[i].color.r;
      leds[bullets[i].position].g = bullets[i].color.g;
      leds[bullets[i].position].b = bullets[i].color.b;
    }
  }

  // 3. Render Player Unit Base via the SK6812's Native Dedicated White chip!
  leds[0].r = 0;
  leds[0].g = 0;
  leds[0].b = 0;
  leds[0].w = 255; // Crisp, true-white channel baseline

  FastLED.show();
}

// --- INTERRUPT SERVICE ROUTINES (Cached via IRAM_ATTR for maximum execution
// speed) ---
// https://github.com/espressif/arduino-esp32/issues/1111
void IRAM_ATTR triggerRed() {
  unsigned long currentTime = esp_timer_get_time();
  if (currentTime < inputLockoutUntil)
    return; // Ignore during post-nuke lockout

  if (digitalRead(RED_PIN) == LOW) {
    if (currentTime - lastRedTime > DEBOUNCE_DELAY_US) {
      redTriggered = true;
      lastRedTime = currentTime;
    }
  }
}

void IRAM_ATTR triggerGreen() {
  unsigned long currentTime = esp_timer_get_time();
  if (currentTime < inputLockoutUntil)
    return;

  if (digitalRead(GREEN_PIN) == LOW) {
    if (currentTime - lastGreenTime > DEBOUNCE_DELAY_US) {
      greenTriggered = true;
      lastGreenTime = currentTime;
    }
  }
}

void IRAM_ATTR triggerBlue() {
  unsigned long currentTime = esp_timer_get_time();
  if (currentTime < inputLockoutUntil)
    return;

  if (digitalRead(BLUE_PIN) == LOW) {
    if (currentTime - lastBlueTime > DEBOUNCE_DELAY_US) {
      blueTriggered = true;
      lastBlueTime = currentTime;
    }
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
      playSound(shootingSound, shootingSoundLen);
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
}

// GENERATOR MECHANIC: Recycle and reset an inactive target node
void generateTarget() {
  int maxPos = -1;

  // Find the highest position among all currently active targets
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active && targets[i].position > maxPos) {
      maxPos = targets[i].position;
    }
  }

  // Determine spawn position based on the furthest active target
  int spawnPos = (maxPos < NUM_LEDS) ? NUM_LEDS : (maxPos + 1);

  // Allocate the first available inactive target slot
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (!targets[i].active) {
      targets[i].position = spawnPos;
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

// Adjusts runtime execution rate via frequency divider
void setTargetSpeed(uint16_t divider) {
  if (divider == 0)
    return; // Prevent divide-by-zero

  speedDivider = divider;
  uint32_t targetInterval = BASE_INTERVAL_MS * speedDivider;

  targetTicker.interval(targetInterval);
}

// Read high score from LittleFS
int loadHighScore() {
  if (!LittleFS.exists(JSON_FILE)) {
    Serial.println("data.json missing, returning 0");
    return 0;
  }

  File file = LittleFS.open(JSON_FILE, "r");
  if (!file) {
    Serial.println("Failed to open file for reading");
    return 0;
  }

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, file);
  file.close();

  if (error) {
    Serial.print("JSON parse failed: ");
    Serial.println(error.f_str());
    return 0;
  }

  return doc["highscore"] | 0;
}

// Save high score to LittleFS
bool saveHighScore(int newScore) {
  JsonDocument doc;
  doc["highscore"] = newScore;

  File file = LittleFS.open(JSON_FILE, "w");
  if (!file) {
    Serial.println("Failed to open file for writing");
    return false;
  }

  if (serializeJson(doc, file) == 0) {
    Serial.println("Failed to write JSON to file");
    file.close();
    return false;
  }

  file.close();
  return true;
}

// Function to render the HUD / Game Stats
void drawGameStats(int record, int score, int health, int nukes) {
  u8g2.clearBuffer();

  // Use a clean, compact font (approx. 14px height)
  u8g2.setFont(u8g2_font_7x14_tf);

  // Buffer for formatted text strings
  char buf[32];

  // Row 1: High Score (Top margin)
  snprintf(buf, sizeof(buf), "Record: %d", record);
  u8g2.drawStr(6, 14, buf);

  // Row 2: Current Score (Middle)
  snprintf(buf, sizeof(buf), "Score: %d", score);
  u8g2.drawStr(6, 36, buf);

  // Row 3: Health label
  u8g2.drawStr(6, 57, "Health:");

  // Switch font
  u8g2.setFont(u8g2_font_open_iconic_human_1x_t);

  for (int i = 0; i < health; i++) {
    u8g2.drawGlyph(60 + (i * 10), 57, 0x0042);
  }

  // Nukes
  // Switch font
  u8g2.setFont(u8g2_font_open_iconic_embedded_1x_t);
  for (int i = 0; i < nukes; i++) {
    u8g2.drawGlyph(115, 14 + (i * 10), 0x004F);
  }

  u8g2.drawFrame(0, 0, 128, 64);
  u8g2.sendBuffer();
}

void drawGameOverScreen(int finalScore) {
  u8g2.clearBuffer();

  // Medium-large font for "Game Over" (~14px height)
  u8g2.setFont(u8g2_font_ncenB14_tr);

  // Center "Game Over" dynamically
  const char *title = "Game Over";
  int titleWidth = u8g2.getStrWidth(title);
  int titleX = (128 - titleWidth) / 2;
  u8g2.drawStr(titleX, 26, title);

  // Standard font for score (~10px height)
  u8g2.setFont(u8g2_font_7x14_tf);

  char buf[32];
  snprintf(buf, sizeof(buf), "Score: %d", finalScore);

  // Center score text dynamically
  int scoreWidth = u8g2.getStrWidth(buf);
  int scoreX = (128 - scoreWidth) / 2;
  u8g2.drawStr(scoreX, 52, buf);
  u8g2.drawFrame(0, 0, 128, 64);

  u8g2.sendBuffer();
}

void updateSpeed() {
  // Check if 10,000 ms (10 seconds) have passed and speedDivider is above 1
  if (esp_timer_get_time() - lastSpeedUpdate >= speedUpDelay) {
    if (speedDivider > 1) {
      speedDivider--;
    }
    lastSpeedUpdate = esp_timer_get_time(); // Reset timer
  }
}

void setNewGame() {

  health = 5;
  score = 0;
  nukes = 1;
  lastNukeScore = 0;
  gameOver = false;
  speedDivider = 10;
  setTargetSpeed(speedDivider);

  // Load current high score
  record = loadHighScore();
  Serial.printf("Loaded High Score: %d\n", record);

  // Populate targets dynamically
  for (byte i = 0; i < NUM_TARGETS; i++) {
    targets[i] = {NUM_LEDS + (i * 2), randomTargetColor(), true};
  }

  // Populate bullets dynamically
  for (byte i = 0; i < NUM_BULLETS; i++) {
    bullets[i] = {0, CRGB::Black, false};
  }

  // Test pattern to see if memory maps correctly
  u8g2.clearBuffer(); // Clear internal memory buffer

  // Line 1:
  // u8g2.setFont(u8g2_font_pressstart2p_8f);
  u8g2.setFont(u8g2_font_ncenB10_tr);
  u8g2.drawStr(8, 22, "PLAYER 1");

  // Line 2:
  u8g2.setFont(u8g2_font_ncenB18_tr);
  u8g2.drawStr(6, 52, "READY?");

  // // Draw a frame box around the border edges to verify layout scaling
  u8g2.drawFrame(0, 0, 128, 64);

  u8g2.sendBuffer(); // Push data from RAM to physical display

  delay(2000);
  drawGameStats(record, score, health, nukes);

  // Prevent shooting at start
  redTriggered = false;
  greenTriggered = false;
  blueTriggered = false;
}

void newRecord() {
  saveHighScore(score);
  u8g2.clearBuffer();

  // Medium-large font for "Game Over" (~14px height)
  u8g2.setFont(u8g2_font_ncenB14_tr);

  // Center "Game Over" dynamically
  const char *title = "New Record";
  int titleWidth = u8g2.getStrWidth(title);
  int titleX = (128 - titleWidth) / 2;
  u8g2.drawStr(titleX, 26, title);

  // Standard font for score (~10px height)
  u8g2.setFont(u8g2_font_7x14_tf);

  char buf[32];
  snprintf(buf, sizeof(buf), "Score: %d", score);

  // Center score text dynamically
  int scoreWidth = u8g2.getStrWidth(buf);
  int scoreX = (128 - scoreWidth) / 2;
  u8g2.drawStr(scoreX, 52, buf);
  u8g2.drawFrame(0, 0, 128, 64);

  u8g2.sendBuffer();
}

void checkDualButtonPress() {
  // Read active-low states directly from hardware pins
  bool redPressed = (digitalRead(RED_PIN) == LOW);
  bool bluePressed = (digitalRead(BLUE_PIN) == LOW);

  if (redPressed && bluePressed) {
    if (!dualPressActive) {
      // Start timing the simultaneous press
      dualPressStartTime = esp_timer_get_time();
      dualPressActive = true;
    } else {
      // Evaluate held duration
      if (esp_timer_get_time() - dualPressStartTime >= HOLD_DURATION_US) {

        // Execute Special Function Action Here
        if (nukes > 0)
          nukeThemFromOrbit();

        // Clear ISR flags so bullets don't fire when buttons are released
        redTriggered = false;
        blueTriggered = false;

        // Reset timer state / add coarse delay to prevent repeated triggers
        dualPressActive = false;
        dualPressStartTime = 0;
      }
    }
  } else {
    // Reset state immediately if either button is released early
    dualPressActive = false;
  }
}

void nukeThemFromOrbit() {

  Serial.println("Nuke trigged");

  // Temporary stop tickers so they don't interfere with the blocking animation
  targetTicker.pause();
  bulletTicker.pause();
  ledTicker.pause();
  targetGeneratorTicker.pause();

  CRGBW pureWhite = {0, 0, 0, 255}; // (G, R, B, W)
  // // Start from LED[0] and push the fire/heat up the strip
  int stepDelay = 50; // Speed of expansion (lower is faster)

  FastLED.setBrightness(100);

  // Wipe the stripe
  for (int i = 0; i < NUM_LEDS; i += 2) {
    leds[i] = pureWhite;
    if (i + 1 < NUM_LEDS)
      leds[i + 1] = pureWhite;

    leds[0] = {255, 255, 255, 255}; // Blinding core
    FastLED.show();
    delayMicroseconds(stepDelay);
  }

  playSound(nukeSound, nukeSoundLen,
            false); // Replace with nuke sound eventually

  // Deactivate all targets/bullets
  // Counting points to be added
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active) {
      score += 10 / speedDivider;
      while (score - lastNukeScore >= 300 / speedDivider) {
        if (nukes <= 4)
          nukes++;
        lastNukeScore += 300; // Advance threshold by 50
      }
    }
    targets[i].active = false;
    targets[i].position = NUM_LEDS;
  }
  for (int i = 0; i < NUM_BULLETS; i++) {
    bullets[i].active = false;
    bullets[i].position = 0;
  }

  nukes--;

  // Draw HUD update to show potential score change (optional)
  drawGameStats(record, score, health, nukes);

  // Restore game brightness and clean up buffer
  FastLED.setBrightness(60);
  memset(leds, 0, sizeof(leds));
  FastLED.show();

  // Set post-nuke input cooldown and clear any buffered button triggers
  inputLockoutUntil = esp_timer_get_time() + POST_NUKE_LOCKOUT_US;
  redTriggered = false;
  greenTriggered = false;
  blueTriggered = false;

  // Resume game engines
  targetTicker.resume();
  bulletTicker.resume();
  ledTicker.resume();
  targetGeneratorTicker.resume();

  Serial.println("Nuke complete. Game resumed.");
}
