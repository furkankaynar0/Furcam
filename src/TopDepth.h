#pragma once
#include "Operations.h"

#include <cmath>

// Başlangıç derinliği pencerede göreli gösterilir: 0 = kütüğün (yoksa parçanın) en üst noktası, + yukarı, - aşağı.
// Parametrede mutlak Z (topZ) saklanır; 0 girilirse "kütük üstü" (useStockTop) kullanılır.
namespace topdepth {
inline double ref(const MachiningContext &ctx) {
    if (ctx.stock.valid) return ctx.stock.max.z();
    if (ctx.model.valid) return ctx.model.max.z();
    return 0.0;
}
inline double toUi(const OpParams &p, const MachiningContext &ctx) {
    if (p.useStockTop) return 0.0;
    const double v = p.topZ - ref(ctx);
    return std::abs(v) < 5e-4 ? 0.0 : v;
}
inline void fromUi(OpParams &p, double refZ, double v) {
    p.useStockTop = std::abs(v) < 5e-4;
    p.topZ = refZ + (p.useStockTop ? 0.0 : v);
}
inline const char *tip() { return "0 = kütüğün (kütük yoksa parçanın) en üst noktası. + yukarı, - aşağı (mm)."; }
}  // namespace topdepth
