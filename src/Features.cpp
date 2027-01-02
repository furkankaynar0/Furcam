#include "Features.h"

#include "HeightMap.h"
#include "Parallel.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace Clipper2Lib;

namespace {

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
void bbox(const std::vector<QPointF> &pts, QPointF &mn, QPointF &mx) {
    mn = mx = pts.empty() ? QPointF() : pts.front();
    for (const auto &q : pts) {
        mn.setX(std::min(mn.x(), q.x()));
        mn.setY(std::min(mn.y(), q.y()));
        mx.setX(std::max(mx.x(), q.x()));
        mx.setY(std::max(mx.y(), q.y()));
    }
}

// Bölgedeki hücreler için geri çağırma (çift-tek kuralı, satır taraması)
void forCells(const std::vector<std::vector<QPointF>> &polys, const HeightMap &h, const std::function<void(int, int)> &fn) {
    double ymin = 1e300, ymax = -1e300;
    for (const auto &pl : polys)
        for (const auto &q : pl) {
            ymin = std::min(ymin, q.y());
            ymax = std::max(ymax, q.y());
        }
    if (ymin > ymax) return;
    const int j0 = std::max(0, static_cast<int>(std::ceil((ymin - h.y0) / h.res)));
    const int j1 = std::min(h.ny - 1, static_cast<int>(std::floor((ymax - h.y0) / h.res)));
    std::vector<double> xs;
    for (int j = j0; j <= j1; ++j) {
        const double y = h.yAt(j);
        xs.clear();
        for (const auto &pl : polys) {
            const size_t n = pl.size();
            for (size_t k = 0; k < n; ++k) {
                const QPointF a = pl[k], b = pl[(k + 1) % n];
                if ((a.y() <= y) == (b.y() <= y)) continue;
                xs.push_back(a.x() + (y - a.y()) * (b.x() - a.x()) / (b.y() - a.y()));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            const int i0 = std::max(0, static_cast<int>(std::ceil((xs[k] - h.x0) / h.res)));
            const int i1 = std::min(h.nx - 1, static_cast<int>(std::floor((xs[k + 1] - h.x0) / h.res)));
            for (int i = i0; i <= i1; ++i) fn(i, j);
        }
    }
}

std::vector<std::vector<QPointF>> inset(const std::vector<QPointF> &loop, double d) {
    std::vector<std::vector<QPointF>> out;
    for (const PathD &p : InflatePaths(PathsD{toPath(loop)}, -d, JoinType::Round, EndType::Polygon, 2.0, 4)) out.push_back(fromPath(p));
    return out;
}

// Delik ağzındaki havşa / pah: ağız kenarından başlayan koni ve altındaki silindir (üçgenlerden)
void findCone(const Mesh &mesh, Feature &f) {
    const double r = f.diameter / 2;
    struct C { double sinA, area, rMin, zMin; bool top; };
    std::vector<C> cones;
    struct W { double r, z1; };
    std::vector<W> walls;
    for (const Triangle &t : mesh.triangles) {
        double rho[3], zmin = 1e30, zmax = -1e30;
        bool in = true;
        for (int k = 0; k < 3 && in; ++k) {
            const double dx = t.v[k].x() - f.center.x(), dy = t.v[k].y() - f.center.y();
            in = std::abs(dx) < r + 0.1 && std::abs(dy) < r + 0.1 && t.v[k].z() < f.topZ + 0.02;
            if (!in) break;
            rho[k] = std::hypot(dx, dy);
            in = in && rho[k] < r + 0.05;
            zmin = std::min<double>(zmin, t.v[k].z());
            zmax = std::max<double>(zmax, t.v[k].z());
        }
        if (!in) continue;
        const QVector3D cr = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        const double area = cr.length() / 2;
        if (area < 1e-9) continue;
        const double nz = cr.z() / (2 * area);
        if (std::abs(nz) < 0.02) {
            walls.push_back({std::max({rho[0], rho[1], rho[2]}), zmax});
        } else if (nz > 0.02 && nz < 0.985) {
            const double rm = std::min({rho[0], rho[1], rho[2]}), rx = std::max({rho[0], rho[1], rho[2]});
            C *c = nullptr;
            for (C &q : cones)
                if (std::abs(q.sinA - nz) < 0.02) c = &q;
            if (!c) { cones.push_back({nz, 0, 1e30, 1e30, false}); c = &cones.back(); }
            c->area += area;
            c->rMin = std::min(c->rMin, rm);
            c->zMin = std::min(c->zMin, zmin);
            c->top = c->top || (zmax > f.topZ - 0.02 && rx > r - std::max(0.03, 0.02 * r));
        }
    }
    for (const C &c : cones) {
        if (!c.top || c.rMin < 0.4 || c.rMin > r - 0.05) continue;
        const double full = 3.14159265358979 * (r * r - c.rMin * c.rMin) / c.sinA;
        if (c.area < 0.8 * full || c.area > 1.2 * full) continue;
        // koni düz bir silindire inmeli (matkap ucu ya da serbest form değil)
        if (std::none_of(walls.begin(), walls.end(), [&](const W &w) { return std::abs(w.r - c.rMin) < 0.05 && std::abs(w.z1 - c.zMin) < 0.05; })) continue;
        f.coneAngle = std::round(2 * std::asin(c.sinA) * 180 / 3.14159265358979 * 2) / 2;
        f.innerDiameter = 2 * c.rMin;
        f.coneBottomZ = c.zMin;
        return;
    }
}

void addFace(std::vector<Feature> &out, const PolyPathD &node, double z, const HeightMap &hm, double modelBottom) {
    // node: dış sınır; çocukları delikler; deliklerin çocukları yeni dış sınırlar
    const PathD &outer = node.Polygon();
    std::vector<std::vector<QPointF>> holes;
    double area = std::abs(Area(outer));
    for (size_t c = 0; c < node.Count(); ++c) {
        const PolyPathD &h = *node.Child(c);
        holes.push_back(fromPath(h.Polygon()));
        area -= std::abs(Area(h.Polygon()));
        for (size_t g = 0; g < h.Count(); ++g) addFace(out, *h.Child(g), z, hm, modelBottom);
    }
    if (area < 1.0) return;

    Feature f;
    f.type = Feature::Flat;
    f.boundary = fromPath(outer);
    if (Area(outer) < 0) std::reverse(f.boundary.begin(), f.boundary.end());
    f.islands = holes;
    f.topZ = f.bottomZ = z;
    f.area = area;
    QPointF mn, mx;
    bbox(f.boundary, mn, mx);
    f.center = (mn + mx) / 2;
    out.push_back(f);

    // İç sınırlar: aşağı inen açıklıklar delik / cep / boşluk olarak sınıflandırılır
    for (std::vector<QPointF> loop : holes) {
        if (loop.size() < 3) continue;
        const double la = std::abs(Area(toPath(loop)));
        if (la < 0.5) continue;
        double hmin = 1e30, hmax = -1e30;
        const double d1 = 0.3 + hm.res, d2 = 1.2 + 2 * hm.res;
        auto inner = inset(loop, d1);
        if (inner.empty()) inner = {loop};
        std::vector<float> inside;
        forCells(inner, hm, [&](int i, int j) {
            hmin = std::min<double>(hmin, hm.at(i, j));
            hmax = std::max<double>(hmax, hm.at(i, j));
            inside.push_back(hm.at(i, j));
        });
        if (hmin > 1e29) {
            // Çok küçük açıklık: merkezden örnekle
            QPointF mn2, mx2;
            bbox(loop, mn2, mx2);
            hmin = hmax = hm.sample((mn2.x() + mx2.x()) / 2, (mn2.y() + mx2.y()) / 2);
            inside.push_back(static_cast<float>(hmin));
        }
        if (hmin >= z - 0.05) continue;  // Yükselen ada veya kabartma: açıklık değil
        // Baskın taban yüksekliği (en çok hücrenin bulunduğu 0.05 mm aralık)
        double floorZ = hmin;
        bool flatFloor = false;  // hücrelerin çoğu aynı düzlemde: tabanı düz
        {
            std::vector<long> bins;
            bins.reserve(inside.size());
            for (float v : inside) bins.push_back(std::lround(v / 0.05));
            std::sort(bins.begin(), bins.end());
            size_t best = 0, run = 0;
            for (size_t k = 0; k < bins.size(); ++k) {
                run = (k > 0 && bins[k] == bins[k - 1]) ? run + 1 : 1;
                if (run > best) {
                    best = run;
                    floorZ = bins[k] * 0.05;
                }
            }
            flatFloor = !bins.empty() && best * 10 > bins.size() * 3;
        }
        // Duvara yakın şerit: dik duvarlı açıklıkta tabanla aynı yükseklikte, eğimli boşlukta ağza yakın
        std::vector<float> ring;
        {
            std::vector<std::vector<QPointF>> polys = inner;
            for (auto &q : inset(loop, d2)) polys.push_back(q);  // çift-tek: iç şerit dışarıda kalır
            forCells(polys, hm, [&](int i, int j) { ring.push_back(hm.at(i, j)); });
        }
        double ringMed = floorZ;
        if (!ring.empty()) {
            std::nth_element(ring.begin(), ring.begin() + static_cast<long>(ring.size() / 2), ring.end());
            ringMed = ring[ring.size() / 2];
        }
        const bool vertical = std::abs(ringMed - floorZ) < 0.25 * (z - floorZ) + 0.2;

        // Daire uydurma: alan ağırlıklı merkez, ortalama yarıçap
        double cx = 0, cy = 0, a2 = 0;
        for (size_t k = 0; k < loop.size(); ++k) {
            const QPointF p = loop[k], q = loop[(k + 1) % loop.size()];
            const double cr = p.x() * q.y() - q.x() * p.y();
            a2 += cr;
            cx += (p.x() + q.x()) * cr;
            cy += (p.y() + q.y()) * cr;
        }
        const QPointF c = std::abs(a2) > 1e-12 ? QPointF(cx / (3 * a2), cy / (3 * a2)) : loop.front();
        double rSum = 0;
        for (const auto &p : loop) rSum += std::hypot(p.x() - c.x(), p.y() - c.y());
        const double r = rSum / loop.size();
        // Sapma: köşelerle birlikte kenarlar boyunca örneklenmiş noktalar da kontrol edilir
        double dev = 0;
        for (size_t k = 0; k < loop.size(); ++k) {
            const QPointF p = loop[k], q = loop[(k + 1) % loop.size()];
            for (int t = 0; t < 4; ++t) {
                const QPointF m = p + (q - p) * (t / 4.0);
                dev = std::max(dev, std::abs(std::hypot(m.x() - c.x(), m.y() - c.y()) - r));
            }
        }
        const bool circular = loop.size() >= 8 && dev < std::max(0.03, 0.02 * r);

        Feature o;
        o.type = !vertical ? Feature::Cavity : (circular ? Feature::Hole : Feature::Pocket);
        if (Area(toPath(loop)) < 0) std::reverse(loop.begin(), loop.end());
        o.boundary = loop;
        o.topZ = z;
        // Cepte baskın taban. Düz tabanlı delikte (havuz) de: tabanındaki küçük delik bunun derinliği değildir
        const bool counterbore = o.type == Feature::Hole && flatFloor && floorZ > hmin + 0.1;
        o.bottomZ = o.type == Feature::Pocket || counterbore ? std::min(floorZ, z - 0.01) : hmin;
        o.through = (counterbore ? floorZ : hmin) <= modelBottom + 0.01;
        o.area = la;
        if (circular) {
            o.center = c;
            o.diameter = 2 * r;
        } else {
            QPointF mn2, mx2;
            bbox(loop, mn2, mx2);
            o.center = (mn2 + mx2) / 2;
        }
        out.push_back(o);
    }
}

}  // namespace

QString Feature::typeName() const {
    switch (type) {
    case Hole: return QStringLiteral("Delik");
    case Pocket: return variant == ContourOnly ? QStringLiteral("Kontür cep") : QStringLiteral("Cep");
    case Cavity: return QStringLiteral("Serbest form boşluk");
    case Flat: return QStringLiteral("Düz yüzey");
    case Island: return variant == FreeIsland ? QStringLiteral("3 boyut ada") : variant == EdgeIsland ? QStringLiteral("Kontür ada") : QStringLiteral("Ada");
    case OpenPocket: return QStringLiteral("Açık cep");
    case OuterContour: return QStringLiteral("Dış kontür");
    case StepBore: return coneAngle > 0 ? QStringLiteral("Havşa") : QStringLiteral("Delik havuzu");
    }
    return {};
}

QString Feature::describe() const {
    QPointF mn, mx;
    bbox(boundary, mn, mx);
    const QString size = QStringLiteral("%1×%2").arg(mx.x() - mn.x(), 0, 'f', 1).arg(mx.y() - mn.y(), 0, 'f', 1);
    const QString depth = through ? QStringLiteral("boydan boya") : QStringLiteral("derinlik %1").arg(topZ - bottomZ, 0, 'f', 2);
    switch (type) {
    case StepBore:
        return coneAngle > 0 ? QStringLiteral("Havşa Ø%1 / Ø%2, %3° (Z%4)").arg(diameter, 0, 'f', 2).arg(innerDiameter, 0, 'f', 2).arg(coneAngle).arg(topZ, 0, 'f', 2)
                             : QStringLiteral("Havuz Ø%1, %2 (Z%3)").arg(diameter, 0, 'f', 2).arg(depth).arg(topZ, 0, 'f', 2);
    case Hole:
        if (!steps.isEmpty())
            return QStringLiteral("Kademeli delik Ø%1, %2 + %3 (Z%4)").arg(diameter, 0, 'f', 2).arg(depth, steps).arg(topZ, 0, 'f', 2);
        return QStringLiteral("%1 Ø%2, %3 (Z%4)")
            .arg(diameter > 25 && !through ? QStringLiteral("Dairesel cep") : QStringLiteral("Delik"))
            .arg(diameter, 0, 'f', 2)
            .arg(depth)
            .arg(topZ, 0, 'f', 2);
    case Pocket: return QStringLiteral("%1 %2, %3 (Z%4)").arg(typeName(), size, depth).arg(topZ, 0, 'f', 2);
    case Cavity: return QStringLiteral("Serbest form boşluk %1, %2 (Z%3)").arg(size, depth).arg(topZ, 0, 'f', 2);
    case Flat: return QStringLiteral("Düz yüzey Z%1, %2 mm²").arg(topZ, 0, 'f', 2).arg(area, 0, 'f', 0);
    case Island: return QStringLiteral("%1 %2, yükseklik %3 (Z%4)").arg(typeName(), size).arg(topZ - bottomZ, 0, 'f', 2).arg(topZ, 0, 'f', 2);
    case OpenPocket: return QStringLiteral("Açık cep %1, %2 (Z%3)").arg(size, depth).arg(topZ, 0, 'f', 2);
    case OuterContour: return QStringLiteral("Dış kontür %1").arg(size);
    }
    return {};
}

bool Feature::contains(QPointF p) const {
    std::vector<std::vector<QPointF>> polys{boundary};
    if (type == Flat)
        for (const auto &i : islands) polys.push_back(i);
    return regionContains(polys, p);
}

std::vector<Feature> recognizeFeatures(const Mesh &mesh, double res) {
    std::vector<Feature> out;
    if (mesh.empty()) return out;
    const Bounds mb = mesh.bounds();
    if (res <= 0) res = std::clamp(std::sqrt(double(mb.size().x()) * mb.size().y() / 1.5e6), 0.1, 1.0);
    const HeightMap hm = HeightMap::fromMesh(mesh, res, 2.0, mb.min.z());

    // Yukarı bakan yatay üçgenler, Z'ye göre gruplanır
    struct T { double z; size_t i; };
    std::vector<T> ups;
    for (size_t i = 0; i < mesh.triangles.size(); ++i) {
        const Triangle &t = mesh.triangles[i];
        QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        if (n.lengthSquared() < 1e-14) continue;
        n.normalize();
        if (n.z() < 0.9995) continue;
        ups.push_back({(t.v[0].z() + t.v[1].z() + t.v[2].z()) / 3.0, i});
    }
    std::sort(ups.begin(), ups.end(), [](const T &a, const T &b) { return a.z < b.z; });
    struct Group { size_t from, to; double z = 0; PathsD merged; };
    std::vector<Group> groups;
    for (size_t s = 0; s < ups.size();) {
        size_t e = s + 1;
        while (e < ups.size() && ups[e].z - ups[e - 1].z < 0.01) ++e;
        groups.push_back({s, e, 0, {}});
        s = e;
    }
    // Aynı yükseklikteki üçgenlerin birleşimi: yükseklikler birbirinden bağımsız, paralel
    parallelFor(static_cast<int>(groups.size()), [&](int gi) {
        Group &g = groups[size_t(gi)];
        const size_t s = g.from, e = g.to;
        PathsD tris;
        tris.reserve(e - s);
        double zs = 0;
        for (size_t k = s; k < e; ++k) {
            const Triangle &t = mesh.triangles[ups[k].i];
            PathD p{{t.v[0].x(), t.v[0].y()}, {t.v[1].x(), t.v[1].y()}, {t.v[2].x(), t.v[2].y()}};
            if (Area(p) < 0) std::reverse(p.begin(), p.end());
            tris.push_back(std::move(p));
            zs += ups[k].z;
        }
        g.z = zs / (e - s);
        // Birleşim; küçük kayma boşluklarını kapatmak için hafif şişir-daralt
        // Çok üçgenli yüzde önce komşu üçgenler küçük gruplar hâlinde birleşir: tek seferde birleşim, süpürme
        // çizgisindeki yüzlerce kenar yüzünden çok yavaştı
        constexpr size_t kChunk = 64;
        while (tris.size() > 2 * kChunk) {
            const size_t before = tris.size(), n = (before + kChunk - 1) / kChunk;
            std::vector<PathsD> parts(n);
            parallelFor(static_cast<int>(n), [&](int c) {
                const auto b = tris.begin() + static_cast<std::ptrdiff_t>(size_t(c) * kChunk);
                parts[size_t(c)] = Union(PathsD(b, b + static_cast<std::ptrdiff_t>(std::min(kChunk, before - size_t(c) * kChunk))), FillRule::NonZero, 4);
            });
            PathsD next;
            for (PathsD &q : parts) next.insert(next.end(), std::make_move_iterator(q.begin()), std::make_move_iterator(q.end()));
            tris = std::move(next);
            if (tris.size() * 2 > before) break;  // artık küçülmüyor
        }
        PathsD merged = Union(tris, FillRule::NonZero, 4);
        merged = InflatePaths(merged, 0.002, JoinType::Miter, EndType::Polygon, 2.0, 4);
        merged = InflatePaths(merged, -0.002, JoinType::Miter, EndType::Polygon, 2.0, 4);
        g.merged = SimplifyPaths(merged, 0.001);
    });
    for (const Group &g : groups) {
        PolyTreeD tree;
        ClipperD cl(4);
        cl.AddSubject(g.merged);
        cl.Execute(ClipType::Union, FillRule::NonZero, tree);
        for (size_t c = 0; c < tree.Count(); ++c) addFace(out, *tree.Child(c), g.z, hm, mb.min.z());
    }
    // Eşmerkezli delikler: havuzun tabanından başlayan daha küçük delik aynı gruptadır; ağızdaki havşa koniden bulunur
    {
        int next = 1;
        for (Feature &a : out)
            if (a.diameter > 0 && a.diameter <= 60 && (a.type == Feature::Hole || a.type == Feature::Cavity)) findCone(mesh, a);
        for (Feature &a : out) {
            if (a.type != Feature::Hole || a.diameter > 60) continue;
            for (Feature &b : out) {
                if (&a == &b || b.diameter <= 0 || (b.type != Feature::Hole && !(b.type == Feature::Cavity && b.coneAngle > 0))) continue;
                if (b.diameter >= a.diameter - 0.05 || a.diameter > 3 * b.diameter || std::abs(b.topZ - a.bottomZ) > 0.06) continue;
                if (std::hypot(a.center.x() - b.center.x(), a.center.y() - b.center.y()) > 0.05) continue;
                a.bottomZ = b.topZ;  // ızgaradan değil yüzeyden
                if (!a.group && !b.group) a.group = b.group = next++;
                else if (a.group) b.group = a.group;
                else a.group = b.group;
                a.innerDiameter = b.diameter;
            }
        }
    }
    // Delik tabanları ayrı düz yüzey olarak listelenmez; çok küçük düz yüzeyler atlanır
    std::vector<Feature> kept;
    for (const Feature &f : out) {
        if (f.type == Feature::Flat) {
            if (f.area < 5.0) continue;
            bool inHole = false;
            for (const Feature &h : out)
                if (h.type == Feature::Hole && f.topZ < h.topZ - 1e-6 && regionContains({h.boundary}, f.center)) inHole = true;
            if (inHole) continue;
        }
        kept.push_back(f);
    }
    out.swap(kept);
    // Ada, açık cep ve dış kontür: düz yüzeylerin çevresindeki yüksekliklerden türetilir
    {
        const double mx0 = mb.min.x(), mx1 = mb.max.x(), my0 = mb.min.y(), my1 = mb.max.y();
        auto ringMedian = [&](const std::vector<QPointF> &loop, bool outside, bool &any) {
            std::vector<std::vector<QPointF>> polys;
            const double sgn = outside ? -1.0 : 1.0;
            for (double d : {0.4, 1.5})
                for (auto &q : inset(loop, sgn * d)) polys.push_back(q);
            std::vector<float> v;
            forCells(polys, hm, [&](int i, int j) { v.push_back(hm.at(i, j)); });
            any = !v.empty();
            if (v.empty()) return 0.0;
            std::nth_element(v.begin(), v.begin() + static_cast<long>(v.size() / 2), v.end());
            return static_cast<double>(v[v.size() / 2]);
        };
        std::vector<Feature> extra;
        for (const Feature &f : out) {
            if (f.type != Feature::Flat || f.area < 20.0) continue;
            bool touches = false;
            for (const QPointF &q : f.boundary)
                if (q.x() < mx0 + 0.05 || q.x() > mx1 - 0.05 || q.y() < my0 + 0.05 || q.y() > my1 - 0.05) touches = true;
            bool any = false;
            if (!touches) {
                const double around = ringMedian(f.boundary, true, any);
                if (any && around < f.topZ - 0.3) {
                    Feature o = f;
                    o.type = Feature::Island;
                    o.islands.clear();
                    o.bottomZ = around;
                    extra.push_back(o);
                }
            } else {
                // Kenara dayanan çıkıntı: dışındaki şeridin bir kısmında daha alçak malzeme var, daha yüksek malzeme yok
                {
                    std::vector<std::vector<QPointF>> polys;
                    for (double d : {0.4, 1.5})
                        for (auto &q : inset(f.boundary, -d)) polys.push_back(q);
                    std::vector<float> low;
                    size_t all = 0, high = 0;
                    forCells(polys, hm, [&](int i, int j) {
                        const float h = hm.at(i, j);
                        ++all;
                        if (h > f.topZ + 0.3) ++high;
                        else if (h > mb.min.z() + 0.05 && h < f.topZ - 0.3) low.push_back(h);
                    });
                    if (low.size() * 10 >= all && low.size() > 5 && high * 20 < all) {
                        std::nth_element(low.begin(), low.begin() + static_cast<long>(low.size() / 2), low.end());
                        Feature o = f;
                        o.type = Feature::Island;
                        o.variant = Feature::EdgeIsland;
                        o.islands.clear();
                        o.bottomZ = low[low.size() / 2];
                        extra.push_back(o);
                    }
                }
                // Model kenarına dayanan alçak düz yüzey: komşu (içerideki) yükseklik daha yüksekse açık cep
                const double inside = ringMedian(f.boundary, true, any);
                if (any && inside > f.topZ + 0.3) {
                    Feature o = f;
                    o.type = Feature::OpenPocket;
                    o.islands.clear();
                    o.bottomZ = f.topZ;
                    o.topZ = inside;
                    extra.push_back(o);
                }
            }
        }
        // 3 boyut ada: düz yüzeyin ortasından yükselen, tepesinin çoğu düz olmayan bölge
        for (const Feature &f : out) {
            if (f.type != Feature::Flat) continue;
            for (const auto &loop : f.islands) {
                const double la = std::abs(Area(toPath(loop)));
                if (la < 20.0) continue;
                double top = f.topZ;
                size_t n = 0, up = 0;
                forCells(inset(loop, 0.3 + hm.res), hm, [&](int i, int j) {
                    ++n;
                    if (hm.at(i, j) > f.topZ + 0.1) ++up;
                    top = std::max<double>(top, hm.at(i, j));
                });
                if (n < 5 || up * 10 < n * 9 || top < f.topZ + 0.3) continue;
                double flatArea = 0;
                for (const Feature &g : out)
                    if (g.type == Feature::Flat && g.topZ > f.topZ + 0.3 && regionContains({loop}, g.boundary.front())) flatArea = std::max(flatArea, g.area);
                if (flatArea > 0.5 * la) continue;
                Feature o;
                o.type = Feature::Island;
                o.variant = Feature::FreeIsland;
                o.boundary = loop;
                if (Area(toPath(loop)) < 0) std::reverse(o.boundary.begin(), o.boundary.end());
                o.topZ = top;
                o.bottomZ = f.topZ;
                o.area = la;
                QPointF mn2, mx2;
                bbox(loop, mn2, mx2);
                o.center = (mn2 + mx2) / 2;
                extra.push_back(o);
            }
        }
        // Dış kontür: tüm üçgenlerin XY izdüşümünün dış sınırı
        PathsD all;
        for (const Triangle &t : mesh.triangles) {
            PathD p{{t.v[0].x(), t.v[0].y()}, {t.v[1].x(), t.v[1].y()}, {t.v[2].x(), t.v[2].y()}};
            if (std::abs(Area(p)) < 1e-9) continue;
            if (Area(p) < 0) std::reverse(p.begin(), p.end());
            all.push_back(std::move(p));
        }
        if (!all.empty()) {
            // Çok üçgenli modelde tek seferde birleşim dakikalar sürer: yakın üçgenler önce küçük gruplarda birleşir
            if (all.size() > 20000) {
                auto key = [](const PathD &q) { return std::make_pair(std::floor(q[0].x / 4.0), q[0].y); };
                std::stable_sort(all.begin(), all.end(), [&](const PathD &p, const PathD &q) { return key(p) < key(q); });
                while (all.size() > 256) {
                    constexpr size_t kPart = 128;
                    const size_t before = all.size(), n = (before + kPart - 1) / kPart;
                    std::vector<PathsD> parts(n);
                    parallelFor(static_cast<int>(n), [&](int c) {
                        const size_t b0 = size_t(c) * kPart, b1 = std::min(before, b0 + kPart);
                        parts[size_t(c)] = Union(PathsD(all.begin() + std::ptrdiff_t(b0), all.begin() + std::ptrdiff_t(b1)), FillRule::NonZero, 4);
                    });
                    PathsD next;
                    for (PathsD &q : parts) next.insert(next.end(), std::make_move_iterator(q.begin()), std::make_move_iterator(q.end()));
                    all = std::move(next);
                    if (all.size() * 2 > before) break;  // artık küçülmüyor
                }
            }
            PathsD u = Union(all, FillRule::NonZero, 4);
            u = SimplifyPaths(u, 0.01);
            PolyTreeD tree;
            ClipperD cl2(4);
            cl2.AddSubject(u);
            cl2.Execute(ClipType::Union, FillRule::NonZero, tree);
            for (size_t k = 0; k < tree.Count(); ++k) {
                Feature o;
                o.type = Feature::OuterContour;
                o.boundary = fromPath(tree.Child(k)->Polygon());
                if (Area(tree.Child(k)->Polygon()) < 0) std::reverse(o.boundary.begin(), o.boundary.end());
                o.topZ = mb.max.z();
                o.bottomZ = mb.min.z();
                o.area = std::abs(Area(tree.Child(k)->Polygon()));
                QPointF mn2, mx2;
                bbox(o.boundary, mn2, mx2);
                o.center = (mn2 + mx2) / 2;
                if (o.boundary.size() >= 3) extra.push_back(o);
            }
        }
        out.insert(out.end(), extra.begin(), extra.end());
    }
    // Sıra: delikler, cepler, boşluklar, düz yüzeyler; her grupta yukarıdan aşağı
    std::stable_sort(out.begin(), out.end(), [](const Feature &a, const Feature &b) {
        if (a.type != b.type) return a.type < b.type;
        if (std::abs(a.topZ - b.topZ) > 1e-6) return a.topZ > b.topZ;
        if (std::abs(a.center.x() - b.center.x()) > 1e-6) return a.center.x() < b.center.x();
        return a.center.y() < b.center.y();
    });
    // STEP/IGES: delik çapı / merkezi ve düz yüzey / taban yükseklikleri gerçek yüzeylerden kesinleştirilir
    if (mesh.hasSurface()) refineFeaturesFromSurface(mesh, out);
    return out;
}

std::vector<Feature> mergeCoaxialHoles(const std::vector<Feature> &all) {
    std::vector<Feature> out, steps;
    std::vector<char> done(all.size(), 0);
    int next = 1;
    for (const Feature &f : all) next = std::max(next, f.group + 1);
    auto circle = [](Feature &f, double d) {  // sınırı çapa göre yeniden
        f.diameter = d;
        f.boundary.clear();
        for (int k = 0; k < 96; ++k) f.boundary.emplace_back(f.center.x() + d / 2 * std::cos(2 * 3.14159265358979 * k / 96), f.center.y() + d / 2 * std::sin(2 * 3.14159265358979 * k / 96));
        f.area = 3.14159265358979 * d * d / 4;
    };
    auto n1 = [](double v) { return QString::number(std::round(v * 100) / 100).replace('.', ','); };
    for (size_t i = 0; i < all.size(); ++i) {
        if (done[i]) continue;
        const bool stepped = (all[i].type == Feature::Hole || all[i].type == Feature::Cavity) && (all[i].group || all[i].coneAngle > 0);
        if (!stepped) { out.push_back(all[i]); continue; }
        std::vector<Feature> chain;
        for (size_t j = i; j < all.size(); ++j)
            if (j == i || (all[i].group && all[j].group == all[i].group)) { chain.push_back(all[j]); done[j] = 1; }
        std::sort(chain.begin(), chain.end(), [](const Feature &a, const Feature &b) { return a.diameter > b.diameter; });
        const int g = all[i].group ? all[i].group : next++;
        Feature main = chain.back();
        QStringList text;
        for (Feature &c : chain) {
            const bool last = &c == &chain.back();
            if (c.coneAngle > 0) {  // ağızdaki havşa
                Feature s = c;
                s.type = Feature::StepBore;
                s.bottomZ = c.coneBottomZ;
                s.through = false;
                s.group = g;
                steps.push_back(s);
                text << QStringLiteral("Ø%1 havşa %2°").arg(n1(c.diameter), n1(c.coneAngle));
                circle(c, c.innerDiameter);
                c.coneAngle = 0;
            }
            if (last) { main = c; break; }
            Feature s = c;
            s.type = Feature::StepBore;
            s.group = g;
            s.innerDiameter = (&c + 1)->coneAngle > 0 ? (&c + 1)->innerDiameter : (&c + 1)->diameter;
            steps.push_back(s);
            text << QStringLiteral("Ø%1 havuz %2").arg(n1(c.diameter), n1(c.topZ - c.bottomZ));
        }
        main.type = Feature::Hole;
        main.group = g;
        main.topZ = chain.front().topZ;  // matkap parça üstünden başlar
        main.innerDiameter = 0;
        main.steps = text.join(QStringLiteral(" + "));
        out.push_back(main);
    }
    std::stable_sort(out.begin(), out.end(), [](const Feature &a, const Feature &b) { return a.type < b.type; });
    out.insert(out.end(), steps.begin(), steps.end());
    return out;
}

std::vector<Feature> filterFeatures(const std::vector<Feature> &all, const FeatureSearchOptions &o) {
    std::vector<Feature> out;
    for (const Feature &f : o.mergeCoaxial ? mergeCoaxialHoles(all) : all) {
        bool keep = true;
        switch (f.type) {
        case Feature::Hole:
            keep = o.holes && f.diameter <= o.maxHoleDiameter + 1e-9 && (f.through ? o.throughHoles : o.blindHoles);
            break;
        case Feature::Pocket: keep = o.pocket2D; break;
        case Feature::Cavity: keep = o.pocket3D; break;
        case Feature::Flat: keep = o.flatSurfaces; break;
        case Feature::Island: keep = f.variant == Feature::FreeIsland ? o.island3D : f.variant == Feature::EdgeIsland ? o.contourIsland : o.island2D; break;
        case Feature::OpenPocket: keep = o.openPocket; break;
        case Feature::OuterContour: keep = o.openContour; break;
        case Feature::StepBore: {  // deliğiyle birlikte kalır
            const auto m = std::find_if(out.begin(), out.end(), [&](const Feature &h) { return h.type == Feature::Hole && h.group == f.group; });
            keep = m != out.end();
            break;
        }
        }
        // Büyük dairesel açıklıklar delik değil cep olarak listelenir
        if (f.type == Feature::Hole && f.diameter > o.maxHoleDiameter) keep = o.pocket2D;
        if (!keep) continue;
        out.push_back(f);
        Feature &k = out.back();
        if (o.contourPocket && k.type == Feature::Pocket && k.through) k.variant = Feature::ContourOnly;
        if (o.capPockets && k.type == Feature::Flat) {
            const auto opening = [&](const std::vector<QPointF> &loop) {
                const double la = std::abs(Area(toPath(loop)));
                return std::any_of(all.begin(), all.end(), [&](const Feature &g) {
                    return (g.type == Feature::Hole || g.type == Feature::Pocket || g.type == Feature::Cavity) && std::abs(g.topZ - k.topZ) < 0.05 &&
                           std::abs(g.area - la) < 0.05 * la + 0.5 && regionContains({loop}, g.center);
                });
            };
            for (size_t i = k.islands.size(); i-- > 0;)
                if (opening(k.islands[i])) {
                    k.area += std::abs(Area(toPath(k.islands[i])));
                    k.islands.erase(k.islands.begin() + std::ptrdiff_t(i));
                }
        }
    }
    return out;
}

std::vector<std::vector<QPointF>> featureRegion(const std::vector<Feature> &all, const std::vector<int> &selected) {
    PathsD acc;
    for (int idx : selected) {
        if (idx < 0 || idx >= static_cast<int>(all.size())) continue;
        const Feature &f = all[static_cast<size_t>(idx)];
        PathsD reg{toPath(f.boundary)};
        if (f.type == Feature::Flat && !f.islands.empty()) {
            PathsD isl;
            for (const auto &i : f.islands) isl.push_back(toPath(i));
            reg = Difference(reg, isl, FillRule::NonZero, 4);
        }
        acc.insert(acc.end(), reg.begin(), reg.end());
    }
    std::vector<std::vector<QPointF>> out;
    for (const PathD &p : Union(acc, FillRule::NonZero, 4)) out.push_back(fromPath(p));
    return out;
}

std::vector<unsigned char> rasterizeRegion(const std::vector<std::vector<QPointF>> &polys, double x0, double y0, double res, int nx, int ny) {
    std::vector<unsigned char> m(static_cast<size_t>(nx) * ny, 0);
    HeightMap h;
    h.x0 = x0;
    h.y0 = y0;
    h.res = res;
    h.nx = nx;
    h.ny = ny;
    forCells(polys, h, [&](int i, int j) { m[static_cast<size_t>(j) * nx + i] = 1; });
    return m;
}

bool regionContains(const std::vector<std::vector<QPointF>> &polys, QPointF p) {
    bool in = false;
    for (const auto &pl : polys) {
        const size_t n = pl.size();
        for (size_t k = 0, l = n - 1; k < n; l = k++) {
            const QPointF a = pl[k], b = pl[l];
            if ((a.y() > p.y()) != (b.y() > p.y()) && p.x() < (b.x() - a.x()) * (p.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
        }
    }
    return in;
}
