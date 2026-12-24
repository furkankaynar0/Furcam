#pragma once
// Tornada profil çizme: çap / Z noktaları, yay geçişleri, köşe pahı ve radyusu. Sonuç yarım kesit çizimidir.
#include "Geometry2D.h"

#include <QJsonObject>

namespace lathe {

struct SketchPoint {
    double dia = 20, z = 0;
    int arc = 0;        // önceki noktadan buraya: 0 doğru, 1 dışa bombeli yay, 2 içe çukur yay
    double arcR = 5;
    int corner = 0;     // bu noktadaki köşe: 0 keskin, 1 pah (45°), 2 radyus
    double size = 1;
    bool operator==(const SketchPoint &o) const { return dia == o.dia && z == o.z && arc == o.arc && arcR == o.arcR && corner == o.corner && size == o.size; }
};

struct LatheSketch {
    std::vector<SketchPoint> outer, inner;  // alından aynaya doğru; inner boşsa dolu parça
    bool operator==(const LatheSketch &o) const { return outer == o.outer && inner == o.inner; }
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

struct SketchError {
    QString text;
    bool inner = false;
    int row = -1;       // hatalı satır (0'dan), yoksa -1
    bool ok() const { return text.isEmpty(); }
};

// Köşe ve yayları işlenmiş (z, r) zinciri
std::vector<QPointF> sketchChain(const LatheSketch &s, bool inner, SketchError *err = nullptr);
// Kapalı yarım kesit (x = Z, y = yarıçap, eksen y = 0). Hata varsa boş
Drawing2D sketchDrawing(const LatheSketch &s, SketchError *err = nullptr);
LatheSketch sketchExample(int kind);  // 0 kademeli mil, 1 burç

}  // namespace lathe
