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
// Ekseni Z olan silindirik delikler, gerçek yüzeylerden. Silindirik gövdedeki delikler düz yüzeyden bulunamaz
std::vector<Feature> verticalBores(const Mesh &mesh);
// Deliklerin ağzını yukarı getiren A açıları (0 hariç), yandan açılan delikler için. Yüzey verisi yoksa 90, 180, 270
std::vector<double> radialHoleAngles(const Mesh &mesh);
void refineFeaturesFromSurface(const Mesh &mesh, std::vector<Feature> &features);

struct Feature {
    enum Type { Hole, Pocket, Cavity, Flat, Island, OpenPocket, OuterContour,
                StepBore };                    // kademeli deliğin geniş ağzı: havuz ya da havşa (filterFeatures üretir)
    Type type = Flat;
    std::vector<QPointF> boundary;                 // Kapalı dış sınır (saat yönünün tersi)
    std::vector<std::vector<QPointF>> islands;     // Düz yüzeydeki iç sınırlar (açıklıklar / adalar)
    double topZ = 0;      // Açıklığın ağzı / düz yüzeyin Z'si
    double bottomZ = 0;   // En derin nokta (düz yüzeyde = topZ)
    QPointF center;
    double diameter = 0;  // Delikte çap
    bool through = false; // Boydan boya delik / cep
    double area = 0;      // mm²
    // Kademeli delik: eşmerkezli basamaklar aynı group'ta (0: tek başına). recognizeFeatures yalnız işaretler
    int group = 0;
    double coneAngle = 0;     // ağızdaki havşa / pah: tam koni açısı (derece), 0: yok
    double innerDiameter = 0; // havşanın altındaki (StepBore'da: basamağın altındaki) deliğin çapı
    double coneBottomZ = 0;   // havşanın bittiği Z
    // Freze seçeneklerinden gelen tür: Cep + ContourOnly yalnız çevreden kesilir; Ada + EdgeIsland kenara dayanan
    // çıkıntı, Ada + FreeIsland tepesi düz olmayan çıkıntıdır (son ikisi yalnız istenirse listelenir)
    enum Variant { Plain, ContourOnly, EdgeIsland, FreeIsland };
    int variant = Plain;
    QString steps;            // birleştirilmiş delikte basamakların kısa yazısı ("Ø11 havuz 6,5")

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
    bool mergeCoaxial = true;       // eşmerkezli delikler (havuz, havşa) tek kademeli delik
    bool groupSimilarHoles = true;  // aynı çaplı delikler tek işlemde
    // Freze seçenekleri
    bool capPockets = false;     // düz yüzeylerdeki delik ve cep ağızları kapalı sayılır (takım üstünden geçer)
    bool contourPocket = false;  // boydan boya cepler yalnız çevreden kesilir
    bool contourIsland = false;  // model kenarına dayanan çıkıntılar
    bool island3D = false;       // tepesi düz olmayan çıkıntılar
    bool radialHoles = false;    // yandan açılan delikler (4. eksen, endeksli)
};

// Eşmerkezli basamakları tek deliğe toplar: en dar delik üstten başlar, havuz / havşa sona StepBore olarak eklenir
std::vector<Feature> mergeCoaxialHoles(const std::vector<Feature> &all);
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
