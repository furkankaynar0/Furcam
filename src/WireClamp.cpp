#include "WireClamp.h"

#include <algorithm>
#include <cmath>

namespace wire {
namespace {
double toBox(QPointF p, const Clamp &c) {
    const double x = std::max(0.0, std::fabs(p.x() - c.at.x()) - c.w / 2), y = std::max(0.0, std::fabs(p.y() - c.at.y()) - c.d / 2);
    return std::hypot(x, y);
}
// Doğru parçasının kutuya en yakın yeri: uzaklık parça boyunca dışbükeydir
double toBox(QPointF a, QPointF b, const Clamp &c, QPointF &at) {
    double lo = 0, hi = 1;
    for (int i = 0; i < 40; ++i) {
        const double u = lo + (hi - lo) / 3, v = hi - (hi - lo) / 3;
        if (toBox(a + (b - a) * u, c) <= toBox(a + (b - a) * v, c)) hi = v;
        else lo = u;
    }
    at = a + (b - a) * lo;
    return toBox(at, c);
}
}  // namespace

std::vector<ClampHit> clampHits(const std::vector<Cut> &cuts, const Settings &s, const Program &pr) {
    std::vector<ClampHit> out;
    if (s.clamps.empty() || cuts.empty()) return out;
    const double r = s.headDia / 2, thick = partThickness(s);
    QPointF last = cuts.front().start;
    for (int ri = 0; ri < int(pr.runs.size()); ++ri) {
        const Run &run = pr.runs[size_t(ri)];
        const Cut &c = cuts[size_t(run.cut)];
        // Eğik telde kafa, telin ölçü düzleminden kaydığı kadar yana gider
        const double lean = std::tan(std::fabs(c.taper) * 3.14159265358979 / 180) * (thick + s.headGap);
        const auto check = [&](const std::vector<QPointF> &path, bool upper, bool rapid) {
            for (int k = 0; k < int(s.clamps.size()); ++k) {
                const Clamp &cl = s.clamps[size_t(k)];
                if (cl.below == upper || cl.h <= s.headGap) continue;
                for (size_t i = 0; i < path.size(); ++i) {
                    QPointF at;
                    const double deep = r + (rapid ? 0 : lean) - toBox(path[i ? i - 1 : 0], path[i], cl, at);
                    if (deep <= 1e-6) continue;
                    const auto same = std::find_if(out.begin(), out.end(), [&](const ClampHit &h) {
                        return h.clamp == k && h.rapid == rapid && cuts[size_t(pr.runs[size_t(h.run)].cut)].item == c.item;
                    });
                    if (same == out.end()) out.push_back({ri, k, upper, rapid, deep, at});
                    else if (deep > same->depth + 1e-6) *same = {ri, k, upper, rapid, deep, at};
                }
            }
        };
        std::vector<QPointF> lead = tessellateSegs(run.from, run.lead, 0.05), up;
        if (run.lead.empty()) lead.push_back(run.on);
        std::vector<QPointF> body;
        if (c.xyuv()) {
            body = c.lower;
            up = c.upper;
        } else {
            body = tessellateSegs(run.on, run.segs, 0.05);
        }
        if (!c.rough.empty() && run.pass == 1)
            for (const QPointF &p : tessellateSegs(c.start, c.rough, 0.05)) lead.push_back(p);
        std::vector<QPointF> low = lead, high = lead;
        low.insert(low.end(), body.begin(), body.end());
        high.insert(high.end(), up.empty() ? body.begin() : up.begin(), up.empty() ? body.end() : up.end());
        low.push_back(run.out);
        high.push_back(run.out);
        for (bool upper : {true, false}) {
            if (run.thread) check({last, run.from}, upper, true);
            check(upper ? high : low, upper, false);
        }
        last = run.out;
    }
    // Kesimde de çarpıyorsa boştaki geçiş ayrıca yazılmaz
    out.erase(std::remove_if(out.begin(), out.end(), [&](const ClampHit &h) {
        return h.rapid && std::any_of(out.begin(), out.end(), [&](const ClampHit &g) { return !g.rapid && g.clamp == h.clamp && g.depth >= h.depth - 1e-6; });
    }), out.end());
    return out;
}

QStringList clampTexts(const std::vector<ClampHit> &hits, const std::vector<Cut> &cuts, const Program &pr, const std::vector<QString> &names) {
    QStringList out;
    for (const ClampHit &h : hits) {
        const int item = cuts[size_t(pr.runs[size_t(h.run)].cut)].item;
        const QString name = item >= 0 && size_t(item) < names.size() ? names[size_t(item)] : QStringLiteral("?");
        out << QStringLiteral("%1 %2 %3 kafa %4. pabuca %5 mm giriyor.")
                   .arg(name, h.rapid ? QStringLiteral("konturuna giderken") : QStringLiteral("kesilirken"), h.upper ? QStringLiteral("üst") : QStringLiteral("alt"))
                   .arg(h.clamp + 1)
                   .arg(h.depth, 0, 'f', 1);
    }
    return out;
}

}  // namespace wire
