#include "Features.h"

#include "HeightMap.h"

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
        o.bottomZ = o.type == Feature::Pocket ? std::min(floorZ, z - 0.01) : hmin;  // cepte baskın taban
        o.through = hmin <= modelBottom + 0.01;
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
    case Pocket: return QStringLiteral("Cep");
    case Cavity: return QStringLiteral("Serbest form boşluk");
    case Flat: return QStringLiteral("Düz yüzey");
    case Island: return QStringLiteral("Ada");
    case OpenPocket: return QStringLiteral("Açık cep");
    case OuterContour: return QStringLiteral("Dış kontür");
    }
    return {};
}

QString Feature::describe() const {
    QPointF mn, mx;
    bbox(boundary, mn, mx);
    const QString size = QStringLiteral("%1×%2").arg(mx.x() - mn.x(), 0, 'f', 1).arg(mx.y() - mn.y(), 0, 'f', 1);
    const QString depth = through ? QStringLiteral("boydan boya") : QStringLiteral("derinlik %1").arg(topZ - bottomZ, 0, 'f', 2);
    switch (type) {
    case Hole:
        return QStringLiteral("%1 Ø%2, %3 (Z%4)")
            .arg(diameter > 25 && !through ? QStringLiteral("Dairesel cep") : QStringLiteral("Delik"))
            .arg(diameter, 0, 'f', 2)
            .arg(depth)
            .arg(topZ, 0, 'f', 2);
    case Pocket: return QStringLiteral("Cep %1, %2 (Z%3)").arg(size, depth).arg(topZ, 0, 'f', 2);
    case Cavity: return QStringLiteral("Serbest form boşluk %1, %2 (Z%3)").arg(size, depth).arg(topZ, 0, 'f', 2);
    case Flat: return QStringLiteral("Düz yüzey Z%1, %2 mm²").arg(topZ, 0, 'f', 2).arg(area, 0, 'f', 0);
    case Island: return QStringLiteral("Ada %1, yükseklik %2 (Z%3)").arg(size).arg(topZ - bottomZ, 0, 'f', 2).arg(topZ, 0, 'f', 2);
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
    size_t s = 0;
    while (s < ups.size()) {
        size_t e = s + 1;
        while (e < ups.size() && ups[e].z - ups[e - 1].z < 0.01) ++e;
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
        const double z = zs / (e - s);
        // Birleşim; küçük kayma boşluklarını kapatmak için hafif şişir-daralt
        PathsD merged = Union(tris, FillRule::NonZero, 4);
        merged = InflatePaths(merged, 0.002, JoinType::Miter, EndType::Polygon, 2.0, 4);
        merged = InflatePaths(merged, -0.002, JoinType::Miter, EndType::Polygon, 2.0, 4);
        merged = SimplifyPaths(merged, 0.001);
        PolyTreeD tree;
        ClipperD cl(4);
        cl.AddSubject(merged);
        cl.Execute(ClipType::Union, FillRule::NonZero, tree);
        for (size_t c = 0; c < tree.Count(); ++c) addFace(out, *tree.Child(c), z, hm, mb.min.z());
        s = e;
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
        // Dış kontür: tüm üçgenlerin XY izdüşümünün dış sınırı
        PathsD all;
        for (const Triangle &t : mesh.triangles) {
            PathD p{{t.v[0].x(), t.v[0].y()}, {t.v[1].x(), t.v[1].y()}, {t.v[2].x(), t.v[2].y()}};
            if (std::abs(Area(p)) < 1e-9) continue;
            if (Area(p) < 0) std::reverse(p.begin(), p.end());
            all.push_back(std::move(p));
        }
        if (!all.empty()) {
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

std::vector<Feature> filterFeatures(const std::vector<Feature> &all, const FeatureSearchOptions &o) {
    std::vector<Feature> out;
    for (const Feature &f : all) {
        bool keep = true;
        switch (f.type) {
        case Feature::Hole:
            keep = o.holes && f.diameter <= o.maxHoleDiameter + 1e-9 && (f.through ? o.throughHoles : o.blindHoles);
            break;
        case Feature::Pocket: keep = o.pocket2D; break;
        case Feature::Cavity: keep = o.pocket3D; break;
        case Feature::Flat: keep = o.flatSurfaces; break;
        case Feature::Island: keep = o.island2D; break;
        case Feature::OpenPocket: keep = o.openPocket; break;
        case Feature::OuterContour: keep = o.openContour; break;
        }
        // Büyük dairesel açıklıklar delik değil cep olarak listelenir
        if (f.type == Feature::Hole && f.diameter > o.maxHoleDiameter) keep = o.pocket2D;
        if (keep) out.push_back(f);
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
