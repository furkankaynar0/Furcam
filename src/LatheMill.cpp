// Torna: C ekseni freze (SMEC SL2500BM, Fanuc 0i-TF Plus, tahrikli takım)
//  - Unsur bulma: STEP modelinin eksene dik kesitleri tornalanmış profille karşılaştırılır. Tornayla
//    alınamayan (dönel olmayan) bölgeler alından (cep, anahtar ağzı, altıgen) veya yandan (kama kanalı,
//    çevre cebi) freze unsuru olur.
//  - Alından freze: G12.1 kutupsal enterpolasyon, eksenel parmak freze, Z pasolarında kontur paralel boşaltma.
//  - Yandan freze: G07.1 silindirik enterpolasyon, radyal parmak freze, X (yarıçap) pasolarında açılmış
//    silindir yüzeyinde boşaltma.
#include "Lathe.h"
#include "LatheFeatures.h"

#include "clipper2/clipper.h"

#include <QJsonArray>
#include <QtGlobal>
#include <cstdio>
#include <algorithm>
#include <cmath>
#include <map>
#include <numeric>
#include <unordered_map>

using namespace Clipper2Lib;

namespace lathe {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kPrec = 4;

PathsD toPathsD(const std::vector<Poly> &r) {
    PathsD out;
    for (const Poly &p : r) {
        PathD q;
        q.reserve(p.size());
        for (const QPointF &pt : p) q.emplace_back(pt.x(), pt.y());
        out.push_back(std::move(q));
    }
    return out;
}
std::vector<Poly> fromPathsD(const PathsD &ps) {
    std::vector<Poly> out;
    for (const PathD &p : ps) {
        Poly q;
        q.reserve(p.size());
        for (const PointD &pt : p) q.emplace_back(pt.x, pt.y);
        out.push_back(std::move(q));
    }
    return out;
}
PathD circle(double r, int n = 720) {
    PathD c;
    c.reserve(size_t(n));
    for (int i = 0; i < n; ++i) c.emplace_back(r * std::cos(2 * kPi * i / n), r * std::sin(2 * kPi * i / n));
    return c;
}
double areaOf(const PathsD &p) { return std::abs(Area(p)); }
PathsD offset(const PathsD &p, double d) {
    if (p.empty()) return p;
    return InflatePaths(p, d, JoinType::Round, EndType::Polygon, 2.0, kPrec, 0.01);
}
RectD boundsOf(const PathsD &p) { return GetBounds(p); }

// Kesit: düzlem x = zm (dünya x = torna z) ile üçgenlerin kesişim döngüleri, (u, v) = (dünya z, dünya y)
PathsD section(const Mesh &m, const std::vector<int> &tris, double zm) {
    struct Seg { PointD a, b; };
    std::vector<Seg> segs;
    auto key = [](const PointD &p) { return std::make_pair(std::llround(p.x * 1e5), std::llround(p.y * 1e5)); };
    auto cut = [&](const QVector3D &p, const QVector3D &q) {
        // kenarı her iki üçgende aynı sonucu versin diye sıralı
        const bool sw = p.x() > q.x() || (p.x() == q.x() && (p.y() > q.y() || (p.y() == q.y() && p.z() > q.z())));
        const QVector3D &a = sw ? q : p, &b = sw ? p : q;
        const double t = (zm - a.x()) / (double(b.x()) - a.x());
        return PointD(a.z() + t * (double(b.z()) - a.z()), a.y() + t * (double(b.y()) - a.y()));
    };
    for (int ti : tris) {
        const Triangle &t = m.triangles[size_t(ti)];
        double d[3];
        for (int k = 0; k < 3; ++k) d[k] = t.v[k].x() - zm;
        PointD pts[2];
        int n = 0;
        for (int k = 0; k < 3 && n < 2; ++k) {
            const int j = (k + 1) % 3;
            if ((d[k] < 0) != (d[j] < 0)) pts[n++] = cut(t.v[k], t.v[j]);
        }
        if (n == 2) segs.push_back({pts[0], pts[1]});
    }
    // uçları eşleştirerek döngüler (yönden bağımsız)
    std::map<std::pair<long long, long long>, std::vector<int>> at;
    for (int i = 0; i < int(segs.size()); ++i) {
        at[key(segs[size_t(i)].a)].push_back(i);
        at[key(segs[size_t(i)].b)].push_back(i);
    }
    std::vector<char> used(segs.size(), 0);
    PathsD loops;
    for (int s0 = 0; s0 < int(segs.size()); ++s0) {
        if (used[size_t(s0)]) continue;
        used[size_t(s0)] = 1;
        PathD loop{segs[size_t(s0)].a, segs[size_t(s0)].b};
        PointD cur = segs[size_t(s0)].b;
        const auto startK = key(segs[size_t(s0)].a);
        for (int guard = 0; guard < int(segs.size()) + 2; ++guard) {
            const auto k = key(cur);
            if (k == startK) break;
            int next = -1;
            for (int c : at[k])
                if (!used[size_t(c)]) { next = c; break; }
            if (next < 0) break;
            used[size_t(next)] = 1;
            const Seg &sg = segs[size_t(next)];
            cur = key(sg.a) == k ? sg.b : sg.a;
            loop.push_back(cur);
        }
        if (loop.size() >= 3) loops.push_back(std::move(loop));
    }
    return Union(loops, FillRule::EvenOdd, kPrec);
}

// Yan unsurda ışın boyunca taban: dışarıdan içe yürürken dış çapın altına inen ilk boşluğun alt ucu (yoksa ro)
double rayFloor(const PathsD &s, double ang, double ro) {
    const double dx = std::cos(ang), dy = std::sin(ang);
    std::vector<double> ts;
    for (const PathD &p : s)
        for (size_t i = 0; i < p.size(); ++i) {
            const PointD &a = p[i], &b = p[(i + 1) % p.size()];
            const double ex = b.x - a.x, ey = b.y - a.y;
            const double den = dx * ey - dy * ex;
            if (std::abs(den) < 1e-12) continue;
            const double t = (a.x * ey - a.y * ex) / den;
            const double u = (a.x * dy - a.y * dx) / den;
            if (t > 0 && u >= 0 && u < 1) ts.push_back(t);
        }
    std::sort(ts.begin(), ts.end(), std::greater<double>());
    // en dıştan sonra: hava; her kesişimde durum değişir
    double upper = 1e30;
    bool air = true;
    for (double t : ts) {
        if (air && t < ro - 0.05) return t;  // boşluk [t, upper] dış çapın altına iniyor
        air = !air;
        upper = t;
    }
    (void)upper;
    return air ? 0.0 : ro;  // eksene kadar hava (delik) ya da dolu
}

// Kesitte açı yönündeki ışının parçadan çıktığı en büyük yarıçap (parça yüzeyi). Yoksa 0
[[maybe_unused]] double rayOut(const PathsD &s, double ang) {
    const double dx = std::cos(ang), dy = std::sin(ang);
    double best = 0;
    for (const PathD &p : s)
        for (size_t i = 0; i < p.size(); ++i) {
            const PointD &a = p[i], &b = p[(i + 1) % p.size()];
            const double ex = b.x - a.x, ey = b.y - a.y;
            const double den = dx * ey - dy * ex;
            if (std::abs(den) < 1e-12) continue;
            const double t = (a.x * ey - a.y * ex) / den;   // ışın parametresi
            const double u = (a.x * dy - a.y * dx) / den;   // kenar parametresi
            if (t > 0 && u >= 0 && u <= 1) best = std::max(best, t);
        }
    return best;
}

double normDeg(double a) {
    a = std::fmod(a, 360.0);
    return a < 0 ? a + 360 : a;
}

struct Piece {
    int slab;
    PathsD poly;
    RectD box;
    int comp = -1;
};

int findRoot(std::vector<int> &p, int i) {
    while (p[size_t(i)] != i) i = p[size_t(i)] = p[size_t(p[size_t(i)])];
    return i;
}

// İç döngüler (delikler) dahil tek parça (PolyTree çocukları)
void splitPieces(const PathsD &region, std::vector<PathsD> &out) {
    PolyTreeD tree;
    ClipperD c(kPrec);
    c.AddSubject(region);
    c.Execute(ClipType::Union, FillRule::NonZero, tree);
    std::function<void(const PolyPathD &)> walk = [&](const PolyPathD &n) {
        for (size_t i = 0; i < n.Count(); ++i) {
            const PolyPathD *ch = n.Child(i);
            PathsD piece{ch->Polygon()};
            for (size_t j = 0; j < ch->Count(); ++j) {
                piece.push_back(ch->Child(j)->Polygon());
                walk(*ch->Child(j));  // deliğin içindeki adalar
            }
            out.push_back(std::move(piece));
        }
    };
    walk(tree);
}
}  // namespace

// ---------------------------------------------------------------------------------------------
QJsonObject MillGeom::toJson() const {
    QJsonObject o;
    o["type"] = type;
    o["open"] = open;
    QJsonArray z;
    for (double v : zs) z.append(v);
    o["zs"] = z;
    auto polys = [](const std::vector<std::vector<Poly>> &L) {
        QJsonArray a;
        for (const auto &slab : L) {
            QJsonArray sa;
            for (const Poly &p : slab) {
                QJsonArray pa;
                for (const QPointF &q : p) { pa.append(q.x()); pa.append(q.y()); }
                sa.append(pa);
            }
            a.append(sa);
        }
        return a;
    };
    o["keepOut"] = polys(keepOut);
    if (type == 0) {
        o["remove"] = polys(remove);
    } else {
        o["a0"] = a0; o["da"] = da; o["na"] = na;
        QJsonArray r, ro;
        for (double v : rs) r.append(v);
        for (double v : rOut) ro.append(v);
        o["rs"] = r;
        o["rOut"] = ro;
    }
    return o;
}

void MillGeom::fromJson(const QJsonObject &o) {
    *this = MillGeom();
    type = o.value("type").toInt(-1);
    open = o.value("open").toBool();
    for (const QJsonValue &v : o.value("zs").toArray()) zs.push_back(v.toDouble());
    auto polys = [](const QJsonArray &a) {
        std::vector<std::vector<Poly>> L;
        for (const QJsonValue &sv : a) {
            std::vector<Poly> slab;
            for (const QJsonValue &pv : sv.toArray()) {
                const QJsonArray pa = pv.toArray();
                Poly p;
                for (int i = 0; i + 1 < pa.size(); i += 2) p.emplace_back(pa[i].toDouble(), pa[i + 1].toDouble());
                slab.push_back(std::move(p));
            }
            L.push_back(std::move(slab));
        }
        return L;
    };
    remove = polys(o.value("remove").toArray());
    keepOut = polys(o.value("keepOut").toArray());
    a0 = o.value("a0").toDouble(); da = o.value("da").toDouble(0.25); na = o.value("na").toInt();
    for (const QJsonValue &v : o.value("rs").toArray()) rs.push_back(v.toDouble());
    for (const QJsonValue &v : o.value("rOut").toArray()) rOut.push_back(v.toDouble());
    const size_t ns = zs.size() > 0 ? zs.size() - 1 : 0;
    const bool ok = type == 0 ? (remove.size() == ns && keepOut.size() == ns) : (type == 1 && rs.size() == ns * size_t(na) && rOut.size() == ns && keepOut.size() == ns);
    if (!ok || ns == 0) *this = MillGeom();
}

// ---------------------------------------------------------------------------------------------
// Unsur bulma
std::vector<LatheFeature> findMillFeatures(const Job &job, const Mesh &world, const std::vector<LatheFeature> &holes, const LatheFeatureOptions &o) {
    std::vector<LatheFeature> out;
    const Profile &prof = job.profile;
    if (!prof.valid() || world.triangles.empty()) return out;
    // dilim sınırları: köşe x değerleri (eksene dik düzlemler arası kesit sabit kabul edilir)
    double xmin = 1e30, xmax = -1e30;
    std::vector<double> ev;
    ev.reserve(world.triangles.size() * 3);
    for (const Triangle &t : world.triangles)
        for (const QVector3D &v : t.v) {
            ev.push_back(v.x());
            xmin = std::min(xmin, double(v.x()));
            xmax = std::max(xmax, double(v.x()));
        }
    std::sort(ev.begin(), ev.end(), std::greater<double>());
    std::vector<double> zs;
    for (double tol : {0.02, 0.05, 0.1, 0.2, 0.4, 0.8, 1.6}) {
        zs.clear();
        for (double x : ev)
            if (zs.empty() || zs.back() - x > tol) zs.push_back(x);
        if (zs.size() <= 400) break;
    }
    if (zs.size() < 2) return out;
    const int ns = int(zs.size()) - 1;
    // üçgenleri x aralığına göre dilime dağıt
    std::vector<std::vector<int>> slabTris(static_cast<size_t>(ns));
    for (int i = 0; i < int(world.triangles.size()); ++i) {
        const Triangle &t = world.triangles[size_t(i)];
        const double lo = std::min({t.v[0].x(), t.v[1].x(), t.v[2].x()}), hi = std::max({t.v[0].x(), t.v[1].x(), t.v[2].x()});
        // zs azalan: dilim s = (zs[s+1], zs[s])
        for (int s = 0; s < ns; ++s) {
            const double zm = 0.5 * (zs[size_t(s)] + zs[size_t(s + 1)]);
            if (zm > hi) continue;
            if (zm < lo) break;
            slabTris[size_t(s)].push_back(i);
        }
    }
    // delikler: ağzın altındaki dilimlerde delik silindiri alınacak bölgeden çıkarılır (C delik işlemiyle yapılır)
    struct HoleCut { bool axial; double u, v, zTop, zBot, r, ang, rIn, rMouth; };
    std::vector<HoleCut> hcs;
    for (const LatheFeature &f : holes) {
        if (f.type != LatheFeature::AxialHoles && f.type != LatheFeature::RadialHoles) continue;
        for (const QVector3D &m : f.marks) {
            HoleCut h;
            h.axial = f.type == LatheFeature::AxialHoles;
            h.u = m.z(); h.v = m.y();
            h.r = f.dia / 2 + 0.3;
            if (h.axial) { h.zTop = m.x(); h.zBot = -f.depth - 0.5; h.ang = 0; h.rIn = h.rMouth = 0; }
            else {
                h.zTop = m.x() + h.r; h.zBot = m.x() - h.r;
                h.ang = std::atan2(h.v, h.u);
                h.rMouth = std::hypot(h.u, h.v) + 0.5;
                h.rIn = std::hypot(h.u, h.v) - f.depth - 0.5;
            }
            hcs.push_back(h);
        }
    }
    // her dilimde kesit ve alınacak bölge
    std::vector<PathsD> S(static_cast<size_t>(ns)), R(static_cast<size_t>(ns));
    for (int s = 0; s < ns; ++s) {
        const double zm = 0.5 * (zs[size_t(s)] + zs[size_t(s + 1)]);
        if (slabTris[size_t(s)].empty()) continue;
        S[size_t(s)] = section(world, slabTris[size_t(s)], zm);
        if (S[size_t(s)].empty()) continue;
        // tornalanmış dış çap içinde parça olmayan her yer (iç çap / delik dahil; dönel olanlar sonra elenir)
        const double ro = prof.outerAt(zm);
        if (ro <= 0.5) continue;
        PathsD D{circle(ro)};
        PathsD r = Difference(D, S[size_t(s)], FillRule::EvenOdd, kPrec);
        for (const HoleCut &h : hcs) {
            if (zm > h.zTop || zm < h.zBot) continue;
            PathsD hole;
            if (h.axial) {
                PathD c = circle(h.r, 64);
                for (PointD &p : c) { p.x += h.u; p.y += h.v; }
                hole.push_back(c);
            } else {
                const double cx = std::cos(h.ang), cy = std::sin(h.ang), nx = -cy, ny = cx;
                hole.push_back({PointD(cx * h.rIn + nx * h.r, cy * h.rIn + ny * h.r), PointD(cx * h.rMouth + nx * h.r, cy * h.rMouth + ny * h.r),
                                PointD(cx * h.rMouth - nx * h.r, cy * h.rMouth - ny * h.r), PointD(cx * h.rIn - nx * h.r, cy * h.rIn - ny * h.r)});
            }
            r = Difference(r, hole, FillRule::NonZero, kPrec);
        }
        // tesselasyon kıymıklarını at (açma: daralt + genişlet)
        r = offset(offset(r, -0.15), 0.15);
        PathsD keep;
        for (const PathD &p : r) keep.push_back(p);
        R[size_t(s)] = r;
    }
    if (qEnvironmentVariableIsSet("FURCAM_CMILL_DEBUG"))
        for (int s = 0; s < ns; ++s)
            std::fprintf(stderr, "dilim %d z %.3f..%.3f ro %.3f ri %.3f S %zu döngü alan %.2f  R alan %.2f (%zu)\n", s, zs[size_t(s)], zs[size_t(s + 1)], prof.outerAt(0.5 * (zs[size_t(s)] + zs[size_t(s + 1)])), prof.innerAt(0.5 * (zs[size_t(s)] + zs[size_t(s + 1)])), S[size_t(s)].size(),
                         areaOf(S[size_t(s)]), areaOf(R[size_t(s)]), R[size_t(s)].size());
    // parçalar ve komşu dilimler arası bağlantı
    std::vector<Piece> pieces;
    for (int s = 0; s < ns; ++s) {
        if (R[size_t(s)].empty()) continue;
        std::vector<PathsD> ps;
        splitPieces(R[size_t(s)], ps);
        for (PathsD &p : ps) {
            if (areaOf(p) < 1.0) continue;
            Piece pc;
            pc.slab = s;
            pc.box = boundsOf(p);
            pc.poly = std::move(p);
            pieces.push_back(std::move(pc));
        }
    }
    std::vector<int> par(pieces.size());
    std::iota(par.begin(), par.end(), 0);
    for (size_t i = 0; i < pieces.size(); ++i)
        for (size_t j = i + 1; j < pieces.size(); ++j) {
            if (pieces[j].slab != pieces[i].slab + 1) continue;
            const RectD &a = pieces[i].box, &b = pieces[j].box;
            if (a.left > b.right || b.left > a.right || a.top > b.bottom || b.top > a.bottom) continue;
            if (areaOf(Intersect(pieces[i].poly, pieces[j].poly, FillRule::NonZero, kPrec)) > 0.05) par[findRoot(par, int(j))] = findRoot(par, int(i));
        }
    std::map<int, std::vector<int>> comps;
    for (size_t i = 0; i < pieces.size(); ++i) comps[findRoot(par, int(i))].push_back(int(i));

    for (auto &kv : comps) {
        const std::vector<int> &ids = kv.second;
        int sTop = ns, sBot = -1;
        for (int id : ids) { sTop = std::min(sTop, pieces[size_t(id)].slab); sBot = std::max(sBot, pieces[size_t(id)].slab); }
        std::vector<PathsD> reg(size_t(sBot - sTop + 1));
        double vol = 0;
        for (int id : ids) {
            const Piece &pc = pieces[size_t(id)];
            PathsD &r = reg[size_t(pc.slab - sTop)];
            r = r.empty() ? pc.poly : Union(r, pc.poly, FillRule::NonZero, kPrec);
            vol += areaOf(pc.poly) * (zs[size_t(pc.slab)] - zs[size_t(pc.slab + 1)]);
        }
        if (vol < 5.0) continue;
        bool gap = false;
        for (const PathsD &r : reg) gap = gap || r.empty();
        if (gap) continue;
        // dönel bölge (iç çap, delik, iç kanal): tornayla alınır
        bool axisym = true;
        for (const PathsD &r : reg) {
            double a = 0, b = 1e30;
            for (const PathD &p : r)
                for (const PointD &q : p) { a = std::max(a, std::hypot(q.x, q.y)); b = std::min(b, std::hypot(q.x, q.y)); }
            const RectD bx = boundsOf(r);
            const bool centered = std::abs(bx.left + bx.right) < 0.2 && std::abs(bx.top + bx.bottom) < 0.2;
            if (!centered || std::abs(areaOf(r) - kPi * (a * a - (r.size() > 1 ? b * b : 0.0))) > 0.03 * areaOf(r) + 0.5) { axisym = false; break; }
        }
        if (axisym) continue;
        PathsD all;
        for (const PathsD &r : reg) all = all.empty() ? r : Union(all, r, FillRule::NonZero, kPrec);
        const RectD bb = boundsOf(all);
        // alından erişim: üstteki dilimde bu bölgenin üstü boş (hava) ve aşağı doğru genişlemiyor (alt kesim yok)
        bool openFront = sTop == 0 || areaOf(Intersect(reg.front(), S[size_t(sTop - 1)], FillRule::EvenOdd, kPrec)) < 0.05 * areaOf(reg.front());
        for (size_t i = 1; i < reg.size() && openFront; ++i)
            if (areaOf(Difference(reg[i], offset(reg[i - 1], 0.05), FillRule::NonZero, kPrec)) > 0.5) openFront = false;
        // dış çevreye açık mı (en büyük yarıçap ~ tornalanmış yarıçap)
        double rMax = 0, rMin = 1e30;
        for (const PathD &p : all)
            for (const PointD &q : p) { rMax = std::max(rMax, std::hypot(q.x, q.y)); rMin = std::min(rMin, std::hypot(q.x, q.y)); }
        double roMax = 0;
        for (int s = sTop; s <= sBot; ++s) roMax = std::max(roMax, prof.outerAt(0.5 * (zs[size_t(s)] + zs[size_t(s + 1)])));
        const bool touchesOuter = rMax > roMax - 0.3;
        LatheFeature f;
        f.zFront = zs[size_t(sTop)];
        f.zBack = zs[size_t(sBot + 1)];
        MillGeom &g = f.mill;
        g.zs.assign(zs.begin() + sTop, zs.begin() + sBot + 2);
        const double cx = 0.5 * (bb.left + bb.right), cy = 0.5 * (bb.top + bb.bottom);
        if (openFront && o.faceMill) {
            f.type = LatheFeature::FaceMill;
            g.type = 0;
            g.open = touchesOuter;
            // takım gövdesi: bu dilim ve üstündeki tüm parça kesitleri (unsurun çevresinde)
            const double m = 25;
            PathsD clip{{PointD(bb.left - m, bb.top - m), PointD(bb.right + m, bb.top - m), PointD(bb.right + m, bb.bottom + m), PointD(bb.left - m, bb.bottom + m)}};
            PathsD acc;
            for (int s = 0; s <= sBot; ++s) {
                if (!S[size_t(s)].empty()) {
                    const PathsD c = Intersect(S[size_t(s)], clip, FillRule::EvenOdd, kPrec);
                    acc = acc.empty() ? c : Union(acc, c, FillRule::NonZero, kPrec);
                }
                if (s >= sTop) {
                    g.remove.push_back(fromPathsD(reg[size_t(s - sTop)]));
                    g.keepOut.push_back(fromPathsD(SimplifyPaths(acc, 0.002)));
                }
            }
            f.depth = f.zFront - f.zBack;
            f.dia = 2 * rMax;
            f.dia2 = 2 * rMin;
            f.pcd = std::hypot(cx, cy) * 2;
            f.angle = normDeg(std::atan2(cy, cx) * 180 / kPi);
            f.path = {QPointF(f.zFront, rMin), QPointF(f.zFront, rMax), QPointF(f.zBack, rMax), QPointF(f.zBack, rMin), QPointF(f.zFront, rMin)};
            f.width = bb.right - bb.left;
            f.length = bb.bottom - bb.top;
        } else if (touchesOuter && o.sideMill) {
            f.type = LatheFeature::SideMill;
            g.type = 1;
            // açı aralığı: en büyük boşluğun tümleyeni
            std::vector<double> angs;
            for (const PathD &p : all)
                for (const PointD &q : p) angs.push_back(normDeg(std::atan2(q.y, q.x) * 180 / kPi));
            std::sort(angs.begin(), angs.end());
            double gapStart = angs.back(), gapLen = angs.front() + 360 - angs.back();
            for (size_t i = 1; i < angs.size(); ++i)
                if (angs[i] - angs[i - 1] > gapLen) { gapLen = angs[i] - angs[i - 1]; gapStart = angs[i - 1]; }
            const double span = 360 - gapLen;
            // ızgara adımı: dış çapta ~0.04 mm yay (dar kanalda takım = kanal eni sığsın)
            g.da = std::clamp(0.04 / std::max(1.0, roMax) * 180 / kPi, 0.02, 0.25);
            g.a0 = std::floor((gapStart + gapLen - 1.0) / g.da) * g.da;  // 1° pay
            g.na = int(std::ceil((span + 2.0) / g.da)) + 1;
            if (g.na > 6000) { g.da = 360.0 / 6000; g.a0 = 0; g.na = 6000; }
            double rsMin = 1e30;
            const double m = 20;
            PathsD clip{{PointD(bb.left - m, bb.top - m), PointD(bb.right + m, bb.top - m), PointD(bb.right + m, bb.bottom + m), PointD(bb.left - m, bb.bottom + m)}};
            for (int s = sTop; s <= sBot; ++s) {
                const double zm = 0.5 * (zs[size_t(s)] + zs[size_t(s + 1)]);
                const double ro = prof.outerAt(zm);
                g.rOut.push_back(ro);
                g.keepOut.push_back(fromPathsD(SimplifyPaths(Intersect(S[size_t(s)], clip, FillRule::EvenOdd, kPrec), 0.002)));
                for (int j = 0; j < g.na; ++j) {
                    const double a = (g.a0 + (j + 0.5) * g.da) * kPi / 180;
                    double r = std::min(rayFloor(S[size_t(s)], a, ro), ro);
                    g.rs.push_back(r);
                    if (r < ro - 0.05) rsMin = std::min(rsMin, r);
                }
            }
            // en: unsurun ortasına dik (teğet) doğrultudaki genişlik
            {
                const double cm = (g.a0 + 1.0 + span / 2) * kPi / 180;
                double lo = 1e30, hi = -1e30;
                for (const PathD &p : all)
                    for (const PointD &q : p) { const double tv = -q.x * std::sin(cm) + q.y * std::cos(cm); lo = std::min(lo, tv); hi = std::max(hi, tv); }
                f.width = hi - lo;
            }
            f.depth = roMax - (rsMin < 1e29 ? rsMin : roMax);
            f.dia = 2 * roMax;
            f.angle = normDeg(g.a0 + 1.0 + span / 2);
            f.length = f.zFront - f.zBack;
            f.path = {QPointF(f.zFront, roMax - f.depth), QPointF(f.zFront, roMax), QPointF(f.zBack, roMax), QPointF(f.zBack, roMax - f.depth),
                      QPointF(f.zFront, roMax - f.depth)};
        } else
            continue;
        // 3D gösterim: üst ve alt dilimin sınırı
        for (int k : {0, int(reg.size()) - 1}) {
            const double z = k == 0 ? f.zFront : f.zBack;
            for (const PathD &p : reg[size_t(k)])
                for (size_t i = 0; i < p.size(); ++i) {
                    const PointD &a = p[i], &b = p[(i + 1) % p.size()];
                    f.lines.push_back(QVector3D(float(z), float(a.y), float(a.x)));
                    f.lines.push_back(QVector3D(float(z), float(b.y), float(b.x)));
                }
        }
        f.marks.push_back(QVector3D(float(f.zFront), float(cy), float(cx)));
        out.push_back(std::move(f));
    }
    // aynı derinlik aralığındaki açık alın konturları (altıgenin 6 yüzü, iki anahtar ağzı) tek unsur
    for (size_t i = 0; i < out.size(); ++i) {
        LatheFeature &a = out[i];
        if (a.type != LatheFeature::FaceMill || !a.mill.open) continue;
        for (size_t j = i + 1; j < out.size();) {
            LatheFeature &b = out[j];
            if (b.type == LatheFeature::FaceMill && b.mill.open && b.mill.zs.size() == a.mill.zs.size() && std::abs(b.zFront - a.zFront) < 1e-6 &&
                std::abs(b.zBack - a.zBack) < 1e-6) {
                for (size_t s = 0; s < a.mill.remove.size(); ++s) {
                    a.mill.remove[s] = fromPathsD(Union(toPathsD(a.mill.remove[s]), toPathsD(b.mill.remove[s]), FillRule::NonZero, kPrec));
                    a.mill.keepOut[s] = fromPathsD(Union(toPathsD(a.mill.keepOut[s]), toPathsD(b.mill.keepOut[s]), FillRule::NonZero, kPrec));
                }
                a.lines.insert(a.lines.end(), b.lines.begin(), b.lines.end());
                a.marks.insert(a.marks.end(), b.marks.begin(), b.marks.end());
                a.dia = std::max(a.dia, b.dia);
                a.dia2 = std::min(a.dia2, b.dia2);
                a.count += 1;
                out.erase(out.begin() + long(j));
            } else
                ++j;
        }
    }
    // önce alın, sonra yan; Z sırası
    std::stable_sort(out.begin(), out.end(), [](const LatheFeature &a, const LatheFeature &b) {
        if (a.type != b.type) return a.type < b.type;
        return a.zFront > b.zFront;
    });
    return out;
}

// ---------------------------------------------------------------------------------------------
// Takım yolu
namespace {
struct Loop {
    PathD pts;
};

// Kontur paralel boşaltma döngüleri (dıştan içe). domain: takım merkezinin gidebileceği bölge
std::vector<PathD> pocketLoops(const PathsD &domain, double step) {
    std::vector<PathD> loops;
    PathsD cur = domain;
    for (int guard = 0; guard < 500 && !cur.empty(); ++guard) {
        for (const PathD &p : cur)
            if (p.size() >= 2) loops.push_back(p);
        cur = offset(cur, -step);
        cur = SimplifyPaths(cur, 0.003);
    }
    return loops;
}

// Döngüyü başlangıç noktası seçilmiş, kapalı nokta listesine çevir
PathD rotateTo(const PathD &p, size_t k) {
    PathD q;
    q.reserve(p.size() + 1);
    for (size_t i = 0; i < p.size(); ++i) q.push_back(p[(k + i) % p.size()]);
    q.push_back(q.front());
    return q;
}
}  // namespace

// Yandan freze, C bölüntülü: her pasoda C sabit (fren), takım radyal; X pasolarında Z boyunca kesim.
// Takımın kesitteki izi (takım ekseni doğrultusunda ρ'dan dışarı, teğet ±genişlik) parçayla kesişmeyecek
// en küçük uç yarıçapı her dilim için tam hesaplanır: düz taban ve paralel duvarlar (kama kanalı) kesin çıkar.
static void computeSideIndexed(Operation &op, const Job &job, const Tool &t, int &nLevels) {
    const OpParams &p = op.p;
    const MillGeom &g = op.mill;
    const int ns = int(g.zs.size()) - 1;
    const double tr = std::max(0.25, t.dia / 2);
    const double tol = 0.005;
    const double side = std::max(0.0, p.millSideAllow), floorA = std::max(0.0, p.millFloorAllow);
    const double doc = std::max(0.05, p.millDoc);
    double roMax = 0;
    for (double r : g.rOut) roMax = std::max(roMax, r);
    const double rSafe = std::max(roMax, job.stock.diameter / 2) + std::max(1.0, p.clearance);
    std::vector<PathsD> solids;
    for (const auto &k : g.keepOut) solids.push_back(toPathsD(k));
    // pas açıları: unsurun açı aralığında, uçta yay adımı = yan kayma
    double rsMin = 1e30;
    for (int s = 0; s < ns; ++s)
        for (int j = 0; j < g.na; ++j)
            if (g.rs[size_t(s * g.na + j)] < g.rOut[size_t(s)] - 0.05) rsMin = std::min(rsMin, g.rs[size_t(s * g.na + j)]);
    if (rsMin > 1e29) { op.warnings << QStringLiteral("Unsur derinliği yok"); return; }
    const double step = std::max(0.05, t.dia * std::clamp(p.millStepPct, 5.0, 100.0) / 100.0);
    const double aLo = g.a0, aHi = g.a0 + g.na * g.da;
    const double dA = step / std::max(1.0, rsMin) * 180 / kPi;
    // takım izinin z yönündeki daire şekli: dilim uzaklığına göre bant genişliği (8 kademe, güvenli tarafta)
    constexpr int kH = 8;
    struct AngleData { double c; std::vector<double> rho; double best = 1e30; };  // rho[s * kH + j]: dilim s, kademe j için en küçük uç yarıçapı
    auto build = [&](double c) {
        AngleData a;
        a.c = c;
        a.rho.assign(size_t(ns * kH), 1e30);
        const double cr = c * kPi / 180, cs = std::cos(cr), sn = std::sin(cr);
        for (int s = 0; s < ns; ++s) {
            // kesiti takım çerçevesine döndür: x = takım ekseni (dışa), y = teğet
            PathsD rot;
            for (const PathD &pp : solids[size_t(s)]) {
                PathD q;
                q.reserve(pp.size());
                for (const PointD &pt : pp) q.emplace_back(pt.x * cs + pt.y * sn, -pt.x * sn + pt.y * cs);
                rot.push_back(std::move(q));
            }
            const double h0 = tr + side - tol;
            const PathsD band{{PointD(-1.0, -h0), PointD(rSafe + 50, -h0), PointD(rSafe + 50, h0), PointD(-1.0, h0)}};
            const PathsD hit = Intersect(rot, band, FillRule::EvenOdd, kPrec);
            for (int j = 0; j < kH; ++j) {
                const double dz = tr * j / kH;
                const double h = std::sqrt(std::max(0.0, tr * tr - dz * dz)) + side - tol;
                if (h <= 0) { a.rho[size_t(s * kH + j)] = 0; continue; }
                // |y| <= h bandındaki en dış parça noktası (kenarlar bant sınırında kırpılır)
                double mx = 0;
                for (const PathD &q : hit)
                    for (size_t e = 0; e < q.size(); ++e) {
                        PointD u = q[e], v = q[(e + 1) % q.size()];
                        if ((u.y > h && v.y > h) || (u.y < -h && v.y < -h)) continue;
                        auto clampTo = [&](PointD &P, const PointD &Q) {
                            if (P.y > h) { const double t = (h - Q.y) / (P.y - Q.y); P = PointD(Q.x + t * (P.x - Q.x), h); }
                            else if (P.y < -h) { const double t = (-h - Q.y) / (P.y - Q.y); P = PointD(Q.x + t * (P.x - Q.x), -h); }
                        };
                        const PointD u0 = u, v0 = v;
                        clampTo(u, v0);
                        clampTo(v, u0);
                        mx = std::max({mx, u.x, v.x});
                    }
                a.rho[size_t(s * kH + j)] = mx;
            }
        }
        return a;
    };
    // takım merkezi z'de iken gereken uç yarıçapı (unsur dışı dilimler dolu: geçilmez)
    const double zTop = g.zTop(), zBot = g.zBottom();
    auto need = [&](const AngleData &a, double z) {
        if (z + tr > zTop + 1e-6 || z - tr < zBot - 1e-6) return 1e30;
        double r = 0;
        for (int s = 0; s < ns; ++s) {
            const double hi = g.zs[size_t(s)], lo = g.zs[size_t(s + 1)];
            const double dist = z > hi ? z - hi : z < lo ? lo - z : 0.0;
            if (dist >= tr) continue;
            const int j = std::min(kH - 1, int(dist / tr * kH));
            r = std::max(r, a.rho[size_t(s * kH + j)]);
        }
        return r;
    };
    // z örnekleri: dilim sınırları ± takım yarıçapı ve ince adım
    std::vector<double> zsamp;
    for (double z = zTop - tr; z >= zBot + tr - 1e-9; z -= 0.05) zsamp.push_back(z);
    if (zsamp.empty() || zsamp.back() > zBot + tr + 1e-6) zsamp.push_back(zBot + tr);
    auto bestOf = [&](AngleData &a) {
        a.best = 1e30;
        for (double z : zsamp) a.best = std::min(a.best, need(a, z));
        return a.best;
    };
    // aday açılar (sık), en derine inen orta açı inceltilir, oradan iki yana yan kayma adımıyla; en uçta duvara yaslanan paso
    const double dense = std::max(std::min(dA, 0.05 / std::max(1.0, rsMin) * 180 / kPi), (aHi - aLo) / 400);
    std::vector<AngleData> cand;
    for (double c = aLo; c <= aHi + 1e-9; c += dense) {
        cand.push_back(build(c));
        bestOf(cand.back());
    }
    size_t im = 0;
    for (size_t i = 1; i < cand.size(); ++i)
        if (cand[i].best < cand[im].best - 1e-6) im = i;
    if (cand.empty() || cand[im].best > roMax - 0.01) { op.warnings << QStringLiteral("Takım (Ø%1) unsura sığmıyor: daha küçük freze seçin").arg(t.dia, 0, 'f', 1); return; }
    {
        // altın oran araması (kanal eni = takım çapında orta açı kesin olmalı)
        double lo = cand[im].c - dense, hi = cand[im].c + dense;
        const double gr = 0.5 * (std::sqrt(5.0) - 1);
        for (int it = 0; it < 22; ++it) {
            const double x1 = hi - gr * (hi - lo), x2 = lo + gr * (hi - lo);
            AngleData a1 = build(x1), a2 = build(x2);
            if (bestOf(a1) <= bestOf(a2)) hi = x2; else lo = x1;
        }
        AngleData a = build(0.5 * (lo + hi));
        if (bestOf(a) <= cand[im].best) cand[im] = std::move(a);
    }
    bool first = true;
    double scallop = 0;
    // her aday açıda z örneklerinde gereken uç yarıçapı
    std::vector<std::vector<double>> req(cand.size());
    std::vector<double> levels;
    for (size_t k = 0; k < cand.size(); ++k) {
        for (double z : zsamp) req[k].push_back(need(cand[k], z) + floorA);
        for (double r : req[k])
            if (r < roMax - 0.01) levels.push_back(r);
    }
    const double deepest = *std::min_element(levels.begin(), levels.end());
    std::vector<double> L;
    const int n = std::max(1, int(std::ceil((roMax - deepest) / doc - 1e-9)));
    for (int i = 1; i <= n; ++i) L.push_back(roMax - (roMax - deepest) * i / n);
    // açıların kendi taban yarıçapları da paso (düz taban kesin)
    for (size_t k = 0; k < cand.size(); ++k) {
        const double b = *std::min_element(req[k].begin(), req[k].end());
        if (b < roMax - 0.01) L.push_back(b);
    }
    std::sort(L.begin(), L.end(), std::greater<double>());
    L.erase(std::unique(L.begin(), L.end(), [](double a, double b) { return std::abs(a - b) < 0.05; }), L.end());
    if (!L.empty() && L.back() > deepest + 1e-6) L.back() = deepest;
    bool flip = false;
    for (double lv : L) {
        // bu seviyede inebilen açılar: ortadan iki yana yan kayma adımıyla, en uçta duvara yaslanan
        auto feasible = [&](size_t k) {
            for (double r : req[k]) if (r <= lv + 1e-6) return true;
            return false;
        };
        std::vector<size_t> pick;
        if (!feasible(im)) continue;
        pick.push_back(im);
        const double dAl = step / std::max(1.0, lv) * 180 / kPi;
        for (int dir : {-1, 1}) {
            double lastC = cand[im].c;
            long i = long(im), lastF = long(im);
            while (true) {
                i += dir;
                if (i < 0 || i >= long(cand.size()) || !feasible(size_t(i))) break;
                lastF = i;
                if (std::abs(cand[size_t(i)].c - lastC) >= dAl - 1e-9) { pick.push_back(size_t(i)); lastC = cand[size_t(i)].c; }
            }
            if (std::abs(cand[size_t(lastF)].c - lastC) > 1e-9) pick.push_back(size_t(lastF));
            scallop = std::max(scallop, lv * (1 / std::cos(std::min(dAl, 30.0) * kPi / 360) - 1));
        }
        std::sort(pick.begin(), pick.end());
        if (flip) std::reverse(pick.begin(), pick.end());
        bool any = false;
        for (size_t k : pick) {
            size_t i = 0;
            while (i < zsamp.size()) {
                while (i < zsamp.size() && req[k][i] > lv + 1e-6) ++i;
                const size_t i0 = i;
                while (i < zsamp.size() && req[k][i] <= lv + 1e-6) ++i;
                if (i <= i0) continue;
                const double za = zsamp[i0], zb = zsamp[i - 1];
                Move m;
                m.y = 1;  // C bölüntülü (fren takılı)
                auto add = [&](Move::Type ty, double z, double r, double pct) {
                    m.type = ty; m.z = z; m.r = r; m.c = cand[k].c; m.feedPct = pct;
                    op.moves.push_back(m);
                };
                if (first) { add(Move::Rapid, za, rSafe + 5, 100); first = false; }
                add(Move::Rapid, za, rSafe, 100);
                if (lv + doc + 0.5 < rSafe) add(Move::Rapid, za, lv + doc + 0.5, 100);
                add(Move::Feed, za, lv, std::clamp(p.millPlungePct, 5.0, 100.0));
                if (std::abs(za - zb) > 1e-6) add(Move::Feed, zb, lv, 100);
                add(Move::Rapid, zb, rSafe, 100);
                any = true;
            }
        }
        if (any) { ++nLevels; flip = !flip; }
    }
    // tarak: komşu paslar arası teğet boşluk (Y ekseni yok)
    (void)scallop;
    if (!op.moves.empty()) {
        Move m = op.moves.back();
        m.type = Move::Rapid;
        m.r = rSafe + 5;
        op.moves.push_back(m);
    }
}

void computeCMill(Operation &op, const Job &job, const Tool &t, double openTop) {
    const OpParams &p = op.p;
    const MillGeom &g = op.mill;
    if (!t.isLive()) {
        op.warnings << QStringLiteral("C ekseni freze tahrikli takım ister");
        return;
    }
    if (!t.endMill) op.warnings << QStringLiteral("Takım parmak freze değil (matkap): takım deposundan tahrikli parmak freze seçin");
    if (!g.valid()) {
        op.warnings << QStringLiteral("Freze unsuru yok: Unsurlar adımında Unsur Bul ile alın / yan freze unsuru seçip bu işlemi ekleyin");
        return;
    }
    const bool face = op.kind == OpKind::CMillFace;
    if (face != (g.type == 0)) {
        op.warnings << (face ? QStringLiteral("Unsur yan freze unsuru: Yandan Freze (G07.1) kullanın")
                             : QStringLiteral("Unsur alın freze unsuru: Alından Freze (G12.1) kullanın"));
        return;
    }
    if (face && t.kind != ToolKind::LiveAxial) op.warnings << QStringLiteral("Alından freze eksenel tahrikli takım ister");
    if (!face && t.kind != ToolKind::LiveRadial) op.warnings << QStringLiteral("Yandan freze radyal tahrikli takım ister");
    const double tr = std::max(0.25, t.dia / 2);
    const double tol = 0.03;  // dar kanalda (takım çapı = kanal eni) takım sığsın diye tolerans (ızgara yarım adımı)
    const double step = std::max(0.05, t.dia * std::clamp(p.millStepPct, 5.0, 100.0) / 100.0);
    const double doc = std::max(0.05, p.millDoc);
    auto mk = [&](Move::Type ty, double z, double r, double cDeg) {
        Move m;
        m.type = ty; m.z = z; m.r = r; m.c = cDeg;
        m.feedPct = ty == Move::Feed ? 100 : 100;
        op.moves.push_back(m);
    };
    auto plunge = [&](double z, double r, double c) {
        Move m;
        m.type = Move::Feed; m.z = z; m.r = r; m.c = c;
        m.feedPct = std::clamp(p.millPlungePct, 5.0, 100.0);
        op.moves.push_back(m);
    };
    int nLevels = 0;
    if (face) {
        // ---- G12.1: Z pasoları, her pasoda kontur paralel boşaltma
        const double zTop = g.zTop(), zFloor = g.zBottom() + std::max(0.0, p.millFloorAllow);
        const double zSafe = std::max(job.stock.faceAllow, zTop) + std::max(1.0, p.clearance);
        if (zTop - zFloor < 1e-3) { op.warnings << QStringLiteral("Unsur derinliği yok"); return; }
        if (t.endMill && zTop - zFloor > t.fluteLen + 1e-6)
            op.warnings << QStringLiteral("Derinlik %1 mm, frezenin kesme boyu %2 mm").arg(zTop - zFloor, 0, 'f', 1).arg(t.fluteLen, 0, 'f', 0);
        std::vector<double> levels;
        const int n = std::max(1, int(std::ceil((zTop - zFloor) / doc - 1e-9)));
        for (int i = 1; i <= n; ++i) levels.push_back(zTop - (zTop - zFloor) * i / n);
        const double erode = tr + std::max(0.0, p.millSideAllow) - tol;
        bool first = true;
        for (double z : levels) {
            // takımın tabanı z'de: z'nin hemen üstündeki dilim
            int si = 0;
            while (si + 1 < int(g.zs.size()) - 1 && g.zs[size_t(si + 1)] > z + 1e-6) ++si;
            const PathsD rem = toPathsD(g.remove[size_t(si)]);
            const PathsD ko = toPathsD(g.keepOut[size_t(si)]);
            const RectD bb = boundsOf(rem);
            const double m = tr + 30;
            PathsD big{{PointD(bb.left - m, bb.top - m), PointD(bb.right + m, bb.top - m), PointD(bb.right + m, bb.bottom + m), PointD(bb.left - m, bb.bottom + m)}};
            PathsD allowed = offset(Difference(big, ko, FillRule::NonZero, kPrec), -erode);
            // yalnız alınacak bölgeyi tarayan merkezler
            PathsD domain = Intersect(allowed, offset(rem, tr - 0.05), FillRule::NonZero, kPrec);
            domain = SimplifyPaths(domain, 0.003);
            if (domain.empty()) continue;
            ++nLevels;
            const std::vector<PathD> loops = pocketLoops(domain, step);
            // kapalı cepte içten dışa (ortadan dalış), açık konturda dıştan içe
            std::vector<PathD> order(loops.begin(), loops.end());
            if (!g.open) std::reverse(order.begin(), order.end());
            for (const PathD &lp : order) {
                // başlangıç: en dıştaki (açık unsurda havada) nokta
                size_t k = 0;
                double best = -1;
                for (size_t i = 0; i < lp.size(); ++i) {
                    const double r = std::hypot(lp[i].x, lp[i].y);
                    if (r > best) { best = r; k = i; }
                }
                const PathD q = rotateTo(lp, k);
                auto polar = [](const PointD &pt, double &r, double &c) { r = std::hypot(pt.x, pt.y); c = std::atan2(pt.y, pt.x) * 180 / kPi; };
                double r0, c0;
                polar(q.front(), r0, c0);
                if (first) { mk(Move::Rapid, zSafe + 5, r0, c0); first = false; }
                mk(Move::Rapid, zSafe, r0, c0);
                const double zNear = std::max(z + doc, openTop) + 0.5;
                mk(Move::Rapid, z + std::max(0.5, doc) + 0.5 < zSafe && zNear < zSafe ? zNear : zSafe, r0, c0);
                plunge(z, r0, c0);
                for (size_t i = 1; i < q.size(); ++i) {
                    double r, c;
                    polar(q[i], r, c);
                    mk(Move::Feed, z, r, c);
                }
                const Move last = op.moves.back();
                mk(Move::Rapid, zSafe, last.r, last.c);
            }
        }
        if (!op.moves.empty()) {
            const Move last = op.moves.back();
            mk(Move::Rapid, zSafe + 5, last.r, last.c);
        }
    } else {
        if (p.millSideMode == 0) {
            computeSideIndexed(op, job, t, nLevels);
        } else {
        // ---- G07.1: X (yarıçap) pasoları; her pasoda açılmış silindirde (yay boyu, z) boşaltma
        const int ns = int(g.zs.size()) - 1;
        auto RS = [&](int s, int j) { return g.rs[size_t(s * g.na + j)]; };
        auto ang = [&](int j) { return g.a0 + (j + 0.5) * g.da; };  // derece
        std::vector<PathsD> solids;
        for (const auto &k : g.keepOut) solids.push_back(toPathsD(k));
        double roMax = 0, rsMin = 1e30, c0 = 0;
        for (int s = 0; s < ns; ++s) {
            roMax = std::max(roMax, g.rOut[size_t(s)]);
            for (int j = 0; j < g.na; ++j)
                if (RS(s, j) < g.rOut[size_t(s)] - 0.05 && RS(s, j) < rsMin) { rsMin = RS(s, j); c0 = ang(j); }
        }
        if (rsMin > 1e29) { op.warnings << QStringLiteral("Unsur derinliği yok"); return; }
        // düz taban (kama kanalı): yüzey r·cos(C - C0) = d düzlemi. Kenar yarıçapına kadar G07.1, tabanı C bölüntülü düz pasolar
        const double d = rsMin;
        struct Band { int s, j0, j1; };
        std::vector<Band> bands;
        double rEdge = d;
        for (int s = 0; s < ns; ++s) {
            int jm = -1;
            double best = 1e30;
            for (int j = 0; j < g.na; ++j) {
                const double r = RS(s, j);
                if (r >= g.rOut[size_t(s)] - 0.05) continue;
                const double e = std::abs(r * std::cos((ang(j) - c0) * kPi / 180) - d);
                if (e < 0.03 && std::abs(ang(j) - c0) < best) { best = std::abs(ang(j) - c0); jm = j; }
            }
            if (jm < 0) continue;
            int j0 = jm, j1 = jm;
            auto onPlane = [&](int j) {
                return j >= 0 && j < g.na && RS(s, j) < g.rOut[size_t(s)] - 0.05 && std::abs(RS(s, j) * std::cos((ang(j) - c0) * kPi / 180) - d) < 0.03;
            };
            while (onPlane(j0 - 1)) --j0;
            while (onPlane(j1 + 1)) ++j1;
            bands.push_back({s, j0, j1});
            for (int j = j0; j <= j1; ++j) rEdge = std::max(rEdge, RS(s, j));
        }
        const bool flat = !bands.empty() && rEdge - d > 0.01;
        const double rFloor = (flat ? rEdge : rsMin) + std::max(0.0, p.millFloorAllow);
        const double rSafe = std::max(roMax, job.stock.diameter / 2) + std::max(1.0, p.clearance);
        if (t.endMill && roMax - rsMin > t.fluteLen + 1e-6)
            op.warnings << QStringLiteral("Derinlik %1 mm, frezenin kesme boyu %2 mm").arg(roMax - rsMin, 0, 'f', 1).arg(t.fluteLen, 0, 'f', 0);
        std::vector<double> levels;
        const int n = std::max(1, int(std::ceil((roMax - rFloor) / doc - 1e-9)));
        for (int i = 1; i <= n; ++i) levels.push_back(roMax - (roMax - rFloor) * i / n);
        const double erodeBase = tr + std::max(0.0, p.millSideAllow) - tol;
        bool first = true;
        for (double L : levels) {
            // bu yarıçapta kesilebilecek hücreler: parça yüzeyi L'nin altında (ya da eşit)
            const double k = L * kPi / 180;  // derece -> mm (yay boyu, L yarıçapında)
            // açılmış silindirde takım ucu dairesi teğet düzlemdekinden dar, duvarlar geniş görünür: güvenlik payı
            const double erode = erodeBase + tr * tr * tr / (3 * L * L) + 0.03;
            PathsD cells;
            for (int s = 0; s < ns; ++s) {
                // L yarıçapındaki nokta boşlukta mı (takım ucu) ve altında taban var mı
                const PathsD &sol = solids[size_t(s)];
                // takım gövdesi de (L'den dış çapa) boşlukta kalmalı: ışın boyunca birkaç yarıçapta denetlenir
                const double ro = g.rOut[size_t(s)];
                auto cut = [&](int j) {
                    if (RS(s, j) > L + 1e-3) return false;
                    const double a = ang(j) * kPi / 180;
                    for (double rr : {L, 0.5 * (L + ro), ro - 0.05}) {
                        if (rr < L) continue;
                        const PointD pt(rr * std::cos(a), rr * std::sin(a));
                        int inside = 0;
                        for (const PathD &pp : sol)
                            if (PointInPolygon(pt, pp) != PointInPolygonResult::IsOutside) inside ^= 1;
                        if (inside) return false;
                    }
                    return true;
                };
                int j = 0;
                while (j < g.na) {
                    while (j < g.na && !cut(j)) ++j;
                    const int j0 = j;
                    while (j < g.na && cut(j)) ++j;
                    if (j > j0) {
                        const double a0 = (g.a0 + j0 * g.da) * k, a1 = (g.a0 + j * g.da) * k;
                        const double z0 = g.zs[size_t(s + 1)], z1 = g.zs[size_t(s)];
                        cells.push_back({PointD(a0, z0), PointD(a1, z0), PointD(a1, z1), PointD(a0, z1)});
                    }
                }
            }
            if (cells.empty()) continue;
            cells = Union(cells, FillRule::NonZero, kPrec);
            cells = SimplifyPaths(cells, 0.02);
            const PathsD domain = SimplifyPaths(offset(cells, -erode), 0.003);
            if (qEnvironmentVariableIsSet("FURCAM_CMILL_DEBUG")) {
                const RectD cb = boundsOf(cells);
                std::fprintf(stderr, "yan L %.3f hücre %zu alan %.2f kutu %.3f..%.3f x %.3f..%.3f, alan(domain) %.3f\n", L, cells.size(), areaOf(cells), cb.left, cb.right, cb.top, cb.bottom, areaOf(domain));
            }
            if (domain.empty()) continue;
            ++nLevels;
            const std::vector<PathD> loops = pocketLoops(domain, step);
            std::vector<PathD> order(loops.rbegin(), loops.rend());  // içten dışa
            for (const PathD &lp : order) {
                const PathD q = rotateTo(lp, 0);
                auto cz = [&](const PointD &pt, double &c, double &z) { c = pt.x / k; z = pt.y; };
                double cs, z0;
                cz(q.front(), cs, z0);
                if (first) { mk(Move::Rapid, z0, rSafe + 5, cs); first = false; }
                mk(Move::Rapid, z0, rSafe, cs);
                plunge(z0, L, cs);
                for (size_t i = 1; i < q.size(); ++i) {
                    double c, z;
                    cz(q[i], c, z);
                    mk(Move::Feed, z, L, c);
                }
                const Move last = op.moves.back();
                mk(Move::Rapid, last.z, rSafe, last.c);
            }
        }
        if (flat && p.millFloorAllow < 1e-9) {
            // düz taban: taban düzleminde (t = d tan(C - C0), z) bölge, takım yarıçapı kadar daralt; her pasoda C sabit (fren),
            // takım düzleme dik değilse (C ≠ C0) düzleme değmeyecek yarıçapta
            PathsD fl;
            for (const Band &bd : bands) {
                const double t0 = d * std::tan((g.a0 + bd.j0 * g.da - c0) * kPi / 180), t1 = d * std::tan((g.a0 + (bd.j1 + 1) * g.da - c0) * kPi / 180);
                fl.push_back({PointD(t0, g.zs[size_t(bd.s + 1)]), PointD(t1, g.zs[size_t(bd.s + 1)]), PointD(t1, g.zs[size_t(bd.s)]), PointD(t0, g.zs[size_t(bd.s)])});
            }
            fl = SimplifyPaths(Union(fl, FillRule::NonZero, kPrec), 0.02);
            // taban bandı yaklaşık (hücre yarım adımı): takım uçları ve yan duvarı aşmasın
            const PathsD dom = offset(fl, -(tr + 0.05));
            if (!dom.empty()) {
                const RectD bb = boundsOf(dom);
                std::vector<double> ts;
                double left = bb.left, right = bb.right;
                // eğik duran takımın gövdesi dış çapta da yan duvara değmesin: r sin(C - C0) + takım yarıçapı <= duvar
                auto lim = [&](double v) { return d * std::tan(std::asin(std::clamp(v / roMax, -0.9, 0.9))); };
                if (left < 0) left = std::min(0.0, std::max(left, lim(left)));
                if (right > 0) right = std::max(0.0, std::min(right, lim(right)));
                const double in = std::min(0.01, 0.25 * (right - left));  // çizgi bölge kenarına denk gelmesin
                left += in; right -= in;
                const double w = right - left;
                const int np = std::max(1, int(std::ceil(w / step - 1e-9)) + 1);
                if (w < 0.02) ts.push_back(0.5 * (left + right));
                else for (int i = 0; i < np; ++i) ts.push_back(left + w * i / (np - 1));
                // orta paso (C = C0): takım düzleme dik, tabanı tam ölçüde bırakır
                if (left < -0.01 && right > 0.01 && std::none_of(ts.begin(), ts.end(), [](double v) { return std::abs(v) < 0.01; }))
                    ts.insert(std::upper_bound(ts.begin(), ts.end(), 0.0), 0.0);
                // pasolardan sonra tabanda kalan en büyük yükseklik (takım tabanlarının en alçağı)
                double scallop = 0;
                for (int i = 0; i <= 200; ++i) {
                    const double x = left - tr + (right - left + 2 * tr) * i / 200;
                    double h = 1e30;
                    for (double tv : ts) {
                        const double dl = std::atan2(tv, d), rh = (d + tr * std::abs(std::sin(dl))) / std::cos(dl);
                        const double q = (x - rh * std::sin(dl)) / std::cos(dl);
                        if (std::abs(q) <= tr + 1e-6) h = std::min(h, rh * std::cos(dl) - q * std::sin(dl) - d);
                    }
                    if (h < 1e29) scallop = std::max(scallop, h);
                }
                for (double tv : ts) {
                    // t konumundaki z aralıkları
                    PathsD line{{PointD(tv, bb.top - 1), PointD(tv, bb.bottom + 1)}};
                    ClipperD cl(kPrec);
                    cl.AddOpenSubject(line);
                    cl.AddClip(dom);
                    PathsD closedSol, openSol;
                    cl.Execute(ClipType::Intersection, FillRule::NonZero, closedSol, openSol);
                    const double cDeg = c0 + std::atan2(tv, d) * 180 / kPi;
                    const double delta = (cDeg - c0) * kPi / 180;
                    const double rho = (d + tr * std::abs(std::sin(delta))) / std::cos(delta);  // düzleme değmeden
                    for (const PathD &sgm : openSol) {
                        if (sgm.size() < 2) continue;
                        const double za = std::max(sgm.front().y, sgm.back().y), zb = std::min(sgm.front().y, sgm.back().y);
                        Move m;
                        m.y = 1;  // C bölüntülü (G07.1 dışında, fren takılı)
                        auto add = [&](Move::Type ty, double z, double r, double pct) {
                            m.type = ty; m.z = z; m.r = r; m.c = cDeg; m.feedPct = pct;
                            op.moves.push_back(m);
                        };
                        if (first) { add(Move::Rapid, za, rSafe + 5, 100); first = false; }
                        add(Move::Rapid, za, rSafe, 100);
                        add(Move::Rapid, za, rFloor + 0.5, 100);
                        add(Move::Feed, za, rho, std::clamp(p.millPlungePct, 5.0, 100.0));
                        add(Move::Feed, zb, rho, 100);
                        add(Move::Rapid, zb, rSafe, 100);
                    }
                }
                ++nLevels;
                if (scallop > 0.01)
                    op.warnings << QStringLiteral("Taban takım çapından geniş: Y ekseni yok, C bölüntülü pasolar %1 mm tarak bırakır").arg(scallop, 0, 'f', 2);
            } else
                op.warnings << QStringLiteral("Düz taban için takım büyük: taban %1 mm silindirik kalır").arg(rEdge - d, 0, 'f', 2);
        } else if (flat)
            op.warnings << QStringLiteral("Taban payı var: düz taban pasosu yapılmadı");
        if (!op.moves.empty()) {
            const Move last = op.moves.back();
            Move m = last;
            m.type = Move::Rapid;
            m.r = rSafe + 5;
            op.moves.push_back(m);
        }
        }
    }
    if (nLevels == 0 && op.warnings.isEmpty())
        op.warnings << QStringLiteral("Takım (Ø%1) unsura sığmıyor: daha küçük freze seçin").arg(t.dia, 0, 'f', 1);
}

}  // namespace lathe
