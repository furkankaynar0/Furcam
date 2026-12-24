#pragma once
// Yüzey seçerek işleme: 3D bitirme yalnız tıklanan yüzeylerde çalışır, korunan yüzeylere takım yaklaşmaz.
// STEP / IGES modelinde yüzeyler dosyadaki gerçek yüzlerdir; STL'de düz ve yumuşak geçen üçgenler gruplanır.
#include "HeightMap.h"
#include "Mesh.h"
#include "Operations.h"

#include <vector>

namespace facesel {

// Üçgen başına yüzey numarası (0'dan). Aynı model her zaman aynı numaraları verir
std::vector<int> faceIds(const Mesh &mesh);

struct Face {  // yüzeyin tanınması için
    QVector3D center, normal;  // alan ağırlıklı orta ve ortalama yön
    double area = 0;
    Bounds box;
};
std::vector<Face> describe(const Mesh &mesh, const std::vector<int> &ids);

// Seçili yüzeylerin yeni modeldeki karşılığı. Hiçbiri bulunamazsa {-1}: boş liste "tüm model" demek olurdu.
// changed: karşılığı var ama ölçüsü değişmiş yüzey sayısı da dahil kaybolan / değişen var mı
std::vector<int> remap(const std::vector<int> &selection, const std::vector<Face> &before, const std::vector<Face> &after, int *lost = nullptr);

// Verilen yüzeylere keskin köşe olmadan bağlanan yüzeyler (kendileri dahil)
std::vector<int> tangents(const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces);

constexpr QVector3D kWorkColor{0.16f, 0.72f, 0.70f}, kGuardColor{0.86f, 0.30f, 0.26f};  // 3B ekranda işlenecek / korunacak

bool supports(OpType t);  // yüzey seçimi bu stratejide kullanılır mı

// Seçili yüzeylerin XY kutusu (yoksa valid = false)
Bounds bounds(const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces);

// Yolu süzer: faces doluysa yalnız takımın o yüzeylere değdiği yerler kalır; takım guard yüzeylerine guardClear'dan
// fazla yaklaşmaz. Kısa boşluklar modelin üstünden kesme ilerlemesiyle bağlanır, uzunlar safeZ'den geçer.
struct ClipResult {
    bool changed = false;
    bool cancelled = false;
};
ClipResult clip(Toolpath &path, const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces, const std::vector<int> &guard, double guardClear,
                const Tool &tool, double allowance, double res, double safeZ, const std::function<bool(double)> &progress = {});

}  // namespace facesel
