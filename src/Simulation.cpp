#include "Simulation.h"
#include "Parallel.h"
#include "StockBody.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <thread>
#include <limits>
#include <map>
#include <cmath>

namespace {

struct ToolShape {
    double R = 5, rc = 0, flat = 5;
    double shankR = 5, flute = 20, stickout = 40, holderR = 25;
    // Takım ucunun bu yarıçapta ne kadar yukarıda olduğu
    // T kanal / lolipop / kırlangıç: kesen kısmın boyu. Bunun üstünde kalan malzeme (çıkıntı) yalnız boyunla kesilir
    double cap = -1, neckR = 0;
    bool lolli = false;
    double top(double rho) const { return lolli ? R + std::sqrt(std::max(0.0, R * R - rho * rho)) : cap; }
    bool passes(double rho, double h, double tipZ) const { return cap > 0 && rho > neckR && h > tipZ + top(rho) + 0.05; }
    double vTipR = -1, vCot = 0;  // Gravür (V uç), matkap, pah: vTipR >= 0 ise koni profili
    double tip = 0;               // matkap: koni ucun boyu
    double up(double rho) const {
        if (vTipR >= 0) return rho <= vTipR ? 0.0 : (rho - vTipR) * vCot;
        if (rho <= flat || rc <= 0) return 0;
        const double u = rho - flat;
        return rc - std::sqrt(std::max(0.0, rc * rc - u * u));
    }
};

ToolShape shapeOf(const Tool &t) {
    ToolShape s;
    s.R = t.diameter / 2.0;
    s.rc = t.type == ToolType::BallEndMill ? s.R : std::min(t.cornerRadius, s.R);
    s.flat = s.R - s.rc;
    if (t.type == ToolType::Engraver) {
        s.vTipR = std::clamp(t.smallDiameter / 2.0, 0.0, s.R);
        s.vCot = 1.0 / std::tan(std::clamp(t.pointAngle, 5.0, 175.0) / 2.0 * 3.14159265358979323846 / 180.0);
    }
    // Matkap, punta, havşa ve pah takımının ucu konidir: düz uç sayılırsa her punta ve pah "dalma" görünür
    if (const bool drill = t.type == ToolType::Drill; drill || t.type == ToolType::CenterDrill || t.type == ToolType::Countersink || t.type == ToolType::Chamfer) {
        // punta matkabında küçük çap öndeki pilottur, koniyi genişletmez
        s.vTipR = drill || t.type == ToolType::CenterDrill ? 0.0 : std::clamp(t.smallDiameter / 2.0, 0.0, s.R);
        s.vCot = 1.0 / std::tan(std::clamp(t.pointAngle, 30.0, 179.0) / 2.0 * 3.14159265358979323846 / 180.0);
        if (drill) s.tip = s.R * s.vCot;
    }
    s.shankR = t.shankDiameter / 2.0;
    s.flute = t.fluteLength;
    if (t.type == ToolType::TSlot || t.type == ToolType::Lollipop || t.type == ToolType::Dovetail) {
        s.neckR = std::min(s.R, t.smallDiameter > 0.05 ? t.smallDiameter / 2.0 : s.shankR);
        if (t.type == ToolType::Lollipop) s.rc = s.R, s.flat = 0, s.lolli = true;
        s.cap = t.type == ToolType::Lollipop ? s.R + std::sqrt(std::max(0.0, s.R * s.R - s.neckR * s.neckR)) : std::max(0.2, t.fluteLength);
        s.shankR = s.neckR;
        s.flute = s.cap;
    }
    s.stickout = t.stickout;
    s.holderR = t.holder.noseDiameter / 2.0;
    return s;
}

// Çıkıntı altında boşaltılan aralıklar (T kanal, lolipop, kırlangıç): hücrenin üstünde malzeme kalır, altında boşluk açılır
struct Span {
    float lo, hi;
};
using Voids = std::vector<std::vector<Span>>;  // hücre başına, aşağıdan yukarı; alttan kesen takım yoksa boş

bool undercuts(const Tool &t) { return t.type == ToolType::TSlot || t.type == ToolType::Lollipop || t.type == ToolType::Dovetail; }

// Yüzey bir boşluğun içine indiyse boşluk açılır: yüzey tabanına iner
void openSpans(std::vector<Span> &v, float &h) {
    while (!v.empty() && v.back().hi >= h - 0.02f) {
        h = std::min(h, v.back().lo);
        v.pop_back();
    }
}

void addSpan(std::vector<Span> &v, float &h, float lo, float hi) {
    if (hi <= lo) return;
    std::vector<Span> out;
    for (const Span &q : v) {
        if (q.hi < lo - 0.01f || q.lo > hi + 0.01f) {
            out.push_back(q);
            continue;
        }
        lo = std::min(lo, q.lo);
        hi = std::max(hi, q.hi);
    }
    out.push_back({lo, hi});
    std::sort(out.begin(), out.end(), [](const Span &a, const Span &b) { return a.lo < b.lo; });
    v = std::move(out);
    openSpans(v, h);
}

// Tek hareketin malzeme kaldırması ve sap / tutucu denetimi (simülasyon ve oynatma ortak)
struct Cutter {
    HeightMap &st;
    float topZ;
    Voids *voids = nullptr;
    // Takım bu hücreye değiyor: üstünden mi alttan mı kestiği. true: yüzey indi
    bool cut(const ToolShape &ts, size_t cell, float &h, double rho, float zc, double tipZ, double tipHi) {
        if (ts.passes(rho, h, tipHi)) {
            if (voids && !voids->empty()) addSpan((*voids)[cell], h, std::max(zc, float(st.floorZ)), float(tipHi + ts.top(rho)));
            return false;
        }
        h = zc;
        if (voids && !voids->empty()) openSpans((*voids)[cell], h);
        return true;
    }
    struct Hits {
        bool rapid = false;
        int shank = -1, holder = -1;  // sap / tutucunun ilk değdiği ara adım (-1: değmedi)
        bool any() const { return rapid || shank >= 0 || holder >= 0; }
        // Başka satır bandının aynı harekette bulduklarıyla birleştir
        void merge(const Hits &o) {
            rapid = rapid || o.rapid;
            if (o.shank >= 0) shank = shank < 0 ? o.shank : std::min(shank, o.shank);
            if (o.holder >= 0) holder = holder < 0 ? o.holder : std::min(holder, o.holder);
        }
        // Bildirilecek yer: son bulunan çarpma, yoksa hareketin sonu
        QVector3D at(const QVector3D &a, const QVector3D &b) const {
            const int s = std::max(shank, holder);
            if (s < 0) return b;
            const int n = std::max(1, static_cast<int>(std::ceil(double((b - a).length()) / 1.0)));
            return a + (b - a) * (float(s) / n);
        }
    };
    // Yalnız rowFrom..rowTo satırları kesilir ve denetlenir. Bir satırın sonucu diğer satırlara bağlı değildir: bantlar
    // aynı anda, her biri bütün hareketleri sırayla işleyerek kesilebilir; sonuç tek parça kesmeyle aynıdır.
    Hits move(const ToolShape &ts, const QVector3D &a, const QVector3D &b, bool rapid, int rowFrom, int rowTo) {
        Hits hit;
        const double res = st.res;
        if (std::min(a.z(), b.z()) >= topZ) return hit;
        const int rr = static_cast<int>(std::ceil(ts.R / res));
        const double R2 = ts.R * ts.R;
        auto cellOf = [&](double x, double y, int &i, int &j) {
            i = static_cast<int>(std::lround((x - st.x0) / res));
            j = static_cast<int>(std::lround((y - st.y0) / res));
        };
        bool rapidHit = false;
        if (std::abs(b.z() - a.z()) < 1e-4f) {
            const double ax = a.x(), ay = a.y(), dx = b.x() - ax, dy = b.y() - ay;
            const double len2 = dx * dx + dy * dy;
            const float z0 = a.z();
            int i0, j0, i1, j1;
            cellOf(std::min(a.x(), b.x()) - ts.R, std::min(a.y(), b.y()) - ts.R, i0, j0);
            cellOf(std::max(a.x(), b.x()) + ts.R, std::max(a.y(), b.y()) + ts.R, i1, j1);
            i0 = std::max(i0 - 1, 0);
            j0 = std::max(j0 - 1, rowFrom);
            i1 = std::min(i1 + 1, st.nx - 1);
            j1 = std::min(j1 + 1, rowTo);
            for (int j = j0; j <= j1; ++j) {
                const double py = st.yAt(j) - ay;
                float *row = &st.z[static_cast<size_t>(j) * st.nx];
                for (int i = i0; i <= i1; ++i) {
                    if (row[i] <= z0 + 1e-4f) continue;
                    const double px = st.xAt(i) - ax;
                    double t = len2 > 1e-12 ? (px * dx + py * dy) / len2 : 0.0;
                    t = std::clamp(t, 0.0, 1.0);
                    const double ex = px - t * dx, ey = py - t * dy;
                    const double d2 = ex * ex + ey * ey;
                    if (d2 > R2) continue;
                    const float zc = static_cast<float>(z0 + ts.up(std::sqrt(d2)));
                    float &h = row[i];
                    if (h > zc + 1e-4f) {
                        const bool deep = h > zc + 0.02f;
                        if (cut(ts, static_cast<size_t>(j) * st.nx + i, h, std::sqrt(d2), zc, z0, z0) && rapid && deep) rapidHit = true;
                    }
                }
            }
        } else {
            const double L = (b - a).length();
            const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
            for (int s2 = 0; s2 <= n; ++s2) {
                const QVector3D p = a + (b - a) * (float(s2) / n);
                if (p.z() >= topZ) continue;
                int ci, cj;
                cellOf(p.x(), p.y(), ci, cj);
                const float pz = p.z();
                const double px = p.x(), py = p.y();
                const int i0 = std::max(ci - rr, 0), i1 = std::min(ci + rr, st.nx - 1);
                const int j0 = std::max(cj - rr, rowFrom), j1 = std::min(cj + rr, rowTo);
                for (int j = j0; j <= j1; ++j) {
                    const double ey = st.yAt(j) - py;
                    float *row = &st.z[static_cast<size_t>(j) * st.nx];
                    for (int i = i0; i <= i1; ++i) {
                        float &h = row[i];
                        if (h <= pz + 1e-4f) continue;
                        const double ex = st.xAt(i) - px;
                        const double d2 = ex * ex + ey * ey;
                        if (d2 > R2) continue;
                        const float zc = static_cast<float>(pz + ts.up(std::sqrt(d2)));
                        if (h > zc + 1e-4f) {
                            const bool deep = h > zc + 0.02f;
                            if (cut(ts, static_cast<size_t>(j) * st.nx + i, h, std::sqrt(d2), zc, pz, pz) && rapid && deep) rapidHit = true;
                        }
                    }
                }
            }
        }
        hit.rapid = rapidHit;
        // Sap ve tutucu kontrolü: hareket boyunca yaklaşık 1 mm aralıkla
        if (!rapid && (std::min(a.z(), b.z()) + ts.flute < topZ)) {
            const int hstep = std::max(1, static_cast<int>(std::lround(1.0 / res)));
            const int hr = static_cast<int>(std::ceil(std::max(ts.holderR, ts.shankR) / res));
            const double L = (b - a).length();
            const int n = std::max(1, static_cast<int>(std::ceil(L / 1.0)));
            for (int s2 = 0; s2 <= n && (hit.shank < 0 || hit.holder < 0); ++s2) {
                const QVector3D p = a + (b - a) * (float(s2) / n);
                const double shankBottom = p.z() + ts.flute, holderBottom = p.z() + ts.stickout;
                int ci, cj;
                cellOf(p.x(), p.y(), ci, cj);
                const bool checkShank = hit.shank < 0 && shankBottom + 0.05 < topZ;
                const bool checkHolder = hit.holder < 0 && holderBottom + 0.05 < topZ;
                if (!checkShank && !checkHolder) continue;
                bool sh = false, ho = false;
                for (int dj = -hr; dj <= hr; dj += hstep) {
                    const int j = cj + dj;
                    if (j < rowFrom || j > rowTo) continue;
                    for (int di = -hr; di <= hr; di += hstep) {
                        const int i = ci + di;
                        if (!st.inside(i, j)) continue;
                        const double h = st.at(i, j);
                        if (h <= shankBottom + 0.05 && h <= holderBottom + 0.05) continue;
                        const double rho = std::hypot(st.xAt(i) - p.x(), st.yAt(j) - p.y());
                        if (checkShank && rho <= ts.shankR && h > shankBottom + 0.05) sh = true;
                        if (checkHolder && rho <= ts.holderR && h > holderBottom + 0.05) ho = true;
                    }
                }
                if (sh) hit.shank = s2;
                if (ho) hit.holder = s2;
            }
        }
        return hit;
    }

    // Hassas bölge: hareketin süpürdüğü en alçak nokta her hücrede doğrudan hesaplanır (adımlama izi yok). j0..j1 satırları
    void moveExact(const ToolShape &ts, const QVector3D &a, const QVector3D &b, int rowFrom, int rowTo) {
        const double zLow = std::min(a.z(), b.z()), zHigh = std::max(a.z(), b.z());
        if (zLow >= topZ) return;
        const double res = st.res, R2 = ts.R * ts.R;
        const int i0 = std::max(0, int(std::floor((std::min(a.x(), b.x()) - ts.R - st.x0) / res))), i1 = std::min(st.nx - 1, int(std::ceil((std::max(a.x(), b.x()) + ts.R - st.x0) / res)));
        const int j0 = std::max(rowFrom, int(std::floor((std::min(a.y(), b.y()) - ts.R - st.y0) / res))), j1 = std::min(rowTo, int(std::ceil((std::max(a.y(), b.y()) + ts.R - st.y0) / res)));
        const double dx = double(b.x()) - a.x(), dy = double(b.y()) - a.y(), dz = double(b.z()) - a.z(), A = dx * dx + dy * dy;
        for (int j = j0; j <= j1; ++j) {
            const double py = st.yAt(j) - a.y();
            for (int i = i0; i <= i1; ++i) {
                const size_t cell = size_t(j) * size_t(st.nx) + size_t(i);
                float &h = st.z[cell];
                if (h <= zLow + 1e-5) continue;
                const double px = st.xAt(i) - a.x(), B = px * dx + py * dy, C = px * px + py * py;
                const double tm = A > 1e-12 ? std::clamp(B / A, 0.0, 1.0) : 0.0;
                auto dist2 = [&](double t) { return std::max(0.0, A * t * t - 2 * B * t + C); };
                const double near2 = dist2(tm);
                if (near2 > R2) continue;
                double rho = std::sqrt(near2), tip = zLow, low = zLow + ts.up(rho);
                if (h <= low + 1e-5) continue;
                if (A > 1e-12 && std::abs(dz) > 1e-6) {
                    // Yükseklik t'ye göre dışbükey: takımın hücreye değdiği aralıkta altın oran araması
                    const double q = std::sqrt(std::max(0.0, B * B - A * (C - R2)));
                    double t0 = std::clamp((B - q) / A, 0.0, 1.0), t1 = std::clamp((B + q) / A, 0.0, 1.0);
                    auto f = [&](double t) { return a.z() + dz * t + ts.up(std::sqrt(std::min(R2, dist2(t)))); };
                    constexpr double g = 0.6180339887498949;
                    const double e0 = f(t0), e1 = f(t1), s0 = t0, s1 = t1;
                    double u = t1 - g * (t1 - t0), v = t0 + g * (t1 - t0), fu = f(u), fv = f(v);
                    for (int k = 0; k < 22; ++k) {
                        if (fu < fv) {
                            t1 = v, v = u, fv = fu;
                            u = t1 - g * (t1 - t0), fu = f(u);
                        } else {
                            t0 = u, u = v, fu = fv;
                            v = t0 + g * (t1 - t0), fv = f(v);
                        }
                    }
                    double t = fu < fv ? u : v;
                    low = std::min(fu, fv);
                    if (e0 <= low) low = e0, t = s0;
                    if (e1 <= low) low = e1, t = s1;
                    rho = std::sqrt(std::min(R2, dist2(t)));
                    tip = a.z() + dz * t;
                }
                if (h > low + 1e-5) cut(ts, cell, h, rho, float(low), tip, A > 1e-12 ? tip : zHigh);
            }
        }
    }
};

// Ham parça ağı (üst yüzey + yan duvarlar). colOf: blok rengi (sapma verilmişse en kötü sapma)
Mesh stockMesh(const HeightMap &st, const std::vector<float> *dev, const std::function<QVector3D(float)> &colOf, double maxCells, const Voids *voids = nullptr) {
    const int step = std::max(1, static_cast<int>(std::ceil(std::sqrt(double(st.nx) * st.ny / maxCells))));
    std::vector<int> gi, gj;
    for (int i = 0; i < st.nx - 1; i += step) gi.push_back(i);
    gi.push_back(st.nx - 1);
    for (int j = 0; j < st.ny - 1; j += step) gj.push_back(j);
    gj.push_back(st.ny - 1);
    Mesh m;
    m.name = QStringLiteral("simulasyon");
    const size_t cells = (gi.size() - 1) * (gj.size() - 1);
    m.triangles.reserve(cells * 2 + 4 * (gi.size() + gj.size()));
    m.colors.reserve(m.triangles.capacity());
    auto blockDev = [&](int i0, int i1, int j0, int j1) {
        float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
        for (int j = j0; j < std::max(j1, j0 + 1); ++j)
            for (int i = i0; i < std::max(i1, i0 + 1); ++i) {
                const float d = (*dev)[static_cast<size_t>(j) * st.nx + i];
                lo = std::min(lo, d);
                hi = std::max(hi, d);
            }
        return lo < -0.03f ? lo : hi;
    };
    auto P = [&](int i, int j) { return QVector3D(float(st.xAt(i)), float(st.yAt(j)), st.at(i, j)); };
    const float fz = static_cast<float>(st.floorZ) + 1e-4f;
    // Alttan kesilen yerler: çıkıntının altı, boşluğun tabanı ve ağzı ayrı yüzeyler olarak çizilir
    const bool hollow = voids && !voids->empty();
    const QVector3D cutCol(0.80f, 0.86f, 0.93f);
    auto spansAt = [&](int i, int j) -> const std::vector<Span> & { return (*voids)[size_t(j) * size_t(st.nx) + size_t(i)]; };
    auto facet = [&](const QVector3D &a, const QVector3D &b, const QVector3D &d, const QVector3D &c) {
        if (a.z() <= fz && b.z() <= fz && d.z() <= fz) return;
        m.triangles.push_back({{a, b, d}, {}});
        m.colors.push_back(c);
    };
    // p-q kenarında z0..z1 dik yüz; yön: yüzün baktığı taraf
    auto wall = [&](const QVector3D &p, const QVector3D &q, float p0, float p1, float q0, float q1, const QVector3D &toward) {
        if (p1 - p0 < 1e-4f && q1 - q0 < 1e-4f) return;
        QVector3D a(p.x(), p.y(), p0), b(q.x(), q.y(), q0), c(q.x(), q.y(), q1), d(p.x(), p.y(), p1);
        const QVector3D n = QVector3D::crossProduct(QVector3D(q.x() - p.x(), q.y() - p.y(), 0), QVector3D(0, 0, 1));
        if (QVector3D::dotProduct(n, toward - p) < 0) std::swap(a, b), std::swap(c, d);
        facet(a, b, c, cutCol);
        facet(a, c, d, cutCol);
    };
    auto hollowBlock = [&](const std::array<std::pair<int, int>, 4> &c, const QVector3D &col) {
        std::array<QVector3D, 4> p;
        std::vector<int> in, out;
        size_t K = 100;
        for (int k = 0; k < 4; ++k) {
            p[size_t(k)] = QVector3D(float(st.xAt(c[size_t(k)].first)), float(st.yAt(c[size_t(k)].second)), st.at(c[size_t(k)].first, c[size_t(k)].second));
            const size_t n = spansAt(c[size_t(k)].first, c[size_t(k)].second).size();
            (n ? in : out).push_back(k);
            if (n) K = std::min(K, n);
        }
        if (in.empty()) return false;
        auto span = [&](int k, size_t s) { return spansAt(c[size_t(k)].first, c[size_t(k)].second)[s]; };
        auto at = [&](int k, float z) { return QVector3D(p[size_t(k)].x(), p[size_t(k)].y(), z); };
        auto face = [&](const std::vector<int> &ks, const std::function<float(int)> &z, bool up, const QVector3D &color) {
            for (size_t q = 1; q + 1 < ks.size(); ++q) {
                const QVector3D a = at(ks[0], z(ks[0])), b = at(ks[q], z(ks[q])), d = at(ks[q + 1], z(ks[q + 1]));
                up ? facet(a, b, d, color) : facet(a, d, b, color);
            }
        };
        const std::vector<int> all{0, 1, 2, 3};
        int open = 0;
        for (int k : out) {
            float hi = 0;
            for (int v : in) hi = std::max(hi, span(v, K - 1).hi);
            open += p[size_t(k)].z() < hi;
        }
        // Boşluklu köşelerin sınır kenarı (komşusu boşluksuz)
        int e0 = -1, e1 = -1;
        if (in.size() == 2 && (in[1] - in[0]) != 2) e0 = in[0], e1 = in[1];
        if (in.size() == 3) e0 = (out[0] + 1) % 4, e1 = (out[0] + 3) % 4;
        auto height = [&](int k) { return p[size_t(k)].z(); };
        if (out.empty() || (open == 0)) {  // tümü boş ya da boşluk malzemenin içinde bitiyor
            face(all, height, true, col);
            for (size_t s = 0; s < K; ++s) {
                face(in, [&](int k) { return span(k, s).hi; }, false, cutCol);
                face(in, [&](int k) { return span(k, s).lo; }, true, cutCol);
                if (!out.empty() && e0 >= 0) {
                    const QVector3D inside = p[size_t(e0)] + p[size_t(e1)] - p[size_t(out[0])];
                    wall(p[size_t(e0)], p[size_t(e1)], span(e0, s).lo, span(e0, s).hi, span(e1, s).lo, span(e1, s).hi, inside);
                }
            }
            return true;
        }
        if (open < int(out.size())) {  // boşluğun köşesi: tek hücrelik geçiş
            face(all, height, true, col);
            return true;
        }
        // Boşluğun ağzı: taban kanalın dibine bağlanır, üstte kalan çıkıntı dik yüzle biter
        face(all, [&](int k) { return std::find(in.begin(), in.end(), k) != in.end() ? span(k, 0).lo : p[size_t(k)].z(); }, true, cutCol);
        for (size_t s = 0; s < K; ++s) {
            auto top = [&](int k) { return s + 1 < K ? span(k, s + 1).lo : p[size_t(k)].z(); };
            face(in, [&](int k) { return span(k, s).hi; }, false, cutCol);
            face(in, top, true, s + 1 < K ? cutCol : col);
            if (e0 >= 0) wall(p[size_t(e0)], p[size_t(e1)], span(e0, s).hi, top(e0), span(e1, s).hi, top(e1), p[size_t(out[0])]);
        }
        return true;
    };
    for (size_t b = 0; b + 1 < gj.size(); ++b)
        for (size_t a = 0; a + 1 < gi.size(); ++a) {
            const int i = gi[a], i2 = gi[a + 1], j = gj[b], j2 = gj[b + 1];
            const QVector3D c = colOf(dev ? blockDev(i, i2, j, j2) : 0.0f);
            if (hollow && hollowBlock({{{i, j}, {i2, j}, {i2, j2}, {i, j2}}}, c)) continue;
            auto atFloor = [&](const QVector3D &a, const QVector3D &b, const QVector3D &d) { return a.z() <= fz && b.z() <= fz && d.z() <= fz; };
            if (!atFloor(P(i, j), P(i2, j), P(i2, j2))) {
                m.triangles.push_back({{P(i, j), P(i2, j), P(i2, j2)}, {}});
                m.colors.push_back(c);
            }
            if (!atFloor(P(i, j), P(i2, j2), P(i, j2))) {
                m.triangles.push_back({{P(i, j), P(i2, j2), P(i, j2)}, {}});
                m.colors.push_back(c);
            }
        }
    const float zb = static_cast<float>(st.floorZ);
    const QVector3D side(0.55f, 0.57f, 0.6f);
    auto quad = [&](QVector3D a, QVector3D b, QVector3D c, QVector3D d) {
        m.triangles.push_back({{a, b, c}, {}});
        m.colors.push_back(side);
        m.triangles.push_back({{a, c, d}, {}});
        m.colors.push_back(side);
    };
    auto B = [&](const QVector3D &p) { return QVector3D(p.x(), p.y(), zb); };
    // Dış kenar: boşluk kütüğün yanından çıkıyorsa orası açık kalır
    auto edge = [&](int i, int j, int i2, int j2) {
        const QVector3D p = P(i, j), q = P(i2, j2);
        if (hollow && !spansAt(i, j).empty() && !spansAt(i2, j2).empty()) {
            const auto &u = spansAt(i, j), &v = spansAt(i2, j2);
            const size_t K = std::min(u.size(), v.size());
            for (size_t s = 0; s <= K; ++s) {
                auto z = [&](const QVector3D &c, float h) { return QVector3D(c.x(), c.y(), h); };
                const float p0 = s ? u[s - 1].hi : zb, q0 = s ? v[s - 1].hi : zb, p1 = s < K ? u[s].lo : p.z(), q1 = s < K ? v[s].lo : q.z();
                quad(z(p, p0), z(q, q0), z(q, q1), z(p, p1));
            }
            return;
        }
        quad(B(p), B(q), q, p);
    };
    const int jl = st.ny - 1, il = st.nx - 1;
    for (size_t a = 0; a + 1 < gi.size(); ++a) {
        const int i = gi[a], i2 = gi[a + 1];
        edge(i, 0, i2, 0);
        edge(i2, jl, i, jl);
    }
    for (size_t b = 0; b + 1 < gj.size(); ++b) {
        const int j = gj[b], j2 = gj[b + 1];
        edge(0, j2, 0, j);
        edge(il, j, il, j2);
    }
    m.recomputeNormals();
    return m;
}

bool hasUndercut(const std::vector<const Operation *> &ops, const MachiningContext &ctx) {
    if (!ctx.tools) return false;
    for (const Operation *op : ops)
        for (const Tool &t : ctx.tools->tools)
            if (op && t.number == op->p.toolNumber && undercuts(t)) return true;
    return false;
}

// Model ile karşılaştırma: hücre başına sapma (oyma eksi, kalan malzeme artı)
std::vector<float> compareModel(SimResult &r, const Mesh *mesh, const Bounds &model, const std::vector<float> &tipAllow) {
    const HeightMap &st = r.stock;
    const double res = st.res;
    std::vector<float> dev(st.z.size(), 0.0f);
    if (mesh && !mesh->empty()) {
        r.hasModel = true;
        const HeightMap hm = HeightMap::fromMesh(*mesh, res * 0.5, 2.0, model.min.z());
        struct RowStat { int gouge = 0; double maxGouge = 0, maxRemaining = 0; };
        std::vector<RowStat> rows(static_cast<size_t>(st.ny));
        const double remaining0 = r.maxRemaining;
        parallelFor(st.ny, [&](int j) {
            RowStat &rs = rows[static_cast<size_t>(j)];
            rs.maxRemaining = remaining0;
            for (int i = 0; i < st.nx; ++i) {
                const double x = st.xAt(i), y = st.yAt(j);
                // Dik duvarlarda hücre merkezi iki yüzey arasında kalabilir: oyma için hücre içindeki en alçak
                // model noktası, kalan malzeme için merkez kullanılır (yanlış alarmı önler)
                double mz = model.min.z(), mzLo = mz;
                if (x >= model.min.x() && x <= model.max.x() && y >= model.min.y() && y <= model.max.y()) {
                    mz = hm.sample(x, y);
                    mzLo = mz;
                    const double e = res * 0.45;
                    for (int c = 0; c < 4; ++c) mzLo = std::min<double>(mzLo, hm.sample(x + ((c & 1) ? e : -e), y + ((c & 2) ? e : -e)));
                    // Dik duvar hücreleri: hücre alanındaki model noktalarının en alçağı (duvar çizgisi ara değeri yanlış oyma göstermesin)
                    const int hi = static_cast<int>(std::lround((x - hm.x0) / hm.res)), hj = static_cast<int>(std::lround((y - hm.y0) / hm.res));
                    double fMin = 1e30, fMax = -1e30;
                    for (int dj = -2; dj <= 2; ++dj)
                        for (int di = -2; di <= 2; ++di)
                            if (hm.inside(hi + di, hj + dj)) {
                                fMin = std::min<double>(fMin, hm.at(hi + di, hj + dj));
                                fMax = std::max<double>(fMax, hm.at(hi + di, hj + dj));
                            }
                    if (fMax - fMin > 1.0) mzLo = std::min(mzLo, fMin);
                }
                const double d = st.at(i, j) - mz;
                double dLo = st.at(i, j) - mzLo;
                // Boydan boya delik / dış boşluk: altta parça yok, matkap ucunun tabandan taşması dalma değildir
                if (mzLo <= model.min.z() + 0.02) dLo = std::max(dLo, 0.0);
                if (!tipAllow.empty() && dLo < 0) dLo = std::min(0.0, dLo + double(tipAllow[static_cast<size_t>(j) * st.nx + i]));
                dev[static_cast<size_t>(j) * st.nx + i] = static_cast<float>(dLo < -0.03 ? dLo : std::max(d, -0.029));
                if (dLo < -0.03) {
                    ++rs.gouge;
                    rs.maxGouge = std::max(rs.maxGouge, -dLo);
                }
                rs.maxRemaining = std::max(rs.maxRemaining, d);
            }
        });
        for (const RowStat &rs : rows) {
            r.gougeCells += rs.gouge;
            r.maxGouge = std::max(r.maxGouge, rs.maxGouge);
            r.maxRemaining = std::max(r.maxRemaining, rs.maxRemaining);
        }
    }
    return dev;
}

void colorResult(SimResult &r, const std::vector<float> &dev, double remainingTol, double span, const Voids *voids) {
    const HeightMap &st = r.stock;
    // Renkli sonuç ağı (üst yüzey + yan duvarlar). Çok ince ızgarada ekran ağı seyreltilir (en fazla ~600 bin hücre).
    auto colOf = [&](float d) {
        if (!r.hasModel) return QVector3D(0.72f, 0.74f, 0.78f);
        if (d < -0.03f) return QVector3D(0.92f, 0.22f, 0.22f);  // oyma
        if (d > remainingTol) {
            const float t = std::min(1.0f, (d - float(remainingTol)) / float(span));
            return QVector3D(0.35f - 0.2f * t, 0.6f - 0.25f * t, 0.95f);  // kalan malzeme: açık mavi → koyu mavi
        }
        return QVector3D(0.35f, 0.8f, 0.4f);  // tamam
    };
    r.mesh = stockMesh(st, r.hasModel ? &dev : nullptr, colOf, 6.0e5, voids);
}

}  // namespace

SimResult simulate(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res, double remainingTol,
                   const SimProgress &progress) {
    SimResult r;
    if (!ctx.stock.valid) return r;
    HeightMap &st = r.stock;
    rasterStock(st, ctx.stock, ctx.stockCyl, ctx.stockC, ctx.stockR, ctx.stockInnerR, ctx.stockBody.get(), res);
    const float topZ = ctx.stock.max.z();
    const std::vector<float> initial = st.z;

    auto note = [&](const QString &m) {
        if (r.messages.size() < 12) r.messages << m;
    };

    // İlerleme: hareket sayısına göre (iptal edilirse false döner)
    size_t totalMoves = 0, doneMoves = 0;
    for (const Operation *op : ops)
        if (op) totalMoves += op->path.moves.size();
    auto report = [&]() {
        if (!progress) return true;
        const double f = totalMoves ? 0.85 * double(doneMoves) / double(totalMoves) : 0.0;
        if (!progress(f)) {
            r.cancelled = true;
            return false;
        }
        return true;
    };

    // Kör delikte matkabın koni ucu düz dibin altına taşabilir (tam çap derinliği): uç boyu kadarı dalma sayılmaz
    std::vector<float> tipAllow, was;
    if (ctx.tools && std::any_of(ops.begin(), ops.end(), [&](const Operation *op) {
            return op && std::any_of(ctx.tools->tools.begin(), ctx.tools->tools.end(), [op](const Tool &t) { return t.number == op->p.toolNumber && t.type == ToolType::Drill; });
        }))
        tipAllow.assign(st.z.size(), 0.0f);

    Voids voids;
    if (hasUndercut(ops, ctx)) voids.resize(st.z.size());
    const int bands = std::clamp(int(std::thread::hardware_concurrency()) * 4, 1, std::max(1, std::min(64, st.ny)));
    for (const Operation *op : ops) {
        if (r.cancelled) break;
        if (!op || op->path.moves.empty()) continue;
        const Tool *tool = nullptr;
        if (ctx.tools)
            for (const Tool &t : ctx.tools->tools)
                if (t.number == op->p.toolNumber) tool = &t;
        if (!tool) {
            doneMoves += op->path.moves.size();
            continue;
        }
        const ToolShape ts = shapeOf(*tool);
        int opRapid = 0, opShank = 0, opHolder = 0;
        const auto &mv = op->path.moves;
        if (!tipAllow.empty()) was = st.z;
        // Satır bantları paralel kesilir; çarpmalar hareket sırasına göre birleştirilir
        std::vector<std::vector<std::pair<size_t, Cutter::Hits>>> found(static_cast<size_t>(bands));
        std::atomic<size_t> cutMoves{0};
        std::atomic<bool> stop{false};
        const std::thread::id caller = std::this_thread::get_id();
        parallelFor(bands, [&](int band) {
            const int j0 = int(int64_t(st.ny) * band / bands), j1 = int(int64_t(st.ny) * (band + 1) / bands) - 1;
            Cutter cutter{st, topZ, &voids};
            for (size_t k = 1; k < mv.size(); ++k) {
                if ((k & 255) == 0) {
                    cutMoves += 256;
                    if (stop) return;
                    // İlerleme yalnız çağıran iş parçacığından bildirilir
                    if (progress && std::this_thread::get_id() == caller &&
                        !progress(0.85 * (double(doneMoves) + double(cutMoves) / bands) / double(std::max<size_t>(1, totalMoves)))) {
                        stop = true;
                        return;
                    }
                }
                const Cutter::Hits h = cutter.move(ts, mv[k - 1].p, mv[k].p, mv[k].type == Move::Rapid, j0, j1);
                if (h.any()) found[static_cast<size_t>(band)].push_back({k, h});
            }
        });
        if (stop) r.cancelled = true;
        std::map<size_t, Cutter::Hits> hits;
        for (const auto &f : found)
            for (const auto &e : f) hits[e.first].merge(e.second);
        for (const auto &e : hits) {
            const Cutter::Hits &h = e.second;
            const QVector3D to = mv[e.first].p, at = h.at(mv[e.first - 1].p, to);
            if (h.shank >= 0 && opShank++ == 0)
                note(QStringLiteral("%1: T%2 sapı malzemeye sürtüyor (X%3 Y%4 Z%5). Daha uzun kesme boylu takım kullanın.")
                         .arg(op->name).arg(tool->number).arg(at.x(), 0, 'f', 1).arg(at.y(), 0, 'f', 1).arg(at.z(), 0, 'f', 1));
            if (h.holder >= 0 && opHolder++ == 0)
                note(QStringLiteral("%1: T%2 tutucusu (%3) malzemeye çarpıyor (X%4 Y%5 Z%6). Takımı daha uzun bağlayın.")
                         .arg(op->name).arg(tool->number).arg(tool->holder.name).arg(at.x(), 0, 'f', 1).arg(at.y(), 0, 'f', 1).arg(at.z(), 0, 'f', 1));
            if (h.rapid && opRapid++ == 0)
                note(QStringLiteral("%1: hızlı harekette (G00) malzemeye çarpma, X%2 Y%3 Z%4 yakınında.")
                         .arg(op->name).arg(to.x(), 0, 'f', 1).arg(to.y(), 0, 'f', 1).arg(to.z(), 0, 'f', 1));
        }
        doneMoves = std::min(totalMoves, doneMoves + mv.size());
        for (size_t k = 0; k < tipAllow.size(); ++k)
            if (st.z[k] != was[k]) tipAllow[k] = float(ts.tip);
        r.rapidCollisions += opRapid;
        r.shankCollisions += opShank;
        r.holderCollisions += opHolder;
    }
    if (r.cancelled || !report()) return r;

    // Kopan parça: kütük tabanına kadar kesilen hücreler malzemeyi ayırır. Malzeme olan hücrelerin bağlı
    // bileşenleri bulunur; en büyüğü dışındakiler kütükten kopmuş sayılır (bağlanmazsa düşer / fırlar)
    {
        const float fz = float(st.floorZ) + 0.01f;
        std::vector<int> comp(st.z.size(), -1);
        std::vector<size_t> sizes;
        std::vector<size_t> stack;
        for (size_t s0 = 0; s0 < st.z.size(); ++s0) {
            if (comp[s0] >= 0 || st.z[s0] <= fz || initial[s0] <= fz) continue;
            const int id = int(sizes.size());
            size_t n = 0;
            stack.push_back(s0);
            comp[s0] = id;
            while (!stack.empty()) {
                const size_t c = stack.back();
                stack.pop_back();
                ++n;
                const int ci = int(c % size_t(st.nx)), cj = int(c / size_t(st.nx));
                const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; ++k) {
                    const int ni = ci + di[k], nj = cj + dj[k];
                    if (ni < 0 || nj < 0 || ni >= st.nx || nj >= st.ny) continue;
                    const size_t q = size_t(nj) * size_t(st.nx) + size_t(ni);
                    if (comp[q] >= 0 || st.z[q] <= fz) continue;
                    comp[q] = id;
                    stack.push_back(q);
                }
            }
            sizes.push_back(n);
        }
        if (sizes.size() > 1) {
            const size_t big = size_t(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
            for (size_t k = 0; k < sizes.size(); ++k)
                if (k != big && sizes[k] >= 4) {
                    ++r.loosePieces;
                    r.looseArea += double(sizes[k]) * res * res;
                }
        }
    }

    // Kaldırılan hacim
    double vol = 0;
    for (size_t k = 0; k < st.z.size(); ++k) vol += (initial[k] - st.z[k]) * res * res;
    for (const auto &v : voids)
        for (const Span &q : v) vol += (q.hi - q.lo) * res * res;
    r.removedVolume = vol / 1000.0;

    const std::vector<float> dev = compareModel(r, ctx.mesh, ctx.model, tipAllow);
    if (progress && !progress(0.95)) {
        r.cancelled = true;
        return r;
    }

    colorResult(r, dev, remainingTol, 3.0, &voids);
    return r;
}

// Üçgeni x-y kutusuna kırpar (büyük yüzeylerin yalnız bölgeye giren kısmı ince ızgaraya girer)
static Mesh clipToBox(const Mesh &in, const Bounds &b) {
    Mesh out;
    std::vector<QVector3D> p, q;
    for (const Triangle &t : in.triangles) {
        const float x0 = std::min({t.v[0].x(), t.v[1].x(), t.v[2].x()}), x1 = std::max({t.v[0].x(), t.v[1].x(), t.v[2].x()});
        const float y0 = std::min({t.v[0].y(), t.v[1].y(), t.v[2].y()}), y1 = std::max({t.v[0].y(), t.v[1].y(), t.v[2].y()});
        if (x1 < b.min.x() || x0 > b.max.x() || y1 < b.min.y() || y0 > b.max.y()) continue;
        p.assign(t.v, t.v + 3);
        for (int side = 0; side < 4 && !p.empty(); ++side) {
            const int ax = side / 2;
            const float lim = side % 2 ? b.max[ax] : b.min[ax], sg = side % 2 ? -1.f : 1.f;
            q.clear();
            for (size_t k = 0; k < p.size(); ++k) {
                const QVector3D &u = p[k], &v = p[(k + 1) % p.size()];
                const float du = sg * (u[ax] - lim), dv = sg * (v[ax] - lim);
                if (du >= 0) q.push_back(u);
                if ((du >= 0) != (dv >= 0)) q.push_back(u + (v - u) * (du / (du - dv)));
            }
            p.swap(q);
        }
        for (size_t k = 1; k + 1 < p.size(); ++k) out.triangles.push_back({{p[0], p[k], p[k + 1]}, t.normal});
    }
    return out;
}

SimResult simulateRegion(const std::vector<const Operation *> &ops, const MachiningContext &ctx, const QPointF &center, double size, const SimProgress &progress) {
    SimResult r;
    if (!ctx.stock.valid) return r;
    Bounds box = ctx.stock;
    box.min.setX(std::max(box.min.x(), float(center.x() - size / 2)));
    box.min.setY(std::max(box.min.y(), float(center.y() - size / 2)));
    box.max.setX(std::min(box.max.x(), float(center.x() + size / 2)));
    box.max.setY(std::min(box.max.y(), float(center.y() + size / 2)));
    if (box.max.x() - box.min.x() < 0.5f || box.max.y() - box.min.y() < 0.5f) return r;
    const double res = std::clamp(size / 1000.0, 0.005, 0.1);
    HeightMap &st = r.stock;
    Bounds pad = box;
    pad.min -= QVector3D(float(3 * res), float(3 * res), 0);
    pad.max += QVector3D(float(3 * res), float(3 * res), 0);
    const Mesh body = ctx.stockBody ? clipToBox(*ctx.stockBody, pad) : Mesh();
    if (ctx.stockBody && body.empty()) return r;
    rasterStock(st, box, ctx.stockCyl, ctx.stockC, ctx.stockR, ctx.stockInnerR, ctx.stockBody ? &body : nullptr, res);
    const std::vector<float> initial = st.z;
    std::vector<float> tipAllow(st.z.size(), 0.0f);
    Voids voids;
    if (hasUndercut(ops, ctx)) voids.resize(st.z.size());

    // Bölgeye değen hareketler
    struct Job {
        ToolShape ts;
        bool drill = false;
        std::vector<std::pair<QVector3D, QVector3D>> moves;
    };
    std::vector<Job> jobs;
    size_t total = 0;
    for (const Operation *op : ops) {
        if (!op) continue;
        const Tool *tool = nullptr;
        if (ctx.tools)
            for (const Tool &t : ctx.tools->tools)
                if (t.number == op->p.toolNumber) tool = &t;
        if (!tool) continue;
        Job job;
        job.ts = shapeOf(*tool);
        job.drill = tool->type == ToolType::Drill;
        const float R = float(job.ts.R);
        const auto &mv = op->path.moves;
        for (size_t k = 1; k < mv.size(); ++k) {
            const QVector3D &a = mv[k - 1].p, &b = mv[k].p;
            if (std::max(a.x(), b.x()) + R < box.min.x() || std::min(a.x(), b.x()) - R > box.max.x() || std::max(a.y(), b.y()) + R < box.min.y() ||
                std::min(a.y(), b.y()) - R > box.max.y() || std::min(a.z(), b.z()) >= box.max.z())
                continue;
            job.moves.push_back({a, b});
        }
        total += job.moves.size();
        if (!job.moves.empty()) jobs.push_back(std::move(job));
    }

    // Satırlar birbirinden bağımsız: her iş parçacığı kendi satır bandını baştan sona keser
    const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1, 16), bands = threads * 4;
    std::atomic<int> next{0};
    std::atomic<size_t> done{0};
    std::atomic<bool> stop{false};
    auto work = [&] {
        for (int b = next++; b < bands && !stop; b = next++) {
            const int j0 = int(int64_t(st.ny) * b / bands), j1 = int(int64_t(st.ny) * (b + 1) / bands) - 1;
            Cutter cutter{st, box.max.z(), &voids};
            const size_t from = size_t(j0) * size_t(st.nx), to = size_t(j1 + 1) * size_t(st.nx);
            std::vector<float> was;
            for (const Job &job : jobs) {
                if (job.drill) was.assign(st.z.begin() + std::ptrdiff_t(from), st.z.begin() + std::ptrdiff_t(to));
                size_t k = 0;
                for (const auto &m : job.moves) {
                    cutter.moveExact(job.ts, m.first, m.second, j0, j1);
                    if ((++k & 63) == 0 && stop) return;
                }
                if (job.drill)
                    for (size_t c = from; c < to; ++c)
                        if (st.z[c] != was[c - from]) tipAllow[c] = float(job.ts.tip);
                done += job.moves.size();
            }
        }
    };
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) pool.emplace_back(work);
    while (progress && next < bands + threads && !stop) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (!progress(0.8 * double(done) / double(std::max<size_t>(1, total * size_t(bands))))) stop = true;
    }
    for (std::thread &t : pool) t.join();
    if (stop) {
        r.cancelled = true;
        return r;
    }
    double vol = 0;
    for (size_t k = 0; k < st.z.size(); ++k) vol += (initial[k] - st.z[k]) * res * res;
    for (const auto &v : voids)
        for (const Span &q : v) vol += (q.hi - q.lo) * res * res;
    r.removedVolume = vol / 1000.0;
    const Mesh part = ctx.mesh ? clipToBox(*ctx.mesh, pad) : Mesh();
    const std::vector<float> dev = compareModel(r, &part, ctx.model, tipAllow);
    colorResult(r, dev, 0.02, 0.3, &voids);
    if (progress) progress(1.0);
    return r;
}

// ---------------------------------------------------------------- SimPlayback
struct SimPlayback::Impl {
    struct Seg {
        int op;
        int mv;  // işlemin hareket listesindeki sıra (b noktası)
        QVector3D a, b;
        bool rapid;
        double s0, len;
    };
    struct OpInfo {
        QString name;
        int tool = -1;  // tools içinde sıra
    };
    std::vector<Seg> segs;
    std::vector<OpInfo> ops;
    std::vector<Tool> tools;
    std::vector<ToolShape> shapes;
    Bounds stock;
    bool cyl = false;
    QPointF cylC;
    double cylR = 0, cylRi = 0;
    double res = 0.5;
    std::shared_ptr<const Mesh> body;  // gerçek kütük
    HeightMap start, st;               // kesilmemiş kütük, güncel kütük
    Voids voids;                       // çıkıntı altındaki boşluklar
    bool under = false;
    float topZ = 0;
    double total = 0;
    double pos = 0;
    size_t k = 0;       // İşlenmekte olan parça
    QVector3D cutPt;    // Bu parçada kesilen son nokta
    QVector3D tip;

    void reset() {
        if (start.z.empty()) rasterStock(start, stock, cyl, cylC, cylR, cylRi, body.get(), res);
        st = start;
        voids.assign(under ? st.z.size() : 0, {});
        k = 0;
        pos = 0;
        cutPt = segs.empty() ? QVector3D() : segs[0].a;
        tip = cutPt;
    }
    void cut(const Seg &g, const QVector3D &a, const QVector3D &b) {
        const int ti = ops[g.op].tool;
        if (ti < 0 || !stock.valid) return;
        Cutter c{st, topZ, &voids};
        c.move(shapes[ti], a, b, g.rapid, 0, st.ny - 1);
    }
    // from..to-1 parçalarını baştan sona keser (ilki kesilmekte olan noktadan). Uzun atlamalar satır bantlarıyla paralel
    void cutRange(size_t from, size_t to) {
        if (!stock.valid || from >= to) return;
        if (to - from < 200) {
            for (size_t q = from; q < to; ++q) cut(segs[q], q == from ? cutPt : segs[q].a, segs[q].b);
            return;
        }
        const int bands = std::clamp(int(std::thread::hardware_concurrency()) * 4, 1, std::max(1, std::min(64, st.ny)));
        parallelFor(bands, [&](int band) {
            const int j0 = int(int64_t(st.ny) * band / bands), j1 = int(int64_t(st.ny) * (band + 1) / bands) - 1;
            Cutter c{st, topZ, &voids};
            for (size_t q = from; q < to; ++q) {
                const Seg &g = segs[q];
                if (const int ti = ops[g.op].tool; ti >= 0) c.move(shapes[ti], q == from ? cutPt : g.a, g.b, g.rapid, j0, j1);
            }
        });
    }
    // Geri sarma için ara kayıtlar: zaman çubuğunda geriye gidince baştan değil en yakın kayıttan kesilir
    struct Save { size_t k; std::vector<float> z; };
    static constexpr int kSaves = 24;
    std::vector<Save> saves;  // k'ye göre sıralı
    size_t nextSave = 0;      // sıradaki kayıt noktası (yolun eşit aralıklı bölümleri)
    size_t saveLimit() const {
        // Bellek: en çok ~200 MB
        return st.z.empty() ? 0 : std::min<size_t>(kSaves, (size_t(200) << 20) / (st.z.size() * sizeof(float)));
    }
    double saveAt(size_t i) const { return total * double(i + 1) / double(saveLimit() + 1); }
    void rewind(double s) {
        const Save *best = nullptr;
        for (const Save &v : saves)
            if (v.k < segs.size() && segs[v.k].s0 <= s) best = &v;
        if (!best) return reset();
        st.z = best->z;
        k = best->k;
        cutPt = segs[k].a;
        tip = cutPt;
        pos = segs[k].s0;
    }
};

SimPlayback::SimPlayback(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res) : d(std::make_unique<Impl>()) {
    d->stock = ctx.stock;
    d->cyl = ctx.stockCyl;
    d->cylC = ctx.stockC;
    d->cylR = ctx.stockR;
    d->cylRi = ctx.stockInnerR;
    d->body = ctx.stockBody;
    d->res = res;
    d->under = hasUndercut(ops, ctx);
    d->topZ = ctx.stock.valid ? ctx.stock.max.z() : 0.0f;
    for (const Operation *op : ops) {
        if (!op) continue;
        Impl::OpInfo info;
        info.name = op->name;
        if (ctx.tools)
            for (const Tool &t : ctx.tools->tools)
                if (t.number == op->p.toolNumber) {
                    d->tools.push_back(t);
                    d->shapes.push_back(shapeOf(t));
                    info.tool = int(d->tools.size()) - 1;
                    break;
                }
        const int oi = int(d->ops.size());
        d->ops.push_back(info);
        const auto &mv = op->path.moves;
        for (size_t i = 1; i < mv.size(); ++i) {
            const double L = (mv[i].p - mv[i - 1].p).length();
            if (L < 1e-6) continue;
            d->segs.push_back({oi, int(i), mv[i - 1].p, mv[i].p, mv[i].type == Move::Rapid, d->total, L});
            d->total += L;
        }
    }
    d->reset();
}

SimPlayback::~SimPlayback() = default;
double SimPlayback::totalLength() const { return d->total; }
double SimPlayback::position() const { return d->pos; }
int SimPlayback::segmentCount() const { return int(d->segs.size()); }
QVector3D SimPlayback::toolPosition() const { return d->tip; }

void SimPlayback::seek(double s) {
    s = std::clamp(s, 0.0, d->total);
    if (d->segs.empty()) return;
    if (s < d->pos - 1e-9) d->rewind(s);
    while (d->k < d->segs.size()) {
        // s'ye kadar biten parçalar toplu kesilir; ara kayıt noktasında durulur
        const bool save = !d->under && d->nextSave < d->saveLimit();
        const double stopAt = save ? std::min(s, d->saveAt(d->nextSave)) : s;
        size_t e = d->k;
        while (e < d->segs.size() && d->segs[e].s0 + d->segs[e].len <= stopAt + 1e-9) ++e;
        if (e > d->k) {
            d->cutRange(d->k, e);
            d->tip = d->segs[e - 1].b;
            d->k = e;
            d->cutPt = e < d->segs.size() ? d->segs[e].a : d->tip;
        }
        if (stopAt < s) {
            // Yarım kesilmiş parçanın ortasında kayıt alınmaz: kayıt hep bir parçanın başındaki durumdur
            if (d->k < d->segs.size() && d->cutPt == d->segs[d->k].a) d->saves.push_back({d->k, d->st.z});
            ++d->nextSave;
            continue;
        }
        if (d->k >= d->segs.size()) break;
        const Impl::Seg &g = d->segs[d->k];
        const QVector3D q = g.a + (g.b - g.a) * float((s - g.s0) / g.len);
        d->cut(g, d->cutPt, q);
        d->cutPt = q;
        d->tip = q;
        break;
    }
    d->pos = s;
}

int SimPlayback::currentOpIndex() const {
    if (d->segs.empty()) return -1;
    return d->segs[std::min(d->k, d->segs.size() - 1)].op;
}
const Tool *SimPlayback::currentTool() const {
    const int oi = currentOpIndex();
    if (oi < 0 || d->ops[oi].tool < 0) return nullptr;
    return &d->tools[d->ops[oi].tool];
}
QString SimPlayback::currentOpName() const {
    const int oi = currentOpIndex();
    return oi < 0 ? QString() : d->ops[oi].name;
}
int SimPlayback::opCount() const { return int(d->ops.size()); }
double SimPlayback::opStart(int op) const {
    for (const Impl::Seg &g : d->segs)
        if (g.op == op) return g.s0;
    return -1;
}
double SimPlayback::opEnd(int op) const {
    for (auto it = d->segs.rbegin(); it != d->segs.rend(); ++it)
        if (it->op == op) return it->s0 + it->len;
    return -1;
}
int SimPlayback::currentMoveIndex() const {
    if (d->segs.empty()) return -1;
    return d->segs[std::min(d->k, d->segs.size() - 1)].mv;
}
double SimPlayback::moveStart(int op, int move) const {
    // move: hedef hareket; o harekete giden parçanın başı (hareketin kendisi atlanmışsa sonraki)
    const auto it = std::lower_bound(d->segs.begin(), d->segs.end(), std::make_pair(op, move), [](const Impl::Seg &g, const std::pair<int, int> &k) {
        return g.op < k.first || (g.op == k.first && g.mv < k.second);
    });
    if (it == d->segs.end()) return d->total;
    return it->s0;
}
bool SimPlayback::currentRapid() const {
    if (d->segs.empty()) return false;
    return d->segs[std::min(d->k, d->segs.size() - 1)].rapid;
}

Mesh SimPlayback::stockMesh(double maxCells) const {
    if (!d->stock.valid) return {};
    const HeightMap &st = d->st;
    std::vector<float> dev(st.z.size());
    for (size_t i = 0; i < dev.size(); ++i) dev[i] = d->topZ - st.z[i];
    auto colOf = [](float cutDepth) {
        if (cutDepth < 0.01f) return QVector3D(0.50f, 0.515f, 0.54f);  // dokunulmamış: mat ham çelik
        return QVector3D(0.80f, 0.86f, 0.93f);                      // işlenmiş yüzey: parlak metal
    };
    Mesh m = ::stockMesh(st, &dev, colOf, maxCells, &d->voids);
    // Dik duvarlar: yön, çevredeki yükseklik eğiminden alınır; ızgara basamakları duvarda pürüz gibi görünmez
    const double hx = st.nx > 1 ? st.xAt(1) - st.xAt(0) : 1, hy = st.ny > 1 ? st.yAt(1) - st.yAt(0) : 1;
    m.vnormals.resize(m.triangles.size() * 3);
    constexpr int W = 4;
    for (size_t k = 0; k < m.triangles.size(); ++k) {
        const auto &t = m.triangles[k];
        const QVector3D fn = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).normalized();
        for (int c = 0; c < 3; ++c) {
            QVector3D n = fn;
            if (std::abs(fn.z()) < 0.6f) {
                const int i = int(std::lround((t.v[c].x() - st.xAt(0)) / hx)), j = int(std::lround((t.v[c].y() - st.yAt(0)) / hy));
                if (i > W && j > W && i < st.nx - 1 - W && j < st.ny - 1 - W) {
                    double gx = 0, gy = 0;
                    for (int b = -W; b <= W; ++b)
                        for (int a = -W; a <= W; ++a) {
                            const double z = st.at(i + a, j + b);
                            gx += a * z, gy += b * z;
                        }
                    const QVector3D g(float(-gx), float(-gy), 0);
                    if (g.length() > 1e-3f && QVector3D::dotProduct(g.normalized(), fn) > 0.2f) n = g.normalized();
                }
            }
            m.vnormals[k * 3 + size_t(c)] = n;
        }
    }
    return m;
}
