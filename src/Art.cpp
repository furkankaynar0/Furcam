#include "Art.h"
#include "Theme.h"

#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>

#include <algorithm>
#include <cmath>

namespace {
// Alfa maskesi: 96 px kaynaktan istenen boya küçültülür, sonra boyanır
class LineEngine : public QIconEngine {
public:
    LineEngine(QString name, QColor color) : m_name(std::move(name)), m_color(color) {}

    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        const qreal dpr = p->device() ? p->device()->devicePixelRatio() : 1.0;
        p->drawPixmap(rect.topLeft(), scaledPixmap(rect.size() * dpr, mode, state, dpr));
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override { return scaledPixmap(size, mode, state, 1.0); }
    // size: aygıt pikseli
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State, qreal dpr) override {
        const QPalette pal = QApplication::palette();
        QColor c = m_color.isValid() ? m_color : pal.color(QPalette::Active, QPalette::ButtonText);
        if (mode == QIcon::Disabled) c = pal.color(QPalette::Disabled, QPalette::ButtonText);
        // m_*: iki renkli simge (kırmızı kısımlar programın vurgu rengi olur)
        const bool duo = m_name.startsWith(QLatin1String("m_")) && !m_color.isValid();
        const QColor c2 = duo && mode != QIcon::Disabled ? currentTheme().ribbon.accentBright : c;
        const QString key = QStringLiteral("cizgi:%1:%2x%3:%4:%5:%6").arg(m_name).arg(size.width()).arg(size.height()).arg(c.name()).arg(dpr).arg(c2.name());
        QPixmap pm;
        if (QPixmapCache::find(key, &pm)) return pm;
        const QImage src(QStringLiteral(":/ikon/%1.png").arg(m_name));
        QImage out(size, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        if (!src.isNull() && !size.isEmpty()) {
            const QImage s = src.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QPainter p(&out);
            p.drawImage((size.width() - s.width()) / 2, (size.height() - s.height()) / 2, s);
            if (!duo) {
                p.setCompositionMode(QPainter::CompositionMode_SourceIn);
                p.fillRect(out.rect(), c);
            }
            p.end();
            for (int y = 0; duo && y < out.height(); ++y) {
                QRgb *l = reinterpret_cast<QRgb *>(out.scanLine(y));
                for (int x = 0; x < out.width(); ++x) {
                    const int a = qAlpha(l[x]);
                    if (!a) continue;
                    const double k = std::min(1.0, double(qRed(l[x])) / a);
                    auto ch = [&](int u, int v) { return int((u * (1 - k) + v * k) * a / 255.0 + 0.5); };
                    l[x] = qRgba(ch(c.red(), c2.red()), ch(c.green(), c2.green()), ch(c.blue(), c2.blue()), a);
                }
            }
        }
        pm = QPixmap::fromImage(out);
        pm.setDevicePixelRatio(dpr);
        QPixmapCache::insert(key, pm);
        return pm;
    }
    QIconEngine *clone() const override { return new LineEngine(*this); }

private:
    QString m_name;
    QColor m_color;
};
}  // namespace

namespace art {

QIcon line(const QString &name, const QColor &color) { return QIcon(new LineEngine(name, color)); }

QIcon picture(const QString &name) {
    const QString f = QStringLiteral(":/resim/%1.png").arg(name);
    return QFile::exists(f) ? QIcon(f) : QIcon();
}

QPixmap canvas(int w, int h, const QColor &fill) {
    const qreal dpr = std::max<qreal>(1.0, qApp->devicePixelRatio());
    QPixmap pm(int(std::ceil(w * dpr)), int(std::ceil(h * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(fill);
    return pm;
}

void loadFonts() {
    static bool done = false;
    if (done) return;
    done = true;
    for (const char *f : {"FurCamSans-Regular", "FurCamSans-Bold", "FurCamSansDar-Regular", "FurCamSansDar-Bold", "FurCamMono-Regular", "FurCamMono-Bold"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/yazi/%1.ttf").arg(QLatin1String(f)));
}

QFont uiFont() {
    QFont f(QStringLiteral("FurCam Sans"));
    f.setPointSizeF(10.5);
    return f;
}

QString condensed() { return QStringLiteral("FurCam Sans Dar"); }

QFont mono(double pt) {
    QFont f(QStringLiteral("FurCam Mono"));
    f.setStyleHint(QFont::Monospace);
    f.setPointSizeF(pt);
    return f;
}

}  // namespace art
