# ClawdPad

ESP32-2432S028R ("Cheap Yellow Display" / CYD) için geliştirilmiş kapsamlı **ClawdPad Masaüstü Akıllı Ekranı ve Makro İstasyonu**.
[Emiryz-162/clawd-desk](https://github.com/Emiryz-162/clawd-desk) (MIT lisansı) temel alınarak sıfırdan genişletilmiştir.

## Öne Çıkan Özellikler

- **ClawdPad Studio (`ClawdPad_Studio.exe` / `http://127.0.0.1:8765`):**
  - Kurulum gerektirmeyen özel logolu portable `.exe` (GitHub **Releases** bölümünde) ve çevrimdışı yerel web kontrol paneli.
  - Çoklu makro sayfaları (12 sayfaya kadar): **Premiere Pro, After Effects, DaVinci Resolve, Photoshop, Illustrator, CapCut ve Genel & Medya** varsayılan profilleriyle hazır gelir.
  - **`2×2`, `3×2`, `3×3`, `4×2`, `4×3`** özelleştirilebilir ızgara, `.exe` adına göre otomatik geçiş, tuş kaydedici, 7 renk, canlı `320×240` önizleme, JSON içe/dışa aktar.
- **Bölünmüş Sesli Fikir Ekranı (`SCR_VOICE`, `Ctrl+Shift+Alt+V`):** Üstte iki büyük buton (**BAŞLAT** / **DURDUR**), altta daha önce yerel Whisper (`C:\AI_Modelleri`) ile kaydedilmiş sesli notların kaydırılabilir listesi (`Sesli-Notlar`).
- **3D Dönen Plak + Canlı Şarkı Sözleri (`SCR_MUSIC`, `Ctrl+Shift+Alt+M`):**
  - Windows SMTC üzerinden kapak (80×80 RGB565), aktif oynatıcı (`Spotify`, `YouTube`, `Netflix`, `Twitch`, vb.), yalnızca bu ekrandayken şarkıya göre **ritim tutan arka RGB LED**, ve sağ alttaki **`[Sözler]`** tuşuyla senkron şarkı sözleri (LRCLIB).
- **Tam Ekran Yüz Modu & Tema Menüsü (`SCR_FACE` / `SCR_FACE_MENU`, `Ctrl+Shift+Alt+F`):**
  - **6 Tam Ekran Tema:** Klasik Clawd *(medyaya özel ifadeler: Spotify kulaklığı, YouTube ekranı, Netflix 3D gözlüğü, Twitch mikrofonu)* + Neko-chan + Hoshino + Akane + Retro B-MO + Cyber Visor.
- **Antigravity 4'lü Otomatik Kota (`SCR_ANTIGRAVITY`, `Ctrl+Shift+Alt+G`):** `agy usage --json` üzerinden otomatik senkron.
- **Detaylı PC Durumu (`SCR_PC`, `Ctrl+Shift+Alt+P`):** CPU `%` & `°C`, GPU `%` & `°C`, VRAM, RAM, anlık İnternet **Download / Upload**, Disk `C:` ve mikrofon `ON AIR` rozeti.
- **Telegram Export Geçmişi (`SCR_EXPORTS`, `Ctrl+Shift+Alt+E`):** Tek dokunuşla Telegram'a yeniden gönderme + sol oklarla listeyi kaydırma.
- **Canlı Windows Pano (`SCR_CLIPBOARD`, `Ctrl+Shift+Alt+B`):** Son pano öğelerini (HEX renk kutusuyla) görüp tek dokunuşla yapıştırma.
- **Günlük Otomatik Google Takvim (`SCR_AGENDA`), Kurgu Kronometresi (`SCR_TIMER`), Kurgu Bitrate Hesaplayıcı (`SCR_CALC`), Tek Tık Orijinal Kalite SS → Telegram (`Ctrl+Shift+Alt+X`), 10 Oda Tabelası (`SCR_SIGN`), Export Pre-Flight (`SCR_CHECKLIST`) ve Render Nöbetçisi (`SCR_RENDER`).**

## Global Klavye Kısayolları (`Ctrl + Shift + Alt + ...`)

| Kısayol | İşlev |
| :--- | :--- |
| `Sağ` / `Sol Ok` | Sayfalar arası geçiş |
| `Yukarı` / `Aşağı Ok` | Alt sayfa değiştir / listeyi kaydır (Makro seti, Export, Pano, Sesli Not, Sözler, Tabela, Tema) |
| `P` | PC Durumu |
| `T` | Otomatik Proje Kurgu Kronometresi |
| `H` | Kurgu Matematik / Bitrate Hesaplayıcı |
| `X` | Tek Tık Orijinal Kalite Ekran Görüntüsü → Telegram |
| `G` | Antigravity 4'lü Kota |
| `V` | Sesli Fikirler (Başlat / Durdur / Liste) |
| `E` | Telegram Export Geçmişi |
| `B` | Canlı Windows Pano |
| `A` | Google Takvim Ajanda |
| `M` | 3D Plak & Şarkı Sözleri |
| `K` | Makro Pedi |
| `C` | Export Pre-Flight |
| `S` | Oda Tabelası (10 varyasyon) |
| `F` | Tam Ekran Yüz Modu |
| `L` | Arka RGB LED Modu |
| `W` | Saf USB ↔ Wi-Fi Modu |

## Lisans
MIT — [LICENSE](LICENSE)
