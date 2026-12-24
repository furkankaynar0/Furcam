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
    const double t = std::max(0.1, s.z2 - s.z1);
    const double L = cutLength(cuts);
    double m = s.areaRate > 0 ? L * t / s.areaRate : 0.0, skimL = L;
    for (const Cut &c : cuts)
        if (c.relief) skimL -= cutLength({c});  // konik boşlukta ince paso yok
    for (const Pass &p : s.skims)  // bitirme pasoları: F mm/dk kabul edilir
        if (p.feed > 0) m += skimL / p.feed;
    return m;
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

// Alt (entry'den başlayan, aynı yönde) ve üst halkayı eşle: köşeler iki taraftan da korunur,
// üst parametre hep ileri gider (tel bükülmez).
void syncRings(const std::vector<QPointF> &lowerClosed, std::vector<QPointF> up, bool cw, std::vector<QPointF> &outL, std::vector<QPointF> &outU) {
    while (up.size() > 2 && dist(up.front(), up.back()) < 1e-6) up.pop_back();
    if ((area(up) < 0) != cw) std::reverse(up.begin(), up.end());
    // üstte alt girişe en yakın noktadan başla
    const QPointF e = lowerClosed.front();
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

static std::vector<Cut> planBase(const Drawing2D &d, const Settings &s, const std::vector<int> &items, QStringList *notes,
                      const std::map<int, QPointF> &starts) {
    const bool online = s.kind == CutKind::OnLine;
    std::vector<int> ids = items;
    if (ids.empty())
        for (int i = 0; i < int(d.items.size()); ++i)
            if (d.items[i].closed || d.items[i].isCircle || online) ids.push_back(i);

    std::vector<Cut> cuts;
    int skipped = 0, noUpper = 0;
    for (int id : ids) {
        if (id < 0 || id >= int(d.items.size())) continue;
        const Polyline2D &pl = d.items[id];
        const auto ov = starts.find(id);
        Cut c;
        c.item = id;
        c.comp = !online;
        if (!pl.closed && !pl.isCircle) {
            // Açık çizgi: yalnız çizgi üstü kesimde. Uçtan giriş uzunluğu kadar dışarıdan başlar, öbür uçta aynı kadar devam eder.
            std::vector<QPointF> v;
            for (const QPointF &p : pl.pts)
                if (v.empty() || dist(v.back(), p) > 1e-6) v.push_back(p);
            if (!online || v.size() < 2) { ++skipped; continue; }
            if (ov != starts.end() && dist(ov->second, v.back()) < dist(ov->second, v.front())) std::reverse(v.begin(), v.end());
            QPointF t0 = v[1] - v[0], t1 = v.back() - v[v.size() - 2];
            t0 /= std::max(1e-9, std::hypot(t0.x(), t0.y()));
            t1 /= std::max(1e-9, std::hypot(t1.x(), t1.y()));
            c.open = true;
            c.entry = v.front();
            c.start = ov != starts.end() ? ov->second : v.front() - t0 * s.leadLen;
            c.finish = v.back() + t1 * s.leadLen;
            c.segs = fitSegs(c.entry, std::vector<QPointF>(v.begin() + 1, v.end()), s.tolerance);
            cuts.push_back(std::move(c));
            continue;
        }
        // Başlangıç tarafı: dişi (ya da çizgi üstünde iç kontur) içeriden, erkek dışarıdan
        const bool die = online ? nested(d, id) || pl.isCircle : s.kind == CutKind::Die;
        // Telafi tarafı: saat yönünde giderken sağ taraf içeridir. Matriste tel içeride kalır.
        c.rightComp = (s.cw == die);
        if (pl.isCircle && pl.diameter > 0 && (s.axes != Axes::Xyuv || pl.upper.empty())) {
            const double r = pl.diameter * 0.5;
            double a = s.entryAngle * kPi / 180.0;
            if (ov != starts.end() && dist(ov->second, pl.center) > 1e-6)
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
            if (s.kind == CutKind::Die && s.noCore && pl.diameter <= s.noCoreMaxDia + 1e-9 && dist(c.start, pl.center) < 1e-6) {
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
        size_t bi = 0;
        double bt = 0, bd = std::numeric_limits<double>::max();
        QPointF best;
        for (size_t i = 0; i < v.size(); ++i) {
            double t;
            QPointF q = closestOnSeg(v[i], v[(i + 1) % v.size()], g, &t);
            const double dd = dist(q, g);
            if (dd < bd - 1e-9) { bd = dd; bi = i; bt = t; best = q; }
        }
        // Köşeden girmemek için kenarın ortasına yakın tut
        const QPointF a0 = v[bi], a1 = v[(bi + 1) % v.size()];
        if (ov == starts.end() && dist(a0, a1) > 1e-6 && (bt < 0.1 || bt > 0.9)) {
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
            c.start = best + side * std::min(s.leadLen, 0.4 * std::max(0.1, bd));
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
            syncRings(lc, pl.upper, s.cw, c.lower, c.upper);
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
        notes->push_back(online ? QStringLiteral("%1 eleman kesilemedi (çok kısa).").arg(skipped)
                                : QStringLiteral("%1 açık çizgi kesilmedi (dişi / erkek kesim yalnız kapalı konturlarda; açık çizgi için \"Çizgi üstü\" seçin).").arg(skipped));
    if (noUpper && notes)
        notes->push_back(QStringLiteral("%1 konturun üst profili yok (dik duvar): 2 eksen kesilir.").arg(noUpper));
    if (online && !s.skims.empty() && notes)
        notes->push_back(QStringLiteral("Çizgi üstü kesimde telafi olmadığı için yalnız 1. paso yazılır."));

    // Yay girişi: start -> A doğrusu, A -> entry kontura teğet çeyrek yay
    if (s.leadArc)
        for (Cut &c : cuts) {
            if (c.segs.empty() || c.open || c.xyuv()) continue;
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
    return out;
}

namespace {
// Kapalı kontur d kadar büyütülür (eksi: küçültülür), köşeler keskin kalır
bool growItem(Polyline2D &p, double d) {
    if (p.isCircle) {
        p.diameter += 2 * d;
        if (p.diameter < 0.05) return false;
        const int n = std::max(72, int(p.pts.size()));
        p.pts.clear();
        for (int i = 0; i <= n; ++i) p.pts.emplace_back(p.center.x() + p.diameter / 2 * std::cos(2 * kPi * i / n), p.center.y() + p.diameter / 2 * std::sin(2 * kPi * i / n));
        return true;
    }
    Clipper2Lib::PathD in;
    for (const QPointF &q : p.pts) in.emplace_back(q.x(), q.y());
    if (!Clipper2Lib::IsPositive(in)) std::reverse(in.begin(), in.end());
    const Clipper2Lib::PathsD out = Clipper2Lib::InflatePaths({in}, d, Clipper2Lib::JoinType::Miter, Clipper2Lib::EndType::Polygon, 20.0, 5);
    if (out.size() != 1 || out[0].size() < 3) return false;
    p.pts.clear();
    for (const auto &q : out[0]) p.pts.emplace_back(q.x, q.y);
    p.pts.push_back(p.pts.front());
    return true;
}
}  // namespace

double partThickness(const Settings &s) {
    if (s.partHeight > 0.01) return s.partHeight;
    const double h = s.machine == Machine::Sodick ? std::fabs(s.tp - s.tn) : s.z2 - s.z1;
    return h > 0.5 ? h : 20;
}

double refPlane(const Settings &s, double height) { return s.machine == Machine::Sodick ? std::clamp(s.tp - std::min(s.tp, s.tn), 0.0, height) : 0.0; }

int contourNo(const std::vector<Cut> &cuts, int cut) {
    return int(std::count_if(cuts.begin(), cuts.begin() + std::min(cut + 1, int(cuts.size())), [](const Cut &c) { return !c.cont; }));
}

int skimCount(const Cut &c, const Settings &s) { return c.comp && !c.open && !c.relief ? int(s.skims.size()) : 0; }

std::vector<Cut> plan(const Drawing2D &d, const Settings &s, const std::vector<int> &items, QStringList *notes, const std::map<int, QPointF> &starts) {
    if (s.axes != Axes::Step) {
        std::vector<Cut> cuts = planBase(d, s, items, notes, starts);
        if (s.axes == Axes::Taper)
            for (Cut &c : cuts) c.taper = s.taperAngle;
        return cuts;
    }
    // Kademeli: her kontur iki kesim. Boşluk konik, ağzın bittiği yerde tam ölçüde; ağız dik.
    Settings b = s;
    b.axes = Axes::Two;
    b.noCore = false;
    std::vector<Cut> land = planBase(d, b, items, notes, starts), out;
    const double height = partThickness(s), a = std::fabs(s.taperAngle);
    const auto note = [&](const QString &t) { if (notes) notes->push_back(t); };
    if (s.kind != CutKind::Die || a < 1e-6) {
        note(s.kind != CutKind::Die ? QStringLiteral("Ağızlı kesim yalnız dişi (matris) konturda yapılır, konturlar dik kesiliyor.") : QStringLiteral("Konik açı 0: konturlar dik kesiliyor."));
        return land;
    }
    if (s.landLen >= height - 0.01) {
        note(QStringLiteral("Ağız boyu (%1 mm) parça kalınlığından (%2 mm) kısa olmalı, konturlar dik kesiliyor.").arg(s.landLen).arg(height));
        return land;
    }
    if (s.noCore) note(QStringLiteral("Ağızlı kesimde pulsuz boşaltma yapılmaz."));
    const double zl = s.landBottom ? s.landLen : height - s.landLen, angle = s.landBottom ? -a : a;
    const double grow = (zl - refPlane(s, height)) * std::tan(angle * kPi / 180);
    for (Cut &c : land) {
        Drawing2D one = d;
        std::vector<Cut> rel;
        if (!c.open && c.item >= 0 && growItem(one.items[size_t(c.item)], grow)) {
            std::map<int, QPointF> st = starts;
            if (!one.items[size_t(c.item)].isCircle) st[c.item] = c.start;  // tel aynı delikte kalır
            rel = planBase(one, b, {c.item}, nullptr, st);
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

QString postSodick(const std::vector<Cut> &cuts, const Settings &s, std::vector<NcMark> *marks, const Program *custom, const QString &note) {
    QStringList L;
    L << QStringLiteral("(1)") << QStringLiteral("(%1)").arg(s.programName) << QStringLiteral("()") << QStringLiteral("(SODICK-PEPS NC MM)")
      << QStringLiteral("(           ON OFF   IP HRP MAO     SV   V   SF C PIK CTRL  WK  WT  WS  WP   PC SK)")
      << QStringLiteral("C000   =   %1").arg(s.condApproach.simplified()) << QStringLiteral("C001   =   %1").arg(s.condCut.simplified());
    const bool anyComp = std::any_of(cuts.begin(), cuts.end(), [](const Cut &c) { return c.comp; });
    const size_t nSkim = anyComp ? s.skims.size() : 0;
    for (size_t k = 0; k < nSkim; ++k)
        L << QStringLiteral("C%1   =   %2").arg(int(k) + 2, 3, 10, QLatin1Char('0')).arg(s.skims[k].cond.simplified());
    L << QStringLiteral("()") << hLine(0, s.offApproach, s.opName + QStringLiteral("-APPROACH")) << hLine(1, s.offCut + s.offAdjust, s.opName + QStringLiteral("-CUT1"));
    for (size_t k = 0; k < nSkim; ++k)
        L << hLine(int(k) + 2, s.skims[k].off + s.offAdjust, QStringLiteral("%1-CUT%2").arg(s.opName).arg(k + 2));
    L << QStringLiteral("()") << QStringLiteral("()");
    int n = 10;
    int run = 0, seg = -1;  // yazılan satırın yeri (kaldığı yerden devam)
    auto N = [&](const QString &t) {
        if (marks) marks->push_back({n, run, seg});
        L << QStringLiteral("N%1 %2").arg(n).arg(t);
        n += 10;
    };
    N(QStringLiteral("G90"));
    N(QStringLiteral("T94"));
    N(QStringLiteral("G54"));
    N(QStringLiteral("G00 X0.0 Y0.0"));
    N(QStringLiteral("TP%1").arg(num(s.tp)));
    N(QStringLiteral("TN%1").arg(num(s.tn)));
    if (!note.isEmpty()) N(QStringLiteral("(%1)").arg(note));
    bool first = true;
    const auto whole = [&](const Cut &c) {
        const bool taper = !taperCode(c.taper, false, s.cw).isEmpty();
        const int skims = skimCount(c, s);
        seg = -1;
        const bool uv = c.xyuv();
        const QString mode = uv ? QStringLiteral("4 AXIS") : taper ? QStringLiteral("TAPER") : QStringLiteral("2 AXIS");
        N(QStringLiteral("(%1 PROFILING OF %2-CUT1)").arg(mode, s.opName));
        if (!c.cont) {
            N(QStringLiteral("M03"));
            if (!first) N(QStringLiteral("T90"));
            first = false;
            N(QStringLiteral("G00 X%1 Y%2").arg(num(c.start.x()), num(c.start.y())));
            N(QStringLiteral("T91"));
            N(QStringLiteral("T94"));
        }
        N(QStringLiteral("T84"));
        auto emitSegs = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
            if (contour) seg = -1;
            for (const Seg &sg : segs) {
                if (contour) ++seg;
                if (sg.arc)
                    N(QStringLiteral("%1 X%2 Y%3 I%4 J%5").arg(sg.cw ? QStringLiteral("G02") : QStringLiteral("G03"), num(sg.end.x()), num(sg.end.y()),
                                                              num(sg.center.x() - p.x()), num(sg.center.y() - p.y())));
                else
                    N(QStringLiteral("G01 X%1 Y%2").arg(num(sg.end.x()), num(sg.end.y())));
                p = sg.end;
            }
        };
        auto lineUV = [&](const QString &pre, QPointF lo, QPointF up) {
            const QPointF w = uvOf(s, lo, up);
            N(QStringLiteral("%1G01 X%2 Y%3 U%4 V%5").arg(pre, num(lo.x()), num(lo.y()), num(w.x()), num(w.y())));
        };
        if (!c.rough.empty()) {  // pulsuz kesim: telafisiz boşaltma, kaba koşulla
            N(QStringLiteral("(NO CORE ROUGHING)"));
            N(QStringLiteral("C001"));
            emitSegs(c.rough, c.start);
        }
        auto approach = [&] {
            N(QStringLiteral("C000"));
            if (uv) N(QStringLiteral("G74"));
            if (c.comp) N(QStringLiteral("%1 H000").arg(c.rightComp ? QStringLiteral("G42") : QStringLiteral("G41")));
            if (taper) N(taperCode(c.taper, false, s.cw));
            if (uv) lineUV(QString(), c.lower.front(), c.upper.front());
            else if (c.lead.empty()) N(QStringLiteral("G01 X%1 Y%2").arg(num(c.entry.x()), num(c.entry.y())));
            else emitSegs(c.lead, c.start);
        };
        approach();
        auto loop = [&](int k) {
            N(QStringLiteral("C%1").arg(k, 3, 10, QLatin1Char('0')));
            if (c.comp) N(QStringLiteral("H%1").arg(k, 3, 10, QLatin1Char('0')));
            if (uv)
                for (size_t i = 1; i < c.lower.size(); ++i) lineUV(QString(), c.lower[i], c.upper[i]);
            else
                emitSegs(c.segs, c.entry, true);
            seg = int(c.segs.size());
            if (c.comp) N(QStringLiteral("H000"));
            QString pre = c.comp ? QStringLiteral("G40 ") : QString();
            if (taper) pre += QStringLiteral("G50 ");
            const QPointF end = c.open ? c.finish : c.start;
            if (uv) {
                lineUV(pre, end, end);
                N(QStringLiteral("G75"));
            } else {
                N(QStringLiteral("%1G01 X%2 Y%3").arg(pre, num(end.x()), num(end.y())));
            }
        };
        loop(1);
        N(QStringLiteral("T85"));
        if (c.relief && s.stopForCore) N(QStringLiteral("M00"));  // göbek konik kesimde düşer
        // Bitirme pasoları: tel takılı kalır, basınçlı su kapalı (koşul tablolarındaki gibi yalnız kaba pasoda açık).
        // Çizgi üstü / açık çizgide telafi yok: tek paso.
        for (int k = 0; k < skims; ++k) {
            ++run;
            seg = -1;
            if (k == 0 && s.stopForCore && c.rough.empty() && !c.cont) N(QStringLiteral("M00"));
            N(QStringLiteral("(%1 PROFILING OF %2-CUT%3)").arg(mode, s.opName).arg(k + 2));
            approach();
            loop(k + 2);
        }
    };
    {
        // İş sırası schedule()'dan; bağ bırakılamayan ve bağsız konturlar bilinen biçimde
        const Program pr = custom ? *custom : schedule(cuts, s);
        for (int i = 0; i < int(pr.runs.size()); ++i) {
            const Run &r = pr.runs[size_t(i)];
            const Cut &c = cuts[size_t(r.cut)];
            const bool taper = !taperCode(c.taper, false, r.cw).isEmpty();
            run = i;
            seg = -1;
            if (s.tabs && i == pr.day && i > 0) {
                N(QStringLiteral("T90"));
                N(QStringLiteral("M00"));
                N(QStringLiteral("(TUTMA BAGLARI)"));
                first = true;
            }
            if (!r.custom && !(s.tabs && canTab(c))) {
                if (r.pass == 1) whole(c);
                continue;
            }
            N(QStringLiteral("(%1 PROFILING OF %2-CUT%3%4)").arg(taper ? QStringLiteral("TAPER") : QStringLiteral("2 AXIS"), s.opName).arg(r.pass).arg(r.tab ? QStringLiteral(" TAB") : QString()));
            if (r.thread) {
                N(QStringLiteral("M03"));
                if (!first) N(QStringLiteral("T90"));
                first = false;
                N(QStringLiteral("G00 X%1 Y%2").arg(num(c.start.x()), num(c.start.y())));
                N(QStringLiteral("T91"));
                N(QStringLiteral("T94"));
                if (r.pass == 1) N(QStringLiteral("T84"));  // basınçlı su yalnız kaba pasoda
            }
            const auto path = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
                for (const Seg &sg : segs) {
                    if (contour) ++seg;
                    if (sg.arc) N(QStringLiteral("%1 X%2 Y%3 I%4 J%5").arg(sg.cw ? QStringLiteral("G02") : QStringLiteral("G03"), num(sg.end.x()), num(sg.end.y()), num(sg.center.x() - p.x()), num(sg.center.y() - p.y())));
                    else N(QStringLiteral("G01 X%1 Y%2").arg(num(sg.end.x()), num(sg.end.y())));
                    p = sg.end;
                }
            };
            N(QStringLiteral("C000"));
            N(QStringLiteral("%1 H000").arg(r.right ? QStringLiteral("G42") : QStringLiteral("G41")));
            if (taper) N(taperCode(c.taper, false, r.cw));
            if (r.lead.empty()) N(QStringLiteral("G01 X%1 Y%2").arg(num(r.on.x()), num(r.on.y())));
            else path(r.lead, r.from);
            N(QStringLiteral("C%1").arg(r.pass, 3, 10, QLatin1Char('0')));
            N(QStringLiteral("H%1").arg(r.pass, 3, 10, QLatin1Char('0')));
            path(r.segs, r.on, true);
            seg = int(r.segs.size());
            if (r.stop) N(QStringLiteral("M00"));
            N(QStringLiteral("H000"));
            N(QStringLiteral("G40 %1G01 X%2 Y%3").arg(taper ? QStringLiteral("G50 ") : QString(), num(r.out.x()), num(r.out.y())));
            if (r.pass == 1) N(QStringLiteral("T85"));
        }
    }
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
    const bool anyComp = std::any_of(cuts.begin(), cuts.end(), [](const Cut &c) { return c.comp; });
    const bool anyUv = std::any_of(cuts.begin(), cuts.end(), [](const Cut &c) { return c.xyuv(); });
    L << QStringLiteral("%") << QStringLiteral("L/") << QStringLiteral("H1=%1 ").arg(numFx(s.offCut + s.offAdjust));
    if (anyComp)
        for (size_t k = 0; k < s.skims.size(); ++k) L << QStringLiteral("H%1=%2 ").arg(k + 2).arg(numFx(s.skims[k].off + s.offAdjust));
    int n = 1;
    int run = 0, seg = -1;  // yazılan satırın yeri (kaldığı yerden devam)
    auto N = [&](const QString &t) {
        if (marks) marks->push_back({n, run, seg});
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
    const auto whole = [&](const Cut &c, bool keepWire) {
        const bool taper = !taperCode(c.taper, true, s.cw).isEmpty();
        const int skims = skimCount(c, s);
        seg = -1;
        const bool uv = c.xyuv();
        if (!c.cont) {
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
        N(QStringLiteral("E%1 F%2 ").arg(s.eCode).arg(numFx(s.feed)));
        N(QStringLiteral("M78 M78"));
        N(QStringLiteral("M80 M82 M84"));
        // Çıkış: kapalı konturda girişten başlangıca doğru exitBack kadar geri; açık çizgide çizginin sonundan dışarı
        QPointF ex = c.entry, exUp = uv ? c.upper.front() : c.entry;
        const double dl = dist(c.start, c.entry);
        if (c.open) ex = c.finish;
        else if (dl > 1e-6) ex = c.entry + (c.start - c.entry) * (std::min(s.exitBack, dl) / dl);
        if (uv) exUp = ex + (c.upper.front() - c.lower.front());
        auto emitSegs = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
            if (contour) seg = -1;
            for (const Seg &sg : segs) {
                if (contour) ++seg;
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
        if (!c.rough.empty()) {  // pulsuz kesim: telafisiz boşaltma
            N(QStringLiteral("(no core roughing)"));
            emitSegs(c.rough, c.start);
        }
        const QString comp = c.comp ? (c.rightComp ? QStringLiteral("G42 ") : QStringLiteral("G41 ")) : QString();
        auto loop = [&](int h) {
            cx = cy = std::numeric_limits<double>::quiet_NaN();  // telafi girişinde X ve Y ikisi de yazılır
            const QString hs = c.comp ? QStringLiteral(" H%1").arg(h) : QString();
            if (taper) N(taperCode(c.taper, true, s.cw) + QStringLiteral(" "));
            if (uv) {
                N(QStringLiteral("%1G01%2%3 ").arg(comp, xyuv(c.lower.front(), c.upper.front()), hs));
                for (size_t i = 1; i < c.lower.size(); ++i) N(QStringLiteral("G01%1 ").arg(xyuv(c.lower[i], c.upper[i])));
                return;
            }
            const QPointF first = c.lead.empty() ? c.entry : c.lead.front().end;
            N(QStringLiteral("%1G01%2%3 ").arg(comp, xy(first), hs));
            if (c.lead.size() > 1) emitSegs(std::vector<Seg>(c.lead.begin() + 1, c.lead.end()), first);
            emitSegs(c.segs, c.entry, true);
            seg = int(c.segs.size());
        };
        QString exPre = c.comp ? QStringLiteral("G40 ") : QString();
        if (taper) exPre += QStringLiteral("G50 ");
        auto exit = [&] {
            if (uv) N(QStringLiteral("%1G01%2 ").arg(exPre, xyuv(ex, exUp)));
            else N(QStringLiteral("%1G01%2 ").arg(exPre, xy(ex)));
        };
        loop(1);
        if (!s.tabs) N(QStringLiteral("M01 "));  // gece sırasında isteğe bağlı durma yazılmaz
        exit();
        if (c.relief && s.stopForCore) N(QStringLiteral("M00 "));  // göbek konik kesimde düşer
        for (int k = 0; k < skims; ++k) {
            ++run;
            seg = -1;
            if (k == 0 && s.stopForCore && c.rough.empty() && !c.cont) N(QStringLiteral("M00 "));
            N(QStringLiteral("E%1 F%2 ").arg(s.skims[size_t(k)].e).arg(numFx(s.skims[size_t(k)].feed)));
            N(QStringLiteral("M80 M82 M84"));
            loop(k + 2);
            exit();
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
            const bool taper = !taperCode(c.taper, true, r.cw).isEmpty();
            run = i;
            seg = -1;
            if (s.tabs && i == pr.day && i > 0) {
                N(QStringLiteral("M00 "));
                N(QStringLiteral("(TUTMA BAGLARI)"));
            }
            if (!r.custom && !(s.tabs && canTab(c))) {
                if (r.pass == 1) whole(c, size_t(r.cut) + 1 < cuts.size() && cuts[size_t(r.cut) + 1].cont);
                continue;
            }
            if (r.thread) {
                if (!first) N(QStringLiteral("G00%1 ").arg(xy(c.start)));
                N(QStringLiteral("M20 "));
                N(QStringLiteral("M90 "));
                if (first) {
                    N(QStringLiteral("G92 X%1 Y%2 ").arg(numFx(c.start.x()), numFx(c.start.y())));
                    N(taper ? QStringLiteral("(taper mode)") : QStringLiteral("(2-axis mode)"));
                }
                first = false;
            }
            const bool rough = r.pass == 1;
            N(QStringLiteral("E%1 F%2 ").arg(rough ? s.eCode : s.skims[size_t(r.pass) - 2].e).arg(numFx(rough ? s.feed : s.skims[size_t(r.pass) - 2].feed)));
            if (rough) N(QStringLiteral("M78 M78"));
            N(QStringLiteral("M80 M82 M84"));
            const auto path = [&](const std::vector<Seg> &segs, QPointF p, bool contour = false) {
                for (const Seg &sg : segs) {
                    if (contour) ++seg;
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
            if (taper) N(taperCode(c.taper, true, r.cw) + QStringLiteral(" "));
            const QPointF in = r.lead.empty() ? r.on : r.lead.front().end;
            N(QStringLiteral("%1 G01%2 H%3 ").arg(r.right ? QStringLiteral("G42") : QStringLiteral("G41"), xy(in)).arg(r.pass));
            if (r.lead.size() > 1) path(std::vector<Seg>(r.lead.begin() + 1, r.lead.end()), in);
            path(r.segs, r.on, true);
            seg = int(r.segs.size());
            if (r.stop) N(QStringLiteral("M00 "));
            N(QStringLiteral("G40 %1G01%2 ").arg(taper ? QStringLiteral("G50 ") : QString(), xy(r.out)));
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

void applyRecipe(const Recipe &r, Settings &s) {
    s.skims.clear();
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
            if (!sodick) {
                s.eCode = p.e;
                s.feed = p.feed;
            }
        } else {
            Pass k;
            k.cond = sodickCond(p.cond);
            k.e = p.e;
            k.feed = p.feed;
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
