#pragma once
class QMenu;
class QWidget;
namespace backup {
// Dişli menüsü: ayarları dosyaya yedekle, dosyadan ya da günlük yedekten geri yükle (üç program ortak)
QMenu *makeMenu(QWidget *window, QWidget *parent);
// Açılışta: bugünün yedeği (sınama / ekran görüntüsünde alınmaz)
void startDaily();
}
