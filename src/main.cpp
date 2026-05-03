#include <Arduino.h>
#include <FastLED.h>
#include <TickTwo.h>

// Define variables
// LED
const byte DATA_PIN = 2;
const byte NUM_LEDS = 20;
#define COLOR_ORDER GRB

// Projectiles
struct projectile {
  int position;
  CRGB color;
};

projectile projectiles[2] = {{20, CRGB::Red}, {20, CRGB::Red}};

CRGB leds[NUM_LEDS];

void test();
void updateProjectiles();
void updateLeds();

TickTwo projectileTicker(updateProjectiles, 200, 0, MILLIS);
TickTwo ledTicker(updateLeds, 10, 0, MILLIS);

void setup() {
  FastLED.addLeds<NEOPIXEL, DATA_PIN>(leds, NUM_LEDS);
  projectileTicker.start();
  ledTicker.start();
}

void loop() {
  // test();
  projectileTicker.update();
  ledTicker.update();
}

void test() {
  for (int i = 0; i < NUM_LEDS; i++) {
    leds[i] = CRGB::Red;
    if (i > 0)
      leds[i - 1] = CRGB::Black;
    FastLED.show();
    delay(500);
  }
  leds[NUM_LEDS - 1] = CRGB::Black;
  FastLED.show();
  delay(50);
}

void updateProjectiles() {
  projectiles[0].position--;
  if (projectiles[0].position < 0)
    projectiles[0].position = NUM_LEDS - 1;
  projectiles[0].color = CRGB::Red;
};

void updateLeds() {
  for (int i = 0; i < NUM_LEDS; i++)
    leds[i] = CRGB::Black;
  leds[projectiles[0].position] = projectiles[0].color;
  FastLED.show();
};