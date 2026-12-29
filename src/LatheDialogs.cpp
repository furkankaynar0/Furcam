// Torna işlem ve takım pencereleri, strateji simgeleri
#include "OpMemoryDialogs.h"
#include "DialogUndo.h"
#include "OpMemoryLathe.h"
#include "LatheDialogs.h"
#include "LatheSpecial.h"
#include "OpForm.h"
#include "OpShell.h"
#include "Theme.h"
#include "Art.h"

#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QButtonGroup>
#include <QCheckBox>
#include <QRadioButton>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QTimer>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QVBoxLayout>
#include <cmath>
#include <functional>

using namespace lathe;

namespace {

const QColor kMetal(150, 160, 175), kMetalDark(70, 80, 95), kPath(31, 95, 168), kCut(230, 120, 40), kGold(214, 168, 60);

// Basit kademeli mil çizimi (simgelerde): x sağa alın, y yukarı yarıçap
void drawShaft(QPainter &p, const QRectF &r, bool bore) {
    QPainterPath sh;
    const double w = r.width(), h = r.height();
    const double ax = r.bottom() - h * 0.08;
    sh.moveTo(r.left() + w * 0.05, ax);
    sh.lineTo(r.left() + w * 0.05, ax - h * 0.72);
    sh.lineTo(r.left() + w * 0.45, ax - h * 0.72);
    sh.lineTo(r.left() + w * 0.45, ax - h * 0.48);
    sh.lineTo(r.left() + w * 0.88, ax - h * 0.48);
    sh.lineTo(r.left() + w * 0.92, ax - h * 0.42);
    sh.lineTo(r.left() + w * 0.92, ax);
    sh.closeSubpath();
    p.setPen(QPen(kMetalDark, 1));
    p.setBrush(kMetal);
    p.drawPath(sh);
    if (bore) {
        p.setBrush(Qt::white);
        p.drawRect(QRectF(r.left() + w * 0.55, ax - h * 0.22, w * 0.37, h * 0.22));
    }
    p.setPen(QPen(QColor(200, 60, 60), 1, Qt::DashDotLine));
    p.drawLine(QPointF(r.left(), ax), QPointF(r.right(), ax));
}

void drawInsert(QPainter &p, QPointF tip, double s, double angDeg, double rot, const QColor &c) {
    // tip noktasından iki kenar
    QPolygonF poly;
    const double a1 = (rot)*3.14159265358979323846 / 180, a2 = (rot - angDeg) * 3.14159265358979323846 / 180;
    poly << tip << tip + QPointF(std::cos(a1), -std::sin(a1)) * s << tip + QPointF(std::cos((a1 + a2) / 2), -std::sin((a1 + a2) / 2)) * s * 1.2
         << tip + QPointF(std::cos(a2), -std::sin(a2)) * s;
    p.setPen(QPen(c.darker(160), 1));
    p.setBrush(c);
    p.drawPolygon(poly);
}

}  // namespace

QIcon latheOpIcon(OpKind k, int size) {
    const char *pic = nullptr;
    switch (k) {
    case OpKind::Face: pic = "t_alin"; break;
    case OpKind::RoughOD: pic = "t_kaba"; break;
    case OpKind::FinishOD: pic = "t_finish"; break;
    case OpKind::RoughID: pic = "t_ickaba"; break;
    case OpKind::FinishID: pic = "t_icbitir"; break;
    case OpKind::GrooveOD: pic = "t_kanal"; break;
    case OpKind::GrooveID: pic = "t_ickanal"; break;
    case OpKind::Part: pic = "t_kesme"; break;
    case OpKind::ThreadOD: pic = "t_dis"; break;
    case OpKind::ThreadID: pic = "t_icdis"; break;
    case OpKind::Drill: pic = "t_delme"; break;
    case OpKind::CenterDrill: pic = "t_punta"; break;
    case OpKind::CDrillAxial: pic = "t_aldelik"; break;
    case OpKind::CDrillRadial: pic = "t_yandelik"; break;
    case OpKind::Tap: pic = "k_kilavuz"; break;
    case OpKind::CTapAxial: pic = "t_aldelik"; break;
    case OpKind::CTapRadial: pic = "t_yandelik"; break;
    case OpKind::CMillFace: pic = "t_alfreze"; break;
    case OpKind::CMillSide: pic = "t_yanfreze"; break;
    case OpKind::StraightTurn: pic = "t_kaba"; break;
    case OpKind::WaveTurn: pic = "t_kaba"; break;
    case OpKind::RoughProfile: pic = "t_kaba"; break;
    case OpKind::ThreadProfile: pic = "t_dis"; break;
    case OpKind::FinishGroove: pic = "t_kanal"; break;
    case OpKind::Knurl: pic = "t_tirtil"; break;
    case OpKind::Polygon: pic = "t_poligon"; break;
    case OpKind::KeySlot: pic = "t_kama"; break;
    default: break;
    }
    if (pic)
        if (const QIcon i = art::picture(QLatin1String(pic)); !i.isNull()) return i;
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2.0 * size / 64.0, 2.0 * size / 64.0);
    const QRectF r(2, 6, 60, 52);
    const double ax = r.bottom() - 52 * 0.08;
    const bool bore = k == OpKind::RoughID || k == OpKind::FinishID || k == OpKind::GrooveID || k == OpKind::ThreadID;
    drawShaft(p, r, bore);
    QPen path(kPath, 2.2);
    path.setCapStyle(Qt::RoundCap);
    p.setPen(path);
    p.setBrush(Qt::NoBrush);
    switch (k) {
    case OpKind::Face:
        p.drawLine(QPointF(58, 8), QPointF(58, ax));
        drawInsert(p, QPointF(58, 24), 9, 80, 85, kGold);
        break;
    case OpKind::RoughOD:
        for (int i = 0; i < 3; ++i) p.drawLine(QPointF(60, 12 + i * 4), QPointF(30, 12 + i * 4));
        drawInsert(p, QPointF(30, 20), 9, 80, 85, kGold);
        break;
    case OpKind::FinishOD: {
        QPolygonF pl;
        pl << QPointF(60, 20) << QPointF(56.5, 25.5) << QPointF(29, 25.5) << QPointF(29, 13) << QPointF(4, 13);
        p.drawPolyline(pl);
        drawInsert(p, QPointF(29, 13), 9, 55, 87, kGold);
        break;
    }
    case OpKind::RoughID: case OpKind::FinishID:
        for (int i = 0; i < (k == OpKind::RoughID ? 3 : 1); ++i) p.drawLine(QPointF(62, ax - 2 - i * 3.5 - 9), QPointF(36, ax - 2 - i * 3.5 - 9));
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(120, 120, 130));
        p.drawRect(QRectF(36, ax - 6, 28, 4));
        drawInsert(p, QPointF(36, ax - 11), 7, 80, -85, kGold);
        break;
    case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::Part: {
        const double x = k == OpKind::Part ? 6 : 34;
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(k == OpKind::Part ? QColor(255, 255, 255) : QColor(255, 255, 255));
        if (k == OpKind::GrooveOD) p.drawRect(QRectF(x, 30, 6, 6));
        p.setBrush(kGold);
        if (k == OpKind::GrooveID) p.drawRect(QRectF(x, ax - 22, 5, 14));
        else p.drawRect(QRectF(x, k == OpKind::Part ? 4 : 10, 5, k == OpKind::Part ? 40 : 22));
        p.setPen(path);
        p.drawLine(QPointF(x + 2.5, 4), QPointF(x + 2.5, k == OpKind::Part ? ax : 36));
        break;
    }
    case OpKind::ThreadOD: case OpKind::ThreadID: {
        p.setPen(QPen(kMetalDark, 1));
        const double y = k == OpKind::ThreadOD ? 31 : ax - 22;
        for (int i = 0; i < 6; ++i) {
            QPolygonF t;
            t << QPointF(36 + i * 4, y) << QPointF(38 + i * 4, y + (k == OpKind::ThreadOD ? 3 : -3)) << QPointF(40 + i * 4, y);
            p.drawPolyline(t);
        }
        p.setBrush(kGold);
        QPolygonF tri;
        tri << QPointF(30, y) << QPointF(26, y - 12) << QPointF(34, y - 12);
        p.drawPolygon(tri);
        break;
    }
    case OpKind::Drill: case OpKind::CenterDrill: {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(200, 205, 215));
        const double d = k == OpKind::Drill ? 7 : 4;
        QPolygonF dr;
        dr << QPointF(40, ax) << QPointF(44, ax - d) << QPointF(64, ax - d) << QPointF(64, ax + 0) ;
        p.drawPolygon(dr);
        p.setPen(path);
        p.drawLine(QPointF(40, ax - 1), QPointF(20, ax - 1));
        break;
    }
    case OpKind::CDrillAxial: case OpKind::CDrillRadial: {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(80, 170, 90));
        if (k == OpKind::CDrillAxial) p.drawRect(QRectF(46, 20, 16, 4));
        else p.drawRect(QRectF(20, 0, 4, 14));
        p.setPen(QPen(QColor(80, 170, 90), 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(40, 30, 18, 18), 30 * 16, 270 * 16);
        p.drawText(QRectF(42, 32, 14, 14), Qt::AlignCenter, QStringLiteral("C"));
        break;
    }
    case OpKind::CMillFace: case OpKind::CMillSide: {
        // parmak freze ve C oku
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(QColor(80, 170, 90));
        if (k == OpKind::CMillFace) p.drawRect(QRectF(44, 14, 18, 7));
        else p.drawRect(QRectF(18, 0, 7, 16));
        p.setBrush(QColor(200, 205, 215));
        if (k == OpKind::CMillFace) p.drawRect(QRectF(40, 15, 4, 5));
        else p.drawRect(QRectF(19, 16, 5, 4));
        p.setPen(QPen(QColor(80, 170, 90), 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(40, 30, 18, 18), 30 * 16, 270 * 16);
        p.drawText(QRectF(42, 32, 14, 14), Qt::AlignCenter, k == OpKind::CMillFace ? QStringLiteral("F") : QStringLiteral("Y"));
        break;
    }
    case OpKind::StraightTurn:
        for (int i = 0; i < 2; ++i) p.drawLine(QPointF(60, 12 + i * 5), QPointF(6, 12 + i * 5));
        drawInsert(p, QPointF(6, 17), 9, 80, 85, kGold);
        break;
    case OpKind::WaveTurn: {
        for (int i = 0; i < 3; ++i) {
            QPainterPath w;
            w.moveTo(60, 10 + i * 4.5);
            for (int x = 58; x >= 30; x -= 2) w.lineTo(x, 10 + i * 4.5 + 1.3 * std::sin(x * 0.6 + i));
            p.drawPath(w);
        }
        drawInsert(p, QPointF(30, 20), 9, 80, 85, kGold);
        break;
    }
    case OpKind::RoughProfile:
        for (int i = 0; i < 3; ++i) {
            QPolygonF pl;
            const double o = i * 4;
            pl << QPointF(60, 20 - o) << QPointF(56.5, 25.5 - o) << QPointF(29 + o * 0.3, 25.5 - o) << QPointF(29 + o * 0.3, 13 - o) << QPointF(4, 13 - o);
            p.drawPolyline(pl);
        }
        drawInsert(p, QPointF(29, 5), 8, 55, 87, kGold);
        break;
    case OpKind::ThreadProfile: {
        p.setPen(QPen(kMetalDark, 1));
        for (int i = 0; i < 6; ++i) {
            QPolygonF t;
            const double y = 28 + i * 0.8;
            t << QPointF(30 + i * 5, y) << QPointF(32.5 + i * 5, y + 3) << QPointF(35 + i * 5, y);
            p.drawPolyline(t);
        }
        p.setPen(path);
        p.drawLine(QPointF(60, 24), QPointF(28, 20));
        p.setBrush(kGold);
        p.setPen(QPen(kMetalDark, 1));
        QPolygonF tri;
        tri << QPointF(26, 26) << QPointF(22, 14) << QPointF(30, 14);
        p.drawPolygon(tri);
        break;
    }
    case OpKind::FinishGroove: {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(30, 30, 10, 7));
        p.setPen(path);
        QPolygonF u;
        u << QPointF(40, 22) << QPointF(40, 36) << QPointF(30, 36) << QPointF(30, 22);
        p.drawPolyline(u);
        p.setBrush(kGold);
        p.setPen(QPen(kMetalDark, 1));
        p.drawRect(QRectF(31, 6, 5, 18));
        break;
    }
    case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish: {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(Qt::white);
        p.drawRect(QRectF(51, ax - 30, 7, 8));
        p.setBrush(kGold);
        p.drawRect(QRectF(58, ax - 30, 6, 7));
        p.setPen(path);
        if (k == OpKind::FaceGrooveRough)
            for (int i = 0; i < 3; ++i) p.drawLine(QPointF(63, ax - 29 + i * 2.5), QPointF(51, ax - 29 + i * 2.5));
        else {
            QPolygonF u;
            u << QPointF(63, ax - 30) << QPointF(51, ax - 30) << QPointF(51, ax - 22) << QPointF(63, ax - 22);
            p.drawPolyline(u);
        }
        break;
    }
    default: break;
    }
    p.end();
    return QIcon(pm);
}

QIcon latheCycleIcon(int which, int size) {
    // 0 B eksen kontür, 1 dengeli kaba, 2 dengeli düz, 3 aynalı kaba, 4 aynalı düz
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(2.0 * size / 64.0, 2.0 * size / 64.0);
    QPen path(kPath, 2.2);
    if (which == 0) {
        drawShaft(p, QRectF(2, 6, 60, 52), false);
        QPolygonF pl;
        pl << QPointF(60, 20) << QPointF(56.5, 25.5) << QPointF(29, 25.5) << QPointF(29, 13) << QPointF(4, 13);
        p.setPen(path);
        p.drawPolyline(pl);
        drawInsert(p, QPointF(29, 13), 9, 35, 60, kGold);
        drawInsert(p, QPointF(48, 25), 9, 35, 120, kGold);
    } else {
        p.setPen(QPen(kMetalDark, 1));
        p.setBrush(kMetal);
        p.drawRect(QRectF(4, 22, 56, 20));
        p.setPen(QPen(QColor(200, 60, 60), 1, Qt::DashDotLine));
        p.drawLine(QPointF(0, 32), QPointF(64, 32));
        p.setPen(path);
        const bool rough = which == 1 || which == 3;
        for (int i = 0; i < (rough ? 2 : 1); ++i) {
            p.drawLine(QPointF(60, 18 - i * 4), QPointF(26, 18 - i * 4));
            if (which <= 2) p.drawLine(QPointF(60, 46 + i * 4), QPointF(26, 46 + i * 4));
            else p.drawLine(QPointF(4, 46 + i * 4), QPointF(38, 46 + i * 4));
        }
        drawInsert(p, QPointF(26, 18), 8, 80, 85, kGold);
        drawInsert(p, which <= 2 ? QPointF(26, 46) : QPointF(38, 46), 8, 80, which <= 2 ? -85 : -95, kGold);
    }
    p.end();
    return QIcon(pm);
}

QIcon latheToolIcon(const Tool &t, int size) {
    QPixmap pm(size * 2, size * 2);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    drawLatheTool(p, QRectF(1, 1, size * 2 - 2, size * 2 - 2), t, false, true);
    p.end();
    return QIcon(pm);
}

void drawLatheTool(QPainter &p, const QRectF &area, const Tool &tIn, bool dims, bool compact) {
    Tool t = tIn;
    const bool in = t.isInternal();
    const bool hole = t.kind == ToolKind::Drill || t.kind == ToolKind::CenterDrill || t.isLive();
    const double b = std::max(1.0, t.shankB);
    // gösterimde sap kısaltılır (kırık çizgiyle)
    double visL;
    if (in) visL = compact ? 1.6 * b + 6 : 3.0 * b + 10;
    else if (hole) visL = compact ? 0.5 * b : 1.4 * b;
    else visL = compact ? t.headL + 0.5 * b : t.headL + 1.5 * b;
    const double fullL = t.holderL;
    const bool broken = fullL > visL + 1;
    t.holderL = std::min(fullL, visL);
    const std::vector<Poly> hp = t.holder2D();
    const Poly ins = t.shape2D();
    double zmin = 1e9, zmax = -1e9, rmin = 1e9, rmax = -1e9;
    auto grow = [&](const Poly &pl) {
        for (const QPointF &q : pl) { zmin = std::min(zmin, q.x()); zmax = std::max(zmax, q.x()); rmin = std::min(rmin, q.y()); rmax = std::max(rmax, q.y()); }
    };
    grow(ins);
    for (const Poly &pl : hp) grow(pl);
    const double margin = dims ? 34 : 2;
    const QRectF a = area.adjusted(margin, margin, -margin, -margin);
    const double s = std::min(a.width() / std::max(1.0, zmax - zmin), a.height() / std::max(1.0, rmax - rmin));
    const QPointF c = a.center();
    auto P = [&](double z, double r) { return QPointF(c.x() + (z - 0.5 * (zmin + zmax)) * s, c.y() - (r - 0.5 * (rmin + rmax)) * s); };
    // tutucu
    p.setPen(QPen(QColor(55, 60, 70), compact ? 1.0 : 1.2));
    for (const Poly &pl : hp) {
        QPolygonF poly;
        for (const QPointF &q : pl) poly << P(q.x(), q.y());
        QLinearGradient g(poly.boundingRect().topLeft(), poly.boundingRect().bottomRight());
        g.setColorAt(0, QColor(150, 156, 168));
        g.setColorAt(1, QColor(96, 102, 114));
        p.setBrush(g);
        p.drawPolygon(poly);
    }
    // kırık çizgi (sap devam ediyor)
    if (broken && !compact && !hp.empty()) {
        const Poly &sh = hp.back();
        double bz0 = 1e9, bz1 = -1e9, br0 = 1e9, br1 = -1e9;
        for (const QPointF &q : sh) { bz0 = std::min(bz0, q.x()); bz1 = std::max(bz1, q.x()); br0 = std::min(br0, q.y()); br1 = std::max(br1, q.y()); }
        p.setPen(QPen(Qt::white, 3));
        QPolygonF zz;
        const bool alongZ = in || hole;
        for (int k = 0; k <= 6; ++k) {
            const double u = k / 6.0, w = (k % 2 ? 1.0 : -1.0) * 2.0 / s;
            zz << (alongZ ? P(bz1 - 3.0 / s * 0 + w, br0 + (br1 - br0) * u) : P(bz0 + (bz1 - bz0) * u, br1 + w));
        }
        p.drawPolyline(zz);
        p.setPen(QPen(QColor(55, 60, 70), 1));
        p.drawPolyline(zz);
    }
    // kesici uç
    {
        QPolygonF poly;
        for (const QPointF &q : ins) poly << P(q.x(), q.y());
        p.setPen(QPen(QColor(120, 90, 20), compact ? 1.0 : 1.5));
        p.setBrush(t.isLive() ? QColor(80, 170, 90) : kGold);
        p.drawPolygon(poly);
    }
    if (!dims) return;
    // referans noktası
    const QPointF o = P(0, 0);
    p.setPen(QPen(QColor(200, 40, 40), 1.5));
    p.drawLine(o + QPointF(-7, 0), o + QPointF(7, 0));
    p.drawLine(o + QPointF(0, -7), o + QPointF(0, 7));
    // ölçüler
    const QColor dc(31, 95, 168);
    QFont fnt = p.font();
    fnt.setPointSizeF(std::max(7.0, fnt.pointSizeF() - 1));
    p.setFont(fnt);
    auto arrowLine = [&](QPointF A, QPointF B, const QString &txt, bool txtLeft = false) {
        p.setPen(QPen(dc, 1));
        p.drawLine(A, B);
        const QPointF d = B - A;
        const double L = std::hypot(d.x(), d.y());
        if (L < 1) return;
        const QPointF u = d / L, n(-u.y(), u.x());
        for (const auto &[pt, dir] : {std::pair{A, u}, std::pair{B, -u}}) {
            QPolygonF ar{pt, pt + dir * 6 + n * 2.5, pt + dir * 6 - n * 2.5};
            p.setBrush(dc);
            p.drawPolygon(ar);
        }
        const QPointF m = 0.5 * (A + B);
        const QRectF tr(m.x() - (txtLeft ? 70 : -4), m.y() - 16, 66, 14);
        p.drawText(tr, txtLeft ? (Qt::AlignRight | Qt::AlignVCenter) : (Qt::AlignLeft | Qt::AlignVCenter), txt);
    };
    auto ext = [&](QPointF A, QPointF B) {
        p.setPen(QPen(dc, 0.8, Qt::DashLine));
        p.drawLine(A, B);
    };
    if (in) {
        const double f = t.holderF, cr = -f;  // bara ekseni
        const double zEnd = std::min(zmax, t.holderL);
        // ØD: bara ucunda dikey
        const QPointF A = P(zEnd - 4, cr - b / 2), B = P(zEnd - 4, cr + b / 2);
        arrowLine(A, B, QStringLiteral("Ø%1").arg(b), true);
        // f: uçtan bara eksenine
        const double zf = zmin - 2.0 / s * 6;
        ext(P(0, 0), P(zmin, 0) - QPointF(14, 0));
        ext(P(zmin, cr), P(zmin, cr) - QPointF(14, 0));
        arrowLine(P(zmin, 0) - QPointF(10, 0), P(zmin, cr) - QPointF(10, 0), QStringLiteral("f %1").arg(f, 0, 'f', 1), true);
        Q_UNUSED(zf);
        p.setPen(QColor(40, 50, 65));
        p.drawText(QRectF(area.left() + 4, area.bottom() - 18, area.width() - 8, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("l1 = %1 mm · yuvarlak sap · en küçük delik Ø%2").arg(fullL, 0, 'f', 0).arg(t.dia, 0, 'f', 0));
    } else if (hole) {
        p.setPen(QColor(40, 50, 65));
        p.drawText(QRectF(area.left() + 4, area.bottom() - 18, area.width() - 8, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("Ø%1 · tutucu Ø%2").arg(t.dia, 0, 'f', 2).arg(b, 0, 'f', 0));
        const QPointF A = P(10, -t.dia / 2), B = P(10, t.dia / 2);
        arrowLine(A, B, QStringLiteral("Ø%1").arg(t.dia), true);
    } else {
        // f: uçtan sapın dış kenarına (Z)
        const double f = t.holderF;
        double zs0 = 1e9, zs1 = -1e9, rs0 = 1e9;
        if (!hp.empty()) for (const QPointF &q : hp.back()) { zs0 = std::min(zs0, q.x()); zs1 = std::max(zs1, q.x()); rs0 = std::min(rs0, q.y()); }
        const double yb = rmin;  // altta
        ext(P(0, 0), P(0, yb) + QPointF(0, 16));
        ext(P(zs1, rs0), P(zs1, yb) + QPointF(0, 16));
        arrowLine(P(0, yb) + QPointF(0, 12), P(zs1, yb) + QPointF(0, 12), QStringLiteral("f %1").arg(f, 0, 'f', 0));
        // b: sap genişliği (üstte)
        const double rt = rmax;
        arrowLine(P(zs0, rt) - QPointF(0, 10), P(zs1, rt) - QPointF(0, 10), QStringLiteral("b %1").arg(b, 0, 'f', 0));
        // l1 bilgisi
        p.setPen(QColor(40, 50, 65));
        p.drawText(QRectF(area.left() + 4, area.bottom() - 18, area.width() - 8, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("h×b %1 · l1 = %2 mm").arg(t.shankText()).arg(fullL, 0, 'f', 0));
    }
}

void LatheToolPreview::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), Qt::white);
    p.setPen(QColor(201, 211, 224));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
    if (!m_t) {
        p.setPen(QColor(120, 128, 140));
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("Takım seçin"));
        return;
    }
    QRectF area = QRectF(rect()).adjusted(4, m_caption ? 22 : 4, -4, -4);
    drawLatheTool(p, area, *m_t, true);
    if (m_caption) {
        p.setPen(QColor(60, 70, 85));
        p.drawText(QRectF(rect()).adjusted(6, 4, -6, -4), Qt::AlignLeft | Qt::AlignTop,
                   m_t->holder.isEmpty() ? toolKindName(m_t->kind) : m_t->holder);
        p.drawText(QRectF(rect()).adjusted(6, 4, -6, -4), Qt::AlignRight | Qt::AlignTop, QStringLiteral("+X ↑ +Z →"));
    }
}

// ============================================================================
// İşlem penceresi
// ============================================================================

namespace {

// Form satırı yardımcıları
struct Binder {
    std::vector<std::function<void()>> apply;
    QDoubleSpinBox *dbl(QFormLayout *f, const QString &label, double &v, double lo, double hi, int dec, const QString &suffix = QString(), const QString &tip = QString()) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setValue(v);
        if (!suffix.isEmpty()) s->setSuffix(QStringLiteral(" ") + suffix);
        s->setSingleStep(dec >= 3 ? 0.01 : dec == 2 ? 0.05 : 1);
        if (!tip.isEmpty()) s->setToolTip(tip);
        f->addRow(label, s);
        apply.push_back([s, &v] { v = s->value(); });
        return s;
    }
    QSpinBox *integer(QFormLayout *f, const QString &label, int &v, int lo, int hi, const QString &suffix = QString()) {
        auto *s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(v);
        if (!suffix.isEmpty()) s->setSuffix(QStringLiteral(" ") + suffix);
        f->addRow(label, s);
        apply.push_back([s, &v] { v = s->value(); });
        return s;
    }
    QCheckBox *check(QFormLayout *f, const QString &label, bool &v, const QString &tip = QString()) {
        auto *c = new QCheckBox(label);
        c->setChecked(v);
        if (!tip.isEmpty()) c->setToolTip(tip);
        f->addRow(QString(), c);
        apply.push_back([c, &v] { v = c->isChecked(); });
        return c;
    }
    // Etiket solda, yalın onay kutusu (EdgeCAM düzeni)
    QCheckBox *checkL(QFormLayout *f, const QString &label, bool &v, const QString &tip = QString()) {
        auto *c = new QCheckBox;
        c->setChecked(v);
        if (!tip.isEmpty()) c->setToolTip(tip);
        f->addRow(label, c);
        apply.push_back([c, &v] { v = c->isChecked(); });
        return c;
    }
    QComboBox *combo(QFormLayout *f, const QString &label, int &v, const QStringList &items) {
        auto *c = new QComboBox;
        c->addItems(items);
        c->setCurrentIndex(std::clamp(v, 0, int(items.size()) - 1));
        f->addRow(label, c);
        apply.push_back([c, &v] { v = c->currentIndex(); });
        return c;
    }
    void run() { for (auto &a : apply) a(); }
};

QString helpFor(OpKind k) {
    switch (k) {
    case OpKind::Face: return QStringLiteral("Kütük alnını Z pasolarıyla sıfıra (Z payına) kadar tornalar. Takım dışarıdan merkeze iner.");
    case OpKind::RoughOD: return QStringLiteral("Boyuna kaba: X pasolarıyla profile pay bırakarak talaş kaldırır. Takımın inme açısı (uç ve tutucuya göre) kopyalamada hesaba katılır; ulaşılamayan kanallar kanal işlemine kalır. İsterseniz G71 çevrimi yazılır.");
    case OpKind::FinishOD: return QStringLiteral("Dış profili uç radyusu telafili tek (veya çok) paso ile bitirir. NC'ye hayali uç noktası yazılır (ofsette R = 0).");
    case OpKind::RoughID: return QStringLiteral("İç (bara) kaba: ön delikten başlayıp iç profile pay bırakarak genişletir.");
    case OpKind::FinishID: return QStringLiteral("İç profili bara ile bitirir. Matkap ucu konisine inilmez.");
    case OpKind::GrooveOD: return QStringLiteral("Profildeki kanalları bulur (veya elle girilen kanalı) dalmalarla açar, sonra dibi bitirir.");
    case OpKind::GrooveID: return QStringLiteral("İç kanal: delik içindeki kanalları dalmalarla açar.");
    case OpKind::Part: return QStringLiteral("Parçayı arka yüzünden keser. Son milimetrelerde ilerleme düşer.");
    case OpKind::ThreadOD: case OpKind::ThreadID: return QStringLiteral("Fanuc G76 diş çevrimi (iki bloklu). Paso derinlikleri sabit talaş alanına göre azalır.");
    case OpKind::Drill: return QStringLiteral("Eksende delme. Gagalama varsa G74 çevrimi, yoksa G01 yazılır.");
    case OpKind::CenterDrill: return QStringLiteral("Punta deliği: G01 ile iner, dipte bekler (G04).");
    case OpKind::CDrillAxial: return QStringLiteral("Tahrikli takımla alından delik: C ekseniyle her açıya döner, fren (M68) takılır, gagalayarak deler. Tahrikli takım M13 / M15.");
    case OpKind::CDrillRadial: return QStringLiteral("Tahrikli takımla yandan (radyal) delik: C ekseniyle döner, fren takılır, X yönünde deler.");
    case OpKind::Tap: return QStringLiteral("Eksende kılavuz: M29 ile rijit, G84 çevrimi. İlerleme adımdan gelir. Önce diş altı deliği delinmeli.");
    case OpKind::CTapAxial: return QStringLiteral("Tahrikli takımla alından kılavuz: C ekseni her deliğe döner, fren (M68) takılır, M29 + G84 yazılır.");
    case OpKind::CTapRadial: return QStringLiteral("Tahrikli takımla yandan kılavuz: C ekseni her deliğe döner, fren (M68) takılır, M29 + G88 yazılır.");
    case OpKind::StraightTurn: return QStringLiteral("Düz tornalama: kütüğü verilen çapa ve boya (veya alından verilen Z'ye) düz pasolarla indirir. Çevrimle G90 / G94 yazılır.");
    case OpKind::WaveTurn: return QStringLiteral("Dalgaformu tornalama: kaba pasolara rampa ile girer ve paso derinliğini dalgalandırır; darbe ve çentik aşınması azalır.");
    case OpKind::RoughProfile: return QStringLiteral("Kaba profil: profili X / Z'de kaydırarak profil boyunca kabalar (dövme / döküm parçalar için). Çevrimle G73 yazılır.");
    case OpKind::ThreadProfile: return QStringLiteral("Diş profili: G32 ile paso paso diş; konik diş, çok ağızlı diş ve yanaktan dalma.");
    case OpKind::FinishGroove: return QStringLiteral("Finish kanal: kanalın sağ duvarı, dibi ve sol duvarı tek pasoda bitirilir.");
    case OpKind::FaceGrooveRough: return QStringLiteral("Yan kaba kanal: alında (eksenel) kanalı eksenel kanal takımıyla dalmalarla açar. Çevrimle G74 yazılır.");
    case OpKind::FaceGrooveFinish: return QStringLiteral("Yan finish kanal: alın kanalının iç duvarı, dibi ve dış duvarı bitirilir.");
    case OpKind::CMillFace: return QStringLiteral("Alından freze: C freni çözülür (M67), G12.1 kutupsal enterpolasyonla eksenel parmak freze alındaki cebi, anahtar ağzını veya altıgeni Z pasolarıyla boşaltır. X çap, C (mm) hayali eksendir; G12.1 içinde G00 yazılmaz, boşta hareketler G01 hızlı ilerlemeyle.");
    case OpKind::CMillSide: return QStringLiteral("Yandan freze: radyal parmak frezeyle kama kanalı / çevre cebi. C bölüntülü yöntemde her pasoda C sabit (fren M68), takım Z boyunca keser; G07.1 yönteminde C, Z ve X birlikte (silindirik enterpolasyon).");
    case OpKind::Knurl: return QStringLiteral("Tırtıl: teker iki yanda dönerek dişi ezer, talaş kaldırmaz. Alından başlıyorsa tekerin yarısı dışarıda dalar, dipte bekler, sonra boyuna yürür. Çap düz tırtılda adımın yarısı, çaprazda üçte ikisi kadar büyür.");
    case OpKind::Polygon: return QStringLiteral("Poligon tornalama: parça dönerken poligon kafası aynı yönde iki katı hızla döner (G51.2 P1 Q2). 3 uç altıgen, 2 uç kare çıkarır. Yüzler çok hafif bombelidir, kafa çapı büyüdükçe düzleşir. Bu kod tezgahta denenmedi: önce Tezgah Denemeleri'ndeki boşta programı çalıştırın.");
    case OpKind::KeySlot: return QStringLiteral("Delik içine kama kanalı: iş mili durur, C ekseni kilitlenir (M68), kalem her vuruşta biraz daha derin gidip gelir. Kanalın arkası açık olmalı ya da boşaltma kanalı bulunmalı. Bu kod tezgahta denenmedi: önce Tezgah Denemeleri'ndeki boşta programı çalıştırın.");
    default: return {};
    }
}

}  // namespace

namespace {

// Başlıklı ayırıcı çizgi: "—İlerleme————"
QWidget *sectionLine(const QString &title) {
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 8, 0, 2);
    auto *l = new QLabel(title);
    l->setStyleSheet(QStringLiteral("color: palette(dark);"));
    auto *line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setStyleSheet(QStringLiteral("color: palette(mid);"));
    auto *d = new QFrame;
    d->setFrameShape(QFrame::HLine);
    d->setFixedWidth(12);
    d->setStyleSheet(QStringLiteral("color: palette(mid);"));
    h->addWidget(d);
    h->addWidget(l);
    h->addWidget(line, 1);
    w->setProperty("fcSection", title);
    return w;
}

QFormLayout *newForm() {
    auto *f = new QFormLayout;
    f->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    f->setHorizontalSpacing(10);
    f->setVerticalSpacing(6);
    return f;
}

// Yaklaşma resmi: profil, takım, kesikli yaklaşma oku
class ApproachPicture : public QWidget {
public:
    explicit ApproachPicture(bool internal, QWidget *parent = nullptr) : QWidget(parent), m_in(internal) { setFixedSize(250, 190); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // parça (açık mavi pay ile)
        QPainterPath part;
        part.moveTo(30, 175);
        part.lineTo(30, 70);
        part.lineTo(55, 70);
        part.lineTo(55, 100);
        part.lineTo(100, 130);
        part.lineTo(160, 130);
        part.lineTo(160, 175);
        part.closeSubpath();
        p.setPen(QPen(QColor(190, 198, 205), 9));
        p.setBrush(Qt::NoBrush);
        p.drawPath(part);
        QLinearGradient g(0, 70, 0, 175);
        g.setColorAt(0, QColor(250, 250, 252));
        g.setColorAt(0.5, QColor(185, 190, 198));
        g.setColorAt(1, QColor(235, 236, 240));
        p.setPen(QPen(QColor(40, 40, 45), 1.5));
        p.setBrush(g);
        p.drawPath(part);
        // takım
        QPolygonF holder;
        holder << QPointF(200, 20) << QPointF(240, 20) << QPointF(240, 55) << QPointF(200, 62);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 22));
        p.drawPolygon(holder);
        QPolygonF ins;
        ins << QPointF(192, 40) << QPointF(214, 34) << QPointF(218, 60) << QPointF(196, 66);
        p.setBrush(QColor(240, 196, 40));
        p.setPen(QPen(QColor(120, 90, 10), 1));
        p.drawPolygon(ins);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(205, 50), 5, 5);
        // kesikli yaklaşma
        QPen dash(currentTheme().ribbon.accentBright, 3, Qt::DashLine);
        p.setPen(dash);
        p.drawLine(QPointF(198, 70), QPointF(198, 140));
        p.drawLine(QPointF(198, 140), QPointF(185, 140));
        p.setPen(Qt::NoPen);
        p.setBrush(currentTheme().ribbon.accentBright);
        QPolygonF arrow;
        arrow << QPointF(165, 140) << QPointF(185, 130) << QPointF(185, 150);
        p.drawPolygon(arrow);
        if (m_in) {
            p.setPen(QColor(60, 70, 85));
            p.drawText(QRectF(0, 0, width(), 16), Qt::AlignLeft, QStringLiteral("İç işleme: yön tersine"));
        }
    }
private:
    bool m_in;
};

// Kesim yönü resmi: takım ve oklar
class DirectionPicture : public QWidget {
public:
    explicit DirectionPicture(QWidget *parent = nullptr) : QWidget(parent) { setFixedSize(250, 190); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPolygonF holder;
        holder << QPointF(150, 30) << QPointF(185, 18) << QPointF(215, 85) << QPointF(170, 110) << QPointF(140, 100);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 22));
        p.drawPolygon(holder);
        QPolygonF ins;
        ins << QPointF(140, 100) << QPointF(160, 92) << QPointF(168, 112) << QPointF(148, 120);
        p.setBrush(QColor(240, 196, 40));
        p.setPen(QPen(QColor(120, 90, 10), 1));
        p.drawPolygon(ins);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(154, 106), 5, 5);
        p.setPen(QPen(currentTheme().ribbon.accentBright, 4));
        p.drawLine(QPointF(140, 135), QPointF(60, 135));
        p.drawLine(QPointF(140, 135), QPointF(140, 165));
        p.setPen(Qt::NoPen);
        p.setBrush(currentTheme().ribbon.accentBright);
        QPolygonF a1, a2;
        a1 << QPointF(45, 135) << QPointF(65, 125) << QPointF(65, 145);
        a2 << QPointF(140, 182) << QPointF(130, 162) << QPointF(150, 162);
        p.drawPolygon(a1);
        p.drawPolygon(a2);
        p.setPen(QColor(60, 70, 85));
        p.drawText(QPointF(40, 125), QStringLiteral("-Z boyuna"));
        p.drawText(QPointF(150, 180), QStringLiteral("-X alından"));
    }
};

bool hasCycle(OpKind k) {
    switch (k) {
    case OpKind::Face: case OpKind::RoughOD: case OpKind::RoughID: case OpKind::RoughProfile: case OpKind::StraightTurn:
    case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::FaceGrooveRough:
        return true;
    default: return false;
    }
}
QString cycleName(OpKind k) {
    switch (k) {
    case OpKind::Face: return QStringLiteral("G94");
    case OpKind::RoughOD: case OpKind::RoughID: return QStringLiteral("G71 / G72");
    case OpKind::RoughProfile: return QStringLiteral("G73");
    case OpKind::StraightTurn: return QStringLiteral("G90 / G94");
    case OpKind::GrooveOD: case OpKind::GrooveID: return QStringLiteral("G75");
    case OpKind::FaceGrooveRough: return QStringLiteral("G74");
    default: return {};
    }
}
bool isRoughTurn(OpKind k) {
    return k == OpKind::RoughOD || k == OpKind::RoughID || k == OpKind::WaveTurn || k == OpKind::RoughProfile;
}
bool isProfileTurn(OpKind k) { return isRoughTurn(k) || k == OpKind::FinishOD || k == OpKind::FinishID; }
bool isGrooveKind(OpKind k) {
    return k == OpKind::GrooveOD || k == OpKind::GrooveID || k == OpKind::FinishGroove || k == OpKind::FaceGrooveRough || k == OpKind::FaceGrooveFinish;
}
bool isThreadKind(OpKind k) { return k == OpKind::ThreadOD || k == OpKind::ThreadID || k == OpKind::ThreadProfile; }

// "Düzenle..." ile açılan küçük ayar penceresi
// Kesim Stratejileri resmi: kütük, ters kesimli parça ve pasolar
class UndercutPicture : public QWidget {
public:
    bool ignore = true;
    UndercutPicture() { setMinimumSize(300, 190); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter pa(this);
        pa.setRenderHint(QPainter::Antialiasing);
        pa.fillRect(rect(), QColor(250, 251, 253));
        const double W = width(), H = height();
        const double x0 = W * 0.12, x1 = W * 0.80, yTop = H * 0.18, yAx = H * 0.86;
        auto P = [&](double u, double v) { return QPointF(x0 + (x1 - x0) * u, yAx - (yAx - yTop) * v); };  // u: 0 arka .. 1 alın, v: 0 eksen .. 1 kütük
        pa.fillRect(QRectF(P(0, 1), P(1, 0)), QColor(203, 211, 217));
        // parça: arkada flanş, sonra geriye inen konik (ters kesim), alında kademe
        QPolygonF part{P(0, 0), P(0, 0.92), P(0.18, 0.9), P(0.2, 0.22), P(0.88, 0.42), P(0.9, 0.42), P(0.9, 0), P(0, 0)};
        QLinearGradient g(P(0, 1), P(0, 0));
        g.setColorAt(0, QColor(235, 238, 242));
        g.setColorAt(1, QColor(90, 96, 106));
        pa.setBrush(g);
        pa.setPen(QPen(QColor(30, 30, 30), 1.5));
        pa.drawPolygon(part);
        // pasolar
        pa.setPen(QPen(currentTheme().ribbon.accentBright, 2));
        const int n = 9;
        for (int i = 0; i < n; ++i) {
            const double v = 0.97 - i * (0.97 - 0.25) / (n - 1);
            double uEnd;
            if (v > 0.9) uEnd = 0.0;
            else if (v > 0.42) uEnd = 0.18;                       // flanşa kadar
            else if (ignore) uEnd = 0.9;                          // ters kesim yoksayılır: alındaki kademeye kadar
            else uEnd = 0.2 + (0.88 - 0.2) * (v - 0.22) / (0.42 - 0.22);  // koniğe kadar iner
            pa.drawLine(P(1.08, v), P(std::max(uEnd, 0.0) + 0.005, v));
        }
        if (ignore) pa.drawLine(P(0.18, 0.42), P(0.9, 0.42));
        else pa.drawPolyline(QPolygonF{P(0.18, 0.9), P(0.2, 0.22), P(0.88, 0.42), P(0.9, 0.42), P(0.9, 0.0)});
        // takım
        QPolygonF tool{P(1.08, 0.97), P(1.2, 1.25), P(1.3, 1.25)};
        pa.setBrush(QColor(240, 200, 30));
        pa.setPen(QPen(Qt::black, 1));
        pa.drawPolygon(QPolygonF{P(1.08, 0.97), P(1.16, 1.22), P(1.25, 1.18)});
        Q_UNUSED(tool);
        pa.setPen(QColor(40, 52, 70));
        pa.drawText(QRectF(0, H - 18, W, 16), Qt::AlignCenter, ignore ? QStringLiteral("Ters kesim işlenmez") : QStringLiteral("Ters kesim işlenir"));
    }
};

// Z aralığı resmi: parçanın yarım kesiti, işlenecek aralık boyalı. İki sınır fareyle sürüklenir
class ZRangePicture : public QWidget {
public:
    std::function<void(double, double)> changed;  // (başlangıç, bitiş)
    ZRangePicture(const Job &job, bool internal, QWidget *parent = nullptr) : QWidget(parent), m_job(job), m_in(internal) {
        setFixedHeight(150);
        setMinimumWidth(300);
        setMouseTracking(true);
        setToolTip(QStringLiteral("Sınır çizgilerini fareyle sürükleyin"));
    }
    void setRange(double a, double b) { m_a = a; m_b = b; update(); }

protected:
    double zMin() const { return m_job.profile.valid() ? m_job.profile.zMin : m_job.stock.faceAllow - m_job.stock.length; }
    double zMax() const { return std::max(0.0, m_job.stock.faceAllow); }
    double sc() const { return (width() - 56) / std::max(1.0, zMax() - zMin()); }
    double X(double z) const { return 28 + (z - zMin()) * sc(); }
    double Z(double x) const { return zMin() + (x - 28) / sc(); }
    int hit(double x) const {
        const double da = std::abs(x - X(std::min(m_a, zMax()))), db = std::abs(x - X(m_b));
        return std::min(da, db) > 9 ? 0 : da <= db ? 1 : 2;
    }
    void mousePressEvent(QMouseEvent *e) override { m_grab = hit(e->position().x()); }
    void mouseReleaseEvent(QMouseEvent *) override { m_grab = 0; }
    void mouseMoveEvent(QMouseEvent *e) override {
        const double x = e->position().x();
        setCursor(m_grab || hit(x) ? Qt::SplitHCursor : Qt::ArrowCursor);
        if (!m_grab) return;
        double z = std::round(std::clamp(Z(x), zMin(), 0.0) * 2) / 2;  // 0.5 mm adım
        if (m_grab == 1) m_a = std::max(z, m_b + 0.5);
        else m_b = std::min(z, m_a - 0.5);
        update();
        if (changed) changed(m_a, m_b);
    }
    void paintEvent(QPaintEvent *) override {
        const RibbonColors &c = currentTheme().ribbon;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(c.border, 1));
        p.setBrush(c.page);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        const double yAx = height() - 14, R = std::max(1.0, m_job.stock.diameter / 2), sr = std::min((height() - 62) / R, sc());
        auto P = [&](double z, double r) { return QPointF(X(z), yAx - r * sr); };
        QPolygonF st;
        st << P(zMin(), m_job.stock.boreDia / 2) << P(zMin(), R) << P(zMax(), R) << P(zMax(), m_job.stock.boreDia / 2);
        QColor stock(214, 178, 120, 90);
        p.setPen(Qt::NoPen);
        p.setBrush(stock);
        p.drawPolygon(st);
        QPolygonF part;
        for (const QPointF &q : m_job.profile.section()) part << P(q.x(), q.y());
        p.setBrush(QColor(150, 160, 175));
        p.setPen(QPen(QColor(70, 80, 95), 1.2));
        p.drawPolygon(part);
        // aralık
        const double xa = X(std::min(m_a, zMax())), xb = X(m_b), yt = yAx - R * sr - 8;
        QColor band = c.accentBright;
        band.setAlpha(isEnabled() ? 70 : 25);
        p.fillRect(QRectF(QPointF(xb, yt), QPointF(xa, yAx)), band);
        // işlenecek profil parçası
        const Poly &prof = m_in && !m_job.profile.inner.empty() ? m_job.profile.inner : m_job.profile.outer;
        QPolygonF line;
        for (const QPointF &q : prof) line << P(q.x(), q.y());
        p.save();
        p.setClipRect(QRectF(QPointF(xb, 0), QPointF(xa, height())));
        p.setPen(QPen(c.accentBright, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(line);
        p.restore();
        p.setPen(QPen(QColor(200, 60, 60), 1, Qt::DashDotLine));
        p.drawLine(QPointF(14, yAx), QPointF(width() - 14, yAx));
        QFont f = font();
        f.setBold(true);
        p.setFont(f);
        const QFontMetricsF fm(f);
        auto edge = [&](double x, double z, bool right) {
            p.setPen(QPen(c.accentBright, 2));
            p.drawLine(QPointF(x, yt - 4), QPointF(x, yAx + 5));
            p.setPen(Qt::NoPen);
            p.setBrush(c.accentBright);
            p.drawRoundedRect(QRectF(x - 4, (yt + yAx) / 2 - 11, 8, 22), 3, 3);
            const QString t = QStringLiteral("Z") + QString::number(z, 'g', 6);
            const double w = fm.horizontalAdvance(t) + 6;
            // yazılar dar aralıkta üst üste binmesin: başlangıç sağa, bitiş sola
            const double tx = std::clamp(right ? x - 2 : x - w + 2, 4.0, width() - w - 4.0);
            p.setPen(c.text);
            p.drawText(QRectF(tx, 4, w, 18), Qt::AlignCenter, t);
        };
        edge(xb, m_b, false);
        edge(xa, m_a, true);
        p.setPen(c.text);
        const QString len = QStringLiteral("%1 mm").arg(QString::number(m_a - m_b, 'g', 6));
        const double lw = fm.horizontalAdvance(len) + 4;
        const double lx = std::clamp((xa + xb) / 2 - lw / 2, 4.0, width() - lw - 4.0);
        p.drawText(QRectF(lx, yt - 21, lw, 18), Qt::AlignCenter, len);
    }

private:
    const Job &m_job;
    bool m_in;
    double m_a = 0, m_b = -20;
    int m_grab = 0;
};

void editSub(QWidget *parent, const QString &title, const std::function<void(QFormLayout *, Binder *)> &fill) {
    QDialog d(parent);
    d.setWindowTitle(title);
    auto *v = new QVBoxLayout(&d);
    auto *f = newForm();
    Binder b;
    f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);  // kutular aynı genişlikte
    fill(f, &b);
    v->addLayout(f);
    for (QLabel *l : d.findChildren<QLabel *>()) l->setText(sentenceCase(l->text()));
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    v->addWidget(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() == QDialog::Accepted) b.run();
}

QPushButton *editButton() {
    auto *b = new QPushButton(QStringLiteral("Düzenle..."));
    b->setMinimumWidth(170);
    return b;
}

}  // namespace

LatheOpDialog::LatheOpDialog(Operation &op, const Job &job, QWidget *parent) : QDialog(parent), m_op(op), m_work(op) {
    setWindowTitle(opKindName(op.kind));
    setWindowIcon(latheOpIcon(op.kind));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto *tabs = new QTabWidget;

    auto *B = new Binder;
    OpParams &p = m_work.p;
    const OpKind k = op.kind;
    const bool live = isCDrill(k) || isCMill(k) || k == OpKind::KeySlot;
    const bool hole = k == OpKind::Drill || k == OpKind::CenterDrill || k == OpKind::Tap || live;
    const bool fixedRpm = isThreadKind(k) || k == OpKind::Drill || k == OpKind::CenterDrill || k == OpKind::Tap || k == OpKind::Knurl || k == OpKind::Polygon;
    const bool faceGroove = k == OpKind::FaceGrooveRough || k == OpKind::FaceGrooveFinish;
    const bool turning = isProfileTurn(k) || k == OpKind::StraightTurn || k == OpKind::Face;
    const Tool *curTool = job.tool(p.station);
    const bool internal = !opIsOutside(k, curTool);

    // ================= Genel =================
    auto *gen = new QWidget;
    auto *gv = new QVBoxLayout(gen);
    auto *top = new QHBoxLayout;
    gv->addLayout(top);
    auto *f = newForm();
    top->addLayout(f, 1);
    auto *right = new QVBoxLayout;
    top->addLayout(right);
    if (hasCycle(k))
        B->checkL(f, QStringLiteral("Çevrim Kullan"), p.useCycle,
                  QStringLiteral("Takım yolunu Fanuc %1 çevrimi ile yazar. İşaretli değilse açık (tek tek hareket) takım yolu yazılır.").arg(cycleName(k)));
    if (isRoughTurn(k) || k == OpKind::Face || k == OpKind::StraightTurn)
        B->dbl(f, QStringLiteral("Paso Miktarı"), p.doc, 0.05, 20, 2, QStringLiteral("mm"), QStringLiteral("Her pasoda alınan derinlik (yarıçapta; alından kesimde Z)"));
    if (k == OpKind::RoughID) {
        QCheckBox *solid = B->checkL(f, QStringLiteral("Delik Delmeden (Alından X Yönlü)"), p.idFromSolid,
                                     QStringLiteral("Ön delik yokken: alından başlayıp her Z pasosunda X yönünde (merkez ↔ delik çapı) az az keser.\n"
                                                    "Merkezden kesebilen takım gerekir."));
        QComboBox *mode = B->combo(f, QStringLiteral("X Yönü"), p.idSolidMode, {QStringLiteral("Tek Yön (merkezden dışa)"), QStringLiteral("Zikzak (yukarı - aşağı)")});
        QDoubleSpinBox *st = B->dbl(f, QStringLiteral("Z Pasosu"), p.idSolidStep, 0.05, 20, 2, QStringLiteral("mm"), QStringLiteral("Her X kesiminde Z'de ilerleme (az az)"));
        auto sync = [solid, mode, st] { mode->setEnabled(solid->isChecked()); st->setEnabled(solid->isChecked()); };
        connect(solid, &QCheckBox::toggled, this, sync);
        sync();
    }
    QDoubleSpinBox *zOf = nullptr, *xOf = nullptr;
    if (turning || isGrooveKind(k) || k == OpKind::Part) {
        zOf = B->dbl(f, QStringLiteral("Z Ofset"), p.allowZ, 0, 10, 3, QStringLiteral("mm"), QStringLiteral("Z yönünde bırakılan pay"));
        if (k != OpKind::Face && k != OpKind::Part)
            xOf = B->dbl(f, QStringLiteral("X Ofset (çap)"), p.allowX, 0, 20, 3, QStringLiteral("mm"), QStringLiteral("X yönünde bırakılan pay (çapta)"));
    }
    if (turning || isGrooveKind(k)) {
        auto *h = new QHBoxLayout;
        auto *cb = new QCheckBox;
        cb->setChecked(p.useConstOffset);
        cb->setToolTip(QStringLiteral("Her yöne eşit pay (X ve Z ofset yerine)"));
        auto *sv = new QDoubleSpinBox;
        sv->setRange(0, 10); sv->setDecimals(3); sv->setValue(p.constOffset); sv->setSuffix(QStringLiteral(" mm")); sv->setSingleStep(0.05);
        h->addWidget(sv);
        h->addWidget(cb);
        f->addRow(QStringLiteral("Sabit Ofset"), h);
        auto sync = [cb, sv, zOf, xOf] {
            sv->setEnabled(cb->isChecked());
            if (zOf) zOf->setEnabled(!cb->isChecked());
            if (xOf) xOf->setEnabled(!cb->isChecked());
        };
        connect(cb, &QCheckBox::toggled, this, sync);
        sync();
        B->apply.push_back([cb, sv, &p] { p.useConstOffset = cb->isChecked(); p.constOffset = sv->value(); });
    }
    if (isRoughTurn(k)) {
        auto *b1 = editButton();
        f->addRow(QStringLiteral("Kesim Stratejileri"), b1);
        connect(b1, &QPushButton::clicked, this, [this, &p, k] {
            editSub(this, QStringLiteral("Kesim Stratejileri"), [&p, k](QFormLayout *sf, Binder *sb) {
                auto *pic = new UndercutPicture;
                pic->ignore = p.ignoreUndercuts;
                QCheckBox *uc = sb->checkL(sf, QStringLiteral("Terskesimleri Yoksay"), p.ignoreUndercuts,
                                           QStringLiteral("İşaretli: takım geriye doğru inen bölgelere (ters kesim / alt kesim) girmez, oralar dolu kabul edilir.\n"
                                                          "İşaretsiz: ters kesimler de işlenir (Kontrol sekmesindeki Takım Açısına Göre İşle ile uç açısı kadar)."));
                QObject::connect(uc, &QCheckBox::toggled, pic, [pic](bool on) { pic->ignore = on; pic->update(); });
                if (k != OpKind::RoughProfile) {
                    int cs = p.evenDoc ? 1 : 0;
                    auto *csC = new QComboBox;
                    csC->addItems({QStringLiteral("Tüm Pasola"), QStringLiteral("Eşit Pasolarla")});
                    csC->setCurrentIndex(cs);
                    csC->setToolTip(QStringLiteral("Tüm Pasola: her paso tam paso miktarında, kalan son pasoda\nEşit Pasolarla: toplam derinlik eşit pasolara bölünür"));
                    sf->addRow(QStringLiteral("Kesim Stratejisi"), csC);
                    sb->apply.push_back([csC, &p] { p.evenDoc = csC->currentIndex() == 1; });
                    QComboBox *st = sb->combo(sf, QStringLiteral("Strateji"), p.roughStrategy, {QStringLiteral("Standart"), QStringLiteral("Azalan Paso")});
                    QDoubleSpinBox *dec = sb->dbl(sf, QStringLiteral("Azalma"), p.docDecrement, 0, 20, 3, QStringLiteral("mm"), QStringLiteral("Azalan pasoda her paso bir öncekinden bu kadar az"));
                    QDoubleSpinBox *mn = sb->dbl(sf, QStringLiteral("Minimum Paso Miktarı"), p.docMin, 0.01, 20, 3, QStringLiteral("mm"), QStringLiteral("Azalan pasoda paso bundan küçük olmaz"));
                    auto syncSt = [st, dec, mn] { const bool on = st->currentIndex() == 1; dec->setEnabled(on); mn->setEnabled(on); };
                    QObject::connect(st, qOverload<int>(&QComboBox::currentIndexChanged), st, syncSt);
                    syncSt();
                    sb->checkL(sf, QStringLiteral("Çentikten Kaçın"), p.avoidNotch, QStringLiteral("Paso derinliği pasodan pasoya değişir (%100 / %80 / %90): uçta çentik aşınması tek çizgide olmaz"));
                    bool noShift = !p.stepCleanup;
                    auto *ns = new QCheckBox;
                    ns->setChecked(noShift);
                    ns->setToolTip(QStringLiteral("İşaretsiz: her paso sonunda omuz boyunca bir önceki pasoya kadar profil izlenir (basamak kalmaz)"));
                    sf->addRow(QStringLiteral("Yana Kayma Düzeltmesi Olmasın"), ns);
                    sb->apply.push_back([ns, &p] { p.stepCleanup = !ns->isChecked(); });
                }
                sb->check(sf, QStringLiteral("Son paso profili izlesin"), p.profilePass, QStringLiteral("Kaba pasolardan sonra profil boyunca (payla) bir paso"));
                sf->addRow(pic);
                if (k == OpKind::WaveTurn) {
                    sb->dbl(sf, QStringLiteral("Rampa açısı"), p.rampAngle, 2, 89, 1, QStringLiteral("°"), QStringLiteral("Pasoya rampa ile girer (darbe ve çentik aşınması azalır)"));
                    sb->dbl(sf, QStringLiteral("En küçük paso"), p.docMinPct, 10, 100, 0, QStringLiteral("%"), QStringLiteral("Paso derinliği bu oran ile paso miktarı arasında dalgalanır (çentik aşınması tek yerde olmaz)"));
                }
                if (k == OpKind::RoughProfile) {
                    sb->dbl(sf, QStringLiteral("X kaydırma (yarıçap, 0 = otomatik)"), p.profileShiftX, 0, 200, 2, QStringLiteral("mm"), QStringLiteral("G73 U: profilin ilk kopyasının X kaydırması"));
                    sb->dbl(sf, QStringLiteral("Z kaydırma"), p.profileShiftZ, 0, 200, 2, QStringLiteral("mm"), QStringLiteral("G73 W"));
                }
            });
        });
        auto *b2 = editButton();
        f->addRow(QStringLiteral("Kütük Seçenekleri"), b2);
        connect(b2, &QPushButton::clicked, this, [this, &p, k] {
            editSub(this, QStringLiteral("Kütük Seçenekleri"), [&p, k](QFormLayout *sf, Binder *sb) {
                auto *c = sb->combo(sf, QStringLiteral("Kütük"), p.stockMode, {QStringLiteral("Kütük (çubuk)"), QStringLiteral("Önceki işlemlerden kalan malzeme")});
                c->setToolTip(QStringLiteral("Kalan malzeme seçilirse önceki işlemlerin kestiği yerde havada kesme yapılmaz"));
                if (k == OpKind::RoughID) sb->dbl(sf, QStringLiteral("Başlangıç çapı (0 = ön delik)"), p.startDia, 0, 1000, 2, QStringLiteral("mm"));
            });
        });
    }
    // ---- işleme özgü alanlar ----
    switch (k) {
    case OpKind::Face:
        B->dbl(f, QStringLiteral("Bitiş Çapı (-1 = merkez)"), p.faceToDia, -1, 1000, 2, QStringLiteral("mm"));
        break;
    case OpKind::FinishOD: case OpKind::FinishID:
        B->integer(f, QStringLiteral("Paso Sayısı"), p.finishPasses, 1, 5);
        if (k == OpKind::FinishID) B->dbl(f, QStringLiteral("Ön delik çapı (0 = otomatik)"), p.startDia, 0, 1000, 2, QStringLiteral("mm"));
        break;
    case OpKind::StraightTurn:
        B->dbl(f, QStringLiteral("Hedef Çap"), p.straightDia, 0, 2000, 3, QStringLiteral("mm"), QStringLiteral("Boyuna: bu çapa kadar tornalar. Alından: bu çapa kadar iner"));
        B->dbl(f, QStringLiteral("Hedef Z"), p.straightZ, -2000, 100, 3, QStringLiteral("mm"), QStringLiteral("Boyuna: tornalama boyu sonu. Alından: alın bu Z'ye iner"));
        break;
    case OpKind::GrooveOD: case OpKind::GrooveID: case OpKind::FinishGroove:
        B->check(f, QStringLiteral("Kanalları profilden bul"), p.autoGroove);
        B->dbl(f, QStringLiteral("Kanal sağ kenarı Z (elle)"), p.grooveZ, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Kanal genişliği (elle)"), p.grooveWidth, 0.1, 200, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Kanal dip çapı (elle)"), p.grooveDia, 0, 2000, 3, QStringLiteral("mm"));
        if (k != OpKind::FinishGroove) {
            B->dbl(f, QStringLiteral("Yan Kayma"), p.stepPct, 10, 100, 0, QStringLiteral("% uç genişliği"));
            B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 50, 2, QStringLiteral("mm"));
            B->dbl(f, QStringLiteral("Bitirme Payı"), p.grooveFinishAllow, 0, 2, 3, QStringLiteral("mm"), QStringLiteral("Duvarlarda ve dipte Finish Kanal'a bırakılan pay"));
            B->check(f, QStringLiteral("Sonunda bitirme pasosu"), p.grooveFinishPass);
            B->combo(f, QStringLiteral("Dalma Sırası"), p.grooveOrder,
                     {QStringLiteral("Sağdan sola"), QStringLiteral("Ortadan iki yana"), QStringLiteral("Ada bırak (önce atlayarak)")});
        }
        break;
    case OpKind::FaceGrooveRough: case OpKind::FaceGrooveFinish:
        B->dbl(f, QStringLiteral("Kanal İç Çapı"), p.fgInnerDia, 0, 2000, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Kanal Dış Çapı"), p.fgOuterDia, 0, 2000, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Kanal Derinliği"), p.fgDepth, 0.01, 200, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Alın Z"), p.fgFaceZ, -2000, 100, 3, QStringLiteral("mm"));
        if (k == OpKind::FaceGrooveRough) {
            B->dbl(f, QStringLiteral("Yan Kayma"), p.stepPct, 10, 100, 0, QStringLiteral("% uç genişliği"));
            B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 50, 2, QStringLiteral("mm"));
            B->dbl(f, QStringLiteral("Bitirme Payı"), p.grooveFinishAllow, 0, 2, 3, QStringLiteral("mm"));
            B->check(f, QStringLiteral("Sonunda bitirme pasosu"), p.grooveFinishPass);
        }
        break;
    case OpKind::Part:
        B->dbl(f, QStringLiteral("Bitiş Çapı (-1 = merkez)"), p.partDia, -1, 1000, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 50, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Yavaşlama Mesafesi"), p.slowDist, 0, 50, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Yavaş İlerleme"), p.slowPct, 5, 100, 0, QStringLiteral("%"));
        B->combo(f, QStringLiteral("Ölçü Köşesi (Z)"), p.partCorner,
                 {QStringLiteral("Takımdaki ayar"), QStringLiteral("Sol köşe (ayna tarafı)"), QStringLiteral("Sağ köşe (parça tarafı)")})
            ->setToolTip(QStringLiteral("Kesme katerini Z'de hangi köşesinden sıfırlıyorsanız onu seçin. NC'deki Z ölçüleri buna göre yazılır."));
        break;
    case OpKind::Knurl: {
        QDoubleSpinBox *pt = B->dbl(f, QStringLiteral("Tırtıl Adımı"), p.pitch, 0.2, 5, 2, QStringLiteral("mm"), QStringLiteral("Tekerin adımı (0,8 / 1,0 / 1,2 ...)"));
        auto *form = new QComboBox;
        form->addItems({QStringLiteral("Düz (RAA)"), QStringLiteral("Çapraz (RGE)")});
        form->setCurrentIndex(p.knurlCross ? 1 : 0);
        f->addRow(QStringLiteral("Biçim"), form);
        B->apply.push_back([form, &p] { p.knurlCross = form->currentIndex() == 1; });
        QDoubleSpinBox *dia = B->dbl(f, QStringLiteral("Tırtıldan Önceki Çap"), p.knurlDia, 1, 1000, 3, QStringLiteral("mm"));
        auto *after = new QLabel;
        f->addRow(QStringLiteral("Tırtıldan sonra"), after);
        auto sync = [pt, form, dia, after] {
            after->setText(QStringLiteral("yaklaşık Ø%1").arg(dia->value() + pt->value() * (form->currentIndex() == 1 ? 0.67 : 0.5), 0, 'f', 2));
        };
        connect(pt, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
        connect(dia, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
        connect(form, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
        sync();
        B->dbl(f, QStringLiteral("Başlangıç Z"), p.knurlZ0, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitiş Z"), p.knurlZ1, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Dalma (0 = adımdan)"), p.knurlDepth, 0, 3, 3, QStringLiteral("mm"), QStringLiteral("Yarıçapta. 0: düz tırtılda adımın 0,25'i, çaprazda 0,33'ü"));
        B->dbl(f, QStringLiteral("Dipte Bekleme"), p.dwell, 0, 10, 2, QStringLiteral("sn"));
        B->dbl(f, QStringLiteral("Güvenlik Mesafesi"), p.clearance, 0.5, 50, 2, QStringLiteral("mm"));
        break;
    }
    case OpKind::Polygon: {
        auto *shape = new QComboBox;
        for (int n : {4, 6, 8}) shape->addItem(QStringLiteral("%1 köşe").arg(n), n);
        if (shape->findData(p.polySides) < 0) shape->addItem(QStringLiteral("%1 köşe").arg(p.polySides), p.polySides);
        shape->setCurrentIndex(shape->findData(p.polySides));
        f->addRow(QStringLiteral("Köşe Sayısı"), shape);
        B->apply.push_back([shape, &p] { p.polySides = shape->currentData().toInt(); });
        QDoubleSpinBox *af = B->dbl(f, QStringLiteral("Anahtar Ağzı"), p.polyAF, 2, 500, 3, QStringLiteral("mm"));
        QDoubleSpinBox *dia = B->dbl(f, QStringLiteral("Önce Tornalanan Çap (0 = kütük)"), p.polyDia, 0, 1000, 3, QStringLiteral("mm"));
        auto *info = new QLabel;
        info->setWordWrap(true);
        f->addRow(QStringLiteral("Çıkacak yüz"), info);
        const double stockD = job.stock.diameter;
        const Job *jp = &job;
        auto sync = [=] {
            const int n = shape->currentData().toInt();
            const double full = af->value() / std::cos(3.14159265358979 / n), d = dia->value() > 0 ? dia->value() : stockD;
            const Tool *t = jp->tool(m_work.p.station);
            info->setText(QStringLiteral("Keskin köşe için Ø%1. %2").arg(full, 0, 'f', 2).arg(t ? QStringLiteral("Yüz ortada %1 mm bombeli.").arg(polygonBulge(af->value(), t->dia, n / 2, std::min(d, full)), 0, 'f', 3) : QString()));
        };
        connect(af, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
        connect(dia, qOverload<double>(&QDoubleSpinBox::valueChanged), this, sync);
        connect(shape, qOverload<int>(&QComboBox::currentIndexChanged), this, sync);
        sync();
        B->dbl(f, QStringLiteral("Başlangıç Z"), p.polyZ0, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitiş Z"), p.polyZ1, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Paso (yarıçapta)"), p.doc, 0.05, 10, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Güvenlik Mesafesi"), p.clearance, 0.5, 50, 2, QStringLiteral("mm"));
        B->check(f, QStringLiteral("Takım ters dönsün (Q-2)"), p.polyReverse, QStringLiteral("Kafa parçayla aynı yönde dönmeli. Boşta denemede ters dönüyorsa işaretleyin"));
        break;
    }
    case OpKind::KeySlot: {
        QDoubleSpinBox *bore = B->dbl(f, QStringLiteral("Delik Çapı"), p.keyBore, 4, 500, 3, QStringLiteral("mm"));
        QDoubleSpinBox *w = B->dbl(f, QStringLiteral("Kanal Genişliği"), p.keyWidth, 1, 60, 3, QStringLiteral("mm"), QStringLiteral("Kalemin genişliği ile aynı olmalı"));
        QDoubleSpinBox *t2 = B->dbl(f, QStringLiteral("Derinlik (delikten, t2)"), p.keyDepth, 0.1, 40, 3, QStringLiteral("mm"));
        auto *std6885 = new QPushButton(QStringLiteral("DIN 6885'ten al"));
        std6885->setToolTip(QStringLiteral("Delik çapına göre standart genişlik ve derinlik"));
        f->addRow(QString(), std6885);
        connect(std6885, &QPushButton::clicked, this, [bore, w, t2] {
            const KeySize s = keyForBore(bore->value());
            if (s.width > 0) { w->setValue(s.width); t2->setValue(s.depth); }
        });
        B->dbl(f, QStringLiteral("Başlangıç Z"), p.keyZ0, -2000, 100, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitiş Z"), p.keyZ1, -2000, 100, 3, QStringLiteral("mm"), QStringLiteral("Boydan boya kanalda parçanın arkasını 2 mm geçsin"));
        B->dbl(f, QStringLiteral("Vuruş Başına Dalma"), p.keyStep, 0.01, 0.5, 3, QStringLiteral("mm"));
        B->integer(f, QStringLiteral("Boş Vuruş"), p.springPasses, 0, 10);
        B->integer(f, QStringLiteral("Kanal Sayısı"), p.holeCount, 1, 60);
        B->dbl(f, QStringLiteral("Başlangıç Açısı (C)"), p.startAngle, -360, 360, 2, QStringLiteral("°"));
        B->dbl(f, QStringLiteral("Güvenlik Mesafesi"), p.clearance, 0.5, 50, 2, QStringLiteral("mm"));
        break;
    }
    case OpKind::ThreadOD: case OpKind::ThreadID: case OpKind::ThreadProfile: {
        QComboBox *stdC = nullptr, *sizeC = nullptr;
        if (k != OpKind::ThreadProfile) {
            stdC = B->combo(f, QStringLiteral("Standart"), p.threadStd, threadStdNames());
            sizeC = new QComboBox;
            sizeC->setMinimumWidth(130);
            f->addRow(QStringLiteral("Ölçü"), sizeC);
        }
        QDoubleSpinBox *pitchS = B->dbl(f, QStringLiteral("Adım (hatve)"), p.pitch, 0.2, 10, 4, QStringLiteral("mm"));
        QDoubleSpinBox *diaS = B->dbl(f, internal ? QStringLiteral("Diş Çapı (nominal, dip)") : QStringLiteral("Diş Çapı (nominal)"), p.threadDia, 1, 1000, 3, QStringLiteral("mm"));
        if (k == OpKind::ThreadProfile) {
            B->dbl(f, QStringLiteral("Bitişteki Çap (0 = silindirik)"), p.threadDia2, 0, 1000, 3, QStringLiteral("mm"), QStringLiteral("Konik diş: bitiş Z'deki nominal çap"));
            B->integer(f, QStringLiteral("Ağız Sayısı"), p.threadStarts, 1, 8);
            B->check(f, QStringLiteral("Yanaktan dalma"), p.flankInfeed, QStringLiteral("Her pasoda yanak açısı boyunca kayar (tek kenarla keser)"));
        }
        B->dbl(f, QStringLiteral("Başlangıç Z"), p.threadZ0, -2000, 100, 3, QStringLiteral("mm"));
        QDoubleSpinBox *z1S = B->dbl(f, QStringLiteral("Bitiş Z"), p.threadZ1, -2000, 100, 3, QStringLiteral("mm"));
        QDoubleSpinBox *taperS = nullptr;
        if (k != OpKind::ThreadProfile) taperS = B->dbl(f, QStringLiteral("Koniklik (çapta, 1:16 = 0,0625)"), p.threadTaper, 0, 1, 5, QString(), QStringLiteral("0: silindirik. Konik dişte diş çapı başlangıç Z'sindeki çaptır, G76'ya R yazılır"));
        QDoubleSpinBox *hS = B->dbl(f, QStringLiteral("Diş Yüksekliği (0 = ISO)"), p.threadDepth, 0, 10, 4, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("İlk Paso"), p.firstCut, 0.02, 2, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("En Küçük Paso"), p.minCut, 0.005, 1, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Bitirme Payı"), p.finishAllow, 0, 0.5, 3, QStringLiteral("mm"));
        B->integer(f, QStringLiteral("Boş Paso Sayısı"), p.springPasses, 0, 5);
        if (k != OpKind::ThreadProfile) B->dbl(f, QStringLiteral("Çıkış Pahı"), p.chamferOut, 0, 9.9, 1, QStringLiteral("x adım"));
        QSpinBox *angS = B->integer(f, QStringLiteral("Uç Açısı"), p.infeedAngle, 0, 80, QStringLiteral("°"));
        if (stdC) {
            auto *turnTo = new QLabel;
            turnTo->setWordWrap(true);
            f->addRow(internal ? QStringLiteral("Diş öncesi delik") : QStringLiteral("Diş öncesi çap"), turnTo);
            auto fill = [stdC, sizeC, internal] {
                const QSignalBlocker b(sizeC);
                sizeC->clear();
                for (const ThreadSpec &s : threadTable(ThreadStd(stdC->currentIndex()), internal)) sizeC->addItem(s.size);
                sizeC->setEnabled(sizeC->count() > 0);
            };
            auto note = [=] {
                const double h = hS->value() > 0 ? hS->value() : (internal ? 0.5413 : 0.6134) * pitchS->value();
                const double d = internal ? diaS->value() - 2 * h : diaS->value();
                turnTo->setText(QStringLiteral("Ø%1%2").arg(d, 0, 'f', 2).arg(taperS->value() > 0 ? QStringLiteral(" alında, 1:%1 konik işlenmiş olmalı").arg(1 / taperS->value(), 0, 'g', 4) : QString()));
            };
            auto pick = [=, &p] {
                const auto table = threadTable(ThreadStd(stdC->currentIndex()), internal);
                const int i = sizeC->currentIndex();
                if (i < 0 || i >= int(table.size())) return;
                const ThreadSpec &s = table[size_t(i)];
                pitchS->setValue(s.pitch); diaS->setValue(s.dia); hS->setValue(s.depth); angS->setValue(s.angle); taperS->setValue(s.taper);
                if (s.length > 0) z1S->setValue(p.threadZ0 - s.length);
            };
            fill();
            if (const int i = sizeC->findText(p.threadSize); i >= 0) sizeC->setCurrentIndex(i);
            connect(stdC, qOverload<int>(&QComboBox::currentIndexChanged), this, [=] {
                const double d = diaS->value();
                fill();
                // eldeki çapa en yakın ölçü
                const auto table = threadTable(ThreadStd(stdC->currentIndex()), internal);
                int best = -1;
                for (int i = 0; i < int(table.size()); ++i)
                    if (best < 0 || std::abs(table[size_t(i)].dia - d) < std::abs(table[size_t(best)].dia - d)) best = i;
                sizeC->setCurrentIndex(best);
                pick();
                if (stdC->currentIndex() == 0) taperS->setValue(0);
            });
            connect(sizeC, qOverload<int>(&QComboBox::currentIndexChanged), this, pick);
            for (QDoubleSpinBox *s : {pitchS, diaS, hS, taperS}) connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, note);
            note();
            B->apply.push_back([sizeC, &p] { p.threadSize = sizeC->currentText(); });
        }
        break;
    }
    case OpKind::Drill: case OpKind::CenterDrill:
        B->dbl(f, QStringLiteral("Derinlik (alından)"), p.depth, 0.1, 2000, 2, QStringLiteral("mm"));
        B->check(f, QStringLiteral("Derinlik tam çapta (uç konisi eklenir)"), p.fullDiaDepth);
        if (k == OpKind::Drill) {
            QComboBox *cyc = B->combo(f, QStringLiteral("Delme Çevrimi"), p.drillCycle,
                                      {QStringLiteral("G74 Gagalama (talaş kırma)"), QStringLiteral("G83 Gagalama (her pasoda dışarı)"),
                                       QStringLiteral("G83 Tek Dalış"), QStringLiteral("G81 Delme (tek dalış)"), QStringLiteral("G01 Açık Yol (çevrimsiz)")});
            cyc->setToolTip(QStringLiteral("G74: her pasoda 0.5 mm geri çekilip talaşı kırar.\n"
                                           "G83: her pasoda delikten R noktasına çıkar (derin delik, talaş boşaltma). Q = gagalama.\n"
                                           "G83 Tek Dalış: gagalamasız, dipte bekleme (P) yazılabilir.\n"
                                           "G81: tek dalışlı delme. Sonunda G80 ile çevrim kapatılır.\n"
                                           "Açık yol: G01 / G00 hareketleri."));
            QDoubleSpinBox *pk = B->dbl(f, QStringLiteral("Gagalama (Q, 0 = yok)"), p.peck, 0, 100, 2, QStringLiteral("mm"));
            auto syncC = [cyc, pk] { pk->setEnabled(cyc->currentIndex() <= 1 || cyc->currentIndex() == 4); };
            connect(cyc, qOverload<int>(&QComboBox::currentIndexChanged), this, syncC);
            syncC();
        }
        B->dbl(f, QStringLiteral("Dipte Bekleme"), p.dwell, 0, 10, 2, QStringLiteral("sn"));
        break;
    case OpKind::CDrillAxial: case OpKind::CDrillRadial:
        if (k == OpKind::CDrillAxial) B->dbl(f, QStringLiteral("Delik Daire Çapı (PCD)"), p.pcd, 0, 2000, 3, QStringLiteral("mm"));
        else B->dbl(f, QStringLiteral("Delik Z Konumu"), p.radialZ, -2000, 0, 3, QStringLiteral("mm"));
        B->integer(f, QStringLiteral("Delik Sayısı"), p.holeCount, 1, 360);
        B->dbl(f, QStringLiteral("Başlangıç Açısı (C)"), p.startAngle, -360, 360, 2, QStringLiteral("°"));
        B->dbl(f, QStringLiteral("Derinlik"), p.depth, 0.1, 500, 2, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Gagalama (0 = yok)"), p.peck, 0, 100, 2, QStringLiteral("mm"));
        break;
    case OpKind::Tap: case OpKind::CTapAxial: case OpKind::CTapRadial:
        if (k == OpKind::CTapAxial) B->dbl(f, QStringLiteral("Delik Daire Çapı (PCD)"), p.pcd, 0, 2000, 3, QStringLiteral("mm"));
        if (k == OpKind::CTapRadial) B->dbl(f, QStringLiteral("Delik Z Konumu"), p.radialZ, -2000, 0, 3, QStringLiteral("mm"));
        if (k != OpKind::Tap) {
            B->integer(f, QStringLiteral("Delik Sayısı"), p.holeCount, 1, 360);
            B->dbl(f, QStringLiteral("Başlangıç Açısı (C)"), p.startAngle, -360, 360, 2, QStringLiteral("°"));
        }
        B->dbl(f, QStringLiteral("Diş Adımı"), p.pitch, 0.1, 10, 3, QStringLiteral("mm"), QStringLiteral("Takımın adımı gelir. İlerleme buna göre yazılır"));
        B->dbl(f, QStringLiteral("Diş Boyu"), p.depth, 0.1, 500, 2, QStringLiteral("mm"), QStringLiteral("Kılavuz ucunun ineceği derinlik. Kör delikte dipten en az 2 adım önce bitmeli"));
        B->dbl(f, QStringLiteral("Güvenlik Mesafesi"), p.clearance, 1, 50, 2, QStringLiteral("mm"));
        break;
    case OpKind::CMillFace: case OpKind::CMillSide: {
        auto *uns = new QLabel(m_work.mill.valid()
                                   ? QStringLiteral("Unsur: Z%1 → Z%2 (%3)").arg(m_work.mill.zTop(), 0, 'f', 2).arg(m_work.mill.zBottom(), 0, 'f', 2)
                                         .arg(m_work.mill.type == 0 ? (m_work.mill.open ? QStringLiteral("alın konturu") : QStringLiteral("alın cebi")) : QStringLiteral("yan cep / kama kanalı"))
                                   : QStringLiteral("Unsur yok: Unsurlar adımında Unsur Bul, sonra freze unsurunu seçip bu işlemi ekleyin"));
        uns->setWordWrap(true);
        f->addRow(QStringLiteral("Geometri"), uns);
        if (k == OpKind::CMillSide)
            B->combo(f, QStringLiteral("Yöntem"), p.millSideMode,
                     {QStringLiteral("C bölüntülü, Z pasoları (fren takılı)"), QStringLiteral("G07.1 silindirik enterpolasyon")})
                ->setToolTip(QStringLiteral("C bölüntülü: her pasoda C sabit ve fren takılı, takım Z boyunca keser. Kama kanalında düz taban ve paralel duvarlar kesin çıkar "
                                            "(takım çapı = kanal eni ise tek paso).\nG07.1: C, Z ve X aynı anda (fren çözük), açılmış silindir üzerinde boşaltma. "
                                            "Eğri / helis kanallar için; düz tabanda kademe bırakabilir."));
        B->dbl(f, k == OpKind::CMillFace ? QStringLiteral("Paso (Z)") : QStringLiteral("Paso (X, yarıçap)"), p.millDoc, 0.05, 30, 2, QStringLiteral("mm"),
               QStringLiteral("Her pasoda alınan derinlik"));
        B->dbl(f, QStringLiteral("Yan Kayma"), p.millStepPct, 5, 100, 0, QStringLiteral("% çap"));
        B->dbl(f, QStringLiteral("Yan Pay"), p.millSideAllow, 0, 5, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Taban Payı"), p.millFloorAllow, 0, 5, 3, QStringLiteral("mm"));
        B->dbl(f, QStringLiteral("Dalma İlerlemesi"), p.millPlungePct, 5, 100, 0, QStringLiteral("%"));
        B->dbl(f, QStringLiteral("Güvenlik Mesafesi"), p.clearance, 0.5, 50, 2, QStringLiteral("mm"));
        break;
    }
    default: break;
    }
    // sağ sütun: yardım, resim, açıklama
    {
        auto *hh = new QHBoxLayout;
        auto *help = new QToolButton;
        help->setText(QStringLiteral("?"));
        help->setStyleSheet(QStringLiteral("QToolButton { font-size:16px; font-weight:bold; color:palette(text); border:none; border-radius:16px; background:palette(button); }"));
        help->setFixedSize(26, 26);
        help->setProperty("fcHelp", true);
        help->setToolTip(helpFor(k));
        hh->addWidget(help);
        hh->addStretch(1);
        right->addLayout(hh);
        auto *pic = new QLabel;
        pic->setPixmap(latheOpIcon(k, 96).pixmap(180, 160));
        pic->setProperty("fcPic", true);
        pic->setFixedSize(220, 170);
        pic->setAlignment(Qt::AlignCenter);
        pic->setStyleSheet(QStringLiteral("QLabel { background:white; border:1px solid palette(mid);border-radius:8px; }"));
        right->addWidget(pic);
        auto *helpText = new QLabel(helpFor(k));
        helpText->setWordWrap(true);
        helpText->setStyleSheet(QStringLiteral("color: palette(dark); font-size:11px;"));
        helpText->setVisible(false);
        right->addWidget(helpText);
        connect(help, &QToolButton::clicked, this, [helpText] { helpText->setVisible(!helpText->isVisible()); });
        right->addStretch(1);
    }
    auto *desc = new QLineEdit(p.comment);
    auto *name = new QLineEdit(m_work.name);
    name->setPlaceholderText(opKindName(k));
    {
        auto *df = newForm();
        df->addRow(QStringLiteral("İşlem Adı"), name);
        df->addRow(QStringLiteral("Açıklama"), desc);
        right->addLayout(df);
    }
    // ---- yalnız seçilen Z aralığı ----
    if (opHasZRange(k)) {
        gv->addWidget(sectionLine(QStringLiteral("Z aralığı")));
        auto *zf = newForm();
        gv->addLayout(zf);
        const double back = job.profile.valid() ? job.profile.zMin : job.stock.faceAllow - job.stock.length;
        if (!p.zRange && p.zrTo < back) p.zrTo = back;
        auto *on = B->checkL(zf, QStringLiteral("Yalnız Seçilen Aralığı İşle"), p.zRange,
                             QStringLiteral("Kapalı: unsurun tamamı işlenir. Açık: takım yolu ve NC kod yalnız Başlangıç Z ile Bitiş Z arasında çıkar.\n"
                                            "Aralığın dışında kalan malzemeye girilmez."));
        auto *len = new QDoubleSpinBox;
        len->setRange(0.1, 2000);
        len->setDecimals(3);
        len->setSuffix(QStringLiteral(" mm"));
        len->setToolTip(QStringLiteral("İşlenecek boy. Değişince Bitiş Z ona göre yazılır"));
        auto *za = B->dbl(zf, QStringLiteral("Başlangıç Z"), p.zrFrom, -2000, 100, 3, QStringLiteral("mm"), QStringLiteral("Aralığın alın tarafı. 0: alından başlar"));
        zf->addRow(QStringLiteral("İşlenecek Boy"), len);
        auto *zb = B->dbl(zf, QStringLiteral("Bitiş Z"), p.zrTo, -2000, 100, 3, QStringLiteral("mm"), QStringLiteral("Aralığın ayna tarafı"));
        for (QDoubleSpinBox *s : {za, len, zb}) s->setSingleStep(1);
        auto *pic = new ZRangePicture(job, internal);
        gv->addWidget(pic);
        len->setValue(za->value() - zb->value());
        // Başlangıç ya da boy değişince bitiş, bitiş değişince boy güncellenir
        auto setAll = [za, len, zb, pic](double a, double b) {
            const QSignalBlocker b1(za), b2(len), b3(zb);
            za->setValue(a);
            zb->setValue(b);
            len->setValue(a - b);
            pic->setRange(a, b);
        };
        connect(za, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [=](double a) { setAll(a, a - len->value()); });
        connect(len, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [=](double l) { setAll(za->value(), za->value() - l); });
        connect(zb, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [=](double b) { setAll(za->value(), std::min(b, za->value() - 0.1)); });
        pic->changed = setAll;
        setAll(p.zrFrom, std::min(p.zrTo, p.zrFrom - 0.1));
        const QList<QWidget *> parts{za, len, zb, pic};
        auto sync = [on, parts] { for (QWidget *w : parts) w->setVisible(on->isChecked()); };
        connect(on, &QCheckBox::toggled, pic, sync);
        for (QWidget *w : parts) if (!p.zRange) w->hide();
    }
    // ---- İlerleme ----
    gv->addWidget(sectionLine(QStringLiteral("İlerleme")));
    auto *low = new QHBoxLayout;
    gv->addLayout(low);
    auto *fl = newForm(), *fr = newForm();
    low->addLayout(fl, 1);
    low->addLayout(fr, 1);
    if (k == OpKind::FinishOD || k == OpKind::FinishID) {
        auto *c = B->combo(fl, QStringLiteral("Radyus Telafisi"), p.compMode,
                           {QStringLiteral("Telafi (CAM)"), QStringLiteral("Kontrol (G41 / G42)"), QStringLiteral("Kapalı")});
        c->setToolTip(QStringLiteral("Telafi: uç radyusu yolda hesaplanır (ofset R=0, T=0).\nKontrol: parça profili G41/G42 ile yazılır (ofsette R ve T=3 dış / T=2 iç girilmeli).\nKapalı: parça profili telafisiz yazılır."));
    }
    if (k == OpKind::KeySlot) {
        B->dbl(fl, QStringLiteral("Vuruş Hızı (mm/dk)"), p.liveFeed, 100, 15000, 0);
    } else if (live) {
        B->integer(fl, QStringLiteral("Tahrikli Devir"), p.liveRpm, 1, 12000, QStringLiteral("dev/dk"));
        if (!isTap(k)) B->dbl(fl, QStringLiteral("İlerleme (mm/dk)"), p.liveFeed, 1, 5000, 1);
    } else if (!isThreadKind(k) && !isTap(k)) {
        B->dbl(fl, QStringLiteral("İlerleme (mm/tur)"), p.feed, 0.005, 2, 3);
    }
    B->check(fl, QStringLiteral("Soğutma (M08)"), p.coolant);
    if (opHasSpeedWave(k))
        B->check(fl, QStringLiteral("Devri dalgalandır (M180)"), p.speedWave,
                 QStringLiteral("Titreşim (tırlama) olan yerde devir sürekli az az değişir, ses kesilir. Oran ve süre tezgahın parametresindedir.\nTezgahta denenmedi: önce Tezgah Denemeleri'ndeki programı çalıştırın."));
    if (!live) {
        // devir tek yerde: G97 sabit devir (G50 / G96 yazılmaz). Eski kayıtlarda kesme hızından hesaplanan devir buraya alınır
        const double refD = rpmRefDia(m_work, job);
        if (p.css || (fixedRpm && !p.rpmDirect)) {
            p.rpm = rpmFromVc(p.vc, refD, 4000);
            p.css = false;
        }
        p.rpmDirect = true;
        auto *rpm = B->integer(fr, QStringLiteral("Devir (G97)"), p.rpm, 1, 10000, QStringLiteral("dev/dk"));
        rpm->setToolTip(QStringLiteral("NC: G97 S%1 (G50 / G96 kullanılmaz). Tezgah ayarındaki iş mili en yüksek devri aşılmaz.\n"
                                       "Ø%2 mm için %3 m/dk kesme hızı").arg(p.rpm).arg(refD, 0, 'f', 1).arg(p.vc, 0, 'f', 0));
        auto *vcL = new QLabel;
        vcL->setStyleSheet(QStringLiteral("color: palette(dark);"));
        auto showVc = [vcL, refD](int n) { vcL->setText(QStringLiteral("≈ %1 m/dk (Ø%2)").arg(3.14159265358979 * refD * n / 1000.0, 0, 'f', 0).arg(refD, 0, 'f', 1)); };
        showVc(p.rpm);
        connect(rpm, qOverload<int>(&QSpinBox::valueChanged), this, showVc);
        fr->addRow(QString(), vcL);
        if (const Tool *ct = job.tool(p.station))
            if (const opmem::CutRecord *r = opmem::findCut(QStringLiteral("torna"), opmem::toolKey(*ct), job.material, int(k)))
                markOwnCut(rpm, nullptr, std::abs(r->vc - p.vc) < 1.5);
        B->apply.push_back([rpm, refD, &p] { p.vc = std::round(3.14159265358979 * refD * rpm->value() / 1000.0); });
    }
    tabs->addTab(OpForm::page(OpForm::take(gen), true), QStringLiteral("Kesme"));

    // ================= Yaklaşma / Bağlantı =================
    auto *ap = new QWidget;
    auto *av = new QVBoxLayout(ap);
    auto *atop = new QHBoxLayout;
    av->addLayout(atop);
    auto *af = newForm();
    atop->addLayout(af, 1);
    if (isProfileTurn(k)) {
        auto *grp = new QWidget;
        auto *gl = new QVBoxLayout(grp);
        gl->setContentsMargins(0, 0, 0, 0);
        gl->setSpacing(2);
        const QStringList types = {QStringLiteral("İlerleme Hızında"), QStringLiteral("Boşta Güvenli"), QStringLiteral("Boşta Direk"), QStringLiteral("Yüksek Hızda Direk")};
        auto *bg = new QButtonGroup(grp);
        for (int i = 0; i < types.size(); ++i) {
            auto *r = new QRadioButton(types[i]);
            bg->addButton(r, i);
            gl->addWidget(r);
            if (i == p.approachType) r->setChecked(true);
        }
        af->addRow(QStringLiteral("Yaklaşma Tipi"), grp);
        B->apply.push_back([bg, &p] { p.approachType = std::max(0, bg->checkedId()); });
    }
    if (!isThreadKind(k) && !live && !isTap(k)) {
        B->dbl(af, QStringLiteral("Dalma İlerlemesi Yüzdesi"), p.plungePct, 1, 1000, 0, QStringLiteral("%"), QStringLiteral("Malzemeye dalan (X'te inen) hareketlerde ilerleme yüzdesi"));
    }
    QCheckBox *sameAsDoc = nullptr;
    if (isProfileTurn(k)) sameAsDoc = B->checkL(af, QStringLiteral("Yaklaşma Yarıçapı Kesme\nDerinliği ile Aynı"), p.leadRadiusAsDoc);
    {
        auto *pic = new ApproachPicture(internal);
        pic->setProperty("fcPic", true);
        auto *pv = new QVBoxLayout;
        pv->addWidget(pic);
        pv->addStretch(1);
        atop->addLayout(pv);
    }
    auto twoCol = [&](const QString &title) {
        av->addWidget(sectionLine(title));
        auto *h = new QHBoxLayout;
        av->addLayout(h);
        auto *l = newForm(), *r = newForm();
        h->addLayout(l, 1);
        h->addLayout(r, 1);
        return std::make_pair(l, r);
    };
    if (isProfileTurn(k)) {
        auto g = twoCol(QStringLiteral("Giriş"));
        B->dbl(g.first, QStringLiteral("Açı"), p.leadInAngle, 0, 180, 1, QStringLiteral("°"), QStringLiteral("90: profile dik girer, 0: profil yönünde"));
        B->dbl(g.first, QStringLiteral("Uzunluk"), p.leadInLen, 0, 50, 2, QStringLiteral("mm"));
        auto *rin = B->dbl(g.second, QStringLiteral("Yaklaşma Yarıçapı"), p.leadInRadius, 0, 50, 2, QStringLiteral("mm"), QStringLiteral("Profile teğet yay ile gir"));
        if (sameAsDoc) {
            auto s = [sameAsDoc, rin] { rin->setEnabled(!sameAsDoc->isChecked()); };
            connect(sameAsDoc, &QCheckBox::toggled, this, s);
            s();
        }
        auto c = twoCol(QStringLiteral("Çıkış"));
        B->dbl(c.first, QStringLiteral("Açı"), p.leadOutAngle, 0, 180, 1, QStringLiteral("°"), QStringLiteral("0: profil yönünde, 90: profilden dik uzaklaşır"));
        B->dbl(c.first, QStringLiteral("Uzunluk"), p.leadOutLen, 0, 50, 2, QStringLiteral("mm"), QStringLiteral("0: çıkış hareketi yok"));
        B->dbl(c.second, QStringLiteral("Yaklaşma Yarıçapı"), p.leadOutRadius, 0, 50, 2, QStringLiteral("mm"));    } else if (opHasSimpleLeads(k)) {
        auto g = twoCol(QStringLiteral("Giriş"));
        B->dbl(g.first, QStringLiteral("Açı"), p.leadInAngle, 0, 180, 1, QStringLiteral("°"), QStringLiteral("90: hava tarafından dik girer, 0: kesim yönünde"));
        B->dbl(g.first, QStringLiteral("Uzunluk"), p.leadInLen, 0, 50, 2, QStringLiteral("mm"), QStringLiteral("İlk kesime ilerlemede bu uzunlukta girer (0: giriş yok)"));
        auto c = twoCol(QStringLiteral("Çıkış"));
        B->dbl(c.first, QStringLiteral("Açı"), p.leadOutAngle, 0, 180, 1, QStringLiteral("°"), QStringLiteral("0: kesim yönünde, 90: dik uzaklaşır"));
        B->dbl(c.first, QStringLiteral("Uzunluk"), p.leadOutLen, 0, 50, 2, QStringLiteral("mm"), QStringLiteral("Son kesimden ilerlemede bu uzunlukta çıkar (0: çıkış yok)"));
    }
    if (turning) {
        auto g = twoCol(QStringLiteral("Geri Çekilme"));
        B->dbl(g.first, QStringLiteral("Geri Çekilme Açısı"), p.retractAngle, 5, 90, 1, QStringLiteral("°"), QStringLiteral("Paso sonunda geri çekilme açısı (Z eksenine göre)"));
        B->dbl(g.second, QStringLiteral("Geri Çekilme Mesafesi"), p.retract, 0.1, 10, 2, QStringLiteral("mm"));
    }
    if (isProfileTurn(k)) {
        auto g = twoCol(QStringLiteral("Profil Uzat"));
        auto *c1 = B->checkL(g.first, QStringLiteral("Kütükten Başlangıç"), p.extStartStock);
        auto *c2 = B->checkL(g.first, QStringLiteral("Kütükten Bitiş"), p.extEndStock);
        auto *s1 = B->dbl(g.second, QStringLiteral("Başlangıç"), p.extStart, 0, 100, 2, QStringLiteral("mm"), QStringLiteral("Profil alından bu kadar önce başlar"));
        auto *s2 = B->dbl(g.second, QStringLiteral("Bitiş"), p.extEnd, 0, 100, 2, QStringLiteral("mm"), QStringLiteral("Profil sonunda radyal olarak bu kadar uzatılır"));
        auto s = [c1, c2, s1, s2] { s1->setEnabled(!c1->isChecked()); s2->setEnabled(!c2->isChecked()); };
        connect(c1, &QCheckBox::toggled, this, s);
        connect(c2, &QCheckBox::toggled, this, s);
        s();
    }
    {
        auto g = twoCol(QStringLiteral("Bağlantılar"));
        if (turning) {
            auto *grp = new QWidget;
            auto *gl = new QVBoxLayout(grp);
            gl->setContentsMargins(0, 0, 0, 0);
            gl->setSpacing(2);
            auto *bg = new QButtonGroup(grp);
            const QStringList types = {QStringLiteral("İlerleme"), QStringLiteral("Boşta")};
            for (int i = 0; i < 2; ++i) {
                auto *r = new QRadioButton(types[i]);
                bg->addButton(r, i);
                gl->addWidget(r);
                if (i == p.linkType) r->setChecked(true);
            }
            g.first->addRow(QStringLiteral("Bağlantı Tipi"), grp);
            B->apply.push_back([bg, &p] { p.linkType = std::max(0, bg->checkedId()); });
        }
        B->dbl(g.second, QStringLiteral("Güvenlik Mesafesi"), p.clearance, 0.2, 50, 2, QStringLiteral("mm"));
    }
    tabs->addTab(OpForm::page(OpForm::take(ap), false), QStringLiteral("Yaklaşma"));

    // ================= Kontrol =================
    auto *ct = new QWidget;
    auto *ch = new QHBoxLayout(ct);
    auto *cf = newForm();
    ch->addLayout(cf, 1);
    if (isProfileTurn(k) && !isRoughTurn(k))
        B->checkL(cf, QStringLiteral("Terskesimleri Yoksay"), p.ignoreUndercuts,
                  QStringLiteral("İşaretli: geriye doğru inen bölgeler (ters kesim) işlenmez. İşaretsiz: ters kesimler de işlenir"));
    if (isProfileTurn(k))
        B->checkL(cf, QStringLiteral("Takım Açısına Göre İşle"), p.toolAngleLimit,
                  QStringLiteral("Takım (uç ve tutucu) açısının inemediği yere (alt kesim) girilmez; işaretsizse profil tam izlenir"));
    if (isGrooveKind(k))
        B->dbl(cf, QStringLiteral("Takım Genişliğini Değiştir"), p.toolWidthOverride, 0, 50, 3, QStringLiteral("mm"), QStringLiteral("0 = takımdaki genişlik"));
    if (isRoughTurn(k) || k == OpKind::StraightTurn) {
        auto *c = B->combo(cf, QStringLiteral("Kesim Yönü"), p.cutDir,
                           {QStringLiteral("Otomatik"), QStringLiteral("Boyuna (-Z)"), internal ? QStringLiteral("Alından (+X, delikten dışa)") : QStringLiteral("Alından (-X)")});
        c->setToolTip(internal ? QStringLiteral("Otomatik: boyuna (Z) keser.\nAlından: her Z seviyesinde ön delikten profile kadar X yönünde keser")
                               : QStringLiteral("Otomatik: radyal derinlik boydan çok büyükse alından keser (G72)"));
    }
    if (isRoughTurn(k) || k == OpKind::FinishOD || k == OpKind::FinishID) {
        auto *b = editButton();
        cf->addRow(QStringLiteral("Gelişmiş Seçenekler"), b);
        connect(b, &QPushButton::clicked, this, [this, &p, k] {
            editSub(this, QStringLiteral("Gelişmiş Seçenekler"), [&p, k](QFormLayout *sf, Binder *sb) {
                if (isRoughTurn(k)) {
                    sb->dbl(sf, QStringLiteral("En kısa paso boyu"), p.minCutLen, 0, 100, 2, QStringLiteral("mm"), QStringLiteral("Bundan kısa kaba pasolar atlanır"));
                    sb->dbl(sf, QStringLiteral("Son paso derinliği (0 = eşit)"), p.lastDoc, 0, 10, 2, QStringLiteral("mm"), QStringLiteral("Son kaba paso bu derinlikte (ince) alınır"));
                }
                if (k == OpKind::FinishOD || k == OpKind::FinishID)
                    sb->integer(sf, QStringLiteral("Bitirme paso sayısı"), p.finishPasses, 1, 5);
            });
        });
    }
    {
    }
    if (cf->rowCount() == 0) cf->addRow(new QLabel(QStringLiteral("Bu işlemde ek kontrol ayarı yok.")));
    {
        auto *pv = new QVBoxLayout;
        auto *pic = new DirectionPicture;
        pic->setProperty("fcPic", true);
        pv->addWidget(pic);
        pv->addStretch(1);
        ch->addLayout(pv);
    }
    tabs->addTab(OpForm::page(OpForm::take(ct), false), QStringLiteral("Kontrol"));

    // ================= Çubuk Çekme (Kesme) =================
    if (k == OpKind::Part) {
        auto *bw = new QWidget;
        auto *bv = new QVBoxLayout(bw);
        auto *bf = newForm();
        auto *on = B->checkL(bf, QStringLiteral("Çubuğu Kater ile Çek (seri)"), p.barPull,
                             QStringLiteral("Kater parçanın arkasına girer, ayna durup açılır, kater çubuğu çeker, ayna kapanır ve kesme biter. Program WHILE ile adet kadar döner."));
        bv->addLayout(bf);
        auto *cf1 = newForm();
        B->integer(cf1, QStringLiteral("Adet"), p.pullCount, 1, 9999);
        B->dbl(cf1, QStringLiteral("Giriş Derinliği"), p.pullDepth, 0.5, 20, 2, QStringLiteral("mm"), QStringLiteral("Çekmeden önce katerin parçaya girdiği derinlik (parçanın arka çapından, tek taraf)"));
        B->dbl(cf1, QStringLiteral("Çekme Z (yeni çubuk alnı)"), p.pullZ, -5, 20, 2, QStringLiteral("mm"), QStringLiteral("Kesme bitince çubuğun alnı bu Z'de kalır: sonraki parçanın alın payı"));
        B->checkL(cf1, QStringLiteral("Son Parçada da Çek"), p.pullLast,
                  QStringLiteral("İşaretsiz: son parça çekilmeden kesilir. İşaretli: çubuk sonraki partiye hazır kalır, çubuk boyunun yettiğinden emin olun"));
        auto *cnt = B->checkL(cf1, QStringLiteral("Tezgah Ekranındaki Sayaçta Say"), p.pullCounter,
                              QStringLiteral("Her parça bitince tezgahın parça sayacı (#3901) bir artar, istenen adet (#3902) Adet'e eşitlenir. Program başında sayaç sıfırlanır."));
        auto *m30 = B->checkL(cf1, QStringLiteral("M30 da Sayacı Artırıyor"), p.pullM30Counts,
                              QStringLiteral("Fanuc'ta normali budur (parametre 6700 bit 0 = 0). İşaretliyse son parçayı M30 sayar, çift sayılmaz. "
                                             "Parti sonunda sayaç bir eksik kalıyorsa işareti kaldırın."));
        bv->addLayout(cf1);
        bv->addWidget(sectionLine(QStringLiteral("Beklemeler (0 = G04 yazılmaz)")));
        auto *cf2 = newForm();
        const QString sn = QStringLiteral("sn");
        B->dbl(cf2, QStringLiteral("Ayna Durunca (M05)"), p.pullDwellStop, 0, 30, 1, sn);
        B->dbl(cf2, QStringLiteral("Ayna Açınca"), p.pullDwellOpen, 0, 30, 1, sn);
        B->dbl(cf2, QStringLiteral("Ayna Kapatınca"), p.pullDwellClose, 0, 30, 1, sn);
        B->dbl(cf2, QStringLiteral("Devir Verince"), p.pullDwellStart, 0, 30, 1, sn);
        for (int r = 0; r < cf2->rowCount(); ++r)
            if (auto *d = qobject_cast<QDoubleSpinBox *>(cf2->itemAt(r, QFormLayout::FieldRole)->widget())) d->setSingleStep(0.5);
        // Çubuk çekme kapalıyken ayarları soluk durur; M30 ayarı ayrıca sayaca bağlı
        QList<QWidget *> fields;
        for (QFormLayout *f : {cf1, cf2})
            for (int r = 0; r < f->rowCount(); ++r) fields << f->itemAt(r, QFormLayout::FieldRole)->widget();
        auto sync = [fields, on, cnt, m30] {
            for (QWidget *w : fields) w->setEnabled(on->isChecked() && (w != m30 || cnt->isChecked()));
        };
        bv->addLayout(cf2);
        auto *nt = new QLabel(QStringLiteral("Beklemeyi yalnız tezgah M05 / ayna kodu bitmeden alt satıra geçmiyorsa 0 yapın: ayna açılmadan çekmek kateri kırar, "
                                             "sıkmadan devir vermek çubuğu fırlatır.\nAyna aç / kapa kodları (M11 / M10) Tezgah / Post Ayarları'ndadır. Kesme programın son işlemi olmalı."));
        nt->setWordWrap(true);
        nt->setStyleSheet(QStringLiteral("color: palette(dark);"));
        bv->addWidget(nt);
        connect(on, &QCheckBox::toggled, m30, sync);
        connect(cnt, &QCheckBox::toggled, m30, sync);
        sync();
        tabs->addTab(OpForm::page(OpForm::take(bw), false), QStringLiteral("Çubuk Çekme"));
    }
    (void)hole;
    (void)faceGroove;

    // ---- alt şerit ----
    auto *foot = new QFrame;
    foot->setObjectName(QStringLiteral("fcBottom"));
    foot->setStyleSheet(dialogFootStyle());
    auto *fh = new QHBoxLayout(foot);
    fh->setContentsMargins(12, 8, 12, 8);
    auto *q = new QToolButton;
    q->setText(QStringLiteral("?"));
    q->setObjectName(QStringLiteral("help"));
    q->setToolTip(helpFor(k));
    fh->addWidget(q);
    fh->addStretch(1);
    auto *ok = new QPushButton(QStringLiteral("TAMAM"));
    ok->setObjectName(QStringLiteral("ok"));
    ok->setDefault(true);
    auto *cancel = new QPushButton(QStringLiteral("İptal"));
    cancel->setObjectName(QStringLiteral("cancel"));
    fh->addWidget(ok);
    fh->addWidget(cancel);
    const Tool *tl = job.tool(op.p.station);
    auto *shell = new OpShell(latheOpIcon(op.kind, 64), opKindName(op.kind),
                              tl ? QStringLiteral("%1  %2").arg(tl->tCode(), tl->name) : QStringLiteral("T%1 (programda yok)").arg(op.p.station), tabs, nullptr, foot, this);
    shell->build({});
    v->addWidget(shell);
    dialogundo::keep(this, &m_work, [this] { return QJsonDocument(m_work.toJson()).toJson(QJsonDocument::Compact); });  // "Düzenle..." pencereleri
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, [this, B, name, desc] {
        B->run();
        m_work.name = name->text().trimmed();
        m_work.p.comment = desc->text().trimmed();
        m_work.dirty = true;
        m_op = m_work;
        accept();
    });
    connect(this, &QObject::destroyed, [B] { delete B; });
    resize(800, 740);
}

// ============================================================================
// Takım penceresi
// ============================================================================

namespace {
class ToolPicture : public LatheToolPreview {
public:
    explicit ToolPicture(const Tool *t, QWidget *parent = nullptr) : LatheToolPreview(parent) { setTool(t); setMinimumSize(220, 220); }
};
}  // namespace


LatheToolDialog::LatheToolDialog(Tool &tool, QWidget *parent, bool libraryMode, const std::map<int, QString> *program, int current)
    : QDialog(parent), m_tool(tool), m_work(tool) {
    setWindowTitle(libraryMode ? QStringLiteral("Torna Takımı (Takım Deposu)") : QStringLiteral("Torna Takımı"));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto *titleL = new QLabel(QStringLiteral("Torna Takımı"));
    titleL->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: bold; padding: 8px 12px 6px 12px;"));
    v->addWidget(titleL);
    auto *tabs = new QTabWidget;
    tabs->setDocumentMode(true);
    auto *tw = new QWidget;
    auto *twl = new QVBoxLayout(tw);
    twl->setContentsMargins(10, 4, 10, 6);
    twl->addWidget(tabs);
    v->addWidget(tw, 1);

    auto dbl = [](double val, double lo, double hi, int dec, const QString &suf = QString()) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi); s->setDecimals(dec); s->setValue(val);
        if (!suf.isEmpty()) s->setSuffix(QStringLiteral(" ") + suf);
        s->setMinimumWidth(150);
        return s;
    };
    // ---------------- Genel ----------------
    auto *gen = new QWidget;
    auto *gv = new QVBoxLayout(gen);
    auto *top = new QHBoxLayout;
    gv->addLayout(top);
    auto *f1 = newForm(), *f2 = newForm();
    top->addLayout(f1, 1);
    top->addLayout(f2, 1);
    auto *libName = new QLineEdit(m_work.library.isEmpty() ? m_work.holder + QStringLiteral(" ") + m_work.name : m_work.library);
    libName->setReadOnly(true);
    libName->setMinimumWidth(220);
    auto *find = new QPushButton(QStringLiteral("Bul..."));
    find->setToolTip(QStringLiteral("Takım deposundan takım seç (geometri buraya kopyalanır, Takım No ve Ofset kalır)"));
    {
        auto *h = new QHBoxLayout;
        h->addWidget(libName, 1);
        h->addWidget(find);
        f1->addRow(QStringLiteral("Takım deposu"), h);
    }
    auto *clamp = new QLineEdit(m_work.clampDesc);
    f1->addRow(QStringLiteral("Bağlama Tanımı"), clamp);
    auto *fromModel = new QCheckBox;
    fromModel->setEnabled(false);
    fromModel->setToolTip(QStringLiteral("Takım geometrisi bu pencereden girilir"));
    f2->addRow(QStringLiteral("Modelden Al"), fromModel);
    auto *st = new QSpinBox; st->setRange(1, 99); st->setValue(m_work.station);
    auto *of = new QSpinBox; of->setRange(0, 99); of->setValue(m_work.offset); of->setSpecialValueText(QStringLiteral("0 (Takım No ile aynı)"));
    st->setMinimumWidth(150);
    of->setMinimumWidth(150);
    f1->addRow(QStringLiteral("Takım No"), st);
    f2->addRow(QStringLiteral("Ofset"), of);
    if (libraryMode) {  // depo takımının T numarası yoktur
        f1->setRowVisible(st, false);
        f2->setRowVisible(of, false);
    }
    auto *stNote = new QLabel;
    stNote->setWordWrap(true);
    stNote->setMinimumWidth(190);
    if (program) {  // Takım No boş açılır, kullanıcı yazar
        m_work.station = current;
        if (current <= 0) m_work.offset = 0;
        st->setRange(0, 99);
        st->setSpecialValueText(QStringLiteral(" "));
        st->setValue(current);
        of->setValue(m_work.offset);
        f1->addRow(QString(), stNote);
        QTimer::singleShot(0, st, [st] { st->setFocus(Qt::OtherFocusReason); st->selectAll(); });
    } else {
        stNote->hide();
        stNote->setParent(this);
    }
    const std::map<int, QString> usedT = program ? *program : std::map<int, QString>();
    const bool programMode = program != nullptr;
    auto *grp = new QLineEdit(m_work.groupCode);
    auto *code = new QLineEdit(m_work.codeNo);
    f1->addRow(QStringLiteral("Grup Kodu"), grp);
    f2->addRow(QStringLiteral("Kod No"), code);
    auto *name = new QLineEdit(m_work.name);
    f1->addRow(QStringLiteral("Açıklama"), name);
    auto *cl = new QComboBox; cl->addItems({QStringLiteral("Yok"), QStringLiteral("+X"), QStringLiteral("-X")}); cl->setCurrentIndex(std::clamp(m_work.centerline, 0, 2));
    f2->addRow(QStringLiteral("Merkezçizgisi Yönü"), cl);

    gv->addWidget(sectionLine(QStringLiteral("Tanım Gir")));
    auto *mid = new QHBoxLayout;
    gv->addLayout(mid);
    auto *m1 = newForm(), *m2 = newForm(), *m3 = newForm();
    mid->addLayout(m1, 1);
    mid->addLayout(m2, 1);
    mid->addLayout(m3, 1);
    const QString shapes = QStringLiteral("CDVWTSR");
    auto *shape = new QComboBox;
    for (QChar c : shapes) shape->addItem(lathe::shapeName(c));
    shape->setCurrentIndex(std::max(0, int(shapes.indexOf(m_work.shape))));
    m1->addRow(QStringLiteral("Sembol"), shape);
    auto *icAuto = new QCheckBox(QStringLiteral("otomatik"));
    icAuto->setChecked(m_work.ic <= 0);
    auto *ic = dbl(m_work.icDia(), 0, 100, 3);
    {
        auto *h = new QHBoxLayout;
        h->addWidget(ic);
        h->addWidget(icAuto);
        m1->addRow(QStringLiteral("İç Teğet Çember"), h);
    }
    auto *rn = dbl(m_work.noseR, 0, 25, 3);
    m1->addRow(QStringLiteral("Uç Radyusu"), rn);
    auto *epsL = new QLineEdit;
    epsL->setReadOnly(true);
    m2->addRow(QStringLiteral("Uç Açısı"), epsL);
    auto *descL = new QLineEdit;
    descL->setReadOnly(true);
    descL->setToolTip(QStringLiteral("Kopyalamada takımın inebileceği en büyük açı (uç ve kenar açısından)"));
    m2->addRow(QStringLiteral("Bitiş Açısı"), descL);
    auto *units = new QComboBox; units->addItems({QStringLiteral("Milimetre"), QStringLiteral("İnç")});
    m2->addRow(QStringLiteral("Birimler"), units);
    auto *edge = dbl(m_work.edgeLen, 0, 100, 3);
    m3->addRow(QStringLiteral("Kenar Uzunluğu"), edge);
    auto *kap = dbl(m_work.kappa, 30, 120, 1);
    m3->addRow(QStringLiteral("Kenar Açısı"), kap);
    auto *iso = new QLineEdit(m_work.insert);
    iso->setToolTip(QStringLiteral("ISO uç kodu, ör. CNMG 120408 / DCMT 11T304: Uygula ile sembol, kenar uzunluğu ve radyus doldurulur"));
    auto *isoApply = new QPushButton(QStringLiteral("Uygula"));
    {
        auto *h = new QHBoxLayout;
        h->addWidget(iso, 1);
        h->addWidget(isoApply);
        m3->addRow(QStringLiteral("ISO Uç Kodu"), h);
    }
    gv->addWidget(sectionLine(QStringLiteral("Takım Tanımı")));
    auto *bot = new QHBoxLayout;
    gv->addLayout(bot);
    auto *b1 = newForm(), *b2 = newForm(), *b3 = newForm();
    bot->addLayout(b1, 1);
    bot->addLayout(b2, 1);
    bot->addLayout(b3, 1);
    auto *flip = new QCheckBox; flip->setChecked(m_work.flipped);
    b1->addRow(QStringLiteral("Ters Tutucu için Döndür"), flip);
    auto *feedType = new QComboBox; feedType->addItems({QStringLiteral("Turda"), QStringLiteral("Dakikada")}); feedType->setCurrentIndex(m_work.feedPerMin ? 1 : 0);
    b1->addRow(QStringLiteral("İlerleme Tipi"), feedType);
    auto *oAng = dbl(m_work.orientAngle, -180, 180, 1, QStringLiteral("°"));
    b1->addRow(QStringLiteral("Açı"), oAng);
    auto *orientBox = new QWidget;
    auto *ol = new QVBoxLayout(orientBox);
    ol->setContentsMargins(0, 0, 0, 0);
    ol->setSpacing(1);
    auto *og = new QButtonGroup(orientBox);
    const QStringList orients = {QStringLiteral("Radyal"), QStringLiteral("Eksenel"), QStringLiteral("Ters Eksenel"), QStringLiteral("Açı"), QStringLiteral("Ters Radyal")};
    // EdgeCAM sırası: Eksenel, Radyal, Ters Eksenel, Açı, Ters Radyal
    for (int idx : {1, 0, 2, 3, 4}) {
        auto *r = new QRadioButton(orients[idx]);
        og->addButton(r, idx);
        ol->addWidget(r);
        if (idx == m_work.orient) r->setChecked(true);
    }
    b2->addRow(QStringLiteral("Oryantasyon"), orientBox);
    auto *hand = new QComboBox; hand->addItems({QStringLiteral("Sol"), QStringLiteral("Sağ")}); hand->setCurrentIndex(m_work.handRight ? 1 : 0);
    b3->addRow(QStringLiteral("Takım Yönü"), hand);
    gv->addStretch(1);
    auto *loadInfo = new QLabel;
    loadInfo->setWordWrap(true);
    b3->addRow(QStringLiteral("NC kodu"), loadInfo);
    tabs->addTab(OpForm::page(OpForm::take(gen), false), QStringLiteral("Genel"));

    // ---------------- Diğer ----------------
    auto *oth = new QWidget;
    auto *oh = new QHBoxLayout(oth);
    auto *of1 = newForm();
    oh->addLayout(of1, 1);
    auto *kind = new QComboBox; kind->addItems(toolKindNames()); kind->setCurrentIndex(int(m_work.kind));
    of1->addRow(QStringLiteral("Takım Tipi"), kind);
    auto *holder = new QLineEdit(m_work.holder);
    auto *fromCode = new QPushButton(QStringLiteral("Koddan"));
    fromCode->setToolTip(QStringLiteral("Tutucu kodundan (PCLNR 2525M12, S20S-SCLCR09, SIR 0016M11 ...) sap ölçülerini doldur"));
    {
        auto *h = new QHBoxLayout;
        h->addWidget(holder, 1);
        h->addWidget(fromCode);
        of1->addRow(QStringLiteral("Tutucu"), h);
    }
    // Tutucu geometrisi: SL 2500M dış kalemler 25x25 kare, iç kalemler yuvarlak saplı bara
    auto *shankT = new QComboBox; shankT->addItems({QStringLiteral("Kare sap (h x b)"), QStringLiteral("Yuvarlak sap (Ø)")});
    shankT->setCurrentIndex(m_work.roundShank ? 1 : 0);
    of1->addRow(QStringLiteral("Sap Tipi"), shankT);
    auto *shB = dbl(m_work.shankB, 4, 100, 2);
    auto *shH = dbl(m_work.shankH, 4, 100, 2);
    of1->addRow(QStringLiteral("Sap yüksekliği h"), shH);
    of1->addRow(QStringLiteral("Sap genişliği b / Ø"), shB);
    auto *hL = dbl(m_work.holderL, 20, 600, 1);
    hL->setToolTip(QStringLiteral("Toplam boy l1 (ISO boy harfi: K 125, M 150, P 170, Q 180, R 200, S 250, T 300)"));
    of1->addRow(QStringLiteral("Toplam Boy l1"), hL);
    auto *hF = dbl(m_work.holderF, 0, 100, 2);
    hF->setToolTip(QStringLiteral("Dış kalem: uç ile sapın dış kenarı arası (PCLNR 2525: 32)\nBara: uç ile bara ekseni arası"));
    of1->addRow(QStringLiteral("f Ölçüsü"), hF);
    auto *hH = dbl(m_work.headL, 0, 100, 2);
    of1->addRow(QStringLiteral("Kafa Boyu l2"), hH);
    auto *w = dbl(m_work.width, 0.2, 30, 3);
    of1->addRow(QStringLiteral("Kanal / Kesme / Teker Genişliği"), w);
    auto *dm = dbl(m_work.depthMax, 1, 200, 2);
    of1->addRow(QStringLiteral("En Büyük Derinlik"), dm);
    auto *ref = new QComboBox; ref->addItems({QStringLiteral("Sol köşe (ayna tarafı)"), QStringLiteral("Sağ köşe (alın tarafı)")});
    ref->setCurrentIndex(m_work.refLeft ? 0 : 1);
    of1->addRow(QStringLiteral("Ölçü Köşesi (kanal)"), ref);
    auto *dia = dbl(m_work.dia, 0, 200, 3);
    of1->addRow(QStringLiteral("Çap (matkap / bara en küçük delik)"), dia);
    auto *pa = dbl(m_work.pointAngle, 60, 180, 0, QStringLiteral("°"));
    of1->addRow(QStringLiteral("Matkap Uç Açısı"), pa);
    auto *liveType = new QComboBox;
    liveType->addItems({QStringLiteral("Matkap (C ekseni delik)"), QStringLiteral("Parmak freze (C ekseni freze)"), QStringLiteral("Kılavuz")});
    liveType->setCurrentIndex(m_work.tap ? 2 : m_work.endMill ? 1 : 0);
    of1->addRow(QStringLiteral("Matkap / Tahrikli Uç Tipi"), liveType);
    auto *tapPitch = dbl(m_work.pitch, 0.1, 10, 3);
    of1->addRow(QStringLiteral("Kılavuz / Tırtıl Adımı"), tapPitch);
    auto *teeth = new QSpinBox; teeth->setRange(1, 12); teeth->setValue(m_work.teeth);
    teeth->setToolTip(QStringLiteral("Çıkan köşe sayısı uç sayısının iki katıdır: 3 uç altıgen, 2 uç kare"));
    of1->addRow(QStringLiteral("Poligon Uç Sayısı"), teeth);
    auto *flute = dbl(m_work.fluteLen, 0.5, 200, 2);
    of1->addRow(QStringLiteral("Kesme Boyu (freze)"), flute);
    auto *pic = new ToolPicture(&m_work);
    pic->setFixedSize(300, 320);
    {
        // Ölçüler solda, takım resmi sağda sabit
        auto *page = new QWidget;
        auto *ph = new QHBoxLayout(page);
        ph->setContentsMargins(0, 0, 0, 0);
        ph->addWidget(OpForm::page(OpForm::take(oth), false), 1);
        ph->addWidget(pic, 0, Qt::AlignTop);
        tabs->addTab(page, QStringLiteral("Tutucu ve ölçüler"));
    }

    // ---------------- TakımDeposu ----------------
    auto *libTab = new QWidget;
    auto *lv = new QVBoxLayout(libTab);
    auto *lt = new QLabel(QStringLiteral("Bu takım depoda yoksa veya değiştirdiyseniz depoya kaydedebilirsiniz. Takım No ve Ofset depoya yazılmaz."));
    lt->setWordWrap(true);
    lv->addWidget(lt);
    auto *saveLib = new QPushButton(QStringLiteral("Takım Deposuna Kaydet"));
    lv->addWidget(saveLib, 0, Qt::AlignLeft);
    lv->addStretch(1);
    tabs->addTab(libTab, QStringLiteral("Takım deposu"));

    // ---------------- Spindle ----------------
    auto *sp = new QWidget;
    auto *sf = newForm();
    sp->setLayout(sf);
    auto *vc = dbl(m_work.vc, 1, 2000, 0, QStringLiteral("m/dk"));
    auto *fd = dbl(m_work.feed, 0, 2, 3, QStringLiteral("mm/tur"));
    auto *doc = dbl(m_work.doc, 0, 20, 2, QStringLiteral("mm"));
    sf->addRow(QStringLiteral("İş Mili"), new QLabel(QStringLiteral("Ana iş mili (MainSpindle0)")));
    sf->addRow(QStringLiteral("Önerilen Kesme Hızı"), vc);
    sf->addRow(QStringLiteral("Önerilen İlerleme"), fd);
    sf->addRow(QStringLiteral("Önerilen Paso"), doc);
    tabs->addTab(OpForm::page(OpForm::take(sp), false), QStringLiteral("Kesme değerleri"));

    // ---- birim (inç / mm) ----
    const QList<QDoubleSpinBox *> lengths = {ic, rn, edge, w, dm, dia, doc, shB, shH, hL, hF, hH, flute, tapPitch};
    for (QDoubleSpinBox *s : lengths) s->setSuffix(QStringLiteral(" mm"));
    auto *unit = new double(1.0);
    connect(units, qOverload<int>(&QComboBox::currentIndexChanged), this, [lengths, unit](int i) {
        const double nu = i == 1 ? 25.4 : 1.0;
        for (QDoubleSpinBox *s : lengths) {
            const QSignalBlocker b(s);
            const double mm = s->value() * *unit;
            s->setDecimals(nu > 1 ? 4 : 3);
            s->setSuffix(nu > 1 ? QStringLiteral(" in") : QStringLiteral(" mm"));
            s->setValue(mm / nu);
        }
        *unit = nu;
    });
    connect(this, &QObject::destroyed, [unit] { delete unit; });

    std::function<void()> sync = [=]() {
        const double u = *unit;
        m_work.station = st->value(); m_work.offset = of->value(); m_work.name = name->text().trimmed();
        m_work.kind = ToolKind(kind->currentIndex()); m_work.insert = iso->text().trimmed(); m_work.holder = holder->text().trimmed();
        m_work.shape = shapes[std::clamp(shape->currentIndex(), 0, int(shapes.size()) - 1)];
        m_work.noseR = rn->value() * u; m_work.kappa = kap->value(); m_work.width = w->value() * u; m_work.depthMax = dm->value() * u;
        m_work.edgeLen = edge->value() * u;
        m_work.ic = icAuto->isChecked() ? 0 : ic->value() * u;
        m_work.dia = dia->value() * u; m_work.pointAngle = pa->value(); m_work.refLeft = ref->currentIndex() == 0;
        m_work.endMill = liveType->currentIndex() == 1 && m_work.isLive();
        m_work.tap = liveType->currentIndex() == 2 && (m_work.isLive() || m_work.kind == ToolKind::Drill); m_work.pitch = tapPitch->value() * u;
        m_work.fluteLen = flute->value() * u; m_work.teeth = teeth->value();
        m_work.vc = vc->value(); m_work.feed = fd->value(); m_work.doc = doc->value() * u;
        m_work.orient = std::max(0, og->checkedId()); m_work.orientAngle = oAng->value();
        m_work.handRight = hand->currentIndex() == 1; m_work.flipped = flip->isChecked();
        m_work.centerline = cl->currentIndex(); m_work.feedPerMin = feedType->currentIndex() == 1;
        m_work.clampDesc = clamp->text().trimmed(); m_work.groupCode = grp->text().trimmed(); m_work.codeNo = code->text().trimmed();
        // iç kalemler yalnız yuvarlak saplı (tezgahta iç tutucular yuvarlak)
        if (m_work.isInternal() && shankT->currentIndex() != 1) { const QSignalBlocker sb(shankT); shankT->setCurrentIndex(1); }
        shankT->setEnabled(!m_work.isInternal());
        m_work.roundShank = shankT->currentIndex() == 1;
        m_work.shankB = shB->value() * u; m_work.shankH = m_work.roundShank ? m_work.shankB : shH->value() * u;
        m_work.holderL = hL->value() * u; m_work.holderF = hF->value() * u; m_work.headL = hH->value() * u;
        shH->setEnabled(!m_work.roundShank); hH->setEnabled(!m_work.roundShank);
        if (icAuto->isChecked()) { const QSignalBlocker b(ic); ic->setValue(m_work.icDia() / u); }
        ic->setEnabled(!icAuto->isChecked());
        const bool turn = m_work.isTurning();
        const bool groove = m_work.kind == ToolKind::ODGroove || m_work.kind == ToolKind::IDGroove || m_work.kind == ToolKind::Parting;
        const bool holeT = m_work.kind == ToolKind::Drill || m_work.kind == ToolKind::CenterDrill || m_work.isLive();
        shape->setEnabled(turn); kap->setEnabled(turn); edge->setEnabled(turn || groove);
        const bool knurl = m_work.kind == ToolKind::Knurl, poly = m_work.kind == ToolKind::Polygon, broach = m_work.kind == ToolKind::Broach;
        w->setEnabled(groove || knurl || poly || broach); dm->setEnabled(groove || broach); ref->setEnabled(groove || knurl || poly);
        dia->setEnabled(holeT || m_work.kind == ToolKind::IDTurn || m_work.kind == ToolKind::IDThread || knurl || poly || broach);
        teeth->setEnabled(poly);
        pa->setEnabled((m_work.kind == ToolKind::Drill || m_work.kind == ToolKind::CenterDrill) && !m_work.tap);
        tapPitch->setEnabled(m_work.tap || knurl);
        liveType->setEnabled(m_work.isLive() || m_work.kind == ToolKind::Drill); flute->setEnabled(m_work.isLive() && m_work.endMill);
        oAng->setEnabled(m_work.orient == 3);
        epsL->setText(turn ? QStringLiteral("%1°").arg(m_work.insertAngle(), 0, 'f', 0) : QStringLiteral("-"));
        descL->setText(turn ? QStringLiteral("%1°").arg(m_work.maxDescentDeg(), 0, 'f', 0) : QStringLiteral("-"));
        loadInfo->setText(QStringLiteral("%1  (ofset %2)%3").arg(m_work.tCode()).arg(m_work.offsetNo())
                              .arg(m_work.orient == 1 && m_work.kind == ToolKind::ODGroove ? QStringLiteral("\nEksenel kanal takımı: Yan Kaba / Finish Kanal için") : QString()));
        if (programMode) {
            const int n = m_work.station;
            const auto it = usedT.find(n);
            QString list;
            for (const auto &kv : usedT) list += (list.isEmpty() ? QString() : QStringLiteral(", ")) + QStringLiteral("T%1").arg(kv.first);
            stNote->setText(n <= 0 ? QStringLiteral("<span style='color:#b04a00'>Takım No yazın.</span>") + (list.isEmpty() ? QString() : QStringLiteral(" Kullanılan: %1").arg(list))
                            : it != usedT.end() ? QStringLiteral("<span style='color:#b04a00'><b>T%1 kullanılıyor:</b> %2</span>").arg(n).arg(it->second.toHtmlEscaped())
                            : n == current      ? QStringLiteral("Takımın şu anki numarası.")
                                                : QStringLiteral("<span style='color:#1d7a3a'>T%1 bu programda boş.</span>").arg(n));
        }
        pic->update();
    };
    for (auto *s : {st, of}) connect(s, qOverload<int>(&QSpinBox::valueChanged), this, [sync] { sync(); });
    for (auto *s : {ic, rn, kap, edge, w, dm, dia, pa, vc, fd, doc, oAng, shB, shH, hL, hF, hH, flute, tapPitch}) connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [sync] { sync(); });
    connect(liveType, qOverload<int>(&QComboBox::currentIndexChanged), this, [sync] { sync(); });
    for (auto *c : {kind, shape, ref, hand, cl, feedType, shankT}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, [sync] { sync(); });
    for (auto *e : {name, holder, clamp, grp, code}) connect(e, &QLineEdit::textChanged, this, [sync] { sync(); });
    for (auto *c : {icAuto, flip}) connect(c, &QCheckBox::toggled, this, [sync] { sync(); });
    connect(og, &QButtonGroup::idClicked, this, [sync] { sync(); });
    // ISO uç kodundan doldur
    auto fillFrom = [=](const Tool &t) {
        const double u = *unit;
        const QSignalBlocker b1(shape), b2(rn), b3(edge), b4(iso), b5(kind), b6(kap), b7(w), b8(dm), b9(dia), b10(pa), b11(holder), b12(name),
            b13(vc), b14(fd), b15(doc), b16(ref), b17(icAuto), b18(shankT), b19(shB), b20(shH), b21(hL), b22(hF), b23(hH), b24(liveType), b25(flute), b26(tapPitch);
        tapPitch->setValue(t.pitch / u);
        liveType->setCurrentIndex(t.tap ? 2 : t.endMill ? 1 : 0); flute->setValue(t.fluteLen / u);
        shankT->setCurrentIndex(t.roundShank ? 1 : 0);
        shB->setValue(t.shankB / u); shH->setValue(t.shankH / u); hL->setValue(t.holderL / u); hF->setValue(t.holderF / u); hH->setValue(t.headL / u);
        shape->setCurrentIndex(std::max(0, int(shapes.indexOf(t.shape))));
        rn->setValue(t.noseR / u); edge->setValue(t.edgeLen / u); iso->setText(t.insert); kind->setCurrentIndex(int(t.kind));
        kap->setValue(t.kappa); w->setValue(t.width / u); dm->setValue(t.depthMax / u); dia->setValue(t.dia / u); pa->setValue(t.pointAngle);
        holder->setText(t.holder); name->setText(t.name); vc->setValue(t.vc); fd->setValue(t.feed); doc->setValue(t.doc / u);
        ref->setCurrentIndex(t.refLeft ? 0 : 1); icAuto->setChecked(t.ic <= 0);
        if (QAbstractButton *r = og->button(t.orient)) r->setChecked(true);
    };
    connect(fromCode, &QPushButton::clicked, this, [=] {
        sync();
        Tool t = m_work;
        t.deriveHolder();
        fillFrom(t);
        sync();
    });
    connect(isoApply, &QPushButton::clicked, this, [=] {
        Tool t = m_work;
        if (!t.applyIsoInsert(iso->text())) {
            iso->setStyleSheet(QStringLiteral("background:#ffe0e0;"));
            return;
        }
        iso->setStyleSheet(QString());
        fillFrom(t);
        sync();
    });
    connect(find, &QPushButton::clicked, this, [=] {
        LatheToolStoreDialog d(this, true);
        if (d.exec() != QDialog::Accepted || !d.hasSelection()) return;
        const Tool t = d.selectedTool();
        fillFrom(t);
        m_work.library = t.name;
        libName->setText(t.name);
        sync();
    });
    connect(saveLib, &QPushButton::clicked, this, [=] {
        sync();
        std::vector<Tool> lib = loadLatheLibrary();
        Tool t = m_work;
        t.station = 0;
        t.offset = 0;
        bool replaced = false;
        for (Tool &x : lib)
            if (x.name == t.name) { x = t; replaced = true; }
        if (!replaced) lib.push_back(t);
        saveLatheLibrary(lib);
        m_work.library = t.name;
        libName->setText(t.name);
        saveLib->setText(replaced ? QStringLiteral("Depoda güncellendi") : QStringLiteral("Depoya eklendi"));
    });
    sync();

    // ---- alt şerit ----
    auto *foot = new QFrame;
    foot->setObjectName(QStringLiteral("fcBottom"));
    foot->setStyleSheet(dialogFootStyle());
    auto *fh = new QHBoxLayout(foot);
    fh->setContentsMargins(12, 8, 12, 8);
    fh->addStretch(1);
    auto *ok = new QPushButton(QStringLiteral("TAMAM"));
    ok->setObjectName(QStringLiteral("ok"));
    ok->setDefault(true);
    auto *cancel = new QPushButton(QStringLiteral("İptal"));
    cancel->setObjectName(QStringLiteral("cancel"));
    fh->addWidget(cancel);
    fh->addWidget(ok);
    v->addWidget(foot);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(ok, &QPushButton::clicked, this, [this, sync, programMode, usedT, st, current] {
        sync();
        if (programMode) {
            const auto it = usedT.find(m_work.station);
            if (m_work.station <= 0) QMessageBox::information(this, QStringLiteral("Takım No"), QStringLiteral("Takım No yazın: bu takımın programdaki T numarası."));
            if (m_work.station <= 0 ||
                (it != usedT.end() && QMessageBox::question(this, QStringLiteral("Takım No"),
                                                            current > 0
                                                                ? QStringLiteral("T%1 bu programda \"%2\" takımında.\nİki takımın numaraları takas edilsin mi? (\"%2\" T%3 olur)").arg(m_work.station).arg(it->second).arg(current)
                                                                : QStringLiteral("T%1 bu programda \"%2\" takımında.\nOnun yerine bu takım konsun mu?").arg(m_work.station).arg(it->second)) != QMessageBox::Yes)) {
                st->setFocus();
                st->selectAll();
                return;
            }
        }
        m_tool = m_work;
        accept();
    });
    // Enter her zaman TAMAM: "Bul…" gibi düğmeler varsayılan olmasın
    for (QPushButton *b : findChildren<QPushButton *>()) b->setAutoDefault(b == ok);
    ok->setDefault(true);
    resize(980, 730);
}
