#pragma once
#include "HeightMap.h"
#include "Operations.h"

#include <QByteArray>
#include <functional>
#include <memory>
#include <vector>

// Gerçek kütük: kutu ya da silindir yerine kapalı bir ağ (Stock::body). Dosyadan (STL / STEP: döküm, kaba kesilmiş
// parça) ya da önceki bağlamanın simülasyonundan gelir. Yukarıdan görünen yüzeyi hesaplarda kullanılır.

// Kütüğün başlangıç yüksekliği (simülasyon ızgarası): kutu, silindir / boru ya da gerçek kütük. Boş hücreler tabandadır.
void rasterStock(HeightMap &st, const Bounds &stock, bool cyl, QPointF c, double r, double ri, const Mesh *body, double res);

// Verilen ızgarada gerçek kütüğün üst yüzeyi; kütüğün olmadığı hücreler kEmptyStock. Dik duvarda emniyetli taraf
// için komşu hücrelerin en yükseği alınır.
constexpr float kEmptyStock = -1.0e9f;
std::vector<float> stockBodyTops(const Mesh &body, double x0, double y0, double res, int nx, int ny);

// İşlemlerden sonra kalan kütük, kapalı ağ olarak (üst yüzey simülasyondan, alt yüzey kütükten). İptalde / malzeme
// kalmazsa boş. Kesilip ayrılan artıklar atılır; parçayı taşıyan bölüm kalır.
std::shared_ptr<Mesh> remainingStock(const std::vector<const Operation *> &ops, const MachiningContext &ctx, const std::function<bool(double)> &progress = {});

// Takım yollarının parmak izi: kütük hangi yollardan geldiyse onları tanır (sonradan değişti mi?)
// count: yalnız ilk bu kadar işlem
QByteArray pathsKey(const std::vector<Operation> &ops, size_t count = size_t(-1));
