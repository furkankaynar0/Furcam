#pragma once
#include "Operations.h"
#include "Tool.h"

#include <QString>
#include <QVector3D>
#include <vector>

// Mitsubishi M80 (Wellon VMC 1160) için G-code üretici.
// Koordinatlar G54 iş parçası sıfırına göre yazılır (model koordinatı - G54 noktası).
struct PostOptions {
    int programNumber = 1;           // O numarası
    QString programName = QStringLiteral("FURCAM");
    QVector3D workOrigin;            // G54 sıfırının model koordinatındaki yeri
    int maxRpm = 8000;               // Makine iş mili devir sınırı
    bool synchronousTap = true;      // Kılavuzda senkron çevrim (,R1)
    int decimals = 3;
    double tolerance = 0.01;         // mm; sık noktaları birleştirme toleransı (0 = kapalı, her nokta yazılır)
    bool arcs = true;                // Yaya oturan noktaları G2/G3 olarak yaz
};

// Tüm işlemleri sırayla tek bir programa çevirir. Hata/uyarılar warnings'e eklenir.
QString postMitsubishiM80(const std::vector<const Operation *> &ops, const ToolLibrary &tools, const PostOptions &opt,
                          QStringList *warnings = nullptr);
