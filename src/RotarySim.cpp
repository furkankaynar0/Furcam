#include "RotarySim.h"
#include "SimSurface.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <thread>

namespace {
constexpr double kPi = 3.14159265358979323846;

struct Radial {
    int nT = 0, nX = 0;       // açı x X
    double x0 = 0, dx = 0.5;  // X ızgarası
    std::vector<float> r;
    float &at(int t, int i) { return r[size_t(t) * size_t(nX) + size_t(i)]; }
    float at(int t, int i) const { return r[size_t(t) * size_t(nX) + size_t(i)]; }
    double theta(int t) const { return 2 * kPi * t / nT; }
};

// Takım: düz (silindir) ya da küre uç. Konum makine koordinatında A eksenine göre (yt, zt: uç), parça A açısında.
struct ToolShape {
    double R = 5;
    bool ball = false;
};

// Parçanın θ ışını (makinede ψ = θ - A doğrultusu) takıma hangi uzaklıkta girer; girmezse +inf
inline double rayEnter(const ToolShape &ts, double s, double c, double dxTool, double yt, double zt) {
    const double w2 = ts.R * ts.R - dxTool * dxTool;
    if (w2 < 0) return 1e30;
    const double w = std::sqrt(w2);
    double best = 1e30;
    // Silindir bölge: z >= z0, |y - yt| <= w
    auto cyl = [&](double z0) {
        double lo = 0, hi = 1e30;
        if (c > 1e-9) lo = std::max(lo, z0 / c);
        else if (z0 > 0) return;  // ışın aşağı / yatay: tepeye ulaşmaz
        if (std::abs(s) < 1e-12) {
            if (std::abs(yt) > w) return;
        } else {
            double a = (yt - w) / s, b = (yt + w) / s;
            if (a > b) std::swap(a, b);
            lo = std::max(lo, a);
            hi = std::min(hi, b);
        }
        if (lo <= hi) best = std::min(best, lo);
    };
    if (ts.ball) {
        const double zc = zt + ts.R;
        cyl(zc);
        // küre: merkez (yt, zc), kesit yarıçapı w
        const double b = s * yt + c * zc, cc = yt * yt + zc * zc - w2;
        const double disc = b * b - cc;
        if (disc >= 0) {
            const double t0 = b - std::sqrt(disc), t1 = b + std::sqrt(disc);
            if (t1 >= 0) best = std::min(best, std::max(0.0, t0));
        }
    } else
        cyl(zt);
    return best;
}

// Kutunun YZ kesitinde, eksenden θ yönünde sınıra uzaklık
double boxRadius(const Bounds &b, double aY, double aZ, double th) {
    const double dy = std::sin(th), dz = std::cos(th);
    double t = 1e30;
    auto lim = [&](double d, double lo, double hi) {
        if (d > 1e-12) t = std::min(t, hi / d);
        else if (d < -1e-12) t = std::min(t, lo / d);
    };
    lim(dy, b.min.y() - aY, b.max.y() - aY);
    lim(dz, b.min.z() - aZ, b.max.z() - aZ);
    return std::max(0.0, t);
}

const Tool *toolOf(const MachiningContext &ctx, int n) {
    if (!ctx.tools) return nullptr;
    for (const Tool &t : ctx.tools->tools)
        if (t.number == n) return &t;
    return nullptr;
}
}  // namespace

bool hasRotaryMoves(const std::vector<const Operation *> &ops) {
    for (const Operation *op : ops) {
        if (op->p.axis4Mode == 1 && std::abs(op->p.indexA) > 1e-9) return true;
        for (const Move &m : op->path.moves)
            if (m.a != 0.f) return true;
    }
    return false;
}

SimResult simulateRotary(const std::vector<const Operation *> &ops, const MachiningContext &ctx, double fraction, const SimProgress &progress) {
    SimResult res;
    const Bounds sb = ctx.stock;
    if (!sb.valid) {
        res.messages << QStringLiteral("Kütük yok.");
        return res;
    }
    const double aY = ctx.aY, aZ = ctx.aZ;
    Radial g;
    g.x0 = sb.min.x();
    const double len = std::max(1.0, double(sb.max.x() - sb.min.x()));
    double stockDia = 0;
    for (const Operation *op : ops) stockDia = std::max(stockDia, op->p.rotStockDia);
    double rOut = stockDia / 2;
    for (int t = 0; stockDia <= 0 && t < 720; ++t) rOut = std::max(rOut, boxRadius(sb, aY, aZ, 2 * kPi * t / 720));
    // Izgara: duvar ve kenarlar köşeli görünmesin diye olabildiğince sık (en çok ~2,4 milyon nokta; ekran kartı belleği). Büyük takımlı uzun
    // yolda hesap uzamasın diye kaba tutulur: iş = örnek sayısı x takımın altındaki nokta
    auto stepOf = [](double R, double dx) { return std::clamp(std::sqrt(8 * R * 0.004), 0.5 * dx, 2 * dx); };  // örnekler arası iz <= 0,004 mm
    double dx = std::clamp(std::sqrt(len * 2 * kPi * rOut / 2.4e6), 0.12, 1.0);
    for (;; dx *= 1.25) {
        double work = 0;
        for (const Operation *op : ops) {
            const Tool *tl = toolOf(ctx, op->p.toolNumber);
            const double R = tl ? tl->diameter / 2 : 5.0, st = stepOf(R, dx), foot = (2 * R / dx + 2) * (2 * R / dx + 2);
            double n = double(op->path.moves.size());
            for (size_t k = 1; k < op->path.moves.size(); ++k) {
                const Move &p = op->path.moves[k - 1], &q = op->path.moves[k];
                if (q.type != Move::Rapid) n += std::max(double((q.p - p.p).length()), std::abs(q.a - p.a) * kPi / 180 * rOut) / st;
            }
            work += n * foot;
        }
        if (work < 6.0e9 || dx >= 0.8) break;
    }
    g.nX = int(std::ceil(len / dx)) + 1;
    g.dx = dx;
    g.nT = 720 * std::clamp(int(std::ceil(2 * kPi * rOut / dx / 720)), 1, 10);
    res.gridA = 360.0 / g.nT;
    res.gridX = g.dx;
    g.r.assign(size_t(g.nT) * g.nX, 0.f);
    for (int t = 0; t < g.nT; ++t) {
        const double r0 = stockDia > 0 ? stockDia / 2 : boxRadius(sb, aY, aZ, g.theta(t));
        for (int i = 0; i < g.nX; ++i) g.at(t, i) = float(r0);
    }
    const std::vector<float> initial = g.r;

    // Tüm hareketleri (delik çevrimleri dahil) tek listeye: uç konumu (makine, eksene göre), A, takım, hızlı mı
    struct Step {
        QVector3D p;
        double a;
        int tool;
        bool rapid;
        bool newPath;  // önceki noktaya bağlı değil
    };
    std::vector<Step> steps;
    for (const Operation *op : ops) {
        bool first = true;
        const double opA = op->p.axis4Mode == 1 ? op->p.indexA : 0.0;
        for (const Move &m : op->path.moves) {
            steps.push_back({m.p - QVector3D(0, float(aY), float(aZ)), double(m.a), op->p.toolNumber, m.type == Move::Rapid, first});
            first = false;
        }
        for (const DrillCycle &c : op->path.cycles)
            for (const QPointF &h : c.holes) {
                const QVector3D top(float(h.x()), float(h.y() - aY), float(c.topZ + c.rPlane - aZ));
                const QVector3D bot(float(h.x()), float(h.y() - aY), float(c.depthZ - aZ));
                steps.push_back({top, opA, op->p.toolNumber, true, true});
                steps.push_back({bot, opA, op->p.toolNumber, false, false});
                steps.push_back({top, opA, op->p.toolNumber, true, false});
            }
    }
    size_t nSteps = steps.size();
    if (fraction < 1.0) nSteps = size_t(std::max(0.0, fraction) * double(nSteps));

    // Kesim: her örnek konumda takımın X ve açı aralığındaki ışınlar güncellenir. Açılar iş parçacıklarına bölünür
    // (her iş parçacığı kendi θ satırlarını yazar, çakışma yok).
    const int threads = std::max(1, std::min(8, int(std::thread::hardware_concurrency())));
    std::atomic<int> rapidHits{0};
    QString rapidAt;
    std::atomic<bool> cancel{false};
    const double rStock = *std::max_element(initial.begin(), initial.end());
    // Örnekler önceden üretilir
    struct Sample {
        double x, yt, zt, a;
        float R;
        bool ball, rapid;
    };
    std::vector<Sample> samples;
    samples.reserve(nSteps * 2);
    for (size_t k = 0; k < nSteps; ++k) {
        const Step &s = steps[k];
        const Tool *tl = toolOf(ctx, s.tool);
        const float R = tl ? float(tl->diameter / 2) : 5.f;
        const bool ball = tl && tl->type == ToolType::BallEndMill;
        if (k == 0 || s.newPath) {
            samples.push_back({s.p.x(), s.p.y(), s.p.z(), s.a, R, ball, s.rapid});
            continue;
        }
        const Step &q = steps[k - 1];
        const double dl = (s.p - q.p).length();
        const double da = std::abs(s.a - q.a) * kPi / 180.0 * rStock;
        const int n = std::max(1, int(std::ceil(std::max(dl, da) / stepOf(R, g.dx))));
        for (int j = 1; j <= n; ++j) {
            const double u = double(j) / n;
            const QVector3D p = q.p + (s.p - q.p) * float(u);
            samples.push_back({p.x(), p.y(), p.z(), q.a + (s.a - q.a) * u, R, ball, s.rapid});
        }
    }
    std::vector<double> sinT(size_t(g.nT)), cosT(size_t(g.nT));
    for (int t = 0; t < g.nT; ++t) {
        sinT[size_t(t)] = std::sin(g.theta(t));
        cosT[size_t(t)] = std::cos(g.theta(t));
    }
    auto work = [&](int tid) {
        for (size_t si = 0; si < samples.size(); ++si) {
            if (cancel) return;
            if (tid == 0 && progress && si % 4096 == 0 && !progress(0.9 * double(si) / double(samples.size()))) {
                cancel = true;
                return;
            }
            const Sample &sp = samples[si];
            ToolShape ts{sp.R, sp.ball};
            const double dist = std::hypot(sp.yt, sp.zt);
            if (dist - sp.R > rStock + 1e-3 && sp.zt > 0) continue;  // kütüğün dışında
            // Açı aralığı: ψ merkezi takım doğrultusu, genişlik takım + sap
            const double psiC = std::atan2(sp.yt, std::max(1e-6, sp.zt));
            double half = std::atan2(sp.R + 1e-3, std::max(0.5, sp.zt));
            half = std::min(half, kPi / 2);
            const int i0 = std::max(0, int(std::floor((sp.x - sp.R - g.x0) / g.dx))), i1 = std::min(g.nX - 1, int(std::ceil((sp.x + sp.R - g.x0) / g.dx)));
            const double aRad = sp.a * kPi / 180.0, ca = std::cos(aRad), sa = std::sin(aRad);
            const double thC = psiC + aRad;  // θ = ψ + A
            const int tc = int(std::lround(thC / (2 * kPi) * g.nT)), tw = int(std::ceil(half / (2 * kPi) * g.nT)) + 1;
            for (int dt = -tw; dt <= tw; ++dt) {
                const int t = ((tc + dt) % g.nT + g.nT) % g.nT;
                if (t % threads != tid) continue;
                // ψ = θ - A
                const double sp_ = sinT[size_t(t)] * ca - cosT[size_t(t)] * sa, cp_ = cosT[size_t(t)] * ca + sinT[size_t(t)] * sa;
                for (int i = i0; i <= i1; ++i) {
                    const double tin = rayEnter(ts, sp_, cp_, g.x0 + i * g.dx - sp.x, sp.yt, sp.zt);
                    float &r = g.at(t, i);
                    if (tin < r) {
                        // Kesilmiş duvara teğet inişte sıyırma (<= 0,05 mm) çarpma değildir: daraltılmış takım da girmeli
                        if (sp.rapid && r - tin > 0.05 && r - rayEnter({sp.R - 0.05, sp.ball}, sp_, cp_, g.x0 + i * g.dx - sp.x, sp.yt, sp.zt) > 0.05 && rapidHits++ == 0)
                            rapidAt = QStringLiteral(" İlki: X%1 Y%2 Z%3 A%4").arg(sp.x, 0, 'f', 2).arg(sp.yt, 0, 'f', 2).arg(sp.zt, 0, 'f', 2).arg(sp.a, 0, 'f', 1);
                        r = float(std::max(0.0, tin));
                    }
                }
            }
        }
    };
    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) pool.emplace_back(work, t);
    work(0);
    for (auto &t : pool) t.join();
    if (cancel) {
        res.cancelled = true;
        return res;
    }
    res.rapidCollisions = rapidHits.load() > 0 ? 1 : 0;
    if (rapidHits.load() > 0) res.messages << QStringLiteral("Hızlı harekette (G0) malzemeye giriliyor (%1 nokta).").arg(rapidHits.load()) + rapidAt;

    // Model yarıçapı (dış zarf): üçgenler (θ, X) ızgarasına yansıtılır
    std::vector<float> model;
    if (ctx.mesh && !ctx.mesh->empty()) {
        res.hasModel = true;
        model.assign(g.r.size(), -1.f);
        for (const Triangle &tr : ctx.mesh->triangles) {
            double th[3], rr[3], xx[3];
            bool skip = false;
            for (int k = 0; k < 3; ++k) {
                const double y = tr.v[k].y() - aY, z = tr.v[k].z() - aZ;
                rr[k] = std::hypot(y, z);
                th[k] = std::atan2(y, z);
                xx[k] = tr.v[k].x();
                skip = skip || rr[k] < 0.3;
            }
            if (skip) continue;
            // açı sarması: üçü aynı yarım tura
            for (int k = 1; k < 3; ++k) {
                while (th[k] - th[0] > kPi) th[k] -= 2 * kPi;
                while (th[k] - th[0] < -kPi) th[k] += 2 * kPi;
            }
            const double tmin = std::min({th[0], th[1], th[2]}), tmax = std::max({th[0], th[1], th[2]});
            if (tmax - tmin > 0.9 * kPi) continue;
            const double xmin = std::min({xx[0], xx[1], xx[2]}), xmax = std::max({xx[0], xx[1], xx[2]});
            const int ia = std::max(0, int(std::ceil((xmin - g.x0) / g.dx))), ib = std::min(g.nX - 1, int(std::floor((xmax - g.x0) / g.dx)));
            const int ta = int(std::ceil(tmin / (2 * kPi) * g.nT)), tb = int(std::floor(tmax / (2 * kPi) * g.nT));
            const double det = (xx[1] - xx[0]) * (th[2] - th[0]) - (xx[2] - xx[0]) * (th[1] - th[0]);
            if (std::abs(det) < 1e-9) continue;  // X'e dik (radyal) yüz: dış kenarı komşu yüzlerde
            const QVector3D e1 = tr.v[1] - tr.v[0], e2 = tr.v[2] - tr.v[0];
            const QVector3D nrm = QVector3D::crossProduct(e1, e2);
            for (int tt = ta; tt <= tb; ++tt) {
                const int tw = ((tt % g.nT) + g.nT) % g.nT;
                const QVector3D d(0.f, float(sinT[size_t(tw)]), float(cosT[size_t(tw)]));
                const float nd = QVector3D::dotProduct(nrm, d);
                if (std::abs(nd) < 1e-9f) continue;
                for (int i = ia; i <= ib; ++i) {
                    const QVector3D o(float(g.x0 + i * g.dx), float(aY), float(aZ));
                    const float tt0 = QVector3D::dotProduct(nrm, tr.v[0] - o) / nd;
                    if (tt0 <= 0) continue;
                    const QVector3D q = o + d * tt0 - tr.v[0];
                    // barisentrik (3B)
                    const float d00 = QVector3D::dotProduct(e1, e1), d01 = QVector3D::dotProduct(e1, e2), d11 = QVector3D::dotProduct(e2, e2);
                    const float d20 = QVector3D::dotProduct(q, e1), d21 = QVector3D::dotProduct(q, e2);
                    const float den = d00 * d11 - d01 * d01;
                    if (std::abs(den) < 1e-12f) continue;
                    const float v = (d11 * d20 - d01 * d21) / den, w = (d00 * d21 - d01 * d20) / den;
                    if (v < -1e-4f || w < -1e-4f || v + w > 1.0001f) continue;
                    float &m = model[size_t(tw) * g.nX + i];
                    m = std::max(m, tt0);
                }
            }
        }
    }

    // Sonuç ağı: yüzey dörtgenleri + iki uç kapak; renk modele göre
    const double tolG = 0.03, tolR = 0.35;
    double removed = 0;
    for (size_t k = 0; k < g.r.size(); ++k) removed += 0.5 * (double(initial[k]) * initial[k] - double(g.r[k]) * g.r[k]);
    res.removedVolume = removed * (2 * kPi / g.nT) * g.dx / 1000.0;
    auto colorAt = [&](int t, int i) {
        if (!res.hasModel) return QVector3D(0.72f, 0.74f, 0.78f);
        const float m = model[size_t(t) * g.nX + i];
        const float r = g.at(t, i);
        // dokunulmamış kütük; model zaten kütük yüzeyindeyse (gözler arası sırt) kesilecek bir şey yoktur, orası tamamdır
        if (std::abs(r - initial[size_t(t) * g.nX + i]) < 1e-4f && (m < 0 || r - m > tolG)) return QVector3D(0.74f, 0.76f, 0.8f);
        if (m < 0) return QVector3D(0.5f, 0.66f, 0.86f);
        const float d = r - m;
        if (d < -tolG) return QVector3D(0.92f, 0.22f, 0.22f);
        if (d > tolR) {
            const float u = std::min(1.f, (d - float(tolR)) / 2.f);
            return QVector3D(0.35f - 0.2f * u, 0.6f - 0.25f * u, 0.95f);
        }
        return QVector3D(0.35f, 0.8f, 0.4f);
    };
    QString gougeAt;
    if (res.hasModel)
        for (int t = 0; t < g.nT; ++t)
            for (int i = 0; i < g.nX; ++i) {
                const float m = model[size_t(t) * g.nX + i];
                if (m < 0) continue;
                const float r = g.at(t, i);
                if (std::abs(r - initial[size_t(t) * g.nX + i]) < 1e-4f) continue;
                if (m - r > tolG) {
                    ++res.gougeCells;
                    if (m - r > res.maxGouge) {
                        res.maxGouge = double(m - r);
                        gougeAt = QStringLiteral("En büyük oyma: X%1, A%2 (model yarıçapı %3, kalan %4)")
                                      .arg(g.x0 + i * g.dx, 0, 'f', 2).arg(360.0 * t / g.nT, 0, 'f', 1).arg(m, 0, 'f', 3).arg(r, 0, 'f', 3);
                    }
                } else
                    res.maxRemaining = std::max(res.maxRemaining, double(r - m));
            }
    if (!gougeAt.isEmpty()) res.messages << gougeAt;
    Mesh &mesh = res.mesh;
    auto P = [&](int t, int i, float r) {
        const double th = g.theta(t % g.nT);
        return QVector3D(float(g.x0 + i * g.dx), float(aY + r * std::sin(th)), float(aZ + r * std::cos(th)));
    };
    SimSurface sf;
    sf.nx = g.nX, sf.ny = g.nT;
    sf.z = g.r.data();
    sf.hx = g.dx, sf.hy = 2 * kPi * rOut / g.nT;
    sf.x0 = g.x0, sf.y0 = aY, sf.z0 = aZ;
    sf.cylinder = true;
    sf.color = [&](size_t k) { return colorAt(int(k / size_t(g.nX)), int(k % size_t(g.nX))); };
    mesh = sf.build();
    for (int side = 0; side < 2; ++side) {
        const int i = side ? g.nX - 1 : 0;
        const QVector3D ctr(float(g.x0 + i * g.dx), float(aY), float(aZ));
        for (int t = 0; t < g.nT; ++t) {
            const int t2 = (t + 1) % g.nT;
            Triangle a;
            a.v[0] = ctr;
            a.v[1] = side ? P(t, i, g.at(t, i)) : P(t2, i, g.at(t2, i));
            a.v[2] = side ? P(t2, i, g.at(t2, i)) : P(t, i, g.at(t, i));
            a.normal = QVector3D(side ? 1.f : -1.f, 0, 0);
            mesh.triangles.push_back(a);
            mesh.colors.push_back(QVector3D(0.6f, 0.62f, 0.66f));
            for (int k = 0; k < 3; ++k) mesh.vnormals.push_back(QVector3D(side ? 1.f : -1.f, 0, 0));
        }
    }
    mesh.name = QStringLiteral("4 eksen simülasyon");
    if (qEnvironmentVariableIsSet("FURCAM_SIMLOG"))
        std::fprintf(stderr, "4 eksen sim: ızgara %d x %d (%.3f mm), %zu örnek, %zu üçgen, oyma %.3f kalan %.3f\n", g.nT, g.nX, g.dx, samples.size(), mesh.triangles.size(), res.maxGouge, res.maxRemaining);
    if (progress) progress(1.0);
    return res;
}
