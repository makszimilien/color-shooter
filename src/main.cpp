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
};

// Projectiles
const byte NUM_TARGETS = 4;
const byte NUM_BULLETS = 3;
volatile bool fire;

object targets[] = {
    {20, CRGB::Red}, {22, CRGB::Red}, {24, CRGB::Red}, {26, CRGB::Red}};

object bullets[] = {{-1, CRGB::Black}, {-1, CRGB::Black}, {-1, CRGB::Black}};

CRGB leds[NUM_LEDS];

void updateTarget();
void updateBullet();
void updateLeds();
void triggerFire();

TickTwo targetTicker(updateTarget, 400, 0, MILLIS);
TickTwo bulletTicker(updateBullet, 100, 0, MILLIS);
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);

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
  targetTicker.update();
  bulletTicker.update();
  ledTicker.update();

  if (fire) {
    bullets[0].color = CRGB::Blue;
    bullets[0].position = 0;
    fire = false;
  }
}

void updateTarget() {

  for (int i = 0; i < NUM_TARGETS; i++) {
    targets[i].position--;
    if (targets[i].position < 0)
      targets[i].position = NUM_LEDS - 1;
    targets[i].color = CRGB::Red;
  }
};

void updateBullet() {

  for (int i = 0; i < NUM_BULLETS; i++) {
    if (bullets[i].position < NUM_LEDS)
      bullets[i].position++;
  }
};

void updateLeds() {
  FastLED.clear();

  for (int i = 0; i < NUM_TARGETS; i++) {
    if (targets[i].position < NUM_LEDS)
      leds[targets[i].position] = targets[i].color;
  }

  for (int i = 0; i < NUM_BULLETS; i++) {
    if (leds[bullets[i].position] == CRGB::Red) {
      for (int j = 0; j < NUM_TARGETS; j++) {
        if (targets[j].position == bullets[i].position)
          targets[j].position = -1;
      }
      // bullets[i].color = CRGB::Black;
      bullets[i].position = NUM_LEDS;
      if (bullets[i].position >= 0 && bullets[i].position < NUM_LEDS)
        leds[bullets[i].position] = CRGB::Black;
    }
    if (bullets[i].position >= 0 && bullets[i].position < NUM_LEDS)
      leds[bullets[i].position] = bullets[i].color;
  }

  leds[0] = CRGB::Blue;
  FastLED.show();
};

void triggerFire() { fire = true; };