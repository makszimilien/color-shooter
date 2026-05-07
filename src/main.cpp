#include <Arduino.h>
#include <FastLED.h>
#include <TickTwo.h>

// Define variables
// LED
const byte DATA_PIN = 2;
const byte BUTTON_PIN = 3;
const byte NUM_LEDS = 20;
#define COLOR_ORDER GRB

// LED objects
struct object {
  int position;
  CRGB color;
  bool active;
};

// Projectiles
const byte NUM_TARGETS = 4;
const byte NUM_BULLETS = 3;
volatile bool fire;

object targets[] = {{20, CRGB::Red, true},
                    {22, CRGB::Red, true},
                    {24, CRGB::Red, true},
                    {26, CRGB::Red, true}};

object bullets[] = {
    {0, CRGB::Black, false}, {0, CRGB::Black, false}, {0, CRGB::Black, false}};

CRGB leds[NUM_LEDS];

void updateTarget();
void updateBullet();
void updateLeds();
void triggerFire();

TickTwo targetTicker(updateTarget, 400, 0, MILLIS);
TickTwo bulletTicker(updateBullet, 100, 0, MILLIS);
TickTwo ledTicker(updateLeds, 5, 0, MILLIS);

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), triggerFire, FALLING);
  FastLED.addLeds<NEOPIXEL, DATA_PIN>(leds, NUM_LEDS);
  targetTicker.start();
  bulletTicker.start();
  ledTicker.start();
  fire = false;
}

void loop() {
  bulletTicker.update();
  targetTicker.update();
  ledTicker.update();

  if (fire) {
    bullets[0].color = CRGB::Blue;
    bullets[0].position = 0;
    bullets[0].active = true;
    fire = false;
  }
}

void updateTarget() {

  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].active == true) {
      if (targets[i].position > 0)
        targets[i].position--;
      else {
        // targets[i].position = NUM_LEDS;
        targets[i].active = false;
      }
    }
  }
};

void updateBullet() {

  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].active == true) {
      if (bullets[i].position < NUM_LEDS)
        bullets[i].position++;
      else
        bullets[i].active = false;
    }
  }
};

/**
 * THE RENDERER & COLLISION ENGINE
 * This runs every 10ms to draw the current state to the LEDs.
 */
void updateLeds() {
  FastLED.clear(); // Wipe the frame before drawing new positions

  // 1. DRAW TARGETS FIRST
  // This is crucial because collision detection below depends on seeing Red
  // pixels.
  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].position > 0 && targets[i].position < NUM_LEDS)
      leds[targets[i].position] = targets[i].color;
  }

  // 2. PROCESS BULLETS & CHECK COLLISIONS
  for (int i = 0; i < NUM_BULLETS; i++) {

    // Check if the current bullet is sitting on a pixel that is already RED
    // (This means the bullet hit a target drawn in step 1)
    if (bullets[i].position > 0 && bullets[i].position < NUM_LEDS &&
        leds[bullets[i].position] == CRGB::Red) {

      // SEARCH: Which specific target is at this coordinate?
      for (int j = 0; j < NUM_TARGETS; j++) {
        if (targets[j].position == bullets[i].position) {
          targets[j].active = false; // Kill the target (move off-screen)
          targets[j].color = CRGB::Black;
        }
      }

      // KILL BULLET: Teleport it away so it stops moving/drawing
      bullets[i].position = 0;
      bullets[i].active = false;
    }

    // 3. DRAW BULLET (If it's still active and on-screen)
    if (bullets[i].position > 0 && bullets[i].position < NUM_LEDS)
      leds[bullets[i].position] = bullets[i].color;
  }

  // PLAYER/CANNON: Always keep the first LED blue so we know where we are
  leds[0] = CRGB::Blue;

  FastLED.show(); // Push the data to the physical strip
}

void triggerFire() { fire = true; };