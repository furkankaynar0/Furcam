#pragma once
// NC Kod > Tezgah denemeleri: deneme programını kaydet, sonucu işaretle
#include "Trial.h"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTextBrowser;

namespace trial {

class Dialog : public QDialog {
    Q_OBJECT
public:
    Dialog(Program p, Machine m, QWidget *parent = nullptr);
    void select(const QString &id);
    void mark(State s);
    QString text() const;

private:
    void showItem(int row);
    void refreshCode();
    void refreshList();
    void keepNote();
    void save();
    Program m_program;
    Machine m_m;
    QString m_id;
    QListWidget *m_list;
    QLabel *m_title, *m_state;
    QTextBrowser *m_info;
    QPlainTextEdit *m_code;
    QSpinBox *m_station = nullptr;
    QLineEdit *m_note;
    QPushButton *m_buttons[3];
};

}  // namespace trial
