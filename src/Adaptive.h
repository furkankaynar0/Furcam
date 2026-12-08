#pragma once
#include "Operations.h"

#include <QPointF>
#include <vector>

// ---- Sabit kavramalı (adaptif / trokoidal) boşaltma motoru ----
//
// Malzeme bir ızgarada tutulur. Takım her adımda, önündeki yeni malzeme alanı hedef radyal kavramaya
// (ae) eşit olacak yönü seçer: malzeme hep aynı tarafta (tırmanmada sağda) kalır, köşelerde takım
// yükü artmaz. Takım merkezi yalnızca "allowed" hücrelerde dolaşır; bu hücreler modeli oymayacak
// şekilde önceden hesaplanır.

struct AdaptiveGrid {
    int nx = 0, ny = 0;
    double x0 = 0, y0 = 0, res = 0.5;     // Hücre merkezi (x0 + i*res, y0 + j*res)
    std::vector<unsigned char> allowed;   // 1: takım merkezi bu hücrenin her yerinde güvenle bulunabilir
    std::vector<unsigned char> material;  // 1: bu seviyede kaldırılacak malzeme

    size_t idx(int i, int j) const { return static_cast<size_t>(j) * nx + i; }
    bool inside(int i, int j) const { return i >= 0 && j >= 0 && i < nx && j < ny; }
    double xAt(int i) const { return x0 + i * res; }
    double yAt(int j) const { return y0 + j * res; }
};

struct AdaptiveSettings {
    double toolRadius = 5;
    double engagement = 1.0;   // Hedef radyal kavrama ae (mm)
    double step = 1.0;         // Yol adımı (mm)
    bool climb = true;         // Tırmanma: malzeme hareket yönünün sağında
    double helixRadius = 2.5;  // Kapalı bölgeye girişte en büyük helis yarıçapı (takım merkezi yolu)
    double maxLink = 30;       // Bu uzunluğa kadar temizlenmiş bölgeden seviyede geçilir
};

struct AdaptivePass {
    enum Entry { Open, Helix, Plunge };
    Entry entry = Open;
    bool linkFeed = false;     // Önceki pasonun sonundan buraya seviyede, temiz bölgeden düz geçilebilir
    QPointF helixCenter;
    double helixRadius = 0;
    bool helixCcw = true;
    std::vector<QPointF> pts;  // pts[0]: giriş noktası (Helix: helis çemberi üzerinde, açı 0)
};

struct AdaptiveStats {
    double overloadLength = 0;  // Hedef kavramanın üstünde (dar bölgede) kesilen yol (mm)
    int plunges = 0;            // Helis sığmadığı için malzemenin ortasına dik dalınan yer sayısı
    int sideEntries = 0;        // Temiz giriş yeri bulunamayıp malzemenin kenarına kısmi kavramayla dalınan yer sayısı
    int helixes = 0;
    int leftCells = 0;          // Sonunda kalan (ulaşılamayan) malzeme hücresi
};

// Izgaradaki malzemeyi temizleyen pasoları döndürür; g.material güncellenir. start: başlangıç ipucu.
// cancel true dönerse hesap durur.
std::vector<AdaptivePass> adaptiveClear(AdaptiveGrid &g, const AdaptiveSettings &s, QPointF start, AdaptiveStats *stats = nullptr,
                                        const std::function<bool()> &cancel = {});

// Kare uzaklık dönüşümü: her hücrenin, mask=1 olan en yakın hücreye uzaklığının karesi (hücre birimi).
std::vector<float> distanceTransformSq(const std::vector<unsigned char> &mask, int nx, int ny);

// İşlem hesaplayıcıları (Operations.cpp'deki computeOperation çağırır)
bool computeAdaptiveRough(Operation &op, const MachiningContext &ctx, const Tool &tool);
bool computeTrochoidalSlot(Operation &op, const MachiningContext &ctx, const Tool &tool);
