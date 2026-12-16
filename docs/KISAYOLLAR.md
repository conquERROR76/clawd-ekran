# ClawdPad — Tüm Kısayollar ve Donanım Kontrolleri (32 Global Kısayol)

Tüm bilgisayar kısayolları **`Ctrl + Shift + Alt + <Tuş>`** kombinasyonuyla çalışır. Windows, Premiere Pro, After Effects, DaVinci Resolve ve tarayıcı kısayollarıyla çakışmaz.

## Global Klavye Kısayolları

| Kısayol | Komut | Ekran / İşlev |
| :--- | :--- | :--- |
| `Ctrl + Shift + Alt + Sağ Ok` | `next` | Sonraki ekrana anında geç |
| `Ctrl + Shift + Alt + Sol Ok` | `prev` | Önceki ekrana anında geç |
| `Ctrl + Shift + Alt + Yukarı Ok` | `sub_up` | Alt sayfa / liste / söz / tema / tabela yukarı |
| `Ctrl + Shift + Alt + Aşağı Ok` | `sub_down` | Alt sayfa / liste / söz / tema / tabela aşağı |
| `Ctrl + Shift + Alt + D` | `dash` | **Ana Ekran 2** (Analog+Dijital Saat, Takvim, Hava/AQI/Yağmur, 4+2 Kota) |
| `Ctrl + Shift + Alt + P` | `pc` | **PC Durumu** (CPU, GPU, VRAM, RAM, Ağ DL/UL, Disk C:) |
| `Ctrl + Shift + Alt + G` | `antigravity` | **Antigravity 4'lü Kota** (Gemini & Claude/GPT 5s + 7g) |
| `Ctrl + Shift + Alt + A` | `agenda` | **Ajanda** (Google Takvim yaklaşan etkinlikler) |
| `Ctrl + Shift + Alt + Y` | `capture` | **Yakala & Kayıt** (SS → Telegram + Tam Ekran Video Kaydı → Telegram / Çöp) |
| `Ctrl + Shift + Alt + X` | `ss_tg` | **Anlık Orijinal Kalite SS → Telegram** |
| `Ctrl + Shift + Alt + R` | `color` | **Canlı Renk Seçici** (İmleç HEX / RGB / CMYK / HSL + RGB LED) |
| `Ctrl + Shift + Alt + B` | `clipboard` | **Canlı Pano, Sabit Kalıplar & Onaylı QR Kod** |
| `Ctrl + Shift + Alt + E` | `exports` | **Telegram Export Geçmişi** |
| `Ctrl + Shift + Alt + N` | `downloads` | **Son İndirilenler** (Klasörde Aç & Telegram'a At) |
| `Ctrl + Shift + Alt + Z` | `scenes` | **Çalışma Sahneleri** (`Kurgu / Tasarım / Odak / Gece` Tek Dokunuş Modu) |
| `Ctrl + Shift + Alt + I` | `pet` | **Tamagotchi** (9 Bağımsız Maskot · Besle, Oyna, Uyut, Sev) |
| `Ctrl + Shift + Alt + Q` | `games` | **Mini Oyunlar** (1/2 Zar, D4..D100, Yazı-Tura, Karar Çarkı, Refleks) |
| `Ctrl + Shift + Alt + 1` | `market` | **Canlı Piyasa** (Grafikli Ana Kur + 5 Aralık, Alt Split Kurlar) |
| `Ctrl + Shift + Alt + 2` | `sports` | **Maç Skoru** (Sıra/Puan, Son 3 & Gelecek 3, Canlı Yeşil Saha) |
| `Ctrl + Shift + Alt + M` | `music` | **3D Dönen Plak** & Senkron Şarkı Sözleri |
| `Ctrl + Shift + Alt + K` | `macros` | **Makro Pedi 1** (Ön plandaki `.exe` uygulamasına göre otomatik set) |
| `Ctrl + Shift + Alt + J` | `macros2` | **Makro Pedi 2** (**Sistem & Ses 4×3** — Odak DND, Gece Işığı, Ses/Parlaklık ±%5, Mik Sustur, Pomodoro) |
| `Ctrl + Shift + Alt + O` | `pomodoro` | **Pomodoro & Mola Zamanlayıcı** (25/5 ve 50/10 odak turları) |
| `Ctrl + Shift + Alt + U` | `mixer` | **Mini Sistem Ses Mikseri** (Ses, Parlaklık, Çıkış Cihazı, Mik, DND) |
| `Ctrl + Shift + Alt + T` | `timer` | **Otomatik Kurgu Kronometresi** |
| `Ctrl + Shift + Alt + H` | `calc` | **Kurgu Bitrate & Kare Hesaplayıcı** |
| `Ctrl + Shift + Alt + V` | `voice` | **Sesli Fikirler** (Yerel Whisper ses notları) |
| `Ctrl + Shift + Alt + C` | `checklist` | **Export Pre-Flight Kontrol Listesi** |
| `Ctrl + Shift + Alt + S` | `sign` | **Oda Tabelası** (10 hazır mod) |
| `Ctrl + Shift + Alt + F` | `face` | **Tam Ekran Clawd Yüz Modu** Aç / Kapa |
| `Ctrl + Shift + Alt + L` | `led_mode` | **Arka RGB LED Modu** (Oto / Kapalı / D65 / Renkler) |
| `Ctrl + Shift + Alt + W` | `wifi_toggle` | **Saf USB ↔ Wi-Fi Mod Geçişi** |

## Donanım Tuşları (ESP32 CYD Arkasındaki `BOOT` Tuşu)
- **Kısa basma:** Sonraki ekrana geçer (Plak / Gece / Yüz modlarında ana eylem).
- **1.5 sn basılı tutma:** Ekran renk tersliğini (`invertDisplay`) değiştirir ve kaydeder.
- **5 sn basılı tutma:** Saf USB ↔ Wi-Fi modları arasında geçiş yapar.

## Dokunmatik İpuçları
- **Basılı Tutma (1.5 sn):** Normal Mod ↔ Tam Ekran Yüz Modu arasında geçiş yapar.
- **Sol / Sağ Kenar:** Sayfalar arası geri / ileri.
- **Pano Ekranı (`B`):** Üstte 4 adede kadar **Sabit Pano Kalıbı (`PIN`)** + canlı pano; öğeye dokun → **EVET · QR YAP** veya **HAYIR** (sağ üstte ufak `Yapıştır`).
- **Çalışma Sahneleri (`Z`) & Son İndirilenler (`N`):** Sahneler DND, Gece Işığı, LED, Ses, Makro 1 ve Pomodoro'yu tek dokunuşla kurar; Son İndirilenler dosyayı açar veya Telegram'a atar.
- **Render Kalkanı:** Alt butondan son export'u tek dokunuşla Telegram'a gönder (`SON EXPORT -> TELEGRAM'A AT`).
- **Yüz Temaları & Oto Maskot:** `OTO MASKOT` açıkken aktif AI/uygulamaya göre tam ekran tema otomatik değişir; `Claude / Antigravity / Codex / T3 Code` yazışmayı bitirince ekranda ✓ rozetli özel sevinç ifadesi görünür. Alt ortadaki `DİL: TR / LANG: EN` butonu dili değiştirir.
- **Yakala & Kayıt (`Y`):** Sol kart = **Ekran Görüntüsü → Telegram**, Sağ üst = **Kayda Gir** (Windows Tam Ekran), Sağ alt sol = **Çöp Kutusuna Taşı**, Sağ alt sağ = **Bitir & Telegram'a At**, Alt orta = **Monitör Seçici (`E1 / E2 / TUM`)**.
- **Özelleştirme & Takvim:** [ClawdPad Studio](http://127.0.0.1:8765) üzerinden ekran sırası/aç-kapa, 4 Sabit Pano Kalıbı, 6 maddelik **Export Kontrol Listesi**, **Google Takvim (`.ics`)** ve **Makro Pedi 1 & 2** ayarlanır.
