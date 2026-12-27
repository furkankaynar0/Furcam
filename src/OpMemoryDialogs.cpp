#include "OpMemoryDialogs.h"
#include "DialogUndo.h"
#include "Art.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <set>

namespace {
QTableWidget *makeTable(const QStringList &head, int stretch) {
    auto *t = new QTableWidget(0, int(head.size()));
    t->setHorizontalHeaderLabels(head);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(30);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->setAlternatingRowColors(true);
    t->setWordWrap(false);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setSectionResizeMode(stretch, QHeaderView::Stretch);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return t;
}

QTableWidgetItem *cell(const QString &text, bool edit = false) {
    auto *i = new QTableWidgetItem(text);
    i->setToolTip(text);
    i->setFlags(edit ? i->flags() | Qt::ItemIsEditable : i->flags() & ~Qt::ItemIsEditable);
    return i;
}

QString number(double v) { return QLocale(QLocale::Turkish).toString(v, 'g', 6).remove(QLatin1Char('.')); }
double toNumber(QString s, bool *ok) { return s.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(ok); }
QString shortDate(const QString &iso) { return QDate::fromString(iso, Qt::ISODate).toString(QStringLiteral("dd.MM.yyyy")); }

QLabel *noteLabel() {
    auto *l = new QLabel;
    l->setWordWrap(true);
    l->setStyleSheet(QStringLiteral("color: palette(dark);"));
    return l;
}
}  // namespace

void markOwnCut(QWidget *rpm, QWidget *feed, bool mine) {
    for (QWidget *w : {rpm, feed}) {
        auto *e = w ? w->findChild<QLineEdit *>() : nullptr;
        if (!e) continue;
        QAction *a = e->findChild<QAction *>(QStringLiteral("fcOwnCut"));
        if (mine && !a) {
            a = e->addAction(art::line(QStringLiteral("star")), QLineEdit::TrailingPosition);
            a->setObjectName(QStringLiteral("fcOwnCut"));
            a->setToolTip(QStringLiteral("Sizin sakladığınız değer (Kesme Değerlerim)"));
        } else if (!mine && a) {
            e->removeAction(a);
            delete a;
        }
    }
}

// ============================================================================================
// Kesme değerlerim
// ============================================================================================
CutListDialog::CutListDialog(const QString &program, const QStringList &materials, std::function<QString(int)> useName,
                             std::function<bool(int)> liveTool, QWidget *parent)
    : QDialog(parent), m_program(program), m_live(std::move(liveTool)) {
    setWindowTitle(QStringLiteral("Kesme Değerlerim"));
    setWindowIcon(art::line(QStringLiteral("gauge")));
    opmem::reload();
    for (const opmem::CutRecord &r : opmem::cuts())
        if (r.program == program) m_rows.push_back(r);
    auto *lay = new QVBoxLayout(this);
    auto *head = new QLabel(QStringLiteral("Tezgahta denediğiniz değerler. Aynı takım, malzeme ve işlem türünde yeni işlem açınca bunlar gelir. "
                                           "Eklemek için işlem listesinde işleme sağ tıklayıp \"Kesme değerlerini sakla\" deyin."));
    head->setWordWrap(true);
    lay->addWidget(head);
    const bool torna = program == QLatin1String("torna");
    m_table = makeTable({QStringLiteral("Takım"), QStringLiteral("Malzeme"), QStringLiteral("İşlem"), torna ? QStringLiteral("Hız / devir") : QStringLiteral("Devir"),
                         QStringLiteral("İlerleme"), QStringLiteral("Birim"), QStringLiteral("Paso"), QStringLiteral("Tarih")},
                        0);
    m_fill = [this, materials, useName, torna] {
        m_table->setRowCount(0);
        for (const opmem::CutRecord &r : m_rows) {
            const int n = m_table->rowCount();
            const bool live = !torna || m_live(r.use);
            m_table->insertRow(n);
            m_table->setItem(n, 0, cell(r.tool));
            m_table->setItem(n, 1, cell(materials.value(r.material).section(QStringLiteral(" ("), 0, 0)));
            m_table->setItem(n, 2, cell(useName(r.use)));
            m_table->setItem(n, 3, cell(live ? QString::number(r.rpm) : number(std::round(r.vc)), true));
            m_table->setItem(n, 4, cell(number(r.feed), true));
            m_table->setItem(n, 5, cell(live ? QStringLiteral("dev/dk, mm/dk") : QStringLiteral("m/dk, mm/tur")));
            m_table->setItem(n, 6, cell(r.depth > 0 ? number(r.depth) + QStringLiteral(" mm") : QStringLiteral("-")));
            m_table->setItem(n, 7, cell(shortDate(r.date)));
        }
    };
    m_fill();
    if (!m_rows.empty()) m_table->selectRow(0);
    lay->addWidget(m_table, 1);
    m_note = noteLabel();
    m_note->setText(m_rows.empty() ? QStringLiteral("Henüz saklanan değer yok.") : QStringLiteral("Devir ve ilerlemeyi değiştirmek için hücreye çift tıklayın."));
    lay->addWidget(m_note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *del = bb->addButton(QStringLiteral("Seçileni sil"), QDialogButtonBox::ActionRole);
    del->setAutoDefault(false);
    del->setEnabled(!m_rows.empty());
    connect(del, &QPushButton::clicked, this, &CutListDialog::removeRow);
    connect(bb, &QDialogButtonBox::accepted, this, &CutListDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    resize(860, 430);
    dialogundo::keep(this, &m_rows, [this] { return QByteArray::number(qint64(m_rows.size())); }, [this] { m_fill(); });
}

void CutListDialog::removeRow() {
    const int r = m_table->currentRow();
    if (r < 0) return;
    m_table->removeRow(r);
    m_rows.erase(m_rows.begin() + r);
}

void CutListDialog::accept() {
    for (int i = 0; i < int(m_rows.size()); ++i) {
        bool a = false, b = false;
        const double speed = toNumber(m_table->item(i, 3)->text(), &a), feed = toNumber(m_table->item(i, 4)->text(), &b);
        if (!a || !b || speed <= 0 || feed <= 0) {
            m_table->selectRow(i);
            m_note->setText(QStringLiteral("%1. satırda devir ve ilerleme sıfırdan büyük bir sayı olmalı.").arg(i + 1));
            return;
        }
        opmem::CutRecord &r = m_rows[size_t(i)];
        const bool live = m_program != QLatin1String("torna") || m_live(r.use);
        if (live) {
            const int rpm = int(std::lround(speed));
            r.rpm = rpm;
        } else if (std::abs(speed - std::round(r.vc)) > 1e-9) {
            r.vc = speed;
        }
        r.feed = feed;
    }
    std::vector<opmem::CutRecord> all = m_rows;
    for (const opmem::CutRecord &r : opmem::cuts())
        if (r.program != m_program) all.push_back(r);
    opmem::setCuts(std::move(all));
    QDialog::accept();
}

// ============================================================================================
// Şablon olarak sakla
// ============================================================================================
TemplateSaveDialog::TemplateSaveDialog(const std::vector<Row> &rows, const QStringList &existing, const QString &suggested, QWidget *parent)
    : QDialog(parent), m_existing(existing) {
    setWindowTitle(QStringLiteral("Şablon Olarak Sakla"));
    setWindowIcon(art::line(QStringLiteral("layers")));
    auto *lay = new QVBoxLayout(this);
    auto *head = new QLabel(QStringLiteral("İşaretli işlemler bütün ayarları ve takımlarıyla saklanır, başka parçaya uygulanabilir."));
    head->setWordWrap(true);
    lay->addWidget(head);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("Şablon adı")));
    m_name = new QLineEdit(suggested);
    m_name->setMaxLength(60);
    row->addWidget(m_name, 1);
    lay->addLayout(row);
    m_table = makeTable({QStringLiteral("İşlem"), QStringLiteral("Takım"), QStringLiteral("Değerler")}, 0);
    for (const Row &r : rows) {
        const int n = m_table->rowCount();
        m_table->insertRow(n);
        auto *i = cell(r.op);
        i->setFlags(i->flags() | Qt::ItemIsUserCheckable);
        i->setCheckState(Qt::Checked);
        m_table->setItem(n, 0, i);
        m_table->setItem(n, 1, cell(r.tool));
        m_table->setItem(n, 2, cell(r.detail));
    }
    lay->addWidget(m_table, 1);
    m_note = noteLabel();
    lay->addWidget(m_note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = bb->button(QDialogButtonBox::Ok);
    connect(bb, &QDialogButtonBox::accepted, this, &TemplateSaveDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_name, &QLineEdit::textChanged, this, &TemplateSaveDialog::refresh);
    connect(m_table, &QTableWidget::itemChanged, this, &TemplateSaveDialog::refresh);
    lay->addWidget(bb);
    resize(700, 440);
    refresh();
    m_name->setFocus();
    m_name->selectAll();
}

QString TemplateSaveDialog::name() const { return m_name->text().trimmed(); }

std::vector<int> TemplateSaveDialog::selected() const {
    std::vector<int> v;
    for (int i = 0; i < m_table->rowCount(); ++i)
        if (m_table->item(i, 0)->checkState() == Qt::Checked) v.push_back(i);
    return v;
}

void TemplateSaveDialog::refresh() {
    const size_t n = selected().size();
    m_ok->setEnabled(!name().isEmpty() && n > 0);
    m_note->setText(name().isEmpty()              ? QStringLiteral("Bir ad yazın.")
                    : n == 0                      ? QStringLiteral("En az bir işlem işaretleyin.")
                    : m_existing.contains(name()) ? QStringLiteral("Bu adda şablon var: üzerine yazılır.")
                                                  : QStringLiteral("%1 işlem saklanacak.").arg(n));
}

void TemplateSaveDialog::accept() {
    if (!name().isEmpty() && !selected().empty()) QDialog::accept();
}

// ============================================================================================
// Şablon uygula
// ============================================================================================
TemplateApplyDialog::TemplateApplyDialog(const QString &program, const QStringList &materials, int material, const std::map<int, QString> &usedNumbers,
                                         std::function<Preview(const QJsonObject &)> preview, const QString &select, QWidget *parent)
    : QDialog(parent), m_program(program), m_materials(materials), m_material(material), m_used(usedNumbers), m_make(std::move(preview)) {
    setWindowTitle(QStringLiteral("Şablon Uygula"));
    setWindowIcon(art::line(QStringLiteral("layers")));
    auto *lay = new QVBoxLayout(this);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("Şablon")));
    m_combo = new QComboBox;
    m_list = opmem::templates(program);
    for (const QJsonObject &t : m_list) m_combo->addItem(t["name"].toString());
    row->addWidget(m_combo, 1);
    auto *del = new QPushButton(QStringLiteral("Şablonu sil"));
    del->setAutoDefault(false);
    row->addWidget(del);
    lay->addLayout(row);
    m_info = noteLabel();
    lay->addWidget(m_info);
    m_ops = makeTable({QStringLiteral("İşlem"), QStringLiteral("Takım"), QStringLiteral("Nereye"), QStringLiteral("Not")}, 3);
    lay->addWidget(m_ops, 3);
    lay->addWidget(new QLabel(QStringLiteral("Takımlar")));
    m_tools = makeTable({QStringLiteral("Takım"), QStringLiteral("Durum"), QStringLiteral("Takım No")}, 0);
    m_tools->setSelectionMode(QAbstractItemView::NoSelection);
    m_tools->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_tools->setColumnWidth(2, 110);
    lay->addWidget(m_tools, 2);
    m_recalc = new QCheckBox(QStringLiteral("Devir ve ilerlemeyi bu malzemeye göre yeniden öner"));
    lay->addWidget(m_recalc);
    m_note = noteLabel();
    lay->addWidget(m_note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_ok = bb->button(QDialogButtonBox::Ok);
    connect(bb, &QDialogButtonBox::accepted, this, &TemplateApplyDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    connect(m_ops, &QTableWidget::itemChanged, this, &TemplateApplyDialog::refresh);
    connect(del, &QPushButton::clicked, this, [this] {
        const QString n = current()["name"].toString();
        if (n.isEmpty() || QMessageBox::question(this, QStringLiteral("Şablonu sil"), QStringLiteral("\"%1\" şablonu silinsin mi? Bu geri alınamaz.").arg(n)) != QMessageBox::Yes) return;
        opmem::removeTemplate(m_program, n);
        m_list.erase(m_list.begin() + m_combo->currentIndex());
        m_combo->removeItem(m_combo->currentIndex());
        if (m_list.empty()) reject();
    });
    m_combo->setCurrentIndex(std::max(0, m_combo->findText(select)));
    connect(m_combo, &QComboBox::currentIndexChanged, this, &TemplateApplyDialog::load);
    resize(860, 600);
    load();
}

QJsonObject TemplateApplyDialog::current() const {
    const int i = m_combo->currentIndex();
    return i >= 0 && i < int(m_list.size()) ? m_list[size_t(i)] : QJsonObject();
}

void TemplateApplyDialog::load() {
    const QJsonObject t = current();
    if (t.isEmpty()) return;
    m_preview = m_make(t);
    {
        const QSignalBlocker b(m_ops);
        m_ops->setRowCount(0);
        for (const Row &r : m_preview.rows) {
            const int n = m_ops->rowCount();
            m_ops->insertRow(n);
            auto *i = cell(r.op);
            i->setFlags(i->flags() | Qt::ItemIsUserCheckable);
            i->setCheckState(r.ok ? Qt::Checked : Qt::Unchecked);
            m_ops->setItem(n, 0, i);
            QString tool;
            for (const ToolRow &tr : m_preview.tools)
                if (tr.number == r.tool) tool = tr.name;
            m_ops->setItem(n, 1, cell(tool));
            m_ops->setItem(n, 2, cell(r.target));
            m_ops->setItem(n, 3, cell(r.note));
        }
    }
    m_tools->setRowCount(0);
    m_spins.clear();
    for (const ToolRow &r : m_preview.tools) {
        const int n = m_tools->rowCount();
        m_tools->insertRow(n);
        m_tools->setItem(n, 0, cell(r.name));
        m_tools->setItem(n, 1, cell(r.inProgram ? QStringLiteral("programda var") : r.given != r.number ? QStringLiteral("yeni, T%1 dolu").arg(r.number) : QStringLiteral("yeni")));
        auto *s = new QSpinBox;
        s->setRange(1, 999);
        s->setPrefix(QStringLiteral("T"));
        s->setValue(r.given);
        s->setEnabled(!r.inProgram);
        connect(s, &QSpinBox::valueChanged, this, &TemplateApplyDialog::refresh);
        m_tools->setCellWidget(n, 2, s);
        m_spins.push_back(s);
    }
    const bool other = m_preview.material >= 0 && m_preview.material != m_material;
    m_recalc->setVisible(other);
    m_recalc->setChecked(other);
    m_info->setText(QStringLiteral("%1 işlem · %2 · %3").arg(m_preview.rows.size()).arg(m_materials.value(m_preview.material), shortDate(t["date"].toString())) +
                    (other ? QStringLiteral("<br><b>Bu parçanın malzemesi farklı:</b> %1").arg(m_materials.value(m_material)) : QString()));
    refresh();
}

std::vector<int> TemplateApplyDialog::selected() const {
    std::vector<int> v;
    for (int i = 0; i < m_ops->rowCount(); ++i)
        if (m_ops->item(i, 0)->checkState() == Qt::Checked) v.push_back(i);
    return v;
}

std::map<int, int> TemplateApplyDialog::numbers() const {
    std::map<int, int> m;
    for (size_t i = 0; i < m_spins.size(); ++i) m[m_preview.tools[i].number] = m_spins[i]->value();
    return m;
}

bool TemplateApplyDialog::recalcCutting() const { return !m_recalc->isHidden() && m_recalc->isChecked(); }

QString TemplateApplyDialog::problem() const {
    if (selected().empty()) return QStringLiteral("Uygulanacak işlemi işaretleyin.");
    std::set<int> seen;
    for (size_t i = 0; i < m_spins.size(); ++i) {
        const int n = m_spins[i]->value();
        if (!seen.insert(n).second) return QStringLiteral("T%1 iki takıma verildi.").arg(n);
        if (m_preview.tools[i].inProgram) continue;
        if (const auto it = m_used.find(n); it != m_used.end()) return QStringLiteral("T%1 programda kullanılıyor: %2").arg(n).arg(it->second);
    }
    return {};
}

void TemplateApplyDialog::refresh() {
    const QString p = problem();
    m_ok->setEnabled(p.isEmpty());
    m_note->setText(p.isEmpty() ? QStringLiteral("%1 işlem eklenip hesaplanacak. Tek adımda geri alınabilir.").arg(selected().size()) : p);
}

void TemplateApplyDialog::accept() {
    if (problem().isEmpty()) QDialog::accept();
}
