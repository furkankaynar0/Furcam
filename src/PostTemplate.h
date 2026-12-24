#pragma once
// Programın sabit satırları: başlangıç, takım değişimi ve son. Tezgaha göre düzenlenebilir (NC Kod > Baş / son satırları).
// {T}, {TAKIM}, {SIFIR} gibi adların yerine program yazılırken değeri gelir; değeri boş olan ad bulunduğu satırı düşürür.
#include <QHash>
#include <QString>
#include <QStringList>
#include <array>

class QSettings;

struct PostTemplate {
    enum Block { Start = 0, First, Leave, Change, End, Count };
    std::array<QString, Count> text;

    PostTemplate();  // FurCam'in kendi satırları
    bool operator==(const PostTemplate &o) const { return text == o.text; }

    static QString title(int block);
    static QString hint(int block);
    static QStringList names(int block);         // o bölümde kullanılabilen adlar ({} olmadan)
    static QString meaning(const QString &name);

    QStringList lines(int block, const QHash<QString, QString> &values) const;

    struct Check {
        QStringList errors;    // bu haliyle saklanmaz
        QStringList warnings;  // bilerek yapılmış olabilir
    };
    Check check() const;

    static PostTemplate load(QSettings &st);
    void save(QSettings &st) const;
};
