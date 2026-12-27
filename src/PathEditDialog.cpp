#include "PathEditDialog.h"
#include "DialogUndo.h"
#include "Art.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <set>

using pathedit::Edit;

PathEditDialog::PathEditDialog(const Operation &op, double toolDia, double stockTop, const QVector3D &origin, const Bounds &area, std::function<bool(Toolpath &)> raw, QWidget *parent)
    : QDialog(parent, Qt::Tool), m_path(op.path), m_stockTop(stockTop), m_reach(toolDia + 1), m_origin(origin), m_raw(std::move(raw)) {
    setWindowTitle(QStringLiteral("Yolu Düzelt · %1").arg(op.name));
    setWindowIcon(art::line(QStringLiteral("scissors")));
    setAttribute(Qt::WA_DeleteOnClose);
    // Eski düzeltmeler ancak bu yola uygulanmışsa sürer; uygulanmadıysa baştan başlanır
    m_edits = pathedit::fromText(op.p.pathEdits, &m_key);
    const bool applied = std::any_of(op.path.notes.begin(), op.path.notes.end(), [](const QString &n) { return n.startsWith(QStringLiteral("Yol elle duzeltildi")); });
    if (!applied) {
        m_edits.clear();
        m_key = pathedit::key(op.path);
    }
    auto *v = new QVBoxLayout(this);
    auto *head = new QLabel(QStringLiteral("3B görünümde yola ya da listeden pasoya tıklayın. Ctrl ile birden çok seçilir."));
    head->setWordWrap(true);
    v->addWidget(head);
    m_table = new QTableWidget(0, 3);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Paso"), QStringLiteral("Uzunluk (mm)"), QStringLiteral("Z (G54)")});
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setMinimumHeight(170);
    v->addWidget(m_table, 1);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { refreshInfo(); emit changed(); });

    auto *row = new QHBoxLayout;
    m_delete = new QPushButton(QStringLiteral("Seçili pasoyu sil"));
    m_delete->setObjectName(QStringLiteral("deletePass"));
    m_split = new QPushButton(QStringLiteral("Tıklanan yerden böl"));
    m_split->setCheckable(true);
    m_split->setToolTip(QStringLiteral("Açıkken yola tıklayınca paso orada ikiye ayrılır; istemediğiniz yarıyı silin"));
    row->addWidget(m_delete);
    row->addWidget(m_split);
    v->addLayout(row);
    connect(m_delete, &QPushButton::clicked, this, [this] {
        Edit e;
        e.kind = Edit::Delete;
        e.passes = selection();
        if (!e.passes.empty()) run(e);
    });

    auto spin = [](double lo, double hi, double val, int dec, const QString &suf) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setSuffix(suf);
        s->setValue(val);
        return s;
    };
    const QString mm = QStringLiteral(" mm");
    auto *crop = new QGroupBox(QStringLiteral("Kutuyla kırp (G54)"));
    auto *g = new QGridLayout(crop);
    const char *axis[3] = {"X", "Y", "Z"};
    for (int a = 0; a < 3; ++a) {
        const double lo = std::floor(double(area.min[a] - origin[a]) - 1), hi = std::ceil(double(area.max[a] - origin[a]) + 1);
        g->addWidget(new QLabel(QString::fromLatin1(axis[a])), a, 0);
        g->addWidget(m_box[2 * a] = spin(-5000, 5000, lo, 2, mm), a, 1);
        g->addWidget(new QLabel(QStringLiteral("→")), a, 2);
        g->addWidget(m_box[2 * a + 1] = spin(-5000, 5000, hi, 2, mm), a, 3);
    }
    m_side = new QComboBox;
    m_side->addItems({QStringLiteral("Dışını sil"), QStringLiteral("İçini sil")});
    auto *doCrop = new QPushButton(QStringLiteral("Kırp"));
    g->addWidget(m_side, 3, 1);
    g->addWidget(doCrop, 3, 3);
    g->setColumnStretch(1, 1);
    g->setColumnStretch(3, 1);
    v->addWidget(crop);
    connect(doCrop, &QPushButton::clicked, this, [this] {
        Edit e;
        e.kind = Edit::Crop;
        e.passes = selection();
        for (int a = 0; a < 3; ++a) {
            e.v[2 * a] = std::min(m_box[2 * a]->value(), m_box[2 * a + 1]->value()) + m_origin[a];
            e.v[2 * a + 1] = std::max(m_box[2 * a]->value(), m_box[2 * a + 1]->value()) + m_origin[a];
        }
        e.keepInside = m_side->currentIndex() == 0;
        run(e);
    });

    auto *more = new QGridLayout;
    m_height = spin(-500, 500, 2, 1, mm);
    m_height->setToolTip(QStringLiteral("Pasodan önceki boştaki geçiş, kütük üstünden bu kadar yukarıdan yapılır. Eksi değer kütüğün içidir"));
    m_feed = spin(5, 300, 70, 0, QStringLiteral(" %"));
    auto *doH = new QPushButton(QStringLiteral("Uygula")), *doF = new QPushButton(QStringLiteral("Uygula"));
    more->addWidget(new QLabel(QStringLiteral("Geçiş yüksekliği")), 0, 0);
    more->addWidget(m_height, 0, 1);
    more->addWidget(doH, 0, 2);
    more->addWidget(new QLabel(QStringLiteral("Kesme ilerlemesi")), 1, 0);
    more->addWidget(m_feed, 1, 1);
    more->addWidget(doF, 1, 2);
    more->setColumnStretch(1, 1);
    v->addLayout(more);
    connect(doH, &QPushButton::clicked, this, [this] {
        Edit e;
        e.kind = Edit::Retract;
        e.passes = selection();
        e.v[0] = m_stockTop + m_height->value();
        run(e);
    });
    connect(doF, &QPushButton::clicked, this, [this] {
        Edit e;
        e.kind = Edit::Feed;
        e.passes = selection();
        e.v[0] = m_feed->value();
        run(e);
    });

    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextFormat(Qt::RichText);
    m_info->setMinimumHeight(64);
    m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    v->addWidget(m_info);
    auto *bottom = new QHBoxLayout;
    m_undo = new QPushButton(QStringLiteral("Geri al"));
    m_reset = new QPushButton(QStringLiteral("İlk haline dön"));
    bottom->addWidget(m_undo);
    bottom->addWidget(m_reset);
    bottom->addStretch(1);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Vazgeç"));
    bottom->addWidget(bb);
    v->addLayout(bottom);
    connect(m_undo, &QPushButton::clicked, this, [this] { dialogundo::undo(this); });
    connect(m_reset, &QPushButton::clicked, this, [this] { reset(); });
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(430, 640);
    m_table->setProperty("fcKept", true);
    dialogundo::addExtra(this, {[this] { return edits().toUtf8() + pathedit::key(m_path); }, [this] { return std::make_shared<const State>(State{m_path, m_edits, m_key}); },
                                [this](const void *p) {
                                    const State &s = *static_cast<const State *>(p);
                                    m_path = s.path;
                                    m_edits = s.edits;
                                    m_key = s.key;
                                    fill();
                                    QMetaObject::invokeMethod(this, [this] { refreshInfo(); }, Qt::QueuedConnection);  // düğme: adım yazıldıktan sonra
                                }});
    dialogundo::settle(this);
    fill();
}

std::vector<int> PathEditDialog::selection() const {
    std::set<int> rows;
    for (const QModelIndex &i : m_table->selectionModel()->selectedRows()) rows.insert(i.row());
    return {rows.begin(), rows.end()};
}

std::vector<char> PathEditDialog::selectedMoves() const {
    std::vector<char> on(m_path.moves.size(), 0);
    for (int k : selection())
        for (size_t i = m_passes[size_t(k)].from; i <= m_passes[size_t(k)].to; ++i) on[i] = 1;
    return on;
}

void PathEditDialog::selectPasses(const std::vector<int> &list) {
    const QSignalBlocker block(m_table);
    m_table->clearSelection();
    for (int k : list)
        if (k >= 0 && k < m_table->rowCount())
            m_table->selectionModel()->select(m_table->model()->index(k, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    if (!list.empty() && list.back() < m_table->rowCount()) m_table->scrollToItem(m_table->item(list.back(), 0));
    refreshInfo();
    emit changed();
}

void PathEditDialog::fill() {
    m_passes = pathedit::passes(m_path);
    {
        const QSignalBlocker block(m_table);
        m_table->clearSelection();
        m_table->setRowCount(int(m_passes.size()));
        for (int k = 0; k < int(m_passes.size()); ++k) {
            const pathedit::Pass &p = m_passes[size_t(k)];
            const double z0 = p.zMin - m_origin.z(), z1 = p.zMax - m_origin.z();
            const QString z = z1 - z0 < 0.005 ? QString::number(z0, 'f', 2) : QStringLiteral("%1 … %2").arg(z0, 0, 'f', 2).arg(z1, 0, 'f', 2);
            const QString cells[3] = {QString::number(k + 1), QString::number(p.length, 'f', 1), z};
            for (int c = 0; c < 3; ++c) {
                auto *it = new QTableWidgetItem(cells[c]);
                it->setTextAlignment(Qt::AlignCenter);
                m_table->setItem(k, c, it);
            }
        }
    }
    refreshInfo();
    emit changed();
}

void PathEditDialog::refreshInfo() {
    const std::vector<int> sel = selection();
    double len = 0, lowest = 1e9;
    for (int k : sel) len += m_passes[size_t(k)].length;
    // Kütük içinden geçen hızlı hareket
    for (size_t i = 1; i < m_path.moves.size(); ++i) {
        const Move &a = m_path.moves[i - 1], &b = m_path.moves[i];
        if (b.type == Move::Rapid && std::hypot(b.p.x() - a.p.x(), b.p.y() - a.p.y()) > 0.01) lowest = std::min(lowest, double(std::min(a.p.z(), b.p.z())));
    }
    QString t = QStringLiteral("%1 paso, %2 düzeltme.").arg(m_passes.size()).arg(m_edits.size());
    t += sel.empty() ? QStringLiteral(" Seçim yok: kırpma, yükseklik ve ilerleme <b>bütün pasolara</b> uygulanır.")
                     : QStringLiteral(" Seçili: <b>%1 paso, %2 mm</b>.").arg(sel.size()).arg(len, 0, 'f', 1);
    if (std::any_of(m_edits.begin(), m_edits.end(), [](const Edit &e) { return e.kind == Edit::Delete || e.kind == Edit::Crop; }))
        t += QStringLiteral("<br>Silinen yerde malzeme kalır, sonraki pasolar orada daha dolu keser.");
    if (lowest < m_stockTop - 0.01 && !m_edits.empty())
        t += QStringLiteral("<br><span style='color:#c05000'>Kütük üstünün altında hızlı geçiş var. Simülasyonda çarpma olmadığına bakın.</span>");
    m_info->setText(t);
    m_delete->setEnabled(!sel.empty() && sel.size() < m_passes.size());
    m_undo->setEnabled(dialogundo::canUndo(this));
    m_reset->setEnabled(!m_edits.empty());
}

bool PathEditDialog::run(Edit e) {
    if (e.kind == Edit::Delete && e.passes.size() >= m_passes.size()) return false;  // bütün yol silinmez
    e.enterZ = m_stockTop + 1;
    e.reach = m_reach;
    Toolpath next = m_path;
    if (!pathedit::apply(next, e) || next.moves.empty()) {
        m_info->setText(QStringLiteral("<span style='color:#c05000'>Bu ayarla yolda değişen ya da kalan bir şey yok.</span>"));
        return false;
    }
    dialogundo::settle(this);  // önceki hal
    m_path = std::move(next);
    m_edits.push_back(std::move(e));
    dialogundo::settle(this);
    fill();
    return true;
}

void PathEditDialog::reset() {
    Toolpath raw;
    if (!m_raw || !m_raw(raw)) return;
    dialogundo::settle(this);
    m_path = std::move(raw);
    m_edits.clear();
    m_key = pathedit::key(m_path);
    dialogundo::settle(this);
    fill();
}

void PathEditDialog::clicked(const QVector3D &o, const QVector3D &d, double px, bool additive) {
    const pathedit::Hit h = pathedit::pick(m_path, o, d, 10 * px);
    if (h.pass < 0) {
        if (!additive) selectPasses({});
        return;
    }
    if (m_split->isChecked()) {
        Edit e;
        e.kind = Edit::Split;
        e.move = h.move;
        e.v[0] = h.t;
        if (run(e)) {
            m_split->setChecked(false);
            selectPasses({h.pass});
        }
        return;
    }
    std::vector<int> sel = additive ? selection() : std::vector<int>();
    const auto it = std::find(sel.begin(), sel.end(), h.pass);
    if (it != sel.end()) sel.erase(it);
    else sel.push_back(h.pass);
    selectPasses(sel);
}
