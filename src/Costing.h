#pragma once
// Parça maliyeti ve teklif fiyatı (hesap; ekran CostDialog'da)
#include <QString>

namespace cost {

struct Input {
    int quantity = 1;
    double cycleMin = 0;        // parça başı tezgah süresi
    double loadMin = 0;         // parça başı bağlama / çözme
    double setupMin = 0;        // bir kez: hazırlık, programlama
    double hourRate = 0;        // tezgah + işçilik saat ücreti
    double kg = 0, kgPrice = 0; // kütük ağırlığı ve kilo fiyatı
    double toolPerPart = 0;     // takım payı
    double otherPerPart = 0;    // kaplama, ısıl işlem, fason...
    double profitPct = 0;       // maliyetin üstüne
    double vatPct = 20;
};
struct Result {
    double machine = 0, setup = 0, material = 0, tool = 0, other = 0;  // parça başı
    double cost = 0;            // parça maliyeti
    double profit = 0;
    double unit = 0;            // birim satış fiyatı, kuruşa yuvarlanmış (KDV hariç)
    double net = 0, vat = 0, total = 0;  // adet toplamı
    double lotHours = 0;        // işin tezgahta süresi
};
Result compute(const Input &in);
double weightKg(double volumeCm3, double density);  // g/cm³
double millDensity(int material);   // MaterialGroup sırası
double latheDensity(int material);  // latheMaterials() sırası
QString money(double v, const QString &unit);       // 1.234,50 TL

}  // namespace cost
