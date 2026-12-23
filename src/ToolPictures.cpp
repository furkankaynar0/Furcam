#include "ToolPictures.h"
#include "Art.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

namespace {
constexpr double kPi = 3.14159265358979323846;
const QColor kGoldDark(150, 105, 10), kGold(236, 186, 40), kGoldLight(255, 236, 150);
const QColor kSteelDark(95, 105, 118), kSteel(178, 186, 196), kSteelLight(236, 240, 244);
const QColor kDim(40, 90, 170), kHi(215, 40, 40), kBg(255, 255, 255);

double rad(double deg) { return deg * kPi / 180.0; }

// Takımın gerçek oranlı tipik örneği (simgeler için)
Tool nominal(ToolType type) {
    Tool t;
    t.type = type;
    t.diameter = 10;
    t.shankDiameter = 10;
    t.fluteLength = 22;
    t.stickout = 48;
    t.cornerRadius = 0;
    t.smallDiameter = 0;
    t.pointAngle = 118;
    switch (type) {
    case ToolType::BallEndMill: t.cornerRadius = 5; break;
    case ToolType::BullNose: t.cornerRadius = 2; break;
    case ToolType::FaceMill: t.diameter = 20; t.shankDiameter = 10; t.fluteLength = 8; t.stickout = 40; break;
    case ToolType::Chamfer: t.pointAngle = 90; t.smallDiameter = 1; t.fluteLength = 6; break;
    case ToolType::Engraver: t.pointAngle = 60; t.smallDiameter = 0.4; t.fluteLength = 9; break;
    case ToolType::TaperMill: t.smallDiameter = 4; t.fluteLength = 30; break;
    case ToolType::Dovetail: t.diameter = 14; t.smallDiameter = 7; t.fluteLength = 6; break;
    case ToolType::TSlot: t.diameter = 16; t.smallDiameter = 6; t.fluteLength = 5; break;
    case ToolType::Lollipop: t.cornerRadius = 5; t.smallDiameter = 5; break;
    case ToolType::ThreadMill: t.smallDiameter = 6.5; t.fluteLength = 12; t.pitch = 1.5; break;
    case ToolType::Drill: t.fluteLength = 36; break;
    case ToolType::Tap: t.fluteLength = 20; t.pitch = 1.5; break;
    case ToolType::CenterDrill: t.smallDiameter = 4; t.fluteLength = 8; break;
    case ToolType::Countersink: t.pointAngle = 90; t.diameter = 14; t.fluteLength = 7; break;
    case ToolType::Reamer: t.fluteLength = 28; break;
    case ToolType::Boring: t.diameter = 14; t.shankDiameter = 10; t.fluteLength = 30; break;
    case ToolType::Probe: t.diameter = 4; t.shankDiameter = 16; t.fluteLength = 25; t.stickout = 48; break;
    case ToolType::Nozzle: t.diameter = 12; t.smallDiameter = 1.5; t.fluteLength = 10; break;
    default: break;
    }
    return t;
}

double smallR(const Tool &t, double frac) { return t.smallDiameter > 1e-6 ? t.smallDiameter / 2.0 : t.diameter / 2.0 * frac; }

// Yarım profil (r, z): uçtan (z=0) yukarı, sağ taraf. Son nokta sap üst ucu.
// cutTop: kesici bölümün bittiği z (renk ayrımı için)
std::vector<QPointF> halfProfile(const Tool &t, double *cutTop) {
    const double R = std::max(0.05, t.diameter / 2.0);
    const double Rs = std::max(0.05, t.shankDiameter / 2.0);
    const double F = std::max(0.1, t.fluteLength), L = std::max(F + 1, t.stickout);
    const double a = std::clamp(t.pointAngle, 5.0, 175.0);
    std::vector<QPointF> p;
    double top = F;  // kesici bölümün üstü
    auto toShank = [&](double rFrom, double z) {
        // Kesiciden sapa geçiş
        if (std::abs(Rs - rFrom) > 1e-6) p.emplace_back(Rs, z + std::min(std::abs(Rs - rFrom) * 1.2, 0.15 * (L - z)));
        p.emplace_back(Rs, L);
    };
    switch (t.type) {
    case ToolType::BallEndMill: {
        for (int k = 0; k <= 16; ++k) {
            const double f = rad(90.0 * k / 16.0);
            p.emplace_back(R * std::sin(f), R - R * std::cos(f));
        }
        p.emplace_back(R, F);
        toShank(R, F);
        break;
    }
    case ToolType::BullNose: {
        const double rc = std::clamp(t.cornerRadius, 0.0, R);
        p.emplace_back(0, 0);
        for (int k = 0; k <= 10; ++k) {
            const double f = rad(90.0 * k / 10.0);
            p.emplace_back(R - rc + rc * std::sin(f), rc - rc * std::cos(f));
        }
        p.emplace_back(R, F);
        toShank(R, F);
        break;
    }
    case ToolType::Drill:
    case ToolType::Countersink: {
        p.emplace_back(0, 0);
        p.emplace_back(R, R / std::tan(rad(a / 2.0)));
        p.emplace_back(R, std::max(F, R / std::tan(rad(a / 2.0)) + 0.1));
        toShank(R, p.back().y());
        break;
    }
    case ToolType::CenterDrill: {
        const double r0 = std::min(smallR(t, 0.4), R * 0.9);
        const double z1 = r0 / std::tan(rad(59));
        const double z2 = z1 + r0 * 2.0;
        const double z3 = z2 + (R - r0) / std::tan(rad(30));
        p = {{0, 0}, {r0, z1}, {r0, z2}, {R, z3}};
        top = z3;
        p.emplace_back(R, std::max(F, z3 + 0.1));
        toShank(R, p.back().y());
        break;
    }
    case ToolType::Chamfer:
    case ToolType::Engraver: {
        const double r0 = std::min(t.smallDiameter / 2.0, R * 0.95);
        const double zc = (R - r0) / std::tan(rad(a / 2.0));
        p = {{0, 0}, {r0, 0}, {R, zc}};
        p.emplace_back(R, std::max(F, zc + 0.1));
        top = zc;
        toShank(R, p.back().y());
        break;
    }
    case ToolType::TaperMill: {
        const double r0 = std::min(smallR(t, 0.4), R);
        p = {{0, 0}, {r0, 0}, {R, F}};
        toShank(R, F);
        break;
    }
    case ToolType::Nozzle: {
        const double r0 = std::min(smallR(t, 0.15), R);
        p = {{0, 0}, {r0, 0}, {r0, F * 0.15}, {R, F}};
        toShank(R, F);
        break;
    }
    case ToolType::Dovetail: {
        const double r0 = std::min(smallR(t, 0.5), R);
        p = {{0, 0}, {R, 0}, {r0, F}, {r0, F + R * 0.8}};
        toShank(r0, F + R * 0.8);
        break;
    }
    case ToolType::TSlot: {
        const double rn = std::min(smallR(t, 0.4), R);
        p = {{0, 0}, {R, 0}, {R, F}, {rn, F}, {rn, F + R * 1.6}};
        toShank(rn, F + R * 1.6);
        break;
    }
    case ToolType::Lollipop: {
        const double rn = std::min(smallR(t, 0.5), R * 0.95);
        double th = 0;
        for (int k = 0; k <= 24; ++k) {
            th = rad(180.0 * k / 24.0);
            if (th > kPi / 2 && R * std::sin(th) < rn) break;
            p.emplace_back(R * std::sin(th), R - R * std::cos(th));
        }
        const double zt = R + std::sqrt(std::max(0.0, R * R - rn * rn));
        p.emplace_back(rn, zt);
        p.emplace_back(rn, zt + R * 2.0);
        top = 2 * R;
        toShank(rn, zt + R * 2.0);
        break;
    }
    case ToolType::ThreadMill: {
        const double rn = std::min(smallR(t, 0.7), R);
        const double pitch = t.pitch > 0.05 ? t.pitch : F / 6.0;
        const int n = std::clamp(static_cast<int>(F / pitch), 2, 14);
        const double step = F / n, rr = R - std::min(R * 0.2, step * 0.6);
        p = {{0, 0}, {rr, 0}};
        for (int i = 0; i < n; ++i) {
            p.emplace_back(R, i * step + step * 0.5);
            p.emplace_back(rr, (i + 1) * step);
        }
        p.emplace_back(rn, F);
        p.emplace_back(rn, F + R * 1.2);
        toShank(rn, F + R * 1.2);
        break;
    }
    case ToolType::Tap: {
        p = {{0, 0}, {R * 0.7, 0}, {R, R * 0.9}, {R, F}};
        toShank(R, F);
        break;
    }
    case ToolType::Reamer: {
        p = {{0, 0}, {R * 0.85, 0}, {R, R * 0.15}, {R, F}};
        toShank(R, F);
        break;
    }
    case ToolType::Probe: {
        const double rs = R * 0.35;
        for (int k = 0; k <= 24; ++k) {
            const double th = rad(180.0 * k / 24.0);
            if (th > kPi / 2 && R * std::sin(th) < rs) break;
            p.emplace_back(R * std::sin(th), R - R * std::cos(th));
        }
        const double zs = R + std::sqrt(std::max(0.0, R * R - rs * rs));
        p.emplace_back(rs, zs);
        p.emplace_back(rs, F);
        top = 2 * R;
        p.emplace_back(Rs, F + 2);
        p.emplace_back(Rs, L);
        break;
    }
    default: {  // Parmak, kanal, alın frezesi (düz uç)
        p = {{0, 0}, {R, 0}, {R, F}};
        toShank(R, F);
        break;
    }
    }
    if (cutTop) *cutTop = top;
    return p;
}

QPainterPath silhouette(const Tool &t, double *cutTop) {
    QPainterPath path;
    if (t.type == ToolType::Boring) {
        // Bara: ortada sap, uçta bir yana taşan kesici uç
        const double R = t.diameter / 2.0, Rs = t.shankDiameter / 2.0, L = std::max(t.stickout, t.fluteLength + 1);
        const double rb = std::min(Rs, R * 0.55);
        QPolygonF pg;
        pg << QPointF(-Rs, L) << QPointF(-Rs, t.fluteLength) << QPointF(-rb, t.fluteLength - 1) << QPointF(-rb, 0) << QPointF(R * 0.4, 0)
           << QPointF(R, R * 0.1) << QPointF(R, R * 0.45) << QPointF(rb, R * 0.7) << QPointF(rb, t.fluteLength - 1) << QPointF(Rs, t.fluteLength)
           << QPointF(Rs, L);
        path.addPolygon(pg);
        path.closeSubpath();
        if (cutTop) *cutTop = R * 0.7;
        return path;
    }
    const auto hp = halfProfile(t, cutTop);
    QPolygonF pg;
    for (const auto &q : hp) pg << q;
    for (auto it = hp.rbegin(); it != hp.rend(); ++it) pg << QPointF(-it->x(), it->y());
    path.addPolygon(pg);
    path.closeSubpath();
    return path;
}

// z yukarı mm koordinatından ekran koordinatına
struct View {
    double s, ox, oy;  // ekran x = ox + x*s, ekran y = oy - z*s
    QPointF p(double x, double z) const { return {ox + x * s, oy - z * s}; }
    QTransform tr() const { return QTransform(s, 0, 0, -s, ox, oy); }
};

void paintTool(QPainter &pa, const Tool &t, const View &v, bool detail) {
    double cutTop = t.fluteLength;
    const QPainterPath sil = v.tr().map(silhouette(t, &cutTop));
    const QRectF bb = sil.boundingRect();
    const bool probe = t.type == ToolType::Probe, nozzle = t.type == ToolType::Nozzle;
    // Sap: çelik; kesici bölüm: altın (TiN). Prob: kırmızı bilye.
    QLinearGradient steel(bb.left(), 0, bb.right(), 0);
    steel.setColorAt(0, kSteelDark);
    steel.setColorAt(0.35, kSteelLight);
    steel.setColorAt(1, kSteel);
    pa.setPen(Qt::NoPen);
    pa.setBrush(steel);
    pa.drawPath(sil);
    QLinearGradient gold(bb.left(), 0, bb.right(), 0);
    gold.setColorAt(0, kGoldDark);
    gold.setColorAt(0.4, kGoldLight);
    gold.setColorAt(1, kGold);
    const double ycut = v.p(0, cutTop).y();
    QPainterPath cutRect;
    cutRect.addRect(QRectF(bb.left() - 2, ycut, bb.width() + 4, bb.bottom() - ycut + 2));
    const QPainterPath cut = sil.intersected(cutRect);
    if (probe) {
        QRadialGradient rg(v.p(-t.diameter * 0.15, t.diameter * 0.65), t.diameter * v.s * 0.6);
        rg.setColorAt(0, QColor(255, 170, 170));
        rg.setColorAt(1, QColor(190, 20, 20));
        pa.setBrush(rg);
    } else if (nozzle) {
        QLinearGradient cu(bb.left(), 0, bb.right(), 0);
        cu.setColorAt(0, QColor(150, 80, 40));
        cu.setColorAt(0.4, QColor(240, 170, 120));
        cu.setColorAt(1, QColor(190, 110, 60));
        pa.setBrush(cu);
    } else {
        pa.setBrush(gold);
    }
    pa.drawPath(cut);
    // Helis kanal çizgileri
    if (!probe && !nozzle) {
        pa.save();
        pa.setClipPath(cut);
        QPen fl(QColor(120, 80, 0, 170), std::max(1.0, bb.width() / 14.0));
        pa.setPen(fl);
        const double pitch = std::max(3.0, bb.width() * 0.7);
        for (double y = ycut - bb.width(); y < bb.bottom() + bb.width(); y += pitch)
            pa.drawLine(QPointF(bb.left(), y + bb.width() * 0.45), QPointF(bb.right(), y));
        pa.restore();
    }
    pa.setBrush(Qt::NoBrush);
    pa.setPen(QPen(QColor(60, 50, 20), detail ? 1.2 : 1.0));
    pa.drawPath(sil);
}

void arrowHead(QPainter &p, QPointF tip, QPointF from, double len, const QColor &c) {
    const double ang = std::atan2(tip.y() - from.y(), tip.x() - from.x());
    QPolygonF h;
    h << tip << QPointF(tip.x() - len * std::cos(ang - 0.4), tip.y() - len * std::sin(ang - 0.4))
      << QPointF(tip.x() - len * std::cos(ang + 0.4), tip.y() - len * std::sin(ang + 0.4));
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawPolygon(h);
    p.restore();
}

void dimLine(QPainter &p, QPointF a, QPointF b, const QString &label, bool hi, QPointF labelAt) {
    const QColor c = hi ? kHi : kDim;
    p.setPen(QPen(c, hi ? 2.0 : 1.2));
    p.drawLine(a, b);
    arrowHead(p, a, b, 7, c);
    arrowHead(p, b, a, 7, c);
    QFont f = p.font();
    f.setBold(hi);
    f.setPointSizeF(hi ? 10.5 : 9);
    p.setFont(f);
    p.setPen(c);
    p.drawText(QRectF(labelAt.x() - 40, labelAt.y() - 10, 80, 20), Qt::AlignCenter, label);
}

void extLine(QPainter &p, QPointF a, QPointF b) {
    p.setPen(QPen(QColor(150, 160, 175), 1, Qt::DashLine));
    p.drawLine(a, b);
}

QString n(double v) { return QString::number(v, 'g', 4); }
}  // namespace

QIcon toolTypeIcon(ToolType type, int size) {
    // Sık kullanılan tipler 3B resimle; özel biçimliler (T, lolipop, kırlangıç, konik...) kendi kesitiyle çizilir
    const char *pic = nullptr;
    switch (type) {
    case ToolType::FlatEndMill: pic = "k_duz"; break;
    case ToolType::SlotDrill: pic = "k_duz"; break;
    case ToolType::BallEndMill: pic = "k_kure"; break;
    case ToolType::BullNose: pic = "k_radus"; break;
    case ToolType::FaceMill: pic = "k_tarama"; break;
    case ToolType::Drill: pic = "k_matkap"; break;
    case ToolType::Tap: pic = "k_kilavuz"; break;
    case ToolType::ThreadMill: pic = "k_kilavuz"; break;
    case ToolType::Chamfer: pic = "k_pah"; break;
    case ToolType::Countersink: pic = "k_pah"; break;
    case ToolType::Engraver: pic = "k_pah"; break;
    case ToolType::CenterDrill: pic = "k_punta"; break;
    default: break;
    }
    if (pic)
        if (const QIcon i = art::picture(QLatin1String(pic)); !i.isNull()) {
            // kareye ortalanır: listede yazılar aynı hizada başlasın
            const int px = size * 2;
            QPixmap sq(px, px);
            sq.fill(Qt::transparent);
            QPainter sp(&sq);
            const QPixmap src = i.pixmap(QSize(px, px), 1.0);
            sp.drawPixmap((px - src.width()) / 2, (px - src.height()) / 2, src);
            sp.end();
            return QIcon(sq);
        }
    QPixmap pm = art::canvas(size, size, Qt::transparent);
    QPainter pa(&pm);
    pa.setRenderHint(QPainter::Antialiasing);
    Tool t = nominal(type);
    // Simgede takım kısa ve tıknaz görünsün (EdgeCAM simgeleri gibi)
    t.stickout = 30;
    t.fluteLength = std::min(t.fluteLength, 17.0);
    const double L = t.stickout;
    const double halfW = std::max({t.diameter, t.shankDiameter}) / 2.0;
    const double s = std::min((size - 3.0) / L, (size - 4.0) / (2 * halfW) * 1.0);
    View v{s, size / 2.0, size - 1.5};
    if (type == ToolType::Boring) v.ox -= t.diameter * 0.15 * s;
    paintTool(pa, t, v, false);
    pa.end();
    return QIcon(pm);
}

QIcon toolCategoryIcon(ToolCategory c, int size) {
    switch (c) {
    case ToolCategory::Milling: return toolTypeIcon(ToolType::FlatEndMill, size);
    case ToolCategory::Hole: return toolTypeIcon(ToolType::Drill, size);
    case ToolCategory::Probe: return toolTypeIcon(ToolType::Probe, size);
    case ToolCategory::Additive: return toolTypeIcon(ToolType::Nozzle, size);
    }
    return {};
}

QPixmap toolProfilePicture(const Tool &tIn, ToolDim hi, int w, int h, bool withHolder) {
    Tool t = tIn;
    t.diameter = std::max(t.diameter, 0.1);
    t.shankDiameter = std::max(t.shankDiameter, 0.1);
    t.fluteLength = std::max(t.fluteLength, 0.1);
    t.stickout = std::max(t.stickout, t.fluteLength + 0.5);
    QPixmap pm = art::canvas(w, h, kBg);
    QPainter pa(&pm);
    pa.setRenderHint(QPainter::Antialiasing);
    const double L = t.stickout;
    const double holderLen = withHolder ? std::max(20.0, t.holder.noseLength) : 0.0;
    const double halfW = std::max({t.diameter, t.shankDiameter, withHolder ? t.holder.noseDiameter * 1.25 : 0.0}) / 2.0;
    // Ölçü çizgileri için solda ve altta yer bırak
    const double mL = 70, mR = 40, mT = withHolder ? 22 : 14, mB = 34 + 8;
    const double s = std::min((w - mL - mR) / (2 * halfW), (h - mT - mB) / (L + holderLen));
    View v{s, mL + (w - mL - mR) / 2.0, h - mB};
    if (withHolder) {
        // ER32 somunu + BT40 konik
        const double nd = t.holder.noseDiameter / 2.0, nl = holderLen;
        QLinearGradient g(v.p(-nd, 0).x(), 0, v.p(nd, 0).x(), 0);
        g.setColorAt(0, QColor(80, 88, 100));
        g.setColorAt(0.35, QColor(215, 222, 230));
        g.setColorAt(1, QColor(130, 140, 152));
        pa.setBrush(g);
        pa.setPen(QPen(QColor(50, 55, 65), 1));
        // Tutucu ağzı: adına göre pens somunu / Weldon / hidrolik / shrink-fit / mandren / kılavuz / kabuk freze
        const QString hn = t.holder.name.toLower();
        double neckTop = 0.35;  // ağız bölümünün üst sınırı (nl oranı)
        if (hn.contains(QStringLiteral("weldon"))) {
            QPolygonF w;
            w << v.p(-nd * 0.62, L) << v.p(nd * 0.62, L) << v.p(nd * 0.62, L + nl * 0.5) << v.p(-nd * 0.62, L + nl * 0.5);
            pa.drawPolygon(w);
            pa.drawRect(QRectF(v.p(nd * 0.62, L + nl * 0.3), v.p(nd * 0.78, L + nl * 0.2)).normalized());  // yan vida
            neckTop = 0.5;
        } else if (hn.contains(QStringLiteral("hidrolik"))) {
            QPolygonF w;
            w << v.p(-nd * 0.5, L) << v.p(nd * 0.5, L) << v.p(nd * 0.58, L + nl * 0.1) << v.p(nd * 0.58, L + nl * 0.5) << v.p(-nd * 0.58, L + nl * 0.5)
              << v.p(-nd * 0.58, L + nl * 0.1);
            pa.drawPolygon(w);
            pa.drawLine(v.p(-nd * 0.58, L + nl * 0.3), v.p(nd * 0.58, L + nl * 0.3));
            neckTop = 0.5;
        } else if (hn.contains(QStringLiteral("shrink"))) {
            QPolygonF w;
            const double tip = std::max(t.shankDiameter / 2.0 + 2.0, nd * 0.25);
            w << v.p(-tip, L) << v.p(tip, L) << v.p(nd * 0.6, L + nl * 0.55) << v.p(-nd * 0.6, L + nl * 0.55);
            pa.drawPolygon(w);
            neckTop = 0.55;
        } else if (hn.contains(QStringLiteral("mandren"))) {
            QPolygonF w;
            w << v.p(-nd * 0.35, L) << v.p(nd * 0.35, L) << v.p(nd * 0.75, L + nl * 0.12) << v.p(nd * 0.75, L + nl * 0.42) << v.p(-nd * 0.75, L + nl * 0.42)
              << v.p(-nd * 0.75, L + nl * 0.12);
            pa.drawPolygon(w);
            for (int k = 1; k < 5; ++k) pa.drawLine(v.p(-nd * 0.75, L + nl * (0.12 + 0.06 * k)), v.p(nd * 0.75, L + nl * (0.12 + 0.06 * k)));
            neckTop = 0.42;
        } else if (hn.contains(QStringLiteral("kabuk"))) {
            QPolygonF w;  // kısa arbor, geniş flanş üstünde takım
            w << v.p(-nd * 0.45, L) << v.p(nd * 0.45, L) << v.p(nd * 0.45, L + nl * 0.25) << v.p(-nd * 0.45, L + nl * 0.25);
            pa.drawPolygon(w);
            neckTop = 0.25;
        } else {
            QPolygonF nut;  // ER pens somunu (kılavuz tutucuda uzun gövde)
            const bool tap = hn.contains(QStringLiteral("kılavuz"));
            neckTop = tap ? 0.5 : 0.35;
            nut << v.p(-nd * 0.8, L) << v.p(nd * 0.8, L) << v.p(nd, L + nl * 0.12) << v.p(nd, L + nl * neckTop) << v.p(-nd, L + nl * neckTop)
                << v.p(-nd, L + nl * 0.12);
            pa.drawPolygon(nut);
            if (tap) pa.drawLine(v.p(-nd, L + nl * 0.3), v.p(nd, L + nl * 0.3));
        }
        QPolygonF body;
        body << v.p(-nd * 0.75, L + nl * neckTop) << v.p(nd * 0.75, L + nl * neckTop) << v.p(nd * 0.75, L + nl * 0.62) << v.p(nd * 1.25, L + nl * 0.66)
             << v.p(nd * 1.25, L + nl * 0.82) << v.p(nd * 0.9, L + nl * 0.86) << v.p(nd * 0.55, L + nl) << v.p(-nd * 0.55, L + nl)
             << v.p(-nd * 0.9, L + nl * 0.86) << v.p(-nd * 1.25, L + nl * 0.82) << v.p(-nd * 1.25, L + nl * 0.66) << v.p(-nd * 0.75, L + nl * 0.62);
        pa.drawPolygon(body);
        pa.setPen(QColor(50, 55, 65));
        QFont hf = pa.font();
        hf.setPointSizeF(7);
        pa.setFont(hf);
        pa.drawText(QRectF(4, 2, w - 8, 14), Qt::AlignLeft | Qt::AlignVCenter, t.holder.name);  // tutucu adı sol üstte
        pa.setFont(QFont());
    }
    paintTool(pa, t, v, true);

    const double R = t.diameter / 2.0;
    const ToolType ty = t.type;
    double cutTop = t.fluteLength;
    halfProfile(t, &cutTop);
    // Çap: en altta yatay
    {
        double zc = 0;
        if (ty == ToolType::Drill || ty == ToolType::Countersink) zc = R / std::tan(rad(std::clamp(t.pointAngle, 5.0, 175.0) / 2.0));
        if (ty == ToolType::Chamfer || ty == ToolType::Engraver)
            zc = (R - t.smallDiameter / 2.0) / std::tan(rad(std::clamp(t.pointAngle, 5.0, 175.0) / 2.0));
        if (ty == ToolType::TaperMill || ty == ToolType::Nozzle) zc = t.fluteLength;
        if (ty == ToolType::BallEndMill || ty == ToolType::Lollipop || ty == ToolType::Probe) zc = R;
        if (ty == ToolType::CenterDrill) zc = cutTop;
        const double y = h - mB + 18;
        extLine(pa, v.p(-R, zc), QPointF(v.p(-R, 0).x(), y));
        extLine(pa, v.p(R, zc), QPointF(v.p(R, 0).x(), y));
        dimLine(pa, QPointF(v.p(-R, 0).x(), y), QPointF(v.p(R, 0).x(), y), QStringLiteral("Ø%1").arg(n(t.diameter)), hi == ToolDim::Diameter,
                QPointF(v.p(0, 0).x(), y + 11));
    }
    // Kesme boyu (sol) ve max kesme boyu (en sol)
    if (ty != ToolType::Probe) {
        const double x1 = v.p(-std::max(R, t.shankDiameter / 2.0), 0).x() - 18;
        extLine(pa, v.p(0, t.fluteLength), QPointF(x1 - 4, v.p(0, t.fluteLength).y()));
        dimLine(pa, QPointF(x1, v.p(0, 0).y()), QPointF(x1, v.p(0, t.fluteLength).y()), QStringLiteral("Lc"), hi == ToolDim::FluteLength,
                QPointF(x1 - 14, v.p(0, t.fluteLength / 2).y()));
    }
    {
        const double x2 = v.p(-std::max(R, t.shankDiameter / 2.0), 0).x() - 50;
        extLine(pa, v.p(0, 0), QPointF(x2 - 4, v.p(0, 0).y()));
        extLine(pa, v.p(0, L), QPointF(x2 - 4, v.p(0, L).y()));
        dimLine(pa, QPointF(x2, v.p(0, 0).y()), QPointF(x2, v.p(0, L).y()), QStringLiteral("L"), hi == ToolDim::Stickout,
                QPointF(x2 - 12, v.p(0, L / 2).y()));
    }
    // Sap çapı (sağ üst)
    {
        const double Rs = t.shankDiameter / 2.0, z = L - (L - cutTop) * 0.25;
        dimLine(pa, v.p(-Rs, z), v.p(Rs, z), QStringLiteral("Øs"), hi == ToolDim::Shank, v.p(Rs, z) + QPointF(18, -10));
    }
    // Uç radyusu
    if (t.cornerRadius > 1e-6 && (ty == ToolType::BullNose || ty == ToolType::BallEndMill || ty == ToolType::FlatEndMill || ty == ToolType::SlotDrill ||
                                  ty == ToolType::Lollipop || ty == ToolType::FaceMill)) {
        const double rc = std::min(t.cornerRadius, R);
        const QPointF c = v.p(R - rc + rc * std::sin(rad(45)), rc - rc * std::cos(rad(45)));
        const QPointF lab = c + QPointF(36, 18);
        const QColor col = hi == ToolDim::CornerRadius ? kHi : kDim;
        pa.setPen(QPen(col, hi == ToolDim::CornerRadius ? 2.0 : 1.2));
        pa.drawLine(lab, c);
        arrowHead(pa, c, lab, 7, col);
        QFont f = pa.font();
        f.setBold(hi == ToolDim::CornerRadius);
        pa.setFont(f);
        pa.drawText(lab + QPointF(3, 5), QStringLiteral("R%1").arg(n(t.cornerRadius)));
    } else if (hi == ToolDim::CornerRadius) {
        const QPointF c = v.p(R, 0);
        pa.setPen(QPen(kHi, 2));
        pa.drawLine(c + QPointF(36, 18), c);
        arrowHead(pa, c, c + QPointF(36, 18), 7, kHi);
        pa.drawText(c + QPointF(39, 23), QStringLiteral("R"));
    }
    // Açı
    if (ty == ToolType::Drill || ty == ToolType::Chamfer || ty == ToolType::Engraver || ty == ToolType::Countersink || ty == ToolType::TaperMill ||
        ty == ToolType::Dovetail || ty == ToolType::CenterDrill || hi == ToolDim::Angle) {
        const QColor col = hi == ToolDim::Angle ? kHi : kDim;
        pa.setPen(QPen(col, hi == ToolDim::Angle ? 2.0 : 1.2));
        const QPointF tip = v.p(0, 0);
        const double half = rad(std::clamp(t.pointAngle, 5.0, 175.0) / 2.0);
        const double rr = std::max(18.0, R * s * 0.6);
        // Açı yayı, takımın altında (uç açısı aşağıdan ölçülür)
        const QRectF arc(tip.x() - rr, tip.y() - rr, 2 * rr, 2 * rr);
        const int a0 = static_cast<int>((90 - half * 180 / kPi) * 16), span = static_cast<int>(2 * half * 180 / kPi * 16);
        pa.save();
        pa.translate(0, 0);
        pa.drawArc(arc.translated(0, 0), a0, span);
        pa.restore();
        pa.drawText(QRectF(tip.x() - 30, tip.y() - rr - 18, 60, 16), Qt::AlignCenter, QStringLiteral("%1°").arg(n(t.pointAngle)));
    }
    // Küçük çap
    if (t.smallDiameter > 1e-6 || hi == ToolDim::SmallDiameter) {
        double r0 = t.smallDiameter / 2.0, z = 0;
        if (r0 <= 1e-6) r0 = R * 0.4;
        switch (ty) {
        case ToolType::TSlot: z = t.fluteLength + R * 0.8; break;
        case ToolType::Lollipop: z = 2 * R + R * 0.5; break;
        case ToolType::ThreadMill: z = t.fluteLength + R * 0.6; break;
        case ToolType::Dovetail: z = t.fluteLength; break;
        case ToolType::CenterDrill: z = r0 * 2.0; break;
        default: z = 0; break;
        }
        const double xr = v.p(std::max(R, t.shankDiameter / 2.0), 0).x() + 14;
        extLine(pa, v.p(r0, z), QPointF(xr + 4, v.p(0, z).y()));
        dimLine(pa, v.p(-r0, z) + QPointF(0, -6), v.p(r0, z) + QPointF(0, -6), QString(), hi == ToolDim::SmallDiameter, QPointF());
        pa.setPen(hi == ToolDim::SmallDiameter ? kHi : kDim);
        pa.drawText(QPointF(xr + 6, v.p(0, z).y() + 4), QStringLiteral("d%1").arg(t.smallDiameter > 0 ? n(t.smallDiameter) : QString()));
    }
    // Diş açısı
    if (ty == ToolType::ThreadMill || ty == ToolType::Tap || hi == ToolDim::ThreadAngle) {
        const QPointF c = v.p(R, t.fluteLength * 0.45);
        const QColor col = hi == ToolDim::ThreadAngle ? kHi : kDim;
        pa.setPen(QPen(col, hi == ToolDim::ThreadAngle ? 2.0 : 1.2));
        const double hh = 10;
        pa.drawLine(c, c + QPointF(22, -hh));
        pa.drawLine(c, c + QPointF(22, hh));
        pa.drawText(c + QPointF(26, 5), QStringLiteral("%1°").arg(n(t.threadAngle)));
    }
    return pm;
}

QPixmap atcPicture(int pocket, int count, int w, int h, const QString &label) {
    QPixmap pm = art::canvas(w, h, kBg);
    QPainter pa(&pm);
    pa.setRenderHint(QPainter::Antialiasing);
    count = std::max(4, count);
    const QPointF c(w * 0.48, h * 0.33);
    const double rx = w * 0.40, ry = rx * 0.38, thick = h * 0.07;
    // Disk gövdesi (yan yüz + üst yüz)
    QPainterPath side;
    side.moveTo(c.x() - rx, c.y());
    side.arcTo(QRectF(c.x() - rx, c.y() - ry + thick, 2 * rx, 2 * ry), 180, 180);
    side.lineTo(c.x() + rx, c.y());
    side.arcTo(QRectF(c.x() - rx, c.y() - ry, 2 * rx, 2 * ry), 0, -180);
    side.closeSubpath();
    pa.setPen(QPen(QColor(90, 95, 105), 1));
    pa.setBrush(QColor(170, 174, 182));
    pa.drawPath(side);
    QRadialGradient g(c - QPointF(rx * 0.3, ry * 0.4), rx);
    g.setColorAt(0, QColor(245, 246, 248));
    g.setColorAt(1, QColor(200, 203, 210));
    pa.setBrush(g);
    pa.drawEllipse(c, rx, ry);
    pa.setBrush(QColor(170, 174, 182));
    pa.drawEllipse(c, rx * 0.22, ry * 0.22);
    // Cepler: seçili cep öne (aşağıya) gelecek şekilde döndürülmüş
    const int sel = std::clamp(pocket, 1, count);
    QPointF selPt;
    for (int i = 0; i < count; ++i) {
        const double ang = kPi / 2 + 2 * kPi * (i - (sel - 1)) / count;
        const QPointF q(c.x() + rx * 0.82 * std::cos(ang), c.y() + ry * 0.82 * std::sin(ang));
        const bool isSel = i == sel - 1;
        pa.setBrush(isSel ? QColor(40, 90, 170) : QColor(120, 125, 135));
        pa.setPen(Qt::NoPen);
        pa.drawEllipse(q, rx * 0.06, ry * 0.11);
        if (isSel) selPt = q;
        // Cep numarası (yalnız birkaç tanesi okunaklı)
        if (count <= 30 && (isSel || i % 4 == 0)) {
            QFont f = pa.font();
            f.setPointSizeF(6.5);
            pa.setFont(f);
            pa.setPen(QColor(60, 65, 75));
            const QPointF lq(c.x() + rx * 0.62 * std::cos(ang), c.y() + ry * 0.62 * std::sin(ang));
            pa.drawText(QRectF(lq.x() - 10, lq.y() - 6, 20, 12), Qt::AlignCenter, QString::number(i + 1));
        }
    }
    // Seçili cepte takım (aşağı sarkan)
    Tool t = nominal(ToolType::Drill);
    t.stickout = 40;
    t.fluteLength = 20;
    const double s = (h * 0.42) / (t.stickout + 30);
    View v{s, selPt.x(), selPt.y() + thick + (t.stickout + 30) * s};
    // Tutucu (gri konik)
    QPolygonF hold;
    hold << v.p(-9, t.stickout) << v.p(9, t.stickout) << v.p(14, t.stickout + 18) << v.p(9, t.stickout + 30) << v.p(-9, t.stickout + 30)
         << v.p(-14, t.stickout + 18);
    QLinearGradient hg(v.p(-14, 0).x(), 0, v.p(14, 0).x(), 0);
    hg.setColorAt(0, QColor(90, 95, 105));
    hg.setColorAt(0.4, QColor(230, 233, 238));
    hg.setColorAt(1, QColor(140, 146, 156));
    pa.setBrush(hg);
    pa.setPen(QPen(QColor(60, 65, 75), 1));
    pa.drawPolygon(hold);
    paintTool(pa, t, v, true);
    // Mavi ok ve "#"
    const QPointF tip = v.p(10, t.stickout * 0.55);
    const QPointF from = tip + QPointF(w * 0.18, h * 0.12);
    pa.setPen(QPen(QColor(30, 50, 200), 3));
    pa.drawLine(from, tip + QPointF(6, 4));
    arrowHead(pa, tip, from, 14, QColor(30, 50, 200));
    QFont f = pa.font();
    f.setPointSizeF(22);
    f.setBold(true);
    f.setItalic(true);
    pa.setFont(f);
    pa.setPen(QColor(30, 50, 200));
    pa.drawText(QRectF(from.x() + 2, from.y() - 22, 80, 40), Qt::AlignLeft | Qt::AlignVCenter, label);
    return pm;
}

QPixmap spindlePicture(const Tool &tIn, int w, int h) {
    QPixmap pm = art::canvas(w, h, kBg);
    QPainter pa(&pm);
    pa.setRenderHint(QPainter::Antialiasing);
    Tool t = tIn;
    t.stickout = std::max(t.stickout, t.fluteLength + 0.5);
    const double halfW = std::max(t.diameter, t.shankDiameter) / 2.0;
    const double s = std::min((w * 0.3) / (2 * halfW), (h * 0.62) / t.stickout);
    View v{s, w / 2.0, h * 0.9};
    // İş mili burnu
    pa.setPen(QPen(QColor(60, 65, 75), 1));
    QLinearGradient hg(w * 0.3, 0, w * 0.7, 0);
    hg.setColorAt(0, QColor(90, 95, 105));
    hg.setColorAt(0.4, QColor(230, 233, 238));
    hg.setColorAt(1, QColor(140, 146, 156));
    pa.setBrush(hg);
    const double ytop = v.p(0, t.stickout).y();
    pa.drawRect(QRectF(w * 0.3, 2, w * 0.4, ytop - 2));
    paintTool(pa, t, v, true);
    // Dönüş oku (yukarıdan bakışta saat yönü)
    const QPointF c(w / 2.0, ytop * 0.55);
    const double rx = w * 0.32, ry = std::max(10.0, ytop * 0.25);
    const QColor col(30, 50, 200);
    pa.setPen(QPen(col, 3));
    pa.setBrush(Qt::NoBrush);
    const QRectF el(c.x() - rx, c.y() - ry, 2 * rx, 2 * ry);
    pa.drawArc(el, 200 * 16, 140 * 16);
    // Önde soldan sağa: M3 (saat yönü, yukarıdan bakınca) = ön yüzde sağdan sola görünür
    const bool ccw = t.spindleCCW;
    const double endAng = rad(ccw ? 340 : 200);
    const double prevAng = rad(ccw ? 330 : 210);
    const QPointF e(c.x() + rx * std::cos(endAng), c.y() - ry * std::sin(endAng));
    const QPointF pe(c.x() + rx * std::cos(prevAng), c.y() - ry * std::sin(prevAng));
    arrowHead(pa, e, pe, 14, col);
    QFont f = pa.font();
    f.setPointSizeF(14);
    f.setBold(true);
    pa.setFont(f);
    pa.setPen(col);
    pa.drawText(QRectF(w * 0.72, ytop + 4, w * 0.28, 28), Qt::AlignCenter, ccw ? QStringLiteral("M4") : QStringLiteral("M3"));
    return pm;
}

QPixmap angleHeadPicture(double angleDeg, int w, int h) {
    QPixmap pm = art::canvas(w, h, kBg);
    QPainter pa(&pm);
    pa.setRenderHint(QPainter::Antialiasing);
    pa.setPen(QPen(QColor(60, 65, 75), 1));
    QLinearGradient hg(w * 0.35, 0, w * 0.65, 0);
    hg.setColorAt(0, QColor(90, 95, 105));
    hg.setColorAt(0.4, QColor(230, 233, 238));
    hg.setColorAt(1, QColor(140, 146, 156));
    pa.setBrush(hg);
    pa.drawRect(QRectF(w * 0.38, 2, w * 0.24, h * 0.35));
    pa.drawRoundedRect(QRectF(w * 0.3, h * 0.35, w * 0.4, h * 0.25), 6, 6);
    // Açılı çıkış: kafa merkezinden açıyla çıkan takım
    Tool t = nominal(ToolType::FlatEndMill);
    t.stickout = 34;
    t.fluteLength = 16;
    const double s = (h * 0.42) / t.stickout;
    pa.save();
    pa.translate(w * 0.5, h * 0.5);
    pa.rotate(-std::clamp(angleDeg, 0.0, 180.0));  // 0° = aşağı (düz), 90° = yatay (sağa)
    View v{s, 0, t.stickout * s};
    paintTool(pa, t, v, true);
    pa.restore();
    // Kafa gövdesi takımın sapını örter
    pa.setBrush(hg);
    pa.setPen(QPen(QColor(60, 65, 75), 1));
    pa.drawEllipse(QPointF(w * 0.5, h * 0.5), w * 0.07, w * 0.07);
    pa.setPen(kDim);
    pa.drawText(QRectF(0, h - 22, w, 20), Qt::AlignCenter, QStringLiteral("Açı %1°").arg(n(angleDeg)));
    return pm;
}

QIcon favoriteIcon(int size) {
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPolygonF star;
    for (int i = 0; i < 10; ++i) {
        const double r = size * (i % 2 ? 0.20 : 0.46), a = -kPi / 2 + i * kPi / 5;
        star << QPointF(size / 2.0 + r * std::cos(a), size * 0.53 + r * std::sin(a));
    }
    p.setPen(QPen(QColor(176, 122, 0), 1));
    p.setBrush(QColor(247, 190, 38));
    p.drawPolygon(star);
    return QIcon(pm);
}
