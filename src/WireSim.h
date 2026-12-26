#pragma once
// Tel erozyon 3B kesim simülasyonu: telin yolu, açılan boşluk, düşen göbek / parça, konik duvar.
#include "Mesh.h"
#include "WireEdm.h"

#include <memory>

namespace wire {

// Zaman çizelgesindeki bir adım
struct SimStep {
    enum Kind { Move, Thread, Lead, Cut, Exit, Stop, Drop } kind = Cut;
    int run = -1;                          // Program::runs sırası
    double t0 = 0, t1 = 0;                 // saniye
    std::vector<QVector3D> low, up;        // telin alt ve üst yüzdeki yolu (z: 0 ve yükseklik)
    int piece = -1;                        // Drop: düşen parça
    std::vector<int> knots;                // Lead / Cut: programdaki her hareketin bittiği nokta (low sırası)
    double timeOf(int point) const;        // telin o noktada olduğu an
};
struct SimPose {
    int step = -1;
    double u = 0;                          // adımın içinde 0..1
    QVector3D low, up;
    bool threaded = false, cutting = false;
};

// Çizimden 3B parça: dış konturlar dolu, içindekiler boş; her kapalı konturun kendi dolusu
struct PartShapes {
    Mesh plate;
    std::vector<Mesh> items;  // Drawing2D::items sırası (açık çizgide boş)
};
PartShapes partShapes(const Drawing2D &d, double height);

class Sim {
public:
    Sim(const Drawing2D &d, const std::vector<wire::Cut> &cuts, const Settings &s, double height);
    ~Sim();
    double height() const { return m_h; }
    double total() const { return m_steps.empty() ? 0 : m_steps.back().t1; }
    const std::vector<SimStep> &steps() const { return m_steps; }
    const Program &program() const { return m_prog; }
    SimPose at(double t) const;
    int pieces() const { return int(m_pieces.size()); }
    const Mesh &piece(int i) const { return m_pieces[size_t(i)]; }
    Mesh plate(int released) const;        // ilk n parça düştükten sonra kalan plaka
    double plateVolume(int released) const;
    double pieceVolume(int i) const { return m_volume[size_t(i)]; }
    Bounds bounds() const { return m_bounds; }

private:
    struct Impl;
    std::unique_ptr<Impl> d;
    double m_h;
    Program m_prog;
    std::vector<SimStep> m_steps;
    std::vector<Mesh> m_pieces;
    std::vector<double> m_volume;
    Bounds m_bounds;
};

}  // namespace wire
