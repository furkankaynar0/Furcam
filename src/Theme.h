#pragma once
// Arayüz temaları: renk paleti + FurCam renkleri. Seçim QSettings'te saklanır ("ui/theme").
#include "Ribbon.h"

#include <QIcon>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <vector>

// Her programın kendi rengi vardır: Freze turuncu, Torna yeşil, Tel Erozyon mavi
enum class AppModule { Mill, Lathe, Wire };
void setAppModule(AppModule m);  // pencere kurulmadan önce
AppModule appModule();

struct Theme {
    QString name;
    QString description;
    QPalette palette;
    RibbonColors ribbon;
    QColor view1, view2;  // 3B ekranın arka planı: üst, alt
    bool dark = false;
};

const std::vector<Theme> &themes();
const Theme &currentTheme();
QString dialogStripStyle();  // pencere üstündeki bölüm düğmeleri
QString dialogFootStyle();   // pencere altı: TAMAM (#ok), İptal, yardım
const Theme &savedTheme();  // QSettings ui/theme        // son uygulanan tema
QIcon themeSwatch(const Theme &t);  // Menüde gösterilen küçük renk örneği
// Temayı uygular (palet, yazı tipi, bütün pencerelerin stili); üst çubuk renklerini ayrıca Ribbon::setColors ile verin
void applyAppTheme(const Theme &t);
// Belge görüntüsü: FURCAM_POP=<komut adı> penceresini açar (FURCAM_POPSHOT ile kaydedilir)
void openForShot(QWidget *w);
// Onay kutusunu açma kapama düğmesine çevirir; ölçüsü yeniden hesaplanır (yoksa düğme eski dar yerinde kesilir)
class QCheckBox;
void makeSwitch(QCheckBox *c);
