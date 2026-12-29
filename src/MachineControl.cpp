#include "MachineControl.h"

#include <QFile>
#include <QJSEngine>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QtMath>
#include <cmath>

namespace {
QColor cssColor(const QString &s) {
    if (s.startsWith(QLatin1String("rgba("))) {
        const QStringList p = s.mid(5, s.size() - 6).split(QLatin1Char(','));
        if (p.size() == 4) {
            QColor c(p[0].trimmed().toInt(), p[1].trimmed().toInt(), p[2].trimmed().toInt());
            c.setAlphaF(float(p[3].trimmed().toDouble()));
            return c;
        }
    }
    return QColor(s);
}
}  // namespace

// kumanda.js'deki Pen sınıfının karşılığı: tarayıcı tuvali gibi çizer
class PanelPen : public QObject {
    Q_OBJECT
public:
    QPainter *p = nullptr;
    double scale = 1;
    Q_INVOKABLE void save() { p->save(); }
    Q_INVOKABLE void restore() { p->restore(); }
    Q_INVOKABLE void beginPath() { m_path = QPainterPath(); m_path.setFillRule(Qt::WindingFill); }
    Q_INVOKABLE void closePath() { m_path.closeSubpath(); }
    Q_INVOKABLE void moveTo(double x, double y) { m_path.moveTo(x, y); }
    Q_INVOKABLE void lineTo(double x, double y) { m_path.elementCount() ? m_path.lineTo(x, y) : m_path.moveTo(x, y); }
    Q_INVOKABLE void rect(double x, double y, double w, double h) { m_path.addRect(x, y, w, h); }
    Q_INVOKABLE void roundRect(double x, double y, double w, double h, double r) { m_path.addRoundedRect(QRectF(x, y, w, h), r, r); }
    Q_INVOKABLE void arc(double x, double y, double r, double a, double b, bool ccw) {
        double sweep = b - a;
        if (std::abs(sweep) >= 2 * M_PI) {
            m_path.addEllipse(QPointF(x, y), r, r);
            return;
        }
        if (ccw && sweep > 0) sweep -= 2 * M_PI;
        if (!ccw && sweep < 0) sweep += 2 * M_PI;
        const QRectF box(x - r, y - r, 2 * r, 2 * r);
        if (!m_path.elementCount()) m_path.arcMoveTo(box, -qRadiansToDegrees(a));
        m_path.arcTo(box, -qRadiansToDegrees(a), -qRadiansToDegrees(sweep));
    }
    Q_INVOKABLE void clip() { p->setClipPath(m_path, Qt::IntersectClip); }
    Q_INVOKABLE void fill(const QString &c) { p->fillPath(m_path, color(c)); }
    Q_INVOKABLE void fillRadial(double fx, double fy, double x, double y, double r, const QVariantList &stops) {
        QRadialGradient g(QPointF(x, y), r, QPointF(fx, fy));
        for (int i = 0; i + 1 < stops.size(); i += 2) g.setColorAt(stops[i].toDouble(), color(stops[i + 1].toString()));
        p->fillPath(m_path, g);
    }
    Q_INVOKABLE void stroke(const QString &c, double w) { p->strokePath(m_path, QPen(color(c), w, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin)); }
    Q_INVOKABLE void fillRect(double x, double y, double w, double h, const QString &c) { p->fillRect(QRectF(x, y, w, h), color(c)); }
    Q_INVOKABLE void strokeRect(double x, double y, double w, double h, const QString &c, double lw) {
        p->setPen(QPen(color(c), lw, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p->setBrush(Qt::NoBrush);
        p->drawRect(QRectF(x, y, w, h));
    }
    // Harfler resmin pikseliyle seçilir; küçük mm ölçüsünde yuvarlanmaz
    Q_INVOKABLE void text(const QString &s, double x, double y, double most, const QString &font, const QString &align, const QString &c) {
        const Face &f = face(font);
        const double k = f.px / f.pixel, w = f.fm.horizontalAdvance(s) * k, sx = most > 0 && w > most ? most / w : 1;
        p->save();
        p->translate(x - (align == QLatin1String("center") ? w * sx / 2 : align == QLatin1String("right") ? w * sx : 0), y);
        p->scale(k * sx, k);
        p->setFont(f.font);
        p->setPen(color(c));
        p->drawText(QPointF(0, 0), s);
        p->restore();
    }

private:
    struct Face {
        QFont font;
        QFontMetricsF fm{QFont()};
        double px = 10;
        int pixel = 10;
    };
    const Face &face(const QString &css) {
        auto it = m_fonts.find(css);
        if (it != m_fonts.end() && m_fontScale == scale) return *it;
        if (m_fontScale != scale) m_fonts.clear();
        m_fontScale = scale;
        Face f;
        const int a = int(css.indexOf(QLatin1Char(' '))), b = int(css.indexOf(QLatin1String("px ")));
        f.px = css.mid(a + 1, b - a - 1).toDouble();
        f.pixel = std::max(1, int(std::lround(f.px * scale)));
        QStringList fam;
        for (QString n : css.mid(b + 3).split(QLatin1Char(','))) {
            n = n.trimmed().remove(QLatin1Char('"'));
            if (n == QLatin1String("monospace")) f.font.setStyleHint(QFont::Monospace);
            else if (n != QLatin1String("sans-serif") && n != QLatin1String("serif")) fam << n;
        }
        f.font.setFamilies(fam);
        f.font.setPixelSize(f.pixel);
        f.font.setWeight(QFont::Weight(std::clamp(css.left(a).toInt(), 100, 900)));
        f.fm = QFontMetricsF(f.font);
        return *m_fonts.insert(css, f);
    }
    QColor color(const QString &s) {
        const auto it = m_colors.constFind(s);
        return it != m_colors.constEnd() ? *it : *m_colors.insert(s, cssColor(s));
    }
    QPainterPath m_path;
    QHash<QString, Face> m_fonts;
    QHash<QString, QColor> m_colors;
    double m_fontScale = 0;
};

// Kumandadan programa giden komut
class PanelOut : public QObject {
    Q_OBJECT
public:
    explicit PanelOut(MachineControl *c) : m_c(c) {}
    Q_INVOKABLE void send(const QString &c) { emit m_c->command(c); }

private:
    MachineControl *m_c;
};

struct MachineControl::Impl {
    QJSEngine js;
    PanelPen pen;
    QJSValue penJs, lib;
    mutable QJSValue st;
    QJSValue call(const char *f, const QJSValueList &a = {}) const {
        if (!st.isObject()) return {};
        const QJSValue r = st.property(QLatin1String(f)).callWithInstance(st, a);
        if (r.isError()) qWarning("Kumanda (%s): %s, satır %d", f, qPrintable(r.toString()), r.property(QStringLiteral("lineNumber")).toInt());
        return r;
    }
};

MachineControl::MachineControl(const Setup &s, QObject *parent) : QObject(parent), d(std::make_unique<Impl>()) {
    QFile f(QStringLiteral(":/tezgah/kumanda.js"));
    if (!f.open(QIODevice::ReadOnly)) return;
    d->js.globalObject().setProperty(QStringLiteral("Tezgah"), d->js.newObject());
    if (const QJSValue r = d->js.evaluate(QString::fromUtf8(f.readAll()), QStringLiteral("kumanda.js")); r.isError()) {
        qWarning("Kumanda: %s, satır %d", qPrintable(r.toString()), r.property(QStringLiteral("lineNumber")).toInt());
        return;
    }
    d->lib = d->js.globalObject().property(QStringLiteral("Tezgah"));
    QJSEngine::setObjectOwnership(&d->pen, QJSEngine::CppOwnership);
    d->penJs = d->lib.property(QStringLiteral("pen")).call({d->js.newQObject(&d->pen)});
    static const char *kinds[] = {"mill", "lathe", "wire"};
    QJSValue home = d->js.newObject();  // eksen sırası ekrandaki sıradır
    for (const QString &a : s.axes) home.setProperty(a, s.home.value(a).toDouble());
    QJSValue cfg = d->js.newObject();
    cfg.setProperty(QStringLiteral("kind"), QLatin1String(kinds[s.kind]));
    cfg.setProperty(QStringLiteral("home"), home);
    auto *out = new PanelOut(this);
    out->setParent(this);
    QJSEngine::setObjectOwnership(out, QJSEngine::CppOwnership);
    d->st = d->lib.property(QStringLiteral("create")).call({cfg, d->js.newQObject(out)});
    if (d->st.isError()) qWarning("Kumanda: %s", qPrintable(d->st.toString()));
    setLimits(s);
}

MachineControl::~MachineControl() = default;

bool MachineControl::ok() const { return d->st.isObject() && !d->st.isError(); }

void MachineControl::setLimits(const Setup &s) {
    if (!ok()) return;
    QJSValue cfg = d->st.property(QStringLiteral("cfg")), home = cfg.property(QStringLiteral("home"));
    for (const QString &a : s.axes) home.setProperty(a, s.home.value(a).toDouble());
    cfg.setProperty(QStringLiteral("limit"), d->js.toScriptValue(s.limit));
    cfg.setProperty(QStringLiteral("mz"), d->js.toScriptValue(s.machineZero));
    cfg.setProperty(QStringLiteral("rapid"), s.rapid);
    cfg.setProperty(QStringLiteral("jog"), s.jog);
    cfg.setProperty(QStringLiteral("smax"), s.smax);
}

void MachineControl::setProgram(const QString &text, const QString &name, const std::vector<Seg> &path) {
    QJSValue a = d->js.newArray(uint(path.size() * 5));
    quint32 i = 0;
    for (const Seg &s : path)
        for (double v : {s.rapid ? 1.0 : 0.0, s.x0, s.y0, s.x1, s.y1}) a.setProperty(i++, v);
    d->call("program", {text, name, a});
}

void MachineControl::setTools(const QStringList &rows, const QList<int> &numbers) {
    if (!ok()) return;
    QJSValue a = d->js.newArray(uint(rows.size()));
    for (int i = 0; i < rows.size(); ++i) {
        QJSValue q = d->js.newArray(2);
        q.setProperty(0, i < numbers.size() ? numbers[i] : -1);
        q.setProperty(1, rows[i]);
        a.setProperty(quint32(i), q);
    }
    d->st.property(QStringLiteral("cfg")).setProperty(QStringLiteral("tools"), a);
}

void MachineControl::sync(const QVariantMap &state) { d->call("sync", {d->js.toScriptValue(state)}); }
void MachineControl::setRunning(bool on) { d->call("play", {on}); }
bool MachineControl::tick(double s) { return d->call("tick", {s}).toBool(); }

void MachineControl::press(const QString &c) {
    if (!ok()) return;
    d->st.setProperty(QStringLiteral("flash"), c);
    d->call("press", {c});
}

void MachineControl::release() {
    if (!ok()) return;
    d->st.setProperty(QStringLiteral("jogging"), QString());
    d->st.setProperty(QStringLiteral("flash"), QString());
    d->st.setProperty(QStringLiteral("ver"), version() + 1);
}

QVariant MachineControl::value(const QString &n) const { return ok() ? d->st.property(n).toVariant() : QVariant(); }
double MachineControl::axis(const QString &n) const { return ok() ? d->st.property(QStringLiteral("ax")).property(n).toNumber() : 0; }
bool MachineControl::manual() const { return ok() && d->st.property(QStringLiteral("manual")).toBool(); }
int MachineControl::version() const { return ok() ? d->st.property(QStringLiteral("ver")).toInt() : 0; }
QString MachineControl::signature() const { return d->call("sig").toString(); }

QImage MachineControl::draw(const QString &face, QSizeF mm, double scale, std::vector<Region> &regions) {
    regions.clear();
    QImage im(std::max(1, int(std::lround(mm.width() * scale))), std::max(1, int(std::lround(mm.height() * scale))), QImage::Format_RGBA8888_Premultiplied);
    im.fill(Qt::transparent);
    if (!ok()) return im;
    QPainter p(&im);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.scale(scale, scale);
    d->pen.p = &p;
    d->pen.scale = scale;
    const QJSValue r = d->call("draw", {face, d->penJs, mm.width(), mm.height()});
    d->pen.p = nullptr;
    const int n = r.property(QStringLiteral("length")).toInt();
    for (int i = 0; i + 4 < n; i += 5) {
        const auto v = [&](int k) { return r.property(quint32(i + k)).toNumber(); };
        regions.push_back({QRectF(v(0), v(1), v(2), v(3)), r.property(quint32(i + 4)).toString()});
    }
    return im;
}

#include "MachineControl.moc"
