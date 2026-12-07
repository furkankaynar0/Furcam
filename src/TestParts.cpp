#include "TestParts.h"

#include <algorithm>
#include <cmath>
#include <functional>

QStringList testPartNames() {
    return {QStringLiteral("Yarım küre boşluk (120x120x40)"), QStringLiteral("Eğimli cep (150x100x40)"),
            QStringLiteral("Derin kaburgalı cep (160x100x50)")};
}

namespace {

using HeightFn = std::function<double(double, double)>;

void addQuad(Mesh &m, const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &d) {
    // a-b-c-d saat yönünün tersine (dışarıdan bakınca)
    m.triangles.push_back({{a, b, c}, {}});
    m.triangles.push_back({{a, c, d}, {}});
}

// Yükseklik fonksiyonundan kapalı katı ağ üretir: üst yüzey + 4 yan duvar + alt yüzey
Mesh heightfieldSolid(double sx, double sy, double res, const HeightFn &h) {
    const int nx = std::max(2, static_cast<int>(std::ceil(sx / res)) + 1);
    const int ny = std::max(2, static_cast<int>(std::ceil(sy / res)) + 1);
    const double dx = sx / (nx - 1), dy = sy / (ny - 1);
    std::vector<QVector3D> top(static_cast<size_t>(nx * ny));
    auto at = [&](int i, int j) -> QVector3D & { return top[static_cast<size_t>(j * nx + i)]; };
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double x = i * dx, y = j * dy;
            at(i, j) = QVector3D(float(x), float(y), float(h(x, y)));
        }

    Mesh m;
    for (int j = 0; j + 1 < ny; ++j)
        for (int i = 0; i + 1 < nx; ++i) addQuad(m, at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1));

    auto bottom = [](const QVector3D &p) { return QVector3D(p.x(), p.y(), 0.0f); };
    for (int i = 0; i + 1 < nx; ++i) {
        // Ön duvar (y=0) ve arka duvar (y=max)
        addQuad(m, bottom(at(i, 0)), bottom(at(i + 1, 0)), at(i + 1, 0), at(i, 0));
        addQuad(m, bottom(at(i + 1, ny - 1)), bottom(at(i, ny - 1)), at(i, ny - 1), at(i + 1, ny - 1));
    }
    for (int j = 0; j + 1 < ny; ++j) {
        // Sol duvar (x=0) ve sağ duvar (x=max)
        addQuad(m, bottom(at(0, j + 1)), bottom(at(0, j)), at(0, j), at(0, j + 1));
        addQuad(m, bottom(at(nx - 1, j)), bottom(at(nx - 1, j + 1)), at(nx - 1, j + 1), at(nx - 1, j));
    }
    const QVector3D b0(0, 0, 0), b1(float(sx), 0, 0), b2(float(sx), float(sy), 0), b3(0, float(sy), 0);
    addQuad(m, b0, b3, b2, b1);  // Alt yüzey aşağı bakar
    m.recomputeNormals();
    return m;
}

// Köşeleri r ile yuvarlatılmış dikdörtgenin kenarına işaretli uzaklık (içeride negatif)
double roundedRectDist(double x, double y, double cx, double cy, double hw, double hh, double r) {
    const double qx = std::abs(x - cx) - (hw - r);
    const double qy = std::abs(y - cy) - (hh - r);
    const double ox = std::max(qx, 0.0), oy = std::max(qy, 0.0);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - r;
}

}  // namespace

Mesh makeTestPart(TestPart part, double res) {
    Mesh m;
    switch (part) {
    case TestPart::HemisphereCavity: {
        const double H = 40, R = 35, cx = 60, cy = 60;
        m = heightfieldSolid(120, 120, res, [=](double x, double y) {
            const double d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            return d2 < R * R ? H - std::sqrt(R * R - d2) : H;
        });
        m.name = QStringLiteral("test_yarim_kure");
        break;
    }
    case TestPart::SlopedPocket: {
        const double H = 40, depth = 25, slope = std::tan(10.0 * 3.14159265358979323846 / 180.0);
        m = heightfieldSolid(150, 100, res, [=](double x, double y) {
            const double d = roundedRectDist(x, y, 75, 50, 50, 30, 5);  // üst ağız 100x60
            if (d >= 0) return H;
            return std::max(H - depth, H + d / slope);  // duvar 10° eğimli iner, taban düz
        });
        m.name = QStringLiteral("test_egimli_cep");
        break;
    }
    case TestPart::DeepRibs: {
        const double H = 50, floorZ = 20;
        m = heightfieldSolid(160, 100, res, [=](double x, double y) {
            if (roundedRectDist(x, y, 80, 50, 70, 40, 6) >= 0) return H;
            // Cep içinde X yönünde 3 kaburga (3 mm kalın, cep üstünden 5 mm aşağıda biter)
            for (double rx : {45.0, 80.0, 115.0})
                if (std::abs(x - rx) <= 1.5) return H - 5.0;
            return floorZ;
        });
        m.name = QStringLiteral("test_derin_kaburga");
        break;
    }
    }
    return m;
}
