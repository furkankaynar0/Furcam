#include "NcTrack.h"

#include <algorithm>
#include <climits>
#include <cmath>

NcTrack::NcTrack(const QString &code, nc::Dialect dialect, const std::vector<int> &opLines) : m_program(nc::read(code, dialect)) {
    m_ops.resize(opLines.size());
    // Satır -> işlem: başlığı bu satırda ya da üstünde olan son işlem
    std::vector<std::pair<int, int>> starts;
    for (size_t i = 0; i < opLines.size(); ++i)
        if (opLines[i] >= 0) starts.push_back({opLines[i], int(i)});
    std::sort(starts.begin(), starts.end());
    for (size_t i = 0; i < m_program.steps.size(); ++i) {
        const nc::Step &s = m_program.steps[i];
        if (s.loop > 0) continue;
        auto it = std::upper_bound(starts.begin(), starts.end(), std::pair<int, int>(s.line, INT_MAX));
        if (it == starts.begin()) continue;
        Op &o = m_ops[size_t(std::prev(it)->second)];
        o.steps.push_back(int(i));
        o.end.push_back((o.end.empty() ? 0 : o.end.back()) + double((s.to - s.from).length()));
    }
    const size_t stride = m_program.steps.size() / 3000 + 1;
    for (size_t i = 0, n = 0; i < m_program.steps.size(); ++i) {
        const nc::Step &s = m_program.steps[i];
        const bool rapid = s.type == nc::Step::Rapid;
        if (m_graph.empty() || m_graph.back().rapid != rapid || ++n >= stride) {
            m_graph.push_back({rapid, s.from, s.to});
            m_graphFirst.push_back(int(i));
            n = 0;
        } else
            m_graph.back().b = s.to;
    }
}

int NcTrack::graphIndex(int step) const {
    return std::max(0, int(std::upper_bound(m_graphFirst.begin(), m_graphFirst.end(), step) - m_graphFirst.begin()) - 1);
}

NcTrack::At NcTrack::find(int op, double fraction, const QVector3D &p) const {
    At r;
    if (op < 0 || op >= int(m_ops.size()) || m_ops[size_t(op)].steps.empty()) return r;
    const Op &o = m_ops[size_t(op)];
    const double L = std::max(1e-9, o.end.back()), want = std::clamp(fraction, 0.0, 1.0) * L;
    const bool blind = std::isnan(p.x());  // C ekseni: kodun yeri parçayla döner, konum karşılaştırılmaz
    double best = 1e30, bestGap = 1e30, bestPart = 0;
    size_t bestAt = 0;
    const auto scan = [&](double from, double to) {
        for (size_t k = size_t(std::lower_bound(o.end.begin(), o.end.end(), from) - o.end.begin()); k < o.steps.size(); ++k) {
            const double a = k ? o.end[k - 1] : 0;
            if (a > to) break;
            const nc::Step &s = m_program.steps[size_t(o.steps[k])];
            const QVector3D d = s.to - s.from;
            const float dd = d.lengthSquared();
            const double t = blind ? std::clamp((want - a) / std::max(1e-9, o.end[k] - a), 0.0, 1.0) : dd > 1e-12f ? std::clamp(double(QVector3D::dotProduct(p - s.from, d) / dd), 0.0, 1.0) : 1;
            const double gap = blind ? 0 : double((s.from + d * float(t) - p).length()), score = gap + std::abs(a + t * (o.end[k] - a) - want) * 5e-4;
            if (score < best) best = score, bestGap = gap, bestAt = k, bestPart = t;
        }
    };
    const double w = L * 0.04 + 30;  // iki yolun boyu birebir aynı değil: yaklaşmalar koda ayrı yazılır
    scan(want - w, want + w);
    if (bestGap > 0.5) scan(0, L);
    r.step = o.steps[bestAt];
    r.line = m_program.steps[size_t(r.step)].line;
    r.part = bestPart;
    // Satır bitti ise sıradaki satır
    size_t k = bestAt;
    if (bestPart > 0.9999 && k + 1 < o.steps.size()) ++k;
    size_t e = k;
    while (e + 1 < o.steps.size() && m_program.steps[size_t(o.steps[e + 1])].line == m_program.steps[size_t(o.steps[k])].line) ++e;
    const double here = (bestAt ? o.end[bestAt - 1] : 0) + bestPart * (o.end[bestAt] - (bestAt ? o.end[bestAt - 1] : 0));
    r.left = std::max(0.0, o.end[e] - here) / L;
    return r;
}
