#pragma once
#include "Operations.h"

#include <functional>

// 4. eksen döner kaba, "forma göre": silindir yüzeyindeki cepler (kesme topu gözleri, kam kanalları, merdane desenleri)
// bölge bölge, kenara paralel halkalarla boşaltılır. Takım A ekseninin üstünde durur (Y = eksen), X ve A birlikte yürür,
// yarıçap her katmanda sabittir.
//
// Yöntem: her katmanda modelin o yarıçaptaki silindirik kesiti (X, açı) düzlemine açılır; her ızgara noktasının kesite
// uzaklığından takım yarıçapı ve pay düşülür. Bu alanın eş uzaklık eğrileri halkalardır. Açı yönü baştan süreklidir:
// dikiş yeri yoktur, çevreyi dolanan halkalar da (uç bantları) kendiliğinden çıkar.
namespace rotpocket {

struct Input {
    double x0 = 0, x1 = 0;                  // takım merkezinin X aralığı (model)
    double aBeg = 0, aSpan = 360;           // A aralığı (derece)
    bool limited = false;                   // false: tam tur
    std::function<double(double)> stockR;   // A açısında kütük yüzeyinin eksenden uzaklığı
};

// op.path.moves ve op.warnings doldurulur. Ayarlar: stepDown, stepOverPct, allowance, rotRegion, climb, approach, rampAngle.
bool compute(Operation &op, const MachiningContext &ctx, const Tool &tool, const Input &in);

}  // namespace rotpocket
