#pragma once
// ClawdPad Extra Interactive Screens (v1):
//   - Tamagotchi Virtual Buddy (SCR_PET)
//   - Mini Games Hub: 1/2 Dice, RPG D4..D100, Coin Flip, Decision Wheel, Reaction Test (SCR_GAMES)
//   - Live Markets: Upper 60% chart + 5 timeframes, Lower 40% split (SCR_MARKET)
//   - Football Standings/Schedule + Top-Down Live Match Pitch with 40x40 team crests (SCR_SPORTS)
#include <Arduino.h>
#include <Preferences.h>
#include "ui.h"

constexpr int CLUB_LOGO_SIZE = 40;
constexpr size_t CLUB_LOGO_BYTES = CLUB_LOGO_SIZE * CLUB_LOGO_SIZE * 2;

void extrasBegin(Preferences& prefs);
bool extrasNeedsFastAnim(Screen s);

// 40x40 RGB565 LE (chroma key 0xF81F) team crest upload
bool extrasSetLogoBase64(uint8_t slot, const char* b64, size_t len);
bool extrasHasLogo(uint8_t slot);

// Screen drawers (called inside gfx::frame)
void extrasDrawPet(const UiCtx& ctx);
void extrasDrawGames(const UiCtx& ctx);
void extrasDrawMarket(const UiCtx& ctx);
void extrasDrawNews(const UiCtx& ctx);
void extrasDrawSports(const UiCtx& ctx);
void extrasDrawRadar(const UiCtx& ctx);
void extrasDrawTasks(const UiCtx& ctx);
void extrasDrawQuake(const UiCtx& ctx);
void extrasDrawCargo(const UiCtx& ctx);

// Ticks (called every frame)
void extrasTickPet(uint32_t now, Preferences& prefs);
void extrasTickGames(uint32_t now, Preferences& prefs, bool& forceRender);

// Touch handlers (return true if handled)
bool extrasTouchPet(int x, int y, uint32_t now, Preferences& prefs, const char*& toastOut);
bool extrasTouchGames(int x, int y, uint32_t now, Preferences& prefs, const char*& toastOut);
bool extrasTouchMarket(int x, int y, uint32_t now, const char*& toastOut);
bool extrasTouchNews(int x, int y, uint32_t now, const char*& toastOut);
bool extrasTouchSports(int x, int y, uint32_t now, const char*& toastOut);
bool extrasTouchRadar(int x, int y, uint32_t now, const char*& toastOut);
bool extrasTouchTasks(int x, int y, uint32_t now, const char*& toastOut);
bool extrasTouchQuake(int x, int y, uint32_t now, const char*& toastOut);
bool extrasTouchCargo(int x, int y, uint32_t now, const char*& toastOut);

// Navigation helper check: returns true if caller should navigate prev/next on footer
int extrasNavDir(Screen s, int x, int y);
