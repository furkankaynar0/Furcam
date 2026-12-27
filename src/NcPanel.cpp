#include "NcPanel.h"
#include "Art.h"
#include "Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

// ---- Renklendirme: G / M mavi, T S F H D turuncu, koordinat yeşil, açıklama gri ----
class NcColors : public QSyntaxHighlighter {
public:
    explicit NcColors(QTextDocument *doc) : QSyntaxHighlighter(doc) { build(); }
    void retheme() {
        if (m_dark == currentTheme().dark) return;
        build();
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override {
        for (const auto &r : m_rules) {
            auto it = r.first.globalMatch(text);
            while (it.hasNext()) {
                const auto m = it.next();
                setFormat(int(m.capturedStart()), int(m.capturedLength()), r.second);
            }
        }
    }

private:
    void build() {
        m_dark = currentTheme().dark;
        const auto fmt = [this](QColor light, QColor dark, bool bold = false) {
            QTextCharFormat f;
            f.setForeground(m_dark ? dark : light);
            if (bold) f.setFontWeight(QFont::Bold);
            return f;
        };
        m_rules = {{QRegularExpression(QStringLiteral("\\b[GMgm]\\d+(\\.\\d+)?")), fmt(QColor(0x1558B0), QColor(0x78B4FF), true)},
                   {QRegularExpression(QStringLiteral("\\b[TSFHDtsfhd]-?\\d*\\.?\\d+\\.?")), fmt(QColor(0xA8430A), QColor(0xFFB060), true)},
                   {QRegularExpression(QStringLiteral("\\b[XYZABCUVWIJKRQPxyzabcuvwijkrqp]-?\\d*\\.?\\d+\\.?")), fmt(QColor(0x1B6B3F), QColor(0x7FD69A))},
                   {QRegularExpression(QStringLiteral("^\\s*[Nn]\\d+")), fmt(QColor(0x526472), QColor(0x9FB0BC))},
                   {QRegularExpression(QStringLiteral("^\\s*[%Oo]\\d*")), fmt(QColor(0x15242F), QColor(0xFFFFFF), true)},
                   {QRegularExpression(QStringLiteral("\\([^)]*\\)|;.+$")), fmt(QColor(0x5B6C79), QColor(0x93A4B0))}};
    }
    bool m_dark = false;
    std::vector<std::pair<QRegularExpression, QTextCharFormat>> m_rules;
};

// ---- Satır numaraları ----
namespace {
class Gutter : public QWidget {
public:
    explicit Gutter(NcView *v) : QWidget(v), m_view(v) {}
    QSize sizeHint() const override { return {m_view->gutterWidth(), 0}; }

protected:
    void paintEvent(QPaintEvent *e) override { m_view->paintGutter(e); }

private:
    NcView *m_view;
};
}  // namespace

NcView::NcView(QWidget *parent) : QPlainTextEdit(parent), m_gutter(new Gutter(this)) {
    setReadOnly(true);
    setProperty("fcNoUndo", true);  // kod düzenlenirken yazı kutusunun kendi geri alı
    setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    setLineWrapMode(NoWrap);
    setFont(art::mono(10));
    setFrameShape(QFrame::NoFrame);
    setStyleSheet(QStringLiteral("QPlainTextEdit { background: palette(base); border: none; border-top: 1px solid palette(mid); }"));
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { setViewportMargins(gutterWidth(), 0, 0, 0); });
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect &r, int dy) {
        if (dy) m_gutter->scroll(0, dy);
        else m_gutter->update(0, r.y(), m_gutter->width(), r.height());
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        markLine();
        if (hasFocus() || m_jump) emit linePicked(textCursor().blockNumber());
    });
    setViewportMargins(gutterWidth(), 0, 0, 0);
    markLine();
}

int NcView::gutterWidth() const {
    const int digits = std::max(3, int(QString::number(std::max(1, blockCount())).size()));
    return fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits + 22;
}

void NcView::resizeEvent(QResizeEvent *e) {
    QPlainTextEdit::resizeEvent(e);
    const QRect r = contentsRect();
    m_gutter->setGeometry(r.left(), r.top(), gutterWidth(), r.height());
}

void NcView::changeEvent(QEvent *e) {
    QPlainTextEdit::changeEvent(e);
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::StyleChange) markLine();
}

void NcView::markLine() {
    QList<QTextEdit::ExtraSelection> list;
    if (!document()->isEmpty()) {
        QTextEdit::ExtraSelection s;
        s.format.setBackground(currentTheme().ribbon.accentSoft);
        s.format.setProperty(QTextFormat::FullWidthSelection, true);
        s.cursor = textCursor();
        s.cursor.clearSelection();
        list << s;
    }
    setExtraSelections(list);
    m_gutter->update();
}

void NcView::gotoLine(int line) {
    const QTextBlock b = document()->findBlockByNumber(std::clamp(line, 0, std::max(0, blockCount() - 1)));
    if (!b.isValid()) return;
    // Önce sona, sonra satıra: satır görünümün üst bölümünde kalır
    {
        const QSignalBlocker block(this);
        moveCursor(QTextCursor::End);
    }
    QTextCursor c(b);
    m_jump = true;
    setTextCursor(c);
    m_jump = false;
    ensureCursorVisible();
}

void NcView::paintGutter(QPaintEvent *e) {
    QPainter p(m_gutter);
    const RibbonColors &c = currentTheme().ribbon;
    p.fillRect(e->rect(), palette().color(QPalette::Base));
    if (document()->isEmpty()) return;
    p.setFont(font());
    const int cur = textCursor().blockNumber();
    for (QTextBlock b = firstVisibleBlock(); b.isValid(); b = b.next()) {
        const QRectF r = blockBoundingGeometry(b).translated(contentOffset());
        if (r.top() > e->rect().bottom()) break;
        if (r.bottom() < e->rect().top()) continue;
        const QRectF row(0, r.top(), m_gutter->width(), r.height());
        if (b.blockNumber() == cur) p.fillRect(row, c.accentSoft);
        p.setPen(b.blockNumber() == cur ? c.accent : c.dim);
        p.drawText(row.adjusted(0, 0, -12, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(b.blockNumber() + 1));
    }
}

void colorizeNc(NcView *view) { new NcColors(view->document()); }

// ---- Koddan takım konumu ----
NcPosition ncPositionAt(const QString &code, int line) {
    static const QRegularExpression word(QStringLiteral("([A-Z])\\s*(-?\\d*\\.?\\d+)"));
    static const QRegularExpression comment(QStringLiteral("\\([^)]*\\)"));
    NcPosition r;
    int from = 0;
    for (int i = 0; i <= line && from <= code.size(); ++i) {
        int to = int(code.indexOf(QLatin1Char('\n'), from));
        if (to < 0) to = int(code.size());
        QString s = code.mid(from, to - from);
        from = to + 1;
        if (s.isEmpty() || s.contains(QLatin1String("G28")) || s.contains(QLatin1String("G30")) || s.contains(QLatin1String("G10"))) continue;
        if (s.contains(QLatin1Char('('))) s.remove(comment);
        auto it = word.globalMatch(s);
        while (it.hasNext()) {
            const auto m = it.next();
            const double v = m.capturedView(2).toDouble();
            switch (m.capturedView(1).at(0).unicode()) {
            case 'X': r.x = v; r.hasX = true; break;
            case 'Y': r.y = v; r.hasY = true; break;
            case 'Z': r.z = v; r.hasZ = true; break;
            case 'A': r.a = v; break;
            case 'C': r.c = v; break;
            default: break;
            }
        }
    }
    return r;
}

// ---- Panel ----
NcPanel::NcPanel(QWidget *parent) : QWidget(parent) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    const auto tool = [](const QString &icon, const QString &tip) {
        auto *b = new QToolButton;
        b->setIcon(art::line(icon));
        b->setIconSize(QSize(18, 18));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        return b;
    };
    auto *head = new QHBoxLayout;
    head->setContentsMargins(12, 8, 8, 4);
    head->setSpacing(6);
    m_title = new QLabel(QStringLiteral("NC Kod"));
    m_title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 15px;").arg(art::condensed()));
    m_control = new QLabel;
    m_control->setStyleSheet(QStringLiteral("color: palette(dark);"));
    head->addWidget(m_title);
    head->addWidget(m_control, 1);
    QToolButton *search = tool(QStringLiteral("search"), QStringLiteral("Kodda ara (Enter: sonraki, Shift+Enter: önceki)"));
    m_refresh = tool(QStringLiteral("refresh-cw"), QStringLiteral("NC kodu yeniden oluştur"));
    QToolButton *copy = tool(QStringLiteral("copy"), QStringLiteral("Bütün kodu panoya kopyala"));
    head->addWidget(search);
    head->addWidget(m_refresh);
    head->addWidget(copy);
    v->addLayout(head);

    auto *row = new QHBoxLayout;
    row->setContentsMargins(12, 0, 8, 8);
    row->setSpacing(6);
    m_ops = new QComboBox;
    m_ops->setToolTip(QStringLiteral("Seçilen işlemin koduna gider"));
    m_ops->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_ops->setMinimumContentsLength(8);
    m_ops->addItem(QStringLiteral("İşleme git"));
    m_ops->setEnabled(false);
    m_options = new QPushButton(QStringLiteral("Seçenekler"));
    m_options->setAutoDefault(false);
    m_save = new QPushButton(art::line(QStringLiteral("download"), currentTheme().ribbon.accentOn), QStringLiteral("NC kaydet"));
    m_save->setObjectName(QStringLiteral("ok"));
    m_save->setAutoDefault(false);
    row->addWidget(m_ops, 1);
    row->addStretch();
    row->addWidget(m_options);
    row->addWidget(m_save);
    v->addLayout(row);

    m_findBar = new QFrame;
    auto *fl = new QHBoxLayout(m_findBar);
    fl->setContentsMargins(12, 0, 8, 8);
    fl->setSpacing(4);
    m_findEdit = new QLineEdit;
    m_findEdit->setPlaceholderText(QStringLiteral("Kodda ara, ör. T9, Z-15, M08"));
    m_findEdit->setClearButtonEnabled(true);
    m_found = new QLabel;
    m_found->setStyleSheet(QStringLiteral("color: palette(dark);"));
    QToolButton *up = tool(QStringLiteral("arrow-up"), QStringLiteral("Önceki"));
    QToolButton *down = tool(QStringLiteral("arrow-down"), QStringLiteral("Sonraki"));
    QToolButton *shut = tool(QStringLiteral("x"), QStringLiteral("Aramayı kapat"));
    fl->addWidget(m_findEdit, 1);
    fl->addWidget(m_found);
    fl->addWidget(up);
    fl->addWidget(down);
    fl->addWidget(shut);
    m_findBar->hide();
    v->addWidget(m_findBar);

    m_view = new NcView;
    m_colors = new NcColors(m_view->document());
    v->addWidget(m_view, 1);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_info->setStyleSheet(QStringLiteral("QLabel { border-top: 1px solid palette(mid); padding: 8px 12px; }"));
    v->addWidget(m_info);

    connect(search, &QToolButton::clicked, this, &NcPanel::openSearch);
    connect(copy, &QToolButton::clicked, this, [this] {
        QApplication::clipboard()->setText(m_view->toPlainText());
        emit copied();
    });
    connect(up, &QToolButton::clicked, this, [this] { find(true); });
    connect(down, &QToolButton::clicked, this, [this] { find(false); });
    connect(shut, &QToolButton::clicked, this, [this] { m_findBar->hide(); m_view->setFocus(); });
    connect(m_findEdit, &QLineEdit::returnPressed, this, [this] { find(QApplication::keyboardModifiers() & Qt::ShiftModifier); });
    connect(m_findEdit, &QLineEdit::textChanged, this, [this] { m_found->clear(); });
    auto *esc = new QShortcut(Qt::Key_Escape, m_findBar);
    esc->setContext(Qt::WidgetWithChildrenShortcut);
    connect(esc, &QShortcut::activated, shut, &QToolButton::click);
    connect(m_ops, qOverload<int>(&QComboBox::activated), this, [this](int i) {
        if (i > 0 && i <= int(m_marks.size())) m_view->gotoLine(m_marks[size_t(i - 1)].line);
    });
    connect(m_view, &QPlainTextEdit::textChanged, this, &NcPanel::updateTitle);
    connect(m_view, &NcView::linePicked, this, [this](int line) {
        const int op = opAt(line);
        for (int i = 0; i < int(m_marks.size()); ++i)
            if (m_marks[size_t(i)].op == op) m_ops->setCurrentIndex(i + 1);
        if (op < 0) m_ops->setCurrentIndex(0);
        emit linePicked(line);
    });
}

void NcPanel::setSimple() {
    m_ops->hide();
    m_options->hide();
    m_refresh->hide();
    m_info->hide();
}

void NcPanel::setControl(const QString &name) { m_control->setText(name); }

void NcPanel::updateTitle() {
    static const QRegularExpression o(QStringLiteral("^\\s*([Oo]\\d+)"));
    QString t = QStringLiteral("NC Kod");
    QTextBlock b = m_view->document()->firstBlock();
    for (int i = 0; i < 4 && b.isValid(); ++i, b = b.next())
        if (const auto m = o.match(b.text()); m.hasMatch()) {
            t = m.captured(1).toUpper();
            break;
        }
    m_title->setText(t);
}

void NcPanel::setMarks(std::vector<NcMark> marks) {
    m_marks = std::move(marks);
    m_ops->clear();
    m_ops->addItem(QStringLiteral("İşleme git"));
    for (const NcMark &m : m_marks) m_ops->addItem(QStringLiteral("%1. %2").arg(m.op + 1).arg(m.label));
    m_ops->setEnabled(!m_marks.empty());
    // Belge görüntüsü: FURCAM_NCLINE=<satır>
    if (const int l = qEnvironmentVariableIntValue("FURCAM_NCLINE"); l > 0) QTimer::singleShot(300, this, [this, l] { m_view->gotoLine(l - 1); });
}

int NcPanel::opAt(int line) const {
    int op = -1;
    for (const NcMark &m : m_marks)
        if (m.line <= line) op = m.op;
    return op;
}

void NcPanel::gotoOp(int op) {
    for (const NcMark &m : m_marks)
        if (m.op == op) {
            m_view->gotoLine(m.line);
            return;
        }
}

void NcPanel::openSearch() {
    m_findBar->show();
    m_findEdit->setFocus();
    m_findEdit->selectAll();
}

void NcPanel::find(bool back) {
    const QString t = m_findEdit->text();
    if (t.isEmpty()) return;
    const QTextDocument::FindFlags f = back ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    QTextCursor c = m_view->document()->find(t, m_view->textCursor(), f);
    if (c.isNull()) {  // baştan / sondan sürdür
        QTextCursor s(m_view->document());
        if (back) s.movePosition(QTextCursor::End);
        c = m_view->document()->find(t, s, f);
    }
    if (c.isNull()) {
        m_found->setText(QStringLiteral("Yok"));
        return;
    }
    m_view->setTextCursor(c);
    m_found->setText(QStringLiteral("Satır %1").arg(c.blockNumber() + 1));
    emit m_view->linePicked(c.blockNumber());
}

void NcPanel::hideEvent(QHideEvent *e) {
    QWidget::hideEvent(e);
    emit closed();
}

void NcPanel::changeEvent(QEvent *e) {
    QWidget::changeEvent(e);
    if ((e->type() == QEvent::PaletteChange || e->type() == QEvent::StyleChange) && m_colors) {
        m_colors->retheme();
        m_save->setIcon(art::line(QStringLiteral("download"), currentTheme().ribbon.accentOn));
    }
}
