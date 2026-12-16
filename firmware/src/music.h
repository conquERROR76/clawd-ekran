#pragma once
// 3D tilted rotating vinyl music player screen for Clawd Ekran.
// Receives 80x80 RGB565 (little-endian) album cover art from the PC bridge
// via HTTP POST /art or USB Serial (ART:<base64>).
#include <Arduino.h>

constexpr int MUSIC_ART_SIZE = 80;
constexpr size_t MUSIC_ART_BYTES = MUSIC_ART_SIZE * MUSIC_ART_SIZE * 2;

void musicSetArt(const uint8_t* rgb565LE, size_t len);
bool musicSetArtBase64(const char* b64, size_t len);
void musicClearArt();
bool musicHasArt();

// Advances rotation angle & tonearm animation; call every frame on SCR_MUSIC.
void musicTick(uint32_t nowMs);

// Toggle or inspect Spotify/LRCLIB lyrics overlay on SCR_MUSIC.
void musicToggleLyrics();
void musicSetLyricsView(bool on);
bool musicIsLyricsView();

// Draws the full music player screen inside gfx::frame().
void musicDraw(const char* clockStr, int dotCount, int dotActive, bool autoRotate);
