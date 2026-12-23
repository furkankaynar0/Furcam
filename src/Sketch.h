#pragma once
// Modelleme bölümünün 2B çizimi: nokta, çizgi, yay, daire, eğri ve yazı; aralarındaki bağlar (teğet, dik, eş merkez...) ve ölçüler.
// Ölçü ya da nokta değişince çözücü bütün bağları sağlayan en yakın çizimi bulur. OpenCASCADE'e bağlı değildir.
#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <map>
#include <set>
#include <vector>

struct SkPoint {
    double x = 0, y = 0;
    QPointF q() const { return {x, y}; }
};

struct SkEntity {
    enum Type { Line, Arc, Circle, Spline, Text };
    Type type = Line;
    // Line: baş, son. Arc: merkez, baş, son (baştan sona saat yönünün tersi). Circle: merkez. Spline: geçtiği noktalar. Text: sol alt köşe
    std::vector<int> p;
    double r = 0;               // Arc / Circle
    bool construction = false;  // yardımcı çizgi: kesişme ve bağ için, bölge oluşturmaz
    QString text, font;         // Text
    double height = 10, angle = 0;
};

struct SkConstraint {
    enum Type {
        Horizontal, Vertical, Parallel, Perpendicular, Tangent, Equal, Concentric, Coincident, PointOn, Midpoint, Symmetric, Fix,
        // çizimi kopyalayan araçların bağları
        Offset, Copy, Rotate,
        // ölçüler
        Distance, DistanceX, DistanceY, PointLine, LineLine, Radius, Diameter, Angle
    };
    int id = 0;
    Type type = Horizontal;
    std::vector<int> p, e;       // noktalar, çizgiler
    double value = 0, value2 = 0;
    std::vector<int> sgn;        // Offset: çift başına yön; PointLine / LineLine: taraf
    QString name;                // ölçünün adı
    QPointF label;               // ölçü yazısının yeri (çizim koordinatı)
    bool isDimension() const { return type >= Distance || type == Offset; }
};

class Sketch {
public:
    static constexpr int kOrigin = 0, kAxisX = 1, kAxisY = 2, kFirstId = 10;
    Sketch();

    std::map<int, SkPoint> pts;
    std::map<int, SkEntity> ents;
    std::vector<SkConstraint> cons;

    bool empty() const;          // çizilmiş bir şey yok
    static bool reserved(int id) { return id < kFirstId; }

    // ---- Ekleme (nokta numarası alan sürümler var olan noktayı paylaşır) ----
    int addPoint(QPointF q);
    int addLine(int a, int b, bool construction = false);
    int addLine(QPointF a, QPointF b) { return addLine(addPoint(a), addPoint(b)); }
    int addCircle(int c, double r, bool construction = false);
    int addArc(int c, int s, int e);                         // baştan sona saat yönünün tersi
    int addArc3(int a, int b, QPointF through);              // iki uç ve üstünden geçtiği nokta; doğru üstündeyse 0
    int addSpline(const std::vector<int> &p);
    int addText(int p, const QString &text, double height, double angle = 0, const QString &font = QString());
    int addConstraint(SkConstraint c);                       // denetlemeden ekler, numarasını verir

    // Ekler ve çözer. Çelişkili ya da gereksizse geri alır, false döner
    bool tryConstraint(SkConstraint c, QString *why = nullptr);
    bool setDimension(int constraintId, double value, QString *why = nullptr);

    void removeEntity(int id);
    void removePoint(int id);                                // noktaya bağlı çizgilerle
    void removeConstraint(int id);
    bool mergePoints(int keep, int drop);
    SkConstraint *constraint(int id);
    const SkConstraint *constraint(int id) const { return const_cast<Sketch *>(this)->constraint(id); }
    std::set<int> usedPoints() const;

    // ---- Düzenleme araçları: false = yapılamadı, why nedeni ----
    bool trim(int ent, QPointF pick, QString *why = nullptr);
    bool extend(int ent, QPointF pick, QString *why = nullptr);
    bool fillet(int e1, int e2, double r, QString *why = nullptr);
    bool chamfer(int e1, int e2, double d, QString *why = nullptr);
    std::vector<int> chain(int ent) const;                   // uç uca bağlı çizgiler, sırasıyla
    bool offset(int ent, double d, QPointF side, QString *why = nullptr);
    bool mirror(const std::vector<int> &sel, int line, QString *why = nullptr);
    bool pattern(const std::vector<int> &sel, int nx, int ny, double dx, double dy);
    bool patternRound(const std::vector<int> &sel, int center, int n, double totalDeg);
    void transform(const std::vector<int> &sel, QPointF move, double rotDeg, double scale, QPointF about);
    std::vector<int> duplicate(const std::vector<int> &sel, std::map<int, int> *pointMap = nullptr);

    // ---- Çözücü ----
    bool solve(const std::vector<int> &heavy = {});           // heavy: olabildiğince yerinde kalacak noktalar (sürüklenen; eksi sayı: o daire / yayın yarıçapı)
    bool dragPoint(int id, QPointF to);
    bool dragEntity(int id, QPointF delta);                   // çizgi / daireyi taşı
    bool dragRadius(int id, double r);
    double error() const;                                     // en büyük sapma (mm)
    int freedom() const;                                      // kalan serbestlik
    std::set<int> freePoints() const;                         // yeri belli olmayan noktalar

    // ---- Geometri ----
    QPointF at(int point) const { return pts.at(point).q(); }
    std::vector<QPointF> polyline(int ent, double tol = 0.02) const;   // Text hariç
    std::vector<std::vector<QPointF>> textLoops(int ent) const;
    double arcStart(const SkEntity &a) const;
    double arcSweep(const SkEntity &a) const;                 // 0..2pi
    double distanceTo(int ent, QPointF q, QPointF *closest = nullptr) const;
    double length(int ent) const;
    // Eğri parçaları (kübik Bezier, 4'er nokta) ve düğüm değerleri
    std::vector<QPointF> bezier(const SkEntity &spline, std::vector<double> *knots = nullptr) const;
    std::vector<QPointF> intersections(int e1, int e2, bool infinite = false) const;
    bool bounds(QPointF &mn, QPointF &mx) const;
    // Ölçünün şu anki değeri (ölçü eklemeden önce kutuya yazılır)
    double measure(const SkConstraint &c) const;
    QString nextDimName(SkConstraint::Type t) const;  // "Çap 1", "Boy 2"...

    QJsonObject toJson() const;
    static Sketch fromJson(const QJsonObject &o);

private:
    int newId() { return m_next++; }
    int m_next = kFirstId;
    void prunePoints();
    struct System;
    bool shareCorner(int e1, int e2, int &corner) const;
};

// "120/2+5" gibi yazıyı hesaplar; virgül de ondalık sayılır
bool evalExpression(const QString &text, double &out);
