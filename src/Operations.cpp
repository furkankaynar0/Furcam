#include "Operations.h"

#include "HeightMap.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr double kPi = 3.14159265358979323846;
using namespace Clipper2Lib;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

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
        op.warnings << QStringLiteral("Kontur için çizimden en az bir eleman seçin.");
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
            b.rapid(ring.front().x(), ring.front().y(), zPrev + 1.0);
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
        op.warnings << QStringLiteral("Cep için çizimden en az bir kapalı kontur seçin.");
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
                    b.rapid(ring.front().x(), ring.front().y(), zPrev + 0.5);
                    rampAlongClosed(b, ring, zPrev + 0.5, z, p.rampAngle);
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
        op.warnings << QStringLiteral("Delik için çizimden en az bir daire seçin.");
        return false;
    }
    DrillCycle c;
    c.kind = p.cycle;
    c.topZ = p.topZ;
    c.depthZ = p.bottomZ;
    c.peck = p.peck;
    c.dwell = p.dwell;
    c.rPlane = 2.0;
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

bool computeZLevelRough(Operation &op, const MachiningContext &ctx, const Tool &tool) {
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

    // Takım merkezi ham parça kenarından 0.9R dışarı taşabilir: kenarlar temiz açılır
    const Region reg{ctx.stock.min.x() - 0.9 * R, ctx.stock.min.y() - 0.9 * R, ctx.stock.max.x() + 0.9 * R, ctx.stock.max.y() + 0.9 * R};
    auto cuttable = [&](int i, int j, double z) {
        return cl.inside(i, j) && reg.contains(cl.xAt(i), cl.yAt(j)) && cl.at(i, j) <= z + 1e-6;
    };
    // İki nokta arasındaki düz çizgi z seviyesinde serbest mi?
    auto lineFree = [&](QPointF a, QPointF c, double z) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / (res * 0.5))));
        for (int k = 0; k <= n; ++k) {
            const QPointF q = a + (c - a) * (double(k) / n);
            const int i = static_cast<int>(std::lround((q.x() - cl.x0) / res)), j = static_cast<int>(std::lround((q.y() - cl.y0) / res));
            if (!cuttable(i, j, z)) return false;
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
    double zAbove = top;
    for (double z : zs) {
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
            if (atLevel && lineFree(here, sg.a, z)) {
                b.feed(sg.a.x(), sg.a.y(), z);
            } else {
                // Bir üst seviyede serbestse oradan geç, değilse güvenli yüksekliğe çık
                const double hop = zAbove + 0.5;
                if (atLevel && zAbove < top + 1e-6 && lineFree(here, sg.a, zAbove)) {
                    b.rapid(here.x(), here.y(), hop);
                    b.rapid(sg.a.x(), sg.a.y(), hop);
                } else {
                    b.rapidAbove(sg.a.x(), sg.a.y());
                    b.rapid(sg.a.x(), sg.a.y(), hop);
                }
                rampOnSegment(b, sg.a, sg.c, hop, z, p.rampAngle);
            }
            b.feed(sg.c.x(), sg.c.y(), z);
            atLevel = true;
        }
        zAbove = z;
    }
    b.retract();
    if (op.path.empty()) op.warnings << QStringLiteral("Kaldırılacak malzeme bulunamadı.");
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
    auto clAt = [&](double x, double y) { return cl.sample(x, y); };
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
    bool dir = true;
    for (size_t k = 0; k < rows.size(); ++k) {
        QPointF a = rows[k].first, c = rows[k].second;
        if (!dir) std::swap(a, c);
        if (k == 0) {
            b.rapidAbove(a.x(), a.y());
            const double z0 = clAt(a.x(), a.y());
            b.rapid(a.x(), a.y(), z0 + 2.0);
            b.plunge(a.x(), a.y(), z0);
        } else {
            followLine(QPointF(b.cur.x(), b.cur.y()), a, false);  // Satırlar arası geçiş de yüzeyi takip eder
        }
        followLine(a, c, false);
        dir = !dir;
    }
    b.retract();
    return true;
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
            QStringLiteral("3D Z-seviye kaba işleme"), QStringLiteral("3D paralel bitirme")};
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
    bool ok = false;
    switch (op.type) {
    case OpType::Facing: ok = computeFacing(op, ctx, *tool); break;
    case OpType::Contour2D: ok = computeContour(op, ctx, *tool); break;
    case OpType::Pocket2D: ok = computePocket(op, ctx, *tool); break;
    case OpType::Drilling: ok = computeDrilling(op, ctx, *tool); break;
    case OpType::ZLevelRough: ok = computeZLevelRough(op, ctx, *tool); break;
    case OpType::ParallelFinish: ok = computeParallelFinish(op, ctx, *tool); break;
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
    }
    op.dirty = !ok;
    return ok;
}
