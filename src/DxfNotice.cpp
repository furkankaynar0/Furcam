#include "DxfNotice.h"

#include <QMessageBox>
#include <QPushButton>

namespace dxfnotice {

QString skippedText(const DxfReport &r) {
    QStringList l;
    for (auto it = r.skipped.begin(); it != r.skipped.end(); ++it) l << QStringLiteral("%1 %2").arg(it.value()).arg(it.key());
    return l.isEmpty() ? QString() : QStringLiteral("Bu dosyada okunamayan şekiller var: %1. Konturlar eksik ya da açık kalabilir, çizimi kontrol et.").arg(l.join(QStringLiteral(", ")));
}

void show(QWidget *parent, Drawing2D &d, const DxfReport &r) {
    if (!r.unitName.isEmpty()) {
        QPointF a, b;
        d.bounds(a, b);
        const QPointF s = b - a;
        auto size = [](QPointF q) { return QStringLiteral("%1 x %2 mm").arg(q.x(), 0, 'f', 2).arg(q.y(), 0, 'f', 2); };
        QMessageBox box(QMessageBox::Question, QStringLiteral("Çizim birimi"),
                        QStringLiteral("Dosyada birim %1 yazıyor. Çizimin gerçek ölçüsü hangisi?").arg(r.unitName), QMessageBox::NoButton, parent);
        box.setInformativeText(QStringLiteral("Mm'ye çevrilince %1, olduğu gibi %2. Bazı programlar mm çizimi de %3 diye kaydeder.").arg(size(s), size(s / r.unit), r.unitName));
        QPushButton *conv = box.addButton(QStringLiteral("Mm'ye çevir"), QMessageBox::AcceptRole);
        QPushButton *keep = box.addButton(QStringLiteral("Olduğu gibi bırak"), QMessageBox::RejectRole);
        box.setDefaultButton(conv);
        box.exec();
        if (box.clickedButton() == keep) d.scale(1 / r.unit);
    }
    const QString t = skippedText(r);
    if (!t.isEmpty()) QMessageBox::warning(parent, QStringLiteral("Eksik okunan çizim"), t);
}

}  // namespace dxfnotice
