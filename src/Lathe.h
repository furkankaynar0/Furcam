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
#include <algorithm>
#include <functional>
#include <memory>
#include <array>
#include <QMatrix4x4>
#include <QStringList>
#include <memory>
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
    // Ayar / Taşı-Dön: modele profil çıkarımından önce uygulanan döndürme (satır sıralı 4x4)
    std::array<double, 16> rot{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // Sıfırlama: NC Z0 noktası. datumRef 0 Parça / 1 Kütük, datumEnd 0 Ön / 1 Arka
    int datumRef = 0, datumEnd = 0;
    QMatrix4x4 rotation() const;
    void setRotation(const QMatrix4x4 &m);
    bool hasRotation() const;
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
// Profildeki girintiler (kanal / alt kesim): (arka z, ön z) çiftleri, alından geriye
std::vector<std::pair<double, double>> profileRecesses(const Profile &prof, bool outside);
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
    Knurl,      // Tırtıl (teker): width = teker genişliği, dia = teker çapı, pitch = adım
    Polygon,    // Poligon tornalama kafası (tahrikli, ekseni mile paralel): dia = uç dairesi, teeth = uç sayısı
    Broach,     // Kama kanalı vurma kalemi: width = kanal genişliği, dia = en küçük delik
    Count
};
QStringList toolKindNames();
QString toolKindName(ToolKind k);

struct Tool {
    int station = 1;        // Taret istasyonu (T0101'deki ilk 01)
    int offset = 0;         // Ofset no (0 = istasyonla aynı)
    QString name;
    bool favorite = false;  // Depoda "Sık Kullanılanlar" sekmesinde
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
    double edgeLen = 12;    // Kesici kenar uzunluğu (ISO boyut, mm)
    double ic = 0;          // İç teğet çember çapı (0 = uç şekli ve kenardan hesap)
    bool refLeft = true;    // Kanal / kesme: ölçü köşesi sol (ayna tarafı); değilse sağ
    // EdgeCAM "Torna Takımı" alanları
    int orient = 0;         // Oryantasyon: 0 Radyal, 1 Eksenel, 2 Ters Eksenel, 3 Açı, 4 Ters Radyal
    double orientAngle = 0; // Oryantasyon "Açı" iken (derece)
    bool handRight = false; // Takım yönü: false Sol (L), true Sağ (R)
    bool flipped = false;   // Ters
    int centerline = 0;     // Merkezçizgisi yönü: 0 Yok, 1 +X, 2 -X
    bool feedPerMin = false;// İlerleme tipi: false Turda (mm/dev), true Dakikada (mm/dk)
    QString clampDesc;      // Bağlama tanımı
    QString groupCode, codeNo;
    QString library;        // Takım deposundaki adı (Bul... ile seçildiyse)
    // Tutucu geometrisi (SL2500BM: dış kalemler 25x25 kare saplı, iç kalemler yuvarlak saplı bara)
    bool roundShank = false;// Yuvarlak sap (bara, matkap tutucu)
    double shankB = 25;     // Kare sap genişliği b (Z yönünde) / yuvarlak sap çapı D
    double shankH = 25;     // Kare sap yüksekliği h
    double holderL = 150;   // Toplam boy l1 (ISO boy harfi: M = 150, S = 250 ...)
    double holderF = 32;    // Uç ile sapın dış kenarı arası f (bara: uç ile bara ekseni arası)
    double headL = 32;      // Kafa boyu l2 (uçtan sapa)
    bool endMill = false;   // Tahrikli takım: parmak freze (değilse matkap)
    double fluteLen = 20;   // Parmak freze kesme boyu
    bool tap = false;       // Kılavuz (Matkap ya da tahrikli takım türünde): çap = diş anma çapı
    double pitch = 1.25;    // Kılavuz / tırtıl adımı (mm)
    int teeth = 3;          // Poligon kafasında uç sayısı
    double tapDrillDia() const { return std::max(0.1, dia - pitch); }  // Diş altı matkabı (metrik)
    double vc = 200;        // Önerilen kesme hızı (m/dk)
    double feed = 0.25;     // Önerilen ilerleme (mm/dev)
    double doc = 2;         // Önerilen paso (yarıçap, mm)
    int tNumber() const { return station; }
    int offsetNo() const { return offset > 0 ? offset : station; }
    QString tCode() const;  // "T0101"
    double insertAngle() const;      // Uç açısı ε (derece)
    double icDia() const;            // İç teğet çember (girilmediyse hesaplanır)
    QString shapeName() const;       // "C - 80° Eşkenar Dörtgen"
    // ISO uç kodundan (ör. CNMG 120408, DCMT 11T304) şekil, kenar ve radyus
    bool applyIsoInsert(const QString &code);
    double maxDescentDeg() const;    // Kopyalamada inebileceği en büyük açı (derece)
    bool isTurning() const { return kind == ToolKind::ODTurn || kind == ToolKind::IDTurn; }
    bool isInternal() const { return kind == ToolKind::IDTurn || kind == ToolKind::IDGroove || kind == ToolKind::IDThread || kind == ToolKind::Broach; }
    bool isLive() const { return kind == ToolKind::LiveAxial || kind == ToolKind::LiveRadial; }
    // Simülasyonda takım şekli: referans noktası (yol noktası) orijinde, (z, r)
    Poly shape2D() const;
    // Tutucu (sap + kafa) çokgenleri, shape2D ile aynı yerel koordinatlarda (simülasyon ve resimler)
    std::vector<Poly> holder2D() const;
    // Tutucu kodundan (PCLNR 2525M12, S20S-SCLCR09, SIR 0016M11 ...) sap ölçüleri
    void deriveHolder();
    QString shankText() const;       // "25x25" / "Ø20"
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};
std::vector<Tool> standardTools();  // SL2500BM için örnek taret (12 istasyon)
std::vector<Tool> standardCatalog(); // Takım deposu: ISO standart tutucu / uç kataloğu
QString shapeName(QChar shape);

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
    StraightTurn,   // Düz tornalama (çapa / boya, G90 / G94)
    WaveTurn,       // Dalgaformu tornalama (rampa girişli, değişken paso)
    RoughProfile,   // Kaba profil (profili kaydırarak, G73)
    ThreadProfile,  // Diş profili (G32, konik)
    FinishGroove,   // Finish kanal
    FaceGrooveRough,// Yan kaba kanal (alında, eksenel takım, G74)
    FaceGrooveFinish,// Yan finish kanal
    CMillFace,      // C ekseni alından freze: cep / kontur (G12.1 kutupsal enterpolasyon, eksenel parmak freze)
    CMillSide,      // C ekseni yandan freze: kama kanalı / çevre cebi (G07.1 silindirik enterpolasyon, radyal parmak freze)
    Tap,            // Eksende kılavuz (G84, ana mil)
    CTapAxial,      // C ekseni alından kılavuz (G84, tahrikli takım)
    CTapRadial,     // C ekseni yandan kılavuz (G88, tahrikli takım)
    Knurl,          // Tırtıl
    Polygon,        // Poligon tornalama (G51.2)
    KeySlot,        // Delik içine kama kanalı vurma (iş mili durur, C ekseni kilitli)
    Count
};
QStringList opKindNames();
// İşlemin takımı iç (bara) mı? Yeni çevrimlerde takımdan anlaşılır
bool opIsOutside(OpKind k, const Tool *t);
// Dış / iç eşi (Kaba Tornalama -> dış / iç kaba). Eşi yoksa k
OpKind sideVariant(OpKind k, bool internal);
QString opKindName(OpKind k);
ToolKind defaultToolKind(OpKind k);
bool toolFits(OpKind op, ToolKind tool);
bool toolFits(OpKind op, const Tool &t);  // kılavuz / matkap / parmak freze ayrımıyla
// İşlem "Z aralığı" ayarını kullanır mı? Tek Z'de çalışan (alın, kesme, radyal delik) ya da derinliği zaten
// kendi kutusunda olan (punta, eksenel delik, yan kanal) işlemlerde yoktur
bool opHasZRange(OpKind k);
// Profil dışı işlemlerde (alın, düz, kanal, kesme) işlem başı / sonu Giriş-Çıkış (açı + uzunluk)
bool opHasSimpleLeads(OpKind k);
// Devir dalgalandırma (M180) seçilebilen işlemler
bool opHasSpeedWave(OpKind k);

struct Move {
    enum Type { Rapid, Feed, Thread } type = Feed;
    double z = 0, r = 0;      // Takım referans noktası (uç radyusu merkezi değil; NC'ye yazılan nokta)
    double feedPct = 100;
    double c = 0;             // C ekseni açısı (derece; yalnız C ekseni işlemlerinde)
    double y = 0;             // Radyal delikte ... (kullanılmıyor)
};

struct OpParams {
    int station = 1;
    bool css = false;        // Sabit kesme hızı (G96). Furkan: tüm işlemler G97 sabit devir; eski projelerde true olabilir, post G97'ye çevirir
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
    bool limitZ = false;     // Eski "Kısmi işleme" Z sınırı: v0.38'den beri kullanılmaz (okunur, yok sayılır)
    double zFrom = 0, zTo = -50;
    // Yalnız seçilen Z aralığını işle (açık değilse yola ve NC'ye etkisi yoktur). Z'ler parça alnına göre, zrFrom > zrTo.
    // zrFrom >= 0: alından (kütük alnından) başlar. Aralığın önünde / arkasında kalan malzeme önceki işlemlerden bilinir, takım değmez
    bool zRange = false;
    double zrFrom = 0, zrTo = -20;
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
    int partCorner = 0;      // Kesme: NC'deki Z hangi köşeden: 0 takımdaki ayar, 1 sol (ayna tarafı), 2 sağ
    // Kesme: çubuğu kater ile çekip seri işleme (WHILE). Kater kanala girer, ayna açılır, çubuk pullZ'ye çekilir, kesme biter
    bool barPull = false;
    int pullCount = 10;          // Toplam adet
    double pullDepth = 2.5;      // Çekmeden önce giriş derinliği (parçanın arka çapından, yarıçapta)
    double pullZ = 0.5;          // Çekilince yeni çubuk alnının Z'si (parça alnına göre)
    bool pullLast = false;       // Son parçada da çek (çubuk yeni partiye hazır kalır)
    bool pullCounter = true;     // Tezgah ekranındaki parça sayacı: #3901 biten parça, #3902 istenen adet
    bool pullM30Counts = true;   // M30 da sayacı artırıyor (parametre 6700#0 = 0): son parçayı M30 sayar
    double pullDwellStop = 2;    // M05'ten sonra bekleme (sn). 0: G04 yazılmaz
    double pullDwellOpen = 1.5;  // Ayna açtıktan sonra
    double pullDwellClose = 1.5; // Ayna kapattıktan sonra
    double pullDwellStart = 1;   // Devir verdikten sonra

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
    int threadStd = 0;       // Standart diş tablosu (ThreadStd), 0 = elle
    QString threadSize;      // Tablodaki ölçü ("R 1/2")
    double threadTaper = 0;  // Konik diş: çapta koniklik (1:16 = 0.0625); threadDia başlangıç Z'sindeki çap
    bool speedWave = false;  // Devir dalgalandırma (M180 / M181): titreşimi keser

    // Tırtıl (adım: pitch, dipte bekleme: dwell)
    double knurlDia = 30;    // Tırtıldan önceki çap
    double knurlZ0 = 0, knurlZ1 = -15;
    double knurlDepth = 0;   // Dalma, yarıçapta (0 = adımdan)
    bool knurlCross = false; // Çapraz (RGE), değilse düz (RAA)
    // Poligon
    int polySides = 6;
    double polyAF = 17;      // Anahtar ağzı
    double polyDia = 0;      // Önce tornalanan çap (0 = kütük çapı)
    double polyZ0 = 0, polyZ1 = -10;
    bool polyReverse = false;// Takım dönüş yönü ters (Q eksi)
    // Kama kanalı vurma (adet: holeCount, açı: startAngle, boş vuruş: springPasses, hız: liveFeed)
    double keyBore = 20, keyWidth = 6, keyDepth = 2.8;
    double keyZ0 = 0, keyZ1 = -20;
    double keyStep = 0.05;   // Her vuruşta dalma (yarıçapta)

    // Delme
    double depth = 20;       // Delik derinliği (uç)
    bool fullDiaDepth = false; // Derinlik tam çapta
    double dwell = 0;        // Dipte bekleme (sn)
    // Delme çevrimi (Fanuc 0i-TF): 0 G74 gagalama, 1 G83 gagalama (her pasoda dışarı), 2 G83 tek dalış,
    // 3 G81 tek dalış, 4 G01 açık yol
    int drillCycle = 0;
    bool rpmDirect = false;  // Delme / diş: devir doğrudan p.rpm (eski kayıtlarda kesme hızından hesaplanırdı)

    // C ekseni
    double pcd = 40;         // Delik daire çapı (eksenel) / radyal delikte Z konumu için cap
    int holeCount = 4;
    double startAngle = 0;
    double radialZ = -10;    // Radyal delik Z konumu
    int liveRpm = 2000;      // Tahrikli takım devri
    double liveFeed = 100;   // mm/dk
    // C ekseni freze (G12.1 / G07.1)
    double millDoc = 1.0;        // Paso: alında Z, yanda X (yarıçap)
    double millStepPct = 50;     // Yan kayma (% takım çapı)
    double millSideAllow = 0;    // Yan pay
    double millFloorAllow = 0;   // Taban payı
    double millPlungePct = 30;   // Dalma ilerlemesi (% ilerleme)
    int millSideMode = 0;        // Yandan: 0 C bölüntülü Z pasoları (fren takılı, kesin), 1 G07.1 silindirik enterpolasyon

    // ---- EdgeCAM düzeni (Genel / Yaklaşma-Bağlantı / Kontrol) ----
    bool useConstOffset = false;  // Sabit ofset: X ve Z ofset yerine her yöne eşit pay
    double constOffset = 0.2;
    bool evenDoc = true;          // Kesim stratejileri: pasoları eşit dağıt
    bool stepCleanup = false;     // Kesim stratejileri: her paso sonunda kademeyi profil boyunca temizle
    int stockMode = 0;            // Kütük seçenekleri: 0 kütük, 1 önceki işlemlerden kalan malzeme (boşta kesmeyi atla)
    int compMode = 0;             // Radyus telafisi: 0 Telafi (CAM), 1 Kontrol (G41 / G42), 2 Kapalı
    int approachType = 1;         // 0 İlerleme hızında, 1 Boşta güvenli, 2 Boşta direk, 3 Yüksek hızda direk
    double feedPct = 100;         // İlerleme yüzdesi
    double plungePct = 100;       // Dalma ilerlemesi yüzdesi
    bool leadRadiusAsDoc = false; // Yaklaşma yarıçapı kesme derinliği ile aynı
    double leadInAngle = 90, leadInLen = 1, leadInRadius = 0;
    double leadOutAngle = 0, leadOutLen = 0, leadOutRadius = 0;  // leadOutLen: çıkış uzunluğu (0: düz çıkış yok)
    double retractAngle = 45;     // Geri çekilme açısı (retract = mesafe)
    bool extStartStock = true;    // Profil uzat: kütükten başlangıç
    bool extEndStock = false;     // Profil uzat: kütükten bitiş
    double extStart = 0, extEnd = 0;
    int linkType = 1;             // Bağlantı: 0 İlerleme, 1 Boşta
    bool toolAngleLimit = true;   // Takım açısına göre işle
    double toolWidthOverride = 0; // Takım genişliğini değiştir (0 = takımdaki)
    int cutDir = 0;               // Kesim yönü: 0 Otomatik, 1 Boyuna (-Z), 2 Alından (-X)
    double minCutLen = 0;         // Gelişmiş: bundan kısa pasoları atla
    double lastDoc = 0;           // Gelişmiş: son kaba paso derinliği (0 = eşit)
    bool limitX = false;          // Eski "Kısmi işleme" çap aralığı: v0.38'den beri kullanılmaz
    double xMin = 0, xMax = 1000;
    // Yeni çevrimler
    double straightDia = 40;      // Düz tornalama hedef çapı
    double straightZ = 0;         // Düz tornalama (alından) hedef Z
    double rampAngle = 15;        // Dalgaformu: rampa açısı
    double docMinPct = 60;        // Dalgaformu: en küçük paso (%)
    double profileShiftX = 0;     // Kaba profil: X kaydırma (yarıçap, 0 = otomatik kütükten)
    double profileShiftZ = 0;     // Kaba profil: Z kaydırma
    double threadDia2 = 0;        // Diş profili: bitişteki çap (0 = silindirik)
    int threadStarts = 1;         // Diş ağız sayısı
    bool flankInfeed = true;      // Diş profili: yanaktan dalma (değiştirilmiş yanak)
    double grooveFinishAllow = 0.1; // Kaba kanal: bitirme payı
    bool grooveFinishPass = true;   // Kaba kanal: sonunda bitirme pasosu
    int grooveOrder = 0;            // Kaba kanal dalma sırası: 0 sağdan sola, 1 ortadan iki yana, 2 ada bırak (önce atlayarak, sonra adalar)
    double fgInnerDia = 30, fgOuterDia = 40, fgDepth = 3, fgFaceZ = 0;  // Yan (alın) kanal
    // Kesim Stratejileri (EdgeCAM)
    bool ignoreUndercuts = true;  // Terskesimleri yoksay: takım geriye doğru inen (alt kesim) bölgelere girmez
    int roughStrategy = 0;        // Strateji: 0 Standart, 1 Azalan paso
    double docDecrement = 0.2;    // Azalma: her pasoda paso bu kadar azalır
    double docMin = 0.5;          // Minimum paso miktarı (azalan pasoda)
    bool avoidNotch = false;      // Çentikten kaçın: paso derinliği değişken (uçta çentik aşınması tek yerde olmaz)
    // İç kaba: delik delmeden, alından X yönünde (dolu malzemeden). Her Z pasosunda merkezden dışa / dıştan merkeze
    bool idFromSolid = false;
    int idSolidMode = 1;          // 0 Tek yön (merkezden dışa), 1 Zikzak (X yukarı - aşağı)
    double idSolidStep = 1.0;     // Z pasosu (mm)

    // Dişin işlenen boyu ve girişteki başlangıç Z'si (Z aralığı varsa ona göre; adım adım kaydırılır ki diş aynı yerden tutsun)
    double threadEndZ() const { return zRange ? std::max(threadZ1, zrTo) : threadZ1; }
    double threadStartZ(int starts = 1) const;

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

// C ekseni freze unsurunun geometrisi (STEP modelinin kesitlerinden; işlem bundan hesaplanır, projeyle kaydedilir)
// Alın (type 0): dilimler zs[i] > zs[i+1]; her dilimde alınacak bölge ve takımın girmemesi gereken parça (u, v):
// u = r cos C, v = r sin C. Yan (type 1): açı ızgarası (derece), her dilim ve açıda parça yüzeyinin yarıçapı.
struct MillGeom {
    int type = -1;                            // -1 yok, 0 alın, 1 yan
    bool open = false;                        // alın: dış çevreye açık (anahtar ağzı / altıgen)
    std::vector<double> zs;
    std::vector<std::vector<Poly>> remove;    // alın: dilim başına alınacak bölge
    std::vector<std::vector<Poly>> keepOut;   // alın: dilim ve üstündeki parça (takım gövdesi girmez)
    double a0 = 0, da = 0.25;                 // yan: ilk açı, adım (derece)
    int na = 0;
    std::vector<double> rs;                   // yan: [dilim * na + j] parça yüzeyi yarıçapı
    std::vector<double> rOut;                 // yan: dilim başına tornalanmış yarıçap
    bool valid() const { return type >= 0 && zs.size() >= 2; }
    double zTop() const { return zs.empty() ? 0 : zs.front(); }
    double zBottom() const { return zs.empty() ? 0 : zs.back(); }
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
    Poly compContour;         // Radyus telafisi Kontrol / Kapalı: telafisiz profil (pay dahil)
    double cycleShiftX = 0, cycleShiftZ = 0;  // G73: toplam kaydırma (yarıçap / Z)
    int cyclePasses = 0;      // G73 R
    bool facingCycle = false; // Kaba: alından kesim (G72)
    // NC çevrimleri: hareket aralığı [from, to) post'ta çevrimle yazılır
    // type 0 G75 kanal, 1 G74 alın kanalı, 2 G90 boyuna, 3 G94 alın
    struct NcCycle {
        int type = 0, from = 0, to = 0;
        double zA = 0, rA = 0;            // başlangıç noktası (çevrim sonunda buraya döner)
        double zB = 0, rB = 0;            // kanal: bitiş köşesi
        double step = 0, peck = 0;
        std::vector<QPointF> pts;         // G90 / G94 pasoları (z, r)
    };
    std::vector<NcCycle> cycles;
    MillGeom mill;            // C ekseni freze: unsurdan gelen geometri (girdi, kaydedilir)
    bool dirty = true;
    QString title() const { return name.isEmpty() ? opKindName(kind) : name; }
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

struct Job {
    Profile profile;
    ProfileSetup setup;
    int material = 0;             // latheMaterials() sırası; kesme hızı çarpanı
    int source = 0;               // Profil kaynağı: 0 3D model (STEP / STL), 1 2D çizim (DXF / DWG)
    Stock stock;
    std::vector<Tool> tools;
    std::vector<Operation> ops;
    const Tool *tool(int station) const;
    QJsonObject toJson() const;   // profil hariç (modelden yeniden çıkarılır)
    void fromJson(const QJsonObject &o);
};

// Malzeme listesi (Ayar paneli) ve kesme hızı çarpanı
QStringList latheMaterials();
double materialVcFactor(int material);
// G97 devri için referans çap: dış işlemlerde kütük çapı, iç işlemlerde delik çapı, kanalda kanal çapı
double rpmRefDia(const Operation &op, const Job &job);
// Kesme hızından (m/dk) devir, sınırla
int rpmFromVc(double vc, double dia, int cap);
// NC programı Z0 noktasının torna z'si (Sıfırlama: Parça / Kütük, Ön / Arka)
double datumZ(const Job &job);

// Varsayılan ayarlarla yeni işlem (takım seçili, profile göre)
Operation makeOperation(OpKind k, const Job &job);
// İşlemi hesaplar (moves, warnings). index: job.ops içindeki sırası (önceki işlemlere bakmak için)
bool compute(Operation &op, const Job &job, int index);
bool isCMill(OpKind k);
bool isTap(OpKind k);
bool isCDrill(OpKind k);  // tahrikli takımla delik ya da kılavuz
// C ekseni freze takım yolu (LatheMill.cpp)
// openTop: alından frezede takımın hızlı inebileceği en alt Z (Z aralığı seçiliyken üstte malzeme kalmış olabilir)
void computeCMill(Operation &op, const Job &job, const Tool &t, double openTop = -1e30);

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
// Oynatma için hızlı sürüm: önceki çağrıların ara kayıtlarından devam eder (iş değişince yeni önbellek kullanın)
struct SimCache;
std::shared_ptr<SimCache> makeSimCache();
SimResult simulate(const Job &job, int upToOp, int upToMove, SimCache *cache);
// Süre tahmininin tezgah değerleri (CycleTime ayarından gelir)
struct CycleRates {
    double rapid = 24000;        // mm/dk
    double toolChangeMin = 0.05;
    double factor = 1;           // ölçülen sürelerden gelen düzeltme
};
CycleRates &cycleRates();
// rapidMmMin verilirse ham hesap (kesme süresi için): düzeltme uygulanmaz
double cycleMinutes(const Job &job, double rapidMmMin = -1);

struct PostSettings;
// Çubuk çekme (Kesme > barPull) programa yazılıyorsa: hangi işlemin hangi hareketinde, hangi yarıçapta ve kaç mm
struct BarPullInfo {
    int op = -1, move = -1;
    double r = 0, dz = 0;
};
BarPullInfo barPullInfo(const Job &job, const PostSettings &s);

// ---- Fanuc 0i-TF Plus torna postu ----
struct PostSettings {
    int programNumber = 1000;
    QString programName = QStringLiteral("FURCAM TORNA");
    QString shopName;
    int maxRpm = 4000;           // Makine iş mili sınırı
    bool spindleCCW = false;     // true: M04
    bool g28Home = true;         // Takım değişiminde G28 U0. / G28 W0.
    bool g28OneLine = false;     // true: G28 U0. W0. tek satırda (iki eksen birlikte), false: alt alta (önce X, sonra Z)
    double toolChangeX = 200, toolChangeZ = 150;  // g28Home false ise G00 bu noktaya (çap, Z)
    bool optionalStop = true;    // İşlemler arası M01
    bool chipConveyor = false;   // M33 / M34
    bool arcs = true;            // G02 / G03
    double tolerance = 0.005;
    QString cAxisOn;             // C ekseni açma kodu (boşsa yazılmaz)
    QString cAxisOff;
    int liveDir = 13;            // Tahrikli takım yönü: 13 (M13) / 14 (M14)
    // Rijit kılavuz kodu, G84 / G88 öncesi S ile yazılır. Boş: yazılmaz (yüzer tutucu)
    QString tapM = QStringLiteral("M29"), liveTapM = QStringLiteral("M29");
    double polarRapidFeed = 3000;// G12.1 / G07.1 içinde G00 yazılamaz: boşta hareketler G01 bu ilerlemeyle (mm/dk)
    int workOffset = 54;         // İş koordinatı G54..G59 (program başında yazılır)
    // Çubuk sürücü (bar feed): program sonunda dayama takımıyla çubuk sürülür, program başa döner (M99)
    bool barFeed = false;
    int barStopStation = 0;      // Dayama takımı istasyonu (0 = yok)
    double barStopZ = 0;         // Dayamanın Z'si (bir sonraki parçanın kütük ön yüzü; alın payı kadar önde)
    double barDwell = 1.0;       // Ayna aç / kapa sonrası bekleme (sn)
    QString barOpenM = QStringLiteral("M11"), barCloseM = QStringLiteral("M10"); // Ayna aç / kapa (Furkan'ın tezgahı)
    QString barPushM;            // Çubuk sürücüye "sür" kodu (boş: yazılmaz)
    QString partCountM;          // Parça sayacı (boş: yazılmaz)
    bool barLoop = true;         // Sonda M99 ile başa dön (yoksa M30)
    // Parça tutucu (part catcher): kesme işleminde öne / geri
    QString catcherInM, catcherOutM;
    QString polyOnM = QStringLiteral("M61"), polyOffM = QStringLiteral("M62");   // Poligon aç (ana mil - tahrikli) / kapat
    QString waveOnM = QStringLiteral("M180"), waveOffM = QStringLiteral("M181"); // Devir dalgalandırma aç / kapat
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};
QString postFanuc(const Job &job, const PostSettings &s, QStringList *warnings = nullptr);

}  // namespace lathe
