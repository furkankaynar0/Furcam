#include "BackupMenu.h"
#include "Art.h"
#include "Backup.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

namespace backup {
namespace {

const QString kFilter = QStringLiteral("FurCam yedeği (*.furyedek)");
QString version() { return QCoreApplication::applicationVersion(); }

void askRestore(QWidget *w, const QString &path) {
    QFile f(path);
    Info i;
    QString err;
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(w, QStringLiteral("Yedek"), QStringLiteral("Dosya açılamadı: %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    const QByteArray data = f.readAll();
    if (!inspect(data, i, &err)) {
        QMessageBox::warning(w, QStringLiteral("Yedek"), err);
        return;
    }
    QMessageBox q(QMessageBox::Question, QStringLiteral("Ayarları geri yükle"),
                  QStringLiteral("%1 tarihli yedek (v%2) geri yüklensin mi?\n\nTakım depoları, kesme değerleri, şablonlar, tezgah ve program ayarları yedekteki haline döner. "
                                 "Projelerin etkilenmez. Şu anki ayarların da ayrı bir yedeği alınır.\n\nÖbür FurCam pencerelerini kapat; bu pencere yeniden başlatılacak.")
                      .arg(i.when.toString(QStringLiteral("dd.MM.yyyy HH:mm")), i.version),
                  QMessageBox::Yes | QMessageBox::No, w);
    q.button(QMessageBox::Yes)->setText(QStringLiteral("Geri yükle"));
    q.button(QMessageBox::No)->setText(QStringLiteral("Vazgeç"));
    if (q.exec() != QMessageBox::Yes) return;
    if (!w->close()) return;  // kaydedilmemiş iş: vazgeçildi
    QSettings st;
    const QString before = dailyFolder() + QStringLiteral("/oncesi-%1.furyedek").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss")));
    QDir().mkpath(dailyFolder());
    if (!save(before, st, version(), &err) || !restore(data, st, &err)) QMessageBox::warning(nullptr, QStringLiteral("Yedek"), err);
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--yeni")});
    QCoreApplication::quit();
}

}  // namespace

QMenu *makeMenu(QWidget *w, QWidget *parent) {
    auto *m = new QMenu(QStringLiteral("Ayar yedeği"), parent);
    m->setIcon(art::line(QStringLiteral("database")));
    m->addAction(QStringLiteral("Bütün ayarları dosyaya kaydet…"), w, [w] {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString p = QFileDialog::getSaveFileName(w, QStringLiteral("Ayarları yedekle"),
                                                       QStringLiteral("%1/FurCam-ayarlar-%2.furyedek").arg(dir, QDate::currentDate().toString(Qt::ISODate)), kFilter);
        if (p.isEmpty()) return;
        QSettings st;
        QString err;
        if (save(p, st, version(), &err))
            QMessageBox::information(w, QStringLiteral("Ayarları yedekle"),
                                     QStringLiteral("Kaydedildi:\n%1\n\nYeni bilgisayarda FurCam'i kurup dişli menüsünden \"Dosyadan geri yükle\" ile bu dosyayı aç.").arg(QDir::toNativeSeparators(p)));
        else QMessageBox::warning(w, QStringLiteral("Ayarları yedekle"), err);
    });
    m->addAction(QStringLiteral("Dosyadan geri yükle…"), w, [w] {
        const QString p = QFileDialog::getOpenFileName(w, QStringLiteral("Yedek aç"), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), kFilter);
        if (!p.isEmpty()) askRestore(w, p);
    });
    QMenu *day = m->addMenu(QStringLiteral("Günlük yedekten dön"));
    QObject::connect(day, &QMenu::aboutToShow, day, [day, w] {
        day->clear();
        for (const Info &i : dailyList()) day->addAction(i.when.toString(QStringLiteral("dd.MM.yyyy HH:mm")), w, [w, p = i.path] { askRestore(w, p); });
        if (day->isEmpty()) day->addAction(QStringLiteral("Henüz yedek yok"))->setEnabled(false);
    });
    return m;
}

void startDaily() {
    const QStringList a = QCoreApplication::arguments();
    if (a.contains(QStringLiteral("--selftest")) || a.contains(QStringLiteral("--shot"))) return;
    QTimer::singleShot(4000, qApp, [] {
        QSettings st;
        daily(st, version());
    });
}

}  // namespace backup
