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
  // Card 1: CPU (% + °C)
  rrect(12, 28, 144, 62, 8, C_PANEL);
  text(22, 43, "CPU", F_LABEL, C_MUTED);
  textFit(58, 43, jstr(pc["fg"], "-"), F_SMALL, C_CYAN, 90);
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

  // Network Speed Row: Download & Upload
  rrect(12, 156, 296, 28, 7, C_PANEL);
  text(20, 174, "AĞ", F_LABEL, C_MUTED);
  rrect(44, 162, 22, 15, 3, rgb(0x183422));
  textC(55, 173, "DL", F_LABEL, C_GREEN);
  textFit(70, 174, dl, F_BODY_B, C_TEXT, 96);
  rrect(172, 162, 22, 15, 3, rgb(0x162C3D));
  textC(183, 173, "UL", F_LABEL, C_CYAN);
  textFit(198, 174, ul, F_BODY_B, C_TEXT, 102);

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
static void drawMacros() {
  JsonObjectConst mac = g_state["macros"];
  const int page = mac["page"] | 0;
  const int pages = max(1, mac["pages"] | 1);
  const int cols = constrain(mac["cols"] | 3, 2, 4);
  const int rows = constrain(mac["rows"] | 2, 2, 3);
  char hdr[40];
  if (pages > 1) snprintf(hdr, sizeof(hdr), "%s %d/%d · %s", L().macros, page + 1, pages, jstr(mac["app"], "GENEL"));
  else snprintf(hdr, sizeof(hdr), "%s · %s", L().macros, jstr(mac["app"], "GENEL"));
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
    rrect(x, y, bw, bh, 8, hit ? kcol : C_PANEL);
    rrect(x, y, bw, 4, 2, hit ? C_TEXT : kcol);
    rrectLine(x, y, bw, bh, 8, hit ? C_TEXT : C_TRACK);
    textFit(x + 4, y + (bh / 2) + 5, lbl, font, hit ? C_BG : C_TEXT, bw - 8);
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

// ------------------------------------------------------------------ SIGN (10 variations)
struct SignPreset {
  const char* title;
  const char* sub;
  uint16_t bg;
  uint16_t accent;
  Mood mood;
};

static const SignPreset SIGN_PRESETS[10] = {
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
};

static uint8_t effectiveSignMode(const UiCtx& ctx) {
  return (g_state["mic"] | false) ? 2 : (ctx.signMode % 10);
}

static uint16_t signBgColor(uint8_t m) {
  return SIGN_PRESETS[m % 10].bg;
}

static void drawSign() {
  const uint8_t m = effectiveSignMode(*C);
  const SignPreset& sp = SIGN_PRESETS[m];
  const char* sub = (m == 2 && (g_state["mic"] | false)) ? "MİKROFON AÇIK · SESSİZ OLUN!" : sp.sub;

  char hdr[28];
  snprintf(hdr, sizeof(hdr), "%s %d/10", L().signTitle, m + 1);
  topBar(hdr, C_SOFT);
  rrectLine(14, 28, 292, 174, 12, sp.accent);
  clawdDraw(133, 36, 54, sp.mood, C->frame, C_CLAY, sp.bg);
  textC(160, 130, sp.title, F_XXL, sp.accent);
  textC(160, 160, sub, F_BODY_B, C_TEXT);
  textC(160, 218, "Ortaya dokun: değiştir · Sağ: sonraki", F_SMALL, C_SOFT);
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
  textC(249, 215, "Sonraki >", F_LABEL, C_TEXT);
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

// ------------------------------------------------------------------ CLIPBOARD
static void drawClipboard() {
  JsonObjectConst cl = g_state["clipboard"];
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
      rrect(60, y, 250, 37, 7, C_PANEL);
      if (*hx) {
        rrect(67, y + 7, 23, 23, 5, jcolor(it["hex"], C_CLAY));
        rrectLine(67, y + 7, 23, 23, 5, C_SOFT);
        textFit(98, y + 23, hx, F_MED, C_TEXT, 204);
      } else {
        textFit(70, y + 23, jstr(it["text"], "-"), F_BODY, C_TEXT, 230);
      }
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

// ------------------------------------------------------------------ VOICE IDEAS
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
    rrect(10, 112, 300, 76, 8, C_PANEL);
    textC(160, 155, "Henüz sesli fikir kaydı yok", F_BODY, C_MUTED);
  } else {
    int i = 0;
    for (JsonObjectConst nt : notes) {
      const int y = 112 + i * 26;
      rrect(10, y, 300, 23, 5, C_PANEL);
      text(16, y + 16, jstr(nt["t"], "--:--"), F_LABEL, C_CLAY_LT);
      textFit(56, y + 16, jstr(nt["txt"], "-"), F_SMALL, C_TEXT, 248);
      if (++i >= 3) break;
    }
  }

  rrect(10, 195, 146, 31, 8, C_ROW);
  textC(83, 215, "< Önceki", F_BODY_B, C_MUTED);
  rrect(164, 195, 146, 31, 8, C_ROW);
  textC(237, 215, "Sonraki >", F_BODY_B, C_TEXT);
}

// ------------------------------------------------------------------ FACE MENU
static void drawFaceMenu() {
  topBar(L().faceMenuTitle, C_MUTED);
  for (uint8_t i = 0; i < FACE_THEME_COUNT; i++) {
    const int col = i % 3;
    const int row = i / 3;
    const int x = 10 + col * 102;
    const int y = 30 + row * 78;
    const bool cur = (i == C->faceTheme);
    const uint16_t bg = faceThemeBg(i);
    rrect(x, y, 96, 70, 10, bg);
    rrectLine(x, y, 96, 70, 10, cur ? C_TEXT : C_TRACK);
    rrect(x + 6, y + 44, 84, 20, 5, rgb(0x141413));
    textFit(x + 10, y + 58, faceThemeName(i), F_LABEL, cur ? C_CLAY_LT : C_TEXT, 76);
  }
  rrect(10, 194, 146, 32, 8, C_ROW);
  textC(83, 215, "< Önceki", F_BODY_B, C_MUTED);
  rrect(164, 194, 146, 32, 8, C_ROW);
  textC(237, 215, "Sonraki >", F_BODY_B, C_TEXT);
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

// ----------------------------------------------------------------------
static void drawCurrent() {
  switch (C->screen) {
    case SCR_HOME:        drawHome(); break;
    case SCR_PC:          drawPc(); break;
    case SCR_ANTIGRAVITY: drawAntigravity(); break;
    case SCR_AGENDA:      drawAgenda(); break;
    case SCR_LIMITS:    drawLimits(); break;
    case SCR_MUSIC:     musicDraw(C->clock, C->dotCount, C->dotActive, C->autoRotate); break;
    case SCR_MACROS:    drawMacros(); break;
    case SCR_TIMER:     drawTimer(); break;
    case SCR_CALC:      drawCalc(); break;
    case SCR_VOICE:     drawVoice(); break;
    case SCR_EXPORTS:   drawExports(); break;
    case SCR_CLIPBOARD: drawClipboard(); break;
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
