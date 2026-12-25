# ClawdPad · USB güncellemesi

Studio ve kart yazılımını birlikte güncelleyin. Çift USB girişli ST7789 kartlarda her iki soket için de `cyd2usb` kullanın. Veri kablosunu tek sokete takın. Studio seri portu otomatik bulur. Tek girişli ILI9341 için `cyd`, renkleri ters olan ILI9341 için `cyd_inv` seçin.

## v1.1 kurulumu

1. ZIP dosyasını yeni bir klasöre çıkarın. Eski Studio’yu sistem tepsisinden kapatın. Ayarlarınızı korumak için önce eski klasörünüzün bir yedeğini alın. Eski kurulumdaki `config_user.json` dosyasını yeni `ClawdPad_Studio` klasörüne kopyalayabilirsiniz.
2. Kartı USB ile bağlayın. Aygıt Yöneticisi’nden COM numarasını öğrenin. Aşağıdaki örnek, mevcut ClawdPad v1 bölüm düzenini kullanan çift girişli kart içindir. ZIP’in açıldığı klasörde PowerShell’i açın. COM numarasını ve kart tipini kendi cihazınıza göre değiştirin.
3. Python ve esptool 4 kuruluysa aşağıdaki komutları sırayla çalıştırın. Otomatik bağlantı kurulamazsa BOOT’a basılı tutarken RESET’e basıp bırakın. İki saniye sonra BOOT’u bırakın ve tekrar deneyin. Yedekleme başarılı olmadan yazma adımına geçmeyin.

```powershell
python -m pip install "esptool>=4.9,<5"
python -m esptool --chip esp32 --port COM9 --baud 460800 --before no_reset --after no_reset read_flash 0 ALL clawdpad-yedek.bin
python -m esptool --chip esp32 --port COM9 --baud 460800 --before no_reset write_flash 0x10000 firmware\cyd2usb\firmware.bin
```

4. İlk kez kurulum yapıyorsanız depodaki README’nin kaynak kod ve firmware bölümündeki tam kurulum adımlarını izleyin. Yükleme tamamlanınca `ClawdPad_Studio.exe` dosyasını çalıştırın.

## İlk açılış

Sesli fikirler için yazılabilir bir yerel klasör seçin. Studio’daki **Kurulum, Takvim & Hava** sekmesinden sonradan değiştirebilirsiniz. Cihazdaki klasör düğmesi seçilen konumu Windows Gezgini’nde açar.

**Gemini** için [Handy](https://handy.computer/) kurun. Türkçe için Whisper Large v3 Turbo seçin. Modeli ilk kullanımdan önce Handy’de deneyin. Ctrl+V ile yapıştırmayı açın ve otomatik göndermeyi kapatın. Chrome’un varsayılan profilinde Gemini’ye giriş yapın. İlk dokunuş Gemini’yi yeni sekmede açıp Handy’yi tetikler. Gemini metin alanını odakta tutun. İkinci dokunuş dikteyi bitirir. Handy metni odaktaki alana yapıştırır. İşlem tamamlanana kadar sekmeyi değiştirmeyin.

## USB ekranları

- **Pikap** ekranında alta eklenen iki tuş önceki ve sonraki parçaya geçer. Plak oynatmayı duraklatır veya sürdürür.
- **Claude Radyo** sekmesi açıkken canlı görüntü sessiz aktarılır. Ortasına dokununca yayın tarayıcıda açılır.
- **Resim Çerçevesi** için Studio üst çubuğundan klasör, uzantı, süre, geçiş, kadraj ve sıralamayı seçin. Ortaya dokunarak sonraki dosyaya, yan kenarlardan diğer sayfalara geçin. Dosyalar yerel olarak işlenir.
- Video için [FFmpeg](https://ffmpeg.org/download.html), canlı görüntü için ayrıca [yt-dlp](https://github.com/yt-dlp/yt-dlp/releases) komutlarının Windows PATH içinde olması gerekir. Kurulumdan sonra Studio’yu yeniden başlatın. USB aktarımı 320 × 240 çözünürlükte en fazla 4 kare/sn hızındadır. Görüntü karmaşıklığına ve bağlantıya göre hız düşebilir.
- **Hava Durumu** birinci şehri ana ekrandan alır. Kurulum sekmesinde ikinci şehri seçip arayın. Open-Meteo verileri yaklaşık 15 dakikada bir yenilenir.
- RGB yeni kurulumda kapalıdır. USB bağlantısında kartın Wi-Fi radyosu kapanır. Studio’dan Wi-Fi modunu elle açabilirsiniz.
- **Ekran kaydı** Windows’un Başlat düğmesinden sonra yaklaşık 4,5 saniye hazırlık gösterir. Bu süre makineye ve Windows sürümüne göre değişebilir.
- **Profiller** penceresinden ekran düzenini, hava durumu şehirlerini, saat dilimini, resim çerçevesi klasörünü, takımı ve özel/gizli oda tabelalarını kaydedip yükleyebilirsiniz ([PROFILLER.md](PROFILLER.md)).
- **Saat dilimi ve yaz saati** Studio → **Kurulum, Takvim & Hava** sekmesinden ayarlanır. Varsayılan Türkiye (`UTC+3`) ve yaz saati kapalıdır.
- **Evrensel medya algılama** Windows SMTC’deki tüm oturumları ve aktif ses çıkışı veren uygulamaları (WASAPI) birlikte izler; Spotify, YouTube, iTunes, Apple Music, VLC, Foobar2000 ve PotPlayer gibi oynatıcıları destekler.
- Telegram kurulum penceresindeki **Mevcut botu kontrol et ve onayla** düğmesi bilgisayarınızda zaten kayıtlı olan Telegram botunu tekrar token girmeden doğrular.
