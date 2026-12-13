#include "CadImport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#ifdef FURCAM_HAVE_OCCT
#include <BRepAdaptor_Curve.hxx>
#include <BRepBndLib.hxx>
#include <TopExp.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Circ.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <IGESControl_Reader.hxx>
#include <Interface_Static.hxx>
#include <Poly_Triangulation.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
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
bool available() { return true; }

bool saveAsStep(const QByteArray &data, const QString &suffix, const QString &outPath, QString *error) {
    const QString s = suffix.toLower();
    if (s == QLatin1String("step") || s == QLatin1String("stp")) return writeBytes(data, outPath, error);
    QTemporaryDir tmp;
    const QString src = tmp.filePath(QStringLiteral("kaynak.") + s);
    if (!tmp.isValid() || !writeBytes(data, src, error)) return false;
    try {
        IGESControl_Reader rd;
        if (rd.ReadFile(QFile::encodeName(src).constData()) != IFSelect_RetDone) {
            if (error) *error = QStringLiteral("IGES verisi okunamadı.");
            return false;
        }
        rd.TransferRoots();
        STEPControl_Writer w;
        w.Transfer(rd.OneShape(), STEPControl_AsIs);
        if (w.Write(QFile::encodeName(outPath).constData()) != IFSelect_RetDone) {
            if (error) *error = QStringLiteral("STEP yazılamadı: %1").arg(outPath);
            return false;
        }
    } catch (const Standard_Failure &e) {
        if (error) *error = QStringLiteral("STEP'e çevrilemedi: %1").arg(QString::fromLocal8Bit(e.GetMessageString()));
        return false;
    }
    return true;
}

bool load(const QString &path, Mesh &out, double tolerance, QString *error, std::vector<CadPoint> *points) {
    auto fail = [&](const QString &m) {
        if (error) *error = m;
        return false;
    };
    const QString suf = QFileInfo(path).suffix().toLower();
    const bool iges = suf == QLatin1String("igs") || suf == QLatin1String("iges");
    const QByteArray native = QFile::encodeName(QFileInfo(path).absoluteFilePath());
    TopoDS_Shape shape;
    try {
        // Birim: OCCT okurken dosyadaki birimi (inç dahil) mm'ye çevirir
        Interface_Static::SetCVal("xstep.cascade.unit", "MM");
        std::unique_ptr<XSControl_Reader> rd;
        if (iges) rd = std::make_unique<IGESControl_Reader>();
        else rd = std::make_unique<STEPControl_Reader>();
        if (rd->ReadFile(native.constData()) != IFSelect_RetDone)
            return fail(QStringLiteral("%1 dosyası okunamadı: %2").arg(iges ? QStringLiteral("IGES") : QStringLiteral("STEP"), path));
        if (iges) static_cast<IGESControl_Reader *>(rd.get())->SetReadVisible(Standard_True);  // gizli yardımcı eğriler alınmaz
        rd->TransferRoots();
        shape = rd->OneShape();
        if (shape.IsNull()) return fail(QStringLiteral("Dosyada katı veya yüzey bulunamadı."));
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
    size_t missing = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face face = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
        if (tri.IsNull()) {
            ++missing;
            continue;
        }
        const gp_Trsf tr = loc.Transformation();
        const bool rev = face.Orientation() == TopAbs_REVERSED;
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
            }
            const QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
            if (n.lengthSquared() <= 0) continue;  // dejenere
            t.normal = n.normalized();
            m.triangles.push_back(t);
        }
    }
    if (m.triangles.empty())
        return fail(missing ? QStringLiteral("Yüzeyler üçgenlere çevrilemedi.") : QStringLiteral("Dosyada katı veya yüzey bulunamadı."));
    m.name = QFileInfo(path).completeBaseName();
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
#else
bool available() { return false; }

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
