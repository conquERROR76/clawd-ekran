#include "music.h"
#include <math.h>
#include "config.h"
#include "data.h"
#include "gfx.h"
#include "lang.h"

using namespace gfx;

static uint16_t g_art[MUSIC_ART_SIZE * MUSIC_ART_SIZE];
static bool g_hasArt = false;

static float g_angle = 0.0f;       // radians
static float g_armPos = 0.0f;      // 0 = parked, 1 = on record
static uint32_t g_lastTick = 0;
static bool g_showLyrics = false;

void musicToggleLyrics() { g_showLyrics = !g_showLyrics; }
void musicSetLyricsView(bool on) { g_showLyrics = on; }
bool musicIsLyricsView() { return g_showLyrics; }

// ------------------------------------------------------------ art upload
void musicSetArt(const uint8_t* rgb565LE, size_t len) {
  if (!rgb565LE || len < MUSIC_ART_BYTES) return;
  for (int i = 0; i < MUSIC_ART_SIZE * MUSIC_ART_SIZE; i++) {
    g_art[i] = static_cast<uint16_t>(rgb565LE[i * 2]) |
               (static_cast<uint16_t>(rgb565LE[i * 2 + 1]) << 8);
  }
  g_hasArt = true;
}

static int b64Val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

bool musicSetArtBase64(const char* b64, size_t len) {
  static uint8_t raw[MUSIC_ART_BYTES];
  size_t out = 0;
  uint32_t acc = 0;
  int bits = 0;
  for (size_t i = 0; i < len && out < MUSIC_ART_BYTES; i++) {
    int v = b64Val(b64[i]);
    if (v < 0) continue;
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      raw[out++] = static_cast<uint8_t>((acc >> bits) & 0xFF);
    }
  }
  if (out < MUSIC_ART_BYTES) return false;
  musicSetArt(raw, out);
  return true;
}

void musicClearArt() { g_hasArt = false; }
bool musicHasArt() { return g_hasArt; }

// ------------------------------------------------------------ animation
static bool isPlaying() {
  JsonObjectConst m = g_state["music"];
  return !m.isNull() && (m["playing"] | false);
}

void musicTick(uint32_t nowMs) {
  if (g_lastTick == 0) {
    g_lastTick = nowMs;
    return;
  }
  float dt = (nowMs - g_lastTick) / 1000.0f;
  if (dt > 0.25f) dt = 0.06f;
  g_lastTick = nowMs;

  const bool play = isPlaying();
  if (play) {
    // Smooth, unmistakable 3D vinyl rotation (~25 RPM)
    g_angle += dt * 2.6f;
    if (g_angle > 6.2831853f) g_angle -= 6.2831853f;
  }
  const float targetArm = play ? 1.0f : 0.0f;
  g_armPos += (targetArm - g_armPos) * min(1.0f, dt * 6.0f);
}

// ------------------------------------------------------------ helpers
static inline uint16_t addGlow565(uint16_t c, int boost) {
  int r = ((c >> 11) & 0x1F) + (boost >> 3);
  int g = ((c >> 5) & 0x3F) + (boost >> 2);
  int b = (c & 0x1F) + (boost >> 3);
  if (r > 31) r = 31;
  if (g > 63) g = 63;
  if (b > 31) b = 31;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

static void fmtTime(char* out, size_t n, int sec) {
  if (sec < 0) sec = 0;
  snprintf(out, n, "%d:%02d", sec / 60, sec % 60);
}

// ------------------------------------------------------------ 3D Vinyl
static void drawVinyl3D(int cx, int cy) {
  // 3D perspective squash on Y axis (~30 degree viewing angle)
  constexpr float TILT_Y = 0.86f;
  constexpr float INV_TILT = 1.0f / TILT_Y;
  constexpr int R_DISC = 64;
  constexpr int R_RIM = 66;
  constexpr int R_ART = 37;
  constexpr int R_LABEL_RING = 39;
  constexpr int R_HOLE = 6;
  constexpr int R_SPINDLE = 3;

  const int by0 = bandY();
  const int by1 = by0 + BAND_H;

  const int yMin = max(by0, cy - static_cast<int>(R_RIM * TILT_Y) - 2);
  const int yMax = min(by1 - 1, cy + static_cast<int>(R_RIM * TILT_Y) + 9);
  if (yMin > yMax) return;

  // Fixed-point rotation (Q10) for fast inner loop
  const int32_t cosQ = static_cast<int32_t>(cosf(-g_angle) * 1024.0f);
  const int32_t sinQ = static_cast<int32_t>(sinf(-g_angle) * 1024.0f);

  // Subtle shimmer of the vinyl specular band as the record spins
  const int sheenPhase = static_cast<int>(sinf(g_angle * 2.0f) * 8.0f);

  const uint16_t cShadow = rgb(0x0B0B0A);
  const uint16_t cEdge   = rgb(0x2D2A26);
  const uint16_t cVinyl0 = rgb(0x131312);
  const uint16_t cVinyl1 = rgb(0x1E1D1B);
  const uint16_t cRim    = rgb(0x3A3732);
  const uint16_t cHole   = rgb(0x111110);
  const uint16_t cPin    = rgb(0xD8D4CC);

  const int rDisc2 = R_DISC * R_DISC;
  const int rRim2  = R_RIM * R_RIM;
  const int rArt2  = R_ART * R_ART;
  const int rLbl2  = R_LABEL_RING * R_LABEL_RING;
  const int rHole2 = R_HOLE * R_HOLE;
  const int rPin2  = R_SPINDLE * R_SPINDLE;

  for (int py = yMin; py <= yMax; py++) {
    const int dyBase = py - cy;
    const int dy = static_cast<int>(dyBase * INV_TILT);
    const int dyEdge = static_cast<int>((dyBase - 4) * INV_TILT);
    const int dyShad = static_cast<int>((dyBase - 7) * INV_TILT);

    const int xStart = cx - R_RIM - 2;
    const int xEnd   = cx + R_RIM + 2;

    for (int px = xStart; px <= xEnd; px++) {
      const int dx = px - cx;
      const int r2 = dx * dx + dy * dy;

      if (r2 <= rRim2) {
        if (r2 <= rPin2) {
          pixel(px, py, cPin);
        } else if (r2 <= rHole2) {
          pixel(px, py, cHole);
        } else if (r2 <= rArt2) {
          // Rotate (dx, dy) into album art texture space
          const int32_t rx = (dx * cosQ - dy * sinQ) >> 10;
          const int32_t ry = (dx * sinQ + dy * cosQ) >> 10;
          uint16_t col;
          if (g_hasArt) {
            int tx = (rx * (MUSIC_ART_SIZE / 2)) / R_ART + (MUSIC_ART_SIZE / 2);
            int ty = (ry * (MUSIC_ART_SIZE / 2)) / R_ART + (MUSIC_ART_SIZE / 2);
            if (tx < 0) tx = 0; else if (tx >= MUSIC_ART_SIZE) tx = MUSIC_ART_SIZE - 1;
            if (ty < 0) ty = 0; else if (ty >= MUSIC_ART_SIZE) ty = MUSIC_ART_SIZE - 1;
            col = g_art[ty * MUSIC_ART_SIZE + tx];
          } else {
            // Fallback warm vinyl center label (Clawd orange + cream ring)
            if (r2 > (R_ART - 5) * (R_ART - 5)) col = rgb(0xE8E2D6);
            else if (ry < -4) col = C_CLAY;
            else col = C_CLAY_DK;
          }
          // Subtle top-left 3D glossy highlight on the spinning label
          if (dx + dy < -18 && dx + dy > -36) {
            col = addGlow565(col, 24);
          }
          pixel(px, py, col);
        } else if (r2 <= rLbl2) {
          pixel(px, py, C_SPOTIFY);  // crisp green accent ring around album art
        } else if (r2 <= rDisc2) {
          // Black vinyl with concentric grooves + 3D diagonal specular sheen
          const int rApprox = (r2 > 2600) ? (r2 >> 6) : (r2 >> 5);
          const bool groove = (rApprox & 1) == 0;
          uint16_t col = groove ? cVinyl0 : cVinyl1;

          // Classic vinyl hourglass light reflection along diagonal
          const int diag = dx + dy;
          const int anti = dx - dy;
          const int absDiag = diag < 0 ? -diag : diag;
          const int absAnti = anti < 0 ? -anti : anti;
          if (absDiag < 16 && absAnti > 22) {
            const int strength = 36 - absDiag * 2 + (sheenPhase >> 1);
            if (strength > 0) col = addGlow565(col, strength);
          }
          pixel(px, py, col);
        } else {
          // Outer chamfered vinyl rim
          pixel(px, py, (dy < 0) ? cRim : cEdge);
        }
      } else {
        // 3D extruded vinyl thickness below the disc
        const int r2Edge = dx * dx + dyEdge * dyEdge;
        if (r2Edge <= rRim2 && dyBase > 0) {
          pixel(px, py, cEdge);
        } else {
          // Soft drop shadow on the dark desk platter
          const int r2Shad = dx * dx + dyShad * dyShad;
          if (r2Shad <= rRim2 && dyBase > 0) {
            pixel(px, py, cShadow);
          }
        }
      }
    }
  }

  // Turntable tonearm (pivots from top-right of the disc)
  const int pivX = cx + 58;
  const int pivY = cy - 62;
  const float armAng = 0.22f + g_armPos * 0.42f;  // radians down-left
  const int elbowX = pivX - static_cast<int>(sinf(armAng) * 52.0f);
  const int elbowY = pivY + static_cast<int>(cosf(armAng) * 52.0f);
  const int tipX   = elbowX - static_cast<int>(sinf(armAng + 0.35f) * 18.0f);
  const int tipY   = elbowY + static_cast<int>(cosf(armAng + 0.35f) * 18.0f);

  // Pivot base
  circle(pivX, pivY, 9, rgb(0x2A2825));
  circle(pivX, pivY, 5, rgb(0xB8B4AC));
  // Arm shaft
  thickLine(pivX, pivY, elbowX, elbowY, 3, rgb(0xC8C4BC));
  thickLine(elbowX, elbowY, tipX, tipY, 4, rgb(0xE8E4DC));
  // Cartridge accent
  circle(tipX, tipY, 3, C_CLAY);
}

// ------------------------------------------------------------ lyrics panel
static void drawLyricsScreen(const char* clockStr, const char* title, bool playing) {
  char hdr[40];
  snprintf(hdr, sizeof(hdr), "SÖZLER · %s", title && *title ? title : "-");
  if (isPortrait()) {
    textFit(10, 21, hdr, F_LABEL, playing ? C_SPOTIFY : C_MUTED, 140);
    textR(230, 21, clockStr, F_SMALL, C_MUTED);
    JsonObjectConst lyr = g_state["music"]["lyrics"];
    JsonArrayConst lines = lyr["lines"].as<JsonArrayConst>();
    const int active = lyr["active"] | -1;
    if (lines.isNull() || lines.size() == 0) {
      rrect(10, 56, 220, 180, 8, C_PANEL);
      textC(120, 148, "Şarkı sözü bulunamadı", F_BODY_B, C_MUTED);
    } else {
      int i = 0;
      for (JsonVariantConst ln : lines) {
        const int y = 32 + i * 44;
        const bool cur = (i == active);
        rrect(10, y, 220, 39, 7, cur ? C_ROW_SEL : C_PANEL);
        if (cur) rect(10, y + 7, 4, 25, C_SPOTIFY);
        textFit(20, y + 24, jstr(ln, ""), cur ? F_BODY_B : F_BODY, cur ? C_TEXT : C_MUTED, 202);
        if (++i >= 5) break;
      }
    }
    rrect(8, 268, 70, 36, 8, C_ROW);
    textC(43, 291, "< Plak", F_LABEL, C_TEXT);
    rrect(84, 268, 72, 36, 8, playing ? C_SPOTIFY : C_ROW_SEL);
    textC(120, 291, playing ? "Duraklat" : "Oynat", F_LABEL, playing ? C_BG : C_TEXT);
    rrect(162, 268, 70, 36, 8, C_ROW);
    textC(197, 291, "İleri >", F_LABEL, C_TEXT);
    return;
  }

  textFit(14, 21, hdr, F_LABEL, playing ? C_SPOTIFY : C_MUTED, 144);
  textR(306, 21, clockStr, F_SMALL, C_MUTED);

  JsonObjectConst lyr = g_state["music"]["lyrics"];
  JsonArrayConst lines = lyr["lines"].as<JsonArrayConst>();
  const int active = lyr["active"] | -1;

  if (lines.isNull() || lines.size() == 0) {
    rrect(12, 46, 296, 134, 8, C_PANEL);
    textC(160, 114, "Şarkı sözü bulunamadı", F_BODY_B, C_MUTED);
  } else {
    int i = 0;
    for (JsonVariantConst ln : lines) {
      const int y = 32 + i * 39;
      const bool cur = (i == active);
      rrect(12, y, 296, 35, 7, cur ? C_ROW_SEL : C_PANEL);
      if (cur) rect(12, y + 6, 4, 23, C_SPOTIFY);
      textFit(22, y + 22, jstr(ln, ""), cur ? F_BODY_B : F_BODY, cur ? C_TEXT : C_MUTED, 276);
      if (++i >= 4) break;
    }
  }

  rrect(10, 194, 94, 34, 8, C_ROW);
  textC(57, 216, "< Plak", F_LABEL, C_TEXT);
  rrect(110, 194, 100, 34, 8, playing ? C_SPOTIFY : C_ROW_SEL);
  textC(160, 216, playing ? "Duraklat" : "Oynat", F_LABEL, playing ? C_BG : C_TEXT);
  rrect(216, 194, 94, 34, 8, C_ROW);
  textC(263, 216, "Sonraki >", F_LABEL, C_TEXT);
}

// ------------------------------------------------------------ full screen
void musicDraw(const char* clockStr, int dotCount, int dotActive, bool autoRotate) {
  JsonObjectConst m = g_state["music"];
  const bool hasTrack = !m.isNull() && strlen(jstr(m["title"])) > 0;
  const bool playing  = hasTrack && (m["playing"] | false);
  const char* app     = jstr(m["app"], L().music);

  if (g_showLyrics) {
    drawLyricsScreen(clockStr, jstr(m["title"], "-"), playing);
    return;
  }

  if (isPortrait()) {
    circle(14, 16, 4, playing ? C_SPOTIFY : C_MUTED);
    textFit(23, 20, app, F_LABEL, playing ? C_SPOTIFY : C_MUTED, 110);
    textR(230, 20, clockStr, F_SMALL, C_MUTED);

    // Centered 3D Vinyl turntable on upper half
    drawVinyl3D(112, 96);

    if (!hasTrack) {
      textC(120, 192, L().noMusic, F_MED, C_MUTED);
      textC(120, 214, "Spotify / Medya", F_SMALL, C_IDLE);
    } else {
      const char* title  = jstr(m["title"], "-");
      const char* artist = jstr(m["artist"], "");
      const int pos = m["pos"] | 0;
      const int dur = m["dur"] | 0;

      textFit(14, 182, title, F_LARGE, C_TEXT, 212);
      textFit(14, 202, artist, F_BODY, C_MUTED, 212);

      // Status pill + animated 5-bar equalizer
      const int eqY = 224;
      const char* stLbl = playing ? L().playing : L().paused;
      const int pillW = textW(stLbl, F_LABEL) + 12;
      rrect(14, eqY - 12, pillW, 16, 4, playing ? C_SPOTIFY : C_TRACK);
      text(20, eqY, stLbl, F_LABEL, playing ? C_BG : C_MUTED);

      const int eqX = 14 + pillW + 10;
      const uint32_t t = millis() / 90;
      for (int i = 0; i < 5; i++) {
        int h = playing ? (4 + static_cast<int>((sinf(t * 0.8f + i * 1.35f) * 0.5f + 0.5f) * 12.0f)) : 3;
        rrect(eqX + i * 7, eqY + 3 - h, 4, h, 1, playing ? C_SPOTIFY : C_DOT_OFF);
      }

      const int pct = (dur > 0) ? constrain(pos * 100 / dur, 0, 100) : 0;
      bar(14, 238, 212, 6, pct, playing ? C_SPOTIFY : C_MUTED, C_TRACK);
      char tPos[12], tDur[12];
      fmtTime(tPos, sizeof(tPos), pos);
      fmtTime(tDur, sizeof(tDur), dur);
      text(14, 258, tPos, F_MONO, C_SOFT);
      textR(226, 258, tDur, F_MONO, C_MUTED);
    }

    // Bottom buttons: Prev | Next | Sözler
    for (int i = 0; i < 2; i++) {
      int cx = 44 + i * 76, dir = i ? 1 : -1;
      rrect(cx - 34, 268, 68, 34, 9, rgb(0x332920));
      rrectLine(cx - 34, 268, 68, 34, 9, rgb(0xBC9164));
      for (int j = 0; j < 2; j++) for (int a = 0; a < 8; a++)
        rect(cx + dir * (j * 8 + a - 9), 277 + a, 2, 16 - 2 * a, rgb(0xFFDFB1));
      rect(cx + dir * 9, 277, 3, 16, rgb(0xFFDFB1));
    }
    rrect(162, 268, 68, 34, 8, C_PANEL);
    rrectLine(162, 268, 68, 34, 8, C_SPOTIFY);
    textC(196, 290, "Sözler", F_LABEL, C_TEXT);

    if (dotCount >= 2) {
      int total = 0;
      for (int i = 0; i < dotCount; i++) total += (i == dotActive ? 10 : 4) + (i ? 3 : 0);
      int x = (W - total) / 2;
      for (int i = 0; i < dotCount; i++) {
        const int w = (i == dotActive) ? 10 : 4;
        const uint16_t on = autoRotate ? C_CLAY : C_TEXT;
        rrect(x, 310, w, 4, 2, i == dotActive ? on : C_DOT_OFF);
        x += w + 3;
      }
    }
    return;
  }

  // Top bar
  circle(18, 17, 4, playing ? C_SPOTIFY : C_MUTED);
  textFit(27, 21, app, F_LABEL, playing ? C_SPOTIFY : C_MUTED, 118);
  textR(306, 21, clockStr, F_SMALL, C_MUTED);

  // 3D Vinyl turntable on the left
  drawVinyl3D(82, 124);

  // Track info panel on the right
  const int rx = 160;
  const int rw = 148;

  if (!hasTrack) {
    textWrap(rx, 96, L().noMusic, F_MED, C_MUTED, rw, 18, 2);
    textWrap(rx, 134, "Spotify / Medya", F_SMALL, C_IDLE, rw, 14, 2);
  } else {
    const char* title  = jstr(m["title"], "-");
    const char* artist = jstr(m["artist"], "");
    const int pos = m["pos"] | 0;
    const int dur = m["dur"] | 0;

    // Track title (up to 2 bold lines)
    int lines = textWrap(rx, 58, title, F_LARGE, C_TEXT, rw, 18, 2);
    int ay = 58 + lines * 18 + 2;
    textFit(rx, ay, artist, F_BODY, C_MUTED, rw);

    // Status pill + animated 5-bar equalizer
    const int eqY = 128;
    const char* stLbl = playing ? L().playing : L().paused;
    const int pillW = textW(stLbl, F_LABEL) + 12;
    rrect(rx, eqY - 12, pillW, 16, 4, playing ? C_SPOTIFY : C_TRACK);
    text(rx + 6, eqY, stLbl, F_LABEL, playing ? C_BG : C_MUTED);

    // 5 equalizer bars next to status pill
    const int eqX = rx + pillW + 10;
    const uint32_t t = millis() / 90;
    for (int i = 0; i < 5; i++) {
      int h = playing ? (4 + static_cast<int>((sinf(t * 0.8f + i * 1.35f) * 0.5f + 0.5f) * 12.0f)) : 3;
      rrect(eqX + i * 7, eqY + 3 - h, 4, h, 1, playing ? C_SPOTIFY : C_DOT_OFF);
    }

    // Progress bar & timestamps
    const int pct = (dur > 0) ? constrain(pos * 100 / dur, 0, 100) : 0;
    bar(rx, 164, rw, 6, pct, playing ? C_SPOTIFY : C_MUTED, C_TRACK);

    char tPos[12], tDur[12];
    fmtTime(tPos, sizeof(tPos), pos);
    fmtTime(tDur, sizeof(tDur), dur);
    text(rx, 184, tPos, F_MONO, C_SOFT);
    textR(rx + rw, 184, tDur, F_MONO, C_MUTED);
  }

  for (int i=0;i<2;i++) {
    int cx=57+i*103, dir=i?1:-1;
    rrect(cx-48,190,96,35,10,rgb(0x332920));
    rrectLine(cx-48,190,96,35,10,rgb(0xBC9164));
    for(int j=0;j<2;j++) for(int a=0;a<10;a++)
      rect(cx+dir*(j*10+a-11),199+a,2,18-2*a,rgb(0xFFDFB1));
    rect(cx+dir*11,199,3,18,rgb(0xFFDFB1));
  }
  // Easy-to-tap Lyrics toggle button at bottom-right
  rrect(222, 195, 86, 27, 7, C_PANEL);
  rrectLine(222, 195, 86, 27, 7, C_SPOTIFY);
  textC(265, 213, "Sözler", F_LABEL, C_TEXT);

  // Page dots at bottom
  if (dotCount >= 2) {
    int total = 0;
    for (int i = 0; i < dotCount; i++) total += (i == dotActive ? 14 : 5) + (i ? 4 : 0);
    int x = (W - total) / 2;
    for (int i = 0; i < dotCount; i++) {
      const int w = (i == dotActive) ? 14 : 5;
      const uint16_t on = autoRotate ? C_CLAY : C_TEXT;
      rrect(x, 229, w, 5, 2, i == dotActive ? on : C_DOT_OFF);
      x += w + 4;
    }
  }
}
