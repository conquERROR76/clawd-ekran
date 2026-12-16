<div align="center">

<img src="docs/images/banner.png" alt="ClawdPad Hero Banner" width="100%" />

# ClawdPad

**ESP32-2432S028R ("Cheap Yellow Display" / CYD) için Masaüstü Akıllı Kontrol Deck'i, 3D Plak & Senkron Söz Oynatıcısı, Canlı PC Telemetrisi ve Çoklu Makro İstasyonu**

[![Donanım](https://img.shields.io/badge/ESP32--2432S028R-CYD%202.8%22-D97757?style=for-the-badge&logo=espressif&logoColor=white)](#sistem-mimarisi)
[![Sürüm](https://img.shields.io/badge/Sürüm-v1.1.0%20Portable-1DB954?style=for-the-badge&logo=github&logoColor=white)](https://github.com/conquERROR76/clawd-ekran/releases/tag/v1.1.0)
[![Python](https://img.shields.io/badge/Python-3.12%20·%20Zero--Deps-60A5FA?style=for-the-badge&logo=python&logoColor=white)](#hızlı-kurulum)
[![Platform](https://img.shields.io/badge/Windows-10%20%2F%2011-0078D6?style=for-the-badge&logo=windows&logoColor=white)](#hızlı-kurulum)
[![Lisans](https://img.shields.io/badge/Lisans-MIT-94A3B8?style=for-the-badge)](LICENSE)

[Ekranlar & Özellikler](#ekranlar--özellikler) · [ClawdPad Studio](#clawdpad-studio) · [Sistem Mimarisi](#sistem-mimarisi) · [Global Kısayollar](#20-çakışmasız-global-kısayol) · [Hızlı Kurulum](#hızlı-kurulum)

</div>

---

> **[Emiryz-162/clawd-desk](https://github.com/Emiryz-162/clawd-desk)** (MIT) temel alınarak sıfırdan genişletilmiştir. Dirençsel (resistive) dokunmatik ekranın hassasiyeti düşünülerek **sıfır kaydırma hareketi** ilkesiyle; tek dokunuş butonları, tam ekran maskot modları ve `Ctrl + Shift + Alt` çakışmasız klavye kısayollarıyla çalışacak şekilde tasarlanmıştır.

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

### 2. Yapay Zekâ, Kota & İkinci Beyin
| Özellik | Detay |
| :--- | :--- |
| **Tam Ekran Maskot & Tema Menüsü** | **6 Tam Ekran Tema** (`Klasik Clawd`, `Neko-chan`, `Hoshino`, `Akane`, `Retro B-MO`, `Cyber Visor`). Klasik Clawd medyaya göre kulaklık, ekran, 3D gözlük veya mikrofon takar; proje durumuna göre renk/aksesuar giyer. |
| **Antigravity 4'lü Otomatik Kota** | `agy usage --json` çıktısını her 120 saniyede bir sıfır token maliyetle okuyarak **Gemini** ve **Claude/GPT** 5 saatlik + haftalık kotalarını anlık senkronize eder. |
| **Bölünmüş Sesli Fikir Kaydedici** | Üstte iki büyük **BAŞLAT** / **DURDUR** butonu, altta yerel `faster-whisper` (`C:\AI_Modelleri`) ile yazıya çevrilmiş son sesli notların kaydırılabilir listesi (`Sesli-Notlar`). |
| **Google Takvim Günlük Senkron** | Günde 1 kez otomatik kontrol (`readonly`) ile yaklaşan toplantı/hatırlatmaları bildirim şeridi ve ajanda ekranında gösterir. |

### 3. Kurgu, Tasarım & Hızlı Araçlar
| Özellik | Detay |
| :--- | :--- |
| **Akıllı Çoklu Makro İstasyonu** | Ön plandaki uygulamayı (`.exe`) otomatik tanır: **Premiere Pro, After Effects, DaVinci Resolve, Photoshop, Illustrator, CapCut ve Genel & Medya** hazır gelir; `12` sayfaya kadar özelleştirilebilir. |
| **Otomatik Kurgu Kronometresi** | Kurgu ve tasarım yazılımlarında aktif çalışma süresini (2 dk hareketsizlikte otomatik duraklayarak) proje bazlı sayar ve günlük kaydeder. |
| **Bitrate & Dosya Boyutu Hesaplayıcı** | Hedef kurgu süresi için (`15s` – `2sa`) `4K H.265`, `1080p Reels` ve `ProRes 422` tahmini çıktı boyutunu anlık hesaplar. |
| **Tek Tık Orijinal Kalite SS → Telegram** | DPI duyarlı tam çözünürlüklü ekran görüntüsünü kayıpsız PNG olarak alır ve tek kısayol/butonla Telegram sohbetine gönderir. |
| **Telegram Export Geçmişi & Canlı Pano** | Gönderilen son exportları listeden tek dokunuşla Telegram'a tekrar atar; Windows panosundaki son öğeleri (HEX renk kutusu dahil) tek tıkla aktif pencereye yapıştırır. |
| **PC Donanım Telemetrisi & Oda Tabelası** | CPU `%` & `°C`, GPU `%` & `°C`, VRAM, RAM, anlık **Download / Upload** ağ hızı, Disk `C:`, `ON AIR` mikrofon durumu + **10 farklı Oda Tabelası**. |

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

## 20 Çakışmasız Global Kısayol

Tüm kısayollar **`Ctrl + Shift + Alt + ...`** kombinasyonuyla çalışır; Windows, Premiere Pro, After Effects ve tarayıcı kısayollarıyla çakışmaz:

| Kısayol | İşlev | Kısayol | İşlev |
| :--- | :--- | :--- | :--- |
| `Sağ` / `Sol Ok` | Ana sayfalar arası geçiş | `Yukarı` / `Aşağı Ok` | Alt sayfa / liste / şarkı sözü kaydırma |
| `P` | PC Donanım & Ağ Telemetrisi | `T` | Otomatik Kurgu Kronometresi |
| `H` | Kurgu Bitrate Hesaplayıcı | `X` | Anlık Kaliteli SS → Telegram |
| `G` | Antigravity 4'lü Kota | `V` | Sesli Fikirler (Başlat / Durdur / Liste) |
| `E` | Telegram Export Geçmişi | `B` | Canlı Windows Pano Geçmişi |
| `A` | Google Takvim Ajanda | `M` | 3D Plak & Senkron Şarkı Sözleri |
| `K` | Bağlamsal Makro Pedi | `C` | Export Pre-Flight Kontrol Listesi |
| `S` | Oda Tabelası (10 Varyasyon) | `F` | Tam Ekran Maskot & Tema Menüsü |
| `L` | Arka RGB LED Modu | `W` | Saf USB ↔ Wi-Fi Mod Geçişi |

---

## Hızlı Kurulum

### Seçenek 1 — Taşınabilir Windows Uygulaması (Önerilen)
1. [Releases (v1.1.0)](https://github.com/conquERROR76/clawd-ekran/releases/tag/v1.1.0) sayfasından **`ClawdPad_Studio_v1.1_Windows_Portable.zip`** dosyasını indirip bir klasöre çıkarın.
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

## Lisans & Teşekkür

- **MIT Lisansı** — [LICENSE](LICENSE)
- Orijinal konsept ve açık kaynak temeli: [Emiryz-162/clawd-desk](https://github.com/Emiryz-162/clawd-desk)
