#include "Simulation.h"

#include <algorithm>
#include <cmath>

namespace {

struct ToolShape {
    double R = 5, rc = 0, flat = 5;
    double shankR = 5, flute = 20, stickout = 40, holderR = 25;
    // Takım ucunun bu yarıçapta ne kadar yukarıda olduğu
    double up(double rho) const {
        if (rho <= flat || rc <= 0) return 0;
        const double u = rho - flat;
        return rc - std::sqrt(std::max(0.0, rc * rc - u * u));
    }
};

ToolShape shapeOf(const Tool &t) {
    ToolShape s;
    s.R = t.diameter / 2.0;
    s.rc = t.type == ToolType::BallEndMill ? s.R : std::min(t.cornerRadius, s.R);
    s.flat = s.R - s.rc;
    s.shankR = t.shankDiameter / 2.0;
    s.flute = t.fluteLength;
    s.stickout = t.stickout;
    s.holderR = t.holder.noseDiameter / 2.0;
    return s;
}

}  // namespace

SimResult simulate(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res, double remainingTol) {
    SimResult r;
    if (!ctx.stock.valid) return r;
    HeightMap &st = r.stock;
    st.res = res;
    st.x0 = ctx.stock.min.x();
    st.y0 = ctx.stock.min.y();
    st.nx = static_cast<int>(std::ceil(ctx.stock.size().x() / res)) + 1;
    st.ny = static_cast<int>(std::ceil(ctx.stock.size().y() / res)) + 1;
    st.floorZ = ctx.stock.min.z();
    st.z.assign(static_cast<size_t>(st.nx) * st.ny, ctx.stock.max.z());
    const std::vector<float> initial = st.z;

    auto cellOf = [&](double x, double y, int &i, int &j) {
        i = static_cast<int>(std::lround((x - st.x0) / res));
        j = static_cast<int>(std::lround((y - st.y0) / res));
    };
    auto note = [&](const QString &m) {
        if (r.messages.size() < 12) r.messages << m;
    };

    for (const Operation *op : ops) {
        if (!op || op->path.moves.empty()) continue;
        const Tool *tool = nullptr;
        if (ctx.tools)
            for (const Tool &t : ctx.tools->tools)
                if (t.number == op->p.toolNumber) tool = &t;
        if (!tool) continue;
        const ToolShape ts = shapeOf(*tool);
        const int rr = static_cast<int>(std::ceil(ts.R / res));
        const int hr = static_cast<int>(std::ceil(std::max(ts.holderR, ts.shankR) / res));
        int opRapid = 0, opShank = 0, opHolder = 0;

        const auto &mv = op->path.moves;
        for (size_t k = 1; k < mv.size(); ++k) {
            const QVector3D a = mv[k - 1].p, b = mv[k].p;
            const bool rapid = mv[k].type == Move::Rapid;
            const double L = (b - a).length();
            const int n = std::max(1, static_cast<int>(std::ceil(L / (res * 0.5))));
            bool rapidHit = false, shankHit = false, holderHit = false;
            for (int s = 0; s <= n; ++s) {
                if (s == 0 && k > 1) continue;  // önceki hareketin sonu zaten işlendi
                const QVector3D p = a + (b - a) * (float(s) / n);
                int ci, cj;
                cellOf(p.x(), p.y(), ci, cj);
                for (int dj = -rr; dj <= rr; ++dj)
                    for (int di = -rr; di <= rr; ++di) {
                        const int i = ci + di, j = cj + dj;
                        if (!st.inside(i, j)) continue;
                        const double rho = std::hypot(st.xAt(i) - p.x(), st.yAt(j) - p.y());
                        if (rho > ts.R) continue;
                        const float zc = static_cast<float>(p.z() + ts.up(rho));
                        float &h = st.at(i, j);
                        if (h > zc + 1e-4f) {
                            if (rapid && h > zc + 0.02f) rapidHit = true;
                            h = zc;  // Malzeme kaldırılır (hızlı harekette de; çarpma ayrıca raporlanır)
                        }
                    }
                // Sap ve tutucu kontrolü (her 4 örnekte bir, hız için)
                if (!rapid && (s % 4 == 0)) {
                    const double shankBottom = p.z() + ts.flute, holderBottom = p.z() + ts.stickout;
                    for (int dj = -hr; dj <= hr; dj += 2)
                        for (int di = -hr; di <= hr; di += 2) {
                            const int i = ci + di, j = cj + dj;
                            if (!st.inside(i, j)) continue;
                            const double rho = std::hypot(st.xAt(i) - p.x(), st.yAt(j) - p.y());
                            const double h = st.at(i, j);
                            if (rho <= ts.shankR && h > shankBottom + 0.05 && !shankHit) {
                                shankHit = true;
                                if (opShank++ == 0)
                                    note(QStringLiteral("%1: T%2 sapı malzemeye sürtüyor (X%3 Y%4 Z%5). Daha uzun kesme boylu takım kullanın.")
                                             .arg(op->name).arg(tool->number).arg(p.x(), 0, 'f', 1).arg(p.y(), 0, 'f', 1).arg(p.z(), 0, 'f', 1));
                            }
                            if (rho <= ts.holderR && h > holderBottom + 0.05 && !holderHit) {
                                holderHit = true;
                                if (opHolder++ == 0)
                                    note(QStringLiteral("%1: T%2 tutucusu (%3) malzemeye çarpıyor (X%4 Y%5 Z%6). Takımı daha uzun bağlayın.")
                                             .arg(op->name).arg(tool->number).arg(tool->holder.name).arg(p.x(), 0, 'f', 1).arg(p.y(), 0, 'f', 1).arg(p.z(), 0, 'f', 1));
                            }
                        }
                }
            }
            if (rapidHit) {
                if (opRapid++ == 0)
                    note(QStringLiteral("%1: hızlı harekette (G00) malzemeye çarpma, X%2 Y%3 Z%4 yakınında.")
                             .arg(op->name).arg(b.x(), 0, 'f', 1).arg(b.y(), 0, 'f', 1).arg(b.z(), 0, 'f', 1));
            }
        }
        r.rapidCollisions += opRapid;
        r.shankCollisions += opShank;
        r.holderCollisions += opHolder;
    }

    // Kaldırılan hacim
    double vol = 0;
    for (size_t k = 0; k < st.z.size(); ++k) vol += (initial[k] - st.z[k]) * res * res;
    r.removedVolume = vol / 1000.0;

    // Model ile karşılaştırma
    std::vector<float> dev(st.z.size(), 0.0f);
    if (ctx.mesh && !ctx.mesh->empty()) {
        r.hasModel = true;
        const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, res * 0.5, 2.0, ctx.model.min.z());
        for (int j = 0; j < st.ny; ++j)
            for (int i = 0; i < st.nx; ++i) {
                const double x = st.xAt(i), y = st.yAt(j);
                // Dik duvarlarda hücre merkezi iki yüzey arasında kalabilir: oyma için hücre içindeki en alçak
                // model noktası, kalan malzeme için merkez kullanılır (yanlış alarmı önler)
                double mz = ctx.model.min.z(), mzLo = mz;
                if (x >= ctx.model.min.x() && x <= ctx.model.max.x() && y >= ctx.model.min.y() && y <= ctx.model.max.y()) {
                    mz = hm.sample(x, y);
                    mzLo = mz;
                    const double e = res * 0.45;
                    for (int c = 0; c < 4; ++c) mzLo = std::min<double>(mzLo, hm.sample(x + ((c & 1) ? e : -e), y + ((c & 2) ? e : -e)));
                }
                const double d = st.at(i, j) - mz;
                const double dLo = st.at(i, j) - mzLo;
                dev[static_cast<size_t>(j) * st.nx + i] = static_cast<float>(dLo < -0.03 ? dLo : std::max(d, -0.029));
                if (dLo < -0.03) {
                    ++r.gougeCells;
                    r.maxGouge = std::max(r.maxGouge, -dLo);
                }
                r.maxRemaining = std::max(r.maxRemaining, d);
            }
    }

    // Renkli sonuç ağı (üst yüzey + yan duvarlar + taban)
    Mesh &m = r.mesh;
    m.name = QStringLiteral("simulasyon");
    auto col = [&](size_t idx) {
        if (!r.hasModel) return QVector3D(0.72f, 0.74f, 0.78f);
        const float d = dev[idx];
        if (d < -0.03f) return QVector3D(0.92f, 0.22f, 0.22f);  // oyma
        if (d > remainingTol) {
            const float t = std::min(1.0f, (d - float(remainingTol)) / 3.0f);
            return QVector3D(0.35f - 0.2f * t, 0.6f - 0.25f * t, 0.95f);  // kalan malzeme: açık mavi → koyu mavi
        }
        return QVector3D(0.35f, 0.8f, 0.4f);  // tamam
    };
    auto P = [&](int i, int j) { return QVector3D(float(st.xAt(i)), float(st.yAt(j)), st.at(i, j)); };
    for (int j = 0; j + 1 < st.ny; ++j)
        for (int i = 0; i + 1 < st.nx; ++i) {
            const QVector3D c = col(static_cast<size_t>(j) * st.nx + i);
            m.triangles.push_back({{P(i, j), P(i + 1, j), P(i + 1, j + 1)}, {}});
            m.colors.push_back(c);
            m.triangles.push_back({{P(i, j), P(i + 1, j + 1), P(i, j + 1)}, {}});
            m.colors.push_back(c);
        }
    const float zb = static_cast<float>(st.floorZ);
    const QVector3D side(0.55f, 0.57f, 0.6f);
    auto quad = [&](QVector3D a, QVector3D b, QVector3D c, QVector3D d) {
        m.triangles.push_back({{a, b, c}, {}});
        m.colors.push_back(side);
        m.triangles.push_back({{a, c, d}, {}});
        m.colors.push_back(side);
    };
    auto B = [&](const QVector3D &p) { return QVector3D(p.x(), p.y(), zb); };
    for (int i = 0; i + 1 < st.nx; ++i) {
        quad(B(P(i, 0)), B(P(i + 1, 0)), P(i + 1, 0), P(i, 0));
        quad(B(P(i + 1, st.ny - 1)), B(P(i, st.ny - 1)), P(i, st.ny - 1), P(i + 1, st.ny - 1));
    }
    for (int j = 0; j + 1 < st.ny; ++j) {
        quad(B(P(0, j + 1)), B(P(0, j)), P(0, j), P(0, j + 1));
        quad(B(P(st.nx - 1, j)), B(P(st.nx - 1, j + 1)), P(st.nx - 1, j + 1), P(st.nx - 1, j));
    }
    m.recomputeNormals();
    return r;
}
