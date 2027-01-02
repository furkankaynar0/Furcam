#include "CadImport.h"
#include "CadShape.h"
#include "Features.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#ifdef FURCAM_HAVE_OCCT
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Pln.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepTopAdaptor_FClass2d.hxx>
#include <Geom_Surface.hxx>
#include <gp_Vec.hxx>
#include <BRepBndLib.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Circ.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Iterator.hxx>
#include <mutex>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <IGESControl_Reader.hxx>
#include <Interface_Static.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <gp_Ax2.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <XSControl_Reader.hxx>
#include <algorithm>
#include <cmath>
#include <memory>
#include <atomic>
#include <cstdint>
#include <set>
#include <tuple>
#endif

namespace cadimport {

bool isCadFile(const QString &path) {
    const QString s = QFileInfo(path).suffix().toLower();
    return s == QLatin1String("step") || s == QLatin1String("stp") || s == QLatin1String("igs") || s == QLatin1String("iges");
}

static bool writeBytes(const QByteArray &data, const QString &path, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) {
        if (error) *error = QStringLiteral("Dosya yazılamadı: %1").arg(path);
        return false;
    }
    return true;
}

#ifdef FURCAM_HAVE_OCCT
// OCCT dosya adını UTF-8 bekler (Windows'ta içeride geniş karaktere çevirir). QFile::encodeName ise
// Windows'ta ANSI (cp1254) verir: "Parça1.step" gibi Türkçe harfli yollar açılamıyordu.
static QByteArray occtPath(const QString &path) {
    return QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toUtf8();
}

static bool isAscii(const QString &s) {
    for (QChar c : s)
        if (c.unicode() > 127) return false;
    return true;
}
}  // namespace cadimport

// Gerçek yüzeyler: her B-rep yüzü için Geom_Surface + konum. Geom_Surface değerlendirmesi const ve
// iş parçacığı güvenlidir (önbellek adaptörde, burada kullanılmıyor).
class SurfaceModel {
public:
    struct Face {
        Handle(Geom_Surface) s;
        gp_Trsf loc;
        TopoDS_Face face;  // kırpma sınırı denetimi için
        bool rev = false;  // yüz ters yönlü: normal çevrilir
    };
    std::vector<Face> faces;
    // Sık üçgen ağı (Mesh::fineSurface): ilk istendiğinde kurulur, model konumunda
    mutable std::once_flag fineOnce;
    mutable std::vector<std::vector<Triangle>> fine;  // yüz başına
    // Kırpma sınırı sınıflandırıcıları: yüz başına bir kez kurulur (her değme noktasında BRepClass_FaceClassifier
    // kurmak yüzün sınırlarını her seferinde yeniden hesaplıyordu; Z-sabit / yüzey formunda sürenin çoğu buydu).
    // BRepTopAdaptor_FClass2d aynı anda birden çok iş parçacığından sorgulanamaz: her iş parçacığının kendi kopyası var.
    const uint64_t gen = nextGen();
    BRepTopAdaptor_FClass2d &classifier(size_t i) const {
        thread_local uint64_t tlGen = 0;
        thread_local std::vector<std::unique_ptr<BRepTopAdaptor_FClass2d>> tl;
        if (tlGen != gen) {
            tl.clear();
            tlGen = gen;
        }
        if (tl.size() < faces.size()) tl.resize(faces.size());
        if (!tl[i]) tl[i] = std::make_unique<BRepTopAdaptor_FClass2d>(faces[i].face, 1e-7);
        return *tl[i];
    }
    static uint64_t nextGen() {
        static std::atomic<uint64_t> g{0};
        return ++g;
    }
};

// Newton: S(u,v).xy = (x,y) çözülür; başlangıç üçgenin (u,v) değerlerinden barisentrik ara değer.
bool Mesh::surfaceZ(const Triangle &t, double x, double y, double &z) const {
    if (!surface || t.face < 0 || t.face >= static_cast<int>(surface->faces.size())) return false;
    const SurfaceModel::Face &f = surface->faces[static_cast<size_t>(t.face)];
    const QVector3D &a = t.v[0], &b = t.v[1], &c = t.v[2];
    const double det = (b.y() - c.y()) * (a.x() - c.x()) + (c.x() - b.x()) * (a.y() - c.y());
    if (std::abs(det) < 1e-14) return false;
    const double l1 = ((b.y() - c.y()) * (x - c.x()) + (c.x() - b.x()) * (y - c.y())) / det;
    const double l2 = ((c.y() - a.y()) * (x - c.x()) + (a.x() - c.x()) * (y - c.y())) / det;
    const double l3 = 1.0 - l1 - l2;
    double u = l1 * t.uv[0] + l2 * t.uv[2] + l3 * t.uv[4];
    double v = l1 * t.uv[1] + l2 * t.uv[3] + l3 * t.uv[5];
    const double umin = std::min({t.uv[0], t.uv[2], t.uv[4]}), umax = std::max({t.uv[0], t.uv[2], t.uv[4]});
    const double vmin = std::min({t.uv[1], t.uv[3], t.uv[5]}), vmax = std::max({t.uv[1], t.uv[3], t.uv[5]});
    const double du = std::max(umax - umin, 1e-9), dv = std::max(vmax - vmin, 1e-9);
    const double zTri = l1 * a.z() + l2 * b.z() + l3 * c.z();
    // Toplam dönüşüm: mesh konumu (QMatrix4x4) * yüz konumu (gp_Trsf)
    const QMatrix4x4 &M = surfaceXf;
    auto worldD = [&](const gp_Vec &d) {
        gp_Vec q = d.Transformed(f.loc);
        return M.mapVector(QVector3D(float(q.X()), float(q.Y()), float(q.Z())));
    };
    for (int it = 0; it < 12; ++it) {
        gp_Pnt P;
        gp_Vec Du, Dv;
        try {
            f.s->D1(u, v, P, Du, Dv);
        } catch (...) {
            return false;
        }
        // Tam çift duyarlıkla dünya noktası
        const gp_Pnt Pl = P.Transformed(f.loc);
        const double px = M(0, 0) * Pl.X() + M(0, 1) * Pl.Y() + M(0, 2) * Pl.Z() + M(0, 3);
        const double py = M(1, 0) * Pl.X() + M(1, 1) * Pl.Y() + M(1, 2) * Pl.Z() + M(1, 3);
        const double pz = M(2, 0) * Pl.X() + M(2, 1) * Pl.Y() + M(2, 2) * Pl.Z() + M(2, 3);
        const double rx = x - px, ry = y - py;
        if (rx * rx + ry * ry < 1e-12) {
            // Üçgen bölgesinin dışına kaçmışsa başka bir yüz parçasına (veya kırpılmış alana) düşmüş olabilir
            if (u < umin - du || u > umax + du || v < vmin - dv || v > vmax + dv) return false;
            if (std::abs(pz - zTri) > 0.5) return false;
            z = pz;
            return true;
        }
        const QVector3D a1 = worldD(Du), b1 = worldD(Dv);
        const double J = double(a1.x()) * b1.y() - double(a1.y()) * b1.x();
        if (std::abs(J) < 1e-12) return false;  // dik yüzey: XY'den çözülemez
        u += (rx * b1.y() - ry * b1.x()) / J;
        v += (a1.x() * ry - a1.y() * rx) / J;
    }
    return false;
}

// Yüzey noktası ve birim normali, dünya koordinatında (çift duyarlık)
static bool evalWorld(const SurfaceModel::Face &f, const QMatrix4x4 &M, double u, double v, gp_Pnt &P, gp_Dir &N) {
    gp_Pnt p;
    gp_Vec du, dv;
    try {
        f.s->D1(u, v, p, du, dv);
    } catch (...) {
        return false;
    }
    gp_Vec n = du.Crossed(dv);
    if (n.Magnitude() < 1e-14) return false;
    if (f.rev) n.Reverse();
    p.Transform(f.loc);
    n.Transform(f.loc);
    auto mp = [&](double x, double y, double z, bool pt, double &ox, double &oy, double &oz) {
        ox = M(0, 0) * x + M(0, 1) * y + M(0, 2) * z + (pt ? M(0, 3) : 0.0);
        oy = M(1, 0) * x + M(1, 1) * y + M(1, 2) * z + (pt ? M(1, 3) : 0.0);
        oz = M(2, 0) * x + M(2, 1) * y + M(2, 2) * z + (pt ? M(2, 3) : 0.0);
    };
    double a, b, c;
    mp(p.X(), p.Y(), p.Z(), true, a, b, c);
    P.SetCoord(a, b, c);
    mp(n.X(), n.Y(), n.Z(), false, a, b, c);
    const double len = std::sqrt(a * a + b * b + c * c);
    if (len < 1e-14) return false;
    N.SetCoord(a / len, b / len, c / len);
    return true;
}

// Takım ekseninin geçtiği XY: S + rc·n + f·n_yatay/|n_yatay| (torus / küre değme koşulu)
static bool axisAt(const SurfaceModel::Face &fc, const QMatrix4x4 &M, double u, double v, double rc, double f, double &ax, double &ay,
                   double &tip) {
    gp_Pnt P;
    gp_Dir N;
    if (!evalWorld(fc, M, u, v, P, N)) return false;
    if (N.Z() < -1e-9) return false;  // aşağı bakan yüz: üstten değilemez
    ax = P.X() + rc * N.X();
    ay = P.Y() + rc * N.Y();
    if (f > 1e-9) {
        const double h = std::hypot(N.X(), N.Y());
        if (h < 1e-9) return false;  // düz bölgede değme: ızgara örneği zaten tam
        ax += f * N.X() / h;
        ay += f * N.Y() / h;
    }
    tip = P.Z() + rc * N.Z() - rc;
    return true;
}

bool Mesh::surfaceContact(const Triangle &t, double x, double y, double rc, double f, double &tipZ, double floor) const {
    if (!surface || t.face < 0 || t.face >= static_cast<int>(surface->faces.size())) return false;
    const SurfaceModel::Face &fc = surface->faces[static_cast<size_t>(t.face)];
    double u = (t.uv[0] + t.uv[2] + t.uv[4]) / 3.0, v = (t.uv[1] + t.uv[3] + t.uv[5]) / 3.0;
    const double span = std::max({double(std::abs(t.uv[0] - t.uv[2])), double(std::abs(t.uv[0] - t.uv[4])), double(std::abs(t.uv[1] - t.uv[3])),
                                  double(std::abs(t.uv[1] - t.uv[5])), 1e-6});
    const double hstep = span * 1e-4;
    for (int it = 0; it < 25; ++it) {
        double ax, ay, tip;
        if (!axisAt(fc, surfaceXf, u, v, rc, f, ax, ay, tip)) return false;
        const double rx = x - ax, ry = y - ay;
        if (rx * rx + ry * ry < 1e-14) {
            if (tip <= floor) return false;  // sonucu değiştirmez: pahalı sınır denetimine gerek yok
            // Değme noktası yüzün gerçek (kırpılmış) alanında mı? Üçgenin kendi (u,v) üçgeni içindeyse kesin içeride.
            {
                const double x0 = t.uv[0], y0 = t.uv[1], x1 = t.uv[2], y1 = t.uv[3], x2 = t.uv[4], y2 = t.uv[5];
                const double dd = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2);
                if (std::abs(dd) > 1e-20) {
                    const double b0 = ((y1 - y2) * (u - x2) + (x2 - x1) * (v - y2)) / dd;
                    const double b1 = ((y2 - y0) * (u - x2) + (x0 - x2) * (v - y2)) / dd;
                    if (b0 >= -1e-9 && b1 >= -1e-9 && 1 - b0 - b1 >= -1e-9) {
                        tipZ = tip;
                        return true;
                    }
                }
            }
            try {
                const TopAbs_State st = surface->classifier(static_cast<size_t>(t.face)).Perform(gp_Pnt2d(u, v));
                if (st != TopAbs_IN && st != TopAbs_ON) return false;
            } catch (...) {
                return false;
            }
            tipZ = tip;
            return true;
        }
        double axu, ayu, axv, ayv, d;
        if (!axisAt(fc, surfaceXf, u + hstep, v, rc, f, axu, ayu, d) || !axisAt(fc, surfaceXf, u, v + hstep, rc, f, axv, ayv, d)) return false;
        const double j11 = (axu - ax) / hstep, j21 = (ayu - ay) / hstep, j12 = (axv - ax) / hstep, j22 = (ayv - ay) / hstep;
        const double J = j11 * j22 - j12 * j21;
        if (std::abs(J) < 1e-14) return false;
        double su = (rx * j22 - ry * j12) / J, sv = (j11 * ry - j21 * rx) / J;
        // Adımı sınırla: üçgen boyunun birkaç katından fazla sıçramasın
        const double lim = span * 4;
        const double sl = std::hypot(su, sv);
        if (sl > lim) {
            su *= lim / sl;
            sv *= lim / sl;
        }
        u += su;
        v += sv;
    }
    return false;
}

// B-rep yüzünün üçgenleri (yüzün kendi yönünde, model konumunda)
static void faceTriangles(const TopoDS_Face &face, int faceId, std::vector<Triangle> &out) {
    TopLoc_Location loc;
    const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
    if (tri.IsNull()) return;
    const gp_Trsf tr = loc.Transformation();
    const bool rev = face.Orientation() == TopAbs_REVERSED, uv = tri->HasUVNodes();
    for (int i = 1; i <= tri->NbTriangles(); ++i) {
        int a, b, c;
        tri->Triangle(i).Get(a, b, c);
        if (rev) std::swap(b, c);
        Triangle t;
        const int idx[3] = {a, b, c};
        for (int k = 0; k < 3; ++k) {
            gp_Pnt p = tri->Node(idx[k]);
            p.Transform(tr);
            t.v[k] = QVector3D(float(p.X()), float(p.Y()), float(p.Z()));
            if (faceId >= 0 && uv) {
                const gp_Pnt2d q = tri->UVNode(idx[k]);
                t.uv[2 * k] = float(q.X());
                t.uv[2 * k + 1] = float(q.Y());
            }
        }
        t.face = uv ? faceId : -1;
        const QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        if (n.lengthSquared() <= 0) continue;  // dejenere
        t.normal = n.normalized();
        out.push_back(t);
    }
}

std::shared_ptr<const Mesh> Mesh::fineSurface() const {
    if (!surface) return nullptr;
    const SurfaceModel &sm = *surface;
    std::call_once(sm.fineOnce, [&] {
        try {
            // Kopya üzerinde: ekrandaki ağ ve öbür işlemler değişmez. Yüzler ortak kenarlarıyla birlikte bölünür (çatlak olmaz)
            TopoDS_Compound all;
            BRep_Builder bb;
            bb.MakeCompound(all);
            for (const SurfaceModel::Face &f : sm.faces) bb.Add(all, f.face);
            const TopoDS_Shape copy = BRepBuilderAPI_Copy(all, Standard_True, Standard_False).Shape();
            BRepMesh_IncrementalMesh mesher(copy, 0.001, Standard_False, 0.15, Standard_True);
            std::vector<std::vector<Triangle>> fine;
            for (TopoDS_Iterator it(copy); it.More(); it.Next()) {
                fine.emplace_back();
                faceTriangles(TopoDS::Face(it.Value()), int(fine.size()) - 1, fine.back());
            }
            if (fine.size() == sm.faces.size()) sm.fine = std::move(fine);
        } catch (const Standard_Failure &) {
        }
    });
    if (sm.fine.empty()) return nullptr;
    // Yalnız bu ağda bulunan yüzler (seçili yüzey alt kümesi olabilir); alanı tutmayan yüz eski üçgenleriyle kalır
    auto area = [](const Triangle &t) { return double(QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length()) / 2; };
    std::vector<double> have(sm.faces.size(), 0.0);
    for (const Triangle &t : triangles)
        if (t.face >= 0 && size_t(t.face) < have.size()) have[size_t(t.face)] += area(t);
    std::vector<char> use(have.size(), 0);
    auto out = std::make_shared<Mesh>();
    out->name = name;
    out->surface = surface;
    out->surfaceXf = surfaceXf;
    out->exactContact = exactContact;
    for (size_t f = 0; f < have.size(); ++f) {
        if (have[f] <= 0) continue;
        double a = 0;
        for (const Triangle &t : sm.fine[f]) a += area(t);
        if (std::abs(a - have[f]) > 0.02 * have[f] + 0.01) continue;
        use[f] = 1;
        for (Triangle t : sm.fine[f]) {
            for (QVector3D &v : t.v) v = surfaceXf.map(v);
            t.normal = surfaceXf.mapVector(t.normal).normalized();
            out->triangles.push_back(t);
        }
    }
    for (const Triangle &t : triangles)
        if (t.face < 0 || size_t(t.face) >= use.size() || !use[size_t(t.face)]) out->triangles.push_back(t);
    return out;
}

void refineFeaturesFromSurface(const Mesh &mesh, std::vector<Feature> &features) {
    if (!mesh.surface) return;
    const QMatrix4x4 &M = mesh.surfaceXf;
    auto mapP = [&](const gp_Pnt &p) { return M.map(QVector3D(float(p.X()), float(p.Y()), float(p.Z()))); };
    auto mapD = [&](const gp_Dir &d) { return M.mapVector(QVector3D(float(d.X()), float(d.Y()), float(d.Z()))).normalized(); };
    struct Cyl {
        QPointF c;
        double r, z0, z1;
    };
    std::vector<Cyl> cyls;
    std::vector<double> planesZ;
    for (const SurfaceModel::Face &f : mesh.surface->faces) {
        try {
            BRepAdaptor_Surface a(f.face);
            Bnd_Box box;
            BRepBndLib::Add(f.face, box);
            if (box.IsVoid()) continue;
            double x0, y0, z0, x1, y1, z1;
            box.Get(x0, y0, z0, x1, y1, z1);
            double zlo = 1e30, zhi = -1e30;
            for (int k = 0; k < 8; ++k) {
                const float z = mapP(gp_Pnt((k & 1) ? x1 : x0, (k & 2) ? y1 : y0, (k & 4) ? z1 : z0)).z();
                zlo = std::min<double>(zlo, z);
                zhi = std::max<double>(zhi, z);
            }
            if (a.GetType() == GeomAbs_Cylinder) {
                const gp_Cylinder cy = a.Cylinder();
                if (std::abs(mapD(cy.Axis().Direction()).z()) < 0.9999f) continue;
                const QVector3D c = mapP(cy.Location());
                cyls.push_back({QPointF(c.x(), c.y()), cy.Radius(), zlo, zhi});
            } else if (a.GetType() == GeomAbs_Plane) {
                const gp_Pln pl = a.Plane();
                if (std::abs(mapD(pl.Axis().Direction()).z()) < 0.9999f) continue;
                planesZ.push_back(mapP(pl.Location()).z());
            }
        } catch (const Standard_Failure &) {
        }
    }
    auto snapZ = [&](double z) {
        double best = z, bd = 0.05;
        for (double pz : planesZ)
            if (std::abs(pz - z) < bd) {
                bd = std::abs(pz - z);
                best = pz;
            }
        return best;
    };
    for (Feature &ft : features) {
        if (ft.type == Feature::Hole || (ft.diameter > 0 && ft.type != Feature::Flat)) {
            const Cyl *best = nullptr;
            double bd = 1e30;
            for (const Cyl &c : cyls) {
                const double d = std::hypot(c.c.x() - ft.center.x(), c.c.y() - ft.center.y());
                if (d > std::max(0.5, ft.diameter * 0.1) || std::abs(2 * c.r - ft.diameter) > std::max(0.3, ft.diameter * 0.05)) continue;
                if (c.z1 < ft.bottomZ - 0.5 || c.z0 > ft.topZ + 0.5) continue;
                if (d < bd) {
                    bd = d;
                    best = &c;
                }
            }
            if (best) {
                ft.center = best->c;
                ft.diameter = 2 * best->r;
                const int n = std::max<int>(64, static_cast<int>(ft.boundary.size()));
                ft.boundary.clear();
                for (int k = 0; k < n; ++k) {
                    const double a = 2 * M_PI * k / n;
                    ft.boundary.push_back(QPointF(best->c.x() + best->r * std::cos(a), best->c.y() + best->r * std::sin(a)));
                }
                ft.area = M_PI * best->r * best->r;
            }
        }
        if (ft.coneAngle > 0 || (ft.innerDiameter > 0 && ft.type == Feature::Hole))  // havşa altındaki delik
            for (const Cyl &c : cyls)
                if (std::hypot(c.c.x() - ft.center.x(), c.c.y() - ft.center.y()) < 0.05 && std::abs(2 * c.r - ft.innerDiameter) < std::max(0.1, ft.innerDiameter * 0.03)) ft.innerDiameter = 2 * c.r;
        ft.topZ = snapZ(ft.topZ);
        ft.bottomZ = ft.type == Feature::Flat ? ft.topZ : snapZ(ft.bottomZ);
    }
}

std::vector<Feature> verticalBores(const Mesh &mesh) {
    std::vector<Feature> out;
    if (!mesh.surface) return out;
    const QMatrix4x4 &M = mesh.surfaceXf;
    struct Bore { QPointF c; double r, z0, z1, sweep; };
    std::vector<Bore> bores;
    for (const SurfaceModel::Face &f : mesh.surface->faces) {
        try {
            BRepAdaptor_Surface a(f.face);
            if (a.GetType() != GeomAbs_Cylinder) continue;
            const gp_Cylinder cy = a.Cylinder();
            const gp_Dir ad = cy.Axis().Direction();
            const QVector3D d = M.mapVector(QVector3D(float(ad.X()), float(ad.Y()), float(ad.Z()))).normalized();
            if (std::abs(d.z()) < 0.9999f) continue;
            // İç yüzey: malzeme eksenden dışarıda
            const bool inner = (f.face.Orientation() == TopAbs_REVERSED) == cy.Direct();
            if (!inner) continue;
            double lo = 1e30, hi = -1e30;
            for (double v : {a.FirstVParameter(), a.LastVParameter()})
                for (int k = 0; k <= 8; ++k) {
                    const gp_Pnt p = a.Value(a.FirstUParameter() + (a.LastUParameter() - a.FirstUParameter()) * k / 8, v);
                    const double z = M.map(QVector3D(float(p.X()), float(p.Y()), float(p.Z()))).z();
                    lo = std::min(lo, z);
                    hi = std::max(hi, z);
                }
            const gp_Pnt l = cy.Location();
            const QVector3D c = M.map(QVector3D(float(l.X()), float(l.Y()), float(l.Z())));
            const Bore b{QPointF(c.x(), c.y()), cy.Radius(), lo, hi, std::abs(a.LastUParameter() - a.FirstUParameter())};
            auto same = std::find_if(bores.begin(), bores.end(), [&](const Bore &o) {
                return std::hypot(o.c.x() - b.c.x(), o.c.y() - b.c.y()) < 0.02 && std::abs(o.r - b.r) < 0.005 && b.z0 < o.z1 + 0.05 && b.z1 > o.z0 - 0.05;
            });
            if (same == bores.end()) { bores.push_back(b); continue; }
            same->z0 = std::min(same->z0, b.z0);
            same->z1 = std::max(same->z1, b.z1);
            same->sweep += b.sweep;
        } catch (const Standard_Failure &) {
        }
    }
    for (const Bore &b : bores) {
        if (b.sweep < 5.5 || b.r > 30) continue;  // köşe yuvarlaması değil, tam tur
        if (std::any_of(bores.begin(), bores.end(), [&](const Bore &o) {  // borunun karşı duvarı: öbür yüzden delinir
                return &o != &b && o.z0 > b.z1 && std::abs(o.r - b.r) < 0.005 && std::hypot(o.c.x() - b.c.x(), o.c.y() - b.c.y()) < 0.02;
            }))
            continue;
        double top = -1e30, floor = -1e30;  // eksendeki en üst malzeme ve deliğin dibindeki yüzey
        for (const Triangle &t : mesh.triangles) {
            const double x = b.c.x(), y = b.c.y();
            const auto cr = [&](int i, int j) { return (t.v[j].x() - t.v[i].x()) * (y - t.v[i].y()) - (t.v[j].y() - t.v[i].y()) * (x - t.v[i].x()); };
            const double w0 = cr(1, 2), w1 = cr(2, 0), w2 = cr(0, 1), s = w0 + w1 + w2;
            if (std::abs(s) < 1e-9 || !((w0 >= 0 && w1 >= 0 && w2 >= 0) || (w0 <= 0 && w1 <= 0 && w2 <= 0))) continue;
            const double z = (w0 * t.v[0].z() + w1 * t.v[1].z() + w2 * t.v[2].z()) / s;
            top = std::max(top, z);
            if (z < b.z1 - 0.05) floor = std::max(floor, z);
        }
        if (top > b.z1 - 0.05) continue;  // ağzı kapalı
        Feature f;
        f.type = Feature::Hole;
        f.center = b.c;
        f.diameter = 2 * b.r;
        f.topZ = b.z1;
        f.bottomZ = b.z0;
        f.through = floor < b.z0 - b.r * 1.5;  // dibinde matkap konisinden fazla boşluk
        f.area = M_PI * b.r * b.r;
        for (int k = 0; k < 96; ++k) f.boundary.emplace_back(b.c.x() + b.r * std::cos(2 * M_PI * k / 96), b.c.y() + b.r * std::sin(2 * M_PI * k / 96));
        out.push_back(f);
    }
    std::stable_sort(out.begin(), out.end(), [](const Feature &a, const Feature &b) { return a.center.x() < b.center.x() - 1e-6; });
    return out;
}

std::vector<double> radialHoleAngles(const Mesh &mesh) {
    if (!mesh.surface) return {90, 180, 270};
    std::vector<double> out;
    for (const SurfaceModel::Face &f : mesh.surface->faces) {
        try {
            BRepAdaptor_Surface a(f.face);
            if (a.GetType() != GeomAbs_Cylinder) continue;
            const gp_Dir ad = a.Cylinder().Axis().Direction();
            const QVector3D d = mesh.surfaceXf.mapVector(QVector3D(float(ad.X()), float(ad.Y()), float(ad.Z()))).normalized();
            if (std::abs(d.x()) > 1e-3f) continue;
            for (int s : {1, -1}) {  // iki ağız da denenir
                double A = std::atan2(s * d.y(), s * d.z()) * 180 / M_PI;
                A = std::round(A * 1000) / 1000;
                if (A < -1e-6) A += 360;
                if (A < 0.01 || A > 359.99) continue;
                if (std::none_of(out.begin(), out.end(), [&](double o) { return std::abs(o - A) < 0.02; })) out.push_back(A);
            }
        } catch (const Standard_Failure &) {
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

namespace cadimport {
bool available() { return true; }

bool saveAsStep(const QByteArray &data, const QString &suffix, const QString &outPath, QString *error) {
    const QString s = suffix.toLower();
    if (s == QLatin1String("step") || s == QLatin1String("stp")) return writeBytes(data, outPath, error);
    QTemporaryDir tmp;
    const QString src = tmp.filePath(QStringLiteral("kaynak.") + s);
    if (!tmp.isValid() || !writeBytes(data, src, error)) return false;
    try {
        IGESControl_Reader rd;
        if (rd.ReadFile(cadimport::occtPath(src).constData()) != IFSelect_RetDone) {
            if (error) *error = QStringLiteral("IGES verisi okunamadı.");
            return false;
        }
        rd.TransferRoots();
        STEPControl_Writer w;
        w.Transfer(rd.OneShape(), STEPControl_AsIs);
        if (w.Write(cadimport::occtPath(outPath).constData()) != IFSelect_RetDone) {
            if (error) *error = QStringLiteral("STEP yazılamadı: %1").arg(outPath);
            return false;
        }
    } catch (const Standard_Failure &e) {
        if (error) *error = QStringLiteral("STEP'e çevrilemedi: %1").arg(QString::fromLocal8Bit(e.GetMessageString()));
        return false;
    }
    return true;
}

TopoDS_Shape readShape(const QString &path, QString *error) {
    const auto fail = [&](const QString &m) {
        if (error) *error = m;
        return TopoDS_Shape();
    };
    const QString suf = QFileInfo(path).suffix().toLower();
    const bool iges = suf == QLatin1String("igs") || suf == QLatin1String("iges");
    // Birim: OCCT okurken dosyadaki birimi (inç dahil) mm'ye çevirir
    Interface_Static::SetCVal("xstep.cascade.unit", "MM");
    std::unique_ptr<XSControl_Reader> rd;
    if (iges) rd = std::make_unique<IGESControl_Reader>();
    else rd = std::make_unique<STEPControl_Reader>();
    IFSelect_ReturnStatus st = rd->ReadFile(occtPath(path).constData());
    if (st != IFSelect_RetDone && !isAscii(QFileInfo(path).absoluteFilePath()) && QFileInfo::exists(path)) {
        // Yedek yol: Türkçe/özel harfli yolu OCCT yine açamazsa dosyayı ASCII adla geçici klasöre kopyala
        QTemporaryDir tmp;
        const QString copy = tmp.filePath(QStringLiteral("model.") + suf);
        if (tmp.isValid() && QFile::copy(path, copy)) st = rd->ReadFile(occtPath(copy).constData());
    }
    if (st != IFSelect_RetDone)
        return fail(QStringLiteral("%1 dosyası okunamadı: %2").arg(iges ? QStringLiteral("IGES") : QStringLiteral("STEP"), path));
    if (iges) static_cast<IGESControl_Reader *>(rd.get())->SetReadVisible(Standard_True);  // gizli yardımcı eğriler alınmaz
    rd->TransferRoots();
    const TopoDS_Shape shape = rd->OneShape();
    if (shape.IsNull()) return fail(QStringLiteral("Dosyada katı veya yüzey bulunamadı."));
    return shape;
}

bool load(const QString &path, Mesh &out, double tolerance, QString *error, std::vector<CadPoint> *points) {
    auto fail = [&](const QString &m) {
        if (error) *error = m;
        return false;
    };
    TopoDS_Shape shape;
    try {
        shape = readShape(path, error);
        if (shape.IsNull()) return false;
        // Kiriş sapması: modelin boyutuna göre en fazla 'tolerance', çok büyük parçada kaba olmasın
        Bnd_Box box;
        BRepBndLib::Add(shape, box);
        double defl = tolerance;
        if (!box.IsVoid()) {
            double x0, y0, z0, x1, y1, z1;
            box.Get(x0, y0, z0, x1, y1, z1);
            const double diag = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0) + (z1 - z0) * (z1 - z0));
            defl = std::clamp(diag * 2e-5, 0.002, tolerance);
        }
        BRepMesh_IncrementalMesh mesher(shape, defl, Standard_False, 0.25, Standard_True);
    } catch (const Standard_Failure &e) {
        return fail(QStringLiteral("Model çevrilemedi: %1").arg(QString::fromLocal8Bit(e.GetMessageString())));
    }

    Mesh m;
    auto model = std::make_shared<SurfaceModel>();
    size_t missing = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face face = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
        if (tri.IsNull()) {
            ++missing;
            continue;
        }
        const bool rev = face.Orientation() == TopAbs_REVERSED;
        // Yüzün gerçek yüzeyi (kendi konumuyla); üçgen (u,v) değerleri bu yüzeyin parametreleridir
        int faceId = -1;
        {
            TopLoc_Location sl;
            Handle(Geom_Surface) gs = BRep_Tool::Surface(face, sl);
            if (!gs.IsNull() && tri->HasUVNodes()) {
                faceId = static_cast<int>(model->faces.size());
                model->faces.push_back({gs, sl.Transformation(), face, rev});
            }
        }
        faceTriangles(face, faceId, m.triangles);
    }
    if (m.triangles.empty())
        return fail(missing ? QStringLiteral("Yüzeyler üçgenlere çevrilemedi.") : QStringLiteral("Dosyada katı veya yüzey bulunamadı."));
    m.name = QFileInfo(path).completeBaseName();
    if (!model->faces.empty()) m.surface = std::move(model);
    if (points) {
        points->clear();
        auto q = [](const gp_Pnt &p) { return QVector3D(float(p.X()), float(p.Y()), float(p.Z())); };
        try {
            TopTools_IndexedMapOfShape verts, edges;
            TopExp::MapShapes(shape, TopAbs_VERTEX, verts);
            TopExp::MapShapes(shape, TopAbs_EDGE, edges);
            for (int i = 1; i <= verts.Extent(); ++i) points->push_back({q(BRep_Tool::Pnt(TopoDS::Vertex(verts(i)))), 0});
            for (int i = 1; i <= edges.Extent(); ++i) {
                const TopoDS_Edge e = TopoDS::Edge(edges(i));
                if (BRep_Tool::Degenerated(e)) continue;
                BRepAdaptor_Curve c(e);
                const double u0 = c.FirstParameter(), u1 = c.LastParameter();
                if (c.GetType() == GeomAbs_Circle) {
                    const gp_Circ ci = c.Circle();
                    points->push_back({q(ci.Location()), 2});
                    const bool full = std::abs(u1 - u0 - 2 * M_PI) < 1e-6;
                    if (!full) points->push_back({q(c.Value(0.5 * (u0 + u1))), 1});
                    for (int k = 0; k < 4; ++k) {
                        double u = k * M_PI / 2;
                        while (u < u0 - 1e-9) u += 2 * M_PI;
                        if (u <= u1 + 1e-9) points->push_back({q(c.Value(u)), 3});
                    }
                } else {
                    points->push_back({q(c.Value(0.5 * (u0 + u1))), 1});
                }
            }
        } catch (const Standard_Failure &) {
            // yakalama noktaları isteğe bağlı: hata olursa model yine açılır
        }
        // Aynı noktayı (ör. iki yüzün ortak daire merkezi) bir kez tut
        std::vector<CadPoint> uniq;
        std::set<std::tuple<int, long long, long long, long long>> seen;
        for (const CadPoint &a : *points) {
            const auto key = std::make_tuple(a.kind, std::llround(a.p.x() * 1000.0), std::llround(a.p.y() * 1000.0), std::llround(a.p.z() * 1000.0));
            if (seen.insert(key).second) uniq.push_back(a);
            if (uniq.size() > 300000) break;
        }
        *points = std::move(uniq);
    }
    out = std::move(m);
    return true;
}

bool makeCAxisTestPart(const QString &path, QString *error) {
    // Ø50 x 80 mil (eksen Z, alın z = 80): alında 36 anahtar ağzı altıgen (14 derin), altıgen alnında
    // 20 x 8 kanal cep (5 derin), gövdede 8 genişlik 4 derin 25 boy kama kanalı, Ø6 radyal delik
    try {
        TopoDS_Shape part = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), 25, 80).Shape();
        // altıgen: Ø52 x 14 halkadan altıgen prizma çıkar
        BRepBuilderAPI_MakePolygon hexPoly;
        const double R = 18 / std::cos(M_PI / 6);  // köşe yarıçapı (anahtar ağzı 36)
        for (int i = 0; i < 6; ++i) hexPoly.Add(gp_Pnt(R * std::cos(M_PI / 3 * i), R * std::sin(M_PI / 3 * i), 66));
        hexPoly.Close();
        const TopoDS_Shape hex = BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(hexPoly.Wire()).Face(), gp_Vec(0, 0, 15)).Shape();
        const TopoDS_Shape ring = BRepAlgoAPI_Cut(BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 66), gp_Dir(0, 0, 1)), 27, 15).Shape(), hex).Shape();
        part = BRepAlgoAPI_Cut(part, ring).Shape();
        // alın cebi: 20 x 8 kanal (uçlar R4), 5 derin
        TopoDS_Shape slot = BRepPrimAPI_MakeBox(gp_Pnt(-6, -4, 75), 12, 8, 6).Shape();
        slot = BRepAlgoAPI_Fuse(slot, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(-6, 0, 75), gp_Dir(0, 0, 1)), 4, 6).Shape()).Shape();
        slot = BRepAlgoAPI_Fuse(slot, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(6, 0, 75), gp_Dir(0, 0, 1)), 4, 6).Shape()).Shape();
        part = BRepAlgoAPI_Cut(part, slot).Shape();
        // kama kanalı: +X tarafında, z 22.5..42.5 (uçlar R4), taban x = 21
        TopoDS_Shape key = BRepPrimAPI_MakeBox(gp_Pnt(21, -4, 22.5), 6, 8, 20).Shape();
        key = BRepAlgoAPI_Fuse(key, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(21, 0, 22.5), gp_Dir(1, 0, 0)), 4, 6).Shape()).Shape();
        key = BRepAlgoAPI_Fuse(key, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(21, 0, 42.5), gp_Dir(1, 0, 0)), 4, 6).Shape()).Shape();
        part = BRepAlgoAPI_Cut(part, key).Shape();
        // radyal delik Ø6, 10 derin (-Y yönünden), z = 10
        part = BRepAlgoAPI_Cut(part, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, -26, 10), gp_Dir(0, 1, 0)), 3, 11).Shape()).Shape();
        STEPControl_Writer w;
        w.Transfer(part, STEPControl_AsIs);
        if (w.Write(cadimport::occtPath(path).constData()) != IFSelect_RetDone) {
            if (error) *error = QStringLiteral("STEP yazılamadı: %1").arg(path);
            return false;
        }
    } catch (const Standard_Failure &e) {
        if (error) *error = QString::fromLocal8Bit(e.GetMessageString());
        return false;
    }
    return true;
}
#else
bool available() { return false; }
bool makeCAxisTestPart(const QString &, QString *error) {
    if (error) *error = QStringLiteral("OpenCASCADE yok");
    return false;
}

bool saveAsStep(const QByteArray &data, const QString &suffix, const QString &outPath, QString *error) {
    const QString s = suffix.toLower();
    if (s == QLatin1String("step") || s == QLatin1String("stp")) return writeBytes(data, outPath, error);
    if (error) *error = QStringLiteral("Bu derlemede IGES'ten STEP'e çevirme yok.");
    return false;
}

bool load(const QString &path, Mesh &, double, QString *error, std::vector<CadPoint> *) {
    if (error)
        *error = QStringLiteral("Bu FurCAM derlemesinde STEP/IGES okuyucu (OpenCASCADE) yok: %1").arg(QFileInfo(path).fileName());
    return false;
}
#endif

}  // namespace cadimport

#ifndef FURCAM_HAVE_OCCT
bool Mesh::surfaceZ(const Triangle &, double, double, double &) const { return false; }
bool Mesh::surfaceContact(const Triangle &, double, double, double, double, double &, double) const { return false; }
std::shared_ptr<const Mesh> Mesh::fineSurface() const { return nullptr; }
void refineFeaturesFromSurface(const Mesh &, std::vector<Feature> &) {}
std::vector<Feature> verticalBores(const Mesh &) { return {}; }
std::vector<double> radialHoleAngles(const Mesh &) { return {90, 180, 270}; }
#endif
