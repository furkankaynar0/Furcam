#pragma once
// Modelleme bölümünün katı modeli: çizim, yükselt, kes, döndür, delik, radüs... adımlarının listesi. Bir adımın ölçüsü değişince
// parça baştan kurulur (değişmeyen adımlar önbellekten). Kenar ve yüzey seçimleri adlarıyla saklanır; ölçü değişince kaybolmaz.
#include "Mesh.h"
#include "Sketch.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <map>
#include <memory>
#include <vector>

struct Vec3 {
    double x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3 &o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3 &o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(double k) const { return {x * k, y * k, z * k}; }
    double dot(const Vec3 &o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3 &o) const { return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x}; }
    double length() const;
    QVector3D q() const { return {float(x), float(y), float(z)}; }
};

// Çizim düzlemi
struct Frame {
    Vec3 o, x{1, 0, 0}, y{0, 1, 0}, n{0, 0, 1};
    Vec3 at(QPointF p) const { return o + x * p.x() + y * p.y(); }
    QPointF to2d(const Vec3 &p) const { return {(p - o).dot(x), (p - o).dot(y)}; }
};

// Kenar / yüzey seçimi: komşu yüzeylerin adları + yaklaşık yer
struct ModelRef {
    QString key;
    Vec3 p;
    double size = 0;     // kenar boyu / yüzey alanı
    bool isNull() const { return key.isEmpty() && size == 0; }
    QJsonObject toJson() const;
    static ModelRef fromJson(const QJsonObject &o);
    bool operator==(const ModelRef &o) const { return key == o.key && (p - o.p).length() < 1e-4; }
};

struct ModelFeature {
    enum Type {
        SketchF, Extrude, Revolve, Sweep, Loft, Hole, Fillet, Chamfer, Shell, Draft, Pattern, Mirror, Combine, Transform,
        Block, Cylinder, Import, RemoveFaces, Mold, Standard, Gear, Electrode,
        RefPlane, Helix, Rib, Wrap, TypeCount
    };
    enum Op { Add, Cut, NewBody };
    int id = 0;
    Type type = SketchF;
    QString name;
    bool off = false;      // adım atlanır
    QJsonObject p;         // ayarlar; anahtarlar SolidModel.cpp başında
    Sketch sketch;         // yalnız SketchF

    double num(const char *k, double def = 0) const { return p.value(QLatin1String(k)).toDouble(def); }
    int integer(const char *k, int def = 0) const { return p.value(QLatin1String(k)).toInt(def); }
    bool flag(const char *k, bool def = false) const { return p.value(QLatin1String(k)).toBool(def); }
    std::vector<ModelRef> refs(const char *k) const;
    void setRefs(const char *k, const std::vector<ModelRef> &r);
    QJsonObject toJson() const;
    static ModelFeature fromJson(const QJsonObject &o);
    static QString typeName(Type t);
};

// Çizimin kapalı bir bölgesi
struct SketchRegion {
    std::vector<std::vector<QPointF>> loops;  // ilki dış sınır
    std::vector<int> ents;                    // sınırdaki çizgiler
    QPointF inside;                           // bölgenin içinden bir nokta
    double area = 0;
    bool contains(QPointF q) const;
    QJsonObject toJson() const;
};

struct ModelFace {
    ModelRef ref;
    enum Kind { Plane, Cylinder, Cone, Other } kind = Other;
    Vec3 center, normal;   // düzlemde dışa doğru; silindirde eksen yönü
    double area = 0, radius = 0;
    bool concave = false;  // silindir: delik duvarı
};
struct ModelEdge {
    ModelRef ref;
    enum Kind { Line, Circle, Other } kind = Other;
    std::vector<QVector3D> pts;
    Vec3 center, dir;      // daire merkezi ve ekseni / doğrunun yönü
    double length = 0, radius = 0;
    bool closed = false;
    int f1 = -1, f2 = -1;  // komşu yüzeyler
};

class SolidModel {
public:
    SolidModel();
    ~SolidModel();
    SolidModel(const SolidModel &) = delete;
    SolidModel &operator=(const SolidModel &) = delete;
    static bool available();

    std::vector<ModelFeature> features;
    int roll = -1;                 // geri alma çubuğu: yalnız ilk "roll" adım kurulur; -1 hepsi. Belgeyle saklanır
    QString material;              // boş: çelik
    double density() const;        // g/cm3
    static const std::vector<std::pair<QString, double>> &materials();
    int upTo = -1;                 // yalnız bu sıraya kadarki adımlar kurulur (düzenlerken); -1 hepsi

    int add(ModelFeature f, int at = -1);  // adı boşsa "Yükselt 2" gibi verilir; numarasını döndürür
    ModelFeature *find(int id);
    const ModelFeature *find(int id) const { return const_cast<SolidModel *>(this)->find(id); }
    int indexOf(int id) const;
    void remove(int id);           // ona bağlı adımlar kalır, hata gösterir
    std::vector<int> dependents(int id) const;

    // Hepsi yolunda ise true. Hatalı adım atlanır, nedeni errors içinde
    bool rebuild();
    std::map<int, QString> errors;
    std::map<int, QString> infos;                   // adımın sonucu: yan maça açılması, dişli ölçüleri
    std::map<int, QString> notes;                   // hata değil ama bilinmesi gereken (kalıpta ters açı)

    // ---- Sonuç ----
    bool hasSolid() const;
    const Mesh &mesh() const { return m_mesh; }     // Triangle::face -> faces()
    const std::vector<ModelFace> &faces() const { return m_faces; }
    const std::vector<ModelEdge> &edges() const { return m_edges; }
    Bounds exactBounds() const;                      // gerçek yüzeylerden (üçgen hatası yok), bir kez hesaplanır
    // Kalıp için bölme yüksekliği önerisi: parçanın en geniş yeri (eşitse en alttaki)
    double suggestedSplit() const;
    double volume() const { return m_volume; }      // mm3
    double area() const { return m_area; }
    int bodyCount() const { return m_bodies; }
    int faceIndex(const ModelRef &r) const;         // yoksa -1
    int edgeIndex(const ModelRef &r) const;
    // Deliğin / cebin bütün yüzeyleri (tıklanan duvardan başlayarak)
    std::vector<int> pocketFaces(int face) const;
    // İki seçim arasındaki en kısa uzaklık; yoksa -1
    double distance(const ModelRef &a, bool aFace, const ModelRef &b, bool bFace) const;

    std::vector<SketchRegion> regions(const Sketch &s) const;
    bool frame(const ModelFeature &f, Frame &out) const;    // çizimin / deliğin düzlemi
    std::vector<QVector3D> curve(int id) const;             // helis eğrisi (ekran için); yoksa boş
    static Frame planeFrame(int plane, double offset);      // 0 üst, 1 ön, 2 yan
    static Frame faceFrame(const ModelFace &f);

    bool saveStep(const QString &path, QString *error = nullptr) const;
    QByteArray stepData(QString *error = nullptr) const;

    QJsonObject toJson() const;
    bool fromJson(const QJsonObject &o);

    const void *occtShape() const;                  // TopoDS_Shape (OpenCASCADE'li dosyalar için), yoksa boş

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    Mesh m_mesh;
    std::vector<ModelFace> m_faces;
    std::vector<ModelEdge> m_edges;
    double m_volume = 0, m_area = 0;
    mutable Bounds m_exact;
    int m_bodies = 0;
    int m_next = 1;
};

namespace gear { struct Spec; }
gear::Spec gearSpec(const ModelFeature &f);

// Metrik cıvata / diş ölçüleri (delik penceresi)
struct BoltSize {
    const char *name;
    double d, tap, clear, cbDia, cbDepth, csDia;   // anma, diş altı, boşluk deliği (orta), imbus fatura çapı / derinliği, havşa çapı (90°)
};
const std::vector<BoltSize> &boltSizes();

// DXF çizgilerini (LINE, ARC, CIRCLE, LWPOLYLINE, POLYLINE, SPLINE, ELLIPSE) çizime ekler; yaylar yay kalır
bool sketchFromDxf(const QString &path, Sketch &s, QString *error = nullptr);
