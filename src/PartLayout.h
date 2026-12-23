#pragma once
#include "Operations.h"
#include "Stock.h"

#include <QJsonObject>
#include <QStringList>
#include <QVector3D>
#include <vector>

// Tablaya aynı parçadan birden çok bağlama. Her işlem bütün parçalarda yapılır, sonra takım değişir.
// Dizi: parçalar eşit aralıklı, tek iş sıfırı, kaydırma G52 ile. Ayrı sıfır: her parçanın kendi G54...G59 / G54.1 P sıfırı.
struct PartLayout {
    enum Kind { Single, Grid, Offsets };
    Kind kind = Single;
    int nx = 2, ny = 1;          // Dizi: X ve Y'de adet
    double dx = 0, dy = 0;       // Dizi: aynı noktadan aynı noktaya aralık (mm)
    int count = 2;               // Ayrı sıfır: parça adedi
    bool extended = false;       // Ayrı sıfır: G54.1 P1, P2 ... (6'dan çok parça)
    int firstP = 1;

    int parts() const { return kind == Grid ? nx * ny : kind == Offsets ? count : 1; }
    // Dizide k. parçanın kayması; sıra yılan gibi gider (boş yol kısa kalır). Ayrı sıfırda yer bilinmez: 0
    QVector3D offset(int k) const;
    // Her parçaya geçiş kodu (ilk parça dahil) ve sonunda ilk sıfıra dönüş. Tek parçada boş
    std::vector<QString> selects(int wcs) const;
    QString restore(int wcs) const;
    QString describe(int wcs) const;
    // Yan parçaya değme, strok, sıfır çakışması. usedWcs: öbür bağlamaların iş sıfırları
    QStringList issues(const Bounds &stock, const std::vector<const Operation *> &ops, const ToolLibrary &tools, const MachineLimits &machine, int wcs,
                       const std::vector<int> &usedWcs) const;
    QJsonObject toJson() const;
    static PartLayout fromJson(const QJsonObject &o);
    bool operator==(const PartLayout &o) const { return toJson() == o.toJson(); }
};
