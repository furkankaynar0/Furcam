#pragma once
// Tel erozyon: kontura özel ayar penceresi, kontur listesi, paso sırası, zaman çizelgesi ve başlangıç delikleri.
#include "WireEdm.h"

#include <QDialog>
#include <QTreeWidget>
#include <QWidget>
#include <functional>
#include <map>
#include <set>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QTableWidget;

namespace wireui {

// Kısa adlar: M matris, D delik, Z dış kontur (zımba), A açık çizgi
std::vector<QString> contourNames(const Drawing2D &d);
// Ölçü: "50.00 × 40.00", "Ø8.00"
QString contourSize(const Polyline2D &p);
// Kesim türüne göre renk (önizleme, liste, zaman çizelgesi)
QColor contourColor(const Polyline2D &p, const wire::ContourSettings &s);
// Aynı tür ve aynı ölçüdeki konturlar (kendisi dahil)
std::vector<int> similar(const Drawing2D &d, int item, const std::vector<int> &among);
QString minutesText(double min);

// Bir ya da birkaç konturun kesim ayarı
class ContourDialog : public QDialog {
public:
    ContourDialog(const Drawing2D &d, std::vector<int> items, const wire::Settings &program, const std::vector<wire::Recipe> &db, const QString &table, bool hasOwn, QWidget *parent);
    wire::ContourSettings value() const;
    // Hangi düğmeyle kapandı
    enum Result { Cancel = 0, Apply = 1, ApplySimilar = 2, UseProgram = 3 };

private:
    void fillPasses();
    void readPasses();
    void refresh();
    void fillDb(int level);
    void applyRecipe();

    const Polyline2D m_shape;
    wire::Settings m_s;  // programın ayarı + düzenlenen kontur ayarı
    const std::vector<wire::Recipe> &m_db;
    QString m_table;
    QComboBox *m_kind, *m_dir, *m_leadType, *m_axes, *m_landSide;
    QDoubleSpinBox *m_lead, *m_angle, *m_leadR, *m_tabLen, *m_taper, *m_land, *m_landGap, *m_tp, *m_noCoreDia;
    QCheckBox *m_tabs, *m_alt, *m_core, *m_noCore;
    QTableWidget *m_table2;
    QComboBox *m_mat = nullptr, *m_wire = nullptr, *m_thick = nullptr, *m_head = nullptr, *m_recipe = nullptr;
    QWidget *m_angleRow = nullptr;
    bool m_loading = false;
};

// Konturlar ve pasoları
class ContourTree : public QTreeWidget {
public:
    explicit ContourTree(QWidget *parent = nullptr);
    void fill(const Drawing2D &d, const std::vector<int> &items, const wire::Settings &s);
    void selectItem(int item);
    std::vector<int> selected() const;
    std::function<void(std::vector<int>)> onOpen;    // çift tık
    std::function<void(std::vector<int>)> onSelect;

private:
    std::vector<int> itemsOf(const QTreeWidgetItem *it) const;
    bool m_filling = false;
};

// Paso sırası: aşamalar ve sürüklenen satırlar
class OrderPanel : public QWidget {
public:
    explicit OrderPanel(QWidget *parent = nullptr);
    void fill(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const wire::Settings &s, const wire::Program &pr);
    std::function<void(int phase, std::vector<int> items)> onOrder;
    std::function<void(int item)> onSelect;

private:
    QLabel *m_head[3];
    QListWidget *m_list[3];
    bool m_filling = false;
};

// Aşamaların süresi, soldan sağa
class Timeline : public QWidget {
public:
    explicit Timeline(QWidget *parent = nullptr);
    void set(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const wire::Settings &s, const wire::Program &pr);

protected:
    void paintEvent(QPaintEvent *) override;
    bool event(QEvent *e) override;

private:
    struct Part { QString text, tip; double min = 0; QColor color; };
    std::vector<Part> m_parts;
    QString m_title;
    std::vector<QRectF> m_rects;
};

// Başlangıç delikleri: yer, çap, çizimden tanıma, liste / DXF çıktısı
class HolesDialog : public QDialog {
public:
    HolesDialog(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const std::map<int, QPointF> &starts, double dia, QWidget *parent);
    std::map<int, QPointF> starts() const { return m_starts; }
    double diameter() const;

private:
    void fill();
    void detect();
    void save();
    const Drawing2D &m_d;
    std::vector<wire::Cut> m_cuts;
    std::map<int, QPointF> m_starts;
    std::vector<QString> m_names;
    QTableWidget *m_table;
    QDoubleSpinBox *m_dia;
    QLabel *m_note;
    bool m_filling = false;
};
// Kesilen iç konturun içindeki küçük daire: tel deliği (çizim elemanı -> merkez), çapı dia'ya
// Çizimdeki küçük daireler (çapı maxDia'ya kadar): içinde tek küçük daire olan matrisin, yanında küçük
// daire olan zımbanın giriş deliği. circles kesilmez.
struct DrawnStarts {
    std::map<int, QPointF> starts;
    std::set<int> circles;
    double dia = 0;
    int crowded = 0;  // içinde birden çok küçük daire olan kesilen konturlar: hangisi olduğu bilinmez, delikler kesilir
};
DrawnStarts drawnStarts(const Drawing2D &d, const std::vector<int> &items, const std::function<wire::CutKind(int)> &kindOf, double maxDia);

std::map<int, QPointF> findStartHoles(const Drawing2D &d, const std::vector<int> &items, double *dia = nullptr);
QString holesDxf(const std::vector<QPointF> &at, double dia);

}  // namespace wireui
