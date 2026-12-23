#pragma once
#include "Geometry2D.h"
#include "Mesh.h"

#include <QPointF>
#include <QString>
#include <QStringList>
#include <vector>

// Ölçme aracı: tıklanan yer nokta, düz yüzey, silindir ya da küre olarak tanınır; tek seçimde kendi ölçüsü (çap, et kalınlığı),
// iki seçimde aralarındaki uzaklık ve açı verilir. STEP'te köşeler gerçek yüzeyde olduğundan çap tam çıkar.
namespace measure {
struct Element {
    enum Kind { None, Point, Plane, Cylinder, Sphere };
    Kind kind = None;
    QVector3D p;             // tıklanan nokta (Sphere: aynı)
    QVector3D n;             // düz yüzey normali ya da silindir ekseni (birim)
    QVector3D center;        // silindir: eksen üzerinde bölümün ortası; küre: merkez
    double r = 0;            // yarıçap
    double length = 0;       // silindir boyu
    bool inner = false;      // delik / iç küre
    double area = 0;         // düz yüzey alanı (mm²)
    double thickness = -1;   // düz yüzeyin arkasındaki et kalınlığı (tıklanan yerde), bilinmiyorsa -1
    std::vector<int> tris;   // vurgulanacak üçgenler
};

// Ağın komşuluğu bir kez kurulur; aynı ağda sonraki tıklamalar hızlıdır
class Finder {
public:
    void setMesh(const Mesh *m) { m_mesh = m; m_next.clear(); }
    Element at(int tri, const QVector3D &p);

private:
    void build();
    const Mesh *m_mesh = nullptr;
    std::vector<int> m_next;  // üçgen kenarı -> komşu üçgen (3 * n), yoksa -1
};

// Işının ağa ilk değdiği üçgen (-1 yok)
int hitMesh(const Mesh &m, const QVector3D &o, const QVector3D &d, QVector3D &hit, int skip = -1);

struct Result {
    QString title;                                       // büyük yazılan ana ölçü
    QStringList lines;                                   // ayrıntılar
    std::vector<std::pair<QVector3D, QVector3D>> marks;  // çizilecek ölçü çizgileri
    QString label;                                       // çizginin yanındaki yazı
};
// origin: iş sıfırı. lathe: dünya X = torna Z, dünya Z = torna X (yarıçap)
Result describe(const Element &e, const QVector3D &origin, bool lathe = false);
Result between(const Element &a, const Element &b, bool lathe = false);

// 2B çizim (tel erozyon): tıklanan noktaya en yakın uç / merkez ya da çizgi
struct Pick2D { bool ok = false; QPointF p; double dia = 0; double length = 0; bool center = false; QPointF a, b; };
Pick2D pick2D(const Drawing2D &d, QPointF p, double tol);
Result describe2D(const Pick2D &a);
Result between2D(const Pick2D &a, const Pick2D &b);
}  // namespace measure
