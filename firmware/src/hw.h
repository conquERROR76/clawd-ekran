#pragma once
#include <Arduino.h>

enum Zone : int8_t { ZONE_NONE = -1, ZONE_LEFT = 0, ZONE_MID = 1, ZONE_RIGHT = 2 };
// SHORT: tap (next screen). MEDIUM: hold 1.5-5 s and release (flip colors).
// LONG: hold 5 s (forget Wi-Fi).
enum BootPress : uint8_t { BOOT_NONE, BOOT_SHORT, BOOT_MEDIUM, BOOT_LONG };

struct TouchEvent {
  Zone zone = ZONE_NONE;     // ZONE_NONE: nothing happened
  bool hold = false;         // true: held down instead of tapped
  int x = 0;                 // mapped 0..319
  int y = 0;                 // mapped 0..239
};

void hwBegin();
void hwSetOrientation(uint8_t orient); // 0=landscape, 1=portrait, 2=landscape_inv, 3=portrait_inv
uint8_t hwGetOrientation();
void hwSetFlip180(bool flip);
bool hwGetFlip180();
TouchEvent hwReadTouch();
BootPress hwReadBoot();
int  hwReadLdr();            // smoothed light-sensor value
void hwLed(uint8_t r, uint8_t g, uint8_t b);   // 0..255 each
void hwBacklight(uint8_t level);               // 0..255
