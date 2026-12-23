#include "TechDraw.h"
#include "DraftCheck.h"

#include <QDate>
#include <QFile>
#include <QFontMetricsF>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <algorithm>
#include <cmath>
#include <map>

#ifdef FURCAM_HAVE_OCCT
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepGProp.hxx>
#include <BRepLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <Bnd_Box.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <HLRAlgo_Projector.hxx>
#include <HLRBRep_Algo.hxx>
#include <HLRBRep_HLRToShape.hxx>
#include <HLRBRep_PolyAlgo.hxx>
#include <HLRBRep_PolyHLRToShape.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#endif

namespace techdraw {
namespace {
constexpr double kPi = 3.14159265358979323846;
double len(QPointF a) { return std::hypot(a.x(), a.y()); }
QString num(double v, int dec = 2) {
    QString s = QString::number(std::abs(v) < 5e-7 ? 0.0 : v, 'f', dec);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    return s.replace(QLatin1Char('.'), QLatin1Char(','));
}
QPointF polar(QPointF c, double r, double deg) { return c + QPointF(r * std::cos(deg * kPi / 180), r * std::sin(deg * kPi / 180)); }
std::vector<QPointF> outline(const Item &i, double step = 6) {
    if (i.type != Item::Arc) return i.pts;
    std::vector<QPointF> o;
    const int n = std::max(2, int(std::ceil(std::abs(i.sweep) / step)));
    for (int k = 0; k <= n; ++k) o.push_back(polar(i.c, i.r, i.a0 + i.sweep * k / n));
    return o;
}
Item line(Layer l, QPointF a, QPointF b) {
    Item i;
    i.layer = l;
    i.pts = {a, b};
    return i;
}
QFont font(bool bold) {
    QFont f(QStringLiteral("FurCam Sans"));
    f.setPixelSize(100);
    f.setBold(bold);
    return f;
}
// h: büyük harf yüksekliği
double textWidth(const QString &t, double h, bool bold = false) {
    const QFontMetricsF m(font(bold));
    return m.horizontalAdvance(t) * h / std::max(1.0, m.capHeight());
}

#ifdef FURCAM_HAVE_OCCT
struct Cam {
    gp_Dir n, x;   // bakana doğru, kağıdın sağı
    gp_Dir y() const { return n.Crossed(x); }
    QPointF map(const gp_Pnt &p) const { return {p.XYZ().Dot(x.XYZ()), p.XYZ().Dot(y().XYZ())}; }
};
Cam camOf(View v) {
    switch (v) {
    case Front: return {gp_Dir(0, -1, 0), gp_Dir(1, 0, 0)};
    case Top: return {gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)};
    case Left: return {gp_Dir(-1, 0, 0), gp_Dir(0, -1, 0)};
    default: return {gp_Dir(1, -1, 1), gp_Dir(1, 1, 0)};
    }
}

void addEdges(const TopoDS_Shape &s, Layer layer, std::vector<Item> &out) {
    if (s.IsNull()) return;
    BRepLib::BuildCurves3d(s);
    for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
        const double u0 = c.FirstParameter(), u1 = c.LastParameter();
        const auto P = [&](double u) {
            const gp_Pnt p = c.Value(u);
            return QPointF(p.X(), p.Y());
        };
        Item i;
        i.layer = layer;
        if (c.GetType() == GeomAbs_Line) {
            i.pts = {P(u0), P(u1)};
            if (len(i.pts[1] - i.pts[0]) < 1e-4) continue;
        } else if (c.GetType() == GeomAbs_Circle) {
            const gp_Circ k = c.Circle();
            i.type = Item::Arc;
            i.c = {k.Location().X(), k.Location().Y()};
            i.r = k.Radius();
            const bool cw = k.Axis().Direction().Z() < 0;
            const QPointF a = P(cw ? u1 : u0) - i.c;
            i.a0 = std::atan2(a.y(), a.x()) * 180 / kPi;
            i.sweep = (u1 - u0) * 180 / kPi;
            if (i.sweep * i.r < 1e-3) continue;
        } else {
            i.type = Item::Poly;
            GCPnts_QuasiUniformDeflection d(c, 0.01);
            if (d.IsDone() && d.NbPoints() > 1)
                for (int k = 1; k <= d.NbPoints(); ++k) i.pts.push_back({d.Value(k).X(), d.Value(k).Y()});
            else
                for (int k = 0; k <= 24; ++k) i.pts.push_back(P(u0 + (u1 - u0) * k / 24));
            // Yandan görünen daire düz çizgi olur
            const QPointF a = i.pts.front(), u = i.pts.back() - a;
            if (len(u) > 1e-3 && std::all_of(i.pts.begin(), i.pts.end(), [&](QPointF p) { return std::abs((p.x() - a.x()) * u.y() - (p.y() - a.y()) * u.x()) / len(u) < 1e-3; })) {
                i.type = Item::Line;
                i.pts = {a, a + u};
            }
        }
        out.push_back(std::move(i));
    }
}

bool onItem(const Item &i, QPointF p, double tol) {
    if (i.type == Item::Arc) {
        if (std::abs(len(p - i.c) - i.r) > tol) return false;
        double a = std::atan2(p.y() - i.c.y(), p.x() - i.c.x()) * 180 / kPi - i.a0;
        while (a < -1e-3) a += 360;
        while (a >= 360 - 1e-3) a -= 360;
        return a <= i.sweep + 1e-2;
    }
    for (size_t k = 1; k < i.pts.size(); ++k) {
        const QPointF a = i.pts[k - 1], b = i.pts[k] - a;
        const double q = QPointF::dotProduct(b, b), t = q > 0 ? std::clamp(QPointF::dotProduct(p - a, b) / q, 0.0, 1.0) : 0;
        if (len(a + b * t - p) < tol) return true;
    }
    return false;
}

// Çizgilerin birleşimi: üst üste binenler ve başka çizginin altında kalan gizli çizgiler atılır
void tidy(std::vector<Item> &v) {
    std::stable_sort(v.begin(), v.end(), [](const Item &a, const Item &b) { return a.layer == b.layer ? false : (a.layer == Visible) || (b.layer == Hidden && a.layer != Hidden); });
    std::vector<Item> o;
    std::vector<QRectF> box;
    for (Item &i : v) {
        const std::vector<QPointF> p = outline(i, 20);
        QRectF b = QPolygonF(QVector<QPointF>(p.begin(), p.end())).boundingRect().adjusted(-0.01, -0.01, 0.01, 0.01);
        std::vector<size_t> near;
        for (size_t k = 0; k < o.size(); ++k)
            if (box[k].intersects(b)) near.push_back(k);
        bool covered = !near.empty();
        for (int k = 0; k <= 8 && covered; ++k) {
            const double t = 0.02 + 0.96 * k / 8;
            QPointF q;
            if (i.type == Item::Arc) q = polar(i.c, i.r, i.a0 + i.sweep * t);
            else {
                const double f = t * double(i.pts.size() - 1);
                const size_t a = std::min(size_t(f), i.pts.size() - 2);
                q = i.pts[a] + (i.pts[a + 1] - i.pts[a]) * (f - double(a));
            }
            covered = std::any_of(near.begin(), near.end(), [&](size_t n) { return onItem(o[n], q, 2e-3); });
        }
        if (covered) continue;
        o.push_back(std::move(i));
        box.push_back(b);
    }
    v = std::move(o);
}

void hlr(const TopoDS_Shape &s, const Cam &cam, bool hidden, bool smooth, int faces, ViewData &out) {
    const HLRAlgo_Projector pr(gp_Ax2(gp_Pnt(0, 0, 0), cam.n, cam.x));
    if (faces > 1200) {  // çok yüzeyli parça: üçgenlerden (hızlı)
        Bnd_Box b;
        BRepBndLib::Add(s, b);
        BRepMesh_IncrementalMesh(s, std::sqrt(b.SquareExtent()) * 3e-4, Standard_False, 0.2, Standard_True);
        Handle(HLRBRep_PolyAlgo) a = new HLRBRep_PolyAlgo();
        a->Load(s);
        a->Projector(pr);
        a->Update();
        HLRBRep_PolyHLRToShape r;
        r.Update(a);
        addEdges(r.VCompound(), Visible, out.items);
        addEdges(r.OutLineVCompound(), Visible, out.items);
        if (smooth) addEdges(r.Rg1LineVCompound(), Smooth, out.items);
        if (hidden) addEdges(r.HCompound(), Hidden, out.items), addEdges(r.OutLineHCompound(), Hidden, out.items);
    } else {
        Handle(HLRBRep_Algo) a = new HLRBRep_Algo();
        a->Add(s);
        a->Projector(pr);
        a->Update();
        a->Hide();
        HLRBRep_HLRToShape r(a);
        addEdges(r.VCompound(), Visible, out.items);
        addEdges(r.OutLineVCompound(), Visible, out.items);
        if (smooth) addEdges(r.Rg1LineVCompound(), Smooth, out.items);
        if (hidden) addEdges(r.HCompound(), Hidden, out.items), addEdges(r.OutLineHCompound(), Hidden, out.items);
    }
    tidy(out.items);
}

// Görünüşe dik delikler, köşe radyusları ve düz yüzeylerin yerleri
void features(const TopoDS_Shape &s, const Mesh &mesh, const Cam &cam, ViewData &v) {
    struct Cyl { QPointF c; double r, area = 0, lo = 1e300, hi = -1e300; bool concave; QPointF mid; };
    std::vector<Cyl> cyl;
    std::map<long long, double> px, py;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        BRepAdaptor_Surface a(f);
        if (a.GetType() != GeomAbs_Plane && a.GetType() != GeomAbs_Cylinder) continue;
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f, g);
        const double area = std::abs(g.Mass());
        if (a.GetType() == GeomAbs_Plane) {
            const gp_Dir n = a.Plane().Axis().Direction();
            const QPointF p = cam.map(a.Plane().Location());
            if (n.IsParallel(cam.x, 1e-6)) px[std::llround(p.x() * 1e4)] += area;
            else if (n.IsParallel(cam.y(), 1e-6)) py[std::llround(p.y() * 1e4)] += area;
            continue;
        }
        const gp_Cylinder c = a.Cylinder();
        if (!c.Axis().Direction().IsParallel(cam.n, 1e-6)) continue;
        const bool rev = f.Orientation() == TopAbs_REVERSED, concave = rev == bool(c.Direct());
        const QPointF q = cam.map(c.Location());
        Cyl *k = nullptr;
        for (Cyl &x : cyl)
            if (concave && x.concave && len(x.c - q) < 1e-3 && std::abs(x.r - c.Radius()) < 1e-3) k = &x;
        if (!k) cyl.push_back({q, c.Radius(), 0, 1e300, -1e300, concave, {}}), k = &cyl.back();
        k->area += area;
        k->mid = cam.map(a.Value((a.FirstUParameter() + a.LastUParameter()) / 2, (a.FirstVParameter() + a.LastVParameter()) / 2));
        for (TopExp_Explorer e(f, TopAbs_VERTEX); e.More(); e.Next()) {
            const double w = BRep_Tool::Pnt(TopoDS::Vertex(e.Current())).XYZ().Dot(cam.n.XYZ());
            k->lo = std::min(k->lo, w), k->hi = std::max(k->hi, w);
        }
    }
    const auto best = [](const std::map<long long, double> &m) {
        std::vector<std::pair<double, double>> a;
        for (const auto &k : m) a.push_back({k.second, double(k.first) / 1e4});
        std::sort(a.rbegin(), a.rend());
        std::vector<double> o;
        for (size_t i = 0; i < a.size() && i < 7; ++i) o.push_back(a[i].second);
        return o;
    };
    v.xs = best(px);
    v.ys = best(py);
    // Eş eksenli silindirler bir delik
    const draft::Columns col(mesh, {cam.n.X(), cam.n.Y(), cam.n.Z()});
    std::vector<std::vector<Cyl>> holes;
    for (const Cyl &c : cyl) {
        const double full = 2 * kPi * c.r * (c.hi - c.lo);
        if (!c.concave || c.area < full * 0.8) {  // köşe yayı (dörtte bir gibi); boydan küçük parçalar da olabilir
            if (full <= 0 || c.r < 0.2) continue;
            const bool boss = !c.concave && c.area > full * 0.8;
            auto it = std::find_if(v.rounds.begin(), v.rounds.end(), [&](const auto &r) { return r.full == boss && std::abs(r.r - c.r) < 1e-3; });
            const QPointF d = c.mid - c.c;
            if (it == v.rounds.end()) v.rounds.push_back({c.r, 1, c.mid, d / std::max(1e-9, len(d)) * (c.concave ? -1 : 1), boss});
            else ++it->n;
            continue;
        }
        auto it = std::find_if(holes.begin(), holes.end(), [&](const auto &h) { return len(h[0].c - c.c) < 1e-3; });
        if (it == holes.end()) holes.push_back({c});
        else it->push_back(c);
    }
    for (auto &h : holes) {
        Hole o;
        o.at = h[0].c;
        double lo = 1e300, hi = -1e300;
        for (const Cyl &c : h) lo = std::min(lo, c.lo), hi = std::max(hi, c.hi);
        const auto at = [&](double w) {
            const gp_XYZ p = cam.x.XYZ() * o.at.x() + cam.y().XYZ() * o.at.y() + cam.n.XYZ() * w;
            return Vec3{p.X(), p.Y(), p.Z()};
        };
        const bool up = !col.blocked(at((lo + hi) / 2), 1), dn = !col.blocked(at((lo + hi) / 2), -1);
        o.through = up && dn;
        o.back = !up;
        std::sort(h.begin(), h.end(), [](const Cyl &a, const Cyl &b) { return a.r > b.r; });
        for (const Cyl &c : h) v.ends.push_back(o.back ? c.hi : c.lo);
        for (const Cyl &c : h) o.steps.push_back({2 * c.r, o.back ? c.hi - lo : hi - c.lo});
        if (o.through) o.steps.back().second = 0;
        v.holes.push_back(o);
    }
    std::sort(v.holes.begin(), v.holes.end(), [](const Hole &a, const Hole &b) { return std::abs(a.at.x() - b.at.x()) > 1e-3 ? a.at.x() < b.at.x() : a.at.y() < b.at.y(); });
}

QRectF boxOf(const TopoDS_Shape &s, const Cam &cam) {
    gp_Trsf t;
    t.SetTransformation(gp_Ax3(gp_Pnt(0, 0, 0), cam.n, cam.x), gp_Ax3(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)));
    Bnd_Box b;
    b.SetGap(0);
    BRepBndLib::AddOptimal(s.Moved(TopLoc_Location(t.Inverted())), b, Standard_False, Standard_False);
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    return QRectF(QPointF(x0, y0), QPointF(x1, y1));
}
#endif
}  // namespace

QString Hole::text() const {
    QStringList l;
    for (const auto &s : steps) l << QStringLiteral("Ø%1").arg(num(s.first)) + (s.second > 0 ? QStringLiteral(" derinlik %1").arg(num(s.second)) : QStringLiteral(" boydan boya"));
    return l.join(QStringLiteral(" / ")) + (back ? QStringLiteral(" (arkadan)") : QString());
}
QString scaleText(double s) { return s >= 1 ? QStringLiteral("%1:1").arg(num(s)) : QStringLiteral("1:%1").arg(num(1 / s)); }

Views project(const SolidModel &m, const Options &o, double density) {
    Views r;
#ifdef FURCAM_HAVE_OCCT
    const auto *sp = static_cast<const TopoDS_Shape *>(m.occtShape());
    if (!sp) {
        r.error = QStringLiteral("Resmi çizilecek parça yok.");
        return r;
    }
    try {
        const TopoDS_Shape &s = *sp;
        const int faces = int(m.faces().size());
        const bool want[ViewCount] = {o.front, o.top, o.left, o.iso};
        for (int k = 0; k < ViewCount; ++k) {
            if (!want[k]) continue;
            const Cam cam = camOf(View(k));
            hlr(s, cam, o.hidden && k != Iso, true, faces, r.v[k]);
            r.v[k].box = boxOf(s, cam);
            if (k != Iso) features(s, m.mesh(), cam, r.v[k]);
        }
        if (o.section) {
            const View base = o.section == 1 ? Front : o.section == 2 ? Left : Top;
            const Cam cam = camOf(base);
            const gp_Dir ax = o.section == 1 ? gp_Dir(0, 1, 0) : o.section == 2 ? gp_Dir(1, 0, 0) : gp_Dir(0, 0, 1);
            Bnd_Box b;
            BRepBndLib::Add(s, b);
            double x0, y0, z0, x1, y1, z1;
            b.Get(x0, y0, z0, x1, y1, z1);
            gp_Pnt lo(x0 - 5, y0 - 5, z0 - 5), hi(x1 + 5, y1 + 5, z1 + 5);
            // Bakana yakın taraf kaldırılır (üstten bakışta üst, önde ön, solda sol)
            if (o.section == 1) lo.SetY(o.at);
            else if (o.section == 2) lo.SetX(o.at);
            else hi.SetZ(o.at);
            const double a = o.section == 1 ? y0 : o.section == 2 ? x0 : z0, c = o.section == 1 ? y1 : o.section == 2 ? x1 : z1;
            if (o.at <= a + 1e-3 || o.at >= c - 1e-3) throw Standard_Failure("kesit parcanin disinda");
            BRepAlgoAPI_Common half(s, BRepPrimAPI_MakeBox(lo, hi).Shape());
            hlr(half.Shape(), cam, false, true, faces, r.section);
            r.section.box = boxOf(half.Shape(), cam);
            const double big = 2 * std::sqrt(b.SquareExtent()) + 10;
            const gp_Pln pl(ax.X() ? gp_Pnt(o.at, 0, 0) : ax.Y() ? gp_Pnt(0, o.at, 0) : gp_Pnt(0, 0, o.at), ax);
            const gp_Pnt mid((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
            const gp_Pln at(mid.Translated(gp_Vec(ax) * (pl.Location().XYZ() - mid.XYZ()).Dot(ax.XYZ())), ax);
            BRepAlgoAPI_Common cut(s, BRepBuilderAPI_MakeFace(at, -big, big, -big, big).Face());
            for (TopExp_Explorer f(cut.Shape(), TopAbs_FACE); f.More(); f.Next()) {
                Item h;  // halkalar arka arkaya; NaN ile ayrılır
                h.type = Item::Fill;
                h.layer = Hatch;
                for (TopExp_Explorer w(f.Current(), TopAbs_WIRE); w.More(); w.Next()) {
                    for (BRepTools_WireExplorer e(TopoDS::Wire(w.Current())); e.More(); e.Next()) {
                        BRepAdaptor_Curve cv(e.Current());
                        GCPnts_QuasiUniformDeflection d(cv, 0.02);
                        std::vector<QPointF> p;
                        for (int k = 1; k <= d.NbPoints(); ++k) p.push_back(cam.map(d.Value(k)));
                        if (e.Current().Orientation() == TopAbs_REVERSED) std::reverse(p.begin(), p.end());
                        h.pts.insert(h.pts.end(), p.begin(), p.end());
                    }
                    h.pts.push_back({std::nan(""), 0});
                }
                r.section.items.push_back(std::move(h));
            }
        }
        r.kg = m.volume() * density * 1e-6;
        r.ok = true;
    } catch (const Standard_Failure &e) {
        r.error = QString::fromLocal8Bit(e.GetMessageString()).contains(QLatin1String("kesit")) ? QStringLiteral("Kesit yeri parçanın dışında.") : QStringLiteral("Bu parçanın görünüşleri çıkarılamadı.");
    }
#else
    Q_UNUSED(m) Q_UNUSED(o) Q_UNUSED(density)
    r.error = QStringLiteral("Bu derlemede katı model yok.");
#endif
    return r;
}

// ============================================================================================
// Kağıt düzeni
// ============================================================================================
namespace {
constexpr double kText = 2.5, kFirst = 9, kNext = 7;   // ölçü yazısı, ilk ölçünün uzaklığı, ölçüler arası

struct Paper {
    Sheet &s;
    std::vector<QRectF> busy;   // yazıların yeri

    void add(Item i) { s.items.push_back(std::move(i)); }
    QRectF textBox(QPointF p, const QString &t, double h, double angle, int align) const {
        const double w = textWidth(t, h), x = align == 0 ? 0 : align == 1 ? -w / 2 : -w;
        return angle == 0 ? QRectF(p.x() + x, p.y() - h * 0.25, w, h * 1.45) : QRectF(p.x() - h * 1.2, p.y() + x, h * 1.45, w);
    }
    void text(QPointF p, const QString &t, double h, int align = 0, double angle = 0, Layer l = DimL, bool bold = false) {
        Item i;
        i.type = Item::Text;
        i.layer = l;
        i.pts = {p};
        i.text = t;
        i.h = h;
        i.align = align;
        i.angle = angle;
        i.bold = bold;
        busy.push_back(textBox(p, t, h, angle, align));
        add(i);
    }
    void arrow(QPointF tip, QPointF dir) {
        const QPointF u = dir / std::max(1e-9, len(dir)), n(-u.y(), u.x());
        Item i;
        i.type = Item::Fill;
        i.layer = DimL;
        i.pts = {tip, tip - u * 2.6 + n * 0.45, tip - u * 2.6 - n * 0.45};
        add(i);
    }
    // Yatay (vert = false) ya da düşey ölçü: a, b ölçülen noktalar, at ölçü çizgisinin yeri
    void dim(QPointF a, QPointF b, double at, bool vert, const QString &t) {
        const auto P = [&](double along, double across) { return vert ? QPointF(across, along) : QPointF(along, across); };
        double p = vert ? a.y() : a.x(), q = vert ? b.y() : b.x();
        double pa = vert ? a.x() : a.y(), qa = vert ? b.x() : b.y();
        if (p > q) std::swap(p, q), std::swap(pa, qa);
        const auto ext = [&](double along, double from) {
            const double sg = at > from ? 1 : -1;
            add(line(DimL, P(along, from + sg * 0.8), P(along, at + sg * 1.5)));
        };
        ext(p, pa);
        ext(q, qa);
        const double w = textWidth(t, kText);
        const double base = vert ? at - 0.8 : at + 0.8;
        if (q - p >= w + 1) {
            add(line(DimL, P(p, at), P(q, at)));
            const bool in = q - p > 7;
            if (in) arrow(P(p, at), P(-1, 0)), arrow(P(q, at), P(1, 0));
            else arrow(P(p, at), P(1, 0)), arrow(P(q, at), P(-1, 0)), add(line(DimL, P(p - 5, at), P(p, at))), add(line(DimL, P(q, at), P(q + 5, at)));
            text(P((p + q) / 2, base), t, kText, 1, vert ? 90 : 0);
        } else {  // sığmıyor: oklar dıştan, yazı sağda / üstte
            arrow(P(p, at), P(1, 0)), arrow(P(q, at), P(-1, 0));
            add(line(DimL, P(p - 5, at), P(p, at)));
            add(line(DimL, P(p, at), P(q + 4 + w, at)));
            text(P(q + 3.5, base), t, kText, 0, vert ? 90 : 0);
        }
    }
};

// Bir kenardan verilecek ölçüler (parça mm'si, görünüşün sol / alt kenarından), küçükten büyüğe; son toplam ölçü
std::vector<double> stops(const std::vector<double> &faces, const std::vector<double> &holes, double lo, double hi, double minGap, int limit) {
    std::vector<double> o;
    const auto put = [&](double x) {
        if (x < lo + minGap || x > hi - 1e-3) return;
        for (double y : o)
            if (std::abs(x - y) < 1e-3) return;
        if (int(o.size()) < limit) o.push_back(x);
    };
    for (double x : holes) put(x);
    for (double x : faces) put(x);
    std::sort(o.begin(), o.end());
    o.push_back(hi);
    return o;
}

struct Placed {
    const ViewData *v = nullptr;
    QPointF at;             // görünüş kutusunun sol altı, kağıtta
    std::vector<double> sx, sy;   // altta / solda verilen ölçüler
    double left() const { return sy.empty() ? 4 : kFirst + kNext * double(sy.size() - 1) + 6; }
    double below() const { return sx.empty() ? 4 : kFirst + kNext * double(sx.size() - 1) + 4; }
};
}  // namespace

Sheet compose(const Views &views, const Options &o) {
    static const double sizes[][2] = {{297, 210}, {420, 297}, {594, 420}, {841, 594}};
    Sheet s;
    const auto &pz = sizes[std::clamp(o.paper, 0, 3)];
    s.size = QSizeF(pz[0], pz[1]);
    Paper p{s, {}};
    const double W = pz[0], H = pz[1], m = 10;
    const auto rect = [&](double x, double y, double w, double h, Layer l) {
        const QPointF a(x, y), b(x + w, y), c(x + w, y + h), d(x, y + h);
        for (const auto &k : {std::pair{a, b}, {b, c}, {c, d}, {d, a}}) p.add(line(l, k.first, k.second));
    };
    rect(m, m, W - 2 * m, H - 2 * m, Frame);

    // ---- Hangi ölçüler verilecek ----
    Placed f, t, l, sec, iso;
    const auto holesAt = [](const ViewData &v, bool x) {
        std::vector<double> r;
        for (const Hole &h : v.holes) r.push_back(x ? h.at.x() : h.at.y());
        return r;
    };
    const std::vector<double> none;
    const bool table = o.dims && o.top && views.v[Top].holes.size() > 8;   // çok delik: çizelge
    const auto setup = [&](Placed &k, const ViewData &v, bool on, bool sx, bool sy, double scale, bool noHoles = false) {
        k.v = on ? &v : nullptr;
        k.sx.clear(), k.sy.clear();
        if (!on || !o.dims) return;
        const double gap = 0.5 / scale;
        const QRectF &b = v.box;
        if (sx) k.sx = stops(v.xs, noHoles ? none : holesAt(v, true), b.left(), b.right(), gap, 7);
        if (sy) k.sy = stops(v.ys, noHoles ? none : holesAt(v, false), b.top(), b.bottom(), gap, 7);
    };
    const int rows = table ? int(views.v[Top].holes.size()) : 0;
    const double tabW = 86, rowH = 4.6;
    const double titleH = 30, x0 = m + 2, y0 = m + titleH + 3, x1 = W - m - 3, y1 = H - m - 3;
    const int perCol = std::max(1, int((y1 - y0 - 8) / rowH) - 1), cols = table ? (rows + perCol - 1) / perCol : 0;
    const double right = x1 - cols * (tabW + 3);

    // ---- Ölçek ve yerleşim (birinci açı: üst görünüş altta, soldan görünüş sağda) ----
    const auto place = [&](double k) {
        // Bir ölçü bir kez verilir: X ve Y üst görünüşte, Z önde. Öbür görünüşte yalnız kendi deliklerinin yeri
        setup(t, views.v[Top], o.top, true, true, k, table);
        setup(f, views.v[Front], o.front, true, true, k);
        setup(l, views.v[Left], o.left, true, true, k);
        const auto only = [&](std::vector<double> &a, const Placed &q, bool x) {
            if (!q.v) return;
            const std::vector<double> h = holesAt(*q.v, x);
            a.erase(std::remove_if(a.begin(), a.end(), [&](double v) { return std::none_of(h.begin(), h.end(), [&](double y) { return std::abs(v - y) < 1e-3; }); }), a.end());
        };
        if (o.top) only(f.sx, f, true), only(l.sx, l, true);
        if (o.front) only(l.sy, l, false);
        for (Placed *q : {&f, &l}) {
            const auto &e = views.v[Top].ends;
            if (q->sy.empty()) continue;
            q->sy.erase(std::remove_if(q->sy.begin(), q->sy.end() - (q == &f || !o.front ? 1 : 0), [&](double v) { return std::any_of(e.begin(), e.end(), [&](double y) { return std::abs(v - y) < 1e-3; }); }), q->sy.end() - (q == &f || !o.front ? 1 : 0));
        }
        setup(sec, views.section, o.section != 0, false, false, k);
        setup(iso, views.v[Iso], o.iso, false, false, k);
        const auto w = [&](const Placed &q) { return q.v ? q.v->box.width() * k : 0.0; };
        const auto h = [&](const Placed &q) { return q.v ? q.v->box.height() * k : 0.0; };
        const auto L = [&](const Placed &q) { return q.v ? q.left() : 0.0; };
        const auto B = [&](const Placed &q) { return q.v ? q.below() : 0.0; };
        const double air = o.dims ? 12 : 8;   // delik yazıları için
        const double c1l = std::max(L(f), L(t)), c1 = std::max(w(f), w(t));
        const double r1h = std::max({h(f), h(l), h(sec) + (sec.v ? 7 : 0)}), r1b = std::max(B(f), B(l));
        const bool row2 = t.v || (iso.v && (f.v || l.v || sec.v));
        const double ik = iso.v ? std::min(1.0, 0.8) : 0;
        // Perspektif: soldan görünüşün altına, kesit en sağa
        const double r2h = std::max(h(t), 0.0), r2b = B(t);
        double x = x0 + c1l, needH = r1h + (r1h > 0 ? r1b + air : 0) + r2h + r2b + 4;
        const double c2l = L(l), c2 = w(l), c3 = w(sec);
        double needW = c1l + c1 + (c1 > 0 ? air + 4 : 0) + (l.v ? c2l + c2 + air + 4 : 0) + (sec.v ? c3 + 6 + air : 0);
        if (!row2) needH = r1h + r1b + air;
        if (needW > right - x0 || needH > y1 - y0) return false;
        // Boşluk eşit dağıtılır
        const int nc = int(c1 > 0) + int(l.v != nullptr) + int(sec.v != nullptr), nr = int(r1h > 0) + int(row2);
        const double gx = std::min(18.0, (right - x0 - needW) / (nc + 1)), gy = std::min(16.0, (y1 - y0 - needH) / (nr + 1));
        x += gx;
        const double top = y1 - gy - air * 0.6 - r1h;
        const double y2 = top - r1b - air - gy - r2h;
        if (f.v) f.at = {x, top};
        if (t.v) t.at = {x, f.v || l.v || sec.v ? y2 : y1 - gy - air * 0.6 - r2h};
        double xr = x + c1 + (c1 > 0 ? air + 4 + gx : 0);
        const double xIso = xr;
        if (l.v) l.at = {xr + c2l, top}, xr += c2l + c2 + air + 4 + gx;
        if (sec.v) sec.at = {xr + 6, top};
        if (iso.v) {
            // Kalan sağ alt boşluğa sığdırılır, ölçeksiz
            const QRectF b = iso.v->box;
            const double aw = right - xIso - 6, ah = (f.v || l.v || sec.v ? top - r1b - 6 : y1 - 6) - y0 - 6;
            const double kk = std::min({k * ik, aw / b.width(), ah / b.height()});
            iso.sx = {kk};
            iso.at = {xIso + (aw - b.width() * kk) / 2 + 3, y0 + 6 + (ah - b.height() * kk) / 2};
            if (kk * std::max(b.width(), b.height()) < 14) iso.v = nullptr;
        }
        return true;
    };
    static const double std_[] = {10, 5, 2, 1, 0.5, 0.4, 0.2, 0.1, 0.05, 0.02, 0.01};
    s.scale = 0;
    if (o.scale > 0 && place(o.scale)) s.scale = o.scale;
    else if (o.scale > 0) s.notes << QStringLiteral("%1 ölçekte kağıda sığmıyor; sığan en büyük ölçek kullanıldı.").arg(scaleText(o.scale));
    if (s.scale == 0)
        for (double k : std_)
            if (place(k)) {
                s.scale = k;
                break;
            }
    if (s.scale == 0) {
        s.scale = 0.01;
        s.notes << QStringLiteral("Görünüşler kağıda sığmıyor. Daha büyük kağıt seçin ya da görünüş azaltın.");
    }
    const double k = s.scale;

    // ---- Görünüşler ----
    std::vector<QRectF> solid;
    const auto draw = [&](const Placed &q, double kk) {
        if (!q.v) return;
        const QPointF off = q.at - q.v->box.topLeft() * kk;   // QRectF'in üstü burada en küçük y
        const auto M = [&](QPointF a) { return a * kk + off; };
        for (const Item &i : q.v->items) {
            if (i.type == Item::Fill) {  // tarama: 45°, çift / tek kuralı
                std::vector<std::vector<QPointF>> loops(1);
                for (QPointF a : i.pts)
                    if (std::isnan(a.x())) loops.emplace_back();
                    else loops.back().push_back(M(a));
                double lo = 1e300, hi = -1e300;
                for (const auto &g : loops)
                    for (QPointF a : g) lo = std::min(lo, a.y() - a.x()), hi = std::max(hi, a.y() - a.x());
                const double step = 2.6 * std::sqrt(2.0);
                for (double c = std::ceil(lo / step) * step + 0.013; c < hi; c += step) {
                    std::vector<double> x;
                    for (const auto &g : loops)
                        for (size_t n = 0; n < g.size(); ++n) {
                            const QPointF a = g[n], b = g[(n + 1) % g.size()];
                            const double da = a.y() - a.x() - c, db = b.y() - b.x() - c;
                            if ((da > 0) != (db > 0)) x.push_back(a.x() + (b.x() - a.x()) * da / (da - db));
                        }
                    std::sort(x.begin(), x.end());
                    for (size_t n = 0; n + 1 < x.size(); n += 2) p.add(line(Hatch, {x[n], x[n] + c}, {x[n + 1], x[n + 1] + c}));
                }
                continue;
            }
            Item j = i;
            for (QPointF &a : j.pts) a = M(a);
            j.c = M(j.c);
            j.r *= kk;
            p.add(j);
        }
        solid.push_back(QRectF(q.at, QSizeF(q.v->box.width() * kk, q.v->box.height() * kk)));
    };
    draw(f, k), draw(t, k), draw(l, k), draw(sec, k);
    if (iso.v) draw(iso, iso.sx[0]);

    // ---- Kesit çizgisi ve adı ----
    if (sec.v) {
        p.text({sec.at.x() + sec.v->box.width() * k / 2, sec.at.y() + sec.v->box.height() * k + 3}, QStringLiteral("KESİT A-A"), 3.5, 1, 0, DimL, true);
        const Placed &on = o.section == 3 ? f : t;
        if (on.v) {
            const QRectF r(on.at, QSizeF(on.v->box.width() * k, on.v->box.height() * k));
            const bool horiz = o.section != 2;
            const double c = horiz ? r.top() + (o.at - on.v->box.top()) * k : r.left() + (o.at - on.v->box.left()) * k;
            const QPointF a = horiz ? QPointF(r.left() - 3, c) : QPointF(c, r.top() - 3), b = horiz ? QPointF(r.right() + 3, c) : QPointF(c, r.bottom() + 3);
            p.add(line(Center, a, b));
            // Bakış yönü: ön ve soldan kesitte + yöne, üstten kesitte aşağıya
            const QPointF d = o.section == 1 ? QPointF(0, 1) : o.section == 2 ? QPointF(1, 0) : QPointF(0, -1);
            for (int e = 0; e < 2; ++e) {
                const QPointF q = e ? b : a, out = (e ? b - a : a - b) / len(b - a);
                p.add(line(Visible, q, q - out * 3));
                p.add(line(DimL, q - d * 6, q));
                p.arrow(q, d);
                p.text(q - d * 6 + out * 1.6 + QPointF(0, -1.2), QStringLiteral("A"), 3.5, horiz ? (e ? 0 : 2) : 1, 0, DimL, true);
            }
        }
    }

    // ---- Ölçüler ----
    if (o.dims) {
        const auto dims = [&](const Placed &q) {
            if (!q.v) return;
            const QRectF b = q.v->box;
            const auto M = [&](double x, double y) { return q.at + QPointF(x - b.left(), y - b.top()) * k; };
            const auto holeAt = [&](double v, bool x, double &other) {
                for (const Hole &h : q.v->holes)
                    if (std::abs((x ? h.at.x() : h.at.y()) - v) < 1e-3) {
                        other = x ? h.at.y() : h.at.x();
                        return true;
                    }
                return false;
            };
            for (size_t i = 0; i < q.sx.size(); ++i) {
                double y = b.top();
                if (std::abs(q.sx[i] - b.right()) > 1e-3) holeAt(q.sx[i], true, y);
                p.dim(M(b.left(), b.top()), M(q.sx[i], y), q.at.y() - kFirst - kNext * double(i), false, num(q.sx[i] - b.left()));
            }
            for (size_t i = 0; i < q.sy.size(); ++i) {
                double x = b.left();
                if (std::abs(q.sy[i] - b.bottom()) > 1e-3) holeAt(q.sy[i], false, x);
                p.dim(M(b.left(), b.top()), M(x, q.sy[i]), q.at.x() - kFirst - kNext * double(i), true, num(q.sy[i] - b.top()));
            }
        };
        dims(f), dims(t), dims(l);
        // Eksen artıları
        for (const Placed *q : {&f, &t, &l}) {
            if (!q->v) continue;
            for (const Hole &h : q->v->holes) {
                const QPointF c = q->at + (h.at - q->v->box.topLeft()) * k;
                const double r = h.steps[0].first / 2 * k + 1.8;
                p.add(line(Center, c - QPointF(r, 0), c + QPointF(r, 0)));
                p.add(line(Center, c - QPointF(0, r), c + QPointF(0, r)));
            }
        }
        // Oklu yazılar: çizgilerin ve yazıların az olduğu yere
        std::vector<std::vector<QPointF>> lines;
        for (const Item &i : s.items)
            if (i.type != Item::Text && i.type != Item::Fill && i.layer != Hatch && i.layer != Frame) lines.push_back(outline(i, 15));
        const auto hits = [&](const QRectF &r) {
            int n = 0;
            for (const auto &g : lines)
                for (size_t i = 1; i < g.size(); ++i) {
                    const QPointF a = g[i - 1], b = g[i];
                    if (std::max(a.x(), b.x()) < r.left() || std::min(a.x(), b.x()) > r.right() || std::max(a.y(), b.y()) < r.top() || std::min(a.y(), b.y()) > r.bottom()) continue;
                    QRectF q = r;
                    bool in = q.contains(a) || q.contains(b);
                    for (int e = 1; e < 8 && !in; ++e) in = q.contains(a + (b - a) * (e / 8.0));
                    n += in;
                }
            return n;
        };
        const auto callout = [&](QPointF c, double r, const QString &txt, QPointF prefer) {
            const double w = textWidth(txt, kText);
            double best = 1e300;
            QPointF knee;
            int side = 1;
            for (int a = 0; a < 24; ++a)
                for (double d : {7.0, 11.0, 16.0, 22.0, 30.0, 40.0}) {
                    const double g = a * 15 + 7.5;
                    const QPointF u = polar({0, 0}, 1, g), q = c + u * (r + d);
                    const int sg = u.x() >= 0 ? 1 : -1;
                    const QRectF b(sg > 0 ? q.x() + 1 : q.x() - 2 - w, q.y() - 0.4, w + 1, kText * 1.7);
                    if (b.left() < m + 1 || b.right() > right || b.bottom() > H - m - 1 || b.top() < m + titleH + 1) continue;
                    double cost = d * 0.5 + hits(b) * 14 - 3 * QPointF::dotProduct(u, prefer);
                    for (const QRectF &z : p.busy)
                        if (z.intersects(b)) cost += 300;
                        else if (z.adjusted(-0.5, -0.5, 0.5, 0.5).intersects(QRectF(QPointF(std::min(c.x(), q.x()), std::min(c.y(), q.y())), QPointF(std::max(c.x(), q.x()), std::max(c.y(), q.y()))))) cost += 6;
                    if (cost < best) best = cost, knee = q, side = sg;
                }
            if (best > 1e299) return false;
            const QPointF u = (knee - c) / len(knee - c);
            p.add(line(DimL, c + u * r, knee));
            p.add(line(DimL, knee, knee + QPointF(side * (w + 1.5), 0)));
            p.arrow(c + u * r, -u);
            p.text(knee + QPointF(side > 0 ? 1 : -1 - w, 0.8), txt, kText);
            return true;
        };
        const auto mark = [&](const Placed &q, bool tab) {
            if (!q.v) return;
            const QPointF off = q.at - q.v->box.topLeft() * k;
            if (!tab) {
                std::map<QString, std::vector<const Hole *>> g;
                for (const Hole &h : q.v->holes) g[h.text()].push_back(&h);
                int n = 0;
                for (const auto &e : g) {
                    if (++n > 8) {
                        s.notes << QStringLiteral("%1 delik türünün yazısı yer kalmadığı için konmadı.").arg(int(g.size()) - 8);
                        break;
                    }
                    const Hole &h = *e.second.back();
                    const QPointF c = h.at * k + off;
                    const QPointF mid = solid.empty() ? c : QRectF(q.at, QSizeF(q.v->box.width() * k, q.v->box.height() * k)).center();
                    callout(c, h.steps[0].first / 2 * k, (e.second.size() > 1 ? QStringLiteral("%1×").arg(e.second.size()) : QString()) + e.first, len(c - mid) > 1 ? (c - mid) / len(c - mid) : QPointF(0.7, 0.7));
                }
            } else {
                for (size_t i = 0; i < q.v->holes.size(); ++i) {
                    const Hole &h = q.v->holes[i];
                    p.text(h.at * k + off + QPointF(1, 1) * (h.steps[0].first / 2 * k * 0.72 + 0.5), QString::number(i + 1), 2.2);
                }
            }
            int n = 0;
            for (const auto &r : q.v->rounds)
                if (r.r * k > 0.7 && ++n <= 6) {
                    const QPointF c = r.at * k + off;
                    callout(c, 0, (r.n > 1 ? QStringLiteral("%1×").arg(r.n) : QString()) + (r.full ? QStringLiteral("Ø%1").arg(num(2 * r.r)) : QStringLiteral("R%1").arg(num(r.r))), r.dir);
                }
        };
        mark(t, table), mark(f, false), mark(l, false);
        if (table) {
            const auto &h = views.v[Top].holes;
            for (int c = 0; c < cols; ++c) {
                const double tx = right + 3 + c * (tabW + 3), ty = y1;
                const int from = c * perCol, n = std::min(perCol, int(h.size()) - from);
                p.text({tx, ty - 3.6}, QStringLiteral("DELİKLER (parça sıfırına göre)"), 2.5, 0, 0, Frame, true);
                const double top = ty - 6;
                const double cx[] = {0, 9, 26, 43, tabW};
                static const char *hd[] = {"No", "X", "Y", "Delik"};
                for (int r = 0; r <= n; ++r) {
                    const double y = top - rowH * (r + 1);
                    for (int e = 0; e < 4; ++e) {
                        QString tt = QString::fromUtf8(hd[e]);
                        if (r) {
                            const Hole &q = h[size_t(from + r - 1)];
                            tt = e == 0 ? QString::number(from + r) : e == 1 ? num(q.at.x(), 3) : e == 2 ? num(q.at.y(), 3) : q.text().replace(QStringLiteral("boydan boya"), QStringLiteral("boydan")).replace(QStringLiteral("derinlik"), QStringLiteral("der."));
                        }
                        double th = 2.2;
                        if (const double w = textWidth(tt, th); w > cx[e + 1] - cx[e] - 2) th *= (cx[e + 1] - cx[e] - 2) / w;
                        p.text({e == 1 || e == 2 ? tx + cx[e + 1] - 1.2 : tx + cx[e] + 1.2, y + 1.2}, tt, th, e == 1 || e == 2 ? 2 : 0, 0, DimL, r == 0);
                    }
                    p.add(line(DimL, {tx, y}, {tx + tabW, y}));
                }
                p.add(line(DimL, {tx, top}, {tx + tabW, top}));
                for (double x : cx) p.add(line(DimL, {tx + x, top}, {tx + x, top - rowH * (n + 1)}));
            }
        }
    }

    // ---- Antet ----
    {
        const double tw = std::min(190.0, W - 2 * m), tx = W - m - tw, ty = m;
        rect(tx, ty, tw, titleH, Frame);
        const auto cell = [&](double x, double y, double w, const QString &head, const QString &val, double h = 3) {
            p.text({tx + x + 1.5, ty + y + 6.9}, head, 1.7, 0, 0, Smooth);
            double hh = h;
            if (const double tl = textWidth(val, hh, true); tl > w - 3) hh *= (w - 3) / tl;
            p.text({tx + x + 1.5, ty + y + 2}, val, hh, 0, 0, Frame, true);
        };
        for (double y : {10.0, 20.0}) p.add(line(Smooth, {tx, ty + y}, {tx + tw - 38, ty + y}));
        for (double x : {52.0, 100.0}) p.add(line(Smooth, {tx + x, ty}, {tx + x, ty + 20}));
        p.add(line(Smooth, {tx + tw - 38, ty}, {tx + tw - 38, ty + titleH}));
        cell(0, 20, tw - 38, QStringLiteral("PARÇA"), o.part.isEmpty() ? QStringLiteral("-") : o.part, 3.4);
        cell(0, 10, 52, QStringLiteral("MALZEME"), o.material.isEmpty() ? QStringLiteral("-") : o.material);
        cell(52, 10, 48, QStringLiteral("AĞIRLIK"), QStringLiteral("%1 kg").arg(num(views.kg, views.kg < 1 ? 3 : 2)));
        cell(100, 10, tw - 138, QStringLiteral("ÖLÇEK"), scaleText(k));
        cell(0, 0, 52, QStringLiteral("ÇİZEN"), o.drawer.isEmpty() ? QStringLiteral("-") : o.drawer);
        cell(52, 0, 48, QStringLiteral("TARİH"), o.date.isEmpty() ? QDate::currentDate().toString(QStringLiteral("dd.MM.yyyy")) : o.date);
        cell(100, 0, tw - 138, QStringLiteral("NOT"), o.note.isEmpty() ? QStringLiteral("Ölçüler mm") : o.note, 2.4);
        // Birinci açı işareti: kesik koni ve daireleri
        const QPointF c(tx + tw - 27, ty + 17);
        const QPointF q[] = {c + QPointF(-7, -3), c + QPointF(4, -5), c + QPointF(4, 5), c + QPointF(-7, 3)};
        for (int i = 0; i < 4; ++i) p.add(line(Visible, q[i], q[(i + 1) % 4]));
        for (double r : {3.0, 5.0}) {
            Item a;
            a.type = Item::Arc;
            a.c = c + QPointF(13.5, 0);
            a.r = r;
            a.sweep = 360;
            p.add(a);
        }
        p.add(line(Center, c + QPointF(-9, 0), c + QPointF(6, 0)));
        p.add(line(Center, c + QPointF(7.5, 0), c + QPointF(19.5, 0)));
        p.add(line(Center, c + QPointF(13.5, -6), c + QPointF(13.5, 6)));
        static const char *pn[] = {"A4", "A3", "A2", "A1"};
        p.text({tx + tw - 19, ty + 3}, QStringLiteral("%1 · mm · FurCam").arg(QString::fromLatin1(pn[std::clamp(o.paper, 0, 3)])), 2.2, 1, 0, Smooth);
    }
    return s;
}

// ============================================================================================
// Çıktı
// ============================================================================================
void paint(QPainter &p, const Sheet &s) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    static const double width[LayerCount] = {0.45, 0.16, 0.22, 0.16, 0.12, 0.16, 0.5};
    const double H = s.size.height();
    const auto Y = [&](QPointF a) { return QPointF(a.x(), H - a.y()); };
    for (const Item &i : s.items) {
        const QColor ink = i.layer == DimL ? QColor(0x0B, 0x3C, 0x8C) : i.layer == Center ? QColor(0xB0, 0x3A, 0x1E) : i.layer == Hidden || i.layer == Hatch || i.layer == Smooth ? QColor(0x4A, 0x50, 0x58) : QColor(0x10, 0x14, 0x18);
        QPen pen(ink, width[i.layer], Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        if (i.layer == Hidden) pen.setDashPattern({2.2 / width[i.layer], 1.1 / width[i.layer]}), pen.setCapStyle(Qt::FlatCap);
        if (i.layer == Center) pen.setDashPattern({4 / width[i.layer], 0.9 / width[i.layer], 0.7 / width[i.layer], 0.9 / width[i.layer]}), pen.setCapStyle(Qt::FlatCap);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        switch (i.type) {
        case Item::Line: p.drawLine(Y(i.pts[0]), Y(i.pts[1])); break;
        case Item::Arc: {
            const QRectF r(i.c.x() - i.r, H - i.c.y() - i.r, 2 * i.r, 2 * i.r);
            if (i.sweep >= 360 - 1e-6) p.drawEllipse(r);
            else {
                QPainterPath path;
                path.arcMoveTo(r, i.a0);
                path.arcTo(r, i.a0, i.sweep);
                p.drawPath(path);
            }
            break;
        }
        case Item::Poly:
        case Item::Fill: {
            QPolygonF g;
            for (QPointF a : i.pts) g << Y(a);
            if (i.type == Item::Fill) {
                p.setPen(Qt::NoPen);
                p.setBrush(ink);
                p.drawPolygon(g);
            } else p.drawPolyline(g);
            break;
        }
        case Item::Text: {
            const QFont f = font(i.bold);
            const QFontMetricsF m(f);
            const double k = i.h / std::max(1.0, m.capHeight()), w = m.horizontalAdvance(i.text);
            p.save();
            p.translate(Y(i.pts[0]));
            p.rotate(-i.angle);
            p.scale(k, k);
            p.setFont(f);
            p.setPen(ink);
            p.drawText(QPointF(i.align == 0 ? 0 : i.align == 1 ? -w / 2 : -w, 0), i.text);
            p.restore();
            break;
        }
        }
    }
    p.restore();
}

bool writePdf(const Sheet &s, const QString &path, const QString &title) {
    QPdfWriter w(path);
    w.setTitle(title);
    w.setCreator(QStringLiteral("FurCam"));
    w.setResolution(1200);
    w.setPageSize(QPageSize(s.size, QPageSize::Millimeter, QString(), QPageSize::ExactMatch));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    QPainter p;
    if (!p.begin(&w)) return false;
    p.scale(w.width() / s.size.width(), w.height() / s.size.height());
    paint(p, s);
    return p.end();
}

bool writeDxf(const Sheet &s, const QString &path) {
    static const char *names[LayerCount] = {"GORUNEN", "INCE", "GIZLI", "EKSEN", "TARAMA", "OLCU", "CERCEVE"};
    static const int colors[LayerCount] = {7, 8, 8, 1, 8, 5, 7};
    const double k = 1 / s.scale;   // parça 1:1
    QByteArray o;
    const auto g = [&](int c, const QByteArray &v) { o += QByteArray::number(c) + "\r\n" + v + "\r\n"; };
    const auto d = [&](int c, double v) { g(c, QByteArray::number(v, 'f', 6)); };
    const auto pt = [&](int c, QPointF a) { d(c, a.x() * k), d(c + 10, a.y() * k); };
    // Windows Türkçe (1254) kod sayfası; çap ve derece işareti DXF kısaltmasıyla
    const auto tx = [](const QString &t) {
        QByteArray b;
        for (const QChar ch : t) {
            const ushort u = ch.unicode();
            if (u == 0xD8) b += "%%c";
            else if (u == 0xB0) b += "%%d";
            else if (u == 0x11E) b += char(0xD0);
            else if (u == 0x11F) b += char(0xF0);
            else if (u == 0x130) b += char(0xDD);
            else if (u == 0x131) b += char(0xFD);
            else if (u == 0x15E) b += char(0xDE);
            else if (u == 0x15F) b += char(0xFE);
            else b += u < 256 ? char(u) : '?';
        }
        return b;
    };
    g(0, "SECTION"), g(2, "HEADER");
    g(9, "$ACADVER"), g(1, "AC1009");
    g(9, "$DWGCODEPAGE"), g(3, "ANSI_1254");
    g(9, "$INSUNITS"), g(70, "4");
    g(9, "$LTSCALE"), d(40, k);
    g(0, "ENDSEC");
    g(0, "SECTION"), g(2, "TABLES");
    g(0, "TABLE"), g(2, "LTYPE"), g(70, "3");
    g(0, "LTYPE"), g(2, "CONTINUOUS"), g(70, "0"), g(3, ""), g(72, "65"), g(73, "0"), d(40, 0);
    g(0, "LTYPE"), g(2, "DASHED"), g(70, "0"), g(3, "- - -"), g(72, "65"), g(73, "2"), d(40, 3.3), d(49, 2.2), d(49, -1.1);
    g(0, "LTYPE"), g(2, "CENTER"), g(70, "0"), g(3, "- . -"), g(72, "65"), g(73, "4"), d(40, 6.5), d(49, 4), d(49, -0.9), d(49, 0.7), d(49, -0.9);
    g(0, "ENDTAB");
    g(0, "TABLE"), g(2, "LAYER"), g(70, QByteArray::number(int(LayerCount)));
    for (int l = 0; l < LayerCount; ++l) g(0, "LAYER"), g(2, names[l]), g(70, "0"), g(62, QByteArray::number(colors[l])), g(6, l == Hidden ? "DASHED" : l == Center ? "CENTER" : "CONTINUOUS");
    g(0, "ENDTAB"), g(0, "ENDSEC");
    g(0, "SECTION"), g(2, "ENTITIES");
    for (const Item &i : s.items) {
        const QByteArray l = names[i.layer];
        switch (i.type) {
        case Item::Line: g(0, "LINE"), g(8, l), pt(10, i.pts[0]), pt(11, i.pts[1]); break;
        case Item::Arc:
            if (i.sweep >= 360 - 1e-6) g(0, "CIRCLE"), g(8, l), pt(10, i.c), d(40, i.r * k);
            else {
                const auto n = [](double a) { a = std::fmod(a, 360); return a < 0 ? a + 360 : a; };
                g(0, "ARC"), g(8, l), pt(10, i.c), d(40, i.r * k), d(50, n(i.a0)), d(51, n(i.a0 + i.sweep));
            }
            break;
        case Item::Poly:
            g(0, "POLYLINE"), g(8, l), g(66, "1"), g(70, "0"), d(10, 0), d(20, 0), d(30, 0);
            for (QPointF a : i.pts) g(0, "VERTEX"), g(8, l), pt(10, a);
            g(0, "SEQEND"), g(8, l);
            break;
        case Item::Fill:
            if (i.pts.size() != 3) break;
            g(0, "SOLID"), g(8, l), pt(10, i.pts[0]), pt(11, i.pts[1]), pt(12, i.pts[2]), pt(13, i.pts[2]);
            break;
        case Item::Text:
            g(0, "TEXT"), g(8, l), pt(10, i.pts[0]), d(40, i.h * k), g(1, tx(i.text)), d(50, i.angle);
            if (i.align) g(72, QByteArray::number(i.align)), pt(11, i.pts[0]);
            break;
        }
    }
    g(0, "ENDSEC"), g(0, "EOF");
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(o) == o.size();
}
}  // namespace techdraw
