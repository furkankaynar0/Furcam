#pragma once
#include "OpDialogBase.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;

// Ters açı (T kanal, lolipop, kırlangıç) penceresi: paso, pay, Z aralığı ve kesme değerleri
class UndercutDialog : public OpDialogBase {
public:
    UndercutDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);
    Operation result() const override;
    int pageCount() const override { return 1; }
    int tabCount() const override { return 1; }
    void showPage(int, int) override {}

private:
    void applyCutting();
    Operation m_op;
    MachiningContext m_ctx;
    MaterialGroup m_material;
    int m_maxRpm;
    QSpinBox *m_rpm = nullptr;
    QDoubleSpinBox *m_feed = nullptr, *m_plunge = nullptr, *m_stepDown = nullptr, *m_stepOver = nullptr, *m_allow = nullptr;
    QDoubleSpinBox *m_top = nullptr, *m_bottom = nullptr, *m_safe = nullptr;
    QComboBox *m_dir = nullptr;
    QCheckBox *m_range = nullptr;
};
