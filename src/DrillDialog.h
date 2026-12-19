#pragma once
#include "EcDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

// Delik penceresi (EdgeCAM düzeni): Genel / Derinlik / Kontrol / Filtre / Helisel / Derin Delik.
// Strateji Derin Delik ise işlem türü namlu matkabı (GunDrill), diğerlerinde Delik.
class DrillDialog : public EcDialog {
    Q_OBJECT
public:
    DrillDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);
    Operation result() const override;

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    void editDepthOptions();

    OpParams m_x;
    // Genel
    QButtonGroup *m_model = nullptr, *m_strategy = nullptr;
    QLineEdit *m_comment = nullptr;
    QDoubleSpinBox *m_holeDia = nullptr, *m_dwell = nullptr, *m_tapPct = nullptr;
    QComboBox *m_tapType = nullptr, *m_tapDir = nullptr;
    // Derinlik
    QButtonGroup *m_rRef = nullptr, *m_depthMode = nullptr, *m_depthType = nullptr;
    QPushButton *m_optBtn = nullptr;
    QDoubleSpinBox *m_safe = nullptr, *m_retract = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_peck = nullptr, *m_peckClear = nullptr, *m_reduce = nullptr;
    QDoubleSpinBox *m_entryD = nullptr, *m_entryF = nullptr, *m_breakD = nullptr, *m_breakF = nullptr, *m_voidA = nullptr, *m_voidB = nullptr, *m_voidF = nullptr;
    // Kontrol
    QComboBox *m_order = nullptr, *m_startPos = nullptr;
    QDoubleSpinBox *m_zigzag = nullptr;
    QCheckBox *m_curPlane = nullptr, *m_alt = nullptr, *m_sub = nullptr, *m_noCycle = nullptr;
    // Filtre
    QCheckBox *m_fTool = nullptr, *m_fArc = nullptr, *m_fVert = nullptr;
    QDoubleSpinBox *m_fMin = nullptr, *m_fMax = nullptr, *m_fTol = nullptr;
    // Helisel
    QCheckBox *m_hFloor = nullptr;
    QSpinBox *m_toolNo = nullptr;
    QDoubleSpinBox *m_hAng = nullptr, *m_hDia = nullptr, *m_hAppAng = nullptr, *m_hAppW = nullptr, *m_hCPitch = nullptr, *m_hPitch = nullptr, *m_hXY = nullptr;
    QComboBox *m_hRet = nullptr, *m_hDir = nullptr, *m_hComp = nullptr;
    // Derin delik
    QComboBox *m_gAppDir = nullptr, *m_gAppIn = nullptr, *m_gAppCool = nullptr, *m_gFirstCool = nullptr, *m_gFirstIn = nullptr;
    QComboBox *m_gRetDir = nullptr, *m_gRetCool = nullptr, *m_gRetIn = nullptr;
    QDoubleSpinBox *m_gAppFeed = nullptr, *m_gAppRpm = nullptr, *m_gFirstFeed = nullptr, *m_gFirstDepth = nullptr, *m_gFirstRpm = nullptr;
    QDoubleSpinBox *m_gRetRpm = nullptr, *m_gRetFeed = nullptr;
    QCheckBox *m_gToolDia = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picCtrl = nullptr, *m_picFilt = nullptr, *m_picHel = nullptr, *m_picGun = nullptr;
};
