#pragma once
#include "Features.h"
#include "Geometry2D.h"
#include "Mesh.h"

#include <QVector3D>
#include <vector>

// Nesne yakalama (AutoCAD osnap gibi): model kenarlarının uç ve orta noktaları, delik / daire merkezleri,
// çizim (DXF) uçları, ortaları, daire merkezleri ve çeyrek noktaları.
struct SnapPoint {
    enum Kind { End, Mid, Center, Quadrant };
    QVector3D p;
    Kind kind = End;
};

QString snapKindName(SnapPoint::Kind k);  // "Uç", "Orta", "Merkez", "Çeyrek"

// drawingZ: çizimin gösterildiği yükseklik. sharpDeg: bu açıdan keskin model kenarları yakalanır.
std::vector<SnapPoint> snapCandidates(const Mesh *mesh, const Drawing2D *drawing, double drawingZ, const std::vector<Feature> *features,
                                      double sharpDeg = 25.0, size_t maxPoints = 300000);

// Tıklanan model noktasını içeren en küçük unsur (yoksa -1). Delik / cep duvarına tıklama da sayılır.
int featureAtPoint(const std::vector<Feature> &features, const QVector3D &p);
