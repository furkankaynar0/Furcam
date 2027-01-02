#include "Operations.h"
#include "Parallel.h"
#include "HoldingTabs.h"
#include "PathEdit.h"
#include "Strategies.h"

#include "Adaptive.h"
#include "Checks.h"
#include "HeightMap.h"
#include "Roughing.h"
#include "PathTransform.h"
#include "PathOptions.h"
#include "Facing.h"
#include "RotaryPocket.h"
#include "RotaryContact.h"
#include "RoughExtras.h"
#include "Simulation.h"
#include "SurfaceSelect.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <QHash>
#include <array>
#include <atomic>
#include <deque>
#include <thread>
#include <functional>
#include <unordered_map>

namespace {

constexpr double kPi = 3.14159265358979323846;
using namespace Clipper2Lib;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
double slopeDeg(const HeightMap &h, int i, int j);

const Tool *findTool(const MachiningContext &ctx, int number) {
    if (!ctx.tools) return nullptr;
    for (const Tool &t : ctx.tools->tools)
        if (t.number == number) return &t;
    return nullptr;
}

// Takım yolu oluşturucu: hareketleri ekler, gereksiz tekrarları atar
struct PathBuilder {
    Toolpath &tp;
    double safeZ;
    QVector3D cur;
    bool hasCur = false;

    PathBuilder(Toolpath &t, double s) : tp(t), safeZ(s) {}

    void add(Move::Type t, const QVector3D &p) {
        if (hasCur && (p - cur).lengthSquared() < 1e-10) return;
        tp.moves.push_back({t, p});
        cur = p;
        hasCur = true;
    }
    void rapid(double x, double y, double z) { add(Move::Rapid, QVector3D(float(x), float(y), float(z))); }
    void feed(double x, double y, double z) { add(Move::Feed, QVector3D(float(x), float(y), float(z))); }
    void plunge(double x, double y, double z) { add(Move::Plunge, QVector3D(float(x), float(y), float(z))); }

    // Güvenli yükseklikten XY'ye gel
    void rapidAbove(double x, double y) {
        if (hasCur && cur.z() < safeZ - 1e-6) rapid(cur.x(), cur.y(), safeZ);
        rapid(x, y, safeZ);
    }
    void retract() {
        if (hasCur) rapid(cur.x(), cur.y(), safeZ);
    }
};

// Kapalı yol boyunca, zFrom'dan zTo'ya rampayla inerek ilerle; bittiğinde takım zTo'da ve yolun
// başlangıç noktasındadır (gerekirse birden çok tur atar).
void rampAlongClosed(PathBuilder &b, const std::vector<QPointF> &ring, double zFrom, double zTo, double angleDeg) {
    const size_t n = ring.size();
    if (n < 2) return;
    const double slope = std::tan(std::clamp(angleDeg, 0.5, 45.0) * kPi / 180.0);
    const double needLen = (zFrom - zTo) / slope;
    b.feed(ring[0].x(), ring[0].y(), zFrom);
    double travelled = 0;
    size_t i = 0;
    // Gerekli uzunluk tamamlanana kadar yolu takip et
    while (travelled < needLen - 1e-9) {
        const QPointF a = ring[i % n], c = ring[(i + 1) % n];
        const double L = hyp(a, c);
        if (L < 1e-9) {
            ++i;
            continue;
        }
        if (travelled + L >= needLen) {
            const double u = (needLen - travelled) / L;
            const QPointF p = a + (c - a) * u;
            b.feed(p.x(), p.y(), zTo);
            // Kalan köşeleri zTo'da izleyerek başlangıç noktasına (ring[0]) dön
            for (size_t k = (i + 1) % n; k != 0; k = (k + 1) % n) b.feed(ring[k].x(), ring[k].y(), zTo);
            break;
        }
        travelled += L;
        b.feed(c.x(), c.y(), zFrom - travelled * slope);
        ++i;
    }
    b.feed(ring[0].x(), ring[0].y(), zTo);
}

// Açık bir doğru parçası üzerinde ileri geri rampa (zFrom -> zTo), sonunda takım (x0,y0,zTo) noktasında
void rampOnSegment(PathBuilder &b, QPointF p0, QPointF p1, double zFrom, double zTo, double angleDeg) {
    const double slope = std::tan(std::clamp(angleDeg, 0.5, 45.0) * kPi / 180.0);
    const double L = std::max(hyp(p0, p1), 1e-6);
    double z = zFrom;
    b.feed(p0.x(), p0.y(), z);
    bool toEnd = true;
    int guard = 0;
    while (z > zTo + 1e-9 && guard++ < 1000) {
        const double dz = std::min(z - zTo, L * slope);
        const double frac = dz / (L * slope);
        const QPointF from = toEnd ? p0 : p1, to = toEnd ? p1 : p0;
        const QPointF q = from + (to - from) * frac;
        z -= dz;
        b.feed(q.x(), q.y(), z);
        if (frac < 1.0 - 1e-9) {
            // Hedefe ulaşıldı ama segmentin ortasında; başlangıca geri dön
            b.feed(p0.x(), p0.y(), zTo);
            return;
        }
        toEnd = !toEnd;
    }
    b.feed(p0.x(), p0.y(), zTo);
}

// Kesme seviyeleri. even: toplam derinlik eşit pasolara bölünür; değilse tam paso, kalan en sonda.
std::vector<double> levels(double top, double bottom, double step, bool even = true) {
    std::vector<double> z;
    if (step <= 0) step = 1;
    if (bottom >= top) return z;
    const int n = std::max(1, static_cast<int>(std::ceil((top - bottom) / step - 1e-9)));
    for (int k = 1; k <= n; ++k) z.push_back(even ? top - (top - bottom) * k / n : std::max(bottom, top - step * k));
    return z;
}

// Kapalı halkada helis için uygun merkez ara (allowed: takım merkezinin bulunabileceği yer). Bulursa true.
bool findHelix(const std::vector<QPointF> &ring, double rMax, double rMin, const std::function<bool(QPointF)> &allowed, QPointF &center, double &radius) {
    if (!allowed || ring.empty()) return false;
    const QPointF a = ring.front();
    for (double r = rMax; r >= rMin - 1e-9; r *= 0.75) {
        for (int k = 0; k < 8; ++k) {
            const double ang = k * kPi / 4;
            const QPointF c = a + QPointF(std::cos(ang), std::sin(ang)) * r;
            bool ok = true;
            for (int s = 0; s < 24 && ok; ++s) ok = allowed(c + QPointF(std::cos(2 * kPi * s / 24), std::sin(2 * kPi * s / 24)) * r);
            if (ok) {
                center = c;
                radius = r;
                return true;
            }
        }
        if (r <= rMin + 1e-9) break;
    }
    return false;
}

// Malzemeye giriş (Yaklaşma sekmesi): otomatik / helis / rampa / dik dalış. Takım (ring[0], zFrom)'dadır;
// sonunda (ring[0], z)'de olur. openFree: başlangıç noktası malzeme dışında (dış kontur) -> otomatikte dik iner.
void enterMaterial(PathBuilder &b, const std::vector<QPointF> &ring, bool closed, double zFrom, double z, const OpParams &p, double D,
                   const std::function<bool(QPointF)> &allowed, bool startFree, int *plungeNoCenter) {
    const QPointF a = ring.front();
    b.feed(a.x(), a.y(), zFrom);
    const double depth = zFrom - z;
    if (depth <= 1e-9) return;
    int mode = p.approach;  // 0 otomatik, 1 helis, 2 rampa, 3 dik
    if (mode == 0) mode = (startFree || depth <= p.maxPlunge + 1e-9) ? 3 : 2;
    else if (depth <= p.maxPlunge + 1e-9 && mode != 3) mode = 3;  // ince malzemede doğrudan dalınır
    if (mode == 1) {
        QPointF c;
        double r = 0;
        const double rMax = std::max(0.05, D * std::clamp(p.maxHelixPct, 1.0, 200.0) / 200.0);
        const double rMin = std::max(0.05, D * std::clamp(p.minHelixPct, 1.0, 200.0) / 200.0);
        if (findHelix(ring, rMax, rMin, allowed, c, r)) {
            const double slope = std::tan(std::clamp(p.rampAngle, 0.5, 45.0) * kPi / 180.0);
            const double a0 = std::atan2(a.y() - c.y(), a.x() - c.x());
            const int turns = std::max(1, static_cast<int>(std::ceil(depth / std::max(1e-6, 2 * kPi * r * slope))));
            const int steps = turns * 24;
            const double sgn = p.climb ? 1.0 : -1.0;
            for (int s = 1; s <= steps; ++s) {
                const double ang = a0 + sgn * 2 * kPi * s / 24;
                const QPointF q = s == steps ? a : c + QPointF(std::cos(ang), std::sin(ang)) * r;
                b.feed(q.x(), q.y(), zFrom - depth * s / steps);
            }
            b.feed(a.x(), a.y(), z);
            return;
        }
        mode = 2;  // helis sığmadı: rampa
    }
    if (mode == 2 && ring.size() >= 2) {
        if (closed) rampAlongClosed(b, ring, zFrom, z, p.rampAngle);
        else rampOnSegment(b, ring.front(), ring[1], zFrom, z, p.rampAngle);
        return;
    }
    if (!startFree && !p.centerCutting && depth > 0.05 && plungeNoCenter) ++*plungeNoCenter;
    b.plunge(a.x(), a.y(), z);
}

// Köşe yumuşatma (2D): inward=true takım bölgesi halkanın içi (cep, iç kontur) -> açma (içe-dışa ofset);
// inward=false (dış kontur) -> kapama. Yol hep serbest tarafa kayar, parça oyulmaz.
PathsD smoothPaths(const PathsD &in, double r, bool inward) {
    if (r <= 1e-6) return in;
    const double s = inward ? -1.0 : 1.0;
    PathsD a = InflatePaths(in, s * r, JoinType::Round, EndType::Polygon, 2.0, 3);
    PathsD b2 = InflatePaths(a, -s * r, JoinType::Round, EndType::Polygon, 2.0, 3);
    return b2.empty() ? in : b2;
}

PathD toPath(const std::vector<QPointF> &pts) {
    PathD p;
    p.reserve(pts.size());
    for (const auto &q : pts) p.emplace_back(q.x(), q.y());
    return p;
}

std::vector<QPointF> fromPath(const PathD &p) {
    std::vector<QPointF> v;
    v.reserve(p.size());
    for (const auto &q : p) v.emplace_back(q.x, q.y);
    return v;
}

// Halkayı verilen noktaya en yakın köşeden başlayacak şekilde döndür
void rotateToNearest(std::vector<QPointF> &ring, QPointF p) {
    if (ring.empty()) return;
    size_t best = 0;
    double bd = 1e300;
    for (size_t i = 0; i < ring.size(); ++i) {
        const double d = hyp(ring[i], p);
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    std::rotate(ring.begin(), ring.begin() + static_cast<long>(best), ring.end());
}

void closeRing(PathBuilder &b, const std::vector<QPointF> &ring, double z) {
    for (const auto &q : ring) b.feed(q.x(), q.y(), z);
    b.feed(ring.front().x(), ring.front().y(), z);
}

// ---------------- İşlem hesaplayıcıları ----------------

bool computeFacing(Operation &op, const MachiningContext &ctx, const Tool &tool) { return computeFacingEc(op, ctx, tool); }

// Döngü (twizzle) köşe: boş tarafa bakan keskin köşede takım kenar uzantısında ilerleyip bir döngüyle
// sonraki kenarın uzantısına döner (köşe keskin kalır, takım durmaz). inside: malzeme poligonun dışında.
static PathsD loopCorners(const PathsD &in, bool inside, double L) {
    PathsD out;
    for (const PathD &src : in) {
        const size_t n = src.size();
        if (n < 3) {
            out.push_back(src);
            continue;
        }
        const bool ccw = Area(src) > 0;
        PathD r;
        for (size_t i = 0; i < n; ++i) {
            const PointD a = src[(i + n - 1) % n], v = src[i], b = src[(i + 1) % n];
            double ux = v.x - a.x, uy = v.y - a.y, wx = b.x - v.x, wy = b.y - v.y;
            const double lu = std::hypot(ux, uy), lw = std::hypot(wx, wy);
            if (lu < 1e-6 || lw < 1e-6) {
                r.push_back(v);
                continue;
            }
            ux /= lu, uy /= lu, wx /= lw, wy /= lw;
            double cr = ux * wy - uy * wx;
            if (!ccw) cr = -cr;
            const double turn = std::acos(std::clamp(ux * wx + uy * wy, -1.0, 1.0));
            // Dış konturda dışbükey, iç konturda içbükey köşe boş tarafa bakar
            const bool free = inside ? cr < 0 : cr > 0;
            if (!free || turn < 30.0 * kPi / 180.0 || lu < L || lw < L) {
                r.push_back(v);
                continue;
            }
            const PointD A{v.x + ux * L, v.y + uy * L}, B{v.x - wx * L, v.y - wy * L};
            const PointD P1{A.x + ux * L, A.y + uy * L}, P2{B.x - wx * L, B.y - wy * L};
            r.push_back(v);
            const int N = 16;
            for (int k = 0; k <= N; ++k) {
                const double t = double(k) / N, mt = 1 - t;
                r.push_back({mt * mt * mt * A.x + 3 * mt * mt * t * P1.x + 3 * mt * t * t * P2.x + t * t * t * B.x,
                             mt * mt * mt * A.y + 3 * mt * mt * t * P1.y + 3 * mt * t * t * P2.y + t * t * t * B.y});
            }
            r.push_back(v);
        }
        out.push_back(std::move(r));
    }
    return out;
}

bool computeContour(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Kontur için çizimden eleman veya modelden unsur seçin.");
        return false;
    }
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    const double R = tool.diameter / 2.0, D = tool.diameter;
    const double ad = std::max(0.05, p.approachDist);
    const auto zs = levels(p.topZ, p.bottomZ, p.stepDown, p.evenSteps);
    if (zs.empty()) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    const double w = D * std::max(0.0, p.finalStepPct) / 100.0;  // son paso yana kayma
    const double rs = p.minRadius > 1e-6 ? p.minRadius : 0.2 * R;
    struct Job {
        std::vector<std::vector<QPointF>> rings;
        std::vector<PathD> polys;
        bool closed = true;
        int side = 2;  // 0 dış, 1 iç, 2 çizgi üzerinde / açık
    };
    std::vector<Job> jobs;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        Job j;
        j.closed = pl.closed;
        if (!pl.closed || p.side == ContourSide::On) {
            j.rings.push_back(pl.pts);
            j.polys.push_back(toPath(pl.pts));
        } else {
            j.side = p.side == ContourSide::Outside ? 0 : 1;
            PathD src = toPath(pl.pts);
            if (Area(src) < 0) std::reverse(src.begin(), src.end());
            std::vector<double> dists;
            if (w > 1e-6) dists.push_back(R + p.allowance + w);  // önce duvardan w uzakta
            dists.push_back(R + p.allowance);                    // sonra duvar (son paso)
            for (double dd : dists) {
                const double d = (j.side == 0 ? 1.0 : -1.0) * dd;
                const JoinType jt = p.contourCorner == 0 ? JoinType::Round : JoinType::Miter;
                PathsD off = InflatePaths(PathsD{src}, d, jt, EndType::Polygon, 4.0, 3);
                if (p.contourCorner == 2) off = loopCorners(off, j.side == 1, std::max(0.5, 0.5 * R));
                if (p.smoothCorners) off = smoothPaths(off, rs, j.side == 1);
                if (off.empty()) op.warnings << QStringLiteral("Kontur takım için çok küçük: %1").arg(pl.describe());
                for (auto &o : off) {
                    std::vector<QPointF> r = fromPath(o);
                    // Tırmanma frezeleme (M03): dış kontur saat yönünde, iç kontur saat yönünün tersinde
                    const bool wantCcw = (j.side == 1) == p.climb;
                    if ((Area(o) > 0) != wantCcw) std::reverse(r.begin(), r.end());
                    j.rings.push_back(std::move(r));
                    j.polys.push_back(o);
                }
            }
        }
        j.rings.erase(std::remove_if(j.rings.begin(), j.rings.end(), [](const auto &r) { return r.size() < 2; }), j.rings.end());
        if (!j.rings.empty()) jobs.push_back(std::move(j));
    }
    if (p.cutDir == 1)
        for (Job &j : jobs)
            if (!j.closed) std::reverse(j.rings.front().begin(), j.rings.front().end());
    // Sırala: en yakın kontur (kapalılar en yakın köşeden başlar) veya çizim sırası
    QPointF pos = p.autoStart ? (jobs.empty() ? QPointF() : jobs.front().rings.front().front()) : QPointF(p.startX, p.startY);
    if (p.order == 0) {
        std::vector<Job> out;
        std::vector<char> used(jobs.size(), 0);
        for (size_t n = 0; n < jobs.size(); ++n) {
            size_t bi = 0;
            double bd = 1e300;
            for (size_t k = 0; k < jobs.size(); ++k) {
                if (used[k]) continue;
                double d = 1e300;
                for (const QPointF &q : jobs[k].closed ? jobs[k].rings.front() : std::vector<QPointF>{jobs[k].rings.front().front()}) d = std::min(d, hyp(pos, q));
                if (d < bd) bd = d, bi = k;
            }
            used[bi] = 1;
            out.push_back(jobs[bi]);
            if (out.back().closed) rotateToNearest(out.back().rings.front(), pos);
            pos = out.back().rings.back().front();
        }
        jobs = std::move(out);
    }
    for (Job &j : jobs)
        if (j.closed)
            for (size_t ri = 0; ri < j.rings.size(); ++ri) rotateToNearest(j.rings[ri], ri == 0 ? j.rings[0].front() : j.rings[ri - 1].front());

    int noCenter = 0;
    const double top0 = std::max<double>(p.topZ, ctx.stock.max.z());
    auto allowedFor = [&](const Job &j, size_t ri) -> std::function<bool(QPointF)> {
        if (!j.closed || j.side == 2) return nullptr;
        const PathD poly = j.polys[ri];
        const bool in = j.side == 1;
        return [poly, in](QPointF q) {
            const auto r = PointInPolygon(PointD(q.x(), q.y()), poly);
            return r == PointInPolygonResult::IsOn || ((r == PointInPolygonResult::IsInside) == in);
        };
    };
    auto approach = [&](const std::vector<QPointF> &ring, double zp) {
        b.rapidAbove(ring.front().x(), ring.front().y());
        b.rapid(ring.front().x(), ring.front().y(), (zp >= top0 - 1e-9 ? top0 : zp) + ad);
    };
    auto level = [&](Job &j, size_t ri, double zFrom, double z) {
        auto &ring = j.rings[ri];
        enterMaterial(b, ring, j.closed, zFrom, z, p, D, allowedFor(j, ri), j.side == 0, &noCenter);
        if (j.closed) closeRing(b, ring, z);
        else for (const auto &q : ring) b.feed(q.x(), q.y(), z);
        if (!j.closed) std::reverse(ring.begin(), ring.end());           // açık konturda geri dönerek devam
        else if (p.cutDir == 2) std::reverse(ring.begin() + 1, ring.end());  // karışık: her pasoda yön değişir
    };
    auto cleanup = [&](Job &j, size_t ri, double z) {
        auto &ring = j.rings[ri];
        if (j.closed) closeRing(b, ring, z);
        else {
            for (const auto &q : ring) b.feed(q.x(), q.y(), z);
            std::reverse(ring.begin(), ring.end());
        }
    };
    if (p.regional) {
        // Bölgesel: her kontur tabanına kadar bitirilir
        for (Job &j : jobs)
            for (size_t ri = 0; ri < j.rings.size(); ++ri) {
                approach(j.rings[ri], p.topZ);
                double zp = p.topZ;
                for (double z : zs) {
                    level(j, ri, zp, z);
                    zp = z;
                }
                if (p.cleanupPass) cleanup(j, ri, zp);
                b.retract();
            }
    } else {
        // Seviye seviye: her pasoda tüm konturlar
        std::vector<std::vector<double>> zp(jobs.size());
        for (size_t k = 0; k < jobs.size(); ++k) zp[k].assign(jobs[k].rings.size(), p.topZ);
        for (double z : zs)
            for (size_t k = 0; k < jobs.size(); ++k)
                for (size_t ri = 0; ri < jobs[k].rings.size(); ++ri) {
                    approach(jobs[k].rings[ri], zp[k][ri]);
                    level(jobs[k], ri, zp[k][ri], z);
                    zp[k][ri] = z;
                    b.retract();
                }
        if (p.cleanupPass)
            for (size_t k = 0; k < jobs.size(); ++k)
                for (size_t ri = 0; ri < jobs[k].rings.size(); ++ri) {
                    approach(jobs[k].rings[ri], zp[k][ri]);
                    b.feed(jobs[k].rings[ri].front().x(), jobs[k].rings[ri].front().y(), zp[k][ri]);
                    cleanup(jobs[k], ri, zp[k][ri]);
                    b.retract();
                }
    }
    if (noCenter > 0) op.warnings << QStringLiteral("%1 yerde malzemeye dik dalış var; takım merkezden kesmiyorsa Yaklaşma tipini rampa / helis yapın.").arg(noCenter);
    if (p.tabCount > 0 && op.type == OpType::Contour2D) {
        const double h = std::min(p.tabHeight, p.topZ - p.bottomZ);
        int missing = 0;
        for (const Job &j : jobs) {
            const auto t = tabs::place(j.rings.back(), j.closed, p.tabCount, p.tabWidth, R, R + w + 0.05, p.bottomZ + h);
            missing += p.tabCount - int(t.size());
            op.path.tabs.insert(op.path.tabs.end(), t.begin(), t.end());
        }
        if (missing > 0) op.warnings << QStringLiteral("Kontur kısa: %1 tutma köprüsü sığmadı.").arg(missing);
    }
    return !op.path.empty();
}

// Çift-tek kuralıyla bölgeyi bağımsız parçalara ayır (dış sınır + delikleri). Adalar ayrı parça olur.
std::vector<PathsD> splitComponents(const PathsD &region) {
    std::vector<PathsD> comps;
    PolyTreeD tree;
    ClipperD c(3);
    c.AddSubject(region);
    c.Execute(ClipType::Union, FillRule::EvenOdd, tree);
    std::function<void(const PolyPathD &)> walk = [&](const PolyPathD &node) {
        for (size_t i = 0; i < node.Count(); ++i) {
            const PolyPathD *outer = node.Child(i);
            PathsD comp{outer->Polygon()};
            for (size_t k = 0; k < outer->Count(); ++k) {
                const PolyPathD *hole = outer->Child(k);
                comp.push_back(hole->Polygon());
                walk(*hole);
            }
            comps.push_back(std::move(comp));
        }
    };
    walk(tree);
    return comps;
}

bool computePocket(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Cep için çizimden kapalı kontur veya modelden unsur (cep/delik) seçin.");
        return false;
    }
    PathsD src;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        if (!pl.closed) {
            op.warnings << QStringLiteral("Açık kontur cepte kullanılamaz, atlandı.");
            continue;
        }
        src.push_back(toPath(pl.pts));
    }
    // İç içe konturlar ada olarak kabul edilir (çift-tek kuralı)
    const PathsD whole = Union(src, FillRule::EvenOdd, 3);
    const double R = tool.diameter / 2.0, D = tool.diameter;
    const double ad = std::max(0.05, p.approachDist);
    const double step = std::max(0.05, tool.diameter * p.stepOverPct / 100.0);
    const double w = D * std::max(0.0, p.finalStepPct) / 100.0;
    const double rs = p.minRadius > 1e-6 ? p.minRadius : 0.2 * R;
    const auto zs = levels(p.topZ, p.bottomZ, p.stepDown, p.evenSteps);
    if (zs.empty()) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    int noCenter = 0;
    bool any = false;

    struct Plan {
        std::vector<PathsD> rings;  // dıştan içe (rings[0] duvara en yakın)
        PathsD wall;                // son paso (duvar) halkaları, w > 0 ise ayrı
        PathsD allowedRegion;       // takım merkezinin bulunabileceği bölge
    };
    auto plan = [&](const PathsD &region) {
        Plan pl;
        pl.allowedRegion = InflatePaths(region, -(R + p.allowance), JoinType::Round, EndType::Polygon, 2.0, 3);
        PathsD cur = InflatePaths(region, -(R + p.allowance + w), JoinType::Round, EndType::Polygon, 2.0, 3);
        int guard = 0;
        while (!cur.empty() && guard++ < 5000) {
            pl.rings.push_back(p.smoothCorners ? smoothPaths(cur, rs, true) : cur);
            cur = InflatePaths(cur, -step, JoinType::Round, EndType::Polygon, 2.0, 3);
        }
        if (w > 1e-6) pl.wall = p.smoothCorners ? smoothPaths(pl.allowedRegion, rs, true) : pl.allowedRegion;
        return pl;
    };
    auto inRegion = [](const PathsD &reg) {
        return [reg](QPointF q) {
            int n = 0;
            for (const PathD &pp : reg) {
                const auto r = PointInPolygon(PointD(q.x(), q.y()), pp);
                if (r == PointInPolygonResult::IsOn) return true;
                if (r == PointInPolygonResult::IsInside) ++n;
            }
            return n % 2 == 1;
        };
    };
    // Bir seviyede halka listesi: komşu halkaya kesişerek geçilir, uzaksa yaklaşılıp malzemeye girilir
    auto emitRings = [&](const std::vector<PathD> &list, double z, double zPrev, bool firstLevel, const Plan &pl, bool &first, int &ringNo) {
        for (const PathD &path : list) {
            std::vector<QPointF> ring = fromPath(path);
            if (ring.size() < 3) continue;
            // Tırmanma: cep duvarında saat yönünün tersi (adalarda ters yön Clipper'dan gelir); karışıkta halka halka değişir
            const bool flip = p.cutDir == 2 ? (ringNo % 2 == 1) : !p.climb;
            ++ringNo;
            if (flip) std::reverse(ring.begin(), ring.end());
            rotateToNearest(ring, b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : ring.front());
            const bool near = b.hasCur && !first && hyp(QPointF(b.cur.x(), b.cur.y()), ring.front()) <= step * 1.5 && std::abs(b.cur.z() - z) < 1e-6;
            if (near) {
                b.feed(ring.front().x(), ring.front().y(), z);  // Komşu halkaya kesişerek geç
            } else {
                b.rapidAbove(ring.front().x(), ring.front().y());
                // İlk pasoda ham parça üstüne kadar hızlı in; sonraki pasolarda bir önceki (temizlenmiş) seviyeye kadar
                const double matTop = firstLevel ? std::max<double>(zPrev, ctx.stock.max.z()) : zPrev;
                b.rapid(ring.front().x(), ring.front().y(), matTop + (firstLevel ? ad : std::min(ad, 0.5)));
                enterMaterial(b, ring, true, matTop, z, p, D, inRegion(pl.allowedRegion), false, &noCenter);
            }
            closeRing(b, ring, z);
            first = false;
            any = true;
        }
    };
    auto machine = [&](const PathsD &region) {
        const Plan pl = plan(region);
        if (pl.rings.empty() && pl.wall.empty()) return;
        double zPrev = p.topZ;
        for (size_t li = 0; li < zs.size(); ++li) {
            const double z = zs[li];
            bool first = true;
            int ringNo = 0;
            for (auto it = pl.rings.rbegin(); it != pl.rings.rend(); ++it) emitRings(*it, z, zPrev, li == 0, pl, first, ringNo);
            if (!pl.wall.empty()) emitRings(pl.wall, z, zPrev, li == 0, pl, first, ringNo);  // son paso: duvar
            b.retract();
            zPrev = z;
        }
        if (p.cleanupPass) {
            // Temizleme pasosu: tabanda duvar halkaları bir kez daha
            bool first = false;
            int ringNo = 0;
            emitRings(pl.wall.empty() ? pl.rings.front() : pl.wall, zPrev, zPrev, false, pl, first, ringNo);
            b.retract();
        }
    };
    if (p.regional) {
        for (const PathsD &comp : splitComponents(whole)) machine(comp);  // bölgesel: her cep tabanına kadar
    } else {
        machine(whole);
    }
    if (!any) {
        op.warnings << QStringLiteral("Cep takım için çok dar.");
        return false;
    }
    if (noCenter > 0) op.warnings << QStringLiteral("%1 yerde malzemeye dik dalış var; takım merkezden kesmiyorsa Yaklaşma tipini rampa / helis yapın.").arg(noCenter);
    return true;
}

// Açık nokta dizisi bir çember yayına oturuyorsa merkez ve çap (en küçük kareler, Kasa yöntemi)
static bool fitCircleArc(const std::vector<QPointF> &pts, double tol, QPointF &c, double &dia) {
    if (pts.size() < 4) return false;
    double sx = 0, sy = 0;
    for (const QPointF &q : pts) sx += q.x(), sy += q.y();
    const double mx = sx / pts.size(), my = sy / pts.size();
    double suu = 0, svv = 0, suv = 0, suuu = 0, svvv = 0, suvv = 0, svuu = 0;
    for (const QPointF &q : pts) {
        const double u = q.x() - mx, v = q.y() - my;
        suu += u * u, svv += v * v, suv += u * v;
        suuu += u * u * u, svvv += v * v * v, suvv += u * v * v, svuu += v * u * u;
    }
    const double det = suu * svv - suv * suv;
    if (std::abs(det) < 1e-12) return false;
    const double r1 = 0.5 * (suuu + suvv), r2 = 0.5 * (svvv + svuu);
    const double uc = (r1 * svv - r2 * suv) / det, vc = (r2 * suu - r1 * suv) / det;
    c = QPointF(uc + mx, vc + my);
    const double r = std::sqrt(uc * uc + vc * vc + (suu + svv) / pts.size());
    for (const QPointF &q : pts)
        if (std::abs(hyp(q, c) - r) > std::max(tol, 0.01)) return false;
    // En az 60° yay
    const double a0 = std::atan2(pts.front().y() - c.y(), pts.front().x() - c.x()), a1 = std::atan2(pts.back().y() - c.y(), pts.back().x() - c.x());
    double sweep = 0;
    for (size_t k = 1; k < pts.size(); ++k) {
        double d = std::atan2(pts[k].y() - c.y(), pts[k].x() - c.x()) - std::atan2(pts[k - 1].y() - c.y(), pts[k - 1].x() - c.x());
        while (d > kPi) d -= 2 * kPi;
        while (d < -kPi) d += 2 * kPi;
        sweep += d;
    }
    (void)a0, (void)a1;
    if (std::abs(sweep) < kPi / 3) return false;
    dia = 2 * r;
    return true;
}

bool computeDrilling(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Delik için çizimden daire veya modelden delik unsuru seçin.");
        return false;
    }
    DrillCycle c;
    c.kind = p.cycle;
    // Strateji (EdgeCAM penceresi): del (gagalama varsa G73), talaşkır G83, rayba G85, bara G86; kılavuz takımında G84 / G74
    switch (p.holeStrategy) {
    case 0: c.kind = p.peck > 1e-9 ? DrillCycle::ChipBreak : DrillCycle::Spot; break;
    case 1: c.kind = DrillCycle::Peck; break;
    case 2: c.kind = DrillCycle::Ream; break;
    case 3: c.kind = DrillCycle::Bore; break;
    case 4:
    case 5: c.kind = DrillCycle::Spot; break;  // helisel / derin delik: açık hareketler (PathOptions)
    default: break;
    }
    if (p.holeStrategy >= 0 && p.holeStrategy <= 3 && tool.type == ToolType::Tap) c.kind = DrillCycle::Tap;
    c.topZ = p.topZ;
    c.depthZ = p.bottomZ;
    c.peck = p.peck;
    c.dwell = p.dwell;
    c.tapLeft = p.tapLeft;
    c.tapRigid = p.tapRigid;
    c.tapFeedPct = p.tapFeedPct;
    c.tapPeck = p.tapPeck;
    c.rPlane = std::max(2.0, double(ctx.stock.max.z()) + 1.0 - p.topZ);  // R düzlemi ham parçanın üstünde
    int filtered = 0;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        QPointF ctr = pl.center;
        double dia = pl.diameter;
        if (!pl.isCircle) {
            // Tamamlanmamış yay: çembere oturan açık çizim delik sayılır
            if (!(p.filterArcs && !pl.closed && fitCircleArc(pl.pts, std::max(0.01, p.filterTol), ctr, dia))) {
                op.warnings << QStringLiteral("Daire olmayan eleman atlandı: %1").arg(pl.describe());
                continue;
            }
        }
        // Filtre: takım çapı, en küçük / en büyük çap
        const double ft = std::max(1e-4, p.filterTol);
        if ((p.filterToolDia && std::abs(dia - tool.diameter) > ft) || (p.filterMinDia > 1e-9 && dia < p.filterMinDia - ft) ||
            (p.filterMaxDia > 1e-9 && dia > p.filterMaxDia + ft)) {
            ++filtered;
            continue;
        }
        if (p.holeStrategy != 4 && tool.type == ToolType::Drill && std::abs(dia - tool.diameter) > 0.05)
            op.warnings << QStringLiteral("Ø%1 delik, Ø%2 matkapla delinecek.").arg(dia, 0, 'f', 2).arg(tool.diameter, 0, 'f', 2);
        c.holes.push_back(ctr);
        c.dias.push_back(p.holeDia > 1e-9 ? p.holeDia : dia);
    }
    if (filtered > 0) op.warnings << QStringLiteral("Filtre: %1 delik elendi.").arg(filtered);
    if (c.holes.empty()) return false;
    // Sıra (en yakın / sıralı) ve R düzlemi ortak ayarlarla uygulanır (PathOptions)
    if (c.kind == DrillCycle::Tap && tool.type != ToolType::Tap)
        op.warnings << QStringLiteral("Kılavuz çevrimi için kılavuz tipinde takım seçin.");
    // Önizleme için hareketleri de üret
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    for (const QPointF &h : c.holes) {
        b.rapidAbove(h.x(), h.y());
        b.rapid(h.x(), h.y(), c.topZ + c.rPlane);
        b.plunge(h.x(), h.y(), c.depthZ);
        b.rapid(h.x(), h.y(), c.topZ + c.rPlane);
    }
    b.retract();
    op.path.cycles.push_back(c);
    return true;
}

// Makine sınırı: takım merkezinin dolaşacağı XY bölgesi
struct Region {
    double x0, y0, x1, y1;
    bool contains(double x, double y) const { return x >= x0 - 1e-9 && x <= x1 + 1e-9 && y >= y0 - 1e-9 && y <= y1 + 1e-9; }
};

bool computeParallelFinish(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Paralel bitirme için 3D model gerekli.");
        return false;
    }
    if (tool.type == ToolType::FlatEndMill)
        op.warnings << QStringLiteral("Paralel bitirmede küre uçlu veya köşe radyuslu takım önerilir.");
    const double R = tool.diameter / 2.0;
    const double res = std::clamp(p.resolution, 0.02, 1.0);
    const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, res, R + 2 * res + 1, ctx.model.min.z());
    const HeightMap cl = computeClMap(hm, tool, p.allowance);
    // Bitirmede takım merkezi model sınırları içinde dolaşır
    const Region reg{ctx.model.min.x(), ctx.model.min.y(), ctx.model.max.x(), ctx.model.max.y()};
    const bool alongY = std::abs(std::fmod(std::abs(p.angleDeg), 180.0) - 90.0) < 45.0;
    const double step = std::max(res, tool.diameter * p.stepOverPct / 100.0);

    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    auto clAt = [&](double x, double y) { return clAtPoint(hm, tool, p.allowance, x, y); };
    // Eğim sınırı: yalnız yatık (1) veya yalnız dik (2) alanlar
    auto allowed = [&](double x, double y) {
        if (p.slopeMode == 0) return true;
        const int i = std::clamp(static_cast<int>(std::lround((x - cl.x0) / res)), 0, cl.nx - 1);
        const int j = std::clamp(static_cast<int>(std::lround((y - cl.y0) / res)), 0, cl.ny - 1);
        const double sd = slopeDeg(cl, i, j);
        return p.slopeMode == 1 ? sd < p.slopeLimitDeg : sd >= p.slopeLimitDeg;
    };
    // Doğrusal parça boyunca yüzeyi takip eden noktalar (eş doğrusal noktalar elenir)
    auto followLine = [&](QPointF a, QPointF c) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
        std::vector<QVector3D> pts;
        // Kesin değmede aralar da izlenir: doğru parçası yüzeyden 0,001 mm'den fazla ayrılmaz
        if (hm.exact)
            for (const RotaryKnot &q : followRotary({{a.x(), a.y(), 0}, {c.x(), c.y(), 0}}, [&](double y, double x) { return clAt(x, y); }, 180.0 / kPi, res, 0.001, {}))
                pts.emplace_back(float(q.x), float(q.a), float(q.r));
        for (int k = hm.exact ? n + 1 : 0; k <= n; ++k) {
            const QPointF q = a + (c - a) * (double(k) / n);
            pts.emplace_back(float(q.x()), float(q.y()), float(clAt(q.x(), q.y())));
        }
        // Basitleştirme: ara nokta, komşularını birleştiren doğruya 0.002 mm'den yakınsa atılır
        std::vector<QVector3D> out;
        out.push_back(pts.front());
        size_t last = 0;
        for (size_t k = 1; k + 1 < pts.size(); ++k) {
            const QVector3D &p0 = out.back(), &p1 = pts[k], &p2 = pts[k + 1];
            const QVector3D d = p2 - p0;
            const float len = d.length();
            float dev = len > 1e-9f ? QVector3D::crossProduct(p1 - p0, d).length() / len : (p1 - p0).length();
            // Kesin değmede atlanan bütün noktalar denetlenir: küçük sapmalar yumuşak eğride birikmesin
            for (size_t j = last + 1; hm.exact && j < k && dev <= 0.002f && len > 1e-9f; ++j) dev = std::max(dev, QVector3D::crossProduct(pts[j] - p0, d).length() / len);
            if (dev > 0.002f) {
                out.push_back(p1);
                last = k;
            }
        }
        out.push_back(pts.back());
        return out;
    };

    std::vector<std::pair<QPointF, QPointF>> rows;
    if (!alongY) {
        for (double y = reg.y0; y <= reg.y1 + 1e-9; y += step) rows.push_back({QPointF(reg.x0, y), QPointF(reg.x1, y)});
        if (rows.back().first.y() < reg.y1 - 1e-6) rows.push_back({QPointF(reg.x0, reg.y1), QPointF(reg.x1, reg.y1)});
    } else {
        for (double x = reg.x0; x <= reg.x1 + 1e-9; x += step) rows.push_back({QPointF(x, reg.y0), QPointF(x, reg.y1)});
        if (rows.back().first.x() < reg.x1 - 1e-6) rows.push_back({QPointF(reg.x1, reg.y0), QPointF(reg.x1, reg.y1)});
    }
    // Her satırı izin verilen (eğim filtresine uyan) parçalara böl
    std::vector<std::pair<QPointF, QPointF>> runs;
    bool dir = true;
    for (const auto &row : rows) {
        QPointF a = row.first, c = row.second;
        if (!dir) std::swap(a, c);
        dir = !dir;
        if (p.slopeMode == 0) {
            runs.push_back({a, c});
            continue;
        }
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
        int start = -1;
        for (int k = 0; k <= n + 1; ++k) {
            const bool ok = k <= n && allowed(a.x() + (c.x() - a.x()) * k / n, a.y() + (c.y() - a.y()) * k / n);
            if (ok && start < 0) start = k;
            if (!ok && start >= 0) {
                const int e = k - 1;
                if (e > start) {
                    const QPointF ps = a + (c - a) * (double(start) / n), pe = a + (c - a) * (double(e) / n);
                    runs.push_back({ps, pe});
                }
                start = -1;
            }
        }
    }
    // Satırlar birbirinden bağımsız: noktalar paralel hesaplanır, yol sırayla yazılır
    std::vector<std::vector<QVector3D>> lines(runs.size());
    parallelFor(static_cast<int>(runs.size()), [&](int k) { lines[size_t(k)] = followLine(runs[size_t(k)].first, runs[size_t(k)].second); });
    for (size_t k = 0; k < runs.size(); ++k) {
        // Satırlar ayrı kesim olarak üretilir; bağlantı (yüzeyi izleyerek / atlayarak) ortak ayarlarla kurulur
        const QPointF a = runs[k].first;
        b.rapidAbove(a.x(), a.y());
        const double z0 = clAt(a.x(), a.y());
        b.rapid(a.x(), a.y(), std::max<double>(z0 + 2.0, ctx.stock.max.z() + 1.0));  // ham parça üstüne kadar hızlı
        b.plunge(a.x(), a.y(), z0);
        const std::vector<QVector3D> &out = lines[k];
        for (size_t q = 1; q < out.size(); ++q) b.feed(out[q].x(), out[q].y(), out[q].z());
    }
    if (op.path.empty()) op.warnings << QStringLiteral("Bu eğim ayarıyla işlenecek alan bulunamadı.");
    b.retract();
    return !op.path.empty();
}


// Yüzey eğimi (yataydan derece): CL yüzeyinin eğimi model yüzeyine yakın bir ölçüdür
double slopeDeg(const HeightMap &h, int i, int j) {
    const int i0 = std::max(0, i - 1), i1 = std::min(h.nx - 1, i + 1);
    const int j0 = std::max(0, j - 1), j1 = std::min(h.ny - 1, j + 1);
    const double gx = (h.at(i1, j) - h.at(i0, j)) / ((i1 - i0) * h.res);
    const double gy = (h.at(i, j1) - h.at(i, j0)) / ((j1 - j0) * h.res);
    return std::atan(std::hypot(gx, gy)) * 180.0 / kPi;
}

// Z-sabit bitirme: her Z seviyesinde CL yüzeyinin eş yükselti eğrisi (marching squares) takip edilir.
bool computeZConstFinish(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Z-sabit bitirme için 3D model gerekli.");
        return false;
    }
    const double R = tool.diameter / 2.0;
    const double res = std::clamp(p.resolution, 0.02, 1.0);
    const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, res, R + 2 * res + 1, ctx.model.min.z());
    const HeightMap cl = computeClMap(hm, tool, p.allowance);
    const Region reg{ctx.model.min.x(), ctx.model.min.y(), ctx.model.max.x(), ctx.model.max.y()};
    const double limit = p.slopeLimitDeg;
    // Hücre süzgeci bir kez hesaplanır (her seviyede yeniden eğim hesabı yapılmaz)
    std::vector<unsigned char> keep(static_cast<size_t>(cl.nx) * cl.ny);
    for (int j = 0; j < cl.ny; ++j)
        for (int i = 0; i < cl.nx; ++i) {
            bool k = reg.contains(cl.xAt(i), cl.yAt(j));
            if (k && p.slopeMode != 0) {
                const double s = slopeDeg(cl, i, j);
                k = p.slopeMode == 2 ? s >= limit : s < limit;
            }
            keep[static_cast<size_t>(j) * cl.nx + i] = k;
        }
    auto keepCell = [&](int i, int j) { return keep[static_cast<size_t>(j) * cl.nx + i] != 0; };

    double zTop = -1e30, zBot = 1e30;
    for (int j = 0; j < cl.ny; ++j)
        for (int i = 0; i < cl.nx; ++i)
            if (reg.contains(cl.xAt(i), cl.yAt(j))) {
                zTop = std::max<double>(zTop, cl.at(i, j));
                zBot = std::min<double>(zBot, cl.at(i, j));
            }
    const double dz = std::max(0.01, p.zStep);
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};

    struct Key {
        long long a, b;
        bool operator==(const Key &o) const { return a == o.a && b == o.b; }
    };
    // Seviyeler: Z adımı (Pasoları eşit dağıt ile aralık eşitlenir), düz alan seviyeleri (Düzlemsel alan algıla),
    // ara dilim seviyeleri (Ara kaba: ana seviyelerin arasında, yalnız basamak kalan sığ yerlerde)
    struct Lvl {
        double z;
        int kind;  // 0 ana, 1 düz alan, 2 ara dilim
    };
    std::vector<Lvl> lv;
    {
        const double span = zTop - zBot;
        std::vector<double> prismFlats;
        if (p.prismatic) {
            const double minCells = std::max(4.0, (R / res) * (R / res));
            for (double f : rough::findFlats(cl, {}, minCells, zTop + 1.0, zBot - 1.0))
                if (f < zTop - 0.01 && f > zBot + 0.01) prismFlats.push_back(f + 0.005);
            std::sort(prismFlats.begin(), prismFlats.end(), std::greater<double>());
        }
        if (p.prismatic && !prismFlats.empty()) {
            // Prizmatik: düz tabanlar arası eşit aralıklı seviyeler, tabanların hemen üstünde de bir seviye
            std::vector<double> br{zTop};
            for (double f : prismFlats) br.push_back(f);
            br.push_back(zBot);
            for (size_t k = 0; k + 1 < br.size(); ++k) {
                const double h = br[k] - br[k + 1];
                const int n = std::max(1, static_cast<int>(std::ceil(h / dz - 1e-9)));
                for (int q = 1; q <= n; ++q) {
                    const double z = br[k] - h * q / n;
                    if (k + 2 < br.size() || q < n) lv.push_back({z, q == n ? 1 : 0});
                }
            }
        } else if (p.evenSteps && span > dz) {
            const int n = std::max(1, static_cast<int>(std::lround(span / dz)));
            for (int k = 0; k < n; ++k) lv.push_back({zTop - span / n * (k + 0.5), 0});
        } else {
            for (double z = zTop - dz * 0.5; z > zBot + 1e-4; z -= dz) lv.push_back({z, 0});
        }
        if ((p.interRough || p.scallopHeight > 1e-6) && lv.size() >= 2) {
            const double is = p.interStep > 1e-6 ? p.interStep : (p.scallopHeight > 1e-6 ? dz / 3.0 : dz * 0.5);
            const size_t nMain = lv.size();
            for (size_t k = 0; k + 1 < nMain; ++k)
                for (double z = lv[k].z - is; z > lv[k + 1].z + is * 0.25; z -= is) lv.push_back({z, 2});
        }
        if (p.detectFlats) {
            const double wmin = p.flatMinWidth > 1e-6 ? p.flatMinWidth : tool.diameter;
            const double minCells = (wmin / res) * (wmin / res) * 0.5;
            for (double f : rough::findFlats(cl, {}, minCells, zTop + 1.0, zBot - 1.0)) {
                const double z = f + 0.005;
                bool dup = false;
                for (const Lvl &l : lv) dup = dup || std::abs(l.z - z) < 0.02;
                if (!dup && z < zTop + 1e-6) lv.push_back({z, 1});
            }
        }
        std::stable_sort(lv.begin(), lv.end(), [&](const Lvl &a, const Lvl &b2) {
            if (!p.flatsFirst && (a.kind == 1) != (b2.kind == 1)) return b2.kind == 1;  // düz alanlar en sona
            return a.z > b2.z;
        });
    }
    std::vector<std::vector<std::vector<QPointF>>> lvChains(lv.size());
    // Her seviye bağımsız: seviyeler tüm işlemci çekirdeklerinde paralel hesaplanır (sonuç sırayla aynı)
    auto processLevel = [&](size_t li) {
        const double z = lv[li].z;
        // Kenar ortası noktalarıyla parçalar üret
        std::vector<std::pair<QPointF, QPointF>> segs;
        auto interp = [&](int i0, int j0, int i1, int j1) {
            const double a = cl.at(i0, j0), c = cl.at(i1, j1);
            const double u = std::clamp((z - a) / (c - a), 0.0, 1.0);
            return QPointF(cl.xAt(i0) + (cl.xAt(i1) - cl.xAt(i0)) * u, cl.yAt(j0) + (cl.yAt(j1) - cl.yAt(j0)) * u);
        };
        for (int j = 0; j + 1 < cl.ny; ++j)
            for (int i = 0; i + 1 < cl.nx; ++i) {
                if (!keepCell(i, j)) continue;
                const bool b0 = cl.at(i, j) > z, b1 = cl.at(i + 1, j) > z, b2 = cl.at(i + 1, j + 1) > z, b3 = cl.at(i, j + 1) > z;
                const int code = (b0 ? 1 : 0) | (b1 ? 2 : 0) | (b2 ? 4 : 0) | (b3 ? 8 : 0);
                if (code == 0 || code == 15) continue;
                const QPointF e0 = interp(i, j, i + 1, j), e1 = interp(i + 1, j, i + 1, j + 1), e2 = interp(i, j + 1, i + 1, j + 1),
                              e3 = interp(i, j, i, j + 1);
                switch (code) {
                case 1: case 14: segs.push_back({e3, e0}); break;
                case 2: case 13: segs.push_back({e0, e1}); break;
                case 3: case 12: segs.push_back({e3, e1}); break;
                case 4: case 11: segs.push_back({e1, e2}); break;
                case 6: case 9: segs.push_back({e0, e2}); break;
                case 7: case 8: segs.push_back({e3, e2}); break;
                case 5: segs.push_back({e3, e0}); segs.push_back({e1, e2}); break;
                case 10: segs.push_back({e0, e1}); segs.push_back({e3, e2}); break;
                }
            }
        if (segs.empty()) return;
        // Parçaları zincirle (uç noktaları eşleştirerek)
        auto key = [&](QPointF q) { return Key{std::llround(q.x() * 1e4), std::llround(q.y() * 1e4)}; };
        struct KH { size_t operator()(const Key &k) const { return std::hash<long long>()(k.a * 1000003LL ^ k.b); } };
        std::unordered_multimap<Key, size_t, KH> ends;
        for (size_t k = 0; k < segs.size(); ++k) {
            ends.emplace(key(segs[k].first), k);
            ends.emplace(key(segs[k].second), k);
        }
        std::vector<bool> used(segs.size(), false);
        std::vector<std::vector<QPointF>> chains;
        for (size_t k = 0; k < segs.size(); ++k) {
            if (used[k]) continue;
            used[k] = true;
            std::deque<QPointF> ch{segs[k].first, segs[k].second};
            for (int side = 0; side < 2; ++side) {
                bool grew = true;
                while (grew) {
                    grew = false;
                    const QPointF tip = side == 0 ? ch.back() : ch.front();
                    auto range = ends.equal_range(key(tip));
                    for (auto it = range.first; it != range.second; ++it) {
                        const size_t m = it->second;
                        if (used[m]) continue;
                        used[m] = true;
                        const QPointF other = key(segs[m].first) == key(tip) ? segs[m].second : segs[m].first;
                        if (side == 0) ch.push_back(other);
                        else ch.push_front(other);
                        grew = true;
                        break;
                    }
                }
            }
            if (ch.size() >= 3 || hyp(ch.front(), ch.back()) > res) chains.emplace_back(ch.begin(), ch.end());
        }
        // Kesin CL ile düzelt: ara değer, küre ucun dik kenarında güvenli olmayabilir.
        // CL > z olan noktayı eğimin tersi yönünde (aşağı) kaydır; bulunamazsa noktayı at.
        for (auto &chn : chains) {
            std::vector<QPointF> fixed;
            fixed.reserve(chn.size());
            for (const QPointF &q : chn) {
                if (clAtPoint(hm, tool, p.allowance, q.x(), q.y()) <= z + 0.002) {
                    fixed.push_back(q);
                    continue;
                }
                const double e = res * 0.5;
                const double gx = cl.sample(q.x() + e, q.y()) - cl.sample(q.x() - e, q.y());
                const double gy = cl.sample(q.x(), q.y() + e) - cl.sample(q.x(), q.y() - e);
                const double gl = std::hypot(gx, gy);
                if (gl < 1e-9) continue;
                const QPointF dir(-gx / gl, -gy / gl);
                for (int k = 1; k <= 12; ++k) {
                    const QPointF t = q + dir * (k * res / 6.0);
                    if (clAtPoint(hm, tool, p.allowance, t.x(), t.y()) <= z + 0.002) {
                        fixed.push_back(t);
                        break;
                    }
                }
            }
            chn = std::move(fixed);
            // STEP/IGES: kontur noktası gerçek yüzeye göre tam yerine oturtulur. Kesin CL'nin z'yi geçtiği yer
            // eğim yönünde ikiye bölmeyle bulunur (her zaman CL <= z tarafı alınır, oyma olmaz).
            if (ctx.mesh->hasSurface()) {
                for (QPointF &q : chn) {
                    const double e = res * 0.5;
                    const double gx = cl.sample(q.x() + e, q.y()) - cl.sample(q.x() - e, q.y());
                    const double gy = cl.sample(q.x(), q.y() + e) - cl.sample(q.x(), q.y() - e);
                    const double gl = std::hypot(gx, gy);
                    if (gl < 1e-9) continue;
                    const QPointF dir(-gx / gl, -gy / gl);  // CL'nin azaldığı yön
                    auto fz = [&](double t) {
                        const QPointF r = q + dir * t;
                        return clAtPoint(hm, tool, p.allowance, r.x(), r.y()) - z;
                    };
                    double lo = -res, hi = res;  // fz(lo) > 0, fz(hi) <= 0 olmalı
                    double flo = fz(lo), fhi = fz(hi);
                    if (!(flo > 0) || !(fhi <= 0)) continue;
                    // Kesişme, aralığı koruyan Illinois (regula falsi) yöntemiyle: yüzey düzgün olduğundan ikiye
                    // bölmeden çok daha az kesin CL hesabıyla (her biri gerçek yüzeyde Newton) aynı yere iner.
                    // Her zaman CL <= z tarafı (hi) alınır; 0,1 µm'ye kadar yakınsar.
                    int side = 0;
                    for (int it = 0; it < 40 && hi - lo > 1e-4 && fhi < -1e-4; ++it) {
                        double m = (lo * fhi - hi * flo) / (fhi - flo);
                        if (!(m > lo && m < hi)) m = 0.5 * (lo + hi);
                        const double fm = fz(m);
                        if (fm > 0) {
                            lo = m, flo = fm;
                            if (side == -1) fhi *= 0.5;
                            side = -1;
                        } else {
                            hi = m, fhi = fm;
                            if (side == 1) flo *= 0.5;
                            side = 1;
                        }
                    }
                    q += dir * hi;
                }
            }
        }
        lvChains[li] = std::move(chains);
    };
    {
        std::atomic<size_t> next{0}, done{0};
        std::atomic<bool> cancel{false};
        const int threads = std::max(1, std::min<int>(static_cast<int>(std::thread::hardware_concurrency()), static_cast<int>(lv.size())));
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t)
            pool.emplace_back([&, t] {
                for (size_t li; !cancel && (li = next++) < lv.size();) {
                    processLevel(li);
                    const size_t d = ++done;
                    // İlerleme bildirimi yalnız bir iş parçacığından (arayüz geri çağrısı tek iş parçacıklı varsayar)
                    if (t == 0 && ctx.progress && !ctx.progress(0.9 * double(d) / lv.size())) cancel = true;
                }
            });
        for (auto &th : pool) th.join();
        if (cancel) return false;
    }
    // Ara dilim: komşu ana seviyelerin konturlarına Z adımından yakın noktalar atılır (dik yerde basamak yok)
    if (p.interRough || p.scallopHeight > 1e-6) {
        // Talaş yüksekliği: küre / köşe radyuslu uçta izin verilen yatay aralık (sığ yerde basamak yüksekliği h)
        double t = dz;
        if (p.scallopHeight > 1e-6) {
            const double rr = tool.type == ToolType::BallEndMill ? R : std::max(0.05, tool.cornerRadius);
            const double h = std::min(p.scallopHeight, rr);
            t = std::max(res, 2.0 * std::sqrt(std::max(0.0, 2 * rr * h - h * h)));
        }
        for (size_t li = 0; li < lv.size(); ++li) {
            if (lv[li].kind != 2) continue;
            const double z = lv[li].z;
            double above = 1e30, below = -1e30;
            for (const Lvl &l : lv)
                if (l.kind == 0) {
                    if (l.z > z && l.z < above) above = l.z;
                    if (l.z < z && l.z > below) below = l.z;
                }
            QHash<qint64, std::vector<QPointF>> grid;
            auto cellKey = [&](QPointF q) { return (qint64(std::floor(q.x() / t)) << 32) ^ qint64(std::floor(q.y() / t) + 1000000); };
            for (size_t lj = 0; lj < lv.size(); ++lj)
                if (lv[lj].kind == 0 && (std::abs(lv[lj].z - above) < 1e-9 || std::abs(lv[lj].z - below) < 1e-9))
                    for (const auto &chn : lvChains[lj])
                        for (const QPointF &q : chn) grid[cellKey(q)].push_back(q);
            auto farFromMain = [&](QPointF q) {
                const long long cx = std::floor(q.x() / t), cy = std::floor(q.y() / t);
                for (long long dy = -1; dy <= 1; ++dy)
                    for (long long dx = -1; dx <= 1; ++dx) {
                        const auto it = grid.constFind((qint64(cx + dx) << 32) ^ qint64(cy + dy + 1000000));
                        if (it == grid.constEnd()) continue;
                        for (const QPointF &m : *it)
                            if (hyp(m, q) < t) return false;
                    }
                return true;
            };
            std::vector<std::vector<QPointF>> kept;
            for (const auto &chn : lvChains[li]) {
                std::vector<QPointF> run;
                for (const QPointF &q : chn) {
                    if (farFromMain(q)) run.push_back(q);
                    else {
                        if (run.size() >= 2) kept.push_back(run);
                        run.clear();
                    }
                }
                if (run.size() >= 2) kept.push_back(run);
            }
            lvChains[li] = std::move(kept);
        }
    }
    for (size_t li = 0; li < lv.size(); ++li) {
        const double z = lv[li].z;
        auto &chains = lvChains[li];
        // Kısa zincirleri at, yakın sırayla işle
        for (auto &chn : chains) {
            if (chn.size() < 2) continue;
            double L = 0;
            for (size_t k = 1; k < chn.size(); ++k) L += hyp(chn[k - 1], chn[k]);
            if (L < tool.diameter * 0.25) continue;
            const bool closed = hyp(chn.front(), chn.back()) < res * 1.5;
            if (closed) rotateToNearest(chn, b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : chn.front());
            else if (b.hasCur && hyp(QPointF(b.cur.x(), b.cur.y()), chn.back()) < hyp(QPointF(b.cur.x(), b.cur.y()), chn.front()))
                std::reverse(chn.begin(), chn.end());
            // Tırmanma yönü: iç boşluklarda saat yönünün tersi kabul edilir (yaklaşık)
            const QPointF s0 = chn.front();
            const QPointF here = b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : s0;
            const bool nearPrev = false;  // bağlantılar ortak ayarlarla kurulur (PathOptions)
            (void)here;
            if (nearPrev) {
                // Kısa bağlantı: yol üzerindeki en yüksek CL değerinin üstünden geç (oyma olmaz)
                double hmax = b.cur.z();
                const int n = std::max(2, static_cast<int>(std::ceil(hyp(here, s0) / (res * 0.5))));
                for (int k = 0; k <= n; ++k) {
                    const QPointF q = here + (s0 - here) * (double(k) / n);
                    hmax = std::max(hmax, clAtPoint(hm, tool, p.allowance, q.x(), q.y()) + 0.05);
                }
                if (hmax > b.cur.z()) b.feed(here.x(), here.y(), hmax);
                b.feed(s0.x(), s0.y(), hmax);
                b.feed(s0.x(), s0.y(), z);
            } else {
                b.rapidAbove(s0.x(), s0.y());
                b.rapid(s0.x(), s0.y(), std::max<double>(z + 2.0, ctx.stock.max.z() + 1.0));
                b.plunge(s0.x(), s0.y(), z);
            }
            for (const QPointF &q : chn) b.feed(q.x(), q.y(), z);
            if (closed) b.feed(chn.front().x(), chn.front().y(), z);
        }
    }
    b.retract();
    if (op.path.empty()) op.warnings << QStringLiteral("Bu ayarlarla işlenecek dik alan bulunamadı.");
    return !op.path.empty();
}

// Pah kırma: 90° (veya başka açılı) pah takımıyla konturun kenarına pah
bool computeChamfer(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Pah için çizimden kontur veya modelden unsur seçin.");
        return false;
    }
    if (tool.type != ToolType::Chamfer && tool.type != ToolType::Engraver && tool.type != ToolType::Countersink) op.warnings << QStringLiteral("Pah için pah frezesi tipinde takım seçin.");
    const double half = std::clamp(tool.pointAngle, 10.0, 170.0) / 2.0 * kPi / 180.0;
    const double D = p.chamferWidth + p.chamferTipClear;     // takım ucunun üst yüzeyden derinliği
    const double offset = D * std::tan(half) - p.chamferWidth; // takım ekseninin kenardan uzaklığı
    if (D * std::tan(half) > tool.diameter / 2.0) op.warnings << QStringLiteral("Pah takımın çapına göre çok geniş.");
    const double z = p.topZ - D;
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        if (!pl.closed) {
            op.warnings << QStringLiteral("Açık kontur pahta atlandı.");
            continue;
        }
        PathD src = toPath(pl.pts);
        if (Area(src) < 0) std::reverse(src.begin(), src.end());
        // Delikler/iç konturlar için takım içeride, dış kontur için dışarıda
        const bool inside = pl.isCircle || p.side == ContourSide::Inside;
        PathsD off = InflatePaths(PathsD{src}, (inside ? -1.0 : 1.0) * offset, JoinType::Round, EndType::Polygon, 2.0, 3);
        for (auto &o : off) {
            std::vector<QPointF> ring = fromPath(o);
            const bool wantCcw = inside == p.climb;
            if ((Area(o) > 0) != wantCcw) std::reverse(ring.begin(), ring.end());
            rotateToNearest(ring, b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : ring.front());
            b.rapidAbove(ring.front().x(), ring.front().y());
            b.rapid(ring.front().x(), ring.front().y(), std::max<double>(p.topZ, ctx.stock.max.z()) + std::max(0.05, p.approachDist));
            enterMaterial(b, ring, true, p.topZ, z, p, tool.diameter, nullptr, false, nullptr);
            closeRing(b, ring, z);
            if (p.cleanupPass) closeRing(b, ring, z);
            b.retract();
        }
    }
    return !op.path.empty();
}


// Bitirme yollarını işleme sınırına kırp: kesme hareketlerinden yalnız iki ucu da bölgede olanlar kalır.
// Aradaki geçişler güvenli yükseklikten yapılır; takım CL noktasının üstünden dik iner (3 eksende güvenli).
void clipToRegion(Toolpath &tp, const std::vector<std::vector<QPointF>> &region, double safeZ) {
    Toolpath out;
    PathBuilder b{out, safeZ};
    const auto &mv = tp.moves;
    for (size_t k = 1; k < mv.size(); ++k) {
        if (mv[k].type == Move::Rapid) continue;
        const QVector3D a = mv[k - 1].p, c = mv[k].p;
        if (!regionContains(region, QPointF(a.x(), a.y())) || !regionContains(region, QPointF(c.x(), c.y()))) continue;
        // Dalış hareketi: yeni bağlantı aşağıda üretilir (takım CL noktasına dik iner)
        if (mv[k].type == Move::Plunge && std::abs(a.x() - c.x()) < 1e-4 && std::abs(a.y() - c.y()) < 1e-4) continue;
        if (!b.hasCur || (b.cur - a).lengthSquared() > 1e-8) {
            b.rapidAbove(a.x(), a.y());
            const double appr = std::min(safeZ, double(a.z()) + 2.0);
            b.rapid(a.x(), a.y(), appr);
            b.plunge(a.x(), a.y(), a.z());
        }
        b.add(mv[k].type, c);
    }
    b.retract();
    tp.moves = std::move(out.moves);
}

}  // namespace

double Toolpath::segLength(size_t k) const {
    if (k == 0 || k >= moves.size()) return 0;
    const Move &a = moves[k - 1], &b = moves[k];
    if (std::abs(a.a - b.a) < 1e-6f) return (b.p - a.p).length();
    // A ile birlikte dönen hareket: küçük parçalara bölüp parça koordinatında topla
    const int n = std::clamp(int(std::ceil(std::abs(b.a - a.a) / 2.0)), 1, 180);
    double L = 0;
    QVector3D prev = partPoint(a, aY, aZ);
    for (int i = 1; i <= n; ++i) {
        Move m = a;
        const float t = float(i) / n;
        m.p = a.p + (b.p - a.p) * t;
        m.a = a.a + (b.a - a.a) * t;
        const QVector3D q = partPoint(m, aY, aZ);
        L += (q - prev).length();
        prev = q;
    }
    return L;
}

double Toolpath::feedLength() const {
    double L = 0;
    for (size_t i = 1; i < moves.size(); ++i)
        if (moves[i].type != Move::Rapid) L += segLength(i);
    return L;
}

double Toolpath::rapidLength() const {
    double L = 0;
    for (size_t i = 1; i < moves.size(); ++i)
        if (moves[i].type == Move::Rapid) L += (moves[i].p - moves[i - 1].p).length();
    return L;
}

QStringList opTypeNames() {
    return {QStringLiteral("Yüzey frezeleme"),      QStringLiteral("2D kontur"),
            QStringLiteral("2D cep"),               QStringLiteral("Delik (G81 / G83 / G84)"),
            QStringLiteral("3D Z-seviye kaba işleme"), QStringLiteral("3D paralel bitirme"),
            QStringLiteral("3D Z-sabit bitirme"),   QStringLiteral("3D artık malzeme kaba işleme"),
            QStringLiteral("2D pah kırma"),        QStringLiteral("3D adaptif kaba işleme (trokoidal)"),
            QStringLiteral("2D trokoidal kanal"),
            QStringLiteral("3D taban finiş"),      QStringLiteral("3D köşe temizleme (kalem)"),
            QStringLiteral("Son kalem pasosu"),    QStringLiteral("3D sabit aralıklı"),
            QStringLiteral("Çürüterek kaba işleme"), QStringLiteral("Diş açma (helis)"),
            QStringLiteral("Gun drilling (derin delik)"), QStringLiteral("Gravür (çizgi)"),
            QStringLiteral("Yazı gravürü"),        QStringLiteral("Eğri yansıtma"),
            QStringLiteral("Sınır yansıtma"),      QStringLiteral("İki eğri akışında yansıtma"),
            QStringLiteral("Dairesel yansıtma"),   QStringLiteral("Yüzey formunda işleme"),
            QStringLiteral("Kanal işleme"),
            QStringLiteral("4 eksen döner kaba"),   QStringLiteral("4 eksen döner bitirme"), QStringLiteral("Ters açı işleme")};
}

QString Operation::typeName() const { return opTypeNames().value(static_cast<int>(type)); }

std::vector<size_t> orderByTool(const std::vector<int> &toolNumbers) {
    std::vector<int> tools;
    for (int t : toolNumbers)
        if (std::find(tools.begin(), tools.end(), t) == tools.end()) tools.push_back(t);
    std::vector<size_t> out;
    for (int t : tools)
        for (size_t k = 0; k < toolNumbers.size(); ++k)
            if (toolNumbers[k] == t) out.push_back(k);
    return out;
}

double chipThinFactor(double aeOverD, double maxFactor) {
    const double r = std::clamp(aeOverD, 0.0, 1.0);
    if (r >= 0.5) return 1.0;
    const double k = 1.0 - 2.0 * r;
    const double s = std::sqrt(std::max(1e-9, 1.0 - k * k));
    return std::clamp(1.0 / s, 1.0, std::max(1.0, maxFactor));
}

OpParams defaultParams(OpType type, const MachiningContext &ctx) {
    OpParams p;
    const double top = ctx.stock.valid ? ctx.stock.max.z() : 0.0;
    const double modelTop = ctx.model.valid ? ctx.model.max.z() : top;
    switch (type) {
    case OpType::Facing:
        p.topZ = top;
        p.bottomZ = modelTop;
        p.stepDown = 0;  // paso miktarı boş: tek paso
        p.stepOverPct = 70;
        p.resolution = 0.01;  // tolerans
        p.leadType = 3;  // EdgeCAM: dikey biçim, 5 mm düz uzatma
        p.leadInAngle = p.leadOutAngle = 0;
        p.leadInRadius = p.leadOutRadius = 0;
        p.leadInLength = p.leadOutLength = 5;
        p.shortLinkDist = 60;  // zikzak dönüşleri kısa bağlantı sayılır
        p.approachDist = 5;
        p.safeZ = 5;
        break;
    case OpType::Contour2D:
        p.topZ = modelTop;
        p.bottomZ = modelTop - 5;
        p.stepDown = 2;
        break;
    case OpType::Pocket2D:
        p.topZ = modelTop;
        p.bottomZ = modelTop - 5;
        p.stepDown = 1;
        p.stepOverPct = 45;
        break;
    case OpType::Drilling:
        p.topZ = modelTop;
        p.bottomZ = modelTop - 10;
        p.cycle = DrillCycle::Peck;
        break;
    case OpType::ZLevelRough:
        p.stepDown = 1.0;
        p.stepOverPct = 40;
        p.allowance = 0.3;
        p.resolution = 0.25;
        p.detectFlats = true;  // düz tabanlarda paso kadar malzeme kalmasın (yalnız pay kalsın)
        break;
    case OpType::ParallelFinish:
        p.stepOverPct = 5;
        p.allowance = 0;
        p.resolution = 0.1;
        break;
    case OpType::ZConstFinish:
        p.allowance = 0;
        p.resolution = 0.1;
        p.zStep = 0.3;
        p.slopeMode = 2;
        p.slopeLimitDeg = 45;
        break;
    case OpType::RestRough:
        p.stepDown = 0.5;
        p.stepOverPct = 40;
        p.allowance = 0.3;
        p.resolution = 0.2;
        p.detectFlats = true;
        break;
    case OpType::Chamfer2D:
        p.topZ = modelTop;
        p.side = ContourSide::Outside;
        p.chamferWidth = 0.5;
        p.resolution = 0.01;  // tolerans (kenar sadeleştirme)
        break;
    case OpType::AdaptiveRough:
        // Düşük yan paso (%10) ile derin paso: takım boyunca eşit aşınma, sabit yük
        p.stepDown = 8.0;
        p.stepOverPct = 10;
        p.allowance = 0.3;
        p.resolution = 0.25;
        p.rampAngle = 2.0;
        break;
    case OpType::TrochoidalSlot:
        p.topZ = modelTop;
        p.bottomZ = modelTop - 10;
        p.stepDown = 10;
        p.stepOverPct = 10;
        p.slotWidth = 14;
        p.rampAngle = 2.0;
        break;
    case OpType::FloorFinish:
        p.stepOverPct = 60;
        p.allowance = 0;
        p.resolution = 0.1;
        p.slopeLimitDeg = 3;
        break;
    case OpType::CornerClean:
        p.allowance = 0;
        p.resolution = 0.1;
        break;
    case OpType::SpringPass:
        p.allowance = 0;
        p.resolution = 0.1;
        p.zStep = 0.3;
        p.slopeMode = 0;
        break;
    case OpType::Scallop:
        p.stepOverPct = 8;
        p.allowance = 0;
        p.resolution = 0.1;
        p.passes = 0;
        break;
    case OpType::PlungeRough:
        p.stepDown = 4;
        p.stepOverPct = 80;
        p.allowance = 0.3;
        p.resolution = 0.5;
        break;
    case OpType::ThreadMill:
        p.topZ = modelTop;
        p.bottomZ = modelTop - 10;
        p.threadDia = 10;
        p.threadPitch = 1.5;
        p.threadInternal = true;
        break;
    case OpType::GunDrill:
        p.topZ = modelTop;
        p.bottomZ = modelTop - 40;
        p.cycle = DrillCycle::Peck;
        break;
    case OpType::Engrave:
        p.resolution = 0.01;  // tolerans
        p.topZ = modelTop;
        p.bottomZ = modelTop - 0.3;
        p.stepDown = 0.3;
        p.side = ContourSide::On;
        break;
    case OpType::Slot:
        p.modelType = 1;  // çizim (unsur seçilmezse)
        p.topZ = modelTop;
        p.bottomZ = modelTop - 3;
        p.stepDown = 1;
        p.resolution = 0.01;
        p.safeZ = 5;
        p.approachDist = 5;
        p.leadType = 0;
        p.startExt = p.endExt = 0;
        break;
    case OpType::TextEngrave:
        p.resolution = 0.01;  // tolerans
        p.topZ = modelTop;
        p.bottomZ = modelTop - 0.2;
        p.stepDown = 0.2;
        p.text = QStringLiteral("FURCAM");
        p.textFont = QStringLiteral("Arial");
        p.textHeight = 5;
        break;
    case OpType::ProjectCurve:
    case OpType::ProjectBoundary:
    case OpType::ProjectFlow:
    case OpType::ProjectCircular:
        p.stepOverPct = 8;
        p.allowance = 0;
        p.resolution = 0.1;
        break;
    case OpType::SurfaceForm:
        p.allowance = 0;
        p.resolution = 0.1;
        p.zStep = 0.3;
        p.stepOverPct = 5;
        p.slopeLimitDeg = 45;
        break;
    case OpType::RotaryRough:
        p.stepDown = 2;
        p.stepOverPct = 50;
        p.allowance = 0.3;
        p.resolution = 0.5;
        p.rotStepA = 2;
        p.safeZ = 5;
        break;
    case OpType::RotaryFinish:
        p.stepOverPct = 8;
        p.allowance = 0;
        p.resolution = 0.2;
        p.rotStepA = 1;
        p.rotStyle = 0;
        p.safeZ = 5;
        break;
    case OpType::Undercut:
        p.stepDown = 5;
        p.stepOverPct = 20;
        p.allowance = 0;
        p.safeZ = 5;
        break;
    }
    // Ortak ayar varsayılanları (işlem penceresi): eski davranışla aynı sonuç verecek şekilde
    switch (pathopt::familyOf(type)) {
    case pathopt::Family::Mill2D:
    case pathopt::Family::Drill:
        p.useStockTop = false;  // Başlangıç / kesme derinliği elle (Üst Z / Alt Z)
        p.limitBottom = true;
        p.evenSteps = true;
        p.cutDir = 0;  // aynı yönlü
        p.regional = type == OpType::Contour2D || type == OpType::Engrave;  // kontur: her biri tabanına kadar
        break;
    case pathopt::Family::Surface3D:
        p.closeOpenPockets = true;  // takım model sınırında kalır
        p.cutDir = (type == OpType::ZConstFinish || type == OpType::SpringPass || type == OpType::Scallop) ? 0 : 2;  // Z-sabit / sabit aralıklı: tırmanma; taramalar: zikzak
        break;
    case pathopt::Family::Rough: break;
    }
    if (type == OpType::Undercut) p.useStockTop = true, p.limitBottom = false;  // bütün model
    return p;
}

static bool computeOperation3(Operation &op, const MachiningContext &ctx) {
    op.path = Toolpath{};
    op.warnings.clear();
    const Tool *tool = findTool(ctx, op.p.toolNumber);
    if (!tool) {
        op.warnings << QStringLiteral("T%1 programdaki takımlarda yok.").arg(op.p.toolNumber);
        return false;
    }
    if (!ctx.stock.valid) {
        op.warnings << QStringLiteral("Önce model veya çizim yükleyin (ham parça tanımlı değil).");
        return false;
    }
    const pathopt::Family fam = pathopt::familyOf(op.type);
    // Seçili unsurlar: işleme sınırı ve 2D işlemler için geçici çizim
    std::vector<std::vector<QPointF>> region;
    MachiningContext c2 = ctx;
    // Kütük ofseti: ham parça üstte ve yanlarda büyür (kaba ailesi bunu kendi uygular)
    if (fam != pathopt::Family::Rough && op.p.stockOffset > 1e-6) {
        const float so = float(op.p.stockOffset);
        c2.stock.min -= QVector3D(so, so, 0);
        c2.stock.max += QVector3D(so, so, so);
    }
    // 3D bitirme sınırı: kütük ofseti kadar geniş; Açık cepleri kapa işaretsizse takım kenardan yarıçapı kadar taşar
    if (fam == pathopt::Family::Surface3D && c2.model.valid) {
        const float m = float(std::max(0.0, op.p.stockOffset) + (op.p.closeOpenPockets ? 0.0 : tool->diameter / 2.0));
        c2.model.min -= QVector3D(m, m, 0);
        c2.model.max += QVector3D(m, m, 0);
    }
    // Yüzey seçimi: tarama yalnız seçili yüzeylerin çevresinde yapılır, sonra yol yüzeylere göre süzülür
    const bool byFace = facesel::supports(op.type) && ctx.mesh && !ctx.mesh->empty() && (!op.p.faces.empty() || !op.p.guardFaces.empty());
    std::vector<int> faceOf;
    if (byFace) {
        faceOf = facesel::faceIds(*ctx.mesh);
        if (!op.p.faces.empty()) {
            const Bounds fb = facesel::bounds(*ctx.mesh, faceOf, op.p.faces);
            if (!fb.valid) {
                op.warnings << QStringLiteral("Seçilen yüzeyler modelde yok. İşleme sağ tıklayıp \"Yüzeylerini değiştir\" ile yeniden seçin.");
                return false;
            }
            const float m = float(tool->diameter / 2.0 + std::max(0.0, op.p.effXY()) + 1.0);
            for (int k = 0; k < 2; ++k) {
                c2.model.min[k] = std::max(c2.model.min[k], fb.min[k] - m);
                c2.model.max[k] = std::min(c2.model.max[k], fb.max[k] + m);
            }
        }
    }
    Drawing2D featDrawing;
    Operation work = op;  // 2D işlemlerde geometri indeksleri geçici çizime göre değiştirilir
    const bool is2D = op.type == OpType::Contour2D || op.type == OpType::Pocket2D || op.type == OpType::Drilling ||
                      op.type == OpType::Chamfer2D || op.type == OpType::TrochoidalSlot ||
                      op.type == OpType::ThreadMill || op.type == OpType::GunDrill || op.type == OpType::Engrave || op.type == OpType::Slot;
    std::vector<const Feature *> feats;
    std::vector<int> drawIdx;  // feats[k] -> featDrawing indeksi
    // Model tipi Yüzey (2D işlemde): unsur seçilmemişse modeldeki uygun unsurların tümü kullanılır
    std::vector<int> featSel = op.p.features;
    if ((op.type == OpType::ZConstFinish || ((op.type == OpType::ParallelFinish || op.type == OpType::Scallop) && op.p.ecLinks)) && !op.p.selectedOnly) featSel.clear();  // İşlenecek yüzeyi seç kapalı: tüm model
    if ((op.type == OpType::Drilling || op.type == OpType::GunDrill) && op.p.modelType == 1) featSel.clear();  // Model tipi Çizgi: çizimdeki daireler
    if (is2D && op.p.modelType == 0 && featSel.empty() && op.type != OpType::Facing && op.type != OpType::TextEngrave) {
        if (!ctx.features || ctx.features->empty()) {
            op.warnings << QStringLiteral("Model tipi Yüzey: modelde unsur yok (önce Unsur bul); çizim kullanıldı.");
        } else {
            for (int i = 0; i < static_cast<int>(ctx.features->size()); ++i) {
                const Feature::Type ft = (*ctx.features)[static_cast<size_t>(i)].type;
                bool use = false;
                switch (op.type) {
                case OpType::Drilling:
                case OpType::GunDrill:
                case OpType::ThreadMill: use = ft == Feature::Hole; break;
                case OpType::Pocket2D:
                case OpType::TrochoidalSlot: use = ft == Feature::Pocket || ft == Feature::Cavity || ft == Feature::OpenPocket; break;
                default: use = ft != Feature::Flat && ft != Feature::StepBore; break;
                }
                if (use) featSel.push_back(i);
            }
            if (featSel.empty()) op.warnings << QStringLiteral("Model tipi Yüzey: bu işleme uygun unsur bulunamadı; çizim kullanıldı.");
        }
    }
    // Sınır kontrolü: takım merkezde / sınırın içinde / dışında, artı ofset
    auto applyBoundaryCtrl = [&]() {
        const double bd = (op.p.boundaryCtrl == 1 ? -tool->diameter / 2.0 : op.p.boundaryCtrl == 2 ? tool->diameter / 2.0 : 0.0) + op.p.boundaryOffset;
        if (std::abs(bd) < 1e-6 || region.empty()) return;
        PathsD rp;
        for (const auto &pl : region) rp.push_back(toPath(pl));
        rp = Union(rp, FillRule::EvenOdd, 4);
        rp = InflatePaths(rp, bd, JoinType::Round, EndType::Polygon, 2.0, 4);
        region.clear();
        for (const PathD &q : rp) {
            std::vector<QPointF> pl;
            for (const PointD &pt : q) pl.emplace_back(pt.x, pt.y);
            region.push_back(std::move(pl));
        }
    };
    if (!featSel.empty()) {
        if (!ctx.features) {
            op.warnings << QStringLiteral("Unsur listesi yok: modeli yeniden açın.");
            return false;
        }
        for (int fi : featSel)
            if (fi >= 0 && fi < static_cast<int>(ctx.features->size())) feats.push_back(&(*ctx.features)[static_cast<size_t>(fi)]);
        if (feats.empty()) {
            op.warnings << QStringLiteral("Seçili unsurlar artık yok (model değişmiş olabilir); işlemi düzenleyip unsur seçin.");
            return false;
        }
        region = featureRegion(*ctx.features, featSel);
        applyBoundaryCtrl();
        if (region.empty()) {
            op.warnings << QStringLiteral("Sınır kontrolü (takım içinde / ofset) sonrası işlenecek alan kalmadı.");
            return false;
        }
        c2.region = &region;
        if (is2D) {
            work.p.geometry.clear();
            drawIdx.clear();
            double top = -1e30, bottom = 1e30;
            for (const Feature *f : feats) {
                Polyline2D pl;
                pl.pts = f->boundary;
                pl.closed = true;
                if (f->type == Feature::Hole || f->type == Feature::StepBore) {
                    pl.isCircle = true;
                    pl.center = f->center;
                    pl.diameter = f->diameter;
                }
                drawIdx.push_back(static_cast<int>(featDrawing.items.size()));
                work.p.geometry.push_back(static_cast<int>(featDrawing.items.size()));
                featDrawing.items.push_back(pl);
                if (f->type == Feature::Flat)
                    for (const auto &isl : f->islands) {
                        Polyline2D ip;
                        ip.pts = isl;
                        ip.closed = true;
                        work.p.geometry.push_back(static_cast<int>(featDrawing.items.size()));
                        featDrawing.items.push_back(ip);
                    }
                top = std::max(top, f->topZ);
                bottom = std::min(bottom, f->bottomZ);
            }
            c2.drawing = &featDrawing;
            if (op.p.zFromFeatures) {
                work.p.topZ = op.p.topZ = top;
                if (op.type == OpType::Contour2D || op.type == OpType::Pocket2D || op.type == OpType::TrochoidalSlot || op.type == OpType::Slot)
                    work.p.bottomZ = op.p.bottomZ = bottom;
            }
        }
    }

    // Model tipi Çizgi (3D işlemde): seçili kapalı çizimler işleme sınırı olur
    const bool proj = op.type == OpType::ProjectCurve || op.type == OpType::ProjectBoundary || op.type == OpType::ProjectFlow || op.type == OpType::ProjectCircular;
    if ((fam == pathopt::Family::Surface3D || fam == pathopt::Family::Rough) && !proj && op.p.modelType == 1 && feats.empty()) {
        if (ctx.drawing)
            for (int gi : op.p.geometry)
                if (gi >= 0 && gi < static_cast<int>(ctx.drawing->items.size()) && ctx.drawing->items[static_cast<size_t>(gi)].closed)
                    region.push_back(ctx.drawing->items[static_cast<size_t>(gi)].pts);
        if (region.empty()) {
            op.warnings << QStringLiteral("Model tipi Çizgi: Sınır sayfasından kapalı çizim seçin (tüm yüzey işlendi).");
        } else {
            applyBoundaryCtrl();
            if (region.empty()) {
                op.warnings << QStringLiteral("Sınır kontrolü sonrası işlenecek alan kalmadı.");
                return false;
            }
            c2.region = &region;
        }
    }
    // Kaba işleme: kısmi işleme kutusu sınırla kesişir, fikstürler modele eklenir
    Mesh fixtureMesh, cappedMesh;
    int cappedCount = 0;
    if (fam == pathopt::Family::Rough) {
        if (op.p.partial) {
            const double x0 = std::min(op.p.partX0, op.p.partX1), x1 = std::max(op.p.partX0, op.p.partX1);
            const double y0 = std::min(op.p.partY0, op.p.partY1), y1 = std::max(op.p.partY0, op.p.partY1);
            if (x1 - x0 < 1e-3 || y1 - y0 < 1e-3) {
                op.warnings << QStringLiteral("Kısmi işleme kutusu boş; Düzenle... ile X / Y sınırlarını girin.");
                return false;
            }
            const PathD box{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
            PathsD rp;
            if (c2.region) {
                for (const auto &pl : region) rp.push_back(toPath(pl));
                rp = Intersect(rp, PathsD{box}, FillRule::EvenOdd, 4);
            } else {
                rp.push_back(box);
            }
            region.clear();
            for (const PathD &q : rp) {
                std::vector<QPointF> pl;
                for (const PointD &pt : q) pl.emplace_back(pt.x, pt.y);
                region.push_back(std::move(pl));
            }
            if (region.empty()) {
                op.warnings << QStringLiteral("Kısmi işleme kutusu işleme sınırının dışında.");
                return false;
            }
            c2.region = &region;
        }
    }
    if ((fam == pathopt::Family::Rough || op.type == OpType::ZConstFinish) && op.p.fixtureCheck && !op.p.fixtures.empty() && ctx.mesh) {
        fixtureMesh = roughx::withFixtures(*ctx.mesh, op.p);
        c2.mesh = &fixtureMesh;
    }
    // Yüzeydeki delikleri kapat: 3D bitirmede takım delik ağızlarının üstünden geçer
    if (op.p.capHoles && pathopt::familyOf(op.type) == pathopt::Family::Surface3D && c2.mesh && !c2.mesh->empty() && ctx.features) {
        cappedMesh = roughx::withCappedHoles(*c2.mesh, *ctx.features, op.p.capMaxDia, &cappedCount);
        if (cappedCount > 0) {
            c2.mesh = &cappedMesh;
        } else {
            op.warnings << QStringLiteral("Delikleri kapat: kapatılacak delik unsuru bulunamadı (Unsur Bul ile delikleri tanıtın).");
        }
    }
    // Kontrol yüzeyleri (Z seviye): seçili kapalı çizimlerin içine takım girmez (pay + takım yarıçapı)
    if ((op.type == OpType::ZConstFinish || op.type == OpType::ParallelFinish || op.type == OpType::Scallop) && !op.p.checkGeom.empty() && ctx.drawing) {
        PathsD avoid;
        for (int gi : op.p.checkGeom)
            if (gi >= 0 && gi < static_cast<int>(ctx.drawing->items.size()) && ctx.drawing->items[static_cast<size_t>(gi)].closed)
                avoid.push_back(toPath(ctx.drawing->items[static_cast<size_t>(gi)].pts));
        if (!avoid.empty()) {
            avoid = InflatePaths(Union(avoid, FillRule::NonZero, 4), tool->diameter / 2.0 + std::max(0.0, op.p.checkClear), JoinType::Round, EndType::Polygon, 2.0, 4);
            PathsD base;
            if (c2.region) {
                for (const auto &pl : region) base.push_back(toPath(pl));
                base = Union(base, FillRule::EvenOdd, 4);
            } else {
                const double m = tool->diameter * 2 + 10;
                base.push_back(PathD{{ctx.stock.min.x() - m, ctx.stock.min.y() - m}, {ctx.stock.max.x() + m, ctx.stock.min.y() - m},
                                     {ctx.stock.max.x() + m, ctx.stock.max.y() + m}, {ctx.stock.min.x() - m, ctx.stock.max.y() + m}});
            }
            const PathsD rp = Difference(base, avoid, FillRule::NonZero, 4);
            region.clear();
            for (const PathD &q : rp) {
                std::vector<QPointF> pl;
                for (const PointD &pt : q) pl.emplace_back(pt.x, pt.y);
                region.push_back(std::move(pl));
            }
            c2.region = &region;
        }
    }
    // Motor parametreleri: XY / Z payı, 2D derinlik onay kutuları
    const OpParams before = op.p;
    // Sığ alanlar (Z seviye): atla / paralel ile işle -> Z seviye yalnız dik alanlarda
    if (op.type == OpType::ZConstFinish) {
        op.p.slopeMode = op.p.shallowMode > 0 ? 2 : 0;
        op.p.slopeLimitDeg = op.p.shallowAngle;
    }
    // Fikstür ham parçadan yüksekse güvenli yükseklik fikstürü aşar
    if (fam == pathopt::Family::Rough || op.type == OpType::ZConstFinish) {
        const double ft = roughx::fixtureTop(op.p);
        const double st = ctx.stock.max.z() + std::max(0.0, op.p.stockOffset);
        if (ft > st) op.p.safeZ = std::max(op.p.safeZ, ft - st + std::max(2.0, op.p.approachDist));
    }
    double allowUsed = op.p.allowance;
    auto tune = [&](OpParams &q) {
        if (fam == pathopt::Family::Surface3D || fam == pathopt::Family::Mill2D) q.allowance = op.p.effXY();
        if (fam == pathopt::Family::Mill2D || fam == pathopt::Family::Drill) {
            const bool zFeat = !feats.empty() && op.p.zFromFeatures;
            if (!zFeat && op.p.useStockTop) q.topZ = c2.stock.max.z();
            if (!zFeat && !op.p.limitBottom && c2.model.valid && fam == pathopt::Family::Mill2D) q.bottomZ = c2.model.min.z();
            if (fam == pathopt::Family::Mill2D && op.p.useXYZAllowance && q.bottomZ < q.topZ) q.bottomZ = std::min(q.topZ, q.bottomZ + op.p.zAllowance);
        }
    };
    tune(op.p);
    tune(work.p);
    allowUsed = op.p.allowance;

    bool ok = false;
    if (is2D && !feats.empty() && (op.type == OpType::Drilling || op.type == OpType::GunDrill)) {
        // Delikler derinliklerine göre gruplanır; boydan boya deliklerde matkap ucu 1 mm + uç boyu kadar aşağı iner
        const double tip = tool->type == ToolType::Drill ? tool->diameter / 2.0 / std::tan(tool->pointAngle / 2.0 * kPi / 180.0) : 0.0;
        std::vector<std::pair<std::pair<double, double>, std::vector<int>>> groups;
        for (size_t k = 0; k < feats.size(); ++k) {
            const Feature *f = feats[k];
            if (f->type != Feature::Hole && f->type != Feature::StepBore) {
                op.warnings << QStringLiteral("Delik olmayan unsur atlandı: %1").arg(f->describe());
                continue;
            }
            const double bottom = f->through ? f->bottomZ - 1.0 - tip : f->bottomZ;
            const double top = f->topZ;
            auto it = std::find_if(groups.begin(), groups.end(), [&](const auto &g) {
                return std::abs(g.first.first - top) < 1e-3 && std::abs(g.first.second - bottom) < 1e-3;
            });
            if (it == groups.end()) groups.push_back({{top, bottom}, {drawIdx[k]}});
            else it->second.push_back(drawIdx[k]);
        }
        for (const auto &g : groups) {
            Operation part = work;
            part.path = Toolpath{};
            part.p.geometry = g.second;
            part.p.topZ = g.first.first;
            part.p.bottomZ = op.p.zFromFeatures ? g.first.second : op.p.bottomZ;
            if (computeDrilling(part, c2, *tool)) {
                ok = true;
                op.path.moves.insert(op.path.moves.end(), part.path.moves.begin(), part.path.moves.end());
                op.path.cycles.insert(op.path.cycles.end(), part.path.cycles.begin(), part.path.cycles.end());
            }
            op.warnings << part.warnings;
        }
        if (!groups.empty() && op.p.zFromFeatures) {
            op.p.topZ = groups.front().first.first;
            op.p.bottomZ = groups.front().first.second;
        }
    } else if (is2D && !feats.empty()) {
        work.path = Toolpath{};
        switch (op.type) {
        case OpType::Contour2D: ok = computeContour(work, c2, *tool); break;
        case OpType::Pocket2D: ok = computePocket(work, c2, *tool); break;
        case OpType::Chamfer2D: ok = op.p.ecLinks ? computeChamferEc(work, c2, *tool) : computeChamfer(work, c2, *tool); break;
        case OpType::TrochoidalSlot: ok = computeTrochoidalSlot(work, c2, *tool); break;
        case OpType::ThreadMill: ok = computeThreadMill(work, c2, *tool); break;
        case OpType::Engrave:
            if (op.p.ecLinks) ok = computeEngraveEc(work, c2, *tool);
            else work.p.side = ContourSide::On, ok = computeContour(work, c2, *tool);
            break;
        case OpType::Slot: ok = computeSlotEc(work, c2, *tool); break;
        default: break;
        }
        op.path = std::move(work.path);
        op.warnings << work.warnings;
    } else
    switch (op.type) {
    case OpType::Facing: ok = computeFacing(op, c2, *tool); break;
    case OpType::Contour2D: ok = computeContour(op, c2, *tool); break;
    case OpType::Pocket2D: ok = computePocket(op, c2, *tool); break;
    case OpType::Drilling: ok = computeDrilling(op, c2, *tool); break;
    case OpType::ZLevelRough: ok = computeZLevelRough(op, c2, *tool); break;
    case OpType::ParallelFinish:
    case OpType::ZConstFinish:
        if (op.type == OpType::ParallelFinish && op.p.ecLinks) {
            ok = computeParallelEc(op, c2, *tool);
            break;  // bölge, bağlantılar motor içinde
        }
        ok = op.type == OpType::ParallelFinish ? computeParallelFinish(op, c2, *tool) : computeZConstFinish(op, c2, *tool);
        if (op.type == OpType::ZConstFinish && op.p.shallowMode == 2) {
            // Sığ alanlar paralel pasolarla
            Operation sh = op;
            sh.path = Toolpath{};
            sh.warnings.clear();
            sh.p.slopeMode = 1;
            sh.p.slopeLimitDeg = op.p.shallowAngle;
            sh.p.stepOverPct = op.p.shallowStepPct;
            sh.p.angleDeg = op.p.shallowDir;
            if (computeParallelFinish(sh, c2, *tool)) {
                op.path.moves.insert(op.path.moves.end(), sh.path.moves.begin(), sh.path.moves.end());
                ok = true;
            }
        }
        if (ok && c2.region) {
            clipToRegion(op.path, *c2.region, ctx.stock.max.z() + op.p.safeZ);
            if (op.path.moves.empty()) {
                op.warnings << QStringLiteral("Seçili unsurlarda bitirme yolu kalmadı.");
                ok = false;
            }
        }
        break;
    case OpType::RestRough: {
        if (op.p.restSource == 1) {
            // Kütük: önceki bütün işlemlerin simülasyonundan kalan malzeme
            std::vector<const Operation *> prev;
            int rotary = 0;
            if (ctx.before)
                for (const Operation &o : *ctx.before) {
                    if (o.path.empty()) continue;
                    if (std::any_of(o.path.moves.begin(), o.path.moves.end(), [](const Move &m) { return m.a != 0.f; })) ++rotary;
                    else prev.push_back(&o);
                }
            if (prev.empty()) {
                op.warnings << QStringLiteral("Bu işlemden önce hesaplanmış işlem yok; kalan malzeme bilinemiyor. Önce kaba işlemi ekleyin ya da Kütük Tipi'ni Önceki Takım yapın.");
                break;
            }
            if (rotary) op.warnings << QStringLiteral("%1 adet 4. eksen işlemi kalan malzeme hesabına katılmadı.").arg(rotary);
            const double area = double(ctx.stock.size().x()) * double(ctx.stock.size().y());
            const double sres = std::clamp(std::max(op.p.resolution, std::sqrt(area / 1.5e6)), 0.1, 2.0);
            auto prog = ctx.progress;
            SimResult r = simulate(prev, ctx, sres, 0.35, prog ? SimProgress([&](double f) { return prog(0.4 * f); }) : SimProgress());
            if (r.cancelled) {
                op.warnings << QStringLiteral("Hesap iptal edildi.");
                break;
            }
            c2.rest = std::make_shared<const HeightMap>(std::move(r.stock));
            if (prog) c2.progress = [prog](double f) { return prog(0.4 + 0.6 * f); };
            ok = computeZLevelRough(op, c2, *tool);
            break;
        }
        const Tool *ref = findTool(c2, op.p.refToolNumber);
        if (!ref) {
            op.warnings << QStringLiteral("Önceki takım T%1 programda yok.").arg(op.p.refToolNumber);
            break;
        }
        ok = computeZLevelRough(op, c2, *tool, ref);
        break;
    }
    case OpType::Chamfer2D: ok = op.p.ecLinks ? computeChamferEc(op, c2, *tool) : computeChamfer(op, c2, *tool); break;
    case OpType::AdaptiveRough: ok = computeAdaptiveRough(op, c2, *tool); break;
    case OpType::TrochoidalSlot: ok = computeTrochoidalSlot(op, c2, *tool); break;
    case OpType::GunDrill: ok = computeDrilling(op, c2, *tool); break;
    case OpType::Engrave: {
        if (op.p.ecLinks) {
            ok = computeEngraveEc(op, c2, *tool);
            break;
        }
        Operation e = op;
        e.p.side = ContourSide::On;
        ok = computeContour(e, c2, *tool);
        op.path = std::move(e.path);
        op.warnings << e.warnings;
        break;
    }
    case OpType::ThreadMill: ok = computeThreadMill(op, c2, *tool); break;
    case OpType::TextEngrave: ok = op.p.ecLinks ? computeEngraveEc(op, c2, *tool) : computeTextEngrave(op, c2, *tool); break;
    case OpType::Slot: ok = computeSlotEc(op, c2, *tool); break;
    case OpType::FloorFinish:
    case OpType::CornerClean:
    case OpType::Scallop:
    case OpType::ProjectCurve:
    case OpType::ProjectBoundary:
    case OpType::ProjectFlow:
    case OpType::ProjectCircular:
        switch (op.type) {
        case OpType::FloorFinish: ok = op.p.ecLinks ? computeFloorFinishEc(op, c2, *tool) : computeFloorFinish(op, c2, *tool); break;
        case OpType::CornerClean: ok = computeCornerClean(op, c2, *tool); break;
        case OpType::Scallop:
            ok = op.p.ecLinks ? computeScallopEc(op, c2, *tool) : computeScallop(op, c2, *tool);
            break;
        default: ok = computeProjected(op, c2, *tool); break;
        }
        if (ok && c2.region && op.type != OpType::ProjectCurve && !(op.type == OpType::Scallop && op.p.ecLinks)) {  // sabit aralıklı (pencere): bölge motor içinde
            clipToRegion(op.path, *c2.region, ctx.stock.max.z() + op.p.safeZ);
            if (op.path.moves.empty()) {
                op.warnings << QStringLiteral("Seçili unsurlarda takım yolu kalmadı.");
                ok = false;
            }
        }
        break;
    case OpType::PlungeRough: ok = computePlungeRough(op, c2, *tool); break;
    case OpType::SpringPass: {
        Operation e = op;
        e.p.allowance = 0;
        ok = computeZConstFinish(e, c2, *tool);
        op.path = std::move(e.path);
        op.warnings << e.warnings;
        if (ok && c2.region) clipToRegion(op.path, *c2.region, ctx.stock.max.z() + op.p.safeZ);
        break;
    }
    case OpType::SurfaceForm: {
        // Dik yüzeyler Z-sabit, sığ yüzeyler paralel
        Operation steep = op, shallow = op;
        steep.p.slopeMode = 2;
        shallow.p.slopeMode = 1;
        const bool a = computeZConstFinish(steep, c2, *tool);
        const bool b2 = computeParallelFinish(shallow, c2, *tool);
        ok = a || b2;
        if (a) op.path.moves.insert(op.path.moves.end(), steep.path.moves.begin(), steep.path.moves.end());
        if (b2) op.path.moves.insert(op.path.moves.end(), shallow.path.moves.begin(), shallow.path.moves.end());
        op.warnings << steep.warnings << shallow.warnings;
        if (ok && c2.region) clipToRegion(op.path, *c2.region, ctx.stock.max.z() + op.p.safeZ);
        break;
    }
    }
    const double faceAllow = op.type == OpType::SpringPass ? 0.0 : op.p.allowance;
    auto clipFaces = [&](const std::vector<int> &faces) {
        const auto r = facesel::clip(op.path, *ctx.mesh, faceOf, faces, op.p.guardFaces, op.p.guardClear, *tool, faceAllow, op.p.resolution, ctx.stock.max.z() + op.p.safeZ, ctx.progress);
        if (r.cancelled) {
            op.path = Toolpath{};
            op.warnings << QStringLiteral("Hesap iptal edildi.");
            return false;
        }
        if (op.path.moves.empty()) {
            op.warnings << QStringLiteral("Seçilen yüzeylerde bu takım ve stratejiyle yol çıkmadı.");
            return false;
        }
        return true;
    };
    if (byFace && std::any_of(op.p.guardFaces.begin(), op.p.guardFaces.end(), [&](int f) { return std::find(faceOf.begin(), faceOf.end(), f) == faceOf.end(); }))
        op.warnings << QStringLiteral("Korunan yüzey modelde bulunamadı; işlemin yüzeylerini yeniden seçin.");
    if (ok && byFace) ok = clipFaces(op.p.faces);
    // Motor için değiştirilen parametreleri geri al (kullanıcı ayarı korunur)
    op.p.allowance = before.allowance;
    op.p.safeZ = before.safeZ;
    op.p.slopeMode = before.slopeMode;
    op.p.slopeLimitDeg = before.slopeLimitDeg;
    if ((fam == pathopt::Family::Mill2D || fam == pathopt::Family::Drill) && !(!feats.empty() && op.p.zFromFeatures)) {
        op.p.topZ = before.topZ;
        op.p.bottomZ = before.bottomZ;
    }
    const std::vector<Toolpath::Tab> tabList = op.path.tabs;
    // Ortak ayarlar: yön, sıra, bölgesel, derinlik sınırları, köşe yumuşatma, son paso, bağlantı / yaklaşma, işlem sonu
    if (ok) {
        if (op.type == OpType::PlungeRough) {
            if (op.p.endRetract == 1)
                while (op.path.moves.size() > 1 && op.path.moves.back().type == Move::Rapid &&
                       op.path.moves.back().p.z() > op.path.moves[op.path.moves.size() - 2].p.z())
                    op.path.moves.pop_back();
        } else if (fam == pathopt::Family::Rough) {
            roughx::apply(op, c2, *tool);
        } else if (op.type != OpType::Facing && op.type != OpType::Slot && !((op.type == OpType::FloorFinish || op.type == OpType::Chamfer2D || op.type == OpType::Engrave || op.type == OpType::TextEngrave || op.type == OpType::ParallelFinish || op.type == OpType::Scallop) && op.p.ecLinks)) {  // yüzey temizleme / taban finish kendi motorunda
            pathopt::apply(op, c2, *tool, allowUsed);
        }
        if (op.path.empty()) {
            op.warnings << QStringLiteral("Ayarlardan sonra takım yolu kalmadı.");
            ok = false;
        }
    }
    if (ok && !tabList.empty()) {  // giriş / çıkış hareketleri de eklendikten sonra
        op.path.tabs = tabList;
        if (const int n = tabs::apply(op.path)) op.path.notes << QStringLiteral("%1 tutma köprüsü: genişlik %2, yükseklik %3 mm").arg(n).arg(op.p.tabWidth).arg(op.p.tabHeight);
        op.path.tabs.clear();
    }
    // Eklenen giriş / bağlantı hareketleri de korunan yüzeye yaklaşmasın
    if (ok && byFace && !op.p.guardFaces.empty()) ok = clipFaces({});
    if (ok && cappedCount > 0) op.path.notes << QStringLiteral("Yüzeydeki %1 delik kapatıldı").arg(cappedCount);
    // Takım yolunu dönüştür: taşı / döndür / aynala (kopyalarla)
    if (ok && op.p.xfMode != 0) pathxf::apply(op, ctx.stock.max.z() + std::max(1.0, op.p.safeZ));
    // Çıkış noktası (tüm stratejiler): işlem bitince takım emniyet yüksekliğinde bu noktaya gider
    if (ok && op.p.exitMode == 1 && !op.path.moves.empty()) {
        const QVector3D last = op.path.moves.back().p;
        const float z = std::max(last.z(), float(ctx.stock.max.z() + std::max(1.0, op.p.safeZ)));
        if (last.z() < z - 1e-4f) op.path.moves.push_back({Move::Rapid, QVector3D(last.x(), last.y(), z)});
        op.path.moves.push_back({Move::Rapid, QVector3D(float(op.p.exitX), float(op.p.exitY), z)});
    }
    // Talaş inceltme: yan paso (ae) takım yarıçapından azsa talaş incelir; kesme ilerlemesi
    // f = 1 / sqrt(1 - (1 - 2 ae/D)^2) ile artırılır (dalma, rampa, giriş / bağlantı hareketleri hariç)
    if (ok && op.p.chipThinning &&
        (fam == pathopt::Family::Rough || op.type == OpType::Pocket2D || op.type == OpType::TrochoidalSlot)) {
        const double f = chipThinFactor(op.p.stepOverPct / 100.0, op.p.chipThinMax);
        if (f > 1.0 + 1e-3) {
            for (size_t k = 1; k < op.path.moves.size(); ++k) {
                Move &m = op.path.moves[k];
                if (m.type != Move::Feed || std::abs(m.feedPct - 100.f) > 1e-3f) continue;
                if (m.p.z() < op.path.moves[k - 1].p.z() - 0.01f) continue;  // rampa / dalma
                m.feedPct = float(100.0 * f);
            }
            op.path.notes << QStringLiteral("Talaş inceltme: kesme ilerlemesi ×%1").arg(f, 0, 'f', 2);
        }
    }
    // Takım boyu kontrolü: en derin nokta, taşma boyunun yetip yetmediği
    if (ok && !op.path.moves.empty()) {
        double minZ = 1e30;
        for (const Move &m : op.path.moves) minZ = std::min<double>(minZ, m.p.z());
        const double depth = ctx.stock.max.z() - minZ;
        if (depth > tool->fluteLength + 1e-6)
            op.warnings << QStringLiteral("Kesme derinliği %1 mm, T%2 kesme boyunu (%3 mm) aşıyor; tutucu veya sap çarpabilir.")
                               .arg(depth, 0, 'f', 1)
                               .arg(tool->number)
                               .arg(tool->fluteLength, 0, 'f', 1);
        // Tutucu çarpışma kontrolü (3D modele göre): gerekirse en az taşma boyunu öner
        if (ctx.mesh && !ctx.mesh->empty()) op.warnings << checkHolderClearance(op.path, *ctx.mesh, *tool);
    }
    op.dirty = !ok;
    return ok;
}

// ============================================================================================
// 4. eksen (A): endeksli 3+1 ve silindire sarma
QMatrix4x4 rotaryMatrix(double aDeg, double y, double z) {
    QMatrix4x4 m;
    m.translate(0, float(y), float(z));
    m.rotate(float(std::remainder(aDeg, 360.0)), 1, 0, 0);
    m.translate(0, float(-y), float(-z));
    return m;
}

QVector3D partPoint(const Move &m, double aY, double aZ) {
    if (std::abs(m.a) < 1e-9f) return m.p;
    return rotaryMatrix(-m.a, aY, aZ).map(m.p);
}

static Bounds mapBounds(const Bounds &b, const QMatrix4x4 &m) {
    Bounds r;
    if (!b.valid) return r;
    for (int k = 0; k < 8; ++k) r.expand(m.map(QVector3D(k & 1 ? b.max.x() : b.min.x(), k & 2 ? b.max.y() : b.min.y(), k & 4 ? b.max.z() : b.min.z())));
    r.valid = true;
    return r;
}

// ---- 4. eksen döner yüzey ızgarası ----
// r(k, i): A_k = 360 k / nA açısında, X_i'de takım ucunun A ekseninden uzaklığı (takım üstte, Y = eksen).
// Hız: her açıda tüm model yerine yalnız takımın altındaki ince şerit (|y - eksen| <= takım yarıçapı) döndürülüp
// rasterleştirilir; açılar iş parçacıklarına bölünür. Modelin olmadığı hücreler (radyal delik) o X'teki en
// yüksek değerle doldurulur (takım eksene dalmaz).
namespace {
struct RotGrid {
    int nA = 0, nX = 0;
    double x0 = 0, x1 = 0;
    std::vector<float> r;
    float at(int k, int i) const { return r[size_t(k) * size_t(nX) + size_t(i)]; }
    float &at(int k, int i) { return r[size_t(k) * size_t(nX) + size_t(i)]; }
    double xAt(int i) const { return x0 + (x1 - x0) * i / (nX - 1); }
    double aAt(int k) const { return 360.0 * k / nA; }
    double rMax() const { return r.empty() ? 0.0 : double(*std::max_element(r.begin(), r.end())); }
    // açı (derece, sınırsız) ve X'te bilineer ara değer
    double sample(double a, double x) const {
        double u = std::fmod(a, 360.0);
        if (u < 0) u += 360.0;
        const double fk = u / 360.0 * nA, fi = (x - x0) / (x1 - x0) * (nX - 1);
        const int k0 = int(std::floor(fk)) % nA, k1 = (k0 + 1) % nA;
        const int i0 = std::clamp(int(std::floor(fi)), 0, nX - 2), i1 = i0 + 1;
        const double tk = fk - std::floor(fk), ti = std::clamp(fi - i0, 0.0, 1.0);
        // Basamakta (cep duvarı) doğrusal ara değer duvar kenarını keser: fark büyükse yüksek olan alınır
        // (45°'den dik eğim basamak sayılır)
        const double dX = (x1 - x0) / (nX - 1), dAr = 2 * 3.14159265358979 / nA;
        auto mix = [](double p, double q, double t, double jump) {
            return std::abs(p - q) > std::max(0.05, jump) ? std::max(p, q) : p * (1 - t) + q * t;
        };
        const double v0 = ti <= 1e-9 ? at(k0, i0) : mix(at(k0, i0), at(k0, i1), ti, dX);
        const double v1 = ti <= 1e-9 ? at(k1, i0) : mix(at(k1, i0), at(k1, i1), ti, dX);
        return tk <= 1e-9 ? v0 : mix(v0, v1, tk, std::max(v0, v1) * dAr);
    }
};

// Küre uç için kesin değme (drop cutter): (x, y) dikey çizgisinde, R yarıçaplı kürenin üçgenlere (yüz, kenar, köşe)
// değdiği en yüksek merkez. Dönen uç yüksekliği (merkez - Rt). Değmezse -1e30.
double ballDropTri(const Triangle &t, double x, double y, double R, double Rt) {
    double best = -1e30;
    const double R2 = R * R;
    // köşeler
    for (int k = 0; k < 3; ++k) {
        const double dx = t.v[k].x() - x, dy = t.v[k].y() - y, d2 = dx * dx + dy * dy;
        if (d2 <= R2) best = std::max(best, t.v[k].z() + std::sqrt(R2 - d2));
    }
    // yüz
    const QVector3D e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0];
    QVector3D n = QVector3D::crossProduct(e1, e2);
    const float nl = n.length();
    if (nl > 1e-12f) {
        n /= nl;
        if (n.z() < 0) n = -n;
        if (n.z() > 1e-6f) {
            const double cz = (R + QVector3D::dotProduct(n, t.v[0]) - n.x() * x - n.y() * y) / n.z();
            const QVector3D q = QVector3D(float(x), float(y), float(cz)) - n * float(R) - t.v[0];
            const double d00 = QVector3D::dotProduct(e1, e1), d01 = QVector3D::dotProduct(e1, e2), d11 = QVector3D::dotProduct(e2, e2);
            const double d20 = QVector3D::dotProduct(q, e1), d21 = QVector3D::dotProduct(q, e2), den = d00 * d11 - d01 * d01;
            if (std::abs(den) > 1e-12) {
                const double v = (d11 * d20 - d01 * d21) / den, w = (d00 * d21 - d01 * d20) / den;
                if (v >= -1e-9 && w >= -1e-9 && v + w <= 1 + 1e-9) best = std::max(best, cz);
            }
        }
    }
    // kenarlar: merkez, kenar doğrusuna R uzaklıkta (silindir) ve dik iz düşümü kenarın içinde
    for (int k = 0; k < 3; ++k) {
        const QVector3D &P0 = t.v[k], &P1 = t.v[(k + 1) % 3];
        const double dx = P1.x() - P0.x(), dy = P1.y() - P0.y(), dz = P1.z() - P0.z();
        const double dd = dx * dx + dy * dy + dz * dz, h2 = dx * dx + dy * dy;
        if (h2 < 1e-12) continue;  // dik kenar: köşeler yeter
        const double Ax = x - P0.x(), Ay = y - P0.y(), Az = -P0.z();
        const double Ad = Ax * dx + Ay * dy + Az * dz, AA = Ax * Ax + Ay * Ay + Az * Az;
        const double qa = dd - dz * dz, qb = 2 * (Az * dd - Ad * dz), qc = AA * dd - Ad * Ad - R2 * dd;
        const double disc = qb * qb - 4 * qa * qc;
        if (disc < 0) continue;
        const double tz = (-qb + std::sqrt(disc)) / (2 * qa);
        const double u = (Ad + tz * dz) / dd;
        if (u >= 0 && u <= 1) best = std::max(best, tz);
    }
    (void)Rt;
    return best;
}

bool buildRotGrid(RotGrid &g, const Mesh &mesh, const Tool &tool, double allowance, double aY, double aZ, double x0, double x1, double res,
                  double stepA, const std::function<bool(double)> &progress) {
    g.x0 = x0;
    g.x1 = x1;
    g.nA = std::max(8, int(std::ceil(360.0 / std::clamp(stepA, 0.2, 30.0))));
    g.nX = std::max(2, int(std::ceil((x1 - x0) / res)) + 1);
    g.r.assign(size_t(g.nA) * size_t(g.nX), 0.f);
    const double tr = tool.diameter / 2.0 + std::max(0.0, allowance);
    const double halfW = tr + 3 * res + 0.5;
    // STL'de küre uç kesin üçgen değmesiyle (ızgara yuvarlaması yok); gerçek yüzeyli (STEP) modelde clAtPoint zaten kesin
    const bool exactBall = tool.type == ToolType::BallEndMill && !mesh.hasSurface() && allowance >= 0;
    const double xa = x0 - halfW, xb = x1 + halfW;
    // X aralığına giren üçgenler (dönmeyle X değişmez); eksene göre kutupsal en büyük yarıçapı da tutulur
    std::vector<int> cand;
    cand.reserve(mesh.triangles.size());
    for (size_t ti = 0; ti < mesh.triangles.size(); ++ti) {
        const Triangle &t = mesh.triangles[ti];
        const float mnx = std::min({t.v[0].x(), t.v[1].x(), t.v[2].x()}), mxx = std::max({t.v[0].x(), t.v[1].x(), t.v[2].x()});
        if (mxx < xa || mnx > xb) continue;
        cand.push_back(int(ti));
    }
    const int nA = g.nA, nX = g.nX;
    std::atomic<int> next{0}, done{0};
    std::atomic<bool> cancel{false};
    auto work = [&](bool main) {
        for (;;) {
            if (cancel) return;
            const int k = next++;
            if (k >= nA) return;
            const double ang = 360.0 * k / nA * kPi / 180.0, c = std::cos(ang), s = std::sin(ang);
            auto rot = [&](const QVector3D &v) {
                const double y = v.y() - aY, z = v.z() - aZ;
                return QVector3D(v.x(), float(aY + c * y - s * z), float(aZ + s * y + c * z));
            };
            Mesh strip;
            strip.surface = mesh.surface;
            strip.surfaceXf = rotaryMatrix(360.0 * k / nA, aY, aZ) * mesh.surfaceXf;
            strip.triangles.reserve(cand.size() / 8 + 16);
            for (int ti : cand) {
                const Triangle &t = mesh.triangles[size_t(ti)];
                Triangle q = t;
                for (int j = 0; j < 3; ++j) q.v[j] = rot(t.v[j]);
                const float mny = std::min({q.v[0].y(), q.v[1].y(), q.v[2].y()}), mxy = std::max({q.v[0].y(), q.v[1].y(), q.v[2].y()});
                if (mxy < aY - halfW || mny > aY + halfW) continue;
                if (std::max({q.v[0].z(), q.v[1].z(), q.v[2].z()}) < aZ) continue;  // eksenin altı: üstten görünmez
                q.normal = QVector3D::crossProduct(q.v[1] - q.v[0], q.v[2] - q.v[0]).normalized();
                strip.triangles.push_back(q);
            }
            if (!strip.triangles.empty() && exactBall) {
                // Küre uç: üçgenlere kesin değme; üçgenler X'e göre kovalara
                const double Rb = tool.diameter / 2.0 + std::max(0.0, allowance);
                const double bw = std::max(2 * Rb, 1.0);
                const int nb = std::max(1, int(std::ceil((xb - xa) / bw)));
                std::vector<std::vector<int>> bins(static_cast<size_t>(nb));
                for (size_t q = 0; q < strip.triangles.size(); ++q) {
                    const Triangle &tq = strip.triangles[q];
                    const double mn = std::min({tq.v[0].x(), tq.v[1].x(), tq.v[2].x()}), mx = std::max({tq.v[0].x(), tq.v[1].x(), tq.v[2].x()});
                    const int b0 = std::clamp(int(std::floor((mn - xa) / bw)), 0, nb - 1), b1 = std::clamp(int(std::floor((mx - xa) / bw)), 0, nb - 1);
                    for (int b = b0; b <= b1; ++b) bins[size_t(b)].push_back(int(q));
                }
                // kova içinde en yüksek üçgen önce: değme bulununca alttakiler hemen elenir
                std::vector<float> topZ(strip.triangles.size());
                for (size_t q = 0; q < strip.triangles.size(); ++q)
                    topZ[q] = std::max({strip.triangles[q].v[0].z(), strip.triangles[q].v[1].z(), strip.triangles[q].v[2].z()});
                for (auto &bn : bins) std::sort(bn.begin(), bn.end(), [&](int a, int b) { return topZ[size_t(a)] > topZ[size_t(b)]; });
                for (int i = 0; i < nX; ++i) {
                    const double x = g.xAt(i);
                    double cz = -1e30;
                    const int b0 = std::clamp(int(std::floor((x - Rb - xa) / bw)), 0, nb - 1), b1 = std::clamp(int(std::floor((x + Rb - xa) / bw)), 0, nb - 1);
                    for (int b = b0; b <= b1; ++b)
                        for (int q : bins[size_t(b)]) {
                            if (topZ[size_t(q)] + Rb <= cz) break;  // sıralı: kalanlar daha alçak
                            const Triangle &tq = strip.triangles[size_t(q)];
                            // kutu sınırı: üçgenin XY kutusuna en yakın uzaklıktan en yüksek olası merkez
                            const double bx = std::max({0.0, double(std::min({tq.v[0].x(), tq.v[1].x(), tq.v[2].x()})) - x, x - double(std::max({tq.v[0].x(), tq.v[1].x(), tq.v[2].x()}))});
                            const double by = std::max({0.0, double(std::min({tq.v[0].y(), tq.v[1].y(), tq.v[2].y()})) - aY, aY - double(std::max({tq.v[0].y(), tq.v[1].y(), tq.v[2].y()}))});
                            const double dm2 = bx * bx + by * by;
                            if (dm2 > Rb * Rb || topZ[size_t(q)] + std::sqrt(Rb * Rb - dm2) <= cz) continue;
                            cz = std::max(cz, ballDropTri(tq, x, aY, Rb, 0));
                        }
                    const double z = cz - tool.diameter / 2.0;  // uç: merkez - takım yarıçapı (pay merkez yüksekliğinde)
                    g.at(k, i) = cz < -1e29 || z < aZ - 0.5 ? -1.f : float(std::max(0.0, z - aZ));
                }
            } else if (!strip.triangles.empty()) {
                // Izgara hizası: Y = eksen tam bir hücre merkezine düşsün (sırt / köşe tepeleri eksik okunmaz)
                float mnY = 1e30f;
                for (const Triangle &q : strip.triangles) mnY = std::min({mnY, q.v[0].y(), q.v[1].y(), q.v[2].y()});
                const double kY = std::ceil((aY - mnY) / res + 1e-9);
                Triangle pin;
                pin.v[0] = pin.v[1] = pin.v[2] = QVector3D(float(x0), float(aY - kY * res), float(aZ - 2));
                strip.triangles.push_back(pin);
                const double margin = std::ceil((tr + 2 * res + 1) / res) * res;
                const HeightMap hm = HeightMap::fromMesh(strip, res, margin, aZ - 1);
                for (int i = 0; i < nX; ++i) {
                    const double z = clAtPoint(hm, tool, allowance, g.xAt(i), aY);
                    g.at(k, i) = z < aZ - 0.5 ? -1.f : float(std::max(0.0, z - aZ));
                }
            } else
                for (int i = 0; i < nX; ++i) g.at(k, i) = -1.f;
            ++done;
            if (main && progress && !progress(0.85 * done / nA)) cancel = true;
        }
    };
    const int threads = std::max(1, std::min<int>(int(std::thread::hardware_concurrency()), nA));
    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) pool.emplace_back(work, false);
    work(true);
    for (auto &t : pool) t.join();
    if (cancel) return false;
    // Model olmayan hücreler: o X'teki en yüksek değer (yoksa genel en yüksek)
    float gmax = 0;
    for (float v : g.r) gmax = std::max(gmax, v);
    for (int i = 0; i < nX; ++i) {
        float m = -1;
        for (int k = 0; k < nA; ++k) m = std::max(m, g.at(k, i));
        if (m < 0) m = gmax;
        for (int k = 0; k < nA; ++k)
            if (g.at(k, i) < 0) g.at(k, i) = m;
    }
    return true;
}

// Döner yolda gereksiz ara noktaları at: (X, yarıçap, yay boyu) uzayında aynı doğrudaysa
void simplifyRotary(std::vector<Move> &mv, double aY, double aZ, double tol) {
    if (mv.size() < 3 || tol <= 0) return;
    auto key = [&](const Move &m) {
        const double r = std::hypot(m.p.y() - aY, m.p.z() - aZ);
        return std::array<double, 3>{double(m.p.x()), r, double(m.a)};
    };
    std::vector<Move> out;
    out.reserve(mv.size());
    out.push_back(mv[0]);
    size_t anchor = 0;
    for (size_t i = 1; i + 1 < mv.size(); ++i) {
        const Move &nx = mv[i + 1];
        if (mv[i].type != Move::Feed || nx.type != Move::Feed || mv[anchor].type == Move::Rapid) {
            out.push_back(mv[i]);
            anchor = i;
            continue;
        }
        // anchor..i+1 doğrusu, aradaki tüm noktaları tol içinde tutuyor mu
        const auto A = key(mv[anchor]), B = key(nx);
        const double R = std::max(1.0, std::max(A[1], B[1]));
        bool okLine = true;
        for (size_t j = anchor + 1; j <= i && okLine; ++j) {
            const auto P = key(mv[j]);
            // (x, yay, yarıçap) uzayında doğruya dik uzaklık: dik duvarda da gerçek sapmayı verir
            const double k = R * kPi / 180, dx = B[0] - A[0], ds = (B[2] - A[2]) * k, dr = B[1] - A[1];
            const double L2 = dx * dx + ds * ds + dr * dr;
            const double t = L2 > 1e-12 ? std::clamp(((P[0] - A[0]) * dx + (P[2] - A[2]) * k * ds + (P[1] - A[1]) * dr) / L2, 0.0, 1.0) : 0.5;
            const double ex = A[0] + dx * t - P[0], er = A[1] + dr * t - P[1], ea = A[2] * k + ds * t - P[2] * k;
            okLine = std::sqrt(ex * ex + er * er + ea * ea) <= tol;
        }
        // açı adımı çok büyümesin (kontrol düz çizgi sanır, yay değil): en fazla 5°
        if (okLine && std::abs(B[2] - A[2]) <= 5.0) continue;
        out.push_back(mv[i]);
        anchor = i;
    }
    out.push_back(mv.back());
    mv = std::move(out);
}

bool rotaryCommon(Operation &op, const MachiningContext &ctx, const Tool *&tool, double &x0, double &x1) {
    op.path = Toolpath{};
    op.warnings.clear();
    tool = findTool(ctx, op.p.toolNumber);
    if (!ctx.aAxis) {
        op.warnings << QStringLiteral("Ayar panelinde 4. eksen döner tabla kapalı.");
        op.dirty = true;
        return false;
    }
    if (!tool) {
        op.warnings << QStringLiteral("Takım bulunamadı: T%1").arg(op.p.toolNumber);
        op.dirty = true;
        return false;
    }
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Döner işleme için 3D model gerekli.");
        op.dirty = true;
        return false;
    }
    x0 = ctx.model.min.x();
    x1 = ctx.model.max.x();
    if (std::abs(op.p.rotX1 - op.p.rotX0) > 1e-6) x0 = std::min(op.p.rotX0, op.p.rotX1), x1 = std::max(op.p.rotX0, op.p.rotX1);
    if (x1 - x0 < 1e-3) {
        op.warnings << QStringLiteral("X aralığı boş.");
        op.dirty = true;
        return false;
    }
    return true;
}

Move rotMove(const MachiningContext &ctx, double x, double r, double a, Move::Type t) {
    Move m;
    m.type = t;
    m.p = QVector3D(float(x), float(ctx.aY), float(ctx.aZ + r));
    m.a = a;
    return m;
}

// Kütüğün A açısında, takımın altındaki (Y = eksen) üst yüzeyinin eksenden uzaklığı
double stockRadiusAt(const MachiningContext &ctx, double stockDia, double aDeg) {
    if (stockDia > 1e-6) return stockDia / 2.0;
    const Bounds &b = ctx.stock;
    // Kütük kutusunun YZ kesiti A kadar döner; Y = eksen düşey çizgisiyle kesişimin en üstü
    const double ang = aDeg * kPi / 180.0, c = std::cos(ang), s = std::sin(ang);
    const double ys[4] = {b.min.y(), b.max.y(), b.max.y(), b.min.y()}, zs[4] = {b.min.z(), b.min.z(), b.max.z(), b.max.z()};
    double py[4], pz[4];
    for (int k = 0; k < 4; ++k) {
        const double y = ys[k] - ctx.aY, z = zs[k] - ctx.aZ;
        py[k] = c * y - s * z;
        pz[k] = s * y + c * z;
    }
    double best = 0;
    for (int k = 0; k < 4; ++k) {
        const int j = (k + 1) % 4;
        if ((py[k] <= 0 && py[j] >= 0) || (py[k] >= 0 && py[j] <= 0)) {
            const double d = py[j] - py[k];
            const double z = std::abs(d) < 1e-12 ? std::max(pz[k], pz[j]) : pz[k] + (pz[j] - pz[k]) * (-py[k] / d);
            best = std::max(best, z);
        }
    }
    return best;
}
}  // namespace

// Döner işlemde A aralığı: başlangıç ve açıklık (derece). Aralık yoksa 0 / 360
static void rotaryRange(const OpParams &p, double &a0, double &span, bool &limited) {
    a0 = 0;
    span = 360;
    limited = false;
    if (std::abs(p.rotA1 - p.rotA0) < 1e-6) return;
    double sp = std::fmod(p.rotA1 - p.rotA0, 360.0);
    if (sp <= 0) sp += 360.0;
    if (sp >= 359.999) return;
    a0 = p.rotA0;
    span = sp;
    limited = true;
}

// Sürekli 4. eksen (A) döner bitirme: takım A ekseninin üstünde (Y = eksen), parça dönerken yüzeyi izler.
// Helis: X her turda yan paso kadar ilerler, A kesintisiz artar. Zikzak: her A adımında X boyunca bir paso.
static bool computeRotaryFinish(Operation &op, const MachiningContext &ctx) {
    const Tool *tool = nullptr;
    double x0 = 0, x1 = 0;
    if (!rotaryCommon(op, ctx, tool, x0, x1)) return false;
    if (tool->type != ToolType::BallEndMill && tool->type != ToolType::BullNose)
        op.warnings << QStringLiteral("Döner bitirmede küre uçlu ya da köşe radyuslu takım önerilir.");
    const double res = std::clamp(op.p.resolution, 0.05, 1.0);
    // Değme ızgarasız, her noktada kesin çözülür; yalnız desteklenmeyen takımlarda (konik, V uç...) ızgara kullanılır
    std::unique_ptr<RotaryContact> exact;
    RotGrid g;
    if (RotaryContact::supports(*tool, op.p.allowance)) {
        exact = std::make_unique<RotaryContact>(*ctx.mesh, *tool, op.p.allowance, ctx.aY, ctx.aZ, x0, x1);
    } else if (!buildRotGrid(g, *ctx.mesh, *tool, op.p.allowance, ctx.aY, ctx.aZ, x0, x1, res, op.p.rotStepA, ctx.progress)) {
        op.warnings << QStringLiteral("İptal edildi.");
        op.dirty = true;
        return false;
    }
    const auto surf = [&](double a, double x) { return exact ? exact->at(a, x) : g.sample(a, x); };
    const double rMax = exact ? exact->rMax() : g.rMax();
    const double stepX = std::max(0.01, tool->diameter * std::clamp(op.p.stepOverPct, 1.0, 100.0) / 100.0);
    double stockR = 0;
    for (int k = 0; k < 36; ++k) stockR = std::max(stockR, stockRadiusAt(ctx, op.p.rotStockDia, k * 10.0));
    const double safeR = std::max(rMax, stockR) + std::max(2.0, op.p.safeZ);
    double aBeg = 0, aSpan = 360;
    bool limited = false;
    rotaryRange(op.p, aBeg, aSpan, limited);
    // Yolun köşeleri (X, A); araları yüzey boyunca izlenir
    std::vector<RotaryKnot> way{{x0, aBeg, 0}};
    const double stepDeg = std::clamp(stepX / std::max(1.0, rMax) * 180.0 / kPi, 0.005, 90.0);
    if (limited || op.p.rotStyle != 0) {
        // Zikzak: her A adımında X boyunca bir paso; A adımı en dış yarıçapta yan paso kadar yay. Pasolar arası A,
        // yüzeyde kalarak döner (kalkmadan). A aralığında iki uç dahil
        const int n = std::max(1, int(std::ceil(aSpan / stepDeg - 1e-9)));
        for (int k = 0; k < (limited ? n + 1 : n); ++k) {
            const double a = aBeg + aSpan * k / n;
            if (k > 0) way.push_back({way.back().x, a, 0});
            way.push_back({k % 2 == 0 ? x1 : x0, a, 0});
        }
    } else {
        // Helis. Kontrol A'yı 99999,999'a kadar yazar: 250 turdan uzun helis bantlara bölünür, her bantta A ters döner
        const double turns = (x1 - x0) / stepX;
        const int bands = std::max(1, int(std::ceil(turns / 250.0)));
        double a = 0;
        int dir = 1;
        for (int b = 0; b < bands; ++b) {
            a += dir * turns / bands * 360.0;
            way.push_back({x0 + (x1 - x0) * (b + 1) / bands, a, 0});
            if (b + 1 < bands) dir = -dir;
        }
        way.push_back({x1, a + dir * 360.0, 0});  // son kenarda tam bir tur
        if (bands > 1) op.warnings << QStringLiteral("Helis %1 tur: A değeri kontrolün sınırını (99999) geçmesin diye yol %2 banda bölündü, her bantta A ters yöne döner.").arg(turns, 0, 'f', 0).arg(bands);
    }
    // Yüzeyden sapma (izleme + sadeleştirme): ince 0,001 + 0,001, normal 0,001 + 0,002, hızlı 0,003 + 0,004 mm
    const double tol = op.p.resolution <= 0.21 ? 0.001 : 0.003, tolMerge = op.p.resolution <= 0.11 ? 0.001 : op.p.resolution <= 0.21 ? 0.002 : 0.004;
    const double step0 = exact ? std::clamp(tool->diameter / 8.0, 0.05, 0.25) : res;
    const std::vector<RotaryKnot> line = followRotary(way, surf, std::max(1.0, rMax), step0, tol, [&](double f) { return !ctx.progress || ctx.progress((exact ? 0.0 : 0.85) + (exact ? 0.95 : 0.1) * f); });
    if (line.empty()) {
        op.warnings << QStringLiteral("İptal edildi.");
        op.dirty = true;
        return false;
    }
    std::vector<Move> &mv = op.path.moves;
    mv.reserve(line.size() + 8);
    mv.push_back(rotMove(ctx, x0, safeR, aBeg, Move::Rapid));
    // Önceki kaba bilinmez: hızlı iniş kütük üstünde durur, gerisi dalma ilerlemesiyle
    const double r0 = line.front().r;
    mv.push_back(rotMove(ctx, x0, std::min(safeR, std::max(r0 + 2.0, stockRadiusAt(ctx, op.p.rotStockDia, aBeg) + 1.0)), aBeg, Move::Rapid));
    mv.push_back(rotMove(ctx, x0, r0, aBeg, Move::Plunge));
    for (size_t k = 1; k < line.size(); ++k) mv.push_back(rotMove(ctx, line[k].x, line[k].r, line[k].a, Move::Feed));
    // Kalkış: X sınırında işlenmemiş kütük olabilir, kütükten çıkana kadar ilerlemeyle
    const Move last = mv.back();
    const double rLast = std::hypot(last.p.y() - ctx.aY, last.p.z() - ctx.aZ);
    if (stockR + 1.0 > rLast && stockR + 1.0 < safeR) mv.push_back(rotMove(ctx, last.p.x(), stockR + 1.0, last.a, Move::Feed));
    mv.push_back(rotMove(ctx, last.p.x(), safeR, last.a, Move::Rapid));
    simplifyRotary(mv, ctx.aY, ctx.aZ, tolMerge);
    op.path.aY = float(ctx.aY);
    op.path.aZ = float(ctx.aZ);
    op.path.notes.prepend(limited ? QStringLiteral("4. eksen doner bitirme A%1-A%2 (zikzak)").arg(aBeg, 0, 'f', 1).arg(aBeg + aSpan, 0, 'f', 1)
                                  : QStringLiteral("4. eksen surekli doner bitirme (%1)").arg(op.p.rotStyle == 0 ? QStringLiteral("helis") : QStringLiteral("zikzak")));
    op.dirty = false;
    if (ctx.progress) ctx.progress(1.0);
    return true;
}

// 4. eksen döner kaba: kütükten forma yarıçap katmanları. Her katmanda A adımlarında X boyunca zikzak paso;
// yalnız malzeme kalan X aralığı kesilir, pasolar arası A dönüşü kalan malzemenin üstünden yapılır.
static bool computeRotaryRough(Operation &op, const MachiningContext &ctx) {
    const Tool *tool = nullptr;
    double x0 = 0, x1 = 0;
    if (!rotaryCommon(op, ctx, tool, x0, x1)) return false;
    if (op.p.rotRough == 1) {  // forma göre: bölge bölge, kenara paralel halkalar
        rotpocket::Input in;
        in.x0 = x0;
        in.x1 = x1;
        rotaryRange(op.p, in.aBeg, in.aSpan, in.limited);
        in.stockR = [&](double a) { return stockRadiusAt(ctx, op.p.rotStockDia, a); };
        const bool ok = rotpocket::compute(op, ctx, *tool, in);
        if (ok && ctx.progress) ctx.progress(1.0);
        return ok;
    }
    const double res = std::clamp(op.p.resolution, 0.1, 2.0);
    // Kalan malzeme ızgarada izlenir; takımın gideceği yol ise kesin değmeden okunur (ızgara basamağı yola geçmez)
    std::unique_ptr<RotaryContact> exact;
    if (RotaryContact::supports(*tool, op.p.allowance)) exact = std::make_unique<RotaryContact>(*ctx.mesh, *tool, op.p.allowance, ctx.aY, ctx.aZ, x0, x1);
    RotGrid g;
    bool gridOk = true;
    if (exact) {
        g.x0 = x0, g.x1 = x1;
        g.nX = std::max(2, int(std::ceil((x1 - x0) / res)) + 1);
        g.nA = std::max(8, int(std::ceil(360.0 / std::clamp(op.p.rotStepA, 0.2, 30.0))));
        g.r.assign(size_t(g.nA) * size_t(g.nX), 0.f);
        const int chunk = 8;
        for (int k = 0; gridOk && k < g.nA; k += chunk * 4) {
            parallelFor(std::min(chunk * 4, g.nA - k), [&](int d) {
                for (int i = 0; i < g.nX; ++i) g.at(k + d, i) = float(exact->at(g.aAt(k + d), g.xAt(i)));
            });
            gridOk = !ctx.progress || ctx.progress(0.85 * k / g.nA);
        }
    } else {
        gridOk = buildRotGrid(g, *ctx.mesh, *tool, op.p.allowance, ctx.aY, ctx.aZ, x0, x1, res, op.p.rotStepA, ctx.progress);
    }
    if (!gridOk) {
        op.warnings << QStringLiteral("İptal edildi.");
        op.dirty = true;
        return false;
    }
    const int nA = g.nA, nX = g.nX;
    // Kalan malzeme (eksenden yarıçap), başta kütük
    std::vector<float> rem(g.r.size());
    double stockR = 0;
    for (int k = 0; k < nA; ++k) {
        const double sr = stockRadiusAt(ctx, op.p.rotStockDia, g.aAt(k));
        stockR = std::max(stockR, sr);
        for (int i = 0; i < nX; ++i) rem[size_t(k) * nX + i] = float(sr);
    }
    const double rMin = *std::min_element(g.r.begin(), g.r.end());
    if (stockR <= rMin + 1e-3) {
        op.warnings << QStringLiteral("Kütük modelden büyük değil: kaldırılacak malzeme yok.");
        op.dirty = false;
        return true;
    }
    const double lineTol = res <= 0.51 ? 0.003 : 0.006;  // yolun yüzeyden sapması (mm)
    const double stepDown = std::max(0.1, op.p.stepDown);
    const double stepX = std::max(0.2, tool->diameter * std::clamp(op.p.stepOverPct, 5.0, 95.0) / 100.0);
    const double clear = std::max(1.0, op.p.approachDist);
    const double safeR = stockR + std::max(2.0, op.p.safeZ);
    const int nLayers = std::max(1, int(std::ceil((stockR - rMin) / stepDown - 1e-6)));
    double aBeg = 0, aSpan = 360;
    bool limited = false;
    rotaryRange(op.p, aBeg, aSpan, limited);
    std::vector<Move> &mv = op.path.moves;
    mv.push_back(rotMove(ctx, x0, safeR, 0, Move::Rapid));
    double curA = 0, curX = x0;
    bool atSafe = true;
    auto remAt = [&](int k, int i) -> float & { return rem[size_t(((k % nA) + nA) % nA) * nX + i]; };
    // Takım A açısında, X aralığı [xa, xb] boyunca dik inerken ilk değeceği malzeme yüksekliği (eksenden):
    // δ açı uzaklığındaki ışında kalan malzeme rem, takım genişliğindeyse (rem·sin δ <= R) yüksekliği rem·cos δ
    const double toolR = tool->diameter / 2.0;
    auto clearAt = [&](double aDeg, double xa, double xb) {
        double u = std::fmod(aDeg, 360.0);
        if (u < 0) u += 360.0;
        const int kc = int(std::lround(u / 360.0 * nA)) % nA;
        const int ia = std::max(0, int(std::floor((xa - toolR - x0) / ((x1 - x0) / (nX - 1))))),
                  ib = std::min(nX - 1, int(std::ceil((xb + toolR - x0) / ((x1 - x0) / (nX - 1)))));
        double h = 0;
        // Takım X aralığının dışına taşıyorsa orada işlenmemiş kütük var
        const bool outside = xa - toolR < x0 - 1e-6 || xb + toolR > x1 + 1e-6;
        for (int d = -nA / 4; d <= nA / 4; ++d) {
            const double dl = std::abs(d) * 2 * kPi / nA, sd = std::sin(dl), cd = std::cos(dl);
            if (outside) {
                const double r = stockRadiusAt(ctx, op.p.rotStockDia, u + d * 360.0 / nA);
                if (r * sd <= toolR + 0.5) h = std::max(h, r * cd);
            }
            for (int i = ia; i <= ib; ++i) {
                const double r = remAt(kc + d, i);
                if (r * sd <= toolR + 0.5) h = std::max(h, r * cd);
            }
        }
        return h;
    };
    for (int L = 1; L <= nLayers; ++L) {
        const double rL = std::max(rMin, stockR - L * stepDown);
        // Bu katmanda A adımı: yan paso katman yarıçapındaki yay kadar
        const double stepDeg = std::clamp(stepX / std::max(1.0, rL + stepDown) * 180.0 / kPi, 360.0 / nA, 60.0);
        const int nPass = limited ? std::max(1, int(std::ceil(aSpan / stepDeg))) : std::max(4, int(std::ceil(360.0 / stepDeg)));
        bool fwd = true;
        for (int pIdx = 0; pIdx < nPass + (limited ? 1 : 0); ++pIdx) {
            // Katmanlar arasında başlangıç açısı kayar: aynı yerden sürekli dalınmaz. A aralığında uçlar dahil.
            const double aRaw = limited ? aBeg + aSpan * pIdx / nPass : curA + 360.0 * pIdx / nPass;
            const int k = int(std::lround(std::fmod(std::fmod(aRaw, 360.0) + 360.0, 360.0) / 360.0 * nA)) % nA;
            // açı ızgaraya oturtulur: form değeri o açıda kesin hesaplanmış
            const double a = aRaw - std::fmod(std::fmod(aRaw, 360.0) + 360.0, 360.0) + 360.0 * k / nA;
            // Bu açıda hedef = max(katman, form); kesilecek X aralığı: kalan > hedef. Takım genişliğince komşu açılar da
            const int kw = std::max(0, int(std::ceil(std::asin(std::min(1.0, tool->diameter / 2.0 / std::max(1.0, rL))) * 180.0 / kPi / (360.0 / nA))));
            int iFirst = -1, iLast = -1;
            std::vector<double> tgt(static_cast<size_t>(nX), 0.0);
            for (int i = 0; i < nX; ++i) {
                // ızgara değeri takımın Y genişliğini zaten içerir (o açıda takım altındaki tüm yüzey)
                const double t = std::max(rL, double(g.at(k, i)));
                tgt[size_t(i)] = t;
                if (remAt(k, i) > t + 0.01) {
                    if (iFirst < 0) iFirst = i;
                    iLast = i;
                }
            }
            if (iFirst < 0) continue;
            // Takım yarıçapı kadar uzat (kenarda temiz giriş / çıkış)
            const int ext = int(std::ceil(tool->diameter / 2.0 / ((x1 - x0) / (nX - 1))));
            iFirst = std::max(0, iFirst - ext);
            iLast = std::min(nX - 1, iLast + ext);
            const int iS = fwd ? iFirst : iLast, iE = fwd ? iLast : iFirst, di = fwd ? 1 : -1;
            // Bağlantı: önceki konumdan bu açıya, aradaki açılarda takımın altındaki en yüksek malzemenin üstünden
            double linkR = 0;
            {
                const double aFrom = atSafe ? a : std::min(a, double(mv.back().a)), aTo = atSafe ? a : std::max(a, double(mv.back().a));
                const double xa = std::min(curX, g.xAt(iS)), xb = std::max(curX, g.xAt(iS));
                for (double aa = aFrom; aa <= aTo + 1e-9; aa += 360.0 / nA) linkR = std::max(linkR, clearAt(aa, xa, xb));
                linkR = std::max(linkR, clearAt(aTo, xa, xb));
            }
            linkR = std::min(safeR, linkR + clear);
            const double xS = g.xAt(iS);
            if (atSafe) {
                mv.push_back(rotMove(ctx, xS, safeR, a, Move::Rapid));
            } else {
                const Move prev = mv.back();
                if (prev.p.z() - ctx.aZ < linkR - 1e-4) mv.push_back(rotMove(ctx, curX, linkR, prev.a, Move::Rapid));
                mv.push_back(rotMove(ctx, xS, std::max(linkR, double(mv.back().p.z()) - ctx.aZ), a, Move::Rapid));
            }
            mv.push_back(rotMove(ctx, xS, std::min(std::max(linkR, std::max(tgt[size_t(iS)], clearAt(a, xS, xS)) + clear), safeR), a, Move::Rapid));
            mv.push_back(rotMove(ctx, xS, tgt[size_t(iS)], a, Move::Plunge));
            if (exact) {
                const auto line = followRotary({{xS, a, 0}, {g.xAt(iE), a, 0}}, [&](double aa, double x) { return std::max(rL, exact->at(aa, x)); }, std::max(1.0, rL),
                                               std::min(res, 0.25), lineTol, {});
                for (const RotaryKnot &q : line) mv.push_back(rotMove(ctx, q.x, q.r, a, Move::Feed));
            } else {
                for (int i = iS;; i += di) {
                    mv.push_back(rotMove(ctx, g.xAt(i), tgt[size_t(i)], a, Move::Feed));
                    if (i == iE) break;
                }
            }
            // Kalan malzemeyi güncelle: takımın kapladığı açılar
            for (int d = -kw; d <= kw; ++d) {
                // düz taban t yüksekliğinde: d açı uzaklığındaki ışın tabana t / cos(açı)'da değer (t·tan(açı) <= R ise)
                const double dl = std::abs(d) * 360.0 / nA * kPi / 180.0, cd = std::cos(dl), td = std::tan(dl);
                for (int i = std::min(iS, iE); i <= std::max(iS, iE); ++i) {
                    if (tgt[size_t(i)] * td > tool->diameter / 2.0 - 1e-6) continue;
                    float &r = remAt(k + d, i);
                    r = std::min(r, float(tgt[size_t(i)] / std::max(0.2, cd)));
                }
            }
            curX = g.xAt(iE);
            // kalkma: kesim sonunda takımın altındaki malzemenin üstüne
            const double up = clearAt(a, curX, curX);
            mv.push_back(rotMove(ctx, curX, std::min(safeR, std::max(up, tgt[size_t(iE)]) + clear), a, Move::Rapid));
            atSafe = false;
            fwd = !fwd;
        }
        curA += 360.0 / nPass * 0.5;
        if (ctx.progress && !ctx.progress(0.85 + 0.15 * L / nLayers)) {
            op.warnings << QStringLiteral("İptal edildi.");
            op.dirty = true;
            return false;
        }
    }
    const Move last = mv.back();
    mv.push_back(rotMove(ctx, last.p.x(), safeR, last.a, Move::Rapid));
    simplifyRotary(mv, ctx.aY, ctx.aZ, exact ? lineTol : std::max(0.005, std::min(0.02, res * 0.05)));
    op.path.aY = float(ctx.aY);
    op.path.aZ = float(ctx.aZ);
    op.path.notes.prepend(QStringLiteral("4. eksen doner kaba: %1 katman, paso %2").arg(nLayers).arg(stepDown, 0, 'f', 2));
    op.dirty = false;
    return true;
}

std::vector<Feature> indexedFaceFeatures(const Mesh &mesh, double aDeg, double aY, double aZ) {
    Mesh m = mesh;
    m.transform(rotaryMatrix(aDeg, aY, aZ));
    std::vector<Feature> all = recognizeFeatures(m);
    std::vector<Feature> out = filterFeatures(all, FeatureSearchOptions{});
    // Silindirik gövdedeki delikler sona eklenir (eski projelerdeki sıra değişmez)
    for (const Feature &b : verticalBores(m))
        if (std::none_of(out.begin(), out.end(), [&](const Feature &f) {
                return f.diameter > 0 && std::hypot(f.center.x() - b.center.x(), f.center.y() - b.center.y()) < 0.1 && b.topZ < f.topZ + 0.1 && b.bottomZ > f.bottomZ - 0.1;
            }))
            out.push_back(b);
    return out;
}

static bool computePath(Operation &op, const MachiningContext &ctx) {
    if (op.type == OpType::RotaryFinish) return computeRotaryFinish(op, ctx);
    if (op.type == OpType::RotaryRough) return computeRotaryRough(op, ctx);
    if (op.type == OpType::Undercut) return computeUndercut(op, ctx);
    const int mode = ctx.aAxis ? op.p.axis4Mode : 0;
    if (op.p.axis4Mode != 0 && !ctx.aAxis) {
        const bool ok = computeOperation3(op, ctx);
        op.warnings << QStringLiteral("4. eksen ayarı var ama Ayar panelinde döner tabla açık değil: 3 eksen hesaplandı.");
        return ok;
    }
    if (mode == 1) {
        // Endeksli: parça A kadar döndürülmüş gibi hesaplanır; yol makine koordinatındadır
        const double A = op.p.indexA;
        const QMatrix4x4 R = rotaryMatrix(A, ctx.aY, ctx.aZ);
        Mesh rotated;
        MachiningContext c = ctx;
        if (ctx.mesh && !ctx.mesh->empty()) {
            rotated = *ctx.mesh;
            rotated.transform(R);
            rotated.exactContact = true;  // ızgara basamağı (tırtır) olmasın
            c.mesh = &rotated;
            c.model = rotated.bounds();
        } else {
            c.model = mapBounds(ctx.model, R);
        }
        c.stock = mapBounds(ctx.stock, R);
        c.stockCyl = false;
        c.features = nullptr;  // A0'daki unsurlar bu yüzde geçersiz
        Operation work = op;
        work.p.features.clear();
        std::vector<Feature> faceFeats;
        if (op.p.featAtA && !op.p.features.empty() && !rotated.empty()) {
            // Unsurlar bu A yüzünde yeniden bulunur (aynı model + açı = aynı sıra)
            faceFeats = indexedFaceFeatures(*ctx.mesh, A, ctx.aY, ctx.aZ);
            c.features = &faceFeats;
            for (int fi : op.p.features)
                if (fi >= 0 && fi < int(faceFeats.size())) work.p.features.push_back(fi);
            if (work.p.features.empty()) {  // boş liste tüm yüzü işlerdi
                op.warnings = QStringList{QStringLiteral("Seçili unsurlar bu yüzde artık yok; işlemi düzenleyip unsur seçin.")};
                op.path = Toolpath();
                return false;
            }
        }
        // Mutlak Z ayarları (üst / alt Z) A0'daki kütüğe göredir: döndürülmüş kütüğe kaydırılır
        const double dz = double(c.stock.max.z()) - double(ctx.stock.max.z());
        work.p.topZ += dz;
        work.p.bottomZ += dz;
        const bool ok = computeOperation3(work, c);
        op.path = std::move(work.path);
        op.warnings = work.warnings;
        op.dirty = work.dirty;
        for (Move &m : op.path.moves) m.a = A;
        if (!op.path.cycles.empty() || !op.path.moves.empty()) op.path.notes.prepend(QStringLiteral("4. eksen endeksli A%1").arg(A, 0, 'f', 3));
        if (!op.p.features.empty() && !op.p.featAtA) op.warnings << QStringLiteral("Endeksli işlemde A0 unsurları kullanılmaz (tüm yüzey). Çok Yüzlü > unsur bul ile o yüzün unsurlarını seçin.");
        return ok;
    }
    if (mode == 3) return computeRotaryFinish(op, ctx);
    const bool ok = computeOperation3(op, ctx);
    op.path.aY = float(ctx.aY);
    op.path.aZ = float(ctx.aZ);
    if (!ok || mode != 2) return ok;
    // Silindire sarma: düz hesaplanan yolda Y çevreye sarılır, Z yüzeyden derinlik olur
    if (!op.path.cycles.empty()) {
        op.warnings << QStringLiteral("Silindire sarma delik çevrimlerinde yapılmaz.");
        return false;
    }
    double R = op.p.wrapDia > 1e-6 ? op.p.wrapDia / 2.0 : 0.0;
    if (R <= 0) {
        // Otomatik: kütüğün A eksenine en uzak üst noktası
        R = std::max(1.0, double(ctx.stock.max.z()) - ctx.aZ);
    }
    const double topZ = ctx.stock.max.z();   // düz hesapta yüzey = kütük üstü
    const double step = 0.5;                 // çevrede en fazla aralık (mm)
    std::vector<Move> out;
    out.reserve(op.path.moves.size() * 2);
    auto wrapPt = [&](const QVector3D &q, Move proto) {
        const double depth = topZ - q.z();   // yüzeyden derinlik (negatif = yüzeyin üstü)
        const double r = R - depth;
        proto.p = QVector3D(q.x(), float(ctx.aY), float(ctx.aZ + r));
        proto.a = (q.y() - op.p.wrapY0) / R * 180.0 / 3.14159265358979323846;
        return proto;
    };
    QVector3D prev;
    bool have = false;
    std::vector<size_t> firstOut(op.path.moves.size(), 0);  // hareket i'nin çıktıdaki ilk noktası
    for (size_t i = 0; i < op.path.moves.size(); ++i) {
        const Move &m = op.path.moves[i];
        firstOut[i] = out.size();
        if (have && m.type != Move::Rapid) {
            const double L = std::hypot(m.p.x() - prev.x(), m.p.y() - prev.y());
            const int n = std::max(1, int(std::ceil(L / step)));
            for (int k = 1; k < n; ++k) out.push_back(wrapPt(prev + (m.p - prev) * float(double(k) / n), m));
        }
        out.push_back(wrapPt(m.p, m));
        prev = m.p;
        have = true;
    }
    for (auto &c : op.path.codes) c.first = c.first < firstOut.size() ? firstOut[c.first] : out.size();
    op.path.moves = std::move(out);
    op.path.levelStarts.clear();
    op.path.notes.prepend(QStringLiteral("4. eksen silindire sarma: cap %1").arg(2 * R, 0, 'f', 3));
    return true;
}

bool computeOperation(Operation &op, const MachiningContext &ctx) {
    const bool ok = computePath(op, ctx);
    if (ok) pathedit::reapply(op);
    return ok;
}
