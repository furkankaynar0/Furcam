#pragma once
// Sınama: pencerelerde kesik görünen düğme, yazı ve kutuları bulur; "Düzenle" pencerelerini tek tek açar.
#include <QStringList>

class QWidget;

namespace dialogcheck {
// Görünen parçalardan sığmayanlar: "pencere başlığı: parça (gereken / olan)". Pencerede Ctrl+Z / Ctrl+Y ile geri
// alınamayan alanlar da listeye girer (dialogundo::check)
QStringList clipped(QWidget *window);
// Penceredeki görünür ve açık "Düzenle" düğmelerine basar, açılan pencereleri denetler ve kapatır.
// shotDir doluysa her birinin görüntüsü oraya yazılır.
// FURCAM_DLGSHOT klasörü verildiyse pencerenin görüntüsünü kaydeder
void shoot(QWidget *w, const QString &name);
QStringList openSubDialogs(QWidget *window, const QString &shotDir);
}  // namespace dialogcheck
