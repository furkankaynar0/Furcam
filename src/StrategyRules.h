#pragma once
#include "Features.h"
#include "Operations.h"
#include "Tool.h"

#include <QString>
#include <QStringList>
#include <vector>

// ---- Strateji Yöneticisi (otomatik programlama) ----
//
// EdgeCAM'deki Strateji Yöneticisi gibi: bulunan unsurlar (delik, cep, kontur, boşluk, düz yüzey)
// düzenlenebilir kural tablolarına göre işlemlere çevrilir. Her kural bir adım zinciridir
// (ör. delik: punta -> matkap -> kılavuz -> pah; cep: kaba -> bitirme). Takım kütüphaneden
// seçilir; uygun takım yoksa eksik takım listesi döner. Kurallar JSON olarak saklanır.
namespace strat {

// Delik adımı türü
enum class HoleKind { Spot, Drill, Ream, Bore, Tap, Chamfer, Helical };
// Delik çapına göre takım çapı nasıl bulunur
enum class DiaMode { Feature, FeatureOffset, Fixed, TapDrill };

struct HoleStep {
    HoleKind kind = HoleKind::Drill;
    DiaMode diaMode = DiaMode::Feature;
    double value = 0;       // FeatureOffset: eklenecek (ör. -0.2), Fixed: çap, Spot: punta derinliği (0 = otomatik)
    bool enabled = true;
};

// Delik kuralı: çap aralığı ve delik tipine uyan deliklere adımlar uygulanır (ilk uyan kural)
struct HoleRule {
    QString name;
    bool enabled = true;
    double dMin = 0, dMax = 25;
    int depthMode = 0;      // 0 hepsi, 1 boydan boya, 2 kör
    std::vector<HoleStep> steps;
};

// Freze adımı
enum class MillKind { Rough, Finish, Wall, Floor };

struct MillStep {
    MillKind kind = MillKind::Rough;
    OpType op = OpType::Pocket2D;
    double toolFactor = 0.6;   // takım çapı = unsurun en dar genişliği × katsayı (en büyük uygun takım)
    double xyAllow = 0.3, zAllow = 0.1;
    double stepOverPct = 45;
    double stepDown = 2;       // 0: takım çapının yarısı
    bool enabled = true;
};

// Freze kuralı: unsur tipine göre adım zinciri
struct MillRule {
    QString name;
    bool enabled = true;
    Feature::Type type = Feature::Pocket;
    std::vector<MillStep> steps;
};

struct Options {
    bool spotAlways = true;        // her deliğe punta
    double spotMinDia = 0;         // bu çaptan küçük deliklere punta yok (0 = hepsi)
    bool chamferHoles = false;     // delik ağızlarına pah
    double holeChamfer = 0.5;
    double peckLD = 3.0;           // derinlik/çap bunu aşarsa gagalı delme (G83)
    bool helicalIfNoDrill = true;  // uygun matkap yoksa freze ile helisel
    bool faceTop = true;           // ham parça üstü model üstünden yüksekse yüzey frezele
    bool chamferEdges = false;     // cep ve dış kontur kenarlarına pah
    double edgeChamfer = 0.5;
    double drillTol = 0.05;        // matkap çapı toleransı
    bool orderByTool = true;       // aynı aşamada takıma göre sırala
};

struct RuleSet {
    std::vector<HoleRule> holes;
    std::vector<MillRule> mills;
    Options opt;

    static RuleSet defaults();
    QByteArray toJson() const;
    bool fromJson(const QByteArray &data, QString *error = nullptr);
};

// Planlanan işlem (MainWindow bunu Operation'a çevirip hesaplar)
struct PlannedOp {
    OpType type = OpType::Drilling;
    int stage = 0;             // sıralama aşaması
    int toolNumber = 0;
    std::vector<int> features;
    QString name;
    QString toolText;          // "T5 Ø6,8 Matkap"
    // Delik
    int holeStrategy = 0;      // 0 del, 1 talaşkır, 2 rayba, 3 bara, 4 helisel
    double peck = 0;
    bool fixedDepth = false;   // true: topZ - depth (punta); false: unsur derinliği
    double depth = 0;
    double topZ = 0;
    // Freze
    double xyAllow = 0, zAllow = 0;
    double stepOverPct = 45, stepDown = 2;
    ContourSide side = ContourSide::Inside;
    double chamferWidth = 0.5;
    bool toolOutside = false;  // takım, unsur sınırının dışında da gezer (3 boyut ada)
    bool indexed = false;      // unsurlar parça indexA'ya döndürülünce görünen yüzdedir (radyal delik)
    double indexA = 0;
};

struct Plan {
    std::vector<PlannedOp> ops;
    QStringList missing;       // uygun takım bulunamayanlar
    QStringList notes;
};

// Metrik kılavuz: matkap çapından kılavuz (0 = yok)
double tapForDrill(double drillDia, double *pitch = nullptr);
// Poligonun iç teğet çemberinin çapı (en dar genişlik)
double inscribedDiameter(const std::vector<QPointF> &boundary, const std::vector<std::vector<QPointF>> &islands = {});

QString holeKindName(HoleKind k);
QString millKindName(MillKind k);
QString diaModeName(DiaMode m);
QString featureTypeName(Feature::Type t);

// Unsurlardan işlem planı. selection boşsa tüm unsurlar. stockTop: ham parça üstü (yüzey frezeleme kararı)
Plan planFeatures(const std::vector<Feature> &features, const std::vector<int> &selection, const ToolLibrary &tools,
                  const RuleSet &rules, double stockTop, double modelTop);

// Aşama, sonra (seçenek açıksa) T numarası sırası; T numaraları sonradan verilince yeniden çağrılır
void sortPlan(Plan &plan, const RuleSet &rules);

} // namespace strat
