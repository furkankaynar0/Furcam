#pragma once
// Modelleme'nin hazır parçaları: standart kalıp elemanları (ölçü tabloları ve kesitleri) ve düz dişli profili. Katıyı SolidModel kurar.
#include <QPointF>
#include <QString>
#include <vector>

namespace moldparts {

enum Kind { Pillar, Bush, Ejector, Bolt, Dowel, KindCount };
QString kindName(Kind k);
QString standard(Kind k);

struct Size {
    QString name;
    double d = 0;         // kolonun kayan çapı / burcun iç çapı / pim / cıvata anma çapı
    double fit = 0;       // plakaya oturan çap (kolon, burç)
    double head = 0;      // baş çapı
    double headH = 0;     // baş yüksekliği
};
const std::vector<Size> &sizes(Kind k);

struct Spec {
    Kind kind = Pillar;
    Size s;
    double plate = 40;    // kolon, burç, cıvata: üst plakanın kalınlığı
    double length = 60;   // kolonun plakadan çıkan boyu / cıvatanın, pimin boyu
    double seal = 20;     // itici: maça tarafında tam çapında kalan delik boyu
    double play = 0.5;    // itici: deliğin gerisindeki boşluk (çapta)
    double depth = 0;     // itici: bloğun o yerdeki kalınlığı
    double away = 0;      // itici: başın bloktan uzaklığı
};
// Yarım kesit: x yarıçap, y yüzeyden içeri derinlik (eksi: yüzeyin dışında). Eksende kapanır.
struct Shape {
    std::vector<QPointF> body, hole;
    double bore = 0;                       // burç: iç delik
    double hex = 0, hexTop = 0, hexT = 0;  // cıvata: altıgen anahtar ağzı, başladığı derinlik, derinliği
    QString error;
    QString fit;                           // delik toleransı notu
};
Shape shape(const Spec &s);

}  // namespace moldparts

namespace gear {

struct Spec {
    double module = 2;
    int teeth = 24;
    double angle = 20;     // kavrama açısı
    double shift = 0;      // profil kaydırma (modülün katı)
    double play = 0;       // bölüm dairesinde dişin inceltilmesi (mm)
    bool inner = false;    // iç dişli boşluğu: kesmek için; diş dibi ve ucu yer değiştirir
};
// Kapalı dış çizgi; parçalar uç uca. curve boşsa from-to arası merkezi sıfırda yay
struct Seg {
    std::vector<QPointF> pts;   // ilk ve son nokta uçlar
    bool arc = false;           // merkezi (0, 0) olan yay (diş ucu, diş dibi)
};
struct Outline {
    std::vector<Seg> segs;
    double tip = 0, root = 0, pitch = 0, base = 0;  // çaplar
    bool undercut = false;                          // diş dibi oyulması
    int span = 0;                                   // diş üstü ölçüsü: diş sayısı ve değeri
    double w = 0;
    QString error;
};
Outline outline(const Spec &s);
// Çizgiyi verilen sapmayla yaylara ayırır: (nokta, sonraki noktaya bulge)
std::vector<std::pair<QPointF, double>> bulges(const std::vector<Seg> &segs, double tol);
// Dişli, delik ve kama kanalı: Tel Erozyon için kapalı LWPOLYLINE'lar
bool writeDxf(const QString &path, const Outline &o, double phaseDeg, double bore, double keyW, double keyT, QString *error);
// Delik ve kama kanalı çizgisi: keyW 0 ise yalnız daire. Kama +Y'de; keyT delikten derinlik
std::vector<std::pair<QPointF, double>> boreOutline(double bore, double keyW, double keyT);

}  // namespace gear
