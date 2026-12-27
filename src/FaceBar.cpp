#include "FaceBar.h"
#include "Art.h"
#include "SurfaceSelect.h"
#include "Theme.h"

#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
QIcon dot(const QVector3D &c) {
    QPixmap p(28, 28);
    p.fill(Qt::transparent);
    QPainter g(&p);
    g.setRenderHint(QPainter::Antialiasing);
    g.setPen(Qt::NoPen);
    g.setBrush(QColor::fromRgbF(c.x(), c.y(), c.z()));
    g.drawEllipse(4, 4, 20, 20);
    return QIcon(p);
}
}  // namespace

FaceBar::FaceBar(QWidget *view) : QFrame(view) {
    setObjectName(QStringLiteral("faceBar"));
    makeFlat(this, QStringLiteral("#faceBar { background: palette(button); border: 1px solid palette(mid); border-radius: 3px; }"
                                 "#faceBar QToolButton { padding: 5px 10px; border: 1px solid palette(mid); border-radius: 3px; }"
                                 "#faceBar QToolButton:checked { background: palette(base); border: 2px solid palette(highlight); font-weight: bold; }"));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(14, 8, 12, 10);
    v->setSpacing(8);
    m_title = new QLabel;
    v->addWidget(m_title);
    auto *h = new QHBoxLayout;
    h->setSpacing(8);
    v->addLayout(h);
    auto *group = new QButtonGroup(this);
    auto mode = [&](const QVector3D &color, const QString &tip) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setIcon(dot(color));
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        group->addButton(b);
        h->addWidget(b);
        return b;
    };
    m_work = mode(facesel::kWorkColor, QStringLiteral("Tıklanan yüzeyler işlenir"));
    m_guard = mode(facesel::kGuardColor, QStringLiteral("Tıklanan yüzeylere takım yaklaşmaz (Ctrl ile tıklamak da korur)"));
    m_work->setChecked(true);
    m_clearLabel = new QLabel(QStringLiteral("Koruma payı"));
    h->addWidget(m_clearLabel);
    m_clear = new QDoubleSpinBox;
    m_clear->setRange(0, 50);
    m_clear->setDecimals(2);
    m_clear->setSingleStep(0.1);
    m_clear->setSuffix(QStringLiteral(" mm"));
    m_clear->setToolTip(QStringLiteral("Takım korunan yüzeylerden en az bu kadar uzak durur"));
    h->addWidget(m_clear);
    h->addSpacing(10);
    auto push = [&](const QString &text, const QString &tip) {
        auto *b = new QPushButton(text);
        b->setAutoDefault(false);
        b->setFocusPolicy(Qt::NoFocus);
        b->setToolTip(tip);
        h->addWidget(b);
        return b;
    };
    m_tangent = push(QStringLiteral("Teğetleri ekle"), QStringLiteral("Seçili yüzeylere keskin köşe olmadan birleşen yüzeyler (radyuslar) de seçilir"));
    m_erase = push(QStringLiteral("Temizle"), QStringLiteral("Bütün yüzey seçimini kaldır"));
    h->addSpacing(10);
    m_add = push(QStringLiteral("Bitirme ekle"), QString());
    m_add->setObjectName(QStringLiteral("ok"));
    m_cancel = push(QStringLiteral("Vazgeç"), QString());
    connect(m_tangent, &QPushButton::clicked, this, &FaceBar::tangentsAsked);
    connect(m_erase, &QPushButton::clicked, this, &FaceBar::clearAsked);
    connect(m_add, &QPushButton::clicked, this, &FaceBar::accepted);
    connect(m_cancel, &QPushButton::clicked, this, &FaceBar::cancelled);
    view->installEventFilter(this);
    hide();
}

void FaceBar::open(double guardClear, bool editing) {
    m_editing = editing;
    m_clear->setValue(guardClear);
    m_work->setChecked(true);
    m_title->setText(QStringLiteral("<b>%1</b>&nbsp;&nbsp;Modelde yüzeylere tıklayın, bir daha tıklamak seçimi kaldırır.").arg(editing ? QStringLiteral("İşlemin yüzeyleri") : QStringLiteral("Yüzey seç")));
    m_add->setText(editing ? QStringLiteral("Uygula") : QStringLiteral("Bitirme ekle"));
    setCounts(0, 0);
    show();
    raise();
}

void FaceBar::setCounts(int work, int guard) {
    m_work->setText(QStringLiteral("İşlenecek: %1").arg(work));
    m_guard->setText(QStringLiteral("Korunacak: %1").arg(guard));
    m_clearLabel->setEnabled(guard > 0);
    m_clear->setEnabled(guard > 0);
    m_tangent->setEnabled(work + guard > 0);
    m_erase->setEnabled(work + guard > 0);
    m_add->setEnabled(m_editing || work + guard > 0);
    m_add->setToolTip(m_editing && work + guard == 0 ? QStringLiteral("Seçim boş: işlem bütün modele uygulanır") : QString());
    place();
}

bool FaceBar::guardMode() const { return m_guard->isChecked(); }
void FaceBar::setGuardMode(bool on) { (on ? m_guard : m_work)->setChecked(true); }
double FaceBar::guardClear() const { return m_clear->value(); }

void FaceBar::place() {
    const QSize s = parentWidget()->size();
    adjustSize();
    move(std::max(6, (s.width() - width()) / 2), s.height() - height() - 14);
}

bool FaceBar::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::Resize && isVisible()) place();
    return QFrame::eventFilter(o, e);
}
