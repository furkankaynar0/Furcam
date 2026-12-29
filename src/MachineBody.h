#pragma once
// Ayrıntılı tezgah gövdeleri: Wellon VMC 1160, SMEC SL 2500M, Sodick VZ300L, Mitsubishi FX30.
// Modeller tools/tezgah içindeki çizimlerden üretilir (cevir.js), programa kaynak dosyası olarak girer.
// Ölçü: mm; X sağ, Y arka, Z yukarı, zemin Z0.
#include "Mesh.h"

#include <QImage>
#include <QMatrix4x4>
#include <memory>
#include <vector>

namespace machine {

struct BodyBase {
    QString group;        // birlikte yürüyen parçalar: base, table, divizor, saddle, column, head / cz, cx, tail / tabla, head, low, up
    QString act;          // basılabilen düğme: kumanda komutu
    bool cover = false;   // dış sac, kapı
    bool panel = false;   // kumanda
    QVector3D slide;      // kapı: tam açıkken kayma
    QVector3D open;       // kapak: tam açıkken dönme (radyan)
    QMatrix4x4 base;      // yerel -> tezgah
    QMatrix4x4 placed(float doorOpen) const;  // kapı konumuyla
};
struct BodyPart : BodyBase {
    QString name;
    QString tag;          // isik: aydınlatma, kule0-2: yeşil, sarı, kırmızı lamba
    float glass = 0;      // 0 dolu, 1 görünmez
    Mesh mesh;
};
struct BodyFace : BodyBase {  // resimli yüz: etiket, ekran, tuş takımı
    QMatrix4x4 local;     // yüzün ortası -> yerel; yüz +Z'ye bakar, +Y yukarı
    float w = 0, h = 0;   // mm
    QString live;         // canlı yüz: kumanda.js içindeki çizim; boşsa resim sabittir
    double scale = 3;     // canlı yüzde mm başına piksel
    bool glow = false;    // ekran: kendi ışığıyla görünür
    QImage image;
};
struct BodyView {
    QVector3D at, dir;    // bakılan yer, bakılan yerden göze doğru yön
    double height = 0;    // görünen yarı yükseklik (mm)
};
struct Body {
    std::vector<BodyPart> parts;
    std::vector<BodyFace> faces;
    BodyView whole, panel;
    Bounds box;
};
// id: wellon, smec, sodick, fx30. Dosya yoksa boş gövde döner; okunan gövde bellekte kalır
std::shared_ptr<const Body> body(const QString &id);

}  // namespace machine
