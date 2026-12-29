#pragma once
// Simülasyonun o anki yerini NC programındaki satırla eşleştirir (kumanda ekranında yürüyen satır için)
#include "NcReader.h"

#include <vector>

class NcTrack {
public:
    NcTrack() = default;
    // opLines: her işlemin programdaki ilk satırı (sırayla; bulunamayan -1)
    NcTrack(const QString &code, nc::Dialect dialect, const std::vector<int> &opLines);
    struct At {
        int step = -1;   // program().steps sırası; -1: bulunamadı
        int line = 0;
        double left = 0; // satırın sonuna kalan yol, işlem yoluna oranı (0-1)
        double part = 0; // adımın ne kadarı bitti
    };
    // op: işlem sırası, fraction: işlem yolunun biten bölümü (0-1), p: takımın programdaki yeri (NaN: yalnız yola göre)
    At find(int op, double fraction, const QVector3D &p) const;
    const nc::Program &program() const { return m_program; }
    // Grafik ekranı için seyreltilmiş yol
    struct Seg {
        bool rapid = false;
        QVector3D a, b;
    };
    const std::vector<Seg> &graph() const { return m_graph; }
    int graphIndex(int step) const;
    bool empty() const { return m_program.steps.empty(); }

private:
    struct Op {
        std::vector<int> steps;
        std::vector<double> end;  // adımın sonuna kadar yol
    };
    nc::Program m_program;
    std::vector<Op> m_ops;
    std::vector<Seg> m_graph;
    std::vector<int> m_graphFirst;  // grafik parçasının ilk adımı
};
