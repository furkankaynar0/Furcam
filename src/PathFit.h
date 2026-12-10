#pragma once
#include <QVector3D>
#include <vector>

// Sık örneklenmiş takım yolu noktalarını (ör. her 0.1 mm) sadeleştirir:
//  - Aynı doğru üzerindeki ardışık noktalar tek bir G1'de birleşir.
//  - Bir yaya oturan noktalar XY düzleminde G2/G3 yayına (Z sabit ya da helis) çevrilir.
// Sadeleştirilmiş yol, orijinal noktalardan ve aralarındaki doğrulardan en fazla
// 'tolerance' kadar sapar.
struct FitOptions {
    double tolerance = 0.01;    // mm, kiriş/sapma toleransı
    bool arcs = true;           // G2/G3 yay uydurma
    double minArcRadius = 0.5;  // mm, bundan küçük yaylar doğru olarak kalır
    double maxArcRadius = 2000; // mm, bundan büyük yaylar doğru sayılır
    int maxPointsPerSegment = 1500;
};

struct FitSegment {
    enum Kind { Line, ArcCW, ArcCCW };  // ArcCW = G2, ArcCCW = G3
    Kind kind = Line;
    QVector3D end;
    QVector3D center;  // Yaylarda merkez (XY anlamlı, Z = başlangıç Z)
};

// start: mevcut takım konumu; pts: sırayla gidilecek noktalar (G1).
std::vector<FitSegment> fitPath(const QVector3D &start, const std::vector<QVector3D> &pts, const FitOptions &opt = {});
