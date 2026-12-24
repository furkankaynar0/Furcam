#pragma once
// Arama anahtarı: Türkçe büyük / küçük harf ve aksan farkı kalkar ("ışık" = "IŞIK" = "isik").
// QLocale(Turkish).toLower Windows'ta (ICU'suz Qt) I / İ harflerini Türkçe çevirmez, o yüzden elle yapılır.
#include <QString>

inline QString lowerTr(QString s) {
    return s.replace(QChar(0x0130), QLatin1Char('i')).replace(QLatin1Char('I'), QChar(0x0131)).toLower();
}

inline QString upperTr(QString s) {
    return s.replace(QLatin1Char('i'), QChar(0x0130)).replace(QChar(0x0131), QLatin1Char('I')).toUpper();
}

inline QString searchKey(const QString &s) {
    static const QString from = QStringLiteral("ÇĞIİÖŞÜçğıöşüÂâÎîÛû"), to = QStringLiteral("cgiiosucgiosuaaiiuu");
    QString r = s.simplified();
    for (QChar &c : r) {
        const qsizetype i = from.indexOf(c);
        c = i >= 0 ? to[i] : c.toLower();
    }
    return r;
}
