#include "PathTransform.h"

#include <algorithm>
#include <cmath>

namespace pathxf {

QVector3D mapPoint(const OpParams &p, int k, const QVector3D &v) {
    if (k == 0 || p.xfMode == 0) return v;
    switch (p.xfMode) {
    case 1:
        return v + QVector3D(float(k * p.xfDx), float(k * p.xfDy), float(k * p.xfDz));
    case 2: {
        const double a = k * p.xfAngle * 3.14159265358979323846 / 180.0;
        const double c = std::cos(a), s = std::sin(a);
        const double x = v.x() - p.xfCx, y = v.y() - p.xfCy;
        return QVector3D(float(p.xfCx + c * x - s * y), float(p.xfCy + s * x + c * y), v.z());
    }
    case 3:
        if (p.xfMirror == 0) return QVector3D(v.x(), float(2 * p.xfCy - v.y()), v.z());
        return QVector3D(float(2 * p.xfCx - v.x()), v.y(), v.z());
    default:
        return v;
    }
}

static QPointF map2(const OpParams &p, int k, const QPointF &q) {
    const QVector3D r = mapPoint(p, k, QVector3D(float(q.x()), float(q.y()), 0.f));
    return {r.x(), r.y()};
}

void apply(Operation &op, double clearZ) {
    const OpParams &p = op.p;
    if (p.xfMode < 1 || p.xfMode > 3 || op.path.empty()) return;
    const int copies = p.xfMode == 3 ? 1 : std::clamp(p.xfCopies, 1, 500);
    const int first = p.xfKeepOrig ? 0 : 1;
    const Toolpath src = op.path;
    Toolpath out;
    out.notes = src.notes;

    // Delik çevrimleri: her çevrimin delik noktaları kopyalanır
    if (!src.cycles.empty()) {
        for (DrillCycle c : src.cycles) {
            std::vector<QPointF> holes;
            std::vector<double> dias;
            for (int k = first; k <= copies; ++k)
                for (size_t i = 0; i < c.holes.size(); ++i) {
                    holes.push_back(map2(p, k, c.holes[i]));
                    if (i < c.dias.size()) dias.push_back(c.dias[i]);
                }
            c.holes = std::move(holes);
            if (!c.dias.empty()) c.dias = std::move(dias);
            out.cycles.push_back(std::move(c));
        }
    }

    if (!src.moves.empty()) {
        float zc = float(clearZ);
        for (const Move &m : src.moves) zc = std::max(zc, m.p.z());
        for (int k = first; k <= copies; ++k) {
            if (!out.moves.empty()) {
                // Önceki kopyanın sonundan güvenli yüksekliğe çık, sonraki kopyanın başına hızlı geç
                const QVector3D last = out.moves.back().p;
                if (last.z() < zc - 1e-4f) out.moves.push_back({Move::Rapid, QVector3D(last.x(), last.y(), zc)});
                const QVector3D s0 = mapPoint(p, k, src.moves.front().p);
                out.moves.push_back({Move::Rapid, QVector3D(s0.x(), s0.y(), zc)});
            }
            const size_t start = out.moves.size();
            for (const Move &m : src.moves) {
                Move n = m;
                n.p = mapPoint(p, k, m.p);
                out.moves.push_back(n);
            }
            if (k > first && start < out.moves.size()) out.moves[start].type = Move::Rapid;  // kopya başı hep hızlı
            for (const auto &c : src.codes) out.codes.push_back({start + c.first, c.second});
            for (const QVector3D &d : src.preDrill) out.preDrill.push_back(mapPoint(p, k, d));
        }
        // Tek kopya (yalnız taşınan / aynalanan yol) seviyeleri korur; kopyalarla seviye altprogramı yazılmaz
        if (first == 1 && copies == 1) out.levelStarts = src.levelStarts;
    }
    const QString what = p.xfMode == 1 ? QStringLiteral("Taşı") : p.xfMode == 2 ? QStringLiteral("Döndür") : QStringLiteral("Aynala");
    out.notes << QStringLiteral("%1: %2 kopya%3").arg(what).arg(copies).arg(p.xfKeepOrig ? QStringLiteral(" + asıl yol") : QString());
    if (p.xfMode == 3) op.warnings << QStringLiteral("Aynalanan yolda kesim yönü tersine döner (eş yönlü ↔ zıt yönlü).");
    if (!src.cycles.empty() && p.xfMode == 1 && p.xfDz != 0) op.warnings << QStringLiteral("Delik çevriminde Z taşıma uygulanmaz, yalnız X Y.");
    op.path = std::move(out);
}

}  // namespace pathxf
