// Tel erozyon: STEP / IGES modelinden kesilecek konturlar. Çizgi, yay ve daireler modeldeki tam ölçüsüyle gelir.
#include "CadShape.h"
#include "WireEdm.h"

#ifdef FURCAM_HAVE_OCCT
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Section.hxx>
#include <BRep_Tool.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <GProp_GProps.hxx>
#include <Geom_Surface.hxx>
#include <ShapeAnalysis_Surface.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#endif

#include <algorithm>
#include <cmath>
#include <limits>

namespace wire {
#ifdef FURCAM_HAVE_OCCT
namespace {
constexpr double kPi = 3.14159265358979323846;
double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

// Bir yan yüzün kesitteki izi
struct Trace {
    TopoDS_Face face;
    std::vector<QPointF> pts;
};
struct Piece {
    QPointF a, b;
    TopoDS_Face face;
    std::vector<PathSeg2D> segs;  // a'dan b'ye
    std::vector<QPointF> fine;    // serbest eğrinin 0.0005 kirişli noktaları
};
struct Loop {
    QPointF start;
    std::vector<PathSeg2D> segs;
    std::vector<Trace> walls;     // sırayla geçilen yan yüzler
    std::vector<QPointF> pts;     // kiriş 0.001 mm (son nokta = ilk)
    double area = 0;
    QPointF centre;
    bool circle = false;
    double radius = 0;
};

void turn(Piece &p) {
    std::vector<PathSeg2D> r;
    for (size_t i = p.segs.size(); i-- > 0;) {
        PathSeg2D s = p.segs[i];
        s.end = i ? p.segs[i - 1].end : p.a;
        s.cw = !s.cw;
        r.push_back(s);
    }
    p.segs = std::move(r);
    std::swap(p.a, p.b);
    std::reverse(p.fine.begin(), p.fine.end());
}

void finish(Loop &l) {
    // Aynı dairenin art arda yayları ve aynı doğrunun parçaları birleşir
    std::vector<PathSeg2D> out;
    QPointF from = l.start, prev = l.start;
    for (const PathSeg2D &s : l.segs) {
        bool join = false;
        if (!out.empty() && out.back().arc == s.arc) {
            PathSeg2D &o = out.back();
            if (s.arc) {
                const double r = dist(from, s.center);
                // Birleşen yay tam turdan küçük kalmalı (başı ile sonu ayrı)
                join = o.cw == s.cw && dist(o.center, s.center) < 1e-5 && std::fabs(dist(prev, o.center) - r) < 1e-5 && dist(prev, s.end) > 1e-4 && [&] {
                    const auto sweep = [&](QPointF a, QPointF b) {
                        double w = std::atan2(b.y() - s.center.y(), b.x() - s.center.x()) - std::atan2(a.y() - s.center.y(), a.x() - s.center.x());
                        if (s.cw) w = -w;
                        while (w <= 1e-9) w += 2 * kPi;
                        return w;
                    };
                    return sweep(prev, o.end) + sweep(from, s.end) < 2 * kPi - 1e-3;
                }();
            } else {
                const QPointF u = o.end - prev, v = s.end - from;
                const double a = std::hypot(u.x(), u.y()), b = std::hypot(v.x(), v.y());
                join = a > 1e-9 && b > 1e-9 && std::fabs(u.x() * v.y() - u.y() * v.x()) / (a * b) < 1e-7 && u.x() * v.x() + u.y() * v.y() > 0;
            }
        }
        if (join) out.back().end = s.end;
        else {
            prev = from;
            out.push_back(s);
        }
        from = s.end;
    }
    l.segs = std::move(out);
    l.pts = {l.start};
    from = l.start;
    for (const PathSeg2D &s : l.segs) {
        if (s.arc) {
            const double r = dist(from, s.center), a0 = std::atan2(from.y() - s.center.y(), from.x() - s.center.x());
            double w = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x()) - a0;
            if (s.cw) w = -w;
            while (w <= 1e-9) w += 2 * kPi;
            const int n = std::max(2, int(std::ceil(w / std::max(0.01, 2 * std::acos(std::max(-1.0, 1 - 0.001 / std::max(r, 0.002)))))));
            for (int i = 1; i < n; ++i) {
                const double a = a0 + (s.cw ? -1 : 1) * w * i / n;
                l.pts.push_back(s.center + QPointF(r * std::cos(a), r * std::sin(a)));
            }
        }
        l.pts.push_back(s.end);
        from = s.end;
    }
    l.pts.back() = l.start;
    if (!l.segs.empty()) l.segs.back().end = l.start;
    double a = 0, cx = 0, cy = 0;
    for (size_t i = 1; i < l.pts.size(); ++i) {
        const QPointF p = l.pts[i - 1] - l.start, q = l.pts[i] - l.start;
        const double c = p.x() * q.y() - q.x() * p.y();
        a += c;
        cx += (p.x() + q.x()) * c;
        cy += (p.y() + q.y()) * c;
    }
    l.area = a / 2;
    l.centre = std::fabs(a) > 1e-12 ? l.start + QPointF(cx / (3 * a), cy / (3 * a)) : l.start;
    l.circle = !l.segs.empty() && std::all_of(l.segs.begin(), l.segs.end(), [&](const PathSeg2D &s) { return s.arc && dist(s.center, l.segs[0].center) < 1e-4; });
    if (l.circle) {
        l.centre = l.segs[0].center;
        l.radius = dist(l.start, l.centre);
    }
}

// z yüksekliğindeki kesit: kapalı halkalar. open: kapanmayan parça kaldı
std::vector<Loop> section(const TopoDS_Shape &shape, double z, bool *open) {
    BRepAlgoAPI_Section sec(shape, gp_Pln(gp_Pnt(0, 0, z), gp_Dir(0, 0, 1)), Standard_False);
    sec.Approximation(Standard_True);
    sec.Build();
    std::vector<Piece> parts;
    if (!sec.IsDone()) return {};
    for (TopExp_Explorer ex(sec.Shape(), TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
        TopoDS_Shape wall;
        sec.HasAncestorFaceOn1(ex.Current(), wall);
        const double u0 = c.FirstParameter(), u1 = c.LastParameter();
        const auto P = [&](double u) {
            const gp_Pnt p = c.Value(u);
            return QPointF(p.X(), p.Y());
        };
        Piece p;
        if (!wall.IsNull()) p.face = TopoDS::Face(wall);
        p.a = P(u0);
        p.b = P(u1);
        if (c.GetType() == GeomAbs_Line) {
            p.segs.push_back({false, false, p.b, {}});
        } else if (c.GetType() == GeomAbs_Circle) {
            const gp_Circ k = c.Circle();
            const QPointF m(k.Location().X(), k.Location().Y());
            const bool cw = k.Axis().Direction().Z() < 0;
            if (u1 - u0 > 2 * kPi - 1e-7) {  // tam daire: iki yarım
                p.b = p.a;
                p.segs.push_back({true, cw, P((u0 + u1) / 2), m});
                p.segs.push_back({true, cw, p.b, m});
            } else {
                p.segs.push_back({true, cw, p.b, m});
            }
        } else {  // serbest eğri, elips: 0.002 mm kirişle
            GCPnts_TangentialDeflection d(c, 0.05, 0.002);
            for (int i = 2; i <= d.NbPoints(); ++i) p.segs.push_back({false, false, QPointF(d.Value(i).X(), d.Value(i).Y()), {}});
            if (p.segs.empty()) continue;
            p.segs.back().end = p.b;
            GCPnts_TangentialDeflection f(c, 0.05, 0.0005);
            for (int i = 1; i <= f.NbPoints(); ++i) p.fine.emplace_back(f.Value(i).X(), f.Value(i).Y());
        }
        if (dist(p.a, p.b) < 1e-7 && p.segs.size() < 2) continue;
        parts.push_back(std::move(p));
    }
    // Uçları değen parçalar zincirlenir
    std::vector<Loop> out;
    std::vector<bool> used(parts.size(), false);
    for (size_t i = 0; i < parts.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        Loop l;
        l.start = parts[i].a;
        l.segs = parts[i].segs;
        QPointF end = parts[i].b;
        const auto trace = [&l](const Piece &p) {
            std::vector<Seg> s;
            for (const PathSeg2D &q : p.segs) s.push_back(Seg{q.arc, q.cw, q.end, q.center});
            std::vector<QPointF> t = p.fine.empty() ? tessellateSegs(p.a, s, 0.0005) : p.fine;
            if (!l.walls.empty() && !p.face.IsNull() && l.walls.back().face.IsSame(p.face)) l.walls.back().pts.insert(l.walls.back().pts.end(), t.begin() + 1, t.end());
            else l.walls.push_back({p.face, std::move(t)});
        };
        trace(parts[i]);
        while (dist(end, l.start) > 1e-3 || (l.segs.size() < 2)) {
            size_t best = parts.size();
            double bd = 1e-3;
            bool flip = false;
            for (size_t k = 0; k < parts.size(); ++k) {
                if (used[k]) continue;
                if (dist(parts[k].a, end) < bd) { bd = dist(parts[k].a, end); best = k; flip = false; }
                if (dist(parts[k].b, end) < bd) { bd = dist(parts[k].b, end); best = k; flip = true; }
            }
            if (best == parts.size()) break;
            used[best] = true;
            if (flip) turn(parts[best]);
            l.segs.insert(l.segs.end(), parts[best].segs.begin(), parts[best].segs.end());
            trace(parts[best]);
            end = parts[best].b;
        }
        if (dist(end, l.start) > 1e-3 || l.segs.size() < 2) {
            if (open) *open = true;
            continue;
        }
        finish(l);
        if (std::fabs(l.area) > 1e-4) out.push_back(std::move(l));
    }
    return out;
}

double away(const Loop &l, QPointF p) {
    double d = std::numeric_limits<double>::max();
    for (size_t i = 1; i < l.pts.size(); ++i) {
        const QPointF a = l.pts[i - 1], b = l.pts[i] - a;
        const double q = b.x() * b.x() + b.y() * b.y(), t = q > 0 ? std::clamp(((p.x() - a.x()) * b.x() + (p.y() - a.y()) * b.y()) / q, 0.0, 1.0) : 0;
        d = std::min(d, dist(a + b * t, p));
    }
    return d;
}
double deviation(const Loop &a, const Loop &b) {
    double d = 0;
    for (const QPointF &p : a.pts) d = std::max(d, away(b, p));
    for (const QPointF &p : b.pts) d = std::max(d, away(a, p));
    return d;
}
// a'nın b kesitindeki karşılığı: merkezi en yakın, boyu benzer
int mate(const Loop &a, const std::vector<Loop> &b, const std::vector<bool> &used) {
    int best = -1;
    double bd = 0.25 * std::sqrt(std::fabs(a.area));
    for (size_t j = 0; j < b.size(); ++j) {
        const double k = std::fabs(b[j].area) / std::fabs(a.area);
        if (used[j] || k < 0.2 || k > 5) continue;
        if (const double d = dist(a.centre, b[j].centre); d < bd) bd = d, best = int(j);
    }
    return best;
}

double away(const std::vector<QPointF> &pts, QPointF p) {
    Loop l;
    l.pts = pts;
    return away(l, p);
}

// Yüzde lo izinin her noktasından geçen düz çizginin (tel) hi izindeki yeri. Düzlemde uçlar yeter.
void pairWall(const TopoDS_Face &face, const std::vector<QPointF> &lo, const std::vector<QPointF> &hi, double z0, double z1, std::vector<QPointF> &a, std::vector<QPointF> &b) {
    const auto length = [](const std::vector<QPointF> &v) {
        std::vector<double> s{0};
        for (size_t i = 1; i < v.size(); ++i) s.push_back(s.back() + dist(v[i - 1], v[i]));
        return s;
    };
    const std::vector<double> sl = length(lo), sh = length(hi);
    const auto at = [](const std::vector<QPointF> &v, const std::vector<double> &s, double u) {
        for (size_t i = 1; i < v.size(); ++i)
            if (u <= s[i] && s[i] > s[i - 1]) return v[i - 1] + (v[i] - v[i - 1]) * ((u - s[i - 1]) / (s[i] - s[i - 1]));
        return v.back();
    };
    const auto where = [](const std::vector<QPointF> &v, const std::vector<double> &s, QPointF p) {
        double bd = std::numeric_limits<double>::max(), u = 0;
        for (size_t i = 1; i < v.size(); ++i) {
            const QPointF d = v[i] - v[i - 1];
            const double q = d.x() * d.x() + d.y() * d.y(), t = q > 0 ? std::clamp(((p.x() - v[i - 1].x()) * d.x() + (p.y() - v[i - 1].y()) * d.y()) / q, 0.0, 1.0) : 0;
            if (const double k = dist(v[i - 1] + d * t, p); k < bd) bd = k, u = s[i - 1] + t * (s[i] - s[i - 1]);
        }
        return u;
    };
    std::vector<std::pair<double, double>> m{{0, 0}, {sl.back(), sh.back()}};
    const bool flat = face.IsNull() || BRepAdaptor_Surface(face).GetType() == GeomAbs_Plane;
    if (!flat && sl.back() > 1e-3 && sh.back() > 1e-3) {
        const Handle(Geom_Surface) g = BRep_Tool::Surface(face);
        ShapeAnalysis_Surface sa(g);
        // p'den geçen iki yüzey çizgisinden (u sabit, v sabit) öbür kesite düz varanı
        const auto cross = [&](QPointF p, double z, double zTo, const std::vector<QPointF> &to, QPointF &q) {
            const gp_Pnt2d uv = sa.ValueOfUV(gp_Pnt(p.x(), p.y(), z), 1e-6);
            gp_Pnt c;
            gp_Vec du, dv;
            g->D1(uv.X(), uv.Y(), c, du, dv);
            double best = 0.02;
            bool ok = false;
            for (const gp_Vec &d : {dv, du}) {
                if (d.Magnitude() < 1e-12 || std::fabs(d.Z()) < 0.05 * d.Magnitude()) continue;
                const double k = (zTo - z) / d.Z();
                const QPointF r(p.x() + d.X() * k, p.y() + d.Y() * k);
                if (const double e = away(to, r); e < best) best = e, q = r, ok = true;
            }
            return ok;
        };
        QPointF q;
        for (size_t i = 1; i + 1 < lo.size(); ++i) m.push_back({sl[i], cross(lo[i], z0, z1, hi, q) ? where(hi, sh, q) : sl[i] / sl.back() * sh.back()});
        for (size_t i = 1; i + 1 < hi.size(); ++i) m.push_back({cross(hi[i], z1, z0, lo, q) ? where(lo, sl, q) : sh[i] / sh.back() * sl.back(), sh[i]});
    }
    std::sort(m.begin(), m.end());
    double pl = -1, ph = -1;
    for (const auto &[u, v] : m) {
        if (v < ph - 1e-9 || (u - pl < 1e-5 && v - ph < 1e-5)) continue;
        a.push_back(at(lo, sl, u));
        b.push_back(at(hi, sh, v));
        pl = u, ph = v;
    }
}

// Alt ve üst kesit aynı yan yüzlerden aynı sırayla geçiyorsa noktalar yüz yüz eşlenir. Bir ucu sivri yüz (alt köşe
// keskin, üst köşe yuvarlak) kesitin birinde olmayabilir: orada tek noktadır.
bool pairLoops(Loop lo, Loop hi, double z0, double z1, std::vector<QPointF> &a, std::vector<QPointF> &b) {
    for (Loop *l : {&lo, &hi}) {
        if (l->walls.size() > 1 && l->walls.front().face.IsSame(l->walls.back().face)) {  // zincir yüzün ortasından başlamış
            l->walls.back().pts.insert(l->walls.back().pts.end(), l->walls.front().pts.begin() + 1, l->walls.front().pts.end());
            l->walls.erase(l->walls.begin());
        }
        for (const Trace &t : l->walls)
            if (t.face.IsNull()) return false;
        if (l->area < 0) {
            std::reverse(l->walls.begin(), l->walls.end());
            for (Trace &t : l->walls) std::reverse(t.pts.begin(), t.pts.end());
        }
    }
    const auto count = [](const Loop &l, const TopoDS_Face &f) { return std::count_if(l.walls.begin(), l.walls.end(), [&](const Trace &t) { return t.face.IsSame(f); }); };
    size_t i0 = lo.walls.size(), j0 = 0;
    for (size_t i = 0; i < lo.walls.size() && i0 == lo.walls.size(); ++i)
        if (count(lo, lo.walls[i].face) == 1 && count(hi, lo.walls[i].face) == 1) i0 = i;
    if (i0 == lo.walls.size()) return false;
    while (!hi.walls[j0].face.IsSame(lo.walls[i0].face)) ++j0;
    std::rotate(lo.walls.begin(), lo.walls.begin() + long(i0), lo.walls.end());
    std::rotate(hi.walls.begin(), hi.walls.begin() + long(j0), hi.walls.end());
    if (lo.walls.size() == 1 && hi.walls.size() == 1) {  // tek yüz (koni): iki kesitin başı ayrı olabilir, üstünkü alttakinin karşısına alınır
        std::vector<QPointF> &h = hi.walls[0].pts;
        const QPointF p = lo.walls[0].pts.front(), c0 = lo.centre, c1 = hi.centre;
        const double ang = std::atan2(p.y() - c0.y(), p.x() - c0.x());
        h.pop_back();
        size_t k = 0;
        double bd = 10;
        for (size_t i = 0; i < h.size(); ++i)
            if (const double w = std::fabs(std::remainder(std::atan2(h[i].y() - c1.y(), h[i].x() - c1.x()) - ang, 2 * kPi)); w < bd) bd = w, k = i;
        std::rotate(h.begin(), h.begin() + long(k), h.end());
        h.push_back(h.front());
    }
    size_t i = 0, j = 0;
    int single = 0;
    while (i < lo.walls.size() || j < hi.walls.size()) {
        if (i < lo.walls.size() && j < hi.walls.size() && lo.walls[i].face.IsSame(hi.walls[j].face)) {
            pairWall(lo.walls[i].face, lo.walls[i].pts, hi.walls[j].pts, z0, z1, a, b);
            ++i, ++j;
        } else if (i < lo.walls.size() && !count(hi, lo.walls[i].face)) {
            for (const QPointF &p : lo.walls[i].pts) a.push_back(p), b.push_back(b.empty() ? hi.walls[0].pts.front() : b.back());
            ++i, ++single;
        } else if (j < hi.walls.size() && !count(lo, hi.walls[j].face)) {
            const QPointF p = a.empty() ? lo.walls[0].pts.front() : a.back();
            for (const QPointF &q : hi.walls[j].pts) a.push_back(p), b.push_back(q);
            ++j, ++single;
        } else {
            return false;
        }
    }
    // Yüzlerin yarısından çoğu karşılıksızsa bu eğik duvar değil, kademeli deliktir
    if (2 * single > int(lo.walls.size())) return false;
    // Aynı çift bir kez; ikisi de aynı doğruda ve aynı oranda giden ara noktalar atılır
    std::vector<QPointF> ca, cb;
    for (size_t k = 0; k < a.size(); ++k)
        if (ca.empty() || dist(ca.back(), a[k]) > 1e-4 || dist(cb.back(), b[k]) > 1e-4) ca.push_back(a[k]), cb.push_back(b[k]);
    if (ca.size() < 4) return false;
    if (dist(ca.front(), ca.back()) > 1e-3 || dist(cb.front(), cb.back()) > 1e-3) ca.push_back(ca.front()), cb.push_back(cb.front());
    ca.back() = ca.front();
    cb.back() = cb.front();
    a = {ca[0]};
    b = {cb[0]};
    for (size_t s = 0; s + 1 < ca.size();) {
        size_t e = s + 1;
        for (size_t t = s + 2; t < ca.size() && t < s + 400; ++t) {
            const QPointF u = ca[t] - ca[s], v = cb[t] - cb[s];
            const double q = u.x() * u.x() + u.y() * u.y() + v.x() * v.x() + v.y() * v.y();
            bool ok = q > 1e-12;
            for (size_t k = s + 1; k < t && ok; ++k) {
                const QPointF x = ca[k] - ca[s], y = cb[k] - cb[s];
                const double w = (x.x() * u.x() + x.y() * u.y() + y.x() * v.x() + y.y() * v.y()) / q;
                ok = w >= 0 && w <= 1 && dist(x, u * w) < 0.002 && dist(y, v * w) < 0.002;
            }
            if (!ok) break;
            e = t;
        }
        a.push_back(ca[e]);
        b.push_back(cb[e]);
        s = e;
    }
    return a.size() >= 4;
}

// Telin yönü: duvarların çoğu hangi eksene (açılı duvarda 17 dereceye kadar) paralelse. Eşitse Z
gp_Dir wireAxis(const TopoDS_Shape &shape) {
    std::vector<std::pair<gp_Dir, double>> dirs{{gp_Dir(0, 0, 1), 0}, {gp_Dir(1, 0, 0), 0}, {gp_Dir(0, 1, 0), 0}};
    struct F { gp_Dir n; double area; bool cyl; };
    std::vector<F> faces;
    double total = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f, g);
        const double a = std::fabs(g.Mass());
        total += a;
        BRepAdaptor_Surface s(f);
        const bool cyl = s.GetType() == GeomAbs_Cylinder;
        if (!cyl && s.GetType() != GeomAbs_Plane) continue;
        const gp_Dir n = cyl ? s.Cylinder().Axis().Direction() : s.Plane().Axis().Direction();
        faces.push_back({n, a, cyl});
        if (std::none_of(dirs.begin(), dirs.end(), [&](const auto &d) { return d.first.IsParallel(n, 1e-4); })) dirs.push_back({n, 0});
        if (dirs.size() > 40) break;
    }
    for (auto &d : dirs)
        for (const F &f : faces)
            if (f.cyl ? f.n.IsParallel(d.first, 1e-4) : f.n.IsParallel(d.first, 1e-4) || f.n.IsNormal(d.first, 0.3)) d.second += f.area;
    size_t best = 0;
    for (size_t i = 1; i < dirs.size(); ++i)
        if (dirs[i].second > dirs[best].second + 0.02 * total) best = i;
    return dirs[best].first;
}
}  // namespace

bool drawingFromCad(const QString &path, Drawing2D &out, double *height, QStringList *notes, QString *error) {
    out = Drawing2D();
    const auto fail = [&](const QString &m) {
        if (error) *error = m;
        return false;
    };
    try {
        TopoDS_Shape shape = cadimport::readShape(path, error);
        if (shape.IsNull()) return false;
        gp_Dir axis = wireAxis(shape);
        if (!axis.IsParallel(gp_Dir(0, 0, 1), 1e-6)) {
            if (axis.X() + axis.Y() + axis.Z() < 0) axis.Reverse();
            gp_Trsf t;
            t.SetTransformation(gp_Ax3(gp_Pnt(0, 0, 0), axis), gp_Ax3(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)));
            shape = BRepBuilderAPI_Transform(shape, t, Standard_True).Shape();
            if (notes) *notes << QStringLiteral("Model tel yönüne çevrildi (duvarlar Z'ye paralel değildi).");
        }
        Bnd_Box box;
        BRepBndLib::AddOptimal(shape, box, Standard_False, Standard_False);
        if (box.IsVoid()) return fail(QStringLiteral("Model boş."));
        double x0, y0, z0, x1, y1, z1;
        box.Get(x0, y0, z0, x1, y1, z1);
        const double h = z1 - z0;
        if (h < 0.05) return fail(QStringLiteral("Modelin kalınlığı yok (%1 mm).").arg(h, 0, 'f', 3));
        if (height) *height = std::round(h * 1e4) / 1e4;
        // Yüzlerin tam üstünden değil, hemen içinden kesilir
        const double e = std::min(0.001, h * 0.01);
        bool open = false;
        const std::vector<Loop> lo = section(shape, z0 + e, &open), hi = section(shape, z1 - e, &open), mid = section(shape, (z0 + z1) / 2, &open);
        if (lo.empty() && hi.empty()) return fail(QStringLiteral("Modelde kapalı kesit bulunamadı (katı model mi?)."));
        std::vector<bool> usedHi(hi.size(), false), usedMid(mid.size(), false);
        int stepped = 0, blind = 0, bent = 0;
        double bentBy = 0;
        const auto put = [&](const Loop &l, const Loop *upper) {
            Polyline2D p;
            p.closed = true;
            p.pts = l.pts;
            p.layer = QStringLiteral("STEP");
            if (upper) {
                p.upper = upper->pts;
            } else {
                p.exact = l.segs;
                if (l.circle) {
                    p.isCircle = true;
                    p.center = l.centre;
                    p.diameter = 2 * l.radius;
                }
            }
            out.items.push_back(std::move(p));
        };
        for (const Loop &l : lo) {
            const int u = mate(l, hi, usedHi), m = mate(l, mid, usedMid);
            if (m >= 0) usedMid[size_t(m)] = true;
            if (u < 0) {  // üstte yok: kör cep / havşa altı, telle kesilmez
                ++blind;
                continue;
            }
            usedHi[size_t(u)] = true;
            const Loop &t = hi[size_t(u)];
            if (deviation(l, t) < 0.004) {
                put(l, nullptr);
                continue;
            }
            // Yan yüzleri belli eğik duvar: tel her noktada yüzün düz çizgisi boyunca durur. Orta kesitle sınanır
            if (std::vector<QPointF> a, b; pairLoops(l, t, z0 + e, z1 - e, a, b)) {
                double off = 0;
                if (m >= 0)
                    for (size_t k = 0; k < a.size(); ++k) off = std::max(off, away(mid[size_t(m)], (a[k] + b[k]) / 2));
                if (m >= 0 && off < 0.5) {
                    if (off > 0.01) ++bent, bentBy = std::max(bentBy, off);
                    put(l, &t);
                    out.items.back().pts = std::move(a);
                    out.items.back().upper = std::move(b);
                    out.items.back().paired = true;
                    continue;
                }
            }
            // Eğik duvarda orta kesit ikisinin tam ortasındadır; değilse kademeli delik
            const double sl = std::sqrt(std::fabs(l.area)), st = std::sqrt(std::fabs(t.area)), sm = m >= 0 ? std::sqrt(std::fabs(mid[size_t(m)].area)) : -1;
            if (m >= 0 && std::fabs(sm - (sl + st) / 2) < std::max(0.01, 0.1 * std::fabs(sl - st))) {
                put(l, &t);
                continue;
            }
            ++stepped;
            // Kademeli: boydan boya geçen dar kesit
            const bool hole = std::any_of(lo.begin(), lo.end(), [&](const Loop &o) { return &o != &l && std::fabs(o.area) > std::fabs(l.area) && [&] {
                bool in = false;
                for (size_t i = 1; i < o.pts.size(); ++i) {
                    const QPointF a = o.pts[i - 1], b = o.pts[i], q = l.pts[0];
                    if ((a.y() > q.y()) != (b.y() > q.y()) && q.x() < (b.x() - a.x()) * (q.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
                }
                return in;
            }(); });
            put((std::fabs(t.area) < std::fabs(l.area)) == hole ? t : l, nullptr);
        }
        blind += int(std::count(usedHi.begin(), usedHi.end(), false));
        if (out.items.empty()) return fail(QStringLiteral("Modelde boydan boya geçen kontur bulunamadı."));
        // Büyükten küçüğe: dış kontur başta
        std::stable_sort(out.items.begin(), out.items.end(), [](const Polyline2D &a, const Polyline2D &b) { return std::fabs(a.signedArea()) > std::fabs(b.signedArea()); });
        if (notes) {
            if (blind) *notes << QStringLiteral("%1 kontur boydan boya geçmiyor (kör cep, havşa): alınmadı.").arg(blind);
            if (bent) *notes << QStringLiteral("%1 konturun duvarı düz değil, kavisli: tel düz olduğu için ortada en çok %2 mm fark kalır.").arg(bent).arg(bentBy, 0, 'f', 3);
            if (stepped) *notes << QStringLiteral("%1 kademeli konturda boydan boya geçen ölçü alındı.").arg(stepped);
            if (open) *notes << QStringLiteral("Bazı kesit çizgileri kapanmadı; konturları çizimle karşılaştırın.");
        }
    } catch (const Standard_Failure &e) {
        out = Drawing2D();
        return fail(QStringLiteral("Model çevrilemedi: %1").arg(QString::fromLocal8Bit(e.GetMessageString())));
    }
    return true;
}
#else
bool drawingFromCad(const QString &, Drawing2D &, double *, QStringList *, QString *error) {
    if (error) *error = QStringLiteral("Bu derlemede STEP okuma yok.");
    return false;
}
#endif
}  // namespace wire
