#pragma once
#include <QDialog>
#include <functional>
#include <map>
#include <vector>

#include "LatheStrategy.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;

// Torna "Unsur İşle": kurallar solda, çıkan işlem listesi sağda. Listedeki işaretli satırlar eklenir
class LatheAutoDialog : public QDialog {
    Q_OBJECT
public:
    using Planner = std::function<lathe::AutoPlan(const lathe::AutoRules &)>;
    LatheAutoDialog(const lathe::AutoRules &rules, Planner planner, const std::map<int, QString> &usedNumbers, int existingOps, QWidget *parent = nullptr);
    const lathe::AutoRules &rules() const { return m_rules; }
    const lathe::AutoPlan &plan() const { return m_plan; }
    std::vector<int> selected() const;
    std::map<int, int> numbers() const;  // plandaki T -> verilen T
    bool replaceExisting() const;
    void accept() override;

private:
    void replan();
    void refresh();
    QString problem() const;

    lathe::AutoRules m_rules;
    Planner m_planner;
    lathe::AutoPlan m_plan;
    std::map<int, QString> m_used;
    std::vector<std::pair<int, QSpinBox *>> m_spins;
    QTableWidget *m_ops, *m_tools;
    QCheckBox *m_replace;
    QLabel *m_note;
    QPushButton *m_ok;
    QTimer *m_timer;
};
