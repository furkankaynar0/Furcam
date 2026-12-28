#include "StockBody.h"
#include "Roughing.h"
#include "Parallel.h"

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
    int ring = 0;  // Kesim sırası: aynı bölgede büyük olan önce (forma göre: uzak halka önce, duvar pasosu en son)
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
    // Gerçek kalan malzeme: takımın kalan yüzeye değeceği uç yükseklikleri. Takım restMin kadar inceltilir; böylece
    // bundan ince kalan malzeme (yan duvarda pay farkı, basamak izi) için yol çıkmaz.
    const bool real = !ref && ctx.rest;
    const bool rested = ref || real;
    HeightMap restTop, restCl, restWeak;
    double restThin = 0;
    if (real) {
        restThin = std::min(std::max(p.restMin, 1.2 * std::max(res, ctx.rest->res)), 0.45 * D);
        restTop = hm;
        restTop.src.reset();
        restTop.cellTri.clear();
        const HeightMap &rs = *ctx.rest;
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const int ri = static_cast<int>(std::lround((cl.xAt(i) - rs.x0) / rs.res)), rj = static_cast<int>(std::lround((cl.yAt(j) - rs.y0) / rs.res));
                restTop.at(i, j) = rs.inside(ri, rj) ? rs.at(ri, rj) : static_cast<float>(rs.floorZ);
            }
        restTop.buildIndex();
        auto thinCl = [&](double w) {
            Tool thin = tool;
            thin.diameter = D - 2 * w;
            thin.cornerRadius = std::clamp(tool.cornerRadius - w, 0.0, thin.diameter / 2.0);
            return computeClMap(restTop, thin, 0);
        };
        restCl = thinCl(restThin);
        restWeak = thinCl(0.05);
    }
    const int dil = std::max(1, static_cast<int>(std::ceil(0.3 * R / res)));
    auto buildRestMask = [&](double z) {
        if (real) {
            std::vector<unsigned char> m(N);
            for (size_t q = 0; q < N; ++q) m[q] = cl.z[q] <= z + 1e-4 && restCl.z[q] > z + restThin ? 1 : 0;
            // Kalın artığın çevresinde (yarıçap kadar) incelen kenarları da temizlenir; tek başına ince artığa gidilmez
            const std::vector<float> d2 = distanceTransformSq(m, nx, ny);
            const double lim = (R / res) * (R / res);
            for (size_t q = 0; q < N; ++q) m[q] = m[q] || (d2[q] <= lim && restWeak.z[q] > z + 0.05) ? 1 : 0;
            // İnce şeritte paso çıkabilsin diye bölge biraz genişler (takımın giremediği yer cut maskesinde zaten elenir)
            const std::vector<float> g2 = distanceTransformSq(m, nx, ny);
            for (size_t q = 0; q < N; ++q) m[q] = g2[q] <= float(dil * dil) ? 1 : 0;
            return m;
        }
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
    if (real)
        for (size_t q = 0; q < N; ++q) stockTop[q] = std::max(hm.z[q], std::min(static_cast<float>(top), restTop.z[q]));
    // Ham parça dışı havadır (yalnız model varsa model): havada pasolar elenir, havadan girişte rampa gerekmez
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const double x = cl.xAt(i), y = cl.yAt(j);
            if (x < sx0 - 1e-9 || x > sx1 + 1e-9 || y < sy0 - 1e-9 || y > sy1 + 1e-9 || !ctx.inStockXY(x, y, sOff)) stockTop[static_cast<size_t>(j) * nx + i] = hm.at(i, j);
        }
    if (ctx.stockBody) {  // gerçek kütük: üstünde malzeme olmayan yerler havadır
        const std::vector<float> body = stockBodyTops(*ctx.stockBody, cl.x0, cl.y0, res, nx, ny);
        for (size_t q = 0; q < N; ++q)
            stockTop[q] = body[q] <= kEmptyStock ? hm.z[q] : std::max(hm.z[q], std::min(stockTop[q], body[q] + float(sOff)));
    }
    // Bir doğru parçasının etrafındaki (kapsül) hücreler: satır satır yalnız kapsülün kestiği aralık gezilir
    auto forCapsule = [&](QPointF a, QPointF c, double rad, auto &&fn) {
        const double r2 = rad * rad;
        const QPointF d = c - a;
        const double dd = d.x() * d.x() + d.y() * d.y();
        const int j0 = std::max(0, static_cast<int>(std::ceil((std::min(a.y(), c.y()) - rad - cl.y0) / res - 1e-9)));
        const int j1 = std::min(ny - 1, static_cast<int>(std::floor((std::max(a.y(), c.y()) + rad - cl.y0) / res + 1e-9)));
        for (int j = j0; j <= j1; ++j) {
            const double y = cl.yAt(j);
            // Bu satırda kapsülün x aralığı (dışbükey: uç dairelerin ve şeridin aralıklarının zarfı)
            double xlo = 1e300, xhi = -1e300;
            for (QPointF e : {a, c}) {
                const double h2 = r2 - (y - e.y()) * (y - e.y());
                if (h2 >= 0) {
                    const double h = std::sqrt(h2);
                    xlo = std::min(xlo, e.x() - h);
                    xhi = std::max(xhi, e.x() + h);
                }
            }
            if (dd > 1e-12 && std::abs(d.y()) > 1e-12) {
                // Şerit: 0 <= t <= 1 ve |dik uzaklık| <= rad; ikisi de x'te doğrusal
                const double L = std::sqrt(dd);
                double lo = -1e300, hi = 1e300;
                auto clampLin = [&](double k, double m, double vmin, double vmax) {  // vmin <= k*x + m <= vmax
                    if (std::abs(k) < 1e-15) {
                        if (m < vmin || m > vmax) lo = 1e300, hi = -1e300;
                        return;
                    }
                    double x1 = (vmin - m) / k, x2 = (vmax - m) / k;
                    if (x1 > x2) std::swap(x1, x2);
                    lo = std::max(lo, x1);
                    hi = std::min(hi, x2);
                };
                clampLin(d.x() / dd, ((-a.x()) * d.x() + (y - a.y()) * d.y()) / dd, 0.0, 1.0);
                clampLin(-d.y() / L, ((-a.x()) * -d.y() + (y - a.y()) * d.x()) / L, -rad, rad);
                if (lo <= hi) xlo = std::min(xlo, lo), xhi = std::max(xhi, hi);
            } else if (dd > 1e-12 && std::abs(y - a.y()) <= rad) {
                xlo = std::min(xlo, std::min(a.x(), c.x()));
                xhi = std::max(xhi, std::max(a.x(), c.x()));
            }
            if (xlo > xhi) continue;
            const int i0 = std::max(0, static_cast<int>(std::ceil((xlo - cl.x0) / res - 1e-9)));
            const int i1 = std::min(nx - 1, static_cast<int>(std::floor((xhi - cl.x0) / res + 1e-9)));
            for (int i = i0; i <= i1; ++i) {
                const double qx = cl.xAt(i) - a.x(), qy = y - a.y();
                double t = dd > 1e-12 ? (qx * d.x() + qy * d.y()) / dd : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                const double ex = qx - d.x() * t, ey = qy - d.y() * t;
                if (ex * ex + ey * ey <= r2) fn(static_cast<size_t>(j) * nx + i);
            }
        }
    };
    const int rCells = static_cast<int>(std::ceil((R + res) / res));
    const double bottomRise = tool.type == ToolType::BallEndMill ? R : tool.cornerRadius;
    auto stamp = [&](QPointF a, QPointF c, double z) {
        const float zr = static_cast<float>(z + bottomRise);
        if (R - res <= 0) return;
        forCapsule(a, c, R - res, [&](size_t q) {
            float &st = stockTop[q];
            st = std::min(st, std::max(zr, hm.z[q]));
        });
    };
    // Kapsül (takım yarıçapı + bir hücre) içindeki en yüksek ham parça / model noktası
    auto stockMaxAlong = [&](QPointF a, QPointF c) {
        double mx = -1e30;
        forCapsule(a, c, rCells * res, [&](size_t q) { mx = std::max<double>(mx, stockTop[q]); });
        return mx;
    };
    // Pasonun takım izinde kaldırılacak malzeme var mı (model üstündeki ham parça, takım tabanının üstünde)
    auto hasMaterial = [&](const std::vector<QPointF> &pts, bool closed, double z) {
        const double zr = z + bottomRise + 0.05;
        bool any = false;
        const size_t n = pts.size();
        for (size_t k = 0; k < n && !any; ++k) {
            if (k + 1 == n && !closed && n > 1) break;
            const QPointF a = pts[k], c = n == 1 ? pts[k] : pts[(k + 1) % n];
            forCapsule(a, c, R, [&](size_t q) {
                if (!any && stockTop[q] > std::max<double>(zr, hm.z[q] + 0.05)) any = true;
            });
        }
        return any;
    };

    // ---- Bir seviyenin pasoları (forma göre: parçanın formunu izleyen ofset halkaları, paralel: açılı tarama) ----
    auto smoothP = [&](PathsD P) {
        if (!p.smoothCorners || P.empty()) return P;
        const double r = p.minRadius > 0 ? p.minRadius : 0.2 * R;
        return InflatePaths(InflatePaths(P, -r, JoinType::Round, EndType::Polygon), r, JoinType::Round, EndType::Polygon);
    };
    auto rectPath = [](double x0, double y0, double x1, double y1) { return PathD{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; };
    // Pasoların kalabileceği dikdörtgen: takım taşma çerçevesinin biraz içi (çerçeve kenarı duvar değil, hava) ve
    // takımın ham parçaya yetişebildiği alan (dışındaki pasolar tamamen havada)
    const double frameIn = 1.6 * res;
    const double reach = std::max(res, R - res);
    const RectD clipRect(std::max(rx0 + frameIn, sx0 - reach), std::max(ry0 + frameIn, sy0 - reach), std::min(rx1 - frameIn, sx1 + reach),
                         std::min(ry1 - frameIn, sy1 + reach));
    const double frameOut = std::min({sx0 - clipRect.left, sy0 - clipRect.top, clipRect.right - sx1, clipRect.bottom - sy1});
    auto insideClip = [&](const PathD &pth) {
        for (const PointD &q : pth)
            if (q.x <= clipRect.left || q.x >= clipRect.right || q.y <= clipRect.top || q.y >= clipRect.bottom) return false;
        return true;
    };
    // Kapalı sınırlardan pasolar: çerçevede / havada kalan kısımlar atılır, kalan yaylar açık paso olur
    auto loopsToPasses = [&](const PathsD &loops, int ring, std::vector<Pass> &out) {
        for (const PathD &pth : loops) {
            if (pth.size() < 3) continue;
            std::vector<PathD> pieces;
            bool closed = insideClip(pth);
            if (closed) {
                pieces.push_back(pth);
            } else {
                PathD line = pth;
                line.push_back(pth.front());
                PathsD parts = RectClipLines(clipRect, line, 4);
                // Sınırın başlangıç noktası içerideyse yay ikiye bölünür: uçlar birleştirilir
                if (parts.size() >= 2) {
                    PathD &f = parts.front(), &l = parts.back();
                    if (std::hypot(f.front().x - l.back().x, f.front().y - l.back().y) < 1e-3) {
                        l.insert(l.end(), f.begin() + 1, f.end());
                        parts.erase(parts.begin());
                    } else if (std::hypot(l.front().x - f.back().x, l.front().y - f.back().y) < 1e-3) {
                        f.insert(f.end(), l.begin() + 1, l.end());
                        parts.pop_back();
                    }
                }
                for (PathD &q : parts) {
                    double len = 0;
                    for (size_t k = 1; k < q.size(); ++k) len += std::hypot(q[k].x - q[k - 1].x, q[k].y - q[k - 1].y);
                    if (q.size() >= 2 && len > 2 * res) pieces.push_back(std::move(q));
                }
            }
            for (const PathD &q : pieces) {
                Pass ps;
                ps.closed = closed;
                ps.ring = ring;
                for (const PointD &pt : q) ps.pts.emplace_back(pt.x, pt.y);
                if (!p.climb) std::reverse(ps.pts.begin(), ps.pts.end());
                out.push_back(std::move(ps));
            }
        }
    };
    // Forma göre: halkalar parçanın (kesilemeyen bölgelerin) formundan dışa doğru ofsetlenir; ham parça çerçevesi
    // duvar sayılmaz. Kapalı cepte bu, cep duvarından içe ofsettir (ortadan duvara doğru kesilir); maça gibi açık
    // bölgelerde takım havadan girer ve dıştan parçaya doğru ilerler. Uzak halka önce, duvar halkası en son.
    auto formPasses = [&](const PathsD &base, double firstOff, std::vector<Pass> &out) {
        const double pad = 2 * res;
        PathsD obst = Difference(PathsD{rectPath(rx0 - pad, ry0 - pad, rx1 + pad, ry1 + pad)}, base, FillRule::NonZero, 4);
        obst = Intersect(obst, PathsD{rectPath(rx0 + frameIn, ry0 + frameIn, rx1 - frameIn, ry1 - frameIn)}, FillRule::NonZero, 4);
        obst = InflatePaths(InflatePaths(obst, -0.6 * res, JoinType::Round, EndType::Polygon, 2.0, 4), 0.6 * res, JoinType::Round,
                            EndType::Polygon, 2.0, 4);
        std::vector<PathsD> rings;
        rings.push_back(smoothP(base));
        const PathsD reachP{rectPath(clipRect.left, clipRect.top, clipRect.right, clipRect.bottom)};
        if (obst.empty()) {
            // İzlenecek form yok (tamamen açık seviye, ör. ham parça üstü): çerçeveden içe halkalar. Çerçeve havada
            // olduğundan dıştan içe kesilir (takım havadan girer, ortada malzemeye rampa yapılmaz).
            double off = firstOff;
            for (int k = 0; k < 4000; ++k) {
                PathsD q = InflatePaths(base, -off, JoinType::Round, EndType::Polygon, 2.0, 4);
                if (q.empty()) break;
                rings.push_back(smoothP(q));
                off += step;
            }
            const int K = static_cast<int>(rings.size());
            for (int k = 0; k < K; ++k) {
                for (const PathD &pth : rings[static_cast<size_t>(k)]) {
                    if (pth.size() < 3) continue;
                    Pass ps;
                    ps.closed = true;
                    ps.ring = K - 1 - k;
                    for (const PointD &q : pth) ps.pts.emplace_back(q.x, q.y);
                    if (!p.climb) std::reverse(ps.pts.begin(), ps.pts.end());
                    out.push_back(std::move(ps));
                }
            }
            return;
        }
        // Büyütme adım adım yapılır ve her adımda sadeleştirilir: tek seferde büyük ofset çok köşeli sınırda
        // çok yavaştı (her köşenin yayı diğerleriyle kesişir)
        const double arcTol = 0.005;
        obst = SimplifyPaths(obst, 0.3 * res, true);
        PathsD grown = obst;
        double grownBy = 0;
        double off = firstOff;
        for (int k = 0; k < 4000; ++k) {
            grown = SimplifyPaths(InflatePaths(grown, off - grownBy, JoinType::Round, EndType::Polygon, 2.0, 4, arcTol), 0.005, true);
            grownBy = off;
            PathsD rest = Difference(base, grown, FillRule::NonZero, 4);
            if (rest.empty() || Intersect(rest, reachP, FillRule::NonZero, 4).empty()) break;
            rings.push_back(smoothP(rest));
            off += step;
        }
        for (int k = static_cast<int>(rings.size()) - 1; k >= 0; --k) loopsToPasses(rings[static_cast<size_t>(k)], k, out);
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
            if (!base.empty()) formPasses(base, finalW > 0 ? finalW : step, out);
            if (!narrow.empty()) scanPasses(narrow, out);
            return;
        }
        scanPasses(cut, out);
    };
    scanPasses = [&](const std::vector<unsigned char> &cut, std::vector<Pass> &out) {
        // Duvar boyunca her zaman bir kontur pasosu: taramanın duvara paralel kenarlarda bıraktığı (yan paso
        // kadar) malzemeyi alır. Tarama duvardan bu kadar içeride biter; çerçevedeki ince şeritler kısa pasolara bölünmez.
        // Artık işlemede bölge sınırı çoğunlukla önceki takımın bıraktığı malzemenin kenarıdır (duvar değil): otomatik
        // duvar pasosu yalnız normal kabada
        const bool autoWall = finalW > 0 || !ref;
        const double wallW = finalW > 0 ? finalW : autoWall ? std::min(0.5 * step, 0.5 * R) : 0.0;
        std::vector<unsigned char> inner = cut;
        if (wallW > 0) {
            std::vector<unsigned char> notCut(N);
            for (size_t q = 0; q < N; ++q) notCut[q] = cut[q] && inReg(static_cast<int>(q % nx), static_cast<int>(q / nx)) ? 0 : 1;
            // Çerçeve (ham parça dışı taşma sınırı) duvar sayılmaz
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i)
                    if (!inReg(i, j)) notCut[static_cast<size_t>(j) * nx + i] = 0;
            const std::vector<float> d2 = distanceTransformSq(notCut, nx, ny);
            const double lim = (wallW / res) * (wallW / res);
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
                    ps.ring = 1;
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
        if (autoWall) {
            const PathsD base = rough::maskToPaths(cut, nx, ny, cl.x0, cl.y0, res);
            if (!base.empty()) loopsToPasses(smoothP(base), 0, out);
        }
    };

    // Pasoların yalnız mask içindeki parçaları; aradaki kısa boşluk (takım çapı kadar) atlanmaz, kesmeden geçilir
    auto keepOnMask = [&](const std::vector<Pass> &in, const std::vector<unsigned char> &mask, std::vector<Pass> &out) {
        auto onMask = [&](QPointF q) {
            int i, j;
            cellOf(q, i, j);
            return cl.inside(i, j) && mask[static_cast<size_t>(j) * nx + i] != 0;
        };
        for (const Pass &ps : in) {
            std::vector<QPointF> d;  // sık noktalı yol
            std::vector<char> keep;
            const size_t n = ps.pts.size();
            for (size_t k = 0; k + (ps.closed ? 0 : 1) < n; ++k) {
                const QPointF a = ps.pts[k], c = ps.pts[(k + 1) % n];
                const int m = std::max(1, static_cast<int>(std::ceil(hyp(a, c) / res)));
                for (int s = 0; s < m; ++s) d.push_back(a + (c - a) * (double(s) / m));
            }
            if (!ps.closed) d.push_back(ps.pts.back());
            const size_t dn = d.size();
            keep.resize(dn);
            size_t first = dn;  // kapalı halkada başlangıç: içeri ilk girilen nokta
            for (size_t k = 0; k < dn; ++k) keep[k] = onMask(d[k]) ? 1 : 0;
            if (std::all_of(keep.begin(), keep.end(), [](char c) { return c != 0; })) {
                out.push_back(ps);
                continue;
            }
            if (ps.closed) {
                for (size_t k = 0; k < dn && first == dn; ++k)
                    if (keep[k] && !keep[(k + dn - 1) % dn]) first = k;
                if (first == dn) continue;
                std::rotate(d.begin(), d.begin() + static_cast<std::ptrdiff_t>(first), d.end());
                std::rotate(keep.begin(), keep.begin() + static_cast<std::ptrdiff_t>(first), keep.end());
            }
            const size_t gapMax = static_cast<size_t>(std::ceil(D / res));
            for (size_t k = 0; k < dn;) {
                if (!keep[k]) {
                    ++k;
                    continue;
                }
                size_t last = k;
                for (size_t q = k + 1; q < dn && q - last <= gapMax; ++q)
                    if (keep[q]) last = q;
                Pass part;
                part.ring = ps.ring;
                for (size_t q = k; q <= last; ++q) {
                    const size_t c = part.pts.size();
                    // Aynı doğrultudaki ara noktalar atılır
                    if (c >= 2) {
                        const QPointF u = part.pts[c - 1] - part.pts[c - 2], v = d[q] - part.pts[c - 1];
                        if (std::abs(u.x() * v.y() - u.y() * v.x()) < 1e-6 * std::max(1.0, std::hypot(u.x(), u.y())) && u.x() * v.x() + u.y() * v.y() > 0) part.pts.pop_back();
                    }
                    part.pts.push_back(d[q]);
                }
                if (part.pts.size() >= 2) out.push_back(std::move(part));
                k = last + 1;
            }
        }
    };

    // ---- Tüm seviyeleri üret ----
    // Seviyelerin kesim bölgesi ve pasoları birbirinden bağımsız: gruplar hâlinde bütün çekirdeklerde üretilir.
    // Üst-alt bölge ilişkisi (parent) sonra sırayla kurulur.
    std::vector<Level> lv;
    std::vector<int> prevLabels;
    std::vector<Level> ready;
    std::vector<std::vector<int>> readyLabels;
    const size_t group = std::clamp(std::thread::hardware_concurrency(), 1u, 16u);
    auto buildLevel = [&](double z, Level &L, std::vector<int> &labels) {
        std::vector<unsigned char> rest;
        if (rested) rest = buildRestMask(z);
        std::vector<unsigned char> cut(N, 0);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const size_t id = static_cast<size_t>(j) * nx + i;
                cut[id] = reachable(i, j, z) && (regionMask.empty() || regionMask[id]) && (!rested || rest[id]);
            }
        rough::applyIslandOffset(cut, nx, ny, res, p.islandOffset);
        L.z = z;
        if (real) {
            // Pasolar normal kabadaki gibi parçanın formundan üretilir (duvar pasosu dahil), sonra yalnız malzemenin
            // kaldığı yerlerdeki parçaları alınır
            std::vector<unsigned char> all(N, 0);
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const size_t id = static_cast<size_t>(j) * nx + i;
                    all[id] = reachable(i, j, z) && (regionMask.empty() || regionMask[id]);
                }
            rough::applyIslandOffset(all, nx, ny, res, p.islandOffset);
            if (std::any_of(cut.begin(), cut.end(), [](unsigned char c) { return c != 0; })) {
                std::vector<Pass> whole;
                genPasses(all, whole);
                keepOnMask(whole, cut, L.passes);
            }
        } else {
            genPasses(cut, L.passes);
        }
        L.ncomp = rough::labelComponents(cut, nx, ny, labels);
    };
    for (size_t li = 0; li < zs.size(); ++li) {
        const double z = zs[li];
        if (ctx.progress && !ctx.progress(0.1 + 0.5 * double(li) / zs.size())) {
            op.path = Toolpath{};
            op.warnings << QStringLiteral("Hesap iptal edildi.");
            return false;
        }
        if (li % group == 0) {
            const size_t cnt = std::min(group, zs.size() - li);
            ready.assign(cnt, Level{});
            readyLabels.assign(cnt, {});
            parallelFor(static_cast<int>(cnt), [&](int k) { buildLevel(zs[li + size_t(k)], ready[size_t(k)], readyLabels[size_t(k)]); });
        }
        Level L = std::move(ready[li % group]);
        const std::vector<int> &labels = readyLabels[li % group];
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
    // Çerçeve (pasoların kırpıldığı dikdörtgen) üzerindeki iki nokta arasında çerçeve boyunca kısa yol (boş: biri çerçevede değil)
    auto framePath = [&](QPointF u, QPointF w) -> std::vector<QPointF> {
        const double L = clipRect.left, T = clipRect.top, Rr = clipRect.right, B = clipRect.bottom;
        const double W = Rr - L, H = B - T, P = 2 * (W + H), eps = 1e-3;
        auto param = [&](QPointF q, double &t) {
            if (std::abs(q.y() - T) < eps && q.x() > L - eps && q.x() < Rr + eps) t = q.x() - L;
            else if (std::abs(q.x() - Rr) < eps && q.y() > T - eps && q.y() < B + eps) t = W + (q.y() - T);
            else if (std::abs(q.y() - B) < eps && q.x() > L - eps && q.x() < Rr + eps) t = W + H + (Rr - q.x());
            else if (std::abs(q.x() - L) < eps && q.y() > T - eps && q.y() < B + eps) t = 2 * W + H + (B - q.y());
            else return false;
            return true;
        };
        double tu, tw;
        if (W <= 0 || H <= 0 || !param(u, tu) || !param(w, tw)) return {};
        const double corners[4] = {W, W + H, 2 * W + H, P};
        const QPointF cpt[4] = {QPointF(Rr, T), QPointF(Rr, B), QPointF(L, B), QPointF(L, T)};
        const double fwd = std::fmod(tw - tu + P, P);
        std::vector<QPointF> out{u};
        if (fwd <= P - fwd) {
            for (int r = 0; r < 8; ++r) {
                const int c = r % 4;
                double tc = corners[c] + (r >= 4 ? P : 0);
                if (tc > tu + eps && tc < tu + fwd - eps) out.push_back(cpt[c]);
            }
        } else {
            const double bwd = P - fwd;
            for (int r = 7; r >= 0; --r) {
                const int c = r % 4;
                double tc = corners[c] + (r >= 4 ? 0 : -P);
                if (tc < tu - eps && tc > tu - bwd + eps) out.push_back(cpt[c]);
            }
        }
        out.push_back(w);
        return out;
    };
    auto emitPass = [&](const Pass &ps0, double z) {
        // Havada kalan paso (malzemesi önceki pasolarla alınmış ya da ham parça dışında) kesilmez
        if (!hasMaterial(ps0.pts, ps0.closed, z)) return;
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
        if (!linked && atLevel && (p.linkMethod == 0 || p.linkMethod == 3) && b.hasCur && std::abs(b.cur.z() - z) < 1e-6) {
            // Açık yaylar (forma göre, maça): iki uç da çerçevede (havada) ise çerçeve boyunca seviyede bağlanır
            const std::vector<QPointF> via = framePath(here, a);
            if (!via.empty()) {
                double L = 0;
                for (size_t k = 1; k < via.size(); ++k) L += hyp(via[k - 1], via[k]);
                // Çerçeve ham parçanın dışında: takım ham parça kenarından en fazla (R - çerçeve uzaklığı) kadar
                // malzeme alır; bu yan pasodan küçükse bağlantı güvenli bir kontur kesimidir
                bool ok = (p.linkMethod == 3 || L <= 2 * maxLink) && frameOut >= R - step;
                for (size_t k = 1; k < via.size() && ok; ++k) ok = lineFree(via[k - 1], via[k], z);
                if (ok) {
                    for (size_t k = 1; k < via.size(); ++k) {
                        b.feed(via[k].x(), via[k].y(), z);
                        stamp(via[k - 1], via[k], z);
                    }
                    linked = true;
                }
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
        // Aynı bölgede halka sırası korunur (uzak halka / tarama önce, duvar pasosu sonra): en yakın seçim yalnız
        // bölgesinin kalan en büyük halka numarasındaki pasolar arasından yapılır (tam genişlikte kesime girmez).
        std::map<int, int> maxRing;
        for (const Pass &ps : set) {
            auto it = maxRing.find(ps.comp);
            if (it == maxRing.end() || ps.ring > it->second) maxRing[ps.comp] = ps.ring;
        }
        std::map<int, int> left;  // bölge -> o halkada kalan paso sayısı
        auto refreshRing = [&](int comp) {
            int mr = -1, cnt = 0;
            for (size_t s = 0; s < set.size(); ++s)
                if (!used[s] && set[s].comp == comp) {
                    if (set[s].ring > mr) mr = set[s].ring, cnt = 0;
                    if (set[s].ring == mr) ++cnt;
                }
            maxRing[comp] = mr;
            left[comp] = cnt;
        };
        for (auto &kv : maxRing) refreshRing(kv.first);
        for (size_t n = 0; n < set.size(); ++n) {
            const QPointF here = b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : (p.autoStart ? set.front().pts.front() : QPointF(p.startX, p.startY));
            double best = 1e30;
            size_t bi = 0, bk = 0;
            bool rev = false;
            for (size_t s = 0; s < set.size(); ++s) {
                if (used[s] || set[s].ring != maxRing[set[s].comp]) continue;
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
            if (--left[set[bi].comp] <= 0) refreshRing(set[bi].comp);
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
        op.warnings << (real  ? QStringLiteral("Önceki işlemlerden bu takımın alabileceği malzeme kalmamış.")
                        : ref ? QStringLiteral("Önceki takımın bıraktığı artık malzeme bulunamadı.") : QStringLiteral("Kaldırılacak malzeme bulunamadı."));
    return !op.path.empty();
}
