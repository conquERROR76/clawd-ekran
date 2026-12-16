#include "clawd.h"
#include "config.h"
#include "gfx.h"

// One pixel block in sprite units (fractions allowed).
static void px(int ox, int oy, float u, float x, float y, float w, float h, uint16_t c) {
  const int x0 = ox + lroundf(x * u);
  const int y0 = oy + lroundf((y + 3) * u);
  const int x1 = ox + lroundf((x + w) * u);
  const int y1 = oy + lroundf((y + 3 + h) * u);
  gfx::rect(x0, y0, max(1, x1 - x0), max(1, y1 - y0), c);
}

static bool eq(const char* a, const char* b) { return a && b && strcmp(a, b) == 0; }

void clawdDraw(int x, int y, int size, Mood mood, uint32_t f,
               uint16_t body, uint16_t eye, const ClawdGear* gear) {
  const float u = size / 16.0f;
  const uint16_t spark = C_TEXT;
  const char* job   = (gear && gear->job)   ? gear->job   : "";
  const char* kafa  = (gear && gear->kafa)  ? gear->kafa  : "";
  const char* boyun = (gear && gear->boyun) ? gear->boyun : "";
  const char* yuz   = (gear && gear->yuz)   ? gear->yuz   : "";
  const char* el    = (gear && gear->el)    ? gear->el    : "";
  const char* govde = (gear && gear->govde) ? gear->govde : "";

  float dy = 0;
  float la = 4, ra = 4;  // arm heights

  switch (mood) {
    case MOOD_IDLE:    dy = ((f / 3) % 2) ? -0.25f : 0; break;
    case MOOD_WORKING: dy = (f % 2) ? -0.25f : 0; break;
    case MOOD_WAITING: ra = ((f / 2) % 2) ? 0 : 2; break;
    case MOOD_HAPPY:
      dy = ((f / 2) % 2) ? -1 : 0;
      la = ra = (dy != 0) ? 1 : 3;
      break;
    case MOOD_SLEEP: break;
  }

  // Job-specific arm animation while working
  if (mood == MOOD_WORKING) {
    if (eq(job, "kod") || eq(job, "calisma")) {
      la = (f % 2) ? 5.2f : 4.2f;
      ra = (f % 2) ? 4.2f : 5.2f;
    } else if (eq(job, "arama")) {
      ra = ((f / 2) % 2) ? 1.5f : 2.5f;
    } else if (eq(job, "video")) {
      la = 2.0f;
      ra = ((f / 2) % 2) ? 1.0f : 2.5f;
    }
  }

  const int oy = y + lroundf(dy * u);

  // Body, arms, legs
  px(x, oy, u, 2, 1, 12, 7, body);
  px(x, oy, u, 0, la, 2, 2, body);
  px(x, oy, u, 14, ra, 2, 2, body);
  for (int lx : {3, 5, 10, 12}) px(x, oy, u, lx, 8, 1, 3, body);

  // Body outfit: Zenit purple suit (takim-mor)
  if (eq(govde, "takim-mor")) {
    const uint16_t suit = rgb(0x6D3FC0);
    const uint16_t suitDk = rgb(0x4C278E);
    px(x, oy, u, 2, 5.5f, 12, 2.6f, suit);
    px(x, oy, u, 6.8f, 5.5f, 2.4f, 1.4f, C_TEXT);  // shirt collar
    px(x, oy, u, 7.6f, 6.2f, 0.8f, 1.8f, suitDk);  // tie
  }

  // Face + mood effects
  switch (mood) {
    case MOOD_IDLE:
      if (f % 14 == 0) {
        px(x, oy, u, 4, 4, 1, 0.4f, eye);
        px(x, oy, u, 11, 4, 1, 0.4f, eye);
      } else {
        px(x, oy, u, 4, 3, 1, 2, eye);
        px(x, oy, u, 11, 3, 1, 2, eye);
      }
      break;
    case MOOD_WORKING:
      px(x, oy, u, 4, 4, 1, 1.4f, eye);
      px(x, oy, u, 11, 4, 1, 1.4f, eye);
      if (eq(job, "hata")) {
        // Smoke puffs
        const uint16_t sm = rgb(0x88847C);
        px(x, oy, u, 6 + (f % 2) * 0.5f, -1.6f, 1.4f, 1.2f, sm);
        px(x, oy, u, 9 - (f % 2) * 0.5f, -2.8f, 1.8f, 1.2f, sm);
      } else if (eq(job, "dusun") || eq(job, "plan")) {
        // Thought bubbles
        px(x, oy, u, 11.5f, -0.6f, 0.9f, 0.9f, C_TEXT);
        px(x, oy, u, 12.6f, -2.0f, 1.6f, 1.4f, (f % 2) ? C_TEXT : C_MUTED);
      } else if (!*kafa) {
        if (f % 2) {
          px(x, oy, u, 6, -1.5f, 1, 1, spark);
          px(x, oy, u, 9.5f, -2.5f, 1, 1, spark);
        } else {
          px(x, oy, u, 7.5f, -2, 1, 1, spark);
          px(x, oy, u, 5, -2.8f, 0.8f, 0.8f, spark);
        }
      }
      break;
    case MOOD_WAITING:
      px(x, oy, u, 4, 2.5f, 1, 2.5f, eye);
      px(x, oy, u, 11, 2.5f, 1, 2.5f, eye);
      if ((f / 2) % 2 == 0) {
        px(x, oy, u, 0.5f, -2.8f, 1, 2.2f, spark);
        px(x, oy, u, 0.5f, 0, 1, 0.8f, spark);
      }
      break;
    case MOOD_HAPPY:
      px(x, oy, u, 3, 4, 1, 1, eye);
      px(x, oy, u, 4, 3, 1, 1, eye);
      px(x, oy, u, 5, 4, 1, 1, eye);
      px(x, oy, u, 10, 4, 1, 1, eye);
      px(x, oy, u, 11, 3, 1, 1, eye);
      px(x, oy, u, 12, 4, 1, 1, eye);
      break;
    case MOOD_SLEEP: {
      px(x, oy, u, 3.5f, 4, 2, 0.5f, eye);
      px(x, oy, u, 10.5f, 4, 2, 0.5f, eye);
      const int z = (f / 4) % 3;
      if (z >= 1) px(x, oy, u, 13.5f, -1, 0.9f, 0.9f, C_NIGHT_TXT);
      if (z >= 2) px(x, oy, u, 14.8f, -2.6f, 1.1f, 1.1f, C_NIGHT_TXT);
      break;
    }
  }

  // Face accessories (yuz)
  if (eq(yuz, "gozluk")) {
    const uint16_t fr = rgb(0xEAE6DE);
    px(x, oy, u, 3, 2.6f, 3, 0.45f, fr);
    px(x, oy, u, 3, 5.1f, 3, 0.45f, fr);
    px(x, oy, u, 3, 2.6f, 0.45f, 2.9f, fr);
    px(x, oy, u, 5.6f, 2.6f, 0.45f, 2.9f, fr);
    px(x, oy, u, 6, 3.6f, 4, 0.45f, fr);  // bridge
    px(x, oy, u, 10, 2.6f, 3, 0.45f, fr);
    px(x, oy, u, 10, 5.1f, 3, 0.45f, fr);
    px(x, oy, u, 10, 2.6f, 0.45f, 2.9f, fr);
    px(x, oy, u, 12.6f, 2.6f, 0.45f, 2.9f, fr);
  } else if (eq(yuz, "gozluk-3d")) {
    px(x, oy, u, 3, 2.8f, 3, 2.4f, rgb(0xE63946));
    px(x, oy, u, 10, 2.8f, 3, 2.4f, rgb(0x38BDF8));
    px(x, oy, u, 6, 3.5f, 4, 0.7f, C_TEXT);
  }

  // Neck accessories (boyun)
  if (eq(boyun, "fular")) {
    // Fikret signature red scarf
    const uint16_t red = rgb(0xD62828);
    const uint16_t redDk = rgb(0x9E1B1B);
    px(x, oy, u, 2.2f, 6.9f, 11.6f, 1.3f, red);
    px(x, oy, u, 10.6f, 8.0f, 1.8f, 2.6f, redDk);
  } else if (eq(boyun, "papyon")) {
    const uint16_t bow = rgb(0xE63946);
    px(x, oy, u, 6.2f, 7.0f, 1.5f, 1.3f, bow);
    px(x, oy, u, 8.3f, 7.0f, 1.5f, 1.3f, bow);
    px(x, oy, u, 7.5f, 7.2f, 1.0f, 0.9f, C_TEXT);
  } else if (eq(boyun, "kamera")) {
    px(x, oy, u, 6.0f, 6.6f, 4.0f, 2.4f, rgb(0x303030));
    px(x, oy, u, 7.2f, 7.1f, 1.6f, 1.4f, rgb(0x60A5FA));
  }

  // Head accessories (kafa)
  if (eq(kafa, "baret")) {
    const uint16_t yel = rgb(0xFACC15);
    const uint16_t yelDk = rgb(0xCA8A04);
    px(x, oy, u, 3, -1.4f, 10, 2.2f, yel);
    px(x, oy, u, 2, 0.4f, 12, 0.8f, yelDk);
    px(x, oy, u, 7.2f, -1.7f, 1.6f, 2.2f, C_TEXT);
  } else if (eq(kafa, "tac")) {
    const uint16_t gld = rgb(0xF2C14E);
    px(x, oy, u, 4, -0.5f, 8, 1.5f, gld);
    px(x, oy, u, 4, -2.0f, 1.5f, 1.6f, gld);
    px(x, oy, u, 7.2f, -2.4f, 1.6f, 2.0f, gld);
    px(x, oy, u, 10.5f, -2.0f, 1.5f, 1.6f, gld);
  } else if (eq(kafa, "pervane")) {
    px(x, oy, u, 4, -0.6f, 8, 1.6f, rgb(0x3B82F6));
    px(x, oy, u, 7.5f, -1.6f, 1, 1.1f, C_TEXT);
    const float pw = (f % 2) ? 6.4f : 2.6f;
    px(x, oy, u, 8.0f - pw * 0.5f, -2.2f, pw, 0.7f, rgb(0xFACC15));
  } else if (eq(kafa, "kep-kirmizi")) {
    const uint16_t red = rgb(0xDC2626);
    px(x, oy, u, 3.5f, -1.2f, 9, 2.2f, red);
    px(x, oy, u, 9.5f, 0.3f, 4.5f, 0.8f, rgb(0x991B1B));
  } else if (eq(kafa, "bere")) {
    px(x, oy, u, 3.2f, -1.2f, 9.6f, 2.2f, rgb(0x374151));
    px(x, oy, u, 7.5f, -1.9f, 1.1f, 0.8f, rgb(0x374151));
  }

  // Hand accessory / job prop
  if (eq(el, "injector")) {
    // Pixel syringe/injector in right hand
    px(x, oy, u, 14.5f, ra - 2.0f, 1.4f, 3.2f, rgb(0xE2E8F0));
    px(x, oy, u, 14.8f, ra - 3.0f, 0.6f, 1.1f, rgb(0x38BDF8));
  } else if (mood == MOOD_WORKING && eq(job, "arama")) {
    // Magnifying glass
    const float mx = 14.4f;
    const float my = ra - 2.2f;
    px(x, oy, u, mx - 0.8f, my, 2.4f, 2.4f, rgb(0x7FA7D9));
    px(x, oy, u, mx, my + 2.4f, 0.8f, 1.5f, rgb(0xA8A49C));
  } else if (mood == MOOD_WORKING && eq(job, "video")) {
    // Mini clapperboard
    px(x, oy, u, 13.5f, ra - 1.2f, 2.6f, 2.2f, rgb(0x262626));
    px(x, oy, u, 13.5f, ra - 1.8f, 2.6f, 0.7f, (f % 2) ? C_TEXT : C_AMBER);
  } else if (mood == MOOD_WORKING && (eq(job, "kod") || eq(job, "calisma"))) {
    // Mini keyboard / terminal at bottom front
    px(x, oy, u, 4.2f, 9.4f, 7.6f, 1.8f, rgb(0x2B2A27));
    px(x, oy, u, 5.0f + (f % 3) * 1.8f, 9.9f, 1.2f, 0.7f, C_GREEN);
  }
}

static void drawMascotEyes(int x, int oy, float u, Mood mood, uint32_t f, uint16_t eye) {
  switch (mood) {
    case MOOD_IDLE:
      if (f % 14 == 0) {
        px(x, oy, u, 4.4f, 4.2f, 1.4f, 0.5f, eye);
        px(x, oy, u, 10.2f, 4.2f, 1.4f, 0.5f, eye);
      } else {
        px(x, oy, u, 4.4f, 3.2f, 1.4f, 2.2f, eye);
        px(x, oy, u, 10.2f, 3.2f, 1.4f, 2.2f, eye);
      }
      break;
    case MOOD_WORKING:
      px(x, oy, u, 4.2f, 3.8f, 1.6f, 1.4f, eye);
      px(x, oy, u, 10.2f, 3.8f, 1.6f, 1.4f, eye);
      break;
    case MOOD_WAITING:
      px(x, oy, u, 4.2f, 2.8f, 1.5f, 2.6f, eye);
      px(x, oy, u, 10.3f, 2.8f, 1.5f, 2.6f, eye);
      if ((f / 2) % 2 == 0) {
        px(x, oy, u, 13.5f, -2.0f, 1.1f, 2.3f, C_AMBER);
        px(x, oy, u, 13.5f, 0.8f, 1.1f, 0.9f, C_AMBER);
      }
      break;
    case MOOD_HAPPY:
      px(x, oy, u, 3.4f, 4.3f, 1.0f, 1.0f, eye);
      px(x, oy, u, 4.4f, 3.3f, 1.0f, 1.0f, eye);
      px(x, oy, u, 5.4f, 4.3f, 1.0f, 1.0f, eye);
      px(x, oy, u, 9.6f, 4.3f, 1.0f, 1.0f, eye);
      px(x, oy, u, 10.6f, 3.3f, 1.0f, 1.0f, eye);
      px(x, oy, u, 11.6f, 4.3f, 1.0f, 1.0f, eye);
      break;
    case MOOD_SLEEP:
      px(x, oy, u, 4.0f, 4.2f, 2.0f, 0.6f, eye);
      px(x, oy, u, 10.0f, 4.2f, 2.0f, 0.6f, eye);
      break;
  }
}

uint16_t mascotAccent(const char* app) {
  if (!app || !*app) return C_CLAY;
  if (!strcmp(app, "antigravity") || !strcmp(app, "gemini")) return rgb(0x4285F4);
  if (!strcmp(app, "codex")) return C_ANTIGRAV;
  if (!strcmp(app, "chatgpt")) return C_CHATGPT;
  if (!strcmp(app, "t3code")) return rgb(0xE879F9);
  if (!strcmp(app, "video")) return rgb(0xF59E0B);
  if (!strcmp(app, "design")) return rgb(0x38BDF8);
  if (!strcmp(app, "browser")) return rgb(0x60A5FA);
  if (!strcmp(app, "cursor")) return C_CYAN;
  return C_CLAY;
}

void mascotDraw(int x, int y, int size, const char* app, Mood mood, uint32_t f,
                uint16_t eyeBg, const ClawdGear* gear) {
  if (!app || !*app || !strcmp(app, "claude")) {
    clawdDraw(x, y, size, mood, f, C_CLAY, eyeBg, gear);
    return;
  }
  const float u = size / 16.0f;
  const float bob = (mood == MOOD_HAPPY) ? (((f / 2) % 2) ? -1.1f : 0.1f)
                  : (mood == MOOD_WORKING) ? ((f % 2) ? -0.45f : 0.25f)
                  : (((f / 3) % 2) ? -0.35f : 0.15f);
  const int oy = y + lroundf(bob * u);

  // Google 4-color mascot for BOTH Antigravity & Gemini Desktop
  if (!strcmp(app, "antigravity") || !strcmp(app, "gemini")) {
    const uint16_t gBlue   = rgb(0x4285F4);
    const uint16_t gRed    = rgb(0xEA4335);
    const uint16_t gYellow = rgb(0xFBBC05);
    const uint16_t gGreen  = rgb(0x34A853);
    const uint16_t visor   = rgb(0x0F172A);
    // 4-color Google spark crown at top
    px(x, oy, u, 7.2f, -2.4f, 1.6f, 2.2f, gBlue);
    px(x, oy, u, 5.2f, -1.6f, 2.0f, 1.2f, gRed);
    px(x, oy, u, 8.8f, -1.6f, 2.0f, 1.2f, gYellow);
    px(x, oy, u, 7.2f, -0.5f, 1.6f, 1.1f, gGreen);
    // 4-quadrant rounded Google mascot body
    px(x, oy, u, 2.8f, 0.7f, 5.2f, 4.1f, gRed);
    px(x, oy, u, 8.0f, 0.7f, 5.2f, 4.1f, gBlue);
    px(x, oy, u, 2.8f, 4.8f, 5.2f, 4.1f, gYellow);
    px(x, oy, u, 8.0f, 4.8f, 5.2f, 4.1f, gGreen);
    // Animated side ears in Blue / Yellow
    const float fdy = (mood == MOOD_WAITING) ? -1.0f : (((f / 2) % 2) ? -0.3f : 0.3f);
    px(x, oy, u, 1.1f, 3.0f + fdy, 1.5f, 3.2f, gBlue);
    px(x, oy, u, 13.4f, 3.0f - fdy, 1.5f, 3.2f, gYellow);
    // Clean dark visor + bright eyes
    px(x, oy, u, 3.2f, 2.2f, 9.6f, 4.6f, visor);
    drawMascotEyes(x, oy, u, mood, f, (mood == MOOD_WAITING) ? gYellow : C_TEXT);
    // Levitating 4-dot Google bar under bot
    px(x, oy, u, 4.2f, 9.8f, 1.6f, 1.0f, gBlue);
    px(x, oy, u, 6.2f, 9.8f, 1.6f, 1.0f, gRed);
    px(x, oy, u, 8.2f, 9.8f, 1.6f, 1.0f, gYellow);
    px(x, oy, u, 10.2f, 9.8f, 1.6f, 1.0f, gGreen);
    return;
  }

  // Codex: orbital levitating cyber-bot
  if (!strcmp(app, "codex")) {
    const uint16_t body = C_ANTIGRAV;
    const uint16_t visor = rgb(0x101C32);
    const uint16_t ringC = C_PURPLE;
    const uint16_t glow = C_CYAN;
    px(x, oy, u, 4.5f, -1.5f, 7.0f, 0.9f, ringC);
    px(x, oy, u, 7.4f, -0.6f, 1.2f, 1.2f, glow);
    px(x, oy, u, 3.2f, 0.6f, 9.6f, 1.1f, body);
    px(x, oy, u, 2.0f, 1.6f, 12.0f, 6.2f, body);
    px(x, oy, u, 3.2f, 7.8f, 9.6f, 1.1f, body);
    const float fdy = (mood == MOOD_WAITING) ? -1.4f : (((f / 2) % 2) ? -0.4f : 0.4f);
    px(x, oy, u, 0.3f, 3.2f + fdy, 1.3f, 3.0f, ringC);
    px(x, oy, u, 14.4f, 3.2f - fdy, 1.3f, 3.0f, ringC);
    px(x, oy, u, 3.0f, 2.3f, 10.0f, 4.4f, visor);
    drawMascotEyes(x, oy, u, mood, f, (mood == MOOD_WAITING) ? C_AMBER : glow);
    const float tw = (f % 2) ? 6.4f : 4.4f;
    px(x, oy, u, 8.0f - tw * 0.5f, 9.8f, tw, 0.9f, glow);
    px(x, oy, u, 6.2f, 11.1f, 3.6f, 0.7f, ringC);
    if (mood == MOOD_WORKING) {
      const float sx = (f % 4 < 2) ? 1.5f : 13.5f;
      px(x, oy, u, sx, -1.8f, 1.1f, 1.1f, C_TEXT);
      px(x, oy, u, 15.0f - sx, -2.5f, 0.9f, 0.9f, glow);
    }
    return;
  }

  // T3 Code: violet/magenta terminal bracket bot
  if (!strcmp(app, "t3code")) {
    const uint16_t vio = rgb(0x7C3AED);
    const uint16_t mag = rgb(0xE879F9);
    const uint16_t cya = rgb(0x22D3EE);
    const uint16_t dark = rgb(0x160E29);
    // Crown bar & antenna
    px(x, oy, u, 7.3f, -1.6f, 1.4f, 1.8f, cya);
    px(x, oy, u, 6.2f, -2.2f, 3.6f, 0.9f, mag);
    // Code bracket ears "<" ">"
    px(x, oy, u, 0.5f, 2.6f, 1.2f, 3.6f, mag);
    px(x, oy, u, 14.3f, 2.6f, 1.2f, 3.6f, cya);
    // Hexagon body + dark terminal face
    px(x, oy, u, 2.2f, 0.6f, 11.6f, 8.2f, vio);
    px(x, oy, u, 3.2f, 2.0f, 9.6f, 4.9f, dark);
    drawMascotEyes(x, oy, u, mood, f, mag);
    // T3 LED boots
    px(x, oy, u, 4.2f, 9.1f, 2.4f, 1.6f, mag);
    px(x, oy, u, 9.4f, 9.1f, 2.4f, 1.6f, cya);
    return;
  }

  // Video Editing Apps: Premiere / After Effects / Resolve / CapCut / OBS / etc.
  if (!strcmp(app, "video")) {
    const uint16_t slate = rgb(0x3B2D6E);
    const uint16_t amb   = rgb(0xF59E0B);
    const uint16_t recC  = (f % 4 < 2) ? rgb(0xEF4444) : rgb(0x7F1D1D);
    // Striped clapperboard bar on top (tilts subtly on working frames)
    const float clapY = (mood == MOOD_WORKING && (f % 4 == 0)) ? -1.4f : -0.4f;
    px(x, oy, u, 2.0f, clapY, 12.0f, 1.7f, rgb(0x1E293B));
    px(x, oy, u, 2.6f, clapY + 0.2f, 1.8f, 1.3f, C_TEXT);
    px(x, oy, u, 6.2f, clapY + 0.2f, 1.8f, 1.3f, amb);
    px(x, oy, u, 9.8f, clapY + 0.2f, 1.8f, 1.3f, C_TEXT);
    // Cinema monitor chassis
    px(x, oy, u, 2.0f, 1.4f, 12.0f, 7.6f, slate);
    px(x, oy, u, 1.0f, 3.0f, 1.0f, 4.0f, amb);   // timeline jog wheel left
    px(x, oy, u, 14.0f, 3.0f, 1.0f, 4.0f, amb);  // jog wheel right
    // Blinking REC dot
    px(x, oy, u, 12.4f, 2.0f, 1.1f, 1.1f, recC);
    // Screen visor + warm eyes
    px(x, oy, u, 3.1f, 2.3f, 9.2f, 4.8f, rgb(0x0F172A));
    drawMascotEyes(x, oy, u, mood, f, amb);
    // Tripod feet
    px(x, oy, u, 4.2f, 9.2f, 2.2f, 1.7f, amb);
    px(x, oy, u, 9.6f, 9.2f, 2.2f, 1.7f, amb);
    return;
  }

  // Graphic Design Apps: Photoshop / Illustrator / InDesign / Figma / etc.
  if (!strcmp(app, "design")) {
    const uint16_t sky   = rgb(0x0284C7);
    const uint16_t navy  = rgb(0x0B1F3A);
    const uint16_t cyan  = rgb(0x38BDF8);
    // Canvas / Tablet body
    px(x, oy, u, 2.0f, 0.4f, 11.4f, 8.6f, sky);
    px(x, oy, u, 2.8f, 2.1f, 9.8f, 5.2f, navy);
    // CMY + White color swatches along top bezel
    px(x, oy, u, 3.0f, 0.9f, 1.4f, 0.9f, cyan);
    px(x, oy, u, 5.0f, 0.9f, 1.4f, 0.9f, rgb(0xEC4899));
    px(x, oy, u, 7.0f, 0.9f, 1.4f, 0.9f, rgb(0xFACC15));
    px(x, oy, u, 9.0f, 0.9f, 1.4f, 0.9f, C_TEXT);
    drawMascotEyes(x, oy, u, mood, f, cyan);
    // Graphics stylus pen on right side
    const float penDy = (f % 2) ? -0.4f : 0.3f;
    px(x, oy, u, 14.0f, 1.2f + penDy, 1.3f, 6.2f, rgb(0xE2E8F0));
    px(x, oy, u, 14.0f, 7.4f + penDy, 1.3f, 1.1f, rgb(0xEC4899));
    // Tablet stand legs
    px(x, oy, u, 4.0f, 9.2f, 2.2f, 1.5f, sky);
    px(x, oy, u, 9.2f, 9.2f, 2.2f, 1.5f, sky);
    return;
  }

  // Web Browsers: Chrome / Edge / Firefox / Brave / Opera / Arc / etc.
  if (!strcmp(app, "browser")) {
    const uint16_t royal = rgb(0x2563EB);
    const uint16_t teal  = rgb(0x06B6D4);
    const uint16_t head  = rgb(0x1E293B);
    // Browser window chrome with 3 window dots
    px(x, oy, u, 1.6f, 0.3f, 12.8f, 8.8f, royal);
    px(x, oy, u, 2.2f, 0.8f, 11.6f, 1.6f, head);
    px(x, oy, u, 2.8f, 1.1f, 0.9f, 0.9f, rgb(0xEF4444));
    px(x, oy, u, 4.2f, 1.1f, 0.9f, 0.9f, rgb(0xFACC15));
    px(x, oy, u, 5.6f, 1.1f, 0.9f, 0.9f, rgb(0x22C55E));
    // Viewport visor
    px(x, oy, u, 2.4f, 2.7f, 11.2f, 5.5f, rgb(0x091326));
    drawMascotEyes(x, oy, u, mood, f, teal);
    // Floating web-signal legs / dock
    px(x, oy, u, 4.4f, 9.3f, 7.2f, 1.2f, teal);
    return;
  }

  if (!strcmp(app, "chatgpt")) {
    const uint16_t body = C_CHATGPT;
    const uint16_t dark = rgb(0x0B2E24);
    px(x, oy, u, 7.4f, -1.4f, 1.2f, 1.6f, C_TEXT);
    px(x, oy, u, 6.8f, -2.2f, 2.4f, 1.0f, body);
    px(x, oy, u, 2.6f, 0.5f, 10.8f, 8.0f, body);
    px(x, oy, u, 1.6f, 2.0f, 12.8f, 5.0f, body);
    px(x, oy, u, 3.4f, 2.2f, 9.2f, 4.4f, dark);
    drawMascotEyes(x, oy, u, mood, f, C_TEXT);
    px(x, oy, u, 4.5f, 9.0f, 2.0f, 1.8f, body);
    px(x, oy, u, 9.5f, 9.0f, 2.0f, 1.8f, body);
    return;
  }

  // Cursor / generic sleek cube mascot
  const uint16_t body = rgb(0xCBD5E1);
  px(x, oy, u, 2.2f, 0.8f, 11.6f, 8.2f, body);
  px(x, oy, u, 3.2f, 2.0f, 9.6f, 5.2f, rgb(0x0F172A));
  drawMascotEyes(x, oy, u, mood, f, C_CYAN);
  px(x, oy, u, 5.0f, 9.4f, 6.0f, 1.1f, C_CYAN);
}
