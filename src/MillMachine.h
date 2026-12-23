#pragma once
// Tezgah simülasyonu: Wellon VMC 1160 (freze). Ölçüler katalog değerlerine yakın temsili; tutucular Akko ölçüleriyle.
#include "Mesh.h"
#include "Tool.h"

#include <QMatrix4x4>
#include <QStringList>
#include <vector>

namespace machine {

// ---------------- Freze: Wellon VMC 1160 (M80, BT40) ----------------
// Tüm parçalar iş parçası (G54) koordinatında çizilir: tabla ve mengene parçayla sabittir, kızak / kolon / kafa
// takım ucuyla birlikte hareket eder (tabla hareketinin tersi).
struct MillMachine {
    enum Part { Table = 0, Saddle = 1, Column = 2, Head = 3, Cabin = 4, Coolant = 5, Frame = 6, PartCount };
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
MillMachine buildMill(const Bounds &stock);
// Hortumlardan takım ucuna soğutma sıvısı (Coolant parçası; kafayla hareket eder). gauge: burundan uca boy
Mesh millCoolant(double gauge);
// Takım ucu ve mastar boyuna göre parça dönüşümleri (Part sırasıyla)
std::vector<QMatrix4x4> millTransforms(const MillMachine &m, const QVector3D &tip, double gauge);
// Tutucu / iş mili / kafa / kesici ile mengene ve tabla çarpışmaları, strok aşımları. Boş = sorun yok
QStringList millHits(const MillMachine &m, const QVector3D &tip, const Tool &t);

}  // namespace machine
