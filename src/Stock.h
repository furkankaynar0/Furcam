#pragma once
#include "Mesh.h"
#include <QByteArray>
#include <QPointF>
#include <QString>
#include <QStringList>
#include <memory>

// İş parçası sıfır noktası (G54) konumu
enum class OriginMode {
    TopCenter,       // Ham parçanın üst yüzeyi, XY merkez
    TopFrontLeft,    // Üst yüzey, X min / Y min köşesi
    TopBackLeft,     // Üst yüzey, X min / Y max köşesi
    BottomCenter,    // Alt yüzey, XY merkez
};

QStringList originModeNames();

// Wellon VMC 1160 eksen strokları (mm). Makine kataloğuna göre doğrulanmalıdır.
struct MachineLimits {
    QString name = QStringLiteral("Wellon VMC 1160 (Mitsubishi M80)");
    double travelX = 1100.0;
    double travelY = 600.0;
    double travelZ = 600.0;
    // Süre tahmini için hareket değerleri (katalogla doğrulanmalı)
    double rapidXY = 24000.0;     // Hızlı hareket X/Y (mm/dk)
    double rapidZ = 20000.0;      // Hızlı hareket Z (mm/dk)
    double accel = 1500.0;        // Kesme hareketlerinde etkin ivme (mm/sn²)
    double toolChangeSec = 6.0;   // Takım değişimi (sn)
    double timeFactor = 1.0;      // tezgahta ölçülen sürelerden gelen düzeltme (CycleTime)
};

// Blok ham parça: modelin sınır kutusu + her yönde pay
struct Stock {
    double offsetXY = 2.0;   // X ve Y'de her yana pay
    double offsetTop = 1.0;  // Üstte pay
    double offsetBottom = 0.0;
    OriginMode origin = OriginMode::TopCenter;

    // Sıfırlama ızgarası (Ayar paneli): X/Y: 0 = min, 1 = orta, 2 = max; Z: 0 = alt, 1 = orta, 2 = üst
    bool useGrid = false;
    int gridX = 1, gridY = 1, gridZ = 2;
    bool useCustom = false;       // "Nokta seç" ile elle seçilmiş sıfır
    QVector3D customPoint;
    bool refPart = false;  // true: sıfır parçaya göre, false: kütüğe (ham parçaya) göre

    // Elle konumlandırılmış kütük (Taşı / Döndür ile parçadan bağımsız hareket ettirilmişse)
    bool manual = false;
    Bounds manualBox;

    // Gerçek kütük (döküm, kaba kesilmiş parça, önceki bağlamadan kalan): kapalı ağ, model koordinatında. Varsa kutu
    // bu ağın sınırlarıdır (manual), şekil / çap kullanılmaz. Projede ayrıca saklanır (ProjectIO)
    std::shared_ptr<const Mesh> body;
    QString bodyName;     // dosya adı ya da bağlama adı
    QByteArray bodyKey;   // önceki bağlamadan geldiyse o bağlamanın takım yolları (pathsKey); dosyadan geldiyse boş
    void setBody(std::shared_ptr<const Mesh> m, const QString &name, const QByteArray &key = {});
    void clearBody();
    void transformBody(const QMatrix4x4 &m);  // kütük taşınır / döner: kutu da güncellenir

    // Kütük şekli: 0 dörtgen (blok), 1 silindir (ekseni Z, parçanın XY merkezinde)
    int shape = 0;
    double diameter = 0;  // Silindir çapı; 0 = otomatik (parçanın köşegeni + 2 x XY payı)
    double innerDiameter = 0;  // Boru: silindirin iç çapı (0 = dolu silindir)

    // 4. eksen (A, X ekseni etrafında döner tabla): eksen çizgisi Y, Z (model); otomatik = kütük merkezi
    bool rotary = false;
    bool rotAuto = true;
    double rotY = 0, rotZ = 0;
    bool rotaryCenter(const Bounds &model, double &y, double &z) const;

    Bounds box(const Bounds &model) const;
    // Silindir kütükse true; c = eksen (XY), r = yarıçap (box() kutusunun içine oturur)
    bool cylinder(const Bounds &model, QPointF &c, double &r) const;
    // G54 sıfır noktasının model koordinatlarındaki yeri
    QVector3D originPoint(const Bounds &model) const;
    // Ham parça makine stroğuna sığıyor mu? Sığmıyorsa açıklama döner, sığıyorsa boş string.
    QString checkFits(const Bounds &model, const MachineLimits &m) const;
};
