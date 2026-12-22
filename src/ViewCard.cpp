#include "ViewCard.h"
#include "Art.h"
#include "Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPushButton>

ViewCard::ViewCard(QWidget *view) : QFrame(view) {
    setObjectName(QStringLiteral("viewCard"));
    setStyleSheet(QStringLiteral("#viewCard { background: palette(button); border: 1px solid palette(mid); border-radius: 11px; }"));
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(14, 8, 10, 8);
    h->setSpacing(12);
    m_warn = new QLabel;
    h->addWidget(m_warn);
    m_title = new QLabel;
    m_title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 17px;").arg(art::condensed()));
    h->addWidget(m_title);
    m_values = new QLabel;
    m_values->setTextFormat(Qt::RichText);
    h->addWidget(m_values);
    m_primary = new QPushButton;
    m_primary->setObjectName(QStringLiteral("ok"));  // vurgu rengi
    m_primary->setFocusPolicy(Qt::NoFocus);
    m_secondary = new QPushButton;
    m_secondary->setAutoDefault(false);
    m_secondary->setFocusPolicy(Qt::NoFocus);
    h->addWidget(m_primary);
    h->addWidget(m_secondary);
    view->installEventFilter(this);
    hide();
}

void ViewCard::show(const QString &title, const QList<QPair<QString, QString>> &values, const QString &warning) {
    const RibbonColors &c = currentTheme().ribbon;
    m_title->setText(title);
    QString html;
    for (const auto &v : values)
        html += QStringLiteral("<span style='color:%1'>%2</span>&nbsp;<b>%3</b>&nbsp;&nbsp;&nbsp;").arg(c.dim.name(), v.first.toHtmlEscaped(), v.second.toHtmlEscaped());
    m_values->setText(html);
    m_warn->setVisible(!warning.isEmpty());
    m_warn->setPixmap(art::line(QStringLiteral("triangle-alert"), c.warn).pixmap(QSize(20, 20), devicePixelRatioF()));
    m_warn->setToolTip(warning);
    m_title->setToolTip(warning);
    place();
    QFrame::show();
    raise();
}

void ViewCard::place() {
    const QSize s = parentWidget()->size();
    // Dar ekranda değerler gizlenir, düğmeler görünür kalır
    m_values->setVisible(true);
    layout()->activate();
    if (sizeHint().width() + 28 > s.width()) m_values->setVisible(false);
    adjustSize();
    move(14, s.height() - height() - 14);
}

bool ViewCard::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::Resize && isVisible()) place();
    return QFrame::eventFilter(o, e);
}
