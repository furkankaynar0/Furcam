#pragma once
#include "PathEdit.h"

#include <QDialog>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

// Yolu Düzelt: paso listesi + düzeltme düğmeleri. Pencere açıkken 3B görünümde yola tıklanır; sonuç Tamam'la işleme geçer.
class PathEditDialog : public QDialog {
    Q_OBJECT
public:
    // stockTop, origin: model koordinatında kütük üstü ve G54; raw: hiç düzeltilmemiş yolu hesaplar
    PathEditDialog(const Operation &op, double toolDia, double stockTop, const QVector3D &origin, const Bounds &area, std::function<bool(Toolpath &)> raw, QWidget *parent = nullptr);
    const Toolpath &path() const { return m_path; }
    QString edits() const { return pathedit::toText(m_edits, m_key); }
    std::vector<char> selectedMoves() const;  // seçili pasoların hareketleri
    void clicked(const QVector3D &o, const QVector3D &d, double mmPerPixel, bool additive);
    void selectPasses(const std::vector<int> &list);
    bool run(pathedit::Edit e);

signals:
    void changed();

private:
    void fill();
    void refreshInfo();
    std::vector<int> selection() const;
    void undoLast();
    void reset();
    struct State { Toolpath path; std::vector<pathedit::Edit> edits; };
    Toolpath m_path;
    std::vector<pathedit::Edit> m_edits;
    std::vector<State> m_history;
    QByteArray m_key;
    std::vector<pathedit::Pass> m_passes;
    double m_stockTop, m_reach;
    QVector3D m_origin;
    std::function<bool(Toolpath &)> m_raw;
    QTableWidget *m_table;
    QPushButton *m_split, *m_delete, *m_undo, *m_reset;
    QComboBox *m_side;
    QDoubleSpinBox *m_box[6], *m_height, *m_feed;
    QLabel *m_info;
};
