#include "Operations.h"
#include "Strategies.h"

#include "Adaptive.h"
#include "Checks.h"
#include "HeightMap.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <deque>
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

std::vector<double> levels(double top, double bottom, double step) {
    std::vector<double> z;
    if (step <= 0) step = 1;
    if (bottom >= top) return z;
    const int n = std::max(1, static_cast<int>(std::ceil((top - bottom) / step - 1e-9)));
    for (int k = 1; k <= n; ++k) z.push_back(top - (top - bottom) * k / n);  // eşit paso
    return z;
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

bool computeFacing(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    const double R = tool.diameter / 2.0;
    const double step = std::max(0.05, tool.diameter * p.stepOverPct / 100.0);
    const double x0 = ctx.stock.min.x() - R - 2, x1 = ctx.stock.max.x() + R + 2;
    const double y0 = ctx.stock.min.y() + R * 0.5, y1 = ctx.stock.max.y() - R * 0.5;
    const auto zs = levels(p.topZ, p.bottomZ, p.stepDown);
    if (zs.empty()) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    for (double z : zs) {
        std::vector<double> ys;
        for (double y = y0; y < y1 + 1e-9; y += step) ys.push_back(y);
        if (ys.empty() || ys.back() < y1 - 1e-6) ys.push_back(std::max(y0, y1));
        b.rapidAbove(x0, ys.front());
        b.plunge(x0, ys.front(), z);  // Ham parçanın dışında, havada dalış
        bool dir = true;
        for (size_t k = 0; k < ys.size(); ++k) {
            const double y = ys[k];
            const double xs = dir ? x0 : x1, xe = dir ? x1 : x0;
            b.feed(xs, y, z);
            b.feed(xe, y, z);
            dir = !dir;
        }
        b.retract();
    }
    return true;
}

bool computeContour(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Kontur için çizimden eleman veya modelden unsur seçin.");
        return false;
    }
    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    const double R = tool.diameter / 2.0;
    const auto zs = levels(p.topZ, p.bottomZ, p.stepDown);
    if (zs.empty()) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        std::vector<std::vector<QPointF>> rings;
        if (!pl.closed || p.side == ContourSide::On) {
            rings.push_back(pl.pts);
        } else {
            PathD src = toPath(pl.pts);
            if (Area(src) < 0) std::reverse(src.begin(), src.end());
            const double d = (p.side == ContourSide::Outside ? 1.0 : -1.0) * (R + p.allowance);
            PathsD off = InflatePaths(PathsD{src}, d, JoinType::Round, EndType::Polygon, 2.0, 3);
            if (off.empty()) op.warnings << QStringLiteral("Kontur takım için çok küçük: %1").arg(pl.describe());
            for (auto &o : off) {
                std::vector<QPointF> r = fromPath(o);
                // Tırmanma frezeleme (M03): dış kontur saat yönünde, iç kontur saat yönünün tersinde
                const bool wantCcw = (p.side == ContourSide::Inside) == p.climb;
                if ((Area(o) > 0) != wantCcw) std::reverse(r.begin(), r.end());
                rings.push_back(std::move(r));
            }
        }
        for (auto ring : rings) {
            if (ring.size() < 2) continue;
            const bool closed = pl.closed;
            rotateToNearest(ring, b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : ring.front());
            b.rapidAbove(ring.front().x(), ring.front().y());
            double zPrev = p.topZ;
            b.rapid(ring.front().x(), ring.front().y(), std::max<double>(zPrev, ctx.stock.max.z()) + 1.0);
            for (double z : zs) {
                if (closed) {
                    if (p.side == ContourSide::Outside) {
                        b.plunge(ring.front().x(), ring.front().y(), z);  // Dış konturda başlangıç noktası malzeme dışında
                    } else {
                        rampAlongClosed(b, ring, zPrev, z, p.rampAngle);
                    }
                    closeRing(b, ring, z);
                } else {
                    rampOnSegment(b, ring.front(), ring[1], zPrev, z, p.rampAngle);
                    for (const auto &q : ring) b.feed(q.x(), q.y(), z);
                    // Açık konturda geri dönerek bir sonraki pasoya başlama noktasına gel
                    std::reverse(ring.begin(), ring.end());
                }
                zPrev = z;
            }
            b.retract();
        }
    }
    return !op.path.empty();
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
    PathsD region = Union(src, FillRule::EvenOdd, 3);
    const double R = tool.diameter / 2.0;
    const double step = std::max(0.05, tool.diameter * p.stepOverPct / 100.0);

    // Dıştan içe ofset halkaları; işleme içten dışa yapılır
    std::vector<PathsD> rings;
    PathsD cur = InflatePaths(region, -(R + p.allowance), JoinType::Round, EndType::Polygon, 2.0, 3);
    int guard = 0;
    while (!cur.empty() && guard++ < 5000) {
        rings.push_back(cur);
        cur = InflatePaths(cur, -step, JoinType::Round, EndType::Polygon, 2.0, 3);
    }
    if (rings.empty()) {
        op.warnings << QStringLiteral("Cep takım için çok dar.");
        return false;
    }

    PathBuilder b{op.path, ctx.stock.max.z() + p.safeZ};
    const auto zs = levels(p.topZ, p.bottomZ, p.stepDown);
    if (zs.empty()) {
        op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
        return false;
    }
    double zPrev = p.topZ;
    for (double z : zs) {
        bool first = true;
        for (auto it = rings.rbegin(); it != rings.rend(); ++it) {
            for (const PathD &path : *it) {
                std::vector<QPointF> ring = fromPath(path);
                if (ring.size() < 3) continue;
                // Tırmanma: cep duvarında saat yönünün tersi (adalarda ters yön Clipper'dan gelir)
                if (!p.climb) std::reverse(ring.begin(), ring.end());
                rotateToNearest(ring, b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : ring.front());
                const bool near = b.hasCur && !first && hyp(QPointF(b.cur.x(), b.cur.y()), ring.front()) <= step * 1.5 &&
                                  std::abs(b.cur.z() - z) < 1e-6;
                if (near) {
                    b.feed(ring.front().x(), ring.front().y(), z);  // Komşu halkaya kesişerek geç
                } else {
                    b.rapidAbove(ring.front().x(), ring.front().y());
                    // İlk pasoda ham parça üstüne kadar hızlı in; sonraki pasolarda bir önceki (temizlenmiş) seviyeye kadar
                    const double approach = (z == zs.front()) ? std::max<double>(zPrev, ctx.stock.max.z()) + 1.0 : zPrev + 0.5;
                    b.rapid(ring.front().x(), ring.front().y(), approach);
                    rampAlongClosed(b, ring, approach, z, p.rampAngle);
                }
                closeRing(b, ring, z);
                first = false;
            }
        }
        b.retract();
        zPrev = z;
    }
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
    c.topZ = p.topZ;
    c.depthZ = p.bottomZ;
    c.peck = p.peck;
    c.dwell = p.dwell;
    c.rPlane = std::max(2.0, double(ctx.stock.max.z()) + 1.0 - p.topZ);  // R düzlemi ham parçanın üstünde
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(gi)];
        if (!pl.isCircle) {
            op.warnings << QStringLiteral("Daire olmayan eleman atlandı: %1").arg(pl.describe());
            continue;
        }
        if (tool.type == ToolType::Drill && std::abs(pl.diameter - tool.diameter) > 0.05)
            op.warnings << QStringLiteral("Ø%1 delik, Ø%2 matkapla delinecek.").arg(pl.diameter, 0, 'f', 2).arg(tool.diameter, 0, 'f', 2);
        c.holes.push_back(pl.center);
    }
    if (c.holes.empty()) return false;
    // En yakın komşu sırası: boşta gezinmeyi azaltır
    std::vector<QPointF> ordered;
    std::vector<bool> used(c.holes.size(), false);
    QPointF at = c.holes.front();
    for (size_t k = 0; k < c.holes.size(); ++k) {
        size_t best = 0;
        double bd = 1e300;
        for (size_t i = 0; i < c.holes.size(); ++i)
            if (!used[i] && hyp(c.holes[i], at) < bd) {
                bd = hyp(c.holes[i], at);
                best = i;
            }
        used[best] = true;
        at = c.holes[best];
        ordered.push_back(at);
    }
    c.holes = ordered;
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

bool computeZLevelRough(Operation &op, const MachiningContext &ctx, const Tool &tool, const Tool *ref = nullptr) {
    const OpParams &p = op.p;
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Z-seviye kaba işleme için 3D model gerekli.");
        return false;
    }
    const double R = tool.diameter / 2.0;
    const double extra = std::max({double(ctx.model.min.x() - ctx.stock.min.x()), double(ctx.model.min.y() - ctx.stock.min.y()),
                                   double(ctx.stock.max.x() - ctx.model.max.x()), double(ctx.stock.max.y() - ctx.model.max.y()), 0.0});
    const double res = std::clamp(p.resolution, 0.05, 2.0);
    const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, res, extra + R + 2 * res + 1, ctx.model.min.z());
    const HeightMap cl = computeClMap(hm, tool, p.allowance);
    // Artık işleme: önceki takımın ulaşabildiği seviyeler
    HeightMap clRef;
    if (ref) {
        if (ref->diameter <= tool.diameter + 1e-6) op.warnings << QStringLiteral("Artık işlemede takım, önceki takımdan küçük olmalı.");
        clRef = computeClMap(hm, *ref, p.refAllowance);
    }
    std::vector<unsigned char> restMask;  // o seviyede kesilecek hücreler (artık işleme)
    const int dil = std::max(1, static_cast<int>(std::ceil(0.3 * R / res)));  // önceki yüzeyle hafif bindirme
    auto buildRestMask = [&](double z) {
        const int nx = cl.nx, ny = cl.ny;
        std::vector<unsigned char> a(static_cast<size_t>(nx) * ny, 0), b(a.size(), 0);
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) a[static_cast<size_t>(j) * nx + i] = clRef.at(i, j) > z + 0.05 ? 1 : 0;
        // Ayrılabilir kare genişletme: önceki takımın bıraktığı bölgeyi bu takımın yarıçapının bir kısmı kadar büyüt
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
        restMask = std::move(a);
    };

    // Takım merkezi ham parça kenarından 0.9R dışarı taşabilir: kenarlar temiz açılır
    const Region reg{ctx.stock.min.x() - 0.9 * R, ctx.stock.min.y() - 0.9 * R, ctx.stock.max.x() + 0.9 * R, ctx.stock.max.y() + 0.9 * R};
    // Takımın bu seviyeye oymadan inebildiği hücreler (bağlantı hareketleri için)
    auto reachable = [&](int i, int j, double z) {
        return cl.inside(i, j) && reg.contains(cl.xAt(i), cl.yAt(j)) && cl.at(i, j) <= z + 1e-6;
    };
    // Bu seviyede kesilecek hücreler
    // Seçili unsurlar: takım merkezi yalnız bu bölgede keser
    std::vector<unsigned char> regionMask;
    if (ctx.region) regionMask = rasterizeRegion(*ctx.region, cl.x0, cl.y0, res, cl.nx, cl.ny);
    auto cuttable = [&](int i, int j, double z) {
        if (!reachable(i, j, z)) return false;
        if (!regionMask.empty() && !regionMask[static_cast<size_t>(j) * cl.nx + i]) return false;
        return !ref || restMask[static_cast<size_t>(j) * cl.nx + i] != 0;
    };
    // İki nokta arasındaki düz çizgi z seviyesinde serbest mi?
    auto lineFree = [&](QPointF a, QPointF c, double z) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / (res * 0.5))));
        for (int k = 0; k <= n; ++k) {
            const QPointF q = a + (c - a) * (double(k) / n);
            const int i = static_cast<int>(std::lround((q.x() - cl.x0) / res)), j = static_cast<int>(std::lround((q.y() - cl.y0) / res));
            if (!reachable(i, j, z)) return false;
        }
        return true;
    };

    double minCl = 1e30;
    for (int j = 0; j < cl.ny; ++j)
        for (int i = 0; i < cl.nx; ++i)
            if (reg.contains(cl.xAt(i), cl.yAt(j))) minCl = std::min<double>(minCl, cl.at(i, j));
    const double top = ctx.stock.max.z();
    const double bottom = std::max(minCl, double(ctx.model.min.z()));
    std::vector<double> zs;
    for (double z = top - p.stepDown; z > bottom + 1e-6; z -= p.stepDown) zs.push_back(z);
    zs.push_back(bottom);

    PathBuilder b{op.path, top + p.safeZ};
    const int rowStep = std::max(1, static_cast<int>(std::lround(tool.diameter * p.stepOverPct / 100.0 / res)));

    // Yerel ham parça üst yüzeyi (hızlı geçiş yüksekliği için). Kaba işlemede ham parça üstünden başlar;
    // artık işlemede önceki takımın bırakabileceği en yüksek malzeme tahmin edilir (pasolar arası basamak payıyla).
    std::vector<float> stockTop(static_cast<size_t>(cl.nx) * cl.ny, static_cast<float>(top));
    if (ref) {
        const double margin = std::max(3.0, ref->cornerRadius + 2.5);
        for (int j = 0; j < cl.ny; ++j)
            for (int i = 0; i < cl.nx; ++i) {
                const size_t id = static_cast<size_t>(j) * cl.nx + i;
                stockTop[id] = static_cast<float>(std::min(top, std::max<double>(clRef.at(i, j) + margin, hm.at(i, j))));
            }
    }
    const int rCells = static_cast<int>(std::ceil((R + res) / res));
    const double bottomRise = tool.type == ToolType::BallEndMill ? R : tool.cornerRadius;  // takım ucunun bıraktığı en yüksek iz
    // Kesme hareketinden sonra takımın süpürdüğü hücreleri indir
    auto stamp = [&](QPointF a, QPointF c, double z) {
        const double zr = z + bottomRise;
        const int i0 = std::max(0, static_cast<int>(std::floor((std::min(a.x(), c.x()) - R - cl.x0) / res)));
        const int i1 = std::min(cl.nx - 1, static_cast<int>(std::ceil((std::max(a.x(), c.x()) + R - cl.x0) / res)));
        const int j0 = std::max(0, static_cast<int>(std::floor((std::min(a.y(), c.y()) - R - cl.y0) / res)));
        const int j1 = std::min(cl.ny - 1, static_cast<int>(std::ceil((std::max(a.y(), c.y()) + R - cl.y0) / res)));
        const QPointF d = c - a;
        const double dd = d.x() * d.x() + d.y() * d.y();
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const QPointF q(cl.xAt(i), cl.yAt(j));
                double t = dd > 1e-12 ? ((q.x() - a.x()) * d.x() + (q.y() - a.y()) * d.y()) / dd : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                if (hyp(q, a + d * t) > R - res) continue;  // kenar hücrelerinde emniyetli taraf
                float &st = stockTop[static_cast<size_t>(j) * cl.nx + i];
                st = std::min(st, static_cast<float>(std::max<double>(zr, hm.at(i, j))));  // model yüzeyinin altına inmez
            }
    };
    // Bir doğru boyunca takım yarıçapı içindeki en yüksek ham parça noktası
    auto stockMaxAlong = [&](QPointF a, QPointF c) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
        double mx = -1e30;
        for (int k = 0; k <= n; ++k) {
            const QPointF q = a + (c - a) * (double(k) / n);
            const int ic = static_cast<int>(std::lround((q.x() - cl.x0) / res)), jc = static_cast<int>(std::lround((q.y() - cl.y0) / res));
            for (int j = std::max(0, jc - rCells); j <= std::min(cl.ny - 1, jc + rCells); ++j)
                for (int i = std::max(0, ic - rCells); i <= std::min(cl.nx - 1, ic + rCells); ++i) {
                    if ((i - ic) * (i - ic) + (j - jc) * (j - jc) > rCells * rCells) continue;
                    mx = std::max<double>(mx, stockTop[static_cast<size_t>(j) * cl.nx + i]);
                }
        }
        return mx;
    };
    const double maxLink = 2.0 * tool.diameter;  // daha uzun bağlantılar havada kesme yerine hızlı geçilir
    for (size_t li = 0; li < zs.size(); ++li) {
        const double z = zs[li];
        if (ctx.progress && !ctx.progress(double(li) / zs.size())) {
            op.path = Toolpath{};
            op.warnings << QStringLiteral("Hesap iptal edildi.");
            return false;
        }
        if (ref) buildRestMask(z);
        struct Seg { QPointF a, c; };
        std::vector<Seg> segs;
        bool dir = true;
        for (int j = 0; j < cl.ny; j += rowStep) {
            std::vector<Seg> row;
            int i = 0;
            while (i < cl.nx) {
                while (i < cl.nx && !cuttable(i, j, z)) ++i;
                if (i >= cl.nx) break;
                const int s = i;
                while (i < cl.nx && cuttable(i, j, z)) ++i;
                const int e = i - 1;
                if (e > s) row.push_back({QPointF(cl.xAt(s), cl.yAt(j)), QPointF(cl.xAt(e), cl.yAt(j))});
            }
            if (!dir) {
                std::reverse(row.begin(), row.end());
                for (auto &sg : row) std::swap(sg.a, sg.c);
            }
            segs.insert(segs.end(), row.begin(), row.end());
            dir = !dir;
        }
        bool atLevel = false;
        for (const Seg &sg : segs) {
            const QPointF here(b.cur.x(), b.cur.y());
            if (atLevel && hyp(here, sg.a) <= maxLink && lineFree(here, sg.a, z) &&
                (hyp(here, sg.a) <= 1.5 * rowStep * res + res || stockMaxAlong(here, sg.a) <= z + bottomRise + 0.05)) {
                // Kısa yan adım (sıra atlama) veya temizlenmiş bölge: seviyede kesmeye devam
                b.feed(sg.a.x(), sg.a.y(), z);
                stamp(here, sg.a, z);
            } else {
                // Yol boyunca ham parçanın üstünden geç; çok yüksekse güvenli yüksekliğe çık
                const double startTop = stockMaxAlong(sg.a, sg.a);
                // Takım merkezinin çevresi (0.25R) doluysa rampa gerekir
                double coreTop = -1e30;
                {
                    const int ic = static_cast<int>(std::lround((sg.a.x() - cl.x0) / res)), jc = static_cast<int>(std::lround((sg.a.y() - cl.y0) / res));
                    const int rc = std::max(1, static_cast<int>(std::ceil(0.25 * R / res)));
                    for (int j = std::max(0, jc - rc); j <= std::min(cl.ny - 1, jc + rc); ++j)
                        for (int i = std::max(0, ic - rc); i <= std::min(cl.nx - 1, ic + rc); ++i)
                        {
                            double v = stockTop[static_cast<size_t>(j) * cl.nx + i];
                            // Artık işlemede önceki takımın ulaştığı yer, o takımın seviyesine kadar boş kabul edilir
                            if (ref) v = std::min(v, std::max<double>(clRef.at(i, j), hm.at(i, j)));
                            coreTop = std::max(coreTop, v);
                        }
                }
                double hop = std::max(z, startTop) + 0.5;
                if (b.hasCur && atLevel) {
                    const double pass = std::max(stockMaxAlong(here, sg.a), z) + 0.5;
                    if (pass < top + p.safeZ - 1e-6) {
                        hop = std::max(hop, pass);
                        b.rapid(here.x(), here.y(), hop);
                        b.rapid(sg.a.x(), sg.a.y(), hop);
                    } else {
                        b.rapidAbove(sg.a.x(), sg.a.y());
                        b.rapid(sg.a.x(), sg.a.y(), hop);
                    }
                } else {
                    b.rapidAbove(sg.a.x(), sg.a.y());
                    b.rapid(sg.a.x(), sg.a.y(), hop);
                }
                if (coreTop > z + bottomRise + 0.05) {
                    // Malzeme var: çekirdeğin hemen üstüne kadar dik in, oradan rampayla gir
                    const double rampTop = std::min(hop, coreTop + 0.5);
                    if (rampTop < hop - 1e-6) b.plunge(sg.a.x(), sg.a.y(), rampTop);
                    rampOnSegment(b, sg.a, sg.c, rampTop, z, p.rampAngle);
                }
                else
                    b.plunge(sg.a.x(), sg.a.y(), z);                    // burası zaten boş: doğrudan in
            }
            b.feed(sg.c.x(), sg.c.y(), z);
            stamp(sg.a, sg.c, z);
            atLevel = true;
        }
    }
    b.retract();
    if (op.path.empty())
        op.warnings << (ref ? QStringLiteral("Önceki takımın bıraktığı artık malzeme bulunamadı.") : QStringLiteral("Kaldırılacak malzeme bulunamadı."));
    return !op.path.empty();
}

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
    auto followLine = [&](QPointF a, QPointF c, bool includeFirst) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
        std::vector<QVector3D> pts;
        for (int k = 0; k <= n; ++k) {
            const QPointF q = a + (c - a) * (double(k) / n);
            pts.emplace_back(float(q.x()), float(q.y()), float(clAt(q.x(), q.y())));
        }
        // Basitleştirme: ara nokta, komşularını birleştiren doğruya 0.002 mm'den yakınsa atılır
        std::vector<QVector3D> out;
        out.push_back(pts.front());
        for (size_t k = 1; k + 1 < pts.size(); ++k) {
            const QVector3D &p0 = out.back(), &p1 = pts[k], &p2 = pts[k + 1];
            const QVector3D d = p2 - p0;
            const float len = d.length();
            const float dev = len > 1e-9f ? QVector3D::crossProduct(p1 - p0, d).length() / len : (p1 - p0).length();
            if (dev > 0.002f) out.push_back(p1);
        }
        out.push_back(pts.back());
        for (size_t k = includeFirst ? 0 : 1; k < out.size(); ++k) b.feed(out[k].x(), out[k].y(), out[k].z());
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
    for (size_t k = 0; k < runs.size(); ++k) {
        const QPointF a = runs[k].first, c = runs[k].second;
        const bool link = b.hasCur && b.cur.z() < ctx.stock.max.z() + p.safeZ - 1e-6 && hyp(QPointF(b.cur.x(), b.cur.y()), a) <= 2.0 * step + 1e-6;
        if (link) {
            followLine(QPointF(b.cur.x(), b.cur.y()), a, false);  // Komşu parçaya geçiş de yüzeyi takip eder
        } else {
            b.rapidAbove(a.x(), a.y());
            const double z0 = clAt(a.x(), a.y());
            b.rapid(a.x(), a.y(), std::max<double>(z0 + 2.0, ctx.stock.max.z() + 1.0));  // ham parça üstüne kadar hızlı
            b.plunge(a.x(), a.y(), z0);
        }
        followLine(a, c, false);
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
    auto keepCell = [&](int i, int j) {
        if (!reg.contains(cl.xAt(i), cl.yAt(j))) return false;
        if (p.slopeMode == 0) return true;
        const double s = slopeDeg(cl, i, j);
        return p.slopeMode == 2 ? s >= limit : s < limit;
    };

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
    for (double z = zTop - dz * 0.5; z > zBot + 1e-4; z -= dz) {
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
        if (segs.empty()) continue;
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
        }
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
            const bool nearPrev = b.hasCur && b.cur.z() < ctx.stock.max.z() + p.safeZ - 1e-6 && hyp(here, s0) < 2 * R;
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
            b.rapid(ring.front().x(), ring.front().y(), std::max<double>(p.topZ, ctx.stock.max.z()) + 1.0);
            b.plunge(ring.front().x(), ring.front().y(), z);
            closeRing(b, ring, z);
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

double Toolpath::feedLength() const {
    double L = 0;
    for (size_t i = 1; i < moves.size(); ++i)
        if (moves[i].type != Move::Rapid) L += (moves[i].p - moves[i - 1].p).length();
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
            QStringLiteral("Dairesel yansıtma"),   QStringLiteral("Yüzey formunda işleme")};
}

QString Operation::typeName() const { return opTypeNames().value(static_cast<int>(type)); }

OpParams defaultParams(OpType type, const MachiningContext &ctx) {
    OpParams p;
    const double top = ctx.stock.valid ? ctx.stock.max.z() : 0.0;
    const double modelTop = ctx.model.valid ? ctx.model.max.z() : top;
    switch (type) {
    case OpType::Facing:
        p.topZ = top;
        p.bottomZ = modelTop;
        p.stepDown = std::max(0.1, top - modelTop);
        p.stepOverPct = 70;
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
        break;
    case OpType::Chamfer2D:
        p.topZ = modelTop;
        p.side = ContourSide::Outside;
        p.chamferWidth = 0.5;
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
        p.topZ = modelTop;
        p.bottomZ = modelTop - 0.3;
        p.stepDown = 0.3;
        p.side = ContourSide::On;
        break;
    case OpType::TextEngrave:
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
    }
    return p;
}

bool computeOperation(Operation &op, const MachiningContext &ctx) {
    op.path = Toolpath{};
    op.warnings.clear();
    const Tool *tool = findTool(ctx, op.p.toolNumber);
    if (!tool) {
        op.warnings << QStringLiteral("T%1 takım kütüphanesinde yok.").arg(op.p.toolNumber);
        return false;
    }
    if (!ctx.stock.valid) {
        op.warnings << QStringLiteral("Önce model veya çizim yükleyin (ham parça tanımlı değil).");
        return false;
    }
    // Seçili unsurlar: işleme sınırı ve 2D işlemler için geçici çizim
    std::vector<std::vector<QPointF>> region;
    MachiningContext c2 = ctx;
    Drawing2D featDrawing;
    Operation work = op;  // 2D işlemlerde geometri indeksleri geçici çizime göre değiştirilir
    const bool is2D = op.type == OpType::Contour2D || op.type == OpType::Pocket2D || op.type == OpType::Drilling ||
                      op.type == OpType::Chamfer2D || op.type == OpType::TrochoidalSlot ||
                      op.type == OpType::ThreadMill || op.type == OpType::GunDrill || op.type == OpType::Engrave;
    std::vector<const Feature *> feats;
    std::vector<int> drawIdx;  // feats[k] -> featDrawing indeksi
    if (!op.p.features.empty()) {
        if (!ctx.features) {
            op.warnings << QStringLiteral("Unsur listesi yok: modeli yeniden açın.");
            return false;
        }
        for (int fi : op.p.features)
            if (fi >= 0 && fi < static_cast<int>(ctx.features->size())) feats.push_back(&(*ctx.features)[static_cast<size_t>(fi)]);
        if (feats.empty()) {
            op.warnings << QStringLiteral("Seçili unsurlar artık yok (model değişmiş olabilir); işlemi düzenleyip unsur seçin.");
            return false;
        }
        region = featureRegion(*ctx.features, op.p.features);
        c2.region = &region;
        if (is2D) {
            work.p.geometry.clear();
            drawIdx.clear();
            double top = -1e30, bottom = 1e30;
            for (const Feature *f : feats) {
                Polyline2D pl;
                pl.pts = f->boundary;
                pl.closed = true;
                if (f->type == Feature::Hole) {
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
                if (op.type == OpType::Contour2D || op.type == OpType::Pocket2D || op.type == OpType::TrochoidalSlot)
                    work.p.bottomZ = op.p.bottomZ = bottom;
            }
        }
    }

    bool ok = false;
    if (is2D && !feats.empty() && (op.type == OpType::Drilling || op.type == OpType::GunDrill)) {
        // Delikler derinliklerine göre gruplanır; boydan boya deliklerde matkap ucu 1 mm + uç boyu kadar aşağı iner
        const double tip = tool->type == ToolType::Drill ? tool->diameter / 2.0 / std::tan(tool->pointAngle / 2.0 * kPi / 180.0) : 0.0;
        std::vector<std::pair<std::pair<double, double>, std::vector<int>>> groups;
        for (size_t k = 0; k < feats.size(); ++k) {
            const Feature *f = feats[k];
            if (f->type != Feature::Hole) {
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
        case OpType::Chamfer2D: ok = computeChamfer(work, c2, *tool); break;
        case OpType::TrochoidalSlot: ok = computeTrochoidalSlot(work, c2, *tool); break;
        case OpType::ThreadMill: ok = computeThreadMill(work, c2, *tool); break;
        case OpType::Engrave: work.p.side = ContourSide::On; ok = computeContour(work, c2, *tool); break;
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
        ok = op.type == OpType::ParallelFinish ? computeParallelFinish(op, c2, *tool) : computeZConstFinish(op, c2, *tool);
        if (ok && c2.region) {
            clipToRegion(op.path, *c2.region, ctx.stock.max.z() + op.p.safeZ);
            if (op.path.moves.empty()) {
                op.warnings << QStringLiteral("Seçili unsurlarda bitirme yolu kalmadı.");
                ok = false;
            }
        }
        break;
    case OpType::RestRough: {
        const Tool *ref = findTool(c2, op.p.refToolNumber);
        if (!ref) {
            op.warnings << QStringLiteral("Önceki takım T%1 kütüphanede yok.").arg(op.p.refToolNumber);
            break;
        }
        ok = computeZLevelRough(op, c2, *tool, ref);
        break;
    }
    case OpType::Chamfer2D: ok = computeChamfer(op, c2, *tool); break;
    case OpType::AdaptiveRough: ok = computeAdaptiveRough(op, c2, *tool); break;
    case OpType::TrochoidalSlot: ok = computeTrochoidalSlot(op, c2, *tool); break;
    case OpType::GunDrill: ok = computeDrilling(op, c2, *tool); break;
    case OpType::Engrave: {
        Operation e = op;
        e.p.side = ContourSide::On;
        ok = computeContour(e, c2, *tool);
        op.path = std::move(e.path);
        op.warnings << e.warnings;
        break;
    }
    case OpType::ThreadMill: ok = computeThreadMill(op, c2, *tool); break;
    case OpType::TextEngrave: ok = computeTextEngrave(op, c2, *tool); break;
    case OpType::FloorFinish:
    case OpType::CornerClean:
    case OpType::Scallop:
    case OpType::ProjectCurve:
    case OpType::ProjectBoundary:
    case OpType::ProjectFlow:
    case OpType::ProjectCircular:
        switch (op.type) {
        case OpType::FloorFinish: ok = computeFloorFinish(op, c2, *tool); break;
        case OpType::CornerClean: ok = computeCornerClean(op, c2, *tool); break;
        case OpType::Scallop: ok = computeScallop(op, c2, *tool); break;
        default: ok = computeProjected(op, c2, *tool); break;
        }
        if (ok && c2.region && op.type != OpType::ProjectCurve) {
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
        e.p.slopeMode = 0;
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
