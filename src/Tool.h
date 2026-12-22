#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <vector>

// Takım tipi. Sayısal değerler takimlar.json dosyasında saklanır: yeni tipler HEP sona eklenir.
enum class ToolType {
    FlatEndMill,   // Parmak freze (düz uçlu)
    BallEndMill,   // Küre uçlu freze
    BullNose,      // Köşe radyuslu freze
    FaceMill,      // Alın (yüzey) frezesi
    Drill,         // Matkap
    Tap,           // Kılavuz
    Chamfer,       // Pah frezesi
    SlotDrill,     // Kanal frezesi (2 ağız, merkez kesen)
    ThreadMill,    // Diş frezesi
    TSlot,         // T-kanal frezesi
    Lollipop,      // Lolipop (alttan kesen küre)
    TaperMill,     // Konik freze
    Dovetail,      // Kırlangıç kuyruğu frezesi
    Engraver,      // Gravür (V uç)
    Reamer,        // Rayba
    Boring,        // Bara (delik büyütme)
    CenterDrill,   // Punta matkabı
    Countersink,   // Havşa
    Probe,         // Ölçme probu
    Nozzle,        // Eklemeli imalat nozulu
    Count
};

// Takım kütüphanesi sekmeleri (EdgeCAM düzeni): Freze / Delik / Prob / Eklemeli
enum class ToolCategory { Milling, Hole, Probe, Additive };

QStringList toolTypeNames();                       // ToolType sırasıyla Türkçe adlar
QString toolTypeName(ToolType t);
ToolCategory toolCategory(ToolType t);
QString toolCategoryName(ToolCategory c);
std::vector<ToolType> toolTypesIn(ToolCategory c);
bool isCuttingMill(ToolType t);                    // Yüzey/cep işleyebilen freze (adaptif, kaba vb.)
bool isHoleTool(ToolType t);                       // Matkap, kılavuz, rayba, punta, havşa, bara

// Takım tutucu. Varsayılan: BT40 ER32 pens tutucu.
struct Holder {
    QString name = QStringLiteral("BT40 ER32");
    double maxShankDiameter = 20.0;  // ER32 pensin alabildiği en büyük sap çapı (mm)
    double minShankDiameter = 2.0;
    double noseDiameter = 50.0;      // Somun dış çapı (çarpışma kontrolü için yaklaşık)
    double noseLength = 70.0;        // Pens ağzından mile kadar tutucu boyu (yaklaşık)
};

enum class FeedMode { PerMinute, PerRev };          // İlerleme tipi: Dakikada (mm/dk) / Devirde (mm/dev)
enum class Coolant { None, Flood, Air, Through };   // Soğutma: yok / sıvı (M8) / hava / takım içinden

struct Tool {
    // --- Genel ---
    int number = 1;                  // Takım No (T)
    int offset = 0;                  // Ofset (H). 0 = takım numarasıyla aynı
    QString name;                    // TakımDeposu adı (takım tanımı)
    bool favorite = false;           // Depoda "Sık Kullanılanlar" sekmesinde
    QString mountName;               // Bağlama tanımı
    QString description;             // Açıklama
    QString groupCode;               // Grup kodu
    QString codeNo;                  // Kod no (sipariş/katalog)
    ToolType type = ToolType::FlatEndMill;
    double diameter = 10.0;          // Kesici çap (mm)
    double cornerRadius = 0.0;       // Uç (köşe) radyusu; küre uçluda çap/2
    double pointAngle = 118.0;       // Açı: matkap uç açısı / pah, V uç, konik, kırlangıç açısı
    double threadAngle = 60.0;       // Diş açısı (diş frezesi, kılavuz)
    double smallDiameter = 0.0;      // Küçük çap: pah/V ucu, boyun, kırlangıç üst çapı, punta pilot çapı
    bool inchUnits = false;          // Birimler (yalnız gösterim; değerler hep mm saklanır)
    FeedMode feedMode = FeedMode::PerMinute;

    // --- Diğer ---
    double shankDiameter = 10.0;
    double fluteLength = 22.0;       // Takım kesme boyu
    double stickout = 40.0;          // Max kesme boyu (pensten taşma)
    double pitch = 0.0;              // Diş adımı (mm)
    int flutes = 4;
    QString toolMaterial = QStringLiteral("Karbür");
    QString note;

    // --- Yükleme ---
    Holder holder;

    // --- TakımDeposu (ATC) ---
    int pocket = 0;                  // Magazin cebi (1-24). 0 = takım numarasıyla aynı
    bool fixedPocket = false;        // Sabit cep (ATC rastgele yerleştirmesin)

    // --- Spindle ---
    bool spindleCCW = false;         // false: M3 saat yönü, true: M4
    int defaultRpm = 0;              // 0 = malzemeye göre öner
    double defaultFeed = 0;          // 0 = öner. Birim feedMode'a göre
    double defaultPlunge = 0;        // mm/dk, 0 = öner
    Coolant coolant = Coolant::Flood;

    // --- Açılı kafa ---
    bool angleHead = false;
    double angleHeadAngle = 90.0;
    double angleHeadOffset = 0.0;

    int hOffset() const { return offset > 0 ? offset : number; }
    int atcPocket() const { return pocket > 0 ? pocket : number; }
    ToolCategory category() const { return toolCategory(type); }

    // Geçerli değilse Türkçe hata listesi döner
    QStringList validate() const;
    // Engellemeyen uyarılar (ATC'ye sığmıyor, devir sınırı vb.)
    QStringList warnings(int atcSize = 24, int maxRpm = 12000) const;

    QJsonObject toJson() const;
    static Tool fromJson(const QJsonObject &o);
};

// Otomatik planlamada depo takımlarının geçici numaraları buradan başlar; T numarası sonra kullanıcıdan alınır
constexpr int kDepotNumberBase = 100000;
// "T9  " ya da T'si henüz verilmemiş depo takımı için boş metin
inline QString toolNumberPrefix(int number) { return number >= kDepotNumberBase ? QString() : QStringLiteral("T%1  ").arg(number); }

class ToolLibrary {
public:
    std::vector<Tool> tools;

    static ToolLibrary defaults();
    static ToolLibrary standard();  // örnekler + standart takım kataloğu (tüm yaygın tipler ve ölçüler)
    bool load(const QString &path, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
    int nextFreeNumber() const;
    const Tool *find(int number) const;
};
