#include "Pictograms.h"
#include "Theme.h"
#include "Art.h"

#include <QBrush>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>

#include <cmath>

namespace {
const QColor kBlue(31, 95, 168), kOrange(232, 131, 42), kBg(234, 241, 251), kEdge(138, 160, 190), kGreen(70, 160, 70), kRed(210, 50, 50);

// Eşolçülü (izometrik) izdüşüm: x sağ-aşağı, y sol-aşağı, z yukarı
struct Iso {
    double ox, oy, s;
    QPointF p(double x, double y, double z) const { return {ox + (x - y) * 0.866 * s, oy + (x + y) * 0.5 * s - z * s}; }
};

QPolygonF poly(const Iso &i, std::initializer_list<std::array<double, 3>> pts) {
    QPolygonF pg;
    for (const auto &q : pts) pg << i.p(q[0], q[1], q[2]);
    return pg;
}

// Düz renkli blok: üst, sol, sağ yüz
void drawBox(QPainter &p, const Iso &i, double x0, double y0, double z0, double x1, double y1, double z1, QColor top, QColor left, QColor right, bool wire = false) {
    if (wire) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(currentTheme().ribbon.dim, 1));
    } else {
        p.setPen(QPen(top.darker(160), 1));
    }
    if (!wire) p.setBrush(left);
    p.drawPolygon(poly(i, {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}}));
    if (!wire) p.setBrush(right);
    p.drawPolygon(poly(i, {{x1, y0, z1}, {x1, y1, z1}, {x1, y1, z0}, {x1, y0, z0}}));
    if (!wire) p.setBrush(top);
    p.drawPolygon(poly(i, {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}));
}

void ellipseOnTop(QPainter &p, const Iso &i, double cx, double cy, double z, double r, QBrush b, QPen pen = QPen(QColor(30, 50, 80), 1)) {
    QPainterPath path;
    for (int k = 0; k <= 48; ++k) {
        const double a = 2 * M_PI * k / 48;
        const QPointF q = i.p(cx + r * std::cos(a), cy + r * std::sin(a), z);
        if (k == 0) path.moveTo(q);
        else path.lineTo(q);
    }
    p.setBrush(b);
    p.setPen(pen);
    p.drawPath(path);
}

void cylinder(QPainter &p, const Iso &i, double cx, double cy, double z0, double z1, double r, QColor c) {
    // gövde: iki yan çizgi + üst/alt elips
    QPainterPath body;
    const QPointF l0 = i.p(cx - r, cy + r, z0), l1 = i.p(cx - r, cy + r, z1), r0 = i.p(cx + r, cy - r, z0), r1 = i.p(cx + r, cy - r, z1);
    Q_UNUSED(l0) Q_UNUSED(l1) Q_UNUSED(r0) Q_UNUSED(r1)
    ellipseOnTop(p, i, cx, cy, z0, r, c.darker(130), QPen(c.darker(170), 1));
    p.setPen(QPen(c.darker(170), 1));
    p.drawLine(i.p(cx - r * 0.7071, cy + r * 0.7071, z0), i.p(cx - r * 0.7071, cy + r * 0.7071, z1));
    p.drawLine(i.p(cx + r * 0.7071, cy - r * 0.7071, z0), i.p(cx + r * 0.7071, cy - r * 0.7071, z1));
    ellipseOnTop(p, i, cx, cy, z1, r, c, QPen(c.darker(170), 1));
}

QPixmap blank(int w, int h) {
    return art::canvas(w, h, Qt::transparent);
}

void setup(QPainter &p) {
    p.setRenderHint(QPainter::Antialiasing, true);
}

void arrowHead(QPainter &p, QPointF tip, double ang, double len, QColor c) {
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    QPolygonF h;
    h << tip << tip - QPointF(std::cos(ang - 0.45) * len, std::sin(ang - 0.45) * len) << tip - QPointF(std::cos(ang + 0.45) * len, std::sin(ang + 0.45) * len);
    p.drawPolygon(h);
}
}  // namespace

QPixmap featurePart(int w, int h) {
    QPixmap pm = blank(w, h);
    QPainter p(&pm);
    setup(p);
    const double s = std::min(w, h) / 6.0;
    const Iso i{w * 0.50, h * 0.25, s};
    const QColor top(221, 228, 233), left(176, 187, 196), right(150, 162, 172);
    drawBox(p, i, 0, 0, 0, 3.4, 2.6, 1.0, top, left, right);
    // cep (koyu)
    p.setPen(QPen(QColor(82, 100, 114), 1));
    p.setBrush(QColor(70, 84, 96));
    p.drawPolygon(poly(i, {{0.5, 0.5, 1.0}, {1.8, 0.5, 1.0}, {1.8, 1.5, 1.0}, {0.5, 1.5, 1.0}}));
    // ada
    drawBox(p, i, 2.2, 0.4, 1.0, 3.0, 1.0, 1.3, top.lighter(110), left, right);
    // delikler
    ellipseOnTop(p, i, 2.5, 1.9, 1.0, 0.35, QColor(70, 84, 96));
    ellipseOnTop(p, i, 1.1, 2.1, 1.0, 0.22, QColor(70, 84, 96));
    return pm;
}

QPixmap featureFound(FeatureView v, int w, int h) {
    QPixmap pm = blank(w, h);
    QPainter p(&pm);
    setup(p);
    const double s = std::min(w, h) / 6.0;
    const Iso i{w * 0.50, h * 0.25, s};
    drawBox(p, i, 0, 0, 0, 3.4, 2.6, 1.0, Qt::NoBrush, Qt::NoBrush, Qt::NoBrush, true);
    const bool all = v == FeatureView::AllPart;
    if (all || v == FeatureView::Pocket || v == FeatureView::OpenPocket) {
        const QColor g = currentTheme().ribbon.accentBright;
        p.setPen(QPen(g.darker(170), 1));
        p.setBrush(g);
        p.drawPolygon(poly(i, {{0.5, 0.5, 1.0}, {1.8, 0.5, 1.0}, {1.8, 1.5, 1.0}, {0.5, 1.5, 1.0}}));
        p.setBrush(g.darker(120));
        p.drawPolygon(poly(i, {{0.5, 1.5, 1.0}, {1.8, 1.5, 1.0}, {1.8, 1.5, 0.4}, {0.5, 1.5, 0.4}}));
        p.drawPolygon(poly(i, {{1.8, 0.5, 1.0}, {1.8, 1.5, 1.0}, {1.8, 1.5, 0.4}, {1.8, 0.5, 0.4}}));
    }
    if (all || v == FeatureView::Island) {
        drawBox(p, i, 2.2, 0.4, 1.0, 3.0, 1.0, 1.3, QColor(242, 193, 92), QColor(200, 130, 30), QColor(170, 110, 20));
    }
    if (all || v == FeatureView::Flat) {
        p.setPen(QPen(currentTheme().ribbon.accent, 1.5, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(poly(i, {{0, 0, 0}, {3.4, 0, 0}, {3.4, 2.6, 0}, {0, 2.6, 0}}));
    }
    if (all || v == FeatureView::Holes) {
        cylinder(p, i, 2.5, 1.9, 0.0, 1.0, 0.35, QColor(88, 108, 124));
        cylinder(p, i, 1.1, 2.1, 0.0, 1.0, 0.22, QColor(88, 108, 124));
    }
    if (v == FeatureView::Wall) {
        p.setPen(QPen(currentTheme().ribbon.accentBright, 2));
        p.drawLine(i.p(0, 2.6, 1.0), i.p(3.4, 2.6, 1.0));
        p.drawLine(i.p(3.4, 0, 1.0), i.p(3.4, 2.6, 1.0));
    }
    return pm;
}

QPixmap pictoArrow(int w, int h) {
    QPixmap pm = blank(w, h);
    QPainter p(&pm);
    setup(p);
    p.setPen(Qt::NoPen);
    p.setBrush(currentTheme().ribbon.accentBright);
    const double cy = h / 2.0, th = h * 0.14, hw = h * 0.34;
    QPolygonF a;
    a << QPointF(0, cy - th) << QPointF(w * 0.62, cy - th) << QPointF(w * 0.62, cy - hw) << QPointF(w, cy) << QPointF(w * 0.62, cy + hw) << QPointF(w * 0.62, cy + th) << QPointF(0, cy + th);
    p.drawPolygon(a);
    return pm;
}

QPixmap pictoZero(int w, int h) {
    QPixmap pm = blank(w, h);
    QPainter p(&pm);
    setup(p);
    const double s = std::min(w, h) / 6.5;
    const Iso i{w * 0.5, h * 0.3, s};
    drawBox(p, i, 0, 0, 0, 3.2, 2.4, 1.3, QColor(250, 205, 90), QColor(215, 165, 50), QColor(185, 140, 40));
    // G54 eksenleri (sol-ön-üst köşe)
    const QPointF o = i.p(0, 2.4, 1.3);
    p.setPen(QPen(kRed, 2));
    p.drawLine(o, i.p(1.6, 2.4, 1.3));
    p.setPen(QPen(kGreen, 2));
    p.drawLine(o, i.p(0, 0.8, 1.3));
    p.setPen(QPen(kBlue, 2));
    p.drawLine(o, i.p(0, 2.4, 2.6));
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    p.drawEllipse(o, 4, 4);
    return pm;
}

QPixmap pictoMove(int w, int h) {
    QPixmap pm = blank(w, h);
    QPainter p(&pm);
    setup(p);
    const double cx = w / 2.0, cy = h / 2.0, r = std::min(w, h) * 0.42;
    drawBox(p, Iso{cx, cy - r * 0.35, r * 0.35}, -0.9, -0.9, -0.3, 0.9, 0.9, 0.5, QColor(190, 200, 215), QColor(150, 160, 180), QColor(120, 130, 150));
    const double ang[3] = {-0.5236, 2.618, -M_PI / 2};  // X sağ-yukarı çapraz, Y sol-yukarı çapraz, Z yukarı
    const QColor col[3] = {kRed, kGreen, kBlue};
    for (int k = 0; k < 3; ++k)
        for (int sg : {1, -1}) {
            const double a = ang[k] + (sg < 0 ? M_PI : 0);
            const QPointF tip(cx + std::cos(a) * r, cy + std::sin(a) * r);
            p.setPen(QPen(col[k], 2));
            p.drawLine(QPointF(cx, cy), tip);
            arrowHead(p, tip, a, 7, col[k]);
        }
    return pm;
}

QPixmap pictoRotate(int w, int h) {
    QPixmap pm = blank(w, h);
    QPainter p(&pm);
    setup(p);
    const double cx = w / 2.0, cy = h / 2.0, r = std::min(w, h) * 0.38;
    drawBox(p, Iso{cx, cy - r * 0.3, r * 0.3}, -0.9, -0.9, -0.3, 0.9, 0.9, 0.5, QColor(190, 200, 215), QColor(150, 160, 180), QColor(120, 130, 150));
    p.setBrush(Qt::NoBrush);
    for (int k = 0; k < 2; ++k) {
        const double a0 = k ? 200 : 20;
        p.setPen(QPen(kBlue, 2.5));
        p.drawArc(QRectF(cx - r, cy - r * 0.8, 2 * r, 1.6 * r), int(a0 * 16), 130 * 16);
        const double ae = (a0 + 130) * M_PI / 180;
        const QPointF tip(cx + r * std::cos(ae), cy - 0.8 * r * std::sin(ae));
        arrowHead(p, tip, -ae - M_PI / 2 + (k ? 0 : 0), 8, kBlue);
    }
    return pm;
}

namespace {
// 3B strateji resmi (resources/resim)
QString pictureName(Pic k) {
    switch (k) {
    case Pic::Facing: return QStringLiteral("yuzey");
    case Pic::Contour: return QStringLiteral("kontur");
    case Pic::Pocket: return QStringLiteral("cep");
    case Pic::Drill: return QStringLiteral("delik");
    case Pic::GunDrill: return QStringLiteral("derin");
    case Pic::Thread: return QStringLiteral("dis");
    case Pic::ZRough: return QStringLiteral("kaba");
    case Pic::Adaptive: return QStringLiteral("kaba");
    case Pic::PlungeRough: return QStringLiteral("curut");
    case Pic::RestRough: return QStringLiteral("artik");
    case Pic::ZConst: return QStringLiteral("zsev");
    case Pic::Floor: return QStringLiteral("taban");
    case Pic::Parallel: return QStringLiteral("paralel");
    case Pic::Scallop: return QStringLiteral("sabit");
    case Pic::Corner: return QStringLiteral("kose");
    case Pic::Spring: return QStringLiteral("sonpaso");
    case Pic::Chamfer: return QStringLiteral("pah");
    case Pic::Slot: return QStringLiteral("kanal");
    case Pic::Engrave: return QStringLiteral("gravur");
    case Pic::Text: return QStringLiteral("yazi");
    case Pic::ProjCurve: return QStringLiteral("yansit");
    case Pic::ProjBoundary: return QStringLiteral("yansit");
    case Pic::ProjFlow: return QStringLiteral("yansit");
    case Pic::ProjCircular: return QStringLiteral("yansit");
    case Pic::IsoLines: return QStringLiteral("form");
    case Pic::RotRough: return QStringLiteral("dkaba");
    case Pic::RotFinish: return QStringLiteral("dbitir");
    case Pic::Undercut: return QStringLiteral("tersaci");
    case Pic::RotIndex: return QStringLiteral("cokyuz");
    case Pic::RotWrap: return QStringLiteral("sar");
    case Pic::RotPocket: return QStringLiteral("dcep");
    case Pic::Trochoidal: return QStringLiteral("troko");
    default: return {};
    }
}
}  // namespace

QIcon strategyIcon(Pic kind, int size) {
    if (const QIcon pic = art::picture(pictureName(kind)); !pic.isNull()) return pic;
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    setup(p);
    const double u = size / 32.0;
    auto P = [&](double x, double y) { return QPointF(x * u, y * u); };
    p.setPen(QPen(kEdge, 1));
    p.setBrush(kBg);
    p.drawRoundedRect(QRectF(0.5, 0.5, size - 1.0, size - 1.0), 5 * u, 5 * u);
    const QPen glyph(kBlue, 1.8 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    const QPen path(kOrange, 1.8 * u, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setBrush(Qt::NoBrush);
    auto line = [&](double x0, double y0, double x1, double y1, bool acc = false) {
        p.setPen(acc ? path : glyph);
        p.drawLine(P(x0, y0), P(x1, y1));
    };
    auto rect = [&](double x, double y, double w, double h, bool acc = false) {
        p.setPen(acc ? path : glyph);
        p.drawRect(QRectF(P(x, y), P(x + w, y + h)));
    };
    auto circ = [&](double x, double y, double r, bool acc = false) {
        p.setPen(acc ? path : glyph);
        p.drawEllipse(P(x, y), r * u, r * u);
    };
    auto pline = [&](std::initializer_list<QPointF> pts, bool acc = true) {
        QPolygonF pg;
        for (const auto &q : pts) pg << P(q.x(), q.y());
        p.setPen(acc ? path : glyph);
        p.drawPolyline(pg);
    };
    switch (kind) {
    case Pic::Trochoidal: break;  // 3B resmi var
    case Pic::Facing:
        rect(5, 8, 22, 16);
        pline({{7, 11}, {25, 11}, {25, 16}, {7, 16}, {7, 21}, {25, 21}});
        break;
    case Pic::Contour:
        rect(8, 8, 16, 16);
        rect(4, 4, 24, 24, true);
        break;
    case Pic::Pocket:
        rect(4, 4, 24, 24);
        rect(9, 9, 14, 14, true);
        rect(13, 13, 6, 6, true);
        break;
    case Pic::Drill:
        circ(16, 22, 6);
        line(16, 3, 16, 17, true);
        pline({{12, 13}, {16, 18}, {20, 13}});
        break;
    case Pic::GunDrill:
        line(16, 2, 16, 26, true);
        line(13, 2, 13, 24);
        line(19, 2, 19, 24);
        pline({{13, 24}, {16, 29}, {19, 24}});
        break;
    case Pic::Thread:
        circ(16, 16, 11);
        pline({{9, 12}, {23, 14}, {9, 17}, {23, 19}, {10, 22}, {22, 23}});
        break;
    case Pic::ZRough:
        pline({{3, 8}, {29, 8}}, false);
        pline({{3, 14}, {22, 14}}, true);
        pline({{3, 20}, {15, 20}}, true);
        pline({{3, 26}, {9, 26}}, true);
        break;
    case Pic::Adaptive:
        pline({{4, 20}, {9, 10}, {14, 22}, {19, 10}, {24, 22}, {28, 12}});
        rect(3, 5, 26, 22);
        break;
    case Pic::Undercut:
        pline({{3, 6}, {12, 6}, {12, 14}, {7, 14}, {7, 24}, {25, 24}, {25, 14}, {20, 14}, {20, 6}, {29, 6}}, false);
        rect(9, 16, 14, 6);
        line(16, 3, 16, 16, true);
        break;
    case Pic::PlungeRough:
        for (int k = 0; k < 4; ++k) {
            line(6 + k * 6.7, 4, 6 + k * 6.7, 20, true);
            pline({{3.5 + k * 6.7, 17}, {6 + k * 6.7, 21}, {8.5 + k * 6.7, 17}}, false);
        }
        line(3, 26, 29, 26);
        break;
    case Pic::RestRough:
        pline({{4, 5}, {4, 27}, {27, 27}}, false);
        pline({{6, 8}, {6, 25}, {24, 25}}, true);
        circ(10, 21, 3.2);
        break;
    case Pic::ZConst:
        pline({{4, 8}, {10, 8}, {13, 14}, {19, 14}, {22, 20}, {28, 20}}, false);
        pline({{4, 12}, {8, 12}, {11, 18}, {17, 18}, {20, 24}, {28, 24}}, true);
        break;
    case Pic::Floor:
        rect(4, 14, 24, 10);
        line(7, 19, 25, 19, true);
        line(7, 22, 25, 22, true);
        line(7, 16, 25, 16, true);
        break;
    case Pic::Parallel:
        pline({{3, 22}, {10, 22}, {16, 8}, {22, 22}, {29, 22}}, false);
        for (int k = 0; k < 4; ++k) line(5 + k * 7, 6, 5 + k * 7, 27, true);
        break;
    case Pic::Scallop:
        circ(16, 16, 12);
        circ(16, 16, 8, true);
        circ(16, 16, 4, true);
        break;
    case Pic::Corner:
        pline({{3, 6}, {16, 24}, {29, 6}}, false);
        circ(16, 22, 2.6, true);
        line(16, 24.6, 16, 28, true);
        break;
    case Pic::Spring:
        pline({{3, 18}, {9, 10}, {16, 22}, {23, 10}, {29, 18}}, false);
        pline({{3, 24}, {9, 16}, {16, 28}, {23, 16}, {29, 24}}, true);
        break;
    case Pic::Chamfer:
        pline({{4, 28}, {4, 12}, {12, 4}, {28, 4}}, false);
        line(4, 12, 12, 4, true);
        line(8, 16, 16, 8, true);
        break;
    case Pic::Slot:
        rect(3, 10, 26, 12);
        pline({{6, 16}, {9, 12}, {12, 20}, {15, 12}, {18, 20}, {21, 12}, {24, 18}, {26, 16}});
        break;
    case Pic::Engrave:
        pline({{4, 24}, {10, 8}, {16, 24}}, false);
        line(7, 18, 13, 18, false);
        pline({{19, 8}, {19, 24}, {28, 24}}, true);
        break;
    case Pic::Text: {
        QFont f;
        f.setBold(true);
        f.setPixelSize(int(20 * u));
        p.setFont(f);
        p.setPen(kBlue);
        p.drawText(QRectF(0, 0, size, size), Qt::AlignCenter, QStringLiteral("Aa"));
        break;
    }
    case Pic::ProjCurve:
        pline({{3, 24}, {11, 10}, {21, 10}, {29, 24}}, false);
        pline({{4, 16}, {10, 10}, {22, 10}, {28, 16}}, true);
        break;
    case Pic::ProjBoundary:
        pline({{3, 24}, {11, 10}, {21, 10}, {29, 24}}, false);
        rect(8, 12, 16, 8, true);
        break;
    case Pic::ProjFlow:
        pline({{3, 8}, {16, 4}, {29, 8}}, false);
        pline({{3, 26}, {16, 28}, {29, 26}}, false);
        for (int k = 1; k < 4; ++k) pline({{3.0, 8 + k * 4.5}, {16.0, 4.0 + k * 6}, {29.0, 8 + k * 4.5}}, true);
        break;
    case Pic::ProjCircular:
        circ(16, 16, 12);
        for (int k = 0; k < 8; ++k) line(16 + std::cos(k * M_PI / 4) * 3, 16 + std::sin(k * M_PI / 4) * 3, 16 + std::cos(k * M_PI / 4) * 11, 16 + std::sin(k * M_PI / 4) * 11, true);
        break;
    case Pic::IsoLines:
        pline({{3, 22}, {10, 22}, {16, 8}, {22, 22}, {29, 22}}, false);
        for (int k = 0; k < 4; ++k) pline({{4.0 + k * 7, 26.0}, {7.0 + k * 7, 4.0}}, true);
        break;
    case Pic::FiveAxis:
        circ(16, 16, 11);
        line(16, 3, 16, 29);
        line(3, 16, 29, 16);
        line(7, 7, 25, 25, true);
        break;
    case Pic::Additive:
        rect(6, 20, 20, 6);
        rect(8, 14, 16, 6);
        rect(11, 8, 10, 6, true);
        break;
    case Pic::RotRough:
    case Pic::RotFinish:
    case Pic::RotIndex:
    case Pic::RotPocket:
    case Pic::RotWrap: {
        // Yatay silindir (A ekseni X boyunca) + sağda dönüş oku
        auto ell = [&](double x, double y, double rx, double ry, bool acc = false) {
            p.setPen(acc ? path : glyph);
            p.drawEllipse(P(x, y), rx * u, ry * u);
        };
        ell(7, 16, 3, 8);
        line(7, 8, 25, 8);
        line(7, 24, 25, 24);
        p.setPen(glyph);
        p.drawArc(QRectF(P(22, 8), P(28, 24)), -90 * 16, 180 * 16);
        if (kind == Pic::RotRough) {
            pline({{9, 11}, {24, 11}});
            pline({{9, 14}, {24, 14}});
            pline({{9, 17}, {24, 17}});
        } else if (kind == Pic::RotFinish) {
            for (int k = 0; k < 4; ++k) pline({{9.0 + 4 * k, 24}, {13.0 + 4 * k, 8}});
        } else if (kind == Pic::RotIndex) {
            rect(12, 10, 8, 6, true);
            line(16, 2, 16, 9, true);
        } else if (kind == Pic::RotPocket) {
            ell(17, 16, 6, 5);
            ell(17, 16, 3.2, 2.4, true);
        } else {
            pline({{9, 18}, {12, 13}, {15, 18}, {18, 13}, {21, 18}, {24, 13}});
        }
        p.setPen(QPen(kOrange, 1.4 * u));
        p.drawArc(QRectF(P(1, 3), P(13, 29)), 100 * 16, 160 * 16);
        break;
    }
    }
    return QIcon(pm);
}
