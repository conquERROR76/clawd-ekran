#pragma once
// The device keeps the latest state pushed by the PC companion as one JSON
// document. Format: docs/protocol.md
#include <ArduinoJson.h>

extern JsonDocument g_state;
extern uint32_t g_stateVersion;   // bumps on every accepted update
extern uint32_t g_lastUpdateMs;   // millis() of the last update from the PC
extern bool g_haveLiveData;       // false while showing the built-in demo
extern uint8_t g_audioBeat;       // live PC audio output peak 0..100
extern uint32_t g_audioBeatMs;    // millis() of last BEAT update

// Live 10 Hz cursor color stream (COL:RRGGBB)
extern bool g_liveColorValid;
extern uint8_t g_liveColorR;
extern uint8_t g_liveColorG;
extern uint8_t g_liveColorB;
extern uint32_t g_liveColorMs;

// Bit-packed QR code state (QRT:<text>)
extern bool g_qrReady;
extern uint32_t g_qrVersion;
extern uint8_t g_qrSize;
extern uint8_t g_qrModules[57 * 57 / 8 + 8];
extern char g_qrText[64];

bool applyStateJson(const char* json, size_t len);
void loadDemoState();

bool qrEncodeText(const char* text);
bool qrGetModule(int x, int y);

// Remote command FIFO queue from PC hotkeys (POST /cmd or USB Serial {"cmd":"..."})
void setRemoteCmd(const char* cmd);
bool consumeRemoteCmd(char* out, size_t n);

// Small helpers for reading the document.
const char* jstr(JsonVariantConst v, const char* def = "");
uint16_t jcolor(JsonVariantConst v, uint16_t def);
