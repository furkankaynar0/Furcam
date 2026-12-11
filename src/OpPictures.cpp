#include "OpPictures.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

namespace oppic {
namespace {

constexpr double kPi = 3.14159265358979323846;
const QColor kGold(236, 190, 20), kGoldDark(160, 120, 0), kPath(30, 60, 220), kSteel(170, 176, 186), kSteelDark(110, 116, 128);

QPixmap canvas(int w, int h, QColor bg = Qt::white) {
    QPixmap pm(w, h);
    pm.fill(bg);
    return pm;
}

void begin(QPainter &p) { p.setRenderHint(QPainter::Antialiasing, true); }

void arrow(QPainter &p, QPointF a, QPointF b, QColor c, double w = 2.2) {
    p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(a, b);
    const double ang = std::atan2(b.y() - a.y(), b.x() - a.x());
    const double L = 8;
    QPolygonF head;
    head << b << b - QPointF(L * std::cos(ang - 0.4), L * std::sin(ang - 0.4)) << b - QPointF(L * std::cos(ang + 0.4), L * std::sin(ang + 0.4));
    p.setBrush(c);
    p.setPen(Qt::NoPen);
    p.drawPolygon(head);
}

// Altın renkli freze (dikey), ucu (x, y) noktasında
void drawCutter(QPainter &p, double x, double yTip, double d, double len) {
    const double r = d / 2;
    QLinearGradient g(x - r, 0, x + r, 0);
    g.setColorAt(0, kGoldDark);
    g.setColorAt(0.45, kGold.lighter(130));
    g.setColorAt(1, kGoldDark);
    p.setPen(QPen(kGoldDark.darker(130), 1));
    p.setBrush(g);
    p.drawRoundedRect(QRectF(x - r, yTip - len, d, len), 2, 2);
    // Helis olukları
    p.setPen(QPen(kGoldDark.darker(140), 1.3));
    for (double y = yTip - len + 6; y < yTip - 2; y += 9) p.drawLine(QPointF(x - r, y + 5), QPointF(x + r, y - 2));
    // Sap
    p.setBrush(kSteel);
    p.setPen(QPen(kSteelDark, 1));
    p.drawRect(QRectF(x - r * 0.9, yTip - len - 22, d * 0.9, 22));
}

}  // namespace

QIcon stripIcon(Strip s, int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    begin(p);
    const double u = size / 30.0;
    p.scale(u, u);
    const QColor ink(40, 40, 40);
    switch (s) {
    case Strip::Operation: {
        // Üst üste yüzey levhaları
        for (int k = 0; k < 3; ++k) {
            QPolygonF q;
            q << QPointF(5 + k * 2, 9 + k * 5) << QPointF(19 + k * 2, 5 + k * 5) << QPointF(25 - k, 10 + k * 5) << QPointF(11 - k, 14 + k * 5);
            p.setBrush(k == 1 ? QColor(255, 255, 255) : QColor(70, 70, 70));
            p.setPen(QPen(ink, 1));
            p.drawPolygon(q);
        }
        break;
    }
    case Strip::Tool:
        p.setBrush(kGold);
        p.setPen(QPen(kGoldDark, 1));
        p.drawRect(QRectF(11, 10, 8, 16));
        p.setPen(QPen(kGoldDark.darker(130), 1));
        for (double y = 12; y < 26; y += 4) p.drawLine(QPointF(11, y + 2), QPointF(19, y - 1));
        p.setBrush(kSteel);
        p.setPen(QPen(kSteelDark, 1));
        p.drawRect(QRectF(11.5, 3, 7, 7));
        break;
    case Strip::Boundary:
        p.setBrush(QColor(200, 200, 200));
        p.setPen(QPen(ink, 1));
        p.drawRect(QRectF(6, 8, 18, 12));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255), 1.6, Qt::DashLine));
        p.drawRect(QRectF(3, 5, 24, 18));
        break;
    case Strip::Start:
        p.setPen(QPen(QColor(230, 230, 230), 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(15, 15), 7, 7);
        p.drawLine(QPointF(15, 4), QPointF(15, 26));
        p.drawLine(QPointF(4, 15), QPointF(26, 15));
        break;
    case Strip::Info:
        p.setBrush(QColor(230, 230, 230));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(15, 15), 11, 11);
        p.setPen(QPen(QColor(40, 40, 40), 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(15, 13), QPointF(15, 21));
        p.drawPoint(QPointF(15, 9));
        break;
    }
    return QIcon(pm);
}

QPixmap general(int strategy, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // Eğrisel yüzey (EdgeCAM'deki gibi yay şeklinde kabuk)
    const double cx = w * 0.5, base = h * 0.78;
    QPainterPath surf;
    surf.moveTo(w * 0.06, base - h * 0.08);
    surf.cubicTo(w * 0.3, base - h * 0.30, w * 0.7, base - h * 0.30, w * 0.94, base - h * 0.08);
    surf.cubicTo(w * 0.72, base - h * 0.16, w * 0.6, base + h * 0.12, cx, base + h * 0.12);
    surf.cubicTo(w * 0.4, base + h * 0.12, w * 0.28, base - h * 0.16, w * 0.06, base - h * 0.08);
    QLinearGradient g(0, base - h * 0.3, 0, base + h * 0.12);
    g.setColorAt(0, QColor(225, 225, 225));
    g.setColorAt(1, QColor(95, 95, 95));
    p.setPen(QPen(QColor(80, 80, 80), 1));
    p.setBrush(g);
    p.drawPath(surf);
    // Yol deseni yüzey üstünde
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(kPath, 1.6));
    if (strategy == 0) {
        for (int k = 0; k < 4; ++k) {
            const double rx = w * (0.36 - k * 0.075), ry = h * (0.08 - k * 0.016);
            p.drawEllipse(QPointF(cx, base - h * 0.06), rx, ry);
        }
    } else if (strategy == 1) {
        for (int k = -4; k <= 4; ++k) {
            const double x = cx + k * w * 0.07;
            p.drawLine(QPointF(x - w * 0.05, base - h * 0.15 + std::abs(k) * h * 0.012), QPointF(x + w * 0.05, base + h * 0.03 - std::abs(k) * h * 0.01));
        }
    } else if (strategy == 2) {
        QPainterPath tro;
        for (int k = 0; k <= 160; ++k) {
            const double t = k / 160.0;
            const double x = w * 0.18 + t * w * 0.64 + std::cos(t * 2 * kPi * 7) * w * 0.035;
            const double y = base - h * 0.06 + std::sin(t * 2 * kPi * 7) * h * 0.035;
            if (k == 0) tro.moveTo(x, y);
            else tro.lineTo(x, y);
        }
        p.drawPath(tro);
    }
    // Takım
    drawCutter(p, cx, base - h * 0.22, w * 0.11, h * 0.36);
    return pm;
}

QPixmap depth(bool flats, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // Ham parça kesiti ve cep
    const QRectF blk(w * 0.06, h * 0.38, w * 0.6, h * 0.55);
    const QRectF pocket(w * 0.2, h * 0.38, w * 0.38, h * 0.34);
    p.setPen(QPen(QColor(60, 60, 60), 1.2));
    p.setBrush(QColor(205, 205, 205));
    p.drawRect(blk);
    p.setBrush(Qt::white);
    p.drawRect(pocket);
    if (flats) {
        // Cep içinde basamak (düz alan)
        p.setBrush(QColor(205, 205, 205));
        p.drawRect(QRectF(pocket.left(), pocket.top() + pocket.height() * 0.55, pocket.width() * 0.35, pocket.height() * 0.45));
    }
    // Paso seviyeleri
    p.setPen(QPen(kPath, 1.4, Qt::DashLine));
    for (int k = 1; k <= 4; ++k) {
        const double y = pocket.top() + pocket.height() * k / 4.0;
        p.drawLine(QPointF(pocket.left() + 3, y), QPointF(pocket.right() - 3, y));
    }
    if (flats) {
        p.setPen(QPen(QColor(220, 60, 60), 1.6));
        const double y = pocket.top() + pocket.height() * 0.55;
        p.drawLine(QPointF(pocket.left() + 3, y), QPointF(pocket.right() - 3, y));
    }
    // Emniyet düzlemi
    p.setPen(QPen(QColor(0, 140, 0), 1.6));
    const double safeY = h * 0.16;
    p.drawLine(QPointF(w * 0.04, safeY), QPointF(w * 0.74, safeY));
    drawCutter(p, pocket.center().x(), safeY - 2, w * 0.07, h * 0.12);
    // Ölçü okları ve yazılar
    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    auto dim = [&](double x, double y0, double y1, const QString &t, QColor c) {
        arrow(p, QPointF(x, (y0 + y1) / 2), QPointF(x, y0 + 1), c, 1.3);
        arrow(p, QPointF(x, (y0 + y1) / 2), QPointF(x, y1 - 1), c, 1.3);
        p.setPen(c);
        p.drawText(QRectF(x + 5, (y0 + y1) / 2 - 8, w - x - 6, 16), Qt::AlignLeft | Qt::AlignVCenter, t);
    };
    dim(w * 0.72, safeY, blk.top(), QStringLiteral("Emniyet"), QColor(0, 120, 0));
    dim(w * 0.72, blk.top(), pocket.bottom(), QStringLiteral("Derinlik"), kPath);
    p.setPen(QColor(60, 60, 60));
    p.drawText(QRectF(w * 0.08, blk.top() - 16, w * 0.5, 14), Qt::AlignLeft, QStringLiteral("Başlangıç"));
    return pm;
}

QPixmap control(int order, bool regional, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    const QRectF box(w * 0.12, h * 0.06, w * 0.8, h * 0.88);
    p.setPen(QPen(QColor(120, 120, 120), 1));
    p.setBrush(QColor(208, 208, 208));
    p.drawRect(box);
    const QPointF pts[6] = {{0.22, 0.82}, {0.22, 0.5}, {0.22, 0.2}, {0.5, 0.2}, {0.82, 0.24}, {0.74, 0.82}};
    QPointF q[6];
    for (int k = 0; k < 6; ++k) q[k] = QPointF(box.left() + pts[k].x() * box.width(), box.top() + pts[k].y() * box.height());
    const double r = std::min(w, h) * 0.075;
    if (regional) {
        p.setPen(QPen(QColor(220, 120, 0), 1.6, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(q[2].x() - 2 * r, q[2].y() - 1.6 * r, 2 * r * 2, q[0].y() - q[2].y() + 3.2 * r), 6, 6);
    }
    p.setPen(QPen(QColor(60, 60, 60), 1));
    p.setBrush(Qt::white);
    for (const QPointF &c : q) p.drawEllipse(c, r, r);
    // Sıra okları
    const int seqNear[6] = {0, 1, 2, 3, 4, 5};
    const int seqRow[6] = {2, 3, 4, 1, 0, 5};
    const int *seq = order == 0 ? seqNear : seqRow;
    for (int k = 0; k + 1 < 6; ++k) {
        const QPointF a = q[seq[k]], b = q[seq[k + 1]];
        const QPointF d = (b - a) / std::max(1e-6, std::hypot(b.x() - a.x(), b.y() - a.y()));
        arrow(p, a + d * r * 0.4, b - d * r * 1.05, kPath, 2.2);
    }
    return pm;
}

QPixmap approach(int type, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // Eşölçülü blok
    const double s = std::min(w / 190.0, h / 150.0);
    auto P = [&](double x, double y, double z) { return QPointF(w * 0.46 + (x - y) * 0.85 * s, h * 0.6 + (x + y) * 0.42 * s - z * s); };
    const double L = 70, W = 45, H = 30;
    auto face = [&](std::initializer_list<QPointF> l, QColor c) {
        QPolygonF pg;
        for (const QPointF &q : l) pg << q;
        p.setBrush(c);
        p.setPen(QPen(QColor(30, 30, 30), 1.4));
        p.drawPolygon(pg);
    };
    face({P(-L, W, H), P(L, W, H), P(L, W, 0), P(-L, W, 0)}, QColor(70, 70, 70));
    face({P(L, -W, H), P(L, W, H), P(L, W, 0), P(L, -W, 0)}, QColor(45, 45, 45));
    face({P(-L, -W, H), P(L, -W, H), P(L, W, H), P(-L, W, H)}, QColor(150, 150, 150));
    // Cep ağızları (elips)
    auto ell = [&](double cx, double cy, double r, QColor c) {
        QPainterPath e;
        for (int k = 0; k <= 48; ++k) {
            const double a = 2 * kPi * k / 48;
            const QPointF q = P(cx + r * std::cos(a), cy + r * std::sin(a), H);
            if (k == 0) e.moveTo(q);
            else e.lineTo(q);
        }
        p.setBrush(c);
        p.setPen(QPen(QColor(40, 40, 40), 1));
        p.drawPath(e);
    };
    ell(-28, 0, 20, QColor(215, 215, 215));
    ell(28, 0, 18, QColor(215, 215, 215));
    p.setBrush(Qt::NoBrush);
    // Giriş hareketi
    QPainterPath path;
    const double cx = -28, cy = 0;
    const double top = H + 36;
    if (type == 0 || type == 1) {
        const double rr = 10;
        for (int k = 0; k <= 360 * 3; k += 6) {
            const double a = k * kPi / 180;
            const double z = top - (top - (H - 8)) * k / (360.0 * 3);
            const QPointF q = P(cx + rr * std::cos(a), cy + rr * std::sin(a), z);
            if (k == 0) path.moveTo(q);
            else path.lineTo(q);
        }
    } else if (type == 2) {
        path.moveTo(P(cx - 15, cy, top));
        double z = top;
        bool right = true;
        while (z > H - 8) {
            z -= 14;
            path.lineTo(P(cx + (right ? 15 : -15), cy, std::max(z, H - 8.0)));
            right = !right;
        }
    } else {
        path.moveTo(P(cx, cy, top));
        path.lineTo(P(cx, cy, H - 8));
    }
    p.setPen(QPen(kPath, 1.8));
    p.drawPath(path);
    // Emniyet seviyesinden gelen hızlı hareket (noktalı)
    p.setPen(QPen(QColor(30, 30, 200), 1.6, Qt::DotLine));
    p.drawLine(P(cx + 12, cy, top), P(cx + 50, cy, top));
    p.drawLine(P(cx + 50, cy, top), P(cx + 62, cy, H - 8));
    // Yenileme simgesi (otomatik)
    if (type == 0) {
        const QPointF c(w * 0.82, h * 0.18);
        const double rr = std::min(w, h) * 0.1;
        p.setPen(QPen(QColor(110, 180, 40), rr * 0.45, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(QRectF(c.x() - rr, c.y() - rr, 2 * rr, 2 * rr), 30 * 16, 140 * 16);
        p.drawArc(QRectF(c.x() - rr, c.y() - rr, 2 * rr, 2 * rr), 210 * 16, 140 * 16);
    }
    return pm;
}

QPixmap faceGeneral(int strategy, double angleDeg, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    const double s = std::min(w / 190.0, h / 150.0);
    auto P = [&](double x, double y, double z) { return QPointF(w * 0.5 + (x - y) * 0.85 * s, h * 0.66 + (x + y) * 0.42 * s - z * s); };
    const double L = 60, W = 45, H = 16;
    auto face = [&](std::initializer_list<QPointF> l, QColor c) {
        QPolygonF pg;
        for (const QPointF &q : l) pg << q;
        p.setBrush(c);
        p.setPen(QPen(QColor(40, 40, 40), 1.2));
        p.drawPolygon(pg);
    };
    face({P(-L, W, H), P(L, W, H), P(L, W, 0), P(-L, W, 0)}, QColor(110, 110, 110));
    face({P(L, -W, H), P(L, W, H), P(L, W, 0), P(L, -W, 0)}, QColor(75, 75, 75));
    face({P(-L, -W, H), P(L, -W, H), P(L, W, H), P(-L, W, H)}, QColor(200, 200, 200));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(kPath, 1.5));
    if (strategy == 0) {
        for (int k = 0; k < 4; ++k) {
            const double dx = L - 8 - k * 13, dy = W - 8 - k * 10;
            if (dx <= 2 || dy <= 2) break;
            QPolygonF r;
            r << P(-dx, -dy, H) << P(dx, -dy, H) << P(dx, dy, H) << P(-dx, dy, H) << P(-dx, -dy, H);
            p.drawPolyline(r);
        }
    } else {
        const double a = angleDeg * kPi / 180.0, c = std::cos(a), sn = std::sin(a);
        for (int k = -6; k <= 6; ++k) {
            // Açılı çizgi, bloğun üst yüzüyle kırpılır
            const double off = k * 9.0;
            QPointF best0, best1;
            bool any = false;
            double t0 = 1e9, t1 = -1e9;
            for (double t = -120; t <= 120; t += 0.5) {
                const double x = t * c - off * sn, y = t * sn + off * c;
                if (std::abs(x) <= L - 3 && std::abs(y) <= W - 3) {
                    if (t < t0) t0 = t;
                    if (t > t1) t1 = t;
                    any = true;
                }
            }
            if (!any) continue;
            best0 = P(t0 * c - off * sn, t0 * sn + off * c, H);
            best1 = P(t1 * c - off * sn, t1 * sn + off * c, H);
            p.drawLine(best0, best1);
        }
    }
    // Alın frezesi (geniş, kısa)
    const QPointF tip = P(L * 0.35, 0, H);
    const double d = w * 0.2;
    QLinearGradient g(tip.x() - d / 2, 0, tip.x() + d / 2, 0);
    g.setColorAt(0, QColor(40, 40, 40));
    g.setColorAt(0.5, QColor(150, 150, 150));
    g.setColorAt(1, QColor(30, 30, 30));
    p.setPen(QPen(QColor(20, 20, 20), 1));
    p.setBrush(g);
    p.drawRect(QRectF(tip.x() - d * 0.35, tip.y() - h * 0.55, d * 0.7, h * 0.3));
    p.drawRect(QRectF(tip.x() - d / 2, tip.y() - h * 0.27, d, h * 0.2));
    QLinearGradient gg(tip.x() - d / 2, 0, tip.x() + d / 2, 0);
    gg.setColorAt(0, kGoldDark);
    gg.setColorAt(0.5, kGold.lighter(130));
    gg.setColorAt(1, kGoldDark);
    p.setBrush(gg);
    p.drawRect(QRectF(tip.x() - d / 2, tip.y() - h * 0.07, d, h * 0.07));
    return pm;
}

QPixmap lead(int type, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // Pahlı blok kesiti
    const double x0 = w * 0.22, x1 = w * 0.5, x2 = w * 0.66, yT = h * 0.38, yB = h * 0.86;
    QPolygonF blk;
    blk << QPointF(x0, yT) << QPointF(x1, yT) << QPointF(x2, yB) << QPointF(x0, yB);
    p.setPen(QPen(QColor(60, 60, 60), 1.2));
    p.setBrush(QColor(225, 225, 225));
    p.drawPolygon(blk);
    // Kesim yolu (kırmızı, yüzeye paralel)
    p.setPen(QPen(QColor(220, 30, 30), 2));
    p.drawLine(QPointF(x0, yT - 3), QPointF(x1 + 2, yT - 3));
    p.drawLine(QPointF(x1 + 2, yT - 3), QPointF(x2 + 4, yB - 2));
    // Hızlı yaklaşma (kesikli)
    const double ySafe = h * 0.18, xR = w * 0.84;
    p.setPen(QPen(QColor(220, 30, 30), 1.8, Qt::DashLine));
    p.drawLine(QPointF(x0 - w * 0.1, yT - 3), QPointF(x0 - w * 0.1, ySafe));
    p.drawLine(QPointF(x0 - w * 0.1, ySafe), QPointF(xR, ySafe));
    p.drawLine(QPointF(xR, ySafe), QPointF(xR, yB - h * 0.08));
    // Giriş / çıkış (mavi)
    p.setPen(QPen(QColor(20, 70, 230), 2));
    p.setBrush(Qt::NoBrush);
    const double r = std::min(w, h) * 0.09;
    if (type == 3) {
        p.drawArc(QRectF(xR - 2 * r, yB - 2 - 2 * r, 2 * r, 2 * r), 270 * 16, 90 * 16);
        p.drawArc(QRectF(x0 - w * 0.1, yT - 3 - 2 * r + 2 * r - 2 * r, 2 * r, 2 * r), 180 * 16, 90 * 16);
    } else if (type == 1) {
        p.drawLine(QPointF(x2 + 4, yB - 2), QPointF(xR, yB - 2));
        p.drawLine(QPointF(x0 - w * 0.1, yT - 3), QPointF(x0, yT - 3));
        p.setPen(QPen(QColor(20, 70, 230), 1.4, Qt::DotLine));
        p.drawEllipse(QPointF(xR - r * 0.2, yB + 4), r, r * 0.35);
    } else if (type == 2) {
        p.drawLine(QPointF(x2 + 4, yB - 2), QPointF(x2 + 4 + (x2 - x1) * 0.35, yB - 2 + (yB - yT) * 0.35));
        p.drawLine(QPointF(x0 - w * 0.1, yT - 3), QPointF(x0, yT - 3));
    } else if (type == 4) {
        p.drawLine(QPointF(x2 + 4, yB - 2), QPointF(x2 + 4 + w * 0.08, yB - 2 - h * 0.06));
        p.drawLine(QPointF(x0, yT - 3 - h * 0.1), QPointF(x0, yT - 3));
    }
    // Takım
    drawCutter(p, xR, ySafe - 2, w * 0.07, h * 0.12);
    return pm;
}

QPixmap links(int longType, int shortType, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // Cep kesiti: iki bölme ve ortada ada
    const QRectF blk(w * 0.08, h * 0.42, w * 0.84, h * 0.5);
    p.setPen(QPen(QColor(50, 50, 50), 1.3));
    p.setBrush(QColor(205, 205, 205));
    p.drawRect(blk);
    p.setBrush(Qt::white);
    const double yT = blk.top(), yF = blk.top() + blk.height() * 0.6;
    QPolygonF cav;
    cav << QPointF(w * 0.2, yT) << QPointF(w * 0.2, yF) << QPointF(w * 0.36, yF) << QPointF(w * 0.36, yF - h * 0.1) << QPointF(w * 0.64, yF - h * 0.1)
        << QPointF(w * 0.64, yF) << QPointF(w * 0.8, yF) << QPointF(w * 0.8, yT);
    p.drawPolygon(cav);
    // Uzun bağlantı (kesikli kırmızı)
    const double xa = w * 0.28, xb = w * 0.72, yc = yF - 4;
    const double hop = longType == 0 ? yF - h * 0.18 : h * 0.16;
    p.setPen(QPen(QColor(220, 30, 30), 1.8, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawLine(QPointF(xa, yc), QPointF(xa, hop));
    p.drawLine(QPointF(xa, hop), QPointF(xb, hop));
    p.drawLine(QPointF(xb, hop), QPointF(xb, yc));
    // Kısa bağlantı simgesi (sağ altta, mavi)
    p.setPen(QPen(QColor(20, 70, 230), 2));
    const double sx = w * 0.82, sy = h * 0.2, sw = w * 0.12;
    if (shortType == 2) {
        QPainterPath c;
        c.moveTo(sx, sy + 8);
        c.cubicTo(sx + sw * 0.3, sy - 10, sx + sw * 0.7, sy - 10, sx + sw, sy + 8);
        p.drawPath(c);
    } else if (shortType == 1) {
        QPolygonF st;
        st << QPointF(sx, sy + 8) << QPointF(sx, sy - 4) << QPointF(sx + sw, sy - 4) << QPointF(sx + sw, sy + 8);
        p.drawPolyline(st);
    } else {
        p.drawLine(QPointF(sx, sy + 8), QPointF(sx + sw, sy + 8));
    }
    drawCutter(p, xa, yc, w * 0.07, h * 0.2);
    return pm;
}

QPixmap zlevelGeneral(int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // İzometrik kutu
    const QPointF a(w * 0.12, h * 0.48), b(w * 0.5, h * 0.36), c(w * 0.9, h * 0.46), d(w * 0.52, h * 0.6);
    const double H = h * 0.3;
    const QPointF dn(0, H);
    p.setPen(QPen(QColor(0, 150, 140), 1.3));
    p.drawLine(a, a + dn);
    p.drawLine(c, c + dn);
    p.drawLine(d, d + dn);
    p.drawLine(a + dn, d + dn);
    p.drawLine(d + dn, c + dn);
    p.setPen(QPen(QColor(0, 150, 140), 1, Qt::DashLine));
    p.drawLine(b, b + dn);
    p.drawLine(a + dn, b + dn);
    p.drawLine(b + dn, c + dn);
    // Z seviyeleri (açık mavi) ve üst kontur
    p.setPen(QPen(QColor(120, 150, 240), 1));
    for (int k = 1; k <= 3; ++k) {
        const QPointF o(0, H * k / 4.0);
        p.drawLine(a + o, d + o);
        p.drawLine(d + o, c + o);
    }
    p.setPen(QPen(kPath, 2.6));
    p.drawPolygon(QPolygonF() << a << b << c << d);
    drawCutter(p, b.x(), b.y() - 4, w * 0.08, h * 0.3);
    return pm;
}

QPixmap startEnd(int mode, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    const QRectF r(w * 0.15, h * 0.2, w * 0.7, h * 0.6);
    p.setPen(QPen(kSteelDark, 1.4));
    p.setBrush(QColor(215, 215, 215));
    p.drawRect(r);
    // Takım yolu (dışta)
    const QRectF t = r.adjusted(-7, -7, 7, 7);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(kPath, 1.8));
    p.drawRect(t);
    QPointF s;
    switch (mode) {
    case 1: s = QPointF(t.center().x(), t.bottom()); break;           // min/max (-Y)
    case 2: s = QPointF(t.left() + t.width() * 0.5, t.top()); break;  // en uzun kenar orta
    case 3: s = t.topLeft(); break;                                   // keskin köşe
    case 4: s = QPointF(t.right(), t.center().y()); break;            // giriş noktasına yakın
    default: s = QPointF(t.left() + t.width() * 0.3, t.bottom()); break;
    }
    // Yay giriş
    p.setPen(QPen(QColor(220, 60, 60), 1.8));
    const double R = 14;
    QPainterPath arc;
    if (std::abs(s.y() - t.bottom()) < 1e-6) {
        arc.moveTo(s + QPointF(-R, R));
        arc.quadTo(s + QPointF(-R, 0), s);
    } else if (std::abs(s.y() - t.top()) < 1e-6) {
        arc.moveTo(s + QPointF(-R, -R));
        arc.quadTo(s + QPointF(-R, 0), s);
    } else {
        arc.moveTo(s + QPointF(R, R));
        arc.quadTo(s + QPointF(0, R), s);
    }
    p.drawPath(arc);
    p.setBrush(QColor(220, 60, 60));
    p.setPen(Qt::NoPen);
    p.drawEllipse(s, 4, 4);
    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    p.setPen(QColor(40, 40, 40));
    p.drawText(QRectF(0, h * 0.86, w, h * 0.14), Qt::AlignCenter, QStringLiteral("Başlangıç noktası"));
    return pm;
}

QPixmap drill(int strategy, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    const QRectF blk(w * 0.08, h * 0.45, w * 0.84, h * 0.5);
    p.setPen(QPen(QColor(60, 60, 60), 1.2));
    p.setBrush(QColor(205, 205, 205));
    p.drawRect(blk);
    const double cx = w * 0.5, hw = strategy == 4 ? w * 0.14 : w * 0.05;
    const double depth = blk.height() * (strategy == 5 ? 0.9 : 0.65);
    p.setBrush(Qt::white);
    p.drawRect(QRectF(cx - hw, blk.top(), 2 * hw, depth));
    if (strategy == 4) {
        // Helis
        p.setPen(QPen(kPath, 1.6));
        QPainterPath hp;
        const double r = hw - w * 0.035;
        hp.moveTo(cx + r, blk.top() - 6);
        for (int k = 1; k <= 200; ++k) {
            const double t = k / 200.0;
            hp.lineTo(cx + r * std::cos(t * 8 * kPi), blk.top() - 6 + t * (depth + 4));
        }
        p.drawPath(hp);
        drawCutter(p, cx + r, blk.top() - 12, w * 0.06, h * 0.25);
    } else {
        p.setPen(QPen(kPath, 1.6, Qt::DashLine));
        p.drawLine(QPointF(cx, h * 0.08), QPointF(cx, blk.top() + depth));
        if (strategy == 1) {
            p.setPen(QPen(QColor(220, 60, 60), 1.4));
            for (int k = 1; k <= 3; ++k) {
                const double y = blk.top() + depth * k / 4.0;
                arrow(p, QPointF(cx + hw + 8, y), QPointF(cx + hw + 8, blk.top() - 8), QColor(220, 60, 60), 1.2);
            }
        }
        drawCutter(p, cx, blk.top() - 10, 2 * hw * 0.9, h * 0.3);
    }
    QFont f = p.font();
    f.setPointSizeF(7.5);
    p.setFont(f);
    p.setPen(QColor(40, 40, 40));
    static const char *nm[] = {"Del (G81 / G73)", "Talaşkır (G83)", "Rayba (G85)", "Bara (G86)", "Helisel frezeleme", "Derin delik"};
    p.drawText(QRectF(0, 0, w * 0.45, h * 0.14), Qt::AlignLeft | Qt::AlignVCenter, QString::fromUtf8(nm[std::clamp(strategy, 0, 5)]));
    return pm;
}


QPixmap slot(bool threeD, int dir, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    const QRectF r(w * 0.1, h * 0.45, w * 0.8, h * 0.35);
    p.setPen(QPen(kSteelDark, 1.2));
    p.setBrush(QColor(215, 215, 215));
    if (threeD) {
        QPainterPath s;
        s.moveTo(r.left(), r.bottom());
        s.lineTo(r.left(), r.top() + r.height() * 0.4);
        s.cubicTo(r.left() + r.width() * 0.3, r.top() - r.height() * 0.3, r.left() + r.width() * 0.6, r.top() + r.height() * 0.6, r.right(), r.top());
        s.lineTo(r.right(), r.bottom());
        s.closeSubpath();
        p.drawPath(s);
        // Kanal yüzeyi izler (yüzeyin altında sabit derinlik)
        QPainterPath c;
        c.moveTo(r.left(), r.top() + r.height() * 0.4 + 9);
        c.cubicTo(r.left() + r.width() * 0.3, r.top() - r.height() * 0.3 + 9, r.left() + r.width() * 0.6, r.top() + r.height() * 0.6 + 9, r.right(), r.top() + 9);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kPath, 2.4));
        p.drawPath(c);
        drawCutter(p, r.left() + r.width() * 0.62, r.top() + r.height() * 0.28, w * 0.07, h * 0.36);
    } else {
        p.drawRect(r);
        p.setBrush(Qt::white);
        const double y = r.top(), d = r.height() * 0.45;
        p.drawRect(QRectF(r.left() + r.width() * 0.15, y, r.width() * 0.7, d));
        p.setPen(QPen(kPath, 2.4));
        p.drawLine(QPointF(r.left() + r.width() * 0.15, y + d - 2), QPointF(r.left() + r.width() * 0.85, y + d - 2));
        drawCutter(p, r.left() + r.width() * 0.6, y + d - 2, w * 0.07, h * 0.36);
    }
    const QPointF a(w * 0.62, h * 0.14), b(w * 0.28, h * 0.14);
    if (dir == 1) {
        arrow(p, a, b, QColor(30, 80, 220));
        arrow(p, b + QPointF(0, 12), a + QPointF(0, 12), QColor(220, 40, 40));
    } else if (dir == 2) {
        arrow(p, b, a, QColor(220, 40, 40));
    } else {
        arrow(p, a, b, QColor(30, 80, 220));
    }
    return pm;
}

QPixmap slotDepth(bool finalPass, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    const QRectF r(w * 0.1, h * 0.35, w * 0.8, h * 0.55);
    p.setPen(QPen(kSteelDark, 1.4));
    p.setBrush(QColor(215, 215, 215));
    p.drawRect(r);
    p.setBrush(Qt::white);
    const QRectF s(r.left() + r.width() * 0.1, r.top(), r.width() * 0.8, r.height() * 0.6);
    p.drawRect(s);
    p.setPen(QPen(QColor(120, 150, 240), 1, Qt::DashLine));
    const int n = 3;
    for (int k = 1; k <= n; ++k) {
        const double y = s.top() + (finalPass ? s.height() * 0.8 : s.height()) * k / n;
        p.drawLine(QPointF(s.left(), y), QPointF(s.right(), y));
    }
    if (finalPass) {
        p.setPen(QPen(kPath, 2.2));
        p.drawLine(QPointF(s.left(), s.bottom()), QPointF(s.right(), s.bottom()));
    }
    p.setPen(QPen(QColor(30, 80, 220), 2.4));
    p.drawLine(QPointF(w * 0.6, h * 0.22), QPointF(w * 0.9, h * 0.22));
    drawCutter(p, w * 0.55, h * 0.22, w * 0.08, h * 0.2);
    return pm;
}

QPixmap chamfer(bool hasChamfer, int w, int h) {
    QPixmap pm = canvas(w, h);
    QPainter p(&pm);
    begin(p);
    // Parça kesiti: sağ üst köşede 45° pah
    const double x0 = w * 0.08, x1 = w * 0.55, y0 = h * 0.45, y1 = h * 0.92, c = h * 0.2;
    QPolygonF part;
    part << QPointF(x0, y1) << QPointF(x0, y0) << QPointF(x1 - c, y0) << QPointF(x1, y0 + c) << QPointF(x1, y1);
    p.setPen(QPen(kSteelDark, 1.4));
    p.setBrush(QColor(215, 215, 215));
    p.drawPolygon(part);
    if (!hasChamfer) {  // keskin kenar (kesik çizgi), pah takımla açılır
        p.setPen(QPen(kSteelDark, 1, Qt::DashLine));
        p.drawLine(QPointF(x1 - c, y0), QPointF(x1, y0));
        p.drawLine(QPointF(x1, y0), QPointF(x1, y0 + c));
    }
    p.setPen(QPen(kPath, 2.6));
    p.drawLine(QPointF(x1 - c, y0), QPointF(x1, y0 + c));
    // 90° pah takımı: konik yüzü pah çizgisine oturur, uç pahın altında
    const double tipX = x1 + c * 0.35, tipY = y0 + c * 1.15, H = h * 0.24, sw = h * 0.13;
    QPolygonF cone;
    cone << QPointF(tipX - 2, tipY) << QPointF(tipX + 2, tipY) << QPointF(tipX + 2 + H, tipY - H) << QPointF(tipX - 2 - H, tipY - H);
    p.setPen(QPen(QColor(150, 110, 0), 1.2));
    p.setBrush(QColor(230, 180, 40));
    p.drawPolygon(cone);
    p.setBrush(QColor(170, 170, 170));
    p.drawRect(QRectF(tipX - sw, tipY - H - h * 0.3, 2 * sw, h * 0.3));
    p.setPen(QPen(QColor(30, 80, 220), 1.2, Qt::DashLine));
    p.drawLine(QPointF(tipX, tipY + 6), QPointF(tipX, tipY - H - h * 0.32));
    return pm;
}

QPixmap engrave(int strategy, int w, int h) {
    QPixmap pm = canvas(w, h, QColor(110, 110, 110));
    QPainter p(&pm);
    begin(p);
    // "F" harfi biçiminde kapalı çizgi
    QPolygonF F;
    const double x = w * 0.3, y = h * 0.12, s = h * 0.76;
    F << QPointF(x, y) << QPointF(x + s * 0.6, y) << QPointF(x + s * 0.6, y + s * 0.18) << QPointF(x + s * 0.22, y + s * 0.18)
      << QPointF(x + s * 0.22, y + s * 0.4) << QPointF(x + s * 0.5, y + s * 0.4) << QPointF(x + s * 0.5, y + s * 0.58)
      << QPointF(x + s * 0.22, y + s * 0.58) << QPointF(x + s * 0.22, y + s) << QPointF(x, y + s);
    p.setPen(QPen(QColor(230, 230, 230), 1.4));
    p.setBrush(strategy == 2 ? Qt::NoBrush : QBrush(QColor(80, 80, 80)));
    p.drawPolygon(F);
    QPen path(QColor(80, 160, 255), 1.6);
    p.setBrush(Qt::NoBrush);
    if (strategy == 2) {
        p.setPen(QPen(QColor(80, 160, 255), 2.4));
        p.drawPolygon(F);
    } else {
        const int rings = strategy == 1 ? 1 : strategy == 3 ? 3 : 4;
        // basit gösterim: içe kaydırılmış harf çizgileri
        for (int k = 1; k <= rings; ++k) {
            const double d = 3.0 * k;
            QPolygonF q;
            q << QPointF(x + d, y + d) << QPointF(x + s * 0.6 - d, y + d) << QPointF(x + s * 0.6 - d, y + s * 0.18 - d) << QPointF(x + s * 0.22 - d, y + s * 0.18 - d)
              << QPointF(x + s * 0.22 - d, y + s * 0.4 + d) << QPointF(x + s * 0.5 - d, y + s * 0.4 + d) << QPointF(x + s * 0.5 - d, y + s * 0.58 - d)
              << QPointF(x + s * 0.22 - d, y + s * 0.58 - d) << QPointF(x + s * 0.22 - d, y + s - d) << QPointF(x + d, y + s - d);
            p.setPen(strategy == 3 ? QPen(QColor(80, 160, 255), 1.0 + k * 0.6) : path);
            p.drawPolygon(q);
            if (d * 2 > s * 0.18) break;
        }
    }
    return pm;
}
}  // namespace oppic
