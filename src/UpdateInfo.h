#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>

// Yayınlanan sürüm bilgisi (GitHub "releases/latest" yanıtı). Ağdan bağımsızdır.
namespace updates {
struct Release {
    QString version;     // "0.84.0"
    QString url;         // kurulum dosyası (yalnız bu deponun yayın adresi kabul edilir)
    qint64 size = 0;
    QByteArray sha256;   // onaltılık, küçük harf
    QString page;
    QStringList notes;   // sürümde ne var
};
bool parseRelease(const QByteArray &json, Release &r);
bool isNewer(const QString &candidate, const QString &current);
}  // namespace updates
