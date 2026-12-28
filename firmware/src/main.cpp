// ClawdPad — ESP32-2432S028R ("Cheap Yellow Display") Akıllı Kontrol Merkezi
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
#include <WiFi.h>
#include <TFT_eSPI.h>
#include "config.h"
#include "data.h"
#include "extras.h"
#include "face.h"
#include "gfx.h"
#include "hw.h"
#include "lang.h"
#include "macro_img.h"
#include "music.h"
#include "net.h"
#include "ui.h"

static TFT_eSPI tft;
static UiCtx ui;
#include <esp_jpg_decode.h>
#include <mbedtls/base64.h>
static uint32_t pictureAt;
static size_t jpegLength;
static const char* streamId() {
  return ui.screen==SCR_FRAME ? "frame" : ui.screen==SCR_RADIO ? "radio" : "";
}
static size_t readJpeg(void* p,size_t offset,uint8_t* dst,size_t n) {
  if(offset>=jpegLength) return 0;
  n=min(n,jpegLength-offset);
  if(dst) memcpy(dst,(uint8_t*)p+offset,n);
  return n;
}
static bool drawBlock(void*,uint16_t x,uint16_t y,uint16_t w,uint16_t h,uint8_t* data) {
  if(!data) return true;
  if(x+w>gfx::W || y+h>gfx::H || w*h>256) return false;
  uint16_t pixels[256];
  for(int i=0;i<w*h;i++,data+=3) pixels[i]=tft.color565(data[0],data[1],data[2]);
  tft.pushImage(x,y,w,h,pixels);
  return true;
}
void acceptPicture(String& msg) {
  if(!*streamId() || msg[3]!=streamId()[0]) return;
  auto bytes=(uint8_t*)msg.begin();
  size_t len=0;
  if(mbedtls_base64_decode(bytes,msg.length(),&len,bytes+5,msg.length()-5)) return;
  jpegLength=len;
  bool swap=tft.getSwapBytes();
  tft.setSwapBytes(true);
  if(esp_jpg_decode(len,JPG_SCALE_NONE,readJpeg,drawBlock,bytes)==ESP_OK) {
    if(!pictureAt) Serial.println("{\"picture\":true}");
    pictureAt=millis();
  }
  tft.setSwapBytes(swap);
}
static bool forceRender = false;
static Preferences prefs;
static bool invertColors = false;
static uint8_t orientation = 0; // 0=landscape(rot1), 1=portrait(rot0), 2=landscape_inv(rot3), 3=portrait_inv(rot2)
static bool wifiMode = false;
static uint8_t cydBrightPct = 100; // 10..100 CYD screen backlight %
static uint8_t uiTheme = 0;        // 0=Siyah, 1=Lacivert, 2=Beyaz, 3=Bykyo
static uint8_t aiAlertLevel = 1;   // 1=Normal, 2=TapDismiss, 3=BWFlash, 4=PanicMascot
static char prevPcOrient[20] = "";
static int prevPcBright = -1;
static int prevPcTheme = -1;
static int prevPcAlert = -1;

static void applyAiAlertLevel(uint8_t lvl, bool savePref = true) {
  aiAlertLevel = static_cast<uint8_t>(constrain(static_cast<int>(lvl), 1, 4));
  ui.aiAlertLevel = aiAlertLevel;
  if (savePref) prefs.putUChar("aialert", aiAlertLevel);
  forceRender = true;
}

static void applyCydBrightness(uint8_t pct, bool savePref = true) {
  cydBrightPct = static_cast<uint8_t>(constrain(static_cast<int>(pct), 10, 100));
  ui.cydBrightPct = cydBrightPct;
  if (savePref) prefs.putUChar("bl_pct", cydBrightPct);
  forceRender = true;
}

static void applyUiTheme(uint8_t th, bool savePref = true) {
  uiTheme = th & 3;
  ui.uiTheme = uiTheme;
  themeApply(uiTheme);
  if (savePref) prefs.putUChar("uitheme", uiTheme);
  tft.fillScreen(C_BG);
  forceRender = true;
}

static uint8_t orientFromStr(const char* s, uint8_t defVal) {
  if (!s || !*s) return defVal;
  if (!strcmp(s, "landscape") || !strcmp(s, "0")) return 0;
  if (!strcmp(s, "portrait") || !strcmp(s, "1")) return 1;
  if (!strcmp(s, "landscape_inv") || !strcmp(s, "2")) return 2;
  if (!strcmp(s, "portrait_inv") || !strcmp(s, "3")) return 3;
  return defVal;
}

static const char* orientNameStr(uint8_t o) {
  static const char* NAMES[4] = {"landscape", "portrait", "landscape_inv", "portrait_inv"};
  return NAMES[o & 3];
}

static void applyOrientation(uint8_t o, bool savePref = true) {
  o &= 3;
  orientation = o;
  ui.orientation = o;
  static const uint8_t TFT_ROTS[4] = {1, 0, 3, 2};
  tft.setRotation(TFT_ROTS[o]);
  hwSetOrientation(o);
  gfx::setPortrait(o == 1 || o == 3);
  if (savePref) {
    prefs.putUChar("orient", o);
    prefs.putBool("flip180", o == 2);
  }
  tft.fillScreen(C_BG);
  pictureAt = 0;
  forceRender = true;
}
static uint8_t ledMode = 1;  // 0=Oto, 1=Kapalı, 2=D65 6500K, 3=Turuncu, 4=Yeşil, 5=Mavi, 6=Mor
static char customToastBuf[1040] = "";
static const char* customToast = nullptr;
static char lastTrackTitle[1025] = "";
static char lastAlertTitle[48] = "";
static bool prevRendering = false;
static bool prevMic = false;
static bool micAutoSign = false;
static int lastRenderDoneId = -1;
static uint32_t renderDoneUntil = 0;
static uint32_t pomoDoneUntil = 0;
static uint32_t lastPomoTick = 0;
static uint32_t lastLedMs = 0;
static char lastStudioLedMode[16] = "";
static char lastStudioLedCol[10] = "";
static int lastStudioLedBr = -1;
static char prevPcLang[4] = "";
static uint32_t macroFlashUntil = 0;
enum DisplayMode : uint8_t { MODE_NORMAL, MODE_AUTO, MODE_FACE };
static DisplayMode displayMode = (DisplayMode)DISPLAY_MODE_DEFAULT;
static uint32_t happyUntil = 0;
static uint32_t aiDoneUntil = 0;
static uint32_t toastUntil = 0;

static Screen rot[40];
static int rotN = 0;

static uint32_t seenVersion = 0, seenQrVersion = 0;
static uint32_t lastRotate = 0, lastTouch = 0, lastFrame = 0, lastColorDraw = 0;
static uint32_t doneUntil = 0, nightSince = 0, wakeUntil = 0, lastLdrLog = 0;
static int lastDoneId = -1;
static int prevP5[2] = {-1, -1};
static bool night = false;

// ---------------------------------------------------------------- helpers
static const char* mode() { return jstr(g_state["mode"], "idle"); }
static inline const char* trEn(const char* tr, const char* en) { return L().percentFirst ? tr : en; }

static bool screenFromId(const char* s, Screen& out) {
  if (!s || !*s) return false;
  if (!strcmp(s, "home")) { out = SCR_HOME; return true; }
  if (!strcmp(s, "dash")) { out = SCR_DASH; return true; }
  if (!strcmp(s, "pc")) { out = SCR_PC; return true; }
  if (!strcmp(s, "tasks")) { out = SCR_TASKS; return true; }
  if (!strcmp(s, "antigravity")) { out = SCR_ANTIGRAVITY; return true; }
  if (!strcmp(s, "agenda")) { out = SCR_AGENDA; return true; }
  if (!strcmp(s, "limits")) { out = SCR_LIMITS; return true; }
  if (!strcmp(s, "forecast")) { out = SCR_FORECAST; return true; }
  if (!strcmp(s, "radio")) { out = SCR_RADIO; return true; }
  if (!strcmp(s, "frame")) { out = SCR_FRAME; return true; }
  if (!strcmp(s, "assistant")) { out = SCR_ASSISTANT; return true; }
  if (!strcmp(s, "music")) { out = SCR_MUSIC; return true; }
  if (!strcmp(s, "macros")) { out = SCR_MACROS; return true; }
  if (!strcmp(s, "macros2")) { out = SCR_MACROS2; return true; }
  if (!strcmp(s, "pomodoro")) { out = SCR_POMODORO; return true; }
  if (!strcmp(s, "mixer")) { out = SCR_MIXER; return true; }
  if (!strcmp(s, "scenes")) { out = SCR_SCENES; return true; }
  if (!strcmp(s, "downloads")) { out = SCR_DOWNLOADS; return true; }
  if (!strcmp(s, "pet")) { out = SCR_PET; return true; }
  if (!strcmp(s, "games")) { out = SCR_GAMES; return true; }
  if (!strcmp(s, "market")) { out = SCR_MARKET; return true; }
  if (!strcmp(s, "news")) { out = SCR_NEWS; return true; }
  if (!strcmp(s, "sports")) { out = SCR_SPORTS; return true; }
  if (!strcmp(s, "radar")) { out = SCR_RADAR; return true; }
  if (!strcmp(s, "quake")) { out = SCR_QUAKE; return true; }
  if (!strcmp(s, "cargo")) { out = SCR_CARGO; return true; }
  if (!strcmp(s, "timer")) { out = SCR_TIMER; return true; }
  if (!strcmp(s, "calc")) { out = SCR_CALC; return true; }
  if (!strcmp(s, "voice")) { out = SCR_VOICE; return true; }
  if (!strcmp(s, "capture")) { out = SCR_CAPTURE; return true; }
  if (!strcmp(s, "exports")) { out = SCR_EXPORTS; return true; }
  if (!strcmp(s, "clipboard")) { out = SCR_CLIPBOARD; return true; }
  if (!strcmp(s, "color")) { out = SCR_COLOR; return true; }
  if (!strcmp(s, "checklist")) { out = SCR_CHECKLIST; return true; }
  if (!strcmp(s, "sign")) { out = SCR_SIGN; return true; }
  return false;
}

static void addRotUnique(Screen s) {
  if (rotN >= 36) return;
  for (int i = 0; i < rotN; i++) if (rot[i] == s) return;
  rot[rotN++] = s;
}

static int checkDoneMask() {
  JsonArrayConst items = g_state["checklist"]["items"].as<JsonArrayConst>();
  const int n = (!items.isNull() && items.size() > 0) ? min<int>(6, items.size()) : 6;
  return (1 << n) - 1;
}

static void buildRotation() {
  rotN = 0;
  JsonArrayConst order = g_state["screen_order"].as<JsonArrayConst>();
  if (!order.isNull() && order.size() > 0) {
    for (JsonVariantConst v : order) {
      Screen sc;
      if (screenFromId(v.as<const char*>(), sc)) addRotUnique(sc);
    }
  }
  if (rotN == 0) {
    static const Screen DEFAULTS[] = {
      SCR_HOME, SCR_DASH, SCR_PC, SCR_TASKS, SCR_ANTIGRAVITY, SCR_AGENDA,
      SCR_MUSIC, SCR_RADIO, SCR_FRAME, SCR_CAPTURE, SCR_COLOR, SCR_MARKET, SCR_FORECAST, SCR_NEWS, SCR_SPORTS, SCR_RADAR, SCR_QUAKE, SCR_CARGO,
      SCR_MACROS, SCR_MACROS2, SCR_GAMES, SCR_PET, SCR_SCENES, SCR_POMODORO,
      SCR_MIXER, SCR_CLIPBOARD, SCR_DOWNLOADS, SCR_EXPORTS, SCR_VOICE, SCR_ASSISTANT,
      SCR_TIMER, SCR_CALC, SCR_CHECKLIST, SCR_LIMITS, SCR_SIGN
    };
    for (Screen s : DEFAULTS) addRotUnique(s);
  }
  if (!g_state["render"].isNull() && (g_state["render"]["active"] | false)) rot[rotN++] = SCR_RENDER;
  if (!g_state["live"].isNull() && !strcmp(mode(), "working")) rot[rotN++] = SCR_LIVE;
  // Face Theme Selector is ALWAYS second-to-last, Full-Screen Face Mode is ALWAYS last
  rot[rotN++] = SCR_FACE_MENU;
  rot[rotN++] = SCR_FACE;
}

static int rotIndex(Screen s) {
  for (int i = 0; i < rotN; i++)
    if (rot[i] == s) return i;
  return -1;
}

static void go(Screen s, bool bypassLock = false) {
  if (ui.screenLocked && !bypassLock && s != ui.screen) {
    customToast = trEn("Ekran Kilitli", "Screen Locked");
    toastUntil = millis() + 1200;
    forceRender = true;
    return;
  }
  if (s != SCR_CLIPBOARD) ui.clipStage = 0;
  if (s != SCR_COLOR) ui.colorPaletteView = false;
  if (s != SCR_HOME) {
    ui.quickShadeOpen = false;
    ui.shadeAlertView = false;
  }
  ui.screen = s;
  lastRotate = millis();
  forceRender = true;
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
  const char* pcLang = jstr(g_state["lang"], "");
  if (*pcLang && strcmp(pcLang, prevPcLang) != 0) {
    strlcpy(prevPcLang, pcLang, sizeof(prevPcLang));
    langSetOverride(pcLang);
    prefs.putString("lang", pcLang);
  }
  const char* pcOrient = jstr(g_state["orientation"], "");
  if (*pcOrient && strcmp(pcOrient, prevPcOrient) != 0) {
    strlcpy(prevPcOrient, pcOrient, sizeof(prevPcOrient));
    uint8_t nextO = orientFromStr(pcOrient, orientation);
    if (nextO != orientation) applyOrientation(nextO, true);
  }
  if (!g_state["cyd_bright"].isNull()) {
    const int pb = constrain(g_state["cyd_bright"] | 100, 10, 100);
    if (pb != prevPcBright) {
      prevPcBright = pb;
      applyCydBrightness(static_cast<uint8_t>(pb), true);
    }
  }
  if (!g_state["ui_theme"].isNull()) {
    const int pt = (g_state["ui_theme"] | 0) & 3;
    if (pt != prevPcTheme) {
      prevPcTheme = pt;
      applyUiTheme(static_cast<uint8_t>(pt), true);
    }
  }
  if (!g_state["ai_alert_level"].isNull()) {
    const int pa = constrain(g_state["ai_alert_level"] | 1, 1, 4);
    if (pa != prevPcAlert) {
      prevPcAlert = pa;
      applyAiAlertLevel(static_cast<uint8_t>(pa), true);
    }
  }
  buildRotation();
  if (strcmp(mode(), "working") == 0 || strcmp(mode(), "waiting") == 0) aiDoneUntil = 0;
  if (ui.faceAuto) {
    const uint8_t autoTh = faceThemeForApp(jstr(g_state["home"]["app"], "claude"));
    ui.faceTheme = autoTh;
    faceSetTheme(autoTh);
  }
  if (!ui.screenLocked) {
    if (ui.screen == SCR_LIVE && rotIndex(SCR_LIVE) < 0) goHome();
    if (ui.screen == SCR_RENDER && rotIndex(SCR_RENDER) < 0) goHome();
  }

  // Render Guard auto-jump + completion celebration
  const bool rendering = !g_state["render"].isNull() && (g_state["render"]["active"] | false);
  if (rendering && !prevRendering && ui.screen != SCR_ATTENTION && !ui.screenLocked) {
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
  if (micNow && !prevMic && signEnabled(2) && rotIndex(SCR_SIGN)>=0 && ui.screen != SCR_ATTENTION && ui.screen != SCR_ASSISTANT && !*streamId() && !ui.screenLocked) {
    micAutoSign = true;
    go(SCR_SIGN);
  } else if (!micNow && prevMic && micAutoSign && ui.screen == SCR_SIGN && !ui.screenLocked) {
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
      aiDoneUntil = millis() + 22000;
      if (ui.screen == SCR_FACE && ui.faceAuto) {
        const char* dapp = jstr(d["app"], jstr(g_state["home"]["app"], "claude"));
        ui.faceTheme = faceThemeForApp(dapp);
        faceSetTheme(ui.faceTheme);
      }
      if (ui.screenLocked) {
        snprintf(customToastBuf, sizeof(customToastBuf), "Bitti: %.24s", jstr(d["project"], "AI"));
        customToast = customToastBuf;
        toastUntil = millis() + 4500;
      } else if (ui.screen != SCR_ATTENTION && ui.screen != SCR_FACE) {
        go(SCR_DONE);
        doneUntil = millis() + DONE_SHOW_MS;
      }
      forceRender = true;
    }
  }

  // jump to Limits once when a 5-hour window crosses LIMIT_ALERT_PCT
  int i = 0;
  for (JsonObjectConst l : g_state["limits"].as<JsonArrayConst>()) {
    if (i >= 2) break;
    const int p = l["p5"] | 0;
    if (!ui.screenLocked && g_haveLiveData && prevP5[i] >= 0 && prevP5[i] < LIMIT_ALERT_PCT && p >= LIMIT_ALERT_PCT &&
        rotIndex(ui.screen) >= 0) {
      go(SCR_LIMITS);
    }
    prevP5[i++] = p;
  }

  const int n = uiSessionCount();
  if (n > 0) ui.sel %= n; else ui.sel = 0;

  static uint32_t appliedProfile = 0;
  static int lastSign = -1;
  const uint32_t rev = g_state["profile_rev"] | 0U;
  const int configured = g_state["sign_mode"] | 0;
  if (configured != lastSign || rev != appliedProfile || !signEnabled(ui.signMode)) {
    lastSign = configured;
    ui.signMode = signEnabled(configured) ? configured : nextSign(0,1);
  }
  if (rev != appliedProfile) {
    appliedProfile = rev;
    Screen target;
    if (rev && screenFromId(jstr(g_state["profile_page"]), target) && rotIndex(target)>=0) {
      micAutoSign = false;
      ui.faceTheme = (g_state["profile_face"] | 0U) % FACE_THEME_COUNT;
      if (!ui.faceAuto) faceSetTheme(ui.faceTheme);
      go(target);
    }
  }

  // Show 2-second track-change toast when a new song starts on another page
  JsonObjectConst m = g_state["music"];
  if (!m.isNull() && (m["playing"] | false)) {
    const char* title = jstr(m["title"]);
    if (*title && strcmp(title, lastTrackTitle) != 0) {
      strlcpy(lastTrackTitle, title, sizeof(lastTrackTitle));
      if (ui.screen != SCR_MUSIC && ui.screen != SCR_ATTENTION) {
        snprintf(customToastBuf, sizeof(customToastBuf), "Medya: %s", title);
        customToast = customToastBuf;
        extern uint32_t mediaToastStart;
        mediaToastStart=millis();
        toastUntil = mediaToastStart + 2000;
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
    // Pure full-screen face mode: Left returns to Face Menu, Mid/Right wraps to Home
    if (z == ZONE_LEFT) go(rot[(rotN >= 2) ? (rotN - 2) : 0]);
    else go(SCR_HOME);
    return;
  }

  const int ri = rotIndex(ui.screen);
  const bool port = gfx::isPortrait();
  const int W = gfx::W;
  const int footY = port ? 268 : 190;

  // Home Pull-Down Control Center (Quick Settings Shade)
  if (ui.screen == SCR_HOME && ui.quickShadeOpen) {
    if (ui.shadeAlertView) {
      const int backY = port ? 272 : 204;
      if (y >= backY) {
        ui.shadeAlertView = false;
        forceRender = true;
        return;
      }
      if (y >= 24) {
        const int step = port ? 60 : 44;
        const int idx = constrain((y - 26) / step, 0, 3);
        const uint8_t lvl = static_cast<uint8_t>(idx + 1);
        applyAiAlertLevel(lvl, true);
        prevPcAlert = lvl;
        Serial.printf("{\"ev\":\"set_ai_alert\",\"v\":%u}\n", lvl);
        snprintf(customToastBuf, sizeof(customToastBuf), "AI Uyarı: Seviye %u", lvl);
        customToast = customToastBuf;
        toastUntil = now + 1400;
        ui.shadeAlertView = false;
        forceRender = true;
      }
      return;
    }

    const int s1y = port ? 26 : 24, s2y = port ? 68 : 58, sH = port ? 36 : 30;
    const int btnW = port ? 32 : 34;
    const int barX = 10 + btnW + 4, barW = W - 20 - 2 * (btnW + 4);
    const int gY = port ? 112 : 94, tH = port ? 42 : 34, gGap = 6;
    const int thY = port ? 210 : 172;
    const int closeY = port ? 272 : 206;

    if (y >= closeY) {
      ui.quickShadeOpen = false;
      forceRender = true;
      return;
    }
    if (y >= s1y && y < s1y + sH) {
      int np = cydBrightPct;
      if (x < barX) np = max(10, static_cast<int>(cydBrightPct) - 10);
      else if (x >= barX + barW) np = min(100, static_cast<int>(cydBrightPct) + 10);
      else np = constrain(10 + ((x - barX) * 90) / max(1, barW), 10, 100);
      applyCydBrightness(static_cast<uint8_t>(np), true);
      prevPcBright = np;
      Serial.printf("{\"ev\":\"set_cyd_bright\",\"v\":%d}\n", np);
      return;
    }
    if (y >= s2y && y < s2y + sH) {
      if (x < barX) Serial.println("{\"ev\":\"vol_step\",\"d\":-5}");
      else if (x >= barX + barW) Serial.println("{\"ev\":\"vol_step\",\"d\":5}");
      else Serial.printf("{\"ev\":\"vol_set\",\"v\":%d}\n", constrain(((x - barX) * 100) / max(1, barW), 0, 100));
      forceRender = true;
      return;
    }
    if (y >= gY && y < gY + 2 * (tH + gGap)) {
      const int col = constrain((x - 10) * 3 / max(1, W - 20), 0, 2);
      const int row = (y < gY + tH + gGap / 2) ? 0 : 1;
      const int tidx = row * 3 + col;
      if (tidx == 0) {
        ledMode = (ledMode == 1) ? 0 : 1;
        prefs.putUChar("led", ledMode);
        customToast = (ledMode == 1) ? "RGB LED: Kapalı" : "RGB LED: Açık (Oto)";
        toastUntil = now + 1300;
      } else if (tidx == 1) {
        wifiMode = !wifiMode;
        prefs.putBool("wifi", wifiMode);
        netSetWifiEnabled(wifiMode);
        customToast = wifiMode ? "Wi-Fi Modu" : "Saf USB Modu";
        toastUntil = now + 1500;
      } else if (tidx == 2) {
        ui.screenLocked = !ui.screenLocked;
        customToast = ui.screenLocked ? trEn("Ekran Kilitlendi", "Screen Locked")
                                      : trEn("Ekran Kilidi Açıldı", "Screen Unlocked");
        toastUntil = now + 1400;
      } else if (tidx == 3) {
        const uint8_t nextO = (orientation + 1) & 3;
        applyOrientation(nextO, true);
        strlcpy(prevPcOrient, orientNameStr(nextO), sizeof(prevPcOrient));
        Serial.printf("{\"ev\":\"set_orient\",\"orient\":\"%s\"}\n", orientNameStr(nextO));
      } else if (tidx == 4) {
        Serial.println("{\"ev\":\"mic_mute\"}");
      } else if (tidx == 5) {
        ui.shadeAlertView = true;
      }
      forceRender = true;
      return;
    }
    if (y >= thY && y < closeY) {
      int ti = 0;
      if (port) {
        const int col = (x < W / 2) ? 0 : 1;
        const int row = (y < thY + 30) ? 0 : 1;
        ti = row * 2 + col;
      } else {
        ti = constrain((x - 10) * 4 / max(1, W - 20), 0, 3);
      }
      applyUiTheme(static_cast<uint8_t>(ti), true);
      prevPcTheme = ti;
      Serial.printf("{\"ev\":\"set_ui_theme\",\"v\":%d}\n", ti);
      snprintf(customToastBuf, sizeof(customToastBuf), "Tema: %s", themeName(ti));
      customToast = customToastBuf;
      toastUntil = now + 1300;
      return;
    }
    return;
  }

  // Top-center pull-down arrow tap on SCR_HOME opens Control Center
  if (ui.screen == SCR_HOME && y < 28 && x >= (W / 2 - 36) && x <= (W / 2 + 36)) {
    ui.quickShadeOpen = true;
    forceRender = true;
    return;
  }

  if (ri >= 0) {
    if (ui.screen == SCR_MUSIC) {
      if (musicIsLyricsView()) {
        if (y >= footY) {
          if (x < W / 3) musicSetLyricsView(false);
          else if (x < (W * 2) / 3) Serial.println("{\"ev\":\"play_pause\"}");
          else { musicSetLyricsView(false); go(rot[(ri + 1) % rotN]); }
        } else {
          Serial.printf("{\"ev\":\"lyrics_scroll\",\"dir\":%d}\n", y < (port ? 150 : 110) ? -1 : 1);
        }
        return;
      }
      if (y >= (port ? 264 : 188) && x < (port ? 160 : 216)) {
        Serial.println(x < (port ? 80 : 108) ? "{\"ev\":\"media_prev\"}" : "{\"ev\":\"media_next\"}");
        return;
      }
      if (x >= (port ? 160 : 216) && y >= (port ? 264 : 188)) { musicToggleLyrics(); return; }
      if (z == ZONE_RIGHT && !port) { go(rot[(ri + 1) % rotN]); return; }
      Serial.println("{\"ev\":\"play_pause\"}");
      customToast = "Oynat / Duraklat";
      toastUntil = now + 1100;
      return;
    }
    if (ui.screen == SCR_RADIO || ui.screen == SCR_FRAME || ui.screen == SCR_FORECAST || ui.screen == SCR_ASSISTANT) {
      if (x < (port ? 34 : 40) || x >= (W - (port ? 34 : 40)) || y >= (port ? 276 : 200)) go(rot[(ri + (x < W / 2 ? rotN - 1 : 1)) % rotN]);
      else if (ui.screen == SCR_ASSISTANT) Serial.println("{\"ev\":\"assistant\"}");
      else if (ui.screen == SCR_RADIO) Serial.println("{\"ev\":\"radio_open\"}");
      else if (ui.screen == SCR_FRAME) Serial.println("{\"ev\":\"frame_next\"}");
      return;
    }
    if (ui.screen == SCR_VOICE) {
      if (y >= (port ? 228 : 162) && y < (port ? 268 : 192)) { Serial.println("{\"ev\":\"voice_folder\"}"); return; }
      if (y < 96) {
        if (x < W / 2) {
          Serial.println("{\"ev\":\"voice_start\"}");
          customToast = "Kayıt Başladı";
        } else {
          Serial.println("{\"ev\":\"voice_stop\"}");
          customToast = "Kaydediliyor...";
        }
        toastUntil = now + 1200;
        return;
      }
      if (y >= footY) {
        if (x < W / 2) go(rot[(ri - 1 + rotN) % rotN]);
        else go(rot[(ri + 1) % rotN]);
        return;
      }
      Serial.printf("{\"ev\":\"voice_scroll\",\"dir\":%d}\n", y < (port ? 172 : 150) ? -1 : 1);
      return;
    }
    if (ui.screen == SCR_CAPTURE) {
      if (y >= footY) {
        if (x < (port ? 74 : 108)) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < (port ? 168 : 214)) {
          Serial.println("{\"ev\":\"capture_mon\"}");
          customToast = "Monitör Değişiyor...";
          toastUntil = now + 1200;
          forceRender = true;
        } else go(rot[(ri + 1) % rotN]);
        return;
      }
      if (port) {
        if (y >= 26 && y < 112) { Serial.println("{\"ev\":\"ss_tg\"}"); customToast = "SS Telegram'a Atılıyor..."; toastUntil = now + 1500; forceRender = true; return; }
        if (y >= 112 && y < 184) { Serial.println("{\"ev\":\"rec_start\"}"); customToast = "Tam Ekran Kayıt Başlıyor..."; toastUntil = now + 1500; forceRender = true; return; }
        if (y >= 184 && x < 120) { Serial.println("{\"ev\":\"rec_trash\"}"); customToast = "Kayıt Çöp Kutusuna..."; toastUntil = now + 1500; forceRender = true; return; }
        if (y >= 184 && x >= 120) { Serial.println("{\"ev\":\"rec_stop_tg\"}"); customToast = "Bitirip Telegram'a Atılıyor..."; toastUntil = now + 1600; forceRender = true; return; }
        return;
      }
      if (x < 150 && y >= 26) {
        Serial.println("{\"ev\":\"ss_tg\"}");
        customToast = "SS Telegram'a Atılıyor...";
        toastUntil = now + 1500;
        forceRender = true;
        return;
      }
      if (x >= 150 && y >= 26 && y < 107) {
        Serial.println("{\"ev\":\"rec_start\"}");
        customToast = "Tam Ekran Kayıt Başlıyor...";
        toastUntil = now + 1500;
        forceRender = true;
        return;
      }
      if (x >= 150 && y >= 107 && x < 232) {
        Serial.println("{\"ev\":\"rec_trash\"}");
        customToast = "Kayıt Çöp Kutusuna...";
        toastUntil = now + 1500;
        forceRender = true;
        return;
      }
      if (x >= 232 && y >= 107) {
        Serial.println("{\"ev\":\"rec_stop_tg\"}");
        customToast = "Bitirip Telegram'a Atılıyor...";
        toastUntil = now + 1600;
        forceRender = true;
        return;
      }
      return;
    }
    if (ui.screen == SCR_TIMER) {
      if (y >= footY) {
        if (x < (port ? 76 : 108)) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < (port ? 164 : 214)) {
          Serial.println("{\"ev\":\"ss_tg\"}");
          customToast = "SS Telegram'a Atılıyor...";
          toastUntil = now + 1500;
        } else go(rot[(ri + 1) % rotN]);
      }
      return;
    }
    if (ui.screen == SCR_CALC) {
      if (y < 76) {
        const int stepX = port ? 58 : 78;
        if (x < stepX) ui.calcSec = max(15, ui.calcSec - 15);
        else if (x < stepX * 2) ui.calcSec = min(7200, ui.calcSec + 15);
        else if (x < stepX * 3) ui.calcSec = min(7200, ui.calcSec + 60);
        else ui.calcTarget = (ui.calcTarget + 1) % 4;
        return;
      }
      if (y >= footY) {
        if (x < (port ? 76 : 108)) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < (port ? 164 : 214)) ui.calcSec = 60;
        else go(rot[(ri + 1) % rotN]);
      }
      return;
    }
    if (ui.screen == SCR_FACE_MENU) {
      if (y >= footY) {
        if (x < (port ? 44 : 55)) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < (port ? 112 : 160)) {
          const char* nxt = (!strcmp(langCode(), "tr")) ? "en" : "tr";
          langSetOverride(nxt);
          strlcpy(prevPcLang, nxt, sizeof(prevPcLang));
          prefs.putString("lang", nxt);
          Serial.printf("{\"ev\":\"set_lang\",\"lang\":\"%s\"}\n", nxt);
          customToast = (!strcmp(nxt, "en")) ? "Language: English" : "Dil: Türkçe";
          toastUntil = now + 1400;
          forceRender = true;
        } else if (x < (port ? 196 : 265)) {
          const uint8_t nextO = (orientation + 1) & 3;
          applyOrientation(nextO, true);
          strlcpy(prevPcOrient, orientNameStr(nextO), sizeof(prevPcOrient));
          Serial.printf("{\"ev\":\"set_orient\",\"orient\":\"%s\"}\n", orientNameStr(nextO));
          static const char* O_TR[4] = {"Yön: Yatay", "Yön: Dikey", "Yön: Ters Yatay", "Yön: Ters Dikey"};
          static const char* O_EN[4] = {"Orient: Landscape", "Orient: Portrait", "Orient: Land 180", "Orient: Port 180"};
          customToast = trEn(O_TR[nextO], O_EN[nextO]);
          toastUntil = now + 1500;
        } else go(rot[(ri + 1) % rotN]);
        return;
      }
      if (y < 50) {
        if (x < W / 2) {
          ui.faceAuto = !ui.faceAuto;
          prefs.putBool("fauto", ui.faceAuto);
          if (ui.faceAuto) {
            ui.faceTheme = faceThemeForApp(jstr(g_state["home"]["app"], "claude"));
            faceSetTheme(ui.faceTheme);
          }
          customToast = ui.faceAuto ? "Oto Maskot: Açık" : "Oto Maskot: Kapalı";
        } else {
          ui.faceMenuPage = (ui.faceMenuPage + 1) % 2;
          customToast = (ui.faceMenuPage == 0) ? "Sayfa 1: Uygulama" : "Sayfa 2: Eğlence";
        }
        toastUntil = now + 1100;
        forceRender = true;
        return;
      }
      const int col = port ? constrain((x - 8) / 115, 0, 1) : constrain((x - 10) / 102, 0, 2);
      const int row = port ? constrain((y - 54) / 70, 0, 2) : ((y < 118) ? 0 : 1);
      const int stride = port ? 2 : 3;
      const uint8_t ti = static_cast<uint8_t>(((ui.faceMenuPage % 2) * 6 + row * stride + col) % FACE_THEME_COUNT);
      ui.faceAuto = false;
      prefs.putBool("fauto", false);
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
    if (ui.screen == SCR_MACROS || ui.screen == SCR_MACROS2) {
      const bool isM2 = (ui.screen == SCR_MACROS2);
      if (y >= footY) {
        if (x < (port ? 76 : 108)) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x < (port ? 164 : 214)) {
          Serial.printf("{\"ev\":\"%s\",\"dir\":1}\n", isM2 ? "macro2_page" : "macro_page");
          customToast = isM2 ? "Makro 2 Seti Değişti" : "Makro Seti Değişti";
          toastUntil = now + 900;
        } else go(rot[(ri + 1) % rotN]);
        return;
      }
      JsonObjectConst mac = g_state[isM2 ? "macros2" : "macros"];
      const int cols = constrain(mac["cols"] | 3, 2, 4);
      const int rows = constrain(mac["rows"] | 2, 2, 3);
      const int total = cols * rows;
      const int dCols = port ? min(cols, 3) : cols;
      const int dRows = port ? ((total + dCols - 1) / dCols) : rows;
      const int col = constrain((x - 10) * dCols / (W - 20), 0, dCols - 1);
      const int row = constrain((y - 28) * dRows / (port ? 236 : 160), 0, dRows - 1);
      const int idx = min(total - 1, row * dCols + col);
      ui.macroFlash = static_cast<int8_t>(idx);
      macroFlashUntil = now + 260;
      Serial.printf("{\"ev\":\"%s\",\"id\":%d}\n", isM2 ? "macro2" : "macro", idx);
      return;
    }
    if (ui.screen == SCR_POMODORO) {
      if (y >= footY) {
        if (x < W / 2) go(rot[(ri - 1 + rotN) % rotN]);
        else go(rot[(ri + 1) % rotN]);
        return;
      }
      if (port) {
        if (y < 180) {
          ui.pomoRunning = !ui.pomoRunning; lastPomoTick = now; forceRender = true; return;
        }
        const bool left = x < 120;
        const bool topRow = y < 224;
        if (topRow && left) { ui.pomoRunning = !ui.pomoRunning; lastPomoTick = now; customToast = ui.pomoRunning ? "Pomodoro Başladı" : "Duraklatıldı"; }
        else if (topRow && !left) { ui.pomoPreset = (ui.pomoPreset + 1) % 2; ui.pomoRunning = false; ui.pomoBreak = false; ui.pomoRemSec = (ui.pomoPreset == 0) ? 1500 : 3000; customToast = (ui.pomoPreset == 0) ? "Mod: 25/5" : "Mod: 50/10"; }
        else if (!topRow && left) { ui.pomoBreak = !ui.pomoBreak; ui.pomoRemSec = ui.pomoBreak ? ((ui.pomoPreset == 0) ? 300 : 600) : ((ui.pomoPreset == 0) ? 1500 : 3000); if (!ui.pomoBreak) ui.pomoRounds++; customToast = ui.pomoBreak ? "Mola Başladı!" : "Odak Başladı!"; }
        else { ui.pomoRunning = false; ui.pomoBreak = false; ui.pomoRemSec = (ui.pomoPreset == 0) ? 1500 : 3000; customToast = "Sıfırlandı"; }
        toastUntil = now + 1100; forceRender = true;
        return;
      }
      if (x >= 170) {
        if (y < 68) {
          ui.pomoRunning = !ui.pomoRunning;
          lastPomoTick = now;
          customToast = ui.pomoRunning ? "Pomodoro Başladı" : "Pomodoro Duraklatıldı";
        } else if (y < 108) {
          ui.pomoPreset = (ui.pomoPreset + 1) % 2;
          ui.pomoRunning = false;
          ui.pomoBreak = false;
          ui.pomoRemSec = (ui.pomoPreset == 0) ? 1500 : 3000;
          customToast = (ui.pomoPreset == 0) ? "Mod: 25/5" : "Mod: 50/10";
        } else if (y < 148) {
          ui.pomoBreak = !ui.pomoBreak;
          ui.pomoRemSec = ui.pomoBreak ? ((ui.pomoPreset == 0) ? 300 : 600) : ((ui.pomoPreset == 0) ? 1500 : 3000);
          if (!ui.pomoBreak) ui.pomoRounds++;
          customToast = ui.pomoBreak ? "Mola Başladı!" : "Odak Başladı!";
        } else {
          ui.pomoRunning = false;
          ui.pomoBreak = false;
          ui.pomoRemSec = (ui.pomoPreset == 0) ? 1500 : 3000;
          customToast = "Sıfırlandı";
        }
        toastUntil = now + 1100;
        forceRender = true;
      } else {
        ui.pomoRunning = !ui.pomoRunning;
        lastPomoTick = now;
        forceRender = true;
      }
      return;
    }
    if (ui.screen == SCR_MIXER) {
      if (y >= footY) {
        if (x < W / 2) go(rot[(ri - 1 + rotN) % rotN]);
        else go(rot[(ri + 1) % rotN]);
        return;
      }
      if (port) {
        if (y >= 26 && y < 86) {
          if (x < 46) Serial.println("{\"ev\":\"vol_step\",\"d\":-5}");
          else if (x >= 194) Serial.println("{\"ev\":\"vol_step\",\"d\":5}");
          else Serial.printf("{\"ev\":\"vol_set\",\"v\":%d}\n", constrain((x - 48) * 100 / 144, 0, 100));
        } else if (y >= 88 && y < 148) {
          Serial.printf("{\"ev\":\"bright_step\",\"d\":%d}\n", (x < 120) ? -5 : 5);
        } else if (y >= 152 && y < 204) {
          Serial.println("{\"ev\":\"audio_next\"}");
        } else if (y >= 204) {
          Serial.println(x < 120 ? "{\"ev\":\"mic_mute\"}" : "{\"ev\":\"dnd_toggle\"}");
        }
        forceRender = true;
        return;
      }
      if (y >= 26 && y < 76) {
        if (x < 52) Serial.println("{\"ev\":\"vol_step\",\"d\":-5}");
        else if (x >= 268) Serial.println("{\"ev\":\"vol_step\",\"d\":5}");
        else {
          const int pct = constrain((x - 54) * 100 / 212, 0, 100);
          Serial.printf("{\"ev\":\"vol_set\",\"v\":%d}\n", pct);
        }
      } else if (y >= 78 && y < 130) {
        Serial.printf("{\"ev\":\"bright_step\",\"d\":%d}\n", (x < 160) ? -5 : 5);
      } else if (y >= 132) {
        if (x < 110) Serial.println("{\"ev\":\"audio_next\"}");
        else if (x < 212) Serial.println("{\"ev\":\"mic_mute\"}");
        else Serial.println("{\"ev\":\"dnd_toggle\"}");
      }
      forceRender = true;
      return;
    }
    if (ui.screen == SCR_SCENES) {
      if (y >= footY) {
        if (x < W / 2) go(rot[(ri - 1 + rotN) % rotN]);
        else go(rot[(ri + 1) % rotN]);
        return;
      }
      const int col = (x < W / 2) ? 0 : 1;
      const int row = (y < (port ? 148 : 108)) ? 0 : 1;
      static const char* IDS[4] = {"edit", "design", "focus", "night"};
      const int idx = row * 2 + col;
      Serial.printf("{\"ev\":\"scene\",\"id\":\"%s\"}\n", IDS[idx]);
      customToast = "Sahne Aktif Ediliyor...";
      toastUntil = now + 1200;
      forceRender = true;
      return;
    }
    if (ui.screen == SCR_DOWNLOADS) {
      if (port) {
        if (y >= 268) {
          if (x < 56) go(rot[(ri - 1 + rotN) % rotN]);
          else if (x >= 184) go(rot[(ri + 1) % rotN]);
          return;
        }
        if (y >= 224) {
          Serial.printf("{\"ev\":\"dl_scroll\",\"dir\":%d}\n", x < 120 ? -1 : 1);
          return;
        }
        if (y >= 26) {
          const int row = constrain((y - 28) / 48, 0, 3);
          if (x >= 190) { Serial.printf("{\"ev\":\"dl_tg\",\"row\":%d}\n", row); customToast = "Telegram'a Atılıyor..."; }
          else { Serial.printf("{\"ev\":\"dl_open\",\"row\":%d}\n", row); customToast = "Klasörde Açılıyor..."; }
          toastUntil = now + 1300;
        }
        return;
      }
      if (x < 56) {
        if (y < 108) Serial.println("{\"ev\":\"dl_scroll\",\"dir\":-1}");
        else if (y < 192) Serial.println("{\"ev\":\"dl_scroll\",\"dir\":1}");
        else go(rot[(ri - 1 + rotN) % rotN]);
        return;
      }
      if (y >= 194) {
        go(rot[(ri + 1) % rotN]);
        return;
      }
      if (y >= 26) {
        const int row = constrain((y - 28) / 41, 0, 3);
        if (x >= 265) {
          Serial.printf("{\"ev\":\"dl_tg\",\"row\":%d}\n", row);
          customToast = "Telegram'a Atılıyor...";
        } else {
          Serial.printf("{\"ev\":\"dl_open\",\"row\":%d}\n", row);
          customToast = "Klasörde Açılıyor...";
        }
        toastUntil = now + 1300;
      }
      return;
    }
    if (ui.screen == SCR_PET || ui.screen == SCR_GAMES || ui.screen == SCR_MARKET || ui.screen == SCR_NEWS || ui.screen == SCR_SPORTS || ui.screen == SCR_RADAR || ui.screen == SCR_TASKS || ui.screen == SCR_QUAKE || ui.screen == SCR_CARGO) {
      const char* tmsg = nullptr;
      bool handled = false;
      if (ui.screen == SCR_PET) handled = extrasTouchPet(x, y, now, prefs, tmsg);
      else if (ui.screen == SCR_GAMES) handled = extrasTouchGames(x, y, now, prefs, tmsg);
      else if (ui.screen == SCR_MARKET) handled = extrasTouchMarket(x, y, now, tmsg);
      else if (ui.screen == SCR_NEWS) handled = extrasTouchNews(x, y, now, tmsg);
      else if (ui.screen == SCR_SPORTS) handled = extrasTouchSports(x, y, now, tmsg);
      else if (ui.screen == SCR_RADAR) handled = extrasTouchRadar(x, y, now, tmsg);
      else if (ui.screen == SCR_TASKS) handled = extrasTouchTasks(x, y, now, tmsg);
      else if (ui.screen == SCR_QUAKE) handled = extrasTouchQuake(x, y, now, tmsg);
      else if (ui.screen == SCR_CARGO) handled = extrasTouchCargo(x, y, now, tmsg);
      if (tmsg) { customToast = tmsg; toastUntil = now + 1300; }
      if (handled) { forceRender = true; return; }
      if (x < (port ? 78 : 110)) { go(rot[(ri - 1 + rotN) % rotN]); return; }
      if (x >= (port ? 162 : 210)) { go(rot[(ri + 1) % rotN]); return; }
      return;
    }
    if (ui.screen == SCR_EXPORTS) {
      if (port) {
        if (y >= 268) {
          if (x < 56) go(rot[(ri - 1 + rotN) % rotN]);
          else if (x >= 184) go(rot[(ri + 1) % rotN]);
          else { Serial.println("{\"ev\":\"voice_toggle\"}"); customToast = "Sesli Not Tetiklendi"; toastUntil = now + 1100; }
          return;
        }
        if (y >= 224) { Serial.printf("{\"ev\":\"exp_scroll\",\"dir\":%d}\n", x < 120 ? -1 : 1); return; }
        if (y >= 26) {
          const int row = constrain((y - 28) / 48, 0, 3);
          Serial.printf("{\"ev\":\"exp_send\",\"row\":%d}\n", row);
          customToast = "Telegram'a Atılıyor..."; toastUntil = now + 1400;
        }
        return;
      }
      if (x < 56) {
        if (y < 108) Serial.println("{\"ev\":\"exp_scroll\",\"dir\":-1}");
        else if (y < 192) Serial.println("{\"ev\":\"exp_scroll\",\"dir\":1}");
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
        Serial.printf("{\"ev\":\"exp_send\",\"row\":%d}\n", row);
        customToast = "Telegram'a Atılıyor...";
        toastUntil = now + 1400;
      }
      return;
    }
    if (ui.screen == SCR_CLIPBOARD) {
      if (ui.clipStage == 1) {
        if (x >= (W - 86) && y >= 28 && y <= 58) {
          Serial.printf("{\"ev\":\"clip_paste\",\"row\":%d}\n", ui.clipRow);
          customToast = "Yapıştırıldı!";
          toastUntil = now + 1200;
          ui.clipStage = 0;
          forceRender = true;
          return;
        }
        if (y >= (port ? 204 : 150)) {
          if (x < W / 2) {
            g_qrReady = false;
            ui.clipStage = 2;
            Serial.printf("{\"ev\":\"clip_qr\",\"row\":%d}\n", ui.clipRow);
          } else {
            ui.clipStage = 0;
          }
          forceRender = true;
          return;
        }
        return;
      }
      if (ui.clipStage == 2) {
        if ((port && y >= 256) || (!port && ((x >= 208 && y >= 176) || x < 24))) {
          ui.clipStage = 0;
          forceRender = true;
        }
        return;
      }
      if (port) {
        if (y >= 268) {
          if (x < 56) go(rot[(ri - 1 + rotN) % rotN]);
          else if (x >= 184) go(rot[(ri + 1) % rotN]);
          else { customToast = "QR için bir öğeye dokun"; toastUntil = now + 1300; forceRender = true; }
          return;
        }
        if (y >= 224) { Serial.printf("{\"ev\":\"clip_scroll\",\"dir\":%d}\n", x < 120 ? -1 : 1); return; }
        if (y >= 26) {
          JsonArrayConst items = g_state["clipboard"]["items"].as<JsonArrayConst>();
          const int row = constrain((y - 28) / 48, 0, 3);
          if (!items.isNull() && row < static_cast<int>(items.size())) {
            ui.clipRow = static_cast<int8_t>(row);
            strlcpy(ui.clipPreview, jstr(items[row]["text"], jstr(items[row]["hex"], "-")), sizeof(ui.clipPreview));
            ui.clipStage = 1; forceRender = true;
          }
        }
        return;
      }
      if (x < 56) {
        if (y < 108) Serial.println("{\"ev\":\"clip_scroll\",\"dir\":-1}");
        else if (y < 192) Serial.println("{\"ev\":\"clip_scroll\",\"dir\":1}");
        else go(rot[(ri - 1 + rotN) % rotN]);
        return;
      }
      if (y >= 194) {
        if (x >= 185) go(rot[(ri + 1) % rotN]);
        else {
          customToast = "QR için bir öğeye dokun";
          toastUntil = now + 1300;
          forceRender = true;
        }
        return;
      }
      if (y >= 26) {
        JsonArrayConst items = g_state["clipboard"]["items"].as<JsonArrayConst>();
        const int row = constrain((y - 28) / 41, 0, 3);
        if (!items.isNull() && row < static_cast<int>(items.size())) {
          ui.clipRow = static_cast<int8_t>(row);
          const char* pv = jstr(items[row]["text"], jstr(items[row]["hex"], "-"));
          strlcpy(ui.clipPreview, pv, sizeof(ui.clipPreview));
          ui.clipStage = 1;
          forceRender = true;
        }
      }
      return;
    }
    if (ui.screen == SCR_COLOR) {
      if (ui.colorPaletteView) {
        if (y >= footY) {
          if (x < (port ? 74 : 106)) go(rot[(ri - 1 + rotN) % rotN]);
          else if (x >= (port ? 166 : 214)) go(rot[(ri + 1) % rotN]);
          else { ui.colorPaletteView = false; forceRender = true; }
          return;
        }
        if (y < 52 && x >= (port ? 156 : 210)) {
          ui.colorPaletteView = false;
          forceRender = true;
          return;
        }
        if (y >= 54 && y < (port ? 264 : 186)) {
          const int idx = port ? constrain((y - 54) / 52, 0, 3) : (((y < 119) ? 0 : 1) * 2 + ((x < 160) ? 0 : 1));
          static char palHex[10];
          uiColorPaletteHex(idx, palHex, sizeof(palHex));
          Serial.printf("{\"ev\":\"color_copy_hex\",\"hex\":\"%s\"}\n", palHex);
          snprintf(customToastBuf, sizeof(customToastBuf), "%s %s!", palHex, trEn("Kopyalandı", "Copied"));
          customToast = customToastBuf;
          toastUntil = now + 1300;
          forceRender = true;
        }
        return;
      }
      if (y >= footY) {
        if (x < (port ? 74 : 106)) go(rot[(ri - 1 + rotN) % rotN]);
        else if (x >= (port ? 166 : 214)) go(rot[(ri + 1) % rotN]);
        else {
          Serial.println("{\"ev\":\"color_lock\"}");
          customToast = "Renk Kilit / Kopyala";
          toastUntil = now + 1000;
          forceRender = true;
        }
        return;
      }
      if ((!port && y >= 28 && y <= 54 && x >= 74 && x <= 134) || (port && y >= 28 && y <= 58 && x >= 160)) {
        ui.colorPaletteView = true;
        forceRender = true;
        return;
      }
      if (y >= (port ? 222 : 146)) {
        const int idx = port ? constrain((x - 8) / 38, 0, 5) : constrain((x - 12) / 50, 0, 5);
        Serial.printf("{\"ev\":\"color_hist\",\"idx\":%d}\n", idx);
        customToast = "Renk Kopyalandı!";
        toastUntil = now + 1100;
        forceRender = true;
        return;
      }
      if (y >= 26) {
        Serial.println("{\"ev\":\"color_lock\"}");
        customToast = "Renk Kilit / Kopyala";
        toastUntil = now + 1000;
        forceRender = true;
      }
      return;
    }
    if (ui.screen == SCR_CHECKLIST) {
      if (y >= footY) {
        if (x < W / 2) {
          ui.checkMask = 0;
          customToast = "Liste Sıfırlandı";
          toastUntil = now + 1200;
        } else {
          go(rot[(ri + 1) % rotN]);
        }
        return;
      }
      if (y >= 26) {
        const int dm = checkDoneMask();
        const int idx = constrain((y - 26) / (port ? 39 : 28), 0, 5);
        ui.checkMask ^= (1 << idx);
        if ((ui.checkMask & dm) == dm) {
          customToast = "Kontrol Tamam! (Hazır)";
          toastUntil = now + 2200;
        }
      }
      return;
    }
    if (ui.screen == SCR_SIGN) {
      if (z == ZONE_LEFT) { go(rot[(ri - 1 + rotN) % rotN]); return; }
      if (z == ZONE_RIGHT) { go(rot[(ri + 1) % rotN]); return; }
      ui.signMode = nextSign(ui.signMode, 1);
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
      if (y >= footY && x < W / 2) {
        Serial.println("{\"ev\":\"ai_focus\"}");
        customToast = "Pencere Öne Getirildi";
        toastUntil = now + 1500;
      } else if (z == ZONE_MID || (y >= footY && x >= W / 2)) {
        int i = 0;
        for (JsonObjectConst s : g_state["sessions"].as<JsonArrayConst>()) {
          if (!strcmp(jstr(s["status"]), "waiting")) { ui.sel = i; break; }
          i++;
        }
        go(SCR_DETAIL);
      }
      break;
    case SCR_RENDER:
      if (y >= (port ? 258 : 176)) {
        Serial.println("{\"ev\":\"render_send_tg\"}");
        customToast = "Son Export TG'ye Atılıyor...";
        toastUntil = now + 1600;
        forceRender = true;
      } else {
        goHome();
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
  forceRender = true;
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
  } else if (!strcmp(cmd, "dash")) {
    go(SCR_DASH);
  } else if (!strcmp(cmd, "color")) {
    go(SCR_COLOR);
  } else if (!strcmp(cmd, "pc")) {
    go(SCR_PC);
  } else if (!strcmp(cmd, "tasks")) {
    go(SCR_TASKS);
  } else if (!strcmp(cmd, "antigravity")) {
    go(SCR_ANTIGRAVITY);
  } else if (!strcmp(cmd, "limits")) {
    go(SCR_LIMITS);
  } else if (!strcmp(cmd, "agenda")) {
    go(SCR_AGENDA);
  } else if (!strcmp(cmd, "macros")) {
    go(SCR_MACROS);
  } else if (!strcmp(cmd, "macros2")) {
    go(SCR_MACROS2);
  } else if (!strcmp(cmd, "pomodoro")) {
    go(SCR_POMODORO);
  } else if (!strcmp(cmd, "mixer")) {
    go(SCR_MIXER);
  } else if (!strcmp(cmd, "scenes")) {
    go(SCR_SCENES);
  } else if (!strcmp(cmd, "downloads")) {
    go(SCR_DOWNLOADS);
  } else if (!strcmp(cmd, "pet")) {
    go(SCR_PET);
  } else if (!strcmp(cmd, "games")) {
    go(SCR_GAMES);
  } else if (!strcmp(cmd, "market")) {
    go(SCR_MARKET);
  } else if (!strcmp(cmd, "news")) {
    go(SCR_NEWS);
  } else if (!strcmp(cmd, "sports")) {
    go(SCR_SPORTS);
  } else if (!strcmp(cmd, "radar")) {
    go(SCR_RADAR);
  } else if (!strcmp(cmd, "quake")) {
    go(SCR_QUAKE);
  } else if (!strcmp(cmd, "cargo")) {
    go(SCR_CARGO);
  } else if (!strcmp(cmd, "pomo_start")) {
    ui.pomoRunning = true;
    lastPomoTick = now;
    customToast = "Pomodoro Başladı";
    toastUntil = now + 1300;
    go(SCR_POMODORO);
  } else if (!strcmp(cmd, "pomo_toggle")) {
    ui.pomoRunning = !ui.pomoRunning;
    lastPomoTick = now;
    customToast = ui.pomoRunning ? "Pomodoro Başladı" : "Pomodoro Durdu";
    toastUntil = now + 1300;
    go(SCR_POMODORO);
  } else if (!strncmp(cmd, "toast:", 6)) {
    strlcpy(customToastBuf, cmd + 6, sizeof(customToastBuf));
    customToast = customToastBuf;
    toastUntil = now + 1500;
    forceRender = true;
  } else if (!strcmp(cmd, "timer")) {
    go(SCR_TIMER);
  } else if (!strcmp(cmd, "calc")) {
    go(SCR_CALC);
  } else if (!strcmp(cmd, "ss_toast")) {
    customToast = "SS Telegram'a Atılıyor...";
    toastUntil = now + 1600;
  } else if (!strcmp(cmd, "voice")) {
    go(SCR_VOICE);
  } else if (!strcmp(cmd, "capture")) {
    go(SCR_CAPTURE);
  } else if (!strcmp(cmd, "face_menu")) {
    go(SCR_FACE_MENU);
  } else if (!strncmp(cmd, "face_theme:", 11)) {
    const uint8_t ti = static_cast<uint8_t>(atoi(cmd + 11) % FACE_THEME_COUNT);
    ui.faceAuto = false;
    prefs.putBool("fauto", false);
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
    if (ui.screen == SCR_HOME) {
      if (dir > 0 && !ui.quickShadeOpen) {
        ui.quickShadeOpen = true;
        forceRender = true;
      } else if (ui.quickShadeOpen) {
        ui.quickShadeOpen = false;
        forceRender = true;
      }
      return;
    }
    if (ui.screen == SCR_MACROS || ui.screen == SCR_MACROS2) {
      const bool isM2 = (ui.screen == SCR_MACROS2);
      Serial.printf("{\"ev\":\"%s\",\"dir\":%d}\n", isM2 ? "macro2_page" : "macro_page", dir);
      customToast = isM2 ? "Makro 2 Seti Değişti" : "Makro Seti Değişti";
      toastUntil = now + 900;
    } else if (ui.screen == SCR_EXPORTS) {
      Serial.printf("{\"ev\":\"exp_scroll\",\"dir\":%d}\n", dir);
    } else if (ui.screen == SCR_DOWNLOADS) {
      Serial.printf("{\"ev\":\"dl_scroll\",\"dir\":%d}\n", dir);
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
      ui.signMode = nextSign(ui.signMode, dir > 0 ? 1 : -1);
      micAutoSign = false;
    } else if (ui.screen == SCR_FACE) {
      ui.faceAuto = false;
      prefs.putBool("fauto", false);
      const uint8_t ti = static_cast<uint8_t>((ui.faceTheme + (dir > 0 ? 1 : FACE_THEME_COUNT - 1)) % FACE_THEME_COUNT);
      ui.faceTheme = ti;
      faceSetTheme(ti);
      prefs.putUChar("ftheme", ti);
      customToast = faceThemeName(ti);
      toastUntil = now + 1200;
    } else if (ui.screen == SCR_FACE_MENU) {
      ui.faceMenuPage = (ui.faceMenuPage + 1) % 2;
      customToast = (ui.faceMenuPage == 0) ? "Sayfa 1: Uygulama" : "Sayfa 2: Eğlence";
      toastUntil = now + 1000;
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
    const int requested = atoi(cmd+5);
    if (requested < 0 || requested >= 23 || !signEnabled(requested)) return;
    ui.signMode = requested;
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
  } else if (!strcmp(cmd, "frame") || !strcmp(cmd, "radio") || !strcmp(cmd, "forecast") || !strcmp(cmd, "assistant")) {
    Screen target;
    if(screenFromId(cmd,target)) go(target);
  } else if (!strcmp(cmd, "usb_only")) {
    if(wifiMode) {
      wifiMode=false;
      prefs.putBool("wifi",false);
      netSetWifiEnabled(false);
    }
  } else if (!strcmp(cmd, "power_status")) {
    Serial.printf("{\"wifi\":%d,\"led\":%d,\"heap\":%u}\n",WiFi.getMode()!=WIFI_OFF,ledMode,ESP.getFreeHeap());
  } else if (!strcmp(cmd, "wifi_toggle")) {
    wifiMode = !wifiMode;
    prefs.putBool("wifi", wifiMode);
    netSetWifiEnabled(wifiMode);
    customToast = wifiMode ? "Wi-Fi Modu" : "Saf USB Modu";
    toastUntil = now + 2200;
    if (!wifiMode && ui.screen == SCR_MESSAGE) goHome();
  } else if (!strcmp(cmd, "screen_lock")) {
    ui.screenLocked = !ui.screenLocked;
    customToast = ui.screenLocked ? trEn("Ekran Kilitlendi", "Screen Locked")
                                  : trEn("Ekran Kilidi Açıldı", "Screen Unlocked");
    toastUntil = now + 1800;
    forceRender = true;
  } else if (!strncmp(cmd, "orient:", 7)) {
    const uint8_t nextO = orientFromStr(cmd + 7, orientation);
    applyOrientation(nextO, true);
    strlcpy(prevPcOrient, orientNameStr(nextO), sizeof(prevPcOrient));
    static const char* O_TR[4] = {"Yön: Yatay", "Yön: Dikey", "Yön: Ters Yatay", "Yön: Ters Dikey"};
    static const char* O_EN[4] = {"Orient: Landscape", "Orient: Portrait", "Orient: Land 180", "Orient: Port 180"};
    customToast = trEn(O_TR[nextO], O_EN[nextO]);
    toastUntil = now + 1500;
  } else if (!strcmp(cmd, "orient_cycle")) {
    const uint8_t nextO = (orientation + 1) & 3;
    applyOrientation(nextO, true);
    strlcpy(prevPcOrient, orientNameStr(nextO), sizeof(prevPcOrient));
    Serial.printf("{\"ev\":\"set_orient\",\"orient\":\"%s\"}\n", orientNameStr(nextO));
    static const char* O_TR[4] = {"Yön: Yatay", "Yön: Dikey", "Yön: Ters Yatay", "Yön: Ters Dikey"};
    static const char* O_EN[4] = {"Orient: Landscape", "Orient: Portrait", "Orient: Land 180", "Orient: Port 180"};
    customToast = trEn(O_TR[nextO], O_EN[nextO]);
    toastUntil = now + 1500;
  } else if (!strcmp(cmd, "bl_up")) {
    applyCydBrightness(static_cast<uint8_t>(min(100, static_cast<int>(cydBrightPct) + 10)), true);
    prevPcBright = cydBrightPct;
    Serial.printf("{\"ev\":\"set_cyd_bright\",\"v\":%d}\n", cydBrightPct);
  } else if (!strcmp(cmd, "bl_down")) {
    applyCydBrightness(static_cast<uint8_t>(max(10, static_cast<int>(cydBrightPct) - 10)), true);
    prevPcBright = cydBrightPct;
    Serial.printf("{\"ev\":\"set_cyd_bright\",\"v\":%d}\n", cydBrightPct);
  } else if (!strncmp(cmd, "bl_set:", 7)) {
    applyCydBrightness(static_cast<uint8_t>(atoi(cmd + 7)), true);
    prevPcBright = cydBrightPct;
  } else if (!strncmp(cmd, "ai_alert:", 9)) {
    const uint8_t al = static_cast<uint8_t>(constrain(atoi(cmd + 9), 1, 4));
    applyAiAlertLevel(al, true);
    prevPcAlert = al;
    snprintf(customToastBuf, sizeof(customToastBuf), "AI Uyarı: Seviye %u", al);
    customToast = customToastBuf;
    toastUntil = now + 1300;
  } else if (!strncmp(cmd, "ui_theme:", 9)) {
    const uint8_t ti = static_cast<uint8_t>(atoi(cmd + 9) & 3);
    applyUiTheme(ti, true);
    prevPcTheme = ti;
    snprintf(customToastBuf, sizeof(customToastBuf), "Tema: %s", themeName(ti));
    customToast = customToastBuf;
    toastUntil = now + 1300;
  } else if (!strcmp(cmd, "led_mode")) {
    ledMode = (ledMode + 1) % 8;
    prefs.putUChar("led", ledMode);
    static const char* LED_NAMES[] = {
      "LED: Sistem (Oto)", "LED: Kapalı", "LED: Sabit Renk", "LED: Gökkuşağı RGB",
      "LED: Nefes Alma", "LED: 2700K Lamba", "LED: Stüdyo D65", "LED: Siber Nabız"
    };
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
static uint8_t ledModeFromStr(const char* m) {
  if (!m || !*m) return 0;
  if (!strcmp(m, "off")) return 1;
  if (!strcmp(m, "solid")) return 2;
  if (!strcmp(m, "rainbow")) return 3;
  if (!strcmp(m, "breath")) return 4;
  if (!strcmp(m, "warm")) return 5;
  if (!strcmp(m, "d65")) return 6;
  if (!strcmp(m, "cyber")) return 7;
  return 0;
}

static void parseHexRgb(const char* hex, uint8_t& r, uint8_t& g, uint8_t& b) {
  if (!hex || hex[0] != '#' || strlen(hex) != 7) {
    r = 217; g = 119; b = 87;
    return;
  }
  uint32_t v = strtoul(hex + 1, nullptr, 16);
  r = (v >> 16) & 0xFF;
  g = (v >> 8) & 0xFF;
  b = v & 0xFF;
}

static void hsvToRgb(uint16_t h, uint8_t& r, uint8_t& g, uint8_t& b) {
  uint8_t sec = (h / 60) % 6;
  uint8_t f = ((h % 60) * 255) / 60;
  uint8_t q = 255 - f;
  switch (sec) {
    case 0: r = 255; g = f;   b = 0;   break;
    case 1: r = q;   g = 255; b = 0;   break;
    case 2: r = 0;   g = 255; b = f;   break;
    case 3: r = 0;   g = q;   b = 255; break;
    case 4: r = f;   g = 0;   b = 255; break;
    default:r = 255; g = 0;   b = q;   break;
  }
}

static void updateLed(uint32_t now) {
  JsonObjectConst lc = g_state["led"];
  int bright = 80;
  uint8_t cr = 217, cg = 119, cb = 87;
  if (!lc.isNull()) {
    const char* lm = jstr(lc["mode"], "auto");
    const char* lcol = jstr(lc["color"], "#D97757");
    const int lbr = constrain(lc["brightness"] | 80, 10, 100);
    bright = lbr;
    parseHexRgb(lcol, cr, cg, cb);
    if (strcmp(lm, lastStudioLedMode) != 0 || strcmp(lcol, lastStudioLedCol) != 0 || lbr != lastStudioLedBr) {
      strlcpy(lastStudioLedMode, lm, sizeof(lastStudioLedMode));
      strlcpy(lastStudioLedCol, lcol, sizeof(lastStudioLedCol));
      lastStudioLedBr = lbr;
      ledMode = ledModeFromStr(lm);
      prefs.putUChar("led", ledMode);
    }
  }
  const int scale = (LED_MAX * bright) / 100;

  if (ledMode == 1) { hwLed(0, 0, 0); return; }                                         // Kapalı
  if (ledMode == 2) { hwLed((cr * scale) / 255, (cg * scale) / 255, (cb * scale) / 255); return; } // Sabit Özel
  if (ledMode == 3) {                                                                   // Gökkuşağı RGB
    uint8_t rr, gg, bb;
    hsvToRgb(static_cast<uint16_t>((now / 25) % 360), rr, gg, bb);
    hwLed((rr * scale) / 255, (gg * scale) / 255, (bb * scale) / 255);
    return;
  }
  if (ledMode == 4) {                                                                   // Nefes Alma
    const float v = 0.14f + 0.86f * (0.5f + 0.5f * sinf(now / 650.0f));
    hwLed(static_cast<uint8_t>((cr * scale * v) / 255),
          static_cast<uint8_t>((cg * scale * v) / 255),
          static_cast<uint8_t>((cb * scale * v) / 255));
    return;
  }
  if (ledMode == 5) { hwLed(scale, (scale * 168) / 255, (scale * 76) / 255); return; }  // 2700K Sıcak Lamba
  if (ledMode == 6) { hwLed(scale, (scale * 92) / 100, (scale * 85) / 100); return; }   // Stüdyo D65 6500K
  if (ledMode == 7) {                                                                   // Siber Nabız (Cyan <-> Mor)
    const float t = 0.5f + 0.5f * sinf(now / 550.0f);
    const uint8_t rr = static_cast<uint8_t>(180 * t);
    const uint8_t gg = static_cast<uint8_t>(220 * (1.0f - t));
    const uint8_t bb = 255;
    hwLed((rr * scale) / 255, (gg * scale) / 255, (bb * scale) / 255);
    return;
  }

  const bool stale = g_haveLiveData && now - g_lastUpdateMs > STALE_MS;
  if (ui.screen == SCR_NIGHT || (ui.screen == SCR_FACE && night) || stale) { hwLed(0, 0, 0); return; }

  const bool micNow = g_state["mic"] | false;
  const char* vst = jstr(g_state["voice"]["state"]);
  const char* cst = jstr(g_state["capture"]["state"]);
  if (!strcmp(vst, "rec") || !strcmp(cst, "rec")) {
    if ((now / 250) % 2) hwLed(LED_MAX, 0, 0);
    else hwLed(0, 0, 0);
    return;
  }
  if (micNow || (ui.screen == SCR_SIGN && ui.signMode == 2)) {
    hwLed(LED_MAX, 0, 0);  // Solid red ON AIR
    return;
  }
  if (ui.screen == SCR_ATTENTION || !strcmp(mode(), "waiting")) {
    if ((now / 400) % 2) hwLed(LED_MAX, LED_MAX * 55 / 100, 0);
    else hwLed(0, 0, 0);
    return;
  }
  if (ui.screen == SCR_DONE && aiAlertLevel >= 3) {
    if ((now / 180) % 2) hwLed(LED_MAX, LED_MAX, LED_MAX);
    else hwLed(LED_MAX, 0, 0);
    return;
  }
  if (ui.screen == SCR_DONE || now < renderDoneUntil || now < pomoDoneUntil ||
      (ui.screen == SCR_FACE && now < aiDoneUntil && faceIsAiTheme(ui.faceTheme)) ||
      (ui.screen == SCR_CHECKLIST && (ui.checkMask & checkDoneMask()) == checkDoneMask())) {
    hwLed(0, LED_MAX, 0);
    return;
  }
  if (ui.screen == SCR_SIGN) {
    const uint8_t sm = ui.signMode < 15 ? ui.signMode : 0;
    if (sm == 0) hwLed(0, LED_MAX * 45 / 100, LED_MAX);               // Derin Odak Mavi
    else if (sm == 1) hwLed(LED_MAX, LED_MAX * 55 / 100, 0);          // Render Kehribar
    else if (sm == 3) hwLed(0, LED_MAX, LED_MAX * 20 / 100);          // Müsait Yeşil
    else if (sm == 4) hwLed(LED_MAX * 65 / 100, 0, LED_MAX);          // Toplantıda Mor
    else if (sm == 5) hwLed(LED_MAX, LED_MAX * 38 / 100, 0);          // Kahve Molası Turuncu
    else if (sm == 6) hwLed(0, 0, 0);                                 // Uyuyor Kapalı
    else if (sm == 7) hwLed(LED_MAX, 0, LED_MAX * 65 / 100);          // Oyun Modu Pembe
    else if (sm == 8) hwLed(LED_MAX * 40 / 100, LED_MAX, 0);          // Yemekte Fıstık
    else if (sm == 9) {                                               // Acil Teslim nabız
      if ((now / 350) % 2) hwLed(LED_MAX, LED_MAX * 28 / 100, 0);
      else hwLed(0, 0, 0);
    } else if (sm == 10) hwLed(0, LED_MAX * 85 / 100, LED_MAX * 65 / 100); // Sporda Turkuaz
    else if (sm == 11) hwLed(LED_MAX * 45 / 100, LED_MAX * 35 / 100, LED_MAX); // Müzikte İndigo
    else if (sm == 12) hwLed(LED_MAX * 70 / 100, LED_MAX * 80 / 100, LED_MAX); // Ders Yumuşak Beyaz
    else if (sm == 13) hwLed(LED_MAX, LED_MAX * 50 / 100, 0);          // Telefonda Kehribar
    else hwLed(LED_MAX * 25 / 100, LED_MAX * 35 / 100, LED_MAX * 55 / 100); // Dışarıda
    return;
  }
  if (!g_state["render"].isNull() && (g_state["render"]["active"] | false)) {
    const float v = 0.25f + 0.75f * (0.5f + 0.5f * sinf(now / 700.0f));
    hwLed(LED_MAX * v, LED_MAX * v * 0.45f, 0);  // Render breathing amber
    return;
  }
  if (ui.screen == SCR_COLOR) {
    JsonObjectConst col = g_state["color"];
    const bool locked = col["locked"] | false;
    const bool useLive = !locked && g_liveColorValid && (now - g_liveColorMs < 3500);
    const int r = useLive ? g_liveColorR : (col["r"] | 217);
    const int g = useLive ? g_liveColorG : (col["g"] | 119);
    const int b = useLive ? g_liveColorB : (col["b"] | 87);
    hwLed((r * LED_MAX) / 255, (g * LED_MAX) / 255, (b * LED_MAX) / 255);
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
  else strlcpy(ui.status, "CLAWDPAD", sizeof(ui.status));

  ui.mood = homeMood();
  ui.autoRotate = false;
  ui.ledMode = ledMode;
  ui.wifiMode = wifiMode;
  ui.cydBrightPct = cydBrightPct;
  ui.uiTheme = uiTheme;
  ui.aiAlertLevel = aiAlertLevel;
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
  const bool legacyFlip = prefs.getBool("flip180", false);
  orientation = prefs.getUChar("orient", legacyFlip ? 2 : 0) & 3;
  ui.orientation = orientation;
  static const uint8_t INIT_ROTS[4] = {1, 0, 3, 2};
  tft.setRotation(INIT_ROTS[orientation]);
  hwSetOrientation(orientation);
  wifiMode = prefs.getBool("wifi", false);  // Default: Saf USB modu (Wi-Fi kapalı)
  ledMode = prefs.getUChar("led", 1);
  cydBrightPct = static_cast<uint8_t>(constrain(static_cast<int>(prefs.getUChar("bl_pct", 100)), 10, 100));
  ui.cydBrightPct = cydBrightPct;
  uiTheme = prefs.getUChar("uitheme", 0) & 3;
  ui.uiTheme = uiTheme;
  themeApply(uiTheme);
  aiAlertLevel = static_cast<uint8_t>(constrain(static_cast<int>(prefs.getUChar("aialert", 1)), 1, 4));
  ui.aiAlertLevel = aiAlertLevel;
  ui.faceAuto = prefs.getBool("fauto", true);
  ui.faceTheme = prefs.getUChar("ftheme", 0) % FACE_THEME_COUNT;
  faceSetTheme(ui.faceTheme);
  String savedLang = prefs.getString("lang", "");
  if (savedLang.length() > 0) {
    langSetOverride(savedLang.c_str());
    strlcpy(prevPcLang, savedLang.c_str(), sizeof(prevPcLang));
  }
  displayMode = (DisplayMode)min<uint8_t>(prefs.getUChar("mode", DISPLAY_MODE_DEFAULT), MODE_FACE);
  if (displayMode == MODE_AUTO) {
    displayMode = MODE_NORMAL;
    prefs.putUChar("mode", displayMode);
  }
  tft.invertDisplay(invertColors);
  tft.fillScreen(C_BG);
  hwBegin();  // after tft.init(), so the backlight pin stays on PWM
  extrasBegin(prefs);
  uiBegin(tft, orientation == 1 || orientation == 3);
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
  if (g_qrVersion != seenQrVersion) {
    seenQrVersion = g_qrVersion;
    forceRender = true;
  }

  char rcmd[32];
  while (consumeRemoteCmd(rcmd, sizeof(rcmd))) {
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

  extrasTickPet(now, prefs);
  extrasTickGames(now, prefs, forceRender);

  if (ui.pomoRunning && (now - lastPomoTick >= 1000)) {
    lastPomoTick += 1000;
    if (now - lastPomoTick >= 3000) lastPomoTick = now;
    if (ui.pomoRemSec > 0) {
      ui.pomoRemSec--;
    }
    if (ui.pomoRemSec == 0) {
      pomoDoneUntil = now + 6000;
      ui.pomoBreak = !ui.pomoBreak;
      if (!ui.pomoBreak) ui.pomoRounds++;
      ui.pomoRemSec = ui.pomoBreak ? ((ui.pomoPreset == 0) ? 300 : 600) : ((ui.pomoPreset == 0) ? 1500 : 3000);
      customToast = ui.pomoBreak ? "Odak Bitti! Mola Zamanı" : "Mola Bitti! Odak Zamanı";
      toastUntil = now + 3500;
    }
    if (ui.screen == SCR_POMODORO || ui.screen == SCR_MACROS2) forceRender = true;
  }

  updateNight(now);

  // events and timeouts (skipped when screen is locked)
  const bool attention = !g_state["attention"].isNull();
  const bool peeking = ui.screen == SCR_DETAIL && now - lastTouch < BACK_HOME_MS;
  if (!ui.screenLocked) {
    if (attention && ui.screen != SCR_ATTENTION && !peeking) go(SCR_ATTENTION);
    if (!attention && ui.screen == SCR_ATTENTION) goHome();
    if (ui.screen == SCR_DONE && aiAlertLevel == 1 && now > doneUntil) goHome();
    if ((ui.screen == SCR_SESSIONS || ui.screen == SCR_DETAIL) && now - lastTouch > BACK_HOME_MS) goHome();
    // at night the face sleeps on its own; the other modes show the night clock
    if (night && rotIndex(ui.screen) >= 0 && displayMode != MODE_FACE) go(SCR_NIGHT);
    if (!night && ui.screen == SCR_NIGHT) goHome();
  }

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

  if (ui.screen == SCR_COLOR && g_liveColorValid && (now - g_liveColorMs < 400) && (now - lastColorDraw >= 65)) {
    lastColorDraw = now;
    forceRender = true;
  }

  const bool macroAnim = (ui.screen == SCR_MACROS && macroImgHasAnim(0)) ||
                         (ui.screen == SCR_MACROS2 && macroImgHasAnim(1));
  const bool radarAnim = (ui.screen == SCR_RADAR && strcmp(jstr(g_state["radar"]["sw"], "circle"), "off") != 0);
  const uint32_t frameMs = (ui.screen == SCR_MUSIC || ui.screen == SCR_FORECAST || ui.screen == SCR_ASSISTANT || macroAnim || radarAnim || (ui.screen == SCR_DONE && aiAlertLevel >= 3) || (ui.toast && !strncmp(ui.toast,"Medya: ",7)) || extrasNeedsFastAnim(ui.screen)) ? MUSIC_ANIM_MS : ANIM_MS;
  if (forceRender || (now - lastFrame >= frameMs)) {
    forceRender = false;
    lastFrame = now;
    ui.frame++;
    fillCtx(now);
    if (ui.screen == SCR_FACE) {
      if (ui.faceAuto) {
        ui.faceTheme = faceThemeForApp(jstr(g_state["home"]["app"], "claude"));
        faceSetTheme(ui.faceTheme);
      }
      faceUpdate(homeMood(), now < happyUntil, now < aiDoneUntil, night, now);
    }
    if (ui.screen == SCR_MUSIC) musicTick(now);
    const bool dim = ui.screen == SCR_NIGHT || (ui.screen == SCR_FACE && night);
    const uint8_t dayBl = static_cast<uint8_t>(max(20, (static_cast<int>(cydBrightPct) * BL_DAY) / 100));
    hwBacklight(dim ? BL_NIGHT : dayBl);
    static int reportedSign = -1;
    static Screen reportedPage = SCR_MESSAGE;
    static uint32_t reportMs = 0;
    if (g_haveLiveData && (reportedPage != ui.screen || reportedSign != ui.signMode || now-reportMs >= 3000)) {
      reportedPage = ui.screen;
      reportedSign = ui.signMode;
      reportMs = now;
      const char* page = "";
      for (JsonVariantConst v : g_state["screen_order"].as<JsonArrayConst>()) {
        Screen candidate;
        if (screenFromId(v.as<const char*>(),candidate) && candidate == ui.screen) {
          page = v.as<const char*>();
          break;
        }
      }
      Serial.printf("{\"ev\":\"profile_state\",\"page\":\"%s\",\"sign\":%u,\"locked\":%s,\"orient\":\"%s\"}\n",
                    page, ui.signMode, ui.screenLocked ? "true" : "false", orientNameStr(orientation));
    }
    static Screen reported = SCR_MESSAGE;
    static uint32_t sentAt = 0;
    if(reported!=ui.screen || (*streamId() && now-sentAt>2000)) {
      if(reported!=ui.screen) pictureAt=0;
      reported=ui.screen; sentAt=now;
      Serial.printf("{\"ev\":\"stream\",\"id\":\"%s\"}\n",streamId());
    }
    if(!*streamId() || !pictureAt || now-pictureAt>6000) uiRender(ui);
    updateLed(now);
    lastLedMs = now;
  } else if ((ledMode == 3 || ledMode == 4 || ledMode == 7) && (now - lastLedMs >= 25)) {
    lastLedMs = now;
    updateLed(now);
  }
  if (!forceRender && !Serial.available()) delay(1);
}
