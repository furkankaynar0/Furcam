#include "JobArchive.h"
#include "SafeFile.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMap>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>

namespace archive {
namespace {
const QString kFile = QStringLiteral("is.json");
QString key(const QString &s) { return QLocale(QLocale::Turkish).toLower(s.simplified()); }
QString orText(const QString &s, const QString &other) { return s.trimmed().isEmpty() ? other : s.trimmed(); }
}  // namespace

QString root() {
    const QString def = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/FurCam Arşiv");
    return QSettings().value(QStringLiteral("arsiv/klasor"), qEnvironmentVariable("FURCAM_ARCHIVE_DIR", def)).toString();
}
void setRoot(const QString &dir) { QSettings().setValue(QStringLiteral("arsiv/klasor"), dir); }

QString safeName(const QString &text) {
    QString s;
    for (const QChar c : text.simplified()) s += c.unicode() < 32 || QStringLiteral("<>:\"/\\|?*").contains(c) ? QLatin1Char('-') : c;
    s = s.left(60);
    while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' '))) s.chop(1);
    while (s.startsWith(QLatin1Char('.')) || s.startsWith(QLatin1Char(' '))) s.remove(0, 1);
    static const QRegularExpression reserved(QStringLiteral("^(con|prn|aux|nul|com[0-9]|lpt[0-9])(\\..*)?$"), QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(s).hasMatch()) s.prepend(QLatin1Char('_'));
    return s.isEmpty() ? QStringLiteral("_") : s;
}

bool store(const QString &root, const Info &info, const QString &version, const std::function<Written(const QString &)> &write, Save *out, QString *error) {
    auto fail = [&](const QString &e) {
        if (error) *error = e;
        return false;
    };
    const QString parent = root + QLatin1Char('/') + safeName(orText(info.customer, QStringLiteral("Müşterisiz"))) + QLatin1Char('/') + safeName(orText(info.part, info.name)) +
                           QStringLiteral("/Rev ") + safeName(orText(info.revision, QStringLiteral("0")));
    if (!QDir().mkpath(parent)) return fail(QStringLiteral("Klasör açılamadı:\n%1").arg(QDir::toNativeSeparators(parent)));
    Save s;
    s.info = info;
    s.version = version;
    s.when = QDateTime::currentDateTime();
    QString name = s.when.toString(QStringLiteral("yyyy-MM-dd HH.mm.ss"));
    for (int k = 2; QFileInfo::exists(parent + QLatin1Char('/') + name); ++k) name = s.when.toString(QStringLiteral("yyyy-MM-dd HH.mm.ss")) + QStringLiteral(" (%1)").arg(k);
    // Önce geçici klasöre yazılır, hepsi tamamsa adını alır
    const QString tmp = parent + QStringLiteral("/.yazılıyor ") + name;
    if (!QDir().mkpath(tmp)) return fail(QStringLiteral("Klasöre yazılamıyor:\n%1").arg(QDir::toNativeSeparators(parent)));
    const Written w = write(tmp);
    QString err = w.error;
    if (err.isEmpty() && (w.project.isEmpty() || !QFileInfo::exists(tmp + QLatin1Char('/') + w.project))) err = QStringLiteral("Proje arşive yazılamadı.");
    if (err.isEmpty()) {
        s.project = w.project;
        s.picture = w.picture;
        s.files = w.files;
        QJsonObject o{{"surum", 1}, {"musteri", info.customer.trimmed()}, {"parca", info.part.trimmed()}, {"revizyon", info.revision.trimmed()}, {"ad", info.name.trimmed()},
                      {"not", info.note.trimmed()}, {"program", info.program}, {"tarih", s.when.toString(Qt::ISODate)}, {"furcam", version}, {"proje", s.project},
                      {"resim", s.picture}, {"dosyalar", QJsonArray::fromStringList(s.files)}};
        safefile::write(tmp + QLatin1Char('/') + kFile, QJsonDocument(o).toJson(), &err);
    }
    if (err.isEmpty() && !QDir().rename(tmp, parent + QLatin1Char('/') + name)) err = QStringLiteral("Kayıt klasörü adlandırılamadı.");
    if (!err.isEmpty()) {
        QDir(tmp).removeRecursively();  // az önce bizim açtığımız geçici klasör
        return fail(err);
    }
    s.dir = parent + QLatin1Char('/') + name;
    if (out) *out = s;
    return true;
}

std::vector<Job> scan(const QString &root, const QString &program) {
    QMap<QString, Job> jobs;
    const QDir top(root);
    // Tam dört düzey: müşteri / parça / revizyon / kayıt (başka klasörler taranmaz)
    const auto sub = [](const QString &d) { return QDir(d).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot); };
    if (root.isEmpty() || !top.exists()) return {};
    for (const QFileInfo &c : sub(root))
        for (const QFileInfo &p : sub(c.filePath()))
            for (const QFileInfo &r : sub(p.filePath()))
                for (const QFileInfo &d : sub(r.filePath())) {
                    if (d.fileName().startsWith(QLatin1Char('.'))) continue;
                    QFile f(d.filePath() + QLatin1Char('/') + kFile);
                    if (!f.open(QIODevice::ReadOnly)) continue;
                    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
                    Save s;
                    s.info = {o["musteri"].toString(), o["parca"].toString(), o["revizyon"].toString(), o["ad"].toString(), o["not"].toString(), o["program"].toString()};
                    s.dir = d.filePath();
                    s.when = QDateTime::fromString(o["tarih"].toString(), Qt::ISODate);
                    s.version = o["furcam"].toString();
                    s.project = QFileInfo(o["proje"].toString()).fileName();
                    s.picture = QFileInfo(o["resim"].toString()).fileName();
                    for (const QJsonValue &v : o["dosyalar"].toArray()) s.files << QFileInfo(v.toString()).fileName();
                    if (s.project.isEmpty() || (!program.isEmpty() && s.info.program != program)) continue;
                    Job &j = jobs[key(s.info.customer) + QLatin1Char('\n') + key(s.info.part.isEmpty() ? s.info.name : s.info.part) + QLatin1Char('\n') + key(s.info.revision) + QLatin1Char('\n') + s.info.program];
                    j.saves.push_back(std::move(s));
                }
    std::vector<Job> out;
    for (Job &j : jobs) {
        std::stable_sort(j.saves.begin(), j.saves.end(), [](const Save &a, const Save &b) { return a.when != b.when ? a.when > b.when : a.dir > b.dir; });
        j.info = j.saves.front().info;
        out.push_back(std::move(j));
    }
    std::stable_sort(out.begin(), out.end(), [](const Job &a, const Job &b) { return a.saves.front().when > b.saves.front().when; });
    return out;
}

std::vector<Job> filter(const std::vector<Job> &jobs, const QString &words) {
    const QStringList w = key(words).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    std::vector<Job> out;
    for (const Job &j : jobs) {
        QString all = key(j.info.customer + QLatin1Char(' ') + j.info.part + QStringLiteral(" rev ") + j.info.revision + QLatin1Char(' ') + j.info.name);
        for (const Save &s : j.saves) all += QLatin1Char(' ') + key(s.info.note) + s.when.toString(QStringLiteral(" dd.MM.yyyy"));
        if (std::all_of(w.begin(), w.end(), [&](const QString &x) { return all.contains(x); })) out.push_back(j);
    }
    return out;
}

}  // namespace archive
