#pragma once
#include "LatheSketch.h"

#include <QDialog>

class QLabel;
class QPushButton;
class QTabWidget;
class QTableWidget;

namespace lathe {

class SketchView;

// Tornada profil çizme: solda nokta listesi, sağda ölçülü kesit
class SketchDialog : public QDialog {
    Q_OBJECT
public:
    SketchDialog(const LatheSketch &s, double stockDia, QWidget *parent = nullptr);
    const LatheSketch &sketch() const { return m_s; }
    Drawing2D drawing() const { return sketchDrawing(m_s); }
    void setSketch(const LatheSketch &s);  // geri alınabilir değişiklik
    void undo();
    void redo();

private:
    void fill();                 // liste ← profil
    void read();                 // profil ← liste
    void refresh();              // kesit, hata, düğmeler
    void push();                 // geri al adımı
    void addRow();
    void removeRow();
    QTableWidget *table() const;

    LatheSketch m_s;
    std::vector<LatheSketch> m_steps;
    size_t m_at = 0;
    bool m_filling = false;
    QTabWidget *m_tabs = nullptr;
    QTableWidget *m_tables[2] = {};
    SketchView *m_view = nullptr;
    QLabel *m_error = nullptr;
    QPushButton *m_ok = nullptr, *m_undo = nullptr, *m_redo = nullptr, *m_remove = nullptr;
};

}  // namespace lathe
