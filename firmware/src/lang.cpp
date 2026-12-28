#include "lang.h"
#include <Arduino.h>
#include "config.h"
#include "data.h"

static const Lang EN = {
  "LIMITS", "5 HOURS", "WEEKLY", "5h", "LAST STEPS", "Tasks %d/%d",
  "ATTENTION", "NEEDS APPROVAL", "Approve on your computer · tap middle: details",
  "Waiting for your approval",
  "SESSIONS", "%d jobs", "No sessions yet", "SESSION %d/%d", "REQUEST", "LAST MESSAGE",
  "Done!", "Idle", "NO CONNECTION",
  "Hello!", "Connecting to Wi-Fi...",
  "Wi-Fi setup", "On your phone, join the \"%s\" network and pick your home Wi-Fi on the page that opens.",
  "Resetting Wi-Fi", "The device restarts and opens the setup network.",
  "Normal mode", "Auto-rotate", "Face mode",
  "NOW PLAYING", "PLAYING", "PAUSED", "Nothing playing",
  "AGENDA", "No upcoming events",
  "PC MONITOR", "TASK MANAGER", "MACROS 1", "MACROS 2", "POMODORO", "AUDIO MIXER", "SCENES", "DOWNLOADS", "TAMAGOTCHI", "MINI GAMES", "MARKETS", "NEWS", "MATCH SCORE", "FLIGHT RADAR", "QUAKE RADAR", "PACKAGE TRACKER", "PRE-FLIGHT", "RENDER GUARD", "ROOM SIGN", "ANTIGRAVITY", "EXPORTS", "CLIPBOARD", "VOICE IDEAS", "FACE THEMES", "EDIT TIMER", "EDIT CALC", "DASHBOARD", "LIVE COLOR", "CAPTURE",
  false,
};

static const Lang TR = {
  "LİMİTLER", "5 SAAT", "HAFTALIK", "5s", "SON ADIMLAR", "Görevler %d/%d",
  "DİKKAT", "ONAY BEKLİYOR", "Bilgisayardan onayla · ortaya dokun: detay",
  "Bir izin bekleniyor",
  "OTURUMLAR", "%d iş", "Henüz oturum yok", "OTURUM %d/%d", "İSTEK", "SON MESAJ",
  "Bitti!", "Boşta", "BAĞLANTI YOK",
  "Merhaba!", "Wi-Fi'ye bağlanıyorum...",
  "Wi-Fi kurulumu", "Telefonundan \"%s\" ağına bağlan ve açılan sayfadan evdeki Wi-Fi'yi seç.",
  "Wi-Fi sıfırlanıyor", "Cihaz yeniden başlayıp kurulum ağını açacak.",
  "Normal mod", "Otomatik geçiş", "Yüz modu",
  "ŞİMDİ ÇALIYOR", "ÇALIYOR", "DURAKLATILDI", "Medya çalmıyor",
  "AJANDA", "Yaklaşan etkinlik yok",
  "PC DURUMU", "GÖREV YÖNETİCİSİ", "MAKRO 1", "MAKRO 2", "POMODORO", "SES MİKSERİ", "SAHNELER", "İNDİRİLENLER", "TAMAGOTCHİ", "MİNİ OYUNLAR", "CANLI PİYASA", "HABERLER", "MAÇ SKORU", "UÇAK RADARI", "DEPREM RADARI", "KARGO TAKİP", "EXPORT KONTROL", "RENDER NÖBETÇİSİ", "ODA TABELASI", "ANTIGRAVITY KOTA", "TELEGRAM EXPORT", "CANLI PANO", "SESLİ FİKİRLER", "YÜZ TEMALARI", "KURGU SÜRESİ", "KURGU HESAP", "ANA EKRAN 2", "CANLI RENK", "YAKALA & KAYIT",
  true,
};

static char s_langOverride[4] = "";

void langSetOverride(const char* code) {
  if (!code || !*code) {
    s_langOverride[0] = '\0';
    return;
  }
  strlcpy(s_langOverride, !strcmp(code, "en") ? "en" : "tr", sizeof(s_langOverride));
}

const char* langCode() {
  if (s_langOverride[0]) return s_langOverride;
  const char* code = jstr(g_state["lang"], CLAWD_LANG);
  return (!strcmp(code, "tr")) ? "tr" : "en";
}

const Lang& L() {
  return (!strcmp(langCode(), "tr")) ? TR : EN;
}

void fmtPct(char* out, int n, int value) {
  snprintf(out, n, L().percentFirst ? "%%%d" : "%d%%", value);
}
