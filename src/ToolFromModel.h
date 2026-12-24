#pragma once
#include "Mesh.h"
#include "Tool.h"

#include <QStringList>

// Takım çiziminden (STEP / IGES / STL) ölçü çıkarma: eksen etrafındaki en büyük yarıçapın boy boyunca değişimi
namespace toolmodel {
struct Result {
    double length = 0;         // modelin boyu
    double diameter = 0;       // kesici çap
    double cornerRadius = 0;
    double pointAngle = 0;     // konik uçta tam açı (0: yok)
    double tipDiameter = 0;    // konik ucun düz kısmı
    double shankDiameter = 0;
    double fluteLength = 0;    // çapın değiştiği yer (0: sap kesici çapla aynı, modelden anlaşılmaz)
    bool ball = false;
};
bool read(const Mesh &mesh, Result &r, QString *error = nullptr);
// Ölçüleri takıma yazar; okunan ve okunamayanları tek tek söyler. Tip yalnız freze / matkap arasında gerekirse değişir
QStringList apply(const Result &r, Tool &t);
}
