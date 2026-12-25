#pragma once
// Tel erozyon: parçayı tutan pabuç ve altlıklar, kılavuz kafalarının bunlara çarpması.
#include "WireEdm.h"

namespace wire {

struct ClampHit {
    int run = 0;          // Program::runs sırası
    int clamp = 0;
    bool upper = true;    // üst kafa (false: alt kafa)
    bool rapid = false;   // konturlar arasında, tel kesilmişken
    double depth = 0;     // kafanın pabuca girdiği boy (mm)
    QPointF at;           // telin yeri
};
// Her kontur ve pabuç için en derin çarpma. Kafa, çapı kadar silindir sayılır; pabuçtan yukarıda duruyorsa çarpmaz.
std::vector<ClampHit> clampHits(const std::vector<Cut> &cuts, const Settings &s, const Program &pr);
// Kontura göre özet: "D3 kesilirken üst kafa 2. pabuca 4.2 mm giriyor."
QStringList clampTexts(const std::vector<ClampHit> &hits, const std::vector<Cut> &cuts, const Program &pr, const std::vector<QString> &names);

}  // namespace wire
