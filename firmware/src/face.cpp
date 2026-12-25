#include "face.h"
#include "config.h"
#include "data.h"
#include "gfx.h"

// The screen is a grid of 8 px "pixels": 40 x 30.
static constexpr int U = 8;
static constexpr uint16_t EYE = rgb(0x141413);

static uint8_t g_theme = 0;

void faceSetTheme(uint8_t idx) { g_theme = idx % FACE_THEME_COUNT; }
uint8_t faceGetTheme() { return g_theme; }

const char* faceThemeName(uint8_t idx) {
  static const char* NAMES[FACE_THEME_COUNT] = {
    "Klasik Clawd", "Antigravity", "Codex", "T3 Code",
    "Video Kurgu", "Grafik", "Tarayıcı",
    "Neko-chan", "Hoshino", "Akane", "Retro B-MO", "Cyber Visor"
  };
  return NAMES[idx % FACE_THEME_COUNT];
}

uint16_t faceThemeBg(uint8_t idx) {
  static const uint16_t BGS[FACE_THEME_COUNT] = {
    C_CLAY,         // 0: Klasik Clawd
    rgb(0x13203A),  // 1: Antigravity & Gemini (Google dark navy)
    rgb(0x162442),  // 2: Codex / ChatGPT
    rgb(0x261347),  // 3: T3 Code (Violet terminal)
    rgb(0x231942),  // 4: Video Kurgu
    rgb(0x0B2447),  // 5: Grafik Tasarım
    rgb(0x1A3478),  // 6: Tarayıcı
    rgb(0xF9C6D0),  // 7: Neko-chan
    rgb(0x9B87F5),  // 8: Hoshino
    rgb(0xE57A84),  // 9: Akane
    rgb(0x63C5A8),  // 10: Retro B-MO
    rgb(0x141418)   // 11: Cyber Visor
  };
  return BGS[idx % FACE_THEME_COUNT];
}

uint8_t faceThemeForApp(const char* app) {
  if (!app || !*app) return 0;
  if (!strcmp(app, "antigravity") || !strcmp(app, "gemini")) return 1;
  if (!strcmp(app, "codex") || !strcmp(app, "chatgpt")) return 2;
  if (!strcmp(app, "t3code") || !strcmp(app, "cursor")) return 3;
  if (!strcmp(app, "video")) return 4;
  if (!strcmp(app, "design")) return 5;
  if (!strcmp(app, "browser")) return 6;
  return 0;  // claude / default
}

bool faceIsAiTheme(uint8_t idx) {
  return (idx % FACE_THEME_COUNT) <= 3;  // Strictly Claude, Antigravity, Codex, T3 Code
}

enum Look : uint8_t { L_OPEN, L_BLINK, L_FOCUS, L_WIDE, L_HAPPY, L_WINK, L_HEARTS, L_SLEEP, L_AI_DONE };

static struct {
  Look look = L_OPEN;
  float dx = 0, dy = 0;
  bool spark = false;
  int z = 0;
  uint32_t tick = 0;
} f;

static Look idlePose = L_OPEN;
static float idleDx = 0, idleDy = 0;
static uint32_t poseUntil = 0, nextBlink = 0, blinkUntil = 0;

static uint32_t rnd(uint32_t a, uint32_t b) { return a + esp_random() % (b - a + 1); }
static bool eq(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }

static void pickIdlePose(uint32_t now) {
  const uint32_t r = esp_random() % 100;
  idleDx = idleDy = 0;
  if (idlePose != L_OPEN || r < 45) {
    idlePose = L_OPEN;
    if (r % 3 == 1) idleDx = (esp_random() & 1) ? 3 : -3;
    else if (r % 3 == 2) idleDy = -2;
    poseUntil = now + rnd(3000, 7000);
  } else if (r < 65) {
    idlePose = L_HAPPY;
    poseUntil = now + rnd(1800, 3000);
  } else if (r < 80) {
    idlePose = L_WINK;
    poseUntil = now + 900;
  } else if (r < 92) {
    idlePose = L_HEARTS;
    poseUntil = now + rnd(1800, 2600);
  } else {
    idlePose = L_WIDE;
    poseUntil = now + 1200;
  }
}

void faceUpdate(Mood mood, bool happy, bool aiDone, bool night, uint32_t now) {
  f.dx = f.dy = 0;
  f.spark = false;
  f.tick = now / 280;

  if (night) {
    f.look = L_SLEEP;
    f.z = (now / 900) % 3;
    return;
  }
  if (aiDone && faceIsAiTheme(g_theme)) {
    f.look = L_AI_DONE;
    f.dy = ((now / 260) % 2) ? -1.0f : 0.2f;
    f.spark = ((now / 260) % 2) == 0;
    return;
  }
  if (happy || mood == MOOD_HAPPY) {
    f.look = L_HAPPY;
    f.dy = ((now / 300) % 2) ? -1 : 0;
    return;
  }
  if (now >= nextBlink) {
    blinkUntil = now + 300;
    nextBlink = now + rnd(2500, 6000);
  }
  const bool blinking = now < blinkUntil;

  if (mood == MOOD_WAITING) {
    f.look = blinking ? L_BLINK : L_WIDE;
    return;
  }
  if (mood == MOOD_WORKING) {
    f.look = blinking ? L_BLINK : L_FOCUS;
    f.dx = sinf(now / 1100.0f) * 3.0f;
    f.dy = 1;
    f.spark = (now / 280) % 4 == 0;
    return;
  }
  if (now >= poseUntil) pickIdlePose(now);
  f.look = idlePose;
  f.dx = idleDx;
  f.dy = idleDy;
  if (blinking && (idlePose == L_OPEN || idlePose == L_WIDE)) f.look = L_BLINK;
  if (idlePose == L_HAPPY) f.dy = ((now / 300) % 2) ? -1 : 0;
}

static void block(float x, float y, float w, float h, uint16_t c) {
  const bool port = gfx::isPortrait();
  const float sx = port ? 6.0f : static_cast<float>(U);
  const float sy = static_cast<float>(U);
  const int oy = port ? 40 : 0;
  const int x0 = lroundf(x * sx);
  int y0 = lroundf(y * sy) + oy;
  const int y1 = lroundf((y + h) * sy) + oy;
  if (port && y <= 0.05f && h >= 2.0f && w >= 9.5f) y0 = 0;
  const int bw = static_cast<int>(lroundf((x + w) * sx)) - x0;
  gfx::rect(x0, y0, max(1, bw), max(1, y1 - y0), c);
}

static void visorFrame(float x, float y, float w, float h, int r, uint16_t c) {
  const bool port = gfx::isPortrait();
  const float sx = port ? 6.0f : static_cast<float>(U);
  const float sy = static_cast<float>(U);
  const int oy = port ? 40 : 0;
  const int x0 = lroundf(x * sx);
  const int y0 = lroundf(y * sy) + oy;
  gfx::rrectLine(x0, y0, lroundf((x + w) * sx) - x0, lroundf((y + h) * sy) + oy - y0, r, c);
}

static void eyePair(float w, float h, float dx, float dy, uint16_t col = EYE) {
  block(13 - w / 2 + dx, 14 - h / 2 + dy, w, h, col);
  block(27 - w / 2 + dx, 14 - h / 2 + dy, w, h, col);
}

static void caret(float cx, float cy, uint16_t col = EYE) {
  block(cx - 3, cy, 2, 2, col);
  block(cx - 1, cy - 2, 2, 2, col);
  block(cx + 1, cy, 2, 2, col);
}

static void heart(float cx, float cy) {
  static const char* rows[] = {".XX.XX.", "XXXXXXX", "XXXXXXX", ".XXXXX.", "..XXX..", "...X..."};
  for (int r = 0; r < 6; r++)
    for (int c = 0; c < 7; c++)
      if (rows[r][c] == 'X') block(cx - 3.5f + c, cy - 3 + r, 1, 1, EYE);
}

static void drawAiDoneBadge() {
  // Crisp green glowing badge + pixel checkmark in upper-right so AI chat completion is unmistakable
  const uint16_t bgCol = (f.tick % 2) ? rgb(0x16A34A) : rgb(0x22C55E);
  block(32.5f, 1.5f, 6.0f, 6.0f, bgCol);
  block(33.2f, 2.2f, 4.6f, 4.6f, rgb(0x0B2918));
  // Pixel checkmark inside badge
  block(33.8f, 4.5f, 1.0f, 1.2f, rgb(0x4ADE80));
  block(34.6f, 5.2f, 1.0f, 1.2f, rgb(0x4ADE80));
  block(35.4f, 4.2f, 1.0f, 1.4f, rgb(0x4ADE80));
  block(36.2f, 3.0f, 1.0f, 1.6f, rgb(0x4ADE80));
  // Celebratory stars left/right
  const uint16_t st = (f.tick % 2) ? C_AMBER : rgb(0x4ADE80);
  block(2.0f, 2.5f, 1.4f, 1.4f, st);
  block(4.5f, 5.0f, 1.0f, 1.0f, C_TEXT);
}

static void drawVisorEyes(float cx1, float cx2, float cy, uint16_t col, uint16_t happyCol) {
  if (f.look == L_AI_DONE) {
    caret(cx1, cy - 0.5f + f.dy, happyCol);
    caret(cx2, cy - 0.5f + f.dy, happyCol);
    return;
  }
  switch (f.look) {
    case L_OPEN:
      block(cx1 - 2.2f + f.dx * 0.4f, cy - 3.2f + f.dy * 0.4f, 4.4f, 6.4f, col);
      block(cx2 - 2.2f + f.dx * 0.4f, cy - 3.2f + f.dy * 0.4f, 4.4f, 6.4f, col);
      break;
    case L_BLINK:
      block(cx1 - 2.4f, cy, 4.8f, 1.0f, col);
      block(cx2 - 2.4f, cy, 4.8f, 1.0f, col);
      break;
    case L_FOCUS:
      block(cx1 - 2.2f + f.dx * 0.5f, cy - 1.5f + f.dy * 0.4f, 4.4f, 3.4f, col);
      block(cx2 - 2.2f + f.dx * 0.5f, cy - 1.5f + f.dy * 0.4f, 4.4f, 3.4f, col);
      break;
    case L_WIDE:
      block(cx1 - 2.8f, cy - 3.8f, 5.6f, 7.6f, C_AMBER);
      block(cx2 - 2.8f, cy - 3.8f, 5.6f, 7.6f, C_AMBER);
      break;
    case L_HAPPY:
    case L_HEARTS:
      caret(cx1, cy - 0.5f + f.dy, col);
      caret(cx2, cy - 0.5f + f.dy, col);
      break;
    case L_WINK:
      block(cx1 - 2.2f, cy - 3.2f, 4.4f, 6.4f, col);
      block(cx2 - 2.4f, cy, 4.8f, 1.1f, col);
      break;
    case L_SLEEP:
      block(cx1 - 2.4f, cy + 0.5f, 4.8f, 0.8f, col);
      block(cx2 - 2.4f, cy + 0.5f, 4.8f, 0.8f, col);
      if (f.z >= 1) block(31.5f, 6.5f, 1.2f, 1.2f, C_TEXT);
      if (f.z >= 2) block(33.5f, 4.5f, 1.6f, 1.6f, C_TEXT);
      break;
  }
}

static void drawFaceGear() {
  JsonObjectConst g = g_state["home"]["gear"];
  if (g.isNull()) return;
  const char* kafa  = jstr(g["kafa"]);
  const char* boyun = jstr(g["boyun"]);
  const char* yuz   = jstr(g["yuz"]);
  const char* govde = jstr(g["govde"]);

  block(6, 19, 3, 1.2f, C_CLAY_LT);
  block(31, 19, 3, 1.2f, C_CLAY_LT);

  if (eq(kafa, "baret")) {
    block(4, 0, 32, 3.8f, rgb(0xFACC15));
    block(2, 3.6f, 36, 1.4f, rgb(0xCA8A04));
    block(18, 0, 4, 4.2f, C_TEXT);
  } else if (eq(kafa, "tac")) {
    const uint16_t gld = rgb(0xF2C14E);
    block(11, 2.5f, 18, 2.5f, gld);
    block(11, 0.5f, 3.5f, 2.2f, gld);
    block(18.2f, 0, 3.6f, 2.8f, gld);
    block(25.5f, 0.5f, 3.5f, 2.2f, gld);
  } else if (eq(kafa, "pervane")) {
    block(10, 1.5f, 20, 3.0f, rgb(0x3B82F6));
    block(19, 0.5f, 2, 1.2f, C_TEXT);
    const float pw = (f.tick % 2) ? 14.0f : 6.0f;
    block(20.0f - pw * 0.5f, 0, pw, 1.0f, rgb(0xFACC15));
  } else if (eq(kafa, "kep-kirmizi")) {
    block(6, 0, 26, 3.8f, rgb(0xDC2626));
    block(20, 3.4f, 18, 1.4f, rgb(0x991B1B));
  } else if (eq(kafa, "bere")) {
    block(7, 0.4f, 26, 4.0f, rgb(0x374151));
    block(19, 0, 2.4f, 1.0f, rgb(0x1F2937));
  }

  if (eq(yuz, "gozluk")) {
    const uint16_t fr = rgb(0xFAF9F5);
    const float ox = f.dx * 0.4f, oy = f.dy * 0.4f;
    block(8 + ox, 9 + oy, 10, 1, fr);
    block(8 + ox, 18 + oy, 10, 1, fr);
    block(8 + ox, 9 + oy, 1, 10, fr);
    block(17 + ox, 9 + oy, 1, 10, fr);
    block(18 + ox, 12.5f + oy, 4, 1.2f, fr);
    block(22 + ox, 9 + oy, 10, 1, fr);
    block(22 + ox, 18 + oy, 10, 1, fr);
    block(22 + ox, 9 + oy, 1, 10, fr);
    block(31 + ox, 9 + oy, 1, 10, fr);
  } else if (eq(yuz, "gozluk-3d")) {
    const float ox = f.dx * 0.4f, oy = f.dy * 0.4f;
    block(8 + ox, 9.5f + oy, 10, 8.5f, rgb(0xE63946));
    block(22 + ox, 9.5f + oy, 10, 8.5f, rgb(0x38BDF8));
    block(7 + ox, 8.5f + oy, 26, 1.2f, C_TEXT);
    block(18 + ox, 12 + oy, 4, 1.5f, C_TEXT);
  }

  if (eq(govde, "takim-mor")) {
    block(0, 24.5f, 40, 5.5f, rgb(0x6D3FC0));
    block(15, 24.5f, 10, 3.0f, C_TEXT);
    block(18.5f, 25.5f, 3, 4.5f, rgb(0x4C278E));
  }
  if (eq(boyun, "fular")) {
    block(0, 24.5f, 40, 3.5f, rgb(0xD62828));
    block(28, 25.5f, 6, 4.5f, rgb(0x9E1B1B));
  } else if (eq(boyun, "papyon")) {
    block(14.5f, 24.5f, 4.5f, 3.8f, rgb(0xE63946));
    block(21.0f, 24.5f, 4.5f, 3.8f, rgb(0xE63946));
    block(18.8f, 25.3f, 2.4f, 2.2f, C_TEXT);
  } else if (eq(boyun, "kamera")) {
    block(15, 24.0f, 10, 5.5f, rgb(0x262626));
    block(18, 25.2f, 4, 3.2f, rgb(0x60A5FA));
  }
}

static void drawMediaOverlay() {
  JsonObjectConst m = g_state["music"];
  if (m.isNull() || !(m["playing"] | false)) return;
  const char* app = jstr(m["app"], "MEDYA");
  if (eq(app, "SPOTIFY") || eq(app, "APPLE MUSIC") || eq(app, "SOUNDCLOUD")) {
    const uint16_t hc = rgb(0x1E1E1E);
    const uint16_t ringC = eq(app, "SPOTIFY") ? C_SPOTIFY : (eq(app, "SOUNDCLOUD") ? C_AMBER : C_TEXT);
    block(6, 2.2f, 28, 2.0f, hc);
    block(3.0f, 3.8f, 3.4f, 8.0f, hc);
    block(33.6f, 3.8f, 3.4f, 8.0f, hc);
    block(0.5f, 9.5f, 4.5f, 11.0f, hc);
    block(35.0f, 9.5f, 4.5f, 11.0f, hc);
    block(1.2f, 12.0f, 1.4f, 6.0f, (f.tick % 2) ? ringC : C_TRACK);
    block(37.4f, 12.0f, 1.4f, 6.0f, (f.tick % 2) ? ringC : C_TRACK);
  } else if (eq(app, "YOUTUBE")) {
    block(31.5f, 1.5f, 7.0f, 4.8f, C_RED);
    block(34.2f, 2.8f, 1.8f, 2.2f, C_TEXT);
  } else if (eq(app, "TWITCH") || eq(app, "KICK")) {
    const uint16_t gc = eq(app, "TWITCH") ? rgb(0x9146FF) : C_GREEN;
    block(0.8f, 9.5f, 4.2f, 10.5f, gc);
    block(35.0f, 9.5f, 4.2f, 10.5f, gc);
    block(4.5f, 18.5f, 7.5f, 1.1f, rgb(0x262626));
  }
}

static void drawAnimeEyes(uint16_t iris, uint16_t dark, bool starSparkle) {
  if (f.look == L_BLINK || f.look == L_SLEEP) {
    block(9, 14, 7, 1.2f, dark);
    block(24, 14, 7, 1.2f, dark);
    if (f.look == L_SLEEP && f.z >= 1) block(32, 7, 1.5f, 1.5f, C_TEXT);
    return;
  }
  if (f.look == L_HAPPY) {
    caret(12.5f, 13.5f + f.dy, dark);
    caret(27.5f, 13.5f + f.dy, dark);
    return;
  }
  const float ox = f.dx * 0.45f, oy = f.dy * 0.45f;
  for (int side = 0; side < 2; side++) {
    const float ex = (side == 0 ? 12.5f : 27.5f) + ox;
    const float ey = 14.0f + oy;
    block(ex - 4.2f, ey - 5.2f, 8.4f, 1.4f, dark);
    block(ex - 4.0f, ey - 3.8f, 8.0f, 8.6f, C_TEXT);
    block(ex - 2.8f, ey - 3.2f, 5.6f, 7.4f, iris);
    block(ex - 1.5f, ey - 1.4f, 3.0f, 3.6f, dark);
    block(ex - 2.2f, ey - 2.6f, 2.0f, 2.0f, C_TEXT);
    block(ex + 0.8f, ey + 1.6f, 1.2f, 1.2f, C_TEXT);
    if (starSparkle) block(ex - 0.5f, ey - 0.2f, 1.4f, 1.4f, C_AMBER);
  }
}

static void drawAnimeMouthAndBlush(uint16_t hairCol, uint16_t blushCol, bool catMouth) {
  block(6, 19.8f, 4.2f, 1.8f, blushCol);
  block(29.8f, 19.8f, 4.2f, 1.8f, blushCol);
  if (catMouth) {
    block(16.5f, 21.2f, 1.6f, 1.4f, hairCol);
    block(18.1f, 22.4f, 1.4f, 1.1f, hairCol);
    block(19.5f, 21.4f, 1.2f, 1.1f, hairCol);
    block(20.7f, 22.4f, 1.4f, 1.1f, hairCol);
    block(22.1f, 21.2f, 1.6f, 1.4f, hairCol);
  } else {
    block(17.5f, 21.8f, 5.0f, 1.1f, hairCol);
    block(16.6f, 21.1f, 1.2f, 0.9f, hairCol);
    block(22.2f, 21.1f, 1.2f, 0.9f, hairCol);
  }
}

void faceDraw(int8_t themeOverride) {
  const uint8_t th = (themeOverride >= 0) ? (static_cast<uint8_t>(themeOverride) % FACE_THEME_COUNT) : g_theme;
  const uint16_t bg = faceThemeBg(th);
  gfx::rect(0, 0, gfx::W, gfx::H, bg);

  if (th == 0) {
    // 0: Classic Clawd (AI theme)
    switch (f.look) {
      case L_OPEN:   eyePair(4, 8, f.dx, f.dy); break;
      case L_BLINK:  eyePair(4, 1, f.dx, f.dy + 1); break;
      case L_FOCUS:  eyePair(4, 4, f.dx, f.dy + 1); break;
      case L_WIDE:   eyePair(5, 9, 0, -1); break;
      case L_HAPPY:  caret(13, 13 + f.dy); caret(27, 13 + f.dy); break;
      case L_WINK:   block(11, 10, 4, 8, EYE); block(25, 14, 4, 1, EYE); break;
      case L_HEARTS: heart(13, 14); heart(27, 14); break;
      case L_AI_DONE:
        caret(13, 12.5f + f.dy);
        caret(27, 12.5f + f.dy);
        // Wide joyful AI-done mouth + cheek glow
        block(15.5f, 19.5f, 9.0f, 1.3f, EYE);
        block(14.5f, 18.2f, 1.4f, 1.4f, EYE);
        block(24.1f, 18.2f, 1.4f, 1.4f, EYE);
        block(6.5f, 18.0f, 3.6f, 1.8f, rgb(0xFCA5A5));
        block(29.9f, 18.0f, 3.6f, 1.8f, rgb(0xFCA5A5));
        drawAiDoneBadge();
        break;
      case L_SLEEP:
        block(11, 15, 4, 1, EYE); block(25, 15, 4, 1, EYE);
        if (f.z >= 1) block(31, 7, 1, 1, C_TEXT);
        if (f.z >= 2) block(33, 4.5f, 1.5f, 1.5f, C_TEXT);
        break;
    }
    drawFaceGear();
  } else if (th == 1) {
    // 1: Antigravity / Gemini Google 4-color Full-Screen Face (AI theme)
    const uint16_t gBlue   = rgb(0x4285F4);
    const uint16_t gRed    = rgb(0xEA4335);
    const uint16_t gYellow = rgb(0xFBBC05);
    const uint16_t gGreen  = rgb(0x34A853);
    // Top Google 4-color accent bar
    block(0, 0, 10, 2.6f, gBlue);
    block(10, 0, 10, 2.6f, gRed);
    block(20, 0, 10, 2.6f, gYellow);
    block(30, 0, 10, 2.6f, gGreen);
    // Side neon ears
    const float ey = (f.look == L_WIDE) ? -1.0f : 0.0f;
    block(0.8f, 10 + ey, 2.4f, 8.0f, gBlue);
    block(36.8f, 10 - ey, 2.4f, 8.0f, gYellow);
    // Wide dark visor
    block(4.5f, 6.0f, 31.0f, 14.5f, rgb(0x0B1020));
    visorFrame(4.5f, 6.0f, 31.0f, 14.5f, 12, gBlue);
    drawVisorEyes(13.0f, 27.0f, 13.0f, C_TEXT, rgb(0x4ADE80));
    // Bottom 4-color levitating dots
    block(9, 25.0f, 4, 2.0f, gBlue);
    block(15, 25.0f, 4, 2.0f, gRed);
    block(21, 25.0f, 4, 2.0f, gYellow);
    block(27, 25.0f, 4, 2.0f, gGreen);
    if (f.look == L_AI_DONE) {
      block(16, 18.2f, 8, 1.3f, rgb(0x4ADE80));
      block(14.8f, 17.0f, 1.4f, 1.4f, rgb(0x4ADE80));
      block(23.8f, 17.0f, 1.4f, 1.4f, rgb(0x4ADE80));
      drawAiDoneBadge();
    }
  } else if (th == 2) {
    // 2: Codex / ChatGPT Cyber Orbital Face (AI theme)
    const uint16_t cyan = C_CYAN;
    const uint16_t purp = C_PURPLE;
    block(10, 1.2f, 20, 1.6f, purp);
    block(18.5f, 2.8f, 3, 1.8f, cyan);
    block(0.8f, 9.5f, 2.2f, 8.5f, purp);
    block(37.0f, 9.5f, 2.2f, 8.5f, purp);
    block(4.5f, 6.0f, 31.0f, 14.5f, rgb(0x0B1526));
    visorFrame(4.5f, 6.0f, 31.0f, 14.5f, 12, cyan);
    drawVisorEyes(13.0f, 27.0f, 13.0f, cyan, rgb(0x4ADE80));
    const float bw = (f.tick % 2) ? 14.0f : 10.0f;
    block(20.0f - bw * 0.5f, 25.0f, bw, 1.8f, cyan);
    if (f.look == L_AI_DONE) {
      block(16, 18.2f, 8, 1.3f, rgb(0x4ADE80));
      drawAiDoneBadge();
    }
  } else if (th == 3) {
    // 3: T3 Code Terminal Bracket Face (AI theme)
    const uint16_t mag = rgb(0xE879F9);
    const uint16_t cya = rgb(0x22D3EE);
    block(14, 1.0f, 12, 1.8f, mag);
    block(1.0f, 9.0f, 2.2f, 9.5f, mag);
    block(36.8f, 9.0f, 2.2f, 9.5f, cya);
    block(4.5f, 6.0f, 31.0f, 14.5f, rgb(0x110A22));
    visorFrame(4.5f, 6.0f, 31.0f, 14.5f, 10, mag);
    drawVisorEyes(13.0f, 27.0f, 13.0f, mag, rgb(0x4ADE80));
    block(10, 25.0f, 8, 1.8f, mag);
    block(22, 25.0f, 8, 1.8f, cya);
    if (f.look == L_AI_DONE) {
      block(16, 18.2f, 8, 1.3f, rgb(0x4ADE80));
      drawAiDoneBadge();
    }
  } else if (th == 4) {
    // 4: Video Editing Cinema Monitor Face (Premiere / AE / Resolve)
    const uint16_t amb = rgb(0xF59E0B);
    block(0, 0, 40, 3.6f, rgb(0x1E293B));
    for (int i = 0; i < 5; i++) block(2 + i * 8, 0.5f, 4, 2.5f, (i % 2) ? C_TEXT : amb);
    block(34.5f, 5.0f, 2.5f, 2.5f, (f.tick % 4 < 2) ? C_RED : rgb(0x7F1D1D));
    block(4.5f, 6.5f, 31.0f, 14.5f, rgb(0x0F172A));
    visorFrame(4.5f, 6.5f, 31.0f, 14.5f, 10, amb);
    drawVisorEyes(13.0f, 27.0f, 13.5f, amb, amb);
    block(12, 24.8f, 16, 1.6f, amb);
  } else if (th == 5) {
    // 5: Graphic Design Tablet Face (Photoshop / Illustrator / Figma)
    const uint16_t cyan = rgb(0x38BDF8);
    block(4, 1.2f, 4, 2.0f, cyan);
    block(9.5f, 1.2f, 4, 2.0f, rgb(0xEC4899));
    block(15, 1.2f, 4, 2.0f, rgb(0xFACC15));
    block(20.5f, 1.2f, 4, 2.0f, C_TEXT);
    block(4.5f, 5.5f, 31.0f, 15.5f, rgb(0x071529));
    visorFrame(4.5f, 5.5f, 31.0f, 15.5f, 10, cyan);
    drawVisorEyes(13.0f, 27.0f, 13.0f, cyan, cyan);
    block(16, 24.8f, 8, 1.4f, rgb(0xEC4899));
  } else if (th == 6) {
    // 6: Web Browser Face
    const uint16_t teal = rgb(0x06B6D4);
    block(0, 0, 40, 4.0f, rgb(0x1E293B));
    block(2.5f, 1.2f, 2.0f, 2.0f, C_RED);
    block(5.8f, 1.2f, 2.0f, 2.0f, rgb(0xFACC15));
    block(9.1f, 1.2f, 2.0f, 2.0f, C_GREEN);
    block(4.5f, 6.0f, 31.0f, 15.0f, rgb(0x091326));
    visorFrame(4.5f, 6.0f, 31.0f, 15.0f, 10, teal);
    drawVisorEyes(13.0f, 27.0f, 13.5f, teal, teal);
    block(11, 24.8f, 18, 1.6f, teal);
  } else if (th == 7) {
    // 7: Neko-chan
    const uint16_t hair = rgb(0x4A2545);
    const uint16_t earIn = rgb(0xFF7EB6);
    block(0, 0, 40, 4.5f, hair);
    block(5, 4.5f, 6, 3.0f, hair);
    block(16, 4.5f, 8, 2.5f, hair);
    block(29, 4.5f, 6, 3.0f, hair);
    block(5, 0, 5, 4, earIn);
    block(30, 0, 5, 4, earIn);
    drawAnimeEyes(rgb(0xEC4899), rgb(0x2D102A), false);
    drawAnimeMouthAndBlush(hair, rgb(0xF48FB1), true);
  } else if (th == 8) {
    // 8: Hoshino
    const uint16_t hair = rgb(0x2E1F5E);
    block(0, 0, 40, 5.2f, hair);
    block(2, 5.2f, 5, 6, hair);
    block(33, 5.2f, 5, 6, hair);
    block(29, 2.0f, 3.2f, 3.2f, C_AMBER);
    block(30.0f, 1.2f, 1.2f, 4.8f, C_AMBER);
    drawAnimeEyes(rgb(0x7C3AED), rgb(0x1A103D), true);
    drawAnimeMouthAndBlush(hair, rgb(0xE879F9), false);
  } else if (th == 9) {
    // 9: Akane
    const uint16_t hair = rgb(0x3B1D24);
    block(0, 0, 40, 4.6f, hair);
    block(4, 2.2f, 4.2f, 2.5f, C_RED);
    block(31.8f, 2.2f, 4.2f, 2.5f, C_RED);
    drawAnimeEyes(rgb(0xE11D48), rgb(0x220B10), false);
    drawAnimeMouthAndBlush(hair, rgb(0xFB7185), false);
    const float ox = f.dx * 0.35f, oy = f.dy * 0.35f;
    block(7.5f + ox, 8.2f + oy, 10, 0.9f, C_TEXT);
    block(7.5f + ox, 19.2f + oy, 10, 0.9f, C_TEXT);
    block(22.5f + ox, 8.2f + oy, 10, 0.9f, C_TEXT);
    block(22.5f + ox, 19.2f + oy, 10, 0.9f, C_TEXT);
    block(17.5f + ox, 12.8f + oy, 5, 0.9f, C_TEXT);
  } else if (th == 10) {
    // 10: Retro B-MO
    const uint16_t ink = rgb(0x102922);
    eyePair(3.2f, 4.2f, f.dx * 0.5f, f.dy * 0.5f, ink);
    block(14, 19.5f, 12, 1.8f, ink);
    block(15.5f, 21.3f, 9, 2.2f, rgb(0x1E6B52));
    block(3, 25, 3, 2, C_RED);
    block(8, 25, 3, 2, C_AMBER);
  } else {
    // 11: Cyber Visor
    const float oy = f.dy * 0.4f;
    block(5, 11 + oy, 30, 6, rgb(0x0B0B10));
    block(7, 12.5f + oy, 11, 3, C_CYAN);
    block(22, 12.5f + oy, 11, 3, (f.tick % 4 == 0) ? rgb(0xF472B6) : C_CYAN);
    block(12, 21, 16, 1.2f, rgb(0x38BDF8));
  }

  drawMediaOverlay();
  if (f.spark && f.look != L_AI_DONE) {
    block(19, 5, 1, 1, C_TEXT);
    block(21.5f, 3.5f, 1, 1, C_TEXT);
  }
}
