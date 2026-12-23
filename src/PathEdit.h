#pragma once
#include "Operations.h"

#include <QByteArray>
#include <QString>
#include <vector>

// Hesaplanmış takım yolunu elle düzeltme: paso silme, bölme, kutuyla kırpma, geçiş yüksekliği, ilerleme.
// Paso = iki hızlı hareket arasında kesintisiz ilerlemeyle gidilen parça. Düzeltmeler işlemin ayarlarıyla birlikte saklanır
// ve yol aynı çıktıkça yeniden hesapta tekrar uygulanır; yol değişmişse uygulanmaz, uyarı verilir.
namespace pathedit {
struct Pass {
    size_t from = 0, to = 0;  // moves[from..to] ilerleme hareketleri; başlangıç noktası moves[from - 1]
    double length = 0, zMin = 0, zMax = 0;
};
std::vector<Pass> passes(const Toolpath &tp);

struct Edit {
    enum Kind { Delete, Split, Crop, Retract, Feed };
    Kind kind = Delete;
    std::vector<int> passes;  // o anki yoldaki paso sıraları; boş = hepsi
    // Split: move = bölünecek hareket, v[0] = hareket üzerindeki yer (0..1)
    // Crop: v = x0 x1 y0 y1 z0 z1, keepInside, enterZ. Retract: v[0] = geçiş Z'si. Feed: v[0] = yüzde
    int move = -1;
    double v[6] = {0, 0, 0, 0, 0, 0};
    double enterZ = 0;        // bölünen yerin üstünde hızlı inişin durduğu Z (kütük üstü)
    bool keepInside = true;
    double reach = 0;         // takım çapı: silinen yerin bu kadar yakınına sonradan hızlı inilmez
};

// Düzeltilebilir mi? Değilse nedeni
QString blocked(const Operation &op);
// Yola tek düzeltme uygular; değişen bir şey yoksa false
bool apply(Toolpath &tp, const Edit &e);

QByteArray key(const Toolpath &tp);                         // hesaplanan yolun parmak izi
QString toText(const std::vector<Edit> &list, const QByteArray &key);
std::vector<Edit> fromText(const QString &text, QByteArray *key = nullptr);
// computeOperation sonunda: saklanan düzeltmeleri uygular ya da uyarı ekler
void reapply(Operation &op);

// Işına (o, yön d) en yakın ilerleme hareketi: maxDist'ten uzaksa -1
struct Hit { int pass = -1, move = -1; double t = 0; QVector3D p; };
Hit pick(const Toolpath &tp, const QVector3D &o, const QVector3D &d, double maxDist);
}  // namespace pathedit
