#pragma once
#include "HeightMap.h"
#include "Mesh.h"
#include "Operations.h"

#include <QStringList>
#include <functional>
#include <vector>

// Z-map (dexel) tabanlı malzeme kaldırma simülasyonu.
// Ham parça bir yükseklik ızgarası olarak tutulur; her kesme hareketinde takım profili damgalanır.
struct SimResult {
    HeightMap stock;            // Simülasyon sonu ham parça yüzeyi
    Mesh mesh;                  // Renkli sonuç (yeşil: tamam, kırmızı: oyma, mavi: kalan malzeme)
    bool hasModel = false;
    double maxGouge = 0;        // Modelin en çok altına inilen değer (mm, pozitif = oyma)
    int gougeCells = 0;
    double maxRemaining = 0;    // Modelin üstünde kalan en fazla malzeme (mm)
    double removedVolume = 0;   // cm3
    int rapidCollisions = 0;    // Hızlı harekette malzemeye çarpma
    int shankCollisions = 0;    // Sap malzemeye sürtüyor (kesme boyu yetersiz)
    int holderCollisions = 0;   // Tutucu malzemeye çarpıyor
    bool cancelled = false;     // Kullanıcı iptal etti (sonuç eksik)
    QStringList messages;       // Kullanıcıya gösterilecek ayrıntılar (ilk birkaç olay)
};

// İlerleme bildirimi: 0..1 arası oran alır; false dönerse simülasyon iptal edilir. Arka plan iş parçacığından çağrılır.
using SimProgress = std::function<bool(double)>;

// ops sırasıyla simüle edilir. remainingTol: kalan malzemeyi "mavi" saymak için eşik (mm).
// Arayüzden bağımsızdır; arka plan iş parçacığında çalıştırılabilir (ops ve ctx bu sırada değiştirilmemeli).
SimResult simulate(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res = 0.5, double remainingTol = 0.35,
                   const SimProgress &progress = {});
