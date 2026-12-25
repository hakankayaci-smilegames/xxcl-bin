# XXCL geliştirme durumu

## 25 Aralık 2026

### Ses kalitesi ve başlatıcı

- SDL artık sesi ekran çiziminden bağımsız alıyor. Hız değişiminde ara değer hesaplanıyor. İki kanalın tepe değeri birlikte sınırlanıyor. Tampon boşalırken ve yeniden başlarken 5 ms geçiş uygulanıyor. Varsayılan tampon 96 ms, ses seviyesi %80.
- Başlatıcıda oyun başına **Gelişmiş ayarlar** ve canlı günlük, FPS, çizim, ses tamponu ve tepe grafikleri var. [Kullanım](docs/README.tr.md#başlatıcı-ve-sürüm).
- *Sega GT 2002* ile `1.0.0+gd1f9dad2bf.dev.12873eb4` sürümünde sanal SDL aygıtları ve geçici diskle 96 saniyelik Start ve Aşağı tekrarında 2 tampon boşalması ve 0 atılan blok kaydedildi. İlk sıfırdan farklı çıkış yaklaşık 22. saniyede görüldü. Test süre sınırında sona erdi. Tuş tekrarı olmadan başlatıcıda 62. saniyede 2 boşalma ve 0 atılan blok görüldü. Bu ikinci test yarıda kesildi.
- Açılış logolarındaki sessizlik ve bildirilen sert cızırtının kesin nedeni açık. Fiziksel çıkışta yeni sürüm dinlenmedi. Sonraki adımlar [oturum devrinde](SESSION_HANDOFF.md#next-checks).

### Deneysel ses çıkışı

- Oyun başlarken SDL üzerinden 48 kHz stereo çıkış varsayılan olarak açılır. `XXCL_VP_AUDIO=0` ile kapatılabilir. PCM16 ve Xbox ADPCM tamponları için kanal seçme, kilitleme, başlatma, duraklatma, döngü, hız, seviye, durdurma ve ilk tamamlanma bildirimi eklendi. [Kullanım](docs/README.tr.md#deneysel-ses) ve [mimari](PROJECT_ARCHITECTURE.md#audio-and-mmio).
- RelWithDebInfo ile 22/22 test geçti. Yeni testler yapay örneklerle stereo sırasını, ses düzeyini, geçersiz bellek ve ADPCM verilerini, kuyruk sınırını ve ses aygıtı olmadan çalışmayı da kapsıyor.
- *Sega GT 2002* ile `1.0.0+gd1f9dad2bf.dev.db60b890` sürümünde sanal SDL ses aygıtı sıfırdan farklı veri aldı. Girişte 68–70 numaralı PCM kanalları, Start sonrasında 85 ve 71 numaralı ADPCM kanalları çalıştı. 70. saniyedeki Aşağı girdisinden hemen sonra 72 numaralı ADPCM kanalı açıldı. İlk kaynak bloğunun tepe değeri 1481, son örnek konumu 23.679. 100 saniyelik zaman sınırında 28.476 çizim ve 2.142 tampon değişimi kaydedildi (çıkış 124). Aynı Start dizisiyle Aşağı girdisi olmadan yapılan 85 saniyelik denemede mod menüsü görüldü ve 72 numaralı kanal açılmadı.
- Aşağı tuşlu ikinci denemede 1.739 ve 1.864 numaralı kareler seçimin **SEGA GT 2002** üzerinden **Quick Battle** üzerine geçtiğini gösterdi. Kanal 72 aynı tepe değeri ve son konumla tekrar çalıştı. Bu değerler ses düzeyi uygulanmadan önceki kaynağa aittir.
- `1.0.0+gd1f9dad2bf.dev.538b22be` sürümünde PyQt6 başlatıcısı ile geçici diskte ses değişkeni olmadan PipeWire üzerinden analog stereo çıkışa bağlantı ve oyun akışında sıfırdan farklı sinyal doğrulandı. Tuş tekrarı ve izleme seçenekleri kapalıyken 39 saniyelik normal açılışta 98.304 örnekte ölçülen tepe değeri 2.603 oldu. Test 1.745 tampon değişiminin ardından kontrollü kapandı. Start tekrarında `DSOUND` hatası yine görüldü. Ayrı bir açılışta `EIP=0x001AFFEE` konumunda sıfır adresine erişim hatası görüldü. Nedeni açık.
- Fiziksel hoparlör, algılanan ses düzeyi ve zamanlama doğrulanmadı. Efektler, akış tamponları ve ses tamamlanma kesmeleri eksik. Başlangıç sürümünde ve PCM denemesinde Start ile önceki DSOUND çökmesi tekrarlandı. Sonraki koşunun bu noktayı geçmesi sorunun çözüldüğünü göstermiyor.

### Önceki oturum

- *Sega GT 2002* ana menüsünde gezinme yeniden doğrulandı. Kullanıcı bir moda girerken çökme bildirdi. Son kayıtta 27.146 çizim ve 2.510 tampon değişimi var. Kapanış anında `GET=PUT=0486D188`, `STATUS=00000010`. `PENDING=5804` geçmişte GET ve PUT farklıyken gözlenen değişikliklerin toplamıdır. `[VIDEO] Pencere kapatildi.` satırını SDL kapanış yordamı yazıyor. Kesitte hata sinyali veya engellenmiş GPU komutu görünmüyor. Çökmenin nedeni açık.
- Önceki ayrı denemelerde başlatıcıyla OpenGL, doğrudan yazılım ve ekransız çalıştırma sırasında `DSOUND` içinde `SIGSEGV` görüldü (`EIP=0x001662DE`, erişim adresi `0x12`). Son menü sorununun aynı hatadan kaynaklandığı doğrulanmadı.
- Wayland üzerinde hem `--renderer accelerated` (OpenGL) hem de `--renderer software` ile kare üretildi. Başlatıcı **SDL çizicisi** seçimini oyun başına saklıyor. Varsayılan `auto`. RelWithDebInfo ile 20/20 test geçti. Yeni kontroller çizici seçimini, geçersiz seçeneklerin reddini ve başlatıcının seçimi kaydedip oyuna iletmesini kapsıyor.
- Önceki kayıtta GP DSP 330.172 komut sonrasında `PC=0x174` konumundaydı. Deneysel ses çıkışı öncesindeki bu koşuda ses kanalları işlenmiyordu.

### Başlatıcı ve görüntü

- `./xxcl` ile oyun listesi, başlatma seçenekleri ve sürüm kodu açılır. Pencere başlığı oyun adını ve sürümü gösterir. F1 ve F2 kısayolları korunur. [Başlatıcı kılavuzu](docs/README.tr.md#başlatıcı-ve-sürüm) ayarları açıklar.
- Başlatıcı testi üretilen Night Watch XBE’siyle listeyi yeniden açmayı, oyun başlatmayı ve geçici HDD temizliğini doğruladı.
- NV2A çiziminde SSE2, dört satırlık DXT çözme ve toplamsal alfa karışımı kullanılıyor. SDL hızlandırılmış sunumu destekliyor. Save/Load geçişindeki önceki çizim engeli aşıldı. Düşük kare hızında kısa tuş vuruşları hâlâ kaçabiliyor. İndeksli 3B çizim ve ses sorunları açık.

## 22 Aralık 2026

- *Sega GT 2002* PAL sürümünde USB0 üzerinden sanal XID kumandası tanındı. SDL klavye olaylarıyla Enter, **NEW GAME** ve mod menüsüne ulaştırdı. Aşağı okla Quick Battle, Chronicle Mode, Time Attack, Replay Studio ve Save/Load seçenekleri görüntülendi. Fiziksel kumanda denenmedi.
- `./xxcl --controls` veya F2 ile 24 tuş düzenlenebilir. Ayrıntılar [kullanım kılavuzunda](README.md#keyboard-and-controller).
- RelWithDebInfo ile 17/17 CTest hedefi geçti. Üretilen 105 içe aktarmalı XBE, istenen 37 simgeyi de çözüyor ve iş parçacığından kapanış çağrısına ulaşıyor. Gerçek oyun dosyasında hâlâ 121 simgenin 23 tanesi eksik. [Çatal incelemesi](docs/FORK_REVIEW.md) kapsamı açıklıyor.
- Küçük metinlerde eksik pikseller var. Save/Load sonrasında kaynak alfa ve hedef ONE karışımı kullanan şerit çizimi `SET_BEGIN_END` komutunda durdu. Bir başka koşuda mod seçiminden sonra `ARRAY_ELEMENT16` komutunda durdu. Yarış ve duyulabilir ses doğrulanmadı.

## 18 Aralık 2026

İlk gerçek oyun görüntüsüne ulaşıldı. *Sega GT 2002* Avrupa sürümü, çıkarılmış DVD dizini ve boş geçici HDD ile başlatıldı. SEGA, WOW Entertainment, Sofdec/ADX ekranları, hareketli giriş videosu ve **PRESS START BUTTON** başlık ekranı görüldü. Oyun video dosyasını kendi okuyor ve çözüyor. XXCL oyunun GPU komutlarını yürütüyor.

Üç bağımsız koşuda başlık ekranı 7.250, 7.370 ve 7.401 numaralı tampon değişimlerinde SDL'den geri okundu. Bunlar 640 × 480 boyutunda ekran kayıtları. Belirli bir sahnenin kare numarası çalışma hızına göre değişiyor. Örnek disk, kayıtlar ve ekran görüntüleri kaynak ağacına dahil edilmiyor.

## Doğrulama

- Debug ve RelWithDebInfo ile 13/13 CTest hedefi geçti. Çekirdek, dosya sistemi, bellek, DSP, MMIO, PFIFO ve görüntü testleri çalışıyor. Python 3 varsa iki uçtan uca test de ekleniyor.
- `first_frame` bağımsız bir XBE üretiyor. x86 kodu FIFO'yu kuruyor, renkli alanları çiziyor ve GET'i bekliyor. SDL'den okunan tüm 307.200 piksel beklenen görüntüyle karşılaştırılıyor.
- `loader_contract` perakende ve hata ayıklama başlıklarını, büyük içe aktarma tablolarını ve hatalı bölüm sınırlarını sınayıp geçersiz girdilerin kontrollü olarak reddedildiğini kontrol ediyor.
- Kısa açılışlar farklı süreç adres yerleşimleriyle tekrarlandı. Bir uzun denemede tampon değişimleri sürerken ilk video başlamadı. Sonraki 14 başarılı başlatmada ilk 120 tampon değişimi boyunca çoklu çizim görüldü. Aralıklı takılmanın nedeni hâlâ araştırılıyor.

## Sınırlar

- Geometrik çizim şu anda hazır ekran koordinatlı dikdörtgenleri, doku örneklemeyi ve belirli karıştırma işlemlerini kapsıyor. Başlıktan sonraki otomatik demo, 128 × 128 R5G6B5/Z16 yüzey ve ışık ayarlarından sonra indeksli üçgen şeritleri gönderiyor. Genel 3B çizici eksik. GET desteği eksik `ARRAY_ELEMENT16` paketinde kalıyor. Örnek paket başlığı `0x41BC1800`.
- Bazı uzun koşularda başlıktan sonraki geçişte DSOUND içinde boş nesne erişimi gözlendi. Bu hatayı atlayan bir yama yok.
- GP DSP eski `P[0x072]` engelini geçti. Son izde `P[0x174] = 0x0CC4A0` henüz desteklenmiyordu. Deneysel VP çıkışı bu işlemciyi kullanmıyor.
- USB klavye aktarımı menüde doğrulandı. Fiziksel kumanda ve yarış kontrolü doğrulanmadı.

[Kullanım](README.md) · [Mimari](PROJECT_ARCHITECTURE.md) · [Devir notu](SESSION_HANDOFF.md)

30 Ekim 2026 ve öncesindeki ayrıntılı araştırma geçmişi Git'teki `6a7a27b` sürümünde bulunuyor.
