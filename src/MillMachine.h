#pragma once
// Tezgah simülasyonu: Wellon VMC 1160 (freze). Ölçüler katalog değerlerine yakın temsili; tutucular Akko ölçüleriyle.
#include "Mesh.h"
#include "Tool.h"

#include <QHash>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QStringList>
#include <vector>

namespace machine {

// ---------------- Freze: Wellon VMC 1160 (M80, BT40) ----------------
// Tüm parçalar iş parçası (G54) koordinatında çizilir: tabla ve mengene parçayla sabittir, kızak / kolon / kafa
// takım ucuyla birlikte hareket eder (tabla hareketinin tersi).
// İş parçasının bağlanması (mengene, pabuç). Ölçüler mm; çizim ve çarpışma kontrolü buna göre yapılır
struct Fixture {
    enum Kind { Auto = 0, Vise = 1, Clamps = 2, None = 3 };  // Auto: kütük sığarsa mengene, büyükse pabuç. None: mıknatıs / vakum tabla
    Kind kind = Auto;
    QString name;
    double jawWidth = 176;    // Çene genişliği
    double jawHeight = 51;    // Çene yüksekliği (mengene rayının üstünden)
    double jawThick = 25;     // Çene kalınlığı
    double maxOpen = 330;     // En büyük ağız açıklığı
    double bodyHeight = 99;   // Tabladan mengene rayına yükseklik
    double bodyLength = 430;  // Gövde boyu (çenelerin açıldığı yönde)
    double grip = 0;          // Çenenin tuttuğu derinlik (kütük altından); 0 = otomatik
    bool turned = false;      // true: çeneler X yönünde sıkar (mengene 90° dönük)
    int count = 1;            // Yan yana mengene sayısı
    double shift = 0;        // Mengenenin çene boyunca kütük ortasından kaçıklığı
    double spacing = 250;     // Mengeneler arası (merkezden merkeze)
    double clampHeight = 30, clampLength = 60, clampWidth = 40;  // Pabuç
    double tableGap = 0;      // Pabuçlu bağlamada parça altı takoz yüksekliği
    bool hidden = false;      // Mengenesiz görünüm: bağlama çizilmez ve çarpışmada sayılmaz, ölçüleri durur
    static constexpr double kHiddenGap = 30;  // mengenesizken parça altı takoz
    double gripFor(const Bounds &stock) const;
    QJsonObject toJson() const;
    static Fixture fromJson(const QJsonObject &o);
    bool operator==(const Fixture &o) const { return name == o.name && toJson() == o.toJson(); }
};
// Kütük bu bağlamaya sığıyor mu: ağız açıklığı, tutma derinliği, çene genişliği. Boş = sorun yok
QStringList fixtureIssues(const Bounds &stock, const Fixture &f);

struct MillMachine {
    enum Part { Clamping = 0, Coolant = 1, PartCount };  // mengene / pabuç, soğutma sıvısı; gövde MachineBody (wellon)
    std::vector<Mesh> parts;        // Part sırasıyla
    struct Box {
        QString name;
        Bounds b;
    };
    std::vector<Box> fixed;         // Çarpışma kutuları (mengene, tabla), parça koordinatında
    Bounds fit;                     // Tezgahın tamamı (takım parça ortasındayken)
    QVector3D tableCenter;          // Tabla üst yüzü ortası
    double tableTop = 0;
    bool vise = true;               // false: kütük büyük, doğrudan tablaya pabuçla bağlı
    // Stroklar (VMC 1160): X 1100, Y 600, Z 600 (burun tabla arası 120..720)
    double travelX = 1100, travelY = 600, noseMin = 120, noseMax = 720;
};
MillMachine buildMill(const Bounds &stock, const Fixture &fixture = {});
// Hortumlardan takım ucuna soğutma sıvısı (Coolant parçası; kafayla hareket eder). gauge: burundan uca boy
Mesh millCoolant(double gauge);
// Takım ucu ve mastar boyuna göre parça dönüşümleri (Part sırasıyla)
std::vector<QMatrix4x4> millTransforms(const MillMachine &m, const QVector3D &tip, double gauge);
// Wellon gövdesinin birlikte yürüyen bölümleri: table, divizor (4. eksen, tablada), saddle, base, column, head
QHash<QString, QMatrix4x4> millGroups(const MillMachine &m, const QVector3D &tip, double gauge);
// Tutucu / iş mili / kafa / kesici ile mengene ve tabla çarpışmaları, strok aşımları. Boş = sorun yok
QStringList millHits(const MillMachine &m, const QVector3D &tip, const Tool &t);

}  // namespace machine
