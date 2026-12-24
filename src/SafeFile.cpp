#include "SafeFile.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStorageInfo>

namespace safefile {

bool write(const QString &path, const QByteArray &data, QString *error) {
    const QString shown = QDir::toNativeSeparators(path);
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        return false;
    };
    {
        QSaveFile f(path);
        // Bazı ağ sürücülerinde geçici dosya açılamaz: o zaman doğrudan yazılır, geri okuma yine denetler
        f.setDirectWriteFallback(true);
        if (!f.open(QIODevice::WriteOnly)) return fail(QStringLiteral("Dosya açılamadı: %1\n%2").arg(shown, f.errorString()));
        if (f.write(data) != data.size() || !f.commit()) {
            const QStorageInfo disk(QFileInfo(path).absolutePath());
            const bool full = disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < data.size() + 4096;
            return fail(full ? QStringLiteral("Diskte yer kalmadı, dosya yazılamadı: %1").arg(shown)
                             : QStringLiteral("Dosya yazılamadı: %1\n%2").arg(shown, f.errorString()));
        }
    }
    QFile r(path);
    if (!r.open(QIODevice::ReadOnly)) return fail(QStringLiteral("Yazılan dosya geri okunamadı (disk çıkarılmış olabilir): %1").arg(shown));
    if (r.size() != data.size() || r.readAll() != data)
        return fail(QStringLiteral("Yazılan dosya eksik ya da bozuk, kullanmayın: %1\nDiski kontrol edip yeniden kaydedin.").arg(shown));
    return true;
}

}  // namespace safefile
