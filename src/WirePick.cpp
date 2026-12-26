#include "WirePick.h"
#include "Theme.h"
#include "WireContour.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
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
QPointF middle(const std::vector<QPointF> &v) {
    QPointF a(1e18, 1e18), b(-1e18, -1e18);
    for (const QPointF &p : v) a = {std::min(a.x(), p.x()), std::min(a.y(), p.y())}, b = {std::max(b.x(), p.x()), std::max(b.y(), p.y())};
    return (a + b) / 2;
}
}  // namespace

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
// Ana ekranda tıklayarak seçme
// ============================================================================
namespace {
double len(QPointF p) { return std::hypot(p.x(), p.y()); }
bool isCorner(const std::vector<QPointF> &v, size_t i) {  // 25 derece: yay bölüntüsü köşe değildir
    const size_t n = v.size();
    const QPointF a = v[i] - v[(i + n - 1) % n], b = v[(i + 1) % n] - v[i];
    return std::fabs(std::atan2(a.x() * b.y() - a.y() * b.x(), QPointF::dotProduct(a, b))) > 0.44;
}
std::vector<QPointF> ringOf(const Polyline2D &p) {
    std::vector<QPointF> v;
    for (const QPointF &q : p.pts)
        if (v.empty() || len(q - v.back()) > 1e-6) v.push_back(q);
    if (v.size() > 1 && len(v.back() - v.front()) < 1e-6) v.pop_back();
    return v;
}
double distanceTo(const std::vector<QPointF> &v, QPointF p) {
    double best = 1e18;
    for (size_t i = 0; i < v.size(); ++i) {
        const QPointF ab = v[(i + 1) % v.size()] - v[i];
        const double l2 = QPointF::dotProduct(ab, ab), t = l2 > 0 ? std::clamp(QPointF::dotProduct(p - v[i], ab) / l2, 0.0, 1.0) : 0;
        best = std::min(best, len(v[i] + ab * t - p));
    }
    return best;
}
// a'dan b'ye giderken kontur kesiliyor mu (b konturun üstünde)
bool crosses(const std::vector<QPointF> &v, QPointF a, QPointF b) {
    const QPointF d = b - a;
    const double l = len(d);
    for (size_t i = 0; i < v.size() && l > 0; ++i) {
        const QPointF p = v[i], e = v[(i + 1) % v.size()] - p;
        const double c = d.x() * e.y() - d.y() * e.x();
        if (std::fabs(c) < 1e-12) continue;
        const QPointF w = p - a;
        const double t = (w.x() * e.y() - w.y() * e.x()) / c, u = (w.x() * d.y() - w.y() * d.x()) / c;
        if (u >= 0 && u <= 1 && t > 0 && t * l < l - 0.02) return true;
    }
    return false;
}
}  // namespace

Snap snapStart(const Drawing2D &d, int item, wire::CutKind kind, QPointF w, double tol) {
    Snap s;
    const Polyline2D &shape = d.items[size_t(item)];
    // Önce çizimdeki daire: üstüne ya da yakınına tıklanınca merkezi
    double best = 1e18;
    for (int i = 0; i < int(d.items.size()); ++i) {
        const Polyline2D &p = d.items[size_t(i)];
        const double r = len(p.center - w);
        if (!p.isCircle || r > (i == item ? tol : std::max(tol, p.diameter / 2)) || p.diameter + r > best) continue;
        best = p.diameter + r;
        s.at = p.center;
        s.dia = i == item ? 0 : p.diameter;
        s.what = i == item ? QStringLiteral("merkez") : QStringLiteral("Ø%1 delik").arg(p.diameter, 0, 'g', 4);
    }
    if (s.what.isEmpty()) {
        const QPointF mid = middle(shape.pts);
        if (isClosed(shape) && len(mid - w) < tol) s.at = mid, s.what = QStringLiteral("şeklin ortası");
        else s.at = QPointF(std::round(w.x() * 10) / 10, std::round(w.y() * 10) / 10), s.what = QStringLiteral("çizimde delik yok");
    }
    if (kind == wire::CutKind::OnLine || !isClosed(shape)) return s;
    const std::vector<QPointF> *rings[2] = {&shape.pts, &shape.upper};
    for (const std::vector<QPointF> *v : rings) {
        if (v->size() < 3) continue;
        const bool in = insidePoly(*v, s.at);
        if (in != (kind == wire::CutKind::Die)) s.bad = in ? QStringLiteral("Erkekte giriş deliği şeklin dışında olmalı.") : QStringLiteral("Dişide giriş deliği şeklin içinde olmalı.");
        else if (distanceTo(*v, s.at) < 0.3) s.bad = QStringLiteral("Giriş deliği çizgiye çok yakın.");
        if (!s.bad.isEmpty()) break;
    }
    return s;
}

Snap snapEntry(const Drawing2D &d, int item, wire::CutKind kind, QPointF start, QPointF w, double tol) {
    Snap s;
    const Polyline2D &p = d.items[size_t(item)];
    if (!isClosed(p)) {
        s.at = len(p.pts.front() - w) <= len(p.pts.back() - w) ? p.pts.front() : p.pts.back();
        s.what = QStringLiteral("çizgi ucu");
        return s;
    }
    const std::vector<QPointF> v = ringOf(p);
    if (p.isCircle && p.diameter > 0) {
        const double r = p.diameter / 2;
        const QPointF q = w - p.center, hole = start - p.center;
        double a = std::atan2(q.y(), q.x()), near = tol / r;
        const auto pull = [&](double to, const QString &what) {
            const double off = std::fabs(std::remainder(a - to, 2 * M_PI));
            if (off < near) near = off, s.at = p.center + QPointF(std::cos(to), std::sin(to)) * r, s.what = what;
        };
        s.at = p.center + QPointF(std::cos(a), std::sin(a)) * r;
        for (int k = 0; k < 8; ++k) pull(k * M_PI / 4, QStringLiteral("%1°").arg(k * 45));
        if (len(hole) > 0.01) pull(std::atan2(hole.y(), hole.x()), QStringLiteral("deliğin hizası"));
    } else {
        const size_t n = v.size();
        double best = 1e18, near = tol;
        QPointF snapped;
        QString what;
        for (size_t i = 0; i < n; ++i) {
            const QPointF a = v[i], ab = v[(i + 1) % n] - a;
            const double l = len(ab);
            // Köşeden girilmez: ofsetli tel köşede öbür kenara değer
            const double gap = std::min(1.0, l / 2) / l, lo = isCorner(v, i) ? gap : 0, hi = isCorner(v, (i + 1) % n) ? 1 - gap : 1;
            const auto at = [&](QPointF q) { return a + ab * std::clamp(QPointF::dotProduct(q - a, ab) / (l * l), lo, std::max(lo, hi)); };
            const QPointF q = at(w);
            if (const double r = len(q - w); r < best) best = r, s.at = q;
            const auto pull = [&](QPointF to, const QString &t) {
                if (const double r = len(to - w); r < near) near = r, snapped = to, what = t;
            };
            if (l >= 2) pull(a + ab / 2, QStringLiteral("kenar ortası"));
            const double foot = QPointF::dotProduct(start - a, ab) / (l * l);
            if (l >= 1 && foot >= lo && foot <= hi) pull(a + ab * foot, QStringLiteral("deliğin tam karşısı"));
        }
        if (!what.isEmpty()) s.at = snapped, s.what = what;
    }
    if (kind != wire::CutKind::OnLine && crosses(v, start, s.at)) s.bad = QStringLiteral("Tel oraya giderken parçayı keser. Deliğin gördüğü bir yere tıkla.");
    return s;
}

// Şekiller yan yana çizilmişse üstteki altın ortasına taşınır, üst üsteyse yerinde kalır
std::vector<QPointF> placedUpper(const Drawing2D &d, int up, int low) {
    QPointF a0, a1, b0, b1;
    d.items[size_t(low)].bounds(a0, a1);
    d.items[size_t(up)].bounds(b0, b1);
    std::vector<QPointF> v = d.items[size_t(up)].pts;
    if (b0.x() > a1.x() || a0.x() > b1.x() || b0.y() > a1.y() || a0.y() > b1.y()) {
        const QPointF by = middle(d.items[size_t(low)].pts) - middle(v);
        for (QPointF &p : v) p += by;
    }
    // Açık bırakılan son kenar da yolun parçasıdır
    if (!v.empty() && len(v.back() - v.front()) > 1e-6) v.push_back(v.front());
    return v;
}

}  // namespace wireui
