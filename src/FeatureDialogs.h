#pragma once
#include "Features.h"

#include <QDialog>

class QCheckBox;
class QDoubleSpinBox;

// "Unsur Bul" penceresi: sol resim parça, sağ resim bulunacak unsurlar (EdgeCAM düzeni)
class FeatureFindDialog : public QDialog {
    Q_OBJECT
public:
    explicit FeatureFindDialog(const FeatureSearchOptions &opts, QWidget *parent = nullptr);
    FeatureSearchOptions options() const { return m_opts; }

private:
    void collect();
    FeatureSearchOptions m_opts;
    QCheckBox *m_pocket2D, *m_island, *m_open, *m_contour, *m_flat, *m_holes, *m_pocket3D;
};

class MillOptionsDialog : public QDialog {
    Q_OBJECT
public:
    MillOptionsDialog(FeatureSearchOptions &opts, QWidget *parent = nullptr);
private:
    FeatureSearchOptions &m_opts;
    QCheckBox *m_topZ;
};

class HoleOptionsDialog : public QDialog {
    Q_OBJECT
public:
    HoleOptionsDialog(FeatureSearchOptions &opts, QWidget *parent = nullptr);
private:
    FeatureSearchOptions &m_opts;
    QCheckBox *m_through, *m_blind, *m_group, *m_coaxial;
    QDoubleSpinBox *m_maxDia;
};
