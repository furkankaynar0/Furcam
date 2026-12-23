#pragma once
// Torna otomatik programlama: bulunan unsurlardan kurallarla işlem listesi (alın, delik, kaba, finiş, kanal, diş, C ekseni, kesme)
#include <QJsonObject>
#include <QStringList>
#include <vector>

#include "Lathe.h"
#include "LatheFeatures.h"

namespace lathe {

struct AutoRules {
    bool face = true;          // alın tornalama
    bool rough = true;         // dış ve iç kaba
    bool finish = true;        // dış ve iç bitirme
    bool groove = true;        // kanallar
    bool thread = true;        // dişler (model yalnız çapı gösterir: listeye işaretsiz gelir)
    bool drill = true;         // eksen deliği
    bool spot = true;          // matkaptan önce punta
    bool cHoles = true;        // C ekseni delikleri
    bool tapHoles = true;      // diş altı çapındaki deliklere kılavuz (işaretsiz gelir)
    bool cMill = true;         // C ekseni freze unsurları
    bool part = true;          // çubuk parçadan uzunsa kesme
    double roughAllowX = 0.4;  // kaba payı, çapta
    double roughAllowZ = 0.1;
    double peckLD = 3;         // derinlik / çap bunu aşarsa gagalama
    double drillTol = 0.05;    // matkap çapı toleransı
    double preDrillGap = 1;    // iç tornalamadan önceki matkap, deliğin en dar çapından en az bu kadar küçük
    bool programFirst = true;  // programdaki takımlar depodan önce

    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);
};

struct AutoRow {
    Operation op;              // op.p.station: AutoPlan::tools içindeki T
    QString target, note;
    bool ok = true;            // false: işaretsiz gelir (tahmin ya da hesaplanamadı)
};

struct AutoPlan {
    std::vector<AutoRow> rows;       // işleme sırasında
    std::vector<Tool> tools;         // kullanılan takımlar; programdakiler kendi numarasıyla
    std::vector<int> fromDepot;      // bunların depodan gelenlerinin T'leri (geçici, kullanıcı değiştirebilir)
    QStringList missing, notes;
};

// Metrik kaba dişte matkap çapından kılavuz çapı (0 = yok)
double metricTapForDrill(double drillDia, double *pitch = nullptr);

// job.tools: programdaki takımlar, depot: takım deposu. job.ops kullanılmaz
AutoPlan planLatheAuto(const Job &job, const std::vector<LatheFeature> &features, const std::vector<Tool> &depot, const AutoRules &rules);

}  // namespace lathe
