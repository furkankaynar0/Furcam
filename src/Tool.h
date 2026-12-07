#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <vector>

enum class ToolType {
    FlatEndMill,   // Düz parmak freze
    BallEndMill,   // Küre uçlu freze
    BullNose,      // Köşe radyuslu freze
    FaceMill,      // Alın (yüzey) frezesi
    Drill,         // Matkap
    Tap,           // Kılavuz
    Chamfer,       // Pah frezesi
};

QStringList toolTypeNames();

// Takım tutucu. Varsayılan: BT40 ER32 pens tutucu.
struct Holder {
    QString name = QStringLiteral("BT40 ER32");
    double maxShankDiameter = 20.0;  // ER32 pensin alabildiği en büyük sap çapı (mm)
    double minShankDiameter = 2.0;
    double noseDiameter = 50.0;      // Somun dış çapı (çarpışma kontrolü için yaklaşık)
    double noseLength = 70.0;        // Pens ağzından mile kadar tutucu boyu (yaklaşık)
};

struct Tool {
    int number = 1;                  // T numarası
    QString name;
    ToolType type = ToolType::FlatEndMill;
    double diameter = 10.0;          // Kesici çap (mm)
    double cornerRadius = 0.0;       // Köşe radyusu (küre uçluda çap/2)
    double shankDiameter = 10.0;
    double fluteLength = 22.0;       // Kesme boyu
    double stickout = 40.0;          // Pensten taşma boyu
    double pointAngle = 118.0;       // Matkap uç açısı / pah açısı
    double pitch = 0.0;              // Kılavuz adımı (mm)
    int flutes = 4;
    Holder holder;

    // Geçerli değilse Türkçe hata listesi döner
    QStringList validate() const;

    QJsonObject toJson() const;
    static Tool fromJson(const QJsonObject &o);
};

class ToolLibrary {
public:
    std::vector<Tool> tools;

    static ToolLibrary defaults();
    bool load(const QString &path, QString *error = nullptr);
    bool save(const QString &path, QString *error = nullptr) const;
    int nextFreeNumber() const;
};
