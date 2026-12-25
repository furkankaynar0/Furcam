#include "Geometry2D.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kPi = 3.14159265358979323846;

double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
}  // namespace

double Polyline2D::length() const {
    double L = 0;
    for (size_t i = 1; i < pts.size(); ++i) L += dist(pts[i - 1], pts[i]);
    if (closed && pts.size() > 2) L += dist(pts.back(), pts.front());
    return L;
}

double Polyline2D::signedArea() const {
    double a = 0;
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i) {
        const QPointF &p = pts[i], &q = pts[(i + 1) % n];
        a += p.x() * q.y() - q.x() * p.y();
    }
    return a * 0.5;
}

void Polyline2D::bounds(QPointF &mn, QPointF &mx) const {
    mn = mx = pts.empty() ? QPointF() : pts.front();
    for (const auto &p : pts) {
        mn.setX(std::min(mn.x(), p.x()));
        mn.setY(std::min(mn.y(), p.y()));
        mx.setX(std::max(mx.x(), p.x()));
        mx.setY(std::max(mx.y(), p.y()));
    }
}

QString Polyline2D::describe() const {
    if (isCircle)
        return QStringLiteral("Daire Ø%1  (X%2 Y%3)").arg(diameter, 0, 'f', 2).arg(center.x(), 0, 'f', 2).arg(center.y(), 0, 'f', 2);
    QPointF mn, mx;
    bounds(mn, mx);
    return QStringLiteral("%1 kontur %2 × %3 mm")
        .arg(closed ? QStringLiteral("Kapalı") : QStringLiteral("Açık"))
        .arg(mx.x() - mn.x(), 0, 'f', 2)
        .arg(mx.y() - mn.y(), 0, 'f', 2);
}

bool Drawing2D::bounds(QPointF &mn, QPointF &mx) const {
    bool first = true;
    for (const auto &it : items) {
        QPointF a, b;
        it.bounds(a, b);
        if (first) {
            mn = a;
            mx = b;
            first = false;
        } else {
            mn.setX(std::min(mn.x(), a.x()));
            mn.setY(std::min(mn.y(), a.y()));
            mx.setX(std::max(mx.x(), b.x()));
            mx.setY(std::max(mx.y(), b.y()));
        }
    }
    return !first;
}

void appendArc(std::vector<QPointF> &out, QPointF c, double r, double a0, double a1, bool ccw, double chordTol) {
    double sweep = a1 - a0;
    if (ccw) {
        while (sweep <= 0) sweep += 2 * kPi;
    } else {
        while (sweep >= 0) sweep -= 2 * kPi;
    }
    const double tol = std::min(std::max(chordTol, 1e-4), r * 0.5);
    const double maxStep = 2.0 * std::acos(std::max(-1.0, 1.0 - tol / std::max(r, 1e-9)));
    const int n = std::max(2, static_cast<int>(std::ceil(std::abs(sweep) / std::max(maxStep, 1e-3))));
    for (int i = 0; i <= n; ++i) {
        const double a = a0 + sweep * i / n;
        out.emplace_back(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
    }
}

namespace {

struct Seg {
    std::vector<QPointF> pts;  // açık zincir parçası
};

// LWPOLYLINE köşelerini bulge değerleriyle noktalara çevir
std::vector<QPointF> bulgePolyline(const std::vector<QPointF> &v, const std::vector<double> &bulge, bool closed, double tol) {
    std::vector<QPointF> out;
    const size_t n = v.size();
    if (n == 0) return out;
    out.push_back(v[0]);
    const size_t segs = closed ? n : n - 1;
    for (size_t i = 0; i < segs; ++i) {
        const QPointF p0 = v[i], p1 = v[(i + 1) % n];
        const double b = i < bulge.size() ? bulge[i] : 0.0;
        if (std::abs(b) < 1e-9) {
            out.push_back(p1);
            continue;
        }
        const double theta = 4.0 * std::atan(b);  // içerilen açı
        const double chord = dist(p0, p1);
        const double r = chord / (2.0 * std::sin(std::abs(theta) / 2.0));
        const QPointF mid = (p0 + p1) / 2.0;
        const double h = std::sqrt(std::max(0.0, r * r - chord * chord / 4.0));
        QPointF dir = (p1 - p0) / chord;
        QPointF nrm(-dir.y(), dir.x());
        // bulge > 0: ccw yay, merkez kirişin solunda (|theta|<pi) veya sağında
        const double side = (b > 0) == (std::abs(theta) < kPi) ? 1.0 : -1.0;
        const QPointF c = mid + nrm * (h * side);
        const double a0 = std::atan2(p0.y() - c.y(), p0.x() - c.x());
        const double a1 = std::atan2(p1.y() - c.y(), p1.x() - c.x());
        std::vector<QPointF> arc;
        appendArc(arc, c, r, a0, a1, b > 0, tol);
        out.insert(out.end(), arc.begin() + 1, arc.end());
    }
    if (closed && out.size() > 1 && dist(out.front(), out.back()) < 1e-9) out.pop_back();
    return out;
}

// Uçları değen açık parçaları zincirle
std::vector<Polyline2D> chainSegments(std::vector<Seg> segs, double tol) {
    std::vector<Polyline2D> result;
    std::vector<bool> used(segs.size(), false);
    for (size_t i = 0; i < segs.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        std::vector<QPointF> chain = segs[i].pts;
        bool grew = true;
        while (grew) {
            grew = false;
            for (size_t j = 0; j < segs.size(); ++j) {
                if (used[j]) continue;
                auto &s = segs[j].pts;
                if (dist(chain.back(), s.front()) < tol) {
                    chain.insert(chain.end(), s.begin() + 1, s.end());
                } else if (dist(chain.back(), s.back()) < tol) {
                    chain.insert(chain.end(), s.rbegin() + 1, s.rend());
                } else if (dist(chain.front(), s.back()) < tol) {
                    chain.insert(chain.begin(), s.begin(), s.end() - 1);
                } else if (dist(chain.front(), s.front()) < tol) {
                    chain.insert(chain.begin(), s.rbegin(), s.rend() - 1);
                } else {
                    continue;
                }
                used[j] = true;
                grew = true;
            }
        }
        Polyline2D pl;
        pl.closed = chain.size() > 2 && dist(chain.front(), chain.back()) < tol;
        if (pl.closed) chain.pop_back();
        pl.pts = std::move(chain);
        result.push_back(std::move(pl));
    }
    return result;
}

// ---- DXF ----
struct DxfEnt {
    QString type;
    std::vector<std::pair<int, QString>> g;
    std::vector<std::vector<std::pair<int, QString>>> verts;  // POLYLINE köşeleri
    double num(int code, double def = 0) const {
        for (const auto &x : g)
            if (x.first == code) return x.second.toDouble();
        return def;
    }
    QString str(int code) const {
        for (const auto &x : g)
            if (x.first == code) return x.second;
        return {};
    }
};
struct DxfBlock {
    QPointF base;
    std::vector<DxfEnt> ents;
};
// Yerleştirme (blok, birim, ayna): x' = a x + c y + tx, y' = b x + d y + ty
struct Affine {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
    QPointF map(QPointF p) const { return {a * p.x() + c * p.y() + tx, b * p.x() + d * p.y() + ty}; }
    Affine then(const Affine &o) const {  // önce bu, sonra o
        return {o.a * a + o.c * b, o.b * a + o.d * b, o.a * c + o.c * d, o.b * c + o.d * d, o.a * tx + o.c * ty + o.tx, o.b * tx + o.d * ty + o.ty};
    }
    double maxScale() const { return std::max(std::hypot(a, b), std::hypot(c, d)); }
    bool uniform() const { return std::abs(std::hypot(a, b) - std::hypot(c, d)) < 1e-9 * maxScale() && std::abs(a * c + b * d) < 1e-9 * maxScale() * maxScale(); }
};

// Eğriyi kiriş toleransına göre böl
template <class F>
void refineCurve(std::vector<QPointF> &out, const F &at, double t0, QPointF p0, double t1, QPointF p1, double tol, int depth = 0) {
    const double tm = (t0 + t1) / 2;
    const QPointF m = at(tm);
    auto off = [&](QPointF q) {
        const double L = dist(p0, p1);
        return L < 1e-12 ? dist(p0, q) : std::abs((p1.x() - p0.x()) * (q.y() - p0.y()) - (p1.y() - p0.y()) * (q.x() - p0.x())) / L;
    };
    // Orta nokta S biçimli eğride kirişe denk gelebilir: çeyreklere de bakılır
    if (depth < 14 && (depth < 1 || off(m) > tol || off(at((t0 + tm) / 2)) > tol || off(at((tm + t1) / 2)) > tol)) {
        refineCurve(out, at, t0, p0, tm, m, tol, depth + 1);
        refineCurve(out, at, tm, m, t1, p1, tol, depth + 1);
    } else {
        out.push_back(p1);
    }
}

std::vector<QPointF> splinePoints(const DxfEnt &e, double tol) {
    std::vector<QPointF> cp, fp;
    std::vector<double> kn, w;
    const int deg = std::clamp(int(e.num(71, 3)), 1, 15);
    for (const auto &[code, val] : e.g) {
        const double v = val.toDouble();
        if (code == 40) kn.push_back(v);
        else if (code == 41) w.push_back(v);
        else if (code == 10) cp.emplace_back(v, 0);
        else if (code == 20 && !cp.empty()) cp.back().setY(v);
        else if (code == 11) fp.emplace_back(v, 0);
        else if (code == 21 && !fp.empty()) fp.back().setY(v);
    }
    const size_t D = size_t(deg);
    std::vector<QPointF> out;
    if (cp.size() > D && kn.size() == cp.size() + D + 1) {
        w.resize(cp.size(), 1);
        for (size_t i = D; i < cp.size(); ++i) {  // düğüm aralığı başına de Boor
            const double t0 = kn[i], t1 = kn[i + 1];
            if (t1 - t0 < 1e-12) continue;
            auto at = [&](double t) {
                std::vector<QPointF> q(D + 1);
                std::vector<double> dw(D + 1);
                for (size_t j = 0; j <= D; ++j) {
                    dw[j] = w[i - D + j];
                    q[j] = cp[i - D + j] * dw[j];
                }
                for (size_t r = 1; r <= D; ++r)
                    for (size_t j = D; j >= r; --j) {
                        const size_t n = i - D + j;
                        const double den = kn[n + D - r + 1] - kn[n], a = den > 0 ? (t - kn[n]) / den : 0;
                        q[j] = q[j - 1] * (1 - a) + q[j] * a;
                        dw[j] = dw[j - 1] * (1 - a) + dw[j] * a;
                    }
                return std::abs(dw[D]) > 1e-15 ? q[D] / dw[D] : q[D];
            };
            const QPointF a = at(t0), b = at(t1);
            if (out.empty()) out.push_back(a);
            refineCurve(out, at, t0, a, t1, b, tol);
        }
        return out;
    }
    // Yalnız geçiş noktaları varsa: noktalardan geçen yumuşak eğri (Catmull-Rom)
    if (fp.size() < 3) return fp;
    out.push_back(fp.front());
    const size_t n = fp.size();
    const bool loop = dist(fp.front(), fp.back()) < 1e-6;
    for (size_t i = 0; i + 1 < n; ++i) {
        const QPointF p1 = fp[i], p2 = fp[i + 1];
        const QPointF p0 = i ? fp[i - 1] : loop ? fp[n - 2] : p1 * 2 - p2, p3 = i + 2 < n ? fp[i + 2] : loop ? fp[1] : p2 * 2 - p1;
        const QPointF m1 = (p2 - p0) / 2, m2 = (p3 - p1) / 2;
        auto at = [&](double t) {
            const double t2 = t * t, t3 = t2 * t;
            return p1 * (2 * t3 - 3 * t2 + 1) + m1 * (t3 - 2 * t2 + t) + p2 * (-2 * t3 + 3 * t2) + m2 * (t3 - t2);
        };
        refineCurve(out, at, 0, p1, 1, p2, tol);
    }
    return out;
}

struct DxfBuilder {
    const QHash<QString, DxfBlock> &blocks;
    double tol;
    std::vector<Polyline2D> items;
    std::vector<Seg> segs;
    QMap<QString, int> skipped;

    void curve(std::vector<QPointF> pts, bool closed, const Affine &m) {
        for (QPointF &q : pts) q = m.map(q);
        if (closed && pts.size() > 2) {
            if (dist(pts.front(), pts.back()) < 1e-9) pts.pop_back();
            Polyline2D pl;
            pl.pts = std::move(pts);
            pl.closed = true;
            items.push_back(std::move(pl));
        } else if (pts.size() >= 2) {
            segs.push_back({std::move(pts)});
        }
    }
    void add(const std::vector<DxfEnt> &ents, const Affine &world, int depth) {
        for (const DxfEnt &e : ents) {
            const QString &t = e.type;
            const double lt = tol / std::max(1e-12, world.maxScale());
            // Ters yüzden çizilmiş (kalınlık yönü -Z): daire, yay, çoklu çizgi ve blokta X aynalıdır
            const bool flip = e.num(230, 1) < -0.5;
            const Affine m = flip && t != QLatin1String("LINE") && t != QLatin1String("ELLIPSE") && t != QLatin1String("SPLINE") ? Affine{-1, 0, 0, 1, 0, 0}.then(world) : world;
            if (t == QLatin1String("LINE")) {
                curve({{e.num(10), e.num(20)}, {e.num(11), e.num(21)}}, false, m);
            } else if (t == QLatin1String("CIRCLE")) {
                const QPointF c(e.num(10), e.num(20));
                const double r = e.num(40);
                if (r < 1e-9) continue;
                std::vector<QPointF> pts;
                if (m.uniform()) {
                    Polyline2D pl;
                    pl.center = m.map(c);
                    const double R = r * m.maxScale();
                    appendArc(pl.pts, pl.center, R, 0, 2 * kPi, true, tol);
                    pl.pts.pop_back();
                    pl.closed = pl.isCircle = true;
                    pl.diameter = 2 * R;
                    items.push_back(std::move(pl));
                } else {
                    appendArc(pts, c, r, 0, 2 * kPi, true, lt);
                    curve(std::move(pts), true, m);
                }
            } else if (t == QLatin1String("ARC")) {
                std::vector<QPointF> pts;
                if (e.num(40) < 1e-9) continue;
                appendArc(pts, {e.num(10), e.num(20)}, e.num(40), e.num(50) * kPi / 180.0, e.num(51, 360) * kPi / 180.0, true, lt);
                curve(std::move(pts), false, m);
            } else if (t == QLatin1String("LWPOLYLINE") || t == QLatin1String("POLYLINE")) {
                const int flags = int(e.num(70));
                if (t == QLatin1String("POLYLINE") && (flags & (16 | 64))) {  // 3B ağ
                    ++skipped[QStringLiteral("3B yüzey")];
                    continue;
                }
                std::vector<QPointF> v;
                std::vector<double> bulge;
                if (t == QLatin1String("LWPOLYLINE")) {
                    for (const auto &[code, val] : e.g) {
                        if (code == 10) v.emplace_back(val.toDouble(), 0), bulge.push_back(0);
                        else if (code == 20 && !v.empty()) v.back().setY(val.toDouble());
                        else if (code == 42 && !bulge.empty()) bulge.back() = val.toDouble();
                    }
                } else {
                    for (const auto &vx : e.verts) {
                        double x = 0, y = 0, b = 0;
                        int vf = 0;
                        for (const auto &[code, val] : vx) {
                            if (code == 10) x = val.toDouble();
                            else if (code == 20) y = val.toDouble();
                            else if (code == 42) b = val.toDouble();
                            else if (code == 70) vf = val.toInt();
                        }
                        if (vf & 16) continue;  // spline kontrol noktası, eğri üstünde değil
                        v.emplace_back(x, y);
                        bulge.push_back(b);
                    }
                }
                const bool closed = flags & 1;
                curve(bulgePolyline(v, bulge, closed, lt), closed, m);
            } else if (t == QLatin1String("ELLIPSE")) {
                const QPointF c(e.num(10), e.num(20)), M(e.num(11), e.num(21));
                const double k = e.num(40, 1) * (flip ? -1 : 1), a = e.num(41);
                double b = e.num(42, 2 * kPi);
                while (b <= a + 1e-12) b += 2 * kPi;
                const QPointF N(-M.y() * k, M.x() * k);
                auto at = [&](double u) { return c + M * std::cos(u) + N * std::sin(u); };
                const int n = std::max(1, int(std::ceil((b - a) / (kPi / 2) - 1e-9)));
                std::vector<QPointF> pts{at(a)};
                for (int i = 0; i < n; ++i) {
                    const double u0 = a + (b - a) * i / n, u1 = a + (b - a) * (i + 1) / n;
                    refineCurve(pts, at, u0, at(u0), u1, at(u1), lt);
                }
                const bool full = b - a > 2 * kPi - 1e-6;
                if (full) pts.pop_back();
                curve(std::move(pts), full, m);
            } else if (t == QLatin1String("SPLINE")) {
                std::vector<QPointF> pts = splinePoints(e, lt);
                if (pts.size() < 2) {
                    ++skipped[QStringLiteral("spline")];
                    continue;
                }
                const bool closed = pts.size() > 3 && dist(pts.front(), pts.back()) < std::max(lt, 1e-6);
                if (closed) pts.pop_back();
                curve(std::move(pts), closed, m);
            } else if (t == QLatin1String("INSERT")) {
                const auto it = blocks.constFind(e.str(2).toUpper());
                if (it == blocks.constEnd() || depth > 16) {
                    ++skipped[QStringLiteral("blok")];
                    continue;
                }
                const double sx = e.num(41, 1), sy = e.num(42, 1), rot = e.num(50) * kPi / 180.0, cs = std::cos(rot), sn = std::sin(rot);
                const int cols = std::clamp(int(e.num(70, 1)), 1, 1000), rows = std::clamp(int(e.num(71, 1)), 1, 1000);
                for (int r = 0; r < rows; ++r)
                    for (int q = 0; q < cols; ++q) {
                        const Affine toBase{1, 0, 0, 1, -it->base.x(), -it->base.y()}, scale{sx, 0, 0, sy, q * e.num(44), r * e.num(45)};
                        const Affine place{cs, sn, -sn, cs, e.num(10), e.num(20)};
                        add(it->ents, toBase.then(scale).then(place).then(m), depth + 1);
                    }
            } else {
                static const QMap<QString, QString> shapes{{QStringLiteral("MLINE"), QStringLiteral("çoklu paralel çizgi")}, {QStringLiteral("SOLID"), QStringLiteral("dolgu")},
                                                           {QStringLiteral("TRACE"), QStringLiteral("dolgu")}, {QStringLiteral("REGION"), QStringLiteral("bölge")},
                                                           {QStringLiteral("3DSOLID"), QStringLiteral("3B katı")}, {QStringLiteral("BODY"), QStringLiteral("3B katı")},
                                                           {QStringLiteral("SURFACE"), QStringLiteral("3B yüzey")}, {QStringLiteral("3DFACE"), QStringLiteral("3B yüzey")},
                                                           {QStringLiteral("MESH"), QStringLiteral("3B yüzey")}, {QStringLiteral("HELIX"), QStringLiteral("helis")}};
                const auto it = shapes.constFind(t);  // yazı, ölçü, tarama gibi kesilmeyenler sayılmaz
                if (it != shapes.constEnd()) ++skipped[*it];
            }
        }
    }
};

}  // namespace

void Drawing2D::scale(double k) {
    for (Polyline2D &p : items) {
        for (QPointF &q : p.pts) q *= k;
        for (QPointF &q : p.upper) q *= k;
        for (PathSeg2D &g : p.exact) g.end *= k, g.center *= k;
        p.center *= k;
        p.diameter *= std::abs(k);
    }
}

void Drawing2D::translate(QPointF by) {
    for (Polyline2D &p : items) {
        for (QPointF &q : p.pts) q += by;
        for (QPointF &q : p.upper) q += by;
        for (PathSeg2D &g : p.exact) g.end += by, g.center += by;
        p.center += by;
    }
}

bool Drawing2D::loadDxf(const QString &path, QString *error, double tol, DxfReport *report) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("DXF dosyası açılamadı: %1").arg(path);
        return false;
    }
    std::vector<std::pair<int, QString>> pairs;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString code = in.readLine().trimmed();
        if (in.atEnd()) break;
        const QString val = in.readLine().trimmed();
        bool ok = false;
        const int c = code.toInt(&ok);
        if (!ok) {
            if (error) *error = QStringLiteral("DXF biçimi okunamadı (yalnızca ASCII DXF desteklenir).");
            return false;
        }
        pairs.emplace_back(c, val);
    }

    // Bölümler: birim, bloklar, çizim öğeleri
    DxfReport rep;
    QHash<QString, DxfBlock> blocks;
    std::vector<DxfEnt> ents;
    for (size_t i = 0; i + 1 < pairs.size(); ++i) {
        if (pairs[i].first == 2 && pairs[i].second == QLatin1String("ENTITIES")) break;
        if (pairs[i].first != 9 || pairs[i].second != QLatin1String("$INSUNITS")) continue;
        const int u = pairs[i + 1].second.toInt();
        const struct { int u; double k; const char *name; } units[] = {{1, 25.4, "inç"}, {2, 304.8, "fit"}, {5, 10, "cm"}, {6, 1000, "metre"}, {14, 100, "dm"}};
        for (const auto &q : units)
            if (q.u == u) rep.unit = q.k, rep.unitName = QString::fromUtf8(q.name);
        break;
    }
    enum { None, Blocks, Entities } sec = None;
    QString block;
    for (size_t i = 0; i < pairs.size();) {
        const auto &[code, val] = pairs[i];
        if (code != 0) {
            ++i;
            continue;
        }
        size_t e = i + 1;
        while (e < pairs.size() && pairs[e].first != 0) ++e;
        const QString type = val;
        DxfEnt ent;
        ent.type = type;
        ent.g.assign(pairs.begin() + long(i) + 1, pairs.begin() + long(e));
        i = e;
        if (type == QLatin1String("SECTION")) {
            const QString n = ent.str(2);
            sec = n == QLatin1String("ENTITIES") ? Entities : n == QLatin1String("BLOCKS") ? Blocks : None;
        } else if (type == QLatin1String("ENDSEC")) {
            sec = None;
        } else if (sec == Blocks && type == QLatin1String("BLOCK")) {
            block = ent.str(2).toUpper();
            blocks[block].base = QPointF(ent.num(10), ent.num(20));
        } else if (type == QLatin1String("ENDBLK")) {
            block.clear();
        } else if (sec == Entities || (sec == Blocks && !block.isEmpty())) {
            std::vector<DxfEnt> &to = sec == Entities ? ents : blocks[block].ents;
            if (type == QLatin1String("VERTEX")) {
                if (!to.empty() && to.back().type == QLatin1String("POLYLINE")) to.back().verts.push_back(std::move(ent.g));
            } else if (type != QLatin1String("SEQEND")) {
                to.push_back(std::move(ent));
            }
        }
    }

    name = QFileInfo(path).completeBaseName();
    DxfBuilder b{blocks, tol, {}, {}, {}};
    b.add(ents, Affine{rep.unit, 0, 0, rep.unit, 0, 0}, 0);
    items = std::move(b.items);
    auto chained = chainSegments(std::move(b.segs), std::max(tol, 1e-3));
    items.insert(items.end(), chained.begin(), chained.end());
    rep.skipped = b.skipped;
    if (report) *report = rep;
    if (items.empty()) {
        if (error) *error = QStringLiteral("DXF dosyasında kesilebilecek çizgi bulunamadı (çizgi, yay, daire, elips, spline, çoklu çizgi, blok).");
        return false;
    }
    return true;
}
