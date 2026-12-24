#pragma once
#include "WireEdm.h"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QSpinBox;
class WireDialog;

// Kaldığı yerden devam: tel koptuğunda ya da elektrik kesildiğinde kalan kısmın programı.
// Yer, tezgah ekranındaki N satırıyla, çizimde tıklayarak ya da elle verilir.
class WireResumeDialog : public QDialog {
    Q_OBJECT
public:
    explicit WireResumeDialog(WireDialog *wire);
    void setLine(int n);
    void setPlace(int run, double at);
    QString code() const { return m_code; }
    const wire::Resume &plan() const { return m_plan; }

private:
    class View;
    void refresh();
    std::vector<int> runsOf(int cut) const;  // schedule() sıraları

    WireDialog *m_wire;
    wire::Settings m_s;
    std::vector<wire::Cut> m_cuts;
    wire::Program m_prog;
    wire::ResumeAt m_where;
    wire::Resume m_plan;
    QString m_code;
    bool m_busy = false;
    View *m_view;
    QSpinBox *m_line;
    QComboBox *m_cut, *m_pass;
    QDoubleSpinBox *m_len;
    QLabel *m_info;
    QPlainTextEdit *m_text;
};
