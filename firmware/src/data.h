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

bool applyStateJson(const char* json, size_t len);
void loadDemoState();

// Remote command from PC hotkeys (POST /cmd or USB Serial {"cmd":"..."})
void setRemoteCmd(const char* cmd);
bool consumeRemoteCmd(char* out, size_t n);

// Small helpers for reading the document.
const char* jstr(JsonVariantConst v, const char* def = "");
uint16_t jcolor(JsonVariantConst v, uint16_t def);
