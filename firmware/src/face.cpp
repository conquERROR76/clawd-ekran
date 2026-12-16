#include "face.h"
#include "config.h"
#include "data.h"
#include "gfx.h"

// The screen is a grid of 8 px "pixels": 40 x 30.
static constexpr int U = 8;
static constexpr uint16_t EYE = C_BG;
static constexpr uint16_t FACE = C_CLAY;

enum Look : uint8_t {
  L_OPEN,     // normal eyes (can glance with dx/dy)
  L_BLINK,    // thin lines
  L_FOCUS,    // narrowed, reading code
  L_WIDE,     // surprised
  L_HAPPY,    // ^ ^
  L_WINK,     // one eye closed
  L_HEARTS,   // heart eyes
  L_SLEEP,    // closed + z z
};

static struct {
  Look look = L_OPEN;
  float dx = 0, dy = 0;
  bool spark = false;
  int z = 0;
  uint32_t tick = 0;
} f;

// idle pose scheduler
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

void faceUpdate(Mood mood, bool happy, bool night, uint32_t now) {
  f.dx = f.dy = 0;
  f.spark = false;
  f.tick = now / 280;

  if (night) {
    f.look = L_SLEEP;
    f.z = (now / 900) % 3;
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

// ---------------------------------------------------------------- drawing
static void block(float x, float y, float w, float h, uint16_t c) {
  const int x0 = lroundf(x * U), y0 = lroundf(y * U);
  gfx::rect(x0, y0, lroundf((x + w) * U) - x0, lroundf((y + h) * U) - y0, c);
}

// eye centers: x 13 and 27, y 14
static void eyePair(float w, float h, float dx, float dy) {
  block(13 - w / 2 + dx, 14 - h / 2 + dy, w, h, EYE);
  block(27 - w / 2 + dx, 14 - h / 2 + dy, w, h, EYE);
}

static void caret(float cx, float cy) {
  block(cx - 3, cy, 2, 2, EYE);
  block(cx - 1, cy - 2, 2, 2, EYE);
  block(cx + 1, cy, 2, 2, EYE);
}

static void heart(float cx, float cy) {
  static const char* rows[] = {".XX.XX.", "XXXXXXX", "XXXXXXX", ".XXXXX.", "..XXX..", "...X..."};
  for (int r = 0; r < 6; r++)
    for (int c = 0; c < 7; c++)
      if (rows[r][c] == 'X') block(cx - 3.5f + c, cy - 3 + r, 1, 1, EYE);
}

static void drawFaceGear() {
  JsonObjectConst g = g_state["home"]["gear"];
  if (g.isNull()) return;
  const char* kafa  = jstr(g["kafa"]);
  const char* boyun = jstr(g["boyun"]);
  const char* yuz   = jstr(g["yuz"]);
  const char* govde = jstr(g["govde"]);

  // Subtle blush cheeks on full face
  block(6, 19, 3, 1.2f, C_CLAY_LT);
  block(31, 19, 3, 1.2f, C_CLAY_LT);

  // Headwear along top edge of the face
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

  // Eyewear over the eyes (moves subtly with f.dx/f.dy)
  if (eq(yuz, "gozluk")) {
    const uint16_t fr = rgb(0xFAF9F5);
    const float ox = f.dx * 0.4f, oy = f.dy * 0.4f;
    // Left lens frame
    block(8 + ox, 9 + oy, 10, 1, fr);
    block(8 + ox, 18 + oy, 10, 1, fr);
    block(8 + ox, 9 + oy, 1, 10, fr);
    block(17 + ox, 9 + oy, 1, 10, fr);
    // Bridge
    block(18 + ox, 12.5f + oy, 4, 1.2f, fr);
    // Right lens frame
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

  // Neckwear / Suit along bottom edge of the face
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

void faceDraw() {
  // The screen itself is the face: fill it with the case color
  gfx::rect(0, 0, gfx::W, gfx::H, FACE);
  switch (f.look) {
    case L_OPEN:  eyePair(4, 8, f.dx, f.dy); break;
    case L_BLINK: eyePair(4, 1, f.dx, f.dy + 1); break;
    case L_FOCUS: eyePair(4, 4, f.dx, f.dy + 1); break;
    case L_WIDE:  eyePair(5, 9, 0, -1); break;
    case L_HAPPY: caret(13, 13 + f.dy); caret(27, 13 + f.dy); break;
    case L_WINK:
      block(11, 10, 4, 8, EYE);
      block(25, 14, 4, 1, EYE);
      break;
    case L_HEARTS: heart(13, 14); heart(27, 14); break;
    case L_SLEEP:
      block(11, 15, 4, 1, EYE);
      block(25, 15, 4, 1, EYE);
      if (f.z >= 1) block(31, 7, 1, 1, C_TEXT);
      if (f.z >= 2) block(33, 4.5f, 1.5f, 1.5f, C_TEXT);
      break;
  }

  // Full-screen project accessories (Fikret fular, Injector baret, gözlük, vb.)
  drawFaceGear();

  // Media-specific playful expressions & accessories when music/video is actively playing
  JsonObjectConst m = g_state["music"];
  if (!m.isNull() && (m["playing"] | false)) {
    const char* app = jstr(m["app"], "MEDYA");
    if (eq(app, "SPOTIFY") || eq(app, "APPLE MUSIC") || eq(app, "SOUNDCLOUD")) {
      const uint16_t hc = rgb(0x1E1E1E);
      const uint16_t ringC = eq(app, "SPOTIFY") ? C_SPOTIFY : (eq(app, "SOUNDCLOUD") ? C_AMBER : C_TEXT);
      // Overhead headband
      block(6, 2.2f, 28, 2.0f, hc);
      block(3.0f, 3.8f, 3.4f, 8.0f, hc);
      block(33.6f, 3.8f, 3.4f, 8.0f, hc);
      // Left & right earcups + glowing LED ring
      block(0.5f, 9.5f, 4.5f, 11.0f, hc);
      block(35.0f, 9.5f, 4.5f, 11.0f, hc);
      block(1.2f, 12.0f, 1.4f, 6.0f, (f.tick % 2) ? ringC : C_TRACK);
      block(37.4f, 12.0f, 1.4f, 6.0f, (f.tick % 2) ? ringC : C_TRACK);
      // Dancing music note top-right
      const float ny = (f.tick % 2) ? 2.0f : 2.8f;
      block(34.5f, ny, 1.0f, 3.2f, C_BG);
      block(34.5f, ny, 2.8f, 0.9f, C_BG);
      block(33.7f, ny + 2.6f, 1.8f, 1.3f, C_BG);
    } else if (eq(app, "YOUTUBE")) {
      // Red YouTube play badge + bright screen-watching reflection in eyes
      block(31.5f, 1.5f, 7.0f, 4.8f, C_RED);
      block(34.2f, 2.8f, 1.8f, 2.2f, C_TEXT);
      block(35.6f, 3.3f, 0.9f, 1.2f, C_TEXT);
      block(13.5f + f.dx * 0.5f, 11.5f + f.dy * 0.5f, 1.4f, 1.6f, C_TEXT);
      block(27.5f + f.dx * 0.5f, 11.5f + f.dy * 0.5f, 1.4f, 1.6f, C_TEXT);
    } else if (eq(app, "NETFLIX") || eq(app, "PRIME") || eq(app, "DISNEY") || eq(app, "VLC")) {
      // Cinema 3D glasses + warm popcorn corner icon
      const float ox = f.dx * 0.4f, oy = f.dy * 0.4f;
      block(8 + ox, 9.5f + oy, 10, 8.5f, C_RED);
      block(22 + ox, 9.5f + oy, 10, 8.5f, C_CYAN);
      block(7 + ox, 8.5f + oy, 26, 1.2f, C_TEXT);
      block(18 + ox, 12 + oy, 4, 1.5f, C_TEXT);
    } else if (eq(app, "TWITCH") || eq(app, "KICK")) {
      const uint16_t gc = eq(app, "TWITCH") ? rgb(0x9146FF) : C_GREEN;
      block(6, 2.2f, 28, 2.0f, rgb(0x262626));
      block(0.8f, 9.5f, 4.2f, 10.5f, gc);
      block(35.0f, 9.5f, 4.2f, 10.5f, gc);
      // Streamer boom mic extending toward mouth
      block(4.5f, 18.5f, 7.5f, 1.1f, rgb(0x262626));
      block(11.5f, 18.0f, 2.0f, 2.0f, C_TEXT);
    } else {
      // Generic player headphones + note
      block(6, 2.4f, 28, 1.8f, rgb(0x262626));
      block(1.0f, 10.0f, 3.8f, 9.5f, C_CYAN);
      block(35.2f, 10.0f, 3.8f, 9.5f, C_CYAN);
      const float ny = (f.tick % 2) ? 2.0f : 2.6f;
      block(35, ny, 1, 3.2f, C_BG);
      block(35, ny, 2.8f, 0.9f, C_BG);
    }
  }

  if (f.spark) {
    block(19, 5, 1, 1, C_TEXT);
    block(21.5f, 3.5f, 1, 1, C_TEXT);
  }
}
