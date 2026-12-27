#include "TrialDialog.h"
#include "NcPanel.h"
#include "WireClamp.h"
#include "WireContour.h"
#include "WirePick.h"
#include "WireDialog.h"
#include "WireDbFind.h"
#include "NcSaveCheck.h"
#include "SafeFile.h"
#include "Art.h"
#include "Theme.h"
#include <QLinearGradient>
#include <QCheckBox>
#include <QMouseEvent>
#include <functional>
#include <algorithm>
#include <QTableWidget>
#include <QTabWidget>
#include <QStandardPaths>
#include <QProgressDialog>
#include <QProcess>
#include <QLocale>
#include <QHeaderView>
#include <QDir>
#include <QCoreApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QButtonGroup>
#include <QMouseEvent>
#include <QQuaternion>
#include <QVector3D>
#include <QWheelEvent>
#include <QJsonArray>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QTextDocument>
#include <QToolButton>
#include "Measure.h"
#include <QVBoxLayout>
#include <cmath>

// Kesimin kesiti: ağız, açı ve kalınlık (kesim listesinin altında)
class WireSection : public QWidget {
public:
    struct Section {
        double h = 0, land = 0, angle = 0;  // kalınlık, dik ağız, açı (artı: altı geniş)
        bool bottom = false, punch = false;
        QString title;
    };
    WireSection() {
        setFixedHeight(170);
        hide();
    }
    void set(const Section &v) {
        s = v;
        setVisible(s.h > 0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        const RibbonColors &c = currentTheme().ribbon;
        const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        g.setPen(QPen(c.border, 1));
        g.setBrush(c.field);
        g.drawRoundedRect(card, 3, 3);
        const double top = card.top() + 34, bot = card.bottom() - 16, l = card.left() + 14, r = card.right() - 70, mid = (l + r) / 2, half = 30;
        const double land = s.land > 0 ? std::clamp(s.land / s.h, 0.08, 0.9) * (bot - top) : 0;
        const double lean = s.angle == 0 ? 0 : (s.angle > 0 ? 1 : -1) * std::clamp(8 + std::fabs(s.angle) * 2.5, 9.0, 22.0);  // göze görünsün diye abartılı
        // Boşluğun yarı genişliği üstten alta
        std::vector<QPointF> w = s.land <= 0 ? std::vector<QPointF>{{half, top}, {half + lean, bot}}
                                 : s.bottom  ? std::vector<QPointF>{{half + std::fabs(lean), top}, {half, bot - land}, {half, bot}}
                                             : std::vector<QPointF>{{half, top}, {half, top + land}, {half + std::fabs(lean), bot}};
        const QColor steel = s.punch ? QColor(0xF09A3E) : QColor(0x4B8DE0);
        QPolygonF gap;
        for (const QPointF &p : w) gap << QPointF(mid - p.x(), p.y());
        for (size_t i = w.size(); i-- > 0;) gap << QPointF(mid + w[i].x(), w[i].y());
        QPainterPath plate, hole;
        plate.addRect(QRectF(QPointF(l, top), QPointF(r, bot)));
        hole.addPolygon(gap);
        hole.closeSubpath();
        g.setPen(Qt::NoPen);
        const QPainterPath body = s.punch ? hole : plate.subtracted(hole);
        g.fillPath(body, QColor(steel.red(), steel.green(), steel.blue(), 70));
        g.fillPath(body, QBrush(QColor(steel.red(), steel.green(), steel.blue(), 120), Qt::BDiagPattern));
        g.setPen(QPen(steel, 2));
        g.setBrush(Qt::NoBrush);
        for (int k : {-1, 1}) {
            QPolygonF line;
            for (const QPointF &p : w) line << QPointF(mid + k * p.x(), p.y());
            g.drawPolyline(line);
        }
        g.setPen(c.text);
        g.drawText(QRectF(card.left() + 14, card.top() + 8, card.width() - 20, 20), Qt::AlignLeft | Qt::AlignVCenter, s.title);
        g.setPen(c.dim);
        const auto dim = [&](double y0, double y1, const QString &text) {
            const double x = r + 8;
            g.drawLine(QPointF(x, y0), QPointF(x, y1));
            g.drawLine(QPointF(x - 3, y0), QPointF(x + 3, y0));
            g.drawLine(QPointF(x - 3, y1), QPointF(x + 3, y1));
            g.drawText(QRectF(x + 6, (y0 + y1) / 2 - 10, 46, 20), Qt::AlignLeft | Qt::AlignVCenter, text);
        };
        const auto n = [](double v) { return QString::number(v, 'g', 4); };
        if (s.land > 0) {
            const double y = s.bottom ? bot - land : top + land;
            dim(top, y, n(s.bottom ? s.h - s.land : s.land));
            dim(y, bot, n(s.bottom ? s.land : s.h - s.land));
        } else {
            dim(top, bot, n(s.h));
        }
    }

private:
    Section s;
};

// Konturları, giriş çizgilerini ve kesim sırasını gösteren 2B önizleme
class WirePreview : public QWidget {
public:
    explicit WirePreview(const Drawing2D &d, QWidget *p = nullptr) : QWidget(p), m_d(d) {
        setMinimumSize(420, 320);
        setAutoFillBackground(false);
        setMouseTracking(true);
        setFocusPolicy(Qt::ClickFocus);
        const auto view = [this](const QString &text, const QString &tip, const QQuaternion &q) {
            auto *b = new QToolButton(this);
            b->setText(text);
            b->setToolTip(tip);
            b->setCursor(Qt::ArrowCursor);
            connect(b, &QToolButton::clicked, this, [this, q] { look(q); });
            return b;
        };
        m_top = view(QStringLiteral("Üstten"), QStringLiteral("Üstten bakış (T). Sol tuşla sürükleyince döner, orta ya da sağ tuşla kayar, teker büyütür."), {});
        m_iso = view(QStringLiteral("3B"), QStringLiteral("Çapraz bakış"), kIso);
        m_front = view(QStringLiteral("Ön"), QStringLiteral("Önden bakış"), QQuaternion::fromAxisAndAngle(1, 0, 0, -90));
        m_side = view(QStringLiteral("Sağ"), QStringLiteral("Sağdan bakış"), QQuaternion::fromAxisAndAngle(1, 0, 0, -90) * QQuaternion::fromAxisAndAngle(0, 0, 1, -90));
        m_ruler = new QToolButton(this);
        m_ruler->setText(QStringLiteral("Ölç"));
        m_ruler->setIcon(art::line(QStringLiteral("ruler")));
        m_ruler->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_ruler->setCheckable(true);
        m_ruler->setCursor(Qt::ArrowCursor);
        m_ruler->setToolTip(QStringLiteral("Çizimde iki yer arası uzaklık, çap, çizgi boyu ve açı"));
        connect(m_ruler, &QToolButton::toggled, this, [this](bool on) {
            m_picks.clear();
            setCursor(on || m_guide.on ? Qt::CrossCursor : Qt::ArrowCursor);
            update();
        });
    }
    static constexpr double kDown = 16;  // üstte bakış düğmelerine yer
    static inline const QQuaternion kIso = QQuaternion::fromAxisAndAngle(1, 0, 0, -58) * QQuaternion::fromAxisAndAngle(0, 0, 1, 35);
    // Bakış: üstten (birim) ya da serbest; büyütme ve kaydırma da sıfırlanır
    void look(const QQuaternion &q) {
        m_rot = q;
        m_fit = true;
        m_zoom = 1;
        m_pan = {};
        update();
    }
    void orbit(double dx, double dy) {
        m_rot = (QQuaternion::fromAxisAndAngle(0, 1, 0, float(dx * 0.5)) * QQuaternion::fromAxisAndAngle(1, 0, 0, float(dy * 0.5)) * m_rot).normalized();
        update();
    }
    void setHeight(double h) { m_h = h; }
    // Ekrandaki yer: çizim z = 0 düzleminde, parçanın üstü z = kalınlık
    QPointF toScreen(QPointF p, double z = 0) const {
        const QVector3D v = m_rot.rotatedVector(QVector3D(float(p.x() - m_mid.x()), float(p.y() - m_mid.y()), float(z)));
        return QPointF(width() / 2.0 + v.x() * m_sc, height() / 2.0 + kDown - v.y() * m_sc) + m_pan;
    }
    // Tıklanan yer, çizim düzleminde. Çizime yandan bakılıyorsa yer belli olmaz: false
    bool toDrawing(QPointF s, QPointF &w) const {
        const QPointF o = toScreen(m_mid), x = toScreen(m_mid + QPointF(1, 0)) - o, y = toScreen(m_mid + QPointF(0, 1)) - o, d = s - o;
        const double det = x.x() * y.y() - x.y() * y.x();
        if (m_sc <= 0 || std::fabs(det) < 0.05 * m_sc * m_sc) return false;
        w = m_mid + QPointF((d.x() * y.y() - d.y() * y.x()) / det, (x.x() * d.y() - x.y() * d.x()) / det);
        return true;
    }

    // Tıklayarak seçerken gösterilenler
    struct Guide {
        bool on = false;
        int item = -1, hover = -1;                          // seçilen ve imlecin altındaki şekil
        std::vector<QPointF> upper;                         // 4 eksen: yerine konmuş üst şekil
        std::vector<std::pair<QPointF, QPointF>> wires;     // 4 eksen: telin alt ve üst yeri
        bool hasStart = false, hasMark = false, bad = false;
        QPointF start, mark;
        QString text;
    };
    void setGuide(const Guide &g) {
        if (g.on != m_guide.on && !m_ruler->isChecked()) setCursor(g.on ? Qt::CrossCursor : Qt::ArrowCursor);
        m_guide = g;
        update();
    }
    const Guide &guide() const { return m_guide; }
    QToolButton *ruler() const { return m_ruler; }
    void measureAt(QPointF w, double tol) {
        const measure::Pick2D p = measure::pick2D(m_d, w, tol);
        if (!p.ok) return;
        if (m_picks.size() >= 2) m_picks.clear();
        m_picks.push_back(p);
        update();
    }
    measure::Result measured() const {
        return m_picks.empty() ? measure::Result() : m_picks.size() == 1 ? measure::describe2D(m_picks[0]) : measure::between2D(m_picks[0], m_picks[1]);
    }
    void setCuts(std::vector<wire::Cut> c, const wire::Settings &s) {
        m_cuts = std::move(c);
        m_s = s;
        m_tabs.clear();
        for (const wire::Run &r : wire::schedule(m_cuts, s).runs)
            if (r.tab && r.pass == 1) m_tabs.push_back(wire::tessellateSegs(r.on, r.segs, 0.02));
        m_names = wireui::contourNames(m_d);
        m_colors.clear();
        for (const wire::Cut &c : m_cuts) m_colors.push_back(wireui::contourColor(m_d.items[size_t(c.item)], c.of(s)));
        update();
    }
    // Sınama: çizimdeki yere fareyle gerçekten tıklar
    void poke(QPointF w) {
        const QPointF at = toScreen(w);
        for (QEvent::Type t : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            const bool move = t == QEvent::MouseMove;
            QMouseEvent e(t, at, mapToGlobal(at), move ? Qt::NoButton : Qt::LeftButton, t == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(this, &e);
        }
    }
    void isoView() { look(kIso); }
    void setHighlight(std::vector<int> h) {
        m_hl = std::move(h);
        update();
    }
    std::function<void(QPointF, bool, bool)> onPick;  // tıklanan çizim noktası, sağ tık mı, çift tık mı
    std::function<void(QPointF)> onHover;
    double scale() const { return m_sc; }

protected:
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        QPointF w;
        m_dragged = true;  // bırakınca ikinci kez tıklanmış sayılmaz
        m_last = m_press = e->position();
        if (e->button() == Qt::MiddleButton) look({});
        else if (e->button() == Qt::LeftButton && toDrawing(e->position(), w)) {
            if (m_ruler->isChecked()) measureAt(w, 9 / m_sc);
            else if (onPick) onPick(w, false, !m_guide.on);
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        m_last = m_press = e->position();
        m_dragged = false;
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        const QPointF d = e->position() - m_last;
        m_last = e->position();
        if (!(e->buttons() & (Qt::LeftButton | Qt::MiddleButton | Qt::RightButton))) {
            QPointF w;
            if (m_guide.on && onHover && !m_ruler->isChecked() && toDrawing(e->position(), w)) onHover(w);
            return;
        }
        if ((e->position() - m_press).manhattanLength() > 3) m_dragged = true;
        if (!m_dragged) return;
        if (e->buttons() & Qt::LeftButton) return orbit(d.x(), d.y());
        m_pan += d;
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        QPointF w;
        if (m_dragged || e->button() == Qt::MiddleButton) return;
        const bool right = e->button() == Qt::RightButton, at = toDrawing(e->position(), w);
        if (m_ruler->isChecked()) {
            if (right) m_picks.clear(), update();
            else if (at) measureAt(w, 9 / m_sc);
        } else if (onPick && (at || right)) {
            onPick(w, right, false);
        }
    }
    void wheelEvent(QWheelEvent *e) override {
        const double was = m_zoom;
        m_zoom = std::clamp(m_zoom * std::pow(1.2, e->angleDelta().y() / 120.0), 0.2, 400.0);
        const QPointF c(width() / 2.0, height() / 2.0 + kDown), p = e->position();
        m_pan = p - c - (p - c - m_pan) * (m_zoom / was);  // farenin altındaki yer ekranda kalır
        update();
    }

    void resizeEvent(QResizeEvent *) override {
        m_ruler->adjustSize();
        int x = width() - 10;
        for (QToolButton *b : {m_ruler, m_side, m_front, m_iso, m_top}) {
            b->adjustSize();
            b->resize(b->width(), m_ruler->height());
            b->move(x -= b->width(), 10);
            x -= 6;
        }
    }
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        const Theme &th = currentTheme();
        QLinearGradient bg(0, 0, 0, height());
        const auto [top, bottom] = flatView();
        bg.setColorAt(0, top);
        bg.setColorAt(1, bottom);
        g.fillRect(rect(), bg);
        const QColor ink = th.ribbon.text, dimInk = th.ribbon.dim;
        QPointF mn, mx;
        if (!m_d.bounds(mn, mx)) {
            g.setPen(dimInk);
            g.drawText(rect(), Qt::AlignCenter, QStringLiteral("Çizim yok"));
            return;
        }
        for (const auto &c : m_cuts) {
            mn.setX(std::min(mn.x(), c.start.x())); mn.setY(std::min(mn.y(), c.start.y()));
            mx.setX(std::max(mx.x(), c.start.x())); mx.setY(std::max(mx.y(), c.start.y()));
        }
        mn.setX(std::min(mn.x(), 0.0)); mn.setY(std::min(mn.y(), 0.0));
        mx.setX(std::max(mx.x(), 0.0)); mx.setY(std::max(mx.y(), 0.0));
        const double w = std::max(1e-3, mx.x() - mn.x()), h = std::max(1e-3, mx.y() - mn.y());
        double sc = std::min((width() - 40) / w, (height() - 80) / h) * m_zoom;
        m_sc = sc;
        m_mid = (mn + mx) / 2;
        if (m_fit) {  // çapraz bakışta parçanın üstü de ekrana sığar
            m_fit = false;
            QRectF box;
            for (int k = 0; k < 8; ++k) {
                const QPointF at = toScreen({k & 1 ? mx.x() : mn.x(), k & 2 ? mx.y() : mn.y()}, k & 4 ? m_h : 0);
                box = k ? box.united(QRectF(at, QSizeF(1e-3, 1e-3))) : QRectF(at, QSizeF(1e-3, 1e-3));
            }
            const double z = std::min((width() - 40) / box.width(), (height() - 80) / box.height());
            const QPointF c(width() / 2.0, height() / 2.0 + kDown);
            if (std::fabs(z - 1) > 0.01 || (box.center() - c).manhattanLength() > 2) {
                m_zoom = z;
                m_pan = (c - box.center()) * z;
                sc *= z;
                m_sc = sc;
            }
        }
        const bool tilted = std::fabs(m_rot.rotatedVector(QVector3D(0, 0, 1)).z()) < 0.9999f;
        auto T = [&](QPointF p) { return toScreen(p); };
        auto poly = [&](const std::vector<QPointF> &pts) {
            QPainterPath pp(T(pts.front()));
            for (size_t i = 1; i < pts.size(); ++i) pp.lineTo(T(pts[i]));
            return pp;
        };
        // sıfır noktası
        g.setPen(QPen(th.ribbon.ok, 1));
        const QPointF z = T({0, 0});
        g.drawLine(z, T({18 / sc, 0}));
        g.drawLine(z, T({0, 18 / sc}));
        g.drawText(z + QPointF(4, 14), QStringLiteral("X0 Y0"));
        g.setPen(QPen(dimInk, 1));
        for (const auto &pl : m_d.items) {
            if (pl.pts.size() < 2) continue;
            QPainterPath pp(T(pl.pts.front()));
            for (size_t i = 1; i < pl.pts.size(); ++i) pp.lineTo(T(pl.pts[i]));
            if (pl.closed) pp.closeSubpath();
            g.drawPath(pp);
        }
        QPointF prev = QPointF(0, 0);
        int k = 1;
        for (size_t ci = 0; ci < m_cuts.size(); ++ci) {
            const wire::Cut &c = m_cuts[ci];
            const QColor col = m_colors[ci];
            g.setPen(QPen(dimInk, 1, Qt::DotLine));
            g.drawLine(T(prev), T(c.start));
            const auto pts = wire::tessellate(c, 0.02);
            QPainterPath pp(T(pts.front()));
            for (size_t i = 1; i < pts.size(); ++i) pp.lineTo(T(pts[i]));
            if (!c.open && !c.cont) g.fillPath(pp, QColor(col.red(), col.green(), col.blue(), 34));
            g.setPen(QPen(col, 2.4));
            g.drawPath(pp);
            if (tilted && !c.xyuv() && !c.open && m_h > 0) {  // döndürülünce kesilen duvar görünür
                const wire::Settings &own = c.of(m_s);
                const double at = std::clamp(wire::refPlane(own, m_h), 0.0, m_h), k = std::tan(c.taper * M_PI / 180);
                const bool bottom = own.landBottom;
                const double z0 = c.relief && bottom ? at : c.cont && !bottom ? at : 0, z1 = c.relief && !bottom ? at : c.cont && bottom ? at : m_h;
                const std::vector<QPointF> ring = wire::tessellate(c, 0.05);
                paintWall(g, flare(ring, (at - z0) * k), z0, flare(ring, (at - z1) * k), z1, col);
            }
            if (c.xyuv()) {  // 4 eksen: üst profil ve birkaç tel çizgisi
                g.setPen(QPen(QColor(230, 90, 230), 1.5, Qt::DashLine));
                const double top = m_h;
                if (tilted) paintWall(g, c.lower, 0, c.upper, top, QColor(0xC040C0));
                QPainterPath up(toScreen(c.upper.front(), top));
                for (size_t i = 1; i < c.upper.size(); ++i) up.lineTo(toScreen(c.upper[i], top));
                g.drawPath(up);
                g.setPen(QPen(QColor(230, 90, 230, 110), 1));
                const size_t stepN = std::max<size_t>(1, c.lower.size() / 24);
                for (size_t i = 0; i < c.lower.size(); i += stepN) g.drawLine(T(c.lower[i]), toScreen(c.upper[i], top));
            }
            if (c.open) {
                g.setPen(QPen(QColor(0xF0641E), 1.5));
                g.drawLine(T(c.segs.empty() ? c.entry : c.segs.back().end), T(c.finish));
            }
            if (!c.rough.empty()) {
                g.setPen(QPen(col, 0.7));
                g.drawPath(poly(wire::tessellateSegs(c.start, c.rough, 0.02)));
            }
            g.setPen(QPen(QColor(0xF0641E), 1.5));
            if (c.lead.empty()) g.drawLine(T(c.start), T(c.entry));
            else g.drawPath(poly(wire::tessellateSegs(c.start, c.lead, 0.01)));
            g.setBrush(QColor(230, 70, 70));
            g.setPen(Qt::NoPen);
            g.drawEllipse(T(c.start), 3.5, 3.5);
            g.setBrush(Qt::NoBrush);
            g.setPen(ink);
            if (!c.cont) g.drawText(T(c.start) + QPointF(5, -5), QString::number(k++));  // ağızlı matriste iki kesim tek kontur
            prev = c.start;
        }
        // Adlar: büyük konturda ortada (girişle çakışmasın diye biraz aşağıda), küçükte dışında
        QFont nameFont = font();
        nameFont.setBold(true);
        const QFontMetricsF nm(nameFont);
        g.setFont(nameFont);
        g.setPen(ink);
        for (const auto &c : m_cuts) {
            if (c.cont) continue;
            QPointF a, b;
            m_d.items[size_t(c.item)].bounds(a, b);
            const QString &n = m_names[size_t(c.item)];
            const double nw = nm.horizontalAdvance(n);
            const QPointF at = T({(a.x() + b.x()) / 2, (a.y() + b.y()) / 2}), ur = T(b);
            if (!c.open && (b.x() - a.x()) * sc > nw + 40 && (b.y() - a.y()) * sc > 60) g.drawText(QPointF(at.x() - nw / 2, at.y() + 20), n);
            else g.drawText(QPointF(ur.x() + 4, ur.y() + 4), n);
        }
        g.setFont(font());
        for (const auto &t : m_tabs) {
            g.setPen(QPen(QColor(0xE8, 0xB1, 0x00), 7, Qt::SolidLine, Qt::FlatCap));
            g.drawPath(poly(t));
        }
        // Unsur ağacında seçilen konturlar
        g.setBrush(Qt::NoBrush);
        g.setPen(QPen(QColor(0xF0A01E), 4));
        for (int i : m_hl) {
            if (i < 0 || i >= int(m_d.items.size()) || m_d.items[size_t(i)].pts.size() < 2) continue;
            const Polyline2D &pl = m_d.items[size_t(i)];
            QPainterPath pp = poly(pl.pts);
            if (pl.closed) pp.closeSubpath();
            g.drawPath(pp);
        }
        if (m_guide.on) paintGuide(g);
        if (m_ruler->isChecked()) paintMeasure(g, T);
    }
    // Halkayı dışarı büyütür (köşeler gönyeli); yalnız görüntü için
    static std::vector<QPointF> flare(std::vector<QPointF> v, double by) {
        if (std::fabs(by) < 1e-9) return v;
        while (v.size() > 1 && std::hypot(v.back().x() - v.front().x(), v.back().y() - v.front().y()) < 1e-6) v.pop_back();
        const size_t n = v.size();
        if (n < 3) return v;
        double area = 0;
        for (size_t i = 0; i < n; ++i) area += v[i].x() * v[(i + 1) % n].y() - v[(i + 1) % n].x() * v[i].y();
        const double turn = area > 0 ? 1 : -1;
        const auto normal = [&](size_t i) {
            const QPointF e = v[(i + 1) % n] - v[i];
            const double l = std::hypot(e.x(), e.y());
            return l > 1e-9 ? QPointF(e.y(), -e.x()) * (turn / l) : QPointF();
        };
        std::vector<QPointF> out(n);
        for (size_t i = 0; i < n; ++i) {
            const QPointF a = normal((i + n - 1) % n), b = normal(i);
            out[i] = v[i] + (a + b) * (by / std::max(0.2, 1 + QPointF::dotProduct(a, b)));
        }
        out.push_back(out.front());
        return out;
    }
    void paintWall(QPainter &g, std::vector<QPointF> low, double z0, std::vector<QPointF> up, double z1, const QColor &col) {
        if (low.size() < 2) return;
        if (low.size() == up.size() + 1) low.pop_back();
        if (up.size() == low.size() + 1) up.pop_back();
        if (low.size() != up.size()) return;
        const size_t n = low.size(), every = std::max<size_t>(1, n / 48);
        g.save();
        g.setPen(Qt::NoPen);
        g.setBrush(QColor(col.red(), col.green(), col.blue(), 46));
        for (size_t i = 0; i < n; ++i) {
            const size_t j = (i + 1) % n;
            g.drawPolygon(QPolygonF({toScreen(low[i], z0), toScreen(low[j], z0), toScreen(up[j], z1), toScreen(up[i], z1)}));
        }
        g.setPen(QPen(QColor(col.red(), col.green(), col.blue(), 110), 1));
        for (size_t i = 0; i < n; i += every) g.drawLine(toScreen(low[i], z0), toScreen(up[i], z1));
        for (const auto &[ring, z] : {std::pair{&low, z0}, {&up, z1}}) {
            QPolygonF p;
            for (const QPointF &q : *ring) p << toScreen(q, z);
            g.setPen(QPen(col, 1.8));
            g.setBrush(Qt::NoBrush);
            g.drawPolygon(p);
        }
        g.restore();
    }
    void paintGuide(QPainter &g) {
        const QColor hot(0xE0651B), blue(0x1F74DD), red(0xD93025);
        const auto ring = [&](const std::vector<QPointF> &v, bool closed, const QPen &pen, double z) {
            if (v.size() < 2) return;
            QPainterPath p(toScreen(v.front(), z));
            for (size_t i = 1; i < v.size(); ++i) p.lineTo(toScreen(v[i], z));
            if (closed) p.closeSubpath();
            g.setPen(pen);
            g.setBrush(Qt::NoBrush);
            g.drawPath(p);
        };
        const auto shape = [&](int i, const QPen &pen) {
            if (i >= 0 && i < int(m_d.items.size())) ring(m_d.items[size_t(i)].pts, m_d.items[size_t(i)].closed || m_d.items[size_t(i)].isCircle, pen, 0);
        };
        g.setPen(QPen(QColor(230, 90, 230, 130), 1));
        for (size_t i = 0, step = std::max<size_t>(1, m_guide.wires.size() / 60); i < m_guide.wires.size(); i += step) g.drawLine(toScreen(m_guide.wires[i].first), toScreen(m_guide.wires[i].second, m_h));
        ring(m_guide.upper, true, QPen(QColor(0xC040C0), 2.6), m_h);
        shape(m_guide.item, QPen(blue, 3.4));
        shape(m_guide.hover, QPen(hot, 4));
        const auto dot = [&](QPointF at, const QColor &c) {
            g.setPen(QPen(Qt::white, 1.5));
            g.setBrush(c);
            g.drawEllipse(toScreen(at), 6, 6);
        };
        if (m_guide.hasStart && m_guide.hasMark) {
            g.setPen(QPen(m_guide.bad ? red : hot, 2.2, m_guide.bad ? Qt::DashLine : Qt::SolidLine));
            g.drawLine(toScreen(m_guide.start), toScreen(m_guide.mark));
        }
        if (m_guide.hasStart) dot(m_guide.start, QColor(0xE64646));
        if (!m_guide.hasMark) return;
        dot(m_guide.mark, m_guide.bad ? red : hot);
        if (m_guide.text.isEmpty()) return;
        const RibbonColors &c = currentTheme().ribbon;
        QRectF box = QFontMetricsF(font()).boundingRect(m_guide.text).adjusted(-7, -4, 7, 4);
        const QPointF at = toScreen(m_guide.mark);
        box.moveTopLeft(at + QPointF(14, 14));
        box.moveLeft(std::clamp(box.left(), 4.0, std::max(4.0, width() - box.width() - 4)));
        if (box.bottom() > height() - 4) box.moveBottom(at.y() - 14);
        g.setPen(QPen(m_guide.bad ? red : c.border, 1));
        g.setBrush(c.field);
        g.drawRoundedRect(box, 3, 3);
        g.setPen(m_guide.bad ? red : c.text);
        g.drawText(box, Qt::AlignCenter, m_guide.text);
    }
    template <class F>
    void paintMeasure(QPainter &g, F T) {
        const RibbonColors &c = currentTheme().ribbon;
        const QColor cols[2] = {QColor(0xE0218A), QColor(0x1F7AE0)};
        for (size_t k = 0; k < m_picks.size(); ++k) {
            const measure::Pick2D &p = m_picks[k];
            g.setPen(QPen(cols[k], 3));
            g.setBrush(Qt::NoBrush);
            if (p.length > 0) g.drawLine(T(p.a), T(p.b));
            if (p.dia > 0) {
                QPolygonF ring;
                for (int i = 0; i < 72; ++i) ring << T(p.p + QPointF(std::cos(i * M_PI / 36), std::sin(i * M_PI / 36)) * (p.dia / 2));
                g.drawPolygon(ring);
            }
            g.setBrush(cols[k]);
            g.setPen(QPen(Qt::white, 1.5));
            g.drawEllipse(T(p.p), 4.5, 4.5);
        }
        const measure::Result r = measured();
        g.setPen(QPen(QColor(0xD24A00), 2.2));
        for (const auto &[a, b] : r.marks) g.drawLine(T(a.toPointF()), T(b.toPointF()));
        QString html = QStringLiteral("<b style='font-size:17pt'>%1</b>").arg(r.title.isEmpty() ? QStringLiteral("Ölçme") : r.title);
        for (const QString &l : r.lines) html += QStringLiteral("<br>") + l;
        html += QStringLiteral("<br><span style='color:%1'>%2</span>").arg(c.dim.name(), m_picks.empty() ? QStringLiteral("Köşeye, çizgiye ya da daireye tıklayın.") : m_picks.size() == 1 ? QStringLiteral("Uzaklık için ikinci yere tıklayın.") : QStringLiteral("Yeni ölçü için tekrar tıklayın."));
        QTextDocument doc;
        doc.setDefaultFont(font());
        doc.setHtml(QStringLiteral("<div style='color:%1'>%2</div>").arg(c.text.name(), html));
        const QSizeF s = doc.size();
        g.setPen(QPen(c.border, 1));
        g.setBrush(c.field);
        g.drawRoundedRect(QRectF(QPointF(12, 12), s + QSizeF(16, 10)), 3, 3);
        g.translate(20, 17);
        doc.drawContents(&g);
        g.resetTransform();
    }

private:
    QToolButton *m_ruler = nullptr, *m_top = nullptr, *m_iso = nullptr, *m_front = nullptr, *m_side = nullptr;
    QQuaternion m_rot;
    double m_zoom = 1, m_h = 0;
    QPointF m_pan, m_mid, m_last, m_press;
    wire::Settings m_s;
    bool m_dragged = false, m_fit = false;
    Guide m_guide;
    std::vector<measure::Pick2D> m_picks;
    const Drawing2D &m_d;
    std::vector<wire::Cut> m_cuts;
    std::vector<QString> m_names;
    std::vector<QColor> m_colors;
    std::vector<std::vector<QPointF>> m_tabs;  // tutma bağları
    std::vector<int> m_hl;
    double m_sc = 0;
};

namespace {
QDoubleSpinBox *dspin(double lo, double hi, int dec, double step, const QString &suffix = {}) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setSingleStep(step);
    if (!suffix.isEmpty()) s->setSuffix(suffix);
    return s;
}
}  // namespace

static const QString kMixedTp = QStringLiteral("Ağızlı kesim ile açılı ya da 4 eksen kesim aynı programda olmaz: TP yüksekliği programda bir tanedir. Bunun için ayrı program yap.");

WireDialog::WireDialog(const Drawing2D &drawing, QWidget *parent) : QDialog(parent), m_drawing(drawing) {
    setWindowTitle(QStringLiteral("Tel Erozyon"));
    resize(1240, 800);
    auto *root = new QHBoxLayout(this);
    const QFont mono = art::mono(9.5);
    auto *tabs = new QTabWidget;
    m_tabs = tabs;
    tabs->setFixedWidth(450);

    // ================= Konturlar =================
    m_contourPage = new QWidget;
    {
        auto *v = new QVBoxLayout(m_contourPage);
        m_tree = new wireui::ContourTree;
        v->addWidget(m_tree, 1);
        m_section = new WireSection;
        v->addWidget(m_section);
        auto *h = new QHBoxLayout;
        auto *edit = new QPushButton(QStringLiteral("Ayarı…"));
        edit->setToolTip(QStringLiteral("Seçilen kesimin yönü, pasoları, koşulu ve tutma bağı"));
        auto *del = new QPushButton(QStringLiteral("Sil"));
        del->setToolTip(QStringLiteral("Seçilen kesimi programdan çıkarır (Delete)"));
        h->addWidget(edit);
        h->addWidget(del);
        v->addLayout(h);
        auto *l = new QLabel(QStringLiteral("Çift tıklayınca o kesimin kendi ayarı açılır, çizimde de olur. Aynı şekli yeniden seçersen kesimi değişir."));
        l->setWordWrap(true);
        v->addWidget(l);
        connect(edit, &QPushButton::clicked, this, [this] { editContours(); });
        const auto drop = [this] { removeCuts(m_tree->selected()); };
        connect(del, &QPushButton::clicked, this, drop);
        auto *key = new QShortcut(QKeySequence(Qt::Key_Delete), m_tree);
        key->setContext(Qt::WidgetWithChildrenShortcut);
        connect(key, &QShortcut::activated, this, drop);
        m_tree->onSelect = [this](const std::vector<int> &v) { m_preview->setHighlight(v); };
        // pencere kapanınca liste yeniden dolar: çift tıklama olayı bitsin
        m_tree->onOpen = [this](const std::vector<int> &v) { QMetaObject::invokeMethod(this, [this, v] { editContours(v); }, Qt::QueuedConnection); };
    }
    tabs->addTab(m_contourPage, QStringLiteral("Kesimler"));

    // ================= Paso sırası =================
    m_orderPage = new QWidget;
    {
        auto *v = new QVBoxLayout(m_orderPage);
        m_orderPanel = new wireui::OrderPanel;
        v->addWidget(m_orderPanel, 1);
        auto *l = new QLabel(QStringLiteral("Satırı sürükleyip sırayı değiştir."));
        v->addWidget(l);
        auto *pg = new QGroupBox(QStringLiteral("Hazır sıralar"));
        auto *h = new QHBoxLayout(pg);
        const char *names[3] = {"Gece / gündüz", "Kontur kontur", "En yakın"};
        const char *tips[3] = {"Önce bütün kabalar (göbekler bağla tutulur), sonra başında göbek ayırma, sonra bütün ince pasolar",
                               "Her kontur baştan sona biter, sonra diğerine geçilir; tutma bağı bırakılmaz", "Elle verilen sırayı siler, en yakın kontura gidilir"};
        for (int i = 0; i < 3; ++i) {
            m_preset[i] = new QPushButton(QString::fromUtf8(names[i]));
            m_preset[i]->setToolTip(QString::fromUtf8(tips[i]));
            m_preset[i]->setCheckable(i < 2);
            h->addWidget(m_preset[i]);
            connect(m_preset[i], &QPushButton::clicked, this, [this, i] { orderPreset(i); });
        }
        v->addWidget(pg);
        m_orderPanel->onSelect = [this](int i) { m_preview->setHighlight({i}); };
        m_orderPanel->onOrder = [this](int phase, const std::vector<int> &items) {
            if (m_sequence == wire::Sequence::Phases) {
                m_phaseOrder[size_t(phase)] = items;
            } else {
                m_manual = items;
                m_loading = true;
                m_order->setCurrentIndex(3);
                m_loading = false;
            }
            rebuild();
        };
    }
    tabs->addTab(m_orderPage, QStringLiteral("Paso sırası"));

    // ================= Genel =================
    auto *genPage = new QWidget;
    auto *left = new QVBoxLayout(genPage);
    auto *gen = new QGroupBox(QStringLiteral("Genel"));
    auto *gf = new QFormLayout(gen);
    m_machine = new QComboBox;
    m_machine->addItems({QStringLiteral("Sodick VZ300L"), QStringLiteral("Mitsubishi FX30")});
    m_name = new QLineEdit;
    m_kind = new QComboBox;
    m_kind->addItems({QStringLiteral("Dişi: matris, delik (iç, ofsetli)"), QStringLiteral("Erkek: zımba (dış kontur, ofsetli)"),
                      QStringLiteral("Çizgi üstü: tel merkezi çizgiden (ofsetsiz)")});
    m_kind->setToolTip(QStringLiteral("Çizgi üstü: tele ofset verilmez (G40), tel merkezi tam çizginin üstünden gider; açık çizgiler de kesilir."));
    m_dir = new QComboBox;
    m_dir->addItems({QStringLiteral("Saat yönünde (G02)"), QStringLiteral("Saatin tersine (G03)")});
    m_lead = dspin(0.1, 50, 2, 0.5, QStringLiteral(" mm"));
    m_angle = dspin(-360, 360, 1, 15, QStringLiteral("°"));
    m_core = new QCheckBox(QStringLiteral("Kaba pasodan sonra dur (M00, göbeği al)"));
    m_leadType = new QComboBox;
    m_leadType->addItems({QStringLiteral("Doğru"), QStringLiteral("Doğru + teğet yay")});
    m_leadR = dspin(0.05, 20, 2, 0.25, QStringLiteral(" mm"));
    m_order = new QComboBox;
    m_order->addItems({QStringLiteral("En yakın"), QStringLiteral("Çizim sırası"), QStringLiteral("Satır satır (soldan sağa)"), QStringLiteral("Elle (Paso sırası sekmesi)")});
    m_noCore = new QCheckBox(QStringLiteral("Küçük deliklerde pulsuz kes (göbek bırakma)"));
    m_noCoreDia = dspin(0.5, 50, 2, 0.5, QStringLiteral(" mm"));
    m_noCoreStep = dspin(0.02, 2, 3, 0.01, QStringLiteral(" mm"));
    gf->addRow(QStringLiteral("Tezgah"), m_machine);
    gf->addRow(QStringLiteral("Program adı"), m_name);
    m_thick = dspin(0.5, 1000, 2, 5, QStringLiteral(" mm"));
    m_thick->setKeyboardTracking(false);
    m_thick->setToolTip(QStringLiteral("Parça tablada durur, yükseklikler tabladan ölçülür. Süre, simülasyon ve ağızlı kesim bu kalınlığı kullanır."));
    gf->addRow(QStringLiteral("Kesim tipi"), m_kind);
    gf->addRow(QStringLiteral("Kesim yönü"), m_dir);
    gf->addRow(QStringLiteral("Giriş uzunluğu"), m_lead);
    gf->addRow(QStringLiteral("Daire giriş açısı"), m_angle);
    gf->addRow(QStringLiteral("Giriş tipi"), m_leadType);
    gf->addRow(QStringLiteral("Giriş yayı yarıçapı"), m_leadR);
    gf->addRow(QStringLiteral("Kesim sırası"), m_order);
    m_alt = new QCheckBox(QStringLiteral("İnce pasolar gidiş dönüş"));
    m_alt->setToolTip(QStringLiteral("Çift pasolar ters yönde kesilir (G41 / G42 yer değiştirir)."));
    m_genRows = gf;
    gf->addRow(m_core);
    gf->addRow(m_alt);
    gf->addRow(m_noCore);
    gf->addRow(QStringLiteral("Pulsuz: en büyük çap"), m_noCoreDia);
    gf->addRow(QStringLiteral("Pulsuz: halka aralığı"), m_noCoreStep);
    left->addWidget(gen);
    // Eski projeler: çizimdeki küçük daireler giriş deliği sayılır (yeni işte delik tıklanarak seçilir)
    m_startAuto = new QCheckBox(this);
    m_startMax = dspin(0.1, 20, 2, 0.5, QStringLiteral(" mm"));
    m_startMax->setParent(this);
    m_startAuto->hide();
    m_startMax->hide();
    // ---- Tutma bağı ----
    auto *tg = new QGroupBox(QStringLiteral("Tutma bağı"));
    auto *tf = new QFormLayout(tg);
    m_tabs2 = new QCheckBox(QStringLiteral("Göbekler bağla tutulsun, bağlar en sona"));
    m_tabs2->setToolTip(QStringLiteral("Bütün konturlar bağa kadar kesilir, göbek düşmez; tezgah başında durmak gerekmez. Sonra M00 ile durur, bağlar sırayla kesilir."));
    m_tabLen = dspin(0.5, 50, 1, 0.5, QStringLiteral(" mm"));
    m_tabSkims = new QCheckBox(QStringLiteral("İnce pasolar da gece kesilsin"));
    m_tabSkims->setToolTip(QStringLiteral("Açık: ince pasolar göbek içerideyken, bağ yerinde küçük iz kalabilir. Kapalı: göbek alındıktan sonra tam tur."));
    tf->addRow(m_tabs2);
    tf->addRow(QStringLiteral("Bağ boyu"), m_tabLen);
    tf->addRow(m_tabSkims);
    m_dropOff = dspin(-0.001, 2, 3, 0.001, QStringLiteral(" mm"));
    m_dropOff->setSpecialValueText(QStringLiteral("Kaba ofseti"));
    m_dropOff->setToolTip(QStringLiteral("Sodick: bağ kesilirken (düşürme) kullanılan ofset. Programda ayrı H satırıdır. En küçük değerde kaba ofseti kullanılır."));
    tf->addRow(QStringLiteral("Düşürme ofseti"), m_dropOff);
    left->addWidget(tg);
    // ---- Açılı kesim ----
    auto *ax = new QGroupBox(QStringLiteral("Parça ve duvar"));
    auto *af = new QGridLayout(ax);
    af->setColumnStretch(1, 1);
    // Izgara: QFormLayout satır gizlenince (Qt 6) bellek dışına yazıyor
    const auto axRow = [this, af](QWidget *label, QWidget *field) {
        const int r = af->rowCount();
        af->addWidget(label, r, 0);
        af->addWidget(field, r, 1);
        m_axLabel[field] = label;
    };
    m_axes = new QComboBox;
    m_axes->addItems({QStringLiteral("2 eksen (dik kesim)"), QStringLiteral("Sabit açı (konik)"),
                      QStringLiteral("4 eksen: üst / alt farklı profil (XYUV, STL)"), QStringLiteral("Ağız düz, altı konik (matris)")});
    m_land = dspin(0.5, 200, 2, 1, QStringLiteral(" mm"));
    m_landGap = dspin(0, 1, 3, 0.01, QStringLiteral(" mm"));
    m_landGap->setToolTip(QStringLiteral("Konik kesim ağız ölçüsünden her yanda bu kadar küçük yapılır, ağzı yalnız ikinci kesim çizer.\nKonik biraz aşağıda başladığı için düz ağız biraz uzar. 0: pay yok."));
    m_land->setToolTip(QStringLiteral("Kesen ağzın dik kalan boyu. Geri kalanı konik açıyla genişler, göbek ve kesilen parça rahat düşer."));
    m_landSide = new QComboBox;
    m_landSide->addItems({QStringLiteral("Ağız üstte"), QStringLiteral("Ağız altta")});
    m_landSide->setToolTip(QStringLiteral("Kesen ağız parça tezgaha bağlandığında hangi yüzde"));
    m_taper = dspin(-30, 30, 3, 0.25, QStringLiteral("°"));
    m_taper->setToolTip(QStringLiteral("Pozitif: kesilen şekil alttan geniş (matriste boşluk açısı). Negatif: üstten geniş."));
    m_uv = new QComboBox;
    m_uv->addItems({QStringLiteral("U V = üst − alt (fark)"), QStringLiteral("U V = üst profil koordinatı")});
    m_axInfo = new QLabel;
    m_axInfo->setWordWrap(true);
    axRow(new QLabel(QStringLiteral("Parça kalınlığı")), m_thick);
    axRow(new QLabel(QStringLiteral("Duvar")), m_axes);
    {
        auto *zr = new QHBoxLayout;
        m_zeroInfo = new QLabel;
        auto *zb = new QPushButton(QStringLiteral("Seç…"));
        zb->setToolTip(QStringLiteral("Programın X0 Y0 noktasını çizimden seç"));
        zr->addWidget(m_zeroInfo, 1);
        zr->addWidget(zb);
        connect(zb, &QPushButton::clicked, this, [this] { emit zeroRequested(); });
        af->addWidget(new QLabel(QStringLiteral("Sıfır noktası")), 0, 0);
        af->addLayout(zr, 0, 1);
    }
    m_landTp = dspin(0, 1000, 2, 1, QStringLiteral(" mm"));
    m_landTp->setKeyboardTracking(false);
    m_landTp->setToolTip(QStringLiteral("Açının başladığı yükseklik. Parça 50 mm iken 45 yazılırsa üstte 5 mm düz ağız kalır."));
    m_landTpText = new QLabel;
    axRow(m_landTpText, m_landTp);
    axRow(new QLabel(QStringLiteral("Ağız boyu")), m_land);
    axRow(new QLabel(QStringLiteral("Ağız payı")), m_landGap);
    axRow(new QLabel(QStringLiteral("Konik açı")), m_taper);
    axRow(new QLabel(QStringLiteral("Ağız yeri")), m_landSide);
    axRow(new QLabel(QStringLiteral("U V biçimi")), m_uv);
    af->addWidget(m_axInfo, af->rowCount(), 0, 1, 2);
    left->insertWidget(0, ax);
    auto *lg = new QGroupBox(QStringLiteral("Kesilecek konturlar"));
    m_listGroup = lg;
    auto *ll = new QVBoxLayout(lg);
    m_list = new QListWidget;
    for (int i = 0; i < int(m_drawing.items.size()); ++i) {
        const Polyline2D &pl = m_drawing.items[i];
        auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(pl.describe()), m_list);
        const bool ok = pl.closed || pl.isCircle;
        it->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);  // açık çizgi yalnız çizgi üstü kesimde kesilir
        it->setCheckState(ok ? Qt::Checked : Qt::Unchecked);
        it->setData(Qt::UserRole, i);
    }
    ll->addWidget(m_list);
    left->addWidget(lg, 1);
    auto *genScroll = new QScrollArea;  // küçük ekranda sığmayan ayarlar kaydırılır
    genScroll->setWidget(genPage);
    genScroll->setWidgetResizable(true);
    genScroll->setFrameShape(QFrame::NoFrame);
    genScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (QComboBox *c : genScroll->findChildren<QComboBox *>()) {  // uzun seçenek paneli genişletip sağını kesmesin
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(12);
        c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    tabs->addTab(genScroll, QStringLiteral("Genel"));

    // ================= Koşullar =================
    auto *condPage = new QWidget;
    auto *cl = new QVBoxLayout(condPage);
    auto *db = new QGroupBox(QStringLiteral("Koşul tablosu (tezgah veritabanı)"));
    auto *df = new QFormLayout(db);
    m_dbTable = new QComboBox;
    m_dbMat = new QComboBox;
    m_dbWire = new QComboBox;
    m_dbThick = new QComboBox;
    m_dbHead = new QComboBox;
    m_dbHead->setToolTip(QStringLiteral("Kılavuz kafaları parçaya yapışık mı, havada mı. Kesim değerleri buna göre değişir."));
    m_dbRecipe = new QTableWidget(0, 4);
    m_dbRecipe->setHorizontalHeaderLabels({QStringLiteral("Paso"), QStringLiteral("Özellik"), QStringLiteral("Yüzey"), QStringLiteral("Kaba ofset")});
    m_dbRecipe->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dbRecipe->setSelectionMode(QAbstractItemView::SingleSelection);
    m_dbRecipe->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dbRecipe->verticalHeader()->hide();
    m_dbRecipe->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_dbRecipe->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_dbRecipe->setMinimumHeight(190);
    m_dbInfo = new QLabel;
    m_dbInfo->setWordWrap(true);
    auto *imp = new QPushButton(QStringLiteral("Veritabanını Aktar (.mdb)…"));
    df->addRow(imp);
    df->addRow(QStringLiteral("Tablo"), m_dbTable);
    df->addRow(QStringLiteral("Malzeme"), m_dbMat);
    df->addRow(QStringLiteral("Tel"), m_dbWire);
    df->addRow(QStringLiteral("Kalınlık"), m_dbThick);
    df->addRow(QStringLiteral("Kafalar"), m_dbHead);
    df->addRow(m_dbRecipe);
    df->addRow(m_dbInfo);
    cl->addWidget(db);

    auto *pg = new QGroupBox(QStringLiteral("Pasolar (1 = kaba, sonrakiler bitirme)"));
    auto *pl = new QVBoxLayout(pg);
    m_passes = new QTableWidget(0, 5);
    m_passes->setHorizontalHeaderLabels({QStringLiteral("C koşulu (ON OFF IP …)"), QStringLiteral("E"), QStringLiteral("F"), QStringLiteral("Ofset mm"), QStringLiteral("A °")});
    m_passes->horizontalHeaderItem(4)->setToolTip(QStringLiteral("Dik kesimde açı telafisi (derece). 0: yazılmaz. Örnek: 0.002 yazınca G42 G52 H000, A0.002, sonda A0.0 G40 G50."));
    m_passes->setFont(mono);
    m_passes->horizontalHeader()->setStretchLastSection(false);
    m_passes->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_passes->setMinimumHeight(150);
    pl->addWidget(m_passes);
    auto *pb = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("+ Paso"));
    auto *del = new QPushButton(QStringLiteral("− Paso"));
    pb->addWidget(add);
    pb->addWidget(del);
    pb->addStretch();
    pb->addWidget(new QLabel(QStringLiteral("Ofset düzeltmesi")));
    m_adj = dspin(-1, 1, 4, 0.001, QStringLiteral(" mm"));
    m_adj->setToolTip(QStringLiteral("Bütün kesim pasolarının ofsetine eklenir (tezgaha özel). Ör. tablo 0,162, tezgahta 0,145 kullanılıyorsa -0,017."));
    pb->addWidget(m_adj);
    pl->addLayout(pb);
    cl->addWidget(pg);

    m_sodick = new QGroupBox(QStringLiteral("Sodick"));
    auto *sf = new QFormLayout(m_sodick);
    m_c0 = new QLineEdit;
    m_c0->setFont(mono);
    m_c0->setToolTip(QStringLiteral("ON OFF IP HRP MAO SV V SF C PIK CTRL WK WT WS WP PC SK"));
    m_h0 = dspin(-9, 9, 4, 0.005, QStringLiteral(" mm"));
    m_tp = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_tn = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    sf->addRow(QStringLiteral("C000 (giriş)"), m_c0);
    sf->addRow(QStringLiteral("H000 giriş telafisi"), m_h0);
    sf->addRow(QStringLiteral("TP"), m_tp);
    sf->addRow(QStringLiteral("TN"), m_tn);
    m_planeInfo = new QLabel;
    m_planeInfo->setWordWrap(true);
    sf->addRow(m_planeInfo);
    m_sodickStyle = new QComboBox;
    m_sodickStyle->addItems({QStringLiteral("Eski örnek (N10, N20)"), QStringLiteral("Yeni (N1, N2)")});
    m_sodickStyle->setToolTip(QStringLiteral("İlki eski 34KLP2 programındaki gibi: G54 ve G00 X0 Y0 yazılır, satırlar onar artar.\n"
                                             "İkincisi par20.nc gibi: satırlar birer artar, G54 aşağıdaki ayara göre yazılır. C ve H satırları ikisinde aynıdır."));
    sf->addRow(QStringLiteral("Program biçimi"), m_sodickStyle);
    m_g54 = new QCheckBox(QStringLiteral("G54 yaz"));
    m_g54->setToolTip(QStringLiteral("Programın başında G90 ve T94'ten sonra G54 yazılır. Eski örnek biçiminde G54 hep vardır."));
    sf->addRow(m_g54);
    m_fig = new QCheckBox(QStringLiteral("Her göze FIG satırı"));
    m_fig->setToolTip(QStringLiteral("Her göz ve kesimden önce ( FIG-1  1ST ALL CIRCUMFERENCE) açıklaması yazılır. Hareketi değiştirmez."));
    sf->addRow(m_fig);
    connect(m_sodickStyle, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int i) { m_g54->setEnabled(i == 1); });
    m_corner = new QCheckBox(QStringLiteral("Köşe stratejisi (G104 / G105)"));
    m_corner->setToolTip(QStringLiteral("Kapalıyken koda hiçbir şey yazılmaz. Açınca bütün gözlerin kaba ve düşürme kesiminde H'den sonra G104 X yazılır, çıkıştan sonra G105 ile kapanır."));
    m_cornerX = dspin(0.1, 99, 2, 0.1, QString());
    sf->addRow(m_corner);
    sf->addRow(QStringLiteral("G104 X değeri"), m_cornerX);
    m_bsa = new QCheckBox(QStringLiteral("BSA (tel aşınma telafisi)"));
    m_bsa->setToolTip(QStringLiteral("Kapalıyken koda hiçbir şey yazılmaz. Açınca bütün gözlerin kaba ve düşürme kesiminde QAIC(2,1,..) ve G29, kesim bitince G149G249 yazılır."));
    m_aic = new QLineEdit;
    m_aic->setFont(mono);
    m_aic->setPlaceholderText(QStringLiteral("Koşul tablosundan gelir"));
    m_aic->setToolTip(QStringLiteral("QAIC(2,1, ..) içindeki 9 değer. Koşul tablosunda satır seçince dolar."));
    sf->addRow(m_bsa);
    sf->addRow(QStringLiteral("QAIC değerleri"), m_aic);
    m_dualFormat = new QComboBox;
    m_dualFormat->addItems({QStringLiteral("G141 / G142, iki yol \" : \" ile"), QStringLiteral("G74, X Y U V")});
    m_dualFormat->setToolTip(QStringLiteral("Üstü altı farklı kesimde programın yazılışı. İlki Sodick'in kendi programının (IntelliQvic) çıktısı gibidir."));
    sf->addRow(QStringLiteral("4 eksen yazılışı"), m_dualFormat);
    cl->addWidget(m_sodick);

    m_fx = new QGroupBox(QStringLiteral("Mitsubishi"));
    auto *ff = new QFormLayout(m_fx);
    m_z1 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_z2 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_z5 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_back = dspin(0, 20, 2, 0.1, QStringLiteral(" mm"));
    m_rate = dspin(0.1, 999, 2, 0.5, QStringLiteral(" mm²/dk"));
    ff->addRow(QStringLiteral("Z1 (alt kılavuz)"), m_z1);
    ff->addRow(QStringLiteral("Z2 (parça üstü)"), m_z2);
    ff->addRow(QStringLiteral("Z5 (üst kılavuz)"), m_z5);
    ff->addRow(QStringLiteral("Çıkışta geri çekme"), m_back);
    m_taperFormat = new QComboBox;
    m_taperFormat->addItems({QStringLiteral("A hareket satırında"), QStringLiteral("G51 / G52 A ayrı satırda")});
    m_taperFlip = new QCheckBox(QStringLiteral("Konik A işareti ters"));
    m_taperFlip->setToolTip(QStringLiteral("Denemede tel öbür yana yatarsa işaretle."));
    ff->addRow(QStringLiteral("Konik yazılışı"), m_taperFormat);
    ff->addRow(m_taperFlip);
    cl->addWidget(m_fx);
    auto *tmg = new QGroupBox(QStringLiteral("Süre tahmini"));
    auto *tmf = new QFormLayout(tmg);
    tmf->addRow(QStringLiteral("Kaba kesim hızı"), m_rate);
    cl->addWidget(tmg);
    cl->addStretch();
    auto *condScroll = new QScrollArea;
    condScroll->setWidget(condPage);
    condScroll->setWidgetResizable(true);
    condScroll->setFrameShape(QFrame::NoFrame);
    condScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (QComboBox *c : condPage->findChildren<QComboBox *>()) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(12);
        c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    m_condPage = condScroll;
    tabs->addTab(condScroll, QStringLiteral("Koşullar"));
    root->addWidget(tabs);

    // ================= sağ: önizleme + NC =================
    auto *right = new QVBoxLayout;
    auto *split = m_split = new QSplitter(Qt::Vertical);
    m_preview = new WirePreview(m_drawing);
    m_ncPanel = new NcPanel;
    m_ncPanel->setSimple();
    m_text = m_ncPanel->view();
    connect(m_ncPanel->save(), &QPushButton::clicked, this, &WireDialog::saveNc);
    buildCutBar();
    right->addWidget(m_cutBar);
    split->addWidget(m_preview);
    split->addWidget(m_ncPanel);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    right->addWidget(split, 1);
    m_timeline = new wireui::Timeline;
    right->addWidget(m_timeline);
    m_timeline->hide();
    connect(tabs, &QTabWidget::currentChanged, this, [this] { m_timeline->setVisible(m_stage == 1 && m_tabs->currentWidget() == m_orderPage); });
    m_info = new QLabel;
    m_info->setWordWrap(true);
    right->addWidget(m_info);
    auto *bb = new QDialogButtonBox;
    auto *save = bb->addButton(QStringLiteral("NC Kaydet…"), QDialogButtonBox::ActionRole);
    m_saveBtn = save;
    m_closeBtn = bb->addButton(QStringLiteral("Kapat"), QDialogButtonBox::RejectRole);
    connect(save, &QPushButton::clicked, this, &WireDialog::saveNc);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    right->addWidget(bb);
    root->addLayout(right, 1);
    for (QWidget *w : std::initializer_list<QWidget *>{tabs, m_cutBar, m_preview, m_ncPanel, m_info, bb}) makeFlat(w);

    loadSettings();
    if (m_name->text().isEmpty()) m_name->setText(m_drawing.name.isEmpty() ? QStringLiteral("FURCAM") : QFileInfo(m_drawing.name).baseName().toUpper());

    auto re = [this] { if (!m_loading) rebuild(); };
    // Birbirine bağlı kutular hesaptan önce eşitlenir
    connect(m_thick, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncThickness(true), syncLand(false), followThickness(); });
    for (QDoubleSpinBox *b : {m_tp, m_tn, m_z1, m_z2}) connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncThickness(false), syncLand(false), followThickness(); });
    connect(m_land, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncLand(false); });
    connect(m_landSide, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) syncLand(false); });
    connect(m_landTp, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncLand(true); });
    for (QDoubleSpinBox *b : {m_thick, m_landTp}) connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_machine, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) machineChanged(); });
    for (QComboBox *c : {m_kind, m_dir, m_leadType, m_order, m_axes, m_uv, m_landSide, m_dualFormat, m_taperFormat, m_sodickStyle}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, re);
    for (QDoubleSpinBox *b : {m_taper, m_land, m_landGap}) connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_noCore, &QCheckBox::toggled, this, re);
    m_preview->onHover = [this](QPointF w) { cutHover(w); };
    m_preview->onPick = [this](QPointF w, bool right, bool twice) { previewClick(w, right, twice); };
    for (QLineEdit *e : {m_name, m_c0, m_aic}) connect(e, &QLineEdit::textChanged, this, re);
    for (QDoubleSpinBox *sp : {m_cornerX, m_leadR, m_noCoreDia, m_noCoreStep, m_adj, m_lead, m_angle, m_h0, m_tp, m_tn, m_z1, m_z2, m_z5, m_back, m_rate})
        connect(sp, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    for (QCheckBox *c : {m_core, m_alt, m_taperFlip, m_tabs2, m_tabSkims, m_corner, m_bsa, m_g54, m_fig}) connect(c, &QCheckBox::toggled, this, re);
    connect(m_tabLen, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_dropOff, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_list, &QListWidget::itemChanged, this, re);
    // Elle yazılan değer tablodan ayrılır: kalınlık değişince üstüne yazılmaz
    const auto byHand = [this] {
        if (m_loading || !m_dbUsed) return;
        m_dbUsed = false;
        m_dbInfo->setText(QStringLiteral("Koşul elle değiştirildi. Tablodaki değerlere dönmek için bir satıra tıkla."));
    };
    connect(m_passes, &QTableWidget::itemChanged, this, byHand);
    connect(m_c0, &QLineEdit::textEdited, this, byHand);
    connect(m_h0, qOverload<double>(&QDoubleSpinBox::valueChanged), this, byHand);
    connect(m_passes, &QTableWidget::itemChanged, this, re);
    connect(add, &QPushButton::clicked, this, [this, byHand] {
        byHand();
        const int r = m_passes->rowCount();
        m_loading = true;
        m_passes->insertRow(r);
        for (int c = 0; c < 5; ++c) m_passes->setItem(r, c, new QTableWidgetItem(r > 0 && m_passes->item(r - 1, c) ? m_passes->item(r - 1, c)->text() : QString()));
        m_passes->setVerticalHeaderItem(r, new QTableWidgetItem(QString::number(r + 1)));
        m_loading = false;
        rebuild();
    });
    connect(del, &QPushButton::clicked, this, [this, byHand] {
        byHand();
        if (m_passes->rowCount() > 1) m_passes->removeRow(m_passes->rowCount() - 1);
        rebuild();
    });
    connect(imp, &QPushButton::clicked, this, &WireDialog::importDb);
    // Malzeme, tel, kalınlık ya da kafa değişince kesim değerleri hemen değişir
    connect(m_dbRecipe, &QTableWidget::itemSelectionChanged, this, [this] { if (!m_loading) applyDbRecipe(); });
    connect(m_dbRecipe, &QTableWidget::itemClicked, this, [this] { if (!m_loading && !m_dbUsed) applyDbRecipe(); });
    connect(m_dbTable, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(1), applyDbRecipe(); });
    connect(m_dbMat, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(2), applyDbRecipe(); });
    connect(m_dbWire, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(3), applyDbRecipe(); });
    connect(m_dbThick, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(4), applyDbRecipe(); });
    connect(m_dbHead, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(5), applyDbRecipe(); });
    m_sodick->setVisible(m_machine->currentIndex() == 0);
    m_fx->setVisible(m_machine->currentIndex() == 1);
    updatePassColumns();
    loadDb();
    rebuild();
    if (qEnvironmentVariableIsSet("FURCAM_WIRETAB")) {  // ekran görüntüsü: Koşullar sekmesi + reçete uygula
        tabs->setCurrentIndex(qEnvironmentVariableIntValue("FURCAM_WIRETAB"));
        if (!m_db.empty()) applyDbRecipe();
    }
}

void WireDialog::setStage(int stage) {
    m_stage = stage;
    if (stage == 2) cancelCut();
    m_cutBar->setVisible(m_embedded && stage != 2);
    m_timeline->setVisible(stage == 1 && m_tabs->currentWidget() == m_orderPage);
    m_tabs->setVisible(stage == 1);
    m_ncPanel->setVisible(stage == 2);
    m_saveBtn->setVisible(stage == 1);
    m_split->setOrientation(stage == 2 ? Qt::Horizontal : Qt::Vertical);
    if (stage == 2) m_split->setSizes({m_split->width() / 2, m_split->width() / 2});
}
void WireDialog::setKind(int kind) { m_kind->setCurrentIndex(kind); }
QString WireDialog::programName() const { return m_name->text().trimmed(); }
void WireDialog::setAxes(int mode) { m_axes->setCurrentIndex(mode); }
void WireDialog::setMachine(int machine) { m_machine->setCurrentIndex(machine); }
void WireDialog::showGeneral() {
    for (int i = 0; i < m_tabs->count(); ++i)
        if (m_tabs->tabText(i) == QStringLiteral("Genel")) m_tabs->setCurrentIndex(i);
}
void WireDialog::showConditions() { m_tabs->setCurrentWidget(m_condPage); }
void WireDialog::showSodick() {
    showConditions();
    if (auto *a = qobject_cast<QScrollArea *>(m_condPage)) QCoreApplication::processEvents(), a->ensureWidgetVisible(m_corner, 0, 200);
}
void WireDialog::showOrder() { m_tabs->setCurrentWidget(m_orderPage); }
void WireDialog::showContours() { m_tabs->setCurrentWidget(m_contourPage); }

// ---------------- kontura özel ayar, delikler, sıra ----------------

void WireDialog::setOwn(const std::vector<int> &items, const std::function<void(wire::ContourSettings &)> &change) {
    const wire::Settings s = settings();
    for (int i : items) {
        wire::ContourSettings c = wire::settingsFor(s, i);
        change(c);
        m_own[i] = c;
    }
    rebuild();
}

void WireDialog::editContours(std::vector<int> items) {
    if (items.empty()) items = m_tree->selected();
    if (items.empty()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Önce listeden bir kesim seç."));
        return;
    }
    const bool own = std::any_of(items.begin(), items.end(), [this](int i) { return m_own.count(i) > 0; });
    wireui::ContourDialog d(m_drawing, items, settings(), m_db, m_dbTable->currentText(), own, this);
    const int r = d.exec();
    if (r == wireui::ContourDialog::Cancel) return;
    if (r == wireui::ContourDialog::UseProgram) {
        for (int i : items) m_own.erase(i);
    } else {
        if (r == wireui::ContourDialog::ApplySimilar) items = wireui::similar(m_drawing, items.front(), cutItems());
        const wire::ContourSettings c = d.value();
        const auto was = m_own;
        for (int i : items) m_own[i] = c;
        if (mixedTp()) {
            m_own = was;
            QMessageBox::warning(this, windowTitle(), kMixedTp);
            return;
        }
    }
    rebuild();
}

// Sodick'te TP programda bir kez yazılır: ağızlı kesim (TP = ağzın altı) ile açılı ya da 4 eksen (TP = üst yüz) birlikte olmaz
bool WireDialog::mixedTp() const {
    if (m_machine->currentIndex() != 0) return false;
    const wire::Settings s = settings();
    bool step = false, lean = false;
    for (int i : cutItems()) {
        const wire::Axes a = wire::settingsFor(s, i).axes;
        step = step || a == wire::Axes::Step;
        lean = lean || a == wire::Axes::Taper || a == wire::Axes::Xyuv;
    }
    return step && lean;
}

void WireDialog::orderPreset(int preset) {
    m_loading = true;
    if (preset == 2) {
        m_order->setCurrentIndex(0);
        m_manual.clear();
        for (auto &p : m_phaseOrder) p.clear();
    } else {
        m_sequence = preset == 0 ? wire::Sequence::Phases : wire::Sequence::ByContour;
        m_tabs2->setChecked(preset == 0);
        for (auto &[i, c] : m_own) c.tabs = preset == 0;
    }
    m_loading = false;
    rebuild();
}

void WireDialog::setClamps(const std::vector<wire::Clamp> &c, double headDia, double headGap) {
    m_clamps = c;
    m_headDia = headDia;
    m_headGap = headGap;
    rebuild();
}

void WireDialog::setStarts(const std::map<int, QPointF> &starts, double dia) {
    for (const auto &[i, p] : starts) m_starts[i] = p;
    if (dia > 0) m_holeDia = dia;
    rebuild();
}

void WireDialog::setThickness(double mm) { m_thick->setValue(mm); }
void WireDialog::setLandTp(double mm) { m_landTp->setValue(mm); }

void WireDialog::moveDrawing(QPointF by) {
    cancelCut();
    for (auto &[i, p] : m_starts) p += by;
    for (auto &[i, p] : m_entries) p += by;
    for (wire::Clamp &c : m_clamps) c.at += by;
    m_zero += by;
    rebuild();
}

double WireDialog::startHoleMax() const { return m_startAuto->isChecked() ? m_startMax->value() : 0; }

// Ağız boyu ile açının başladığı yer aynı şeydir: biri değişince öbürü
void WireDialog::syncLand(bool fromTp) {
    const bool old = m_loading;
    m_loading = true;
    const bool bottom = m_landSide->currentIndex() == 1;
    const double h = m_thick->value();
    if (fromTp) m_land->setValue(bottom ? m_landTp->value() : h - m_landTp->value());
    m_landTp->setValue(bottom ? m_land->value() : std::max(0.0, h - m_land->value()));
    m_loading = old;
}

double WireDialog::planesThickness() const { return m_machine->currentIndex() == 0 ? std::fabs(m_tp->value() - m_tn->value()) : m_z2->value() - m_z1->value(); }

// Mitsubishi'de Z1 / Z2, Sodick'te dik ve 4 eksen kesimde TP / TN parçanın iki yüzüdür.
// Sodick'te konik ve ağızlı kesimde TP ölçü düzlemidir, kalınlıktan ayrı durur.
void WireDialog::syncThickness(bool fromThickness) {
    const bool sod = m_machine->currentIndex() == 0;
    const int axes = m_axes->currentIndex();
    if (sod && (axes == 1 || axes == 3)) return;
    const bool old = m_loading;
    m_loading = true;
    if (!fromThickness) {
        if (const double h = planesThickness(); h > 0.5) m_thick->setValue(h);
    } else if (sod) {
        QDoubleSpinBox *hi = m_tp->value() >= m_tn->value() ? m_tp : m_tn, *lo = hi == m_tp ? m_tn : m_tp;
        hi->setValue(lo->value() + m_thick->value());
    } else {
        const double gap = std::max(0.0, m_z5->value() - m_z2->value());
        m_z2->setValue(m_z1->value() + m_thick->value());
        m_z5->setValue(m_z2->value() + gap);
    }
    m_loading = old;
}

void WireDialog::previewClick(QPointF w, bool right, bool twice) {
    if (cutting()) {
        cutClick(w, right);
        return;
    }
    const int i = wireui::contourAt(m_drawing, cutItems(), w, m_preview->scale() > 0 ? 9 / m_preview->scale() : 1);
    if (m_stage != 1 || (m_tabs->currentWidget() != m_contourPage && m_tabs->currentWidget() != m_orderPage)) {
        m_preview->setHighlight(i < 0 ? std::vector<int>{} : std::vector<int>{i});
        return;
    }
    if (i < 0) {
        m_tree->clearSelection();
        m_preview->setHighlight({});
        return;
    }
    m_tree->selectItem(i);
    m_preview->setHighlight({i});
    if (twice) QMetaObject::invokeMethod(this, [this, i] { editContours({i}); }, Qt::QueuedConnection);
}

// ---------------- tıklayarak kesim ekleme ----------------

namespace {
const char *const kCards[4] = {"Dişi kesim", "Erkek kesim", "Ağızlı kesim", "4 eksen kesim"};
bool closedShape(const Polyline2D &p) { return (p.closed || p.isCircle) && p.pts.size() >= 3; }
}  // namespace

void WireDialog::buildCutBar() {
    m_cutBar = new QFrame;
    m_cutBar->setObjectName(QStringLiteral("cutBar"));
    auto *v = new QVBoxLayout(m_cutBar);
    v->setContentsMargins(10, 6, 10, 6);
    auto *top = new QHBoxLayout;
    m_cutTitle = new QLabel;
    m_cutTitle->setStyleSheet(QStringLiteral("font-weight: 700;"));
    m_cutText = new QLabel;
    m_cutText->setTextFormat(Qt::RichText);
    m_cutText->setWordWrap(true);
    m_cutCancel = new QPushButton(QStringLiteral("Bitir (Esc)"));
    m_cutCancel->setAutoDefault(false);
    top->addWidget(m_cutTitle);
    top->addSpacing(12);
    top->addWidget(m_cutText, 1);
    top->addWidget(m_cutCancel);
    v->addLayout(top);
    m_cutOpts = new QWidget;
    auto *o = new QHBoxLayout(m_cutOpts);
    o->setContentsMargins(0, 0, 0, 0);
    const auto pair = [&](QPushButton *(&b)[2], const char *a, const char *c) {
        auto *g = new QButtonGroup(m_cutOpts);
        for (int i = 0; i < 2; ++i) {
            b[i] = new QPushButton(QString::fromUtf8(i ? c : a));
            b[i]->setCheckable(true);
            b[i]->setAutoDefault(false);
            b[i]->setMinimumWidth(84);
            g->addButton(b[i]);
            o->addWidget(b[i]);
        }
    };
    pair(m_wall, "Dik", "Açılı");
    pair(m_side, "Dişi", "Erkek");
    m_cutAngle = dspin(0.01, 30, 3, 0.25, QStringLiteral("°"));
    m_cutWide = new QComboBox;
    m_cutWide->addItems({QStringLiteral("Altı geniş"), QStringLiteral("Üstü geniş")});
    m_cutThick = dspin(0.5, 1000, 2, 5, QStringLiteral(" mm"));
    m_cutTp = dspin(0, 1000, 2, 1, QStringLiteral(" mm"));
    m_cutTp->setToolTip(m_landTp->toolTip());
    for (QDoubleSpinBox *b : {m_cutAngle, m_cutThick, m_cutTp}) b->setKeyboardTracking(false);
    m_cutShift = new QSpinBox;
    m_cutShift->setRange(-50, 50);
    m_cutShift->setToolTip(QStringLiteral("Tel çizgileri çapraz duruyorsa üst şeklin başlangıcını kenar kenar kaydırır."));
    o->addWidget(m_cutAngle);
    o->addWidget(m_cutWide);
    m_cutThickText = new QLabel(QStringLiteral("Kalınlık"));
    o->addWidget(m_cutThickText);
    o->addWidget(m_cutThick);
    m_cutTpText = new QLabel;
    o->addWidget(m_cutTpText);
    o->addWidget(m_cutTp);
    m_cutShiftText = new QLabel(QStringLiteral("Eşleşme"));
    o->addWidget(m_cutShiftText);
    o->addWidget(m_cutShift);
    o->addStretch(1);
    v->addWidget(m_cutOpts);
    m_cutBar->hide();
    connect(m_cutCancel, &QPushButton::clicked, this, [this] { cancelCut(); });
    const auto chosen = [this] {
        if (m_cutStep == CutStep::Choice) m_cutStep = m_card == 3 ? CutStep::Upper : CutStep::Shape;
        else if (m_card == 3 && m_cutItem >= 0) cutPair();
        // Dişi / erkek değişince seçilen delik öbür yanda kalabilir
        if (m_card == 3 && m_cutStep == CutStep::Entry) m_cutStep = CutStep::Start;
        showCutStep();
    };
    for (QPushButton *b : {m_wall[0], m_wall[1], m_side[0], m_side[1]}) connect(b, &QPushButton::clicked, this, chosen);
    connect(m_cutAngle, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { showCutStep(); });
    connect(m_cutWide, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { showCutStep(); });
    connect(m_cutShift, qOverload<int>(&QSpinBox::valueChanged), this, [this] { cutPair(), showCutStep(); });
    // Kalınlık ve TP soldaki kutularla aynı değerdir
    connect(m_cutThick, qOverload<double>(&QDoubleSpinBox::valueChanged), m_thick, &QDoubleSpinBox::setValue);
    connect(m_cutTp, qOverload<double>(&QDoubleSpinBox::valueChanged), m_landTp, &QDoubleSpinBox::setValue);
    for (QDoubleSpinBox *b : {m_thick, m_landTp})
        connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] {
            if (!cutting()) return;
            QMetaObject::invokeMethod(this, [this] { if (cutting()) cutPair(), showCutStep(); }, Qt::QueuedConnection);
        });
}

void WireDialog::topView() { m_preview->look({}); }
void WireDialog::isoView() { m_preview->isoView(); }
void WireDialog::pokePreview(QPointF w) { m_preview->poke(w); }

double WireDialog::cutAngle() const { return m_card == 2 ? m_cutAngle->value() : m_card < 2 && m_wall[1]->isChecked() ? (m_cutWide->currentIndex() ? -1 : 1) * m_cutAngle->value() : 0; }

wire::CutRole WireDialog::cutRole() const {
    const wire::CutKind kind = m_card == 1 || (m_card == 3 && m_side[1]->isChecked()) ? wire::CutKind::Punch : wire::CutKind::Die;
    const wire::Axes axes = m_card == 3 ? wire::Axes::Xyuv : m_card == 2 ? wire::Axes::Step : m_wall[1]->isChecked() ? wire::Axes::Taper : wire::Axes::Two;
    return {kind, axes, cutAngle()};
}

// Sodick'te TP programda bir kez yazılır: ağızlı kesim TP'yi ağza, açılı ve 4 eksen parçanın üstüne ister
QString WireDialog::cutConflict() const {
    if (m_machine->currentIndex() != 0) return {};
    const wire::Axes a = cutRole().axes;
    if (a == wire::Axes::Two) return {};
    const wire::Settings s = settings();
    for (int i : cutItems()) {
        if (i == m_cutItem) continue;
        const wire::Axes b = wire::settingsFor(s, i).axes;
        if (b != wire::Axes::Two && (a == wire::Axes::Step) != (b == wire::Axes::Step))
            return kMixedTp;
    }
    return {};
}

void WireDialog::beginCut(int card) {
    m_card = std::clamp(card, 0, 3);
    m_cutUp = m_cutItem = -1;
    m_cutAdded = 0;
    m_cutUpper.clear();
    m_cutWires.clear();
    m_tabs->setCurrentWidget(m_contourPage);
    m_tree->clearSelection();
    m_preview->setHighlight({});
    const QSignalBlocker b1(m_cutThick), b2(m_cutTp), b3(m_cutShift), b4(m_cutAngle);
    m_cutShift->setValue(0);
    if (m_card < 3) m_cutAngle->setValue(std::fabs(m_taper->value()) > 0.005 ? std::fabs(m_taper->value()) : 1);
    // Dik mi açılı mı, dişi mi erkek mi: her seferinde sorulur
    for (QPushButton *b : {m_wall[0], m_wall[1], m_side[0], m_side[1]}) {
        b->group()->setExclusive(false);
        b->setChecked(false);
        b->group()->setExclusive(true);
    }
    m_cutStep = m_card == 2 ? CutStep::Shape : CutStep::Choice;
    showCutStep();
    m_preview->setFocus();
}

void WireDialog::cancelCut() {
    if (!cutting()) return;
    m_cutStep = CutStep::Off;
    m_cutUp = m_cutItem = -1;
    m_cutUpper.clear();
    m_cutWires.clear();
    showCutStep();
}

void WireDialog::reject() {
    if (m_embedded) cancelCut();
    else QDialog::reject();
}

void WireDialog::setWall(bool tapered, double angle) {
    if (tapered && angle != 0) {
        m_cutAngle->setValue(std::fabs(angle));
        m_cutWide->setCurrentIndex(angle < 0 ? 1 : 0);
    }
    m_wall[tapered ? 1 : 0]->click();
}
void WireDialog::setSide(int kind) { m_side[kind ? 1 : 0]->click(); }

// Çubuktaki yazı, seçenekler ve çizimdeki işaretler
void WireDialog::showCutStep(const QString &warn) {
    const bool on = cutting();
    m_cutBar->setVisible(m_embedded && m_stage != 2);
    m_cutOpts->setVisible(on);
    m_cutCancel->setVisible(on);
    m_cutTitle->setVisible(on);
    m_cutTitle->setText(QString::fromUtf8(kCards[m_card]));
    const bool step = m_card == 2, dual = m_card == 3, lean = m_card < 2 && m_wall[1]->isChecked();
    for (QPushButton *b : m_wall) b->setVisible(m_card < 2);
    for (QPushButton *b : m_side) b->setVisible(dual);
    m_cutAngle->setVisible(lean || step);
    m_cutWide->setVisible(lean);
    m_cutTpText->setVisible(step);
    m_cutTp->setVisible(step);
    m_cutTpText->setText(m_machine->currentIndex() == 0 ? QStringLiteral("TP (tabladan)") : QStringLiteral("Açı başı (alttan)"));
    m_cutShiftText->setVisible(dual && m_cutItem >= 0);
    m_cutShift->setVisible(dual && m_cutItem >= 0);
    {
        const QSignalBlocker b1(m_cutThick), b2(m_cutTp);
        m_cutThick->setValue(m_thick->value());
        m_cutTp->setMaximum(m_thick->value());
        m_cutTp->setValue(m_landTp->value());
    }
    m_cutThick->setEnabled(m_height <= 0);  // modelde kalınlık parçadan gelir
    const bool model = dual && m_height > 0 && std::any_of(m_drawing.items.begin(), m_drawing.items.end(), [](const Polyline2D &p) { return !p.upper.empty(); });
    QString text;
    switch (m_cutStep) {
        case CutStep::Off:
            text = m_drawing.empty()   ? QStringLiteral("Önce çizim ya da model aç.")
                   : cutItems().empty() ? QStringLiteral("Yukarıdan kesimi seç: <b>Dişi, Erkek, Ağızlı ya da 4 Eksen</b>. Sonra parçaya tıkla.")
                                        : QStringLiteral("Yeni kesim için yukarıdan kesimi seç. Sol tuşla sürükleyince görünüm döner.");
            break;
        case CutStep::Choice: text = dual ? QStringLiteral("<b>Dişi mi, erkek mi?</b>") : QStringLiteral("<b>Dik mi, açılı mı?</b>"); break;
        case CutStep::Upper: text = model ? QStringLiteral("<b>Kesilecek şekle tıkla.</b>") : QStringLiteral("<b>Üstteki şekle tıkla.</b>"); break;
        case CutStep::Shape:
            text = dual ? QStringLiteral("<b>Şimdi alttaki şekle tıkla.</b>")
                   : m_cutAdded ? QStringLiteral("<b>Eklendi. Sıradaki şekle tıkla</b> ya da Bitir.")
                                : QStringLiteral("<b>Kesilecek şekle tıkla.</b>");
            break;
        case CutStep::Start: text = QStringLiteral("<b>Giriş deliği nerede?</b> Çizimdeki deliğe tıkla."); break;
        case CutStep::Entry: text = QStringLiteral("<b>Parçaya nereden girilsin?</b> Şeklin kenarına tıkla."); break;
    }
    if (m_cutStep == CutStep::Upper && m_cutAdded) text = QStringLiteral("Eklendi. ") + text;
    if (dual && m_cutItem >= 0 && m_cutLean > 0) text += QStringLiteral(" Tel en çok %1° yatar.").arg(m_cutLean, 0, 'f', 1);
    if (!warn.isEmpty()) text = QStringLiteral("<span style='color:#D93025'><b>%1</b></span>").arg(warn);
    m_cutText->setText(text);
    WireSection::Section sec;
    WirePreview::Guide g;
    g.on = on && m_cutStep != CutStep::Choice;
    if (on) {
        g.item = m_cutItem;
        if (m_cutItem >= 0) g.upper = m_cutUpper;
        else if (m_cutUp >= 0) g.upper = m_drawing.items[size_t(m_cutUp)].pts;
        g.wires = m_cutWires;
        g.hasStart = m_cutStep == CutStep::Entry;
        g.start = m_cutStart;
        if (step || lean) {
            const wire::CutRole r = cutRole();
            sec = {m_thick->value(), step ? m_land->value() : 0, r.taperAngle, m_landSide->currentIndex() == 1, r.kind == wire::CutKind::Punch,
                         QStringLiteral("%1, %2°").arg(step ? QStringLiteral("Ağızlı") : r.kind == wire::CutKind::Punch ? QStringLiteral("Erkek") : QStringLiteral("Dişi")).arg(m_cutAngle->value(), 0, 'g', 4)};
        }
    }
    m_section->set(sec);
    m_preview->setGuide(g);
}

// Kesilecek şekil: giriş deliği olarak kullanılan ve 1 mm'ye kadar olan daireler şekil sayılmaz
int WireDialog::cutShapeAt(QPointF w) const {
    std::vector<int> items;
    for (int i = 0; i < int(m_drawing.items.size()); ++i) {
        const Polyline2D &p = m_drawing.items[size_t(i)];
        if (!closedShape(p) || i == m_cutUp) continue;
        if (p.isCircle && (p.diameter <= m_startMax->value() + 1e-6 || std::any_of(m_starts.begin(), m_starts.end(), [&](const auto &s) { return s.first != i && std::hypot(s.second.x() - p.center.x(), s.second.y() - p.center.y()) < 0.01; }))) continue;
        items.push_back(i);
    }
    return wireui::contourAt(m_drawing, items, w, m_preview->scale() > 0 ? 9 / m_preview->scale() : 1);
}

// 4 eksen: iki şekil eşlenir, telin en çok yattığı açı bulunur
void WireDialog::cutPair() {
    m_cutWires.clear();
    m_cutLean = 0;
    if (m_card != 3 || m_cutItem < 0) return;
    Drawing2D d;
    d.items = {m_drawing.items[size_t(m_cutItem)]};
    if (m_cutUp >= 0) {
        m_cutUpper = wireui::placedUpper(m_drawing, m_cutUp, m_cutItem);
        d.items[0].paired = false;
        d.items[0].upper = m_cutUpper;
        d.items[0].upperShift = m_cutShift->value();
    } else {
        m_cutUpper = d.items[0].upper;
        if (m_cutShift->value()) d.items[0].paired = false, d.items[0].upperShift = m_cutShift->value();
    }
    wire::Settings s = settings();
    s.own.clear();
    s.roles.clear();
    s.entries.clear();
    s.axes = wire::Axes::Xyuv;
    s.kind = cutRole().kind;
    const std::vector<wire::Cut> cuts = wire::plan(d, s, {0});
    if (cuts.empty() || !cuts[0].xyuv()) return;
    for (size_t i = 0; i < cuts[0].lower.size(); ++i) m_cutWires.emplace_back(cuts[0].lower[i], cuts[0].upper[i]);
    m_cutLean = wire::maxTaper(cuts[0], wire::partThickness(s));
}

void WireDialog::cutHover(QPointF w) {
    if (!cutting() || m_cutStep == CutStep::Choice) return;
    WirePreview::Guide g = m_preview->guide();
    const double tol = m_preview->scale() > 0 ? 12 / m_preview->scale() : 1;
    g.hover = -1;
    g.hasMark = false;
    if (m_cutStep == CutStep::Upper || m_cutStep == CutStep::Shape) {
        g.hover = cutShapeAt(w);
    } else {
        const wire::CutKind kind = cutRole().kind;
        const wireui::Snap s = m_cutStep == CutStep::Start ? wireui::snapStart(m_drawing, m_cutItem, kind, w, tol) : wireui::snapEntry(m_drawing, m_cutItem, kind, m_cutStart, w, tol);
        g.hasMark = true;
        g.mark = s.at;
        g.bad = !s.bad.isEmpty();
        g.text = g.bad ? s.bad : s.what;
    }
    m_preview->setGuide(g);
}

void WireDialog::cutClick(QPointF w, bool right) {
    if (right) {  // bir adım geri
        switch (m_cutStep) {
            case CutStep::Entry: m_cutStep = CutStep::Start; break;
            case CutStep::Start:
                m_cutItem = -1;
                m_cutUpper.clear();
                m_cutWires.clear();
                m_cutStep = m_card == 3 && m_cutUp < 0 ? CutStep::Upper : CutStep::Shape;
                break;
            case CutStep::Shape:
                if (m_card == 3) m_cutUp = -1, m_cutStep = CutStep::Upper;
                else if (m_card < 2) m_cutStep = CutStep::Choice;
                break;
            case CutStep::Upper: m_cutStep = CutStep::Choice; break;
            default: break;
        }
        showCutStep();
        return;
    }
    const double tol = m_preview->scale() > 0 ? 12 / m_preview->scale() : 1;
    switch (m_cutStep) {
        case CutStep::Off: return;
        case CutStep::Choice: showCutStep(m_card == 3 ? QStringLiteral("Önce Dişi ya da Erkek düğmesine bas.") : QStringLiteral("Önce Dik ya da Açılı düğmesine bas.")); return;
        case CutStep::Upper:
        case CutStep::Shape: {
            const int i = cutShapeAt(w);
            if (i < 0) {
                std::vector<int> open;
                for (int k = 0; k < int(m_drawing.items.size()); ++k)
                    if (!closedShape(m_drawing.items[size_t(k)])) open.push_back(k);
                showCutStep(wireui::contourAt(m_drawing, open, w, tol) >= 0 ? QStringLiteral("Bu çizginin ucu açık. Kesmek için DXF'te kapalı şekil olmalı.") : QStringLiteral("Orada kapalı şekil yok. Şeklin çizgisine ya da içine tıkla."));
                return;
            }
            if (m_cutStep == CutStep::Upper && !(m_height > 0 && !m_drawing.items[size_t(i)].upper.empty())) {
                m_cutUp = i;
                m_cutStep = CutStep::Shape;
                break;
            }
            m_cutItem = i;
            if (const QString bad = cutConflict(); !bad.isEmpty()) {
                m_cutItem = -1;
                showCutStep(bad);
                return;
            }
            cutPair();
            if (m_card == 3 && m_cutWires.empty()) {
                m_cutItem = -1;
                m_cutUpper.clear();
                showCutStep(QStringLiteral("Bu iki şekil eşlenemedi, başka şekil seç."));
                return;
            }
            m_cutStep = CutStep::Start;
            break;
        }
        case CutStep::Start: {
            Polyline2D up;  // 4 eksende delik üst şeklin de doğru yanında olmalı
            up.closed = true;
            up.pts = m_cutUpper;
            wireui::Snap s = wireui::snapStart(m_drawing, m_cutItem, cutRole().kind, w, tol);
            if (s.bad.isEmpty() && m_cutUp >= 0) {
                Drawing2D d;
                d.items = {up};
                s.bad = wireui::snapStart(d, 0, cutRole().kind, s.at, 0).bad;
            }
            if (!s.bad.isEmpty()) {
                showCutStep(s.bad);
                return;
            }
            m_cutStart = s.at;
            if (s.dia > 0) m_holeDia = s.dia;
            m_cutStep = CutStep::Entry;
            break;
        }
        case CutStep::Entry: {
            const wireui::Snap s = wireui::snapEntry(m_drawing, m_cutItem, cutRole().kind, m_cutStart, w, tol);
            if (!s.bad.isEmpty()) {
                showCutStep(s.bad);
                return;
            }
            finishCut(s.at);
            return;
        }
    }
    showCutStep();  // sıradaki yer fare kıpırdayınca gösterilir
}

void WireDialog::finishCut(QPointF entry) {
    const int item = m_cutItem;
    const wire::CutRole role = cutRole();
    std::vector<int> items = cutItems();
    // Türü seçilmemiş eski konturlar şimdiki türünde kalır: genel tür değişince onlar değişmesin
    const wire::Settings s = settings();
    for (int i : items)
        if (!m_own.count(i) && !m_roles.count(i)) {
            const wire::ContourSettings c = wire::settingsFor(s, i);
            m_roles[i] = {c.kind, c.axes, c.taperAngle};
        }
    const bool first = items.empty() || items == std::vector<int>{item};
    m_loading = true;
    m_kind->setCurrentIndex(int(role.kind));
    if (first || role.axes == wire::Axes::Xyuv) {  // düzlemler parçanın iki yüzüne gelir
        m_axes->setCurrentIndex(0);
        syncThickness(true);
    }
    m_axes->setCurrentIndex(int(role.axes));
    if (role.taperAngle != 0) m_taper->setValue(role.taperAngle);
    m_loading = false;
    m_roles[item] = role;
    if (auto it = m_own.find(item); it != m_own.end()) it->second.kind = role.kind, it->second.axes = role.axes, it->second.taperAngle = role.taperAngle;
    m_starts[item] = m_cutStart;
    m_entries[item] = entry;
    if (m_card == 3 && onUpper && (m_cutUp >= 0 || m_cutShift->value())) onUpper(item, m_cutUpper, m_cutShift->value());
    if (std::find(items.begin(), items.end(), item) == items.end()) items.push_back(item);
    ++m_cutAdded;
    m_cutUp = m_cutItem = -1;
    m_cutUpper.clear();
    m_cutWires.clear();
    m_cutStep = m_card == 3 ? CutStep::Upper : CutStep::Shape;
    setCutItems(items);
    showCutStep();
}

void WireDialog::removeCuts(const std::vector<int> &gone) {
    if (gone.empty()) return;
    std::vector<int> items;
    for (int i : cutItems())
        if (std::find(gone.begin(), gone.end(), i) == gone.end()) items.push_back(i);
    for (int i : gone) m_own.erase(i), m_roles.erase(i), m_starts.erase(i), m_entries.erase(i);
    m_preview->setHighlight({});
    setCutItems(items);
    showCutStep();
}

void WireDialog::setEmbedded() {
    setWindowFlags(Qt::Widget);
    if (m_listGroup) m_listGroup->hide();
    if (m_closeBtn) m_closeBtn->hide();
    m_embedded = true;
    showCutStep();
    // liste gizlenince Genel sekmesinin altı boş kalmasın
    if (auto *v = qobject_cast<QVBoxLayout *>(m_listGroup ? m_listGroup->parentWidget()->layout() : nullptr)) v->addStretch(1);
}

void WireDialog::setCutItems(const std::vector<int> &items) {
    const bool old = m_loading;
    m_loading = true;
    for (int r = 0; r < m_list->count(); ++r) {
        QListWidgetItem *it = m_list->item(r);
        if (!(it->flags() & Qt::ItemIsUserCheckable)) continue;
        const int idx = it->data(Qt::UserRole).toInt();
        it->setCheckState(std::find(items.begin(), items.end(), idx) != items.end() ? Qt::Checked : Qt::Unchecked);
    }
    m_loading = old;
    rebuild();
}

std::vector<int> WireDialog::cutItems() const {
    std::vector<int> out;
    for (int r = 0; r < m_list->count(); ++r)
        if (m_list->item(r)->checkState() == Qt::Checked) out.push_back(m_list->item(r)->data(Qt::UserRole).toInt());
    return out;
}

void WireDialog::setHighlight(const std::vector<int> &items) { m_preview->setHighlight(items); }

std::vector<int> WireDialog::selectedContours() const { return m_tree->selected(); }

int WireDialog::cutKind() const { return m_kind->currentIndex(); }

void WireDialog::setPartHeight(double h, bool hasUpper) {
    m_height = h;
    m_loading = true;
    if (h > 0) m_thick->setValue(h);
    if (hasUpper) m_axes->setCurrentIndex(2);
    else if (m_axes->currentIndex() == 2) m_axes->setCurrentIndex(0);  // üst profil yok: XYUV anlamsız
    m_loading = false;
    followThickness();  // koşul tablosundaki kalınlık da modeli izler
    syncLand(false);
    rebuild();
}

void WireDialog::updatePassColumns() {
    const bool sod = m_machine->currentIndex() == 0;
    m_passes->setColumnHidden(0, !sod);
    m_passes->setColumnHidden(1, sod);
    m_passes->setColumnHidden(2, sod);
    m_passes->setColumnHidden(4, !sod);
    m_passes->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    if (!sod) {
        m_passes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_passes->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        m_passes->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    } else {
        m_passes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
        m_passes->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
        m_passes->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    }
}

void WireDialog::setPasses(const wire::Settings &s) {
    const bool old = m_loading;
    m_loading = true;
    m_passes->setRowCount(0);
    auto row = [&](const QString &c, int e, double f, double off, double tilt) {
        const int r = m_passes->rowCount();
        m_passes->insertRow(r);
        m_passes->setVerticalHeaderItem(r, new QTableWidgetItem(QString::number(r + 1)));
        m_passes->setItem(r, 0, new QTableWidgetItem(c));
        m_passes->setItem(r, 1, new QTableWidgetItem(QString::number(e)));
        m_passes->setItem(r, 2, new QTableWidgetItem(QString::number(f, 'g', 6)));
        m_passes->setItem(r, 3, new QTableWidgetItem(QString::number(off, 'f', 4)));
        m_passes->setItem(r, 4, new QTableWidgetItem(QString::number(tilt, 'g', 6)));
    };
    row(s.condCut, s.eCode, s.feed, s.offCut, s.tiltCut);
    for (const wire::Pass &p : s.skims) row(p.cond, p.e, p.feed, p.off, p.tilt);
    m_loading = old;
}

wire::Settings WireDialog::settings() const {
    wire::Settings s = wire::defaults(wire::Machine(m_machine->currentIndex()));
    s.programName = m_name->text().trimmed().isEmpty() ? QStringLiteral("FURCAM") : m_name->text().trimmed();
    s.kind = wire::CutKind(m_kind->currentIndex());
    s.cw = m_dir->currentIndex() == 0;
    s.leadLen = m_lead->value();
    s.entryAngle = m_angle->value();
    s.stopForCore = m_core->isChecked();
    s.offAdjust = m_adj->value();
    s.leadArc = m_leadType->currentIndex() == 1;
    s.leadArcR = m_leadR->value();
    s.order = m_order->currentIndex();
    s.noCore = m_noCore->isChecked();
    s.noCoreMaxDia = m_noCoreDia->value();
    s.noCoreStep = m_noCoreStep->value();
    s.tabs = m_tabs2->isChecked();
    s.tabLen = m_tabLen->value();
    s.tabSkims = m_tabSkims->isChecked();
    s.dropOff = m_dropOff->value() < -1e-9 ? -1 : m_dropOff->value();
    s.axes = wire::Axes(m_axes->currentIndex());
    s.taperAngle = m_taper->value();
    s.landLen = m_land->value();
    s.landGap = m_landGap->value();
    s.landBottom = m_landSide->currentIndex() == 1;
    s.uvMode = m_uv->currentIndex();
    const bool uv = s.axes == wire::Axes::Xyuv || std::any_of(m_roles.begin(), m_roles.end(), [](const auto &r) { return r.second.axes == wire::Axes::Xyuv; }) ||
                    std::any_of(m_own.begin(), m_own.end(), [](const auto &c) { return c.second.axes == wire::Axes::Xyuv; });
    s.partHeight = uv && m_height > 0 ? m_height : m_thick->value();
    s.alternate = m_alt->isChecked();
    s.dualFormat = m_dualFormat->currentIndex();
    s.taperFormat = m_taperFormat->currentIndex();
    s.sodickStyle = m_sodickStyle->currentIndex();
    s.bsa = m_bsa->isChecked();
    s.g54 = m_g54->isChecked();
    s.figNotes = m_fig->isChecked();
    s.aic = m_aic->text().simplified();
    s.corner = m_corner->isChecked() ? m_cornerX->value() : 0;
    s.taperFlip = m_taperFlip->isChecked();
    s.areaRate = m_rate->value();
    s.holeDia = m_holeDia;
    s.clamps = m_clamps;
    s.headDia = m_headDia;
    s.headGap = m_headGap;
    s.sequence = m_sequence;
    s.manual = m_manual;
    s.phaseOrder = m_phaseOrder;
    s.own = m_own;
    s.roles = m_roles;
    s.entries = m_entries;
    auto txt = [&](int r, int c) { return m_passes->item(r, c) ? m_passes->item(r, c)->text().trimmed() : QString(); };
    auto dbl = [&](int r, int c) { return QLocale::c().toDouble(txt(r, c).replace(QLatin1Char(','), QLatin1Char('.'))); };
    for (int r = 0; r < m_passes->rowCount(); ++r) {
        wire::Pass p;
        p.cond = txt(r, 0);
        p.e = txt(r, 1).toInt();
        p.feed = dbl(r, 2);
        p.off = dbl(r, 3);
        p.tilt = dbl(r, 4);
        if (r == 0) {
            s.condCut = p.cond;
            s.eCode = p.e;
            s.feed = p.feed;
            s.offCut = p.off;
            s.tiltCut = p.tilt;
        } else {
            s.skims.push_back(p);
        }
    }
    if (s.machine == wire::Machine::Sodick) {
        s.condApproach = m_c0->text();
        s.offApproach = m_h0->value();
        s.tp = m_tp->value();
        s.tn = m_tn->value();
    } else {
        s.z1 = m_z1->value();
        s.z2 = m_z2->value();
        s.z5 = m_z5->value();
        s.exitBack = m_back->value();
    }
    wire::setStepPlanes(s);
    return s;
}

namespace {
QString key(int machine, const char *k) { return QStringLiteral("%1/%2").arg(machine == 0 ? QStringLiteral("sodick") : QStringLiteral("fx"), QLatin1String(k)); }
}  // namespace

void WireDialog::loadSettings() {
    m_loading = true;
    QSettings q;
    q.beginGroup(QStringLiteral("wire"));
    const int mc = q.value(QStringLiteral("machine"), 0).toInt();
    const wire::Settings d = wire::defaults(wire::Machine(mc));
    m_machine->setCurrentIndex(mc);
    m_kind->setCurrentIndex(q.value(QStringLiteral("kind"), 0).toInt());
    m_dir->setCurrentIndex(q.value(key(mc, "cw"), d.cw).toBool() ? 0 : 1);
    m_lead->setValue(q.value(QStringLiteral("lead"), d.leadLen).toDouble());
    m_angle->setValue(q.value(QStringLiteral("angle"), d.entryAngle).toDouble());
    m_core->setChecked(q.value(QStringLiteral("core"), true).toBool());
    // Ofsetler tablodan aynen alınır (Furkan); düzeltme varsayılanı 0
    m_adj->setValue(q.value(key(mc, "adj"), 0.0).toDouble());
    m_leadType->setCurrentIndex(q.value(QStringLiteral("leadArc"), false).toBool() ? 1 : 0);
    m_leadR->setValue(q.value(QStringLiteral("leadR"), d.leadArcR).toDouble());
    m_order->setCurrentIndex(q.value(QStringLiteral("order"), 0).toInt());
    m_noCore->setChecked(false);  // yalnız eski projelerde
    m_noCoreDia->setValue(q.value(QStringLiteral("noCoreDia"), d.noCoreMaxDia).toDouble());
    m_noCoreStep->setValue(q.value(QStringLiteral("noCoreStep"), d.noCoreStep).toDouble());
    if (m_order->currentIndex() == 3 && m_manual.empty()) m_order->setCurrentIndex(0);  // elle sıra çizime özeldir
    m_alt->setChecked(q.value(QStringLiteral("alternate"), false).toBool());
    m_dualFormat->setCurrentIndex(q.value(QStringLiteral("dualYazim"), 1).toInt());
    m_taperFormat->setCurrentIndex(q.value(QStringLiteral("taperFormat"), 0).toInt());
    m_taperFlip->setChecked(q.value(QStringLiteral("taperFlip"), false).toBool());
    m_sodickStyle->setCurrentIndex(q.value(QStringLiteral("sodickStyle"), 1).toInt());
    m_fig->setChecked(q.value(QStringLiteral("figNotes"), true).toBool());
    m_g54->setChecked(q.value(QStringLiteral("g54"), true).toBool());
    m_bsa->setChecked(false);  // BSA ve köşe her yeni işte kapalı başlar; açıksa projede saklanır
    m_aic->setText(q.value(QStringLiteral("aic")).toString());
    m_corner->setChecked(false);
    m_cornerX->setValue(q.value(QStringLiteral("cornerX"), 1.0).toDouble());
    m_holeDia = q.value(QStringLiteral("holeDia"), d.holeDia).toDouble();
    m_headDia = q.value(key(mc, "headDia"), d.headDia).toDouble();
    m_sequence = wire::Sequence(q.value(QStringLiteral("sequence"), 0).toInt());
    m_tabs2->setChecked(q.value(QStringLiteral("tabs"), false).toBool());
    m_tabLen->setValue(q.value(QStringLiteral("tabLen"), d.tabLen).toDouble());
    m_tabSkims->setChecked(q.value(QStringLiteral("tabSkims"), d.tabSkims).toBool());
    m_dropOff->setValue(q.value(QStringLiteral("dropOff"), d.dropOff).toDouble());
    m_axes->setCurrentIndex(q.value(QStringLiteral("axes"), 0).toInt());
    m_taper->setValue(q.value(QStringLiteral("taper"), d.taperAngle).toDouble());
    m_uv->setCurrentIndex(q.value(QStringLiteral("uv"), 0).toInt());
    m_landGap->setValue(q.value(QStringLiteral("landGap"), d.landGap).toDouble());
    m_land->setValue(q.value(QStringLiteral("land"), d.landLen).toDouble());
    m_landSide->setCurrentIndex(q.value(QStringLiteral("landSide"), 0).toInt());
    const wire::Settings ds = wire::defaults(wire::Machine::Sodick), dm = wire::defaults(wire::Machine::MitsubishiFx);
    m_c0->setText(q.value(QStringLiteral("c0"), ds.condApproach).toString());
    m_h0->setValue(q.value(QStringLiteral("h0"), ds.offApproach).toDouble());
    m_tp->setValue(q.value(QStringLiteral("tp"), ds.tp).toDouble());
    m_tn->setValue(q.value(QStringLiteral("tn"), ds.tn).toDouble());
    m_z1->setValue(q.value(QStringLiteral("z1"), dm.z1).toDouble());
    m_z2->setValue(q.value(QStringLiteral("z2"), dm.z2).toDouble());
    m_z5->setValue(q.value(QStringLiteral("z5"), dm.z5).toDouble());
    m_back->setValue(q.value(QStringLiteral("back"), dm.exitBack).toDouble());
    m_startAuto->setChecked(true);
    m_startMax->setValue(1.0);
    {
        const double h = planesThickness() > 0.5 ? planesThickness() : 20;
        const bool own = mc == 0 && (m_axes->currentIndex() == 1 || m_axes->currentIndex() == 3);  // TP kalınlık değil
        m_thick->setValue(m_height > 0 ? m_height : own ? q.value(QStringLiteral("thick"), h).toDouble() : h);
        syncLand(false);
    }
    m_rate->setValue(q.value(mc == 1 ? QStringLiteral("rate") : QStringLiteral("sodick/rate"), d.areaRate).toDouble());
    // Pasolar: "koşul|E|F|ofset" listesi, tezgaha göre ayrı
    wire::Settings ps = d;
    const QStringList rows = q.value(key(mc, "passes")).toStringList();
    if (!rows.isEmpty()) {
        ps.skims.clear();
        for (int i = 0; i < rows.size(); ++i) {
            const QStringList f = rows[i].split(QLatin1Char('|'));
            if (f.size() < 4) continue;
            wire::Pass p{f[0], f[1].toInt(), f[2].toDouble(), f[3].toDouble(), f.value(4).toDouble()};
            if (i == 0) {
                ps.condCut = p.cond;
                ps.eCode = p.e;
                ps.feed = p.feed;
                ps.offCut = p.off;
                ps.tiltCut = p.tilt;
            } else {
                ps.skims.push_back(p);
            }
        }
    }
    setPasses(ps);
    m_loading = false;
}

void WireDialog::saveSettings() {
    QSettings q;
    q.beginGroup(QStringLiteral("wire"));
    const int mc = m_machine->currentIndex();
    q.setValue(QStringLiteral("machine"), mc);
    q.setValue(QStringLiteral("kind"), m_kind->currentIndex());
    q.setValue(key(mc, "cw"), m_dir->currentIndex() == 0);
    q.setValue(QStringLiteral("lead"), m_lead->value());
    q.setValue(QStringLiteral("angle"), m_angle->value());
    q.setValue(QStringLiteral("core"), m_core->isChecked());
    q.setValue(key(mc, "adj"), m_adj->value());
    q.setValue(QStringLiteral("leadArc"), m_leadType->currentIndex() == 1);
    q.setValue(QStringLiteral("leadR"), m_leadR->value());
    q.setValue(QStringLiteral("order"), m_order->currentIndex());
    q.setValue(QStringLiteral("noCoreDia"), m_noCoreDia->value());
    q.setValue(QStringLiteral("noCoreStep"), m_noCoreStep->value());
    q.setValue(QStringLiteral("tabs"), m_tabs2->isChecked());
    q.setValue(QStringLiteral("tabLen"), m_tabLen->value());
    q.setValue(QStringLiteral("tabSkims"), m_tabSkims->isChecked());
    q.setValue(QStringLiteral("dropOff"), m_dropOff->value());
    q.setValue(QStringLiteral("axes"), m_axes->currentIndex());
    q.setValue(QStringLiteral("taper"), m_taper->value());
    q.setValue(QStringLiteral("land"), m_land->value());
    q.setValue(QStringLiteral("landGap"), m_landGap->value());
    q.setValue(QStringLiteral("g54"), m_g54->isChecked());
    q.setValue(QStringLiteral("figNotes"), m_fig->isChecked());
    q.setValue(QStringLiteral("landSide"), m_landSide->currentIndex());
    q.setValue(QStringLiteral("thick"), m_thick->value());
    q.setValue(QStringLiteral("uv"), m_uv->currentIndex());
    q.setValue(QStringLiteral("c0"), m_c0->text());
    q.setValue(QStringLiteral("h0"), m_h0->value());
    q.setValue(QStringLiteral("tp"), m_tp->value());
    q.setValue(QStringLiteral("tn"), m_tn->value());
    q.setValue(QStringLiteral("z1"), m_z1->value());
    q.setValue(QStringLiteral("z2"), m_z2->value());
    q.setValue(QStringLiteral("z5"), m_z5->value());
    q.setValue(QStringLiteral("back"), m_back->value());
    q.setValue(mc == 1 ? QStringLiteral("rate") : QStringLiteral("sodick/rate"), m_rate->value());
    q.setValue(QStringLiteral("alternate"), m_alt->isChecked());
    q.setValue(QStringLiteral("dualYazim"), m_dualFormat->currentIndex());
    q.setValue(QStringLiteral("taperFormat"), m_taperFormat->currentIndex());
    q.setValue(QStringLiteral("taperFlip"), m_taperFlip->isChecked());
    q.setValue(QStringLiteral("sodickStyle"), m_sodickStyle->currentIndex());
    q.setValue(QStringLiteral("aic"), m_aic->text());
    q.setValue(QStringLiteral("cornerX"), m_cornerX->value());
    q.setValue(QStringLiteral("holeDia"), m_holeDia);
    q.setValue(key(mc, "headDia"), m_headDia);
    q.setValue(QStringLiteral("sequence"), int(m_sequence));
    const wire::Settings s = settings();
    QStringList rows;
    rows << QStringLiteral("%1|%2|%3|%4|%5").arg(s.condCut).arg(s.eCode).arg(s.feed, 0, 'g', 8).arg(s.offCut, 0, 'g', 8).arg(s.tiltCut, 0, 'g', 8);
    for (const wire::Pass &p : s.skims) rows << QStringLiteral("%1|%2|%3|%4|%5").arg(p.cond).arg(p.e).arg(p.feed, 0, 'g', 8).arg(p.off, 0, 'g', 8).arg(p.tilt, 0, 'g', 8);
    q.setValue(key(mc, "passes"), rows);
    q.setValue(key(mc, "dbPick"), QStringList{m_dbPick.mat, m_dbPick.wire, m_dbPick.water, QString::number(m_dbPick.head), QString::number(m_dbPick.cuts), m_dbUsed ? QStringLiteral("1") : QStringLiteral("0")});
}

QJsonObject WireDialog::state() const {
    const wire::Settings s = settings();
    QJsonObject o{{"machine", m_machine->currentIndex()}, {"name", m_name->text()}, {"kind", m_kind->currentIndex()}, {"dir", m_dir->currentIndex()},
                  {"lead", m_lead->value()}, {"angle", m_angle->value()}, {"core", m_core->isChecked()}, {"adj", m_adj->value()},
                  {"leadType", m_leadType->currentIndex()}, {"leadR", m_leadR->value()}, {"order", m_order->currentIndex()},
                  {"noCore", m_noCore->isChecked()}, {"noCoreDia", m_noCoreDia->value()}, {"noCoreStep", m_noCoreStep->value()},
                  {"axes", m_axes->currentIndex()}, {"taper", m_taper->value()}, {"land", m_land->value()}, {"landSide", m_landSide->currentIndex()}, {"uv", m_uv->currentIndex()}, {"height", m_height},
                  {"tabs", m_tabs2->isChecked()}, {"tabLen", m_tabLen->value()}, {"tabSkims", m_tabSkims->isChecked()}, {"dropOff", m_dropOff->value()},
                  {"c0", m_c0->text()}, {"h0", m_h0->value()}, {"tp", m_tp->value()}, {"tn", m_tn->value()},
                  {"z1", m_z1->value()}, {"z2", m_z2->value()}, {"z5", m_z5->value()}, {"back", m_back->value()}, {"rate", m_rate->value()}};
    QJsonArray passes{QJsonObject{{"cond", s.condCut}, {"e", s.eCode}, {"f", s.feed}, {"off", s.offCut}, {"a", s.tiltCut}}};
    for (const wire::Pass &p : s.skims) passes.append(QJsonObject{{"cond", p.cond}, {"e", p.e}, {"f", p.feed}, {"off", p.off}, {"a", p.tilt}});
    o["passes"] = passes;
    QJsonArray items, starts;
    for (int i : cutItems()) items.append(i);
    for (const auto &[i, p] : m_starts) starts.append(QJsonArray{i, p.x(), p.y()});
    o["thick"] = m_thick->value();
    o["zero"] = QJsonArray{m_zero.x(), m_zero.y()};
    o["startAuto"] = m_startAuto->isChecked();
    o["startMax"] = m_startMax->value();
    o["alternate"] = m_alt->isChecked();
    o["dualFormat"] = m_dualFormat->currentIndex();
    o["taperFormat"] = m_taperFormat->currentIndex();
    o["taperFlip"] = m_taperFlip->isChecked();
    o["sodickStyle"] = m_sodickStyle->currentIndex();
    o["landGap"] = m_landGap->value();
    o["g54"] = m_g54->isChecked();
    o["figNotes"] = m_fig->isChecked();
    o["bsa"] = m_bsa->isChecked();
    o["aic"] = m_aic->text();
    o["corner"] = m_corner->isChecked();
    o["cornerX"] = m_cornerX->value();
    o["db"] = QJsonObject{{"table", m_dbPick.table}, {"mat", m_dbPick.mat}, {"wire", m_dbPick.wire}, {"thick", m_dbPick.thick}, {"head", m_dbPick.head},
                          {"cuts", m_dbPick.cuts}, {"water", m_dbPick.water}, {"used", m_dbUsed}};
    o["holeDia"] = m_holeDia;
    o["sequence"] = int(m_sequence);
    o["headDia"] = m_headDia;
    o["headGap"] = m_headGap;
    QJsonArray clamps;
    for (const wire::Clamp &c : m_clamps) clamps.append(QJsonArray{c.at.x(), c.at.y(), c.w, c.d, c.h, c.below ? 1 : 0});
    o["clamps"] = clamps;
    const auto list = [](const std::vector<int> &v) {
        QJsonArray a;
        for (int i : v) a.append(i);
        return a;
    };
    o["manual"] = list(m_manual);
    o["phaseOrder"] = QJsonArray{list(m_phaseOrder[0]), list(m_phaseOrder[1]), list(m_phaseOrder[2])};
    QJsonArray own;
    for (const auto &[i, c] : m_own) own.append(QJsonObject{{"item", i}, {"set", wire::contourToJson(c)}});
    o["own"] = own;
    QJsonArray roles, entries;
    for (const auto &[i, r] : m_roles) roles.append(QJsonObject{{"item", i}, {"kind", int(r.kind)}, {"axes", int(r.axes)}, {"angle", r.taperAngle}});
    for (const auto &[i, p] : m_entries) entries.append(QJsonArray{i, p.x(), p.y()});
    o["roles"] = roles;
    o["entries"] = entries;
    o["items"] = items;
    o["starts"] = starts;
    return o;
}

void WireDialog::restoreState(const QJsonObject &o) {
    cancelCut();
    m_loading = true;
    auto combo = [&](QComboBox *c, const char *k) { if (o.contains(QLatin1String(k))) c->setCurrentIndex(std::clamp(o.value(QLatin1String(k)).toInt(), 0, c->count() - 1)); };
    auto num = [&](QDoubleSpinBox *b, const char *k) { if (o.contains(QLatin1String(k))) b->setValue(o.value(QLatin1String(k)).toDouble()); };
    combo(m_machine, "machine");
    const int mc = m_machine->currentIndex();
    m_sodick->setVisible(mc == 0);
    m_fx->setVisible(mc == 1);
    updatePassColumns();
    loadDb();
    m_loading = true;
    m_name->setText(o.value("name").toString());
    combo(m_kind, "kind"); combo(m_dir, "dir"); combo(m_leadType, "leadType"); combo(m_order, "order"); combo(m_axes, "axes"); combo(m_uv, "uv"); combo(m_landSide, "landSide");
    num(m_lead, "lead"); num(m_angle, "angle"); num(m_adj, "adj"); num(m_leadR, "leadR"); num(m_noCoreDia, "noCoreDia"); num(m_noCoreStep, "noCoreStep");
    num(m_taper, "taper"); num(m_land, "land"); num(m_h0, "h0"); num(m_tp, "tp"); num(m_tn, "tn"); num(m_z1, "z1"); num(m_z2, "z2"); num(m_z5, "z5"); num(m_back, "back"); num(m_rate, "rate");
    m_core->setChecked(o.value("core").toBool(true));
    m_noCore->setChecked(o.value("noCore").toBool());
    m_tabs2->setChecked(o.value("tabs").toBool());
    num(m_tabLen, "tabLen");
    m_tabSkims->setChecked(o.value("tabSkims").toBool(true));
    m_dropOff->setValue(o.value("dropOff").toDouble(-1));
    if (o.contains("c0")) m_c0->setText(o.value("c0").toString());
    m_height = o.value("height").toDouble();
    m_thick->setValue(o.contains("thick") ? o.value("thick").toDouble() : m_height > 0 ? m_height : planesThickness() > 0.5 ? planesThickness() : 20);
    syncLand(false);
    m_startAuto->setChecked(o.value("startAuto").toBool());  // eski projede küçük daireler kesiliyordu
    num(m_startMax, "startMax");
    m_drawnDia = -1;
    m_zero = QPointF(o.value("zero").toArray().at(0).toDouble(), o.value("zero").toArray().at(1).toDouble());
    const QJsonArray passes = o.value("passes").toArray();
    if (!passes.isEmpty()) {
        wire::Settings s = settings();
        s.skims.clear();
        for (int i = 0; i < passes.size(); ++i) {
            const QJsonObject p = passes[i].toObject();
            const wire::Pass w{p.value("cond").toString(), p.value("e").toInt(), p.value("f").toDouble(), p.value("off").toDouble(), p.value("a").toDouble()};
            if (i == 0) {
                s.condCut = w.cond;
                s.eCode = w.e;
                s.feed = w.feed;
                s.offCut = w.off;
                s.tiltCut = w.tilt;
            } else {
                s.skims.push_back(w);
            }
        }
        setPasses(s);
    }
    // Eski projelerde bu alanlar yok: varsayılana döner
    m_alt->setChecked(o.value("alternate").toBool());
    combo(m_dualFormat, "dualFormat"); combo(m_taperFormat, "taperFormat");
    if (o.contains("taperFlip")) m_taperFlip->setChecked(o.value("taperFlip").toBool());
    m_landGap->setValue(o.value("landGap").toDouble(0.05));
    m_fig->setChecked(o.value("figNotes").toBool(true));
    m_g54->setChecked(o.value("g54").toBool(true));
    m_bsa->setChecked(o.value("bsa").toBool());
    m_aic->setText(o.value("aic").toString());
    m_corner->setChecked(o.value("corner").toBool());
    num(m_cornerX, "cornerX");
    m_sodickStyle->setCurrentIndex(std::clamp(o.value("sodickStyle").toInt(1), 0, 1));
    {
        const QJsonObject b = o.value("db").toObject();
        m_dbUsed = b.value("used").toBool();
        if (!b.value("mat").toString().isEmpty()) {
            m_dbPick = {b.value("table").toString(), b.value("mat").toString(), b.value("wire").toString(), b.value("water").toString(), b.value("thick").toDouble(), b.value("head").toInt(), b.value("cuts").toInt()};
            if (const int i = m_dbTable->findText(m_dbPick.table); i >= 0) m_dbTable->setCurrentIndex(i);
            fillDbCombos(1, true);
        }
    }
    m_holeDia = o.value("holeDia").toDouble(2.0);
    m_sequence = wire::Sequence(std::clamp(o.value("sequence").toInt(), 0, 1));
    if (o.contains("headDia")) m_headDia = o.value("headDia").toDouble();
    m_headGap = o.value("headGap").toDouble(0.1);
    m_clamps.clear();
    for (const QJsonValue &v : o.value("clamps").toArray()) {
        const QJsonArray a = v.toArray();
        m_clamps.push_back({QPointF(a.at(0).toDouble(), a.at(1).toDouble()), a.at(2).toDouble(), a.at(3).toDouble(), a.at(4).toDouble(), a.at(5).toInt() == 1});
    }
    const int count = int(m_drawing.items.size());
    const auto ints = [count](const QJsonValue &v) {
        std::vector<int> out;
        for (const QJsonValue &x : v.toArray())
            if (const int i = x.toInt(-1); i >= 0 && i < count) out.push_back(i);
        return out;
    };
    m_manual = ints(o.value("manual"));
    for (int k = 0; k < 3; ++k) m_phaseOrder[size_t(k)] = ints(o.value("phaseOrder").toArray().at(k));
    m_own.clear();
    for (const QJsonValue &v : o.value("own").toArray())
        if (const int i = v.toObject().value("item").toInt(-1); i >= 0 && i < count) m_own[i] = wire::contourFromJson(v.toObject().value("set").toObject());
    m_roles.clear();
    for (const QJsonValue &v : o.value("roles").toArray()) {
        const QJsonObject r = v.toObject();
        if (const int i = r.value("item").toInt(-1); i >= 0 && i < count)
            m_roles[i] = {wire::CutKind(std::clamp(r.value("kind").toInt(), 0, 2)), wire::Axes(std::clamp(r.value("axes").toInt(), 0, 3)), r.value("angle").toDouble()};
    }
    m_entries.clear();
    for (const QJsonValue &v : o.value("entries").toArray())
        if (const QJsonArray a = v.toArray(); a.at(0).toInt(-1) >= 0 && a.at(0).toInt() < count) m_entries[a.at(0).toInt()] = QPointF(a.at(1).toDouble(), a.at(2).toDouble());
    m_starts.clear();
    for (const QJsonValue &v : o.value("starts").toArray()) {
        const QJsonArray a = v.toArray();
        m_starts[a.at(0).toInt()] = QPointF(a.at(1).toDouble(), a.at(2).toDouble());
    }
    m_loading = false;
    std::vector<int> items;
    for (const QJsonValue &v : o.value("items").toArray()) items.push_back(v.toInt());
    setCutItems(items);  // yeniden hesaplar
}

void WireDialog::machineChanged() {
    // Yön, telafi tarafı ve pasolar tezgaha göre (her tezgahın kendi kaydı)
    saveSettings();
    const int mc = m_machine->currentIndex();
    QSettings q;
    q.setValue(QStringLiteral("wire/machine"), mc);
    loadSettings();
    m_sodick->setVisible(mc == 0);
    m_fx->setVisible(mc == 1);
    updatePassColumns();
    loadDb();
    // Koşul, ofset ve yön tezgaha aittir: kontura özel ayarlar yeni tezgahın genel değerlerini alır
    const wire::Settings s = settings();
    for (auto &[i, c] : m_own) {
        c.aic = s.aic; c.condApproach = s.condApproach; c.condCut = s.condCut; c.eCode = s.eCode; c.feed = s.feed;
        c.offApproach = s.offApproach; c.offCut = s.offCut; c.skims = s.skims; c.cw = s.cw;
    }
    rebuild();
}

// ---------------- koşul veritabanı ----------------

QString WireDialog::dbCsvPath() const {
    return wiredb::csvPath(m_machine->currentIndex() == 0);
}

void WireDialog::dbSearch(bool sodick, const QString &file) {
    if (sodick != (m_machine->currentIndex() == 0)) return;
    m_dbInfo->setText(QStringLiteral("Koşul veritabanı bulundu, alınıyor: %1. Bu sırada çalışmaya devam edebilirsin.").arg(QDir::toNativeSeparators(file)));
}

void WireDialog::dbArrived(bool sodick, bool ok) {
    if (sodick != (m_machine->currentIndex() == 0)) return;
    if (ok) {
        loadDb();
        m_dbInfo->setText(QStringLiteral("Koşul tablosu bu bilgisayardan kendiliğinden alındı. ") + m_dbInfo->text());
    } else {
        m_dbInfo->setText(QStringLiteral("Bulunan koşul veritabanı okunamadı. Dosyayı düğmeyle kendin seç."));
    }
}

void WireDialog::importDb() {
    const bool sod = m_machine->currentIndex() == 0;
    QSettings q;
    const QString mdb = QFileDialog::getOpenFileName(this, sod ? QStringLiteral("Sodick koşul veritabanı") : QStringLiteral("Mitsubishi koşul veritabanı"),
                                                     q.value(QStringLiteral("wire/mdbDir")).toString(),
                                                     QStringLiteral("Access veritabanı (*.mdb);;FurCam koşul CSV (*.csv)"));
    if (mdb.isEmpty()) return;
    q.setValue(QStringLiteral("wire/mdbDir"), QFileInfo(mdb).absolutePath());
    const QString out = dbCsvPath();
    if (mdb.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)) {
        QFile::remove(out);
        QFile::copy(mdb, out);
        loadDb();
        return;
    }
#ifdef Q_OS_WIN
    QProcess *proc = wiredb::startExport(mdb, out, sod, this);
    QProgressDialog pd(QStringLiteral("Koşul veritabanı aktarılıyor… (büyük dosyada birkaç dakika sürebilir)"), QString(), 0, 0, this);
    pd.setWindowModality(Qt::WindowModal);
    pd.setMinimumDuration(0);
    pd.show();
    while (!proc->waitForFinished(100)) {
        QCoreApplication::processEvents();
        if (proc->state() == QProcess::NotRunning) break;
    }
    pd.close();
    QString log;
    const bool ok = wiredb::exported(proc, &log);
    proc->deleteLater();
    if (!ok) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Veritabanı aktarılamadı.\n\n%1").arg(log.left(1500)));
        return;
    }
    loadDb();
#else
    QMessageBox::information(this, windowTitle(), QStringLiteral(".mdb aktarma yalnız Windows'ta çalışır (32 bit Jet sürücüsü). CSV seçebilirsiniz."));
#endif
}

void WireDialog::loadDb() {
    m_db.clear();
    QString err;
    if (QFileInfo::exists(dbCsvPath())) m_db = wire::loadRecipes(dbCsvPath(), &err);
    const bool old = m_loading;
    m_loading = true;
    m_dbTable->clear();
    QStringList tables;
    for (const auto &r : m_db)
        if (!tables.contains(r.machine)) tables << r.machine;
    m_dbTable->addItems(tables);
    // Varsayılan tablo: Sodick VZ (VZ300L; Furkan'ın son örneği bu tablodan), Mitsubishi FX30 = FXG
    const QString want = m_machine->currentIndex() == 0 ? QStringLiteral("VZ") : QStringLiteral("FXG");
    for (int i = 0; i < tables.size(); ++i)
        if (tables[i].contains(want, Qt::CaseInsensitive)) { m_dbTable->setCurrentIndex(i); break; }
    QSettings q;
    const QString last = q.value(key(m_machine->currentIndex(), "dbTable")).toString();
    if (tables.contains(last)) m_dbTable->setCurrentText(last);
    m_loading = old;
    for (QComboBox *c : {m_dbTable, m_dbMat, m_dbWire, m_dbThick, m_dbHead}) c->setEnabled(!m_db.empty());
    m_dbRecipe->setVisible(!m_db.empty());
    if (m_db.empty())
        m_dbInfo->setText(err.isEmpty() ? QStringLiteral("Henüz koşul veritabanı aktarılmadı. Tezgahın .mdb dosyasını seçin (ör. Masaüstü\\%1\\Data\\%1.mdb).")
                                              .arg(m_machine->currentIndex() == 0 ? QStringLiteral("Sodick") : QStringLiteral("Mitsubishi"))
                                        : err);
    {
        const QString g = key(m_machine->currentIndex(), "dbPick");
        const QStringList v = q.value(g).toStringList();  // malzeme, tel, özellik, kafa, paso, uygulandı
        m_dbPick = DbPick();
        m_dbPick.mat = v.value(0);
        m_dbPick.wire = v.value(1);
        m_dbPick.water = v.value(2);
        m_dbPick.head = v.value(3).toInt();
        m_dbPick.cuts = v.value(4).toInt();
        m_dbUsed = v.value(5) == QLatin1String("1") && !m_db.empty();
    }
    fillDbCombos(1, true);
}

// level: hangi kutudan sonrası yeniden dolar (1 malzeme .. 4 kafa, 5 satırlar). fromPick: seçim m_dbPick'ten gelir, yoksa kutulardan
void WireDialog::fillDbCombos(int level, bool fromPick) {
    const bool old = m_loading;
    m_loading = true;
    const QString tab = m_dbTable->currentText();
    if (!fromPick) {
        if (level > 1) m_dbPick.mat = m_dbMat->currentText();
        if (level > 2) m_dbPick.wire = m_dbWire->currentData().toString();
        if (level > 3) m_dbPick.thick = m_dbThick->currentData().toDouble();
        if (level > 4) m_dbPick.head = m_dbHead->currentData().toInt();
    }
    const DbPick want = m_dbPick;
    const auto steel = [](const QString &m) {
        return m.compare(QLatin1String("ST"), Qt::CaseInsensitive) == 0 || m.contains(QLatin1String("steel"), Qt::CaseInsensitive) || m.contains(QStringLiteral("çelik"), Qt::CaseInsensitive);
    };
    if (level <= 1) {
        m_dbMat->clear();
        QStringList v;
        for (const auto &r : m_db)
            if (r.machine == tab && !v.contains(r.material)) v << r.material;
        m_dbMat->addItems(v);
        int idx = int(v.indexOf(want.mat));
        if (idx < 0)
            for (int i = 0; i < v.size() && idx < 0; ++i)
                if (steel(v[i])) idx = i;
        m_dbMat->setCurrentIndex(std::max(0, idx));
    }
    const QString mat = m_dbMat->currentText();
    if (level <= 2) {
        m_dbWire->clear();
        std::vector<std::pair<double, QString>> v;
        for (const auto &r : m_db)
            if (r.machine == tab && r.material == mat && std::none_of(v.begin(), v.end(), [&](const auto &x) { return x.second == r.wire; })) v.push_back({r.wireDia, r.wire});
        std::sort(v.begin(), v.end());
        int sel = -1;
        double dia = 0.25;  // Furkan: varsayılan 0,25
        for (const auto &r : m_db)
            if (r.wire == want.wire && r.wireDia > 0) dia = r.wireDia;
        for (size_t i = 0; i < v.size(); ++i) {
            m_dbWire->addItem(QStringLiteral("%1  (Ø%2)").arg(v[i].second).arg(v[i].first, 0, 'f', 2), v[i].second);
            if (v[i].second == want.wire) sel = int(i);
        }
        if (sel < 0) {
            sel = 0;
            for (size_t i = 0; i < v.size(); ++i)
                if (std::fabs(v[i].first - dia) < std::fabs(v[size_t(sel)].first - dia) - 1e-9) sel = int(i);
        }
        m_dbWire->setCurrentIndex(sel);
    }
    const QString wireName = m_dbWire->currentData().toString();
    if (level <= 3) {
        const double th = want.thick > 0 ? want.thick : m_thick->value();
        m_dbThick->clear();
        std::vector<double> v;
        for (const auto &r : m_db)
            if (r.machine == tab && r.material == mat && r.wire == wireName && std::find(v.begin(), v.end(), r.thickness) == v.end()) v.push_back(r.thickness);
        std::sort(v.begin(), v.end());
        int sel = 0;
        for (size_t i = 0; i < v.size(); ++i) {
            m_dbThick->addItem(QStringLiteral("%1 mm").arg(v[i], 0, 'g', 6), v[i]);
            if (std::fabs(v[i] - th) <= std::fabs(v[size_t(sel)] - th) + 1e-9) sel = int(i);  // tam ortadaysa kalını (15 mm: 20)
        }
        m_dbThick->setCurrentIndex(sel);
    }
    const double th = m_dbThick->currentData().toDouble();
    const auto match = [&](const wire::Recipe &r) { return r.machine == tab && r.material == mat && r.wire == wireName && std::fabs(r.thickness - th) < 1e-9; };
    if (level <= 4) {
        m_dbHead->clear();
        for (int h = 0; h <= 4; ++h)
            if (std::any_of(m_db.begin(), m_db.end(), [&](const wire::Recipe &r) { return match(r) && r.head() == h; })) m_dbHead->addItem(wire::headName(h), h);
        m_dbHead->setCurrentIndex(std::max(0, m_dbHead->findData(want.head)));
        m_dbHead->setEnabled(m_dbHead->count() > 1 || (m_dbHead->count() == 1 && m_dbHead->itemData(0).toInt() != 4));  // FXG: tabloda kafa durumu yok
    }
    const int head = m_dbHead->currentData().toInt();
    m_dbRecipe->clearSelection();
    m_dbRecipe->setRowCount(0);
    int sel = -1, best = -1;
    for (int i = 0; i < int(m_db.size()); ++i) {
        const auto &r = m_db[size_t(i)];
        if (!match(r) || r.head() != head) continue;
        const int row = m_dbRecipe->rowCount();
        m_dbRecipe->insertRow(row);
        const QString surface = r.ra > 0 && !r.surface.isEmpty() ? QStringLiteral("%1 (Ra %2)").arg(r.surface).arg(r.ra, 0, 'g', 3) : r.surface;
        const QString text[4] = {QString::number(r.cuts), r.water().isEmpty() ? r.tech : r.water(), surface, r.pass(1) ? QString::number(r.pass(1)->off, 'f', 4) : QString()};
        for (int c = 0; c < 4; ++c) {
            auto *it = new QTableWidgetItem(text[c]);
            it->setData(Qt::UserRole, i);
            it->setToolTip(r.label());
            m_dbRecipe->setItem(row, c, it);
        }
        // Önceki seçime en yakın satır: aynı paso sayısı, aynı özellik. Seçim yoksa en çok pasolu
        const int score = want.cuts > 0 ? (r.cuts == want.cuts ? 200 : 100 - std::abs(r.cuts - want.cuts) * 4) + (r.water() == want.water ? 2 : 0) : r.cuts;
        if (score > best) { best = score; sel = row; }
    }
    if (sel >= 0) m_dbRecipe->selectRow(sel);
    if (!m_db.empty())
        m_dbInfo->setText(sel < 0       ? QStringLiteral("Bu malzeme, tel ve kalınlık için kayıt yok. Başka telin değerleri kullanılmaz.")
                          : m_dbUsed    ? QStringLiteral("Pasolar bu satırdan dolduruldu.")
                                        : QStringLiteral("Bir satıra tıkla: koşullar, pasolar ve ofsetler ona göre dolar."));
    m_loading = old;
}

void WireDialog::applyDbRecipe() {
    const auto rows = m_dbRecipe->selectedItems();
    const int i = rows.isEmpty() ? -1 : rows.front()->data(Qt::UserRole).toInt();
    if (i < 0 || i >= int(m_db.size())) return;
    const wire::Recipe &r = m_db[size_t(i)];
    wire::Settings s = settings();
    wire::applyRecipe(r, s);
    m_loading = true;
    if (s.machine == wire::Machine::Sodick) {
        m_c0->setText(s.condApproach);
        m_aic->setText(s.aic);
        m_aic->setCursorPosition(0);
        m_h0->setValue(s.offApproach);
    }
    m_rate->setValue(s.areaRate);
    m_loading = false;
    setPasses(s);
    m_dbUsed = true;
    m_dbPick = {r.machine, r.material, r.wire, r.water(), r.thickness, r.head(), r.cuts};
    QSettings q;
    const int mc = m_machine->currentIndex();
    q.setValue(key(mc, "dbTable"), r.machine);
    q.setValue(key(mc, "dbMat"), r.material);
    QString note = QStringLiteral("Uygulandı: %1, %2, %3 mm%4, %5 paso.").arg(r.material, r.wire).arg(r.thickness, 0, 'g', 6)
                       .arg(r.head() == 4 ? (r.water().isEmpty() ? QString() : QStringLiteral(", ") + r.water()) : QStringLiteral(", ") + wire::headName(r.head()).toLower()).arg(r.cuts);
    if (std::fabs(r.thickness - m_thick->value()) > 0.01) note += QStringLiteral(" Parça %1 mm, tabloda seçilen kalınlık %2 mm.").arg(m_thick->value(), 0, 'g', 6).arg(r.thickness, 0, 'g', 6);
    if (s.machine == wire::Machine::MitsubishiFx && !r.pass(100)) note += QStringLiteral(" Tabloda giriş koşulu yok: giriş 1. paso koşuluyla yapılır.");
    if (s.machine == wire::Machine::Sodick && !r.full) note += QStringLiteral(" Tablo eski: açı telafisi ve kesim hızı için .mdb dosyasını yeniden aktar.");
    if (!m_own.empty()) note += QStringLiteral(" Kendi ayarı olan %1 kontur değişmedi.").arg(m_own.size());
    m_dbInfo->setText(note);
    rebuild();
}

// Kutulardan seçer gibi (sınama ve ekran görüntüsü)
bool WireDialog::pickDb(const QString &material, const QString &wire, int head, int cuts) {
    const auto set = [](QComboBox *c, int i) { if (i >= 0) c->setCurrentIndex(i); return i >= 0; };
    if (!set(m_dbMat, m_dbMat->findText(material)) || !set(m_dbWire, m_dbWire->findData(wire)) || !set(m_dbHead, m_dbHead->findData(head))) return false;
    for (int r = 0; r < m_dbRecipe->rowCount(); ++r)
        if (m_dbRecipe->item(r, 0)->text().toInt() == cuts) {
            m_dbRecipe->selectRow(r);
            if (!m_dbUsed) applyDbRecipe();
            return true;
        }
    return false;
}

// Parça kalınlığı değişince tablodan seçilmiş koşul da en yakın kalınlığa geçer
void WireDialog::followThickness() {
    if (m_db.empty()) return;
    const double was = m_dbThick->currentData().toDouble();
    m_dbPick.thick = m_thick->value();
    fillDbCombos(3, true);
    m_dbPick.thick = m_dbThick->currentData().toDouble();
    if (m_dbUsed && std::fabs(m_dbPick.thick - was) > 1e-9) {  // henüz satır seçilmediyse yalnız kutu izler, değer yazılmaz
        const DbPick old = m_dbPick;
        applyDbRecipe();
        // İstenen tür ya da paso sayısı bu kalınlıkta yoksa sessizce başkasına geçilmez
        if (m_dbPick.water != old.water || m_dbPick.cuts != old.cuts)
            m_dbInfo->setText(QStringLiteral("DİKKAT: bu kalınlıkta %1 %2 paso yok, %3 %4 paso alındı. ").arg(old.water).arg(old.cuts).arg(m_dbPick.water).arg(m_dbPick.cuts) + m_dbInfo->text());
    }
}

// "Girişi elle seç" basılıyken önizlemede tıklama: en yakın seçili konturun başlangıç deliği bu nokta olur (sağ tık: geri al)
void WireDialog::rebuild() {
    std::vector<int> ids;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked) ids.push_back(m_list->item(i)->data(Qt::UserRole).toInt());
    QStringList notes;
    // Çizimdeki küçük daireler: giriş deliği olur, kesilmez. Elle verilen yer önce gelir
    std::map<int, QPointF> starts;
    {
        const wire::Settings k = settings();
        const wireui::DrawnStarts f = wireui::drawnStarts(m_drawing, ids, [&](int i) { return wire::settingsFor(k, i).kind; }, startHoleMax());
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](int i) { return f.circles.count(i) > 0; }), ids.end());
        starts = f.starts;
        for (const auto &[i, p] : m_starts) starts[i] = p;
        if (m_drawnDia >= 0 && f.dia > 0 && f.dia != m_drawnDia) m_holeDia = f.dia;
        m_drawnDia = f.dia;
        const size_t crowd = size_t(std::count_if(ids.begin(), ids.end(), [&](int i) { return !m_starts.count(i); }));
        if (!f.circles.empty() && crowd) notes << QStringLiteral("%1 küçük daire giriş deliği sayıldı, ayrıca kesilmez.").arg(f.circles.size());
    }
    m_zeroInfo->setText(std::hypot(m_zero.x(), m_zero.y()) < 1e-9 ? QStringLiteral("Çizimin kendi sıfırı") : QStringLiteral("Seçildi"));
    const wire::Settings s = settings();
    std::vector<wire::Cut> cuts = ids.empty() ? std::vector<wire::Cut>{} : wire::plan(m_drawing, s, ids, &notes, starts);
    m_nc = cuts.empty() ? QString() : wire::post(cuts, s, &m_marks);
    QString shown = m_nc;
    shown.remove(QLatin1Char('\r'));
    m_text->setPlainText(shown);
    m_ncPanel->setControl(s.machine == wire::Machine::Sodick ? QStringLiteral("Sodick VZ300L") : QStringLiteral("Mitsubishi FX30"));
    m_preview->setHeight(wire::partThickness(s));
    m_preview->setCuts(cuts, s);
    m_cuts = cuts;
    const wire::Program program = wire::schedule(cuts, s);
    m_tree->fill(m_drawing, ids, s);
    m_orderPanel->fill(m_drawing, cuts, s, program);
    m_timeline->set(m_drawing, cuts, s, program);
    m_preset[0]->setChecked(m_sequence == wire::Sequence::Phases);
    m_preset[1]->setChecked(m_sequence == wire::Sequence::ByContour && program.day == 0);
    m_tabLen->setEnabled(s.tabs);
    m_tabSkims->setEnabled(s.tabs && !s.skims.empty() && s.kind != wire::CutKind::Punch);
    const bool drop = s.machine == wire::Machine::Sodick && s.sodickStyle == 1 && std::any_of(cuts.begin(), cuts.end(), [&](const wire::Cut &c) { return c.of(s).tabs && wire::canTab(c); });
    m_dropOff->setEnabled(drop);
    m_cornerX->setEnabled(m_corner->isChecked());
    m_aic->setEnabled(m_bsa->isChecked());
    if (drop && s.dropOff >= 0) {
        double most = 0;
        for (const wire::Cut &c : cuts)
            if (c.of(s).tabs && wire::canTab(c)) most = std::max(most, c.of(s).offCut + s.offAdjust - s.dropOff);
        if (most > 0.0005) notes << QStringLiteral("Düşürme ofseti kabadan küçük: bağın yerinde tel parçaya %1 mm fazla girer.").arg(most, 0, 'f', 3);
    }
    QString info = QStringLiteral("%1 kesim, uzunluk %2 mm").arg(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return !c.relief; })).arg(wire::cutLength(cuts), 0, 'f', 2);
    // Kesim hızı ne tablodan ne elle verildiyse süre uydurma olur: yazılmaz
    const bool known = std::fabs(s.areaRate - wire::Settings().areaRate) > 0.01;
    if (!cuts.empty()) {
        info += known ? QStringLiteral(", tahmini süre %1").arg(wireui::minutesText(wire::cutMinutes(cuts, s))) : QStringLiteral(". Süre için Koşullar'dan malzeme seç");
    }
    if (program.day > 0 && s.sequence == wire::Sequence::ByContour) {
        const int tabs = int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return wire::canTab(c); }));
        const int day = int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return !wire::canTab(c) && !c.open && !c.cont && c.rough.empty(); }));
        info += QStringLiteral(", %1 bağ").arg(tabs);
        if (known) info += QStringLiteral(" (gece %1, bağlar %2)").arg(wireui::minutesText(program.nightMin), wireui::minutesText(program.dayMin));
        if (day) notes << QStringLiteral("%1 konturda bağ bırakılamıyor (4 eksen, ağızlı kesim ya da çizgi üstü): bağlarla birlikte gündüz kesilir.").arg(day);
    }
    if (s.machine == wire::Machine::Sodick && s.bsa && !m_nc.contains(QLatin1String("QAIC("))) notes << QStringLiteral("BSA açık ama değeri yok, programa yazılmadı: Koşullar'da tablodan satır seç.");
    info += QStringLiteral(". Koordinatlar X0 Y0 noktasına göre.");
    const auto uses = [&](wire::Axes a) { return std::any_of(ids.begin(), ids.end(), [&](int i) { return wire::settingsFor(s, i).axes == a; }); };
    const bool step = uses(wire::Axes::Step), taper = uses(wire::Axes::Taper), dual = uses(wire::Axes::Xyuv);
    // Türü tıklanarak seçilmemiş kontur (eski proje): genel tür, duvar ve giriş ayarları da görünür
    const bool old = std::any_of(ids.begin(), ids.end(), [&](int i) { return !m_roles.count(i) && !m_own.count(i); });
    const bool blind = std::any_of(ids.begin(), ids.end(), [&](int i) { return !m_entries.count(i); });
    const auto formRow = [this](QWidget *w, bool on) {
        if (QWidget *l = m_genRows->labelForField(w)) l->setVisible(on);
        w->setVisible(on);
    };
    formRow(m_kind, old);
    formRow(m_lead, blind);
    formRow(m_angle, blind);
    formRow(m_leadR, m_leadType->currentIndex() == 1);
    for (QWidget *w : std::initializer_list<QWidget *>{m_noCore, m_noCoreDia, m_noCoreStep}) formRow(w, m_noCore->isChecked());
    m_taper->setEnabled(taper || step);
    m_land->setEnabled(step);
    m_landGap->setEnabled(step);
    m_landSide->setEnabled(step);
    m_landTp->setEnabled(step);
    m_landTpText->setText(s.machine == wire::Machine::Sodick ? QStringLiteral("TP (tabladan)") : QStringLiteral("Açı başı (alttan)"));
    {
        wire::Settings p = s;
        const bool own = wire::setStepPlanes(p);
        m_tp->setEnabled(!own);
        m_tn->setEnabled(!own);
        m_planeInfo->setText(!own ? QStringLiteral("TP ve TN tabladan ölçülür.") : QStringLiteral("Ağızlı kesimde programa TP %1, TN %2 yazılır (Genel sekmesindeki kalınlık ve ağızdan).").arg(p.tp, 0, 'g', 6).arg(p.tn, 0, 'g', 6));
    }
    m_uv->setEnabled(dual);
    const auto showRow = [this](QWidget *w, bool on) { m_axLabel[w]->setVisible(on), w->setVisible(on); };
    for (QWidget *w : std::initializer_list<QWidget *>{m_landTp, m_land, m_landGap, m_landSide}) showRow(w, step);
    showRow(m_axes, old);
    showRow(m_taper, old && (step || taper));
    showRow(m_uv, dual);
    {
        const bool sod = s.machine == wire::Machine::Sodick;
        QString t;
        if (taper && !step && !dual)
            t = sod ? QStringLiteral("TP: tabladan ölçünün tutulacağı düzleme, TN: konik bölgenin öbür ucuna (Koşullar sekmesi).")
                    : QStringLiteral("Z1 / Z2 / Z5 kılavuz ve parça yüksekliklerine göre olmalı (Koşullar sekmesi).");
        else if (step) {
            const auto it = std::find_if(ids.begin(), ids.end(), [&](int i) { return wire::settingsFor(s, i).axes == wire::Axes::Step; });
            const double lean = std::fabs(wire::settingsFor(s, *it).taperAngle);
            const double h = wire::partThickness(s), low = std::max(0.0, h - s.landLen) * std::tan(lean * 3.14159265358979 / 180);
            t = QStringLiteral("Parça %1 mm: ağız %2 mm düz, kalan %3 mm konik. Dar uçta tam ölçü, geniş uçta her yanda %4 mm boşluk. Önce boşluk, sonra ağız kesilir. ")
                    .arg(h, 0, 'f', 2).arg(s.landLen, 0, 'f', 2).arg(std::max(0.0, h - s.landLen), 0, 'f', 2).arg(std::max(0.0, low - s.landGap), 0, 'f', 3);
            if (s.landGap > 1e-6 && lean > 1e-6)
                t += QStringLiteral("Ağız payı %1 mm olduğu için düz ağız gerçekte %2 mm olur. ").arg(s.landGap, 0, 'g', 3).arg(std::min(h, s.landLen + s.landGap / std::tan(lean * 3.14159265358979 / 180)), 0, 'f', 2);
            t += sod ? QStringLiteral("Çizim ölçüsü TP %1'te tutulur.").arg(s.tp, 0, 'g', 6)
                     : QStringLiteral("Z1 parça altı, Z2 parça üstü olmalı (Koşullar sekmesi).");
        } else if (dual) {
            const int nUv = int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return c.xyuv(); }));
            t = QStringLiteral("%1 kontur 4 eksen (X Y alt profil, U V üst profil).").arg(nUv);
            double most = 0, same = 0;
            for (const wire::Cut &c : cuts) most = std::max(most, wire::maxTaper(c, wire::partThickness(s)));
            for (const wire::Cut &c : cuts)
                if (c.xyuv()) {
                    const double a = wire::uniformTaper(m_drawing.items[size_t(c.item)], wire::partThickness(s));
                    if (a == 0 || (same != 0 && std::fabs(a - same) > 0.002)) { same = 0; break; }
                    same = a;
                }
            if (nUv) t += QStringLiteral(" Açı modelden hesaplandı, en çok %1°.").arg(most, 0, 'f', 2);
            if (same != 0) t += QStringLiteral(" Açı her yerde %1°: Dişi ya da Erkek'te Açılı seçersen A ile yazılır.").arg(same, 0, 'g', 4);
            if (m_height > 0) t += QStringLiteral(" Parça yüksekliği %1 mm.").arg(m_height, 0, 'f', 3);
            t += sod ? QStringLiteral(" TP parçanın üst yüzü, TN alt yüzüdür (tabladan).")
                     : QStringLiteral(" Z1 / Z2 / Z5 parça altı ve üstüne göre olmalı.");
            t += QStringLiteral(" İlk parçada kuru deneme yapın.");
        }
        m_axInfo->setText(t);
        m_axInfo->setVisible(!t.isEmpty());
    }
    if (const QStringList hits = wire::clampTexts(wire::clampHits(cuts, s, program), cuts, program, wireui::contourNames(m_drawing)); !hits.isEmpty())
        notes << QStringLiteral("ÇARPMA: ") + hits.mid(0, 2).join(QLatin1Char(' ')) + (hits.size() > 2 ? QStringLiteral(" (%1 yer daha)").arg(hits.size() - 2) : QString());
    if (!notes.isEmpty()) info += QStringLiteral("\n") + notes.join(QStringLiteral("\n"));
    m_info->setText(info);
    saveSettings();
    emit rebuilt(int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return !c.cont; })), wire::cutLength(cuts), wire::cutMinutes(cuts, s));
}

void WireDialog::saveNc() {
    if (m_nc.isEmpty()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Kesilecek kapalı kontur seçilmedi."));
        return;
    }
    saveCode(window(), m_nc, m_name->text().trimmed(), {});
}

bool WireDialog::saveCode(QWidget *parent, const QString &code, const QString &name, QStringList trials) {
    if (wire::schedule(m_cuts, settings()).day > 0 || std::any_of(m_cuts.begin(), m_cuts.end(), [s = settings()](const wire::Cut &c) { return c.of(s).tabs && wire::canTab(c); })) trials << QStringLiteral("tel-bag");
    if (m_sequence == wire::Sequence::Phases || std::any_of(m_cuts.begin(), m_cuts.end(), [s = settings()](const wire::Cut &c) { return c.of(s).alternate && wire::skimCount(c, s) > 0; })) trials << QStringLiteral("tel-sira");
    if (std::any_of(m_cuts.begin(), m_cuts.end(), [](const wire::Cut &c) { return c.relief; })) trials << QStringLiteral("tel-agiz");
    if (const QStringList hits = wire::clampTexts(wire::clampHits(m_cuts, settings(), wire::schedule(m_cuts, settings())), m_cuts, wire::schedule(m_cuts, settings()), wireui::contourNames(m_drawing)); !hits.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Çarpma uyarısı"), QStringLiteral("Kafa bağlamaya çarpıyor:\n\n%1").arg(hits.mid(0, 8).join(QLatin1Char('\n'))), QMessageBox::NoButton, parent);
        QAbstractButton *go = box.addButton(QStringLiteral("Yine de kaydet"), QMessageBox::AcceptRole);
        box.addButton(QStringLiteral("Vazgeç"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != go) return false;
    }
    ncsave::Part part;
    part.code = code;
    part.dialect = nc::Dialect::Wire;
    if (ncsave::confirm(parent, {part}, trial::warnings(trial::Program::Wire, code, trials), false) != ncsave::Answer::Save) return false;
    QSettings q;
    const QString dir = q.value(QStringLiteral("wire/dir")).toString();
    const QString ext = m_machine->currentIndex() == 0 ? QStringLiteral("nc") : QStringLiteral("NC");
    const QString path = QFileDialog::getSaveFileName(parent, QStringLiteral("Tel erozyon programını kaydet"),
                                                      QStringLiteral("%1/%2.%3").arg(dir, name, ext),
                                                      QStringLiteral("NC programı (*.nc *.NC);;Tüm dosyalar (*)"));
    if (path.isEmpty()) return false;
    QString err;
    if (!safefile::write(path, code.toLatin1(), &err)) {
        QMessageBox::warning(parent, windowTitle(), err);
        return false;
    }
    q.setValue(QStringLiteral("wire/dir"), QFileInfo(path).absolutePath());
    return true;
}
