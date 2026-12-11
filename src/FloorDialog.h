#pragma once
#include "EcDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;

// Taban Finish İşleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Kontrol / Yaklaşma / Bağlantılar.
class FloorDialog : public EcDialog {
    Q_OBJECT
public:
    FloorDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    void updateTips();
    OpParams m_x;
    // Genel
    QButtonGroup *m_model = nullptr, *m_strategy = nullptr;
    QComboBox *m_cutDir = nullptr;
    QDoubleSpinBox *m_stepOver = nullptr, *m_ofs = nullptr, *m_angle = nullptr, *m_tol = nullptr;
    QLineEdit *m_comment = nullptr;
    // Derinlik
    QButtonGroup *m_end = nullptr;
    QDoubleSpinBox *m_safe = nullptr, *m_top = nullptr, *m_bottom = nullptr;
    // Kontrol
    QCheckBox *m_closeOpen = nullptr, *m_final = nullptr, *m_island = nullptr, *m_noRound = nullptr;
    QButtonGroup *m_ncOut = nullptr, *m_bctrl = nullptr;
    QDoubleSpinBox *m_wallOfs = nullptr, *m_minW = nullptr, *m_bofs = nullptr;
    QPushButton *m_interBtn = nullptr, *m_angledBtn = nullptr;
    // Yaklaşma
    QComboBox *m_leadType = nullptr;
    QDoubleSpinBox *m_startExt = nullptr, *m_endExt = nullptr, *m_overlap = nullptr, *m_leadFeed = nullptr;
    QCheckBox *m_leadAngled = nullptr, *m_same = nullptr, *m_inLong = nullptr, *m_outLong = nullptr;
    QDoubleSpinBox *m_inAngle = nullptr, *m_inLength = nullptr, *m_inRadius = nullptr, *m_outAngle = nullptr, *m_outLength = nullptr, *m_outRadius = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_clear = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_plungeFeed = nullptr, *m_fromSafety = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picCtrl = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
