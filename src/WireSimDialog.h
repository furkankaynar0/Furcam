#pragma once
#include "WireSim.h"

#include <QDialog>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTimer;
class QToolButton;
class TimeBar;
class Viewer;

// Tel erozyon 3B kesim simülasyonu: zaman çubuğu, düşen göbekler, konik duvar
class WireSimDialog : public QDialog {
    Q_OBJECT
public:
    WireSimDialog(const Drawing2D &d, std::vector<wire::Cut> cuts, const wire::Settings &s, QWidget *parent = nullptr);
    void setTime(double t);
    double total() const { return m_sim->total(); }
    const wire::Sim &sim() const { return *m_sim; }

private:
    void rebuild(double height);
    void play(bool on);
    void lines(const wire::SimPose &p);
    Drawing2D m_draw;
    std::vector<wire::Cut> m_cuts;
    wire::Settings m_s;
    std::unique_ptr<wire::Sim> m_sim;
    Viewer *m_view;
    TimeBar *m_bar;
    QToolButton *m_play;
    QComboBox *m_speed;
    QDoubleSpinBox *m_height;
    QLabel *m_info;
    QTimer *m_timer;
    double m_t = 0;
    int m_released = -1, m_drawn = -1;
    bool m_playing = false, m_syncing = false;
};
