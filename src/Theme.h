#pragma once
// Arayüz temaları: renk paleti + FurCam renkleri. Seçim QSettings'te saklanır ("ui/theme").
#include "Ribbon.h"

#include <QFont>
#include <QIcon>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <utility>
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
// Ana ekranların sade görünümü. Açılan pencereler, simülasyon ve başlangıç ekranı ortak stilde kalır.
RibbonColors flatColors();              // açık temada nötr griler, öteki temalarda temanın rengi
std::pair<QColor, QColor> flatView();   // çizim alanının arka planı: üst, alt
QFont flatFont();
// w ve içindekiler sade görünür; pencere açan parçaya vermeyin, açtığı pencere de değişir. extra: parçanın kendi stili
void makeFlat(QWidget *w, const QString &extra = QString());
void refreshFlat(QWidget *window);      // tema değişince
// Sınama: fare tekerleği penceredeki hiçbir değeri değiştirmiyor. Hata sayısını döndürür.
int wheelSelfTest(QWidget *window);
// Belge görüntüsü: FURCAM_POP=<komut adı> penceresini açar (FURCAM_POPSHOT ile kaydedilir)
void openForShot(QWidget *w);
// Onay kutusunu açma kapama düğmesine çevirir; ölçüsü yeniden hesaplanır (yoksa düğme eski dar yerinde kesilir)
class QCheckBox;
void makeSwitch(QCheckBox *c);
