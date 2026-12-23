#pragma once
// Kalıptan çıkma kontrolü: her yüzeyin çekme yönüne göre eğimi ve iki yarımdan hiçbirine açılmayan (ters açılı) yerler.
#include "Mesh.h"
#include "SolidModel.h"

#include <vector>

namespace draft {

// Çekme yönüne paralel ışın: noktanın üstünde / altında parça var mı
class Columns {
public:
    Columns(const Mesh &mesh, const Vec3 &dir);
    bool blocked(const Vec3 &p, int side) const;   // side +1: dir yönünde, -1: ters yönde

private:
    struct Tri {
        double u[3], v[3], w[3], det;
    };
    Vec3 m_u, m_v, m_w;
    double m_u0 = 0, m_v0 = 0, m_step = 1;
    int m_nu = 1, m_nv = 1;
    std::vector<Tri> m_tri;
    std::vector<std::vector<int>> m_cell;
};

enum Kind { Undercut, Zero, Low, Up, Down, KindCount };  // ters açı, eğimsiz, az eğimli, üst yarıya / alt yarıya çıkar
struct Result {
    Mesh mesh;                          // renk sınırlarında bölünmüş, boyanmış
    double area[KindCount] = {};        // mm2
    struct Face {
        double lo = 90, hi = -90;       // yüzeyin eğimi (derece): artı üste, eksi alta açılır
        bool undercut = false;
    };
    std::vector<Face> faces;            // SolidModel::faces() sırasıyla
};
QVector3D color(Kind k);
Result analyse(const Mesh &mesh, const Vec3 &dir, double minAngle);

}  // namespace draft
