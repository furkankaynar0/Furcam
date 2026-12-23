#pragma once
// Sınama: pencerelerde kesik görünen düğme, yazı ve kutuları bulur; "Düzenle" pencerelerini tek tek açar.
#include <QStringList>

class QWidget;

namespace dialogcheck {
// Görünen parçalardan sığmayanlar: "pencere başlığı: parça (gereken / olan)"
QStringList clipped(QWidget *window);
// Penceredeki görünür ve açık "Düzenle" düğmelerine basar, açılan pencereleri denetler ve kapatır.
// shotDir doluysa her birinin görüntüsü oraya yazılır.
QStringList openSubDialogs(QWidget *window, const QString &shotDir);
}  // namespace dialogcheck
