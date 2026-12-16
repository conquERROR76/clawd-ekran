#pragma once
// Full-screen Face Mode with 12 themes:
//   0..3  AI Persona Faces (Claude, Antigravity/Gemini, Codex/ChatGPT, T3 Code) — support AI-Done celebration
//   4..6  Work App Personas (Video Editing, Graphic Design, Web Browser)
//   7..11 Fun / Anime SFW Faces (Neko-chan, Hoshino, Akane, Retro B-MO, Cyber Visor)
#include <Arduino.h>
#include "clawd.h"

constexpr uint8_t FACE_THEME_COUNT = 12;

void faceSetTheme(uint8_t idx);
uint8_t faceGetTheme();
const char* faceThemeName(uint8_t idx);
uint16_t faceThemeBg(uint8_t idx);

uint8_t faceThemeForApp(const char* app);
bool faceIsAiTheme(uint8_t idx);

void faceUpdate(Mood mood, bool happy, bool aiDone, bool night, uint32_t now);
void faceDraw(int8_t themeOverride = -1);
