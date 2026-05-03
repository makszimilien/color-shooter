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
  int id;
  int position;
  CRGB color;
};

projectile projectiles[2] = {{1, 20, CRGB::Red}, {2, 20, CRGB::Red}};

CRGB leds[NUM_LEDS];

void test();
void updateProjectiles();

TickTwo projectileTicker(updateProjectiles, 1, 100, MILLIS);

void setup() {
  FastLED.addLeds<NEOPIXEL, DATA_PIN>(leds, NUM_LEDS);
  projectileTicker.start();
}

void loop() { projectileTicker.update(); }

void test() {
  for (int i = 0; i < NUM_LEDS; i++) {
    leds[i] = CRGB::Red;
    if (i > 0)
      leds[i - 1] = CRGB::Black;
    FastLED.show();
    delay(50);
  }
  leds[NUM_LEDS - 1] = CRGB::Black;
  FastLED.show();
  delay(50);
}

void updateProjectiles(){};