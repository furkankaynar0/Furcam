#pragma once
#include "PartLayout.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

// Çoklu parça penceresi: dizi (tek sıfır, eşit aralık) ya da her parçaya ayrı iş sıfırı. Uyarılar değiştikçe yenilenir.
class PartLayoutDialog : public QDialog {
    Q_OBJECT
public:
    // info: verilen düzen için açıklama (süre) ve uyarılar
    struct Info {
        QString text;
        QStringList issues;
    };
    PartLayoutDialog(const PartLayout &l, const QVector3D &stock, double toolDia, std::function<Info(const PartLayout &)> info, QWidget *parent = nullptr);
    PartLayout layout() const;

private:
    void refresh();
    std::function<Info(const PartLayout &)> m_infoOf;
    QComboBox *m_kind;
    QSpinBox *m_nx, *m_ny, *m_count, *m_firstP;
    QDoubleSpinBox *m_dx, *m_dy;
    QCheckBox *m_ext;
    QWidget *m_grid, *m_offs;
    QLabel *m_info, *m_firstPLabel;
};
