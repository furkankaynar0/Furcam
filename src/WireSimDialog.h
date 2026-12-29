#pragma once
#include "WireClamp.h"
#include "WireSimNc.h"

#include "Viewer.h"

#include <QDialog>
#include <functional>

class CornerFrame;
class MachineStage;
class NcView;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTimer;
class QToolButton;
class TimeBar;
class WireGauges;
class WireLegend;

// Tel erozyon 3B kesim simülasyonu: telle birlikte yürüyen NC, çizgi çizgi tel yolu, tel açısı, düşen göbekler
class WireSimDialog : public QDialog {
    Q_OBJECT
public:
    WireSimDialog(const Drawing2D &d, std::vector<wire::Cut> cuts, const wire::Settings &s, QWidget *parent = nullptr);
    void setTime(double t, int line = -1);  // line: aynı andaki satırlardan gösterilecek olan (-1: kendiliğinden)
    const wire::NcSync &nc() const { return m_nc; }
    int line() const { return m_line; }
    void gotoLine(int line);                // tel, satırın bittiği yere gider
    void stepLine(int dir);                 // önceki / sonraki hareket ya da M00
    bool advance(double seconds);           // oynatma; M00'da durduysa true
    void setGlass(bool on);
    void setAngleColors(bool on);
    enum Lines { Off, PerLine, Dense, All };
    void setLines(int mode);
    void setFollow(bool on);
    void look(int view);                    // 0 3B, 1 üst, 2 ön, 3 sağ
    double total() const { return m_sim->total(); }
    const wire::Sim &sim() const { return *m_sim; }
    // Bağlama: pabuçlar, kafa çapı ve kafa aralığı değişince çağrılır
    std::function<void(const std::vector<wire::Clamp> &, double headDia, double headGap)> onClamps;
    void showClamps(bool on);
    void cornerClamps();   // örnek yerleşim: sağda ve solda birer pabuç
    const std::vector<wire::ClampHit> &hits() const { return m_hits; }
    void gotoHit(int i);
    double time() const { return m_t; }
    QStringList stageTest();  // sınama: kumanda tuşlarına fareyle basar
    void setStageView(int v);  // 0 parça, 1 tezgah, 2 tüm tezgah, 3 kumanda
    MachineStage *stage() const { return m_stage; }

private:
    void rebuild(double height);
    void play(bool on);
    struct Rule {  // telin bir konumu
        double t;
        QVector3D low, up;
        int width;     // 2: NC satırının sonu, 1: aradaki konum, 0: sık satırların sonu
    };
    struct Trace {  // bir kesim adımının izi
        std::vector<Rule> rules;
        std::vector<double> time;  // yol noktalarının anı
        int next = -1;             // aynı yeri yeniden kesen sonraki pasonun adımı
        bool first = false;        // yerin ilk kesimi: kesilmeden önce ince çizgiyle gösterilir
        double most = 0;           // en büyük tel açısı
    };
    void trace();
    void lines(const wire::SimPose &p);
    void walls(const wire::SimPose &p);
    void readings(const wire::SimPose &p);
    void drawTrace(int step, const wire::SimPose &p, bool done, std::vector<Viewer::Segment> &out) const;
    void addWall(Mesh &m, int step, const wire::SimPose &p, bool done) const;
    QVector3D colorOf(int run, const QVector3D &low, const QVector3D &up) const;
    void showStop(const wire::NcStop *s);
    void fitView();
    void refresh() { setTime(m_t, m_line); }
    bool eventFilter(QObject *o, QEvent *e) override;
    void fillClamps();
    void readClamps();
    void clampsChanged();
    void updateHits();
    int clampPart(int i) const { return FirstPiece + m_sim->pieces() + i; }
    enum Part { Wire, UpDot, LowDot, UpHead, LowHead, HitHead, WallDone, WallNow, FirstPiece };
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
    int m_released = -1;
    wire::NcSync m_nc;
    std::vector<Trace> m_trace;                  // Sim::steps() sırası
    std::vector<Viewer::Segment> m_doneLines;    // biten ve henüz kesilmeyen adımlar; adım değişince yenilenir
    int m_baseStep = -1, m_line = -1, m_lines = Dense, m_look = 0;
    QVector3D m_fitCentre;
    double m_most = 0, m_wireR = 0.2, m_fitScale = 1;
    bool m_glass = true, m_angle = false, m_follow = false, m_heads = true;
    NcView *m_code;
    QWidget *m_codeBox;
    WireGauges *m_gauges;
    WireLegend *m_legend;
    CornerFrame *m_stopBox;
    QLabel *m_stopText;
    QToolButton *m_glassBtn, *m_solidBtn, *m_passBtn, *m_angleBtn, *m_headBtn, *m_followBtn, *m_stopBtn;
    QComboBox *m_linesBox;
    std::vector<wire::ClampHit> m_hits;
    QWidget *m_side;
    class QTableWidget *m_table;
    QDoubleSpinBox *m_headDia, *m_headGap;
    QToolButton *m_clampBtn;
    QWidget *m_warn;
    QLabel *m_warnText;
    // Tezgah gövdesi ve kumanda (WireStage.cpp)
    void buildStageBar();
    void buildStage();
    void showStage(bool fly);
    void placeBody();
    void placeWire(const QVector3D &low, const QVector3D &up);
    void syncStage(const wire::SimPose &p, bool force);
    MachineStage *m_stage = nullptr;
    class ModeBar *m_stageModes = nullptr;
    QToolButton *m_stageBtn[4] = {};
    class QCheckBox *m_stageDoor = nullptr;
    int m_stageView = 0;           // 0 parça, 1 tezgah, 2 tüm tezgah, 3 kumanda
    void moveBase(const QVector3D &to);
    QMatrix4x4 m_body;
    std::vector<int> m_stagePath;  // simülasyon adımının kumanda yolundaki ilk parçası
    double m_axes[4] = {};         // X Y U V
    qint64 m_stageSynced = 0;
    double m_stopAt = -1;          // tek blok
    double blockEnd() const;
    bool m_filling = false;
    bool m_playing = false, m_syncing = false;
};
