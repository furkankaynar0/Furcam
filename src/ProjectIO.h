#pragma once
#include "Features.h"
#include "Geometry2D.h"
#include "Mesh.h"
#include "Operations.h"
#include "Stock.h"
#include "Tool.h"

#include <QJsonObject>
#include <QString>
#include <vector>

// FurCAM proje dosyası (.fcam): STL modeli, DXF çizimi, ham parça / sıfır ayarı, takımlar,
// işlemler (tüm ayarlar) ve hesaplanmış takım yolları tek dosyada. Açınca yeniden hesaplamadan G-kod alınabilir.
// Biçim: "FURCAMPJ" + sürüm + sıkıştırılmış ikili veri (QDataStream). Ayarlar JSON olarak gömülü.
// Etkin olmayan bağlama (ikinci yüz): kendi kütüğü, çizimi, işlemleri. Model etkin bağlamanınkinin dönmüş hali (info["xf"])
struct ProjectSetup {
    QJsonObject info;
    Drawing2D drawing;
    Stock stock;
    std::vector<Operation> ops;
};

struct ProjectData {
    Mesh mesh;
    Drawing2D drawing;
    Stock stock;
    MachineLimits machine;
    ToolLibrary tools;
    std::vector<Operation> ops;
    FeatureSearchOptions featOpts;
    int material = 0;      // MaterialGroup
    int maxRpm = 12000;
    QJsonObject settings;  // Arayüz / post ayarları (serbest)
    std::vector<ProjectSetup> others;  // öbür bağlamalar (eski sürümler bunları okumadan geçer)
};

bool saveProject(const QString &path, const ProjectData &d, QString *error = nullptr);
bool loadProject(const QString &path, ProjectData &d, QString *error = nullptr);
// İşin parmak izi: kaydedilen her şey değişince değişir (takım yollarının yalnız boyu ve "değişti" durumu). d.settings katılmaz.
// results false: hesap sonucu sayılmaz, yalnız ayarlar (geri al)
QByteArray projectFingerprint(const Mesh &mesh, const Drawing2D &drawing, const Stock &stock, const MachineLimits &machine, const FeatureSearchOptions &feat,
                              int material, int maxRpm, const ToolLibrary &tools, const std::vector<Operation> &ops, bool results = true);

// Ayar JSON'u (testler ve dışa aktarım için)
QJsonObject opParamsToJson(const OpParams &p);
void opParamsFromJson(const QJsonObject &o, OpParams &p);
int opParamsFieldCount();
