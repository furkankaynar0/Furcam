#include "OpShell.h"
#include "Art.h"
#include "OpForm.h"
#include "Theme.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QDialog>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QTimer>
#include <QWindow>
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
const Look kLook[] = {{"Sınır", "box-select", 0},             {"Kesme", "route", 1},             {"Derinlik", "arrow-down", 2},
                      {"Kütük", "package", 3},              {"Başlangıç/Bitiş", "map-pin", 4}, {"Başlangıç noktası", "map-pin", 4},
                      {"Yaklaşma", "log-in", 5},            {"Yaklaşma/Bağlantı", "log-in", 5}, {"Bağlantılar", "link", 6},
                      {"Kontrol", "shield-check", 7},       {"Filtre", "funnel", 8},           {"Helisel", "loader-circle", 9},
                      {"Derin Delik", "drill", 10},         {"Çubuk Çekme", "refresh-cw", 11}, {"Alan", "ruler", 12},
                      {"Bilgi", "info", 99}};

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

    // Sistem başlığı yerine FurCam başlığı
    if (QWidget *win = window(); win != this) {
        win->setWindowFlags((win->windowFlags() & ~Qt::WindowType_Mask) | Qt::Dialog | Qt::FramelessWindowHint);
        win->installEventFilter(this);
    }

    // ---- başlık: resim, ad, takım, ayar arama, küçült, kapat ----
    m_head = new QFrame;
    m_head->setObjectName(QStringLiteral("opHead"));
    m_head->setFixedHeight(46);
    m_head->installEventFilter(this);
    auto *h = new QHBoxLayout(m_head);
    h->setContentsMargins(12, 4, 8, 4);
    h->setSpacing(9);
    auto *pic = new QLabel;
    pic->setPixmap(picture.pixmap(QSize(46, 36), devicePixelRatioF()));
    h->addWidget(pic);
    m_title = new QLabel(title);
    m_title->setObjectName(QStringLiteral("opTitle"));
    auto *t = new QLabel(tool);
    t->setObjectName(QStringLiteral("opTool"));
    t->setToolTip(QStringLiteral("İşlemin takımı. Değiştirmek için soldaki listede işleme sağ tıklayın."));
    t->setMinimumWidth(20);
    h->addWidget(m_title);
    h->addWidget(t, 1);
    m_search = new QLineEdit;
    m_search->setProperty("fcNoUndo", true);
    m_search->setObjectName(QStringLiteral("opSearch"));
    m_search->setPlaceholderText(QStringLiteral("Ayar ara"));
    m_search->setFixedWidth(160);
    m_search->addAction(art::line(QStringLiteral("search")), QLineEdit::LeadingPosition);
    h->addWidget(m_search);
    auto headButton = [&](const QString &icon, const QString &tip) {
        auto *b = new QToolButton;
        b->setIconSize(QSize(18, 18));
        b->setFixedSize(30, 30);
        if (!icon.isEmpty()) b->setIcon(art::line(icon, Qt::white));
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        h->addWidget(b);
        return b;
    };
    m_fold = headButton(QString(), QString());
    m_fold->setObjectName(QStringLiteral("opFold"));
    connect(m_fold, &QToolButton::clicked, this, [this] { setCollapsed(!m_collapsed); });
    auto *close = headButton(QStringLiteral("x"), QStringLiteral("Vazgeç (Esc)"));
    connect(close, &QToolButton::clicked, this, [this] {
        if (auto *d = qobject_cast<QDialog *>(window())) d->reject();
    });
    paintHead(true);
    v->addWidget(m_head);

    // Alt çubuk: Vazgeç, en sağda Tamam, hesapla
    if (auto *cancel = m_footer->findChild<QPushButton *>(QStringLiteral("cancel"))) cancel->setText(QStringLiteral("Vazgeç"));
    if (auto *ok = m_footer->findChild<QPushButton *>(QStringLiteral("ok"))) {
        ok->setText(QStringLiteral("Tamam, hesapla"));
        if (auto *fl = qobject_cast<QHBoxLayout *>(m_footer->layout())) fl->removeWidget(ok), fl->addWidget(ok);
    }

    // ---- gövde: bölümler | ayarlar ----
    m_body = new QWidget;
    auto *b = new QHBoxLayout(m_body);
    b->setContentsMargins(0, 0, 0, 0);
    b->setSpacing(0);
    auto *nav = new QFrame;
    nav->setObjectName(QStringLiteral("opNav"));
    nav->setFixedWidth(162);
    nav->setStyleSheet(QStringLiteral("#opNav { background: %1; border: none; border-right: 1px solid %2; }"
                                      "#opNav QToolButton { background: transparent; border: none; border-radius: 8px; padding: 6px 7px; text-align: left; }"
                                      "#opNav QToolButton:hover { background: %2; }"
                                      "#opNav QToolButton:checked { background: %3; color: %4; font-weight: bold; }")
                           .arg(c.page.name(), c.bg.name(), c.accentSoft.name(), c.accent.name()));
    m_nav = new QVBoxLayout(nav);
    m_nav->setContentsMargins(8, 10, 6, 10);
    m_nav->setSpacing(3);
    b->addWidget(nav);
    auto *wrap = new QWidget;
    auto *w = new QVBoxLayout(wrap);
    w->setContentsMargins(8, 6, 4, 6);
    w->addWidget(m_stack ? static_cast<QWidget *>(m_stack) : m_tabs);
    b->addWidget(wrap, 1);
    v->addWidget(m_body, 1);
    v->addWidget(m_footer);

    m_tabs->tabBar()->hide();
    m_tabs->setDocumentMode(true);
    m_tabs->setStyleSheet(QStringLiteral("QTabWidget::pane { border: none; }"));
    // Kenar çizgisi ve sağ alt köşeden boyutlandırma
    setObjectName(QStringLiteral("opShell"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#opShell { border: 1px solid %1; }").arg(c.headBack.name()));
    v->setContentsMargins(1, 1, 1, 1);
    m_grip = new QSizeGrip(this);
    m_grip->resize(14, 14);
    setCollapsed(false);
}

void OpShell::build(const QStringList &pages, bool warning) {
    for (int i = 0; i < m_tabs->count(); ++i) m_sections.push_back({m_tabs->tabText(i).trimmed(), 0, i, nullptr});
    for (int i = 0; i < pages.size(); ++i) m_sections.push_back({pages[i], i + 1, -1, nullptr});
    std::stable_sort(m_sections.begin(), m_sections.end(), [](const Section &a, const Section &b) { return lookFor(a.name).rank < lookFor(b.name).rank; });
    for (Section &s : m_sections) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setProperty("fcNoUndo", true);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        b->setIconSize(QSize(18, 18));
        const QColor accent = currentTheme().ribbon.accent;
        const QString iconName = warning && s.name == QStringLiteral("Bilgi") ? QStringLiteral("triangle-alert") : QString::fromUtf8(lookFor(s.name).icon);
        connect(b, &QToolButton::toggled, b, [b, iconName, accent](bool on) { b->setIcon(on ? art::line(iconName, accent) : art::line(iconName)); });
        b->setText(QLatin1Char(' ') + sentenceCase(s.name));
        const int page = s.page, tab = s.tab;
        connect(b, &QToolButton::clicked, this, [this, page, tab] {
            if (tab >= 0) m_tabs->setCurrentIndex(tab);
            if (m_stack) m_stack->setCurrentIndex(page);
            sync();
        });
        b->setIcon(art::line(iconName));
        s.button = b;
        m_nav->addWidget(b);
    }
    m_nav->addStretch(1);
    connect(m_tabs, &QTabWidget::currentChanged, this, &OpShell::sync);
    if (m_stack) connect(m_stack, &QStackedWidget::currentChanged, this, &OpShell::sync);
    setupSearch();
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
    m_search->setVisible(!on);
    m_grip->setVisible(!on);
    m_fold->setIcon(art::line(on ? QStringLiteral("square") : QStringLiteral("minus"), Qt::white));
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

void OpShell::paintHead(bool front) {
    const RibbonColors &c = currentTheme().ribbon;
    m_head->setStyleSheet(QStringLiteral("#opHead { background: %1; border: none; }"
                                         "#opTitle { color: white; font-family: '%2'; font-weight: bold; font-size: 17px; }"
                                         "#opTool { color: rgba(255,255,255,180); }"
                                         "#opHead QToolButton { background: transparent; border: none; border-radius: 6px; }"
                                         "#opHead QToolButton:hover { background: rgba(255,255,255,45); }")
                              .arg((front ? c.head : c.headBack).name(), art::condensed()));
}

// Ayar arama: yazılan ad bölümlerdeki bütün alanlarda aranır, seçilince o bölüm açılır ve alan odaklanır
void OpShell::setupSearch() {
    QStringList names;
    QList<QWidget *> fields;
    for (const OpForm *f : m_tabs->findChildren<OpForm *>())
        for (const OpForm::Entry &e : f->entries()) {
            QString page;
            for (const Section &s : m_sections)
                if (s.tab >= 0 && m_tabs->widget(s.tab)->isAncestorOf(f)) page = s.name;
            QString n = QStringLiteral("%1  (%2)").arg(e.label, page);
            for (int k = 2; names.contains(n); ++k) n = QStringLiteral("%1 %3  (%2)").arg(e.label, page).arg(k);
            names << n;
            fields << e.field;
        }
    m_search->setVisible(!names.isEmpty());
    auto *comp = new QCompleter(names, m_search);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    comp->setFilterMode(Qt::MatchContains);
    comp->setMaxVisibleItems(12);
    m_search->setCompleter(comp);
    comp->popup()->setMinimumWidth(260);
    connect(comp, qOverload<const QString &>(&QCompleter::activated), this, [this, names, fields](const QString &t) {
        const int i = int(names.indexOf(t));
        if (i >= 0) jumpTo(fields[i]);
        QTimer::singleShot(0, m_search, &QLineEdit::clear);
    });
    m_search->installEventFilter(this);
}

void OpShell::jumpTo(QWidget *field) {
    for (const Section &s : m_sections)
        if (s.tab >= 0 && m_tabs->widget(s.tab)->isAncestorOf(field)) {
            s.button->click();
            if (auto *sc = qobject_cast<QScrollArea *>(m_tabs->widget(s.tab))) sc->ensureWidgetVisible(field, 20, 60);
        }
    QWidget *target = field;
    if (target->focusPolicy() == Qt::NoFocus)
        for (QWidget *w : field->findChildren<QWidget *>())
            if (w->focusPolicy() & Qt::TabFocus && w->isVisibleTo(field)) {
                target = w;
                break;
            }
    target->setFocus(Qt::ShortcutFocusReason);
}

// İlk açılışta ana pencerenin sağına yerleşir: parça solda görünür kalır
void OpShell::placeWindow() {
    QWidget *win = window(), *over = win->parentWidget() ? win->parentWidget()->window() : nullptr;
    const QScreen *sc = win->screen();
    if (!sc) return;
    const QRect area = sc->availableGeometry();
    QPoint pos = win->pos();
    if (!m_placed && over) pos = QPoint(over->geometry().right() - win->width() - 70, over->geometry().top() + std::max(60, (over->height() - win->height()) / 2 + 40));
    m_placed = true;
    pos.setX(std::clamp(pos.x(), area.left(), std::max(area.left(), area.right() - win->width())));
    pos.setY(std::clamp(pos.y(), area.top(), std::max(area.top(), area.bottom() - win->height())));
    if (pos != win->pos()) win->move(pos);
}

void OpShell::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    m_grip->move(width() - m_grip->width() - 1, height() - m_grip->height() - 1);
    m_grip->raise();
    if (m_placed) QTimer::singleShot(0, this, &OpShell::placeWindow);  // büyüyen pencere ekrandan taşmasın
}

bool OpShell::eventFilter(QObject *o, QEvent *e) {
    const QEvent::Type t = e->type();
    if (o == m_head) {
        if (t == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton) {
            if (QWindow *w = window()->windowHandle(); w && w->startSystemMove()) return true;
        } else if (t == QEvent::MouseButtonDblClick) {
            setCollapsed(!m_collapsed);
            return true;
        }
    } else if (o == m_search && t == QEvent::KeyPress) {
        // Enter aramada ilk sonuca gider, pencereyi kapatmaz
        const int key = static_cast<QKeyEvent *>(e)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            QCompleter *c = m_search->completer();
            if (!m_search->text().trimmed().isEmpty()) {
                c->setCompletionPrefix(m_search->text().trimmed());
                if (c->completionCount() > 0) {
                    c->popup()->hide();
                    emit c->activated(c->currentCompletion());
                }
            }
            return true;
        }
        if (key == Qt::Key_Escape && !m_search->text().isEmpty()) {
            m_search->clear();
            return true;
        }
    } else if (o == window()) {
        if (t == QEvent::WindowActivate) paintHead(true);
        else if (t == QEvent::WindowDeactivate) paintHead(false);
        else if (t == QEvent::Show && !m_placed) placeWindow();
    }
    return QWidget::eventFilter(o, e);
}
