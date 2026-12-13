#pragma once
#include <QString>

// Çökme kaydı: program beklenmedik şekilde kapanırsa nedeni ve son yapılan işlemler
// %LOCALAPPDATA%\FurCAM\FurCAM\ klasöründeki crash.log dosyasına yazılır.
// Bir sonraki açılışta kullanıcıya gösterilir.
namespace CrashGuard {
// QApplication kurulduktan hemen sonra çağrılır. prefix: dosya adı öneki (FurCam Torna: "torna-")
void install(const QString &prefix = QString());
void breadcrumb(const QString &msg); // "Son yapılan işlemler" kaydına satır ekler
QString pendingReport();             // Önceki oturumdan kalan çökme raporu (yoksa boş); okununca arşivlenir
}
