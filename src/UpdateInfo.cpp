#include "UpdateInfo.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>

namespace updates {
bool parseRelease(const QByteArray &json, Release &r) {
    r = Release();
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o["draft"].toBool() || o["prerelease"].toBool()) return false;
    QString tag = o["tag_name"].toString();
    if (tag.startsWith('v', Qt::CaseInsensitive)) tag.remove(0, 1);
    static const QRegularExpression number(QStringLiteral("^\\d+(\\.\\d+){1,3}$"));
    if (!number.match(tag).hasMatch()) return false;
    r.version = tag;
    static const QString base = QStringLiteral("https://github.com/furkankaynar0/furcam/releases/");
    for (const QJsonValue &v : o["assets"].toArray()) {
        const QJsonObject a = v.toObject();
        const QString name = a["name"].toString(), url = a["browser_download_url"].toString(), digest = a["digest"].toString();
        if (!name.startsWith(QStringLiteral("FurCAM-Setup-"), Qt::CaseInsensitive) || !name.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) continue;
        if (!url.startsWith(base, Qt::CaseInsensitive) || !digest.startsWith(QStringLiteral("sha256:")) || digest.size() != 71) continue;
        r.url = url;
        r.size = qint64(a["size"].toDouble());
        r.sha256 = digest.mid(7).toLatin1().toLower();
    }
    const QString page = o["html_url"].toString();
    r.page = page.startsWith(base, Qt::CaseInsensitive) ? page : base + QStringLiteral("latest");
    // "* Başlık by @kişi in https://..." satırlarından yalnız başlık
    static const QRegularExpression tail(QStringLiteral("\\s+by @\\S+ in https?://\\S+\\s*$"));
    for (QString l : o["body"].toString().split('\n')) {
        l = l.trimmed();
        if (!l.startsWith(QStringLiteral("* ")) && !l.startsWith(QStringLiteral("- "))) continue;
        l = l.mid(2).remove(tail).trimmed();
        if (!l.isEmpty() && r.notes.size() < 8) r.notes << l.left(200);
    }
    return !r.url.isEmpty();
}

bool isNewer(const QString &a, const QString &b) {
    const QVersionNumber x = QVersionNumber::fromString(a), y = QVersionNumber::fromString(b);
    return !x.isNull() && !y.isNull() && QVersionNumber::compare(x, y) > 0;
}
}  // namespace updates
