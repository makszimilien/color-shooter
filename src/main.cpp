#include <Arduino.h>
#include <FastLED.h>
#include <TickTwo.h>

// --- HARDWARE CONFIGURATION (ESP32 SPECIFIC) ---
const byte DATA_PIN = 13;  // Moved to GPIO 13 (Safe HSPI MOSI pin)
const byte RED_PIN = 5;    // Moved to GPIO 12
const byte GREEN_PIN = 18; // Moved to GPIO 14 (Avoids GPIO 0 boot issue)
const byte BLUE_PIN = 19;  // Moved to GPIO 15
const byte NUM_LEDS = 20;  // Total length of your LED strip
#define COLOR_ORDER GRB    // Standard color sequence for most WS2812B strips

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

// --- TIMING ENGINE (TickTwo) ---
TickTwo targetTicker(updateTarget, 400, 0, MILLIS);
TickTwo bulletTicker(updateBullet, 45, 0, MILLIS);
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);
TickTwo targetGeneratorTicker(generateTarget, 500, 0, MILLIS);

void setup() {
  Serial.begin(115200); // Upgraded baud rate for ESP32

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
              targets[j].position == bullets[i].position + 1) {
            if (targets[j].color == bullets[i].color) {
              targets[j].active = false;
              targets[j].color = CRGB::Black;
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
}

void generateTarget() {
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (!targets[i].active) {
      targets[i].position = NUM_LEDS + i;
      targets[i].color = randomTargetColor();
      targets[i].active = true;
    }
  }
}

CRGB randomTargetColor() {
  CRGB colors[] = {CRGB::Red, CRGB::Green, CRGB::Blue};
  // Use ESP32 true hardware random generator instead of pseudo-random random()
  uint32_t r = esp_random() % 3;
  return colors[r];
}