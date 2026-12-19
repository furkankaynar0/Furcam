#pragma once
#include "EcDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;

// Paralel İşleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Kontrol / Yaklaşma / Bağlantılar.
class ParallelDialog : public EcDialog {
    Q_OBJECT
public:
    ParallelDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    void updateTips();
    OpParams m_x;
    // Genel
    QCheckBox *m_selOnly = nullptr;
    QComboBox *m_cutDir = nullptr, *m_millType = nullptr;
    QDoubleSpinBox *m_ofs = nullptr, *m_stepOver = nullptr, *m_scallop = nullptr, *m_angle = nullptr, *m_tol = nullptr;
    QLineEdit *m_comment = nullptr;
    // Derinlik
    QDoubleSpinBox *m_safe = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_step = nullptr;
    QCheckBox *m_clip = nullptr;
    // Kontrol
    QDoubleSpinBox *m_minA = nullptr, *m_maxA = nullptr, *m_bofs = nullptr;
    QCheckBox *m_noFlat = nullptr, *m_noOuter = nullptr, *m_ofs3D = nullptr;
    QCheckBox *m_capHoles = nullptr;
    QDoubleSpinBox *m_capDia = nullptr;
    QComboBox *m_ncOut = nullptr, *m_bctrl = nullptr;
    QPushButton *m_steepBtn = nullptr, *m_extBtn = nullptr, *m_checkBtn = nullptr, *m_upDownBtn = nullptr, *m_cornerBtn = nullptr, *m_pointBtn = nullptr;
    // Yaklaşma
    QButtonGroup *m_leadType = nullptr;
    QDoubleSpinBox *m_leadFeed = nullptr;
    QCheckBox *m_same = nullptr, *m_inLong = nullptr, *m_outLong = nullptr;
    QDoubleSpinBox *m_inAngle = nullptr, *m_inLength = nullptr, *m_inRadius = nullptr, *m_outAngle = nullptr, *m_outLength = nullptr, *m_outRadius = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_clear = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_plungeFeed = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picCtrl = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
