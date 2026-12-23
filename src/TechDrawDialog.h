#pragma once
// Teknik resim penceresi: solda kağıt (tekerlek yakınlaştırır, sürükleyince kayar), sağda görünüş, ölçek ve antet seçenekleri
#include "TechDraw.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;

namespace techdraw {
class SheetView;

class Dialog : public QDialog {
    Q_OBJECT
public:
    Dialog(const SolidModel &model, const QString &partName, const QString &folder, QWidget *parent = nullptr);
    const Sheet &sheet() const { return m_sheet; }
    void setSection(int kind);   // tanıtım ve sınama

private:
    void changed(bool reproject);
    void sectionRange();
    void saveDialog(bool dxf);

    const SolidModel &m_model;
    QString m_folder;
    Views m_views;
    Sheet m_sheet;
    bool m_loading = true;
    SheetView *m_view = nullptr;
    QComboBox *m_paper = nullptr, *m_scale = nullptr, *m_section = nullptr, *m_material = nullptr;
    QCheckBox *m_front = nullptr, *m_top = nullptr, *m_left = nullptr, *m_iso = nullptr, *m_hidden = nullptr, *m_dims = nullptr;
    QDoubleSpinBox *m_at = nullptr;
    QLineEdit *m_part = nullptr, *m_drawer = nullptr, *m_note = nullptr;
    QLabel *m_info = nullptr;
};
}  // namespace techdraw
