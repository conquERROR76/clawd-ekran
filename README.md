<div align="center">

<img src="docs/images/banner.png" alt="ClawdPad v1 Banner" width="100%" />

# ClawdPad

**ESP32-2432S028R ("Cheap Yellow Display" / CYD 2.8") için Masaüstü Akıllı Kontrol Deck'i, 3D Plak & Senkron Söz Oynatıcısı, Canlı PC Telemetrisi ve Çoklu Makro İstasyonu**

[![Donanım](https://img.shields.io/badge/ESP32--2432S028R-CYD%202.8%22-D97757?style=for-the-badge&logo=espressif&logoColor=white)](#uyumlu-ekran-modelleri)
[![Sürüm](https://img.shields.io/badge/Sürüm-v1.3.1%20Portable-FFDD00?style=for-the-badge&logo=github&logoColor=black)](https://github.com/conquERROR76/clawd-ekran/releases/tag/v1.3.1)
[![Buy Me a Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-bykyo-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black)](https://buymeacoffee.com/bykyo)
[![Öneri / Geri Bildirim](https://img.shields.io/badge/Öneri%20%2F%20Feedback-GitHub%20Issues-18181D?style=for-the-badge&logo=github&logoColor=FFDD00)](https://github.com/conquERROR76/clawd-ekran/issues)
[![Python](https://img.shields.io/badge/Python-3.12%20·%20Zero--Deps-60A5FA?style=for-the-badge&logo=python&logoColor=white)](#hızlı-kurulum)
[![Platform](https://img.shields.io/badge/Windows-10%20%2F%2011-0078D6?style=for-the-badge&logo=windows&logoColor=white)](#hızlı-kurulum)
[![Lisans](https://img.shields.io/badge/Lisans-MIT-94A3B8?style=for-the-badge)](LICENSE)

[Ekranlar](#ekranlar--özellikler) · [Uyumlu Ekranlar](#uyumlu-ekran-modelleri) · [3D Kasa](#3d-yazdırılabilir-kasa) · [ClawdPad Studio](#clawdpad-studio) · [Telegram Kurulumu](#i̇steğe-bağlı-telegram-botu-kurulumu) · [Kısayollar (39)](#39-çakışmasız-global-kısayol) · [Kurulum](#hızlı-kurulum)

</div>

---

> ESP32-2432S028R (2.8" 320×240 CYD) dirençsel dokunmatik ekranın hassasiyeti düşünülerek **sıfır kaydırma hareketi** ilkesiyle; tek dokunuş butonları, tam ekran maskot modları ve `Ctrl + Shift + Alt` çakışmasız klavye kısayollarıyla çalışacak şekilde baştan tasarlanmıştır.

---

## v1.3 ile gelen yenilikler

[Windows paketini indir (v1.3.1)](https://github.com/conquERROR76/clawd-ekran/releases/download/v1.3.1/ClawdPad_Studio_v1.3.1_Windows_Portable.zip) · [Tüm Sürümler](https://github.com/conquERROR76/clawd-ekran/releases/tag/v1.3.1) · [Güncelleme Kılavuzu](docs/GUNCELLEME-1.1.md)

- **Canlı Uçak Radarı (`SCR_RADAR` · `Ctrl+Shift+Alt+6`):** **Flightradar24** birincil + `adsb.lol / OpenSky / airplanes.live` otomatik yedekli canlı uçuş takibi. Studio’daki etkileşimli OpenStreetMap haritasından yakınlaştırıp kaydırarak bölge seç (İstanbul, Ankara, İzmir, Antalya, Trabzon dahil 23 hazır bölge). **4 hazır tema** (Flightradar24, Siyah+Sarı Bykyo, Klasik Yeşil ATC, Beyaz Minimal), özel arka plan / uçak / çubuk / halka renk seçicileri, **7 katmanlı 16 FPS dönen film radarı çubuğu** (`Kapalı`, `Yuvarlak Sınırlı`, `Tüm Ekran Etrafında`), yuvarlak daire / ızgara / çağrı işareti anahtarları ve **6 farklı CYD UI ekran düzeni** (Tam Ekran Saf Radar dahil).
- **Deprem Radarı (`SCR_QUAKE` · `Ctrl+Shift+Alt+8`):** Resmî **AFAD** birincil + **Kandilli (KOERI)** + **USGS** yedekli canlı deprem ekranı (`M ≥ 3.5` varsayılan, Studio’dan ayarlanabilir). Büyüklük renk kodlu kartlar ve dokununca derinlik/koordinat detay penceresi.
- **Kargo & Paket Takip Paneli (`SCR_CARGO` · `Ctrl+Shift+Alt+9`):** 12 kargo firması (Yurtiçi, Aras, MNG, Sürat, PTT, HepsiJet, KolayGelsin, Trendyol Express, UPS, DHL, FedEx, Genel/17TRACK). Studio’dan firma seçip takip kodu ekle; CYD ekranda **4 aşamalı görsel teslimat çubuğu** (`Hazır → Yolda → Dağıtım → Teslim`) ile izle.
- **Mini Görev Yöneticisi (`SCR_TASKS` · `Ctrl+Shift+Alt+7`):** Saf Win32 `NtQuerySystemInformation` ile ~10 ms’de çoklu prosesleri tek uygulama altında toplar; **Tepe-Baskın (Peak-Dominant)** sıralama algoritması (`max(cpu, ram) + 0.15 * min(cpu, ram)`) sayesinde `%100 CPU / %0 RAM` ile `%1 CPU / %100 RAM` tüketen uygulamalar aynı öncelikte alt alta listelenir.
- **Gelişmiş PC Durumu (`SCR_PC`):** Canlı turbo **CPU frekansı (GHz)**, **kullanılabilir RAM miktarı (`Boş: X.X GB`)** ve **toplam + boş disk alanı** (`1.8TB'da 418GB boş`) eklendi.
- **Makro Tuşlarına Fotoğraf & Hareketli GIF Desteği:** Hem Makro 1 hem Makro 2 tuşlarına PNG/JPG/WEBP/hareketli GIF yükleyip **Sadece Yazı**, **Sadece Fotoğraf/GIF** veya **Üstte Fotoğraf/GIF + Altta Yazı** görünüm modlarından birini seçebilirsin (ESP32 dinamik heap sprite motoru ile akıcı GIF oynatma).
- **Tam Yatay + Dikey (4 Yön) Bilgi Eşitliği:** Eklenen tüm yeni ekranların `240×320` dikey düzenleri yataydaki hiçbir veriyi kaybetmeden eksiksiz çalışır.

### v1.1 – v1.2 öne çıkanlar
- **4 Yönlü Dikey/Yatay Ekran & Kontrol Merkezi:** Ana ekrandan üstten açılır Kontrol Merkezi, 4 genel UI teması (`Siyah`, `Lacivert`, `Beyaz`, `Bykyo`), 4 seviyeli AI uyarı önceliği ve Ekran Kilidi (`Ctrl+Shift+Alt+4`).
- **Akıllı Resim Çerçevesi & Claude Radyo:** Klasörden fotoğraf/video oynatma ve USB üzerinden canlı yayın.
- **Profiller & Saat Dilimi:** Çoklu profil kayıt/yükleme ([Profiller kılavuzu](docs/PROFILLER.md)) ve 597 saat dilimi + DST desteği.
- **Evrensel Medya & Çoklu Sesli Asistan:** Windows SMTC + WASAPI algılama ve Handy/Wispr/Whisper çoklu asistan desteği.

## Ekranlar & Özellikler

<p align="center">
  <img src="docs/images/screens_showcase.png" alt="ClawdPad Gerçek 320x240 Ekran Vitrini" width="95%" />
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
| **Bölünmüş Sesli Fikir Kaydedici** | Üstte iki büyük **BAŞLAT** / **DURDUR** butonu, altta yerel `faster-whisper` (`CLAWDPAD_WHISPER_DIR` veya `~/.cache/clawdpad/whisper`) ile yazıya çevrilmiş sesli notların kaydırılabilir Markdown arşivi. |
| **Kişisel Google Takvim (`.ics`)** | Web kurulumundan veya Studio'dan kendi gizli `.ics` takvim URL'ini bağla; kişisel veriler yalnızca yerel bilgisayarda (`calendar_config.json`) tutulur, repo ile paylaşılmaz. |

### 3. Kurgu, Tasarım & Çift Makro İstasyonu
| Özellik | Detay |
| :--- | :--- |
| **SS, Çift Monitör & Tam Ekran Kayıt (`SCR_CAPTURE`)** | *(İsteğe bağlı Telegram botu gerektirir)* Sol tuşla orijinal kalite PNG SS → Telegram; sağ üstle Windows Tam Ekran Kaydı (`Win+Shift+R`) → **Bitir & Telegram** veya **Çöp Kutusuna Taşı**; alt orta butonla çoklu monitör seçimi (**E1 / E2 / TUM**). |
| **Çift Bağımsız Makro Ekranı (`K` & `J`)** | **Makro 1** ön plandaki `.exe` uygulamasına göre otomatik değişir; **Makro 2** ise özel **2 Sayfalı 3×2 Sistem & Ses** setiyle (Sayfa 1: Ses Çıkışı, Mik Sustur, Ekran Kilit, Parlak %60, Parlak %100, Sesi Kapat · Sayfa 2: DND, Gece Işığı, Ses -%5/+%5, Ekran Seç, Pomodoro) gelir; istenirse Studio'dan Makro 1 sayfası ödünç alınabilir (`Ctrl+Alt+Del` dahil özel sistem kısayolları desteklenir). |
| **Pomodoro & Mini Sistem Ses Mikseri (`O` & `U`)** | **Pomodoro (`O`)** `25/5` veya `50/10` odak halkası sunar; **Ses Mikseri (`U`)** dokunmatik ana ses & parlaklık çubuğu + Ses Çıkışı / Mikrofon / Odak (DND) kontrolü sağlar. |
| **Gelişmiş Arka RGB LED Stüdyosu** | Studio üzerinden **Sistem (Otomatik)**, **Sabit Özel Renk (HEX/Seçici)**, **Gökkuşağı**, **Nefes Alma**, **2700K Sıcak Lamba**, **Stüdyo D65 (6500K)**, **Siber Nabız** veya **Kapalı** modları + parlaklık (`%10–%100`) anında seçilebilir. |
| **Tamagotchi & Mini Oyunlar (`I` & `Q`)** | **Tamagotchi (`I`)**: ekrana özel **9 maskottan** dilediğini seç, besle, oyna, `+250ml SU`, uyut, sev; seviye & NVS su sayacı + olay tepkileri. **Mini Oyunlar (`Q`)**: `1/2 Zar`, `D4..D100 RPG`, `Yazı-Tura`, Studio'dan özelleştirilen `Karar Çarkı` ve `ms` `Refleks Testi`. |
| **Canlı Piyasa, Haberler & Maç Skoru (`1`, `3`, `2`)** | **Canlı Piyasa (`1`)**: Üst %60 grafikli ana kur + 5 aralık, alt split kurlar. **Haberler (`3`)**: 50/50 bölünmüş 5 ciddi Türkiye + 5 Dünya gündem başlığı (tıkla tam metin). **Maç Skoru (`2`)**: Seçilen takımın sırası, puanı, son 3/gelecek 3 & canlı yeşil saha. |
| **Özelleştirilebilir Ekran Sırası & Oda Tabelası (`S`)** | Studio'daki **Ekranlar & Kontrol** sekmesinden 31 ekranı aç/kapa & sırala; **15 Oda Tabelası** senaryosu için üstte görünecek **maskotu** Studio'dan seç. |
| **Canlı Renk, 4'lü Palet, Sabit Pano & Render → TG** | İmleç pikseli 10 Hz ekrana + RGB LED'e yansır; **`PALET`** moduyla 4 uyumlu renk kartı (**HEX/RGB/CMYK**) + dokunarak kopyalama (`SCR_COLOR`), sabit/canlı pano QR (`SCR_CLIPBOARD`) ve Render → TG. |
| **Tak-Çıkar USB + Windows Başlangıcı** | `ClawdPad_Studio.exe` açılışta arka planda (Sistem Tepsisi ikonuyla) çalışır; USB takılı değilken ~0% CPU harcar ve ekranı takar takmaz anında bağlanır. Görev Yöneticisi'nden veya tepsi ikonundan tek tıkla kapatılabilir. |

---

## Uyumlu Ekran Modelleri

| Durum | Kart / Model | Panel / Dokunmatik | Firmware Hedefi |
| :---: | :--- | :--- | :--- |
| ✅ | **ESP32-2432S028R** — Orijinal CYD (Tek **Micro-USB**) | 2.8" `320×240` **ILI9341** · XPT2046 dirençsel | `env: cyd` |
| ✅ | **ESP32-2432S028R** — Orijinal CYD (**Ters Renk** panel) | 2.8" `320×240` **ILI9341** (negatif renk) · XPT2046 | `env: cyd_inv` *(veya `BOOT` 1.5s)* |
| ✅ | **ESP32-2432S028R** — Çift USB (**Micro-USB + USB-C**) | 2.8" `320×240` **ST7789** · XPT2046 dirençsel | `env: cyd2usb` |
| ❌ | `ESP32-2432S028C` | Kapasitif dokunmatik (`CST820`) | Uyumsuz |
| ❌ | 2.4" / 3.2" / 3.5" CYD varyantları | Farklı pinout veya çözünürlük | Uyumsuz |
| ❌ | ESP32-S3 RGB paralel dokunmatik kartlar | Farklı sürücü ve mimari | Uyumsuz |

> **Kablo Notu:** Bağlantı için mutlaka **veri aktaran (data)** bir USB kablosu kullanın; yalnızca şarj eden kablolar bilgisayarda COM portu açmaz.

---

## 3D Yazdırılabilir Kasa

ClawdPad için önerilen kasa, **monsieurfux** tarafından tasarlanan [clawd-meter](https://makerworld.com/tr/models/2906020-clawd-meter#profileId-3249381) modelidir. 3D modelin ve aşağıdaki fotoğrafların kaynağı tasarımcının MakerWorld sayfasıdır.

<p align="center">
  <a href="https://makerworld.com/tr/models/2906020-clawd-meter#profileId-3249381"><img src="https://makerworld.bblmw.com/makerworld/model/US44a11ebd1653d6/design/74f0a64253c05e9e.jpg" alt="clawd-meter kasasının önden görünümü" width="48%" /></a>
  <a href="https://makerworld.com/tr/models/2906020-clawd-meter#profileId-3249381"><img src="https://makerworld.bblmw.com/makerworld/model/US44a11ebd1653d6/design/bbf1fa2bda64141a.jpg" alt="clawd-meter kasasının arka kapağı" width="48%" /></a>
</p>

**[3D modeli ve PLA baskı profilini MakerWorld’den indir ↗](https://makerworld.com/tr/models/2906020-clawd-meter#profileId-3249381)**

2,8 inç ESP32-2432S028R (CYD) için tasarlanan kasa ön çerçeve ve geçmeli arka kapaktan oluşur. Baskıdan önce kartınızdaki USB girişlerinin konumunu modelle karşılaştırın. Fotoğraflarda tasarımcının orijinal clawd-meter yazılımı görülüyor.

| Malzeme | Katman yüksekliği | Duvar sayısı | Dolgu |
| :--- | :--- | :--- | :--- |
| PLA | 0,20 mm | 2 | %15 |

Model **MakerWorld Exclusive License** kapsamındadır. Dosyalar tasarımcının MakerWorld sayfasından dağıtılır. ClawdPad’in MIT lisansı bu modeli kapsamaz.

---

## ClawdPad Studio

Kurulum gerektirmeyen özel logolu taşınabilir **`ClawdPad_Studio.exe`** (GitHub **Releases** sayfasından indirilebilir) ve dahili yerel web paneli (`http://127.0.0.1:8765`):

<p align="center">
  <img src="docs/images/studio_preview.png" alt="ClawdPad Studio — Makro Stüdyosu (Gerçek Uygulama Ekranı)" width="94%" />
</p>

<p align="center">
  <img src="docs/images/studio_signs.png" alt="ClawdPad Studio — Oda Tabelaları ve Arka RGB LED Stüdyosu" width="94%" />
</p>

- `2×2`, `3×2`, `3×3`, `4×2`, `4×3` esnek makro ızgara düzenleyici ve `12` adede kadar uygulama profili
- Canlı `320×240` CYD donanım önizleme ekranı ve üst barda **`☕ Buy Me a Coffee`** destek bağlantısı
- Tek tıkla tuş kombinasyonu kaydedici, `7` buton rengi ve JSON ayar dışa/içe aktarma
- İnternet veya harici bulut bağımlılığı olmadan tamamen yerelde çalışır

---

## İsteğe Bağlı Telegram Botu Kurulumu

<p align="center">
  <img src="docs/images/studio_telegram_setup.png" alt="ClawdPad Studio — Telegram Botu Kurulum Sihirbazı" width="92%" />
</p>

- ClawdPad ilk açılışta Telegram botu kurulu değilse **"Telegram Botu Kurulsun mu?"** sihirbazını açar.
- **Botu kurmak istersen:** [`@BotFather`](https://t.me/BotFather) → `/newbot` → API Token'ı yapıştır → bota `/start` yaz → otomatik hesap onayı ve test mesajıyla ~1 dakikada hazır! Token yalnızca kendi bilgisayarındaki `telegram_config.json` dosyasında saklanır (`.gitignore`'dadır).
- **Kurmak istemezsen:** Sihirbaz nazikçe bir kez daha onay ister; onaylarsan Telegram gerektiren **Ekran Görüntüsü & Kayıt (`capture`)** ve **Telegram Export Geçmişi (`exports`)** ekranlarının tiki otomatik olarak kaldırılır ki gereksiz yere görmeyesin. İstediğin zaman **Kurulum** sekmesinden sonradan ekleyebilirsin.

---

## Sistem Mimarisi

```mermaid
flowchart LR
    subgraph PC["Windows PC · ClawdPad Köprüsü (Python 3.12 · ctypes/WinRT)"]
        A["SMTC + LRCLIB<br/>Medya & Senkron Sözler"]
        B["WASAPI + Macro GIF<br/>15 Hz Ritim & Sprite Akışı"]
        C["Telemetri + Görev Yön.<br/>CPU GHz/RAM/Disk/Peak Load"]
        D["Uçak / Deprem / Kargo<br/>FR24 · AFAD · 12 Kargo"]
        S["ClawdPad Studio<br/>http://127.0.0.1:8765"]
    end

    X["460800 baud USB Serial<br/>(veya İsteğe Bağlı Wi-Fi HTTP)"]

    subgraph CYD["ESP32-2432S028R · CYD 2.8 inç"]
        LCD["320×240 / 240×320 TFT<br/>35 Ekran · 4 Yön · 0 Kaydırma"]
        LED["Arka RGB LED<br/>Durum / Uyarı / Müzik Ritim"]
        TCH["Dirençsel Dokunmatik<br/>(Yalnızca Bas / Basılı Tut)"]
    end

    A --> X
    B --> X
    C --> X
    D --> X
    S <--> X
    X <--> LCD
    X --> LED
    TCH --> X
```

---

## 39 Çakışmasız Global Kısayol

Tüm kısayollar **`Ctrl + Shift + Alt + ...`** kombinasyonuyla çalışır; Windows, Premiere Pro, After Effects ve tarayıcı kısayollarıyla çakışmaz. Donanım (`BOOT`), dokunmatik ve Windows/Makro (`Ctrl+Alt+Del` dahil) tam listesi: [docs/KISAYOLLAR.md](docs/KISAYOLLAR.md).

| Kategori | Kısayol | İşlev |
| :--- | :--- | :--- |
| **Gezinme** | `Ctrl + Shift + Alt + Sağ / Sol Ok` | Sonraki / Önceki sayfaya anında geçiş |
| **Gezinme** | `Ctrl + Shift + Alt + Yukarı / Aşağı Ok` | Alt sayfa / liste / şarkı sözü / tabela kaydırma |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + D` | **Ana Ekran 2** (Analog + Saniyeli Dijital Saat, Takvim, Hava/Yağmur, 6'lı Kota) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 1` | **Canlı Piyasa** (Üst %60 Grafik + 5 Zaman Aralığı / Alt %40 Kurlar) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 3` | **Güncel Haberler** (Sol: 5 Türkiye Gündemi · Sağ: 5 Dünya Gündemi) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 2` | **Maç Skoru Bantı** (Lig Sırası, Son 3/Gelecek 3 & Canlı Yeşil Saha) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 6` | **Canlı Uçak Radarı** (Seçili Bölge, 6 UI Modu, Özel Renk & Dönen Çubuk) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 8` | **Deprem Radarı** (AFAD / Kandilli / USGS `M ≥ 3.5` Canlı Liste) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 9` | **Kargo & Paket Takip** (12 Firma, 4 Aşamalı Görsel Teslimat Çubuğu) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + P` | **PC Durumu** (CPU Adı + GHz, GPU % & °C, VRAM, RAM + Boş GB, Ağ, Toplam+Boş Disk) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + 7` | **Mini Görev Yöneticisi** (Peak-Dominant En Yüksek CPU/RAM Uygulamaları) |
| **Görünüm & Kilit** | `Ctrl + Shift + Alt + 4 / 5` | **Ekran Kilidi (Pin)** · **4 Yön Ekran Çevirme** (Yatay / Dikey / Ters) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + G` | **Antigravity 4'lü Kota** (Gemini & Claude/GPT 5s + 7g) |
| **Ana & Bilgi** | `Ctrl + Shift + Alt + A` | **Ajanda** (Google Takvim yaklaşan etkinlikler) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + Y` | **Yakala & Kayıt** *(Telegram opsiyonel)* (SS → TG + Tam Ekran Video Kaydı → TG / Çöp) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + X` | **Anlık Orijinal Kalite SS → Telegram** *(Telegram opsiyonel)* |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + R` | **Canlı Renk Seçici & 4'lü Palet** (`HEX / RGB / CMYK / HSL` + RGB LED) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + B` | **Canlı Pano, Sabit Kalıplar & QR Kod** (Üstte sabit kalıplar + onaylı QR) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + N` | **Son İndirilenler** (Klasörde Aç & Telegram'a At) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + Z` | **Çalışma Sahneleri** (`Kurgu / Tasarım / Odak / Gece` tek dokunuş) |
| **Yakalama & Araçlar** | `Ctrl + Shift + Alt + E` | **Telegram Export Geçmişi** *(Telegram opsiyonel)* (Tek dokunuşla tekrar gönder) |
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
1. [Releases (v1.3.1)](https://github.com/conquERROR76/clawd-ekran/releases/tag/v1.3.1) sayfasından **`ClawdPad_Studio_v1.3.1_Windows_Portable.zip`** dosyasını indirip bir klasöre çıkarın.
2. Paketteki [güncelleme kılavuzuna](docs/GUNCELLEME-1.1.md) göre kartınıza uygun firmware’i yükleyin. ESP32 CYD kartını veri aktaran Type-C / Micro-USB kablosuyla bilgisayara bağlayın.
3. **`ClawdPad_Studio.exe`** dosyasını çalıştırın; COM portu (`CH340`/`CP210x`) otomatik algılanır, Studio paneli `http://127.0.0.1:8765` adresinde açılır ve Telegram kurulum sihirbazı ilk açılışta size sorar.

### Seçenek 2 — Kaynak Koddan Çalıştırma & Firmware Yükleme
```powershell
# 1. Firmware derleme (PlatformIO — env: cyd / cyd_inv / cyd2usb)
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

## Destek Ol

ClawdPad tamamen ücretsiz ve açık kaynaklıdır. İşine yaradıysa ve geliştirmeye destek olmak istersen bir kahve ısmarlayabilirsin ☕

<p align="center">
  <a href="https://buymeacoffee.com/bykyo">
    <img src="https://img.shields.io/badge/Buy%20Me%20a%20Coffee-buymeacoffee.com%2Fbykyo-FFDD00?style=for-the-badge&logo=buy-me-a-coffee&logoColor=black" alt="Buy Me a Coffee" />
  </a>
</p>

## Lisans

- **MIT Lisansı** — [LICENSE](LICENSE)
