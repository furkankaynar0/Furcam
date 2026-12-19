#include "WireEdm.h"
#include "PathFit.h"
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
    double m = s.areaRate > 0 ? L * t / s.areaRate : 0.0;
    for (const Pass &p : s.skims)  // bitirme pasoları: F mm/dk kabul edilir
        if (p.feed > 0) m += L / p.feed;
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

std::vector<Cut> plan(const Drawing2D &d, const Settings &s, const std::vector<int> &items, QStringList *notes,
                      const std::map<int, QPointF> &starts) {
    std::vector<int> ids = items;
    if (ids.empty())
        for (int i = 0; i < int(d.items.size()); ++i)
            if (d.items[i].closed || d.items[i].isCircle) ids.push_back(i);

    std::vector<Cut> cuts;
    int skipped = 0;
    for (int id : ids) {
        if (id < 0 || id >= int(d.items.size())) continue;
        const Polyline2D &pl = d.items[id];
        if (!pl.closed && !pl.isCircle) { ++skipped; continue; }
        Cut c;
        c.item = id;
        const bool die = s.kind == CutKind::Die;
        // Telafi tarafı: saat yönünde giderken sağ taraf içeridir. Matriste tel içeride kalır.
        c.rightComp = (s.cw == die);
        if (pl.isCircle && pl.diameter > 0) {
            const double r = pl.diameter * 0.5;
            double a = s.entryAngle * kPi / 180.0;
            const auto ov = starts.find(id);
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
            if (die && s.noCore && pl.diameter <= s.noCoreMaxDia + 1e-9 && dist(c.start, pl.center) < 1e-6) {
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
        const auto ov = starts.find(id);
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
        c.entry = best;
        c.start = ov != starts.end() ? ov->second : best + side * s.leadLen;
        if (die && ov == starts.end() && !inside(v, c.start)) {
            c.start = best + side * std::min(s.leadLen, 0.4 * std::max(0.1, bd));
            if (notes) notes->push_back(QStringLiteral("Kontur %1: başlangıç deliği için yer dar, giriş kısaltıldı.").arg(id + 1));
        }
        // Kontur noktaları giriş noktasından başlayarak, giriş noktasında biter
        std::vector<QVector3D> pts;
        for (size_t k = 1; k <= v.size(); ++k) {
            const QPointF &p = v[(bi + k) % v.size()];
            if (dist(p, best) > 1e-6) pts.emplace_back(float(p.x()), float(p.y()), 0.f);
        }
        pts.emplace_back(float(best.x()), float(best.y()), 0.f);
        FitOptions fo;
        fo.tolerance = s.tolerance;
        fo.minArcRadius = 0.05;
        const auto fit = fitPath(QVector3D(float(best.x()), float(best.y()), 0.f), pts, fo);
        for (const FitSegment &f : fit) {
            Seg sg;
            sg.arc = f.kind != FitSegment::Line;
            sg.cw = f.kind == FitSegment::ArcCW;
            sg.end = QPointF(f.end.x(), f.end.y());
            // float hesap gürültüsünü at (I0.00001 gibi): 0.0001'e 0.00003'ten yakınsa yuvarla
            auto snap = [](double v) { const double r = std::round(v * 1e4) / 1e4; return std::fabs(r - v) < 3e-5 ? r : v; };
            sg.center = QPointF(snap(f.center.x()), snap(f.center.y()));
            sg.end = QPointF(snap(sg.end.x()), snap(sg.end.y()));
            c.segs.push_back(sg);
        }
        if (!c.segs.empty()) c.segs.back().end = best;
        cuts.push_back(std::move(c));
    }
    if (skipped && notes) notes->push_back(QStringLiteral("%1 açık çizgi kesilmedi (tel yalnız kapalı konturları keser).").arg(skipped));

    // Yay girişi: start -> A doğrusu, A -> entry kontura teğet çeyrek yay
    if (s.leadArc)
        for (Cut &c : cuts) {
            if (c.segs.empty()) continue;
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
        at = cuts[bi].start;
        out.push_back(std::move(cuts[bi]));
        cuts.erase(cuts.begin() + long(bi));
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

QString postSodick(const std::vector<Cut> &cuts, const Settings &s) {
    QStringList L;
    L << QStringLiteral("(1)") << QStringLiteral("(%1)").arg(s.programName) << QStringLiteral("()") << QStringLiteral("(SODICK-PEPS NC MM)")
      << QStringLiteral("(           ON OFF   IP HRP MAO     SV   V   SF C PIK CTRL  WK  WT  WS  WP   PC SK)")
      << QStringLiteral("C000   =   %1").arg(s.condApproach.simplified()) << QStringLiteral("C001   =   %1").arg(s.condCut.simplified());
    for (size_t k = 0; k < s.skims.size(); ++k)
        L << QStringLiteral("C%1   =   %2").arg(int(k) + 2, 3, 10, QLatin1Char('0')).arg(s.skims[k].cond.simplified());
    L << QStringLiteral("()") << hLine(0, s.offApproach, s.opName + QStringLiteral("-APPROACH")) << hLine(1, s.offCut + s.offAdjust, s.opName + QStringLiteral("-CUT1"));
    for (size_t k = 0; k < s.skims.size(); ++k)
        L << hLine(int(k) + 2, s.skims[k].off + s.offAdjust, QStringLiteral("%1-CUT%2").arg(s.opName).arg(k + 2));
    L << QStringLiteral("()") << QStringLiteral("()");
    int n = 10;
    auto N = [&](const QString &t) { L << QStringLiteral("N%1 %2").arg(n).arg(t); n += 10; };
    N(QStringLiteral("G90"));
    N(QStringLiteral("T94"));
    N(QStringLiteral("G54"));
    N(QStringLiteral("G00 X0.0 Y0.0"));
    N(QStringLiteral("TP%1").arg(num(s.tp)));
    N(QStringLiteral("TN%1").arg(num(s.tn)));
    bool first = true;
    for (const Cut &c : cuts) {
        N(QStringLiteral("(2 AXIS PROFILING OF %1-CUT1)").arg(s.opName));
        N(QStringLiteral("M03"));
        if (!first) N(QStringLiteral("T90"));
        first = false;
        N(QStringLiteral("G00 X%1 Y%2").arg(num(c.start.x()), num(c.start.y())));
        N(QStringLiteral("T91"));
        N(QStringLiteral("T94"));
        N(QStringLiteral("T84"));
        auto emitSegs = [&](const std::vector<Seg> &segs, QPointF p) {
            for (const Seg &sg : segs) {
                if (sg.arc)
                    N(QStringLiteral("%1 X%2 Y%3 I%4 J%5").arg(sg.cw ? QStringLiteral("G02") : QStringLiteral("G03"), num(sg.end.x()), num(sg.end.y()),
                                                              num(sg.center.x() - p.x()), num(sg.center.y() - p.y())));
                else
                    N(QStringLiteral("G01 X%1 Y%2").arg(num(sg.end.x()), num(sg.end.y())));
                p = sg.end;
            }
        };
        if (!c.rough.empty()) {  // pulsuz kesim: telafisiz boşaltma, kaba koşulla
            N(QStringLiteral("(NO CORE ROUGHING)"));
            N(QStringLiteral("C001"));
            emitSegs(c.rough, c.start);
        }
        auto approach = [&] {
            N(QStringLiteral("C000"));
            N(QStringLiteral("%1 H000").arg(c.rightComp ? QStringLiteral("G42") : QStringLiteral("G41")));
            if (c.lead.empty()) N(QStringLiteral("G01 X%1 Y%2").arg(num(c.entry.x()), num(c.entry.y())));
            else emitSegs(c.lead, c.start);
        };
        approach();
        auto loop = [&](int k) {
            N(QStringLiteral("C%1").arg(k, 3, 10, QLatin1Char('0')));
            N(QStringLiteral("H%1").arg(k, 3, 10, QLatin1Char('0')));
            emitSegs(c.segs, c.entry);
            N(QStringLiteral("H000"));
            N(QStringLiteral("G40 G01 X%1 Y%2").arg(num(c.start.x()), num(c.start.y())));
        };
        loop(1);
        N(QStringLiteral("T85"));
        // Bitirme pasoları: tel takılı kalır, basınçlı su kapalı (koşul tablolarındaki gibi yalnız kaba pasoda açık)
        for (size_t k = 0; k < s.skims.size(); ++k) {
            if (k == 0 && s.stopForCore && c.rough.empty()) N(QStringLiteral("M00"));
            N(QStringLiteral("(2 AXIS PROFILING OF %1-CUT%2)").arg(s.opName).arg(k + 2));
            approach();
            loop(int(k) + 2);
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
QString postMitsubishi(const std::vector<Cut> &cuts, const Settings &s) {
    QStringList L;
    L << QStringLiteral("%") << QStringLiteral("L/") << QStringLiteral("H1=%1 ").arg(numFx(s.offCut + s.offAdjust));
    for (size_t k = 0; k < s.skims.size(); ++k) L << QStringLiteral("H%1=%2 ").arg(k + 2).arg(numFx(s.skims[k].off + s.offAdjust));
    int n = 1;
    auto N = [&](const QString &t) { L << QStringLiteral("N%1 %2").arg(n, 4, 10, QLatin1Char('0')).arg(t); n += 2; };
    double cx = std::numeric_limits<double>::quiet_NaN(), cy = cx;
    auto xy = [&](QPointF p) {
        QString t;
        if (!(std::fabs(p.x() - cx) < 5e-5)) t += QStringLiteral(" X") + numFx(p.x());
        if (!(std::fabs(p.y() - cy) < 5e-5)) t += QStringLiteral(" Y") + numFx(p.y());
        cx = p.x();
        cy = p.y();
        return t;
    };
    N(QStringLiteral("G90 "));
    N(QStringLiteral("Z1=%1 Z2=%2 Z5=%3 ").arg(numFx(s.z1), numFx(s.z2), numFx(s.z5)));
    bool first = true;
    for (const Cut &c : cuts) {
        if (!first) N(QStringLiteral("G00%1 ").arg(xy(c.start)));
        N(QStringLiteral("M20 "));
        N(QStringLiteral("M90 "));
        if (first) {
            N(QStringLiteral("G92 X%1 Y%2 ").arg(numFx(c.start.x()), numFx(c.start.y())));
            cx = c.start.x();
            cy = c.start.y();
            N(QStringLiteral("(2-axis mode)"));
        }
        first = false;
        N(QStringLiteral("E%1 F%2 ").arg(s.eCode).arg(numFx(s.feed)));
        N(QStringLiteral("M78 M78"));
        N(QStringLiteral("M80 M82 M84"));
        QPointF ex = c.entry;
        const double dl = dist(c.start, c.entry);
        if (dl > 1e-6) ex = c.entry + (c.start - c.entry) * (std::min(s.exitBack, dl) / dl);
        auto emitSegs = [&](const std::vector<Seg> &segs, QPointF p) {
            for (const Seg &sg : segs) {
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
        auto loop = [&](int h) {
            cx = cy = std::numeric_limits<double>::quiet_NaN();  // telafi girişinde X ve Y ikisi de yazılır
            const QPointF first = c.lead.empty() ? c.entry : c.lead.front().end;
            N(QStringLiteral("%1 G01%2 H%3 ").arg(c.rightComp ? QStringLiteral("G42") : QStringLiteral("G41"), xy(first)).arg(h));
            if (c.lead.size() > 1) emitSegs(std::vector<Seg>(c.lead.begin() + 1, c.lead.end()), first);
            emitSegs(c.segs, c.entry);
        };
        loop(1);
        N(QStringLiteral("M01 "));
        N(QStringLiteral("G40 G01%1 ").arg(xy(ex)));
        for (size_t k = 0; k < s.skims.size(); ++k) {
            if (k == 0 && s.stopForCore && c.rough.empty()) N(QStringLiteral("M00 "));
            N(QStringLiteral("E%1 F%2 ").arg(s.skims[k].e).arg(numFx(s.skims[k].feed)));
            N(QStringLiteral("M80 M82 M84"));
            loop(int(k) + 2);
            N(QStringLiteral("G40 G01%1 ").arg(xy(ex)));
        }
        N(QStringLiteral("M21 "));
        N(QStringLiteral("M91 "));
        N(QStringLiteral("G01%1 F200. ").arg(xy(c.start)));
    }
    N(QStringLiteral("( Bearbeitungszeit: %1 min     )").arg(cutMinutes(cuts, s), 6, 'f', 2));
    N(QStringLiteral("M02"));
    L << QStringLiteral("%");
    QString out;
    for (const QString &l : L) out += l + QStringLiteral("\r\n");
    return out;
}

}  // namespace

QString post(const std::vector<Cut> &cuts, const Settings &s) {
    return s.machine == Machine::Sodick ? postSodick(cuts, s) : postMitsubishi(cuts, s);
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

}  // namespace wire
