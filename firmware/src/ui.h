#pragma once
#include <TFT_eSPI.h>
#include "clawd.h"

enum Screen : uint8_t {
  SCR_HOME, SCR_PC, SCR_ANTIGRAVITY, SCR_AGENDA, SCR_LIMITS, SCR_MUSIC,
  SCR_MACROS, SCR_TIMER, SCR_CALC, SCR_VOICE, SCR_EXPORTS, SCR_CLIPBOARD,
  SCR_CHECKLIST, SCR_SIGN, SCR_FACE_MENU,
  SCR_RENDER, SCR_LIVE,
  SCR_ATTENTION, SCR_DONE,                                // events
  SCR_SESSIONS, SCR_DETAIL,                               // opened by touch
  SCR_NIGHT,                                              // light sensor
  SCR_FACE,                                               // face mode: Clawd's face only
  SCR_MESSAGE                                             // boot / Wi-Fi setup messages
};

struct UiCtx {
  Screen screen = SCR_HOME;
  int sel = 0;                 // selected session
  uint32_t frame = 0;          // animation frame
  Mood mood = MOOD_IDLE;       // Clawd on the home screen
  char clock[36] = "--:--";
  char status[40] = "CLAWD DESK";  // top-left label on the home screen
  int dotCount = 0;            // rotation page dots
  int dotActive = 0;
  bool autoRotate = false;     // colors the active page dot
  const char* toast = nullptr; // short message drawn over the screen
  const char* msgTitle = "";
  const char* msgBody = "";
  uint8_t checkMask = 0;
  uint8_t signMode = 0;
  uint8_t faceTheme = 0;
  int16_t calcSec = 60;
  uint8_t calcTarget = 0;
  int8_t macroFlash = -1;
};

void uiBegin(TFT_eSPI& tft);
void uiRender(const UiCtx& ctx);
int  uiSessionCount();
