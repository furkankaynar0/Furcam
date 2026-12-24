#pragma once
#include "MillMachine.h"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QSpinBox;
class FixtureSketch;

// Bağlama penceresi: bağlama tipi, kayıtlı mengeneler, ölçüler ve ölçekli çizim. Mengeneler QSettings "mill/vises" altında durur.
class FixtureDialog : public QDialog {
    Q_OBJECT
public:
    FixtureDialog(const machine::Fixture &f, const Bounds &stock, QWidget *parent = nullptr);
    machine::Fixture fixture() const;
    static std::vector<machine::Fixture> savedVises();

private:
    void load(const machine::Fixture &f);
    void refreshNames(const QString &select);
    void refresh();
    Bounds m_stock;
    QComboBox *m_kind, *m_name, *m_dir;
    QDoubleSpinBox *m_jawW, *m_jawH, *m_jawT, *m_open, *m_bodyH, *m_bodyL, *m_grip, *m_space, *m_shift, *m_clH, *m_clL, *m_clW, *m_gap;
    QSpinBox *m_count;
    class QCheckBox *m_show;
    QWidget *m_viseBox, *m_clampBox;
    QLabel *m_note;
    FixtureSketch *m_sketch;
    bool m_loading = false;
};
