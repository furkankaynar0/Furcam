#pragma once
// Yarım kalmayan dosya yazma: önce geçici dosyaya yazılır, sonra yerine geçer, ardından diskten geri okunup karşılaştırılır.
// USB dolarsa ya da çekilirse eski dosya durur ve nedeni söylenir.
#include <QByteArray>
#include <QString>

namespace safefile {
bool write(const QString &path, const QByteArray &data, QString *error = nullptr);
}
