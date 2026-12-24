#include "TestParts.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

QStringList testPartNames() {
    return {QStringLiteral("Yarım küre boşluk (120x120x40)"), QStringLiteral("Eğimli cep (150x100x40)"),
            QStringLiteral("Derin kaburgalı cep (160x100x50)"), QStringLiteral("Delikli kalıp plakası (200x150x40)"),
            QStringLiteral("Maça / erkek kalıp (160x120x50)"), QStringLiteral("Cıvata delikli plaka (160x100x30)"),
            QStringLiteral("T kanallı plaka (120x80x40)")};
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


using Loop = std::vector<QPointF>;

// Bölgeyi (çift-tek kuralıyla iç içe döngüler) z yüksekliğinde yatay yamuklara bölüp üçgenler.
// up=true: normal yukarı.
void addRegion(Mesh &m, const std::vector<Loop> &loops, double z, bool up) {
    std::set<double> ys;
    for (const Loop &l : loops)
        for (const QPointF &p : l) ys.insert(p.y());
    std::vector<double> yv(ys.begin(), ys.end());
    struct E { QPointF a, b; };
    std::vector<E> edges;
    for (const Loop &l : loops)
        for (size_t k = 0; k < l.size(); ++k) {
            QPointF a = l[k], b = l[(k + 1) % l.size()];
            if (std::abs(a.y() - b.y()) < 1e-12) continue;
            if (a.y() > b.y()) std::swap(a, b);
            edges.push_back({a, b});
        }
    const float zf = static_cast<float>(z);
    const QVector3D n(0, 0, up ? 1.0f : -1.0f);
    for (size_t s = 0; s + 1 < yv.size(); ++s) {
        const double y0 = yv[s], y1 = yv[s + 1], ym = 0.5 * (y0 + y1);
        if (y1 - y0 < 1e-9) continue;
        struct X { double xm, x0, x1; };
        std::vector<X> xs;
        for (const E &e : edges) {
            if (!(e.a.y() < ym && e.b.y() > ym)) continue;  // kesin geçiş: eşik çakışmasında tek sayıda kenar oluşmasın
            auto xat = [&](double y) { return e.a.x() + (y - e.a.y()) * (e.b.x() - e.a.x()) / (e.b.y() - e.a.y()); };
            xs.push_back({xat(ym), xat(y0), xat(y1)});
        }
        std::sort(xs.begin(), xs.end(), [](const X &a, const X &b) { return a.xm < b.xm; });
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            const QVector3D p0(float(xs[k].x0), float(y0), zf), p1(float(xs[k + 1].x0), float(y0), zf);
            const QVector3D p2(float(xs[k + 1].x1), float(y1), zf), p3(float(xs[k].x1), float(y1), zf);
            if (up) {
                m.triangles.push_back({{p0, p1, p2}, n});
                m.triangles.push_back({{p0, p2, p3}, n});
            } else {
                m.triangles.push_back({{p0, p2, p1}, n});
                m.triangles.push_back({{p0, p3, p2}, n});
            }
        }
    }
}

// Döngü boyunca z0..z1 dik duvar. inward=true: malzeme döngünün dışında (delik/cep duvarı)
void addWalls(Mesh &m, const Loop &l, double z0, double z1, bool inward) {
    for (size_t k = 0; k < l.size(); ++k) {
        QPointF a = l[k], b = l[(k + 1) % l.size()];
        if (inward) std::swap(a, b);  // l saat yönünün tersi: dış duvar için a->b dışarı bakar
        const QVector3D A0(float(a.x()), float(a.y()), float(z0)), B0(float(b.x()), float(b.y()), float(z0));
        const QVector3D A1(float(a.x()), float(a.y()), float(z1)), B1(float(b.x()), float(b.y()), float(z1));
        const QVector3D n = QVector3D(float(b.y() - a.y()), float(a.x() - b.x()), 0).normalized();
        m.triangles.push_back({{A0, B0, B1}, n});
        m.triangles.push_back({{A0, B1, A1}, n});
    }
}

Loop circleLoop(double cx, double cy, double r, int n = 64) {
    Loop l;
    for (int k = 0; k < n; ++k) {
        const double a = 2 * 3.14159265358979323846 * k / n;
        l.emplace_back(cx + r * std::cos(a), cy + r * std::sin(a));
    }
    return l;
}

Loop roundedRectLoop(double cx, double cy, double hw, double hh, double r, int segPerCorner = 12) {
    Loop l;
    const double c[4][2] = {{cx + hw - r, cy - hh + r}, {cx + hw - r, cy + hh - r}, {cx - hw + r, cy + hh - r}, {cx - hw + r, cy - hh + r}};
    for (int q = 0; q < 4; ++q)
        for (int k = 0; k <= segPerCorner; ++k) {
            const double a = (-0.5 + q * 0.5 + 0.5 * k / segPerCorner) * 3.14159265358979323846;
            l.emplace_back(c[q][0] + r * std::cos(a), c[q][1] + r * std::sin(a));
        }
    return l;
}

// 200x150x40 kalıp plakası; revised: makeRevisedMoldPlate
Mesh moldPlate(bool revised = false) {
    Mesh m;
    const double W = 200, D = 150, H = 40;
    const Loop outer{{0, 0}, {W, 0}, {W, D}, {0, D}};
    std::vector<Loop> through{circleLoop(12, 12, 5.25, 48), circleLoop(W - 12, 12, 5.25, 48), circleLoop(W - 12, D - 12, 5.25, 48),
                              circleLoop(12, D - 12, 5.25, 48)};
    std::vector<Loop> blind{circleLoop(40, 120, 4.25, 48), circleLoop(160, 120, 4.25, 48)};  // Ø8.5 x 20 derin
    const double floor = H - (revised ? 18 : 15);  // cep tabanı
    if (revised) {
        through.pop_back();
        blind = {circleLoop(100, 130, 4.25, 48), circleLoop(40, 120, 4.25, 48), circleLoop(162, 120, 5.1, 48)};
    }
    const Loop pocket = roundedRectLoop(80, 60, 40, 25, 6);  // 80x50 R6, 15 derin
    const Loop pocketHole = circleLoop(80, 60, 3.3, 48);     // cep tabanında Ø6.6 x 10
    const Loop circPocket = circleLoop(160, 55, 20, 96);     // Ø40 x 8 dairesel cep

    // Üst yüzey
    std::vector<Loop> top{outer};
    for (const auto &l : through) top.push_back(l);
    for (const auto &l : blind) top.push_back(l);
    top.push_back(pocket);
    top.push_back(circPocket);
    addRegion(m, top, H, true);
    // Alt yüzey
    std::vector<Loop> bottom{outer};
    for (const auto &l : through) bottom.push_back(l);
    addRegion(m, bottom, 0, false);
    addWalls(m, outer, 0, H, false);
    for (const auto &l : through) addWalls(m, l, 0, H, true);
    for (const auto &l : blind) {
        addWalls(m, l, H - 20, H, true);
        addRegion(m, {l}, H - 20, true);
    }
    addWalls(m, pocket, floor, H, true);
    addRegion(m, {pocket, pocketHole}, floor, true);
    addWalls(m, pocketHole, H - 25, floor, true);
    addRegion(m, {pocketHole}, H - 25, true);
    addWalls(m, circPocket, H - 8, H, true);
    addRegion(m, {circPocket}, H - 8, true);
    return m;
}

// Konik yüzey: z0'da r0, z1'de r1 (z1 > z0, r1 > r0), delik ağzı
void addConeWall(Mesh &m, double cx, double cy, double r0, double z0, double r1, double z1, int n = 96) {
    const Loop a = circleLoop(cx, cy, r0, n), b = circleLoop(cx, cy, r1, n);
    for (int k = 0; k < n; ++k) {
        const QPointF a0 = a[size_t(k)], a1 = a[size_t((k + 1) % n)], b0 = b[size_t(k)], b1 = b[size_t((k + 1) % n)];
        const QVector3D A0(float(a0.x()), float(a0.y()), float(z0)), A1(float(a1.x()), float(a1.y()), float(z0));
        const QVector3D B0(float(b0.x()), float(b0.y()), float(z1)), B1(float(b1.x()), float(b1.y()), float(z1));
        const QVector3D nr = QVector3D::crossProduct(B0 - A0, B1 - A0).normalized();
        m.triangles.push_back({{A0, B0, B1}, nr});
        m.triangles.push_back({{A0, B1, A1}, nr});
    }
}

// 160x100x30 plaka: 4 M8 havuzlu (Ø9 / Ø15 x 8,6), 2 M6 havşalı (Ø6,6 / Ø12 90°), 2 pahlı kör Ø10 x 20
// X boyunca uzatılmış kesit: her Z bandında dolu Y aralıkları
Mesh tSlotPlate() {
    Mesh m;
    const float L = 120, W = 80, H = 40;
    auto quad = [&](QVector3D a, QVector3D b, QVector3D c, QVector3D d) {
        m.triangles.push_back({{a, b, c}, {}});
        m.triangles.push_back({{a, c, d}, {}});
    };
    struct Band { float z0, z1, y0, y1; };  // [0, y0] ve [y1, W] dolu
    const Band bands[] = {{0, 15, 40, 40}, {15, 25, 29, 51}, {25, H, 34, 46}};
    for (const Band &b : bands) {
        const bool whole = b.y0 == b.y1;
        for (const auto &[a, c] : whole ? std::vector<std::pair<float, float>>{{0, W}} : std::vector<std::pair<float, float>>{{0, b.y0}, {b.y1, W}}) {
            quad({0, a, b.z0}, {0, a, b.z1}, {0, c, b.z1}, {0, c, b.z0});
            quad({L, a, b.z0}, {L, c, b.z0}, {L, c, b.z1}, {L, a, b.z1});
            quad({0, a, b.z0}, {L, a, b.z0}, {L, a, b.z1}, {0, a, b.z1});
            quad({0, c, b.z0}, {0, c, b.z1}, {L, c, b.z1}, {L, c, b.z0});
        }
    }
    auto flat = [&](float y0, float y1, float z, bool up) {
        if (up) quad({0, y0, z}, {L, y0, z}, {L, y1, z}, {0, y1, z});
        else quad({0, y0, z}, {0, y1, z}, {L, y1, z}, {L, y0, z});
    };
    flat(0, W, 0, false);
    flat(29, 51, 15, true);
    flat(29, 34, 25, false);
    flat(46, 51, 25, false);
    flat(0, 34, H, true);
    flat(46, W, H, true);
    m.recomputeNormals();
    return m;
}

Mesh boltPlate() {
    Mesh m;
    const double W = 160, D = 100, H = 30;
    const Loop outer{{0, 0}, {W, 0}, {W, D}, {0, D}};
    std::vector<Loop> top{outer}, bottom{outer};
    for (const auto &[x, y] : std::vector<std::pair<double, double>>{{20, 20}, {140, 20}, {140, 80}, {20, 80}}) {
        const Loop cb = circleLoop(x, y, 7.5, 96), d = circleLoop(x, y, 4.5, 96);
        top.push_back(cb);
        bottom.push_back(d);
        addWalls(m, cb, H - 8.6, H, true);
        addRegion(m, {cb, d}, H - 8.6, true);
        addWalls(m, d, 0, H - 8.6, true);
    }
    for (double x : {60.0, 100.0}) {
        const Loop d = circleLoop(x, 25, 3.3, 96);
        top.push_back(circleLoop(x, 25, 6, 96));
        bottom.push_back(d);
        addConeWall(m, x, 25, 3.3, H - 2.7, 6, H);
        addWalls(m, d, 0, H - 2.7, true);
    }
    for (double x : {60.0, 100.0}) {
        const Loop d = circleLoop(x, 75, 5, 96);
        top.push_back(circleLoop(x, 75, 5.5, 96));
        addConeWall(m, x, 75, 5, H - 0.5, 5.5, H);
        addWalls(m, d, H - 20, H - 0.5, true);
        addRegion(m, {d}, H - 20, true);
    }
    addRegion(m, top, H, true);
    addRegion(m, bottom, 0, false);
    addWalls(m, outer, 0, H, false);
    return m;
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
    case TestPart::MoldPlate:
        m = moldPlate();
        m.name = QStringLiteral("test_kalip_plakasi");
        break;
    case TestPart::TSlotPlate: m = tSlotPlate(); m.name = QStringLiteral("test_t_kanal"); break;
    case TestPart::BoltPlate: m = boltPlate(); m.name = QStringLiteral("test_civata_plakasi"); break;
    case TestPart::Core: {
        // 15 mm taban plakası üstünde 7° eğimli, R8 köşeli maça; üstü kubbe, yanında 25 mm'lik basamak
        const double base = 15, coreTop = 42, slope = std::tan(7.0 * 3.14159265358979323846 / 180.0);
        m = heightfieldSolid(160, 120, res, [=](double x, double y) {
            const double d = roundedRectDist(x, y, 75, 60, 45, 35, 8);  // maça tabanı 90x70
            double z = base;
            if (d < 0) {
                const double wall = base + (-d) / slope;  // eğimli duvar
                const double dx = (x - 75) / 45.0, dy = (y - 60) / 35.0;
                const double dome = coreTop + 8.0 * std::max(0.0, 1.0 - dx * dx - dy * dy);  // kubbe
                z = std::min(wall, dome);
            }
            // Sağda basamak (dikdörtgen ada, dik duvar)
            if (x >= 132 && x <= 152 && y >= 20 && y <= 100) z = std::max(z, 25.0);
            return z;
        });
        m.name = QStringLiteral("test_maca");
        break;
    }
    }
    return m;
}

Mesh makeRevisedMoldPlate() {
    Mesh m = moldPlate(true);
    m.name = QStringLiteral("test_kalip_plakasi_rev_b");
    return m;
}
