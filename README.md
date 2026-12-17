<div align="center">

<img src="docs/images/banner.png" alt="ClawdPad Hero Banner" width="100%" />

# ClawdPad

**ESP32-2432S028R ("Cheap Yellow Display" / CYD) için Masaüstü Akıllı Kontrol Deck'i, 3D Plak & Senkron Söz Oynatıcısı, Canlı PC Telemetrisi ve Çoklu Makro İstasyonu**

[![Donanım](https://img.shields.io/badge/ESP32--2432S028R-CYD%202.8%22-D97757?style=for-the-badge&logo=espressif&logoColor=white)](#sistem-mimarisi)
[![Sürüm](https://img.shields.io/badge/Sürüm-v1.0.0%20Portable-1DB954?style=for-the-badge&logo=github&logoColor=white)](https://github.com/conquERROR76/clawd-ekran/releases)
[![Python](https://img.shields.io/badge/Python-3.12%20·%20Zero--Deps-60A5FA?style=for-the-badge&logo=python&logoColor=white)](#hızlı-kurulum)
[![Platform](https://img.shields.io/badge/Windows-10%20%2F%2011-0078D6?style=for-the-badge&logo=windows&logoColor=white)](#hızlı-kurulum)
[![Lisans](https://img.shields.io/badge/Lisans-MIT-94A3B8?style=for-the-badge)](LICENSE)

[Ekranlar & Özellikler](#ekranlar--özellikler) · [ClawdPad Studio](#clawdpad-studio) · [Sistem Mimarisi](#sistem-mimarisi) · [Tüm Kısayollar (33)](#33-çakışmasız-global-kısayol) · [Hızlı Kurulum](#hızlı-kurulum)

</div>

---

> ESP32-2432S028R (2.8" 320×240 CYD) dirençsel dokunmatik ekranın hassasiyeti düşünülerek **sıfır kaydırma hareketi** ilkesiyle; tek dokunuş butonları, tam ekran maskot modları ve `Ctrl + Shift + Alt` çakışmasız klavye kısayollarıyla çalışacak şekilde baştan tasarlanmıştır.

---

## Ekranlar & Özellikler

<p align="center">
  <img src="docs/images/screens_showcase.png" alt="ClawdPad Ekran Vitrini" width="92%" />
</p>

### 1. Medya, Ritim LED & Senkron Şarkı Sözleri
| Özellik | Detay |
| :--- | :--- |
| **3D Dönen Plak (`SCR_MUSIC`)** | Windows SMTC üzerinden aktif oynatıcıyı (`Spotify`, `YouTube`, `Netflix`, `Twitch`, `Kick`, `Prime`, `Disney+`, `SoundCloud`) ve `80×80 RGB565` albüm kapağını otomatik çeker; kol animasyonu ve ekolayzerle birlikte plak döner. |
| **Canlı Senkron Sözler (LRCLIB)** | Şarkı süresiyle eşleşen (`/api/get` + skorlu `/api/search`) LRC zaman damgaları ve `0.25s` hızlı enterpolasyon ile satır satır anlık vurgu; düz sözlerde süreye göre orantılı takip ve 6 sn sonra oto-senkrona dönen manuel kaydırma. |
| **Sadece Müzikte Ritim Tutan RGB LED** | Saf `ctypes` COM `IAudioMeterInformation` ile 15 Hz anlık sistem ses tepesi ölçülür; arka RGB LED **yalnızca Plak ekranındayken** müziğe göre ritim tutar. |

### 2. Yapay Zekâ Maskotları, Ana Ekran 2 & Kişisel Takvim
| Özellik | Detay |
| :--- | :--- |
| **Dinamik Uygulama Maskotları** | Aktif pencere / AI oturumuna göre maskot değişir: Google 4 renkli **Antigravity & Gemini**, **Codex**, **Claude**, **T3 Code**, **Video Kurgu** (Premiere/AE/Resolve/CapCut/OBS...), **Grafik Tasarım** (Photoshop/Illustrator/InDesign/Figma...) ve **İnternet Tarayıcısı** (Chrome/Edge/Firefox...). İş bitince **"Bitti!"** bildirimi ve yeşil LED yanar. |
| **Ana Ekran 1 & 2 (`SCR_HOME` / `SCR_DASH`)** | `SCR_HOME` sağ üstte hava durumu + derece (çift saat yok); `SCR_DASH`'te saniyeli dijital saat + analog saat, `17 Ara(12) · Per · 2026` tarih formatı, yağmur/kar animasyonlu hava kartı (sabah/akşam sayıları + AQI) ve **4+2 AI** kotası. |
| **Tam Ekran Maskot, Dil (`TR/EN`) & 180° Çevirme** | **12 Tam Ekran Tema** (`OTO MASKOT` açıkken 4 AI temasında iş bitince ✓ sevinç yüzü). Alt barda `<` \| **`DİL: TR / LANG: EN`** (sol) \| **`ÇEVİR 180°`** (sağ — baş aşağı & normal) \| `>` bulunur. |
| **Üçlü AI Limitler (`SCR_LIMITS`)** | **Claude**, **Antigravity** ve **Codex** 3'lü bölünmüş kota kartı (`PC` ekranında işlemci adı + ↓ DL / ↑ UL okları). |
| **Gece Modu & Günün Olayları** | `SCR_NIGHT` ve `SCR_DASH`'te yağmur/kar partikül animasyonu; Tamagotchi'de günlük `2500ml` su takibi (`+250ml SU`), esneme uyarısı ve maç/piyasa/hava olaylarına anlık maskot tepkileri. |
| **Antigravity 4'lü Otomatik Kota** | `agy usage --json` çıktısını her 120 saniyede bir sıfır token maliyetle okuyarak **Gemini** ve **Claude/GPT** 5 saatlik + haftalık kotalarını anlık senkronize eder. |
| **Bölünmüş Sesli Fikir Kaydedici** | Üstte iki büyük **BAŞLAT** / **DURDUR** butonu, altta yerel `faster-whisper` ile yazıya çevrilmiş sesli notların kaydırılabilir Markdown arşivi. |
| **Kişisel Google Takvim (`.ics`)** | Web kurulumundan veya Studio'dan kendi gizli `.ics` takvim URL'ini bağla; kişisel veriler yalnızca yerel bilgisayarda (`calendar_config.json`) tutulur, repo ile paylaşılmaz. |

### 3. Kurgu, Tasarım & Çift Makro İstasyonu
| Özellik | Detay |
| :--- | :--- |
| **SS, Çift Monitör & Tam Ekran Kayıt (`SCR_CAPTURE`)** | Sol tuşla orijinal kalite PNG SS → Telegram; sağ üstle Windows Tam Ekran Kaydı (`Win+Shift+R`) → **Bitir & Telegram** veya **Çöp Kutusuna Taşı**; alt orta butonla çoklu monitör seçimi (**E1 / E2 / TUM**). |
| **Çift Bağımsız Makro Ekranı (`K` & `J`)** | **Makro 1** ön plandaki `.exe` uygulamasına göre otomatik değişir; **Makro 2** ise özel **2 Sayfalı 3×2 Sistem & Ses** setiyle (Sayfa 1: Ses Çıkışı, Mik Sustur, Ekran Kilit, Parlak %60, Parlak %100, Sesi Kapat · Sayfa 2: DND, Gece Işığı, Ses -%5/+%5, Ekran Seç, Pomodoro) gelir; istenirse Studio'dan Makro 1 sayfası ödünç alınabilir (`Ctrl+Alt+Del` dahil özel sistem kısayolları desteklenir). |
| **Pomodoro & Mini Sistem Ses Mikseri (`O` & `U`)** | **Pomodoro (`O`)** `25/5` veya `50/10` odak halkası sunar; **Ses Mikseri (`U`)** dokunmatik ana ses & parlaklık çubuğu + Ses Çıkışı / Mikrofon / Odak (DND) kontrolü sağlar. |
| **Gelişmiş Arka RGB LED Stüdyosu** | Studio üzerinden **Sistem (Otomatik)**, **Sabit Özel Renk (HEX/Seçici)**, **Gökkuşağı**, **Nefes Alma**, **2700K Sıcak Lamba**, **Stüdyo D65 (6500K)**, **Siber Nabız** veya **Kapalı** modları + parlaklık (`%10–%100`) anında seçilebilir. |
| **Tamagotchi & Mini Oyunlar (`I` & `Q`)** | **Tamagotchi (`I`)**: ekrana özel **9 maskottan** dilediğini seç, besle, oyna, `+250ml SU`, uyut, sev; seviye & NVS su sayacı + olay tepkileri. **Mini Oyunlar (`Q`)**: `1/2 Zar`, `D4..D100 RPG`, `Yazı-Tura`, Studio'dan özelleştirilen `Karar Çarkı` ve `ms` `Refleks Testi`. |
| **Canlı Piyasa, Haberler & Maç Skoru (`1`, `3`, `2`)** | **Canlı Piyasa (`1`)**: Üst %60 grafikli ana kur + 5 aralık, alt split kurlar. **Haberler (`3`)**: 50/50 bölünmüş 5 ciddi Türkiye + 5 Dünya gündem başlığı (tıkla tam metin). **Maç Skoru (`2`)**: Seçilen takımın sırası, puanı, son 3/gelecek 3 & canlı yeşil saha. |
| **Özelleştirilebilir Ekran Sırası & Oda Tabelası (`S`)** | Studio'daki **Ekranlar & Kontrol** sekmesinden 27 ekranı aç/kapa & sırala; **15 Oda Tabelası** senaryosu için üstte görünecek **maskotu** Studio'dan seç. |
| **Canlı Renk, 4'lü Palet, Sabit Pano & Render → TG** | İmleç pikseli 10 Hz ekrana + RGB LED'e yansır; **`PALET`** moduyla 4 uyumlu renk kartı (**HEX/RGB/CMYK**) + dokunarak kopyalama (`SCR_COLOR`), sabit/canlı pano QR (`SCR_CLIPBOARD`) ve Render → TG. |
| **Tak-Çıkar USB + Windows Başlangıcı** | `ClawdPad_Studio.exe` açılışta arka planda (Sistem Tepsisi ikonuyla) çalışır; USB takılı değilken ~0% CPU harcar ve ekranı takar takmaz anında bağlanır. Görev Yöneticisi'nden veya tepsi ikonundan tek tıkla kapatılabilir. |

---

## ClawdPad Studio

<p align="center">
  <img src="docs/images/studio_preview.png" alt="ClawdPad Studio Masaüstü Kontrol Paneli" width="92%" />
</p>

Kurulum gerektirmeyen özel logolu taşınabilir **`ClawdPad_Studio.exe`** (GitHub **Releases** sayfasından indirilebilir) ve dahili yerel web paneli (`http://127.0.0.1:8765`):

- `2×2`, `3×2`, `3×3`, `4×2`, `4×3` esnek makro ızgara düzenleyici ve `12` adede kadar uygulama profili
- Canlı `320×240` CYD donanım önizleme ekranı
- Tek tıkla tuş kombinasyonu kaydedici, `7` buton rengi ve JSON ayar dışa/içe aktarma
- İnternet veya harici bulut bağımlılığı olmadan tamamen yerelde çalışır

---

## Sistem Mimarisi

```mermaid
flowchart LR
    subgraph PC["Windows PC · ClawdPad Köprüsü (Python 3.12 · ctypes/WinRT)"]
        A["SMTC + LRCLIB<br/>Medya & Senkron Sözler"]
        B["WASAPI Audio Meter<br/>15 Hz Ritim Akışı"]
        C["Telemetri + Pano<br/>CPU/GPU/Ağ/Timer/Exports"]
        D["agy usage + Whisper<br/>0-Token Kota & Sesli Not"]
        S["ClawdPad Studio<br/>http://127.0.0.1:8765"]
    end

    X["460800 baud USB Serial<br/>(veya İsteğe Bağlı Wi-Fi HTTP)"]

    subgraph CYD["ESP32-2432S028R (CYD 2.8&quot;)"]
        LCD["320×240 TFT UI<br/>16+ Ekran · 0 Kaydırma"]
        LED["Arka RGB LED<br/>Durum / Uyarı / Müzik Ritim"]
        TCH["Dirençsel Dokunmatik<br/>(Yalnızca Bas / Basılı Tut)"]
    end

    A --> X
    B --> X
    C --> X
    D --> X
    S <--> PC
    X <--> LCD
    X --> LED
    TCH --> X
```

---

## 33 Çakışmasız Global Kısayol

Tüm kısayollar **`Ctrl + Shift + Alt + ...`** kombinasyonuyla çalışır; Windows, Premiere Pro, After Effects ve tarayıcı kısayollarıyla çakışmaz. Donanım (`BOOT`), dokunmatik ve Windows/Makro (`Ctrl+Alt+Del` dahil) tam listesi: [docs/KISAYOLLAR.md](docs/KISAYOLLAR.md).

| Kategori | Kısayol | İşlev |
| :--- | :--- | :--- |
| **Gezinme** | `Ctrl + Shift + Alt + Sağ / Sol Ok` | Sonraki / Önceki sayfaya anında geçiş |
| **Gezinme** | `Ctrl + Shift + Alt + Yukarı / Aşağı Ok` | Alt sayfa / liste / şarkı sözü / tabela kaydırma |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + D` | **Ana Ekran 2** (Analog + Saniyeli Dijital Saat, Takvim, Hava/Yağmur, 6'lı Kota) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 1` | **Canlı Piyasa** (Üst %60 Grafik + 5 Zaman Aralığı / Alt %40 Kurlar) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 3` | **Güncel Haberler** (Sol: 5 Türkiye Gündemi · Sağ: 5 Dünya Gündemi) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 2` | **Maç Skoru Bantı** (Lig Sırası, Son 3/Gelecek 3 & Canlı Yeşil Saha) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + P` | **PC Durumu** (CPU Adı, GPU % & °C, VRAM, RAM, ↓ DL / ↑ UL Ağ, Disk C:) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + G` | **Antigravity 4'lü Kota** (Gemini & Claude/GPT 5s + 7g) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + A` | **Ajanda** (Google Takvim yaklaşan etkinlikler) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + Y` | **Yakala & Kayıt** (SS → Telegram + Tam Ekran Video Kaydı → Telegram / Çöp) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + X` | **Anlık Orijinal Kalite SS → Telegram** |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + R` | **Canlı Renk Seçici & 4'lü Palet** (`HEX / RGB / CMYK / HSL` + RGB LED) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + B` | **Canlı Pano, Sabit Kalıplar & QR Kod** (Üstte sabit kalıplar + onaylı QR) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + N` | **Son İndirilenler** (Klasörde Aç & Telegram'a At) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + Z` | **Çalışma Sahneleri** (`Kurgu / Tasarım / Odak / Gece` tek dokunuş) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + E` | **Telegram Export Geçmişi** (Tek dokunuşla tekrar gönder) |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + M` | **3D Dönen Plak** & LRCLIB Senkron Sözler |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + K` | **Makro Pedi 1** (Ön plandaki uygulamaya göre otomatik set) |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + J` | **Makro Pedi 2** (**2 Sayfa 3×2 Sistem & Ses**: Ses Çıkışı, Mik, Kilit, Parlak %60/%100, Mute) |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + O` | **Pomodoro & Mola Zamanlayıcı** (`25/5` ve `50/10`) |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + U` | **Mini Sistem Ses Mikseri** (Ses, Parlaklık, Çıkış, Mik, DND) |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + T` | **Otomatik Kurgu Kronometresi** |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + H` | **Kurgu Bitrate & Kare Hesaplayıcı** |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + V` | **Sesli Fikirler** (Yerel Whisper ses kaydı & liste) |
| **Kurgu & Ses** | `Ctrl + Shift + Alt + C` | **Export Pre-Flight Kontrol Listesi** |
| **Görünüm & Donanım** | `Ctrl + Shift + Alt + I` | **Tamagotchi** (9 Maskot · `+250ml SU` · Günün Olayları · Besle / Oyna / Uyut / Sev) |
| **Görünüm & Donanım** | `Ctrl + Shift + Alt + Q` | **Mini Oyunlar** (1/2 Zar, RPG D4-D100, Yazı-Tura, Karar Çarkı, Refleks) |
| **Görünüm & Donanım** | `Ctrl + Shift + Alt + S` | **Oda Tabelası** (15 hazır senaryo + seçilebilir maskot) |
| **Görünüm & Donanım** | `Ctrl + Shift + Alt + F` | **Tam Ekran Clawd Yüz Modu** Aç / Kapa (Tema menüsünde `TR/EN` & `ÇEVİR 180°`) |
| **Görünüm & Donanım** | `Ctrl + Shift + Alt + L` | **Arka RGB LED Modu** Döngüsü (Oto / Kapalı / D65 / Renkler) |
| **Görünüm & Donanım** | `Ctrl + Shift + Alt + W` | **Saf USB ↔ Wi-Fi Mod Geçişi** |
| **Donanım & Sistem** | `BOOT` (Kısa / 1.5s / 5s) + `Ctrl+Alt+Del` | Sonraki Sayfa / Renk Tersle / USB↔Wi-Fi · Makrolarda `Ctrl+Alt+Del`, `Win+L`, `Win+Shift+S` destekli |

---

## Hızlı Kurulum

### Seçenek 1 — Taşınabilir Windows Uygulaması (Önerilen)
1. [Releases (v1.0.0)](https://github.com/conquERROR76/clawd-ekran/releases/tag/v1.0.0) sayfasından **`ClawdPad_Studio_v1.0.0_Windows_Portable.zip`** dosyasını indirip bir klasöre çıkarın.
2. ESP32 CYD kartını Type-C / Micro-USB kablosuyla bilgisayara bağlayın.
3. **`ClawdPad_Studio.exe`** dosyasını çalıştırın; COM portu (`CH340`/`CP210x`) otomatik algılanır ve Studio paneli `http://127.0.0.1:8765` adresinde açılır.

### Seçenek 2 — Kaynak Koddan Çalıştırma & Firmware Yükleme
```powershell
# 1. Firmware derleme (PlatformIO — env: cyd2usb / cyd)
python -m platformio run -d firmware -e cyd2usb

# 2. Donanıma yazma (kart BOOT+RESET ile bootloader modundayken COM9 örneği)
python -m esptool --chip esp32 --port COM9 --baud 460800 --before no_reset --after hard_reset write_flash -z `
  0x1000 firmware\.pio\build\cyd2usb\bootloader.bin `
  0x8000 firmware\.pio\build\cyd2usb\partitions.bin `
  0x10000 firmware\.pio\build\cyd2usb\firmware.bin

# 3. PC Köprüsünü ve ClawdPad Studio'yu başlatma
python -u bridge\kopru.py --auto --open-studio
```

---

## Lisans

- **MIT Lisansı** — [LICENSE](LICENSE)
