#pragma once
#include "Tool.h"

#include <QDialog>
#include <map>
#include <vector>

class QLabel;
class QSpinBox;

// Otomatik işlemede (Unsur İşle, Foto Kabartma) depodan alınacak takımların T numaralarını sorar:
// her satırda bir takım, numaralar boş açılır ve kullanıcı yazar.
class ToolNumberDialog : public QDialog {
    Q_OBJECT
public:
    // used: programda zaten kullanılan numaralar (T -> ad), bunlar yeniden verilemez
    ToolNumberDialog(const std::vector<Tool> &tools, const std::map<int, QString> &used, QWidget *parent = nullptr);
    std::vector<int> numbers() const;  // verilen sırayla

private:
    int firstProblem(QString *why) const;  // sorunlu satır, yoksa -1
    void updateNote();
    void tryAccept();

    std::map<int, QString> m_used;
    std::vector<QSpinBox *> m_spins;
    QLabel *m_note = nullptr;
};
