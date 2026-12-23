#include "Costing.h"

#include <QLocale>
#include <algorithm>
#include <cmath>

namespace cost {
namespace {
double cents(double v) { return std::round(v * 100) / 100; }
}

Result compute(const Input &in) {
    Result r;
    const int n = std::max(1, in.quantity);
    r.machine = (in.cycleMin + in.loadMin) / 60 * in.hourRate;
    r.setup = in.setupMin / 60 * in.hourRate / n;
    r.material = in.kg * in.kgPrice;
    r.tool = in.toolPerPart;
    r.other = in.otherPerPart;
    r.cost = r.machine + r.setup + r.material + r.tool + r.other;
    r.unit = cents(r.cost * (1 + in.profitPct / 100));
    r.profit = r.unit - r.cost;
    r.net = cents(r.unit * n);
    r.vat = cents(r.net * in.vatPct / 100);
    r.total = r.net + r.vat;
    r.lotHours = ((in.cycleMin + in.loadMin) * n + in.setupMin) / 60;
    return r;
}

double weightKg(double cm3, double density) { return std::max(0.0, cm3) * density / 1000; }

double millDensity(int m) {
    static const double d[] = {7.85, 7.85, 7.75, 7.2, 2.8, 8.9, 1.8, 1.4};
    return m >= 0 && m < int(sizeof(d) / sizeof(d[0])) ? d[m] : 7.85;
}
double latheDensity(int m) {
    static const double d[] = {7.85, 7.85, 7.85, 7.9, 7.2, 2.75, 8.5, 1.4, 7.7};
    return m >= 0 && m < int(sizeof(d) / sizeof(d[0])) ? d[m] : 7.85;
}

QString money(double v, const QString &unit) {
    return QLocale(QLocale::Turkish, QLocale::Turkey).toString(v, 'f', 2) + QLatin1Char(' ') + unit;
}
}  // namespace cost
