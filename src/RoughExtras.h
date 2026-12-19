#pragma once
#include "Operations.h"
#include "Features.h"

// Kaba işleme (EdgeCAM düzeni) için motor sonrası ortak ayarlar: kavramaya göre ilerleme, tam genişlikte kesimde
// trokoidal / açılı kesim / talaş ilerlemesi, yaklaşma ilerleme ve devir yüzdeleri, ön delik, işlem sonu güvenlik
// mesafesi, terskesim notu. Z-seviye, artık ve dalgaformu (adaptif) kaba işlemede kullanılır.
namespace roughx {

// Fikstür kutuları modele eklenmiş kopya (fikstür kontrolü açıksa); takım fikstürleri model gibi atlar
Mesh withFixtures(const Mesh &mesh, const OpParams &p);
// Delik unsurlarını ağız Z'sinde düz kapakla kapatır (3D bitirmede takım deliğe inmez). maxDia 0 = hepsi.
Mesh withCappedHoles(const Mesh &mesh, const std::vector<Feature> &features, double maxDia, int *capped = nullptr);
// En yüksek fikstür üstü (yoksa -1e30)
double fixtureTop(const OpParams &p);

void apply(Operation &op, const MachiningContext &ctx, const Tool &tool);
// Terskesim bul: alttan görünen yüzeyleri G-kod notu ve uyarı olarak ekle
void undercutNote(Operation &op, const MachiningContext &ctx);

}  // namespace roughx
