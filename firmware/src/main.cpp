// Clawd Desk — a tiny desk buddy for Claude Code and Codex on the
// ESP32-2432S028R ("Cheap Yellow Display").
//
// The screen mostly runs itself:
//   * it stays on Home; or auto-rotates; or shows only Clawd's face
//     (hold the screen to switch between these three modes)
//   * "waiting for approval" and "done" events jump to the front
//   * the light sensor switches to night mode
// Touch is split into three big vertical zones (left / middle / right),
// and the BOOT button on the back works as a physical "next" button.
#include <Arduino.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include "config.h"
#include "data.h"
#include "face.h"
#include "hw.h"
#include "lang.h"
#include "music.h"
#include "net.h"
#include "ui.h"

static TFT_eSPI tft;
static UiCtx ui;
static Preferences prefs;
static bool invertColors = false;
static bool wifiMode = false;
static uint8_t ledMode = 0;  // 0=Oto, 1=Kapalı, 2=D65 6500K, 3=Turuncu, 4=Yeşil, 5=Mavi, 6=Mor
static char customToastBuf[48] = "";
static const char* customToast = nullptr;
static char lastTrackTitle[48] = "";
static char lastAlertTitle[48] = "";
static bool prevRendering = false;
static bool prevMic = false;
static bool micAutoSign = false;
static int lastRenderDoneId = -1;
static uint32_t renderDoneUntil = 0;
static uint32_t macroFlashUntil = 0;
enum DisplayMode : uint8_t { MODE_NORMAL, MODE_AUTO, MODE_FACE };
static DisplayMode displayMode = (DisplayMode)DISPLAY_MODE_DEFAULT;
static uint32_t happyUntil = 0;
static uint32_t toastUntil = 0;

static Screen rot[20];
static int rotN = 0;

static uint32_t seenVersion = 0;
static uint32_t lastRotate = 0, lastTouch = 0, lastFrame = 0;
static uint32_t doneUntil = 0, nightSince = 0, wakeUntil = 0, lastLdrLog = 0;
static int lastDoneId = -1;
static int prevP5[2] = {-1, -1};
static bool night = false;

// ---------------------------------------------------------------- helpers
static const char* mode() { return jstr(g_state["mode"], "idle"); }

static void buildRotation() {
  rotN = 0;
  rot[rotN++] = SCR_HOME;
  rot[rotN++] = SCR_PC;
  rot[rotN++] = SCR_ANTIGRAVITY;
  rot[rotN++] = SCR_AGENDA;
  rot[rotN++] = SCR_LIMITS;
  rot[rotN++] = SCR_MUSIC;
  rot[rotN++] = SCR_MACROS;
  rot[rotN++] = SCR_TIMER;
  rot[rotN++] = SCR_CALC;
  rot[rotN++] = SCR_VOICE;
  rot[rotN++] = SCR_EXPORTS;
  rot[rotN++] = SCR_CLIPBOARD;
  rot[rotN++] = SCR_CHECKLIST;
  rot[rotN++] = SCR_SIGN;
  rot[rotN++] = SCR_FACE_MENU;
  if (!g_state["render"].isNull() && (g_state["render"]["active"] | false)) rot[rotN++] = SCR_RENDER;
  if (!g_state["live"].isNull() && !strcmp(mode(), "working")) rot[rotN++] = SCR_LIVE;
  // Face mode is at the rightmost end ONLY when explicitly enabled via face mode
  if (displayMode == MODE_FACE) rot[rotN++] = SCR_FACE;
}

static int rotIndex(Screen s) {
  for (int i = 0; i < rotN; i++)
    if (rot[i] == s) return i;
  return -1;
}

static void go(Screen s) {
  ui.screen = s;
  lastRotate = millis();
}

// "Home" is the face in face mode.
static void goHome() { go(displayMode == MODE_FACE ? SCR_FACE : SCR_HOME); }

static Mood homeMood() {
  const char* m = mode();
  if (!strcmp(m, "working")) return MOOD_WORKING;
  if (!strcmp(m, "waiting")) return MOOD_WAITING;
  if (!strcmp(m, "done")) return MOOD_HAPPY;
  return MOOD_IDLE;
}

static void showMessage(const char* title, const char* body) {
  ui.screen = SCR_MESSAGE;
  ui.msgTitle = title;
  ui.msgBody = body;
  uiRender(ui);
}

// ------------------------------------------------------------ state input
static void onStateChanged() {
  buildRotation();
  if (ui.screen == SCR_LIVE && rotIndex(SCR_LIVE) < 0) goHome();
  if (ui.screen == SCR_RENDER && rotIndex(SCR_RENDER) < 0) goHome();

  // Render Guard auto-jump + completion celebration
  const bool rendering = !g_state["render"].isNull() && (g_state["render"]["active"] | false);
  if (rendering && !prevRendering && ui.screen != SCR_ATTENTION) {
    go(SCR_RENDER);
  }
  prevRendering = rendering;

  JsonVariantConst rd = g_state["render_done"];
  if (!rd.isNull()) {
    const int rid = rd["id"] | 0;
    if (rid != lastRenderDoneId) {
      lastRenderDoneId = rid;
      happyUntil = millis() + 8000;
      renderDoneUntil = millis() + 6000;
      snprintf(customToastBuf, sizeof(customToastBuf), "Render Bitti! (%s)", jstr(rd["dur"]));
      customToast = customToastBuf;
      toastUntil = millis() + 5000;
    }
  }

  // Auto-Mic ON AIR sign
  const bool micNow = g_state["mic"] | false;
  if (micNow && !prevMic && ui.screen != SCR_ATTENTION) {
    micAutoSign = true;
    go(SCR_SIGN);
  } else if (!micNow && prevMic && micAutoSign && ui.screen == SCR_SIGN) {
    micAutoSign = false;
    go(SCR_HOME);
  }
  prevMic = micNow;

  // "done" event: fire once per id
  JsonVariantConst d = g_state["done"];
  if (!d.isNull()) {
    const int id = d["id"] | 0;
    if (id != lastDoneId) {
      lastDoneId = id;
      happyUntil = millis() + DONE_SHOW_MS + HAPPY_FACE_MS;
      if (ui.screen != SCR_ATTENTION) {
        go(SCR_DONE);
        doneUntil = millis() + DONE_SHOW_MS;
      }
    }
  }

  // jump to Limits once when a 5-hour window crosses LIMIT_ALERT_PCT
  int i = 0;
  for (JsonObjectConst l : g_state["limits"].as<JsonArrayConst>()) {
    if (i >= 2) break;
    const int p = l["p5"] | 0;
    if (g_haveLiveData && prevP5[i] >= 0 && prevP5[i] < LIMIT_ALERT_PCT && p >= LIMIT_ALERT_PCT &&
        rotIndex(ui.screen) >= 0) {
      go(SCR_LIMITS);
    }
    prevP5[i++] = p;
  }

  const int n = uiSessionCount();
  if (n > 0) ui.sel %= n; else ui.sel = 0;

  // Show 3-second track-change toast when a new song starts on another page
  JsonObjectConst m = g_state["music"];
  if (!m.isNull() && (m["playing"] | false)) {
    const char* title = jstr(m["title"]);
    if (*title && strcmp(title, lastTrackTitle) != 0) {
      strlcpy(lastTrackTitle, title, sizeof(lastTrackTitle));
      if (ui.screen != SCR_MUSIC && ui.screen != SCR_ATTENTION) {
        snprintf(customToastBuf, sizeof(customToastBuf), "Müzik: %.34s", title);
        customToast = customToastBuf;
        toastUntil = millis() + 3000;
      }
    }
  }

  // Show 4-second alert toast when a calendar event is <=10 min away
  JsonObjectConst al = g_state["agenda_alert"];
  if (!al.isNull()) {
    const char* title = jstr(al["title"]);
    if (*title && strcmp(title, lastAlertTitle) != 0) {
      strlcpy(lastAlertTitle, title, sizeof(lastAlertTitle));
      if (ui.screen != SCR_ATTENTION) {
        snprintf(customToastBuf, sizeof(customToastBuf), "Yaklaşıyor: %.32s", title);
        customToast = customToastBuf;
        toastUntil = millis() + 4000;
      }
    }
  } else {
    lastAlertTitle[0] = 0;
  }
}

// ------------------------------------------------------------ user input
static void handleTap(const TouchEvent& te) {
  const Zone z = te.zone;
  const int x = te.x;
  const int y = te.y;
  const uint32_t now = millis();
  lastTouch = now;
  const int n = max(1, uiSessionCount());

  if (ui.screen == SCR_NIGHT) {
    night = false;
    nightSince = 0;
    wakeUntil = now + NIGHT_WAKE_MS;
    go(SCR_HOME);
    return;
  }
  if (ui.screen == SCR_DONE) { goHome(); return; }
  if (ui.screen == SCR_FACE) {
    // Bottom-right corner ("Tema") opens Face Theme Selector; rest returns Home
    if (x >= 230 && y >= 190) { go(SCR_FACE_MENU); return; }
    if (z == ZONE_LEFT) go(rot[(rotN >= 2 && rot[rotN - 1] == SCR_FACE) ? (rotN - 2) : (rotN - 1)]);
    else go(SCR_HOME);
    return;
  }

  const int ri = rotIndex(ui.screen);
  if (ri >= 0) {
    if (ui.screen == SCR_MUSIC) {
      if (musicIsLyricsView()) {
        if (y >= 190) {
          if (x < 108) musicSetLyricsView(false);
          else if (x < 212) Serial.println("{\"ev\":\"play_pause\"}");
          else { musicSetLyricsView(false); go(rot[(ri + 1) % rotN]); }
        } else {
          Serial.printf("{\"ev\":\"lyrics_scroll\",\"dir\":%d}\n", y < 110 ? -1 : 1);
        }
        return;
      }
      if (x >= 216 && y >= 188) { musicToggleLyrics(); return; }
      if (z == ZONE_RIGHT) { go(rot[(ri + 1) % rotN]); return; }
      Serial.println("{\"ev\":\"play_pause\"}");
      customToast = "Oynat / Duraklat";
      toastUntil = now + 1100;
      return;
    }
    if (ui.screen == SCR_VOICE) {
      if (y < 94) {
        if (x < 160) {
          Serial.println("{\"ev\":\"voice_start\"}");
          customToast = "Kayıt Başladı";
        } else {
          Serial.println("{\"ev\":\"voice_stop\"}");
          customToast = "Kaydediliyor...";
        }
        toastUntil = now + 1200;
        return;
      }
      if (y >= 192) {
        if (x < 160) go(rot[(ri - 1 + rotN) % rotN]);
        else go(rot[(ri + 1) % rotN]);
        return;
      }
      Serial.printf("{\"ev\":\"voice_scroll\",\"dir\":%d}\n", y < 150 ? -1 : 1);
      return;
    }
    if (ui.screen == SCR_TIMER) {
      if (y >= 190) {
        if (x < 108) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < 214) {
          Serial.println("{\"ev\":\"ss_tg\"}");
          customToast = "SS Telegram'a Atılıyor...";
          toastUntil = now + 1500;
        } else go(rot[(ri + 1) % rotN]);
      }
      return;
    }
    if (ui.screen == SCR_CALC) {
      if (y < 76) {
        if (x < 82) ui.calcSec = max(15, ui.calcSec - 15);
        else if (x < 158) ui.calcSec = min(7200, ui.calcSec + 15);
        else if (x < 235) ui.calcSec = min(7200, ui.calcSec + 60);
        else ui.calcTarget = (ui.calcTarget + 1) % 4;
        return;
      }
      if (y >= 190) {
        if (x < 108) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < 214) ui.calcSec = 60;
        else go(rot[(ri + 1) % rotN]);
      }
      return;
    }
    if (ui.screen == SCR_FACE_MENU) {
      if (y >= 190) {
        if (x < 160) go(rot[(ri - 1 + rotN) % rotN]);
        else go(rot[(ri + 1) % rotN]);
        return;
      }
      const int col = constrain((x - 10) / 102, 0, 2);
      const int row = (y < 108) ? 0 : 1;
      const uint8_t ti = static_cast<uint8_t>((row * 3 + col) % FACE_THEME_COUNT);
      ui.faceTheme = ti;
      faceSetTheme(ti);
      prefs.putUChar("ftheme", ti);
      displayMode = MODE_FACE;
      prefs.putUChar("mode", displayMode);
      buildRotation();
      customToast = faceThemeName(ti);
      toastUntil = now + 1300;
      go(SCR_FACE);
      return;
    }
    if (ui.screen == SCR_MACROS) {
      if (y >= 190) {
        if (x < 108) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < 214) {
          Serial.println("{\"ev\":\"macro_page\",\"dir\":1}");
          customToast = "Makro Seti Değişti";
          toastUntil = now + 900;
        } else go(rot[(ri + 1) % rotN]);
        return;
      }
      JsonObjectConst mac = g_state["macros"];
      const int cols = constrain(mac["cols"] | 3, 2, 4);
      const int rows = constrain(mac["rows"] | 2, 2, 3);
      const int col = constrain((x - 10) * cols / 300, 0, cols - 1);
      const int row = constrain((y - 28) * rows / 160, 0, rows - 1);
      const int idx = row * cols + col;
      ui.macroFlash = static_cast<int8_t>(idx);
      macroFlashUntil = now + 260;
      Serial.printf("{\"ev\":\"macro\",\"id\":%d}\n", idx);
      return;
    }
    if (ui.screen == SCR_EXPORTS || ui.screen == SCR_CLIPBOARD) {
      const bool isExp = (ui.screen == SCR_EXPORTS);
      if (x < 56) {
        if (y < 108) Serial.printf("{\"ev\":\"%s\",\"dir\":-1}\n", isExp ? "exp_scroll" : "clip_scroll");
        else if (y < 192) Serial.printf("{\"ev\":\"%s\",\"dir\":1}\n", isExp ? "exp_scroll" : "clip_scroll");
        else go(rot[(ri - 1 + rotN) % rotN]);
        return;
      }
      if (y >= 194) {
        if (x < 185) {
          Serial.println("{\"ev\":\"voice_toggle\"}");
          customToast = "Sesli Not Tetiklendi";
          toastUntil = now + 1100;
        } else {
          go(rot[(ri + 1) % rotN]);
        }
        return;
      }
      if (y >= 26) {
        const int row = constrain((y - 28) / 41, 0, 3);
        Serial.printf("{\"ev\":\"%s\",\"row\":%d}\n", isExp ? "exp_send" : "clip_paste", row);
        customToast = isExp ? "Telegram'a Atılıyor..." : "Yapıştırıldı!";
        toastUntil = now + 1400;
      }
      return;
    }
    if (ui.screen == SCR_CHECKLIST) {
      if (y >= 196) {
        if (x < 160) {
          ui.checkMask = 0;
          customToast = "Liste Sıfırlandı";
          toastUntil = now + 1200;
        } else {
          go(rot[(ri + 1) % rotN]);
        }
        return;
      }
      if (y >= 26) {
        const int idx = constrain((y - 26) / 28, 0, 5);
        ui.checkMask ^= (1 << idx);
        if (ui.checkMask == 0x3F) {
          customToast = "Exporta Hazır! (6/6)";
          toastUntil = now + 2200;
        }
      }
      return;
    }
    if (ui.screen == SCR_SIGN) {
      if (z == ZONE_LEFT) { go(rot[(ri - 1 + rotN) % rotN]); return; }
      if (z == ZONE_RIGHT) { go(rot[(ri + 1) % rotN]); return; }
      ui.signMode = (ui.signMode + 1) % 10;
      micAutoSign = false;
      return;
    }
    if (z == ZONE_LEFT) { go(rot[(ri - 1 + rotN) % rotN]); return; }
    if (z == ZONE_RIGHT) { go(rot[(ri + 1) % rotN]); return; }
    if (ui.screen == SCR_HOME) { go(SCR_SESSIONS); return; }
    go(rot[(ri + 1) % rotN]);
    return;
  }
  switch (ui.screen) {
    case SCR_SESSIONS:
      if (z == ZONE_LEFT) ui.sel = (ui.sel - 1 + n) % n;
      else if (z == ZONE_RIGHT) ui.sel = (ui.sel + 1) % n;
      else go(SCR_DETAIL);
      break;
    case SCR_DETAIL:
      if (z == ZONE_LEFT) go(SCR_SESSIONS);
      else if (z == ZONE_RIGHT) ui.sel = (ui.sel + 1) % n;
      else goHome();
      break;
    case SCR_ATTENTION:
      if (y >= 190 && x < 160) {
        Serial.println("{\"ev\":\"ai_focus\"}");
        customToast = "Pencere Öne Getirildi";
        toastUntil = now + 1500;
      } else if (z == ZONE_MID || (y >= 190 && x >= 160)) {
        int i = 0;
        for (JsonObjectConst s : g_state["sessions"].as<JsonArrayConst>()) {
          if (!strcmp(jstr(s["status"]), "waiting")) { ui.sel = i; break; }
          i++;
        }
        go(SCR_DETAIL);
      }
      break;
    default:
      goHome();
  }
}

static void handleBoot() {
  lastTouch = millis();
  TouchEvent fake;
  if (rotIndex(ui.screen) >= 0) {
    fake.zone = ZONE_RIGHT; fake.x = 280; fake.y = 215;
    handleTap(fake);
  } else if (ui.screen == SCR_NIGHT || ui.screen == SCR_FACE) {
    fake.zone = ZONE_MID; fake.x = 160; fake.y = 120;
    handleTap(fake);
  } else {
    goHome();
  }
}

static void handleRemoteCmd(const char* cmd) {
  const uint32_t now = millis();
  lastTouch = now;
  if (ui.screen == SCR_NIGHT) {
    night = false;
    nightSince = 0;
    wakeUntil = now + NIGHT_WAKE_MS;
  }
  if (!strcmp(cmd, "next")) {
    const int ri = rotIndex(ui.screen);
    if (ri >= 0) go(rot[(ri + 1) % rotN]);
    else go(SCR_HOME);
  } else if (!strcmp(cmd, "prev")) {
    const int ri = rotIndex(ui.screen);
    if (ri >= 0) go(rot[(ri - 1 + rotN) % rotN]);
    else go(SCR_HOME);
  } else if (!strcmp(cmd, "music")) {
    if (ui.screen == SCR_MUSIC) goHome();
    else go(SCR_MUSIC);
  } else if (!strcmp(cmd, "home")) {
    go(SCR_HOME);
  } else if (!strcmp(cmd, "pc")) {
    go(SCR_PC);
  } else if (!strcmp(cmd, "antigravity")) {
    go(SCR_ANTIGRAVITY);
  } else if (!strcmp(cmd, "limits")) {
    go(SCR_LIMITS);
  } else if (!strcmp(cmd, "agenda")) {
    go(SCR_AGENDA);
  } else if (!strcmp(cmd, "macros")) {
    go(SCR_MACROS);
  } else if (!strcmp(cmd, "timer")) {
    go(SCR_TIMER);
  } else if (!strcmp(cmd, "calc")) {
    go(SCR_CALC);
  } else if (!strcmp(cmd, "ss_toast")) {
    customToast = "SS Telegram'a Atılıyor...";
    toastUntil = now + 1600;
  } else if (!strcmp(cmd, "voice")) {
    go(SCR_VOICE);
  } else if (!strcmp(cmd, "face_menu")) {
    go(SCR_FACE_MENU);
  } else if (!strncmp(cmd, "face_theme:", 11)) {
    const uint8_t ti = static_cast<uint8_t>(atoi(cmd + 11) % FACE_THEME_COUNT);
    ui.faceTheme = ti;
    faceSetTheme(ti);
    prefs.putUChar("ftheme", ti);
    displayMode = MODE_FACE;
    prefs.putUChar("mode", displayMode);
    buildRotation();
    customToast = faceThemeName(ti);
    toastUntil = now + 1400;
    go(SCR_FACE);
  } else if (!strcmp(cmd, "sub_up") || !strcmp(cmd, "sub_down")) {
    const int dir = !strcmp(cmd, "sub_down") ? 1 : -1;
    if (ui.screen == SCR_MACROS) {
      Serial.printf("{\"ev\":\"macro_page\",\"dir\":%d}\n", dir);
      customToast = "Makro Seti Değişti";
      toastUntil = now + 900;
    } else if (ui.screen == SCR_EXPORTS) {
      Serial.printf("{\"ev\":\"exp_scroll\",\"dir\":%d}\n", dir);
    } else if (ui.screen == SCR_CLIPBOARD) {
      Serial.printf("{\"ev\":\"clip_scroll\",\"dir\":%d}\n", dir);
    } else if (ui.screen == SCR_VOICE) {
      Serial.printf("{\"ev\":\"voice_scroll\",\"dir\":%d}\n", dir);
    } else if (ui.screen == SCR_CALC) {
      ui.calcSec = constrain(ui.calcSec + (dir > 0 ? 15 : -15), 15, 7200);
    } else if (ui.screen == SCR_MUSIC) {
      if (musicIsLyricsView()) Serial.printf("{\"ev\":\"lyrics_scroll\",\"dir\":%d}\n", dir);
      else musicToggleLyrics();
    } else if (ui.screen == SCR_SIGN) {
      ui.signMode = static_cast<uint8_t>((ui.signMode + (dir > 0 ? 1 : 9)) % 10);
      micAutoSign = false;
    } else if (ui.screen == SCR_FACE || ui.screen == SCR_FACE_MENU) {
      const uint8_t ti = static_cast<uint8_t>((ui.faceTheme + (dir > 0 ? 1 : FACE_THEME_COUNT - 1)) % FACE_THEME_COUNT);
      ui.faceTheme = ti;
      faceSetTheme(ti);
      prefs.putUChar("ftheme", ti);
      customToast = faceThemeName(ti);
      toastUntil = now + 1200;
    } else {
      const int ri = rotIndex(ui.screen);
      if (ri >= 0) go(rot[(ri + (dir > 0 ? 1 : rotN - 1)) % rotN]);
    }
  } else if (!strcmp(cmd, "exports")) {
    go(SCR_EXPORTS);
  } else if (!strcmp(cmd, "clipboard")) {
    go(SCR_CLIPBOARD);
  } else if (!strcmp(cmd, "checklist")) {
    go(SCR_CHECKLIST);
  } else if (!strcmp(cmd, "sign")) {
    go(SCR_SIGN);
  } else if (!strncmp(cmd, "sign:", 5)) {
    ui.signMode = static_cast<uint8_t>(atoi(cmd + 5) % 10);
    micAutoSign = false;
    go(SCR_SIGN);
  } else if (!strcmp(cmd, "render")) {
    if (rotIndex(SCR_RENDER) >= 0) go(SCR_RENDER);
    else go(SCR_PC);
  } else if (!strcmp(cmd, "face")) {
    // Toggle Full-Screen Face Mode ON/OFF cleanly
    if (ui.screen == SCR_FACE) {
      displayMode = MODE_NORMAL;
      prefs.putUChar("mode", displayMode);
      buildRotation();
      customToast = "Yüz Modu: Kapalı";
      toastUntil = now + 1500;
      go(SCR_HOME);
    } else {
      displayMode = MODE_FACE;
      prefs.putUChar("mode", displayMode);
      buildRotation();
      customToast = "Yüz Modu: Açık";
      toastUntil = now + 1500;
      go(SCR_FACE);
    }
  } else if (!strcmp(cmd, "mode")) {
    displayMode = (displayMode == MODE_FACE) ? MODE_NORMAL : MODE_FACE;
    prefs.putUChar("mode", displayMode);
    buildRotation();
    customToast = (displayMode == MODE_FACE) ? "Yüz Modu: Açık" : "Normal Mod";
    toastUntil = now + 1800;
    if (displayMode == MODE_FACE) go(SCR_FACE);
    else if (ui.screen == SCR_FACE) go(SCR_HOME);
  } else if (!strcmp(cmd, "wifi_toggle")) {
    wifiMode = !wifiMode;
    prefs.putBool("wifi", wifiMode);
    netSetWifiEnabled(wifiMode);
    customToast = wifiMode ? "Wi-Fi Modu" : "Saf USB Modu";
    toastUntil = now + 2200;
    if (!wifiMode && ui.screen == SCR_MESSAGE) goHome();
  } else if (!strcmp(cmd, "led_mode")) {
    ledMode = (ledMode + 1) % 7;
    prefs.putUChar("led", ledMode);
    static const char* LED_NAMES[] = {"LED: Otomatik", "LED: Kapalı", "LED: D65 6500K", "LED: Turuncu", "LED: Yeşil", "LED: Mavi", "LED: Mor"};
    customToast = LED_NAMES[ledMode];
    toastUntil = now + 1800;
  }
}

// ------------------------------------------------------------ night mode
static void updateNight(uint32_t now) {
#if NIGHT_ENABLED
  const int ldr = hwReadLdr();
  if (now - lastLdrLog > 10000) {
    lastLdrLog = now;
    Serial.printf("[hw] ldr=%d (night above %d)\n", ldr, LDR_NIGHT_ABOVE);
  }
  if (ldr > LDR_NIGHT_ABOVE) {
    if (!nightSince) nightSince = now;
    if (now - nightSince > NIGHT_HOLD_MS && now > wakeUntil) night = true;
  } else {
    nightSince = 0;
    night = false;
  }
#endif
}

// ------------------------------------------------------------------- LED
static void updateLed(uint32_t now) {
  if (ledMode == 1) { hwLed(0, 0, 0); return; }
  if (ledMode == 2) { hwLed(LED_MAX, LED_MAX * 92 / 100, LED_MAX * 85 / 100); return; } // D65 6500K
  if (ledMode == 3) { hwLed(LED_MAX, LED_MAX * 32 / 100, 0); return; }                   // Turuncu
  if (ledMode == 4) { hwLed(0, LED_MAX, LED_MAX * 20 / 100); return; }                   // Yeşil
  if (ledMode == 5) { hwLed(0, LED_MAX * 45 / 100, LED_MAX); return; }                   // Mavi
  if (ledMode == 6) { hwLed(LED_MAX * 65 / 100, 0, LED_MAX); return; }                   // Mor

  const bool stale = g_haveLiveData && now - g_lastUpdateMs > STALE_MS;
  if (ui.screen == SCR_NIGHT || (ui.screen == SCR_FACE && night) || stale) { hwLed(0, 0, 0); return; }

  const bool micNow = g_state["mic"] | false;
  const char* vst = jstr(g_state["voice"]["state"]);
  if (!strcmp(vst, "rec")) {
    if ((now / 250) % 2) hwLed(LED_MAX, 0, 0);
    else hwLed(0, 0, 0);
    return;
  }
  if (micNow || (ui.screen == SCR_SIGN && (ui.signMode % 10) == 2)) {
    hwLed(LED_MAX, 0, 0);  // Solid red ON AIR
    return;
  }
  if (ui.screen == SCR_ATTENTION || !strcmp(mode(), "waiting")) {
    if ((now / 400) % 2) hwLed(LED_MAX, LED_MAX * 55 / 100, 0);
    else hwLed(0, 0, 0);
    return;
  }
  if (ui.screen == SCR_DONE || now < renderDoneUntil || (ui.screen == SCR_CHECKLIST && ui.checkMask == 0x3F)) {
    hwLed(0, LED_MAX, 0);
    return;
  }
  if (ui.screen == SCR_SIGN) {
    const uint8_t sm = ui.signMode % 10;
    if (sm == 0) hwLed(0, LED_MAX * 45 / 100, LED_MAX);               // Derin Odak Mavi
    else if (sm == 1) hwLed(LED_MAX, LED_MAX * 55 / 100, 0);          // Render Kehribar
    else if (sm == 3) hwLed(0, LED_MAX, LED_MAX * 20 / 100);          // Müsait Yeşil
    else if (sm == 4) hwLed(LED_MAX * 65 / 100, 0, LED_MAX);          // Toplantıda Mor
    else if (sm == 5) hwLed(LED_MAX, LED_MAX * 38 / 100, 0);          // Kahve Molası Turuncu
    else if (sm == 6) hwLed(0, 0, 0);                                 // Uyuyor Kapalı
    else if (sm == 7) hwLed(LED_MAX, 0, LED_MAX * 65 / 100);          // Oyun Modu Pembe
    else if (sm == 8) hwLed(LED_MAX * 40 / 100, LED_MAX, 0);          // Yemekte Fıstık
    else {                                                            // Acil Teslim nabız
      if ((now / 350) % 2) hwLed(LED_MAX, LED_MAX * 28 / 100, 0);
      else hwLed(0, 0, 0);
    }
    return;
  }
  if (!g_state["render"].isNull() && (g_state["render"]["active"] | false)) {
    const float v = 0.25f + 0.75f * (0.5f + 0.5f * sinf(now / 700.0f));
    hwLed(LED_MAX * v, LED_MAX * v * 0.45f, 0);  // Render breathing amber
    return;
  }
  // Beat-reactive LED ONLY on the 3D Vinyl Music screen (SCR_MUSIC)
  JsonObjectConst m = g_state["music"];
  if (ui.screen == SCR_MUSIC && !m.isNull() && (m["playing"] | false)) {
    if (now - g_audioBeatMs < 700) {
      const uint8_t b = g_audioBeat;
      const uint8_t inten = max<uint8_t>(6, static_cast<uint8_t>((b * LED_MAX) / 100));
      if (b > 55) hwLed(0, inten, inten * 65 / 100);     // strong beat: bright emerald-cyan flash
      else hwLed(0, inten, inten * 25 / 100);            // soft beat: deep Spotify green
    } else {
      const float v = 0.25f + 0.75f * (0.5f + 0.5f * sinf(now / 600.0f));
      hwLed(0, LED_MAX * v, LED_MAX * v * 0.25f);
    }
    return;
  }
  // D65 6500K Bias Light while Color Grading / Premiere / AE / DaVinci active
  if (g_state["grading"] | false) {
    hwLed(LED_MAX, LED_MAX * 92 / 100, LED_MAX * 85 / 100);
    return;
  }
  // Gentle amber pulse when a Google Calendar event is <=10 min away
  if (!g_state["agenda_alert"].isNull()) {
    const float v = 0.20f + 0.80f * (0.5f + 0.5f * sinf(now / 500.0f));
    hwLed(LED_MAX * v, LED_MAX * v * 0.55f, 0);
    return;
  }
  if (!strcmp(mode(), "working")) {
    const float v = 0.35f + 0.65f * (0.5f + 0.5f * sinf(now / 700.0f));
    hwLed(LED_MAX * v, LED_MAX * v * 0.28f, 0);
    return;
  }
  hwLed(0, 0, 0);
}

// ----------------------------------------------------------------- frame
static void fillCtx(uint32_t now) {
  const char* pcClock = jstr(g_state["clock"]);
  if (pcClock && *pcClock) strlcpy(ui.clock, pcClock, sizeof(ui.clock));
  else if (!netClock(ui.clock, sizeof(ui.clock))) strlcpy(ui.clock, "--:--", sizeof(ui.clock));

  if (!g_haveLiveData) snprintf(ui.status, sizeof(ui.status), "DEMO · %s", netIp().c_str());
  else if (now - g_lastUpdateMs > STALE_MS) strlcpy(ui.status, L().noConnection, sizeof(ui.status));
  else {
    const char* tm = jstr(g_state["time"], "--:--");
    snprintf(ui.status, sizeof(ui.status), "CLAWDPAD · %s", tm);
  }

  ui.mood = homeMood();
  ui.autoRotate = false;
  const char* names[] = {L().modeNormal, L().modeAuto, L().modeFace};
  ui.toast = now < toastUntil ? (customToast ? customToast : names[displayMode]) : nullptr;
  const int ri = rotIndex(ui.screen);
  ui.dotCount = ri >= 0 ? rotN : 0;
  ui.dotActive = ri;
}

// ------------------------------------------------------------ setup/loop
void setup() {
  Serial.setRxBufferSize(24576);  // holds 80x80 base64 album art + JSON
  Serial.begin(460800);
  tft.init();
  tft.setRotation(1);
  // Some panels show colors inverted. Holding BOOT for 2 s flips this, and
  // the choice is saved on the board (survives restarts and updates).
#ifdef CLAWD_INVERT
  const bool defaultInvert = true;
#else
  const bool defaultInvert = false;
#endif
  prefs.begin("clawd", false);
  invertColors = prefs.getBool("invert", defaultInvert);
  wifiMode = prefs.getBool("wifi", false);  // Default: Saf USB modu (Wi-Fi kapalı)
  ledMode = prefs.getUChar("led", 0);
  ui.faceTheme = prefs.getUChar("ftheme", 0) % FACE_THEME_COUNT;
  faceSetTheme(ui.faceTheme);
  displayMode = (DisplayMode)min<uint8_t>(prefs.getUChar("mode", DISPLAY_MODE_DEFAULT), MODE_FACE);
  if (displayMode == MODE_AUTO) {
    displayMode = MODE_NORMAL;
    prefs.putUChar("mode", displayMode);
  }
  tft.invertDisplay(invertColors);
  tft.fillScreen(C_BG);
  hwBegin();  // after tft.init(), so the backlight pin stays on PWM
  uiBegin(tft);
  loadDemoState();

  if (wifiMode) showMessage(L().hello, L().connecting);
  netBegin(wifiMode);

  buildRotation();
  goHome();
  Serial.printf("[clawd] ready, ip=%s\n", netIp().c_str());
}

void loop() {
  netLoop();
  const uint32_t now = millis();

  if (g_stateVersion != seenVersion) {
    seenVersion = g_stateVersion;
    onStateChanged();
  }

  char rcmd[32];
  if (consumeRemoteCmd(rcmd, sizeof(rcmd))) {
    handleRemoteCmd(rcmd);
  }

  const BootPress b = hwReadBoot();
  if (b == BOOT_LONG) {
    // 5 sn BOOT: Saf USB <-> Wi-Fi modu geçişi
    handleRemoteCmd("wifi_toggle");
  } else if (b == BOOT_MEDIUM) {
    invertColors = !invertColors;
    tft.invertDisplay(invertColors);
    prefs.putBool("invert", invertColors);
    Serial.printf("[clawd] colors %s\n", invertColors ? "inverted" : "normal");
  } else if (b == BOOT_SHORT) {
    handleBoot();
  }
  const TouchEvent te = hwReadTouch();
  if (te.zone != ZONE_NONE && te.hold) {
    // hold anywhere: toggle Normal <-> Face mode (auto-rotate permanently disabled)
    displayMode = (displayMode == MODE_FACE) ? MODE_NORMAL : MODE_FACE;
    prefs.putUChar("mode", displayMode);
    buildRotation();
    customToast = (displayMode == MODE_FACE) ? "Yüz Modu: Açık" : "Normal Mod";
    toastUntil = now + 1800;
    lastTouch = now;
    if (displayMode == MODE_FACE) go(SCR_FACE);
    else if (ui.screen == SCR_FACE) go(SCR_HOME);
  } else if (te.zone != ZONE_NONE) {
    handleTap(te);
  }
  if (ui.macroFlash >= 0 && now > macroFlashUntil) ui.macroFlash = -1;

  updateNight(now);

  // events and timeouts
  const bool attention = !g_state["attention"].isNull();
  const bool peeking = ui.screen == SCR_DETAIL && now - lastTouch < BACK_HOME_MS;
  if (attention && ui.screen != SCR_ATTENTION && !peeking) go(SCR_ATTENTION);
  if (!attention && ui.screen == SCR_ATTENTION) goHome();
  if (ui.screen == SCR_DONE && now > doneUntil) goHome();
  if ((ui.screen == SCR_SESSIONS || ui.screen == SCR_DETAIL) && now - lastTouch > BACK_HOME_MS) goHome();
  // at night the face sleeps on its own; the other modes show the night clock
  if (night && rotIndex(ui.screen) >= 0 && displayMode != MODE_FACE) go(SCR_NIGHT);
  if (!night && ui.screen == SCR_NIGHT) goHome();

  // Automatic timed page rotation is disabled (manual tap/hotkey only).

  // No Wi-Fi yet: keep the setup instructions on screen until it's done.
  static char setupBody[200];
  if (netSetupOpen()) {
    snprintf(setupBody, sizeof(setupBody), L().wifiSetupBody, CLAWD_AP_NAME);
    ui.screen = SCR_MESSAGE;
    ui.msgTitle = L().wifiSetup;
    ui.msgBody = setupBody;
  } else if (ui.screen == SCR_MESSAGE) {
    goHome();
  }

  const uint32_t frameMs = (ui.screen == SCR_MUSIC) ? MUSIC_ANIM_MS : ANIM_MS;
  if (now - lastFrame >= frameMs) {
    lastFrame = now;
    ui.frame++;
    fillCtx(now);
    if (ui.screen == SCR_FACE) faceUpdate(homeMood(), now < happyUntil, night, now);
    if (ui.screen == SCR_MUSIC) musicTick(now);
    const bool dim = ui.screen == SCR_NIGHT || (ui.screen == SCR_FACE && night);
    hwBacklight(dim ? BL_NIGHT : BL_DAY);
    uiRender(ui);
    updateLed(now);
  }
  delay(2);
}
