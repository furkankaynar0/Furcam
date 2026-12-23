#pragma once
// Tezgah simülasyonu modelleri: SMEC SL2500BM (torna). Freze tezgahı MillMachine.h içinde.
// Ölçüler katalog değerlerine yakın temsili değerlerdir; tutucular Akko Makina ölçüleriyle.
#include "Mesh.h"

#include <QMatrix4x4>
#include <QStringList>
#include <vector>

namespace lathe {
struct Tool;
struct Stock;
}

namespace machine {

// ---------------- Torna: SMEC SL2500BM (Fanuc 0i-TF, C ekseni, 12 istasyon BMT65) ----------------
// Dünya koordinatı Lathe3D ile aynı: X = torna Z, Z (yukarı) = torna X, taret üstte.
struct LatheMachine {
    enum Part { Body = 0, Chuck = 1, Turret = 2, LiveCutter = 3, Carriage = 4, Cabin = 5, Coolant = 6, Bed = 7, TurretBody = 8, PartCount };
    std::vector<Mesh> parts;
    Bounds fit;
    double jawFront = 0, chuckFace = 0, chuckR = 127, jawOuter = 0;  // çarpışma için
    double discR = 195;
};
// tools: taretteki tüm takımlar (istasyonlarıyla), active: kesen takımın istasyonu (-1: yok)
LatheMachine buildLathe(const lathe::Stock &s, const std::vector<lathe::Tool> &tools, int activeStation);
// Taret (disk + tüm istasyonlardaki kalemler) kesen takımın uç koordinatında; tahrikli takımın kesicisi ve taret gövdesi (motorlar, kızak) ayrı
void latheTurretMeshes(const std::vector<lathe::Tool> &tools, int activeStation, Mesh &turret, Mesh &liveCutter, Mesh &body);
// Tutucu bloğundan kesici uca soğutma sıvısı (taretle hareket eder)
Mesh latheCoolant(const lathe::Tool &t);
// Kesen takımın 3B katı modeli (uç orijinde, Lathe3D dünya eksenleri, uç yönü C = 0 / yukarı)
// withCutter = false: tahrikli takımın kesicisi çizilmez (ayrı dönen parça olarak çizilecekse)
Mesh latheToolSolid(const lathe::Tool &t, bool withCutter = true);
// Dönüşümler: uç (torna z, r), ayna açısı (derece, C ekseni / dönüş), tahrikli takım dönüş açısı
std::vector<QMatrix4x4> latheTransforms(const LatheMachine &m, double z, double r, double chuckDeg, double liveDeg, const lathe::Tool *t);
// Kalem / taret ile ayna çarpışmaları
QStringList latheHits(const LatheMachine &m, const lathe::Tool &t, double z, double r);

}  // namespace machine
