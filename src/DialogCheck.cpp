#include "DialogCheck.h"
#include "DialogUndo.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QTimer>

namespace dialogcheck {

QStringList clipped(QWidget *w) {
    QStringList out;
    const auto add = [&](QWidget *c, const QString &name, int need, int have) {
        out << QStringLiteral("%1: %2 \"%3\" (%4 / %5)").arg(w->windowTitle(), QString::fromLatin1(c->metaObject()->className()), name.left(50)).arg(need).arg(have);
    };
    for (QWidget *c : w->findChildren<QWidget *>()) {
        if (!c->isVisible() || c->window() != w || c->width() <= 0) continue;
        if (auto *b = qobject_cast<QAbstractButton *>(c); b && (qobject_cast<QCheckBox *>(c) || qobject_cast<QRadioButton *>(c))) {
            const int mark = c->property("fcSwitch").toBool() ? 38 : 15;
            const int need = mark + (b->text().isEmpty() ? 0 : 8 + b->fontMetrics().size(Qt::TextShowMnemonic, b->text()).width());
            if (c->width() < need) add(c, b->text(), need, c->width());
            if (c->property("fcSwitch").toBool() && c->height() < 22) add(c, b->text() + QStringLiteral(" yükseklik"), 22, c->height());
        } else if (auto *p = qobject_cast<QPushButton *>(c)) {
            const int need = p->fontMetrics().size(Qt::TextShowMnemonic, p->text()).width() + (p->icon().isNull() ? 0 : p->iconSize().width() + 4) + 4;
            if (!p->text().isEmpty() && c->width() < need) add(c, p->text(), need, c->width());
        } else if (auto *l = qobject_cast<QLabel *>(c)) {
            if (l->text().isEmpty()) continue;
            if (!l->wordWrap() && l->sizeHint().width() > c->width() + 1) add(c, l->text(), l->sizeHint().width(), c->width());
            else if (l->wordWrap() && l->heightForWidth(c->width()) > c->height() + 2) add(c, l->text() + QStringLiteral(" yükseklik"), l->heightForWidth(c->width()), c->height());
        } else if (auto *k = qobject_cast<QComboBox *>(c)) {
            const int need = k->fontMetrics().horizontalAdvance(k->currentText()) + 28;
            if (!k->isEditable() && c->width() < need) add(c, k->currentText(), need, c->width());
        } else if (auto *s = qobject_cast<QAbstractSpinBox *>(c)) {
            const int need = s->fontMetrics().horizontalAdvance(s->text()) + (s->buttonSymbols() == QAbstractSpinBox::NoButtons ? 12 : 34);
            if (c->width() < need) add(c, s->text(), need, c->width());
        }
    }
    // Enter'a basınca Vazgeç çalışmasın
    for (QPushButton *p : w->findChildren<QPushButton *>())
        if (p->isVisible() && p->isDefault() && p->text() == QStringLiteral("Vazgeç")) out << w->windowTitle() + QStringLiteral(": varsayılan düğme Vazgeç");
    if (auto *d = qobject_cast<QDialog *>(w)) out += dialogundo::check(d);
    return out;
}

void shoot(QWidget *w, const QString &name) {
    const QString dir = qEnvironmentVariable("FURCAM_DLGSHOT");
    if (!dir.isEmpty()) w->grab().save(QStringLiteral("%1/%2.png").arg(dir, name));
}

QStringList openSubDialogs(QWidget *w, const QString &shotDir) {
    QStringList out;
    for (QPushButton *b : w->findChildren<QPushButton *>()) {
        if (!b->isVisible() || !b->isEnabled() || !b->text().startsWith(QStringLiteral("Düzenle"))) continue;
        QTimer t;
        QObject::connect(&t, &QTimer::timeout, &t, [&] {
            auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d || d == w) return;
            t.stop();
            for (int k = 0; k < 3; ++k) QCoreApplication::processEvents();
            out += clipped(d);
            if (!shotDir.isEmpty()) {
                static const QRegularExpression bad(QStringLiteral("[^\\w]+"), QRegularExpression::UseUnicodePropertiesOption);
                d->grab().save(QStringLiteral("%1/alt-%2-%3.png").arg(shotDir, w->windowTitle().replace(bad, QStringLiteral("_")), d->windowTitle().replace(bad, QStringLiteral("_"))));
            }
            d->reject();
        });
        t.start(20);
        b->click();
    }
    return out;
}

}  // namespace dialogcheck
