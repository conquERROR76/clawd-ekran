#pragma once
// Full-screen Face Mode with 6 SFW themes (Klasik Clawd, 3 anime-inspired SFW faces,
// Retro B-MO, and Cyber Visor) + project gear & media personas.
#include <Arduino.h>
#include "clawd.h"

constexpr uint8_t FACE_THEME_COUNT = 6;

void faceSetTheme(uint8_t idx);
uint8_t faceGetTheme();
const char* faceThemeName(uint8_t idx);
uint16_t faceThemeBg(uint8_t idx);

void faceUpdate(Mood mood, bool happy, bool night, uint32_t now);
void faceDraw();
