// Torna takım deposu penceresi (EdgeCAM düzeni)
#include "LatheDialogs.h"
#include "DialogUndo.h"
#include "Art.h"
#include "Theme.h"

#include <QJsonObject>
#include <QFrame>
#include <QCheckBox>
#include <QPageLayout>
#include <QPageSize>
#include <QTextDocument>
#include <QPdfWriter>
#include <QPainter>
#include <QMenu>
#include <QInputDialog>
#include <QFileDialog>
#include <QButtonGroup>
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

QIcon favoriteIcon(int size);  // ToolPictures.cpp (başlığı freze Tool'u getirir, ad çakışır)
using namespace lathe;

void saveLatheLibrary(const std::vector<Tool> &lib);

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
    // kayıtlı depoya sonradan gelen standart takımlar bir kez eklenir (v0.39 parmak frezeler, v0.82 kılavuzlar)
    if (const int rev = QSettings().value(QStringLiteral("lathe/libraryRev"), 0).toInt(); rev < 4) {
        for (const Tool &c : standardCatalog()) {
            const bool fresh = c.kind == ToolKind::Knurl || c.kind == ToolKind::Polygon || c.kind == ToolKind::Broach;  // v0.95
            if (!fresh && (rev >= 3 || (!c.endMill && !c.tap))) continue;
            bool have = false;
            for (const Tool &t : v) have = have || (t.name == c.name && t.kind == c.kind);
            if (!have) v.push_back(c);
        }
        QSettings().setValue(QStringLiteral("lathe/libraryRev"), 4);
        if (!b.isEmpty()) saveLatheLibrary(v);
    }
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
    // Freze deposuyla aynı düzen: solda tip süzgeci, ortada sekmeli liste, sağda seçili takım, altta seçenekler
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    auto *h = new QHBoxLayout;
    h->setContentsMargins(14, 10, 14, 12);
    h->setSpacing(12);
    lay->addLayout(h, 1);
    auto *typeBox = new QWidget;
    typeBox->setFixedWidth(196);
    auto *fb = new QVBoxLayout(typeBox);
    fb->setContentsMargins(0, 8, 0, 0);
    fb->setSpacing(4);
    auto *typeHead = new QLabel(QStringLiteral("Tipe göre süz"));
    typeHead->setStyleSheet(QStringLiteral("color: palette(dark);"));
    fb->addWidget(typeHead);
    h->addWidget(typeBox);
    auto *left = new QVBoxLayout;
    left->setSpacing(8);
    h->addLayout(left, 1);
    m_tabs = new QTabWidget;
    m_tabs->setDocumentMode(true);
    m_tabs->setUsesScrollButtons(false);
    m_tabs->setIconSize(QSize(20, 20));
    left->addWidget(m_tabs, 1);
    const QStringList tabNames = {QStringLiteral("Torna"), QStringLiteral("Delik"), QStringLiteral("Tahrikli"), QStringLiteral("Sık Kullanılanlar")};
    auto tabIcon = [](ToolKind k) {
        Tool t;
        t.kind = k;
        if (k == ToolKind::Drill) t.dia = 10;
        t.deriveHolder();
        return latheToolIcon(t, 20);
    };
    for (int i : {3, 0, 1, 2}) {  // Sık Kullanılanlar en başta
        auto *t = new QTreeWidget;
        t->setRootIsDecorated(false);
        t->setSortingEnabled(true);
        t->setIconSize(QSize(26, 26));
        t->setStyleSheet(QStringLiteral("QTreeView::item { min-height: 30px; }"));
        t->setSelectionMode(QAbstractItemView::SingleSelection);
        m_trees[i] = t;
        m_tabs->addTab(t, i == 3 ? favoriteIcon(20) : tabIcon(i == 0 ? ToolKind::ODTurn : i == 1 ? ToolKind::Drill : ToolKind::LiveAxial), tabNames[i]);
        connect(t, &QTreeWidget::currentItemChanged, this, [this] { updatePreview(); });
        t->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(t, &QTreeWidget::customContextMenuRequested, this, [this, t](const QPoint &p) {
            const int i = currentIndex();
            if (i < 0) return;
            QMenu m(this);
            m.addAction(favoriteIcon(16), m_lib[size_t(i)].favorite ? QStringLiteral("Sık Kullanılanlardan Çıkar") : QStringLiteral("Sık Kullanılanlara Ekle"), this,
                        [this] { toggleFavorite(); });
            m.exec(t->viewport()->mapToGlobal(p));
        });
        connect(t, &QTreeWidget::itemDoubleClicked, this, [this, selectMode] {
            if (selectMode) {
                chooseCurrent();
            }
        });
    }
    auto *probe = new QWidget;
    m_tabs->addTab(probe, QStringLiteral("Prob"));
    m_tabs->setTabEnabled(4, false);
    m_tabs->setTabToolTip(4, QStringLiteral("SL 2500M'de torna probu yok"));
    // takım tipi süzgeci
    const std::vector<std::pair<ToolKind, QString>> kinds = {
        {ToolKind::ODTurn, QStringLiteral("Dış tornalama")}, {ToolKind::IDTurn, QStringLiteral("İç tornalama (bara)")},
        {ToolKind::ODGroove, QStringLiteral("Dış kanal / yan kanal")}, {ToolKind::IDGroove, QStringLiteral("İç kanal")},
        {ToolKind::Parting, QStringLiteral("Kesme")}, {ToolKind::ODThread, QStringLiteral("Dış diş")},
        {ToolKind::IDThread, QStringLiteral("İç diş")}, {ToolKind::Drill, QStringLiteral("Matkap")},
        {ToolKind::CenterDrill, QStringLiteral("Punta")}, {ToolKind::LiveAxial, QStringLiteral("Tahrikli eksenel")},
        {ToolKind::LiveRadial, QStringLiteral("Tahrikli radyal")}, {ToolKind::Knurl, QStringLiteral("Tırtıl")},
        {ToolKind::Polygon, QStringLiteral("Poligon kafası")}, {ToolKind::Broach, QStringLiteral("Kama kanalı kalemi")}};
    for (const auto &k : kinds) {
        Tool sample;
        sample.kind = k.first;
        if (k.first == ToolKind::IDTurn) { sample.shape = 'C'; sample.noseR = 0.4; }
        if (k.first == ToolKind::ODGroove || k.first == ToolKind::IDGroove || k.first == ToolKind::Parting) { sample.width = 3; sample.depthMax = 8; }
        if (k.first == ToolKind::Knurl) { sample.width = 10; sample.dia = 20; }
        if (k.first == ToolKind::Polygon) { sample.width = 6; sample.dia = 80; }
        if (k.first == ToolKind::Broach) { sample.width = 6; sample.dia = 20; sample.depthMax = 4; }
        if (int(k.first) >= int(ToolKind::Knurl)) sample.deriveHolder();
        auto *b = new QToolButton;
        b->setCheckable(true);  // Freze gibi: hiçbiri basılı değil = hepsi görünür
        b->setFixedHeight(36);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setText(QStringLiteral(" ") + k.second);
        b->setIcon(latheToolIcon(sample, 24));
        b->setIconSize(QSize(26, 26));
        b->setToolTip(QStringLiteral("%1: yalnız bu tipteki takımları göster (birden fazla seçilebilir)").arg(k.second));
        b->setProperty("kind", int(k.first));
        b->setAutoRaise(false);
        connect(b, &QToolButton::toggled, this, [this] {
            if (m_filterNow) m_filterNow();
        });
        fb->addWidget(b);
        m_filters.push_back(b);
    }
    fb->addStretch(1);
    // Sekmelerin sağında arama
    auto *search = new QLineEdit;
    search->setPlaceholderText(QStringLiteral("Takım ara: ad, tutucu, uç kodu…"));
    search->setClearButtonEnabled(true);
    search->addAction(art::line(QStringLiteral("search")), QLineEdit::LeadingPosition);
    search->setFixedWidth(210);
    // Köşe parçası sekme çubuğundan taşmasın diye kenar boşluğu olan bir kutuda
    auto *searchBox = new QWidget;
    auto *sb = new QHBoxLayout(searchBox);
    sb->setContentsMargins(0, 0, 2, 4);
    sb->addWidget(search);
    m_tabs->setCornerWidget(searchBox, Qt::TopRightCorner);

    // Listenin altı: depo işleri
    auto btn = [](const char *icon, const QString &t) {
        auto *b = new QPushButton(art::line(QString::fromUtf8(icon)), t);
        b->setAutoDefault(false);
        return b;
    };
    auto *under = new QHBoxLayout;
    auto *bNew = btn("plus", QStringLiteral("Yeni takım"));
    auto *bCopy = btn("copy", QStringLiteral("Kopyala"));
    auto *bDel = btn("trash-2", QStringLiteral("Sil"));
    auto *bView = btn("panel-left", QStringLiteral("Sütunlar…"));
    bView->setToolTip(QStringLiteral("Listede görünen sütunları seç"));
    under->addWidget(bNew);
    under->addWidget(bCopy);
    under->addWidget(bDel);
    under->addStretch(1);
    under->addWidget(bView);
    under->addSpacing(8);
    m_inch = new QPushButton(QStringLiteral("inç"));
    auto *mm = new QPushButton(QStringLiteral("mm"));
    for (QPushButton *b : {mm, m_inch}) { b->setCheckable(true); b->setAutoDefault(false); b->setMinimumWidth(58); under->addWidget(b); }
    auto *ugr = new QButtonGroup(this);
    ugr->addButton(m_inch);
    ugr->addButton(mm);
    mm->setChecked(true);
    left->addLayout(under);

    // Sağda seçili takım
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("toolCard"));
    card->setStyleSheet(QStringLiteral("#toolCard { background: palette(button); border: 1px solid palette(mid); border-radius: 10px; }"));
    auto *pgl = new QVBoxLayout(card);
    pgl->setContentsMargins(14, 14, 14, 14);
    h->addWidget(card);
    m_preview = new LatheToolPreview;
    m_preview->setFixedSize(230, 270);
    m_prevInfo = new QLabel;
    m_prevInfo->setWordWrap(true);
    m_prevInfo->setFixedWidth(230);
    m_prevInfo->setMinimumHeight(6 * fontMetrics().lineSpacing());  // takım seçilince pencere büyüyüp kaymasın
    m_prevInfo->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    auto *bEdit = btn("pencil", QStringLiteral("Düzenle"));
    m_fav = new QPushButton(favoriteIcon(16), QStringLiteral("Sık Kullanılanlara Ekle"));
    m_fav->setAutoDefault(false);
    m_fav->setToolTip(QStringLiteral("Seçili takımı Sık Kullanılanlar sekmesine ekle ya da oradan çıkar (takım depoda kalır)"));
    connect(m_fav, &QPushButton::clicked, this, [this] { toggleFavorite(); });
    auto *bSel = new QPushButton(QStringLiteral("Bu takımı kullan"));
    bSel->setObjectName(QStringLiteral("ok"));
    bSel->setMinimumHeight(36);
    bSel->setDefault(true);
    bSel->setEnabled(selectMode);
    bSel->setVisible(selectMode);
    pgl->addWidget(m_preview);
    pgl->addWidget(m_prevInfo);
    pgl->addStretch(1);
    pgl->addWidget(bEdit);
    pgl->addWidget(m_fav);
    pgl->addWidget(bSel);

    // Alt çubuk
    auto *foot = new QFrame;
    foot->setObjectName(QStringLiteral("fcBottom"));
    foot->setStyleSheet(dialogFootStyle());
    auto *options = new QToolButton;
    options->setText(QStringLiteral("Seçenekler "));
    options->setPopupMode(QToolButton::InstantPopup);
    auto *om = new QMenu(options);
    QAction *aReset = om->addAction(QStringLiteral("Standart kataloğa döndür"));
    QAction *aAdd = om->addAction(QStringLiteral("Standart takımları ekle (eksik olanlar)"));
    options->setMenu(om);
    auto *bPrint = btn("printer", QStringLiteral("Yazdır"));
    bPrint->setToolTip(QStringLiteral("Görünen takım listesini PDF olarak kaydet"));
    auto *bCancel = new QPushButton(selectMode ? QStringLiteral("İptal") : QStringLiteral("Kapat"));
    bCancel->setAutoDefault(false);
    auto *bHelp = new QPushButton(QStringLiteral("?"));
    bHelp->setAutoDefault(false);
    bHelp->setObjectName(QStringLiteral("help"));
    auto *bottom = new QHBoxLayout(foot);
    bottom->setContentsMargins(12, 7, 12, 7);
    bottom->addWidget(bHelp);
    bottom->addWidget(options);
    bottom->addWidget(bPrint);
    bottom->addStretch(1);
    bottom->addWidget(bCancel);
    lay->addWidget(foot);

    auto filterNow = [this, search] {
        const QString q = search->text().trimmed();
        bool anyKind = false;
        for (QToolButton *b : m_filters) anyKind = anyKind || b->isChecked();
        for (QTreeWidget *t : m_trees) {
            for (int i = 0; i < t->topLevelItemCount(); ++i) {
                QTreeWidgetItem *it = t->topLevelItem(i);
                const int idx = it->data(0, kRoleIdx).toInt();
                bool show = true;
                if (idx >= 0 && idx < int(m_lib.size())) {
                    const Tool &tl = m_lib[idx];
                    if (anyKind) {
                        show = false;
                        for (QToolButton *b : m_filters)
                            if (b->isChecked() && b->property("kind").toInt() == int(tl.kind)) show = true;
                    }
                    if (!q.isEmpty()) {
                        const QString hay = tl.name + QLatin1Char(' ') + tl.holder + QLatin1Char(' ') + tl.insert + QLatin1Char(' ') + toolKindName(tl.kind);
                        show = show && hay.contains(q, Qt::CaseInsensitive);
                    }
                }
                it->setHidden(!show);
            }
            if (t->currentItem() && t->currentItem()->isHidden()) t->setCurrentItem(nullptr);  // görünmeyen takım seçili kalmasın
        }
        updatePreview();
    };
    connect(search, &QLineEdit::textChanged, this, filterNow);
    connect(m_inch, &QPushButton::toggled, this, [this] { refresh(); });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { updateKindButtons(); });
    connect(bView, &QPushButton::clicked, this, [this, bView] {
        QTreeWidget *t = currentTree();
        if (!t) return;
        QMenu m(this);
        for (int c = 1; c < t->columnCount(); ++c) {
            QAction *a = m.addAction(t->headerItem()->text(c));
            a->setCheckable(true);
            a->setChecked(!t->isColumnHidden(c));
            connect(a, &QAction::toggled, t, [t, c](bool on) { t->setColumnHidden(c, !on); });
        }
        m.exec(bView->mapToGlobal(QPoint(0, bView->height())));
    });
    connect(bPrint, &QPushButton::clicked, this, [this] {
        QTreeWidget *t = currentTree();
        if (!t) return;
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Takım listesini PDF olarak kaydet"), QStringLiteral("torna-takim-listesi.pdf"),
                                                          QStringLiteral("PDF (*.pdf)"));
        if (path.isEmpty()) return;
        QString html = QStringLiteral("<h3>FurCam Torna takım deposu: %1</h3><table border=1 cellspacing=0 cellpadding=3><tr>").arg(m_tabs->tabText(m_tabs->currentIndex()));
        for (int c = 0; c < t->columnCount(); ++c)
            if (!t->isColumnHidden(c)) html += QStringLiteral("<th>%1</th>").arg(t->headerItem()->text(c).toHtmlEscaped());
        html += QStringLiteral("</tr>");
        for (int i = 0; i < t->topLevelItemCount(); ++i) {
            QTreeWidgetItem *it = t->topLevelItem(i);
            if (it->isHidden()) continue;
            html += QStringLiteral("<tr>");
            for (int c = 0; c < t->columnCount(); ++c)
                if (!t->isColumnHidden(c)) html += QStringLiteral("<td>%1</td>").arg(it->text(c).toHtmlEscaped());
            html += QStringLiteral("</tr>");
        }
        html += QStringLiteral("</table>");
        QPdfWriter pdf(path);
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setPageOrientation(QPageLayout::Landscape);
        QTextDocument doc;
        doc.setHtml(html);
        doc.setPageSize(QSizeF(pdf.width(), pdf.height()));
        QPainter p(&pdf);
        const double k = pdf.width() / std::max(1.0, doc.idealWidth());
        p.scale(std::min(k, 3.0), std::min(k, 3.0));
        doc.drawContents(&p);
    });
    connect(bHelp, &QPushButton::clicked, this, [this] {
        QMessageBox::information(this, QStringLiteral("Takım deposu"),
                                 QStringLiteral("<b>Sekmeler</b>: Torna, Delik, Tahrikli takımlar ayrı listelenir.<br>"
                                                "<b>Görsel</b>: seçili takım gerçek ölçülü tutucusuyla (SL 2500M: dış kalemler 25x25 kare saplı, "
                                                "iç kalemler yuvarlak saplı bara) çizilir; f, b, ØD ölçüleri gösterilir.<br>"
                                                "<b>Alttaki simgeler</b>: bir tipe basınca yalnız o tip görünür, hiçbiri basılı değilken hepsi görünür.<br>"
                                                "<b>Oluştur / Düzenle / Kopyala</b>: takım penceresini açar (tutucu ölçüleri Diğer sekmesinde).<br>"
                                                "<b>Filtre</b>: Takımlar… ile metin girin, Filtre Kullan ile açıp kapatın.<br>"
                                                "<b>İnç / Milimetre</b>: yalnız gösterim birimi."));
    });
    connect(aAdd, &QAction::triggered, this, [this] {
        int added = 0;
        for (const Tool &c : standardCatalog()) {
            bool have = false;
            for (const Tool &t : m_lib) have = have || (t.name == c.name && t.kind == c.kind);
            if (!have) { m_lib.push_back(c); ++added; }
        }
        saveLatheLibrary(m_lib);
        refresh();
        QMessageBox::information(this, QStringLiteral("Takım Deposu"), QStringLiteral("%1 standart takım eklendi.").arg(added));
    });
    m_filterNow = filterNow;
    // Depo pencere açıkken geri alınır; sekme, süzgeç ve arama adım sayılmaz
    setProperty("fcOnlyKept", true);
    dialogundo::keep(this, &m_lib, [this] {
        QJsonArray a;
        for (const Tool &t : m_lib) a.append(t.toJson());
        return QJsonDocument(a).toJson(QJsonDocument::Compact);
    }, [this] {
        saveLatheLibrary(m_lib);
        refresh();
        updatePreview();
    });

    connect(bNew, &QPushButton::clicked, this, [this] {
        Tool t;
        const int tab = m_tabs->currentIndex() - 1;  // -1: Sık Kullanılanlar
        t.favorite = tab < 0;
        t.kind = tab == 1 ? ToolKind::Drill : tab == 2 ? ToolKind::LiveAxial : ToolKind::ODTurn;
        t.applyIsoInsert(QStringLiteral("CNMG 120408"));
        t.name = QStringLiteral("Yeni takım");
        t.station = 0;
        LatheToolDialog d(t, this, true);
        if (d.exec() != QDialog::Accepted) return;
        m_lib.push_back(t);
        saveLatheLibrary(m_lib);
        refresh();
    });
    auto edit = [this] {
        const int i = currentIndex();
        if (i < 0) return;
        Tool t = m_lib[i];
        LatheToolDialog d(t, this, true);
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
        t.favorite = m_tabs->currentIndex() == 0;
        t.name += QStringLiteral(" (kopya)");
        LatheToolDialog d(t, this, true);
        if (d.exec() != QDialog::Accepted) return;
        m_lib.push_back(t);
        saveLatheLibrary(m_lib);
        refresh();
    });
    connect(aReset, &QAction::triggered, this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Standart Katalog"), QStringLiteral("Depo ISO standart torna kataloğuna döndürülsün mü? (Eklediğiniz takımlar silinir)")) != QMessageBox::Yes) return;
        m_lib = standardCatalog();
        saveLatheLibrary(m_lib);
        refresh();
    });
    connect(bSel, &QPushButton::clicked, this, [this, selectMode] {
        if (!selectMode) return;
        m_selected = currentIndex();
        if (m_selected < 0) {
            QMessageBox::information(this, QStringLiteral("Takım Deposu"), QStringLiteral("Listeden bir takım seçin."));
            return;
        }
        chooseCurrent();
    });
    connect(bCancel, &QPushButton::clicked, this, &QDialog::reject);
    m_tabs->setCurrentIndex(1);
    refresh();
    updateKindButtons();
    if (m_trees[0]->topLevelItemCount() > 0 && !currentTree()->currentItem()) m_trees[0]->setCurrentItem(m_trees[0]->topLevelItem(0));
    updatePreview();
    resize(1250, 700);
}

void LatheToolStoreDialog::chooseCurrent() {
    m_selected = currentIndex();
    if (m_selected < 0) return;
    if (m_assign) {  // ikinci adım: takım penceresi; T burada yazılır, ayarlar yalnız bu programda geçerli
        Tool t = m_lib[size_t(m_selected)];
        t.library = t.name;
        LatheToolDialog d(t, this, false, &m_used);
        if (d.exec() != QDialog::Accepted) {
            m_selected = -1;
            return;
        }
        m_program = t;
        m_program.favorite = false;
    }
    accept();
}

QTreeWidget *LatheToolStoreDialog::currentTree() const {
    const int t = m_tabs->currentIndex();
    return t == 0 ? m_trees[3] : t > 0 && t < 4 ? m_trees[t - 1] : nullptr;
}

int LatheToolStoreDialog::currentIndex() const {
    QTreeWidget *t = currentTree();
    if (!t || !t->currentItem()) return -1;
    const int i = t->currentItem()->data(0, kRoleIdx).toInt();
    return i >= 0 && i < int(m_lib.size()) ? i : -1;
}

Tool LatheToolStoreDialog::selectedTool() const {
    if (m_assign) return m_program;
    return m_selected >= 0 && m_selected < int(m_lib.size()) ? m_lib[m_selected] : Tool();
}

void LatheToolStoreDialog::refresh() {
    const bool inch = m_inch && m_inch->isChecked();
    const double u = inch ? 25.4 : 1.0;
    const QString lu = inch ? QStringLiteral("in") : QStringLiteral("mm");
    auto num = [&](double v, int dec) { return QString::number(v / u, 'f', inch ? dec + 1 : dec); };
    m_trees[0]->setHeaderLabels({QStringLiteral("Takım Tanımı"), QStringLiteral("Sembol"), QStringLiteral("Uç Radyusu (%1)").arg(lu),
                                 QStringLiteral("Kenar Uzunluğu (%1)").arg(lu), QStringLiteral("İç Teğet Çember (%1)").arg(lu),
                                 QStringLiteral("Kenar Açısı"), QStringLiteral("Genişlik (%1)").arg(lu), QStringLiteral("ISO Uç"), QStringLiteral("Tip"),
                                 QStringLiteral("Tutucu"), QStringLiteral("Sap"), QStringLiteral("f (%1)").arg(lu), QStringLiteral("l1 (%1)").arg(lu),
                                 QStringLiteral("En Küçük Delik (%1)").arg(lu)});
    m_trees[3]->setHeaderLabels({QStringLiteral("Takım Tanımı"), QStringLiteral("Tip"), QStringLiteral("Uç"), QStringLiteral("Uç Radyusu (%1)").arg(lu),
                                 QStringLiteral("Çap (%1)").arg(lu), QStringLiteral("Genişlik (%1)").arg(lu), QStringLiteral("Tutucu"), QStringLiteral("Sap")});
    for (int i = 1; i < 3; ++i)
        m_trees[i]->setHeaderLabels({QStringLiteral("Takım Tanımı"), QStringLiteral("Tip"), QStringLiteral("Çap (%1)").arg(lu),
                                     QStringLiteral("Uç Açısı"), QStringLiteral("Tutucu"), QStringLiteral("Uç"), QStringLiteral("Tutucu Çapı (%1)").arg(lu)});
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
        it->setText(0, t.favorite ? t.name + QStringLiteral("  ★") : t.name);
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
            it->setText(9, t.holder);
            it->setText(10, t.shankText());
            setNum(11, t.holderF, num(t.holderF, 1));
            setNum(12, t.holderL, num(t.holderL, 0));
            setNum(13, t.isInternal() ? t.dia : 0, t.isInternal() ? num(t.dia, 0) : QString());
        } else {
            it->setText(1, toolKindName(t.kind) + (t.tap ? QStringLiteral(" · kılavuz x%1").arg(t.pitch) : t.endMill ? QStringLiteral(" · parmak freze") : t.isLive() ? QStringLiteral(" · matkap") : QString()));
            setNum(2, t.dia, num(t.dia, 2));
            setNum(3, t.pointAngle, QString::number(t.pointAngle));
            it->setText(4, t.holder);
            it->setText(5, t.insert);
            setNum(6, t.shankB, num(t.shankB, 0));
        }
        if (t.favorite) {
            it = new NumItem(m_trees[3]);
            it->setData(0, kRoleIdx, i);
            it->setIcon(0, latheToolIcon(t, 22));
            it->setText(0, t.name);
            it->setText(1, toolKindName(t.kind));
            it->setText(2, t.insert);
            const bool groove = t.kind == ToolKind::ODGroove || t.kind == ToolKind::IDGroove || t.kind == ToolKind::Parting;
            const bool hole = tab != 0;
            setNum(3, hole ? 0 : t.noseR, hole ? QString() : num(t.noseR, 1));
            setNum(4, hole || t.isInternal() ? t.dia : 0, hole || t.isInternal() ? num(t.dia, hole ? 2 : 0) : QString());
            setNum(5, groove ? t.width : 0, groove ? num(t.width, 1) : QString());
            it->setText(6, t.holder);
            it->setText(7, t.shankText());
        }
    }
    for (QTreeWidget *t : m_trees) {
        t->setSortingEnabled(true);
        t->sortByColumn(0, Qt::AscendingOrder);
        for (int c = 0; c < t->columnCount(); ++c) t->resizeColumnToContents(c);
    }
    if (m_filterNow) m_filterNow();
}

// Açık sekmedeki takım tiplerinin düğmeleri görünür; sekme değişince filtre kalkar (Freze ile aynı)
void LatheToolStoreDialog::updateKindButtons() {
    const int tree = m_tabs->currentIndex() - 1;  // -1: Sık Kullanılanlar
    for (QToolButton *b : m_filters) {
        const ToolKind k = ToolKind(b->property("kind").toInt());
        bool show = tabOf(k) == tree;
        if (tree < 0) {
            show = false;
            for (const Tool &t : m_lib) show = show || (t.favorite && t.kind == k);
        }
        const QSignalBlocker block(b);
        b->setChecked(false);
        b->setVisible(show);
    }
    if (m_filterNow) m_filterNow();
}

void LatheToolStoreDialog::setProgramTools(const std::map<int, QString> &used) {
    m_assign = true;
    m_used = used;
    if (m_trees[3]->topLevelItemCount() > 0) m_tabs->setCurrentIndex(0);  // sık kullanılan varsa depo oradan açılır
}

void LatheToolStoreDialog::toggleFavorite() {
    const int i = currentIndex();
    if (i < 0) return;
    m_lib[size_t(i)].favorite = !m_lib[size_t(i)].favorite;
    saveLatheLibrary(m_lib);
    refresh();
    if (m_tabs->currentIndex() == 0) updateKindButtons();
    if (QTreeWidget *t = currentTree())  // aynı takım seçili kalsın
        for (int k = 0; k < t->topLevelItemCount(); ++k)
            if (t->topLevelItem(k)->data(0, kRoleIdx).toInt() == i) t->setCurrentItem(t->topLevelItem(k));
    updatePreview();
}

void LatheToolStoreDialog::updatePreview() {
    const int i = currentIndex();
    m_fav->setEnabled(i >= 0);
    m_fav->setText(i >= 0 && m_lib[size_t(i)].favorite ? QStringLiteral("Sık Kullanılanlardan Çıkar") : QStringLiteral("Sık Kullanılanlara Ekle"));
    if (i < 0) {
        m_preview->setTool(nullptr);
        m_prevInfo->setText(QString());
        return;
    }
    m_prevTool = m_lib[size_t(i)];
    m_preview->setTool(&m_prevTool);
    const Tool &t = m_prevTool;
    QString info = QStringLiteral("<b>%1</b><br>%2").arg(t.name.toHtmlEscaped(), toolKindName(t.kind));
    if (!t.holder.isEmpty()) info += QStringLiteral("<br>Tutucu: %1").arg(t.holder.toHtmlEscaped());
    info += QStringLiteral("<br>Sap: %1 · l1 %2 mm").arg(t.shankText()).arg(t.holderL, 0, 'f', 0);
    if (!t.insert.isEmpty()) info += QStringLiteral("<br>Uç: %1").arg(t.insert.toHtmlEscaped());
    m_prevInfo->setText(info);
}
