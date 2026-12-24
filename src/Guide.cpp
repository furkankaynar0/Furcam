#include "Guide.h"
#include "Art.h"
#include "Theme.h"

#include <QFile>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace guide {
namespace {

// Türkçe büyük / küçük harf ve aksan farkı aramayı bozmasın: "isleme" de "İşleme"yi bulur
QString fold(const QString &s) {
    static const QLocale tr(QLocale::Turkish);
    QString r = tr.toLower(s);
    const QString from = QStringLiteral("çğıöşü"), to = QStringLiteral("cgiosu");
    for (QChar &c : r)
        if (const qsizetype i = from.indexOf(c); i >= 0) c = to[i];
    return r;
}

const Topic *topicOf(const QString &id) {
    for (const Topic &t : topics())
        if (t.id == id) return &t;
    return nullptr;
}

QString inlineHtml(const QString &s) {
    static const QRegularExpression bold(QStringLiteral("\\*\\*(.+?)\\*\\*"));
    static const QRegularExpression link(QStringLiteral("\\{([a-z0-9-]+)\\}"));  // program satırı alanları {T} büyük harflidir
    QString h = s.toHtmlEscaped();
    h.replace(bold, QStringLiteral("<b>\\1</b>"));
    QString out;
    qsizetype at = 0;
    for (auto it = link.globalMatch(h); it.hasNext();) {
        const auto m = it.next();
        const Topic *t = topicOf(m.captured(1));
        out += h.mid(at, m.capturedStart() - at);
        out += t ? QStringLiteral("<a href='konu:%1'>%2</a>").arg(t->id, t->title.toHtmlEscaped()) : m.captured(0);
        at = m.capturedEnd();
    }
    return out + h.mid(at);
}

}  // namespace

std::vector<Topic> parse(const QString &text) {
    std::vector<Topic> out;
    for (QString line : text.split(QLatin1Char('\n'))) {
        line = line.trimmed();
        if (line.startsWith(QLatin1Char(';'))) continue;
        if (line.startsWith(QStringLiteral("@ "))) {
            const QStringList p = line.mid(2).split(QLatin1Char('|'));
            if (p.size() != 6) continue;
            Topic t;
            t.id = p[0].trimmed(), t.programs = p[1].trimmed(), t.group = p[2].trimmed(), t.title = p[3].trimmed(), t.keywords = p[5].trimmed();
            if (p[4].trimmed() != QLatin1String("-")) t.pages = p[4].trimmed().split(QLatin1Char(' '));
            out.push_back(t);
        } else if (!out.empty() && !line.isEmpty())
            out.back().lines << line;
    }
    return out;
}

const std::vector<Topic> &topics() {
    static const std::vector<Topic> list = [] {
        QFile f(QStringLiteral(":/kilavuz/kilavuz.txt"));
        return f.open(QIODevice::ReadOnly) ? parse(QString::fromUtf8(f.readAll())) : std::vector<Topic>();
    }();
    return list;
}

int score(const Topic &t, const QString &query) {
    const QString title = fold(t.title), keys = fold(t.keywords + QLatin1Char(' ') + t.group), body = fold(t.lines.join(QLatin1Char(' ')));
    int sum = 1;
    for (const QString &w : fold(query).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const int s = title.contains(w) ? 8 : keys.contains(w) ? 4 : body.contains(w) ? 1 : 0;
        if (!s) return 0;
        sum += s;
    }
    return sum;
}

QString html(const Topic &t) {
    const Theme &th = currentTheme();
    const QString line = th.ribbon.dim.name();
    QString h = QStringLiteral("<h2 style=\"font-family:'%1'\">%2</h2>").arg(art::condensed(), t.title.toHtmlEscaped());
    QString open;  // açık liste: ol / ul
    auto list = [&](const QString &tag) {
        if (open == tag) return;
        if (!open.isEmpty()) h += QStringLiteral("</%1>").arg(open);
        if (!tag.isEmpty()) h += QStringLiteral("<%1>").arg(tag);
        open = tag;
    };
    static const QRegularExpression step(QStringLiteral("^\\d+ "));
    for (const QString &l : t.lines) {
        if (step.match(l).hasMatch()) {
            list(QStringLiteral("ol"));
            h += QStringLiteral("<li style='margin-bottom:5px'>%1</li>").arg(inlineHtml(l.section(QLatin1Char(' '), 1)));
        } else if (l.startsWith(QStringLiteral("- "))) {
            list(QStringLiteral("ul"));
            h += QStringLiteral("<li style='margin-bottom:5px'>%1</li>").arg(inlineHtml(l.mid(2)));
        } else {
            list(QString());
            if (l.startsWith(QStringLiteral("! ")))
                h += QStringLiteral("<table width='100%' cellpadding='8' style='margin-top:8px;margin-bottom:8px'><tr><td style='background-color:%1'><b>Dikkat:</b> %2</td></tr></table>")
                         .arg(th.dark ? QStringLiteral("#4A3A12") : QStringLiteral("#FFF1CC"), inlineHtml(l.mid(2)));
            else if (l.startsWith(QStringLiteral("= ")))
                h += QStringLiteral("<h4 style='margin-top:14px;margin-bottom:4px'>%1</h4>").arg(inlineHtml(l.mid(2)));
            else if (l.startsWith(QStringLiteral("[resim] "))) {
                const QString file = l.mid(8).section(QLatin1Char('|'), 0, 0).trimmed(), note = l.section(QLatin1Char('|'), 1).trimmed();
                h += QStringLiteral("<p style='margin-top:10px;margin-bottom:2px'><img src=':/kilavuz/%1' width='640'></p><p style='margin-top:0;color:%2'>%3</p>").arg(file, line, inlineHtml(note));
            } else
                h += QStringLiteral("<p>%1</p>").arg(inlineHtml(l));
        }
    }
    list(QString());
    return h;
}

Dialog::Dialog(QChar program, std::function<void()> sample, QWidget *parent) : QDialog(parent), m_program(program) {
    setWindowTitle(QStringLiteral("Kılavuz"));
    setObjectName(QStringLiteral("kilavuz"));
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    const QSize room = parent ? parent->screen()->availableSize() * 0.92 : QSize(1000, 760);
    resize(QSize(1000, 760).boundedTo(room));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);
    auto *h = new QHBoxLayout;
    h->setSpacing(12);
    v->addLayout(h, 1);
    auto *left = new QVBoxLayout;
    left->setSpacing(8);
    h->addLayout(left);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Ara: kütük, sıfır, artık…"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(270);
    left->addWidget(m_search);
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(false);
    m_tree->setItemsExpandable(false);
    m_tree->setIndentation(12);
    m_tree->setFixedWidth(270);
    left->addWidget(m_tree, 1);
    m_text = new QTextBrowser;
    m_text->setOpenLinks(false);
    m_text->document()->setDocumentMargin(16);
    h->addWidget(m_text, 1);
    auto *foot = new QHBoxLayout;
    v->addLayout(foot);
    auto *hint = new QLabel(QStringLiteral("F1 bulunduğun adımın sayfasını açar."));
    hint->setStyleSheet(QStringLiteral("color:%1").arg(currentTheme().ribbon.dim.name()));
    foot->addWidget(hint, 1);
    auto *close = new QPushButton(QStringLiteral("Kapat"));
    close->setAutoDefault(false);
    foot->addWidget(close);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    if (sample) {
        auto *b = new QPushButton(QStringLiteral("Örnek işi aç"));
        b->setObjectName(QStringLiteral("ok"));
        b->setAutoDefault(false);
        b->setToolTip(QStringLiteral("Hazır bir parça işlemleriyle açılır. Açık iş varsa önce sorulur"));
        foot->addWidget(b);
        connect(b, &QPushButton::clicked, this, [sample] { sample(); });
    }
    connect(m_search, &QLineEdit::textChanged, this, &Dialog::fill);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) {
        if (it && !it->data(0, Qt::UserRole).isNull()) showTopic(it->data(0, Qt::UserRole).toString());
    });
    connect(m_text, &QTextBrowser::anchorClicked, this, [this](const QUrl &u) {
        if (u.scheme() != QLatin1String("konu")) return;
        m_search->clear();
        showTopic(u.path());
    });
    fill(QString());
}

void Dialog::fill(const QString &query) {
    const QSignalBlocker quiet(m_tree);
    m_tree->clear();
    std::vector<std::pair<int, const Topic *>> hits;
    for (const Topic &t : topics())
        if (t.programs.contains(m_program))
            if (const int s = score(t, query)) hits.push_back({s, &t});
    const bool searching = !query.trimmed().isEmpty();
    if (searching) std::stable_sort(hits.begin(), hits.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    QTreeWidgetItem *group = nullptr;
    for (const auto &[s, t] : hits) {
        if (!searching && (!group || group->text(0) != t->group)) {
            group = new QTreeWidgetItem(m_tree, {t->group});
            group->setFlags(Qt::ItemIsEnabled);
            QFont f = m_tree->font();
            f.setBold(true);
            group->setFont(0, f);
        }
        auto *it = searching ? new QTreeWidgetItem(m_tree) : new QTreeWidgetItem(group);
        it->setText(0, t->title);
        it->setToolTip(0, t->title);
        it->setData(0, Qt::UserRole, t->id);
        if (t->id == m_current) m_tree->setCurrentItem(it);
    }
    if (hits.empty()) (new QTreeWidgetItem(m_tree, {QStringLiteral("Bulunamadı. Başka bir sözcük dene.")}))->setFlags(Qt::NoItemFlags);
    m_tree->expandAll();
    if (searching && !hits.empty()) showTopic(hits.front().second->id);
}

bool Dialog::showTopic(const QString &id) {
    const Topic *t = topicOf(id);
    if (!t || !t->programs.contains(m_program)) return false;
    if (m_current != id) {
        m_current = id;
        QString h = html(*t);
        // QTextBrowser resmi kaba küçültür; ekranın çözünürlüğüne göre önceden yumuşak küçültülür
        m_text->clear();
        static const QRegularExpression img(QStringLiteral("src=':/kilavuz/([^']+)' width='640'"));
        for (auto it = img.globalMatch(QString(h)); it.hasNext();) {
            const auto m = it.next();
            QImage pic(QStringLiteral(":/kilavuz/") + m.captured(1));
            const int w = std::min(640, pic.width());
            const double dpr = devicePixelRatioF();
            if (pic.width() > w * dpr) pic = pic.scaledToWidth(int(w * dpr), Qt::SmoothTransformation);
            m_text->document()->addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("kilavuz:") + m.captured(1)), pic);
            h.replace(m.captured(0), QStringLiteral("src='kilavuz:%1' width='%2'").arg(m.captured(1)).arg(w));
        }
        m_text->setHtml(h);
        m_text->verticalScrollBar()->setValue(0);
    }
    const QSignalBlocker quiet(m_tree);
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == id) m_tree->setCurrentItem(*it);
    return true;
}

void Dialog::showPage(int page) {
    m_search->clear();
    const QString want = m_program + QString::number(page);
    const Topic *first = nullptr;
    for (const Topic &t : topics()) {
        if (!t.programs.contains(m_program)) continue;
        if (!first) first = &t;
        if (t.pages.contains(want)) {
            showTopic(t.id);
            return;
        }
    }
    if (first) showTopic(first->id);
}

void Dialog::search(const QString &text) { m_search->setText(text); }

int Dialog::listed() const {
    int n = 0;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) n += !(*it)->data(0, Qt::UserRole).isNull();
    return n;
}

Dialog *open(QWidget *window, QChar program, int page, std::function<void()> sample) {
    auto *d = window->findChild<Dialog *>(QStringLiteral("kilavuz"));
    if (!d) d = new Dialog(program, std::move(sample), window);
    d->showPage(page);
    d->show();
    d->raise();
    d->activateWindow();
    return d;
}

}  // namespace guide
