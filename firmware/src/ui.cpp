// Every screen of the device. Layouts follow the design canvas 1:1
// (320x240, coordinates in pixels, text y = baseline).
#include "ui.h"
uint32_t mediaToastStart;
#include "config.h"
#include "data.h"
#include "extras.h"
#include "face.h"
#include "gfx.h"
#include "hw.h"
#include "lang.h"
#include "macro_img.h"
#include "music.h"
#include <math.h>

using namespace gfx;

static const UiCtx* C = nullptr;  // context of the frame being drawn
static inline const char* trEn(const char* tr, const char* en) { return L().percentFirst ? tr : en; }
static void drawScrollRail(const char* voiceLbl, uint16_t voiceBg, uint16_t voiceFg);

int uiSessionCount() {
  JsonArrayConst a = g_state["sessions"].as<JsonArrayConst>();
  return a.isNull() ? 0 : min<int>(a.size(), 6);
}

static uint16_t statusColor(const char* st) {
  if (!strcmp(st, "working")) return C_CLAY;
  if (!strcmp(st, "waiting")) return C_AMBER;
  if (!strcmp(st, "done")) return C_GREEN;
  return C_IDLE;
}

static uint16_t tagColor(const char* tag) {
  if (!strcmp(tag, "EDIT") || !strcmp(tag, "WRITE")) return C_CLAY;
  if (!strcmp(tag, "READ") || !strcmp(tag, "FIND")) return C_CODEX;
  if (!strcmp(tag, "BASH") || !strcmp(tag, "RUN")) return C_AMBER;
  if (!strcmp(tag, "WEB")) return C_GREEN;
  return C_MUTED;
}

static void topBar(const char* left, uint16_t color) {
  textFit(10, 20, left, F_LABEL, color, isPortrait() ? 128 : 136);
  textR(W - 10, 20, C->clock, F_SMALL, color);
}

static void dots() {
  if (C->dotCount < 2) return;
  const int dotBig = isPortrait() ? 10 : 14;
  const int dotSm = isPortrait() ? 4 : 5;
  const int gap = isPortrait() ? 3 : 4;
  int total = 0;
  for (int i = 0; i < C->dotCount; i++) total += (i == C->dotActive ? dotBig : dotSm) + (i ? gap : 0);
  int x = (W - total) / 2;
  const int dy = H - 10;
  for (int i = 0; i < C->dotCount; i++) {
    const int w = (i == C->dotActive) ? dotBig : dotSm;
    const uint16_t on = C->autoRotate ? C_CLAY : C_TEXT;
    rrect(x, dy, w, 4, 2, i == C->dotActive ? on : C_DOT_OFF);
    x += w + gap;
  }
}

static void drawWeatherParticles(int code, uint32_t frame, int x0, int y0, int w, int h) {
  if (code != 4 && code != 5 && code != 6) return;
  const bool snow = (code == 6);
  const int count = (w > 200 && h > 100) ? 14 : 7;
  for (int i = 0; i < count; i++) {
    const uint32_t seed = static_cast<uint32_t>(i * 73 + 19);
    const int speed = snow ? (2 + (i % 2)) : (5 + (i % 3));
    const int py = y0 + static_cast<int>((seed * 7 + frame * speed) % max(1, h - 4));
    const int drift = snow ? static_cast<int>(sinf((frame + i * 3) * 0.35f) * 4.0f) : -static_cast<int>((frame * 2 + i * 5) % 10);
    int px = x0 + static_cast<int>((seed * 13 + i * 29) % max(1, w - 8)) + drift;
    while (px < x0) px += w;
    while (px >= x0 + w - 2) px -= w;
    if (snow) {
      circle(px, py, (i % 3 == 0) ? 2 : 1, C_TEXT);
    } else {
      line(px, py, max(x0, px - 3), min(y0 + h - 1, py + 6), (i % 2) ? C_CYAN : C_ANTIGRAV);
    }
  }
}

// ----------------------------------------------------------------- HOME
static void drawHome() {
  JsonObjectConst w = g_state["weather"];
  textFit(10, 20, C->status, F_LABEL, C_MUTED, isPortrait() ? 116 : 128);
  char wHdr[36];
  snprintf(wHdr, sizeof(wHdr), "%s · %d°C", jstr(w["desc"], "Açık"), w["temp"] | 0);
  textR(W - 10, 20, wHdr, F_SMALL, C_MUTED);
  JsonObjectConst home = g_state["home"];
  const char* app = jstr(home["app"], "claude");
  ClawdGear gear;
  JsonObjectConst g = home["gear"];
  if (!g.isNull()) {
    gear.kafa  = jstr(g["kafa"]);
    gear.boyun = jstr(g["boyun"]);
    gear.yuz   = jstr(g["yuz"]);
    gear.el    = jstr(g["el"]);
    gear.govde = jstr(g["govde"]);
    gear.job   = jstr(g["job"]);
  }
  if (isPortrait()) {
    mascotDraw(66, 36, 108, app, C->mood, C->frame, C_BG, &gear);
    textC(120, 174, jstr(home["title"], L().idle), F_XXL, C_TEXT);
    textFit(16, 196, jstr(home["project"]), F_MONO, mascotAccent(app), 208);
    textFit(16, 214, jstr(home["sub"]), F_BODY, C_MUTED, 208);

    JsonArrayConst lims = g_state["limits"].as<JsonArrayConst>();
    int y = 236;
    int drawn = 0;
    for (JsonObjectConst l : lims) {
      char label[24];
      snprintf(label, sizeof(label), "%s %s", jstr(l["short"], jstr(l["name"])), L().fiveShort);
      const int p5 = l["p5"] | -1;
      char pct[8];
      if (p5 < 0) strlcpy(pct, "--", sizeof(pct));
      else fmtPct(pct, sizeof(pct), p5);
      textFit(12, y + 9, label, F_SMALL, C_MUTED, 64);
      bar(78, y + 3, 112, 6, p5 < 0 ? 0 : p5, jcolor(l["color"], C_CLAY), C_TRACK);
      textR(228, y + 10, pct, F_LABEL, p5 < 0 ? C_MUTED : C_TEXT);
      y += 22;
      if (++drawn >= 3) break;
    }
    dots();
    return;
  }
  mascotDraw(18, 38, 102, app, C->mood, C->frame, C_BG, &gear);

  textFit(138, 88, jstr(home["title"], L().idle), F_XXL, C_TEXT, 168);
  textFit(138, 107, jstr(home["project"]), F_MONO, mascotAccent(app), 168);
  textFit(138, 124, jstr(home["sub"]), F_BODY, C_MUTED, 168);

  JsonArrayConst lims = g_state["limits"].as<JsonArrayConst>();
  const int limCount = lims.isNull() ? 0 : min<int>(lims.size(), 3);
  int y = (limCount >= 3) ? 168 : 186;
  const int stepY = (limCount >= 3) ? 18 : 19;
  int drawn = 0;
  for (JsonObjectConst l : lims) {
    char label[24];
    snprintf(label, sizeof(label), "%s %s", jstr(l["short"], jstr(l["name"])), L().fiveShort);
    const int p5 = l["p5"] | -1;
    char pct[8];
    if (p5 < 0) strlcpy(pct, "--", sizeof(pct));
    else fmtPct(pct, sizeof(pct), p5);
    textFit(14, y + 9, label, F_SMALL, C_MUTED, 78);
    bar(96, y + 3, 168, 6, p5 < 0 ? 0 : p5, jcolor(l["color"], C_CLAY), C_TRACK);
    textR(306, y + 10, pct, F_BODY_B, p5 < 0 ? C_MUTED : C_TEXT);
    y += stepY;
    if (++drawn >= 3) break;
  }
  dots();
}

// ----------------------------------------------------------------- DASHBOARD (PAGE 2)
static void drawWeatherIcon(int x, int y, int code) {
  // 0=sun, 1=partly, 2=cloud, 3=fog, 4=rain, 5=storm, 6=snow
  if (code == 0 || code == 1) {
    const int sx = (code == 0) ? x + 15 : x + 10;
    const int sy = (code == 0) ? y + 15 : y + 11;
    circle(sx, sy, 6, C_AMBER);
    for (int i = 0; i < 8; i++) {
      const float a = i * 0.785398f;
      line(sx + lroundf(cosf(a) * 8), sy + lroundf(sinf(a) * 8),
           sx + lroundf(cosf(a) * 10), sy + lroundf(sinf(a) * 10), C_AMBER);
    }
  }
  if (code >= 1 && code <= 6 && code != 3) {
    const uint16_t cc = (code == 5 || code == 4) ? C_SOFT : C_TEXT;
    const int cx = x + 15, cy = y + ((code == 1) ? 20 : 16);
    circle(cx - 5, cy, 5, cc);
    circle(cx + 1, cy - 3, 6, cc);
    circle(cx + 7, cy, 4, cc);
    rect(cx - 5, cy, 12, 5, cc);
  }
  if (code == 3) {
    for (int r = 0; r < 3; r++) rrect(x + 4, y + 9 + r * 6, 24, 3, 1, C_MUTED);
  } else if (code == 4) {
    for (int k = 0; k < 3; k++) {
      line(x + 9 + k * 6, y + 23, x + 7 + k * 6, y + 28, C_CYAN);
    }
  } else if (code == 5) {
    line(x + 16, y + 21, x + 12, y + 26, C_AMBER);
    line(x + 12, y + 26, x + 17, y + 26, C_AMBER);
    line(x + 17, y + 26, x + 13, y + 31, C_AMBER);
  } else if (code == 6) {
    for (int k = 0; k < 3; k++) circle(x + 9 + k * 6, y + 26, 1, C_TEXT);
  }
}

static uint16_t aqiColor(int aqi) {
  if (aqi < 0) return C_MUTED;
  if (aqi <= 40) return C_GREEN;
  if (aqi <= 60) return C_AMBER;
  return C_RED;
}

static void drawDashQuotaCell(int x, int y, const char* lbl, int pct, uint16_t col) {
  char buf[8];
  if (pct < 0) strlcpy(buf, "--", sizeof(buf));
  else fmtPct(buf, sizeof(buf), pct);
  text(x, y + 9, lbl, F_SMALL, C_MUTED);
  bar(x + 32, y + 3, 32, 5, pct < 0 ? 0 : pct, col, C_TRACK);
  textR(x + 90, y + 9, buf, F_LABEL, pct < 0 ? C_MUTED : C_TEXT);
}

static void drawDash() {
  JsonObjectConst dt = g_state["dt"];
  JsonObjectConst w = g_state["weather"];
  JsonObjectConst ag = g_state["antigravity"];
  JsonArrayConst lims = g_state["limits"].as<JsonArrayConst>();

  if (isPortrait()) {
    const int baseSec = dt["s"] | 0;
    const int addSec = g_haveLiveData ? static_cast<int>((millis() - g_lastUpdateMs) / 1000UL) : static_cast<int>(millis() / 1000UL);
    const int totalSec = ((dt["h"] | 12) * 3600 + (dt["min"] | 0) * 60 + baseSec + addSec) % 86400;
    const int hh = (totalSec / 3600) % 24, mm = (totalSec / 60) % 60, ss = totalSec % 60;
    const int day = dt["d"] | 17, monNum = dt["m"] | 12, yr = dt["y"] | 2026;
    const char* mn = jstr(dt["mn"], "Aralık");
    const char* dn = jstr(dt["dn"], "Perşembe");

    // Top Clock card (x=8, y=8, w=224, h=84)
    rrect(8, 8, 224, 84, 10, C_PANEL);
    const int cx = 48, cy = 50, cr = 30;
    ring(cx, cy, cr, cr - 2, 100, C_TRACK, C_TRACK, C_PANEL);
    const float hAng = (((hh % 12) + mm / 60.0f) * 30.0f - 90.0f) * 0.0174533f;
    const float mAng = ((mm + ss / 60.0f) * 6.0f - 90.0f) * 0.0174533f;
    const float sAng = (ss * 6.0f - 90.0f) * 0.0174533f;
    thickLine(cx, cy, cx + lroundf(cosf(hAng) * 14), cy + lroundf(sinf(hAng) * 14), 2, C_TEXT);
    thickLine(cx, cy, cx + lroundf(cosf(mAng) * 21), cy + lroundf(sinf(mAng) * 21), 1, C_SOFT);
    line(cx, cy, cx + lroundf(cosf(sAng) * 23), cy + lroundf(sinf(sAng) * 23), C_CLAY);
    circle(cx, cy, 3, C_CLAY);

    char dig[14], dateLine[36];
    snprintf(dig, sizeof(dig), "%02d:%02d:%02d", hh, mm, ss);
    textC(156, 46, dig, F_XL, C_TEXT);
    snprintf(dateLine, sizeof(dateLine), "%d %.3s(%d) · %.3s", day, mn, monNum, dn);
    textC(156, 68, dateLine, F_SMALL, C_MUTED);
    char yrLine[12]; snprintf(yrLine, sizeof(yrLine), "%d", yr);
    textC(156, 82, yrLine, F_SMALL, C_CLAY_LT);

    // Calendar card (x=8, y=98, w=224, h=104)
    rrect(8, 98, 224, 104, 10, C_PANEL);
    char calHdr[28]; snprintf(calHdr, sizeof(calHdr), "%s %d", mn, yr);
    textC(120, 111, calHdr, F_LABEL, C_CLAY_LT);
    static const char* WDS[7] = {"Pt", "Sa", "Ça", "Pe", "Cu", "Ct", "Pz"};
    for (int i = 0; i < 7; i++) textC(24 + i * 31, 124, WDS[i], F_SMALL, (i >= 5) ? C_CLAY_DK : C_MUTED);
    const int dim = constrain(dt["dim"] | 30, 28, 31);
    const int firstWd = constrain(dt["first_wd"] | 0, 0, 6);
    const int rowH = (firstWd + dim > 35) ? 12 : 14;
    for (int d = 1; d <= dim; d++) {
      const int idx = firstWd + (d - 1);
      const int dx = 24 + (idx % 7) * 31;
      const int dy = 136 + (idx / 7) * rowH;
      char db[4]; snprintf(db, sizeof(db), "%d", d);
      if (d == day) { circle(dx, dy - 4, 6, C_CLAY); textC(dx, dy, db, F_LABEL, C_BG); }
      else textC(dx, dy, db, F_SMALL, ((idx % 7) >= 5) ? C_MUTED : C_TEXT);
    }

    // Weather card (x=8, y=208, w=224, h=42)
    rrect(8, 208, 224, 42, 8, C_PANEL);
    drawWeatherIcon(12, 212, w["code"] | 1);
    char wTop[36]; snprintf(wTop, sizeof(wTop), "%s · %d°C", jstr(w["city"], "İstanbul"), w["temp"] | 0);
    textFit(48, 225, wTop, F_BODY_B, C_TEXT, 118);
    textFit(48, 241, jstr(w["desc"], "Bulutlu"), F_SMALL, C_MUTED, 118);
    const int rain = w["rain"] | 0;
    char rainBuf[10]; fmtPct(rainBuf, sizeof(rainBuf), rain);
    rrect(172, 213, 54, 32, 6, C_ROW);
    textC(199, 224, "Yağmur", F_SMALL, C_MUTED);
    textC(199, 240, rainBuf, F_LABEL, C_CYAN);

    // Quotas card (x=8, y=256, w=224, h=48)
    rrect(8, 256, 224, 48, 8, C_PANEL);
    int cl5 = (!lims.isNull() && lims.size() > 0) ? (lims[0]["p5"] | -1) : -1;
    int clW = (!lims.isNull() && lims.size() > 0) ? (lims[0]["pw"] | -1) : -1;
    drawDashQuotaCell(14,  262, "G 5s",  ag["gem_5"] | 0, C_ANTIGRAV);
    drawDashQuotaCell(14,  282, "CG 5s", ag["cg_5"] | 0,  C_PURPLE);
    drawDashQuotaCell(122, 262, "CL 5s", cl5,             C_CLAY);
    drawDashQuotaCell(122, 282, "CL 7g", clW,             C_CLAY);
    dots();
    return;
  }

  // --- TOP-LEFT: Analog + Digital Clock Card (x=8, y=6, w=132, h=118)
  rrect(8, 6, 132, 118, 10, C_PANEL);
  const int cx = 74, cy = 46, cr = 34;
  ring(cx, cy, cr, cr - 2, 100, C_TRACK, C_TRACK, C_PANEL);
  for (int i = 0; i < 12; i++) {
    const float a = (i * 30.0f - 90.0f) * 0.0174533f;
    const int r0 = (i % 3 == 0) ? (cr - 7) : (cr - 4);
    line(cx + lroundf(cosf(a) * r0), cy + lroundf(sinf(a) * r0),
         cx + lroundf(cosf(a) * (cr - 2)), cy + lroundf(sinf(a) * (cr - 2)),
         (i % 3 == 0) ? C_SOFT : C_MUTED);
  }
  const int baseSec = dt["s"] | 0;
  const int addSec = g_haveLiveData ? static_cast<int>((millis() - g_lastUpdateMs) / 1000UL) : static_cast<int>(millis() / 1000UL);
  const int totalSec = ((dt["h"] | 12) * 3600 + (dt["min"] | 0) * 60 + baseSec + addSec) % 86400;
  const int hh = (totalSec / 3600) % 24;
  const int mm = (totalSec / 60) % 60;
  const int ss = totalSec % 60;

  const float hAng = (((hh % 12) + mm / 60.0f) * 30.0f - 90.0f) * 0.0174533f;
  const float mAng = ((mm + ss / 60.0f) * 6.0f - 90.0f) * 0.0174533f;
  const float sAng = (ss * 6.0f - 90.0f) * 0.0174533f;
  thickLine(cx, cy, cx + lroundf(cosf(hAng) * 17), cy + lroundf(sinf(hAng) * 17), 2, C_TEXT);
  thickLine(cx, cy, cx + lroundf(cosf(mAng) * 24), cy + lroundf(sinf(mAng) * 24), 1, C_SOFT);
  line(cx, cy, cx + lroundf(cosf(sAng) * 27), cy + lroundf(sinf(sAng) * 27), C_CLAY);
  circle(cx, cy, 3, C_CLAY);

  char dig[14];
  snprintf(dig, sizeof(dig), "%02d:%02d:%02d", hh, mm, ss);
  textC(cx, 100, dig, F_MED, C_TEXT);
  const int day = dt["d"] | 17;
  const int monNum = dt["m"] | 12;
  const int yr = dt["y"] | 2026;
  const char* mn = jstr(dt["mn"], "Aralık");
  const char* dn = jstr(dt["dn"], "Perşembe");
  char dateLine[34];
  snprintf(dateLine, sizeof(dateLine), "%d %.3s(%d) · %.3s · %d", day, mn, monNum, dn, yr);
  textC(cx, 118, dateLine, F_SMALL, C_MUTED);

  // --- TOP-RIGHT: 30/31-Day Calendar Card (x=146, y=6, w=166, h=118)
  rrect(146, 6, 166, 118, 10, C_PANEL);
  char calHdr[28];
  snprintf(calHdr, sizeof(calHdr), "%s %d", mn, dt["y"] | 2026);
  textC(229, 19, calHdr, F_LABEL, C_CLAY_LT);
  static const char* WDS[7] = {"Pt", "Sa", "Ça", "Pe", "Cu", "Ct", "Pz"};
  for (int i = 0; i < 7; i++) {
    textC(158 + i * 23, 32, WDS[i], F_SMALL, (i >= 5) ? C_CLAY_DK : C_MUTED);
  }
  const int dim = constrain(dt["dim"] | 30, 28, 31);
  const int firstWd = constrain(dt["first_wd"] | 0, 0, 6);
  const int rowH = (firstWd + dim > 35) ? 13 : 15;
  for (int d = 1; d <= dim; d++) {
    const int idx = firstWd + (d - 1);
    const int col = idx % 7;
    const int row = idx / 7;
    const int dx = 158 + col * 23;
    const int dy = 45 + row * rowH;
    char db[4];
    snprintf(db, sizeof(db), "%d", d);
    if (d == day) {
      circle(dx, dy - 4, 7, C_CLAY);
      textC(dx, dy, db, F_LABEL, C_BG);
    } else {
      textC(dx, dy, db, F_SMALL, (col >= 5) ? C_MUTED : C_TEXT);
    }
  }

  // --- MIDDLE: Weather Card (x=8, y=128, w=304, h=42)
  rrect(8, 128, 304, 42, 8, C_PANEL);
  drawWeatherParticles(w["code"] | 0, C->frame, 10, 130, 166, 38);
  drawWeatherIcon(14, 132, w["code"] | 1);
  char wTop[40];
  snprintf(wTop, sizeof(wTop), "%s · %d°C", jstr(w["city"], "İstanbul"), w["temp"] | 0);
  textFit(52, 145, wTop, F_BODY_B, C_TEXT, 122);
  char wSub[36];
  const int tM = w["t_morn"] | (w["temp"] | 0);
  const int tE = w["t_eve"] | (w["temp"] | 0);
  snprintf(wSub, sizeof(wSub), "%s · %d°/%d°", jstr(w["desc"], "Bulutlu"), tM, tE);
  textFit(52, 162, wSub, F_SMALL, C_MUTED, 122);

  // AQI badge
  const int aqi = w["aqi"] | -1;
  rrect(178, 133, 62, 32, 6, C_ROW);
  textC(209, 144, "AQI", F_SMALL, C_MUTED);
  char aqiBuf[16];
  if (aqi < 0) strlcpy(aqiBuf, "--", sizeof(aqiBuf));
  else snprintf(aqiBuf, sizeof(aqiBuf), "%d %s", aqi, jstr(w["aqi_lbl"]));
  textFit(182, 160, aqiBuf, F_LABEL, aqiColor(aqi), 54);

  // Rain badge
  const int rain = w["rain"] | 0;
  rrect(244, 133, 62, 32, 6, C_ROW);
  textC(275, 144, "Yağmur", F_SMALL, C_MUTED);
  char rainBuf[10];
  fmtPct(rainBuf, sizeof(rainBuf), rain);
  textC(275, 160, rainBuf, F_BODY_B, C_CYAN);

  // --- BOTTOM: 4 Antigravity + 2 Claude Quotas (x=8, y=174, w=304, h=50)
  rrect(8, 174, 304, 50, 8, C_PANEL);
  const int gem5 = ag["gem_5"] | 0;
  const int gemW = ag["gem_w"] | 0;
  const int cg5  = ag["cg_5"]  | 0;
  const int cgW  = ag["cg_w"]  | 0;
  int cl5 = -1, clW = -1;
  if (!lims.isNull() && lims.size() > 0) {
    cl5 = lims[0]["p5"] | -1;
    clW = lims[0]["pw"] | -1;
  }
  drawDashQuotaCell(14,  181, "G 5s",  gem5, C_ANTIGRAV);
  drawDashQuotaCell(14,  201, "G 7g",  gemW, C_ANTIGRAV);
  drawDashQuotaCell(112, 181, "CG 5s", cg5,  C_PURPLE);
  drawDashQuotaCell(112, 201, "CG 7g", cgW,  C_PURPLE);
  rect(208, 180, 1, 38, C_TRACK);
  drawDashQuotaCell(214, 181, "CL 5s", cl5,  C_CLAY);
  drawDashQuotaCell(214, 201, "CL 7g", clW,  C_CLAY);

  dots();
}

// --------------------------------------------------------------- LIMITS
static void drawLimits() {
  topBar(L().limits, C_MUTED);
  JsonArrayConst lims = g_state["limits"].as<JsonArrayConst>();
  const int count = lims.isNull() ? 0 : lims.size();

  if (isPortrait()) {
    int cy = 28, idx = 0;
    for (JsonObjectConst l : lims) {
      const uint16_t col = jcolor(l["color"], C_CLAY);
      rrect(8, cy, 224, 86, 8, C_PANEL);
      circle(20, cy + 14, 4, col);
      textFit(28, cy + 18, jstr(l["name"]), F_BODY_B, C_TEXT, 130);
      textR(224, cy + 17, jstr(l["r5"], "-"), F_SMALL, C_MUTED);

      const int p5 = l["p5"] | -1, pw = l["pw"] | -1;
      char s5[8], sw[8];
      if (p5 < 0) strlcpy(s5, "--", sizeof(s5)); else fmtPct(s5, sizeof(s5), p5);
      if (pw < 0) strlcpy(sw, "--", sizeof(sw)); else fmtPct(sw, sizeof(sw), pw);

      text(16, cy + 42, L().fiveShort, F_LABEL, C_MUTED);
      bar(46, cy + 36, 132, 6, p5 < 0 ? 0 : p5, col, C_TRACK);
      textR(224, cy + 43, s5, F_LABEL, p5 < 0 ? C_MUTED : C_TEXT);

      text(16, cy + 68, "7g", F_LABEL, C_MUTED);
      bar(46, cy + 62, 132, 6, pw < 0 ? 0 : pw, col, C_TRACK);
      textR(224, cy + 69, sw, F_LABEL, pw < 0 ? C_MUTED : C_TEXT);

      cy += 92;
      if (++idx >= 3) break;
    }
    dots();
    return;
  }

  if (count >= 3) {
    // 3-provider stacked cards: Claude, Antigravity, Codex (5h + Weekly)
    int cy = 27;
    int idx = 0;
    for (JsonObjectConst l : lims) {
      const uint16_t col = jcolor(l["color"], C_CLAY);
      rrect(12, cy, 296, 58, 8, C_PANEL);
      circle(24, cy + 13, 4, col);
      textFit(33, cy + 17, jstr(l["name"]), F_BODY_B, C_TEXT, 145);

      const int p5 = l["p5"] | -1;
      const int pw = l["pw"] | -1;
      char s5[8], sw[8];
      if (p5 < 0) strlcpy(s5, "--", sizeof(s5)); else fmtPct(s5, sizeof(s5), p5);
      if (pw < 0) strlcpy(sw, "--", sizeof(sw)); else fmtPct(sw, sizeof(sw), pw);

      textR(300, cy + 16, jstr(l["r5"], "-"), F_SMALL, C_MUTED);

      text(22, cy + 34, L().fiveShort, F_LABEL, C_MUTED);
      bar(48, cy + 28, 128, 6, p5 < 0 ? 0 : p5, col, C_TRACK);
      text(182, cy + 35, s5, F_LABEL, p5 < 0 ? C_MUTED : C_TEXT);

      text(22, cy + 50, "7g", F_LABEL, C_MUTED);
      bar(48, cy + 44, 128, 6, pw < 0 ? 0 : pw, col, C_TRACK);
      text(182, cy + 51, sw, F_LABEL, pw < 0 ? C_MUTED : C_TEXT);
      textR(300, cy + 50, jstr(l["rw"], ""), F_SMALL, C_MUTED);

      cy += 63;
      if (++idx >= 3) break;
    }
    dots();
    return;
  }

  int cx = 12;
  for (JsonObjectConst l : lims) {
    const int cw = 144, cy = 30;
    const uint16_t col = jcolor(l["color"], C_CLAY);
    rrect(cx, cy, cw, 176, 10, C_PANEL);
    circle(cx + 14, cy + 15, 4, col);
    textFit(cx + 23, cy + 19, jstr(l["name"]), F_BODY_B, C_TEXT, cw - 30);

    const int p5 = l["p5"] | 0;
    ring(cx + 40, cy + 66, 30, 23, p5 < 0 ? 0 : p5, col, C_TRACK, C_PANEL);
    char pct[8];
    if (p5 < 0) strlcpy(pct, "--", sizeof(pct)); else fmtPct(pct, sizeof(pct), p5);
    textC(cx + 40, cy + 71, pct, F_MED, C_TEXT);

    text(cx + 78, cy + 58, L().fiveHours, F_LABEL, C_MUTED);
    textFit(cx + 78, cy + 75, jstr(l["r5"], "-"), F_BODY_B, C_TEXT, cw - 82);

    const int pw = l["pw"] | 0;
    if (pw < 0) strlcpy(pct, "--", sizeof(pct)); else fmtPct(pct, sizeof(pct), pw);
    text(cx + 10, cy + 124, L().weekly, F_LABEL, C_MUTED);
    textR(cx + cw - 10, cy + 124, pct, F_LABEL, C_TEXT);
    bar(cx + 10, cy + 130, cw - 20, 6, pw < 0 ? 0 : pw, col, C_TRACK);
    textFit(cx + 10, cy + 154, jstr(l["rw"]), F_SMALL, C_MUTED, cw - 20);

    cx += cw + 8;
    if (cx > 200) break;
  }
  dots();
}

// --------------------------------------------------------------- AGENDA
static void drawAgenda() {
  topBar(L().agenda, C_MUTED);
  JsonArrayConst arr = g_state["agenda"].as<JsonArrayConst>();
  if (arr.isNull() || arr.size() == 0) {
    textC(W / 2, H / 2, L().noEvents, F_BODY, C_MUTED);
    dots();
    return;
  }
  const int maxRows = isPortrait() ? 5 : 4;
  const int step = isPortrait() ? 54 : 48;
  const int rowH = isPortrait() ? 48 : 43;
  int i = 0;
  for (JsonObjectConst ev : arr) {
    const int y = 28 + i * step;
    const bool live = ev["live"] | false;
    const uint16_t col = live ? C_GREEN : jcolor(ev["color"], C_CLAY);
    rrect(10, y, W - 20, rowH, 8, live ? C_ROW_SEL : C_PANEL);
    rect(10, y + 6, 4, rowH - 12, col);
    textFit(22, y + 18, jstr(ev["time"]), F_BODY_B, live ? C_GREEN : C_TEXT, 78);
    textR(W - 18, y + 18, jstr(ev["when"]), F_LABEL, live ? C_GREEN : C_AMBER);
    textFit(22, y + 36, jstr(ev["title"]), F_BODY, C_SOFT, W - 40);
    if (++i >= maxRows) break;
  }
  dots();
}

// ------------------------------------------------------------ PC MONITOR
static uint16_t thermColor(int pct, int warn = 75, int crit = 88) {
  if (pct >= crit) return C_RED;
  if (pct >= warn) return C_AMBER;
  return C_GREEN;
}

static void fmtDiskSize(int gb, char* out, size_t cap) {
  if (gb >= 1024) {
    const float tb = gb / 1024.0f;
    if (fabsf(tb - roundf(tb)) < 0.06f) snprintf(out, cap, "%.0fTB", tb);
    else snprintf(out, cap, "%.1fTB", tb);
  } else {
    snprintf(out, cap, "%dGB", gb);
  }
}

static void drawPc() {
  JsonObjectConst pc = g_state["pc"];
  topBar(L().pcMonitor, C_MUTED);

  const int cpu  = pc["cpu_pct"] | 0;
  const int cpuT = pc["cpu_temp"] | -1;
  const float cpuGhz = pc["cpu_ghz"] | 0.0f;
  const int gpuT = pc["gpu_temp"] | 0;
  const int gpuP = pc["gpu_pct"] | 0;
  const int vramP = pc["vram_pct"] | 0;
  const float vUsed = pc["vram_used"] | 0.0f;
  const float vTot  = pc["vram_total"] | 0.0f;
  const int ramP = pc["ram_pct"] | 0;
  const float rUsed = pc["ram_used"] | 0.0f;
  const float rTot  = pc["ram_total"] | 0.0f;
  const float rAvail = pc["ram_avail"].isNull() ? max(0.0f, rTot - rUsed) : (pc["ram_avail"] | 0.0f);
  const int diskFree = pc["disk_free"] | 0;
  const int diskTot  = pc["disk_total"] | 0;
  const int diskP = pc["disk_pct"] | 0;
  const char* dl = jstr(pc["net_dl"], "0 KB/s");
  const char* ul = jstr(pc["net_ul"], "0 KB/s");
  const bool mic = g_state["mic"] | false;

  char val[36], dTotBuf[12], dFreeBuf[12];
  fmtDiskSize(diskTot, dTotBuf, sizeof(dTotBuf));
  fmtDiskSize(diskFree, dFreeBuf, sizeof(dFreeBuf));

  if (isPortrait()) {
    // Complete 240x320 portrait PC Monitor — CPU GHz, avail RAM, total+free Disk included
    rrect(8, 26, 109, 80, 8, C_PANEL);
    text(14, 40, "CPU", F_LABEL, C_MUTED);
    if (cpuGhz > 0.1f) {
      snprintf(val, sizeof(val), "%.2fGHz", cpuGhz);
      textR(112, 40, val, F_SMALL, C_AMBER);
    }
    snprintf(val, sizeof(val), "%%%d", cpu); text(14, 62, val, F_LARGE, C_TEXT);
    if (cpuT > 0) snprintf(val, sizeof(val), "%dC", cpuT); else strlcpy(val, "--", sizeof(val));
    textR(112, 62, val, F_BODY_B, cpuT > 0 ? thermColor(cpuT, 78, 90) : C_MUTED);
    textFit(14, 80, jstr(pc["cpu_name"], "CPU"), F_SMALL, C_CYAN, 97);
    bar(14, 92, 97, 6, cpu, thermColor(cpu, 70, 90), C_TRACK);

    rrect(123, 26, 109, 80, 8, C_PANEL);
    text(129, 40, "GPU", F_LABEL, C_MUTED);
    snprintf(val, sizeof(val), "%%%d", gpuP); text(129, 62, val, F_LARGE, C_TEXT);
    snprintf(val, sizeof(val), "%dC", gpuT); textR(227, 62, val, F_BODY_B, thermColor(gpuT, 75, 86));
    textFit(129, 80, jstr(pc["gpu_name"], "GPU"), F_SMALL, C_SOFT, 97);
    bar(129, 92, 97, 6, gpuP, thermColor(gpuP, 75, 92), C_TRACK);

    rrect(8, 111, 109, 66, 8, C_PANEL);
    text(14, 125, "VRAM", F_LABEL, C_MUTED);
    snprintf(val, sizeof(val), "%%%d", vramP); textR(112, 125, val, F_LABEL, C_SOFT);
    snprintf(val, sizeof(val), "%.1f/%.0f GB", vUsed, vTot); textFit(14, 148, val, F_BODY_B, C_TEXT, 97);
    bar(14, 162, 97, 5, vramP, thermColor(vramP, 78, 92), C_TRACK);

    rrect(123, 111, 109, 66, 8, C_PANEL);
    text(129, 125, "RAM", F_LABEL, C_MUTED);
    snprintf(val, sizeof(val), "%%%d", ramP); textR(227, 125, val, F_LABEL, C_SOFT);
    snprintf(val, sizeof(val), "%.1f/%.0fG", rUsed, rTot); textFit(129, 143, val, F_BODY_B, C_TEXT, 97);
    snprintf(val, sizeof(val), trEn("%.1fG boş", "%.1fG free"), rAvail);
    textFit(129, 156, val, F_SMALL, C_GREEN, 97);
    bar(129, 164, 97, 5, ramP, thermColor(ramP, 78, 92), C_TRACK);

    // Network Speed Card with AĞ label + green DL arrow + cyan UL arrow
    rrect(8, 182, 224, 54, 8, C_PANEL);
    text(15, 213, trEn("AĞ", "NET"), F_LABEL, C_MUTED);
    rrect(40, 188, 34, 18, 4, rgb(0x183422));
    line(47, 192, 47, 202, C_GREEN); line(44, 199, 47, 202, C_GREEN); line(50, 199, 47, 202, C_GREEN);
    text(54, 201, "DL", F_LABEL, C_GREEN);
    textFit(80, 201, dl, F_BODY_B, C_TEXT, 144);

    rrect(40, 211, 34, 18, 4, rgb(0x162C3D));
    line(47, 215, 47, 225, C_CYAN); line(44, 218, 47, 215, C_CYAN); line(50, 218, 47, 215, C_CYAN);
    text(54, 224, "UL", F_LABEL, C_CYAN);
    textFit(80, 224, ul, F_BODY_B, C_TEXT, 144);

    // Bottom Disk C: total + free + % dolu / MİK AÇIK badge
    rrect(8, 241, 224, 58, 8, C_PANEL);
    const uint16_t dCol = (diskFree > 0 && diskFree < 15) ? C_RED : ((diskFree > 0 && diskFree < 25) ? C_AMBER : C_CYAN);
    if (diskTot > 0) {
      if (L().percentFirst) snprintf(val, sizeof(val), "C: %s'da %s boş", dTotBuf, dFreeBuf);
      else snprintf(val, sizeof(val), "C: %s free / %s", dFreeBuf, dTotBuf);
    } else {
      snprintf(val, sizeof(val), trEn("Disk C: %s boş", "Disk C: %s free"), dFreeBuf);
    }
    textFit(15, 261, val, F_BODY_B, dCol, mic ? 138 : 158);
    if (mic) {
      rrect(156, 248, 68, 16, 4, C_RED);
      textC(190, 260, trEn("MİK AÇIK", "MIC ON"), F_SMALL, C_TEXT);
    } else {
      snprintf(val, sizeof(val), trEn("%%%d dolu", "%d%% used"), diskP);
      textR(224, 261, val, F_SMALL, C_MUTED);
    }
    bar(15, 278, 208, 6, diskP, dCol, C_TRACK);
    dots();
    return;
  }
  // Card 1: CPU (% + °C + GHz + CPU hardware name)
  rrect(12, 28, 144, 62, 8, C_PANEL);
  text(22, 43, "CPU", F_LABEL, C_MUTED);
  if (cpuGhz > 0.1f) {
    textFit(48, 43, jstr(pc["cpu_name"], "CPU"), F_SMALL, C_CYAN, 52);
    snprintf(val, sizeof(val), "%.2fGHz", cpuGhz);
    textR(146, 43, val, F_SMALL, C_AMBER);
  } else {
    textFit(54, 43, jstr(pc["cpu_name"], "CPU"), F_SMALL, C_CYAN, 94);
  }
  snprintf(val, sizeof(val), "%%%d", cpu);
  text(22, 69, val, F_LARGE, C_TEXT);
  if (cpuT > 0) snprintf(val, sizeof(val), "%d C", cpuT);
  else strlcpy(val, "-- C", sizeof(val));
  textR(146, 69, val, F_MED, cpuT > 0 ? thermColor(cpuT, 78, 90) : C_MUTED);
  bar(22, 78, 124, 6, cpu, thermColor(cpu, 70, 90), C_TRACK);

  // Card 2: GPU (% + °C)
  rrect(164, 28, 144, 62, 8, C_PANEL);
  text(174, 43, "GPU", F_LABEL, C_MUTED);
  textFit(208, 43, jstr(pc["gpu_name"], "GPU"), F_SMALL, C_SOFT, 92);
  snprintf(val, sizeof(val), "%%%d", gpuP);
  text(174, 69, val, F_LARGE, C_TEXT);
  snprintf(val, sizeof(val), "%d C", gpuT);
  textR(298, 69, val, F_MED, thermColor(gpuT, 75, 86));
  bar(174, 78, 124, 6, gpuP, thermColor(gpuP, 75, 92), C_TRACK);

  // Card 3: VRAM
  rrect(12, 95, 144, 56, 8, C_PANEL);
  text(22, 110, "VRAM", F_LABEL, C_MUTED);
  snprintf(val, sizeof(val), "%%%d", vramP);
  textR(146, 110, val, F_LABEL, C_SOFT);
  snprintf(val, sizeof(val), "%.1f/%.0f GB", vUsed, vTot);
  textFit(22, 132, val, F_MED, C_TEXT, 124);
  bar(22, 140, 124, 5, vramP, thermColor(vramP, 78, 92), C_TRACK);

  // Card 4: RAM (used/total + available RAM + %)
  rrect(164, 95, 144, 56, 8, C_PANEL);
  text(174, 110, "RAM", F_LABEL, C_MUTED);
  snprintf(val, sizeof(val), trEn("Boş: %.1fGB", "Free: %.1fGB"), rAvail);
  textR(298, 110, val, F_SMALL, C_GREEN);
  snprintf(val, sizeof(val), "%.1f/%.0f GB", rUsed, rTot);
  textFit(174, 132, val, F_BODY_B, C_TEXT, 88);
  snprintf(val, sizeof(val), "%%%d", ramP);
  textR(298, 132, val, F_LABEL, C_SOFT);
  bar(174, 140, 124, 5, ramP, thermColor(ramP, 78, 92), C_TRACK);

  // Network Speed Row: Download (down arrow) & Upload (up arrow)
  rrect(12, 156, 296, 28, 7, C_PANEL);
  text(20, 174, trEn("AĞ", "NET"), F_LABEL, C_MUTED);
  rrect(40, 162, 34, 16, 3, rgb(0x183422));
  line(47, 165, 47, 174, C_GREEN);
  line(44, 171, 47, 174, C_GREEN);
  line(50, 171, 47, 174, C_GREEN);
  text(54, 174, "DL", F_LABEL, C_GREEN);
  textFit(78, 174, dl, F_BODY_B, C_TEXT, 86);

  rrect(168, 162, 34, 16, 3, rgb(0x162C3D));
  line(175, 165, 175, 174, C_CYAN);
  line(172, 168, 175, 165, C_CYAN);
  line(178, 168, 175, 165, C_CYAN);
  text(182, 174, "UL", F_LABEL, C_CYAN);
  textFit(206, 174, ul, F_BODY_B, C_TEXT, 96);

  // Bottom Disk C: total + free + Mic ON-AIR badge
  rrect(12, 189, 296, 32, 7, C_PANEL);
  const uint16_t dCol = (diskFree > 0 && diskFree < 15) ? C_RED : ((diskFree > 0 && diskFree < 25) ? C_AMBER : C_CYAN);
  if (diskTot > 0) {
    if (L().percentFirst) snprintf(val, sizeof(val), "Disk C: %s'da %s boş", dTotBuf, dFreeBuf);
    else snprintf(val, sizeof(val), "Disk C: %s free / %s", dFreeBuf, dTotBuf);
  } else {
    snprintf(val, sizeof(val), trEn("Disk C: %s boş", "Disk C: %s free"), dFreeBuf);
  }
  textFit(20, 205, val, F_BODY_B, dCol, mic ? 202 : 216);
  if (mic) {
    rrect(226, 193, 74, 14, 3, C_RED);
    textC(263, 204, trEn("MİK AÇIK", "MIC ON"), F_LABEL, C_TEXT);
  } else {
    snprintf(val, sizeof(val), trEn("%%%d dolu", "%d%% used"), diskP);
    textR(298, 205, val, F_SMALL, C_MUTED);
  }
  bar(20, 211, 280, 5, diskP, dCol, C_TRACK);
  dots();
}

// -------------------------------------------------------- ANTIGRAVITY 4-QUOTA
static uint16_t agyRingColor(int pct) {
  if (pct < 15) return C_RED;
  if (pct < 35) return C_AMBER;
  return C_GREEN;
}

static void drawAgyCard(int cy, uint16_t dotCol, const char* title,
                        int pw, const char* rw, int p5, const char* r5) {
  if (isPortrait()) {
    rrect(8, cy, 224, 128, 9, C_PANEL);
    circle(20, cy + 14, 4, dotCol);
    textFit(30, cy + 18, title, F_BODY_B, C_TEXT, 196);
    ring(60, cy + 66, 28, 21, pw, agyRingColor(pw), C_TRACK, C_PANEL);
    char buf[8]; fmtPct(buf, sizeof(buf), pw);
    textC(60, cy + 71, buf, F_BODY_B, C_TEXT);
    textC(60, cy + 108, L().weekly, F_SMALL, C_MUTED);
    textC(60, cy + 121, rw, F_LABEL, C_TEXT);

    ring(176, cy + 66, 28, 21, p5, agyRingColor(p5), C_TRACK, C_PANEL);
    fmtPct(buf, sizeof(buf), p5);
    textC(176, cy + 71, buf, F_BODY_B, C_TEXT);
    textC(176, cy + 108, L().fiveHours, F_SMALL, C_MUTED);
    textC(176, cy + 121, r5, F_LABEL, C_TEXT);
    return;
  }
  rrect(12, cy, 296, 90, 8, C_PANEL);
  circle(24, cy + 13, 4, dotCol);
  textFit(34, cy + 17, title, F_BODY_B, C_TEXT, 260);

  // Left: Weekly
  ring(44, cy + 54, 24, 18, pw, agyRingColor(pw), C_TRACK, C_PANEL);
  char buf[8];
  fmtPct(buf, sizeof(buf), pw);
  textC(44, cy + 58, buf, F_BODY_B, C_TEXT);
  text(75, cy + 48, L().weekly, F_LABEL, C_MUTED);
  textFit(75, cy + 65, rw, F_BODY_B, C_TEXT, 78);

  // Right: 5h
  ring(192, cy + 54, 24, 18, p5, agyRingColor(p5), C_TRACK, C_PANEL);
  fmtPct(buf, sizeof(buf), p5);
  textC(192, cy + 58, buf, F_BODY_B, C_TEXT);
  text(223, cy + 48, L().fiveHours, F_LABEL, C_MUTED);
  textFit(223, cy + 65, r5, F_BODY_B, C_TEXT, 78);
}

static void drawAntigravity() {
  topBar(L().antigravityTitle, C_MUTED);
  JsonObjectConst ag = g_state["antigravity"];
  const int gemW = ag["gem_w"] | 43;
  const int gem5 = ag["gem_5"] | 63;
  const int cgW  = ag["cg_w"]  | 82;
  const int cg5  = ag["cg_5"]  | 64;
  drawAgyCard(28,  C_ANTIGRAV, "Gemini Modelleri",        gemW, jstr(ag["gem_wr"], "5g 3s"),
                                                          gem5, jstr(ag["gem_5r"], "4s 6d"));
  drawAgyCard(isPortrait() ? 164 : 124, C_CLAY, "Claude & GPT Modelleri", cgW, jstr(ag["cg_wr"], "6g 21s"),
                                                                          cg5, jstr(ag["cg_5r"], "2s 47d"));
  dots();
}

// ---------------------------------------------------------------- MACROS
static void drawMacroGrid(const char* stateKey, const char* titlePrefix) {
  JsonObjectConst mac = g_state[stateKey];
  JsonObjectConst ss = g_state["sys_stat"];
  const int page = mac["page"] | 0;
  const int pages = max(1, mac["pages"] | 1);
  const int cols = constrain(mac["cols"] | 3, 2, 4);
  const int rows = constrain(mac["rows"] | 2, 2, 3);
  const bool micMuted = (g_state["mic_muted"] | false) || (ss["mic_muted"] | false);
  const bool dndOn = ss["dnd"] | false;
  const bool nlOn = ss["night"] | false;
  const int volVal = ss["vol"] | -1;
  const int brVal = ss["bright"] | -1;
  const char* audName = jstr(ss["audio"], "");

  char hdr[40];
  if (pages > 1) snprintf(hdr, sizeof(hdr), "%s %d/%d · %s", titlePrefix, page + 1, pages, jstr(mac["app"], "GENEL"));
  else snprintf(hdr, sizeof(hdr), "%s · %s", titlePrefix, jstr(mac["app"], "GENEL"));
  topBar(hdr, C_MUTED);

  JsonArrayConst keys = mac["keys"].as<JsonArrayConst>();
  static const char* FALLBACK[6] = {"Oynat/Dur", "Sonraki", "Sessiz", "Ekran Al", "Kaydet", "Geri Al"};
  const int gap = 6;
  const int gridW = W - 20;
  const int gridH = isPortrait() ? 236 : 160;
  const int dCols = isPortrait() ? min(cols, 3) : cols;
  const int total = cols * rows;
  const int dRows = isPortrait() ? ((total + dCols - 1) / dCols) : rows;
  const int bw = (gridW - (dCols - 1) * gap) / dCols;
  const int bh = (gridH - (dRows - 1) * gap) / dRows;
  const uint8_t* font = (dCols >= 4 || dRows >= 3 || isPortrait()) ? F_LABEL : F_BODY_B;

  const uint8_t bank = (!strcmp(stateKey, "macros2")) ? 1 : 0;
  const uint32_t nowMs = millis();

  for (int i = 0; i < total; i++) {
    const int col = i % dCols;
    const int row = i / dCols;
    const int x = 10 + col * (bw + gap);
    const int y = 28 + row * (bh + gap);
    const bool hit = (i == C->macroFlash);
    uint16_t kcol = C_CLAY;
    const char* lbl = (i < 6) ? FALLBACK[i] : "-";
    int dispMode = 0;
    if (!keys.isNull() && i < static_cast<int>(keys.size())) {
      JsonVariantConst kv = keys[i];
      if (kv.is<JsonObjectConst>()) {
        lbl = jstr(kv["l"], lbl);
        kcol = jcolor(kv["c"], C_CLAY);
        dispMode = kv["m"] | 0;
      } else {
        lbl = jstr(kv, lbl);
      }
    }
    char sub[18] = "";
    bool stateHot = false;
    uint16_t hotBg = rgb(0x451218);

    if (strstr(lbl, "Mik") != nullptr || strstr(lbl, "MİK") != nullptr) {
      if (micMuted) {
        lbl = "MİK KAPALI";
        kcol = C_RED;
        stateHot = true;
        hotBg = rgb(0x451218);
      } else {
        strlcpy(sub, "Açık", sizeof(sub));
      }
    } else if (strstr(lbl, "Çıkış") != nullptr) {
      if (*audName) strlcpy(sub, audName, sizeof(sub));
    } else if (strstr(lbl, "Odak") != nullptr || strstr(lbl, "DND") != nullptr) {
      if (dndOn) {
        stateHot = true;
        hotBg = rgb(0x2A1A4A);
        kcol = C_PURPLE;
        strlcpy(sub, "AÇIK", sizeof(sub));
      } else {
        strlcpy(sub, "Kapalı", sizeof(sub));
      }
    } else if (strstr(lbl, "Gece") != nullptr) {
      if (nlOn) {
        stateHot = true;
        hotBg = rgb(0x36280B);
        kcol = C_AMBER;
        strlcpy(sub, "AÇIK", sizeof(sub));
      } else {
        strlcpy(sub, "Kapalı", sizeof(sub));
      }
    } else if ((strstr(lbl, "Ses -") != nullptr || strstr(lbl, "Ses +") != nullptr) && volVal >= 0) {
      snprintf(sub, sizeof(sub), "%%%d", volVal);
    } else if (strstr(lbl, "Parlak") != nullptr && brVal >= 0) {
      snprintf(sub, sizeof(sub), "%%%d", brVal);
    } else if (strstr(lbl, "Pomodoro") != nullptr) {
      snprintf(sub, sizeof(sub), "%d:%02d", C->pomoRemSec / 60, C->pomoRemSec % 60);
    }

    rrect(x, y, bw, bh, 8, hit ? kcol : (stateHot ? hotBg : C_PANEL));
    rrect(x, y, bw, 4, 2, hit ? C_TEXT : kcol);
    rrectLine(x, y, bw, bh, 8, hit ? C_TEXT : (stateHot ? kcol : C_TRACK));

    const bool hasImg = (dispMode == 1 || dispMode == 2) && macroImgHas(bank, static_cast<uint8_t>(i));
    if (hasImg && dispMode == 1) {
      // Image / GIF only
      macroImgDraw(bank, static_cast<uint8_t>(i), x + 4, y + 6, bw - 8, bh - 10, nowMs);
    } else if (hasImg && dispMode == 2 && bh >= 34) {
      // Top Image / GIF + Bottom label (Landscape & Portrait full text preserved)
      const int lblBand = (bh >= 56) ? 16 : 13;
      const int imgH = max(14, bh - 8 - lblBand);
      macroImgDraw(bank, static_cast<uint8_t>(i), x + 4, y + 6, bw - 8, imgH, nowMs);
      const uint8_t* lf = (bw < 74 || bh < 56) ? F_SMALL : F_LABEL;
      const int tw = textW(lbl, lf);
      if (tw <= bw - 8) {
        textC(x + bw / 2, y + bh - 4, lbl, lf, hit ? C_BG : C_TEXT);
      } else {
        textFit(x + 4, y + bh - 4, lbl, lf, hit ? C_BG : C_TEXT, bw - 8);
      }
    } else if (*sub && bh >= 42) {
      textFit(x + 4, y + (bh / 2) - 2, lbl, font, hit ? C_BG : C_TEXT, bw - 8);
      textFit(x + 4, y + (bh / 2) + 14, sub, F_SMALL, hit ? C_BG : kcol, bw - 8);
    } else {
      textFit(x + 4, y + (bh / 2) + 5, lbl, font, hit ? C_BG : C_TEXT, bw - 8);
    }
  }

  const int fy = isPortrait() ? 272 : 194;
  const int fh = isPortrait() ? 36 : 34;
  const int sideW = isPortrait() ? 66 : 94;
  const int midW = W - 20 - 2 * sideW - 12;
  rrect(10, fy, sideW, fh, 8, C_ROW);
  textC(10 + sideW / 2, fy + 22, isPortrait() ? "<" : "< Önceki", F_LABEL, C_MUTED);
  char setLbl[16];
  snprintf(setLbl, sizeof(setLbl), "Set %d/%d", page + 1, pages);
  rrect(16 + sideW, fy, midW, fh, 8, C_ROW_SEL);
  rrectLine(16 + sideW, fy, midW, fh, 8, C_CLAY);
  textC(W / 2, fy + 22, setLbl, F_BODY_B, C_CLAY_LT);
  rrect(W - 10 - sideW, fy, sideW, fh, 8, C_ROW);
  textC(W - 10 - sideW / 2, fy + 22, isPortrait() ? ">" : "Sonraki >", F_LABEL, C_TEXT);
}

// -------------------------------------------------------------- POMODORO
static void drawPomodoro() {
  const int workTot = (C->pomoPreset == 0) ? 1500 : 3000;
  const int brkTot = (C->pomoPreset == 0) ? 300 : 600;
  const int tot = C->pomoBreak ? brkTot : workTot;
  const int rem = min<int>(tot, static_cast<int>(C->pomoRemSec));
  const int pct = (tot > 0) ? ((tot - rem) * 100 / tot) : 0;
  const uint16_t ringCol = C->pomoBreak ? C_CYAN : (C->pomoRunning ? C_GREEN : C_CLAY);

  char hdr[36];
  snprintf(hdr, sizeof(hdr), "%s · %s", L().pomodoroTitle, C->pomoBreak ? "MOLA" : "ODAK");
  topBar(hdr, C->pomoRunning ? ringCol : C_MUTED);

  if (isPortrait()) {
    ring(120, 104, 66, 54, pct, ringCol, C_TRACK, C_BG);
    char tbuf[16], rbuf[20];
    snprintf(tbuf, sizeof(tbuf), "%02d:%02d", rem / 60, rem % 60);
    textC(120, 108, tbuf, F_XXL, C_TEXT);
    snprintf(rbuf, sizeof(rbuf), "Tur %u · %s", C->pomoRounds, C->pomoPreset == 0 ? "25/5" : "50/10");
    textC(120, 130, rbuf, F_SMALL, ringCol);

    // 2x2 action buttons (y=184..264)
    rrect(10, 184, 107, 36, 8, C->pomoRunning ? rgb(0x3D260A) : rgb(0x133320));
    rrectLine(10, 184, 107, 36, 8, C->pomoRunning ? C_AMBER : C_GREEN);
    textC(63, 207, C->pomoRunning ? trEn("DURAKLAT", "PAUSE") : trEn("BAŞLAT", "START"), F_LABEL, C->pomoRunning ? C_AMBER : C_GREEN);

    rrect(123, 184, 107, 36, 8, C_PANEL); rrectLine(123, 184, 107, 36, 8, C_CYAN);
    textC(176, 207, C->pomoPreset == 0 ? "25/5" : "50/10", F_LABEL, C_CYAN);

    rrect(10, 226, 107, 36, 8, C_PANEL); rrectLine(10, 226, 107, 36, 8, C_PURPLE);
    textC(63, 249, trEn("ATLA >", "SKIP >"), F_LABEL, C_PURPLE);

    rrect(123, 226, 107, 36, 8, C_PANEL); rrectLine(123, 226, 107, 36, 8, C_RED);
    textC(176, 249, trEn("SIFIRLA", "RESET"), F_LABEL, C_RED);

    rrect(10, 272, 107, 36, 8, C_ROW); textC(63, 294, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(123, 272, 107, 36, 8, C_ROW); textC(176, 294, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  ring(92, 108, 66, 54, pct, ringCol, C_TRACK, C_BG);
  char tbuf[16];
  snprintf(tbuf, sizeof(tbuf), "%02d:%02d", rem / 60, rem % 60);
  textC(92, 112, tbuf, F_XXL, C_TEXT);
  char rbuf[20];
  snprintf(rbuf, sizeof(rbuf), "Tur %u · %s", C->pomoRounds, C->pomoPreset == 0 ? "25/5" : "50/10");
  textC(92, 134, rbuf, F_SMALL, ringCol);

  rrect(176, 30, 134, 35, 8, C->pomoRunning ? rgb(0x3D260A) : rgb(0x133320));
  rrectLine(176, 30, 134, 35, 8, C->pomoRunning ? C_AMBER : C_GREEN);
  textC(243, 53, C->pomoRunning ? trEn("DURAKLAT", "PAUSE") : trEn("BAŞLAT", "START"), F_BODY_B, C->pomoRunning ? C_AMBER : C_GREEN);

  rrect(176, 70, 134, 35, 8, C_PANEL);
  rrectLine(176, 70, 134, 35, 8, C_CYAN);
  textC(243, 93, C->pomoPreset == 0 ? "MOD: 25/5" : "MOD: 50/10", F_BODY_B, C_CYAN);

  rrect(176, 110, 134, 35, 8, C_PANEL);
  rrectLine(176, 110, 134, 35, 8, C_PURPLE);
  textC(243, 133, trEn("TURU ATLA >", "SKIP >"), F_BODY_B, C_PURPLE);

  rrect(176, 150, 134, 35, 8, C_PANEL);
  rrectLine(176, 150, 134, 35, 8, C_RED);
  textC(243, 173, trEn("SIFIRLA", "RESET"), F_BODY_B, C_RED);

  rrect(10, 194, 146, 32, 8, C_ROW);
  textC(83, 215, trEn("< Önceki", "< Prev"), F_BODY_B, C_MUTED);
  rrect(164, 194, 146, 32, 8, C_ROW);
  textC(237, 215, trEn("Sonraki >", "Next >"), F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------ AUDIO MIXER
static void drawMixer() {
  JsonObjectConst ss = g_state["sys_stat"];
  const int vol = ss["vol"] | -1;
  const int br = ss["bright"] | -1;
  const char* aud = jstr(ss["audio"], "Audio");
  const bool micMuted = (g_state["mic_muted"] | false) || (ss["mic_muted"] | false);
  const bool dnd = ss["dnd"] | false;

  topBar(L().mixerTitle, C_MUTED);

  if (isPortrait()) {
    rrect(8, 30, 36, 52, 8, C_PANEL); rrectLine(8, 30, 36, 52, 8, C_TRACK); textC(26, 61, "-5", F_BODY_B, C_TEXT);
    rrect(48, 30, 144, 52, 8, C_PANEL);
    if (vol >= 0) {
      const int fw = (144 * constrain(vol, 0, 100)) / 100;
      if (fw > 4) rrect(48, 30, fw, 52, 8, rgb(0x164E63));
      rrectLine(48, 30, 144, 52, 8, C_CYAN);
      char vb[20]; snprintf(vb, sizeof(vb), "SES · %%%d", vol);
      textC(120, 61, vb, F_BODY_B, C_TEXT);
    } else {
      rrectLine(48, 30, 144, 52, 8, C_TRACK); textC(120, 61, "SES · --", F_BODY_B, C_MUTED);
    }
    rrect(196, 30, 36, 52, 8, C_PANEL); rrectLine(196, 30, 36, 52, 8, C_TRACK); textC(214, 61, "+5", F_BODY_B, C_TEXT);

    rrect(8, 92, 36, 52, 8, C_PANEL); rrectLine(8, 92, 36, 52, 8, C_TRACK); textC(26, 123, "-5", F_BODY_B, C_TEXT);
    rrect(48, 92, 144, 52, 8, C_PANEL);
    if (br >= 0) {
      const int fw = (144 * constrain(br, 0, 100)) / 100;
      if (fw > 4) rrect(48, 92, fw, 52, 8, rgb(0x452A0A));
      rrectLine(48, 92, 144, 52, 8, C_AMBER);
      char bb[20]; snprintf(bb, sizeof(bb), "PARLAK %%%d", br);
      textC(120, 123, bb, F_BODY_B, C_TEXT);
    } else {
      rrectLine(48, 92, 144, 52, 8, C_TRACK); textC(120, 123, trEn("HARİCİ", "EXT"), F_BODY, C_MUTED);
    }
    rrect(196, 92, 36, 52, 8, C_PANEL); rrectLine(196, 92, 36, 52, 8, C_TRACK); textC(214, 123, "+5", F_BODY_B, C_TEXT);

    // 3 Toggle tiles stacked/grid (y=156..260)
    rrect(8, 156, 224, 46, 8, C_PANEL); rrectLine(8, 156, 224, 46, 8, C_CYAN);
    text(16, 174, trEn("SES ÇIKIŞI", "AUDIO OUTPUT"), F_SMALL, C_MUTED);
    textFit(16, 194, aud, F_BODY_B, C_CYAN, 208);

    rrect(8, 208, 109, 54, 8, micMuted ? rgb(0x451218) : rgb(0x133320));
    rrectLine(8, 208, 109, 54, 8, micMuted ? C_RED : C_GREEN);
    textC(62, 228, trEn("MİKROFON", "MIC"), F_SMALL, C_SOFT);
    textC(62, 249, micMuted ? trEn("KAPALI", "MUTED") : trEn("AÇIK", "LIVE"), F_BODY_B, micMuted ? C_RED : C_GREEN);

    rrect(123, 208, 109, 54, 8, dnd ? rgb(0x2A1A4A) : C_PANEL);
    rrectLine(123, 208, 109, 54, 8, dnd ? C_PURPLE : C_TRACK);
    textC(177, 228, trEn("ODAK DND", "DND"), F_SMALL, C_SOFT);
    textC(177, 249, dnd ? trEn("AÇIK", "ON") : trEn("KAPALI", "OFF"), F_BODY_B, dnd ? C_PURPLE : C_MUTED);

    rrect(8, 272, 109, 36, 8, C_ROW); textC(62, 294, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(123, 272, 109, 36, 8, C_ROW); textC(177, 294, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  rrect(10, 28, 38, 44, 8, C_PANEL);
  rrectLine(10, 28, 38, 44, 8, C_TRACK);
  textC(29, 56, "-5", F_BODY_B, C_TEXT);
  rrect(54, 28, 212, 44, 8, C_PANEL);
  if (vol >= 0) {
    const int fw = (212 * constrain(vol, 0, 100)) / 100;
    if (fw > 4) rrect(54, 28, fw, 44, 8, rgb(0x164E63));
    rrectLine(54, 28, 212, 44, 8, C_CYAN);
    char vb[24];
    snprintf(vb, sizeof(vb), "%s · %%%d", trEn("ANA SES", "MASTER VOL"), vol);
    textC(160, 56, vb, F_BODY_B, C_TEXT);
  } else {
    rrectLine(54, 28, 212, 44, 8, C_TRACK);
    textC(160, 56, trEn("ANA SES · --", "MASTER · --"), F_BODY_B, C_MUTED);
  }
  rrect(272, 28, 38, 44, 8, C_PANEL);
  rrectLine(272, 28, 38, 44, 8, C_TRACK);
  textC(291, 56, "+5", F_BODY_B, C_TEXT);

  rrect(10, 80, 38, 44, 8, C_PANEL);
  rrectLine(10, 80, 38, 44, 8, C_TRACK);
  textC(29, 108, "-5", F_BODY_B, C_TEXT);
  rrect(54, 80, 212, 44, 8, C_PANEL);
  if (br >= 0) {
    const int fw = (212 * constrain(br, 0, 100)) / 100;
    if (fw > 4) rrect(54, 80, fw, 44, 8, rgb(0x452A0A));
    rrectLine(54, 80, 212, 44, 8, C_AMBER);
    char bb[28];
    snprintf(bb, sizeof(bb), "%s · %%%d", trEn("PARLAKLIK", "BRIGHTNESS"), br);
    textC(160, 108, bb, F_BODY_B, C_TEXT);
  } else {
    rrectLine(54, 80, 212, 44, 8, C_TRACK);
    textC(160, 108, trEn("HARİCİ MONİTÖR", "EXTERNAL DISPLAY"), F_BODY, C_MUTED);
  }
  rrect(272, 80, 38, 44, 8, C_PANEL);
  rrectLine(272, 80, 38, 44, 8, C_TRACK);
  textC(291, 108, "+5", F_BODY_B, C_TEXT);

  rrect(10, 134, 96, 52, 8, C_PANEL);
  rrectLine(10, 134, 96, 52, 8, C_CYAN);
  textC(58, 154, trEn("SES ÇIKIŞI", "OUTPUT"), F_SMALL, C_MUTED);
  textFit(14, 174, aud, F_BODY_B, C_CYAN, 88);

  rrect(112, 134, 96, 52, 8, micMuted ? rgb(0x451218) : rgb(0x133320));
  rrectLine(112, 134, 96, 52, 8, micMuted ? C_RED : C_GREEN);
  textC(160, 154, trEn("MİKROFON", "MIC"), F_SMALL, C_SOFT);
  textC(160, 174, micMuted ? trEn("KAPALI", "MUTED") : trEn("AÇIK", "LIVE"), F_BODY_B, micMuted ? C_RED : C_GREEN);

  rrect(214, 134, 96, 52, 8, dnd ? rgb(0x2A1A4A) : C_PANEL);
  rrectLine(214, 134, 96, 52, 8, dnd ? C_PURPLE : C_TRACK);
  textC(262, 154, trEn("ODAK DND", "FOCUS DND"), F_SMALL, C_SOFT);
  textC(262, 174, dnd ? trEn("AÇIK", "ON") : trEn("KAPALI", "OFF"), F_BODY_B, dnd ? C_PURPLE : C_MUTED);

  rrect(10, 194, 146, 32, 8, C_ROW);
  textC(83, 215, trEn("< Önceki", "< Prev"), F_BODY_B, C_MUTED);
  rrect(164, 194, 146, 32, 8, C_ROW);
  textC(237, 215, trEn("Sonraki >", "Next >"), F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------ WORK SCENES
static void drawScenes() {
  topBar(L().scenesTitle, C_MUTED);
  const char* act = jstr(g_state["active_scene"], "");
  struct SceneCard { const char* id; const char* tTr; const char* tEn; const char* sTr; const char* sEn; uint16_t col; uint16_t bg; };
  static const SceneCard SC[4] = {
    {"edit",   "KURGU MODU",   "EDIT MODE",   "DND · D65 · NLE",        "DND · D65 · NLE",        C_AMBER,  rgb(0x2C1D07)},
    {"design", "TASARIM MODU", "DESIGN MODE", "DND · D65 · PS/Figma",   "DND · D65 · Design",     C_CYAN,   rgb(0x0D2436)},
    {"focus",  "ODAK & KOD",   "FOCUS & CODE","DND · Siber · Pomodoro", "DND · Cyber · Pomo",     C_PURPLE, rgb(0x231438)},
    {"night",  "GECE & MOLA",  "NIGHT & CHILL","Gece Işığı · 2700K · %35","Night Light · Warm · 35%",C_CLAY,   rgb(0x2C1810)},
  };
  const int cw = isPortrait() ? 109 : 146;
  const int ch = isPortrait() ? 114 : 72;
  const int gapX = isPortrait() ? 115 : 154;
  const int gapY = isPortrait() ? 122 : 79;
  for (int i = 0; i < 4; i++) {
    const int col = i % 2;
    const int row = i / 2;
    const int x = (isPortrait() ? 8 : 10) + col * gapX;
    const int y = 28 + row * gapY;
    const bool on = !strcmp(act, SC[i].id);
    rrect(x, y, cw, ch, 10, on ? SC[i].bg : C_PANEL);
    rrect(x, y, cw, 4, 2, SC[i].col);
    rrectLine(x, y, cw, ch, 10, on ? SC[i].col : C_TRACK);
    textFit(x + 6, y + (isPortrait() ? 48 : 34), trEn(SC[i].tTr, SC[i].tEn), isPortrait() ? F_LABEL : F_BODY_B, on ? SC[i].col : C_TEXT, cw - 12);
    textWrap(x + 6, y + (isPortrait() ? 68 : 54), trEn(SC[i].sTr, SC[i].sEn), F_SMALL, on ? C_TEXT : C_MUTED, cw - 12, 13, 2);
  }
  const int fy = isPortrait() ? 272 : 194;
  const int fw = isPortrait() ? 109 : 146;
  rrect(isPortrait() ? 8 : 10, fy, fw, isPortrait() ? 36 : 32, 8, C_ROW);
  textC((isPortrait() ? 8 : 10) + fw / 2, fy + 21, trEn("< Önceki", "< Prev"), F_BODY_B, C_MUTED);
  rrect(isPortrait() ? 123 : 164, fy, fw, isPortrait() ? 36 : 32, 8, C_ROW);
  textC((isPortrait() ? 123 : 164) + fw / 2, fy + 21, trEn("Sonraki >", "Next >"), F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------ DOWNLOADS
static void drawDownloads() {
  JsonObjectConst dl = g_state["downloads"];
  const int sc = dl["scroll"] | 0;
  const int tot = dl["total"] | 0;
  const bool busy = dl["busy"] | false;
  char hdr[40];
  if (busy) strlcpy(hdr, trEn("TELEGRAM'A ATILIYOR...", "SENDING TO TELEGRAM..."), sizeof(hdr));
  else if (tot > 0) snprintf(hdr, sizeof(hdr), "%s (%d-%d/%d)", L().downloadsTitle, sc + 1, min(tot, sc + 4), tot);
  else strlcpy(hdr, L().downloadsTitle, sizeof(hdr));
  topBar(hdr, busy ? C_AMBER : C_MUTED);

  JsonArrayConst items = dl["items"].as<JsonArrayConst>();
  const int lx = isPortrait() ? 8 : 60;
  const int lw = isPortrait() ? 224 : 250;
  const int step = isPortrait() ? 48 : 41;
  const int rh = isPortrait() ? 43 : 37;
  if (items.isNull() || items.size() == 0) {
    rrect(lx, 28, lw, isPortrait() ? 196 : 162, 8, C_PANEL);
    textC(lx + lw / 2, isPortrait() ? 126 : 114, trEn("Downloads boş", "Downloads empty"), F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst it : items) {
      const int y = 28 + i * step;
      const char* ext = jstr(it["ext"], "FILE");
      uint16_t ecol = C_CYAN;
      if (!strcmp(ext, "VID")) ecol = C_PURPLE;
      else if (!strcmp(ext, "PDF")) ecol = C_RED;
      else if (!strcmp(ext, "IMG")) ecol = C_GREEN;
      else if (!strcmp(ext, "ZIP")) ecol = C_AMBER;

      rrect(lx, y, lw, rh, 7, C_PANEL);
      rrect(lx + 6, y + 8, 30, 21, 4, ecol);
      textC(lx + 21, y + 23, ext, F_LABEL, C_BG);
      textFit(lx + 42, y + 18, jstr(it["name"], "-"), F_BODY_B, C_TEXT, lw - 86);
      textFit(lx + 42, y + 33, jstr(it["meta"], ""), F_SMALL, C_MUTED, lw - 86);
      rrect(lx + lw - 38, y + 8, 32, 24, 5, C_ROW_SEL);
      rrectLine(lx + lw - 38, y + 8, 32, 24, 5, C_CYAN);
      textC(lx + lw - 22, y + 24, "TG", F_LABEL, C_CYAN);
      if (++i >= 4) break;
    }
  }
  drawScrollRail(trEn("Sol:Aç Sağ:TG", "Open | TG"), C_ROW_SEL, C_CYAN);
}

// ------------------------------------------------------------- CHECKLIST
static void drawChecklist() {
  static const char* DEF_ITEMS[6] = {
    "Ses -14 LUFS kontrol edildi",
    "4K / H.264 25+ Mbps render",
    "Alt yazılar & güvenli alan",
    "Renk ve luma (0-100 IRE)",
    "İlk 3 sn kanca ve ritim",
    "Dosya adı & sürüm kontrol",
  };
  JsonObjectConst cl = g_state["checklist"];
  JsonArrayConst customItems = cl["items"].as<JsonArrayConst>();
  const char* title = jstr(cl["title"], L().checklist);
  if (!title || !*title) title = L().checklist;
  int total = (!customItems.isNull() && customItems.size() > 0) ? min<int>(6, customItems.size()) : 6;
  int done = 0;
  for (int i = 0; i < total; i++) if (C->checkMask & (1 << i)) done++;

  char hdr[32];
  snprintf(hdr, sizeof(hdr), "%s (%d/%d)", title, done, total);
  topBar(hdr, done == total ? C_GREEN : C_MUTED);

  const int step = isPortrait() ? 39 : 28;
  const int rh = isPortrait() ? 34 : 24;
  for (int i = 0; i < total; i++) {
    const int y = 28 + i * step;
    const bool ok = (C->checkMask & (1 << i)) != 0;
    const char* txt = (!customItems.isNull() && i < static_cast<int>(customItems.size()))
                      ? jstr(customItems[i], DEF_ITEMS[i]) : DEF_ITEMS[i];
    rrect(10, y, W - 20, rh, 6, ok ? C_ROW_SEL : C_PANEL);
    rrect(16, y + (rh - 16) / 2, 16, 16, 4, ok ? C_GREEN : C_TRACK);
    if (ok) textC(24, y + (rh - 16) / 2 + 12, "v", F_LABEL, C_BG);
    textFit(40, y + (rh / 2) + 5, txt, F_BODY, ok ? C_GREEN : C_TEXT, W - 56);
  }

  const int fy = isPortrait() ? 272 : 199;
  const int fw = (W - 28) / 2;
  rrect(10, fy, fw, isPortrait() ? 36 : 31, 8, C_ROW);
  textC(10 + fw / 2, fy + 21, "Sıfırla", F_BODY_B, C_MUTED);
  rrect(18 + fw, fy, fw, isPortrait() ? 36 : 31, 8, C_ROW);
  textC(18 + fw + fw / 2, fy + 21, "Sonraki >", F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------------ SIGN (10 variations)
struct SignPreset {
  const char* title;
  const char* sub;
  uint16_t bg;
  uint16_t accent;
  Mood mood;
};

static const SignPreset SIGN_PRESETS[15] = {
  {"DERİN ODAK",    "Kulaklık takılı · Bölme",         rgb(0x13263E), C_CYAN,        MOOD_WORKING},
  {"RENDER ALIYOR", "FİŞE DOKUNMA!",                   rgb(0x2D2008), C_AMBER,       MOOD_WORKING},
  {"ON AIR",        "KAYITTA · SESSİZ OLUN!",          rgb(0x5A0F18), C_RED,         MOOD_WAITING},
  {"MÜSAİT",        "Mola · Konuşabiliriz",            rgb(0x122E1C), C_GREEN,       MOOD_HAPPY},
  {"TOPLANTIDA",    "Kamera / Ses açık · Girme",       rgb(0x28153B), C_PURPLE,      MOOD_WAITING},
  {"KAHVE MOLASI",  "Az sonra döneceğim",              rgb(0x382214), C_CLAY_LT,     MOOD_HAPPY},
  {"UYUYOR",        "Işık kapalı · Sessiz mod",        rgb(0x0E1525), C_ANTIGRAV,    MOOD_SLEEP},
  {"OYUN MODU",     "Maçtayım · 5 dk sonra yaz",       rgb(0x351128), rgb(0xF472B6), MOOD_HAPPY},
  {"YEMEKTE",       "Yemek arası · Telefondan ulaş",   rgb(0x1F2D12), rgb(0xA3E635), MOOD_IDLE},
  {"ACİL TESLİM",   "Deadline! Sadece acilse böl",     rgb(0x43190B), rgb(0xFB923C), MOOD_WAITING},
  {"SPORDA",        "Antrenmanda · Sonra dönerim",     rgb(0x102A2E), rgb(0x2DD4BF), MOOD_HAPPY},
  {"MÜZİKTE",       "Kulaklık · Ritme kapıldım",       rgb(0x1B1A3A), rgb(0x818CF8), MOOD_HAPPY},
  {"DERS / OKUMA",  "Sessiz çalışma · Rahatsız etme",  rgb(0x1A2436), C_SOFT,        MOOD_WORKING},
  {"TELEFONDA",     "Önemli görüşme · Bekleyin",       rgb(0x2F1A12), C_AMBER,       MOOD_WAITING},
  {"DIŞARIDAYIM",   "Masada değilim · Mesaj bırak",    rgb(0x1D2228), C_MUTED,       MOOD_IDLE},
};

static int signCount() {
  return 15 + min(8, (int)g_state["sign_extra"].size());
}

bool signEnabled(uint8_t index) {
  return index < signCount() && !((g_state["sign_hidden"] | 0U) & (1U << index));
}

uint8_t nextSign(uint8_t index, int direction) {
  int count = signCount();
  for (int step = 1; step <= count; ++step) {
    uint8_t candidate = (index + count + direction * step) % count;
    if (signEnabled(candidate)) return candidate;
  }
  return 0;
}

static uint8_t effectiveSignMode(const UiCtx& ctx) {
  if ((g_state["mic"] | false) && signEnabled(2)) return 2;
  return signEnabled(ctx.signMode) ? ctx.signMode : nextSign(0,1);
}

static uint16_t signBgColor(uint8_t m) {
  return SIGN_PRESETS[m < 15 ? m : 0].bg;
}

static void drawSign() {
  const uint8_t m = effectiveSignMode(*C);
  const SignPreset& sp = SIGN_PRESETS[m < 15 ? m : 0];
  const char* title = m < 15 ? sp.title : jstr(g_state["sign_extra"][m-15]["title"]);
  const char* sub = (m == 2 && (g_state["mic"] | false)) ? "MİKROFON AÇIK · SESSİZ OLUN!" : sp.sub;

  if (m >= 15) sub = jstr(g_state["sign_extra"][m-15]["sub"]);
  const char* smCfg = jstr(g_state["sign_mascot"], "claude");
  const char* sm = !strcmp(smCfg, "auto") ? jstr(g_state["home"]["app"], "claude") : smCfg;

  char hdr[28];
  int visible=0, position=0;
  for (int i=0; i<signCount(); ++i) if (signEnabled(i)) {
    visible++;
    if (i<=m) position++;
  }
  snprintf(hdr, sizeof(hdr), "%s %d/%d", L().signTitle, position, visible);
  topBar(hdr, C_SOFT);
  if (isPortrait()) {
    rrectLine(12, 30, 216, 248, 12, sp.accent);
    mascotDraw(84, 48, 72, sm, sp.mood, C->frame, sp.bg);
    if (textW(title, F_XL) <= 200) textC(120, 166, title, F_XL, sp.accent);
    else if (textW(title, F_LARGE) <= 200) textC(120, 166, title, F_LARGE, sp.accent);
    else textFit(20, 166, title, F_MED, sp.accent, 200);
    textWrap(22, 196, sub, F_BODY_B, C_TEXT, 196, 19, 3);
    textC(120, 300, trEn("Ortaya dokun: değiştir", "Tap center: change"), F_SMALL, C_SOFT);
    return;
  }
  rrectLine(14, 28, 292, 174, 12, sp.accent);
  mascotDraw(133, 36, 54, sm, sp.mood, C->frame, sp.bg);
  if (textW(title,F_XXL)<=276) textC(160,130,title,F_XXL,sp.accent);
  else if (textW(title,F_LARGE)<=276) textC(160,130,title,F_LARGE,sp.accent);
  else textFit(22,130,title,F_MED,sp.accent,276);
  if (textW(sub,F_BODY_B)<=276) textC(160,160,sub,F_BODY_B,C_TEXT);
  else textWrap(22,157,sub,F_BODY, C_TEXT,276,17,2);
  textC(160, 218, trEn("Ortaya dokun: değiştir · Sağ: sonraki", "Tap center: change · Right: next"), F_SMALL, C_SOFT);
}

// ---------------------------------------------------------------- RENDER
static void drawRender() {
  JsonObjectConst r = g_state["render"];
  text(10, 20, L().renderTitle, F_LABEL, C_AMBER);
  textR(W - 10, 20, jstr(r["elapsed"], "0:00"), F_MED, C_AMBER);
  const int gpuT = r["gpu_temp"] | 0, gpuP = r["gpu_pct"] | 0, vramP = r["vram_pct"] | 0;
  char buf[32];
  if (isPortrait()) {
    clawdDraw(72, 34, 96, MOOD_WORKING, C->frame, C_AMBER, C_BG);
    textC(120, 154, jstr(r["app"], "Render"), F_LARGE, C_TEXT);
    snprintf(buf, sizeof(buf), "GPU %d C · %%%d", gpuT, gpuP);
    text(14, 180, buf, F_BODY_B, thermColor(gpuT, 75, 86));
    bar(14, 188, 212, 8, gpuP, C_AMBER, C_TRACK);
    snprintf(buf, sizeof(buf), "VRAM %%%d", vramP);
    text(14, 214, buf, F_BODY, C_SOFT);
    bar(14, 222, 212, 8, vramP, thermColor(vramP, 78, 92), C_TRACK);
    const char* tip = jstr(r["break_tip"]);
    textFit(14, 248, *tip ? tip : trEn("Render devam ediyor...", "Rendering..."), F_SMALL, C_GREEN, 212);
    rrect(10, 264, 220, 38, 8, rgb(0x112C3A));
    rrectLine(10, 264, 220, 38, 8, C_CYAN);
    textC(120, 288, trEn("EXPORT → TELEGRAM", "EXPORT → TG"), F_BODY_B, C_CYAN);
    dots();
    return;
  }

  clawdDraw(16, 46, 96, MOOD_WORKING, C->frame, C_AMBER, C_BG);

  textFit(128, 72, jstr(r["app"], "Render"), F_LARGE, C_TEXT, 178);
  snprintf(buf, sizeof(buf), "GPU %d C · %%%d", gpuT, gpuP);
  text(128, 100, buf, F_BODY_B, thermColor(gpuT, 75, 86));
  bar(128, 108, 176, 7, gpuP, C_AMBER, C_TRACK);

  snprintf(buf, sizeof(buf), "VRAM %%%d", vramP);
  text(128, 134, buf, F_BODY, C_SOFT);
  bar(128, 142, 176, 7, vramP, thermColor(vramP, 78, 92), C_TRACK);

  const char* tip = jstr(r["break_tip"]);
  if (*tip) {
    textFit(14, 168, tip, F_SMALL, C_GREEN, 292);
  } else {
    textC(160, 168, trEn("Render / Export devam ediyor...", "Rendering / Exporting..."), F_SMALL, C_MUTED);
  }
  rrect(12, 180, 296, 34, 8, rgb(0x112C3A));
  rrectLine(12, 180, 296, 34, 8, C_CYAN);
  textC(160, 202, trEn("SON EXPORT → TELEGRAM'A AT", "SEND LATEST EXPORT → TG"), F_BODY_B, C_CYAN);
  dots();
}

// ----------------------------------------------------------------- LIVE
static void drawLive() {
  JsonObjectConst live = g_state["live"];
  circle(14, 17, 4, C_CLAY);
  textFit(24, 22, jstr(live["project"], "-"), F_MED, C_TEXT, W - 82);
  textR(W - 10, 21, jstr(live["elapsed"]), F_MONO, C_MUTED);
  textFit(10, 37, jstr(live["meta"]), F_SMALL, C_MUTED, W - 20);

  rrect(10, 44, W - 20, 48, 8, C_PANEL);
  const char* tag = jstr(live["tag"], "...");
  const int tw = textW(tag, F_LABEL) + 10;
  rrect(18, 51, tw, 14, 3, tagColor(tag));
  text(23, 62, tag, F_LABEL, C_BG);
  textFit(18 + tw + 7, 62, jstr(live["target"]), F_MONO, C_TEXT, W - 28 - tw - 18);
  textFit(18, 83, jstr(live["desc"]), F_BODY, C_MUTED, W - 36);

  text(10, 110, L().lastSteps, F_LABEL, C_MUTED);
  int y = 126;
  const int maxY = isPortrait() ? 270 : 170;
  for (JsonObjectConst s : live["steps"].as<JsonArrayConst>()) {
    const char* st = jstr(s["tag"]);
    text(10, y, st, F_MONO, tagColor(st));
    const char* ago = jstr(s["ago"]);
    const int aw = textW(ago, F_MONO);
    textFit(50, y, jstr(s["text"]), F_MONO, C_TEXT, W - 66 - aw);
    textR(W - 10, y, ago, F_MONO, C_MUTED);
    y += isPortrait() ? 20 : 15;
    if (y > maxY) break;
  }

  const int done = live["todo_done"] | 0, total = live["todo_total"] | 0;
  if (total > 0) {
    char t[24];
    snprintf(t, sizeof(t), L().tasksFmt, done, total);
    text(10, H - 26, t, F_SMALL, C_MUTED);
    bar(96, H - 32, W - 106, 6, done * 100 / total, C_CLAY, C_TRACK);
  }
  dots();
}

// ------------------------------------------------------------ ATTENTION
static void drawAttention() {
  JsonObjectConst a = g_state["attention"];
  const char* app = jstr(a["app"], "claude");
  topBar(L().attention, C_BG);
  if (isPortrait()) {
    mascotDraw(74, 34, 92, app, MOOD_WAITING, C->frame, C_CLAY);
    textC(120, 148, L().needsApproval, F_LABEL, C_BG);
    textWrap(14, 170, jstr(a["title"], L().approvalDefault), F_LARGE, C_BG, 212, 19, 2);
    const char* cmd = jstr(a["cmd"]);
    if (*cmd) {
      rrect(14, 214, 212, 24, 5, C_BG);
      textFit(22, 230, cmd, F_MONO, C_TEXT, 196);
    }
    textFit(14, 254, jstr(a["meta"]), F_SMALL, C_BG, 212);
    rrect(10, 270, 107, 38, 8, C_BG); textC(63, 294, "ÖNE GETİR", F_LABEL, C_TEXT);
    rrect(123, 270, 107, 38, 8, C_BG); textC(176, 294, "DETAY", F_LABEL, C_TEXT);
    return;
  }
  mascotDraw(14, 66, 92, app, MOOD_WAITING, C->frame, C_CLAY);

  int y = 62;
  text(118, y, L().needsApproval, F_LABEL, C_BG);
  y += 20;
  const int lines = textWrap(118, y, jstr(a["title"], L().approvalDefault), F_LARGE, C_BG, 188, 18, 3);
  y += (lines - 1) * 18 + 10;
  const char* cmd = jstr(a["cmd"]);
  if (*cmd) {
    rrect(118, y, 188, 22, 5, C_BG);
    textFit(126, y + 15, cmd, F_MONO, C_TEXT, 172);
    y += 30;
  }
  textFit(118, y + 8, jstr(a["meta"]), F_SMALL, C_BG, 188);

  rrect(12, 196, 144, 34, 8, C_BG);
  textC(84, 218, "PENCEREYİ ÖNE GETİR", F_LABEL, C_TEXT);
  rrect(164, 196, 144, 34, 8, C_BG);
  textC(236, 218, "OTURUM DETAYI", F_LABEL, C_TEXT);
}

// ------------------------------------------------------------- SESSIONS
static void drawSessions() {
  const int n = uiSessionCount();
  char right[16];
  snprintf(right, sizeof(right), L().jobsFmt, n);
  text(10, 20, L().sessions, F_LABEL, C_MUTED);
  textR(W - 10, 20, right, F_LABEL, C_MUTED);
  if (n == 0) {
    textC(W / 2, H / 2, L().noSessions, F_BODY, C_MUTED);
    return;
  }
  const int vis = isPortrait() ? 5 : 4;
  const int first = constrain(C->sel - (vis - 1), 0, max(0, n - vis));
  const int step = isPortrait() ? 54 : 48;
  const int rh = isPortrait() ? 48 : 44;
  JsonArrayConst arr = g_state["sessions"];
  for (int i = first; i < min(n, first + vis); i++) {
    JsonObjectConst s = arr[i];
    const int y = 28 + (i - first) * step;
    const bool sel = (i == C->sel);
    rrect(10, y, W - 20, rh, 8, sel ? C_ROW_SEL : C_ROW);
    rrectLine(10, y, W - 20, rh, 8, sel ? C_CLAY : C_ROW_LINE);
    circle(24, y + rh / 2, 4, statusColor(jstr(s["status"])));
    const char* ago = jstr(s["ago"]);
    const int aw = textW(ago, F_MONO);
    textFit(36, y + 20, jstr(s["name"]), F_MED, C_TEXT, W - 58 - aw);
    char sub[64];
    snprintf(sub, sizeof(sub), "%s · %s", jstr(s["status_label"]), jstr(s["tool"]));
    textFit(36, y + 36, sub, F_SMALL, C_MUTED, W - 58 - aw);
    textR(W - 18, y + 28, ago, F_MONO, C_MUTED);
  }
}

// --------------------------------------------------------------- DETAIL
static void drawDetail() {
  const int n = uiSessionCount();
  if (n == 0) { drawSessions(); return; }
  JsonObjectConst s = g_state["sessions"][C->sel % n];
  char hdr[24];
  snprintf(hdr, sizeof(hdr), L().sessionFmt, C->sel % n + 1, n);
  topBar(hdr, C_MUTED);

  const char* tool = jstr(s["tool"]);
  const int toolW = textW(tool, F_SMALL);
  const char* label = jstr(s["status_label"]);
  const int chipW = textW(label, F_LABEL) + 10;
  const int nameMax = max(60, W - 28 - toolW - chipW - 12);
  const char* name = jstr(s["name"]);
  textFit(10, 44, name, F_LARGE, C_TEXT, nameMax);
  const int nameW = min(textW(name, F_LARGE), nameMax);
  rrect(10 + nameW + 6, 33, chipW, 14, 3, statusColor(jstr(s["status"])));
  text(15 + nameW + 6, 44, label, F_LABEL, C_BG);
  textR(W - 10, 43, tool, F_SMALL, C_MUTED);

  text(10, 66, L().request, F_LABEL, C_MUTED);
  textWrap(10, 82, jstr(s["prompt"], "-"), F_BODY, C_TEXT, W - 20, 15, isPortrait() ? 3 : 2);

  int x = 10;
  const int statY = isPortrait() ? 132 : 100;
  for (JsonArrayConst kv : s["stats"].as<JsonArrayConst>()) {
    rrect(x, statY, 69, 36, 6, C_PANEL);
    textFit(x + 6, statY + 19, jstr(kv[0]), F_LARGE, C_TEXT, 60);
    textFit(x + 6, statY + 31, jstr(kv[1]), F_SMALL, C_MUTED, 60);
    x += 74;
    if (x > W - 70) break;
  }

  const int lmY = isPortrait() ? 190 : 154;
  text(10, lmY, L().lastMessage, F_LABEL, C_MUTED);
  textWrap(10, lmY + 16, jstr(s["last"], "-"), F_BODY, C_SOFT, W - 20, 15, isPortrait() ? 6 : 4);
}

// ----------------------------------------------------------------- DONE
static bool doneFlashWhite() {
  return C && C->aiAlertLevel >= 3 && ((millis() / 220) % 2 == 1);
}

static void drawDone() {
  JsonObjectConst d = g_state["done"];
  const char* app = jstr(d["app"], "claude");
  const uint8_t lvl = C->aiAlertLevel;
  const bool flashW = doneFlashWhite();
  const uint16_t bgCol = (lvl >= 3) ? (flashW ? 0xFFFF : C_BLACK) : C_BG;
  const uint16_t titleCol = (lvl >= 3) ? (flashW ? C_RED : C_AMBER) : C_GREEN;
  const uint16_t subCol = (lvl >= 3) ? (flashW ? C_BLACK : 0xFFFF) : C_MUTED;

  int mx = (W - 112) / 2;
  int my = isPortrait() ? 56 : 22;
  Mood mood = MOOD_HAPPY;

  if (lvl >= 4) {
    // Level 4: Panicking mascot jumping, shaking & calling the user!
    const uint32_t t = millis() / 90;
    static const int8_t DX[4] = {-14, 14, -10, 10};
    static const int8_t DY[4] = {-10, 4, -12, 2};
    mx += DX[t % 4];
    my += DY[t % 4];
    mood = MOOD_WAITING;

    // Panic exclamation bursts & shake lines around mascot
    const uint16_t burstCol = flashW ? C_RED : C_AMBER;
    textC(mx - 12, my + 24, "!!!", F_LARGE, burstCol);
    textC(mx + 124, my + 24, "!!!", F_LARGE, burstCol);
    line(mx - 16, my + 48, mx - 4, my + 44, burstCol);
    line(mx - 14, my + 60, mx - 2, my + 60, burstCol);
    line(mx + 116, my + 44, mx + 128, my + 48, burstCol);
    line(mx + 114, my + 60, mx + 126, my + 60, burstCol);
    rrect(W / 2 - 58, 4, 116, 18, 5, C_RED);
    textC(W / 2, 17, trEn("HEY! İŞ BİTTİ!", "HEY! DONE!"), F_LABEL, 0xFFFF);
  }

  mascotDraw(mx, my, 112, app, mood, C->frame, bgCol);
  textC(W / 2, isPortrait() ? 204 : 160, (lvl >= 4) ? trEn("BİTTİ! BAK!", "DONE! LOOK!") : L().done, F_XXL, titleCol);
  char line[96];
  const char* meta = jstr(d["meta"]);
  snprintf(line, sizeof(line), "%s%s%s", jstr(d["project"]), *meta ? " · " : "", meta);
  if (isPortrait()) textWrap(14, 232, line, F_MONO, subCol, 212, 16, 2);
  else textC(160, 182, line, F_MONO, subCol);

  if (lvl >= 2) {
    rrect(W / 2 - 84, H - 30, 168, 22, 6, flashW ? C_BLACK : C_PANEL);
    rrectLine(W / 2 - 84, H - 30, 168, 22, 6, titleCol);
    textC(W / 2, H - 15, trEn("Kapatmak için dokun", "Tap screen to dismiss"), F_LABEL, flashW ? 0xFFFF : C_TEXT);
  }
}

// ---------------------------------------------------------------- NIGHT
static void drawNight() {
  drawWeatherParticles(g_state["weather"]["code"] | 0, C->frame, 0, 0, W, H);
  textC(W / 2, isPortrait() ? 54 : 42, C->clock, F_BODY, C_NIGHT_TXT);
  const char* hhmm = jstr(g_state["time"], "--:--");
  textC(W / 2, isPortrait() ? 148 : 112, hhmm, F_CLOCK, C_NIGHT_TXT);
  char line[64] = "";
  int n = 0;
  for (JsonObjectConst l : g_state["limits"].as<JsonArrayConst>()) {
    char pct[8];
    fmtPct(pct, sizeof(pct), l["p5"].as<int>());
    n += snprintf(line + n, sizeof(line) - n, "%s%s %s", n ? " · " : "",
                  jstr(l["short"], jstr(l["name"])), pct);
    if (n >= static_cast<int>(sizeof(line)) - 1) break;
  }
  if (isPortrait()) {
    clawdDraw((W - 60) / 2, 184, 60, MOOD_SLEEP, C->frame, C_NIGHT_CLD, C_BLACK);
    textC(W / 2, 272, line, F_MONO, C_NIGHT_TXT);
  } else {
    const int tw = textW(line, F_MONO);
    const int x0 = (W - (52 + 10 + tw)) / 2;
    clawdDraw(x0, 136, 52, MOOD_SLEEP, C->frame, C_NIGHT_CLD, C_BLACK);
    text(x0 + 62, 172, line, F_MONO, C_NIGHT_TXT);
  }
}

// -------------------------------------------------------------- MESSAGE
static void drawMessage() {
  clawdDraw((W - 72) / 2, isPortrait() ? 60 : 26, 72, MOOD_IDLE, C->frame, C_CLAY, C_BG);
  textC(W / 2, isPortrait() ? 168 : 136, C->msgTitle, F_XL, C_TEXT);
  textWrap(18, isPortrait() ? 196 : 160, C->msgBody, F_BODY, C_MUTED, W - 36, 16, 5);
}

// Shared navigation + scroll strip for scrollable 4-row lists
static void drawScrollRail(const char* voiceLbl, uint16_t voiceBg, uint16_t voiceFg) {
  if (isPortrait()) {
    rrect(8, 228, 108, 36, 8, C_ROW); textC(62, 252, "^", F_LARGE, C_TEXT);
    rrect(124, 228, 108, 36, 8, C_ROW); textC(178, 252, "v", F_LARGE, C_TEXT);
    rrect(8, 272, 44, 36, 8, C_ROW); textC(30, 295, "<", F_BODY_B, C_MUTED);
    rrect(58, 272, 124, 36, 8, voiceBg); textFit(64, 294, voiceLbl, F_LABEL, voiceFg, 112);
    rrect(188, 272, 44, 36, 8, C_ROW); textC(210, 295, ">", F_BODY_B, C_TEXT);
    return;
  }
  rrect(10, 28, 44, 78, 8, C_ROW);
  textC(32, 72, "^", F_LARGE, C_TEXT);
  rrect(10, 112, 44, 78, 8, C_ROW);
  textC(32, 156, "v", F_LARGE, C_TEXT);
  rrect(10, 196, 44, 30, 8, C_ROW);
  textC(32, 216, "<", F_BODY_B, C_MUTED);

  rrect(60, 196, 122, 30, 8, voiceBg);
  textC(121, 215, voiceLbl, F_LABEL, voiceFg);
  rrect(188, 196, 122, 30, 8, C_ROW);
  textC(249, 215, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
}

static uint16_t exportBadgeColor(const char* ext) {
  if (!strcmp(ext, "VID")) return C_AMBER;
  if (!strcmp(ext, "PDF")) return C_RED;
  if (!strcmp(ext, "IMG")) return C_CYAN;
  return C_GREEN;
}

// ------------------------------------------------------------ TELEGRAM EXPORTS
static void drawExports() {
  JsonObjectConst ex = g_state["exports"];
  const int sc = ex["scroll"] | 0;
  const int tot = ex["total"] | 0;
  const bool busy = ex["busy"] | false;
  char hdr[40];
  if (busy) strlcpy(hdr, "TELEGRAM GÖNDERİLİYOR...", sizeof(hdr));
  else if (tot > 0) snprintf(hdr, sizeof(hdr), "%s (%d-%d/%d)", L().exportsTitle, sc + 1, min(tot, sc + 4), tot);
  else strlcpy(hdr, L().exportsTitle, sizeof(hdr));
  topBar(hdr, busy ? C_AMBER : C_MUTED);

  JsonArrayConst items = ex["items"].as<JsonArrayConst>();
  const int lx = isPortrait() ? 8 : 60;
  const int lw = isPortrait() ? 224 : 250;
  const int step = isPortrait() ? 48 : 41;
  const int rh = isPortrait() ? 43 : 37;
  if (items.isNull() || items.size() == 0) {
    rrect(lx, 28, lw, isPortrait() ? 196 : 162, 8, C_PANEL);
    textC(lx + lw / 2, isPortrait() ? 126 : 114, "Telegram export bulunamadı", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst it : items) {
      const int y = 28 + i * step;
      const char* ext = jstr(it["ext"], "DOC");
      rrect(lx, y, lw, rh, 7, C_PANEL);
      rrect(lx + 6, y + 8, 30, 20, 4, exportBadgeColor(ext));
      textC(lx + 21, y + 22, ext, F_LABEL, C_BG);
      textFit(lx + 43, y + 17, jstr(it["name"], "-"), F_BODY_B, C_TEXT, lw - 50);
      textFit(lx + 43, y + 32, jstr(it["meta"], ""), F_SMALL, C_MUTED, lw - 50);
      if (++i >= 4) break;
    }
  }

  JsonObjectConst v = g_state["voice"];
  const char* vst = jstr(v["state"], "idle");
  const bool rec = !strcmp(vst, "rec");
  const bool stt = !strcmp(vst, "stt");
  drawScrollRail(rec ? "BİTİR (SES)" : (stt ? "YAZIYOR..." : "Sesli Not"),
                 rec ? C_RED : (stt ? C_AMBER : C_ROW_SEL),
                 (rec || stt) ? C_BG : C_CLAY_LT);
}

// ------------------------------------------------------------------ CLIPBOARD + QR
static void drawClipboard() {
  JsonObjectConst cl = g_state["clipboard"];
  if (C->clipStage == 1) {
    topBar("PANO -> QR ONAY", C_MUTED);
    const int boxH = isPortrait() ? 168 : 118;
    rrect(10, 28, W - 20, boxH, 10, C_PANEL);
    rrectLine(10, 28, W - 20, boxH, 10, C_CLAY);
    text(20, 48, "Seçilen öğe:", F_LABEL, C_MUTED);
    rrect(W - 80, 33, 64, 20, 5, C_ROW_SEL);
    textC(W - 48, 47, "Yapıştır", F_LABEL, C_SOFT);
    textWrap(20, 68, C->clipPreview, F_BODY_B, C_TEXT, W - 40, 16, isPortrait() ? 5 : 3);
    textC(W / 2, isPortrait() ? 182 : 134, "QR kod yapılsın mı?", F_BODY_B, C_AMBER);

    const int by = isPortrait() ? 210 : 156;
    const int bw = (W - 32) / 2;
    rrect(12, by, bw, 52, 10, rgb(0x163822));
    rrectLine(12, by, bw, 52, 10, C_GREEN);
    textC(12 + bw / 2, by + 31, "EVET · QR", F_BODY_B, C_GREEN);

    rrect(20 + bw, by, bw, 52, 10, rgb(0x32161A));
    rrectLine(20 + bw, by, bw, 52, 10, C_RED);
    textC(20 + bw + bw / 2, by + 31, "HAYIR", F_BODY_B, C_RED);
    dots();
    return;
  }

  if (C->clipStage == 2) {
    topBar("PANO QR KOD", C_MUTED);
    if (isPortrait()) {
      rrect(18, 28, 204, 204, 8, C_TEXT);
      if (g_qrReady && g_qrSize > 0) {
        const int pad = 10, avail = 204 - 2 * pad;
        const int scale = max(2, avail / g_qrSize);
        const int qrPx = scale * g_qrSize;
        const int ox = 18 + (204 - qrPx) / 2, oy = 28 + (204 - qrPx) / 2;
        for (int qy = 0; qy < g_qrSize; qy++)
          for (int qx = 0; qx < g_qrSize; qx++)
            if (qrGetModule(qx, qy)) rect(ox + qx * scale, oy + qy * scale, scale, scale, C_BLACK);
      } else {
        textC(120, 134, "QR Hazırlanıyor...", F_BODY_B, C_BLACK);
      }
      textFit(14, 252, g_qrReady ? g_qrText : C->clipPreview, F_SMALL, C_SOFT, 212);
      rrect(18, 266, 204, 38, 8, C_ROW_SEL); rrectLine(18, 266, 204, 38, 8, C_CLAY);
      textC(120, 290, "< Panoya Dön", F_LABEL, C_TEXT);
      dots();
      return;
    }
    rrect(10, 26, 194, 194, 8, C_TEXT);  // bright white quiet zone for easy scanning
    if (g_qrReady && g_qrSize > 0) {
      const int pad = 10;
      const int avail = 194 - 2 * pad;
      const int scale = max(2, avail / g_qrSize);
      const int qrPx = scale * g_qrSize;
      const int ox = 10 + (194 - qrPx) / 2;
      const int oy = 26 + (194 - qrPx) / 2;
      for (int qy = 0; qy < g_qrSize; qy++) {
        for (int qx = 0; qx < g_qrSize; qx++) {
          if (qrGetModule(qx, qy)) {
            rect(ox + qx * scale, oy + qy * scale, scale, scale, C_BLACK);
          }
        }
      }
    } else {
      textC(107, 126, "QR Hazırlanıyor...", F_BODY_B, C_BLACK);
    }

    rrect(212, 26, 98, 148, 8, C_PANEL);
    textC(261, 46, "QR HAZIR", F_LABEL, C_GREEN);
    textWrap(220, 66, g_qrReady ? g_qrText : C->clipPreview, F_SMALL, C_SOFT, 82, 13, 7);

    rrect(212, 182, 98, 38, 8, C_ROW_SEL);
    rrectLine(212, 182, 98, 38, 8, C_CLAY);
    textC(261, 206, "< Panoya Dön", F_LABEL, C_TEXT);
    dots();
    return;
  }

  const int sc = cl["scroll"] | 0;
  const int tot = cl["total"] | 0;
  char hdr[40];
  if (tot > 0) snprintf(hdr, sizeof(hdr), "%s (%d-%d/%d)", L().clipboardTitle, sc + 1, min(tot, sc + 4), tot);
  else strlcpy(hdr, L().clipboardTitle, sizeof(hdr));
  topBar(hdr, C_MUTED);

  JsonArrayConst items = cl["items"].as<JsonArrayConst>();
  const int lx = isPortrait() ? 8 : 60;
  const int lw = isPortrait() ? 224 : 250;
  const int step = isPortrait() ? 48 : 41;
  const int rh = isPortrait() ? 43 : 37;
  if (items.isNull() || items.size() == 0) {
    rrect(lx, 28, lw, isPortrait() ? 196 : 162, 8, C_PANEL);
    textC(lx + lw / 2, isPortrait() ? 126 : 114, "Pano şu an boş", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst it : items) {
      const int y = 28 + i * step;
      const char* hx = jstr(it["hex"]);
      const bool isUrl = it["url"] | false;
      const bool isPin = it["pin"] | false;
      rrect(lx, y, lw, rh, 7, C_PANEL);
      if (*hx) {
        rrect(lx + 7, y + 7, 23, 23, 5, jcolor(it["hex"], C_CLAY));
        rrectLine(lx + 7, y + 7, 23, 23, 5, C_SOFT);
        textFit(lx + 38, y + 24, hx, F_MED, C_TEXT, lw - 74);
      } else if (isPin) {
        rrect(lx + 7, y + 9, 28, 19, 4, C_AMBER);
        textC(lx + 21, y + 23, "PIN", F_LABEL, C_BG);
        textFit(lx + 42, y + 24, jstr(it["text"], "-"), F_BODY, C_TEXT, lw - 78);
      } else if (isUrl) {
        rrect(lx + 7, y + 9, 30, 19, 4, C_ANTIGRAV);
        textC(lx + 22, y + 23, "URL", F_LABEL, C_BG);
        textFit(lx + 44, y + 24, jstr(it["text"], "-"), F_BODY, C_TEXT, lw - 80);
      } else {
        textFit(lx + 10, y + 24, jstr(it["text"], "-"), F_BODY, C_TEXT, lw - 46);
      }
      rrect(lx + lw - 32, y + 9, 26, 20, 4, C_ROW_SEL);
      textC(lx + lw - 19, y + 23, "QR", F_LABEL, C_CYAN);
      if (++i >= 4) break;
    }
  }

  drawScrollRail("Dokun -> QR", C_ROW_SEL, C_CYAN);
}

// ------------------------------------------------------------------ LIVE COLOR PICKER
static void rgbToHslC(int r, int g, int b, int& hOut, int& sOut, int& lOut) {
  const float rf = r / 255.0f, gf = g / 255.0f, bf = b / 255.0f;
  const float mx = max(rf, max(gf, bf));
  const float mn = min(rf, min(gf, bf));
  const float d = mx - mn;
  const float l = (mx + mn) * 0.5f;
  float h = 0.0f, s = 0.0f;
  if (d > 0.0001f) {
    s = (l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
    if (mx == rf) h = (gf - bf) / d + (gf < bf ? 6.0f : 0.0f);
    else if (mx == gf) h = (bf - rf) / d + 2.0f;
    else h = (rf - gf) / d + 4.0f;
    h *= 60.0f;
  }
  hOut = static_cast<int>(lroundf(h)) % 360;
  sOut = static_cast<int>(lroundf(s * 100.0f));
  lOut = static_cast<int>(lroundf(l * 100.0f));
}

static void rgbToCmykC(int r, int g, int b, int& cOut, int& mOut, int& yOut, int& kOut) {
  const float rf = r / 255.0f, gf = g / 255.0f, bf = b / 255.0f;
  const float k = 1.0f - max(rf, max(gf, bf));
  if (k >= 0.999f) {
    cOut = mOut = yOut = 0;
    kOut = 100;
    return;
  }
  const float denom = 1.0f - k;
  cOut = constrain(static_cast<int>(lroundf((1.0f - rf - k) / denom * 100.0f)), 0, 100);
  mOut = constrain(static_cast<int>(lroundf((1.0f - gf - k) / denom * 100.0f)), 0, 100);
  yOut = constrain(static_cast<int>(lroundf((1.0f - bf - k) / denom * 100.0f)), 0, 100);
  kOut = constrain(static_cast<int>(lroundf(k * 100.0f)), 0, 100);
}

static void hslToRgbC(int h, int s, int l, int& rOut, int& gOut, int& bOut) {
  const float hf = (h % 360) / 360.0f;
  const float sf = constrain(s, 0, 100) / 100.0f;
  const float lf = constrain(l, 0, 100) / 100.0f;
  if (sf <= 0.001f) {
    rOut = gOut = bOut = lroundf(lf * 255.0f);
    return;
  }
  auto hue2rgb = [](float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f) return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
  };
  const float q = (lf < 0.5f) ? lf * (1.0f + sf) : (lf + sf - lf * sf);
  const float p = 2.0f * lf - q;
  rOut = constrain(static_cast<int>(lroundf(hue2rgb(p, q, hf + 1.0f / 3.0f) * 255.0f)), 0, 255);
  gOut = constrain(static_cast<int>(lroundf(hue2rgb(p, q, hf) * 255.0f)), 0, 255);
  bOut = constrain(static_cast<int>(lroundf(hue2rgb(p, q, hf - 1.0f / 3.0f) * 255.0f)), 0, 255);
}

static void paletteCardRgb(int i, int& pr, int& pg, int& pb) {
  JsonObjectConst col = g_state["color"];
  const bool locked = col["locked"] | false;
  const bool useLive = !locked && g_liveColorValid && (millis() - g_liveColorMs < 3500);
  const int r = useLive ? g_liveColorR : (col["r"] | 217);
  const int g = useLive ? g_liveColorG : (col["g"] | 119);
  const int b = useLive ? g_liveColorB : (col["b"] | 87);
  pr = r; pg = g; pb = b;
  if (i <= 0 || i >= 4) return;
  int h = 0, s = 0, l = 0;
  rgbToHslC(r, g, b, h, s, l);
  static const int shifts[4] = {0, 180, 330, 30};
  hslToRgbC((h + shifts[i]) % 360, max(25, s), constrain(l, 22, 78), pr, pg, pb);
}

void uiColorPaletteHex(int cardIdx, char* out, size_t cap) {
  int pr = 0, pg = 0, pb = 0;
  paletteCardRgb(constrain(cardIdx, 0, 3), pr, pg, pb);
  snprintf(out, cap, "#%02X%02X%02X", pr, pg, pb);
}

static void drawColor() {
  JsonObjectConst col = g_state["color"];
  const bool locked = col["locked"] | false;
  const bool useLive = !locked && g_liveColorValid && (millis() - g_liveColorMs < 3500);
  const int r = useLive ? g_liveColorR : (col["r"] | 217);
  const int g = useLive ? g_liveColorG : (col["g"] | 119);
  const int b = useLive ? g_liveColorB : (col["b"] | 87);
  const uint16_t c565 = ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  const int luma = (r * 299 + g * 587 + b * 114) / 1000;
  const uint16_t ink = (luma > 145) ? C_BLACK : C_TEXT;

  char hexBuf[10];
  snprintf(hexBuf, sizeof(hexBuf), "#%02X%02X%02X", r, g, b);
  int h = 0, s = 0, l = 0;
  rgbToHslC(r, g, b, h, s, l);
  int cc = 0, mm = 0, yy = 0, kk = 0;
  rgbToCmykC(r, g, b, cc, mm, yy, kk);

  topBar(L().colorTitle, locked ? C_AMBER : C_CYAN);

  if (isPortrait()) {
    if (C->colorPaletteView) {
      rrect(8, 27, 146, 22, 5, C_PANEL); textFit(14, 42, trEn("UYUMLU PALET", "PALETTE"), F_SMALL, C_SOFT, 134);
      rrect(160, 27, 72, 22, 5, C_ROW_SEL); rrectLine(160, 27, 72, 22, 5, C_CYAN);
      textC(196, 42, trEn("< CANLI", "< LIVE"), F_LABEL, C_CYAN);
      const char* pNamesTr[4] = {"ANA RENK", "TAMAMLAYICI", "ANALOG -30°", "ANALOG +30°"};
      const char* pNamesEn[4] = {"PRIMARY", "COMPLEMENT", "ANALOG -30°", "ANALOG +30°"};
      for (int i = 0; i < 4; i++) {
        int pr = r, pg = g, pb = b; paletteCardRgb(i, pr, pg, pb);
        const uint16_t p565 = ((pr & 0xF8) << 8) | ((pg & 0xFC) << 3) | (pb >> 3);
        const int cy = 54 + i * 52;
        rrect(8, cy, 224, 46, 8, C_PANEL);
        rrect(14, cy + 6, 36, 34, 6, p565); rrectLine(14, cy + 6, 36, 34, 6, C_SOFT);
        char phx[10], prgb[20];
        snprintf(phx, sizeof(phx), "#%02X%02X%02X", pr, pg, pb);
        snprintf(prgb, sizeof(prgb), "RGB %d,%d,%d", pr, pg, pb);
        text(58, cy + 20, trEn(pNamesTr[i], pNamesEn[i]), F_SMALL, C_MUTED);
        text(58, cy + 38, phx, F_BODY_B, C_TEXT);
        textR(224, cy + 38, prgb, F_SMALL, C_SOFT);
      }
      rrect(8, 272, 62, 36, 8, C_ROW); textC(39, 294, "<", F_BODY_B, C_MUTED);
      rrect(76, 272, 88, 36, 8, C_ROW_SEL); rrectLine(76, 272, 88, 36, 8, C_CYAN);
      textC(120, 294, trEn("Canlıya Dön", "Live"), F_LABEL, C_CYAN);
      rrect(170, 272, 62, 36, 8, C_ROW); textC(201, 294, ">", F_BODY_B, C_TEXT);
      return;
    }
    rrect(8, 28, 224, 92, 10, c565); rrectLine(8, 28, 224, 92, 10, locked ? C_AMBER : C_SOFT);
    rrect(14, 34, 56, 18, 4, C_BG); textC(42, 47, locked ? trEn("KİLİTLİ", "LOCKED") : trEn("CANLI", "LIVE"), F_LABEL, locked ? C_AMBER : C_GREEN);
    rrect(166, 34, 58, 18, 4, C_BG); rrectLine(166, 34, 58, 18, 4, C_CYAN);
    textC(195, 47, "PALET", F_LABEL, C_CYAN);
    textC(120, 88, hexBuf, F_XL, ink);
    char lumaBuf[16]; snprintf(lumaBuf, sizeof(lumaBuf), "LUMA %d%%", luma * 100 / 255);
    textC(120, 110, lumaBuf, F_SMALL, ink);

    rrect(8, 126, 224, 94, 10, C_PANEL);
    char rgbBuf[26], cmykBuf[26], hslBuf[26];
    snprintf(rgbBuf, sizeof(rgbBuf), "RGB  %d, %d, %d", r, g, b);
    snprintf(cmykBuf, sizeof(cmykBuf), "CMYK %d %d %d %d%%", cc, mm, yy, kk);
    snprintf(hslBuf, sizeof(hslBuf), "HSL  %d° %d%% %d%%", h, s, l);
    text(16, 144, rgbBuf, F_MONO, C_SOFT);
    text(16, 159, cmykBuf, F_MONO, C_CYAN);
    text(16, 174, hslBuf, F_MONO, C_AMBER);
    const int rp = r * 100 / 255, gp = g * 100 / 255, bp = b * 100 / 255;
    bar(16, 184, 170, 5, rp, C_RED, C_TRACK);
    bar(16, 196, 170, 5, gp, C_GREEN, C_TRACK);
    bar(16, 208, 170, 5, bp, C_CYAN, C_TRACK);
    char pctB[8];
    snprintf(pctB, sizeof(pctB), "%d%%", rp); textR(224, 190, pctB, F_SMALL, C_RED);
    snprintf(pctB, sizeof(pctB), "%d%%", gp); textR(224, 202, pctB, F_SMALL, C_GREEN);
    snprintf(pctB, sizeof(pctB), "%d%%", bp); textR(224, 214, pctB, F_SMALL, C_CYAN);

    JsonArrayConst hist = col["hist"].as<JsonArrayConst>();
    for (int i = 0; i < 6; i++) {
      const int hx = 8 + i * 38;
      uint16_t hc = (!hist.isNull() && i < (int)hist.size()) ? jcolor(hist[i], C_PANEL) : C_PANEL;
      rrect(hx, 226, 34, 36, 6, hc);
      rrectLine(hx, 226, 34, 36, 6, C_TRACK);
    }

    rrect(8, 272, 62, 36, 8, C_ROW); textC(39, 294, "<", F_BODY_B, C_MUTED);
    rrect(76, 272, 88, 36, 8, locked ? C_AMBER : C_ROW_SEL); rrectLine(76, 272, 88, 36, 8, locked ? C_AMBER : C_CYAN);
    textC(120, 294, locked ? trEn("Kilidi Aç", "Unlock") : trEn("Kilitle", "Lock"), F_LABEL, locked ? C_BG : C_TEXT);
    rrect(170, 272, 62, 36, 8, C_ROW); textC(201, 294, ">", F_BODY_B, C_TEXT);
    return;
  }

  if (C->colorPaletteView) {
    // 4-Color Harmonious Palette Cards
    rrect(10, 27, 198, 22, 5, C_PANEL);
    textFit(16, 42, trEn("UYUMLU PALET (Kopyala için dokun)", "PALETTE (Tap to copy HEX)"), F_SMALL, C_SOFT, 186);
    rrect(214, 27, 96, 22, 5, C_ROW_SEL);
    rrectLine(214, 27, 96, 22, 5, C_CYAN);
    textC(262, 42, trEn("< CANLI RENK", "< LIVE"), F_LABEL, C_CYAN);

    const char* pNamesTr[4] = {"ANA RENK", "TAMAMLAYICI", "ANALOG -30°", "ANALOG +30°"};
    const char* pNamesEn[4] = {"PRIMARY", "COMPLEMENT", "ANALOG -30°", "ANALOG +30°"};
    for (int i = 0; i < 4; i++) {
      int pr = r, pg = g, pb = b;
      paletteCardRgb(i, pr, pg, pb);
      const uint16_t p565 = ((pr & 0xF8) << 8) | ((pg & 0xFC) << 3) | (pb >> 3);
      int pc = 0, pm = 0, py = 0, pk = 0;
      rgbToCmykC(pr, pg, pb, pc, pm, py, pk);
      const int colI = i % 2;
      const int rowI = i / 2;
      const int cx = 10 + colI * 154;
      const int cy = 54 + rowI * 65;
      rrect(cx, cy, 146, 59, 8, C_PANEL);
      rrect(cx + 6, cy + 7, 38, 45, 6, p565);
      rrectLine(cx + 6, cy + 7, 38, 45, 6, C_SOFT);
      textFit(cx + 50, cy + 18, trEn(pNamesTr[i], pNamesEn[i]), F_SMALL, C_MUTED, 90);
      char phx[10], prgb[20], pcmy[20];
      snprintf(phx, sizeof(phx), "#%02X%02X%02X", pr, pg, pb);
      snprintf(prgb, sizeof(prgb), "%d,%d,%d", pr, pg, pb);
      snprintf(pcmy, sizeof(pcmy), "C%d M%d Y%d K%d", pc, pm, py, pk);
      text(cx + 50, cy + 33, phx, F_BODY_B, C_TEXT);
      textFit(cx + 50, cy + 45, prgb, F_SMALL, C_SOFT, 90);
      textFit(cx + 50, cy + 56, pcmy, F_SMALL, C_CYAN, 90);
    }

    rrect(12, 192, 92, 32, 8, C_ROW);
    textC(58, 212, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
    rrect(110, 192, 100, 32, 8, C_ROW_SEL);
    rrectLine(110, 192, 100, 32, 8, C_CYAN);
    textC(160, 212, trEn("Canlı Moda Dön", "Back Live"), F_LABEL, C_CYAN);
    rrect(216, 192, 92, 32, 8, C_ROW);
    textC(262, 212, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
    return;
  }

  // Left: Live color swatch + PALET toggle pill
  rrect(10, 28, 126, 114, 10, c565);
  rrectLine(10, 28, 126, 114, 10, locked ? C_AMBER : C_SOFT);
  rrect(16, 34, 52, 16, 4, C_BG);
  textC(42, 46, locked ? trEn("KİLİTLİ", "LOCKED") : trEn("CANLI", "LIVE"), F_LABEL, locked ? C_AMBER : C_GREEN);
  rrect(76, 34, 54, 16, 4, C_BG);
  rrectLine(76, 34, 54, 16, 4, C_CYAN);
  textC(103, 46, trEn("PALET", "PALET"), F_LABEL, C_CYAN);
  textC(73, 92, hexBuf, F_MED, ink);
  char lumaBuf[16];
  snprintf(lumaBuf, sizeof(lumaBuf), "LUMA %d%%", luma * 100 / 255);
  textC(73, 126, lumaBuf, F_SMALL, ink);

  // Right: Technical values (HEX + RGB + CMYK + HSL + R/G/B bars with %)
  rrect(142, 28, 168, 114, 10, C_PANEL);
  textFit(150, 44, hexBuf, F_MED, C_TEXT, 152);
  char rgbBuf[26], cmykBuf[26], hslBuf[26];
  snprintf(rgbBuf, sizeof(rgbBuf), "RGB  %d, %d, %d", r, g, b);
  snprintf(cmykBuf, sizeof(cmykBuf), "CMYK %d %d %d %d%%", cc, mm, yy, kk);
  snprintf(hslBuf, sizeof(hslBuf), "HSL  %d° %d%% %d%%", h, s, l);
  textFit(150, 60, rgbBuf, F_MONO, C_SOFT, 156);
  textFit(150, 74, cmykBuf, F_MONO, C_CYAN, 156);
  textFit(150, 88, hslBuf, F_MONO, C_AMBER, 156);

  const int rp = r * 100 / 255, gp = g * 100 / 255, bp = b * 100 / 255;
  char pctB[8];
  bar(150, 97, 112, 5, rp, C_RED, C_TRACK);
  snprintf(pctB, sizeof(pctB), "%d%%", rp); textR(304, 103, pctB, F_SMALL, C_RED);
  bar(150, 111, 112, 5, gp, C_GREEN, C_TRACK);
  snprintf(pctB, sizeof(pctB), "%d%%", gp); textR(304, 117, pctB, F_SMALL, C_GREEN);
  bar(150, 125, 112, 5, bp, C_CYAN, C_TRACK);
  snprintf(pctB, sizeof(pctB), "%d%%", bp); textR(304, 131, pctB, F_SMALL, C_CYAN);

  // History row (6 recent swatches)
  JsonArrayConst hist = col["hist"].as<JsonArrayConst>();
  for (int i = 0; i < 6; i++) {
    const int hx = 12 + i * 50;
    uint16_t hc = C_PANEL;
    const char* hs = nullptr;
    if (!hist.isNull() && i < static_cast<int>(hist.size())) {
      hs = hist[i].as<const char*>();
      hc = jcolor(hist[i], C_PANEL);
    }
    rrect(hx, 148, 46, 36, 6, hc);
    rrectLine(hx, 148, 46, 36, 6, (hs && !strcmp(hs, hexBuf)) ? C_TEXT : C_TRACK);
  }

  rrect(12, 192, 92, 32, 8, C_ROW);
  textC(58, 212, trEn("< Önceki", "< Prev"), F_LABEL, C_MUTED);
  rrect(110, 192, 100, 32, 8, locked ? C_AMBER : C_ROW_SEL);
  rrectLine(110, 192, 100, 32, 8, locked ? C_AMBER : C_CYAN);
  textC(160, 212, locked ? trEn("Kilidi Aç", "Unlock") : trEn("Kilitle/Kopyala", "Lock/Copy"), F_LABEL, locked ? C_BG : C_TEXT);
  rrect(216, 192, 92, 32, 8, C_ROW);
  textC(262, 212, trEn("Sonraki >", "Next >"), F_LABEL, C_TEXT);
}

// ------------------------------------------------------------------ VOICE IDEAS
static void skyCard(JsonObjectConst w,int x,int width) {
  const int mid=x+width/2, code=w["code"]|1;
  float t=millis()/540.f;
  int y=83+int(3*sinf(t));
  rrect(x,29,width,126,13,rgb(0x192E49));
  const char* city=jstr(w["city"],"--");
  if(textW(city,F_BODY_B)>width-10) textFit(x+5,49,city,F_BODY_B,C_TEXT,width-10);
  else textC(mid,49,city,F_BODY_B,C_TEXT);
  if(code<=1){
    for(int i=0;i<10;i++){
      float a=i*0.6283f+t*.12f;
      line(mid+23*cosf(a),y+23*sinf(a),mid+27*cosf(a),y+27*sinf(a),C_AMBER);
    }
    circle(mid,y,19,rgb(0xFFCA55));
  }
  if(code){
    uint16_t c=rgb(0xD9EAFB);
    circle(mid-16,y,13,c);circle(mid,y-7,17,c);circle(mid+16,y,12,c);
    rrect(mid-23,y,46,13,6,c);
    if(code==6){rrect(mid-21,y+10,42,6,3,C_RED);rrect(mid+10,y+13,6,10,3,C_RED);}
    if(code>=4) for(int k=0;k<6;k++){
      int py=y+17+(millis()/65+k*7)%12;
      if(code==6)circle(mid-25+k*10,py,2,C_TEXT);
      else line(mid-25+k*10,py,mid-27+k*10,py+4,C_CYAN);
    }
    if(code==3) for(int k=0;k<3;k++) hline(mid-19+k*3,y+16+k*4,38,C_SOFT);
    if(code==5){line(mid,y+12,mid-5,y+21,C_AMBER);line(mid-5,y+21,mid+2,y+19,C_AMBER);line(mid+2,y+19,mid-2,y+29,C_AMBER);}
  }
  circle(mid-7,y-3,2,C_BG);circle(mid+7,y-3,2,C_BG);
  for(int k=-5;k<=5;k++)circle(mid+k,y+5-k*k/7,1,C_BG);
  char b[64];
  if(w["humidity"].isNull()) strcpy(b,"Bekleniyor...");
  else snprintf(b,sizeof b,"%d°C  %s",w["temp"]|0,jstr(w["desc"]));
  if(textW(b,F_BODY_B)>width-8) textFit(x+4,139,b,F_BODY_B,C_TEXT,width-8);
  else textC(mid,139,b,F_BODY_B,C_TEXT);
  for(int k=0;k<2;k++){
    int cx=x+k*width/2;
    rrect(cx,160,width/2-2,38,7,C_PANEL);
    textC(cx+width/4,175,k?"Rüzgar":"Nem",F_LABEL,C_MUTED);
    if(w["humidity"].isNull()) strcpy(b,"--");
    else snprintf(b,sizeof b,k?"%d km/h":"%%%d",k?(w["wind"]|0):(w["humidity"]|0));
    textC(cx+width/4,191,b,F_BODY_B,C_TEXT);
  }
}
static void drawNewPage(Screen s){
  const int midX = W / 2;
  const int botY = H - 19;
  if(s==SCR_FORECAST){
    topBar("Hava Durumu",C_CYAN);
    JsonObjectConst other=g_state["weather2"];
    if (isPortrait()) {
      skyCard(g_state["weather"], 8, 224);
      if (!other.isNull()) {
        rrect(8, 206, 224, 72, 10, rgb(0x192E49));
        char b2[48];
        snprintf(b2, sizeof(b2), "%s · %d°C", jstr(other["city"], "--"), other["temp"] | 0);
        textC(120, 234, b2, F_MED, C_TEXT);
        textC(120, 258, jstr(other["desc"], "--"), F_BODY, C_CYAN);
      }
    } else {
      skyCard(g_state["weather"],7,other.isNull()?306:150);
      if(!other.isNull()) skyCard(other,163,150);
    }
  }else if(s==SCR_ASSISTANT){
    JsonObjectConst ast = g_state["assistant"];
    const char* aTitle = jstr(ast["title"], "Gemini / Handy");
    const char* aSub = jstr(ast["sub"], "Yeni Chrome sekmesi");
    topBar(aTitle, C_CYAN);
    bool on=g_state["listening"]|false;
    const int cy = isPortrait() ? 132 : 96;
    circle(midX,cy,51+int(3*sinf(millis()/220.f)),rgb(0x253659));
    circle(midX,cy,43,on?C_RED:rgb(0x5066CC));
    rrect(midX-9,cy-24,18,31,9,C_TEXT);
    rrectLine(midX-15,cy-11,30,24,11,C_TEXT);
    rect(midX-1,cy+13,3,10,C_TEXT);rect(midX-9,cy+22,19,2,C_TEXT);
    textC(midX,isPortrait()?224:172,on?"Bitir ve yapıştır":"Konuşmak için dokun",F_MED,C_TEXT);
    textC(midX,isPortrait()?248:192,aSub,F_SMALL,C_MUTED);
  }else{
    topBar(s==SCR_FRAME?"Resim Çerçevesi":"Claude Radyo",C_CLAY);
    textC(midX,isPortrait()?142:112,s==SCR_FRAME?"Studio'dan klasör seç":"Canlı görüntü bekleniyor",F_BODY_B,C_TEXT);
    textC(midX,isPortrait()?172:142,s==SCR_FRAME?"Dokunarak sonraki kareye geç":"YouTube için dokun",F_BODY,C_MUTED);
  }
  text(12,botY,"< Önceki",F_BODY_B,C_MUTED);textR(W-12,botY,"Sonraki >",F_BODY_B,C_TEXT);
}

static void drawVoice() {
  topBar(L().voiceTitle, C_MUTED);
  JsonObjectConst v = g_state["voice"];
  const char* vst = jstr(v["state"], "idle");
  const bool rec = !strcmp(vst, "rec");
  const bool stt = !strcmp(vst, "stt");

  if (isPortrait()) {
    rrect(8, 28, 109, 66, 10, rec ? C_RED : C_PANEL); rrectLine(8, 28, 109, 66, 10, rec ? C_TEXT : C_GREEN);
    if (rec) { char rb[20]; snprintf(rb, sizeof(rb), "KAYIT %ds", v["sec"] | 0); textC(62, 66, rb, F_BODY_B, C_TEXT); }
    else { circle(28, 61, 5, C_RED); text(38, 66, "BAŞLAT", F_BODY_B, C_TEXT); }

    rrect(123, 28, 109, 66, 10, stt ? C_AMBER : C_PANEL); rrectLine(123, 28, 109, 66, 10, stt ? C_TEXT : (rec ? C_RED : C_TRACK));
    if (stt) textC(177, 66, "YAZIYOR...", F_LABEL, C_BG);
    else { rect(140, 56, 10, 10, rec ? C_RED : C_MUTED); text(156, 66, "DURDUR", F_BODY_B, rec ? C_TEXT : C_MUTED); }

    const int sc = v["scroll"] | 0, tot = v["total"] | 0;
    char hdr[32];
    if (tot > 0) snprintf(hdr, sizeof(hdr), "Son Fikirler (%d-%d/%d)", sc + 1, min(tot, sc + 3), tot);
    else strlcpy(hdr, "Son Alınan Fikirler", sizeof(hdr));
    text(10, 110, hdr, F_LABEL, C_MUTED);

    JsonArrayConst notes = v["notes"].as<JsonArrayConst>();
    if (notes.isNull() || notes.size() == 0) {
      rrect(8, 118, 224, 104, 8, C_PANEL);
      textC(120, 174, "Henüz sesli fikir kaydı yok", F_BODY, C_MUTED);
    } else {
      int i = 0;
      for (JsonObjectConst nt : notes) {
        const int y = 118 + i * 35;
        rrect(8, y, 224, 31, 6, C_PANEL);
        text(14, y + 20, jstr(nt["t"], "--:--"), F_LABEL, C_CLAY_LT);
        textFit(52, y + 20, jstr(nt["txt"], "-"), F_SMALL, C_TEXT, 174);
        if (++i >= 3) break;
      }
    }
    rrect(8, 232, 224, 32, 7, C_ROW_SEL);
    textC(120, 253, "Kayıt Klasörünü Aç", F_BODY_B, C_AMBER);
    rrect(8, 272, 109, 36, 8, C_ROW); textC(62, 294, "< Önceki", F_BODY_B, C_MUTED);
    rrect(123, 272, 109, 36, 8, C_ROW); textC(177, 294, "Sonraki >", F_BODY_B, C_TEXT);
    return;
  }

  // Top split: Left = Start Recording, Right = Stop Recording
  rrect(10, 28, 146, 62, 10, rec ? C_RED : C_PANEL);
  rrectLine(10, 28, 146, 62, 10, rec ? C_TEXT : C_GREEN);
  if (rec) {
    char rb[24];
    snprintf(rb, sizeof(rb), "KAYITTA · %ds", v["sec"] | 0);
    textC(83, 64, rb, F_BODY_B, C_TEXT);
  } else {
    circle(42, 59, 6, C_RED);
    text(54, 64, "BAŞLAT", F_MED, C_TEXT);
  }

  rrect(164, 28, 146, 62, 10, stt ? C_AMBER : C_PANEL);
  rrectLine(164, 28, 146, 62, 10, stt ? C_TEXT : (rec ? C_RED : C_TRACK));
  if (stt) {
    textC(237, 64, "YAZIYOR...", F_BODY_B, C_BG);
  } else {
    rect(192, 53, 12, 12, rec ? C_RED : C_MUTED);
    text(210, 64, "DURDUR", F_MED, rec ? C_TEXT : C_MUTED);
  }

  // Lower half: Recent voice notes
  const int sc = v["scroll"] | 0;
  const int tot = v["total"] | 0;
  char hdr[32];
  if (tot > 0) snprintf(hdr, sizeof(hdr), "Son Fikirler (%d-%d/%d)", sc + 1, min(tot, sc + 3), tot);
  else strlcpy(hdr, "Son Alınan Fikirler", sizeof(hdr));
  text(12, 106, hdr, F_LABEL, C_MUTED);

  JsonArrayConst notes = v["notes"].as<JsonArrayConst>();
  if (notes.isNull() || notes.size() == 0) {
    rrect(10, 112, 300, 47, 8, C_PANEL);
    textC(160, 141, "Henüz sesli fikir kaydı yok", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst nt : notes) {
      const int y = 112 + i * 26;
      rrect(10, y, 300, 23, 5, C_PANEL);
      text(16, y + 16, jstr(nt["t"], "--:--"), F_LABEL, C_CLAY_LT);
      textFit(56, y + 16, jstr(nt["txt"], "-"), F_SMALL, C_TEXT, 248);
      if (++i >= 2) break;
    }
  }

  rrect(10,163,300,28,7,C_ROW_SEL);
  rect(23,173,18,12,C_AMBER); rect(23,170,8,4,C_AMBER);
  textC(171,182,"Sesli fikir kayıt klasörünü aç",F_BODY_B,C_TEXT);
  rrect(10, 195, 146, 31, 8, C_ROW);
  textC(83, 215, "< Önceki", F_BODY_B, C_MUTED);
  rrect(164, 195, 146, 31, 8, C_ROW);
  textC(237, 215, "Sonraki >", F_BODY_B, C_TEXT);
}

static const char* orientShortLabel(uint8_t o) {
  static const char* TR[4] = {"YATAY", "DİKEY", "T.YATAY", "T.DİKEY"};
  static const char* EN[4] = {"LAND", "PORT", "LAND180", "PORT180"};
  return L().percentFirst ? TR[o & 3] : EN[o & 3];
}

// ------------------------------------------------------------------ FACE MENU
static void drawFaceMenu() {
  topBar(L().faceMenuTitle, C_MUTED);
  if (isPortrait()) {
    rrect(8, 26, 109, 22, 5, C->faceAuto ? rgb(0x163822) : C_PANEL);
    rrectLine(8, 26, 109, 22, 5, C->faceAuto ? C_GREEN : C_TRACK);
    textC(62, 41, C->faceAuto ? trEn("OTO: AÇIK", "AUTO: ON") : trEn("OTO: KAPALI", "AUTO: OFF"), F_LABEL, C->faceAuto ? C_GREEN : C_MUTED);
    rrect(123, 26, 109, 22, 5, C_ROW_SEL); rrectLine(123, 26, 109, 22, 5, C_CYAN);
    textC(177, 41, (C->faceMenuPage == 0) ? "1/2 · UYG." : "2/2 · EĞL.", F_LABEL, C_CYAN);

    const uint8_t base = (C->faceMenuPage % 2) * 6;
    for (uint8_t k = 0; k < 6; k++) {
      const uint8_t i = base + k;
      if (i >= FACE_THEME_COUNT) break;
      const int col = k % 2, row = k / 2;
      const int x = 8 + col * 115, y = 54 + row * 70;
      const bool cur = (i == C->faceTheme);
      rrect(x, y, 109, 64, 9, faceThemeBg(i));
      rrectLine(x, y, 109, 64, 9, cur ? C_TEXT : C_TRACK);
      if (faceIsAiTheme(i)) { rrect(x + 6, y + 6, 22, 13, 3, rgb(0x141413)); textC(x + 17, y + 16, "AI", F_SMALL, C_GREEN); }
      rrect(x + 6, y + 39, 97, 19, 5, rgb(0x141413));
      textFit(x + 10, y + 52, faceThemeName(i), F_LABEL, cur ? C_CLAY_LT : C_TEXT, 89);
    }
    rrect(8, 272, 34, 36, 8, C_ROW); textC(25, 295, "<", F_MED, C_MUTED);
    rrect(46, 272, 64, 36, 8, C_ROW_SEL); rrectLine(46, 272, 64, 36, 8, C_CYAN);
    textC(78, 294, L().percentFirst ? "TR" : "EN", F_LABEL, C_CYAN);
    rrect(114, 272, 80, 36, 8, hwGetOrientation() != 0 ? rgb(0x2D2008) : C_ROW_SEL);
    rrectLine(114, 272, 80, 36, 8, hwGetOrientation() != 0 ? C_AMBER : C_TRACK);
    textC(154, 294, orientShortLabel(hwGetOrientation()), F_LABEL, hwGetOrientation() != 0 ? C_AMBER : C_TEXT);
    rrect(198, 272, 34, 36, 8, C_ROW); textC(215, 295, ">", F_MED, C_TEXT);
    return;
  }
  // Top control pills: Left = Auto App Mascot toggle, Right = Page 1/2 (Apps / Fun)
  rrect(10, 26, 146, 19, 5, C->faceAuto ? rgb(0x163822) : C_PANEL);
  rrectLine(10, 26, 146, 19, 5, C->faceAuto ? C_GREEN : C_TRACK);
  textC(83, 40, C->faceAuto ? trEn("OTO MASKOT: AÇIK", "AUTO FACE: ON")
                            : trEn("OTO MASKOT: KAPALI", "AUTO FACE: OFF"),
        F_LABEL, C->faceAuto ? C_GREEN : C_MUTED);

  rrect(164, 26, 146, 19, 5, C_ROW_SEL);
  rrectLine(164, 26, 146, 19, 5, C_CYAN);
  textC(237, 40, (C->faceMenuPage == 0) ? trEn("SAYFA 1/2 · UYG.", "PAGE 1/2 · APPS")
                                        : trEn("SAYFA 2/2 · EĞL.", "PAGE 2/2 · FUN"),
        F_LABEL, C_CYAN);

  const uint8_t base = (C->faceMenuPage % 2) * 6;
  for (uint8_t k = 0; k < 6; k++) {
    const uint8_t i = base + k;
    if (i >= FACE_THEME_COUNT) break;
    const int col = k % 3;
    const int row = k / 3;
    const int x = 10 + col * 102;
    const int y = 49 + row * 69;
    const bool cur = (i == C->faceTheme);
    const uint16_t bg = faceThemeBg(i);
    rrect(x, y, 96, 63, 9, bg);
    rrectLine(x, y, 96, 63, 9, cur ? C_TEXT : C_TRACK);
    if (faceIsAiTheme(i)) {
      rrect(x + 6, y + 6, 22, 13, 3, rgb(0x141413));
      textC(x + 17, y + 16, "AI", F_SMALL, C_GREEN);
    }
    rrect(x + 6, y + 38, 84, 19, 5, rgb(0x141413));
    textFit(x + 10, y + 51, faceThemeName(i), F_LABEL, cur ? C_CLAY_LT : C_TEXT, 76);
  }
  rrect(10, 194, 42, 32, 8, C_ROW);
  textC(31, 215, "<", F_MED, C_MUTED);
  rrect(58, 194, 98, 32, 8, C_ROW_SEL);
  rrectLine(58, 194, 98, 32, 8, C_CYAN);
  textC(107, 215, L().percentFirst ? "DİL: TR" : "LANG: EN", F_LABEL, C_CYAN);
  rrect(162, 194, 100, 32, 8, hwGetOrientation() != 0 ? rgb(0x2D2008) : C_ROW_SEL);
  rrectLine(162, 194, 100, 32, 8, hwGetOrientation() != 0 ? C_AMBER : C_TRACK);
  char oBuf[16];
  snprintf(oBuf, sizeof(oBuf), "%s:%s", trEn("YÖN", "ROT"), orientShortLabel(hwGetOrientation()));
  textC(212, 215, oBuf, F_LABEL, hwGetOrientation() != 0 ? C_AMBER : C_TEXT);
  rrect(268, 194, 42, 32, 8, C_ROW);
  textC(289, 215, ">", F_MED, C_TEXT);
}

// ------------------------------------------------------------------ EDIT TIMER
static void drawTimer() {
  const bool ssBusy = g_state["ss_busy"] | false;
  topBar(ssBusy ? "SS GÖNDERİLİYOR..." : L().timerTitle, ssBusy ? C_AMBER : C_MUTED);
  JsonObjectConst tm = g_state["timer"];
  const bool act = tm["active"] | false;

  rrect(10, 28, W - 20, isPortrait() ? 72 : 56, 8, C_PANEL);
  circle(24, 48, 5, act ? C_GREEN : C_IDLE);
  textFit(36, 52, jstr(tm["proj"], "Kurgu Bekleniyor"), F_MED, C_TEXT, W - 110);
  textFit(36, 70, jstr(tm["app"], "Premiere / AE / Resolve"), F_SMALL, C_MUTED, W - 110);
  textR(W - 16, 52, jstr(tm["cur"], "0 dk"), F_MED, act ? C_GREEN : C_TEXT);
  char todayBuf[28];
  snprintf(todayBuf, sizeof(todayBuf), "Bugün: %s", jstr(tm["today"], "0 dk"));
  textR(W - 16, isPortrait() ? 88 : 72, todayBuf, F_SMALL, C_CLAY_LT);

  JsonArrayConst rows = tm["rows"].as<JsonArrayConst>();
  const int rStart = isPortrait() ? 108 : 90;
  const int maxR = isPortrait() ? 4 : 3;
  const int rStep = isPortrait() ? 38 : 33;
  if (rows.isNull() || rows.size() == 0) {
    rrect(10, rStart, W - 20, isPortrait() ? 152 : 96, 8, C_PANEL);
    textC(W / 2, rStart + (isPortrait() ? 80 : 52), "Bugün henüz kurgu kaydı yok", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst r : rows) {
      const int y = rStart + i * rStep;
      rrect(10, y, W - 20, isPortrait() ? 33 : 29, 6, C_PANEL);
      rrect(16, y + 6, 26, 17, 4, C_CLAY);
      textC(29, y + 18, jstr(r["a"], "ED"), F_LABEL, C_BG);
      textFit(48, y + 20, jstr(r["p"], "-"), F_BODY, C_TEXT, W - 116);
      textR(W - 16, y + 20, jstr(r["t"], "0 dk"), F_BODY_B, C_SOFT);
      if (++i >= maxR) break;
    }
  }

  const int fy = isPortrait() ? 272 : 194;
  const int sw = isPortrait() ? 66 : 94;
  const int mw = W - 20 - 2 * sw - 12;
  rrect(10, fy, sw, isPortrait() ? 36 : 34, 8, C_ROW); textC(10 + sw / 2, fy + 22, isPortrait() ? "<" : "< Önceki", F_LABEL, C_MUTED);
  rrect(16 + sw, fy, mw, isPortrait() ? 36 : 34, 8, ssBusy ? C_AMBER : C_ROW_SEL);
  rrectLine(16 + sw, fy, mw, isPortrait() ? 36 : 34, 8, C_CLAY);
  textC(W / 2, fy + 22, ssBusy ? "ATILIYOR..." : "SS -> TG", F_BODY_B, ssBusy ? C_BG : C_CLAY_LT);
  rrect(W - 10 - sw, fy, sw, isPortrait() ? 36 : 34, 8, C_ROW); textC(W - 10 - sw / 2, fy + 22, isPortrait() ? ">" : "Sonraki >", F_LABEL, C_TEXT);
}

// ------------------------------------------------------------------- EDIT CALC
static void drawCalc() {
  topBar(L().calcTitle, C_MUTED);
  static const int TARGET_MB[4] = {45, 100, 250, 500};
  static const char* TARGET_LBL[4] = {"45 MB (TG)", "100 MB", "250 MB", "500 MB"};
  static const char* TARGET_BTN[4] = {"45 MB", "100MB", "250MB", "500MB"};
  const uint8_t ti = C->calcTarget % 4;
  const int mb = TARGET_MB[ti];
  const int sec = max<int>(15, C->calcSec);

  const int bw = isPortrait() ? 52 : 70;
  const int bx0 = isPortrait() ? 8 : 10;
  const int bgap = isPortrait() ? 5 : 6;
  rrect(bx0, 28, bw, 42, 8, C_PANEL); textC(bx0 + bw / 2, 54, "-15s", F_LABEL, C_TEXT);
  rrect(bx0 + (bw + bgap), 28, bw, 42, 8, C_PANEL); textC(bx0 + (bw + bgap) + bw / 2, 54, "+15s", F_LABEL, C_TEXT);
  rrect(bx0 + 2 * (bw + bgap), 28, bw, 42, 8, C_PANEL); textC(bx0 + 2 * (bw + bgap) + bw / 2, 54, "+1dk", F_LABEL, C_TEXT);
  rrect(bx0 + 3 * (bw + bgap), 28, W - bx0 - (bx0 + 3 * (bw + bgap)), 42, 8, C_ROW_SEL);
  rrectLine(bx0 + 3 * (bw + bgap), 28, W - bx0 - (bx0 + 3 * (bw + bgap)), 42, 8, C_CLAY);
  textC(bx0 + 3 * (bw + bgap) + (W - bx0 - (bx0 + 3 * (bw + bgap))) / 2, 54, TARGET_BTN[ti], F_LABEL, C_CLAY_LT);

  rrect(bx0, 78, W - 2 * bx0, isPortrait() ? 184 : 112, 10, C_PANEL);
  char line1[48];
  snprintf(line1, sizeof(line1), "Süre: %d:%02d (%d sn) · %s", sec / 60, sec % 60, sec, TARGET_LBL[ti]);
  textC(W / 2, isPortrait() ? 106 : 96, line1, isPortrait() ? F_SMALL : F_BODY, C_MUTED);

  const int totalKbps = static_cast<int>((mb * 8192.0f * 0.96f) / sec);
  const int vKbps = max(300, totalKbps - 128);
  char rate[40];
  snprintf(rate, sizeof(rate), "%.1f Mbps (%dk)", vKbps / 1000.0f, vKbps);
  textC(W / 2, isPortrait() ? 148 : 128, rate, F_LARGE, C_GREEN);

  char f1[48], f2[48];
  snprintf(f1, sizeof(f1), "24fps: %d · 25fps: %d", sec * 24, sec * 25);
  snprintf(f2, sizeof(f2), "30fps: %d · 60fps: %d", sec * 30, sec * 60);
  textC(W / 2, isPortrait() ? 194 : 153, f1, F_SMALL, C_SOFT);
  textC(W / 2, isPortrait() ? 222 : 173, f2, F_SMALL, C_CYAN);

  const int fy = isPortrait() ? 272 : 194;
  const int sw = isPortrait() ? 66 : 94;
  const int mw = W - 20 - 2 * sw - 12;
  rrect(10, fy, sw, isPortrait() ? 36 : 34, 8, C_ROW); textC(10 + sw / 2, fy + 22, isPortrait() ? "<" : "< Önceki", F_LABEL, C_MUTED);
  rrect(16 + sw, fy, mw, isPortrait() ? 36 : 34, 8, C_ROW_SEL); textC(W / 2, fy + 22, "Sıfırla 60s", F_LABEL, C_TEXT);
  rrect(W - 10 - sw, fy, sw, isPortrait() ? 36 : 34, 8, C_ROW); textC(W - 10 - sw / 2, fy + 22, isPortrait() ? ">" : "Sonraki >", F_LABEL, C_TEXT);
}

// ------------------------------------------------------------------ CAPTURE (SS + SCREEN REC)
static void drawCapture() {
  JsonObjectConst cap = g_state["capture"];
  const char* cst = jstr(cap["state"], "idle");
  const bool rec = !strcmp(cst, "rec");
  const bool starting = !strcmp(cst, "starting");
  const bool sending = !strcmp(cst, "sending") || (g_state["ss_busy"] | false);
  const bool trashing = !strcmp(cst, "trashing");

  char hdr[40];
  if (rec) {
    const int sec = cap["sec"] | 0;
    snprintf(hdr, sizeof(hdr), "KAYITTA · %d:%02d", sec / 60, sec % 60);
    topBar(hdr, C_RED);
  } else if (sending) {
    topBar("TELEGRAM'A ATILIYOR...", C_AMBER);
  } else if (trashing) {
    topBar("ÇÖP KUTUSUNA TAŞINIYOR...", C_RED);
  } else if (starting) {
    topBar("KAYIT BAŞLATILIYOR...", C_AMBER);
  } else {
    topBar(L().captureTitle, C_MUTED);
  }

  if (isPortrait()) {
    // Top: Ekran Görüntüsü -> Telegram (y=28..108)
    rrect(8, 28, 224, 80, 10, (g_state["ss_busy"] | false) ? C_ROW_SEL : C_PANEL);
    rrectLine(8, 28, 224, 80, 10, (g_state["ss_busy"] | false) ? C_AMBER : C_CYAN);
    textC(120, 58, "EKRAN GÖRÜNTÜSÜ", F_MED, C_TEXT);
    textC(120, 82, "TELEGRAM (PNG)", F_BODY_B, C_CYAN);

    // Middle: Kayda Gir (y=114..180)
    rrect(8, 114, 224, 66, 10, rec ? rgb(0x3D1216) : C_PANEL);
    rrectLine(8, 114, 224, 66, 10, rec ? C_RED : C_TRACK);
    if (rec) {
      const int sec = cap["sec"] | 0;
      char rb[24]; snprintf(rb, sizeof(rb), "KAYITTA · %d:%02d", sec / 60, sec % 60);
      textC(120, 152, rb, F_MED, C_RED);
    } else {
      circle(64, 147, 6, C_RED);
      text(78, 153, "KAYDA GİR", F_LARGE, C_TEXT);
    }

    // Lower: Trash + Stop & TG (y=186..264)
    rrect(8, 186, 109, 78, 10, trashing ? rgb(0x3A161B) : C_PANEL); rrectLine(8, 186, 109, 78, 10, C_RED);
    textC(62, 220, "ÇÖP KUTUSU", F_LABEL, C_RED);
    textC(62, 240, "İptal Et", F_SMALL, C_SOFT);

    rrect(123, 186, 109, 78, 10, sending ? rgb(0x163822) : C_PANEL); rrectLine(123, 186, 109, 78, 10, C_GREEN);
    textC(177, 220, "BİTİR & TG", F_LABEL, C_GREEN);
    textC(177, 240, "Gönder", F_SMALL, C_TEXT);

    const char* monLbl = jstr(cap["mon_lbl"], "E1");
    const int monCnt = cap["mon_cnt"] | 1;
    char monBtn[20]; snprintf(monBtn, sizeof(monBtn), "Ekran:%s", monLbl);
    rrect(8, 272, 62, 36, 8, C_ROW); textC(39, 294, "<", F_BODY_B, C_MUTED);
    rrect(76, 272, 88, 36, 8, monCnt > 1 ? C_ROW_SEL : C_PANEL); rrectLine(76, 272, 88, 36, 8, monCnt > 1 ? C_CYAN : C_TRACK);
    textC(120, 294, monBtn, F_LABEL, monCnt > 1 ? C_CYAN : C_MUTED);
    rrect(170, 272, 62, 36, 8, C_ROW); textC(201, 294, ">", F_BODY_B, C_TEXT);
    return;
  }

  // Left Half: Ekran Görüntüsü -> Telegram
  rrect(10, 28, 136, 158, 10, (g_state["ss_busy"] | false) ? C_ROW_SEL : C_PANEL);
  rrectLine(10, 28, 136, 158, 10, (g_state["ss_busy"] | false) ? C_AMBER : C_CYAN);
  textC(78, 56, "EKRAN", F_LARGE, C_TEXT);
  textC(78, 76, "GÖRÜNTÜSÜ", F_BODY_B, C_SOFT);
  // Crisp downward arrow -> Telegram
  thickLine(78, 88, 78, 122, 2, C_CYAN);
  thickLine(68, 112, 78, 124, 2, C_CYAN);
  thickLine(88, 112, 78, 124, 2, C_CYAN);
  textC(78, 148, "TELEGRAM", F_MED, C_CYAN);
  textC(78, 170, (g_state["ss_busy"] | false) ? "Gönderiliyor..." : "Orijinal PNG", F_SMALL, C_MUTED);

  // Right Top: Kayda Gir / Kayıtta
  rrect(154, 28, 156, 76, 10, rec ? rgb(0x3D1216) : C_PANEL);
  rrectLine(154, 28, 156, 76, 10, rec ? C_RED : C_TRACK);
  if (rec) {
    const int sec = cap["sec"] | 0;
    char rb[24];
    snprintf(rb, sizeof(rb), "KAYITTA · %d:%02d", sec / 60, sec % 60);
    if ((C->frame % 2) == 0) circle(174, 54, 6, C_RED);
    textC(236, 60, rb, F_MED, C_RED);
    textC(232, 84, "Tam Ekran Kaydediliyor", F_SMALL, C_SOFT);
  } else {
    circle(176, 54, 6, C_RED);
    text(190, 60, "KAYDA GİR", F_LARGE, C_TEXT);
    textC(232, 86, "Win Tam Ekran Kayıt", F_SMALL, C_MUTED);
  }

  // Right Bottom-Left: Kaydı Çöp Kutusuna Taşı
  rrect(154, 110, 75, 76, 10, trashing ? rgb(0x3A161B) : C_PANEL);
  rrectLine(154, 110, 75, 76, 10, C_RED);
  // Minimal trash icon
  rrect(183, 120, 17, 2, 1, C_RED);
  rrect(188, 117, 7, 3, 1, C_RED);
  rrectLine(185, 123, 13, 13, 2, C_RED);
  textC(191, 152, "ÇÖP", F_LABEL, C_RED);
  textC(191, 165, "KUTUSUNA", F_SMALL, C_SOFT);
  textC(191, 177, "TAŞI", F_SMALL, C_SOFT);

  // Right Bottom-Right: Kaydı Bitir & Telegram'a At
  rrect(235, 110, 75, 76, 10, sending ? rgb(0x163822) : C_PANEL);
  rrectLine(235, 110, 75, 76, 10, C_GREEN);
  rect(266, 120, 13, 13, C_GREEN);
  textC(272, 152, "BİTİR &", F_LABEL, C_GREEN);
  textC(272, 165, "TELEGRAM", F_SMALL, C_TEXT);
  textC(272, 177, "AT", F_SMALL, C_GREEN);

  // Bottom navigation + multi-monitor selector pill
  const char* monLbl = jstr(cap["mon_lbl"], "E1");
  const int monCnt = cap["mon_cnt"] | 1;
  char monBtn[20];
  snprintf(monBtn, sizeof(monBtn), "Ekran:%s", monLbl);
  rrect(10, 194, 94, 32, 8, C_ROW);
  textC(57, 215, "< Önceki", F_LABEL, C_MUTED);
  rrect(110, 194, 100, 32, 8, monCnt > 1 ? C_ROW_SEL : C_PANEL);
  rrectLine(110, 194, 100, 32, 8, monCnt > 1 ? C_CYAN : C_TRACK);
  textC(160, 215, monBtn, F_BODY_B, monCnt > 1 ? C_CYAN : C_MUTED);
  rrect(216, 194, 94, 32, 8, C_ROW);
  textC(263, 215, "Sonraki >", F_LABEL, C_TEXT);
}

// ----------------------------------------------------------------------
static void drawCurrent() {
  switch (C->screen) {
    case SCR_HOME:        drawHome(); break;
    case SCR_DASH:        drawDash(); break;
    case SCR_PC:          drawPc(); break;
    case SCR_TASKS:       extrasDrawTasks(*C); break;
    case SCR_ANTIGRAVITY: drawAntigravity(); break;
    case SCR_AGENDA:      drawAgenda(); break;
    case SCR_LIMITS:      drawLimits(); break;
    case SCR_MUSIC:       musicDraw(C->clock, C->dotCount, C->dotActive, C->autoRotate); break;
    case SCR_MACROS:      drawMacroGrid("macros", L().macros); break;
    case SCR_MACROS2:     drawMacroGrid("macros2", L().macros2); break;
    case SCR_POMODORO:    drawPomodoro(); break;
    case SCR_MIXER:       drawMixer(); break;
    case SCR_SCENES:      drawScenes(); break;
    case SCR_DOWNLOADS:   drawDownloads(); break;
    case SCR_PET:         extrasDrawPet(*C); break;
    case SCR_GAMES:       extrasDrawGames(*C); break;
    case SCR_MARKET:      extrasDrawMarket(*C); break;
    case SCR_NEWS:        extrasDrawNews(*C); break;
    case SCR_SPORTS:      extrasDrawSports(*C); break;
    case SCR_RADAR:       extrasDrawRadar(*C); break;
    case SCR_QUAKE:       extrasDrawQuake(*C); break;
    case SCR_CARGO:       extrasDrawCargo(*C); break;
    case SCR_TIMER:       drawTimer(); break;
    case SCR_CALC:      drawCalc(); break;
    case SCR_ASSISTANT: case SCR_FORECAST: case SCR_FRAME: case SCR_RADIO: drawNewPage(C->screen); break;
    case SCR_VOICE:     drawVoice(); break;
    case SCR_CAPTURE:   drawCapture(); break;
    case SCR_EXPORTS:   drawExports(); break;
    case SCR_CLIPBOARD: drawClipboard(); break;
    case SCR_COLOR:     drawColor(); break;
    case SCR_CHECKLIST: drawChecklist(); break;
    case SCR_SIGN:      drawSign(); break;
    case SCR_FACE_MENU: drawFaceMenu(); break;
    case SCR_RENDER:    drawRender(); break;
    case SCR_LIVE:      drawLive(); break;
    case SCR_ATTENTION: drawAttention(); break;
    case SCR_SESSIONS:  drawSessions(); break;
    case SCR_DETAIL:    drawDetail(); break;
    case SCR_DONE:      drawDone(); break;
    case SCR_NIGHT:     drawNight(); break;
    case SCR_MESSAGE:   drawMessage(); break;
    case SCR_FACE:      faceDraw(); break;
  }
}

static void drawToast() {
  if (!C->toast) return;
  const int w = min(W - 8, textW(C->toast, F_BODY_B) + 24);
  const int ty = H - 54;
  if(textW(C->toast, F_BODY_B) + 28 > W - 8 && !strncmp(C->toast,"Medya: ",7)){
    rrect(3, ty, W - 6, 30, 12, C_TEXT);
    int elapsed=constrain((int)(millis()-mediaToastStart),0,2000);
    int fullW = textW(C->toast, F_BODY_B) + 28;
    int shift=(fullW - (W - 8))*constrain(elapsed-180,0,1640)/1640;
    text(14-shift, ty + 20, C->toast, F_BODY_B, C_BG);
    rect(3, ty + 7, 8, 18, C_TEXT); rect(W - 11, ty + 7, 8, 18, C_TEXT);
    return;
  }
  const int x = (W - w) / 2;
  rrect(x, ty, w, 30, 15, C_TEXT);
  textC(W / 2, ty + 20, C->toast, F_BODY_B, C_BG);
}

static void drawVoiceBanner() {
  JsonObjectConst v = g_state["voice"];
  if (v.isNull()) return;
  const char* st = jstr(v["state"]);
  if (!strcmp(st, "rec")) {
    char b[32];
    snprintf(b, sizeof(b), "SES KAYITTA · %ds", v["sec"] | 0);
    const int bw = min(W - 20, 168);
    rrect((W - bw) / 2, 4, bw, 20, 6, C_RED);
    textC(W / 2, 18, b, F_LABEL, C_TEXT);
  } else if (!strcmp(st, "stt")) {
    const int bw = min(W - 20, 176);
    rrect((W - bw) / 2, 4, bw, 20, 6, C_AMBER);
    textC(W / 2, 18, "WHISPER YAZIYOR...", F_LABEL, C_BG);
  }
}

static void drawLockBadge() {
  if (!C->screenLocked) return;
  const char* lbl = trEn("KİLİT", "LOCK");
  const int bw = 48;
  const int bx = (W - bw) / 2;
  rrect(bx, 3, bw, 16, 5, rgb(0x3D260A));
  rrectLine(bx, 3, bw, 16, 5, C_AMBER);
  // Mini padlock icon
  rrectLine(bx + 6, 6, 5, 5, 2, C_AMBER);
  rect(bx + 5, 10, 7, 5, C_AMBER);
  text(bx + 15, 15, lbl, F_SMALL, C_AMBER);
}

static void drawHomePullHandle() {
  if (C->screen != SCR_HOME || C->quickShadeOpen) return;
  const int cx = W / 2;
  rrect(cx - 22, 0, 44, 15, 6, C_PANEL);
  rrectLine(cx - 22, 0, 44, 15, 6, C_TRACK);
  // Crisp downward chevron arrow
  line(cx - 5, 5, cx, 10, C_CLAY_LT);
  line(cx, 10, cx + 5, 5, C_CLAY_LT);
  line(cx - 5, 6, cx, 11, C_CLAY_LT);
  line(cx, 11, cx + 5, 6, C_CLAY_LT);
}

static void drawQuickShade() {
  if (C->screen != SCR_HOME || !C->quickShadeOpen) return;
  const bool port = isPortrait();
  // Full-screen Control Center overlay
  rect(0, 0, W, H, C_BG);

  if (C->shadeAlertView) {
    text(10, 18, trEn("AI UYARI ÖNCELİĞİ (4 SEVİYE)", "AI ALERT PRIORITY"), F_LABEL, C_AMBER);
    textR(W - 10, 18, C->clock, F_SMALL, C_MUTED);
    static const char* TITLES_TR[4] = {
      "1 · Normal", "2 · Dokununca Gider", "3 · Siyah-Beyaz Flaş", "4 · Panik Maskot!"
    };
    static const char* DESCS_TR[4] = {
      "Uyarı gelir, 6 sn sonra otomatik kapanır",
      "Ekrana dokunana kadar uyarı ekranda kalır",
      "Dokunana kadar siyah-beyaz yanıp söner",
      "Siyah-beyaz flaş + maskot panikleyip çağırır"
    };
    static const uint16_t ACOLS[4] = { C_GREEN, C_CYAN, C_AMBER, C_RED };
    const int rowH = port ? 54 : 40;
    const int rowGap = port ? 6 : 4;
    const int startY = 26;
    for (int i = 0; i < 4; i++) {
      const int ry = startY + i * (rowH + rowGap);
      const bool sel = (C->aiAlertLevel == (i + 1));
      rrect(8, ry, W - 16, rowH, 8, sel ? C_ROW_SEL : C_PANEL);
      rrectLine(8, ry, W - 16, rowH, 8, sel ? ACOLS[i] : C_TRACK);
      if (sel) rect(8, ry + 6, 4, rowH - 12, ACOLS[i]);
      textFit(18, ry + (port ? 20 : 16), TITLES_TR[i], F_BODY_B, sel ? ACOLS[i] : C_TEXT, W - 30);
      if (port) textWrap(18, ry + 36, DESCS_TR[i], F_SMALL, C_MUTED, W - 30, 12, 2);
      else textFit(18, ry + 32, DESCS_TR[i], F_SMALL, C_MUTED, W - 30);
    }
    const int by = port ? 276 : 206;
    const int bh = port ? 34 : 26;
    rrect(8, by, W - 16, bh, 8, C_ROW);
    rrectLine(8, by, W - 16, bh, 8, C_TRACK);
    textC(W / 2, by + bh / 2 + 4, trEn("< Kontrol Merkezine Dön", "< Back to Control Center"), F_LABEL, C_TEXT);
    return;
  }

  text(10, 18, trEn("KONTROL MERKEZİ", "CONTROL CENTER"), F_LABEL, C_CLAY_LT);
  textR(W - 10, 18, C->clock, F_SMALL, C_MUTED);

  JsonObjectConst ss = g_state["sys_stat"];
  const int vol = ss["vol"] | -1;
  const bool micMuted = (g_state["mic_muted"] | false) || (ss["mic_muted"] | false);
  const int blPct = constrain(static_cast<int>(C->cydBrightPct), 10, 100);

  // Slider 1: CYD Ekran Parlaklığı
  const int s1y = port ? 26 : 24;
  const int sH = port ? 36 : 30;
  const int btnW = port ? 32 : 34;
  const int barX = 10 + btnW + 4;
  const int barW = W - 20 - 2 * (btnW + 4);
  rrect(10, s1y, btnW, sH, 7, C_PANEL); rrectLine(10, s1y, btnW, sH, 7, C_TRACK);
  textC(10 + btnW / 2, s1y + sH / 2 + 4, "-", F_MED, C_TEXT);
  rrect(barX, s1y, barW, sH, 7, C_PANEL);
  const int blFw = (barW * blPct) / 100;
  if (blFw > 6) rrect(barX, s1y, blFw, sH, 7, C_AMBER);
  rrectLine(barX, s1y, barW, sH, 7, C_AMBER);
  char blBuf[28];
  snprintf(blBuf, sizeof(blBuf), "%s %%%d", trEn("EKRAN PARLAK", "SCREEN BL"), blPct);
  textC(barX + barW / 2, s1y + sH / 2 + 4, blBuf, F_LABEL, (blPct > 55) ? C_BLACK : C_TEXT);
  rrect(W - 10 - btnW, s1y, btnW, sH, 7, C_PANEL); rrectLine(W - 10 - btnW, s1y, btnW, sH, 7, C_TRACK);
  textC(W - 10 - btnW / 2, s1y + sH / 2 + 4, "+", F_MED, C_TEXT);

  // Slider 2: PC Ana Ses
  const int s2y = port ? 68 : 58;
  rrect(10, s2y, btnW, sH, 7, C_PANEL); rrectLine(10, s2y, btnW, sH, 7, C_TRACK);
  textC(10 + btnW / 2, s2y + sH / 2 + 4, "-", F_MED, C_TEXT);
  rrect(barX, s2y, barW, sH, 7, C_PANEL);
  if (vol >= 0) {
    const int vFw = (barW * constrain(vol, 0, 100)) / 100;
    if (vFw > 6) rrect(barX, s2y, vFw, sH, 7, C_CYAN);
  }
  rrectLine(barX, s2y, barW, sH, 7, C_CYAN);
  char vBuf[24];
  if (vol >= 0) snprintf(vBuf, sizeof(vBuf), "%s %%%d", trEn("SES", "VOL"), vol);
  else strlcpy(vBuf, "SES --", sizeof(vBuf));
  textC(barX + barW / 2, s2y + sH / 2 + 4, vBuf, F_LABEL, (vol > 55) ? C_BLACK : C_TEXT);
  rrect(W - 10 - btnW, s2y, btnW, sH, 7, C_PANEL); rrectLine(W - 10 - btnW, s2y, btnW, sH, 7, C_TRACK);
  textC(W - 10 - btnW / 2, s2y + sH / 2 + 4, "+", F_MED, C_TEXT);

  // 6 Quick Action Tiles (3x2 grid) — Tile 5 opens 4-level AI Alert Priority menu
  const int gY = port ? 112 : 94;
  const int gGap = 6;
  const int tW = (W - 20 - 2 * gGap) / 3;
  const int tH = port ? 42 : 34;
  const bool ledOn = (C->ledMode != 1);
  char alSub[14];
  snprintf(alSub, sizeof(alSub), "Sv.%u >", C->aiAlertLevel);
  struct QTile { const char* lbl; const char* sub; bool active; uint16_t col; };
  QTile tiles[6] = {
    { "RGB LED",  ledOn ? trEn("AÇIK", "ON") : trEn("KAPALI", "OFF"), ledOn, C_PURPLE },
    { "BAĞLANTI", C->wifiMode ? "Wi-Fi" : "USB", C->wifiMode, C_CYAN },
    { "KİLİT",    C->screenLocked ? trEn("SABİT", "LOCKED") : trEn("AÇIK", "FREE"), C->screenLocked, C_AMBER },
    { "YÖN",      orientShortLabel(hwGetOrientation()), hwGetOrientation() != 0, C_CLAY },
    { "MİKROFON", micMuted ? trEn("KAPALI", "MUTED") : trEn("AÇIK", "LIVE"), micMuted, micMuted ? C_RED : C_GREEN },
    { "AI UYARI", alSub, C->aiAlertLevel >= 2, (C->aiAlertLevel >= 4) ? C_RED : C_AMBER },
  };
  for (int i = 0; i < 6; i++) {
    const int col = i % 3, row = i / 3;
    const int tx = 10 + col * (tW + gGap);
    const int ty = gY + row * (tH + gGap);
    rrect(tx, ty, tW, tH, 7, tiles[i].active ? C_ROW_SEL : C_PANEL);
    rrectLine(tx, ty, tW, tH, 7, tiles[i].active ? tiles[i].col : C_TRACK);
    textC(tx + tW / 2, ty + (port ? 17 : 14), tiles[i].lbl, F_SMALL, C_MUTED);
    textC(tx + tW / 2, ty + (port ? 33 : 28), tiles[i].sub, F_LABEL, tiles[i].active ? tiles[i].col : C_TEXT);
  }

  // 4 General Screen Themes (Siyah Koyu, Lacivert Koyu, Beyaz, Bykyo)
  const int thY = port ? 210 : 172;
  const int thH = port ? 56 : 30;
  static const char* TH_LBL[4] = {"Siyah", "Lacivert", "Beyaz", "Bykyo"};
  static const uint16_t TH_SW[4] = { rgb(0x141413), rgb(0x0B132B), rgb(0xF3F4F6), rgb(0x110B1E) };
  static const uint16_t TH_AC[4] = { rgb(0xD97757), rgb(0x38BDF8), rgb(0x111827), rgb(0xFF6B35) };
  if (port) {
    // 2x2 grid in portrait
    const int cw = (W - 20 - 6) / 2;
    for (int i = 0; i < 4; i++) {
      const int bx = 10 + (i % 2) * (cw + 6);
      const int by = thY + (i / 2) * 30;
      const bool sel = (C->uiTheme == i);
      rrect(bx, by, cw, 26, 6, TH_SW[i]);
      rrectLine(bx, by, cw, 26, 6, sel ? C_AMBER : TH_AC[i]);
      if (sel) rrectLine(bx + 1, by + 1, cw - 2, 24, 5, C_AMBER);
      textC(bx + cw / 2, by + 17, TH_LBL[i], F_LABEL, (i == 2) ? rgb(0x111827) : rgb(0xFAF9F5));
    }
  } else {
    // 4x1 row in landscape
    const int cw = (W - 20 - 18) / 4;
    for (int i = 0; i < 4; i++) {
      const int bx = 10 + i * (cw + 6);
      const bool sel = (C->uiTheme == i);
      rrect(bx, thY, cw, thH, 6, TH_SW[i]);
      rrectLine(bx, thY, cw, thH, 6, sel ? C_AMBER : TH_AC[i]);
      if (sel) rrectLine(bx + 1, thY + 1, cw - 2, thH - 2, 5, C_AMBER);
      textC(bx + cw / 2, thY + 19, TH_LBL[i], F_LABEL, (i == 2) ? rgb(0x111827) : rgb(0xFAF9F5));
    }
  }

  // Bottom close handle bar
  const int cy = port ? 276 : 208;
  const int ch = port ? 34 : 26;
  rrect(10, cy, W - 20, ch, 8, C_ROW);
  rrectLine(10, cy, W - 20, ch, 8, C_TRACK);
  const int midX = W / 2;
  line(midX - 6, cy + ch / 2 + 2, midX, cy + ch / 2 - 3, C_SOFT);
  line(midX, cy + ch / 2 - 3, midX + 6, cy + ch / 2 + 2, C_SOFT);
  text(midX + 12, cy + ch / 2 + 4, trEn("Kapat", "Close"), F_LABEL, C_SOFT);
}

static void drawAll() {
  drawCurrent();
  drawHomePullHandle();
  drawLockBadge();
  drawQuickShade();
  drawVoiceBanner();
  drawToast();
}

void uiBegin(TFT_eSPI& tft, bool portrait) { gfx::begin(tft, portrait); }

void uiRender(const UiCtx& ctx) {
  C = &ctx;
  uint16_t bg = C_BG;
  if (ctx.screen == SCR_ATTENTION) bg = C_CLAY;
  if (ctx.screen == SCR_DONE && ctx.aiAlertLevel >= 3) bg = doneFlashWhite() ? 0xFFFF : C_BLACK;
  if (ctx.screen == SCR_SIGN) bg = signBgColor(effectiveSignMode(ctx));
  if (ctx.screen == SCR_NIGHT) bg = C_BLACK;
  if (ctx.screen == SCR_FACE) bg = faceThemeBg(ctx.faceTheme);
  gfx::frame(bg, drawAll);
}
