#include "RotaryPocket.h"
#include "Parallel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>

namespace rotpocket {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = 180.0 / kPi;
constexpr double kFar = 1e9;

double wrapPi(double d) {
    if (std::abs(d) > 6 * kPi) d = std::fmod(d, 2 * kPi);
    while (d > kPi) d -= 2 * kPi;
    while (d <= -kPi) d += 2 * kPi;
    return d;
}
double wrapDeg(double d) { return wrapPi(d / kDeg) * kDeg; }

// Açılmış silindirde (X, açı) ızgara. Açı yönü süreklidir: k ve k + nA aynı yer.
struct Grid {
    int nA = 0, nX = 0;
    double x0 = 0, dx = 1;  // X
    double dth = 1;         // açı adımı (radyan)
    size_t size() const { return size_t(nA) * size_t(nX); }
    size_t at(int k, int i) const { return size_t(k) * size_t(nX) + size_t(i); }
    double x(int i) const { return x0 + i * dx; }
    double th(int k) const { return k * dth; }
    int wrapK(int k) const {
        k %= nA;
        return k < 0 ? k + nA : k;
    }
};

struct Tri {
    QVector3D v[3];  // eksene göre (y, z)
    double rMin = 0, rMax = 0, xMin = 0, xMax = 0;
};

// Üçgenin YZ izdüşümünün eksene en yakın uzaklığı (izdüşüm ekseni içeriyorsa 0)
double triAxisDistance(const QVector3D *v) {
    double best = 1e30;
    int pos = 0, neg = 0;
    for (int k = 0; k < 3; ++k) {
        const double ay = v[k].y(), az = v[k].z(), by = v[(k + 1) % 3].y(), bz = v[(k + 1) % 3].z();
        const double dy = by - ay, dz = bz - az, L2 = dy * dy + dz * dz;
        const double t = L2 > 1e-18 ? std::clamp(-(ay * dy + az * dz) / L2, 0.0, 1.0) : 0.0;
        best = std::min(best, std::hypot(ay + dy * t, az + dz * t));
        const double cr = ay * bz - az * by;
        if (cr > 1e-12) ++pos;
        else if (cr < -1e-12) ++neg;
    }
    return pos == 3 || neg == 3 ? 0.0 : best;
}

std::vector<Tri> collect(const Mesh &mesh, double aY, double aZ, double xa, double xb) {
    std::vector<Tri> out;
    out.reserve(mesh.triangles.size());
    for (const Triangle &t : mesh.triangles) {
        Tri q;
        q.xMin = std::min({t.v[0].x(), t.v[1].x(), t.v[2].x()});
        q.xMax = std::max({t.v[0].x(), t.v[1].x(), t.v[2].x()});
        if (q.xMax < xa || q.xMin > xb) continue;
        for (int k = 0; k < 3; ++k) {
            q.v[k] = QVector3D(t.v[k].x(), float(t.v[k].y() - aY), float(t.v[k].z() - aZ));
            q.rMax = std::max(q.rMax, std::hypot(double(q.v[k].y()), double(q.v[k].z())));
        }
        q.rMin = triAxisDistance(q.v);
        out.push_back(q);
    }
    return out;
}

// Her ızgara noktasında modelin eksenden en uzak yüzeyi (yoksa -1)
std::vector<float> surfaceRadius(const Grid &g, const std::vector<Tri> &tris) {
    std::vector<float> r(g.size(), -1.f);
    std::vector<float> sn(size_t(g.nA)), cs(size_t(g.nA));
    for (int k = 0; k < g.nA; ++k) {
        sn[size_t(k)] = float(std::sin(g.th(k)));
        cs[size_t(k)] = float(std::cos(g.th(k)));
    }
    const int slabs = 64;  // X dilimleri: her dilimi tek iş parçacığı yazar
    parallelFor(slabs, [&](int s) {
        const int iLo = int(qint64(g.nX) * s / slabs), iHi = int(qint64(g.nX) * (s + 1) / slabs) - 1;
        if (iHi < iLo) return;
        const double xLo = g.x(iLo), xHi = g.x(iHi);
        for (const Tri &t : tris) {
            if (t.xMax < xLo - 1e-6 || t.xMin > xHi + 1e-6) continue;
            const QVector3D e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0];
            int kLo = 0, kHi = g.nA - 1;
            if (t.rMin > 1e-6) {
                const double t0 = std::atan2(double(t.v[0].y()), double(t.v[0].z()));
                double lo = t0, hi = t0;
                for (int k = 1; k < 3; ++k) {
                    const double tk = t0 + wrapPi(std::atan2(double(t.v[k].y()), double(t.v[k].z())) - t0);
                    lo = std::min(lo, tk);
                    hi = std::max(hi, tk);
                }
                kLo = int(std::floor(lo / g.dth - 1e-3));
                kHi = int(std::ceil(hi / g.dth + 1e-3));
            }
            const int i0 = std::max(iLo, int(std::ceil((t.xMin - g.x0) / g.dx - 1e-6))), i1 = std::min(iHi, int(std::floor((t.xMax - g.x0) / g.dx + 1e-6)));
            for (int kk = kLo; kk <= kHi; ++kk) {
                const int k = g.wrapK(kk);
                const QVector3D d(0, sn[size_t(k)], cs[size_t(k)]);
                const QVector3D p = QVector3D::crossProduct(d, e2);
                const double det = QVector3D::dotProduct(e1, p);
                if (std::abs(det) < 1e-12) continue;
                for (int i = i0; i <= i1; ++i) {
                    const QVector3D tv = QVector3D(float(g.x(i)), 0, 0) - t.v[0];
                    const double u = QVector3D::dotProduct(tv, p) / det;
                    if (u < -1e-4 || u > 1.0001) continue;
                    const QVector3D q = QVector3D::crossProduct(tv, e1);
                    const double v = QVector3D::dotProduct(d, q) / det;
                    if (v < -1e-4 || u + v > 1.0001) continue;
                    const double hit = QVector3D::dotProduct(e2, q) / det;
                    float &c = r[g.at(k, i)];
                    if (hit > 0 && hit > c) c = float(hit);
                }
            }
        }
    });
    return r;
}

// Modelin r = q silindiriyle kesiti: (x, açı) doğru parçaları. pad: kesin olmayan (ızgaradan gelen) noktanın payı
struct Seg {
    double x0, t0, x1, t1, pad;
};

void sectionTri(const QVector3D &a, const QVector3D &b, const QVector3D &c, double q, double maxEdge, int depth, std::vector<Seg> &out) {
    const QVector3D v[3] = {a, b, c};
    double r[3], rMax = 0;
    for (int k = 0; k < 3; ++k) rMax = std::max(rMax, r[k] = std::hypot(double(v[k].y()), double(v[k].z())));
    if (rMax <= q || triAxisDistance(v) >= q) return;
    // Uzun kenarlı üçgen bölünür: kesit eğrisi doğru parçasından sapmasın, içeride kalan kesit kaçmasın
    int longest = 0;
    double L[3];
    for (int k = 0; k < 3; ++k) {
        L[k] = (v[(k + 1) % 3] - v[k]).length();
        if (L[k] > L[longest]) longest = k;
    }
    if (L[longest] > maxEdge && depth < 24) {
        const QVector3D &p = v[longest], &s = v[(longest + 1) % 3], &o = v[(longest + 2) % 3];
        const QVector3D m = (p + s) * 0.5f;
        sectionTri(p, m, o, q, maxEdge, depth + 1, out);
        sectionTri(m, s, o, q, maxEdge, depth + 1, out);
        return;
    }
    double px[2], pt[2];
    int n = 0;
    for (int k = 0; k < 3 && n < 2; ++k) {
        const int j = (k + 1) % 3;
        if ((r[k] > q) == (r[j] > q)) continue;
        // |P0 + t (P1 - P0)| = q
        const double y0 = v[k].y(), z0 = v[k].z(), dy = v[j].y() - y0, dz = v[j].z() - z0;
        const double A = dy * dy + dz * dz, B = 2 * (y0 * dy + z0 * dz), C = y0 * y0 + z0 * z0 - q * q;
        double t = 0.5;
        if (A > 1e-18) {
            const double disc = std::sqrt(std::max(0.0, B * B - 4 * A * C)), ta = (-B - disc) / (2 * A), tb = (-B + disc) / (2 * A);
            t = ta >= -1e-9 && ta <= 1 + 1e-9 ? ta : tb;
        }
        t = std::clamp(t, 0.0, 1.0);
        px[n] = v[k].x() + t * (v[j].x() - v[k].x());
        pt[n] = std::atan2(y0 + t * dy, z0 + t * dz);
        ++n;
    }
    if (n == 2) out.push_back({px[0], pt[0], px[1], pt[0] + wrapPi(pt[1] - pt[0]), 0});
}

std::vector<Seg> section(const std::vector<Tri> &tris, double q, double maxEdge) {
    const int parts = 64;
    std::vector<std::vector<Seg>> piece(static_cast<size_t>(parts));
    parallelFor(parts, [&](int s) {
        const size_t a = tris.size() * size_t(s) / parts, b = tris.size() * size_t(s + 1) / parts;
        for (size_t i = a; i < b; ++i)
            if (tris[i].rMin < q && tris[i].rMax > q) sectionTri(tris[i].v[0], tris[i].v[1], tris[i].v[2], q, maxEdge, 0, piece[size_t(s)]);
    });
    std::vector<Seg> out;
    for (auto &p : piece) out.insert(out.end(), p.begin(), p.end());
    return out;
}

double segDistance(const Seg &s, double x, double th, double rad) {
    const double ax = s.x0 - x, ay = rad * wrapPi(s.t0 - th), dx = s.x1 - s.x0, dy = rad * (s.t1 - s.t0);
    const double L2 = dx * dx + dy * dy, t = L2 > 1e-18 ? std::clamp(-(ax * dx + ay * dy) / L2, 0.0, 1.0) : 0.0;
    return std::max(0.0, std::hypot(ax + dx * t, ay + dy * t) - s.pad);
}

// Kesite uzaklık (mm, rad yarıçapında açılmış yüzeyde). band içindeki değerler kesin, ötesi en yakın parçanın
// komşudan komşuya taşınmasıyla (kenar kesin olduğundan yalnız iç halkaları etkiler).
std::vector<float> distanceTo(const Grid &g, std::vector<Seg> &segs, const std::vector<char> &solid, double rad, double band) {
    const double ds = rad * g.dth;
    std::vector<float> d(g.size(), float(kFar));
    std::vector<int> who(g.size(), -1);
    auto splat = [&](int id) {
        const Seg &s = segs[size_t(id)];
        const int i0 = std::max(0, int(std::floor((std::min(s.x0, s.x1) - band - g.x0) / g.dx))),
                  i1 = std::min(g.nX - 1, int(std::ceil((std::max(s.x0, s.x1) + band - g.x0) / g.dx)));
        const double tb = band / rad;
        int k0 = int(std::floor((std::min(s.t0, s.t1) - tb) / g.dth)), k1 = int(std::ceil((std::max(s.t0, s.t1) + tb) / g.dth));
        if (k1 - k0 >= g.nA) k1 = k0 + g.nA - 1;
        for (int kk = k0; kk <= k1; ++kk) {
            const int k = g.wrapK(kk);
            for (int i = i0; i <= i1; ++i) {
                const float v = float(segDistance(s, g.x(i), g.th(k), rad));
                float &c = d[g.at(k, i)];
                if (v < c) {
                    c = v;
                    who[g.at(k, i)] = id;
                }
            }
        }
    };
    for (int id = 0; id < int(segs.size()); ++id) splat(id);
    // Kesitte görünmeyen kenar (ters açı, üstte taşan çıkıntı): dolu / boş sınırı ızgaradan alınır, bir hücre payla
    const double cell = std::max(g.dx, ds);
    const size_t exact = segs.size();
    for (int k = 0; k < g.nA; ++k)
        for (int i = 0; i < g.nX; ++i) {
            const size_t n = g.at(k, i);
            if (!solid[n] || d[n] <= 1.5 * cell) continue;
            const bool edge = (i > 0 && !solid[n - 1]) || (i + 1 < g.nX && !solid[n + 1]) || !solid[g.at(g.wrapK(k - 1), i)] || !solid[g.at(g.wrapK(k + 1), i)];
            if (edge) segs.push_back({g.x(i), g.th(k), g.x(i), g.th(k), cell});
        }
    for (size_t id = exact; id < segs.size(); ++id) splat(int(id));
    if (segs.empty()) return d;
    // Yayma: dört yönlü süpürme, açı yönü kapalı olduğundan iki tur
    auto relax = [&](int k, int i, int kn, int in_) {
        if (in_ < 0 || in_ >= g.nX) return;
        const size_t n = g.at(k, i);
        const int id = who[g.at(g.wrapK(kn), in_)];
        if (id < 0 || id == who[n]) return;
        const float v = float(segDistance(segs[size_t(id)], g.x(i), g.th(k), rad));
        if (v < d[n]) {
            d[n] = v;
            who[n] = id;
        }
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (int k = 0; k < g.nA; ++k) {
            for (int i = 0; i < g.nX; ++i) {
                relax(k, i, k - 1, i - 1);
                relax(k, i, k - 1, i);
                relax(k, i, k - 1, i + 1);
                relax(k, i, k, i - 1);
            }
            for (int i = g.nX - 1; i >= 0; --i) relax(k, i, k, i + 1);
        }
        for (int k = g.nA - 1; k >= 0; --k) {
            for (int i = g.nX - 1; i >= 0; --i) {
                relax(k, i, k + 1, i + 1);
                relax(k, i, k + 1, i);
                relax(k, i, k + 1, i - 1);
                relax(k, i, k, i + 1);
            }
            for (int i = 0; i < g.nX; ++i) relax(k, i, k, i - 1);
        }
    }
    return d;
}

// Bağlı bölgeler (4 komşu, açı yönü kapalı). Dönen: bölge sayısı; label -1 = dışarıda
// nodes: bakılacak noktalar; label bu noktalarda önceden -1 olmalı
template <typename In>
int components(const Grid &g, const std::vector<int> &nodes, In &&inside, std::vector<int> &label) {
    std::vector<int> stack;
    int n = 0;
    for (int s : nodes) {
        if (label[size_t(s)] >= 0 || !inside(size_t(s))) continue;
        label[size_t(s)] = n;
        stack.assign(1, s);
        while (!stack.empty()) {
            const int c = stack.back();
            stack.pop_back();
            const int k = c / g.nX, i = c % g.nX;
            const size_t nb[4] = {g.at(g.wrapK(k - 1), i), g.at(g.wrapK(k + 1), i), size_t(i > 0 ? c - 1 : c), size_t(i + 1 < g.nX ? c + 1 : c)};
            for (size_t q : nb)
                if (label[q] < 0 && inside(q)) {
                    label[q] = n;
                    stack.push_back(int(q));
                }
        }
        ++n;
    }
    return n;
}

struct P2 {
    double x, a;  // mm, derece (sürekli, 360'ı aşabilir)
};
// Kapalı halka: pts[0] tekrar edilmez; wind = çevreyi dolanma (-1, 0, +1), kapanışta açı 360 * wind kayar
struct Loop {
    std::vector<P2> pts;
    int wind = 0;
    int label = -1;
    double length = 0;  // mm
};

double dist(const P2 &p, const P2 &q, double rad) { return std::hypot(q.x - p.x, (q.a - p.a) / kDeg * rad); }

void simplifyLoop(Loop &l, double rad, double tol) {
    std::vector<P2> p = l.pts;
    p.push_back({l.pts.front().x, l.pts.front().a + 360.0 * l.wind});
    const int n = int(p.size());
    if (n < 5) return;
    std::vector<char> keep(size_t(n), 0);
    keep[0] = keep[size_t(n - 1)] = 1;
    // kapalı halka: başlangıçtan en uzak nokta da kalır
    int mid = 0;
    double fd = -1;
    for (int k = 1; k < n - 1; ++k)
        if (const double d = dist(p[0], p[size_t(k)], rad); d > fd) fd = d, mid = k;
    keep[size_t(mid)] = 1;
    std::vector<std::pair<int, int>> st{{0, mid}, {mid, n - 1}};
    while (!st.empty()) {
        const auto [a, b] = st.back();
        st.pop_back();
        if (b - a < 2) continue;
        const double dx = p[size_t(b)].x - p[size_t(a)].x, dy = (p[size_t(b)].a - p[size_t(a)].a) / kDeg * rad, L2 = dx * dx + dy * dy;
        int worst = -1;
        double wd = tol;
        for (int k = a + 1; k < b; ++k) {
            const double ex = p[size_t(k)].x - p[size_t(a)].x, ey = (p[size_t(k)].a - p[size_t(a)].a) / kDeg * rad;
            const double t = L2 > 1e-18 ? std::clamp((ex * dx + ey * dy) / L2, 0.0, 1.0) : 0.0;
            if (const double d = std::hypot(ex - t * dx, ey - t * dy); d > wd) wd = d, worst = k;
        }
        // kontrol noktalar arasını düz sanır: tek adımda en fazla 5 derece (ekran ve simülasyon da yayı görsün)
        if (worst < 0 && std::abs(p[size_t(b)].a - p[size_t(a)].a) > 5.0) worst = (a + b) / 2;
        if (worst < 0) continue;
        keep[size_t(worst)] = 1;
        st.push_back({a, worst});
        st.push_back({worst, b});
    }
    l.pts.clear();
    for (int k = 0; k < n - 1; ++k)
        if (keep[size_t(k)]) l.pts.push_back(p[size_t(k)]);
}

// Duvar halkasını kesitin gerçek uzaklık eğrisine oturtur: yürüyen kareler noktayı hücre içinde doğrusal ara değerle
// bulur, duvarda hücre boyunda hafif dalga bırakırdı. Her nokta (ve araya eklenen orta nokta) en yakın kesit parçasından
// tam target kadar uzağa çekilir. Sınırı kesit olmayan nokta (X / A sınırı, bölge ayrımı) yerinde kalır.
class WallSnap {
public:
    WallSnap(const std::vector<Seg> &segs, double rad, double target, double cell) : m_segs(segs), m_rad(rad), m_target(target), m_cell(cell) {
        m_w = std::max(target + cell, 0.5);
        m_na = std::max(1, int(2 * kPi * rad / m_w));
        for (size_t i = 0; i < segs.size(); ++i) {
            const Seg &q = segs[i];
            const int i0 = ix(std::min(q.x0, q.x1)), i1 = ix(std::max(q.x0, q.x1)), k0 = ik(std::min(q.t0, q.t1)), k1 = ik(std::max(q.t0, q.t1));
            for (int a = i0; a <= i1; ++a)
                for (int k = k0; k <= k1; ++k) m_bins[key(a, k)].push_back(int(i));
        }
    }
    void apply(Loop &l) const {
        std::vector<P2> out;
        out.reserve(l.pts.size() * 2);
        for (size_t q = 0; q < l.pts.size(); ++q) {
            const P2 a = l.pts[q], b = q + 1 < l.pts.size() ? l.pts[q + 1] : P2{l.pts[0].x, l.pts[0].a + 360.0 * l.wind};
            out.push_back(snap(a));
            if (dist(a, b, m_rad) > 0.3 * m_cell) out.push_back(snap({(a.x + b.x) / 2, (a.a + b.a) / 2}));
        }
        l.pts = std::move(out);
    }

private:
    int ix(double x) const { return int(std::floor(x / m_w)); }
    int ik(double th) const { return int(std::floor(th / (2 * kPi) * m_na)); }
    qint64 key(int i, int k) const { return qint64(i) * 1000003 + ((k % m_na) + m_na) % m_na; }
    P2 snap(const P2 &p0) const {
        P2 p = p0;
        for (int it = 0; it < 8; ++it) {
            const double th = p.a / kDeg;
            double best = 1e30, gx = 0, gy = 0;
            const int i = ix(p.x), k = ik(th);
            for (int di = -1; di <= 1; ++di)
                for (int dk = -1; dk <= 1; ++dk) {
                    const auto f = m_bins.find(key(i + di, k + dk));
                    if (f == m_bins.end()) continue;
                    for (int id : f->second) {
                        const Seg &s = m_segs[size_t(id)];
                        const double ax = s.x0 - p.x, ay = m_rad * wrapPi(s.t0 - th), dx = s.x1 - s.x0, dy = m_rad * (s.t1 - s.t0), L2 = dx * dx + dy * dy;
                        const double t = L2 > 1e-18 ? std::clamp(-(ax * dx + ay * dy) / L2, 0.0, 1.0) : 0.0, vx = ax + dx * t, vy = ay + dy * t;
                        const double d = std::hypot(vx, vy) - s.pad;
                        if (d < best) best = d, gx = vx, gy = vy;
                    }
                }
            const double L = std::hypot(gx, gy), e = m_target - best;
            if (best > 1e29 || L < 1e-6 || std::abs(e) > 0.6 * m_cell) return p0;
            if (std::abs(e) < 1e-4) break;
            p.x -= gx / L * e;
            p.a -= gy / L * e / m_rad * kDeg;
        }
        return dist(p, p0, m_rad) <= 0.75 * m_cell ? p : p0;
    }
    const std::vector<Seg> &m_segs;
    double m_rad, m_target, m_cell, m_w = 1;
    int m_na = 1;
    std::unordered_map<qint64, std::vector<int>> m_bins;
};

// f > 0 bölgesinin sınırları (yürüyen kareler). Bölge gidiş yönünün solunda kalır.
// nodes: f > 0 olabilen noktalar (sıralı). next, touched: çağrılar arası yeniden kullanılan bellek
template <typename F>
std::vector<Loop> contours(const Grid &g, const std::vector<int> &nodes, F &&f, const std::vector<int> &label, double rad, double tol,
                           std::vector<int> &next, std::vector<int> &touched, const WallSnap *wall = nullptr) {
    const int nE = int(g.size());
    next.resize(size_t(nE) * 2, -1);
    touched.clear();
    auto hEdge = [&](int k, int i) { return int(g.at(k, i)); };       // (k,i)-(k,i+1)
    auto vEdge = [&](int k, int i) { return nE + int(g.at(k, i)); };  // (k,i)-(k+1,i)
    // Her kare bir kez: karenin artı olan ilk köşesinden bakılır
    for (int s : nodes) {
        if (f(size_t(s)) <= 0) continue;
        const int kn = s / g.nX, in0 = s % g.nX;
        for (int corner = 0; corner < 4; ++corner) {
            const int k = g.wrapK(corner >= 2 ? kn - 1 : kn), i = corner == 1 || corner == 2 ? in0 - 1 : in0;
            if (i < 0 || i + 1 >= g.nX) continue;
            const int k1 = g.wrapK(k + 1);
            const int m = (f(g.at(k, i)) > 0 ? 1 : 0) | (f(g.at(k, i + 1)) > 0 ? 2 : 0) | (f(g.at(k1, i + 1)) > 0 ? 4 : 0) | (f(g.at(k1, i)) > 0 ? 8 : 0);
            if (m == 15 || (m & ((1 << corner) - 1)) != 0) continue;
            const int e[4] = {hEdge(k, i), vEdge(k, i + 1), hEdge(k1, i), vEdge(k, i)};
            auto put = [&](int from, int to) {
                next[size_t(e[from])] = e[to];
                touched.push_back(e[from]);
            };
            switch (m) {
            case 1: put(0, 3); break;
            case 2: put(1, 0); break;
            case 3: put(1, 3); break;
            case 4: put(2, 1); break;
            case 5: put(0, 3), put(2, 1); break;
            case 6: put(2, 0); break;
            case 7: put(2, 3); break;
            case 8: put(3, 2); break;
            case 9: put(0, 2); break;
            case 10: put(1, 0), put(3, 2); break;
            case 11: put(1, 2); break;
            case 12: put(3, 1); break;
            case 13: put(0, 1); break;
            case 14: put(3, 0); break;
            default: break;
            }
        }
    }
    std::vector<Loop> out;
    auto point = [&](int e, int &in) {
        const bool h = e < nE;
        const int c = h ? e : e - nE, k = c / g.nX, i = c % g.nX;
        const size_t n0 = g.at(k, i), n1 = h ? g.at(k, i + 1) : g.at(g.wrapK(k + 1), i);
        const double f0 = f(n0), f1 = f(n1), t = std::clamp(f0 / (f0 - f1), 0.0, 1.0);
        in = int(f0 > 0 ? n0 : n1);
        return h ? P2{g.x0 + (i + t) * g.dx, g.th(k) * kDeg} : P2{g.x(i), (k + t) * g.dth * kDeg};
    };
    for (int e0 : touched) {
        if (next[size_t(e0)] < 0) continue;
        Loop l;
        int e = e0, in = 0;
        double a = 0;
        bool first = true;
        while (next[size_t(e)] >= 0) {
            P2 p = point(e, in);
            a = first ? p.a : a + wrapDeg(p.a - a);
            if (first) l.label = label[size_t(in)];
            first = false;
            p.a = a;
            if (l.pts.empty() || dist(l.pts.back(), p, rad) > 1e-6) l.pts.push_back(p);
            const int nx = next[size_t(e)];
            next[size_t(e)] = -1;
            e = nx;
        }
        if (l.pts.size() < 3 || e != e0) continue;
        const double back = a + wrapDeg(l.pts.front().a - a);
        l.wind = int(std::lround((back - l.pts.front().a) / 360.0));
        if (wall) wall->apply(l);
        simplifyLoop(l, rad, tol);
        for (size_t q = 0; q < l.pts.size(); ++q) {
            const P2 b = q + 1 < l.pts.size() ? l.pts[q + 1] : P2{l.pts[0].x, l.pts[0].a + 360.0 * l.wind};
            l.length += dist(l.pts[q], b, rad);
        }
        out.push_back(std::move(l));
    }
    return out;
}

// Küçük halkayı en yakın büyük halkanın arasına ekler: oradan çıkılır, dolaşılır, aynı yere dönülür
void detour(std::vector<Loop> &host, const Loop &dot, double rad) {
    Loop *at = nullptr;
    size_t seg = 0;
    P2 foot{0, 0};
    double best = 1e30;
    const P2 &c = dot.pts.front();
    for (Loop &l : host)
        for (size_t q = 0; q < l.pts.size(); ++q) {
            const P2 a = l.pts[q], b = q + 1 < l.pts.size() ? l.pts[q + 1] : P2{l.pts[0].x, l.pts[0].a + 360.0 * l.wind};
            const double dx = b.x - a.x, dy = (b.a - a.a) / kDeg * rad, ex = c.x - a.x, ey = wrapDeg(c.a - a.a) / kDeg * rad, L2 = dx * dx + dy * dy;
            const double t = L2 > 1e-18 ? std::clamp((ex * dx + ey * dy) / L2, 0.0, 1.0) : 0.0, d = std::hypot(ex - t * dx, ey - t * dy);
            if (d < best) best = d, at = &l, seg = q, foot = {a.x + t * dx, a.a + t * (b.a - a.a)};
        }
    if (!at) return;
    const double shift = foot.a + wrapDeg(c.a - foot.a) - c.a;
    std::vector<P2> ins{foot};
    for (const P2 &q : dot.pts) ins.push_back({q.x, q.a + shift});
    ins.push_back({c.x, c.a + shift});
    ins.push_back(foot);
    at->pts.insert(at->pts.begin() + std::ptrdiff_t(seg) + 1, ins.begin(), ins.end());
    at->length += 2 * best + dot.length;
}

struct Zone {
    int level = 0;   // kaçıncı halka (0: duvar dibi)
    int parent = -1;
    int node = 0;    // içinden bir ızgara noktası
    double depth = 0;  // bölgedeki en büyük uzaklık
    bool covered = false;  // bir dıştaki halka burayı zaten tarıyor
    std::vector<int> kids;
    std::vector<Loop> loops;
};

}  // namespace

bool compute(Operation &op, const MachiningContext &ctx, const Tool &tool, const Input &in) {
    const double toolR = tool.diameter / 2.0, allow = op.p.allowance, grow = toolR + allow;
    if (toolR < 0.05 || grow < 0.02) {
        op.warnings << QStringLiteral("Takım çapı (ya da eksi pay) döner cep için uygun değil.");
        op.dirty = true;
        return false;
    }
    auto cancelled = [&](double v) {
        if (!ctx.progress || ctx.progress(v)) return false;
        op.warnings << QStringLiteral("İptal edildi.");
        op.path = Toolpath{};
        op.dirty = true;
        return true;
    };
    if (tool.type != ToolType::FlatEndMill && tool.type != ToolType::BullNose)
        op.warnings << QStringLiteral("Döner cep düz uçlu ya da köşe radyuslu parmak freze içindir; yol takımın dış çapına göre hesaplandı.");

    // ---- Izgara ----
    double stockR = 0, stockMin = 1e30;
    for (int k = 0; k < 360; ++k) {
        const double r = in.stockR(k);
        stockR = std::max(stockR, r);
        stockMin = std::min(stockMin, r);
    }
    const double quality = std::clamp(op.p.resolution / 0.5, 0.5, 2.0);  // hassasiyet: 0,25 / 0,5 / 1,0
    double cell = std::clamp(tool.diameter / 8.0 * quality, 0.06, 1.0);
    const double xLo = in.x0, xHi = in.x1;
    const std::shared_ptr<const Mesh> fine = ctx.mesh->fineSurface();  // STEP: göz kenarı köşeli kalmasın
    const std::vector<Tri> tris = collect(fine ? *fine : *ctx.mesh, ctx.aY, ctx.aZ, xLo - grow - 2, xHi + grow + 2);
    double reach = 0;
    for (const Tri &t : tris) reach = std::max(reach, t.rMax);
    reach = std::max(reach, 0.5);
    const double rGrid = std::max(reach, stockR);
    cell = std::min(cell, grow / 2.5);
    cell = std::max(cell, std::sqrt((xHi - xLo) * 2 * kPi * rGrid / 12.0e6));  // bellek sınırı: en fazla 12 milyon nokta
    if (cell > grow / 1.6) {
        op.warnings << QStringLiteral("Alan bu takım için çok büyük (ya da pay çok eksi). X aralığını bölerek iki işlem yapın.");
        op.dirty = true;
        return false;
    }
    Grid g;
    const int nIn = std::max(2, int(std::ceil((xHi - xLo) / cell)));
    g.dx = (xHi - xLo) / nIn;
    g.x0 = xLo - g.dx;  // iki uçta birer boş sütun: halkalar X sınırında kapanır
    g.nX = nIn + 3;
    g.nA = std::max(24, int(std::ceil(2 * kPi * rGrid / cell)));
    g.dth = 2 * kPi / g.nA;
    const std::vector<float> surf = surfaceRadius(g, tris);
    if (cancelled(0.1)) return false;

    double top = 0;
    for (int k = 0; k < g.nA; ++k)
        for (int i = 1; i + 1 < g.nX; ++i) top = std::max(top, double(surf[g.at(k, i)]));
    if (top <= 0) {
        op.warnings << QStringLiteral("X aralığında model yok.");
        op.dirty = true;
        return false;
    }
    const double modelX0 = ctx.model.min.x(), modelX1 = ctx.model.max.x();
    // Modelin olmadığı yer (boydan boya delik) dolu sayılır: takım içeri dalmaz. Parça uçlarının dışı boştur.
    auto solidAt = [&](double q) {
        std::vector<char> s(g.size(), 0);
        for (int k = 0; k < g.nA; ++k)
            for (int i = 0; i < g.nX; ++i) {
                const float r = surf[g.at(k, i)];
                const double x = g.x(i);
                s[g.at(k, i)] = r < 0 ? (x > modelX0 + 1e-6 && x < modelX1 - 1e-6) : r > q;
            }
        return s;
    };

    // ---- İç / dış: üst yüzeyin hemen altında, duvarla çevrili bölgeler kapalıdır (göz, cep).
    // X sınırına ulaşan ya da çevreyi dolanan bölge dıştır. ----
    // Üçgenlere bölünmüş silindirde yüz ortaları yay yüksekliği kadar içeride kalır: kesit bunun altından alınır.
    double sag = 0;
    for (const Tri &t : tris) {
        if (std::min({std::hypot(t.v[0].y(), t.v[0].z()), std::hypot(t.v[1].y(), t.v[1].z()), std::hypot(t.v[2].y(), t.v[2].z())}) < top - 0.02) continue;
        const QVector3D n = QVector3D::normal(t.v[0], t.v[1], t.v[2]);
        if (std::abs(n.x()) < 0.5f) sag = std::max(sag, top - t.rMin);
    }
    const double qTop = top - std::min(0.02 + 1.2 * sag + std::min(0.03, 0.03 * op.p.stepDown), std::max(0.05, 0.6 * op.p.stepDown));
    std::vector<int> every(g.size());
    std::iota(every.begin(), every.end(), 0);
    std::vector<int> raw(g.size(), -1);
    std::vector<char> closed;
    std::vector<float> room;  // bölgenin en geniş yeri (duvara uzaklık)
    {
        std::vector<Seg> segs = section(tris, qTop, 2 * cell);
        const std::vector<char> solid = solidAt(qTop);
        const std::vector<float> d = distanceTo(g, segs, solid, qTop, 3 * cell);
        const int n = components(g, every, [&](size_t s) { return !solid[s] && d[s] > 0.75 * cell; }, raw);
        closed.assign(size_t(n), 1);
        room.assign(size_t(n), 0.f);
        for (size_t s = 0; s < g.size(); ++s)
            if (raw[s] >= 0) room[size_t(raw[s])] = std::max(room[size_t(raw[s])], d[s]);
        // dolanma: bölge açı dikişinin iki yanında birleşiyorsa, dikişi kesince bağlı kalıyor mu
        for (int k = 0; k < g.nA; ++k)
            for (int i : {0, 1, g.nX - 2, g.nX - 1})
                if (const int l = raw[g.at(k, i)]; l >= 0) closed[size_t(l)] = 0;
        std::vector<double> seen(g.size(), std::numeric_limits<double>::quiet_NaN());
        std::vector<int> stack;
        for (size_t s = 0; s < g.size(); ++s) {
            const int l = raw[s];
            if (l < 0 || !closed[size_t(l)] || !std::isnan(seen[s])) continue;
            seen[s] = double(s / size_t(g.nX));
            stack.assign(1, int(s));
            while (!stack.empty()) {
                const int c = stack.back();
                stack.pop_back();
                const int k = c / g.nX, i = c % g.nX;
                const std::array<std::pair<size_t, int>, 4> nb{{{g.at(g.wrapK(k - 1), i), -1}, {g.at(g.wrapK(k + 1), i), 1}, {size_t(c - 1), 0}, {size_t(c + 1), 0}}};
                for (const auto &[q, dk] : nb) {
                    if (raw[q] != l) continue;
                    const double want = seen[size_t(c)] + dk;
                    if (std::isnan(seen[q])) {
                        seen[q] = want;
                        stack.push_back(int(q));
                    } else if (std::abs(seen[q] - want) > 0.5)
                        closed[size_t(l)] = 0;  // başka turdan geri geldi: çevreyi dolanıyor
                }
            }
        }
    }
    int nClosed = 0;  // takımın girebildiği kapalı bölgeler
    for (size_t l = 0; l < closed.size(); ++l) nClosed += closed[l] && room[l] > grow;
    const int region = std::clamp(op.p.rotRegion, 0, 2);
    if (region == 1 && nClosed == 0) {
        op.warnings << QStringLiteral("Takımın gireceği, duvarla çevrili bölge (göz, cep) bulunamadı. Bölge ayarını Hepsi yapın, X aralığını daraltın ya da daha küçük takım seçin.");
        op.dirty = true;
        return false;
    }
    auto isClosed = [&](size_t s) { return raw[s] >= 0 && closed[size_t(raw[s])]; };
    // Ölçüm için: duvar dibindeki sınıflanmamış noktalar sayılmaz, duvarların üstü dışa aittir
    auto belongs = [&](size_t s, bool inner) { return inner ? isClosed(s) : raw[s] >= 0 ? !closed[size_t(raw[s])] : surf[s] > qTop; };

    // ---- Katmanlar: tabanlar modelden bulunur, aralar eşit bölünür (paso derinliğini aşmadan) ----
    auto inRange = [&](int k) { return !in.limited || std::abs(wrapDeg(g.th(k) * kDeg - in.aBeg - in.aSpan / 2)) <= in.aSpan / 2; };
    const double levelStep = std::max(0.05, op.p.stepDown);
    // Bölgenin (iç / dış) düz tabanları: yarıçap dağılımının tepeleri. Eğimli yüzey tepe yapmaz, orada eşit katman yeter.
    auto floorsFor = [&](bool inner) {
        const double w = 0.02;
        const int nb = int(std::ceil(reach / w)) + 2;
        const int fineN = 5;
        std::vector<qint64> cnt(size_t(nb), 0), fine(size_t(nb) * fineN, 0);
        for (int k = 0; k < g.nA; ++k) {
            if (!inRange(k)) continue;
            for (int i = 1; i + 1 < g.nX; ++i) {
                const size_t s = g.at(k, i);
                if (surf[s] < 0 || !belongs(s, inner)) continue;
                const int b = int(surf[s] / w);
                ++cnt[size_t(b)];
                ++fine[size_t(std::min(nb * fineN - 1, int(surf[s] / w * fineN)))];
            }
        }
        auto sum = [&](int a, int b) {
            qint64 n = 0;
            for (int k = std::max(0, a); k <= std::min(nb - 1, b); ++k) n += cnt[size_t(k)];
            return n;
        };
        std::vector<double> floors;
        const double cellA = g.dx * g.dth * std::max(1.0, top);
        const double need = 4.0 * toolR * toolR * kPi / cellA;  // takımın sığacağı kadar alan
        std::vector<char> used(size_t(nb), 0);
        for (int guard = 0; guard < 60; ++guard) {
            int best = -1;
            qint64 bestN = 0;
            for (int b = 1; b + 1 < nb; ++b) {
                if (used[size_t(b)]) continue;
                if (const qint64 n = sum(b - 1, b + 1); n > bestN) bestN = n, best = b;
            }
            if (best < 0 || double(bestN) < need) break;
            for (int b = std::max(0, best - 4); b <= std::min(nb - 1, best + 4); ++b) used[size_t(b)] = 1;
            const double around = double(sum(best - 12, best - 4) + sum(best + 4, best + 12)) * 3.0 / 18.0;
            if (double(bestN) < 4.0 * around) continue;
            // tabanın üst kenarı (üçgen köşeleri); duvar dibindeki az sayıda nokta sayılmaz
            qint64 acc = 0;
            int top5 = (best - 1) * fineN;
            for (const int end = (best + 2) * fineN; top5 < end - 1; ++top5) {
                acc += fine[size_t(top5)];
                if (double(acc) >= 0.97 * double(bestN)) break;
            }
            floors.push_back((top5 + 1) * w / fineN);
        }
        std::sort(floors.begin(), floors.end(), std::greater<double>());
        // En derin yer: altta takımın sığacağı kadar alan varsa
        qint64 acc = 0;
        for (int b = 0; b < nb; ++b) {
            acc += cnt[size_t(b)];
            if (double(acc) < 0.5 * need) continue;
            const double low = b * w;
            if (floors.empty() || low < floors.back() - 0.25 * levelStep) floors.push_back(low);
            break;
        }
        return floors;
    };
    auto levelsFrom = [&](std::vector<double> floors) {
        std::sort(floors.begin(), floors.end(), std::greater<double>());
        std::vector<double> lv;
        double from = stockR;
        for (double f : floors) {
            const double to = f + allow + 0.005;
            if (from - to < 0.03) continue;
            const int n = std::max(1, int(std::ceil((from - to) / levelStep - 1e-6)));
            for (int s = 1; s <= n; ++s) lv.push_back(from + (to - from) * s / n);
            from = to;
        }
        return lv;
    };

    // Kapalı bölgeler: her göz tabanına kadar bitirilip diğerine geçilir. Dış: katman katman.
    const bool doInner = region != 2 && nClosed > 0, doOuter = region != 1;
    std::vector<double> floors = doInner ? floorsFor(true) : std::vector<double>{};
    if (doOuter)
        for (double f : floorsFor(false)) floors.push_back(f);
    const std::vector<double> levels = levelsFrom(floors);
    if (levels.empty()) {
        op.warnings << QStringLiteral("Kütük modelden büyük değil: kaldırılacak malzeme yok.");
        op.dirty = false;
        return true;
    }

    // ---- Yol ----
    std::vector<Move> &mv = op.path.moves;
    const double clear = std::max(0.5, op.p.approachDist);
    const double safeR = stockR + std::max(2.0, op.p.safeZ), hopR = std::min(safeR, stockR + clear);
    const double step = std::max(0.02, tool.diameter * std::clamp(op.p.stepOverPct, 2.0, 48.5) / 100.0);  // yarıçaptan büyük adımda halkalar arasında ada kalır
    const double rampTan = std::tan(std::clamp(op.p.rampAngle, 0.2, 45.0) / kDeg);
    const bool straight = op.p.approach == 3 || op.p.centerCutting;
    P2 cur{xLo, in.limited ? in.aBeg : 0.0};
    double curR = safeR;
    auto add = [&](const P2 &p, double r, Move::Type t, float pct = 100.f) {
        Move m;
        m.type = t;
        m.p = QVector3D(float(p.x), float(ctx.aY), float(ctx.aZ + r));
        m.a = p.a;
        m.feedPct = pct;
        mv.push_back(m);
        cur = p;
        curR = r;
    };
    add(cur, safeR, Move::Rapid);
    double narrowPct = 0, narrowR = 0;
    int steep = 0;
    std::vector<int> next, touched;

    struct Level {
        double r = 0, prev = 0;
        std::vector<float> d;      // kesite uzaklık - takım yarıçapı - pay
        std::vector<Zone> zones;
        std::vector<int> roots;
    };
    auto sampleD = [&](const std::vector<float> &d, double x, double aDeg) {
        const double fi = std::clamp((x - g.x0) / g.dx, 0.0, double(g.nX - 1) - 1e-9);
        double fk = std::fmod(aDeg / kDeg / g.dth, double(g.nA));
        if (fk < 0) fk += g.nA;
        const int i = int(fi), k = int(fk) % g.nA, k1 = (k + 1) % g.nA;
        const double ti = fi - i, tk = fk - std::floor(fk);
        return (d[g.at(k, i)] * (1 - ti) + d[g.at(k, i + 1)] * ti) * (1 - tk) + (d[g.at(k1, i)] * (1 - ti) + d[g.at(k1, i + 1)] * ti) * tk;
    };

    // Eksene göre ters eğimli duvar (ör. Z'den dik dalınmış cep): yukarıda içeri taşan duvar alt katmanda da sınırdır.
    // Öyle yüz varsa kesitler yukarıdan aşağı biriktirilir; yoksa katmanın kendi kesiti yeter.
    bool overhang = false;
    for (const Tri &t : tris) {
        if (overhang || t.rMax < levels.back() - allow) continue;
        const QVector3D n = QVector3D::normal(t.v[0], t.v[1], t.v[2]), m = (t.v[0] + t.v[1] + t.v[2]) / 3.f;
        const double rm = std::hypot(double(m.y()), double(m.z()));
        overhang = rm > 1e-6 && (n.y() * m.y() + n.z() * m.z()) / rm < -0.01;
    }
    std::vector<Seg> walls;
    double wallQ = qTop;
    if (overhang) walls = section(tris, qTop, 2 * cell);
    auto buildLevel = [&](double r, double prev, bool inner) {
        Level L;
        L.r = r;
        L.prev = prev;
        double q = r - allow;
        // Yalnız içler: kütük üstten taşıyorsa üst katmanlarda da göz sınırı geçerlidir
        const bool above = q > qTop;
        if (inner && above) q = qTop;
        std::vector<Seg> segs;
        if (overhang) {
            const int n = q < wallQ ? std::max(1, int(std::ceil((wallQ - q) / 0.25))) : 0;
            for (int k = 1; k <= n; ++k) {
                const std::vector<Seg> here = section(tris, wallQ + (q - wallQ) * k / n, 2 * cell);
                walls.insert(walls.end(), here.begin(), here.end());
            }
            wallQ = std::min(wallQ, q);
            segs = walls;
        } else {
            segs = section(tris, q, 2 * cell);
        }
        const std::vector<char> solid = solidAt(q);
        L.d = distanceTo(g, segs, solid, r, grow + 3 * cell);
        for (int k = 0; k < g.nA; ++k) {
            double edgeA = kFar;
            if (in.limited) {
                const double off = wrapDeg(g.th(k) * kDeg - in.aBeg - in.aSpan / 2);
                edgeA = (in.aSpan / 2 - std::abs(off)) / kDeg * r;
            }
            for (int i = 0; i < g.nX; ++i) {
                const size_t s = g.at(k, i);
                float &d = L.d[s];
                d = solid[s] ? -float(d + grow) : float(d - grow);
                // takım merkezi X (ve A) aralığından çıkmaz
                d = std::min(d, float(std::min({g.x(i) - xLo + 1e-4, xHi - g.x(i) + 1e-4, edgeA})));
                if (inner ? !isClosed(s) : (region == 2 && !above && isClosed(s))) d = std::min(d, -float(cell));
            }
        }
        if (stockMin < r - 1e-3) {  // köşeli kütük: bu katmanda boşta kalan açılar
            for (int k = 0; k < g.nA; ++k) {
                const double half = std::asin(std::min(1.0, toolR / std::max(toolR, r))) * kDeg;
                bool any = false;
                for (int j = -4; j <= 4 && !any; ++j) any = in.stockR(g.th(k) * kDeg + half * j / 4.0) > r + 1e-3;
                if (!any)
                    for (int i = 0; i < g.nX; ++i) L.d[g.at(k, i)] = std::min(L.d[g.at(k, i)], -float(cell));
            }
        }
        // Halkalar: dıştan içe eş uzaklık eğrileri; her bölge bir üst bölgenin içindedir
        float dMax = 0;
        std::vector<int> active, before;  // etkin noktalar: her halkada azalır
        for (size_t s = 0; s < g.size(); ++s)
            if (L.d[s] > 0) {
                active.push_back(int(s));
                dMax = std::max(dMax, L.d[s]);
            }
        std::vector<int> label(g.size(), -1), prevLabel(g.size(), -1);
        const WallSnap wall(segs, r, grow, cell);
        int base = 0, prevBase = 0;
        for (int j = 0; j * step < dMax; ++j) {
            const double iso = j * step;
            active.erase(std::remove_if(active.begin(), active.end(), [&](int s) { return L.d[size_t(s)] <= iso; }), active.end());
            const int n = components(g, active, [&](size_t s) { return L.d[s] > iso; }, label);
            if (n == 0) break;
            base = int(L.zones.size());
            L.zones.resize(size_t(base + n));
            for (int s : active) {
                Zone &z = L.zones[size_t(base + label[size_t(s)])];
                if (L.d[size_t(s)] > z.depth) z.depth = L.d[size_t(s)], z.node = s;
            }
            const double isoOut = iso - step;  // bir dıştaki halka
            for (int c = 0; c < n; ++c) {
                Zone &z = L.zones[size_t(base + c)];
                z.level = j;
                z.covered = j > 0 && z.depth - isoOut <= 0.998 * toolR;
                if (j == 0) L.roots.push_back(base + c);
                else {
                    z.parent = prevBase + prevLabel[size_t(z.node)];
                    L.zones[size_t(z.parent)].kids.push_back(base + c);
                }
            }
            for (Loop &l : contours(g, active, [&](size_t s) { return double(L.d[s]) - iso; }, label, r, (j == 0 ? 0.002 : 0.005) * quality, next, touched, j == 0 ? &wall : nullptr))
                if (l.label >= 0 && !L.zones[size_t(base + l.label)].covered)
                    L.zones[size_t(base + l.label)].loops.push_back(std::move(l));
            // Nokta kadar göbek: ayrıca dalınmaz, dıştaki halka yanından geçerken uğrar
            if (j > 0)
                for (int c = 0; c < n; ++c) {
                    Zone &z = L.zones[size_t(base + c)];
                    double len = 0;
                    for (const Loop &l : z.loops) len += l.length;
                    if (z.covered || z.depth - iso > step || len > 0.5 * tool.diameter) continue;
                    z.covered = true;
                    for (const Loop &l : z.loops) detour(L.zones[size_t(z.parent)].loops, l, r);
                    z.loops.clear();
                }
            // label bir sonraki halka için boşaltılır
            for (int s : before) prevLabel[size_t(s)] = -1;
            before = active;
            std::swap(label, prevLabel);
            prevBase = base;
        }
        return L;
    };

    // Halkaya girilecek nokta: bulunulan yere en yakın köşe
    auto nearest = [&](const Loop &l, double rad, double &best) {
        int at = 0;
        best = 1e30;
        for (size_t q = 0; q < l.pts.size(); ++q) {
            const double d = std::hypot(l.pts[q].x - cur.x, wrapDeg(l.pts[q].a - cur.a) / kDeg * rad);
            if (d < best) best = d, at = int(q);
        }
        return at;
    };

    auto cutLoop = [&](const Level &L, const Loop &src, double iso) {
        Loop l = src;
        if (!op.p.climb) {
            std::reverse(l.pts.begin(), l.pts.end());
            l.wind = -l.wind;
        }
        const size_t n = l.pts.size();
        double d = 0;
        const int s0 = nearest(l, L.r, d);
        // başlangıçtan bir tur: pts[n] = başlangıç + dolanma
        std::vector<P2> p(n + 1);
        for (size_t q = 0; q <= n; ++q) {
            const size_t w = size_t(s0) + q;
            p[q] = l.pts[w % n];
            p[q].a += 360.0 * l.wind * double(w / n);
        }
        // Kalkmadan geçiş: arada duvar yoksa. Boşaltılmış alanda uzun, dolu malzemede yalnız bir yan paso kadar
        const double shift = 360.0 * std::round((cur.a - p[0].a) / 360.0);
        bool stay = curR <= L.r + 1e-6 && curR >= L.r - 1e-6;
        if (stay) {
            const double da = p[0].a + shift - cur.a;
            const int ns = std::max(1, int(std::ceil(d / (0.5 * cell))));
            double low = 1e30;
            for (int q = 0; q <= ns; ++q) low = std::min(low, sampleD(L.d, cur.x + (p[0].x - cur.x) * q / ns, cur.a + da * q / ns));
            const double lim = low > iso - 0.02 ? 8 * tool.diameter : 1.6 * step + 0.05;
            stay = low > -0.02 && d <= lim;
        }
        if (stay) {
            for (P2 &q : p) q.a += shift;
            if (d > 1e-6) add(p[0], L.r, Move::Feed);
        } else {
            // A kesintisiz: bulunulan tura en yakın açı, geri tur atılmaz (değer 999'u geçebilir; Edgecam çıktısı da böyle)
            for (P2 &q : p) q.a += shift;
            if (curR < hopR - 1e-6) add(cur, hopR, Move::Rapid);
            add(p[0], curR >= safeR - 1e-6 && mv.size() == 1 ? safeR : hopR, Move::Rapid);
            const double land = std::min(hopR, L.prev + clear), h = L.prev - L.r;
            if (land < curR - 1e-6) add(p[0], land, Move::Rapid);
            if (straight || h <= op.p.maxPlunge + 1e-6 || l.length < 0.2 * tool.diameter) {
                if (!straight && h > op.p.maxPlunge + 1e-6) ++steep;
                add(p[0], L.r, Move::Plunge);
            } else {
                // Halka boyunca rampa: malzeme üstüne kadar dalma ilerlemesi, sonra açıyla inerek; halka sonra baştan sona kesilir
                const double top0 = std::min(land, L.prev + 0.2);
                if (top0 < curR - 1e-6) add(p[0], top0, Move::Plunge);
                const double slope = std::max(rampTan, (top0 - L.r) / (12.0 * l.length));  // en fazla 12 tur
                double r = top0;
                size_t q = 0;
                int turn = 0;
                const float pct = float(std::clamp(op.p.approachFeedPct, 5.0, 300.0));
                const double turnA = p[n].a - p[0].a;
                while (r > L.r + 1e-9) {
                    P2 b = p[q + 1];
                    b.a += turnA * turn;
                    const double len = dist(cur, b, L.r), dr = len * slope;
                    if (r - dr <= L.r) {
                        const double t = dr > 1e-12 ? (r - L.r) / dr : 1.0;
                        const P2 m{cur.x + (b.x - cur.x) * t, cur.a + (b.a - cur.a) * t};
                        add(m, L.r, Move::Feed, pct);
                        // kalan tur bu noktadan başlar
                        std::vector<P2> w{m};
                        for (size_t z = 1; z <= n; ++z) {
                            const size_t idx = q + z;
                            P2 c = p[idx % n];
                            c.a += turnA * (turn + int(idx / n));
                            w.push_back(c);
                        }
                        w.push_back({m.x, m.a + turnA});
                        p = std::move(w);
                        break;
                    }
                    r -= dr;
                    add(b, r, Move::Feed, pct);
                    if (++q == n) q = 0, ++turn;
                }
            }
        }
        for (size_t q = 1; q < p.size(); ++q)
            if (dist(cur, p[q], L.r) > 1e-6) add(p[q], L.r, Move::Feed);
    };

    std::function<void(const Level &, int)> cutZone = [&](const Level &L, int id) {
        const Zone &z = L.zones[size_t(id)];
        // önce en içteki halkalar, duvar dibi en son
        std::vector<int> left;
        for (int k : z.kids)
            if (!L.zones[size_t(k)].covered) left.push_back(k);
        while (!left.empty()) {
            size_t pick = 0;
            double best = 1e30;
            for (size_t q = 0; q < left.size(); ++q) {
                const int nd = L.zones[size_t(left[q])].node;
                const double d = std::hypot(g.x(nd % g.nX) - cur.x, wrapDeg(g.th(nd / g.nX) * kDeg - cur.a) / kDeg * L.r);
                if (d < best) best = d, pick = q;
            }
            const int k = left[pick];
            left.erase(left.begin() + std::ptrdiff_t(pick));
            cutZone(L, k);
        }
        std::vector<size_t> todo;
        for (size_t q = 0; q < z.loops.size(); ++q)
            if (z.loops[q].length > 0.05) todo.push_back(q);
        while (!todo.empty()) {
            size_t pick = 0;
            double best = 1e30;
            for (size_t q = 0; q < todo.size(); ++q) {
                double d = 0;
                nearest(z.loops[todo[q]], L.r, d);
                if (d < best) best = d, pick = q;
            }
            const size_t k = todo[pick];
            todo.erase(todo.begin() + std::ptrdiff_t(pick));
            cutLoop(L, z.loops[k], z.level * step);
        }
    };

    const double work = double(levels.size());
    double done = 0;
    auto narrowCheck = [&](const Level &L, bool inner) {
        // Takımın giremediği dar yer: boş alanda, takım merkezinin gidebildiği yerlere takım yarıçapından uzak noktalar
        size_t open = 0, missed = 0;
        const double cover = toolR + allow + 1.5 * cell;
        const int ri = int(std::ceil(cover / g.dx)), rk = int(std::ceil(cover / (L.r * g.dth)));
        for (int k = 0; k < g.nA; ++k)
            for (int i = 1; i + 1 < g.nX; ++i) {
                const size_t s = g.at(k, i);
                if (surf[s] < 0 || surf[s] > L.r - allow || !inRange(k) || !(belongs(s, inner) || (region == 0 && isClosed(s)))) continue;
                ++open;
                if (L.d[s] > -toolR * 0.5) continue;  // kenara yakın: pay payı
                bool hit = false;
                for (int dk = -rk; dk <= rk && !hit; ++dk)
                    for (int di = -ri; di <= ri && !hit; ++di) {
                        const int ii = i + di;
                        if (ii < 0 || ii >= g.nX) continue;
                        if (std::hypot(di * g.dx, dk * g.dth * L.r) <= cover && L.d[g.at(g.wrapK(k + dk), ii)] >= 0) hit = true;
                    }
                if (!hit) ++missed;
            }
        if (open) {
            const double pct = 100.0 * double(missed) / double(open);
            if (pct > narrowPct) narrowPct = pct, narrowR = L.r;
        }
    };
    auto runLevels = [&](const std::vector<double> &lv, bool inner) {
        std::vector<Level> all;
        double prev = stockR;
        for (double r : lv) {
            all.push_back(buildLevel(r, prev, inner));
            prev = r;
            if (r == lv.back()) narrowCheck(all.back(), inner);
            done += 1;
            if (cancelled(0.1 + 0.85 * std::min(1.0, done / work))) return false;
            if (!inner) {  // dış: katman hemen kesilir, bellek boşalır
                std::vector<int> left = all.back().roots;
                while (!left.empty()) {
                    size_t pick = 0;
                    double best = 1e30;
                    for (size_t q = 0; q < left.size(); ++q) {
                        const int nd = all.back().zones[size_t(left[q])].node;
                        const double d = std::hypot(g.x(nd % g.nX) - cur.x, wrapDeg(g.th(nd / g.nX) * kDeg - cur.a) / kDeg * r);
                        if (d < best) best = d, pick = q;
                    }
                    const int id = left[pick];
                    left.erase(left.begin() + std::ptrdiff_t(pick));
                    cutZone(all.back(), id);
                }
                all.clear();
            }
        }
        if (!inner) return true;
        // iç: bölge numarasına göre topla, en yakın sırayla her gözü bitir
        std::vector<std::vector<std::pair<int, int>>> byRaw(closed.size());
        for (int q = 0; q < int(all.size()); ++q)
            for (int id : all[size_t(q)].roots) {
                const int l = raw[size_t(all[size_t(q)].zones[size_t(id)].node)];
                if (l >= 0) byRaw[size_t(l)].push_back({q, id});
            }
        std::vector<int> left;
        for (int l = 0; l < int(byRaw.size()); ++l)
            if (!byRaw[size_t(l)].empty()) left.push_back(l);
        while (!left.empty()) {
            size_t pick = 0;
            double best = 1e30;
            for (size_t q = 0; q < left.size(); ++q) {
                const auto &[lvIdx, id] = byRaw[size_t(left[q])].front();
                const int nd = all[size_t(lvIdx)].zones[size_t(id)].node;
                const double d = std::hypot(g.x(nd % g.nX) - cur.x, wrapDeg(g.th(nd / g.nX) * kDeg - cur.a) / kDeg * stockR);
                if (d < best) best = d, pick = q;
            }
            for (const auto &[lvIdx, id] : byRaw[size_t(left[pick])]) cutZone(all[size_t(lvIdx)], id);
            left.erase(left.begin() + std::ptrdiff_t(pick));
        }
        return true;
    };
    // Hepsi: içler ve dış aynı katmanlarda tek seferde; ayrı seçildiyse yalnız o bölge
    if (!runLevels(levels, region == 1)) return false;
    if (mv.size() < 2) {
        op.path = Toolpath{};
        op.warnings << (stockR <= top + allow && nClosed == 0 ? QStringLiteral("Silindir yüzeyinde boşaltılacak bölge bulunamadı.")
                                                               : QStringLiteral("Takım hiçbir bölgeye girmiyor: daha küçük takım seçin ya da payı azaltın."));
        op.dirty = true;
        return false;
    }
    add(cur, safeR, Move::Rapid);
    op.path.aY = float(ctx.aY);
    op.path.aZ = float(ctx.aZ);
    if (narrowPct > 2.0)
        op.warnings << QStringLiteral("Takım dar yerlere giremedi: R%1 katmanında alanın %%2'si işlenmedi. O yerler için daha küçük takımla bir işlem daha ekleyin.")
                           .arg(narrowR, 0, 'f', 2)
                           .arg(narrowPct, 0, 'f', 0);
    if (steep)
        op.warnings << QStringLiteral("%1 yerde rampaya yer yok, takım dik dalıyor: merkezden kesen takım kullanın ya da paso derinliğini azaltın.").arg(steep);
    if (stockMin < stockR - 0.05)
        op.warnings << QStringLiteral("Kütük yuvarlak değil: önce Döner kaba (X boyunca zikzak) ile yuvarlatın ya da yuvarlak kütük çapını girin.");
    if (stockR - levels.back() > tool.fluteLength && tool.fluteLength > 0)
        op.warnings << QStringLiteral("Derinlik takımın kesme boyundan (%1 mm) fazla.").arg(tool.fluteLength, 0, 'f', 1);
    if (op.p.stepOverPct > 50.0) op.warnings << QStringLiteral("Yan paso %50 ile sınırlandı: daha fazlası halkalar arasında ada bırakır.");
    const char *names[3] = {"hepsi", "yalniz icler", "yalniz dis"};
    op.path.notes.prepend(QStringLiteral("4. eksen doner cep: %1, %2 kapali bolge, %3 katman").arg(QString::fromLatin1(names[region])).arg(nClosed).arg(levels.size()));
    op.dirty = false;
    return true;
}

}  // namespace rotpocket
