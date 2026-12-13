#pragma once
// FurCam Torna proje dosyası (.tcam): parça modeli (STEP/IGES kaynağı + üçgenler) veya 2D çizim, kütük,
// ayar, taret takımları, işlemler (tüm ayarlar), hesaplanmış takım yolları, unsur bulma ayarları ve bulunan
// unsurlar, post ayarları ve NC kodu tek dosyada. Açınca yeniden hesaplamadan aynı program gelir.
// Biçim: "FURCAMTC" + sürüm + sıkıştırılmış ikili veri (QDataStream). Ayarlar JSON olarak gömülü.
#include "Lathe.h"
#include "Mesh.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <vector>

namespace lathe {

struct ProjectFile {
    QJsonObject state;             // Çalışma alanı: iş (kütük, ayar, takımlar, işlem ayarları), post, çizim, unsurlar, NC, görünüm
    Mesh mesh;                     // Kaynak model (döndürülmeden önce; üçgenlerin STEP yüz numaralarıyla)
    QByteArray cadData;            // Asıl STEP / IGES dosyası (varsa)
    QString cadSuffix;             // "step", "stp", "igs", "iges"
    std::vector<Operation> ops;    // Hesaplanmış işlemler (takım yolları, NC çevrim bilgileri)
};

bool saveProjectFile(const QString &path, const ProjectFile &d, QString *error = nullptr);
bool loadProjectFile(const QString &path, ProjectFile &d, QString *error = nullptr);
// Dosya başı .tcam mı (uzantıdan bağımsız)
bool isProjectFile(const QString &path);

// Hesaplanmış işlem verisi (yol, uyarılar, çevrimler) bir işlemden diğerine (ayarlar hariç)
void copyComputed(const Operation &from, Operation &to);

}  // namespace lathe
