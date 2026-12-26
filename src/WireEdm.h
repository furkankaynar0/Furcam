#pragma once
#include <QJsonObject>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <array>
#include <map>
#include <memory>
#include <vector>
#include "Geometry2D.h"

class Mesh;

// Tel erozyon (2 eksen kontur kesimi).
// DXF'teki kapalı konturlar telle kesilir: başlangıç deliğinden (ya da dışarıdaki bir
// noktadan) konturun üzerine giriş, konturu tam tur kesme, aynı yoldan geri çıkış.
// Postlar: Sodick (Furkan'ın VZ300L örneğine birebir) ve Mitsubishi FX (genel ISO).
namespace wire {

enum class Machine { Sodick = 0, MitsubishiFx = 1 };
// Die (dişi): iç kontur (matris / delik), Punch (erkek): dış kontur (zımba), ikisi telafili (G41/G42).
// OnLine: tel merkezi tam çizginin üstünden gider, telafi yok (G40); açık çizgiler de kesilir.
enum class CutKind { Die = 0, Punch = 1, OnLine = 2 };
// Eksen modu: 2 eksen (dik), sabit açılı konik (G51/G52 A), 4 eksen üst/alt farklı profil (XYUV)
// Step: matriste ağız (kesen kenar) düz, gerisi konik boşluk. Önce boşluk, sonra ağız kesilir.
enum class Axes { Two = 0, Taper = 1, Xyuv = 2, Step = 3 };

// Bitirme (ikinci ve sonraki) pasoları. Kaba paso condCut/eCode/feed/offCut'tur.
struct Pass {
    QString cond;     // Sodick C satırı alanları
    int e = 0;        // Mitsubishi E koşul no
    double feed = 0;  // Mitsubishi F
    double off = 0;   // telafi (mm)
    double tilt = 0;  // Sodick, dik kesim: açı telafisi (derece), 0 yok
};

// Kontura özel ayarlar: her kontur kendi kesim tipini, pasolarını, girişini, bağını ve açısını taşıyabilir.
struct ContourSettings {
    CutKind kind = CutKind::Die;
    bool cw = true;             // Kesim yönü saat yönünde (G02); telafi tarafı buna göre seçilir
    // Kesim koşulları: Sodick'te C kodu satırının alanları (ON OFF IP HRP MAO SV V SF C PIK CTRL WK WT WS WP PC SK)
    QString condApproach = QStringLiteral("012 012 2215 000 250 +045.0 8.0 9105 0 000 0000 025 160 130 045 0000 00");
    QString condCut = QStringLiteral("014 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00");
    int eCode = 1231;           // Mitsubishi FX: E koşul numarası ve ilerleme
    double feed = 2.5;
    double offApproach = 0.01;  // H000 (giriş telafisi, mm)
    double offCut = 0.145;      // H001 (kesim telafisi, mm: tel yarıçapı + kıvılcım aralığı)
    double tiltCut = 0;         // Sodick: kaba pasoda dik kesimin açı telafisi (derece): G42 G52 .. A0.002 .. A0.0 G40 G50
    QString aic;                // Sodick BSA: QAIC(2,1, ...) içindeki değerler, virgülle ("0.1250,002.0,..."); boş: tabloda yok
    std::vector<Pass> skims;    // boşsa tek paso
    bool alternate = false;     // ince pasolar gidiş dönüş: çift pasolar ters yönde (tutma bağında zaten öyledir)
    bool stopForCore = true;    // kaba pasodan sonra M00: göbeği (düşen parçayı) almak için
    double leadLen = 3.0;       // Daire olmayan konturlarda başlangıç noktasının kontura uzaklığı
    double entryAngle = 0.0;    // Dairelerde giriş noktası açısı (derece, merkezden)
    bool leadArc = false;       // Giriş: false = doğru, true = doğru + kontura teğet çeyrek yay
    double leadArcR = 1.0;
    // Pulsuz kesim: bu çaptan küçük matris deliklerinde göbek bırakılmaz, merkezden
    // halkalarla boşaltılır (telafisiz, kaba koşulla), sonra kontur kesilir.
    bool noCore = false;
    double noCoreMaxDia = 6.0;
    double noCoreStep = 0.15;      // halkalar arası (mm), tel çapının yarısı kadar
    double noCoreAllowance = 0.05; // kontura bırakılan pay (telafiye ek, mm)
    int openSide = 0;           // Açık çizgi: 0 ofsetsiz (yalnız çizgi üstünde kesilir), 1 tel solda, 2 tel sağda (gidiş yönüne göre)
    // ---- Açılı kesim (4 eksen) ----
    Axes axes = Axes::Two;
    double taperAngle = 1.0;  // sabit konik açı (derece). Pozitif: kesilen şekil alttan geniş (matriste boşluk açısı)
    double landLen = 5.0;     // Step: düz ağzın boyu (mm)
    double landGap = 0.05;    // Step: konik kesim ağızdan her yanda bu kadar küçük (Furkan'ın 14X30DD programı: 7.1 / 7.15), ağza değmez
    bool landBottom = false;  // Step: ağız parçanın altında (false: üstünde)
    // ---- Tutma bağı ----
    // Konturun sonunda bağ bırakılır: gece bütün konturlar bağa kadar kesilir, program durur (M00), bağlar gündüz kesilir.
    bool tabs = false;
    double tabLen = 3.0;      // bağ boyu (mm); küçük konturda çevrenin dörtte birini geçmez
    bool tabSkims = true;     // ince pasolar da gece (göbek içerideyken); false: göbek alınınca, tam tur
};

// Kontur kontur, ya da işe göre: önce bütün kabalar, sonra göbek ayırma, sonra bütün ince pasolar
enum class Sequence { ByContour = 0, Phases = 1 };

// Parçayı tutan pabuç (üstte) ya da altlık (altta); ölçüler parça yüzünden, yer çizim sıfırından
struct Clamp {
    QPointF at;               // ortası
    double w = 40, d = 25;    // X ve Y boyu
    double h = 20;            // parça yüzünden çıkıntısı
    bool below = false;
};

// Tek tek seçilen konturun türü: Dişi / Erkek ve dik, açılı, ağızlı ya da 4 eksen. Öbür ayarları programdan gelir.
struct CutRole {
    CutKind kind = CutKind::Die;
    Axes axes = Axes::Two;
    double taperAngle = 1.0;
    bool operator==(const CutRole &o) const { return kind == o.kind && axes == o.axes && taperAngle == o.taperAngle; }
};

struct Settings : ContourSettings {
    Machine machine = Machine::Sodick;
    QString programName = QStringLiteral("FURCAM");
    QString opName = QStringLiteral("OP1");
    // Mitsubishi FX: Z1/Z2/Z5 (alt kılavuz, parça kalınlığı, üst kılavuz)
    double z1 = 0.0, z2 = 15.0, z5 = 30.0;
    double exitBack = 0.5;    // G40 çıkışında kontur noktasından başlangıca doğru geri çekilme (mm)
    double areaRate = 12.764; // Süre tahmini için kesim hızı (mm²/dk, kalınlık × uzunluk)
    double offAdjust = 0.0;     // tüm kesim pasolarının ofsetine eklenir (tezgaha özel düzeltme, mm)
    double tp = 12.0;           // Sodick TP (üst kılavuz / iş parçası üst yüzey yüksekliği)
    double tn = 0.0;            // Sodick TN
    // Yay uydurma toleransı (mm). DXF yayları 0.01 kiriş toleransıyla noktalara bölündüğü için
    // kiriş sehimini kabul edecek kadar (yarısı > 0.01) olmalı; noktalar yayın üstünde kalır.
    double tolerance = 0.021;
    // Kesim sırası: 0 en yakın, 1 çizim sırası, 2 soldan sağa (Y'ye göre satırlar), 3 elle (manual)
    int order = 0;
    std::vector<int> manual;             // elle sıra: çizim elemanları; listede olmayanlar en yakın sırasıyla sona
    Sequence sequence = Sequence::ByContour;
    std::array<std::vector<int>, 3> phaseOrder;  // Phases: her aşamanın elle sırası (boşsa kesim sırası)
    double holeDia = 2.0;     // başlangıç deliği çapı (delik listesi, simülasyon)
    // XYUV: U V üst profil ile alt profilin farkı (0) ya da üst profilin kendi koordinatı (1)
    int uvMode = 0;
    // Sodick 4 eksen: 0 iki profil aynı satırda (G141 / G142, "TP düzlemi : TN düzlemi"), 1 G74 ve X Y U V
    int dualFormat = 0;
    // Sodick program biçimi: 0 VZ300L örneği (34KLP2.nc: G54, G00 X0 Y0, N10 N20..),
    // 1 EdgeCAM 2026 örneği (par20.nc: N1 N2.., TP TN işlemin içinde, G54 yok). C ve H satırları ikisinde aynı
    int sodickStyle = 0;
    // 1. biçimde de G54 yazılsın mı (EN66 ve 34KLP2 gibi G90, T94'ten sonra); 0. biçimde hep yazılır
    bool g54 = true;
    // Her göz ve kesimden önce tezgahın kendi programındaki açıklama: ( FIG-1  1ST ALL CIRCUMFERENCE)
    bool figNotes = false;
    double dropOff = -1;      // Sodick: bağ kesiminin (düşürme) ofseti; negatif: kaba ofseti. Kendi H satırına yazılır
    // Sodick köşe stratejisi: kaba pasoda G104 X<değer> .. G105 (50x50 örneği: X1.0); 0 kapalı
    double corner = 0;
    // Sodick BSA (tel aşınma telafisi, 10X10 örneği): H satırlarından sonra QAIC(2,1,..), son T85'ten sonra G149G249
    bool bsa = false;
    // Mitsubishi konik: 0 açı hareket satırında (G41 G01 X Y A1. H1), 1 ayrı satırda G51 / G52 A
    int taperFormat = 0;
    bool taperFlip = false;   // Mitsubishi A'nın işareti ters (denemede tel öbür yana yatarsa)
    double partHeight = 0;    // 4 eksen: alt ve üst profil arası (STL'den), bilgi ve TN için
    std::vector<Clamp> clamps;  // bağlama
    double headDia = 50;      // kılavuz kafasının çapı (ölçülüp girilir)
    double headGap = 0.1;     // kafa ile parça arası
    std::map<int, CutRole> roles;     // çizimde seçilen konturların türü; kendi ayarı (own) varsa o geçerli
    std::map<int, QPointF> entries;   // parçaya girilecek yer: konturun bu noktaya en yakın yerinden girilir
    std::map<int, ContourSettings> own;  // kendi ayarı olan konturlar (çizim elemanı -> ayar)
};
Settings settingsFor(const Settings &s, int item);
QJsonObject contourToJson(const ContourSettings &c);
ContourSettings contourFromJson(const QJsonObject &o, const ContourSettings &base = {});

// Tezgaha göre varsayılanlar (örnek programlardan): Sodick saat yönünde + G42, H001 0.145;
// Mitsubishi saatin tersi + G41, H1 0.165.
Settings defaults(Machine m);

struct Seg {
    bool arc = false;
    bool cw = true;
    QPointF end;
    QPointF center;  // yaylarda
};

// 4 eksende aynı anda kesilen iki parça: alt ve üst profil
struct DualSeg {
    Seg low, up;
};

struct Cut {
    int item = -1;        // Drawing2D::items indeksi
    QPointF start;        // tel geçirme noktası (başlangıç deliği)
    QPointF entry;        // kontur üzerindeki giriş noktası
    std::vector<Seg> segs;  // entry'den başlayıp entry'de biten kontur
    bool rightComp = true;  // G42 (true) / G41
    std::vector<Seg> lead;  // start'tan entry'ye giriş (boşsa düz doğru)
    std::vector<Seg> rough; // pulsuz kesimde start'tan başlayıp start'ta biten boşaltma (telafisiz)
    bool comp = true;       // false: çizgi üstü kesim (G40, telafi yok)
    double taper = 0;       // sabit konik açı (derece, pozitif: alttan geniş), 0 dik
    bool relief = false;    // Step: konik boşluk kesimi, tek paso
    bool cont = false;      // Step: ağız. Tel boşluk kesiminden takılı kalır, göbek zaten düşmüştür
    bool open = false;      // açık çizgi: tel sonda başlangıca dönmez, finish'te biter
    QPointF finish;         // telin işi bitirdiği nokta (kapalı konturda start)
    // 4 eksen XYUV: eşlenik alt / üst noktalar (ilki entry ve üst karşılığı, sonuncusu yine entry)
    std::vector<QPointF> lower, upper;
    std::vector<DualSeg> dual;  // aynı yol doğru ve yaylarla
    std::shared_ptr<const Settings> own;  // kontura özel ayar (yoksa programın ayarı)
    const Settings &of(const Settings &s) const { return own ? *own : s; }
    bool xyuv() const { return !upper.empty() && upper.size() == lower.size(); }
};

// Kesilecek konturları hazırla. items boşsa tüm kapalı konturlar kesilir.
// Sıra: makine sıfırından başlayıp en yakın komşu.
// starts: elle seçilmiş başlangıç deliği (çizim elemanı -> nokta); giriş o noktaya en yakın kontur noktasıdır.
std::vector<Cut> plan(const Drawing2D &d, const Settings &s, const std::vector<int> &items = {}, QStringList *notes = nullptr,
                      const std::map<int, QPointF> &starts = {});


// ---- İş sırası (tutma bağı, simülasyon) ----
// Bir paso: tel from'dan (lead ile) on'a girer, segs'i keser, telafi kapanarak out'a çıkar.
struct Run {
    int cut = 0, pass = 1;      // cuts sırası; 1 kaba, 2.. ince
    bool tab = false;           // bağ kesimi
    bool thread = false;        // önce tel takılır
    bool cutWire = false;       // sonunda tel kesilir
    bool release = false;       // segs bitince göbek serbest kalır
    bool stop = false;          // göbek için M00
    bool custom = false;        // devam programının elle kurulan pasosu
    bool plain = false;         // bilinen biçimde yazılan tam paso (tel aynı kontura art arda girer)
    int phase = 0;              // 0 kaba, 1 göbek ayırma, 2 ince (Phases); bağlı sırada 0 gece, 1 gündüz
    bool right = true, cw = true;
    QPointF from, on, out;
    std::vector<Seg> lead, segs;
};
struct Program {
    std::vector<Run> runs;
    int day = 0;                // gündüz bölümünün ilk pasosu
    double nightMin = 0, dayMin = 0;
    std::vector<double> minutes;  // her pasonun süresi
};
Program schedule(const std::vector<Cut> &cuts, const Settings &s);
int contourNo(const std::vector<Cut> &cuts, int cut);  // 1'den: ağızlı matrisin iki kesimi tek konturdur
int skimCount(const Cut &c, const Settings &s);  // bu konturun ince paso sayısı

double runMinutes(const Run &r, const Cut &c, const Settings &s);
// İnce paso ilerlemesi (mm/dk): tabloda F yoksa (Sodick) kabul edilen değer
double skimFeed(const Settings &s, int pass);

// NC programı. Satır sonu CRLF (tezgahların beklediği gibi).
// marks: her N satırının hangi pasoya ait olduğu. program: schedule() yerine kesilecek pasolar (devam programı)
struct NcMark {
    int n = 0;     // N numarası
    int run = 0;   // Program::runs sırası
    int seg = -1;  // pasonun kaçıncı parçası; -1 konturdan önce, parça sayısı kadar: sonra
    int pt = -1;   // aynısı, 4 eksenli konturda da dolu (simülasyon): konturun kaçıncı hareketi
};
QString post(const std::vector<Cut> &cuts, const Settings &s, std::vector<NcMark> *marks = nullptr, const Program *program = nullptr, const QString &note = {});

// ---- Kaldığı yerden devam ----
struct ResumeAt {
    int run = 0;     // schedule() sırası
    double at = 0;   // pasoda kesilmiş boy (mm)
};
struct Resume {
    std::vector<Cut> cuts;
    Program program;
    QPointF start;       // telin takılacağı yer
    QPointF brk;         // kalınan nokta
    double left = 0;     // bu pasoda kalan boy
    bool backwards = false;  // kalan kısım girişten geriye doğru kesilir
    QStringList notes;
};
ResumeAt resumeFromLine(const std::vector<NcMark> &marks, const Program &pr, int n);
Resume resume(const std::vector<Cut> &cuts, const Settings &s, ResumeAt where);
bool canTab(const Cut &c);
double tabLength(const Cut &c, const Settings &s);
double pathLength(QPointF from, const std::vector<Seg> &segs);

// Toplam kesim uzunluğu (mm)
double cutLength(const std::vector<Cut> &cuts);
// Telin geçtiği yüzden ölçü düzleminin yüksekliği (parça altından): Sodick'te TP, Mitsubishi'de parça altı
double refPlane(const Settings &s, double height);
// Ağızlı kesimde Sodick düzlemleri: TP açının başladığı yer (tabladan), TN konik bölgenin öbür ucu.
// Aynı programda konik ya da 4 eksen kontur varsa elle verilenler kalır (false)
bool setStepPlanes(Settings &s);
// Üst profili olan konturun duvarı her yerde aynı açıdaysa açı (derece, artı: şekil alttan geniş); değilse 0
double uniformTaper(const Polyline2D &p, double height);
// 4 eksen kesimde telin en büyük açısı (derece)
double maxTaper(const Cut &c, double height);
// Ayarlardan parça kalınlığı: STL / STEP yüksekliği, yoksa tezgah ayarındaki
double partThickness(const Settings &s);

// Mitsubishi sayı biçimi: 4 ondalık, sondaki sıfırlar ve baştaki 0 atılır (218.27, 5., .165, 0.)
QString numFx(double v);

// Kesim süresi tahmini (dakika)
double cutMinutes(const std::vector<Cut> &cuts, const Settings &s);

// Sayı biçimi: 5 ondalık, sondaki sıfırlar atılır, en az bir ondalık (67.24811, 0.0, -0.8)
QString num(double v);

// Kontur noktaları (önizleme için kiriş toleransıyla)
std::vector<QPointF> tessellate(const Cut &c, double chordTol = 0.01);
// from noktasından başlayan parça dizisi
std::vector<QPointF> tessellateSegs(QPointF from, const std::vector<Seg> &segs, double chordTol = 0.01);

// ---- STL'den tel profili ----
// Parçanın altına ve üstüne yakın iki düzlemde kesit alır: alt kesit kesilecek kontur olur; üst kesit
// alttan farklıysa (açılı duvar) Polyline2D::upper'a yazılır (4 eksen XYUV). Dik daire delikler daire
// olarak tanınır. height: parça yüksekliği (Z aralığı).
bool drawingFromMesh(const Mesh &mesh, Drawing2D &out, double *height = nullptr, QString *error = nullptr);
// STEP / IGES'ten tel profili: tel yönü duvarlardan bulunur (Z'ye çevrilir), daire ve yaylar tam ölçüsüyle gelir.
// Eğik duvarlı konturda üst profil de yazılır; boydan boya geçmeyen cepler alınmaz.
bool drawingFromCad(const QString &path, Drawing2D &out, double *height = nullptr, QStringList *notes = nullptr, QString *error = nullptr);
// Kapalı çokgenin Z düzlemiyle kesiti: kapalı halkalar (yalnız test ve STL içe aktarma için)
// onPlaneAbove: düzlemdeki köşeler üstte sayılır (parçanın üst yüzü için true, alt yüzü için false)
std::vector<std::vector<QPointF>> sliceMesh(const Mesh &mesh, double z, bool onPlaneAbove = true);

// ---- Proje dosyası (.telcam) ----
// Çizim (dönüştürülmüş konturlar), kesim ayarları, seçilen konturlar ve başlangıç delikleri. "FURCAMTL" + sürüm + sıkıştırılmış JSON.
// Ayarlar arayüzün verdiği JSON'dur (tezgah, pasolar, koşullar, seçim); açınca aynı NC programı çıkar.
struct ProjectFile {
    Drawing2D drawing;
    QJsonObject state;
};
QJsonObject drawingToJson(const Drawing2D &d);
Drawing2D drawingFromJson(const QJsonObject &o);
bool saveProjectFile(const QString &path, const ProjectFile &p, QString *error = nullptr);
bool loadProjectFile(const QString &path, ProjectFile &p, QString *error = nullptr);

// ---- Kesme koşulu veritabanı ----
// tel-kosul-aktar.ps1 ile .mdb'den aktarılan CSV (her paso bir satır). Veri tezgah/CAM üreticisine
// aittir: FurCam'in içine gömülmez, kullanıcının bilgisayarındaki dosyadan okunur.
struct CondPass {
    int cutNo = 0;      // 100 = yaklaşma, 1..n paso
    double off = 0;     // mm
    int h = 0;          // ofset yazmacı
    int e = 0;          // Mitsubishi E (Power_Register)
    double feed = 0;    // mm/dk
    QString cond;       // Sodick: 17 ham değer (boşlukla)
    double tilt = 0;    // dik kesimin açı telafisi (derece)
    double speed = 0;   // beklenen kesim hızı (mm/dk): tablodaki aralığın ortası, 0 bilinmiyor
    QString ints;       // MC_Dependant_Ints (Sodick: sayı, WC, pompa, WP; Mitsubishi: sayı, yıkama 1 düşük / 2 yüksek, ...)
};

struct Recipe {
    int seq = 0;
    QString machine, tech, material, wire, nozzle, cutChar, surface;
    QString aic;        // MC_Sequence_Strings'in ilk parçası, virgülle; boş ya da hepsi sıfırsa yok
    int wireType = 0;
    double wireDia = 0, thickness = 0, ra = 0;
    int cuts = 0;
    bool full = false;  // dosyada açı telafisi ve hız sütunları var (v0.103'ten önce aktarılanda yok)
    std::vector<CondPass> passes;  // cutNo sırasıyla (yaklaşma varsa en sonda, 100)
    const CondPass *pass(int cutNo) const;
    // Kılavuz kafalarının parçaya uzaklığı (kesim özelliğinden): 0 yapışık, 1 üst havada, 2 alt havada, 3 ikisi havada, 4 bilinmiyor
    int head() const;
    QString water() const;  // kesim özelliğinin kafa dışında kalanı (ör. "Water3-33")
    QString label() const;
};
QString headName(int head);

// CSV okuma. Hatalıysa boş döner ve error doldurulur.
std::vector<Recipe> loadRecipes(const QString &csvPath, QString *error = nullptr);

// Sodick koşul satırı: 17 ham sayıyı tezgah biçimine çevir
// ("12.0 13.0 2215.0 ..." -> "012 013 2215 000 240 +040.0 8.0 0045 0 000 0000 025 160 130 045 0000 00")
QString sodickCond(const QString &raw17);
// Elle ya da başka programdan yazılmış C satırını tezgahın biçimine getirir: 17 alan (sonda BSA varsa atılır), SK iki hane
QString condLine(const QString &cond);

// Reçeteyi ayarlara uygula: Sodick C000/H000 + C001..; Mitsubishi E/F/H pasoları
void applyRecipe(const Recipe &r, Settings &s);

}  // namespace wire
