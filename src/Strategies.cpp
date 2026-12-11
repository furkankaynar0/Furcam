#include "Strategies.h"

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
#include <cmath>
#include <functional>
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
// Köşe temizleme: küçük küre uçlu takımın iki yüzeye birden değdiği iç köşe çizgilerini (kalem yolu) izler
bool computeCornerClean(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (tool.diameter > 8.0) op.warnings << QStringLiteral("Köşe temizleme için küçük çaplı (≤6 mm) küre uçlu takım önerilir.");
    Grid g;
    Operation tmp = op;
    tmp.p.allowance = 0;
    if (!prepareGrid(tmp, ctx, tool, 0.05, 0.5, g, false)) {
        op.warnings << tmp.warnings;
        return false;
    }
    const HeightMap &hm = g.hm, &cl0 = g.cl;  // payı olmayan CL: temas tespiti için
    const double R = g.R, res = g.res;
    const double tol = std::max(0.03, 0.4 * res);
    const int NAZ = 24;
    const double rhoSet[3] = {0.45 * R, 0.75 * R, 0.97 * R};
    std::vector<unsigned char> mask(size_t(hm.nx) * hm.ny, 0);
    long hits = 0;
    for (int j = 1; j < hm.ny - 1; ++j) {
        if (ctx.progress && (j % 32 == 0) && !ctx.progress(0.5 * j / hm.ny)) return false;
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
                const double c = std::cos(2 * kPi * a / NAZ), s = std::sin(2 * kPi * a / NAZ);
                for (double rho : rhoSet) {
                    const double h = hm.sample(x + rho * c, y + rho * s);
                    if (std::abs(h - (z + toolUp(tool, rho))) < tol) {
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
                ++hits;
            }
        }
    }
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
    std::vector<bool> used(keep.size(), false);
    QPointF at = keep.front().front();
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
        for (double r : radii) {
            const double sgn = p.climb ? 1.0 : -1.0;  // tırmanma: saat yönünün tersi, yukarı doğru
            b.rapidAbove(cx, cy);
            b.rapid(cx, cy, zt + std::max(0.05, p.approachDist));
            b.plunge(cx, cy, zb);
            // Yarım daire ile girişte takım yarıçapa gelir (yan yüke yumuşak giriş)
            const int ent = 24;
            for (int k = 1; k <= ent; ++k) {
                const double a = kPi * k / ent;  // 0..π
                b.feed(cx + (r / 2) * (1 - std::cos(a)), cy + sgn * (r / 2) * std::sin(a), zb);
            }
            // Girişin sonu (cx + r, cy) noktasıdır
            const int turns = std::max(1, static_cast<int>(std::ceil((zt - zb) / p.threadPitch)));
            const int steps = turns * perTurn;
            for (int k = 1; k <= steps; ++k) {
                const double a = 2 * kPi * k / perTurn;
                const double z = std::min(zt, zb + p.threadPitch * (double(k) / perTurn));
                b.feed(cx + r * std::cos(sgn * a), cy + r * std::sin(sgn * a), z);
            }
            // Çıkış: yarım daire ile merkeze
            const double zend = b.cur.z();
            const double a0 = sgn * 2 * kPi * (steps % perTurn) / perTurn;
            for (int k = 1; k <= ent; ++k) {
                const double a = kPi * k / ent;
                const QPointF center(cx + r * std::cos(a0) / 2, cy + r * std::sin(a0) / 2);
                const double ang = std::atan2(r * std::sin(a0) / -2, r * std::cos(a0) / -2) + sgn * a;
                b.feed(center.x() + (r / 2) * std::cos(ang), center.y() + (r / 2) * std::sin(ang), zend);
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
