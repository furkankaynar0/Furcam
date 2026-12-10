#include "Theme.h"

#include <QApplication>
#include <QPainter>
#include <QPixmap>
#include <QStyleFactory>

namespace {
QPalette makePalette(QColor window, QColor base, QColor alt, QColor text, QColor button, QColor highlight, QColor highlightText, bool dark) {
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alt);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, text);
    p.setColor(QPalette::Highlight, highlight);
    p.setColor(QPalette::HighlightedText, highlightText);
    p.setColor(QPalette::ToolTipBase, dark ? QColor(50, 54, 60) : QColor(255, 255, 225));
    p.setColor(QPalette::ToolTipText, dark ? QColor(230, 232, 236) : QColor(20, 20, 20));
    p.setColor(QPalette::PlaceholderText, dark ? QColor(140, 146, 156) : QColor(130, 136, 146));
    p.setColor(QPalette::Link, highlight.lighter(dark ? 140 : 100));
    p.setColor(QPalette::Light, button.lighter(150));
    p.setColor(QPalette::Midlight, button.lighter(120));
    p.setColor(QPalette::Mid, button.darker(130));
    p.setColor(QPalette::Dark, button.darker(170));
    p.setColor(QPalette::Shadow, QColor(0, 0, 0));
    const QColor dis = dark ? QColor(110, 116, 126) : QColor(160, 166, 176);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(QPalette::Disabled, role, dis);
    return p;
}
}  // namespace

const std::vector<Theme> &themes() {
    static const std::vector<Theme> list = [] {
        std::vector<Theme> v;
        {
            Theme t;
            t.name = QStringLiteral("Açık (varsayılan)");
            t.description = QStringLiteral("Beyaz şerit, mavi vurgular");
            t.palette = makePalette(QColor(238, 240, 243), Qt::white, QColor(244, 246, 249), QColor(30, 36, 46), QColor(240, 242, 245),
                                    QColor(48, 132, 214), Qt::white, false);
            v.push_back(t);
        }
        {
            Theme t;
            t.name = QStringLiteral("Koyu");
            t.description = QStringLiteral("Göz yormayan koyu gri, gece çalışması için");
            t.dark = true;
            t.palette = makePalette(QColor(45, 48, 53), QColor(33, 36, 40), QColor(40, 43, 48), QColor(222, 226, 232), QColor(58, 62, 68),
                                    QColor(52, 130, 210), Qt::white, true);
            t.ribbon = RibbonColors{QColor(38, 41, 46), QColor(50, 54, 60), QColor(70, 75, 84), QColor(222, 226, 232), QColor(150, 158, 170),
                                    QColor(40, 110, 190), QColor(110, 175, 245), QColor(66, 82, 104), QColor(100, 106, 116)};
            v.push_back(t);
        }
        {
            Theme t;
            t.name = QStringLiteral("Mavi");
            t.description = QStringLiteral("Mavi tonlu şerit ve paneller (EdgeCAM benzeri)");
            t.palette = makePalette(QColor(222, 232, 245), QColor(250, 252, 255), QColor(236, 243, 251), QColor(20, 40, 70), QColor(226, 236, 248),
                                    QColor(31, 95, 168), Qt::white, false);
            t.ribbon = RibbonColors{QColor(204, 221, 242), QColor(240, 246, 253), QColor(160, 188, 222), QColor(18, 42, 80), QColor(60, 90, 130),
                                    QColor(23, 77, 145), QColor(23, 77, 145), QColor(196, 220, 248), QColor(150, 165, 185)};
            v.push_back(t);
        }
        {
            Theme t;
            t.name = QStringLiteral("Grafit");
            t.description = QStringLiteral("Orta gri, turuncu vurgulu atölye teması");
            t.palette = makePalette(QColor(200, 203, 208), QColor(236, 238, 241), QColor(222, 225, 229), QColor(25, 28, 32), QColor(210, 213, 218),
                                    QColor(220, 120, 40), Qt::white, false);
            t.ribbon = RibbonColors{QColor(178, 182, 189), QColor(226, 228, 232), QColor(150, 155, 163), QColor(25, 28, 32), QColor(70, 75, 84),
                                    QColor(205, 105, 30), QColor(185, 90, 20), QColor(240, 205, 170), QColor(130, 135, 142)};
            v.push_back(t);
        }
        {
            Theme t;
            t.name = QStringLiteral("Çelik Yeşil");
            t.description = QStringLiteral("Yumuşak yeşil tonlar, yeşil vurgu");
            t.palette = makePalette(QColor(228, 236, 231), QColor(250, 253, 251), QColor(238, 245, 240), QColor(24, 44, 34), QColor(232, 240, 235),
                                    QColor(46, 140, 90), Qt::white, false);
            t.ribbon = RibbonColors{QColor(214, 228, 219), QColor(246, 251, 248), QColor(170, 196, 180), QColor(22, 48, 34), QColor(70, 100, 84),
                                    QColor(34, 120, 76), QColor(28, 110, 66), QColor(204, 232, 214), QColor(150, 170, 158)};
            v.push_back(t);
        }
        return v;
    }();
    return list;
}

QIcon themeSwatch(const Theme &t) {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(90, 96, 106), 1));
    p.setBrush(t.palette.color(QPalette::Window));
    p.drawRoundedRect(QRectF(1.5, 1.5, 29, 29), 4, 4);
    p.setPen(Qt::NoPen);
    p.setBrush(t.ribbon.accent);
    p.drawRect(QRectF(2, 2, 28, 7));
    p.setBrush(t.ribbon.page);
    p.drawRect(QRectF(2, 9, 28, 8));
    p.setBrush(t.palette.color(QPalette::Base));
    p.drawRect(QRectF(4, 19, 10, 10));
    p.setBrush(QColor(37, 40, 48));
    p.drawRect(QRectF(16, 19, 13, 10));
    p.setBrush(t.palette.color(QPalette::Highlight));
    p.drawEllipse(QPointF(22.5, 24), 2.5, 2.5);
    return QIcon(pm);
}

void applyAppTheme(const Theme &t) {
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QApplication::setPalette(t.palette);
}
