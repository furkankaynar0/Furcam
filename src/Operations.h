#pragma once
#include <memory>
#include <QMatrix4x4>
#include "Features.h"
#include "Geometry2D.h"
#include "Mesh.h"
#include "Stock.h"
#include "Tool.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector3D>
#include <functional>
#include <vector>

// ---- Takım yolu (model koordinatlarında) ----

struct Move {
    enum Type { Rapid, Feed, Plunge };
    Type type = Feed;
    QVector3D p;
    float feedPct = 100.f;  // İlerleme yüzdesi (giriş / çıkış / bağlantı hareketleri için); G-kodda F buna göre ölçeklenir
    float rpmPct = 100.f;   // Devir yüzdesi (yaklaşma hareketleri); G-kodda S buna göre değişir
    double a = 0;           // 4. eksen A açısı (derece); çok turlu yolda on binleri bulur, float yetmez. p makine (döndürülmüş) koordinatında; parçadaki yeri = A ekseni etrafında -a döndürülmüş p
};

struct DrillCycle {
    enum Kind { Spot, Peck, Tap, ChipBreak, Ream, Bore };  // G81/G82, G83, G84/G74, G73, G85, G86
    Kind kind = Spot;
    std::vector<QPointF> holes;
    std::vector<double> dias;  // delik çapları (holes ile aynı sırada; helisel frezeleme için)
    double topZ = 0;     // Delik ağzı (model Z)
    double depthZ = 0;   // Delik dibi (model Z, takım ucu)
    double rPlane = 2;   // R düzlemi: topZ üzerinde
    double peck = 2;     // G83 gagalama derinliği (Q)
    double dwell = 0;    // Dipte bekleme (sn)
    bool retractToR = false;  // true: delikler arası R düzleminde (G99), false: başlangıç seviyesine (G98)
    bool tapLeft = false;     // Sol el kılavuz (G74)
    int tapRigid = -1;        // -1 post ayarı, 0 serbest (yüzer pens), 1 rijit (,R1)
    double tapFeedPct = 100;  // Kılavuz F = adım x yüzde
    double tapPeck = 0;       // Gagalı kılavuz (Q): her seferinde bu kadar girip geri çıkar, 0 = tek seferde
    bool sub = false;         // Delik konumları yerel altprogramda (M98 H)
    bool returnStart = false; // Son delikten sonra ilk deliğin üstüne dön (Başa Dön)
};

struct Toolpath {
    std::vector<Move> moves;
    std::vector<DrillCycle> cycles;  // Delik işlemlerinde moves yerine kullanılır
    std::vector<size_t> levelStarts;  // Kaba işlemde her Z seviyesinin ilk hareketi (altprogram için)
    QStringList notes;                // G-koda işlem başında yorum olarak yazılan notlar
    std::vector<QVector3D> preDrill;  // Ön delik noktaları (dalış yerleri: X, Y, dip Z)
    std::vector<std::pair<size_t, QString>> codes;  // moves[i]'den önce yazılacak NC satırları (M3/M5, S, soğutma)
    // Tutma köprüsü: merkez, yön, yarı boy (takım payı dahil), yana erişim ve üst Z. Yola tabs::apply işler
    struct Tab { QPointF c, dir; double half = 0, reach = 0, top = 0; };
    std::vector<Tab> tabs;
    float aY = 0, aZ = 0;             // 4. eksen (A) merkezi: A ile dönen hareketlerde yüzey uzunluğu için
    bool empty() const { return moves.empty() && cycles.empty(); }
    // k. hareketin uzunluğu; A değişiyorsa parça üzerindeki (yüzeydeki) uzunluk
    double segLength(size_t k) const;
    double feedLength() const;
    double rapidLength() const;
};

// ---- İşlemler ----

enum class OpType {
    Facing,        // Yüzey frezeleme
    Contour2D,     // 2D kontur
    Pocket2D,      // 2D cep
    Drilling,      // Delik delme / gagalama / kılavuz
    ZLevelRough,   // 3D Z-seviye kaba işleme
    ParallelFinish, // 3D paralel bitirme
    ZConstFinish,   // 3D Z-sabit (waterline) bitirme
    RestRough,      // 3D artık malzeme kaba işleme (önceki takımın bıraktığı)
    Chamfer2D,      // 2D pah kırma
    AdaptiveRough,  // 3D adaptif (sabit kavramalı, trokoidal) kaba işleme
    TrochoidalSlot, // 2D trokoidal kanal
    FloorFinish,    // 3D taban finiş (yatay tabanlar)
    CornerClean,    // 3D köşe temizleme (kalem yolu)
    SpringPass,     // Son kalem pasosu (paysız tekrar)
    Scallop,        // 3D sabit aralıklı (ofset) işleme
    PlungeRough,    // Çürüterek (dalarak) kaba işleme
    ThreadMill,     // Diş açma (helis frezeleme)
    GunDrill,       // Derin delik (gun drilling)
    Engrave,        // Gravür (çizgi üzerinde, sabit derinlik)
    TextEngrave,    // Yazı
    ProjectCurve,   // Takım yolu / eğri yansıtma
    ProjectBoundary,// Sınır yansıtma
    ProjectFlow,    // İki eğri akışında yansıtma
    ProjectCircular,// Dairesel yansıtma
    SurfaceForm,    // Yüzey formunda işleme (dik: Z-sabit, yatık: paralel)
    Slot,           // Kanal işleme (takım merkezi çizgi üzerinde, 2D sabit derinlik / 3D yüzeyi izler)
    RotaryRough,    // 4. eksen döner kaba: A ekseni etrafında yarıçap katmanlarıyla (kütükten forma)
    RotaryFinish,   // 4. eksen döner bitirme: sürekli A (helis ya da X boyunca zikzak)
    Undercut        // Ters açı: T kanal / lolipop / kırlangıç frezesiyle üstten değilemeyen yerler
};
inline bool isRotaryType(OpType t) { return t == OpType::RotaryRough || t == OpType::RotaryFinish; }

QStringList opTypeNames();
// Takım değişimini azaltan sıra: takımlar ilk göründükleri sırada, her takımın işlemleri kendi sırasıyla
std::vector<size_t> orderByTool(const std::vector<int> &toolNumbers);
// Talaş inceltme ilerleme çarpanı (ae/D < 0,5 iken > 1)
double chipThinFactor(double aeOverD, double maxFactor = 2.0);

// 4. eksen: A ekseni (X'e paralel, (y, z)'den geçer) etrafında derece cinsinden dönüş
QMatrix4x4 rotaryMatrix(double aDeg, double y, double z);
// Hareketin parçadaki yeri (A açısı geri alınmış)
QVector3D partPoint(const Move &m, double aY, double aZ);
// Endeksli 3+1: parça A açısına döndürülünce üstten görünen unsurlar (varsayılan arama seçenekleriyle)
std::vector<Feature> indexedFaceFeatures(const Mesh &mesh, double aDeg, double aY, double aZ);

enum class ContourSide { Outside, Inside, On };

struct OpParams {
    int toolNumber = 1;
    int rpm = 3000;
    double feed = 800;        // mm/dk
    double plungeFeed = 250;  // mm/dk
    bool coolant = true;

    double safeZ = 10;        // Güvenli yükseklik (G54 sıfırına göre değil, ham parça üstüne göre +)
    double stepDown = 1.0;    // Paso derinliği
    double stepOverPct = 45;  // Yan paso, takım çapının %'si
    double allowance = 0.0;   // Yan / taban pay (3D işlemlerde yüzeye pay)
    double rampAngle = 3.0;   // Rampa ile dalma açısı (derece)

    // 2.5D işlemler: Z seviyeleri model koordinatlarında
    double topZ = 0;
    double bottomZ = -5;

    // Kontur
    ContourSide side = ContourSide::Outside;
    bool climb = true;        // Tırmanma frezeleme (saat yönünün tersi dış kontur)

    // Delik
    DrillCycle::Kind cycle = DrillCycle::Spot;
    double peck = 2.0;
    double dwell = 0.0;

    // 3D
    double resolution = 0.25; // Z-map hücre boyu (mm)
    double angleDeg = 0;      // Paralel bitirme yönü: 0 = X boyunca, 90 = Y boyunca
    // Eğime göre alan ayırma: 0 = tümü, 1 = yalnız yatık alanlar, 2 = yalnız dik alanlar
    int slopeMode = 0;
    double slopeLimitDeg = 45; // Dik / yatık sınır açısı (yataydan)
    double zStep = 0.3;        // Z-sabit bitirmede seviye aralığı (mm)

    // Artık işleme: önceki kaba işlemin takımı ve payı
    int refToolNumber = 1;
    double refAllowance = 0.3;
    // Artık kabada kütük: 0 önceki takım (hesapla tahmin), 1 bu işlemden önceki bütün işlemlerden gerçekten kalan malzeme
    int restSource = 0;
    double restMin = 0.3;         // bundan ince kalan malzeme için takım gönderilmez (mm)
    QString restKey;              // hesaplandığı anda önceki yolların parmak izi; değişirse işlem yeniden hesaplanır

    // Pah
    double chamferWidth = 0.5; // Pah genişliği (mm, 45°)
    double chamferTipClear = 0.3; // Takım ucunun pah altına inme payı

    // Trokoidal kanal
    double slotWidth = 14.0;   // Kanal genişliği (mm)

    // Diş açma
    double threadDia = 10.0;   // Diş (nominal / büyük) çapı
    double threadPitch = 1.5;  // Diş adımı
    bool threadInternal = true;

    // Yazı
    QString text = QStringLiteral("FurCAM");
    QString textFont = QStringLiteral("Arial");
    double textHeight = 5.0;   // Büyük harf yüksekliği (mm)
    double textX = 0, textY = 0, textAngle = 0;

    // Yansıtma / ofset: pas sayısı (0 = yan pasodan otomatik) ve yön
    int passes = 0;
    bool insideOut = false;    // true: içten dışa

    // Seçilen 2D geometri (Drawing2D.items indeksleri)
    std::vector<int> geometry;

    // Seçilen unsurlar (MachiningContext::features indeksleri). Boş değilse işlem yalnızca bu unsurlarda yapılır.
    std::vector<int> features;
    // 3D bitirme: yalnız bu yüzeyler işlenir (boş: tüm model; {-1}: seçili yüzey modelde kalmamış), guardFaces korunur
    std::vector<int> faces, guardFaces;
    double guardClear = 0.2;  // korunan yüzeylerden uzak durma (mm)
    bool zFromFeatures = true;  // 2D işlemlerde üst / alt Z unsurdan alınır

    // ---- İşlem penceresi sekmeleri (Genel / Derinlik / Kontrol / Yaklaşma) ----
    // Genel
    int roughStrategy = 1;        // Z-seviye kaba: 0 forma göre (ofset halkaları), 1 paralel (tarama)
    int cutDir = 2;               // Tarama yönü: 0 aynı yönlü, 1 ters yönlü, 2 karışık (zikzak)
    bool useXYZAllowance = false; // true: XY ve Z payı ayrı
    double xyAllowance = 0.3, zAllowance = 0.3;
    double finalStepPct = 0;      // Son paso yana kayma (% çap). >0: duvarda ayrı son kontur pasosu
    bool interRough = false;      // Ara kaba: basamaklarda kalan malzemeyi ara seviyelerde al
    double interStep = 0;         // Ara kaba paso (0 = paso derinliğinin yarısı)
    double stockOffset = 0;       // Ham parça ofseti (üst ve yanlar büyür)
    QString comment;              // Açıklama (G-koda yorum satırı olarak yazılır)
    int stockType = 0;            // Kaba dışı işlemler: 0 ham parça, 1 önceki takımın bıraktığı (yalnız artık bölge)
    int modelType = -1;           // Model tipi: -1 stratejiye göre, 0 yüzey (3D model / unsurlar), 1 çizgi (2D çizim)
    // Derinlik
    int endRetract = 0;           // İşlem sonunda: 0 güvenli yüksekliğe çık, 1 yerinde kal, 2 güvenlik mesafesine (malzeme üstü)
    bool detectFlats = false;     // Düzlemsel alanları algıla: düz tabanlara ayrıca seviye ekle
    double flatMinWidth = 0;      // Algılanacak düz alanın en küçük genişliği (0 = takım çapı)
    bool flatsFirst = true;       // Ek kesimleri öncele: düz alan seviyeleri sıraya katılır (değilse sona)
    bool useStockTop = true;      // 3D: başlangıç derinliği ham parça üstü (değilse topZ)
    bool limitBottom = false;     // 3D: kesme derinliği bottomZ ile sınırlı (değilse model tabanı)
    bool evenSteps = false;       // Pasoları eşit dağıt
    // Kontrol
    int order = 0;                // Sırala: 0 en yakın, 1 sıralı (satır/halka sırası)
    bool smoothCorners = false;   // Köşeleri yumuşat (ofset halkalarında dış köşeleri yuvarla)
    double minRadius = 0;         // Köşe yumuşatma yarıçapı (0 = takım yarıçapının %20'si)
    bool regional = false;        // Bölgesel işle: her bölgeyi tabanına kadar bitirip diğerine geç
    bool closeOpenPockets = false;// Açık cepleri kapa: takım ham parça dışına çıkmaz, içeriden girer
    int boundaryCtrl = 0;         // Sınır (unsur) kontrolü: 0 merkezde, 1 içinde, 2 dışında
    double boundaryOffset = 0;    // Sınır ofseti (+ dışa)
    double linkLift = 0;          // Dalgaformu: geçişlerde kaldırma yüksekliği
    bool cleanupPass = false;     // Dalgaformu: her seviyede duvar temizleme pasosu
    bool autoStart = true;        // Otomatik başlangıç noktası
    double startX = 0, startY = 0;
    // Yaklaşma
    int approach = 0;             // 0 otomatik, 1 helis, 2 rampa, 3 dik dalış
    double maxPlunge = 0.5;       // Bu derinliğe kadar malzemeye dik dalınır (rampa/helis gerekmez)
    bool centerCutting = false;   // Takım merkezden keser (dik dalışa izin)
    double minHelixPct = 10, maxHelixPct = 50;  // Helis çapı, takım çapının %'si
    bool approachFromSafety = true;  // Emniyet mesafesinden yaklaş (değilse güvenli yükseklikten)
    int linkMethod = 0;           // Bağlantı: 0 otomatik, 1 emniyet mesafesinden geç, 2 her zaman güvenli yüksekliğe, 3 dipte kal
    double approachDist = 1.0;    // Güvenlik (yaklaşma) mesafesi: malzeme üstü
    bool plungeAtFeed = true;     // İlerleme hızıyla dal (değilse emniyet mesafesine kadar hızlı)

    // ---- Yüzey temizleme (EdgeCAM düzeni) ----
    int faceStrategy = 1;         // 0 dışarıdan içeriye (halkalar), 1 paralel
    int faceSide = 0;             // Frezeleme tipi: 0 sol, 1 sağ (ilk pasonun / başlangıcın tarafı)
    bool faceEvenLast = true;     // Son pasoyu düzenle: yan paso eşit dağıtılır, son paso ilk pasoyla aynı taşar
    int faceStock = 2;            // Kütük tipi: 0 profil (seçili kapalı çizim), 1 3D model sınırı, 2 mevcut kütük
    bool noLiftCut = false;       // Kalkmadan kes: seviyeler / bölgeler arası kalkmadan, kesme seviyesinde geç
    // ---- Giriş / çıkış (Yaklaşma sekmesi, ortak) ----
    bool ecLinks = false;         // Z seviye: EdgeCAM penceresinin Yaklaşma / Bağlantılar katmanı (leadlink) kullanılır
    int leadType = 1;             // 0 yok, 1 yatay (XY yayı), 2 teğet, 3 dikey (düşey yay), 4 işleme yönüne dik
    int leadApply = 0;            // 0 ilk ve son kesimde (yalnız uzun bağlantıda), 1 tüm kesimlerde
    double leadFeedPct = 100;     // Giriş / çıkış ilerleme yüzdesi
    bool leadSame = true;         // Giriş / çıkış aynı
    double leadInAngle = 0, leadInRadius = 0, leadInLength = 5, leadInPerp = 0;
    double leadOutAngle = 0, leadOutRadius = 0, leadOutLength = 5, leadOutPerp = 0;
    bool leadRound = false;       // Yuvarla: kesim köşeleri yuvarlatılır
    double leadRoundDist = 2;     // Yuvarlama mesafesi (yarıçap)
    bool leadAngled = false;      // Açılı yaklaş: giriş güvenlik mesafesinden eğimle iner
    // ---- Bağlantılar sekmesi (ortak) ----
    int longLink = 1;             // Uzun bağlantı: 0 optimize (güvenlik mesafesi), 1 emniyet mesafesi
    int shortLink = 0;            // Kısa bağlantı: 0 düz, 1 basamak, 2 yumuşak
    double shortLinkDist = 5;     // Bu mesafeden kısa geçişler kısa bağlantı sayılır
    double linkFeedPct = 100;     // Kısa bağlantı ilerleme yüzdesi

    // ---- Kaba işleme (EdgeCAM düzeni) ----
    double islandOffset = 0;      // Ada ofseti: model adalarının çevresinde ek pay (mm)
    bool findUndercut = false;    // Terskesim bul: modeldeki ters açılı (alttan görünen) yüzeyleri bildir
    bool useSubprogram = false;   // Altprogram kullan: aynı tekrar eden seviyeler M98 H yerel altprogramla
    bool prismatic = false;       // Prizmatik geometri: düz tabanlar algılanır, seviyeler tabanlar arasında eşit dağıtılır
    double zigzagWidth = 0;       // Forma göre: bundan dar bölgeler ofset yerine zikzakla işlenir (mm)
    int ncOutput = 0;             // NC çıktı tipi: 0 post ayarı, 1 doğrusal (G1), 2 yay (G2/G3)
    bool linkHighFeed = false;    // Dalgaformu: geçişte yüksek ilerleme
    bool avoidSlot = false;       // Talaş önle: tam genişlikte kesimler trokoidal yapılır
    double slotFeedPct = 100;     // Talaş (tam genişlik) ilerlemesi yüzdesi
    bool slotNoRound = false;     // Talaş yuvarlamasını önle: trokoidal döngüler köşeli (yaysız)
    double smoothRadius = 0;      // Dalgaformu: yol köşelerini yumuşatma yarıçapı
    double slotWidth2 = 0;        // Talaş genişliği: trokoidal döngü genişliği (0 = çapın %20'si)
    bool trochoidal = false;      // Tam genişlikte kesim: trokoidal
    double trochStepPct = 10;     // Trokoidal ilerleme adımı (% çap)
    bool adaptFeed = false;       // İlerlemeyi uyarla (kavramaya göre)
    double adaptMinPct = 50, adaptMaxPct = 150;
    bool fixtureCheck = false;    // Fikstür kontrolü
    struct Fixture { double x0 = 0, y0 = 0, x1 = 0, y1 = 0, top = 0; };
    std::vector<Fixture> fixtures;
    double fixtureClear = 2;      // Fikstürden uzak durma payı
    bool angledCut = false;       // Açılı kesim: tam genişlikte kesimler eğimle (rampa) yapılır
    double angledDeg = 3;
    bool preDrillCreate = false;  // Ön delik çizgileri oluştur
    QString preDrillGroup = QStringLiteral("ON DELIK"), preDrillLayer = QStringLiteral("0");
    double plungeFeedPct = 100;   // Dalma ilerlemesi yüzdesi (dik dalışlar)
    bool noHelixRound = false;    // Yuvarlamayı önle: helis yerine düz rampa
    double approachFeedPct = 100; // Yaklaşma (rampa / helis) ilerleme yüzdesi
    double approachRpmPct = 100;  // Yaklaşma devir yüzdesi
    int linkTip = 1;              // Bağlantı tipi: 0 emniyet mesafesine (güvenli yükseklik), 1 güvenlik mesafesine (malzeme üstü)
    double passApproach = -1;     // Pasoya yaklaşma: girişte hızlı inişin malzeme üstünde durduğu mesafe (<0: güvenlik mesafesi)
    double xyApproach = 0;        // XY yaklaşma: açık pasoya yandan bu mesafeden girilir
    bool partial = false;         // Kısmi işleme: yalnız bu XY kutusu
    double partX0 = 0, partY0 = 0, partX1 = 0, partY1 = 0;

    // ---- Z seviye işleme (EdgeCAM düzeni) ----
    bool selectedOnly = true;     // İşlenecek yüzeyi seç: işaretliyse yalnız seçili unsurlar (değilse tüm model)
    int radiusComp = 0;           // Radyus telafisi: 0 yok, 1 sol (G41), 2 sağ (G42)
    bool arcFeedAdjust = false;   // Yay ilerlemesini ayarla: iç yaylarda takım kenarının hızı sabit kalacak şekilde F düşer
    int multiPassCount = 1;       // Çoklu paso: duvardan uzakta ön pasolar (1 = tek paso)
    double multiPassStep = 0.2;   // Çoklu paso aralığı (mm)
    bool helical = false;         // Helisel: kapalı konturlar seviyeden seviyeye rampayla, kesintisiz
    bool noFinalHelixPass = false;// Temizleme pasosunu iptal et (helisel sondaki düz tur yapılmaz)
    bool bottomUp = false;        // Alttan üste
    double retractDist = 0;       // Geri çekilme: kesim sonunda bağlantıdan önce ilerlemeyle kalkma
    double scallopHeight = 0;     // Talaş yüksekliği: sığ yerlerde ara seviye eklenir (0 = kapalı)
    bool contactMode = false;     // Sürekli temas modu: sığ yerlerde seviye geçişleri yüzeyi izler
    double contactAngle = 30;     // Sürekli temas açısı (bu eğimin altında)
    bool protectSolid = true;     // Katıyı koru: giriş / çıkış / bağlantılar modele göre denetlenir
    bool offsetToSolid = true;    // Ofseti katıya uygula: değilse Z payı uygulanmaz (yalnız duvarda pay)
    bool deleteEmpty = false;     // Boş terskesimleri sil: takım çapından kısa konturlar atılır
    bool offset3D = false;        // 3D dikey ofset çıktısı: pay yüzey normali doğrultusunda tek değer (XY / Z ayrımı yok)
    int cornerMode = 0;           // Köşe stratejisi: 0 keskin, 1 yuvarlat (minimum yarıçap)
    int contourCorner = 0;        // 2D kontur dış köşe tipi: 0 yuvarlak, 1 keskin (uzatma), 2 döngü (twizzle)
    bool chipThinning = false;    // Talaş inceltme: yan paso takım yarıçapından azsa kesme ilerlemesi artırılır
    double chipThinMax = 2.0;     // Talaş inceltme en büyük çarpanı
    bool cornerSlow = false;      // Köşede yavaşla
    double cornerAngle = 60, cornerFeedPct = 60, cornerDist = 2;
    std::vector<int> checkGeom;   // Kontrol yüzeyleri: takımın girmeyeceği kapalı çizimler
    double checkClear = 0.5;
    bool angledOpen = false;      // Açılı kesim (Z seviye): açık konturlar bir üst seviyeden eğimle inerek kesilir
    double angledOpenDeg = 10;
    int shallowMode = 0;          // Sığ alanlar: 0 Z seviyede işle, 1 atla, 2 paralel pasolarla işle
    double shallowAngle = 30, shallowStepPct = 10, shallowDir = 0;
    double curveTol = 0;          // 3D eğri: konturlar bu toleransla sadeleştirilir (0 = kapalı)
    int entryMode = 0;            // Giriş noktası: 0 otomatik, 1 seçili nokta
    double entryX = 0, entryY = 0;
    int exitMode = 0;             // Çıkış noktası: 0 otomatik, 1 seçili nokta (kapalı kontur bu noktaya kadar devam eder)
    double exitX = 0, exitY = 0;
    int closedDir = 0;            // İşleme yönü (kapalı): 0 yok, 1 saat yönü, 2 saat yönü tersi
    double startExt = 0, endExt = 0, overlap = 0;
    int startMode = 0;            // Başlangıç / bitiş: 0 seç, 1 min/max, 2 en uzun kenar, 3 keskin köşe, 4 giriş noktasına yakın
    int minMaxAxis = 3;           // 0 +X, 1 -X, 2 +Y, 3 -Y
    int longEdgePos = 0;          // 0 oran, 1 kenar başı, 2 kenar sonu
    double edgeRatio = 0.5;
    int leadOutApply = -1;        // Çıkış uygula: -1 girişle aynı, 0 yalnız uzun bağlantıda, 1 tüm kesimlerde

    // ---- Taban finish (EdgeCAM penceresi; ecLinks ile) ----
    int floorStrategy = 0;        // 0 forma göre (ofset halkaları), 1 paralel, 2 sadece duvar dibi
    bool floorFinalPass = true;   // Son paso ekle: duvar dibi konturu en sonda
    bool floorIslands = true;     // Ada: ada (plato) üstleri de işlenir
    bool floorNoRound = false;    // Yuvarlamayı önle: halka köşeleri keskin
    double wallOffset = 0;        // Duvar ofseti: duvarlardan ek uzaklık
    double floorMinWidth = 0;     // Minimum genişlik: daha dar tabanlar atlanır
    int floorPasses = 1;          // Ara taban finish: paso sayısı
    double floorPassStep = 0.2;   // Ara taban finish: paso aralığı
    // ---- Pah (EdgeCAM penceresi; ecLinks ile) ----
    int chamferType = 0;          // Pah tipi: 0 pah yok (çizgi keskin kenar), 1 pah var (çizgi modeldeki pahın üst iç kenarı)
    double chamferContact = 0;    // Takım temas noktası: pah ortasının değdiği koni çapı (0: uç ofsetine göre)
    double chamferStep = 0;       // Kesme pasoları: derinlik adımı (0: tek paso)
    double chamferZigzag = 0;     // Zigzag genişliği: yana pasolar arası (0: tek paso); pasolar gidiş-dönüş
    int cornerStrategy = 0;       // Köşe stratejisi (dış köşe): 0 yuvarlat, 1 keskin, 2 kırık (kare)
    int compRegister = 0;         // Radyus telafisi kaydı (D no; 0: takım no)
    double zOffset = 0;           // Z ofseti: tüm kesim yüksekliğine eklenir
    double collisionGap = 0;      // Çarpma kontrol boşluğu: bağlantılar modelin / malzemenin bu kadar üstünden
    // ---- Gravür (EdgeCAM penceresi; ecLinks ile) ----
    int engraveModel = 0;         // Model tipi: 0 telkafes (düz), 1 yansıtma (yüzeye izdüşüm), 2 unsurlar
    int engraveStrategy = 2;      // Strateji: 0 zemin temizle, 1 finish (kontur), 2 geometriyi izle, 3 merkez çizgisi (V oyma)
    bool engraveOuter = false;    // Dış formu işle: zemin temizlemede sınır konturu sonda ayrı paso
    double engraveXY = 0;         // XY ofset (Ofset'e eklenir); Z ofset için zOffset
    double engraveDepth = 0;      // Gravür derinliği (>0: kesme derinliği = başlangıç - bu)
    bool clipOverhang = false;    // Çıkıntıyı kırp: modelin / ham parçanın dışına taşan kısımlar atılır
    bool textBold = false, textItalic = false;
    // ---- Paralel işleme (EdgeCAM penceresi; ecLinks ile) ----
    int millStart = 0;            // Frezeleme tipi: 0 sol (pasolar soldan / küçük taraftan başlar), 1 sağ
    double contactMin = 0, contactMax = 90;  // Minimum / maksimum temas açısı (yüzey eğimi, derece)
    bool excludeFlat = false;     // Düzlemsel alanlar hariç
    bool ignoreOuter = false;     // Dış kenarları yoksay: takım model kenarından yarıçapı kadar içeride kalır
    int upDown = 0;               // Yukarı / aşağı kesim: 0 ikisi, 1 yalnız yukarı, 2 yalnız aşağı
    bool steepCross = false;      // Dikey: dik alanlarda çapraz (90°) ek pasolar
    double steepAngle = 60;
    double maxPointDist = 0;      // Nokta dağılımı: en büyük nokta aralığı (0: sınırsız)
    // ---- Kanal işleme (EdgeCAM penceresi) ----
    bool slot3D = false;          // Strateji 3D: kanal model yüzeyini izler, derinlik yüzeyden
    int slotDir = 0;              // İşleme yönü: 0 tek yön, 1 zigzag (açık çizgide seviyeler gidiş-dönüş), 2 ters yön
    double slotFinal = 0;         // Son paso miktarı (0: yok)
    double slotRetract = 2;       // Geri çekilme (İşlem sonunda Geri Çekil): son kesimden ilerlemeyle bu kadar kalkılır
    bool slotFeedApproach = false; // İlerleme hızıyla yaklaş: seviye inişleri / rampa kesme ilerlemesiyle (değilse dalma ilerlemesi)
    bool slotRamp = false;        // Rampa: seviyeye çizgi boyunca rampAngle açısıyla inilir
    double slotRampLen = 0;       // Rampa en fazla uzunluğu (0: açıdan)
    bool noCollision = false;     // Çarpma kontrolünü iptal et: bağlantılar model yerine ham parça üstünden, 3D'de takım zarfı yerine nokta
    // ---- Delik (EdgeCAM penceresi) ----
    int holeStrategy = -1;        // -1 eski (cycle), 0 del, 1 talaşkır, 2 rayba, 3 bara, 4 helisel, 5 derin delik
    double holeDia = 0;           // Delik çapı (helisel; 0 = çizimdeki daire)
    int tapRigid = -1;            // Kılavuz çevrim tipi: -1 post ayarı, 0 serbest, 1 rijit
    double tapFeedPct = 100;
    double tapPeck = 0;           // Gagalı kılavuz boyu (Q, mm; 0 = tek seferde)
    bool tapLeft = false;         // Çevrim yönü: sol el (G74)
    // Tutma köprüsü (2D kontur): parça sac / plakadan tam ayrılmasın diye dipte kesilmeden kalan yerler
    int tabCount = 0;             // kontur başına adet (0 = yok)
    double tabWidth = 5;          // kalan genişlik (mm)
    double tabHeight = 1;         // kesme dibinden yükseklik (mm)
    int rRef = 2;                 // Emniyet mesafesi referansı: 0 unsur (delik ağzı), 1 model üstü, 2 mevcut kütük
    int depthMode = 0;            // Derinlik: 0 tam, 1 şapka (havşa çapına kadar), 2 diş (diş boyu)
    int depthType = 0;            // Derinlik tipi: 0 uç nokta, 1 tam çap (uç boyu kadar derin)
    double csDia = 0;             // Şapka (havşa) çapı
    double threadLen = 0;         // Diş boyu
    double peckClear = 0;         // Gagalama güvenlik mesafesi (>0: gagalar açık hareketle yazılır)
    double peckReduce = 0;        // Azalma: her gagada gaga boyu bu kadar azalır (en az %25)
    int holeOrder = -1;           // Sırala: -1 eski (order), 0 yok, 1 başa dön, 2 en yakın, 3 X çift, 4 X tek, 5 Y çift, 6 Y tek, 7 ters
    double holeZigzag = 0;        // Satır bandı genişliği (0 = takım çapının yarısı)
    int holeStartPos = 0;         // Başlangıç pozisyonu: 0 sol alt, 1 sağ alt, 2 sol üst, 3 sağ üst
    bool useCurrentPlane = false; // Mevcut düzlemi kullan: delikler arası R düzleminde (G99)
    bool altSolution = false;     // Alternatif çözüm: diğer köşeden başlayan sıra kısaysa o
    bool holeSub = false;         // Altprogram: delik konumları M98 H
    bool noCycle = false;         // Çevrimsiz: G8x yerine açık G0 / G1
    // Delmede bölgesel ilerleme (verilirse açık G0 / G1 yazılır): giriş, delip çıkış ve boşluk geçişi
    double entryDepth = 0, entryFeedPct = 50;      // delik ağzından ilk mm'ler (eğri yüzey, punta yoksa)
    double breakDepth = 0, breakFeedPct = 50;      // dipten önceki son mm'ler (boydan boya delikte delip çıkış)
    double voidFrom = 0, voidTo = 0, voidFeedPct = 50; // boşluk (çapraz delik / kanal): ağızdan derinlik aralığı
    bool filterToolDia = false;   // Filtre: yalnız takım çapındaki delikler
    bool filterArcs = false;      // Tamamlanmamış yaylar da delik sayılır
    double filterMinDia = 0, filterMaxDia = 0, filterTol = 0.01;
    bool filterVertical = true;   // Yalnız dik delikler
    bool helixFloor = false;      // Helisel: tabanı işle
    double helixChamferAngle = 90;// Pah açısı (dahil)
    double helixChamferDia = 0;   // Pah çapı (0 = pah yok)
    double helixApproachAngle = 0;// Yaklaşma açısı (merkezden duvara eğimle iner, 0 = düz)
    double helixApproachWidth = 0;// Yaklaşma genişliği (giriş yayı yarıçapı)
    double helixChamferPitch = 0; // Pah hatvesi (0 = delik hatvesi)
    double helixPitch = 0;        // Delik hatvesi (0 = takım çapının %10'u)
    int helixRetract = 0;         // Geri çekilme: 0 boşta (merkeze gelip çık), 1 duvarda hızlı
    double helixXYOffset = 0;     // XY ofset (duvar payı)
    bool helixCW = true;          // Yön: saat yönü (G2)
    // Derin delik (namlu matkabı) sırası: yaklaşma -> ilk derinlik -> delme -> başlangıca dön
    int gunAppDir = 0;            // 0 dur (M5), 1 saat yönü (M3), 2 tersi (M4)
    double gunAppFeed = 400, gunAppRpm = 8000;
    bool gunAppInCool = false, gunAppCool = false;
    bool gunFirstToolDia = false; // ilk derinlik = takım çapı
    double gunFirstDepth = 0, gunFirstFeed = 400, gunFirstRpm = 8000;
    bool gunFirstCool = false, gunFirstInCool = false;
    int gunRetDir = 0;
    double gunRetRpm = 8000, gunRetFeed = 400;
    bool gunRetCool = false, gunRetInCool = false;
    // ---- Yüzeydeki delikleri kapat (3D bitirme) ----
    bool capHoles = false;        // Delik unsurları ağzından kapatılır: takım deliğe inmeden üstünden geçer
    double capMaxDia = 0;         // Bundan büyük delikler kapatılmaz (0 = hepsi)
    // ---- Diş frezeleme ----
    int threadStarts = 1;         // Ağız sayısı (çok ağızlı diş: her ağız 360/n kaydırılmış helis, hatve = adım x ağız)
    // ---- 4. eksen (A) ----
    int axis4Mode = 0;            // 0 yok, 1 endeksli (3+1: işlem A açısında), 2 silindire sarma (çizimin Y'si çevreye sarılır)
    double indexA = 0;            // Endeksli: A açısı (derece)
    double wrapDia = 0;           // Sarma çapı (0 = kütük / parça çapı)
    double wrapY0 = 0;            // Sarma: A0 olan çizim Y'si (model)
    // Mod 3 sürekli döner bitirme: A dönerken X boyunca; takım yüzeyi A ekseninin üstünden izler
    int rotStyle = 0;             // 0 helis (spiral, kesintisiz), 1 X boyunca zikzak (her A adımında bir paso)
    double rotStepA = 2;          // Açı örnekleme aralığı (derece)
    double rotX0 = 0, rotX1 = 0;  // X aralığı (ikisi 0 = model)
    double rotStockDia = 0;       // Döner işlemde yuvarlak kütük çapı (0 = Ayar panelindeki blok kütük)
    double rotA0 = 0, rotA1 = 0;  // Döner işlemde A aralığı (derece, ikisi eşit = tam tur)
    int rotRough = 0;             // Döner kaba: 0 X boyunca zikzak, 1 forma göre (silindirdeki cepler bölge bölge, kenara paralel)
    int rotRegion = 0;            // Forma göre: 0 hepsi, 1 yalnız duvarla çevrili bölgeler (içler), 2 yalnız dış
    bool featAtA = false;         // Endeksli: features, parça indexA'ya döndürülünce o yüzde bulunan unsurların sırası
    // ---- Takım yolunu dönüştür (Taşı / Döndür / Aynala, tekrar ile) ----
    int xfMode = 0;               // 0 yok, 1 taşı, 2 döndür, 3 aynala
    double xfDx = 0, xfDy = 0, xfDz = 0;  // Taşı: her kopyada bu kadar
    double xfAngle = 90;          // Döndür: her kopyada açı (derece, saat tersi +)
    double xfCx = 0, xfCy = 0;    // Döndürme merkezi / aynalama çizgisinin geçtiği nokta (model koordinatı)
    int xfMirror = 0;             // Aynala: 0 X ekseni boyunca (Y ters), 1 Y ekseni boyunca (X ters)
    int xfCopies = 1;             // Kopya sayısı (aynalamada 1)
    bool xfKeepOrig = true;       // Asıl yol da işlensin
    QString pathEdits;            // Yolu elle düzeltme adımları (PathEdit.h), boş = yok

    double effXY() const { return useXYZAllowance ? xyAllowance : allowance; }
    double effZ() const { return useXYZAllowance ? zAllowance : allowance; }
};

struct Operation {
    OpType type = OpType::Facing;
    QString name;
    OpParams p;
    Toolpath path;
    QStringList warnings;   // Hesaplama uyarıları
    bool dirty = true;
    // Arka planda hesap (dosyaya yazılmaz): iş numarası, sırada / hesaplanıyor
    quint64 job = 0;
    bool queued = false;

    QString typeName() const;
};

class HeightMap;

struct MachiningContext {
    const Mesh *mesh = nullptr;
    const Drawing2D *drawing = nullptr;
    Bounds model;   // Model sınırları (mesh yoksa çizim + kalınlık)
    Bounds stock;   // Ham parça kutusu
    // Silindir kütük (ekseni Z): stockCyl ise ham parça kutunun içindeki bu dairedir
    bool stockCyl = false;
    QPointF stockC;
    double stockR = 0;
    double stockInnerR = 0;  // Boru kütük: iç yarıçap (0 = dolu)
    std::shared_ptr<const Mesh> stockBody;  // gerçek kütük (kutu / silindir yerine), yoksa boş
    // 4. eksen: döner eksen (X'e paralel) bu Y, Z'den geçer
    bool aAxis = false;
    double aY = 0, aZ = 0;
    // (x, y) ham parçanın XY izinde mi? grow: her yana büyütme (mm)
    bool inStockXY(double x, double y, double grow = 0) const {
        if (stockCyl) {
            const double dx = x - stockC.x(), dy = y - stockC.y(), rr = stockR + grow, ri = stockInnerR - grow;
            const double d2 = dx * dx + dy * dy;
            return d2 <= rr * rr + 1e-9 && (stockInnerR <= 1e-9 || ri <= 0 || d2 >= ri * ri - 1e-9);
        }
        return x >= stock.min.x() - grow - 1e-9 && x <= stock.max.x() + grow + 1e-9 && y >= stock.min.y() - grow - 1e-9 && y <= stock.max.y() + grow + 1e-9;
    }
    const ToolLibrary *tools = nullptr;
    // Bu işlemden önce yapılan işlemler (artık kaba: gerçek kalan malzeme) ve onlardan kalan malzemenin üst yüzeyi
    std::shared_ptr<const std::vector<Operation>> before;
    std::shared_ptr<const HeightMap> rest;
    const std::vector<Feature> *features = nullptr;  // Modelde bulunan unsurlar
    // İşleme sınırı (XY, çift-tek kuralı). Doluysa 3D işlemler takım merkezini bu bölgede tutar. computeOperation doldurur.
    const std::vector<std::vector<QPointF>> *region = nullptr;
    // İsteğe bağlı ilerleme bildirimi (0..1); false dönerse hesap iptal edilir. Arka plan iş parçacığından çağrılır.
    std::function<bool(double)> progress;
};

// İşlemi hesaplar; op.path ve op.warnings doldurulur. Başarısızsa false ve warnings içinde neden.
bool computeOperation(Operation &op, const MachiningContext &ctx);

// İşlem için mantıklı varsayılan değerler (Z seviyeleri ham parçaya göre)
OpParams defaultParams(OpType type, const MachiningContext &ctx);
