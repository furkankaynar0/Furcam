#pragma once
// Tezgahın gerçek süresi: hız, ivme ve takım değişimi ayarı; tezgahta ölçülen sürelerle tahminin düzeltilmesi
#include <QDate>
#include <QDialog>
#include <QString>
#include <functional>
#include <vector>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QTableWidget;

namespace cycle {

struct Measured {
    QDate date;
    QString name;
    double cut = 0;       // düzeltmesiz tahmin, takım değişimi hariç (sn)
    double change = 0;    // takım değişimleri (sn)
    double measured = 0;  // tezgahta ölçülen toplam (sn)
};

struct Settings {
    double rapidXY = 24000, rapidZ = 20000;  // mm/dk
    double accel = 1500;                     // mm/sn²
    double toolChange = 6;                   // sn
    bool correct = true;                     // ölçümlerle düzelt
    std::vector<Measured> list;

    // Ölçülen / tahmin oranlarının ortancası (tek yanlış ölçüm sonucu bozmaz); ölçüm yoksa ya da kapalıysa 1
    double factor() const;
};

Settings defaults(const QString &module);  // "freze", "torna"
Settings load(const QString &module);
void save(const QString &module, const Settings &s);

double parseTime(const QString &text);  // "14:30" dk:sn, "1:05:00" sa:dk:sn, "14,5" dakika -> sn; anlaşılmazsa -1

struct Estimate {
    double cut = 0, change = 0;  // sn, düzeltmesiz
};

class Dialog : public QDialog {
    Q_OBJECT
public:
    // estimate: verilen ayarla şu anki programın süresi (program yoksa ikisi 0)
    Dialog(const QString &module, const QString &program, std::function<Estimate(const Settings &)> estimate, QWidget *parent = nullptr);
    Settings settings() const;

private:
    void addMeasured();
    void refresh();
    QString m_module, m_program;
    std::function<Estimate(const Settings &)> m_estimate;
    std::vector<Measured> m_list;
    QDoubleSpinBox *m_rapidXY, *m_rapidZ, *m_accel, *m_change;
    QCheckBox *m_correct;
    QLabel *m_result;
    QLineEdit *m_time;
    QTableWidget *m_table;
};

}  // namespace cycle
