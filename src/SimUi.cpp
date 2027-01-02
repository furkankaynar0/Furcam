#include "SimUi.h"
#include "Art.h"
#include "Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kPad = 8;  // imlecin kenarda kesilmemesi için
QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(float(a.redF() * (1 - t) + b.redF() * t), float(a.greenF() * (1 - t) + b.greenF() * t), float(a.blueF() * (1 - t) + b.blueF() * t));
}
}  // namespace

QString simClock(double seconds) {
    const int s = std::max(0, int(std::lround(seconds)));
    const QChar z('0');
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, z).arg(s % 60, 2, 10, z)
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, z);
}

// ---- Zaman çubuğu ----
TimeBar::TimeBar(QWidget *parent) : QSlider(Qt::Horizontal, parent) {
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
}

void TimeBar::setParts(std::vector<Part> parts) {
    m_parts = std::move(parts);
    update();
}

void TimeBar::setBands(std::vector<Band> bands, std::vector<int> stops) {
    m_bands = std::move(bands);
    m_stops = std::move(stops);
    update();
}

double TimeBar::totalSeconds() const {
    double t = 0;
    for (const Part &p : m_parts) t += p.seconds;
    return t;
}

double TimeBar::secondsAt(double value) const {
    double t = 0;
    for (const Part &p : m_parts) {
        if (value >= p.to) t += p.seconds;
        else if (value > p.from) t += p.seconds * (value - p.from) / std::max(1, p.to - p.from);
    }
    return t;
}

double TimeBar::xOf(double v) const {
    const double span = std::max(1, maximum() - minimum());
    return kPad + (width() - 2 * kPad) * (v - minimum()) / span;
}

int TimeBar::valueAt(double x) const {
    const double f = std::clamp((x - kPad) / std::max(1.0, width() - 2 * kPad), 0.0, 1.0);
    return minimum() + int(std::lround(f * (maximum() - minimum())));
}

void TimeBar::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const RibbonColors &c = currentTheme().ribbon;
    const double v = sliderPosition(), top = 9, h = height() - 14;
    const QColor done = mix(c.bar, c.ok, 0.22), running = mix(c.bar, c.accentBright, 0.55);
    QFont f = font();
    f.setFamily(art::condensed());
    f.setWeight(QFont::DemiBold);
    p.setFont(f);
    const QFontMetrics fm(f);
    const auto part = [&](double a, double b, const QString &number, const QString &name) {
        const double x0 = xOf(a), x1 = xOf(b);
        const QRectF r(x0 + 1, top, std::max(1.5, x1 - x0 - 2), h);
        const bool now = isEnabled() && v >= a && (v < b || (b >= maximum() && v >= b && !m_parts.empty() && a < b));
        const double rad = std::min(4.0, r.width() / 2);
        p.setPen(Qt::NoPen);
        p.setBrush(!isEnabled() ? c.bg : now ? c.accentSoft : v >= b ? done : c.bg);
        p.drawRoundedRect(r, rad, rad);
        if (now) {
            p.save();
            p.setClipRect(QRectF(r.left(), r.top(), std::max(0.0, xOf(v) - r.left()), r.height()));
            p.setBrush(running);
            p.drawRoundedRect(r, rad, rad);
            p.restore();
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(now ? c.accentBright : c.border, 1));
        if (r.width() > 4) p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), rad, rad);
        // Ad sığarsa ad, sığmazsa numara
        const QString full = name.isEmpty() ? number : number.isEmpty() ? name : QStringLiteral("%1. %2").arg(number, name);
        const QString t = fm.horizontalAdvance(full) + 14 <= r.width() ? full : fm.horizontalAdvance(number) + 4 <= r.width() ? number : QString();
        if (!t.isEmpty()) {
            p.setPen(isEnabled() ? c.text : c.disabled);
            p.drawText(r, Qt::AlignCenter, t);
        }
    };
    if (m_parts.empty()) part(minimum(), std::max(minimum() + 1, maximum()), QString(), QString());
    for (const Part &q : m_parts) part(q.from, q.to, q.number, q.name);
    if (!isEnabled() || m_parts.empty()) return;
    p.setPen(Qt::NoPen);
    for (const Band &b : m_bands) {
        p.setBrush(b.color);
        p.drawRoundedRect(QRectF(xOf(b.from) + 1, top + h - 4, std::max(1.5, xOf(b.to) - xOf(b.from) - 2), 4), 1.5, 1.5);
    }
    p.setBrush(currentTheme().dark ? QColor(0xFF8A80) : QColor(0xB3261E));
    for (int at : m_stops) {
        const double sx = xOf(at);
        p.drawPolygon(QPolygonF({QPointF(sx - 9, top), QPointF(sx - 1, top), QPointF(sx - 1, top + 8)}));
    }
    const double x = xOf(v);
    p.setPen(QPen(c.text, 2));
    p.drawLine(QPointF(x, 6), QPointF(x, height() - 1));
    p.setPen(Qt::NoPen);
    p.setBrush(c.text);
    p.drawEllipse(QPointF(x, 6), 5.5, 5.5);
}

void TimeBar::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) return;
    setSliderDown(true);
    setSliderPosition(valueAt(e->position().x()));
}
void TimeBar::mouseMoveEvent(QMouseEvent *e) {
    if (isSliderDown()) setSliderPosition(valueAt(e->position().x()));
}
void TimeBar::mouseReleaseEvent(QMouseEvent *) {
    if (isSliderDown()) setSliderDown(false);
}

bool TimeBar::event(QEvent *e) {
    if (e->type() == QEvent::ToolTip) {
        auto *h = static_cast<QHelpEvent *>(e);
        const int v = valueAt(h->pos().x());
        for (const Part &p : m_parts)
            if (v >= p.from && v <= p.to) {
                QToolTip::showText(h->globalPos(), QStringLiteral("%1. %2, süre %3").arg(p.number, p.name, simClock(p.seconds)), this);
                return true;
            }
    }
    return QSlider::event(e);
}

// ---- Köşe kartı ----
CornerFrame::CornerFrame(QWidget *view, Qt::Corner corner, int margin) : QFrame(view), m_corner(corner), m_margin(margin) {
    setObjectName(QStringLiteral("cornerFrame"));
    setStyleSheet(QStringLiteral("#cornerFrame { background: palette(button); border: 1px solid palette(mid); border-radius: 11px; }"));
    view->installEventFilter(this);
    hide();
}

void CornerFrame::place() {
    adjustSize();
    const QSize s = parentWidget()->size();
    const bool right = m_corner == Qt::TopRightCorner || m_corner == Qt::BottomRightCorner;
    const bool bottom = m_corner == Qt::BottomLeftCorner || m_corner == Qt::BottomRightCorner;
    move(right ? s.width() - width() - m_margin : m_margin, bottom ? s.height() - height() - m_margin - m_drop : m_margin + m_drop);
}

bool CornerFrame::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::Resize && isVisible()) place();
    return QFrame::eventFilter(o, e);
}

void CornerFrame::showEvent(QShowEvent *e) {
    QFrame::showEvent(e);
    place();
    raise();
}

// ---- Bilgi kartı ----
SimCard::SimCard(QWidget *view, Qt::Corner corner) : CornerFrame(view, corner) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(14, 10, 16, 12);
    v->setSpacing(6);
    auto *h = new QHBoxLayout;
    h->setSpacing(8);
    m_icon = new QLabel;
    m_title = new QLabel;
    h->addWidget(m_icon);
    h->addWidget(m_title, 1);
    v->addLayout(h);
    m_rows = new QLabel;
    m_rows->setTextFormat(Qt::RichText);
    v->addWidget(m_rows);
}

void SimCard::setInfo(State state, const QString &title, const QList<QPair<QString, QString>> &rows) {
    const RibbonColors &c = currentTheme().ribbon;
    const QColor bad = currentTheme().dark ? QColor(0xFF8A80) : QColor(0xC62828);
    const QColor col = state == Good ? c.ok : state == Bad ? bad : c.text;
    m_icon->setPixmap(art::line(state == Good ? QStringLiteral("shield-check") : state == Bad ? QStringLiteral("triangle-alert") : QStringLiteral("route"), col)
                          .pixmap(QSize(20, 20), devicePixelRatioF()));
    m_title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 17px; color: %2;").arg(art::condensed(), col.name()));
    m_title->setText(title);
    QString html = QStringLiteral("<table cellspacing=0 cellpadding=0>");
    for (const auto &r : rows)
        html += QStringLiteral("<tr><td style='color:%1; padding-right:16px; padding-bottom:3px'>%2</td><td style='padding-bottom:3px'><b>%3</b></td></tr>")
                    .arg(c.dim.name(), r.first.toHtmlEscaped(), r.second.toHtmlEscaped());
    m_rows->setText(html + QStringLiteral("</table>"));
    // Konum değiştikçe kart titremesin: yalnız büyürse genişler, işlem kapanınca sıfırlanır
    if (!isVisible()) m_width = 0;
    setMinimumWidth(0);
    m_width = std::max(m_width, sizeHint().width());
    setMinimumWidth(m_width);
    m_state = state;
    show();
    place();
}

// ---- Görünüm seçimi ----
ModeBar::ModeBar(QWidget *view) : CornerFrame(view, Qt::TopLeftCorner) {
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(0);
    v->setSizeConstraint(QLayout::SetFixedSize);
    for (QHBoxLayout **r : {&m_row, &m_row2}) {
        *r = new QHBoxLayout;
        (*r)->setSpacing(2);
        v->addLayout(*r);
    }
    setStyleSheet(styleSheet() + QStringLiteral("QToolButton[mode=\"true\"] { border: 1px solid transparent; border-radius: 7px; padding: 4px 12px; font-family: '%1'; font-weight: 600; font-size: 15px;"
                                                " color: palette(dark); background: transparent; }"
                                                "QToolButton[mode=\"true\"]:hover { background: palette(alternate-base); }"
                                                "QToolButton[mode=\"true\"]:checked { background: palette(highlight); color: palette(highlighted-text); border-color: palette(mid); }")
                                     .arg(art::condensed()));
}

QToolButton *ModeBar::add(const QString &text, const QString &tip, bool checkable) {
    auto *b = new QToolButton;
    b->setText(text);
    b->setToolTip(tip);
    b->setCheckable(checkable);
    b->setProperty("mode", true);
    b->setFocusPolicy(Qt::NoFocus);
    m_row->addWidget(b);
    return b;
}

void ModeBar::addPanel(QWidget *w) {
    m_panels << w;
    (m_split ? m_row2 : m_row)->addWidget(w);
}

void ModeBar::place() {
    int w = 24;
    for (QHBoxLayout *r : {m_row, m_row2})
        for (int i = 0; i < r->count(); ++i)
            if (const QWidget *p = r->itemAt(i)->widget(); p && !p->isHidden()) w += p->sizeHint().width() + m_row->spacing();
    if (const bool split = parentWidget() && w > parentWidget()->width(); split != m_split) {
        m_split = split;
        for (QHBoxLayout *r : {m_row, m_row2})
            while (r->count() && (!r->itemAt(r->count() - 1)->widget() || m_panels.contains(r->itemAt(r->count() - 1)->widget()))) delete r->takeAt(r->count() - 1);
        for (QWidget *p : m_panels) (split ? m_row2 : m_row)->addWidget(p);
        if (split) m_row2->addStretch(1);
        layout()->activate();
    }
    CornerFrame::place();
}

// ---- Düğmeler ----
QToolButton *simButton(const QString &icon, const QString &tip) {
    auto *b = new QToolButton;
    b->setIcon(art::line(icon));
    b->setIconSize(QSize(20, 20));
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setFocusPolicy(Qt::NoFocus);
    return b;
}

QToolButton *simPlayButton() {
    QToolButton *b = simButton(QStringLiteral("play"), QString());
    b->setObjectName(QStringLiteral("simPlay"));
    b->setFixedSize(54, 38);
    setPlayIcon(b, false);
    return b;
}

void setPlayIcon(QToolButton *b, bool playing) {
    b->setIcon(art::line(playing ? QStringLiteral("pause") : QStringLiteral("play"), currentTheme().ribbon.accentOn));
}
