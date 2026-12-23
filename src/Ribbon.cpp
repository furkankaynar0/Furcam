#include "Ribbon.h"
#include "Art.h"

#include <QAbstractItemView>
#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCompleter>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <functional>

namespace {
constexpr int kTopHeight = 48, kBandHeight = 92;
constexpr int kRoleAction = Qt::UserRole + 1, kRoleFold = Qt::UserRole + 2;

QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(float(a.redF() * (1 - t) + b.redF() * t), float(a.greenF() * (1 - t) + b.greenF() * t), float(a.blueF() * (1 - t) + b.blueF() * t));
}

QString ribbonStyle() {
    return QStringLiteral(R"(
#ribbonRoot { background: @bar; }
#ribbonTop { background: @bar; border-bottom: 1px solid @border; }
#ribbonBand { background: @page; border-bottom: 1px solid @border; }
#ribbonModule { color: @accent; font-family: '@cond'; font-weight: bold; font-size: 20px; }
#ribbonFile { color: @dim; }
QToolButton#ribbonFileBtn { padding: 5px 20px 5px 9px; font-weight: bold; }
QToolButton#ribbonFileBtn::menu-indicator { subcontrol-position: center right; right: 6px; }
#ribbonSteps { background: @bg; border-radius: 10px; }
QLineEdit#ribbonSearch { background: @bg; border: 1px solid transparent; border-radius: 8px; min-height: 26px; }
QLineEdit#ribbonSearch:focus { background: @field; border-color: @accentBright; }
QToolBar#quickAccess { border: none; background: transparent; spacing: 2px; padding: 0; }
#ribbonGroupSep { background: @border; }
QToolButton#ribbonLarge { font-family: '@cond'; font-size: 13px; border: 1px solid transparent; border-radius: 8px; padding: 5px 6px 2px 6px; color: @text; }
QToolButton#ribbonSmall { border: 1px solid transparent; border-radius: 6px; padding: 1px 6px; color: @text; font-size: 13px; }
QToolButton#ribbonLarge:hover, QToolButton#ribbonSmall:hover { background: @accentSoft; border-color: @accentSoft; }
QToolButton#ribbonLarge:pressed, QToolButton#ribbonSmall:pressed, QToolButton#ribbonLarge:checked, QToolButton#ribbonSmall:checked { background: @accentSoft; border-color: @accentBright; }
QToolButton#ribbonLarge:disabled, QToolButton#ribbonSmall:disabled { color: @disabled; background: transparent; }
QToolButton#ribbonCard { font-family: '@cond'; font-weight: bold; font-size: 13px; color: @text; border: 1px solid @border; border-radius: 9px; padding: 1px 1px 3px 1px;
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 @card1, stop:0.67 @card2, stop:0.68 @field, stop:1 @field); }
QToolButton#ribbonCard:hover { border: 2px solid @accentBright; padding: 0 0 2px 0; }
QToolButton#ribbonCard:pressed { border: 2px solid @accent; padding: 0 0 2px 0; }
QToolButton#ribbonCard::menu-indicator { subcontrol-position: top right; top: 5px; right: 5px; }
QPushButton#ribbonCat { background: @bg; color: @dim; border: none; border-radius: 7px; font-family: '@cond'; font-weight: bold; font-size: 14px; padding: 0 4px; min-height: 0; }
QPushButton#ribbonCat:hover { color: @text; background: @accentSoft; }
QPushButton#ribbonCat:checked { background: @sel; color: @selText; }
QToolButton#ribbonSide { background: @field; border: 1px solid @border; border-radius: 8px; padding: 3px 12px; font-weight: bold; color: @text; }
QToolButton#ribbonSide:hover { border-color: @accentBright; background: @accentSoft; }
QToolButton#ribbonBig { background: @accent; border: 1px solid @accent; border-radius: 9px; padding: 3px 18px; font-weight: bold; font-size: 14px; color: @onAccent; }
QToolButton#ribbonBig:hover { background: @accentBright; border-color: @accentBright; }
QToolButton#ribbonBig:disabled { background: @bg; border-color: @border; color: @disabled; }
QToolButton#ribbonMode { background: @field; border: 1px solid @border; border-radius: 10px; padding: 0 14px 0 9px; font-family: '@cond'; font-weight: bold; font-size: 15px; color: @text; }
QToolButton#ribbonMode:hover { border-color: @accentBright; background: @accentSoft; }
QToolButton#ribbonMode:checked { background: @accent; border-color: @accent; color: @onAccent; }
QToolButton#ribbonArrow { border: none; background: transparent; }
QToolButton#ribbonArrow:hover { background: @bg; }
QScrollArea#ribbonScroll, QWidget#ribbonScrollBody { background: transparent; border: none; }
)");
}

// Türkçe harfsiz karşılaştırma: "isle" yazınca "İşle" bulunur
QString fold(const QString &s) {
    QString r;
    for (QChar ch : s) {
        switch (ch.unicode()) {
        case 0x130: case 0x131: r += QLatin1Char('i'); break;
        case 0x15E: case 0x15F: r += QLatin1Char('s'); break;
        case 0x11E: case 0x11F: r += QLatin1Char('g'); break;
        case 0xDC: case 0xFC: r += QLatin1Char('u'); break;
        case 0xD6: case 0xF6: r += QLatin1Char('o'); break;
        case 0xC7: case 0xE7: r += QLatin1Char('c'); break;
        default: r += ch.toLower();
        }
    }
    return r;
}

class CommandCompleter : public QCompleter {
public:
    using QCompleter::QCompleter;
    QStringList splitPath(const QString &path) const override { return {fold(path)}; }
};

// Bant dar kalınca yatay kayar: iki yanda ok, fare tekerleği de kaydırır. Pencerenin daralmasını engellemez.
class BandScroll : public QWidget {
public:
    explicit BandScroll(QWidget *content) {
        auto *h = new QHBoxLayout(this);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(0);
        m_area = new QScrollArea;
        m_area->setObjectName(QStringLiteral("ribbonScroll"));
        m_area->setFrameShape(QFrame::NoFrame);
        m_area->setWidgetResizable(true);
        m_area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_area->setMinimumWidth(80);
        m_area->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        content->setObjectName(QStringLiteral("ribbonScrollBody"));
        m_area->setWidget(content);
        m_area->viewport()->setAutoFillBackground(false);
        m_area->viewport()->installEventFilter(this);
        m_left = arrow(QStringLiteral("chevron-left"), -1);
        m_right = arrow(QStringLiteral("chevron-right"), 1);
        h->addWidget(m_left);
        h->addWidget(m_area, 1);
        h->addWidget(m_right);
        QScrollBar *sb = m_area->horizontalScrollBar();
        connect(sb, &QScrollBar::rangeChanged, this, [this] { sync(); });
        connect(sb, &QScrollBar::valueChanged, this, [this] { sync(); });
        sync();
    }

protected:
    bool eventFilter(QObject *o, QEvent *e) override {
        if (e->type() == QEvent::Wheel) {
            auto *w = static_cast<QWheelEvent *>(e);
            QScrollBar *sb = m_area->horizontalScrollBar();
            sb->setValue(sb->value() - (w->angleDelta().y() + w->angleDelta().x()));
            return true;
        }
        return QWidget::eventFilter(o, e);
    }

private:
    QToolButton *arrow(const QString &icon, int dir) {
        auto *b = new QToolButton;
        b->setObjectName(QStringLiteral("ribbonArrow"));
        b->setIcon(art::line(icon));
        b->setIconSize(QSize(16, 16));
        b->setFixedWidth(20);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        b->setAutoRepeat(true);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, this, [this, dir] {
            QScrollBar *sb = m_area->horizontalScrollBar();
            sb->setValue(sb->value() + dir * 130);
        });
        return b;
    }
    void sync() {
        const QScrollBar *sb = m_area->horizontalScrollBar();
        const bool need = sb->maximum() > 0;
        m_left->setVisible(need);
        m_right->setVisible(need);
        m_left->setEnabled(sb->value() > 0);
        m_right->setEnabled(sb->value() < sb->maximum());
    }
    QScrollArea *m_area = nullptr;
    QToolButton *m_left = nullptr, *m_right = nullptr;
};
}  // namespace

QString ribbonFill(QString st, const RibbonColors &c) {
    // Uzun adlar önce: "@accent", "@accentSoft"u bozmasın
    std::vector<std::pair<QString, QString>> vars = {
        {QStringLiteral("@bar"), c.bar.name()},           {QStringLiteral("@page"), c.page.name()},
        {QStringLiteral("@bg"), c.bg.name()},             {QStringLiteral("@field"), c.field.name()},
        {QStringLiteral("@border"), c.border.name()},     {QStringLiteral("@control"), mix(c.border, c.dim, 0.25).name()},
        {QStringLiteral("@tick"), mix(c.border, c.dim, 0.6).name()}, {QStringLiteral("@scroll"), mix(c.border, c.dim, 0.3).name()},
        {QStringLiteral("@accentHi"), c.accent.lighter(116).name()},
        {QStringLiteral("@fieldLow"), QColor((c.field.red() * 2 + c.bg.red()) / 3, (c.field.green() * 2 + c.bg.green()) / 3, (c.field.blue() * 2 + c.bg.blue()) / 3).name()},
        {QStringLiteral("@text"), c.text.name()},         {QStringLiteral("@dim"), c.dim.name()},
        {QStringLiteral("@disabled"), c.disabled.name()}, {QStringLiteral("@accentBright"), c.accentBright.name()},
        {QStringLiteral("@accentSoft"), c.accentSoft.name()}, {QStringLiteral("@accent"), c.accent.name()},
        {QStringLiteral("@onAccent"), c.accentOn.name()}, {QStringLiteral("@selText"), c.selText.name()},
        {QStringLiteral("@sel"), c.sel.name()},           {QStringLiteral("@headBack"), c.headBack.name()},
        {QStringLiteral("@head"), c.head.name()},         {QStringLiteral("@card1"), c.card1.name()},
        {QStringLiteral("@card2"), c.card2.name()},       {QStringLiteral("@ok"), c.ok.name()},
        {QStringLiteral("@warn"), c.warn.name()},         {QStringLiteral("@tip"), QStringLiteral("#15242f")},
        {QStringLiteral("@cond"), art::condensed()}};
    std::sort(vars.begin(), vars.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    for (const auto &v : vars) st.replace(v.first, v.second);
    return st;
}

// ============================================================================================
// Adım düğmesi: yuvarlak numara (bitince onay işareti) + ad
// ============================================================================================
class StepButton : public QAbstractButton {
public:
    StepButton(int number, const QString &text) : m_number(number) {
        setText(text);
        setCheckable(true);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
    }
    void setDone(bool d) {
        if (m_done == d) return;
        m_done = d;
        update();
    }
    void setColors(const RibbonColors &c) {
        m_c = c;
        updateGeometry();
        update();
    }
    QSize sizeHint() const override { return {QFontMetrics(textFont()).horizontalAdvance(text()) + 46, 32}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool on = isChecked();
        if (on || underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(on ? m_c.sel : m_c.accentSoft);
            p.drawRoundedRect(rect(), 8, 8);
        }
        const QRectF circle(7, height() / 2.0 - 10, 20, 20);
        const QColor ink = on ? m_c.selText : m_c.dim;
        if (m_done && !on) {
            p.setPen(QPen(m_c.ok, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(circle);
            p.setPen(QPen(m_c.ok, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF c = circle.center();
            p.drawPolyline(QPolygonF({c + QPointF(-4.2, 0.2), c + QPointF(-1.2, 3.2), c + QPointF(4.2, -3.2)}));
        } else {
            p.setPen(on ? Qt::NoPen : QPen(m_c.dim, 1.4));
            p.setBrush(on ? QBrush(m_c.accentBright) : QBrush(Qt::NoBrush));
            p.drawEllipse(circle);
            QFont f = textFont();
            f.setPixelSize(13);
            p.setFont(f);
            p.setPen(on ? QColor(0x15242F) : ink);
            p.drawText(circle, Qt::AlignCenter, QString::number(m_number));
        }
        p.setFont(textFont());
        p.setPen(ink);
        p.drawText(rect().adjusted(34, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
    }

private:
    static QFont textFont() {
        QFont f(art::condensed());
        f.setPixelSize(15);
        f.setBold(true);
        return f;
    }
    RibbonColors m_c;
    int m_number;
    bool m_done = false;
};

// ============================================================================================
// Grup
// ============================================================================================
RibbonGroup::RibbonGroup(const QString &title, QWidget *parent) : QWidget(parent), m_title(title) {
    m_row = new QHBoxLayout(this);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(2);
    m_row->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
}

QToolButton *RibbonGroup::make(QAction *a, const QString &objectName, const QString &label, QMenu *menu) {
    auto *b = new QToolButton;
    b->setObjectName(objectName);
    b->setDefaultAction(a);
    b->setFocusPolicy(Qt::NoFocus);
    if (!label.isEmpty()) {
        b->setText(label);
        // Eylem değişince Qt yazıyı eylemden geri alır: etiketi korumak için yeniden yaz
        connect(a, &QAction::changed, b, [b, label] { b->setText(label); });
    }
    if (menu) {
        b->setMenu(menu);
        b->setPopupMode(QToolButton::InstantPopup);
    }
    m_entries.push_back({a, menu});
    return b;
}

QToolButton *RibbonGroup::addLarge(QAction *a, const QString &label, QMenu *menu) {
    m_smallCol = nullptr;
    // Tek satırlık yazı da iki satırlıkla aynı hizada başlasın
    QString l = label.isEmpty() ? a->text() : label;
    if (!l.contains(QLatin1Char('\n'))) l += QLatin1Char('\n');
    QToolButton *b = make(a, QStringLiteral("ribbonLarge"), l, menu);
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setIconSize(QSize(26, 26));
    b->setMinimumWidth(66);
    b->setFixedHeight(76);
    m_row->addWidget(b);
    return b;
}

QToolButton *RibbonGroup::addSmall(QAction *a, QMenu *menu) {
    if (!m_smallCol || m_smallCount >= m_smallRows) {
        m_smallCol = new QVBoxLayout;
        m_smallCol->setSpacing(1);
        m_smallCol->setAlignment(Qt::AlignVCenter);
        m_row->addLayout(m_smallCol);
        m_smallCount = 0;
    }
    QToolButton *b = make(a, QStringLiteral("ribbonSmall"), QString(), menu);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setIconSize(QSize(17, 17));
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    b->setFixedHeight(m_smallRows == 2 ? 36 : 25);
    if (m_smallRows == 2) b->setIconSize(QSize(22, 22));
    m_smallCol->addWidget(b);
    ++m_smallCount;
    return b;
}

QToolButton *RibbonGroup::addCard(QAction *a, const QString &label, QMenu *menu) {
    m_smallCol = nullptr;
    m_row->setSpacing(8);
    QToolButton *b = make(a, QStringLiteral("ribbonCard"), label, menu);
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setIconSize(QSize(std::min(100, m_cardWidth - 6), 48));
    b->setFixedSize(m_cardWidth, 74);
    b->setCursor(Qt::PointingHandCursor);
    m_row->addWidget(b);
    return b;
}

void RibbonGroup::addSeparator() {
    m_smallCol = nullptr;
    auto *sep = new QFrame;
    sep->setObjectName(QStringLiteral("ribbonGroupSep"));
    sep->setFixedSize(1, 56);
    m_row->addSpacing(3);
    m_row->addWidget(sep);
    m_row->addSpacing(3);
}

// ============================================================================================
// Sayfa
// ============================================================================================
RibbonPage::RibbonPage(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("ribbonBand"));
    setAttribute(Qt::WA_StyledBackground, true);
    m_lay = new QHBoxLayout(this);
    m_lay->setContentsMargins(14, 6, 14, 6);
    m_lay->setSpacing(14);
}

RibbonGroup *RibbonPage::addGroup(const QString &title) {
    if (!m_groupRow) {
        auto *body = new QWidget;
        m_groupRow = new QHBoxLayout(body);
        m_groupRow->setContentsMargins(0, 0, 0, 0);
        m_groupRow->setSpacing(8);
        m_groupRow->addStretch(1);
        m_lay->insertWidget(0, new BandScroll(body), 1);
    }
    auto *g = new RibbonGroup(title);
    if (m_groupRow->count() > 1) {
        auto *sep = new QFrame;
        sep->setObjectName(QStringLiteral("ribbonGroupSep"));
        sep->setFixedSize(1, 56);
        m_groupRow->insertWidget(m_groupRow->count() - 1, sep);
    }
    m_groupRow->insertWidget(m_groupRow->count() - 1, g);
    m_groups.push_back(g);
    return g;
}

RibbonGroup *RibbonPage::addTab(const QString &title) {
    if (!m_tabStack) {
        auto *w = new QWidget;
        m_cats = new QGridLayout(w);
        m_cats->setContentsMargins(0, 0, 0, 0);
        m_cats->setSpacing(4);
        m_catButtons = new QButtonGroup(this);
        m_catButtons->setExclusive(true);
        m_tabStack = new QStackedWidget;
        m_lay->insertWidget(0, w);
        m_lay->insertWidget(1, m_tabStack, 1);
        connect(m_catButtons, &QButtonGroup::idToggled, this, [this](int id, bool on) {
            if (on) m_tabStack->setCurrentIndex(id);
        });
    }
    const int i = int(m_tabGroups.size());
    auto *b = new QPushButton(title);
    b->setObjectName(QStringLiteral("ribbonCat"));
    b->setCheckable(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setAutoDefault(false);
    b->setFixedSize(74, 35);
    b->setCursor(Qt::PointingHandCursor);
    m_cats->addWidget(b, i / m_tabCols, i % m_tabCols);
    m_catButtons->addButton(b, i);
    auto *body = new QWidget;
    auto *row = new QHBoxLayout(body);
    row->setContentsMargins(0, 0, 0, 0);
    auto *g = new RibbonGroup(title);
    row->addWidget(g);
    row->addStretch(1);
    m_tabStack->addWidget(new BandScroll(body));
    m_tabGroups.push_back(g);
    m_groups.push_back(g);
    if (i == 0) b->setChecked(true);
    return g;
}

int RibbonPage::currentTab() const { return m_catButtons ? m_catButtons->checkedId() : -1; }

void RibbonPage::setCurrentTab(int i) {
    if (m_catButtons && m_catButtons->button(i)) m_catButtons->button(i)->setChecked(true);
}

void RibbonPage::addSide(QAction *a, const QString &label, bool big) {
    if (!m_side) {
        auto *w = new QWidget;
        m_side = new QGridLayout(w);
        m_side->setContentsMargins(0, 0, 0, 0);
        m_side->setSpacing(6);
        m_lay->addWidget(w);
    }
    auto *b = new QToolButton;
    b->setObjectName(big ? QStringLiteral("ribbonBig") : QStringLiteral("ribbonSide"));
    b->setDefaultAction(a);
    b->setFocusPolicy(Qt::NoFocus);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setIconSize(QSize(17, 17));
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    b->setFixedHeight(big ? 44 : 33);
    const QString text = QLatin1Char(' ') + (label.isEmpty() ? a->text() : label);  // simge ile yazı arasında boşluk
    b->setText(text);
    connect(a, &QAction::changed, b, [b, text] { b->setText(text); });
    if (big) {  // kullanılmadığında yer kaplamaz
        b->setVisible(a->isEnabled());
        connect(a, &QAction::changed, b, [b, a] { b->setVisible(a->isEnabled()); });
    }
    m_side->addWidget(b, m_sideCount % 2, m_sideCount / 2);
    ++m_sideCount;
}

// ============================================================================================
// Üst alan
// ============================================================================================
Ribbon::Ribbon(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("ribbonRoot"));
    setAttribute(Qt::WA_StyledBackground, true);
    art::loadFonts();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    auto *top = new QWidget;
    top->setObjectName(QStringLiteral("ribbonTop"));
    top->setAttribute(Qt::WA_StyledBackground, true);
    top->setFixedHeight(kTopHeight);
    auto *h = new QHBoxLayout(top);
    h->setContentsMargins(12, 0, 10, 0);
    h->setSpacing(8);
    v->addWidget(top);

    auto *left = new QWidget;
    auto *lh = new QHBoxLayout(left);
    lh->setContentsMargins(0, 0, 0, 0);
    lh->setSpacing(8);
    m_logo = new QLabel;
    lh->addWidget(m_logo);
    m_module = new QLabel;
    m_module->setObjectName(QStringLiteral("ribbonModule"));
    lh->addWidget(m_module);
    m_fileBtn = new QToolButton;
    m_fileBtn->setObjectName(QStringLiteral("ribbonFileBtn"));
    m_fileBtn->setText(QStringLiteral("Dosya"));
    m_fileBtn->setToolTip(QStringLiteral("Aç, kaydet, içe aktar, tema (Alt+1)"));
    m_fileBtn->setPopupMode(QToolButton::InstantPopup);
    m_fileBtn->setFocusPolicy(Qt::NoFocus);
    m_fileMenu = new QMenu(this);
    m_fileMenu->setToolTipsVisible(true);
    m_fileBtn->setMenu(m_fileMenu);
    connect(m_fileMenu, &QMenu::aboutToShow, this, &Ribbon::fillFileMenu);
    lh->addWidget(m_fileBtn);
    m_file = new QLabel;
    m_file->setObjectName(QStringLiteral("ribbonFile"));
    m_file->setMinimumWidth(0);
    m_file->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    lh->addWidget(m_file, 1);
    h->addWidget(left, 1);

    m_steps = new QWidget;
    m_steps->setObjectName(QStringLiteral("ribbonSteps"));
    m_steps->setAttribute(Qt::WA_StyledBackground, true);
    m_stepRow = new QHBoxLayout(m_steps);
    m_stepRow->setContentsMargins(4, 3, 4, 3);
    m_stepRow->setSpacing(3);
    h->addWidget(m_steps, 0, Qt::AlignVCenter);
    m_topRow = h;

    auto *right = new QWidget;
    auto *rh = new QHBoxLayout(right);
    rh->setContentsMargins(0, 0, 0, 0);
    rh->setSpacing(6);
    rh->addStretch(1);
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("ribbonSearch"));
    m_search->setPlaceholderText(QStringLiteral("Komut ara"));
    m_search->setToolTip(QStringLiteral("Komut adını yazın, Enter ile çalıştırın (Ctrl+F)"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(190);
    m_search->addAction(art::line(QStringLiteral("search")), QLineEdit::LeadingPosition);
    m_quick = new QToolBar;
    m_quick->setObjectName(QStringLiteral("quickAccess"));
    m_quick->setIconSize(QSize(19, 19));
    m_quick->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_quick->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    rh->addWidget(m_quick);
    rh->addWidget(m_search);
    h->addWidget(right, 1);

    // Komut arama
    m_commands = new QStandardItemModel(this);
    auto *comp = new CommandCompleter(m_commands, this);
    comp->setCompletionRole(kRoleFold);
    comp->setFilterMode(Qt::MatchContains);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    comp->setMaxVisibleItems(12);
    m_search->setCompleter(comp);
    comp->popup()->setMinimumWidth(330);
    auto run = [this](const QModelIndex &ix) {
        QPointer<QAction> a = ix.data(kRoleAction).value<QAction *>();
        // Tamamlayıcı yazıyı seçimden sonra kutuya koyar: temizleme ve çalıştırma sıraya alınır
        QMetaObject::invokeMethod(this, [this, a] {
            m_search->clear();
            m_search->clearFocus();
            if (a && a->isEnabled()) a->trigger();
        }, Qt::QueuedConnection);
    };
    connect(comp, qOverload<const QModelIndex &>(&QCompleter::activated), this, run);
    connect(m_search, &QLineEdit::textEdited, this, [this](const QString &t) { if (m_commands->rowCount() == 0 || t.size() == 1) collectCommands(); });
    connect(m_search, &QLineEdit::returnPressed, this, [this, comp, run] {
        if (m_search->text().trimmed().isEmpty()) return;
        comp->setCompletionPrefix(m_search->text());
        if (comp->completionCount() > 0) run(comp->completionModel()->index(0, 0));
    });
    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+F")), this), &QShortcut::activated, this, [this] {
        collectCommands();
        m_search->setFocus();
        m_search->selectAll();
    });

    m_stack = new QStackedWidget;
    m_stack->setFixedHeight(kBandHeight);
    v->addWidget(m_stack);
    setColors(RibbonColors{});
}

void Ribbon::setModuleName(const QString &name) {
    m_module->setText(name);
    m_logo->setPixmap(window()->windowIcon().pixmap(QSize(28, 28), devicePixelRatioF()));
}

void Ribbon::setFileName(const QString &name) {
    m_file->setToolTip(name);
    m_file->setText(name);
}

RibbonPage *Ribbon::addPage(const QString &title) {
    auto *p = new RibbonPage;
    m_stack->addWidget(p);
    m_pages.push_back(p);
    const int i = int(m_pages.size()) - 1;
    if (i == 0) {  // Dosya
        m_stepButtons.push_back(nullptr);
        return p;
    }
    auto *b = new StepButton(i, title);
    m_stepRow->addWidget(b);
    m_stepButtons.push_back(b);
    connect(b, &QAbstractButton::clicked, this, [this, i] {
        setCurrentPage(i);
        emit stepClicked(i);
    });
    return p;
}

RibbonPage *Ribbon::addModePage(const QString &title, const QIcon &icon, const QString &tip) {
    auto *p = new RibbonPage;
    m_stack->addWidget(p);
    m_pages.push_back(p);
    m_stepButtons.push_back(nullptr);
    const int i = m_modePage = int(m_pages.size()) - 1;
    m_mode = new QToolButton;
    m_mode->setObjectName(QStringLiteral("ribbonMode"));
    m_mode->setText(QLatin1Char(' ') + title);
    m_mode->setIcon(icon);
    m_mode->setIconSize(QSize(21, 21));
    m_mode->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_mode->setToolTip(tip);
    m_mode->setCheckable(true);
    m_mode->setFixedHeight(36);
    m_mode->setFocusPolicy(Qt::NoFocus);
    m_mode->setCursor(Qt::PointingHandCursor);
    m_topRow->insertWidget(m_topRow->indexOf(m_steps), m_mode, 0, Qt::AlignVCenter);
    connect(m_mode, &QToolButton::clicked, this, [this, i] {
        setCurrentPage(i);
        m_mode->setChecked(true);
        emit stepClicked(i);
    });
    return p;
}

RibbonPage *Ribbon::page(int i) const { return m_pages.value(i); }
int Ribbon::pageCount() const { return int(m_pages.size()); }
int Ribbon::currentPage() const { return m_stack->currentIndex(); }

void Ribbon::setCurrentPage(int i) {
    if (i < 0 || i >= m_pages.size()) return;
    const bool changed = i != m_stack->currentIndex();
    m_stack->setCurrentIndex(i);
    for (int k = 0; k < m_stepButtons.size(); ++k)
        if (m_stepButtons[k]) m_stepButtons[k]->setChecked(k == i);
    if (m_mode) m_mode->setChecked(i == m_modePage);
    if (changed) emit pageChanged(i);
}

void Ribbon::setStepDone(int page, bool done) {
    if (StepButton *b = m_stepButtons.value(page)) b->setDone(done);
}

void Ribbon::setColors(const RibbonColors &c) {
    setStyleSheet(ribbonFill(ribbonStyle(), c));
    for (StepButton *b : m_stepButtons)
        if (b) b->setColors(c);
}

void Ribbon::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    m_file->setVisible(width() > 1180);
    m_search->setFixedWidth(width() > 1500 ? 220 : width() > 1250 ? 170 : 120);
}

// Dosya sayfasındaki komutlar menü olarak: her grup bir bölüm
void Ribbon::fillFileMenu() {
    m_fileMenu->clear();
    if (m_pages.isEmpty()) return;
    for (RibbonGroup *g : m_pages[0]->groups()) {
        if (!m_fileMenu->isEmpty()) m_fileMenu->addSeparator();
        for (const auto &en : g->entries()) {
            if (en.menu) {
                QAction *sub = m_fileMenu->addAction(en.action->icon(), en.action->text());
                sub->setMenu(en.menu);
            } else {
                m_fileMenu->addAction(en.action);
            }
        }
    }
}

void Ribbon::collectCommands() {
    m_commands->clear();
    QStringList seen;
    std::function<void(QAction *, const QString &)> add = [&](QAction *a, const QString &where) {
        if (!a || a->isSeparator()) return;
        if (a->menu()) {
            for (QAction *s : a->menu()->actions()) add(s, a->text());
            return;
        }
        QString name = a->text();
        name.remove(QLatin1Char('&'));
        name.replace(QLatin1Char('\n'), QLatin1Char(' '));
        if (name.trimmed().isEmpty() || !a->isEnabled() || seen.contains(name)) return;
        seen << name;
        const QString key = a->shortcut().toString(QKeySequence::NativeText);
        auto *it = new QStandardItem(a->icon(), key.isEmpty() ? name : name + QStringLiteral("   ") + key);
        it->setData(QVariant::fromValue(a), kRoleAction);
        it->setData(fold(name + QLatin1Char(' ') + where + QLatin1Char(' ') + a->toolTip()), kRoleFold);
        it->setToolTip(a->toolTip());
        m_commands->appendRow(it);
    };
    for (RibbonPage *p : m_pages)
        for (RibbonGroup *g : p->groups())
            for (const auto &en : g->entries()) {
                if (en.menu)
                    for (QAction *s : en.menu->actions()) add(s, en.action->text());
                else add(en.action, g->title());
            }
    if (window())
        for (QAction *a : window()->actions()) add(a, QString());
}
