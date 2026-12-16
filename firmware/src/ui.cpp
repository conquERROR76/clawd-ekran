// Every screen of the device. Layouts follow the design canvas 1:1
// (320x240, coordinates in pixels, text y = baseline).
#include "ui.h"
#include "config.h"
#include "data.h"
#include "face.h"
#include "gfx.h"
#include "lang.h"
#include "music.h"

using namespace gfx;

static const UiCtx* C = nullptr;  // context of the frame being drawn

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
  text(14, 21, left, F_LABEL, color);
  textR(306, 21, C->clock, F_LABEL, color);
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

// ----------------------------------------------------------------- HOME
static void drawHome() {
  topBar(C->status, C_MUTED);
  JsonObjectConst home = g_state["home"];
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
  clawdDraw(18, 38, 102, C->mood, C->frame, C_CLAY, C_BG, &gear);

  textFit(138, 88, jstr(home["title"], L().idle), F_XXL, C_TEXT, 168);
  textFit(138, 107, jstr(home["project"]), F_MONO, C_CLAY_LT, 168);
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

// --------------------------------------------------------------- LIMITS
static void drawLimits() {
  topBar(L().limits, C_MUTED);
  JsonArrayConst lims = g_state["limits"].as<JsonArrayConst>();
  const int count = lims.isNull() ? 0 : lims.size();

  if (count >= 3) {
    // 3-provider stacked cards: Claude, Antigravity, ChatGPT/Codex (5h + Weekly)
    int cy = 28;
    int idx = 0;
    for (JsonObjectConst l : lims) {
      const uint16_t col = jcolor(l["color"], C_CLAY);
      rrect(12, cy, 296, 60, 8, C_PANEL);
      circle(24, cy + 13, 4, col);
      textFit(33, cy + 17, jstr(l["name"]), F_BODY_B, C_TEXT, 145);

      const int p5 = l["p5"] | -1;
      const int pw = l["pw"] | -1;
      char s5[8], sw[8];
      if (p5 < 0) strlcpy(s5, "--", sizeof(s5)); else fmtPct(s5, sizeof(s5), p5);
      if (pw < 0) strlcpy(sw, "--", sizeof(sw)); else fmtPct(sw, sizeof(sw), pw);

      // Reset times right-aligned on header row
      textR(300, cy + 16, jstr(l["r5"], "-"), F_SMALL, C_MUTED);

      // Row 1: 5-hour bar
      text(22, cy + 35, L().fiveShort, F_LABEL, C_MUTED);
      bar(48, cy + 29, 128, 6, p5 < 0 ? 0 : p5, col, C_TRACK);
      text(182, cy + 36, s5, F_LABEL, p5 < 0 ? C_MUTED : C_TEXT);

      // Row 2: Weekly bar
      text(22, cy + 52, "7g", F_LABEL, C_MUTED);
      bar(48, cy + 46, 128, 6, pw < 0 ? 0 : pw, col, C_TRACK);
      text(182, cy + 53, sw, F_LABEL, pw < 0 ? C_MUTED : C_TEXT);
      textR(300, cy + 52, jstr(l["rw"], ""), F_SMALL, C_MUTED);

      cy += 65;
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
  char hdr[36];
  snprintf(hdr, sizeof(hdr), "PC · %s", jstr(pc["gpu_name"], "GPU"));
  topBar(hdr, C_MUTED);

  const int cpu  = pc["cpu_pct"] | 0;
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
  const bool mic = g_state["mic"] | false;

  char val[24];
  // Card 1: CPU
  rrect(12, 30, 144, 70, 8, C_PANEL);
  text(22, 46, "CPU", F_LABEL, C_MUTED);
  textFit(64, 46, jstr(pc["fg"], "-"), F_SMALL, C_CYAN, 84);
  snprintf(val, sizeof(val), "%%%d", cpu);
  text(22, 74, val, F_XL, C_TEXT);
  bar(22, 84, 124, 6, cpu, thermColor(cpu, 70, 90), C_TRACK);

  // Card 2: GPU Temp + Load
  rrect(164, 30, 144, 70, 8, C_PANEL);
  text(174, 46, "GPU", F_LABEL, C_MUTED);
  snprintf(val, sizeof(val), "%%%d", gpuP);
  textR(298, 46, val, F_LABEL, C_SOFT);
  snprintf(val, sizeof(val), "%d C", gpuT);
  text(174, 74, val, F_XL, thermColor(gpuT, 75, 86));
  bar(174, 84, 124, 6, gpuP, thermColor(gpuP, 75, 92), C_TRACK);

  // Card 3: VRAM
  rrect(12, 106, 144, 70, 8, C_PANEL);
  text(22, 122, "VRAM", F_LABEL, C_MUTED);
  snprintf(val, sizeof(val), "%%%d", vramP);
  textR(146, 122, val, F_LABEL, C_SOFT);
  snprintf(val, sizeof(val), "%.1f/%.0f GB", vUsed, vTot);
  textFit(22, 149, val, F_MED, C_TEXT, 124);
  bar(22, 160, 124, 6, vramP, thermColor(vramP, 78, 92), C_TRACK);

  // Card 4: RAM
  rrect(164, 106, 144, 70, 8, C_PANEL);
  text(174, 122, "RAM", F_LABEL, C_MUTED);
  snprintf(val, sizeof(val), "%%%d", ramP);
  textR(298, 122, val, F_LABEL, C_SOFT);
  snprintf(val, sizeof(val), "%.1f/%.0f GB", rUsed, rTot);
  textFit(174, 149, val, F_MED, C_TEXT, 124);
  bar(174, 160, 124, 6, ramP, thermColor(ramP, 78, 92), C_TRACK);

  // Bottom Disk C: + Mic ON-AIR badge
  rrect(12, 182, 296, 38, 8, C_PANEL);
  const uint16_t dCol = (diskFree > 0 && diskFree < 15) ? C_RED : ((diskFree > 0 && diskFree < 25) ? C_AMBER : C_CYAN);
  snprintf(val, sizeof(val), "Disk C: %d GB boş", diskFree);
  text(22, 198, val, F_BODY_B, dCol);
  if (mic) {
    rrect(226, 188, 74, 14, 3, C_RED);
    textC(263, 199, "MİK AÇIK", F_LABEL, C_TEXT);
  } else {
    snprintf(val, sizeof(val), "%%%d dolu", diskP);
    textR(298, 198, val, F_SMALL, C_MUTED);
  }
  bar(22, 206, 276, 6, diskP, dCol, C_TRACK);
  dots();
}

// ---------------------------------------------------------------- MACROS
static void drawMacros() {
  JsonObjectConst mac = g_state["macros"];
  char hdr[36];
  snprintf(hdr, sizeof(hdr), "%s · %s", L().macros, jstr(mac["app"], "GENEL"));
  topBar(hdr, C_MUTED);

  JsonArrayConst keys = mac["keys"].as<JsonArrayConst>();
  static const char* FALLBACK[6] = {"Oynat/Dur", "Sonraki", "Sessiz", "Ekran Al", "Kaydet", "Geri Al"};
  for (int i = 0; i < 6; i++) {
    const int col = i % 3;
    const int row = i / 3;
    const int x = 12 + col * 101;
    const int y = 32 + row * 78;
    const bool hit = (i == C->macroFlash);
    rrect(x, y, 94, 70, 10, hit ? C_CLAY : C_PANEL);
    rrectLine(x, y, 94, 70, 10, hit ? C_TEXT : C_TRACK);
    char num[4];
    snprintf(num, sizeof(num), "%d", i + 1);
    text(x + 8, y + 16, num, F_LABEL, hit ? C_BG : C_MUTED);
    const char* lbl = (!keys.isNull() && i < static_cast<int>(keys.size())) ? jstr(keys[i], FALLBACK[i]) : FALLBACK[i];
    textC(x + 47, y + 46, lbl, F_BODY_B, hit ? C_BG : C_TEXT);
  }

  rrect(12, 194, 144, 34, 8, C_ROW);
  textC(84, 216, "< Önceki", F_BODY_B, C_MUTED);
  rrect(164, 194, 144, 34, 8, C_ROW);
  textC(236, 216, "Sonraki >", F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------- CHECKLIST
static void drawChecklist() {
  static const char* ITEMS[6] = {
    "Ses & LUFS / patlama yok",
    "Gren / noise KAPALI",
    "FPS & Çözünürlük doğru",
    "Safe-zone & altyazı temiz",
    "Retake / siyah kare yok",
    "Final yedek & Telegram",
  };
  int done = 0;
  for (int i = 0; i < 6; i++) if (C->checkMask & (1 << i)) done++;

  char hdr[28];
  snprintf(hdr, sizeof(hdr), "%s (%d/6)", L().checklist, done);
  topBar(hdr, done == 6 ? C_GREEN : C_MUTED);

  for (int i = 0; i < 6; i++) {
    const int y = 27 + i * 28;
    const bool ok = (C->checkMask & (1 << i)) != 0;
    rrect(12, y, 296, 24, 6, ok ? C_ROW_SEL : C_PANEL);
    rrect(18, y + 4, 16, 16, 4, ok ? C_GREEN : C_TRACK);
    if (ok) textC(26, y + 16, "v", F_LABEL, C_BG);
    textFit(42, y + 17, ITEMS[i], F_BODY, ok ? C_GREEN : C_TEXT, 258);
  }

  rrect(12, 199, 144, 31, 8, C_ROW);
  textC(84, 219, "Sıfırla", F_BODY_B, C_MUTED);
  rrect(164, 199, 144, 31, 8, C_ROW);
  textC(236, 219, "Sonraki >", F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------------ SIGN
static uint8_t effectiveSignMode(const UiCtx& ctx) {
  return (g_state["mic"] | false) ? 2 : (ctx.signMode % 4);
}

static uint16_t signBgColor(uint8_t m) {
  if (m == 0) return rgb(0x13263E);  // Derin Odak (buz mavisi koyu)
  if (m == 1) return rgb(0x2D2008);  // Render (endustriyel kehribar)
  if (m == 2) return rgb(0x5A0F18);  // ON AIR (koyu kirmizi)
  return rgb(0x122E1C);              // Musait (yesil)
}

static void drawSign() {
  const uint8_t m = effectiveSignMode(*C);
  uint16_t accent = C_CYAN;
  const char* big = "DERİN ODAK";
  const char* sub = "Kulaklık takılı · Odaklanıyorum";
  if (m == 1) {
    accent = C_AMBER;
    big = "RENDER ALIYOR";
    sub = "FİŞE DOKUNMA!";
  } else if (m == 2) {
    accent = C_RED;
    big = "ON AIR";
    sub = (g_state["mic"] | false) ? "MİKROFON AÇIK · SESSİZ" : "KAYITTA · SESSİZ OLUN";
  } else if (m == 3) {
    accent = C_GREEN;
    big = "MÜSAİT";
    sub = "Mola · Konuşabiliriz";
  }

  topBar(L().signTitle, C_SOFT);
  rrectLine(14, 40, 292, 144, 12, accent);
  textC(160, 108, big, F_XXL, accent);
  textC(160, 142, sub, F_MED, C_TEXT);
  textC(160, 214, "Ortaya dokun: değiştir · Sağ: çık", F_SMALL, C_SOFT);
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
    rrect(12, 176, 296, 36, 8, rgb(0x163020));
    textC(160, 199, tip, F_BODY_B, C_GREEN);
  } else {
    rrect(12, 176, 296, 36, 8, C_PANEL);
    textC(160, 199, "Render / Export devam ediyor...", F_BODY, C_MUTED);
  }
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
  topBar(L().attention, C_BG);
  clawdDraw(14, 66, 92, MOOD_WAITING, C->frame, C_BG, C_CLAY);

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
  clawdDraw(104, 22, 112, MOOD_HAPPY, C->frame, C_CLAY, C_BG);
  textC(160, 160, L().done, F_XXL, C_GREEN);
  char line[96];
  const char* meta = jstr(d["meta"]);
  snprintf(line, sizeof(line), "%s%s%s", jstr(d["project"]), *meta ? " · " : "", meta);
  textC(160, 182, line, F_MONO, C_MUTED);
}

// ---------------------------------------------------------------- NIGHT
static void drawNight() {
  // C->clock may be "16 Ara Çar · 14:58"; extract trailing HH:MM for giant numeric font
  const size_t clen = strlen(C->clock);
  const char* hhmm = (clen >= 5) ? (C->clock + clen - 5) : C->clock;
  if (clen > 8) {
    char dateOnly[32];
    size_t dlen = min<size_t>(clen - 7, sizeof(dateOnly) - 1);
    memcpy(dateOnly, C->clock, dlen);
    dateOnly[dlen] = 0;
    textC(160, 42, dateOnly, F_BODY, C_NIGHT_TXT);
  }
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

// ----------------------------------------------------------------------
static void drawCurrent() {
  switch (C->screen) {
    case SCR_HOME:      drawHome(); break;
    case SCR_PC:        drawPc(); break;
    case SCR_AGENDA:    drawAgenda(); break;
    case SCR_LIMITS:    drawLimits(); break;
    case SCR_MUSIC:     musicDraw(C->clock, C->dotCount, C->dotActive, C->autoRotate); break;
    case SCR_MACROS:    drawMacros(); break;
    case SCR_CHECKLIST: drawChecklist(); break;
    case SCR_SIGN:      drawSign(); break;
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
  const int x = (W - w) / 2;
  rrect(x, 186, w, 30, 15, C_TEXT);
  textC(160, 206, C->toast, F_BODY_B, C_BG);
}

static void drawAll() {
  drawCurrent();
  drawToast();
}

void uiBegin(TFT_eSPI& tft) { gfx::begin(tft); }

void uiRender(const UiCtx& ctx) {
  C = &ctx;
  uint16_t bg = C_BG;
  if (ctx.screen == SCR_ATTENTION) bg = C_CLAY;
  if (ctx.screen == SCR_SIGN) bg = signBgColor(effectiveSignMode(ctx));
  if (ctx.screen == SCR_NIGHT) bg = C_BLACK;
  if (ctx.screen == SCR_FACE) bg = C_CLAY;
  gfx::frame(bg, drawAll);
}
