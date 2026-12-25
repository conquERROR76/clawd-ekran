#pragma once
#include <TFT_eSPI.h>
#include "clawd.h"

enum Screen : uint8_t {
  SCR_HOME, SCR_DASH, SCR_PC, SCR_ANTIGRAVITY, SCR_AGENDA, SCR_LIMITS, SCR_MUSIC,
  SCR_MACROS, SCR_MACROS2, SCR_POMODORO, SCR_MIXER, SCR_SCENES, SCR_DOWNLOADS,
  SCR_PET, SCR_GAMES, SCR_MARKET, SCR_NEWS, SCR_SPORTS,
  SCR_TIMER, SCR_CALC, SCR_VOICE, SCR_CAPTURE, SCR_EXPORTS, SCR_CLIPBOARD,
  SCR_COLOR, SCR_CHECKLIST, SCR_SIGN, SCR_FACE_MENU,
  SCR_RENDER, SCR_LIVE,
  SCR_ATTENTION, SCR_DONE,                                // events
  SCR_SESSIONS, SCR_DETAIL,                               // opened by touch
  SCR_NIGHT,                                              // light sensor
  SCR_FACE,                                               // face mode: Clawd's face only
  SCR_RADIO, SCR_FRAME, SCR_FORECAST, SCR_ASSISTANT,
  SCR_MESSAGE                                             // boot / Wi-Fi setup messages
};

struct UiCtx {
  Screen screen = SCR_HOME;
  int sel = 0;                 // selected session
  uint32_t frame = 0;          // animation frame
  Mood mood = MOOD_IDLE;       // Clawd on the home screen
  char clock[36] = "--:--";
  char status[40] = "CLAWDPAD";  // top-left label on the home screen
  int dotCount = 0;            // rotation page dots
  int dotActive = 0;
  bool autoRotate = false;     // colors the active page dot
  const char* toast = nullptr; // short message drawn over the screen
  const char* msgTitle = "";
  const char* msgBody = "";
  uint8_t checkMask = 0;
  uint8_t signMode = 0;
  uint8_t faceTheme = 0;
  bool faceAuto = true;
  uint8_t faceMenuPage = 0;
  bool colorPaletteView = false;
  int16_t calcSec = 60;
  uint8_t calcTarget = 0;
  int8_t macroFlash = -1;
  uint8_t clipStage = 0;       // 0=list, 1=confirm QR, 2=show QR
  int8_t clipRow = 0;
  char clipPreview[48] = "";
  bool pomoRunning = false;
  bool pomoBreak = false;
  uint8_t pomoPreset = 0;      // 0=25/5, 1=50/10
  uint16_t pomoRemSec = 1500;
  uint8_t pomoRounds = 0;
};

bool signEnabled(uint8_t index);
uint8_t nextSign(uint8_t index, int direction);
void uiBegin(TFT_eSPI& tft);
void uiRender(const UiCtx& ctx);
int  uiSessionCount();
void uiColorPaletteHex(int cardIdx, char* out, size_t cap);
