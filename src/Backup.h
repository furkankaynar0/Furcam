#pragma once
// Ayar yedeği: takım depoları (freze, torna), kesme değerleri, şablonlar, strateji kuralları, maliyet, takım ömrü ve
// bütün program ayarları tek dosyada (.furyedek). Program her gün ilk açılışta kendisi bir yedek alır.
#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <vector>

class QSettings;

namespace backup {

struct Info {
    QString path;
    QDateTime when;
    QString version;
    int files = 0, settings = 0;
};

QString dataFolder();                 // takimlar.json vb. dosyaların klasörü (FURCAM_DATA_DIR: sınama)
QString dailyFolder();                // günlük yedekler

QByteArray collect(QSettings &st, const QString &version);
bool save(const QString &path, QSettings &st, const QString &version, QString *error = nullptr);
bool inspect(const QByteArray &data, Info &info, QString *error = nullptr);
// Yedekteki dosya ve ayarları geri koyar. Yedekte olmayanlara dokunmaz; pencere yerleri taşınmaz
bool restore(const QByteArray &data, QSettings &st, QString *error = nullptr);

// Bugünün yedeği yoksa alır, eskilerin son 14'ünü tutar
bool daily(QSettings &st, const QString &version);
std::vector<Info> dailyList();        // en yeni önce
// Bozulan veri dosyasının (ör. takimlar.json) günlük yedeklerdeki en yeni sağlam hali; yoksa boş
QByteArray latestFile(const QString &name, QString *day = nullptr);

}  // namespace backup
