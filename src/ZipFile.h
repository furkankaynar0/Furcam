#pragma once
// Küçük zip yazıcı (hata bildirimi paketi): Windows Gezgini'nin açtığı düz zip, UTF-8 dosya adları
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

namespace zipfile {
using Entries = QList<QPair<QString, QByteArray>>;  // ad, içerik
QByteArray pack(const Entries &entries);
}
