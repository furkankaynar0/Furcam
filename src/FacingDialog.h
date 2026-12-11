#pragma once
#include "EcDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;

// Yüzey Temizleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Yaklaşma / Bağlantılar
class FacingDialog : public EcDialog {
    Q_OBJECT
public:
    FacingDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    // Genel
    QButtonGroup *m_strategy = nullptr, *m_stockType = nullptr;
    QComboBox *m_cutDir = nullptr, *m_side = nullptr;
    QDoubleSpinBox *m_stepOver = nullptr, *m_angle = nullptr, *m_tol = nullptr, *m_stockOffset = nullptr;
    QCheckBox *m_evenLast = nullptr;
    QLineEdit *m_comment = nullptr;
    // Derinlik
    QButtonGroup *m_end = nullptr;
    QCheckBox *m_regional = nullptr, *m_noLift = nullptr;
    QDoubleSpinBox *m_safe = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_step = nullptr;
    // Yaklaşma
    QButtonGroup *m_leadForm = nullptr;
    QComboBox *m_apply = nullptr;
    QDoubleSpinBox *m_leadFeed = nullptr;
    QCheckBox *m_same = nullptr, *m_round = nullptr;
    QDoubleSpinBox *m_inAngle = nullptr, *m_inRadius = nullptr, *m_inLength = nullptr, *m_roundDist = nullptr;
    QDoubleSpinBox *m_outAngle = nullptr, *m_outRadius = nullptr, *m_outLength = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_clear = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_plungeFeed = nullptr, *m_fromSafety = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
