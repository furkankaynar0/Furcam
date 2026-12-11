#pragma once
#include "Operations.h"

// İşlem penceresindeki ortak ayarların (Genel / Derinlik / Kontrol / Yaklaşma / Başlangıç noktası)
// kendi motorunda bu ayarları bilmeyen stratejilere uygulanması.
//
// Kaba işleme ailesi (Z-seviye, artık, adaptif) bu ayarları motorun içinde uygular; burada dokunulmaz.
// Diğer stratejilerde takım yolu "kesim"lere ayrılır (iki hızlı hareket arasındaki ilerleme dizisi),
// ayarlara göre süzülür / sıralanır / yönlendirilir ve bağlantılar (hızlı, yaklaşma, dalış) yeniden kurulur.
// Böylece aynı ayar her stratejide aynı anlama gelir ve G-kod çıktısına yansır.
namespace pathopt {

enum class Family {
    Rough,      // Motor ayarları kendisi uygular
    Drill,      // Delik çevrimleri (G81/G83/G84)
    Surface3D,  // Yüzeyi izleyen 3D bitirme yolları (havadan girer)
    Mill2D      // 2D / 2.5D yollar (kendi dalış ve rampalarını içerir)
};

Family familyOf(OpType t);

// Bu işlemin motoru eğim filtresini (Alan seçimi) kendisi uyguluyor mu
bool nativeSlope(OpType t);

// Hesaptan sonra: ortak ayarları takım yoluna uygula. Uyarılar op.warnings'e eklenir.
// allowanceUsed: motorun hesapta kullandığı pay (XY payı); Z payı farkı burada eklenir.
void apply(Operation &op, const MachiningContext &ctx, const Tool &tool, double allowanceUsed);

}  // namespace pathopt
