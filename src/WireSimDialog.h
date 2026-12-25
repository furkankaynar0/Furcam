#pragma once
#include "WireClamp.h"
#include "WireSim.h"

#include <QDialog>
#include <functional>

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
    // Bağlama: pabuçlar, kafa çapı ve kafa aralığı değişince çağrılır
    std::function<void(const std::vector<wire::Clamp> &, double headDia, double headGap)> onClamps;
    void showClamps(bool on);
    void cornerClamps();   // örnek yerleşim: sağda ve solda birer pabuç
    const std::vector<wire::ClampHit> &hits() const { return m_hits; }
    void gotoHit(int i);
    double time() const { return m_t; }

private:
    void rebuild(double height);
    void play(bool on);
    void lines(const wire::SimPose &p);
    void fillClamps();
    void readClamps();
    void clampsChanged();
    void updateHits();
    int clampPart(int i) const { return FirstPiece + m_sim->pieces() + i; }
    enum Part { Wire, UpHead, LowHead, HitHead, FirstPiece };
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
    std::vector<wire::ClampHit> m_hits;
    QWidget *m_side;
    class QTableWidget *m_table;
    QDoubleSpinBox *m_headDia, *m_headGap;
    QToolButton *m_clampBtn;
    QWidget *m_warn;
    QLabel *m_warnText;
    bool m_filling = false;
    bool m_playing = false, m_syncing = false;
};
