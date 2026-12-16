# Clawd Ekran

ESP32-2432S028R ("Cheap Yellow Display" / CYD) için geliştirilmiş **Clawd Masaüstü Süper Ekranı**.
[Emiryz-162/clawd-desk](https://github.com/Emiryz-162/clawd-desk) (MIT lisansı) temel alınarak sıfırdan genişletilmiştir.

## Öne Çıkan Özellikler

- **Clawd Ekran Studio (`ClawdEkran_Studio.bat` / `http://127.0.0.1:8765`):**
  - Hiçbir ek paket gerektirmeyen yerel web kontrol paneli (saf Python stdlib).
  - Çoklu makro sayfaları (8 sayfaya kadar) ekleme/silme, **`2×2`, `3×2`, `3×3`, `4×2`, `4×3`** ızgara seçimi, aktif uygulamaya (`.exe`) otomatik geçiş, etkileşimli tuş kaydedici, renk seçici ve tek tıkla ekrana gönderme.
  - Antigravity 4'lü kota değerlerini (`Gemini Haftalık / 5 Saat` + `Claude & GPT Haftalık / 5 Saat`) düzenleyip anında canlı geri sayımla ekrana yansıtma.
  - 10 oda tabelasına ve 7 arka RGB LED moduna tek tıkla geçiş.
- **Detaylı PC Durumu (`SCR_PC`):** CPU `%` & `°C`, GPU `%` & `°C`, VRAM, RAM, anlık İnternet **Download / Upload** hızı, Disk `C:` ve mikrofon `ON AIR` göstergesi.
- **Antigravity 4'lü Kota Sayfası (`SCR_ANTIGRAVITY`):** Gemini ve Claude & GPT için haftalık + 5 saatlik dairesel kalan kota halkaları.
- **3D Dönen Plak Müzik Çalar (`SCR_MUSIC`):** Aktif medya oynatıcı (Spotify, Chrome vb.) + 80×80 RGB565 kapak + plağa tek dokunuşla Oynat/Duraklat.
- **Yurt Odası Tabelaları (10 Varyasyon):** `DERİN ODAK`, `RENDER ALIYOR`, `ON AIR` (otomatik mikrofon), `MÜSAİT`, `TOPLANTIDA`, `KAHVE MOLASI`, `UYUYOR`, `OYUN MODU`, `YEMEKTE`, `ACİL TESLİM`.
- **Render Guard, Export Pre-Flight, Google Takvim Ajanda & AI Onay Ekranı:** Tam ClawdDesk oturum uyumu + kaydırmasız tek dokunuş arayüz + arka 6500K D65 bias light.

## Global Klavye Kısayolları (`Ctrl + Shift + Alt + ...`)

| Kısayol | İşlev |
| :--- | :--- |
| `Sağ` / `Sol Ok` | Sayfalar arası geçiş |
| `P` | PC Durumu |
| `G` | Antigravity 4'lü Kota |
| `A` | Google Takvim Ajanda |
| `M` | 3D Dönen Plak Müzik Çalar |
| `K` | Makro Pedi |
| `C` | Export Pre-Flight Listesi |
| `S` | Oda Tabelası (10 varyasyon) |
| `F` | Tam Ekran Clawd Yüz Modu |
| `L` | Arka RGB LED Modu |
| `W` | Saf USB ↔ Wi-Fi Modu |

## Hızlı Başlangıç

```powershell
# 1. Gereksinim (yalnızca pyserial + winsdk gerektirir; Studio dahil geri kalanı stdlib):
pip install pyserial

# 2. Çift USB'li CYD kartına firmware derleme & yükleme:
python -m platformio run -d firmware -e cyd2usb -t upload

# 3. Köprüyü ve Studio'yu başlatma:
python bridge/kopru.py --auto --open-studio
# veya doğrudan Windows'ta: ClawdEkran_Studio.bat
```

## Lisans
MIT — [LICENSE](LICENSE)
