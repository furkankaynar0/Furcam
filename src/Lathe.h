#pragma once
// Torna modu çekirdeği: STEP / STL parçadan dönme profili, torna takımları, stratejiler,
// 2D malzeme simülasyonu ve Fanuc 0i-TF Plus (SMEC SL2500BM) postu.
//
// Koordinatlar (torna düzlemi): z = eksen boyunca (parça alnı z = 0, aynaya doğru eksi),
// r = eksenden uzaklık (yarıçap). NC çıktıda X = 2 r (çap), Z = z.
#include "Geometry2D.h"
#include "Mesh.h"

#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace lathe {

using Poly = std::vector<QPointF>;  // (z, r) noktaları

// ---- Parça profili ----
struct ProfileSetup {
    int axis = -1;          // Dönme ekseni (model): 0 X, 1 Y, 2 Z, -1 otomatik
    bool frontAtMax = true; // Parça alnı (z = 0) eksenin büyük ucunda
    double centerA = 0, centerB = 0;  // Eksenin diğer iki koordinattaki yeri (otomatik: sınır kutusu ortası)
    bool autoCenter = true;
    // DXF / DWG çiziminden: çizim X ekseni = torna Z, Y = yarıçap
    int drawAxis = -1;      // Eksen: -1 otomatik, 0 Y = 0, 1 çizimin alt kenarı, 2 çizimin ortası
};

struct Profile {
    Poly outer;          // Dış profil: alından (z = 0) geriye, z azalan
    Poly inner;          // İç (delik) profili: boşsa dolu parça. outer ile aynı yönde
    double zMin = 0;     // Parçanın en arka ucu (z < 0)
    double maxR = 0;     // En büyük yarıçap
    int axis = 2;
    bool frontAtMax = true;
    double centerA = 0, centerB = 0;  // Eksen yeri (model koordinatı)
    double frontCoord = 0;            // Alın yüzeyinin model eksen koordinatı
    bool valid() const { return outer.size() >= 2; }
    // Parça kesiti (r >= 0 yarısı): kapalı çokgen
    Poly section() const;
    double outerAt(double z) const;   // z'deki dış yarıçap (profil dışında -1)
    double innerAt(double z) const;   // z'deki iç yarıçap (delik yoksa 0, profil dışında -1)
};

// Ağdan dönme profili çıkarır. tolerance: profil sadeleştirme toleransı (mm)
bool extractProfile(const Mesh &mesh, const ProfileSetup &setup, Profile &out, QString *error = nullptr,
                    double tolerance = 0.002);
int guessAxis(const Mesh &mesh);
// 2D çizimden (yarım profil veya tam kesit) dönme profili. Alın: frontAtMax ise çizimin sağ ucu
bool extractProfile2D(const Drawing2D &d, const ProfileSetup &setup, Profile &out, QString *error = nullptr,
                      double tolerance = 0.002);
// Profili döndürerek üçgen ağ üretir (test parçası ve 3D görünüm)
Mesh revolve(const Poly &outer, const Poly &inner, int segments = 72);
// Test parçası: kademeli mil (pahlar, yay, kanal, delik). Eksen Z, alın üstte (z = 0)
Mesh makeTestShaft();

// ---- Kütük ----
struct Stock {
    double diameter = 60;   // Çubuk çapı
    double length = 80;     // Kütük boyu (alından geriye, alın payı dahil)
    double faceAllow = 1;   // Alın payı: kütük z = +faceAllow'dan başlar
    double boreDia = 0;     // Boru kütük iç çapı (0 = dolu)
    double grip = 20;       // Aynada bağlama boyu (kütüğün arka ucundan)
    double chuckZ() const { return faceAllow - length + grip; }  // Ayna ağzı (çene önü)
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

// ---- Takımlar ----
enum class ToolKind {
    ODTurn,     // Dış tornalama (kaba / bitirme)
    IDTurn,     // İç tornalama (bara)
    ODGroove,   // Dış kanal
    IDGroove,   // İç kanal
    Parting,    // Kesme
    ODThread,   // Dış diş
    IDThread,   // İç diş
    Drill,      // Matkap (eksende)
    CenterDrill,// Punta matkabı
    LiveAxial,  // Tahrikli takım, eksenel (alından) — C ekseni
    LiveRadial, // Tahrikli takım, radyal (yandan) — C ekseni
    Count
};
QStringList toolKindNames();
QString toolKindName(ToolKind k);

struct Tool {
    int station = 1;        // Taret istasyonu (T0101'deki ilk 01)
    int offset = 0;         // Ofset no (0 = istasyonla aynı)
    QString name;
    ToolKind kind = ToolKind::ODTurn;
    QString insert = QStringLiteral("CNMG 120408");  // Kesici uç kodu
    QChar shape = 'C';      // Uç şekli: C (80°), D (55°), V (35°), W (80°), T (60°), S (90°), R (yuvarlak)
    double noseR = 0.8;     // Uç radyusu
    double kappa = 95;      // Yaklaşma açısı (tutucu), derece
    double width = 3;       // Kanal / kesme ucu genişliği
    double depthMax = 15;   // Kanal / kesme en büyük derinlik (yarıçap)
    double dia = 10;        // Matkap / tahrikli takım çapı; bara için en küçük delik çapı
    double pointAngle = 118;// Matkap uç açısı
    QString holder = QStringLiteral("PCLNR 2525M12");
    bool refLeft = true;    // Kanal / kesme: ölçü köşesi sol (ayna tarafı); değilse sağ
    double vc = 200;        // Önerilen kesme hızı (m/dk)
    double feed = 0.25;     // Önerilen ilerleme (mm/dev)
    double doc = 2;         // Önerilen paso (yarıçap, mm)
    int tNumber() const { return station; }
    int offsetNo() const { return offset > 0 ? offset : station; }
    QString tCode() const;  // "T0101"
    double insertAngle() const;      // Uç açısı ε (derece)
    double maxDescentDeg() const;    // Kopyalamada inebileceği en büyük açı (derece)
    bool isTurning() const { return kind == ToolKind::ODTurn || kind == ToolKind::IDTurn; }
    bool isInternal() const { return kind == ToolKind::IDTurn || kind == ToolKind::IDGroove || kind == ToolKind::IDThread; }
    bool isLive() const { return kind == ToolKind::LiveAxial || kind == ToolKind::LiveRadial; }
    // Simülasyonda takım şekli: referans noktası (yol noktası) orijinde, (z, r)
    Poly shape2D() const;
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};
std::vector<Tool> standardTools();  // SL2500BM için örnek taret (12 istasyon)

// ---- İşlemler ----
enum class OpKind {
    Face,        // Alın tornalama
    RoughOD,     // Dış kaba
    FinishOD,    // Dış bitirme
    RoughID,     // İç kaba
    FinishID,    // İç bitirme
    GrooveOD,    // Dış kanal
    GrooveID,    // İç kanal
    Part,        // Kesme (parting)
    ThreadOD,    // Dış diş (G76)
    ThreadID,    // İç diş (G76)
    Drill,       // Eksenel delme (G74 / G01)
    CenterDrill, // Punta
    CDrillAxial, // C ekseni eksenel delik (G83, tahrikli takım)
    CDrillRadial,// C ekseni radyal delik (G87, tahrikli takım)
    Count
};
QStringList opKindNames();
QString opKindName(OpKind k);
ToolKind defaultToolKind(OpKind k);
bool toolFits(OpKind op, ToolKind tool);

struct Move {
    enum Type { Rapid, Feed, Thread } type = Feed;
    double z = 0, r = 0;      // Takım referans noktası (uç radyusu merkezi değil; NC'ye yazılan nokta)
    double feedPct = 100;
    double c = 0;             // C ekseni açısı (derece; yalnız C ekseni işlemlerinde)
    double y = 0;             // Radyal delikte ... (kullanılmıyor)
};

struct OpParams {
    int station = 1;
    bool css = true;         // Sabit kesme hızı (G96)
    double vc = 200;         // m/dk (G96) veya devir (G97, css = false)
    int rpm = 1000;          // css = false iken devir
    int maxRpm = 3000;       // G50 devir sınırı
    double feed = 0.25;      // mm/dev
    bool coolant = true;
    QString comment;

    double doc = 2;          // Paso (yarıçap) / alın pasosu (Z)
    double allowX = 0.4;     // X payı (çap)
    double allowZ = 0.1;     // Z payı
    double retract = 1;      // Pasodan geri çekilme (45°)
    double clearance = 2;    // Güvenlik mesafesi (malzemeden)
    bool limitZ = false;     // İşleme sınırı Z: zFrom..zTo arası
    double zFrom = 0, zTo = -50;
    bool profilePass = true; // Kaba: son paso profili izler (pay bırakarak)
    bool useCycle = false;   // Kaba: G71 çevrimi (profil uygunsa)
    double startDia = 0;     // İç kaba başlangıç çapı (0 = otomatik: kütük deliği / matkap)
    double faceToDia = -1;   // Alın: bitiş çapı (-1 = merkeze kadar, -2 R)
    int finishPasses = 1;    // Bitirme: paso sayısı

    // Kanal / kesme
    bool autoGroove = true;  // Profildeki kanalları otomatik bul
    double grooveZ = -20;    // Kanal sağ kenarı (alın tarafı) Z
    double grooveWidth = 5;  // Kanal genişliği
    double grooveDia = 40;   // Kanal dip çapı
    double stepPct = 80;     // Yan kayma (% uç genişliği)
    double peck = 0;         // Gagalama (0 = yok)
    double partDia = -1;     // Kesme bitiş çapı (-1 = merkez)
    double slowDist = 2;     // Kesme: son mm'lerde ilerleme yüzdesi
    double slowPct = 50;

    // Diş
    double pitch = 1.5;
    double threadDia = 20;   // Nominal (büyük) çap
    double threadZ0 = 0;     // Diş başlangıcı (alın tarafı)
    double threadZ1 = -20;   // Diş sonu
    double threadDepth = 0;  // Diş yüksekliği (0 = ISO: dış 0.6134P, iç 0.5413P)
    double firstCut = 0.35;  // İlk paso derinliği (yarıçap)
    double minCut = 0.05;    // En küçük paso
    double finishAllow = 0.05;
    int springPasses = 1;    // Bitirme (boş) paso sayısı
    int infeedAngle = 60;    // Takım açısı (G76 P..aa)
    double chamferOut = 1.0; // Diş çıkış pahı (adım katı, G76 P..rr /10)
    bool autoThread = true;  // Diş çapı ve boyu profilden

    // Delme
    double depth = 20;       // Delik derinliği (uç)
    bool fullDiaDepth = false; // Derinlik tam çapta
    double dwell = 0;        // Dipte bekleme (sn)

    // C ekseni
    double pcd = 40;         // Delik daire çapı (eksenel) / radyal delikte Z konumu için cap
    int holeCount = 4;
    double startAngle = 0;
    double radialZ = -10;    // Radyal delik Z konumu
    int liveRpm = 2000;      // Tahrikli takım devri
    double liveFeed = 100;   // mm/dk

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

struct Operation {
    OpKind kind = OpKind::RoughOD;
    QString name;
    OpParams p;
    std::vector<Move> moves;
    QStringList warnings;
    // NC çıktı için ek bilgi
    Poly cycleContour;        // G71/G70 için profil (takım ucu noktaları), boşsa açık yol yazılır
    double threadRootR = 0, threadMajorR = 0, threadHeight = 0;
    bool dirty = true;
    QString title() const { return name.isEmpty() ? opKindName(kind) : name; }
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

struct Job {
    Profile profile;
    ProfileSetup setup;
    int source = 0;               // Profil kaynağı: 0 3D model (STEP / STL), 1 2D çizim (DXF / DWG)
    Stock stock;
    std::vector<Tool> tools;
    std::vector<Operation> ops;
    const Tool *tool(int station) const;
    QJsonObject toJson() const;   // profil hariç (modelden yeniden çıkarılır)
    void fromJson(const QJsonObject &o);
};

// Varsayılan ayarlarla yeni işlem (takım seçili, profile göre)
Operation makeOperation(OpKind k, const Job &job);
// İşlemi hesaplar (moves, warnings). index: job.ops içindeki sırası (önceki işlemlere bakmak için)
bool compute(Operation &op, const Job &job, int index);

// ---- Simülasyon ----
using Region = std::vector<Poly>;
Region stockRegion(const Stock &s);
Region partRegion(const Profile &p);
// Bir hareketin süpürdüğü alan (takım şekli iki uç arasında)
Poly sweep(const Poly &toolShape, const Move &a, const Move &b);
struct SimResult {
    Region remaining;         // Kalan malzeme
    QStringList warnings;     // Çarpışma / parçaya dalma
    double gougeArea = 0;
};
// ops'ları sırayla simüle eder. upToOp / upToMove: bu işlemin bu hareketine kadar (-1: tümü)
SimResult simulate(const Job &job, int upToOp = -1, int upToMove = -1);
double cycleMinutes(const Job &job, double rapidMmMin = 24000);

// ---- Fanuc 0i-TF Plus torna postu ----
struct PostSettings {
    int programNumber = 1000;
    QString programName = QStringLiteral("FURCAM TORNA");
    QString shopName;
    int maxRpm = 4000;           // Makine iş mili sınırı
    bool spindleCCW = false;     // true: M04
    bool g28Home = true;         // Takım değişiminde G28 U0. / G28 W0.
    double toolChangeX = 200, toolChangeZ = 150;  // g28Home false ise G00 bu noktaya (çap, Z)
    bool optionalStop = true;    // İşlemler arası M01
    bool chipConveyor = false;   // M33 / M34
    bool arcs = true;            // G02 / G03
    double tolerance = 0.005;
    QString cAxisOn;             // C ekseni açma kodu (boşsa yazılmaz)
    QString cAxisOff;
    int liveDir = 13;            // Tahrikli takım yönü: 13 (M13) / 14 (M14)
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};
QString postFanuc(const Job &job, const PostSettings &s, QStringList *warnings = nullptr);

}  // namespace lathe
