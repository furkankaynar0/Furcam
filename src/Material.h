#pragma once
#include "Tool.h"
#include <QString>
#include <QStringList>

// Malzeme grupları ve önerilen kesme değerleri (karbür takım, başlangıç değerleri).
// Değerler takım üreticisinin kataloğuyla karşılaştırılmalıdır.
enum class MaterialGroup {
    ToolSteelSoft,    // Kalıp çeliği, yumuşak (1.2738, 1.2311, 1.1730) ~30 HRC'ye kadar
    ToolSteelHard,    // Sertleştirilmiş çelik (1.2344, 1.2379) 45-55 HRC
    Stainless,        // Paslanmaz (1.2083, 1.4301)
    CastIron,         // Dökme demir (GG25, GGG40)
    Aluminium,        // Alüminyum (7075, 6061)
    Copper,           // Bakır / elektrot bakırı
    Graphite,         // Grafit (elektrot)
    Plastic,          // Plastik (POM, PA, PE)
};

QStringList materialNames();

struct CuttingData {
    int rpm = 0;
    double feed = 0;        // mm/dk
    double plungeFeed = 0;  // mm/dk
};

struct MaterialParams {
    double vc;        // Kesme hızı (m/dk)
    double fzPerD;    // Diş başı ilerleme / çap (fz = fzPerD * D)
};

MaterialParams materialParams(MaterialGroup m);

// Takım ve malzemeye göre devir ve ilerleme önerisi. Devir makine sınırıyla kırpılır.
CuttingData suggestCutting(const Tool &t, MaterialGroup m, int maxRpm);
