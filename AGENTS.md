# XXCL çalışma rehberi

XXCL, Linux üzerinde 32 bit x86 Xbox kodunu doğrudan çalıştıran bir C++20 ve SDL2 projesidir. Kullanıcının istediği dilde kısa ve açık yanıt ver.

## Başlangıç

- Çalışma ağacını `git status --short --branch` ile incele. Kullanıcının mevcut değişikliklerini koru.
- Hedef ve bilinen sınırlamalar için [oturum devrini](SESSION_HANDOFF.md) ve [durum notunu](STATUS.md) oku. Bileşen sınırları için [mimariyi](PROJECT_ARCHITECTURE.md) incele.
- [Katkı kurallarına](CONTRIBUTING.md) uy. Değişikliği görevle sınırlı tut ve kullanıcı yetkisi olmadan uzak depoya gönderme.

## Uygulama

- Yeni davranışı ilgili çekirdek veya aygıt modülünde uygula. Kaynakları ve testleri `xbe-inspect/CMakeLists.txt` içine kaydet.
- Xbox ABI imzalarını, çağrı düzenlerini ve veri simgelerini koru. Oyun adına, kimliğine, dosya adına veya gözlenen bir komut adresine özel geçiş ekleme.
- DMA aralıklarını yazmadan önce doğrula. GPU GET yalnızca işlenen komutla ilerler. SDL işlemleri ana iş parçacığında kalır.
- Güvenilir XBE dosyalarıyla ayrı bir geçici HDD kullan. Konuk kodu kullanıcının yetkileriyle çalışır. Oyun içeriğini, ekran kayıtlarını, sanal diskleri ve bellek dökümlerini Git dışında tut.

## Doğrulama

[Kurulum gereksinimlerini](README.md#requirements) kontrol et. Depo kökünden çalıştır.

```bash
cmake -S xbe-inspect -B xbe-inspect/build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build xbe-inspect/build -j"$(nproc)"
SDL_VIDEODRIVER=dummy ctest --test-dir xbe-inspect/build --output-on-failure
```

Yeni davranışa oyun dosyası gerektirmeyen bir test ekle. Doğruladığın sonuçları ve açık kalan sorunları ayrı belirt. Kullanım veya mimari değiştiğinde ilgili belgeleri güncelle.

## Ajan araçları

[Proje becerileri](.agents/README.md) arasından işe uygun olanı seç. Godot örnekleri yalnızca ilgili görevlerde kullanılır. Gemini için [GEMINI.md](GEMINI.md) bağlantısı [GEMINI_ROOT.md](GEMINI_ROOT.md) dosyasını açar.
