// Adım ayarlarının anahtarları (ModelFeature::p):
//  SketchF   plane 0 üst / 1 ön / 2 yan, offset; ya da face (yüzey seçimi)
//  Extrude   sketch, regions[], op, end 0 ölçü / 1 boydan boya / 2 yüzeye kadar, h, start, draft, rev, both, to (yüzey)
//  Revolve   sketch, regions[], op, axis (-1 yatay, -2 düşey, ya da çizgi numarası), angle, rev
//  Sweep     sketch, regions[], path (çizim), op        Loft  sketches[], op, ruled
//  Hole      face (yüzey) ya da plane+offset, pts [[x,y]], dia, depth, through, kind 0 düz / 1 faturalı / 2 havşa, cbDia, cbDepth, csDia, csAngle, tip
//  Fillet    items [{edge, r}]      Chamfer items [{edge, r}]
//  Shell     faces[], t, out        Draft   faces[], angle, z (eğimin başladığı yükseklik), rev
//  Pattern   src, round, nx, ny, nz, dx, dy, dz, n, angle, axis 0 X / 1 Y / 2 Z, cx, cy, cz
//  Mirror    src, plane 0 X'e dik / 1 Y'ye dik / 2 Z'ye dik, offset, keep
//  Combine   op 0 birleştir / 1 sonuncuyu çıkar / 2 ortak kısım
//  Transform dx, dy, dz, rx, ry, rz, scale (%)
//  Block     w, d, h, x, y, z, ref 0..8, op            Cylinder dia, h, x, y, z, axis, op
//  Import    step (sıkıştırılmış, base64)              RemoveFaces faces[]
//  Mold      z (bölme yüzeyi), shrink (%), mx, my, up, dn (blok payları), out 0 ikisi açık / 1 üst blok / 2 alt blok / 3 kapalı / 4 yan maçalar, gap, flip,
//            slide (yan maça çıkar), slm (kenar payı), sla (yan yüz açısı), slp (bölme yüzeyine kadar)
//  Standard  kind (moldparts::Kind), size, d, fit, head, headH, plate, len, seal, play, away, what 0 delik + eleman / 1 yalnız delik / 2 yalnız eleman,
//            face ya da plane+offset, pts [[x,y]]
//  Electrode faces[] (kıvılcım yüzeyleri), side (yana taşma), ext (uzatma), base, bm (tabanın payı), bh (yüksekliği), fin / rough (tek yönde boşluk),
//            which 0 finiş / 1 kaba / 2 ikisi, out 0 parçanın üstünde / 1 işlemeye hazır (yüzü yukarı)
//  RefPlane  kind 0 paralel / 1 açılı / 2 üç nokta; temeli plane+offset, face ya da pf; edge (kenar) ya da hinge 1 X / 2 Y, angle, rev, pts3 [[x,y,z]]
//  Helix     sketch (daire) ya da düzlem + cx, cy, dia; pitch, turns, taper, a0, left, rev, wire (0: yalnız eğri, artı: yay teli çapı), op
//  Rib       sketch (açık çizgi), t, side 0 ortada / 1 / 2, rev
//  Wrap      sketch, regions[] (boş: hepsi), face (silindir), t, op 0 kabartma / 1 oyma, rev (arka yüz)
//  Her düzlem seçiminde pf: düzlem adımının numarası (plane yerine geçer)
//  Gear      mod, teeth, pa, shift, play, inner, width, bore, key, x, y, z, axis, phase, op
#include "SolidModel.h"
#include "DraftCheck.h"
#include "LatheSpecial.h"
#include "MoldParts.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <set>

#ifdef FURCAM_HAVE_OCCT
#include <BOPAlgo_Tools.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Defeaturing.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAlgoAPI_Splitter.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepFill.hxx>
#include <BRepLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepOffset_MakeOffset.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRepTools.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <GProp_GProps.hxx>
#include <GeomAPI_Interpolate.hxx>
#include <Geom2dConvert.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Line.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <GeomAPI.hxx>
#include <Geom_BSplineCurve.hxx>
#include <Geom_Circle.hxx>
#include <Geom_ConicalSurface.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Plane.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <Interface_Static.hxx>
#include <Poly_Triangulation.hxx>
#include <Precision.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <ShapeFix_Face.hxx>
#include <Standard_Failure.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TColStd_Array1OfReal.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TColgp_HArray1OfPnt.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>
#endif

double Vec3::length() const { return std::sqrt(x * x + y * y + z * z); }

// ============================================================================================
// Kayıt
// ============================================================================================
QJsonObject ModelRef::toJson() const { return {{QStringLiteral("k"), key}, {QStringLiteral("p"), QJsonArray{p.x, p.y, p.z}}, {QStringLiteral("s"), size}}; }
ModelRef ModelRef::fromJson(const QJsonObject &o) {
    ModelRef r;
    r.key = o[QStringLiteral("k")].toString();
    const QJsonArray a = o[QStringLiteral("p")].toArray();
    if (a.size() == 3) r.p = {a[0].toDouble(), a[1].toDouble(), a[2].toDouble()};
    r.size = o[QStringLiteral("s")].toDouble();
    return r;
}

std::vector<ModelRef> ModelFeature::refs(const char *k) const {
    std::vector<ModelRef> r;
    for (const auto &v : p.value(QLatin1String(k)).toArray()) r.push_back(ModelRef::fromJson(v.toObject()));
    return r;
}
void ModelFeature::setRefs(const char *k, const std::vector<ModelRef> &r) {
    QJsonArray a;
    for (const auto &x : r) a.append(x.toJson());
    p[QLatin1String(k)] = a;
}

QJsonObject ModelFeature::toJson() const {
    QJsonObject o{{QStringLiteral("id"), id}, {QStringLiteral("type"), int(type)}, {QStringLiteral("name"), name}, {QStringLiteral("p"), p}};
    if (off) o[QStringLiteral("off")] = true;
    if (type == SketchF) o[QStringLiteral("sketch")] = sketch.toJson();
    return o;
}
ModelFeature ModelFeature::fromJson(const QJsonObject &o) {
    ModelFeature f;
    f.id = o[QStringLiteral("id")].toInt();
    f.type = Type(std::clamp(o[QStringLiteral("type")].toInt(), 0, int(TypeCount) - 1));
    f.name = o[QStringLiteral("name")].toString();
    f.off = o[QStringLiteral("off")].toBool();
    f.p = o[QStringLiteral("p")].toObject();
    if (f.type == SketchF) f.sketch = Sketch::fromJson(o[QStringLiteral("sketch")].toObject());
    return f;
}

QString ModelFeature::typeName(Type t) {
    static const char *n[] = {"Çizim", "Yükselt", "Döndür", "Süpür", "Geçiş", "Delik", "Radüs", "Pah", "Kabuk", "Eğim", "Çoğalt", "Aynala", "Birleştir",
                              "Taşı / Ölçekle", "Blok", "Silindir", "STEP parça", "Yüzey sil", "Kalıp", "Kalıp elemanı", "Dişli", "Elektrot", "Düzlem", "Helis", "Kaburga", "Yüzeye sar"};
    return QString::fromUtf8(n[t]);
}

gear::Spec gearSpec(const ModelFeature &f) {
    gear::Spec s;
    s.module = f.num("mod", 2);
    s.teeth = f.integer("teeth", 24);
    s.angle = f.num("pa", 20);
    s.shift = f.num("shift");
    s.play = f.num("play");
    s.inner = f.flag("inner");
    return s;
}

QJsonObject SketchRegion::toJson() const {
    QJsonArray e;
    for (int i : ents) e.append(i);
    return {{QStringLiteral("e"), e}, {QStringLiteral("x"), inside.x()}, {QStringLiteral("y"), inside.y()}, {QStringLiteral("a"), area}};
}

static bool inPoly(const std::vector<QPointF> &p, QPointF q) {
    bool in = false;
    for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
        if ((p[i].y() > q.y()) != (p[j].y() > q.y()) && q.x() < (p[j].x() - p[i].x()) * (q.y() - p[i].y()) / (p[j].y() - p[i].y()) + p[i].x()) in = !in;
    return in;
}
bool SketchRegion::contains(QPointF q) const {
    if (loops.empty() || !inPoly(loops[0], q)) return false;
    for (size_t i = 1; i < loops.size(); ++i)
        if (inPoly(loops[i], q)) return false;
    return true;
}

const std::vector<BoltSize> &boltSizes() {
    // Diş altı ISO 2306, boşluk deliği ISO 273 orta sıra, fatura DIN 974-1, havşa ISO 10642 başına göre
    static const std::vector<BoltSize> b = {
        {"M3", 3, 2.5, 3.4, 6.5, 3.4, 6.9},   {"M4", 4, 3.3, 4.5, 8, 4.4, 9.2},     {"M5", 5, 4.2, 5.5, 10, 5.4, 11.5},   {"M6", 6, 5, 6.6, 11, 6.4, 13.7},
        {"M8", 8, 6.8, 9, 15, 8.6, 18.3},     {"M10", 10, 8.5, 11, 18, 10.6, 22.7}, {"M12", 12, 10.2, 13.5, 20, 12.6, 27.2}, {"M14", 14, 12, 15.5, 24, 14.6, 31.2},
        {"M16", 16, 14, 17.5, 26, 16.6, 34}, {"M20", 20, 17.5, 22, 33, 20.6, 40.7}, {"M24", 24, 21, 26, 40, 24.8, 0}};
    return b;
}

const std::vector<std::pair<QString, double>> &SolidModel::materials() {
    static const std::vector<std::pair<QString, double>> m = {{QStringLiteral("çelik"), 7.85}, {QStringLiteral("paslanmaz"), 7.95}, {QStringLiteral("alüminyum"), 2.7}, {QStringLiteral("pirinç"), 8.5}, {QStringLiteral("bakır"), 8.95},
                                                              {QStringLiteral("dökme demir"), 7.2}, {QStringLiteral("grafit"), 1.8}, {QStringLiteral("plastik (POM)"), 1.41}};
    return m;
}
double SolidModel::density() const {
    for (const auto &m : materials())
        if (m.first == material) return m.second;
    return materials()[0].second;
}

int SolidModel::add(ModelFeature f, int at) {
    f.id = m_next++;
    if (f.name.isEmpty()) {
        QString base = ModelFeature::typeName(f.type);
        if (f.type == ModelFeature::Extrude && f.integer("op") == ModelFeature::Cut) base = QStringLiteral("Kes");
        int n = 1;
        for (;; ++n) {
            const QString s = QStringLiteral("%1 %2").arg(base).arg(n);
            if (std::none_of(features.begin(), features.end(), [&](const ModelFeature &x) { return x.name == s; })) {
                f.name = s;
                break;
            }
        }
    }
    const int id = f.id;
    if (at < 0 && roll >= 0 && roll < int(features.size())) at = roll++;  // geri sarılmışken yeni adım çubuğun üstüne girer
    if (at < 0 || at > int(features.size())) features.push_back(std::move(f));
    else features.insert(features.begin() + at, std::move(f));
    return id;
}
ModelFeature *SolidModel::find(int id) {
    for (auto &f : features)
        if (f.id == id) return &f;
    return nullptr;
}
int SolidModel::indexOf(int id) const {
    for (size_t i = 0; i < features.size(); ++i)
        if (features[i].id == id) return int(i);
    return -1;
}
void SolidModel::remove(int id) {
    const int i = indexOf(id);
    if (i >= 0) features.erase(features.begin() + i);
    if (i >= 0 && roll > i) --roll;
    if (roll >= int(features.size())) roll = -1;
    if (upTo >= int(features.size())) upTo = -1;
}
std::vector<int> SolidModel::dependents(int id) const {
    std::vector<int> o;
    const QString tag = QStringLiteral("f%1:").arg(id);
    for (const auto &f : features) {
        if (f.id == id) continue;
        bool dep = f.integer("sketch") == id || f.integer("path") == id || f.integer("src") == id || f.integer("pf") == id;
        for (const auto &v : f.p.value(QStringLiteral("sketches")).toArray()) dep = dep || v.toInt() == id;
        if (!dep) dep = QJsonDocument(f.p).toJson(QJsonDocument::Compact).contains(tag.toUtf8());
        if (dep) o.push_back(f.id);
    }
    return o;
}

QJsonObject SolidModel::toJson() const {
    QJsonArray a;
    for (const auto &f : features) a.append(f.toJson());
    QJsonObject o{{QStringLiteral("version"), 1}, {QStringLiteral("next"), m_next}, {QStringLiteral("features"), a}};
    if (roll >= 0) o[QStringLiteral("roll")] = roll;
    if (!material.isEmpty()) o[QStringLiteral("material")] = material;
    return o;
}
bool SolidModel::fromJson(const QJsonObject &o) {
    features.clear();
    upTo = -1;
    m_next = std::max(1, o[QStringLiteral("next")].toInt());
    for (const auto &v : o[QStringLiteral("features")].toArray()) {
        features.push_back(ModelFeature::fromJson(v.toObject()));
        m_next = std::max(m_next, features.back().id + 1);
    }
    roll = o[QStringLiteral("roll")].toInt(-1);
    if (roll >= int(features.size())) roll = -1;
    material = o[QStringLiteral("material")].toString();
    return true;
}

Frame SolidModel::planeFrame(int plane, double offset) {
    Frame f;
    if (plane == 1) {
        f.y = {0, 0, 1};
        f.n = {0, -1, 0};
    } else if (plane == 2) {
        f.x = {0, 1, 0};
        f.y = {0, 0, 1};
        f.n = {1, 0, 0};
    }
    f.o = f.n * offset;
    return f;
}

// Eksenler ekrandaki sağ / yukarı ile aynı (Viewer kamerası): yüzeye dik bakınca çizim düz durur
Frame SolidModel::faceFrame(const ModelFace &s) {
    Frame f;
    f.n = s.normal;
    if (std::abs(f.n.z) > 0.9999) {
        f.x = {f.n.z > 0 ? 1.0 : -1.0, 0, 0};
        f.y = {0, 1, 0};
    } else {
        const Vec3 x = Vec3{0, 0, 1}.cross(f.n);
        f.x = x * (1 / x.length());
        f.y = f.n.cross(f.x);
    }
    f.o = f.n * s.center.dot(f.n);
    return f;
}

#ifdef FURCAM_HAVE_OCCT
// ============================================================================================
// OpenCASCADE
// ============================================================================================
namespace {
struct Err {  // adımın kurulamama nedeni
    QString msg;
};
[[noreturn]] void stop(const char *m) { throw Err{QString::fromUtf8(m)}; }

gp_Pnt P(const Vec3 &v) { return {v.x, v.y, v.z}; }
gp_Dir D(const Vec3 &v) { return {v.x, v.y, v.z}; }
gp_Vec V(const Vec3 &v) { return {v.x, v.y, v.z}; }
Vec3 U(const gp_Pnt &p) { return {p.X(), p.Y(), p.Z()}; }
Vec3 U(const gp_Dir &p) { return {p.X(), p.Y(), p.Z()}; }

// Yüzey adları
struct Names {
    TopTools_IndexedMapOfShape m;
    std::vector<QString> n;
    void set(const TopoDS_Shape &s, const QString &name, bool over = false) {
        const int k = m.FindIndex(s);
        if (k > 0) {
            if (over) n[size_t(k - 1)] = name;
            return;
        }
        m.Add(s);
        n.push_back(name);
    }
    QString get(const TopoDS_Shape &s) const {
        const int k = m.FindIndex(s);
        return k > 0 ? n[size_t(k - 1)] : QString();
    }
};

struct Body {
    TopoDS_Shape s;
    Names names;
};
struct ToolBody {
    Body b;
    int op = 0;
};
struct State {
    QByteArray hash;
    Body body;
    std::vector<ToolBody> tools;   // Çoğalt / Aynala bunları yeniden uygular
    QString error, note, info;
    TopoDS_Edge curve;             // helis
    gp_Dir curveAxis;
    std::vector<QVector3D> curvePts;
};

// Adsız kalan yüzeylere sırayla ad verir
void nameRest(Body &b, const QString &prefix) {
    int k = 0;
    for (TopExp_Explorer ex(b.s, TopAbs_FACE); ex.More(); ex.Next())
        if (b.names.get(ex.Current()).isEmpty()) b.names.set(ex.Current(), prefix + QStringLiteral("n%1").arg(++k), true);
}

// Eski yüzey adlarını işlemin geçmişinden yeni yüzeylere taşır
template <class Algo>
void carry(Algo &a, const Names &from, const TopoDS_Shape &result, Names &to) {
    TopTools_IndexedMapOfShape now;
    TopExp::MapShapes(result, TopAbs_FACE, now);
    for (int i = 1; i <= from.m.Extent(); ++i) {
        const TopoDS_Shape &f = from.m(i);
        if (f.ShapeType() != TopAbs_FACE) continue;
        const QString &nm = from.n[size_t(i - 1)];
        bool any = false;
        const TopTools_ListOfShape &l = a.Modified(f);
        for (TopTools_ListOfShape::Iterator it(l); it.More(); it.Next())
            if (now.Contains(it.Value())) {
                to.set(it.Value(), nm);
                any = true;
            }
        if (!any && now.Contains(f)) to.set(f, nm);
    }
}

void solidsOf(const TopoDS_Shape &s, std::vector<TopoDS_Shape> &o) {
    if (s.IsNull()) return;
    for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) o.push_back(ex.Current());
}
double volumeOf(const TopoDS_Shape &s) {
    if (s.IsNull()) return 0;
    GProp_GProps g;
    BRepGProp::VolumeProperties(s, g);
    return g.Mass();
}
double diagonal(const TopoDS_Shape &s) {
    if (s.IsNull()) return 0;
    Bnd_Box b;
    BRepBndLib::Add(s, b);
    return b.IsVoid() ? 0 : std::sqrt(b.SquareExtent());
}

Body boolean(const Body &a, const Body &b, int op /*0 ekle, 1 çıkar, 2 ortak*/) {
    TopTools_ListOfShape args, tools;
    std::vector<TopoDS_Shape> sa, sb;
    solidsOf(a.s, sa);
    solidsOf(b.s, sb);
    if (sa.empty() || sb.empty()) stop("Birleştirilecek katı yok.");
    for (const auto &s : sa) args.Append(s);
    for (const auto &s : sb) tools.Append(s);
    std::unique_ptr<BRepAlgoAPI_BooleanOperation> al;
    if (op == 0) al = std::make_unique<BRepAlgoAPI_Fuse>();
    else if (op == 1) al = std::make_unique<BRepAlgoAPI_Cut>();
    else al = std::make_unique<BRepAlgoAPI_Common>();
    al->SetArguments(args);
    al->SetTools(tools);
    al->SetRunParallel(Standard_True);
    al->SetFuzzyValue(1e-5);
    al->Build();
    if (!al->IsDone() || al->HasErrors()) stop("Katılar birleştirilemedi.");
    al->SimplifyResult(Standard_True, Standard_True, 1e-4);  // aynı düzlemdeki yüzeyler tek yüzey olur
    Body r;
    r.s = al->Shape();
    std::vector<TopoDS_Shape> left;
    solidsOf(r.s, left);
    if (left.empty()) stop(op == 1 ? "Kesince parça kalmıyor." : "Katılar üst üste gelmiyor.");
    carry(*al, a.names, r.s, r.names);
    carry(*al, b.names, r.s, r.names);
    return r;
}

Body apply(const Body &base, const Body &tool, int op) {
    if (base.s.IsNull()) {
        if (op == ModelFeature::Cut) stop("Kesilecek bir parça yok. Önce Yükselt ile parça oluşturun.");
        return tool;
    }
    if (op == ModelFeature::NewBody) {
        Body r;
        TopoDS_Compound c;
        BRep_Builder B;
        B.MakeCompound(c);
        std::vector<TopoDS_Shape> v;
        solidsOf(base.s, v);
        solidsOf(tool.s, v);
        for (const auto &s : v) B.Add(c, s);
        r.s = c;
        r.names = base.names;
        for (int i = 1; i <= tool.names.m.Extent(); ++i) r.names.set(tool.names.m(i), tool.names.n[size_t(i - 1)]);
        return r;
    }
    Body r = boolean(base, tool, op == ModelFeature::Cut ? 1 : 0);
    if (op == ModelFeature::Cut && std::abs(volumeOf(r.s) - volumeOf(base.s)) < 1e-6 * std::max(1.0, volumeOf(base.s))) stop("Kesme parçaya değmiyor. Yönü ya da derinliği değiştirin.");
    return r;
}

Body moved(const Body &b, const gp_Trsf &t, const QString &suffix) {
    BRepBuilderAPI_Transform tr(b.s, t, Standard_True);
    Body r;
    r.s = tr.Shape();
    for (int i = 1; i <= b.names.m.Extent(); ++i) {
        TopoDS_Shape m;
        try {
            m = tr.ModifiedShape(b.names.m(i));
        } catch (const Standard_Failure &) { continue; }
        r.names.set(m, b.names.n[size_t(i - 1)] + suffix);
    }
    return r;
}

// ---- Çizimden OpenCASCADE kenarları ----
TopoDS_Edge edgeOf(const Sketch &s, const SkEntity &e) {
    auto p = [&](int i) { const QPointF q = s.at(i); return gp_Pnt(q.x(), q.y(), 0); };
    const gp_Dir z(0, 0, 1);
    switch (e.type) {
    case SkEntity::Line: return BRepBuilderAPI_MakeEdge(p(e.p[0]), p(e.p[1])).Edge();
    case SkEntity::Circle: return BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(p(e.p[0]), z), e.r)).Edge();
    case SkEntity::Arc: {
        const double a = s.arcStart(e);
        const gp_Circ c(gp_Ax2(p(e.p[0]), z, gp_Dir(std::cos(a), std::sin(a), 0)), e.r);
        return BRepBuilderAPI_MakeEdge(c, 0, s.arcSweep(e)).Edge();
    }
    case SkEntity::Spline: {
        std::vector<double> t;
        const auto b = s.bezier(e, &t);
        const int n = int(b.size() / 4);
        TColgp_Array1OfPnt poles(1, 2 * n + 2);
        TColStd_Array1OfReal knots(1, n + 1);
        TColStd_Array1OfInteger mult(1, n + 1);
        auto g = [](QPointF q) { return gp_Pnt(q.x(), q.y(), 0); };
        poles(1) = g(b.front());
        for (int i = 0; i < n; ++i) {
            poles(2 + 2 * i) = g(b[size_t(4 * i + 1)]);
            poles(3 + 2 * i) = g(b[size_t(4 * i + 2)]);
        }
        poles(2 * n + 2) = g(b.back());
        for (int i = 0; i <= n; ++i) {
            knots(i + 1) = t[size_t(i)];
            mult(i + 1) = i == 0 || i == n ? 4 : 2;
        }
        return BRepBuilderAPI_MakeEdge(new Geom_BSplineCurve(poles, knots, mult, 3)).Edge();
    }
    case SkEntity::Text: break;
    }
    return {};
}

struct RegionFace {
    TopoDS_Face face;             // z = 0 düzleminde
    std::vector<int> edgeEnt;     // TopExp::MapShapes sırasıyla kenarın çizgisi
    SketchRegion info;
};

std::vector<QPointF> loopOf(const TopoDS_Wire &w, const TopoDS_Face &f) {
    std::vector<QPointF> o;
    for (BRepTools_WireExplorer ex(w, f); ex.More(); ex.Next()) {
        const TopoDS_Edge e = ex.Current();
        BRepAdaptor_Curve c(e);
        std::vector<QPointF> q;
        if (c.GetType() == GeomAbs_Line) {
            for (double u : {c.FirstParameter(), c.LastParameter()}) q.push_back({c.Value(u).X(), c.Value(u).Y()});
        } else {
            const int n = c.GetType() == GeomAbs_Circle ? std::max(6, int(std::ceil((c.LastParameter() - c.FirstParameter()) / 0.08))) : 48;
            for (int i = 0; i <= n; ++i) {
                const gp_Pnt p = c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * i / n);
                q.push_back({p.X(), p.Y()});
            }
        }
        if (e.Orientation() == TopAbs_REVERSED) std::reverse(q.begin(), q.end());
        o.insert(o.end(), q.begin(), q.end() - 1);
    }
    return o;
}

std::vector<RegionFace> regionFaces(const Sketch &s) {
    std::vector<RegionFace> out;
    BRep_Builder B;
    TopoDS_Compound edges;
    B.MakeCompound(edges);
    int n = 0;
    std::vector<int> texts;
    for (const auto &e : s.ents) {
        if (Sketch::reserved(e.first) || e.second.construction) continue;
        if (e.second.type == SkEntity::Text) {
            texts.push_back(e.first);
            continue;
        }
        const TopoDS_Edge g = edgeOf(s, e.second);
        if (!g.IsNull()) {
            B.Add(edges, g);
            ++n;
        }
    }
    std::vector<TopoDS_Face> faces;
    const gp_Pln pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1));
    if (n > 0) {
        TopoDS_Shape wires, fc;
        if (BOPAlgo_Tools::EdgesToWires(edges, wires, Standard_False, 1e-8) == 0 && BOPAlgo_Tools::WiresToFaces(wires, fc, 1e-8))
            for (TopExp_Explorer ex(fc, TopAbs_FACE); ex.More(); ex.Next()) faces.push_back(TopoDS::Face(ex.Current()));
    }
    auto push = [&](TopoDS_Face f, int textId) {
        // Normal +Z olsun
        BRepAdaptor_Surface sf(f);
        if (sf.GetType() != GeomAbs_Plane) return;
        gp_Dir nz = sf.Plane().Axis().Direction();
        if (f.Orientation() == TopAbs_REVERSED) nz.Reverse();
        if (nz.Z() < 0) f.Reverse();
        RegionFace r;
        r.face = f;
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f, g);
        r.info.area = std::abs(g.Mass());
        if (r.info.area < 1e-6) return;
        TopTools_IndexedMapOfShape em;
        TopExp::MapShapes(f, TopAbs_EDGE, em);
        std::set<int> used;
        for (int i = 1; i <= em.Extent(); ++i) {
            if (textId) {
                r.edgeEnt.push_back(textId);
                used.insert(textId);
                continue;
            }
            BRepAdaptor_Curve c(TopoDS::Edge(em(i)));
            const double u = c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * 0.437;
            const gp_Pnt p = c.Value(u);
            int best = 0;
            double bd = 1e300;
            for (const auto &e : s.ents) {
                if (Sketch::reserved(e.first) || e.second.construction || e.second.type == SkEntity::Text) continue;
                const double dd = s.distanceTo(e.first, {p.X(), p.Y()});
                if (dd < bd) {
                    bd = dd;
                    best = e.first;
                }
            }
            r.edgeEnt.push_back(best);
            used.insert(best);
        }
        r.info.ents.assign(used.begin(), used.end());
        const TopoDS_Wire ow = BRepTools::OuterWire(f);
        r.info.loops.push_back(loopOf(ow, f));
        for (TopExp_Explorer ex(f, TopAbs_WIRE); ex.More(); ex.Next())
            if (!ex.Current().IsSame(ow)) r.info.loops.push_back(loopOf(TopoDS::Wire(ex.Current()), f));
        // İç nokta: yatay tarama çizgisinde en geniş aralığın ortası
        double y0 = 1e300, y1 = -1e300;
        for (QPointF q : r.info.loops[0]) {
            y0 = std::min(y0, q.y());
            y1 = std::max(y1, q.y());
        }
        double w = -1;
        for (double k : {0.5, 0.31, 0.69, 0.13, 0.87}) {
            const double y = y0 + (y1 - y0) * k + 1.7e-7;
            std::vector<double> xs;
            for (const auto &l : r.info.loops)
                for (size_t i = 0, j = l.size() - 1; i < l.size(); j = i++)
                    if ((l[i].y() > y) != (l[j].y() > y)) xs.push_back(l[i].x() + (y - l[i].y()) * (l[j].x() - l[i].x()) / (l[j].y() - l[i].y()));
            std::sort(xs.begin(), xs.end());
            for (size_t i = 0; i + 1 < xs.size(); i += 2)
                if (xs[i + 1] - xs[i] > w * 1.2) {
                    w = xs[i + 1] - xs[i];
                    r.info.inside = {(xs[i] + xs[i + 1]) / 2, y};
                }
        }
        out.push_back(std::move(r));
    };
    for (const auto &f : faces) push(f, 0);
    // Yazı: harf halkaları iç içeliğe göre yüz olur
    for (int id : texts) {
        const auto loops = s.textLoops(id);
        std::vector<int> depth(loops.size(), 0);
        for (size_t i = 0; i < loops.size(); ++i)
            for (size_t j = 0; j < loops.size(); ++j)
                if (i != j && inPoly(loops[j], loops[i][0])) ++depth[i];
        auto wire = [](const std::vector<QPointF> &l, bool ccw) {
            double a = 0;
            for (size_t i = 0, j = l.size() - 1; i < l.size(); j = i++) a += l[j].x() * l[i].y() - l[i].x() * l[j].y();
            BRepBuilderAPI_MakePolygon mk;
            for (size_t i = 0; i < l.size(); ++i) {
                const QPointF q = (a > 0) == ccw ? l[i] : l[l.size() - 1 - i];
                mk.Add(gp_Pnt(q.x(), q.y(), 0));
            }
            mk.Close();
            return mk.Wire();
        };
        for (size_t i = 0; i < loops.size(); ++i) {
            if (depth[i] % 2) continue;
            BRepBuilderAPI_MakeFace mf(pln, wire(loops[i], true), Standard_True);
            for (size_t j = 0; j < loops.size(); ++j)
                if (depth[j] == depth[i] + 1 && inPoly(loops[i], loops[j][0])) mf.Add(wire(loops[j], false));
            if (mf.IsDone()) push(mf.Face(), id);
        }
    }
    std::sort(out.begin(), out.end(), [](const RegionFace &a, const RegionFace &b) { return a.info.area > b.info.area; });
    return out;
}

gp_Trsf frameTrsf(const Frame &f) {
    gp_Trsf t;
    t.SetTransformation(gp_Ax3(P(f.o), D(f.n), D(f.x)), gp_Ax3(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)));
    return t;
}

ModelFace faceInfo(const TopoDS_Face &f) {
    ModelFace o;
    GProp_GProps g;
    BRepGProp::SurfaceProperties(f, g);
    o.area = std::abs(g.Mass());
    o.center = U(g.CentreOfMass());
    BRepAdaptor_Surface s(f);
    const bool rev = f.Orientation() == TopAbs_REVERSED;
    if (s.GetType() == GeomAbs_Plane) {
        o.kind = ModelFace::Plane;
        gp_Dir n = s.Plane().Axis().Direction();
        if (!s.Plane().Direct()) n.Reverse();
        if (rev) n.Reverse();
        o.normal = U(n);
    } else if (s.GetType() == GeomAbs_Cylinder) {
        o.kind = ModelFace::Cylinder;
        o.normal = U(s.Cylinder().Axis().Direction());
        o.radius = s.Cylinder().Radius();
        o.concave = rev == bool(s.Cylinder().Direct());
    } else if (s.GetType() == GeomAbs_Cone) {
        o.kind = ModelFace::Cone;
        o.normal = U(s.Cone().Axis().Direction());
    }
    o.ref.p = o.center;
    o.ref.size = o.area;
    return o;
}

// Şeklin üçgenleri (yalnız konum ve normal)
Mesh meshOf(const TopoDS_Shape &s, double defl) {
    Mesh o;
    BRepMesh_IncrementalMesh mesher(s, defl, Standard_False, 0.12, Standard_True);
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(f, loc);
        if (tri.IsNull()) continue;
        for (int k = 1; k <= tri->NbTriangles(); ++k) {
            int n[3];
            tri->Triangle(k).Get(n[0], n[1], n[2]);
            if (f.Orientation() == TopAbs_REVERSED) std::swap(n[1], n[2]);
            Triangle t;
            for (int q = 0; q < 3; ++q) t.v[q] = U(tri->Node(n[q]).Transformed(loc.Transformation())).q();
            const QVector3D c = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
            if (c.lengthSquared() <= 0) continue;
            t.normal = c.normalized();
            o.triangles.push_back(t);
        }
    }
    return o;
}

// Yatay düz yüzeylerin ve yatay dairelerin yükseklikleri: delikler buralarda kapatılır
std::vector<double> levelsOf(const TopoDS_Shape &s) {
    std::vector<double> z;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        BRepAdaptor_Surface f(TopoDS::Face(ex.Current()));
        if (f.GetType() == GeomAbs_Plane && std::abs(f.Plane().Axis().Direction().Z()) > 1 - 1e-9) z.push_back(f.Plane().Location().Z());
    }
    for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next()) {
        const TopoDS_Edge e = TopoDS::Edge(ex.Current());
        if (BRep_Tool::Degenerated(e)) continue;
        BRepAdaptor_Curve c(e);
        if (c.GetType() == GeomAbs_Circle && std::abs(c.Circle().Axis().Direction().Z()) > 1 - 1e-9) z.push_back(c.Circle().Location().Z());
    }
    std::sort(z.begin(), z.end());
    z.erase(std::unique(z.begin(), z.end(), [](double a, double b) { return b - a < 1e-4; }), z.end());
    return z;
}

// Yüzeylerdeki delik ağızlarını kapatan yamalar: her iç halka, kendi yüzeyinin devamıyla kapanır
std::vector<TopoDS_Shape> patchesOf(const TopoDS_Shape &s) {
    std::vector<TopoDS_Shape> o;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More() && o.size() < 400; ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        const TopoDS_Wire outer = BRepTools::OuterWire(f);
        for (TopExp_Explorer w(f, TopAbs_WIRE); w.More(); w.Next()) {
            if (w.Current().IsSame(outer)) continue;
            try {
                BRepBuilderAPI_MakeFace mk(BRep_Tool::Surface(f), TopoDS::Wire(w.Current()), Standard_True);
                if (!mk.IsDone()) continue;
                GProp_GProps a, b;
                BRepGProp::SurfaceProperties(mk.Face(), a);
                BRepGProp::LinearProperties(w.Current(), b);
                // Çevresine göre fazla büyük yüzey: halka ters anlaşılmış
                if (a.Mass() > 1e-6 && a.Mass() < b.Mass() * b.Mass() / 4 && BRepCheck_Analyzer(mk.Face()).IsValid()) o.push_back(mk.Face());
            } catch (const Standard_Failure &) {}
        }
    }
    return o;
}

// Parçayı düz bölme yüzeyiyle iki kalıp bloğuna ayırır. Parçanın içinde kalan (bloğun kendi yönüne çıkamayan) boşluk karşı bloğa geçer:
// alttan açık kutunun içi alt bloktan yükselen maça olur, delikler iç yüzeyde kapanır.
struct SlideOptions {
    bool on = false, toParting = true;
    double margin = 5, angle = 5;
};
struct Slide {
    Body b;
    int dir = 0;           // 0 X+, 1 X-, 2 Y+, 3 Y-
    double stroke = 0;     // parçadan kurtulmak için açılması gereken yol
};
struct MoldHalves {
    Body up, low;
    std::vector<Slide> slides;
    double undercut = 0;   // hiçbir yöne çıkmayan yüzey, mm2
};
Vec3 slideDir(int d) { return {d == 0 ? 1.0 : d == 1 ? -1.0 : 0.0, d == 2 ? 1.0 : d == 3 ? -1.0 : 0.0, 0}; }

// Yan maçanın penceresi: parçanın ters açılı yeri ve çekildiği yön
struct Window {
    int dir = 0;
    double t0 = 1e300, t1 = -1e300, z0 = 1e300, z1 = -1e300;   // enine ve yükseklikte
    double a = 1e300, a1 = -1e300;                             // yönü boyunca en içteki ve en dıştaki nokta
};
std::vector<Window> slideWindows(const Mesh &pm, double off, double tail, double gapZ, const SlideOptions &so) {
    const draft::Result r = draft::analyse(pm, {0, 0, 1}, 0);
    const QVector3D red = draft::color(draft::Undercut);
    std::vector<size_t> tri;
    for (size_t i = 0; i < r.mesh.triangles.size(); ++i)
        if (r.mesh.colors[i] == red) tri.push_back(i);
    // Köşesi ortak üçgenler aynı yerdir
    std::vector<size_t> up(tri.size());
    for (size_t i = 0; i < up.size(); ++i) up[i] = i;
    const std::function<size_t(size_t)> root = [&](size_t i) {
        while (up[i] != i) i = up[i] = up[up[i]];
        return i;
    };
    std::map<std::array<long long, 3>, size_t> at;
    for (size_t i = 0; i < tri.size(); ++i)
        for (const QVector3D &p : r.mesh.triangles[tri[i]].v) {
            const auto k = at.insert({{std::llround(p.x() * 200.0), std::llround(p.y() * 200.0), std::llround(p.z() * 200.0)}, i});
            if (!k.second) up[root(i)] = root(k.first->second);
        }
    std::map<size_t, std::vector<size_t>> groups;
    for (size_t i = 0; i < tri.size(); ++i) groups[root(i)].push_back(tri[i]);
    const draft::Columns cx(pm, {1, 0, 0}), cy(pm, {0, 1, 0});
    const Bounds bb = pm.bounds();
    std::vector<Window> out;
    for (const auto &g : groups) {
        double area = 0, stuck[4] = {};
        QVector3D lo(1e9f, 1e9f, 1e9f), hi(-1e9f, -1e9f, -1e9f);
        for (size_t i : g.second) {
            const Triangle &t = r.mesh.triangles[i];
            const QVector3D c = (t.v[0] + t.v[1] + t.v[2]) / 3 + t.normal * float(off);
            const double a = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length() / 2;
            area += a;
            const Vec3 q{c.x(), c.y(), c.z()};
            for (int d = 0; d < 4; ++d)
                if ((d < 2 ? cx : cy).blocked(q, d % 2 ? -1 : 1)) stuck[d] += a;
            for (const QVector3D &p : t.v)
                for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k]), hi[k] = std::max(hi[k], p[k]);
        }
        if (area < 0.5) continue;
        int best = -1;
        double way = 0;
        for (int d = 0; d < 4; ++d) {
            if (stuck[d] > std::max(0.3, 0.02 * area)) continue;
            const int k = d / 2;
            const double w = d % 2 ? hi[k] - bb.min[k] : bb.max[k] - lo[k];
            if (best < 0 || w < way - 1e-3) best = d, way = w;
        }
        if (best < 0) continue;  // içeride kalmış: yandan çıkmaz, notta yazılır
        const int k = best / 2;
        Window w;
        w.dir = best;
        w.t0 = lo[1 - k] - so.margin, w.t1 = hi[1 - k] + so.margin;
        w.z0 = lo.z() - so.margin, w.z1 = hi.z() + so.margin;
        if (so.toParting && lo.z() > gapZ - 1e-3) w.z0 = gapZ;
        else if (so.toParting && hi.z() < gapZ + 1e-3) w.z1 = gapZ;
        w.a = (best % 2 ? -hi[k] : lo[k]) - tail, w.a1 = best % 2 ? -lo[k] : hi[k];
        out.push_back(w);
    }
    // Aynı yönde pencereleri birbirine değenler tek maça
    for (bool again = true; again;) {
        again = false;
        for (size_t i = 0; i < out.size() && !again; ++i)
            for (size_t j = i + 1; j < out.size() && !again; ++j) {
                Window &a = out[i];
                const Window &b = out[j];
                if (a.dir != b.dir || a.t0 > b.t1 || b.t0 > a.t1 || a.z0 > b.z1 || b.z0 > a.z1) continue;
                a.t0 = std::min(a.t0, b.t0), a.t1 = std::max(a.t1, b.t1), a.z0 = std::min(a.z0, b.z0), a.z1 = std::max(a.z1, b.z1);
                a.a = std::min(a.a, b.a), a.a1 = std::max(a.a1, b.a1);
                out.erase(out.begin() + long(j));
                again = true;
            }
    }
    return out;
}
// Dışa doğru genişleyen altı yüzlü: iç yüzü pencerede, dış yüzü bloğun yanında
TopoDS_Shape slideBox(const Window &w, double end, double angle, double partZ) {
    const double g = std::tan(angle * M_PI / 180) * (end - w.a);
    const auto at = [&](double a, double t, double z) {
        const double s = w.dir % 2 ? -a : a;
        return w.dir < 2 ? gp_Pnt(s, t, z) : gp_Pnt(t, s, z);
    };
    const double g0 = std::abs(w.z0 - partZ) < 1e-6 ? 0 : g, g1 = std::abs(w.z1 - partZ) < 1e-6 ? 0 : g;
    const gp_Pnt p[8] = {at(w.a, w.t0, w.z0), at(w.a, w.t1, w.z0), at(w.a, w.t1, w.z1), at(w.a, w.t0, w.z1),
                         at(end, w.t0 - g, w.z0 - g0), at(end, w.t1 + g, w.z0 - g0), at(end, w.t1 + g, w.z1 + g1), at(end, w.t0 - g, w.z1 + g1)};
    static const int f[6][4] = {{0, 1, 2, 3}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    BRepBuilderAPI_Sewing sew(1e-5);
    for (const auto &q : f) {
        BRepBuilderAPI_MakePolygon mp(p[q[0]], p[q[1]], p[q[2]], p[q[3]], Standard_True);
        sew.Add(BRepBuilderAPI_MakeFace(mp.Wire(), Standard_True).Face());
    }
    sew.Perform();
    TopExp_Explorer ex(sew.SewedShape(), TopAbs_SHELL);
    if (!ex.More()) stop("Yan maça oluşturulamadı.");
    TopoDS_Solid s = BRepBuilderAPI_MakeSolid(TopoDS::Shell(ex.Current())).Solid();
    if (volumeOf(s) < 0) s.Reverse();
    return s;
}

MoldHalves splitMold(const Body &part, double z, double mx, double my, double up, double dn, const SlideOptions &so = {}) {
    Bnd_Box bb;
    bb.SetGap(0);
    BRepBndLib::AddOptimal(part.s, bb, Standard_False, Standard_False);
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    if (z < z0 - 1e-4 || z > z1 + 1e-4) stop("Bölme yüzeyi parçanın yüksekliği içinde olmalı.");
    z = std::clamp(z, z0, z1);
    x0 -= mx, x1 += mx, y0 -= my, y1 += my;
    const double defl = std::clamp(diagonal(part.s) * 1e-4, 0.005, 0.05), off = 3 * defl;
    const Mesh pm = meshOf(part.s, defl);
    const draft::Columns col(pm, {0, 0, 1});
    const std::vector<double> levels = levelsOf(part.s);
    const std::vector<TopoDS_Shape> patches = patchesOf(part.s);
    MoldHalves o;
    std::vector<Body> to[2];   // 0 üst, 1 alt
    std::vector<size_t> stuck[2];  // iki yöne de çıkmayan parçalar
    // Boşluğun üste / alta çıkamayan yüzeyleri
    struct Way { double up = 0, dn = 0, all = 0, both = 0; bool side = false; double z0 = 1e300, z1 = -1e300; };
    const auto look = [&](const TopoDS_Shape &s) {
        Way w;
        for (const Triangle &t : meshOf(s, defl).triangles) {
            bool side = false, flat = true;
            for (const QVector3D &p : t.v) w.z0 = std::min<double>(w.z0, p.z()), w.z1 = std::max<double>(w.z1, p.z()), flat = flat && std::abs(p.z() - z) < 1e-3;
            const auto on = [&](auto f, double v) { return std::all_of(t.v, t.v + 3, [&](const QVector3D &p) { return std::abs(f(p) - v) < 1e-3; }); };
            const auto X = [](const QVector3D &p) { return double(p.x()); };
            const auto Y = [](const QVector3D &p) { return double(p.y()); };
            side = on(X, x0) || on(X, x1) || on(Y, y0) || on(Y, y1);
            w.side = w.side || side;
            if (side || flat) continue;
            const QVector3D c = (t.v[0] + t.v[1] + t.v[2]) / 3 - t.normal * float(off);
            const double a = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length() / 2;
            const Vec3 q{c.x(), c.y(), c.z()};
            const bool bu = col.blocked(q, 1), bd = col.blocked(q, -1);
            w.all += a;
            if (bu) w.up += a;
            if (bd) w.dn += a;
            if (bu && bd) w.both += a;
        }
        return w;
    };
    for (int h = 0; h < 2; ++h) {
        const double a = h == 0 ? z : z0 - dn, b = h == 0 ? z1 + up : z;
        if (b - a < 1e-6) continue;
        Body box;
        box.s = BRepPrimAPI_MakeBox(gp_Pnt(x0, y0, a), gp_Pnt(x1, y1, b)).Shape();
        nameRest(box, h == 0 ? QStringLiteral("ust") : QStringLiteral("alt"));
        // Parça bu yarıya hiç girmiyorsa blok dolu kalır
        const Body w = (h == 0 ? z > z1 - 1e-6 : z < z0 + 1e-6) ? box : boolean(box, part, 1);
        const std::function<void(const TopoDS_Shape &, const Names &, int)> place = [&](const TopoDS_Shape &s, const Names &nm, int stage) {
            const Way k = look(s);
            const double tol = std::max(0.3, 0.004 * k.all), own = h == 0 ? k.up : k.dn, other = h == 0 ? k.dn : k.up;
            Body c;
            c.s = s;
            c.names = nm;
            if (own <= tol) return to[h].push_back(c);
            if (other <= tol && !k.side) return to[1 - h].push_back(c);
            if (stage < 2) {  // iç ve dış boşluk delikten birleşik: önce delik ağızlarında, olmazsa yatay düzlemlerde ayır
                TopTools_ListOfShape args, tools;
                args.Append(s);
                int n = 0;
                if (stage == 0)
                    for (const auto &p : patches) tools.Append(p), ++n;
                else for (double l : levels)
                    if (l > k.z0 + 0.01 && l < k.z1 - 0.01 && ++n <= 40)
                        tools.Append(BRepBuilderAPI_MakeFace(gp_Pln(gp_Pnt(0, 0, l), gp_Dir(0, 0, 1)), x0 - 1, x1 + 1, y0 - 1, y1 + 1).Face());
                if (n) {
                    BRepAlgoAPI_Splitter sp;
                    sp.SetArguments(args);
                    sp.SetTools(tools);
                    sp.SetFuzzyValue(1e-5);
                    sp.SetRunParallel(Standard_True);
                    sp.Build();
                    if (sp.IsDone() && !sp.HasErrors()) {
                        Names nn;
                        carry(sp, nm, sp.Shape(), nn);
                        std::vector<TopoDS_Shape> v;
                        solidsOf(sp.Shape(), v);
                        for (const auto &x : v) place(x, nn, stage + 1);
                        return;
                    }
                }
                if (stage == 0) return place(s, nm, 1);
            }
            o.undercut += k.side ? own : k.both;
            if (!k.side) stuck[h].push_back(to[h].size());
            to[h].push_back(c);
        };
        std::vector<TopoDS_Shape> v;
        solidsOf(w.s, v);
        for (const auto &s : v) place(s, w.names, 0);
    }
    // Sıkışan parça kendi bloğuna değmiyorsa (maçanın içine doğru cep) değdiği bloğa geçer, boşta kalmaz
    for (int h = 0; h < 2; ++h)
        for (size_t n = stuck[h].size(); n-- > 0;) {
            const size_t i = stuck[h][n];
            TopTools_IndexedMapOfShape own;
            TopExp::MapShapes(to[h][i].s, TopAbs_FACE, own);
            const auto touches = [&](const std::vector<Body> &v, size_t skip) {
                for (size_t j = 0; j < v.size(); ++j)
                    if (j != skip)
                        for (TopExp_Explorer ex(v[j].s, TopAbs_FACE); ex.More(); ex.Next())
                            if (own.Contains(ex.Current())) return true;
                return false;
            };
            if (touches(to[h], i) || !touches(to[1 - h], size_t(-1))) continue;
            to[1 - h].push_back(to[h][i]);
            to[h].erase(to[h].begin() + long(i));
        }
    for (int h = 0; h < 2; ++h) {
        std::vector<Body> &v = to[h];
        Body &r = h == 0 ? o.up : o.low;
        if (v.empty()) continue;
        r = v[0];
        if (v.size() == 1) continue;
        Body rest;
        TopoDS_Compound c;
        BRep_Builder B;
        B.MakeCompound(c);
        for (size_t i = 1; i < v.size(); ++i) {
            B.Add(c, v[i].s);
            for (int k = 1; k <= v[i].names.m.Extent(); ++k) rest.names.set(v[i].names.m(k), v[i].names.n[size_t(k - 1)]);
        }
        rest.s = c;
        r = boolean(v[0], rest, 0);
    }
    if (!so.on || o.up.s.IsNull() || o.low.s.IsNull()) return o;
    // ---- Yan maçalar: penceredeki kalıp eti, yalnız yana doğru önü açık olan kısmı ----
    const double side[4] = {x1, -x0, y1, -y0};
    const double tail = std::max(0.05, off);   // pencere biraz derin: eğimli duvarda deliğin ucu blokta kırıntı bırakmasın
    int no = 0;
    for (const Window &w : slideWindows(pm, off, tail, z, so)) {
        const draft::Columns dc(pm, slideDir(w.dir));
        Body box;
        box.s = slideBox(w, side[w.dir], so.angle, z);
        nameRest(box, QStringLiteral("yan%1").arg(++no));
        Slide sl;
        sl.dir = w.dir;
        sl.stroke = w.a1 - w.a - tail;
        for (Body *h : {&o.up, &o.low}) {
            Body in;
            try {
                in = boolean(*h, box, 2);
            } catch (const Err &) { continue; }  // pencere bu bloğa girmiyor
            TopoDS_Shape pieces = in.s;
            Names nm = in.names;
            if (!patches.empty()) {
                TopTools_ListOfShape args, tools;
                args.Append(in.s);
                for (const auto &p : patches) tools.Append(p);
                BRepAlgoAPI_Splitter sp;
                sp.SetArguments(args);
                sp.SetTools(tools);
                sp.SetFuzzyValue(1e-5);
                sp.SetRunParallel(Standard_True);
                sp.Build();
                if (sp.IsDone() && !sp.HasErrors()) {
                    pieces = sp.Shape();
                    nm = Names();
                    carry(sp, in.names, pieces, nm);
                }
            }
            std::vector<TopoDS_Shape> v;
            solidsOf(pieces, v);
            Body take;
            for (const auto &s : v) {
                double all = 0, hit = 0;
                for (const Triangle &t : meshOf(s, defl).triangles) {
                    const QVector3D c = (t.v[0] + t.v[1] + t.v[2]) / 3 - t.normal * float(off);
                    const double a = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length() / 2;
                    all += a;
                    if (dc.blocked({c.x(), c.y(), c.z()}, 1)) hit += a;
                }
                if (hit > std::max(0.3, 0.01 * all)) continue;  // önünde parça var: blokta kalır
                Body k;
                k.s = s;
                k.names = nm;
                take = take.s.IsNull() ? k : boolean(take, k, 0);
            }
            if (take.s.IsNull()) continue;
            *h = boolean(*h, take, 1);
            sl.b = sl.b.s.IsNull() ? take : boolean(sl.b, take, 0);
        }
        if (!sl.b.s.IsNull()) o.slides.push_back(std::move(sl));
    }
    if (!o.slides.empty()) {  // kalan ters açı: bloklar kendi yönüne açılabiliyor mu
        o.undercut = 0;
        for (int h = 0; h < 2; ++h) {
            const Way k = look(h == 0 ? o.up.s : o.low.s);
            const double own = h == 0 ? k.up : k.dn;
            if (own > std::max(1.0, 0.002 * k.all)) o.undercut += own;
        }
    }
    return o;
}

// a'nın yüzeyinden örnek noktaların b'nin yüzeyine en küçük ve en büyük uzaklığı
std::pair<double, double> spread(const TopoDS_Shape &a, const TopoDS_Shape &b) {
    const Mesh m = meshOf(a, 0.02);
    const size_t step = std::max<size_t>(1, m.triangles.size() / 150);
    TopoDS_Compound faces;   // katının içi değil, yüzeyi
    BRep_Builder B;
    B.MakeCompound(faces);
    for (TopExp_Explorer ex(b, TopAbs_FACE); ex.More(); ex.Next()) B.Add(faces, ex.Current());
    std::pair<double, double> r{1e300, 0};
    for (size_t i = 0; i < m.triangles.size(); i += step) {
        const QVector3D c = (m.triangles[i].v[0] + m.triangles[i].v[1] + m.triangles[i].v[2]) / 3;
        BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(gp_Pnt(c.x(), c.y(), c.z())).Vertex(), faces);
        if (!d.IsDone()) return {0, 1e300};
        r.first = std::min(r.first, d.Value());
        r.second = std::max(r.second, d.Value());
    }
    return r;
}

// Elektrotu her yandan kıvılcım boşluğu kadar küçültür (üst yüzü de iner). Olmazsa boş döner
Body shrunk(const Body &e, double gap) {
    GProp_GProps g;
    BRepGProp::SurfaceProperties(e.s, g);
    const double v0 = volumeOf(e.s), want = g.Mass() * gap;
    for (const GeomAbs_JoinType join : {GeomAbs_Intersection, GeomAbs_Arc})
        for (const bool full : {false, true}) {
            try {
                BRepOffset_MakeOffset mk;
                mk.Initialize(e.s, -gap, 1e-4, BRepOffset_Skin, full, Standard_False, join);
                mk.MakeOffsetShape();
                if (!mk.IsDone() || mk.Shape().IsNull()) continue;
                std::vector<TopoDS_Shape> v;
                solidsOf(mk.Shape(), v);
                if (v.empty())
                    for (TopExp_Explorer ex(mk.Shape(), TopAbs_SHELL); ex.More(); ex.Next()) v.push_back(BRepBuilderAPI_MakeSolid(TopoDS::Shell(ex.Current())).Solid());
                if (v.size() != 1) continue;
                if (volumeOf(v[0]) < 0) v[0].Reverse();
                // Hacim yaklaşık alan x boşluk kadar azalmalı; bozuk sonuç burada elenir
                const double d = v0 - volumeOf(v[0]);
                if (d < 0.7 * want || d > 1.05 * want || !BRepCheck_Analyzer(v[0]).IsValid()) continue;
                // Her noktada boşluk var mı, fazla küçülen yer var mı (köşede en çok kök üç katı)
                if (spread(v[0], e.s).first < gap - 0.025 || spread(e.s, v[0]).second > 1.8 * gap + 0.05) continue;
                Body r;
                r.s = v[0];
                return r;
            } catch (const Standard_Failure &) {}
        }
    return {};
}

bool readStep(const QByteArray &data, TopoDS_Shape &out) {
    QTemporaryDir tmp;
    const QString path = tmp.filePath(QStringLiteral("p.step"));
    QFile f(path);
    if (!tmp.isValid() || !f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) return false;
    f.close();
    Interface_Static::SetCVal("xstep.cascade.unit", "MM");
    STEPControl_Reader rd;
    if (rd.ReadFile(QDir::toNativeSeparators(path).toUtf8().constData()) != IFSelect_RetDone) return false;
    rd.TransferRoots();
    out = rd.OneShape();
    return !out.IsNull();
}
}  // namespace

struct SolidModel::Impl {
    std::vector<State> st;         // adım başına, sıralı
    Body result;
    TopTools_IndexedMapOfShape faceMap, edgeMap;
    mutable std::map<QByteArray, std::shared_ptr<std::vector<RegionFace>>> regionCache;
    const SolidModel *m = nullptr;

    const std::vector<RegionFace> &regions(const Sketch &s) const {
        const QByteArray h = QCryptographicHash::hash(QJsonDocument(s.toJson()).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1);
        auto it = regionCache.find(h);
        if (it == regionCache.end()) {
            if (regionCache.size() > 60) regionCache.clear();
            auto v = std::make_shared<std::vector<RegionFace>>();
            try {
                *v = regionFaces(s);
            } catch (const Standard_Failure &) {}
            it = regionCache.emplace(h, v).first;
        }
        return *it->second;
    }

    // ---- Seçim çözme ----
    static TopoDS_Face findFace(const Body &b, const ModelRef &r) {
        TopoDS_Face best, any;
        double bd = 1e300, ad = 1e300;
        for (TopExp_Explorer ex(b.s, TopAbs_FACE); ex.More(); ex.Next()) {
            const TopoDS_Face f = TopoDS::Face(ex.Current());
            const bool named = b.names.get(f) == r.key && !r.key.isEmpty();
            GProp_GProps g;
            BRepGProp::SurfaceProperties(f, g);
            const double dd = (U(g.CentreOfMass()) - r.p).length();
            if (named && dd < bd) {
                bd = dd;
                best = f;
            }
            const double score = dd + std::abs(std::abs(g.Mass()) - r.size) / std::max(1.0, std::sqrt(r.size));
            if (score < ad) {
                ad = score;
                any = f;
            }
        }
        if (!best.IsNull()) return best;
        return ad < 0.5 ? any : TopoDS_Face();  // adı değişmiş ama yeri aynı
    }
    static QString edgeKey(const TopTools_IndexedDataMapOfShapeListOfShape &ef, const TopoDS_Shape &e, const Names &n) {
        const int k = ef.FindIndex(e);
        if (k < 1) return {};
        QStringList l;
        for (TopTools_ListOfShape::Iterator it(ef(k)); it.More(); it.Next()) {
            const QString s = n.get(it.Value());
            if (!l.contains(s)) l << s;
        }
        l.sort();
        return l.join(QLatin1Char('|'));
    }
    static void edgeFacts(const TopoDS_Edge &e, Vec3 &mid, double &len) {
        BRepAdaptor_Curve c(e);
        mid = U(c.Value((c.FirstParameter() + c.LastParameter()) / 2));
        GProp_GProps g;
        BRepGProp::LinearProperties(e, g);
        len = g.Mass();
    }
    static std::vector<TopoDS_Edge> findEdges(const Body &b, const std::vector<ModelRef> &r, int &missing) {
        TopTools_IndexedDataMapOfShapeListOfShape ef;
        TopExp::MapShapesAndAncestors(b.s, TopAbs_EDGE, TopAbs_FACE, ef);
        struct Cand { TopoDS_Edge e; QString key; Vec3 mid; double len; };
        std::vector<Cand> c;
        for (int i = 1; i <= ef.Extent(); ++i) {
            const TopoDS_Edge e = TopoDS::Edge(ef.FindKey(i));
            if (BRep_Tool::Degenerated(e)) continue;
            Cand k{e, edgeKey(ef, e, b.names), {}, 0};
            edgeFacts(e, k.mid, k.len);
            c.push_back(k);
        }
        std::vector<TopoDS_Edge> o;
        missing = 0;
        for (const ModelRef &q : r) {
            const Cand *best = nullptr, *any = nullptr;
            double bd = 1e300, ad = 1e300;
            for (const Cand &k : c) {
                const double dd = (k.mid - q.p).length();
                if (k.key == q.key && dd < bd) {
                    bd = dd;
                    best = &k;
                }
                const double sc = dd + std::abs(k.len - q.size);
                if (sc < ad) {
                    ad = sc;
                    any = &k;
                }
            }
            if (!best && ad < 0.5) best = any;
            if (best) o.push_back(best->e);
            else ++missing;
        }
        return o;
    }

    // Düzlem adımı: temel düzleme paralel, bir kenar çevresinde açılı ya da üç noktadan
    bool planeOf(const ModelFeature &f, const Body &b, Frame &out) const {
        const int kind = f.integer("kind");
        if (kind == 2) {
            const QJsonArray a = f.p.value(QStringLiteral("pts3")).toArray();
            if (a.size() < 3) return false;
            Vec3 q[3];
            for (int i = 0; i < 3; ++i) {
                const QJsonArray c = a[i].toArray();
                q[i] = {c[0].toDouble(), c[1].toDouble(), c[2].toDouble()};
            }
            ModelFace s;
            Vec3 n = (q[1] - q[0]).cross(q[2] - q[0]);
            if (n.length() < 1e-6) return false;
            n = n * (1 / n.length());
            if (n.z < -1e-9 || (std::abs(n.z) <= 1e-9 && n.x + n.y * 1e-3 < 0)) n = n * -1;
            s.normal = n;
            s.center = (q[0] + q[1] + q[2]) * (1 / 3.0);
            out = SolidModel::faceFrame(s);
        } else if (!baseFrame(f, b, out)) return false;
        if (kind == 1) {
            Vec3 p = out.o, d = f.integer("hinge", 1) == 2 ? out.y : out.x;
            const QJsonObject e = f.p.value(QStringLiteral("edge")).toObject();
            if (!e.isEmpty()) {
                int miss = 0;
                const auto l = b.s.IsNull() ? std::vector<TopoDS_Edge>() : findEdges(b, {ModelRef::fromJson(e)}, miss);
                if (l.empty()) return false;
                BRepAdaptor_Curve c(l[0]);
                if (c.GetType() != GeomAbs_Line) return false;
                p = U(c.Line().Location());
                d = U(c.Line().Direction());
                const Vec3 flat = d - out.n * d.dot(out.n);  // kenar düzleme eğikse izdüşümü çevresinde döner
                if (flat.length() < 1e-6) return false;
                d = flat * (1 / flat.length());
            }
            const double a = f.num("angle", 45) * M_PI / 180, co = std::cos(a), si = std::sin(a);
            auto rot = [&](const Vec3 &v) { return v * co + d.cross(v) * si + d * (d.dot(v) * (1 - co)); };
            out.x = rot(out.x);
            out.y = rot(out.y);
            out.n = rot(out.n);
            out.o = out.o - out.n * (out.o - p).dot(out.n);
        }
        if (f.flag("rev")) {
            out.x = out.x * -1;
            out.n = out.n * -1;
        }
        return true;
    }

    bool frameFor(const ModelFeature &f, const Body &b, Frame &out) const {
        return f.type == ModelFeature::RefPlane ? planeOf(f, b, out) : baseFrame(f, b, out);
    }
    bool baseFrame(const ModelFeature &f, const Body &b, Frame &out) const {
        if (const int pf = f.integer("pf")) {
            const int k = m->indexOf(pf), me = m->indexOf(f.id);
            if (k < 0 || (me >= 0 && k >= me) || k > int(st.size())) return false;
            const ModelFeature &r = m->features[size_t(k)];
            if (r.type != ModelFeature::RefPlane || r.off || !planeOf(r, k > 0 ? st[size_t(k - 1)].body : Body(), out)) return false;
            out.o = out.o + out.n * f.num("offset");
            return true;
        }
        const QJsonValue v = f.p.value(QStringLiteral("face"));
        if (v.isObject() && !v.toObject().isEmpty()) {
            if (b.s.IsNull()) return false;
            const TopoDS_Face fc = findFace(b, ModelRef::fromJson(v.toObject()));
            if (fc.IsNull()) return false;
            const ModelFace i = faceInfo(fc);
            if (i.kind != ModelFace::Plane) return false;
            out = faceFrame(i);
            out.o = out.o + out.n * f.num("offset");
            return true;
        }
        out = planeFrame(f.integer("plane"), f.num("offset"));
        return true;
    }

    // Çizim adımı ve düzlemi: düzlem, çizimin yapıldığı andaki parçadan bulunur
    const ModelFeature &sketchAt(int id, size_t before, Frame &fr) const {
        const int i = m->indexOf(id);
        if (i < 0 || i >= int(before)) stop("Çizimi bulunamadı (silinmiş ya da bu adımdan sonra).");
        const ModelFeature &s = m->features[size_t(i)];
        if (s.type != ModelFeature::SketchF) stop("Çizimi bulunamadı.");
        const Body empty;
        if (!frameFor(s, i > 0 ? st[size_t(i - 1)].body : empty, fr)) stop("Çizimin bağlı olduğu yüzey artık yok. Çizimin düzlemini yeniden seçin.");
        return s;
    }

    // Seçili bölgeler. Seçim yoksa tek bölge kendiliğinden, çoksa dıştaki
    std::vector<const RegionFace *> pickRegions(const ModelFeature &f, const Sketch &s) const {
        const auto &all = regions(s);
        if (all.empty()) stop("Çizimde kapalı bölge yok. Çizgilerin uçlarının birleştiğine bakın.");
        std::vector<const RegionFace *> o;
        const QJsonArray sel = f.p.value(QStringLiteral("regions")).toArray();
        for (const auto &v : sel) {
            const QJsonObject r = v.toObject();
            std::set<int> want;
            for (const auto &e : r[QStringLiteral("e")].toArray()) want.insert(e.toInt());
            const QPointF q(r[QStringLiteral("x")].toDouble(), r[QStringLiteral("y")].toDouble());
            const RegionFace *best = nullptr;
            double bs = 0.34;
            for (const auto &a : all) {
                int common = 0;
                for (int e : a.info.ents) common += int(want.count(e));
                double sc = double(common) / double(std::max<size_t>(1, want.size() + a.info.ents.size() - size_t(common)));
                if (a.info.contains(q)) sc += 0.2;
                // aynı çizgilerle birden çok bölge (yazının harfleri): alanı ve yeri yakın olan
                sc -= 1e-4 * std::min(100.0, std::hypot(a.info.inside.x() - q.x(), a.info.inside.y() - q.y()));
                if (sc > bs) {
                    bs = sc;
                    best = &a;
                }
            }
            if (best && std::find(o.begin(), o.end(), best) == o.end()) o.push_back(best);
        }
        if (!sel.isEmpty() && o.empty()) stop("Seçili bölge çizimde artık yok. Bölgeyi yeniden seçin.");
        if (sel.isEmpty()) o.push_back(&all.front());
        return o;
    }

    // Aynı işlemin birden çok gövdesini tek takım gövdesi yapar
    static Body join(std::vector<Body> v) {
        Body r = v.at(0);
        if (v.size() == 1) return r;
        if (v.size() > 12) {  // yazı gibi çok parçalı: birleştirmeden topla
            for (size_t i = 1; i < v.size(); ++i) r = apply(r, v[i], ModelFeature::NewBody);
            return r;
        }
        for (size_t i = 1; i < v.size(); ++i) r = boolean(r, v[i], 0);
        return r;
    }

    Body prism(const ModelFeature &f, const RegionFace &r, const Frame &fr, double start, double h, double draft, const QString &tag) const {
        gp_Trsf t = frameTrsf(fr);
        gp_Trsf up;
        up.SetTranslation(V(fr.n * start));
        t = up * t;
        const TopoDS_Face face = TopoDS::Face(BRepBuilderAPI_Transform(r.face, t, Standard_True).Shape());
        BRepPrimAPI_MakePrism mk(face, V(fr.n * h));
        Body b;
        b.s = mk.Shape();
        TopTools_IndexedMapOfShape em;
        TopExp::MapShapes(face, TopAbs_EDGE, em);
        for (int i = 1; i <= em.Extent(); ++i) {
            const TopTools_ListOfShape &g = mk.Generated(em(i));
            for (TopTools_ListOfShape::Iterator it(g); it.More(); it.Next()) b.names.set(it.Value(), tag + QStringLiteral("e%1").arg(r.edgeEnt[size_t(i - 1)]));
        }
        b.names.set(mk.FirstShape(), tag + QStringLiteral("s"));
        b.names.set(mk.LastShape(), tag + QStringLiteral("t"));
        nameRest(b, tag);
        if (std::abs(draft) > 1e-6) {
            // Artı eğim: uca doğru daralır (kalıptan çıkma yönü)
            BRepOffsetAPI_DraftAngle da(b.s);
            const gp_Dir dir = D(h > 0 ? fr.n : fr.n * -1);
            const gp_Pln neutral(P(fr.o + fr.n * start), D(fr.n));
            for (int i = 1; i <= b.names.m.Extent(); ++i) {
                const TopoDS_Shape &sf = b.names.m(i);
                if (sf.ShapeType() != TopAbs_FACE || sf.IsSame(mk.FirstShape()) || sf.IsSame(mk.LastShape())) continue;
                da.Add(TopoDS::Face(sf), dir, draft * M_PI / 180, neutral);
                if (!da.AddDone()) stop("Bu eğim açısı bu şekle verilemiyor.");
            }
            da.Build();
            if (!da.IsDone()) stop("Bu eğim açısı bu yükseklikte sığmıyor.");
            Body q;
            q.s = da.Shape();
            for (int i = 1; i <= b.names.m.Extent(); ++i) {
                const TopTools_ListOfShape &l = da.Modified(b.names.m(i));
                if (l.IsEmpty()) q.names.set(b.names.m(i), b.names.n[size_t(i - 1)]);
                for (TopTools_ListOfShape::Iterator it(l); it.More(); it.Next()) q.names.set(it.Value(), b.names.n[size_t(i - 1)]);
            }
            nameRest(q, tag + QStringLiteral("d"));
            if (!BRepCheck_Analyzer(q.s).IsValid() || volumeOf(q.s) <= 0) stop("Bu eğim açısı bu yükseklikte sığmıyor.");
            b = q;
        }
        Q_UNUSED(f)
        return b;
    }

    // Çizimin açık ucu: yer ve dışa doğru yön
    static std::pair<QPointF, QPointF> endOf(const TopoDS_Wire &w, bool last) {
        TopoDS_Vertex a, b;
        TopExp::Vertices(w, a, b);
        const TopoDS_Vertex v = last ? b : a;
        for (TopExp_Explorer ex(w, TopAbs_EDGE); ex.More(); ex.Next()) {
            const TopoDS_Edge e = TopoDS::Edge(ex.Current());
            TopoDS_Vertex p, q;
            TopExp::Vertices(e, p, q);
            if (!p.IsSame(v) && !q.IsSame(v)) continue;
            BRepAdaptor_Curve c(e);
            gp_Pnt at;
            gp_Vec t;
            c.D1(p.IsSame(v) ? c.FirstParameter() : c.LastParameter(), at, t);
            if (p.IsSame(v)) t.Reverse();
            if (t.Magnitude() < 1e-9) break;
            t.Normalize();
            return {{at.X(), at.Y()}, {t.X(), t.Y()}};
        }
        stop("Kaburga çizgisi okunamadı.");
    }

    // Kaburga: çizgi iki ucundan uzatılır, parçaya doğru doldurulur, gövdeyle çizgi arasında kapanan yer kalır
    Body rib(const ModelFeature &f, const Sketch &s, const Frame &fr, const Body &in, const QString &tag) const {
        const double t = f.num("t", 5);
        if (t <= 0) stop("Kaburga kalınlığı sıfırdan büyük olmalı.");
        int first = 0, open = 0;
        for (const auto &e : s.ents)
            if (!Sketch::reserved(e.first) && !e.second.construction && e.second.type != SkEntity::Text) {
                ++open;
                if (!first) first = e.first;
            }
        if (!first) stop("Kaburga çizimi boş. Duvardan duvara bir çizgi çizin.");
        const std::vector<int> ch = s.chain(first);
        if (int(ch.size()) != open) stop("Kaburga çiziminde uç uca bağlı tek bir çizgi olmalı.");
        BRepBuilderAPI_MakeWire mw;
        for (int e : ch) {
            mw.Add(edgeOf(s, s.ents.at(e)));
            if (!mw.IsDone()) stop("Kaburga çizgileri uç uca bağlı değil.");
        }
        const TopoDS_Wire line = mw.Wire();
        if (BRep_Tool::IsClosed(line)) stop("Kaburga çizgisi açık olmalı. Kapalı şekil için Yükselt kullanın.");
        const auto a = endOf(line, false), b = endOf(line, true);
        Bnd_Box bb;
        BRepBndLib::Add(in.s, bb);
        BRepBndLib::Add(BRepBuilderAPI_Transform(line, frameTrsf(fr), Standard_True).Shape(), bb);
        double q[6];
        bb.Get(q[0], q[1], q[2], q[3], q[4], q[5]);
        const Vec3 lo{q[0], q[1], q[2]}, hi{q[3], q[4], q[5]};
        const double L = 3 * (hi - lo).length() + 10;
        // Doldurma yönü: çizgiye dik, parçanın ortasına doğru
        const QPointF ab = b.first - a.first;
        const double len = std::hypot(ab.x(), ab.y());
        if (len < 1e-6) stop("Kaburga çizgisi açık olmalı.");
        QPointF d(-ab.y() / len, ab.x() / len);
        GProp_GProps g;
        BRepGProp::VolumeProperties(in.s, g);
        const QPointF mid = fr.to2d(U(g.CentreOfMass())) - (a.first + b.first) / 2;
        if ((mid.x() * d.x() + mid.y() * d.y() < 0) != f.flag("rev")) d = -d;
        auto P2 = [](QPointF p) { return gp_Pnt(p.x(), p.y(), 0); };
        // Uç doldurma yönünün tersine bakıyorsa uzatılmaz, oradan düz iner
        auto ext = [&](const std::pair<QPointF, QPointF> &e) { return e.second.x() * d.x() + e.second.y() * d.y() < -0.5 ? e.first : e.first + e.second * L; };
        const QPointF ea = ext(a), eb = ext(b);
        BRepBuilderAPI_MakeWire full(line);
        auto seg = [&](QPointF p, QPointF r) {
            if (std::hypot(p.x() - r.x(), p.y() - r.y()) > 1e-7) full.Add(BRepBuilderAPI_MakeEdge(P2(p), P2(r)).Edge());
        };
        const QPointF da = ea + d * 2 * L, db = eb + d * 2 * L;
        seg(b.first, eb);
        seg(eb, db);
        seg(db, da);
        seg(da, ea);
        seg(ea, a.first);
        if (!full.IsDone()) stop("Bu çizgiden kaburga kurulamadı.");
        BRepBuilderAPI_MakeFace mf(gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), full.Wire(), Standard_True);
        if (!mf.IsDone()) stop("Bu çizgiden kaburga kurulamadı.");
        RegionFace r;
        r.face = mf.Face();
        if (!BRepCheck_Analyzer(r.face).IsValid()) stop("Çizginin uçları uzatılınca kendini kesiyor. Uçları duvara kadar çizin.");
        TopTools_IndexedMapOfShape em;
        TopExp::MapShapes(r.face, TopAbs_EDGE, em);
        for (int i = 1; i <= em.Extent(); ++i) r.edgeEnt.push_back(i);
        const int side = f.integer("side");
        const Body slab = prism(f, r, fr, side == 1 ? 0 : side == 2 ? -t : -t / 2, t, 0, tag);
        Body cut = boolean(slab, in, 1);
        std::vector<TopoDS_Shape> parts;
        solidsOf(cut.s, parts);
        BRep_Builder bl;
        TopoDS_Compound keep;
        bl.MakeCompound(keep);
        int n = 0;
        bool leak = false;
        const TopoDS_Shape prof = BRepBuilderAPI_Transform(line, frameTrsf(fr), Standard_True).Shape();
        for (const auto &p : parts) {
            // Parçanın dışında kalan çizgi ucuna yalnız değen parçalar sayılmaz: çizgiyle ortak boy aranır
            BRepAlgoAPI_Common cm(prof, p);
            GProp_GProps lp;
            if (cm.IsDone()) BRepGProp::LinearProperties(cm.Shape(), lp);
            if (lp.Mass() < 1e-4) continue;
            if (diagonal(p) > 0.8 * L) {
                leak = true;
                continue;
            }
            bl.Add(keep, p);
            ++n;
        }
        if (!n) stop(leak ? "Kaburga parçaya kapanmıyor. Yönü ters çevirin ya da çizginin uçlarını duvarlara uzatın." : "Çizgi parçanın içinde kalıyor. Kaburga çizgisi duvarların dışındaki boşlukta olmalı.");
        cut.s = keep;
        return cut;
    }

    // Bölgeyi silindire sarar: çizimde sağa gidiş yay boyu olur, ölçüler bozulmaz
    Body wrap(const ModelFeature &f, const Sketch &s, const Frame &fr, const Body &in, const QString &tag) const {
        const double t = f.num("t", 1);
        if (t <= 0) stop("Derinlik sıfırdan büyük olmalı.");
        const TopoDS_Face tf = findFace(in, ModelRef::fromJson(f.p.value(QStringLiteral("face")).toObject()));
        if (tf.IsNull()) stop("Sarılacak silindir yüzeyi seçin.");
        const ModelFace fi = faceInfo(tf);
        if (fi.kind != ModelFace::Cylinder) stop("Yalnız silindir yüzeye sarılır.");
        const gp_Cylinder cy = BRepAdaptor_Surface(tf).Cylinder();
        const Vec3 A = U(cy.Axis().Location()), ax = U(cy.Axis().Direction());
        const double R = cy.Radius();
        if (std::abs(ax.dot(fr.n)) > 1e-6) stop("Çizim düzlemi silindirin eksenine paralel olmalı.");
        const bool cut = f.integer("op") == ModelFeature::Cut;
        const bool out = cut == fi.concave;  // malzeme büyüyen yarıçapa doğru mu işlenir
        if (!out && t >= R - 1e-3) stop("Derinlik silindirin yarıçapından küçük olmalı.");
        const double over = std::min(0.2, t / 2);
        const double r0 = out ? R - over : R - t, r1 = out ? R + t : R + over;
        // Çizim düzleminin baktığı yüz; ters çevrilince arkası. Yazı iki yüzde de dışarıdan düz okunur
        const double off = (fr.o - A).dot(fr.n);
        Vec3 er = fr.n * (off < -1e-6 ? -1 : 1);
        if (f.flag("rev")) er = er * -1;
        const Vec3 et = ax.cross(er);
        const Vec3 w = fr.o - A;
        const double s0 = w.dot(et), sx = fr.x.dot(et), sy = fr.y.dot(et), z0 = w.dot(ax), zx = fr.x.dot(ax), zy = fr.y.dot(ax);
        const double flip = er.dot(fr.n) < 0 ? -1 : 1;
        auto map = [&](const gp_Pnt2d &p) { return gp_Pnt2d(M_PI + flip * (s0 + p.X() * sx + p.Y() * sy) / R, z0 + p.X() * zx + p.Y() * zy); };
        const gp_Ax3 pos(P(A), D(ax), D(er * -1));  // dikiş arkada kalsın
        const Handle(Geom_CylindricalSurface) sf[2] = {new Geom_CylindricalSurface(pos, r0), new Geom_CylindricalSurface(pos, r1)};
        const gp_Pln xy(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1));
        std::vector<const RegionFace *> rg;
        if (f.p.value(QStringLiteral("regions")).toArray().isEmpty()) {
            for (const auto &x : regions(s)) rg.push_back(&x);
            if (rg.empty()) stop("Çizimde kapalı bölge yok. Çizgilerin uçlarının birleştiğine bakın.");
        } else rg = pickRegions(f, s);
        BRep_Builder bl;
        std::vector<Body> v;
        for (const auto *r : rg) {
            BRepBuilderAPI_Sewing sew(1e-3);
            TopoDS_Wire outer[2];
            std::vector<TopoDS_Wire> holes[2];
            const TopoDS_Wire ow = BRepTools::OuterWire(r->face);
            for (TopExp_Explorer wx(r->face, TopAbs_WIRE); wx.More(); wx.Next()) {
                BRepBuilderAPI_MakeWire mk[2];
                for (BRepTools_WireExplorer ex(TopoDS::Wire(wx.Current()), r->face); ex.More(); ex.Next()) {
                    double u0, u1;
                    const Handle(Geom_Curve) c3 = BRep_Tool::Curve(ex.Current(), u0, u1);
                    Handle(Geom2d_Curve) c2 = GeomAPI::To2d(c3, xy);
                    if (c2.IsNull()) stop("Çizim okunamadı.");
                    double lo = u0, hi = u1;
                    if (Handle(Geom2d_Line)::DownCast(c2)) {
                        const gp_Pnt2d a = map(c2->Value(u0)), b = map(c2->Value(u1));
                        c2 = new Geom2d_Line(a, gp_Dir2d(gp_Vec2d(a, b)));
                        lo = 0;
                        hi = a.Distance(b);
                    } else {
                        const Handle(Geom2d_BSplineCurve) bs = Geom2dConvert::CurveToBSplineCurve(new Geom2d_TrimmedCurve(c2, u0, u1));
                        for (int k = 1; k <= bs->NbPoles(); ++k) bs->SetPole(k, map(bs->Pole(k)));
                        c2 = bs;
                        lo = bs->FirstParameter();
                        hi = bs->LastParameter();
                    }
                    for (const double u : {lo, (lo + hi) / 2, hi})
                        if (c2->Value(u).X() < 0.02 || c2->Value(u).X() > 2 * M_PI - 0.02) stop("Çizim silindirin çevresinden uzun.");
                    TopoDS_Edge e[2];
                    for (int k = 0; k < 2; ++k) {
                        e[k] = BRepBuilderAPI_MakeEdge(c2, sf[k], lo, hi).Edge();
                        BRepLib::BuildCurves3d(e[k], 1e-5);
                        if (ex.Current().Orientation() == TopAbs_REVERSED) e[k].Reverse();
                        mk[k].Add(e[k]);
                        if (!mk[k].IsDone()) stop("Çizim yüzeye sarılamadı.");
                    }
                    sew.Add(BRepFill::Face(TopoDS::Edge(e[0].Oriented(TopAbs_FORWARD)), TopoDS::Edge(e[1].Oriented(TopAbs_FORWARD))));
                }
                for (int k = 0; k < 2; ++k)
                    if (wx.Current().IsSame(ow)) outer[k] = mk[k].Wire();
                    else holes[k].push_back(mk[k].Wire());
            }
            for (int k = 0; k < 2; ++k) {
                BRepBuilderAPI_MakeFace mf(sf[k], outer[k], Standard_True);
                for (const auto &h : holes[k]) mf.Add(h);
                if (!mf.IsDone()) stop("Çizim yüzeye sarılamadı.");
                ShapeFix_Face fix(mf.Face());
                fix.FixOrientation();
                sew.Add(fix.Face());
            }
            sew.Perform();
            Body b;
            for (TopExp_Explorer ex(sew.SewedShape(), TopAbs_SHELL); ex.More(); ex.Next()) {
                const TopoDS_Shell sh = TopoDS::Shell(ex.Current());
                if (!BRep_Tool::IsClosed(sh)) continue;
                b.s = BRepBuilderAPI_MakeSolid(sh).Solid();
                break;
            }
            if (b.s.IsNull()) stop("Çizim yüzeye sarılamadı.");
            orient(b.s);
            const double want = r->info.area * t;
            if (std::abs(volumeOf(b.s)) < 0.3 * want) stop("Çizim yüzeye sarılamadı.");
            nameRest(b, rg.size() > 1 ? tag + QStringLiteral("r%1:").arg(v.size()) : tag);
            v.push_back(b);
        }
        return join(v);
    }

    // Helis eğrisi. Dönüş: başlangıç noktası ve teğeti
    void helix(const ModelFeature &f, size_t i, const Body &in, State &out, gp_Pnt &p0, gp_Vec &t0) const {
        Frame fr;
        double R = f.num("dia", 20) / 2;
        QPointF c(f.num("cx"), f.num("cy"));
        if (f.integer("sketch")) {
            const ModelFeature &s = sketchAt(f.integer("sketch"), i, fr);
            const SkEntity *best = nullptr;
            for (const auto &e : s.sketch.ents)
                if (!Sketch::reserved(e.first) && e.second.type == SkEntity::Circle && (!best || (best->construction && !e.second.construction))) best = &e.second;
            if (!best) stop("Seçili çizimde daire yok. Helis dairenin çevresinde döner.");
            R = best->r;
            c = s.sketch.at(best->p[0]);
        } else if (!frameFor(f, in, fr)) stop("Helisin bağlı olduğu düzlem artık yok. Düzlemi yeniden seçin.");
        const double pitch = f.num("pitch", 5), turns = f.num("turns", 5), taper = f.num("taper") * M_PI / 180;
        if (R <= 1e-3) stop("Helis çapı sıfırdan büyük olmalı.");
        if (pitch <= 1e-3 || turns <= 1e-3) stop("Adım ve tur sayısı sıfırdan büyük olmalı.");
        if (turns > 200) stop("En fazla 200 tur.");
        if (std::abs(taper) > 1.4) stop("Koniklik açısı 80 dereceden küçük olmalı.");
        if (R + pitch * turns * std::tan(taper) < 1e-2) stop("Koniklik helisi ortada birleştiriyor. Açıyı ya da turu azaltın.");
        const double a0 = f.num("a0") * M_PI / 180;
        const Vec3 up = f.flag("rev") ? fr.n * -1 : fr.n, x = fr.x * std::cos(a0) + fr.y * std::sin(a0);
        const gp_Ax3 pos(P(fr.at(c)), D(up), D(x));
        const double du = (f.flag("left") ? -1 : 1) * 2 * M_PI, dv = std::abs(taper) > 1e-9 ? pitch / std::cos(taper) : pitch, one = std::hypot(du, dv);
        Handle(Geom_Surface) sf;
        if (std::abs(taper) > 1e-9) sf = new Geom_ConicalSurface(pos, taper, R);
        else sf = new Geom_CylindricalSurface(pos, R);
        out.curve = BRepBuilderAPI_MakeEdge(new Geom2d_Line(gp_Pnt2d(0, 0), gp_Dir2d(du, dv)), sf, 0, one * turns).Edge();
        if (!BRepLib::BuildCurves3d(out.curve, 1e-5, GeomAbs_C1, 14, 2000)) stop("Helis kurulamadı.");
        out.curveAxis = pos.Direction();
        BRepAdaptor_Curve ac(out.curve);
        ac.D1(ac.FirstParameter(), p0, t0);
        const int n = int(std::ceil(turns * 48));
        for (int k = 0; k <= n; ++k) out.curvePts.push_back(U(ac.Value(ac.FirstParameter() + (ac.LastParameter() - ac.FirstParameter()) * k / n)).q());
    }

    // Katının yönünü düzeltir (dışa bakan yüzeyler)
    static void orient(TopoDS_Shape &s) {
        if (volumeOf(s) < 0) s.Reverse();
    }

    void build(size_t i, const Body &in, State &out) const {
        const ModelFeature &f = m->features[i];
        const QString tag = QStringLiteral("f%1:").arg(f.id);
        const int op = f.integer("op");
        out.body = in;
        auto use = [&](Body t) {
            if (volumeOf(t.s) <= 1e-9) stop("Oluşan şeklin hacmi yok.");
            out.tools.push_back({t, op});
            out.body = apply(in, t, op);
        };
        auto needBody = [&] {
            if (in.s.IsNull()) stop("Önce bir parça oluşturun.");
        };
        switch (f.type) {
        case ModelFeature::SketchF: {
            Frame fr;
            if (!frameFor(f, in, fr)) stop("Çizimin bağlı olduğu yüzey artık yok. Çizimin düzlemini yeniden seçin.");
            break;
        }
        case ModelFeature::Extrude: {
            Frame fr;
            const ModelFeature &s = sketchAt(f.integer("sketch"), i, fr);
            const auto rg = pickRegions(f, s.sketch);
            double sign = op == ModelFeature::Cut ? -1 : 1;
            if (f.flag("rev")) sign = -sign;
            double h = f.num("h", 10), start = f.num("start") * sign;
            const int end = f.integer("end");
            if (end == 1) {
                needBody();
                Bnd_Box bb;
                BRepBndLib::Add(in.s, bb);
                double a[6];
                bb.Get(a[0], a[1], a[2], a[3], a[4], a[5]);
                double far = 0;
                for (int k = 0; k < 8; ++k) {
                    const Vec3 c{a[k & 1 ? 3 : 0], a[k & 2 ? 4 : 1], a[k & 4 ? 5 : 2]};
                    far = std::max(far, std::abs((c - fr.o).dot(fr.n)));
                }
                h = far + 5 + std::abs(start);
            } else if (end == 2) {
                needBody();
                const TopoDS_Face tf = findFace(in, ModelRef::fromJson(f.p.value(QStringLiteral("to")).toObject()));
                if (tf.IsNull()) stop("Bitiş yüzeyini seçin.");
                const ModelFace ti = faceInfo(tf);
                if (ti.kind != ModelFace::Plane || std::abs(std::abs(ti.normal.dot(fr.n)) - 1) > 1e-6) stop("Bitiş yüzeyi çizim düzlemine paralel, düz bir yüzey olmalı.");
                const double d2 = (ti.center - fr.o).dot(fr.n) - start;
                sign = d2 < 0 ? -1 : 1;
                h = std::abs(d2);
            }
            if (h < 1e-6) stop("Yükseklik sıfırdan büyük olmalı.");
            std::vector<Body> v;
            const bool both = f.flag("both");
            for (size_t k = 0; k < rg.size(); ++k) {
                const QString t = rg.size() > 1 ? tag + QStringLiteral("r%1:").arg(rg[k]->info.ents.empty() ? int(k) : rg[k]->info.ents[0]) : tag;
                if (both && end == 1) v.push_back(prism(f, *rg[k], fr, start - h * sign, 2 * h * sign, 0, t));
                else if (both) v.push_back(prism(f, *rg[k], fr, start - h * sign / 2, h * sign, f.num("draft"), t));
                else v.push_back(prism(f, *rg[k], fr, start, h * sign, f.num("draft"), t));
            }
            use(join(v));
            break;
        }
        case ModelFeature::Revolve: {
            Frame fr;
            const ModelFeature &s = sketchAt(f.integer("sketch"), i, fr);
            const auto rg = pickRegions(f, s.sketch);
            int ax = f.integer("axis", 0);
            if (ax == 0) {  // seçilmediyse: çizimdeki yardımcı çizgi, yoksa yatay eksen
                ax = -1;
                for (const auto &e : s.sketch.ents)
                    if (!Sketch::reserved(e.first) && e.second.construction && e.second.type == SkEntity::Line) {
                        ax = e.first;
                        break;
                    }
            }
            QPointF a(0, 0), b(1, 0);
            if (ax == -2) b = {0, 1};
            else if (ax > 0) {
                const auto it = s.sketch.ents.find(ax);
                if (it == s.sketch.ents.end() || it->second.type != SkEntity::Line) stop("Döndürme ekseni çizimde yok. Ekseni yeniden seçin.");
                a = s.sketch.at(it->second.p[0]);
                b = s.sketch.at(it->second.p[1]);
            }
            const QPointF dv = b - a;
            // Bölge eksenin iki yanına taşamaz
            for (const auto *r : rg) {
                double lo = 0, hi = 0;
                for (QPointF q : r->info.loops[0]) {
                    const double sd = (dv.x() * (q.y() - a.y()) - dv.y() * (q.x() - a.x())) / std::hypot(dv.x(), dv.y());
                    lo = std::min(lo, sd);
                    hi = std::max(hi, sd);
                }
                if (lo < -1e-5 && hi > 1e-5) stop("Döndürme ekseni bölgenin içinden geçiyor. Eksen kenarda ya da dışarıda olmalı.");
            }
            const Vec3 A = fr.at(a), Dd = fr.x * dv.x() + fr.y * dv.y();
            double ang = f.num("angle", 360);
            if (ang <= 0 || ang > 360) stop("Açı 0 ile 360 arasında olmalı.");
            const bool full = ang > 360 - 1e-7;
            const gp_Ax1 axis(P(A), D(f.flag("rev") ? Dd * -1 : Dd));
            std::vector<Body> v;
            for (const auto *r : rg) {
                const TopoDS_Face face = TopoDS::Face(BRepBuilderAPI_Transform(r->face, frameTrsf(fr), Standard_True).Shape());
                std::unique_ptr<BRepPrimAPI_MakeRevol> mk;
                if (full) mk = std::make_unique<BRepPrimAPI_MakeRevol>(face, axis);
                else mk = std::make_unique<BRepPrimAPI_MakeRevol>(face, axis, ang * M_PI / 180);
                if (!mk->IsDone()) stop("Döndürülemedi.");
                Body q;
                q.s = mk->Shape();
                TopTools_IndexedMapOfShape em;
                TopExp::MapShapes(face, TopAbs_EDGE, em);
                for (int k = 1; k <= em.Extent(); ++k) {
                    const TopTools_ListOfShape &g = mk->Generated(em(k));
                    for (TopTools_ListOfShape::Iterator it(g); it.More(); it.Next()) q.names.set(it.Value(), tag + QStringLiteral("e%1").arg(r->edgeEnt[size_t(k - 1)]));
                }
                if (!full) {
                    q.names.set(mk->FirstShape(), tag + QStringLiteral("s"));
                    q.names.set(mk->LastShape(), tag + QStringLiteral("t"));
                }
                orient(q.s);
                nameRest(q, tag);
                v.push_back(q);
            }
            use(join(v));
            break;
        }
        case ModelFeature::Sweep: {
            Frame fr, fp;
            const ModelFeature &s = sketchAt(f.integer("sketch"), i, fr);
            const int pi = m->indexOf(f.integer("path"));
            const bool helical = pi >= 0 && pi < int(i) && m->features[size_t(pi)].type == ModelFeature::Helix;
            if (helical && st[size_t(pi)].curve.IsNull()) stop("Yol olarak seçilen helis kurulamamış.");
            if (!helical) sketchAt(f.integer("path"), i, fp);
            if (s.id == f.integer("path")) stop("Kesit ve yol ayrı çizimler olmalı.");
            const auto rg = pickRegions(f, s.sketch);
            BRepBuilderAPI_MakeWire mw;
            if (helical) mw.Add(st[size_t(pi)].curve);
            else {
                const Sketch &ps = m->features[size_t(pi)].sketch;
                int first = 0;
                for (const auto &e : ps.ents)
                    if (!Sketch::reserved(e.first) && !e.second.construction && e.second.type != SkEntity::Text) {
                        first = e.first;
                        break;
                    }
                if (!first) stop("Yol çizimi boş.");
                for (int e : ps.chain(first)) {
                    mw.Add(TopoDS::Edge(BRepBuilderAPI_Transform(edgeOf(ps, ps.ents.at(e)), frameTrsf(fp), Standard_True).Shape()));
                    if (!mw.IsDone()) stop("Yol çizgileri uç uca bağlı değil.");
                }
            }
            std::vector<Body> v;
            for (const auto *r : rg) {
                const TopoDS_Face face = TopoDS::Face(BRepBuilderAPI_Transform(r->face, frameTrsf(fr), Standard_True).Shape());
                const TopoDS_Wire ow = BRepTools::OuterWire(face);
                auto pipe = [&](const TopoDS_Wire &w) {
                    BRepOffsetAPI_MakePipeShell ps(mw.Wire());
                    if (helical) ps.SetMode(st[size_t(pi)].curveAxis);
                    else ps.SetTransitionMode(BRepBuilderAPI_RightCorner);
                    ps.Add(w);
                    if (!ps.IsReady()) stop("Kesit yola uymuyor.");
                    ps.Build();
                    if (!ps.IsDone() || !ps.MakeSolid()) stop("Kesit bu yolda süpürülemedi. Yolun dönüşleri kesite göre çok keskin olabilir.");
                    Body b;
                    b.s = ps.Shape();
                    orient(b.s);
                    nameRest(b, tag);
                    return b;
                };
                Body b = pipe(ow);
                for (TopExp_Explorer ex(face, TopAbs_WIRE); ex.More(); ex.Next())
                    if (!ex.Current().IsSame(ow)) b = boolean(b, pipe(TopoDS::Wire(ex.Current())), 1);
                v.push_back(b);
            }
            use(join(v));
            break;
        }
        case ModelFeature::RefPlane: {
            Frame fr;
            if (!planeOf(f, in, fr)) {
                const int k = f.integer("kind");
                stop(k == 2 ? "Bir doğru üstünde olmayan üç nokta seçin." : k == 1 ? "Düzlemin döneceği düz kenar ya da temel düzlem bulunamadı." : "Düzlemin bağlı olduğu yüzey ya da düzlem artık yok.");
            }
            break;
        }
        case ModelFeature::Helix: {
            gp_Pnt p0;
            gp_Vec t0;
            helix(f, i, in, out, p0, t0);
            const double wire = f.num("wire");
            if (wire <= 0) break;
            const double pitch = f.num("pitch", 5);
            if (wire >= pitch * 0.999) stop("Tel çapı adımdan küçük olmalı, yoksa sarımlar birbirine girer.");
            BRepOffsetAPI_MakePipeShell ps(BRepBuilderAPI_MakeWire(out.curve).Wire());
            ps.SetMode(out.curveAxis);
            ps.Add(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(p0, gp_Dir(t0)), wire / 2)).Edge()).Wire());
            ps.Build();
            if (!ps.IsDone() || !ps.MakeSolid()) stop("Yay kurulamadı. Tel çapı helise göre büyük olabilir.");
            Body b;
            b.s = ps.Shape();
            orient(b.s);
            nameRest(b, tag);
            use(b);
            break;
        }
        case ModelFeature::Rib: {
            needBody();
            Frame fr;
            const ModelFeature &s = sketchAt(f.integer("sketch"), i, fr);
            use(rib(f, s.sketch, fr, in, tag));
            break;
        }
        case ModelFeature::Wrap: {
            needBody();
            Frame fr;
            const ModelFeature &s = sketchAt(f.integer("sketch"), i, fr);
            use(wrap(f, s.sketch, fr, in, tag));
            break;
        }
        case ModelFeature::Loft: {
            const QJsonArray sk = f.p.value(QStringLiteral("sketches")).toArray();
            if (sk.size() < 2) stop("Geçiş için en az iki çizim seçin.");
            BRepOffsetAPI_ThruSections ts(Standard_True, f.flag("ruled"), 1e-5);
            ts.CheckCompatibility(Standard_True);
            for (const auto &q : sk) {
                Frame fr;
                const ModelFeature &s = sketchAt(q.toInt(), i, fr);
                const auto &all = regions(s.sketch);
                if (all.empty()) stop("Geçiş çizimlerinden birinde kapalı bölge yok.");
                ts.AddWire(TopoDS::Wire(BRepBuilderAPI_Transform(BRepTools::OuterWire(all.front().face), frameTrsf(fr), Standard_True).Shape()));
            }
            ts.Build();
            if (!ts.IsDone()) stop("Bu çizimler arasında geçiş kurulamadı.");
            Body b;
            b.s = ts.Shape();
            orient(b.s);
            nameRest(b, tag);
            use(b);
            break;
        }
        case ModelFeature::Hole: {
            needBody();
            Frame fr;
            if (!frameFor(f, in, fr)) stop("Deliğin bağlı olduğu yüzey artık yok. Yüzeyi yeniden seçin.");
            const double r = f.num("dia", 10) / 2, over = 1.0;
            if (r <= 0) stop("Delik çapı sıfırdan büyük olmalı.");
            const bool thr = f.flag("through");
            const double depth = thr ? diagonal(in.s) + 10 : f.num("depth", 20);
            if (depth <= 0) stop("Delik derinliği sıfırdan büyük olmalı.");
            const int kind = f.integer("kind");
            // Kesit (yarıçap, derinlik); eksende kapanır
            std::vector<QPointF> pr;
            pr.push_back({0, -over});
            if (kind == 1) {
                const double R = f.num("cbDia", 18) / 2, cd = f.num("cbDepth", 9);
                if (R <= r) stop("Fatura çapı delik çapından büyük olmalı.");
                if (cd <= 0 || cd >= depth) stop("Fatura derinliği delikten kısa olmalı.");
                pr.insert(pr.end(), {{R, -over}, {R, cd}, {r, cd}});
            } else if (kind == 2) {
                const double R = f.num("csDia", 18) / 2, t = std::tan(f.num("csAngle", 90) * M_PI / 360);
                if (R <= r) stop("Havşa çapı delik çapından büyük olmalı.");
                if (t < 0.05 || t > 20) stop("Havşa açısı 10 ile 170 derece arasında olmalı.");
                if ((R - r) / t >= depth) stop("Havşa delikten derin çıkıyor.");
                pr.insert(pr.end(), {{R, -over}, {R, 0}, {r, (R - r) / t}});
            } else pr.push_back({r, -over});
            pr.push_back({r, depth});
            const double tip = f.num("tip", 118);
            if (!thr && tip > 1 && tip < 179.9) pr.push_back({0, depth + r / std::tan(tip * M_PI / 360)});
            else pr.push_back({0, depth});
            std::vector<QPointF> pos;
            for (const auto &v : f.p.value(QStringLiteral("pts")).toArray()) pos.push_back({v.toArray().at(0).toDouble(), v.toArray().at(1).toDouble()});
            if (pos.empty()) stop("Deliğin yeri seçilmedi.");
            Body tool;
            int k = 0;
            const Vec3 dn = fr.n * -1;
            for (QPointF q : pos) {
                const Vec3 c = fr.at(q);
                BRepBuilderAPI_MakePolygon mp;
                for (QPointF w : pr) mp.Add(P(c + fr.x * w.x() + dn * w.y()));
                mp.Close();
                const TopoDS_Face face = BRepBuilderAPI_MakeFace(mp.Wire()).Face();
                BRepPrimAPI_MakeRevol mk(face, gp_Ax1(P(c), D(fr.n)));
                Body b;
                b.s = mk.Shape();
                TopTools_IndexedMapOfShape em;
                TopExp::MapShapes(face, TopAbs_EDGE, em);
                for (int j = 1; j <= em.Extent(); ++j) {
                    const TopTools_ListOfShape &g = mk.Generated(em(j));
                    for (TopTools_ListOfShape::Iterator it(g); it.More(); it.Next()) b.names.set(it.Value(), tag + QStringLiteral("h%1k%2").arg(k).arg(j));
                }
                orient(b.s);
                nameRest(b, tag + QStringLiteral("h%1").arg(k));
                tool = k == 0 ? b : apply(tool, b, ModelFeature::NewBody);
                ++k;
            }
            out.tools.push_back({tool, ModelFeature::Cut});
            out.body = apply(in, tool, ModelFeature::Cut);
            break;
        }
        case ModelFeature::Fillet:
        case ModelFeature::Chamfer: {
            needBody();
            const bool fil = f.type == ModelFeature::Fillet;
            const QJsonArray items = f.p.value(QStringLiteral("items")).toArray();
            if (items.isEmpty()) stop("Modelde kenar seçin.");
            std::unique_ptr<BRepFilletAPI_LocalOperation> mk;
            BRepFilletAPI_MakeFillet *mf = nullptr;
            BRepFilletAPI_MakeChamfer *mc = nullptr;
            if (fil) mk.reset(mf = new BRepFilletAPI_MakeFillet(in.s));
            else mk.reset(mc = new BRepFilletAPI_MakeChamfer(in.s));
            int lost = 0, n = 0;
            for (const auto &v : items) {
                const QJsonObject o = v.toObject();
                const double r = o[QStringLiteral("r")].toDouble();
                if (r <= 0) stop(fil ? "Radüs sıfırdan büyük olmalı." : "Pah sıfırdan büyük olmalı.");
                int miss = 0;
                const auto e = findEdges(in, {ModelRef::fromJson(o[QStringLiteral("edge")].toObject())}, miss);
                lost += miss;
                for (const auto &x : e) {
                    if (mk->Contour(x) > 0) continue;  // teğet zincirle zaten alındı
                    if (fil) mf->Add(r, x);
                    else mc->Add(r, x);
                    ++n;
                }
            }
            if (!n) stop("Seçili kenarlar parçada artık yok. Kenarları yeniden seçin.");
            try {
                mk->Build();
            } catch (const Standard_Failure &) { stop(fil ? "Bu radüs bu kenarlara sığmıyor. Küçültmeyi deneyin." : "Bu pah bu kenarlara sığmıyor. Küçültmeyi deneyin."); }
            if (!mk->IsDone()) stop(fil ? "Bu radüs bu kenarlara sığmıyor. Küçültmeyi deneyin." : "Bu pah bu kenarlara sığmıyor. Küçültmeyi deneyin.");
            Body b;
            b.s = mk->Shape();
            if (!BRepCheck_Analyzer(b.s).IsValid()) stop(fil ? "Bu radüs bu kenarlara sığmıyor. Küçültmeyi deneyin." : "Bu pah bu kenarlara sığmıyor. Küçültmeyi deneyin.");
            carry(*mk, in.names, b.s, b.names);
            int k = 0;
            for (int c = 1; c <= mk->NbContours(); ++c)
                for (int e = 1; e <= mk->NbEdges(c); ++e) {
                    const TopTools_ListOfShape &g = mk->Generated(mk->Edge(c, e));
                    for (TopTools_ListOfShape::Iterator it(g); it.More(); it.Next())
                        if (it.Value().ShapeType() == TopAbs_FACE) b.names.set(it.Value(), tag + QStringLiteral("r%1").arg(++k));
                }
            nameRest(b, tag);
            out.body = b;
            if (lost) out.error = QStringLiteral("%1 kenar parçada artık yok, kalanlara uygulandı.").arg(lost);
            break;
        }
        case ModelFeature::Shell: {
            needBody();
            std::vector<TopoDS_Shape> sl;
            solidsOf(in.s, sl);
            if (sl.size() != 1) stop("Kabuk tek gövdede çalışır. Önce Birleştir'i kullanın.");
            TopTools_ListOfShape open;
            for (const auto &r : f.refs("faces")) {
                const TopoDS_Face fc = findFace(in, r);
                if (!fc.IsNull()) open.Append(fc);
            }
            if (open.IsEmpty()) stop("Açık kalacak yüzeyi modelde seçin.");
            const double t = f.num("t", 3);
            if (t <= 0) stop("Et kalınlığı sıfırdan büyük olmalı.");
            BRepOffsetAPI_MakeThickSolid mk;
            try {
                mk.MakeThickSolidByJoin(sl[0], open, f.flag("out") ? t : -t, 1e-4, BRepOffset_Skin, Standard_False, Standard_False, GeomAbs_Intersection);
            } catch (const Standard_Failure &) { stop("Bu et kalınlığı parçaya sığmıyor."); }
            if (!mk.IsDone()) stop("Bu et kalınlığı parçaya sığmıyor.");
            Body b;
            b.s = mk.Shape();
            orient(b.s);
            if (!BRepCheck_Analyzer(b.s).IsValid() || volumeOf(b.s) < 1e-9) stop("Bu et kalınlığı parçaya sığmıyor.");
            carry(mk, in.names, b.s, b.names);
            for (int k = 1; k <= in.names.m.Extent(); ++k) {
                if (in.names.m(k).ShapeType() != TopAbs_FACE) continue;
                const TopTools_ListOfShape &g = mk.Generated(in.names.m(k));
                for (TopTools_ListOfShape::Iterator it(g); it.More(); it.Next()) b.names.set(it.Value(), tag + in.names.n[size_t(k - 1)]);
            }
            nameRest(b, tag);
            out.body = b;
            break;
        }
        case ModelFeature::Draft: {
            needBody();
            const double a = f.num("angle", 1);
            if (std::abs(a) < 1e-6 || std::abs(a) > 60) stop("Eğim açısı 0 ile 60 derece arasında olmalı.");
            BRepOffsetAPI_DraftAngle da(in.s);
            const gp_Dir dir(0, 0, f.flag("rev") ? -1 : 1);
            const gp_Pln neutral(gp_Pnt(0, 0, f.num("z")), gp_Dir(0, 0, 1));
            int n = 0;
            for (const auto &r : f.refs("faces")) {
                const TopoDS_Face fc = findFace(in, r);
                if (fc.IsNull()) continue;
                da.Add(fc, dir, a * M_PI / 180, neutral);
                if (!da.AddDone()) stop("Seçili yüzeylerden birine eğim verilemiyor (yalnız dik duvarlar).");
                ++n;
            }
            if (!n) stop("Eğim verilecek yüzeyleri modelde seçin.");
            da.Build();
            if (!da.IsDone()) stop("Bu eğim bu yüzeylere verilemedi. Açıyı küçültmeyi deneyin.");
            Body b;
            b.s = da.Shape();
            if (!BRepCheck_Analyzer(b.s).IsValid()) stop("Bu eğim bu yüzeylere verilemedi. Açıyı küçültmeyi deneyin.");
            carry(da, in.names, b.s, b.names);
            nameRest(b, tag);
            out.body = b;
            break;
        }
        case ModelFeature::Pattern:
        case ModelFeature::Mirror: {
            needBody();
            std::vector<ToolBody> src;
            const int from = f.integer("src");
            if (from > 0) {
                const int k = m->indexOf(from);
                if (k < 0 || k >= int(i)) stop("Çoğaltılacak adım bulunamadı.");
                src = st[size_t(k)].tools;
                if (src.empty()) stop("Bu adım çoğaltılamaz. Yükselt, Kes, Döndür ya da Delik seçin.");
            } else src.push_back({in, ModelFeature::Add});
            std::vector<gp_Trsf> tr;
            if (f.type == ModelFeature::Mirror) {
                const int pl = f.integer("plane");
                const gp_Dir n(pl == 0, pl == 1, pl == 2);
                gp_Trsf t;
                t.SetMirror(gp_Ax2(gp_Pnt(n.X() * f.num("offset"), n.Y() * f.num("offset"), n.Z() * f.num("offset")), n));
                tr.push_back(t);
            } else if (f.flag("round")) {
                const int n = f.integer("n", 4), ax = f.integer("axis", 2);
                const double tot = f.num("angle", 360);
                if (n < 2 || n > 500) stop("Adet 2 ile 500 arasında olmalı.");
                const double step = std::abs(std::abs(tot) - 360) < 1e-6 ? tot / n : tot / (n - 1);
                for (int k = 1; k < n; ++k) {
                    gp_Trsf t;
                    t.SetRotation(gp_Ax1(gp_Pnt(f.num("cx"), f.num("cy"), f.num("cz")), gp_Dir(ax == 0, ax == 1, ax == 2)), step * k * M_PI / 180);
                    tr.push_back(t);
                }
            } else {
                const int nx = std::max(1, f.integer("nx", 2)), ny = std::max(1, f.integer("ny", 1)), nz = std::max(1, f.integer("nz", 1));
                if (nx * ny * nz < 2) stop("Adet en az 2 olmalı.");
                if (nx * ny * nz > 500) stop("En çok 500 adet yapılabilir.");
                for (int c = 0; c < nz; ++c)
                    for (int b = 0; b < ny; ++b)
                        for (int a = 0; a < nx; ++a) {
                            if (!a && !b && !c) continue;
                            gp_Trsf t;
                            t.SetTranslation(gp_Vec(a * f.num("dx"), b * f.num("dy"), c * f.num("dz")));
                            tr.push_back(t);
                        }
            }
            Body cur = in;
            if (f.type == ModelFeature::Mirror && from == 0 && !f.flag("keep", true)) {
                out.body = moved(in, tr[0], QString());
                break;
            }
            for (const ToolBody &tb : src) {
                // Kopyalar tek seferde uygulanır (ardışık boolean'dan hızlı)
                Body all;
                int k = 0;
                for (const auto &t : tr) {
                    const Body c = moved(tb.b, t, QStringLiteral("'%1").arg(f.id * 1000 + ++k));
                    all = all.s.IsNull() ? c : apply(all, c, ModelFeature::NewBody);
                }
                out.tools.push_back({all, tb.op});
                cur = apply(cur, all, tb.op);
            }
            out.body = cur;
            break;
        }
        case ModelFeature::Combine: {
            needBody();
            std::vector<TopoDS_Shape> sl;
            solidsOf(in.s, sl);
            if (sl.size() < 2) stop("Birleştirecek ikinci gövde yok. Yükselt penceresinde \"Yeni gövde\" ile ayrı gövde yapılır.");
            Body a, b;
            BRep_Builder B;
            TopoDS_Compound c;
            B.MakeCompound(c);
            for (size_t k = 0; k + 1 < sl.size(); ++k) B.Add(c, sl[k]);
            a.s = c;
            b.s = sl.back();
            a.names = b.names = in.names;
            if (op == 0) {
                // hepsi tek seferde
                a.s = sl[0];
                TopoDS_Compound r;
                B.MakeCompound(r);
                for (size_t k = 1; k < sl.size(); ++k) B.Add(r, sl[k]);
                b.s = r;
            }
            out.body = boolean(a, b, op);
            break;
        }
        case ModelFeature::Transform: {
            needBody();
            gp_Trsf t, k;
            const gp_Pnt o(0, 0, 0);
            const double sc = f.num("scale", 100) / 100;
            if (sc <= 0) stop("Ölçek sıfırdan büyük olmalı.");
            t.SetScale(o, sc);
            const double r[3] = {f.num("rx"), f.num("ry"), f.num("rz")};
            for (int a = 0; a < 3; ++a) {
                if (r[a] == 0) continue;
                k = gp_Trsf();
                k.SetRotation(gp_Ax1(o, gp_Dir(a == 0, a == 1, a == 2)), r[a] * M_PI / 180);
                t = k * t;
            }
            k = gp_Trsf();
            k.SetTranslation(gp_Vec(f.num("dx"), f.num("dy"), f.num("dz")));
            out.body = moved(in, k * t, QString());
            break;
        }
        case ModelFeature::Block: {
            const double w = f.num("w", 100), dd = f.num("d", 60), h = f.num("h", 30);
            if (w <= 0 || dd <= 0 || h <= 0) stop("Blok ölçüleri sıfırdan büyük olmalı.");
            const int ref = std::clamp(f.integer("ref", 4), 0, 8);  // 0 sol alt ... 4 orta ... 8 sağ üst
            const double x = f.num("x") - w * (ref % 3) / 2.0, y = f.num("y") - dd * (ref / 3) / 2.0;
            BRepPrimAPI_MakeBox mk(gp_Pnt(x, y, f.num("z")), w, dd, h);
            Body b;
            b.s = mk.Solid();
            b.names.set(mk.BottomFace(), tag + QStringLiteral("s"));
            b.names.set(mk.TopFace(), tag + QStringLiteral("t"));
            b.names.set(mk.LeftFace(), tag + QStringLiteral("y0"));
            b.names.set(mk.RightFace(), tag + QStringLiteral("y1"));
            b.names.set(mk.BackFace(), tag + QStringLiteral("x0"));
            b.names.set(mk.FrontFace(), tag + QStringLiteral("x1"));
            nameRest(b, tag);
            use(b);
            break;
        }
        case ModelFeature::Cylinder: {
            const double r = f.num("dia", 50) / 2, h = f.num("h", 40);
            if (r <= 0 || h <= 0) stop("Silindir ölçüleri sıfırdan büyük olmalı.");
            const int ax = f.integer("axis", 2);
            BRepPrimAPI_MakeCylinder mk(gp_Ax2(gp_Pnt(f.num("x"), f.num("y"), f.num("z")), gp_Dir(ax == 0, ax == 1, ax == 2)), r, h);
            Body b;
            b.s = mk.Solid();
            nameRest(b, tag);
            use(b);
            break;
        }
        case ModelFeature::Import: {
            Body b;
            if (!readStep(qUncompress(QByteArray::fromBase64(f.p.value(QStringLiteral("step")).toString().toLatin1())), b.s)) stop("STEP verisi okunamadı.");
            std::vector<TopoDS_Shape> sl;
            solidsOf(b.s, sl);
            if (sl.empty()) stop("Bu STEP dosyasında katı yok (yalnız yüzey). Üzerinde kesme yapılamaz.");
            nameRest(b, tag);
            use(b);
            break;
        }
        case ModelFeature::RemoveFaces: {
            needBody();
            BRepAlgoAPI_Defeaturing mk;
            mk.SetShape(in.s);
            int n = 0;
            for (const auto &r : f.refs("faces")) {
                const TopoDS_Face fc = findFace(in, r);
                if (fc.IsNull()) continue;
                mk.AddFaceToRemove(fc);
                ++n;
            }
            if (!n) stop("Kapatılacak deliğin ya da silinecek yüzeyin üstüne tıklayın.");
            mk.SetRunParallel(Standard_True);
            mk.Build();
            const double v0 = volumeOf(in.s), v1 = mk.IsDone() ? volumeOf(mk.Shape()) : v0;
            if (!mk.IsDone() || mk.HasErrors() || std::abs(v1 - v0) < 1e-9 * std::max(1.0, v0)) stop("Bu yüzeyler kapatılamadı. Deliğin / cebin bütün yüzeylerini seçin.");
            Body b;
            b.s = mk.Shape();
            carry(mk, in.names, b.s, b.names);
            nameRest(b, tag);
            out.body = b;
            break;
        }
        case ModelFeature::Mold: {
            needBody();
            const double k = 1 + f.num("shrink") / 100;
            if (k < 0.5 || k > 1.5) stop("Çekme payı %50'den küçük olmalı.");
            for (const char *n : {"mx", "my", "up", "dn"})
                if (f.num(n, 30) <= 0) stop("Blok payları sıfırdan büyük olmalı.");
            gp_Trsf t;
            t.SetScale(gp_Pnt(0, 0, 0), k);
            const Body part = std::abs(k - 1) > 1e-12 ? moved(in, t, QString()) : in;
            const double z = f.num("z") * k;
            SlideOptions so;
            so.on = f.flag("slide");
            so.toParting = f.flag("slp", true);
            so.margin = f.num("slm", 5);
            so.angle = f.num("sla", 5);
            if (so.on && (so.margin < 0.5 || so.angle < 0 || so.angle > 30)) stop("Yan maçada kenar payı en az 0,5 mm, yan yüz açısı 0 ile 30 derece arasında olmalı.");
            MoldHalves m = splitMold(part, z, f.num("mx", 30), f.num("my", 30), f.num("up", 30), f.num("dn", 30), so);
            nameRest(m.up, tag + QStringLiteral("u"));
            nameRest(m.low, tag + QStringLiteral("a"));
            int show = f.integer("out");
            if (m.up.s.IsNull() || m.low.s.IsNull()) stop("Kalıp blokları oluşturulamadı.");
            if (show == 4 && m.slides.empty()) stop("Bu parçada yandan çıkarılacak ters açılı yer bulunmadı.");
            const bool flip = f.flag("flip");
            if (show == 1 && flip) {  // bölme yüzeyi üste bakar, yüksekliği değişmez
                Bnd_Box b;
                BRepBndLib::Add(m.up.s, b);
                double x0, y0, z0, x1, y1, z1;
                b.Get(x0, y0, z0, x1, y1, z1);
                gp_Trsf r;
                r.SetRotation(gp_Ax1(gp_Pnt(0, (y0 + y1) / 2, z), gp_Dir(1, 0, 0)), M_PI);
                m.up = moved(m.up, r, QString());
            }
            if (show == 0) {
                gp_Trsf r;
                r.SetTranslation(gp_Vec(0, 0, std::max(0.0, f.num("gap", 60))));
                m.up = moved(m.up, r, QString());
            }
            Body side;
            QStringList way;
            double row = 0;
            int no = 0;
            for (Slide &q : m.slides) {
                ++no;
                nameRest(q.b, tag + QStringLiteral("m%1").arg(no));
                static const char *dn[] = {"X+", "X-", "Y+", "Y-"};
                way << QStringLiteral("%1 yönünde %2 mm").arg(QLatin1String(dn[q.dir])).arg(std::ceil(q.stroke + 1.99), 0, 'f', 0);
                gp_Trsf r;
                if (show == 0) r.SetTranslation(V(slideDir(q.dir) * (q.stroke + 25)));
                Body b = moved(q.b, r, QString());
                if (show == 4 && flip) {  // işlenecek yüzü üste bakar, maçalar yan yana durur
                    const Vec3 d = slideDir(q.dir);
                    r = gp_Trsf();
                    r.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), D(d.cross({0, 0, -1}))), M_PI / 2);
                    b = moved(b, r, QString());
                    Bnd_Box bb;
                    bb.SetGap(0);
                    BRepBndLib::AddOptimal(b.s, bb, Standard_False, Standard_False);
                    double x0, y0, z0, x1, y1, z1;
                    bb.Get(x0, y0, z0, x1, y1, z1);
                    r = gp_Trsf();
                    r.SetTranslation(gp_Vec(row - x0, -(y0 + y1) / 2, -z1));
                    b = moved(b, r, QString());
                    row += x1 - x0 + 20;
                }
                side = side.s.IsNull() ? b : apply(side, b, ModelFeature::NewBody);
            }
            if (show == 1) out.body = m.up;
            else if (show == 2) out.body = m.low;
            else if (show == 4) out.body = side;
            else {
                out.body = apply(m.low, m.up, ModelFeature::NewBody);
                if (!side.s.IsNull()) out.body = apply(out.body, side, ModelFeature::NewBody);
            }
            if (!way.isEmpty()) out.info = QStringLiteral("%1 yan maça. Parçadan kurtulması için açılma: %2.").arg(way.size()).arg(way.join(QStringLiteral(", ")));
            if (m.undercut > 1)
                out.note = QStringLiteral("Parçanın %1 mm² yüzeyi kalıptan düz çıkmıyor (ters açı). %2").arg(m.undercut, 0, 'f', 0)
                               .arg(so.on ? QStringLiteral("Yan maçayla da çıkmayan yer var: eğik itici ya da parçada değişiklik gerekir.") : QStringLiteral("Yan maça çıkar'ı açın. Yerini Çıkma kontrolü gösterir."));
            break;
        }
        case ModelFeature::Standard: {
            needBody();
            Frame fr;
            if (!frameFor(f, in, fr)) stop("Elemanın bağlı olduğu yüzey artık yok. Yüzeyi yeniden seçin.");
            std::vector<QPointF> pos;
            for (const auto &v : f.p.value(QStringLiteral("pts")).toArray()) pos.push_back({v.toArray().at(0).toDouble(), v.toArray().at(1).toDouble()});
            if (pos.empty()) stop("Elemanın yeri seçilmedi.");
            moldparts::Spec sp;
            sp.kind = moldparts::Kind(std::clamp(f.integer("kind"), 0, int(moldparts::KindCount) - 1));
            sp.s.d = f.num("d", 20), sp.s.fit = f.num("fit"), sp.s.head = f.num("head"), sp.s.headH = f.num("headH");
            sp.plate = f.num("plate", 40), sp.length = f.num("len", 60), sp.seal = f.num("seal", 20), sp.play = f.num("play", 0.5), sp.away = f.num("away");
            const Vec3 dn = fr.n * -1;
            const int what = f.integer("what");
            Body holes, parts;
            int k = 0;
            for (QPointF q : pos) {
                const Vec3 c = fr.at(q);
                if (sp.kind == moldparts::Ejector) {  // bloğun o yerdeki kalınlığı: pimin ucu kalıp yüzeyinde biter
                    IntCurvesFace_ShapeIntersector is;
                    is.Load(in.s, 1e-6);
                    is.Perform(gp_Lin(P(c + dn * 0.01), D(dn)), 0, diagonal(in.s) + 10);
                    sp.depth = 0;
                    for (int j = 1; is.IsDone() && j <= is.NbPnt(); ++j)
                        if (is.WParameter(j) > 0.05 && (sp.depth == 0 || is.WParameter(j) + 0.01 < sp.depth)) sp.depth = is.WParameter(j) + 0.01;
                }
                const moldparts::Shape sh = moldparts::shape(sp);
                if (!sh.error.isEmpty()) throw Err{sh.error};
                const auto turn = [&](const std::vector<QPointF> &pr, const QString &nm) {
                    BRepBuilderAPI_MakePolygon mp;
                    for (QPointF w : pr) mp.Add(P(c + fr.x * w.x() + dn * w.y()));
                    mp.Close();
                    BRepPrimAPI_MakeRevol mk(BRepBuilderAPI_MakeFace(mp.Wire()).Face(), gp_Ax1(P(c), D(fr.n)));
                    Body b;
                    b.s = mk.Shape();
                    orient(b.s);
                    nameRest(b, tag + nm + QString::number(k));
                    return b;
                };
                const Body h = turn(sh.hole, QStringLiteral("h"));
                Body e = turn(sh.body, QStringLiteral("e"));
                if (sh.bore > 0) {
                    const double r = sh.bore / 2, end = sp.plate + 1;
                    e = boolean(e, turn({{0, -1}, {r, -1}, {r, end}, {0, end}}, QStringLiteral("b")), 1);
                }
                if (sh.hex > 0) {
                    BRepBuilderAPI_MakePolygon mp;
                    for (int j = 0; j < 6; ++j) {
                        const double a = j * M_PI / 3, r = sh.hex / std::sqrt(3.0);
                        mp.Add(P(c + fr.x * (r * std::cos(a)) + fr.y * (r * std::sin(a)) + dn * (sh.hexTop - 1)));
                    }
                    mp.Close();
                    Body x;
                    x.s = BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(mp.Wire()).Face(), V(dn * (sh.hexT + 1))).Shape();
                    orient(x.s);
                    nameRest(x, tag + QStringLiteral("x%1").arg(k));
                    e = boolean(e, x, 1);
                }
                holes = k == 0 ? h : apply(holes, h, ModelFeature::NewBody);
                parts = k == 0 ? e : apply(parts, e, ModelFeature::NewBody);
                out.info = QStringLiteral("%1 %2. Delik %3.").arg(moldparts::kindName(sp.kind), moldparts::standard(sp.kind), sh.fit);
                ++k;
            }
            if (what != 2) {
                out.tools.push_back({holes, ModelFeature::Cut});
                out.body = apply(in, holes, ModelFeature::Cut);
            }
            if (what != 1) {
                out.tools.push_back({parts, ModelFeature::NewBody});
                out.body = apply(out.body, parts, ModelFeature::NewBody);
            }
            break;
        }
        case ModelFeature::Gear: {
            const gear::Outline g = gear::outline(gearSpec(f));
            if (!g.error.isEmpty()) throw Err{g.error};
            const double w = f.num("width", 20), bore = f.flag("inner") ? 0 : f.num("bore");
            if (w <= 0) stop("Dişli genişliği sıfırdan büyük olmalı.");
            const lathe::KeySize key = bore > 0 && f.flag("key") ? lathe::keyForBore(bore) : lathe::KeySize();
            if (f.flag("key") && bore > 0 && key.width <= 0) stop("Bu delik çapı için standart kama yok (Ø6 ile Ø110 arası).");
            if (bore / 2 + key.depth > g.root / 2 - 0.5) stop("Delik diş dibine çok yakın. Delik çapını küçültün.");
            const auto edge = [](const std::vector<QPointF> &p, bool arc) {
                const auto q = [](QPointF a) { return gp_Pnt(a.x(), a.y(), 0); };
                if (arc) return BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(q(p[0]), q(p[1]), q(p[2])).Value()).Edge();
                Handle(TColgp_HArray1OfPnt) a = new TColgp_HArray1OfPnt(1, int(p.size()));
                for (size_t i = 0; i < p.size(); ++i) a->SetValue(int(i) + 1, q(p[i]));
                GeomAPI_Interpolate in(a, Standard_False, 1e-7);
                in.Perform();
                if (!in.IsDone()) stop("Diş eğrisi oluşturulamadı.");
                return BRepBuilderAPI_MakeEdge(in.Curve()).Edge();
            };
            BRepBuilderAPI_MakeWire mw;
            for (const gear::Seg &s : g.segs) mw.Add(edge(s.pts, s.arc));
            if (!mw.IsDone()) stop("Diş çizgisi kapanmadı.");
            BRepBuilderAPI_MakeFace mf(gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), mw.Wire(), Standard_True);
            BRepPrimAPI_MakePrism mk(mf.Face(), gp_Vec(0, 0, w));
            Body b;
            b.s = mk.Shape();
            orient(b.s);
            nameRest(b, tag);
            if (bore > 0) {
                Body h;
                h.s = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, -1), gp_Dir(0, 0, 1)), bore / 2, w + 2).Shape();
                nameRest(h, tag + QStringLiteral("d"));
                if (key.width > 0) {
                    Body x;
                    x.s = BRepPrimAPI_MakeBox(gp_Pnt(-key.width / 2, 0, -1), key.width, bore / 2 + key.depth, w + 2).Shape();
                    nameRest(x, tag + QStringLiteral("k"));
                    h = boolean(h, x, 0);
                }
                b = boolean(b, h, 1);
                out.info = key.width > 0 ? QStringLiteral("Kama kanalı %1 x %2 mm (DIN 6885). ").arg(key.width).arg(key.depth) : QString();
            }
            gp_Trsf t, r;
            t.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)), f.num("phase") * M_PI / 180);
            const int ax = f.integer("axis", 2);
            if (ax == 0) r.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 1, 0)), M_PI / 2);
            if (ax == 1) r.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(1, 0, 0)), -M_PI / 2);
            t = r * t;
            r = gp_Trsf();
            r.SetTranslation(gp_Vec(f.num("x"), f.num("y"), f.num("z")));
            use(moved(b, r * t, QString()));
            const auto mm = [](double v) { return QString::number(v, 'f', 3); };
            out.info += QStringLiteral("Bölüm dairesi Ø%1, diş ucu Ø%2, diş dibi Ø%3.").arg(mm(g.pitch), mm(f.flag("inner") ? g.root : g.tip), mm(f.flag("inner") ? g.tip : g.root));
            if (g.span > 0) out.info += QStringLiteral(" Kontrol: %1 diş üstünden %2 mm.").arg(g.span).arg(mm(g.w));
            if (g.undercut && !f.flag("inner")) out.info += QStringLiteral(" Diş sayısı az: diş dibi oyuluyor.");
            break;
        }
        case ModelFeature::Electrode: {
            needBody();
            std::set<QString> keys;
            Bnd_Box bb;
            bb.SetGap(0);
            for (const ModelRef &r : f.refs("faces")) {
                const TopoDS_Face fc = findFace(in, r);
                if (fc.IsNull()) continue;
                keys.insert(in.names.get(fc));
                BRepBndLib::AddOptimal(fc, bb, Standard_False, Standard_False);
            }
            if (keys.empty()) stop("Elektrotun işleyeceği cebin içine tıklayın.");
            double x0, y0, z0, x1, y1, z1;
            bb.Get(x0, y0, z0, x1, y1, z1);
            const double side = std::max(0.0, f.num("side")), ext = f.num("ext", 5), bm = f.num("bm", 5), bh = f.num("bh", 15);
            x0 -= side, x1 += side, y0 -= side, y1 += side;
            if (x1 - x0 < 0.05 || y1 - y0 < 0.05 || z1 - z0 < 0.01) stop("Seçilen yüzeyler tek başına bir hacim çevirmiyor. Cebin tabanını ve duvarlarını birlikte seçin ya da Yana taşma verin.");
            if (ext <= 0) stop("Uzatma sıfırdan büyük olmalı: taban parçaya değmemeli.");
            const bool plate = f.flag("base", true);
            if (plate && (bm < 0 || bh <= 0)) stop("Taban yüksekliği sıfırdan büyük olmalı.");
            // ---- Boşluğun dolusu ----
            Body box;
            // Kutu yanlardan ve alttan biraz büyük: elektrotun yüzeyleri kutudan değil cepten gelsin
            const double lap = 0.02;
            BRepPrimAPI_MakeBox mb(gp_Pnt(x0 - lap, y0 - lap, z0 - lap), gp_Pnt(x1 + lap, y1 + lap, z1));
            box.s = mb.Solid();
            nameRest(box, tag + QStringLiteral("k"));
            const Body fill = boolean(box, in, 1);
            std::vector<TopoDS_Shape> sl;
            solidsOf(fill.s, sl);
            const double defl = std::clamp(diagonal(in.s) * 1e-4, 0.005, 0.05);
            const draft::Columns col(meshOf(in.s, defl), {0, 0, 1});
            double hit = 0, all = 0;
            std::vector<Body> pieces;
            for (const TopoDS_Shape &s : sl) {
                Body p;
                p.s = s;
                bool mine = false;
                for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) mine = mine || keys.count(fill.names.get(ex.Current()));
                if (!mine) continue;
                for (const Triangle &t : meshOf(s, defl).triangles) {
                    const QVector3D c = (t.v[0] + t.v[1] + t.v[2]) / 3 - t.normal * float(3 * defl);
                    const double a = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length() / 2;
                    all += a;
                    if (col.blocked({c.x(), c.y(), c.z()}, 1)) hit += a;
                }
                pieces.push_back(std::move(p));
            }
            if (pieces.empty()) stop("Seçilen yerde elektrotun gireceği boşluk yok.");
            if (hit > std::max(0.5, 0.01 * all)) stop("Seçilen yerin üstü kapalı, elektrot yukarıdan giremez. Parçayı Taşı, ölçekle ile çevirip yeniden seçin.");
            // ---- Boşluk verilmiş uçlar, uzatma ve taban ----
            const int which = f.integer("which"), show = f.integer("out");
            bool failed = false;
            const double zb = z1 + ext, cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
            const auto make = [&](double gap, const QString &nm) {
                Body r;
                for (const Body &p : pieces) {
                    Body e = p;
                    double top = z1;
                    const auto topsOf = [&](const Body &b) {
                        std::vector<TopoDS_Face> t;
                        for (TopExp_Explorer ex(b.s, TopAbs_FACE); ex.More(); ex.Next()) {
                            const ModelFace i = faceInfo(TopoDS::Face(ex.Current()));
                            if (i.kind == ModelFace::Plane && i.normal.z > 0.9999 && std::abs(i.center.z - top) < 1e-4) t.push_back(TopoDS::Face(ex.Current()));
                        }
                        if (t.empty()) stop("Elektrotun üstü bulunamadı.");
                        return t;
                    };
                    if (gap > 1e-6) {
                        const Body q = shrunk(p, gap);
                        if (q.s.IsNull()) failed = true;
                        else e = q, top = z1 - gap;
                    }
                    // Üst yüzleri yukarı uzat
                    for (const TopoDS_Face &t : topsOf(e)) {
                        Body u;
                        u.s = BRepPrimAPI_MakePrism(t, gp_Vec(0, 0, zb - top)).Shape();
                        orient(u.s);
                        e = boolean(e, u, 0);
                    }
                    r = r.s.IsNull() ? e : apply(r, e, ModelFeature::NewBody);
                }
                if (plate) {
                    // Köşesi kesik taban: elektrot tezgaha ters bağlanmasın (parçada X- Y- köşesi)
                    const double a = x0 - bm, b = x1 + bm, c = y0 - bm, d2 = y1 + bm, k = std::min({5.0, (b - a) / 4, (d2 - c) / 4});
                    BRepBuilderAPI_MakePolygon mp;
                    for (const auto &q : {gp_Pnt(a + k, c, zb), gp_Pnt(b, c, zb), gp_Pnt(b, d2, zb), gp_Pnt(a, d2, zb), gp_Pnt(a, c + k, zb)}) mp.Add(q);
                    mp.Close();
                    Body t;
                    t.s = BRepPrimAPI_MakePrism(BRepBuilderAPI_MakeFace(mp.Wire()).Face(), gp_Vec(0, 0, bh)).Shape();
                    orient(t.s);
                    r = boolean(t, r, 0);
                }
                r.names = Names();
                nameRest(r, tag + nm);
                return r;
            };
            const double gf = f.num("fin", 0.1), gr = f.num("rough", 0.25);
            if (gf < 0 || gr < 0 || gf > 2 || gr > 2) stop("Boşluk 0 ile 2 mm arasında olmalı (tek yönde).");
            std::vector<std::pair<Body, double>> made;
            if (which != 1) made.push_back({make(gf, QStringLiteral("f")), gf});
            if (which != 0 && (show == 1 || which == 1)) made.push_back({make(gr, QStringLiteral("r")), gr});
            bool crash = false;
            try {
                const Body hitBody = boolean(made[0].first, in, 2);
                crash = volumeOf(hitBody.s) > 0.01;
            } catch (const Err &) {}
            if (show == 0) {
                gp_Trsf t;
                t.SetTranslation(gp_Vec(0, 0, (z1 - z0) + 20));
                out.body = apply(in, moved(made[0].first, t, QString()), ModelFeature::NewBody);
            } else {
                out.body = Body();
                double row = 0;
                for (const auto &m2 : made) {  // merkezi X0 Y0, taban altı Z0, işleyen yüz üstte
                    gp_Trsf t, r;
                    t.SetTranslation(gp_Vec(-cx, -cy, -(plate ? zb + bh : zb)));
                    r.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(1, 0, 0)), M_PI);
                    gp_Trsf s;
                    s.SetTranslation(gp_Vec(row, 0, 0));
                    const Body b = moved(m2.first, s * r * t, QString());
                    out.body = out.body.s.IsNull() ? b : apply(out.body, b, ModelFeature::NewBody);
                    row += x1 - x0 + 2 * (plate ? bm : 0) + 20;
                }
            }
            const auto mm = [](double v) { return QString::number(v, 'f', 2); };
            out.info = QStringLiteral("Tezgahta (parça sıfırına göre): elektrot ortası X%1 Y%2, cebin dibi Z%3. ").arg(mm(cx), mm(cy), mm(z0));
            out.info += plate ? QStringLiteral("Tabanın parçaya bakan yüzü tam derinlikte Z%1. Kesik köşe parçada X- Y- tarafı.").arg(mm(zb)) : QStringLiteral("Uzatmanın ucu tam derinlikte Z%1.").arg(mm(zb));
            if (crash) out.note = QStringLiteral("Taban ya da uzatma parçaya çarpıyor. Uzatmayı büyütün ya da taban payını küçültün.");
            else if (failed) out.note = QStringLiteral("Boşluk bu şekle verilemedi (köşe radüsü boşluktan küçük olabilir). Elektrot tam ölçüde çizildi: frezede yüzeye payı eksi boşluk kadar yazın.");
            break;
        }
        case ModelFeature::TypeCount: break;
        }
    }
};

SolidModel::SolidModel() : d(std::make_unique<Impl>()) { d->m = this; }
SolidModel::~SolidModel() = default;
bool SolidModel::available() { return true; }
bool SolidModel::hasSolid() const { return !d->result.s.IsNull(); }
const void *SolidModel::occtShape() const { return d->result.s.IsNull() ? nullptr : &d->result.s; }

double SolidModel::suggestedSplit() const {
    if (d->result.s.IsNull()) return 0;
    const Bounds b = exactBounds();
    const double z0 = b.min.z(), z1 = b.max.z();
    // Kesitin sınır kutusu: düzlemin hemen altında ya da üstünde, büyük olanı
    const auto size = [&](double z) {
        double best = 0;
        for (double c : {z - 0.02, z + 0.02}) {
            Bounds k;
            for (const Triangle &t : m_mesh.triangles)
                for (int i = 0; i < 3; ++i) {
                    const QVector3D &p = t.v[i], &q = t.v[(i + 1) % 3];
                    if ((p.z() > c) != (q.z() > c)) k.expand(p + (q - p) * float((c - p.z()) / (q.z() - p.z())));
                }
            if (k.valid) best = std::max(best, double(k.size().x()) + k.size().y());
        }
        return best;
    };
    double at = z0, top = 0;
    try {
        for (double z : levelsOf(d->result.s))
            if (z > z0 - 1e-3 && z < z1 + 1e-3)
                if (const double s = size(z); s > top + 0.05) top = s, at = z;
    } catch (const Standard_Failure &) {
    }
    // Eğri yüzeyde en geniş yer iki düzlem arasındadır: tepedeki örneklerin ortası
    std::vector<std::pair<double, double>> c;
    double most = 0;
    for (int i = 1; i < 80; ++i) {
        const double z = z0 + (z1 - z0) * i / 80;
        c.push_back({z, size(z)});
        most = std::max(most, c.back().second);
    }
    if (most > top + 0.1) {
        double sum = 0;
        int n = 0;
        for (const auto &k : c)
            if (k.second > most * 0.998) sum += k.first, ++n;
        at = std::round(sum / n * 100) / 100;
    }
    return std::round(at * 1e4) / 1e4;
}

Bounds SolidModel::exactBounds() const {
    if (m_exact.valid || d->result.s.IsNull()) return m_exact;
    m_exact = m_mesh.bounds();
    if (m_faces.size() > 600) return m_exact;  // çok yüzeyli parçada uzun sürer
    try {
        Bnd_Box b;
        b.SetGap(0);
        BRepBndLib::AddOptimal(d->result.s, b, Standard_False, Standard_False);
        if (!b.IsVoid()) {
            double x0, y0, z0, x1, y1, z1;
            b.Get(x0, y0, z0, x1, y1, z1);
            m_exact.min = QVector3D(float(x0), float(y0), float(z0));
            m_exact.max = QVector3D(float(x1), float(y1), float(z1));
        }
    } catch (const Standard_Failure &) {
    }
    return m_exact;
}

bool SolidModel::rebuild() {
    errors.clear();
    notes.clear();
    infos.clear();
    const size_t n = upTo >= 0 ? std::min(features.size(), size_t(upTo) + 1) : roll >= 0 ? std::min(features.size(), size_t(roll)) : features.size();
    QByteArray h;
    std::vector<State> old;
    old.swap(d->st);
    d->st.reserve(features.size());
    bool same = true;
    for (size_t i = 0; i < n; ++i) {
        const ModelFeature &f = features[i];
        QJsonObject j = f.toJson();
        j.remove(QStringLiteral("name"));
        h = QCryptographicHash::hash(h + QJsonDocument(j).toJson(QJsonDocument::Compact), QCryptographicHash::Sha1);
        if (same && i < old.size() && old[i].hash == h) {
            d->st.push_back(std::move(old[i]));
        } else {
            same = false;
            State s;
            s.hash = h;
            const Body in = i > 0 ? d->st[i - 1].body : Body();
            s.body = in;
            if (!f.off) {
                try {
                    d->build(i, in, s);
                } catch (const Err &e) {
                    s.error = e.msg;
                    s.body = in;
                    s.tools.clear();
                } catch (const Standard_Failure &) {
                    s.error = QStringLiteral("Bu ölçülerle kurulamadı.");
                    s.body = in;
                    s.tools.clear();
                }
            }
            d->st.push_back(std::move(s));
        }
        if (!d->st.back().error.isEmpty()) errors[f.id] = d->st.back().error;
        if (!d->st.back().note.isEmpty()) notes[f.id] = d->st.back().note;
        if (!d->st.back().info.isEmpty()) infos[f.id] = d->st.back().info;
    }
    d->result = n > 0 ? d->st[n - 1].body : Body();

    // ---- Ekran için üçgenler, yüzeyler, kenarlar ----
    m_mesh = Mesh();
    m_faces.clear();
    m_edges.clear();
    d->faceMap.Clear();
    d->edgeMap.Clear();
    m_volume = m_area = 0;
    m_exact = Bounds();
    m_bodies = 0;
    const TopoDS_Shape &s = d->result.s;
    if (s.IsNull()) return errors.empty();
    try {
        std::vector<TopoDS_Shape> sl;
        solidsOf(s, sl);
        m_bodies = int(sl.size());
        m_volume = volumeOf(s);
        GProp_GProps g;
        BRepGProp::SurfaceProperties(s, g);
        m_area = g.Mass();
        const double defl = std::clamp(diagonal(s) * 2e-4, 0.005, 0.01);  // ekranda en çok 0,01 mm sapma; ölçü ve hesap gerçek yüzeyden
        BRepMesh_IncrementalMesh mesher(s, defl, Standard_False, 0.18, Standard_True);
        TopExp::MapShapes(s, TopAbs_FACE, d->faceMap);
        for (int i = 1; i <= d->faceMap.Extent(); ++i) {
            const TopoDS_Face fc = TopoDS::Face(d->faceMap(i));
            ModelFace fi = faceInfo(fc);
            fi.ref.key = d->result.names.get(fc);
            m_faces.push_back(fi);
            TopLoc_Location loc;
            const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(fc, loc);
            if (tri.IsNull()) continue;
            const gp_Trsf tr = loc.Transformation();
            const bool rev = fc.Orientation() == TopAbs_REVERSED;
            BRepAdaptor_Surface sf(fc);
            const bool uv = tri->HasUVNodes() && fi.kind != ModelFace::Plane;
            std::vector<QVector3D> nn(size_t(tri->NbNodes()));
            std::vector<QVector3D> pp(size_t(tri->NbNodes()));
            for (int k = 1; k <= tri->NbNodes(); ++k) {
                gp_Pnt p = tri->Node(k);
                p.Transform(tr);
                pp[size_t(k - 1)] = QVector3D(float(p.X()), float(p.Y()), float(p.Z()));
                if (uv) {
                    const gp_Pnt2d q = tri->UVNode(k);
                    gp_Pnt a;
                    gp_Vec du, dv;
                    sf.D1(q.X(), q.Y(), a, du, dv);
                    gp_Vec c = du.Crossed(dv);
                    if (c.Magnitude() > 1e-12) {
                        c.Normalize();
                        if (rev) c.Reverse();
                        nn[size_t(k - 1)] = QVector3D(float(c.X()), float(c.Y()), float(c.Z()));
                    }
                }
            }
            for (int k = 1; k <= tri->NbTriangles(); ++k) {
                int a, b, c;
                tri->Triangle(k).Get(a, b, c);
                if (rev) std::swap(b, c);
                Triangle t;
                const int ix[3] = {a, b, c};
                for (int q = 0; q < 3; ++q) t.v[q] = pp[size_t(ix[q] - 1)];
                const QVector3D cr = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
                if (cr.lengthSquared() <= 0) continue;
                t.normal = cr.normalized();
                t.face = i - 1;
                m_mesh.triangles.push_back(t);
                for (int q = 0; q < 3; ++q) {
                    const QVector3D &v = nn[size_t(ix[q] - 1)];
                    m_mesh.vnormals.push_back(v.isNull() ? t.normal : v);
                }
            }
        }
        TopTools_IndexedDataMapOfShapeListOfShape ef;
        TopExp::MapShapesAndAncestors(s, TopAbs_EDGE, TopAbs_FACE, ef);
        for (int i = 1; i <= ef.Extent(); ++i) {
            const TopoDS_Edge e = TopoDS::Edge(ef.FindKey(i));
            if (BRep_Tool::Degenerated(e)) continue;
            ModelEdge me;
            for (TopTools_ListOfShape::Iterator it(ef(i)); it.More(); it.Next()) {
                const int k = d->faceMap.FindIndex(it.Value()) - 1;
                if (me.f1 < 0) me.f1 = k;
                else if (me.f2 < 0 && k != me.f1) me.f2 = k;
            }
            if (me.f2 < 0) continue;  // silindirin dikiş çizgisi: kullanıcı için kenar değil
            BRepAdaptor_Curve c(e);
            Impl::edgeFacts(e, me.ref.p, me.length);
            me.ref.size = me.length;
            me.ref.key = Impl::edgeKey(ef, e, d->result.names);
            me.closed = c.IsClosed();
            const double u0 = c.FirstParameter(), u1 = c.LastParameter();
            if (c.GetType() == GeomAbs_Line) {
                me.kind = ModelEdge::Line;
                me.dir = U(c.Line().Direction());
                me.pts = {U(c.Value(u0)).q(), U(c.Value(u1)).q()};
            } else {
                if (c.GetType() == GeomAbs_Circle) {
                    me.kind = ModelEdge::Circle;
                    me.center = U(c.Circle().Location());
                    me.dir = U(c.Circle().Axis().Direction());
                    me.radius = c.Circle().Radius();
                }
                GCPnts_QuasiUniformDeflection q(c, defl * 0.6);
                if (q.IsDone() && q.NbPoints() > 1)
                    for (int k = 1; k <= q.NbPoints(); ++k) me.pts.push_back(U(q.Value(k)).q());
                else
                    for (int k = 0; k <= 32; ++k) me.pts.push_back(U(c.Value(u0 + (u1 - u0) * k / 32)).q());
            }
            d->edgeMap.Add(e);
            m_edges.push_back(std::move(me));
        }
    } catch (const Standard_Failure &) {
        if (!features.empty()) errors[features[n - 1].id] = QStringLiteral("Parça ekranda gösterilemedi.");
    }
    return errors.empty();
}

int SolidModel::faceIndex(const ModelRef &r) const {
    if (d->result.s.IsNull()) return -1;
    const TopoDS_Face f = Impl::findFace(d->result, r);
    return f.IsNull() ? -1 : d->faceMap.FindIndex(f) - 1;
}
int SolidModel::edgeIndex(const ModelRef &r) const {
    if (d->result.s.IsNull()) return -1;
    int miss = 0;
    const auto e = Impl::findEdges(d->result, {r}, miss);
    return e.empty() ? -1 : d->edgeMap.FindIndex(e[0]) - 1;
}

std::vector<int> SolidModel::pocketFaces(int face) const {
    std::vector<int> o{face};
    if (face < 0 || face >= int(m_faces.size())) return {};
    // Kenar, büyük yüzeyin iç halkasındaysa orası cebin ağzıdır: orada durulur
    auto inner = [&](int f, const TopoDS_Shape &e) {
        const TopoDS_Face fc = TopoDS::Face(d->faceMap(f + 1));
        const TopoDS_Wire ow = BRepTools::OuterWire(fc);
        for (TopExp_Explorer w(fc, TopAbs_WIRE); w.More(); w.Next()) {
            if (w.Current().IsSame(ow)) continue;
            for (TopExp_Explorer x(w.Current(), TopAbs_EDGE); x.More(); x.Next())
                if (x.Current().IsSame(e)) return true;
        }
        return false;
    };
    for (size_t i = 0; i < o.size(); ++i)
        for (size_t k = 0; k < m_edges.size(); ++k) {
            const ModelEdge &e = m_edges[k];
            if (e.f1 != o[i] && e.f2 != o[i]) continue;
            const int g = e.f1 == o[i] ? e.f2 : e.f1;
            if (std::find(o.begin(), o.end(), g) != o.end() || inner(g, d->edgeMap(int(k) + 1))) continue;
            o.push_back(g);
            if (o.size() > 60 || o.size() + 1 >= m_faces.size()) return {face};  // dış yüzeye taştı: yalnız tıklanan
        }
    return o;
}

double SolidModel::distance(const ModelRef &a, bool af, const ModelRef &b, bool bf) const {
    const int i = af ? faceIndex(a) : edgeIndex(a), j = bf ? faceIndex(b) : edgeIndex(b);
    if (i < 0 || j < 0) return -1;
    try {
        // Karşılıklı düz yüzeylerde düzlemler arası, eş eksenli deliklerde eksenler arası uzaklık daha anlamlı
        BRepExtrema_DistShapeShape ds(af ? d->faceMap(i + 1) : d->edgeMap(i + 1), bf ? d->faceMap(j + 1) : d->edgeMap(j + 1));
        return ds.IsDone() ? ds.Value() : -1;
    } catch (const Standard_Failure &) { return -1; }
}

std::vector<SketchRegion> SolidModel::regions(const Sketch &s) const {
    std::vector<SketchRegion> o;
    for (const auto &r : d->regions(s)) o.push_back(r.info);
    return o;
}

bool SolidModel::frame(const ModelFeature &f, Frame &out) const {
    const int i = indexOf(f.id);
    const Body empty;
    // Listede olmayan (yeni) ya da henüz kurulmamış adım: şimdiki parçaya göre
    const Body *b = &d->result;
    if (i == 0) b = &empty;
    else if (i > 0 && i <= int(d->st.size())) b = &d->st[size_t(i - 1)].body;
    return d->frameFor(f, *b, out);
}

std::vector<QVector3D> SolidModel::curve(int id) const {
    const int i = indexOf(id);
    return i >= 0 && i < int(d->st.size()) ? d->st[size_t(i)].curvePts : std::vector<QVector3D>();
}

bool SolidModel::saveStep(const QString &path, QString *error) const {
    auto bad = [&](const QString &m) {
        if (error) *error = m;
        return false;
    };
    if (d->result.s.IsNull()) return bad(QStringLiteral("Kaydedilecek parça yok."));
    try {
        Interface_Static::SetCVal("write.step.unit", "MM");
        std::vector<TopoDS_Shape> sl;
        solidsOf(d->result.s, sl);
        STEPControl_Writer w;
        for (const auto &s : sl) w.Transfer(s, STEPControl_AsIs);
        if (w.Write(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()).toUtf8().constData()) != IFSelect_RetDone) return bad(QStringLiteral("STEP yazılamadı: %1").arg(path));
    } catch (const Standard_Failure &) { return bad(QStringLiteral("STEP yazılamadı: %1").arg(path)); }
    return true;
}
#else
struct SolidModel::Impl {};
SolidModel::SolidModel() : d(std::make_unique<Impl>()) {}
SolidModel::~SolidModel() = default;
bool SolidModel::available() { return false; }
bool SolidModel::hasSolid() const { return false; }
const void *SolidModel::occtShape() const { return nullptr; }
double SolidModel::suggestedSplit() const { return 0; }
bool SolidModel::rebuild() { return true; }
int SolidModel::faceIndex(const ModelRef &) const { return -1; }
int SolidModel::edgeIndex(const ModelRef &) const { return -1; }
std::vector<int> SolidModel::pocketFaces(int) const { return {}; }
double SolidModel::distance(const ModelRef &, bool, const ModelRef &, bool) const { return -1; }
std::vector<SketchRegion> SolidModel::regions(const Sketch &) const { return {}; }
std::vector<QVector3D> SolidModel::curve(int) const { return {}; }
bool SolidModel::frame(const ModelFeature &, Frame &) const { return false; }
bool SolidModel::saveStep(const QString &, QString *e) const {
    if (e) *e = QStringLiteral("OpenCASCADE yok");
    return false;
}
#endif

QByteArray SolidModel::stepData(QString *error) const {
    QTemporaryDir tmp;
    const QString p = tmp.filePath(QStringLiteral("model.step"));
    if (!tmp.isValid() || !saveStep(p, error)) return {};
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// ============================================================================================
// DXF -> çizim
// ============================================================================================
bool sketchFromDxf(const QString &path, Sketch &s, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Dosya açılamadı: %1").arg(path);
        return false;
    }
    const QList<QByteArray> ln = f.readAll().replace('\r', "").split('\n');
    struct Ent { QByteArray type; std::vector<std::pair<int, QByteArray>> g; };
    std::vector<Ent> ents;
    bool in = false;
    double unit = 1;
    for (int i = 0; i + 1 < ln.size(); i += 2) {
        const int c = ln[i].trimmed().toInt();
        const QByteArray v = ln[i + 1].trimmed();
        if (c == 9 && v == "$INSUNITS" && i + 3 < ln.size()) {
            const int u = ln[i + 3].trimmed().toInt();
            unit = u == 1 ? 25.4 : u == 5 ? 10 : u == 6 ? 1000 : 1;
        }
        if (c == 2 && v == "ENTITIES") {
            in = true;
            continue;
        }
        if (!in) continue;
        if (c == 0 && v == "ENDSEC") break;
        if (c == 0) ents.push_back({v, {}});
        else if (!ents.empty()) ents.back().g.push_back({c, v});
    }
    // Aynı yerdeki uçlar tek nokta olur
    std::map<std::pair<long long, long long>, int> near;
    auto pt = [&](QPointF q) {
        const long long a = std::llround(q.x() * 1000), b = std::llround(q.y() * 1000);
        for (long long i = a - 1; i <= a + 1; ++i)
            for (long long j = b - 1; j <= b + 1; ++j) {
                const auto it = near.find({i, j});
                if (it != near.end()) return it->second;
            }
        return near[{a, b}] = s.addPoint(q);
    };
    int n = 0;
    auto line = [&](QPointF a, QPointF b) {
        const int p = pt(a), q = pt(b);
        if (p != q && s.addLine(p, q)) ++n;
    };
    auto spline = [&](const std::vector<QPointF> &q) {
        std::vector<int> p;
        for (size_t i = 0; i < q.size(); ++i) {
            const int k = i == 0 || i + 1 == q.size() ? pt(q[i]) : s.addPoint(q[i]);
            if (p.empty() || p.back() != k) p.push_back(k);
        }
        if (s.addSpline(p)) ++n;
    };
    auto bulge = [&](QPointF a, QPointF b, double k) {
        if (std::abs(k) < 1e-9) return line(a, b);
        const QPointF d = b - a, m = (a + b) / 2;
        const int p = pt(a), q = pt(b);
        if (p != q && s.addArc3(p, q, m + QPointF(d.y(), -d.x()) * (k / 2))) ++n;
    };
    std::vector<QPointF> pv;      // eski POLYLINE
    std::vector<double> pb;
    bool pClosed = false;
    auto flush = [&] {
        for (size_t i = 0; i + 1 < pv.size(); ++i) bulge(pv[i], pv[i + 1], pb[i]);
        if (pClosed && (pv.size() > 2 || (pv.size() == 2 && std::abs(pb.back()) > 1e-9))) bulge(pv.back(), pv.front(), pb.back());
        pv.clear();
        pb.clear();
    };
    for (const Ent &e : ents) {
        auto g = [&](int c, double def = 0) {
            for (const auto &x : e.g)
                if (x.first == c) return x.second.toDouble();
            return def;
        };
        if (e.type == "LINE") line({g(10) * unit, g(20) * unit}, {g(11) * unit, g(21) * unit});
        else if (e.type == "CIRCLE") {
            s.addCircle(pt({g(10) * unit, g(20) * unit}), g(40) * unit);
            ++n;
        } else if (e.type == "ARC") {
            const QPointF c(g(10) * unit, g(20) * unit);
            const double r = g(40) * unit, a = g(50) * M_PI / 180, b = g(51) * M_PI / 180;
            const int p = pt(c + QPointF(std::cos(a), std::sin(a)) * r), q = pt(c + QPointF(std::cos(b), std::sin(b)) * r);
            if (p != q && r > 1e-6) {
                s.addArc(pt(c), p, q);
                ++n;
            }
        } else if (e.type == "LWPOLYLINE") {
            pClosed = int(g(70)) & 1;
            for (const auto &x : e.g) {
                if (x.first == 10) {
                    pv.push_back({x.second.toDouble() * unit, 0});
                    pb.push_back(0);
                } else if (x.first == 20 && !pv.empty()) pv.back().setY(x.second.toDouble() * unit);
                else if (x.first == 42 && !pb.empty()) pb.back() = x.second.toDouble();
            }
            flush();
        } else if (e.type == "POLYLINE") {
            pv.clear();
            pb.clear();
            pClosed = int(g(70)) & 1;
        } else if (e.type == "VERTEX") {
            pv.push_back({g(10) * unit, g(20) * unit});
            pb.push_back(g(42));
        } else if (e.type == "SEQEND") flush();
        else if (e.type == "ELLIPSE") {
            const QPointF c(g(10) * unit, g(20) * unit), M(g(11) * unit, g(21) * unit);
            const double k = g(40, 1), a = g(41), b = g(42, 2 * M_PI);
            std::vector<QPointF> q;
            const int m = std::max(8, int(std::ceil((b - a) / (M_PI / 10))));
            for (int i = 0; i <= m; ++i) {
                const double t = a + (b - a) * i / m;
                q.push_back(c + M * std::cos(t) + QPointF(-M.y(), M.x()) * (k * std::sin(t)));
            }
            spline(q);
        } else if (e.type == "SPLINE") {
            std::vector<QPointF> cp, fp;
            std::vector<double> kn, w;
            const int deg = int(g(71, 3));
            for (const auto &x : e.g) {
                const double v = x.second.toDouble();
                if (x.first == 40) kn.push_back(v);
                else if (x.first == 41) w.push_back(v);
                else if (x.first == 10) cp.push_back({v * unit, 0});
                else if (x.first == 20 && !cp.empty()) cp.back().setY(v * unit);
                else if (x.first == 11) fp.push_back({v * unit, 0});
                else if (x.first == 21 && !fp.empty()) fp.back().setY(v * unit);
            }
            std::vector<QPointF> q;
            if (int(cp.size()) > deg && kn.size() == cp.size() + size_t(deg) + 1) {
                // de Boor ile örnekle: düğüm aralığı başına 4 nokta
                w.resize(cp.size(), 1);
                auto at = [&](double t) {
                    size_t k = size_t(deg);
                    while (k + 1 < cp.size() && t >= kn[k + 1]) ++k;
                    std::vector<QPointF> d2(size_t(deg) + 1);
                    std::vector<double> dw(size_t(deg) + 1);
                    for (int j = 0; j <= deg; ++j) {
                        const size_t i = size_t(j) + k - size_t(deg);
                        dw[size_t(j)] = w[i];
                        d2[size_t(j)] = cp[i] * w[i];
                    }
                    for (int r = 1; r <= deg; ++r)
                        for (int j = deg; j >= r; --j) {
                            const size_t i = size_t(j) + k - size_t(deg);
                            const double den = kn[i + size_t(deg - r) + 1] - kn[i], a = den > 0 ? (t - kn[i]) / den : 0;
                            d2[size_t(j)] = d2[size_t(j - 1)] * (1 - a) + d2[size_t(j)] * a;
                            dw[size_t(j)] = dw[size_t(j - 1)] * (1 - a) + dw[size_t(j)] * a;
                        }
                    return d2[size_t(deg)] / dw[size_t(deg)];
                };
                for (size_t i = size_t(deg); i < cp.size(); ++i) {
                    if (kn[i + 1] - kn[i] < 1e-12) continue;
                    for (int j = q.empty() ? 0 : 1; j <= 4; ++j) q.push_back(at(kn[i] + (kn[i + 1] - kn[i]) * std::min(j / 4.0, 1 - 1e-12)));
                }
            } else q = fp;
            if (q.size() >= 2) spline(q);
        }
    }
    if (!n && error) *error = QStringLiteral("DXF dosyasında çizgi bulunamadı.");
    return n > 0;
}
