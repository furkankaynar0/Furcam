#include "OpListDelegate.h"
#include "Art.h"
#include "Theme.h"

#include <QPainter>
#include <QTreeWidget>

#include <algorithm>
#include <cmath>

namespace oplist {
void setup(QTreeWidget *t) {
    t->setItemDelegate(new OpListDelegate(t));
    t->setHeaderHidden(true);
    t->setRootIsDecorated(false);
    t->setIndentation(0);
    t->setFrameShape(QFrame::NoFrame);
    t->setMouseTracking(true);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    t->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    t->setExpandsOnDoubleClick(false);
    t->setStyleSheet(QStringLiteral("QTreeWidget { background: transparent; border: none; } QTreeWidget::item, QTreeWidget::item:hover, QTreeWidget::item:selected { background: transparent; }"));
}

QString shortTime(double seconds) {
    const long s = std::lround(std::max(0.0, seconds));
    if (s >= 3600) return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}
}  // namespace oplist

QSize OpListDelegate::sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &ix) const {
    switch (ix.data(oplist::RoleKind).toInt()) {
    case oplist::Tool: return {120, 27};
    case oplist::Op: return {120, 27};
    case oplist::Hint: {
        const int w = opt.widget ? opt.widget->width() - 24 : 220;
        return {120, QFontMetrics(opt.font).boundingRect(0, 0, w, 400, Qt::TextWordWrap, ix.data().toString()).height() + 14};
    }
    default: return QStyledItemDelegate::sizeHint(opt, ix);
    }
}

void OpListDelegate::paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &ix) const {
    const int kind = ix.data(oplist::RoleKind).toInt();
    if (kind == oplist::Plain) {
        QStyledItemDelegate::paint(p, opt, ix);
        return;
    }
    const RibbonColors c = flatColors();
    const bool hover = opt.state & QStyle::State_MouseOver, on = opt.state & QStyle::State_Selected;
    const QString text = ix.data().toString(), tag = ix.data(oplist::RoleTag).toString();
    const QIcon icon = qvariant_cast<QIcon>(ix.data(Qt::DecorationRole));
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    QFont f(art::condensed());
    f.setBold(true);
    QRect r = opt.rect;
    if (kind == oplist::Hint) {
        p->setPen(c.dim);
        p->setFont(opt.font);
        p->drawText(r.adjusted(8, 6, -8, -6), Qt::TextWordWrap | Qt::AlignTop, text);
    } else if (kind == oplist::Tool) {
        const bool active = ix.data(oplist::RoleActive).toBool();
        r.adjust(0, 0, 0, -1);
        p->setPen(QPen(c.border, 1));
        p->drawLine(QPointF(opt.rect.left(), opt.rect.top() + 0.5), QPointF(opt.rect.right(), opt.rect.top() + 0.5));
        if (active || hover || on) {
            p->setPen(Qt::NoPen);
            p->setBrush(active ? c.accentSoft : c.bg);
            p->drawRect(r);
        }
        icon.paint(p, QRect(r.left() + 4, r.top() + 4, 18, r.height() - 6));
        f = opt.font;
        f.setBold(true);
        f.setPixelSize(13);
        p->setFont(f);
        p->setPen(c.text);
        const int tw = std::max(26, p->fontMetrics().horizontalAdvance(tag));
        p->drawText(QRect(r.left() + 31, r.top(), tw + 2, r.height()), Qt::AlignVCenter, tag);
        f.setPixelSize(13);
        p->setFont(f);
        p->setPen(c.text);
        const QRect tr(r.left() + 31 + tw + 8, r.top(), r.right() - r.left() - 41 - tw, r.height());
        p->drawText(tr, Qt::AlignVCenter, p->fontMetrics().elidedText(text, Qt::ElideRight, tr.width()));
    } else {
        const int state = ix.data(oplist::RoleState).toInt();
        p->setPen(Qt::NoPen);
        if (on || hover) {
            p->setBrush(on ? c.accentSoft : c.bg);
            p->drawRect(r);
        }
        icon.paint(p, QRect(r.left() + 30, r.top() + 4, 28, r.height() - 8));
        // Sağ: süre; hesaplanmadıysa ya da uyarı varsa rozet
        QFont small = opt.font;
        small.setPixelSize(13);
        int right = r.right() - 8;
        const QString time = state == oplist::Dirty ? QStringLiteral("hesapla") : state == oplist::Waiting ? QStringLiteral("sırada") : ix.data(oplist::RoleRight).toString();
        p->setFont(small);
        const int w = p->fontMetrics().horizontalAdvance(time);
        p->setPen(c.dim);
        p->drawText(QRect(right - w, r.top(), w + 2, r.height()), Qt::AlignVCenter, time);
        right -= w + 6;
        if (state == oplist::Warning) {
            art::line(QStringLiteral("triangle-alert"), c.warn).paint(p, QRect(right - 16, r.center().y() - 7, 16, 16));
            right -= 21;
        }
        f = opt.font;
        f.setPixelSize(13);
        f.setBold(on);
        p->setFont(f);
        p->setPen(state == oplist::Dirty || state == oplist::Waiting ? c.dim : c.text);
        const QRect tr(r.left() + 64, r.top(), right - r.left() - 64, r.height());
        p->drawText(tr, Qt::AlignVCenter, p->fontMetrics().elidedText(tag + QLatin1Char(' ') + text, Qt::ElideRight, tr.width()));
    }
    p->restore();
}
