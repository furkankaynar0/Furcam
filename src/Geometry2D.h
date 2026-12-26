#pragma once
#include <QMap>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <vector>

// Çizgi ya da yay parçası
struct PathSeg2D {
    bool arc = false, cw = false;
    QPointF end, center;  // center: yaylarda
};
// 2D çizgi zinciri (DXF'ten gelen kontur). Yaylar küçük doğru parçalarına bölünmüştür.
struct Polyline2D {
    std::vector<QPointF> pts;
    bool closed = false;
    // Kaynak bir DAIRE ise merkez ve çap (delik delme için)
    bool isCircle = false;
    QPointF center;
    double diameter = 0;
    // Tel erozyon 4 eksen: üst yüzeydeki profil (STL'den, alttakinden farklıysa). Boş: dik duvar
    std::vector<QPointF> upper;
    bool paired = false; // upper[i] pts[i]'nin telle tam karşılığı (STEP yan yüzlerinden); elle üst profil seçilince false
    int upperShift = 0;  // üst profilin girişi kaç kenar ileride (elle eşleme)
    // Tam ölçülü kontur (STEP'ten): pts.front()'tan başlayan çizgi ve yaylar. Boş: yalnız pts
    std::vector<PathSeg2D> exact;
    QString layer;  // Katman / grup adı (ön delik çizgileri gibi programın eklediği çizimler için)

    double length() const;
    double signedArea() const;  // Saat yönünün tersi pozitif
    void bounds(QPointF &mn, QPointF &mx) const;
    QString describe() const;   // Listede gösterilecek kısa açıklama
};

// DXF açılırken kullanıcıya söylenecekler
struct DxfReport {
    double unit = 1;               // dosyadaki birimin mm karşılığı (çizim bununla çarpılmış gelir)
    QString unitName;              // "inç"; mm ya da birimsizde boş
    QMap<QString, int> skipped;    // okunamayan şekil türü -> adet (yazı ve ölçüler sayılmaz)
};

struct Drawing2D {
    std::vector<Polyline2D> items;
    QString name;

    bool empty() const { return items.empty(); }
    bool bounds(QPointF &mn, QPointF &mx) const;

    // DXF (R12 ve üstü ASCII) okuma: çizgi, yay, daire, elips, spline, çoklu çizgi ve bloklar; ölçü mm'ye çevrilir.
    // Birbirine değen çizgi/yay uçları zincir haline getirilir.
    bool loadDxf(const QString &path, QString *error = nullptr, double chordTol = 0.01, DxfReport *report = nullptr);
    void scale(double k);
    void translate(QPointF by);
};

// Yayı kiriş toleransına göre noktalara böl (açılar radyan, ccw=true saat yönünün tersi)
void appendArc(std::vector<QPointF> &out, QPointF c, double r, double a0, double a1, bool ccw, double chordTol);
