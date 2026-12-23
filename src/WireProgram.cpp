// Tel erozyon iş sırası: tutma bağı bırakılan konturlar gece, bağlar gündüz kesilir.
// NC yazıcı ve 3B simülasyon aynı sırayı kullanır.
#include "WireEdm.h"

#include <algorithm>
#include <cmath>

namespace wire {
namespace {
constexpr double kPi = 3.14159265358979323846;
double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

double sweep(QPointF from, const Seg &s) {
    const double a0 = std::atan2(from.y() - s.center.y(), from.x() - s.center.x());
    const double a1 = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x());
    double w = s.cw ? a0 - a1 : a1 - a0;
    while (w <= 1e-9) w += 2 * kPi;
    return w;
}
double segLen(QPointF from, const Seg &s) { return s.arc ? dist(from, s.center) * sweep(from, s) : dist(from, s.end); }

QPointF pointOn(QPointF from, const Seg &s, double u) {
    const double L = segLen(from, s);
    if (u >= L - 1e-9 || L < 1e-12) return s.end;
    if (!s.arc) return from + (s.end - from) * (u / L);
    const double r = dist(from, s.center), a0 = std::atan2(from.y() - s.center.y(), from.x() - s.center.x());
    const double a = a0 + (s.cw ? -1 : 1) * u / r;
    return s.center + QPointF(r * std::cos(a), r * std::sin(a));
}

// Kapalı konturun a..b uzunlukları arasındaki parçası (b, tur boyunu aşabilir). from: parçanın başı
std::vector<Seg> sub(QPointF entry, const std::vector<Seg> &segs, double a, double b, QPointF &from) {
    std::vector<Seg> out;
    double at = 0;
    QPointF p = entry;
    from = entry;
    bool begun = false;
    for (int lap = 0; lap < 3; ++lap)
        for (const Seg &s : segs) {
            const double L = segLen(p, s), e = at + L;
            if (e > a + 1e-7 && at < b - 1e-7) {
                if (!begun) {
                    from = a > at ? pointOn(p, s, a - at) : p;
                    begun = true;
                }
                Seg q = s;
                q.end = b < e - 1e-7 ? pointOn(p, s, b - at) : s.end;
                out.push_back(q);
            }
            p = s.end;
            at = e;
            if (at >= b - 1e-7) return out;
        }
    return out;
}

std::vector<Seg> reversed(QPointF from, const std::vector<Seg> &segs) {
    std::vector<Seg> out;
    for (size_t i = segs.size(); i-- > 0;) {
        Seg s = segs[i];
        s.end = i ? segs[i - 1].end : from;
        s.cw = !s.cw;
        out.push_back(s);
    }
    return out;
}

// Yolun sonundaki yön
QPointF endDir(QPointF from, const std::vector<Seg> &segs) {
    const Seg &s = segs.back();
    const QPointF p = segs.size() > 1 ? segs[segs.size() - 2].end : from;
    QPointF t = s.end - p;
    if (s.arc) {
        const QPointF r = s.end - s.center;
        t = s.cw ? QPointF(r.y(), -r.x()) : QPointF(-r.y(), r.x());
    }
    const double l = std::hypot(t.x(), t.y());
    return l > 0 ? t / l : QPointF(1, 0);
}
// Yolun bittiği yerden atık tarafına (telafi tarafı) dik çıkış noktası
QPointF offSide(QPointF from, const std::vector<Seg> &segs, bool right, double d) {
    const QPointF t = endDir(from, segs);
    return segs.back().end + (right ? QPointF(t.y(), -t.x()) : QPointF(-t.y(), t.x())) * d;
}
}  // namespace

double pathLength(QPointF from, const std::vector<Seg> &segs) {
    double L = 0;
    for (const Seg &s : segs) {
        L += segLen(from, s);
        from = s.end;
    }
    return L;
}

bool canTab(const Cut &c) { return c.comp && !c.open && c.rough.empty() && !c.xyuv() && !c.segs.empty() && pathLength(c.entry, c.segs) > 1.0; }

double tabLength(const Cut &c, const Settings &s) { return std::min(s.tabLen, 0.25 * pathLength(c.entry, c.segs)); }

Program schedule(const std::vector<Cut> &cuts, const Settings &s) {
    Program pr;
    const bool sodick = s.machine == Machine::Sodick;
    const auto full = [&](int i) {
        const Cut &c = cuts[size_t(i)];
        const int n = c.comp && !c.open ? 1 + int(s.skims.size()) : 1;
        for (int k = 1; k <= n; ++k) {
            Run r;
            r.cut = i;
            r.pass = k;
            r.thread = k == 1;
            r.from = c.start;
            r.lead = c.lead;
            r.on = c.entry;
            r.segs = c.segs;
            r.right = c.rightComp;
            r.cw = s.cw;
            r.out = c.open ? c.finish : c.start;
            r.release = k == 1 && !c.open && c.rough.empty();
            r.stop = k == 1 && n > 1 && s.stopForCore && r.release;
            r.cutWire = k == n;
            pr.runs.push_back(std::move(r));
        }
    };
    const auto finish = [&] {
        const double t = std::max(0.1, s.z2 - s.z1);
        for (int i = 0; i < int(pr.runs.size()); ++i) {
            const Run &r = pr.runs[size_t(i)];
            const double L = pathLength(r.on, r.segs), f = r.pass > 1 ? s.skims[size_t(r.pass) - 2].feed : 0;
            (i < pr.day ? pr.nightMin : pr.dayMin) += r.pass == 1 ? (s.areaRate > 0 ? L * t / s.areaRate : 0) : f > 0 ? L / f : 0;
        }
    };
    if (!s.tabs) {
        for (int i = 0; i < int(cuts.size()); ++i) full(i);
        pr.day = 0;
        finish();
        return pr;
    }
    const int skims = int(s.skims.size());
    const double off = std::fabs(s.offCut + s.offAdjust);
    const double away = std::max({0.5, s.exitBack, 2 * off});  // telafi kapanırken atığa çıkış
    const double over = 0.5;                                    // bağ kesilirken iki uçta bindirme

    // Gece: bağa kadar bütün pasolar. İleri geri kesilir, tel her seferinde baştan takılmaz.
    for (int i = 0; i < int(cuts.size()); ++i) {
        const Cut &c = cuts[size_t(i)];
        if (!canTab(c)) {
            if (c.open || !c.rough.empty()) full(i);  // göbek düşmez, gece kesilebilir
            continue;
        }
        const double L = pathLength(c.entry, c.segs), tab = tabLength(c, s);
        QPointF p0;
        const std::vector<Seg> body = sub(c.entry, c.segs, 0, L - tab, p0), back = reversed(c.entry, body);
        const QPointF tip = offSide(c.entry, body, c.rightComp, away);
        const double dl = dist(c.start, c.entry);
        const QPointF home = sodick || dl < 1e-6 ? c.start : c.entry + (c.start - c.entry) * (std::min(std::max(s.exitBack, 2 * off), dl) / dl);
        const int n = s.tabSkims ? 1 + skims : 1;
        for (int k = 1; k <= n; ++k) {
            const bool fwd = k % 2 == 1;
            Run r;
            r.cut = i;
            r.pass = k;
            r.thread = k == 1;
            r.from = k == 1 ? c.start : fwd ? home : tip;
            if (k == 1) r.lead = c.lead;
            r.on = fwd ? c.entry : body.back().end;
            r.segs = fwd ? body : back;
            r.right = fwd ? c.rightComp : !c.rightComp;
            r.cw = fwd ? s.cw : !s.cw;
            r.out = fwd ? tip : home;
            r.cutWire = k == n;
            pr.runs.push_back(std::move(r));
        }
    }
    pr.day = int(pr.runs.size());
    // Gündüz: bağlar. Tel başlangıç deliğinden takılır, bağ geriye doğru kesilir; göbek alınınca ince pasolar
    for (int i = 0; i < int(cuts.size()); ++i) {
        const Cut &c = cuts[size_t(i)];
        if (!canTab(c)) {
            if (!c.open && c.rough.empty()) full(i);
            continue;
        }
        const double L = pathLength(c.entry, c.segs), tab = tabLength(c, s);
        const double ov = std::min(over, 0.2 * (L - tab));
        QPointF a, b;
        const std::vector<Seg> cutOff = sub(c.entry, c.segs, L - tab - ov, L, a);
        Run r;
        r.cut = i;
        r.pass = 1;
        r.tab = r.thread = r.release = true;
        r.stop = s.stopForCore;
        r.from = c.start;
        r.on = c.entry;
        r.segs = reversed(a, cutOff);
        r.right = !c.rightComp;
        r.cw = !s.cw;
        r.out = offSide(r.on, r.segs, r.right, away);
        const QPointF tip = r.out;
        r.cutWire = skims == 0;
        pr.runs.push_back(r);
        const std::vector<Seg> path = sub(c.entry, c.segs, L - tab - ov, s.tabSkims ? L + ov : 2 * L - tab - ov, b);
        QPointF far = tip;
        for (int k = 2; k <= 1 + skims; ++k) {
            const bool fwd = !s.tabSkims || k % 2 == 0;
            Run q;
            q.cut = i;
            q.pass = k;
            q.tab = s.tabSkims;
            q.from = !s.tabSkims || fwd ? tip : far;
            q.on = fwd ? b : path.back().end;
            q.segs = fwd ? path : reversed(b, path);
            q.right = fwd ? c.rightComp : !c.rightComp;
            q.cw = fwd ? s.cw : !s.cw;
            q.out = s.tabSkims ? offSide(q.on, q.segs, q.right, away) : tip;
            if (fwd) far = q.out;
            q.cutWire = k == 1 + skims;
            pr.runs.push_back(std::move(q));
        }
    }
    finish();
    return pr;
}
}  // namespace wire
