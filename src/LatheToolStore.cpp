// Torna takım deposu penceresi (EdgeCAM düzeni)
#include "LatheDialogs.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTabWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace lathe;

std::vector<Tool> loadLatheLibrary() {
    const QByteArray b = QSettings().value(QStringLiteral("lathe/library")).toByteArray();
    std::vector<Tool> v;
    if (!b.isEmpty()) {
        const QJsonArray a = QJsonDocument::fromJson(b).array();
        for (const QJsonValue &x : a) {
            Tool t;
            t.fromJson(x.toObject());
            v.push_back(t);
        }
    }
    if (v.empty()) v = standardCatalog();
    return v;
}

void saveLatheLibrary(const std::vector<Tool> &lib) {
    QJsonArray a;
    for (const Tool &t : lib) a.append(t.toJson());
    QSettings().setValue(QStringLiteral("lathe/library"), QJsonDocument(a).toJson(QJsonDocument::Compact));
}

namespace {

constexpr int kRoleIdx = Qt::UserRole + 1;
constexpr int kRoleNum = Qt::UserRole + 2;

// Sayısal sütunlarda sayıya göre sırala
class NumItem : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;
    bool operator<(const QTreeWidgetItem &o) const override {
        const int c = treeWidget() ? treeWidget()->sortColumn() : 0;
        const QVariant a = data(c, kRoleNum), b = o.data(c, kRoleNum);
        if (a.isValid() && b.isValid()) return a.toDouble() < b.toDouble();
        return text(c).localeAwareCompare(o.text(c)) < 0;
    }
};

int tabOf(ToolKind k) {
    switch (k) {
    case ToolKind::Drill: case ToolKind::CenterDrill: return 1;
    case ToolKind::LiveAxial: case ToolKind::LiveRadial: return 2;
    default: return 0;
    }
}

}  // namespace

LatheToolStoreDialog::LatheToolStoreDialog(QWidget *parent, bool selectMode) : QDialog(parent), m_lib(loadLatheLibrary()) {
    setWindowTitle(QStringLiteral("Takım Deposu"));
    auto *h = new QHBoxLayout(this);
    auto *left = new QVBoxLayout;
    h->addLayout(left, 1);
    m_tabs = new QTabWidget;
    left->addWidget(m_tabs, 1);
    const QStringList tabNames = {QStringLiteral("Torna"), QStringLiteral("Delik"), QStringLiteral("Tahrikli")};
    for (int i = 0; i < 3; ++i) {
        auto *t = new QTreeWidget;
        t->setRootIsDecorated(false);
        t->setAlternatingRowColors(true);
        t->setSortingEnabled(true);
        t->setIconSize(QSize(22, 22));
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        m_trees[i] = t;
        m_tabs->addTab(t, tabNames[i]);
        connect(t, &QTreeWidget::itemDoubleClicked, this, [this, selectMode] {
            if (selectMode) {
                m_selected = currentIndex();
                if (m_selected >= 0) accept();
            }
        });
    }
    auto *probe = new QWidget;
    m_tabs->addTab(probe, QStringLiteral("Prob"));
    m_tabs->setTabEnabled(3, false);
    m_tabs->setTabToolTip(3, QStringLiteral("SL2500BM'de torna probu yok"));
    // alt: takım tipi filtre simgeleri
    auto *fb = new QHBoxLayout;
    fb->setSpacing(2);
    const std::vector<std::pair<ToolKind, QString>> kinds = {
        {ToolKind::ODTurn, QStringLiteral("Dış tornalama")}, {ToolKind::IDTurn, QStringLiteral("İç tornalama (bara)")},
        {ToolKind::ODGroove, QStringLiteral("Dış kanal / yan kanal")}, {ToolKind::IDGroove, QStringLiteral("İç kanal")},
        {ToolKind::Parting, QStringLiteral("Kesme")}, {ToolKind::ODThread, QStringLiteral("Dış diş")},
        {ToolKind::IDThread, QStringLiteral("İç diş")}, {ToolKind::Drill, QStringLiteral("Matkap")},
        {ToolKind::CenterDrill, QStringLiteral("Punta")}, {ToolKind::LiveAxial, QStringLiteral("Tahrikli eksenel")},
        {ToolKind::LiveRadial, QStringLiteral("Tahrikli radyal")}};
    for (const auto &k : kinds) {
        Tool sample;
        sample.kind = k.first;
        if (k.first == ToolKind::IDTurn) { sample.shape = 'C'; sample.noseR = 0.4; }
        if (k.first == ToolKind::ODGroove || k.first == ToolKind::IDGroove || k.first == ToolKind::Parting) { sample.width = 3; sample.depthMax = 8; }
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setChecked(true);
        b->setIcon(latheToolIcon(sample, 24));
        b->setIconSize(QSize(26, 26));
        b->setToolTip(k.second);
        b->setProperty("kind", int(k.first));
        b->setAutoRaise(true);
        connect(b, &QToolButton::toggled, this, [this] { refresh(); });
        fb->addWidget(b);
        m_filters.push_back(b);
    }
    fb->addStretch(1);
    left->addLayout(fb);

    // sağ: düğmeler
    auto *right = new QVBoxLayout;
    h->addLayout(right);
    auto btn = [&](const QString &t) {
        auto *b = new QPushButton(t);
        b->setMinimumWidth(130);
        right->addWidget(b);
        return b;
    };
    auto *bNew = btn(QStringLiteral("Oluştur..."));
    auto *bEdit = btn(QStringLiteral("Düzenle..."));
    auto *bDel = btn(QStringLiteral("Sil"));
    auto *bCopy = btn(QStringLiteral("Kopyala..."));
    right->addSpacing(10);
    auto *fg = new QGroupBox(QStringLiteral("Filtre"));
    auto *fgl = new QVBoxLayout(fg);
    auto *search = new QLineEdit;
    search->setPlaceholderText(QStringLiteral("Takımlar... (ara)"));
    search->setClearButtonEnabled(true);
    auto *useFilter = new QCheckBox(QStringLiteral("Filtre Kullan"));
    useFilter->setChecked(true);
    fgl->addWidget(search);
    fgl->addWidget(useFilter);
    right->addWidget(fg);
    auto *ug = new QGroupBox(QStringLiteral("Birimler"));
    auto *ugl = new QVBoxLayout(ug);
    m_inch = new QRadioButton(QStringLiteral("İnç"));
    auto *mm = new QRadioButton(QStringLiteral("Milimetre"));
    mm->setChecked(true);
    ugl->addWidget(m_inch);
    ugl->addWidget(mm);
    right->addWidget(ug);
    right->addStretch(1);
    auto *bReset = btn(QStringLiteral("Standart Katalog"));
    bReset->setToolTip(QStringLiteral("Depoyu ISO standart torna kataloğuna döndür"));
    right->addSpacing(10);
    auto *bSel = btn(selectMode ? QStringLiteral("Seç") : QStringLiteral("Kapat"));
    bSel->setDefault(true);
    auto *bCancel = btn(QStringLiteral("İptal"));
    bCancel->setVisible(selectMode);

    auto filterNow = [this, search, useFilter] {
        const QString q = search->text().trimmed();
        for (QTreeWidget *t : m_trees)
            for (int i = 0; i < t->topLevelItemCount(); ++i) {
                QTreeWidgetItem *it = t->topLevelItem(i);
                const int idx = it->data(0, kRoleIdx).toInt();
                bool show = true;
                if (useFilter->isChecked() && idx >= 0 && idx < int(m_lib.size())) {
                    const Tool &tl = m_lib[idx];
                    for (QToolButton *b : m_filters)
                        if (b->property("kind").toInt() == int(tl.kind) && !b->isChecked()) show = false;
                    if (!q.isEmpty()) {
                        const QString hay = tl.name + QLatin1Char(' ') + tl.holder + QLatin1Char(' ') + tl.insert + QLatin1Char(' ') + toolKindName(tl.kind);
                        show = show && hay.contains(q, Qt::CaseInsensitive);
                    }
                }
                it->setHidden(!show);
            }
    };
    connect(search, &QLineEdit::textChanged, this, filterNow);
    connect(useFilter, &QCheckBox::toggled, this, filterNow);
    connect(m_inch, &QRadioButton::toggled, this, [this] { refresh(); });
    m_filterNow = filterNow;

    connect(bNew, &QPushButton::clicked, this, [this] {
        Tool t;
        const int tab = m_tabs->currentIndex();
        t.kind = tab == 1 ? ToolKind::Drill : tab == 2 ? ToolKind::LiveAxial : ToolKind::ODTurn;
        t.applyIsoInsert(QStringLiteral("CNMG 120408"));
        t.name = QStringLiteral("Yeni takım");
        t.station = 0;
        LatheToolDialog d(t, this, nullptr, true);
        if (d.exec() != QDialog::Accepted) return;
        m_lib.push_back(t);
        saveLatheLibrary(m_lib);
        refresh();
    });
    auto edit = [this] {
        const int i = currentIndex();
        if (i < 0) return;
        Tool t = m_lib[i];
        LatheToolDialog d(t, this, nullptr, true);
        if (d.exec() != QDialog::Accepted) return;
        m_lib[i] = t;
        saveLatheLibrary(m_lib);
        refresh();
    };
    connect(bEdit, &QPushButton::clicked, this, edit);
    if (!selectMode)
        for (QTreeWidget *t : m_trees) connect(t, &QTreeWidget::itemDoubleClicked, this, edit);
    connect(bDel, &QPushButton::clicked, this, [this] {
        const int i = currentIndex();
        if (i < 0) return;
        if (QMessageBox::question(this, QStringLiteral("Sil"), QStringLiteral("%1 depodan silinsin mi?").arg(m_lib[i].name)) != QMessageBox::Yes) return;
        m_lib.erase(m_lib.begin() + i);
        saveLatheLibrary(m_lib);
        refresh();
    });
    connect(bCopy, &QPushButton::clicked, this, [this] {
        const int i = currentIndex();
        if (i < 0) return;
        Tool t = m_lib[i];
        t.name += QStringLiteral(" (kopya)");
        LatheToolDialog d(t, this, nullptr, true);
        if (d.exec() != QDialog::Accepted) return;
        m_lib.push_back(t);
        saveLatheLibrary(m_lib);
        refresh();
    });
    connect(bReset, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Standart Katalog"), QStringLiteral("Depo ISO standart torna kataloğuna döndürülsün mü? (Eklediğiniz takımlar silinir)")) != QMessageBox::Yes) return;
        m_lib = standardCatalog();
        saveLatheLibrary(m_lib);
        refresh();
    });
    connect(bSel, &QPushButton::clicked, this, [this, selectMode] {
        if (!selectMode) { accept(); return; }
        m_selected = currentIndex();
        if (m_selected < 0) {
            QMessageBox::information(this, QStringLiteral("Takım Deposu"), QStringLiteral("Listeden bir takım seçin."));
            return;
        }
        accept();
    });
    connect(bCancel, &QPushButton::clicked, this, &QDialog::reject);
    refresh();
    filterNow();
    resize(1150, 620);
}

QTreeWidget *LatheToolStoreDialog::currentTree() const {
    const int t = m_tabs->currentIndex();
    return t >= 0 && t < 3 ? m_trees[t] : nullptr;
}

int LatheToolStoreDialog::currentIndex() const {
    QTreeWidget *t = currentTree();
    if (!t || !t->currentItem()) return -1;
    const int i = t->currentItem()->data(0, kRoleIdx).toInt();
    return i >= 0 && i < int(m_lib.size()) ? i : -1;
}

Tool LatheToolStoreDialog::selectedTool() const {
    return m_selected >= 0 && m_selected < int(m_lib.size()) ? m_lib[m_selected] : Tool();
}

void LatheToolStoreDialog::refresh() {
    const bool inch = m_inch && m_inch->isChecked();
    const double u = inch ? 25.4 : 1.0;
    const QString lu = inch ? QStringLiteral("in") : QStringLiteral("mm");
    auto num = [&](double v, int dec) { return QString::number(v / u, 'f', inch ? dec + 1 : dec); };
    m_trees[0]->setHeaderLabels({QStringLiteral("Takım Tanımı"), QStringLiteral("Sembol"), QStringLiteral("Uç Radyusu (%1)").arg(lu),
                                 QStringLiteral("Kenar Uzunluğu (%1)").arg(lu), QStringLiteral("İç Teğet Çember (%1)").arg(lu),
                                 QStringLiteral("Kenar Açısı"), QStringLiteral("Genişlik (%1)").arg(lu), QStringLiteral("ISO Uç"), QStringLiteral("Tip")});
    for (int i = 1; i < 3; ++i)
        m_trees[i]->setHeaderLabels({QStringLiteral("Takım Tanımı"), QStringLiteral("Tip"), QStringLiteral("Çap (%1)").arg(lu),
                                     QStringLiteral("Uç Açısı"), QStringLiteral("Tutucu"), QStringLiteral("Uç")});
    for (QTreeWidget *t : m_trees) {
        t->setSortingEnabled(false);
        t->clear();
    }
    for (int i = 0; i < int(m_lib.size()); ++i) {
        const Tool &t = m_lib[i];
        const int tab = tabOf(t.kind);
        auto *it = new NumItem(m_trees[tab]);
        it->setData(0, kRoleIdx, i);
        it->setIcon(0, latheToolIcon(t, 22));
        it->setText(0, t.name);
        it->setToolTip(0, QStringLiteral("%1\nTutucu: %2\nUç: %3").arg(t.name, t.holder, t.insert));
        auto setNum = [&](int c, double v, const QString &txt) {
            it->setText(c, txt);
            it->setData(c, kRoleNum, v);
            it->setTextAlignment(c, Qt::AlignRight | Qt::AlignVCenter);
        };
        if (tab == 0) {
            const bool turn = t.isTurning();
            const bool groove = t.kind == ToolKind::ODGroove || t.kind == ToolKind::IDGroove || t.kind == ToolKind::Parting;
            it->setText(1, t.shapeName());
            setNum(2, t.noseR, num(t.noseR, 1));
            setNum(3, turn ? t.edgeLen : 0, turn ? num(t.edgeLen, 0) : QString());
            setNum(4, turn ? t.icDia() : 0, turn ? num(t.icDia(), 3) : QString());
            setNum(5, t.kappa, turn ? QString::number(t.kappa) : QString());
            setNum(6, groove ? t.width : 0, groove ? num(t.width, 1) : QString());
            it->setText(7, t.insert);
            it->setText(8, toolKindName(t.kind) + (t.orient == 1 && t.kind == ToolKind::ODGroove ? QStringLiteral(" (eksenel)") : QString()));
        } else {
            it->setText(1, toolKindName(t.kind));
            setNum(2, t.dia, num(t.dia, 2));
            setNum(3, t.pointAngle, QString::number(t.pointAngle));
            it->setText(4, t.holder);
            it->setText(5, t.insert);
        }
    }
    for (QTreeWidget *t : m_trees) {
        t->setSortingEnabled(true);
        t->sortByColumn(0, Qt::AscendingOrder);
        for (int c = 0; c < t->columnCount(); ++c) t->resizeColumnToContents(c);
    }
    if (m_filterNow) m_filterNow();
}
