# Clawd Ekran

ESP32-2432S028R ("Cheap Yellow Display" / CYD) için geliştirilmiş **Clawd Masaüstü Ekranı**.
[Emiryz-162/clawd-desk](https://github.com/Emiryz-162/clawd-desk) (MIT lisansı) temel alınarak sıfırdan genişletilmiştir.

## Yeni Özellikler

- **3D Dönen Plak Müzik Çalar (`SCR_MUSIC`):**
  - Windows SMTC üzerinden Spotify (veya aktif medya oynatıcı) şarkı adı, sanatçı, süre ve **gerçek albüm kapağını** (80×80 RGB565) çeker.
  - 3D açılı dönen plak, oluk parlaması, hareketli pikap kolu ve canlı ekolayzer çubuklarıyla çizer.
  - Wi-Fi (`POST /art`) veya USB Seri (`ART:<base64>`) üzerinden çalışır.
- **Klavyeden Sayfa Değiştirme (Global Kısayollar):**
  - Dokunmatik ekrana dokunmadan anında geçiş:
    - `Ctrl + Alt + Sağ Ok` → Sonraki sayfa
    - `Ctrl + Alt + Sol Ok` → Önceki sayfa
    - `Ctrl + Alt + M` → Doğrudan 3D Plak Müzik Çalar'a geç / geri dön
    - `Ctrl + Alt + F` → Clawd Yüz Modu
- **3'lü Yapay Zeka Kota Ekranı:**
  - **Claude Code:** 5 saatlik + haftalık kullanım (otomatik, salt-okunur OAuth sorgusu).
  - **Antigravity:** 5 saatlik + haftalık kartı (`bridge/limits_manual.json` destekli).
  - **ChatGPT / Codex:** `~/.codex/sessions` günlüklerinden otomatik (yoksa `limits_manual.json`).
- **Mevcut Clawd Kurulumuyla %100 Uyumlu:**
  - `C:\isler\clawd\durum\*.json` klasörünü doğrudan okur; Claude Code hook'larına veya `.credentials.json` dosyasına yazmaz.

## Hızlı Başlangıç

### 1. Firmware Derleme & Yükleme (PlatformIO)
```powershell
# Çift USB'li (micro-USB + Type-C) CYD kart için:
pio run -d firmware -e cyd2usb -t upload

# Tek micro-USB'li klasik CYD kart için:
pio run -d firmware -e cyd -t upload
```

### 2. PC Köprüsünü Başlatma
```powershell
# Wi-Fi üzerinden (varsayılan clawd-desk.local veya IP):
python bridge/clawd_ekran_bridge.py --host clawd-desk.local

# USB Seri üzerinden (örn. COM5):
python bridge/clawd_ekran_bridge.py --port COM5

# Tek seferlik canlı veri testi:
python bridge/clawd_ekran_bridge.py --test-once
```

## Lisans
MIT — [LICENSE](LICENSE)
