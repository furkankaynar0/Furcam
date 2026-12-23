// Modelleme: kalıptan çıkma kontrolü penceresi
#include "ModelWorkspace.h"
#include "DraftCheck.h"
#include "Theme.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QSettings>
#include <QVBoxLayout>

namespace {
const char *const kNames[draft::KindCount] = {"Ters açı (çıkmaz)", "Eğimsiz (dik duvar)", "Az eğimli", "Üst yarıya çıkar", "Alt yarıya çıkar"};
}

void ModelWorkspace::buildCheck() {
    m_checkPanel = new QFrame(m_view);
    m_checkPanel->setObjectName(QStringLiteral("modelPanel"));
    m_checkPanel->setFixedWidth(316);
    auto *v = new QVBoxLayout(m_checkPanel);
    v->setContentsMargins(1, 1, 1, 12);
    v->setSpacing(8);
    auto *head = new QLabel(QStringLiteral("Çıkma kontrolü"));
    head->setObjectName(QStringLiteral("modelCheckHead"));
    head->setFixedHeight(42);
    v->addWidget(head);
    auto *g = new QGridLayout;
    g->setContentsMargins(15, 4, 15, 0);
    g->setHorizontalSpacing(8);
    g->setVerticalSpacing(8);
    g->setColumnStretch(1, 1);
    const auto field = [&](int r, const QString &t, QWidget *w) {
        w->setFixedSize(132, 30);
        g->addWidget(new QLabel(t), r, 0, 1, 2);
        g->addWidget(w, r, 2, Qt::AlignRight);
    };
    m_checkDir = new QComboBox;
    m_checkDir->addItems({QStringLiteral("Z (yukarı)"), QStringLiteral("X"), QStringLiteral("Y")});
    m_checkDir->setToolTip(QStringLiteral("Kalıbın açılma yönü"));
    m_checkMin = new QDoubleSpinBox;
    m_checkMin->setRange(0.1, 30);
    m_checkMin->setSingleStep(0.5);
    m_checkMin->setDecimals(1);
    m_checkMin->setSuffix(QStringLiteral("°"));
    m_checkMin->setValue(QSettings().value(QStringLiteral("model/checkMin"), 1.0).toDouble());
    m_checkMin->setToolTip(QStringLiteral("Bundan küçük eğimler sarı görünür"));
    field(0, QStringLiteral("Çekme yönü"), m_checkDir);
    field(1, QStringLiteral("En az eğim"), m_checkMin);
    for (int k = 0; k < draft::KindCount; ++k) {
        auto *c = new QLabel;
        c->setFixedSize(18, 18);
        const QVector3D q = draft::color(draft::Kind(k)) * 255;
        c->setStyleSheet(QStringLiteral("background: rgb(%1,%2,%3); border-radius: 4px;").arg(int(q.x())).arg(int(q.y())).arg(int(q.z())));
        m_checkArea[k] = new QLabel;
        m_checkArea[k]->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        g->addWidget(c, k + 2, 0);
        g->addWidget(new QLabel(QString::fromUtf8(kNames[k])), k + 2, 1);
        g->addWidget(m_checkArea[k], k + 2, 2);
    }
    v->addLayout(g);
    m_checkText = new QLabel;
    m_checkText->setObjectName(QStringLiteral("modelCheckText"));
    m_checkText->setWordWrap(true);
    m_checkText->setContentsMargins(15, 2, 15, 0);
    v->addWidget(m_checkText);
    m_checkPanel->hide();
    connect(m_checkDir, qOverload<int>(&QComboBox::activated), this, [this] { refreshView(); });
    connect(m_checkMin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double x) {
        QSettings().setValue(QStringLiteral("model/checkMin"), x);
        refreshView();
    });
    connect(m_check, &QAction::toggled, this, [this](bool on) {
        if (on && m_edit && !accept()) return m_check->setChecked(false);
        if (on && !m_model.hasSolid()) {
            m_check->setChecked(false);
            return emit message(QStringLiteral("Önce bir parça gerekiyor."));
        }
        refreshView();
        refreshCard();
    });
}

// Görünüm yenilenmeden önce: renkler hesaplanır. Bir adım düzenlenirken kontrol bekler
void ModelWorkspace::refreshCheck() {
    if (!m_checkPanel) return;
    const bool on = m_check->isChecked() && !m_edit && m_model.hasSolid();
    m_checkPanel->setVisible(on);
    m_checkFaces.clear();
    if (!on) return m_view->setCheck({});
    const int a = m_checkDir->currentIndex();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    draft::Result r = draft::analyse(m_model.mesh(), Vec3{a == 1 ? 1.0 : 0.0, a == 2 ? 1.0 : 0.0, a == 0 ? 1.0 : 0.0}, m_checkMin->value());
    QApplication::restoreOverrideCursor();
    int bad = 0;
    for (const auto &f : r.faces) {
        bad += f.undercut;
        m_checkFaces.push_back({f.lo, f.hi});
    }
    for (int k = 0; k < draft::KindCount; ++k) m_checkArea[k]->setText(r.area[k] < 0.05 ? QStringLiteral("yok") : QStringLiteral("%1 mm²").arg(r.area[k], 0, 'f', r.area[k] < 10 ? 1 : 0));
    const bool under = r.area[draft::Undercut] >= 0.05, zero = r.area[draft::Zero] >= 0.05, low = r.area[draft::Low] >= 0.05;
    m_checkText->setText(under  ? QStringLiteral("%1 yüzeyde kırmızı yer var. Buralar için maça ya da şekil değişikliği gerekir.").arg(bad)
                         : zero ? QStringLiteral("Ters açı yok. Turuncu duvarlara Eğim ile çıkma açısı ver.")
                         : low  ? QStringLiteral("Ters açı yok. Sarı duvarların eğimi %1°'den az.").arg(m_checkMin->value())
                                : QStringLiteral("Parça kalıptan çıkar: ters açı ve dik duvar yok."));
    m_view->setCheck(std::move(r.mesh));
    m_checkPanel->adjustSize();
    m_checkPanel->move(m_view->width() - m_checkPanel->width() - 16, 14);
    m_checkPanel->raise();
}

QString ModelWorkspace::draftText(int face) const {
    if (face < 0 || face >= int(m_checkFaces.size())) return {};
    const auto f = m_checkFaces[size_t(face)];
    const auto n = [](double v) { return QString::number(std::abs(v) < 5e-3 ? 0.0 : v, 'f', 2); };
    return f.second - f.first < 0.02 ? QStringLiteral("eğim %1°").arg(n((f.first + f.second) / 2)) : QStringLiteral("eğim %1° ile %2° arası").arg(n(f.first), n(f.second));
}
