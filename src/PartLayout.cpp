#include "PartLayout.h"

#include <algorithm>
#include <cmath>

namespace {
QString coord(double v) {
    QString s = QString::number(v, 'f', 3);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    return s;  // "220." : ondalık noktası kalır
}
}  // namespace

QVector3D PartLayout::offset(int k) const {
    if (kind != Grid || nx < 1) return {};
    const int row = k / nx, col = row % 2 ? nx - 1 - k % nx : k % nx;
    return {float(col * dx), float(row * dy), 0};
}

std::vector<QString> PartLayout::selects(int wcs) const {
    std::vector<QString> out;
    if (parts() < 2) return out;
    for (int k = 0; k < parts(); ++k) {
        if (kind == Grid) {
            const QVector3D o = offset(k);
            out.push_back(QStringLiteral("G52 X%1 Y%2").arg(coord(o.x()), coord(o.y())));
        } else if (extended) {
            out.push_back(QStringLiteral("G54.1 P%1").arg(firstP + k));
        } else {
            out.push_back(QStringLiteral("G%1").arg(wcs + k));
        }
    }
    return out;
}

QString PartLayout::restore(int wcs) const { return kind == Grid ? QStringLiteral("G52 X0. Y0.") : QStringLiteral("G%1").arg(wcs); }

QString PartLayout::describe(int wcs) const {
    if (parts() < 2) return QStringLiteral("Tek parça");
    if (kind == Grid) return QStringLiteral("%1 parça: %2 x %3, aralık X %4 Y %5 mm, G%6 ilk parçada").arg(parts()).arg(nx).arg(ny).arg(dx, 0, 'g', 6).arg(dy, 0, 'g', 6).arg(wcs);
    if (extended) return QStringLiteral("%1 parça: G54.1 P%2 - P%3").arg(count).arg(firstP).arg(firstP + count - 1);
    return QStringLiteral("%1 parça: G%2 - G%3").arg(count).arg(wcs).arg(wcs + count - 1);
}

QStringList PartLayout::issues(const Bounds &stock, const std::vector<const Operation *> &ops, const ToolLibrary &tools, const MachineLimits &machine, int wcs,
                               const std::vector<int> &usedWcs) const {
    QStringList w;
    if (parts() < 2 || !stock.valid) return w;
    if (kind == Offsets) {
        if (extended) {
            if (firstP + count - 1 > 48) w << QStringLiteral("G54.1'de en çok P48 var.");
        } else {
            if (wcs + count - 1 > 59) w << QStringLiteral("G%1'den sonra %2 sıfır yok (son sıfır G59). G54.1 P seçin.").arg(wcs).arg(count);
            for (int u : usedWcs)
                if (u > wcs && u < wcs + count) w << QStringLiteral("G%1 öbür bağlamanın iş sıfırı, iki yerde kullanılamaz.").arg(u);
        }
        return w;
    }
    const QVector3D sz = stock.size();
    if ((nx > 1 && dx < sz.x() - 1e-3) || (ny > 1 && dy < sz.y() - 1e-3)) {
        w << QStringLiteral("Aralık kütükten küçük: parçalar üst üste biniyor (kütük %1 x %2 mm).").arg(sz.x(), 0, 'f', 1).arg(sz.y(), 0, 'f', 1);
        return w;
    }
    // Kesme ya da alçak hareketlerde takım yan parçanın kütüğüne girer mi?
    double x0 = stock.min.x(), x1 = stock.max.x(), y0 = stock.min.y(), y1 = stock.max.y();
    for (const Operation *op : ops) {
        double r = 0;
        for (const Tool &t : tools.tools)
            if (t.number == op->p.toolNumber) r = t.diameter / 2;
        const auto &mv = op->path.moves;
        for (size_t i = 0; i < mv.size(); ++i) {
            // Hareketin iki ucundan biri kütük üstünden aşağıdaysa sayılır
            const float z = i ? std::min(mv[i].p.z(), mv[i - 1].p.z()) : mv[i].p.z();
            if (z >= stock.max.z() - 1e-3f) continue;
            for (size_t k = i ? i - 1 : i; k <= i; ++k) {
                x0 = std::min(x0, mv[k].p.x() - r); x1 = std::max(x1, mv[k].p.x() + r);
                y0 = std::min(y0, mv[k].p.y() - r); y1 = std::max(y1, mv[k].p.y() + r);
            }
        }
    }
    const double needX = std::max(x1 - stock.min.x(), stock.max.x() - x0), needY = std::max(y1 - stock.min.y(), stock.max.y() - y0);
    if (nx > 1 && dx < needX - 1e-3) w << QStringLiteral("Takım X'te yan parçaya değiyor: X aralığı en az %1 mm olmalı.").arg(std::ceil(needX + 1), 0, 'f', 0);
    if (ny > 1 && dy < needY - 1e-3) w << QStringLiteral("Takım Y'de yan parçaya değiyor: Y aralığı en az %1 mm olmalı.").arg(std::ceil(needY + 1), 0, 'f', 0);
    const double spanX = (nx - 1) * dx + x1 - x0, spanY = (ny - 1) * dy + y1 - y0;
    if (spanX > machine.travelX) w << QStringLiteral("Dizi X'te %1 mm, tezgah stroğu %2 mm.").arg(spanX, 0, 'f', 0).arg(machine.travelX, 0, 'f', 0);
    if (spanY > machine.travelY) w << QStringLiteral("Dizi Y'de %1 mm, tezgah stroğu %2 mm.").arg(spanY, 0, 'f', 0).arg(machine.travelY, 0, 'f', 0);
    return w;
}

QJsonObject PartLayout::toJson() const {
    return {{"kind", int(kind)}, {"nx", nx}, {"ny", ny}, {"dx", dx}, {"dy", dy}, {"count", count}, {"extended", extended}, {"firstP", firstP}};
}

PartLayout PartLayout::fromJson(const QJsonObject &o) {
    PartLayout l;
    l.kind = Kind(std::clamp(o["kind"].toInt(), 0, 2));
    l.nx = std::clamp(o["nx"].toInt(2), 1, 20);
    l.ny = std::clamp(o["ny"].toInt(1), 1, 20);
    l.dx = o["dx"].toDouble();
    l.dy = o["dy"].toDouble();
    l.count = std::clamp(o["count"].toInt(2), 1, 48);
    l.extended = o["extended"].toBool();
    l.firstP = std::clamp(o["firstP"].toInt(1), 1, 48);
    return l;
}
