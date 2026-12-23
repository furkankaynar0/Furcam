#pragma once
// Süre ve maliyet, müşteriye teklif PDF'i (Freze, Torna, Tel Erozyon)
#include "Costing.h"

#include <QColor>
#include <QDialog>
#include <QImage>
#include <QStringList>
#include <vector>

class QComboBox;
class QDateEdit;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace cost {

// Programdan gelen bilgiler
struct Job {
    QString module;             // "freze" / "torna" / "tel": ücretler buna göre saklanır
    QString part;
    double cycleMin = 0;
    QString cycleNote;          // sürenin nereden geldiği / eksiği
    QStringList materials;      // malzeme adları
    std::vector<double> densities;
    int material = 0;
    QString stockText;
    double volumeCm3 = 0;
    double areaCm2 = 0;         // telde: hacim = alan x kalınlık (kalınlık sorulur)
    double thickness = 0;
    double toolPerPart = 0;     // takım ömründen
    QImage picture;
    QColor accent = QColor(0xE8, 0x6A, 0x17);
    QString path;               // PDF'in önerilen klasörü
};

// Müşteriye giden kağıt: maliyet ayrıntısı içermez
struct Quote {
    QString company, contact, customer, number, date, valid, delivery, note;
    QString part, material, size, currency;
    int quantity = 1;
    double vatPct = 20;
    Result r;
    QImage picture;
    QColor accent;
};
void paintQuote(QPainter &p, const Quote &q);   // 210 x 297 (mm)
bool writeQuote(const Quote &q, const QString &path);

class Dialog : public QDialog {
    Q_OBJECT
public:
    explicit Dialog(Job job, QWidget *parent = nullptr);
    Input input() const;
    Quote quote() const;
    void showQuote();           // teklif sayfası

public slots:
    void done(int r) override;

private:
    void materialChanged();
    void weigh();
    void update();
    void savePdf(bool open);
    Job m_job;
    QTabWidget *m_tabs;
    QSpinBox *m_qty;
    QDoubleSpinBox *m_cycle, *m_load, *m_setup, *m_rate, *m_thick = nullptr, *m_kg, *m_kgPrice, *m_tool, *m_other, *m_profit, *m_vat;
    QComboBox *m_mat, *m_cur;
    QLabel *m_sum, *m_preview;
    QTableWidget *m_lines, *m_breaks;
    QLineEdit *m_company, *m_contact, *m_customer, *m_number, *m_delivery;
    QSpinBox *m_valid;
    QPlainTextEdit *m_note;
};

}  // namespace cost
