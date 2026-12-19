#pragma once
#include "Operations.h"

#include <QPointF>
#include <QVector3D>

// Takım yolunu dönüştürme (EdgeCAM "İşlemeyi Taşı / Döndür / Aynala"):
// hesaplanan yol kopyalanıp taşınır, merkez etrafında döndürülür ya da bir çizgiye göre aynalanır.
// Kopyalar arasında takım güvenli yüksekliğe çıkıp hızlı geçer. Delik çevrimlerinde delik noktaları dönüşür.
namespace pathxf {

// k. kopyanın dönüşümü (k = 0 asıl yol)
QVector3D mapPoint(const OpParams &p, int k, const QVector3D &v);

// op.p.xfMode != 0 ise op.path'i dönüştürür. clearZ: kopyalar arası geçiş yüksekliği (model Z)
void apply(Operation &op, double clearZ);

}  // namespace pathxf
