#include "WireGauges.h"
#include "Art.h"
#include "Theme.h"

#include <QLocale>
#include <QPainter>
#include <algorithm>
#include <cmath>

namespace wiresim {
QColor roughColor() { return QColor(0xE8, 0x5D, 0x14); }
QColor fineColor() { return QColor(0x2B, 0x6C, 0xD9); }
QColor angleColor(double part) {
    static const QColor stops[3] = {QColor(0x2B, 0x7B, 0xE0), QColor(0xE8, 0xC2, 0x1A), QColor(0xD8, 0x38, 0x1B)};
    const double u = std::clamp(part, 0.0, 1.0) * 2;
    const int i = std::min(1, int(u));
    const double f = u - i;
    const auto mix = [&](int a, int b) { return int(std::lround(a + (b - a) * f)); };
    return QColor(mix(stops[i].red(), stops[i + 1].red()), mix(stops[i].green(), stops[i + 1].green()), mix(stops[i].blue(), stops[i + 1].blue()));
}
}  // namespace wiresim

namespace {
constexpr double kDial = 150, kSection = 150, kRead = 132, kPad = 8;
QString deg(double v, int digits) { return QLocale(QLocale::Turkish).toString(v, 'f', digits) + QChar(0x00B0); }
QFont scaled(const QFont &f, double k, bool bold = false) {
    QFont q = f;
    if (q.pointSizeF() > 0) q.setPointSizeF(q.pointSizeF() * k);
    else q.setPixelSize(std::max(8, int(q.pixelSize() * k)));
    q.setBold(bold);
    return q;
}
}  // namespace

WireGauges::WireGauges(QWidget *parent) : QWidget(parent) {
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setToolTip(QStringLiteral("X Y telin merkezidir (ofset içinde), programın ölçü düzleminde. U V telin üst ucunun alt ucuna göre kaymasıdır.\n"
                              "Kadran telin hangi yöne kaç derece yattığını gösterir. Kesitte parça sağdadır."));
}

QSize WireGauges::sizeHint() const { return {int(kDial + kSection + kRead + 4 * kPad), 172}; }

void WireGauges::set(const State &s) {
    m_s = s;
    update();
}

void WireGauges::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const RibbonColors &c = currentTheme().ribbon;
    const QFont small = scaled(font(), 0.88);
    const double r = 56, cy = 74;

    // ---- Tel kadranı ----
    const QPointF o(kPad + kDial / 2, cy);
    p.setBrush(Qt::NoBrush);
    for (int k = 1; k <= 3; ++k) {
        p.setPen(QPen(k == 3 ? c.dim : c.border, 1.2));
        p.drawEllipse(o, r * k / 3, r * k / 3);
    }
    p.setPen(QPen(c.border, 1.2));
    p.drawLine(o - QPointF(r + 4, 0), o + QPointF(r + 4, 0));
    p.drawLine(o - QPointF(0, r + 4), o + QPointF(0, r + 4));
    p.setFont(small);
    p.setPen(c.dim);
    p.drawText(QPointF(o.x() + r + 5, o.y() - 4), QStringLiteral("U"));
    p.drawText(QPointF(o.x() + 5, o.y() - r - 3), QStringLiteral("V"));
    p.drawText(QPointF(o.x() + r * 0.74, o.y() + r * 0.92), deg(m_s.full, 0));
    const double l = std::hypot(m_s.u, m_s.v), k = l > 1e-9 ? std::min(1.0, m_s.angle / std::max(0.01, m_s.full)) * r / l : 0;
    const QPointF tip = o + QPointF(m_s.u * k, -m_s.v * k);
    p.setPen(QPen(wiresim::roughColor(), 3.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(o, tip);
    p.setPen(Qt::NoPen);
    p.setBrush(wiresim::roughColor());
    p.drawEllipse(tip, 5, 5);

    // ---- Duvar kesiti: telin yattığı düzlemde, küçük açı büyütülerek ----
    const double x0 = kPad * 2 + kDial, top = 26, bottom = 122, mid = x0 + 62, right = x0 + kSection - 14, H = bottom - top;
    const double grow = m_s.angle < 3 ? 6 : m_s.angle < 6 ? 3 : m_s.angle < 20 ? 1.5 : 1;
    const double half = std::clamp(std::tan(m_s.angle * 3.14159265358979 / 180) * H * grow, 0.0, 70.0) / 2 * (m_s.lean < 0 ? -1 : 1);
    const QPointF up(mid + half, top), low(mid - half, bottom), way = up - low;
    p.setBrush(c.card2);
    p.setPen(QPen(c.border, 1));
    p.drawPolygon(QPolygonF({low, up, QPointF(right, top), QPointF(right, bottom)}));
    const double zp = bottom - std::clamp(m_s.plane / std::max(1e-6, m_s.height), 0.0, 1.0) * H;
    p.setPen(QPen(c.accent, 1.2, Qt::DashLine));
    p.drawLine(QPointF(x0, zp), QPointF(right, zp));
    p.setPen(QPen(QColor(0xD1, 0x9B, 0x16), 3, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(low - way * 0.12, up + way * 0.12);
    p.setPen(c.accent);
    p.drawText(QPointF(x0, zp - 4), m_s.planeName + QLatin1Char(' ') + QLocale(QLocale::Turkish).toString(m_s.plane, 'g', 4));

    // ---- Altyazılar ----
    p.setPen(c.dim);
    const double cap = 146, ch = 20;
    p.drawText(QRectF(kPad, cap, kDial, ch), Qt::AlignCenter, QStringLiteral("Tel kadranı"));
    const bool leans = m_s.angle > 0.01;
    p.drawText(QRectF(x0 - 6, cap, kSection, ch), Qt::AlignCenter,
               leans && grow > 1 ? QStringLiteral("Duvar, eğim %1 kat").arg(QLocale(QLocale::Turkish).toString(grow, 'g', 2)) : QStringLiteral("Duvar kesiti"));

    // ---- Değerler ----
    const auto mm = [](double v) { return QString::number(std::fabs(v) < 5e-4 ? 0.0 : v, 'f', 3); };
    const std::pair<QString, QString> rows[] = {{QStringLiteral("X"), mm(m_s.x)}, {QStringLiteral("Y"), mm(m_s.y)}, {QStringLiteral("U"), mm(m_s.u)}, {QStringLiteral("V"), mm(m_s.v)},
                                                {QStringLiteral("Açı"), deg(m_s.angle, 2)}, {QStringLiteral("En çok"), deg(m_s.most, 2)}};
    const double rx = x0 + kSection + kPad - 4, rh = 25;
    double y = 10;
    for (const auto &[name, value] : rows) {
        const QRectF box(rx, y, kRead - 4, rh);
        p.setFont(font());
        p.setPen(c.dim);
        p.drawText(box, Qt::AlignLeft | Qt::AlignVCenter, name);
        p.setFont(art::mono(10));
        p.setPen(c.text);
        p.drawText(box, Qt::AlignRight | Qt::AlignVCenter, value);
        y += rh;
    }
}

WireLegend::WireLegend(QWidget *parent) : QWidget(parent) { setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed); }

QSize WireLegend::sizeHint() const { return {m_angle ? 190 : m_skims ? 142 : 80, m_angle ? 40 : 26}; }

void WireLegend::set(bool angle, double most, bool skims) {
    m_angle = angle;
    m_most = most;
    m_skims = skims;
    updateGeometry();
    update();
}

void WireLegend::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const RibbonColors &c = currentTheme().ribbon;
    p.setPen(Qt::NoPen);
    if (m_angle) {
        const QRectF bar(8, 6, width() - 16, 9);
        QLinearGradient g(bar.topLeft(), bar.topRight());
        for (double t : {0.0, 0.5, 1.0}) g.setColorAt(t, wiresim::angleColor(t));
        p.setBrush(g);
        p.drawRoundedRect(bar, 4, 4);
        p.setPen(c.text);
        p.drawText(QRectF(8, 17, width() - 16, 22), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0°"));
        p.drawText(QRectF(8, 17, width() - 16, 22), Qt::AlignRight | Qt::AlignVCenter, deg(m_most, 1));
        return;
    }
    double x = 8;
    for (const auto &[col, name] : {std::pair{wiresim::roughColor(), QStringLiteral("Kaba")}, {wiresim::fineColor(), QStringLiteral("İnce")}}) {
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawRoundedRect(QRectF(x, height() / 2.0 - 6, 12, 12), 3, 3);
        p.setPen(c.text);
        p.drawText(QRectF(x + 18, 0, 50, height()), Qt::AlignLeft | Qt::AlignVCenter, name);
        x += 68;
        if (!m_skims) break;
    }
}
