#pragma once
#include "Mesh.h"
#include "Tool.h"
#include <memory>
#include <vector>

// Modelin üstten görünen yüzeyinin yükseklik haritası (Z-map).
// 3 eksen işleme için takım merkezinin ineceği güvenli Z değerini (CL yüzeyi) hesaplamakta kullanılır.
class PlaneContact;
class HeightMap {
public:
    double x0 = 0, y0 = 0;  // Izgara başlangıcı (hücre merkezi)
    double res = 0.25;      // Hücre boyu (mm)
    int nx = 0, ny = 0;
    double floorZ = 0;      // Modelin olmadığı yerlerde kullanılan alt seviye
    std::vector<float> z;
    // STEP/IGES: her hücrenin en üstteki üçgeni (gerçek yüzeye tam değme hesabı için). STL'de boş.
    std::shared_ptr<const Mesh> src;
    std::vector<int> cellTri;
    // Mesh::exactContact ise (4. eksen, çok yüzlü 3+1): clAtPoint ızgara yerine üçgenlerin / yüzeyin kendisinde çözer
    std::shared_ptr<const PlaneContact> exact;
    // clAtPoint hızlandırma indeksi: 8x8 hücre bloklarının en yükseği. fromMesh kurar; z sonradan değiştirilirse
    // buildIndex() yeniden çağrılmalı ya da blockMax temizlenmeli (boşsa clAtPoint tüm hücreleri tarar).
    static constexpr int kBlock = 8;
    int nbx = 0, nby = 0;
    std::vector<float> blockMax;
    void buildIndex();

    float at(int i, int j) const { return z[static_cast<size_t>(j) * nx + i]; }
    float &at(int i, int j) { return z[static_cast<size_t>(j) * nx + i]; }
    double xAt(int i) const { return x0 + i * res; }
    double yAt(int j) const { return y0 + j * res; }
    bool inside(int i, int j) const { return i >= 0 && j >= 0 && i < nx && j < ny; }
    // Bilineer ara değer
    double sample(double x, double y) const;

    // Mesh'i ızgaraya rasterleştir. margin: kenarlara eklenecek boşluk (takım yarıçapı kadar).
    static HeightMap fromMesh(const Mesh &mesh, double res, double margin, double floorZ);
};

// Takım ucunun (alt noktası) her hücrede inebileceği en düşük Z: modeli oymadan.
// allowance > 0 ise model yüzeyinden bu kadar pay bırakılır (takım büyütülmüş gibi hesaplanır).
HeightMap computeClMap(const HeightMap &h, const Tool &tool, double allowance);
// computeClMap son sonuçları bellekte tutar (aynı ızgara + takım + pay tekrar hesaplanmaz). Testlerde / bellek için boşaltılabilir.
void clearClMapCache();
// Aynı sonuç, eski kaba kuvvet yöntemiyle (yalnız testlerde karşılaştırma için)
HeightMap computeClMapReference(const HeightMap &h, const Tool &tool, double allowance);

// Tek bir (x, y) noktası için kesin CL değeri: ızgara ara değeri yerine takım tabanındaki tüm
// hücreler gerçek uzaklıklarıyla değerlendirilir. Küre ucun kenarı dik olduğundan keskin kenarlarda
// ara değer oymaya yol açabilir; bitirme yollarında bu fonksiyon kullanılır.
double clAtPoint(const HeightMap &h, const Tool &tool, double allowance, double x, double y);
