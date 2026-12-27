#include "LatheAutoDialog.h"
#include "DialogUndo.h"
#include "LatheDialogs.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <set>

using namespace lathe;

namespace {
QTableWidget *makeTable(const QStringList &heads, int stretch) {
    auto *t = new QTableWidget(0, int(heads.size()));
    t->setHorizontalHeaderLabels(heads);
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setAlternatingRowColors(true);
    t->setWordWrap(true);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    return t;
}
QTableWidgetItem *cell(const QString &s) {
    auto *i = new QTableWidgetItem(s);
    i->setToolTip(s);
    return i;
}
}  // namespace

LatheAutoDialog::LatheAutoDialog(const AutoRules &rules, Planner planner, const std::map<int, QString> &usedNumbers, int existingOps, QWidget *parent)
    : QDialog(parent), m_rules(rules), m_planner(std::move(planner)), m_used(usedNumbers) {
    setWindowTitle(QStringLiteral("Unsur İşle: otomatik programlama"));
    auto *lay = new QVBoxLayout(this);
    auto *mid = new QHBoxLayout;
    lay->addLayout(mid, 1);

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(150);
    connect(m_timer, &QTimer::timeout, this, &LatheAutoDialog::replan);

    // ---- kurallar
    auto *box = new QGroupBox(QStringLiteral("Kurallar"));
    auto *form = new QFormLayout(box);
    auto check = [&](const QString &text, bool &v, const QString &tip = QString()) {
        auto *c = new QCheckBox(text);
        c->setChecked(v);
        c->setToolTip(tip);
        connect(c, &QCheckBox::toggled, this, [this, &v](bool on) { v = on; m_timer->start(); });
        form->addRow(c);
    };
    auto num = [&](const QString &text, double &v, double lo, double hi, const QString &suffix, const QString &tip) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(2);
        s->setSingleStep(0.1);
        s->setValue(v);
        s->setSuffix(suffix);
        s->setToolTip(tip);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, &v](double x) { v = x; m_timer->start(); });
        form->addRow(text, s);
    };
    check(QStringLiteral("Alın"), m_rules.face);
    check(QStringLiteral("Eksen deliği"), m_rules.drill);
    check(QStringLiteral("Delikten önce punta"), m_rules.spot);
    check(QStringLiteral("Kaba"), m_rules.rough);
    check(QStringLiteral("Bitirme"), m_rules.finish);
    check(QStringLiteral("Kanallar"), m_rules.groove);
    check(QStringLiteral("Dişler"), m_rules.thread, QStringLiteral("Modelde diş geometrisi yoktur, çaptan tahmin edilir. Listeye işaretsiz gelir"));
    check(QStringLiteral("C ekseni delikleri"), m_rules.cHoles);
    check(QStringLiteral("Kılavuz"), m_rules.tapHoles, QStringLiteral("Diş altı çapındaki deliklere kılavuz önerir. Listeye işaretsiz gelir"));
    check(QStringLiteral("C ekseni freze"), m_rules.cMill);
    check(QStringLiteral("Kesme"), m_rules.part, QStringLiteral("Çubuk parçadan uzunsa parça arkasından kesilir"));
    check(QStringLiteral("Önce programdaki takımlar"), m_rules.programFirst);
    num(QStringLiteral("Kaba payı X (çap)"), m_rules.roughAllowX, 0, 5, QStringLiteral(" mm"), QStringLiteral("Bitirmeye bırakılan pay"));
    num(QStringLiteral("Kaba payı Z"), m_rules.roughAllowZ, 0, 5, QStringLiteral(" mm"), QStringLiteral("Bitirmeye bırakılan pay"));
    num(QStringLiteral("Gagalama sınırı"), m_rules.peckLD, 0.5, 20, QStringLiteral(" x çap"), QStringLiteral("Delik bundan derinse gagalayarak delinir"));
    num(QStringLiteral("Matkap toleransı"), m_rules.drillTol, 0, 1, QStringLiteral(" mm"), QStringLiteral("Depodaki matkap çapı delikten en çok bu kadar farklı olabilir"));
    num(QStringLiteral("Ön delik payı"), m_rules.preDrillGap, 0.2, 10, QStringLiteral(" mm"), QStringLiteral("İçi tornalanacak delikte matkap en az bu kadar küçük seçilir (çapta)"));
    auto *scroll = new QScrollArea;
    scroll->setWidget(box);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFixedWidth(290);
    mid->addWidget(scroll);

    // ---- plan
    auto *right = new QVBoxLayout;
    mid->addLayout(right, 1);
    m_ops = makeTable({QStringLiteral("İşlem"), QStringLiteral("Takım"), QStringLiteral("Nereye"), QStringLiteral("Not")}, 3);
    right->addWidget(m_ops, 3);
    right->addWidget(new QLabel(QStringLiteral("Takımlar")));
    m_tools = makeTable({QStringLiteral("Takım"), QStringLiteral("Nereden"), QStringLiteral("Takım No")}, 0);
    m_tools->setSelectionMode(QAbstractItemView::NoSelection);
    m_tools->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tools->setColumnWidth(2, 110);
    right->addWidget(m_tools, 2);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_note->setTextFormat(Qt::RichText);
    right->addWidget(m_note);
    m_replace = new QCheckBox(QStringLiteral("Programdaki %1 işlemi sil, yerine bunları koy").arg(existingOps));
    m_replace->setVisible(existingOps > 0);
    right->addWidget(m_replace);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = bb->button(QDialogButtonBox::Ok);
    connect(bb, &QDialogButtonBox::accepted, this, &LatheAutoDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    connect(m_ops, &QTableWidget::itemChanged, this, &LatheAutoDialog::refresh);
    resize(1240, 720);
    replan();
    // Kural değişince liste gecikmeli kurulur: işaretler okunmadan önce kurulmuş olsun
    dialogundo::addExtra(this, {[this] {
                                    if (m_timer->isActive()) replan();
                                    return QByteArray();
                                },
                                [] { return std::shared_ptr<const void>(); }, [](const void *) {}});
}

void LatheAutoDialog::replan() {
    m_timer->stop();
    m_plan = m_planner(m_rules);
    const QSignalBlocker b(m_ops);
    m_ops->setRowCount(0);
    auto toolName = [&](int st) {
        for (const Tool &t : m_plan.tools)
            if (t.station == st) return t.name;
        return QString();
    };
    for (const AutoRow &r : m_plan.rows) {
        const int n = m_ops->rowCount();
        m_ops->insertRow(n);
        auto *i = cell(r.op.title());
        i->setIcon(latheOpIcon(r.op.kind, 24));
        i->setFlags(i->flags() | Qt::ItemIsUserCheckable);
        i->setCheckState(r.ok ? Qt::Checked : Qt::Unchecked);
        m_ops->setItem(n, 0, i);
        m_ops->setItem(n, 1, cell(toolName(r.op.p.station)));
        m_ops->setItem(n, 2, cell(r.target));
        m_ops->setItem(n, 3, cell(r.note));
    }
    m_tools->setRowCount(0);
    m_spins.clear();
    for (const Tool &t : m_plan.tools) {
        const bool depot = std::find(m_plan.fromDepot.begin(), m_plan.fromDepot.end(), t.station) != m_plan.fromDepot.end();
        const int n = m_tools->rowCount();
        m_tools->insertRow(n);
        m_tools->setItem(n, 0, cell(t.name));
        m_tools->setItem(n, 1, cell(depot ? QStringLiteral("takım deposu") : QStringLiteral("programda var")));
        auto *s = new QSpinBox;
        s->setRange(1, 99);
        s->setPrefix(QStringLiteral("T"));
        s->setValue(t.station);
        s->setEnabled(depot);
        connect(s, &QSpinBox::valueChanged, this, &LatheAutoDialog::refresh);
        m_tools->setCellWidget(n, 2, s);
        m_spins.push_back({t.station, s});
    }
    m_ops->resizeColumnToContents(2);
    m_ops->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_ops->setColumnWidth(2, std::min(230, m_ops->columnWidth(2)));
    m_ops->resizeRowsToContents();
    refresh();
}

std::vector<int> LatheAutoDialog::selected() const {
    std::vector<int> v;
    for (int i = 0; i < m_ops->rowCount(); ++i)
        if (m_ops->item(i, 0)->checkState() == Qt::Checked) v.push_back(i);
    return v;
}

std::map<int, int> LatheAutoDialog::numbers() const {
    std::map<int, int> m;
    for (const auto &[st, s] : m_spins) m[st] = s->value();
    return m;
}

bool LatheAutoDialog::replaceExisting() const { return !m_replace->isHidden() && m_replace->isChecked(); }

QString LatheAutoDialog::problem() const {
    std::set<int> needed, given;
    for (int i : selected()) needed.insert(m_plan.rows[size_t(i)].op.p.station);
    if (needed.empty()) return QStringLiteral("Eklenecek işlem seçili değil");
    for (const auto &[st, s] : m_spins) {
        if (!needed.count(st)) continue;
        if (!given.insert(s->value()).second) return QStringLiteral("T%1 iki takıma verildi").arg(s->value());
        const auto it = m_used.find(s->value());
        if (s->isEnabled() && it != m_used.end()) return QStringLiteral("T%1 programda dolu: %2").arg(s->value()).arg(it->second.toHtmlEscaped());
    }
    return QString();
}

void LatheAutoDialog::refresh() {
    const QString p = problem();
    QStringList n;
    if (!p.isEmpty()) n << QStringLiteral("<b>%1</b>").arg(p);
    if (!m_plan.missing.isEmpty()) n << QStringLiteral("Depoda uygun takım yok: %1").arg(m_plan.missing.join(QStringLiteral("; ")).toHtmlEscaped());
    for (const QString &s : m_plan.notes) n << s.toHtmlEscaped();
    m_note->setText(n.join(QStringLiteral("<br>")));
    m_ok->setEnabled(p.isEmpty());
    m_ok->setText(QStringLiteral("%1 işlemi ekle").arg(selected().size()));
}

void LatheAutoDialog::accept() {
    if (m_timer->isActive()) replan();  // son kural değişikliği listeye yansısın
    if (problem().isEmpty()) QDialog::accept();
}
