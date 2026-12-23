#include "NcCompareDialog.h"
#include "Art.h"
#include "Theme.h"

#include <QCheckBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QVBoxLayout>
#include <algorithm>

namespace {
constexpr int kStrip = 14;    // sağdaki değişiklik haritası
constexpr int kContext = 3;   // "yalnız değişenler"de çevredeki satır

struct Tint { QColor line, word; };
Tint tint(ncdiff::Row::Kind k, bool dark) {
    using R = ncdiff::Row;
    if (k == R::Changed) return dark ? Tint{QColor(0x4A, 0x3C, 0x14), QColor(0x8A, 0x68, 0x10)} : Tint{QColor(0xFF, 0xF4, 0xCF), QColor(0xFF, 0xD1, 0x55)};
    if (k == R::Added) return dark ? Tint{QColor(0x17, 0x40, 0x28), QColor(0x2A, 0x9A, 0x58)} : Tint{QColor(0xDA, 0xF3, 0xE1), QColor(0x4C, 0xB8, 0x74)};
    if (k == R::Removed) return dark ? Tint{QColor(0x4B, 0x20, 0x20), QColor(0xC0, 0x4A, 0x4A)} : Tint{QColor(0xFB, 0xDF, 0xDD), QColor(0xE0, 0x62, 0x5A)};
    return {};
}
}  // namespace

NcDiffView::NcDiffView(QWidget *parent) : QAbstractScrollArea(parent) {
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPointSize(10);
    setFont(f);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMinimumSize(560, 260);
}

int NcDiffView::rowHeight() const { return QFontMetrics(font()).height() + 3; }

void NcDiffView::setTexts(const QStringList &a, const QStringList &b, const ncdiff::Options &o) {
    m_a = a;
    m_b = b;
    m_r = ncdiff::compare(a, b, o);
    m_block = -1;
    layoutRows();
    verticalScrollBar()->setValue(0);
}

void NcDiffView::setOnlyChanges(bool on) {
    m_only = on;
    layoutRows();
    if (m_block >= 0) gotoBlock(m_block);
}

void NcDiffView::layoutRows() {
    m_shown.clear();
    const int n = int(m_r.rows.size());
    int until = -1, next = 0;  // until: son değişiklikten sonra gösterilecek satır; next: sıradaki öbek
    for (int i = 0; i < n; ++i) {
        if (m_only) {
            while (next < int(m_r.blocks.size()) && m_r.blocks[size_t(next)] < i) ++next;
            if (m_r.rows[size_t(i)].kind != ncdiff::Row::Same) until = i + kContext;
            const bool soon = next < int(m_r.blocks.size()) && m_r.blocks[size_t(next)] - i <= kContext;
            if (i > until && !soon) {
                if (m_shown.empty() || m_shown.back() != -1) m_shown.push_back(-1);
                continue;
            }
        }
        m_shown.push_back(i);
    }
    updateBars();
    viewport()->update();
}

void NcDiffView::updateBars() {
    const int page = std::max(1, viewport()->height() / rowHeight());
    verticalScrollBar()->setPageStep(page);
    verticalScrollBar()->setRange(0, std::max(0, int(m_shown.size()) - page));
}

void NcDiffView::resizeEvent(QResizeEvent *) { updateBars(); }

void NcDiffView::changeEvent(QEvent *e) {
    QAbstractScrollArea::changeEvent(e);
    if (e->type() == QEvent::FontChange || e->type() == QEvent::PaletteChange) viewport()->update();
}

void NcDiffView::gotoBlock(int i) {
    if (i < 0 || i >= int(m_r.blocks.size())) return;
    m_block = i;
    const auto it = std::find(m_shown.begin(), m_shown.end(), m_r.blocks[size_t(i)]);
    verticalScrollBar()->setValue(int(it - m_shown.begin()) - verticalScrollBar()->pageStep() / 3);
    viewport()->update();
    emit blockChanged();
}

void NcDiffView::jumpTo(double y) {
    const double u = y / std::max(1, viewport()->height());
    verticalScrollBar()->setValue(int(u * double(m_shown.size())) - verticalScrollBar()->pageStep() / 2);
}

void NcDiffView::mousePressEvent(QMouseEvent *e) {
    if (e->position().x() >= viewport()->width() - kStrip) return jumpTo(e->position().y());
    const size_t k = size_t(verticalScrollBar()->value() + int(e->position().y()) / rowHeight());
    if (k >= m_shown.size() || m_shown[k] < 0 || m_r.rows[size_t(m_shown[k])].kind == ncdiff::Row::Same) return;
    m_block = int(std::upper_bound(m_r.blocks.begin(), m_r.blocks.end(), m_shown[k]) - m_r.blocks.begin()) - 1;
    viewport()->update();
    emit blockChanged();
}

void NcDiffView::mouseMoveEvent(QMouseEvent *e) {
    if ((e->buttons() & Qt::LeftButton) && e->position().x() >= viewport()->width() - kStrip) jumpTo(e->position().y());
}

void NcDiffView::paintEvent(QPaintEvent *) {
    using R = ncdiff::Row;
    QPainter p(viewport());
    const bool dark = currentTheme().dark;
    const QPalette &pal = palette();
    p.fillRect(viewport()->rect(), pal.color(QPalette::Base));
    const QFontMetrics fm(font());
    const int h = rowHeight(), w = viewport()->width() - kStrip, half = w / 2, H = viewport()->height();
    const int num = fm.horizontalAdvance(QString::number(std::max<qsizetype>(1000, std::max(m_a.size(), m_b.size())))) + 14;
    const int cur0 = m_block >= 0 ? m_r.blocks[size_t(m_block)] : -1;
    const QColor grey = pal.color(QPalette::Disabled, QPalette::Text), ink = pal.color(QPalette::Text);
    int y = 0;
    for (size_t k = size_t(verticalScrollBar()->value()); k < m_shown.size() && y < H; ++k, y += h) {
        const int i = m_shown[k];
        if (i < 0) {
            p.fillRect(0, y, w, h, pal.color(QPalette::AlternateBase));
            p.setPen(grey);
            p.drawText(QRect(0, y, w, h), Qt::AlignCenter, QStringLiteral("· · ·"));
            continue;
        }
        const R &r = m_r.rows[size_t(i)];
        const Tint t = tint(r.kind, dark);
        std::vector<ncdiff::Word> wa, wb;
        if (r.kind == R::Changed) ncdiff::wordDiff(m_a[r.a], m_b[r.b], wa, wb);
        for (int side = 0; side < 2; ++side) {
            const int line = side ? r.b : r.a, x = side ? half : 0, sw = side ? w - half : half;
            if (r.kind != R::Same) p.fillRect(x, y, sw, h, line >= 0 ? QBrush(t.line) : QBrush(pal.color(QPalette::AlternateBase)));
            if (line < 0) continue;
            p.setClipRect(x, y, sw - 2, h);
            const QString s = QString(side ? m_b[line] : m_a[line]).replace(QLatin1Char('\t'), QLatin1Char(' '));
            for (const ncdiff::Word &q : side ? wb : wa)
                p.fillRect(QRect(x + num + fm.horizontalAdvance(s.left(q.at)) - 1, y + 1, fm.horizontalAdvance(s.mid(q.at, q.size)) + 2, h - 2), t.word);
            p.setPen(grey);
            p.drawText(QRect(x, y, num - 8, h), Qt::AlignRight | Qt::AlignVCenter, QString::number(line + 1));
            p.setPen(ink);
            p.drawText(QRect(x + num, y, sw - num, h), Qt::AlignLeft | Qt::AlignVCenter, s);
            p.setClipping(false);
        }
        // Seçili öbek: solda kalın çizgi
        if (cur0 >= 0 && i >= cur0 && r.kind != R::Same && (m_block + 1 >= int(m_r.blocks.size()) || i < m_r.blocks[size_t(m_block) + 1])) p.fillRect(0, y, 4, h, currentTheme().ribbon.accent);
    }
    p.setPen(pal.color(QPalette::Mid));
    p.drawLine(half, 0, half, H);
    // Harita
    p.fillRect(w, 0, kStrip, H, pal.color(QPalette::AlternateBase));
    const double n = std::max<double>(1, double(m_shown.size()));
    int last = -10;
    for (size_t k = 0; k < m_shown.size(); ++k) {
        if (m_shown[k] < 0) continue;
        const R::Kind kind = m_r.rows[size_t(m_shown[k])].kind;
        const int yy = int(double(k) / n * H);
        if (kind == R::Same || yy < last + 2) continue;
        last = yy;
        p.fillRect(w + 3, yy, kStrip - 5, 3, tint(kind, dark).word);
    }
    p.setPen(QPen(grey, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(w + 0.5, double(verticalScrollBar()->value()) / n * H + 0.5, kStrip - 1.5, std::min(H - 1.0, double(verticalScrollBar()->pageStep()) / n * H)));
}

// ============================================================================================
NcCompareDialog::NcCompareDialog(const QString &code, const QString &name, QWidget *parent) : QDialog(parent), m_code(code), m_codeName(name) {
    setWindowTitle(QStringLiteral("NC Karşılaştır"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    resize(1180, 780);
    setAcceptDrops(false);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(12, 12, 12, 12);
    v->setSpacing(8);
    auto *heads = new QHBoxLayout;
    heads->setSpacing(12);
    for (int side = 0; side < 2; ++side) {
        auto *h = new QHBoxLayout;
        auto *t = new QLabel(side ? QStringLiteral("Yeni") : QStringLiteral("Eski"));
        t->setStyleSheet(QStringLiteral("font-family: '%1'; font-size: 20px; font-weight: bold;").arg(art::condensed()));
        h->addWidget(t);
        m_name[side] = new QLabel(QStringLiteral("dosya seçilmedi"));
        m_name[side]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        h->addWidget(m_name[side], 1);
        if (side && !m_code.isEmpty()) {
            auto *mine = new QPushButton(art::line(QStringLiteral("file-code")), QStringLiteral("Projedeki kod"));
            mine->setAutoDefault(false);
            connect(mine, &QPushButton::clicked, this, [this] { setText(1, m_code, m_codeName); });
            h->addWidget(mine);
        }
        auto *open = new QPushButton(art::line(QStringLiteral("folder-open")), QStringLiteral("Dosya aç"));
        open->setAutoDefault(false);
        connect(open, &QPushButton::clicked, this, [this, side] { pick(side); });
        h->addWidget(open);
        heads->addLayout(h, 1);
    }
    v->addLayout(heads);
    m_view = new NcDiffView;
    v->addWidget(m_view, 1);
    auto *foot = new QHBoxLayout;
    m_prev = new QPushButton(QStringLiteral("‹  Önceki fark"));
    m_next = new QPushButton(QStringLiteral("Sonraki fark  ›"));
    m_prev->setAutoDefault(false);
    m_next->setAutoDefault(false);
    m_prev->setToolTip(QStringLiteral("Shift+F3"));
    m_next->setToolTip(QStringLiteral("F3"));
    m_only = new QCheckBox(QStringLiteral("Yalnız değişen yerler"));
    m_strict = new QCheckBox(QStringLiteral("N numarası ve açıklamalar da sayılsın"));
    m_state = new QLabel;
    m_state->setWordWrap(true);
    foot->addWidget(m_prev);
    foot->addWidget(m_next);
    foot->addWidget(m_state, 1);
    foot->addWidget(m_strict);
    foot->addWidget(m_only);
    v->addLayout(foot);
    const auto step = [this](int d) {
        const int n = int(m_view->result().blocks.size());
        if (n) m_view->gotoBlock(m_view->block() < 0 ? (d > 0 ? 0 : n - 1) : (m_view->block() + d + n) % n);
    };
    connect(m_prev, &QPushButton::clicked, this, [step] { step(-1); });
    connect(m_next, &QPushButton::clicked, this, [step] { step(1); });
    connect(new QShortcut(QKeySequence(Qt::Key_F3), this), &QShortcut::activated, this, [step] { step(1); });
    connect(new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3), this), &QShortcut::activated, this, [step] { step(-1); });
    connect(m_only, &QCheckBox::toggled, m_view, &NcDiffView::setOnlyChanges);
    connect(m_strict, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(m_view, &NcDiffView::blockChanged, this, [this] { updateState(); });
    if (!m_code.isEmpty()) setText(1, m_code, m_codeName);
    else updateState();
}

void NcCompareDialog::pick(int side) {
    QSettings s;
    const QString f = QFileDialog::getOpenFileName(this, side ? QStringLiteral("Yeni program") : QStringLiteral("Eski program"), s.value(QStringLiteral("nc/compareDir")).toString(),
                                                   QStringLiteral("NC (*.nc *.tap *.txt *.ncd *.iso *.eia *.cnc);;Tümü (*)"));
    if (f.isEmpty()) return;
    s.setValue(QStringLiteral("nc/compareDir"), QFileInfo(f).absolutePath());
    if (!openFile(side, f)) QMessageBox::warning(this, QStringLiteral("NC Karşılaştır"), QStringLiteral("Dosya okunamadı:\n%1").arg(f));
}

bool NcCompareDialog::openFile(int side, const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 200 * 1024 * 1024) return false;
    setText(side, QString::fromLatin1(f.readAll()), QFileInfo(path).fileName());
    m_name[side]->setToolTip(path);
    return true;
}

void NcCompareDialog::setText(int side, const QString &text, const QString &name) {
    QString t = text;
    t.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    while (t.endsWith(QLatin1Char('\n'))) t.chop(1);
    m_text[side] = t.split(QLatin1Char('\n'));
    m_set[side] = true;
    m_name[side]->setText(name);
    m_name[side]->setToolTip(QString());
    refresh();
}

void NcCompareDialog::refresh() {
    // Yalnız bir taraf doluysa kod düz gösterilir
    const int only = m_set[0] && !m_set[1] ? 0 : 1;
    const bool both = m_set[0] && m_set[1];
    setCursor(Qt::WaitCursor);
    m_view->setTexts(both ? m_text[0] : m_text[only], both ? m_text[1] : m_text[only], {!m_strict->isChecked(), !m_strict->isChecked()});
    unsetCursor();
    if (both && !m_view->result().same()) m_view->gotoBlock(0);
    updateState();
}

void NcCompareDialog::updateState() {
    const bool both = m_set[0] && m_set[1];
    const ncdiff::Result &r = m_view->result();
    m_prev->setEnabled(both && !r.same());
    m_next->setEnabled(both && !r.same());
    m_only->setEnabled(both);
    if (!both) return m_state->setText(m_set[0] ? QStringLiteral("Karşılaştırmak için yeni programı açın.") : QStringLiteral("Karşılaştırmak için eski programı açın."));
    if (r.same()) return m_state->setText(QStringLiteral("İki program aynı."));
    QStringList l;
    if (r.changed) l << QStringLiteral("%1 satır değişti").arg(r.changed);
    if (r.added) l << QStringLiteral("%1 eklendi").arg(r.added);
    if (r.removed) l << QStringLiteral("%1 silindi").arg(r.removed);
    m_state->setText(QStringLiteral("Fark %1 / %2.  %3").arg(m_view->block() + 1).arg(r.blocks.size()).arg(l.join(QStringLiteral(", "))));
}
