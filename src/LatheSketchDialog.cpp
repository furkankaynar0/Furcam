#include "LatheSketchDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QShortcut>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>
#include <functional>

namespace lathe {

// Ölçülü yarım kesit (iki yarı da çizilir). Noktaya tıklanınca satırı seçilir
class SketchView : public QWidget {
public:
    explicit SketchView(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(420, 340); }
    std::function<void(bool inner, int row)> picked;
    void set(const LatheSketch &s, const Drawing2D &d, double stockDia, bool inner, int row) {
        m_s = s; m_stock = stockDia; m_inner = inner; m_row = row;
        if (!d.empty()) m_d = d;  // hatalıyken son geçerli kesit soluk kalır
        m_valid = !d.empty();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(250, 251, 252));
        fit();
        if (!m_d.empty()) {
            for (int side : {1, -1}) {
                QPainterPath path;
                const auto &pts = m_d.items.front().pts;
                for (size_t i = 0; i < pts.size(); ++i) i ? path.lineTo(P(pts[i].x(), side * pts[i].y())) : path.moveTo(P(pts[i].x(), side * pts[i].y()));
                path.closeSubpath();
                p.fillPath(path, m_valid ? QColor(198, 208, 220) : QColor(232, 235, 239));
                p.fillPath(path, QBrush(QColor(38, 50, 66, m_valid ? 60 : 20), Qt::BDiagPattern));
                p.setPen(QPen(m_valid ? QColor(38, 50, 66) : QColor(170, 176, 184), 1.6));
                for (size_t i = 0; i < pts.size(); ++i) {  // eksendeki kenar çizilmez
                    const QPointF &a = pts[i], &b = pts[(i + 1) % pts.size()];
                    if (std::abs(a.y()) > 1e-6 || std::abs(b.y()) > 1e-6) p.drawLine(P(a.x(), side * a.y()), P(b.x(), side * b.y()));
                }
            }
        }
        // eksen
        p.setPen(QPen(QColor(110, 122, 138), 1, Qt::DashDotLine));
        p.drawLine(QPointF(8, P(0, 0).y()), QPointF(width() - 8, P(0, 0).y()));
        QFont f = font();
        f.setPointSizeF(std::max(7.5, f.pointSizeF() - 1));
        p.setFont(f);
        // Z ölçüleri altta, çaplar noktaların yanında
        m_hot.clear();
        for (int in = 0; in < 2; ++in) {
            const auto &v = in ? m_s.inner : m_s.outer;
            QRectF last;
            for (int i = 0; i < int(v.size()); ++i) {
                const QPointF c = P(v[size_t(i)].z, v[size_t(i)].dia / 2);
                m_hot.push_back({c, bool(in), i});
                const bool sel = bool(in) == m_inner && i == m_row;
                p.setPen(QPen(Qt::white, 1.5));
                p.setBrush(sel ? QColor(232, 93, 4) : in ? QColor(0, 122, 135) : QColor(37, 99, 176));
                p.drawEllipse(c, sel ? 6 : 4, sel ? 6 : 4);
                if (i > 0 && std::abs(v[size_t(i)].dia - v[size_t(i - 1)].dia) < 1e-6 && !sel) continue;  // aynı çap bir kez
                const QString t = QStringLiteral("Ø%1").arg(v[size_t(i)].dia);
                QRectF r(p.fontMetrics().boundingRect(t));
                r.moveCenter(c + QPointF(-r.width() / 2 - 4, in ? 13 : -14));
                if (!sel && r.intersects(last)) continue;
                last = r.adjusted(-3, -2, 3, 2);
                p.setPen(sel ? QColor(190, 70, 0) : QColor(60, 72, 88));
                p.drawText(r.adjusted(-4, -2, 4, 2), Qt::AlignCenter, t);
            }
        }
        // alttaki Z cetveli
        const double yb = height() - 22;
        double lastX = 1e9;
        for (size_t i = 0; i < m_s.outer.size(); ++i) {
            const double z = m_s.outer[i].z;
            const QPointF a = P(z, 0);
            if (std::abs(a.x() - lastX) < 34) continue;
            lastX = a.x();
            p.setPen(QPen(QColor(190, 198, 208), 1));
            p.drawLine(QPointF(a.x(), P(z, -m_s.outer[i].dia / 2).y() + 4), QPointF(a.x(), yb - 2));
            p.setPen(QColor(60, 72, 88));
            p.drawText(QRectF(a.x() - 40, yb, 80, 16), Qt::AlignCenter, QStringLiteral("Z%1").arg(z));
        }
        // kütük
        if (m_stock > 0 && !m_s.outer.empty()) {
            p.setPen(QPen(QColor(120, 140, 160, 150), 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(P(m_s.outer.back().z, m_stock / 2), P(m_s.outer.front().z, -m_stock / 2)).normalized());
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        double best = 14;
        const Hot *h = nullptr;
        for (const Hot &q : m_hot)
            if (const double d = std::hypot(e->position().x() - q.at.x(), e->position().y() - q.at.y()); d < best) { best = d; h = &q; }
        if (h && picked) picked(h->inner, h->row);
    }

private:
    struct Hot { QPointF at; bool inner; int row; };
    QPointF P(double z, double r) const { return {m_ox + z * m_k, m_oy - r * m_k}; }
    void fit() {
        double z0 = -10, z1 = 0, r = std::max(10.0, m_stock / 2);
        for (const SketchPoint &q : m_s.outer) { z0 = std::min(z0, q.z); z1 = std::max(z1, q.z); r = std::max(r, q.dia / 2); }
        m_k = std::min((width() - 90) / (z1 - z0), (height() - 100) / (2 * r));
        m_ox = width() / 2.0 - m_k * (z0 + z1) / 2;
        m_oy = height() / 2.0 - 4;
    }
    LatheSketch m_s;
    Drawing2D m_d;
    double m_stock = 0, m_k = 1, m_ox = 0, m_oy = 0;
    bool m_inner = false, m_valid = false;
    int m_row = -1;
    std::vector<Hot> m_hot;
};

SketchDialog::SketchDialog(const LatheSketch &s, double stockDia, QWidget *parent) : QDialog(parent), m_s(s) {
    setWindowTitle(QStringLiteral("Profil Çiz"));
    auto *v = new QVBoxLayout(this);
    auto *head = new QLabel(QStringLiteral("Noktaları alından aynaya doğru yaz: çap ve Z. Köşeye pah ya da radyus ver, araya yay koy. Eksen ortadaki çizgidir."));
    head->setWordWrap(true);
    v->addWidget(head);
    auto *h = new QHBoxLayout;
    v->addLayout(h, 1);
    auto *left = new QVBoxLayout;
    h->addLayout(left, 0);
    m_tabs = new QTabWidget;
    left->addWidget(m_tabs, 1);
    for (int k = 0; k < 2; ++k) {
        auto *t = m_tables[k] = new QTableWidget(0, 6);
        t->setHorizontalHeaderLabels({QStringLiteral("Çap"), QStringLiteral("Z"), QStringLiteral("Buraya geliş"), QStringLiteral("Yay R"), QStringLiteral("Köşe"), QStringLiteral("Ölçü")});
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        t->verticalHeader()->setDefaultSectionSize(34);
        const int w[] = {88, 88, 128, 78, 108, 78};
        for (int c = 0; c < 6; ++c) t->setColumnWidth(c, w[c]);
        t->setMinimumWidth(622);
        m_tabs->addTab(t, k ? QStringLiteral("Delik") : QStringLiteral("Dış profil"));
        connect(t, &QTableWidget::currentCellChanged, this, [this] { if (!m_filling) refresh(); });
    }
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { refresh(); });
    auto *row = new QHBoxLayout;
    left->addLayout(row);
    auto *add = new QPushButton(QStringLiteral("Nokta ekle"));
    m_remove = new QPushButton(QStringLiteral("Noktayı sil"));
    m_undo = new QPushButton(QStringLiteral("Geri al"));
    m_redo = new QPushButton(QStringLiteral("Yinele"));
    row->addWidget(add);
    row->addWidget(m_remove);
    row->addStretch(1);
    row->addWidget(m_undo);
    row->addWidget(m_redo);
    auto *ex = new QHBoxLayout;
    left->addLayout(ex);
    ex->addWidget(new QLabel(QStringLiteral("Örnekle başla:")));
    for (int k = 0; k < 2; ++k) {
        auto *b = new QPushButton(k ? QStringLiteral("Burç") : QStringLiteral("Kademeli mil"));
        connect(b, &QPushButton::clicked, this, [this, k] { setSketch(sketchExample(k)); });
        ex->addWidget(b);
    }
    ex->addStretch(1);
    m_view = new SketchView;
    m_view->setProperty("stock", stockDia);
    h->addWidget(m_view, 1);
    m_view->picked = [this](bool inner, int r) {
        m_tabs->setCurrentIndex(inner ? 1 : 0);
        table()->setCurrentCell(r, 0);
        refresh();
    };
    m_error = new QLabel;
    m_error->setWordWrap(true);
    m_error->setMinimumHeight(22);
    v->addWidget(m_error);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = bb->button(QDialogButtonBox::Ok);
    m_ok->setText(QStringLiteral("Parça olarak kullan"));
    m_ok->setAutoDefault(false);
    m_ok->setDefault(false);
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Vazgeç"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(add, &QPushButton::clicked, this, [this] { addRow(); });
    connect(m_remove, &QPushButton::clicked, this, [this] { removeRow(); });
    connect(m_undo, &QPushButton::clicked, this, [this] { undo(); });
    connect(m_redo, &QPushButton::clicked, this, [this] { redo(); });
    for (QPushButton *b : findChildren<QPushButton *>()) b->setAutoDefault(false);
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, this, [this] { undo(); });
    connect(new QShortcut(QKeySequence::Redo, this), &QShortcut::activated, this, [this] { redo(); });
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+Y")), this), &QShortcut::activated, this, [this] { redo(); });
    if (m_s.outer.empty()) m_s = sketchExample(0);
    m_steps = {m_s};
    fill();
    resize(1120, 560);
}

QTableWidget *SketchDialog::table() const { return m_tables[m_tabs->currentIndex() == 1 ? 1 : 0]; }

void SketchDialog::fill() {
    m_filling = true;
    for (int k = 0; k < 2; ++k) {
        QTableWidget *t = m_tables[k];
        const auto &v = k ? m_s.inner : m_s.outer;
        const int cur = std::max(0, t->currentRow());
        t->setRowCount(0);
        t->setRowCount(int(v.size()));
        for (int i = 0; i < int(v.size()); ++i) {
            const SketchPoint &p = v[size_t(i)];
            auto spin = [&](int c, double val, double lo, double hi) {
                auto *s = new QDoubleSpinBox;
                s->setRange(lo, hi);
                s->setDecimals(3);
                s->setSingleStep(1);
                s->setFrame(false);
                s->setButtonSymbols(QAbstractSpinBox::NoButtons);
                s->setValue(val);
                s->setKeyboardTracking(false);
                t->setCellWidget(i, c, s);
                connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, t, i] { t->setCurrentCell(i, 0); read(); });
                return s;
            };
            auto combo = [&](int c, int val, const QStringList &items) {
                auto *b = new QComboBox;
                b->addItems(items);
                b->setCurrentIndex(val);
                b->setFocusPolicy(Qt::StrongFocus);
                t->setCellWidget(i, c, b);
                connect(b, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, t, i] { t->setCurrentCell(i, 0); read(); });
                return b;
            };
            spin(0, p.dia, 0, 2000);
            spin(1, p.z, -3000, 100);
            combo(2, p.arc, {QStringLiteral("Düz"), QStringLiteral("Yay, dışa"), QStringLiteral("Yay, içe")})->setEnabled(i > 0);
            spin(3, p.arcR, 0.01, 5000)->setEnabled(i > 0 && p.arc);
            combo(4, p.corner, {QStringLiteral("Keskin"), QStringLiteral("Pah"), QStringLiteral("Radyus")});
            spin(5, p.size, 0.01, 500)->setEnabled(p.corner);
        }
        if (!v.empty()) t->setCurrentCell(std::min(cur, int(v.size()) - 1), 0);
    }
    m_filling = false;
    refresh();
}

void SketchDialog::read() {
    if (m_filling) return;
    for (int k = 0; k < 2; ++k) {
        QTableWidget *t = m_tables[k];
        auto &v = k ? m_s.inner : m_s.outer;
        v.assign(size_t(t->rowCount()), {});
        for (int i = 0; i < t->rowCount(); ++i) {
            auto num = [&](int c) { return static_cast<QDoubleSpinBox *>(t->cellWidget(i, c)); };
            auto sel = [&](int c) { return static_cast<QComboBox *>(t->cellWidget(i, c)); };
            SketchPoint &p = v[size_t(i)];
            p.dia = num(0)->value(); p.z = num(1)->value(); p.arc = sel(2)->currentIndex(); p.arcR = num(3)->value();
            p.corner = sel(4)->currentIndex(); p.size = num(5)->value();
            num(3)->setEnabled(i > 0 && p.arc);
            num(5)->setEnabled(p.corner);
        }
    }
    push();
    refresh();
}

void SketchDialog::push() {
    if (m_steps[m_at] == m_s) return;
    m_steps.resize(m_at + 1);
    m_steps.push_back(m_s);
    if (m_steps.size() > 200) m_steps.erase(m_steps.begin());
    m_at = m_steps.size() - 1;
}

void SketchDialog::setSketch(const LatheSketch &s) {
    m_s = s;
    push();
    fill();
}
void SketchDialog::undo() {
    if (m_at == 0) return;
    m_s = m_steps[--m_at];
    fill();
}
void SketchDialog::redo() {
    if (m_at + 1 >= m_steps.size()) return;
    m_s = m_steps[++m_at];
    fill();
}

void SketchDialog::addRow() {
    const bool inner = m_tabs->currentIndex() == 1;
    auto &v = inner ? m_s.inner : m_s.outer;
    const double z0 = m_s.outer.empty() ? 0 : m_s.outer.front().z, z1 = m_s.outer.empty() ? -20 : m_s.outer.back().z;
    int at = int(v.size());
    if (v.empty()) {
        // ilk delik: boydan boya, dışın en küçük çapının yarısı
        double d = 1e9;
        for (const SketchPoint &p : m_s.outer) d = std::min(d, p.dia);
        d = std::max(2.0, std::round(d / 2));
        SketchPoint a, b;
        a.dia = b.dia = d; a.z = z0; b.z = z1;
        v = {a, b};
    } else {
        const int cur = table()->currentRow();
        if (cur >= 0 && cur + 1 < int(v.size())) {  // seçili noktayla sonrakinin arasına
            SketchPoint p;
            p.dia = v[size_t(cur)].dia;
            p.z = (v[size_t(cur)].z + v[size_t(cur + 1)].z) / 2;
            at = cur + 1;
            v.insert(v.begin() + at, p);
        } else {
            SketchPoint p;
            p.dia = v.back().dia;
            p.z = v.back().z - 10;
            v.push_back(p);
        }
    }
    push();
    fill();
    table()->setCurrentCell(std::min(at, table()->rowCount() - 1), 0);
}

void SketchDialog::removeRow() {
    auto &v = m_tabs->currentIndex() == 1 ? m_s.inner : m_s.outer;
    const int r = table()->currentRow();
    if (r < 0 || r >= int(v.size())) return;
    v.erase(v.begin() + r);
    if (&v == &m_s.inner && v.size() < 2) v.clear();  // tek noktalı delik olmaz
    push();
    fill();
}

void SketchDialog::refresh() {
    SketchError e;
    const Drawing2D d = sketchDrawing(m_s, &e);
    const bool inner = m_tabs->currentIndex() == 1;
    m_view->set(m_s, d, m_view->property("stock").toDouble(), inner, table()->currentRow());
    m_error->setText(e.ok() ? QString()
                            : QStringLiteral("<span style='color:#b42318'>%1%2</span>")
                                  .arg(e.row >= 0 ? QStringLiteral("<b>%1, %2. nokta:</b> ").arg(e.inner ? QStringLiteral("Delik") : QStringLiteral("Dış profil")).arg(e.row + 1) : QString(), e.text.toHtmlEscaped()));
    m_ok->setEnabled(e.ok());
    m_undo->setEnabled(m_at > 0);
    m_redo->setEnabled(m_at + 1 < m_steps.size());
    m_remove->setEnabled(table()->currentRow() >= 0 && (inner || m_s.outer.size() > 2));
}

}  // namespace lathe
