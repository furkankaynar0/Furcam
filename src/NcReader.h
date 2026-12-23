#pragma once
// NC kod okuyucu: yazılmış / elle değiştirilmiş / eski bir programı satır satır yürütür, takım hareketlerini ve şüpheli yerleri çıkarır.
// Freze (Mitsubishi M80), torna (Fanuc 0i-TF, G kod sistemi A) ve tel erozyon (Sodick, Mitsubishi FX30) kodlarını tanır.
#include "Mesh.h"

#include <QString>
#include <QStringList>
#include <QVector2D>
#include <vector>

namespace nc {

enum class Dialect { Mill, Lathe, Wire };

struct Step {
    enum Type { Rapid, Feed, Thread } type = Feed;
    int line = 0;          // 0'dan
    // Freze: G54'e göre X Y Z. Torna: x = Z, y = 0, z = yarıçap (C ekseninde parça üzerindeki yer). Tel: X Y 0
    QVector3D from, to;
    float a = 0;           // Freze: A açısı (hareket sonunda). Torna: C açısı
    float a0 = 0;          // hareket başındaki açı
    QVector2D uvFrom, uvTo;// Tel: üst kılavuz farkı (U V)
    int tool = 0;          // T numarası (torna: istasyon)
    float seconds = 0;
    bool live = false;     // torna: tahrikli takım / C ekseni
    int loop = 0;          // WHILE kaçıncı tur (0: döngü dışı ya da ilk tur)
};

struct Issue {
    enum Level { Info, Warning, Error } level = Warning;
    int line = -1;
    QString text;
};

struct ToolUse {
    int number = 0;
    int line = 0;          // çağrıldığı satır
    QString comment;       // T satırındaki açıklama
    size_t firstStep = 0, lastStep = 0;  // [first, last)
};

struct Options {
    double rapid = 24000;        // mm/dk
    int maxRpm = 12000;
    double toolChangeSec = 6;
    double chord = 0.01;         // yay kirişi
    std::vector<int> knownTools; // programdaki takımlar; boş değilse listede olmayan T uyarılır
};

// Program başındaki takım satırı: (T1 D10 R0 - AD)
struct ToolDef {
    int number = 0;
    double diameter = 0, corner = 0;
    QString name;
};

struct Program {
    Dialect dialect = Dialect::Mill;
    std::vector<Step> steps;
    std::vector<Issue> issues;
    std::vector<ToolUse> tools;
    std::vector<ToolDef> toolDefs;
    Bounds cutBounds;            // yalnız kesme hareketleri
    double seconds = 0, feedLength = 0, rapidLength = 0;
    int lines = 0;
    bool truncated = false;      // çok uzun / sonsuz döngü: okuma kesildi
    int count(Issue::Level l) const;
    // Bu satırın son hareketi; satırda hareket yoksa ondan önceki. Yoksa -1
    int stepAtLine(int line) const;
};

Program read(const QString &code, Dialect d, const Options &opt = {});

}  // namespace nc
