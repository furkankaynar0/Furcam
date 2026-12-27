#include "ToolLifeDialog.h"
#include "DialogUndo.h"
#include "Art.h"
#include "Theme.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace {
enum Col { ColT, ColTool, ColPer, ColUsed, ColLimit, ColPrice, ColLeft, ColBar, ColCount };

QString num(double v, int d = 1) {
    QString s = QString::number(v, 'f', d);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    return s.replace(QLatin1Char('.'), QLatin1Char(','));
}

// Doluluk çubuğu: yeşil, %80'den sonra turuncu, dolunca kırmızı
class BarDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &i) const override {
        const QVariant v = i.data(Qt::UserRole);
        if (!v.isValid()) {
            p->setPen(o.palette.color(QPalette::Disabled, QPalette::Text));
            p->drawText(o.rect.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("ömür girilmedi"));
            return;
        }
        const double u = v.toDouble();
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(o.rect).adjusted(8, o.rect.height() / 2.0 - 6, -48, -o.rect.height() / 2.0 + 6);
        p->setPen(Qt::NoPen);
        p->setBrush(o.palette.color(QPalette::Mid));
        p->drawRoundedRect(r, 5, 5);
        p->setBrush(u >= 1 ? QColor(0xD0, 0x3A, 0x32) : u >= 0.8 ? QColor(0xE8, 0x8A, 0x17) : QColor(0x2C, 0x9E, 0x5A));
        if (u > 0) p->drawRoundedRect(QRectF(r.left(), r.top(), std::max(10.0, r.width() * std::min(1.0, u)), r.height()), 5, 5);
        p->setPen(o.palette.color(QPalette::Text));
        p->drawText(QRectF(r.right() + 4, o.rect.top(), 42, o.rect.height()), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%%1").arg(int(u * 100 + 0.5)));
        p->restore();
    }
};
}  // namespace

ToolLifeDialog::ToolLifeDialog(std::vector<toollife::Use> uses, const QString &note, QWidget *parent) : QDialog(parent), m_uses(toollife::merged(uses)) {
    setWindowTitle(QStringLiteral("Takım Ömrü"));
    resize(980, 560);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(14, 14, 14, 14);
    v->setSpacing(10);
    auto *info = new QLabel(QStringLiteral("Ömür sütununa takımın kaç dakika keseceğini yazın. Parça bitince aşağıdan adedi ekleyin: dakikalar takımların hesabına geçer, "
                                           "sınır dolunca NC kodu oluştururken uyarı gelir.") + (note.isEmpty() ? QString() : QStringLiteral("\n⚠ ") + note));
    info->setWordWrap(true);
    v->addWidget(info);
    m_table = new QTableWidget(0, ColCount);
    m_table->setHorizontalHeaderLabels({QStringLiteral("T"), QStringLiteral("Takım"), QStringLiteral("Parça başı\n(dk)"), QStringLiteral("Kesti\n(dk)"), QStringLiteral("Ömür\n(dk)"),
                                        QStringLiteral("Fiyat\n(TL)"), QStringLiteral("Kalan\nparça"), QStringLiteral("Doluluk")});
    m_table->horizontalHeaderItem(ColPrice)->setToolTip(QStringLiteral("Parmak freze: takımın fiyatı. Kesici uç: bir kenarının fiyatı. Maliyet hesabında kullanılır."));
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(34);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->setItemDelegateForColumn(ColBar, new BarDelegate(m_table));
    QHeaderView *h = m_table->horizontalHeader();
    h->setSectionResizeMode(ColTool, QHeaderView::Stretch);
    for (const auto &w : {std::pair<int, int>{ColT, 64}, {ColPer, 90}, {ColUsed, 80}, {ColLimit, 80}, {ColPrice, 80}, {ColLeft, 74}, {ColBar, 200}}) m_table->setColumnWidth(w.first, w.second);
    v->addWidget(m_table, 1);
    m_state = new QLabel;
    m_state->setWordWrap(true);
    v->addWidget(m_state);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("Bu programla işlenen parça")));
    m_parts = new QSpinBox;
    m_parts->setRange(1, 9999);
    m_parts->setMinimumWidth(80);
    row->addWidget(m_parts);
    auto *add = new QPushButton(art::line(QStringLiteral("plus")), QStringLiteral("Ekle"));
    add->setAutoDefault(false);
    add->setEnabled(!m_uses.empty());
    row->addWidget(add);
    m_undo = new QPushButton(QStringLiteral("Son eklemeyi geri al"));
    m_undo->setAutoDefault(false);
    row->addWidget(m_undo);
    row->addStretch(1);
    m_others = new QCheckBox(QStringLiteral("Takip edilen bütün takımlar"));
    row->addWidget(m_others);
    m_renew = new QPushButton(art::line(QStringLiteral("refresh-cw")), QStringLiteral("Takım yenilendi"));
    m_renew->setAutoDefault(false);
    m_renew->setToolTip(QStringLiteral("Seçili takım ya da uç değiştirildi: dakika sıfırdan başlar"));
    row->addWidget(m_renew);
    v->addLayout(row);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    connect(add, &QPushButton::clicked, this, [this] { addParts(m_parts->value()); });
    connect(m_undo, &QPushButton::clicked, this, [this] { toollife::undoParts(); fill(); });
    connect(m_others, &QCheckBox::toggled, this, [this] { fill(); });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, [this] { m_renew->setEnabled(m_table->currentRow() >= 0); });
    connect(m_table, &QTableWidget::cellChanged, this, &ToolLifeDialog::edited);
    connect(m_renew, &QPushButton::clicked, this, [this] {
        const int r = m_table->currentRow();
        if (r < 0) return;
        toollife::renew(m_table->item(r, ColT)->data(Qt::UserRole).toString());
        fill();
        m_table->selectRow(r);
    });
    m_others->setChecked(m_uses.empty());
    fill();
    m_table->setProperty("fcKept", true);
    dialogundo::addExtra(this, {[] { return toollife::state(); }, [] { return std::make_shared<const QByteArray>(toollife::state()); }, [this](const void *p) {
                                    toollife::restore(*static_cast<const QByteArray *>(p));
                                    fill();
                                }});
}

void ToolLifeDialog::addParts(int n) {
    if (!toollife::addParts(m_uses, n)) QMessageBox::warning(this, windowTitle(), QStringLiteral("Kaydedilemedi. Programda hesaplanmış işlem olduğuna bakın."));
    fill();
}

void ToolLifeDialog::fill() {
    m_filling = true;
    const std::vector<toollife::Record> recs = toollife::all();
    std::vector<toollife::Use> rows = m_uses;
    if (m_others->isChecked())
        for (const toollife::Record &r : recs)
            if (std::none_of(rows.begin(), rows.end(), [&](const toollife::Use &u) { return u.key == r.key; })) rows.push_back({r.key, QString(), r.tool, 0});
    m_table->setRowCount(int(rows.size()));
    for (int i = 0; i < int(rows.size()); ++i) {
        const toollife::Use &u = rows[size_t(i)];
        toollife::Record r;
        for (const toollife::Record &q : recs)
            if (q.key == u.key) r = q;
        const int left = toollife::partsLeft(r, u.minutes);
        const auto cell = [&](int c, const QString &s, bool edit) {
            auto *it = new QTableWidgetItem(s);
            it->setFlags(edit ? it->flags() | Qt::ItemIsEditable : it->flags() & ~Qt::ItemIsEditable);
            it->setTextAlignment(Qt::AlignVCenter | (c == ColTool || c == ColT ? Qt::AlignLeft : Qt::AlignRight));
            m_table->setItem(i, c, it);
            return it;
        };
        cell(ColT, u.t, false)->setData(Qt::UserRole, u.key);
        cell(ColTool, u.tool, false)->setToolTip(r.changed ? QStringLiteral("%1 kez yenilendi, son: %2").arg(r.changed).arg(r.date) : QString());
        cell(ColPer, u.minutes > 0 ? num(u.minutes, u.minutes < 1 ? 2 : 1) : QString(), false);
        cell(ColUsed, num(r.used), true);
        cell(ColLimit, r.limit > 0 ? num(r.limit) : QString(), true);
        cell(ColPrice, r.price > 0 ? num(r.price, 2) : QString(), true);
        cell(ColLeft, left < 0 ? QString() : QString::number(left), false);
        cell(ColBar, QString(), false)->setData(Qt::UserRole, r.limit > 0 ? QVariant(r.used / r.limit) : QVariant());
    }
    m_filling = false;
    m_undo->setEnabled(toollife::canUndo());
    m_renew->setEnabled(m_table->currentRow() >= 0);
    const QStringList w = toollife::warnings(m_uses);
    m_state->setText(w.isEmpty() ? QString() : QStringLiteral("⚠ ") + w.join(QStringLiteral("\n⚠ ")));
    m_state->setVisible(!w.isEmpty());
}

void ToolLifeDialog::edited(int row, int col) {
    if (m_filling || (col != ColUsed && col != ColLimit && col != ColPrice)) return;
    QString s = m_table->item(row, col)->text().trimmed();
    s.replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = s.isEmpty();
    const double v = ok ? 0 : s.toDouble(&ok);
    if (ok && v >= 0 && v < 1e7) {
        toollife::Record r = toollife::find(m_table->item(row, ColT)->data(Qt::UserRole).toString());
        r.tool = m_table->item(row, ColTool)->text();
        (col == ColUsed ? r.used : col == ColLimit ? r.limit : r.price) = v;
        toollife::put(r);
    }
    // Hücre düzenlemesi kapanmadan tablo yeniden kurulmaz
    QMetaObject::invokeMethod(this, [this] { fill(); }, Qt::QueuedConnection);
}
