#include "RibbonIcons.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QRadialGradient>

#include <array>
#include <cmath>
#include <functional>

namespace {
const QColor kBlue(31, 95, 168), kBlueL(96, 150, 214), kOrange(232, 131, 42), kGold(236, 182, 52), kGreen(58, 150, 70),
    kRed(206, 52, 46), kSteel(170, 180, 194), kSteelD(110, 122, 140), kInk(40, 52, 70), kPaper(250, 251, 253);

// Eşolçülü izdüşüm, 32×32 tasarım ızgarasında
struct Iso {
    double ox, oy, s;
    QPointF p(double x, double y, double z) const { return {ox + (x - y) * 0.866 * s, oy + (x + y) * 0.5 * s - z * s}; }
};

QPolygonF quad(const Iso &i, std::array<std::array<double, 3>, 4> q) {
    QPolygonF pg;
    for (const auto &v : q) pg << i.p(v[0], v[1], v[2]);
    return pg;
}

// Dolu blok (üst, sol-ön, sağ-ön yüz)
void box(QPainter &p, const Iso &i, double x0, double y0, double z0, double x1, double y1, double z1, QColor c, double alpha = 1.0) {
    QColor top = c.lighter(125), left = c, right = c.darker(130);
    for (QColor *q : {&top, &left, &right}) q->setAlphaF(float(alpha));
    p.setPen(QPen(c.darker(190), 0.8));
    p.setBrush(left);
    p.drawPolygon(quad(i, {{{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}}}));
    p.setBrush(right);
    p.drawPolygon(quad(i, {{{x1, y0, z1}, {x1, y1, z1}, {x1, y1, z0}, {x1, y0, z0}}}));
    p.setBrush(top);
    p.drawPolygon(quad(i, {{{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}}));
}

// Tel kafes blok (kesikli = kütük)
void wireBox(QPainter &p, const Iso &i, double x0, double y0, double z0, double x1, double y1, double z1, QPen pen) {
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const std::array<std::array<double, 3>, 8> v = {{{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                                                     {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}};
    const int e[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (auto &k : e) p.drawLine(i.p(v[k[0]][0], v[k[0]][1], v[k[0]][2]), i.p(v[k[1]][0], v[k[1]][1], v[k[1]][2]));
}

QPainterPath ellipseTop(const Iso &i, double cx, double cy, double z, double r) {
    QPainterPath path;
    for (int k = 0; k <= 40; ++k) {
        const double a = 2 * M_PI * k / 40;
        const QPointF q = i.p(cx + r * std::cos(a), cy + r * std::sin(a), z);
        k == 0 ? path.moveTo(q) : path.lineTo(q);
    }
    return path;
}

void cyl(QPainter &p, const Iso &i, double cx, double cy, double z0, double z1, double r, QColor c) {
    const QPointF a0 = i.p(cx - r * 0.7071, cy + r * 0.7071, z0), a1 = i.p(cx - r * 0.7071, cy + r * 0.7071, z1);
    const QPointF b0 = i.p(cx + r * 0.7071, cy - r * 0.7071, z0), b1 = i.p(cx + r * 0.7071, cy - r * 0.7071, z1);
    QLinearGradient g(a0, b0);
    g.setColorAt(0, c.lighter(130));
    g.setColorAt(0.5, c);
    g.setColorAt(1, c.darker(150));
    p.setPen(QPen(c.darker(190), 0.8));
    p.setBrush(g);
    QPainterPath body = ellipseTop(i, cx, cy, z0, r);
    body.addPolygon(QPolygonF({a0, a1, b1, b0}));
    p.drawPath(ellipseTop(i, cx, cy, z0, r));
    p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygonF({a0, a1, b1, b0}));
    p.setPen(QPen(c.darker(190), 0.8));
    p.drawLine(a0, a1);
    p.drawLine(b0, b1);
    p.setBrush(c.lighter(120));
    p.drawPath(ellipseTop(i, cx, cy, z1, r));
}

// Bir deliği üst yüzeyde koyu elips olarak çiz
void hole(QPainter &p, const Iso &i, double cx, double cy, double z, double r, QColor c = QColor(30, 40, 60)) {
    p.setPen(QPen(c, 0.6));
    p.setBrush(c);
    p.drawPath(ellipseTop(i, cx, cy, z, r));
}

void arrow(QPainter &p, QPointF a, QPointF b, QColor c, double w = 1.6, double head = 3.2) {
    p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap));
    const double ang = std::atan2(b.y() - a.y(), b.x() - a.x());
    const QPointF base = b - QPointF(std::cos(ang), std::sin(ang)) * head * 0.8;
    p.drawLine(a, base);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawPolygon(QPolygonF({b, b + QPointF(std::cos(ang + 2.6), std::sin(ang + 2.6)) * head,
                             b + QPointF(std::cos(ang - 2.6), std::sin(ang - 2.6)) * head}));
}

// Yaprak (belge) şekli, sağ üst köşesi kıvrık
void sheet(QPainter &p, QRectF r, QColor edge = kSteelD) {
    QPainterPath s;
    const double f = 6;
    s.moveTo(r.topLeft());
    s.lineTo(r.right() - f, r.top());
    s.lineTo(r.right(), r.top() + f);
    s.lineTo(r.bottomRight());
    s.lineTo(r.bottomLeft());
    s.closeSubpath();
    p.setPen(QPen(edge, 1));
    p.setBrush(kPaper);
    p.drawPath(s);
    p.setBrush(QColor(220, 226, 236));
    p.drawPolygon(QPolygonF({QPointF(r.right() - f, r.top()), QPointF(r.right() - f, r.top() + f), QPointF(r.right(), r.top() + f)}));
}

void badge(QPainter &p, QPointF c, double r, QColor col, const QString &txt) {
    p.setPen(QPen(col.darker(150), 0.8));
    QRadialGradient g(c - QPointF(r * 0.3, r * 0.3), r * 1.4);
    g.setColorAt(0, col.lighter(150));
    g.setColorAt(1, col);
    p.setBrush(g);
    p.drawEllipse(c, r, r);
    QFont f;
    f.setBold(true);
    f.setPixelSize(int(r * 1.45));
    p.setFont(f);
    p.setPen(Qt::white);
    p.drawText(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r), Qt::AlignCenter, txt);
}

void plus(QPainter &p, QPointF c, double r = 4.5) {
    p.setPen(QPen(QColor(30, 110, 40), 0.8));
    p.setBrush(QColor(80, 190, 80));
    QPainterPath s;
    const double t = r * 0.38;
    s.addRect(QRectF(c.x() - r, c.y() - t, 2 * r, 2 * t));
    s.addRect(QRectF(c.x() - t, c.y() - r, 2 * t, 2 * r));
    p.drawPath(s.simplified());
}

// Sıfır noktası işareti: dört dilimli siyah-beyaz top + XYZ okları
void originMark(QPainter &p, QPointF c, double r, bool axes = true) {
    if (axes) {
        arrow(p, c, c + QPointF(r * 2.3, r * 1.1), kRed, r * 0.35, r * 0.8);
        arrow(p, c, c + QPointF(r * 1.6, -r * 1.5), kGreen, r * 0.35, r * 0.8);
        arrow(p, c, c + QPointF(0, -r * 2.4), kBlue, r * 0.35, r * 0.8);
    }
    p.setPen(QPen(Qt::black, r * 0.15));
    p.setBrush(Qt::white);
    p.drawEllipse(c, r, r);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    const QRectF rr(c.x() - r, c.y() - r, 2 * r, 2 * r);
    p.drawPie(rr, 0, 90 * 16);
    p.drawPie(rr, 180 * 16, 90 * 16);
}

// Parmak freze (altın TiN kaplı)
void endMill(QPainter &p, double x, double yTop, double yTip, double w) {
    QLinearGradient g(x - w / 2, 0, x + w / 2, 0);
    g.setColorAt(0, QColor(200, 150, 40));
    g.setColorAt(0.4, QColor(255, 220, 110));
    g.setColorAt(1, QColor(160, 110, 20));
    p.setPen(QPen(QColor(120, 80, 10), 0.7));
    p.setBrush(g);
    p.drawRect(QRectF(x - w / 2, yTop, w, yTip - yTop));
    p.setPen(QPen(QColor(140, 95, 15), 0.7));
    for (double y = yTop + (yTip - yTop) * 0.45; y < yTip - 1; y += 2.6) p.drawLine(QPointF(x - w / 2, y + 1.6), QPointF(x + w / 2, y));
}

void magnifier(QPainter &p, QPointF c, double r) {
    p.setPen(QPen(QColor(60, 60, 70), r * 0.45, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c + QPointF(r * 0.7, r * 0.7), c + QPointF(r * 1.7, r * 1.7));
    QRadialGradient g(c - QPointF(r * 0.3, r * 0.3), r * 1.3);
    g.setColorAt(0, QColor(230, 245, 255, 220));
    g.setColorAt(1, QColor(150, 200, 240, 180));
    p.setBrush(g);
    p.setPen(QPen(QColor(50, 60, 80), r * 0.22));
    p.drawEllipse(c, r, r);
}

// Küçük görünüm küpü: vurgulanan yüz turuncu
void viewCube(QPainter &p, int face) {
    const Iso i{16, 12, 6.2};
    const QColor base(210, 222, 238), hi(kOrange);
    p.setPen(QPen(kInk, 0.9));
    p.setBrush(face == 2 ? hi : base);  // ön
    p.drawPolygon(quad(i, {{{0, 2, 2}, {2, 2, 2}, {2, 2, 0}, {0, 2, 0}}}));
    p.setBrush(face == 3 ? hi : base.darker(115));  // sağ
    p.drawPolygon(quad(i, {{{2, 0, 2}, {2, 2, 2}, {2, 2, 0}, {2, 0, 0}}}));
    p.setBrush(face == 1 ? hi : base.lighter(110));  // üst
    p.drawPolygon(quad(i, {{{0, 0, 2}, {2, 0, 2}, {2, 2, 2}, {0, 2, 2}}}));
    if (face == 0) {
        p.setBrush(QColor(232, 131, 42, 110));
        p.drawPolygon(quad(i, {{{0, 2, 2}, {2, 2, 2}, {2, 2, 0}, {0, 2, 0}}}));
        p.drawPolygon(quad(i, {{{2, 0, 2}, {2, 2, 2}, {2, 2, 0}, {2, 0, 0}}}));
        p.drawPolygon(quad(i, {{{0, 0, 2}, {2, 0, 2}, {2, 2, 2}, {0, 2, 2}}}));
    }
}

void drawCmd(QPainter &p, Cmd c) {
    const QColor partBlue(70, 120, 200);
    switch (c) {
    case Cmd::Open: {
        p.setPen(QPen(QColor(170, 120, 20), 1));
        p.setBrush(QColor(240, 196, 80));
        p.drawPolygon(QPolygonF({QPointF(3, 8), QPointF(12, 8), QPointF(14, 11), QPointF(27, 11), QPointF(27, 26), QPointF(3, 26)}));
        sheet(p, QRectF(8, 5, 15, 16));
        p.setBrush(QColor(252, 214, 110));
        p.drawPolygon(QPolygonF({QPointF(6, 15), QPointF(30, 15), QPointF(27, 26), QPointF(3, 26)}));
        break;
    }
    case Cmd::ImportDxf: {
        sheet(p, QRectF(6, 3, 20, 26));
        p.setPen(QPen(kBlue, 1.4));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(9, 9, 10, 7));
        p.drawEllipse(QPointF(20, 20), 3.2, 3.2);
        p.setPen(QPen(kOrange, 1.2));
        p.drawLine(QPointF(9, 24), QPointF(17, 24));
        QFont f;
        f.setBold(true);
        f.setPixelSize(7);
        p.setFont(f);
        p.setPen(kRed);
        p.drawText(QRectF(6, 3, 18, 7), Qt::AlignCenter, QStringLiteral("DXF"));
        break;
    }
    case Cmd::TestPart: {
        const Iso i{16, 9, 4.2};
        box(p, i, 0, 0, 0, 3.4, 3.4, 1.6, partBlue);
        p.setPen(QPen(QColor(25, 50, 100), 0.8));
        p.setBrush(QColor(30, 60, 110));
        p.drawPolygon(quad(i, {{{0.7, 0.7, 1.6}, {2.0, 0.7, 1.6}, {2.0, 2.0, 1.6}, {0.7, 2.0, 1.6}}}));
        hole(p, i, 2.75, 2.75, 1.6, 0.35);
        badge(p, QPointF(25, 25), 5.2, kGreen, QStringLiteral("T"));
        break;
    }
    case Cmd::SaveStl: {
        p.setPen(QPen(QColor(20, 50, 100), 1));
        p.setBrush(kBlue);
        p.drawRoundedRect(QRectF(4, 4, 24, 24), 2, 2);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(8, 4, 16, 9));
        p.setBrush(kSteel);
        p.drawRect(QRectF(9, 18, 14, 10));
        p.setBrush(kBlue);
        p.drawRect(QRectF(19, 5.5, 3, 6));
        break;
    }
    case Cmd::SaveGcode: {
        sheet(p, QRectF(5, 3, 20, 26));
        QFont f(QStringLiteral("Consolas"));
        f.setBold(true);
        f.setPixelSize(5);
        p.setFont(f);
        p.setPen(kInk);
        const char *lines[] = {"G54 G90", "G0 X0 Y0", "G1 Z-2.", "G2 X5 I2", "M30"};
        for (int k = 0; k < 5; ++k) p.drawText(QPointF(7, 10 + k * 4.2), QString::fromLatin1(lines[k]));
        badge(p, QPointF(25, 25), 5.4, kOrange, QStringLiteral("G"));
        break;
    }
    case Cmd::Exit: {
        p.setPen(QPen(kSteelD, 1));
        p.setBrush(QColor(196, 150, 100));
        p.drawRect(QRectF(5, 4, 14, 24));
        p.setBrush(QColor(150, 100, 60));
        p.drawPolygon(QPolygonF({QPointF(5, 4), QPointF(14, 7), QPointF(14, 31), QPointF(5, 28)}));
        arrow(p, QPointF(16, 16), QPointF(29, 16), kRed, 2.4, 5);
        break;
    }
    case Cmd::About: badge(p, QPointF(16, 16), 12, kBlue, QStringLiteral("i")); break;
    case Cmd::Help: badge(p, QPointF(16, 16), 12, kBlueL, QStringLiteral("?")); break;
    case Cmd::StockSetup:
    case Cmd::Stock: {
        const Iso i{16, 7, 4.6};
        box(p, i, 0.5, 0.5, 0, 2.9, 2.9, 1.3, partBlue);
        wireBox(p, i, 0, 0, 0, 3.4, 3.4, 2.2, QPen(QColor(200, 80, 20), 1.1, Qt::DashLine));
        if (c == Cmd::StockSetup) {
            p.setPen(QPen(kGold.darker(140), 0.8));
            p.setBrush(kGold);
            QPainterPath star;
            for (int k = 0; k < 10; ++k) {
                const double r = k % 2 ? 2.2 : 5.0, a = -M_PI / 2 + k * M_PI / 5;
                const QPointF q(8 + r * std::cos(a), 7 + r * std::sin(a));
                k == 0 ? star.moveTo(q) : star.lineTo(q);
            }
            star.closeSubpath();
            p.drawPath(star);
        }
        break;
    }
    case Cmd::StockShow: {
        const Iso i{16, 10, 4.0};
        wireBox(p, i, 0, 0, 0, 3.4, 3.4, 1.8, QPen(QColor(200, 80, 20), 1.1, Qt::DashLine));
        p.setPen(QPen(kInk, 1.2));
        p.setBrush(Qt::white);
        QPainterPath eye;
        eye.moveTo(4, 9);
        eye.quadTo(12, 1, 20, 9);
        eye.quadTo(12, 17, 4, 9);
        p.drawPath(eye);
        p.setBrush(kBlue);
        p.drawEllipse(QPointF(12, 9), 3, 3);
        break;
    }
    case Cmd::StockDb: {
        for (int k = 2; k >= 0; --k) {
            const Iso i{16, 14 + k * 5.0, 4.0};
            cyl(p, i, 1.6, 1.6, 0, 0.9, 1.9, k == 0 ? kGold : kSteel);
        }
        break;
    }
    case Cmd::Fixture: {
        // Mengene: taban, sabit ve hareketli çene, mil
        const Iso i{14, 11, 3.6};
        box(p, i, 0, 0, 0, 5, 2.4, 0.8, QColor(70, 90, 120));
        box(p, i, 0, 0, 0.8, 1.0, 2.4, 2.6, QColor(90, 110, 140));
        box(p, i, 1.0, 0.5, 0.8, 3.0, 1.9, 1.8, kGold);
        box(p, i, 3.0, 0, 0.8, 4.0, 2.4, 2.6, QColor(90, 110, 140));
        p.setPen(QPen(kSteelD, 1.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(i.p(4.0, 1.2, 1.4), i.p(6.2, 1.2, 1.4));
        p.drawLine(i.p(6.2, 0.4, 1.4), i.p(6.2, 2.0, 1.4));
        break;
    }
    case Cmd::Machine: {
        // Dik işleme merkezi: gövde, kolon, iş mili, tabla
        p.setPen(QPen(kSteelD, 0.9));
        p.setBrush(QColor(225, 230, 238));
        p.drawRect(QRectF(4, 3, 24, 26));
        p.setBrush(QColor(60, 110, 180));
        p.drawRect(QRectF(4, 3, 24, 4));
        p.setBrush(QColor(180, 200, 225));
        p.drawRect(QRectF(7, 9, 14, 14));
        p.setBrush(kSteel);
        p.drawRect(QRectF(12, 9, 4, 6));
        endMill(p, 14, 15, 19, 2.2);
        p.setBrush(kSteelD);
        p.drawRect(QRectF(8, 20, 12, 2.5));
        p.setBrush(QColor(40, 50, 60));
        p.drawRect(QRectF(22, 9, 4, 7));
        p.setPen(QPen(QColor(90, 220, 120), 0.8));
        p.drawLine(QPointF(23, 11), QPointF(25, 11));
        p.drawLine(QPointF(23, 13), QPointF(25, 13));
        p.setPen(QPen(kSteelD, 0.9));
        p.setBrush(QColor(200, 205, 215));
        p.drawRect(QRectF(4, 25, 24, 4));
        break;
    }
    case Cmd::Material: {
        const Iso i{12, 12, 3.3};
        box(p, i, 0, 0, 0, 5.5, 2, 2, QColor(150, 160, 175));
        p.setPen(QPen(Qt::white, 0.8));
        p.drawLine(i.p(0.5, 0.3, 2), i.p(3.5, 0.3, 2));
        badge(p, QPointF(24, 24), 5.2, kSteelD, QStringLiteral("M"));
        break;
    }
    case Cmd::ToolLib: {
        // Takım tutucu (BT40 koni) + freze
        p.setPen(QPen(kSteelD, 0.8));
        p.setBrush(kSteel);
        p.drawPolygon(QPolygonF({QPointF(9, 2), QPointF(15, 2), QPointF(14, 9), QPointF(10, 9)}));
        p.setBrush(QColor(80, 90, 110));
        p.drawRect(QRectF(7, 9, 10, 3));
        p.setBrush(kSteel);
        p.drawPolygon(QPolygonF({QPointF(8.5, 12), QPointF(15.5, 12), QPointF(14, 18), QPointF(10, 18)}));
        endMill(p, 12, 18, 30, 3.4);
        // İkinci takım (matkap)
        p.setBrush(kSteel);
        p.drawPolygon(QPolygonF({QPointF(20, 6), QPointF(26, 6), QPointF(25, 12), QPointF(21, 12)}));
        p.setBrush(QColor(120, 130, 145));
        p.drawPolygon(QPolygonF({QPointF(21.5, 12), QPointF(24.5, 12), QPointF(24.5, 26), QPointF(23, 29), QPointF(21.5, 26)}));
        p.setPen(QPen(QColor(80, 90, 100), 0.6));
        for (double y = 14; y < 26; y += 2.5) p.drawLine(QPointF(21.5, y + 1.5), QPointF(24.5, y));
        break;
    }
    case Cmd::SetupPanel: {
        p.setPen(QPen(kSteelD, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(3, 4, 26, 24));
        p.setBrush(QColor(105, 110, 120));
        p.drawRect(QRectF(3, 4, 10, 24));
        p.setPen(QPen(Qt::white, 1));
        for (int k = 0; k < 4; ++k) p.drawLine(QPointF(5, 9 + k * 5), QPointF(11, 9 + k * 5));
        break;
    }
    case Cmd::Zero:
    case Cmd::Origin: {
        const Iso i{16, 12, 3.6};
        box(p, i, 0, 0, 0, 4, 3, 1.4, kGold);
        originMark(p, i.p(0, 3, 1.4), 3.0);
        break;
    }
    case Cmd::PickPoint: {
        p.setPen(QPen(kInk, 1.6));
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(16, 16), 12, 12);
        p.setPen(QPen(kInk, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(10, 22), QPointF(20, 12));
        p.setBrush(kRed);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(21, 11), 2.6, 2.6);
        break;
    }
    case Cmd::RotCenter: {
        p.setPen(QPen(kInk, 1.6));
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(16, 16), 12, 12);
        p.setPen(QPen(kInk, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(9.5, 9.5, 13, 13), 120 * 16, 300 * 16);
        arrow(p, QPointF(12, 10.3), QPointF(9.5, 12.8), kInk, 2.0, 3.2);
        p.setBrush(kRed);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(16, 16), 2.2, 2.2);
        break;
    }
    case Cmd::FindFeatures: {
        const Iso i{18, 12, 3.4};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.4, partBlue);
        hole(p, i, 1.0, 1.0, 1.4, 0.45);
        hole(p, i, 2.6, 2.6, 1.4, 0.45);
        // Dürbün gibi iki büyüteç
        magnifier(p, QPointF(9, 10), 6.2);
        break;
    }
    case Cmd::FeatHole: {
        const Iso i{16, 9, 4.4};
        box(p, i, 0, 0, 0, 3.4, 3.4, 1.5, kSteel);
        hole(p, i, 1.7, 1.7, 1.5, 0.95);
        p.setPen(QPen(kRed, 1.2, Qt::DashLine));
        p.drawLine(i.p(1.7, 1.7, 2.6), i.p(1.7, 1.7, -0.2));
        break;
    }
    case Cmd::FeatMill: {
        const Iso i{16, 9, 4.4};
        box(p, i, 0, 0, 0, 3.4, 3.4, 1.5, kSteel);
        p.setPen(QPen(QColor(150, 30, 20), 0.8));
        p.setBrush(kRed);
        p.drawPolygon(quad(i, {{{0.6, 0.6, 1.5}, {2.8, 0.6, 1.5}, {2.8, 2.8, 1.5}, {0.6, 2.8, 1.5}}}));
        p.setBrush(kRed.darker(140));
        p.drawPolygon(quad(i, {{{0.6, 0.6, 1.5}, {2.8, 0.6, 1.5}, {2.8, 0.6, 0.8}, {0.6, 0.6, 0.8}}}));
        break;
    }
    case Cmd::FeatWire: {
        const Iso i{16, 10, 4.2};
        p.setPen(QPen(kOrange, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(QColor(232, 131, 42, 70));
        p.drawPolygon(quad(i, {{{0, 0, 1}, {3.6, 0, 1}, {3.6, 2.4, 1}, {0, 2.4, 1}}}));
        p.setPen(QPen(kRed, 1.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(i.p(0, 2.4, 1), i.p(0, 2.4, 0));
        p.drawLine(i.p(3.6, 2.4, 1), i.p(3.6, 2.4, 0));
        p.drawLine(i.p(0, 2.4, 0), i.p(3.6, 2.4, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(kGold);
        for (auto q : {i.p(0, 0, 1), i.p(3.6, 0, 1), i.p(3.6, 2.4, 1), i.p(0, 2.4, 1)}) p.drawEllipse(q, 1.6, 1.6);
        break;
    }
    case Cmd::FeatFlat: {
        const Iso i{16, 10, 4.0};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.0, kSteel);
        p.setPen(QPen(QColor(30, 90, 30), 0.8));
        p.setBrush(QColor(110, 200, 110));
        p.drawPolygon(quad(i, {{{0, 0, 1.0}, {3.6, 0, 1.0}, {3.6, 3.6, 1.0}, {0, 3.6, 1.0}}}));
        cyl(p, i, 1.8, 1.8, 1.0, 1.3, 2.3, QColor(110, 200, 110, 0));
        break;
    }
    case Cmd::FeatOpen: {
        const Iso i{16, 9, 4.2};
        box(p, i, 0, 0, 0, 3.6, 3.6, 0.8, kSteel);
        box(p, i, 0, 0, 0.8, 3.6, 1.6, 1.8, kSteel);
        p.setPen(QPen(QColor(150, 30, 20), 0.8));
        p.setBrush(QColor(240, 120, 120));
        p.drawPolygon(quad(i, {{{0, 1.6, 0.8}, {3.6, 1.6, 0.8}, {3.6, 3.6, 0.8}, {0, 3.6, 0.8}}}));
        break;
    }
    case Cmd::FeatMixed: {
        const Iso i{16, 9, 4.2};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.4, kSteel);
        p.setBrush(QColor(240, 130, 130));
        p.drawPolygon(quad(i, {{{0.4, 0.4, 1.4}, {2.0, 0.4, 1.4}, {2.0, 2.0, 1.4}, {0.4, 2.0, 1.4}}}));
        hole(p, i, 2.8, 2.8, 1.4, 0.45);
        break;
    }
    case Cmd::FeatSurface: {
        p.setPen(QPen(kInk, 1));
        QLinearGradient g(4, 8, 28, 26);
        g.setColorAt(0, QColor(150, 170, 200));
        g.setColorAt(1, QColor(50, 70, 100));
        p.setBrush(g);
        QPainterPath s;
        s.moveTo(3, 18);
        s.cubicTo(10, 8, 18, 24, 29, 12);
        s.lineTo(29, 22);
        s.cubicTo(18, 32, 10, 18, 3, 27);
        s.closeSubpath();
        p.drawPath(s);
        break;
    }
    case Cmd::FeatSpiral: {
        p.setPen(QPen(kOrange, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        QPainterPath s;
        for (int k = 0; k <= 120; ++k) {
            const double t = k / 120.0, a = t * 6 * M_PI;
            const QPointF q(16 + 9 * std::cos(a), 4 + 24 * t + 3 * std::sin(a));
            k == 0 ? s.moveTo(q) : s.lineTo(q);
        }
        p.drawPath(s);
        break;
    }
    case Cmd::FeatTurn: {
        const Iso i{8, 14, 3.5};
        Q_UNUSED(i)
        p.setPen(QPen(kSteelD, 0.9));
        QLinearGradient g(0, 8, 0, 24);
        g.setColorAt(0, kSteel.lighter(120));
        g.setColorAt(0.5, kSteel);
        g.setColorAt(1, kSteelD);
        p.setBrush(g);
        p.drawRect(QRectF(4, 10, 10, 12));
        p.drawRect(QRectF(14, 13, 12, 6));
        p.setBrush(kSteel.darker(110));
        p.drawEllipse(QRectF(24, 13, 4, 6));
        break;
    }
    case Cmd::FeatGroupHoles: {
        const Iso i{16, 9, 4.2};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.2, kSteel);
        for (double x : {0.9, 2.7})
            for (double y : {0.9, 2.7}) hole(p, i, x, y, 1.2, 0.38);
        p.setPen(QPen(kGreen, 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(quad(i, {{{0.3, 0.3, 1.2}, {3.3, 0.3, 1.2}, {3.3, 3.3, 1.2}, {0.3, 3.3, 1.2}}}));
        break;
    }
    case Cmd::Refresh:
    case Cmd::Recompute: {
        p.setPen(QPen(kGreen, 2.6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(6, 6, 20, 20), 30 * 16, 150 * 16);
        p.drawArc(QRectF(6, 6, 20, 20), 210 * 16, 150 * 16);
        arrow(p, QPointF(22, 7), QPointF(25, 11.5), kGreen, 2.4, 4.5);
        arrow(p, QPointF(10, 25), QPointF(7, 20.5), kGreen, 2.4, 4.5);
        if (c == Cmd::Recompute) {
            p.setPen(QPen(kInk, 0.8));
            p.setBrush(kGold);
            p.drawEllipse(QPointF(16, 16), 4.2, 4.2);
        }
        break;
    }
    case Cmd::SelectAll: {
        p.setPen(QPen(kBlue, 1.2, Qt::DashLine));
        p.setBrush(QColor(96, 150, 214, 60));
        p.drawRect(QRectF(4, 4, 24, 24));
        p.setPen(QPen(kGreen, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF({QPointF(9, 16), QPointF(14, 21), QPointF(23, 10)}));
        break;
    }
    case Cmd::ClearSel: {
        p.setPen(QPen(kBlue, 1.2, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(4, 4, 24, 24));
        p.setPen(QPen(kRed, 2.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(10, 10), QPointF(22, 22));
        p.drawLine(QPointF(22, 10), QPointF(10, 22));
        break;
    }
    case Cmd::ExpandAll:
    case Cmd::CollapseAll: {
        p.setPen(QPen(kSteelD, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(4, 4, 10, 10));
        p.setPen(QPen(kInk, 1.6));
        p.drawLine(QPointF(6.5, 9), QPointF(11.5, 9));
        if (c == Cmd::ExpandAll) p.drawLine(QPointF(9, 6.5), QPointF(9, 11.5));
        p.setPen(QPen(kSteelD, 1, Qt::DotLine));
        p.drawLine(QPointF(9, 14), QPointF(9, 25));
        p.drawLine(QPointF(9, 18), QPointF(15, 18));
        p.drawLine(QPointF(9, 25), QPointF(15, 25));
        p.setPen(Qt::NoPen);
        p.setBrush(kBlueL);
        p.drawRect(QRectF(16, 15.5, 12, 5));
        p.drawRect(QRectF(16, 22.5, 12, 5));
        break;
    }
    case Cmd::Simulate:
    case Cmd::SimUpTo: {
        const Iso i{14, 12, 3.4};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.4, kSteel);
        endMill(p, 13, 2, 13, 3.2);
        p.setPen(QPen(QColor(20, 100, 30), 0.8));
        p.setBrush(QColor(70, 190, 80));
        p.drawPolygon(QPolygonF({QPointF(19, 17), QPointF(30, 23.5), QPointF(19, 30)}));
        if (c == Cmd::SimUpTo) {
            p.setBrush(QColor(20, 100, 30));
            p.drawRect(QRectF(15.5, 17, 2.4, 13));
        }
        break;
    }
    case Cmd::ShowModel:
    case Cmd::Part: {
        const Iso i{16, 10, 4.0};
        box(p, i, 0, 0, 0, 3.6, 3.6, 0.9, partBlue);
        box(p, i, 0.6, 0.6, 0.9, 2.4, 2.4, 2.0, partBlue);
        hole(p, i, 3.0, 3.0, 0.9, 0.35);
        break;
    }
    case Cmd::ProgramTime: {
        p.setPen(QPen(kInk, 1.4));
        p.setBrush(Qt::white);
        p.drawEllipse(QPointF(16, 17), 11, 11);
        p.setBrush(kSteelD);
        p.drawRect(QRectF(14, 3, 4, 3));
        p.setPen(QPen(kRed, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(16, 17), QPointF(16, 9));
        p.setPen(QPen(kInk, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(16, 17), QPointF(21, 20));
        break;
    }
    case Cmd::ViewIso: viewCube(p, 0); break;
    case Cmd::ViewTop: viewCube(p, 1); break;
    case Cmd::ViewFront: viewCube(p, 2); break;
    case Cmd::ViewRight: viewCube(p, 3); break;
    case Cmd::Fit: {
        p.setPen(QPen(kBlue, 1.4));
        p.setBrush(QColor(96, 150, 214, 70));
        p.drawRect(QRectF(10, 10, 12, 12));
        for (auto d : {QPointF(-1, -1), QPointF(1, -1), QPointF(1, 1), QPointF(-1, 1)})
            arrow(p, QPointF(16, 16) + d * 7, QPointF(16, 16) + d * 13, kOrange, 1.8, 3.6);
        break;
    }
    case Cmd::Session: {
        const Iso i{14, 8, 3.6};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.6, kGold);
        p.setPen(QPen(kSteelD, 0.8));
        p.setBrush(QColor(120, 170, 230));
        p.drawRect(QRectF(17, 15, 12, 14));
        p.setPen(QPen(Qt::white, 1));
        for (int k = 0; k < 3; ++k) p.drawLine(QPointF(19, 19 + k * 3.5), QPointF(27, 19 + k * 3.5));
        break;
    }
    case Cmd::Setup: {
        const Iso i{14, 8, 3.6};
        box(p, i, 0, 0, 0, 3.6, 3.6, 1.6, partBlue);
        originMark(p, i.p(0, 3.6, 1.6), 2.6, false);
        p.setPen(QPen(kSteelD, 0.8));
        p.setBrush(QColor(120, 170, 230));
        p.drawRect(QRectF(19, 17, 10, 12));
        break;
    }
    case Cmd::Move: {
        const QPointF c0(16, 16);
        for (auto d : {QPointF(0, -1), QPointF(0, 1), QPointF(0.87, 0.5), QPointF(-0.87, -0.5), QPointF(0.87, -0.5), QPointF(-0.87, 0.5)})
            arrow(p, c0 + d * 3, c0 + d * 14, QColor(120, 135, 160), 2.6, 5);
        p.setPen(QPen(kSteelD, 0.8));
        p.setBrush(kSteel);
        p.drawEllipse(c0, 3.4, 3.4);
        break;
    }
    case Cmd::Rotate: {
        p.setPen(QPen(QColor(120, 135, 160), 2.6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(3, 3, 26, 26), 30 * 16, 120 * 16);
        p.drawArc(QRectF(3, 3, 26, 26), 210 * 16, 120 * 16);
        arrow(p, QPointF(8, 6.5), QPointF(4.5, 11), QColor(120, 135, 160), 2.6, 5);
        arrow(p, QPointF(24, 25.5), QPointF(27.5, 21), QColor(120, 135, 160), 2.6, 5);
        p.setPen(QPen(kSteelD, 0.8));
        p.setBrush(kSteel);
        p.drawEllipse(QPointF(16, 16), 4.5, 4.5);
        break;
    }
    }
}

QPixmap render(int size, const std::function<void(QPainter &)> &fn) {
    const int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.fill(Qt::transparent);
    {
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.scale(size * dpr / 32.0, size * dpr / 32.0);
        fn(p);
    }
    pm.setDevicePixelRatio(dpr);
    return pm;
}
}  // namespace

QIcon cmdIcon(Cmd c) {
    QIcon icon;
    for (int s : {16, 24, 32, 48}) icon.addPixmap(render(s, [c](QPainter &p) { drawCmd(p, c); }));
    return icon;
}

QIcon originRadioIcon() {
    QIcon icon;
    for (int s : {16, 20, 24}) {
        icon.addPixmap(render(s, [](QPainter &p) {
                           p.setPen(QPen(QColor(110, 120, 135), 2));
                           p.setBrush(Qt::white);
                           p.drawEllipse(QPointF(16, 16), 11, 11);
                       }),
                       QIcon::Normal, QIcon::Off);
        icon.addPixmap(render(s, [](QPainter &p) { originMark(p, QPointF(13, 19), 7.5); }), QIcon::Normal, QIcon::On);
    }
    return icon;
}
