#pragma once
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
};

struct DrillCycle {
    enum Kind { Spot, Peck, Tap };  // G81, G83, G84
    Kind kind = Spot;
    std::vector<QPointF> holes;
    double topZ = 0;     // Delik ağzı (model Z)
    double depthZ = 0;   // Delik dibi (model Z, takım ucu)
    double rPlane = 2;   // R düzlemi: topZ üzerinde
    double peck = 2;     // G83 gagalama derinliği (Q)
    double dwell = 0;    // Dipte bekleme (sn)
    bool retractToR = false;  // true: delikler arası R düzleminde (G99), false: başlangıç seviyesine (G98)
};

struct Toolpath {
    std::vector<Move> moves;
    std::vector<DrillCycle> cycles;  // Delik işlemlerinde moves yerine kullanılır
    std::vector<size_t> levelStarts;  // Kaba işlemde her Z seviyesinin ilk hareketi (altprogram için)
    QStringList notes;                // G-koda işlem başında yorum olarak yazılan notlar
    std::vector<QVector3D> preDrill;  // Ön delik noktaları (dalış yerleri: X, Y, dip Z)
    bool empty() const { return moves.empty() && cycles.empty(); }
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
    SurfaceForm     // Yüzey formunda işleme (dik: Z-sabit, yatık: paralel)
};

QStringList opTypeNames();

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

    QString typeName() const;
};

struct MachiningContext {
    const Mesh *mesh = nullptr;
    const Drawing2D *drawing = nullptr;
    Bounds model;   // Model sınırları (mesh yoksa çizim + kalınlık)
    Bounds stock;   // Ham parça kutusu
    const ToolLibrary *tools = nullptr;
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
