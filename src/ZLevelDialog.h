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

// Z Seviye İşleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Kontrol / Başlangıç-Bitiş / Yaklaşma / Bağlantılar.
class ZLevelDialog : public EcDialog {
    Q_OBJECT
public:
    ZLevelDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;

private:
    QPushButton *editButton();
    void updateTips();
    void editMultiPass();
    void editCorner();
    void editCheckGeom();
    void editAngled();
    void editShallow();
    void editInterZ();
    void editCurve();

    OpParams m_x;  // Düzenle... pencerelerinin ayarları
    // Genel
    QButtonGroup *m_model = nullptr;
    QCheckBox *m_selOnly = nullptr, *m_arcFeed = nullptr;
    QComboBox *m_cutDir = nullptr, *m_comp = nullptr;
    QDoubleSpinBox *m_ofs = nullptr, *m_xyOfs = nullptr, *m_zOfs = nullptr, *m_minR = nullptr, *m_tol = nullptr;
    QLineEdit *m_comment = nullptr;
    QSpinBox *m_toolNo = nullptr;
    QPushButton *m_multiBtn = nullptr;
    // Derinlik
    QComboBox *m_end = nullptr;
    QCheckBox *m_helical = nullptr, *m_noClean = nullptr, *m_sub = nullptr, *m_flats = nullptr, *m_bottomUp = nullptr, *m_even = nullptr, *m_contact = nullptr;
    QDoubleSpinBox *m_safe = nullptr, *m_retract = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_step = nullptr, *m_scallop = nullptr, *m_contactAng = nullptr;
    // Kontrol
    QCheckBox *m_regional = nullptr, *m_fixture = nullptr, *m_protect = nullptr, *m_ofsSolid = nullptr, *m_undercut = nullptr, *m_delEmpty = nullptr;
    QCheckBox *m_prism = nullptr, *m_ofs3d = nullptr, *m_cutEdges = nullptr;
    QComboBox *m_order = nullptr, *m_ncOut = nullptr, *m_bctrl = nullptr;
    QDoubleSpinBox *m_zigzag = nullptr, *m_bofs = nullptr;
    QPushButton *m_cornerBtn = nullptr, *m_checkBtn = nullptr, *m_angledBtn = nullptr, *m_shallowBtn = nullptr, *m_interBtn = nullptr, *m_curveBtn = nullptr;
    // Başlangıç / Bitiş
    QComboBox *m_entry = nullptr, *m_exit = nullptr, *m_closedDir = nullptr, *m_minMax = nullptr, *m_longEdge = nullptr;
    QDoubleSpinBox *m_entryX = nullptr, *m_entryY = nullptr, *m_exitX = nullptr, *m_exitY = nullptr;
    QDoubleSpinBox *m_startExt = nullptr, *m_endExt = nullptr, *m_overlap = nullptr, *m_ratio = nullptr;
    QButtonGroup *m_startMode = nullptr;
    // Yaklaşma
    QComboBox *m_leadType = nullptr;
    QCheckBox *m_leadAngled = nullptr, *m_same = nullptr, *m_inLongOnly = nullptr, *m_outLongOnly = nullptr;
    QDoubleSpinBox *m_leadFeed = nullptr, *m_inAngle = nullptr, *m_inRadius = nullptr, *m_inLength = nullptr, *m_inPerp = nullptr;
    QDoubleSpinBox *m_outAngle = nullptr, *m_outRadius = nullptr, *m_outLength = nullptr, *m_outPerp = nullptr;
    // Bağlantılar
    QButtonGroup *m_long = nullptr, *m_short = nullptr;
    QDoubleSpinBox *m_shortDist = nullptr, *m_clear = nullptr, *m_passApp = nullptr, *m_linkFeed = nullptr;
    QCheckBox *m_fromSafety = nullptr, *m_plungeFeed = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picCtrl = nullptr, *m_picSE = nullptr, *m_picLead = nullptr, *m_picLink = nullptr;
};
