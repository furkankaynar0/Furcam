#include "WirePick.h"
#include "Theme.h"
#include "Viewer.h"
#include "WireContour.h"
#include "WireSim.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace wireui {
namespace {
bool isClosed(const Polyline2D &p) { return (p.closed || p.isCircle) && p.pts.size() >= 3; }
bool insidePoly(const std::vector<QPointF> &v, QPointF p) {
    bool in = false;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++)
        if ((v[i].y() > p.y()) != (v[j].y() > p.y()) && p.x() < (v[j].x() - v[i].x()) * (p.y() - v[i].y()) / (v[j].y() - v[i].y()) + v[i].x()) in = !in;
    return in;
}
// İki kapalı kontur üst üste mi (aynı şekil iki kez çizilmiş)
bool same(const Polyline2D &a, const Polyline2D &b) {
    QPointF a0, a1, b0, b1;
    a.bounds(a0, a1);
    b.bounds(b0, b1);
    const auto near = [](QPointF p, QPointF q) { return std::hypot(p.x() - q.x(), p.y() - q.y()) < 0.01; };
    return near(a0, b0) && near(a1, b1) && std::fabs(std::fabs(a.signedArea()) - std::fabs(b.signedArea())) < 0.05;
}
QVector3D rgb(const QColor &c) { return {float(c.redF()), float(c.greenF()), float(c.blueF())}; }
QPointF middle(const std::vector<QPointF> &v) {
    QPointF a(1e18, 1e18), b(-1e18, -1e18);
    for (const QPointF &p : v) a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())}, b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
    return (a + b) / 2;
}
}  // namespace

AutoFeatures findFeatures(const Drawing2D &d, double startMax) {
    AutoFeatures f;
    const size_t n = d.items.size();
    std::vector<int> depth(n, -1), kids(n, 0);
    std::vector<bool> twin(n, false);
    for (size_t i = 0; i < n; ++i) {
        if (!isClosed(d.items[i])) continue;
        for (size_t j = 0; j < i && !twin[i]; ++j) twin[i] = depth[j] >= 0 && !twin[j] && same(d.items[i], d.items[j]);
        depth[i] = 0;
    }
    for (size_t i = 0; i < n; ++i) {
        if (depth[i] < 0 || twin[i]) continue;
        for (size_t j = 0; j < n; ++j) {
            if (j == i || depth[j] < 0 || twin[j]) continue;
            if (std::fabs(d.items[j].signedArea()) > std::fabs(d.items[i].signedArea()) && insidePoly(d.items[j].pts, d.items[i].pts.front())) ++depth[i], ++kids[j];
        }
    }
    // İç içe: tek sıra matris (boşluk), çift sıra parça. Boşluğun içindeki küçük daire tel deliğidir
    std::vector<int> cavities;
    for (size_t i = 0; i < n; ++i)
        if (depth[i] >= 0 && !twin[i] && depth[i] % 2 == 1) cavities.push_back(int(i));
    f.starts = findStartHoles(d, cavities, &f.dia);
    std::vector<int> outer;
    for (size_t i = 0; i < n; ++i)
        if (depth[i] == 0 && !twin[i]) outer.push_back(int(i));
    const DrawnStarts drawn = drawnStarts(d, outer, [](int) { return wire::CutKind::Die; }, startMax);
    if (drawn.dia > 0) f.dia = drawn.dia;
    f.starts.insert(drawn.starts.begin(), drawn.starts.end());
    const auto isStart = [&](const Polyline2D &p) {
        return p.isCircle && std::any_of(f.starts.begin(), f.starts.end(), [&](const auto &q) { return std::hypot(q.second.x() - p.center.x(), q.second.y() - p.center.y()) < 1e-3; });
    };
    for (size_t i = 0; i < n; ++i) {
        if (depth[i] < 0 || twin[i]) continue;
        const Polyline2D &p = d.items[i];
        if (drawn.circles.count(int(i))) continue;
        if (depth[i] % 2 == 1 || drawn.starts.count(int(i))) f.die.push_back(int(i));
        else if (depth[i] > 0) { if (!isStart(p)) f.punch.push_back(int(i)); }
        else if (kids[i]) f.border.push_back(int(i));
        else if (p.isCircle) f.die.push_back(int(i));  // plakası çizilmemiş delik
        else f.punch.push_back(int(i));
    }
    return f;
}

QString AutoFeatures::text() const {
    QStringList t;
    if (!die.empty()) t << QStringLiteral("%1 matris / delik").arg(die.size());
    if (!punch.empty()) t << QStringLiteral("%1 dış kontur").arg(punch.size());
    if (!starts.empty()) t << QStringLiteral("%1 başlangıç deliği").arg(starts.size());
    QString s = t.isEmpty() ? QStringLiteral("Kapalı kontur bulunamadı") : QStringLiteral("Bulundu: ") + t.join(QStringLiteral(", "));
    if (!border.empty()) s += QStringLiteral(". Plaka sınırı kesilmez");
    return s + QStringLiteral(".");
}

int contourAt(const Drawing2D &d, const std::vector<int> &among, QPointF w, double near) {
    int best = -1;
    double bd = 1e18;
    for (int i : among) {
        const std::vector<QPointF> &v = d.items[size_t(i)].pts;
        if (v.size() < 2) continue;
        const bool closed = isClosed(d.items[size_t(i)]);
        double dist = 1e18;
        for (size_t k = closed ? 0 : 1, j = closed ? v.size() - 1 : 0; k < v.size(); j = k++) {
            const QPointF ab = v[k] - v[j];
            const double l2 = QPointF::dotProduct(ab, ab), t = l2 > 0 ? std::clamp(QPointF::dotProduct(w - v[j], ab) / l2, 0.0, 1.0) : 0;
            const QPointF q = v[j] + ab * t - w;
            dist = std::min(dist, std::hypot(q.x(), q.y()));
        }
        // kenarına yakın olan önce, sonra içine tıklanan en küçük kontur
        const double score = dist < near ? dist - 1e9 : closed && insidePoly(v, w) ? std::fabs(d.items[size_t(i)].signedArea()) : 1e18;
        if (score < bd) bd = score, best = i;
    }
    return best;
}

// ============================================================================
// 3B seçim
// ============================================================================
PickDialog::PickDialog(const Drawing2D &d, const std::vector<int> &selected, double height, QWidget *parent)
    : QDialog(parent), m_d(d), m_sel(selected.begin(), selected.end()), m_h(height) {
    setWindowTitle(QStringLiteral("3B Parçada Kontur Seç"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    resize(1100, 760);
    for (int i = 0; i < int(d.items.size()); ++i)
        if (isClosed(d.items[size_t(i)])) m_all.push_back(i);
    auto *v = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    m_info = new QLabel;
    top->addWidget(m_info, 1);
    auto *find = new QPushButton(QStringLiteral("Otomatik bul")), *none = new QPushButton(QStringLiteral("Seçimi temizle"));
    for (QPushButton *b : {find, none}) b->setAutoDefault(false), top->addWidget(b);
    v->addLayout(top);
    m_view = new Viewer;
    m_view->setSnapEnabled(false);
    m_view->setStockVisible(false);
    m_view->setMinimumSize(480, 320);
    m_view->setBackground(currentTheme().view1, currentTheme().view2);
    m_view->setRayPick(true);
    v->addWidget(m_view, 1);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    connect(find, &QPushButton::clicked, this, [this] { autoFind(); });
    connect(none, &QPushButton::clicked, this, [this] { m_sel.clear(), refresh(); });
    connect(m_view, &Viewer::rayPicked, this, [this](QVector3D o, QVector3D dir, double px, bool) {
        if (std::fabs(dir.z()) < 1e-6f) return;
        const QVector3D p = o + dir * ((float(m_h) - o.z()) / dir.z());  // üst yüz
        m_near = 9 * px;
        clickAt(p.toPointF());
    });
    m_cavity = findFeatures(d).die;
    const wire::PartShapes s = wire::partShapes(d, height);
    m_view->setMesh(s.plate);
    std::vector<Mesh> parts;
    for (int i : m_all) {
        Mesh m = s.items[size_t(i)];
        m.colors.assign(m.triangles.size(), rgb(contourColor(d.items[size_t(i)], {})));
        parts.push_back(std::move(m));
    }
    m_view->setParts(std::move(parts));
    refresh();
    m_view->setView(Viewer::View::Iso);
    m_view->fitAll();
}

void PickDialog::toggle(int item) {
    if (!m_sel.erase(item)) m_sel.insert(item);
    refresh();
}

void PickDialog::autoFind() {
    const AutoFeatures f = findFeatures(m_d);
    m_sel.clear();
    m_sel.insert(f.die.begin(), f.die.end());
    m_sel.insert(f.punch.begin(), f.punch.end());
    m_found = true;
    refresh();
    m_info->setText(f.text());
}

void PickDialog::refresh() {
    std::vector<Viewer::Segment> seg;
    const QVector3D off = rgb(currentTheme().ribbon.dim);
    for (size_t k = 0; k < m_all.size(); ++k) {
        const Polyline2D &p = m_d.items[size_t(m_all[k])];
        const bool on = m_sel.count(m_all[k]) > 0;
        // Büyük konturun içi doluysa içindekiler görünmez: yalnız içi boş olanlar dolu çizilir
        const bool holds = std::find(m_cavity.begin(), m_cavity.end(), m_all[k]) == m_cavity.end() && std::any_of(m_all.begin(), m_all.end(), [&](int j) { return j != m_all[k] && insidePoly(p.pts, m_d.items[size_t(j)].pts.front()) && std::fabs(p.signedArea()) > std::fabs(m_d.items[size_t(j)].signedArea()); });
        m_view->setPartVisible(int(k), on && !holds);
        const QVector3D c = on ? rgb(QColor(0xE0, 0x65, 0x1B)) : off;
        for (const auto &[ring, z] : {std::pair{&p.pts, -0.03}, {p.upper.empty() ? &p.pts : &p.upper, m_h + 0.03}})
            for (size_t i = 0; i < ring->size(); ++i) {
                const QPointF a = (*ring)[i], b = (*ring)[(i + 1) % ring->size()];
                seg.push_back({QVector3D(float(a.x()), float(a.y()), float(z)), QVector3D(float(b.x()), float(b.y()), float(z)), c});
            }
    }
    m_view->setOverlay(std::move(seg));
    m_info->setText(QStringLiteral("%1 / %2 kontur seçili. Kontura tıklayınca kesilecekler arasına girer ya da çıkar.").arg(m_sel.size()).arg(m_all.size()));
}

// ============================================================================
// Sıfır noktası
// ============================================================================
class ZeroDialog::Preview : public QWidget {
public:
    struct Snap { QPointF at; QString what; };
    explicit Preview(const Drawing2D &d) : m_d(d) {
        setMinimumSize(420, 360);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        for (const Polyline2D &p : d.items) {
            if (p.isCircle) {
                m_snaps.push_back({p.center, QStringLiteral("daire merkezi")});
                continue;
            }
            std::vector<QPointF> v = p.pts;
            if (v.size() < 2) continue;
            const bool ring = isClosed(p);
            if (ring && std::hypot(v.back().x() - v.front().x(), v.back().y() - v.front().y()) < 1e-6) v.pop_back();
            const size_t n = v.size();
            for (size_t i = 0; i < n; ++i) {
                if (!ring && (i == 0 || i + 1 == n)) {
                    m_snaps.push_back({v[i], QStringLiteral("çizgi ucu")});
                } else {
                    const QPointF a = v[i] - v[(i + n - 1) % n], b = v[(i + 1) % n] - v[i];
                    if (std::fabs(std::atan2(a.x() * b.y() - a.y() * b.x(), QPointF::dotProduct(a, b))) > 0.44) m_snaps.push_back({v[i], QStringLiteral("köşe")});  // 25 derece: yay bölüntüsü köşe değildir
                }
                if (i + 1 == n && !ring) break;
                const QPointF q = v[(i + 1) % n];
                if (std::hypot(q.x() - v[i].x(), q.y() - v[i].y()) >= 4) m_snaps.push_back({(v[i] + q) / 2, QStringLiteral("kenar ortası")});
            }
            if (ring) m_snaps.push_back({middle(p.pts), QStringLiteral("kontur ortası")});
        }
    }
    QPointF zero;
    std::function<void(const Snap &)> onPick;

    const Snap *near(QPointF w, double tol) const {
        const Snap *best = nullptr;
        for (const Snap &s : m_snaps) {
            const double r = std::hypot(s.at.x() - w.x(), s.at.y() - w.y());
            if (r < tol) best = &s, tol = r;
        }
        if (best) return best;
        // Dairenin içine tıklanınca merkezi (en küçük daire)
        double dia = 1e18;
        for (const Polyline2D &p : m_d.items)
            if (p.isCircle && p.diameter < dia && std::hypot(p.center.x() - w.x(), p.center.y() - w.y()) <= p.diameter / 2) {
                for (const Snap &s : m_snaps)
                    if (s.at == p.center) best = &s, dia = p.diameter;
            }
        return best;
    }

protected:
    QPointF world(QPointF p) const { return {(p.x() - m_ox) / m_k, (m_oy - p.y()) / m_k}; }
    void mouseMoveEvent(QMouseEvent *e) override {
        m_hover = near(world(e->position()), 12 / m_k);
        update();
    }
    void leaveEvent(QEvent *) override { m_hover = nullptr, update(); }
    void mousePressEvent(QMouseEvent *e) override {
        if (const Snap *s = near(world(e->position()), 12 / m_k); s && onPick) onPick(*s);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        g.fillRect(rect(), currentTheme().view1);
        QPointF a, b;
        if (!m_d.bounds(a, b)) return;
        a = {std::min(a.x(), zero.x()), std::min(a.y(), zero.y())};
        b = {std::max(b.x(), zero.x()), std::max(b.y(), zero.y())};
        m_k = std::min((width() - 90) / std::max(1e-6, b.x() - a.x()), (height() - 90) / std::max(1e-6, b.y() - a.y()));
        m_ox = width() / 2.0 - (a.x() + b.x()) / 2 * m_k;
        m_oy = height() / 2.0 + (a.y() + b.y()) / 2 * m_k;
        const auto T = [&](QPointF p) { return QPointF(m_ox + p.x() * m_k, m_oy - p.y() * m_k); };
        const RibbonColors &c = currentTheme().ribbon;
        g.setPen(QPen(QColor(0x1F, 0x74, 0xDD), 1.8));
        for (const Polyline2D &p : m_d.items) {
            if (p.pts.size() < 2) continue;
            QPainterPath path(T(p.pts.front()));
            for (size_t i = 1; i < p.pts.size(); ++i) path.lineTo(T(p.pts[i]));
            if (isClosed(p)) path.closeSubpath();
            g.drawPath(path);
        }
        // Seçilebilecek yerler; çok sıksa yalnız imleçteki gösterilir
        if (m_snaps.size() < 400) {
            g.setPen(Qt::NoPen);
            g.setBrush(c.dim);
            for (const Snap &s : m_snaps) g.drawEllipse(T(s.at), 2, 2);
        }
        const auto text = [&](QPointF at, const QString &t, const QColor &col) {
            const QRectF r = QFontMetricsF(font()).boundingRect(t).adjusted(-5, -3, 5, 3);
            QRectF box(at, r.size());
            box.moveLeft(std::clamp(box.left(), 2.0, std::max(2.0, width() - box.width() - 2)));
            box.moveTop(std::clamp(box.top(), 2.0, std::max(2.0, height() - box.height() - 2)));
            g.setPen(QPen(col, 1));
            g.setBrush(c.field);
            g.drawRoundedRect(box, 5, 5);
            g.drawText(box, Qt::AlignCenter, t);
        };
        const QPointF z = T(zero);
        const QColor green(0x1F, 0x8A, 0x4C);
        g.setPen(QPen(green, 2.6));
        g.setBrush(Qt::NoBrush);
        g.drawLine(z, z + QPointF(42, 0));
        g.drawLine(z, z - QPointF(0, 42));
        g.drawLine(z + QPointF(42, 0), z + QPointF(35, -5));
        g.drawLine(z + QPointF(42, 0), z + QPointF(35, 5));
        g.drawLine(z - QPointF(0, 42), z + QPointF(-5, -35));
        g.drawLine(z - QPointF(0, 42), z + QPointF(5, -35));
        g.drawEllipse(z, 6, 6);
        text(z + QPointF(8, 10), QStringLiteral("X0 Y0"), green);
        if (m_hover) {
            const QColor hot(0xE0, 0x65, 0x1B);
            g.setPen(QPen(hot, 2.4));
            g.setBrush(Qt::NoBrush);
            g.drawEllipse(T(m_hover->at), 8, 8);
            text(T(m_hover->at) + QPointF(12, -32), m_hover->what, hot);
        }
    }

private:
    const Drawing2D &m_d;
    std::vector<Snap> m_snaps;
    const Snap *m_hover = nullptr;
    double m_k = 1, m_ox = 0, m_oy = 0;
};

ZeroDialog::ZeroDialog(const Drawing2D &d, const std::vector<int> &selected, QPointF own, QWidget *parent) : QDialog(parent), m_d(d) {
    setWindowTitle(QStringLiteral("Sıfır Noktası (X0 Y0)"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    resize(980, 640);
    auto *v = new QVBoxLayout(this);
    auto *l = new QLabel(QStringLiteral("Tezgahta sıfırladığın yeri seç: çizimde köşeye, delik merkezine ya da kenar ortasına tıkla."));
    l->setWordWrap(true);
    v->addWidget(l);
    auto *h = new QHBoxLayout;
    m_preview = new Preview(d);
    h->addWidget(m_preview, 1);
    auto *side = new QVBoxLayout;
    auto *bg = new QGroupBox(QStringLiteral("Dokuz nokta"));
    auto *bv = new QVBoxLayout(bg);
    m_ref = new QComboBox;
    m_ref->addItem(QStringLiteral("Bütün çizim"), -1);
    const std::vector<QString> names = contourNames(d);
    for (size_t i = 0; i < d.items.size(); ++i)
        if (isClosed(d.items[i])) m_ref->addItem(QStringLiteral("%1 · %2").arg(names[i], contourSize(d.items[i])), int(i));
    if (selected.size() == 1) m_ref->setCurrentIndex(std::max(0, m_ref->findData(selected[0])));
    bv->addWidget(m_ref);
    auto *grid = new QGridLayout;
    const char *tips[9] = {"Sol üst köşe", "Üst kenar ortası", "Sağ üst köşe", "Sol kenar ortası", "Orta", "Sağ kenar ortası", "Sol alt köşe", "Alt kenar ortası", "Sağ alt köşe"};
    const char *marks[9] = {"↖", "↑", "↗", "←", "●", "→", "↙", "↓", "↘"};
    for (int i = 0; i < 9; ++i) {
        auto *b = new QPushButton(QString::fromUtf8(marks[i]));
        b->setAutoDefault(false);
        b->setToolTip(QString::fromUtf8(tips[i]));
        b->setAccessibleName(b->toolTip());
        grid->addWidget(b, i / 3, i % 3);
        connect(b, &QPushButton::clicked, this, [this, i] { setCorner(i % 3, i / 3); });
    }
    bv->addLayout(grid);
    side->addWidget(bg);
    auto *xg = new QGroupBox(QStringLiteral("Elle"));
    auto *xf = new QFormLayout(xg);
    for (QDoubleSpinBox **b : {&m_x, &m_y}) {
        *b = new QDoubleSpinBox;
        (*b)->setRange(-100000, 100000);
        (*b)->setDecimals(4);
        (*b)->setSuffix(QStringLiteral(" mm"));
        (*b)->setKeyboardTracking(false);
        (*b)->setToolTip(QStringLiteral("Yeni sıfırın yeri, şimdiki koordinatla"));
        connect(*b, &QDoubleSpinBox::valueChanged, this, [this] { setZero({m_x->value(), m_y->value()}); });
    }
    xf->addRow(QStringLiteral("X"), m_x);
    xf->addRow(QStringLiteral("Y"), m_y);
    side->addWidget(xg);
    auto *back = new QPushButton(QStringLiteral("Çizimin kendi sıfırı"));
    back->setAutoDefault(false);
    connect(back, &QPushButton::clicked, this, [this, own] { setZero(own); });
    side->addWidget(back);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    side->addWidget(m_info);
    side->addStretch();
    h->addLayout(side);
    v->addLayout(h, 1);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    m_preview->onPick = [this](const Preview::Snap &s) { setZero(s.at); };
    setZero({0, 0});
}

QPointF ZeroDialog::zero() const { return m_preview->zero; }

void ZeroDialog::setZero(QPointF p) {
    m_preview->zero = p;
    const QSignalBlocker a(m_x), b(m_y);
    m_x->setValue(p.x());
    m_y->setValue(p.y());
    m_info->setText(std::hypot(p.x(), p.y()) < 1e-9 ? QStringLiteral("Sıfır şimdiki yerinde.") : QStringLiteral("Sıfır X%1 Y%2 kayar. Bütün koordinatlar yeni yere göre yazılır.").arg(p.x(), 0, 'f', 3).arg(p.y(), 0, 'f', 3));
    m_preview->update();
}

void ZeroDialog::setCorner(int column, int row) {
    QPointF a, b;
    const int i = m_ref->currentData().toInt();
    if (i >= 0) m_d.items[size_t(i)].bounds(a, b);
    else m_d.bounds(a, b);
    setZero({a.x() + (b.x() - a.x()) * column / 2, b.y() - (b.y() - a.y()) * row / 2});
}

bool ZeroDialog::clickAt(QPointF w, double tol) {
    const Preview::Snap *s = m_preview->near(w, tol);
    if (s) setZero(s->at);
    return s;
}

// ============================================================================
// Üst profil
// ============================================================================
class UpperDialog::Preview : public QWidget {
public:
    std::vector<QPointF> low, up;                      // çizilen şekiller
    std::vector<std::pair<QPointF, QPointF>> pairs;    // telin alt ve üst yeri
    Preview() { setMinimumSize(420, 320); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        g.fillRect(rect(), currentTheme().view1);
        QPointF a(1e18, 1e18), b(-1e18, -1e18);
        for (const auto *v : {&low, &up})
            for (const QPointF &p : *v) a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())}, b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
        if (a.x() > b.x()) return;
        const double k = std::min((width() - 50) / std::max(1e-6, b.x() - a.x()), (height() - 50) / std::max(1e-6, b.y() - a.y()));
        const QPointF mid = (a + b) / 2;
        const auto T = [&](QPointF p) { return QPointF(width() / 2.0 + (p.x() - mid.x()) * k, height() / 2.0 - (p.y() - mid.y()) * k); };
        g.setPen(QPen(currentTheme().ribbon.dim, 1));
        const size_t step = std::max<size_t>(1, pairs.size() / 60);
        for (size_t i = 0; i < pairs.size(); i += step) g.drawLine(T(pairs[i].first), T(pairs[i].second));
        const auto ring = [&](const std::vector<QPointF> &v, const QColor &c) {
            if (v.size() < 2) return;
            QPainterPath p(T(v.front()));
            for (size_t i = 1; i < v.size(); ++i) p.lineTo(T(v[i]));
            p.closeSubpath();
            g.setPen(QPen(c, 2.6));
            g.drawPath(p);
        };
        ring(low, QColor(0x1F, 0x74, 0xDD));
        ring(up, QColor(0xE0, 0x65, 0x1B));
        if (!pairs.empty()) {
            g.setPen(QPen(currentTheme().ribbon.text, 3));
            g.drawLine(T(pairs.front().first), T(pairs.front().second));
            g.setBrush(currentTheme().ribbon.text);
            g.drawEllipse(T(pairs.front().first), 4, 4);
        }
    }
};

UpperDialog::UpperDialog(const Drawing2D &d, int item, const wire::Settings &s, QWidget *parent) : QDialog(parent), m_low(d.items[size_t(item)]), m_s(wire::settingsFor(s, item)) {
    setWindowTitle(QStringLiteral("%1  ·  Üst Profil").arg(contourNames(d)[size_t(item)]));
    resize(760, 640);
    auto *v = new QVBoxLayout(this);
    auto *l = new QLabel(QStringLiteral("Tel altta mavi, üstte turuncu şekli aynı anda keser. İnce çizgiler telin birlikte durduğu yerlerdir, kalın çizgi girişidir."));
    l->setWordWrap(true);
    v->addWidget(l);
    m_preview = new Preview;
    v->addWidget(m_preview, 1);
    auto *f = new QFormLayout;
    auto *row = new QHBoxLayout;
    m_shape = new QComboBox;
    m_shape->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_shape->setMinimumContentsLength(24);
    row->addWidget(m_shape, 1);
    auto *file = new QPushButton(QStringLiteral("Başka DXF'ten…"));
    file->setAutoDefault(false);
    row->addWidget(file);
    f->addRow(QStringLiteral("Üst şekil"), row);
    m_place = new QComboBox;
    m_place->addItems({QStringLiteral("Çizimde durduğu yerde"), QStringLiteral("Alt şeklin ortasına taşı")});
    f->addRow(QStringLiteral("Yeri"), m_place);
    m_shift = new QSpinBox;
    m_shift->setRange(-50, 50);
    m_shift->setToolTip(QStringLiteral("Üst şeklin başlangıcı kaç kenar ileriden alınsın. Çizgiler çapraz duruyorsa değiştir."));
    m_shift->setValue(m_low.upperShift);
    f->addRow(QStringLiteral("Eşleşmeyi kaydır"), m_shift);
    v->addLayout(f);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    v->addWidget(m_info);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    m_shape->addItem(QStringLiteral("Yok (dik duvar)"));
    m_shapes.emplace_back();
    if (!m_low.upper.empty()) {
        Polyline2D p;
        p.closed = true;
        p.pts = m_low.upper;
        m_shapes.push_back(p);
        m_shape->addItem(QStringLiteral("Şimdiki üst profil"));
    }
    const std::vector<QString> names = contourNames(d);
    for (size_t i = 0; i < d.items.size(); ++i) {
        if (int(i) == item || !isClosed(d.items[i])) continue;
        m_shapes.push_back(d.items[i]);
        m_shape->addItem(QStringLiteral("%1 · %2").arg(names[i], contourSize(d.items[i])));
    }
    if (!m_low.upper.empty()) m_shape->setCurrentIndex(1);
    connect(m_shape, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_place, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_shift, &QSpinBox::valueChanged, this, [this] { refresh(); });
    connect(file, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Üst şeklin çizimi"), QSettings().value(QStringLiteral("tel/dir")).toString(), QStringLiteral("DXF çizimi (*.dxf *.DXF)"));
        if (path.isEmpty()) return;
        Drawing2D up;
        QString err;
        if (!up.loadDxf(path, &err)) {
            QMessageBox::warning(this, windowTitle(), err);
            return;
        }
        const int first = m_shape->count();
        addShapes(up, QFileInfo(path).fileName());
        if (m_shape->count() == first) QMessageBox::information(this, windowTitle(), QStringLiteral("Bu çizimde kapalı kontur yok."));
        else m_shape->setCurrentIndex(first);
    });
    refresh();
}

void UpperDialog::addShapes(const Drawing2D &d, const QString &from) {
    for (const Polyline2D &p : d.items) {
        if (!isClosed(p)) continue;
        m_shapes.push_back(p);
        m_shape->addItem(QStringLiteral("%1 · %2").arg(from, contourSize(p)));
    }
}
void UpperDialog::choose(int row) { m_shape->setCurrentIndex(row); }
void UpperDialog::setCentred(bool on) { m_place->setCurrentIndex(on ? 1 : 0); }

std::vector<QPointF> UpperDialog::upper() const {
    std::vector<QPointF> v = m_shapes[size_t(std::max(0, m_shape->currentIndex()))].pts;
    if (m_place->currentIndex() == 1 && !v.empty()) {
        const QPointF by = middle(m_low.pts) - middle(v);
        for (QPointF &p : v) p += by;
    }
    // Açık bırakılan son kenar da yolun parçasıdır
    if (!v.empty() && std::hypot(v.back().x() - v.front().x(), v.back().y() - v.front().y()) > 1e-6) v.push_back(v.front());
    return v;
}
int UpperDialog::shift() const { return m_shift->value(); }

void UpperDialog::refresh() {
    m_preview->low = m_low.pts;
    m_preview->up = upper();
    m_preview->pairs.clear();
    QString text = QStringLiteral("Üst şekil seçilmedi: kontur dik kesilir.");
    if (!m_preview->up.empty()) {
        Drawing2D d;
        d.items = {m_low};
        d.items[0].paired = m_low.paired && m_preview->up == m_low.upper;
        d.items[0].upper = m_preview->up;
        d.items[0].upperShift = shift();
        wire::Settings s = m_s;
        s.own.clear();
        s.axes = wire::Axes::Xyuv;
        if (s.kind == wire::CutKind::OnLine) s.kind = wire::CutKind::Die;
        const std::vector<wire::Cut> cuts = wire::plan(d, s, {0});
        double most = 0;
        if (!cuts.empty() && cuts[0].xyuv())
            for (size_t i = 0; i < cuts[0].lower.size(); ++i) {
                m_preview->pairs.emplace_back(cuts[0].lower[i], cuts[0].upper[i]);
                const QPointF q = cuts[0].upper[i] - cuts[0].lower[i];
                most = std::max(most, std::hypot(q.x(), q.y()));
            }
        const double h = wire::partThickness(s);
        text = m_preview->pairs.empty() ? QStringLiteral("Bu iki şekil eşlenemedi.")
                                        : QStringLiteral("Tel en çok %1° yatar (parça kalınlığı %2 mm). Tezgahının açı sınırını geçmesin.").arg(std::atan2(most, h) * 180 / 3.14159265358979, 0, 'f', 1).arg(h, 0, 'f', 1);
    }
    m_info->setText(text);
    m_preview->update();
}

// ============================================================================
// Tek çizimde üst ve alt şekilden 4 eksen
// ============================================================================
class PairDialog::View : public QWidget {
public:
    const Drawing2D *d = nullptr;
    int upItem = -1, lowItem = -1, hover = -1;
    std::vector<QPointF> up;                           // yerine konmuş üst şekil
    std::vector<std::pair<QPointF, QPointF>> pairs;
    std::function<void(int)> onClick;
    View() {
        setMinimumSize(480, 320);
        setMouseTracking(true);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        g.fillRect(rect(), currentTheme().view1);
        if (!d) return;
        fit();
        const RibbonColors &c = currentTheme().ribbon;
        const auto ring = [&](const std::vector<QPointF> &v, bool closed, const QPen &pen) {
            if (v.size() < 2) return;
            QPainterPath p(T(v.front()));
            for (size_t i = 1; i < v.size(); ++i) p.lineTo(T(v[i]));
            if (closed) p.closeSubpath();
            g.setPen(pen);
            g.drawPath(p);
        };
        for (int i = 0; i < int(d->items.size()); ++i)
            ring(d->items[size_t(i)].pts, isClosed(d->items[size_t(i)]), i == hover ? QPen(c.accentBright, 3) : QPen(c.dim, 1.2));
        g.setPen(QPen(c.dim, 1));
        const size_t step = std::max<size_t>(1, pairs.size() / 60);
        for (size_t i = 0; i < pairs.size(); i += step) g.drawLine(T(pairs[i].first), T(pairs[i].second));
        if (lowItem >= 0) ring(d->items[size_t(lowItem)].pts, true, QPen(QColor(0x1F, 0x74, 0xDD), 2.8));
        if (upItem >= 0) ring(d->items[size_t(upItem)].pts, true, QPen(QColor(0xE0, 0x65, 0x1B), 1.4, Qt::DashLine));
        ring(up, true, QPen(QColor(0xE0, 0x65, 0x1B), 2.8));
        if (!pairs.empty()) {
            g.setPen(QPen(c.text, 3));
            g.drawLine(T(pairs.front().first), T(pairs.front().second));
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        const int i = at(e->position());
        if (i != hover) hover = i, update();
        setCursor(i >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }
    void leaveEvent(QEvent *) override { hover = -1, update(); }
    void mousePressEvent(QMouseEvent *e) override {
        if (const int i = at(e->position()); e->button() == Qt::LeftButton && i >= 0 && onClick) onClick(i);
    }

private:
    void fit() {
        QPointF a(1e18, 1e18), b(-1e18, -1e18);
        for (const Polyline2D &q : d->items)
            for (const QPointF &p : q.pts) a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())}, b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
        if (a.x() > b.x()) a = b = {};
        k = std::min((width() - 50) / std::max(1e-6, b.x() - a.x()), (height() - 50) / std::max(1e-6, b.y() - a.y()));
        mid = (a + b) / 2;
    }
    QPointF T(QPointF p) const { return {width() / 2.0 + (p.x() - mid.x()) * k, height() / 2.0 - (p.y() - mid.y()) * k}; }
    // Çizgiye en yakın kapalı kontur (12 piksel içinde)
    int at(QPointF s) {
        if (!d) return -1;
        fit();
        int best = -1;
        double near = 12;
        for (int i = 0; i < int(d->items.size()); ++i) {
            const std::vector<QPointF> &v = d->items[size_t(i)].pts;
            if (!isClosed(d->items[size_t(i)])) continue;
            for (size_t j = 0; j < v.size(); ++j) {
                const QPointF a = T(v[j]), ab = T(v[(j + 1) % v.size()]) - a;
                const double l = QPointF::dotProduct(ab, ab), t = l > 0 ? std::clamp(QPointF::dotProduct(s - a, ab) / l, 0.0, 1.0) : 0;
                const QPointF q = a + ab * t - s;
                if (const double r = std::hypot(q.x(), q.y()); r < near) near = r, best = i;
            }
        }
        return best;
    }
    double k = 1;
    QPointF mid;
};

PairDialog::PairDialog(const Drawing2D &open, const wire::Settings &s, QWidget *parent) : QDialog(parent), m_d(open), m_s(s) {
    setWindowTitle(QStringLiteral("Üst ve Alt Şekilden 4 Eksen"));
    resize(860, 760);
    auto *v = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    auto *l = new QLabel(QStringLiteral("Çizimde önce <b>üstteki</b> şekle, sonra <b>alttaki</b> şekle tıkla ve kalınlığı yaz. X Y U V yolu kendiliğinden hesaplanır."));
    l->setWordWrap(true);
    top->addWidget(l, 1);
    auto *file = new QPushButton(QStringLiteral("DXF aç…"));
    file->setAutoDefault(false);
    top->addWidget(file);
    v->addLayout(top);
    m_view = new View;
    m_view->onClick = [this](int i) { clickItem(i); };
    v->addWidget(m_view, 1);
    auto *f = new QFormLayout;
    const auto box = [] {
        auto *b = new QComboBox;
        b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        b->setMinimumContentsLength(24);
        return b;
    };
    m_upBox = box();
    m_lowBox = box();
    auto *ur = new QHBoxLayout, *lr = new QHBoxLayout;
    ur->addWidget(m_upBox, 1);
    auto *other = new QPushButton(QStringLiteral("Başka DXF'ten…"));
    other->setToolTip(QStringLiteral("Üst şekil ayrı bir dosyadaysa. Aynı çizimdeyse gerekmez."));
    ur->addWidget(other);
    lr->addWidget(m_lowBox, 1);
    auto *turn = new QPushButton(QStringLiteral("Üst ile altı değiştir"));
    lr->addWidget(turn);
    for (QPushButton *b : {other, turn}) b->setAutoDefault(false);
    f->addRow(QStringLiteral("1. Üst (turuncu)"), ur);
    f->addRow(QStringLiteral("2. Alt (mavi)"), lr);
    m_height = new QDoubleSpinBox;
    m_height->setRange(0.5, 1000);
    m_height->setDecimals(2);
    m_height->setSuffix(QStringLiteral(" mm"));
    m_height->setValue(wire::partThickness(s));
    f->addRow(QStringLiteral("3. Parça kalınlığı"), m_height);
    m_kind = new QComboBox;
    m_kind->addItems({QStringLiteral("Dişi: içi düşer, plaka kalır"), QStringLiteral("Erkek: kesilen parça alınır")});
    m_kind->setCurrentIndex(s.kind == wire::CutKind::Punch ? 1 : 0);
    f->addRow(QStringLiteral("Kesilen"), m_kind);
    m_place = new QComboBox;
    m_place->addItems({QStringLiteral("Çizimde durduğu yerde"), QStringLiteral("Alt şeklin ortasına taşı")});
    f->addRow(QStringLiteral("Üst şeklin yeri"), m_place);
    m_shift = new QSpinBox;
    m_shift->setRange(-50, 50);
    m_shift->setToolTip(QStringLiteral("Üst şeklin başlangıcı kaç kenar ileriden alınsın. Çizgiler çapraz duruyorsa değiştir."));
    f->addRow(QStringLiteral("Eşleşmeyi kaydır"), m_shift);
    v->addLayout(f);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    v->addWidget(m_info);
    auto *bb = new QDialogButtonBox;
    m_ok = bb->addButton(QStringLiteral("4 eksen yolunu çıkar"), QDialogButtonBox::AcceptRole);
    bb->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    fill();
    connect(file, &QPushButton::clicked, this, [this] {
        Drawing2D d;
        QString p;
        if (load(QStringLiteral("Üst ve alt şeklin çizimi"), d, p)) openFile(d, p);
    });
    connect(other, &QPushButton::clicked, this, [this] {
        Drawing2D d;
        QString p;
        if (load(QStringLiteral("Üst şeklin çizimi"), d, p)) addUpper(d, p);
    });
    connect(turn, &QPushButton::clicked, this, [this] { swapSides(); });
    connect(m_upBox, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (m_filling) return;
        m_useOther = i > int(m_items.size());
        m_up = i >= 1 && !m_useOther ? m_items[size_t(i) - 1] : -1;
        place();
    });
    connect(m_lowBox, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (m_filling) return;
        m_low = i >= 1 ? m_items[size_t(i) - 1] : -1;
        place();
    });
    connect(m_height, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
    for (QComboBox *b : {m_place, m_kind}) connect(b, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_shift, &QSpinBox::valueChanged, this, [this] { refresh(); });
    refresh();
}

bool PairDialog::load(const QString &title, Drawing2D &d, QString &path) {
    QSettings st;
    path = QFileDialog::getOpenFileName(this, title, st.value(QStringLiteral("tel/dir")).toString(), QStringLiteral("DXF çizimi (*.dxf *.DXF)"));
    if (path.isEmpty()) return false;
    st.setValue(QStringLiteral("tel/dir"), QFileInfo(path).absolutePath());
    QString err;
    if (!d.loadDxf(path, &err)) {
        QMessageBox::warning(this, windowTitle(), err);
        return false;
    }
    d.name = QFileInfo(path).fileName();
    if (std::any_of(d.items.begin(), d.items.end(), isClosed)) return true;
    QMessageBox::information(this, windowTitle(), QStringLiteral("Bu çizimde kapalı kontur yok."));
    return false;
}

// Listeler çizimden yeniden kurulur, seçim korunur
void PairDialog::fill() {
    m_filling = true;
    m_items.clear();
    const std::vector<QString> names = contourNames(m_d);
    for (QComboBox *b : {m_upBox, m_lowBox}) {
        b->clear();
        b->addItem(QStringLiteral("Seçilmedi: çizimde tıkla"));
    }
    for (size_t i = 0; i < m_d.items.size(); ++i) {
        if (!isClosed(m_d.items[i])) continue;
        m_items.push_back(int(i));
        for (QComboBox *b : {m_upBox, m_lowBox}) b->addItem(QStringLiteral("%1 · %2").arg(names[i], contourSize(m_d.items[i])));
    }
    if (!m_other.pts.empty()) m_upBox->addItem(QStringLiteral("Başka dosya · %1").arg(contourSize(m_other)));
    const auto row = [&](int item) { return int(std::find(m_items.begin(), m_items.end(), item) - m_items.begin()) + 1; };
    m_upBox->setCurrentIndex(m_useOther ? m_upBox->count() - 1 : m_up >= 0 ? row(m_up) : 0);
    m_lowBox->setCurrentIndex(m_low >= 0 ? row(m_low) : 0);
    m_filling = false;
}

void PairDialog::openFile(const Drawing2D &d, const QString &path) {
    m_d = d;
    m_path = path;
    m_up = m_low = -1;
    m_hits = 0;
    fill();
    place();
}

void PairDialog::addUpper(const Drawing2D &d, const QString &) {
    double area = 0;
    for (const Polyline2D &p : d.items)
        if (isClosed(p) && std::fabs(p.signedArea()) > area) area = std::fabs(p.signedArea()), m_other = p;
    m_useOther = area > 0;
    if (m_useOther) m_up = -1;
    if (m_hits == 0) m_hits = 1;  // sıradaki tıklama alt şekil
    fill();
    place();
}

void PairDialog::clickItem(int item) {
    if (m_hits % 2 == 0) m_up = item, m_useOther = false, m_low = -1;
    else if (item == m_up) return;
    else m_low = item;
    ++m_hits;
    fill();
    place();
}

void PairDialog::swapSides() {
    if (m_useOther || m_up < 0 || m_low < 0) return;
    std::swap(m_up, m_low);
    fill();
    place();
}

// Şekiller yan yana çizilmişse üstteki altın ortasına taşınır, üst üsteyse yerinde kalır
void PairDialog::place() {
    if (m_low >= 0 && (m_up >= 0 || m_useOther)) {
        QPointF a0, a1, b0, b1;
        m_d.items[size_t(m_low)].bounds(a0, a1);
        (m_useOther ? m_other : m_d.items[size_t(m_up)]).bounds(b0, b1);
        const bool apart = b0.x() > a1.x() || a0.x() > b1.x() || b0.y() > a1.y() || a0.y() > b1.y();
        const QSignalBlocker block(m_place);
        m_place->setCurrentIndex(apart ? 1 : 0);
    }
    refresh();
}

void PairDialog::setHeight(double mm) { m_height->setValue(mm); }
int PairDialog::shift() const { return m_shift->value(); }
double PairDialog::height() const { return m_height->value(); }
int PairDialog::kind() const { return m_kind->currentIndex(); }

std::vector<QPointF> PairDialog::upper() const {
    if (!m_useOther && m_up < 0) return {};
    std::vector<QPointF> v = m_useOther ? m_other.pts : m_d.items[size_t(m_up)].pts;
    if (m_place->currentIndex() == 1 && m_low >= 0 && !v.empty()) {
        const QPointF by = middle(m_d.items[size_t(m_low)].pts) - middle(v);
        for (QPointF &p : v) p += by;
    }
    // Açık bırakılan son kenar da yolun parçasıdır
    if (!v.empty() && std::hypot(v.back().x() - v.front().x(), v.back().y() - v.front().y()) > 1e-6) v.push_back(v.front());
    return v;
}

void PairDialog::refresh() {
    m_view->d = &m_d;
    m_view->upItem = m_up;
    m_view->lowItem = m_low;
    m_view->up = upper();
    m_view->pairs.clear();
    m_angle = 0;
    const bool haveUp = m_up >= 0 || m_useOther;
    QString text = m_items.empty() ? QStringLiteral("Önce <b>DXF aç…</b> ile üst ve alt şeklin olduğu çizimi aç.") : haveUp ? QStringLiteral("Şimdi alttaki şekle tıkla.") : QStringLiteral("Üstteki şekle tıkla.");
    if (haveUp && m_low >= 0 && m_up == m_low) {
        text = QStringLiteral("Üst ve alt aynı şekil. Birini değiştir.");
    } else if (haveUp && m_low >= 0) {
        Drawing2D d;
        d.items = {m_d.items[size_t(m_low)]};
        d.items[0].paired = false;
        d.items[0].upper = m_view->up;
        d.items[0].upperShift = shift();
        wire::Settings s = m_s;
        s.own.clear();
        s.axes = wire::Axes::Xyuv;
        s.kind = kind() ? wire::CutKind::Punch : wire::CutKind::Die;
        const std::vector<wire::Cut> cuts = wire::plan(d, s, {0});
        double most = 0;
        if (!cuts.empty() && cuts[0].xyuv())
            for (size_t i = 0; i < cuts[0].lower.size(); ++i) {
                m_view->pairs.emplace_back(cuts[0].lower[i], cuts[0].upper[i]);
                const QPointF q = cuts[0].upper[i] - cuts[0].lower[i];
                most = std::max(most, std::hypot(q.x(), q.y()));
            }
        m_angle = std::atan2(most, height()) * 180 / 3.14159265358979;
        text = m_view->pairs.empty() ? QStringLiteral("Bu iki şekil eşlenemedi.") : QStringLiteral("Tel en çok <b>%1°</b> yatar. Tezgahının açı sınırını geçmesin.").arg(m_angle, 0, 'f', 1);
    }
    m_ready = !m_view->pairs.empty();
    m_ok->setEnabled(m_ready);
    m_info->setText(text);
    m_view->update();
}

// ============================================================================
// Kesim şablonları
// ============================================================================
namespace {
const QString kGroup = QStringLiteral("wire/sablon");
}

QJsonObject TemplateDialog::strip(QJsonObject o) {
    for (const char *k : {"items", "starts", "name", "own", "manual", "phaseOrder", "height", "clamps", "zero", "thick"}) o.remove(QLatin1String(k));
    if (o.value("order").toInt() == 3) o["order"] = 0;  // elle sıra bu çizime aittir
    return o;
}

TemplateDialog::TemplateDialog(const QJsonObject &now, QWidget *parent) : QDialog(parent), m_now(strip(now)) {
    setWindowTitle(QStringLiteral("Kesim Şablonları"));
    resize(520, 420);
    auto *v = new QVBoxLayout(this);
    auto *l = new QLabel(QStringLiteral("Tezgah, giriş, bağ, sıra, paso ve koşullar isimle saklanır. Seçilen konturlar ve kontura özel ayarlar şablona girmez."));
    l->setWordWrap(true);
    v->addWidget(l);
    m_list = new QListWidget;
    v->addWidget(m_list, 1);
    auto *h = new QHBoxLayout;
    auto *save = new QPushButton(QStringLiteral("Şimdiki ayarı sakla…")), *del = new QPushButton(QStringLiteral("Sil")), *use = new QPushButton(QStringLiteral("Uygula")), *close = new QPushButton(QStringLiteral("Vazgeç"));
    for (QPushButton *b : {save, del}) b->setAutoDefault(false), h->addWidget(b);
    h->addStretch();
    h->addWidget(close);
    h->addWidget(use);
    use->setDefault(true);
    v->addLayout(h);
    const auto apply = [this] {
        if (!m_list->currentItem()) return;
        QSettings q;
        m_chosen = QJsonDocument::fromJson(q.value(kGroup + QLatin1Char('/') + m_list->currentItem()->data(Qt::UserRole).toString() + QStringLiteral("/ayar")).toByteArray()).object();
        accept();
    };
    connect(use, &QPushButton::clicked, this, apply);
    connect(m_list, &QListWidget::itemDoubleClicked, this, apply);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(del, &QPushButton::clicked, this, [this] {
        QListWidgetItem *it = m_list->currentItem();
        if (!it || QMessageBox::question(this, windowTitle(), QStringLiteral("\"%1\" şablonu silinsin mi?").arg(it->text())) != QMessageBox::Yes) return;
        QSettings().remove(kGroup + QLatin1Char('/') + it->data(Qt::UserRole).toString());
        fill();
    });
    connect(save, &QPushButton::clicked, this, [this] {
        const QString name = QInputDialog::getText(this, windowTitle(), QStringLiteral("Şablonun adı")).trimmed();
        if (name.isEmpty()) return;
        // Ad anahtarda değil değerde durur: / ve Türkçe harf sorun olmaz
        QSettings q;
        q.beginGroup(kGroup);
        QString id;
        int next = 1;
        for (const QString &g : q.childGroups()) {
            next = std::max(next, g.toInt() + 1);
            if (q.value(g + QStringLiteral("/ad")).toString() == name) id = g;
        }
        if (!id.isEmpty() && QMessageBox::question(this, windowTitle(), QStringLiteral("\"%1\" zaten var. Üzerine yazılsın mı?").arg(name)) != QMessageBox::Yes) return;
        if (id.isEmpty()) id = QString::number(next);
        q.setValue(id + QStringLiteral("/ad"), name);
        q.setValue(id + QStringLiteral("/ayar"), QJsonDocument(m_now).toJson(QJsonDocument::Compact));
        q.endGroup();
        fill(name);
    });
    fill();
}

void TemplateDialog::fill(const QString &select) {
    m_list->clear();
    QSettings q;
    q.beginGroup(kGroup);
    for (const QString &g : q.childGroups()) {
        auto *it = new QListWidgetItem(q.value(g + QStringLiteral("/ad")).toString(), m_list);
        it->setData(Qt::UserRole, g);
        if (it->text() == select) m_list->setCurrentItem(it);
    }
    m_list->sortItems();
    if (!m_list->currentItem() && m_list->count()) m_list->setCurrentRow(0);
}

}  // namespace wireui
