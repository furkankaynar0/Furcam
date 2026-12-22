#pragma once
#include "EcDialog.h"

#include <QComboBox>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;

// Kaba İşleme penceresi (EdgeCAM düzeni): Genel / Derinlik / Kontrol / Yaklaşma.
// Strateji Forma Gör / Paralel: Z-seviye kaba (kütük tipi Önceki Takım ise artık kaba), Dalgaformu: adaptif kaba.
class RoughDialog : public EcDialog {
    Q_OBJECT
public:
    RoughDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);
    Operation result() const override;

protected:
    void applyParams(OpParams &p) const override;
    QString helpText(int tab) const override;
    void refresh() override;
    void toolsChanged() override { fillRefTools(m_refTool->currentData().toInt()); }

private:
    void fillRefTools(int selectNumber);
    QPushButton *editButton(const QString &tip);
    void editIsland();
    void editInterSlice();
    void editTrochoidal();
    void editAdaptFeed();
    void editFixtures();
    void editAngled();
    void editPartial();
    void updateTips();

    OpParams m_x;  // Düzenle... pencerelerinin ayarları
    // Genel
    QButtonGroup *m_model = nullptr;
    QComboBox *m_strategy = nullptr, *m_cutDir = nullptr, *m_stockType = nullptr, *m_refTool = nullptr;
    QDoubleSpinBox *m_ofs = nullptr, *m_xyOfs = nullptr, *m_zOfs = nullptr, *m_tol = nullptr, *m_finalStep = nullptr;
    QDoubleSpinBox *m_stepOver = nullptr, *m_angle = nullptr, *m_stockOffset = nullptr, *m_refAllow = nullptr;
    QCheckBox *m_selRough = nullptr, *m_inter = nullptr, *m_undercut = nullptr;
    QLineEdit *m_comment = nullptr;
    QPushButton *m_islandBtn = nullptr;
    // Derinlik
    QComboBox *m_end = nullptr;
    QCheckBox *m_sub = nullptr, *m_flats = nullptr, *m_flatsFirst = nullptr, *m_useStockTop = nullptr, *m_even = nullptr;
    QDoubleSpinBox *m_flatW = nullptr, *m_safe = nullptr, *m_top = nullptr, *m_bottom = nullptr, *m_step = nullptr;
    QPushButton *m_interBtn = nullptr;
    // Kontrol
    QComboBox *m_order = nullptr, *m_ncOut = nullptr, *m_bctrl = nullptr;
    QDoubleSpinBox *m_zigzag = nullptr, *m_minR = nullptr, *m_bofs = nullptr;
    QCheckBox *m_prism = nullptr, *m_smooth = nullptr, *m_regional = nullptr, *m_closeOpen = nullptr, *m_chipThin = nullptr;
    QCheckBox *m_highFeed = nullptr, *m_avoidSlot = nullptr, *m_slotNoRound = nullptr, *m_cleanup = nullptr, *m_autoStart = nullptr;
    QDoubleSpinBox *m_linkLift = nullptr, *m_slotFeed = nullptr, *m_smoothR = nullptr, *m_slotW = nullptr, *m_startX = nullptr, *m_startY = nullptr;
    QPushButton *m_trochBtn = nullptr, *m_adaptBtn = nullptr, *m_fixBtn = nullptr, *m_angledBtn = nullptr;
    // Yaklaşma
    QComboBox *m_appType = nullptr, *m_preLayer = nullptr, *m_linkMode = nullptr, *m_linkTip = nullptr;
    QLineEdit *m_preGroup = nullptr;
    QCheckBox *m_preCreate = nullptr, *m_center = nullptr, *m_fromSafety = nullptr, *m_noRound = nullptr, *m_plungeFeed = nullptr;
    QDoubleSpinBox *m_maxPlunge = nullptr, *m_ramp = nullptr, *m_maxHelix = nullptr, *m_minHelix = nullptr, *m_plungePct = nullptr;
    QDoubleSpinBox *m_appFeedPct = nullptr, *m_rpmPct = nullptr, *m_clear = nullptr, *m_passApp = nullptr, *m_xyApp = nullptr;
    QPushButton *m_partBtn = nullptr;

    QLabel *m_picGen = nullptr, *m_picDepth = nullptr, *m_picCtrl = nullptr, *m_picApp = nullptr;
};
