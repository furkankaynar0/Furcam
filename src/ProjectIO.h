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
};

bool saveProject(const QString &path, const ProjectData &d, QString *error = nullptr);
bool loadProject(const QString &path, ProjectData &d, QString *error = nullptr);
// İşin parmak izi: kaydedilen her şey değişince değişir (takım yollarının yalnız boyu ve "değişti" durumu). d.settings katılmaz
QByteArray projectFingerprint(const Mesh &mesh, const Drawing2D &drawing, const Stock &stock, const MachineLimits &machine, const FeatureSearchOptions &feat,
                              int material, int maxRpm, const ToolLibrary &tools, const std::vector<Operation> &ops);

// Ayar JSON'u (testler ve dışa aktarım için)
QJsonObject opParamsToJson(const OpParams &p);
void opParamsFromJson(const QJsonObject &o, OpParams &p);
int opParamsFieldCount();
