#pragma once
// Tel erozyon: çizimde tıklayarak seçme (şekil, giriş deliği, giriş yeri) ve sıfır noktası penceresi.
#include "WireEdm.h"

#include <QDialog>
#include <functional>
#include <map>
#include <set>

class QComboBox;
class QDoubleSpinBox;
class QLabel;

namespace wireui {

// Noktaya kenarı near'dan yakın kontur, yoksa noktayı içine alan en küçük kontur; -1 yok
int contourAt(const Drawing2D &d, const std::vector<int> &among, QPointF w, double near);

// Ana ekranda tıklanan yerin oturduğu nokta. bad doluysa orası olmaz, nedeni yazar
struct Snap {
    QPointF at;
    QString what, bad;
    double dia = 0;  // oturduğu deliğin çapı
};
Snap snapStart(const Drawing2D &d, int item, wire::CutKind kind, QPointF w, double tol);                 // giriş deliği: çizimdeki daire, yoksa boş yer
Snap snapEntry(const Drawing2D &d, int item, wire::CutKind kind, QPointF start, QPointF w, double tol);  // parçaya girilen yer: konturun üstünde
std::vector<QPointF> placedUpper(const Drawing2D &d, int up, int low);  // 4 eksen: tıklanan üst şekil, altın üstünde

// Programın sıfır noktası (X0 Y0): çizimden köşe / merkez / orta, dokuz nokta ya da elle X Y
class ZeroDialog : public QDialog {
public:
    // own: çizimin kendi sıfırının şimdiki yeri
    ZeroDialog(const Drawing2D &d, const std::vector<int> &selected, QPointF own, QWidget *parent);
    QPointF zero() const;       // yeni sıfırın şimdiki koordinatı
    void setZero(QPointF p);
    void setCorner(int column, int row);  // 0..2 soldan sağa, 0..2 üstten alta
    bool clickAt(QPointF w, double tol);  // yakındaki noktaya oturur

private:
    class Preview;
    const Drawing2D &m_d;
    QComboBox *m_ref;
    QDoubleSpinBox *m_x, *m_y;
    QLabel *m_info;
    Preview *m_preview;
};

}  // namespace wireui
