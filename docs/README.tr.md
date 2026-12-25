# XXCL (Xbox Uyumluluk Katmanı)

[English](../README.md) · **Türkçe**

XXCL, orijinal Xbox yürütülebilir dosyalarını (XBE) Linux üzerinde çalıştıran deneysel bir uyumluluk katmanıdır. 32 bit x86 kodunu doğrudan çalıştırır. Xbox çekirdek çağrılarını Linux hizmetlerine bağlar ve bellek eşlemeli aygıtları yazılımla modeller.

**Yalnızca güvendiğiniz XBE dosyalarını çalıştırın.** Oyun kodu XXCL ile aynı süreçte, sizin kullanıcı izinlerinizle yürütülür. Ayrı bir sanal HDD seçmek kayıtları ayırır. Süreç yalıtımı sağlamaz.

## İlk görüntü

NV2A komutları bellekteki renk ve derinlik tamponlarına yazıyor. SDL tamamlanan görüntüyü ana iş parçacığında gösteriyor. *Sega GT 2002* ile SEGA, WOW Entertainment ve Sofdec/ADX açılışları ile giriş videosu doğrulandı. Video verisini oyunun kendisi okuyor ve çözüyor. 640 × 480 **PRESS START BUTTON** ekranından Enter ile **NEW GAME** ve ardından mod menüsü açılıyor. Menüde gezinilebiliyor. Bir moda girerken bildirilen son hatanın nedeni henüz belirlenmedi. İndeksli 3B çizim eksik, yarış doğrulanmadı. PCM16 ve Xbox ADPCM için deneysel stereo çıkış var. Ayrıntılar [durum notunda](../STATUS.md) ve [ses planında](../SESSION_HANDOFF.md#first-audible-menu-sound).

## Derleme ve test

Paylaşılan kaynak ve derleme yollarını kullanmak için depoyu VS Code ve CMake Tools ile kök dizinden açın. [Ajan rehberi](../AGENTS.md) ve [beceriler](../.agents/README.md) depoya dahildir.

Linux üzerinde 32 bit program çalıştırma desteği, multilib özellikli bir C++20 derleyicisi, CMake 3.13 veya üstü ve 32 bit SDL2 ve OpenSSL geliştirme dosyaları gerekir. Python 3 bulunduğunda CTest ilk görüntü ve yükleyici testlerini de ekler.

```bash
cmake -S xbe-inspect -B xbe-inspect/build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build xbe-inspect/build -j"$(nproc)"
SDL_VIDEODRIVER=dummy ctest --test-dir xbe-inspect/build --output-on-failure
```

### Başlatıcı ve sürüm

Depo kökünde **`./xxcl`** veya `./xxcl --launcher` ile başlatıcıyı açın. Grafik arayüz için Python 3.9 ve üzeri ile PyQt6 gerekir. Debian ve Ubuntu üzerinde `sudo apt install python3-pyqt6` yeterlidir. Komut satırında XBE çalıştırmak için Qt gerekmez.

1. **Oyun ekle** (Ctrl+O) ile bir veya birden fazla XBE seçin ya da dosyaları pencereye sürükleyin.
2. DVD klasörü varsayılan olarak XBE’nin bulunduğu dizindir. Her oyun yolu için ayrı bir kalıcı HDD oluşturulur. Temiz bir deneme için **Geçici HDD kullan** seçeneğini işaretleyin. Geçici disk oturum sonunda silinir.
3. **Başlat** oyunu açar. **İçe aktarmaları denetle** oyunu çalıştırmadan eksik çekirdek çağrılarını listeler. **Yalnızca klavye kullan** fiziksel kumanda taramasını atlar. Komut satırında aynı ayar `XXCL_KEYBOARD_ONLY=1` ile yapılır.

**Gelişmiş ayarlar** içinde oyun başına ses düzeyini ve tamponu, ayrıntılı günlükleri, tuş düzenini, kumanda tekrarını ve BMP yakalamayı seçebilirsiniz. Kaydettiğiniz seçenekler aynı adlı ortam değişkenlerinden önceliklidir. Aralıklı yakalama açık kaldığı sürece yeni dosyalar yazılır.

Oyun başladığında başlatıcıda canlı oturum ekranı açılır. Grafikler oyunun kare hızını, saniyedeki çizim sayısını, hazır ses süresini ve çıkışın tepe düzeyini gösterir. **Dondur** günlük görünümünü durdurur. Oyun ve ölçümler sürer. Son 2.500 satırı filtreleyebilir, görünen satırları kopyalayabilir veya kaydedebilirsiniz. Çok yoğun akışta atlanan satır sayısı gösterilir. Oyun kapandığında günlük ekranda kalır. **Kütüphaneye dön** ile yeni bir oyun seçebilirsiniz.

Liste ve ayarlar `~/.config/xxcl/library.json` dosyasında, kalıcı diskler `~/.local/share/xxcl/hdd` altında tutulur. `XDG_CONFIG_HOME` ve `XDG_DATA_HOME` ayarları desteklenir. Listeden kaldırma oyun dosyalarını veya kayıtları silmez.

`./xxcl --version` sürümü ve varsa Git kimliğini gösterir. Yerel kaynak değişikliklerinde `.dev.` sonrasındaki kısa kod değişir. Oyun penceresi aynı sürümü ve XBE sertifikasındaki adı gösterir. Ad boşsa dosya adı, `default.xbe` için üst klasör adı kullanılır. `./xxcl --title DOSYA` yalnızca adı, `./xxcl DOSYA` ise XBE bilgilerini gösterir.

### Oyun dosyası olmadan deneme

```bash
python3 xbe-inspect/tests/first_frame.py --write xbe-inspect/build/night-watch.xbe
./xxcl xbe-inspect/build/night-watch.xbe --run --hdd-root "$(mktemp -d)"
```

*Night Watch* bağımsız bir test programıdır. Kendi x86 koduyla RAMHT, DMA ve FIFO kayıtlarını hazırlar. Renkli dikdörtgenleri NV2A temizleme komutlarıyla çizer. `ctest -R first_frame` aynı programı görüntü sunucusu olmadan çalıştırır ve SDL'den geri okunan 640 × 480 görüntünün her pikselini sınar.

### Çıkarılmış DVD diziniyle çalıştırma

`--play` DVD dizinini otomatik seçer ve çıkışta silinmeyen geçici bir HDD oluşturur.

```bash
./xxcl --play "/path/to/game/default.xbe"
```

Başlatıcı **SDL çizicisi** seçimini her oyun için ayrı saklar. **Otomatik** (`auto`, varsayılan) önce donanım hızlandırmasını dener, gerekirse yazılıma geçer. **Donanım hızlandırmalı** (`accelerated`) ve **Yazılım** (`software`) seçeneklerinde istenen kip kullanılamıyorsa oyun başlamadan hata verilir. Ekran sorunlarını araştırmak için `./xxcl --play "/path/to/game/default.xbe" --renderer software` komutunu deneyin. Terminaldeki `[VIDEO] SDL presentation=...` satırı kullanılan çiziciyi ve sürücüyü gösterir. Seçim yalnızca tamamlanan karelerin sunumunu etkiler. NV2A komutlarını her kipte CPU işler.

Kalıcı kayıtlar veya özel dizinler için aşağıdaki eski komutu kullanın.

```bash
XBE="/path/to/game/default.xbe"
HDD=$(mktemp -d /tmp/xxcl-run.XXXXXX)
./xxcl "$XBE" --run --dvd-root "$(dirname "$XBE")" --hdd-root "$HDD"
```

- `--dvd-root` salt okunur `D:` sürücüsünün köküdür. Belirtilmezse HDD kökündeki `D` dizini kullanılır. Oyun verilerinin XBE'nin yanında bulunduğu durumlarda bu seçeneği verin.
- `--hdd-root` kayıt ve ayarların konumunu belirler. Varsayılan değer `./hdd`. Oyun yeniden başlatma isterse aynı HDD ile tekrar çalıştırın.
- **F1** tanılama panelini açar ve kapatır. İlk görüntüden sonra panel kendiliğinden gizlenir. Host FPS, SDL döngüsünün hızıdır. `flips` sayacı oyunun tamamladığı tampon değişimlerini sayar.
- `XXCL_TRACE_GPU=1` ayrıntılı FIFO kaydını, `XXCL_TRACE_APU=1` ses aygıtının MMIO yazma kaydını açar. Desteklenmeyen GPU komutu GET konumunda bekler. Desteklenmeyen çekirdek çağrısı adı ve sıra numarasıyla raporlanır.

### Deneysel ses

Başlatıcı ve komut satırı oyun açılırken varsayılan ses aygıtını otomatik olarak kullanır. XXCL ses kanallarını Xbox efekt işlemcisinden geçirmeden doğrudan SDL’ye verir. Bazı sesler eksik veya farklı yükseklikte olabilir. Başlatıcıda **Gelişmiş ayarlar → Ses** içinden **Oyun sesini aç** işaretini kaldırarak sesi kapatabilirsiniz. Komut satırında oyun çalıştırırken `XXCL_VP_AUDIO=0` kullanın. Ses aygıtı açılamazsa oyun sessiz devam eder.

Ses seviyesi varsayılan olarak %80 (`XXCL_AUDIO_VOLUME`, 0–100), tampon 96 ms (`XXCL_AUDIO_BUFFER_MS`, 32–120) olarak ayarlanır. İlk denemeye düşük sesle başlayın. Tampon boşalması sayısı artıyorsa daha büyük tampon deneyin. Bu, tuşa basma ile ses arasındaki gecikmeyi artırabilir. `XXCL_STATS=1` ile komut satırından da yarım saniyede bir ölçüm alabilirsiniz. Boşalma ve atılan blok sayıları oturum boyunca birikir.

`XXCL_TRACE_APU=1` ile `[APU VP]` satırlarında kanal numarası, ses biçimi ve ilk sinyalin tepe değeri görünür. `[AUDIO] first nonzero VP output` satırı SDL ses aygıtına sıfırdan farklı örnek iletildiğini gösterir. `SDL_AUDIODRIVER=dummy` seçildiğinde hoparlörden ses çıkmaz.

### Kare kaydetme

```bash
XXCL_CAPTURE_FRAME=/tmp/xxcl.bmp XXCL_CAPTURE_FLIP=128 XXCL_CAPTURE_NONBLACK=1 \
  ./xxcl "$XBE" --run --dvd-root "$(dirname "$XBE")" --hdd-root "$HDD"
```

`XXCL_CAPTURE_FRAME` tek bir BMP dosyası yazar. İsteğe bağlı `XXCL_CAPTURE_FLIP` en erken tampon değişimini seçer. `XXCL_CAPTURE_DRAW` tamamlanan çizimler için bir alt sınır koyar. İkisi birlikte seçilirse iki sınırın da geçilmesi gerekir. `XXCL_CAPTURE_NONBLACK=1` tümü siyah görüntüleri atlar. Kayıt, tanılama paneli çizilmeden önce SDL üzerinden alınır. Başsız denemelerde `SDL_VIDEODRIVER=dummy` kullanılabilir. Yakalama sonrasında program çalışmaya devam eder.

## Geliştirme ilkeleri

- Çekirdek ve aygıt davranışlarını ortak arayüzlerde uygulayın. Oyun adına, kimliğine veya gözlenen bir komut adresine özel geçiş eklemeyin.
- Oyun dosyalarını ve kayıtları depoya eklemeyin. Entegrasyon denemelerinde ayrı bir HDD kökü kullanın.
- Türkçe ve İngilizce destek hedefini koruyun. [Mimari notu](../PROJECT_ARCHITECTURE.md) bileşen sınırlarını, [devir notu](../SESSION_HANDOFF.md) tekrarlanabilir kontrol adımlarını anlatır.

## Lisans

XXCL özgür yazılımdır ve [GNU Genel Kamu Lisansı v3.0](../LICENSE) ile lisanslanmıştır. Kullanabilir, inceleyebilir, değiştirebilir ve dağıtabilirsiniz; dağıtılan her sürümün kaynak koduyla birlikte yine GPL-3.0 altında yayımlanması gerekir.

## Klavye

`./xxcl --controls` ile veya oyun içinde **F2** ile tuşları düzenleyebilirsin. Oklarla bir satır seç, Enter tuşuna ve ardından istediğin tuşa bas. Aynı tuş iki işleve atanırsa tuşlar yer değiştirir. Esc iptal eder, F3 varsayılanları yükler. Değişiklikler otomatik kaydedilir. Ayrıntılar için [tuş tablosuna](../README.md#keyboard-and-controller) bak.
