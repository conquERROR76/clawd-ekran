#include "extras.h"
#include <math.h>
#include "clawd.h"
#include "config.h"
#include "data.h"
#include "gfx.h"
#include "lang.h"

using namespace gfx;

static inline const char* trEn(const char* tr, const char* en) {
  return L().percentFirst ? tr : en;
}

static void drawTopHeader(const UiCtx& ctx, const char* title, uint16_t col = C_MUTED) {
  textFit(10, 19, title, F_LABEL, col, isPortrait() ? 132 : 145);
  textR(W - 10, 19, ctx.clock, F_SMALL, col);
}

// ---------------------------------------------------------------------------
//  40x40 Club Logo Storage (Chroma key 0xF81F transparent)
// ---------------------------------------------------------------------------
static constexpr uint16_t CHROMA_565 = 0xF81F;
static uint16_t g_logos[2][CLUB_LOGO_SIZE * CLUB_LOGO_SIZE];
static bool g_hasLogo[2] = {false, false};

static int b64Val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

bool extrasSetLogoBase64(uint8_t slot, const char* b64, size_t len) {
  if (slot >= 2 || !b64 || len == 0) return false;
  static uint8_t raw[CLUB_LOGO_BYTES];
  size_t out = 0;
  uint32_t acc = 0;
  int bits = 0;
  for (size_t i = 0; i < len && out < CLUB_LOGO_BYTES; i++) {
    int v = b64Val(b64[i]);
    if (v < 0) continue;
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      raw[out++] = static_cast<uint8_t>((acc >> bits) & 0xFF);
    }
  }
  if (out < CLUB_LOGO_BYTES) return false;
  for (int i = 0; i < CLUB_LOGO_SIZE * CLUB_LOGO_SIZE; i++) {
    g_logos[slot][i] = static_cast<uint16_t>(raw[i * 2]) |
                       (static_cast<uint16_t>(raw[i * 2 + 1]) << 8);
  }
  g_hasLogo[slot] = true;
  return true;
}

bool extrasHasLogo(uint8_t slot) {
  return slot < 2 && g_hasLogo[slot];
}

static void drawClubLogo(uint8_t slot, int x, int y, const char* fallbackInitial, uint16_t fallbackCol) {
  if (slot < 2 && g_hasLogo[slot]) {
    const int by0 = bandY();
    const int by1 = by0 + BAND_H;
    const int pyStart = max(0, by0 - y);
    const int pyEnd = min(CLUB_LOGO_SIZE, by1 - y);
    for (int py = pyStart; py < pyEnd; py++) {
      const int rowOff = py * CLUB_LOGO_SIZE;
      for (int px = 0; px < CLUB_LOGO_SIZE; px++) {
        uint16_t c = g_logos[slot][rowOff + px];
        if (c != CHROMA_565) {
          pixel(x + px, y + py, c);
        }
      }
    }
    return;
  }
  // Fallback crest badge
  rrect(x + 2, y + 2, 36, 36, 12, fallbackCol);
  rrectLine(x + 2, y + 2, 36, 36, 12, C_TEXT);
  textC(x + 20, y + 26, fallbackInitial && *fallbackInitial ? fallbackInitial : "FC", F_MED, C_TEXT);
}

// ---------------------------------------------------------------------------
//  Tamagotchi State & UI (SCR_PET)
// ---------------------------------------------------------------------------
struct PetMascotDef { const char* app; const char* name; };
static const PetMascotDef PET_MASCOTS[9] = {
  {"claude", "Clawd"},
  {"antigravity", "Antigravity"},
  {"codex", "Codex"},
  {"t3code", "T3 Code"},
  {"video", "Video"},
  {"design", "Grafik"},
  {"browser", "Tarayıcı"},
  {"chatgpt", "ChatGPT"},
  {"cursor", "Cursor"},
};

static struct {
  int16_t hunger = 78;
  int16_t happy = 84;
  int16_t energy = 82;
  uint16_t waterMl = 500;
  uint8_t waterDay = 0;
  uint16_t xp = 12;
  uint16_t level = 1;
  uint8_t mascotIdx = 0;
  bool sleeping = false;
  uint32_t eatUntil = 0;
  uint32_t playUntil = 0;
  uint32_t heartUntil = 0;
  uint32_t drinkUntil = 0;
  uint32_t lastDecayMs = 0;
} pet;

static void savePet(Preferences& prefs) {
  prefs.putShort("pet_h", pet.hunger);
  prefs.putShort("pet_p", pet.happy);
  prefs.putShort("pet_e", pet.energy);
  prefs.putUShort("pet_w", pet.waterMl);
  prefs.putUChar("pet_wd", pet.waterDay);
  prefs.putUShort("pet_xp", pet.xp);
  prefs.putUShort("pet_lvl", pet.level);
}

static void addPetXp(int amt, Preferences& prefs) {
  pet.xp += amt;
  while (pet.xp >= 100) {
    pet.xp -= 100;
    pet.level++;
  }
  savePet(prefs);
}

// ---------------------------------------------------------------------------
//  Mini Games State & UI (SCR_GAMES)
// ---------------------------------------------------------------------------
enum GameTab : uint8_t { GT_DICE = 0, GT_RPG = 1, GT_COIN = 2, GT_WHEEL = 3, GT_REACT = 4 };
static struct {
  uint8_t tab = GT_DICE;
  // 1D / 2D Dice
  bool twoDice = true;
  uint8_t d1 = 6, d2 = 4;
  uint32_t diceRollUntil = 0;
  // RPG Polyhedral
  uint8_t rpgIdx = 5;  // D20 default
  uint16_t rpgVal = 20;
  uint32_t rpgRollUntil = 0;
  // Coin flip
  bool coinHeads = true;
  uint16_t headsCnt = 0, tailsCnt = 0;
  uint32_t coinUntil = 0;
  // Decision wheel
  float wheelAngle = 0.0f;
  float wheelVel = 0.0f;
  float wheelLastStep = 0.0f;
  int wheelWinner = -1;
  bool wheelSpinning = false;
  // Reaction timer (ms)
  uint8_t reactState = 0;  // 0=ready, 1=wait, 2=go, 3=result, 4=too_soon
  uint32_t reactTargetMs = 0;
  uint32_t reactGoMs = 0;
  uint16_t reactLastMs = 0;
  uint16_t reactBestMs = 999;
} gm;

// Live sports optional live-mode view toggle
static bool g_sportsPeekInfo = false;

void extrasBegin(Preferences& prefs) {
  pet.hunger = constrain(prefs.getShort("pet_h", 78), 5, 100);
  pet.happy = constrain(prefs.getShort("pet_p", 84), 5, 100);
  pet.energy = constrain(prefs.getShort("pet_e", 82), 5, 100);
  pet.waterMl = constrain(prefs.getUShort("pet_w", 500), 0, 4000);
  pet.waterDay = prefs.getUChar("pet_wd", 0);
  pet.xp = prefs.getUShort("pet_xp", 12);
  pet.level = max<uint16_t>(1, prefs.getUShort("pet_lvl", 1));
  pet.mascotIdx = prefs.getUChar("pet_m", 0) % 9;
  pet.lastDecayMs = millis();

  gm.reactBestMs = prefs.getUShort("g_best", 999);
}

bool extrasNeedsFastAnim(Screen s) {
  if (s != SCR_GAMES) return false;
  const uint32_t now = millis();
  if (gm.tab == GT_DICE && now < gm.diceRollUntil) return true;
  if (gm.tab == GT_RPG && now < gm.rpgRollUntil) return true;
  if (gm.tab == GT_COIN && now < gm.coinUntil) return true;
  if (gm.tab == GT_WHEEL && gm.wheelSpinning) return true;
  if (gm.tab == GT_REACT && (gm.reactState == 1 || gm.reactState == 2)) return true;
  return false;
}

// ---------------------------------------------------------------------------
//  Tamagotchi Tick / Draw / Touch
// ---------------------------------------------------------------------------
void extrasTickPet(uint32_t now, Preferences& prefs) {
  const uint8_t curDay = (uint8_t)(g_state["dt"]["day"] | 0);
  if (curDay != 0 && pet.waterDay != curDay) {
    pet.waterDay = curDay;
    pet.waterMl = 0;
    savePet(prefs);
  }
  if (pet.lastDecayMs == 0) pet.lastDecayMs = now;
  if (now - pet.lastDecayMs >= 45000) {
    pet.lastDecayMs = now;
    if (pet.sleeping) {
      pet.energy = min<int16_t>(100, pet.energy + 6);
      pet.hunger = max<int16_t>(10, pet.hunger - 1);
      if (pet.energy >= 100) pet.sleeping = false;
    } else {
      pet.hunger = max<int16_t>(10, pet.hunger - 1);
      pet.happy = max<int16_t>(12, pet.happy - 1);
      pet.energy = max<int16_t>(10, pet.energy - 1);
    }
    savePet(prefs);
  }
}

void extrasDrawPet(const UiCtx& ctx) {
  char hdr[32];
  snprintf(hdr, sizeof(hdr), "%s · LV %u", L().petTitle, pet.level);
  drawTopHeader(ctx, hdr, C_GREEN);

  if (isPortrait()) {
    const uint16_t wallCol = pet.sleeping ? rgb(0x111524) : rgb(0x1C1E26);
    const uint16_t floorCol = pet.sleeping ? rgb(0x1A2033) : rgb(0x2B2823);
    rrect(8, 26, 224, 134, 10, wallCol);
    rect(10, 124, 220, 34, floorCol);
    rrectLine(8, 26, 224, 134, 10, C_TRACK);

    const int hr = g_state["dt"]["h"] | 14;
    const bool nightHr = (hr >= 22 || hr < 6);
    rrect(18, 34, 38, 28, 4, nightHr ? rgb(0x0D1B3E) : rgb(0x1D4E73));
    rrectLine(18, 34, 38, 28, 4, C_SOFT);
    circle(nightHr ? 32 : 42, 46, 4, C_AMBER);

    const PetMascotDef& pmDef = PET_MASCOTS[pet.mascotIdx % 9];
    rrect(122, 32, 102, 21, 6, C_ROW_SEL);
    rrectLine(122, 32, 102, 21, 6, C_CYAN);
    char mBtn[24];
    snprintf(mBtn, sizeof(mBtn), "%s >", pmDef.name);
    textFit(128, 46, mBtn, F_LABEL, C_CYAN, 90);

    Mood pm = MOOD_IDLE;
    const uint32_t now = millis();
    if (pet.sleeping) pm = MOOD_SLEEP;
    else if (now < pet.heartUntil || now < pet.playUntil || now < pet.eatUntil || now < pet.drinkUntil) pm = MOOD_HAPPY;
    else if (pet.hunger < 30 || pet.energy < 25) pm = MOOD_WAITING;

    int pxOff = 0;
    if (!pet.sleeping) {
      static const int8_t WALK[] = {-12, -6, 0, 8, 16, 12, 4, -6};
      pxOff = WALK[(ctx.frame / 2) % 8];
    }
    const int mx = 92 + pxOff;
    const int my = (now < pet.playUntil && (ctx.frame % 2)) ? 68 : 74;
    mascotDraw(mx, my, 54, pmDef.app, pm, ctx.frame, C_BG, nullptr);
    char xpStr[32];
    snprintf(xpStr, sizeof(xpStr), "XP %u/100 · %s", pet.xp, pet.sleeping ? "Zzz" : (pet.hunger > 45 ? trEn("Keyifli", "Happy") : trEn("Acıktı", "Hungry")));
    textFit(16, 152, xpStr, F_SMALL, C_SOFT, 208);

    // Stats card (y=166..226)
    rrect(8, 166, 224, 60, 9, C_PANEL);
    text(16, 180, trEn("TOKLUK", "HUNGER"), F_SMALL, C_MUTED);
    bar(16, 184, 96, 5, pet.hunger, pet.hunger < 30 ? C_RED : C_GREEN, C_TRACK);
    text(124, 180, trEn("MUTLULUK", "HAPPY"), F_SMALL, C_MUTED);
    bar(124, 184, 98, 5, pet.happy, C_AMBER, C_TRACK);
    text(16, 206, trEn("ENERJİ", "ENERGY"), F_SMALL, C_MUTED);
    bar(16, 210, 96, 5, pet.energy, C_GREEN, C_TRACK);
    char wStr[20];
    snprintf(wStr, sizeof(wStr), "%s %u/2500", trEn("SU", "H2O"), (unsigned)pet.waterMl);
    textFit(124, 206, wStr, F_SMALL, C_CYAN, 98);
    bar(124, 210, 98, 5, constrain((int)(pet.waterMl * 100L / 2500L), 0, 100), C_CYAN, C_TRACK);

    // 3 Action buttons (y=232..264)
    rrect(8, 232, 70, 32, 7, C_ROW_SEL); rrectLine(8, 232, 70, 32, 7, C_GREEN);
    textC(43, 252, trEn("BESLE", "FEED"), F_LABEL, C_GREEN);
    rrect(85, 232, 70, 32, 7, C_ROW_SEL); rrectLine(85, 232, 70, 32, 7, C_AMBER);
    textC(120, 252, trEn("OYNA", "PLAY"), F_LABEL, C_AMBER);
    rrect(162, 232, 70, 32, 7, pet.sleeping ? rgb(0x231438) : C_ROW_SEL); rrectLine(162, 232, 70, 32, 7, C_PURPLE);
    textC(197, 252, pet.sleeping ? trEn("UYAN", "WAKE") : trEn("UYU", "SLEEP"), F_LABEL, C_PURPLE);

    // Footer (y=272..308): < | SEV | +SU | >
    rrect(8, 272, 36, 36, 8, C_ROW); textC(26, 294, "<", F_BODY_B, C_MUTED);
    rrect(50, 272, 62, 36, 8, C_ROW_SEL); rrectLine(50, 272, 62, 36, 8, C_RED);
    textC(81, 294, trEn("SEV", "PET"), F_LABEL, C_RED);
    rrect(118, 272, 72, 36, 8, rgb(0x0D2434)); rrectLine(118, 272, 72, 36, 8, C_CYAN);
    textC(154, 294, trEn("+250ml", "+H2O"), F_LABEL, C_CYAN);
    rrect(196, 272, 36, 36, 8, C_ROW); textC(214, 294, ">", F_BODY_B, C_TEXT);
    return;
  }

  // Left cozy pixel room arena (x=8..198, y=26..188)
  const uint16_t wallCol = pet.sleeping ? rgb(0x111524) : rgb(0x1C1E26);
  const uint16_t floorCol = pet.sleeping ? rgb(0x1A2033) : rgb(0x2B2823);
  rrect(8, 26, 190, 162, 10, wallCol);
  rect(10, 146, 186, 40, floorCol);
  rrectLine(8, 26, 190, 162, 10, C_TRACK);

  // Cozy window reacting to time / PC temperature
  const int cpuT = g_state["pc"]["cpu_temp"] | 48;
  const int hr = g_state["dt"]["h"] | 14;
  const bool nightHr = (hr >= 22 || hr < 6);
  rrect(22, 38, 42, 34, 4, nightHr ? rgb(0x0D1B3E) : rgb(0x1D4E73));
  rrectLine(22, 38, 42, 34, 4, C_SOFT);
  if (nightHr) {
    circle(36, 52, 5, C_AMBER);
    circle(38, 50, 4, rgb(0x0D1B3E));
  } else {
    circle(48, 48, 5, C_AMBER);
  }

  // Tamagotchi-only mascot selector pill (independent of Home & Face screens)
  const PetMascotDef& pmDef = PET_MASCOTS[pet.mascotIdx % 9];
  rrect(88, 32, 104, 21, 6, C_ROW_SEL);
  rrectLine(88, 32, 104, 21, 6, C_CYAN);
  char mBtn[24];
  snprintf(mBtn, sizeof(mBtn), "%s >", pmDef.name);
  textFit(94, 46, mBtn, F_LABEL, C_CYAN, 92);

  // Pet walking / bouncing animation (strictly uses Tamagotchi's chosen mascot)
  const char* app = pmDef.app;
  Mood pm = MOOD_IDLE;
  const uint32_t now = millis();
  if (pet.sleeping) pm = MOOD_SLEEP;
  else if (now < pet.heartUntil || now < pet.playUntil || now < pet.eatUntil || now < pet.drinkUntil) pm = MOOD_HAPPY;
  else if (pet.hunger < 30 || pet.energy < 25) pm = MOOD_WAITING;

  int pxOff = 0;
  if (!pet.sleeping) {
    static const int8_t WALK[] = {-12, -6, 0, 8, 16, 12, 4, -6};
    pxOff = WALK[(ctx.frame / 2) % 8];
  }
  const int mx = 74 + pxOff;
  const int my = (now < pet.playUntil && (ctx.frame % 2)) ? 82 : 90;
  mascotDraw(mx, my, 56, app, pm, ctx.frame, C_BG, nullptr);

  // Daily-event reactions in cozy room
  const int wCode = g_state["weather"]["code"] | 0;
  const bool isPrecip = (wCode >= 4);
  JsonObjectConst sp = g_state["sports"];
  const bool spWin = (!sp["live"].isNull() && (sp["live"]["active"] | false) &&
                      ((sp["live"]["fav_sc"] | 0) >= (sp["live"]["opp_sc"] | 0))) ||
                     (!sp["last3"].isNull() && !strcmp(jstr(sp["last3"][0]["res"], ""), "W"));
  const bool mktUp = (!g_state["market"]["main"].isNull() && (g_state["market"]["main"]["up"] | false));

  if (spWin && !pet.sleeping) {
    // Mini black-white waving team pennant
    const int fx = mx - 14;
    const int fy = my + 12 + ((ctx.frame % 2) ? 0 : 1);
    rect(fx, fy, 1, 26, C_SOFT);
    rect(fx + 1, fy, 11, 5, C_TEXT);
    rect(fx + 1, fy + 5, 11, 5, rgb(0x111115));
    rrectLine(fx + 1, fy, 11, 10, 1, C_SOFT);
  }
  if (mktUp && !pet.sleeping) {
    // Floating market coin sparkle
    const int cx2 = mx + 60;
    const int cy2 = my + 48 - (ctx.frame % 2) * 3;
    circle(cx2, cy2, 6, C_AMBER);
    textC(cx2, cy2 + 4, "$", F_SMALL, rgb(0x181000));
  }
  if (isPrecip && !pet.sleeping) {
    // Mini cozy umbrella above corner
    circle(32, 86, 10, C_CYAN);
    rect(21, 86, 22, 11, wallCol);
    rect(32, 86, 1, 14, C_SOFT);
  }

  // Sweat drops, eating, playing, drinking water, sleeping, or stretch reminder
  if (cpuT >= 75 && !pet.sleeping) {
    rrect(mx + 56, my + 8, 4, 8, 2, C_CYAN);
    textFit(14, 178, trEn("Sıcak! Soğut beni", "Hot PC!"), F_SMALL, C_AMBER, 160);
  } else if (now < pet.drinkUntil) {
    rrect(mx + 56, my + 30, 10, 14, 2, C_CYAN);
    rrectLine(mx + 56, my + 30, 10, 14, 2, C_TEXT);
    text(mx + 10, my - 4, "+250ml SU", F_LABEL, C_CYAN);
  } else if (now < pet.eatUntil) {
    rrect(mx + 22, my + 56, 18, 10, 4, C_CLAY);
    circle(mx + 31, my + 54, 4, C_AMBER);
    text(mx + 14, my - 4, "+TOK", F_LABEL, C_GREEN);
  } else if (now < pet.playUntil) {
    const int bx = mx + 54 + ((ctx.frame % 2) ? 6 : -2);
    const int by = my + ((ctx.frame % 2) ? 18 : 42);
    circle(bx, by, 7, C_CYAN);
    circle(bx - 2, by - 2, 2, C_TEXT);
  } else if (now < pet.heartUntil) {
    text(mx + 22, my - 2, "<3", F_MED, C_RED);
    text(mx + 44, my + 6, "+", F_LABEL, C_GREEN);
  } else if (pet.sleeping) {
    text(mx + 48, my + 8, (ctx.frame % 2) ? "Zzz..." : "Zz", F_BODY_B, C_PURPLE);
  } else if ((ctx.frame % 18) >= 13 && pet.waterMl < 2500) {
    textFit(14, 178, trEn("Su iç & biraz esne!", "Drink water & stretch!"), F_SMALL, C_CYAN, 178);
  } else {
    char xpStr[32];
    snprintf(xpStr, sizeof(xpStr), "XP %u/100 · %s", pet.xp, pet.hunger > 45 ? trEn("Keyifli", "Happy") : trEn("Acıktı", "Hungry"));
    textFit(16, 178, xpStr, F_SMALL, C_SOFT, 172);
  }

  // Right status & action panel (x=204..312)
  rrect(204, 26, 108, 72, 9, C_PANEL);
  text(211, 37, trEn("TOKLUK", "HUNGER"), F_SMALL, C_MUTED);
  bar(211, 39, 94, 4, pet.hunger, pet.hunger < 30 ? C_RED : C_GREEN, C_TRACK);
  text(211, 53, trEn("MUTLULUK", "HAPPY"), F_SMALL, C_MUTED);
  bar(211, 55, 94, 4, pet.happy, C_AMBER, C_TRACK);
  text(211, 69, trEn("ENERJİ", "ENERGY"), F_SMALL, C_MUTED);
  bar(211, 71, 94, 4, pet.energy, C_GREEN, C_TRACK);
  char wStr[20];
  snprintf(wStr, sizeof(wStr), "%s %u/2500", trEn("SU", "H2O"), (unsigned)pet.waterMl);
  textFit(211, 86, wStr, F_SMALL, C_CYAN, 94);
  const int wPct = constrain((int)(pet.waterMl * 100L / 2500L), 0, 100);
  bar(211, 88, 94, 4, wPct, C_CYAN, C_TRACK);

  rrect(204, 103, 108, 26, 7, C_ROW_SEL);
  rrectLine(204, 103, 108, 26, 7, C_GREEN);
  textC(258, 120, trEn("BESLE", "FEED"), F_LABEL, C_GREEN);

  rrect(204, 133, 108, 26, 7, C_ROW_SEL);
  rrectLine(204, 133, 108, 26, 7, C_AMBER);
  textC(258, 150, trEn("OYNA", "PLAY"), F_LABEL, C_AMBER);

  rrect(204, 163, 108, 25, 7, pet.sleeping ? rgb(0x231438) : C_ROW_SEL);
  rrectLine(204, 163, 108, 25, 7, C_PURPLE);
  textC(258, 180, pet.sleeping ? trEn("UYANDIR", "WAKE UP") : trEn("UYU", "SLEEP"), F_LABEL, C_PURPLE);

  // Footer: < | SEV <3 | +250ml SU | >
  rrect(8, 194, 44, 32, 8, C_ROW);
  textC(30, 214, "<", F_BODY_B, C_MUTED);
  rrect(58, 194, 76, 32, 8, C_ROW_SEL);
  rrectLine(58, 194, 76, 32, 8, C_RED);
  textC(96, 214, trEn("SEV <3", "PET <3"), F_LABEL, C_RED);
  rrect(140, 194, 116, 32, 8, rgb(0x0D2434));
  rrectLine(140, 194, 116, 32, 8, C_CYAN);
  textC(198, 214, trEn("+250ml SU", "+250ml H2O"), F_LABEL, C_CYAN);
  rrect(262, 194, 50, 32, 8, C_ROW);
  textC(287, 214, ">", F_BODY_B, C_TEXT);
}

bool extrasTouchPet(int x, int y, uint32_t now, Preferences& prefs, const char*& toastOut) {
  if (isPortrait()) {
    if (y >= 268) {
      if (x >= 46 && x < 115) {
        pet.sleeping = false;
        pet.happy = min<int16_t>(100, pet.happy + 7);
        pet.heartUntil = now + 2200;
        addPetXp(8, prefs);
        toastOut = trEn("Sevildi! +8 XP", "Petted! +8 XP");
        return true;
      }
      if (x >= 115 && x < 194) {
        pet.sleeping = false;
        pet.waterMl = min<uint16_t>(4000, pet.waterMl + 250);
        pet.energy = min<int16_t>(100, pet.energy + 5);
        pet.happy = min<int16_t>(100, pet.happy + 4);
        pet.drinkUntil = now + 2400;
        addPetXp(12, prefs);
        toastOut = trEn("+250ml su içildi! +12 XP", "+250ml water! +12 XP");
        return true;
      }
      return false;
    }
    if (y < 164) {
      if (x >= 118 && y < 60) {
        pet.mascotIdx = (pet.mascotIdx + 1) % 9;
        prefs.putUChar("pet_m", pet.mascotIdx);
        toastOut = PET_MASCOTS[pet.mascotIdx].name;
        return true;
      }
      pet.sleeping = false;
      pet.happy = min<int16_t>(100, pet.happy + 6);
      pet.heartUntil = now + 2200;
      addPetXp(6, prefs);
      toastOut = trEn("Sevildi! +6 XP", "Petted! +6 XP");
      return true;
    }
    if (y >= 228) {
      if (x < 82) {
        pet.sleeping = false;
        pet.hunger = min<int16_t>(100, pet.hunger + 22);
        pet.energy = min<int16_t>(100, pet.energy + 4);
        pet.eatUntil = now + 2400;
        addPetXp(10, prefs);
        toastOut = trEn("Beslendi! +10 XP", "Fed! +10 XP");
        return true;
      }
      if (x < 158) {
        if (pet.energy < 12) { toastOut = trEn("Çok yorgun, uyut!", "Too tired, sleep!"); return true; }
        pet.sleeping = false;
        pet.happy = min<int16_t>(100, pet.happy + 18);
        pet.energy = max<int16_t>(5, pet.energy - 10);
        pet.hunger = max<int16_t>(5, pet.hunger - 5);
        pet.playUntil = now + 2600;
        addPetXp(15, prefs);
        toastOut = trEn("Oynandı! +15 XP", "Played! +15 XP");
        return true;
      }
      pet.sleeping = !pet.sleeping;
      pet.lastDecayMs = now;
      toastOut = pet.sleeping ? trEn("Uyku modu...", "Sleeping...") : trEn("Uyandı!", "Awake!");
      return true;
    }
    return true;
  }
  if (y >= 190) {
    if (x >= 56 && x < 137) {
      pet.sleeping = false;
      pet.happy = min<int16_t>(100, pet.happy + 7);
      pet.heartUntil = now + 2200;
      addPetXp(8, prefs);
      toastOut = trEn("Sevildi! +8 XP", "Petted! +8 XP");
      return true;
    }
    if (x >= 137 && x < 260) {
      pet.sleeping = false;
      pet.waterMl = min<uint16_t>(4000, pet.waterMl + 250);
      pet.energy = min<int16_t>(100, pet.energy + 5);
      pet.happy = min<int16_t>(100, pet.happy + 4);
      pet.drinkUntil = now + 2400;
      addPetXp(12, prefs);
      toastOut = trEn("+250ml su içildi! +12 XP", "+250ml water! +12 XP");
      return true;
    }
    return false;
  }
  if (x < 200) {
    if (x >= 84 && y < 58) {
      pet.mascotIdx = (pet.mascotIdx + 1) % 9;
      prefs.putUChar("pet_m", pet.mascotIdx);
      toastOut = PET_MASCOTS[pet.mascotIdx].name;
      return true;
    }
    pet.sleeping = false;
    pet.happy = min<int16_t>(100, pet.happy + 6);
    pet.heartUntil = now + 2200;
    addPetXp(6, prefs);
    toastOut = trEn("Sevildi! +6 XP", "Petted! +6 XP");
    return true;
  }
  if (y < 130) {
    pet.sleeping = false;
    pet.hunger = min<int16_t>(100, pet.hunger + 22);
    pet.energy = min<int16_t>(100, pet.energy + 4);
    pet.eatUntil = now + 2400;
    addPetXp(10, prefs);
    toastOut = trEn("Beslendi! +10 XP", "Fed! +10 XP");
    return true;
  }
  if (y < 160) {
    if (pet.energy < 12) {
      toastOut = trEn("Çok yorgun, uyut!", "Too tired, sleep!");
      return true;
    }
    pet.sleeping = false;
    pet.happy = min<int16_t>(100, pet.happy + 18);
    pet.energy = max<int16_t>(5, pet.energy - 10);
    pet.hunger = max<int16_t>(5, pet.hunger - 5);
    pet.playUntil = now + 2600;
    addPetXp(15, prefs);
    toastOut = trEn("Oynandı! +15 XP", "Played! +15 XP");
    return true;
  }
  pet.sleeping = !pet.sleeping;
  pet.lastDecayMs = now;
  toastOut = pet.sleeping ? trEn("Uyku modu...", "Sleeping...") : trEn("Uyandı!", "Awake!");
  return true;
}

// ---------------------------------------------------------------------------
//  Mini Games Tick / Draw / Touch
// ---------------------------------------------------------------------------
static void triggerRollDice(uint32_t now) {
  gm.diceRollUntil = now + 520;
  gm.d1 = 1 + (esp_random() % 6);
  gm.d2 = 1 + (esp_random() % 6);
}

static void triggerRollRpg(uint32_t now) {
  static const uint16_t SIDES[7] = {4, 6, 8, 10, 12, 20, 100};
  const uint16_t mx = SIDES[gm.rpgIdx % 7];
  gm.rpgRollUntil = now + 480;
  gm.rpgVal = 1 + (esp_random() % mx);
}

static void triggerCoinFlip(uint32_t now) {
  gm.coinUntil = now + 550;
  gm.coinHeads = (esp_random() & 1) == 0;
  if (gm.coinHeads) gm.headsCnt++;
  else gm.tailsCnt++;
}

static void triggerWheelSpin() {
  gm.wheelSpinning = true;
  gm.wheelVel = 0.42f + (esp_random() % 28) * 0.012f;
  gm.wheelWinner = -1;
}

void extrasTickGames(uint32_t now, Preferences& prefs, bool& forceRender) {
  if (gm.tab == GT_DICE && now < gm.diceRollUntil) {
    gm.d1 = 1 + (esp_random() % 6);
    gm.d2 = 1 + (esp_random() % 6);
    forceRender = true;
  } else if (gm.tab == GT_RPG && now < gm.rpgRollUntil) {
    static const uint16_t SIDES[7] = {4, 6, 8, 10, 12, 20, 100};
    gm.rpgVal = 1 + (esp_random() % SIDES[gm.rpgIdx % 7]);
    forceRender = true;
  } else if (gm.tab == GT_WHEEL && gm.wheelSpinning) {
    gm.wheelAngle += gm.wheelVel;
    if (gm.wheelAngle >= 6.2831853f) gm.wheelAngle -= 6.2831853f;
    gm.wheelVel *= 0.935f;
    if (gm.wheelVel < 0.012f) {
      gm.wheelVel = 0.0f;
      gm.wheelSpinning = false;
      JsonArrayConst opts = g_state["wheel"].as<JsonArrayConst>();
      const int cnt = (!opts.isNull() && opts.size() >= 2) ? min<int>(8, opts.size()) : 6;
      // Top pointer is at -PI/2 (270 deg). Find sector under pointer
      float rel = fmodf(4.71238898f - gm.wheelAngle + 12.56637f, 6.2831853f);
      gm.wheelWinner = constrain(static_cast<int>(rel * cnt / 6.2831853f), 0, cnt - 1);
    }
    forceRender = true;
  } else if (gm.tab == GT_REACT && gm.reactState == 1 && now >= gm.reactTargetMs) {
    gm.reactState = 2;
    gm.reactGoMs = now;
    forceRender = true;
  }
  (void)prefs;
}

static void drawDieFace(int x, int y, int sz, int val) {
  rrect(x, y, sz, sz, 10, C_TEXT);
  rrectLine(x, y, sz, sz, 10, C_SOFT);
  const int p1 = sz / 4;
  const int p2 = sz / 2;
  const int p3 = sz - p1;
  const int pr = max(4, sz / 11);
  auto pip = [&](int px, int py) { circle(x + px, y + py, pr, C_BG); };
  if (val == 1 || val == 3 || val == 5) pip(p2, p2);
  if (val >= 2) { pip(p1, p1); pip(p3, p3); }
  if (val >= 4) { pip(p3, p1); pip(p1, p3); }
  if (val == 6) { pip(p1, p2); pip(p3, p2); }
}

static const char* wheelOption(int idx, char* buf, size_t n) {
  static const char* DEF_W[6] = {"Pizza", "Burger", "Tavuk", "Makarna", "Suşi", "Ev Yemeği"};
  JsonArrayConst opts = g_state["wheel"].as<JsonArrayConst>();
  if (!opts.isNull() && idx < static_cast<int>(opts.size())) {
    strlcpy(buf, jstr(opts[idx], DEF_W[idx % 6]), n);
  } else {
    strlcpy(buf, DEF_W[idx % 6], n);
  }
  return buf;
}

void extrasDrawGames(const UiCtx& ctx) {
  drawTopHeader(ctx, L().gamesTitle, C_AMBER);

  if (isPortrait()) {
    static const char* TABS_TR[5] = {"ZAR", "RPG", "TURA", "ÇARK", "REFL"};
    static const char* TABS_EN[5] = {"DICE", "RPG", "COIN", "WHL", "RCT"};
    for (int i = 0; i < 5; i++) {
      const int x = 6 + i * 46;
      const bool act = (gm.tab == i);
      rrect(x, 26, 43, 22, 5, act ? C_AMBER : C_PANEL);
      textC(x + 21, 41, trEn(TABS_TR[i], TABS_EN[i]), F_SMALL, act ? C_BG : C_SOFT);
    }
    if (gm.tab == GT_DICE) {
      rrect(8, 54, 224, 210, 10, C_PANEL);
      if (gm.twoDice) {
        drawDieFace(34, 80, 76, gm.d1);
        drawDieFace(130, 80, 76, gm.d2);
        char sumStr[16];
        snprintf(sumStr, sizeof(sumStr), "%s: %d", trEn("TOPLAM", "SUM"), gm.d1 + gm.d2);
        textC(120, 206, sumStr, F_XL, C_AMBER);
      } else {
        drawDieFace(76, 86, 88, gm.d1);
      }
      textC(120, 246, trEn("Atmak için dokun", "Tap to roll"), F_SMALL, C_MUTED);
    } else if (gm.tab == GT_RPG) {
      static const char* LBLS[7] = {"D4", "D6", "D8", "D10", "D12", "D20", "D100"};
      static const uint16_t SIDES[7] = {4, 6, 8, 10, 12, 20, 100};
      for (int i = 0; i < 7; i++) {
        const int x = 6 + i * 33;
        const bool sel = (gm.rpgIdx == i);
        rrect(x, 54, 31, 22, 4, sel ? C_PURPLE : C_PANEL);
        textC(x + 15, 69, LBLS[i], F_SMALL, sel ? C_BG : C_TEXT);
      }
      const uint16_t mx = SIDES[gm.rpgIdx % 7];
      const bool crit = (gm.rpgVal == mx), fum = (gm.rpgVal == 1);
      const uint16_t pcol = crit ? C_AMBER : (fum ? C_RED : C_PURPLE);
      rrect(8, 82, 224, 182, 10, C_PANEL);
      const int cx = 120, cy = 156, r = 46;
      const int polyN = (gm.rpgIdx == 0) ? 3 : ((gm.rpgIdx == 1) ? 4 : ((gm.rpgIdx == 5) ? 6 : 8));
      for (int i = 0; i < polyN; i++) {
        float a0 = -1.5708f + i * 6.28318f / polyN, a1 = -1.5708f + (i + 1) * 6.28318f / polyN;
        line(cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, pcol);
      }
      char vb[16]; snprintf(vb, sizeof(vb), "%u", gm.rpgVal);
      textC(cx, cy + 8, vb, F_XXL, pcol);
      textC(120, 236, crit ? trEn("KRİTİK!", "CRIT!") : (fum ? trEn("KRİTİK HATA!", "FUMBLE!") : LBLS[gm.rpgIdx]), F_BODY_B, pcol);
    } else if (gm.tab == GT_COIN) {
      const bool flip = millis() < gm.coinUntil;
      rrect(8, 54, 224, 210, 10, C_PANEL);
      const int rx = flip ? (12 + ((ctx.frame % 3) * 14)) : 48;
      rrect(120 - rx, 88, rx * 2, 96, rx, gm.coinHeads ? C_AMBER : C_CYAN);
      rrectLine(120 - rx, 88, rx * 2, 96, rx, C_TEXT);
      if (!flip) textC(120, 142, gm.coinHeads ? trEn("YAZI", "HEADS") : trEn("TURA", "TAILS"), F_LARGE, C_BG);
      char cntStr[40];
      snprintf(cntStr, sizeof(cntStr), "%s:%u  ·  %s:%u", trEn("Yazı", "H"), gm.headsCnt, trEn("Tura", "T"), gm.tailsCnt);
      textC(120, 232, cntStr, F_BODY, C_SOFT);
    } else if (gm.tab == GT_WHEEL) {
      JsonArrayConst opts = g_state["wheel"].as<JsonArrayConst>();
      const int cnt = (!opts.isNull() && opts.size() >= 2) ? min<int>(8, opts.size()) : 6;
      const uint16_t WCOLS[8] = { C_CLAY, C_CYAN, C_GREEN, C_AMBER, C_PURPLE, C_RED, rgb(0xEC4899), rgb(0x14B8A6) };
      const int cx = 120, cy = 126, rad = 60;
      circle(cx, cy, rad + 2, C_TRACK);
      circle(cx, cy, rad, C_PANEL);
      const float slice = 6.2831853f / cnt;
      for (int i = 0; i < cnt; i++) {
        float a0 = gm.wheelAngle + i * slice, am = a0 + slice * 0.5f;
        line(cx, cy, cx + lroundf(cosf(a0) * rad), cy + lroundf(sinf(a0) * rad), C_SOFT);
        circle(cx + lroundf(cosf(am) * (rad * 0.62f)), cy + lroundf(sinf(am) * (rad * 0.62f)), 11, WCOLS[i % 8]);
        char num[4]; snprintf(num, sizeof(num), "%d", i + 1);
        textC(cx + lroundf(cosf(am) * (rad * 0.62f)), cy + lroundf(sinf(am) * (rad * 0.62f)) + 4, num, F_LABEL, C_BG);
      }
      circle(cx, cy, 10, C_TEXT);
      rect(cx - 4, cy - rad - 5, 8, 9, C_RED);
      rrect(8, 198, 224, 66, 9, C_PANEL);
      if (gm.wheelWinner >= 0) {
        char wb[28]; wheelOption(gm.wheelWinner, wb, sizeof(wb));
        rrect(16, 206, 208, 34, 7, WCOLS[gm.wheelWinner % 8]);
        textC(120, 228, wb, F_MED, C_BG);
        textC(120, 256, trEn("Tekrar çevirmek için dokun", "Tap to spin again"), F_SMALL, C_MUTED);
      } else {
        textC(120, 236, gm.wheelSpinning ? trEn("DÖNÜYOR...", "SPINNING...") : trEn("Çevirmek için dokun", "Tap to spin"), F_BODY_B, C_AMBER);
      }
    } else {
      uint16_t boxBg = C_PANEL, boxBd = C_CYAN;
      if (gm.reactState == 1) { boxBg = rgb(0x451218); boxBd = C_RED; }
      else if (gm.reactState == 2) { boxBg = rgb(0x166534); boxBd = C_GREEN; }
      else if (gm.reactState == 4) { boxBg = rgb(0x452A0A); boxBd = C_AMBER; }
      rrect(8, 54, 224, 210, 10, boxBg);
      rrectLine(8, 54, 224, 210, 10, boxBd);
      if (gm.reactState == 0) { textC(120, 144, trEn("REFLEKS TESTİ", "REACTION TEST"), F_LARGE, C_TEXT); textC(120, 170, trEn("Başlamak için dokun", "Tap to start"), F_BODY, C_MUTED); }
      else if (gm.reactState == 1) { textC(120, 150, trEn("YEŞİLİ BEKLE...", "WAIT GREEN..."), F_LARGE, C_RED); }
      else if (gm.reactState == 2) { textC(120, 158, trEn("ŞİMDİ BAS!", "TAP NOW!"), F_XXL, C_TEXT); }
      else if (gm.reactState == 3) { char res[24]; snprintf(res, sizeof(res), "%u ms", gm.reactLastMs); textC(120, 152, res, F_XXL, C_CYAN); }
      else { textC(120, 150, trEn("ÇOK ERKEN!", "TOO SOON!"), F_LARGE, C_AMBER); }
      char bestStr[32];
      if (gm.reactBestMs < 999) snprintf(bestStr, sizeof(bestStr), "%s: %u ms", trEn("REKOR", "BEST"), gm.reactBestMs);
      else snprintf(bestStr, sizeof(bestStr), "%s: --", trEn("REKOR", "BEST"));
      textC(120, 242, bestStr, F_LABEL, C_AMBER);
    }
    rrect(8, 272, 68, 36, 8, C_ROW); textC(42, 294, "<", F_BODY_B, C_MUTED);
    rrect(82, 272, 76, 36, 8, C_ROW_SEL); rrectLine(82, 272, 76, 36, 8, C_AMBER);
    textC(120, 294, gm.tab == GT_DICE ? (gm.twoDice ? "2 ZAR" : "1 ZAR") : (gm.tab == GT_WHEEL ? trEn("ÇEVİR", "SPIN") : (gm.tab == GT_REACT ? trEn("SIFIRLA", "RESET") : trEn("AT!", "ROLL!"))), F_LABEL, C_AMBER);
    rrect(164, 272, 68, 36, 8, C_ROW); textC(198, 294, ">", F_BODY_B, C_TEXT);
    return;
  }

  // 5 Top Mode Tabs (y=25..45)
  static const char* TABS_TR[5] = {"ZAR", "RPG", "TURA", "ÇARK", "REFLEKS"};
  static const char* TABS_EN[5] = {"DICE", "RPG", "COIN", "WHEEL", "REACT"};
  for (int i = 0; i < 5; i++) {
    const int x = 6 + i * 62;
    const bool act = (gm.tab == i);
    rrect(x, 25, 58, 21, 5, act ? C_AMBER : C_PANEL);
    textC(x + 29, 39, trEn(TABS_TR[i], TABS_EN[i]), F_LABEL, act ? C_BG : C_SOFT);
  }

  if (gm.tab == GT_DICE) {
    rrect(8, 52, 304, 134, 10, C_PANEL);
    if (gm.twoDice) {
      drawDieFace(56, 68, 76, gm.d1);
      drawDieFace(148, 68, 76, gm.d2);
      char sumStr[16];
      snprintf(sumStr, sizeof(sumStr), "%d", gm.d1 + gm.d2);
      textC(268, 92, trEn("TOPLAM", "SUM"), F_SMALL, C_MUTED);
      textC(268, 126, sumStr, F_XXL, C_AMBER);
    } else {
      drawDieFace(116, 66, 88, gm.d1);
      textC(160, 174, trEn("Atmak için zara dokun", "Tap die to roll"), F_SMALL, C_MUTED);
    }
    if (gm.twoDice) textC(140, 174, trEn("Atmak için zarına dokun", "Tap dice to roll"), F_SMALL, C_MUTED);
    rrect(8, 194, 96, 32, 8, C_ROW);
    textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(110, 194, 100, 32, 8, C_ROW_SEL);
    rrectLine(110, 194, 100, 32, 8, C_AMBER);
    textC(160, 214, gm.twoDice ? trEn("MOD: 2 ZAR", "MODE: 2D6") : trEn("MOD: 1 ZAR", "MODE: 1D6"), F_LABEL, C_AMBER);
    rrect(216, 194, 96, 32, 8, C_ROW);
    textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  if (gm.tab == GT_RPG) {
    static const char* LBLS[7] = {"D4", "D6", "D8", "D10", "D12", "D20", "D100"};
    static const uint16_t SIDES[7] = {4, 6, 8, 10, 12, 20, 100};
    for (int i = 0; i < 7; i++) {
      const int x = 6 + i * 44;
      const bool sel = (gm.rpgIdx == i);
      rrect(x, 52, 41, 22, 5, sel ? C_PURPLE : C_PANEL);
      textC(x + 20, 67, LBLS[i], F_LABEL, sel ? C_BG : C_TEXT);
    }
    const uint16_t mx = SIDES[gm.rpgIdx % 7];
    const bool crit = (gm.rpgVal == mx);
    const bool fum = (gm.rpgVal == 1);
    rrect(10, 80, 300, 106, 10, C_PANEL);
    // Draw glowing polygon outline
    const int cx = 100, cy = 133, r = 40;
    const uint16_t pcol = crit ? C_AMBER : (fum ? C_RED : C_PURPLE);
    const int polyN = (gm.rpgIdx == 0) ? 3 : ((gm.rpgIdx == 1) ? 4 : ((gm.rpgIdx == 5) ? 6 : 8));
    for (int i = 0; i < polyN; i++) {
      float a0 = -1.5708f + i * 6.28318f / polyN;
      float a1 = -1.5708f + (i + 1) * 6.28318f / polyN;
      line(cx + cosf(a0) * r, cy + sinf(a0) * r, cx + cosf(a1) * r, cy + sinf(a1) * r, pcol);
    }
    char vb[16];
    snprintf(vb, sizeof(vb), "%u", gm.rpgVal);
    textC(cx, cy + 8, vb, F_XL, pcol);
    textC(228, 118, LBLS[gm.rpgIdx], F_MED, C_MUTED);
    textC(228, 146, crit ? trEn("KRİTİK!", "CRIT MAX!") : (fum ? trEn("KRİTİK HATA!", "FUMBLE 1!") : trEn("Tekrar için dokun", "Tap to roll")),
          F_BODY_B, crit ? C_AMBER : (fum ? C_RED : C_SOFT));

    rrect(8, 194, 96, 32, 8, C_ROW);
    textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(110, 194, 100, 32, 8, C_ROW_SEL);
    rrectLine(110, 194, 100, 32, 8, C_PURPLE);
    textC(160, 214, trEn("ZAR AT!", "ROLL!"), F_BODY_B, C_PURPLE);
    rrect(216, 194, 96, 32, 8, C_ROW);
    textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  if (gm.tab == GT_COIN) {
    const uint32_t now = millis();
    const bool flip = now < gm.coinUntil;
    rrect(8, 52, 304, 134, 10, C_PANEL);
    const int rx = flip ? (12 + ((ctx.frame % 3) * 14)) : 44;
    rrect(160 - rx, 70, rx * 2, 88, rx, gm.coinHeads ? C_AMBER : C_CYAN);
    rrectLine(160 - rx, 70, rx * 2, 88, rx, C_TEXT);
    if (!flip) {
      textC(160, 120, gm.coinHeads ? trEn("YAZI", "HEADS") : trEn("TURA", "TAILS"), F_LARGE, C_BG);
    }
    char cntStr[40];
    snprintf(cntStr, sizeof(cntStr), "%s:%u  ·  %s:%u", trEn("Yazı", "H"), gm.headsCnt, trEn("Tura", "T"), gm.tailsCnt);
    textC(160, 178, cntStr, F_SMALL, C_SOFT);

    rrect(8, 194, 96, 32, 8, C_ROW);
    textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(110, 194, 100, 32, 8, C_ROW_SEL);
    rrectLine(110, 194, 100, 32, 8, C_AMBER);
    textC(160, 214, trEn("FIRLAT!", "FLIP!"), F_BODY_B, C_AMBER);
    rrect(216, 194, 96, 32, 8, C_ROW);
    textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  if (gm.tab == GT_WHEEL) {
    JsonArrayConst opts = g_state["wheel"].as<JsonArrayConst>();
    const int cnt = (!opts.isNull() && opts.size() >= 2) ? min<int>(8, opts.size()) : 6;
    static const uint16_t WCOLS[8] = {
      C_CLAY, C_CYAN, C_GREEN, C_AMBER, C_PURPLE, C_RED, rgb(0xEC4899), rgb(0x14B8A6)
    };
    const int cx = 86, cy = 118, rad = 58;
    // Draw spinning wheel outer + colored radial spokes & dots
    circle(cx, cy, rad + 2, C_TRACK);
    circle(cx, cy, rad, C_PANEL);
    const float slice = 6.2831853f / cnt;
    for (int i = 0; i < cnt; i++) {
      float a0 = gm.wheelAngle + i * slice;
      float am = a0 + slice * 0.5f;
      line(cx, cy, cx + lroundf(cosf(a0) * rad), cy + lroundf(sinf(a0) * rad), C_SOFT);
      circle(cx + lroundf(cosf(am) * (rad * 0.62f)), cy + lroundf(sinf(am) * (rad * 0.62f)), 11, WCOLS[i % 8]);
      char num[4];
      snprintf(num, sizeof(num), "%d", i + 1);
      textC(cx + lroundf(cosf(am) * (rad * 0.62f)), cy + lroundf(sinf(am) * (rad * 0.62f)) + 4, num, F_LABEL, C_BG);
    }
    circle(cx, cy, 10, C_TEXT);
    // Top red pointer
    rect(cx - 4, cy - rad - 5, 8, 9, C_RED);

    // Right options & winner panel
    rrect(158, 52, 154, 134, 9, C_PANEL);
    if (gm.wheelWinner >= 0) {
      char wb[28];
      wheelOption(gm.wheelWinner, wb, sizeof(wb));
      rrect(164, 58, 142, 34, 6, WCOLS[gm.wheelWinner % 8]);
      textFit(170, 79, wb, F_MED, C_BG, 130);
    } else {
      textC(235, 76, gm.wheelSpinning ? trEn("DÖNÜYOR...", "SPINNING...") : trEn("KARAR ÇARKI", "DECISION WHEEL"), F_BODY_B, C_AMBER);
    }
    for (int i = 0; i < cnt; i++) {
      const int rx = (i % 2 == 0) ? 164 : 239;
      const int ry = 98 + (i / 2) * 21;
      char ob[16];
      wheelOption(i, ob, sizeof(ob));
      rrect(rx, ry, 70, 18, 4, (i == gm.wheelWinner) ? WCOLS[i % 8] : C_ROW_SEL);
      textFit(rx + 4, ry + 13, ob, F_SMALL, (i == gm.wheelWinner) ? C_BG : C_SOFT, 62);
    }

    rrect(8, 194, 96, 32, 8, C_ROW);
    textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(110, 194, 100, 32, 8, C_ROW_SEL);
    rrectLine(110, 194, 100, 32, 8, C_GREEN);
    textC(160, 214, trEn("ÇEVİR!", "SPIN!"), F_BODY_B, C_GREEN);
    rrect(216, 194, 96, 32, 8, C_ROW);
    textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  // GT_REACT: Reaction Speed Test (ms)
  uint16_t boxBg = C_PANEL, boxBd = C_CYAN;
  if (gm.reactState == 1) { boxBg = rgb(0x451218); boxBd = C_RED; }
  else if (gm.reactState == 2) { boxBg = rgb(0x166534); boxBd = C_GREEN; }
  else if (gm.reactState == 4) { boxBg = rgb(0x452A0A); boxBd = C_AMBER; }
  rrect(8, 52, 304, 134, 10, boxBg);
  rrectLine(8, 52, 304, 134, 10, boxBd);

  if (gm.reactState == 0) {
    textC(160, 108, trEn("REFLEKS TESTİ", "REACTION TEST"), F_LARGE, C_TEXT);
    textC(160, 132, trEn("Başlamak için ekrana dokun", "Tap box to start"), F_BODY, C_MUTED);
  } else if (gm.reactState == 1) {
    textC(160, 114, trEn("YEŞİLİ BEKLE...", "WAIT FOR GREEN..."), F_LARGE, C_RED);
    textC(160, 138, trEn("Erken basma!", "Don't tap yet!"), F_SMALL, C_SOFT);
  } else if (gm.reactState == 2) {
    textC(160, 126, trEn("ŞİMDİ BAS!", "TAP NOW!"), F_XXL, C_TEXT);
  } else if (gm.reactState == 3) {
    char res[28];
    snprintf(res, sizeof(res), "%u ms", gm.reactLastMs);
    textC(160, 114, res, F_XXL, C_CYAN);
    textC(160, 144, trEn("Tekrar için dokun", "Tap to retry"), F_BODY, C_SOFT);
  } else {
    textC(160, 114, trEn("ÇOK ERKEN!", "TOO SOON!"), F_LARGE, C_AMBER);
    textC(160, 138, trEn("Tekrar denemek için dokun", "Tap to retry"), F_SMALL, C_SOFT);
  }
  char bestStr[32];
  if (gm.reactBestMs < 999) snprintf(bestStr, sizeof(bestStr), "%s: %u ms", trEn("REKOR", "BEST"), gm.reactBestMs);
  else snprintf(bestStr, sizeof(bestStr), "%s: --", trEn("REKOR", "BEST"));
  textC(160, 174, bestStr, F_LABEL, C_AMBER);

  rrect(8, 194, 96, 32, 8, C_ROW);
  textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
  rrect(110, 194, 100, 32, 8, C_ROW_SEL);
  textC(160, 214, trEn("SIFIRLA", "RESET"), F_LABEL, C_SOFT);
  rrect(216, 194, 96, 32, 8, C_ROW);
  textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
}

bool extrasTouchGames(int x, int y, uint32_t now, Preferences& prefs, const char*& toastOut) {
  if (isPortrait()) {
    if (y < 50) {
      const uint8_t nt = static_cast<uint8_t>(constrain((x - 6) / 46, 0, 4));
      gm.tab = nt;
      if (nt != GT_REACT) gm.reactState = 0;
      return true;
    }
    if (y >= 268) {
      if (x < 80 || x >= 162) return false;
      if (gm.tab == GT_DICE) { gm.twoDice = !gm.twoDice; triggerRollDice(now); toastOut = gm.twoDice ? "2D6" : "1D6"; }
      else if (gm.tab == GT_RPG) triggerRollRpg(now);
      else if (gm.tab == GT_COIN) triggerCoinFlip(now);
      else if (gm.tab == GT_WHEEL) triggerWheelSpin();
      else { gm.reactState = 0; gm.reactBestMs = 999; prefs.putUShort("g_best", 999); toastOut = trEn("Rekor sıfırlandı", "Best reset"); }
      return true;
    }
    if (gm.tab == GT_DICE) triggerRollDice(now);
    else if (gm.tab == GT_RPG) {
      if (y < 78) gm.rpgIdx = static_cast<uint8_t>(constrain((x - 6) / 33, 0, 6));
      triggerRollRpg(now);
    } else if (gm.tab == GT_COIN) triggerCoinFlip(now);
    else if (gm.tab == GT_WHEEL) triggerWheelSpin();
    else if (gm.tab == GT_REACT) {
      if (gm.reactState == 0 || gm.reactState == 3 || gm.reactState == 4) { gm.reactState = 1; gm.reactTargetMs = now + 1300 + (esp_random() % 2300); }
      else if (gm.reactState == 1) gm.reactState = 4;
      else if (gm.reactState == 2) {
        gm.reactLastMs = static_cast<uint16_t>(min<uint32_t>(now - gm.reactGoMs, 9999));
        gm.reactState = 3;
        if (gm.reactLastMs < gm.reactBestMs) { gm.reactBestMs = gm.reactLastMs; prefs.putUShort("g_best", gm.reactBestMs); toastOut = trEn("Yeni Rekor!", "New Best!"); }
      }
    }
    return true;
  }
  if (y < 48) {
    const uint8_t nt = static_cast<uint8_t>(constrain((x - 6) / 62, 0, 4));
    gm.tab = nt;
    if (nt != GT_REACT) gm.reactState = 0;
    return true;
  }
  if (y >= 190) {
    if (x < 108 || x >= 214) return false;
    // Bottom-center action per game
    if (gm.tab == GT_DICE) {
      gm.twoDice = !gm.twoDice;
      triggerRollDice(now);
      toastOut = gm.twoDice ? trEn("Mod: 2 Zar", "Mode: 2D6") : trEn("Mod: 1 Zar", "Mode: 1D6");
    } else if (gm.tab == GT_RPG) {
      triggerRollRpg(now);
    } else if (gm.tab == GT_COIN) {
      triggerCoinFlip(now);
    } else if (gm.tab == GT_WHEEL) {
      triggerWheelSpin();
    } else {
      gm.reactState = 0;
      gm.reactBestMs = 999;
      prefs.putUShort("g_best", 999);
      toastOut = trEn("Rekor sıfırlandı", "Best reset");
    }
    return true;
  }
  if (gm.tab == GT_DICE) {
    triggerRollDice(now);
  } else if (gm.tab == GT_RPG) {
    if (y < 76) {
      gm.rpgIdx = static_cast<uint8_t>(constrain((x - 6) / 44, 0, 6));
    }
    triggerRollRpg(now);
  } else if (gm.tab == GT_COIN) {
    triggerCoinFlip(now);
  } else if (gm.tab == GT_WHEEL) {
    triggerWheelSpin();
  } else if (gm.tab == GT_REACT) {
    if (gm.reactState == 0 || gm.reactState == 3 || gm.reactState == 4) {
      gm.reactState = 1;
      gm.reactTargetMs = now + 1300 + (esp_random() % 2300);
    } else if (gm.reactState == 1) {
      gm.reactState = 4;  // too early!
    } else if (gm.reactState == 2) {
      const uint32_t dt = now - gm.reactGoMs;
      gm.reactLastMs = static_cast<uint16_t>(min<uint32_t>(dt, 9999));
      gm.reactState = 3;
      if (gm.reactLastMs < gm.reactBestMs) {
        gm.reactBestMs = gm.reactLastMs;
        prefs.putUShort("g_best", gm.reactBestMs);
        toastOut = trEn("Yeni Rekor!", "New Best!");
      }
    }
  }
  return true;
}

// ---------------------------------------------------------------------------
//  Live Markets (SCR_MARKET): Top ~60% Hero + Chart + 5 TFs | Bottom ~40% Split
// ---------------------------------------------------------------------------
void extrasDrawMarket(const UiCtx& ctx) {
  drawTopHeader(ctx, L().marketTitle, C_CYAN);

  JsonObjectConst mk = g_state["market"];
  JsonObjectConst mainM = mk["main"];
  const char* tf = jstr(mk["tf"], "1d");
  const bool up = mainM["up"] | true;
  const uint16_t trCol = up ? C_GREEN : C_RED;

  if (isPortrait()) {
    rrect(6, 26, 228, 136, 9, C_PANEL);
    rrectLine(6, 26, 228, 136, 9, C_TRACK);
    textFit(14, 43, jstr(mainM["lbl"], "DOLAR"), F_BODY_B, C_SOFT, 88);
    const char* chg = jstr(mainM["chg"], "--");
    rrect(166, 30, 62, 18, 5, up ? rgb(0x163822) : rgb(0x3D1216));
    textC(197, 43, chg, F_LABEL, trCol);
    textFit(14, 68, jstr(mainM["val"], "--"), F_XL, C_TEXT, 212);

    const int gx0 = 14, gy0 = 76, gw = 172, gh = 54;
    hline(gx0, gy0 + gh / 2, gw, C_ROW_LINE);
    hline(gx0, gy0 + gh, gw, C_ROW_LINE);
    textR(228, 84, jstr(mainM["max"], ""), F_SMALL, C_MUTED);
    textR(228, 130, jstr(mainM["min"], ""), F_SMALL, C_MUTED);
    JsonArrayConst pts = mainM["pts"].as<JsonArrayConst>();
    const int pcnt = pts.isNull() ? 0 : static_cast<int>(pts.size());
    if (pcnt >= 2) {
      int prevX = gx0, prevY = gy0 + gh - (constrain(pts[0].as<int>(), 0, 100) * gh / 100);
      for (int i = 1; i < pcnt; i++) {
        const int cx = gx0 + (i * gw) / (pcnt - 1);
        const int cy = gy0 + gh - (constrain(pts[i].as<int>(), 0, 100) * gh / 100);
        line(prevX, prevY, cx, cy, trCol);
        line(prevX, prevY + 1, cx, cy + 1, trCol);
        prevX = cx; prevY = cy;
      }
      circle(prevX, prevY, 3, trCol);
    } else {
      textC(100, 106, trEn("Yükleniyor...", "Loading..."), F_SMALL, C_MUTED);
    }

    static const char* TF_IDS[5] = {"1h", "1d", "1w", "1m", "1y"};
    static const char* TF_L[5] = {"1S", "1G", "1H", "1A", "1Y"};
    for (int i = 0; i < 5; i++) {
      const int bx = 10 + i * 44;
      const bool sel = !strcmp(tf, TF_IDS[i]);
      rrect(bx, 136, 41, 21, 5, sel ? C_CYAN : C_ROW_SEL);
      textC(bx + 20, 150, TF_L[i], F_SMALL, sel ? C_BG : C_SOFT);
    }

    JsonObjectConst leftM = mk["left"];
    rrect(6, 168, 228, 34, 8, C_PANEL);
    textFit(14, 189, jstr(leftM["lbl"], "GRAM ALTIN"), F_LABEL, C_AMBER, 102);
    textR(226, 190, jstr(leftM["val"], "--"), F_MED, C_TEXT);

    rrect(6, 206, 228, 66, 8, C_PANEL);
    JsonArrayConst rightArr = mk["right"].as<JsonArrayConst>();
    for (int i = 0; i < 4; i++) {
      const int ry = 220 + i * 15;
      const char* rlbl = (!rightArr.isNull() && i < (int)rightArr.size()) ? jstr(rightArr[i]["lbl"], "--") : "--";
      const char* rval = (!rightArr.isNull() && i < (int)rightArr.size()) ? jstr(rightArr[i]["val"], "--") : "--";
      textFit(14, ry, rlbl, F_LABEL, C_SOFT, 88);
      textR(226, ry, rval, F_SMALL, C_TEXT);
    }

    rrect(6, 278, 68, 32, 7, C_ROW); textC(40, 298, "<", F_BODY_B, C_MUTED);
    rrect(80, 278, 80, 32, 7, C_ROW_SEL); textC(120, 298, trEn("Yenile", "Refresh"), F_SMALL, C_CYAN);
    rrect(166, 278, 68, 32, 7, C_ROW); textC(200, 298, ">", F_BODY_B, C_TEXT);
    return;
  }

  // TOP ~60% (y=24..142 = 118px -> 59% of playable body)
  rrect(6, 24, 308, 118, 9, C_PANEL);
  rrectLine(6, 24, 308, 118, 9, C_TRACK);
  textFit(14, 42, jstr(mainM["lbl"], "DOLAR"), F_BODY_B, C_SOFT, 88);
  textFit(104, 44, jstr(mainM["val"], "--"), F_LARGE, C_TEXT, 134);
  const char* chg = jstr(mainM["chg"], "--");
  rrect(244, 29, 64, 18, 5, up ? rgb(0x163822) : rgb(0x3D1216));
  textC(276, 42, chg, F_LABEL, trCol);

  // Crisp line chart (x=14..260, y=50..108)
  const int gx0 = 14, gy0 = 52, gw = 244, gh = 54;
  hline(gx0, gy0 + gh / 2, gw, C_ROW_LINE);
  hline(gx0, gy0 + gh, gw, C_ROW_LINE);
  textR(308, 60, jstr(mainM["max"], ""), F_SMALL, C_MUTED);
  textR(308, 108, jstr(mainM["min"], ""), F_SMALL, C_MUTED);

  JsonArrayConst pts = mainM["pts"].as<JsonArrayConst>();
  const int pcnt = pts.isNull() ? 0 : static_cast<int>(pts.size());
  if (pcnt >= 2) {
    int prevX = gx0, prevY = gy0 + gh - (constrain(pts[0].as<int>(), 0, 100) * gh / 100);
    for (int i = 1; i < pcnt; i++) {
      const int cx = gx0 + (i * gw) / (pcnt - 1);
      const int cy = gy0 + gh - (constrain(pts[i].as<int>(), 0, 100) * gh / 100);
      line(prevX, prevY, cx, cy, trCol);
      line(prevX, prevY + 1, cx, cy + 1, trCol);
      prevX = cx;
      prevY = cy;
    }
    circle(prevX, prevY, 3, trCol);
  } else {
    textC(136, 84, trEn("Grafik yükleniyor...", "Loading chart..."), F_SMALL, C_MUTED);
  }

  // 5 Timeframe Buttons (y=114..136)
  static const char* TF_IDS[5] = {"1h", "1d", "1w", "1m", "1y"};
  static const char* TF_LBL_TR[5] = {"Saatlik", "Günlük", "Haftalık", "Aylık", "Yıllık"};
  static const char* TF_LBL_EN[5] = {"1H", "1D", "1W", "1M", "1Y"};
  for (int i = 0; i < 5; i++) {
    const int bx = 12 + i * 60;
    const bool sel = !strcmp(tf, TF_IDS[i]);
    rrect(bx, 114, 56, 22, 5, sel ? C_CYAN : C_ROW_SEL);
    textC(bx + 28, 129, trEn(TF_LBL_TR[i], TF_LBL_EN[i]), F_SMALL, sel ? C_BG : C_SOFT);
  }

  // BOTTOM ~40% SPLIT (y=146..218)
  // Bottom-Left: Selected single asset label + VALUE ONLY
  JsonObjectConst leftM = mk["left"];
  rrect(6, 146, 134, 72, 9, C_PANEL);
  textC(73, 165, jstr(leftM["lbl"], "GRAM ALTIN"), F_LABEL, C_AMBER);
  textFit(14, 198, jstr(leftM["val"], "--"), F_LARGE, C_TEXT, 118);

  // Bottom-Right: 4 selected rates as clean plain text rows
  rrect(144, 146, 170, 72, 9, C_PANEL);
  JsonArrayConst rightArr = mk["right"].as<JsonArrayConst>();
  for (int i = 0; i < 4; i++) {
    const int ry = 161 + i * 16;
    const char* rlbl = "--";
    const char* rval = "--";
    if (!rightArr.isNull() && i < static_cast<int>(rightArr.size())) {
      rlbl = jstr(rightArr[i]["lbl"], "--");
      rval = jstr(rightArr[i]["val"], "--");
    }
    textFit(152, ry, rlbl, F_LABEL, C_SOFT, 62);
    textR(306, ry, rval, F_SMALL, C_TEXT);
  }

  // Slim Footer (y=221..238)
  rrect(6, 221, 98, 17, 4, C_ROW);
  textC(55, 233, trEn("< Önceki", "< Prev"), F_SMALL, C_MUTED);
  rrect(111, 221, 98, 17, 4, C_ROW_SEL);
  textC(160, 233, trEn("Yenile", "Refresh"), F_SMALL, C_CYAN);
  rrect(216, 221, 98, 17, 4, C_ROW);
  textC(265, 233, trEn("Sonraki >", "Next >"), F_SMALL, C_TEXT);
}

bool extrasTouchMarket(int x, int y, uint32_t now, const char*& toastOut) {
  (void)now;
  if (isPortrait()) {
    if (y >= 274) {
      if (x >= 78 && x < 164) {
        Serial.println("{\"ev\":\"market_refresh\"}");
        toastOut = trEn("Piyasa yenileniyor...", "Refreshing...");
        return true;
      }
      return false;
    }
    if (y >= 132 && y <= 162) {
      static const char* TF_IDS[5] = {"1h", "1d", "1w", "1m", "1y"};
      const int idx = constrain((x - 10) / 44, 0, 4);
      Serial.printf("{\"ev\":\"market_tf\",\"tf\":\"%s\"}\n", TF_IDS[idx]);
      toastOut = trEn("Grafik yükleniyor...", "Loading chart...");
      return true;
    }
    return false;
  }
  if (y >= 220) {
    if (x >= 108 && x < 214) {
      Serial.println("{\"ev\":\"market_refresh\"}");
      toastOut = trEn("Piyasa yenileniyor...", "Refreshing...");
      return true;
    }
    return false;
  }
  if (y >= 110 && y <= 144) {
    static const char* TF_IDS[5] = {"1h", "1d", "1w", "1m", "1y"};
    const int idx = constrain((x - 12) / 60, 0, 4);
    Serial.printf("{\"ev\":\"market_tf\",\"tf\":\"%s\"}\n", TF_IDS[idx]);
    toastOut = trEn("Grafik yükleniyor...", "Loading chart...");
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Football Match Score & Standings (SCR_SPORTS)
// ---------------------------------------------------------------------------
static void drawLivePitch(const UiCtx& ctx, JsonObjectConst sp) {
  JsonObjectConst lv = sp["live"];
  const char* lg = jstr(sp["league"], "Lig");
  drawTopHeader(ctx, lg, C_GREEN);

  if (isPortrait()) {
    const uint16_t grassA = rgb(0x14532D), grassB = rgb(0x166534);
    for (int i = 0; i < 8; i++) rect(8, 26 + i * 30, 224, 30, (i % 2 == 0) ? grassA : grassB);
    rrectLine(8, 26, 224, 240, 4, C_TEXT);
    hline(14, 146, 212, C_TEXT);
    for (int i = 0; i < 24; i++) {
      float a0 = i * 6.283185f / 24.0f, a1 = (i + 1) * 6.283185f / 24.0f;
      line(120 + lroundf(cosf(a0) * 26), 146 + lroundf(sinf(a0) * 26),
           120 + lroundf(cosf(a1) * 26), 146 + lroundf(sinf(a1) * 26), C_TEXT);
    }
    rrect(68, 30, 104, 20, 6, C_BG); rrectLine(68, 30, 104, 20, 6, C_RED);
    if ((ctx.frame % 2) == 0) circle(79, 40, 3, C_RED);
    char cbuf[24];
    snprintf(cbuf, sizeof(cbuf), "%s · %s", jstr(lv["st"], "CANLI"), jstr(lv["clock"], "0'"));
    textC(124, 44, cbuf, F_LABEL, C_TEXT);

    const char* favShort = jstr(lv["fav"], jstr(sp["short"], "EV"));
    const char* oppShort = jstr(lv["opp"], "RAKIP");
    rrect(32, 72, 52, 52, 10, rgb(0x0D331B)); drawClubLogo(0, 38, 78, favShort, C_CLAY);
    rrect(16, 128, 84, 18, 5, C_BG); textC(58, 141, favShort, F_LABEL, C_TEXT);
    rrect(156, 72, 52, 52, 10, rgb(0x0D331B)); drawClubLogo(1, 162, 78, oppShort, C_ANTIGRAV);
    rrect(140, 128, 84, 18, 5, C_BG); textC(182, 141, oppShort, F_LABEL, C_TEXT);

    rrect(72, 198, 96, 38, 8, C_BG); rrectLine(72, 198, 96, 38, 8, C_AMBER);
    char sbuf[16]; snprintf(sbuf, sizeof(sbuf), "%d - %d", lv["fav_sc"] | 0, lv["opp_sc"] | 0);
    textC(120, 224, sbuf, F_XL, C_TEXT);

    rrect(8, 274, 62, 34, 7, C_ROW); textC(39, 295, "<", F_BODY_B, C_MUTED);
    rrect(76, 274, 88, 34, 7, C_ROW_SEL); textC(120, 295, trEn("Puan", "Table"), F_SMALL, C_AMBER);
    rrect(170, 274, 62, 34, 7, C_ROW); textC(201, 295, ">", F_BODY_B, C_TEXT);
    return;
  }

  // Full top-down green mowed grass pitch (x=8..312, y=24..210)
  const uint16_t grassA = rgb(0x14532D);
  const uint16_t grassB = rgb(0x166534);
  for (int i = 0; i < 8; i++) {
    rect(8 + i * 38, 24, 38, 186, (i % 2 == 0) ? grassA : grassB);
  }
  // Crisp white pitch boundaries & markings
  rrectLine(8, 24, 304, 186, 4, C_TEXT);
  rect(16, 30, 288, 1, C_TEXT);
  rect(16, 203, 288, 1, C_TEXT);
  rect(16, 30, 1, 174, C_TEXT);
  rect(303, 30, 1, 174, C_TEXT);
  // Halfway line
  rect(160, 30, 1, 174, C_TEXT);
  // 24-segment center circle
  const int ccx = 160, ccy = 117, cr = 28;
  for (int i = 0; i < 24; i++) {
    float a0 = i * 6.283185f / 24.0f;
    float a1 = (i + 1) * 6.283185f / 24.0f;
    line(ccx + lroundf(cosf(a0) * cr), ccy + lroundf(sinf(a0) * cr),
         ccx + lroundf(cosf(a1) * cr), ccy + lroundf(sinf(a1) * cr), C_TEXT);
  }
  circle(ccx, ccy, 3, C_TEXT);
  // Left & Right penalty boxes + goal boxes + goals
  rrectLine(16, 73, 38, 88, 1, C_TEXT);
  rrectLine(16, 95, 14, 44, 1, C_TEXT);
  rrectLine(10, 102, 7, 30, 1, C_SOFT);
  rrectLine(266, 73, 38, 88, 1, C_TEXT);
  rrectLine(290, 95, 14, 44, 1, C_TEXT);
  rrectLine(303, 102, 7, 30, 1, C_SOFT);

  // Live clock badge top-center
  rrect(112, 27, 96, 19, 6, C_BG);
  rrectLine(112, 27, 96, 19, 6, C_RED);
  if ((ctx.frame % 2) == 0) circle(123, 36, 3, C_RED);
  char cbuf[24];
  snprintf(cbuf, sizeof(cbuf), "%s · %s", jstr(lv["st"], "CANLI"), jstr(lv["clock"], "0'"));
  textC(166, 40, cbuf, F_LABEL, C_TEXT);

  // Favorite team is ALWAYS on the left half, opponent ALWAYS on the right half
  const char* favShort = jstr(lv["fav"], jstr(sp["short"], "EV"));
  const char* oppShort = jstr(lv["opp"], "RAKIP");
  const int favSc = lv["fav_sc"] | 0;
  const int oppSc = lv["opp_sc"] | 0;

  const uint8_t leftSlot = 0;
  const uint8_t rightSlot = 1;
  const char* leftName = favShort;
  const char* rightName = oppShort;
  const int leftSc = favSc;
  const int rightSc = oppSc;

  // Left Team Crest (slot) + nameplate on left pitch half
  rrect(62, 68, 52, 52, 10, rgb(0x0D331B));
  drawClubLogo(leftSlot, 68, 74, leftName, C_CLAY);
  rrect(44, 125, 88, 18, 5, C_BG);
  textC(88, 138, leftName, F_LABEL, C_TEXT);

  // Right Team Crest + nameplate on right pitch half
  rrect(206, 68, 52, 52, 10, rgb(0x0D331B));
  drawClubLogo(rightSlot, 212, 74, rightName, C_ANTIGRAV);
  rrect(188, 125, 88, 18, 5, C_BG);
  textC(232, 138, rightName, F_LABEL, C_TEXT);

  // Center Score Pill over lower-center circle
  rrect(118, 158, 84, 34, 8, C_BG);
  rrectLine(118, 158, 84, 34, 8, C_AMBER);
  char sbuf[16];
  snprintf(sbuf, sizeof(sbuf), "%d - %d", leftSc, rightSc);
  textC(160, 182, sbuf, F_XL, C_TEXT);

  // Footer
  rrect(8, 214, 96, 22, 6, C_ROW);
  textC(56, 229, trEn("< Önceki", "< Prev"), F_SMALL, C_MUTED);
  rrect(110, 214, 100, 22, 6, C_ROW_SEL);
  textC(160, 229, trEn("Puan Durumu", "Standings"), F_SMALL, C_AMBER);
  rrect(216, 214, 96, 22, 6, C_ROW);
  textC(264, 229, trEn("Sonraki >", "Next >"), F_SMALL, C_TEXT);
}

void extrasDrawSports(const UiCtx& ctx) {
  JsonObjectConst sp = g_state["sports"];
  const bool liveActive = !sp["live"].isNull() && (sp["live"]["active"] | false);
  if (liveActive && !g_sportsPeekInfo) {
    drawLivePitch(ctx, sp);
    return;
  }

  drawTopHeader(ctx, L().sportsTitle, C_GREEN);

  if (isPortrait()) {
    rrect(8, 26, 224, 54, 9, C_PANEL);
    rrectLine(8, 26, 224, 54, 9, C_TRACK);
    drawClubLogo(0, 14, 33, jstr(sp["short"], "FC"), C_CLAY);
    textFit(60, 46, jstr(sp["team"], "Takım Seç"), F_BODY_B, C_TEXT, 108);
    char sub[40]; snprintf(sub, sizeof(sub), "%s · %s", jstr(sp["league"], "Lig"), jstr(sp["rec"], "--"));
    textFit(60, 64, sub, F_SMALL, C_MUTED, 108);
    const int rnk = sp["rank"] | 0, pts = sp["pts"] | 0;
    rrect(172, 32, 54, 42, 7, rgb(0x2B220A)); rrectLine(172, 32, 54, 42, 7, C_AMBER);
    char rkBuf[12], ptBuf[12];
    if (rnk > 0) snprintf(rkBuf, sizeof(rkBuf), "#%d", rnk); else strlcpy(rkBuf, "--", sizeof(rkBuf));
    snprintf(ptBuf, sizeof(ptBuf), "%d P", pts);
    textC(199, 48, rkBuf, F_LABEL, C_AMBER);
    textC(199, 66, ptBuf, F_BODY_B, C_TEXT);

    rrect(8, 86, 224, 90, 8, C_PANEL);
    text(15, 100, trEn("SON 3 MAÇ", "LAST 3"), F_LABEL, C_MUTED);
    JsonArrayConst last3 = sp["last3"].as<JsonArrayConst>();
    if (last3.isNull() || last3.size() == 0) textC(120, 140, trEn("Veri yok", "No data"), F_SMALL, C_MUTED);
    else {
      int i = 0;
      for (JsonObjectConst m : last3) {
        const int ry = 106 + i * 22;
        const char* res = jstr(m["res"], "D");
        uint16_t rc = !strcmp(res, "W") ? C_GREEN : (!strcmp(res, "L") ? C_RED : C_AMBER);
        rrect(14, ry, 212, 19, 4, C_ROW);
        circle(22, ry + 9, 3, rc);
        textFit(30, ry + 13, jstr(m["opp"], "-"), F_SMALL, C_TEXT, 134);
        textR(220, ry + 13, jstr(m["sc"], "-"), F_LABEL, rc);
        if (++i >= 3) break;
      }
    }

    rrect(8, 180, 224, 88, 8, C_PANEL);
    text(15, 194, trEn("GELECEK 3 MAÇ", "NEXT 3"), F_LABEL, C_CYAN);
    JsonArrayConst next3 = sp["next3"].as<JsonArrayConst>();
    if (next3.isNull() || next3.size() == 0) textC(120, 234, trEn("Fikstür yok", "No fixtures"), F_SMALL, C_MUTED);
    else {
      int i = 0;
      for (JsonObjectConst m : next3) {
        const int ry = 200 + i * 22;
        const char* ha = jstr(m["ha"], "E");
        rrect(14, ry, 212, 19, 4, C_ROW);
        textFit(20, ry + 13, jstr(m["opp"], "-"), F_SMALL, C_TEXT, 120);
        textR(198, ry + 13, jstr(m["dt"], "--"), F_SMALL, C_MUTED);
        textR(220, ry + 13, ha, F_LABEL, !strcmp(ha, "E") ? C_GREEN : C_CYAN);
        if (++i >= 3) break;
      }
    }

    rrect(8, 274, 62, 34, 7, C_ROW); textC(39, 295, "<", F_BODY_B, C_MUTED);
    rrect(76, 274, 88, 34, 7, liveActive ? rgb(0x163822) : C_ROW_SEL);
    textC(120, 295, liveActive ? trEn("CANLI", "LIVE") : trEn("Yenile", "Refresh"), F_LABEL, liveActive ? C_GREEN : C_TEXT);
    rrect(170, 274, 62, 34, 7, C_ROW); textC(201, 295, ">", F_BODY_B, C_TEXT);
    return;
  }

  // Top Club Hero Card (y=25..78)
  rrect(8, 25, 304, 53, 9, C_PANEL);
  rrectLine(8, 25, 304, 53, 9, C_TRACK);
  const char* team = jstr(sp["team"], "Takım Seç");
  drawClubLogo(0, 14, 31, jstr(sp["short"], "FC"), C_CLAY);
  textFit(62, 46, team, F_MED, C_TEXT, 154);
  char sub[48];
  snprintf(sub, sizeof(sub), "%s · %s", jstr(sp["league"], "Lig"), jstr(sp["rec"], "--"));
  textFit(62, 64, sub, F_SMALL, C_MUTED, 154);

  // Right Rank + Points badge
  const int rnk = sp["rank"] | 0;
  const int pts = sp["pts"] | 0;
  rrect(220, 31, 86, 41, 7, rgb(0x2B220A));
  rrectLine(220, 31, 86, 41, 7, C_AMBER);
  char rkBuf[20], ptBuf[16];
  if (rnk > 0) snprintf(rkBuf, sizeof(rkBuf), "%d. %s", rnk, trEn("SIRA", "POS"));
  else strlcpy(rkBuf, "--", sizeof(rkBuf));
  snprintf(ptBuf, sizeof(ptBuf), "%d P", pts);
  textC(263, 47, rkBuf, F_LABEL, C_AMBER);
  textC(263, 65, ptBuf, F_MED, C_TEXT);

  // Bottom split: Left = Last 3 Matches, Right = Next 3 Matches (y=83..189)
  rrect(8, 83, 148, 106, 8, C_PANEL);
  text(15, 99, trEn("SON 3 MAÇ", "LAST 3"), F_LABEL, C_MUTED);
  JsonArrayConst last3 = sp["last3"].as<JsonArrayConst>();
  if (last3.isNull() || last3.size() == 0) {
    textC(82, 144, trEn("Veri yok", "No data"), F_SMALL, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst m : last3) {
      const int ry = 106 + i * 27;
      const char* res = jstr(m["res"], "D");
      uint16_t rc = !strcmp(res, "W") ? C_GREEN : (!strcmp(res, "L") ? C_RED : C_AMBER);
      rrect(13, ry, 138, 23, 5, C_ROW);
      circle(22, ry + 11, 4, rc);
      textFit(30, ry + 15, jstr(m["opp"], "-"), F_SMALL, C_TEXT, 82);
      textR(145, ry + 15, jstr(m["sc"], "-"), F_LABEL, rc);
      if (++i >= 3) break;
    }
  }

  rrect(164, 83, 148, 106, 8, C_PANEL);
  text(171, 99, trEn("GELECEK 3 MAÇ", "NEXT 3"), F_LABEL, C_CYAN);
  JsonArrayConst next3 = sp["next3"].as<JsonArrayConst>();
  if (next3.isNull() || next3.size() == 0) {
    textC(238, 144, trEn("Fikstür yok", "No fixtures"), F_SMALL, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst m : next3) {
      const int ry = 106 + i * 27;
      const char* ha = jstr(m["ha"], "E");
      rrect(169, ry, 138, 23, 5, C_ROW);
      textFit(174, ry + 12, jstr(m["opp"], "-"), F_SMALL, C_TEXT, 96);
      text(174, ry + 21, jstr(m["dt"], "--"), F_SMALL, C_MUTED);
      textR(302, ry + 15, ha, F_LABEL, !strcmp(ha, "E") ? C_GREEN : C_CYAN);
      if (++i >= 3) break;
    }
  }

  // Footer
  rrect(8, 194, 96, 32, 8, C_ROW);
  textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
  rrect(110, 194, 100, 32, 8, liveActive ? rgb(0x163822) : C_ROW_SEL);
  rrectLine(110, 194, 100, 32, 8, liveActive ? C_GREEN : C_TRACK);
  textC(160, 214, liveActive ? trEn("CANLI SAHA", "LIVE PITCH") : trEn("Yenile", "Refresh"),
        F_LABEL, liveActive ? C_GREEN : C_TEXT);
  rrect(216, 194, 96, 32, 8, C_ROW);
  textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
}

bool extrasTouchSports(int x, int y, uint32_t now, const char*& toastOut) {
  (void)now;
  JsonObjectConst sp = g_state["sports"];
  const bool liveActive = !sp["live"].isNull() && (sp["live"]["active"] | false);
  if (isPortrait()) {
    if (y >= 270 && x >= 74 && x < 166) {
      if (liveActive) g_sportsPeekInfo = !g_sportsPeekInfo;
      else { Serial.println("{\"ev\":\"sports_refresh\"}"); toastOut = trEn("Skor & fikstür yenileniyor...", "Refreshing sports..."); }
      return true;
    }
    return false;
  }
  const int footY = (liveActive && !g_sportsPeekInfo) ? 212 : 190;
  if (y >= footY && x >= 108 && x < 214) {
    if (liveActive) {
      g_sportsPeekInfo = !g_sportsPeekInfo;
    } else {
      Serial.println("{\"ev\":\"sports_refresh\"}");
      toastOut = trEn("Skor & fikstür yenileniyor...", "Refreshing sports...");
    }
    return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
//  Serious News Split Screen (SCR_NEWS: 5 Turkey Left | 5 World Right)
// ---------------------------------------------------------------------------
static int8_t g_newsPopupCol = -1;
static int8_t g_newsPopupRow = -1;

void extrasDrawNews(const UiCtx& ctx) {
  drawTopHeader(ctx, L().newsTitle, C_CYAN);

  JsonObjectConst nw = g_state["news"];
  JsonArrayConst trArr = nw["tr"].as<JsonArrayConst>();
  JsonArrayConst wrArr = nw["world"].as<JsonArrayConst>();

  if (isPortrait()) {
    // Stacked: Top = TÜRKİYE (4 headlines), Bottom = DÜNYA (4 headlines)
    rrect(8, 26, 224, 118, 8, C_PANEL);
    rrect(8, 26, 224, 18, 8, rgb(0x2D1318));
    text(14, 39, trEn("TÜRKİYE GÜNDEM", "TURKEY NEWS"), F_LABEL, C_RED);
    for (int i = 0; i < 4; i++) {
      const int ry = 47 + i * 24;
      rrect(12, ry, 216, 21, 4, C_ROW);
      char num[6]; snprintf(num, sizeof(num), "%d.", i + 1);
      text(16, ry + 14, num, F_SMALL, C_RED);
      const char* t = (!trArr.isNull() && i < (int)trArr.size()) ? jstr(trArr[i], "-") : "...";
      textFit(30, ry + 14, t, F_SMALL, C_TEXT, 194);
    }

    rrect(8, 148, 224, 118, 8, C_PANEL);
    rrect(8, 148, 224, 18, 8, rgb(0x0D2234));
    text(14, 161, trEn("DÜNYA GÜNDEM", "WORLD NEWS"), F_LABEL, C_CYAN);
    for (int i = 0; i < 4; i++) {
      const int ry = 169 + i * 24;
      rrect(12, ry, 216, 21, 4, C_ROW);
      char num[6]; snprintf(num, sizeof(num), "%d.", i + 1);
      text(16, ry + 14, num, F_SMALL, C_CYAN);
      const char* t = (!wrArr.isNull() && i < (int)wrArr.size()) ? jstr(wrArr[i], "-") : "...";
      textFit(30, ry + 14, t, F_SMALL, C_TEXT, 194);
    }

    if (g_newsPopupCol >= 0 && g_newsPopupRow >= 0) {
      JsonArrayConst selArr = (g_newsPopupCol == 0) ? trArr : wrArr;
      const char* fullTxt = (!selArr.isNull() && g_newsPopupRow < (int)selArr.size()) ? jstr(selArr[g_newsPopupRow], "-") : "-";
      rrect(12, 64, 216, 160, 10, rgb(0x131722));
      rrectLine(12, 64, 216, 160, 10, g_newsPopupCol == 0 ? C_RED : C_CYAN);
      text(22, 84, g_newsPopupCol == 0 ? trEn("TÜRKİYE HABERİ", "TURKEY") : trEn("DÜNYA HABERİ", "WORLD"), F_LABEL, g_newsPopupCol == 0 ? C_RED : C_CYAN);
      textWrap(22, 106, fullTxt, F_BODY, C_TEXT, 196, 18, 5);
      textC(120, 212, trEn("Kapatmak için dokun", "Tap to close"), F_SMALL, C_MUTED);
    }

    rrect(8, 274, 62, 34, 7, C_ROW); textC(39, 295, "<", F_BODY_B, C_MUTED);
    rrect(76, 274, 88, 34, 7, C_ROW_SEL); textC(120, 295, trEn("Yenile", "Refresh"), F_LABEL, C_TEXT);
    rrect(170, 274, 62, 34, 7, C_ROW); textC(201, 295, ">", F_BODY_B, C_TEXT);
    return;
  }

  // Left Card: TÜRKİYE (5 headlines)
  rrect(8, 26, 149, 162, 8, C_PANEL);
  rrect(8, 26, 149, 20, 8, rgb(0x2D1318));
  text(14, 40, trEn("TÜRKİYE GÜNDEM", "TURKEY NEWS"), F_LABEL, C_RED);

  // Right Card: DÜNYA (5 headlines)
  rrect(163, 26, 149, 162, 8, C_PANEL);
  rrect(163, 26, 149, 20, 8, rgb(0x0D2234));
  text(169, 40, trEn("DÜNYA GÜNDEM", "WORLD NEWS"), F_LABEL, C_CYAN);

  for (int i = 0; i < 5; i++) {
    const int ry = 49 + i * 27;
    rrect(12, ry, 141, 24, 5, C_ROW);
    char num[8];
    snprintf(num, sizeof(num), "%d.", i + 1);
    text(16, ry + 15, num, F_SMALL, C_RED);
    const char* trTitle = (!trArr.isNull() && i < (int)trArr.size()) ? jstr(trArr[i], "-") : trEn("Yükleniyor...", "Loading...");
    textFit(29, ry + 15, trTitle, F_SMALL, C_TEXT, 120);

    rrect(167, ry, 141, 24, 5, C_ROW);
    text(171, ry + 15, num, F_SMALL, C_CYAN);
    const char* wrTitle = (!wrArr.isNull() && i < (int)wrArr.size()) ? jstr(wrArr[i], "-") : trEn("Yükleniyor...", "Loading...");
    textFit(184, ry + 15, wrTitle, F_SMALL, C_TEXT, 120);
  }

  // Headline reader popup if tapped
  if (g_newsPopupCol >= 0 && g_newsPopupRow >= 0) {
    JsonArrayConst selArr = (g_newsPopupCol == 0) ? trArr : wrArr;
    const char* fullTxt = (!selArr.isNull() && g_newsPopupRow < (int)selArr.size())
                            ? jstr(selArr[g_newsPopupRow], "-")
                            : "-";
    rrect(16, 48, 288, 122, 10, rgb(0x131722));
    rrectLine(16, 48, 288, 122, 10, g_newsPopupCol == 0 ? C_RED : C_CYAN);
    text(26, 68, g_newsPopupCol == 0 ? trEn("TÜRKİYE HABERİ", "TURKEY HEADLINE") : trEn("DÜNYA HABERİ", "WORLD HEADLINE"),
         F_LABEL, g_newsPopupCol == 0 ? C_RED : C_CYAN);
    // Multi-line word wrap (~38 chars per line across 268px)
    char buf[160];
    strlcpy(buf, fullTxt, sizeof(buf));
    int pos = 0;
    const int len = strlen(buf);
    for (int ln = 0; ln < 4 && pos < len; ln++) {
      char line[44];
      int take = min(36, len - pos);
      if (pos + take < len) {
        int sp = take;
        while (sp > 12 && buf[pos + sp] != ' ') sp--;
        if (buf[pos + sp] == ' ') take = sp;
      }
      memcpy(line, buf + pos, take);
      line[take] = '\0';
      text(26, 90 + ln * 18, line, F_BODY, C_TEXT);
      pos += take;
      while (pos < len && buf[pos] == ' ') pos++;
    }
    textC(160, 162, trEn("Kapatmak için dokun", "Tap to close"), F_SMALL, C_MUTED);
  }

  // Footer
  rrect(8, 194, 96, 32, 8, C_ROW);
  textC(56, 214, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
  rrect(110, 194, 100, 32, 8, C_ROW_SEL);
  rrectLine(110, 194, 100, 32, 8, C_TRACK);
  textC(160, 214, trEn("Yenile", "Refresh"), F_LABEL, C_TEXT);
  rrect(216, 194, 96, 32, 8, C_ROW);
  textC(264, 214, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
}

bool extrasTouchNews(int x, int y, uint32_t now, const char*& toastOut) {
  (void)now;
  if (g_newsPopupCol >= 0) {
    g_newsPopupCol = -1;
    g_newsPopupRow = -1;
    return true;
  }
  if (isPortrait()) {
    if (y >= 270) {
      if (x >= 74 && x < 166) {
        Serial.println("{\"ev\":\"news_refresh\"}");
        toastOut = trEn("Haberler yenileniyor...", "Refreshing news...");
        return true;
      }
      return false;
    }
    if (y >= 47 && y < 143) {
      g_newsPopupCol = 0;
      g_newsPopupRow = (int8_t)constrain((y - 47) / 24, 0, 3);
      return true;
    }
    if (y >= 169 && y < 265) {
      g_newsPopupCol = 1;
      g_newsPopupRow = (int8_t)constrain((y - 169) / 24, 0, 3);
      return true;
    }
    return false;
  }
  if (y >= 190) {
    if (x >= 108 && x < 214) {
      Serial.println("{\"ev\":\"news_refresh\"}");
      toastOut = trEn("Haberler yenileniyor...", "Refreshing news...");
      return true;
    }
    return false;
  }
  if (y >= 49 && y < 184) {
    const int row = (y - 49) / 27;
    if (row >= 0 && row < 5) {
      g_newsPopupCol = (x < 160) ? 0 : 1;
      g_newsPopupRow = (int8_t)row;
      return true;
    }
  }
  return false;
}
