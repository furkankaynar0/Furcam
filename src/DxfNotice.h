#pragma once
// DXF açılınca: birim mm değilse sorar, okunamayan şekil varsa söyler
#include "Geometry2D.h"

class QWidget;

namespace dxfnotice {
QString skippedText(const DxfReport &r);  // boş: her şey okundu
// "Olduğu gibi bırak" seçilirse çizim dosyadaki sayılara geri ölçeklenir
void show(QWidget *parent, Drawing2D &d, const DxfReport &r);
}  // namespace dxfnotice
