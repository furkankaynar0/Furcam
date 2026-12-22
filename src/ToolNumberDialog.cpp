#include "ToolNumberDialog.h"
#include "ToolPictures.h"

#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

ToolNumberDialog::ToolNumberDialog(const std::vector<Tool> &tools, const std::map<int, QString> &used, QWidget *parent)
    : QDialog(parent), m_used(used) {
    setWindowTitle(QStringLiteral("Takım Numaraları"));
    auto *lay = new QVBoxLayout(this);
    auto *head = new QLabel(QStringLiteral("Depodan alınacak takımların T numaralarını yazın:"));
    lay->addWidget(head);
    auto *table = new QTableWidget(static_cast<int>(tools.size()), 3);
    table->setHorizontalHeaderLabels({QStringLiteral("Takım"), QStringLiteral("Çap"), QStringLiteral("Takım No")});
    table->verticalHeader()->hide();
    table->verticalHeader()->setDefaultSectionSize(34);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->setTabKeyNavigation(false);  // Sekme tuşu sonraki takımın numarasına geçer
    table->setIconSize(QSize(22, 22));
    for (size_t i = 0; i < tools.size(); ++i) {
        const Tool &t = tools[i];
        const int r = static_cast<int>(i);
        table->setItem(r, 0, new QTableWidgetItem(toolTypeIcon(t.type, 22), t.name.isEmpty() ? toolTypeName(t.type) : t.name));
        table->setItem(r, 1, new QTableWidgetItem(QStringLiteral("Ø%1 mm").arg(t.diameter, 0, 'g', 4)));
        auto *s = new QSpinBox;
        s->setRange(0, 999);
        s->setPrefix(QStringLiteral("T"));
        s->setSpecialValueText(QStringLiteral(" "));  // boş görünür: numarayı kullanıcı verir
        connect(s, &QSpinBox::valueChanged, this, &ToolNumberDialog::updateNote);
        table->setCellWidget(r, 2, s);
        if (!m_spins.empty()) setTabOrder(m_spins.back(), s);
        m_spins.push_back(s);
    }
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->setColumnWidth(2, 110);
    lay->addWidget(table, 1);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    lay->addWidget(m_note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("TAMAM"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    connect(bb, &QDialogButtonBox::accepted, this, &ToolNumberDialog::tryAccept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    resize(540, std::min(640, 190 + 34 * static_cast<int>(tools.size())));
    updateNote();
    if (!m_spins.empty())
        QTimer::singleShot(0, this, [this] {
            m_spins.front()->setFocus(Qt::OtherFocusReason);
            m_spins.front()->selectAll();
        });
}

std::vector<int> ToolNumberDialog::numbers() const {
    std::vector<int> v;
    for (const QSpinBox *s : m_spins) v.push_back(s->value());
    return v;
}

int ToolNumberDialog::firstProblem(QString *why) const {
    std::map<int, int> seen;
    // Önce çakışmalar: yazılmış bir numara yanlışsa boş satırlardan önce o söylenir
    for (size_t i = 0; i < m_spins.size(); ++i) {
        const int n = m_spins[i]->value();
        if (n <= 0) continue;
        if (const auto it = m_used.find(n); it != m_used.end()) {
            *why = QStringLiteral("T%1 programda kullanılıyor: %2").arg(n).arg(it->second);
            return static_cast<int>(i);
        }
        if (!seen.emplace(n, static_cast<int>(i)).second) {
            *why = QStringLiteral("T%1 iki takıma verildi.").arg(n);
            return static_cast<int>(i);
        }
    }
    for (size_t i = 0; i < m_spins.size(); ++i)
        if (m_spins[i]->value() <= 0) {
            *why = QStringLiteral("Boş kalan takımlara T numarası yazın.");
            return static_cast<int>(i);
        }
    return -1;
}

void ToolNumberDialog::updateNote() {
    QString why;
    if (firstProblem(&why) < 0) {
        m_note->setText(QStringLiteral("<span style='color:#1d7a3a'>Numaralar tamam.</span>"));
        return;
    }
    QString list;
    for (const auto &kv : m_used) list += (list.isEmpty() ? QString() : QStringLiteral(", ")) + QStringLiteral("T%1").arg(kv.first);
    m_note->setText(QStringLiteral("<span style='color:#b04a00'>%1</span>").arg(why.toHtmlEscaped()) +
                    (list.isEmpty() ? QString() : QStringLiteral("<br>Programda kullanılan: %1").arg(list)));
}

void ToolNumberDialog::tryAccept() {
    QString why;
    const int i = firstProblem(&why);
    if (i < 0) {
        accept();
        return;
    }
    m_spins[static_cast<size_t>(i)]->setFocus(Qt::OtherFocusReason);
    m_spins[static_cast<size_t>(i)]->selectAll();
}
