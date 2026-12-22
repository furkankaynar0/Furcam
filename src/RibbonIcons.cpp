#include "RibbonIcons.h"
#include "Art.h"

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

// FurCam simge takımı: tek renkli çizgiler (resources/ikon), temanın yazı rengine boyanır
QIcon cmdIcon(Cmd c) {
    switch (c) {
    case Cmd::Open: return art::line(QStringLiteral("folder-open"));
    case Cmd::ImportDxf: return art::line(QStringLiteral("file-up"));
    case Cmd::TestPart: return art::line(QStringLiteral("box"));
    case Cmd::SaveStl: return art::line(QStringLiteral("save"));
    case Cmd::SaveGcode: return art::line(QStringLiteral("file-code"));
    case Cmd::Exit: return art::line(QStringLiteral("log-out"));
    case Cmd::About: return art::line(QStringLiteral("info"));
    case Cmd::StockSetup: return art::line(QStringLiteral("package"));
    case Cmd::StockShow: return art::line(QStringLiteral("package-open"));
    case Cmd::StockDb: return art::line(QStringLiteral("database"));
    case Cmd::Fixture: return art::line(QStringLiteral("grip"));
    case Cmd::Machine: return art::line(QStringLiteral("factory"));
    case Cmd::Material: return art::line(QStringLiteral("layers"));
    case Cmd::ToolLib: return art::line(QStringLiteral("drill"));
    case Cmd::SetupPanel: return art::line(QStringLiteral("sliders-horizontal"));
    case Cmd::Zero: return art::line(QStringLiteral("crosshair"));
    case Cmd::PickPoint: return art::line(QStringLiteral("mouse-pointer-click"));
    case Cmd::RotCenter: return art::line(QStringLiteral("rotate-3d"));
    case Cmd::Help: return art::line(QStringLiteral("keyboard"));
    case Cmd::FindFeatures: return art::line(QStringLiteral("scan-search"));
    case Cmd::FeatHole: return art::line(QStringLiteral("circle-dot"));
    case Cmd::FeatMill: return art::line(QStringLiteral("square-dashed-bottom"));
    case Cmd::FeatWire: return art::line(QStringLiteral("spline"));
    case Cmd::FeatFlat: return art::line(QStringLiteral("square"));
    case Cmd::FeatOpen: return art::line(QStringLiteral("panel-top-open"));
    case Cmd::FeatMixed: return art::line(QStringLiteral("shapes"));
    case Cmd::FeatSurface: return art::line(QStringLiteral("waves"));
    case Cmd::FeatSpiral: return art::line(QStringLiteral("loader-circle"));
    case Cmd::FeatTurn: return art::line(QStringLiteral("cylinder"));
    case Cmd::FeatGroupHoles: return art::line(QStringLiteral("wand-sparkles"));
    case Cmd::Refresh: return art::line(QStringLiteral("refresh-cw"));
    case Cmd::SelectAll: return art::line(QStringLiteral("list-checks"));
    case Cmd::ClearSel: return art::line(QStringLiteral("eraser"));
    case Cmd::ExpandAll: return art::line(QStringLiteral("chevrons-up-down"));
    case Cmd::CollapseAll: return art::line(QStringLiteral("chevrons-down-up"));
    case Cmd::Recompute: return art::line(QStringLiteral("calculator"));
    case Cmd::Simulate: return art::line(QStringLiteral("circle-play"));
    case Cmd::SimUpTo: return art::line(QStringLiteral("step-forward"));
    case Cmd::ShowModel: return art::line(QStringLiteral("eye"));
    case Cmd::ProgramTime: return art::line(QStringLiteral("clock"));
    case Cmd::ViewIso: return art::line(QStringLiteral("box"));
    case Cmd::ViewTop: return art::line(QStringLiteral("panel-top"));
    case Cmd::ViewFront: return art::line(QStringLiteral("panel-left"));
    case Cmd::ViewRight: return art::line(QStringLiteral("panel-right"));
    case Cmd::Fit: return art::line(QStringLiteral("maximize"));
    case Cmd::Session: return art::line(QStringLiteral("file-plus"));
    case Cmd::Setup: return art::line(QStringLiteral("workflow"));
    case Cmd::Part: return art::line(QStringLiteral("cuboid"));
    case Cmd::Stock: return art::line(QStringLiteral("package"));
    case Cmd::Origin: return art::line(QStringLiteral("map-pin"));
    case Cmd::Move: return art::line(QStringLiteral("move-3d"));
    case Cmd::Rotate: return art::line(QStringLiteral("rotate-cw"));
    }
    return {};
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
