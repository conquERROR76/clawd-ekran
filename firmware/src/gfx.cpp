#include "gfx.h"
#include "config.h"

uint16_t C_BG       = rgb(0x141413);
uint16_t C_PANEL    = rgb(0x1F1E1C);
uint16_t C_TRACK    = rgb(0x34322E);
uint16_t C_TEXT     = rgb(0xFAF9F5);
uint16_t C_MUTED    = rgb(0xA8A49C);
uint16_t C_SOFT     = rgb(0xCFCBC2);
uint16_t C_CLAY     = rgb(0xD97757);
uint16_t C_CLAY_LT  = rgb(0xE08A6B);
uint16_t C_CLAY_DK  = rgb(0xA9553A);
uint16_t C_ROW      = rgb(0x1A1917);
uint16_t C_ROW_SEL  = rgb(0x2A2825);
uint16_t C_ROW_LINE = rgb(0x262421);
uint16_t C_DOT_OFF  = rgb(0x4A4844);

static uint8_t s_uiTheme = 0;

uint8_t themeGet() { return s_uiTheme; }

const char* themeName(uint8_t idx) {
  static const char* NAMES[4] = {"Siyah Koyu", "Lacivert Koyu", "Beyaz", "Bykyo"};
  return NAMES[idx & 3];
}

void themeApply(uint8_t idx) {
  s_uiTheme = idx & 3;
  if (s_uiTheme == 0) {
    // 0: Siyah Koyu (Classic Clawd dark)
    C_BG       = rgb(0x141413);
    C_PANEL    = rgb(0x1F1E1C);
    C_TRACK    = rgb(0x34322E);
    C_TEXT     = rgb(0xFAF9F5);
    C_MUTED    = rgb(0xA8A49C);
    C_SOFT     = rgb(0xCFCBC2);
    C_CLAY     = rgb(0xD97757);
    C_CLAY_LT  = rgb(0xE08A6B);
    C_CLAY_DK  = rgb(0xA9553A);
    C_ROW      = rgb(0x1A1917);
    C_ROW_SEL  = rgb(0x2A2825);
    C_ROW_LINE = rgb(0x262421);
    C_DOT_OFF  = rgb(0x4A4844);
  } else if (s_uiTheme == 1) {
    // 1: Lacivert Koyu (Midnight Navy)
    C_BG       = rgb(0x0B132B);
    C_PANEL    = rgb(0x152242);
    C_TRACK    = rgb(0x263963);
    C_TEXT     = rgb(0xF0F6FF);
    C_MUTED    = rgb(0x8CA0C4);
    C_SOFT     = rgb(0xC3D4EE);
    C_CLAY     = rgb(0x38BDF8);
    C_CLAY_LT  = rgb(0x7DD3FC);
    C_CLAY_DK  = rgb(0x0284C7);
    C_ROW      = rgb(0x111C38);
    C_ROW_SEL  = rgb(0x1E305C);
    C_ROW_LINE = rgb(0x203159);
    C_DOT_OFF  = rgb(0x394D7A);
  } else if (s_uiTheme == 2) {
    // 2: Beyaz Tema (Clean Light)
    C_BG       = rgb(0xF3F4F6);
    C_PANEL    = rgb(0xFFFFFF);
    C_TRACK    = rgb(0xD1D5DB);
    C_TEXT     = rgb(0x111827);
    C_MUTED    = rgb(0x4B5563);
    C_SOFT     = rgb(0x374151);
    C_CLAY     = rgb(0xD97757);
    C_CLAY_LT  = rgb(0xC25E3E);
    C_CLAY_DK  = rgb(0x9A3E24);
    C_ROW      = rgb(0xE5E7EB);
    C_ROW_SEL  = rgb(0xDBEAFE);
    C_ROW_LINE = rgb(0xD1D5DB);
    C_DOT_OFF  = rgb(0x9CA3AF);
  } else {
    // 3: Bykyo Teması (Obsidian Violet + Amber/Coral Gold)
    C_BG       = rgb(0x110B1E);
    C_PANEL    = rgb(0x1E1436);
    C_TRACK    = rgb(0x352559);
    C_TEXT     = rgb(0xFAF5FF);
    C_MUTED    = rgb(0xB4A2D4);
    C_SOFT     = rgb(0xDDD1F5);
    C_CLAY     = rgb(0xFF6B35);
    C_CLAY_LT  = rgb(0xF59E0B);
    C_CLAY_DK  = rgb(0xC2410C);
    C_ROW      = rgb(0x170F2B);
    C_ROW_SEL  = rgb(0x2B1C4D);
    C_ROW_LINE = rgb(0x2E1F52);
    C_DOT_OFF  = rgb(0x523B82);
  }
}

namespace gfx {

int W = 320;
int H = 240;
int BAND_H = 48;

static TFT_eSprite* spr = nullptr;
static U8g2_for_TFT_eSPI u8f;
static int OY = 0;  // y offset of the strip currently being drawn

static inline bool offBand(int y, int h) { return y + h < OY || y > OY + BAND_H; }

bool isPortrait() { return H > W; }

void setPortrait(bool portrait) {
  const int nw = portrait ? 240 : 320;
  const int nh = portrait ? 320 : 240;
  const int nb = portrait ? 64 : 48;
  const bool changed = (nw != W || nh != H || nb != BAND_H);
  W = nw;
  H = nh;
  BAND_H = nb;
  if (spr && changed) {
    spr->deleteSprite();
    spr->setColorDepth(16);
    spr->createSprite(W, BAND_H);
    u8f.begin(*spr);
    u8f.setFontMode(1);
    u8f.setFontDirection(0);
  }
}

void begin(TFT_eSPI& tft, bool portrait) {
  W = portrait ? 240 : 320;
  H = portrait ? 320 : 240;
  BAND_H = portrait ? 64 : 48;
  spr = new TFT_eSprite(&tft);
  spr->setColorDepth(16);
  spr->createSprite(W, BAND_H);
  u8f.begin(*spr);
  u8f.setFontMode(1);       // transparent background
  u8f.setFontDirection(0);
}

void frame(uint16_t bg, void (*draw)()) {
  for (int y = 0; y < H; y += BAND_H) {
    OY = y;
    spr->fillSprite(bg);
    draw();
    spr->pushSprite(0, y);
  }
}

void rect(int x, int y, int w, int h, uint16_t c) {
  if (w <= 0 || h <= 0 || offBand(y, h)) return;
  spr->fillRect(x, y - OY, w, h, c);
}

void rrect(int x, int y, int w, int h, int r, uint16_t c) {
  if (w <= 0 || h <= 0 || offBand(y, h)) return;
  spr->fillRoundRect(x, y - OY, w, h, r, c);
}

void rrectLine(int x, int y, int w, int h, int r, uint16_t c) {
  if (w <= 0 || h <= 0 || offBand(y, h)) return;
  spr->drawRoundRect(x, y - OY, w, h, r, c);
}

void circle(int x, int y, int r, uint16_t c) {
  if (offBand(y - r, 2 * r)) return;
  spr->fillCircle(x, y - OY, r, c);
}

void hline(int x, int y, int w, uint16_t c) {
  if (offBand(y, 1)) return;
  spr->drawFastHLine(x, y - OY, w, c);
}

void line(int x0, int y0, int x1, int y1, uint16_t c) {
  int minY = min(y0, y1), maxY = max(y0, y1);
  if (maxY < OY || minY > OY + BAND_H) return;
  spr->drawLine(x0, y0 - OY, x1, y1 - OY, c);
}

void thickLine(int x0, int y0, int x1, int y1, int r, uint16_t c) {
  int minY = min(y0, y1) - r, maxY = max(y0, y1) + r;
  if (maxY < OY || minY > OY + BAND_H) return;
  spr->drawWideLine(x0, y0 - OY, x1, y1 - OY, r, c);
}

void pixel(int x, int y, uint16_t c) {
  if (y < OY || y >= OY + BAND_H || x < 0 || x >= W) return;
  spr->drawPixel(x, y - OY, c);
}

int bandY() { return OY; }

void ring(int cx, int cy, int r, int ir, int pct, uint16_t fg, uint16_t track, uint16_t bg) {
  if (offBand(cy - r, 2 * r)) return;
  int y = cy - OY;
  spr->drawSmoothArc(cx, y, r, ir, 0, 360, track, bg, false);
  int a = constrain(pct, 0, 100) * 360 / 100;
  if (a <= 0) return;
  // TFT_eSPI angles: 0 = 6 o'clock, clockwise. 180 = 12 o'clock.
  int e = 180 + a;
  if (e <= 360) {
    spr->drawSmoothArc(cx, y, r, ir, 180, e, fg, bg, false);
  } else {
    spr->drawSmoothArc(cx, y, r, ir, 180, 360, fg, bg, false);
    spr->drawSmoothArc(cx, y, r, ir, 0, e - 360, fg, bg, false);
  }
}

void bar(int x, int y, int w, int h, int pct, uint16_t fg, uint16_t track) {
  int r = h / 2;
  rrect(x, y, w, h, r, track);
  int fw = w * constrain(pct, 0, 100) / 100;
  if (fw > 0) rrect(x, y, max(fw, h), h, r, fg);
}

int textW(const char* s, const uint8_t* font) {
  u8f.setFont(font);
  return u8f.getUTF8Width(s ? s : "");
}

void text(int x, int y, const char* s, const uint8_t* font, uint16_t c) {
  if (!s || !*s) return;
  if (y + 12 < OY || y - 64 > OY + BAND_H) return;
  u8f.setFont(font);
  u8f.setFontMode(1);  // setFont() switches back to a solid black background, so set it every time
  u8f.setForegroundColor(c);
  u8f.drawUTF8(x, y - OY, s);
}

void textR(int xRight, int y, const char* s, const uint8_t* font, uint16_t c) {
  text(xRight - textW(s, font), y, s, font, c);
}

void textC(int xCenter, int y, const char* s, const uint8_t* font, uint16_t c) {
  text(xCenter - textW(s, font) / 2, y, s, font, c);
}

// Removes the last UTF-8 code point from buf (in place).
static void popCodepoint(char* buf) {
  size_t n = strlen(buf);
  if (!n) return;
  n--;
  while (n > 0 && (static_cast<uint8_t>(buf[n]) & 0xC0) == 0x80) n--;
  buf[n] = 0;
}

// Fits buf into maxW, appending "..." when cut (or always, when force is set).
static void fitInto(char* buf, const uint8_t* font, int maxW, bool force) {
  u8f.setFont(font);
  if (!force && u8f.getUTF8Width(buf) <= maxW) return;
  const int dots = u8f.getUTF8Width("...");
  while (*buf && u8f.getUTF8Width(buf) + dots > maxW) popCodepoint(buf);
  size_t n = strlen(buf);
  while (n > 0 && buf[n - 1] == ' ') buf[--n] = 0;
  strcat(buf, "...");
}

void textFit(int x, int y, const char* s, const uint8_t* font, uint16_t c, int maxW) {
  if (!s) return;
  char buf[256];
  strlcpy(buf, s, sizeof(buf) - 4);
  fitInto(buf, font, maxW, false);
  text(x, y, buf, font, c);
}

int textWrap(int x, int y, const char* s, const uint8_t* font, uint16_t c,
             int maxW, int lineH, int maxLines) {
  if (!s) return 0;
  char cand[256];
  char line[256];
  u8f.setFont(font);
  const char* p = s;
  int lines = 0;
  while (*p && lines < maxLines) {
    while (*p == ' ' || *p == '\n') p++;
    if (!*p) break;
    const char* end = p;
    const char* q = p;
    while (true) {
      const char* we = q;
      while (*we && *we != ' ' && *we != '\n') we++;
      size_t n = min<size_t>(we - p, sizeof(cand) - 1);
      memcpy(cand, p, n);
      cand[n] = 0;
      u8f.setFont(font);
      if (end != p && u8f.getUTF8Width(cand) > maxW) break;
      end = we;
      if (!*we || *we == '\n') break;
      q = we;
      while (*q == ' ') q++;
      if (!*q) break;
    }
    size_t n = min<size_t>(end - p, sizeof(line) - 4);
    memcpy(line, p, n);
    line[n] = 0;
    const char* rest = end;
    while (*rest == ' ' || *rest == '\n') rest++;
    const bool lastLine = (lines == maxLines - 1);
    fitInto(line, font, maxW, lastLine && *rest);
    text(x, y + lines * lineH, line, font, c);
    lines++;
    p = end;
  }
  return lines;
}

}  // namespace gfx
