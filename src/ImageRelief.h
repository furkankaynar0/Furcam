#pragma once
#include "Mesh.h"

#include <QImage>
#include <QString>
#include <vector>

// Fotoğraftan kabartma: resmin gri tonları yükseklik haritasına çevrilir ve kapalı bir 3D model
// (üst yüzey + yan duvarlar + taban) oluşturulur. Model diğer 3D stratejilerle (paralel bitirme,
// Z-seviye kaba vb.) işlenir.
//
// Koordinatlar: dış çerçevenin sol alt köşesi (0, 0), en yüksek nokta Z = 0, en derin nokta Z = -depth,
// model tabanı Z = -(depth + base). Resmin üst satırı +Y tarafındadır.
struct ReliefParams {
    double widthMm = 100;      // X boyu
    double heightMm = 75;      // Y boyu (oran korunursa genişlikten hesaplanır)
    double depthMm = 3;        // Kabartma derinliği: en koyu tonun derinliği
    double minDepthMm = 0;     // En açık tonun derinliği. >0: açık yerlerde de ince çizgi kalır (foto gravür)
    double baseMm = 3;         // Kabartmanın altında kalan taban kalınlığı
    double frameMm = 0;        // Resmin çevresinde kesilmeyen kenar. Model yalnız iç alanı (çerçeve kadar içeride) kapsar;
                               // çerçeve kütük payı olarak kalır (önizlemede beyaz gösterilir)
    double resolution = 0.2;   // Izgara hücre boyu (mm)
    double smoothMm = 0.3;     // Yumuşatma yarıçapı (mm). 0 = yok. Fotoğraf gürültüsünü ve takım izi kırıklarını azaltır
    double gamma = 1.0;        // Ton eğrisi: >1 koyu tonlar daha derin, <1 açık tonlar daha belirgin
    bool invert = false;       // false: açık renk yüksek, koyu renk derin. true: tersi
    bool autoContrast = true;  // En açık ton = 0, en koyu ton = tam derinlik olacak şekilde gerdir
};

// Izgara boyutu: hücre sayısı sınırı aşılırsa çözünürlük büyütülür (gerçekte kullanılan çözünürlük döner)
double reliefGridSize(const ReliefParams &p, int &nx, int &ny);

// 0..1 arası yükseklik (1 = en yüksek), satır satır, j = 0 alt satır (Y = 0). Boyut nx * ny.
std::vector<float> reliefHeights(const QImage &image, const ReliefParams &p, int nx, int ny);

// Çerçevenin hücre sayısı (her yanda): fx sütun, fy satır
void reliefFrameCells(const ReliefParams &p, int nx, int ny, int &fx, int &fy);

// Önizleme için işlenmiş gri resim (beyaz = yüksek). maxPx: uzun kenar piksel sayısı.
QImage reliefPreview(const QImage &image, const ReliefParams &p, int maxPx);

// Kapalı kabartma modeli. Başarısızsa boş Mesh ve error doldurulur.
Mesh makeReliefMesh(const QImage &image, const ReliefParams &p, QString *error = nullptr);
