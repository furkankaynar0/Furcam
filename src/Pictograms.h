#pragma once
#include <QIcon>
#include <QPixmap>

// Programın kendi çizdiği resimler: strateji simgeleri ve pencerelerdeki açıklayıcı görseller.
enum class Pic {
    Facing, Contour, Pocket, Drill, GunDrill, Thread, ZRough, Adaptive, PlungeRough, RestRough, ZConst, Floor, Parallel,
    Scallop, Corner, Spring, Chamfer, Slot, Engrave, Text, ProjCurve, ProjBoundary, ProjFlow, ProjCircular, IsoLines,
    FiveAxis, Additive, RotRough, RotFinish, RotIndex, RotWrap, Trochoidal, Undercut, RotPocket
};

QIcon strategyIcon(Pic kind, int size = 32);

// Unsur Bul pencereleri için: sol resim parça, sağ resim bulunan unsurlar
enum class FeatureView { AllPart, Pocket, Island, OpenPocket, Flat, Wall, Holes };
QPixmap featurePart(int w, int h);                    // Mavi blok: cep, ada, delikler
QPixmap featureFound(FeatureView v, int w, int h);    // Tel kafes + vurgulanan unsur(lar)
QPixmap pictoZero(int w, int h);                      // G54 sıfırlama
QPixmap pictoMove(int w, int h);                      // Taşı
QPixmap pictoRotate(int w, int h);                    // Döndür
QPixmap pictoArrow(int w, int h);                     // Kırmızı ok
