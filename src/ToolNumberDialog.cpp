#include "ToolNumberDialog.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

ToolNumberDialog::ToolNumberDialog(const QPixmap &picture, const QString &name, const QString &info, const std::map<int, QString> &used, int places,
                                   const QString &placeName, QWidget *parent)
    : QDialog(parent), m_used(used), m_places(places), m_placeName(placeName) {
    setWindowTitle(QStringLiteral("Takım Numarası"));
    auto *lay = new QVBoxLayout(this);
    auto *row = new QHBoxLayout;
    row->setSpacing(14);
    lay->addLayout(row, 1);

    auto *pic = new QLabel;
    pic->setPixmap(picture);
    pic->setAlignment(Qt::AlignCenter);
    pic->setStyleSheet(QStringLiteral("QLabel{background:white;border:1px solid #c8cdd5;}"));
    row->addWidget(pic);

    auto *right = new QVBoxLayout;
    row->addLayout(right, 1);
    auto *title = new QLabel(QStringLiteral("<b style='font-size:12pt'>%1</b><br>%2").arg(name.toHtmlEscaped(), info));
    title->setWordWrap(true);
    right->addWidget(title);
    right->addSpacing(8);
    right->addWidget(new QLabel(QStringLiteral("Bu takımın programdaki numarası:")));
    auto *numRow = new QHBoxLayout;
    auto *t = new QLabel(QStringLiteral("T"));
    QFont big = font();
    big.setPointSizeF(22);
    big.setBold(true);
    t->setFont(big);
    m_edit = new QLineEdit;
    m_edit->setFont(big);
    m_edit->setMaxLength(2);
    m_edit->setFixedWidth(110);
    m_edit->setAlignment(Qt::AlignCenter);
    m_edit->setValidator(new QIntValidator(1, 99, m_edit));
    numRow->addWidget(t);
    numRow->addWidget(m_edit);
    numRow->addStretch(1);
    right->addLayout(numRow);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_note->setMinimumHeight(36);
    right->addWidget(m_note);

    right->addWidget(new QLabel(m_used.empty() ? QStringLiteral("Programda henüz takım yok.") : QStringLiteral("Programdaki takımlar:")));
    if (!m_used.empty()) {
        auto *tab = new QTableWidget(int(m_used.size()), 2);
        tab->horizontalHeader()->hide();
        tab->verticalHeader()->hide();
        tab->verticalHeader()->setDefaultSectionSize(20);
        tab->setShowGrid(false);
        tab->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tab->setSelectionMode(QAbstractItemView::NoSelection);
        tab->setFocusPolicy(Qt::NoFocus);
        tab->setColumnWidth(0, 44);
        tab->horizontalHeader()->setStretchLastSection(true);
        int r = 0;
        for (const auto &kv : m_used) {
            auto *n = new QTableWidgetItem(QStringLiteral("T%1").arg(kv.first));
            QFont f = n->font();
            f.setBold(true);
            n->setFont(f);
            tab->setItem(r, 0, n);
            tab->setItem(r++, 1, new QTableWidgetItem(kv.second));
        }
        right->addWidget(tab, 1);
    } else {
        right->addStretch(1);
    }

    auto *bottom = new QHBoxLayout;
    bottom->addStretch(1);
    m_ok = new QPushButton;
    m_ok->setDefault(true);
    m_ok->setMinimumWidth(130);
    auto *cancel = new QPushButton(QStringLiteral("Geri"));
    cancel->setToolTip(QStringLiteral("Takım deposuna dön"));
    bottom->addWidget(m_ok);
    bottom->addWidget(cancel);
    lay->addSpacing(6);
    lay->addLayout(bottom);
    connect(m_ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_edit, &QLineEdit::textChanged, this, &ToolNumberDialog::updateState);
    updateState();
    m_edit->setFocus();
    resize(520, 330);
}

int ToolNumberDialog::number() const { return m_edit->text().toInt(); }

void ToolNumberDialog::setNumber(int n) { m_edit->setText(n > 0 ? QString::number(n) : QString()); }

void ToolNumberDialog::updateState() {
    const int n = number();
    const auto it = m_used.find(n);
    m_ok->setEnabled(n > 0);
    m_ok->setText(it != m_used.end() ? QStringLiteral("Yerine Koy") : QStringLiteral("Programa Ekle"));
    if (n <= 0)
        m_note->setText(QStringLiteral("<span style='color:#6a7280'>Numarayı yazıp Enter'a basın.</span>"));
    else if (it != m_used.end())
        m_note->setText(QStringLiteral("<span style='color:#b04a00'><b>T%1 kullanılıyor:</b> %2. Başka numara yazın ya da bunun yerine koyun.</span>")
                            .arg(n).arg(it->second.toHtmlEscaped()));
    else if (n > m_places)
        m_note->setText(QStringLiteral("<span style='color:#b04a00'>%1 %2 yer var, T%3 bunun dışında.</span>").arg(m_placeName).arg(m_places).arg(n));
    else
        m_note->setText(QStringLiteral("<span style='color:#1d7a3a'>T%1 boş, kullanılabilir.</span>").arg(n));
}
