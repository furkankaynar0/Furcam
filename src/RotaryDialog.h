#pragma once
#include "OpDialogBase.h"

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QLabel;

// 4. eksen döner kaba / döner bitirme için tek sayfalık sade pencere:
// takım, kesme değerleri, paso ve X aralığı. Gerisi otomatik.
class RotaryDialog : public OpDialogBase {
public:
    RotaryDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);
    Operation result() const override;
    void setToolLibrary(ToolLibrary *lib) override { m_lib = lib; }
    bool libraryChanged() const override { return false; }
    int pageCount() const override { return 1; }
    int tabCount() const override { return 1; }
    void showPage(int, int) override {}

private:
    void applyCutting();
    Operation m_op;
    MachiningContext m_ctx;
    MaterialGroup m_material;
    int m_maxRpm;
    ToolLibrary *m_lib = nullptr;
    QComboBox *m_tool = nullptr, *m_style = nullptr, *m_quality = nullptr;
    QSpinBox *m_rpm = nullptr;
    QDoubleSpinBox *m_feed = nullptr, *m_plunge = nullptr, *m_stepDown = nullptr, *m_stepOver = nullptr, *m_allow = nullptr;
    QDoubleSpinBox *m_stockDia = nullptr, *m_x0 = nullptr, *m_x1 = nullptr, *m_a0 = nullptr, *m_a1 = nullptr;
    QLabel *m_info = nullptr;
};
