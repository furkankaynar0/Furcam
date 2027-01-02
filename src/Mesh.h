#pragma once
#include <QString>
#include <QMatrix4x4>
#include <QVector3D>
#include <memory>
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
    // STEP/IGES modelinde: üçgenin ait olduğu gerçek yüzey (Mesh::surface içinde) ve köşelerin yüzey (u,v) değerleri.
    // STL'de face = -1.
    int face = -1;
    float uv[6] = {0, 0, 0, 0, 0, 0};
};

class SurfaceModel;  // OpenCASCADE yüzeyleri (CadImport.cpp); üçgenler yalnız yaklaşık, hesaplar bu yüzeylerden yapılır

// Üçgen ağ (STL modeli veya üretilen test parçası)
class Mesh {
public:
    std::vector<Triangle> triangles;
    std::vector<QVector3D> colors;  // İsteğe bağlı: üçgen başına renk (simülasyon sonucu)
    // İsteğe bağlı: köşe normalleri (üçgen başına 3, yumuşak gölgeleme; tezgah / takım modelleri). Boşsa yüz normali
    std::vector<QVector3D> vnormals;
    QString name;
    // Gerçek (STEP/IGES) yüzeyler ve onlara uygulanan konum dönüşümü (sıfır noktası taşıma / döndürme)
    std::shared_ptr<const SurfaceModel> surface;
    QMatrix4x4 surfaceXf;

    bool hasSurface() const { return surface != nullptr; }
    // (x, y) noktasında üçgenin gerçek yüzeyindeki tam Z değeri. Yüzey yoksa veya nokta bu üçgenin yüzeyinde
    // çözülemiyorsa false (çağıran üçgen değerini kullanır).
    bool surfaceZ(const Triangle &t, double x, double y, double &z) const;
    // Takımın (x, y) ekseninde bu üçgenin gerçek yüzeyine değdiği tam uç yüksekliği (köşe radyusu rc,
    // düz taban yarıçapı f; küre uçta f = 0). Değme noktası yüzün kırpılmış alanında değilse false.
    bool surfaceContact(const Triangle &t, double x, double y, double rc, double f, double &tipZ, double floor = -1e30) const;

    // STEP/IGES: aynı yüzlerin 0,001 mm kirişli sık üçgen ağı (keskin kenarda köşeli parça izi kalmasın). Yüzey yoksa boş
    std::shared_ptr<const Mesh> fineSurface() const;
    bool exactContact = false;  // Takım değmesi ızgaradan değil üçgenlerden / yüzeyden çözülsün (bkz. HeightMap::exact)

    bool empty() const { return triangles.empty(); }
    Bounds bounds() const;
    void recomputeNormals();
    void translate(const QVector3D &d);
    void transform(const QMatrix4x4 &m);  // Noktaları dönüştürür, normalleri yeniden hesaplar

    // STL okuma: ASCII ve binary otomatik algılanır. Hata olursa false döner ve error doldurulur.
    bool loadStl(const QString &path, QString *error = nullptr);
    bool saveStlBinary(const QString &path, QString *error = nullptr) const;
};
