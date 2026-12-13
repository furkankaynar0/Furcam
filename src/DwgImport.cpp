#include "DwgImport.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace dwg {

QString findConverter(const QString &userPath) {
    if (!userPath.isEmpty() && QFileInfo::exists(userPath)) return userPath;
    const QString env = qEnvironmentVariable("FURCAM_DWG_CONVERTER");
    if (!env.isEmpty() && QFileInfo::exists(env)) return env;
    // ODA File Converter: C:\Program Files\ODA\ODAFileConverter 25.x.0\ODAFileConverter.exe
    for (const QString &root : {QStringLiteral("C:/Program Files/ODA"), QStringLiteral("C:/Program Files (x86)/ODA")}) {
        QDir d(root);
        if (!d.exists()) continue;
        QStringList subs = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
        for (const QString &s : subs) {
            const QString exe = d.filePath(s + QStringLiteral("/ODAFileConverter.exe"));
            if (QFileInfo::exists(exe)) return exe;
        }
    }
    for (const QString &name : {QStringLiteral("ODAFileConverter"), QStringLiteral("dwg2dxf")}) {
        const QString p = QStandardPaths::findExecutable(name);
        if (!p.isEmpty()) return p;
    }
    return {};
}

QString downloadHint() {
    return QStringLiteral("DWG açmak için ücretsiz \"ODA File Converter\" programını kurun "
                          "(opendesign.com/guestfiles/oda_file_converter). FurCAM onu kendisi bulur ve DWG'yi DXF'e çevirip açar. "
                          "Ya da çizimi CAD programınızda DXF olarak kaydedin.");
}

bool toDxf(const QString &dwgPath, QString &dxfOut, QString *error, const QString &converter) {
    const QString exe = findConverter(converter);
    if (exe.isEmpty()) {
        if (error) *error = downloadHint();
        return false;
    }
    const QString base = QFileInfo(dwgPath).completeBaseName();
    const QString outDir = QDir::tempPath() + QStringLiteral("/furcam_dwg");
    QDir().mkpath(outDir);
    QProcess pr;
    const bool libre = QFileInfo(exe).baseName().compare(QStringLiteral("dwg2dxf"), Qt::CaseInsensitive) == 0;
    if (libre) {
        dxfOut = outDir + QStringLiteral("/") + base + QStringLiteral(".dxf");
        QFile::remove(dxfOut);
        pr.start(exe, {QStringLiteral("-y"), QStringLiteral("-o"), dxfOut, dwgPath});
    } else {
        // ODA: klasörden klasöre çevirir; yalnız bu dosya için geçici giriş klasörü
        QTemporaryDir in;
        if (!in.isValid()) { if (error) *error = QStringLiteral("Geçici klasör açılamadı"); return false; }
        in.setAutoRemove(false);
        const QString src = in.path() + QStringLiteral("/") + base + QStringLiteral(".dwg");
        QFile::copy(dwgPath, src);
        dxfOut = outDir + QStringLiteral("/") + base + QStringLiteral(".dxf");
        QFile::remove(dxfOut);
        pr.start(exe, {QDir::toNativeSeparators(in.path()), QDir::toNativeSeparators(outDir), QStringLiteral("ACAD2013"),
                       QStringLiteral("DXF"), QStringLiteral("0"), QStringLiteral("1"), QStringLiteral("*.DWG")});
    }
    if (!pr.waitForStarted(10000)) {
        if (error) *error = QStringLiteral("Çevirici başlatılamadı: %1").arg(exe);
        return false;
    }
    pr.waitForFinished(120000);
    if (!QFileInfo::exists(dxfOut)) {
        if (error) *error = QStringLiteral("DWG çevrilemedi (%1). Dosyayı CAD programında DXF olarak kaydetmeyi deneyin.").arg(QFileInfo(exe).fileName());
        return false;
    }
    return true;
}

}  // namespace dwg
