#pragma once
// FurCam görünüm öğeleri: tek renkli çizgi simgeler (temanın rengine boyanır), 3B strateji / takım resimleri, yazı tipleri.
#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPixmap>
#include <QString>

namespace art {

// resources/ikon/<ad>.png: simge her çizimde güncel temanın yazı rengiyle boyanır (tema değişince kendiliğinden uyar).
// color verilirse hep o renk kullanılır.
QIcon line(const QString &name, const QColor &color = QColor());
// resources/resim/<ad>.png: 3B resim. Yoksa boş simge döner.
QIcon picture(const QString &name);
// Çizim için boş resim: Windows ölçeğinde (%125, %150) de keskin kalsın diye ekranın piksel oranında açılır
QPixmap canvas(int w, int h, const QColor &fill);

void loadFonts();             // program açılırken bir kez (applyAppTheme çağırır)
QFont uiFont();               // FurCam Sans
QString condensed();          // başlık / kart yazısı ailesi
QFont mono(double pt = 10);   // NC kod yazısı

}  // namespace art
