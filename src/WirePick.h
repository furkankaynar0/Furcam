#pragma once
// Tel erozyon: konturları kendiliğinden bulma, 3B parçada tıklayarak seçme, iki şekilden 4 eksen ve kesim şablonu pencereleri.
#include "WireEdm.h"

#include <QDialog>
#include <functional>
#include <map>
#include <set>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QSpinBox;
class Viewer;

namespace wireui {

struct AutoFeatures {
    std::vector<int> die, punch;        // kesilecek konturlar
    std::map<int, QPointF> starts;      // çizimdeki küçük daireler: konturun başlangıç deliği
    double dia = 0;
    std::vector<int> border;            // plaka sınırı: kesilmez
    QString text() const;
};
AutoFeatures findFeatures(const Drawing2D &d, double startMax = 1.0);  // startMax: plakası çizilmemiş matriste giriş deliği sınırı
// Noktaya kenarı near'dan yakın kontur, yoksa noktayı içine alan en küçük kontur; -1 yok
int contourAt(const Drawing2D &d, const std::vector<int> &among, QPointF w, double near);

// Parça 3B durur, kontura tıklayınca kesilecekler arasına girer / çıkar
class PickDialog : public QDialog {
public:
    PickDialog(const Drawing2D &d, const std::vector<int> &selected, double height, QWidget *parent);
    std::vector<int> selected() const { return {m_sel.begin(), m_sel.end()}; }
    void toggle(int item);
    void autoFind();
    bool found() const { return m_found; }  // "Otomatik bul" kullanıldı: tür ve delikler de uygulanır
    void clickAt(QPointF w) { if (const int i = contourAt(m_d, m_all, w, m_near); i >= 0) toggle(i); }

private:
    void refresh();
    const Drawing2D &m_d;
    std::vector<int> m_all, m_cavity;
    std::set<int> m_sel;
    double m_h, m_near = 1;
    bool m_found = false;
    Viewer *m_view;
    QLabel *m_info;
};

// Alt kontura başka bir şekli üst profil yapar
class UpperDialog : public QDialog {
public:
    UpperDialog(const Drawing2D &d, int item, const wire::Settings &s, QWidget *parent);
    // Üst profil (boş: kaldırıldı) ve eşleme kayması
    std::vector<QPointF> upper() const;
    int shift() const;
    void addShapes(const Drawing2D &d, const QString &from);  // başka dosyanın kapalı konturları
    void choose(int row);
    void setCentred(bool on);

private:
    class Preview;
    friend class PairDialog;
    void refresh();
    const Polyline2D m_low;
    wire::Settings m_s;
    std::vector<Polyline2D> m_shapes;
    QComboBox *m_shape, *m_place;
    QSpinBox *m_shift;
    QLabel *m_info;
    Preview *m_preview;
};

// Tek çizimden 4 eksen: önce üstteki, sonra alttaki şekle tıklanır, kalınlık yazılır; U V yolu kendiliğinden hesaplanır.
// Üst şekil istenirse başka dosyadan da alınır.
class PairDialog : public QDialog {
public:
    PairDialog(const Drawing2D &open, const wire::Settings &s, QWidget *parent);  // open: açık çizim (boş olabilir)
    void openFile(const Drawing2D &d, const QString &path);    // çizimi değiştirir
    void addUpper(const Drawing2D &d, const QString &path);    // üst şekil başka dosyada
    void clickItem(int item);                                  // ilki üst, ikincisi alt; sonraki yeniden başlar
    void swapSides();
    void setHeight(double mm);
    bool ready() const { return m_ready; }
    const Drawing2D &drawing() const { return m_d; }
    QString path() const { return m_path; }                    // boş: açık çizim
    int lowItem() const { return m_low; }
    int upperItem() const { return m_up; }                     // bu çizimde değilse -1
    std::vector<QPointF> upper() const;
    int shift() const;
    double height() const;
    int kind() const;                                          // 0 dişi, 1 erkek
    double angle() const { return m_angle; }

private:
    class View;
    void refresh();
    void fill();
    void place();
    bool load(const QString &title, Drawing2D &d, QString &path);
    Drawing2D m_d;
    QString m_path;
    Polyline2D m_other;                    // başka dosyadaki üst şekil
    bool m_useOther = false;
    int m_up = -1, m_low = -1, m_hits = 0;
    wire::Settings m_s;
    std::vector<int> m_items;              // listelerin sırası
    QComboBox *m_upBox, *m_lowBox, *m_place, *m_kind;
    class QDoubleSpinBox *m_height;
    QSpinBox *m_shift;
    QLabel *m_info;
    class QPushButton *m_ok;
    View *m_view;
    bool m_ready = false, m_filling = false;
    double m_angle = 0;
};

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

// Kesim şablonları: isimle saklanan kesim ayarları
class TemplateDialog : public QDialog {
public:
    TemplateDialog(const QJsonObject &now, QWidget *parent);
    QJsonObject chosen() const { return m_chosen; }  // boş: uygulanmadı
    static QJsonObject strip(QJsonObject state);      // yalnız işe bağlı olmayan ayarlar

private:
    void fill(const QString &select = {});
    QJsonObject m_now, m_chosen;
    QListWidget *m_list;
};

}  // namespace wireui
