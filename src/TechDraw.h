#pragma once
// Modelden teknik resim: ön, üst, soldan görünüş (birinci açı / ISO), kesit, perspektif; ölçüler, delik çizelgesi, antet. PDF ve DXF.
#include "SolidModel.h"

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <vector>

class QPainter;

namespace techdraw {

enum View { Front, Top, Left, Iso, ViewCount };
enum Layer { Visible, Smooth, Hidden, Center, Hatch, DimL, Frame, LayerCount };

// Kağıt (mm, y yukarı) ya da görünüş (parça mm) düzleminde bir çizgi
struct Item {
    enum Type { Line, Arc, Poly, Text, Fill } type = Line;
    Layer layer = Visible;
    std::vector<QPointF> pts;           // Line 2, Poly / Fill çok, Text 1 (yazının alt kenarı)
    QPointF c;                          // Arc
    double r = 0, a0 = 0, sweep = 0;    // derece, saat yönünün tersi; 360 tam daire
    QString text;
    double h = 0, angle = 0;            // yazı yüksekliği, dönüşü
    int align = 0;                      // 0 sol, 1 orta, 2 sağ
    bool bold = false;
};

struct Hole {
    QPointF at;                         // görünüş düzleminde
    std::vector<std::pair<double, double>> steps;  // çap, derinlik (geniş olan önce); boydan boyada son derinlik 0
    bool through = false, back = false; // back: yalnız arka taraftan açık
    QString text() const;
};
// Parçadan çıkarılan, kağıttan bağımsız veri (yavaş kısım; bir kez hesaplanır)
struct ViewData {
    std::vector<Item> items;
    QRectF box;
    std::vector<Hole> holes;
    std::vector<double> ends;           // deliklerin dip / kademe yüksekliği (bakış yönünde): yandan ayrıca ölçülmez
    std::vector<double> xs, ys;         // eksenlere dik düz yüzeylerin yerleri (en büyükler)
    struct Round { double r; int n; QPointF at, dir; bool full = false; };
    std::vector<Round> rounds;          // görünüşe dik köşe radyusları; full: göbek çapı
};
struct Views {
    ViewData v[ViewCount], section;
    double kg = 0;
    bool ok = false;
    QString error;
};

struct Options {
    int paper = 0;                      // 0 A4, 1 A3, 2 A2, 3 A1 (yatay)
    double scale = 0;                   // 0 kendiliğinden
    bool front = true, top = true, left = true, iso = true, hidden = true, dims = true;
    int section = 0;                    // 0 yok, 1 Y'ye dik (önden), 2 X'e dik (soldan), 3 Z'ye dik (üstten)
    double at = 0;                      // kesitin yeri
    QString part, material = QStringLiteral("Çelik"), drawer, date, note = QStringLiteral("Genel tolerans ISO 2768-m");
};

struct Sheet {
    QSizeF size;                        // mm
    double scale = 1;                   // kağıt / parça
    std::vector<Item> items;
    QStringList notes;                  // sığmayan, atlanan şeyler
};

// density g/cm3
Views project(const SolidModel &m, const Options &o, double density = 7.85);
Sheet compose(const Views &v, const Options &o);
void paint(QPainter &p, const Sheet &s);   // birimi mm, sol üst köşesi 0,0 olan çizim alanına
bool writePdf(const Sheet &s, const QString &path, const QString &title);
// Parça gerçek ölçüsünde (kağıt büyütülür); katmanlar ayrı
bool writeDxf(const Sheet &s, const QString &path);
QString scaleText(double s);

}  // namespace techdraw
