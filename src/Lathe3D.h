#pragma once
#include "Lathe.h"
#include "Mesh.h"

#include <QVector3D>

// Torna 3D görünümü için ağlar. Dünya koordinatı: X = torna Z (alın 0, aynaya doğru -),
// Z (yukarı) = torna X yönü (yarıçap), Y = yarıçapın diğer bileşeni. Böylece görüntüleyicinin
// Ön görünümü 2D torna görünümüyle aynıdır (Z sağa, X yukarı).
namespace lathe {

inline QVector3D latheToWorld(double z, double rx, double ry) { return QVector3D(float(z), float(ry), float(rx)); }

// 3D modeli (STEP / STL) profil çıkarımındaki eksen ve alın ile dünya koordinatına taşır
Mesh modelToWorld(const Mesh &model, const Profile &p);
// Dönel ağı (revolve: eksen Z, x / y yarıçap) dünya koordinatına
Mesh revolvedToWorld(const Mesh &m);
// Kapalı (z, r) poligonlarını döndürür (kalan malzeme). Dünya koordinatında
Mesh revolveRegion(const std::vector<Poly> &region, int segments = 72);
// Üç çeneli ayna (gövde + çeneler), dünya koordinatında
Mesh chuckMesh(const Stock &s);
// Ağın tüm üçgenlerine renk verip hedefe ekler
void appendColored(Mesh &dst, const Mesh &src, const QVector3D &color);
// Kütük tel kafesi (uçlarda daireler + boyuna çizgiler): (a, b) çiftleri
std::vector<std::pair<QVector3D, QVector3D>> stockWire(const Stock &s, int segments = 72);

}  // namespace lathe
