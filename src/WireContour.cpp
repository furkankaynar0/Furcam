#include "WireContour.h"
#include "Art.h"
#include "SafeFile.h"
#include "Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHelpEvent>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace wireui {
namespace {
constexpr int kItem = Qt::UserRole + 1;    // kontur (çizim elemanı) ya da listesi
constexpr int kRight = Qt::UserRole + 2;   // satırın sağındaki yazı

const QColor kBlue(0x1F, 0x74, 0xDD), kOrange(0xE0, 0x65, 0x1B), kGreen(0x1F, 0x8A, 0x4C), kPurple(0x8A, 0x4F, 0xC4), kYellow(0xE8, 0xB1, 0x00), kGrey(0x6B, 0x78, 0x84);

bool insidePoly(const std::vector<QPointF> &v, QPointF p) {
    bool in = false;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++)
        if ((v[i].y() > p.y()) != (v[j].y() > p.y()) && p.x() < (v[j].x() - v[i].x()) * (p.y() - v[i].y()) / (v[j].y() - v[i].y()) + v[i].x()) in = !in;
    return in;
}

QDoubleSpinBox *spin(double lo, double hi, int dec, double step, double v, const QString &suffix) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setSingleStep(step);
    s->setSuffix(suffix);
    s->setValue(v);
    return s;
}
QComboBox *combo(const QStringList &t, int at) {
    auto *c = new QComboBox;
    c->addItems(t);
    c->setCurrentIndex(at);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    c->setMinimumContentsLength(10);
    c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return c;
}
QIcon dot(const QColor &c) {
    QPixmap p(28, 28);
    p.fill(Qt::transparent);
    QPainter g(&p);
    g.setRenderHint(QPainter::Antialiasing);
    g.setPen(Qt::NoPen);
    g.setBrush(c);
    g.drawRoundedRect(QRectF(5, 5, 18, 18), 4, 4);
    return QIcon(p);
}

// Solda sürükleme noktaları ve yazı, sağda soluk süre
class RowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &o, const QModelIndex &) const override { return {60, o.fontMetrics.height() + 11}; }
    void paint(QPainter *g, const QStyleOptionViewItem &o, const QModelIndex &i) const override {
        const RibbonColors &c = currentTheme().ribbon;
        g->save();
        if (o.state & QStyle::State_Selected) g->fillRect(o.rect, QColor(kBlue.red(), kBlue.green(), kBlue.blue(), 38));
        g->setRenderHint(QPainter::Antialiasing);
        g->setPen(Qt::NoPen);
        g->setBrush(c.dim);
        for (int x = 0; x < 2; ++x)
            for (int y = 0; y < 3; ++y) g->drawEllipse(QPointF(o.rect.left() + 11 + 5 * x, o.rect.center().y() - 4 + 5 * y), 1.2, 1.2);
        const QString right = i.data(kRight).toString();
        const int rw = o.fontMetrics.horizontalAdvance(right);
        QRect r = o.rect.adjusted(26, 0, -10, 0);
        g->setPen(c.dim);
        g->drawText(r, Qt::AlignVCenter | Qt::AlignRight, right);
        g->setPen(c.text);
        r.setRight(r.right() - rw - 8);
        g->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, o.fontMetrics.elidedText(i.data().toString(), Qt::ElideRight, r.width()));
        g->restore();
    }
};
}  // namespace

std::vector<QString> contourNames(const Drawing2D &d) {
    std::vector<QString> out(d.items.size());
    int m = 0, h = 0, z = 0, a = 0;
    for (size_t i = 0; i < d.items.size(); ++i) {
        const Polyline2D &p = d.items[i];
        if (p.isCircle) { out[i] = QStringLiteral("D%1").arg(++h); continue; }
        if (!p.closed || p.pts.size() < 3) { out[i] = QStringLiteral("A%1").arg(++a); continue; }
        bool in = false;
        const double area = std::fabs(p.signedArea());
        for (size_t j = 0; j < d.items.size() && !in; ++j)
            in = j != i && d.items[j].closed && !d.items[j].isCircle && d.items[j].pts.size() > 2 && std::fabs(d.items[j].signedArea()) > area && insidePoly(d.items[j].pts, p.pts.front());
        out[i] = in ? QStringLiteral("M%1").arg(++m) : QStringLiteral("Z%1").arg(++z);
    }
    return out;
}

QString contourSize(const Polyline2D &p) {
    if (p.isCircle) return QStringLiteral("Ø%1").arg(p.diameter, 0, 'f', 2);
    QPointF a, b;
    p.bounds(a, b);
    return QStringLiteral("%1 × %2").arg(b.x() - a.x(), 0, 'f', 2).arg(b.y() - a.y(), 0, 'f', 2);
}

QColor contourColor(const Polyline2D &p, const wire::ContourSettings &s) {
    if (s.kind == wire::CutKind::Die && p.isCircle && s.noCore && p.diameter <= s.noCoreMaxDia + 1e-9) return kPurple;
    if (s.axes != wire::Axes::Two) return kOrange;
    if (s.kind == wire::CutKind::OnLine || (!p.closed && !p.isCircle)) return kGrey;
    return p.isCircle ? kGreen : kBlue;
}

std::vector<int> similar(const Drawing2D &d, int item, const std::vector<int> &among) {
    std::vector<int> out;
    const Polyline2D &p = d.items[size_t(item)];
    for (int i : among) {
        const Polyline2D &q = d.items[size_t(i)];
        if (q.isCircle == p.isCircle && q.closed == p.closed && contourSize(q) == contourSize(p)) out.push_back(i);
    }
    return out;
}

QString minutesText(double min) {
    const int m = int(std::lround(min));
    return m >= 60 ? QStringLiteral("%1 sa %2 dk").arg(m / 60).arg(m % 60) : m >= 1 ? QStringLiteral("%1 dk").arg(m) : QStringLiteral("%1 sn").arg(int(std::lround(min * 60)));
}

// ============================================================================
// Kontur ayarı penceresi
// ============================================================================
ContourDialog::ContourDialog(const Drawing2D &d, std::vector<int> items, const wire::Settings &program, const std::vector<wire::Recipe> &db, const QString &table, bool hasOwn, QWidget *parent)
    : QDialog(parent), m_shape(d.items[size_t(items.front())]), m_s(wire::settingsFor(program, items.front())), m_db(db), m_table(table) {
    const std::vector<QString> names = contourNames(d);
    QString title = names[size_t(items.front())];
    if (items.size() > 1) title += QStringLiteral(" - ") + names[size_t(items.back())] + QStringLiteral(" (%1 kontur)").arg(items.size());
    setWindowTitle(QStringLiteral("%1  ·  %2 mm").arg(title, contourSize(m_shape)));
    const bool open = !m_shape.closed && !m_shape.isCircle, sodick = m_s.machine == wire::Machine::Sodick;
    auto *root = new QVBoxLayout(this);
    const auto check = [](const QString &t, bool on) {
        auto *c = new QCheckBox(t);
        c->setChecked(on);
        return c;
    };

    auto *cut = new QGroupBox(QStringLiteral("Kesim"));
    auto *cg = new QGridLayout(cut);
    cg->setColumnStretch(1, 1);
    cg->setColumnStretch(3, 1);
    int row = 0, col = 0;
    const auto put = [&](const QString &t, QWidget *w) {
        cg->addWidget(new QLabel(t), row, col);
        cg->addWidget(w, row, col + 1);
        if (col) ++row, col = 0;
        else col = 2;
    };
    if (open)
        m_kind = combo({QStringLiteral("Çizgi üstü (ofsetsiz)"), QStringLiteral("Tel solda (ofsetli)"), QStringLiteral("Tel sağda (ofsetli)")}, m_s.openSide);
    else
        m_kind = combo({QStringLiteral("Dişi: matris (iç)"), QStringLiteral("Erkek: zımba (dış)"), QStringLiteral("Çizgi üstü (ofsetsiz)")}, int(m_s.kind));
    m_dir = combo({QStringLiteral("Saat yönünde"), QStringLiteral("Saatin tersine")}, m_s.cw ? 0 : 1);
    m_lead = spin(0.1, 50, 2, 0.5, m_s.leadLen, QStringLiteral(" mm"));
    m_leadType = combo({QStringLiteral("Doğru"), QStringLiteral("Doğru + teğet yay")}, m_s.leadArc ? 1 : 0);
    m_leadR = spin(0.05, 20, 2, 0.25, m_s.leadArcR, QStringLiteral(" mm"));
    m_angle = spin(-360, 360, 1, 15, m_s.entryAngle, QStringLiteral("°"));
    m_axes = combo({QStringLiteral("Dik"), QStringLiteral("Konik"), QStringLiteral("Üst / alt farklı"), QStringLiteral("Ağız düz, altı konik")}, int(m_s.axes));
    m_taper = spin(-30, 30, 3, 0.25, m_s.taperAngle, QStringLiteral("°"));
    m_land = spin(0.5, 200, 2, 1, m_s.landLen, QStringLiteral(" mm"));
    m_landGap = spin(0, 1, 3, 0.01, m_s.landGap, QStringLiteral(" mm"));
    m_landSide = combo({QStringLiteral("Üstte"), QStringLiteral("Altta")}, m_s.landBottom ? 1 : 0);
    const double thick = wire::partThickness(m_s);
    m_tp = spin(0, 1000, 2, 1, m_s.landBottom ? m_s.landLen : std::max(0.0, thick - m_s.landLen), QStringLiteral(" mm"));
    m_tp->setKeyboardTracking(false);
    m_tp->setToolTip(QStringLiteral("Açının başladığı yükseklik, tabladan. Parça kalınlığı %1 mm (Genel sekmesi).").arg(thick, 0, 'g', 6));
    const auto showTp = [this, thick] {
        const QSignalBlocker b(m_tp);
        m_tp->setValue(m_landSide->currentIndex() == 1 ? m_land->value() : std::max(0.0, thick - m_land->value()));
    };
    connect(m_land, &QDoubleSpinBox::valueChanged, this, showTp);
    connect(m_landSide, &QComboBox::currentIndexChanged, this, showTp);
    connect(m_tp, &QDoubleSpinBox::valueChanged, this, [this, thick, showTp](double v) {
        m_land->setValue(m_landSide->currentIndex() == 1 ? v : thick - v);
        showTp();
    });
    put(QStringLiteral("Kesim tipi"), m_kind);
    put(open ? QStringLiteral("Giriş uzunluğu") : QStringLiteral("Yön"), open ? static_cast<QWidget *>(m_lead) : m_dir);
    if (open) {
        for (QWidget *w : std::initializer_list<QWidget *>{m_dir, m_leadType, m_leadR, m_angle, m_axes, m_taper, m_land, m_landGap, m_landSide, m_tp}) w->setParent(this), w->hide();
    } else {
        if (m_shape.isCircle) put(QStringLiteral("Giriş açısı"), m_angle);
        else put(QStringLiteral("Giriş uzunluğu"), m_lead);
        (m_shape.isCircle ? m_lead : m_angle)->setParent(this);
        (m_shape.isCircle ? m_lead : m_angle)->hide();
        put(QStringLiteral("Giriş tipi"), m_leadType);
        put(QStringLiteral("Yay yarıçapı"), m_leadR);
        put(QStringLiteral("Duvar"), m_axes);
        put(QStringLiteral("Konik açı"), m_taper);
        put(QStringLiteral("Ağız boyu"), m_land);
        put(QStringLiteral("Ağız payı"), m_landGap);
        put(QStringLiteral("Ağız yeri"), m_landSide);
        put(m_s.machine == wire::Machine::Sodick ? QStringLiteral("TP (tabladan)") : QStringLiteral("Açı başı (alttan)"), m_tp);
    }
    if (col) ++row, col = 0;
    m_tabs = check(QStringLiteral("Tutma bağı bırak"), m_s.tabs);
    m_tabLen = spin(0.5, 50, 1, 0.5, m_s.tabLen, QStringLiteral(" mm"));
    m_core = check(QStringLiteral("Göbek için dur (M00)"), m_s.stopForCore);
    m_noCore = check(QStringLiteral("Pulsuz boşalt (göbek bırakma)"), m_s.noCore && (!m_shape.isCircle || m_shape.diameter <= m_s.noCoreMaxDia + 1e-9));
    m_noCoreDia = spin(0.5, 50, 2, 0.5, m_s.noCoreMaxDia, QStringLiteral(" mm"));
    m_noCoreDia->setParent(this);
    m_noCoreDia->hide();
    m_alt = check(QStringLiteral("İnce pasolar gidiş dönüş"), m_s.alternate);
    m_alt->setToolTip(QStringLiteral("Çift pasolar ters yönde kesilir (G41 / G42 yer değiştirir)."));
    cg->addWidget(m_tabs, row, 0, 1, 2);
    cg->addWidget(new QLabel(QStringLiteral("Bağ boyu")), row, 2);
    cg->addWidget(m_tabLen, row++, 3);
    cg->addWidget(m_core, row, 0, 1, 2);
    cg->addWidget(m_alt, row++, 2, 1, 2);
    if (m_shape.isCircle) cg->addWidget(m_noCore, row++, 0, 1, 4);
    else m_noCore->setParent(this), m_noCore->hide();
    root->addWidget(cut);

    auto *pg = new QGroupBox(QStringLiteral("Pasolar"));
    auto *pv = new QVBoxLayout(pg);
    m_table2 = new QTableWidget(0, 5);
    m_table2->setHorizontalHeaderLabels(sodick ? QStringList{QStringLiteral("C koşulu"), QStringLiteral("E"), QStringLiteral("F"), QStringLiteral("Ofset mm"), QStringLiteral("A °")}
                                               : QStringList{QStringLiteral("C koşulu"), QStringLiteral("E koşulu"), QStringLiteral("F mm/dk"), QStringLiteral("Ofset mm")});
    m_table2->setColumnHidden(0, !sodick);
    m_table2->setColumnHidden(1, sodick);
    m_table2->setColumnHidden(2, sodick);
    m_table2->setColumnHidden(4, !sodick);
    m_table2->horizontalHeader()->setSectionResizeMode(sodick ? 0 : 1, QHeaderView::Stretch);
    m_table2->setMinimumHeight(140);
    pv->addWidget(m_table2);
    auto *pb = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("+ Paso")), *del = new QPushButton(QStringLiteral("− Paso"));
    pb->addWidget(add);
    pb->addWidget(del);
    pb->addStretch();
    pv->addLayout(pb);
    root->addWidget(pg);
    connect(add, &QPushButton::clicked, this, [this] {
        readPasses();
        m_s.skims.push_back(m_s.skims.empty() ? wire::Pass{m_s.condCut, m_s.eCode, m_s.feed, m_s.offCut, m_s.tiltCut} : m_s.skims.back());
        fillPasses();
        refresh();
    });
    connect(del, &QPushButton::clicked, this, [this] {
        readPasses();
        if (!m_s.skims.empty()) m_s.skims.pop_back();
        fillPasses();
        refresh();
    });

    auto *dg = new QGroupBox(QStringLiteral("Koşul arama"));
    auto *dl = new QGridLayout(dg);
    if (m_db.empty()) {
        auto *l = new QLabel(QStringLiteral("Koşul tablosu aktarılmamış. Koşullar sekmesinden tezgahın veritabanını aktarabilirsin."));
        l->setWordWrap(true);
        dl->addWidget(l, 0, 0);
    } else {
        dl->setColumnStretch(1, 1);
        dl->setColumnStretch(3, 1);
        m_mat = combo({}, -1);
        m_wire = combo({}, -1);
        m_thick = combo({}, -1);
        m_head = combo({}, -1);
        m_recipe = combo({}, -1);
        dl->addWidget(new QLabel(QStringLiteral("Malzeme")), 0, 0);
        dl->addWidget(m_mat, 0, 1);
        dl->addWidget(new QLabel(QStringLiteral("Tel")), 0, 2);
        dl->addWidget(m_wire, 0, 3);
        dl->addWidget(new QLabel(QStringLiteral("Kalınlık")), 1, 0);
        dl->addWidget(m_thick, 1, 1);
        dl->addWidget(new QLabel(QStringLiteral("Kafalar")), 1, 2);
        dl->addWidget(m_head, 1, 3);
        dl->addWidget(new QLabel(QStringLiteral("Paso / yüzey")), 2, 0);
        dl->addWidget(m_recipe, 2, 1, 1, 3);
        auto *ap = new QPushButton(QStringLiteral("Bu koşulu pasolara yaz"));
        dl->addWidget(ap, 3, 2, 1, 2);
        connect(m_mat, &QComboBox::currentIndexChanged, this, [this] { if (!m_loading) fillDb(1); });
        connect(m_wire, &QComboBox::currentIndexChanged, this, [this] { if (!m_loading) fillDb(2); });
        connect(m_thick, &QComboBox::currentIndexChanged, this, [this] { if (!m_loading) fillDb(3); });
        connect(m_head, &QComboBox::currentIndexChanged, this, [this] { if (!m_loading) fillDb(4); });
        connect(ap, &QPushButton::clicked, this, [this] { applyRecipe(); });
        fillDb(0);
    }
    root->addWidget(dg);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, [this] { readPasses(); done(Apply); });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto *bottom = new QHBoxLayout;
    const int same = int(similar(d, items.front(), [&] { std::vector<int> v; for (int i = 0; i < int(d.items.size()); ++i) v.push_back(i); return v; }()).size());
    if (same > int(items.size())) {
        auto *b = new QPushButton(QStringLiteral("Aynı ölçüdekilere uygula (%1)").arg(same));
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, [this] { readPasses(); done(ApplySimilar); });
        bottom->addWidget(b);
    }
    if (hasOwn) {
        auto *b = new QPushButton(QStringLiteral("Genel ayara dön"));
        b->setAutoDefault(false);
        b->setToolTip(QStringLiteral("Bu konturun özel ayarını siler, Genel ve Koşullar sekmesindeki değerler kullanılır."));
        connect(b, &QPushButton::clicked, this, [this] { done(UseProgram); });
        bottom->addWidget(b);
    }
    bottom->addStretch();
    bottom->addWidget(bb);
    root->addLayout(bottom);
    for (QComboBox *c : {m_kind, m_leadType, m_axes}) connect(c, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    for (QCheckBox *c : {m_tabs, m_noCore}) connect(c, &QCheckBox::toggled, this, [this] { refresh(); });
    fillPasses();
    refresh();
    setMinimumWidth(620);
}

void ContourDialog::fillPasses() {
    const auto put = [&](int r, const wire::Pass &p) {
        const QString v[5] = {p.cond, QString::number(p.e), QString::number(p.feed, 'g', 8), QString::number(p.off, 'g', 8), QString::number(p.tilt, 'g', 8)};
        for (int c = 0; c < 5; ++c) m_table2->setItem(r, c, new QTableWidgetItem(v[c]));
        m_table2->setVerticalHeaderItem(r, new QTableWidgetItem(r == 0 ? QStringLiteral("Kaba") : QStringLiteral("İnce %1").arg(r)));
    };
    m_table2->setRowCount(int(m_s.skims.size()) + 1);
    put(0, {m_s.condCut, m_s.eCode, m_s.feed, m_s.offCut, m_s.tiltCut});
    for (size_t k = 0; k < m_s.skims.size(); ++k) put(int(k) + 1, m_s.skims[k]);
}

void ContourDialog::readPasses() {
    m_s.skims.clear();
    for (int r = 0; r < m_table2->rowCount(); ++r) {
        const auto text = [&](int c) { return m_table2->item(r, c) ? m_table2->item(r, c)->text().trimmed() : QString(); };
        const auto number = [&](int c) { return QLocale::c().toDouble(text(c).replace(QLatin1Char(','), QLatin1Char('.'))); };
        const wire::Pass p{text(0), text(1).toInt(), number(2), number(3), number(4)};
        if (r == 0) m_s.condCut = p.cond, m_s.eCode = p.e, m_s.feed = p.feed, m_s.offCut = p.off, m_s.tiltCut = p.tilt;
        else m_s.skims.push_back(p);
    }
}

void ContourDialog::refresh() {
    const bool open = !m_shape.closed && !m_shape.isCircle;
    const int axes = m_axes->currentIndex(), kind = m_kind->currentIndex();
    const bool comp = open ? kind > 0 : kind != 2;
    m_leadR->setEnabled(m_leadType->currentIndex() == 1);
    m_taper->setEnabled(axes == 1 || axes == 3);
    m_land->setEnabled(axes == 3);
    m_landGap->setEnabled(axes == 3);
    m_landSide->setEnabled(axes == 3);
    m_tp->setEnabled(axes == 3);
    m_tabs->setEnabled(!open && comp && axes < 2 && !m_noCore->isChecked());
    m_tabLen->setEnabled(m_tabs->isEnabled() && m_tabs->isChecked());
    m_core->setEnabled(!open && !m_noCore->isChecked());
    m_noCore->setEnabled(kind == 0 && axes != 3);
    m_alt->setEnabled(comp && !open && axes < 2 && m_table2->rowCount() > 1 && !m_noCore->isChecked());
}

wire::ContourSettings ContourDialog::value() const {
    wire::ContourSettings c = m_s;
    const bool open = !m_shape.closed && !m_shape.isCircle;
    if (open) c.openSide = m_kind->currentIndex(), c.kind = c.openSide ? wire::CutKind::Die : wire::CutKind::OnLine;
    else c.kind = wire::CutKind(m_kind->currentIndex());
    c.cw = m_dir->currentIndex() == 0;
    c.leadLen = m_lead->value();
    c.entryAngle = m_angle->value();
    c.leadArc = m_leadType->currentIndex() == 1;
    c.leadArcR = m_leadR->value();
    c.axes = wire::Axes(m_axes->currentIndex());
    c.taperAngle = m_taper->value();
    c.landLen = m_land->value();
    c.landGap = m_landGap->value();
    c.landBottom = m_landSide->currentIndex() == 1;
    c.tabs = m_tabs->isChecked();
    c.tabLen = m_tabLen->value();
    c.stopForCore = m_core->isChecked();
    c.alternate = m_alt->isChecked();
    c.noCore = m_noCore->isChecked();
    if (c.noCore && m_shape.isCircle) c.noCoreMaxDia = std::max(c.noCoreMaxDia, m_shape.diameter);
    return c;
}

void ContourDialog::fillDb(int level) {
    m_loading = true;
    const auto texts = [&](auto get, auto ok) {
        QStringList v;
        for (const wire::Recipe &r : m_db)
            if (r.machine == m_table && ok(r) && !v.contains(get(r))) v << get(r);
        return v;
    };
    const auto keep = [](QComboBox *c, const QStringList &v, const QString &want) {
        const QString old = c->count() ? c->currentText() : want;
        c->clear();
        c->addItems(v);
        c->setCurrentIndex(std::max(0, int(v.indexOf(old))));
    };
    QSettings q;
    const QString g = m_s.machine == wire::Machine::Sodick ? QStringLiteral("wire/sodick/") : QStringLiteral("wire/fx/");
    if (level <= 0) keep(m_mat, texts([](const wire::Recipe &r) { return r.material; }, [](const wire::Recipe &) { return true; }), q.value(g + QStringLiteral("dbMat")).toString());
    const QString mat = m_mat->currentText();
    if (level <= 1) {
        const QStringList v = texts([](const wire::Recipe &r) { return r.wire; }, [&](const wire::Recipe &r) { return r.material == mat; });
        QString want;
        for (const wire::Recipe &r : m_db)
            if (r.machine == m_table && r.material == mat && std::fabs(r.wireDia - 0.25) < 1e-6 && want.isEmpty()) want = r.wire;
        keep(m_wire, v, want);
    }
    const QString w = m_wire->currentText();
    if (level <= 2) {
        std::vector<double> v;
        for (const wire::Recipe &r : m_db)
            if (r.machine == m_table && r.material == mat && r.wire == w && std::find(v.begin(), v.end(), r.thickness) == v.end()) v.push_back(r.thickness);
        std::sort(v.begin(), v.end());
        const double want = m_thick->count() ? m_thick->currentData().toDouble() : wire::partThickness(m_s);
        m_thick->clear();
        int best = 0;
        for (size_t i = 0; i < v.size(); ++i) {
            m_thick->addItem(QStringLiteral("%1 mm").arg(v[i], 0, 'g', 6), v[i]);
            if (std::fabs(v[i] - want) <= std::fabs(v[size_t(best)] - want) + 1e-9) best = int(i);
        }
        m_thick->setCurrentIndex(best);
    }
    const auto match = [&](const wire::Recipe &r) { return r.machine == m_table && r.material == mat && r.wire == w && std::fabs(r.thickness - m_thick->currentData().toDouble()) < 1e-9; };
    if (level <= 3) {
        const int want = m_head->currentData().isValid() ? m_head->currentData().toInt() : q.value(g + QStringLiteral("dbPick")).toStringList().value(3).toInt();
        m_head->clear();
        for (int h = 0; h <= 4; ++h)
            if (std::any_of(m_db.begin(), m_db.end(), [&](const wire::Recipe &r) { return match(r) && r.head() == h; })) m_head->addItem(wire::headName(h), h);
        m_head->setCurrentIndex(std::max(0, m_head->findData(want)));
    }
    m_recipe->clear();
    for (size_t i = 0; i < m_db.size(); ++i) {
        const wire::Recipe &r = m_db[i];
        if (match(r) && r.head() == m_head->currentData().toInt()) m_recipe->addItem(r.label(), int(i));
    }
    m_loading = false;
}

void ContourDialog::applyRecipe() {
    if (!m_recipe->currentData().isValid()) return;
    wire::applyRecipe(m_db[size_t(m_recipe->currentData().toInt())], m_s);
    fillPasses();
    refresh();
}

// ============================================================================
// Kontur listesi
// ============================================================================
ContourTree::ContourTree(QWidget *parent) : QTreeWidget(parent) {
    setColumnCount(2);
    setHeaderLabels({QStringLiteral("Kontur"), QStringLiteral("Ayar")});
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setExpandsOnDoubleClick(false);
    setIndentation(18);
    setToolTip(QStringLiteral("Çift tıkla: konturun kendi ayarı"));
    connect(this, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        std::vector<int> v = selected();
        const std::vector<int> own = itemsOf(it);
        if (own.empty()) return;
        if (std::find(v.begin(), v.end(), own.front()) == v.end()) v = own;
        if (onOpen) onOpen(v);
    });
    connect(this, &QTreeWidget::itemSelectionChanged, this, [this] { if (!m_filling && onSelect) onSelect(selected()); });
}

std::vector<int> ContourTree::itemsOf(const QTreeWidgetItem *it) const {
    std::vector<int> v;
    for (const QVariant &q : it->data(0, kItem).toList()) v.push_back(q.toInt());
    return v;
}

std::vector<int> ContourTree::selected() const {
    std::vector<int> v;
    for (const QTreeWidgetItem *it : selectedItems())
        for (int i : itemsOf(it))
            if (std::find(v.begin(), v.end(), i) == v.end()) v.push_back(i);
    std::sort(v.begin(), v.end());
    return v;
}

void ContourTree::selectItem(int item) {
    clearSelection();
    for (int i = 0; i < topLevelItemCount(); ++i) {
        const std::vector<int> v = itemsOf(topLevelItem(i));
        if (std::find(v.begin(), v.end(), item) == v.end()) continue;
        setCurrentItem(topLevelItem(i));
        scrollToItem(topLevelItem(i));
        return;
    }
}

void ContourTree::fill(const Drawing2D &d, const std::vector<int> &items, const wire::Settings &s) {
    const std::vector<int> keep = selected();
    m_filling = true;
    clear();
    const std::vector<QString> names = contourNames(d);
    // Aynı çapta ve aynı ayardaki delikler tek satır
    std::vector<std::vector<int>> rows;
    std::map<QString, size_t> holes;
    for (int i : items) {
        const Polyline2D &p = d.items[size_t(i)];
        if (p.isCircle) {
            const auto own = s.own.find(i);
            const QString key = contourSize(p) + (own == s.own.end() ? QString() : QString::fromUtf8(QJsonDocument(wire::contourToJson(own->second)).toJson(QJsonDocument::Compact)));
            if (const auto it = holes.find(key); it != holes.end()) { rows[it->second].push_back(i); continue; }
            holes[key] = rows.size();
        }
        rows.push_back({i});
    }
    QFont bold = font();
    bold.setBold(true);
    for (const std::vector<int> &r : rows) {
        const Polyline2D &p = d.items[size_t(r.front())];
        const wire::Settings c = wire::settingsFor(s, r.front());
        const bool own = s.own.count(r.front()) > 0, open = !p.closed && !p.isCircle;
        const bool noCore = p.isCircle && c.kind == wire::CutKind::Die && c.noCore && c.axes != wire::Axes::Step && p.diameter <= c.noCoreMaxDia + 1e-9;
        bool run = true;
        for (size_t k = 1; k < r.size(); ++k) run = run && r[k] == r[k - 1] + 1;
        QString name = names[size_t(r.front())];
        if (r.size() > 1) name += (run ? QStringLiteral(" - ") : QStringLiteral(" … ")) + names[size_t(r.back())];
        QString what = open ? (c.openSide == 0 ? QStringLiteral("çizgi üstü") : c.openSide == 1 ? QStringLiteral("tel solda") : QStringLiteral("tel sağda"))
                       : c.kind == wire::CutKind::OnLine ? QStringLiteral("çizgi üstü")
                       : noCore ? QStringLiteral("pulsuz")
                       : c.axes == wire::Axes::Taper ? QStringLiteral("konik %1°").arg(c.taperAngle, 0, 'g', 4)
                       : c.axes == wire::Axes::Step ? QStringLiteral("ağız %1 mm").arg(c.landLen, 0, 'g', 4)
                       : c.axes == wire::Axes::Xyuv && !p.upper.empty() ? QStringLiteral("4 eksen") : c.kind == wire::CutKind::Punch ? QStringLiteral("erkek") : QStringLiteral("dişi");
        if (own) what += QStringLiteral(" · özel");
        auto *top = new QTreeWidgetItem(this, {QStringLiteral("%1 · %2").arg(name, contourSize(p)), what});
        QVariantList ids;
        for (int i : r) ids << i;
        top->setData(0, kItem, ids);
        top->setFont(0, bold);
        top->setIcon(0, dot(contourColor(p, c)));
        const auto child = [&](const QString &t, const QString &v) {
            auto *it = new QTreeWidgetItem(top, {t, v});
            it->setData(0, kItem, ids);
            it->setForeground(1, currentTheme().ribbon.dim);
        };
        const bool comp = open ? c.openSide > 0 : c.kind != wire::CutKind::OnLine;
        const bool tab = c.tabs && comp && !open && !noCore && c.axes < wire::Axes::Xyuv;
        const auto off = [&](double v) { return comp ? QStringLiteral("ofset %1").arg(v + s.offAdjust, 0, 'f', 3) : QStringLiteral("ofsetsiz"); };
        if (noCore) child(QStringLiteral("Göbek bırakmadan boşalt"), QString());
        child(tab ? QStringLiteral("Kaba, tutma bağı %1 mm").arg(c.tabLen, 0, 'g', 4) : QStringLiteral("Kaba"), off(c.offCut));
        if (tab) child(QStringLiteral("Göbeği ayır"), c.stopForCore ? QStringLiteral("M00") : QString());
        for (size_t k = 0; comp && k < c.skims.size(); ++k) child(QStringLiteral("İnce %1").arg(k + 1), off(c.skims[k].off));
        top->setExpanded(rows.size() <= 12);
        if (std::any_of(r.begin(), r.end(), [&](int i) { return std::find(keep.begin(), keep.end(), i) != keep.end(); })) top->setSelected(true);
    }
    m_filling = false;
}

// ============================================================================
// Paso sırası
// ============================================================================
namespace {
struct Row {
    int item = -1, phase = 0;
    double min = 0;
    int first = 0, last = 0;
    bool body = false, tab = false, noCore = false;
};
std::vector<Row> rowsOf(const std::vector<wire::Cut> &cuts, const wire::Program &pr, bool byPhase) {
    std::vector<Row> out;
    for (size_t i = 0; i < pr.runs.size(); ++i) {
        const wire::Run &r = pr.runs[i];
        const wire::Cut &c = cuts[size_t(r.cut)];
        const int ph = byPhase || pr.day > 0 ? r.phase : 0;
        if (out.empty() || out.back().item != c.item || out.back().phase != ph) out.push_back({c.item, ph, 0, r.pass, r.pass, false, false, false});
        Row &q = out.back();
        q.min += i < pr.minutes.size() ? pr.minutes[i] : 0;
        q.last = std::max(q.last, r.pass);
        q.body |= !r.plain && !r.tab && !r.release && !c.open;
        q.tab |= r.tab;
        q.noCore |= !c.rough.empty();
    }
    return out;
}
QString rowText(const Row &r) {
    if (r.tab) return QStringLiteral("bağı kes");
    QString t = r.noCore ? QStringLiteral("pulsuz") : r.first == 1 ? QStringLiteral("kaba") : QString();
    if (r.body && r.first == 1) t += QStringLiteral(", bağlı");
    const int skims = r.last - std::max(1, r.first - 1);
    if (skims > 0) t += (t.isEmpty() ? QString() : QStringLiteral(" + ")) + (skims == 1 ? QStringLiteral("ince") : QStringLiteral("%1 ince").arg(skims));
    return t;
}
}  // namespace

OrderPanel::OrderPanel(QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    for (int k = 0; k < 3; ++k) {
        m_head[k] = new QLabel;
        m_head[k]->setTextFormat(Qt::RichText);
        m_list[k] = new QListWidget;
        m_list[k]->setItemDelegate(new RowDelegate(m_list[k]));
        m_list[k]->setDragDropMode(QAbstractItemView::InternalMove);
        m_list[k]->setDefaultDropAction(Qt::MoveAction);
        m_list[k]->setFrameShape(QFrame::NoFrame);
        m_list[k]->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        v->addWidget(m_head[k]);
        v->addWidget(m_list[k]);
        connect(m_list[k]->model(), &QAbstractItemModel::rowsMoved, this, [this, k] {
            std::vector<int> items;
            for (int i = 0; i < m_list[k]->count(); ++i) items.push_back(m_list[k]->item(i)->data(kItem).toInt());
            // liste kendi taşımasını bitirsin, sonra yeniden doldurulur
            QMetaObject::invokeMethod(this, [this, k, items] { if (onOrder) onOrder(k, items); }, Qt::QueuedConnection);
        });
        connect(m_list[k], &QListWidget::currentItemChanged, this, [this](QListWidgetItem *it) { if (it && !m_filling && onSelect) onSelect(it->data(kItem).toInt()); });
    }
}

void OrderPanel::fill(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const wire::Settings &s, const wire::Program &pr) {
    m_filling = true;
    const bool phases = s.sequence == wire::Sequence::Phases;
    const std::vector<Row> rows = rowsOf(cuts, pr, phases);
    const std::vector<QString> names = contourNames(d);
    const QString heads[3] = {phases || pr.day > 0 ? QStringLiteral("1. Gece: kabalar") : QStringLiteral("Kontur kontur"),
                              phases ? QStringLiteral("2. Başında: göbekleri ayır") : QStringLiteral("2. Başında: bağlar"), QStringLiteral("3. İnce pasolar")};
    const QColor cols[3] = {kBlue, kYellow, kGreen};
    for (int k = 0; k < 3; ++k) {
        m_list[k]->clear();
        double min = 0;
        for (const Row &r : rows) {
            if (r.phase != k) continue;
            min += r.min;
            auto *it = new QListWidgetItem(QStringLiteral("%1 · %2").arg(r.item >= 0 && size_t(r.item) < names.size() ? names[size_t(r.item)] : QStringLiteral("?"), rowText(r)), m_list[k]);
            it->setData(kItem, r.item);
            it->setData(kRight, minutesText(r.min));
        }
        const int n = m_list[k]->count();
        m_head[k]->setVisible(n > 0);
        m_list[k]->setVisible(n > 0);
        // Bağlı gece sırasında aşama içinde elle sıra yok: konturların sırası kullanılır
        m_list[k]->setDragEnabled(phases || k == 0);
        m_head[k]->setStyleSheet(QStringLiteral("QLabel{background:%1;border-left:6px solid %2;padding:8px 10px;}").arg(currentTheme().ribbon.field.name(), cols[k].name()));
        m_head[k]->setText(QStringLiteral("<table width='100%'><tr><td><b>%1</b></td><td align='right' style='color:%2'>%3</td></tr></table>").arg(heads[k], currentTheme().ribbon.dim.name(), minutesText(min)));
        static_cast<QVBoxLayout *>(layout())->setStretchFactor(m_list[k], std::max(1, n));
    }
    m_filling = false;
}

Timeline::Timeline(QWidget *parent) : QWidget(parent) {
    setFixedHeight(84);
    setMouseTracking(true);
}

void Timeline::set(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const wire::Settings &s, const wire::Program &pr) {
    m_parts.clear();
    const bool phases = s.sequence == wire::Sequence::Phases;
    const std::vector<QString> names = contourNames(d);
    double total = 0, attend = 0;
    const QColor cols[3] = {kBlue, kYellow, kGreen};
    for (const Row &r : rowsOf(cuts, pr, phases)) {
        const QString n = r.item >= 0 && size_t(r.item) < names.size() ? names[size_t(r.item)] : QString();
        m_parts.push_back({n, QStringLiteral("%1 · %2, %3").arg(n, rowText(r), minutesText(r.min)), r.min, r.noCore ? kPurple : cols[r.phase]});
        total += r.min;
        if (r.phase == 1) attend += r.min;
    }
    m_title = QStringLiteral("toplam yaklaşık %1").arg(minutesText(total));
    if (attend > 0) m_title += QStringLiteral(", sarı bölümde (%1) başında olman gerekir").arg(minutesText(attend));
    update();
}

void Timeline::paintEvent(QPaintEvent *) {
    QPainter g(this);
    g.setRenderHint(QPainter::Antialiasing);
    const RibbonColors &c = currentTheme().ribbon;
    QFont b = font();
    b.setBold(true);
    g.setFont(b);
    g.setPen(c.text);
    const QString head = QStringLiteral("Zaman çizelgesi");
    g.drawText(QPointF(2, 20), head);
    const double hx = QFontMetricsF(b).horizontalAdvance(head) + 12;
    g.setFont(font());
    g.setPen(c.dim);
    g.drawText(QPointF(hx, 20), m_title);
    m_rects.clear();
    double total = 0;
    for (const Part &p : m_parts) total += p.min;
    if (total <= 0) return;
    // Kısa işler de görünsün: her parçanın en az 3 piksel yeri var
    const double gap = m_parts.size() > 60 ? 0 : 2, room = width() - gap * double(m_parts.size() - 1), least = std::min(3.0, room / double(m_parts.size()));
    const double k = std::max(0.0, room - least * double(m_parts.size())) / total;
    double x = 0;
    g.setFont(b);
    for (const Part &p : m_parts) {
        const QRectF r(x, 32, least + p.min * k, 40);
        m_rects.push_back(r);
        g.setPen(Qt::NoPen);
        g.setBrush(p.color);
        g.drawRoundedRect(r, std::min(4.0, r.width() / 3), 4);
        if (QFontMetricsF(b).horizontalAdvance(p.text) + 6 < r.width()) {
            g.setPen(p.color == kYellow ? QColor(0x1B, 0x27, 0x33) : QColor(Qt::white));
            g.drawText(r, Qt::AlignCenter, p.text);
        }
        x += r.width() + gap;
    }
}

bool Timeline::event(QEvent *e) {
    if (e->type() == QEvent::ToolTip) {
        auto *h = static_cast<QHelpEvent *>(e);
        for (size_t i = 0; i < m_rects.size(); ++i)
            if (m_rects[i].contains(h->pos())) {
                QToolTip::showText(h->globalPos(), m_parts[i].tip, this);
                return true;
            }
        QToolTip::hideText();
        return true;
    }
    return QWidget::event(e);
}

// ============================================================================
// Başlangıç delikleri
// ============================================================================
DrawnStarts drawnStarts(const Drawing2D &d, const std::vector<int> &items, const std::function<wire::CutKind(int)> &kindOf, double maxDia) {
    DrawnStarts out;
    const int n = int(d.items.size());
    const auto closed = [&](int i) { return (d.items[size_t(i)].closed || d.items[size_t(i)].isCircle) && d.items[size_t(i)].pts.size() >= 3; };
    const auto small = [&](int i) { return d.items[size_t(i)].isCircle && d.items[size_t(i)].diameter <= maxDia + 0.005; };
    const auto cut = [&](int i) { return std::find(items.begin(), items.end(), i) != items.end(); };
    const auto area = [&](int i) { return std::fabs(d.items[size_t(i)].signedArea()); };
    // Noktayı çevreleyen en küçük kontur; üst üste çizilmişse kesilecek olan
    const auto around = [&](QPointF p, int self) {
        int best = -1;
        for (int j = 0; j < n; ++j) {
            if (j == self || !closed(j) || small(j) || (self >= 0 && area(j) <= area(self) + 0.05) || !insidePoly(d.items[size_t(j)].pts, p)) continue;
            const double da = best < 0 ? -1 : area(j) - area(best);
            if (da < -0.05 || (da < 0.05 && cut(j) && !cut(best))) best = j;
        }
        return best;
    };
    struct Hole { QPointF at; double dia; int parent; std::vector<int> ids; };
    std::vector<Hole> holes;
    for (int i = 0; i < n; ++i) {
        if (!small(i)) continue;
        const Polyline2D &p = d.items[size_t(i)];
        const auto it = std::find_if(holes.begin(), holes.end(), [&](const Hole &h) { return std::hypot(h.at.x() - p.center.x(), h.at.y() - p.center.y()) < 0.01; });
        if (it != holes.end()) it->ids.push_back(i);
        else holes.push_back({p.center, p.diameter, around(p.center, -1), {i}});
    }
    if (holes.empty()) return out;
    const auto take = [&](int item, const Hole &h) {
        out.starts[item] = h.at;
        out.circles.insert(h.ids.begin(), h.ids.end());
        out.dia = std::max(out.dia, h.dia);
    };
    std::map<int, std::pair<double, const Hole *>> beside;
    for (int i : items) {
        if (i < 0 || i >= n || !closed(i) || small(i) || kindOf(i) == wire::CutKind::Punch) continue;
        std::vector<const Hole *> in;
        for (const Hole &h : holes)
            if (h.parent == i) in.push_back(&h);
        if (in.empty()) continue;
        bool plate = false;  // içinde başka şekil de var: matris değil plaka
        for (int j = 0; j < n && !plate; ++j) plate = j != i && closed(j) && !small(j) && area(j) < area(i) - 0.05 && insidePoly(d.items[size_t(i)].pts, d.items[size_t(j)].pts.front());
        if (plate) continue;
        if (in.size() == 1) take(i, *in[0]);
        else ++out.crowded;
    }
    for (const Hole &h : holes) {
        int best = -1;
        double bd = 25;  // daha uzaktaki delik zımbanın değildir
        for (int i = 0; i < n; ++i) {
            if (!closed(i) || small(i) || i == h.parent) continue;
            const std::vector<QPointF> &v = d.items[size_t(i)].pts;
            double dist = 1e18;
            for (size_t k = 0, j = v.size() - 1; k < v.size(); j = k++) {
                const QPointF ab = v[k] - v[j];
                const double l2 = QPointF::dotProduct(ab, ab), t = l2 > 0 ? std::clamp(QPointF::dotProduct(h.at - v[j], ab) / l2, 0.0, 1.0) : 0;
                const QPointF q = v[j] + ab * t - h.at;
                dist = std::min(dist, std::hypot(q.x(), q.y()));
            }
            if (dist < bd - 0.001 || (best >= 0 && dist < bd + 0.001 && cut(i) && !cut(best))) bd = dist, best = i;
        }
        if (best < 0 || !cut(best) || kindOf(best) != wire::CutKind::Punch || around(d.items[size_t(best)].pts.front(), best) != h.parent) continue;
        const auto it = beside.find(best);
        if (it == beside.end() || bd < it->second.first) beside[best] = {bd, &h};
    }
    for (const auto &[i, b] : beside) take(i, *b.second);
    return out;
}

std::map<int, QPointF> findStartHoles(const Drawing2D &d, const std::vector<int> &items, double *dia) {
    std::map<int, QPointF> out;
    for (int i : items) {
        const Polyline2D &p = d.items[size_t(i)];
        if (!(p.closed || p.isCircle) || p.pts.size() < 3) continue;
        QPointF a, b;
        p.bounds(a, b);
        const double size = std::min(b.x() - a.x(), b.y() - a.y());
        double best = 1e18;
        for (size_t j = 0; j < d.items.size(); ++j) {
            const Polyline2D &h = d.items[j];
            // Tel deliği: kesilmeyen, 6 mm'den ve konturun yarısından küçük daire
            if (int(j) == i || !h.isCircle || h.diameter > 6.01 || h.diameter > 0.5 * size || h.diameter >= best) continue;
            if (std::find(items.begin(), items.end(), int(j)) != items.end() || !insidePoly(p.pts, h.center)) continue;
            best = h.diameter;
            out[i] = h.center;
            if (dia) *dia = h.diameter;
        }
    }
    return out;
}

QString holesDxf(const std::vector<QPointF> &at, double dia) {
    QString s = QStringLiteral("0\nSECTION\n2\nENTITIES\n");
    for (const QPointF &p : at)
        s += QStringLiteral("0\nCIRCLE\n8\nBASLANGIC_DELIGI\n10\n%1\n20\n%2\n30\n0.0\n40\n%3\n").arg(p.x(), 0, 'f', 5).arg(p.y(), 0, 'f', 5).arg(dia / 2, 0, 'f', 5);
    return s + QStringLiteral("0\nENDSEC\n0\nEOF\n");
}

HolesDialog::HolesDialog(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const std::map<int, QPointF> &starts, double dia, QWidget *parent)
    : QDialog(parent), m_d(d), m_starts(starts), m_names(contourNames(d)) {
    for (const wire::Cut &c : cuts)
        if (!c.cont) m_cuts.push_back(c);
    setWindowTitle(QStringLiteral("Başlangıç Delikleri"));
    resize(560, 520);
    auto *v = new QVBoxLayout(this);
    m_table = new QTableWidget(0, 4);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Kontur"), QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Yer")});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    v->addWidget(m_table, 1);
    auto *f = new QHBoxLayout;
    m_dia = spin(0.1, 20, 2, 0.1, dia, QStringLiteral(" mm"));
    f->addWidget(new QLabel(QStringLiteral("Delik çapı")));
    f->addWidget(m_dia);
    f->addStretch();
    auto *find = new QPushButton(QStringLiteral("Çizimden tanı")), *reset = new QPushButton(QStringLiteral("Otomatik yerler")), *out = new QPushButton(QStringLiteral("Delik listesi kaydet…"));
    find->setToolTip(QStringLiteral("Kesilmeyen küçük daireler, içinde bulundukları konturun başlangıç deliği olur."));
    for (QPushButton *b : {find, reset, out}) b->setAutoDefault(false), f->addWidget(b);
    v->addLayout(f);
    m_note = new QLabel(QStringLiteral("X ve Y yazarak yeri değiştir. Koordinatlar X0 Y0 noktasına göredir."));
    m_note->setWordWrap(true);
    v->addWidget(m_note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    connect(find, &QPushButton::clicked, this, [this] { detect(); });
    connect(out, &QPushButton::clicked, this, [this] { save(); });
    connect(reset, &QPushButton::clicked, this, [this] {
        m_starts.clear();
        fill();
        m_note->setText(QStringLiteral("Elle verilen yerler silindi. Otomatik yerler Tamam'dan sonra hesaplanır."));
    });
    connect(m_table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *it) {
        if (m_filling || it->column() < 1 || it->column() > 2) return;
        const size_t r = size_t(it->row());
        QPointF p = m_starts.count(m_cuts[r].item) ? m_starts[m_cuts[r].item] : m_cuts[r].start;
        bool ok = false;
        const double val = QLocale::c().toDouble(it->text().replace(QLatin1Char(','), QLatin1Char('.')), &ok);
        if (ok) (it->column() == 1 ? p.rx() : p.ry()) = val, m_starts[m_cuts[r].item] = p;
        fill();
    });
    fill();
}

double HolesDialog::diameter() const { return m_dia->value(); }

void HolesDialog::fill() {
    m_filling = true;
    m_table->setRowCount(int(m_cuts.size()));
    for (size_t r = 0; r < m_cuts.size(); ++r) {
        const auto it = m_starts.find(m_cuts[r].item);
        const QPointF p = it != m_starts.end() ? it->second : m_cuts[r].start;
        const QString t[4] = {m_names[size_t(m_cuts[r].item)], QString::number(p.x(), 'f', 3), QString::number(p.y(), 'f', 3), it != m_starts.end() ? QStringLiteral("elle") : QStringLiteral("otomatik")};
        for (int c = 0; c < 4; ++c) {
            auto *q = new QTableWidgetItem(t[c]);
            if (c == 0 || c == 3) q->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            m_table->setItem(int(r), c, q);
        }
    }
    m_filling = false;
}

void HolesDialog::detect() {
    std::vector<int> items;
    for (const wire::Cut &c : m_cuts) items.push_back(c.item);
    double dia = 0;
    const std::map<int, QPointF> found = findStartHoles(m_d, items, &dia);
    for (const auto &[i, p] : found) m_starts[i] = p;
    if (dia > 0) m_dia->setValue(dia);
    fill();
    m_note->setText(found.empty() ? QStringLiteral("Kesilen konturların içinde küçük daire bulunamadı. Daire kesilecekler arasında işaretliyse Unsurlar adımından işaretini kaldır.")
                                  : QStringLiteral("%1 konturun başlangıç deliği çizimden alındı.").arg(found.size()));
}

void HolesDialog::save() {
    QSettings q;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Delik listesi"), q.value(QStringLiteral("wire/dir")).toString() + QStringLiteral("/baslangic-delikleri.dxf"),
                                                      QStringLiteral("DXF çizimi (*.dxf);;Excel listesi (*.csv)"));
    if (path.isEmpty()) return;
    std::vector<QPointF> at;
    QString csv = QStringLiteral("Kontur;X;Y;Cap\r\n");
    for (const wire::Cut &c : m_cuts) {
        const auto it = m_starts.find(c.item);
        at.push_back(it != m_starts.end() ? it->second : c.start);
        const auto n = [](double v) { return QString::number(v, 'f', 3).replace(QLatin1Char('.'), QLatin1Char(',')); };
        csv += QStringLiteral("%1;%2;%3;%4\r\n").arg(m_names[size_t(c.item)], n(at.back().x()), n(at.back().y()), n(m_dia->value()));
    }
    QString err;
    const bool list = path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive);
    if (!safefile::write(path, (list ? csv : holesDxf(at, m_dia->value())).toUtf8(), &err)) QMessageBox::warning(this, windowTitle(), err);
    else m_note->setText(QStringLiteral("Kaydedildi: %1").arg(path));
}

}  // namespace wireui
