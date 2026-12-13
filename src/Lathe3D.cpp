#include "Lathe3D.h"

#include <cmath>

namespace lathe {

namespace {
constexpr double kPi3 = 3.14159265358979323846;

void addTri(Mesh &m, const QVector3D &a, const QVector3D &b, const QVector3D &c) {
    if ((b - a).lengthSquared() < 1e-12f || (c - a).lengthSquared() < 1e-12f || (c - b).lengthSquared() < 1e-12f) return;
    Triangle t;
    t.v[0] = a; t.v[1] = b; t.v[2] = c;
    const QVector3D n = QVector3D::crossProduct(b - a, c - a);
    t.normal = n.isNull() ? QVector3D(0, 0, 1) : n.normalized();
    m.triangles.push_back(t);
}

void addQuad(Mesh &m, const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &d) {
    addTri(m, a, b, c);
    addTri(m, a, c, d);
}

// Kutu (dünya koordinatında eksenlere paralel değil): merkez, üç kenar vektörü (yarım)
void addBox(Mesh &m, const QVector3D &c, const QVector3D &ex, const QVector3D &ey, const QVector3D &ez) {
    QVector3D p[8];
    for (int i = 0; i < 8; ++i) p[i] = c + ((i & 1) ? ex : -ex) + ((i & 2) ? ey : -ey) + ((i & 4) ? ez : -ez);
    addQuad(m, p[0], p[2], p[3], p[1]);
    addQuad(m, p[4], p[5], p[7], p[6]);
    addQuad(m, p[0], p[1], p[5], p[4]);
    addQuad(m, p[2], p[6], p[7], p[3]);
    addQuad(m, p[0], p[4], p[6], p[2]);
    addQuad(m, p[1], p[3], p[7], p[5]);
}

// Silindir (eksen dünya X), x0..x1, yarıçap r0 (iç) .. r1 (dış)
void addTube(Mesh &m, double x0, double x1, double r0, double r1, int n) {
    for (int k = 0; k < n; ++k) {
        const double t0 = 2 * kPi3 * k / n, t1 = 2 * kPi3 * (k + 1) / n;
        auto P = [](double x, double r, double t) { return latheToWorld(x, r * std::cos(t), r * std::sin(t)); };
        addQuad(m, P(x0, r1, t0), P(x0, r1, t1), P(x1, r1, t1), P(x1, r1, t0));
        if (r0 > 1e-6) addQuad(m, P(x0, r0, t0), P(x1, r0, t0), P(x1, r0, t1), P(x0, r0, t1));
        addQuad(m, P(x1, r0, t0), P(x1, r1, t0), P(x1, r1, t1), P(x1, r0, t1));
        addQuad(m, P(x0, r0, t0), P(x0, r0, t1), P(x0, r1, t1), P(x0, r1, t0));
    }
}
}  // namespace

Mesh modelToWorld(const Mesh &model, const Profile &p) {
    Mesh out;
    out.name = model.name;
    out.triangles.reserve(model.triangles.size());
    const int a = std::clamp(p.axis, 0, 2), u = (a + 1) % 3, v = (a + 2) % 3;
    const double sgn = p.frontAtMax ? 1.0 : -1.0;
    // (a, u, v) -> (z, rx, ry) çift permütasyon, z işareti sgn; dünya (z, ry, rx) tek: toplam -sgn
    const bool flip = sgn > 0;
    for (const Triangle &t : model.triangles) {
        Triangle w = t;
        for (int i = 0; i < 3; ++i) {
            const QVector3D &q = t.v[i];
            w.v[i] = latheToWorld(sgn * (q[a] - p.frontCoord), q[u] - p.centerA, q[v] - p.centerB);
        }
        if (flip) std::swap(w.v[1], w.v[2]);
        const QVector3D n = QVector3D::crossProduct(w.v[1] - w.v[0], w.v[2] - w.v[0]);
        w.normal = n.isNull() ? QVector3D(0, 0, 1) : n.normalized();
        w.face = t.face;
        out.triangles.push_back(w);
    }
    return out;
}

Mesh revolvedToWorld(const Mesh &m) {
    Mesh out;
    out.name = m.name;
    out.triangles.reserve(m.triangles.size());
    for (const Triangle &t : m.triangles) {
        Triangle w;
        for (int i = 0; i < 3; ++i) w.v[i] = latheToWorld(t.v[i].z(), t.v[i].x(), t.v[i].y());
        std::swap(w.v[1], w.v[2]);  // (x, y, z) -> (z, y, x) tek permütasyon
        const QVector3D n = QVector3D::crossProduct(w.v[1] - w.v[0], w.v[2] - w.v[0]);
        w.normal = n.isNull() ? QVector3D(0, 0, 1) : n.normalized();
        out.triangles.push_back(w);
    }
    return out;
}

Mesh revolveRegion(const std::vector<Poly> &region, int segments) {
    Mesh m;
    const int N = std::max(8, segments);
    std::vector<double> cs(N + 1), sn(N + 1);
    for (int k = 0; k <= N; ++k) { cs[k] = std::cos(2 * kPi3 * k / N); sn[k] = std::sin(2 * kPi3 * k / N); }
    for (const Poly &poly : region) {
        if (poly.size() < 3) continue;
        for (size_t i = 0; i < poly.size(); ++i) {
            const QPointF a = poly[i], b = poly[(i + 1) % poly.size()];
            if (std::abs(a.x() - b.x()) < 1e-9 && std::abs(a.y() - b.y()) < 1e-9) continue;
            const double ra = std::max(0.0, a.y()), rb = std::max(0.0, b.y());
            if (ra < 1e-9 && rb < 1e-9) continue;
            for (int k = 0; k < N; ++k) {
                const QVector3D a0 = latheToWorld(a.x(), ra * cs[k], ra * sn[k]), a1 = latheToWorld(a.x(), ra * cs[k + 1], ra * sn[k + 1]);
                const QVector3D b0 = latheToWorld(b.x(), rb * cs[k], rb * sn[k]), b1 = latheToWorld(b.x(), rb * cs[k + 1], rb * sn[k + 1]);
                addTri(m, a0, b1, b0);
                addTri(m, a0, a1, b1);
            }
        }
    }
    return m;
}

Mesh chuckMesh(const Stock &s) {
    Mesh m;
    const double R = s.diameter / 2;
    const double zc = s.chuckZ();                    // çene önü
    const double zBack = s.faceAllow - s.length - 4;   // kütük arkası
    const double bodyR = R + std::max(22.0, 0.55 * R);
    const double jawLen = std::max(8.0, zc - zBack);
    // gövde (çenelerin arkasında)
    addTube(m, zBack - std::max(30.0, 0.5 * bodyR), zBack, std::min(R * 0.6, 25.0), bodyR, 72);
    // üç çene: yarıçap yönünde basamaklı bloklar
    for (int j = 0; j < 3; ++j) {
        const double t = 2 * kPi3 * j / 3 + kPi3 / 2;
        const QVector3D rad = latheToWorld(0, std::cos(t), std::sin(t));
        const QVector3D tan = latheToWorld(0, -std::sin(t), std::cos(t));
        const QVector3D ax(1, 0, 0);
        const double h1 = std::max(6.0, std::min(30.0, bodyR - R - 6));
        const double w = std::clamp(R * 0.45, 12.0, 28.0);
        // ön basamak (parçayı tutan)
        addBox(m, ax * float(zBack + jawLen / 2) + rad * float(R + h1 / 2), ax * float(jawLen / 2), rad * float(h1 / 2), tan * float(w / 2));
        // arka basamak (daha yüksek, kısa)
        const double h2 = h1 + 14;
        const double l2 = std::max(6.0, jawLen * 0.45);
        addBox(m, ax * float(zBack + l2 / 2) + rad * float(R + h1 + 7), ax * float(l2 / 2), rad * 7.0f, tan * float(w / 2));
        Q_UNUSED(h2);
    }
    return m;
}

void appendColored(Mesh &dst, const Mesh &src, const QVector3D &color) {
    if (dst.colors.size() != dst.triangles.size()) dst.colors.assign(dst.triangles.size(), QVector3D(0.62f, 0.68f, 0.76f));
    dst.triangles.insert(dst.triangles.end(), src.triangles.begin(), src.triangles.end());
    dst.colors.insert(dst.colors.end(), src.triangles.size(), color);
}

std::vector<std::pair<QVector3D, QVector3D>> stockWire(const Stock &s, int segments) {
    std::vector<std::pair<QVector3D, QVector3D>> out;
    const double z1 = s.faceAllow, z0 = s.faceAllow - s.length;
    const double R = s.diameter / 2, r0 = std::max(0.0, s.boreDia / 2);
    const int N = std::max(12, segments);
    for (int k = 0; k < N; ++k) {
        const double t0 = 2 * kPi3 * k / N, t1 = 2 * kPi3 * (k + 1) / N;
        for (double z : {z0, z1}) {
            out.emplace_back(latheToWorld(z, R * std::cos(t0), R * std::sin(t0)), latheToWorld(z, R * std::cos(t1), R * std::sin(t1)));
            if (r0 > 1e-6) out.emplace_back(latheToWorld(z, r0 * std::cos(t0), r0 * std::sin(t0)), latheToWorld(z, r0 * std::cos(t1), r0 * std::sin(t1)));
        }
    }
    for (int k = 0; k < 4; ++k) {
        const double t = kPi3 / 2 * k;
        out.emplace_back(latheToWorld(z0, R * std::cos(t), R * std::sin(t)), latheToWorld(z1, R * std::cos(t), R * std::sin(t)));
    }
    return out;
}

}  // namespace lathe
