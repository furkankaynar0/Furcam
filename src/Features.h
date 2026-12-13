#pragma once
#include "Geometry2D.h"
#include "Mesh.h"

#include <QPointF>
#include <QString>
#include <vector>

// ---- Unsur bulma (feature recognition) ----
//
// STL modelinden 3 eksenle işlenecek unsurlar bulunur:
//  - Düz yüzey: yukarı bakan, aynı Z'deki üçgenlerin birleşimi
//  - Delik: düz yüzeydeki dairesel, dik duvarlı açıklık (kör / boydan boya)
//  - Cep: dairesel olmayan, dik duvarlı açıklık
//  - Serbest form boşluk: duvarları eğimli / eğrisel açıklık (ör. kalıp gözü)
struct Feature;
class Mesh;
// STEP/IGES yüzeyleriyle unsurları kesinleştirir (CadImport.cpp; OpenCASCADE yoksa bir şey yapmaz)
void refineFeaturesFromSurface(const Mesh &mesh, std::vector<Feature> &features);

struct Feature {
    enum Type { Hole, Pocket, Cavity, Flat, Island, OpenPocket, OuterContour };
    Type type = Flat;
    std::vector<QPointF> boundary;                 // Kapalı dış sınır (saat yönünün tersi)
    std::vector<std::vector<QPointF>> islands;     // Düz yüzeydeki iç sınırlar (açıklıklar / adalar)
    double topZ = 0;      // Açıklığın ağzı / düz yüzeyin Z'si
    double bottomZ = 0;   // En derin nokta (düz yüzeyde = topZ)
    QPointF center;
    double diameter = 0;  // Delikte çap
    bool through = false; // Boydan boya delik / cep
    double area = 0;      // mm²

    QString typeName() const;
    QString describe() const;  // Listede gösterilecek kısa açıklama
    // XY noktası unsurun bölgesinde mi (düz yüzeyde iç sınırlar hariç)
    bool contains(QPointF p) const;
};

// Unsur Bul penceresindeki seçenekler (EdgeCAM'deki Unsur Bul / Freze / Delik seçenekleri gibi)
struct FeatureSearchOptions {
    bool pocket2D = true;        // 2 boyut cep: dik duvarlı, dairesel olmayan açıklık
    bool pocket3D = true;        // 3 boyut cep: eğimli / serbest form boşluk
    bool island2D = true;        // 2 boyut ada: çevresinden yükselen düz tepeli bölge
    bool openPocket = true;      // açık cep: model kenarına açılan basamak
    bool openContour = true;     // açık kontür: parçanın dış kontürü
    bool flatSurfaces = true;    // düzlemsel yüzeyler
    bool holes = true;           // dik delikler
    // Delik seçenekleri
    double maxHoleDiameter = 25.0;
    bool throughHoles = true;
    bool blindHoles = true;
    bool groupSimilarHoles = true;  // aynı çaplı delikler tek işlemde
    // Freze seçenekleri
    bool toTopZ = true;          // cepler en yüksek Z seviyesinden başlar
};

// Seçeneklere uymayan unsurları ayıklar
std::vector<Feature> filterFeatures(const std::vector<Feature> &all, const FeatureSearchOptions &o);

// Modeldeki unsurları bulur. res: iç kontroller için yükseklik haritası hücresi (0 = otomatik).
std::vector<Feature> recognizeFeatures(const Mesh &mesh, double res = 0);

// Seçili unsurların işleme bölgesi (XY poligonları, çift-tek kuralı)
std::vector<std::vector<QPointF>> featureRegion(const std::vector<Feature> &all, const std::vector<int> &selected);

// Poligonları ızgaraya rasterleştirir (hücre merkezi içerideyse 1). Çift-tek kuralı.
std::vector<unsigned char> rasterizeRegion(const std::vector<std::vector<QPointF>> &polys, double x0, double y0, double res, int nx, int ny);

// Nokta poligonların içinde mi (çift-tek kuralı)
bool regionContains(const std::vector<std::vector<QPointF>> &polys, QPointF p);
