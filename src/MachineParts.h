#pragma once
// Tezgah modellerinin ortak yapı taşları: malzemeler ve gerçek makine parçalarına benzeyen hazır şekiller
#include "MeshBuild.h"

namespace machine {

// Malzeme, rengin kırmızı kanalına 2'nin katı eklenerek taşınır (Viewer kMeshFs aynı kuralla çözer): 0 metal
inline QVector3D paint(float r, float g, float b) { return {r + 2.0f, g, b}; }    // boyalı döküm / sac
inline QVector3D matte(float r, float g, float b) { return {r + 4.0f, g, b}; }    // lastik, körük, plastik
inline QVector3D ground(float r, float g, float b) { return {r + 6.0f, g, b}; }   // taşlanmış çelik, paslanmaz sac

inline QVector3D liquid(float r, float g, float b) { return {r + 8.0f, g, b}; }   // yarı saydam soğutma sıvısı (Viewer::setPartLiquid ile çizilir)

// Kenarları yuvarlatılmış kutu (merkez, boyut, yarıçap)
void rbox(MeshBuild &b, const QVector3D &c, const QVector3D &s, float r, const QVector3D &col);
// Noktalardan yumuşak geçen boru (hortum, kablo)
void tube(MeshBuild &b, const std::vector<QVector3D> &pts, double r, const QVector3D &col, bool ribbed = false);
// Yerel +Z'ye bakan altı köşe çukurlu civata başı (taban z = 0)
void capScrew(MeshBuild &b, double x, double y, double z, double r, const QVector3D &col);
// Teleskopik kızak sacı: yerel +X yönünde x0'dan x1'e basamak basamak alçalır, Y genişlik, üstü z = top
void teleCover(MeshBuild &b, double x0, double x1, double width, double top, int steps, double skirt = 40);
// Tek yüzlü duvar: o köşesinden u ve v boyunca; yalnız normal (u × v) tarafından görünür
void wall(MeshBuild &b, const QVector3D &o, const QVector3D &u, const QVector3D &v, const QVector3D &col);
// Üçgen sarımını köşe normaline göre düzeltir (arka yüzü çizmeme kuralı buna dayanır)
void fixWinding(Mesh &m);

}  // namespace machine
