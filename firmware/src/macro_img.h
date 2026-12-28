#pragma once
// Palette-indexed static photo & animated GIF sprite cache for Macro Pad buttons.
// Supports up to 12 concurrent buttons (4x3 grid) across Makro 1 (bank=0) & Makro 2 (bank=1).
#include <Arduino.h>

bool macroImgSetBase64(uint8_t bank, uint8_t btn, const char* b64, size_t len);
void macroImgClear(uint8_t bank, uint8_t btn);
bool macroImgHas(uint8_t bank, uint8_t btn);
bool macroImgHasAnim(uint8_t bank);
void macroImgDraw(uint8_t bank, uint8_t btn, int tx, int ty, int tw, int th, uint32_t nowMs);
