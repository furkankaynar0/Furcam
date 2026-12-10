#pragma once
#include "Material.h"
#include "Operations.h"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;
class QLineEdit;
class QListWidget;

// İşlem ekleme / düzenleme penceresi. İşlem tipine göre ilgili alanlar gösterilir.
class OperationDialog : public QDialog {
    Q_OBJECT
public:
    OperationDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);
    Operation result() const;
    // "Kütüphane…" düğmesi için düzenlenebilir kütüphane (MainWindow'un m_tools'u). Verilmezse yalnız seçim yapılır.
    void setToolLibrary(ToolLibrary *lib) { m_editLib = lib; }
    bool libraryChanged() const { return m_libChanged; }

private slots:
    void suggest();

private:
    void openLibrary();
    void fillToolCombo(QComboBox *c, int selectNumber);
    Operation m_op;
    MachiningContext m_ctx;  // kopya: çağıranın geçici nesnesine bağlı kalmaz
    ToolLibrary *m_editLib = nullptr;
    bool m_libChanged = false;
    MaterialGroup m_material;
    int m_maxRpm;

    QLineEdit *m_name = nullptr;
    QComboBox *m_tool = nullptr;
    QSpinBox *m_rpm = nullptr;
    QDoubleSpinBox *m_feed = nullptr, *m_plunge = nullptr;
    QCheckBox *m_coolant = nullptr;
    QDoubleSpinBox *m_safeZ = nullptr, *m_stepDown = nullptr, *m_stepOver = nullptr, *m_allow = nullptr, *m_ramp = nullptr;
    QDoubleSpinBox *m_topZ = nullptr, *m_bottomZ = nullptr;
    QComboBox *m_side = nullptr;
    QCheckBox *m_climb = nullptr;
    QComboBox *m_cycle = nullptr;
    QDoubleSpinBox *m_peck = nullptr, *m_dwell = nullptr;
    QDoubleSpinBox *m_res = nullptr;
    QComboBox *m_dir = nullptr;
    QComboBox *m_slopeMode = nullptr;
    QDoubleSpinBox *m_slopeLimit = nullptr, *m_zStep = nullptr;
    QComboBox *m_refTool = nullptr;
    QDoubleSpinBox *m_refAllow = nullptr;
    QDoubleSpinBox *m_chamferW = nullptr, *m_chamferTip = nullptr;
    QDoubleSpinBox *m_slotWidth = nullptr;
    QDoubleSpinBox *m_threadDia = nullptr, *m_threadPitch = nullptr;
    QComboBox *m_threadInt = nullptr;
    QLineEdit *m_text = nullptr, *m_textFont = nullptr;
    QDoubleSpinBox *m_textHeight = nullptr, *m_textX = nullptr, *m_textY = nullptr, *m_textAngle = nullptr;
    QSpinBox *m_passes = nullptr;
    QCheckBox *m_insideOut = nullptr;
    QListWidget *m_geom = nullptr;
    QListWidget *m_feat = nullptr;     // Modelden bulunan unsurlar (seçili olanlarla sınırlanır)
    QCheckBox *m_zFromFeat = nullptr;
};
