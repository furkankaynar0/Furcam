#pragma once
#include "Simulation.h"

// 4. eksen (A, X etrafında) malzeme kaldırma simülasyonu: kütük, A ekseninden çıkan ışınlarda (açı x X ızgarası)
// kalan yarıçap olarak tutulur. Döner kaba / bitirme, endeksli (3+1), silindire sarma ve A0'daki 3 eksen işlemleri
// aynı modelde işlenir: her konumda parça A kadar döndürülmüş, takım dik (Z) eksenli. Sonuç renkli ağ:
// yeşil tamam, kırmızı oyma, mavi kalan malzeme (modele göre).
// fraction < 1: yolun o oranına kadar (ekran görüntüsü / ara durum).
SimResult simulateRotary(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double fraction = 1.0,
                         const SimProgress &progress = {});

// İşlem listesinde A ≠ 0 hareketi (4. eksen işlemi) var mı
bool hasRotaryMoves(const std::vector<const Operation *> &ops);
