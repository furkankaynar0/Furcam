#include "Facing.h"

#include "LeadLink.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>

using namespace Clipper2Lib;

namespace {

constexpr double kPi = 3.14159265358979323846;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

PathD rectPath(double x0, double y0, double x1, double y1) { return PathD{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }

std::vector<double> faceLevels(double top, double bottom, double step) {
    std::vector<double> z;
    if (bottom > top - 1e-9) {
        z.push_back(bottom);  // tek seviye (başlangıç = kesme derinliği): yüzeyi bir kez sıyır
        return z;
    }
    if (step <= 1e-6) {
        z.push_back(bottom);  // paso miktarı boş: tek paso
        return z;
    }
    const int n = std::max(1, static_cast<int>(std::ceil((top - bottom) / step - 1e-9)));
    for (int k = 1; k <= n; ++k) z.push_back(top - (top - bottom) * k / n);
    return z;
}

QPointF rot(QPointF q, double c, double s) { return QPointF(q.x() * c - q.y() * s, q.x() * s + q.y() * c); }

// Bir seviyede, bir bölgede paralel pasolar (açılı). Her paso ayrı kesim.
std::vector<leadlink::Cut> parallelCuts(const PathD &poly, const OpParams &p, double D, double z, double zTop, int group, double res) {
    std::vector<leadlink::Cut> cuts;
    const double R = D / 2.0;
    const double a = p.angleDeg * kPi / 180.0, c = std::cos(a), s = std::sin(a);
    // Bölgeyi -açı kadar döndür: pasolar +X boyunca
    PathD r;
    for (const PointD &q : poly) {
        const QPointF t = rot(QPointF(q.x, q.y), c, -s);
        r.emplace_back(t.x(), t.y());
    }
    const RectD bb = GetBounds(r);
    const double step = std::max(0.05, D * std::clamp(p.stepOverPct, 1.0, 100.0) / 100.0);
    std::vector<double> ys;
    const double y0 = bb.top + step - R;           // ilk paso: kenardan yan paso kadar kavrar
    const double yNeed = bb.bottom - R;            // son paso en az buraya kadar (kenar tamamen kesilir)
    if (yNeed <= y0 + 1e-9) {
        ys.push_back((bb.top + bb.bottom) / 2);
    } else if (p.faceEvenLast) {
        // Son pasoyu düzenle: son paso da kenardan yan paso kadar taşar, aradaki pasolar eşit
        const double yL = bb.bottom + R - step;
        const int n = std::max(1, static_cast<int>(std::ceil((yL - y0) / step - 1e-9)));
        for (int k = 0; k <= n; ++k) ys.push_back(y0 + (yL - y0) * k / n);
    } else {
        for (double y = y0; y < yNeed + step - 1e-9; y += step) {
            ys.push_back(std::min(y, yNeed));
            if (y >= yNeed - 1e-9) break;
        }
    }
    // Frezeleme tipi: sol = kesme yönünün solundaki (+Y) kenardan başla, sağ = -Y kenarından
    const bool fromLeft = p.faceSide == 0;
    if (fromLeft) std::reverse(ys.begin(), ys.end());
    // İşleme yönü: tırmanma = malzeme sağda. Pasolar -Y'ye ilerliyorsa (soldan) +X yönü tırmanmadır.
    bool plusX = fromLeft ? (p.cutDir != 1) : (p.cutDir == 1);
    const PathsD region{r};
    for (size_t k = 0; k < ys.size(); ++k) {
        const double y = ys[k];
        // Bant içindeki bölge genişliği
        const PathsD band = Intersect(region, PathsD{rectPath(bb.left - 1, y - R, bb.right + 1, y + R)}, FillRule::NonZero, 4);
        if (band.empty()) continue;
        const RectD bx = GetBounds(band);
        const double xa = bx.left - R - 1.0, xb = bx.right + R + 1.0;  // takım tamamen dışarıdan girer / çıkar
        QPointF A(plusX ? xa : xb, y), B(plusX ? xb : xa, y);
        leadlink::Cut cut;
        for (const QPointF &q : {A, B}) {
            const QPointF w = rot(q, c, s);
            cut.pts.push_back(QVector3D(float(w.x()), float(w.y()), float(z)));
        }
        // Malzeme ilerleme yönündedir; giriş / çıkış ters taraftan
        const double progress = fromLeft ? -1.0 : 1.0;  // döndürülmüş çerçevede Y ilerleme yönü
        const double leftDotProgress = (plusX ? 1.0 : -1.0) * progress;  // sol normal (+X için +Y) ile ilerleme
        cut.away = leftDotProgress > 0 ? -1 : 1;
        cut.topZ = zTop;
        cut.outsideStart = true;
        cut.group = group;
        cuts.push_back(std::move(cut));
        if (p.cutDir == 2) plusX = !plusX;  // karışık: zikzak
    }
    // Yuvarla + karışık: ardışık pasolar tek yola birleştirilip dönüş köşeleri yuvarlatılır
    if (p.leadRound && p.leadRoundDist > 1e-6 && p.cutDir == 2 && cuts.size() > 1) {
        std::vector<QPointF> line;
        for (const auto &ct : cuts)
            for (const QVector3D &q : ct.pts) line.emplace_back(q.x(), q.y());
        const std::vector<QPointF> f = leadlink::fillet(line, p.leadRoundDist, false, res);
        leadlink::Cut one = cuts.front();
        one.pts.clear();
        for (const QPointF &q : f) one.pts.push_back(QVector3D(float(q.x()), float(q.y()), float(z)));
        cuts.assign(1, one);
    }
    return cuts;
}

// En büyük içe ofset (bölge boşalana kadar)
double maxInset(const PathD &poly) {
    double lo = 0, hi = 1;
    const RectD bb = GetBounds(poly);
    hi = std::max(bb.Width(), bb.Height());
    for (int it = 0; it < 30; ++it) {
        const double m = (lo + hi) / 2;
        if (InflatePaths(PathsD{poly}, -m, JoinType::Miter, EndType::Polygon, 4.0, 4).empty()) hi = m;
        else lo = m;
    }
    return lo;
}

// Dışarıdan içeriye halkalar
std::vector<leadlink::Cut> spiralCuts(const PathD &poly, const OpParams &p, double D, double z, double zTop, int group, double res, QPointF &pos,
                                      bool havePos) {
    std::vector<leadlink::Cut> cuts;
    const double R = D / 2.0;
    const double step = std::max(0.05, D * std::clamp(p.stepOverPct, 1.0, 100.0) / 100.0);
    const double T = maxInset(poly);
    const double o0 = R - step;                          // ilk halka kenardan yan paso kadar kavrar
    const double oF = std::max(R - T, -T + 0.01);        // son halka: orta tamamen kesilir
    std::vector<double> offs;
    if (oF >= o0 - 1e-9) {
        offs.push_back(std::max(o0, -T + 0.01));
    } else if (p.faceEvenLast) {
        const int n = std::max(1, static_cast<int>(std::ceil((o0 - oF) / step - 1e-9)));
        for (int k = 0; k <= n; ++k) offs.push_back(o0 - (o0 - oF) * k / n);
    } else {
        for (double o = o0; o > oF + 1e-9; o -= step) offs.push_back(o);
        if (offs.empty() || offs.back() > oF + 1e-6) offs.push_back(oF);
    }
    const double a = (p.angleDeg + (p.faceSide == 0 ? 90.0 : -90.0)) * kPi / 180.0;
    const QPointF startDir(std::cos(a), std::sin(a));
    bool cw = p.cutDir != 1;  // aynı yönlü (tırmanma, malzeme içeride = sağda): saat yönü
    bool first = true;
    for (double o : offs) {
        PathsD rings = InflatePaths(PathsD{poly}, o, o > 0 ? JoinType::Round : JoinType::Miter, EndType::Polygon, 2.0, 4, std::max(0.005, res * 0.25));
        for (PathD &ring : rings) {
            if (ring.size() < 3) continue;
            // Yön: Clipper dış halkaları saat yönü tersi verir
            const bool isCCW = Area(ring) > 0;
            if (cw == isCCW) std::reverse(ring.begin(), ring.end());
            std::vector<QPointF> pts;
            for (const PointD &q : ring) pts.emplace_back(q.x, q.y);
            if (p.leadRound && p.leadRoundDist > 1e-6) {
                pts.push_back(pts.front());
                pts = leadlink::fillet(pts, p.leadRoundDist, true, res);
                pts.pop_back();
            }
            // Başlangıç: ilk halkada açı / frezeleme tipi yönündeki nokta, sonra en yakın nokta
            size_t best = 0;
            double bv = -1e300;
            for (size_t k = 0; k < pts.size(); ++k) {
                const double v = (first || !havePos) ? (pts[k].x() * startDir.x() + pts[k].y() * startDir.y()) : -hyp(pts[k], pos);
                if (v > bv) bv = v, best = k;
            }
            std::rotate(pts.begin(), pts.begin() + static_cast<long>(best), pts.end());
            pts.push_back(pts.front());
            leadlink::Cut cut;
            if (first) {
                // Dışarıdan radyal giriş: takım tamamen malzeme dışından girer
                const QPointF d = pts[1] - pts[0];
                const double L = std::max(1e-9, std::hypot(d.x(), d.y()));
                const QPointF u = d / L;
                const QPointF out = cw ? QPointF(-u.y(), u.x()) : QPointF(u.y(), -u.x());  // halkanın dışı
                const QPointF e0 = pts[0] + out * (step + 1.0);
                cut.pts.push_back(QVector3D(float(e0.x()), float(e0.y()), float(z)));
            }
            for (const QPointF &q : pts) cut.pts.push_back(QVector3D(float(q.x()), float(q.y()), float(z)));
            cut.away = cw ? 1 : -1;  // saat yönünde dış taraf soldadır
            cut.topZ = zTop;
            cut.outsideStart = first;
            cut.group = group;
            pos = pts.back();
            havePos = true;
            first = false;
            cuts.push_back(std::move(cut));
        }
        if (p.cutDir == 2) cw = !cw;  // karışık: halka halka yön değiştir
    }
    return cuts;
}

bool pointInAny(const PathsD &polys, QPointF q) {
    for (const PathD &pl : polys)
        if (PointInPolygon(PointD(q.x(), q.y()), pl) != PointInPolygonResult::IsOutside) return true;
    return false;
}

}  // namespace

bool computeFacingEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    const double D = tool.diameter, R = D / 2.0;
    const double so = std::max(0.0, p.stockOffset);  // ctx.stock zaten kütük ofsetiyle büyütüldü
    // ---- Kütük tipi: işlenecek alan ----
    PathsD region;
    if (p.faceStock == 0) {
        if (ctx.drawing)
            for (int gi : p.geometry) {
                if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
                const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
                if (!pl.closed || pl.pts.size() < 3) continue;
                PathD q;
                for (const QPointF &v : pl.pts) q.emplace_back(v.x(), v.y());
                region.push_back(q);
            }
        if (region.empty()) op.warnings << QStringLiteral("Kütük tipi Profil: Sınır sayfasında kapalı çizim seçilmedi; mevcut kütük kullanıldı.");
        else if (so > 1e-6) region = InflatePaths(region, so, JoinType::Round, EndType::Polygon, 2.0, 4);
    } else if (p.faceStock == 1 && ctx.model.valid) {
        region.push_back(rectPath(ctx.model.min.x() - so, ctx.model.min.y() - so, ctx.model.max.x() + so, ctx.model.max.y() + so));
    }
    if (region.empty()) {
        if (ctx.stockCyl) {
            PathD c;
            const int n = 128;
            for (int k = 0; k < n; ++k) {
                const double a = 6.283185307179586 * k / n;
                c.emplace_back(ctx.stockC.x() + (ctx.stockR + so) * std::cos(a), ctx.stockC.y() + (ctx.stockR + so) * std::sin(a));
            }
            region.push_back(c);
        } else
            region.push_back(rectPath(ctx.stock.min.x(), ctx.stock.min.y(), ctx.stock.max.x(), ctx.stock.max.y()));
    }
    region = Union(region, FillRule::NonZero, 4);
    // Bölgeler: yalnız dış sınırlar (yüzey frezede delikler üstünden geçilir)
    std::vector<PathD> comps;
    for (const PathD &q : region)
        if (Area(q) > 0) comps.push_back(q);
    if (comps.empty()) {
        op.warnings << QStringLiteral("İşlenecek alan boş.");
        return false;
    }
    // ---- Seviyeler ----
    const double stockTop = ctx.stock.max.z();
    const double top = p.useStockTop ? stockTop : p.topZ;
    const auto zs = faceLevels(top, p.bottomZ, p.stepDown);
    const double res = std::clamp(p.resolution * 10.0, 0.05, 1.0);

    std::vector<leadlink::Cut> all;
    QPointF pos;
    bool havePos = false;
    auto addLevel = [&](size_t ci, size_t li) {
        const double z = zs[li];
        const double zTop = li == 0 ? std::max(top, z) : zs[li - 1];
        const int group = static_cast<int>(li * 1000 + ci);
        std::vector<leadlink::Cut> c = p.faceStrategy == 0 ? spiralCuts(comps[ci], p, D, z, zTop, group, res, pos, havePos)
                                                           : parallelCuts(comps[ci], p, D, z, zTop, group, res);
        // Kalkmadan kes: paralel pasolar seviye seviye tersine dizilir (bir sonraki seviye bulunulan yerden başlar)
        if (p.noLiftCut && p.faceStrategy == 1 && havePos && !c.empty()) {
            const QPointF a(c.front().pts.front().x(), c.front().pts.front().y()), b(c.back().pts.back().x(), c.back().pts.back().y());
            if (hyp(b, pos) < hyp(a, pos)) {
                std::reverse(c.begin(), c.end());
                for (auto &ct : c) {
                    std::reverse(ct.pts.begin(), ct.pts.end());
                    ct.away = -ct.away;
                }
            }
        }
        if (!c.empty()) {
            pos = QPointF(c.back().pts.back().x(), c.back().pts.back().y());
            havePos = true;
        }
        for (auto &ct : c) all.push_back(std::move(ct));
    };
    // Bölgesel işle: her bölge tüm seviyeleriyle bitirilir; değilse seviye seviye tüm bölgeler
    if (p.regional) {
        for (size_t ci = 0; ci < comps.size(); ++ci)
            for (size_t li = 0; li < zs.size(); ++li) addLevel(ci, li);
    } else {
        for (size_t li = 0; li < zs.size(); ++li)
            for (size_t ci = 0; ci < comps.size(); ++ci) addLevel(ci, li);
    }
    if (all.empty()) {
        op.warnings << QStringLiteral("Yüzey temizleme yolu oluşmadı.");
        return false;
    }
    // ---- Giriş / çıkış ve bağlantılar ----
    leadlink::Env e;
    e.safeTop = stockTop + p.safeZ;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = res;
    e.noLift = p.noLiftCut;
    if (p.faceStock != 2) {
        // Alan dışında kütük olabilir: dışarı taşan bağlantılar ham parça üstünden geçer
        const PathsD grown = InflatePaths(PathsD(comps.begin(), comps.end()), R, JoinType::Round, EndType::Polygon, 2.0, 4);
        e.linkTop = [grown, stockTop](QPointF a, QPointF b) {
            const int n = std::max(2, static_cast<int>(std::ceil(hyp(a, b) / 2.0)));
            for (int k = 0; k <= n; ++k)
                if (!pointInAny(grown, a + (b - a) * (double(k) / n))) return stockTop;
            return -1e30;
        };
    }
    leadlink::build(all, p, e, op.path);
    return !op.path.moves.empty();
}
