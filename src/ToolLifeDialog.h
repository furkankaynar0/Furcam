#pragma once
#include "ToolLife.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;

// Takım ömrü: programdaki takımların kestiği dakika, sınırı ve kalan parça sayısı (Freze ve Torna)
class ToolLifeDialog : public QDialog {
    Q_OBJECT
public:
    // uses: programdaki takımlar (parça başı kesme süresi). note: hesaplanmamış işlem uyarısı vb.
    ToolLifeDialog(std::vector<toollife::Use> uses, const QString &note, QWidget *parent = nullptr);
    void addParts(int n);

private:
    void fill();
    void edited(int row, int col);
    std::vector<toollife::Use> m_uses;
    QTableWidget *m_table;
    QSpinBox *m_parts;
    QPushButton *m_undo, *m_renew;
    QCheckBox *m_others;
    QLabel *m_state;
    bool m_filling = false;
};
