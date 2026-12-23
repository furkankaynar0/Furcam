#pragma once
// Dosya önizleme resmi: parçanın 3D görüntüsü ve üzerindeki takım yolları (ekran kartı gerekmez, yazılımla çizilir).
//   .fcam / .tcam: parça + işlemler, .step / .iges / .stl: yalnız parça, .dxf: çizim
#include <QImage>
#include <QString>
#include <QVector3D>

#include <functional>

class Mesh;
struct Bounds;

namespace thumb {
// size: kare resmin kenarı (piksel). Zemin saydam. Çizilecek bir şey yoksa boş resim döner.
QImage forFile(const QString &path, int size, QString *error = nullptr);
// Komut satırı: FurCam --onizleme <dosya> <çıktı> <boyut>. Çıktı .png ise saydam zeminli PNG; değilse Windows
// önizleme DLL'inin okuduğu ham biçim (açık zeminli kart, "FCTH" + genişlik + yükseklik + BGRA). Çıkış kodu döner.
int runCommand(const QString &in, const QString &out, int size);
// Kağıda basılacak parça resmi (saydam zemin). azimuth / elevation derece; elevation 90: üstten, X sağa.
// include: resme sığması gereken kutu (kütük). map: model noktasının resimdeki yeri
struct Picture {
    QImage image;
    std::function<QPointF(const QVector3D &)> map;
};
Picture part(const Mesh &mesh, const Bounds &include, double azimuth, double elevation, int size);
}  // namespace thumb
