#pragma once
// EdgeCAM pencerelerinin "Düzenle..." alt pencereleri için ortak yardımcılar.
#include "Operations.h"

#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QString>

class QWidget;

namespace ecsub {

QDoubleSpinBox *spin(double v, double lo, double hi, int dec, const QString &suffix = {});

// Küçük ayar penceresi: açıklama + form + TAMAM / İptal
struct SubDialog {
    QDialog d;
    QFormLayout *form = nullptr;
    SubDialog(QWidget *parent, const QString &title, const QString &info);
    bool run() { return d.exec() == QDialog::Accepted; }
};

// Fikstür kontrolü düzenleyicisi (kutu listesi + pay). TAMAM ile p.fixtureCheck / fixtures / fixtureClear yazılır.
bool editFixtures(QWidget *parent, const Bounds &stock, OpParams &p);

}  // namespace ecsub
