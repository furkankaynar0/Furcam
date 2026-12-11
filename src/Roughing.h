#pragma once
#include "HeightMap.h"
#include "Operations.h"

#include <QPointF>
#include <clipper2/clipper.h>
#include <vector>

// Kaba işleme ortak yardımcıları: seviyeler, düz alan algılama, hücre maskesinden poligon.
// İşlem penceresindeki Genel / Derinlik / Kontrol / Yaklaşma ayarları burada motora bağlanır.
namespace rough {

// XY payıyla hesaplanmış CL haritasına Z payı farkını ekle (XY ve Z payı ayrıysa)
void applyZAllowance(HeightMap &cl, const OpParams &p);

// Üstten alta kesme seviyeleri: paso derinliği, eşit dağıtma ve düz alan (ek kesim) seviyeleri
std::vector<double> levels(double top, double bottom, const OpParams &p, const std::vector<double> &flats);

// Düz alanlar: aynı yükseklikte (0,01 mm) en az minCells hücre bulunan CL değerleri. inside boşsa tüm ızgara.
std::vector<double> findFlats(const HeightMap &cl, const std::vector<unsigned char> &inside, double minCells, double top, double bottom);

// Hücre maskesini (1 = takım merkezi burada olabilir) kapalı poligonlara çevir. Poligon, hücre merkezleri bölgesinin içinde kalır.
Clipper2Lib::PathsD maskToPaths(const std::vector<unsigned char> &mask, int nx, int ny, double x0, double y0, double res);

// 4-komşulu bağlı bölgeleri etiketle; etiket -1: maske dışı. Bölge sayısını döndürür.
// Ada ofseti: kesilebilir bölgenin içinde kalan (kenara değmeyen) adaların çevresinden off mm uzak dur
void applyIslandOffset(std::vector<unsigned char> &cut, int nx, int ny, double res, double off);

int labelComponents(const std::vector<unsigned char> &mask, int nx, int ny, std::vector<int> &labels);

}  // namespace rough

// 3D Z-seviye kaba işleme (forma göre / paralel), artık işleme için ref = önceki takım
bool computeZLevelRough(Operation &op, const MachiningContext &ctx, const Tool &tool, const Tool *ref = nullptr);
