#pragma once
#include "Mesh.h"
#include <QString>
#include <vector>

// STEP (.step/.stp) ve IGES (.igs/.iges) katı/yüzey modellerini üçgen ağa çevirir (OpenCASCADE).
// Bu derlemede OpenCASCADE yoksa cadImportAvailable() false döner.
namespace cadimport {
bool available();
bool isCadFile(const QString &path);  // uzantı step/stp/igs/iges mi
// Gerçek (üçgensiz) geometriden yakalama noktası: kind 0 uç, 1 orta, 2 merkez, 3 çeyrek (SnapPoint::Kind ile aynı)
struct CadPoint {
    QVector3D p;
    int kind = 0;
};
// tolerance: kiriş sapması (mm); açı sapması 0.25 rad. Model mm biriminde döner.
// points verilirse kenar uçları, ortaları, yay/daire merkezleri ve çeyrekleri tam değerleriyle doldurulur.
bool load(const QString &path, Mesh &out, double tolerance = 0.02, QString *error = nullptr, std::vector<CadPoint> *points = nullptr);
// Asıl yüzey verisini STEP olarak yazar: kaynak STEP ise aynen, IGES ise STEP'e çevrilerek.
// data: açılan dosyanın baytları, suffix: kaynak uzantısı (step/stp/igs/iges).
// C ekseni freze deneme parçası (altıgen, alın cebi, kama kanalı, radyal delik) STEP olarak yazar
bool makeCAxisTestPart(const QString &path, QString *error = nullptr);
bool saveAsStep(const QByteArray &data, const QString &suffix, const QString &outPath, QString *error = nullptr);
}
