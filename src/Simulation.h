#pragma once
#include "HeightMap.h"
#include "Mesh.h"
#include "Operations.h"

#include <QPointF>
#include <QStringList>
#include <functional>
#include <memory>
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
    int loosePieces = 0;        // Kesilip kütükten ayrılan (kopan) parça sayısı
    double looseArea = 0;       // Kopan parçaların toplam taban alanı (mm²)
    double gridA = 0, gridX = 0;  // 4. eksen: hesap aralığı (derece, mm)
    bool cancelled = false;     // Kullanıcı iptal etti (sonuç eksik)
    QStringList messages;       // Kullanıcıya gösterilecek ayrıntılar (ilk birkaç olay)
};

// İlerleme bildirimi: 0..1 arası oran alır; false dönerse simülasyon iptal edilir. Arka plan iş parçacığından çağrılır.
using SimProgress = std::function<bool(double)>;

// ops sırasıyla simüle edilir. remainingTol: kalan malzemeyi "mavi" saymak için eşik (mm).
// Arayüzden bağımsızdır; arka plan iş parçacığında çalıştırılabilir (ops ve ctx bu sırada değiştirilmemeli).
SimResult simulate(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res = 0.5, double remainingTol = 0.35,
                   const SimProgress &progress = {});

// Hassas bölge: yalnız center çevresindeki size x size mm alan, size / 1000 mm ızgarayla baştan kesilir. Takımın yüzeyde
// bıraktığı iz ve yüzde birlik kalan malzeme görünür. Çarpışma denetimi yapılmaz (bütün parça simülasyonunun işi).
SimResult simulateRegion(const std::vector<const Operation *> &ops, const MachiningContext &ctx, const QPointF &center, double size,
                         const SimProgress &progress = {});

// Adım adım oynatma: takım yolu boyunca uzunluğa göre ilerler, ham parçadan malzemeyi kademeli kaldırır.
// İşlemlerin hareketlerini ve takımlarını kopyalar; işlemler sonradan değişse de güvenlidir.
class SimPlayback {
public:
    SimPlayback(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res = 0.5);
    ~SimPlayback();
    SimPlayback(const SimPlayback &) = delete;
    SimPlayback &operator=(const SimPlayback &) = delete;

    double totalLength() const;          // mm (hızlı hareketler dahil)
    double position() const;             // Oynatma noktası, mm
    void seek(double s);                 // İleri: kademeli keser; geri: baştan yeniden keser
    QVector3D toolPosition() const;      // Takım ucu
    const Tool *currentTool() const;     // Takım yoksa nullptr
    QString currentOpName() const;
    int currentOpIndex() const;          // ops içindeki sıra (0'dan)
    bool currentRapid() const;
    int opCount() const;
    double opStart(int op) const;        // İşlemin ilk hareketinin konumu (mm); hareketi yoksa -1
    double opEnd(int op) const;
    int currentMoveIndex() const;        // Güncel işlemin hareket listesindeki sıra
    double moveStart(int op, int move) const;  // Bu harekete başlanan konum (mm)
    int segmentCount() const;
    Mesh stockMesh(double maxCells = 9.0e4) const;  // Güncel ham parça (kesilen yerler koyu)

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
