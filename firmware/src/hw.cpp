#include "hw.h"
#include <SPI.h>
#include <XPT2046_Touchscreen.h>
#include "config.h"

static SPIClass touchSpi(VSPI);
static XPT2046_Touchscreen ts(PIN_TOUCH_CS, PIN_TOUCH_IRQ);
static bool wasTouched = false;
static bool holdFired = false;
static uint32_t lastTouchMs = 0, pressStart = 0, lastSeen = 0;
static Zone pressZone = ZONE_NONE;
static int pressX = 0, pressY = 0;

static bool bootDown = false;
static bool bootLongFired = false;
static uint32_t bootDownMs = 0;

static float ldrAvg = -1;
static uint8_t s_orient = 0; // 0=landscape(rot1), 1=portrait(rot0), 2=landscape_inv(rot3), 3=portrait_inv(rot2)

void hwSetOrientation(uint8_t orient) {
  s_orient = orient & 3;
}
uint8_t hwGetOrientation() { return s_orient; }

void hwSetFlip180(bool flip) {
  s_orient = flip ? 2 : 0;
}
bool hwGetFlip180() { return s_orient == 2; }

// LEDC channels (0 is left free for anything else)
enum { CH_R = 1, CH_G = 2, CH_B = 3, CH_BL = 4 };

void hwBegin() {
  touchSpi.begin(PIN_TOUCH_CLK, PIN_TOUCH_MISO, PIN_TOUCH_MOSI, PIN_TOUCH_CS);
  ts.begin(touchSpi);
  ts.setRotation(1);

  pinMode(PIN_BOOT, INPUT_PULLUP);
  pinMode(PIN_LDR, INPUT);
  analogSetPinAttenuation(PIN_LDR, ADC_0db);

  // RGB LED is active-low (12 kHz eliminates visual PWM beat flicker)
  ledcSetup(CH_R, 12000, 8); ledcAttachPin(PIN_LED_R, CH_R);
  ledcSetup(CH_G, 12000, 8); ledcAttachPin(PIN_LED_G, CH_G);
  ledcSetup(CH_B, 12000, 8); ledcAttachPin(PIN_LED_B, CH_B);
  hwLed(0, 0, 0);

  ledcSetup(CH_BL, 12000, 8);
  ledcAttachPin(PIN_BACKLIGHT, CH_BL);
  hwBacklight(BL_DAY);
}

static TouchEvent makeEvent(Zone z, bool hold, int x, int y) {
  TouchEvent e;
  e.zone = z;
  e.hold = hold;
  e.x = x;
  e.y = y;
  return e;
}

// A tap fires when the finger lifts; holding for TOUCH_HOLD_MS fires a hold
// instead. Resistive touch flickers while pressed, so a press only ends
// after the panel reads "not touched" for a short while.
TouchEvent hwReadTouch() {
  const uint32_t now = millis();
  const bool touched = ts.tirqTouched() && ts.touched();
  if (touched) {
    if (!wasTouched) {
      if (now - lastTouchMs < 200) return {};
      TS_Point p = ts.getPoint();
      int lx = map(p.x, TOUCH_X_MIN, TOUCH_X_MAX, 0, 320);
      if (TOUCH_FLIP_X) lx = 320 - lx;
      lx = constrain(lx, 0, 319);
      int ly = map(p.y, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, 240);
      if (TOUCH_FLIP_Y) ly = 240 - ly;
      ly = constrain(ly, 0, 239);
      int x = lx, y = ly, w = 320;
      if (s_orient == 1) {
        // Portrait (TFT rotation 0): 240x320
        x = 239 - ly;
        y = lx;
        w = 240;
      } else if (s_orient == 2) {
        // Inverted Landscape (TFT rotation 3): 320x240
        x = 319 - lx;
        y = 239 - ly;
        w = 320;
      } else if (s_orient == 3) {
        // Inverted Portrait (TFT rotation 2): 240x320
        x = ly;
        y = 319 - lx;
        w = 240;
      }
      pressX = x;
      pressY = y;
      pressZone = x < (w / 3) ? ZONE_LEFT : (x < (w * 2) / 3 ? ZONE_MID : ZONE_RIGHT);
      pressStart = now;
      holdFired = false;
      wasTouched = true;
#if TOUCH_DEBUG
      Serial.printf("[touch] raw x=%d y=%d z=%d -> (%d,%d) zone=%d\n", p.x, p.y, p.z, x, y, pressZone);
#endif
    }
    lastSeen = now;
    if (!holdFired && now - pressStart >= TOUCH_HOLD_MS) {
      holdFired = true;
      return makeEvent(pressZone, true, pressX, pressY);
    }
    return {};
  }
  if (wasTouched && now - lastSeen > 120) {
    wasTouched = false;
    lastTouchMs = now;
    if (!holdFired) return makeEvent(pressZone, false, pressX, pressY);
  }
  return {};
}

BootPress hwReadBoot() {
  const bool down = digitalRead(PIN_BOOT) == LOW;
  BootPress r = BOOT_NONE;
  if (down && !bootDown) {
    bootDownMs = millis();
    bootLongFired = false;
  } else if (down && !bootLongFired && millis() - bootDownMs > 5000) {
    bootLongFired = true;
    r = BOOT_LONG;
  } else if (!down && bootDown && !bootLongFired) {
    const uint32_t held = millis() - bootDownMs;
    if (held >= 1500) r = BOOT_MEDIUM;
    else if (held > 30) r = BOOT_SHORT;
  }
  bootDown = down;
  return r;
}

int hwReadLdr() {
  const int v = analogRead(PIN_LDR);
  ldrAvg = ldrAvg < 0 ? v : ldrAvg * 0.9f + v * 0.1f;
  return static_cast<int>(ldrAvg);
}

static int16_t s_lastR = -1, s_lastG = -1, s_lastB = -1, s_lastBl = -1;

void hwLed(uint8_t r, uint8_t g, uint8_t b) {
  if (r == s_lastR && g == s_lastG && b == s_lastB) return;
  s_lastR = r; s_lastG = g; s_lastB = b;
  ledcWrite(CH_R, 255 - r);
  ledcWrite(CH_G, 255 - g);
  ledcWrite(CH_B, 255 - b);
}

void hwBacklight(uint8_t level) {
  if (level == s_lastBl) return;
  s_lastBl = level;
  ledcWrite(CH_BL, level);
}
