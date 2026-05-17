#include <Arduino.h>
#include <FastLED.h>
#include <TickTwo.h>

// --- HARDWARE CONFIGURATION ---
const byte DATA_PIN = 2; // Pin connected to the WS2812B Data Input
const byte RED_PIN = 3;
const byte GREEN_PIN = 0;
const byte BLUE_PIN = 7;
const byte NUM_LEDS = 20; // Total length of your LED strip
#define COLOR_ORDER GRB   // Standard color sequence for most WS2812B strips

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
    250; // Adjust this value (in ms) to vary debounce sensitivity
volatile unsigned long lastRedTime =
    0; // Tracks last valid trigger time for Red
volatile unsigned long lastGreenTime =
    0; // Tracks last valid trigger time for Green
volatile unsigned long lastBlueTime =
    0; // Tracks last valid trigger time for Blue

// Targets are staggered (20, 22, 24, 26) so they "enter" the 0-19 strip
// range one by one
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
void triggerRed();
void triggerGreen();
void triggerBlue();
void fire(CRGB color);
void generateTarget();
CRGB randomTargetColor();

// --- TIMING ENGINE (TickTwo) ---
// Targets move every 400ms (Slow)
TickTwo targetTicker(updateTarget, 400, 0, MILLIS);
// Bullets move every 100ms (Fast)
TickTwo bulletTicker(updateBullet, 50, 0, MILLIS);
// Screen refreshes every 5ms (High frame rate for smoothness/collision check)
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);

TickTwo targetGeneratorTicker(generateTarget, 500, 0, MILLIS);

void setup() {
  // Configure button with internal pullup; triggers ISR when pressed (connected
  // to GND)
  pinMode(RED_PIN, INPUT);
  pinMode(GREEN_PIN, INPUT);
  pinMode(BLUE_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(RED_PIN), triggerRed, RISING);
  attachInterrupt(digitalPinToInterrupt(GREEN_PIN), triggerGreen, RISING);
  attachInterrupt(digitalPinToInterrupt(BLUE_PIN), triggerBlue, RISING);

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
  // Update tickers: this checks if enough time has passed to run the callback
  // functions
  bulletTicker.update();
  targetTicker.update();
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
        // Target reached the end (index 0) without being hit
        targets[i].active = false;
      }
    }
  }
};

// LOGIC: Move active bullets from left to right
void updateBullet() {
  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active == true) {
      if (bullets[i].position < NUM_LEDS)
        bullets[i].position++; // Move right
      else
        bullets[i].active = false; // Bullet traveled off the end of the strip
    }
  }
};

/**
 * THE RENDERER & COLLISION ENGINE
 * Handles drawing objects and checking if they overlap.
 */
void updateLeds() {
  FastLED.clear(); // Clear the buffer (all LEDs to Black)

  // 1. DRAW TARGETS
  // Drawn first so that bullet logic can "see" Red pixels in the buffer
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active && targets[i].position > 0 &&
        targets[i].position < NUM_LEDS)
      leds[targets[i].position] = targets[i].color;
  }

  // 2. PROCESS BULLETS & CHECK COLLISIONS
  for (int i = 0; i < NUM_BULLETS; i++) {

    // Check for collision: Is the bullet on-screen AND hitting a RED pixel?
    if (bullets[i].active && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS &&
        leds[bullets[i].position] != CRGB::Black) {

      // FIND THE VICTIM: Iterate targets to find which one matches the bullet's
      // position
      for (int j = 0; j < NUM_TARGETS; j++) {
        if (targets[j].position == bullets[i].position) {
          if (targets[j].color == bullets[i].color) {
            targets[j].active = false; // Deactivate target
            targets[j].color = CRGB::Black;
            // RESET BULLET: Bullet is destroyed upon impact
            bullets[i].position = 0;
            bullets[i].active = false;
          } else {
            bullets[i].position = 0;
            bullets[i].active = false;
          }
        }
      }
    }

    // 3. DRAW BULLET (Only if it survived the collision check above)
    if (bullets[i].active && bullets[i].position > 0 &&
        bullets[i].position < NUM_LEDS)
      leds[bullets[i].position] = bullets[i].color;
  }

  // PLAYER INDICATOR: Static blue light at the start of the strip
  leds[0] = CRGB::White;

  FastLED.show(); // Transmit the color data to the physical LEDs
}

// --- DEBOUNCED INTERRUPT SERVICE ROUTINES ---
// Check if enough time has passed since the last registration before triggering
// again.
void triggerRed() {
  unsigned long currentTime = millis();
  if (currentTime - lastRedTime > debounceDelay) {
    redTriggered = true;
    lastRedTime = currentTime;
  }
}

void triggerGreen() {
  unsigned long currentTime = millis();
  if (currentTime - lastGreenTime > debounceDelay) {
    greenTriggered = true;
    lastGreenTime = currentTime;
  }
}

void triggerBlue() {
  unsigned long currentTime = millis();
  if (currentTime - lastBlueTime > debounceDelay) {
    blueTriggered = true;
    lastBlueTime = currentTime;
  }
}

void fire(CRGB color) {
  int i = 0;          // Start at the first index
  bool found = false; // Flag to track if we've successfully "fired" a bullet

  while (i < NUM_BULLETS && !found) {
    if (!bullets[i].active) {
      // Found the first available bullet! Set its values.
      bullets[i].position = 1;
      bullets[i].color = color;
      bullets[i].active = true;

      found = true; // Set flag to true to exit the loop immediately
    }
    i++; // Move to the next index
  }
  if (color == CRGB::Red)
    redTriggered = false;
  if (color == CRGB::Green)
    greenTriggered = false;
  if (color == CRGB::Blue)
    blueTriggered = false;
};

void generateTarget() {
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (!targets[i].active) {
      targets[i].position = NUM_LEDS + i;
      targets[i].color = randomTargetColor();
      targets[i].active = true;
    }
  }
};

CRGB randomTargetColor() {
  CRGB colors[] = {CRGB::Red, CRGB::Green, CRGB::Blue};
  return colors[random(0, 3)];
}