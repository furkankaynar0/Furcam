#pragma once
#include "Mesh.h"
#include <QStringList>

// Elde çizim olmadığında denemek için üretilen kalıp test parçaları.
// Hepsi 3 eksenle işlenebilir (yükseklik haritası) katı bloklardır; alt yüzey Z=0'dadır.
enum class TestPart {
    HemisphereCavity,  // 120x120x40 blokta R35 yarım küre boşluk
    SlopedPocket,      // 150x100x40 blokta 10° eğimli duvarlı, R5 köşeli cep
    DeepRibs,          // 160x100x50 blokta 30 mm derin cep ve içinde 3 mm kalınlıkta kaburgalar
    MoldPlate,         // 200x150x40 kalıp plakası: boydan boya ve kör delikler, R6 köşeli cep, dairesel cep
    Core,              // 160x120x50 maça (erkek kalıp): taban plakası, eğimli duvarlı kubbeli ada, basamak
    BoltPlate,         // 160x100x30 plaka: M8 havuzlu, M6 havşalı, pahlı delikler
    TSlotPlate,        // 120x80x40 plaka: boydan boya T kanal (ağız 12, alt 22x10)
};

QStringList testPartNames();
Mesh makeTestPart(TestPart part, double resolution = 1.0);
// Kalıp plakasının değiştirilmiş hali (model yenileme sınaması): sol arka delik yok, sağ kör delik Ø8,5 yerine Ø10,2 ve
// 2 mm sağda, cep 15 yerine 18 derin, ortada yeni bir Ø8,5 delik
Mesh makeRevisedMoldPlate();
