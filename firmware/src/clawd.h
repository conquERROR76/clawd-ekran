#pragma once
#include <Arduino.h>

enum Mood : uint8_t { MOOD_IDLE, MOOD_WORKING, MOOD_WAITING, MOOD_HAPPY, MOOD_SLEEP };

struct ClawdGear {
  const char* kafa  = "";  // baret, tac, pervane, kep-kirmizi, bere
  const char* boyun = "";  // fular, papyon, kamera
  const char* yuz   = "";  // gozluk, gozluk-3d
  const char* el    = "";  // injector
  const char* govde = "";  // takim-mor
  const char* job   = "";  // kod, video, arama, calisma, dusun, plan, hata
};

// Draws Clawd as pixel art with optional project accessories & job animation.
void clawdDraw(int x, int y, int size, Mood mood, uint32_t frame,
               uint16_t body, uint16_t eye, const ClawdGear* gear = nullptr);

// Draws app-specific mascot (antigravity, codex/chatgpt, cursor, gemini, or claude).
void mascotDraw(int x, int y, int size, const char* app, Mood mood, uint32_t frame,
                uint16_t eyeBg, const ClawdGear* gear = nullptr);

uint16_t mascotAccent(const char* app);

inline int clawdHeight(int size) { return size * 15 / 16; }
