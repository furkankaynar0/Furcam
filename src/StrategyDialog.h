#pragma once
#include <QDialog>
#include <functional>

#include "StrategyRules.h"

class QTableWidget;
class QTabWidget;
class QCheckBox;
class QDoubleSpinBox;
class QTreeWidget;
class QLabel;

// Strateji Yöneticisi: delik ve freze kural tabloları, seçenekler ve plan önizlemesi.
class StrategyDialog : public QDialog {
    Q_OBJECT
public:
    using Planner = std::function<strat::Plan(const strat::RuleSet &)>;
    StrategyDialog(const strat::RuleSet &rules, Planner planner, QWidget *parent = nullptr);
    strat::RuleSet rules();
    void showTab(int i);

private:
    void fillHoleRules();
    void fillHoleSteps();
    void readHoleSteps();
    void readHoleRules();
    void fillMillRules();
    void fillMillSteps();
    void readMillSteps();
    void readMillRules();
    void fillOptions();
    void readOptions();
    void readAll();
    void preview();
    void loadFile();
    void saveFile();

    strat::RuleSet m_rules;
    Planner m_planner;
    QTabWidget *m_tabs = nullptr;
    QTableWidget *m_holeRules = nullptr, *m_holeSteps = nullptr;
    QTableWidget *m_millRules = nullptr, *m_millSteps = nullptr;
    int m_holeCur = -1, m_millCur = -1;
    QCheckBox *m_spotAlways, *m_chamferHoles, *m_helical, *m_faceTop, *m_chamferEdges, *m_orderByTool;
    QDoubleSpinBox *m_spotMin, *m_holeChamfer, *m_peckLD, *m_edgeChamfer, *m_drillTol;
    QTreeWidget *m_plan = nullptr;
    QLabel *m_planInfo = nullptr;
};
