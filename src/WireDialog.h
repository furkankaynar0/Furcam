#pragma once
#include <QDialog>
#include "Geometry2D.h"
#include "WireEdm.h"

class QComboBox;
class QLineEdit;
class QDoubleSpinBox;
class QSpinBox;
class QListWidget;
class QPlainTextEdit;
class QLabel;
class QGroupBox;
class WirePreview;

// Tel erozyon penceresi: DXF konturlarından Sodick VZ300L / Mitsubishi FX30 programı.
class WireDialog : public QDialog {
    Q_OBJECT
public:
    WireDialog(const Drawing2D &drawing, QWidget *parent = nullptr);
    QString ncText() const { return m_nc; }

private:
    void loadSettings();
    void saveSettings();
    void machineChanged();
    void rebuild();
    void saveNc();
    wire::Settings settings() const;

    const Drawing2D &m_drawing;
    QComboBox *m_machine, *m_kind, *m_dir;
    QLineEdit *m_name, *m_c0, *m_c1;
    QDoubleSpinBox *m_lead, *m_angle, *m_h0, *m_h1, *m_tp, *m_tn;
    QDoubleSpinBox *m_hFx, *m_feed, *m_z1, *m_z2, *m_z5, *m_back, *m_rate;
    QSpinBox *m_e;
    QGroupBox *m_sodick, *m_fx;
    QListWidget *m_list;
    WirePreview *m_preview;
    QPlainTextEdit *m_text;
    QLabel *m_info;
    QString m_nc;
    bool m_loading = false;
};
