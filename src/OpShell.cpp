#include "OpShell.h"
#include "Art.h"
#include "Theme.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
struct Look {
    const char *name, *icon;
    int rank;
};
// Bölümlerin sırası ve simgesi; listede olmayan bölüm araya, geldiği sırayla girer
const Look kLook[] = {{"Genel", "sliders-horizontal", 0},     {"Sınır", "box-select", 1},        {"Kesme değerleri", "clock", 2},
                      {"Derinlik", "arrow-down", 3},          {"Kütük", "package", 4},           {"Başlangıç/Bitiş", "map-pin", 5},
                      {"Başlangıç noktası", "map-pin", 5},    {"Yaklaşma", "spline", 6},         {"Yaklaşma/Bağlantı", "spline", 6},
                      {"Bağlantılar", "link", 7},             {"Kontrol", "list-checks", 8},     {"Filtre", "funnel", 9},
                      {"Helisel", "loader-circle", 10},       {"Derin Delik", "drill", 11},      {"Çubuk Çekme", "refresh-cw", 12},
                      {"Alan", "ruler", 13},                   {"Bilgi", "info", 99}};

Look lookFor(const QString &name) {
    for (const Look &l : kLook)
        if (name == QString::fromUtf8(l.name)) return l;
    return {"", "circle-dot", 50};
}
}  // namespace

OpShell::OpShell(const QIcon &picture, const QString &title, const QString &tool, QTabWidget *tabs, QStackedWidget *stack, QWidget *footer, QWidget *parent)
    : QWidget(parent), m_tabs(tabs), m_stack(stack), m_footer(footer) {
    const RibbonColors &c = currentTheme().ribbon;
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    // ---- başlık: resim, ad, takım ----
    auto *head = new QFrame;
    head->setObjectName(QStringLiteral("opHead"));
    head->setStyleSheet(QStringLiteral("#opHead { background: %1; border: none; border-bottom: 1px solid %2; }").arg(c.page.name(), c.border.name()));
    auto *h = new QHBoxLayout(head);
    h->setContentsMargins(14, 8, 10, 8);
    h->setSpacing(12);
    auto *pic = new QLabel;
    pic->setPixmap(picture.pixmap(QSize(64, 46), devicePixelRatioF()));
    h->addWidget(pic);
    auto *names = new QVBoxLayout;
    names->setSpacing(0);
    m_title = new QLabel(title);
    m_title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 20px;").arg(art::condensed()));
    auto *t = new QLabel(tool);
    t->setStyleSheet(QStringLiteral("color: palette(dark);"));
    t->setToolTip(QStringLiteral("İşlemin takımı. Değiştirmek için soldaki listede işleme sağ tıklayın."));
    names->addWidget(m_title);
    names->addWidget(t);
    h->addLayout(names, 1);
    m_fold = new QToolButton;
    m_fold->setObjectName(QStringLiteral("opFold"));
    m_fold->setAutoRaise(true);
    m_fold->setIconSize(QSize(20, 20));
    h->addWidget(m_fold, 0, Qt::AlignTop);
    connect(m_fold, &QToolButton::clicked, this, [this] { setCollapsed(!m_collapsed); });
    v->addWidget(head);

    // ---- gövde: bölümler | ayarlar ----
    m_body = new QWidget;
    auto *b = new QHBoxLayout(m_body);
    b->setContentsMargins(0, 0, 0, 0);
    b->setSpacing(0);
    auto *nav = new QFrame;
    nav->setObjectName(QStringLiteral("opNav"));
    nav->setFixedWidth(172);
    nav->setStyleSheet(QStringLiteral("#opNav { background: %1; border: none; border-right: 1px solid %2; }"
                                      "#opNav QToolButton { background: transparent; border: none; border-radius: 8px; padding: 7px 10px; text-align: left; }"
                                      "#opNav QToolButton:hover { background: %2; }"
                                      "#opNav QToolButton:checked { background: %3; color: %4; font-weight: bold; }")
                           .arg(c.bg.name(), c.border.name(), c.page.name(), c.accent.name()));
    m_nav = new QVBoxLayout(nav);
    m_nav->setContentsMargins(8, 10, 8, 10);
    m_nav->setSpacing(3);
    b->addWidget(nav);
    auto *wrap = new QWidget;
    auto *w = new QVBoxLayout(wrap);
    w->setContentsMargins(10, 8, 10, 8);
    w->addWidget(m_stack ? static_cast<QWidget *>(m_stack) : m_tabs);
    b->addWidget(wrap, 1);
    v->addWidget(m_body, 1);
    v->addWidget(m_footer);

    m_tabs->tabBar()->hide();
    m_tabs->setDocumentMode(true);
    m_tabs->setStyleSheet(QStringLiteral("QTabWidget::pane { border: none; }"));
    setCollapsed(false);
}

void OpShell::build(const QStringList &pages, bool warning) {
    for (int i = 0; i < m_tabs->count(); ++i) m_sections.push_back({m_tabs->tabText(i).trimmed(), 0, i, nullptr});
    for (int i = 0; i < pages.size(); ++i) m_sections.push_back({pages[i], i + 1, -1, nullptr});
    std::stable_sort(m_sections.begin(), m_sections.end(), [](const Section &a, const Section &b) { return lookFor(a.name).rank < lookFor(b.name).rank; });
    for (Section &s : m_sections) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setIconSize(QSize(18, 18));
        b->setIcon(art::line(warning && s.name == QStringLiteral("Bilgi") ? QStringLiteral("triangle-alert") : QString::fromUtf8(lookFor(s.name).icon)));
        b->setText(QStringLiteral("  ") + s.name);
        const int page = s.page, tab = s.tab;
        connect(b, &QToolButton::clicked, this, [this, page, tab] {
            if (tab >= 0) m_tabs->setCurrentIndex(tab);
            if (m_stack) m_stack->setCurrentIndex(page);
            sync();
        });
        s.button = b;
        m_nav->addWidget(b);
    }
    m_nav->addStretch(1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &OpShell::sync);
    if (m_stack) connect(m_stack, &QStackedWidget::currentChanged, this, &OpShell::sync);
    sync();
}

void OpShell::setTitle(const QString &title) { m_title->setText(title); }

void OpShell::sync() {
    const int page = m_stack ? m_stack->currentIndex() : 0, tab = m_tabs->currentIndex();
    for (const Section &s : m_sections) s.button->setChecked(s.page == page && (s.page > 0 || s.tab == tab));
}

void OpShell::setCollapsed(bool on) {
    QWidget *win = window();
    if (on) m_full = win->size();
    m_collapsed = on;
    m_body->setVisible(!on);
    m_footer->setVisible(!on);
    m_fold->setIcon(art::line(on ? QStringLiteral("chevrons-up-down") : QStringLiteral("chevrons-down-up")));
    m_fold->setToolTip(on ? QStringLiteral("Pencereyi aç") : QStringLiteral("Pencereyi küçült: arkadaki parçayı görün"));
    if (win == this) return;
    // Gizlenen parçaların en küçük ölçüsü düzenden hemen düşsün
    layout()->invalidate();
    layout()->activate();
    updateGeometry();
    if (QLayout *l = win->layout()) l->invalidate(), l->activate();
    if (on) win->resize(420, layout()->minimumSize().height());
    else if (m_full.isValid()) win->resize(m_full);
}

QWidget *takeFormSection(QGridLayout *g, const QString &title) {
    int from = -1, to = g->rowCount();
    QWidget *header = nullptr;
    for (int i = 0; i < g->count(); ++i) {
        QWidget *w = g->itemAt(i)->widget();
        if (!w || !w->property("fcSection").isValid()) continue;
        int r, c, rs, cs;
        g->getItemPosition(i, &r, &c, &rs, &cs);
        if (w->property("fcSection").toString() == title) from = r, header = w;
    }
    if (from < 0) return nullptr;
    for (int i = 0; i < g->count(); ++i) {
        QWidget *w = g->itemAt(i)->widget();
        if (!w || !w->property("fcSection").isValid()) continue;
        int r, c, rs, cs;
        g->getItemPosition(i, &r, &c, &rs, &cs);
        if (r > from) to = std::min(to, r);
    }
    auto *page = new QWidget;
    auto *ng = new QGridLayout(page);
    ng->setHorizontalSpacing(g->horizontalSpacing());
    ng->setVerticalSpacing(8);
    for (int c = 0; c < 4; ++c) {
        ng->setColumnStretch(c, g->columnStretch(c));
        ng->setColumnMinimumWidth(c, g->columnMinimumWidth(c));
    }
    for (int i = g->count() - 1; i >= 0; --i) {
        int r, c, rs, cs;
        g->getItemPosition(i, &r, &c, &rs, &cs);
        if (r < from || r >= to) continue;
        QLayoutItem *it = g->takeAt(i);
        if (it->widget() == header) {
            header->hide();
            header->deleteLater();
            delete it;
            continue;
        }
        if (QWidget *w = it->widget()) {
            const bool hidden = w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide);
            ng->addWidget(w, r - from, c, rs, cs, it->alignment());
            if (hidden) w->hide();
            delete it;
        } else
            ng->addItem(it, r - from, c, rs, cs, it->alignment());
    }
    // Sekme sırası satır sırasıyla aynı kalsın
    ng->setRowStretch(to - from, 1);
    return page;
}
