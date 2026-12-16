#include "data.h"
#include "config.h"
#include <qrcode.h>

JsonDocument g_state;
uint32_t g_stateVersion = 0;
uint32_t g_lastUpdateMs = 0;
bool g_haveLiveData = false;
uint8_t g_audioBeat = 0;
uint32_t g_audioBeatMs = 0;

bool g_liveColorValid = false;
uint8_t g_liveColorR = 217;
uint8_t g_liveColorG = 119;
uint8_t g_liveColorB = 87;
uint32_t g_liveColorMs = 0;

bool g_qrReady = false;
uint32_t g_qrVersion = 0;
uint8_t g_qrSize = 0;
uint8_t g_qrModules[57 * 57 / 8 + 8] = {0};
char g_qrText[64] = "";

// 8-slot FIFO queue for instant hotkey delivery without dropping rapid presses
static constexpr int CMD_Q_CAP = 8;
static char g_cmdQ[CMD_Q_CAP][32];
static uint8_t g_cmdHead = 0;
static uint8_t g_cmdTail = 0;

void setRemoteCmd(const char* cmd) {
  if (!cmd || !*cmd) return;
  const uint8_t next = (g_cmdHead + 1) % CMD_Q_CAP;
  if (next == g_cmdTail) {
    g_cmdTail = (g_cmdTail + 1) % CMD_Q_CAP;
  }
  strlcpy(g_cmdQ[g_cmdHead], cmd, sizeof(g_cmdQ[0]));
  g_cmdHead = next;
}

bool consumeRemoteCmd(char* out, size_t n) {
  if (g_cmdHead == g_cmdTail) return false;
  strlcpy(out, g_cmdQ[g_cmdTail], n);
  g_cmdTail = (g_cmdTail + 1) % CMD_Q_CAP;
  return true;
}

bool qrEncodeText(const char* text) {
  if (!text || !*text) return false;
  const size_t len = strlen(text);
  // ECC_LOW byte-mode capacities for versions 1..10
  static const uint16_t CAP[10] = {17, 32, 53, 78, 106, 134, 154, 192, 230, 271};
  uint8_t ver = 10;
  for (uint8_t i = 0; i < 10; i++) {
    if (len <= CAP[i]) {
      ver = i + 1;
      break;
    }
  }
  char buf[272];
  strlcpy(buf, text, min<size_t>(sizeof(buf), CAP[ver - 1] + 1));

  QRCode qrcode;
  uint8_t qrcodeData[420];
  if (qrcode_initText(&qrcode, qrcodeData, ver, ECC_LOW, buf) != 0) {
    return false;
  }
  g_qrSize = qrcode.size;
  memset(g_qrModules, 0, sizeof(g_qrModules));
  for (uint8_t y = 0; y < qrcode.size; y++) {
    for (uint8_t x = 0; x < qrcode.size; x++) {
      if (qrcode_getModule(&qrcode, x, y)) {
        const int bit = y * qrcode.size + x;
        g_qrModules[bit >> 3] |= (1 << (bit & 7));
      }
    }
  }
  strlcpy(g_qrText, buf, sizeof(g_qrText));
  g_qrReady = true;
  g_qrVersion++;
  return true;
}

bool qrGetModule(int x, int y) {
  if (!g_qrReady || x < 0 || y < 0 || x >= g_qrSize || y >= g_qrSize) return false;
  const int bit = y * g_qrSize + x;
  return (g_qrModules[bit >> 3] & (1 << (bit & 7))) != 0;
}

// Shown until the PC companion sends real data.
static const char DEMO_JSON[] PROGMEM = R"JSON({
  "v": 8,
  "lang": "tr",
  "mode": "working",
  "dt": {
    "y": 2026, "m": 12, "d": 16, "wd": 2, "dim": 31, "first_wd": 1,
    "h": 20, "min": 55, "s": 0, "mn": "Aralık", "dn": "Çarşamba"
  },
  "weather": {
    "city": "İstanbul", "temp": 12, "code": 1, "desc": "Parçalı Bulutlu",
    "aqi": 24, "aqi_lbl": "İyi", "rain": 20
  },
  "color": {
    "hex": "#D97757", "r": 217, "g": 119, "b": 87, "h": 15, "s": 63, "l": 60,
    "locked": false, "hist": ["#D97757", "#60A5FA", "#8FC27A", "#F2C14E", "#A78BFA", "#E63946"]
  },
  "home": {
    "app": "antigravity",
    "title": "Çalışıyor",
    "project": "ClawdPad",
    "sub": "PC köprüsü bekleniyor",
    "gear": { "yuz": "gozluk", "job": "kod" }
  },
  "limits": [
    {
      "name": "Claude Code",
      "short": "Claude",
      "color": "#D97757",
      "p5": 42,
      "r5": "2s 15d",
      "pw": 31,
      "rw": "Pzt 09:00"
    },
    {
      "name": "Antigravity",
      "short": "AGY",
      "color": "#60A5FA",
      "p5": 25,
      "r5": "3s 40d",
      "pw": 19,
      "rw": "Çar 12:00"
    }
  ],
  "antigravity": {
    "auto": false, "gem_w": 43, "gem_wr": "5g 3s", "gem_5": 63, "gem_5r": "4s 6d",
    "cg_w": 82, "cg_wr": "6g 21s", "cg_5": 64, "cg_5r": "2s 47d"
  },
  "music": {
    "app": "SPOTIFY",
    "title": "Clawd Lo-Fi Beats",
    "artist": "Bekleniyor...",
    "playing": true,
    "pos": 64,
    "dur": 210
  },
  "live": {
    "project": "desk-buddy",
    "elapsed": "12:04",
    "meta": "Antigravity · Çalışıyor",
    "tag": "EDIT",
    "target": "src/ui.cpp",
    "desc": "Polishing screens",
    "steps": [
      {"tag": "READ", "text": "src/ui.cpp", "ago": "18s"},
      {"tag": "BASH", "text": "pio run -e cyd2usb", "ago": "41s"}
    ],
    "todo_done": 3,
    "todo_total": 5
  },
  "attention": null,
  "done": null,
  "sessions": []
})JSON";

bool applyStateJson(const char* json, size_t len) {
  JsonDocument tmp;
  DeserializationError err = deserializeJson(tmp, json, len);
  if (err) {
    Serial.printf("[data] bad JSON: %s\n", err.c_str());
    return false;
  }
  if (!tmp.is<JsonObject>()) return false;
  // Remote hotkey command-only packet: {"cmd":"next"}
  if (tmp["cmd"].is<const char*>() && tmp["home"].isNull() && tmp["limits"].isNull()) {
    setRemoteCmd(tmp["cmd"].as<const char*>());
    g_lastUpdateMs = millis();
    return true;
  }
  g_state = std::move(tmp);
  g_stateVersion++;
  g_lastUpdateMs = millis();
  g_haveLiveData = true;
  return true;
}

void loadDemoState() {
  deserializeJson(g_state, DEMO_JSON);
  g_stateVersion++;
  g_haveLiveData = false;
}

const char* jstr(JsonVariantConst v, const char* def) {
  const char* s = v.as<const char*>();
  return s ? s : def;
}

uint16_t jcolor(JsonVariantConst v, uint16_t def) {
  const char* s = v.as<const char*>();
  if (!s || s[0] != '#' || strlen(s) != 7) return def;
  return rgb(strtoul(s + 1, nullptr, 16));
}
