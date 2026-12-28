#include "net.h"
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiManager.h>
#include <time.h>
#include "config.h"
#include "data.h"
#include "extras.h"
#include "macro_img.h"
#include "music.h"

static WebServer server(80);
static WiFiManager wm;
static bool servicesUp = false;
static bool wifiEnabled = false;

static String serialBuf;

static void handleState() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"empty body\"}");
    return;
  }
  const String& body = server.arg("plain");
  if (applyStateJson(body.c_str(), body.length())) {
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad json\"}");
  }
}

static void handleCmd() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  JsonDocument doc;
  if (deserializeJson(doc, server.arg("plain")) || !doc["cmd"].is<const char*>()) {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad cmd\"}");
    return;
  }
  setRemoteCmd(doc["cmd"].as<const char*>());
  server.send(200, "application/json", "{\"ok\":true}");
}

static void handleArt() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  const String& body = server.arg("plain");
  if (body.length() == MUSIC_ART_BYTES) {
    musicSetArt(reinterpret_cast<const uint8_t*>(body.c_str()), body.length());
    server.send(200, "application/json", "{\"ok\":true}");
  } else if (musicSetArtBase64(body.c_str(), body.length())) {
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad art\"}");
  }
}

static void handleQr() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  const String& body = server.arg("plain");
  if (qrEncodeText(body.c_str())) {
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad qr\"}");
  }
}

static void handleLogo(uint8_t slot) {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  const String& body = server.arg("plain");
  if (extrasSetLogoBase64(slot, body.c_str(), body.length())) {
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad logo\"}");
  }
}

static void handleMacroImg() {
  if (!server.hasArg("plain")) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  const int bank = server.hasArg("b") ? server.arg("b").toInt() : 0;
  const int btn = server.hasArg("i") ? server.arg("i").toInt() : -1;
  const String& body = server.arg("plain");
  if (bank >= 0 && bank <= 1 && btn >= 0 && btn < 12 &&
      macroImgSetBase64(static_cast<uint8_t>(bank), static_cast<uint8_t>(btn), body.c_str(), body.length())) {
    server.send(200, "application/json", "{\"ok\":true}");
  } else {
    server.send(400, "application/json", "{\"ok\":false,\"error\":\"bad mimg\"}");
  }
}

static void handleRoot() {
  String s = "ClawdPad\nip: " + WiFi.localIP().toString() +
             "\nstate updates: " + String(g_stateVersion) +
             "\nlive data: " + (g_haveLiveData ? "yes" : "no (demo)") + "\n";
  server.send(200, "text/plain; charset=utf-8", s);
}

// Runs once, the first time we are on Wi-Fi.
static void startServices() {
  Serial.printf("[net] connected, ip=%s\n", WiFi.localIP().toString().c_str());
  if (MDNS.begin(CLAWD_HOSTNAME)) MDNS.addService("http", "tcp", 80);
  configTzTime(CLAWD_TZ, "pool.ntp.org", "time.google.com");
  server.on("/", HTTP_GET, handleRoot);
  server.on("/state", HTTP_POST, handleState);
  server.on("/cmd", HTTP_POST, handleCmd);
  server.on("/art", HTTP_POST, handleArt);
  server.on("/logo1", HTTP_POST, []() { handleLogo(0); });
  server.on("/logo2", HTTP_POST, []() { handleLogo(1); });
  server.on("/mimg", HTTP_POST, handleMacroImg);
  server.on("/qr", HTTP_POST, handleQr);
  server.begin();
  servicesUp = true;
}

void netSetWifiEnabled(bool enable) {
  wifiEnabled = enable;
  if (!enable) {
    if (wm.getConfigPortalActive()) wm.stopConfigPortal();
    if (servicesUp) {
      server.stop();
      servicesUp = false;
    }
    WiFi.disconnect(false, false);
    WiFi.mode(WIFI_OFF);
    Serial.println("[net] Saf USB modu (Wi-Fi kapali)");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(CLAWD_HOSTNAME);
  WiFi.setAutoReconnect(true);

  wm.setConfigPortalBlocking(false);
  wm.setConnectTimeout(15);
  wm.setConfigPortalTimeout(0);
  if (wm.autoConnect(CLAWD_AP_NAME)) startServices();
  else Serial.println("[net] Wi-Fi modu: kurulum agi acik -> " CLAWD_AP_NAME);
}

bool netWifiEnabled() { return wifiEnabled; }

void netBegin(bool enableWifi) {
  serialBuf.reserve(12288);
  netSetWifiEnabled(enableWifi);
}

void netLoop() {
  if (wifiEnabled) {
    wm.process();
    if (WiFi.status() == WL_CONNECTED) {
      if (wm.getConfigPortalActive()) wm.stopConfigPortal();
      if (!servicesUp) startServices();
    }
    if (servicesUp) server.handleClient();
  }

  // Same JSON (or ART:<base64>) can arrive over USB serial, one message per line.
  while (Serial.available()) {
    const char ch = static_cast<char>(Serial.read());
    if (ch == '\n') {
      serialBuf.trim();
      if (serialBuf.startsWith("{")) {
        if (applyStateJson(serialBuf.c_str(), serialBuf.length())) Serial.println("{\"ok\":true}");
      } else if (serialBuf.startsWith("JPG") && serialBuf.length()>5) {
        extern void acceptPicture(String&);
        acceptPicture(serialBuf);
      } else if (serialBuf.startsWith("ART:")) {
        if (musicSetArtBase64(serialBuf.c_str() + 4, serialBuf.length() - 4)) {
          Serial.println("{\"ok\":true,\"art\":true}");
        }
      } else if (serialBuf.startsWith("LOGO1:")) {
        if (extrasSetLogoBase64(0, serialBuf.c_str() + 6, serialBuf.length() - 6)) {
          Serial.println("{\"ok\":true,\"logo\":1}");
        }
      } else if (serialBuf.startsWith("LOGO2:")) {
        if (extrasSetLogoBase64(1, serialBuf.c_str() + 6, serialBuf.length() - 6)) {
          Serial.println("{\"ok\":true,\"logo\":2}");
        }
      } else if (serialBuf.startsWith("MIMG:")) {
        // Format: MIMG:<bank>:<btn>:<base64|CLR>
        const int c1 = serialBuf.indexOf(':', 5);
        const int c2 = (c1 > 5) ? serialBuf.indexOf(':', c1 + 1) : -1;
        if (c1 > 5 && c2 > c1 + 1) {
          const int bank = serialBuf.substring(5, c1).toInt();
          const int btn = serialBuf.substring(c1 + 1, c2).toInt();
          const char* b64 = serialBuf.c_str() + c2 + 1;
          const size_t b64Len = serialBuf.length() - static_cast<size_t>(c2 + 1);
          if (bank >= 0 && bank <= 1 && btn >= 0 && btn < 12 &&
              macroImgSetBase64(static_cast<uint8_t>(bank), static_cast<uint8_t>(btn), b64, b64Len)) {
            Serial.printf("{\"ok\":true,\"mimg\":%d}\n", btn);
          }
        }
      } else if (serialBuf.startsWith("BEAT:")) {
        g_audioBeat = static_cast<uint8_t>(constrain(atoi(serialBuf.c_str() + 5), 0, 100));
        g_audioBeatMs = millis();
      } else if (serialBuf.startsWith("COL:") && serialBuf.length() >= 10) {
        const uint32_t hex = strtoul(serialBuf.c_str() + 4, nullptr, 16);
        g_liveColorR = (hex >> 16) & 0xFF;
        g_liveColorG = (hex >> 8) & 0xFF;
        g_liveColorB = hex & 0xFF;
        g_liveColorValid = true;
        g_liveColorMs = millis();
      } else if (serialBuf.startsWith("QRT:")) {
        if (qrEncodeText(serialBuf.c_str() + 4)) {
          Serial.println("{\"ok\":true,\"qr\":true}");
        }
      }
      serialBuf = "";
    } else if (serialBuf.length() < 24576) {
      serialBuf += ch;
    }
  }
}

bool netConnected() { return wifiEnabled && WiFi.status() == WL_CONNECTED; }

bool netSetupOpen() { return wifiEnabled && wm.getConfigPortalActive() && !netConnected(); }

String netIp() { return netConnected() ? WiFi.localIP().toString() : String("USB"); }

bool netClock(char* out, size_t n) {
  struct tm t;
  if (!getLocalTime(&t, 0)) return false;
  strftime(out, n, "%H:%M", &t);
  return true;
}

void netResetWifi() {
  wm.resetSettings();
  delay(200);
  ESP.restart();
}
