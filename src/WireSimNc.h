#pragma once
// NC programı ile 3B simülasyonun eşleşmesi: her satırın simülasyondaki başlangıç ve bitiş anı.
#include "WireSim.h"

#include <QStringList>
#include <vector>

namespace wire {

struct NcLine {
    double from = 0, to = 0;  // saniye; hareketsiz satırda ikisi aynı
    bool motion = false;      // tel bu satırda yürür
};
struct NcStop {
    double t = 0;
    int line = 0;
    bool beforeTab = false;  // bağ kesilmeden önceki duruş: göbek tutulur
};
struct NcSync {
    QStringList text;
    std::vector<NcLine> lines;
    std::vector<NcStop> stops;     // M00 satırları
    int lineAt(double t) const;    // o anda işlenen satır (0'dan)
    int step(int line, int dir) const;  // önceki / sonraki tel hareketi ya da duruş; yoksa -1
};
NcSync syncNc(const Sim &sim, const std::vector<wire::Cut> &cuts, const Settings &s);

}  // namespace wire
