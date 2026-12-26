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

// Girişin ters yönde kesilen pasodaki eşi: teğet yay, girişin öbür yanından gelir
std::vector<Seg> mirrored(const std::vector<Seg> &lead) {
    if (lead.size() != 2 || !lead[1].arc) return {};
    std::vector<Seg> out = lead;
    out[0].end = 2 * lead[1].center - lead[0].end;
    out[1].cw = !lead[1].cw;
    return out;
}
}  // namespace

double skimFeed(const Settings &s, int pass) {
    const size_t k = size_t(pass) - 2;
    return k < s.skims.size() && s.skims[k].feed > 0 ? s.skims[k].feed : 4.0;
}

double runMinutes(const Run &r, const Cut &c, const Settings &s) {
    double L = pathLength(r.on, r.segs);
    if (r.pass > 1) return L / skimFeed(c.of(s), r.pass);
    if (r.plain) L += pathLength(c.start, c.rough);
    if (s.machine == Machine::Sodick) {  // EdgeCAM gibi: giriş ve çıkış da aynı hızla sayılır
        const QPointF end = r.segs.empty() ? r.on : r.segs.back().end;
        L += r.lead.empty() ? std::hypot(r.on.x() - r.from.x(), r.on.y() - r.from.y()) : pathLength(r.from, r.lead);
        L += std::hypot(r.out.x() - end.x(), r.out.y() - end.y());
    }
    return s.areaRate > 0 ? L * partThickness(s) / s.areaRate : 0;
}

double pathLength(QPointF from, const std::vector<Seg> &segs) {
    double L = 0;
    for (const Seg &s : segs) {
        L += segLen(from, s);
        from = s.end;
    }
    return L;
}

bool canTab(const Cut &c) { return c.comp && !c.relief && !c.cont && !c.open && c.rough.empty() && !c.xyuv() && !c.segs.empty() && pathLength(c.entry, c.segs) > 1.0; }

double tabLength(const Cut &c, const Settings &s) { return std::min(c.of(s).tabLen, 0.25 * pathLength(c.entry, c.segs)); }

Program schedule(const std::vector<Cut> &cuts, const Settings &all) {
    Program pr;
    const bool sodick = all.machine == Machine::Sodick;
    const int total = int(cuts.size());
    const auto passes = [&](int i) { return 1 + skimCount(cuts[size_t(i)], all); };
    const auto tabbed = [&](int i) { return cuts[size_t(i)].of(all).tabs && canTab(cuts[size_t(i)]); };
    // Erkek parçada bağ kesilince parça düşer: ince pasolar bağdan önce biter, bağın yeri ince pasoya girmez (TRMN1)
    const auto drops = [&](int i) { return cuts[size_t(i)].of(all).kind == CutKind::Punch; };
    const auto unattended = [&](int i) { return cuts[size_t(i)].open || !cuts[size_t(i)].rough.empty(); };  // göbek düşmez, gece kesilebilir
    // Konturun k0..k1 pasoları, tel arada kesilmez
    const auto part = [&](int i, int k0, int k1, int phase) {
        const Cut &c = cuts[size_t(i)];
        const Settings &s = c.of(all);
        const int n = passes(i);
        const bool keep = all.machine != Machine::Sodick && size_t(i) + 1 < cuts.size() && cuts[size_t(i) + 1].cont;
        const bool zigzag = n > 1 && c.comp && !c.xyuv() && c.rough.empty() && !c.cont && !c.relief && (c.open || s.alternate);
        for (int k = k0; k <= k1; ++k) {
            const bool back = zigzag && k % 2 == 0;
            Run r;
            r.cut = i;
            r.pass = k;
            r.phase = phase;
            r.plain = !zigzag;
            r.thread = k == k0 && !(c.cont && k == 1 && all.machine != Machine::Sodick);
            r.from = c.start;
            r.lead = c.lead;
            r.on = c.entry;
            r.segs = c.segs;
            r.right = c.rightComp;
            r.cw = s.cw;
            r.out = c.open ? c.finish : c.start;
            if (back) {
                r.segs = reversed(c.entry, c.segs);
                r.lead = mirrored(c.lead);
                r.right = !r.right;
                r.cw = !r.cw;
                if (c.open) {
                    std::swap(r.from, r.out);
                    r.on = c.segs.empty() ? c.entry : c.segs.back().end;
                }
            }
            r.release = k == 1 && !c.open && c.rough.empty() && !c.cont;
            r.stop = s.stopForCore && r.release;
            r.cutWire = k == k1 && !keep;
            pr.runs.push_back(std::move(r));
        }
    };
    const auto full = [&](int i, int phase) { part(i, 1, passes(i), phase); };
    const auto finish = [&] {
        for (int i = 0; i < int(pr.runs.size()); ++i) {
            pr.minutes.push_back(runMinutes(pr.runs[size_t(i)], cuts[size_t(pr.runs[size_t(i)].cut)], all));
            (i < pr.day ? pr.nightMin : pr.dayMin) += pr.minutes.back();
        }
    };
    const auto offsetOf = [&](const Settings &s) { return std::fabs(s.offCut + all.offAdjust); };
    const auto awayOf = [&](const Settings &s) { return std::max({0.5, all.exitBack, 2 * offsetOf(s)}); };  // telafi kapanırken atığa çıkış
    const double over = 0.5;                                                                                 // bağ kesilirken iki uçta bindirme

    // Bağa kadar n paso. İleri geri kesilir, tel her seferinde baştan takılmaz.
    const auto body = [&](int i, int n) {
        const Cut &c = cuts[size_t(i)];
        const Settings &s = c.of(all);
        const double L = pathLength(c.entry, c.segs), tab = tabLength(c, all);
        QPointF p0;
        const std::vector<Seg> fw = sub(c.entry, c.segs, 0, L - tab, p0), back = reversed(c.entry, fw);
        const QPointF tip = offSide(c.entry, fw, c.rightComp, awayOf(s));
        const double dl = dist(c.start, c.entry);
        const QPointF home = sodick || dl < 1e-6 ? c.start : c.entry + (c.start - c.entry) * (std::min(std::max(all.exitBack, 2 * offsetOf(s)), dl) / dl);
        for (int k = 1; k <= n; ++k) {
            const bool fwd = k % 2 == 1;
            Run r;
            r.cut = i;
            r.pass = k;
            r.thread = k == 1;
            r.from = k == 1 ? c.start : fwd ? home : tip;
            if (k == 1) r.lead = c.lead;
            r.on = fwd ? c.entry : fw.back().end;
            r.segs = fwd ? fw : back;
            r.right = fwd ? c.rightComp : !c.rightComp;
            r.cw = fwd ? s.cw : !s.cw;
            r.out = fwd ? tip : home;
            r.cutWire = k == n;
            pr.runs.push_back(std::move(r));
        }
    };
    // Bağ: tel başlangıç deliğinden takılır, bağ geriye doğru kesilir; göbek alınınca (skims) ince pasolar
    const auto cutOff = [&](int i, int skims) {
        const Cut &c = cuts[size_t(i)];
        const Settings &s = c.of(all);
        const double L = pathLength(c.entry, c.segs), tab = tabLength(c, all);
        const double ov = std::min(over, 0.2 * (L - tab)), away = awayOf(s);
        QPointF a, b;
        const std::vector<Seg> last = sub(c.entry, c.segs, L - tab - ov, L, a);
        Run r;
        r.cut = i;
        r.pass = 1;
        r.phase = 1;
        r.tab = r.thread = r.release = true;
        r.stop = s.stopForCore;
        r.from = c.start;
        r.on = c.entry;
        r.segs = reversed(a, last);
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
            q.phase = 1;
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
    };

    if (all.sequence == Sequence::Phases) {
        // İşe göre: her aşama kendi sırasıyla. Ağızlı matrisin iki kesimi (aynı eleman) yan yana kalır.
        const auto order = [&](int phase) {
            const std::vector<int> &want = all.phaseOrder[size_t(phase)];
            std::vector<int> v(static_cast<size_t>(total));
            for (int i = 0; i < total; ++i) v[size_t(i)] = i;
            const auto rank = [&](int i) { return std::find(want.begin(), want.end(), cuts[size_t(i)].item) - want.begin(); };
            std::stable_sort(v.begin(), v.end(), [&](int a, int b) { return rank(a) < rank(b); });
            return v;
        };
        for (int i : order(0)) {
            if (unattended(i)) full(i, 0);
            else if (tabbed(i)) body(i, drops(i) ? passes(i) : 1);
        }
        pr.day = int(pr.runs.size());
        for (int i : order(1)) {
            if (unattended(i)) continue;
            if (tabbed(i)) cutOff(i, 0);
            else part(i, 1, 1, 1);
        }
        for (int i : order(2))
            if (!unattended(i) && passes(i) > 1 && !(tabbed(i) && drops(i))) part(i, 2, passes(i), 2);
        if (pr.day == int(pr.runs.size())) pr.day = 0;  // başında durulacak iş yok
        finish();
        return pr;
    }
    if (std::none_of(cuts.begin(), cuts.end(), [&](const Cut &c) { return c.of(all).tabs; })) {
        for (int i = 0; i < total; ++i) full(i, 0);
        finish();
        return pr;
    }
    // Gece: bağa kadar bütün pasolar. Gündüz: bağlar
    for (int i = 0; i < total; ++i) {
        if (tabbed(i)) body(i, cuts[size_t(i)].of(all).tabSkims || drops(i) ? passes(i) : 1);
        else if (unattended(i)) full(i, 0);
    }
    pr.day = int(pr.runs.size());
    for (int i = 0; i < total; ++i) {
        if (tabbed(i)) cutOff(i, drops(i) ? 0 : passes(i) - 1);
        else if (!unattended(i)) full(i, 1);
    }
    finish();
    return pr;
}

// ---------------- Kaldığı yerden devam ----------------
ResumeAt resumeFromLine(const std::vector<NcMark> &marks, const Program &pr, int n) {
    ResumeAt w;
    const NcMark *m = nullptr;
    for (const NcMark &q : marks)
        if (q.n <= n) m = &q;
    if (!m || pr.runs.empty()) return w;
    w.run = std::min(m->run, int(pr.runs.size()) - 1);
    const Run &r = pr.runs[size_t(w.run)];
    if (m->seg >= int(r.segs.size())) {  // paso bitmiş: sonraki pasonun başı
        if (w.run + 1 < int(pr.runs.size())) ++w.run;
        else w.at = pathLength(r.on, r.segs);
        return w;
    }
    // Yarım kalan satır baştan kesilir
    if (m->seg > 0) w.at = pathLength(r.on, std::vector<Seg>(r.segs.begin(), r.segs.begin() + m->seg));
    return w;
}

Resume resume(const std::vector<Cut> &cuts, const Settings &s, ResumeAt where) {
    Resume out;
    out.cuts = cuts;
    const Program all = schedule(cuts, s);
    if (all.runs.empty()) return out;
    int ri = std::clamp(where.run, 0, int(all.runs.size()) - 1);
    Program &pr = out.program;
    int next = ri;  // değişmeden devam eden ilk paso
    const Run &r0 = all.runs[size_t(ri)];
    const Cut &c = cuts[size_t(r0.cut)];
    const Settings &own = c.of(s);
    const double L = pathLength(r0.on, r0.segs), at = std::clamp(where.at, 0.0, L);
    out.brk = r0.on;
    {
        QPointF b;
        if (at > 1e-6 && !sub(r0.on, r0.segs, 0, at, b).empty()) out.brk = sub(r0.on, r0.segs, 0, at, b).back().end;
    }
    out.start = c.start;
    out.left = L - at;
    const bool simple = c.comp && !c.open && !c.xyuv() && (c.rough.empty() || r0.pass > 1);
    if (!r0.plain) {
        // İleri geri kesilen pasolar: telin takıldığı pasodan başlanır
        while (ri > 0 && !all.runs[size_t(ri)].thread) --ri;
        out.notes << QStringLiteral("İleri geri kesilen konturda tel ilk pasodan başlar ve açılmış yarıktan boş ilerler.");
        next = ri;
        out.left = L;
    } else if (!simple) {
        while (ri > 0 && !all.runs[size_t(ri)].thread && all.runs[size_t(ri)].cut == r0.cut && all.runs[size_t(ri)].pass > 1) --ri;
        out.notes << QStringLiteral("Bu kontur baştan kesilir (4 eksen, çizgi üstü ya da pulsuz kesim).");
        next = ri;
        out.left = L;
    } else {
        const double off = std::fabs(own.offCut + s.offAdjust), away = std::max({0.5, s.exitBack, 2 * off});
        const double ov = std::min(0.5, 0.2 * L);  // kalınan yerde bindirme
        int k = ri;
        QPointF from = c.start;
        for (; k < int(all.runs.size()) && all.runs[size_t(k)].cut == r0.cut; ++k) {
            Run r = all.runs[size_t(k)];
            r.custom = true;
            r.plain = false;
            r.thread = k == ri;
            if (at > 0.01) {
                out.backwards = true;
                const double b = std::max(0.0, at - ov);
                QPointF p;
                if (k == ri) {  // kalan kısım girişten geriye: eski yarıktan geçilmez
                    const std::vector<Seg> rest = sub(c.entry, c.segs, b, L, p);
                    r.segs = reversed(p, rest);
                    r.on = c.entry;
                    r.right = !c.rightComp;
                    r.cw = !own.cw;
                    r.out = offSide(r.on, r.segs, r.right, away);
                    from = r.out;
                } else {        // sonraki pasolar kalınan noktadan tam tur
                    r.segs = sub(c.entry, c.segs, b, L + b, p);
                    r.on = p;
                    r.from = r.out = from;
                    r.lead.clear();
                }
            }
            r.cutWire = false;
            pr.runs.push_back(std::move(r));
        }
        pr.runs.back().cutWire = true;
        next = k;
        if (next < int(all.runs.size()) && out.cuts[size_t(all.runs[size_t(next)].cut)].cont) out.cuts[size_t(all.runs[size_t(next)].cut)].cont = false;
        if (pr.runs.front().release) out.notes << QStringLiteral("Kalan kısım bitince göbek düşer: M00'da göbeği al.");
    }
    const int skip = ri;
    for (int k = next; k < int(all.runs.size()); ++k) {
        Run r = all.runs[size_t(k)];
        if (r.pass == 1 && r.plain && !out.cuts[size_t(r.cut)].cont) r.thread = true;
        pr.runs.push_back(std::move(r));
    }
    // İlk kesilen ağızsa tel yeniden takılır
    if (!pr.runs.empty()) out.cuts[size_t(pr.runs.front().cut)].cont = false;
    pr.day = std::max(0, all.day - skip);
    for (int i = 0; i < int(pr.runs.size()); ++i) {
        pr.minutes.push_back(runMinutes(pr.runs[size_t(i)], cuts[size_t(pr.runs[size_t(i)].cut)], s));
        (i < pr.day ? pr.nightMin : pr.dayMin) += pr.minutes.back();
    }
    return out;
}
}  // namespace wire
