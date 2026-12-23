#include "Measure.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <unordered_map>

namespace measure {
namespace {
constexpr double kDeg = 180.0 / 3.14159265358979323846;
using V = std::array<double, 3>;
V v(const QVector3D &q) { return {q.x(), q.y(), q.z()}; }
V operator-(const V &a, const V &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V operator+(const V &a, const V &b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V operator*(const V &a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
double dot(const V &a, const V &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
V cross(const V &a, const V &b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len(const V &a) { return std::sqrt(dot(a, a)); }
V unit(const V &a) { const double l = len(a); return l > 1e-15 ? a * (1 / l) : V{0, 0, 1}; }
QVector3D q(const V &a) { return QVector3D(float(a[0]), float(a[1]), float(a[2])); }

QString num(double x, int d = 3) {
    QString s = QString::number(x, 'f', d);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) {
        const bool dotEnd = s.endsWith('.');
        s.chop(1);
        if (dotEnd) break;
    }
    return s == QLatin1String("-0") ? QStringLiteral("0") : s.replace('.', ',');
}
QString mm(double x) { return num(x) + QStringLiteral(" mm"); }

// n bilinmeyenli doğrusal en küçük kareler (normal denklemler, pivotlu eleme)
template <int N>
bool solve(std::array<std::array<double, N + 1>, N> m, std::array<double, N> &x) {
    for (int c = 0; c < N; ++c) {
        int p = c;
        for (int r = c + 1; r < N; ++r) if (std::abs(m[r][c]) > std::abs(m[p][c])) p = r;
        if (std::abs(m[p][c]) < 1e-12) return false;
        std::swap(m[p], m[c]);
        for (int r = 0; r < N; ++r) {
            if (r == c) continue;
            const double k = m[r][c] / m[c][c];
            for (int j = c; j <= N; ++j) m[r][j] -= k * m[c][j];
        }
    }
    for (int i = 0; i < N; ++i) x[i] = m[i][N] / m[i][i];
    return true;
}

struct Round { bool ok = false; bool sphere = false; V axis{0, 0, 1}, c{0, 0, 0}; double r = 0, err = 0; };

// Eksen yönü bilinen silindir: noktalar eksene dik düzlemde daireye oturtulur
Round fitCylinder(const std::vector<V> &pts, const V &axis) {
    Round o;
    o.axis = axis;
    const V e = std::abs(axis[0]) < 0.9 ? V{1, 0, 0} : V{0, 1, 0};
    const V ux = unit(cross(axis, e)), uy = cross(axis, ux), o0 = pts.front();
    std::array<std::array<double, 4>, 3> m{};
    for (const V &p : pts) {
        const V d = p - o0;
        const double x = dot(d, ux), y = dot(d, uy), row[3] = {x, y, 1}, rhs = -(x * x + y * y);
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) m[size_t(i)][size_t(j)] += row[i] * row[j];
            m[size_t(i)][3] += row[i] * rhs;
        }
    }
    std::array<double, 3> s{};
    if (!solve<3>(m, s)) return o;
    const double cx = -s[0] / 2, cy = -s[1] / 2, r2 = cx * cx + cy * cy - s[2];
    if (!(r2 > 0)) return o;
    o.r = std::sqrt(r2);
    o.c = o0 + ux * cx + uy * cy;
    for (const V &p : pts) {
        const V d = p - o.c;
        o.err = std::max(o.err, std::abs(len(d - axis * dot(d, axis)) - o.r));
    }
    o.ok = o.r < 5000;
    return o;
}
Round fitSphere(const std::vector<V> &pts) {
    Round o;
    o.sphere = true;
    const V o0 = pts.front();
    std::array<std::array<double, 5>, 4> m{};
    for (const V &p : pts) {
        const V d = p - o0;
        const double row[4] = {d[0], d[1], d[2], 1}, rhs = -dot(d, d);
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) m[size_t(i)][size_t(j)] += row[i] * row[j];
            m[size_t(i)][4] += row[i] * rhs;
        }
    }
    std::array<double, 4> s{};
    if (!solve<4>(m, s)) return o;
    const V c{-s[0] / 2, -s[1] / 2, -s[2] / 2};
    const double r2 = dot(c, c) - s[3];
    if (!(r2 > 0)) return o;
    o.r = std::sqrt(r2);
    o.c = o0 + c;
    for (const V &p : pts) o.err = std::max(o.err, std::abs(len(p - o.c) - o.r));
    o.ok = o.r < 5000;
    return o;
}
double offAxis(const Round &f, const V &p) {
    const V d = p - f.c;
    return f.sphere ? len(d) : len(d - f.axis * dot(d, f.axis));
}
}  // namespace

int hitMesh(const Mesh &m, const QVector3D &o, const QVector3D &d, QVector3D &hit, int skip) {
    int best = -1;
    float bt = 1e30f;
    for (size_t i = 0; i < m.triangles.size(); ++i) {
        if (int(i) == skip) continue;
        const Triangle &t = m.triangles[i];
        const QVector3D e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0], pv = QVector3D::crossProduct(d, e2);
        const float det = QVector3D::dotProduct(e1, pv);
        if (std::abs(det) < 1e-12f) continue;
        const QVector3D tv = o - t.v[0];
        const float u = QVector3D::dotProduct(tv, pv) / det;
        if (u < 0 || u > 1) continue;
        const QVector3D qv = QVector3D::crossProduct(tv, e1);
        const float w = QVector3D::dotProduct(d, qv) / det;
        if (w < 0 || u + w > 1) continue;
        const float tt = QVector3D::dotProduct(e2, qv) / det;
        if (tt > 1e-3f && tt < bt) bt = tt, best = int(i);
    }
    if (best >= 0) hit = o + d * bt;
    return best;
}

void Finder::build() {
    const auto &T = m_mesh->triangles;
    m_next.assign(T.size() * 3, -1);
    struct Key { qint64 k[6]; bool operator==(const Key &o) const { return std::equal(k, k + 6, o.k); } };
    struct Hash { size_t operator()(const Key &a) const { size_t h = 1469598103934665603ull; for (qint64 x : a.k) h = (h ^ size_t(x)) * 1099511628211ull; return h; } };
    std::unordered_map<Key, int, Hash> open;
    open.reserve(T.size() * 2);
    auto key = [](const QVector3D &a, const QVector3D &b) {
        std::array<qint64, 3> x{std::llround(a.x() * 2000.0), std::llround(a.y() * 2000.0), std::llround(a.z() * 2000.0)};
        std::array<qint64, 3> y{std::llround(b.x() * 2000.0), std::llround(b.y() * 2000.0), std::llround(b.z() * 2000.0)};
        if (y < x) std::swap(x, y);
        return Key{{x[0], x[1], x[2], y[0], y[1], y[2]}};
    };
    for (size_t i = 0; i < T.size(); ++i)
        for (int e = 0; e < 3; ++e) {
            const Key k = key(T[i].v[e], T[i].v[(e + 1) % 3]);
            const auto it = open.find(k);
            if (it == open.end()) { open.emplace(k, int(i * 3) + e); continue; }
            if (it->second < 0) continue;
            m_next[i * 3 + size_t(e)] = it->second / 3;
            m_next[size_t(it->second)] = int(i);
            it->second = -1;
        }
}

Element Finder::at(int tri, const QVector3D &p) {
    Element el;
    el.p = p;
    if (!m_mesh || tri < 0 || tri >= int(m_mesh->triangles.size())) return el;
    if (m_next.empty()) build();
    const auto &T = m_mesh->triangles;
    auto normal = [&](int i) { const Triangle &t = T[size_t(i)]; return unit(cross(v(t.v[1]) - v(t.v[0]), v(t.v[2]) - v(t.v[0]))); };
    auto area = [&](int i) { const Triangle &t = T[size_t(i)]; return 0.5 * len(cross(v(t.v[1]) - v(t.v[0]), v(t.v[2]) - v(t.v[0]))); };
    auto grow = [&](int from, auto ok) {
        std::vector<int> list{from};
        std::set<int> seen{from};
        for (size_t k = 0; k < list.size() && list.size() < 60000; ++k)
            for (int e = 0; e < 3; ++e) {
                const int n = m_next[size_t(list[k]) * 3 + size_t(e)];
                if (n >= 0 && !seen.count(n) && ok(list[k], n)) seen.insert(n), list.push_back(n);
            }
        return list;
    };
    const V n0 = normal(tri), p0 = v(T[size_t(tri)].v[0]);
    // Aynı düzlemdeki bağlı üçgenler
    const std::vector<int> flat = grow(tri, [&](int, int n) {
        if (area(n) < 1e-9) return true;
        if (dot(normal(n), n0) < 0.999995) return false;
        for (const QVector3D &c : T[size_t(n)].v) if (std::abs(dot(v(c) - p0, n0)) > 0.004) return false;
        return true;
    });
    // Eğri yüzey: yumuşak kenarla komşu yüzler
    std::vector<int> side;
    for (int f : flat)
        for (int e = 0; e < 3; ++e) {
            const int n = m_next[size_t(f) * 3 + size_t(e)];
            if (n < 0 || area(n) < 1e-9 || std::find(flat.begin(), flat.end(), n) != flat.end()) continue;
            const double c = dot(normal(n), n0);
            if (c > 0.8 && c < 0.999995) side.push_back(n);
        }
    Round best;
    std::vector<int> bestTris;
    auto consider = [&](Round f, int n) {
        if (!f.ok) return;
        const double tol = 0.004 + 2e-4 * f.r;
        if (f.err > tol) return;
        std::vector<int> in = grow(tri, [&](int a, int b) {
            if (area(b) > 1e-9 && dot(normal(a), normal(b)) < 0.75) return false;
            for (const QVector3D &c : T[size_t(b)].v) if (std::abs(offAxis(f, v(c)) - f.r) > tol) return false;
            const Triangle &t = T[size_t(b)];
            const V m = (v(t.v[0]) + v(t.v[1]) + v(t.v[2])) * (1.0 / 3), d = m - f.c;
            const V rad = unit(f.sphere ? d : d - f.axis * dot(d, f.axis));
            return area(b) < 1e-9 || std::abs(dot(rad, normal(b))) > 0.9;
        });
        Q_UNUSED(n);
        // En az üç ayrı yüz yönü ve seçilen yüzün kendisi de yüzeyde olmalı (düz yüze teğet radüs silindir sayılmaz)
        std::vector<V> dirs;
        for (int i : in) {
            if (area(i) < 1e-9) continue;
            const V nn = normal(i);
            if (std::none_of(dirs.begin(), dirs.end(), [&](const V &x) { return dot(x, nn) > 0.99999; })) dirs.push_back(nn);
            if (dirs.size() > 3) break;
        }
        for (const QVector3D &c : T[size_t(tri)].v) if (std::abs(offAxis(f, v(c)) - f.r) > tol) return;
        if (dirs.size() < 3 || in.size() <= bestTris.size() + (f.sphere && !best.sphere ? bestTris.size() / 10 : 0)) return;
        best = f;
        bestTris = std::move(in);
    };
    for (size_t i = 0; i < side.size() && i < 8; ++i) {
        std::vector<V> pts;
        for (int f : {tri, side[i]}) for (const QVector3D &c : T[size_t(f)].v) pts.push_back(v(c));
        const V ax = cross(n0, normal(side[i]));
        if (len(ax) > 1e-4) consider(fitCylinder(pts, unit(ax)), side[i]);
        for (int e = 0; e < 3; ++e)
            if (const int n = m_next[size_t(side[i]) * 3 + size_t(e)]; n >= 0) for (const QVector3D &c : T[size_t(n)].v) pts.push_back(v(c));
        consider(fitSphere(pts), side[i]);
    }
    if (!bestTris.empty()) {
        // Bütün bölgeyle son oturtma
        std::vector<V> pts;
        for (int i : bestTris) for (const QVector3D &c : T[size_t(i)].v) pts.push_back(v(c));
        const Round f = best.sphere ? fitSphere(pts) : fitCylinder(pts, best.axis);
        if (f.ok && f.err < 0.02 + 5e-4 * f.r) best = f;
        el.kind = best.sphere ? Element::Sphere : Element::Cylinder;
        el.r = best.r;
        el.n = q(best.axis);
        double lo = 1e18, hi = -1e18;
        for (const V &c : pts) { const double t = dot(c - best.c, best.axis); lo = std::min(lo, t), hi = std::max(hi, t); }
        el.center = q(best.sphere ? best.c : best.c + best.axis * ((lo + hi) / 2));
        el.length = best.sphere ? 0 : hi - lo;
        const V d = v(p) - best.c;
        el.inner = dot(n0, best.sphere ? d : d - best.axis * dot(d, best.axis)) < 0;
        el.tris = std::move(bestTris);
        return el;
    }
    double total = 0;
    for (int f : flat) total += area(f);
    // Serbest yüzeyde tek küçük üçgen: düz yüzey denmez, nokta olarak alınır
    if (!side.empty() && flat.size() <= 2) {
        el.kind = Element::Point;
        return el;
    }
    el.kind = Element::Plane;
    el.n = q(n0);
    el.area = total;
    el.tris = flat;
    QVector3D back;
    if (hitMesh(*m_mesh, p, -el.n, back, tri) >= 0) el.thickness = (back - p).length();
    return el;
}

Result describe(const Element &e, const QVector3D &o, bool lathe) {
    Result r;
    const QVector3D g = e.p - o;
    auto pos = [&](const QVector3D &c) {
        return lathe ? QStringLiteral("Z %1   X %2   Y %3").arg(num(c.x()), num(c.z()), num(c.y())) : QStringLiteral("X %1   Y %2   Z %3").arg(num(c.x()), num(c.y()), num(c.z()));
    };
    switch (e.kind) {
    case Element::None: break;
    case Element::Point:
        r.title = QStringLiteral("Nokta");
        r.lines << pos(g);
        break;
    case Element::Plane: {
        r.title = QStringLiteral("Düz yüzey");
        const double h = std::abs(e.n.z());
        if (!lathe && h > 0.99999) r.lines << QStringLiteral("Z %1").arg(num(g.z()));
        else if (!lathe && h < 1e-4) r.lines << QStringLiteral("Dik duvar");
        else if (!lathe) r.lines << QStringLiteral("Yataya göre %1°").arg(num(std::acos(std::clamp(h, 0.0, 1.0)) * kDeg, 2));
        if (e.thickness > 0) r.lines << QStringLiteral("Arkasındaki et: %1").arg(mm(e.thickness));
        r.lines << QStringLiteral("Alan: %1 cm²").arg(num(e.area / 100, 2));
        if (e.thickness > 0) r.marks.push_back({e.p, e.p - e.n * float(e.thickness)}), r.label = mm(e.thickness);
        break;
    }
    case Element::Cylinder: {
        r.title = QStringLiteral("Ø%1").arg(num(2 * e.r));
        r.lines << QStringLiteral("%1, R %2").arg(e.inner ? QStringLiteral("İç silindir") : QStringLiteral("Dış silindir"), num(e.r)) << QStringLiteral("Boy: %1").arg(mm(e.length));
        const QVector3D c = e.center - o;
        if (!lathe && std::abs(e.n.z()) > 0.9999) r.lines << QStringLiteral("Merkez: X %1   Y %2").arg(num(c.x()), num(c.y()));
        else r.lines << QStringLiteral("Merkez: %1").arg(pos(c));
        const QVector3D d = e.p - e.center, rad = (d - e.n * QVector3D::dotProduct(d, e.n)).normalized() * float(e.r);
        const QVector3D foot = e.center + e.n * QVector3D::dotProduct(d, e.n);
        r.marks.push_back({foot - rad, foot + rad});
        r.label = r.title;
        break;
    }
    case Element::Sphere:
        r.title = QStringLiteral("Küre R%1").arg(num(e.r));
        r.lines << QStringLiteral("Ø%1").arg(num(2 * e.r)) << QStringLiteral("Merkez: %1").arg(pos(e.center - o));
        r.marks.push_back({e.center, e.p});
        r.label = QStringLiteral("R%1").arg(num(e.r));
        break;
    }
    return r;
}

Result between(const Element &a0, const Element &b0, bool lathe) {
    Result r;
    if (a0.kind == Element::None || b0.kind == Element::None) return r;
    Element a = a0, b = b0;
    if (int(a.kind) > int(b.kind)) std::swap(a, b);
    // Küre merkezi nokta gibi davranır
    auto anchor = [](const Element &e) { return e.kind == Element::Sphere ? e.center : e.p; };
    const bool pa = a.kind == Element::Point || a.kind == Element::Sphere, pb = b.kind == Element::Point || b.kind == Element::Sphere;
    auto delta = [&](const QVector3D &d) {
        r.lines << (lathe ? QStringLiteral("ΔZ %1   ΔX %2 (çapta %3)   ΔY %4").arg(num(std::abs(d.x())), num(std::abs(d.z())), num(2 * std::abs(d.z())), num(std::abs(d.y())))
                          : QStringLiteral("ΔX %1   ΔY %2   ΔZ %3").arg(num(std::abs(d.x())), num(std::abs(d.y())), num(std::abs(d.z()))));
    };
    auto mark = [&](const QVector3D &x, const QVector3D &y) {
        r.marks.push_back({x, y});
        r.title = r.label = mm((y - x).length());
    };
    const double c = std::clamp(double(std::abs(QVector3D::dotProduct(a.n, b.n))), 0.0, 1.0);
    const double ang = std::asin(std::clamp(double(QVector3D::crossProduct(a.n, b.n).length()), 0.0, 1.0)) * kDeg;  // eksenler / normaller arası, 0-90
    auto axisFoot = [](const Element &e, const QVector3D &p) { return e.center + e.n * QVector3D::dotProduct(p - e.center, e.n); };
    if (pa && pb) {
        mark(anchor(a), anchor(b));
        delta(anchor(b) - anchor(a));
        r.lines.prepend(a.kind == b.kind && a.kind == Element::Sphere ? QStringLiteral("Küre merkezleri arası") : QStringLiteral("İki nokta arası"));
    } else if (a.kind == Element::Plane && b.kind == Element::Plane) {
        if (ang < 0.05) {
            const float d = QVector3D::dotProduct(b.p - a.p, a.n);
            mark(a.p, a.p + a.n * d);
            r.lines << QStringLiteral("Paralel iki yüzey arası");
        } else {
            // Kama açısı: malzemenin (ya da boşluğun) iki yüz arasındaki açısı
            const double in = 180 - std::acos(std::clamp(double(QVector3D::dotProduct(a.n, b.n)), -1.0, 1.0)) * kDeg;
            r.title = QStringLiteral("%1°").arg(num(in, 2));
            r.label = r.title;
            r.lines << QStringLiteral("İki yüzey arası açı (bütünleyeni %1°)").arg(num(180 - in, 2));
            r.marks.push_back({a.p, b.p});
        }
    } else if (a.kind == Element::Cylinder && b.kind == Element::Cylinder) {
        if (ang < 0.05) {
            const QVector3D f = axisFoot(b, a.center);
            mark(a.center, f);
            const double d = (f - a.center).length();
            if (d < 0.0015) {
                r.title = QStringLiteral("Eş merkezli");
                r.label.clear();
                r.lines << QStringLiteral("Çap farkı %1, duvar %2").arg(mm(2 * std::abs(a.r - b.r)), mm(std::abs(a.r - b.r)));
            } else {
                r.lines << QStringLiteral("Eksenler arası (Ø%1 ve Ø%2)").arg(num(2 * a.r), num(2 * b.r));
                delta(f - a.center);
                if (d > a.r + b.r) r.lines << QStringLiteral("Aradaki en dar yer: %1").arg(mm(d - a.r - b.r));
            }
        } else {
            const QVector3D n = QVector3D::crossProduct(a.n, b.n).normalized();
            r.title = QStringLiteral("%1°").arg(num(ang, 2));
            r.label = r.title;
            r.lines << QStringLiteral("Eksenler arası açı") << QStringLiteral("Eksenlerin en yakın uzaklığı: %1").arg(mm(std::abs(QVector3D::dotProduct(b.center - a.center, n))));
            r.marks.push_back({a.center, b.center});
        }
    } else if (b.kind == Element::Plane || a.kind == Element::Plane) {
        const Element &pl = a.kind == Element::Plane ? a : b, &ot = a.kind == Element::Plane ? b : a;
        const QVector3D from = ot.kind == Element::Cylinder ? ot.center : anchor(ot);
        if (ot.kind == Element::Cylinder && c > 0.001) {
            const double t = 90 - ang;  // eksen ile yüzey arası
            r.title = QStringLiteral("%1°").arg(num(ang < 0.05 ? 90 : t, 2));
            r.label = r.title;
            r.lines << QStringLiteral("Eksen ile yüzey arası açı");
        } else {
            mark(from, from - pl.n * QVector3D::dotProduct(from - pl.p, pl.n));
            r.lines << (ot.kind == Element::Cylinder ? QStringLiteral("Eksenden yüzeye (Ø%1)").arg(num(2 * ot.r)) : QStringLiteral("Noktadan yüzeye dik"));
            if (ot.kind == Element::Cylinder) r.lines << QStringLiteral("Silindir kenarından: %1").arg(mm(std::abs((r.marks[0].second - r.marks[0].first).length() - ot.r)));
        }
    } else {  // nokta / küre ile silindir
        const Element &cy = a.kind == Element::Cylinder ? a : b, &pt = a.kind == Element::Cylinder ? b : a;
        const QVector3D f = axisFoot(cy, anchor(pt));
        mark(anchor(pt), f);
        r.lines << QStringLiteral("Noktadan eksene (Ø%1)").arg(num(2 * cy.r));
        delta(f - anchor(pt));
    }
    return r;
}

Pick2D pick2D(const Drawing2D &d, QPointF p, double tol) {
    Pick2D b;
    double best = tol;
    auto L = [](QPointF x) { return std::hypot(x.x(), x.y()); };
    // Önce uçlar ve merkezler, sonra çizgi / dairenin kendisi
    for (const Polyline2D &pl : d.items) {
        if (pl.isCircle) {
            if (const double k = L(pl.center - p); k < best) best = k, b = {true, pl.center, pl.diameter, 0, true, {}, {}};
            continue;
        }
        const size_t step = 1;
        for (size_t i = 0; i < pl.pts.size(); i += step) {
            // Yay noktaları uç sayılmaz: komşu iki doğru arasında belirgin köşe olmalı
            const size_t n = pl.pts.size();
            if (n > 2 && (pl.closed || (i > 0 && i + 1 < n))) {
                const QPointF u = pl.pts[i] - pl.pts[(i + n - 1) % n], w = pl.pts[(i + 1) % n] - pl.pts[i];
                const double k = L(u) * L(w);
                if (k > 1e-12 && (u.x() * w.x() + u.y() * w.y()) / k > 0.97) continue;
            }
            if (const double k = L(pl.pts[i] - p); k < best) best = k, b = {true, pl.pts[i], 0, 0, false, {}, {}};
        }
    }
    if (b.ok) return b;
    for (const Polyline2D &pl : d.items) {
        if (pl.isCircle) {
            const QPointF u = p - pl.center;
            const double k = std::abs(L(u) - pl.diameter / 2);
            if (k < best && L(u) > 1e-9) best = k, b = {true, pl.center, pl.diameter, 0, true, {}, {}};
            continue;
        }
        const size_t n = pl.pts.size();
        for (size_t i = 0; i + (pl.closed ? 0 : 1) < n; ++i) {
            const QPointF x = pl.pts[i], y = pl.pts[(i + 1) % n], s = y - x;
            const double l2 = s.x() * s.x() + s.y() * s.y();
            const double t = l2 > 1e-12 ? std::clamp(QPointF::dotProduct(p - x, s) / l2, 0.0, 1.0) : 0;
            const QPointF f = x + s * t;
            if (const double k = L(f - p); k < best) best = k, b = {true, f, 0, std::sqrt(l2), false, x, y};
        }
    }
    return b;
}

Result describe2D(const Pick2D &a) {
    Result r;
    if (!a.ok) return r;
    if (a.dia > 0) {
        r.title = QStringLiteral("Ø%1").arg(num(a.dia));
        r.lines << QStringLiteral("R %1").arg(num(a.dia / 2)) << QStringLiteral("Merkez: X %1   Y %2").arg(num(a.p.x()), num(a.p.y()));
    } else if (a.length > 0) {
        r.title = mm(a.length);
        r.lines << QStringLiteral("Çizgi boyu") << QStringLiteral("Açı %1°").arg(num(std::atan2(a.b.y() - a.a.y(), a.b.x() - a.a.x()) * kDeg, 2));
    } else {
        r.title = QStringLiteral("Nokta");
        r.lines << QStringLiteral("X %1   Y %2").arg(num(a.p.x()), num(a.p.y()));
    }
    return r;
}

Result between2D(const Pick2D &a, const Pick2D &b) {
    Result r;
    if (!a.ok || !b.ok) return r;
    QPointF p = a.p, s = b.p;
    if (a.length > 0 && b.length > 0) {
        const QPointF u = (a.b - a.a) / a.length, w = (b.b - b.a) / b.length;
        const double ang = std::asin(std::clamp(std::abs(u.x() * w.y() - u.y() * w.x()), 0.0, 1.0)) * kDeg;
        if (ang > 0.05) {
            r.title = QStringLiteral("%1°").arg(num(ang, 2));
            r.lines << QStringLiteral("İki çizgi arası açı");
            return r;
        }
        s = p + QPointF(-u.y(), u.x()) * QPointF::dotProduct(b.a - p, QPointF(-u.y(), u.x()));
        r.lines << QStringLiteral("Paralel iki çizgi arası");
    } else if ((a.length > 0) != (b.length > 0)) {
        const Pick2D &l = a.length > 0 ? a : b, &o = a.length > 0 ? b : a;
        const QPointF u = (l.b - l.a) / l.length;
        p = o.p;
        s = l.a + u * QPointF::dotProduct(o.p - l.a, u);
        r.lines << QStringLiteral("Çizgiye dik uzaklık");
    } else {
        r.lines << (a.center && b.center ? QStringLiteral("Merkezler arası") : QStringLiteral("İki nokta arası"));
    }
    const QPointF d = s - p;
    r.title = r.label = mm(std::hypot(d.x(), d.y()));
    r.lines << QStringLiteral("ΔX %1   ΔY %2").arg(num(std::abs(d.x())), num(std::abs(d.y())));
    r.marks.push_back({QVector3D(float(p.x()), float(p.y()), 0), QVector3D(float(s.x()), float(s.y()), 0)});
    return r;
}
}  // namespace measure
