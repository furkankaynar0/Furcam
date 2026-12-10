#pragma once
#include <QString>
#include <QMatrix4x4>
#include <QVector3D>
#include <vector>

// Basit sınır kutusu
struct Bounds {
    QVector3D min{0, 0, 0};
    QVector3D max{0, 0, 0};
    bool valid = false;

    void expand(const QVector3D &p);
    QVector3D size() const { return max - min; }
    QVector3D center() const { return (min + max) * 0.5f; }
};

struct Triangle {
    QVector3D v[3];
    QVector3D normal;
};

// Üçgen ağ (STL modeli veya üretilen test parçası)
class Mesh {
public:
    std::vector<Triangle> triangles;
    std::vector<QVector3D> colors;  // İsteğe bağlı: üçgen başına renk (simülasyon sonucu)
    QString name;

    bool empty() const { return triangles.empty(); }
    Bounds bounds() const;
    void recomputeNormals();
    void translate(const QVector3D &d);
    void transform(const QMatrix4x4 &m);  // Noktaları dönüştürür, normalleri yeniden hesaplar

    // STL okuma: ASCII ve binary otomatik algılanır. Hata olursa false döner ve error doldurulur.
    bool loadStl(const QString &path, QString *error = nullptr);
    bool saveStlBinary(const QString &path, QString *error = nullptr) const;
};
