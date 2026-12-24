#pragma once
// İş arşivi: müşteri / parça no / revizyon klasörleri. Her kayıt ayrı klasörde durur (proje, NC kodu, tezgah kağıdı, resim),
// eski kaydın üzerine yazılmaz. Veritabanı yoktur: klasör taşınır ya da kopyalanırsa arşiv de taşınır.
#include <QDateTime>
#include <QHash>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace archive {

struct Info {
    QString customer, part, revision, name, note;
    QString program;   // freze / torna / tel
};
struct Save {
    Info info;
    QString dir;       // kaydın klasörü
    QDateTime when;
    QString version;   // FurCam sürümü
    QString project, picture;  // dosya adları (klasöre göre)
    QStringList files;         // NC, kağıt
};
struct Job {  // aynı müşteri + parça no + revizyon
    Info info;
    std::vector<Save> saves;  // en yeni önce
};

QString root();
void setRoot(const QString &dir);
QString safeName(const QString &text);  // klasör adı (Windows'ta geçersiz karakterler olmadan)

// Dosyaları yazan işlev verilen klasöre yazar; döndürdüğü adlar kayda girer. Yarım kalan kayıt arşivde görünmez
struct Written {
    QString project, picture;
    QStringList files;
    QString error;  // boş değilse kayıt iptal
};
bool store(const QString &root, const Info &info, const QString &version, const std::function<Written(const QString &dir)> &write, Save *out, QString *error);

std::vector<Job> scan(const QString &root, const QString &program = QString());  // en son kaydedilen iş önce
std::vector<Job> filter(const std::vector<Job> &jobs, const QString &words);     // her sözcük bir yerde geçmeli

}  // namespace archive
