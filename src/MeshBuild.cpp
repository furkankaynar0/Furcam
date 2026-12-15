#include "MeshBuild.h"

#include <algorithm>
#include <cmath>

namespace {
QVector3D mapN(const QMatrix4x4 &xf, const QVector3D &n) {
    const QVector3D q = xf.mapVector(n);
    return q.isNull() ? QVector3D(0, 0, 1) : q.normalized();
}
double area2(const std::vector<QPointF> &p) {
    double a = 0;
    for (size_t i = 0; i < p.size(); ++i) {
        const QPointF &u = p[i], &v = p[(i + 1) % p.size()];
        a += u.x() * v.y() - v.x() * u.y();
    }
    return a;
}
}  // namespace

std::vector<int> triangulatePolygon(const std::vector<QPointF> &poly) {
    std::vector<int> out;
    const int n = int(poly.size());
    if (n < 3) return out;
    std::vector<int> idx(n);
    const bool ccw = area2(poly) > 0;
    for (int i = 0; i < n; ++i) idx[i] = ccw ? i : n - 1 - i;
    auto cross = [](const QPointF &a, const QPointF &b, const QPointF &c) { return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x()); };
    int guard = 0;
    while (idx.size() > 3 && guard++ < 10000) {
        bool cut = false;
        const int m = int(idx.size());
        for (int i = 0; i < m; ++i) {
            const int ia = idx[(i + m - 1) % m], ib = idx[i], ic = idx[(i + 1) % m];
            const QPointF &a = poly[ia], &b = poly[ib], &c = poly[ic];
            if (cross(a, b, c) <= 1e-12) continue;
            bool inside = false;
            for (int k : idx) {
                if (k == ia || k == ib || k == ic) continue;
                const QPointF &p = poly[k];
                if (cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0) { inside = true; break; }
            }
            if (inside) continue;
            out.insert(out.end(), {ia, ib, ic});
            idx.erase(idx.begin() + i);
            cut = true;
            break;
        }
        if (!cut) break;  // bozuk çokgen: kalanı yelpaze
    }
    for (size_t i = 1; i + 1 < idx.size(); ++i) out.insert(out.end(), {idx[0], idx[i], idx[i + 1]});
    return out;
}

void MeshBuild::tri(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &col) {
    const QVector3D A = xf.map(a), B = xf.map(b), C = xf.map(c);
    QVector3D n = QVector3D::crossProduct(B - A, C - A);
    if (n.lengthSquared() < 1e-14f) return;
    n.normalize();
    Triangle t;
    t.v[0] = A; t.v[1] = B; t.v[2] = C;
    t.normal = n;
    m_m.triangles.push_back(t);
    m_m.colors.push_back(col);
    m_m.vnormals.insert(m_m.vnormals.end(), {n, n, n});
}

void MeshBuild::tri(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &na, const QVector3D &nb, const QVector3D &nc, const QVector3D &col) {
    const QVector3D A = xf.map(a), B = xf.map(b), C = xf.map(c);
    QVector3D n = QVector3D::crossProduct(B - A, C - A);
    if (n.lengthSquared() < 1e-14f) return;
    Triangle t;
    t.v[0] = A; t.v[1] = B; t.v[2] = C;
    t.normal = n.normalized();
    m_m.triangles.push_back(t);
    m_m.colors.push_back(col);
    m_m.vnormals.insert(m_m.vnormals.end(), {mapN(xf, na), mapN(xf, nb), mapN(xf, nc)});
}

void MeshBuild::quad(const QVector3D &a, const QVector3D &b, const QVector3D &c, const QVector3D &d, const QVector3D &col) {
    tri(a, b, c, col);
    tri(a, c, d, col);
}

void MeshBuild::box(const QVector3D &c, const QVector3D &s, const QVector3D &col) {
    const QVector3D h = s * 0.5f;
    QVector3D p[8];
    for (int i = 0; i < 8; ++i) p[i] = c + QVector3D((i & 1) ? h.x() : -h.x(), (i & 2) ? h.y() : -h.y(), (i & 4) ? h.z() : -h.z());
    quad(p[0], p[2], p[3], p[1], col);  // -Z
    quad(p[4], p[5], p[7], p[6], col);  // +Z
    quad(p[0], p[1], p[5], p[4], col);  // -Y
    quad(p[2], p[6], p[7], p[3], col);  // +Y
    quad(p[0], p[4], p[6], p[2], col);  // -X
    quad(p[1], p[3], p[7], p[5], col);  // +X
}

void MeshBuild::cbox(const QVector3D &c, const QVector3D &s, float ch, const QVector3D &col) {
    ch = std::min({ch, s.x() * 0.45f, s.y() * 0.45f, s.z() * 0.45f});
    if (ch <= 0.01f) { box(c, s, col); return; }
    // XY kesiti pahlı sekizgen, Z yönünde üst ve alt pah
    const float hx = s.x() / 2, hy = s.y() / 2, hz = s.z() / 2;
    auto ring = [&](float inset) {
        const float x = hx - inset, y = hy - inset, k = std::max(0.0f, ch - inset);
        return std::vector<QPointF>{{x - k, -y}, {x, -y + k}, {x, y - k}, {x - k, y}, {-x + k, y}, {-x, y - k}, {-x, -y + k}, {-x + k, -y}};
    };
    const std::vector<QPointF> outer = ring(0), inner = ring(ch);
    const QVector3D o = c;
    auto P = [&](const QPointF &q, float z) { return o + QVector3D(float(q.x()), float(q.y()), z); };
    const int n = 8;
    for (int i = 0; i < n; ++i) {
        const int j = (i + 1) % n;
        quad(P(outer[i], -hz + ch), P(outer[j], -hz + ch), P(outer[j], hz - ch), P(outer[i], hz - ch), col);
        quad(P(outer[i], hz - ch), P(outer[j], hz - ch), P(inner[j], hz), P(inner[i], hz), col);
        quad(P(inner[i], -hz), P(inner[j], -hz), P(outer[j], -hz + ch), P(outer[i], -hz + ch), col);
    }
    for (int k = 0; k < 2; ++k) {
        const float z = k ? hz : -hz;
        const auto tr = triangulatePolygon(inner);
        for (size_t t = 0; t + 2 < tr.size(); t += 3) {
            const QVector3D a = P(inner[tr[t]], z), b = P(inner[tr[t + 1]], z), d = P(inner[tr[t + 2]], z);
            if (k) tri(a, b, d, col);
            else tri(a, d, b, col);
        }
    }
}

void MeshBuild::revolve(const std::vector<QPointF> &prof, int seg, const QVector3D &col, double a0, double a1) {
    seg = std::max(6, seg);
    const bool full = std::abs(a1 - a0 - 6.283185307179586) < 1e-9;
    for (size_t k = 0; k + 1 < prof.size(); ++k) {
        const double r0 = std::max(0.0, prof[k].x()), z0 = prof[k].y(), r1 = std::max(0.0, prof[k + 1].x()), z1 = prof[k + 1].y();
        if (std::abs(r0 - r1) < 1e-9 && std::abs(z0 - z1) < 1e-9) continue;
        // profil kenarının normali (r, z) düzleminde: (dz, -dr) dışa doğru (profil aşağıdan yukarı, eksen solda)
        double nr = z1 - z0, nz = -(r1 - r0);
        const double L = std::hypot(nr, nz);
        nr /= L; nz /= L;
        for (int s = 0; s < seg; ++s) {
            const double t0 = a0 + (a1 - a0) * s / seg, t1 = a0 + (a1 - a0) * (s + 1) / seg;
            const double c0 = std::cos(t0), s0 = std::sin(t0), c1 = std::cos(t1), s1 = std::sin(t1);
            const QVector3D A(float(r0 * c0), float(r0 * s0), float(z0)), B(float(r0 * c1), float(r0 * s1), float(z0));
            const QVector3D C(float(r1 * c1), float(r1 * s1), float(z1)), D(float(r1 * c0), float(r1 * s0), float(z1));
            const QVector3D n0(float(nr * c0), float(nr * s0), float(nz)), n1(float(nr * c1), float(nr * s1), float(nz));
            if (r0 > 1e-9) tri(A, B, C, n0, n1, n1, col);
            if (r1 > 1e-9) tri(A, C, D, n0, n1, n0, col);
        }
    }
    Q_UNUSED(full);
}

void MeshBuild::cyl(double r, double z0, double z1, int seg, const QVector3D &col, bool caps) {
    if (caps) revolve({{0, z0}, {r, z0}, {r, z1}, {0, z1}}, seg, col);
    else revolve({{r, z0}, {r, z1}}, seg, col);
}

void MeshBuild::polygon(const std::vector<QPointF> &poly, double z, bool flip, const QVector3D &col) {
    const auto tr = triangulatePolygon(poly);
    for (size_t t = 0; t + 2 < tr.size(); t += 3) {
        const QVector3D a(float(poly[tr[t]].x()), float(poly[tr[t]].y()), float(z));
        const QVector3D b(float(poly[tr[t + 1]].x()), float(poly[tr[t + 1]].y()), float(z));
        const QVector3D c(float(poly[tr[t + 2]].x()), float(poly[tr[t + 2]].y()), float(z));
        if (flip) tri(a, c, b, col);
        else tri(a, b, c, col);
    }
}

void MeshBuild::prism(const std::vector<QPointF> &polyIn, double z0, double z1, const QVector3D &col) {
    if (polyIn.size() < 3) return;
    std::vector<QPointF> poly = polyIn;
    if (area2(poly) < 0) std::reverse(poly.begin(), poly.end());
    polygon(poly, z1, false, col);
    polygon(poly, z0, true, col);
    for (size_t i = 0; i < poly.size(); ++i) {
        const QPointF &a = poly[i], &b = poly[(i + 1) % poly.size()];
        quad(QVector3D(float(a.x()), float(a.y()), float(z0)), QVector3D(float(b.x()), float(b.y()), float(z0)), QVector3D(float(b.x()), float(b.y()), float(z1)),
             QVector3D(float(a.x()), float(a.y()), float(z1)), col);
    }
}
