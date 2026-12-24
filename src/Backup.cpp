#include "Backup.h"
#include "OpMemory.h"
#include "SafeFile.h"

#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

namespace backup {
namespace {

const char kKind[] = "furcam-yedek";
constexpr int kKeep = 14;

// Bilgisayara özgü olanlar: pencere yerleri, son dosyalar, otomatik kayıt izleri
bool machineOnly(const QString &key) {
    const QString k = key.toLower();
    return k.contains(QLatin1String("geometry")) || k.contains(QLatin1String("windowstate")) || k.contains(QLatin1String("recent")) || k.startsWith(QLatin1String("update/"));
}

QString pack(const QVariant &v) {
    QByteArray b;
    QDataStream s(&b, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_0);
    s << v;
    return QString::fromLatin1(b.toBase64());
}

QVariant unpack(const QString &t, bool *ok) {
    const QByteArray b = QByteArray::fromBase64(t.toLatin1());
    QDataStream s(b);
    s.setVersion(QDataStream::Qt_6_0);
    QVariant v;
    s >> v;
    *ok = s.status() == QDataStream::Ok;
    return v;
}

// Yalnız düz dosya adı: yedek dosyası başka klasöre yazdıramaz
bool plainName(const QString &n) {
    return n.endsWith(QLatin1String(".json"), Qt::CaseInsensitive) && !n.contains(QLatin1Char('/')) && !n.contains(QLatin1Char('\\')) && !n.contains(QLatin1Char(':')) && !n.startsWith(QLatin1Char('.'));
}

bool parse(const QByteArray &data, QJsonObject &o, QString *error) {
    o = QJsonDocument::fromJson(data).object();
    if (o["kind"].toString() == QLatin1String(kKind)) return true;
    if (error) *error = QStringLiteral("Bu dosya bir FurCam yedeği değil ya da bozuk.");
    return false;
}

}  // namespace

QString dataFolder() { return QFileInfo(opmem::dataFile(QStringLiteral("takimlar.json"))).absolutePath(); }
QString dailyFolder() { return dataFolder() + QStringLiteral("/yedek"); }

QByteArray collect(QSettings &st, const QString &version) {
    QJsonObject files, settings;
    for (const QFileInfo &fi : QDir(dataFolder()).entryInfoList({QStringLiteral("*.json")}, QDir::Files)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray b = f.readAll();
        if (QJsonDocument::fromJson(b).isNull()) continue;  // bozuk dosya yedeğe girmez
        files[fi.fileName()] = QString::fromLatin1(b.toBase64());
    }
    for (const QString &k : st.allKeys())
        if (!machineOnly(k)) settings[k] = pack(st.value(k));
    return QJsonDocument(QJsonObject{{"kind", QLatin1String(kKind)}, {"version", version}, {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}, {"files", files}, {"settings", settings}})
        .toJson(QJsonDocument::Compact);
}

bool save(const QString &path, QSettings &st, const QString &version, QString *error) { return safefile::write(path, collect(st, version), error); }

bool inspect(const QByteArray &data, Info &info, QString *error) {
    QJsonObject o;
    if (!parse(data, o, error)) return false;
    info.when = QDateTime::fromString(o["date"].toString(), Qt::ISODate);
    info.version = o["version"].toString();
    info.files = int(o["files"].toObject().size());
    info.settings = int(o["settings"].toObject().size());
    return true;
}

bool restore(const QByteArray &data, QSettings &st, QString *error) {
    QJsonObject o;
    if (!parse(data, o, error)) return false;
    // Önce hepsi çözülür: bozuk yedek yarım uygulanmaz
    std::vector<std::pair<QString, QByteArray>> files;
    std::vector<std::pair<QString, QVariant>> values;
    const QJsonObject fo = o["files"].toObject(), so = o["settings"].toObject();
    for (auto it = fo.begin(); it != fo.end(); ++it) {
        const QByteArray b = QByteArray::fromBase64(it.value().toString().toLatin1());
        if (!plainName(it.key()) || QJsonDocument::fromJson(b).isNull()) {
            if (error) *error = QStringLiteral("Yedekteki %1 bozuk. Hiçbir şey değiştirilmedi.").arg(it.key());
            return false;
        }
        files.emplace_back(it.key(), b);
    }
    for (auto it = so.begin(); it != so.end(); ++it) {
        bool ok = false;
        QVariant v = unpack(it.value().toString(), &ok);
        if (!ok) {
            if (error) *error = QStringLiteral("Yedekteki ayarlar bozuk. Hiçbir şey değiştirilmedi.");
            return false;
        }
        if (!machineOnly(it.key())) values.emplace_back(it.key(), std::move(v));
    }
    QDir().mkpath(dataFolder());
    for (const auto &[n, b] : files)
        if (!safefile::write(dataFolder() + QLatin1Char('/') + n, b, error)) return false;
    for (const auto &[k, v] : values) st.setValue(k, v);
    st.sync();
    return true;
}

bool daily(QSettings &st, const QString &version) {
    const QString dir = dailyFolder();
    if (!QDir().mkpath(dir)) return false;
    const QString f = dir + QStringLiteral("/%1.furyedek").arg(QDate::currentDate().toString(Qt::ISODate));
    if (QFileInfo::exists(f)) return true;
    if (!save(f, st, version)) return false;
    const QStringList all = QDir(dir).entryList({QStringLiteral("????-??-??.furyedek")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (int i = kKeep; i < all.size(); ++i) QFile::remove(dir + QLatin1Char('/') + all[i]);
    return true;
}

std::vector<Info> dailyList() {
    std::vector<Info> r;
    for (const QFileInfo &fi : QDir(dailyFolder()).entryInfoList({QStringLiteral("*.furyedek")}, QDir::Files, QDir::Name | QDir::Reversed)) {
        QFile f(fi.absoluteFilePath());
        Info i;
        if (!f.open(QIODevice::ReadOnly) || !inspect(f.readAll(), i)) continue;
        i.path = fi.absoluteFilePath();
        r.push_back(i);
    }
    return r;
}

QByteArray latestFile(const QString &name, QString *day) {
    for (const Info &i : dailyList()) {
        QFile f(i.path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray b = QByteArray::fromBase64(QJsonDocument::fromJson(f.readAll()).object()["files"].toObject()[name].toString().toLatin1());
        if (QJsonDocument::fromJson(b).isNull()) continue;
        if (day) *day = i.when.toString(QStringLiteral("dd.MM.yyyy"));
        return b;
    }
    return {};
}

}  // namespace backup
