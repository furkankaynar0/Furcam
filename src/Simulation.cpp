#include "Simulation.h"
#include "StockBody.h"

#include <algorithm>
#include <limits>
#include <cmath>

namespace {

struct ToolShape {
    double R = 5, rc = 0, flat = 5;
    double shankR = 5, flute = 20, stickout = 40, holderR = 25;
    // Takım ucunun bu yarıçapta ne kadar yukarıda olduğu
    // T kanal / lolipop / kırlangıç: kesen kısmın boyu. Bunun üstünde kalan malzeme (çıkıntı) yalnız boyunla kesilir
    double cap = -1, neckR = 0;
    bool passes(double rho, double h, double tipZ) const { return cap > 0 && rho > neckR && h > tipZ + cap + 0.05; }
    double vTipR = -1, vCot = 0;  // Gravür (V uç), matkap, pah: vTipR >= 0 ise koni profili
    double tip = 0;               // matkap: koni ucun boyu
    double up(double rho) const {
        if (vTipR >= 0) return rho <= vTipR ? 0.0 : (rho - vTipR) * vCot;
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
    if (t.type == ToolType::Engraver) {
        s.vTipR = std::clamp(t.smallDiameter / 2.0, 0.0, s.R);
        s.vCot = 1.0 / std::tan(std::clamp(t.pointAngle, 5.0, 175.0) / 2.0 * 3.14159265358979323846 / 180.0);
    }
    // Matkap, punta, havşa ve pah takımının ucu konidir: düz uç sayılırsa her punta ve pah "dalma" görünür
    if (const bool drill = t.type == ToolType::Drill; drill || t.type == ToolType::CenterDrill || t.type == ToolType::Countersink || t.type == ToolType::Chamfer) {
        // punta matkabında küçük çap öndeki pilottur, koniyi genişletmez
        s.vTipR = drill || t.type == ToolType::CenterDrill ? 0.0 : std::clamp(t.smallDiameter / 2.0, 0.0, s.R);
        s.vCot = 1.0 / std::tan(std::clamp(t.pointAngle, 30.0, 179.0) / 2.0 * 3.14159265358979323846 / 180.0);
        if (drill) s.tip = s.R * s.vCot;
    }
    s.shankR = t.shankDiameter / 2.0;
    s.flute = t.fluteLength;
    if (t.type == ToolType::TSlot || t.type == ToolType::Lollipop || t.type == ToolType::Dovetail) {
        s.neckR = std::min(s.R, t.smallDiameter > 0.05 ? t.smallDiameter / 2.0 : s.shankR);
        if (t.type == ToolType::Lollipop) s.rc = s.R, s.flat = 0;
        s.cap = t.type == ToolType::Lollipop ? s.R + std::sqrt(std::max(0.0, s.R * s.R - s.neckR * s.neckR)) : std::max(0.2, t.fluteLength);
        s.shankR = s.neckR;
        s.flute = s.cap;
    }
    s.stickout = t.stickout;
    s.holderR = t.holder.noseDiameter / 2.0;
    return s;
}

// Tek hareketin malzeme kaldırması ve sap / tutucu denetimi (simülasyon ve oynatma ortak)
struct Cutter {
    HeightMap &st;
    float topZ;
    struct Hits {
        bool rapid = false, shank = false, holder = false;
        QVector3D at;
    };
    Hits move(const ToolShape &ts, const QVector3D &a, const QVector3D &b, bool rapid) {
        Hits hit;
        const double res = st.res;
        if (std::min(a.z(), b.z()) >= topZ) return hit;
        const int rr = static_cast<int>(std::ceil(ts.R / res));
        const double R2 = ts.R * ts.R;
        auto cellOf = [&](double x, double y, int &i, int &j) {
            i = static_cast<int>(std::lround((x - st.x0) / res));
            j = static_cast<int>(std::lround((y - st.y0) / res));
        };
        bool rapidHit = false;
        if (std::abs(b.z() - a.z()) < 1e-4f) {
            const double ax = a.x(), ay = a.y(), dx = b.x() - ax, dy = b.y() - ay;
            const double len2 = dx * dx + dy * dy;
            const float z0 = a.z();
            int i0, j0, i1, j1;
            cellOf(std::min(a.x(), b.x()) - ts.R, std::min(a.y(), b.y()) - ts.R, i0, j0);
            cellOf(std::max(a.x(), b.x()) + ts.R, std::max(a.y(), b.y()) + ts.R, i1, j1);
            i0 = std::max(i0 - 1, 0);
            j0 = std::max(j0 - 1, 0);
            i1 = std::min(i1 + 1, st.nx - 1);
            j1 = std::min(j1 + 1, st.ny - 1);
            for (int j = j0; j <= j1; ++j) {
                const double py = st.yAt(j) - ay;
                float *row = &st.z[static_cast<size_t>(j) * st.nx];
                for (int i = i0; i <= i1; ++i) {
                    if (row[i] <= z0 + 1e-4f) continue;
                    const double px = st.xAt(i) - ax;
                    double t = len2 > 1e-12 ? (px * dx + py * dy) / len2 : 0.0;
                    t = std::clamp(t, 0.0, 1.0);
                    const double ex = px - t * dx, ey = py - t * dy;
                    const double d2 = ex * ex + ey * ey;
                    if (d2 > R2) continue;
                    const float zc = static_cast<float>(z0 + ts.up(std::sqrt(d2)));
                    float &h = row[i];
                    if (h > zc + 1e-4f && !ts.passes(std::sqrt(d2), h, z0)) {
                        if (rapid && h > zc + 0.02f) rapidHit = true;
                        h = zc;
                    }
                }
            }
        } else {
            const double L = (b - a).length();
            const int n = std::max(1, static_cast<int>(std::ceil(L / res)));
            for (int s2 = 0; s2 <= n; ++s2) {
                const QVector3D p = a + (b - a) * (float(s2) / n);
                if (p.z() >= topZ) continue;
                int ci, cj;
                cellOf(p.x(), p.y(), ci, cj);
                const float pz = p.z();
                const double px = p.x(), py = p.y();
                const int i0 = std::max(ci - rr, 0), i1 = std::min(ci + rr, st.nx - 1);
                const int j0 = std::max(cj - rr, 0), j1 = std::min(cj + rr, st.ny - 1);
                for (int j = j0; j <= j1; ++j) {
                    const double ey = st.yAt(j) - py;
                    float *row = &st.z[static_cast<size_t>(j) * st.nx];
                    for (int i = i0; i <= i1; ++i) {
                        float &h = row[i];
                        if (h <= pz + 1e-4f) continue;
                        const double ex = st.xAt(i) - px;
                        const double d2 = ex * ex + ey * ey;
                        if (d2 > R2) continue;
                        const float zc = static_cast<float>(pz + ts.up(std::sqrt(d2)));
                        if (h > zc + 1e-4f && !ts.passes(std::sqrt(d2), h, pz)) {
                            if (rapid && h > zc + 0.02f) rapidHit = true;
                            h = zc;
                        }
                    }
                }
            }
        }
        hit.rapid = rapidHit;
        hit.at = b;
        // Sap ve tutucu kontrolü: hareket boyunca yaklaşık 1 mm aralıkla
        if (!rapid && (std::min(a.z(), b.z()) + ts.flute < topZ)) {
            const int hstep = std::max(1, static_cast<int>(std::lround(1.0 / res)));
            const int hr = static_cast<int>(std::ceil(std::max(ts.holderR, ts.shankR) / res));
            const double L = (b - a).length();
            const int n = std::max(1, static_cast<int>(std::ceil(L / 1.0)));
            for (int s2 = 0; s2 <= n && !(hit.shank && hit.holder); ++s2) {
                const QVector3D p = a + (b - a) * (float(s2) / n);
                const double shankBottom = p.z() + ts.flute, holderBottom = p.z() + ts.stickout;
                int ci, cj;
                cellOf(p.x(), p.y(), ci, cj);
                const bool checkShank = !hit.shank && shankBottom + 0.05 < topZ;
                const bool checkHolder = !hit.holder && holderBottom + 0.05 < topZ;
                if (!checkShank && !checkHolder) continue;
                bool sh = false, ho = false;
                for (int dj = -hr; dj <= hr; dj += hstep)
                    for (int di = -hr; di <= hr; di += hstep) {
                        const int i = ci + di, j = cj + dj;
                        if (!st.inside(i, j)) continue;
                        const double h = st.at(i, j);
                        if (h <= shankBottom + 0.05 && h <= holderBottom + 0.05) continue;
                        const double rho = std::hypot(st.xAt(i) - p.x(), st.yAt(j) - p.y());
                        if (checkShank && rho <= ts.shankR && h > shankBottom + 0.05) sh = true;
                        if (checkHolder && rho <= ts.holderR && h > holderBottom + 0.05) ho = true;
                    }
                if (sh && !hit.shank) hit.shank = true, hit.at = p;
                if (ho && !hit.holder) hit.holder = true, hit.at = p;
            }
        }
        return hit;
    }
};

// Ham parça ağı (üst yüzey + yan duvarlar). colOf: blok rengi (sapma verilmişse en kötü sapma)
Mesh stockMesh(const HeightMap &st, const std::vector<float> *dev, const std::function<QVector3D(float)> &colOf, double maxCells) {
    const int step = std::max(1, static_cast<int>(std::ceil(std::sqrt(double(st.nx) * st.ny / maxCells))));
    std::vector<int> gi, gj;
    for (int i = 0; i < st.nx - 1; i += step) gi.push_back(i);
    gi.push_back(st.nx - 1);
    for (int j = 0; j < st.ny - 1; j += step) gj.push_back(j);
    gj.push_back(st.ny - 1);
    Mesh m;
    m.name = QStringLiteral("simulasyon");
    const size_t cells = (gi.size() - 1) * (gj.size() - 1);
    m.triangles.reserve(cells * 2 + 4 * (gi.size() + gj.size()));
    m.colors.reserve(m.triangles.capacity());
    auto blockDev = [&](int i0, int i1, int j0, int j1) {
        float lo = std::numeric_limits<float>::max(), hi = -std::numeric_limits<float>::max();
        for (int j = j0; j < std::max(j1, j0 + 1); ++j)
            for (int i = i0; i < std::max(i1, i0 + 1); ++i) {
                const float d = (*dev)[static_cast<size_t>(j) * st.nx + i];
                lo = std::min(lo, d);
                hi = std::max(hi, d);
            }
        return lo < -0.03f ? lo : hi;
    };
    auto P = [&](int i, int j) { return QVector3D(float(st.xAt(i)), float(st.yAt(j)), st.at(i, j)); };
    for (size_t b = 0; b + 1 < gj.size(); ++b)
        for (size_t a = 0; a + 1 < gi.size(); ++a) {
            const int i = gi[a], i2 = gi[a + 1], j = gj[b], j2 = gj[b + 1];
            const QVector3D c = colOf(dev ? blockDev(i, i2, j, j2) : 0.0f);
            const float fz = static_cast<float>(st.floorZ) + 1e-4f;
            auto atFloor = [&](const QVector3D &a, const QVector3D &b, const QVector3D &d) { return a.z() <= fz && b.z() <= fz && d.z() <= fz; };
            if (!atFloor(P(i, j), P(i2, j), P(i2, j2))) {
                m.triangles.push_back({{P(i, j), P(i2, j), P(i2, j2)}, {}});
                m.colors.push_back(c);
            }
            if (!atFloor(P(i, j), P(i2, j2), P(i, j2))) {
                m.triangles.push_back({{P(i, j), P(i2, j2), P(i, j2)}, {}});
                m.colors.push_back(c);
            }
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
    const int jl = st.ny - 1, il = st.nx - 1;
    for (size_t a = 0; a + 1 < gi.size(); ++a) {
        const int i = gi[a], i2 = gi[a + 1];
        quad(B(P(i, 0)), B(P(i2, 0)), P(i2, 0), P(i, 0));
        quad(B(P(i2, jl)), B(P(i, jl)), P(i, jl), P(i2, jl));
    }
    for (size_t b = 0; b + 1 < gj.size(); ++b) {
        const int j = gj[b], j2 = gj[b + 1];
        quad(B(P(0, j2)), B(P(0, j)), P(0, j), P(0, j2));
        quad(B(P(il, j)), B(P(il, j2)), P(il, j2), P(il, j));
    }
    m.recomputeNormals();
    return m;
}

}  // namespace

SimResult simulate(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res, double remainingTol,
                   const SimProgress &progress) {
    SimResult r;
    if (!ctx.stock.valid) return r;
    HeightMap &st = r.stock;
    rasterStock(st, ctx.stock, ctx.stockCyl, ctx.stockC, ctx.stockR, ctx.stockInnerR, ctx.stockBody.get(), res);
    const float topZ = ctx.stock.max.z();
    const std::vector<float> initial = st.z;

    auto note = [&](const QString &m) {
        if (r.messages.size() < 12) r.messages << m;
    };

    // İlerleme: hareket sayısına göre (iptal edilirse false döner)
    size_t totalMoves = 0, doneMoves = 0;
    for (const Operation *op : ops)
        if (op) totalMoves += op->path.moves.size();
    auto report = [&]() {
        if (!progress) return true;
        const double f = totalMoves ? 0.85 * double(doneMoves) / double(totalMoves) : 0.0;
        if (!progress(f)) {
            r.cancelled = true;
            return false;
        }
        return true;
    };

    // Kör delikte matkabın koni ucu düz dibin altına taşabilir (tam çap derinliği): uç boyu kadarı dalma sayılmaz
    std::vector<float> tipAllow, was;
    if (ctx.tools && std::any_of(ops.begin(), ops.end(), [&](const Operation *op) {
            return op && std::any_of(ctx.tools->tools.begin(), ctx.tools->tools.end(), [op](const Tool &t) { return t.number == op->p.toolNumber && t.type == ToolType::Drill; });
        }))
        tipAllow.assign(st.z.size(), 0.0f);

    Cutter cutter{st, topZ};
    for (const Operation *op : ops) {
        if (r.cancelled) break;
        if (!op || op->path.moves.empty()) continue;
        const Tool *tool = nullptr;
        if (ctx.tools)
            for (const Tool &t : ctx.tools->tools)
                if (t.number == op->p.toolNumber) tool = &t;
        if (!tool) {
            doneMoves += op->path.moves.size();
            continue;
        }
        const ToolShape ts = shapeOf(*tool);
        int opRapid = 0, opShank = 0, opHolder = 0;
        const auto &mv = op->path.moves;
        if (!tipAllow.empty()) was = st.z;
        for (size_t k = 1; k < mv.size(); ++k) {
            if ((k & 255) == 0) {
                doneMoves += 256;
                if (!report()) break;
            }
            const bool rapid = mv[k].type == Move::Rapid;
            const Cutter::Hits h = cutter.move(ts, mv[k - 1].p, mv[k].p, rapid);
            if (h.shank && opShank++ == 0)
                note(QStringLiteral("%1: T%2 sapı malzemeye sürtüyor (X%3 Y%4 Z%5). Daha uzun kesme boylu takım kullanın.")
                         .arg(op->name).arg(tool->number).arg(h.at.x(), 0, 'f', 1).arg(h.at.y(), 0, 'f', 1).arg(h.at.z(), 0, 'f', 1));
            if (h.holder && opHolder++ == 0)
                note(QStringLiteral("%1: T%2 tutucusu (%3) malzemeye çarpıyor (X%4 Y%5 Z%6). Takımı daha uzun bağlayın.")
                         .arg(op->name).arg(tool->number).arg(tool->holder.name).arg(h.at.x(), 0, 'f', 1).arg(h.at.y(), 0, 'f', 1).arg(h.at.z(), 0, 'f', 1));
            if (h.rapid && opRapid++ == 0)
                note(QStringLiteral("%1: hızlı harekette (G00) malzemeye çarpma, X%2 Y%3 Z%4 yakınında.")
                         .arg(op->name).arg(mv[k].p.x(), 0, 'f', 1).arg(mv[k].p.y(), 0, 'f', 1).arg(mv[k].p.z(), 0, 'f', 1));
        }
        doneMoves = std::min(totalMoves, doneMoves + (mv.size() & 255));
        for (size_t k = 0; k < tipAllow.size(); ++k)
            if (st.z[k] != was[k]) tipAllow[k] = float(ts.tip);
        r.rapidCollisions += opRapid;
        r.shankCollisions += opShank;
        r.holderCollisions += opHolder;
    }
    if (r.cancelled || !report()) return r;

    // Kopan parça: kütük tabanına kadar kesilen hücreler malzemeyi ayırır. Malzeme olan hücrelerin bağlı
    // bileşenleri bulunur; en büyüğü dışındakiler kütükten kopmuş sayılır (bağlanmazsa düşer / fırlar)
    {
        const float fz = float(st.floorZ) + 0.01f;
        std::vector<int> comp(st.z.size(), -1);
        std::vector<size_t> sizes;
        std::vector<size_t> stack;
        for (size_t s0 = 0; s0 < st.z.size(); ++s0) {
            if (comp[s0] >= 0 || st.z[s0] <= fz || initial[s0] <= fz) continue;
            const int id = int(sizes.size());
            size_t n = 0;
            stack.push_back(s0);
            comp[s0] = id;
            while (!stack.empty()) {
                const size_t c = stack.back();
                stack.pop_back();
                ++n;
                const int ci = int(c % size_t(st.nx)), cj = int(c / size_t(st.nx));
                const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; ++k) {
                    const int ni = ci + di[k], nj = cj + dj[k];
                    if (ni < 0 || nj < 0 || ni >= st.nx || nj >= st.ny) continue;
                    const size_t q = size_t(nj) * size_t(st.nx) + size_t(ni);
                    if (comp[q] >= 0 || st.z[q] <= fz) continue;
                    comp[q] = id;
                    stack.push_back(q);
                }
            }
            sizes.push_back(n);
        }
        if (sizes.size() > 1) {
            const size_t big = size_t(std::max_element(sizes.begin(), sizes.end()) - sizes.begin());
            for (size_t k = 0; k < sizes.size(); ++k)
                if (k != big && sizes[k] >= 4) {
                    ++r.loosePieces;
                    r.looseArea += double(sizes[k]) * res * res;
                }
        }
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
                    // Dik duvar hücreleri: hücre alanındaki model noktalarının en alçağı (duvar çizgisi ara değeri yanlış oyma göstermesin)
                    const int hi = static_cast<int>(std::lround((x - hm.x0) / hm.res)), hj = static_cast<int>(std::lround((y - hm.y0) / hm.res));
                    double fMin = 1e30, fMax = -1e30;
                    for (int dj = -2; dj <= 2; ++dj)
                        for (int di = -2; di <= 2; ++di)
                            if (hm.inside(hi + di, hj + dj)) {
                                fMin = std::min<double>(fMin, hm.at(hi + di, hj + dj));
                                fMax = std::max<double>(fMax, hm.at(hi + di, hj + dj));
                            }
                    if (fMax - fMin > 1.0) mzLo = std::min(mzLo, fMin);
                }
                const double d = st.at(i, j) - mz;
                double dLo = st.at(i, j) - mzLo;
                // Boydan boya delik / dış boşluk: altta parça yok, matkap ucunun tabandan taşması dalma değildir
                if (mzLo <= ctx.model.min.z() + 0.02) dLo = std::max(dLo, 0.0);
                if (!tipAllow.empty() && dLo < 0) dLo = std::min(0.0, dLo + double(tipAllow[static_cast<size_t>(j) * st.nx + i]));
                dev[static_cast<size_t>(j) * st.nx + i] = static_cast<float>(dLo < -0.03 ? dLo : std::max(d, -0.029));
                if (dLo < -0.03) {
                    ++r.gougeCells;
                    r.maxGouge = std::max(r.maxGouge, -dLo);
                }
                r.maxRemaining = std::max(r.maxRemaining, d);
            }
    }
    if (progress && !progress(0.95)) {
        r.cancelled = true;
        return r;
    }

    // Renkli sonuç ağı (üst yüzey + yan duvarlar). Çok ince ızgarada ekran ağı seyreltilir (en fazla ~600 bin hücre).
    auto colOf = [&](float d) {
        if (!r.hasModel) return QVector3D(0.72f, 0.74f, 0.78f);
        if (d < -0.03f) return QVector3D(0.92f, 0.22f, 0.22f);  // oyma
        if (d > remainingTol) {
            const float t = std::min(1.0f, (d - float(remainingTol)) / 3.0f);
            return QVector3D(0.35f - 0.2f * t, 0.6f - 0.25f * t, 0.95f);  // kalan malzeme: açık mavi → koyu mavi
        }
        return QVector3D(0.35f, 0.8f, 0.4f);  // tamam
    };
    r.mesh = stockMesh(st, r.hasModel ? &dev : nullptr, colOf, 6.0e5);
    return r;
}

// ---------------------------------------------------------------- SimPlayback
struct SimPlayback::Impl {
    struct Seg {
        int op;
        int mv;  // işlemin hareket listesindeki sıra (b noktası)
        QVector3D a, b;
        bool rapid;
        double s0, len;
    };
    struct OpInfo {
        QString name;
        int tool = -1;  // tools içinde sıra
    };
    std::vector<Seg> segs;
    std::vector<OpInfo> ops;
    std::vector<Tool> tools;
    std::vector<ToolShape> shapes;
    Bounds stock;
    bool cyl = false;
    QPointF cylC;
    double cylR = 0, cylRi = 0;
    double res = 0.5;
    std::shared_ptr<const Mesh> body;  // gerçek kütük
    HeightMap start, st;               // kesilmemiş kütük, güncel kütük
    float topZ = 0;
    double total = 0;
    double pos = 0;
    size_t k = 0;       // İşlenmekte olan parça
    QVector3D cutPt;    // Bu parçada kesilen son nokta
    QVector3D tip;

    void reset() {
        if (start.z.empty()) rasterStock(start, stock, cyl, cylC, cylR, cylRi, body.get(), res);
        st = start;
        k = 0;
        pos = 0;
        cutPt = segs.empty() ? QVector3D() : segs[0].a;
        tip = cutPt;
    }
    void cut(const Seg &g, const QVector3D &a, const QVector3D &b) {
        const int ti = ops[g.op].tool;
        if (ti < 0 || !stock.valid) return;
        Cutter c{st, topZ};
        c.move(shapes[ti], a, b, g.rapid);
    }
};

SimPlayback::SimPlayback(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double res) : d(std::make_unique<Impl>()) {
    d->stock = ctx.stock;
    d->cyl = ctx.stockCyl;
    d->cylC = ctx.stockC;
    d->cylR = ctx.stockR;
    d->cylRi = ctx.stockInnerR;
    d->body = ctx.stockBody;
    d->res = res;
    d->topZ = ctx.stock.valid ? ctx.stock.max.z() : 0.0f;
    for (const Operation *op : ops) {
        if (!op) continue;
        Impl::OpInfo info;
        info.name = op->name;
        if (ctx.tools)
            for (const Tool &t : ctx.tools->tools)
                if (t.number == op->p.toolNumber) {
                    d->tools.push_back(t);
                    d->shapes.push_back(shapeOf(t));
                    info.tool = int(d->tools.size()) - 1;
                    break;
                }
        const int oi = int(d->ops.size());
        d->ops.push_back(info);
        const auto &mv = op->path.moves;
        for (size_t i = 1; i < mv.size(); ++i) {
            const double L = (mv[i].p - mv[i - 1].p).length();
            if (L < 1e-6) continue;
            d->segs.push_back({oi, int(i), mv[i - 1].p, mv[i].p, mv[i].type == Move::Rapid, d->total, L});
            d->total += L;
        }
    }
    d->reset();
}

SimPlayback::~SimPlayback() = default;
double SimPlayback::totalLength() const { return d->total; }
double SimPlayback::position() const { return d->pos; }
int SimPlayback::segmentCount() const { return int(d->segs.size()); }
QVector3D SimPlayback::toolPosition() const { return d->tip; }

void SimPlayback::seek(double s) {
    s = std::clamp(s, 0.0, d->total);
    if (d->segs.empty()) return;
    if (s < d->pos - 1e-9) d->reset();
    while (d->k < d->segs.size()) {
        const Impl::Seg &g = d->segs[d->k];
        if (g.s0 + g.len <= s + 1e-9) {
            d->cut(g, d->cutPt, g.b);
            ++d->k;
            d->cutPt = d->k < d->segs.size() ? d->segs[d->k].a : g.b;
            d->tip = g.b;
            continue;
        }
        const QVector3D q = g.a + (g.b - g.a) * float((s - g.s0) / g.len);
        d->cut(g, d->cutPt, q);
        d->cutPt = q;
        d->tip = q;
        break;
    }
    d->pos = s;
}

int SimPlayback::currentOpIndex() const {
    if (d->segs.empty()) return -1;
    return d->segs[std::min(d->k, d->segs.size() - 1)].op;
}
const Tool *SimPlayback::currentTool() const {
    const int oi = currentOpIndex();
    if (oi < 0 || d->ops[oi].tool < 0) return nullptr;
    return &d->tools[d->ops[oi].tool];
}
QString SimPlayback::currentOpName() const {
    const int oi = currentOpIndex();
    return oi < 0 ? QString() : d->ops[oi].name;
}
int SimPlayback::opCount() const { return int(d->ops.size()); }
double SimPlayback::opStart(int op) const {
    for (const Impl::Seg &g : d->segs)
        if (g.op == op) return g.s0;
    return -1;
}
double SimPlayback::opEnd(int op) const {
    for (auto it = d->segs.rbegin(); it != d->segs.rend(); ++it)
        if (it->op == op) return it->s0 + it->len;
    return -1;
}
int SimPlayback::currentMoveIndex() const {
    if (d->segs.empty()) return -1;
    return d->segs[std::min(d->k, d->segs.size() - 1)].mv;
}
double SimPlayback::moveStart(int op, int move) const {
    // move: hedef hareket; o harekete giden parçanın başı (hareketin kendisi atlanmışsa sonraki)
    const auto it = std::lower_bound(d->segs.begin(), d->segs.end(), std::make_pair(op, move), [](const Impl::Seg &g, const std::pair<int, int> &k) {
        return g.op < k.first || (g.op == k.first && g.mv < k.second);
    });
    if (it == d->segs.end()) return d->total;
    return it->s0;
}
bool SimPlayback::currentRapid() const {
    if (d->segs.empty()) return false;
    return d->segs[std::min(d->k, d->segs.size() - 1)].rapid;
}

Mesh SimPlayback::stockMesh(double maxCells) const {
    if (!d->stock.valid) return {};
    const HeightMap &st = d->st;
    std::vector<float> dev(st.z.size());
    for (size_t i = 0; i < dev.size(); ++i) dev[i] = d->topZ - st.z[i];
    auto colOf = [](float cutDepth) {
        if (cutDepth < 0.01f) return QVector3D(0.50f, 0.515f, 0.54f);  // dokunulmamış: mat ham çelik
        return QVector3D(0.80f, 0.86f, 0.93f);                      // işlenmiş yüzey: parlak metal
    };
    return ::stockMesh(st, &dev, colOf, maxCells);
}
