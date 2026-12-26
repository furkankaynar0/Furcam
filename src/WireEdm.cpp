#include "WireEdm.h"
#include "PathFit.h"
#include "Mesh.h"
#include "clipper2/clipper.h"
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <unordered_map>
#include <QFile>
#include <QTextStream>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <limits>

namespace wire {
namespace {

constexpr double kPi = 3.14159265358979323846;

double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

// Kapanış noktası tekrarı olmadan kontur köşeleri
std::vector<QPointF> ring(const Polyline2D &pl) {
    std::vector<QPointF> v = pl.pts;
    while (v.size() > 2 && dist(v.front(), v.back()) < 1e-6) v.pop_back();
    return v;
}

bool inside(const std::vector<QPointF> &v, QPointF p) {
    bool in = false;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++) {
        if ((v[i].y() > p.y()) != (v[j].y() > p.y()) &&
            p.x() < (v[j].x() - v[i].x()) * (p.y() - v[i].y()) / (v[j].y() - v[i].y()) + v[i].x())
            in = !in;
    }
    return in;
}

double area(const std::vector<QPointF> &v) {
    double a = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const QPointF &p = v[i], &q = v[(i + 1) % v.size()];
        a += p.x() * q.y() - q.x() * p.y();
    }
    return a * 0.5;
}

// p'nin [a,b] üzerindeki en yakın noktası
QPointF closestOnSeg(QPointF a, QPointF b, QPointF p, double *t = nullptr) {
    const QPointF d = b - a;
    const double l2 = d.x() * d.x() + d.y() * d.y();
    double u = l2 > 0 ? ((p.x() - a.x()) * d.x() + (p.y() - a.y()) * d.y()) / l2 : 0;
    u = std::clamp(u, 0.0, 1.0);
    if (t) *t = u;
    return a + d * u;
}

// Tam daire: giriş noktasından aynı noktaya iki yay (tek parça 360° yay yazılmaz).
// Örnek programdaki gibi ilk yay 0° noktasında (merkez + X yönünde) biter; giriş o noktaya
// çok yakınsa 180° noktası kullanılır.
std::vector<Seg> circleSegs(QPointF c, double r, QPointF entry, bool cw) {
    QPointF mid(c.x() + r, c.y());
    if (dist(mid, entry) < r * 0.05) mid = QPointF(c.x() - r, c.y());
    return {Seg{true, cw, mid, c}, Seg{true, cw, entry, c}};
}

}  // namespace

QString numFx(double v) {
    if (std::fabs(v) < 5e-5) return QStringLiteral("0.");
    QString s = QString::number(v, 'f', 4);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.startsWith(QLatin1String("0."))) s.remove(0, 1);
    else if (s.startsWith(QLatin1String("-0."))) s.remove(1, 1);
    return s;
}

Settings defaults(Machine m) {
    Settings s;
    s.machine = m;
    if (m == Machine::MitsubishiFx) {
        s.cw = false;
        s.offCut = 0.165;
    }
    return s;
}

double cutMinutes(const std::vector<Cut> &cuts, const Settings &s) {
    const Program pr = schedule(cuts, s);
    return pr.nightMin + pr.dayMin;
}

QString num(double v) {
    if (std::fabs(v) < 5e-6) v = 0;
    QString s = QString::number(v, 'f', 5);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.endsWith(QLatin1Char('.'))) s += QLatin1Char('0');
    if (s == QLatin1String("-0.0")) s = QStringLiteral("0.0");
    return s;
}

namespace {

// Kapalı halka üzerinde yay uzunluğu parametresi (p.front() == p.back())
struct Ring {
    std::vector<QPointF> p;
    std::vector<double> s;
    double len = 0;
    explicit Ring(std::vector<QPointF> pts) : p(std::move(pts)) {
        s.assign(p.size(), 0.0);
        for (size_t i = 1; i < p.size(); ++i) s[i] = s[i - 1] + dist(p[i - 1], p[i]);
        len = s.empty() ? 0 : s.back();
    }
    QPointF at(double u) const {
        u = std::clamp(u, 0.0, len);
        for (size_t i = 1; i < p.size(); ++i)
            if (u <= s[i] + 1e-12) {
                const double l = s[i] - s[i - 1];
                return l > 1e-12 ? p[i - 1] + (p[i] - p[i - 1]) * ((u - s[i - 1]) / l) : p[i];
            }
        return p.back();
    }
    // q'ya en yakın nokta, parametre [lo, hi] aralığında
    double project(QPointF q, double lo, double hi) const {
        double best = lo, bd = std::numeric_limits<double>::max();
        for (size_t i = 1; i < p.size(); ++i) {
            if (s[i] < lo - 1e-9 || s[i - 1] > hi + 1e-9) continue;
            double t;
            closestOnSeg(p[i - 1], p[i], q, &t);
            double u = std::clamp(s[i - 1] + t * (s[i] - s[i - 1]), lo, hi);
            const double dd = dist(at(u), q);
            if (dd < bd - 1e-12) { bd = dd; best = u; }
        }
        return best;
    }
};

std::vector<QPointF> startNear(std::vector<QPointF> up, QPointF e, bool cw);

// v'nin noktalarının p yolundan en büyük uzaklığı: eşlemede köşe kaybolmuş mu
double lostFrom(const std::vector<QPointF> &v, const std::vector<QPointF> &p) {
    double worst = 0;
    for (const QPointF &q : v) {
        double near = std::numeric_limits<double>::max();
        for (size_t i = 1; i < p.size() && near > 1e-6; ++i) near = std::min(near, dist(closestOnSeg(p[i - 1], p[i], q), q));
        worst = std::max(worst, near);
    }
    return worst;
}

// Birbirine benzemeyen iki halka: hiçbir köşe atlanmadan, telin boyunu en kısa tutan sıralı eşleme (dinamik programlama).
// pairs: iki yöndeki en yakın karşılıklar; düz kenarların arası bunlarla bölünür.
void alignRings(const Ring &L, const Ring &U, const std::vector<std::pair<double, double>> &pairs, std::vector<QPointF> &outL, std::vector<QPointF> &outU) {
    std::vector<double> a, b;
    for (const auto &[sl, su] : pairs) a.push_back(sl), b.push_back(su);
    a.insert(a.end(), L.s.begin(), L.s.end());
    b.insert(b.end(), U.s.begin(), U.s.end());
    // Köşeler hep kalır, aralarındaki bölmeler çok sıksa seyrelir
    const auto tidy = [](std::vector<double> &v, const std::vector<double> &keep) {
        std::sort(v.begin(), v.end());
        std::vector<double> out;
        const double gap = v.size() > 2500 ? keep.back() / 1500 : 1e-5;
        size_t k = 0;
        for (double x : v) {
            while (k < keep.size() && keep[k] < x - 1e-9) ++k;
            const bool corner = k < keep.size() && std::fabs(keep[k] - x) <= 1e-9;
            if (out.empty() || x - out.back() > (corner ? 1e-5 : gap)) out.push_back(x);
        }
        out.front() = 0;
        if (keep.back() - out.back() > 1e-5) out.push_back(keep.back());
        out.back() = keep.back();
        v = std::move(out);
    };
    tidy(a, L.s);
    tidy(b, U.s);
    const size_t n = a.size(), m = b.size();
    std::vector<QPointF> pa(n), pb(m);
    for (size_t i = 0; i < n; ++i) pa[i] = L.at(a[i]);
    for (size_t j = 0; j < m; ++j) pb[j] = U.at(b[j]);
    const auto cost = [&](size_t i, size_t j) {
        const QPointF d = pa[i] - pb[j];
        return d.x() * d.x() + d.y() * d.y() + 1e-6;
    };
    std::vector<unsigned char> from(n * m, 0);  // 1 yalnız alt, 2 yalnız üst, 3 ikisi birden ilerledi
    std::vector<double> prev(m), row(m);
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = 0; j < m; ++j) {
            const double here = cost(i, j), dl = i ? a[i] - a[i - 1] : 0, du = j ? b[j] - b[j - 1] : 0;
            double best = i || j ? std::numeric_limits<double>::max() : 0;
            unsigned char way = 0;
            const auto tryFrom = [&](double base, double old, double len, double extra, unsigned char w) {
                if (const double v = base + (old + here) / 2 * len * extra; v < best) best = v, way = w;
            };
            if (i && j) tryFrom(prev[j - 1], cost(i - 1, j - 1), dl + du, 1, 3);
            if (i) tryFrom(prev[j], cost(i - 1, j), dl, 1.15, 1);
            if (j) tryFrom(row[j - 1], cost(i, j - 1), du, 1.15, 2);
            row[j] = best;
            from[i * m + j] = way;
        }
        std::swap(prev, row);
    }
    std::vector<double> ka, kb, kt;
    for (size_t i = n - 1, j = m - 1;;) {
        ka.push_back(a[i]);
        kb.push_back(b[j]);
        const unsigned char w = from[i * m + j];
        if (!w) break;
        if (w & 1) --i;
        if (w & 2) --j;
    }
    std::reverse(ka.begin(), ka.end());
    std::reverse(kb.begin(), kb.end());
    for (size_t k = 0; k < ka.size(); ++k) kt.push_back((ka[k] / L.len + kb[k] / U.len) / 2);

    // Eşleme düğümden düğüme zıplar, duvar dalgalı çıkar: ilerleme yumuşatılır. Ortalama sırayı bozmaz, iki uç yerinde kalır
    constexpr int kGrid = 3000, kHalf = 60;
    const auto smooth = [&](const std::vector<double> &v) {
        std::vector<double> g(kGrid + 1);
        for (size_t i = 0, k = 1; i <= kGrid; ++i) {
            const double t = double(i) / kGrid;
            while (k + 1 < kt.size() && kt[k] < t) ++k;
            const double w = kt[k] - kt[k - 1];
            g[i] = v[k - 1] + (v[k] - v[k - 1]) * (w > 1e-15 ? std::clamp((t - kt[k - 1]) / w, 0.0, 1.0) : 1.0);
        }
        for (int pass = 0; pass < 2; ++pass) {
            const auto at = [&](int i) { return i < 0 ? 2 * g[0] - g[size_t(-i)] : i > kGrid ? 2 * g[kGrid] - g[size_t(2 * kGrid - i)] : g[size_t(i)]; };
            std::vector<double> out(g.size());
            double sum = 0;
            for (int i = -kHalf; i <= kHalf; ++i) sum += at(i);
            for (int i = 0; i <= kGrid; ++i) {
                out[size_t(i)] = sum / (2 * kHalf + 1);
                sum += at(i + kHalf + 1) - at(i - kHalf);
            }
            for (size_t i = 1; i < out.size(); ++i) out[i] = std::max(out[i], out[i - 1]);
            g = std::move(out);
        }
        g.front() = v.front();
        g.back() = v.back();
        return g;
    };
    const std::vector<double> ga = smooth(ka), gb = smooth(kb);
    const auto value = [&](const std::vector<double> &g, double x) {  // x: ızgara konumu
        const size_t i = std::min<size_t>(kGrid - 1, size_t(std::max(0.0, x)));
        return g[i] + (g[i + 1] - g[i]) * (x - double(i));
    };
    const auto where = [&](const std::vector<double> &g, double v) {
        const size_t i = std::clamp<size_t>(size_t(std::lower_bound(g.begin(), g.end(), v) - g.begin()), 1, kGrid);
        const double w = g[i] - g[i - 1];
        return double(i - 1) + (w > 1e-15 ? std::clamp((v - g[i - 1]) / w, 0.0, 1.0) : 1.0);
    };
    // İki şeklin köşeleri aynı ilerleme üstünde sıralanır: hiçbiri atlanmaz
    std::vector<std::pair<double, std::pair<double, double>>> knots;
    for (size_t i = 1; i + 1 < L.s.size(); ++i) {
        const double x = where(ga, L.s[i]);
        knots.push_back({x, {L.s[i], value(gb, x)}});
    }
    for (size_t j = 1; j + 1 < U.s.size(); ++j) {
        const double x = where(gb, U.s[j]);
        knots.push_back({x, {value(ga, x), U.s[j]}});
    }
    std::stable_sort(knots.begin(), knots.end(), [](const auto &p, const auto &q) { return p.first < q.first; });
    outL = {L.p.front()};
    outU = {U.p.front()};
    double la = 0, lb = 0;
    for (const auto &[x, k] : knots) {
        const double sa = std::max(la, k.first), sb = std::max(lb, k.second);
        if (sa - la < 1e-5 && sb - lb < 1e-5) continue;
        outL.push_back(L.at(sa));
        outU.push_back(U.at(sb));
        la = sa;
        lb = sb;
    }
    outL.push_back(L.p.back());
    outU.push_back(U.p.back());
}

// Alt (entry'den başlayan, aynı yönde) ve üst halkayı eşle: köşeler iki taraftan da korunur,
// üst parametre hep ileri gider (tel bükülmez).
void syncRings(const std::vector<QPointF> &lowerClosed, const std::vector<QPointF> &uc, std::vector<QPointF> &outL, std::vector<QPointF> &outU) {
    const Ring L(lowerClosed), U(uc);
    if (L.len <= 0 || U.len <= 0) return;
    std::vector<std::pair<double, double>> pairs;  // (sL, sU)
    double prev = 0;
    for (size_t i = 0; i < L.p.size(); ++i) {
        double su = i == 0 ? 0 : (i + 1 == L.p.size() ? U.len : U.project(L.p[i], prev, std::min(U.len, prev + 0.5 * U.len)));
        pairs.push_back({L.s[i], su});
        prev = su;
    }
    prev = 0;
    for (size_t j = 1; j + 1 < U.p.size(); ++j) {
        const double sl = L.project(U.p[j], prev, std::min(L.len, prev + 0.5 * L.len));
        pairs.push_back({sl, U.s[j]});
        prev = sl;
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](const auto &a, const auto &b) { return a.first < b.first || (a.first == b.first && a.second < b.second); });
    double lastL = -1, lastU = -1;
    for (const auto &[sl, su] : pairs) {
        if (su < lastU - 1e-9) continue;
        if (sl - lastL < 1e-5 && su - lastU < 1e-5) continue;
        outL.push_back(L.at(sl));
        outU.push_back(U.at(su));
        lastL = sl;
        lastU = su;
    }
    if (!outL.empty()) {  // son nokta tam giriş (kapanış)
        outL.back() = L.p.back();
        outU.back() = U.p.back();
        if (lastL < L.len - 1e-5) { outL.push_back(L.p.back()); outU.push_back(U.p.back()); }
    }
    // Karşılıklar çapraz düşünce (köşeli alt, yuvarlak üst) yukarıdaki sıralama köşe atlar: o zaman hepsini koruyan eşleme
    if (std::max(lostFrom(L.p, outL), lostFrom(U.p, outU)) > 0.002) alignRings(L, U, pairs, outL, outU);
}

// Kontur başka bir kapalı konturun içinde mi (iç kontur / matris)
bool nested(const Drawing2D &d, int id) {
    const Polyline2D &pl = d.items[size_t(id)];
    if (pl.pts.empty()) return false;
    const double a = std::fabs(pl.signedArea());
    for (int j = 0; j < int(d.items.size()); ++j) {
        const Polyline2D &o = d.items[size_t(j)];
        if (j == id || !(o.closed || o.isCircle) || o.pts.size() < 3) continue;
        if (std::fabs(o.signedArea()) <= a) continue;
        if (inside(o.pts, pl.pts.front())) return true;
    }
    return false;
}

std::vector<Seg> fitSegs(QPointF from, const std::vector<QPointF> &pts, double tol) {
    std::vector<QVector3D> p3;
    for (const QPointF &p : pts) p3.emplace_back(float(p.x()), float(p.y()), 0.f);
    FitOptions fo;
    fo.tolerance = tol;
    fo.minArcRadius = 0.05;
    std::vector<Seg> out;
    for (const FitSegment &f : fitPath(QVector3D(float(from.x()), float(from.y()), 0.f), p3, fo)) {
        Seg sg;
        sg.arc = f.kind != FitSegment::Line;
        sg.cw = f.kind == FitSegment::ArcCW;
        // float hesap gürültüsünü at (I0.00001 gibi): 0.0001'e 0.00003'ten yakınsa yuvarla
        auto snap = [](double v) { const double r = std::round(v * 1e4) / 1e4; return std::fabs(r - v) < 3e-5 ? r : v; };
        sg.center = QPointF(snap(f.center.x()), snap(f.center.y()));
        sg.end = QPointF(snap(f.end.x()), snap(f.end.y()));
        out.push_back(sg);
    }
    if (!out.empty() && !pts.empty()) out.back().end = pts.back();
    return out;
}

// 4 eksen: alt ve üst eşlenik noktalar, ikisinde de aynı anda doğru ya da yay olan parçalara ayrılır
bool fitOne(const std::vector<QPointF> &p, size_t i, size_t j, double tol, Seg &out) {
    out = Seg{false, true, p[j], {}};
    double off = 0;
    for (size_t k = i + 1; k < j; ++k) off = std::max(off, dist(closestOnSeg(p[i], p[j], p[k]), p[k]));
    if (off <= std::min(tol, 0.002) || j == i + 1) return true;
    if (j < i + 3) return false;
    // Üç noktadan daire
    const QPointF A = p[i], B = p[(i + j) / 2] - A, C = p[j] - A;
    const double dd = 2 * (B.x() * C.y() - B.y() * C.x());
    if (std::fabs(dd) < 1e-9) return false;
    const double b2 = QPointF::dotProduct(B, B), c2 = QPointF::dotProduct(C, C);
    const QPointF ctr = A + QPointF((C.y() * b2 - B.y() * c2) / dd, (B.x() * c2 - C.x() * b2) / dd);
    const double r = dist(ctr, A);
    if (r > 5000 || r < 0.01) return false;
    const bool cw = dd < 0;
    double sweep = 0;
    for (size_t k = i; k < j; ++k) {
        const QPointF u = p[k] - ctr, v = p[k + 1] - ctr;
        const double turn = std::atan2(u.x() * v.y() - u.y() * v.x(), QPointF::dotProduct(u, v)) * (cw ? -1 : 1);
        const QPointF mid = (p[k] + p[k + 1]) / 2 - ctr;
        if (turn < -1e-9 || std::fabs(dist(p[k + 1], ctr) - r) > tol || std::fabs(std::hypot(mid.x(), mid.y()) - r) > 2 * tol) return false;
        sweep += turn;
    }
    if (sweep > kPi) return false;
    out = Seg{true, cw, p[j], ctr};
    return true;
}
std::vector<DualSeg> fitDual(const std::vector<QPointF> &a, const std::vector<QPointF> &b, double tol) {
    std::vector<DualSeg> out;
    // İki profilde de aynı oranda ilerlemeli: tezgah iki parçayı aynı sürede bitirir
    const auto even = [&](size_t i, size_t j) {
        std::vector<double> la{0}, lb{0};
        for (size_t k = i + 1; k <= j; ++k) la.push_back(la.back() + dist(a[k - 1], a[k])), lb.push_back(lb.back() + dist(b[k - 1], b[k]));
        if (la.back() < 1e-6 || lb.back() < 1e-6) return j == i + 1 || (la.back() < 1e-6 && lb.back() < 1e-6);
        for (size_t k = 0; k < la.size(); ++k)
            if (std::fabs(la[k] / la.back() - lb[k] / lb.back()) * std::max(la.back(), lb.back()) > 0.05) return false;
        return true;
    };
    for (size_t i = 0; i + 1 < a.size();) {
        DualSeg best{Seg{false, true, a[i + 1], {}}, Seg{false, true, b[i + 1], {}}};
        size_t end = i + 1, miss = 0;
        for (size_t j = i + 2; j < a.size() && miss < 4; ++j) {
            DualSeg q;
            if (fitOne(a, i, j, tol, q.low) && fitOne(b, i, j, tol, q.up) && even(i, j)) best = q, end = j, miss = 0;
            else ++miss;
        }
        out.push_back(best);
        i = end;
    }
    return out;
}


// Üst halka: alt girişe en yakın noktadan başlar, aynı yönde döner, başladığı yerde biter
std::vector<QPointF> startNear(std::vector<QPointF> up, QPointF e, bool cw) {
    while (up.size() > 2 && dist(up.front(), up.back()) < 1e-6) up.pop_back();
    if ((area(up) < 0) != cw) std::reverse(up.begin(), up.end());
    size_t bi = 0;
    double bt = 0, bd = std::numeric_limits<double>::max();
    for (size_t i = 0; i < up.size(); ++i) {
        double t;
        const QPointF q = closestOnSeg(up[i], up[(i + 1) % up.size()], e, &t);
        if (dist(q, e) < bd) { bd = dist(q, e); bi = i; bt = t; }
    }
    const QPointF u0 = up[bi] + (up[(bi + 1) % up.size()] - up[bi]) * bt;
    std::vector<QPointF> uc{u0};
    for (size_t k = 1; k <= up.size(); ++k) {
        const QPointF &q = up[(bi + k) % up.size()];
        if (dist(q, uc.back()) > 1e-6) uc.push_back(q);
    }
    if (dist(uc.back(), u0) > 1e-6) uc.push_back(u0);
    else uc.back() = u0;
    return uc;
}

// Eşi belli noktalar (STEP yan yüzlerinden): yalnız giriş noktası araya katılır
void pairKnown(Cut &c, const Polyline2D &pl, QPointF entry, bool cw) {
    std::vector<QPointF> lo = pl.pts, up = pl.upper;
    if ((area(lo) < 0) != cw) std::reverse(lo.begin(), lo.end()), std::reverse(up.begin(), up.end());
    size_t at = 1;
    double bt = 0, bd = std::numeric_limits<double>::max();
    for (size_t i = 1; i < lo.size(); ++i) {
        double t;
        if (const double k = dist(closestOnSeg(lo[i - 1], lo[i], entry, &t), entry); k < bd - 1e-9) bd = k, at = i, bt = t;
    }
    const QPointF e = up[at - 1] + (up[at] - up[at - 1]) * bt;
    const auto put = [&c](QPointF a, QPointF b) {
        if (c.lower.empty() || dist(c.lower.back(), a) > 1e-5 || dist(c.upper.back(), b) > 1e-5) c.lower.push_back(a), c.upper.push_back(b);
    };
    put(entry, e);
    const size_t n = lo.size() - 1;  // son nokta ilkin aynısı
    for (size_t k = 0; k < n; ++k) put(lo[(at + k) % n], up[(at + k) % n]);
    put(entry, e);
    c.dual = fitDual(c.lower, c.upper, 0.012);
}

// Alt ve üst profil aynı sırada aynı tür parçalardan (doğru, yay) oluşuyorsa parça parça eşlenir: düz yüz düz, konik
// köşe konik kalır. Uymuyorsa noktalar en yakın karşılıklarıyla eşlenir.
void pairProfiles(Cut &c, const std::vector<QPointF> &lowerClosed, const std::vector<QPointF> &upper, bool cw, double tol, int shift) {
    std::vector<QPointF> up = startNear(upper, lowerClosed.front(), cw);
    const std::vector<Seg> a = fitSegs(lowerClosed.front(), std::vector<QPointF>(lowerClosed.begin() + 1, lowerClosed.end()), tol);
    std::vector<Seg> b = fitSegs(up.front(), std::vector<QPointF>(up.begin() + 1, up.end()), tol);
    if (shift && b.size() > 2 && !a.empty()) {
        // Giriş, üst şeklin sonraki düz kenarlarından birine alınır; kenardaki oranı alttaki girişle aynı kalır
        std::vector<QPointF> at;  // düz kenarlardaki yeni girişler; ilki şimdiki
        at.push_back(up.front());
        const double before = dist(a.size() > 1 ? a[a.size() - 2].end : a.back().end, lowerClosed.front()), after = dist(lowerClosed.front(), a.front().end);
        const double t = !a.front().arc && !a.back().arc && before + after > 1e-9 ? before / (before + after) : 0.5;
        for (size_t i = 1; i + 1 < b.size(); ++i)
            if (!b[i].arc) at.push_back(b[i - 1].end + (b[i].end - b[i - 1].end) * t);
        const int n = int(at.size());
        up = startNear(upper, at[size_t(((shift % n) + n) % n)], cw);
        b = fitSegs(up.front(), std::vector<QPointF>(up.begin() + 1, up.end()), tol);
    }
    bool same = !a.empty() && a.size() == b.size();
    for (size_t i = 0; same && i < a.size(); ++i) same = a[i].arc == b[i].arc && (!a[i].arc || a[i].cw == b[i].cw);
    if (same) {
        // İkiye bölünmüş daire: üstteki bölünme alttakiyle aynı açıda
        for (size_t i = 0; i + 1 < a.size(); ++i) {
            if (!a[i].arc || !a[i + 1].arc || dist(a[i].center, a[i + 1].center) > 0.02 || dist(b[i].center, b[i + 1].center) > 0.02) continue;
            const QPointF v = a[i].end - a[i].center;
            b[i].end = b[i].center + v * (dist(b[i].end, b[i].center) / std::max(1e-9, std::hypot(v.x(), v.y())));
        }
        QPointF p = lowerClosed.front(), q = up.front();
        c.lower = {p};
        c.upper = {q};
        for (size_t i = 0; i < a.size(); ++i) {
            c.dual.push_back({a[i], b[i]});
            const auto points = [](QPointF from, const Seg &s, int n, std::vector<QPointF> &out) {
                if (!s.arc) { out.push_back(s.end); return; }
                const double r = dist(from, s.center), a0 = std::atan2(from.y() - s.center.y(), from.x() - s.center.x());
                double w = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x()) - a0;
                if (s.cw) w = -w;
                while (w <= 1e-9) w += 2 * kPi;
                for (int k = 1; k < n; ++k) out.push_back(s.center + QPointF(std::cos(a0 + (s.cw ? -w : w) * k / n), std::sin(a0 + (s.cw ? -w : w) * k / n)) * r);
                out.push_back(s.end);
            };
            const int n = int(std::max(tessellateSegs(p, {a[i]}, 0.005).size(), tessellateSegs(q, {b[i]}, 0.005).size())) - 1;
            points(p, a[i], n, c.lower);
            points(q, b[i], n, c.upper);
            p = a[i].end;
            q = b[i].end;
        }
        return;
    }
    syncRings(lowerClosed, up, c.lower, c.upper);
    if (c.xyuv()) c.dual = fitDual(c.lower, c.upper, 0.012);
}

// Tam ölçülü konturu giriş noktasından başlatır (giriş kontur üzerinde), istenen yönde
std::vector<Seg> exactSegs(const Polyline2D &pl, QPointF entry, bool cw) {
    std::vector<Seg> segs;
    std::vector<QPointF> from{pl.pts.front()};
    for (const PathSeg2D &q : pl.exact) {
        segs.push_back(Seg{q.arc, q.cw, q.end, q.center});
        from.push_back(q.end);
    }
    if ((pl.signedArea() < 0) != cw) {
        std::vector<Seg> r;
        std::vector<QPointF> f{from.back()};
        for (size_t i = segs.size(); i-- > 0;) {
            Seg q = segs[i];
            q.end = from[i];
            q.cw = !q.cw;
            r.push_back(q);
            f.push_back(q.end);
        }
        segs = std::move(r);
        from = std::move(f);
    }
    // Girişin bulunduğu parça ikiye bölünür
    size_t at = 0;
    double bd = std::numeric_limits<double>::max();
    for (size_t i = 0; i < segs.size(); ++i) {
        const auto pts = tessellateSegs(from[i], {segs[i]}, 0.001);
        for (size_t k = 1; k < pts.size(); ++k)
            if (const double d = dist(closestOnSeg(pts[k - 1], pts[k], entry), entry); d < bd - 1e-9) bd = d, at = i;
    }
    std::vector<Seg> out;
    if (dist(entry, segs[at].end) > 1e-6) out.push_back(segs[at]);
    for (size_t k = 1; k < segs.size(); ++k) out.push_back(segs[(at + k) % segs.size()]);
    if (dist(entry, from[at]) > 1e-6) {
        Seg q = segs[at];
        q.end = entry;
        out.push_back(q);
    }
    if (!out.empty()) out.back().end = entry;
    return out;
}

}  // namespace

static std::vector<Cut> planBase(const Drawing2D &d, const Settings &s0, const std::vector<int> &items, QStringList *notes,
                      const std::map<int, QPointF> &starts) {
    const Settings &base = s0;
    std::vector<int> ids = items;
    if (ids.empty())
        for (int i = 0; i < int(d.items.size()); ++i) {
            const Settings &s = settingsFor(base, i);
            if (d.items[i].closed || d.items[i].isCircle || s.kind == CutKind::OnLine || s.openSide) ids.push_back(i);
        }

    std::vector<Cut> cuts;
    int skipped = 0, noUpper = 0, flat = 0;
    for (int id : ids) {
        if (id < 0 || id >= int(d.items.size())) continue;
        const std::shared_ptr<const Settings> own = base.own.count(id) || base.roles.count(id) ? std::make_shared<const Settings>(settingsFor(base, id)) : nullptr;
        const Settings &s = own ? *own : base;
        const bool online = s.kind == CutKind::OnLine;
        const Polyline2D &pl = d.items[id];
        const auto ov = starts.find(id);
        const auto en = base.entries.find(id);
        const bool picked = en != base.entries.end();
        Cut c;
        c.item = id;
        c.own = own;
        c.comp = !online;
        if (!pl.closed && !pl.isCircle) {
            // Açık çizgi: çizgi üstü (ofsetsiz) ya da seçilen yandan ofsetli. Uçtan giriş uzunluğu kadar dışarıdan başlar, öbür uçta aynı kadar devam eder.
            std::vector<QPointF> v;
            for (const QPointF &p : pl.pts)
                if (v.empty() || dist(v.back(), p) > 1e-6) v.push_back(p);
            if ((!online && !s.openSide) || v.size() < 2) { ++skipped; continue; }
            if (const QPointF *near = picked ? &en->second : ov != starts.end() ? &ov->second : nullptr; near && dist(*near, v.back()) < dist(*near, v.front())) std::reverse(v.begin(), v.end());
            QPointF t0 = v[1] - v[0], t1 = v.back() - v[v.size() - 2];
            t0 /= std::max(1e-9, std::hypot(t0.x(), t0.y()));
            t1 /= std::max(1e-9, std::hypot(t1.x(), t1.y()));
            c.open = true;
            c.comp = s.openSide != 0;
            c.rightComp = s.openSide == 2;
            c.entry = v.front();
            c.start = ov != starts.end() ? ov->second : v.front() - t0 * s.leadLen;
            c.finish = v.back() + t1 * s.leadLen;
            c.segs = fitSegs(c.entry, std::vector<QPointF>(v.begin() + 1, v.end()), s.tolerance);
            cuts.push_back(std::move(c));
            continue;
        }
        if (online && !s.skims.empty()) ++flat;
        // Başlangıç tarafı: dişi (ya da çizgi üstünde iç kontur) içeriden, erkek dışarıdan
        const bool die = online ? nested(d, id) || pl.isCircle : s.kind == CutKind::Die;
        // Telafi tarafı: saat yönünde giderken sağ taraf içeridir. Matriste tel içeride kalır.
        c.rightComp = (s.cw == die);
        if (pl.isCircle && pl.diameter > 0 && (s.axes != Axes::Xyuv || pl.upper.empty())) {
            const double r = pl.diameter * 0.5;
            double a = s.entryAngle * kPi / 180.0;
            if (picked && dist(en->second, pl.center) > 1e-6)
                a = std::atan2(en->second.y() - pl.center.y(), en->second.x() - pl.center.x());
            else if (ov != starts.end() && dist(ov->second, pl.center) > 1e-6)
                a = std::atan2(ov->second.y() - pl.center.y(), ov->second.x() - pl.center.x());
            c.entry = QPointF(pl.center.x() + r * std::cos(a), pl.center.y() + r * std::sin(a));
            if (ov != starts.end()) {
                c.start = ov->second;
            } else if (die) {
                c.start = pl.center;
            } else {
                c.start = pl.center + (c.entry - pl.center) * ((r + s.leadLen) / r);
            }
            c.segs = circleSegs(pl.center, r, c.entry, s.cw);
            // Pulsuz kesim: merkezden halka halka boşalt (telafisiz yol: telin merkezi)
            if (s.kind == CutKind::Die && s.noCore && s.axes != Axes::Step && pl.diameter <= s.noCoreMaxDia + 1e-9 && dist(c.start, pl.center) < 1e-6) {
                const double rEnd = r - s.offCut - s.offAdjust - s.noCoreAllowance;
                const double step = std::max(0.02, s.noCoreStep);
                QPointF u = (c.entry - pl.center) / r;
                std::vector<double> radii;
                if (rEnd > 0.02) {
                    for (double ri = step; ri < rEnd - 1e-6; ri += step) radii.push_back(ri);
                    radii.push_back(rEnd);
                }
                for (double ri : radii) {
                    const QPointF p0 = pl.center + u * ri;
                    c.rough.push_back(Seg{false, true, p0, {}});
                    const auto ring2 = circleSegs(pl.center, ri, p0, s.cw);
                    c.rough.insert(c.rough.end(), ring2.begin(), ring2.end());
                }
                if (!c.rough.empty()) c.rough.push_back(Seg{false, true, pl.center, {}});
                else if (notes) notes->push_back(QStringLiteral("Kontur %1: delik pulsuz kesim için çok küçük.").arg(id + 1));
            }
            c.finish = c.start;
            if (s.axes == Axes::Xyuv) ++noUpper;
            cuts.push_back(std::move(c));
            continue;
        }
        std::vector<QPointF> v = ring(pl);
        if (v.size() < 3) { ++skipped; continue; }
        const double a = area(v);
        if ((a < 0) != s.cw) std::reverse(v.begin(), v.end());  // istenen yöne çevir (cw: alan < 0)
        // Giriş: ağırlık merkezine en yakın kontur noktası. Başlangıç bu noktadan
        // içeri (matris) ya da dışarı (zımba) leadLen kadar.
        QPointF g(0, 0);
        for (const QPointF &p : v) g += p;
        g /= double(v.size());
        if (ov != starts.end()) g = ov->second;  // elle seçilen başlangıç: ona en yakın kontur noktasından gir
        if (picked) g = en->second;
        size_t bi = 0;
        double bt = 0, bd = std::numeric_limits<double>::max();
        QPointF best;
        for (size_t i = 0; i < v.size(); ++i) {
            double t;
            QPointF q = closestOnSeg(v[i], v[(i + 1) % v.size()], g, &t);
            const double dd = dist(q, g);
            if (dd < bd - 1e-5) { bd = dd; bi = i; bt = t; best = q; }  // eşit uzaklıkta hep ilki: ağızlı matrisin iki kesimi aynı yandan girer
        }
        // Delikten yaya giriliyorsa ve düz kenar da hemen hemen o kadar yakınsa düz kenardan gir (ERDKLP): iz ve bağ yeri kolay temizlenir
        if (!picked && ov != starts.end() && dist(v[bi], v[(bi + 1) % v.size()]) < 1) {
            const double limit = 1.1 * bd;
            double sd = std::numeric_limits<double>::max();
            const auto unit = [&](size_t i) {
                const QPointF u = v[(i + 1) % v.size()] - v[i % v.size()];
                const double l = std::hypot(u.x(), u.y());
                return l > 0 ? u / l : QPointF();
            };
            const auto straight = [&](size_t i, size_t j) { return QPointF::dotProduct(unit(i % v.size()), unit(j % v.size())) > 1 - 1e-9; };
            for (size_t i = 0; i < v.size(); ++i) {
                double t;
                if (dist(v[i], v[(i + 1) % v.size()]) < 1) continue;
                const QPointF q = closestOnSeg(v[i], v[(i + 1) % v.size()], g, &t);
                const double dd = dist(q, g);
                if ((t > 0.05 || straight(i, i + v.size() - 1)) && (t < 0.95 || straight(i, i + 1)) && dd <= limit && dd < sd - 1e-5) { sd = dd; bi = i; bt = t; best = q; }
            }
        }
        // Köşeden girmemek için kenarın ortasına yakın tut
        const QPointF a0 = v[bi], a1 = v[(bi + 1) % v.size()];
        if (!picked && ov == starts.end() && dist(a0, a1) > 1e-6 && (bt < 0.1 || bt > 0.9)) {
            bt = std::clamp(bt, 0.1, 0.9);
            best = a0 + (a1 - a0) * bt;
        }
        QPointF dir = a1 - a0;
        const double L = std::hypot(dir.x(), dir.y());
        QPointF nrm = L > 0 ? QPointF(dir.y() / L, -dir.x() / L) : QPointF(0, 1);  // yönün sağı
        // cw'de sağ taraf içeri. ccw'de sağ dışarı.
        QPointF inward = s.cw ? nrm : -nrm;
        const QPointF side = die ? inward : -inward;
        if (!pl.exact.empty()) {  // kirişin üstündeki nokta yayın tam üstüne taşınır
            QPointF from = pl.pts.front();
            double bestD = 1e18;
            QPointF on = best;
            for (const PathSeg2D &q : pl.exact) {
                if (q.arc) {
                    const QPointF v0 = best - q.center;
                    const double r = dist(from, q.center), l = std::hypot(v0.x(), v0.y());
                    if (l > 1e-9 && std::fabs(l - r) < 0.0015) {
                        const auto arc = tessellateSegs(from, {Seg{true, q.cw, q.end, q.center}}, 0.001);
                        for (size_t k = 1; k < arc.size(); ++k)
                            if (const double dd = dist(closestOnSeg(arc[k - 1], arc[k], best), best); dd < 1e-6 && dd < bestD) bestD = dd, on = q.center + v0 * (r / l);
                    }
                }
                from = q.end;
            }
            best = on;
        }
        c.entry = best;
        c.start = ov != starts.end() ? ov->second : best + side * s.leadLen;
        if (die && ov == starts.end() && !inside(v, c.start)) {
            c.start = best + side * std::min(s.leadLen, 0.4 * std::max(0.1, picked ? s.leadLen : bd));
            if (notes) notes->push_back(QStringLiteral("Kontur %1: başlangıç deliği için yer dar, giriş kısaltıldı.").arg(id + 1));
        }
        c.finish = c.start;
        // Kontur noktaları giriş noktasından başlayarak, giriş noktasında biter
        std::vector<QPointF> pts;
        for (size_t k = 1; k <= v.size(); ++k) {
            const QPointF &p = v[(bi + k) % v.size()];
            if (dist(p, best) > 1e-6) pts.push_back(p);
        }
        pts.push_back(best);
        if (s.axes == Axes::Xyuv && !pl.upper.empty()) {
            // 4 eksen: alt ve üst profil eşlenik noktalarla, doğru parçaları
            std::vector<QPointF> lc{best};
            lc.insert(lc.end(), pts.begin(), pts.end());
            if (pl.paired && !pl.upperShift && pl.upper.size() == pl.pts.size()) pairKnown(c, pl, best, s.cw);
            else pairProfiles(c, lc, pl.upper, s.cw, s.tolerance, pl.upperShift);
            if (c.xyuv()) {
                for (size_t k = 1; k < c.lower.size(); ++k) c.segs.push_back(Seg{false, true, c.lower[k], {}});
                cuts.push_back(std::move(c));
                continue;
            }
            c.lower.clear();
            c.upper.clear();
        } else if (s.axes == Axes::Xyuv) {
            ++noUpper;
        }
        c.segs = pl.exact.empty() ? fitSegs(best, pts, s.tolerance) : exactSegs(pl, best, s.cw);
        cuts.push_back(std::move(c));
    }
    if (skipped && notes)
        notes->push_back(base.kind == CutKind::OnLine ? QStringLiteral("%1 eleman kesilemedi (çok kısa).").arg(skipped)
                                : QStringLiteral("%1 açık çizgi kesilmedi (açık çizgi için \"Çizgi üstü\" seçin ya da kontur ayarından ofset yanını verin).").arg(skipped));
    if (noUpper && notes)
        notes->push_back(QStringLiteral("%1 konturun üst profili yok (dik duvar): 2 eksen kesilir.").arg(noUpper));
    if (flat && notes)
        notes->push_back(QStringLiteral("Çizgi üstü kesimde telafi olmadığı için yalnız 1. paso yazılır."));

    // Yay girişi: start -> A doğrusu, A -> entry kontura teğet çeyrek yay
    {
        for (Cut &c : cuts) {
            const Settings &s = c.of(base);
            if (!s.leadArc || c.segs.empty() || c.open || c.xyuv()) continue;
            const Seg &f = c.segs.front();
            QPointF t;
            if (f.arc) {
                const QPointF rv = c.entry - f.center;
                t = f.cw ? QPointF(rv.y(), -rv.x()) : QPointF(-rv.y(), rv.x());
            } else {
                t = f.end - c.entry;
            }
            const double tl = std::hypot(t.x(), t.y());
            const double dl = dist(c.start, c.entry);
            if (tl < 1e-9 || dl < 1e-6) continue;
            t /= tl;
            // yayın merkezi, kontura göre başlangıcın bulunduğu tarafta
            QPointF n(-t.y(), t.x());
            const QPointF toS = c.start - c.entry;
            if (n.x() * toS.x() + n.y() * toS.y() < 0) n = -n;
            const double R = std::min(s.leadArcR, 0.45 * dl);
            if (R < 0.01) continue;
            const QPointF C = c.entry + n * R;
            const QPointF A = C - t * R;
            // C etrafında A'dan entry'ye: entry'deki teğet t olmalı
            const QPointF re = c.entry - C;
            const bool ccw = (-re.y() * t.x() + re.x() * t.y()) > 0;
            c.lead = {Seg{false, true, A, {}}, Seg{true, !ccw, c.entry, C}};
        }
    }
    const Settings &s = base;

    std::vector<Cut> out;
    if (s.order == 1) {  // çizim sırası
        std::stable_sort(cuts.begin(), cuts.end(), [](const Cut &a, const Cut &b) { return a.item < b.item; });
        return cuts;
    }
    if (s.order == 2) {  // satır satır soldan sağa (Y yukarıdan aşağı, 1 mm tolerans)
        std::stable_sort(cuts.begin(), cuts.end(), [](const Cut &a, const Cut &b) {
            if (std::fabs(a.start.y() - b.start.y()) > 1.0) return a.start.y() > b.start.y();
            return a.start.x() < b.start.x();
        });
        return cuts;
    }
    // En yakın komşu sırası (sıfırdan başla)
    QPointF at(0, 0);
    while (!cuts.empty()) {
        size_t bi = 0;
        double bd = std::numeric_limits<double>::max();
        for (size_t i = 0; i < cuts.size(); ++i) {
            const double dd = dist(at, cuts[i].start);
            if (dd < bd) { bd = dd; bi = i; }
        }
        at = cuts[bi].finish;
        out.push_back(std::move(cuts[bi]));
        cuts.erase(cuts.begin() + long(bi));
    }
    if (s.order == 3) {  // elle sıra
        const auto rank = [&](const Cut &c) { return std::find(s.manual.begin(), s.manual.end(), c.item) - s.manual.begin(); };
        std::stable_sort(out.begin(), out.end(), [&](const Cut &a, const Cut &b) { return rank(a) < rank(b); });
    }
    return out;
}

namespace {
// Kapalı kontur d kadar büyütülür (eksi: küçültülür), köşeler keskin kalır
// Tam yaylı konturun (STEP) ofseti: yaylar yay kalır. Köşede yalnız iki doğru kesiştirilir; başka köşe varsa false.
bool growExact(Polyline2D &p, double d) {
    const double side = p.signedArea() > 0 ? 1 : -1;
    const size_t n = p.exact.size();
    struct Piece { QPointF a, b; };
    std::vector<Piece> o(n);
    QPointF from = p.pts.front();
    for (size_t i = 0; i < n; ++i) {
        const PathSeg2D &s = p.exact[i];
        if (s.arc) {
            const double r = dist(from, s.center), k = r + ((s.cw == (side < 0)) ? d : -d);
            if (r < 1e-6 || k < 1e-3) return false;
            o[i] = {s.center + (from - s.center) * (k / r), s.center + (s.end - s.center) * (k / r)};
        } else {
            const QPointF v = s.end - from;
            const double len = std::hypot(v.x(), v.y());
            if (len < 1e-6) return false;
            const QPointF out(v.y() / len * side * d, -v.x() / len * side * d);
            o[i] = {from + out, s.end + out};
        }
        from = s.end;
    }
    if (dist(from, p.pts.front()) > 1e-4) return false;
    for (size_t i = 0; i < n; ++i) {
        const size_t j = (i + 1) % n;
        if (dist(o[i].b, o[j].a) < 1e-4) {
            o[j].a = o[i].b;
            continue;
        }
        if (p.exact[i].arc || p.exact[j].arc) return false;
        const QPointF u = o[i].b - o[i].a, w = o[j].b - o[j].a;
        const double c = u.x() * w.y() - u.y() * w.x();
        if (std::fabs(c) < 1e-9) return false;
        const QPointF q = o[j].a - o[i].a, x = o[i].a + u * ((q.x() * w.y() - q.y() * w.x()) / c);
        o[i].b = o[j].a = x;
    }
    std::vector<Seg> segs;
    from = p.pts.front();
    for (size_t i = 0; i < n; ++i) {
        PathSeg2D &s = p.exact[i];
        const QPointF was = s.end - from, now = o[i].b - o[i].a;
        if (!s.arc && was.x() * now.x() + was.y() * now.y() <= 0) return false;  // kenar yok oldu
        from = s.end;
    }
    for (size_t i = 0; i < n; ++i) {
        p.exact[i].end = o[i].b;
        segs.push_back(Seg{p.exact[i].arc, p.exact[i].cw, o[i].b, p.exact[i].center});
    }
    p.pts = tessellateSegs(o[0].a, segs, 0.01);
    return true;
}

bool growItem(Polyline2D &p, double d) {
    if (p.isCircle) {
        p.diameter += 2 * d;
        if (p.diameter < 0.05) return false;
        const int n = std::max(72, int(p.pts.size()));
        p.pts.clear();
        for (int i = 0; i <= n; ++i) p.pts.emplace_back(p.center.x() + p.diameter / 2 * std::cos(2 * kPi * i / n), p.center.y() + p.diameter / 2 * std::sin(2 * kPi * i / n));
        return true;
    }
    if (!p.exact.empty()) {
        Polyline2D q = p;
        if (growExact(q, d)) {
            p = std::move(q);
            return true;
        }
        p.exact.clear();  // eski yaylar yeni ölçüye uymaz, noktalardan yeniden uydurulur
    }
    const QPointF first = p.pts.front();
    Clipper2Lib::PathD in;
    for (const QPointF &q : p.pts) in.emplace_back(q.x(), q.y());
    const bool flip = !Clipper2Lib::IsPositive(in);
    if (flip) std::reverse(in.begin(), in.end());
    const Clipper2Lib::PathsD out = Clipper2Lib::InflatePaths({in}, d, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, 20.0, 5);
    if (out.size() != 1 || out[0].size() < 3) return false;
    p.pts.clear();
    for (const auto &q : out[0]) p.pts.emplace_back(q.x, q.y);
    // Yön ve ilk nokta eskisi gibi kalsın: giriş yanı ağzınkiyle aynı seçilir
    if (flip) std::reverse(p.pts.begin(), p.pts.end());
    std::rotate(p.pts.begin(), std::min_element(p.pts.begin(), p.pts.end(), [&](QPointF a, QPointF b) { return dist(a, first) < dist(b, first); }), p.pts.end());
    p.pts.push_back(p.pts.front());
    return true;
}
}  // namespace

double partThickness(const Settings &s) {
    if (s.partHeight > 0.01) return s.partHeight;
    const double h = s.machine == Machine::Sodick ? std::fabs(s.tp - s.tn) : s.z2 - s.z1;
    return h > 0.5 ? h : 20;
}

double uniformTaper(const Polyline2D &p, double height) {
    if (!p.paired || p.upper.size() != p.pts.size() || p.pts.size() < 4 || height < 0.01) return 0;
    double lo = 1e18, hi = 0;
    for (size_t i = 1; i < p.pts.size(); ++i) {
        const QPointF a = p.pts[i] - p.pts[i - 1], b = p.upper[i] - p.upper[i - 1];
        const double la = std::hypot(a.x(), a.y()), lb = std::hypot(b.x(), b.y());
        if (la < 1e-3 || lb < 1e-3) return 0;                                                   // sivri / yuvarlak köşe: konik değil
        if (std::fabs(a.x() * b.y() - a.y() * b.x()) > 0.01 * la * lb + 0.006 * std::max(la, lb) || QPointF::dotProduct(a, b) < 0) return 0;  // burulmuş duvar
        const QPointF m = (p.upper[i] + p.upper[i - 1] - p.pts[i] - p.pts[i - 1]) / 2;
        const double d = (m.x() * a.y() - m.y() * a.x()) / la;  // gidişin sağına kayma
        const double s = p.signedArea() > 0 ? d : -d;           // artı: üst dışarıda
        lo = std::min(lo, s);
        hi = i == 1 ? s : std::max(hi, s);
    }
    if (hi - lo > 0.008 || std::fabs(hi + lo) / 2 < 0.002) return 0;
    const double deg = std::atan(-(hi + lo) / 2 / height) * 180 / kPi;
    return std::round(deg * 1000) / 1000;
}

double maxTaper(const Cut &c, double height) {
    double d = 0;
    for (size_t i = 0; c.xyuv() && i < c.lower.size(); ++i) d = std::max(d, dist(c.lower[i], c.upper[i]));
    return height > 0.01 ? std::atan(d / height) * 180 / kPi : 0;
}

double refPlane(const Settings &s, double height) {
    if (s.machine != Machine::Sodick) return 0.0;
    // İki düzlem parçanın iki yüzüyse alttaki parça altıdır; değilse parça tablada durur, TP tabladan ölçülür
    const double base = std::fabs(std::fabs(s.tp - s.tn) - height) < 0.01 ? std::min(s.tp, s.tn) : 0.0;
    return std::clamp(s.tp - base, 0.0, height);
}

bool setStepPlanes(Settings &s) {
    if (s.machine != Machine::Sodick) return false;
    const ContourSettings *step = s.axes == Axes::Step ? &s : nullptr;
    if (s.axes == Axes::Taper || s.axes == Axes::Xyuv) return false;
    for (const auto &[i, r] : s.roles) {
        if (s.own.count(i)) continue;
        if (r.axes == Axes::Taper || r.axes == Axes::Xyuv) return false;
        if (r.axes == Axes::Step) step = &s;  // ağız boyu programın
    }
    for (const auto &[i, c] : s.own) {
        if (c.axes == Axes::Taper || c.axes == Axes::Xyuv) return false;
        if (!step && c.axes == Axes::Step) step = &c;
    }
    const double h = partThickness(s);
    if (!step || step->landLen >= h - 0.01) return false;
    s.partHeight = h;
    s.tp = step->landBottom ? step->landLen : h - step->landLen;
    s.tn = step->landBottom ? h : 0;
    return true;
}

int contourNo(const std::vector<Cut> &cuts, int cut) {
    return int(std::count_if(cuts.begin(), cuts.begin() + std::min(cut + 1, int(cuts.size())), [](const Cut &c) { return !c.cont; }));
}

int skimCount(const Cut &c, const Settings &s) { return c.comp && !c.relief ? int(c.of(s).skims.size()) : 0; }

std::vector<Cut> plan(const Drawing2D &d, const Settings &all, const std::vector<int> &items, QStringList *notes, const std::map<int, QPointF> &starts) {
    std::vector<Cut> out;
    const double height = partThickness(all);
    const auto note = [&](const QString &t) { if (notes && !notes->contains(t)) notes->push_back(t); };
    // Sabit konik kesimde modelin açısı: kontur TP düzlemindeki ölçüsüyle alınır, açı modelden gelir
    Drawing2D cone;
    std::map<int, double> fromModel;
    for (int i = 0; i < int(d.items.size()); ++i) {
        const Polyline2D &p = d.items[size_t(i)];
        if (p.upper.empty() || (!items.empty() && std::find(items.begin(), items.end(), i) == items.end()) || settingsFor(all, i).axes != Axes::Taper) continue;
        const double a = uniformTaper(p, height);
        if (a == 0) {
            note(QStringLiteral("Kontur %1: açı her yerde aynı değil, sabit konik doğru kesmez. Duvarı 4 eksen seç.").arg(i + 1));
            continue;
        }
        if (cone.items.empty()) cone = d;
        Polyline2D &q = cone.items[size_t(i)];
        const double t = refPlane(all, height) / height;
        for (size_t k = 0; k < q.pts.size(); ++k) q.pts[k] += (p.upper[k] - p.pts[k]) * t;
        q.upper.clear();
        q.exact.clear();
        fromModel[i] = a;
        note(QStringLiteral("Kontur %1: konik açı modelden alındı, %2°.").arg(i + 1).arg(a, 0, 'g', 5));
    }
    std::vector<Cut> base = planBase(cone.items.empty() ? d : cone, all, items, notes, starts);
    for (Cut &c : base) {
        const Settings &s = c.of(all);
        if (s.axes == Axes::Taper) c.taper = fromModel.count(c.item) ? fromModel[c.item] : s.taperAngle;
        if (s.axes != Axes::Step || c.open) {
            out.push_back(std::move(c));
            continue;
        }
        // Kademeli: her kontur iki kesim. Boşluk konik, ağzın bittiği yerde tam ölçüde; ağız dik.
        const double a = std::fabs(s.taperAngle);
        if (s.kind != CutKind::Die || a < 1e-6 || s.landLen >= height - 0.01) {
            note(s.kind != CutKind::Die ? QStringLiteral("Ağızlı kesim yalnız dişi (matris) konturda yapılır, konturlar dik kesiliyor.")
                 : a < 1e-6             ? QStringLiteral("Konik açı 0: konturlar dik kesiliyor.")
                                        : QStringLiteral("Ağız boyu (%1 mm) parça kalınlığından (%2 mm) kısa olmalı, konturlar dik kesiliyor.").arg(s.landLen).arg(height));
            out.push_back(std::move(c));
            continue;
        }
        if (s.noCore) note(QStringLiteral("Ağızlı kesimde pulsuz boşaltma yapılmaz."));
        const double zl = s.landBottom ? s.landLen : height - s.landLen, angle = s.landBottom ? -a : a;
        const double grow = (zl - refPlane(s, height)) * std::tan(angle * kPi / 180) - std::max(0.0, s.landGap);
        Drawing2D one = d;
        std::vector<Cut> rel;
        if (c.item >= 0 && (std::fabs(grow) < 1e-9 || growItem(one.items[size_t(c.item)], grow))) {
            std::map<int, QPointF> st = starts;
            if (!one.items[size_t(c.item)].isCircle) st[c.item] = c.start;  // tel aynı delikte kalır
            rel = planBase(one, all, {c.item}, nullptr, st);
        }
        if (rel.size() != 1 || dist(rel[0].start, c.start) > 1e-6) {
            note(QStringLiteral("Kontur %1: konik boşluk için çok küçük, dik kesiliyor.").arg(c.item + 1));
            out.push_back(std::move(c));
            continue;
        }
        rel[0].taper = angle;
        rel[0].relief = true;
        c.cont = true;
        out.push_back(std::move(rel[0]));
        out.push_back(std::move(c));
    }
    return out;
}

Settings settingsFor(const Settings &s, int item) {
    Settings r = s;
    const auto it = s.own.find(item);
    if (it != s.own.end()) {
        static_cast<ContourSettings &>(r) = it->second;
    } else if (const auto role = s.roles.find(item); role != s.roles.end()) {
        r.kind = role->second.kind;
        r.axes = role->second.axes;
        r.taperAngle = role->second.taperAngle;
    }
    r.own.clear();
    r.roles.clear();
    return r;
}

double cutLength(const std::vector<Cut> &cuts) {
    double L = 0;
    for (const Cut &c : cuts) {
        QPointF p = c.entry;
        for (const Seg &s : c.segs) {
            if (!s.arc) {
                L += dist(p, s.end);
            } else {
                const double r = dist(p, s.center);
                double a0 = std::atan2(p.y() - s.center.y(), p.x() - s.center.x());
                double a1 = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x());
                double sw = s.cw ? a0 - a1 : a1 - a0;
                while (sw <= 1e-9) sw += 2 * kPi;
                L += r * sw;
            }
            p = s.end;
        }
    }
    return L;
}

std::vector<QPointF> tessellate(const Cut &c, double chordTol) { return tessellateSegs(c.entry, c.segs, chordTol); }

std::vector<QPointF> tessellateSegs(QPointF from, const std::vector<Seg> &segs, double chordTol) {
    std::vector<QPointF> out{from};
    QPointF p = from;
    for (const Seg &s : segs) {
        if (!s.arc) {
            out.push_back(s.end);
        } else {
            const double r = dist(p, s.center);
            double a0 = std::atan2(p.y() - s.center.y(), p.x() - s.center.x());
            double a1 = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x());
            double sw = s.cw ? a0 - a1 : a1 - a0;
            while (sw <= 1e-9) sw += 2 * kPi;
            const double step = r > chordTol ? 2 * std::acos(1 - chordTol / r) : sw;
            const int n = std::max(2, int(std::ceil(sw / std::max(step, 1e-3))));
            for (int i = 1; i <= n; ++i) {
                const double a = a0 + (s.cw ? -1 : 1) * sw * i / n;
                out.emplace_back(s.center.x() + r * std::cos(a), s.center.y() + r * std::sin(a));
            }
        }
        p = s.end;
    }
    return out;
}

namespace {

QString hLine(int n, double v, const QString &label) {
    QString s = QStringLiteral("H%1   = %2 %3 ").arg(n, 3, 10, QLatin1Char('0')).arg(v < 0 ? QLatin1Char('-') : QLatin1Char('+')).arg(std::fabs(v), 11, 'f', 4, QLatin1Char('0'));
    s += QStringLiteral("(%1)").arg(label).leftJustified(48, QLatin1Char(' '));
    return s;
}

// Konik açı komutu: pozitif açı = kesilen şekil alttan geniş. Şeklin içi saat yönünde giderken sağda
// kalır; alttan geniş için üst kılavuz şeklin içine yatar: saat yönünde G52 (sağ), tersinde G51 (sol).
QString taperCode(double a, bool fx, bool cw) {
    if (std::fabs(a) < 1e-6) return {};
    const bool right = (a > 0) == cw;
    return QStringLiteral("%1 A%2").arg(right ? QStringLiteral("G52") : QStringLiteral("G51"), fx ? numFx(std::fabs(a)) : num(std::fabs(a)));
}

QPointF uvOf(const Settings &s, QPointF lo, QPointF up) { return s.uvMode == 0 ? up - lo : up; }

// Mitsubishi: açı hareket satırında A ile. Artı: üst kılavuz gidiş yönüne göre sola yatar (taperFlip tersine çevirir).
QString taperWord(double a, bool cw, const Settings &s) {
    const bool right = (a > 0) == cw;
    return QStringLiteral(" A%1").arg(numFx(std::fabs(a) * (right != s.taperFlip ? -1 : 1)));
}

// Farklı koşulla kesilen konturlar: her koşul takımı kendi C / H numaralarını alır (ilki 1'den, sonrakiler 11, 21...)
struct Tech {
    const Settings *s = nullptr;
    QString key;
    bool comp = false;
};
struct Techs {
    std::vector<Tech> list;
    int stride = 10;
    static QString keyOf(const Settings &s) {
        QString k = QStringLiteral("%1|%2|%3|%4|%5|%6").arg(s.condApproach.simplified(), s.condCut.simplified()).arg(s.eCode).arg(s.feed).arg(s.offApproach).arg(s.offCut);
        for (const Pass &p : s.skims) k += QStringLiteral("|%1|%2|%3|%4").arg(p.cond.simplified()).arg(p.e).arg(p.feed).arg(p.off);
        return k;
    }
    Techs(const std::vector<Cut> &cuts, const Settings &s) {
        const QString main = keyOf(s);
        const auto put = [&](const Settings &q, bool comp) {
            const QString k = keyOf(q);
            auto it = std::find_if(list.begin(), list.end(), [&](const Tech &x) { return x.key == k; });
            if (it == list.end()) it = list.insert(list.end(), Tech{&q, k, false});
            it->comp |= comp;
            stride = std::max(stride, int(q.skims.size()) + 3);  // sonuncusu düşürmenin H'si
        };
        for (const Cut &c : cuts)
            if (keyOf(c.of(s)) == main) put(s, c.comp);
        for (const Cut &c : cuts) put(c.of(s), c.comp);
        if (list.empty()) put(s, false);
    }
    int base(const Settings &q) const {
        const QString k = keyOf(q);
        for (size_t i = 0; i < list.size(); ++i)
            if (list[i].key == k) return int(i) * stride;
        return 0;
    }
    QString name(int base, const Settings &s) const { return base == 0 ? s.opName : QStringLiteral("OP%1").arg(base / stride + 1); }
};

// Sodick hareket satırı
QString moveOf(const Seg &sg, QPointF p) {
    if (sg.arc)
        return QStringLiteral("%1 X%2 Y%3 I%4 J%5").arg(sg.cw ? QStringLiteral("G02") : QStringLiteral("G03"), num(sg.end.x()), num(sg.end.y()), num(sg.center.x() - p.x()), num(sg.center.y() - p.y()));
    return QStringLiteral("G01 X%1 Y%2").arg(num(sg.end.x()), num(sg.end.y()));
}
// Başında durulacak bölümün notu
QString dayNote(const Program &pr) {
    return std::any_of(pr.runs.begin(), pr.runs.end(), [](const Run &r) { return r.tab; }) ? QStringLiteral("(TUTMA BAGLARI)") : QStringLiteral("(GOBEK AYIRMA)");
}
// Aynı konturun tel kesilmeden süren son pasosu
int lastOf(const Program &pr, int i) {
    while (!pr.runs[size_t(i)].cutWire && i + 1 < int(pr.runs.size()) && pr.runs[size_t(i) + 1].plain && pr.runs[size_t(i) + 1].cut == pr.runs[size_t(i)].cut && !pr.runs[size_t(i) + 1].thread) ++i;
    return i;
}

QString postSodick(const std::vector<Cut> &cuts, const Settings &s, std::vector<NcMark> *marks, const Program *custom, const QString &note) {
    QStringList L;
    L << QStringLiteral("(1)") << QStringLiteral("(%1)").arg(s.programName) << QStringLiteral("()") << QStringLiteral("(SODICK-PEPS NC MM)")
      << QStringLiteral("(           ON OFF   IP HRP MAO     SV   V   SF C PIK CTRL  WK  WT  WS  WP   PC SK)");
    const bool ec = s.sodickStyle == 1;
    const Techs techs(cuts, s);
    const auto no = [](int k) { return QStringLiteral("%1").arg(k, 3, 10, QLatin1Char('0')); };
    for (size_t g = 0; g < techs.list.size(); ++g) {
        const Settings &q = *techs.list[g].s;
        const int b = int(g) * techs.stride;
        L << QStringLiteral("C%1   =   %2").arg(no(b), condLine(q.condApproach)) << QStringLiteral("C%1   =   %2").arg(no(b + 1), condLine(q.condCut));
        for (size_t k = 0; techs.list[g].comp && k < q.skims.size(); ++k) L << QStringLiteral("C%1   =   %2").arg(no(b + int(k) + 2), condLine(q.skims[k].cond));
    }
    L << QStringLiteral("()");
    const auto dropNo = [](int b, const Settings &q) { return b + int(q.skims.size()) + 2; };
    const auto dropH = [&](const Settings &q) {
        return ec && std::any_of(cuts.begin(), cuts.end(), [&](const Cut &c) { return c.of(s).tabs && canTab(c) && techs.base(c.of(s)) == techs.base(q); });
    };
    for (size_t g = 0; g < techs.list.size(); ++g) {
        const Settings &q = *techs.list[g].s;
        const int b = int(g) * techs.stride;
        const QString name = techs.name(b, s);
        L << hLine(b, q.offApproach, name + QStringLiteral("-APPROACH")) << hLine(b + 1, q.offCut + s.offAdjust, name + QStringLiteral("-CUT1"));
        for (size_t k = 0; techs.list[g].comp && k < q.skims.size(); ++k) L << hLine(b + int(k) + 2, q.skims[k].off + s.offAdjust, QStringLiteral("%1-CUT%2").arg(name).arg(k + 2));
        // Düşürmenin kendi H'si vardır (TRMN1: H003), tezgahta kaba ofsete dokunmadan değiştirilir
        if (dropH(q)) L << hLine(dropNo(b, q), s.dropOff < 0 ? q.offCut + s.offAdjust : s.dropOff, name + QStringLiteral("-DROP"));
    }
    L << QStringLiteral("()");
    // BSA: ilk kesilecek konturun değerleri başta, değerleri farklı kontur gelince kabasından önce yenilenir
    const auto aicLine = [](const QString &v) { return QStringLiteral("QAIC(2,1,%1)").arg(v); };
    QString aicNow;
    if (s.bsa) {
        for (size_t g = 0; g < techs.list.size() && aicNow.isEmpty(); ++g) aicNow = techs.list[g].s->aic;
        if (!aicNow.isEmpty()) L << aicLine(aicNow);
    }
    const bool bsa = !aicNow.isEmpty();
    const QString aicAll = s.aic.isEmpty() ? aicNow : s.aic;
    L << QStringLiteral("()");
    if (ec) {
        double total = 0;
        for (double m : (custom ? *custom : schedule(cuts, s)).minutes) total += m;
        L << QStringLiteral("(ESTIMATED CYCLE TIME %1 MINS)").arg(total, 0, 'f', 1);
    }
    int n = ec ? 1 : 10;
    int run = 0, seg = -1, pt = -1;  // yazılan satırın yeri (kaldığı yerden devam, simülasyon)
    auto N = [&](const QString &t) {
        if (marks) marks->push_back({n, run, seg, pt});
        L << QStringLiteral("N%1 %2").arg(n).arg(t);
        n += ec ? 1 : 10;
    };
    bool planesDone = false;
    const auto planes = [&] {
        if (planesDone) return;
        planesDone = true;
        // G74'te X Y alttaki (TN), U V üstteki (TP) düzlemdedir: EN66'da TP20.0 TN0.0
        const bool upFirst = s.dualFormat == 1 && s.tp < s.tn && std::any_of(cuts.begin(), cuts.end(), [](const Cut &q) { return q.xyuv(); });
        N(QStringLiteral("TP%1").arg(num(upFirst ? s.tn : s.tp)));
        N(QStringLiteral("TN%1").arg(num(upFirst ? s.tp : s.tn)));
    };
    N(QStringLiteral("G90"));
    N(QStringLiteral("T94"));
    if (ec && s.g54) N(QStringLiteral("G54"));
    if (!ec) {
        N(QStringLiteral("G54"));
        N(QStringLiteral("G00 X0.0 Y0.0"));
        planes();
    }
    if (!note.isEmpty()) N(QStringLiteral("(%1)").arg(note));
    bool first = true;
    // Tel takma: par20 biçiminde ilk konturda tel zaten takılıdır, deliğin yeri sıfırsa G00 yazılmaz
    bool opening = true;
    const auto threadAt = [&](QPointF p) {
        const bool bare = ec && opening;
        opening = false;
        if (!bare) N(QStringLiteral("M03"));
        if (!first) N(QStringLiteral("T90"));
        first = false;
        if (!bare || std::hypot(p.x(), p.y()) > 5e-6) N(QStringLiteral("G00 X%1 Y%2").arg(num(p.x()), num(p.y())));
        N(QStringLiteral("T91"));
        N(QStringLiteral("T94"));
    };
    // Dik kesimin açı telafisi: G41 / G42 satırında G52 (ya da G51), koşuldan sonra A, çıkışta A0.0 ve G50
    const auto tiltOf = [](const Settings &q, int k) { return k == 1 ? q.tiltCut : k >= 2 && size_t(k - 2) < q.skims.size() ? q.skims[size_t(k) - 2].tilt : 0.0; };
    const auto tiltWord = [](double a, bool cw) { return std::fabs(a) < 1e-6 ? QString() : taperCode(a, false, cw).section(QLatin1Char(' '), 0, 0) + QLatin1Char(' '); };
    const auto aicFor = [&](const Settings &q, int pass) {
        const QString v = q.aic.isEmpty() ? aicAll : q.aic;  // kendi değeri olmayan gözde programın değeri
        if (!bsa || pass != 1 || v == aicNow) return;
        aicNow = v;
        L << aicLine(aicNow);
    };
    // BSA her kaba kesimde QAIC ve G29 ile açılır, su kapanınca G149G249 ile biter; ince pasolarda yoktur (10X10, TRMN1)
    const auto aicOpen = [&](int pass) { if (bsa && pass == 1 && !aicNow.isEmpty()) N(QStringLiteral("G29")); };
    const auto aicClose = [&] {
        if (!bsa || aicNow.isEmpty()) return;
        N(QStringLiteral("G149G249"));
        aicNow.clear();
    };
    // Göz açıklaması; konik ve dik kesim ayrı FIG alır (14X30DD). İnce pasoların yazılışı (2ND, 3RD) örnekte yok, aynı kalıpla
    // Bağlı kesim REMAINS, bağın kesilmesi sıra sayısı olmadan CUT (ERDKLP)
    // Bağlı işte ince pasolar bağa kadar ileri geri kesilir: RECIPROCATE (TRMN1)
    enum class Fig { Full, Remains, Cut };
    const auto figure = [&](const Cut &c, int pass, Fig kind, bool tab = false) {
        if (!s.figNotes) return;
        if (tab && pass == 1) {
            N(QStringLiteral("( FIG-%1  CUT)").arg(int(&c - cuts.data()) + 1));
            return;
        }
        const QString nth = pass == 1 ? QStringLiteral("1ST") : pass == 2 ? QStringLiteral("2ND") : pass == 3 ? QStringLiteral("3RD") : QStringLiteral("%1TH").arg(pass);
        N(QStringLiteral("( FIG-%1  %2 %3)").arg(int(&c - cuts.data()) + 1).arg(nth, kind == Fig::Full ? QStringLiteral("ALL CIRCUMFERENCE") : kind == Fig::Remains ? (pass == 1 ? QStringLiteral("REMAINS") : QStringLiteral("RECIPROCATE")) : QStringLiteral("CUT")));
    };
    // Bilinen biçim: konturun k0..k1 pasoları, tel arada kesilmez
    const auto whole = [&](const Cut &c, int k0, int k1, bool stop) {
        const Settings &own = c.of(s);
        const int base = techs.base(own);
        const QString op = techs.name(base, s);
        const bool taper = !taperCode(c.taper, false, own.cw).isEmpty();
        seg = pt = -1;
        const bool uv = c.xyuv(), dual = uv && s.dualFormat == 0;
        const QString mode = uv ? QStringLiteral("4 AXIS") : taper ? QStringLiteral("TAPER") : QStringLiteral("2 AXIS");
        figure(c, k0, c.open ? Fig::Cut : Fig::Full);
        N(QStringLiteral("(%1 PROFILING OF %2-CUT%3)").arg(mode, op).arg(k0));
        planes();
        aicFor(own, k0);
        threadAt(c.start);  // ağızlı matriste de: konik kesimden sonra tel kesilir, aynı delikten yeniden takılır (14X30DD)
        // Konik de böyle açılır: girişte dik, konturda A, çıkışta yine dik (14X30DD)
        const auto tilt = [&](int k) { return taper ? c.taper : c.comp && !uv ? tiltOf(own, k) : 0.0; };
        aicOpen(k0);
        if (k0 == 1) N(QStringLiteral("T84"));
        auto emitSegs = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
            if (contour) seg = pt = -1;
            for (const Seg &sg : segs) {
                if (contour) pt = ++seg;
                N(moveOf(sg, p));
                p = sg.end;
            }
        };
        auto lineUV = [&](const QString &pre, QPointF lo, QPointF up) {
            const QPointF w = uvOf(s, lo, up);
            N(QStringLiteral("%1G01 X%2 Y%3 U%4 V%5").arg(pre, num(lo.x()), num(lo.y()), num(w.x()), num(w.y())));
        };
        // İki profil aynı satırda: solda TP düzlemi, sağda TN düzlemi (IntelliQvic çıktısındaki gibi)
        const bool topFirst = s.tp >= s.tn;
        const std::vector<QPointF> &left = topFirst ? c.upper : c.lower, &right = topFirst ? c.lower : c.upper;
        auto pair = [&](const Seg &a, QPointF pa, const Seg &b, QPointF pb) { N(moveOf(a, pa) + QStringLiteral(" : ") + moveOf(b, pb)); };
        auto pairTo = [&](QPointF a, QPointF b) { pair(Seg{false, true, a, {}}, a, Seg{false, true, b, {}}, b); };
        // Ofset açılıp kapanırken tel başlangıç noktasından 0.001 mm oynar
        const double dl = dist(c.start, c.entry);
        const QPointF nudge = dl > 1e-6 ? c.start + (c.entry - c.start) * (0.001 / dl) : c.start;
        if (!c.rough.empty() && k0 == 1) {  // pulsuz kesim: telafisiz boşaltma, kaba koşulla
            N(QStringLiteral("(NO CORE ROUGHING)"));
            N(QStringLiteral("C%1").arg(no(base + 1)));
            emitSegs(c.rough, c.start);
        }
        auto approach = [&](int k) {
            N(QStringLiteral("C%1").arg(no(base)));
            if (dual) {
                if (c.comp) {
                    N(QStringLiteral("%1 H%2").arg(c.rightComp ? QStringLiteral("G142") : QStringLiteral("G141"), no(base)));
                    pairTo(nudge, nudge);
                }
                pairTo(left.front(), right.front());
                return;
            }
            if (uv) N(QStringLiteral("G74"));
            if (c.comp) N(QStringLiteral("%1 %2H%3").arg(c.rightComp ? QStringLiteral("G42") : QStringLiteral("G41"), tiltWord(tilt(k), own.cw), no(base)));
            else if (taper) N(tiltWord(c.taper, own.cw).trimmed());
            if (uv) lineUV(QString(), c.lower.front(), c.upper.front());
            else if (c.lead.empty()) N(QStringLiteral("G01 X%1 Y%2").arg(num(c.entry.x()), num(c.entry.y())));
            else emitSegs(c.lead, c.start);
        };
        auto loop = [&](int k) {
            N(QStringLiteral("C%1").arg(no(base + k)));
            if (c.comp) N(QStringLiteral("H%1").arg(no(base + k)));
            const bool tilted = std::fabs(tilt(k)) > 1e-6;
            if (tilted) N(QStringLiteral("A%1").arg(num(std::fabs(tilt(k)))));
            const bool corner = s.corner > 0 && k == 1 && c.comp && !uv;
            if (corner) N(QStringLiteral("G104 X%1").arg(num(s.corner)));
            if (dual) {
                QPointF pa = left.front(), pb = right.front();
                for (const DualSeg &q : c.dual) {
                    ++pt;
                    const Seg &l = topFirst ? q.up : q.low, &w = topFirst ? q.low : q.up;
                    pair(l, pa, w, pb);
                    pa = l.end;
                    pb = w.end;
                }
            } else if (uv) {
                for (size_t i = 1; i < c.lower.size(); ++i) pt = int(i) - 1, lineUV(QString(), c.lower[i], c.upper[i]);
            } else {
                emitSegs(c.segs, c.entry, true);
            }
            seg = int(c.segs.size());
            ++pt;
            if (c.comp) N(QStringLiteral("H%1").arg(no(base)));
            if (tilted) N(QStringLiteral("A0.0"));
            const QPointF end = c.open ? c.finish : c.start;
            if (dual) {
                if (c.comp) {
                    pairTo(nudge, nudge);
                    N(QStringLiteral("G140"));
                    N(QStringLiteral("G01 X%1 Y%2").arg(num(end.x()), num(end.y())));
                } else {
                    pairTo(end, end);
                }
                return;
            }
            QString pre = c.comp ? QStringLiteral("G40 ") : QString();
            if (taper || tilted) pre += QStringLiteral("G50 ");
            if (uv) {
                // EN66 gibi: önce tel dikilir, sonra telafi ve 4 eksen kapanır; telafi 0.01 mm'lik hareketle bırakılır
                lineUV(QString(), end, end);
                if (c.comp) N(QStringLiteral("G40"));
                N(QStringLiteral("G75"));
                if (c.comp) {
                    N(QStringLiteral("G01 X%1 Y%2").arg(num(end.x()), num(end.y() - 0.01)));
                    N(QStringLiteral("G01 X%1 Y%2").arg(num(end.x()), num(end.y())));
                }
            } else {
                N(QStringLiteral("%1G01 X%2 Y%3").arg(pre, num(end.x()), num(end.y())));
            }
            if (corner) N(QStringLiteral("G105"));
        };
        // Bitirme pasoları: tel takılı kalır, basınçlı su kapalı (koşul tablolarındaki gibi yalnız kaba pasoda açık).
        for (int k = k0; k <= k1; ++k) {
            if (k > k0) {
                ++run;
                seg = pt = -1;
                figure(c, k, c.open ? Fig::Cut : Fig::Full);
                N(QStringLiteral("(%1 PROFILING OF %2-CUT%3)").arg(mode, op).arg(k));
            }
            approach(k);
            loop(k);
            if (k == 1) {
                N(QStringLiteral("T85"));
                aicClose();
                if (stop) N(QStringLiteral("M00"));  // göbek düştü
            }
        }
    };
    {
        // İş sırası schedule()'dan; bağ bırakılamayan ve bağsız konturlar bilinen biçimde
        const Program pr = custom ? *custom : schedule(cuts, s);
        // ERDKLP: her bağdan önce tel kesilir ve program durur (göbek tutulsun), bağ kesilince bir daha durur
        const auto stopBefore = [&](const Run &r) { return ec && r.tab && r.thread && r.pass == 1 && r.stop && !r.custom; };
        for (int i = 0; i < int(pr.runs.size()); ++i) {
            const Run &r = pr.runs[size_t(i)];
            const Cut &c = cuts[size_t(r.cut)];
            const Settings &own = c.of(s);
            const int base = techs.base(own);
            const bool taper = !taperCode(c.taper, false, r.cw).isEmpty();
            run = i;
            seg = pt = -1;
            // Tek gözde son ince paso tel takılıyken deliğe döner: bağ aynı telle kesilir (TRMN1)
            const bool same = i > 0 && stopBefore(r) && pr.runs[size_t(i) - 1].cut == r.cut && dist(pr.runs[size_t(i) - 1].out, r.from) < 1e-6;
            if (pr.day > 0 && i == pr.day) {
                if (!same) N(QStringLiteral("T90"));
                if (!stopBefore(r)) N(QStringLiteral("M00"));
                N(dayNote(pr));
                first = true;
            }
            if (r.phase == 2 && (i == 0 || pr.runs[size_t(i) - 1].phase != 2)) N(QStringLiteral("(INCE PASOLAR)"));
            if (r.plain) {
                const int last = lastOf(pr, i);
                whole(c, r.pass, pr.runs[size_t(last)].pass, r.stop);
                i = last;
                continue;
            }
            if (stopBefore(r) && !first && !same) {
                N(QStringLiteral("T90"));
                first = true;
            }
            // Bağın olduğu paso kontur bitmeden döner; göbek alındıktan sonraki ince pasolar tam turdur
            const bool remains = own.tabs && r.phase == 0 && !r.tab && !r.custom && !c.open && canTab(c);
            figure(c, r.pass, remains ? Fig::Remains : c.open || r.tab || r.custom ? Fig::Cut : Fig::Full, r.tab);
            aicFor(own, r.pass);
            if (stopBefore(r)) N(QStringLiteral("M00"));
            N(QStringLiteral("(%1 PROFILING OF %2-CUT%3%4)").arg(taper ? QStringLiteral("TAPER") : QStringLiteral("2 AXIS"), techs.name(base, s)).arg(r.pass).arg(r.tab ? QStringLiteral(" TAB") : QString()));
            planes();
            aicFor(own, r.pass);
            const double tilt = taper ? c.taper : tiltOf(own, r.pass);
            const bool tilted = std::fabs(tilt) > 1e-6;
            if (r.thread) {
                if (same) first = false;
                else threadAt(r.from);
                aicOpen(r.pass);
                if (r.pass == 1) N(QStringLiteral("T84"));  // basınçlı su yalnız kaba pasoda
            }
            const auto path = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
                for (const Seg &sg : segs) {
                    if (contour) pt = ++seg;
                    N(moveOf(sg, p));
                    p = sg.end;
                }
            };
            const bool direct = ec && r.tab && r.pass == 1;  // giriş yolu zaten açık: kesim koşulu baştan (ERDKLP)
            N(QStringLiteral("C%1").arg(no(base + (direct ? 1 : 0))));
            N(QStringLiteral("%1 %2H%3").arg(r.right ? QStringLiteral("G42") : QStringLiteral("G41"), tiltWord(tilt, r.cw), no(base)));
            if (r.lead.empty()) N(QStringLiteral("G01 X%1 Y%2").arg(num(r.on.x()), num(r.on.y())));
            else path(r.lead, r.from);
            if (!direct) N(QStringLiteral("C%1").arg(no(base + r.pass)));
            N(QStringLiteral("H%1").arg(no(direct && !r.custom && dropH(own) ? dropNo(base, own) : base + r.pass)));
            if (tilted) N(QStringLiteral("A%1").arg(num(std::fabs(tilt))));
            const bool corner = s.corner > 0 && r.pass == 1;
            if (corner) N(QStringLiteral("G104 X%1").arg(num(s.corner)));
            path(r.segs, r.on, true);
            seg = pt = int(r.segs.size());
            const bool stopOnCut = r.stop && (r.tab || r.custom);  // tel kesim yerindeyken durur
            if (stopOnCut) N(QStringLiteral("M00"));
            N(QStringLiteral("H%1").arg(no(base)));
            if (tilted) N(QStringLiteral("A0.0"));
            N(QStringLiteral("G40 %1G01 X%2 Y%3").arg(taper || tilted ? QStringLiteral("G50 ") : QString(), num(r.out.x()), num(r.out.y())));
            if (corner) N(QStringLiteral("G105"));
            if (r.pass == 1) {
                N(QStringLiteral("T85"));
                aicClose();
            }
            if (r.stop && !stopOnCut) N(QStringLiteral("M00"));
        }
    }
    aicClose();
    N(QStringLiteral("T90"));
    N(QStringLiteral("M02"));
    QString out;
    for (const QString &l : L) out += l + QStringLiteral(";\r\n");
    out += QStringLiteral("\r\n");
    return out;
}

// Mitsubishi FX30 (Furkan'ın 121.NC örneğine birebir): "%", "L/", H1 telafi, N0001'den ikişer,
// G92 ile başlangıç deliği, M20/M90 tel bağla, E koşul + F, M78 M80 M82 M84, G41/G42 ile girme,
// kontur, M01, G40 ile exitBack kadar geri, M21/M91 tel kes, G01 F200. başlangıca dön.
// Değişmeyen X/Y yazılmaz. Satır sonu boşlukları örnektekiyle aynı.
QString postMitsubishi(const std::vector<Cut> &cuts, const Settings &s, std::vector<NcMark> *marks, const Program *custom, const QString &note) {
    QStringList L;
    const bool anyUv = std::any_of(cuts.begin(), cuts.end(), [](const Cut &c) { return c.xyuv(); });
    L << QStringLiteral("%") << QStringLiteral("L/");
    const Techs techs(cuts, s);
    const bool anyTabs = std::any_of(cuts.begin(), cuts.end(), [&](const Cut &c) { return c.of(s).tabs; });
    for (size_t g = 0; g < techs.list.size(); ++g) {
        const Settings &q = *techs.list[g].s;
        const int b = int(g) * techs.stride;
        L << QStringLiteral("H%1=%2 ").arg(b + 1).arg(numFx(q.offCut + s.offAdjust));
        for (size_t k = 0; techs.list[g].comp && k < q.skims.size(); ++k) L << QStringLiteral("H%1=%2 ").arg(b + int(k) + 2).arg(numFx(q.skims[k].off + s.offAdjust));
    }
    int n = 1;
    int run = 0, seg = -1, pt = -1;  // yazılan satırın yeri (kaldığı yerden devam, simülasyon)
    auto N = [&](const QString &t) {
        if (marks) marks->push_back({n, run, seg, pt});
        L << QStringLiteral("N%1 %2").arg(n, 4, 10, QLatin1Char('0')).arg(t);
        n += 2;
    };
    double cx = std::numeric_limits<double>::quiet_NaN(), cy = cx;
    auto xy = [&](QPointF p) {
        QString t;
        if (!(std::fabs(p.x() - cx) < 5e-5)) t += QStringLiteral(" X") + numFx(p.x());
        if (!(std::fabs(p.y() - cy) < 5e-5)) t += QStringLiteral(" Y") + numFx(p.y());
        cx = p.x();
        cy = p.y();
        return t;
    };
    // 4 eksen: X Y her satırda, U V (üst kılavuz) her satırda
    auto xyuv = [&](QPointF lo, QPointF up) {
        const QPointF w = uvOf(s, lo, up);
        cx = lo.x();
        cy = lo.y();
        return QStringLiteral(" X%1 Y%2 U%3 V%4").arg(numFx(lo.x()), numFx(lo.y()), numFx(w.x()), numFx(w.y()));
    };
    N(QStringLiteral("G90 "));
    N(QStringLiteral("Z1=%1 Z2=%2 Z5=%3 ").arg(numFx(s.z1), numFx(s.z2), numFx(s.z5)));
    if (!note.isEmpty()) N(QStringLiteral("(%1)").arg(note));
    bool first = true;
    const auto whole = [&](const Cut &c, int k0, int k1, bool stop, bool keepWire) {
        const Settings &own = c.of(s);
        const int base = techs.base(own);
        const bool taper = std::fabs(c.taper) > 1e-6, word = taper && s.taperFormat == 0;
        seg = pt = -1;
        const bool uv = c.xyuv();
        if (!c.cont || k0 > 1) {
            if (!first) N(QStringLiteral("G00%1 ").arg(xy(c.start)));
            N(QStringLiteral("M20 "));
            N(QStringLiteral("M90 "));
        }
        if (first) {
            N(QStringLiteral("G92 X%1 Y%2 ").arg(numFx(c.start.x()), numFx(c.start.y())));
            cx = c.start.x();
            cy = c.start.y();
            N(anyUv ? QStringLiteral("(4-axis mode)") : taper ? QStringLiteral("(taper mode)") : QStringLiteral("(2-axis mode)"));
        }
        first = false;
        const auto conditions = [&](int k) {
            N(QStringLiteral("E%1 F%2 ").arg(k == 1 ? own.eCode : own.skims[size_t(k) - 2].e).arg(numFx(k == 1 ? own.feed : own.skims[size_t(k) - 2].feed)));
            if (k == 1) N(QStringLiteral("M78 M78"));
            N(QStringLiteral("M80 M82 M84"));
        };
        conditions(k0);
        // Çıkış: kapalı konturda girişten başlangıca doğru exitBack kadar geri; açık çizgide çizginin sonundan dışarı
        QPointF ex = c.entry, exUp = uv ? c.upper.front() : c.entry;
        const double dl = dist(c.start, c.entry);
        if (c.open) ex = c.finish;
        else if (dl > 1e-6) ex = c.entry + (c.start - c.entry) * (std::min(s.exitBack, dl) / dl);
        if (uv) exUp = ex + (c.upper.front() - c.lower.front());
        auto emitSegs = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
            if (contour) seg = pt = -1;
            for (const Seg &sg : segs) {
                if (contour) pt = ++seg;
                if (sg.arc) {
                    QString t = (sg.cw ? QStringLiteral("G02") : QStringLiteral("G03")) + xy(sg.end);
                    const double i = sg.center.x() - p.x(), j = sg.center.y() - p.y();
                    if (std::fabs(i) >= 5e-5) t += QStringLiteral(" I") + numFx(i);
                    if (std::fabs(j) >= 5e-5) t += QStringLiteral(" J") + numFx(j);
                    N(t + QStringLiteral(" "));
                } else {
                    N(QStringLiteral("G01%1 ").arg(xy(sg.end)));
                }
                p = sg.end;
            }
        };
        if (!c.rough.empty() && k0 == 1) {  // pulsuz kesim: telafisiz boşaltma
            N(QStringLiteral("(no core roughing)"));
            emitSegs(c.rough, c.start);
        }
        const QString comp = c.comp ? (c.rightComp ? QStringLiteral("G42 ") : QStringLiteral("G41 ")) : QString();
        auto loop = [&](int k) {
            cx = cy = std::numeric_limits<double>::quiet_NaN();  // telafi girişinde X ve Y ikisi de yazılır
            const QString hs = c.comp ? QStringLiteral(" H%1").arg(base + k) : QString();
            const QString as = word ? taperWord(c.taper, own.cw, s) : QString();
            if (taper && !word) N(taperCode(c.taper, true, own.cw) + QStringLiteral(" "));
            if (uv) {
                N(QStringLiteral("%1G01%2%3 ").arg(comp, xyuv(c.lower.front(), c.upper.front()), hs));
                for (size_t i = 1; i < c.lower.size(); ++i) pt = int(i) - 1, N(QStringLiteral("G01%1 ").arg(xyuv(c.lower[i], c.upper[i])));
                ++pt;
                return;
            }
            const QPointF first = c.lead.empty() ? c.entry : c.lead.front().end;
            N(QStringLiteral("%1G01%2%3%4 ").arg(comp, xy(first), as, hs));
            if (c.lead.size() > 1) emitSegs(std::vector<Seg>(c.lead.begin() + 1, c.lead.end()), first);
            emitSegs(c.segs, c.entry, true);
            seg = pt = int(c.segs.size());
        };
        QString exPre = c.comp ? QStringLiteral("G40 ") : QString();
        if (taper && !word) exPre += QStringLiteral("G50 ");
        auto exit = [&] {
            if (uv) N(QStringLiteral("%1G01%2 ").arg(exPre, xyuv(ex, exUp)));
            else N(QStringLiteral("%1G01%2%3 ").arg(exPre, xy(ex), word ? QStringLiteral(" A0.") : QString()));
        };
        for (int k = k0; k <= k1; ++k) {
            if (k > k0) {
                ++run;
                seg = pt = -1;
                conditions(k);
            }
            loop(k);
            if (k == 1 && s.sequence == Sequence::ByContour && !anyTabs) N(QStringLiteral("M01 "));  // gece sırasında isteğe bağlı durma yazılmaz
            exit();
            if (k == 1 && stop) N(QStringLiteral("M00 "));  // göbek düştü
        }
        if (keepWire) {  // ağız aynı telle kesilir: başlangıç deliğine dön
            N(QStringLiteral("G01%1 F200. ").arg(xy(c.start)));
            return;
        }
        N(QStringLiteral("M21 "));
        N(QStringLiteral("M91 "));
        if (uv) N(QStringLiteral("G01%1 F200. ").arg(xyuv(c.open ? c.finish : c.start, c.open ? c.finish : c.start)));
        else if (!c.open) N(QStringLiteral("G01%1 F200. ").arg(xy(c.start)));
    };
    {
        const Program pr = custom ? *custom : schedule(cuts, s);
        for (int i = 0; i < int(pr.runs.size()); ++i) {
            const Run &r = pr.runs[size_t(i)];
            const Cut &c = cuts[size_t(r.cut)];
            const Settings &own = c.of(s);
            const int base = techs.base(own);
            const bool taper = std::fabs(c.taper) > 1e-6, word = taper && s.taperFormat == 0;
            run = i;
            seg = pt = -1;
            if (pr.day > 0 && i == pr.day) {
                N(QStringLiteral("M00 "));
                N(dayNote(pr));
            }
            if (r.phase == 2 && (i == 0 || pr.runs[size_t(i) - 1].phase != 2)) N(QStringLiteral("(INCE PASOLAR)"));
            if (r.plain) {
                const int last = lastOf(pr, i);
                whole(c, r.pass, pr.runs[size_t(last)].pass, r.stop, !pr.runs[size_t(last)].cutWire);
                i = last;
                continue;
            }
            if (r.thread) {
                if (!first) N(QStringLiteral("G00%1 ").arg(xy(r.from)));
                N(QStringLiteral("M20 "));
                N(QStringLiteral("M90 "));
                if (first) {
                    N(QStringLiteral("G92 X%1 Y%2 ").arg(numFx(r.from.x()), numFx(r.from.y())));
                    N(taper ? QStringLiteral("(taper mode)") : QStringLiteral("(2-axis mode)"));
                }
                first = false;
            }
            const bool rough = r.pass == 1;
            N(QStringLiteral("E%1 F%2 ").arg(rough ? own.eCode : own.skims[size_t(r.pass) - 2].e).arg(numFx(rough ? own.feed : own.skims[size_t(r.pass) - 2].feed)));
            if (rough) N(QStringLiteral("M78 M78"));
            N(QStringLiteral("M80 M82 M84"));
            const auto path = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
                for (const Seg &sg : segs) {
                    if (contour) pt = ++seg;
                    if (sg.arc) {
                        QString t = (sg.cw ? QStringLiteral("G02") : QStringLiteral("G03")) + xy(sg.end);
                        const double ci = sg.center.x() - p.x(), cj = sg.center.y() - p.y();
                        if (std::fabs(ci) >= 5e-5) t += QStringLiteral(" I") + numFx(ci);
                        if (std::fabs(cj) >= 5e-5) t += QStringLiteral(" J") + numFx(cj);
                        N(t + QStringLiteral(" "));
                    } else {
                        N(QStringLiteral("G01%1 ").arg(xy(sg.end)));
                    }
                    p = sg.end;
                }
            };
            cx = cy = std::numeric_limits<double>::quiet_NaN();
            if (taper && !word) N(taperCode(c.taper, true, r.cw) + QStringLiteral(" "));
            const QPointF in = r.lead.empty() ? r.on : r.lead.front().end;
            N(QStringLiteral("%1 G01%2%3 H%4 ").arg(r.right ? QStringLiteral("G42") : QStringLiteral("G41"), xy(in), word ? taperWord(c.taper, r.cw, s) : QString()).arg(base + r.pass));
            if (r.lead.size() > 1) path(std::vector<Seg>(r.lead.begin() + 1, r.lead.end()), in);
            path(r.segs, r.on, true);
            seg = pt = int(r.segs.size());
            const bool stopOnCut = r.stop && (r.tab || r.custom);  // tel kesim yerindeyken durur
            if (stopOnCut) N(QStringLiteral("M00 "));
            N(QStringLiteral("G40 %1G01%2%3 ").arg(taper && !word ? QStringLiteral("G50 ") : QString(), xy(r.out), word ? QStringLiteral(" A0.") : QString()));
            if (r.stop && !stopOnCut) N(QStringLiteral("M00 "));
            if (!r.cutWire) continue;
            N(QStringLiteral("M21 "));
            N(QStringLiteral("M91 "));
        }
    }
    N(QStringLiteral("( Bearbeitungszeit: %1 min     )").arg((custom ? custom->nightMin + custom->dayMin : cutMinutes(cuts, s)), 6, 'f', 2));
    N(QStringLiteral("M02"));
    L << QStringLiteral("%");
    QString out;
    for (const QString &l : L) out += l + QStringLiteral("\r\n");
    return out;
}

}  // namespace

QJsonObject contourToJson(const ContourSettings &c) {
    QJsonArray skims;
    for (const Pass &p : c.skims) skims.append(QJsonObject{{"cond", p.cond}, {"e", p.e}, {"f", p.feed}, {"off", p.off}, {"a", p.tilt}});
    return {{"kind", int(c.kind)}, {"cw", c.cw}, {"c0", c.condApproach}, {"c1", c.condCut}, {"e", c.eCode}, {"f", c.feed}, {"h0", c.offApproach}, {"off", c.offCut}, {"a", c.tiltCut}, {"aic", c.aic}, {"skims", skims},
            {"alternate", c.alternate}, {"core", c.stopForCore}, {"lead", c.leadLen}, {"angle", c.entryAngle}, {"leadArc", c.leadArc}, {"leadR", c.leadArcR},
            {"noCore", c.noCore}, {"noCoreDia", c.noCoreMaxDia}, {"noCoreStep", c.noCoreStep}, {"noCoreAllow", c.noCoreAllowance}, {"side", c.openSide},
            {"axes", int(c.axes)}, {"taper", c.taperAngle}, {"land", c.landLen}, {"landGap", c.landGap}, {"landBottom", c.landBottom}, {"tabs", c.tabs}, {"tabLen", c.tabLen}, {"tabSkims", c.tabSkims}};
}

ContourSettings contourFromJson(const QJsonObject &o, const ContourSettings &base) {
    ContourSettings c = base;
    c.kind = CutKind(std::clamp(o.value("kind").toInt(int(c.kind)), 0, 2));
    c.cw = o.value("cw").toBool(c.cw);
    c.condApproach = o.value("c0").toString(c.condApproach);
    c.condCut = o.value("c1").toString(c.condCut);
    c.eCode = o.value("e").toInt(c.eCode);
    c.feed = o.value("f").toDouble(c.feed);
    c.offApproach = o.value("h0").toDouble(c.offApproach);
    c.offCut = o.value("off").toDouble(c.offCut);
    c.tiltCut = o.value("a").toDouble(c.tiltCut);
    c.aic = o.value("aic").toString(c.aic);
    if (o.contains("skims")) {
        c.skims.clear();
        for (const QJsonValue &v : o.value("skims").toArray()) {
            const QJsonObject p = v.toObject();
            c.skims.push_back({p.value("cond").toString(), p.value("e").toInt(), p.value("f").toDouble(), p.value("off").toDouble(), p.value("a").toDouble()});
        }
    }
    c.alternate = o.value("alternate").toBool(c.alternate);
    c.stopForCore = o.value("core").toBool(c.stopForCore);
    c.leadLen = o.value("lead").toDouble(c.leadLen);
    c.entryAngle = o.value("angle").toDouble(c.entryAngle);
    c.leadArc = o.value("leadArc").toBool(c.leadArc);
    c.leadArcR = o.value("leadR").toDouble(c.leadArcR);
    c.noCore = o.value("noCore").toBool(c.noCore);
    c.noCoreMaxDia = o.value("noCoreDia").toDouble(c.noCoreMaxDia);
    c.noCoreStep = o.value("noCoreStep").toDouble(c.noCoreStep);
    c.noCoreAllowance = o.value("noCoreAllow").toDouble(c.noCoreAllowance);
    c.openSide = std::clamp(o.value("side").toInt(c.openSide), 0, 2);
    c.axes = Axes(std::clamp(o.value("axes").toInt(int(c.axes)), 0, 3));
    c.taperAngle = o.value("taper").toDouble(c.taperAngle);
    c.landLen = o.value("land").toDouble(c.landLen);
    c.landGap = o.value("landGap").toDouble(c.landGap);
    c.landBottom = o.value("landBottom").toBool(c.landBottom);
    c.tabs = o.value("tabs").toBool(c.tabs);
    c.tabLen = o.value("tabLen").toDouble(c.tabLen);
    c.tabSkims = o.value("tabSkims").toBool(c.tabSkims);
    return c;
}

QString post(const std::vector<Cut> &cuts, const Settings &s, std::vector<NcMark> *marks, const Program *program, const QString &note) {
    if (marks) marks->clear();
    return s.machine == Machine::Sodick ? postSodick(cuts, s, marks, program, note) : postMitsubishi(cuts, s, marks, program, note);
}

// ---------------- koşul veritabanı ----------------

const CondPass *Recipe::pass(int cutNo) const {
    for (const CondPass &p : passes)
        if (p.cutNo == cutNo) return &p;
    return nullptr;
}

int Recipe::head() const {
    const QString t = (cutChar + QLatin1Char(' ') + nozzle).toLower();
    const auto has = [&t](const char *w) { return t.contains(QLatin1String(w)); };
    if (has("open-u") || has("upper away")) return 1;
    if (has("open-l") || has("open-d") || has("lower away")) return 2;
    if (has("open") || has("both away") || has("distanced")) return 3;
    if (has("close")) return 0;  // "STD" kafa değil koşul türüdür (Mitsubishi FXG'de kafa durumu yazmaz)
    switch (cutChar.isEmpty() ? 0 : nozzle.toInt()) {  // EdgeCAM Sodick tablosundaki kod
    case 1: return 0;
    case 2: return 2;
    case 3: return 1;
    case 4: return 3;
    default: return 4;
    }
}

QString Recipe::water() const {
    QStringList v;
    for (const QString &x : cutChar.split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (const QString q = x.trimmed(); !q.startsWith(QLatin1String("open"), Qt::CaseInsensitive) && !q.startsWith(QLatin1String("close"), Qt::CaseInsensitive)) v << q;
    return v.join(QStringLiteral(", "));
}

QString headName(int head) {
    switch (head) {
    case 0: return QStringLiteral("İki kafa parçaya yapışık");
    case 1: return QStringLiteral("Üst kafa havada");
    case 2: return QStringLiteral("Alt kafa havada");
    case 3: return QStringLiteral("İki kafa da havada");
    default: return QStringLiteral("Tabloda yazmıyor");
    }
}

QString Recipe::label() const {
    QString t = QStringLiteral("%1 paso").arg(cuts);
    if (!cutChar.isEmpty()) t += QStringLiteral(", ") + cutChar;
    if (!surface.isEmpty()) t += QStringLiteral(", ") + surface;
    if (ra > 0) t += QStringLiteral(" (Ra %1)").arg(ra, 0, 'g', 3);
    if (!tech.isEmpty()) t += QStringLiteral("  [%1]").arg(tech);
    return t;
}

std::vector<Recipe> loadRecipes(const QString &csvPath, QString *error) {
    std::vector<Recipe> out;
    QFile f(csvPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("Dosya açılamadı: %1").arg(csvPath);
        return out;
    }
    QTextStream in(&f);
    in.setEncoding(QStringConverter::Utf8);
    if (!in.readLine().startsWith(QLatin1String("FURCAM-TEL-KOSUL"))) {
        if (error) *error = QStringLiteral("FurCam tel koşul dosyası değil: %1").arg(csvPath);
        return out;
    }
    in.readLine();  // başlıklar
    while (!in.atEnd()) {
        const QStringList c = in.readLine().split(QLatin1Char(';'));
        if (c.size() < 19) continue;
        const int seq = c[0].toInt();
        if (out.empty() || out.back().seq != seq) {
            Recipe r;
            r.seq = seq;
            r.machine = c[1].simplified();
            r.tech = c[2];
            r.material = c[3];
            r.wireType = c[4].toInt();
            r.wireDia = c[5].toDouble();
            r.wire = c[6];
            r.thickness = c[7].toDouble();
            r.cuts = c[8].toInt();
            r.nozzle = c[9];
            r.cutChar = c[10];
            r.surface = c[11];
            r.ra = c[12].toDouble();
            if (c.size() > 22 && c[22].contains(QRegularExpression(QStringLiteral("[1-9]")))) r.aic = c[22].simplified().replace(QLatin1Char('|'), QLatin1Char(','));
            out.push_back(r);
        }
        CondPass p;
        p.cutNo = c[13].toInt();
        p.off = c[14].toDouble();
        p.h = c[15].toInt();
        p.e = c[16].toInt();
        p.feed = c[17].toDouble();
        p.cond = c[18].simplified();
        if (c.size() > 19) p.ints = c[19].simplified();
        if (c.size() > 21) {
            out.back().full = true;
            p.tilt = c[20].toDouble();
            const QStringList v = c[21].split(QLatin1Char(' '), Qt::SkipEmptyParts);  // "4 en-az en-çok ..", 99.9 bilinmiyor
            if (v.size() > 2 && v[2].toDouble() < 99) p.speed = (v[1].toDouble() + v[2].toDouble()) / 2;
        }
        out.back().passes.push_back(p);
    }
    for (Recipe &r : out)
        std::sort(r.passes.begin(), r.passes.end(), [](const CondPass &a, const CondPass &b) { return a.cutNo < b.cutNo; });
    if (out.empty() && error) *error = QStringLiteral("Dosyada koşul yok: %1").arg(csvPath);
    return out;
}

QString sodickCond(const QString &raw17) {
    const QStringList v = raw17.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (v.size() < 17) return raw17.simplified();
    auto I = [&](int i, int w) { return QStringLiteral("%1").arg(qRound(v[i].toDouble()), w, 10, QLatin1Char('0')); };
    const double sv = v[5].toDouble();
    QStringList o;
    o << I(0, 3) << I(1, 3) << I(2, 4) << I(3, 3) << I(4, 3)
      << QStringLiteral("%1%2").arg(sv < 0 ? QLatin1Char('-') : QLatin1Char('+')).arg(std::fabs(sv), 5, 'f', 1, QLatin1Char('0'))
      << QString::number(v[6].toDouble(), 'f', 1) << I(7, 4) << I(8, 1) << I(9, 3) << I(10, 4) << I(11, 3) << I(12, 3) << I(13, 3)
      << I(14, 3) << I(15, 4) << I(16, 2);
    return o.join(QLatin1Char(' '));
}

QString condLine(const QString &cond) {
    QStringList v = cond.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (v.size() < 17) return cond.simplified();
    v = v.mid(0, 17);
    while (v[16].size() > 2 && v[16].startsWith(QLatin1Char('0'))) v[16].remove(0, 1);
    return v.join(QLatin1Char(' '));
}

void applyRecipe(const Recipe &r, Settings &s) {
    s.skims.clear();
    s.aic = r.aic;
    s.tiltCut = 0;  // önceki koşulun değeriydi
    const bool sodick = s.machine == Machine::Sodick;
    if (const CondPass *a = r.pass(100); a && sodick) {
        s.condApproach = sodickCond(a->cond);
        s.offApproach = a->off;
    }
    for (const CondPass &p : r.passes) {
        if (p.cutNo == 100 || p.cutNo < 1) continue;
        if (p.cutNo == 1) {
            s.condCut = sodickCond(p.cond);
            s.offCut = p.off;
            if (sodick) {
                s.tiltCut = p.tilt;
                if (const double h = partThickness(s); p.speed > 0 && h > 0) s.areaRate = p.speed * h;
            } else {
                s.eCode = p.e;
                s.feed = p.feed;
            }
        } else {
            Pass k;
            k.cond = sodickCond(p.cond);
            k.e = p.e;
            k.feed = sodick && p.speed > 0 ? p.speed : p.feed;  // Sodick'te yalnız süre için
            if (sodick) k.tilt = p.tilt;
            k.off = p.off;
            s.skims.push_back(k);
        }
    }
}

// ---------------- STL'den tel profili ----------------

std::vector<std::vector<QPointF>> sliceMesh(const Mesh &mesh, double z, bool onPlaneAbove) {
    // Üçgen-düzlem kesişim parçaları. Düzlemdeki köşeler (1e-5 içinde) onPlaneAbove'a göre üstte ya da altta
    // sayılır: parçanın tam alt yüzünde altta, tam üst yüzünde üstte sayınca kapak üçgenleri kesit vermez,
    // duvar üçgenlerinin düzlemdeki kenarı kesit olur.
    struct P { double x, y; };
    std::vector<std::pair<P, P>> segs;
    for (const Triangle &t : mesh.triangles) {
        double d[3];
        for (int i = 0; i < 3; ++i) {
            d[i] = double(t.v[i].z()) - z;
            if (std::fabs(d[i]) < 1e-5) d[i] = 0;
        }
        P pts[2];
        int k = 0;
        for (int i = 0; i < 3 && k < 2; ++i) {
            const int j = (i + 1) % 3;
            const bool ai = onPlaneAbove ? d[i] >= 0 : d[i] > 0, aj = onPlaneAbove ? d[j] >= 0 : d[j] > 0;
            if (ai == aj) continue;
            const double u = d[i] / (d[i] - d[j]);
            pts[k++] = {t.v[i].x() + u * (t.v[j].x() - t.v[i].x()), t.v[i].y() + u * (t.v[j].y() - t.v[i].y())};
        }
        if (k == 2 && std::hypot(pts[0].x - pts[1].x, pts[0].y - pts[1].y) > 1e-9) segs.push_back({pts[0], pts[1]});
    }
    // Uçları birleştir (1e-5 mm ızgarası)
    auto key = [](const P &p) { return (long long)(std::llround(p.x * 1e5)) * 1000003LL ^ (long long)(std::llround(p.y * 1e5)); };
    std::unordered_multimap<long long, size_t> ends;
    for (size_t i = 0; i < segs.size(); ++i) {
        ends.emplace(key(segs[i].first), i);
        ends.emplace(key(segs[i].second), i);
    }
    std::vector<bool> used(segs.size(), false);
    std::vector<std::vector<QPointF>> loops;
    for (size_t s0 = 0; s0 < segs.size(); ++s0) {
        if (used[s0]) continue;
        used[s0] = true;
        std::vector<QPointF> loop{QPointF(segs[s0].first.x, segs[s0].first.y)};
        P cur = segs[s0].second;
        const long long startKey = key(segs[s0].first);
        for (size_t guard = 0; guard < segs.size() + 2; ++guard) {
            loop.emplace_back(cur.x, cur.y);
            const long long kc = key(cur);
            if (kc == startKey) break;
            size_t next = SIZE_MAX;
            auto r = ends.equal_range(kc);
            for (auto it = r.first; it != r.second; ++it)
                if (!used[it->second]) { next = it->second; break; }
            if (next == SIZE_MAX) break;
            used[next] = true;
            cur = key(segs[next].first) == kc ? segs[next].second : segs[next].first;
        }
        if (loop.size() < 4 || dist(loop.front(), loop.back()) > 1e-3) continue;
        loop.pop_back();
        // Doğrusal ara noktaları at
        std::vector<QPointF> clean;
        const size_t m = loop.size();
        for (size_t i = 0; i < m; ++i) {
            const QPointF &a = loop[(i + m - 1) % m], &b = loop[i], &c = loop[(i + 1) % m];
            const QPointF ab = b - a, bc = c - b;
            const double cr = ab.x() * bc.y() - ab.y() * bc.x();
            const double la = std::hypot(ab.x(), ab.y()), lc = std::hypot(bc.x(), bc.y());
            if (la < 1e-7) continue;
            if (std::fabs(cr) <= 1e-7 * la * lc + 1e-12 && (ab.x() * bc.x() + ab.y() * bc.y()) > 0) continue;
            clean.push_back(b);
        }
        if (clean.size() >= 3) loops.push_back(std::move(clean));
    }
    return loops;
}

namespace {
QPointF centroid(const std::vector<QPointF> &v) {
    double a = 0, cx = 0, cy = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        const QPointF &p = v[i], &q = v[(i + 1) % v.size()];
        const double c = p.x() * q.y() - q.x() * p.y();
        a += c;
        cx += (p.x() + q.x()) * c;
        cy += (p.y() + q.y()) * c;
    }
    if (std::fabs(a) < 1e-12) return v.empty() ? QPointF() : v.front();
    return QPointF(cx / (3 * a), cy / (3 * a));
}
// p'nin kapalı çokgene uzaklığı
double distToRing(const std::vector<QPointF> &v, QPointF p) {
    double d = std::numeric_limits<double>::max();
    for (size_t i = 0; i < v.size(); ++i) d = std::min(d, dist(closestOnSeg(v[i], v[(i + 1) % v.size()], p), p));
    return d;
}
}  // namespace

bool drawingFromMesh(const Mesh &mesh, Drawing2D &out, double *height, QString *error) {
    out = Drawing2D();
    const Bounds b = mesh.bounds();
    if (mesh.empty() || !b.valid) {
        if (error) *error = QStringLiteral("Model boş.");
        return false;
    }
    const double h = double(b.max.z() - b.min.z());
    if (height) *height = h;
    if (h < 0.01) {
        if (error) *error = QStringLiteral("Modelin kalınlığı yok (Z aralığı %1 mm).").arg(h, 0, 'f', 3);
        return false;
    }
    const auto lo = sliceMesh(mesh, double(b.min.z()), false);
    const auto hi = sliceMesh(mesh, double(b.max.z()), true);
    if (lo.empty()) {
        if (error) *error = QStringLiteral("Modelin altında kapalı kesit bulunamadı (model kapalı mı?).");
        return false;
    }
    std::vector<bool> usedHi(hi.size(), false);
    for (const auto &loop : lo) {
        Polyline2D pl;
        pl.closed = true;
        pl.pts = loop;
        pl.pts.push_back(loop.front());
        pl.layer = QStringLiteral("STL");
        // Üst kesitten eşini bul: ağırlık merkezi en yakın, alanı benzer
        const QPointF g = centroid(loop);
        const double a = std::fabs(area(loop));
        int best = -1;
        double bd = std::numeric_limits<double>::max();
        for (size_t j = 0; j < hi.size(); ++j) {
            if (usedHi[j]) continue;
            const double aj = std::fabs(area(hi[j]));
            if (aj < a * 0.2 || aj > a * 5) continue;
            const double dd = dist(centroid(hi[j]), g);
            if (dd < bd) { bd = dd; best = int(j); }
        }
        if (best >= 0) {
            double dev = 0;
            for (const QPointF &p : loop) dev = std::max(dev, distToRing(hi[size_t(best)], p));
            for (const QPointF &p : hi[size_t(best)]) dev = std::max(dev, distToRing(loop, p));
            QPointF mn, mx;
            pl.bounds(mn, mx);
            if (bd < 0.5 * std::max(mx.x() - mn.x(), mx.y() - mn.y())) {
                usedHi[size_t(best)] = true;
                if (dev > 0.002) {
                    pl.upper = hi[size_t(best)];
                    pl.upper.push_back(pl.upper.front());
                }
            }
        }
        // Dik daire: bütün noktalar merkezden aynı uzaklıkta
        if (pl.upper.empty() && loop.size() >= 12) {
            double rmin = 1e18, rmax = 0;
            for (const QPointF &p : loop) {
                const double r = dist(p, g);
                rmin = std::min(rmin, r);
                rmax = std::max(rmax, r);
            }
            if (rmax - rmin < std::max(0.002, rmax * 0.002)) {
                pl.isCircle = true;
                pl.center = g;
                pl.diameter = rmin + rmax;
            }
        }
        out.items.push_back(std::move(pl));
    }
    out.name = mesh.name;
    return true;
}

// ============================================================================
// Proje dosyası
// ============================================================================
namespace {
constexpr char kTelMagic[] = "FURCAMTL";
constexpr qint32 kTelVersion = 1;
QJsonArray ptsJson(const std::vector<QPointF> &v) {
    QJsonArray a;
    for (const QPointF &p : v) { a.append(p.x()); a.append(p.y()); }
    return a;
}
std::vector<QPointF> ptsFrom(const QJsonValue &v) {
    const QJsonArray a = v.toArray();
    std::vector<QPointF> out;
    out.reserve(size_t(a.size() / 2));
    for (int i = 0; i + 1 < a.size(); i += 2) out.emplace_back(a[i].toDouble(), a[i + 1].toDouble());
    return out;
}
}  // namespace

QJsonObject drawingToJson(const Drawing2D &d) {
    QJsonArray items;
    for (const Polyline2D &p : d.items) {
        QJsonObject o{{"closed", p.closed}, {"pts", ptsJson(p.pts)}};
        if (p.isCircle) {
            o["circle"] = true;
            o["center"] = QJsonArray{p.center.x(), p.center.y()};
            o["dia"] = p.diameter;
        }
        if (!p.upper.empty()) o["upper"] = ptsJson(p.upper);
        if (p.paired) o["paired"] = true;
        if (p.upperShift) o["upperShift"] = p.upperShift;
        if (!p.exact.empty()) {
            QJsonArray e;
            for (const PathSeg2D &s : p.exact)
                for (double v : {s.arc ? s.cw ? 2.0 : 3.0 : 1.0, s.end.x(), s.end.y(), s.center.x(), s.center.y()}) e.append(v);
            o["exact"] = e;
        }
        if (!p.layer.isEmpty()) o["layer"] = p.layer;
        items.append(o);
    }
    return QJsonObject{{"name", d.name}, {"items", items}};
}

Drawing2D drawingFromJson(const QJsonObject &o) {
    Drawing2D d;
    d.name = o.value("name").toString();
    for (const QJsonValue &v : o.value("items").toArray()) {
        const QJsonObject it = v.toObject();
        Polyline2D p;
        p.closed = it.value("closed").toBool();
        p.pts = ptsFrom(it.value("pts"));
        p.isCircle = it.value("circle").toBool();
        if (p.isCircle) {
            const QJsonArray c = it.value("center").toArray();
            p.center = QPointF(c.at(0).toDouble(), c.at(1).toDouble());
            p.diameter = it.value("dia").toDouble();
        }
        p.upper = ptsFrom(it.value("upper"));
        p.upperShift = it.value("upperShift").toInt();
        p.paired = it.value("paired").toBool() && p.upper.size() == p.pts.size();
        const QJsonArray e = it.value("exact").toArray();
        for (int i = 0; i + 4 < e.size(); i += 5)
            p.exact.push_back({e[i].toInt() > 1, e[i].toInt() == 2, QPointF(e[i + 1].toDouble(), e[i + 2].toDouble()), QPointF(e[i + 3].toDouble(), e[i + 4].toDouble())});
        if (p.pts.empty()) p.exact.clear();
        p.layer = it.value("layer").toString();
        d.items.push_back(std::move(p));
    }
    return d;
}

bool saveProjectFile(const QString &path, const ProjectFile &p, QString *error) {
    QJsonObject o = p.state;
    o["program"] = QStringLiteral("FurCam Tel Erozyon");
    o["drawing"] = drawingToJson(p.drawing);
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly)) {
        QDataStream out(&f);
        out.writeRawData(kTelMagic, 8);
        out << kTelVersion << qCompress(QJsonDocument(o).toJson(QJsonDocument::Compact), 6);
        if (out.status() == QDataStream::Ok && f.commit()) return true;
    }
    if (error) *error = QStringLiteral("Dosya yazılamadı: %1").arg(path);
    return false;
}

bool loadProjectFile(const QString &path, ProjectFile &p, QString *error) {
    auto fail = [error](const QString &t) {
        if (error) *error = t;
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Dosya açılamadı: %1").arg(path));
    QDataStream in(&f);
    char magic[8];
    if (in.readRawData(magic, 8) != 8 || QByteArray(magic, 8) != QByteArray(kTelMagic, 8)) return fail(QStringLiteral("Bu dosya bir FurCam Tel Erozyon projesi değil."));
    qint32 ver = 0;
    QByteArray z;
    in >> ver >> z;
    if (ver > kTelVersion) return fail(QStringLiteral("Proje daha yeni bir FurCam sürümüyle kaydedilmiş (biçim %1). Programı güncelleyin.").arg(ver));
    const QJsonDocument doc = QJsonDocument::fromJson(qUncompress(z));
    if (!doc.isObject()) return fail(QStringLiteral("Proje dosyası bozuk."));
    p.state = doc.object();
    p.drawing = drawingFromJson(p.state.take("drawing").toObject());
    return true;
}

}  // namespace wire
