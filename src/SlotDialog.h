#pragma once
#include "EcDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;

// Kanal İşleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Yaklaşma / Bağlantılar.
class SlotDialog : public EcDialog {
    Q_OBJECT
public:
    SlotDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    void updateTips();
    OpParams m_x;
    // Genel
    QButtonGroup *m_strategy = nullptr;
    QComboBox *m_dir = nullptr, *m_order = nullptr, *m_feature = nullptr;
    QDoubleSpinBox *m_tol = nullptr;
    QCheckBox *m_noColl = nullptr;
    QLineEdit *m_comment = nullptr;
    // Derinlik
    QButtonGroup *m_end = nullptr;
    QComboBox *m_linked = nullptr;
    QCheckBox *m_feedAppr = nullptr;
    QDoubleSpinBox *m_safe = nullptr, *m_retract = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_step = nullptr, *m_final = nullptr;
    // Yaklaşma
    QComboBox *m_leadType = nullptr;
    QDoubleSpinBox *m_leadFeed = nullptr, *m_clear = nullptr, *m_startExt = nullptr, *m_endExt = nullptr, *m_overlap = nullptr;
    QCheckBox *m_same = nullptr;
    QPushButton *m_rampBtn = nullptr;
    QDoubleSpinBox *m_inAngle = nullptr, *m_inLength = nullptr, *m_inRadius = nullptr, *m_outAngle = nullptr, *m_outLength = nullptr, *m_outRadius = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_plungeFeed = nullptr, *m_fromSafety = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
