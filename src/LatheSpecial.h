#pragma once
// Torna: tırtıl, poligon tornalama, delik içine kama kanalı vurma ve standart diş tablosu.
#include "Lathe.h"

namespace lathe {

// ---- Standart dişler ----
// Diş standardı (OpParams::threadStd): 0 elle, sonra tablolar
enum class ThreadStd { Manual, Metric, MetricFine, G, R, NPT, Tr, Count };
QStringList threadStdNames();
struct ThreadSpec {
    QString size;        // "M20x2.5", "G 1/2", "Tr 24x5"
    double pitch = 1.5;
    double dia = 20;     // diş üstü (dışta) ya da diş dibi (içte) çapı, diş başlangıcında
    double depth = 0;    // diş yüksekliği (yarıçapta)
    int angle = 60;
    double taper = 0;    // çapta koniklik (1:16 = 0.0625)
    double length = 0;   // standarttaki faydalı diş boyu (0 = belirtilmemiş)
};
std::vector<ThreadSpec> threadTable(ThreadStd s, bool internal);
// Z'de diş çapının yarıçapta farkı (konik dişte): dış diş aynaya doğru büyür, iç diş küçülür
double threadGrow(const OpParams &p, bool outside, double z);

// ---- Kama kanalı (DIN 6885/1): delik çapına göre genişlik ve delikten derinlik t2 ----
struct KeySize { double width = 0, depth = 0; };
KeySize keyForBore(double dia);

// ---- Poligon: takım milin iki katı hızla döner, uçlar parçada elips çizer ----
int polygonSides(const Tool &t);  // uç sayısı x 2
// En küçük yarıçap (ağzın yarısı) ve uç dairesi çapıyla çıkan gerçek kesit (u, v), C açısı phase
Poly polygonSection(double minR, double toolDia, int teeth, double phaseDeg, int samples = 720);
// Yüzün ortası ile köşesi arasındaki bombe (mm)
double polygonBulge(double af, double toolDia, int teeth, double cornerDia);

void computeKnurl(Operation &op, const Job &job, const Tool &t);
void computePolygon(Operation &op, const Job &job, const Tool &t);
void computeKeySlot(Operation &op, const Job &job, const Tool &t);

}  // namespace lathe
