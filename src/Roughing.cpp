#include "Roughing.h"

#include "Adaptive.h"
#include "Features.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <map>

using namespace Clipper2Lib;

namespace rough {

void applyZAllowance(HeightMap &cl, const OpParams &p) {
    const double d = p.effZ() - p.effXY();
    if (std::abs(d) < 1e-9) return;
    for (float &v : cl.z) v = static_cast<float>(v + d);
}

std::vector<double> levels(double top, double bottom, const OpParams &p, const std::vector<double> &flats) {
    std::vector<double> zs;
    if (bottom >= top - 1e-6) return zs;
    const double step = std::max(0.05, p.stepDown);
    if (p.prismatic) {
        // Prizmatik: her düz taban tam bir seviye; aradaki derinlik paso miktarını aşmadan eşit bölünür
        std::vector<double> br{top};
        std::vector<double> fs = flats;
        std::sort(fs.begin(), fs.end(), std::greater<double>());
        for (double f : fs)
            if (f < br.back() - 0.05 && f > bottom + 0.05) br.push_back(f);
        br.push_back(bottom);
        for (size_t k = 0; k + 1 < br.size(); ++k) {
            const double h = br[k] - br[k + 1];
            const int n = std::max(1, static_cast<int>(std::ceil(h / step - 1e-9)));
            for (int q = 1; q <= n; ++q) zs.push_back(br[k] - h * q / n);
        }
        return zs;
    }
    if (p.evenSteps) {
        const int n = std::max(1, static_cast<int>(std::ceil((top - bottom) / step - 1e-9)));
        for (int k = 1; k <= n; ++k) zs.push_back(top - (top - bottom) * k / n);
    } else {
        for (double z = top - step; z > bottom + 1e-6; z -= step) zs.push_back(z);
        zs.push_back(bottom);
    }
    std::vector<double> add;
    for (double f : flats) {
        if (f >= top - 0.05 || f <= bottom + 0.05) continue;
        bool near = false;
        for (double z : zs) near = near || std::abs(z - f) < 0.05;
        if (!near) add.push_back(f);
    }
    std::sort(add.begin(), add.end(), std::greater<double>());
    if (p.flatsFirst) {
        zs.insert(zs.end(), add.begin(), add.end());
        std::sort(zs.begin(), zs.end(), std::greater<double>());
    } else {
        zs.insert(zs.end(), add.begin(), add.end());
    }
    return zs;
}

std::vector<double> findFlats(const HeightMap &cl, const std::vector<unsigned char> &inside, double minCells, double top, double bottom) {
    std::map<long long, int> hist;
    for (int j = 0; j < cl.ny; ++j)
        for (int i = 0; i < cl.nx; ++i) {
            const size_t id = static_cast<size_t>(j) * cl.nx + i;
            if (!inside.empty() && !inside[id]) continue;
            const double v = cl.at(i, j);
            if (v >= top - 0.05 || v <= bottom + 0.05) continue;
            ++hist[std::llround(v * 100.0)];
        }
    std::vector<double> out;
    for (const auto &kv : hist) {
        // Komşu 0,01 mm kutucuklarını da say (yuvarlama sınırı)
        int n = kv.second;
        auto it = hist.find(kv.first - 1);
        if (it != hist.end() && it->second > kv.second) continue;  // tepe noktası komşuda
        if (it != hist.end()) n += it->second;
        auto it2 = hist.find(kv.first + 1);
        if (it2 != hist.end() && it2->second > kv.second) continue;
        if (it2 != hist.end()) n += it2->second;
        if (n >= minCells) out.push_back(kv.first / 100.0);
    }
    return out;
}

PathsD maskToPaths(const std::vector<unsigned char> &mask, int nx, int ny, double x0, double y0, double res) {
    PathsD rects;
    const double h = 0.5 * res;
    for (int j = 0; j < ny; ++j) {
        int i = 0;
        while (i < nx) {
            while (i < nx && !mask[static_cast<size_t>(j) * nx + i]) ++i;
            if (i >= nx) break;
            const int s = i;
            while (i < nx && mask[static_cast<size_t>(j) * nx + i]) ++i;
            const double xa = x0 + s * res - h, xb = x0 + (i - 1) * res + h, ya = y0 + j * res - h, yb = y0 + j * res + h;
            rects.push_back(PathD{{xa, ya}, {xb, ya}, {xb, yb}, {xa, yb}});
        }
    }
    if (rects.empty()) return {};
    PathsD u = Union(rects, FillRule::NonZero, 4);
    // Hücre merkezlerinin içine çek, merdiven görünümünü sadeleştir
    u = InflatePaths(u, -1.05 * res, JoinType::Miter, EndType::Polygon, 2.0, 4);
    u = SimplifyPaths(u, 0.3 * res, true);
    PathsD out;
    for (auto &pth : u)
        if (pth.size() >= 3 && std::abs(Area(pth)) > res * res) out.push_back(std::move(pth));
    return out;
}

void applyIslandOffset(std::vector<unsigned char> &cut, int nx, int ny, double res, double off) {
    if (off <= 1e-9) return;
    std::vector<unsigned char> notCut(cut.size());
    for (size_t q = 0; q < cut.size(); ++q) notCut[q] = cut[q] ? 0 : 1;
    std::vector<int> lab;
    const int n = labelComponents(notCut, nx, ny, lab);
    if (n == 0) return;
    // Kenara değen bileşen ada değildir (ham parça dışı / açık kenar)
    std::vector<char> border(static_cast<size_t>(n), 0);
    for (int i = 0; i < nx; ++i) {
        if (lab[static_cast<size_t>(i)] >= 0) border[static_cast<size_t>(lab[static_cast<size_t>(i)])] = 1;
        const size_t t = static_cast<size_t>(ny - 1) * nx + i;
        if (lab[t] >= 0) border[static_cast<size_t>(lab[t])] = 1;
    }
    for (int j = 0; j < ny; ++j) {
        const size_t l = static_cast<size_t>(j) * nx, r = l + nx - 1;
        if (lab[l] >= 0) border[static_cast<size_t>(lab[l])] = 1;
        if (lab[r] >= 0) border[static_cast<size_t>(lab[r])] = 1;
    }
    std::vector<unsigned char> isl(cut.size(), 0);
    bool any = false;
    for (size_t q = 0; q < cut.size(); ++q)
        if (lab[q] >= 0 && !border[static_cast<size_t>(lab[q])]) isl[q] = 1, any = true;
    if (!any) return;
    const std::vector<float> d2 = distanceTransformSq(isl, nx, ny);
    const double lim = (off / res) * (off / res);
    for (size_t q = 0; q < cut.size(); ++q)
        if (cut[q] && d2[q] <= lim) cut[q] = 0;
}

int labelComponents(const std::vector<unsigned char> &mask, int nx, int ny, std::vector<int> &labels) {
    labels.assign(static_cast<size_t>(nx) * ny, -1);
    int n = 0;
    std::vector<int> stack;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const size_t id = static_cast<size_t>(j) * nx + i;
            if (!mask[id] || labels[id] >= 0) continue;
            labels[id] = n;
            stack.assign(1, static_cast<int>(id));
            while (!stack.empty()) {
                const int c = stack.back();
                stack.pop_back();
                const int ci = c % nx, cj = c / nx;
                const int nb[4][2] = {{ci - 1, cj}, {ci + 1, cj}, {ci, cj - 1}, {ci, cj + 1}};
                for (const auto &q : nb) {
                    if (q[0] < 0 || q[1] < 0 || q[0] >= nx || q[1] >= ny) continue;
                    const size_t qi = static_cast<size_t>(q[1]) * nx + q[0];
                    if (mask[qi] && labels[qi] < 0) {
                        labels[qi] = n;
                        stack.push_back(static_cast<int>(qi));
                    }
                }
            }
            ++n;
        }
    return n;
}

}  // namespace rough

// ---------------------------------------------------------------------------------------------
// Z-seviye kaba işleme
// ---------------------------------------------------------------------------------------------

namespace {

constexpr double kPi = 3.14159265358979323846;
double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

struct PB {
    Toolpath &tp;
    double safeZ;
    QVector3D cur;
    bool hasCur = false;
    PB(Toolpath &t, double s) : tp(t), safeZ(s) {}
    void add(Move::Type t, double x, double y, double z) {
        const QVector3D q{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        if (hasCur && (q - cur).lengthSquared() < 1e-10) return;
        tp.moves.push_back({t, q});
        cur = q;
        hasCur = true;
    }
    void rapid(double x, double y, double z) { add(Move::Rapid, x, y, z); }
    void feed(double x, double y, double z) { add(Move::Feed, x, y, z); }
    void plunge(double x, double y, double z) { add(Move::Plunge, x, y, z); }
    void rapidAbove(double x, double y) {
        if (hasCur && cur.z() < safeZ - 1e-6) rapid(cur.x(), cur.y(), safeZ);
        rapid(x, y, safeZ);
    }
    void retract() {
        if (hasCur) rapid(cur.x(), cur.y(), safeZ);
    }
};

void rampOnSegment(PB &b, QPointF p0, QPointF p1, double zFrom, double zTo, double angleDeg) {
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
            b.feed(p0.x(), p0.y(), zTo);
            return;
        }
        toEnd = !toEnd;
    }
    b.feed(p0.x(), p0.y(), zTo);
}

void rampAlongClosed(PB &b, const std::vector<QPointF> &ring, double zFrom, double zTo, double angleDeg) {
    const size_t n = ring.size();
    if (n < 2) return;
    const double slope = std::tan(std::clamp(angleDeg, 0.5, 45.0) * kPi / 180.0);
    const double needLen = (zFrom - zTo) / slope;
    b.feed(ring[0].x(), ring[0].y(), zFrom);
    double travelled = 0;
    size_t i = 0;
    int guard = 0;
    while (travelled < needLen - 1e-9 && guard++ < 200000) {
        const QPointF a = ring[i % n], c = ring[(i + 1) % n];
        const double L = hyp(a, c);
        if (L < 1e-9) {
            ++i;
            continue;
        }
        if (travelled + L >= needLen) {
            const double u = (needLen - travelled) / L;
            const QPointF q = a + (c - a) * u;
            b.feed(q.x(), q.y(), zTo);
            for (size_t k = (i + 1) % n; k != 0; k = (k + 1) % n) b.feed(ring[k].x(), ring[k].y(), zTo);
            break;
        }
        travelled += L;
        b.feed(c.x(), c.y(), zFrom - travelled * slope);
        ++i;
    }
    b.feed(ring[0].x(), ring[0].y(), zTo);
}

void helixDownPB(PB &b, QPointF c, double r, bool ccw, double zFrom, double zTo, double rampDeg) {
    const double slope = std::tan(std::clamp(rampDeg, 0.5, 30.0) * kPi / 180.0);
    const double perRev = 2 * kPi * r * slope;
    const double revs = std::max(0.0, (zFrom - zTo) / std::max(perRev, 1e-6));
    const int segPerRev = 36;
    const int n = std::max(1, static_cast<int>(std::ceil(revs * segPerRev)));
    const double total = revs * 2 * kPi, dir = ccw ? 1.0 : -1.0;
    for (int k = 0; k <= n; ++k) {
        const double u = double(k) / n;
        const double a = dir * (-total + total * u);
        b.feed(c.x() + r * std::cos(a), c.y() + r * std::sin(a), zFrom + (zTo - zFrom) * u);
    }
    for (int k = 1; k <= segPerRev; ++k) {
        const double a = dir * 2 * kPi * k / segPerRev;
        b.feed(c.x() + r * std::cos(a), c.y() + r * std::sin(a), zTo);
    }
}

struct Pass {
    std::vector<QPointF> pts;
    bool closed = false;
    int comp = -1;
};

struct Level {
    double z = 0;
    std::vector<Pass> passes;
    std::vector<int> parent;  // bölge -> üst seviyedeki bölge (-1: kök)
    int ncomp = 0;
    bool inter = false;
};

}  // namespace

bool computeZLevelRough(Operation &op, const MachiningContext &ctx, const Tool &tool, const Tool *ref) {
    const OpParams &p = op.p;
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Z-seviye kaba işleme için 3D model gerekli.");
        return false;
    }
    const double R = tool.diameter / 2.0, D = tool.diameter;
    const double sOff = std::max(0.0, p.stockOffset);
    const double sx0 = ctx.stock.min.x() - sOff, sy0 = ctx.stock.min.y() - sOff, sx1 = ctx.stock.max.x() + sOff, sy1 = ctx.stock.max.y() + sOff;
    const double extra = std::max({double(ctx.model.min.x()) - sx0, double(ctx.model.min.y()) - sy0, sx1 - double(ctx.model.max.x()),
                                   sy1 - double(ctx.model.max.y()), 0.0});
    const double res = std::clamp(p.resolution, 0.05, 2.0);
    const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, res, extra + R + 2 * res + 1, ctx.model.min.z());
    if (ctx.progress && !ctx.progress(0.02)) return false;
    HeightMap cl = computeClMap(hm, tool, p.effXY());
    rough::applyZAllowance(cl, p);
    if (ctx.progress && !ctx.progress(0.08)) return false;
    const int nx = cl.nx, ny = cl.ny;
    const size_t N = static_cast<size_t>(nx) * ny;

    HeightMap clRef;
    if (ref) {
        if (ref->diameter <= tool.diameter + 1e-6) op.warnings << QStringLiteral("Artık işlemede takım, önceki takımdan küçük olmalı.");
        clRef = computeClMap(hm, *ref, p.refAllowance);
    }
    const int dil = std::max(1, static_cast<int>(std::ceil(0.3 * R / res)));
    auto buildRestMask = [&](double z) {
        std::vector<unsigned char> a(N, 0), b(N, 0);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) a[static_cast<size_t>(j) * nx + i] = clRef.at(i, j) > z + 0.05 ? 1 : 0;
        for (int j = 0; j < ny; ++j) {
            int run = -100000;
            for (int i = 0; i < nx; ++i) {
                if (a[static_cast<size_t>(j) * nx + i]) run = i;
                if (i - run <= dil) b[static_cast<size_t>(j) * nx + i] = 1;
            }
            run = 100000;
            for (int i = nx - 1; i >= 0; --i) {
                if (a[static_cast<size_t>(j) * nx + i]) run = i;
                if (run - i <= dil) b[static_cast<size_t>(j) * nx + i] = 1;
            }
        }
        std::fill(a.begin(), a.end(), 0);
        for (int i = 0; i < nx; ++i) {
            int run = -100000;
            for (int j = 0; j < ny; ++j) {
                if (b[static_cast<size_t>(j) * nx + i]) run = j;
                if (j - run <= dil) a[static_cast<size_t>(j) * nx + i] = 1;
            }
            run = 100000;
            for (int j = ny - 1; j >= 0; --j) {
                if (b[static_cast<size_t>(j) * nx + i]) run = j;
                if (run - j <= dil) a[static_cast<size_t>(j) * nx + i] = 1;
            }
        }
        return a;
    };

    // Takım merkezi ham parça kenarından dışarı taşabilir (açık cep); "açık cepleri kapa" ile taşmaz
    const double margin = p.closeOpenPockets ? 0.0 : 0.9 * R;
    const double rx0 = sx0 - margin, ry0 = sy0 - margin, rx1 = sx1 + margin, ry1 = sy1 + margin;
    auto inReg = [&](int i, int j) {
        const double x = cl.xAt(i), y = cl.yAt(j);
        return x >= rx0 - 1e-9 && x <= rx1 + 1e-9 && y >= ry0 - 1e-9 && y <= ry1 + 1e-9;
    };
    auto reachable = [&](int i, int j, double z) { return cl.inside(i, j) && inReg(i, j) && cl.at(i, j) <= z + 1e-6; };
    std::vector<unsigned char> regionMask;
    if (ctx.region) regionMask = rasterizeRegion(*ctx.region, cl.x0, cl.y0, res, nx, ny);
    auto cellOf = [&](QPointF q, int &i, int &j) {
        i = static_cast<int>(std::lround((q.x() - cl.x0) / res));
        j = static_cast<int>(std::lround((q.y() - cl.y0) / res));
    };
    auto lineFree = [&](QPointF a, QPointF c, double z) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / (res * 0.5))));
        for (int k = 0; k <= n; ++k) {
            int i, j;
            cellOf(a + (c - a) * (double(k) / n), i, j);
            if (!reachable(i, j, z)) return false;
        }
        return true;
    };

    double minCl = 1e30;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            if (inReg(i, j)) minCl = std::min<double>(minCl, cl.at(i, j));
    const double stockTopZ = ctx.stock.max.z() + sOff;
    const double top = p.useStockTop ? stockTopZ : std::min(p.topZ, stockTopZ);
    double bottom = std::max(minCl, double(ctx.model.min.z()));
    if (p.limitBottom) bottom = std::max(bottom, p.bottomZ);
    if (bottom >= top - 1e-6) {
        op.warnings << QStringLiteral("Başlangıç derinliği ile kesme derinliği arasında kaldırılacak malzeme yok.");
        return false;
    }
    std::vector<double> flats;
    if (p.detectFlats || p.prismatic) {
        std::vector<unsigned char> in(N, 0);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const size_t id = static_cast<size_t>(j) * nx + i;
                in[id] = inReg(i, j) && (regionMask.empty() || regionMask[id]);
            }
        const double w = p.flatMinWidth > 0 ? p.flatMinWidth : (p.detectFlats ? D : 0.5 * R);
        flats = rough::findFlats(cl, in, std::max(4.0, 0.785 * (w / res) * (w / res)), top, bottom);
    }
    const std::vector<double> zs = rough::levels(top, bottom, p, flats);

    const double safeTop = top + p.safeZ;
    PB b{op.path, safeTop};
    const double ad = std::max(0.05, p.approachDist);
    const double step = std::max(res, D * p.stepOverPct / 100.0);
    const double finalW = D * std::max(0.0, p.finalStepPct) / 100.0;

    std::vector<float> stockTop(N, static_cast<float>(top));
    // Fikstür gibi ham parça üstüne taşan model parçaları bağlantı yüksekliğine katılır
    for (size_t q = 0; q < N; ++q) stockTop[q] = std::max(stockTop[q], hm.z[q]);
    if (ref) {
        const double mg = std::max(3.0, ref->cornerRadius + 2.5);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
                stockTop[static_cast<size_t>(j) * nx + i] = static_cast<float>(std::min(top, std::max<double>(clRef.at(i, j) + mg, hm.at(i, j))));
    }
    const int rCells = static_cast<int>(std::ceil((R + res) / res));
    const double bottomRise = tool.type == ToolType::BallEndMill ? R : tool.cornerRadius;
    auto stamp = [&](QPointF a, QPointF c, double z) {
        const double zr = z + bottomRise;
        const int i0 = std::max(0, static_cast<int>(std::floor((std::min(a.x(), c.x()) - R - cl.x0) / res)));
        const int i1 = std::min(nx - 1, static_cast<int>(std::ceil((std::max(a.x(), c.x()) + R - cl.x0) / res)));
        const int j0 = std::max(0, static_cast<int>(std::floor((std::min(a.y(), c.y()) - R - cl.y0) / res)));
        const int j1 = std::min(ny - 1, static_cast<int>(std::ceil((std::max(a.y(), c.y()) + R - cl.y0) / res)));
        const QPointF d = c - a;
        const double dd = d.x() * d.x() + d.y() * d.y();
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const QPointF q(cl.xAt(i), cl.yAt(j));
                double t = dd > 1e-12 ? ((q.x() - a.x()) * d.x() + (q.y() - a.y()) * d.y()) / dd : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                if (hyp(q, a + d * t) > R - res) continue;
                float &st = stockTop[static_cast<size_t>(j) * nx + i];
                st = std::min(st, static_cast<float>(std::max<double>(zr, hm.at(i, j))));
            }
    };
    auto stockMaxAlong = [&](QPointF a, QPointF c) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
        double mx = -1e30;
        for (int k = 0; k <= n; ++k) {
            int ic, jc;
            cellOf(a + (c - a) * (double(k) / n), ic, jc);
            for (int j = std::max(0, jc - rCells); j <= std::min(ny - 1, jc + rCells); ++j)
                for (int i = std::max(0, ic - rCells); i <= std::min(nx - 1, ic + rCells); ++i) {
                    if ((i - ic) * (i - ic) + (j - jc) * (j - jc) > rCells * rCells) continue;
                    mx = std::max<double>(mx, stockTop[static_cast<size_t>(j) * nx + i]);
                }
        }
        return mx;
    };

    // ---- Bir seviyenin pasoları (forma göre: ofset halkaları, paralel: açılı tarama) ----
    auto ringPasses = [&](const PathsD &base, double firstOff, std::vector<Pass> &out, bool onlyWall) {
        auto smooth = [&](PathsD P) {
            if (!p.smoothCorners || P.empty()) return P;
            const double r = p.minRadius > 0 ? p.minRadius : 0.2 * R;
            return InflatePaths(InflatePaths(P, -r, JoinType::Round, EndType::Polygon), r, JoinType::Round, EndType::Polygon);
        };
        std::vector<PathsD> rings;
        rings.push_back(smooth(base));
        if (!onlyWall) {
            double off = firstOff;
            for (int k = 0; k < 4000; ++k) {
                PathsD q = InflatePaths(base, -off, JoinType::Round, EndType::Polygon, 2.0, 4);
                if (q.empty()) break;
                rings.push_back(smooth(q));
                off += step;
            }
        }
        for (auto it = rings.rbegin(); it != rings.rend(); ++it)
            for (const PathD &pth : *it) {
                if (pth.size() < 3) continue;
                Pass ps;
                ps.closed = true;
                for (const PointD &q : pth) ps.pts.emplace_back(q.x, q.y);
                if (!p.climb) std::reverse(ps.pts.begin(), ps.pts.end());
                out.push_back(std::move(ps));
            }
    };
    std::function<void(const std::vector<unsigned char> &, std::vector<Pass> &)> scanPasses;
    auto genPasses = [&](const std::vector<unsigned char> &cut, std::vector<Pass> &out) {
        if (p.roughStrategy == 0) {
            std::vector<unsigned char> wide = cut, narrow;
            if (p.zigzagWidth > 2 * res) {
                // Zigzag genişliği: bundan dar bölgeler (en geniş iç çember çapı) ofset yerine zikzakla
                std::vector<unsigned char> notCut(N);
                for (size_t q = 0; q < N; ++q) notCut[q] = cut[q] ? 0 : 1;
                const std::vector<float> d2 = distanceTransformSq(notCut, nx, ny);
                std::vector<int> lab;
                const int nc = rough::labelComponents(cut, nx, ny, lab);
                std::vector<float> mx(static_cast<size_t>(nc), 0.f);
                for (size_t q = 0; q < N; ++q)
                    if (lab[q] >= 0) mx[static_cast<size_t>(lab[q])] = std::max(mx[static_cast<size_t>(lab[q])], d2[q]);
                narrow.assign(N, 0);
                bool anyN = false;
                for (size_t q = 0; q < N; ++q)
                    if (lab[q] >= 0 && 2.0 * std::sqrt(double(mx[static_cast<size_t>(lab[q])])) * res < p.zigzagWidth) {
                        narrow[q] = 1;
                        wide[q] = 0;
                        anyN = true;
                    }
                if (!anyN) narrow.clear();
            }
            const PathsD base = rough::maskToPaths(wide, nx, ny, cl.x0, cl.y0, res);
            if (!base.empty()) ringPasses(base, finalW > 0 ? finalW : step, out, false);
            if (!narrow.empty()) scanPasses(narrow, out);
            return;
        }
        scanPasses(cut, out);
    };
    scanPasses = [&](const std::vector<unsigned char> &cut, std::vector<Pass> &out) {
        std::vector<unsigned char> inner = cut;
        if (finalW > 0) {
            std::vector<unsigned char> notCut(N);
            for (size_t q = 0; q < N; ++q) notCut[q] = cut[q] ? 0 : 1;
            const std::vector<float> d2 = distanceTransformSq(notCut, nx, ny);
            const double lim = (finalW / res) * (finalW / res);
            for (size_t q = 0; q < N; ++q) inner[q] = cut[q] && d2[q] > lim;
        }
        const double a = p.angleDeg * kPi / 180.0;
        const QPointF u(std::cos(a), std::sin(a)), v(-std::sin(a), std::cos(a));
        double umin = 1e30, umax = -1e30, vmin = 1e30, vmax = -1e30;
        for (QPointF c : {QPointF(cl.x0, cl.y0), QPointF(cl.xAt(nx - 1), cl.y0), QPointF(cl.x0, cl.yAt(ny - 1)), QPointF(cl.xAt(nx - 1), cl.yAt(ny - 1))}) {
            const double cu = c.x() * u.x() + c.y() * u.y(), cv = c.x() * v.x() + c.y() * v.y();
            umin = std::min(umin, cu);
            umax = std::max(umax, cu);
            vmin = std::min(vmin, cv);
            vmax = std::max(vmax, cv);
        }
        // Nokta, çevresindeki dört hücre merkezinin hepsi kesilebilirse geçerli (ızgara arası oymaya karşı)
        auto on = [&](double su, double sv) {
            const QPointF q = u * su + v * sv;
            const double fi = (q.x() - cl.x0) / res, fj = (q.y() - cl.y0) / res;
            const int i0 = static_cast<int>(std::floor(fi + 1e-6)), j0 = static_cast<int>(std::floor(fj + 1e-6));
            const int i1 = fi - i0 > 1e-6 ? i0 + 1 : i0, j1 = fj - j0 > 1e-6 ? j0 + 1 : j0;
            for (int j : {j0, j1})
                for (int i : {i0, i1})
                    if (!cl.inside(i, j) || !inner[static_cast<size_t>(j) * nx + i]) return false;
            return true;
        };
        bool fwd = p.cutDir != 1;
        for (double sv = vmin; sv <= vmax + 1e-9; sv += step) {
            std::vector<Pass> row;
            double su = umin;
            while (su <= umax) {
                while (su <= umax && !on(su, sv)) su += res;
                if (su > umax) break;
                const double s0 = su;
                while (su <= umax && on(su, sv)) su += res;
                const double s1 = su - res;
                if (s1 > s0 + 0.5 * res) {
                    Pass ps;
                    ps.pts = {u * s0 + v * sv, u * s1 + v * sv};
                    row.push_back(std::move(ps));
                }
            }
            if (!fwd) {
                std::reverse(row.begin(), row.end());
                for (auto &ps : row) std::reverse(ps.pts.begin(), ps.pts.end());
            }
            for (auto &ps : row) out.push_back(std::move(ps));
            if (p.cutDir == 2) fwd = !fwd;
        }
        if (finalW > 0) {
            const PathsD base = rough::maskToPaths(cut, nx, ny, cl.x0, cl.y0, res);
            if (!base.empty()) ringPasses(base, 0, out, true);
        }
    };

    // ---- Tüm seviyeleri üret ----
    std::vector<Level> lv;
    std::vector<int> labels, prevLabels;
    for (size_t li = 0; li < zs.size(); ++li) {
        const double z = zs[li];
        if (ctx.progress && !ctx.progress(0.1 + 0.5 * double(li) / zs.size())) {
            op.path = Toolpath{};
            op.warnings << QStringLiteral("Hesap iptal edildi.");
            return false;
        }
        std::vector<unsigned char> rest;
        if (ref) rest = buildRestMask(z);
        std::vector<unsigned char> cut(N, 0);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const size_t id = static_cast<size_t>(j) * nx + i;
                cut[id] = reachable(i, j, z) && (regionMask.empty() || regionMask[id]) && (!ref || rest[id]);
            }
        rough::applyIslandOffset(cut, nx, ny, res, p.islandOffset);
        Level L;
        L.z = z;
        genPasses(cut, L.passes);
        L.ncomp = rough::labelComponents(cut, nx, ny, labels);
        L.parent.assign(static_cast<size_t>(L.ncomp), -1);
        std::vector<char> seen(static_cast<size_t>(L.ncomp), 0);
        if (!prevLabels.empty() && z < lv.back().z)
            for (size_t q = 0; q < N; ++q) {
                const int c = labels[q];
                if (c >= 0 && !seen[static_cast<size_t>(c)]) {
                    seen[static_cast<size_t>(c)] = 1;
                    L.parent[static_cast<size_t>(c)] = prevLabels[q];
                }
            }
        for (Pass &ps : L.passes) {
            int i, j;
            cellOf(ps.pts.front(), i, j);
            for (int r = 0; r <= 3 && ps.comp < 0; ++r)
                for (int dj = -r; dj <= r && ps.comp < 0; ++dj)
                    for (int di = -r; di <= r && ps.comp < 0; ++di)
                        if (cl.inside(i + di, j + dj)) ps.comp = labels[static_cast<size_t>(j + dj) * nx + i + di];
        }
        prevLabels = labels;
        lv.push_back(std::move(L));
    }

    // ---- Yolları yaz ----
    const double maxLink = 2.0 * D;
    bool atLevel = false;
    int plungeNoCenter = 0;
    auto coreTopAt = [&](QPointF a) {
        int ic, jc;
        cellOf(a, ic, jc);
        const int rc = std::max(1, static_cast<int>(std::ceil(0.25 * R / res)));
        double ct = -1e30;
        for (int j = std::max(0, jc - rc); j <= std::min(ny - 1, jc + rc); ++j)
            for (int i = std::max(0, ic - rc); i <= std::min(nx - 1, ic + rc); ++i) {
                double v2 = stockTop[static_cast<size_t>(j) * nx + i];
                if (ref) v2 = std::min(v2, std::max<double>(clRef.at(i, j), hm.at(i, j)));
                ct = std::max(ct, v2);
            }
        return ct;
    };
    auto cutOK = [&](QPointF q, double z) {
        int i, j;
        cellOf(q, i, j);
        return reachable(i, j, z) && (regionMask.empty() || regionMask[static_cast<size_t>(j) * nx + i]);
    };
    const double pa = p.passApproach >= 0 ? std::max(0.05, p.passApproach) : ad;
    auto emitPass = [&](const Pass &ps0, double z) {
        Pass ps = ps0;
        QPointF a = ps.pts.front();
        const QPointF here(b.cur.x(), b.cur.y());
        bool linked = false;
        if (atLevel && (p.linkMethod == 0 || p.linkMethod == 3) && b.hasCur && std::abs(b.cur.z() - z) < 1e-6) {
            const double L = hyp(here, a);
            // Dipte kal: uzunluk sınırı yok; otomatik: en fazla 2 x çap
            if ((p.linkMethod == 3 || L <= maxLink) && lineFree(here, a, z) && (L <= 1.5 * step + res || stockMaxAlong(here, a) <= z + bottomRise + 0.05)) {
                b.feed(a.x(), a.y(), z);
                stamp(here, a, z);
                linked = true;
            }
        }
        if (!linked && !ps.closed && p.xyApproach > 1e-6 && ps.pts.size() > 1) {
            // XY yaklaşma: açık pasoya geriden, kesme yönünde girilir
            QPointF dv = ps.pts[1] - a;
            const double dl = std::hypot(dv.x(), dv.y());
            if (dl > 1e-9) {
                const QPointF a0 = a - dv / dl * p.xyApproach;
                if (cutOK(a0, z) && lineFree(a0, a, z)) {
                    ps.pts.insert(ps.pts.begin(), a0);
                    a = a0;
                }
            }
        }
        if (!linked) {
            const double startTop = stockMaxAlong(a, a);
            const double coreTop = coreTopAt(a);
            double hop = std::max(z, startTop) + ad;
            if (p.linkMethod == 2 || !b.hasCur || !atLevel || (p.linkMethod != 1 && p.linkTip == 0)) {
                b.rapidAbove(a.x(), a.y());
            } else {
                const double pass = std::max(stockMaxAlong(here, a), z) + ad;
                if (pass < safeTop - 1e-6) {
                    hop = std::max(hop, pass);
                    b.rapid(here.x(), here.y(), hop);
                    b.rapid(a.x(), a.y(), hop);
                } else {
                    b.rapidAbove(a.x(), a.y());
                }
            }
            const double rapidTo = p.approachFromSafety ? std::min(std::max(z, startTop) + pa, safeTop) : safeTop;
            if (b.cur.z() > rapidTo + 1e-6) b.rapid(a.x(), a.y(), rapidTo);
            const double need = coreTop - (z + bottomRise);
            if (need > 0.05 && need > p.maxPlunge) {
                const double rampTop = std::min(double(b.cur.z()), coreTop + pa);
                if (rampTop < b.cur.z() - 1e-6) b.plunge(a.x(), a.y(), rampTop);
                bool done = false;
                if (p.approach == 3) {
                    b.plunge(a.x(), a.y(), z);
                    if (!p.centerCutting) ++plungeNoCenter;
                    done = true;
                } else if (p.approach == 1 && !p.noHelixRound) {
                    // Helis: çember, takımın gireceği noktadan geçer ve tamamen kesilebilir bölgede kalır
                    QPointF dir0 = ps.pts.size() > 1 ? ps.pts[1] - a : QPointF(1, 0);
                    const double dl = std::hypot(dir0.x(), dir0.y());
                    dir0 = dl > 1e-9 ? dir0 / dl : QPointF(1, 0);
                    const double rMax = std::max(res, D * p.maxHelixPct / 200.0), rMin = std::max(res, D * p.minHelixPct / 200.0);
                    for (double rh = rMax; rh >= rMin - 1e-9 && !done; rh *= 0.75) {
                        for (int k = 0; k < 8 && !done; ++k) {
                            const double ang = std::atan2(dir0.y(), dir0.x()) + k * kPi / 4;
                            const QPointF c = a + QPointF(std::cos(ang), std::sin(ang)) * rh;
                            bool ok = true;
                            for (int s = 0; s < 24 && ok; ++s)
                                ok = cutOK(c + QPointF(std::cos(2 * kPi * s / 24), std::sin(2 * kPi * s / 24)) * rh, z);
                            if (!ok || !lineFree(c + QPointF(rh, 0), a, z)) continue;
                            const QPointF hs = c + QPointF(rh, 0);
                            const double hz = std::min(safeTop, std::max(double(b.cur.z()), stockMaxAlong(a, hs) + ad));
                            if (hz > b.cur.z() + 1e-6) b.rapid(a.x(), a.y(), hz);
                            b.rapid(hs.x(), hs.y(), hz);
                            helixDownPB(b, c, rh, p.climb, hz, z, p.rampAngle);
                            for (int s = 0; s < 24; ++s)
                                stamp(c + QPointF(std::cos(2 * kPi * s / 24), std::sin(2 * kPi * s / 24)) * rh,
                                      c + QPointF(std::cos(2 * kPi * (s + 1) / 24), std::sin(2 * kPi * (s + 1) / 24)) * rh, z);
                            b.feed(a.x(), a.y(), z);
                            done = true;
                        }
                        if (rh <= rMin + 1e-9) break;
                    }
                }
                if (!done) {
                    if (ps.closed) rampAlongClosed(b, ps.pts, rampTop, z, p.rampAngle);
                    else rampOnSegment(b, a, ps.pts.back(), rampTop, z, p.rampAngle);
                }
            } else {
                if (!p.plungeAtFeed) {
                    const double fast = std::max(z, startTop) + pa;
                    if (b.cur.z() > fast + 1e-6) b.rapid(a.x(), a.y(), fast);
                }
                b.plunge(a.x(), a.y(), z);
            }
        }
        stamp(a, a, z);
        for (size_t k = 1; k < ps.pts.size(); ++k) {
            b.feed(ps.pts[k].x(), ps.pts[k].y(), z);
            stamp(ps.pts[k - 1], ps.pts[k], z);
        }
        if (ps.closed) {
            b.feed(a.x(), a.y(), z);
            stamp(ps.pts.back(), a, z);
        }
        atLevel = true;
    };
    // Pasoları sırala (en yakın: kapalı halka en yakın köşesinden, karışık yönde açık paso ters çevrilebilir)
    auto emitSet = [&](std::vector<Pass> set, double z) {
        if (p.order == 1) {
            for (const Pass &ps : set) emitPass(ps, z);
            return;
        }
        std::vector<char> used(set.size(), 0);
        for (size_t n = 0; n < set.size(); ++n) {
            const QPointF here = b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : (p.autoStart ? set.front().pts.front() : QPointF(p.startX, p.startY));
            double best = 1e30;
            size_t bi = 0, bk = 0;
            bool rev = false;
            for (size_t s = 0; s < set.size(); ++s) {
                if (used[s]) continue;
                const Pass &ps = set[s];
                if (ps.closed) {
                    for (size_t k = 0; k < ps.pts.size(); ++k) {
                        const double d = hyp(here, ps.pts[k]);
                        if (d < best) best = d, bi = s, bk = k, rev = false;
                    }
                } else {
                    const double d0 = hyp(here, ps.pts.front());
                    if (d0 < best) best = d0, bi = s, bk = 0, rev = false;
                    if (p.cutDir == 2) {
                        const double d1 = hyp(here, ps.pts.back());
                        if (d1 < best) best = d1, bi = s, bk = 0, rev = true;
                    }
                }
            }
            used[bi] = 1;
            Pass ps = set[bi];
            if (ps.closed && bk > 0) std::rotate(ps.pts.begin(), ps.pts.begin() + static_cast<long>(bk), ps.pts.end());
            if (rev) std::reverse(ps.pts.begin(), ps.pts.end());
            emitPass(ps, z);
        }
    };

    if (p.regional) {
        // Bölgesel: bir bölge tabanına kadar bitirilir, sonra yandaki bölgeye geçilir
        std::vector<std::vector<std::vector<int>>> children(lv.size());
        for (size_t li = 0; li < lv.size(); ++li) children[li].assign(static_cast<size_t>(lv[li].ncomp), {});
        for (size_t li = 1; li < lv.size(); ++li)
            for (int c = 0; c < lv[li].ncomp; ++c) {
                const int par = lv[li].parent[static_cast<size_t>(c)];
                if (par >= 0 && par < lv[li - 1].ncomp) children[li - 1][static_cast<size_t>(par)].push_back(c);
            }
        std::vector<std::vector<char>> done(lv.size());
        for (size_t li = 0; li < lv.size(); ++li) done[li].assign(static_cast<size_t>(lv[li].ncomp) + 1, 0);
        std::function<void(size_t, int)> visit = [&](size_t li, int c) {
            if (done[li][static_cast<size_t>(c + 1)]) return;
            done[li][static_cast<size_t>(c + 1)] = 1;
            std::vector<Pass> set;
            for (const Pass &ps : lv[li].passes)
                if (ps.comp == c) set.push_back(ps);
            if (!set.empty()) emitSet(std::move(set), lv[li].z);
            if (li + 1 < lv.size() && c >= 0)
                for (int ch : children[li][static_cast<size_t>(c)]) visit(li + 1, ch);
        };
        for (size_t li = 0; li < lv.size(); ++li) {
            if (ctx.progress && !ctx.progress(0.6 + 0.3 * double(li) / lv.size())) {
                op.path = Toolpath{};
                op.warnings << QStringLiteral("Hesap iptal edildi.");
                return false;
            }
            for (int c = -1; c < lv[li].ncomp; ++c) visit(li, c);
        }
    } else {
        for (size_t li = 0; li < lv.size(); ++li) {
            if (ctx.progress && !ctx.progress(0.6 + 0.3 * double(li) / lv.size())) {
                op.path = Toolpath{};
                op.warnings << QStringLiteral("Hesap iptal edildi.");
                return false;
            }
            op.path.levelStarts.push_back(op.path.moves.size());
            emitSet(lv[li].passes, lv[li].z);
        }
    }

    // ---- Ara kaba: ana seviyeler arasındaki basamaklarda kalan malzeme ----
    if (p.interRough) {
        const double is = p.interStep > 0 ? p.interStep : std::max(0.05, p.stepDown / 2.0);
        std::vector<double> mains = zs;
        mains.push_back(top);
        std::sort(mains.begin(), mains.end(), std::greater<double>());
        std::vector<double> inter;
        for (size_t k = 0; k + 1 < mains.size(); ++k)
            for (double z = mains[k] - is; z > mains[k + 1] + 0.05; z -= is) inter.push_back(z);
        std::sort(inter.begin(), inter.end(), std::greater<double>());
        const double lim = (R / res) * (R / res);
        int interCount = 0;
        for (double z : inter) {
            std::vector<unsigned char> mat(N, 0);
            bool any = false;
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const size_t id = static_cast<size_t>(j) * nx + i;
                    if (hm.at(i, j) < z - 0.01 && stockTop[id] > z + bottomRise + 0.05 && (regionMask.empty() || regionMask[id])) {
                        mat[id] = 1;
                        any = true;
                    }
                }
            if (!any) continue;
            const std::vector<float> d2 = distanceTransformSq(mat, nx, ny);
            std::vector<unsigned char> cut(N, 0);
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const size_t id = static_cast<size_t>(j) * nx + i;
                    cut[id] = reachable(i, j, z) && d2[id] <= lim && (regionMask.empty() || regionMask[id]);
                }
            std::vector<Pass> ps;
            genPasses(cut, ps);
            if (ps.empty()) continue;
            ++interCount;
            atLevel = false;
            emitSet(std::move(ps), z);
        }
        if (interCount > 0) op.warnings << QStringLiteral("Ara kaba: %1 ara seviyede basamak malzemesi alındı.").arg(interCount);
    }

    if (p.endRetract == 0) b.retract();
    if (plungeNoCenter > 0)
        op.warnings << QStringLiteral("%1 yerde malzemeye dik dalış var; takımın merkezden kestiğinden emin olun (Yaklaşma > Takım merkezi işler).")
                           .arg(plungeNoCenter);
    if (op.path.empty())
        op.warnings << (ref ? QStringLiteral("Önceki takımın bıraktığı artık malzeme bulunamadı.") : QStringLiteral("Kaldırılacak malzeme bulunamadı."));
    return !op.path.empty();
}
