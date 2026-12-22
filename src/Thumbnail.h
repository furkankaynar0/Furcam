#pragma once
// Dosya önizleme resmi: parçanın 3D görüntüsü ve üzerindeki takım yolları (ekran kartı gerekmez, yazılımla çizilir).
//   .fcam / .tcam: parça + işlemler, .step / .iges / .stl: yalnız parça, .dxf: çizim
#include <QImage>
#include <QString>

namespace thumb {
// size: kare resmin kenarı (piksel). Zemin saydam. Çizilecek bir şey yoksa boş resim döner.
QImage forFile(const QString &path, int size, QString *error = nullptr);
}  // namespace thumb
