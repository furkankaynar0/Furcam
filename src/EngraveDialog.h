#pragma once
#include "EcDialog.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QLineEdit;

// Gravür İşleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Yaklaşma / Bağlantılar. Yazı işleminde Genel'de yazı ve yazı tipi.
class EngraveDialog : public EcDialog {
    Q_OBJECT
public:
    EngraveDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    bool m_text = false;
    // Genel
    QButtonGroup *m_model = nullptr, *m_strategy = nullptr;
    QComboBox *m_cutDir = nullptr;
    QCheckBox *m_outer = nullptr;
    QDoubleSpinBox *m_ofs = nullptr, *m_xyOfs = nullptr, *m_zOfs = nullptr, *m_stepOver = nullptr, *m_tol = nullptr;
    QLineEdit *m_comment = nullptr;
    // Yazı
    QLineEdit *m_txt = nullptr;
    QFontComboBox *m_font = nullptr;
    QDoubleSpinBox *m_height = nullptr, *m_tx = nullptr, *m_ty = nullptr, *m_tang = nullptr;
    QCheckBox *m_bold = nullptr, *m_italic = nullptr;
    QLabel *m_preview = nullptr;
    // Derinlik
    QDoubleSpinBox *m_safe = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_depth = nullptr, *m_step = nullptr;
    QCheckBox *m_clip = nullptr;
    // Yaklaşma
    QButtonGroup *m_leadType = nullptr;
    QDoubleSpinBox *m_leadFeed = nullptr;
    QCheckBox *m_same = nullptr, *m_leadAngled = nullptr;
    QDoubleSpinBox *m_inAngle = nullptr, *m_inLength = nullptr, *m_inRadius = nullptr, *m_outAngle = nullptr, *m_outLength = nullptr, *m_outRadius = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_clear = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_plungeFeed = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
