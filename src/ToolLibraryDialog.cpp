#include "ToolLibraryDialog.h"
#include "DialogUndo.h"
#include "Art.h"
#include "Theme.h"
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFrame>
#include <QLineEdit>
#include <QScrollArea>
#include <QInputDialog>
#include <QKeySequence>

#include "ToolEditDialog.h"
#include "ToolPictures.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QSettings>
#include <QTabBar>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
// Sayısal sütunlarda doğru sıralama: değer UserRole'de, boş hücre en sonda
class NumItem : public QTableWidgetItem {
public:
    NumItem(const QString &text, double v) : QTableWidgetItem(text) {
        setData(Qt::UserRole, v);
        setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    bool operator<(const QTableWidgetItem &o) const override {
        const QVariant a = data(Qt::UserRole), b = o.data(Qt::UserRole);
        if (a.isValid() && b.isValid()) return a.toDouble() < b.toDouble();
        return QTableWidgetItem::operator<(o);
    }
};

const char *kColNames[] = {"Takım Tanımı", "Max Kesme Boyu", "Çap", "Uç Açısı", "Takım Kesme Boyu", "Küçük Çap", "Köşe Radyusu", "Diş Açısı",
                           "Adım", "Ağız", "Takım No", "Cep", "Bağlama", "Açıklama"};
constexpr int kRoleIndex = Qt::UserRole + 1;

bool hasAngle(ToolType t) {
    switch (t) {
    case ToolType::Drill:
    case ToolType::Chamfer:
    case ToolType::Engraver:
    case ToolType::TaperMill:
    case ToolType::Dovetail:
    case ToolType::CenterDrill:
    case ToolType::Countersink: return true;
    default: return false;
    }
}
}  // namespace

ToolLibraryDialog::ToolLibraryDialog(const ToolLibrary &lib, QWidget *parent, Mode mode, ToolCategory cat, int preselect)
    : QDialog(parent), m_lib(lib), m_mode(mode), m_selected(preselect) {
    setWindowTitle(QStringLiteral("Takım deposu"));
    resize(1180, 680);
    m_hidden.assign(CCount, false);
    QSettings st;
    const QStringList hid = st.value(QStringLiteral("toolLibrary/hiddenColumns")).toStringList();
    for (const QString &h : hid)
        if (h.toInt() >= 0 && h.toInt() < CCount) m_hidden[static_cast<size_t>(h.toInt())] = true;
    m_inch = st.value(QStringLiteral("toolLibrary/inch"), false).toBool();

    // Sekmeler
    m_tabs = new QTabBar;
    m_tabs->setExpanding(false);
    m_tabs->setIconSize(QSize(18, 18));
    m_tabs->addTab(favoriteIcon(18), QStringLiteral("  Sık Kullanılanlar  "));
    for (ToolCategory c : {ToolCategory::Milling, ToolCategory::Hole, ToolCategory::Probe, ToolCategory::Additive})
        m_tabs->addTab(toolCategoryIcon(c, 18), QStringLiteral("  %1  ").arg(toolCategoryName(c)));
    showCategory(cat);

    m_table = new QTableWidget;
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setIconSize(QSize(24, 24));
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(30);
    m_table->setAlternatingRowColors(false);
    m_table->setShowGrid(false);
    m_table->setSortingEnabled(true);
    m_table->horizontalHeader()->setSectionsMovable(true);
    m_table->horizontalHeader()->setHighlightSections(false);
    

    // Solda takım tipi süzgeci
    m_filterRow = new QVBoxLayout;
    m_filterRow->setContentsMargins(0, 0, 4, 0);
    m_filterRow->setSpacing(4);
    m_typeButtons = new QButtonGroup(this);
    m_typeButtons->setExclusive(false);
    auto *typeBox = new QWidget;
    auto *tb = new QVBoxLayout(typeBox);
    tb->setContentsMargins(0, 0, 0, 0);
    auto *typeHead = new QLabel(QStringLiteral("Tipe göre süz"));
    typeHead->setStyleSheet(QStringLiteral("color: palette(dark);"));
    tb->addWidget(typeHead);
    tb->addLayout(m_filterRow);
    tb->addStretch(1);
    auto *typeScroll = new QScrollArea;
    typeScroll->setWidget(typeBox);
    typeScroll->setWidgetResizable(true);
    typeScroll->setFrameShape(QFrame::NoFrame);
    typeScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    typeScroll->setFixedWidth(196);

    m_inchBtn = new QPushButton(QStringLiteral("inç"));
    m_mmBtn = new QPushButton(QStringLiteral("mm"));
    for (QPushButton *b : {m_mmBtn, m_inchBtn}) {
        b->setCheckable(true);
        b->setMinimumWidth(58);
    }
    auto *unitGroup = new QButtonGroup(this);
    unitGroup->addButton(m_inchBtn);
    unitGroup->addButton(m_mmBtn);
    (m_inch ? m_inchBtn : m_mmBtn)->setChecked(true);

    // Üst sıra: sekmeler ve arama
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Takım ara: Ø10, küre, M8…"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(art::line(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_search->setFixedWidth(240);
    auto *topRow = new QHBoxLayout;
    topRow->addWidget(m_tabs, 1);
    topRow->addWidget(m_search);

    // Listenin altı: depo işleri
    m_create = new QPushButton(art::line(QStringLiteral("plus")), QStringLiteral("Yeni takım"));
    m_copy = new QPushButton(art::line(QStringLiteral("copy")), QStringLiteral("Kopyala"));
    m_delete = new QPushButton(art::line(QStringLiteral("trash-2")), QStringLiteral("Sil"));
    m_filterSet = new QPushButton(art::line(QStringLiteral("funnel")), QStringLiteral("Çap süzgeci…"));
    m_filterSet->setToolTip(QStringLiteral("Çap aralığına ve metne göre süzgeç ayarla"));
    m_filterUse = new QPushButton(QStringLiteral("Süzgeç açık"));
    m_filterUse->setToolTip(QStringLiteral("Ayarlanan süzgeci uygula ya da kapat"));
    m_filterUse->setCheckable(true);
    m_view = new QPushButton(QStringLiteral("Sütunlar…"));
    m_view->setToolTip(QStringLiteral("Listede görünen sütunları seç"));
    auto *under = new QHBoxLayout;
    under->addWidget(m_create);
    under->addWidget(m_copy);
    under->addWidget(m_delete);
    under->addStretch(1);
    under->addWidget(m_filterSet);
    under->addWidget(m_filterUse);
    under->addWidget(m_view);
    under->addSpacing(8);
    under->addWidget(m_mmBtn);
    under->addWidget(m_inchBtn);
    auto *center = new QVBoxLayout;
    center->setSpacing(8);
    center->addWidget(m_table, 1);
    center->addLayout(under);

    // Sağda seçili takım: resim, ölçüler, düzenle, kullan
    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("toolCard"));
    card->setStyleSheet(QStringLiteral("#toolCard { background: palette(button); border: 1px solid palette(mid); border-radius: 10px; }"));
    card->setFixedWidth(232);
    auto *pl = new QVBoxLayout(card);
    pl->setContentsMargins(14, 14, 14, 14);
    m_prev = new QLabel;
    m_prev->setFixedSize(202, 300);
    m_prev->setAlignment(Qt::AlignCenter);
    m_prevInfo = new QLabel;
    m_prevInfo->setWordWrap(true);
    m_edit = new QPushButton(art::line(QStringLiteral("pencil")), QStringLiteral("Düzenle"));
    m_fav = new QPushButton(favoriteIcon(16), QStringLiteral("Sık Kullanılanlara Ekle"));
    m_fav->setToolTip(QStringLiteral("Seçili takımı Sık Kullanılanlar sekmesine ekle ya da oradan çıkar (takım depoda kalır)."));
    m_select = new QPushButton(QStringLiteral("Bu takımı kullan"));
    m_select->setObjectName(QStringLiteral("ok"));
    m_select->setMinimumHeight(36);
    m_select->setVisible(mode == Mode::Select);
    pl->addWidget(m_prev);
    pl->addWidget(m_prevInfo);
    pl->addStretch(1);
    pl->addWidget(m_edit);
    pl->addWidget(m_fav);
    pl->addWidget(m_select);

    auto *mid = new QHBoxLayout;
    mid->setSpacing(12);
    mid->addWidget(typeScroll);
    mid->addLayout(center, 1);
    mid->addWidget(card);

    // Alt çubuk
    auto *foot = new QFrame;
    foot->setObjectName(QStringLiteral("fcBottom"));
    foot->setStyleSheet(dialogFootStyle());
    auto *options = new QToolButton;
    options->setText(QStringLiteral("Seçenekler "));
    options->setPopupMode(QToolButton::InstantPopup);
    options->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto *om = new QMenu(options);
    om->addAction(QStringLiteral("Dosyadan yükle…"), this, &ToolLibraryDialog::loadFile);
    om->addAction(QStringLiteral("Dosyaya kaydet…"), this, &ToolLibraryDialog::saveFile);
    om->addSeparator();
    om->addAction(QStringLiteral("Standart takımları ekle (eksik olanlar)"), this, &ToolLibraryDialog::addDefaults);
    options->setMenu(om);
    auto *print = new QPushButton(art::line(QStringLiteral("printer")), QStringLiteral("Yazdır"));
    print->setToolTip(QStringLiteral("Görünen takım listesini PDF olarak kaydet."));
    m_cancel = new QPushButton(mode == Mode::Select ? QStringLiteral("İptal") : QStringLiteral("Kapat"));
    auto *helpB = new QPushButton(QStringLiteral("?"));
    helpB->setObjectName(QStringLiteral("help"));
    auto *bottom = new QHBoxLayout(foot);
    bottom->setContentsMargins(12, 7, 12, 7);
    bottom->addWidget(helpB);
    bottom->addWidget(options);
    bottom->addWidget(print);
    bottom->addStretch();
    bottom->addWidget(m_cancel);
    for (QPushButton *b : {m_create, m_copy, m_delete, m_filterSet, m_filterUse, m_view, m_edit, m_fav, m_mmBtn, m_inchBtn, print, helpB, m_cancel}) b->setAutoDefault(false);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    auto *body = new QVBoxLayout;
    body->setContentsMargins(14, 10, 14, 12);
    body->setSpacing(8);
    body->addLayout(topRow);
    body->addLayout(mid, 1);
    lay->addLayout(body, 1);
    lay->addWidget(foot);
    connect(m_search, &QLineEdit::textChanged, this, &ToolLibraryDialog::refresh);

    connect(m_tabs, &QTabBar::currentChanged, this, [this] {
        // Önceki sekmede seçili takım bu sekmede yoksa seçim kalkar (yoksa selectNumber eski sekmeye geri atlar)
        const Tool *sel = m_lib.find(m_selected);
        if (!sel || (favTab() ? !sel->favorite : sel->category() != category())) m_selected = 0;
        rebuildFilterButtons();
        refresh();
    });
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &ToolLibraryDialog::updateButtons);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this] {
        if (m_mode == Mode::Select) choose();
        else if (!m_readOnly) editTool();
    });
    connect(m_view, &QPushButton::clicked, this, &ToolLibraryDialog::chooseColumns);
    connect(m_create, &QPushButton::clicked, this, &ToolLibraryDialog::createTool);
    connect(m_edit, &QPushButton::clicked, this, &ToolLibraryDialog::editTool);
    connect(m_delete, &QPushButton::clicked, this, &ToolLibraryDialog::removeTool);
    connect(m_copy, &QPushButton::clicked, this, &ToolLibraryDialog::copyTool);
    connect(m_fav, &QPushButton::clicked, this, &ToolLibraryDialog::toggleFavorite);
    m_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_table, &QTableWidget::customContextMenuRequested, this, [this](const QPoint &p) {
        if (m_readOnly || currentIndex() < 0) return;
        QMenu m(this);
        m.addAction(m_fav->icon(), m_lib.tools[static_cast<size_t>(currentIndex())].favorite ? QStringLiteral("Sık Kullanılanlardan Çıkar") : QStringLiteral("Sık Kullanılanlara Ekle"), this,
                    &ToolLibraryDialog::toggleFavorite);
        m.exec(m_table->viewport()->mapToGlobal(p));
    });
    connect(m_filterSet, &QPushButton::clicked, this, &ToolLibraryDialog::filterDialog);
    connect(m_filterUse, &QPushButton::toggled, this, &ToolLibraryDialog::refresh);
    connect(m_inchBtn, &QPushButton::toggled, this, [this](bool on) {
        m_inch = on;
        QSettings().setValue(QStringLiteral("toolLibrary/inch"), on);
        refresh();
    });
    connect(print, &QPushButton::clicked, this, &ToolLibraryDialog::printList);
    connect(m_select, &QPushButton::clicked, this, &ToolLibraryDialog::choose);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(helpB, &QPushButton::clicked, this, &ToolLibraryDialog::help);

    rebuildFilterButtons();
    refresh();
    if (preselect > 0) selectNumber(preselect);
    updateButtons();
    keepLibrary();
}

void ToolLibraryDialog::markModified() {
    m_modified = true;
    if (m_path.isEmpty()) return;
    QString err;
    if (!m_lib.save(m_path, &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
}

// Depo pencere açıkken geri alınır; sekme, süzgeç ve arama adım sayılmaz
void ToolLibraryDialog::keepLibrary() {
    setProperty("fcOnlyKept", true);
    dialogundo::keep(this, &m_lib, [this] {
        QJsonArray a;
        for (const Tool &t : m_lib.tools) a.append(t.toJson());
        return QJsonDocument(a).toJson(QJsonDocument::Compact);
    }, [this] {
        markModified();
        rebuildFilterButtons();
        refresh();
    });
}

void ToolLibraryDialog::setReadOnly(bool ro) {
    m_readOnly = ro;
    updateButtons();
}

void ToolLibraryDialog::setMachine(MaterialGroup material, int maxRpm, int atcSize) {
    m_material = material;
    m_maxRpm = maxRpm;
    m_atcSize = atcSize;
    refresh();
}

void ToolLibraryDialog::setStoragePath(const QString &p) {
    m_path = p;
    setWindowTitle(QStringLiteral("Takım deposu (%1)").arg(QDir::toNativeSeparators(p)));
}

ToolCategory ToolLibraryDialog::category() const { return static_cast<ToolCategory>(std::max(0, m_tabs->currentIndex() - 1)); }

bool ToolLibraryDialog::favTab() const { return m_tabs->currentIndex() == 0; }

void ToolLibraryDialog::showCategory(ToolCategory c) { m_tabs->setCurrentIndex(static_cast<int>(c) + 1); }

void ToolLibraryDialog::showFavorites() { m_tabs->setCurrentIndex(0); }

void ToolLibraryDialog::setProgramTools(const std::map<int, QString> &used) {
    m_assign = true;
    m_used = used;
    for (const Tool &t : m_lib.tools)  // sık kullanılan varsa depo oradan açılır
        if (t.favorite) {
            showFavorites();
            break;
        }
}

void ToolLibraryDialog::toggleFavorite() {
    const int idx = currentIndex();
    if (idx < 0) return;
    Tool &t = m_lib.tools[static_cast<size_t>(idx)];
    t.favorite = !t.favorite;
    markModified();
    if (favTab()) {
        m_selected = 0;  // listeden çıktı: seçim kalksın, sekme değişmesin
        rebuildFilterButtons();
    }
    refresh();
}

std::vector<ToolLibraryDialog::Col> ToolLibraryDialog::columnsFor(ToolCategory c) const {
    switch (c) {
    case ToolCategory::Milling:
        return {CName, CMaxCut, CDia, CAngle, CFlute, CSmall, CCornerR, CThreadAngle, CFlutes, CMount, CDesc};
    case ToolCategory::Hole: return {CName, CMaxCut, CDia, CAngle, CFlute, CSmall, CPitch, CThreadAngle, CFlutes, CMount, CDesc};
    case ToolCategory::Probe: return {CName, CMaxCut, CDia, CFlute, CMount, CDesc};
    case ToolCategory::Additive: return {CName, CMaxCut, CDia, CSmall, CDesc};
    }
    return {};
}

std::vector<ToolLibraryDialog::Col> ToolLibraryDialog::shownColumns() const {
    if (favTab()) return {CName, CMaxCut, CDia, CAngle, CFlute, CCornerR, CPitch, CFlutes, CMount, CDesc};
    return columnsFor(category());
}

void ToolLibraryDialog::rebuildFilterButtons() {
    for (QAbstractButton *b : m_typeButtons->buttons()) {
        m_typeButtons->removeButton(b);
        delete b;
    }
    std::vector<ToolType> types = toolTypesIn(category());
    if (favTab()) {  // yalnız sık kullanılanlarda bulunan tipler
        types.clear();
        for (const Tool &t : m_lib.tools)
            if (t.favorite && std::find(types.begin(), types.end(), t.type) == types.end()) types.push_back(t.type);
        std::sort(types.begin(), types.end());
    }
    for (ToolType t : types) {
        auto *b = new QToolButton;
        b->setIcon(toolTypeIcon(t, 30));
        b->setIconSize(QSize(26, 26));
        b->setText(QStringLiteral(" ") + toolTypeName(t));
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setCheckable(true);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setFixedHeight(36);
        b->setToolTip(QStringLiteral("%1: yalnız bu tipteki takımları göster (birden fazla seçilebilir)").arg(toolTypeName(t)));
        m_typeButtons->addButton(b, static_cast<int>(t));
        m_filterRow->addWidget(b);
        connect(b, &QToolButton::toggled, this, &ToolLibraryDialog::refresh);
    }
}

bool ToolLibraryDialog::passesFilter(const Tool &t) const {
    if (favTab() ? !t.favorite : t.category() != category()) return false;
    bool any = false, hit = false;
    for (QAbstractButton *b : m_typeButtons->buttons())
        if (b->isChecked()) {
            any = true;
            if (m_typeButtons->id(b) == static_cast<int>(t.type)) hit = true;
        }
    if (any && !hit) return false;
    // Arama kutusu: her sözcük adda, açıklamada, tipte ya da tutucuda geçmeli (Ø10 = D10)
    for (QString w : m_search->text().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const QString hay = t.name + QLatin1Char(' ') + t.description + QLatin1Char(' ') + toolTypeName(t.type) + QLatin1Char(' ') + t.mountName + QLatin1Char(' ') + t.holder.name;
        if (w.startsWith(QChar(0x00D8)) || w.startsWith(QChar(0x00F8))) {
            bool num = false;
            const double d = w.mid(1).replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&num);
            if (num ? std::abs(t.diameter - d) > 1e-6 : w.size() > 1) return false;
        } else if (!hay.contains(w, Qt::CaseInsensitive)) return false;
    }
    if (m_filterUse->isChecked()) {
        if (!m_fText.isEmpty() && !t.name.contains(m_fText, Qt::CaseInsensitive) && !t.description.contains(m_fText, Qt::CaseInsensitive))
            return false;
        if (m_fMin > 0 && t.diameter < m_fMin - 1e-9) return false;
        if (m_fMax > 0 && t.diameter > m_fMax + 1e-9) return false;
    }
    return true;
}

void ToolLibraryDialog::refresh() {
    const int keep = m_table->currentRow() >= 0 ? m_selected : m_selected;
    const auto cols = shownColumns();
    const QLocale loc(QLocale::Turkish, QLocale::Turkey);
    const double k = m_inch ? 1.0 / 25.4 : 1.0;
    auto num = [&](double v, bool length, bool show) -> QTableWidgetItem * {
        if (!show) return new NumItem(QString(), -1);
        const double d = length ? v * k : v;
        return new NumItem(loc.toString(d, 'g', m_inch && length ? 4 : 6), d);
    };
    m_table->setSortingEnabled(false);
    m_table->clear();
    m_table->setColumnCount(static_cast<int>(cols.size()));
    QStringList hdr;
    for (Col c : cols) hdr << QString::fromUtf8(kColNames[c]);
    m_table->setHorizontalHeaderLabels(hdr);
    std::vector<int> rows;
    for (int i = 0; i < static_cast<int>(m_lib.tools.size()); ++i)
        if (passesFilter(m_lib.tools[static_cast<size_t>(i)])) rows.push_back(i);
    m_table->setRowCount(static_cast<int>(rows.size()));
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const Tool &t = m_lib.tools[static_cast<size_t>(rows[static_cast<size_t>(r)])];
        for (int ci = 0; ci < static_cast<int>(cols.size()); ++ci) {
            QTableWidgetItem *it = nullptr;
            switch (cols[static_cast<size_t>(ci)]) {
            case CName:
                it = new QTableWidgetItem(toolTypeIcon(t.type, 24), t.favorite && !favTab() ? t.name + QStringLiteral("  ★") : t.name);
                it->setData(kRoleIndex, rows[static_cast<size_t>(r)]);
                it->setToolTip(QStringLiteral("%1 — %2").arg(toolTypeName(t.type), t.description));
                break;
            case CMaxCut: it = num(t.stickout, true, true); break;
            case CDia: it = num(t.diameter, true, true); break;
            case CAngle: it = num(t.pointAngle, false, hasAngle(t.type)); break;
            case CFlute: it = num(t.fluteLength, true, t.type != ToolType::Probe); break;
            case CSmall: it = num(t.smallDiameter, true, t.smallDiameter > 1e-9); break;
            case CCornerR: it = num(t.cornerRadius, true, t.cornerRadius > 1e-9); break;
            case CThreadAngle: it = num(t.threadAngle, false, t.type == ToolType::ThreadMill || t.type == ToolType::Tap); break;
            case CPitch: it = num(t.pitch, true, t.pitch > 1e-9); break;
            case CFlutes: it = num(t.flutes, false, t.type != ToolType::Probe && t.type != ToolType::Nozzle); break;
            case CNumber: {
                it = num(t.number, false, true);
                it->setText(QStringLiteral("T%1").arg(t.number));
                it->setTextAlignment(Qt::AlignCenter);
                QFont f = it->font();
                f.setBold(true);
                it->setFont(f);
                it->setToolTip(QStringLiteral("Takım numarası. Değiştirmek için çift tıklayın ya da F2."));
                break;
            }
            case CPocket: {
                it = num(t.atcPocket(), false, true);
                if (t.atcPocket() > m_atcSize) {
                    it->setForeground(QColor(200, 0, 0));
                    it->setToolTip(QStringLiteral("Makinede %1 cep var: bu takım elle takılmalı.").arg(m_atcSize));
                }
                break;
            }
            case CMount: it = new QTableWidgetItem(t.mountName.isEmpty() ? t.holder.name : t.mountName); break;
            case CDesc: it = new QTableWidgetItem(t.description); break;
            default: it = new QTableWidgetItem; break;
            }
            it->setData(kRoleIndex, rows[static_cast<size_t>(r)]);  // satırın her hücresi takımı bilir (sütun sırası değişebilir)
            m_table->setItem(r, ci, it);
        }
    }
    m_table->setSortingEnabled(true);
    m_table->resizeColumnsToContents();
    for (int ci = 0; ci < static_cast<int>(cols.size()); ++ci) {
        m_table->setColumnHidden(ci, m_hidden[static_cast<size_t>(cols[static_cast<size_t>(ci)])]);
        const Col cc = cols[static_cast<size_t>(ci)];
        m_table->setColumnWidth(ci, cc == CNumber ? 70 : std::max(m_table->columnWidth(ci) + 14, cc == CName ? 230 : 60));
    }
    if (keep > 0) selectNumber(keep);
    updateButtons();
}

void ToolLibraryDialog::selectNumber(int number) {
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QTableWidgetItem *it = m_table->item(r, 0);
        if (!it) continue;
        const int idx = it->data(kRoleIndex).toInt();
        if (idx >= 0 && idx < static_cast<int>(m_lib.tools.size()) && m_lib.tools[static_cast<size_t>(idx)].number == number) {
            m_table->selectRow(r);
            m_table->scrollToItem(m_table->item(r, 0));
            return;
        }
    }
    // Başka sekmedeyse o sekmeye geç
    if (const Tool *t = m_lib.find(number))
        if (favTab() || t->category() != category()) {
            m_selected = number;
            showCategory(t->category());
        }
}

int ToolLibraryDialog::currentIndex() const {
    const int r = m_table->currentRow();
    if (r < 0 || !m_table->item(r, 0) || m_table->selectedItems().isEmpty()) return -1;
    const int idx = m_table->item(r, 0)->data(kRoleIndex).toInt();
    return idx >= 0 && idx < static_cast<int>(m_lib.tools.size()) ? idx : -1;
}

void ToolLibraryDialog::updateButtons() {
    const int idx = currentIndex();
    if (idx >= 0) m_selected = m_lib.tools[static_cast<size_t>(idx)].number;
    m_create->setEnabled(!m_readOnly);
    m_edit->setEnabled(!m_readOnly && idx >= 0);
    m_delete->setEnabled(!m_readOnly && idx >= 0);
    m_copy->setEnabled(!m_readOnly && idx >= 0);
    m_fav->setEnabled(!m_readOnly && idx >= 0);
    m_fav->setText(idx >= 0 && m_lib.tools[static_cast<size_t>(idx)].favorite ? QStringLiteral("Sık Kullanılanlardan Çıkar") : QStringLiteral("Sık Kullanılanlara Ekle"));
    m_select->setEnabled(m_mode == Mode::Select && idx >= 0);
    if (m_prev) {
        if (idx >= 0) {
            const Tool &t = m_lib.tools[static_cast<size_t>(idx)];
            m_prev->setPixmap(toolProfilePicture(t, ToolDim::None, 202, 300, true));
            m_prevInfo->setText(QStringLiteral("<b>%1</b><br>Ø%2 mm · taşma %3 mm<br>%4").arg(t.name.toHtmlEscaped()).arg(t.diameter, 0, 'g', 4).arg(t.stickout, 0, 'g', 4).arg(t.holder.name.toHtmlEscaped()));
        } else {
            m_prev->clear();
            m_prevInfo->setText(favTab() && m_table->rowCount() == 0 ? QStringLiteral("Bu liste boş. Freze / Delik sekmesinde takımı seçip \"Sık Kullanılanlara Ekle\" deyin.") : QStringLiteral("Takım seçin"));
        }
    }
}

bool ToolLibraryDialog::runEditor(Tool &t) {
    ToolEditDialog dlg(t, &m_lib, this, m_material, m_maxRpm, m_atcSize);
    dlg.setDepotMode();  // depo takımının T numarası yoktur; içerideki numara yalnız kayıt sırasıdır
    if (dlg.exec() != QDialog::Accepted) return false;
    const int id = t.number;
    t = dlg.tool();
    t.number = id;
    return true;
}

void ToolLibraryDialog::createTool() {
    Tool t;
    t.number = m_lib.nextFreeNumber();
    const auto types = toolTypesIn(category());
    t.type = types.front();
    // Solda tek bir tip seçiliyse o tiple başla
    for (QAbstractButton *b : m_typeButtons->buttons())
        if (b->isChecked()) {
            t.type = static_cast<ToolType>(m_typeButtons->id(b));
            break;
        }
    if (t.type == ToolType::BallEndMill || t.type == ToolType::Lollipop) t.cornerRadius = t.diameter / 2;
    if (t.type == ToolType::Chamfer) t.pointAngle = 90;
    if (t.type == ToolType::Probe) {
        t.diameter = 4;
        t.shankDiameter = 16;
        t.fluteLength = 25;
        t.stickout = 50;
        t.coolant = Coolant::None;
    }
    t.favorite = favTab();
    t.mountName = t.holder.name;
    t.name = QStringLiteral("Yeni %1").arg(toolTypeName(t.type).toLower());
    if (!runEditor(t)) return;
    m_lib.tools.push_back(t);
    markModified();
    m_selected = t.number;
    refresh();
}

void ToolLibraryDialog::editTool() {
    const int idx = currentIndex();
    if (idx < 0) return;
    Tool t = m_lib.tools[static_cast<size_t>(idx)];
    if (!runEditor(t)) return;
    m_lib.tools[static_cast<size_t>(idx)] = t;
    markModified();
    m_selected = t.number;
    if (!favTab() && t.category() != category()) showCategory(t.category());
    refresh();
}

void ToolLibraryDialog::copyTool() {
    const int idx = currentIndex();
    if (idx < 0) return;
    Tool t = m_lib.tools[static_cast<size_t>(idx)];
    t.number = m_lib.nextFreeNumber();
    t.offset = 0;
    t.pocket = 0;
    t.favorite = favTab();
    t.name += QStringLiteral(" (kopya)");
    if (!runEditor(t)) return;
    m_lib.tools.push_back(t);
    markModified();
    m_selected = t.number;
    refresh();
}

void ToolLibraryDialog::removeTool() {
    const int idx = currentIndex();
    if (idx < 0) return;
    const Tool &t = m_lib.tools[static_cast<size_t>(idx)];
    if (QMessageBox::question(this, QStringLiteral("Takımı sil"), QStringLiteral("%1 silinsin mi?").arg(t.name)) != QMessageBox::Yes)
        return;
    m_lib.tools.erase(m_lib.tools.begin() + idx);
    markModified();
    m_selected = 0;
    refresh();
}

void ToolLibraryDialog::chooseColumns() {
    QMenu menu(this);
    for (Col c : shownColumns()) {
        if (c == CName) continue;
        QAction *a = menu.addAction(QString::fromUtf8(kColNames[c]));
        a->setCheckable(true);
        a->setChecked(!m_hidden[static_cast<size_t>(c)]);
        a->setData(static_cast<int>(c));
    }
    QAction *a = menu.exec(m_view->mapToGlobal(QPoint(0, m_view->height())));
    if (!a) return;
    m_hidden[static_cast<size_t>(a->data().toInt())] = !a->isChecked();
    QStringList hid;
    for (int i = 0; i < CCount; ++i)
        if (m_hidden[static_cast<size_t>(i)]) hid << QString::number(i);
    QSettings().setValue(QStringLiteral("toolLibrary/hiddenColumns"), hid);
    refresh();
}

void ToolLibraryDialog::filterDialog() {
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Takım filtresi"));
    auto *f = new QFormLayout(&d);
    auto *text = new QLineEdit(m_fText);
    text->setPlaceholderText(QStringLiteral("ad veya açıklamada geçen metin"));
    auto *mn = new QDoubleSpinBox;
    auto *mx = new QDoubleSpinBox;
    for (QDoubleSpinBox *s : {mn, mx}) {
        s->setRange(0, 500);
        s->setDecimals(3);
        s->setSuffix(QStringLiteral(" mm"));
        s->setSpecialValueText(QStringLiteral("—"));
    }
    mn->setValue(m_fMin);
    mx->setValue(m_fMax);
    f->addRow(QStringLiteral("Metin"), text);
    f->addRow(QStringLiteral("Çap en az"), mn);
    f->addRow(QStringLiteral("Çap en çok"), mx);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    m_fText = text->text().trimmed();
    m_fMin = mn->value();
    m_fMax = mx->value();
    if (!m_filterUse->isChecked()) m_filterUse->setChecked(true);  // refresh tetikler
    else refresh();
}

void ToolLibraryDialog::loadFile() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Takım kütüphanesi aç"), {},
                                                      QStringLiteral("Takım kütüphanesi (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    ToolLibrary lib;
    if (!lib.load(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Hata"), err);
        return;
    }
    m_lib = lib;
    markModified();
    refresh();
}

void ToolLibraryDialog::saveFile() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Takım kütüphanesini kaydet"), QStringLiteral("takimlar.json"),
                                                      QStringLiteral("Takım kütüphanesi (*.json)"));
    if (path.isEmpty()) return;
    QString err;
    if (!m_lib.save(path, &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
}

void ToolLibraryDialog::addDefaults() {
    int added = 0;
    for (Tool t : ToolLibrary::standard().tools) {
        bool exists = false;
        for (const Tool &o : m_lib.tools)
            if (o.name == t.name) exists = true;
        if (exists) continue;
        if (m_lib.find(t.number)) t.number = m_lib.nextFreeNumber();
        m_lib.tools.push_back(t);
        ++added;
    }
    if (added) markModified();
    refresh();
    QMessageBox::information(this, QStringLiteral("Örnek takımlar"), QStringLiteral("%1 takım eklendi.").arg(added));
}

void ToolLibraryDialog::printList() {
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Takım listesini PDF olarak kaydet"),
                                                      QStringLiteral("takim-listesi.pdf"), QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty()) return;
    QPdfWriter pdf(path);
    pdf.setPageSize(QPageSize(QPageSize::A4));
    pdf.setPageOrientation(QPageLayout::Landscape);
    pdf.setResolution(150);
    QPainter p(&pdf);
    const int W = pdf.width();
    QFont f = p.font();
    f.setPointSizeF(13);
    f.setBold(true);
    p.setFont(f);
    int y = 40;
    p.drawText(0, y, QStringLiteral("FurCAM takım listesi — %1").arg(favTab() ? QStringLiteral("Sık Kullanılanlar") : toolCategoryName(category())));
    y += 30;
    f.setPointSizeF(8.5);
    p.setFont(f);
    std::vector<int> visCols;
    for (int c = 0; c < m_table->columnCount(); ++c)
        if (!m_table->isColumnHidden(c)) visCols.push_back(c);
    if (visCols.empty()) return;
    const int first = W * 28 / 100;
    const int other = visCols.size() > 1 ? (W - first) / static_cast<int>(visCols.size() - 1) : 0;
    auto colX = [&](size_t i) { return i == 0 ? 0 : first + static_cast<int>(i - 1) * other; };
    for (size_t i = 0; i < visCols.size(); ++i) p.drawText(colX(i), y, m_table->horizontalHeaderItem(visCols[i])->text());
    f.setBold(false);
    p.setFont(f);
    y += 8;
    p.drawLine(0, y, W, y);
    y += 22;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        if (y > pdf.height() - 30) {
            pdf.newPage();
            y = 40;
        }
        for (size_t i = 0; i < visCols.size(); ++i)
            if (const QTableWidgetItem *it = m_table->item(r, visCols[i])) p.drawText(colX(i), y, it->text());
        y += 20;
    }
}

void ToolLibraryDialog::help() {
    QMessageBox::information(
        this, QStringLiteral("Takım deposu"),
        QStringLiteral("<b>Sekmeler</b>: Freze, Delik, Prob, Eklemeli takımlar ayrı listelenir.<br>"
                       "<b>Sıralama</b>: sütun başlığına tıklayın.<br>"
                       "<b>Alttaki simgeler</b>: yalnız seçili takım tiplerini gösterir (birden fazla seçilebilir).<br>"
                       "<b>Oluştur / Düzenle / Kopyala</b>: takım penceresini açar. Çift tık da düzenler%1.<br>"
                       "<b>Filtre</b>: Takımlar… ile ad / çap aralığı girin, Filtre Kullan ile açıp kapatın.<br>"
                       "<b>İnç / Milimetre</b>: yalnız gösterim birimi.<br>"
                       "Değişiklikler kütüphane dosyasına hemen kaydedilir: %2")
            .arg(m_mode == Mode::Select ? QStringLiteral(" (seçim modunda çift tık takımı seçer)") : QString())
            .arg(m_path.isEmpty() ? QStringLiteral("takimlar.json") : QDir::toNativeSeparators(m_path)));
}

void ToolLibraryDialog::choose() {
    const int idx = currentIndex();
    if (idx < 0) return;
    const Tool &t = m_lib.tools[static_cast<size_t>(idx)];
    m_selected = t.number;
    if (m_assign) {  // ikinci adım: takım penceresi; T burada yazılır, ayarlar yalnız bu programda geçerli
        ToolEditDialog d(t, &m_lib, this, m_material, m_maxRpm, m_atcSize);
        d.setProgramMode(m_used);
        if (d.exec() != QDialog::Accepted) return;
        m_program = d.tool();
        m_program.favorite = false;
    }
    accept();
}
