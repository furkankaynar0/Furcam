#pragma once
#include "Operations.h"
#include "PostTemplate.h"
#include "Tool.h"

#include <QString>
#include <QVector3D>
#include <vector>

// Mitsubishi M80 (Wellon VMC 1160) için G-code üretici.
// Koordinatlar G54 iş parçası sıfırına göre yazılır (model koordinatı - G54 noktası).
// Bağlama (setup): kendi iş sıfırı (G54...G59) ve döner ekseni
struct PostSetup {
    int wcs = 54;
    QString name;
    QVector3D origin;
    bool aAxis = false;
    double aY = 0, aZ = 0;
    // Tablada aynı parçadan birden çok (PartLayout): her parçaya geçiş kodu, sonda dönüş kodu; clearZ parçalar arası
    // geçiş yüksekliği (model Z). Boş ya da tek: normal yazılır
    std::vector<QString> copies;
    QString copyRestore, copyNote;
    double clearZ = 0;
};

struct PostOptions {
    PostTemplate tpl;                // program başı / takım değişimi / son satırları
    int programNumber = 1;           // O numarası
    int wcs = 54;                    // İş sıfırı (G54...G59)
    // Birden çok bağlama tek programda: arada takım yukarı, tabla öne, M00 (parça çevrilir). setupOf: ops ile aynı boyda
    std::vector<PostSetup> setups;
    PostSetup single;                // tek bağlamada yalnız copies / copyRestore / copyNote / clearZ kullanılır
    std::vector<int> setupOf;
    QString startNote;               // işlemden başlatılan program: başa yazılan uyarı (boş: tam program)
    QString programName = QStringLiteral("FURCAM");
    QVector3D workOrigin;            // G54 sıfırının model koordinatındaki yeri
    int maxRpm = 12000;              // Makine iş mili devir sınırı
    bool synchronousTap = true;      // Kılavuzda senkron çevrim (,R1)
    int decimals = 3;
    double tolerance = 0.01;         // mm; sık noktaları birleştirme toleransı (0 = kapalı, her nokta yazılır)
    bool arcs = true;
    QString shopName;                // Program başında yorum olarak yazılan firma / atölye adı (boşsa yazılmaz)
    double cycleMinutes = -1;        // Tahmini çevrim süresi (dk), <0 ise yazılmaz
    bool toolPrestage = true;        // M06'dan sonra sıradaki takımı T ile hazırla
    bool aAxis = false;              // 4. eksen döner tabla (A, X etrafında)
    double aY = 0, aZ = 0;           // A ekseni çizgisi (model Y, Z); G54 Y/Z burada olmalı
    // 4. eksen fren (kelepçe): endeksli işlemde A konumlanınca sıkılır, sürekli A'dan / dönmeden önce bırakılır
    bool aClamp = false;
    QString aClampCode = QStringLiteral("M10"), aUnclampCode = QStringLiteral("M11");
    bool inverseTime = false;        // Sürekli A hareketlerinde G93 ters zaman ilerlemesi (F = 1/dk); kapalıysa G94 düzeltilmiş F
    bool highSpeed = false;          // Yüksek hızlı işleme modu (G5 P10000 ... G5 P0), makinede opsiyon olmalı                // Yaya oturan noktaları G2/G3 olarak yaz
};

// Tüm işlemleri sırayla tek bir programa çevirir. Hata/uyarılar warnings'e eklenir.
QString postMitsubishiM80(const std::vector<const Operation *> &ops, const ToolLibrary &tools, const PostOptions &opt,
                          QStringList *warnings = nullptr);

// İşlemin programdaki başlık satırı, ör. (CEP KABA - CEP FREZELEME)
QString ncOpHeader(const Operation &op);
