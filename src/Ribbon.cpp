#include "Ribbon.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QStackedWidget>
#include <QTabBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
QString ribbonStyle(const RibbonColors &c) {
    QString st = QStringLiteral(R"(
#ribbonRoot { background: @bar; }
#ribbonPage { background: @page; border-top: 1px solid @border; border-bottom: 1px solid @border; }
QTabBar#ribbonTabs { qproperty-drawBase: 0; }
QTabBar#ribbonTabs::tab { padding: 5px 16px; margin-right: 1px; border: 1px solid transparent; border-bottom: none;
                          color: @tabText; font-weight: 600; background: transparent; }
QTabBar#ribbonTabs::tab:first { background: @accent; color: white; }
QTabBar#ribbonTabs::tab:first:selected { background: @accentDark; color: white; }
QTabBar#ribbonTabs::tab:selected { background: @page; border-color: @border; color: @accentText; }
QTabBar#ribbonTabs::tab:hover:!selected { background: @hover; }
QTabBar#ribbonTabs::tab:first:hover:!selected { background: @accentLight; }
#ribbonGroupTitle { color: @dim; font-size: 11px; }
#ribbonGroupSep { color: @border; }
QToolButton#ribbonLarge, QToolButton#ribbonSmall { border: 1px solid transparent; border-radius: 3px; padding: 2px; color: @text; }
QToolButton#ribbonLarge:hover, QToolButton#ribbonSmall:hover { background: @hover; border-color: @hoverBorder; }
QToolButton#ribbonLarge:pressed, QToolButton#ribbonSmall:pressed,
QToolButton#ribbonLarge:checked, QToolButton#ribbonSmall:checked { background: @checked; border-color: @hoverBorder; }
QToolButton#ribbonLarge:disabled, QToolButton#ribbonSmall:disabled { color: @disabled; }
QToolBar#quickAccess { border: none; background: transparent; spacing: 1px; padding: 1px 4px; }
)");
    const std::pair<const char *, QColor> vars[] = {
        {"@accentDark", c.accent.darker(125)}, {"@accentLight", c.accent.lighter(115)}, {"@accentText", c.accentText},
        {"@accent", c.accent},                 {"@hoverBorder", c.hover.darker(125)},  {"@hover", c.hover},
        {"@checked", c.hover.darker(110)},     {"@tabText", c.text},                    {"@disabled", c.disabled},
        {"@border", c.border},                 {"@page", c.page},                       {"@bar", c.bar},
        {"@text", c.text},                     {"@dim", c.dim}};
    for (const auto &v : vars) st.replace(QLatin1String(v.first), v.second.name());
    return st;
}
}

RibbonGroup::RibbonGroup(const QString &title, QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 2, 4, 1);
    v->setSpacing(0);
    m_row = new QHBoxLayout;
    m_row->setSpacing(2);
    m_row->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    v->addLayout(m_row, 1);
    auto *t = new QLabel(title);
    t->setObjectName(QStringLiteral("ribbonGroupTitle"));
    t->setAlignment(Qt::AlignCenter);
    v->addWidget(t);
}

QToolButton *RibbonGroup::addLarge(QAction *a, const QString &label, QMenu *menu) {
    m_smallCol = nullptr;
    auto *b = new QToolButton;
    b->setObjectName(QStringLiteral("ribbonLarge"));
    b->setDefaultAction(a);
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    b->setIconSize(QSize(32, 32));
    b->setAutoRaise(true);
    b->setMinimumWidth(58);
    b->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    if (!label.isEmpty()) b->setText(label);  // varsayılan eylem yazıyı değiştirse de ilk çizimde etiket kalır
    if (menu) {
        b->setMenu(menu);
        b->setPopupMode(QToolButton::InstantPopup);
    }
    // Eylem değişince Qt yazıyı eylemden geri alır: etiketi korumak için yeniden yaz
    if (!label.isEmpty()) connect(a, &QAction::changed, b, [b, label] { b->setText(label); });
    m_row->addWidget(b);
    return b;
}

QToolButton *RibbonGroup::addSmall(QAction *a, QMenu *menu) {
    if (!m_smallCol || m_smallCount >= 3) {
        m_smallCol = new QVBoxLayout;
        m_smallCol->setSpacing(0);
        m_smallCol->setAlignment(Qt::AlignTop);
        m_row->addLayout(m_smallCol);
        m_smallCount = 0;
    }
    auto *b = new QToolButton;
    b->setObjectName(QStringLiteral("ribbonSmall"));
    b->setDefaultAction(a);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setIconSize(QSize(16, 16));
    b->setAutoRaise(true);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    if (menu) {
        b->setMenu(menu);
        b->setPopupMode(QToolButton::InstantPopup);
    }
    m_smallCol->addWidget(b);
    ++m_smallCount;
    return b;
}

RibbonPage::RibbonPage(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("ribbonPage"));
    setAttribute(Qt::WA_StyledBackground, true);
    m_lay = new QHBoxLayout(this);
    m_lay->setContentsMargins(2, 2, 2, 0);
    m_lay->setSpacing(0);
    m_lay->addStretch(1);
}

RibbonGroup *RibbonPage::addGroup(const QString &title) {
    auto *g = new RibbonGroup(title);
    const int at = m_lay->count() - 1;  // sondaki boşluktan önce
    if (at > 0) {
        auto *sep = new QFrame;
        sep->setObjectName(QStringLiteral("ribbonGroupSep"));
        sep->setFrameShape(QFrame::VLine);
        sep->setFrameShadow(QFrame::Plain);
        m_lay->insertWidget(at, sep);
    }
    m_lay->insertWidget(m_lay->count() - 1, g);
    return g;
}

Ribbon::Ribbon(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("ribbonRoot"));
    setAttribute(Qt::WA_StyledBackground, true);
    setColors(RibbonColors{});
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    m_quick = new QToolBar;
    m_quick->setObjectName(QStringLiteral("quickAccess"));
    m_quick->setIconSize(QSize(18, 18));
    m_quick->setToolButtonStyle(Qt::ToolButtonIconOnly);
    v->addWidget(m_quick);

    m_tabs = new QTabBar;
    m_tabs->setObjectName(QStringLiteral("ribbonTabs"));
    m_tabs->setExpanding(false);
    m_tabs->setDocumentMode(true);
    m_tabs->setFocusPolicy(Qt::NoFocus);
    auto *tabRow = new QHBoxLayout;
    tabRow->setContentsMargins(4, 0, 4, 0);
    tabRow->addWidget(m_tabs);
    tabRow->addStretch(1);
    v->addLayout(tabRow);

    m_stack = new QStackedWidget;
    m_stack->setFixedHeight(96);
    v->addWidget(m_stack);
    connect(m_tabs, &QTabBar::currentChanged, this, [this](int i) {
        m_stack->setCurrentIndex(i);
        emit pageChanged(i);
    });
}

RibbonPage *Ribbon::addPage(const QString &title) {
    auto *p = new RibbonPage;
    m_stack->addWidget(p);
    m_tabs->addTab(title);
    return p;
}

int Ribbon::currentPage() const { return m_tabs->currentIndex(); }
void Ribbon::setCurrentPage(int i) { m_tabs->setCurrentIndex(i); }

void Ribbon::setColors(const RibbonColors &c) { setStyleSheet(ribbonStyle(c)); }
