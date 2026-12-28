#include "macro_img.h"
#include <stdlib.h>
#include "gfx.h"

namespace {

constexpr int SLOT_COUNT = 12;
constexpr int MAX_PAL = 128;
constexpr int MAX_PIX = 3600;
constexpr int MAX_RAW = 6 + MAX_PAL * 2 + MAX_PIX;

struct MacroSprite {
  bool used = false;
  uint8_t bank = 0;
  uint8_t btn = 0;
  uint8_t w = 0;
  uint8_t h = 0;
  uint8_t nframes = 1;
  uint8_t delay10 = 12;
  uint8_t palCount = 0;
  uint32_t touchSeq = 0;
  uint16_t* pal = nullptr;
  uint8_t* pix = nullptr;
};

static MacroSprite g_slots[SLOT_COUNT];
static uint32_t g_seq = 1;

static void freeSprite(MacroSprite& sp) {
  if (sp.pal) { free(sp.pal); sp.pal = nullptr; }
  if (sp.pix) { free(sp.pix); sp.pix = nullptr; }
  sp.used = false;
  sp.w = 0;
  sp.h = 0;
  sp.nframes = 1;
  sp.palCount = 0;
}

static int b64Val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

static int findSlot(uint8_t bank, uint8_t btn) {
  for (int i = 0; i < SLOT_COUNT; i++) {
    if (g_slots[i].used && g_slots[i].bank == bank && g_slots[i].btn == btn) return i;
  }
  return -1;
}

static int allocSlot(uint8_t bank, uint8_t btn) {
  int idx = findSlot(bank, btn);
  if (idx >= 0) return idx;
  for (int i = 0; i < SLOT_COUNT; i++) {
    if (!g_slots[i].used) return i;
  }
  int oldest = 0;
  for (int i = 1; i < SLOT_COUNT; i++) {
    if (g_slots[i].touchSeq < g_slots[oldest].touchSeq) oldest = i;
  }
  return oldest;
}

}  // namespace

void macroImgClear(uint8_t bank, uint8_t btn) {
  const int idx = findSlot(bank, btn);
  if (idx >= 0) freeSprite(g_slots[idx]);
}

bool macroImgSetBase64(uint8_t bank, uint8_t btn, const char* b64, size_t len) {
  if (bank > 1 || btn >= 12 || !b64 || len == 0) return false;
  if (len == 3 && !strncmp(b64, "CLR", 3)) {
    macroImgClear(bank, btn);
    return true;
  }
  const size_t estBytes = min<size_t>(MAX_RAW, (len * 3) / 4 + 4);
  uint8_t* raw = static_cast<uint8_t*>(malloc(estBytes));
  if (!raw) return false;

  size_t out = 0;
  uint32_t acc = 0;
  int bits = 0;
  for (size_t i = 0; i < len && out < estBytes; i++) {
    const int v = b64Val(b64[i]);
    if (v < 0) continue;
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      raw[out++] = static_cast<uint8_t>((acc >> bits) & 0xFF);
    }
  }
  if (out < 10 || raw[0] != 0x4D) {
    free(raw);
    return false;
  }
  const uint8_t w = raw[1];
  const uint8_t h = raw[2];
  const uint8_t nframes = raw[3];
  const uint8_t delay10 = max<uint8_t>(6, raw[4]);
  const uint8_t palCount = raw[5];
  if (w == 0 || h == 0 || w > 60 || h > 60 || nframes == 0 || nframes > 12 || palCount < 2 || palCount > MAX_PAL) {
    free(raw);
    return false;
  }
  const size_t pixBytes = static_cast<size_t>(w) * h * nframes;
  const size_t need = 6 + static_cast<size_t>(palCount) * 2 + pixBytes;
  if (pixBytes > MAX_PIX || out < need) {
    free(raw);
    return false;
  }

  const int idx = allocSlot(bank, btn);
  MacroSprite& sp = g_slots[idx];
  freeSprite(sp);

  uint16_t* palBuf = static_cast<uint16_t*>(malloc(static_cast<size_t>(palCount) * sizeof(uint16_t)));
  uint8_t* pixBuf = static_cast<uint8_t*>(malloc(pixBytes));
  if (!palBuf || !pixBuf) {
    if (palBuf) free(palBuf);
    if (pixBuf) free(pixBuf);
    free(raw);
    return false;
  }

  for (int c = 0; c < palCount; c++) {
    const size_t off = 6 + static_cast<size_t>(c) * 2;
    palBuf[c] = static_cast<uint16_t>(raw[off]) | (static_cast<uint16_t>(raw[off + 1]) << 8);
  }
  memcpy(pixBuf, raw + 6 + static_cast<size_t>(palCount) * 2, pixBytes);
  free(raw);

  sp.used = true;
  sp.bank = bank;
  sp.btn = btn;
  sp.w = w;
  sp.h = h;
  sp.nframes = nframes;
  sp.delay10 = delay10;
  sp.palCount = palCount;
  sp.touchSeq = g_seq++;
  sp.pal = palBuf;
  sp.pix = pixBuf;
  return true;
}

bool macroImgHas(uint8_t bank, uint8_t btn) {
  return findSlot(bank, btn) >= 0;
}

bool macroImgHasAnim(uint8_t bank) {
  for (int i = 0; i < SLOT_COUNT; i++) {
    if (g_slots[i].used && g_slots[i].bank == bank && g_slots[i].nframes > 1) return true;
  }
  return false;
}

void macroImgDraw(uint8_t bank, uint8_t btn, int tx, int ty, int tw, int th, uint32_t nowMs) {
  const int idx = findSlot(bank, btn);
  if (idx < 0 || tw <= 2 || th <= 2) return;
  const MacroSprite& sp = g_slots[idx];
  if (sp.w == 0 || sp.h == 0 || !sp.pal || !sp.pix) return;

  int dw = tw;
  int dh = (dw * sp.h) / sp.w;
  if (dh > th) {
    dh = th;
    dw = (dh * sp.w) / sp.h;
  }
  if (dw < 4 || dh < 4) return;
  const int ox = tx + (tw - dw) / 2;
  const int oy = ty + (th - dh) / 2;

  const int by0 = gfx::bandY();
  const int by1 = by0 + gfx::BAND_H;
  const int yStart = max(0, by0 - oy);
  const int yEnd = min(dh, by1 - oy);
  if (yStart >= yEnd) return;

  const uint32_t frameMs = max<uint32_t>(60, static_cast<uint32_t>(sp.delay10) * 10);
  const uint8_t fr = (sp.nframes > 1) ? static_cast<uint8_t>((nowMs / frameMs) % sp.nframes) : 0;
  const uint8_t* frameData = sp.pix + static_cast<size_t>(fr) * sp.w * sp.h;

  for (int dy = yStart; dy < yEnd; dy++) {
    const int sy = (dy * sp.h) / dh;
    const uint8_t* rowPtr = frameData + sy * sp.w;
    const int py = oy + dy;
    for (int dx = 0; dx < dw; dx++) {
      const int sx = (dx * sp.w) / dw;
      const uint8_t ci = rowPtr[sx];
      if (ci != 0 && ci < sp.palCount) {
        gfx::pixel(ox + dx, py, sp.pal[ci]);
      }
    }
  }
}
