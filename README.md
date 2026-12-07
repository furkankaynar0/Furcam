# FurCAM

Kalıp işleme odaklı, Windows için C++ ile yazılmış CAM programı.

Hedef makine: **Wellon VMC 1160, Mitsubishi M80 kontrol**, takım tutucu **BT40 ER32 pens**.

> **Güvenlik:** FurCAM'in ürettiği hiçbir G-code makinede doğrudan çalıştırılmamalıdır. Önce programın kendi simülasyonunda, sonra bağımsız bir G-code simülatöründe kontrol edin ve makinede Z yukarı kaydırılmış şekilde havada deneyin.

## İndirme

En son sürüm GitHub'daki **Releases (Yayınlar)** bölümündedir. `FurCAM-vX.Y.Z-windows-x64.zip` dosyasını indirin, bir klasöre çıkarın ve `FurCAM.exe`yi çalıştırın. Kurulum gerekmez.

Gereksinim: Windows 10/11 64 bit, OpenGL 3.3 destekli ekran kartı sürücüsü.

## Faz 1 (v0.1) özellikleri

- STL modeli açma (ASCII ve binary)
- Elde çizim yokken deneme için hazır kalıp test parçaları: yarım küre boşluk, eğimli cep, derin kaburgalı cep
- 3D görüntüleme: döndür (sol tuş), kaydır (orta / sağ tuş), yakınlaştır (tekerlek), hazır görünümler (0 izometrik, 1 üst, 2 ön, 3 sağ, F sığdır)
- Ham parça (blok) tanımlama: X/Y, üst ve alt pay
- G54 iş parçası sıfırı: üst merkez, üst sol ön köşe, üst sol arka köşe, alt merkez
- Makine stroğu kontrolü (Wellon VMC 1160 değerleri; makine kataloğuyla doğrulanmalı)
- Takım kütüphanesi: düz, küre, köşe radyuslu, alın, matkap, kılavuz, pah; ER32 sap çapı sınırı (en fazla 20 mm) kontrolü; JSON olarak kaydet / yükle

Takım kütüphanesi `%APPDATA%\FurCAM\FurCAM\takimlar.json` dosyasında saklanır.

## Yol haritası

1. **Faz 1 – Temel:** model, ham parça, G54, takım kütüphanesi (bu sürüm)
2. **Faz 2 – İlk tam akış:** 2D/2.5D işlemler (yüzey, kontur, cep, delik, G83, G84, pah), Z-seviye kaba işleme, paralel bitirme, Mitsubishi M80 post-processor
3. **Faz 3 – Kalıp kalitesi:** Z-sabit bitirme, eğime göre alan ayırma, artık işleme, malzeme kaldırma simülasyonu
4. **Faz 4 – Verim ve güvenlik:** trokoidal kaba işleme, tutucu çarpışma kontrolü, süre tahmini
5. **Faz 5 – Çok eksen:** 3+2, ardından 5 eksen

## Kaynaktan derleme (Windows)

1. [Qt 6.8](https://www.qt.io/download-qt-installer) (MSVC 2022 64-bit bileşeni), Visual Studio 2022 (C++ masaüstü) ve CMake kurun.
2. "x64 Native Tools Command Prompt for VS 2022" açın:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\msvc2022_64
cmake --build build
ctest --test-dir build
build\FurCAM.exe --test 0
```

## Yeni sürüm yayınlama

`main` dalına her gönderimde GitHub Actions Windows'ta derler ve testleri çalıştırır.

Yeni sürüm için GitHub'da **Releases > Draft a new release** açın, `v0.2.0` gibi yeni bir etiket yazın ve **Publish release** deyin. Birkaç dakika içinde Windows zip dosyası otomatik olarak o sürüme eklenir. (`git tag v0.2.0 && git push origin v0.2.0` ile etiket göndermek de aynı işi yapar.)
