// Ters açılı yerler: T kanal, O-ring yuvası, çıkıntı altı. Üstten inen takımın değemediği yüzeyler T kanal, lolipop ya da
// kırlangıç frezesiyle yandan girilerek işlenir. Model Z'de ince dilimlere bölünür; her yükseklikte takımın kesen
// kısmı, boynu ve tutucusu için yasak bölge ayrı ayrı hesaplanır, yol bu bölgenin sınırında yürür.
#include "Strategies.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <unordered_map>

using namespace Clipper2Lib;

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kPrec = 4;

// Alttan kesen takımın kesiti: uçtan h yukarıda yarıçap
struct Cutter {
    double R = 10, neck = 5, cap = 6, stick = 40, holderR = 25, rc = 0, taper = 0;
    ToolType type = ToolType::TSlot;
    explicit Cutter(const Tool &t) : type(t.type) {
        R = t.diameter / 2;
        neck = t.smallDiameter > 0.05 ? std::min(t.smallDiameter / 2, R) : std::min(t.shankDiameter / 2, R);
        stick = std::max(t.stickout, t.fluteLength);
        holderR = t.holder.noseDiameter / 2;
        cap = std::max(0.2, t.fluteLength);
        if (type == ToolType::Lollipop) cap = R + std::sqrt(std::max(0.0, R * R - neck * neck));
        rc = type == ToolType::TSlot ? std::clamp(t.cornerRadius, 0.0, std::min(R, cap / 2)) : 0;
        if (type == ToolType::Dovetail) taper = 1.0 / std::tan(std::clamp(t.pointAngle, 20.0, 89.0) * kPi / 180.0);
    }
    double at(double h) const {
        h = std::clamp(h, 0.0, cap);
        if (type == ToolType::Lollipop) return std::sqrt(std::max(0.0, R * R - (h - R) * (h - R)));
        if (type == ToolType::Dovetail) return std::max(neck, R - h * taper);
        const double e = std::min(h, cap - h);
        return e >= rc ? R : R - rc + std::sqrt(std::max(0.0, rc * rc - (rc - e) * (rc - e)));
    }
    double maxIn(double h0, double h1) const {
        double r = std::max(at(h0), at(h1));
        if (type == ToolType::Lollipop && h0 < R && h1 > R) r = R;
        if (type == ToolType::TSlot && h0 < cap / 2 && h1 > cap / 2) r = R;
        return r;
    }
};

// Yatay kesit: üçgenler düzlemle kesilir, parçalar uçlarından birleştirilir
PathsD sliceMesh(const std::vector<const Triangle *> &tris, double z) {
    struct Seg { PointD a, b; };
    std::vector<Seg> segs;
    for (const Triangle *t : tris) {
        PointD p[2];
        int n = 0;
        for (int k = 0; k < 3 && n < 2; ++k) {
            QVector3D a = t->v[k], b = t->v[(k + 1) % 3];
            if ((a.z() > z) == (b.z() > z)) continue;
            if (std::make_tuple(b.x(), b.y(), b.z()) < std::make_tuple(a.x(), a.y(), a.z())) std::swap(a, b);  // ortak kenar iki üçgende aynı noktayı versin
            const double u = (z - a.z()) / (double(b.z()) - a.z());
            p[n++] = PointD(a.x() + u * (double(b.x()) - a.x()), a.y() + u * (double(b.y()) - a.y()));
        }
        if (n == 2 && std::hypot(p[0].x - p[1].x, p[0].y - p[1].y) > 1e-6) segs.push_back({p[0], p[1]});
    }
    constexpr double cell = 0.002;
    auto key = [](qint64 i, qint64 j) { return i * 1000003LL ^ j; };
    std::unordered_multimap<qint64, int> ends;
    ends.reserve(segs.size() * 2);
    auto cellOf = [&](double v) { return qint64(std::floor(v / cell)); };
    for (size_t i = 0; i < segs.size(); ++i)
        for (const PointD &p : {segs[i].a, segs[i].b}) ends.emplace(key(cellOf(p.x), cellOf(p.y)), int(i));
    std::vector<char> used(segs.size(), 0);
    PathsD out;
    for (size_t s = 0; s < segs.size(); ++s) {
        if (used[s]) continue;
        used[s] = 1;
        PathD loop{segs[s].a, segs[s].b};
        for (;;) {
            const PointD e = loop.back();
            int best = -1;
            double bd = cell;
            for (int di = -1; di <= 1; ++di)
                for (int dj = -1; dj <= 1; ++dj) {
                    const auto r = ends.equal_range(key(cellOf(e.x) + di, cellOf(e.y) + dj));
                    for (auto it = r.first; it != r.second; ++it) {
                        if (used[size_t(it->second)]) continue;
                        const Seg &q = segs[size_t(it->second)];
                        const double d = std::min(std::hypot(q.a.x - e.x, q.a.y - e.y), std::hypot(q.b.x - e.x, q.b.y - e.y));
                        if (d < bd) bd = d, best = it->second;
                    }
                }
            if (best < 0) break;
            used[size_t(best)] = 1;
            const Seg &q = segs[size_t(best)];
            loop.push_back(std::hypot(q.a.x - e.x, q.a.y - e.y) <= std::hypot(q.b.x - e.x, q.b.y - e.y) ? q.b : q.a);
        }
        if (loop.size() >= 3) out.push_back(std::move(loop));
    }
    return SimplifyPaths(Union(out, FillRule::EvenOdd, kPrec), 0.003);
}

PathsD grow(const PathsD &p, double d) {
    if (p.empty() || std::abs(d) < 1e-6) return p;
    return SimplifyPaths(InflatePaths(p, d, JoinType::Round, EndType::Polygon, 2.0, kPrec, 0.005), 0.002);
}
PathsD unite(const PathsD &a, const PathsD &b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    return Union(a, b, FillRule::NonZero, kPrec);
}
double lengthOf(const PathD &p) {
    double l = 0;
    for (size_t i = 1; i < p.size(); ++i) l += std::hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
    return l;
}
bool insideAny(const PathsD &p, const PointD &q) {
    int in = 0;
    for (const PathD &r : p) {
        const auto k = PointInPolygon(q, r);
        if (k == PointInPolygonResult::IsOn) return false;
        in += k == PointInPolygonResult::IsInside;
    }
    return in % 2 == 1;
}

// Kapalı sınırların, verilen bölgenin içinde kalan parçaları (açık çizgiler); bölünmüş halkanın uçları birleştirilir
PathsD boundaryInside(const PathsD &loops, const PathsD &area, bool ring = true) {
    PathsD open, closed, res;
    for (PathD l : loops) {
        if (l.size() < (ring ? 3u : 2u)) continue;
        if (ring) l.push_back(l.front());
        open.push_back(std::move(l));
    }
    if (open.empty() || area.empty()) return {};
    ClipperD c(kPrec);
    c.AddOpenSubject(open);
    c.AddClip(area);
    c.Execute(ClipType::Intersection, FillRule::NonZero, closed, res);
    auto touch = [](const PointD &a, const PointD &b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-3; };
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < res.size() && !again; ++i)
            for (size_t j = 0; j < res.size() && !again; ++j)
                if (i != j && touch(res[i].back(), res[j].front())) {
                    res[i].insert(res[i].end(), res[j].begin() + 1, res[j].end());
                    res.erase(res.begin() + long(j));
                    again = true;
                }
    }
    return res;
}

struct Level {
    double z = 0;
    PathsD block;   // takım merkezinin giremediği bölge
    PathsD touch;   // takım bu bölgede üstü örtülü bir duvara değiyor
    PathsD above;   // takım bu yüksekliğe üstten inemez (yukarıdaki bütün yüksekliklerin yasak bölgeleri)
    bool critical = false;
    bool work = false;
};
}  // namespace

bool computeUndercut(Operation &op, const MachiningContext &ctx) {
    op.path = Toolpath{};
    op.warnings.clear();
    const OpParams &p = op.p;
    const Tool *tool = ctx.tools ? ctx.tools->find(p.toolNumber) : nullptr;
    if (!tool) {
        op.warnings << QStringLiteral("T%1 programdaki takımlarda yok.").arg(p.toolNumber);
        return false;
    }
    if (tool->type != ToolType::TSlot && tool->type != ToolType::Lollipop && tool->type != ToolType::Dovetail) {
        op.warnings << QStringLiteral("Ters açı için T kanal, lolipop ya da kırlangıç frezesi seçin.");
        return false;
    }
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Ters açı işleme 3D model ister.");
        return false;
    }
    const Cutter cut(*tool);
    if (cut.neck >= cut.R - 0.05) {
        op.warnings << QStringLiteral("Takımın boyun çapı (küçük çap) girilmemiş: T%1 ters açıya giremez.").arg(tool->number);
        return false;
    }
    const double a = std::max(0.0, p.allowance);
    const double zLo = ctx.model.min.z(), zHi = ctx.model.max.z();

    // Yatay yüzler: kanal tabanı ve tavanı
    std::map<qint64, double> up, down;
    for (const Triangle &t : ctx.mesh->triangles) {
        const QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        const float len = n.length();
        if (len < 1e-9f || std::abs(n.z()) < 0.99999f * len) continue;
        (n.z() > 0 ? up : down)[std::llround(t.v[0].z() * 1000.0)] += 0.5 * len;
    }
    double dz = std::clamp(cut.cap / 10, 0.1, 0.5);
    dz = std::max(dz, (zHi - zLo) / 500);
    std::vector<std::pair<double, bool>> marks;
    for (double z = zLo; z < zHi; z += dz) marks.push_back({z, false});
    marks.push_back({zHi, false});
    for (const auto &[k, area] : up)
        if (area > 1) marks.push_back({k / 1000.0, false}), marks.push_back({k / 1000.0 + a, true});
    for (const auto &[k, area] : down)
        if (area > 1) marks.push_back({k / 1000.0, false}), marks.push_back({k / 1000.0 - cut.cap - a, true});
    std::sort(marks.begin(), marks.end());
    std::vector<double> b;  // dilim sınırları
    std::vector<char> crit;
    for (const auto &[z, c] : marks) {
        if (z < zLo - 1e-6 || z > zHi + 1e-6) continue;
        if (!b.empty() && z - b.back() < 1e-3) { crit.back() = crit.back() || c; continue; }
        b.push_back(z);
        crit.push_back(c);
    }
    const int N = int(b.size()) - 1;
    if (N < 1) return false;

    // Dilimler: iki ucundaki kesitlerin birleşimi
    std::vector<std::vector<const Triangle *>> bucket(static_cast<size_t>(N));
    for (const Triangle &t : ctx.mesh->triangles) {
        const double lo = std::min({t.v[0].z(), t.v[1].z(), t.v[2].z()}), hi = std::max({t.v[0].z(), t.v[1].z(), t.v[2].z()});
        for (int k = std::max(0, int(std::upper_bound(b.begin(), b.end(), lo) - b.begin()) - 1); k < N && b[size_t(k)] < hi; ++k) bucket[size_t(k)].push_back(&t);
    }
    auto tick = [&](double f) { return !ctx.progress || ctx.progress(f); };
    std::vector<PathsD> slab(static_cast<size_t>(N)), cum(static_cast<size_t>(N) + 1);
    for (int k = N - 1; k >= 0; --k) {
        const double e = std::min(1e-3, (b[size_t(k) + 1] - b[size_t(k)]) / 4);
        slab[size_t(k)] = unite(sliceMesh(bucket[size_t(k)], b[size_t(k)] + e), sliceMesh(bucket[size_t(k)], b[size_t(k) + 1] - e));
        cum[size_t(k)] = unite(cum[size_t(k) + 1], slab[size_t(k)]);
        if (k % 16 == 0 && !tick(0.3 * (N - k) / N)) return false;
    }
    // Üstü örtülü duvarlar: yalnız bunlara değen yükseklikler işlenir
    std::vector<PathsD> shaded(static_cast<size_t>(N));
    for (int k = 0; k < N; ++k) shaded[size_t(k)] = boundaryInside(slab[size_t(k)], grow(cum[size_t(k) + 1], -0.1));
    // Her yükseklikte yasak bölge
    std::vector<Level> lv(static_cast<size_t>(N) + 1);
    const double tol = 0.012;  // kanalla aynı çaptaki takım sığsın
    for (int k = N; k >= 0; --k) {
        Level &L = lv[size_t(k)];
        L.z = b[size_t(k)];
        L.critical = crit[size_t(k)];
        for (int s = 0; s < N; ++s) {
            const double h0 = b[size_t(s)] - L.z, h1 = b[size_t(s) + 1] - L.z;
            if (h1 <= -a + 1e-4 || h0 >= cut.cap + a - 1e-4 || slab[size_t(s)].empty()) continue;
            const double r = cut.maxIn(h0, h1) + a;
            L.block = unite(L.block, grow(slab[size_t(s)], r - tol));
            if (!shaded[size_t(s)].empty()) L.touch = unite(L.touch, InflatePaths(shaded[size_t(s)], r + 0.05, JoinType::Round, EndType::Butt, 2.0, kPrec, 0.005));
        }
        auto fromHeight = [&](double h) {  // bu yüksekliğin üstündeki bütün model
            const int s = int(std::upper_bound(b.begin(), b.end(), L.z + h + 1e-4) - b.begin()) - 1;
            return s >= 0 && s < N ? cum[size_t(s)] : PathsD();
        };
        L.block = unite(L.block, grow(fromHeight(cut.cap), cut.neck + 0.2));
        L.block = unite(L.block, grow(fromHeight(cut.stick), cut.holderR + 0.5));
        if (k < N) L.above = unite(lv[size_t(k) + 1].above, lv[size_t(k) + 1].block);
        if (k % 8 == 0 && !tick(0.3 + 0.5 * (N - k) / N)) return false;
    }

    // Seviyeler: ters açı olan her yükseklik aralığında en alt, en üst ve arada adım kadar
    const double top = p.useStockTop ? 1e9 : p.topZ, bottom = p.limitBottom ? p.bottomZ : -1e9;
    std::vector<PathsD> pockets(lv.size());
    for (size_t k = 0; k < lv.size(); ++k) {
        if (lv[k].z > top + 1e-6 || lv[k].z < bottom - 1e-6) continue;
        const PathsD hidden = grow(lv[k].above, -0.08);
        const PathsD room = Difference(hidden, lv[k].block, FillRule::NonZero, kPrec);
        double len = 0;
        for (const PathD &r : boundaryInside(boundaryInside(lv[k].block, hidden), lv[k].touch, false)) len = std::max(len, lengthOf(r));
        lv[k].work = len > std::max(1.0, cut.R);
        pockets[k] = room;
    }
    const double step = std::clamp(p.stepDown, 0.05, tool->type == ToolType::Lollipop ? cut.R : cut.cap);
    std::vector<size_t> pick;
    for (size_t k = 0; k < lv.size();) {
        if (!lv[k].work) { ++k; continue; }
        size_t e = k;
        while (e + 1 < lv.size() && lv[e + 1].work) ++e;
        size_t at = k;
        pick.push_back(at);
        while (at < e) {
            size_t n = at + 1;
            while (n < e && lv[n + 1].z <= lv[at].z + step + 1e-6) ++n;
            pick.push_back(at = n);
        }
        k = e + 1;
    }
    if (pick.empty()) {
        op.warnings << QStringLiteral("T%1 hiçbir ters açılı duvara değemiyor (kesme boyu %2, boyun Ø%3). Boyun ağza çarpıyor ya da takım boşluğa sığmıyor olabilir: daha ince boyunlu ya da küçük takım deneyin.")
                           .arg(tool->number).arg(cut.cap, 0, 'g', 4).arg(2 * cut.neck, 0, 'g', 4);
        return false;
    }
    std::reverse(pick.begin(), pick.end());  // yukarıdan aşağı

    // Yol
    const double safe = ctx.stock.max.z() + std::max(1.0, p.safeZ);
    const double ae = std::max(0.05, tool->diameter * std::clamp(p.stepOverPct, 1.0, 100.0) / 100.0);
    int skipped = 0, runs = 0;
    auto add = [&](Move::Type t, double x, double y, double z, float pct = 100) {
        Move m;
        m.type = t;
        m.p = QVector3D(float(x), float(y), float(z));
        m.feedPct = pct;
        if (!op.path.moves.empty() && (op.path.moves.back().p - m.p).length() < 1e-4f) return;
        op.path.moves.push_back(m);
    };
    for (size_t pi = 0; pi < pick.size(); ++pi) {
        if (!tick(0.8 + 0.2 * double(pi) / double(pick.size()))) return false;
        const Level &L = lv[pick[pi]];
        const PathsD hard = grow(L.block, -0.02);          // yol buna girmez
        const PathsD roof = grow(L.above, 0.3);            // bunun dışında üstten inilir
        const PathsD hidden = grow(L.above, -0.08);
        auto clear = [&](const PointD &u, const PointD &v) {
            const double d = std::hypot(v.x - u.x, v.y - u.y);
            const int n = std::max(1, int(std::ceil(d / 0.2)));
            for (int i = 0; i <= n; ++i)
                if (insideAny(hard, PointD(u.x + (v.x - u.x) * i / n, u.y + (v.y - u.y) * i / n))) return false;
            return true;
        };
        auto open = [&](const PointD &q) { return !insideAny(roof, q) && !insideAny(L.block, q); };
        // Noktadan üstü açık yere en kısa düz çıkış
        auto wayOut = [&](const PointD &q, const PointD &along, PointD &out) {
            double best = 1e9;
            std::vector<PointD> dirs{along};
            for (int i = 0; i < 72; ++i) dirs.emplace_back(std::cos(i * kPi / 36), std::sin(i * kPi / 36));
            for (const PointD &d : dirs)
                for (double r = 0.2; r < std::min(best, 400.0); r += 0.2) {
                    const PointD t(q.x + d.x * r, q.y + d.y * r);
                    if (insideAny(hard, t)) break;
                    if (!open(t)) continue;
                    best = r;
                    out = t;
                    break;
                }
            return best < 1e8;
        };
        // Dıştan içe yan pasolar; en son duvar
        std::vector<PathsD> rings;
        for (int j = 0; j < 200; ++j) {
            // Kanal ağzının dışında duvar köşesini dolanmasın: yalnız örtülü duvarın karşısı
            PathsD r = boundaryInside(boundaryInside(j ? grow(L.block, j * ae) : L.block, hidden), grow(L.touch, j * ae), false);
            r.erase(std::remove_if(r.begin(), r.end(), [](const PathD &q) { return lengthOf(q) < 0.5; }), r.end());
            if (r.empty()) break;
            rings.push_back(std::move(r));
        }
        std::reverse(rings.begin(), rings.end());
        // Takım kanala boşluksuz oturuyorsa iki duvarın yolu üst üstedir: tek geçiş yeter
        const PathsD &room = pockets[pick[pi]];
        const bool tight = !room.empty() && grow(room, -0.06).empty();
        if (tight) {
            PathsD once;
            for (const PathD &r : room) {
                size_t u = 0, v = 0;
                double far = -1;
                for (size_t i = 0; i < r.size(); ++i)
                    for (size_t j = i + 1; j < r.size(); ++j)
                        if (const double d = std::hypot(r[i].x - r[j].x, r[i].y - r[j].y); d > far) far = d, u = i, v = j;
                if (far > 0.5) once.push_back(PathD(r.begin() + long(u), r.begin() + long(v) + 1));
            }
            rings.assign(1, once);
        }
        bool down = false;  // takım bu seviyede, açık yerde
        PointD at;
        for (const PathsD &ring : rings)
            for (PathD r : ring) {
                if (p.cutDir != 1) std::reverse(r.begin(), r.end());  // aynı yönlü: parça takımın sağında
                auto dir = [](const PointD &u, const PointD &v) {
                    const double d = std::max(1e-9, std::hypot(u.x - v.x, u.y - v.y));
                    return PointD((u.x - v.x) / d, (u.y - v.y) / d);
                };
                PointD in, out;
                if (!wayOut(r.front(), dir(r.front(), r[1]), in) || !wayOut(r.back(), dir(r.back(), r[r.size() - 2]), out)) {
                    ++skipped;
                    continue;
                }
                if (down && std::hypot(at.x - in.x, at.y - in.y) < 6 * cut.R && clear(at, in)) {
                    add(Move::Feed, in.x, in.y, L.z);
                } else {
                    if (down) add(Move::Rapid, at.x, at.y, safe);
                    add(Move::Rapid, in.x, in.y, safe);
                    add(Move::Rapid, in.x, in.y, std::min(safe, std::max(L.z + 2, double(ctx.stock.max.z()) + 1)));
                    add(Move::Plunge, in.x, in.y, L.z);
                }
                for (const PointD &q : r) add(Move::Feed, q.x, q.y, L.z);
                add(Move::Feed, out.x, out.y, L.z);
                at = out;
                down = true;
                ++runs;
            }
        if (down) add(Move::Rapid, at.x, at.y, safe);
    }
    if (skipped) op.warnings << QStringLiteral("%1 ters açı yerine açık taraftan düz giriş bulunamadı, işlenmedi.").arg(skipped);
    if (!runs) return false;
    op.path.notes << QStringLiteral("Ters açı: takım yandan girer. Üstü açık boşluk (kanal ağzı) önce işlenmiş olmalı");
    op.dirty = false;
    return true;
}
