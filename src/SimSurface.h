#pragma once
#include "Mesh.h"

#include <functional>
#include <vector>

// Simülasyon ekranındaki malzeme yüzeyi: düzenli ızgaradaki yükseklikten (3 eksen) ya da yarıçaptan (4 eksen) ağ.
// Izgara basamağı görünmesin diye: dik duvardaki noktalar, çevredeki ızgaradan bulunan gerçek kenar çizgisine oturtulur,
// gölge yönü komşu noktalardan hesaplanır, düz yerler az üçgenle çizilir (ayrıntı duvara ve kenara kalır).
struct SimSurface {
    int nx = 0, ny = 0;
    const float *z = nullptr;  // j * nx + i
    double hx = 1, hy = 1;     // nokta aralığı (mm); silindirde hy dış yüzeydeki yay
    double x0 = 0, y0 = 0;
    // Silindir: j = açı (kapalı çevre), z = X eksenine paralel (y0, z0) ekseninden yarıçap
    bool cylinder = false;
    double z0 = 0;
    float floor = -1e30f;      // bu yükseklikte (ve altında) kalan üçgen çizilmez (kütük orada bitmiş)
    std::function<QVector3D(size_t)> color;
    std::vector<unsigned char> skip;  // isteğe bağlı: çağıranın kendi çizdiği hücreler (sol alt köşe sırasıyla)
    size_t maxTriangles = 2500000;    // aşılırsa düz sayma payı büyür

    Mesh build() const;
};
