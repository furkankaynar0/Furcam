#pragma once
// Saklanan kesme değerleri ve şablonlar: Freze tarafı (Torna türleriyle aynı adlar karışmasın diye ayrı)
#include "Features.h"
#include "Material.h"
#include "OpMemory.h"
#include "Operations.h"

namespace opmem {

QString toolKey(const Tool &t);
CutRecord millCut(const Operation &op, const Tool &t, MaterialGroup m);
// Bu iş için öneri: kullanıcının sakladığı değer varsa o, yoksa katalog hesabı. mine: saklı değer kullanıldı
CuttingData suggest(const Tool &t, MaterialGroup m, int maxRpm, OpType use, bool *mine = nullptr);

QJsonObject millTemplate(const QString &name, const std::vector<const Operation *> &ops, const ToolLibrary &tools,
                         const std::vector<Feature> &features, const Bounds &model, const Bounds &stock, MaterialGroup m);
// Şablonun yeni parçadaki karşılığı
struct MillRow {
    Operation op;               // takım numaraları şablondaki gibi
    QString target;             // "3 × Cep", "Tüm parça"
    QString note;               // aktarılamayan / kontrol edilecek ayar
    bool ok = true;             // false: parçada karşılığı yok, kendiliğinden işaretlenmez
};
std::vector<MillRow> planMill(const QJsonObject &tpl, const std::vector<Feature> &features, const Bounds &model, const Bounds &stock);
std::vector<Tool> millTools(const QJsonObject &tpl);
bool sameTool(Tool a, const Tool &b);           // numara dışında aynı

}  // namespace opmem
