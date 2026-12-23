#include "MachineParts.h"

#include <algorithm>
#include <cmath>

namespace machine {
namespace {
constexpr double kPi = 3.14159265358979323846;
QVector3D V(double x, double y, double z) { return QVector3D(float(x), float(y), float(z)); }
}  // namespace

void rbox(MeshBuild &b, const QVector3D &c, const QVector3D &s, float r, const QVector3D &col) {
    r = std::min({r, s.x() * 0.49f, s.y() * 0.49f, s.z() * 0.49f});
    if (r <= 0.05f) { b.box(c, s, col); return; }
    // Küre, sekizde birlik parçaları kutunun köşelerine itilerek açılır: tek ağ, bütün kenarlar yumuşak
    constexpr int seg = 4;  // çeyrek daire başına
    const QVector3D h = s * 0.5f - QVector3D(r, r, r);
    struct P { QVector3D p, n; };
    std::vector<std::vector<P>> ring;
    for (int half = 0; half < 2; ++half)
        for (int i = 0; i <= seg; ++i) {
            const double lat = (half ? 0 : -kPi / 2) + kPi / 2 * i / seg;
            std::vector<P> row;
            for (int q = 0; q < 4; ++q)
                for (int k = 0; k <= seg; ++k) {
                    const double a = kPi / 2 * (q + double(k) / seg);
                    const QVector3D n = V(std::cos(lat) * std::cos(a), std::cos(lat) * std::sin(a), std::sin(lat));
                    const QVector3D o((q == 0 || q == 3) ? h.x() : -h.x(), q < 2 ? h.y() : -h.y(), half ? h.z() : -h.z());
                    row.push_back({c + o + n * r, n});
                }
            row.push_back(row.front());
            ring.push_back(std::move(row));
        }
    for (size_t i = 0; i + 1 < ring.size(); ++i)
        for (size_t k = 0; k + 1 < ring[i].size(); ++k) {
            const P &a = ring[i][k], &d = ring[i][k + 1], &e = ring[i + 1][k + 1], &f = ring[i + 1][k];
            b.tri(a.p, d.p, e.p, a.n, d.n, e.n, col);
            b.tri(a.p, e.p, f.p, a.n, e.n, f.n, col);
        }
    for (int t = 0; t < 2; ++t) {
        const float z = t ? s.z() / 2 : -s.z() / 2;
        const QVector3D n(0, 0, t ? 1 : -1), p0 = c + QVector3D(-h.x(), -h.y(), z), p1 = c + QVector3D(h.x(), -h.y(), z), p2 = c + QVector3D(h.x(), h.y(), z), p3 = c + QVector3D(-h.x(), h.y(), z);
        b.tri(p0, p1, p2, n, n, n, col);
        b.tri(p0, p2, p3, n, n, n, col);
    }
}

void tube(MeshBuild &b, const std::vector<QVector3D> &pts, double r, const QVector3D &col, bool ribbed) {
    if (pts.size() < 2) return;
    std::vector<QVector3D> c;  // Catmull-Rom
    const int n = int(pts.size());
    auto at = [&](int i) { return pts[size_t(std::clamp(i, 0, n - 1))]; };
    float len = 0;
    for (int i = 0; i + 1 < n; ++i) len += (pts[size_t(i + 1)] - pts[size_t(i)]).length();
    const int per = ribbed ? std::clamp(int(len / (n - 1) / (r * 0.45)), 8, 90) : 10;
    for (int i = 0; i + 1 < n; ++i)
        for (int k = 0; k < per; ++k) {
            const float t = float(k) / per, t2 = t * t, t3 = t2 * t;
            c.push_back((at(i) * 2 + (at(i + 1) - at(i - 1)) * t + (at(i - 1) * 2 - at(i) * 5 + at(i + 1) * 4 - at(i + 2)) * t2 + (at(i) * 3 - at(i - 1) - at(i + 1) * 3 + at(i + 2)) * t3) * 0.5f);
        }
    c.push_back(pts.back());
    constexpr int seg = 14;
    QVector3D side(0.31f, 0.92f, 0.23f);
    std::vector<QVector3D> pp, pn;
    for (size_t i = 0; i < c.size(); ++i) {
        const QVector3D d = (c[std::min(i + 1, c.size() - 1)] - c[i ? i - 1 : 0]).normalized();
        const QVector3D u = QVector3D::crossProduct(d, side).normalized(), w = QVector3D::crossProduct(u, d).normalized();
        side = w;
        const float rr = float(r) * (ribbed && i % 2 ? 0.86f : 1.0f);
        std::vector<QVector3D> qp, qn;
        for (int k = 0; k <= seg; ++k) {
            const double a = 2 * kPi * k / seg;
            const QVector3D m = u * float(std::cos(a)) + w * float(std::sin(a));
            qp.push_back(c[i] + m * rr);
            qn.push_back(m);
        }
        if (i)
            for (int k = 0; k < seg; ++k) {
                b.tri(pp[k], pp[k + 1], qp[k + 1], pn[k], pn[k + 1], qn[k + 1], col);
                b.tri(pp[k], qp[k + 1], qp[k], pn[k], qn[k + 1], qn[k], col);
            }
        pp = std::move(qp);
        pn = std::move(qn);
    }
}

void capScrew(MeshBuild &b, double x, double y, double z, double r, const QVector3D &col) {
    const QMatrix4x4 keep = b.xf;
    b.xf.translate(float(x), float(y), float(z));
    const double h = r * 0.95;
    b.revolve({{r, 0}, {r, h * 0.85}, {r * 0.9, h}, {r * 0.58, h}}, 20, col);
    b.revolve({{r * 0.58, h}, {r * 0.5, h * 0.35}, {0, h * 0.35}}, 6, matte(0.03f, 0.03f, 0.035f));
    b.xf = keep;
}

void teleCover(MeshBuild &b, double x0, double x1, double width, double top, int steps, double skirt) {
    const QVector3D sac = ground(0.80f, 0.82f, 0.845f), wiper = matte(0.07f, 0.07f, 0.08f);
    const double dir = x1 > x0 ? 1 : -1, L = std::abs(x1 - x0) / steps;
    for (int i = 0; i < steps; ++i) {
        const double a = x0 + dir * L * i, e = a + dir * L, z = top - i * 7.0, w = width - i * 14.0;
        // hafif sırtlı üst sac, yan etekler, uçta sıyırıcı lastik
        const std::vector<QPointF> prof{{-w / 2, z - skirt}, {-w / 2, z - 9}, {-w / 2 + 7, z - 2}, {0, z}, {w / 2 - 7, z - 2}, {w / 2, z - 9}, {w / 2, z - skirt}};
        for (size_t k = 0; k + 1 < prof.size(); ++k) {
            const QPointF &p = prof[k], &q = prof[k + 1];
            QVector3D n = V(0, -(q.y() - p.y()), q.x() - p.x()).normalized();
            const QVector3D A = V(a, p.x(), p.y()), B = V(e, p.x(), p.y()), C = V(e, q.x(), q.y()), D = V(a, q.x(), q.y());
            b.tri(A, B, C, n, n, n, sac);
            b.tri(A, C, D, n, n, n, sac);
        }
        const double low = z - 7.0 - 3.0;
        b.box(V(e + dir * 1.5, 0, (z + low) / 2 - 1), V(3, w - 14, z - low - 1), wiper);
        for (int s = -1; s <= 1; s += 2) b.box(V(e + dir * 1.5, s * (w / 2 - 4), z - skirt / 2 - 5), V(3, 8, skirt - 10), wiper);
    }
}

void wall(MeshBuild &b, const QVector3D &o, const QVector3D &u, const QVector3D &v, const QVector3D &col) {
    const QVector3D n = QVector3D::crossProduct(u, v).normalized();
    b.tri(o, o + u, o + u + v, n, n, n, col);
    b.tri(o, o + u + v, o + v, n, n, n, col);
}

void fixWinding(Mesh &m) {
    if (m.vnormals.size() != m.triangles.size() * 3) return;
    for (size_t i = 0; i < m.triangles.size(); ++i) {
        Triangle &t = m.triangles[i];
        const QVector3D n = m.vnormals[i * 3] + m.vnormals[i * 3 + 1] + m.vnormals[i * 3 + 2];
        if (QVector3D::dotProduct(QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]), n) >= 0) continue;
        std::swap(t.v[1], t.v[2]);
        std::swap(m.vnormals[i * 3 + 1], m.vnormals[i * 3 + 2]);
        t.normal = -t.normal;
    }
}

}  // namespace machine
