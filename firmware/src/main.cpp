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
static uint8_t ledMode = 0;  // 0=Oto, 1=Kapalı, 2=Turuncu, 3=Yeşil, 4=Mavi, 5=Mor
static char customToastBuf[48] = "";
static const char* customToast = nullptr;
static char lastTrackTitle[48] = "";
static char lastAlertTitle[48] = "";
enum DisplayMode : uint8_t { MODE_NORMAL, MODE_AUTO, MODE_FACE };
static DisplayMode displayMode = (DisplayMode)DISPLAY_MODE_DEFAULT;
static uint32_t happyUntil = 0;
static uint32_t toastUntil = 0;

static Screen rot[6];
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
  rot[rotN++] = SCR_AGENDA;
  rot[rotN++] = SCR_LIMITS;
  rot[rotN++] = SCR_MUSIC;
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
static void handleTap(Zone z) {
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
    // Tapping anywhere on Full-Screen Face opens normal screens immediately
    if (z == ZONE_LEFT) go(rot[(rotN >= 2 && rot[rotN - 1] == SCR_FACE) ? (rotN - 2) : (rotN - 1)]);
    else go(SCR_HOME);
    return;
  }

  const int ri = rotIndex(ui.screen);
  if (ri >= 0) {
    // On Music screen: tapping the vinyl (LEFT or MID) toggles Play/Pause; RIGHT goes next
    if (ui.screen == SCR_MUSIC) {
      if (z == ZONE_RIGHT) { go(rot[(ri + 1) % rotN]); return; }
      Serial.println("{\"ev\":\"play_pause\"}");
      customToast = "Oynat / Duraklat";
      toastUntil = now + 1100;
      return;
    }
    if (z == ZONE_LEFT) { go(rot[(ri - 1 + rotN) % rotN]); return; }
    if (z == ZONE_RIGHT) { go(rot[(ri + 1) % rotN]); return; }
    if (ui.screen == SCR_FACE) { go(SCR_HOME); return; }
    go(SCR_SESSIONS);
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
      if (z == ZONE_MID) {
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
  if (rotIndex(ui.screen) >= 0) handleTap(ZONE_RIGHT);
  else if (ui.screen == SCR_NIGHT || ui.screen == SCR_FACE) handleTap(ZONE_MID);
  else goHome();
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
  } else if (!strcmp(cmd, "limits")) {
    go(SCR_LIMITS);
  } else if (!strcmp(cmd, "agenda")) {
    go(SCR_AGENDA);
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
    displayMode = (DisplayMode)((displayMode + 1) % 3);
    prefs.putUChar("mode", displayMode);
    customToast = nullptr;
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
    ledMode = (ledMode + 1) % 6;
    prefs.putUChar("led", ledMode);
    static const char* LED_NAMES[] = {"LED: Otomatik", "LED: Kapalı", "LED: Turuncu", "LED: Yeşil", "LED: Mavi", "LED: Mor"};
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
  if (ledMode == 2) { hwLed(LED_MAX, LED_MAX * 32 / 100, 0); return; }          // Turuncu
  if (ledMode == 3) { hwLed(0, LED_MAX, LED_MAX * 20 / 100); return; }          // Yeşil
  if (ledMode == 4) { hwLed(0, LED_MAX * 45 / 100, LED_MAX); return; }          // Mavi
  if (ledMode == 5) { hwLed(LED_MAX * 65 / 100, 0, LED_MAX); return; }          // Mor

  const bool stale = g_haveLiveData && now - g_lastUpdateMs > STALE_MS;
  if (ui.screen == SCR_NIGHT || stale) { hwLed(0, 0, 0); return; }
  if (ui.screen == SCR_ATTENTION || !strcmp(mode(), "waiting")) {
    if ((now / 400) % 2) hwLed(LED_MAX, LED_MAX * 55 / 100, 0);
    else hwLed(0, 0, 0);
    return;
  }
  if (ui.screen == SCR_DONE) { hwLed(0, LED_MAX, 0); return; }
  // Spotify breathing green on Music screen
  JsonObjectConst m = g_state["music"];
  if (ui.screen == SCR_MUSIC && !m.isNull() && (m["playing"] | false)) {
    const float v = 0.25f + 0.75f * (0.5f + 0.5f * sinf(now / 600.0f));
    hwLed(0, LED_MAX * v, LED_MAX * v * 0.25f);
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
  else strlcpy(ui.status, "CLAWD DESK", sizeof(ui.status));

  ui.mood = homeMood();
  ui.autoRotate = displayMode == MODE_AUTO;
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
  displayMode = (DisplayMode)min<uint8_t>(prefs.getUChar("mode", DISPLAY_MODE_DEFAULT), MODE_FACE);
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
    // hold anywhere: next display mode (saved on the board)
    displayMode = (DisplayMode)((displayMode + 1) % 3);
    prefs.putUChar("mode", displayMode);
    buildRotation();
    customToast = nullptr;
    toastUntil = now + 1800;
    lastTouch = now;
    if (displayMode == MODE_FACE) go(SCR_FACE);
    else if (ui.screen == SCR_FACE) go(SCR_HOME);
    else lastRotate = now;
  } else if (te.zone != ZONE_NONE) {
    handleTap(te.zone);
  }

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

  const int ri = rotIndex(ui.screen);
  if (displayMode == MODE_AUTO && ri >= 0 && now - lastRotate > ROTATE_MS) go(rot[(ri + 1) % rotN]);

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
