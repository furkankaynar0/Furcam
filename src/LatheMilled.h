#pragma once
#include "Lathe.h"
#include "Mesh.h"

#include <memory>

// Torna simülasyonunda C ekseni (tahrikli takım) işlemlerinin kaldırdığı hacim. Tornalanan kütük dönel kesitten
// (SimResult::remaining) gelir; freze / matkap hareketlerinin süpürdüğü katılar ondan çıkarılır. Simülasyon ileri
// sardıkça yalnız yeni hareketler eklenir; geri sarınca işlem başındaki kayıttan devam eder.
namespace lathe {

class MilledStock {
public:
    MilledStock();
    ~MilledStock();
    // Bu işlemin bu hareketine kadar (move < 0: işlemin sonu) kaldırılan hacmi günceller. İş değişince clear() çağırın
    void seek(const Job &job, int op, int move);
    void clear();
    bool empty() const;            // Hiç talaş kaldırılmadı
    double volume() const;         // Takımın süpürdüğü hacim (mm³, kütük dışı dahil)
    // Tornalanmış kesitten freze hacmi çıkarılmış ağ, dünya koordinatında (Lathe3D.h)
    Mesh mesh(const Region &remaining, int segments = 96) const;
    double remainingVolume(const Region &remaining, int segments = 256) const;
    // C açısındaki eksen düzlemi kesiti: (z, r), r işaretli (üst yarı C yönü)
    Region section(const Region &remaining, double cDeg, int segments = 96) const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

}  // namespace lathe
