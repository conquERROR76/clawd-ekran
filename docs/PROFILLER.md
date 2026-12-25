# ClawdPad Studio profilleri

Studio üst çubuğundaki **Profiller** düğmesi ile farklı masa düzenlerini aynı bilgisayarda saklayabilirsiniz.

1. **Ekranlar & Kontrol** bölümünden görünecek sayfaları ve sıralarını seçin. Şehir, takım, klasör ve makro tercihlerinizi düzenleyin. Kendi kaydet düğmesi olan pencerelerde değişiklikleri kaydedin.
2. **Oda Tabelaları & LED** altında kullanmayacağınız tabelaları kapatın. Başlık ve alt metin girerek sekiz adede kadar özel tabela ekleyebilirsiniz. Cihazda ortadaki alana dokunduğunuzda yalnızca açık tabelalar arasında geçiş yapılır. ON AIR kapalıysa mikrofon açıldığında otomatik tabela gösterilmez.
3. **Profiller** penceresinde bir ad yazın. Yüklenecek ekranı ve seçili tabelayı kontrol edin. **Yeni profil kaydet** ile mevcut düzenin bağımsız bir kopyasını oluşturun. Cihazdan açık ekran bilgisi alınamazsa ekrandaki listeden seçim yapabilirsiniz.
4. Kayıt kartında **Yükle** ile düzeni uygulayın. **Mevcut ayarlarla güncelle** seçilen kaydın üzerine yazar. Bir profil yüklendikten sonra yaptığınız değişiklikler kayıtlı profili kendiliğinden değiştirmez.
5. **Yüklemeden önceki ayarlar** kartında **Geri dön** ile son yüklemeden önce Studio’ya kaydedilmiş ayarlara dönebilirsiniz. Kaydedilmemiş form değişiklikleri bu kopyaya dahil olmaz.

## Neler saklanır?

- Açılış ekranı, açık ve kapalı ekranlar, sıralama, dil, yüz teması ve LED ayarları
- Ana şehir ve ikinci şehir, takım ve lig, piyasa tercihleri
- Çerçeve klasörü, dosya türleri, süre, geçiş, kadraj, karıştırma ve alt klasör seçenekleri
- Sesli fikir klasörü ve ekran kaydında kullanılacak monitör
- Seçilen tabela, maskot, kapalı tabelalar ve kullanıcının yazdığı özel metinler
- Makro sayfaları, otomatik geçiş, sabit pano metinleri, kontrol listesi ve çark seçenekleri

## Taşıma ve gizlilik

Kayıtlar Windows uygulamasının yanında `clawdpad_profiles.json` dosyasında tutulur. **Dışa aktar** yalnızca seçilen profili JSON dosyasına yazar. **Dosyadan içe aktar** dosyayı yeni bir adla kaydeder. Uygulamak için ayrıca **Yükle** seçilir. Eski Studio ayar JSON dosyaları da içe aktarılabilir.

Dosyalar makro komutları, yazılar ve yerel klasör yolları içerebilir. Yalnızca güvendiğiniz profilleri yükleyin. Telegram kimlik bilgileri, takvim bağlantıları ve medya dosyaları taşınmaz. Başka bir bilgisayarda klasör yollarını ve monitör seçimini kontrol edin.

Özel tabelalar ve açık ekranın otomatik algılanması, profil desteği olan kart yazılımını gerektirir. Önceki kart yazılımında Studio’dan ekran seçerek profil kullanabilirsiniz.