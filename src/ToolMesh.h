#pragma once
#include "Mesh.h"
#include "Tool.h"

// Akko Makina BT40 ER pens tutucuları (akko.com.tr ürün tablosu, ISO 13399: BD, LB, LPR).
// BT40'ta LPR − LB = 27 (flanş + boyun).
struct AkkoBt40Er {
    const char *code;
    int er;        // pens boyu: 16 / 25 / 32 / 40
    double bd;     // somun çapı (BD)
    double lb;     // flanş önünden uca (LB)
    double lpr;    // mastar hattından uca (LPR)
};
const std::vector<AkkoBt40Er> &akkoBt40ErTable();
// Takımın tutucusuna en uygun Akko tutucusu: adında ER boyu varsa o, yoksa somun çapı / sap çapına göre; boy LPR'ye en yakın
const AkkoBt40Er &akkoHolderFor(const Tool &t);

// Takım + tutucu 3D modeli. Uç noktası (0,0,0), eksen +Z. Tutucu Akko ABT40 ER ölçüleriyle (flanş, V kanal,
// kama kanalları, ER somunu). Kesici kısım helisli şeritli (dönüş görünür), sap gümüş, tutucu çelik renginde.
// Mastar hattı (iş mili burnu) z = stickout + LPR.
Mesh toolAssemblyMesh(const Tool &t, int segments = 48);
// Uçtan mastar hattına (iş mili burnu) uzaklık
double toolGaugeLength(const Tool &t);
