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

// Pah penceresi (EdgeCAM düzeni): Genel / Derinlik / Kontrol / Başlangıç-Bitiş / Yaklaşma / Bağlantılar.
class ChamferDialog : public EcDialog {
    Q_OBJECT
public:
    ChamferDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    void updateTips();
    OpParams m_x;
    // Genel
    QButtonGroup *m_model = nullptr;
    QCheckBox *m_useFeat = nullptr;
    QComboBox *m_cutDir = nullptr, *m_type = nullptr, *m_comp = nullptr;
    QDoubleSpinBox *m_minR = nullptr, *m_zOfs = nullptr, *m_tol = nullptr;
    QSpinBox *m_compReg = nullptr;
    QLineEdit *m_comment = nullptr;
    // Derinlik
    QButtonGroup *m_end = nullptr;
    QDoubleSpinBox *m_depth = nullptr, *m_contact = nullptr, *m_tipOfs = nullptr, *m_safe = nullptr, *m_step = nullptr;
    // Kontrol
    QComboBox *m_order = nullptr, *m_ncOut = nullptr;
    QDoubleSpinBox *m_zigzag = nullptr, *m_gap = nullptr, *m_xyAppr = nullptr;
    QCheckBox *m_fixture = nullptr;
    QPushButton *m_cornerBtn = nullptr;
    // Başlangıç / Bitiş
    QComboBox *m_entry = nullptr, *m_exit = nullptr, *m_closedDir = nullptr, *m_minMax = nullptr, *m_longEdge = nullptr;
    QDoubleSpinBox *m_entryX = nullptr, *m_entryY = nullptr, *m_exitX = nullptr, *m_exitY = nullptr;
    QDoubleSpinBox *m_startExt = nullptr, *m_endExt = nullptr, *m_overlap = nullptr, *m_ratio = nullptr;
    QButtonGroup *m_startMode = nullptr;
    // Yaklaşma
    QButtonGroup *m_leadType = nullptr;
    QDoubleSpinBox *m_leadFeed = nullptr;
    QCheckBox *m_same = nullptr, *m_leadAngled = nullptr;
    QDoubleSpinBox *m_inAngle = nullptr, *m_inLength = nullptr, *m_inRadius = nullptr, *m_outAngle = nullptr, *m_outLength = nullptr, *m_outRadius = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_clear = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_plungeFeed = nullptr, *m_fromSafety = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picCtrl = nullptr, *m_picSE = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
