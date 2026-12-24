// Torna modu: profil çıkarma, takımlar, işlemler ve takım yolları (Lathe.h)
#include "Lathe.h"
#include "LatheSpecial.h"

#include <QRegularExpression>

#include "clipper2/clipper.h"

#include <QJsonArray>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>

using namespace Clipper2Lib;

namespace lathe {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNone = -1e30;
constexpr double kEps = 1e-4;

double deg(double a) { return a * kPi / 180.0; }

// Douglas-Peucker sadeleştirme (z, r)
void dpRec(const Poly &p, size_t a, size_t b, double tol, std::vector<char> &keep) {
    if (b <= a + 1) return;
    const QPointF A = p[a], B = p[b];
    const double dx = B.x() - A.x(), dy = B.y() - A.y();
    const double L = std::hypot(dx, dy);
    double best = -1;
    size_t bi = a;
    for (size_t i = a + 1; i < b; ++i) {
        double d;
        if (L < 1e-12) d = std::hypot(p[i].x() - A.x(), p[i].y() - A.y());
        else d = std::abs((p[i].x() - A.x()) * dy - (p[i].y() - A.y()) * dx) / L;
        if (d > best) { best = d; bi = i; }
    }
    if (best > tol) {
        keep[bi] = 1;
        dpRec(p, a, bi, tol, keep);
        dpRec(p, bi, b, tol, keep);
    }
}

Poly simplify(const Poly &p, double tol) {
    if (p.size() < 3) return p;
    std::vector<char> keep(p.size(), 0);
    keep.front() = keep.back() = 1;
    dpRec(p, 0, p.size() - 1, tol, keep);
    Poly out;
    for (size_t i = 0; i < p.size(); ++i)
        if (keep[i]) out.push_back(p[i]);
    return out;
}

double interpAt(const Poly &p, double z, bool takeMax) {
    // p: z azalan. Dikey parçalarda en büyük / en küçük değer
    double best = kNone;
    bool found = false;
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        const double z0 = p[i].x(), z1 = p[i + 1].x();
        const double lo = std::min(z0, z1), hi = std::max(z0, z1);
        if (z < lo - 1e-9 || z > hi + 1e-9) continue;
        double r;
        if (std::abs(z1 - z0) < 1e-9) r = takeMax ? std::max(p[i].y(), p[i + 1].y()) : std::min(p[i].y(), p[i + 1].y());
        else r = p[i].y() + (p[i + 1].y() - p[i].y()) * (z - z0) / (z1 - z0);
        if (!found) { best = r; found = true; }
        else best = takeMax ? std::max(best, r) : std::min(best, r);
    }
    return found ? best : -1;
}

PathsD toPaths(const Region &r) {
    PathsD out;
    for (const Poly &p : r) {
        PathD q;
        q.reserve(p.size());
        for (const QPointF &pt : p) q.emplace_back(pt.x(), pt.y());
        out.push_back(std::move(q));
    }
    return out;
}


// Bölgenin z düşey doğrusundaki üst / alt sınırı
struct EdgeSet {
    struct E { double z0, r0, z1, r1; };
    std::vector<E> edges;
    double zLo = 1e30, zHi = -1e30;
    explicit EdgeSet(const PathsD &ps) {
        for (const PathD &p : ps)
            for (size_t i = 0; i < p.size(); ++i) {
                const PointD &a = p[i], &b = p[(i + 1) % p.size()];
                edges.push_back({a.x, a.y, b.x, b.y});
                zLo = std::min(zLo, a.x);
                zHi = std::max(zHi, a.x);
            }
    }
    double top(double z) const { return extreme(z, true); }
    double bottom(double z) const { return extreme(z, false); }
    double extreme(double z, bool mx) const {
        double best = kNone;
        bool f = false;
        for (const E &e : edges) {
            const double lo = std::min(e.z0, e.z1), hi = std::max(e.z0, e.z1);
            if (z < lo || z > hi || hi - lo < 1e-12) continue;
            const double r = e.r0 + (e.r1 - e.r0) * (z - e.z0) / (e.z1 - e.z0);
            if (!f) { best = r; f = true; }
            else best = mx ? std::max(best, r) : std::min(best, r);
        }
        return f ? best : kNone;
    }
    std::vector<double> samples(double zHiLim, double zLoLim, double step) const {
        std::vector<double> zs;
        for (const E &e : edges) {
            for (double z : {e.z0 - kEps, e.z0 + kEps})
                if (z <= zHiLim && z >= zLoLim) zs.push_back(z);
        }
        for (double z = zHiLim; z >= zLoLim; z -= step) zs.push_back(z);
        zs.push_back(zLoLim);
        std::sort(zs.begin(), zs.end(), std::greater<double>());
        zs.erase(std::unique(zs.begin(), zs.end(), [](double a, double b) { return std::abs(a - b) < 1e-7; }), zs.end());
        return zs;
    }
};

// Parça kesitini takım merkezi için şişirir: radyal pay ax, eksenel pay az, uç radyusu rn
PathsD forbidden(const Profile &prof, double rn, double ax, double az) {
    const PathsD part = toPaths(partRegion(prof));
    const double m = std::max(0.0, std::min(ax, az));
    const double base = rn + m;
    PathsD inf = base > 1e-6 ? InflatePaths(part, base, JoinType::Round, EndType::Polygon, 2.0, 4, 0.002) : part;
    PathsD all = inf;
    auto shifted = [&](double dz, double dr) {
        for (PathD p : inf) {
            for (PointD &q : p) { q.x += dz; q.y += dr; }
            all.push_back(std::move(p));
        }
    };
    if (ax - m > 1e-6) { shifted(0, ax - m); shifted(0, -(ax - m)); }
    if (az - m > 1e-6) { shifted(az - m, 0); shifted(-(az - m), 0); }
    return Union(all, FillRule::NonZero, 4);
}

// Bitirme merkez yolu: (z azalan) envelope, takımın inebileceği açı sınırıyla
// outside = true: dış (üst sınır), false: iç (alt sınır)
Poly envelopePath(const PathsD &F, bool outside, double zHi, double zLo, double maxDescentDeg) {
    EdgeSet es(F);
    Poly out;
    if (es.edges.empty()) return out;
    zHi = std::min(zHi, es.zHi);
    zLo = std::max(zLo, es.zLo);
    if (zHi <= zLo) return out;
    const double step = std::max(0.02, (zHi - zLo) / 4000.0);
    const std::vector<double> zs = es.samples(zHi, zLo, step);
    const double tanA = std::tan(deg(std::clamp(maxDescentDeg, 0.0, 89.0)));
    bool have = false;
    double prevZ = 0, prevR = 0;
    for (double z : zs) {
        double r = outside ? es.top(z) : es.bottom(z);
        if (r == kNone) {
            if (!have) continue;
            r = outside ? -1e9 : 1e9;
        }
        if (have) {
            const double dz = prevZ - z;
            if (outside) r = std::max(r, prevR - tanA * dz);
            else r = std::min(r, prevR + tanA * dz);
        }
        out.emplace_back(z, r);
        have = true;
        prevZ = z;
        prevR = r;
    }
    return simplify(out, 0.0015);
}

// Seviye çizgisinin yola ilk değdiği z (alından başlayıp z azalan). outside: r >= level ise çarpma
double firstHit(const Poly &p, double level, bool outside, double zStart, double zEnd) {
    if (p.empty()) return zEnd;
    auto blocked = [&](double r) { return outside ? r >= level - 1e-9 : r <= level + 1e-9; };
    // zStart'tan yolun başına kadar engel yok
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        const QPointF a = p[i], b = p[i + 1];
        if (a.x() > zStart && b.x() > zStart) continue;
        if (a.x() < zEnd) break;
        const bool ba = blocked(a.y()), bb = blocked(b.y());
        if (ba && a.x() <= zStart) return std::max(a.x(), zEnd);
        if (!ba && bb) {
            double z = b.x();
            if (std::abs(b.y() - a.y()) > 1e-12) z = a.x() + (b.x() - a.x()) * (level - a.y()) / (b.y() - a.y());
            z = std::min(z, zStart);
            return std::max(z, zEnd);
        }
    }
    if (!p.empty() && blocked(p.back().y()) && p.back().x() >= zEnd && p.back().x() <= zStart) return p.back().x();
    return zEnd;
}

void rapid(std::vector<Move> &m, double z, double r) { Move v; v.type = Move::Rapid; v.z = z; v.r = r; m.push_back(v); }
void feed(std::vector<Move> &m, double z, double r, double pct = 100) {
    Move v; v.type = Move::Feed; v.z = z; v.r = r; v.feedPct = pct; m.push_back(v);
}

}  // namespace

// ---------------- Profil ----------------

Poly Profile::section() const {
    Poly s;
    if (!valid()) return s;
    for (const QPointF &p : outer) s.push_back(p);
    if (inner.empty()) {
        s.emplace_back(outer.back().x(), 0);
        s.emplace_back(outer.front().x(), 0);
    } else {
        for (auto it = inner.rbegin(); it != inner.rend(); ++it) s.emplace_back(it->x(), std::max(0.0, it->y()));
    }
    return s;
}

double Profile::outerAt(double z) const { return interpAt(outer, z, true); }
double Profile::innerAt(double z) const {
    if (z > 1e-9 || z < zMin - 1e-9) return -1;
    if (inner.empty()) return 0;
    const double r = interpAt(inner, z, false);
    return r < 0 ? 0 : r;
}

int guessAxis(const Mesh &mesh) {
    const Bounds b = mesh.bounds();
    if (!b.valid) return 2;
    const QVector3D s = b.size();
    // Diğer iki boyutu birbirine en yakın olan eksen (dönel parça kesiti kare kutuya sığar)
    int best = 2;
    double bestScore = 1e30;
    for (int a = 0; a < 3; ++a) {
        const int u = (a + 1) % 3, v = (a + 2) % 3;
        const double du = s[u], dv = s[v];
        const double score = std::abs(du - dv) / std::max(1e-6, std::max(du, dv)) - 0.01 * s[a] / std::max(1e-6, double(std::max({s.x(), s.y(), s.z()})));
        if (score < bestScore - 1e-9) { bestScore = score; best = a; }
    }
    return best;
}

bool extractProfile(const Mesh &mesh, const ProfileSetup &setup, Profile &out, QString *error, double tolerance) {
    out = Profile();
    if (mesh.empty()) {
        if (error) *error = QStringLiteral("Model yok");
        return false;
    }
    const Bounds b = mesh.bounds();
    const int a = setup.axis >= 0 && setup.axis < 3 ? setup.axis : guessAxis(mesh);
    const int u = (a + 1) % 3, v = (a + 2) % 3;
    const double cu = setup.autoCenter ? 0.5 * (b.min[u] + b.max[u]) : setup.centerA;
    const double cv = setup.autoCenter ? 0.5 * (b.min[v] + b.max[v]) : setup.centerB;
    const double front = setup.frontAtMax ? b.max[a] : b.min[a];
    const double sgn = setup.frontAtMax ? 1.0 : -1.0;
    out.axis = a;
    out.frontAtMax = setup.frontAtMax;
    out.centerA = cu;
    out.centerB = cv;
    out.frontCoord = front;
    const double len = b.max[a] - b.min[a];
    out.zMin = -len;
    if (len < 1e-6) {
        if (error) *error = QStringLiteral("Model eksen boyunca düz");
        return false;
    }

    struct TV { double z, x, y; };
    // Örnek z değerleri: düzgün aralık + köşe yükseklikleri (iki yanı)
    std::vector<double> zs;
    std::vector<double> snap;
    {
        std::vector<double> vz;
        vz.reserve(mesh.triangles.size() * 3);
        for (const Triangle &t : mesh.triangles)
            for (const QVector3D &p : t.v) vz.push_back(std::round(sgn * (p[a] - front) / 1e-5) * 1e-5);
        std::sort(vz.begin(), vz.end());
        vz.erase(std::unique(vz.begin(), vz.end()), vz.end());
        if (vz.size() > 60000) {  // çok sık ağ: seyrelt
            std::vector<double> t;
            const size_t k = vz.size() / 60000 + 1;
            for (size_t i = 0; i < vz.size(); i += k) t.push_back(vz[i]);
            vz.swap(t);
        }
        const double step = std::max(0.02, len / 3000.0);
        std::vector<std::pair<double, double>> zz;  // (örnek z, oturtulacak z)
        for (double z : vz) {
            zz.emplace_back(z + kEps, z);
            zz.emplace_back(z - kEps, z);
        }
        for (double z = -kEps; z > -len + kEps; z -= step) zz.emplace_back(z, z);
        std::sort(zz.begin(), zz.end(), [](auto &p, auto &q) { return p.first > q.first; });
        for (auto &p : zz) {
            if (p.first > 0 || p.first < -len) continue;
            if (!zs.empty() && std::abs(zs.back() - p.first) < 1e-7) continue;
            zs.push_back(p.first);
            snap.push_back(std::clamp(p.second, -len, 0.0));
        }
    }
    const size_t n = zs.size();
    std::vector<double> rmax(n, -1), rmin(n, 1e30);
    std::vector<int> cross(n, 0);
    const double rayA = 0.3718, rdx = std::cos(rayA), rdy = std::sin(rayA);
    // zs azalan; ikili arama için artan kopya
    std::vector<double> asc(zs.rbegin(), zs.rend());
    for (const Triangle &t : mesh.triangles) {
        TV p[3];
        for (int k = 0; k < 3; ++k) p[k] = {sgn * (t.v[k][a] - front), t.v[k][u] - cu, t.v[k][v] - cv};
        double zl = std::min({p[0].z, p[1].z, p[2].z}), zh = std::max({p[0].z, p[1].z, p[2].z});
        if (zh - zl < 1e-7) continue;
        auto it = std::upper_bound(asc.begin(), asc.end(), zl);
        for (; it != asc.end() && *it < zh; ++it) {
            const double z = *it;
            const size_t idx = n - 1 - size_t(it - asc.begin());
            double px[2], py[2];
            int c = 0;
            for (int e = 0; e < 3 && c < 2; ++e) {
                const TV &A = p[e], &B = p[(e + 1) % 3];
                if ((A.z <= z && B.z > z) || (B.z <= z && A.z > z)) {
                    const double s = (z - A.z) / (B.z - A.z);
                    px[c] = A.x + (B.x - A.x) * s;
                    py[c] = A.y + (B.y - A.y) * s;
                    ++c;
                }
            }
            if (c < 2) continue;
            const double r0 = std::hypot(px[0], py[0]), r1 = std::hypot(px[1], py[1]);
            rmax[idx] = std::max({rmax[idx], r0, r1});
            // eksene en yakın nokta
            const double dx = px[1] - px[0], dy = py[1] - py[0];
            const double L2 = dx * dx + dy * dy;
            double s = L2 > 1e-18 ? -(px[0] * dx + py[0] * dy) / L2 : 0;
            s = std::clamp(s, 0.0, 1.0);
            rmin[idx] = std::min(rmin[idx], std::hypot(px[0] + dx * s, py[0] + dy * s));
            // eksenden çıkan ışın bu parçayı kesiyor mu (eksen malzeme içinde mi)
            const double den = rdx * dy - rdy * dx;
            if (std::abs(den) > 1e-15) {
                const double tr = (px[0] * dy - py[0] * dx) / den;          // ışın parametresi
                const double ts = (px[0] * rdy - py[0] * rdx) / den;        // parça parametresi
                if (tr > 0 && ts >= 0 && ts < 1) cross[idx] ^= 1;
            }
        }
    }
    Poly outer, inner;
    bool anyBore = false;
    for (size_t i = 0; i < n; ++i) {
        if (rmax[i] < 0) continue;
        outer.emplace_back(snap[i], rmax[i]);
        const bool hollow = cross[i] == 0 && rmin[i] < rmax[i] - 1e-3;
        const double ri = hollow ? rmin[i] : 0.0;
        if (hollow) anyBore = true;
        inner.emplace_back(snap[i], ri);
    }
    if (outer.size() < 2) {
        if (error) *error = QStringLiteral("Profil çıkarılamadı (eksen yanlış olabilir)");
        return false;
    }
    out.outer = simplify(outer, tolerance);
    // Alın ve arka uçlar kesit kapanışı için kesin değerde
    out.outer.front().setX(0);
    out.outer.back().setX(out.zMin);
    if (anyBore) {
        out.inner = simplify(inner, tolerance);
        out.inner.front().setX(0);
        out.inner.back().setX(out.zMin);
    }
    out.maxR = 0;
    for (const QPointF &p : out.outer) out.maxR = std::max(out.maxR, p.y());
    return true;
}

bool extractProfile2D(const Drawing2D &d, const ProfileSetup &setup, Profile &out, QString *error, double tolerance) {
    out = Profile();
    QPointF mn, mx;
    if (d.empty() || !d.bounds(mn, mx)) {
        if (error) *error = QStringLiteral("Çizim yok");
        return false;
    }
    // Eksen yüksekliği
    double ay = 0;
    int mode = setup.drawAxis;
    if (mode < 0) {
        const double h = mx.y() - mn.y();
        if (std::abs(mn.y() + mx.y()) < 0.02 * h + 1e-6 || (mn.y() > -1e-3 * h && mn.y() < 1e-3 * h + 1e-6)) mode = 0;
        else mode = 1;
        // çizim simetrikse (tam kesit) eksen ortada: köşelerin aynası da çizimde mi
        if (mode == 1) {
            const double mid = 0.5 * (mn.y() + mx.y());
            QSet<QPair<qint64, qint64>> pts;
            auto key = [](double x, double y) { return qMakePair(qint64(std::llround(x * 100)), qint64(std::llround(y * 100))); };
            for (const Polyline2D &pl : d.items)
                for (const QPointF &q : pl.pts) pts.insert(key(q.x(), q.y()));
            int hit = 0;
            for (const auto &k : pts)
                if (pts.contains(key(k.first / 100.0, 2 * mid - k.second / 100.0))) ++hit;
            if (!pts.isEmpty() && hit >= 0.9 * pts.size()) mode = 2;
        }
    }
    ay = mode == 0 ? 0.0 : mode == 1 ? mn.y() : 0.5 * (mn.y() + mx.y());
    const double front = setup.frontAtMax ? mx.x() : mn.x();
    const double sg = setup.frontAtMax ? 1.0 : -1.0;
    const double len = mx.x() - mn.x();
    if (len < 1e-6) {
        if (error) *error = QStringLiteral("Çizim yatayda düz");
        return false;
    }
    struct Seg { double z0, r0, z1, r1; };
    std::vector<Seg> segs;
    std::vector<double> vz;
    for (const Polyline2D &pl : d.items) {
        const size_t n = pl.pts.size();
        for (size_t i = 0; i + 1 < n + (pl.closed ? 1 : 0); ++i) {
            const QPointF a = pl.pts[i], b = pl.pts[(i + 1) % n];
            Seg s{sg * (a.x() - front), a.y() - ay, sg * (b.x() - front), b.y() - ay};
            segs.push_back(s);
            vz.push_back(s.z0);
        }
    }
    std::sort(vz.begin(), vz.end());
    vz.erase(std::unique(vz.begin(), vz.end(), [](double a, double b) { return std::abs(a - b) < 1e-6; }), vz.end());
    std::vector<std::pair<double, double>> zz;
    for (double z : vz) { zz.emplace_back(z + kEps, z); zz.emplace_back(z - kEps, z); }
    const double step = std::max(0.02, len / 3000.0);
    for (double z = -kEps; z > -len + kEps; z -= step) zz.emplace_back(z, z);
    std::sort(zz.begin(), zz.end(), [](auto &p, auto &q) { return p.first > q.first; });
    Poly outer, inner;
    bool anyBore = false;
    double last = 1e30;
    for (auto &pz : zz) {
        const double z = pz.first;
        if (z > 0 || z < -len || std::abs(z - last) < 1e-7) continue;
        last = z;
        std::vector<double> rs;
        for (const Seg &s : segs) {
            const double lo = std::min(s.z0, s.z1), hi = std::max(s.z0, s.z1);
            if (z < lo || z >= hi || hi - lo < 1e-12) continue;
            const double r = s.r0 + (s.r1 - s.r0) * (z - s.z0) / (s.z1 - s.z0);
            if (r > 1e-6) rs.push_back(r);  // eksenin üstündeki kesişimler
        }
        if (rs.empty()) continue;
        std::sort(rs.begin(), rs.end());
        rs.erase(std::unique(rs.begin(), rs.end(), [](double a, double b) { return std::abs(a - b) < 1e-6; }), rs.end());
        const double zsn = std::clamp(pz.second, -len, 0.0);
        outer.emplace_back(zsn, rs.back());
        const bool hollow = rs.size() >= 2 && rs.size() % 2 == 0;
        if (hollow) anyBore = true;
        inner.emplace_back(zsn, hollow ? rs.front() : 0.0);
    }
    if (outer.size() < 2) {
        if (error) *error = QStringLiteral("Çizimden profil çıkarılamadı (eksen ve kapalı kontur kontrol edin)");
        return false;
    }
    out.axis = -1;
    out.frontAtMax = setup.frontAtMax;
    out.centerA = ay;
    out.frontCoord = front;
    out.zMin = -len;
    out.outer = simplify(outer, tolerance);
    out.outer.front().setX(0);
    out.outer.back().setX(out.zMin);
    if (anyBore) {
        out.inner = simplify(inner, tolerance);
        out.inner.front().setX(0);
        out.inner.back().setX(out.zMin);
    }
    for (const QPointF &p : out.outer) out.maxR = std::max(out.maxR, p.y());
    return true;
}

Mesh revolve(const Poly &outer, const Poly &inner, int segments) {
    Mesh m;
    m.name = QStringLiteral("Torna parçası");
    Poly sec;
    for (const QPointF &p : outer) sec.push_back(p);
    if (inner.empty()) {
        sec.emplace_back(outer.back().x(), 0);
        sec.emplace_back(outer.front().x(), 0);
    } else
        for (auto it = inner.rbegin(); it != inner.rend(); ++it) sec.push_back(*it);
    const int N = std::max(8, segments);
    for (size_t i = 0; i < sec.size(); ++i) {
        const QPointF a = sec[i], b = sec[(i + 1) % sec.size()];
        if (std::abs(a.x() - b.x()) < 1e-12 && std::abs(a.y() - b.y()) < 1e-12) continue;
        for (int k = 0; k < N; ++k) {
            const double t0 = 2 * kPi * k / N, t1 = 2 * kPi * (k + 1) / N;
            auto P = [](const QPointF &q, double t) {
                return QVector3D(float(q.y() * std::cos(t)), float(q.y() * std::sin(t)), float(q.x()));
            };
            const QVector3D a0 = P(a, t0), a1 = P(a, t1), b0 = P(b, t0), b1 = P(b, t1);
            auto tri = [&](QVector3D p, QVector3D q, QVector3D r) {
                if ((q - p).lengthSquared() < 1e-12 || (r - p).lengthSquared() < 1e-12 || (r - q).lengthSquared() < 1e-12) return;
                Triangle t;
                t.v[0] = p; t.v[1] = q; t.v[2] = r;
                m.triangles.push_back(t);
            };
            tri(a0, b0, b1);
            tri(a0, b1, a1);
        }
    }
    m.recomputeNormals();
    return m;
}

Mesh makeTestShaft() {
    // Kademeli mil: Ø50 gövde, Ø30 alın tarafı (M30 diş için), pahlar, R3 yay, kanal, Ø16 delik
    Poly outer;
    outer.emplace_back(0, 13.5);
    outer.emplace_back(-1.5, 15);         // 1.5x45 pah
    outer.emplace_back(-25, 15);
    outer.emplace_back(-25, 13.2);        // diş çıkış kanalı
    outer.emplace_back(-29, 13.2);
    outer.emplace_back(-29, 15);
    outer.emplace_back(-30, 15);
    outer.emplace_back(-30, 19);
    // R3 iç yay (konik geçiş)
    for (int k = 0; k <= 8; ++k) {
        const double t = kPi / 2 * k / 8;
        outer.emplace_back(-30 - 3 * std::sin(t), 19 + 3 * (1 - std::cos(t)));
    }
    outer.emplace_back(-40, 22);
    outer.emplace_back(-48, 25);          // konik
    outer.emplace_back(-60, 25);
    outer.emplace_back(-60, 21);          // kanal
    outer.emplace_back(-64, 21);
    outer.emplace_back(-64, 25);
    outer.emplace_back(-79, 25);
    outer.emplace_back(-80, 24);
    Poly inner;
    inner.emplace_back(0, 9);
    inner.emplace_back(-1, 8);
    inner.emplace_back(-35, 8);
    inner.emplace_back(-35 - 8 * std::tan(deg(31)), 0);
    inner.emplace_back(-80, 0);
    // iç profil r = 0 kısmı dolu kabul edilir: döndürürken iç profil yalnız delik kısmı
    Poly in2;
    for (const QPointF &p : inner) in2.push_back(p);
    Mesh m = revolve(outer, in2, 96);
    m.name = QStringLiteral("Torna test mili");
    return m;
}

// ---------------- Kütük ----------------

QJsonObject Stock::toJson() const {
    QJsonObject o;
    o["diameter"] = diameter; o["length"] = length; o["faceAllow"] = faceAllow; o["boreDia"] = boreDia; o["grip"] = grip;
    return o;
}
void Stock::fromJson(const QJsonObject &o) {
    diameter = o.value("diameter").toDouble(diameter);
    length = o.value("length").toDouble(length);
    faceAllow = o.value("faceAllow").toDouble(faceAllow);
    boreDia = o.value("boreDia").toDouble(boreDia);
    grip = o.value("grip").toDouble(grip);
}

// ---------------- Takımlar ----------------

QStringList toolKindNames() {
    return {QStringLiteral("Dış tornalama"), QStringLiteral("İç tornalama (bara)"), QStringLiteral("Dış kanal"),
            QStringLiteral("İç kanal"),      QStringLiteral("Kesme"),              QStringLiteral("Dış diş"),
            QStringLiteral("İç diş"),        QStringLiteral("Matkap"),             QStringLiteral("Punta matkabı"),
            QStringLiteral("Tahrikli eksenel"), QStringLiteral("Tahrikli radyal"), QStringLiteral("Tırtıl"),
            QStringLiteral("Poligon kafası"), QStringLiteral("Kama kanalı kalemi")};
}
QString toolKindName(ToolKind k) { return toolKindNames().value(int(k)); }

QString Tool::tCode() const { return QStringLiteral("T%1%2").arg(station, 2, 10, QChar('0')).arg(offsetNo(), 2, 10, QChar('0')); }

double Tool::insertAngle() const {
    switch (shape.toLatin1()) {
    case 'C': return 80;
    case 'D': return 55;
    case 'V': return 35;
    case 'W': return 80;
    case 'T': return 60;
    case 'S': return 90;
    case 'R': return 180;
    default: return 80;
    }
}

QString shapeName(QChar shape) {
    switch (shape.toLatin1()) {
    case 'C': return QStringLiteral("C - 80° Eşkenar Dörtgen");
    case 'D': return QStringLiteral("D - 55° Eşkenar Dörtgen");
    case 'V': return QStringLiteral("V - 35° Eşkenar Dörtgen");
    case 'W': return QStringLiteral("W - 80° Altıgen");
    case 'T': return QStringLiteral("T - 60° Üçgen");
    case 'S': return QStringLiteral("S - Kare");
    case 'R': return QStringLiteral("R - Yuvarlak");
    default: return QString(shape);
    }
}

QString Tool::shapeName() const {
    if (kind == ToolKind::ODGroove || kind == ToolKind::IDGroove || kind == ToolKind::Parting) return QStringLiteral("Kanal %1 mm").arg(width);
    if (kind == ToolKind::ODThread || kind == ToolKind::IDThread) return QStringLiteral("Diş 60°");
    if (!isTurning()) return QStringLiteral("Ø%1").arg(dia);
    return lathe::shapeName(shape);
}

double Tool::icDia() const {
    if (ic > 0) return ic;
    const double L = edgeLen;
    switch (shape.toLatin1()) {
    case 'C': return L * std::sin(deg(80));
    case 'D': return L * std::sin(deg(55));
    case 'V': return L * std::sin(deg(35));
    case 'S': return L;
    case 'T': return L / std::sqrt(3.0);
    case 'W': return L * 1.465;   // trigon: W06 ≈ 9.525
    case 'R': return L;
    default: return L;
    }
}

bool Tool::applyIsoInsert(const QString &codeIn) {
    // CNMG 120408 / DCMT11T304 / VBMT 160404 / WNMG 080408 / RCMT 0803MO
    QString c = codeIn.toUpper();
    c.remove(' ');
    c.remove('-');
    if (c.size() < 8) return false;
    const QChar sh = c[0];
    if (!QStringLiteral("CDVWTSR").contains(sh)) return false;
    // boyut: 4. harften sonraki iki hane (T = ondalık: 11T3 -> 11)
    const QString size = c.mid(4, 2);
    bool ok = false;
    const int sz = size.toInt(&ok);
    if (!ok) return false;
    shape = sh;
    if (sh == 'R') { edgeLen = sz; ic = sz; }
    else { edgeLen = sz; ic = 0; }
    // radyus: son iki hane (08 -> 0.8), R uçta yok
    if (sh != 'R' && c.size() >= 10) {
        const int r = c.mid(8, 2).toInt(&ok);
        if (ok) noseR = r / 10.0;
    } else if (sh == 'R') noseR = sz / 2.0;
    insert = codeIn.trimmed();
    return true;
}

double Tool::maxDescentDeg() const {
    if (!isTurning()) return 0;
    if (shape == 'R') return 60;
    // İz kenarı açısı = (180 - kappa) - uç açısı; 2° boşluk
    return std::max(0.0, (180.0 - kappa) - insertAngle() - 2.0);
}

Poly Tool::shape2D() const {
    Poly s;
    const double rn = std::max(0.0, noseR);
    const bool in = isInternal();
    const double sg = in ? -1.0 : 1.0;  // iç takımlarda r ters
    switch (kind) {
    case ToolKind::ODTurn:
    case ToolKind::IDTurn: {
        // Referans = hayali uç (merkez + (-rn, -sg rn)). Uç gövdesi merkez çevresinde
        const double cz = rn, cr = sg * rn;
        const double a1 = deg(180.0 - kappa);                  // ana kenar yönü
        const double a2 = a1 - deg(shape == 'R' ? 90 : insertAngle());  // iz kenarı yönü
        const double L = std::clamp(edgeLen > 0 ? edgeLen * 0.75 : 9.0, 3.0, 25.0);
        for (int k = 0; k < 24; ++k) {
            const double t = 2 * kPi * k / 24;
            s.emplace_back(cz + rn * std::cos(t), cr + rn * std::sin(t));
        }
        auto dirp = [&](double a, double len) { return QPointF(cz + len * std::cos(a), cr + sg * len * std::sin(a)); };
        // eşkenar dörtgen uç: burun, iki kenar ucu ve karşı köşe (uç açısı burunda)
        const QPointF e1 = dirp(a1, L) - QPointF(cz, cr), e2 = dirp(a2, L) - QPointF(cz, cr);
        s.push_back(QPointF(cz, cr) + e1);
        s.push_back(QPointF(cz, cr) + e2);
        if (shape != 'T' && shape != 'R') s.push_back(QPointF(cz, cr) + e1 + e2);
        // dışbükey zarf
        std::sort(s.begin(), s.end(), [](const QPointF &p, const QPointF &q) { return p.x() < q.x() || (p.x() == q.x() && p.y() < q.y()); });
        Poly h;
        auto cr2 = [](const QPointF &o, const QPointF &a, const QPointF &b) { return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x()); };
        for (int pass = 0; pass < 2; ++pass) {
            const size_t st = h.size();
            for (size_t i = 0; i < s.size(); ++i) {
                const QPointF &p = pass == 0 ? s[i] : s[s.size() - 1 - i];
                while (h.size() >= st + 2 && cr2(h[h.size() - 2], h.back(), p) <= 0) h.pop_back();
                h.push_back(p);
            }
            h.pop_back();
        }
        return h;
    }
    case ToolKind::ODGroove:
    case ToolKind::IDGroove:
    case ToolKind::Parting: {
        const double w = std::max(0.2, width), h = std::max(3.0, depthMax + 3);
        if (orient == 1 && kind == ToolKind::ODGroove) {  // eksenel (alın kanalı): genişlik r yönünde, ölçü köşesi iç
            s = {{0, 0}, {h, 0}, {h, w}, {0, w}};
            return s;
        }
        const double z0 = refLeft ? 0 : -w;
        s = {{z0, 0}, {z0 + w, 0}, {z0 + w, sg * h}, {z0, sg * h}};
        return s;
    }
    case ToolKind::ODThread:
    case ToolKind::IDThread: {
        const double h = 3.0, t = std::tan(deg(30));
        s = {{0, 0}, {h * t, sg * h}, {-h * t, sg * h}};
        return s;
    }
    case ToolKind::Drill:
    case ToolKind::CenterDrill: {
        const double r = std::max(0.1, dia / 2), tip = r / std::tan(deg(std::clamp(pointAngle, 60.0, 179.0) / 2));
        const double L = 40;
        if (tap) {  // diş modelde yok: kılavuz diş altı çapında, talaş kaldırmaz
            const double rt = tapDrillDia() / 2, ch = std::min(2 * pitch, L / 4);
            return {{0, rt * 0.7}, {ch, rt}, {L, rt}, {L, -rt}, {ch, -rt}, {0, -rt * 0.7}};
        }
        s = {{0, 0}, {tip, r}, {L, r}, {L, -r}, {tip, -r}};
        return s;
    }
    case ToolKind::Knurl: case ToolKind::Polygon: {  // teker / uç dairesi: referans parçaya en yakın köşe
        const double w = std::max(0.5, width), z0 = refLeft ? 0 : -w, h = std::max(4.0, dia);
        return {{z0, 0}, {z0 + w, 0}, {z0 + w, h}, {z0, h}};
    }
    case ToolKind::Broach: return {{0, 0}, {6, 0}, {6, -std::max(1.0, depthMax)}, {0, -std::max(1.0, depthMax)}};
    default: {
        const double r = std::max(0.1, (tap ? tapDrillDia() : dia) / 2);
        s = {{0, -r}, {30, -r}, {30, r}, {0, r}};
        return s;
    }
    }
}

void Tool::deriveHolder() {
    QString c = holder.toUpper();
    c.remove(' ');
    c.remove('-');
    // ISO 5608 boy harfi
    auto lenOf = [](QChar ch, double def) {
        static const QString letters = QStringLiteral("DEFHJKLMNPQRSTUVWY");
        static const double lens[] = {60, 70, 80, 100, 110, 125, 140, 150, 160, 170, 180, 200, 250, 300, 350, 400, 450, 500};
        const int i = letters.indexOf(ch);
        return i >= 0 ? lens[i] : def;
    };
    const bool internal = isInternal();
    if (internal) {
        roundShank = true;
        double D = 0;
        QChar L;
        QRegularExpressionMatch m = QRegularExpression(QStringLiteral("^[SACE]?(\\d{2})([A-Z])")).match(c);
        if (m.hasMatch()) { D = m.captured(1).toDouble(); L = m.captured(2)[0]; }
        else if ((m = QRegularExpression(QStringLiteral("(\\d{4})([A-Z])")).match(c)).hasMatch()) { D = m.captured(1).right(2).toDouble(); L = m.captured(2)[0]; }
        else if ((m = QRegularExpression(QStringLiteral("(\\d{2})(\\d{2})")).match(c)).hasMatch()) D = m.captured(1).toDouble();
        if (D < 6 || D > 60) D = dia > 1 ? std::clamp(std::round(dia / 1.25), 8.0, 40.0) : 20.0;
        shankB = shankH = D;
        holderL = lenOf(L, 200);
        holderF = kind == ToolKind::IDGroove || kind == ToolKind::Broach ? std::max(0.68 * D, D / 2 + depthMax + 0.5) : 0.68 * D;
        headL = 0;
        return;
    }
    if (kind == ToolKind::Polygon) {
        roundShank = true;
        shankB = shankH = 40;
        holderL = 60;
        holderF = headL = 0;
        return;
    }
    if (kind == ToolKind::Drill || kind == ToolKind::CenterDrill || isLive()) {
        roundShank = true;
        QRegularExpressionMatch m = QRegularExpression(QStringLiteral("(\\d{2})")).match(c);
        double D = m.hasMatch() ? m.captured(1).toDouble() : 0;
        if (isLive()) D = c.contains(QStringLiteral("ER32")) ? 50 : c.contains(QStringLiteral("ER16")) ? 28 : 35;  // somun çapı
        if (D < 8 || D > 60) D = kind == ToolKind::Drill && dia >= 16 ? 32 : 25;
        shankB = shankH = D;
        holderL = isLive() ? 60 : 80;
        holderF = 0;
        headL = 0;
        return;
    }
    // dış kalemler: 25x25 kare sap (SL2500BM taret)
    roundShank = false;
    shankH = shankB = 25;
    holderL = 150;
    QRegularExpressionMatch m = QRegularExpression(QStringLiteral("(\\d{2})(\\d{2})([A-Z]?)")).match(c);
    if (m.hasMatch()) {
        const double h = m.captured(1).toDouble(), b = m.captured(2).toDouble();
        if (h >= 10 && h <= 50 && b >= 10 && b <= 50) { shankH = h; shankB = b; }
        if (!m.captured(3).isEmpty()) holderL = lenOf(m.captured(3)[0], 150);
    }
    const bool groove = kind == ToolKind::ODGroove || kind == ToolKind::Parting;
    holderF = groove ? shankB : shankB + 7;           // PCLNR 2525M12: f = 32
    headL = groove ? std::max(8.0, depthMax) + 12 : 32;
    if (kind == ToolKind::Knurl) { holderF = (width + shankB) / 2; headL = dia + 12; }
}

QString Tool::shankText() const {
    if (roundShank) return QStringLiteral("Ø%1").arg(shankB);
    return QStringLiteral("%1x%2").arg(shankH).arg(shankB);
}

std::vector<Poly> Tool::holder2D() const {
    std::vector<Poly> out;
    const bool in = isInternal();
    const double sg = in ? -1.0 : 1.0;
    const double b = std::max(1.0, shankB), L = std::max(20.0, holderL), f = std::max(0.0, holderF);
    switch (kind) {
    case ToolKind::ODTurn:
    case ToolKind::ODThread: {
        // kesme ucu kafanın köşesinde, sap +X yönünde (radyal); sap Z'de uç ile f arasında
        const double h = std::max(b * 0.8, headL);
        const double zIn = std::max(1.5, 0.35 * std::max(edgeLen, 6.0)), rIn = std::max(1.5, 0.3 * std::max(edgeLen, 6.0));
        out.push_back({{zIn, rIn * 0.6}, {f, rIn * 0.6}, {f, h}, {f - b, h}, {zIn * 0.6, rIn + 0.45 * h}});
        out.push_back({{f - b, h}, {f, h}, {f, L}, {f - b, L}});
        break;
    }
    case ToolKind::ODGroove:
    case ToolKind::Parting: {
        const double w = std::max(0.2, width), dm = std::max(3.0, depthMax + 2);
        if (orient == 1 && kind == ToolKind::ODGroove) {  // eksenel (alın kanalı)
            const double hz = dm + 1;
            out.push_back({{hz, 0}, {hz + b, 0}, {hz + b, 30}, {hz, 30}});
            out.push_back({{hz, 30}, {hz + b, 30}, {hz + b, L}, {hz, L}});
            break;
        }
        const double z0 = refLeft ? 0 : -w;
        const double zs = refLeft ? z0 : z0 + w - b;  // sap kanal ucu ile aynı tarafta düz
        const double hh = std::max(dm + 8, headL);
        // kesme bıçağı (uç tutucusu), sonra genişleyen kafa ve sap
        out.push_back({{z0, sg * 1.0}, {z0 + w, sg * 1.0}, {z0 + w, sg * dm}, {z0, sg * dm}});
        out.push_back({{z0, sg * dm}, {z0 + w, sg * dm}, {refLeft ? zs + b : z0 + w, sg * hh}, {refLeft ? zs : zs, sg * hh}});
        out.push_back({{zs, sg * hh}, {zs + b, sg * hh}, {zs + b, sg * L}, {zs, sg * L}});
        break;
    }
    case ToolKind::IDTurn:
    case ToolKind::IDThread:
    case ToolKind::IDGroove:
    case ToolKind::Broach: {
        // yuvarlak saplı bara: eksen Z boyunca, bara ekseni uçtan f kadar merkeze doğru
        const double c = sg * f;  // bara ekseni (yerel r)
        double z0 = std::max(1.0, 0.25 * std::max(edgeLen, 4.0));
        if (kind == ToolKind::IDGroove || kind == ToolKind::Broach) {
            const double w = kind == ToolKind::Broach ? 6.0 : std::max(0.2, width), zb = refLeft || kind == ToolKind::Broach ? 0 : -w;
            z0 = zb;
            out.push_back({{zb, 0.0}, {zb + w, 0.0}, {zb + w, c + sg * b / 2}, {zb, c + sg * b / 2}});  // bıçak
            z0 = zb + w;
        }
        out.push_back({{z0, c - b / 2}, {L, c - b / 2}, {L, c + b / 2}, {z0, c + b / 2}});
        break;
    }
    case ToolKind::Drill:
    case ToolKind::CenterDrill:
    case ToolKind::LiveAxial: {
        // matkap gövdesinin arkasında yuvarlak tutucu (eksende)
        const double z0 = kind == ToolKind::LiveAxial ? 30 : 40;
        out.push_back({{z0, -b / 2}, {z0 + L, -b / 2}, {z0 + L, b / 2}, {z0, b / 2}});
        break;
    }
    case ToolKind::LiveRadial: {
        const double z0 = 30;
        out.push_back({{z0, -b / 2}, {z0 + L, -b / 2}, {z0 + L, b / 2}, {z0, b / 2}});
        break;
    }
    case ToolKind::Knurl: {
        const double w = std::max(0.5, width), z0 = refLeft ? 0 : -w, h = std::max(headL, dia + 6), zs = z0 + w / 2 - b / 2;
        out.push_back({{z0 - 4, dia * 0.35}, {z0 + w + 4, dia * 0.35}, {z0 + w + 4, h}, {z0 - 4, h}});  // çatal
        out.push_back({{zs, h}, {zs + b, h}, {zs + b, L}, {zs, L}});
        break;
    }
    case ToolKind::Polygon: {
        const double w = std::max(0.5, width), z0 = (refLeft ? 0 : -w) + w, c = dia / 2;
        out.push_back({{z0, c - b / 2}, {z0 + L, c - b / 2}, {z0 + L, c + b / 2}, {z0, c + b / 2}});
        break;
    }
    default: break;
    }
    return out;
}

QJsonObject Tool::toJson() const {
    QJsonObject o;
    o["station"] = station; o["offset"] = offset; o["name"] = name; o["kind"] = int(kind);
    o["insert"] = insert; o["shape"] = QString(shape); o["noseR"] = noseR; o["kappa"] = kappa;
    o["width"] = width; o["depthMax"] = depthMax; o["dia"] = dia; o["pointAngle"] = pointAngle;
    o["edgeLen"] = edgeLen; o["ic"] = ic;
    o["holder"] = holder; o["refLeft"] = refLeft; o["vc"] = vc; o["feed"] = feed; o["doc"] = doc;
    o["orient"] = orient; o["orientAngle"] = orientAngle; o["handRight"] = handRight; o["flipped"] = flipped;
    o["centerline"] = centerline; o["feedPerMin"] = feedPerMin; o["clampDesc"] = clampDesc; o["groupCode"] = groupCode;
    o["codeNo"] = codeNo; o["library"] = library;
    o["endMill"] = endMill; if (tap) { o["tap"] = true; o["pitch"] = pitch; }
    if (kind == ToolKind::Knurl) o["pitch"] = pitch;
    if (kind == ToolKind::Polygon) o["teeth"] = teeth;
    o["fluteLen"] = fluteLen; o["roundShank"] = roundShank; o["shankB"] = shankB; o["shankH"] = shankH; o["holderL"] = holderL;
    o["holderF"] = holderF; o["headL"] = headL;
    if (favorite) o["favorite"] = true;
    return o;
}
void Tool::fromJson(const QJsonObject &o) {
    station = o.value("station").toInt(station); offset = o.value("offset").toInt(offset);
    name = o.value("name").toString(name);
    favorite = o.value("favorite").toBool(false);
    kind = ToolKind(std::clamp(o.value("kind").toInt(int(kind)), 0, int(ToolKind::Count) - 1));
    insert = o.value("insert").toString(insert);
    const QString sh = o.value("shape").toString(QString(shape));
    if (!sh.isEmpty()) shape = sh[0];
    noseR = o.value("noseR").toDouble(noseR); kappa = o.value("kappa").toDouble(kappa);
    width = o.value("width").toDouble(width); depthMax = o.value("depthMax").toDouble(depthMax);
    dia = o.value("dia").toDouble(dia); pointAngle = o.value("pointAngle").toDouble(pointAngle);
    holder = o.value("holder").toString(holder);
    if (o.contains("edgeLen")) edgeLen = o.value("edgeLen").toDouble(edgeLen);
    {  // eski kayıt (kenar uzunluğu yok veya eski varsayılan 12): ISO koddan
        Tool tmp;
        if ((!o.contains("edgeLen") || std::abs(edgeLen - 12) < 1e-9) && tmp.applyIsoInsert(insert)) edgeLen = tmp.edgeLen;
    } ic = o.value("ic").toDouble(ic); refLeft = o.value("refLeft").toBool(refLeft);
    vc = o.value("vc").toDouble(vc); feed = o.value("feed").toDouble(feed); doc = o.value("doc").toDouble(doc);
    orient = o.value("orient").toInt(orient); orientAngle = o.value("orientAngle").toDouble(orientAngle);
    handRight = o.value("handRight").toBool(handRight); flipped = o.value("flipped").toBool(flipped);
    centerline = o.value("centerline").toInt(centerline); feedPerMin = o.value("feedPerMin").toBool(feedPerMin);
    clampDesc = o.value("clampDesc").toString(clampDesc); groupCode = o.value("groupCode").toString(groupCode);
    codeNo = o.value("codeNo").toString(codeNo); library = o.value("library").toString(library);
    endMill = o.value("endMill").toBool(endMill);
    tap = o.value("tap").toBool(false);
    pitch = o.value("pitch").toDouble(pitch);
    teeth = std::clamp(o.value("teeth").toInt(teeth), 1, 12);
    fluteLen = o.value("fluteLen").toDouble(fluteLen);
    if (!o.contains("shankB")) deriveHolder();  // eski kayıt: tutucu kodundan
    else {
        roundShank = o.value("roundShank").toBool(roundShank); shankB = o.value("shankB").toDouble(shankB);
        shankH = o.value("shankH").toDouble(shankH); holderL = o.value("holderL").toDouble(holderL);
        holderF = o.value("holderF").toDouble(holderF); headL = o.value("headL").toDouble(headL);
    }
}

std::vector<Tool> standardTools() {
    std::vector<Tool> v;
    auto add = [&](int st, ToolKind k, const QString &name, const QString &ins, const QString &holder, QChar shape,
                   double rn, double kappa, double vc, double f, double doc) -> Tool & {
        Tool t;
        t.applyIsoInsert(ins);
        t.station = st; t.kind = k; t.name = name; t.insert = ins; t.holder = holder; t.shape = shape;
        t.noseR = rn; t.kappa = kappa; t.vc = vc; t.feed = f; t.doc = doc;
        v.push_back(t);
        return v.back();
    };
    add(1, ToolKind::ODTurn, QStringLiteral("Dış kaba"), QStringLiteral("CNMG 120408"), QStringLiteral("PCLNR 2525M12"), 'C', 0.8, 95, 200, 0.25, 2.0);
    add(2, ToolKind::ODTurn, QStringLiteral("Dış bitirme"), QStringLiteral("DNMG 150404"), QStringLiteral("PDJNR 2525M15"), 'D', 0.4, 93, 250, 0.1, 0.5);
    {
        Tool &t = add(3, ToolKind::ODGroove, QStringLiteral("Dış kanal 3 mm"), QStringLiteral("MGMN 300"), QStringLiteral("MGEHR 2525-3"), 'S', 0.2, 90, 120, 0.06, 0);
        t.width = 3; t.depthMax = 12;
    }
    {
        Tool &t = add(4, ToolKind::ODThread, QStringLiteral("Dış diş"), QStringLiteral("16ER AG60"), QStringLiteral("SER 2525M16"), 'T', 0.0, 90, 120, 0, 0);
        (void)t;
    }
    {
        Tool &t = add(5, ToolKind::Parting, QStringLiteral("Kesme 3 mm"), QStringLiteral("MGMN 300"), QStringLiteral("MGEHR 2525-3"), 'S', 0.2, 90, 100, 0.05, 0);
        t.width = 3; t.depthMax = 30;
    }
    {
        Tool &t = add(6, ToolKind::Drill, QStringLiteral("Matkap Ø16"), QStringLiteral("U-drill / HSS"), QStringLiteral("Matkap tutucu Ø32"), 'R', 0, 0, 80, 0.12, 0);
        t.dia = 16;
    }
    {
        Tool &t = add(7, ToolKind::CenterDrill, QStringLiteral("Punta Ø6"), QStringLiteral("Punta A6.3"), QStringLiteral("Matkap tutucu"), 'R', 0, 0, 30, 0.08, 0);
        t.dia = 6; t.pointAngle = 90;
    }
    {
        Tool &t = add(8, ToolKind::IDTurn, QStringLiteral("İç kaba bara"), QStringLiteral("CCMT 09T308"), QStringLiteral("S16R-SCLCR09"), 'C', 0.8, 95, 160, 0.18, 1.0);
        t.dia = 20;
    }
    {
        Tool &t = add(9, ToolKind::IDTurn, QStringLiteral("İç bitirme bara"), QStringLiteral("DCMT 070204"), QStringLiteral("S12M-SDUCR07"), 'D', 0.4, 93, 200, 0.08, 0.3);
        t.dia = 16;
    }
    {
        Tool &t = add(10, ToolKind::IDThread, QStringLiteral("İç diş"), QStringLiteral("11IR AG60"), QStringLiteral("SIR 0016M11"), 'T', 0.0, 90, 100, 0, 0);
        t.dia = 18;
    }
    {
        Tool &t = add(11, ToolKind::LiveAxial, QStringLiteral("Tahrikli eksenel matkap Ø6.8"), QStringLiteral("HSS-Co"), QStringLiteral("Eksenel ER20"), 'R', 0, 0, 25, 0.1, 0);
        t.dia = 6.8;
    }
    {
        Tool &t = add(12, ToolKind::LiveRadial, QStringLiteral("Tahrikli radyal matkap Ø5"), QStringLiteral("HSS-Co"), QStringLiteral("Radyal ER20"), 'R', 0, 0, 25, 0.1, 0);
        t.dia = 5;
    }
    for (Tool &t : v) t.deriveHolder();
    return v;
}

std::vector<Tool> standardCatalog() {
    std::vector<Tool> v;
    auto turn = [&](const QString &holder, const QString &ins, double kappa, ToolKind k, double vc, double f, double doc, double minBore,
                    const QString &use) {
        Tool t;
        t.kind = k;
        t.applyIsoInsert(ins);
        t.holder = holder;
        t.kappa = kappa;
        t.vc = vc; t.feed = f; t.doc = doc;
        t.dia = minBore;
        t.name = QStringLiteral("%1 %2 Rad %3").arg(holder).arg(t.noseR, 0, 'f', 1).arg(use);
        v.push_back(t);
    };
    const ToolKind OD = ToolKind::ODTurn, ID = ToolKind::IDTurn;
    turn(QStringLiteral("PCLNL-2525-M12"), QStringLiteral("CNMG 120404"), 95, OD, 220, 0.15, 1.5, 0, QStringLiteral("Genel"));
    turn(QStringLiteral("PCLNL-2525-M12"), QStringLiteral("CNMG 120408"), 95, OD, 200, 0.25, 2.5, 0, QStringLiteral("Kaba"));
    turn(QStringLiteral("PCLNL-2525-M12"), QStringLiteral("CNMG 120412"), 95, OD, 180, 0.35, 3.5, 0, QStringLiteral("Ağır Kaba"));
    turn(QStringLiteral("PCLNL-2525-M16"), QStringLiteral("CNMG 160612"), 95, OD, 170, 0.4, 5, 0, QStringLiteral("Ağır Kaba"));
    turn(QStringLiteral("PDJNL-2525-M15"), QStringLiteral("DNMG 150404"), 93, OD, 250, 0.12, 0.5, 0, QStringLiteral("Finish"));
    turn(QStringLiteral("PDJNL-2525-M15"), QStringLiteral("DNMG 150408"), 93, OD, 220, 0.2, 1.5, 0, QStringLiteral("Genel"));
    turn(QStringLiteral("PDJNL-2525-M11"), QStringLiteral("DCMT 11T304"), 93, OD, 250, 0.1, 0.5, 0, QStringLiteral("Finish"));
    turn(QStringLiteral("PDNNN-2525-M15"), QStringLiteral("DNMG 150404"), 62.5, OD, 230, 0.12, 0.8, 0, QStringLiteral("Kopyalama"));
    turn(QStringLiteral("SVJBL-2525-M16"), QStringLiteral("VBMT 160404"), 93, OD, 250, 0.1, 0.5, 0, QStringLiteral("Finish"));
    turn(QStringLiteral("SVLBL-2525-K16"), QStringLiteral("VBMT 160404"), 95, OD, 250, 0.1, 0.5, 0, QStringLiteral("Finish"));
    turn(QStringLiteral("SVVBN-2525-M16"), QStringLiteral("VBMT 160402"), 72.5, OD, 260, 0.08, 0.4, 0, QStringLiteral("Kopyalama"));
    turn(QStringLiteral("MWLNL-2525-M06"), QStringLiteral("WNMG 060408"), 95, OD, 220, 0.25, 2, 0, QStringLiteral("Genel"));
    turn(QStringLiteral("MWLNL-2525-M08"), QStringLiteral("WNMG 080408"), 95, OD, 200, 0.3, 3, 0, QStringLiteral("Kaba"));
    turn(QStringLiteral("MTJNL-2525-M16"), QStringLiteral("TNMG 160408"), 93, OD, 200, 0.25, 2, 0, QStringLiteral("Genel"));
    turn(QStringLiteral("CSKPR-2525-K12"), QStringLiteral("SNMG 120408"), 75, OD, 200, 0.3, 3, 0, QStringLiteral("Alın / Kaba"));
    turn(QStringLiteral("PSBNR-2525-M12"), QStringLiteral("SNMG 120408"), 75, OD, 200, 0.3, 3, 0, QStringLiteral("Kaba"));
    turn(QStringLiteral("SRGCL-2525-M08"), QStringLiteral("RCMT 0803MO"), 90, OD, 180, 0.2, 1.5, 0, QStringLiteral("Buton"));
    turn(QStringLiteral("SRGCL-2525-M10"), QStringLiteral("RCMT 10T3MO"), 90, OD, 180, 0.25, 2, 0, QStringLiteral("Buton"));
    turn(QStringLiteral("S20S-PCLNR-09"), QStringLiteral("CNMG 090308"), 95, ID, 160, 0.18, 1.2, 25, QStringLiteral("İç Kaba"));
    turn(QStringLiteral("S25T-PCLNR-12"), QStringLiteral("CNMG 120408"), 95, ID, 160, 0.2, 1.5, 32, QStringLiteral("İç Kaba"));
    turn(QStringLiteral("S16R-SCLCR-09"), QStringLiteral("CCMT 09T308"), 95, ID, 160, 0.15, 1, 20, QStringLiteral("İç Genel"));
    turn(QStringLiteral("S12M-SDUCR-07"), QStringLiteral("DCMT 070204"), 93, ID, 200, 0.08, 0.3, 16, QStringLiteral("İç Finish"));
    turn(QStringLiteral("S16R-SDUCR-07"), QStringLiteral("DCMT 070204"), 93, ID, 200, 0.08, 0.3, 20, QStringLiteral("İç Finish"));
    turn(QStringLiteral("S20S-SVUCR-11"), QStringLiteral("VCMT 110304"), 93, ID, 200, 0.08, 0.3, 25, QStringLiteral("İç Finish"));
    turn(QStringLiteral("S10K-SCLCR-06"), QStringLiteral("CCMT 060204"), 95, ID, 150, 0.08, 0.5, 12, QStringLiteral("Küçük Delik"));
    auto groove = [&](const QString &holder, const QString &ins, ToolKind k, double w, double depth, double rn, double minBore) {
        Tool t;
        t.kind = k; t.holder = holder; t.insert = ins; t.shape = 'S'; t.width = w; t.depthMax = depth; t.noseR = rn;
        t.edgeLen = w; t.ic = 0; t.kappa = 90; t.dia = minBore;
        t.vc = k == ToolKind::Parting ? 100 : 120; t.feed = k == ToolKind::Parting ? 0.05 : 0.06; t.doc = 0;
        t.name = QStringLiteral("%1 %2 mm %3").arg(holder).arg(w).arg(k == ToolKind::Parting ? QStringLiteral("Kesme") : QStringLiteral("Kanal"));
        v.push_back(t);
    };
    groove(QStringLiteral("MGEHL-2525-2"), QStringLiteral("MGMN 200"), ToolKind::ODGroove, 2, 10, 0.2, 0);
    groove(QStringLiteral("MGEHL-2525-3"), QStringLiteral("MGMN 300"), ToolKind::ODGroove, 3, 12, 0.2, 0);
    groove(QStringLiteral("MGEHL-2525-4"), QStringLiteral("MGMN 400"), ToolKind::ODGroove, 4, 14, 0.4, 0);
    groove(QStringLiteral("MGEHL-2525-5"), QStringLiteral("MGMN 500"), ToolKind::ODGroove, 5, 16, 0.4, 0);
    groove(QStringLiteral("MGIVR-2520-3"), QStringLiteral("MGMN 300"), ToolKind::IDGroove, 3, 5, 0.2, 25);
    groove(QStringLiteral("SPB-26-3"), QStringLiteral("SP 300"), ToolKind::Parting, 3, 30, 0.2, 0);
    groove(QStringLiteral("SPB-32-4"), QStringLiteral("SP 400"), ToolKind::Parting, 4, 40, 0.3, 0);
    groove(QStringLiteral("MGEHL-2525-3 Kesme"), QStringLiteral("MGMN 300"), ToolKind::Parting, 3, 25, 0.2, 0);
    // alın (yan) kanal: eksenel oryantasyon
    for (double w : {3.0, 4.0}) {
        groove(QStringLiteral("Eksenel kanal 2525-%1").arg(w), QStringLiteral("MGMN %1").arg(int(w * 100)), ToolKind::ODGroove, w, 8, 0.2, 0);
        v.back().orient = 1;
        v.back().name = QStringLiteral("Eksenel kanal 2525-%1 %1 mm Yan Kanal").arg(w);
    }
    auto thread = [&](const QString &holder, const QString &ins, ToolKind k, double minBore, const QString &use) {
        Tool t;
        t.kind = k; t.holder = holder; t.insert = ins; t.shape = 'T'; t.noseR = 0; t.edgeLen = 16; t.ic = 9.525; t.dia = minBore;
        t.vc = 120; t.feed = 0; t.doc = 0;
        t.name = QStringLiteral("%1 %2").arg(holder, use);
        v.push_back(t);
    };
    thread(QStringLiteral("SER-2525-M16"), QStringLiteral("16ER AG60"), ToolKind::ODThread, 0, QStringLiteral("Dış Diş 60°"));
    thread(QStringLiteral("SER-2525-M16"), QStringLiteral("16ER 1.5ISO"), ToolKind::ODThread, 0, QStringLiteral("Dış Diş M x1.5"));
    thread(QStringLiteral("SIR-0020-M16"), QStringLiteral("16IR AG60"), ToolKind::IDThread, 25, QStringLiteral("İç Diş 60°"));
    thread(QStringLiteral("SIR-0016-M11"), QStringLiteral("11IR A60"), ToolKind::IDThread, 18, QStringLiteral("İç Diş 60°"));
    auto drill = [&](const QString &name, ToolKind k, double d, double pa, double vc, double f) {
        Tool t;
        t.kind = k; t.dia = d; t.pointAngle = pa; t.vc = vc; t.feed = f; t.shape = 'R'; t.noseR = 0; t.doc = 0; t.edgeLen = 0;
        t.insert = k == ToolKind::Drill && d >= 16 ? QStringLiteral("U-drill") : QStringLiteral("HSS-Co");
        t.holder = k == ToolKind::LiveAxial ? QStringLiteral("Eksenel tahrikli ER20") : k == ToolKind::LiveRadial ? QStringLiteral("Radyal tahrikli ER20") : QStringLiteral("Matkap tutucu Ø32");
        t.name = name;
        v.push_back(t);
    };
    for (double d : {5.0, 6.8, 8.5, 10.2, 12.0})
        drill(QStringLiteral("Matkap Ø%1").arg(d), ToolKind::Drill, d, 118, 30, 0.1);
    for (double d : {16.0, 20.0, 25.0, 30.0})
        drill(QStringLiteral("U-drill Ø%1 2xD").arg(d), ToolKind::Drill, d, 140, 150, 0.1);
    drill(QStringLiteral("Punta A3.15"), ToolKind::CenterDrill, 3.15, 60, 25, 0.06);
    drill(QStringLiteral("Punta A6.3"), ToolKind::CenterDrill, 6.3, 60, 25, 0.08);
    drill(QStringLiteral("NC punta Ø10 90°"), ToolKind::CenterDrill, 10, 90, 30, 0.08);
    for (double d : {5.0, 6.8, 8.5})
        drill(QStringLiteral("Tahrikli eksenel matkap Ø%1").arg(d), ToolKind::LiveAxial, d, 118, 25, 0.1);
    for (double d : {5.0, 6.8})
        drill(QStringLiteral("Tahrikli radyal matkap Ø%1").arg(d), ToolKind::LiveRadial, d, 118, 25, 0.1);
    // Standart tahrikli parmak frezeler (karbür, 4 ağız, ER20 / ER32): eksenel (alından, G12.1) ve radyal (yandan, G07.1)
    auto mill = [&](ToolKind k, double d, int flutes) {
        Tool t;
        t.kind = k; t.dia = d; t.endMill = true; t.pointAngle = 180; t.shape = 'R'; t.noseR = 0; t.doc = 0; t.edgeLen = 0;
        t.fluteLen = std::round(d * 2.5);
        t.vc = 100;                                 // m/dk (karbür, çelik)
        t.feed = std::round(flutes * std::clamp(0.006 * d, 0.02, 0.08) * 1000) / 1000;  // mm/dev = ağız sayısı x fz
        t.insert = QStringLiteral("Karbür %1 ağız").arg(flutes);
        const QString er = d > 12 ? QStringLiteral("ER32") : QStringLiteral("ER20");
        t.holder = k == ToolKind::LiveAxial ? QStringLiteral("Eksenel tahrikli %1").arg(er) : QStringLiteral("Radyal tahrikli %1").arg(er);
        t.name = QStringLiteral("%1 parmak freze Ø%2").arg(k == ToolKind::LiveAxial ? QStringLiteral("Tahrikli eksenel") : QStringLiteral("Tahrikli radyal")).arg(d);
        v.push_back(t);
    };
    for (double d : {3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 12.0, 16.0}) mill(ToolKind::LiveAxial, d, d < 5 ? 3 : 4);
    for (double d : {3.0, 4.0, 5.0, 6.0, 8.0, 10.0, 12.0}) mill(ToolKind::LiveRadial, d, d < 5 ? 3 : 4);
    // Makine kılavuzları (metrik kaba diş): eksende ve tahrikli
    auto tap = [&](ToolKind k, double d, double pitch) {
        Tool t;
        t.kind = k; t.dia = d; t.tap = true; t.pitch = pitch; t.pointAngle = 179; t.shape = 'R'; t.noseR = 0; t.doc = 0; t.edgeLen = 0;
        t.vc = 10; t.feed = pitch;
        t.insert = QStringLiteral("HSS-E");
        t.holder = k == ToolKind::LiveAxial ? QStringLiteral("Eksenel tahrikli ER20") : k == ToolKind::LiveRadial ? QStringLiteral("Radyal tahrikli ER20") : QStringLiteral("Kılavuz tutucu Ø32");
        t.name = QStringLiteral("%1 M%2x%3").arg(k == ToolKind::LiveAxial ? QStringLiteral("Tahrikli eksenel kılavuz") : k == ToolKind::LiveRadial ? QStringLiteral("Tahrikli radyal kılavuz") : QStringLiteral("Kılavuz")).arg(d).arg(pitch);
        v.push_back(t);
    };
    for (const auto &[d, pt] : std::initializer_list<std::pair<double, double>>{{4, 0.7}, {5, 0.8}, {6, 1}, {8, 1.25}, {10, 1.5}, {12, 1.75}, {16, 2}, {20, 2.5}})
        tap(ToolKind::Drill, d, pt);
    for (ToolKind k : {ToolKind::LiveAxial, ToolKind::LiveRadial})
        for (const auto &[d, pt] : std::initializer_list<std::pair<double, double>>{{4, 0.7}, {5, 0.8}, {6, 1}, {8, 1.25}, {10, 1.5}}) tap(k, d, pt);
    // Tırtıl tekerleri, poligon kafası, kama kanalı kalemleri
    for (double pt : {0.6, 0.8, 1.0, 1.2, 1.6}) {
        Tool t;
        t.kind = ToolKind::Knurl; t.pitch = pt; t.width = 10; t.dia = 20; t.noseR = 0; t.shape = 'R'; t.edgeLen = 0;
        t.vc = 25; t.feed = 0.15; t.doc = 0;
        t.insert = QStringLiteral("Teker Ø20x10");
        t.holder = QStringLiteral("Tırtıl kateri 2525");
        t.name = QStringLiteral("Tırtıl %1 mm").arg(pt);
        v.push_back(t);
    }
    for (const auto &[n, what] : std::initializer_list<std::pair<int, const char *>>{{3, "altıgen"}, {2, "kare"}, {4, "sekizgen"}}) {
        Tool t;
        t.kind = ToolKind::Polygon; t.teeth = n; t.dia = 80; t.width = 6; t.noseR = 0; t.shape = 'S'; t.edgeLen = 0;
        t.vc = 200; t.feed = 0.05; t.doc = 0.5;
        t.insert = QStringLiteral("%1 uç").arg(n);
        t.holder = QStringLiteral("Poligon kafası Ø80");
        t.name = QStringLiteral("Poligon kafası Ø80 %1 uç (%2)").arg(n).arg(QString::fromUtf8(what));
        v.push_back(t);
    }
    for (const auto &[kw, bore, dm] : std::initializer_list<std::tuple<double, double, double>>{{4, 11, 3}, {5, 13, 3.5}, {6, 18, 4}, {8, 23, 5}, {10, 31, 5}, {12, 39, 5}, {14, 45, 6}}) {
        Tool t;
        t.kind = ToolKind::Broach; t.width = kw; t.dia = bore; t.depthMax = dm; t.noseR = 0; t.shape = 'S'; t.edgeLen = 0;
        t.vc = 5; t.feed = 0; t.doc = 0;
        t.insert = QStringLiteral("HSS-Co %1 mm").arg(kw);
        t.holder = QStringLiteral("Kama kalemi Ø%1").arg(std::round(bore / 1.25));
        t.name = QStringLiteral("Kama kanalı kalemi %1 mm").arg(kw);
        v.push_back(t);
    }
    int st = 1;
    for (Tool &t : v) t.station = st++ > 99 ? 99 : st - 1;
    for (Tool &t : v) t.station = 0;  // depoda istasyon yok: tarete eklerken verilir
    for (Tool &t : v) t.deriveHolder();
    return v;
}

// ---------------- İşlemler ----------------

QStringList opKindNames() {
    return {QStringLiteral("Alın Tornalama"),          QStringLiteral("Kaba Tornalama (dış)"),  QStringLiteral("Finish Tornalama (dış)"),
            QStringLiteral("Kaba Tornalama (iç)"),     QStringLiteral("Finish Tornalama (iç)"), QStringLiteral("Kaba Kanal (dış)"),
            QStringLiteral("Kaba Kanal (iç)"),         QStringLiteral("Kesme"),                 QStringLiteral("Diş (dış, G76)"),
            QStringLiteral("Diş (iç, G76)"),           QStringLiteral("Delik"),                 QStringLiteral("Punta"),
            QStringLiteral("C ekseni eksenel delik"),  QStringLiteral("C ekseni radyal delik"), QStringLiteral("Düz Tornalama"),
            QStringLiteral("Dalgaformu Tornalama"),    QStringLiteral("Kaba Profil"),           QStringLiteral("Diş Profili"),
            QStringLiteral("Finish Kanal"),            QStringLiteral("Yan Kaba Kanal"),        QStringLiteral("Yan Finish Kanal"),
            QStringLiteral("Alından Freze (G12.1)"),  QStringLiteral("Yandan Freze (C ekseni)"),
            QStringLiteral("Kılavuz (eksende)"),       QStringLiteral("Alından Kılavuz (C ekseni)"), QStringLiteral("Yandan Kılavuz (C ekseni)"),
            QStringLiteral("Tırtıl"), QStringLiteral("Poligon Tornalama"), QStringLiteral("Kama Kanalı Vurma (iç)")};
}
QString opKindName(OpKind k) { return opKindNames().value(int(k)); }

ToolKind defaultToolKind(OpKind k) {
    switch (k) {
    case OpKind::Face: case OpKind::RoughOD: case OpKind::FinishOD: return ToolKind::ODTurn;
    case OpKind::RoughID: case OpKind::FinishID: return ToolKind::IDTurn;
    case OpKind::GrooveOD: return ToolKind::ODGroove;
    case OpKind::GrooveID: return ToolKind::IDGroove;
    case OpKind::Part: return ToolKind::Parting;
    case OpKind::ThreadOD: return ToolKind::ODThread;
    case OpKind::ThreadID: return ToolKind::IDThread;
    case OpKind::Drill: case OpKind::Tap: return ToolKind::Drill;
    case OpKind::CenterDrill: return ToolKind::CenterDrill;
    case OpKind::CDrillAxial: case OpKind::CTapAxial: return ToolKind::LiveAxial;
    case OpKind::CDrillRadial: case OpKind::CTapRadial: return ToolKind::LiveRadial;
    case OpKind::CMillFace: return ToolKind::LiveAxial;
    case OpKind::CMillSide: return ToolKind::LiveRadial;
    case OpKind::ThreadProfile: return ToolKind::ODThread;
    case OpKind::Knurl: return ToolKind::Knurl;
    case OpKind::Polygon: return ToolKind::Polygon;
    case OpKind::KeySlot: return ToolKind::Broach;
    case OpKind::FinishGroove: case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish: return ToolKind::ODGroove;
    default: return ToolKind::ODTurn;
    }
}

bool opIsOutside(OpKind k, const Tool *t) {
    switch (k) {
    case OpKind::RoughID: case OpKind::FinishID: case OpKind::GrooveID: case OpKind::ThreadID: case OpKind::KeySlot: return false;
    case OpKind::StraightTurn: case OpKind::WaveTurn: case OpKind::RoughProfile: case OpKind::ThreadProfile:
    case OpKind::FinishGroove:
        return !t || !t->isInternal();
    default: return true;
    }
}

OpKind sideVariant(OpKind k, bool internal) {
    switch (k) {
    case OpKind::RoughOD: case OpKind::RoughID: return internal ? OpKind::RoughID : OpKind::RoughOD;
    case OpKind::FinishOD: case OpKind::FinishID: return internal ? OpKind::FinishID : OpKind::FinishOD;
    case OpKind::GrooveOD: case OpKind::GrooveID: return internal ? OpKind::GrooveID : OpKind::GrooveOD;
    case OpKind::ThreadOD: case OpKind::ThreadID: return internal ? OpKind::ThreadID : OpKind::ThreadOD;
    default: return k;
    }
}

bool opHasSimpleLeads(OpKind k) {
    switch (k) {
    case OpKind::Face: case OpKind::StraightTurn: case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::FinishGroove:
    case OpKind::Part: case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish: return true;
    default: return false;
    }
}

bool opHasSpeedWave(OpKind k) {
    return !isCDrill(k) && !isCMill(k) && !isTap(k) && k != OpKind::ThreadOD && k != OpKind::ThreadID && k != OpKind::ThreadProfile && k != OpKind::Knurl && k != OpKind::Polygon &&
           k != OpKind::KeySlot;
}

bool toolFits(OpKind op, ToolKind t) {
    const ToolKind d = defaultToolKind(op);
    if (t == d) return true;
    if (op == OpKind::GrooveOD && t == ToolKind::Parting) return true;
    if (op == OpKind::Part && t == ToolKind::ODGroove) return true;
    if ((op == OpKind::Drill || op == OpKind::CenterDrill) && (t == ToolKind::Drill || t == ToolKind::CenterDrill)) return true;
    switch (op) {
    case OpKind::StraightTurn: case OpKind::WaveTurn: case OpKind::RoughProfile: return t == ToolKind::ODTurn || t == ToolKind::IDTurn;
    case OpKind::ThreadProfile: return t == ToolKind::ODThread || t == ToolKind::IDThread;
    case OpKind::FinishGroove: return t == ToolKind::ODGroove || t == ToolKind::IDGroove || t == ToolKind::Parting;
    case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish: return t == ToolKind::ODGroove;
    default: return false;
    }
}

bool toolFits(OpKind op, const Tool &t) {
    if (!toolFits(op, t.kind)) return false;
    return t.tap == isTap(op);
}

bool opHasZRange(OpKind k) {
    switch (k) {
    case OpKind::RoughOD: case OpKind::FinishOD: case OpKind::RoughID: case OpKind::FinishID: case OpKind::StraightTurn:
    case OpKind::WaveTurn: case OpKind::RoughProfile: case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::FinishGroove:
    case OpKind::ThreadOD: case OpKind::ThreadID: case OpKind::ThreadProfile: case OpKind::Drill:
    case OpKind::CMillFace: case OpKind::CMillSide:
        return true;
    default: return false;
    }
}

double OpParams::threadStartZ(int starts) const {
    const double P = std::max(0.1, pitch), lead = P * std::max(1, starts), gap = std::max(3 * lead, 2.0);
    const double full = threadZ0 + gap;
    if (!zRange || zrFrom >= threadZ0) return full;
    // tam boy dişin başlangıcından tam adım katı kadar geride: aralık aralık çekilen diş üst üste gelir
    return full - lead * std::floor((threadZ0 - zrFrom) / lead + 1e-9);
}

QJsonObject OpParams::toJson() const {
    QJsonObject o;
#define J(x) o[#x] = x;
    J(station) J(css) J(vc) J(rpm) J(maxRpm) J(feed) J(coolant) J(comment) J(doc) J(allowX) J(allowZ) J(retract)
    J(clearance) J(limitZ) J(zFrom) J(zTo) J(profilePass) J(useCycle) J(startDia) J(faceToDia) J(finishPasses)
    J(autoGroove) J(grooveZ) J(grooveWidth) J(grooveDia) J(stepPct) J(peck) J(partDia) J(slowDist) J(slowPct)
    J(pitch) J(threadDia) J(threadZ0) J(threadZ1) J(threadDepth) J(firstCut) J(minCut) J(finishAllow) J(springPasses)
    J(infeedAngle) J(chamferOut) J(autoThread) J(depth) J(fullDiaDepth) J(dwell) J(pcd) J(holeCount) J(startAngle)
    J(radialZ) J(liveRpm) J(liveFeed)
    J(useConstOffset) J(constOffset) J(evenDoc) J(stepCleanup) J(stockMode) J(compMode) J(approachType) J(feedPct)
    J(plungePct) J(leadRadiusAsDoc) J(leadInAngle) J(leadInLen) J(leadInRadius) J(leadOutAngle) J(leadOutLen) J(leadOutRadius)
    J(retractAngle) J(extStartStock) J(extEndStock) J(extStart) J(extEnd) J(linkType) J(toolAngleLimit) J(ignoreUndercuts) J(roughStrategy) J(docDecrement) J(docMin) J(avoidNotch) J(idFromSolid) J(idSolidMode) J(idSolidStep)
    J(toolWidthOverride) J(cutDir) J(minCutLen) J(lastDoc) J(limitX) J(xMin) J(xMax) J(straightDia) J(straightZ)
    J(rampAngle) J(docMinPct) J(profileShiftX) J(profileShiftZ) J(threadDia2) J(threadStarts) J(flankInfeed)
    J(grooveFinishAllow) J(grooveFinishPass) J(grooveOrder) J(fgInnerDia) J(fgOuterDia) J(fgDepth) J(fgFaceZ) J(drillCycle) J(rpmDirect)
    J(millDoc) J(millStepPct) J(millSideAllow) J(millFloorAllow) J(millPlungePct) J(millSideMode)
    J(zRange) J(zrFrom) J(zrTo)
    J(threadStd) J(threadSize) J(threadTaper) J(speedWave) J(knurlDia) J(knurlZ0) J(knurlZ1) J(knurlDepth) J(knurlCross)
    J(polySides) J(polyAF) J(polyDia) J(polyZ0) J(polyZ1) J(polyReverse) J(keyBore) J(keyWidth) J(keyDepth) J(keyZ0) J(keyZ1) J(keyStep)
    J(partCorner) J(barPull) J(pullCount) J(pullDepth) J(pullZ) J(pullLast) J(pullCounter) J(pullM30Counts) J(pullDwellStop) J(pullDwellOpen) J(pullDwellClose) J(pullDwellStart)
#undef J
    return o;
}

void OpParams::fromJson(const QJsonObject &o) {
#define JD(x) x = o.value(#x).toDouble(x);
#define JI(x) x = o.value(#x).toInt(x);
#define JB(x) x = o.value(#x).toBool(x);
    JI(station) JB(css) JD(vc) JI(rpm) JI(maxRpm) JD(feed) JB(coolant) comment = o.value("comment").toString(comment);
    JD(doc) JD(allowX) JD(allowZ) JD(retract) JD(clearance) JB(limitZ) JD(zFrom) JD(zTo) JB(profilePass) JB(useCycle)
    JD(startDia) JD(faceToDia) JI(finishPasses) JB(autoGroove) JD(grooveZ) JD(grooveWidth) JD(grooveDia) JD(stepPct)
    JD(peck) JD(partDia) JD(slowDist) JD(slowPct) JD(pitch) JD(threadDia) JD(threadZ0) JD(threadZ1) JD(threadDepth)
    JD(firstCut) JD(minCut) JD(finishAllow) JI(springPasses) JI(infeedAngle) JD(chamferOut) JB(autoThread) JD(depth)
    JB(fullDiaDepth) JD(dwell) JD(pcd) JI(holeCount) JD(startAngle) JD(radialZ) JI(liveRpm) JD(liveFeed)
    JB(useConstOffset) JD(constOffset) JB(evenDoc) JB(stepCleanup) JI(stockMode) JI(compMode) JI(approachType) JD(feedPct)
    JD(plungePct) JB(leadRadiusAsDoc) JD(leadInAngle) JD(leadInLen) JD(leadInRadius) JD(leadOutAngle) JD(leadOutRadius)
    // eski kayıtlarda çıkış uzunluğu giriş uzunluğuydu
    leadOutLen = o.contains("leadOutLen") ? o.value("leadOutLen").toDouble(leadOutLen) : (leadOutAngle > 1e-6 ? leadInLen : 0.0);
    JD(retractAngle) JB(extStartStock) JB(extEndStock) JD(extStart) JD(extEnd) JI(linkType) JB(toolAngleLimit) JB(ignoreUndercuts) JI(roughStrategy) JD(docDecrement) JD(docMin) JB(avoidNotch) JB(idFromSolid) JI(idSolidMode) JD(idSolidStep)
    JD(toolWidthOverride) JI(cutDir) JD(minCutLen) JD(lastDoc) JB(limitX) JD(xMin) JD(xMax) JD(straightDia) JD(straightZ)
    JD(rampAngle) JD(docMinPct) JD(profileShiftX) JD(profileShiftZ) JD(threadDia2) JI(threadStarts) JB(flankInfeed)
    JD(grooveFinishAllow) JB(grooveFinishPass) JI(grooveOrder) JD(fgInnerDia) JD(fgOuterDia) JD(fgDepth) JD(fgFaceZ) JI(drillCycle) JB(rpmDirect)
    JD(millDoc) JD(millStepPct) JD(millSideAllow) JD(millFloorAllow) JD(millPlungePct) JI(millSideMode)
    JB(zRange) JD(zrFrom) JD(zrTo)
    JI(threadStd) threadSize = o.value("threadSize").toString(threadSize); JD(threadTaper) JB(speedWave) JD(knurlDia) JD(knurlZ0) JD(knurlZ1) JD(knurlDepth) JB(knurlCross)
    JI(polySides) JD(polyAF) JD(polyDia) JD(polyZ0) JD(polyZ1) JB(polyReverse) JD(keyBore) JD(keyWidth) JD(keyDepth) JD(keyZ0) JD(keyZ1) JD(keyStep)
    JI(partCorner) JB(barPull) JI(pullCount) JD(pullDepth) JD(pullZ) JB(pullLast) JB(pullCounter) JB(pullM30Counts) JD(pullDwellStop) JD(pullDwellOpen) JD(pullDwellClose) JD(pullDwellStart)
    // v0.38: "İlerleme Yüzdesi" kaldırıldı (ilerleme tek yerde): eski yüzde ilerlemeye katılır
    if (std::abs(feedPct - 100) > 1e-6) {
        feed *= std::clamp(feedPct, 1.0, 1000.0) / 100.0;
        feedPct = 100;
    }
    // v0.38: Kısmi işleme kaldırıldı
    limitZ = false;
    limitX = false;
#undef JD
#undef JI
#undef JB
}

QJsonObject Operation::toJson() const {
    QJsonObject o;
    o["kind"] = int(kind);
    o["name"] = name;
    o["params"] = p.toJson();
    if (mill.valid()) o["mill"] = mill.toJson();
    return o;
}
void Operation::fromJson(const QJsonObject &o) {
    kind = OpKind(std::clamp(o.value("kind").toInt(int(kind)), 0, int(OpKind::Count) - 1));
    name = o.value("name").toString();
    const QJsonObject po = o.value("params").toObject();
    mill = MillGeom();
    if (o.contains("mill")) mill.fromJson(o.value("mill").toObject());
    p.fromJson(po);
    // eski kayıtlarda bu işlemlerde giriş / çıkış yoktu: program değişmesin
    if (opHasSimpleLeads(kind) && !po.contains("leadOutLen")) p.leadInLen = p.leadOutLen = 0;
    dirty = true;
}

const Tool *Job::tool(int station) const {
    for (const Tool &t : tools)
        if (t.station == station) return &t;
    return nullptr;
}

QJsonObject Job::toJson() const {
    QJsonObject o;
    QJsonObject s;
    s["axis"] = setup.axis; s["frontAtMax"] = setup.frontAtMax; s["autoCenter"] = setup.autoCenter;
    s["centerA"] = setup.centerA; s["centerB"] = setup.centerB;
    s["drawAxis"] = setup.drawAxis;
    s["datumRef"] = setup.datumRef; s["datumEnd"] = setup.datumEnd;
    if (setup.hasRotation()) {
        QJsonArray ra;
        for (double v : setup.rot) ra.append(v);
        s["rot"] = ra;
    }
    o["setup"] = s;
    o["material"] = material;
    o["source"] = source;
    o["stock"] = stock.toJson();
    QJsonArray ta, oa;
    for (const Tool &t : tools) ta.append(t.toJson());
    for (const Operation &op : ops) oa.append(op.toJson());
    o["tools"] = ta;
    o["ops"] = oa;
    return o;
}

void Job::fromJson(const QJsonObject &o) {
    const QJsonObject s = o.value("setup").toObject();
    setup.axis = s.value("axis").toInt(setup.axis);
    setup.frontAtMax = s.value("frontAtMax").toBool(setup.frontAtMax);
    setup.autoCenter = s.value("autoCenter").toBool(setup.autoCenter);
    setup.centerA = s.value("centerA").toDouble(); setup.centerB = s.value("centerB").toDouble();
    setup.drawAxis = s.value("drawAxis").toInt(setup.drawAxis);
    setup.datumRef = s.value("datumRef").toInt(0);
    setup.datumEnd = s.value("datumEnd").toInt(0);
    setup.setRotation(QMatrix4x4());
    const QJsonArray ra = s.value("rot").toArray();
    if (ra.size() == 16)
        for (int i = 0; i < 16; ++i) setup.rot[size_t(i)] = ra[i].toDouble();
    material = o.value("material").toInt(material);
    source = o.value("source").toInt(source);
    stock.fromJson(o.value("stock").toObject());
    if (o.contains("tools")) {
        tools.clear();
        for (const QJsonValue &v : o.value("tools").toArray()) { Tool t; t.fromJson(v.toObject()); tools.push_back(t); }
    }
    ops.clear();
    for (const QJsonValue &v : o.value("ops").toArray()) { Operation op; op.fromJson(v.toObject()); ops.push_back(op); }
}

namespace {

// Profil üzerindeki kanallar (iki yanı daha yüksek çukurlar). Dış: (zBack, zFront) aralıkları
std::vector<std::pair<double, double>> findGrooves(const Profile &prof, bool outside) {
    std::vector<std::pair<double, double>> out;
    const Poly &p = outside ? prof.outer : prof.inner;
    if (p.size() < 3) return out;
    // ince örnekleme
    const double step = 0.02;
    std::vector<double> zs, rs;
    for (double z = -kEps; z > prof.zMin + kEps; z -= step) {
        zs.push_back(z);
        rs.push_back(outside ? prof.outerAt(z) : prof.innerAt(z));
    }
    for (const QPointF &q : p)
        for (double z : {q.x() - kEps, q.x() + kEps})
            if (z < 0 && z > prof.zMin) { zs.push_back(z); rs.push_back(outside ? prof.outerAt(z) : prof.innerAt(z)); }
    std::vector<size_t> idx(zs.size());
    for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t b) { return zs[a] > zs[b]; });
    const size_t n = idx.size();
    std::vector<double> mf(n), mb(n);
    for (size_t k = 0; k < n; ++k) {
        const double r = rs[idx[k]];
        mf[k] = k == 0 ? r : (outside ? std::max(mf[k - 1], r) : std::min(mf[k - 1], r));
    }
    for (size_t k = n; k-- > 0;) {
        const double r = rs[idx[k]];
        mb[k] = k == n - 1 ? r : (outside ? std::max(mb[k + 1], r) : std::min(mb[k + 1], r));
    }
    bool in = false;
    double z0 = 0, zl = 0;
    for (size_t k = 0; k < n; ++k) {
        const double r = rs[idx[k]];
        const double wall = outside ? std::min(mf[k], mb[k]) : std::max(mf[k], mb[k]);
        const double depth = outside ? wall - r : r - wall;
        const bool g = depth > 0.05 && r >= 0;
        if (g && !in) { in = true; z0 = zs[idx[k]]; }
        if (g) zl = zs[idx[k]];
        if (!g && in) { in = false; out.emplace_back(zl, z0); }
    }
    if (in) out.emplace_back(zl, z0);
    // sınır noktalarını köşelere oturt
    for (auto &g : out) {
        g.first = std::round(g.first / 1e-3) * 1e-3;
        g.second = std::round(g.second / 1e-3) * 1e-3;
    }
    return out;
}

double stockR(const Job &job) { return job.stock.diameter / 2; }

// Ön delik yarıçapı: kütük deliği veya önceki matkaplar
double drillR(const Job &job, int index) {
    double r = job.stock.boreDia / 2;
    for (int i = 0; i < index && i < int(job.ops.size()); ++i)
        if (job.ops[i].kind == OpKind::Drill)
            if (const Tool *t = job.tool(job.ops[i].p.station)) r = std::max(r, t->dia / 2);
    return r;
}

// İç işlemler için başlangıç yarıçapı: kütük deliği veya önceki matkap
double boreStartR(const Job &job, int index) {
    double r = job.stock.boreDia / 2;
    for (int i = 0; i < index && i < int(job.ops.size()); ++i) {
        const Operation &o = job.ops[i];
        if (o.kind == OpKind::Drill) {
            if (const Tool *t = job.tool(o.p.station)) r = std::max(r, t->dia / 2);
        }
        if (o.kind == OpKind::RoughID || o.kind == OpKind::FinishID) {
            // önceki iç işlemin ulaştığı yarıçap
            for (const Move &m : o.moves)
                if (m.type == Move::Feed) r = std::max(r, std::min(m.r, job.profile.maxR));
        }
    }
    return r;
}

// ---- Z aralığı ----
// Yalnız seçilen Z aralığı işlenirken aralığın dışında kalan malzeme (önceki işlemlerden sonra) takımın giremeyeceği yerdir
struct ZSpan {
    bool on = false;
    bool front = true;            // alından başlıyor: önünde malzeme yok sayılır
    double zt = 1e9, zb = -1e9;   // ön ve arka sınır
    PathsD rem, obs;              // kalan malzeme; aralık dışında kalan kısmı
};

PathsD clipZ(const PathsD &p, double zLo, double zHi) {
    if (zHi <= zLo) return {};
    return Intersect(p, PathsD{{PointD(zLo, -1e4), PointD(zHi, -1e4), PointD(zHi, 1e4), PointD(zLo, 1e4)}}, FillRule::NonZero, 4);
}

ZSpan zSpan(const Job &job, const OpParams &p, int index) {
    ZSpan s;
    if (!p.zRange) return s;
    s.on = true;
    s.front = p.zrFrom >= -1e-6;
    if (!s.front) s.zt = p.zrFrom;
    s.zb = p.zrTo;
    s.rem = toPaths(index > 0 && !job.ops.empty() ? simulate(job, std::min(index, int(job.ops.size())) - 1, -1).remaining : stockRegion(job.stock));
    s.obs = clipZ(s.rem, -1e4, s.zb);
    if (!s.front)
        for (PathD &q : clipZ(s.rem, s.zt, 1e4)) s.obs.push_back(std::move(q));
    return s;
}

// [zLo, zHi] arasında malzemenin en dış (outside) / en iç yarıçapı. Malzeme yoksa none
double materialEdge(const PathsD &rem, double zLo, double zHi, bool outside, double none) {
    double best = none;
    bool f = false;
    for (const PathD &q : clipZ(rem, zLo, zHi))
        for (const PointD &pt : q) {
            best = !f ? pt.y : outside ? std::max(best, pt.y) : std::min(best, pt.y);
            f = true;
        }
    return best;
}

// Aralıktaki merkez yolu: parça (F) ile aralık dışındaki malzemenin (O) zarfı. Parçada inme açısı descent, aralığın
// önündeki malzemeden aşağı inişte takımın kendi açısı (entry) geçerlidir. fullZ: tam ölçüye ulaşılan ilk z (hiç yoksa -1e9)
Poly rangeEnvelope(const PathsD &F, const PathsD &O, bool outside, double zHi, double zLo, double descent, double entry, double *fullZ = nullptr) {
    const EdgeSet ef(F), eo(O);
    Poly out;
    if (fullZ) *fullZ = -1e9;
    if (ef.edges.empty()) return out;
    const double zTop = std::max(zHi, ef.zHi);
    zLo = std::max(zLo, ef.zLo);
    if (zHi <= zLo) return out;
    const double step = std::max(0.02, (zTop - zLo) / 4000.0);
    std::vector<double> zs = ef.samples(zTop, zLo, step);
    const std::vector<double> zo = eo.samples(zTop, zLo, step);
    zs.insert(zs.end(), zo.begin(), zo.end());
    zs.push_back(zHi);
    std::sort(zs.begin(), zs.end(), std::greater<double>());
    const double sg = outside ? 1.0 : -1.0;
    const double tp = std::tan(deg(std::clamp(descent, 0.0, 89.0))), te = std::tan(deg(std::clamp(entry, 0.0, 89.0)));
    double uP = -1e9, uO = -1e9, prev = zTop;
    for (double z : zs) {
        const double a = outside ? ef.top(z) : ef.bottom(z), b = eo.edges.empty() ? kNone : outside ? eo.top(z) : eo.bottom(z);
        uP = std::max(a == kNone ? -1e9 : sg * a, uP > -1e8 ? uP - tp * (prev - z) : -1e9);
        uO = std::max(b == kNone ? -1e9 : sg * b, uO > -1e8 ? uO - te * (prev - z) : -1e9);
        prev = z;
        const double u = std::max(uP, uO);
        if (z > zHi + 1e-9 || u < -1e8) continue;
        if (fullZ && *fullZ < -1e8 && uP > -1e8 && uO <= uP + 0.005) *fullZ = z;
        out.emplace_back(z, sg * u);
    }
    return simplify(out, 0.0015);
}

// Yolun z'den önceki (alın tarafı) kısmını atar
Poly trimFront(const Poly &p, double z) {
    Poly out;
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i].x() > z + 1e-9) continue;
        if (out.empty() && i > 0 && p[i - 1].x() > p[i].x() + 1e-9 && p[i].x() < z - 1e-9)
            out.emplace_back(z, p[i - 1].y() + (p[i].y() - p[i - 1].y()) * (p[i - 1].x() - z) / (p[i - 1].x() - p[i].x()));
        out.push_back(p[i]);
    }
    return out;
}

constexpr double kZOverlap = 1.5;  // önü açık aralıkta öne bindirme (mm)

QString zText(double z) { return QStringLiteral("Z%1").arg(QString::number(z, 'f', 1)); }

// Alın tornalama. Çevrim (G94) açıkken hareketler G94 düzeninde üretilir
void computeFace(Operation &op, const Job &job, const Tool &t) {
    const OpParams &p = op.p;
    const double rn = t.isTurning() ? t.noseR : 0;
    const double Rs = stockR(job) + p.clearance;
    const double top = job.stock.faceAllow;
    const double target = std::max(0.0, p.useConstOffset ? p.constOffset : p.allowZ);
    double rEnd = p.faceToDia >= 0 ? p.faceToDia / 2 : -rn - 0.2;
    if (job.stock.boreDia > 0 && p.faceToDia < 0) rEnd = job.stock.boreDia / 2 - 1;
    if (top <= target + 1e-6) {
        op.warnings << QStringLiteral("Alın payı yok: kütük alnı zaten Z%1").arg(top);
        return;
    }
    const double doc = std::max(0.05, p.doc);
    const int n = std::max(1, int(std::ceil((top - target) / doc - 1e-9)));
    const double back = p.retract / std::tan(deg(std::clamp(p.retractAngle, 5.0, 90.0)));
    if (p.useCycle) {
        Operation::NcCycle cy;
        cy.type = 3;
        cy.zA = top + p.clearance;
        cy.rA = Rs;
        cy.from = int(op.moves.size());
        rapid(op.moves, cy.zA, cy.rA);
        for (int k = 1; k <= n; ++k) {
            const double z = top - (top - target) * k / n;
            rapid(op.moves, z, Rs);
            feed(op.moves, z, rEnd);
            feed(op.moves, cy.zA, rEnd);
            rapid(op.moves, cy.zA, Rs);
            cy.pts.emplace_back(z, rEnd);
        }
        cy.to = int(op.moves.size());
        op.cycles.push_back(cy);
        return;
    }
    for (int k = 1; k <= n; ++k) {
        const double z = top - (top - target) * k / n;
        rapid(op.moves, z + p.retract, Rs);
        rapid(op.moves, z, Rs);
        feed(op.moves, z, rEnd);
        feed(op.moves, z + p.retract, rEnd + back * 0);
        if (p.linkType == 0) feed(op.moves, z + p.retract, Rs);
        else rapid(op.moves, z + p.retract, Rs);
    }
}

// Giriş / çıkış hareketleri (merkez yolu üzerinde). outside: malzeme r küçük tarafta
void addLeads(Poly &cp, const OpParams &p, bool outside) {
    if (cp.size() < 2) return;
    auto unit = [](QPointF v) { const double L = std::hypot(v.x(), v.y()); return L > 1e-12 ? v / L : QPointF(-1, 0); };
    auto normal = [&](QPointF t) { return outside ? QPointF(t.y(), -t.x()) : QPointF(-t.y(), t.x()); };
    // giriş
    {
        const QPointF P0 = cp.front();
        QPointF t = unit(cp[1] - cp[0]);
        const QPointF n = normal(t);
        const double R = p.leadRadiusAsDoc ? p.doc : p.leadInRadius;
        Poly pre;
        if (R > 1e-6) {
            const QPointF C = P0 + R * n;
            for (int i = 8; i >= 1; --i) {
                const double f = deg(90.0 * i / 8);
                pre.push_back(C - R * n * std::cos(f) - R * t * std::sin(f));
            }
            if (p.leadInLen > 1e-6) pre.insert(pre.begin(), pre.front() + p.leadInLen * n);
        } else if (p.leadInLen > 1e-6) {
            const double a = deg(std::clamp(p.leadInAngle, 0.0, 180.0));
            pre.push_back(P0 + p.leadInLen * (std::sin(a) * n - std::cos(a) * t));
        }
        cp.insert(cp.begin(), pre.begin(), pre.end());
    }
    // çıkış
    {
        const size_t m = cp.size();
        const QPointF Pe = cp[m - 1];
        const QPointF t = unit(cp[m - 1] - cp[m - 2]);
        const QPointF n = normal(t);
        if (p.leadOutRadius > 1e-6) {
            const double R = p.leadOutRadius;
            const QPointF C = Pe + R * n;
            for (int i = 1; i <= 8; ++i) {
                const double f = deg(90.0 * i / 8);
                cp.push_back(C - R * n * std::cos(f) + R * t * std::sin(f));
            }
            if (p.leadOutLen > 1e-6) cp.push_back(cp.back() + p.leadOutLen * n);
        } else if (p.leadOutLen > 1e-6) {
            const double a = deg(std::clamp(p.leadOutAngle, 0.0, 180.0));
            cp.push_back(Pe + p.leadOutLen * (std::cos(a) * t + std::sin(a) * n));
        }
    }
}

// İç kaba, delik delmeden: alından başlayıp her Z pasosunda X yönünde (radyal) keser.
// Zikzak: bir pasoda merkezden dışa (X yukarı), sonrakinde dıştan merkeze (X aşağı).
// Tek yön: hep merkezden dışa, sonra geri çekilip merkeze döner.
void computeIdFromSolid(Operation &op, const Job &job, const Tool &t, const ZSpan &span) {
    const OpParams &p = op.p;
    const Profile &prof = job.profile;
    if (prof.inner.empty()) {
        op.warnings << QStringLiteral("Parçada delik yok: iç işlem gerekmiyor");
        return;
    }
    const double ax = p.useConstOffset ? p.constOffset : p.allowX / 2;
    const double az = p.useConstOffset ? p.constOffset : p.allowZ;
    // delik dibi (en derin, r > 0) ve her z için ulaşılabilir en büyük yarıçap (alından itibaren en dar yer: ters kesim yok)
    double deepest = 0;
    for (const QPointF &q : prof.inner) if (q.y() > 0.01) deepest = std::min(deepest, q.x());
    if (deepest > -1e-6) { op.warnings << QStringLiteral("Delik bulunamadı"); return; }
    auto rTarget = [&](double z) {
        double r = 1e30;
        for (double zz = -1e-4; zz >= z - 1e-9; zz -= 0.05) {
            const double v = prof.innerAt(zz);
            if (v < 0) continue;
            r = std::min(r, v);
        }
        for (const QPointF &q : prof.inner) if (q.x() <= 0 && q.x() >= z) r = std::min(r, q.y());
        return r < 1e29 ? r - ax : -1.0;
    };
    double zTop = job.stock.faceAllow;
    const double zBot = deepest + az;
    double zLim = zBot;
    if (span.on) {
        zLim = std::max(zLim, span.zb);
        if (!span.front) {
            if (materialEdge(span.rem, span.zt + 1e-3, job.stock.faceAllow + 1, false, 1e9) >= t.dia / 2 - 1e-6) zTop = std::min(zTop, span.zt);
            else op.warnings << QStringLiteral("Aralığın önü dolu (takım oraya giremez): alından başlandı");
        }
        if (zLim >= zTop - 1e-6) { op.warnings << QStringLiteral("Seçilen Z aralığında delik yok"); return; }
    }
    const double step = std::clamp(p.idSolidStep, 0.05, 50.0);
    const int n = std::max(1, int(std::ceil((zTop - zLim) / step - 1e-9)));
    const double dz = (zTop - zLim) / n;
    const double plunge = std::clamp(p.plungePct, 1.0, 1000.0);
    const double zAir = zTop + p.clearance;
    const double ret = std::max(0.2, p.retract);
    rapid(op.moves, zAir, 0);
    double minRt = 1e30;
    bool outer = false;  // takım dışta mı (zikzak)
    double curR = 0, curZ = zAir;
    for (int k = 1; k <= n; ++k) {
        const double z = zTop - dz * k;
        const double rt = rTarget(z);
        if (rt < 0.05) break;  // delik bu derinlikte bitti
        minRt = std::min(minRt, rt);
        if (p.idSolidMode == 1 && outer) {
            // zikzak: dışta, önce yeni pasonun yarıçapına (daralıyorsa) çek, Z'de dal, merkeze doğru kes
            if (curR > rt) feed(op.moves, curZ, rt);
            feed(op.moves, z, std::min(curR, rt), plunge);
            feed(op.moves, z, 0);
            curR = 0;
            outer = false;
        } else {
            if (p.idSolidMode == 0 && k > 1) {
                // tek yön: geri çekil, merkeze boşta dön
                feed(op.moves, curZ + ret, std::max(0.0, curR - ret));  // 45° duvardan uzaklaş
                rapid(op.moves, curZ + ret, 0);
                curR = 0;
            }
            feed(op.moves, z, 0, plunge);
            feed(op.moves, z, rt);
            curR = rt;
            outer = true;
        }
        curZ = z;
    }
    // geri çekil (delik ortasına doğru, sonra Z ile dışarı: güvenli çıkış compute() sonunda)
    if (!op.moves.empty()) {
        rapid(op.moves, curZ + ret, std::max(0.0, curR - ret));
        rapid(op.moves, curZ + ret, 0);
        rapid(op.moves, zAir, 0);
    }
    if (minRt < 1e29 && t.dia > 2 * minRt + 1e-6)
        op.warnings << QStringLiteral("Bara çapı (Ø%1) delikten (Ø%2) büyük: merkezden kesebilen takım seçin").arg(t.dia).arg(2 * (minRt + ax), 0, 'f', 2);
}

// Kaba / bitirme / dalgaformu / kaba profil (profil tabanlı tornalama)
void computeTurn(Operation &op, const Job &job, const Tool &t, int index, const ZSpan &span) {
    const OpParams &p = op.p;
    const OpKind K = op.kind;
    const bool outside = opIsOutside(K, &t);
    const bool finish = K == OpKind::FinishOD || K == OpKind::FinishID;
    const bool wave = K == OpKind::WaveTurn;
    const bool profileRough = K == OpKind::RoughProfile;
    const Profile &prof = job.profile;
    if (!outside && prof.inner.empty()) {
        op.warnings << QStringLiteral("Parçada delik yok: iç işlem gerekmiyor");
        return;
    }
    if (outside != !t.isInternal()) op.warnings << QStringLiteral("Takım tipi işleme uymuyor (dış / iç)");
    const double rn = t.noseR;
    const double sg = outside ? 1.0 : -1.0;
    const double ax = p.useConstOffset ? p.constOffset : p.allowX / 2;
    const double az = p.useConstOffset ? p.constOffset : p.allowZ;
    // Terskesimleri yoksay: profil geriye doğru hiç inmez (alt kesimler doldurulur)
    const double descent = p.ignoreUndercuts ? 0.0 : p.toolAngleLimit ? t.maxDescentDeg() : 88.0;
    const double zFront = job.stock.faceAllow + p.clearance + rn;
    double zEnd = prof.zMin;  // merkez yolu sonu
    const double chuck = job.stock.chuckZ();
    if (zEnd - rn < chuck + 1) {
        zEnd = chuck + 1 + rn;
        op.warnings << QStringLiteral("İşleme ayna ağzında (Z%1) sınırlandı").arg(chuck, 0, 'f', 1);
    }
    double zStartLim = zFront;
    if (!p.extStartStock) {
        double pf = -1e9;
        for (const QPointF &q : outside ? prof.outer : prof.inner) pf = std::max(pf, q.x());
        if (pf > -1e8) zStartLim = std::min(zStartLim, pf + std::max(0.0, p.extStart) + rn);
    }
    // Z aralığı: aralık dışındaki malzeme engel, yol ön sınırdan arka sınıra
    const double entry = p.toolAngleLimit ? t.maxDescentDeg() : 88.0;
    double fullZ = -1e9;
    bool blocked = false;  // aralığın önünde, işlenecek çaptan yüksek malzeme var
    PathsD obsIn, obsRaw, backIn, backRaw;  // engeller (In: uç radyusu kadar şişkin); back: yalnız arka sınırdaki
    double zWall = -1e9;    // arka sınırdaki duvarda takım merkezi
    double zObs = span.zt;  // öndeki engelin başladığı Z
    if (span.on) {
        if (!span.front) zStartLim = std::min(zStartLim, span.zt + p.clearance + rn);
        // Sınırlarda pay bırakılmaz: aralıklar arka arkaya işlenince arada halka kalmasın (gerçek omuzda pay parçadan gelir)
        obsRaw = backRaw = clipZ(span.obs, -1e4, span.zb);
        if (!span.front) {
            // Önü zaten açıksa önceki aralığın sınırda bıraktığı köşe (uç radyusu) de alınır: yol biraz önden başlar
            const double tr = (outside ? prof.outerAt(span.zt - 1e-3) : prof.innerAt(span.zt - 1e-3)) + sg * ax;
            const double h = materialEdge(span.rem, span.zt + kZOverlap, span.zt + kZOverlap + p.clearance, outside, tr);
            if (sg * h <= sg * tr + 0.02) zObs = std::min(span.zt + kZOverlap, job.stock.faceAllow);
            for (PathD &q : clipZ(span.obs, zObs, 1e4)) obsRaw.push_back(std::move(q));
        }
        obsRaw = Union(obsRaw, FillRule::NonZero, 4);
        auto inflate = [&](const PathsD &q) { return q.empty() ? q : InflatePaths(q, rn, JoinType::Round, EndType::Polygon, 2.0, 4, 0.002); };
        obsIn = inflate(obsRaw);
        backIn = inflate(backRaw);
        // arka sınırda duvar kalıyorsa takım merkezi duvarda biter, kalmıyorsa sınıra kadar gider
        const double hBack = materialEdge(span.rem, span.zb - 0.05, span.zb, outside, outside ? -1.0 : 1e9);
        const double part = outside ? prof.outerAt(span.zb + 1e-3) : prof.innerAt(span.zb + 1e-3);
        const bool wall = sg * hBack > sg * part + 0.01;
        if (wall) zWall = span.zb + rn;
        zEnd = std::max(zEnd, wall ? zWall - 0.005 : span.zb);
        if (zEnd >= zStartLim - 1e-3) { op.warnings << QStringLiteral("Seçilen Z aralığı parçanın dışında ya da çok kısa"); return; }
    }
    auto envelope = [&](const PathsD &f, const PathsD &o, double zHi, double zLo, double *full = nullptr) {
        if (!span.on) return envelopePath(f, outside, zHi, zLo, descent);
        Poly e = rangeEnvelope(f, o, outside, zHi, zLo, descent, entry, full);
        for (QPointF &q : e) q.setX(std::max(q.x(), zWall));  // duvar tam sınırda
        return e;
    };
    const PathsD F = forbidden(prof, rn, ax, az);
    Poly env = envelope(F, obsIn, zStartLim, zEnd, &fullZ);
    if (span.on && !span.front) {
        blocked = fullZ < zObs - 0.05;
        if (blocked) {
            const double h = materialEdge(span.rem, span.zt, span.zt + p.clearance + 1, outside, 0);
            const QString w = QStringLiteral("%1 önünde Ø%2 malzeme var, bu uç en çok %3° ile iner: ").arg(zText(span.zt)).arg(2 * h, 0, 'f', 1).arg(entry, 0, 'f', 0);
            op.warnings << w + (fullZ > -1e8 ? QStringLiteral("tam ölçüye %1 konumunda ulaşır, önü konik kalır").arg(zText(fullZ))
                                             : QStringLiteral("aralıkta tam ölçüye inemez. Alından başlatın ya da dar açılı uç (VNMG / DNMG) seçin"));
        }
    }
    const double r0In = outside ? 0.0 : (p.startDia > 0 ? p.startDia / 2 : drillR(job, index));
    const double minEdgeR = std::max(0.3, r0In > 0 ? r0In - 0.05 : t.dia / 2);
    auto clipInner = [&](Poly &cp) {
        if (outside) return;
        for (size_t i = 0; i < cp.size(); ++i)
            if (cp[i].y() + rn < minEdgeR) {
                if (i > 0) {
                    const QPointF a = cp[i - 1], b = cp[i];
                    const double lim = minEdgeR - rn;
                    const double s = std::abs(b.y() - a.y()) > 1e-12 ? (a.y() - lim) / (a.y() - b.y()) : 0;
                    cp.resize(i);
                    cp.emplace_back(a.x() + (b.x() - a.x()) * s, lim);
                } else
                    cp.clear();
                return;
            }
    };
    clipInner(env);
    const double dz = -rn, dr = -sg * rn;  // hayali uç kaydırması
    const double tanR = std::tan(deg(std::clamp(p.retractAngle, 5.0, 90.0)));
    const double backZ = p.retract / tanR;  // geri çekilmede Z
    double safeOut = outside ? stockR(job) : boreStartR(job, index);
    // Z aralığında konumlanma yarıçapı (uç): dışta kütüğün dışı, içte öndeki en dar deliğin içi
    double rSafe = stockR(job) + p.clearance;
    if (span.on && !outside) {
        double rb = std::max(0.0, r0In);
        if (!span.front) rb = std::min(rb, std::max(0.0, materialEdge(span.rem, span.zt + 1e-3, job.stock.faceAllow + 1, false, rb)));
        rSafe = std::max(0.0, rb - std::min(p.clearance, 0.5 * rb));
        safeOut = rSafe + rn + p.clearance;  // çıkış hareketi rSafe'e gelir
        if (t.dia > 2 * rb + 1e-6 && finish) op.warnings << QStringLiteral("Bara Ø%1, öndeki delik Ø%2'den büyük").arg(t.dia).arg(2 * rb, 0, 'f', 1);
    }
    auto link = [&](double z, double r) {
        if (p.linkType == 0) feed(op.moves, z, r);
        else rapid(op.moves, z, r);
    };
    // yaklaşma tipine göre başlangıca git
    auto approachTo = [&](double z, double r, double startZ) {
        const double rAir = r + sg * p.clearance;
        // geride ve güvenli çaptaysa önce güvenli çapta alına gel (çapraz hızlı hareket malzemeye girmesin)
        if (!op.moves.empty()) {
            const Move &lm = op.moves.back();
            if ((outside ? lm.r >= rAir - 1e-9 : lm.r <= rAir + 1e-9) && lm.z < startZ - 1e-6) rapid(op.moves, startZ, lm.r);
        }
        switch (p.approachType) {
        case 0:  // ilerleme hızında: güvenli noktaya boşta, son kısım ilerlemede
            rapid(op.moves, startZ, rAir);
            feed(op.moves, z, r);
            break;
        case 2:  // boşta direk
            rapid(op.moves, z, r);
            break;
        case 3:  // yüksek hızda direk (G01, ilerlemenin 10 katı)
            if (op.moves.empty()) rapid(op.moves, startZ, rAir);
            feed(op.moves, z, r, 1000);
            break;
        default:  // boşta güvenli: önce Z güvenli çapta, sonra X
            rapid(op.moves, startZ, rAir);
            rapid(op.moves, z, r);
            break;
        }
    };
    auto addPath = [&](Poly cp, bool leads) {
        if (span.on && !span.front) cp = trimFront(cp, zObs + rn);
        if (cp.empty()) return;
        if (leads && blocked) {  // önü dolu: giriş yalnız dik (yana giriş malzemeye çarpar)
            OpParams lp = p;
            lp.leadInAngle = 90;
            lp.leadInRadius = 0;
            lp.leadRadiusAsDoc = false;
            addLeads(cp, lp, outside);
        } else if (leads) addLeads(cp, p, outside);
        const double startZ = std::min(zFront, cp.front().x() + p.clearance) + dz;
        if (span.on && !span.front) {
            // güvenli çapta Z'ye, sonra dik iniş
            if (!op.moves.empty()) rapid(op.moves, op.moves.back().z, rSafe);
            rapid(op.moves, cp.front().x() + dz, rSafe);
            const double rn1 = cp.front().y() + dr + sg * p.clearance;
            if (outside ? rn1 < rSafe : rn1 > rSafe) rapid(op.moves, cp.front().x() + dz, rn1);
        } else
        approachTo(cp.front().x() + dz, cp.front().y() + dr, std::max(startZ, cp.front().x() + dz));
        for (const QPointF &q : cp) feed(op.moves, q.x() + dz, q.y() + dr);
        QPointF e = cp.back();
        // profil uzat (bitiş): radyal dışarı
        double extR = 0;
        if (p.extEndStock) extR = outside ? std::max(0.0, stockR(job) - (e.y() - rn)) : std::max(0.0, (e.y() + rn) - boreStartR(job, index));
        else extR = std::max(0.0, p.extEnd);
        if (extR > 1e-6) {
            e.setY(e.y() + sg * extR);
            feed(op.moves, e.x() + dz, e.y() + dr);
        }
        feed(op.moves, e.x() + dz + backZ, e.y() + dr + sg * p.retract);
        rapid(op.moves, e.x() + dz + backZ, (outside ? std::max(e.y(), safeOut) : std::min(e.y(), safeOut)) + dr + sg * p.clearance);
    };
    // Telafisiz profil (Radyus telafisi Kontrol / Kapalı): pay dahil, uç radyussuz
    auto makeComp = [&]() {
        op.compContour.clear();
        if (p.compMode == 0) return;
        if (blocked) {
            op.warnings << QStringLiteral("Aralığın önü dolu: G41 / G42 yerine CAM telafili yol yazıldı");
            return;
        }
        const PathsD F0 = forbidden(prof, 0.0, finish ? ax : 0, finish ? az : 0);
        Poly c = span.on ? rangeEnvelope(F0, backRaw, outside, span.front ? zStartLim - rn : std::min(zStartLim - rn, span.zt + std::min(1.0, p.clearance)),
                                         std::max(span.zb, zEnd - rn), descent, entry)
                         : envelopePath(F0, outside, zStartLim - rn, zEnd - rn, descent);
        if (!outside)
            for (size_t i = 0; i < c.size(); ++i)
                if (c[i].y() < minEdgeR) { c.resize(i); break; }
        op.compContour = c;
    };

    if (finish) {
        const int np = std::max(1, p.finishPasses);
        for (int k = np - 1; k >= 0; --k) {
            Poly cp = env;
            if (k > 0) {
                const double off = 0.1 * k;
                const PathsD F2 = forbidden(prof, rn, ax + off, az + off);
                cp = envelope(F2, obsIn, zStartLim, zEnd);
                clipInner(cp);
            }
            if (cp.empty()) continue;
            addPath(cp, true);
        }
        op.cycleContour.clear();
        for (const QPointF &q : env) op.cycleContour.emplace_back(q.x() + dz, q.y() + dr);
        makeComp();
        if (env.empty()) op.warnings << QStringLiteral("Profil bulunamadı");
        return;
    }

    if (env.empty()) {
        op.warnings << QStringLiteral("Profil bulunamadı");
        return;
    }
    const double doc = std::max(0.05, p.doc);
    double r0;  // kesme kenarının başladığı yarıçap
    if (outside) {
        r0 = stockR(job);
        if (span.on) r0 = std::min(r0, materialEdge(span.rem, span.zb, std::min(span.zt, job.stock.faceAllow), true, r0));
    } else {
        r0 = p.startDia > 0 ? p.startDia / 2 : span.on ? r0In : boreStartR(job, index);
        if (r0 <= 0.01) {
            op.warnings << QStringLiteral("Ön delik yok: önce delme işlemi ekleyin veya başlangıç çapı girin");
            return;
        }
        if (t.dia > 2 * r0 + 1e-6) op.warnings << QStringLiteral("Bara Ø%1, delik Ø%2'den büyük").arg(t.dia).arg(2 * r0);
    }
    double rLimit = outside ? 1e30 : -1e30;
    for (const QPointF &q : env) rLimit = outside ? std::min(rLimit, q.y()) : std::max(rLimit, q.y());
    const double total = sg * (r0 - (rLimit - sg * rn));  // kaldırılacak en büyük radyal (kesme kenarı)

    // ---- Kaba profil (G73): profili kaydırarak ----
    if (profileRough) {
        double shX = p.profileShiftX > 0 ? p.profileShiftX : std::max(0.0, total);
        const double shZ = std::max(0.0, p.profileShiftZ);
        const int n = std::max(1, int(std::ceil(std::max(shX, shZ) / doc - 1e-9)));
        for (int i = 1; i <= n; ++i) {
            const double f = n > 1 ? double(n - i) / (n - 1) : 0.0;
            if (i == 1 && n > 1) continue;  // ilk kopya tamamen havada (kütük dışında)
            Poly cp = env;
            for (QPointF &q : cp) q = QPointF(q.x() + f * shZ, q.y() + sg * f * shX);
            addPath(cp, i == n);
        }
        op.cycleContour.clear();
        op.cycleShiftX = shX;
        op.cycleShiftZ = shZ;
        op.cyclePasses = n;
        if (p.useCycle && blocked) op.warnings << QStringLiteral("Aralığın önü dolu: G73 yerine açık yol yazılacak");
        if (p.useCycle && !blocked) {
            const PathsD F0 = forbidden(prof, rn, 0, 0);
            Poly e0 = envelope(F0, backIn, zStartLim, zEnd);  // önü açık; çevrim payı (U) kendi ekler
            clipInner(e0);
            for (const QPointF &q : e0) op.cycleContour.emplace_back(q.x() + dz, q.y() + dr);
        }
        makeComp();
        return;
    }

    // ---- seviyeler ----
    if (total <= 1e-6) {
        op.warnings << QStringLiteral("Kaldırılacak malzeme yok");
        if (p.profilePass) addPath(env, true);
        return;
    }
    std::vector<double> depthList;  // kesme kenarı derinlikleri (r0'dan)
    {
        const double last = p.lastDoc > 1e-6 ? std::min(p.lastDoc, total) : 0;
        const double main = total - last;
        if (wave) {
            const double m = std::clamp(p.docMinPct, 10.0, 100.0) / 100.0;
            const double pattern[3] = {1.0, m, 0.5 * (1.0 + m)};
            double d = 0;
            for (int k = 0; d < main - 1e-9 && k < 10000; ++k) {
                d = std::min(main, d + doc * pattern[k % 3]);
                depthList.push_back(d);
            }
        } else if (p.roughStrategy == 1) {  // azalan paso
            double d = 0, cur = doc;
            const double mn = std::clamp(p.docMin, 0.01, doc);
            for (int k = 0; d < main - 1e-9 && k < 10000; ++k) {
                d = std::min(main, d + cur);
                depthList.push_back(d);
                cur = std::max(mn, cur - std::max(0.0, p.docDecrement));
            }
        } else if (p.avoidNotch) {  // çentikten kaçın: paso derinliği dalgalanır
            const double pattern[3] = {1.0, 0.8, 0.9};
            double d = 0;
            for (int k = 0; d < main - 1e-9 && k < 10000; ++k) {
                d = std::min(main, d + doc * pattern[k % 3]);
                depthList.push_back(d);
            }
        } else if (p.evenDoc) {
            const int n = main > 1e-9 ? std::max(1, int(std::ceil(main / doc - 1e-9))) : 0;
            for (int k = 1; k <= n; ++k) depthList.push_back(main * k / n);
        } else {
            for (int k = 1; doc * k < main + 1e-9 && k < 10000; ++k) depthList.push_back(doc * k);
            if (depthList.empty() || depthList.back() < main - 1e-6) depthList.push_back(main);
        }
        if (last > 1e-6) depthList.push_back(total);
    }
    // Kesim yönü: otomatik ise radyal derinlik boydan çok büyükse alından
    bool facing = p.cutDir == 2;
    if (p.cutDir == 0 && outside && !wave) {
        double zLo = 1e30;
        for (const QPointF &q : env)
            if (q.y() < r0 + rn - 1e-6) zLo = std::min(zLo, q.x());
        const double len = zLo < 1e29 ? std::max(0.1, zFront - rn - zLo) : 1e9;
        facing = total > 1.5 * len;
        if (span.on && !span.front) facing = false;
    }
    // Kalan malzeme (önceki işlemler): boşta kesmeyi atla
    Region rest;
    const bool useRest = p.stockMode == 1 && index > 0;
    if (useRest) rest = simulate(job, index - 1, -1).remaining;
    const PathsD restP = useRest ? toPaths(rest) : PathsD{};
    const EdgeSet restES(restP);
    auto restStartZ = [&](double edge, double zFrom, double zTo) {
        // kesme kenarının üstünde (dış) malzeme olan ilk z (alından)
        if (!useRest) return zFrom;
        for (double z = zFrom; z >= zTo; z -= 0.2) {
            const double top = outside ? restES.top(z) : restES.bottom(z);
            if (top == kNone) continue;
            if (outside ? top > edge + 0.01 : top < edge - 0.01) return std::min(zFrom, z + p.clearance);
        }
        return zTo;
    };

    // Alından kesim Z seviyeleri (uç z): her omuz (taban) seviyesi tam pasodur, aralar eşit bölünür.
    // Düz bölünmede taban pasolar arasında kalır ve yuva / fatura tabanında malzeme kalırdı
    auto faceLevels = [&](double top, double zLo, bool inner) {
        std::vector<double> stops;
        for (size_t i = 1; i < env.size(); ++i) {
            const QPointF a = env[i - 1], b = env[i];
            if (std::abs(a.x() - b.x()) > 1e-3 || std::abs(a.y() - b.y()) < 0.05) continue;
            const bool inside = inner ? std::max(a.y(), b.y()) > r0 - rn + 1e-6 : std::min(a.y(), b.y()) < r0 + rn - 1e-6;
            const double zt = std::max(a.x(), b.x()) - rn;  // taban payının üstünde kal
            if (inside && zt < top - 1e-3 && zt > zLo + 1e-3) stops.push_back(zt);
        }
        stops.push_back(zLo);
        std::sort(stops.begin(), stops.end(), std::greater<double>());
        std::vector<double> lv;
        double a = top;
        for (double b : stops) {
            if (a - b < 1e-3) continue;
            const int n = std::max(1, int(std::ceil((a - b) / doc - 1e-9)));
            for (int k = 1; k <= n; ++k) lv.push_back(a - (a - b) * k / n);
            a = b;
        }
        return lv;
    };
    // Alından kesimde seviyenin durduğu takım merkezi yarıçapı. Parça alnının önündeki (alın payı) seviyelerde
    // zarf yok: payın tamamı profilin ön ucuna kadar alınır. Alınmazsa alın payı halkası kalır ve
    // sonraki hareketler (profil pasosu girişi) bu malzemeye hızlı çarpar
    auto facingStop = [&](double zc, bool takeMax) {
        const double r = interpAt(env, zc, takeMax);
        if (r >= 0 || env.empty() || zc <= env.front().x()) return r;
        return env.front().y();
    };
    const double zs = zFront;
    if (!facing && span.on && !span.front) {
        // Z aralığı parçanın ortasında: her seviyede zarfın altında kalan aralık(lar) kesilir. Önü açıksa hızlı girilir,
        // doluysa zarf (takımın inebildiği açı) boyunca ilerlemede inilir
        auto U = [&](const QPointF &q) { return sg * q.y(); };
        auto cross = [&](const QPointF &a, const QPointF &b, double u) {
            const double d = U(b) - U(a);
            return std::abs(d) < 1e-12 ? b.x() : a.x() + (b.x() - a.x()) * std::clamp((u - U(a)) / d, 0.0, 1.0);
        };
        struct Cut { double zA, zB; size_t iA, iB; bool open; };  // iA: zA'nın sağındaki, iB: zB'nin solundaki nokta
        double prevEdge = r0;
        bool lifted = true;  // takım güvenli yarıçapta
        for (double d : depthList) {
            const double edge = r0 - sg * d, c = edge + sg * rn, uc = sg * c, cPrev = prevEdge + sg * rn, uPrev = sg * cPrev;
            const double dk = std::abs(prevEdge - edge);
            std::vector<Cut> cuts;
            for (size_t i = 0; i < env.size(); ++i) {
                const bool below = U(env[i]) < uc - 1e-6;
                const bool was = i > 0 && U(env[i - 1]) < uc - 1e-6;
                if (below && !was) cuts.push_back({i == 0 ? env[0].x() : cross(env[i - 1], env[i], uc), env.back().x(), i == 0 ? 0 : i - 1, env.size(), i == 0});
                if (!below && was) { cuts.back().zB = cross(env[i - 1], env[i], uc); cuts.back().iB = i; }
            }
            for (const Cut &ct : cuts) {
                if (ct.zA - ct.zB < std::max(p.minCutLen, 1e-3)) continue;
                const double mat = materialEdge(span.rem, ct.zB - rn, ct.zA, outside, edge);
                if (sg * mat <= sg * edge + 0.01) continue;  // burada malzeme yok: havada kesme
                Poly in;  // girişten kesime zarf boyunca
                if (!ct.open) {
                    in.emplace_back(ct.zA, c);
                    for (size_t i = ct.iA + 1; i-- > 0;) {
                        if (U(env[i]) <= U(in.back()) + 1e-6) break;
                        if (U(env[i]) >= uPrev) { in.emplace_back(cross(i + 1 < env.size() ? env[i + 1] : in.back(), env[i], uPrev), cPrev); break; }
                        in.push_back(env[i]);
                    }
                    std::reverse(in.begin(), in.end());
                } else if (wave) {
                    const double ramp = dk / std::tan(deg(std::clamp(p.rampAngle, 2.0, 89.0)));
                    in.emplace_back(ct.zA, cPrev);
                    in.emplace_back(std::max(ct.zB, ct.zA - ramp), c);
                } else
                    in.emplace_back(ct.zA, c);
                const QPointF st = in.front();
                if (!lifted && cuts.size() > 1) { rapid(op.moves, op.moves.back().z, rSafe); lifted = true; }
                rapid(op.moves, st.x() + dz, lifted ? rSafe : op.moves.back().r);
                const double rNear = st.y() + dr + sg * p.retract;
                if (sg * rNear < sg * op.moves.back().r) rapid(op.moves, st.x() + dz, rNear);
                if (ct.open) rapid(op.moves, st.x() + dz, st.y() + dr);
                else feed(op.moves, st.x() + dz, st.y() + dr);
                for (size_t i = 1; i < in.size(); ++i) feed(op.moves, in[i].x() + dz, in[i].y() + dr);
                feed(op.moves, ct.zB + dz, c + dr);
                if (p.stepCleanup) {
                    QPointF a(ct.zB, c);
                    for (size_t i = ct.iB; i < env.size() && U(env[i]) > U(a) - 1e-9; ++i) {
                        if (U(env[i]) >= uPrev) { feed(op.moves, cross(a, env[i], uPrev) + dz, cPrev + dr); break; }
                        feed(op.moves, env[i].x() + dz, env[i].y() + dr);
                        a = env[i];
                    }
                }
                const Move lm = op.moves.back();
                const double zBack = std::min(lm.z + backZ, std::max(lm.z, ct.zA + dz));
                feed(op.moves, zBack, lm.r + sg * p.retract);
                lifted = false;
            }
            if (cuts.size() > 1 && !op.moves.empty()) { rapid(op.moves, op.moves.back().z, rSafe); lifted = true; }
            prevEdge = edge;
        }
        if (!lifted) rapid(op.moves, op.moves.back().z, rSafe);
    } else if (!facing) {
        double prevEdge = r0;
        for (double d : depthList) {
            const double edge = r0 - sg * d;
            const double c = edge + sg * rn;  // merkez
            const double zh = firstHit(env, c, outside, zs, zEnd);
            if (zh >= zs - 1e-3) { prevEdge = edge; continue; }
            const double zStart = restStartZ(edge, zs, zh);
            if (zStart <= zh + 1e-3 || zStart - zh < p.minCutLen) { prevEdge = edge; continue; }
            const double dk = std::abs(prevEdge - edge);
            if (wave) {
                // rampa ile gir: önceki seviyeden bu seviyeye rampAngle ile in
                const double ramp = dk / std::tan(deg(std::clamp(p.rampAngle, 2.0, 89.0)));
                const double zr = std::max(zh, zStart - ramp);
                rapid(op.moves, zStart + dz, c + dr + sg * (dk + p.retract));
                rapid(op.moves, zStart + dz, c + dr + sg * dk);
                feed(op.moves, zr + dz, c + dr);
                feed(op.moves, zh + dz, c + dr);
            } else {
                rapid(op.moves, zStart + dz, c + dr + sg * (dk + p.retract));
                rapid(op.moves, zStart + dz, c + dr);
                feed(op.moves, zh + dz, c + dr);
            }
            if (p.stepCleanup) {
                // omuz boyunca önceki seviyeye kadar profili izle (kademe temizleme)
                const double cPrev = c + sg * dk;
                QPointF a(zh, c);
                for (const QPointF &q : env) {
                    if (q.x() >= zh - 1e-9) continue;
                    if (outside ? q.y() >= cPrev : q.y() <= cPrev) {
                        const double sgm = std::abs(q.y() - a.y()) > 1e-12 ? (cPrev - a.y()) / (q.y() - a.y()) : 1.0;
                        feed(op.moves, a.x() + (q.x() - a.x()) * std::clamp(sgm, 0.0, 1.0) + dz, cPrev + dr);
                        break;
                    }
                    feed(op.moves, q.x() + dz, q.y() + dr);
                    a = q;
                }
            }
            const Move &lm = op.moves.back();
            feed(op.moves, lm.z + backZ, lm.r + sg * p.retract);
            link(zs + dz, op.moves.back().r);
            prevEdge = edge;
        }
    } else if (!outside) {
        // iç alından kesim: Z seviyeleri, delikten dışa +X yönünde (ön delikten profile kadar)
        const double top = std::min(job.stock.faceAllow, span.zt);
        double zLo = 1e30;
        for (const QPointF &q : env)
            if (q.y() > r0 - rn + 1e-6) zLo = std::min(zLo, q.x() - rn);
        if (zLo > 1e29) {
            op.warnings << QStringLiteral("Kaldırılacak malzeme yok");
        } else {
            const double Rs = span.on ? rSafe : std::max(0.0, r0 - std::min(p.clearance, 0.5 * r0));  // delik içinde güvenli çap
            const double zAir = top + p.clearance;
            rapid(op.moves, zAir, Rs);
            for (double zt : faceLevels(top, zLo, true)) {  // uç z
                const double zc = zt + rn;
                const double rStop = facingStop(zc, false);  // takım merkezi (profil)
                if (rStop < 0 || rStop + rn <= r0 + 1e-3) continue;
                const double rEnd = rStop + dr;  // hayali uç
                const double zUp = blocked ? zt : std::min(zAir, zt + backZ);  // önü doluysa yalnız X'te geri
                rapid(op.moves, zt + p.retract, Rs);
                rapid(op.moves, zt, Rs);
                feed(op.moves, zt, rEnd);
                feed(op.moves, zUp, rEnd - p.retract);
                link(zUp, Rs);
            }
            rapid(op.moves, zAir, Rs);
        }
        op.facingCycle = false;
    } else {
        // alından kesim (G72 düzeni): Z seviyeleri, -X yönünde
        const double top = std::min(job.stock.faceAllow, span.zt);
        double zLo = 1e30;
        for (const QPointF &q : env)
            if (q.y() < r0 + rn - 1e-6) zLo = std::min(zLo, q.x() - rn);
        const double Rs = (span.on ? stockR(job) : r0) + p.clearance;
        for (double zt : faceLevels(top, zLo, false)) {  // uç z
            const double zc = zt + rn;
            const double rStop = facingStop(zc, true);
            if (rStop < 0 || rStop - rn >= r0 - 1e-3) continue;
            rapid(op.moves, zt + p.retract, Rs);
            rapid(op.moves, zt, Rs);
            feed(op.moves, zt, rStop + dr);
            const double zUp = blocked ? zt : zt + backZ;  // önü doluysa yalnız X'te geri
            feed(op.moves, zUp, rStop + dr + p.retract);
            link(zUp, Rs);
        }
        op.facingCycle = true;
    }
    if (p.profilePass) addPath(env, true);
    op.cycleContour.clear();
    const bool openOnly = p.useCycle && !wave && span.on && !span.front && (blocked || facing);
    if (openOnly) op.warnings << QStringLiteral("Aralık parçanın ortasında: %1 yerine açık yol yazılacak").arg(facing ? QStringLiteral("G72") : QStringLiteral("G71"));
    if (p.useCycle && !wave && !openOnly) {
        const PathsD F0 = forbidden(prof, rn, 0, 0);
        Poly e0 = envelope(F0, backIn, zStartLim, zEnd);  // önü açık; çevrim payı (U) kendi ekler
        clipInner(e0);
        for (const QPointF &q : e0) op.cycleContour.emplace_back(q.x() + dz, q.y() + dr);
        bool mono = true;
        for (size_t i = 1; i < op.cycleContour.size(); ++i)
            if (op.cycleContour[i].x() > op.cycleContour[i - 1].x() + 1e-6) mono = false;
        if (facing && !outside) {
            op.warnings << QStringLiteral("İç alından kesimde G72 çevrimi yok: açık yol yazılacak");
            mono = false;
        } else if (facing) {
            // G72 Tip I: X tek yönlü olmalı
            for (size_t i = 1; i < op.cycleContour.size(); ++i)
                if (op.cycleContour[i].y() < op.cycleContour[i - 1].y() - 1e-4) mono = false;
        }
        if (!mono) {
            if (outside || !facing)
                op.warnings << QStringLiteral("Profil %1 için uygun değil: açık yol yazılacak").arg(facing ? QStringLiteral("G72") : QStringLiteral("G71"));
            op.cycleContour.clear();
        }
    }
    makeComp();
}

// Düz tornalama: hedef çapa / boya (G90 / G94 düzeninde)
void computeStraight(Operation &op, const Job &job, const Tool &t, int index, const ZSpan &span) {
    const OpParams &p = op.p;
    const bool outside = !t.isInternal();
    const double sg = outside ? 1.0 : -1.0;
    const double ax = p.useConstOffset ? p.constOffset : p.allowX / 2;
    const double az = p.useConstOffset ? p.constOffset : p.allowZ;
    const double doc = std::max(0.05, p.doc);
    double r0 = outside ? stockR(job) : boreStartR(job, index);
    if (!outside && r0 <= 0.01) { op.warnings << QStringLiteral("Ön delik yok: önce delme işlemi ekleyin"); return; }
    const double rT = p.straightDia / 2 + sg * ax;
    const double top = std::min(job.stock.faceAllow, span.zt);
    const double zEnd = std::max(p.straightZ, span.zb) + az;
    const bool facing = p.cutDir == 2;
    if (span.on && !span.front && zEnd < top) {
        const double h = materialEdge(span.rem, span.zt + kZOverlap, outside ? span.zt + kZOverlap + p.clearance : job.stock.faceAllow + 1, outside, outside ? 0.0 : 1e9);
        if (sg * h > sg * rT + 0.01) {
            // önü dolu: düz G90 yolu oradaki malzemeye çarpar. Hedef çapta düz parça gibi, takım açısıyla inilerek kesilir
            Job j2 = job;
            const double zm = std::min(p.straightZ + az, zEnd);
            j2.profile.inner.clear();
            j2.profile.outer = {{0, outside ? rT : stockR(job) + 50}, {zm, outside ? rT : stockR(job) + 50}};
            if (!outside) j2.profile.inner = {{0, rT}, {zm, rT}};
            j2.profile.zMin = zm;
            j2.profile.maxR = j2.profile.outer[0].y();
            Operation o2 = op;
            o2.p.allowX = o2.p.allowZ = 0;
            o2.p.useConstOffset = o2.p.useCycle = false;
            o2.p.cutDir = facing ? 2 : 1;
            o2.p.straightZ = zEnd;
            ZSpan s2 = span;
            s2.zb = zEnd;
            for (PathD &q : clipZ(span.rem, span.zb, zEnd)) s2.obs.push_back(std::move(q));
            computeTurn(o2, j2, t, index, s2);
            op.moves = o2.moves;
            op.warnings << o2.warnings;
            if (p.useCycle) op.warnings << QStringLiteral("Aralığın önü dolu: %1 yerine açık yol yazıldı").arg(facing ? QStringLiteral("G94") : QStringLiteral("G90"));
            return;
        }
    }
    Operation::NcCycle cy;
    cy.type = facing ? 3 : 2;
    cy.zA = top + p.clearance;
    cy.rA = r0 + sg * p.clearance;
    if (zEnd < job.stock.chuckZ() + 0.5) op.warnings << QStringLiteral("Bitiş Z ayna ağzına çok yakın");
    cy.from = int(op.moves.size());
    rapid(op.moves, cy.zA, cy.rA);
    if (!facing) {
        const double totalR = sg * (r0 - rT);
        if (totalR <= 1e-6) { op.warnings << QStringLiteral("Hedef çap kütükten büyük: kesilecek malzeme yok"); op.moves.clear(); return; }
        if (zEnd >= top) { op.warnings << QStringLiteral("Bitiş Z alının önünde"); op.moves.clear(); return; }
        const int n = std::max(1, int(std::ceil(totalR / doc - 1e-9)));
        for (int k = 1; k <= n; ++k) {
            const double r = r0 - sg * totalR * k / n;
            rapid(op.moves, cy.zA, r);
            feed(op.moves, zEnd, r);
            feed(op.moves, zEnd, cy.rA);
            rapid(op.moves, cy.zA, cy.rA);
            cy.pts.emplace_back(zEnd, r);
        }
    } else {
        const double totalZ = top - zEnd;
        if (totalZ <= 1e-6) { op.warnings << QStringLiteral("Hedef Z alının gerisinde değil"); op.moves.clear(); return; }
        const int n = std::max(1, int(std::ceil(totalZ / doc - 1e-9)));
        for (int k = 1; k <= n; ++k) {
            const double z = top - totalZ * k / n;
            rapid(op.moves, z, cy.rA);
            feed(op.moves, z, rT);
            feed(op.moves, cy.zA, rT);
            rapid(op.moves, cy.zA, cy.rA);
            cy.pts.emplace_back(z, rT);
        }
    }
    cy.to = int(op.moves.size());
    if (p.useCycle) op.cycles.push_back(cy);
}

// Kanal: finishOnly = Finish Kanal (yalnız bitirme pasosu)
void computeGroove(Operation &op, const Job &job, const Tool &t, bool finishOnly, const ZSpan &span) {
    const OpParams &p = op.p;
    const bool outside = finishOnly ? !t.isInternal() : op.kind == OpKind::GrooveOD;
    const Profile &prof = job.profile;
    const double sg = outside ? 1.0 : -1.0;
    const double w = std::max(0.1, p.toolWidthOverride > 0 ? p.toolWidthOverride : t.width);
    const double ax = p.useConstOffset ? p.constOffset : p.allowX / 2;
    const double az = p.useConstOffset ? p.constOffset : p.allowZ;
    std::vector<std::pair<double, double>> regions;
    bool manual = !p.autoGroove;
    if (!manual) {
        regions = findGrooves(prof, outside);
        if (regions.empty()) op.warnings << QStringLiteral("Profilde kanal bulunamadı (elle girin)");
    } else
        regions.emplace_back(p.grooveZ - p.grooveWidth, p.grooveZ);
    std::vector<std::pair<double, double>> whole = regions;  // kanalın tamamı (duvar yüksekliği buradan)
    if (span.on && !regions.empty()) {
        std::vector<std::pair<double, double>> cut, keep;
        for (const auto &g : regions) {
            const std::pair<double, double> c(std::max(g.first, span.zb), std::min(g.second, span.zt));
            if (c.second - c.first > 0.01) { cut.push_back(c); keep.push_back(g); }
        }
        if (cut.empty()) op.warnings << QStringLiteral("Seçilen Z aralığında kanal yok");
        regions = cut;
        whole = keep;
    }
    auto bottomAt = [&](double zl) {  // [zl, zl + w] aralığında dip (kesme kenarı)
        if (manual) return p.grooveDia / 2 + sg * ax;
        double r = outside ? -1e30 : 1e30;
        const double a = zl + 2 * kEps, b = zl + w - 2 * kEps;
        const int n = std::max(2, int(std::ceil((b - a) / 0.05)));
        for (int i = 0; i <= n; ++i) {
            const double z = std::min(a + (b - a) * i / n, -kEps);
            const double v = outside ? prof.outerAt(z) : prof.innerAt(z);
            if (v < 0) continue;
            r = outside ? std::max(r, v) : std::min(r, v);
        }
        const Poly &pp = outside ? prof.outer : prof.inner;
        for (const QPointF &q : pp)
            if (q.x() > a && q.x() < b) r = outside ? std::max(r, q.y()) : std::min(r, q.y());
        return r + sg * ax;
    };
    const double refOff = t.refLeft ? 0 : w;  // NC noktası = sol köşe + refOff
    const double fin = finishOnly ? 0.0 : std::max(0.0, p.grooveFinishAllow);
    const double plunge = std::clamp(p.plungePct, 1.0, 1000.0);
    for (size_t gi = 0; gi < regions.size(); ++gi) {
        const auto &g = regions[gi];
        const auto &gw = whole[gi];
        const double z1 = g.first + az, z2 = g.second - az;
        if (z2 - z1 < w - 1e-6) {
            op.warnings << QStringLiteral("Kanal (Z%1..%2) uç genişliğinden (%3) dar").arg(g.second, 0, 'f', 2).arg(g.first, 0, 'f', 2).arg(w);
            continue;
        }
        double wallTop = outside ? std::min(prof.outerAt(gw.second + 0.01), prof.outerAt(gw.first - 0.01))
                                 : std::max(prof.innerAt(gw.second + 0.01), prof.innerAt(gw.first - 0.01));
        if (manual) wallTop = outside ? stockR(job) : job.profile.innerAt(gw.second + 0.01);
        if (outside) wallTop = std::max(wallTop, 0.0);
        const double rTop = wallTop + sg * p.clearance;
        if (!op.moves.empty()) {
            double safe;
            if (outside) safe = stockR(job) + p.clearance;
            else {
                safe = 1e30;
                for (double z = -kEps; z > g.first; z -= 0.1) safe = std::min(safe, prof.innerAt(z));
                safe = std::max(0.0, safe - 0.5);
            }
            rapid(op.moves, op.moves.back().z, safe);
            rapid(op.moves, z2 - w + refOff, safe);
        }
        if (!finishOnly) {
            // kaba dalmalar: duvar ve dipte bitirme payı
            const double zr = z2 - fin, zl0 = z1 + fin;
            std::vector<double> pos;
            const double stepZ = std::max(0.1, w * std::clamp(p.stepPct, 10.0, 100.0) / 100.0);
            if (zr - zl0 >= w - 1e-6) {
                for (double zl = zr - w; zl > zl0 + 1e-6; zl -= stepZ) pos.push_back(zl);
                pos.push_back(zl0);
            } else
                pos.push_back(z1 + 0.5 * (z2 - z1 - w));
            // Dalma sırası: ortadan iki yana ya da ada bırakarak (yan yük dengeli)
            const std::vector<double> natural = pos;
            if (p.grooveOrder == 1 && pos.size() > 2) {
                std::vector<double> o;
                const int mid = int(pos.size()) / 2;
                o.push_back(pos[size_t(mid)]);
                for (int d = 1; o.size() < pos.size(); ++d) {
                    if (mid - d >= 0) o.push_back(pos[size_t(mid - d)]);
                    if (mid + d < int(pos.size())) o.push_back(pos[size_t(mid + d)]);
                }
                pos = std::move(o);
            } else if (p.grooveOrder == 2 && pos.size() > 2) {
                std::vector<double> o;
                for (size_t i = 0; i < pos.size(); i += 2) o.push_back(pos[i]);  // 1. tur: atlayarak (aralarda ada kalır)
                for (size_t i = 1; i < pos.size(); i += 2) o.push_back(pos[i]);  // 2. tur: adalar
                pos = std::move(o);
            }
            bool flat = true;
            const double rb0 = bottomAt(pos.front());
            for (double zl : pos) flat = flat && std::abs(bottomAt(zl) - rb0) < 1e-3;
            Operation::NcCycle cy;
            cy.type = 0;
            cy.from = int(op.moves.size());
            cy.zA = natural.front() + refOff;
            cy.rA = rTop;
            for (double zl : pos) {
                const double rb = bottomAt(zl) + sg * fin;
                rapid(op.moves, zl + refOff, rTop);
                if (p.peck > 0) {
                    double r = wallTop;
                    while (outside ? r - p.peck > rb + 1e-9 : r + p.peck < rb - 1e-9) {
                        r -= sg * p.peck;
                        feed(op.moves, zl + refOff, r, plunge);
                        rapid(op.moves, zl + refOff, r + sg * 0.5);
                    }
                }
                feed(op.moves, zl + refOff, rb, plunge);
                rapid(op.moves, zl + refOff, rTop);
            }
            rapid(op.moves, cy.zA, cy.rA);
            cy.to = int(op.moves.size());
            cy.zB = natural.back() + refOff;
            cy.rB = rb0 + sg * fin;
            cy.step = natural.size() > 1 ? std::abs(natural[0] - natural[1]) : w;
            cy.peck = p.peck;
            if (p.useCycle && p.grooveOrder != 0 && pos.size() > 2)
                op.warnings << QStringLiteral("Dalma sırası G75 çevrimiyle yazılamaz: açık yol yazıldı");
            else if (p.useCycle) {
                if (flat) op.cycles.push_back(cy);
                else op.warnings << QStringLiteral("Kanal dibi düz değil: G75 yerine açık yol yazıldı");
            }
            if (!p.grooveFinishPass) continue;
        }
        // bitirme: sağ duvardan dibe, dip boyunca sola, sol duvardan çık
        rapid(op.moves, z2 - w + refOff, rTop);
        double prevR = bottomAt(z2 - w);
        feed(op.moves, z2 - w + refOff, prevR, plunge);
        for (double zl = z2 - w - 0.1; zl > z1; zl -= 0.1) {
            const double rb = bottomAt(zl);
            if (std::abs(rb - prevR) > 1e-4) {
                feed(op.moves, zl + 0.1 + refOff, prevR);
                feed(op.moves, zl + refOff, rb);
            }
            prevR = rb;
        }
        feed(op.moves, z1 + refOff, bottomAt(z1));
        feed(op.moves, z1 + refOff, rTop);
        rapid(op.moves, z1 + refOff, rTop);
    }
}

// Yan (alın) kanal: eksenel kanal takımı, NC noktası iç köşe (küçük çap)
void computeFaceGroove(Operation &op, const Job &job, const Tool &t, bool finishOnly) {
    const OpParams &p = op.p;
    const double w = std::max(0.1, p.toolWidthOverride > 0 ? p.toolWidthOverride : t.width);
    if (t.orient != 1) op.warnings << QStringLiteral("Takım oryantasyonu Eksenel değil (Torna Takımı penceresinde Eksenel seçin)");
    const double rin = p.fgInnerDia / 2, rout = p.fgOuterDia / 2;
    const double zTop = p.fgFaceZ, zBot = p.fgFaceZ - std::max(0.01, p.fgDepth);
    const double zAir = std::max(zTop, job.stock.faceAllow) + p.clearance;
    const double fin = finishOnly ? 0.0 : std::max(0.0, p.grooveFinishAllow);
    const double ax = p.useConstOffset ? p.constOffset : p.allowX / 2;
    const double az = p.useConstOffset ? p.constOffset : p.allowZ;
    const double lo = rin + ax, hi = rout - ax - w;  // NC noktası aralığı
    if (hi < lo - 1e-6) {
        op.warnings << QStringLiteral("Kanal (Ø%1..Ø%2) uç genişliğinden (%3) dar").arg(p.fgInnerDia).arg(p.fgOuterDia).arg(w);
        return;
    }
    if (t.depthMax > 0 && p.fgDepth > t.depthMax + 1e-6) op.warnings << QStringLiteral("Derinlik takımın en büyük derinliğinden fazla");
    const double plunge = std::clamp(p.plungePct, 1.0, 1000.0);
    if (!finishOnly) {
        std::vector<double> pos;
        const double stepR = std::max(0.1, w * std::clamp(p.stepPct, 10.0, 100.0) / 100.0);
        const double a = lo + fin, b = std::max(a, hi - fin);
        for (double r = a; r < b - 1e-6; r += stepR) pos.push_back(r);
        pos.push_back(b);
        const double zb = zBot + az + fin;
        Operation::NcCycle cy;
        cy.type = 1;
        cy.from = int(op.moves.size());
        cy.zA = zAir;
        cy.rA = pos.front();
        rapid(op.moves, zAir + 5, pos.front());
        for (double r : pos) {
            rapid(op.moves, zAir, r);
            if (p.peck > 0) {
                double z = zTop;
                while (z - p.peck > zb + 1e-9) {
                    z -= p.peck;
                    feed(op.moves, z, r, plunge);
                    rapid(op.moves, z + 0.5, r);
                }
            }
            feed(op.moves, zb, r, plunge);
            rapid(op.moves, zAir, r);
        }
        rapid(op.moves, zAir, cy.rA);
        cy.to = int(op.moves.size());
        cy.zB = zb;
        cy.rB = pos.back();
        cy.step = pos.size() > 1 ? pos[1] - pos[0] : w;
        cy.peck = p.peck;
        if (p.useCycle) { cy.from += 1; op.cycles.push_back(cy); }
        if (!p.grooveFinishPass) { rapid(op.moves, zAir + 5, op.moves.back().r); return; }
    }
    rapid(op.moves, zAir + (finishOnly ? 5 : 0), lo);
    rapid(op.moves, zAir, lo);
    feed(op.moves, zBot + az, lo, plunge);
    feed(op.moves, zBot + az, hi);
    feed(op.moves, zAir, hi);
    rapid(op.moves, zAir + 5, hi);
}

// Diş profili: G32 pasoları, konik diş, yanaktan dalma, çok ağızlı
// Diş parçanın ortasından başlıyorsa takım, dişin önünde diş dibinden küçük (içte büyük) bir boşlukta durmalı
void threadEntryCheck(Operation &op, const ZSpan &span, bool outside, double root, double zs) {
    if (!span.on || span.front || op.p.zrFrom >= op.p.threadZ0) return;
    const double none = outside ? 0.0 : 1e9;
    const double h = materialEdge(span.rem, span.zt, zs, outside, none);
    if (outside ? h > root + 0.01 : h < root - 0.01)
        op.warnings << QStringLiteral("Diş aralığının önü dolu: takım %1 ile %2 arasında dalarak girer. Önünde diş dibi derinliğinde kanal ya da çekilmiş diş olmalı").arg(zText(zs), zText(span.zt));
}

void computeThreadProfile(Operation &op, const Job &, const Tool &t, const ZSpan &span) {
    OpParams &p = op.p;
    const bool outside = !t.isInternal();
    const double P = std::max(0.1, p.pitch);
    const int starts = std::clamp(p.threadStarts, 1, 8);
    const double h = p.threadDepth > 0 ? p.threadDepth : (outside ? 0.6134 * P : 0.5413 * P);
    const double sg = outside ? 1.0 : -1.0;
    const double R0 = p.threadDia / 2, R1 = p.threadDia2 > 0 ? p.threadDia2 / 2 : R0;
    const double z0 = p.threadZ0, z1 = p.threadZ1;
    if (z1 >= z0) { op.warnings << QStringLiteral("Diş sonu başlangıçtan geride olmalı"); return; }
    const double zs = p.threadStartZ(starts), ze = p.threadEndZ();
    if (span.on && ze >= std::min(z0, span.zt) - 1e-6) { op.warnings << QStringLiteral("Seçilen Z aralığında diş yok"); return; }
    auto majorAt = [&](double z) { return R0 + (R1 - R0) * (z - z0) / (z1 - z0); };
    // dış: başlangıç büyük çap, iç: başlangıç = büyük çap - h
    auto startAt = [&](double z) { return outside ? majorAt(z) : majorAt(z) - h; };
    threadEntryCheck(op, span, outside, outside ? majorAt(zs) - h : majorAt(zs), zs);
    op.threadMajorR = R0;
    op.threadRootR = outside ? R0 - h : R0;
    op.threadHeight = h;
    std::vector<double> depths;
    const double fc = std::clamp(p.firstCut, 0.02, h);
    for (int i = 1; i < 200; ++i) {
        double d = fc * std::sqrt(double(i));
        if (!depths.empty() && d - depths.back() < p.minCut) d = depths.back() + p.minCut;
        if (d >= h - p.finishAllow - 1e-9) break;
        depths.push_back(d);
    }
    depths.push_back(h - p.finishAllow);
    depths.push_back(h);
    for (int k = 0; k < p.springPasses; ++k) depths.push_back(h);
    const double flank = p.flankInfeed ? std::tan(deg(std::clamp(p.infeedAngle / 2.0 - 0.5, 0.0, 45.0))) : 0.0;
    const double rOutS = startAt(zs) + sg * 1.0, rOutE = startAt(ze) + sg * 1.0;
    const double rOut = outside ? std::max(rOutS, rOutE) : std::min(rOutS, rOutE);
    rapid(op.moves, zs, rOut);
    for (int st = 0; st < starts; ++st)
        for (double d : depths) {
            const double zShift = -d * flank + st * P;
            const double rs = startAt(zs) - sg * d, re = startAt(ze) - sg * d;
            rapid(op.moves, zs + zShift, rOut);
            rapid(op.moves, zs + zShift, rs);
            Move m; m.type = Move::Thread; m.z = ze; m.r = re; op.moves.push_back(m);
            rapid(op.moves, ze, rOut);
        }
    rapid(op.moves, zs, rOut);
}

void computePart(Operation &op, const Job &job, const Tool &t) {
    const OpParams &p = op.p;
    const double w = std::max(0.1, t.width);
    const double zl = job.profile.zMin - w - std::max(0.0, p.allowZ);  // sol köşe (sağ kenar parçanın arka yüzünde)
    const double refOff = t.refLeft ? 0 : w;
    if (zl < job.stock.chuckZ() + 0.5) op.warnings << QStringLiteral("Kesme ayna çenesine çok yakın");
    const double rTop = stockR(job) + p.clearance;
    double rEnd = p.partDia >= 0 ? p.partDia / 2 : -0.5;
    if (job.stock.boreDia > 0 && p.partDia < 0) rEnd = job.stock.boreDia / 2 - 0.5;
    if (!job.profile.inner.empty() && p.partDia < 0) rEnd = std::max(rEnd, job.profile.innerAt(job.profile.zMin + 0.01) - 0.5);
    if (t.depthMax > 0 && stockR(job) - rEnd > t.depthMax + 1e-6)
        op.warnings << QStringLiteral("Kesme derinliği (%1) takımın en büyük derinliğinden (%2) fazla").arg(stockR(job) - rEnd, 0, 'f', 1).arg(t.depthMax);
    rapid(op.moves, zl + refOff, rTop);
    const double slowR = rEnd + std::max(0.0, p.slowDist);
    double r = stockR(job);
    if (p.peck > 0) {
        while (r - p.peck > slowR + 1e-9) {
            r -= p.peck;
            feed(op.moves, zl + refOff, r);
            rapid(op.moves, zl + refOff, r + 0.5);
        }
    }
    feed(op.moves, zl + refOff, slowR);
    feed(op.moves, zl + refOff, rEnd, p.slowPct);
    rapid(op.moves, zl + refOff, rTop);
}

void computeThread(Operation &op, const Job &, const Tool &t, const ZSpan &span) {
    (void)t;
    OpParams &p = op.p;
    const bool outside = op.kind == OpKind::ThreadOD;
    const double P = std::max(0.1, p.pitch);
    const double h = p.threadDepth > 0 ? p.threadDepth : (outside ? 0.6134 * P : 0.5413 * P);
    const double Rmaj = p.threadDia / 2;
    const double sg = outside ? 1.0 : -1.0;
    // dış: kök = Rmaj - h, başlangıç Rmaj. İç: kök (dip) = Rmaj, başlangıç Rmaj - h
    const double rStart = outside ? Rmaj : Rmaj - h;
    const double rRoot = outside ? Rmaj - h : Rmaj;
    op.threadMajorR = Rmaj;
    op.threadRootR = rRoot;
    op.threadHeight = h;
    const double zs = p.threadStartZ();
    const double ze = p.threadEndZ();
    if (p.threadZ1 >= p.threadZ0) { op.warnings << QStringLiteral("Diş sonu başlangıçtan geride olmalı"); return; }
    if (span.on && ze >= std::min(p.threadZ0, span.zt) - 1e-6) { op.warnings << QStringLiteral("Seçilen Z aralığında diş yok"); return; }
    threadEntryCheck(op, span, outside, rRoot, zs);
    // konik diş: çap Z ile değişir, takım bütün pasolardan sonra en yüksek yerin dışına çıkar
    auto grow = [&](double z) { return threadGrow(p, outside, z); };
    if (p.threadTaper > 0 && rRoot + std::min(grow(zs), grow(ze)) < 0.5) { op.warnings << QStringLiteral("Konik diş bu boyda eksene varıyor"); return; }
    const double rOut = rStart + sg * (1.0 + (outside ? std::max(grow(zs), grow(ze)) : -std::min(grow(zs), grow(ze))));
    std::vector<double> depths;
    const double total = h;
    const double fc = std::clamp(p.firstCut, 0.02, total);
    for (int i = 1; i < 200; ++i) {
        double d = fc * std::sqrt(double(i));
        if (!depths.empty() && d - depths.back() < p.minCut) d = depths.back() + p.minCut;
        if (d >= total - p.finishAllow - 1e-9) break;
        depths.push_back(d);
    }
    depths.push_back(total - p.finishAllow);
    depths.push_back(total);
    for (int k = 0; k < p.springPasses; ++k) depths.push_back(total);
    rapid(op.moves, zs, rOut);
    for (double d : depths) {
        const double r = rStart - sg * d;
        rapid(op.moves, zs, r + grow(zs));
        Move m; m.type = Move::Thread; m.z = ze; m.r = r + grow(ze); op.moves.push_back(m);
        rapid(op.moves, ze, rOut);
        rapid(op.moves, zs, rOut);
    }
}

void computeDrill(Operation &op, const Job &job, const Tool &t, const ZSpan &span) {
    const OpParams &p = op.p;
    double depth = p.depth;
    const double r = t.dia / 2;
    const double tip = r / std::tan(deg(std::clamp(t.pointAngle, 60.0, 179.0) / 2));
    const bool tapping = isTap(op.kind);
    if (p.fullDiaDepth && !tapping) depth += tip;
    double zMat = job.stock.faceAllow;  // delinecek malzemenin başı
    double zEnd = -depth;
    if (span.on) {
        zEnd = std::max(zEnd, span.zb);
        if (!span.front) {
            // önceden delinmiş: takım aralığın başına kadar boşta girer
            if (materialEdge(span.rem, span.zt + 1e-3, job.stock.faceAllow + 1, false, 1e9) >= r - 1e-3) zMat = std::min(zMat, span.zt);
            else op.warnings << QStringLiteral("%1 önünde bu çapta delik yok: alından delindi").arg(zText(span.zt));
        }
        if (zEnd >= zMat - 1e-6) { op.warnings << QStringLiteral("Seçilen Z aralığında delinecek yer yok"); return; }
    }
    const double zTop = zMat + p.clearance;
    const double zOut = job.stock.faceAllow + p.clearance + 10;
    rapid(op.moves, zOut, 0);
    rapid(op.moves, zTop, 0);
    // gagalama: G74 (0) talaş kırma 0.5 mm geri, G83 (1) her pasoda delikten çıkar
    const int cyc = op.kind == OpKind::Drill ? p.drillCycle : 4;
    if (p.peck > 0 && (cyc == 0 || cyc == 1)) {
        double z = zMat;
        while (z - p.peck > zEnd + 1e-9) {
            z -= p.peck;
            feed(op.moves, z, 0);
            if (cyc == 1) {
                rapid(op.moves, zTop, 0);
                rapid(op.moves, z + 0.5, 0);
            } else
                rapid(op.moves, z + 0.5, 0);  // talaş kırma (G74 R)
        }
    }
    feed(op.moves, zEnd, 0);
    if (tapping) feed(op.moves, zTop, 0);  // kılavuz ters dönerek ilerlemede çıkar
    else rapid(op.moves, zTop, 0);
    rapid(op.moves, zOut, 0);
}

void computeCDrill(Operation &op, const Job &job, const Tool &t) {
    const OpParams &p = op.p;
    const int n = std::max(1, p.holeCount);
    const bool tapping = isTap(op.kind);
    const double peck = tapping ? 0 : p.peck;
    (void)t;
    for (int i = 0; i < n; ++i) {
        const double c = p.startAngle + 360.0 * i / n;
        auto mk = [&](Move::Type ty, double z, double r) { Move m; m.type = ty; m.z = z; m.r = r; m.c = c; op.moves.push_back(m); };
        if (op.kind == OpKind::CDrillAxial || op.kind == OpKind::CTapAxial) {
            const double rr = p.pcd / 2;
            const double top = job.stock.faceAllow + p.clearance;
            mk(Move::Rapid, top + 5, rr);
            mk(Move::Rapid, top, rr);
            double z = job.stock.faceAllow;
            if (peck > 0)
                while (z - peck > -p.depth + 1e-9) {
                    z -= peck;
                    mk(Move::Feed, z, rr);
                    mk(Move::Rapid, top, rr);
                    mk(Move::Rapid, z + 0.5, rr);
                }
            mk(Move::Feed, -p.depth, rr);
            if (tapping) mk(Move::Feed, top, rr);
            mk(Move::Rapid, top + 5, rr);
        } else {
            const double surf = job.profile.valid() ? job.profile.outerAt(p.radialZ) : stockR(job);
            const double s = surf > 0 ? surf : stockR(job);
            const double top = s + p.clearance;
            mk(Move::Rapid, p.radialZ, stockR(job) + p.clearance + 5);
            mk(Move::Rapid, p.radialZ, top);
            double r = s;
            if (peck > 0)
                while (r - peck > s - p.depth + 1e-9) {
                    r -= peck;
                    mk(Move::Feed, p.radialZ, r);
                    mk(Move::Rapid, p.radialZ, top);
                    mk(Move::Rapid, p.radialZ, r + 0.5);
                }
            mk(Move::Feed, p.radialZ, s - p.depth);
            if (tapping) mk(Move::Feed, p.radialZ, top);
            mk(Move::Rapid, p.radialZ, stockR(job) + p.clearance + 5);
        }
    }
}

// Delik işleminin tam çapta derinliği (uç konisi hariç)
double fullDepth(const Operation &op, const Tool &t) {
    if (op.kind == OpKind::Drill && op.p.fullDiaDepth) return op.p.depth;
    return op.p.depth - t.dia / 2 / std::tan(deg(std::clamp(t.pointAngle, 60.0, 179.0) / 2));
}

// Kılavuzdan önceki delik: çapı ve derinliği dişe uygun mu
void checkTapHole(Operation &op, const Job &job, const Tool &t, int index) {
    const OpParams &p = op.p;
    const OpKind pre = op.kind == OpKind::Tap ? OpKind::Drill : op.kind == OpKind::CTapAxial ? OpKind::CDrillAxial : OpKind::CDrillRadial;
    const QString want = QStringLiteral("M%1x%2 için Ø%3 matkap").arg(t.dia).arg(p.pitch).arg(std::round((t.dia - p.pitch) * 10) / 10);
    double dia = op.kind == OpKind::Tap ? job.stock.boreDia : 0, depth = dia > 0 ? 1e9 : 0;
    for (int i = 0; i < index && i < int(job.ops.size()); ++i) {
        const Operation &o = job.ops[size_t(i)];
        const Tool *d = o.kind == pre ? job.tool(o.p.station) : nullptr;
        if (!d) continue;
        if (pre == OpKind::CDrillAxial && std::abs(o.p.pcd - p.pcd) > 0.02) continue;
        if (pre == OpKind::CDrillRadial && std::abs(o.p.radialZ - p.radialZ) > 0.02) continue;
        if (pre != OpKind::Drill) {  // kılavuzun her açısında delik olmalı
            bool all = true;
            for (int a = 0; a < p.holeCount && all; ++a) {
                const double turns = (p.startAngle + 360.0 * a / std::max(1, p.holeCount) - o.p.startAngle) * std::max(1, o.p.holeCount) / 360.0;
                all = std::abs(turns - std::round(turns)) < 1e-3 * std::max(1, o.p.holeCount);
            }
            if (!all) continue;
        }
        if (d->dia > dia + 1e-6) { dia = d->dia; depth = fullDepth(o, *d); }
        else if (std::abs(d->dia - dia) < 1e-6) depth = std::max(depth, fullDepth(o, *d));
    }
    if (dia <= 0) { op.warnings << QStringLiteral("Önce delik gerekli: %1").arg(want); return; }
    if (dia < t.dia - 1.3 * p.pitch || dia > t.dia - 0.7 * p.pitch) op.warnings << QStringLiteral("Ön delik Ø%1: %2 gerekir").arg(dia).arg(want);
    const bool through = op.kind == OpKind::Tap && job.profile.valid() && depth >= -job.profile.zMin - 0.01;
    if (!through && p.depth > depth - 2 * p.pitch + 1e-6)
        op.warnings << QStringLiteral("Kılavuz dibe çarpabilir: deliğin tam çaplı boyu %1 mm, diş boyu en çok %2 mm olmalı")
                           .arg(depth, 0, 'f', 1).arg(std::max(0.0, depth - 2 * p.pitch), 0, 'f', 1);
}

// İlerleme yüzdesi ve dalma ilerlemesi yüzdesi
void applyFeedRates(Operation &op, const Tool &t) {
    const OpParams &p = op.p;
    const OpKind k = op.kind;
    if (k == OpKind::ThreadOD || k == OpKind::ThreadID || k == OpKind::ThreadProfile || k == OpKind::KeySlot || isCDrill(k) || isTap(k))
        return;
    const double fp = std::clamp(p.feedPct, 1.0, 1000.0) / 100.0;
    const bool turning = k == OpKind::RoughOD || k == OpKind::RoughID || k == OpKind::FinishOD || k == OpKind::FinishID ||
                         k == OpKind::WaveTurn || k == OpKind::RoughProfile || k == OpKind::StraightTurn || k == OpKind::Face;
    const bool facing = k == OpKind::Face || (k == OpKind::StraightTurn && p.cutDir == 2) || op.facingCycle;
    const bool outside = opIsOutside(k, &t);
    const double pl = std::clamp(p.plungePct, 1.0, 1000.0) / 100.0;
    for (size_t i = 1; i < op.moves.size(); ++i) {
        Move &m = op.moves[i];
        if (m.type != Move::Feed || m.feedPct >= 999) continue;
        double pct = m.feedPct * fp;
        if (turning) {
            const double dz = m.z - op.moves[i - 1].z, dr = m.r - op.moves[i - 1].r;
            const bool inward = facing ? (dz < -1e-6 && std::abs(dz) > std::abs(dr))
                                       : ((outside ? dr < -1e-6 : dr > 1e-6) && std::abs(dr) > std::abs(dz));
            if (inward) pct *= pl;
        }
        m.feedPct = pct;
    }
}

}  // namespace

std::vector<std::pair<double, double>> profileRecesses(const Profile &prof, bool outside) { return findGrooves(prof, outside); }

Operation makeOperation(OpKind k, const Job &job) {
    Operation op;
    op.kind = k;
    const ToolKind want = defaultToolKind(k);
    const Tool *best = nullptr;
    for (const Tool &t : job.tools) {
        if (!toolFits(k, t)) continue;
        if (!best) best = &t;
        // C ekseni: frezede parmak freze, delikte matkap
        if (t.isLive() && best->isLive() && t.endMill == isCMill(k) && best->endMill != isCMill(k)) best = &t;
        if (t.kind == want && best->kind != want) best = &t;
        // alın kanalı eksenel takım ister, diğer kanallar radyal
        const bool faceG = k == OpKind::FaceGrooveRough || k == OpKind::FaceGrooveFinish;
        if (t.kind == ToolKind::ODGroove && best->kind == ToolKind::ODGroove && (t.orient == 1) == faceG && (best->orient == 1) != faceG) best = &t;
        if (best->kind == ToolKind::ODGroove && (best->orient == 1) != faceG && t.kind == ToolKind::ODGroove && (t.orient == 1) == faceG) best = &t;
        // kaba / bitirme: büyük radyus kabaya, küçük bitirmeye
        if (t.kind == want && best->kind == want && t.isTurning()) {
            const bool rough = k == OpKind::RoughOD || k == OpKind::RoughID || k == OpKind::Face || k == OpKind::StraightTurn ||
                               k == OpKind::WaveTurn || k == OpKind::RoughProfile;
            if (rough ? t.noseR > best->noseR : t.noseR < best->noseR) best = &t;
        }
    }
    OpParams &p = op.p;
    if (best) {
        p.station = best->station;
        p.vc = best->vc;
        p.feed = best->feed > 0 ? best->feed : p.feed;
        if (best->doc > 0) p.doc = best->doc;
    }
    p.maxRpm = 3000;
    const Profile &prof = job.profile;
    switch (k) {
    case OpKind::Face: p.doc = 1.0; p.allowZ = 0; break;
    case OpKind::FinishOD: case OpKind::FinishID: p.allowX = 0; p.allowZ = 0; break;
    case OpKind::RoughID: p.allowX = 0.4; p.allowZ = 0.1; break;
    case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::Part:
        p.allowX = 0; p.allowZ = 0; p.maxRpm = 2000;
        p.grooveZ = prof.valid() ? prof.zMin / 2 : -20;
        p.grooveDia = prof.valid() ? prof.maxR * 2 - 4 : 40;
        if (k == OpKind::Part) { p.peck = 0; }
        break;
    case OpKind::StraightTurn:
        p.allowX = 0; p.allowZ = 0;
        p.straightDia = prof.valid() ? std::max(1.0, std::round(prof.maxR * 2)) : job.stock.diameter - 4;
        if (p.straightDia >= job.stock.diameter - 0.01) p.straightDia = job.stock.diameter - 2;
        p.straightZ = prof.valid() ? prof.zMin : -30;
        p.useCycle = true;
        break;
    case OpKind::WaveTurn: p.rampAngle = 15; p.docMinPct = 60; break;
    case OpKind::RoughProfile: p.doc = std::min(p.doc, 1.5); break;
    case OpKind::FinishGroove: p.allowX = 0; p.allowZ = 0; p.maxRpm = 2000; break;
    case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish: {
        p.allowX = 0; p.allowZ = 0; p.maxRpm = 1500; p.peck = 1;
        const double w = best ? best->width : 3;
        p.fgOuterDia = prof.valid() ? std::round(prof.maxR * 2 * 0.75) : 40;
        p.fgInnerDia = std::max(2.0, p.fgOuterDia - 2 * std::max(w * 1.6, 4.0));
        p.fgDepth = 3; p.fgFaceZ = 0;
        break;
    }
    case OpKind::ThreadOD: case OpKind::ThreadID: case OpKind::ThreadProfile: {
        p.css = false;
        p.pitch = 1.5;
        // ilk silindirik bölüm
        const Poly &pp = k == OpKind::ThreadOD ? prof.outer : prof.inner;
        double bestLen = 0;
        for (size_t i = 0; i + 1 < pp.size(); ++i) {
            const QPointF a = pp[i], b = pp[i + 1];
            if (std::abs(a.y() - b.y()) < 1e-3 && a.y() > 0.5 && a.x() - b.x() > bestLen) {
                bestLen = a.x() - b.x();
                p.threadDia = 2 * a.y();
                p.threadZ0 = a.x() > -3 ? 0 : a.x();
                p.threadZ1 = b.x();
                if (bestLen > 4) break;
            }
        }
        if (k == OpKind::ThreadID && bestLen > 0) p.threadDia = p.threadDia + 1.0825 * p.pitch;  // iç: delik = diş dibi çapı
        p.vc = 100;
        break;
    }
    case OpKind::Drill: case OpKind::CenterDrill:
        p.css = false;
        p.depth = k == OpKind::CenterDrill ? 4 : (!prof.inner.empty() ? -prof.zMin + 2 : 20);
        if (k == OpKind::Drill && !prof.inner.empty()) {
            // kör delikse delik dibi
            double deepest = 0;
            for (const QPointF &q : prof.inner) if (q.y() > 0.01) deepest = std::min(deepest, q.x());
            if (deepest > prof.zMin + 0.5) p.depth = -deepest;
            p.fullDiaDepth = false;
        }
        p.peck = k == OpKind::Drill ? 5 : 0;
        p.dwell = k == OpKind::CenterDrill ? 0.5 : 0;
        p.drillCycle = 0;
        break;
    case OpKind::Tap: case OpKind::CTapAxial: case OpKind::CTapRadial: {
        p.css = false;
        p.clearance = 5;   // kılavuz devrini alıp dönsün diye alından açık başlar
        p.peck = 0;
        p.pitch = best ? best->pitch : 1.25;
        p.depth = 15;
        p.pcd = prof.valid() ? std::max(5.0, prof.outerAt(-0.01) + std::max(0.0, prof.innerAt(-0.01))) : 40;
        p.radialZ = prof.valid() ? prof.zMin / 3 : -10;
        if (best) p.liveRpm = rpmFromVc(best->vc, best->dia, 6000);
        else p.vc = 10;  // takım yoksa da kılavuz hızı
        // yerini ve boyunu diş altı matkabından alır
        const OpKind pre = k == OpKind::Tap ? OpKind::Drill : k == OpKind::CTapAxial ? OpKind::CDrillAxial : OpKind::CDrillRadial;
        for (auto it = job.ops.rbegin(); it != job.ops.rend(); ++it) {
            const Tool *d = it->kind == pre ? job.tool(it->p.station) : nullptr;
            if (!d || (best && std::abs(d->dia - best->tapDrillDia()) > 0.3 * best->pitch)) continue;
            p.pcd = it->p.pcd; p.holeCount = it->p.holeCount; p.startAngle = it->p.startAngle; p.radialZ = it->p.radialZ;
            p.depth = std::max(p.pitch, std::floor(fullDepth(*it, *d) - 3 * p.pitch));
            break;
        }
        break;
    }
    case OpKind::Knurl: {
        p.dwell = 1;
        p.clearance = 2;
        p.pitch = best ? best->pitch : 1.0;
        if (best) p.feed = best->feed;
        // en uzun silindir
        double len = 0;
        for (size_t i = 0; i + 1 < prof.outer.size(); ++i) {
            const QPointF a = prof.outer[i], b = prof.outer[i + 1];
            if (std::abs(a.y() - b.y()) < 1e-3 && a.y() > 2 && a.x() - b.x() > len + 1e-6) { len = a.x() - b.x(); p.knurlDia = std::round(200 * a.y()) / 100; p.knurlZ0 = a.x(); p.knurlZ1 = b.x(); }
        }
        break;
    }
    case OpKind::Polygon: {
        p.clearance = 2;
        p.doc = best && best->doc > 0 ? best->doc : 0.5;
        if (best) p.polySides = polygonSides(*best);
        // alındaki silindir: köşeler bu çapta
        double z1 = -10, r = 0;
        for (size_t i = 0; i + 1 < prof.outer.size(); ++i) {
            const QPointF a = prof.outer[i], b = prof.outer[i + 1];
            if (std::abs(a.y() - b.y()) < 1e-3 && a.y() > 2 && a.x() - b.x() > 2) { r = a.y(); z1 = b.x(); break; }
        }
        p.polyDia = r > 0 ? std::round(200 * r) / 100 : 0;
        p.polyZ1 = z1;
        p.polyAF = std::floor((r > 0 ? p.polyDia : job.stock.diameter) * std::cos(kPi / p.polySides));
        break;
    }
    case OpKind::KeySlot: {
        p.clearance = 3;
        p.holeCount = 1;
        p.springPasses = 2;
        p.liveFeed = 4000;  // mm/dk vuruş hızı
        // delik: iç profilin en dar silindiri
        double r = 1e30;
        for (size_t i = 0; i + 1 < prof.inner.size(); ++i) {
            const QPointF a = prof.inner[i], b = prof.inner[i + 1];
            if (std::abs(a.y() - b.y()) < 1e-3 && a.y() > 2 && a.x() - b.x() > 3 && a.y() < r) { r = a.y(); p.keyZ1 = b.x(); }
        }
        if (r < 1e29) p.keyBore = std::round(200 * r) / 100;  // ağdan gelen çap: 0,01'e yuvarla
        if (prof.valid() && p.keyZ1 < prof.zMin + 0.05) p.keyZ1 = prof.zMin - 2;  // boydan boya: arkadan çıkar
        if (const KeySize k = keyForBore(p.keyBore); k.width > 0) { p.keyWidth = k.width; p.keyDepth = k.depth; }
        for (const Tool &t : job.tools)  // genişliği uyan kalem
            if (t.kind == ToolKind::Broach && std::abs(t.width - p.keyWidth) < 0.005) p.station = t.station;
        break;
    }
    case OpKind::CMillFace: case OpKind::CMillSide:
        p.css = false;
        p.clearance = 2;
        p.millDoc = k == OpKind::CMillFace ? 1.0 : 0.5;
        p.millStepPct = 50;
        if (best) {
            p.liveRpm = rpmFromVc(best->vc, best->dia, 6000);
            p.liveFeed = std::max(20.0, std::round(p.liveRpm * (best->feed > 0 ? best->feed : 0.1)));
        }
        break;
    case OpKind::CDrillAxial: case OpKind::CDrillRadial:
        p.css = false;
        p.depth = 10;
        p.peck = 3;
        p.pcd = prof.valid() ? std::max(5.0, prof.outerAt(-0.01) + std::max(0.0, prof.innerAt(-0.01))) : 40;
        p.radialZ = prof.valid() ? prof.zMin / 3 : -10;
        break;
    default: break;
    }
    // malzemeye göre kesme hızı
    const double mf = materialVcFactor(job.material);
    p.vc = std::round(p.vc * mf);
    if (isCDrill(k) || isCMill(k)) p.liveRpm = int(std::round(p.liveRpm * mf));
    // tüm işlemler G97 sabit devir (G50 / G96 yok): devir kesme hızı ve referans çaptan
    p.css = false;
    p.maxRpm = 10000;  // devir sınırı tezgah ayarından (İş mili en yüksek devir)
    p.rpm = rpmFromVc(p.vc, rpmRefDia(op, job), 4000);
    p.rpmDirect = true;
    if (opHasSimpleLeads(k)) { op.p.leadInLen = 0; op.p.leadInAngle = 90; op.p.leadOutLen = 0; op.p.leadOutAngle = 90; }
    return op;
}

bool isCMill(OpKind k) { return k == OpKind::CMillFace || k == OpKind::CMillSide; }
bool isTap(OpKind k) { return k == OpKind::Tap || k == OpKind::CTapAxial || k == OpKind::CTapRadial; }
bool isCDrill(OpKind k) { return k == OpKind::CDrillAxial || k == OpKind::CDrillRadial || k == OpKind::CTapAxial || k == OpKind::CTapRadial; }

int rpmFromVc(double vc, double dia, int cap) {
    const double n = vc * 1000.0 / (3.14159265358979 * std::max(1.0, dia));
    return std::clamp(int(std::round(n / 10.0) * 10), 10, std::max(10, cap));
}

double rpmRefDia(const Operation &op, const Job &job) {
    const OpParams &p = op.p;
    const Tool *t = job.tool(p.station);
    const bool internal = t ? t->isInternal() : (op.kind == OpKind::RoughID || op.kind == OpKind::FinishID || op.kind == OpKind::GrooveID);
    switch (op.kind) {
    case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::FinishGroove:
        if (!p.autoGroove) return std::max(1.0, p.grooveDia);
        break;
    case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish: return std::max(1.0, p.fgOuterDia);
    case OpKind::StraightTurn: return std::max(p.straightDia, job.stock.diameter);
    case OpKind::Drill: case OpKind::CenterDrill: case OpKind::Tap: return t ? std::max(1.0, t->dia) : 10.0;
    case OpKind::ThreadOD: case OpKind::ThreadID: case OpKind::ThreadProfile: return std::max(1.0, p.threadDia);
    case OpKind::Knurl: return std::max(1.0, p.knurlDia);
    case OpKind::Polygon: return std::max(1.0, p.polyAF + 2 * (t ? t->dia : 80.0));  // uç parçaya göre milin tersine de ilerler
    case OpKind::KeySlot: return std::max(1.0, p.keyBore);
    default: break;
    }
    if (internal) {
        double r = 0;
        for (const QPointF &q : job.profile.inner) r = std::max(r, q.y());
        return std::max(10.0, 2 * r);
    }
    return std::max(1.0, job.stock.diameter);
}

QStringList latheMaterials() {
    return {QStringLiteral("< Yok >"), QStringLiteral("Yapı çeliği (St37, C45)"), QStringLiteral("Alaşımlı çelik (42CrMo4)"),
            QStringLiteral("Paslanmaz (304 / 316)"), QStringLiteral("Dökme demir (GG25)"), QStringLiteral("Alüminyum"),
            QStringLiteral("Pirinç / bronz"), QStringLiteral("Plastik (POM, PA)"), QStringLiteral("Takım çeliği (1.2379, sertleştirilmemiş)")};
}

double materialVcFactor(int m) {
    static const double f[] = {1.0, 1.0, 0.8, 0.7, 0.9, 2.5, 1.8, 2.0, 0.6};
    return m >= 0 && m < int(sizeof(f) / sizeof(f[0])) ? f[m] : 1.0;
}

double datumZ(const Job &job) {
    const double z = job.setup.datumRef == 1 ? (job.setup.datumEnd == 1 ? job.stock.faceAllow - job.stock.length : job.stock.faceAllow)
                                             : (job.setup.datumEnd == 1 ? job.profile.zMin : 0.0);
    return z;
}

QMatrix4x4 ProfileSetup::rotation() const {
    QMatrix4x4 m;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) m(r, c) = float(rot[size_t(r * 4 + c)]);
    return m;
}

void ProfileSetup::setRotation(const QMatrix4x4 &m) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) rot[size_t(r * 4 + c)] = m(r, c);
}

bool ProfileSetup::hasRotation() const { return !rotation().isIdentity(); }

// İç (bara) işlemleri: delik içinde X'te çıkılmaz. Başta delik dışından Z ile girilir, sonda önce X'te
// delik ortasına doğru (duvardan / kanaldan uzağa) çekilir, sonra Z ile delikten çıkılır.
// Alın, düz tornalama, kanal ve kesmede Giriş / Çıkış: işlemin ilk kesimine girişte ve son kesimden çıkışta
// ilerlemede kısa bir doğru. Açı 90: hava tarafından dik, 0: kesim yönünde.
static void simpleLeads(Operation &op, bool outside) {
    const OpParams &p = op.p;
    auto &mv = op.moves;
    auto inCycle = [&](int i) {
        for (const Operation::NcCycle &c : op.cycles) if (i >= c.from && i < c.to) return true;
        return false;
    };
    auto unitV = [](double z, double r) { const double l = std::hypot(z, r); return l > 1e-9 ? QPointF(z / l, r / l) : QPointF(0, 0); };
    auto airNormal = [&](QPointF t) {
        const QPointF a(-t.y(), t.x()), b(t.y(), -t.x());
        if (std::abs(a.y()) > 0.3) return outside ? (a.y() > 0 ? a : b) : (a.y() < 0 ? a : b);  // dış: +X, iç: eksene doğru
        return a.x() > b.x() ? a : b;  // radyal kesim: alın tarafı (+Z)
    };
    const double rad = 3.14159265358979323846 / 180.0;
    bool cycleSkip = false;
    // giriş
    if (p.leadInLen > 1e-6) {
        for (int i = 1; i < int(mv.size()); ++i) {
            if (mv[size_t(i)].type != Move::Feed) continue;
            if (inCycle(i)) { cycleSkip = true; break; }
            if (mv[size_t(i - 1)].type != Move::Rapid) break;
            const Move S = mv[size_t(i - 1)];
            const QPointF t = unitV(mv[size_t(i)].z - S.z, mv[size_t(i)].r - S.r);
            if (t.isNull()) break;
            const QPointF n = airNormal(t);
            const double a = std::clamp(p.leadInAngle, 0.0, 180.0) * rad;
            const QPointF d = p.leadInLen * (std::sin(a) * n - std::cos(a) * t);
            Move ls = S;
            ls.z += d.x(); ls.r += d.y();
            if (ls.r < 0) break;
            mv[size_t(i - 1)] = ls;
            Move f = mv[size_t(i)];
            f.z = S.z; f.r = S.r;
            mv.insert(mv.begin() + i, f);
            for (Operation::NcCycle &c : op.cycles) { if (c.from >= i) ++c.from; if (c.to >= i) ++c.to; }
            break;
        }
    }
    // çıkış
    if (p.leadOutLen > 1e-6) {
        for (int j = int(mv.size()) - 1; j >= 1; --j) {
            if (mv[size_t(j)].type != Move::Feed) continue;
            if (inCycle(j)) { cycleSkip = true; break; }
            const QPointF t = unitV(mv[size_t(j)].z - mv[size_t(j - 1)].z, mv[size_t(j)].r - mv[size_t(j - 1)].r);
            if (t.isNull()) break;
            const QPointF n = airNormal(t);
            const double a = std::clamp(p.leadOutAngle, 0.0, 180.0) * rad;
            // son kesim malzemeye dalarak bitiyorsa (kanal, kesme): yana gitmek duvara çarpar, aynı çizgiden geri çık
            const bool faceKind = op.kind == OpKind::FaceGrooveRough || op.kind == OpKind::FaceGrooveFinish;
            const bool plunge = faceKind ? t.x() < -0.3 : (outside ? t.y() < -0.3 : t.y() > 0.3);
            const QPointF d = plunge ? -p.leadOutLen * t : p.leadOutLen * (std::cos(a) * t + std::sin(a) * n);
            Move e = mv[size_t(j)];
            e.z += d.x(); e.r += d.y();
            if (e.r < 0) break;
            mv.insert(mv.begin() + j + 1, e);
            for (Operation::NcCycle &c : op.cycles) { if (c.from > j) ++c.from; if (c.to > j) ++c.to; }
            break;
        }
    }
    if (cycleSkip) op.warnings << QStringLiteral("Giriş / Çıkış çevrim (G90 / G94 / G75 / G74) içinde uygulanamaz: kullanmak için çevrimi kapatın");
}

// C ekseni frezede Z aralığı: unsurun yalnız aralıktaki dilimleri işlenir, takım sınırların dışına taşmaz
static void computeMillSpan(Operation &op, const Job &job, const Tool &t, const ZSpan &span) {
    const MillGeom full = op.mill;
    if (!span.on || !full.valid()) { computeCMill(op, job, t); return; }
    const double hi = std::min(full.zTop(), span.zt), lo = std::max(full.zBottom(), span.zb);
    if (hi - lo < 0.01) { op.warnings << QStringLiteral("Seçilen Z aralığında freze unsuru yok"); return; }
    MillGeom g = full;
    g.zs.clear(); g.remove.clear(); g.keepOut.clear(); g.rs.clear(); g.rOut.clear();
    for (size_t s = 0; s + 1 < full.zs.size(); ++s) {
        const double a = std::min(full.zs[s], hi), b = std::max(full.zs[s + 1], lo);
        if (a - b < 1e-6) continue;
        if (g.zs.empty()) g.zs.push_back(a);
        g.zs.push_back(b);
        if (s < full.remove.size()) g.remove.push_back(full.remove[s]);
        if (s < full.keepOut.size()) g.keepOut.push_back(full.keepOut[s]);
        if (s < full.rOut.size()) g.rOut.push_back(full.rOut[s]);
        if ((s + 1) * size_t(full.na) <= full.rs.size())
            g.rs.insert(g.rs.end(), full.rs.begin() + long(s * size_t(full.na)), full.rs.begin() + long((s + 1) * size_t(full.na)));
    }
    if (full.type == 0 && hi < full.zTop() - 0.01)
        op.warnings << QStringLiteral("%1 üstü bu işlemde boşaltılmaz: önceden boşaltılmış olmalı").arg(zText(hi));
    op.mill = g;
    computeCMill(op, job, t, full.type == 0 ? full.zTop() : -1e30);
    op.mill = full;
}

static void safeInternalEnds(Operation &op, const Job &job) {
    if (op.moves.empty()) return;
    const OpParams &p = op.p;
    const double zOut = std::max(0.0, job.stock.faceAllow) + std::max(0.5, p.clearance);
    const double inside = zOut - 1e-6;
    // yolun delik içinde gittiği en küçük yarıçap (bu nokta zaten serbest)
    double minMoveR = 1e30;
    for (const Move &m : op.moves)
        if (m.z < inside) minMoveR = std::min(minMoveR, m.r);
    if (minMoveR > 1e29) return;  // hep delik dışında
    // z0..zOut arasında delikteki en dar yarıçap (profil iç çapı ve kütük deliği)
    auto boreMin = [&](double z0) {
        double r = 1e30;
        const Profile &pr = job.profile;
        for (double z = std::min(z0, 0.0); z <= 0.0 + 1e-9; z += 0.1) {
            const double v = pr.innerAt(std::min(z, -1e-4));
            if (v > 0) r = std::min(r, v);
        }
        for (const QPointF &q : pr.inner)
            if (q.x() >= z0 - 1e-9 && q.x() <= 0 && q.y() > 0) r = std::min(r, q.y());
        return r;
    };
    auto exitR = [&](double z, double r) {
        double rr = std::min(r, boreMin(z) - std::max(0.2, p.clearance));
        return std::max(rr, std::min(r, minMoveR));
    };
    // giriş
    const Move first = op.moves.front();
    if (first.z < inside) {
        const double r = exitR(first.z, first.r);
        std::vector<Move> pre;
        Move a; a.type = Move::Rapid; a.z = zOut; a.r = r;
        pre.push_back(a);
        if (std::abs(r - first.r) > 1e-6) { Move b = a; b.z = first.z; pre.push_back(b); }
        op.moves.insert(op.moves.begin(), pre.begin(), pre.end());
        for (Operation::NcCycle &c : op.cycles) { c.from += int(pre.size()); c.to += int(pre.size()); }
    }
    // çıkış
    const Move last = op.moves.back();
    if (last.z < inside) {
        const double r = exitR(last.z, last.r);
        if (std::abs(r - last.r) > 1e-6) rapid(op.moves, last.z, r);
        rapid(op.moves, zOut, r);
    }
}

bool compute(Operation &op, const Job &job, int index) {
    op.moves.clear();
    op.warnings.clear();
    op.cycleContour.clear();
    op.dirty = false;
    const Tool *t = job.tool(op.p.station);
    if (!t) {
        op.warnings << QStringLiteral("T%1 istasyonunda takım yok").arg(op.p.station);
        return false;
    }
    if (!toolFits(op.kind, *t)) op.warnings << QStringLiteral("Takım (%1) bu işleme uygun değil").arg(t->tap ? QStringLiteral("Kılavuz") : toolKindName(t->kind));
    if (isTap(op.kind)) {  // kılavuzda ilerleme = adım
        op.p.feed = op.p.pitch;
        op.p.liveFeed = op.p.pitch * op.p.liveRpm;
    }
    const bool needProfile = op.kind != OpKind::Face && op.kind != OpKind::Drill && op.kind != OpKind::CenterDrill &&
                             op.kind != OpKind::ThreadOD && op.kind != OpKind::ThreadID && op.kind != OpKind::CDrillAxial &&
                             op.kind != OpKind::Tap && op.kind != OpKind::CTapAxial &&
                             op.kind != OpKind::Knurl && op.kind != OpKind::Polygon && op.kind != OpKind::KeySlot &&
                             op.kind != OpKind::StraightTurn && op.kind != OpKind::ThreadProfile &&
                             op.kind != OpKind::FaceGrooveRough && op.kind != OpKind::FaceGrooveFinish && !isCMill(op.kind);
    op.compContour.clear();
    op.cycles.clear();
    op.facingCycle = false;
    op.cyclePasses = 0;
    if (needProfile && !job.profile.valid()) {
        op.warnings << QStringLiteral("Parça profili yok: önce STEP / STL parça açın");
        return false;
    }
    if (op.p.zRange && opHasZRange(op.kind) && op.p.zrTo >= op.p.zrFrom - 0.01) {
        op.warnings << QStringLiteral("Z aralığı: Bitiş Z, Başlangıç Z'den geride (daha eksi) olmalı");
        return false;
    }
    const ZSpan span = opHasZRange(op.kind) ? zSpan(job, op.p, index) : ZSpan();
    switch (op.kind) {
    case OpKind::Face: computeFace(op, job, *t); break;
    case OpKind::RoughID:
        if (op.p.idFromSolid) computeIdFromSolid(op, job, *t, span);
        else computeTurn(op, job, *t, index, span);
        break;
    case OpKind::RoughOD: case OpKind::FinishOD: case OpKind::FinishID:
    case OpKind::WaveTurn: case OpKind::RoughProfile: computeTurn(op, job, *t, index, span); break;
    case OpKind::StraightTurn: computeStraight(op, job, *t, index, span); break;
    case OpKind::GrooveOD: case OpKind::GrooveID: computeGroove(op, job, *t, false, span); break;
    case OpKind::FinishGroove: computeGroove(op, job, *t, true, span); break;
    case OpKind::FaceGrooveRough: computeFaceGroove(op, job, *t, false); break;
    case OpKind::FaceGrooveFinish: computeFaceGroove(op, job, *t, true); break;
    case OpKind::ThreadProfile: computeThreadProfile(op, job, *t, span); break;
    case OpKind::Part: computePart(op, job, *t); break;
    case OpKind::ThreadOD: case OpKind::ThreadID: computeThread(op, job, *t, span); break;
    case OpKind::Drill: case OpKind::CenterDrill: computeDrill(op, job, *t, span); break;
    case OpKind::CDrillAxial: case OpKind::CDrillRadial: computeCDrill(op, job, *t); break;
    case OpKind::Tap: computeDrill(op, job, *t, span); checkTapHole(op, job, *t, index); break;
    case OpKind::CTapAxial: case OpKind::CTapRadial: computeCDrill(op, job, *t); checkTapHole(op, job, *t, index); break;
    case OpKind::CMillFace: case OpKind::CMillSide: computeMillSpan(op, job, *t, span); break;
    case OpKind::Knurl: computeKnurl(op, job, *t); break;
    case OpKind::Polygon: computePolygon(op, job, *t); break;
    case OpKind::KeySlot: computeKeySlot(op, job, *t); break;
    default: break;
    }
    if (opHasSimpleLeads(op.kind)) simpleLeads(op, opIsOutside(op.kind, t));
    if (t->isInternal() && op.kind != OpKind::KeySlot) safeInternalEnds(op, job);
    if (!isCMill(op.kind)) applyFeedRates(op, *t);
    if (op.moves.empty() && op.warnings.isEmpty()) op.warnings << QStringLiteral("Takım yolu boş");
    return !op.moves.empty();
}

}  // namespace lathe
