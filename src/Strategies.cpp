#include "Strategies.h"
#include "Parallel.h"

#include "HeightMap.h"
#include "LeadLink.h"
#include "Roughing.h"

#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>
#include <QVector2D>

#include <clipper2/clipper.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <thread>
#include <unordered_set>
#include <unordered_map>
#include <queue>
#include <map>
#include <numeric>

using namespace Clipper2Lib;

namespace {

constexpr double kPi = 3.14159265358979323846;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

struct PB {
    Toolpath &tp;
    double safeZ;
    QVector3D cur;
    bool has = false;
    PB(Toolpath &t, double s) : tp(t), safeZ(s) {}
    void add(Move::Type t, double x, double y, double z) {
        const QVector3D p = QVector3D(float(x), float(y), float(z));
        if (has && (p - cur).lengthSquared() < 1e-10) return;
        tp.moves.push_back({t, p});
        cur = p;
        has = true;
    }
    void rapid(double x, double y, double z) { add(Move::Rapid, x, y, z); }
    void feed(double x, double y, double z) { add(Move::Feed, x, y, z); }
    void plunge(double x, double y, double z) { add(Move::Plunge, x, y, z); }
    void rapidAbove(double x, double y) {
        if (has && cur.z() < safeZ - 1e-6) rapid(cur.x(), cur.y(), safeZ);
        rapid(x, y, safeZ);
    }
    void retract() {
        if (has) rapid(cur.x(), cur.y(), safeZ);
    }
};

double toolUp(const Tool &t, double rho) {
    const double R = t.diameter / 2.0;
    double rc = t.type == ToolType::BallEndMill ? R : std::min(t.cornerRadius, R);
    const double flat = R - rc;
    if (rho <= flat || rc <= 0) return 0;
    const double u = rho - flat;
    return rc - std::sqrt(std::max(0.0, rc * rc - u * u));
}

struct Grid {
    HeightMap hm, cl;
    double res = 0.25, R = 5;
};

// Model + takım için yükseklik ve CL haritaları
bool prepareGrid(Operation &op, const MachiningContext &ctx, const Tool &tool, double minRes, double maxRes, Grid &g, bool wide) {
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Bu strateji için 3D model (STL) gerekli.");
        return false;
    }
    g.R = tool.diameter / 2.0;
    g.res = std::clamp(op.p.resolution, minRes, maxRes);
    double extra = 0;
    if (wide)
        extra = std::max({double(ctx.model.min.x() - ctx.stock.min.x()), double(ctx.model.min.y() - ctx.stock.min.y()),
                          double(ctx.stock.max.x() - ctx.model.max.x()), double(ctx.stock.max.y() - ctx.model.max.y()), 0.0});
    g.hm = HeightMap::fromMesh(*ctx.mesh, g.res, extra + g.R + 2 * g.res + 1, ctx.model.min.z());
    g.cl = computeClMap(g.hm, tool, op.p.allowance);
    return true;
}

// a-b doğrusu boyunca en yüksek CL (iç bağlantılarda güvenli yükseklik için)
double maxClAlong(const Grid &g, QPointF a, QPointF b) {
    const double L = hyp(a, b);
    const int n = std::max(1, static_cast<int>(std::ceil(L / (g.res * 0.5))));
    double m = -1e30;
    for (int k = 0; k <= n; ++k) {
        const QPointF q = a + (b - a) * (double(k) / n);
        m = std::max(m, g.cl.sample(q.x(), q.y()));
    }
    return m;
}

bool pointInRegion(const MachiningContext &ctx, double x, double y) {
    if (!ctx.region) return true;
    int c = 0;
    for (const auto &poly : *ctx.region) {
        const size_t n = poly.size();
        for (size_t i = 0, j = n ? n - 1 : 0; i < n; j = i++) {
            const QPointF a = poly[i], b = poly[j];
            if (((a.y() > y) != (b.y() > y)) && (x < (b.x() - a.x()) * (y - a.y()) / (b.y() - a.y()) + a.x())) c ^= 1;
        }
    }
    return c != 0;
}

// Noktalar arası en çok `maxStep` aralıklı sıklaştırma
std::vector<QPointF> densify(const std::vector<QPointF> &pts, bool closed, double maxStep) {
    std::vector<QPointF> out;
    const size_t n = pts.size();
    if (n == 0) return out;
    const size_t segs = closed ? n : n - 1;
    for (size_t i = 0; i < segs; ++i) {
        const QPointF a = pts[i], b = pts[(i + 1) % n];
        const int k = std::max(1, static_cast<int>(std::ceil(hyp(a, b) / maxStep)));
        for (int t = 0; t < k; ++t) out.push_back(a + (b - a) * (double(t) / k));
    }
    if (!closed) out.push_back(pts.back());
    else out.push_back(pts.front());
    return out;
}

// Eğriyi yüzeye yansıtıp izle: takım ucu CL yüzeyinde kalır (oyma yok)
void traceOnSurface(PB &b, const MachiningContext &ctx, const Grid &g, const Tool &tool, const OpParams &p, const std::vector<QPointF> &xy) {
    if (xy.size() < 2) return;
    std::vector<double> z(xy.size());
    for (size_t k = 0; k < xy.size(); ++k) z[k] = clAtPoint(g.hm, tool, p.allowance, xy[k].x(), xy[k].y());
    const double above = std::max(z.front() + 2.0, double(ctx.stock.max.z()) + 1.0);
    b.rapidAbove(xy.front().x(), xy.front().y());
    b.rapid(xy.front().x(), xy.front().y(), above);
    b.plunge(xy.front().x(), xy.front().y(), z.front());
    for (size_t k = 1; k < xy.size(); ++k) b.feed(xy[k].x(), xy[k].y(), z[k]);
}

PathD toPath(const std::vector<QPointF> &pts) {
    PathD p;
    for (const auto &q : pts) p.emplace_back(q.x(), q.y());
    return p;
}
std::vector<QPointF> fromPath(const PathD &p) {
    std::vector<QPointF> v;
    for (const auto &q : p) v.emplace_back(q.x, q.y);
    return v;
}

// Parçanın XY siluet sınırı (tüm üçgenlerin birleşimi)
PathsD silhouette(const Mesh &m) {
    PathsD all;
    for (const Triangle &t : m.triangles) {
        PathD p{{t.v[0].x(), t.v[0].y()}, {t.v[1].x(), t.v[1].y()}, {t.v[2].x(), t.v[2].y()}};
        if (std::abs(Area(p)) < 1e-9) continue;
        if (Area(p) < 0) std::reverse(p.begin(), p.end());
        all.push_back(std::move(p));
    }
    PathsD u = Union(all, FillRule::NonZero, 4);
    return SimplifyPaths(u, 0.01);
}

// Zhang-Suen inceltme (iskelet): kalın bantları tek hücrelik çizgiye indirir
void thin(std::vector<unsigned char> &m, int nx, int ny) {
    auto at = [&](int i, int j) -> int { return (i < 0 || j < 0 || i >= nx || j >= ny) ? 0 : m[size_t(j) * nx + i]; };
    bool changed = true;
    for (int iter = 0; iter < 60 && changed; ++iter) {
        changed = false;
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<size_t> del;
            for (int j = 1; j < ny - 1; ++j)
                for (int i = 1; i < nx - 1; ++i) {
                    if (!at(i, j)) continue;
                    const int p2 = at(i, j - 1), p3 = at(i + 1, j - 1), p4 = at(i + 1, j), p5 = at(i + 1, j + 1), p6 = at(i, j + 1),
                              p7 = at(i - 1, j + 1), p8 = at(i - 1, j), p9 = at(i - 1, j - 1);
                    const int B = p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9;
                    if (B < 2 || B > 6) continue;
                    const int seq[9] = {p2, p3, p4, p5, p6, p7, p8, p9, p2};
                    int A = 0;
                    for (int k = 0; k < 8; ++k) A += (seq[k] == 0 && seq[k + 1] == 1);
                    if (A != 1) continue;
                    if (pass == 0) {
                        if (p2 * p4 * p6 != 0 || p4 * p6 * p8 != 0) continue;
                    } else {
                        if (p2 * p4 * p8 != 0 || p2 * p6 * p8 != 0) continue;
                    }
                    del.push_back(size_t(j) * nx + i);
                }
            if (!del.empty()) changed = true;
            for (size_t d : del) m[d] = 0;
        }
    }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// Taban finiş: yatay tabanları sabit Z'de, sıralı satırlarla temizler
bool computeFloorFinish(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    Grid g;
    if (!prepareGrid(op, ctx, tool, 0.05, 1.0, g, false)) return false;
    const HeightMap &hm = g.hm, &cl = g.cl;
    const double R = g.R, res = g.res;
    const double tanLim = std::tan(std::clamp(p.slopeLimitDeg, 0.1, 30.0) * kPi / 180.0);
    // Yatay hücre: dört komşuya göre eğim sınırın altında ve takım dibi modele oturuyor (kenar/duvar yok)
    std::map<long, std::vector<std::pair<int, int>>> byLevel;
    for (int j = 1; j < hm.ny - 1; ++j)
        for (int i = 1; i < hm.nx - 1; ++i) {
            const double x = hm.xAt(i), y = hm.yAt(j);
            if (x < ctx.model.min.x() || x > ctx.model.max.x() || y < ctx.model.min.y() || y > ctx.model.max.y()) continue;
            if (!pointInRegion(ctx, x, y)) continue;
            const double z = hm.at(i, j);
            const double d = std::max({std::abs(hm.at(i + 1, j) - z), std::abs(hm.at(i - 1, j) - z), std::abs(hm.at(i, j + 1) - z), std::abs(hm.at(i, j - 1) - z)});
            if (d / res > tanLim) continue;
            if (cl.at(i, j) > z + p.allowance + 0.01) continue;  // tabanda takım duvara/kenara çarpıyor
            if (z <= ctx.model.min.z() + 0.01) continue;         // modelin dışı
            byLevel[std::lround(z / 0.02)].push_back({i, j});
        }
    if (byLevel.empty()) {
        op.warnings << QStringLiteral("Yatay taban bulunamadı (eğim sınırını artırmayı deneyin).");
        return false;
    }
    PB b{op.path, ctx.stock.max.z() + p.safeZ};
    const int rowStep = std::max(1, static_cast<int>(std::lround(tool.diameter * p.stepOverPct / 100.0 / res)));
    int levelIdx = 0;
    for (auto it = byLevel.rbegin(); it != byLevel.rend(); ++it, ++levelIdx) {
        if (ctx.progress && !ctx.progress(double(levelIdx) / byLevel.size())) return false;
        if (it->second.size() * res * res < 0.25 * tool.diameter * tool.diameter) continue;  // çok küçük
        const double zl = it->first * 0.02 + p.allowance;
        std::vector<unsigned char> mask(size_t(hm.nx) * hm.ny, 0);
        for (auto [i, j] : it->second) mask[size_t(j) * hm.nx + i] = 1;
        bool dir = true;
        bool atLevel = false;
        for (int j = 0; j < hm.ny; j += rowStep) {
            std::vector<std::pair<int, int>> runs;
            int i = 0;
            while (i < hm.nx) {
                while (i < hm.nx && !mask[size_t(j) * hm.nx + i]) ++i;
                if (i >= hm.nx) break;
                const int s = i;
                while (i < hm.nx && mask[size_t(j) * hm.nx + i]) ++i;
                runs.push_back({s, i - 1});
            }
            if (!dir) std::reverse(runs.begin(), runs.end());
            for (auto [s, e] : runs) {
                QPointF a(hm.xAt(dir ? s : e), hm.yAt(j)), c(hm.xAt(dir ? e : s), hm.yAt(j));
                const QPointF here(b.cur.x(), b.cur.y());
                if (atLevel && b.has && hyp(here, a) < 2.5 * rowStep * res + R && maxClAlong(g, here, a) <= zl + 0.011) {
                    b.feed(a.x(), a.y(), zl);
                } else {
                    const double hop = b.has && atLevel ? maxClAlong(g, here, a) + 1.0 : 0;
                    if (b.has && atLevel && hop < b.safeZ && hyp(here, a) < 40.0) {
                        b.rapid(here.x(), here.y(), std::max(hop, zl + 1.0));
                        b.rapid(a.x(), a.y(), std::max(hop, zl + 1.0));
                    } else {
                        b.rapidAbove(a.x(), a.y());
                        b.rapid(a.x(), a.y(), std::max(zl + 2.0, double(ctx.stock.max.z()) + 1.0));
                    }
                    b.plunge(a.x(), a.y(), zl);
                }
                b.feed(c.x(), c.y(), zl);
                atLevel = true;
            }
            dir = !dir;
        }
        atLevel = false;
    }
    b.retract();
    if (op.path.empty()) {
        op.warnings << QStringLiteral("Taban finiş için yeterince büyük yatay alan bulunamadı.");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// Taban finish (EdgeCAM penceresi): her yatay taban seviyesinde takım merkezi bölgesi; forma göre / paralel / duvar dibi,
// son paso, ada, duvar ofseti, minimum genişlik, ara taban pasoları, açılı kesim, uzatma / taşma; giriş-çıkış ve
// bağlantılar ortak leadlink katmanıyla.
namespace {

double polyInset(const PathsD &poly) {
    double lo = 0, hi = 1;
    const RectD bb = GetBounds(poly);
    hi = std::max(bb.Width(), bb.Height());
    for (int it = 0; it < 25; ++it) {
        const double m = (lo + hi) / 2;
        if (InflatePaths(poly, -m, JoinType::Miter, EndType::Polygon, 4.0, 4).empty()) hi = m;
        else lo = m;
    }
    return lo;
}

std::vector<QPointF> walkAlong(const std::vector<QPointF> &ring, double d, bool forward) {
    // Kapalı halkada başlangıçtan ileri / geri d uzunluk (başlangıç dahil değil)
    std::vector<QPointF> out;
    const size_t n = ring.size();
    if (n < 2 || d <= 1e-9) return out;
    double acc = 0;
    size_t i = 0;
    QPointF cur = ring[0];
    for (size_t step = 0; step < 4 * n && acc < d - 1e-9; ++step) {
        const size_t j = forward ? (i + 1) % n : (i + n - 1) % n;
        const QPointF nx = ring[j];
        const double L = hyp(cur, nx);
        if (acc + L >= d) {
            out.push_back(cur + (nx - cur) * ((d - acc) / std::max(1e-12, L)));
            return out;
        }
        acc += L;
        out.push_back(nx);
        cur = nx;
        i = j;
    }
    return out;
}

}  // namespace

bool computeFloorFinishEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    Grid g;
    if (!prepareGrid(op, ctx, tool, 0.05, 1.0, g, !p.closeOpenPockets)) return false;
    const HeightMap &hm = g.hm, &cl = g.cl;
    const double R = g.R, res = g.res;
    const double tanLim = std::tan(std::clamp(p.slopeLimitDeg, 0.1, 30.0) * kPi / 180.0);
    std::map<long, std::vector<std::pair<int, int>>> byLevel;
    for (int j = 1; j < hm.ny - 1; ++j)
        for (int i = 1; i < hm.nx - 1; ++i) {
            const double x = hm.xAt(i), y = hm.yAt(j);
            if (x < ctx.model.min.x() || x > ctx.model.max.x() || y < ctx.model.min.y() || y > ctx.model.max.y()) continue;
            if (!pointInRegion(ctx, x, y)) continue;
            const double z = hm.at(i, j);
            const double d = std::max({std::abs(hm.at(i + 1, j) - z), std::abs(hm.at(i - 1, j) - z), std::abs(hm.at(i, j + 1) - z), std::abs(hm.at(i, j - 1) - z)});
            if (d / res > tanLim) continue;
            if (cl.at(i, j) > z + p.allowance + 0.01) continue;
            if (z <= ctx.model.min.z() + 0.01) continue;
            byLevel[std::lround(z / 0.02)].push_back({i, j});
        }
    if (byLevel.empty()) {
        op.warnings << QStringLiteral("Yatay taban bulunamadı (eğim sınırını artırmayı deneyin).");
        return false;
    }
    const double stockTop = ctx.stock.max.z();
    const double zTopLim = p.useStockTop ? 1e30 : p.topZ, zBotLim = p.limitBottom ? p.bottomZ : -1e30;
    const double step = std::max(res, tool.diameter * std::clamp(p.stepOverPct, 1.0, 100.0) / 100.0);
    const PathD modelRect{{ctx.model.min.x(), ctx.model.min.y()}, {ctx.model.max.x(), ctx.model.min.y()}, {ctx.model.max.x(), ctx.model.max.y()}, {ctx.model.min.x(), ctx.model.max.y()}};
    std::vector<leadlink::Cut> all;
    int skippedNarrow = 0, skippedIsland = 0, levelIdx = 0;
    const JoinType jt = p.floorNoRound ? JoinType::Miter : JoinType::Round;
    for (auto it = byLevel.rbegin(); it != byLevel.rend(); ++it, ++levelIdx) {
        if (ctx.progress && !ctx.progress(double(levelIdx) / byLevel.size())) return false;
        const double zl = it->first * 0.02 + p.allowance;
        if (zl > zTopLim + 1e-6 || zl < zBotLim - 1e-6) continue;
        std::vector<unsigned char> mask(size_t(hm.nx) * hm.ny, 0);
        for (auto [i, j] : it->second) mask[size_t(j) * hm.nx + i] = 1;
        PathsD reg = rough::maskToPaths(mask, hm.nx, hm.ny, hm.x0, hm.y0, res);
        if (reg.empty()) continue;
        // Açık cepleri kapa kapalıysa model sınırında takım dışarı taşabilir
        if (!p.closeOpenPockets) {
            const double m = R + 2 * res;
            const PathD big{{ctx.model.min.x() - 2 * m, ctx.model.min.y() - 2 * m}, {ctx.model.max.x() + 2 * m, ctx.model.min.y() - 2 * m},
                            {ctx.model.max.x() + 2 * m, ctx.model.max.y() + 2 * m}, {ctx.model.min.x() - 2 * m, ctx.model.max.y() + 2 * m}};
            const PathsD outside = Difference(PathsD{big}, PathsD{modelRect}, FillRule::NonZero, 4);
            const PathsD grown = InflatePaths(reg, m, JoinType::Round, EndType::Polygon, 2.0, 4);
            reg = Union(reg, Intersect(grown, outside, FillRule::NonZero, 4), FillRule::NonZero, 4);
        }
        if (p.wallOffset > 1e-9) reg = InflatePaths(reg, -p.wallOffset, JoinType::Round, EndType::Polygon, 2.0, 4);
        if (reg.empty()) continue;
        // Bileşenler (dış sınır + delikleri)
        PolyTreeD tree;
        {
            ClipperD c(4);
            c.AddSubject(reg);
            c.Execute(ClipType::Union, FillRule::NonZero, tree);
        }
        std::vector<PathsD> comps;
        std::function<void(const PolyPathD &)> walk = [&](const PolyPathD &node) {
            for (size_t k = 0; k < node.Count(); ++k) {
                const PolyPathD *outer = node.Child(k);
                PathsD cp{outer->Polygon()};
                for (size_t h = 0; h < outer->Count(); ++h) {
                    cp.push_back(outer->Child(h)->Polygon());
                    walk(*outer->Child(h));
                }
                comps.push_back(std::move(cp));
            }
        };
        walk(tree);
        for (size_t ci = 0; ci < comps.size(); ++ci) {
            const PathsD &comp = comps[ci];
            if (std::abs(Area(comp)) < 0.25 * tool.diameter * tool.diameter) continue;
            if (p.floorMinWidth > 1e-9 && 2 * polyInset(comp) + tool.diameter < p.floorMinWidth - 1e-9) {
                ++skippedNarrow;
                continue;
            }
            if (!p.floorIslands && zl < ctx.model.max.z() - 0.05) {
                // Ada (plato) üstü: dış sınırın dışında her yer daha alçak
                const PathsD ring = InflatePaths(PathsD{comp.front()}, R + 2 * res, JoinType::Round, EndType::Polygon, 2.0, 4);
                int lower = 0, total = 0;
                for (const PathD &rp : ring)
                    for (const PointD &q : rp) {
                        ++total;
                        lower += hm.sample(q.x, q.y) < zl - p.allowance - 0.3 ? 1 : 0;
                    }
                if (total > 0 && lower > 0.9 * total) {
                    ++skippedIsland;
                    continue;
                }
            }
            const int group = levelIdx * 1000 + static_cast<int>(ci);
            const int nPass = std::clamp(p.floorPasses, 1, 20);
            for (int k = nPass - 1; k >= 0; --k) {
                const double z = zl + k * std::max(0.0, p.floorPassStep);
                bool cw = p.cutDir == 1;  // aynı yönlü: Clipper yönü (dış saat yönü tersi, delikler saat yönü) = malzeme sağda
                auto ringCut = [&](PathD ring) {
                    if (ring.size() < 3) return;
                    if (cw) std::reverse(ring.begin(), ring.end());
                    leadlink::Cut c;
                    for (const PointD &q : ring) c.pts.push_back(QVector3D(float(q.x), float(q.y), float(z)));
                    c.pts.push_back(c.pts.front());
                    c.away = cw ? -1 : 1;
                    c.topZ = z;
                    c.group = group;
                    all.push_back(std::move(c));
                    if (p.cutDir == 2) cw = !cw;
                };
                auto rings = [&](double o) {
                    const PathsD rr = o > 1e-9 ? InflatePaths(comp, -o, jt, EndType::Polygon, 2.0, 4, std::max(0.005, res * 0.25)) : comp;
                    for (const PathD &q : rr) ringCut(q);
                    return !rr.empty();
                };
                if (p.floorStrategy == 2) {
                    rings(0);
                } else if (p.floorStrategy == 0) {
                    const double o0 = p.floorFinalPass ? step : 0.0;
                    for (double o = o0; o < 1e5; o += step)
                        if (!rings(o)) break;
                    if (p.floorFinalPass) rings(0);
                } else {
                    // Paralel: açı yönünde çizgiler bölgeye kırpılır
                    const double a = p.angleDeg * kPi / 180.0, ca = std::cos(a), sa = std::sin(a);
                    PathsD rot;
                    for (const PathD &q : comp) {
                        PathD r;
                        for (const PointD &v : q) r.emplace_back(v.x * ca + v.y * sa, -v.x * sa + v.y * ca);
                        rot.push_back(r);
                    }
                    const RectD bb = GetBounds(rot);
                    PathsD lines;
                    const int n = std::max(1, static_cast<int>(std::ceil((bb.Height() - 2 * 0.01) / step)));
                    for (int l = 0; l <= n; ++l) {
                        const double y = bb.top + 0.01 + (bb.Height() - 0.02) * l / n;
                        lines.push_back(PathD{{bb.left - 1, y}, {bb.right + 1, y}});
                    }
                    ClipperD c(4);
                    c.AddOpenSubject(lines);
                    c.AddClip(rot);
                    PathsD closedOut, openOut;
                    c.Execute(ClipType::Intersection, FillRule::NonZero, closedOut, openOut);
                    std::sort(openOut.begin(), openOut.end(), [](const PathD &u, const PathD &v) {
                        const double yu = u.front().y, yv = v.front().y;
                        if (std::abs(yu - yv) > 1e-6) return yu < yv;
                        return std::min(u.front().x, u.back().x) < std::min(v.front().x, v.back().x);
                    });
                    bool plus = p.cutDir != 1;
                    double lastY = -1e300;
                    for (PathD &ln : openOut) {
                        if (ln.size() < 2) continue;
                        if (std::abs(ln.front().y - lastY) > 1e-6 && lastY > -1e299 && p.cutDir == 2) plus = !plus;
                        lastY = ln.front().y;
                        if ((ln.front().x < ln.back().x) != plus) std::reverse(ln.begin(), ln.end());
                        leadlink::Cut cc;
                        for (const PointD &v : ln) cc.pts.push_back(QVector3D(float(v.x * ca - v.y * sa), float(v.x * sa + v.y * ca), float(z)));
                        cc.away = 1;
                        cc.topZ = z;
                        cc.group = group;
                        all.push_back(std::move(cc));
                    }
                    if (p.floorFinalPass) rings(0);
                }
            }
        }
    }
    if (skippedNarrow) op.warnings << QStringLiteral("Minimum genişlik: %1 taban atlandı.").arg(skippedNarrow);
    if (skippedIsland) op.warnings << QStringLiteral("Ada kapalı: %1 ada üstü atlandı.").arg(skippedIsland);
    if (all.empty()) {
        op.warnings << QStringLiteral("Taban finiş için yeterince büyük yatay alan bulunamadı.");
        return false;
    }
    // Uzatma / taşma ve açılı kesim (modele girmeyen kısım kadar)
    auto okAt = [&](QPointF q, double z) { return cl.sample(q.x(), q.y()) <= z + 0.01; };
    const double slope = std::tan(std::clamp(p.angledDeg, 0.5, 45.0) * kPi / 180.0);
    for (leadlink::Cut &c : all) {
        const double z = c.pts.front().z();
        const bool closed = c.pts.size() > 3 && (c.pts.front() - c.pts.back()).length() < 1e-4f;
        std::vector<QPointF> xy;
        for (const QVector3D &q : c.pts) xy.emplace_back(q.x(), q.y());
        std::vector<QPointF> pre, post;
        if (closed) {
            std::vector<QPointF> ring(xy.begin(), xy.end() - 1);
            if (p.startExt > 1e-9) {
                pre = walkAlong(ring, p.startExt, false);
                std::reverse(pre.begin(), pre.end());
            }
            if (p.overlap + p.endExt > 1e-9) post = walkAlong(ring, p.overlap + p.endExt, true);
        } else {
            auto ext = [&](QPointF a, QPointF b, double L) {  // a'dan b yönüne değil, b->a doğrultusunda a'nın ötesine
                std::vector<QPointF> v;
                const double d = hyp(a, b);
                if (d < 1e-9 || L <= 1e-9) return v;
                const QPointF u = (a - b) / d;
                const int n = std::max(1, static_cast<int>(std::ceil(L / std::max(0.05, res))));
                for (int k = 1; k <= n; ++k) {
                    const QPointF q = a + u * (L * k / n);
                    if (!okAt(q, z)) break;
                    v.push_back(q);
                }
                return v;
            };
            pre = ext(xy.front(), xy[1], p.startExt);
            std::reverse(pre.begin(), pre.end());
            post = ext(xy.back(), xy[xy.size() - 2], p.overlap + p.endExt);
        }
        std::vector<QPointF> full;
        full.insert(full.end(), pre.begin(), pre.end());
        full.insert(full.end(), xy.begin(), xy.end());
        full.insert(full.end(), post.begin(), post.end());
        std::vector<QVector3D> pts;
        for (const QPointF &q : full) pts.push_back(QVector3D(float(q.x()), float(q.y()), float(z)));
        if (p.angledCut) {
            // Açılı kesim: başlangıçtan güvenlik mesafesi yüksekliğinden eğimle in; inilen kısım sonda / geri dönüşle tamamlanır
            const double h = std::max(0.05, p.approachDist);
            const double L = h / slope;
            double s = 0;
            std::vector<QVector3D> ramp{QVector3D(pts.front().x(), pts.front().y(), float(z + h))};
            size_t k = 1;
            for (; k < pts.size() && s < L; ++k) {
                const double d = (QVector2D(pts[k].x(), pts[k].y()) - QVector2D(pts[k - 1].x(), pts[k - 1].y())).length();
                s += d;
                ramp.push_back(QVector3D(pts[k].x(), pts[k].y(), float(z + std::max(0.0, h - s * slope))));
            }
            std::vector<QVector3D> out = ramp;
            if (closed) {
                out.insert(out.end(), pts.begin() + static_cast<long>(k), pts.end());
                for (size_t q = 1; q < k && q < pts.size(); ++q) out.push_back(pts[q]);  // inilen kısım düz seviyede tekrar
            } else {
                for (size_t q = k; q-- > 1;) out.push_back(pts[q - 1]);  // geri dön, başlangıcı da taban seviyesinde kes
                out.insert(out.end(), pts.begin() + 1, pts.end());
            }
            pts = std::move(out);
            c.topZ = z + h;
        }
        c.pts = std::move(pts);
    }
    leadlink::Env e;
    e.safeTop = stockTop + p.safeZ;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = std::max(0.02, res);
    e.passApproach = p.passApproach;
    e.stockTop = stockTop;
    e.linkTop = [&g](QPointF a, QPointF b) { return maxClAlong(g, a, b); };
    e.safe = [&cl](const QVector3D &q) { return cl.sample(q.x(), q.y()) <= q.z() + 0.005; };
    Toolpath out;
    leadlink::build(all, p, e, out);
    // Ham parça üstü + güvenlik mesafesinin altındaki hızlı hareketler ilerlemeyle
    for (size_t i = 1; i < out.moves.size(); ++i) {
        Move &m = out.moves[i];
        if (m.type != Move::Rapid || m.p.z() >= stockTop + e.clearance - 1e-4) continue;
        const QVector3D a = out.moves[i - 1].p;
        const bool down = m.p.z() < a.z() - 1e-5f && std::abs(a.x() - m.p.x()) < 1e-4f && std::abs(a.y() - m.p.y()) < 1e-4f;
        m.type = down ? Move::Plunge : Move::Feed;
    }
    op.path.moves = std::move(out.moves);
    return !op.path.moves.empty();
}

// ---------------------------------------------------------------------------------------------
// Kanal işleme (EdgeCAM penceresi): takım merkezi seçili çizgilerin üzerinde. 2D: başlangıç derinliğinden kesme derinliğine
// pasolarla sabit Z. 3D: çizgi model yüzeyine izdüşürülür, derinlik yüzeyden ölçülür (başlangıç − kesme farkı kadar).
bool computeSlotEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Kanal için çizimden çizgi (açık veya kapalı) seçin.");
        return false;
    }
    const double stockTop = ctx.stock.valid ? ctx.stock.max.z() : p.topZ;
    const double tol = std::clamp(p.resolution, 0.001, 1.0);
    const bool haveMesh = ctx.mesh && !ctx.mesh->empty();
    if (p.slot3D && !haveMesh) {
        op.warnings << QStringLiteral("3D kanal için 3D model (STL) gerekli.");
        return false;
    }
    Grid g;
    bool grid = false;
    if (haveMesh && (p.slot3D || !p.noCollision)) {
        Operation tmp = op;
        tmp.p.resolution = std::clamp(p.resolution * 10, 0.1, 0.5);
        if (p.slot3D) tmp.p.resolution = std::clamp(p.resolution * 5, 0.05, 0.5);
        tmp.p.allowance = 0;
        grid = prepareGrid(tmp, ctx, tool, 0.05, 0.5, g, true);
    }
    // Derinlik seviyeleri (son paso miktarı ayrı)
    const double total = p.topZ - p.bottomZ;
    if (total <= 1e-9) {
        op.warnings << QStringLiteral("Başlangıç derinliği kesme derinliğinden yüksek olmalı.");
        return false;
    }
    std::vector<double> depths;  // başlangıçtan aşağı derinlik
    {
        const double fin = std::clamp(p.slotFinal, 0.0, total);
        const double rough = total - fin;
        if (rough > 1e-9) {
            const int n = p.stepDown > 1e-9 ? std::max(1, static_cast<int>(std::ceil(rough / p.stepDown - 1e-9))) : 1;
            for (int k = 1; k <= n; ++k) depths.push_back(rough * k / n);
        }
        if (fin > 1e-9) depths.push_back(total);
    }
    // Çizgiler
    struct Crv {
        std::vector<QPointF> pts;
        bool closed = false;
    };
    std::vector<Crv> crvs;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        if (pl.pts.size() < 2) continue;
        PathD path;
        for (const QPointF &q : pl.pts) path.emplace_back(q.x(), q.y());
        path = SimplifyPath(path, tol, pl.closed);  // tolerans
        Crv c;
        c.closed = pl.closed;
        for (const PointD &q : path) c.pts.emplace_back(q.x, q.y);
        if (c.closed && c.pts.size() > 2 && hyp(c.pts.front(), c.pts.back()) < 1e-6) c.pts.pop_back();
        if (c.pts.size() < 2) continue;
        if (p.slotDir == 2) std::reverse(c.pts.begin(), c.pts.end());
        crvs.push_back(std::move(c));
    }
    if (crvs.empty()) {
        op.warnings << QStringLiteral("Seçili çizgilerden kanal yolu çıkmadı.");
        return false;
    }
    // Bağlantı kontrolü: en kısa (en yakın sıradaki çizgi, kapalılar en yakın köşeden) / seçim sırası
    if (p.order == 0) {
        std::vector<Crv> out;
        std::vector<char> used(crvs.size(), 0);
        QPointF pos = crvs.front().pts.front();
        for (size_t n = 0; n < crvs.size(); ++n) {
            size_t bi = 0;
            double bd = 1e300;
            for (size_t k = 0; k < crvs.size(); ++k) {
                if (used[k]) continue;
                double d = hyp(pos, crvs[k].pts.front());
                if (crvs[k].closed)
                    for (const QPointF &q : crvs[k].pts) d = std::min(d, hyp(pos, q));
                if (d < bd) bd = d, bi = k;
            }
            used[bi] = 1;
            Crv c = crvs[bi];
            if (c.closed) {
                size_t best = 0;
                double b2 = 1e300;
                for (size_t i = 0; i < c.pts.size(); ++i)
                    if (hyp(c.pts[i], pos) < b2) b2 = hyp(c.pts[i], pos), best = i;
                std::rotate(c.pts.begin(), c.pts.begin() + static_cast<long>(best), c.pts.end());
            }
            pos = c.closed ? c.pts.front() : c.pts.back();
            out.push_back(std::move(c));
        }
        crvs = std::move(out);
    }
    // 3D: yüzey yüksekliği (çarpma kontrolü açık: takım zarfı CL; iptal: yalnız merkez noktasındaki yüzey)
    auto surfZ = [&](QPointF q) -> double { return p.noCollision ? g.hm.sample(q.x(), q.y()) : g.cl.sample(q.x(), q.y()); };
    auto resample = [&](const std::vector<QPointF> &v, bool closed) {
        std::vector<QPointF> o;
        const double st = std::max(0.05, 0.5 * g.res);
        const size_t n = v.size();
        const size_t segs = closed ? n : n - 1;
        for (size_t i = 0; i < segs; ++i) {
            const QPointF a = v[i], b = v[(i + 1) % n];
            const int m = std::max(1, static_cast<int>(std::ceil(hyp(a, b) / st)));
            for (int k = 0; k < m; ++k) o.push_back(a + (b - a) * (double(k) / m));
        }
        o.push_back(closed ? v.front() : v.back());
        return o;
    };
    const double feedRatio = p.feed > 1e-9 ? std::clamp(100.0 * p.plungeFeed / p.feed, 1.0, 100.0) : 100.0;
    const float downPct = float(p.slotFeedApproach ? 100.0 : feedRatio);
    const double slope = std::tan(std::clamp(p.rampAngle, 0.5, 45.0) * kPi / 180.0);
    std::vector<leadlink::Cut> all;
    int group = 0;
    for (const Crv &c : crvs) {
        // Seviye başına bir kesim; 3D'de noktalar yüzeyi izler
        std::vector<QPointF> xy = p.slot3D ? resample(c.pts, c.closed) : c.pts;
        if (c.closed && !p.slot3D) xy.push_back(xy.front());
        std::vector<double> base(xy.size(), p.topZ);
        if (p.slot3D)
            for (size_t i = 0; i < xy.size(); ++i) base[i] = surfZ(xy[i]);
        double prevD = 0;
        bool fwd = true;
        for (size_t li = 0; li < depths.size(); ++li) {
            const double d = depths[li];
            std::vector<QVector3D> pts;
            std::vector<float> pct;
            std::vector<size_t> idx(xy.size());
            std::iota(idx.begin(), idx.end(), 0);
            if (!fwd) std::reverse(idx.begin(), idx.end());
            auto P = [&](size_t i, double dd) { return QVector3D(float(xy[i].x()), float(xy[i].y()), float(base[i] - dd)); };
            if (p.slotRamp) {
                // Rampa: önceki seviyeden (ilk seviyede başlangıç derinliğinden) çizgi boyunca açıyla inilir
                const double h = d - prevD;
                double L = h / slope;
                if (p.slotRampLen > 1e-9) L = std::min(L, p.slotRampLen);
                const double sl = h / std::max(1e-6, L);
                double s = 0;
                pts.push_back(P(idx[0], prevD));
                pct.push_back(downPct);
                size_t k = 1;
                for (; k < idx.size() && s < L - 1e-9; ++k) {
                    s += hyp(xy[idx[k]], xy[idx[k - 1]]);
                    pts.push_back(P(idx[k], prevD + std::min(h, s * sl)));
                    pct.push_back(downPct);
                }
                if (s < L - 1e-9) {  // çizgi kısa: geri dönerek rampaya devam
                    for (size_t q = k - 1; q-- > 0 && s < L - 1e-9;) {
                        s += hyp(xy[idx[q]], xy[idx[q + 1]]);
                        pts.push_back(P(idx[q], prevD + std::min(h, s * sl)));
                        pct.push_back(downPct);
                    }
                    // yön değişti: başa dönüp tam derinlikte
                    for (size_t q = 0; q < idx.size(); ++q) {
                        pts.push_back(P(idx[q], d));
                        pct.push_back(100);
                    }
                } else if (c.closed) {
                    for (size_t q = k; q < idx.size(); ++q) pts.push_back(P(idx[q], d)), pct.push_back(100);
                    for (size_t q = 1; q < k && q < idx.size(); ++q) pts.push_back(P(idx[q], d)), pct.push_back(100);  // rampa kısmı tam derinlikte
                } else {
                    for (size_t q = k; q-- > 1;) pts.push_back(P(idx[q - 1], d)), pct.push_back(100);  // geri dön, rampayı tam derinlikte kes
                    for (size_t q = 1; q < idx.size(); ++q) pts.push_back(P(idx[q], d)), pct.push_back(100);
                }
            } else {
                if (li > 0 || p.slot3D) {
                    pts.push_back(P(idx[0], prevD));  // seviye inişi (dalma) bu kesimin içinde
                    pct.push_back(downPct);
                }
                for (size_t q = 0; q < idx.size(); ++q) {
                    pts.push_back(P(idx[q], d));
                    pct.push_back(q == 0 && pts.size() > 1 ? downPct : 100.f);
                }
            }
            // Başlangıç / bitiş uzatması (açık çizgi doğrultusunda), kapalıda taşma
            if (!c.closed && (p.startExt > 1e-9 || p.endExt > 1e-9)) {
                auto extend = [&](const QVector3D &a, const QVector3D &b, double L) {
                    const QVector2D u = QVector2D(a.x() - b.x(), a.y() - b.y()).normalized();
                    return QVector3D(a.x() + u.x() * float(L), a.y() + u.y() * float(L), a.z());
                };
                if (p.startExt > 1e-9 && pts.size() >= 2) {
                    pts.insert(pts.begin(), extend(pts.front(), pts[1], p.startExt));
                    pct.insert(pct.begin(), pct.front());
                }
                if (p.endExt > 1e-9 && pts.size() >= 2) {
                    pts.push_back(extend(pts.back(), pts[pts.size() - 2], p.endExt));
                    pct.push_back(100);
                }
            }
            if (c.closed && p.overlap > 1e-9) {
                double s = 0;
                for (size_t q = 1; q < idx.size() && s < p.overlap - 1e-9; ++q) {
                    const double sl = hyp(xy[idx[q]], xy[idx[q - 1]]);
                    QVector3D b2 = P(idx[q], d);
                    if (s + sl > p.overlap) {
                        const QVector3D a2 = P(idx[q - 1], d);
                        b2 = a2 + (b2 - a2) * float((p.overlap - s) / sl);
                    }
                    s += sl;
                    pts.push_back(b2);
                    pct.push_back(100);
                }
            }
            leadlink::Cut cut;
            cut.pts = std::move(pts);
            cut.pct = std::move(pct);
            cut.group = group;
            cut.away = 1;
            double top = p.slot3D ? *std::max_element(base.begin(), base.end()) - prevD : p.topZ - prevD;
            if (li == 0) top = std::max(top, p.slot3D ? top : std::min<double>(p.topZ, stockTop));
            cut.topZ = top;
            cut.outsideStart = false;
            all.push_back(std::move(cut));
            prevD = d;
            if (!c.closed && p.slotDir == 1) fwd = !fwd;  // zigzag: açık çizgide seviyeler gidiş-dönüş
        }
        ++group;
    }
    // 2D: seviyeler arası iniş kesimin içinde; ilk seviye başlangıç derinliğinden
    if (!p.slot3D && !p.slotRamp)
        for (leadlink::Cut &c : all)
            if (c.pts.size() >= 2 && std::abs(c.pts.front().z() - float(p.topZ)) < 1e-4f) c.topZ = std::max<double>(c.topZ, p.topZ);
    leadlink::Env e;
    e.safeTop = std::max(stockTop, p.topZ) + p.safeZ;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = 0.1;
    e.passApproach = p.passApproach;
    e.stockTop = std::max(stockTop, p.topZ);
    if (grid && !p.noCollision) {
        e.linkTop = [&g](QPointF a, QPointF b) { return maxClAlong(g, a, b); };
    } else {
        const double flat = std::max(stockTop, p.topZ);
        e.linkTop = [flat](QPointF, QPointF) { return flat; };
    }
    OpParams q = p;
    if (q.endRetract == 2) q.endRetract = 1;  // geri çekil: dipte kal, sonra ilerlemeyle kalk
    Toolpath out;
    leadlink::build(all, q, e, out);
    if (p.endRetract == 2 && !out.moves.empty()) {
        QVector3D a = out.moves.back().p;
        a.setZ(a.z() + float(std::max(0.01, p.slotRetract)));
        out.moves.push_back(Move{Move::Feed, a});
    }
    // Ham parça üstü + güvenlik mesafesinin altındaki hızlı hareketler ilerlemeyle
    for (size_t i = 1; i < out.moves.size(); ++i) {
        Move &m = out.moves[i];
        if (m.type != Move::Rapid || m.p.z() >= e.stockTop + e.clearance - 1e-4) continue;
        const QVector3D a = out.moves[i - 1].p;
        const bool down = m.p.z() < a.z() - 1e-5f && std::abs(a.x() - m.p.x()) < 1e-4f && std::abs(a.y() - m.p.y()) < 1e-4f;
        m.type = down ? Move::Plunge : Move::Feed;
    }
    op.path.moves = std::move(out.moves);
    return !op.path.moves.empty();
}

// ---------------------------------------------------------------------------------------------
// Pah (EdgeCAM penceresi): pah / V takımı seçili kenarlar boyunca. Takım ekseninin kenara uzaklığı ve uç derinliği takım
// açısından, pah derinliğinden ve uç ofsetinden (veya takım temas noktası çapından) hesaplanır.
bool computeChamferEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Pah için çizimden kenar (çizgi) veya modelden unsur seçin.");
        return false;
    }
    if (tool.type != ToolType::Chamfer && tool.type != ToolType::Engraver && tool.type != ToolType::Countersink)
        op.warnings << QStringLiteral("Pah için pah frezesi / V uç tipinde takım seçin.");
    const double ta = std::tan(std::clamp(tool.pointAngle, 10.0, 170.0) / 2.0 * kPi / 180.0);
    const double r0 = std::max(0.0, tool.smallDiameter / 2.0);
    const double d = std::max(0.0, p.chamferWidth);      // pah derinliği
    const double w = d * ta;                              // pah yatay genişliği (takım açısıyla)
    double axis = 0, tipDepth = 0;                        // eksenin kenardan (duvardan) uzaklığı, ucun üst yüzeyden derinliği
    if (p.chamferContact > 1e-9) {
        const double h = (p.chamferContact / 2.0 - r0) / ta;  // temas çapının uçtan yüksekliği
        if (h < 0) op.warnings << QStringLiteral("Takım temas noktası çapı takım ucundan küçük.");
        tipDepth = d / 2.0 + std::max(0.0, h);
        axis = p.chamferContact / 2.0 - w / 2.0;
    } else {
        tipDepth = d + std::max(0.0, p.chamferTipClear);
        axis = r0 + std::max(0.0, p.chamferTipClear) * ta;
    }
    if (r0 + tipDepth * ta > tool.diameter / 2.0 + 1e-6) op.warnings << QStringLiteral("Pah takımın çapına göre çok geniş (koni boyu yetmiyor).");
    if (p.chamferType == 1) axis -= w;  // pah var: çizgi pahın üst iç kenarı -> duvar w dışarıda
    const double topZ = p.topZ;
    const double tipZ = topZ - tipDepth + p.zOffset;
    const double tol = std::clamp(p.resolution, 0.001, 1.0);
    const JoinType jt = p.cornerStrategy == 1 ? JoinType::Miter : p.cornerStrategy == 2 ? JoinType::Square : JoinType::Round;
    // Derinlik pasoları ve yana (zigzag) pasolar
    std::vector<double> zs;
    {
        const int n = p.chamferStep > 1e-9 ? std::max(1, static_cast<int>(std::ceil(std::min(d, tipDepth) / p.chamferStep - 1e-9))) : 1;
        for (int k = n - 1; k >= 0; --k) zs.push_back(tipZ + k * p.chamferStep);
    }
    std::vector<double> lat{0.0};  // eksene eklenen yana kayma (dıştan içe)
    if (p.chamferZigzag > 1e-9 && w > 1e-9) {
        lat.clear();
        const int m = std::max(1, static_cast<int>(std::ceil(w / p.chamferZigzag - 1e-9)));
        for (int k = m; k >= 0; --k) lat.push_back(std::min(w, k * p.chamferZigzag));
    }
    // Kapalı çizgilerde iç / dış: daire veya başka seçili kapalı çizginin içinde kalan -> iç (delik); diğerleri dış
    struct Src {
        PathD path;
        bool closed = false, inside = false;
    };
    std::vector<Src> srcs;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        if (pl.pts.size() < 2) continue;
        Src sr;
        for (const QPointF &q : pl.pts) sr.path.emplace_back(q.x(), q.y());
        sr.closed = pl.closed;
        sr.path = SimplifyPath(sr.path, tol, sr.closed);
        if (sr.path.size() < 2) continue;
        if (sr.closed) {
            if (Area(sr.path) < 0) std::reverse(sr.path.begin(), sr.path.end());
            sr.inside = pl.isCircle || p.side == ContourSide::Inside;
            if (!sr.inside)
                for (int gj = 0; gj < static_cast<int>(ctx.drawing->items.size()); ++gj) {
                    const Polyline2D &o = ctx.drawing->items[static_cast<size_t>(gj)];
                    if (gj == gi || !o.closed || o.pts.size() < 3) continue;
                    PathD op2;
                    for (const QPointF &q : o.pts) op2.emplace_back(q.x(), q.y());
                    if (std::abs(Area(op2)) <= std::abs(Area(sr.path))) continue;
                    if (PointInPolygon(sr.path.front(), op2) == PointInPolygonResult::IsInside) {
                        sr.inside = true;
                        break;
                    }
                }
        }
        srcs.push_back(std::move(sr));
    }
    struct Ring {
        std::vector<QPointF> pts;
        bool closed = true;
        int away = 1;
    };
    // Her kaynak için yana pasolar (dıştan içe) -> halkalar
    std::vector<std::vector<Ring>> jobs;
    const double rmin = std::max(0.0, p.minRadius);
    for (const Src &sr : srcs) {
        std::vector<Ring> rings;
        for (size_t li = 0; li < lat.size(); ++li) {
            const double a = axis + lat[li];
            if (sr.closed) {
                const double sgn = sr.inside ? -1.0 : 1.0;
                PathsD off = std::abs(a) > 1e-9 ? InflatePaths(PathsD{sr.path}, sgn * a, jt, EndType::Polygon, 4.0, 3) : PathsD{sr.path};
                if (rmin > 1e-6) {  // minimum yarıçap: iç köşeler en az bu yarıçapla
                    const double s2 = sr.inside ? -1.0 : 1.0;
                    PathsD o1 = InflatePaths(off, s2 * rmin, JoinType::Round, EndType::Polygon, 2.0, 3);
                    PathsD o2 = InflatePaths(o1, -s2 * rmin, JoinType::Round, EndType::Polygon, 2.0, 3);
                    if (!o2.empty()) off = o2;
                }
                if (off.empty()) op.warnings << QStringLiteral("Kenar pah takımı için çok küçük.");
                for (const PathD &o : off) {
                    Ring r;
                    for (const PointD &q : o) r.pts.emplace_back(q.x, q.y);
                    // Aynı yönlü (tırmanma, M3): dış kenar saat yönünde, iç kenar saat yönünün tersinde
                    const bool wantCcw = sr.inside == (p.cutDir != 1);
                    if ((Area(o) > 0) != wantCcw) std::reverse(r.pts.begin(), r.pts.end());
                    PathD chk;
                    for (const QPointF &q : r.pts) chk.emplace_back(q.x(), q.y());
                    if ((p.closedDir == 1 && Area(chk) > 0) || (p.closedDir == 2 && Area(chk) < 0)) {  // varsayılan yön
                        std::reverse(r.pts.begin(), r.pts.end());
                        std::reverse(chk.begin(), chk.end());
                    }
                    // malzemesiz taraf: dış kenarda halkanın dışı, içte içi; yönden sola / sağa
                    const bool ccw = Area(chk) > 0;
                    r.away = sr.inside ? (ccw ? 1 : -1) : (ccw ? -1 : 1);
                    rings.push_back(std::move(r));
                }
            } else {
                // Açık kenar: malzeme yolun sağında (aynı yönlü), takım sola kaydırılır
                PathD path = sr.path;
                if (p.cutDir == 1) std::reverse(path.begin(), path.end());
                Ring r;
                r.closed = false;
                r.away = 1;
                for (size_t k = 0; k < path.size(); ++k) {
                    const PointD &pa = path[k > 0 ? k - 1 : 0], &pb = path[k + 1 < path.size() ? k + 1 : k];
                    double tx = pb.x - pa.x, ty = pb.y - pa.y;
                    const double L = std::hypot(tx, ty);
                    if (L < 1e-12) continue;
                    tx /= L, ty /= L;
                    r.pts.emplace_back(path[k].x - ty * a, path[k].y + tx * a);
                }
                if (r.pts.size() >= 2) rings.push_back(std::move(r));
            }
        }
        if (!rings.empty()) jobs.push_back(std::move(rings));
    }
    if (jobs.empty()) {
        op.warnings << QStringLiteral("Seçili kenarlardan pah yolu çıkmadı.");
        return false;
    }
    // Sırala: en yakına / sıralı
    QPointF pos = p.entryMode == 1 ? QPointF(p.entryX, p.entryY) : jobs.front().front().pts.front();
    if (p.order == 0) {
        std::vector<std::vector<Ring>> out;
        std::vector<char> used(jobs.size(), 0);
        for (size_t n = 0; n < jobs.size(); ++n) {
            size_t bi = 0;
            double bd = 1e300;
            for (size_t k = 0; k < jobs.size(); ++k) {
                if (used[k]) continue;
                double dd = 1e300;
                for (const QPointF &q : jobs[k].front().pts) dd = std::min(dd, hyp(pos, q));
                if (dd < bd) bd = dd, bi = k;
            }
            used[bi] = 1;
            out.push_back(jobs[bi]);
            pos = out.back().back().pts.back();
        }
        jobs = std::move(out);
    }
    // Başlangıç noktası (kapalı): seç (en yakın / giriş noktası) / min-max / en uzun kenar / keskin köşe / giriş noktasına yakın
    auto startIndex = [&](std::vector<QPointF> &r, QPointF near) -> size_t {
        const size_t n = r.size();
        auto nearestTo = [&](QPointF q) {
            size_t b = 0;
            double bd = 1e300;
            for (size_t k = 0; k < n; ++k)
                if (hyp(r[k], q) < bd) bd = hyp(r[k], q), b = k;
            return b;
        };
        switch (p.startMode) {
        case 1: {
            size_t si = 0;
            double bv = -1e300;
            for (size_t k = 0; k < n; ++k) {
                const double v = p.minMaxAxis == 0 ? r[k].x() : p.minMaxAxis == 1 ? -r[k].x() : p.minMaxAxis == 2 ? r[k].y() : -r[k].y();
                if (v > bv + 1e-9) bv = v, si = k;
            }
            return si;
        }
        case 2: {
            double bl = -1;
            size_t bi = 0;
            for (size_t k = 0; k < n; ++k)
                if (hyp(r[(k + 1) % n], r[k]) > bl) bl = hyp(r[(k + 1) % n], r[k]), bi = k;
            if (p.longEdgePos == 1) return bi;
            if (p.longEdgePos == 2) return (bi + 1) % n;
            const double t = std::clamp(p.edgeRatio, 0.0, 1.0);
            if (t <= 1e-6) return bi;
            if (t >= 1 - 1e-6) return (bi + 1) % n;
            r.insert(r.begin() + static_cast<long>(bi + 1), r[bi] + (r[(bi + 1) % n] - r[bi]) * t);
            return bi + 1;
        }
        case 3: {
            double bt = -1;
            size_t si = 0;
            for (size_t k = 0; k < n; ++k) {
                const QPointF u = r[k] - r[(k + n - 1) % n], v = r[(k + 1) % n] - r[k];
                const double lu = std::hypot(u.x(), u.y()), lv = std::hypot(v.x(), v.y());
                if (lu < 1e-9 || lv < 1e-9) continue;
                const double t = std::acos(std::clamp((u.x() * v.x() + u.y() * v.y()) / (lu * lv), -1.0, 1.0));
                if (t > bt) bt = t, si = k;
            }
            return si;
        }
        case 4: return nearestTo(QPointF(p.entryX, p.entryY));
        default: return nearestTo(near);
        }
    };
    std::vector<leadlink::Cut> all;
    int group = 0;
    bool fwd = true;
    pos = p.entryMode == 1 ? QPointF(p.entryX, p.entryY) : jobs.front().front().pts.front();
    for (auto &job : jobs) {
        for (double z : zs) {
            for (Ring &rg : job) {
                std::vector<QPointF> xy = rg.pts;
                std::vector<QPointF> full;
                if (rg.closed) {
                    const size_t si = startIndex(xy, pos);
                    std::rotate(xy.begin(), xy.begin() + static_cast<long>(si), xy.end());
                    if (!fwd) std::reverse(xy.begin() + 1, xy.end());
                    // başlangıç uzatması (geriden), tam tur, taşma + bitiş uzatması, çıkış noktası
                    std::vector<QPointF> back = walkAlong(xy, p.startExt, false);
                    for (size_t k = back.size(); k-- > 0;) full.push_back(back[k]);
                    full.insert(full.end(), xy.begin(), xy.end());
                    full.push_back(xy.front());
                    if (p.exitMode == 1) {
                        size_t ei = 0;
                        double bd = 1e300;
                        for (size_t k = 0; k < xy.size(); ++k)
                            if (hyp(xy[k], QPointF(p.exitX, p.exitY)) < bd) bd = hyp(xy[k], QPointF(p.exitX, p.exitY)), ei = k;
                        for (size_t k = 1; k <= ei; ++k) full.push_back(xy[k]);
                    }
                    const std::vector<QPointF> fw = walkAlong(xy, p.overlap + p.endExt, true);
                    full.insert(full.end(), fw.begin(), fw.end());
                } else {
                    if (!fwd) std::reverse(xy.begin(), xy.end());
                    auto ext = [](QPointF a, QPointF b, double L) {
                        const double dd = hyp(a, b);
                        return dd < 1e-9 ? a : a + (a - b) * (L / dd);
                    };
                    if (p.startExt > 1e-9) full.push_back(ext(xy.front(), xy[1], p.startExt));
                    full.insert(full.end(), xy.begin(), xy.end());
                    if (p.endExt > 1e-9) full.push_back(ext(xy.back(), xy[xy.size() - 2], p.endExt));
                }
                // XY yaklaşma: malzemesiz taraftan yandan gir
                leadlink::Cut c;
                if (p.xyApproach > 1e-9 && full.size() >= 2) {
                    const QPointF t0 = full[1] - full[0];
                    const double L = std::hypot(t0.x(), t0.y());
                    if (L > 1e-9) {
                        const int awaySide = fwd ? rg.away : -rg.away;
                        const QPointF nrm = QPointF(-t0.y(), t0.x()) / L * double(awaySide);
                        full.insert(full.begin(), full.front() + nrm * p.xyApproach);
                    }
                }
                for (const QPointF &q : full) c.pts.push_back(QVector3D(float(q.x()), float(q.y()), float(z)));
                c.away = fwd ? rg.away : -rg.away;
                c.topZ = topZ;
                c.group = group;
                c.outsideStart = p.xyApproach > 1e-9;
                all.push_back(std::move(c));
                pos = full.back();
                if (p.chamferZigzag > 1e-9 && job.size() > 1) fwd = !fwd;  // zigzag: yana pasolar gidiş-dönüş
            }
        }
        ++group;
        fwd = true;
    }
    // Fikstür kontrolü: fikstür (pay dahil) üstündeki kesim noktaları atılır, kesim bölünür
    if (p.fixtureCheck && !p.fixtures.empty()) {
        auto inFix = [&](const QVector3D &q) {
            for (const OpParams::Fixture &f : p.fixtures) {
                const double c = std::max(0.0, p.fixtureClear) + tool.diameter / 2.0;
                if (q.x() >= std::min(f.x0, f.x1) - c && q.x() <= std::max(f.x0, f.x1) + c && q.y() >= std::min(f.y0, f.y1) - c &&
                    q.y() <= std::max(f.y0, f.y1) + c && q.z() < f.top + std::max(0.0, p.fixtureClear))
                    return true;
            }
            return false;
        };
        std::vector<leadlink::Cut> out;
        int dropped = 0;
        for (const leadlink::Cut &c : all) {
            leadlink::Cut cur = c;
            cur.pts.clear();
            cur.pct.clear();
            std::vector<QVector3D> dense;  // uzun kenarlar fikstürü atlamasın diye sıklaştırılır
            for (size_t k = 0; k < c.pts.size(); ++k) {
                if (k > 0) {
                    const QVector3D a = c.pts[k - 1], b = c.pts[k];
                    const int n = std::max(1, static_cast<int>(std::ceil((b - a).length() / 1.0f)));
                    for (int j = 1; j < n; ++j) dense.push_back(a + (b - a) * (float(j) / n));
                }
                dense.push_back(c.pts[k]);
            }
            for (const QVector3D &q : dense) {
                if (inFix(q)) {
                    ++dropped;
                    if (cur.pts.size() >= 2) out.push_back(cur);
                    cur.pts.clear();
                    continue;
                }
                cur.pts.push_back(q);
            }
            if (cur.pts.size() >= 2) out.push_back(cur);
        }
        all = std::move(out);
        if (dropped > 0) op.warnings << QStringLiteral("Fikstür kontrolü: %1 nokta fikstüre yakın olduğu için işlenmedi.").arg(dropped);
    }
    if (all.empty()) {
        op.warnings << QStringLiteral("Pah yolu kalmadı.");
        return false;
    }
    const double stockTop = std::max<double>(ctx.stock.valid ? ctx.stock.max.z() : topZ, topZ);
    double safeTop = stockTop + p.safeZ;
    if (p.fixtureCheck)
        for (const OpParams::Fixture &f : p.fixtures) safeTop = std::max(safeTop, f.top + std::max(0.0, p.fixtureClear) + std::max(1.0, p.approachDist));
    leadlink::Env e;
    e.safeTop = safeTop;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = std::max(0.02, std::min(0.2, tol * 10));
    e.passApproach = p.passApproach;
    e.stockTop = stockTop;
    const double gap = std::max(0.0, p.collisionGap);
    const bool haveMesh = ctx.mesh && !ctx.mesh->empty();
    Grid g;
    if (haveMesh) {
        Operation tmp = op;
        tmp.p.resolution = 0.3;
        tmp.p.allowance = 0;
        if (!prepareGrid(tmp, ctx, tool, 0.1, 0.5, g, true)) return false;
        e.linkTop = [&g, gap, topZ](QPointF a, QPointF b) { return std::max(maxClAlong(g, a, b), topZ) + gap; };
    } else {
        e.linkTop = [gap, topZ](QPointF, QPointF) { return topZ + gap; };
    }
    OpParams q = p;
    if (q.endRetract == 2) q.endRetract = 1;
    Toolpath out;
    leadlink::build(all, q, e, out);
    if (p.endRetract == 2 && !out.moves.empty()) {  // geri çekil: güvenlik mesafesi kadar ilerlemeyle
        QVector3D a = out.moves.back().p;
        a.setZ(float(std::max<double>(a.z(), topZ) + std::max(0.05, p.approachDist)));
        out.moves.push_back(Move{Move::Feed, a});
    }
    for (size_t i = 1; i < out.moves.size(); ++i) {
        Move &m = out.moves[i];
        if (m.type != Move::Rapid || m.p.z() >= e.stockTop + e.clearance - 1e-4) continue;
        const QVector3D a = out.moves[i - 1].p;
        const bool down = m.p.z() < a.z() - 1e-5f && std::abs(a.x() - m.p.x()) < 1e-4f && std::abs(a.y() - m.p.y()) < 1e-4f;
        m.type = down ? Move::Plunge : Move::Feed;
    }
    op.path.moves = std::move(out.moves);
    return !op.path.moves.empty();
}

// ---------------------------------------------------------------------------------------------
// Gravür (EdgeCAM penceresi): çizgiler / yazı. Strateji zemin temizle (içi ofset halkalarıyla), finish (sınır konturu),
// geometriyi izle (takım merkezi çizgide), merkez çizgisi (V takımla içe ofsetler, derinlik genişlikten).
// Model tipi telkafes: düz Z; yansıtma: model yüzeyine izdüşüm, derinlik yüzeyden.
bool computeEngraveEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    const double tol = std::clamp(p.resolution, 0.001, 1.0);
    struct Src {
        PathD path;
        bool closed = false;
    };
    std::vector<Src> srcs;
    if (op.type == OpType::TextEngrave) {
        if (p.text.trimmed().isEmpty()) {
            op.warnings << QStringLiteral("Yazı boş.");
            return false;
        }
        if (!QGuiApplication::instance()) {
            op.warnings << QStringLiteral("Yazı için yazı tipi sistemi kullanılamıyor.");
            return false;
        }
        QFont f(p.textFont);
        f.setPixelSize(200);
        f.setBold(p.textBold);
        f.setItalic(p.textItalic);
        QPainterPath path;
        path.addText(0, 0, f, p.text);
        const double cap = QFontMetricsF(f).capHeight();
        const double sc = cap > 1 ? p.textHeight / cap : p.textHeight / 150.0;
        QTransform tr;
        tr.translate(p.textX, p.textY);
        tr.rotate(p.textAngle);
        tr.scale(sc, -sc);
        for (const QPolygonF &pg : path.toSubpathPolygons(tr)) {
            Src sr;
            sr.closed = true;
            for (const QPointF &q : pg) sr.path.emplace_back(q.x(), q.y());
            if (sr.path.size() > 2 && std::hypot(sr.path.front().x - sr.path.back().x, sr.path.front().y - sr.path.back().y) < 1e-9) sr.path.pop_back();
            if (sr.path.size() >= 3) srcs.push_back(std::move(sr));
        }
        if (srcs.empty()) {
            op.warnings << QStringLiteral("Yazıdan çizgi üretilemedi (yazı tipi bulunamadı).");
            return false;
        }
    } else {
        if (!ctx.drawing || p.geometry.empty()) {
            op.warnings << QStringLiteral("Gravür için çizimden çizgi veya modelden unsur seçin.");
            return false;
        }
        for (int gi : p.geometry) {
            if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
            const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
            Src sr;
            sr.closed = pl.closed;
            for (const QPointF &q : pl.pts) sr.path.emplace_back(q.x(), q.y());
            if (sr.path.size() >= 2) srcs.push_back(std::move(sr));
        }
    }
    for (Src &sr : srcs) {
        sr.path = SimplifyPath(sr.path, tol, sr.closed);
        if (sr.closed && Area(sr.path) < 0) std::reverse(sr.path.begin(), sr.path.end());
    }
    // Derinlik
    const double top = p.topZ;
    const double bottom = p.engraveDepth > 1e-9 ? top - p.engraveDepth : p.bottomZ;
    const double depth = top - bottom;
    if (depth <= 1e-9) {
        op.warnings << QStringLiteral("Başlangıç derinliği kesme derinliğinden yüksek olmalı.");
        return false;
    }
    std::vector<double> levels;  // başlangıçtan aşağı derinlik
    {
        const int n = p.stepDown > 1e-9 ? std::max(1, static_cast<int>(std::ceil(depth / p.stepDown - 1e-9))) : 1;
        for (int k = 1; k <= n; ++k) levels.push_back(depth * k / n);
    }
    const double R = tool.diameter / 2.0;
    const double allowXY = p.allowance + p.engraveXY;
    const double allowZ = p.allowance;
    const bool vTool = tool.type == ToolType::Engraver || tool.type == ToolType::Chamfer || tool.type == ToolType::Countersink;
    const double ta = std::tan(std::clamp(tool.pointAngle, 10.0, 170.0) / 2.0 * kPi / 180.0);
    const double r0 = vTool ? std::max(0.0, tool.smallDiameter / 2.0) : R;
    const double step = std::max(0.02, tool.diameter * std::clamp(p.stepOverPct, 1.0, 100.0) / 100.0);
    // Halkalar: (noktalar, kapalı, yüzeyden derinlik sınırı: <0 -> seviyeye kadar)
    struct Ring {
        std::vector<QPointF> pts;
        bool closed = true;
        double maxD = -1;  // merkez çizgisi: bu derinlikten aşağı inilmez
        int away = 1;
    };
    std::vector<std::vector<Ring>> groups;  // bölge başına (sırayla)
    auto toRing = [&](const PathD &o, bool inside) {
        Ring r;
        for (const PointD &q : o) r.pts.emplace_back(q.x, q.y);
        const bool wantCcw = inside == (p.cutDir != 1);  // aynı yönlü: bölge içinde saat yönü tersi
        if ((Area(o) > 0) != wantCcw) std::reverse(r.pts.begin(), r.pts.end());
        PathD chk;
        for (const QPointF &q : r.pts) chk.emplace_back(q.x(), q.y());
        r.away = Area(chk) > 0 ? 1 : -1;
        return r;
    };
    if (p.engraveStrategy == 2) {
        for (const Src &sr : srcs) {
            Ring r;
            r.closed = sr.closed;
            for (const PointD &q : sr.path) r.pts.emplace_back(q.x, q.y);
            if (p.cutDir == 1) std::reverse(r.pts.begin(), r.pts.end());
            groups.push_back({r});
        }
    } else {
        PathsD closedPaths;
        for (const Src &sr : srcs)
            if (sr.closed && sr.path.size() >= 3) closedPaths.push_back(sr.path);
        if (closedPaths.empty()) {
            op.warnings << QStringLiteral("Bu strateji için kapalı çizgi (veya yazı) gerekli.");
            return false;
        }
        for (const PathsD &comp : [&] {
                 std::vector<PathsD> comps;
                 PolyTreeD tree;
                 ClipperD c(3);
                 c.AddSubject(closedPaths);
                 c.Execute(ClipType::Union, FillRule::EvenOdd, tree);
                 std::function<void(const PolyPathD &)> walk = [&](const PolyPathD &node) {
                     for (size_t i = 0; i < node.Count(); ++i) {
                         const PolyPathD *outer = node.Child(i);
                         PathsD cp{outer->Polygon()};
                         for (size_t k = 0; k < outer->Count(); ++k) {
                             cp.push_back(outer->Child(k)->Polygon());
                             walk(*outer->Child(k));
                         }
                         comps.push_back(std::move(cp));
                     }
                 };
                 walk(tree);
                 return comps;
             }()) {
            std::vector<Ring> rings;
            if (p.engraveStrategy == 3) {
                // Merkez çizgisi: içe ofsetler; V takımda derinlik = (uzaklık - uç yarıçapı) / tan(yarım açı)
                const double dstep = std::clamp(5 * tol, 0.02, std::max(0.02, step));  // çözünürlük: toleransın 5 katı
                for (int k = 0; k < 2000; ++k) {
                    const double dist = allowXY + (vTool ? r0 : R) + k * dstep;
                    PathsD off = InflatePaths(comp, -dist, JoinType::Round, EndType::Polygon, 2.0, 3);
                    if (off.empty()) break;
                    for (const PathD &o : off) {
                        Ring r = toRing(o, true);
                        r.maxD = vTool ? (dist - allowXY - r0) / ta : depth;
                        rings.push_back(std::move(r));
                    }
                }
                std::reverse(rings.begin(), rings.end());  // içten (derin) dışa
            } else {
                const double first = R + allowXY;
                PathsD off = InflatePaths(comp, -first, JoinType::Round, EndType::Polygon, 2.0, 3);
                if (off.empty()) op.warnings << QStringLiteral("Bir bölge takım için çok dar; atlandı.");
                std::vector<Ring> bnd;
                for (const PathD &o : off) bnd.push_back(toRing(o, true));
                if (p.engraveStrategy == 1) {
                    rings = bnd;
                } else {
                    // Zemin temizle: içten dışa ofset halkaları; sınır en son (dış formu işle: ayrıca son paso)
                    std::vector<Ring> inner;
                    for (int k = 1; k < 5000; ++k) {
                        PathsD o2 = InflatePaths(comp, -(first + k * step), JoinType::Round, EndType::Polygon, 2.0, 3);
                        if (o2.empty()) break;
                        for (const PathD &o : o2) inner.push_back(toRing(o, true));
                    }
                    for (size_t k = inner.size(); k-- > 0;) rings.push_back(inner[k]);
                    rings.insert(rings.end(), bnd.begin(), bnd.end());
                    if (p.engraveOuter) rings.insert(rings.end(), bnd.begin(), bnd.end());
                }
            }
            if (!rings.empty()) groups.push_back(std::move(rings));
        }
    }
    if (groups.empty()) {
        op.warnings << QStringLiteral("Gravür yolu çıkmadı.");
        return false;
    }
    // Sıra: en yakın bölge
    if (p.order == 0 && groups.size() > 1) {
        std::vector<std::vector<Ring>> out;
        std::vector<char> used(groups.size(), 0);
        QPointF pos = groups.front().front().pts.front();
        for (size_t n = 0; n < groups.size(); ++n) {
            size_t bi = 0;
            double bd = 1e300;
            for (size_t k = 0; k < groups.size(); ++k)
                if (!used[k] && hyp(pos, groups[k].front().pts.front()) < bd) bd = hyp(pos, groups[k].front().pts.front()), bi = k;
            used[bi] = 1;
            out.push_back(groups[bi]);
            pos = out.back().back().pts.back();
        }
        groups = std::move(out);
    }
    // Yansıtma: yüzey yüksekliği
    const bool project = p.engraveModel == 1;
    const bool haveMesh = ctx.mesh && !ctx.mesh->empty();
    if (project && !haveMesh) {
        op.warnings << QStringLiteral("Yansıtma için 3D model (STL) gerekli.");
        return false;
    }
    Grid g;
    if (haveMesh) {
        Operation tmp = op;
        tmp.p.resolution = project ? std::clamp(tol * 10, 0.05, 0.3) : 0.3;
        tmp.p.allowance = 0;
        if (!prepareGrid(tmp, ctx, tool, 0.05, 0.5, g, true)) return false;
    }
    const double modelBottom = ctx.model.valid ? ctx.model.min.z() : -1e9;
    auto surf = [&](QPointF q) { return g.cl.sample(q.x(), q.y()); };
    auto overhang = [&](QPointF q) {
        if (!p.clipOverhang) return false;
        if (project) return g.hm.sample(q.x(), q.y()) <= modelBottom + 0.01;
        return ctx.stock.valid && (q.x() < ctx.stock.min.x() || q.x() > ctx.stock.max.x() || q.y() < ctx.stock.min.y() || q.y() > ctx.stock.max.y());
    };
    auto densify = [&](const std::vector<QPointF> &v, bool closed) {
        if (!project && !p.clipOverhang) return v;
        std::vector<QPointF> o;
        const double st = project ? std::max(0.05, 0.5 * g.res) : 1.0;
        const size_t n = v.size(), segs = closed ? n : n - 1;
        for (size_t i = 0; i < segs; ++i) {
            const QPointF a = v[i], b = v[(i + 1) % n];
            const int m = std::max(1, static_cast<int>(std::ceil(hyp(a, b) / st)));
            for (int k = 0; k < m; ++k) o.push_back(a + (b - a) * (double(k) / m));
        }
        o.push_back(closed ? v.front() : v.back());
        return o;
    };
    std::vector<leadlink::Cut> all;
    int group = 0, clipped = 0;
    for (const auto &rings : groups) {
        double prevLv = 0;
        for (double lv : levels) {
            for (const Ring &r : rings) {
                std::vector<QPointF> xy = r.pts;
                if (r.closed && xy.size() > 2) xy.push_back(xy.front());
                xy = densify(xy, false);
                const double dd = r.maxD >= 0 ? std::min(lv, r.maxD) : lv;
                if (r.maxD >= 0 && r.maxD <= prevLv + 1e-9) continue;  // merkez çizgisi: bu halka önceki seviyede tamamlandı
                leadlink::Cut cur;
                cur.group = group;
                cur.away = r.away;
                double tz = -1e30;
                auto flush = [&]() {
                    if (cur.pts.size() >= 2) {
                        cur.topZ = std::max(tz, top);
                        all.push_back(cur);
                    }
                    cur.pts.clear();
                    tz = -1e30;
                };
                for (const QPointF &q : xy) {
                    if (overhang(q)) {
                        ++clipped;
                        flush();
                        continue;
                    }
                    const double base = project ? surf(q) : top;
                    const double z = base - dd + allowZ + p.zOffset;
                    tz = std::max(tz, base);
                    cur.pts.push_back(QVector3D(float(q.x()), float(q.y()), float(z)));
                }
                flush();
            }
            prevLv = lv;
        }
        ++group;
    }
    if (clipped > 0) op.warnings << QStringLiteral("Çıkıntıyı kırp: %1 nokta model / ham parça dışında kaldığı için işlenmedi.").arg(clipped);
    if (all.empty()) {
        op.warnings << QStringLiteral("Gravür yolu kalmadı.");
        return false;
    }
    const double stockTop = std::max<double>(ctx.stock.valid ? ctx.stock.max.z() : top, top);
    leadlink::Env e;
    e.safeTop = stockTop + p.safeZ;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = 0.1;
    e.passApproach = p.passApproach;
    e.stockTop = stockTop;
    if (haveMesh) e.linkTop = [&g, top](QPointF a, QPointF b) { return std::max(maxClAlong(g, a, b), top); };
    else e.linkTop = [top](QPointF, QPointF) { return top; };
    Toolpath out;
    leadlink::build(all, p, e, out);
    for (size_t i = 1; i < out.moves.size(); ++i) {
        Move &m = out.moves[i];
        if (m.type != Move::Rapid || m.p.z() >= e.stockTop + e.clearance - 1e-4) continue;
        const QVector3D a = out.moves[i - 1].p;
        const bool down = m.p.z() < a.z() - 1e-5f && std::abs(a.x() - m.p.x()) < 1e-4f && std::abs(a.y() - m.p.y()) < 1e-4f;
        m.type = down ? Move::Plunge : Move::Feed;
    }
    op.path.moves = std::move(out.moves);
    return !op.path.moves.empty();
}

// Ramer-Douglas-Peucker (3D): tolerans içinde sadeleştirme
static std::vector<QVector3D> rdp3(const std::vector<QVector3D> &v, double tol) {
    if (v.size() < 3) return v;
    std::vector<char> keep(v.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> st{{0, v.size() - 1}};
    while (!st.empty()) {
        const auto [a, b] = st.back();
        st.pop_back();
        if (b <= a + 1) continue;
        const QVector3D d = v[b] - v[a];
        const float len = d.length();
        double best = -1;
        size_t bi = a;
        for (size_t i = a + 1; i < b; ++i) {
            const double dev = len > 1e-9f ? QVector3D::crossProduct(v[i] - v[a], d).length() / len : (v[i] - v[a]).length();
            if (dev > best) best = dev, bi = i;
        }
        if (best > tol) {
            keep[bi] = 1;
            st.push_back({a, bi});
            st.push_back({bi, b});
        }
    }
    std::vector<QVector3D> o;
    for (size_t i = 0; i < v.size(); ++i)
        if (keep[i]) o.push_back(v[i]);
    return o;
}

// ---------------------------------------------------------------------------------------------
// Paralel işleme (EdgeCAM penceresi): verilen açıda tarama pasoları yüzeyi izler. Temas açısı, düzlemsel alanlar,
// derinlik sınırları ve pasoları, yukarı / aşağı kesim, çıkıntıyı kırp, uzatma, dik alanlarda çapraz pasolar, köşede yavaşla.
bool computeParallelEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    const double R = tool.diameter / 2.0;
    Grid g;
    {
        Operation tmp = op;
        tmp.p.resolution = std::clamp(R / 20.0, 0.05, 0.15);
        if (!p.offset3D) tmp.p.allowance = 0;  // pay düşeyde eklenir
        if (!prepareGrid(tmp, ctx, tool, 0.05, 0.15, g, true)) {
            op.warnings << tmp.warnings;
            return false;
        }
    }
    const HeightMap &cl = g.cl, &hm = g.hm;
    const double res = g.res;
    const double dz = p.offset3D ? 0.0 : p.allowance;
    const double gAllow = p.offset3D ? p.allowance : 0.0;
    const double tol = std::clamp(p.resolution, 0.001, 1.0);
    // Yan paso: talaş yüksekliği verilmişse ondan
    double step = std::max(res, tool.diameter * std::clamp(p.stepOverPct, 0.1, 100.0) / 100.0);
    if (p.scallopHeight > 1e-9) {
        const double rr = tool.type == ToolType::BallEndMill ? R : std::max(0.5, tool.cornerRadius);
        const double h = std::min(p.scallopHeight, rr);
        step = std::max(res, 2.0 * std::sqrt(std::max(0.0, 2.0 * rr * h - h * h)));
    }
    double x0 = ctx.model.min.x(), y0 = ctx.model.min.y(), x1 = ctx.model.max.x(), y1 = ctx.model.max.y();
    const double grow = p.ignoreOuter ? -R : (p.closeOpenPockets ? 0.0 : R);
    x0 -= grow, y0 -= grow, x1 += grow, y1 += grow;
    if (x1 <= x0 || y1 <= y0) {
        op.warnings << QStringLiteral("İşlenecek alan takım için çok küçük.");
        return false;
    }
    const double stockTop = ctx.stock.valid ? ctx.stock.max.z() : ctx.model.max.z();
    const double topLim = p.useStockTop ? 1e30 : p.topZ, botLim = p.limitBottom ? p.bottomZ : -1e30;
    const double modelBottom = ctx.model.min.z();
    auto slopeAt = [&](QPointF q) {
        const double d = res;
        const double gx = (cl.sample(q.x() + d, q.y()) - cl.sample(q.x() - d, q.y())) / (2 * d);
        const double gy = (cl.sample(q.x(), q.y() + d) - cl.sample(q.x(), q.y() - d)) / (2 * d);
        return std::atan(std::hypot(gx, gy)) * 180.0 / kPi;
    };
    auto inside = [&](QPointF q) {
        if (q.x() < x0 - 1e-9 || q.x() > x1 + 1e-9 || q.y() < y0 - 1e-9 || q.y() > y1 + 1e-9) return false;
        if (ctx.region && !regionContains(*ctx.region, q)) return false;
        if (p.clipOverhang && hm.sample(q.x(), q.y()) <= modelBottom + 0.01) return false;
        return true;
    };
    // Derinlik pasoları: ham parça üstünden aşağı; son seviye yüzeyin kendisi
    std::vector<double> lv;
    if (p.stepDown > 1e-9) {
        const double lo = std::max(botLim, double(ctx.model.min.z()));
        for (double z = stockTop - p.stepDown; z > lo + 1e-6; z -= p.stepDown) lv.push_back(z);
    }
    lv.push_back(-1e30);
    std::vector<leadlink::Cut> all;
    const double sp = p.maxPointDist > 1e-9 ? std::min(res, p.maxPointDist) : res;
    auto raster = [&](double angDeg, double minSlope, int groupBase) {
        const double a = angDeg * kPi / 180.0;
        const QPointF u(std::cos(a), std::sin(a)), v(-std::sin(a), std::cos(a));
        double umin = 1e300, umax = -1e300, vmin = 1e300, vmax = -1e300;
        for (QPointF c : {QPointF(x0, y0), QPointF(x1, y0), QPointF(x1, y1), QPointF(x0, y1)}) {
            const double cu = c.x() * u.x() + c.y() * u.y(), cv = c.x() * v.x() + c.y() * v.y();
            umin = std::min(umin, cu), umax = std::max(umax, cu), vmin = std::min(vmin, cv), vmax = std::max(vmax, cv);
        }
        std::vector<double> vs;
        for (double t = vmin; t <= vmax + 1e-9; t += step) vs.push_back(t);
        if (vs.empty() || vs.back() < vmax - 1e-6) vs.push_back(vmax);
        if (p.millStart == 1) std::reverse(vs.begin(), vs.end());
        const int ns = std::max(1, static_cast<int>(std::ceil((umax - umin) / sp)));
        for (size_t li = 0; li < lv.size(); ++li) {
            const double L = lv[li], prevL = li == 0 ? 1e30 : lv[li - 1];
            // Satırlar birbirinden bağımsız: paralel hesaplanır, sonra sırayla eklenir
            std::vector<std::vector<leadlink::Cut>> rows(vs.size());
            parallelFor(static_cast<int>(vs.size()), [&](int row) {
                const size_t k = static_cast<size_t>(row);
                const bool fwd = p.cutDir == 2 ? k % 2 == 0 : p.cutDir != 1;  // karışık: zikzak
                std::vector<QVector3D> pts;
                std::vector<char> ok;
                for (int s2 = 0; s2 <= ns; ++s2) {
                    const double t = fwd ? umin + (umax - umin) * s2 / ns : umax - (umax - umin) * s2 / ns;
                    const QPointF q = u * t + v * vs[k];
                    const double zc = cl.sample(q.x(), q.y()) + dz;
                    const double z = std::max(zc, L);
                    bool good = inside(q) && zc < prevL - 1e-6 && z <= topLim + 1e-6 && zc >= botLim - 1e-6;
                    if (good) {
                        const double sl = slopeAt(q);
                        if (sl < std::max(p.contactMin, minSlope) - 1e-9 || sl > p.contactMax + 1e-9) good = false;
                        if (p.excludeFlat && sl < 0.5) good = false;
                    }
                    pts.push_back(QVector3D(float(q.x()), float(q.y()), float(z)));
                    ok.push_back(good ? 1 : 0);
                }
                // Yukarı / aşağı kesim: hareket yönünde yükselen / alçalan parçalar
                if (p.upDown != 0)
                    for (size_t i = 0; i + 1 < pts.size(); ++i) {
                        const float d2 = pts[i + 1].z() - pts[i].z();
                        if ((p.upDown == 1 && d2 < -1e-4f) || (p.upDown == 2 && d2 > 1e-4f)) ok[i] = 0;
                    }
                size_t i = 0;
                while (i < pts.size()) {
                    if (!ok[i]) {
                        ++i;
                        continue;
                    }
                    size_t j = i;
                    while (j + 1 < pts.size() && ok[j + 1]) ++j;
                    if (j > i) {
                        leadlink::Cut c;
                        // Uzatma: koşu uçlarında hareket doğrultusunda, yüzeye girmeden
                        const QPointF dir = fwd ? u : -u;
                        auto ext = [&](const QVector3D &e, double Lx, double sgn) {
                            std::vector<QVector3D> o;
                            if (Lx <= 1e-9) return o;
                            const int m = std::max(1, static_cast<int>(std::ceil(Lx / sp)));
                            for (int q2 = 1; q2 <= m; ++q2) {
                                const QPointF q = QPointF(e.x(), e.y()) + dir * (sgn * Lx * q2 / m);
                                if (cl.sample(q.x(), q.y()) + dz > e.z() + 0.005) break;
                                o.push_back(QVector3D(float(q.x()), float(q.y()), e.z()));
                            }
                            return o;
                        };
                        std::vector<QVector3D> pre = ext(pts[i], p.startExt, -1.0);
                        for (size_t q2 = pre.size(); q2-- > 0;) c.pts.push_back(pre[q2]);
                        // tolerans içinde sadeleştir
                        std::vector<QVector3D> seg(pts.begin() + static_cast<long>(i), pts.begin() + static_cast<long>(j + 1));
                        std::vector<QVector3D> simp = rdp3(seg, tol);
                        // Kesin CL: ızgara ara değeri dik duvarlarda alçak kalır; noktalar düzeltilir, sapan aralara nokta eklenir
                        {
                            auto ez = [&](double x, double y) { return std::max(clAtPoint(hm, tool, gAllow, x, y) + dz, L); };
                            for (QVector3D &q2 : simp) q2.setZ(float(std::max<double>(q2.z(), ez(q2.x(), q2.y()))));
                            std::vector<QVector3D> r2{simp.front()};
                            std::function<void(const QVector3D &, const QVector3D &, int)> fill = [&](const QVector3D &a2, const QVector3D &b2, int d) {
                                QVector3D mq;
                                double ex = -1e30, zm = 0;
                                for (float t : {0.25f, 0.5f, 0.75f}) {
                                    const QVector3D c2 = a2 + (b2 - a2) * t;
                                    const double z2 = ez(c2.x(), c2.y());
                                    if (z2 - c2.z() > ex) ex = z2 - c2.z(), zm = z2, mq = c2;
                                }
                                if (d < 10 && ex > std::min(tol * 0.5, 0.01) && (b2 - a2).toVector2D().length() > 0.01f) {
                                    const QVector3D m2(mq.x(), mq.y(), float(zm));
                                    fill(a2, m2, d + 1);
                                    fill(m2, b2, d + 1);
                                } else
                                    r2.push_back(b2);
                            };
                            for (size_t q2 = 1; q2 < simp.size(); ++q2) fill(simp[q2 - 1], simp[q2], 0);
                            simp = std::move(r2);
                        }
                        if (p.maxPointDist > 1e-9) {  // nokta dağılımı: uzun parçalar bölünür
                            std::vector<QVector3D> d2{simp.front()};
                            for (size_t q2 = 1; q2 < simp.size(); ++q2) {
                                const int nn = std::max(1, static_cast<int>(std::ceil((simp[q2] - simp[q2 - 1]).length() / p.maxPointDist)));
                                for (int t = 1; t <= nn; ++t) d2.push_back(simp[q2 - 1] + (simp[q2] - simp[q2 - 1]) * (float(t) / nn));
                            }
                            simp = std::move(d2);
                        }
                        c.pts.insert(c.pts.end(), simp.begin(), simp.end());
                        std::vector<QVector3D> post = ext(pts[j], p.endExt, 1.0);
                        c.pts.insert(c.pts.end(), post.begin(), post.end());
                        double tz = -1e30;
                        for (const QVector3D &q2 : c.pts) tz = std::max<double>(tz, q2.z());
                        c.topZ = tz;
                        c.group = groupBase + static_cast<int>(li);
                        c.away = 1;
                        rows[k].push_back(std::move(c));
                    }
                    i = j + 1;
                }
            });
            for (std::vector<leadlink::Cut> &r : rows)
                for (leadlink::Cut &c : r) all.push_back(std::move(c));
        }
    };
    raster(p.angleDeg, 0.0, 0);
    if (p.steepCross) raster(p.angleDeg + 90.0, p.steepAngle, 1000);  // dik alanlarda çapraz pasolar
    if (all.empty()) {
        op.warnings << QStringLiteral("Bu ayarlarla işlenecek yüzey bulunamadı.");
        return false;
    }
    // Köşede yavaşla: 3D dönüş açısı keskin olan yerlerin çevresinde ilerleme düşer
    if (p.cornerSlow) {
        const double lim = std::clamp(p.cornerAngle, 1.0, 179.0) * kPi / 180.0;
        for (leadlink::Cut &c : all) {
            const size_t n = c.pts.size();
            c.pct.assign(n, 100.f);
            if (n < 3) continue;
            std::vector<double> s(n, 0);
            for (size_t i = 1; i < n; ++i) s[i] = s[i - 1] + (c.pts[i] - c.pts[i - 1]).length();
            std::vector<double> corners;
            for (size_t i = 1; i + 1 < n; ++i) {
                const QVector3D a = c.pts[i] - c.pts[i - 1], b = c.pts[i + 1] - c.pts[i];
                const float la = a.length(), lb = b.length();
                if (la < 1e-6f || lb < 1e-6f) continue;
                const double t = std::acos(std::clamp(double(QVector3D::dotProduct(a, b) / (la * lb)), -1.0, 1.0));
                if (kPi - t <= lim) corners.push_back(s[i]);
            }
            for (size_t i = 1; i < n; ++i)
                for (double cs : corners)
                    if (s[i] >= cs - p.cornerDist - 1e-9 && s[i - 1] <= cs + p.cornerDist + 1e-9) {
                        c.pct[i] = float(p.cornerFeedPct);
                        break;
                    }
        }
    }
    leadlink::Env e;
    e.safeTop = stockTop + p.safeZ;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = std::max(0.02, res);
    e.passApproach = p.passApproach;
    e.stockTop = stockTop;
    e.linkTop = [&g, dz](QPointF a, QPointF b) { return maxClAlong(g, a, b) + dz; };
    e.safe = [&cl, dz](const QVector3D &q) { return cl.sample(q.x(), q.y()) + dz <= q.z() + 0.005; };
    Toolpath out;
    leadlink::build(all, p, e, out);
    for (size_t i = 1; i < out.moves.size(); ++i) {
        Move &m = out.moves[i];
        if (m.type != Move::Rapid || m.p.z() >= e.stockTop + e.clearance - 1e-4) continue;
        const QVector3D a = out.moves[i - 1].p;
        const bool down = m.p.z() < a.z() - 1e-5f && std::abs(a.x() - m.p.x()) < 1e-4f && std::abs(a.y() - m.p.y()) < 1e-4f;
        m.type = down ? Move::Plunge : Move::Feed;
    }
    op.path.moves = std::move(out.moves);
    return !op.path.moves.empty();
}

// ---------------------------------------------------------------------------------------------
// Sabit aralıklı işleme (EdgeCAM penceresi): işlenecek alanın sınırından yüzey üzerinde (3D) ölçülen eş uzaklık
// halkaları. Uzaklık CL yüzeyinde 3D kenar boyuyla hesaplanır; dik duvarlarda da yan paso sabit kalır.
bool computeScallopEc(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    const double R = tool.diameter / 2.0;
    Grid g;
    {
        Operation tmp = op;
        tmp.p.resolution = std::clamp(R / 20.0, 0.05, 0.15);
        if (!p.offset3D) tmp.p.allowance = 0;
        if (!prepareGrid(tmp, ctx, tool, 0.05, 0.15, g, true)) {
            op.warnings << tmp.warnings;
            return false;
        }
    }
    const HeightMap &cl = g.cl, &hm = g.hm;
    const double res = g.res;
    const double dz = p.offset3D ? 0.0 : p.allowance;
    const double gAllow = p.offset3D ? p.allowance : 0.0;
    const double tol = std::clamp(p.resolution, 0.001, 1.0);
    double step = std::max(res, tool.diameter * std::clamp(p.stepOverPct, 0.1, 100.0) / 100.0);
    if (p.scallopHeight > 1e-9) {
        const double rr = tool.type == ToolType::BallEndMill ? R : std::max(0.5, tool.cornerRadius);
        const double h = std::min(p.scallopHeight, rr);
        step = std::max(res, 2.0 * std::sqrt(std::max(0.0, 2.0 * rr * h - h * h)));
    }
    double x0 = ctx.model.min.x(), y0 = ctx.model.min.y(), x1 = ctx.model.max.x(), y1 = ctx.model.max.y();
    const double grow = p.ignoreOuter ? -R : (p.closeOpenPockets ? 0.0 : R);
    x0 -= grow, y0 -= grow, x1 += grow, y1 += grow;
    const double stockTop = ctx.stock.valid ? ctx.stock.max.z() : ctx.model.max.z();
    const double topLim = p.useStockTop ? 1e30 : p.topZ, botLim = p.limitBottom ? p.bottomZ : -1e30;
    const double modelBottom = ctx.model.min.z();
    const int nx = cl.nx, ny = cl.ny;
    auto id = [nx](int i, int j) { return size_t(j) * nx + i; };
    // İşlenecek alan: düğüm maskesi
    std::vector<char> dom(size_t(nx) * ny, 0);
    long nDom = 0;
    for (int j = 1; j < ny - 1; ++j)
        for (int i = 1; i < nx - 1; ++i) {
            const double x = cl.xAt(i), y = cl.yAt(j);
            if (x < x0 - 1e-9 || x > x1 + 1e-9 || y < y0 - 1e-9 || y > y1 + 1e-9) continue;
            if (ctx.region && !regionContains(*ctx.region, QPointF(x, y))) continue;
            if (p.clipOverhang && hm.at(i, j) <= modelBottom + 0.01) continue;
            const double zc = cl.at(i, j) + dz;
            if (zc > topLim + 1e-6 || zc < botLim - 1e-6) continue;
            if (p.contactMin > 1e-9 || p.contactMax < 90 - 1e-9) {
                const double gx = (cl.at(i + 1, j) - cl.at(i - 1, j)) / (2 * res), gy = (cl.at(i, j + 1) - cl.at(i, j - 1)) / (2 * res);
                const double sl = std::atan(std::hypot(gx, gy)) * 180.0 / kPi;
                if (sl < p.contactMin - 1e-9 || sl > p.contactMax + 1e-9) continue;
            }
            dom[id(i, j)] = 1;
            ++nDom;
        }
    if (nDom < 4) {
        op.warnings << QStringLiteral("Bu ayarlarla işlenecek yüzey bulunamadı.");
        return false;
    }
    // Sınırdan yüzey üzerinde (3D) uzaklık: Dijkstra
    std::vector<double> dist(size_t(nx) * ny, -1.0);
    using QE = std::pair<double, size_t>;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> pq;
    for (int j = 1; j < ny - 1; ++j)
        for (int i = 1; i < nx - 1; ++i) {
            if (!dom[id(i, j)]) continue;
            if (!dom[id(i - 1, j)] || !dom[id(i + 1, j)] || !dom[id(i, j - 1)] || !dom[id(i, j + 1)]) {
                dist[id(i, j)] = 0;
                pq.push({0.0, id(i, j)});
            }
        }
    // 16 komşu (at hamlesi dahil): ızgara uzaklığının yön hatası %3'ün altında kalır
    static const int DI[16] = {1, -1, 0, 0, 1, 1, -1, -1, 2, 2, -2, -2, 1, 1, -1, -1}, DJ[16] = {0, 0, 1, -1, 1, -1, 1, -1, 1, -1, 1, -1, 2, -2, 2, -2};
    while (!pq.empty()) {
        const auto [d0, k] = pq.top();
        pq.pop();
        if (d0 > dist[k] + 1e-12) continue;
        const int i = int(k % nx), j = int(k / nx);
        for (int n = 0; n < 16; ++n) {
            const int ii = i + DI[n], jj = j + DJ[n];
            if (ii < 0 || jj < 0 || ii >= nx || jj >= ny) continue;
            const size_t kk = id(ii, jj);
            if (!dom[kk]) continue;
            if (n >= 8 && (!dom[id(i + DI[n] / 2, j + DJ[n] / 2)] || !dom[id(i + (DI[n] + (DI[n] > 0 ? 1 : -1)) / 2, j + (DJ[n] + (DJ[n] > 0 ? 1 : -1)) / 2)])) continue;  // köşe kesmesin
            const double h = res * std::hypot(double(DI[n]), double(DJ[n]));
            const double z2 = cl.at(ii, jj) - cl.at(i, j);
            const double nd = d0 + std::sqrt(h * h + z2 * z2);
            if (dist[kk] < 0 || nd < dist[kk] - 1e-12) {
                dist[kk] = nd;
                pq.push({nd, kk});
            }
        }
    }
    double dmax = 0;
    for (size_t k = 0; k < dist.size(); ++k)
        if (dom[k]) dmax = std::max(dmax, dist[k]);
    // Eş uzaklık eğrileri (marching squares): alan dışı düğümler -1
    auto contours = [&](double L) {
        auto F = [&](int i, int j) { return dom[id(i, j)] ? dist[id(i, j)] : -1.0; };
        // kenar kimliği: yatay (i,j)-(i+1,j) = 2*id, dikey (i,j)-(i,j+1) = 2*id+1
        std::unordered_map<size_t, QPointF> pos;
        std::unordered_map<size_t, std::vector<size_t>> adj;
        auto edgePt = [&](size_t eid) {
            auto it = pos.find(eid);
            if (it != pos.end()) return;
            const size_t k = eid / 2;
            const int i = int(k % nx), j = int(k / nx);
            const int i2 = (eid & 1) ? i : i + 1, j2 = (eid & 1) ? j + 1 : j;
            const double fa = F(i, j), fb = F(i2, j2);
            const double t = std::clamp((L - fa) / (fb - fa), 0.0, 1.0);
            pos[eid] = QPointF(cl.xAt(i) + (cl.xAt(i2) - cl.xAt(i)) * t, cl.yAt(j) + (cl.yAt(j2) - cl.yAt(j)) * t);
        };
        auto seg = [&](size_t a, size_t b) {
            edgePt(a), edgePt(b);
            adj[a].push_back(b);
            adj[b].push_back(a);
        };
        for (int j = 0; j < ny - 1; ++j)
            for (int i = 0; i < nx - 1; ++i) {
                const bool b0 = F(i, j) >= L, b1 = F(i + 1, j) >= L, b2 = F(i + 1, j + 1) >= L, b3 = F(i, j + 1) >= L;
                const int c = b0 | (b1 << 1) | (b2 << 2) | (b3 << 3);
                if (c == 0 || c == 15) continue;
                const size_t eB = 2 * id(i, j), eR = 2 * id(i + 1, j) + 1, eT = 2 * id(i, j + 1), eL = 2 * id(i, j) + 1;
                switch (c) {
                case 1: case 14: seg(eL, eB); break;
                case 2: case 13: seg(eB, eR); break;
                case 3: case 12: seg(eL, eR); break;
                case 4: case 11: seg(eR, eT); break;
                case 6: case 9: seg(eB, eT); break;
                case 7: case 8: seg(eL, eT); break;
                case 5: seg(eL, eT), seg(eB, eR); break;   // eyer: içerdekiler ayrı
                case 10: seg(eL, eB), seg(eR, eT); break;
                }
            }
        std::vector<std::vector<QPointF>> out;
        std::unordered_set<size_t> used;
        auto walk = [&](size_t start) {
            std::vector<QPointF> pl{pos[start]};
            used.insert(start);
            size_t prev = SIZE_MAX, cur = start;
            while (true) {
                size_t nxt = SIZE_MAX;
                for (size_t c2 : adj[cur])
                    if (c2 != prev && !used.count(c2)) { nxt = c2; break; }
                if (nxt == SIZE_MAX) {
                    for (size_t c2 : adj[cur])
                        if (c2 == start && c2 != prev && pl.size() > 2) { pl.push_back(pos[start]); break; }
                    break;
                }
                used.insert(nxt);
                pl.push_back(pos[nxt]);
                prev = cur, cur = nxt;
            }
            return pl;
        };
        for (auto &kv : adj)  // önce açık uçlar
            if (kv.second.size() == 1 && !used.count(kv.first)) {
                auto pl = walk(kv.first);
                if (pl.size() >= 2) out.push_back(std::move(pl));
            }
        for (auto &kv : adj)
            if (!used.count(kv.first)) {
                auto pl = walk(kv.first);
                if (pl.size() >= 3) out.push_back(std::move(pl));
            }
        return out;
    };
    std::vector<double> levels;
    for (double L = 0.5 * res; L < dmax; L += step) levels.push_back(L);
    if (p.passes > 0 && int(levels.size()) > p.passes) levels.resize(size_t(p.passes));
    if (p.insideOut) std::reverse(levels.begin(), levels.end());
    auto ez = [&](double x, double y) { return clAtPoint(hm, tool, gAllow, x, y) + dz; };
    std::vector<leadlink::Cut> all;
    QPointF cur(x0, y0);
    for (size_t li = 0; li < levels.size(); ++li) {
        if (ctx.progress && !ctx.progress(double(li) / levels.size())) return false;
        auto rings = contours(levels[li]);
        // yön: aynı yönlü = saat yönünün tersi (tırmanma), ters = saat yönü, karışık = halkadan halkaya değişir
        const bool ccw = p.cutDir == 1 ? false : p.cutDir == 2 ? (li % 2 == 0) : true;
        std::vector<char> taken(rings.size(), 0);
        for (size_t r = 0; r < rings.size(); ++r) {
            size_t bi = SIZE_MAX;
            double bd = 1e300;
            for (size_t q = 0; q < rings.size(); ++q) {
                if (taken[q]) continue;
                for (const QPointF &pt : rings[q]) {
                    const double d = hyp(pt, cur);
                    if (d < bd) bd = d, bi = q;
                }
            }
            if (bi == SIZE_MAX) break;
            taken[bi] = 1;
            std::vector<QPointF> ring = rings[bi];
            const bool closed = ring.size() > 3 && hyp(ring.front(), ring.back()) < 1e-9;
            double area = 0;
            for (size_t k = 0; k + 1 < ring.size(); ++k) area += ring[k].x() * ring[k + 1].y() - ring[k + 1].x() * ring[k].y();
            if (closed) {
                if ((area > 0) != ccw) std::reverse(ring.begin(), ring.end());
                ring.pop_back();
                size_t si = 0;
                double sd = 1e300;
                for (size_t k = 0; k < ring.size(); ++k)
                    if (hyp(ring[k], cur) < sd) sd = hyp(ring[k], cur), si = k;
                std::rotate(ring.begin(), ring.begin() + long(si), ring.end());
                ring.push_back(ring.front());
            } else if (hyp(ring.back(), cur) < hyp(ring.front(), cur)) {
                std::reverse(ring.begin(), ring.end());
            }
            std::vector<QVector3D> v;
            v.reserve(ring.size());
            for (const QPointF &q : ring) v.emplace_back(float(q.x()), float(q.y()), float(cl.sample(q.x(), q.y()) + dz));
            std::vector<QVector3D> simp = rdp3(v, tol);
            for (QVector3D &q2 : simp) q2.setZ(float(std::max<double>(q2.z(), ez(q2.x(), q2.y()))));
            std::vector<QVector3D> r2{simp.front()};
            std::function<void(const QVector3D &, const QVector3D &, int)> fill = [&](const QVector3D &a2, const QVector3D &b2, int d) {
                QVector3D mq;
                double ex = -1e30, zm = 0;
                for (float t : {0.25f, 0.5f, 0.75f}) {
                    const QVector3D c2 = a2 + (b2 - a2) * t;
                    const double z2 = ez(c2.x(), c2.y());
                    if (z2 - c2.z() > ex) ex = z2 - c2.z(), zm = z2, mq = c2;
                }
                if (d < 10 && ex > std::min(tol * 0.5, 0.01) && (b2 - a2).toVector2D().length() > 0.01f) {
                    const QVector3D m2(mq.x(), mq.y(), float(zm));
                    fill(a2, m2, d + 1);
                    fill(m2, b2, d + 1);
                } else
                    r2.push_back(b2);
            };
            for (size_t q2 = 1; q2 < simp.size(); ++q2) fill(simp[q2 - 1], simp[q2], 0);
            if (r2.size() < 2) continue;
            leadlink::Cut c;
            c.pts = std::move(r2);
            double tz = -1e30;
            for (const QVector3D &q2 : c.pts) tz = std::max<double>(tz, q2.z());
            c.topZ = tz;
            c.group = 0;
            c.away = ccw ? -1 : 1;
            cur = QPointF(c.pts.back().x(), c.pts.back().y());
            all.push_back(std::move(c));
        }
    }
    if (all.empty()) {
        op.warnings << QStringLiteral("Bu ayarlarla işlenecek yüzey bulunamadı.");
        return false;
    }
    leadlink::Env e;
    e.safeTop = stockTop + p.safeZ;
    e.clearance = std::max(0.05, p.approachDist);
    e.res = std::max(0.02, res);
    e.passApproach = p.passApproach;
    e.stockTop = stockTop;
    e.linkTop = [&g, dz](QPointF a, QPointF b) { return maxClAlong(g, a, b) + dz; };
    e.safe = [&cl, dz](const QVector3D &q) { return cl.sample(q.x(), q.y()) + dz <= q.z() + 0.005; };
    Toolpath out;
    leadlink::build(all, p, e, out);
    for (size_t i = 1; i < out.moves.size(); ++i) {
        Move &m = out.moves[i];
        if (m.type != Move::Rapid || m.p.z() >= e.stockTop + e.clearance - 1e-4) continue;
        const QVector3D a = out.moves[i - 1].p;
        const bool down = m.p.z() < a.z() - 1e-5f && std::abs(a.x() - m.p.x()) < 1e-4f && std::abs(a.y() - m.p.y()) < 1e-4f;
        m.type = down ? Move::Plunge : Move::Feed;
    }
    op.path.moves = std::move(out.moves);
    return !op.path.moves.empty();
}

// ---------------------------------------------------------------------------------------------
// Köşe temizleme: küçük küre uçlu takımın iki yüzeye birden değdiği iç köşe çizgilerini (kalem yolu) izler
bool computeCornerClean(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (tool.diameter > 8.0) op.warnings << QStringLiteral("Köşe temizleme için küçük çaplı (≤6 mm) küre uçlu takım önerilir.");
    // Artık köşe (Kütük Tipi = önceki takımın bıraktığı): köşe çizgisi büyük (önceki) takımın iki yüzeye değdiği yerden
    // bulunur, bu takım o çizginin çevresindeki bandı pasolarla alır
    const Tool *ref = (p.stockType == 1 && ctx.tools) ? ctx.tools->find(p.refToolNumber) : nullptr;
    const bool restCorner = ref && ref->diameter > tool.diameter + 0.1;
    if (p.stockType == 1 && ref && !restCorner)
        op.warnings << QStringLiteral("Önceki takım (T%1) bu takımdan büyük değil: yalnız köşe çizgisi işlenir.").arg(ref->number);
    const Tool &det = restCorner ? *ref : tool;
    Grid g;
    Operation tmp = op;
    tmp.p.allowance = 0;
    if (!prepareGrid(tmp, ctx, det, 0.05, 0.5, g, false)) {
        op.warnings << tmp.warnings;
        return false;
    }
    const HeightMap &hm = g.hm, &cl0 = g.cl;  // payı olmayan CL: temas tespiti için
    const double R = g.R, res = g.res;
    const double tol = std::max(0.03, 0.4 * res);
    const int NAZ = 24;
    const double rhoSet[3] = {0.45 * R, 0.75 * R, 0.97 * R};
    // Örnek noktaları ve takım yükselmeleri bir kez hesaplanır (hücre başına sin/cos ve profil hesabı yok)
    double ox[NAZ][3], oy[NAZ][3], up[3];
    for (int r = 0; r < 3; ++r) up[r] = toolUp(det, rhoSet[r]);
    for (int a = 0; a < NAZ; ++a)
        for (int r = 0; r < 3; ++r) {
            ox[a][r] = rhoSet[r] * std::cos(2 * kPi * a / NAZ);
            oy[a][r] = rhoSet[r] * std::sin(2 * kPi * a / NAZ);
        }
    std::vector<unsigned char> mask(size_t(hm.nx) * hm.ny, 0);
    std::atomic<long> hits{0};
    std::atomic<bool> cancelled{false};
    std::atomic<int> rowsDone{0};
    auto rowWork = [&](int j) {
        long rowHits = 0;
        for (int i = 1; i < hm.nx - 1; ++i) {
            const double x = hm.xAt(i), y = hm.yAt(j);
            if (x < ctx.model.min.x() || x > ctx.model.max.x() || y < ctx.model.min.y() || y > ctx.model.max.y()) continue;
            if (!pointInRegion(ctx, x, y)) continue;
            const double z = cl0.at(i, j);
            if (z <= ctx.model.min.z() + 0.01) continue;
            const bool tip = std::abs(hm.at(i, j) - z) < tol;
            bool contact[NAZ];
            int nc = 0;
            for (int a = 0; a < NAZ; ++a) {
                contact[a] = false;
                for (int r = 0; r < 3; ++r) {
                    const double h = hm.sample(x + ox[a][r], y + oy[a][r]);
                    if (std::abs(h - (z + up[r])) < tol) {
                        contact[a] = true;
                        break;
                    }
                }
                nc += contact[a];
            }
            bool crease = false;
            if (tip && nc >= 1) crease = true;
            else if (nc >= 2) {
                // en az 100° ayrık iki temas yönü
                for (int a = 0; a < NAZ && !crease; ++a)
                    if (contact[a])
                        for (int c2 = 0; c2 < NAZ; ++c2) {
                            const int d = std::min((c2 - a + NAZ) % NAZ, (a - c2 + NAZ) % NAZ);
                            if (contact[c2] && d * 360.0 / NAZ >= 100.0) {
                                crease = true;
                                break;
                            }
                        }
            }
            if (crease) {
                mask[size_t(j) * hm.nx + i] = 1;
                ++rowHits;
            }
        }
        hits += rowHits;
    };
    {
        // Satırlar iş parçacıklarına dağıtılır (hücreler birbirinden bağımsız)
        const int threads = std::max(1u, std::thread::hardware_concurrency());
        std::atomic<int> next{1};
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t)
            pool.emplace_back([&, t] {
                for (int j = next++; j < hm.ny - 1 && !cancelled; j = next++) {
                    rowWork(j);
                    const int d = ++rowsDone;
                    if (t == 0 && ctx.progress && !ctx.progress(0.5 * d / hm.ny)) cancelled = true;
                }
            });
        for (auto &th : pool) th.join();
    }
    if (cancelled) return false;
    if (hits == 0) {
        op.warnings << QStringLiteral("Bu takımla iç köşe bulunamadı.");
        return false;
    }
    thin(mask, hm.nx, hm.ny);
    // İskeleti zincirlere ayır
    std::vector<unsigned char> seen(mask.size(), 0);
    auto nb = [&](int i, int j, std::vector<std::pair<int, int>> &out) {
        out.clear();
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di) {
                if (!di && !dj) continue;
                const int ii = i + di, jj = j + dj;
                if (ii >= 0 && jj >= 0 && ii < hm.nx && jj < hm.ny && mask[size_t(jj) * hm.nx + ii]) out.push_back({ii, jj});
            }
    };
    std::vector<std::vector<QPointF>> chains;
    std::vector<std::pair<int, int>> nbs;
    auto walk = [&](int si, int sj) {
        std::vector<QPointF> ch;
        int i = si, j = sj;
        while (true) {
            seen[size_t(j) * hm.nx + i] = 1;
            ch.push_back(QPointF(hm.xAt(i), hm.yAt(j)));
            nb(i, j, nbs);
            int bi = -1, bj = -1;
            double best = 1e9;
            for (auto [ni, nj] : nbs) {
                if (seen[size_t(nj) * hm.nx + ni]) continue;
                const double d = std::hypot(ni - i, nj - j);
                if (d < best) {
                    best = d;
                    bi = ni;
                    bj = nj;
                }
            }
            if (bi < 0) break;
            i = bi;
            j = bj;
        }
        if (ch.size() >= 2) chains.push_back(std::move(ch));
    };
    for (int pass = 0; pass < 2; ++pass)
        for (int j = 0; j < hm.ny; ++j)
            for (int i = 0; i < hm.nx; ++i) {
                if (!mask[size_t(j) * hm.nx + i] || seen[size_t(j) * hm.nx + i]) continue;
                nb(i, j, nbs);
                int free = 0;
                for (auto [ni, nj] : nbs) free += !seen[size_t(nj) * hm.nx + ni];
                if (pass == 0 && free > 1) continue;  // önce uç noktalardan başla
                walk(i, j);
            }
    // Kısa zincirleri at
    std::vector<std::vector<QPointF>> keep;
    for (auto &c : chains) {
        double L = 0;
        for (size_t k = 1; k < c.size(); ++k) L += hyp(c[k - 1], c[k]);
        if (L >= std::max(2.0, tool.diameter)) keep.push_back(std::move(c));
    }
    if (keep.empty()) {
        op.warnings << QStringLiteral("Köşe çizgisi bulunamadı (çözünürlüğü küçültmeyi deneyin).");
        return false;
    }
    PB b{op.path, ctx.stock.max.z() + p.safeZ};
    QPointF at = keep.front().front();
    // Artık köşe: dıştan içe eş aralıklı bant pasoları (ortak ayarlar artık malzeme olmayan yerleri ayrıca süzer)
    if (restCorner) {
        const double band = (det.diameter - tool.diameter) / 2.0;
        const double step = std::max(0.05, tool.diameter * std::clamp(p.stepOverPct, 1.0, 100.0) / 100.0);
        PathsD open;
        for (const auto &c : keep) open.push_back(toPath(c));
        const int n = std::min(200, static_cast<int>(std::ceil(band / step)));
        int rings = 0;
        for (int k = n; k >= 1; --k) {
            const PathsD off = InflatePaths(open, band * k / n, JoinType::Round, EndType::Round, 2.0, 3);
            for (const PathD &o : off) {
                std::vector<QPointF> r = fromPath(o);
                if (r.size() < 3) continue;
                if ((Area(o) > 0) != p.climb) std::reverse(r.begin(), r.end());
                r.push_back(r.front());
                traceOnSurface(b, ctx, g, tool, p, densify(r, false, std::max(0.1, res)));
                at = r.back();
                ++rings;
            }
        }
        op.path.notes << QStringLiteral("Artık köşe: T%1 (Ø%2) sonrası %3 bant pasosu").arg(ref->number).arg(ref->diameter).arg(rings);
    }
    std::vector<bool> used(keep.size(), false);
    for (size_t n = 0; n < keep.size(); ++n) {
        size_t best = 0;
        bool rev = false;
        double bd = 1e300;
        for (size_t k = 0; k < keep.size(); ++k) {
            if (used[k]) continue;
            const double d1 = hyp(at, keep[k].front()), d2 = hyp(at, keep[k].back());
            if (d1 < bd) { bd = d1; best = k; rev = false; }
            if (d2 < bd) { bd = d2; best = k; rev = true; }
        }
        used[best] = true;
        if (rev) std::reverse(keep[best].begin(), keep[best].end());
        // Bir hücre aralığı yerine yola uygun sıklıkta nokta kullan; Z kesin CL (paylı)
        traceOnSurface(b, ctx, g, tool, p, keep[best]);
        at = keep[best].back();
    }
    b.retract();
    return !op.path.empty();
}

// ---------------------------------------------------------------------------------------------
// Sabit aralıklı: parça (veya seçili bölge) siluetinin içe doğru eş aralıklı ofsetleri yüzeye yansıtılır
bool computeScallop(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    Grid g;
    if (!prepareGrid(op, ctx, tool, 0.05, 1.0, g, false)) return false;
    PathsD outline;
    if (ctx.region && !ctx.region->empty()) {
        for (const auto &r : *ctx.region) outline.push_back(toPath(r));
        outline = Union(outline, FillRule::EvenOdd, 4);
    } else {
        outline = silhouette(*ctx.mesh);
    }
    if (outline.empty()) {
        op.warnings << QStringLiteral("Parça sınırı bulunamadı.");
        return false;
    }
    const double step = std::max(0.05, tool.diameter * p.stepOverPct / 100.0);
    std::vector<std::vector<std::vector<QPointF>>> byPass;  // pas -> halkalar
    const int maxPass = p.passes > 0 ? p.passes : 100000;
    for (int k = 0; k < maxPass; ++k) {
        PathsD off = InflatePaths(outline, -k * step, JoinType::Round, EndType::Polygon, 2.0, 3);
        if (off.empty()) break;
        std::vector<std::vector<QPointF>> rings;
        for (const PathD &o : off) {
            std::vector<QPointF> r = fromPath(o);
            if (r.size() < 3) continue;
            if ((Area(o) > 0) != p.climb) std::reverse(r.begin(), r.end());
            rings.push_back(std::move(r));
        }
        if (rings.empty()) break;
        byPass.push_back(std::move(rings));
        if (k > 2000) break;
    }
    if (byPass.empty()) return false;
    if (p.insideOut) std::reverse(byPass.begin(), byPass.end());
    PB b{op.path, ctx.stock.max.z() + p.safeZ};
    size_t done = 0;
    for (auto &rings : byPass) {
        if (ctx.progress && !ctx.progress(double(done++) / byPass.size())) return false;
        for (auto &ring : rings) {
            // Halkayı mevcut konuma en yakın noktadan başlat
            if (b.has) {
                size_t bi = 0;
                double bd = 1e300;
                for (size_t i = 0; i < ring.size(); ++i) {
                    const double d = hyp(ring[i], QPointF(b.cur.x(), b.cur.y()));
                    if (d < bd) { bd = d; bi = i; }
                }
                std::rotate(ring.begin(), ring.begin() + long(bi), ring.end());
            }
            ring.push_back(ring.front());
            traceOnSurface(b, ctx, g, tool, p, densify(ring, false, std::max(0.1, g.res)));
        }
    }
    b.retract();
    return !op.path.empty();
}

// ---------------------------------------------------------------------------------------------
// Çürüterek kaba işleme: takım ızgara noktalarında dik dalarak malzemeyi kaldırır (derin ve dar kaba işlemede)
bool computePlungeRough(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (tool.type == ToolType::BallEndMill || isHoleTool(tool.type))
        op.warnings << QStringLiteral("Çürüterek kaba işleme için düz veya köşe radyuslu parmak freze (merkez kesen) kullanın.");
    Grid g;
    if (!prepareGrid(op, ctx, tool, 0.1, 2.0, g, true)) return false;
    const double R = g.R;
    const double pitch = std::max(0.5, tool.diameter * p.stepOverPct / 100.0);
    const double top = ctx.stock.max.z();
    const double x0 = ctx.stock.min.x() + 0.5 * R, x1 = ctx.stock.max.x() - 0.5 * R;
    const double y0 = ctx.stock.min.y() + 0.5 * R, y1 = ctx.stock.max.y() - 0.5 * R;
    PB b{op.path, top + p.safeZ};
    bool dir = true;
    int row = 0;
    const int rows = std::max(1, static_cast<int>(std::ceil((y1 - y0) / pitch)) + 1);
    for (double y = y0; y <= y1 + 1e-9; y += pitch, ++row) {
        if (ctx.progress && !ctx.progress(double(row) / rows)) return false;
        std::vector<double> xs;
        for (double x = x0; x <= x1 + 1e-9; x += pitch) xs.push_back(x);
        if (!dir) std::reverse(xs.begin(), xs.end());
        for (double x : xs) {
            if (!pointInRegion(ctx, x, y)) continue;
            const double zt = std::max(g.cl.sample(x, y), double(ctx.model.min.z()));
            if (zt >= top - 0.01) continue;  // kaldırılacak malzeme yok
            b.rapidAbove(x, y);
            b.rapid(x, y, top + std::max(0.05, p.approachDist));
            // Gagalama: her pasoda dik dal, talaş kırmak için kısa geri çekil
            double z = top;
            while (z > zt + 1e-6) {
                const double zn = std::max(zt, z - std::max(0.5, p.stepDown));
                b.plunge(x, y, zn);
                if (zn > zt + 1e-6) b.rapid(x, y, zn + 0.5);
                z = zn;
            }
            b.rapid(x, y, top + std::max(0.05, p.approachDist));
        }
        dir = !dir;
    }
    b.retract();
    if (op.path.empty()) {
        op.warnings << QStringLiteral("Kaldırılacak malzeme bulunamadı.");
        return false;
    }
    op.warnings << QStringLiteral("Dalma izleri arasında tepecikler kalır; ardından Z-seviye veya artık işleme önerilir.");
    return true;
}

// ---------------------------------------------------------------------------------------------
// Diş açma: dairesel delikte helis frezeleme. Takım merkezi dişin üstünden altına doğru yükselen helis çizer.
bool computeThreadMill(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Diş açmak için DXF'ten daire veya modelden delik unsuru seçin.");
        return false;
    }
    if (p.threadPitch <= 0.05) {
        op.warnings << QStringLiteral("Diş adımı geçersiz.");
        return false;
    }
    const double rPath = p.threadInternal ? (p.threadDia - tool.diameter) / 2.0 : (p.threadDia + tool.diameter) / 2.0;
    if (rPath <= 0.05) {
        op.warnings << QStringLiteral("Takım (Ø%1), Ø%2 diş için çok büyük.").arg(tool.diameter).arg(p.threadDia);
        return false;
    }
    if (tool.type != ToolType::ThreadMill && tool.type != ToolType::FlatEndMill && tool.type != ToolType::BullNose)
        op.warnings << QStringLiteral("Diş frezesi veya düz parmak freze seçin.");
    const double zb = p.bottomZ, zt = p.topZ;
    if (zt <= zb) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    PB b{op.path, ctx.stock.max.z() + p.safeZ};
    const int perTurn = 90;
    std::vector<double> radii;
    if (p.allowance > 0.01 && p.allowance < rPath * 0.5) radii.push_back(p.threadInternal ? rPath - p.allowance : rPath + p.allowance);
    radii.push_back(rPath);
    int done = 0;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        if (!pl.isCircle) {
            op.warnings << QStringLiteral("Daire olmayan eleman atlandı: %1").arg(pl.describe());
            continue;
        }
        if (p.threadInternal && tool.diameter >= pl.diameter - 0.05) {
            op.warnings << QStringLiteral("Takım Ø%1 deliğe (Ø%2) sığmıyor.").arg(tool.diameter).arg(pl.diameter);
            continue;
        }
        const double cx = pl.center.x(), cy = pl.center.y();
        const int starts = std::clamp(p.threadStarts, 1, 12);
        const double lead = p.threadPitch * starts;  // çok ağızlı dişte bir turda ilerleme
        for (double r : radii)
        for (int st = 0; st < starts; ++st) {
            const double sgn = p.climb ? 1.0 : -1.0;  // tırmanma: saat yönünün tersi, yukarı doğru
            // Her ağız 360/n derece kaydırılmış aynı helis: noktalar merkez etrafında döndürülür
            const double phi = 2 * kPi * st / starts, cph = std::cos(phi), sph = std::sin(phi);
            auto feedR = [&](double x, double y, double z) {
                const double dx = x - cx, dy = y - cy;
                b.feed(cx + cph * dx - sph * dy, cy + sph * dx + cph * dy, z);
            };
            b.rapidAbove(cx, cy);
            b.rapid(cx, cy, zt + std::max(0.05, p.approachDist));
            b.plunge(cx, cy, zb);
            // Yarım daire ile girişte takım yarıçapa gelir (yan yüke yumuşak giriş)
            const int ent = 24;
            for (int k = 1; k <= ent; ++k) {
                const double a = kPi * k / ent;  // 0..π
                feedR(cx + (r / 2) * (1 - std::cos(a)), cy + sgn * (r / 2) * std::sin(a), zb);
            }
            // Girişin sonu (cx + r, cy) noktasıdır
            const int turns = std::max(1, static_cast<int>(std::ceil((zt - zb) / lead)));
            const int steps = turns * perTurn;
            for (int k = 1; k <= steps; ++k) {
                const double a = 2 * kPi * k / perTurn;
                const double z = std::min(zt, zb + lead * (double(k) / perTurn));
                feedR(cx + r * std::cos(sgn * a), cy + r * std::sin(sgn * a), z);
            }
            // Çıkış: yarım daire ile merkeze
            const double zend = b.cur.z();
            const double a0 = sgn * 2 * kPi * (steps % perTurn) / perTurn;
            for (int k = 1; k <= ent; ++k) {
                const double a = kPi * k / ent;
                const QPointF center(cx + r * std::cos(a0) / 2, cy + r * std::sin(a0) / 2);
                const double ang = std::atan2(r * std::sin(a0) / -2, r * std::cos(a0) / -2) + sgn * a;
                feedR(center.x() + (r / 2) * std::cos(ang), center.y() + (r / 2) * std::sin(ang), zend);
            }
            b.feed(cx, cy, zend);
            b.rapid(cx, cy, zt + std::max(0.05, p.approachDist));
        }
        ++done;
    }
    b.retract();
    return done > 0;
}

// ---------------------------------------------------------------------------------------------
// Yansıtma stratejileri: 2B eğriler (veya bunlardan türetilen pasolar) modelin yüzeyine yansıtılır
bool computeProjected(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    Grid g;
    if (!prepareGrid(op, ctx, tool, 0.05, 1.0, g, false)) return false;
    if (tool.type != ToolType::BallEndMill && tool.type != ToolType::BullNose)
        op.warnings << QStringLiteral("Yansıtmada küre uçlu takım önerilir.");
    std::vector<const Polyline2D *> curves;
    if (ctx.drawing)
        for (int gi : p.geometry)
            if (gi >= 0 && gi < static_cast<int>(ctx.drawing->items.size())) curves.push_back(&ctx.drawing->items[static_cast<size_t>(gi)]);
    const double step = std::max(0.05, tool.diameter * p.stepOverPct / 100.0);
    const double dens = std::max(0.1, g.res);
    std::vector<std::vector<QPointF>> paths;

    if (op.type == OpType::ProjectCurve) {
        if (curves.empty()) {
            op.warnings << QStringLiteral("Yansıtılacak eğriyi DXF çiziminden (veya unsurdan) seçin.");
            return false;
        }
        for (const Polyline2D *c : curves) paths.push_back(densify(c->pts, c->closed, dens));
    } else if (op.type == OpType::ProjectBoundary) {
        PathsD src;
        for (const Polyline2D *c : curves)
            if (c->closed) src.push_back(toPath(c->pts));
        if (src.empty()) {
            if (!ctx.mesh) return false;
            src = silhouette(*ctx.mesh);
            op.warnings << QStringLiteral("Kapalı eğri seçilmedi: parçanın dış sınırı kullanıldı.");
        }
        const int maxPass = p.passes > 0 ? p.passes : 100000;
        std::vector<std::vector<std::vector<QPointF>>> byPass;
        for (int k = 0; k < maxPass && k < 2000; ++k) {
            PathsD off = InflatePaths(src, -k * step, JoinType::Round, EndType::Polygon, 2.0, 3);
            if (off.empty()) break;
            std::vector<std::vector<QPointF>> rings;
            for (const PathD &o : off) {
                auto r = fromPath(o);
                if (r.size() < 3) continue;
                if ((Area(o) > 0) != p.climb) std::reverse(r.begin(), r.end());
                r.push_back(r.front());
                rings.push_back(densify(r, false, dens));
            }
            if (rings.empty()) break;
            byPass.push_back(std::move(rings));
        }
        if (p.insideOut) std::reverse(byPass.begin(), byPass.end());
        for (auto &rs : byPass)
            for (auto &r : rs) paths.push_back(std::move(r));
    } else if (op.type == OpType::ProjectFlow) {
        if (curves.size() < 2) {
            op.warnings << QStringLiteral("İki eğri seçin: pasolar bu iki eğri arasında akar.");
            return false;
        }
        auto resample = [&](const Polyline2D &c, int n) {
            std::vector<QPointF> pts = c.pts;
            if (c.closed) pts.push_back(pts.front());
            std::vector<double> cum(pts.size(), 0);
            for (size_t i = 1; i < pts.size(); ++i) cum[i] = cum[i - 1] + hyp(pts[i - 1], pts[i]);
            std::vector<QPointF> out;
            for (int k = 0; k < n; ++k) {
                const double s = cum.back() * k / (n - 1);
                size_t i = std::upper_bound(cum.begin(), cum.end(), s) - cum.begin();
                i = std::clamp<size_t>(i, 1, pts.size() - 1);
                const double u = (s - cum[i - 1]) / std::max(1e-9, cum[i] - cum[i - 1]);
                out.push_back(pts[i - 1] + (pts[i] - pts[i - 1]) * u);
            }
            return out;
        };
        const Polyline2D &A = *curves[0], &B = *curves[1];
        double LA = 0, LB = 0;
        for (size_t i = 1; i < A.pts.size(); ++i) LA += hyp(A.pts[i - 1], A.pts[i]);
        for (size_t i = 1; i < B.pts.size(); ++i) LB += hyp(B.pts[i - 1], B.pts[i]);
        const int n = std::max(20, static_cast<int>(std::max(LA, LB) / dens));
        const auto pa = resample(A, n), pb = resample(B, n);
        double dmax = 0;
        for (int k = 0; k < n; ++k) dmax = std::max(dmax, hyp(pa[size_t(k)], pb[size_t(k)]));
        const int passes = p.passes > 0 ? p.passes : std::max(1, static_cast<int>(std::ceil(dmax / step)));
        bool flip = false;
        for (int k = 0; k <= passes; ++k) {
            const double t = double(k) / passes;
            std::vector<QPointF> path;
            for (int m = 0; m < n; ++m) path.push_back(pa[size_t(m)] * (1 - t) + pb[size_t(m)] * t);
            if (flip) std::reverse(path.begin(), path.end());
            flip = !flip;
            paths.push_back(std::move(path));
        }
    } else {  // ProjectCircular
        QPointF c = ctx.model.valid ? QPointF((ctx.model.min.x() + ctx.model.max.x()) / 2, (ctx.model.min.y() + ctx.model.max.y()) / 2) : QPointF();
        double rmax = ctx.model.valid ? std::min(ctx.model.size().x(), ctx.model.size().y()) / 2.0 : 20.0;
        for (const Polyline2D *pl : curves)
            if (pl->isCircle) {
                c = pl->center;
                rmax = pl->diameter / 2.0;
                break;
            }
        const int maxPass = p.passes > 0 ? p.passes : static_cast<int>(std::ceil(rmax / step));
        std::vector<std::vector<QPointF>> rings;
        for (int k = 1; k <= maxPass; ++k) {
            const double r = std::min(rmax, k * step);
            std::vector<QPointF> ring;
            const int nseg = std::max(24, static_cast<int>(2 * kPi * r / dens));
            for (int s = 0; s <= nseg; ++s) {
                const double a = 2 * kPi * s / nseg * (p.climb ? 1 : -1);
                ring.push_back(QPointF(c.x() + r * std::cos(a), c.y() + r * std::sin(a)));
            }
            rings.push_back(std::move(ring));
        }
        if (p.insideOut == false) std::reverse(rings.begin(), rings.end());  // varsayılan: dıştan içe
        paths = std::move(rings);
    }
    if (paths.empty()) return false;
    PB b{op.path, ctx.stock.max.z() + p.safeZ};
    size_t k = 0;
    for (auto &path : paths) {
        if (ctx.progress && !ctx.progress(double(k++) / paths.size())) return false;
        // Model sınırı dışında kalan noktalar CL yüzeyini aşmaz; yine de sınır içinde tut
        traceOnSurface(b, ctx, g, tool, p, path);
    }
    b.retract();
    return !op.path.empty();
}

// ---------------------------------------------------------------------------------------------
// Yazı: yazı tipinin ana hatları düz yüzeye (topZ) belirtilen derinlikte kazınır
bool computeTextEngrave(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (p.text.trimmed().isEmpty()) {
        op.warnings << QStringLiteral("Yazı boş.");
        return false;
    }
    if (!QGuiApplication::instance()) {
        op.warnings << QStringLiteral("Yazı için yazı tipi sistemi kullanılamıyor.");
        return false;
    }
    if (p.topZ <= p.bottomZ) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    QFont f(p.textFont);
    f.setPixelSize(200);
    QPainterPath path;
    path.addText(0, 0, f, p.text);
    const double cap = QFontMetricsF(f).capHeight();
    const double s = cap > 1 ? p.textHeight / cap : p.textHeight / 150.0;
    QTransform tr;
    tr.translate(p.textX, p.textY);
    tr.rotate(p.textAngle);
    tr.scale(s, -s);  // ekran Y aşağı, CNC Y yukarı
    const QList<QPolygonF> polys = path.toSubpathPolygons(tr);
    if (polys.isEmpty()) {
        op.warnings << QStringLiteral("Yazıdan çizgi üretilemedi (yazı tipi bulunamadı).");
        return false;
    }
    std::vector<double> zs;
    {
        const double depth = p.topZ - p.bottomZ;
        const int n = std::max(1, static_cast<int>(std::ceil(depth / std::max(0.05, p.stepDown) - 1e-9)));
        for (int k = 1; k <= n; ++k) zs.push_back(p.topZ - depth * k / n);
    }
    PB b{op.path, ctx.stock.max.z() + p.safeZ};
    for (const QPolygonF &pg : polys) {
        if (pg.size() < 2) continue;
        b.rapidAbove(pg.front().x(), pg.front().y());
        b.rapid(pg.front().x(), pg.front().y(), std::max(p.topZ, double(ctx.stock.max.z())) + std::max(0.05, p.approachDist));
        for (double z : zs) {
            b.plunge(pg.front().x(), pg.front().y(), z);
            for (int i = 1; i < pg.size(); ++i) b.feed(pg[i].x(), pg[i].y(), z);
            b.feed(pg.front().x(), pg.front().y(), z);
        }
    }
    b.retract();
    Q_UNUSED(tool)
    return !op.path.empty();
}
