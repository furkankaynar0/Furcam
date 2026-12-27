#include "PostTemplateDialog.h"
#include "DialogUndo.h"
#include "Art.h"
#include "Theme.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayoutItem>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBlock>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
const QString kFrom = QStringLiteral("(>>FURCAM>>)"), kTo = QStringLiteral("(<<FURCAM<<)");
}

PostTemplateDialog::PostTemplateDialog(const PostTemplate &t, std::function<QString(const PostTemplate &)> preview, QWidget *parent)
    : QDialog(parent), m_t(t), m_preview(std::move(preview)) {
    setWindowTitle(QStringLiteral("Program Başı ve Sonu"));
    resize(1080, 640);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *h = new QHBoxLayout;
    h->setSpacing(14);
    v->addLayout(h, 1);
    m_list = new QListWidget;
    m_list->setFixedWidth(190);
    m_list->setSpacing(2);
    for (int b = 0; b < PostTemplate::Count; ++b) m_list->addItem(PostTemplate::title(b));
    h->addWidget(m_list);

    auto title = [](const QString &s) {
        auto *l = new QLabel(s);
        l->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 16px;").arg(art::condensed()));
        return l;
    };
    auto *mid = new QVBoxLayout;
    mid->setSpacing(8);
    h->addLayout(mid, 5);
    mid->addWidget(title(QStringLiteral("Satırlar")));
    m_hint = new QLabel;
    m_hint->setWordWrap(true);
    mid->addWidget(m_hint);
    m_edit = new QPlainTextEdit;
    m_edit->setFont(art::mono(11));
    m_edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    mid->addWidget(m_edit, 1);
    mid->addWidget(new QLabel(QStringLiteral("Tıklayınca satıra eklenir, programda değeri yazılır:")));
    m_chips = new QWidget;
    auto *grid = new QGridLayout(m_chips);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(6);
    mid->addWidget(m_chips);
    m_state = new QLabel;
    m_state->setWordWrap(true);
    m_state->setMinimumHeight(66);
    m_state->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    mid->addWidget(m_state);

    auto *right = new QVBoxLayout;
    right->setSpacing(8);
    h->addLayout(right, 5);
    right->addWidget(title(QStringLiteral("Programda görünüşü")));
    auto *note = new QLabel(QStringLiteral("Bu bölümün satırları renkli. Kesme hareketleri kısaltıldı."));
    note->setWordWrap(true);
    right->addWidget(note);
    m_view = new QPlainTextEdit;
    m_view->setReadOnly(true);
    m_view->setFont(art::mono(10));
    m_view->setLineWrapMode(QPlainTextEdit::NoWrap);
    right->addWidget(m_view, 1);

    auto *foot = new QHBoxLayout;
    v->addLayout(foot);
    m_reset = new QPushButton(QStringLiteral("FurCam'in satırlarına dön"));
    m_reset->setAutoDefault(false);
    m_reset->setToolTip(QStringLiteral("Yalnız açık bölümü ilk haline getirir"));
    foot->addWidget(m_reset);
    auto *box = new QDialogButtonBox;
    foot->addWidget(box, 1);
    m_ok = box->addButton(QStringLiteral("Tamam"), QDialogButtonBox::AcceptRole);
    m_ok->setObjectName(QStringLiteral("ok"));
    m_ok->setDefault(true);
    box->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole)->setAutoDefault(false);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_reset, &QPushButton::clicked, this, [this] { m_edit->setPlainText(PostTemplate().text[size_t(m_block)]); });
    connect(m_list, &QListWidget::currentRowChanged, this, &PostTemplateDialog::select);
    connect(m_edit, &QPlainTextEdit::textChanged, this, [this] {
        if (m_block < 0) return;
        m_t.text[size_t(m_block)] = m_edit->toPlainText().trimmed();
        refresh();
    });
    m_list->setCurrentRow(0);
    m_edit->setProperty("fcKept", true);
    dialogundo::addExtra(this, {[this] {
                                    QByteArray k;
                                    for (const QString &x : m_t.text) k += x.toUtf8() + '\0';
                                    return k;
                                },
                                [this] { return std::make_shared<const PostTemplate>(m_t); },
                                [this](const void *p) {
                                    const PostTemplate old = m_t;
                                    m_t = *static_cast<const PostTemplate *>(p);
                                    int b = m_block;  // değişen bölüm açılır
                                    for (int i = PostTemplate::Count; i-- > 0;)
                                        if (m_t.text[size_t(i)] != old.text[size_t(i)]) b = i;
                                    if (b != m_block) return select(b);
                                    const QSignalBlocker quiet(m_edit);
                                    const int at = m_edit->textCursor().position();
                                    m_edit->setPlainText(m_t.text[size_t(b)]);
                                    QTextCursor c = m_edit->textCursor();
                                    c.setPosition(std::min(at, int(m_edit->document()->characterCount()) - 1));
                                    m_edit->setTextCursor(c);
                                    refresh();
                                }});
}

void PostTemplateDialog::setText(const QString &text) { m_edit->setPlainText(text); }

void PostTemplateDialog::select(int block) {
    if (block < 0 || block >= PostTemplate::Count || block == m_block) return;
    m_block = block;
    m_list->setCurrentRow(block);
    m_hint->setText(PostTemplate::hint(block));
    auto *grid = static_cast<QGridLayout *>(m_chips->layout());
    while (QLayoutItem *it = grid->takeAt(0)) {
        if (it->widget()) {
            it->widget()->hide();
            it->widget()->deleteLater();
        }
        delete it;
    }
    int k = 0;
    for (const QString &n : PostTemplate::names(block)) {
        auto *b = new QToolButton;
        b->setText(QLatin1Char('{') + n + QLatin1Char('}'));
        b->setToolTip(PostTemplate::meaning(n));
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, n] {
            m_edit->insertPlainText(QLatin1Char('{') + n + QLatin1Char('}'));
            m_edit->setFocus();
        });
        grid->addWidget(b, k / 4, k % 4);
        ++k;
    }
    const QSignalBlocker block_(m_edit);
    m_edit->setPlainText(m_t.text[size_t(block)]);
    refresh();
}

void PostTemplateDialog::refresh() {
    const PostTemplate::Check c = m_t.check();
    m_ok->setEnabled(c.errors.isEmpty());
    m_reset->setEnabled(m_t.text[size_t(m_block)] != PostTemplate().text[size_t(m_block)]);
    const PostTemplate def;
    for (int b = 0; b < PostTemplate::Count; ++b)
        m_list->item(b)->setText(PostTemplate::title(b) + (m_t.text[size_t(b)] == def.text[size_t(b)] ? QString() : QStringLiteral("  •")));
    QStringList rows;
    const RibbonColors &rc = currentTheme().ribbon;
    for (const QString &e : c.errors) rows << QStringLiteral("<span style='color:#c43c32'><b>Düzeltin:</b> %1</span>").arg(e.toHtmlEscaped());
    for (const QString &w : c.warnings) rows << QStringLiteral("<span style='color:%1'><b>Dikkat:</b> %2</span>").arg(rc.warn.name(), w.toHtmlEscaped());
    if (rows.isEmpty()) rows << QStringLiteral("<span style='color:#2a9a40'>Satırlar tutarlı. Kaydederken bütün program yeniden denetlenir.</span>");
    if (rows.size() > 4) rows = rows.mid(0, 3) << QStringLiteral("ve %1 uyarı daha").arg(rows.size() - 3);
    m_state->setText(rows.join(QStringLiteral("<br>")));

    // Önizleme: açık bölüm işaretli yazdırılır, işaretler gösterilmez
    PostTemplate marked = m_t;
    marked.text[size_t(m_block)] = kFrom + QLatin1Char('\n') + m_t.text[size_t(m_block)] + QLatin1Char('\n') + kTo;
    QStringList out;
    std::vector<int> hot;
    bool in = false;
    for (const QString &l : m_preview(marked).split(QLatin1Char('\n'))) {
        if (l == kFrom || l == kTo) {
            in = l == kFrom;
            continue;
        }
        if (in) hot.push_back(int(out.size()));
        out << l;
    }
    m_view->setPlainText(out.join(QLatin1Char('\n')));
    QList<QTextEdit::ExtraSelection> sel;
    for (int i : hot) {
        QTextEdit::ExtraSelection s;
        s.cursor = QTextCursor(m_view->document()->findBlockByNumber(i));
        s.format.setBackground(rc.accentSoft);
        s.format.setProperty(QTextFormat::FullWidthSelection, true);
        sel << s;
    }
    m_view->setExtraSelections(sel);
    if (!hot.empty()) {
        QTextCursor cur(m_view->document()->findBlockByNumber(std::min(hot.front() + 14, int(out.size()) - 1)));
        m_view->setTextCursor(QTextCursor(m_view->document()->findBlockByNumber(std::max(0, hot.front() - 3))));
        m_view->ensureCursorVisible();
        m_view->setTextCursor(cur);
        m_view->ensureCursorVisible();
    }
}
