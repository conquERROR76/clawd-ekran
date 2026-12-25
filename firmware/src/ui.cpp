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
  textFit(14, 21, left, F_LABEL, color, 136);
  textR(306, 21, C->clock, F_SMALL, color);
}

static void dots() {
  if (C->dotCount < 2) return;
  int total = 0;
  for (int i = 0; i < C->dotCount; i++) total += (i == C->dotActive ? 14 : 5) + (i ? 4 : 0);
  int x = (W - total) / 2;
  for (int i = 0; i < C->dotCount; i++) {
    const int w = (i == C->dotActive) ? 14 : 5;
    const uint16_t on = C->autoRotate ? C_CLAY : C_TEXT;  // orange while auto-rotating
    rrect(x, 229, w, 5, 2, i == C->dotActive ? on : C_DOT_OFF);
    x += w + 4;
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
  textFit(14, 21, C->status, F_LABEL, C_MUTED, 128);
  char wHdr[36];
  snprintf(wHdr, sizeof(wHdr), "%s · %d°C", jstr(w["desc"], "Açık"), w["temp"] | 0);
  textR(306, 21, wHdr, F_SMALL, C_MUTED);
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
    textC(160, 125, L().noEvents, F_BODY, C_MUTED);
    dots();
    return;
  }
  int i = 0;
  for (JsonObjectConst ev : arr) {
    const int y = 30 + i * 48;
    const bool live = ev["live"] | false;
    const uint16_t col = live ? C_GREEN : jcolor(ev["color"], C_CLAY);
    rrect(12, y, 296, 43, 8, live ? C_ROW_SEL : C_PANEL);
    rect(12, y + 6, 4, 31, col);
    textFit(24, y + 18, jstr(ev["time"]), F_BODY_B, live ? C_GREEN : C_TEXT, 78);
    textR(298, y + 18, jstr(ev["when"]), F_LABEL, live ? C_GREEN : C_AMBER);
    textFit(24, y + 35, jstr(ev["title"]), F_BODY, C_SOFT, 272);
    if (++i >= 4) break;
  }
  dots();
}

// ------------------------------------------------------------ PC MONITOR
static uint16_t thermColor(int pct, int warn = 75, int crit = 88) {
  if (pct >= crit) return C_RED;
  if (pct >= warn) return C_AMBER;
  return C_GREEN;
}

static void drawPc() {
  JsonObjectConst pc = g_state["pc"];
  topBar(L().pcMonitor, C_MUTED);

  const int cpu  = pc["cpu_pct"] | 0;
  const int cpuT = pc["cpu_temp"] | -1;
  const int gpuT = pc["gpu_temp"] | 0;
  const int gpuP = pc["gpu_pct"] | 0;
  const int vramP = pc["vram_pct"] | 0;
  const float vUsed = pc["vram_used"] | 0.0f;
  const float vTot  = pc["vram_total"] | 0.0f;
  const int ramP = pc["ram_pct"] | 0;
  const float rUsed = pc["ram_used"] | 0.0f;
  const float rTot  = pc["ram_total"] | 0.0f;
  const int diskFree = pc["disk_free"] | 0;
  const int diskP = pc["disk_pct"] | 0;
  const char* dl = jstr(pc["net_dl"], "0 KB/s");
  const char* ul = jstr(pc["net_ul"], "0 KB/s");
  const bool mic = g_state["mic"] | false;

  char val[28];
  // Card 1: CPU (% + °C + CPU hardware name)
  rrect(12, 28, 144, 62, 8, C_PANEL);
  text(22, 43, "CPU", F_LABEL, C_MUTED);
  textFit(54, 43, jstr(pc["cpu_name"], "CPU"), F_SMALL, C_CYAN, 94);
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

  // Card 4: RAM
  rrect(164, 95, 144, 56, 8, C_PANEL);
  text(174, 110, "RAM", F_LABEL, C_MUTED);
  snprintf(val, sizeof(val), "%%%d", ramP);
  textR(298, 110, val, F_LABEL, C_SOFT);
  snprintf(val, sizeof(val), "%.1f/%.0f GB", rUsed, rTot);
  textFit(174, 132, val, F_MED, C_TEXT, 124);
  bar(174, 140, 124, 5, ramP, thermColor(ramP, 78, 92), C_TRACK);

  // Network Speed Row: Download (down arrow) & Upload (up arrow)
  rrect(12, 156, 296, 28, 7, C_PANEL);
  text(20, 174, "AĞ", F_LABEL, C_MUTED);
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

  // Bottom Disk C: + Mic ON-AIR badge
  rrect(12, 189, 296, 32, 7, C_PANEL);
  const uint16_t dCol = (diskFree > 0 && diskFree < 15) ? C_RED : ((diskFree > 0 && diskFree < 25) ? C_AMBER : C_CYAN);
  snprintf(val, sizeof(val), "Disk C: %d GB boş", diskFree);
  text(20, 205, val, F_BODY_B, dCol);
  if (mic) {
    rrect(226, 193, 74, 14, 3, C_RED);
    textC(263, 204, "MİK AÇIK", F_LABEL, C_TEXT);
  } else {
    snprintf(val, sizeof(val), "%%%d dolu", diskP);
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
  drawAgyCard(124, C_CLAY,     "Claude & GPT Modelleri",  cgW,  jstr(ag["cg_wr"], "6g 21s"),
                                                          cg5,  jstr(ag["cg_5r"], "2s 47d"));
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
  const int bw = (300 - (cols - 1) * gap) / cols;
  const int bh = (160 - (rows - 1) * gap) / rows;
  const int total = cols * rows;
  const uint8_t* font = (cols >= 4 || rows >= 3) ? F_LABEL : F_BODY_B;

  for (int i = 0; i < total; i++) {
    const int col = i % cols;
    const int row = i / cols;
    const int x = 10 + col * (bw + gap);
    const int y = 28 + row * (bh + gap);
    const bool hit = (i == C->macroFlash);
    uint16_t kcol = C_CLAY;
    const char* lbl = (i < 6) ? FALLBACK[i] : "-";
    if (!keys.isNull() && i < static_cast<int>(keys.size())) {
      JsonVariantConst kv = keys[i];
      if (kv.is<JsonObjectConst>()) {
        lbl = jstr(kv["l"], lbl);
        kcol = jcolor(kv["c"], C_CLAY);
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
    if (*sub && bh >= 42) {
      textFit(x + 4, y + (bh / 2) - 2, lbl, font, hit ? C_BG : C_TEXT, bw - 8);
      textFit(x + 4, y + (bh / 2) + 14, sub, F_SMALL, hit ? C_BG : kcol, bw - 8);
    } else {
      textFit(x + 4, y + (bh / 2) + 5, lbl, font, hit ? C_BG : C_TEXT, bw - 8);
    }
  }

  rrect(10, 194, 94, 34, 8, C_ROW);
  textC(57, 216, "< Önceki", F_LABEL, C_MUTED);
  char setLbl[16];
  snprintf(setLbl, sizeof(setLbl), "Set %d/%d", page + 1, pages);
  rrect(110, 194, 100, 34, 8, C_ROW_SEL);
  rrectLine(110, 194, 100, 34, 8, C_CLAY);
  textC(160, 216, setLbl, F_BODY_B, C_CLAY_LT);
  rrect(216, 194, 94, 34, 8, C_ROW);
  textC(263, 216, "Sonraki >", F_LABEL, C_TEXT);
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
  for (int i = 0; i < 4; i++) {
    const int col = i % 2;
    const int row = i / 2;
    const int x = 10 + col * 154;
    const int y = 28 + row * 79;
    const bool on = !strcmp(act, SC[i].id);
    rrect(x, y, 146, 72, 10, on ? SC[i].bg : C_PANEL);
    rrect(x, y, 146, 4, 2, SC[i].col);
    rrectLine(x, y, 146, 72, 10, on ? SC[i].col : C_TRACK);
    textC(x + 73, y + 34, trEn(SC[i].tTr, SC[i].tEn), F_BODY_B, on ? SC[i].col : C_TEXT);
    textC(x + 73, y + 54, trEn(SC[i].sTr, SC[i].sEn), F_SMALL, on ? C_TEXT : C_MUTED);
  }
  rrect(10, 194, 146, 32, 8, C_ROW);
  textC(83, 215, trEn("< Önceki", "< Prev"), F_BODY_B, C_MUTED);
  rrect(164, 194, 146, 32, 8, C_ROW);
  textC(237, 215, trEn("Sonraki >", "Next >"), F_BODY_B, C_TEXT);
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
  if (items.isNull() || items.size() == 0) {
    rrect(60, 28, 250, 162, 8, C_PANEL);
    textC(185, 114, trEn("Downloads boş", "Downloads empty"), F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst it : items) {
      const int y = 28 + i * 41;
      const char* ext = jstr(it["ext"], "FILE");
      uint16_t ecol = C_CYAN;
      if (!strcmp(ext, "VID")) ecol = C_PURPLE;
      else if (!strcmp(ext, "PDF")) ecol = C_RED;
      else if (!strcmp(ext, "IMG")) ecol = C_GREEN;
      else if (!strcmp(ext, "ZIP")) ecol = C_AMBER;

      rrect(60, y, 250, 37, 7, C_PANEL);
      rrect(66, y + 8, 30, 21, 4, ecol);
      textC(81, y + 23, ext, F_LABEL, C_BG);
      textFit(102, y + 18, jstr(it["name"], "-"), F_BODY_B, C_TEXT, 164);
      textFit(102, y + 32, jstr(it["meta"], ""), F_SMALL, C_MUTED, 164);
      rrect(272, y + 7, 32, 23, 5, C_ROW_SEL);
      rrectLine(272, y + 7, 32, 23, 5, C_CYAN);
      textC(288, y + 23, "TG", F_LABEL, C_CYAN);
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

  for (int i = 0; i < total; i++) {
    const int y = 27 + i * 28;
    const bool ok = (C->checkMask & (1 << i)) != 0;
    const char* txt = (!customItems.isNull() && i < static_cast<int>(customItems.size()))
                      ? jstr(customItems[i], DEF_ITEMS[i]) : DEF_ITEMS[i];
    rrect(12, y, 296, 24, 6, ok ? C_ROW_SEL : C_PANEL);
    rrect(18, y + 4, 16, 16, 4, ok ? C_GREEN : C_TRACK);
    if (ok) textC(26, y + 16, "v", F_LABEL, C_BG);
    textFit(42, y + 17, txt, F_BODY, ok ? C_GREEN : C_TEXT, 258);
  }

  rrect(12, 199, 144, 31, 8, C_ROW);
  textC(84, 219, "Sıfırla", F_BODY_B, C_MUTED);
  rrect(164, 199, 144, 31, 8, C_ROW);
  textC(236, 219, "Sonraki >", F_BODY_B, C_TEXT);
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
  text(14, 21, L().renderTitle, F_LABEL, C_AMBER);
  textR(306, 21, jstr(r["elapsed"], "0:00"), F_MED, C_AMBER);

  clawdDraw(16, 46, 96, MOOD_WORKING, C->frame, C_AMBER, C_BG);

  textFit(128, 72, jstr(r["app"], "Render"), F_LARGE, C_TEXT, 178);
  const int gpuT = r["gpu_temp"] | 0;
  const int gpuP = r["gpu_pct"] | 0;
  const int vramP = r["vram_pct"] | 0;

  char buf[32];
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
  circle(18, 18, 4, C_CLAY);
  textFit(27, 23, jstr(live["project"], "-"), F_MED, C_TEXT, 220);
  textR(306, 22, jstr(live["elapsed"]), F_MONO, C_MUTED);
  textFit(14, 38, jstr(live["meta"]), F_SMALL, C_MUTED, 292);

  rrect(14, 45, 292, 46, 8, C_PANEL);
  const char* tag = jstr(live["tag"], "...");
  const int tw = textW(tag, F_LABEL) + 10;
  rrect(22, 52, tw, 14, 3, tagColor(tag));
  text(27, 63, tag, F_LABEL, C_BG);
  textFit(22 + tw + 7, 63, jstr(live["target"]), F_MONO, C_TEXT, 292 - tw - 22);
  textFit(22, 83, jstr(live["desc"]), F_BODY, C_MUTED, 276);

  text(14, 108, L().lastSteps, F_LABEL, C_MUTED);
  int y = 123;
  for (JsonObjectConst s : live["steps"].as<JsonArrayConst>()) {
    const char* st = jstr(s["tag"]);
    text(14, y, st, F_MONO, tagColor(st));
    const char* ago = jstr(s["ago"]);
    const int aw = textW(ago, F_MONO);
    textFit(56, y, jstr(s["text"]), F_MONO, C_TEXT, 250 - aw - 8);
    textR(306, y, ago, F_MONO, C_MUTED);
    y += 15;
    if (y > 170) break;
  }

  const int done = live["todo_done"] | 0, total = live["todo_total"] | 0;
  if (total > 0) {
    char t[24];
    snprintf(t, sizeof(t), L().tasksFmt, done, total);
    text(14, 214, t, F_SMALL, C_MUTED);
    bar(100, 208, 206, 6, done * 100 / total, C_CLAY, C_TRACK);
  }
  dots();
}

// ------------------------------------------------------------ ATTENTION
static void drawAttention() {
  JsonObjectConst a = g_state["attention"];
  const char* app = jstr(a["app"], "claude");
  topBar(L().attention, C_BG);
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
  text(14, 21, L().sessions, F_LABEL, C_MUTED);
  textR(306, 21, right, F_LABEL, C_MUTED);
  if (n == 0) {
    textC(160, 120, L().noSessions, F_BODY, C_MUTED);
    return;
  }
  // Show 4 rows, scrolled so the selection is visible.
  const int first = constrain(C->sel - 3, 0, max(0, n - 4));
  JsonArrayConst arr = g_state["sessions"];
  for (int i = first; i < min(n, first + 4); i++) {
    JsonObjectConst s = arr[i];
    const int y = 30 + (i - first) * 48;
    const bool sel = (i == C->sel);
    rrect(12, y, 296, 44, 8, sel ? C_ROW_SEL : C_ROW);
    rrectLine(12, y, 296, 44, 8, sel ? C_CLAY : C_ROW_LINE);
    circle(27, y + 22, 4, statusColor(jstr(s["status"])));
    const char* ago = jstr(s["ago"]);
    const int aw = textW(ago, F_MONO);
    textFit(40, y + 20, jstr(s["name"]), F_MED, C_TEXT, 250 - aw);
    char sub[64];
    snprintf(sub, sizeof(sub), "%s · %s", jstr(s["status_label"]), jstr(s["tool"]));
    textFit(40, y + 35, sub, F_SMALL, C_MUTED, 250 - aw);
    textR(298, y + 27, ago, F_MONO, C_MUTED);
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
  const int nameMax = 292 - toolW - chipW - 16;
  const char* name = jstr(s["name"]);
  textFit(14, 44, name, F_LARGE, C_TEXT, nameMax);
  const int nameW = min(textW(name, F_LARGE), nameMax);
  rrect(14 + nameW + 8, 33, chipW, 14, 3, statusColor(jstr(s["status"])));
  text(19 + nameW + 8, 44, label, F_LABEL, C_BG);
  textR(306, 43, tool, F_SMALL, C_MUTED);

  text(14, 63, L().request, F_LABEL, C_MUTED);
  textWrap(14, 78, jstr(s["prompt"], "-"), F_BODY, C_TEXT, 292, 14, 2);

  int x = 14;
  for (JsonArrayConst kv : s["stats"].as<JsonArrayConst>()) {
    rrect(x, 100, 69, 36, 6, C_PANEL);
    textFit(x + 6, 119, jstr(kv[0]), F_LARGE, C_TEXT, 60);
    textFit(x + 6, 131, jstr(kv[1]), F_SMALL, C_MUTED, 60);
    x += 74;
    if (x > 250) break;
  }

  text(14, 154, L().lastMessage, F_LABEL, C_MUTED);
  textWrap(14, 169, jstr(s["last"], "-"), F_BODY, C_SOFT, 292, 14, 4);
}

// ----------------------------------------------------------------- DONE
static void drawDone() {
  JsonObjectConst d = g_state["done"];
  const char* app = jstr(d["app"], "claude");
  mascotDraw(104, 22, 112, app, MOOD_HAPPY, C->frame, C_BG);
  textC(160, 160, L().done, F_XXL, C_GREEN);
  char line[96];
  const char* meta = jstr(d["meta"]);
  snprintf(line, sizeof(line), "%s%s%s", jstr(d["project"]), *meta ? " · " : "", meta);
  textC(160, 182, line, F_MONO, C_MUTED);
}

// ---------------------------------------------------------------- NIGHT
static void drawNight() {
  drawWeatherParticles(g_state["weather"]["code"] | 0, C->frame, 0, 0, 320, 240);
  textC(160, 42, C->clock, F_BODY, C_NIGHT_TXT);
  const char* hhmm = jstr(g_state["time"], "--:--");
  textC(160, 112, hhmm, F_CLOCK, C_NIGHT_TXT);
  char line[64] = "";
  int n = 0;
  for (JsonObjectConst l : g_state["limits"].as<JsonArrayConst>()) {
    char pct[8];
    fmtPct(pct, sizeof(pct), l["p5"].as<int>());
    n += snprintf(line + n, sizeof(line) - n, "%s%s %s", n ? " · " : "",
                  jstr(l["short"], jstr(l["name"])), pct);
    if (n >= static_cast<int>(sizeof(line)) - 1) break;
  }
  const int tw = textW(line, F_MONO);
  const int x0 = (W - (52 + 10 + tw)) / 2;
  clawdDraw(x0, 136, 52, MOOD_SLEEP, C->frame, C_NIGHT_CLD, C_BLACK);
  text(x0 + 62, 172, line, F_MONO, C_NIGHT_TXT);
}

// -------------------------------------------------------------- MESSAGE
static void drawMessage() {
  clawdDraw(124, 26, 72, MOOD_IDLE, C->frame, C_CLAY, C_BG);
  textC(160, 136, C->msgTitle, F_XL, C_TEXT);
  textWrap(24, 160, C->msgBody, F_BODY, C_MUTED, 272, 15, 4);
}

// Shared left-rail navigation + bottom voice/next strip for scrollable 4-row lists
static void drawScrollRail(const char* voiceLbl, uint16_t voiceBg, uint16_t voiceFg) {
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
  if (items.isNull() || items.size() == 0) {
    rrect(60, 28, 250, 162, 8, C_PANEL);
    textC(185, 114, "Telegram export bulunamadı", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst it : items) {
      const int y = 28 + i * 41;
      const char* ext = jstr(it["ext"], "DOC");
      rrect(60, y, 250, 37, 7, C_PANEL);
      rrect(66, y + 8, 30, 20, 4, exportBadgeColor(ext));
      textC(81, y + 22, ext, F_LABEL, C_BG);
      textFit(103, y + 17, jstr(it["name"], "-"), F_BODY_B, C_TEXT, 200);
      textFit(103, y + 32, jstr(it["meta"], ""), F_SMALL, C_MUTED, 200);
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
    rrect(14, 28, 292, 118, 10, C_PANEL);
    rrectLine(14, 28, 292, 118, 10, C_CLAY);
    text(26, 48, "Seçilen öğe:", F_LABEL, C_MUTED);
    rrect(234, 33, 64, 20, 5, C_ROW_SEL);
    textC(266, 47, "Yapıştır", F_LABEL, C_SOFT);
    textWrap(26, 68, C->clipPreview, F_BODY_B, C_TEXT, 268, 16, 3);
    textC(160, 134, "Bu öğeyi QR kod yapmak istiyor musunuz?", F_BODY_B, C_AMBER);

    rrect(16, 156, 138, 52, 10, rgb(0x163822));
    rrectLine(16, 156, 138, 52, 10, C_GREEN);
    textC(85, 188, "EVET · QR YAP", F_BODY_B, C_GREEN);

    rrect(166, 156, 138, 52, 10, rgb(0x32161A));
    rrectLine(166, 156, 138, 52, 10, C_RED);
    textC(235, 188, "HAYIR", F_BODY_B, C_RED);
    dots();
    return;
  }

  if (C->clipStage == 2) {
    topBar("PANO QR KOD", C_MUTED);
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
  if (items.isNull() || items.size() == 0) {
    rrect(60, 28, 250, 162, 8, C_PANEL);
    textC(185, 114, "Pano şu an boş", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst it : items) {
      const int y = 28 + i * 41;
      const char* hx = jstr(it["hex"]);
      const bool isUrl = it["url"] | false;
      const bool isPin = it["pin"] | false;
      rrect(60, y, 250, 37, 7, C_PANEL);
      if (*hx) {
        rrect(67, y + 7, 23, 23, 5, jcolor(it["hex"], C_CLAY));
        rrectLine(67, y + 7, 23, 23, 5, C_SOFT);
        textFit(98, y + 23, hx, F_MED, C_TEXT, 174);
      } else if (isPin) {
        rrect(67, y + 9, 28, 19, 4, C_AMBER);
        textC(81, y + 23, "PIN", F_LABEL, C_BG);
        textFit(102, y + 23, jstr(it["text"], "-"), F_BODY, C_TEXT, 170);
      } else if (isUrl) {
        rrect(67, y + 9, 30, 19, 4, C_ANTIGRAV);
        textC(82, y + 23, "URL", F_LABEL, C_BG);
        textFit(104, y + 23, jstr(it["text"], "-"), F_BODY, C_TEXT, 168);
      } else {
        textFit(70, y + 23, jstr(it["text"], "-"), F_BODY, C_TEXT, 202);
      }
      rrect(278, y + 9, 26, 19, 4, C_ROW_SEL);
      textC(291, y + 23, "QR", F_LABEL, C_CYAN);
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
  if(s==SCR_FORECAST){
    topBar("Hava Durumu",C_CYAN);
    JsonObjectConst other=g_state["weather2"];
    skyCard(g_state["weather"],7,other.isNull()?306:150);
    if(!other.isNull()) skyCard(other,163,150);
  }else if(s==SCR_ASSISTANT){
    topBar("Gemini  /  Handy",C_CYAN);
    bool on=g_state["listening"]|false;
    circle(160,96,51+int(3*sinf(millis()/220.f)),rgb(0x253659));
    circle(160,96,43,on?C_RED:rgb(0x5066CC));
    rrect(151,72,18,31,9,C_TEXT);
    rrectLine(145,85,30,24,11,C_TEXT);
    rect(159,109,3,10,C_TEXT);rect(151,118,19,2,C_TEXT);
    textC(160,172,on?"Bitir ve yapıştır":"Konuşmak için dokun",F_MED,C_TEXT);
    textC(160,192,"Yeni Chrome sekmesi",F_SMALL,C_MUTED);
  }else{
    topBar(s==SCR_FRAME?"Resim Çerçevesi":"Claude Radyo",C_CLAY);
    textC(160,112,s==SCR_FRAME?"Studio'dan klasör seç":"Canlı görüntü bekleniyor",F_BODY_B,C_TEXT);
    textC(160,142,s==SCR_FRAME?"Dokunarak sonraki kareye geç":"YouTube için dokun",F_BODY,C_MUTED);
  }
  text(12,221,"< Önceki",F_BODY_B,C_MUTED);textR(308,221,"Sonraki >",F_BODY_B,C_TEXT);
}

static void drawVoice() {
  topBar(L().voiceTitle, C_MUTED);
  JsonObjectConst v = g_state["voice"];
  const char* vst = jstr(v["state"], "idle");
  const bool rec = !strcmp(vst, "rec");
  const bool stt = !strcmp(vst, "stt");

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

// ------------------------------------------------------------------ FACE MENU
static void drawFaceMenu() {
  topBar(L().faceMenuTitle, C_MUTED);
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
  rrect(162, 194, 100, 32, 8, hwGetFlip180() ? rgb(0x2D2008) : C_ROW_SEL);
  rrectLine(162, 194, 100, 32, 8, hwGetFlip180() ? C_AMBER : C_TRACK);
  textC(212, 215, trEn("ÇEVİR 180°", "FLIP 180°"), F_LABEL, hwGetFlip180() ? C_AMBER : C_TEXT);
  rrect(268, 194, 42, 32, 8, C_ROW);
  textC(289, 215, ">", F_MED, C_TEXT);
}

// ------------------------------------------------------------------ EDIT TIMER
static void drawTimer() {
  const bool ssBusy = g_state["ss_busy"] | false;
  topBar(ssBusy ? "SS GÖNDERİLİYOR..." : L().timerTitle, ssBusy ? C_AMBER : C_MUTED);
  JsonObjectConst tm = g_state["timer"];
  const bool act = tm["active"] | false;

  rrect(10, 28, 300, 56, 8, C_PANEL);
  circle(24, 48, 5, act ? C_GREEN : C_IDLE);
  textFit(36, 52, jstr(tm["proj"], "Kurgu Bekleniyor"), F_MED, C_TEXT, 180);
  textFit(36, 70, jstr(tm["app"], "Premiere / AE / Resolve / PS"), F_SMALL, C_MUTED, 180);
  textR(300, 52, jstr(tm["cur"], "0 dk"), F_MED, act ? C_GREEN : C_TEXT);
  char todayBuf[28];
  snprintf(todayBuf, sizeof(todayBuf), "Bugün: %s", jstr(tm["today"], "0 dk"));
  textR(300, 72, todayBuf, F_SMALL, C_CLAY_LT);

  JsonArrayConst rows = tm["rows"].as<JsonArrayConst>();
  if (rows.isNull() || rows.size() == 0) {
    rrect(10, 90, 300, 96, 8, C_PANEL);
    textC(160, 142, "Bugün henüz kurgu kaydı yok", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst r : rows) {
      const int y = 90 + i * 33;
      rrect(10, y, 300, 29, 6, C_PANEL);
      rrect(16, y + 6, 26, 17, 4, C_CLAY);
      textC(29, y + 18, jstr(r["a"], "ED"), F_LABEL, C_BG);
      textFit(48, y + 19, jstr(r["p"], "-"), F_BODY, C_TEXT, 176);
      textR(300, y + 19, jstr(r["t"], "0 dk"), F_BODY_B, C_SOFT);
      if (++i >= 3) break;
    }
  }

  rrect(10, 194, 94, 34, 8, C_ROW);
  textC(57, 216, "< Önceki", F_LABEL, C_MUTED);
  rrect(110, 194, 100, 34, 8, ssBusy ? C_AMBER : C_ROW_SEL);
  rrectLine(110, 194, 100, 34, 8, C_CLAY);
  textC(160, 216, ssBusy ? "ATILIYOR..." : "SS -> TG", F_BODY_B, ssBusy ? C_BG : C_CLAY_LT);
  rrect(216, 194, 94, 34, 8, C_ROW);
  textC(263, 216, "Sonraki >", F_LABEL, C_TEXT);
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

  rrect(10, 28, 70, 42, 8, C_PANEL);  textC(45, 54, "-15s", F_BODY_B, C_TEXT);
  rrect(86, 28, 70, 42, 8, C_PANEL);  textC(121, 54, "+15s", F_BODY_B, C_TEXT);
  rrect(162, 28, 70, 42, 8, C_PANEL); textC(197, 54, "+1dk", F_BODY_B, C_TEXT);
  rrect(238, 28, 72, 42, 8, C_ROW_SEL);
  rrectLine(238, 28, 72, 42, 8, C_CLAY);
  textC(274, 54, TARGET_BTN[ti], F_BODY_B, C_CLAY_LT);

  rrect(10, 76, 300, 112, 10, C_PANEL);
  char line1[48];
  snprintf(line1, sizeof(line1), "Süre: %d:%02d (%d sn) · %s", sec / 60, sec % 60, sec, TARGET_LBL[ti]);
  textC(160, 96, line1, F_BODY, C_MUTED);

  const int totalKbps = static_cast<int>((mb * 8192.0f * 0.96f) / sec);
  const int vKbps = max(300, totalKbps - 128);
  char rate[40];
  snprintf(rate, sizeof(rate), "%.1f Mbps  (%d kbps)", vKbps / 1000.0f, vKbps);
  textC(160, 128, rate, F_LARGE, C_GREEN);

  char f1[48], f2[48];
  snprintf(f1, sizeof(f1), "24fps: %d kare · 25fps: %d kare", sec * 24, sec * 25);
  snprintf(f2, sizeof(f2), "30fps: %d kare · 60fps: %d kare", sec * 30, sec * 60);
  textC(160, 153, f1, F_SMALL, C_SOFT);
  textC(160, 173, f2, F_SMALL, C_CYAN);

  rrect(10, 194, 94, 34, 8, C_ROW);
  textC(57, 216, "< Önceki", F_LABEL, C_MUTED);
  rrect(110, 194, 100, 34, 8, C_ROW_SEL);
  textC(160, 216, "Sıfırla 60s", F_LABEL, C_TEXT);
  rrect(216, 194, 94, 34, 8, C_ROW);
  textC(263, 216, "Sonraki >", F_LABEL, C_TEXT);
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
  const int w = textW(C->toast, F_BODY_B) + 28;
  if(w>312 && !strncmp(C->toast,"Medya: ",7)){
    rrect(3,186,314,30,12,C_TEXT);
    int elapsed=constrain((int)(millis()-mediaToastStart),0,2000);
    int shift=(w-312)*constrain(elapsed-180,0,1640)/1640;
    text(16-shift,206,C->toast,F_BODY_B,C_BG);
    rect(3,193,9,18,C_TEXT);rect(308,193,9,18,C_TEXT);
    return;
  }
  const int x = (W - w) / 2;
  rrect(x, 186, w, 30, 15, C_TEXT);
  textC(160, 206, C->toast, F_BODY_B, C_BG);
}

static void drawVoiceBanner() {
  JsonObjectConst v = g_state["voice"];
  if (v.isNull()) return;
  const char* st = jstr(v["state"]);
  if (!strcmp(st, "rec")) {
    char b[32];
    snprintf(b, sizeof(b), "SES KAYITTA · %ds", v["sec"] | 0);
    rrect(76, 4, 168, 20, 6, C_RED);
    textC(160, 18, b, F_LABEL, C_TEXT);
  } else if (!strcmp(st, "stt")) {
    rrect(72, 4, 176, 20, 6, C_AMBER);
    textC(160, 18, "WHISPER YAZIYOR...", F_LABEL, C_BG);
  }
}

static void drawAll() {
  drawCurrent();
  drawVoiceBanner();
  drawToast();
}

void uiBegin(TFT_eSPI& tft) { gfx::begin(tft); }

void uiRender(const UiCtx& ctx) {
  C = &ctx;
  uint16_t bg = C_BG;
  if (ctx.screen == SCR_ATTENTION) bg = C_CLAY;
  if (ctx.screen == SCR_SIGN) bg = signBgColor(effectiveSignMode(ctx));
  if (ctx.screen == SCR_NIGHT) bg = C_BLACK;
  if (ctx.screen == SCR_FACE) bg = faceThemeBg(ctx.faceTheme);
  gfx::frame(bg, drawAll);
}
