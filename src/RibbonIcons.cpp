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

QPainterPath ellipseTop(const Iso &i, double cx, double cy, double z, double r) {
    QPainterPath path;
    for (int k = 0; k <= 40; ++k) {
        const double a = 2 * M_PI * k / 40;
        const QPointF q = i.p(cx + r * std::cos(a), cy + r * std::sin(a), z);
        k == 0 ? path.moveTo(q) : path.lineTo(q);
    }
    return path;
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
