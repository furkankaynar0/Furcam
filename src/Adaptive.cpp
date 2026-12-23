#include "StockBody.h"
#include "Adaptive.h"
#include "Roughing.h"

#include "HeightMap.h"
#include "LeadLink.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace {

constexpr double kPi = 3.14159265358979323846;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
QPointF rot(QPointF v, double a) {
    const double c = std::cos(a), s = std::sin(a);
    return {v.x() * c - v.y() * s, v.x() * s + v.y() * c};
}
QPointF unit(QPointF v) {
    const double L = std::hypot(v.x(), v.y());
    return L > 1e-12 ? v / L : QPointF(1, 0);
}

// ---------------- Motor ----------------

class Engine {
public:
    Engine(AdaptiveGrid &g, const AdaptiveSettings &s) : g(g), s(s) {
        Rc = s.toolRadius / g.res;
        r2 = static_cast<int>(std::floor(Rc * Rc + 1e-9));
        rcI = static_cast<int>(std::floor(Rc));
        for (int dj = -rcI; dj <= rcI; ++dj)
            for (int di = -rcI; di <= rcI; ++di)
                if (di * di + dj * dj <= r2) disc.push_back({di, dj});
        // Giriş ve bağlantı kontrolü için biraz büyük disk (ızgara yuvarlamasına karşı emniyet)
        const double rw = Rc + 0.75;
        const int rwI = static_cast<int>(std::ceil(rw));
        for (int dj = -rwI; dj <= rwI; ++dj)
            for (int di = -rwI; di <= rwI; ++di)
                if (di * di + dj * dj <= rw * rw) discWide.push_back({di, dj});
        targetCells = s.engagement * s.step / (g.res * g.res);
        side = s.climb ? -1.0 : 1.0;  // malzemeye doğru dönüş yönü (tırmanmada saat yönü)
        // Takım merkezinin girebileceği hücrelerde, yasak bölgeye uzaklık (helis yeri seçimi için)
        std::vector<unsigned char> notAllowed(g.allowed.size());
        for (size_t k = 0; k < g.allowed.size(); ++k) notAllowed[k] = g.allowed[k] ? 0 : 1;
        distNA = distanceTransformSq(notAllowed, g.nx, g.ny);
        tried.assign(g.material.size(), 0);
    }

    std::vector<AdaptivePass> run(QPointF start, AdaptiveStats *stats, const std::function<bool()> &cancel) {
        std::vector<AdaptivePass> out;
        QPointF cur = start;
        bool hasCur = false;
        int guard = 0;
        while (guard++ < 200000) {
            if (cancel && (guard & 7) == 0 && cancel()) break;
            AdaptivePass pass;
            QPointF matDir;
            int triedCell = -1;
            centerPlunge = false;
            if (!findOpen(cur, pass, matDir, triedCell, false) && !findHelix(pass, matDir) && !findOpen(cur, pass, matDir, triedCell, true))
                break;
            if (hasCur && pass.entry == AdaptivePass::Open) pass.linkFeed = linkClear(cur, pass.pts.front());
            const long before = removed;
            if (pass.entry == AdaptivePass::Helix) {
                ++st.helixes;
                for (int k = 0; k < 36; ++k) {
                    const double a = 2 * kPi * k / 36.0;
                    stampAt(pass.helixCenter + QPointF(std::cos(a), std::sin(a)) * pass.helixRadius);
                }
            } else if (pass.entry == AdaptivePass::Plunge) {
                if (centerPlunge) ++st.plunges;
                else ++st.sideEntries;
            }
            follow(pass, matDir);
            if (removed == before) {
                // Hiç malzeme alınamadı: bu başlangıç hücresini bir daha deneme
                if (triedCell >= 0) tried[static_cast<size_t>(triedCell)] = 1;
                continue;
            }
            // Çok az malzeme alan pasolar (duvar dibindeki ince şeritler) programa eklenmez; bunlar payın içinde kalır
            if (removed - before < std::max(4.0, 0.5 * targetCells) && pass.entry != AdaptivePass::Helix) continue;
            cur = pass.pts.back();
            hasCur = true;
            out.push_back(std::move(pass));
        }
        for (unsigned char m : g.material) st.leftCells += m ? 1 : 0;
        if (stats) {
            stats->overloadLength += st.overloadLength;
            stats->plunges += st.plunges;
            stats->sideEntries += st.sideEntries;
            stats->helixes += st.helixes;
            stats->leftCells += st.leftCells;
        }
        return out;
    }

private:
    AdaptiveGrid &g;
    const AdaptiveSettings &s;
    double Rc = 1;
    int r2 = 1, rcI = 1;
    std::vector<std::pair<int, int>> disc, discWide;
    std::unordered_map<long long, std::vector<std::pair<int, int>>> crescents;
    double targetCells = 1;
    double side = -1;
    std::vector<float> distNA;
    std::vector<unsigned char> tried;
    long removed = 0;
    bool centerPlunge = false;
    AdaptiveStats st;

    int ci(double x) const { return static_cast<int>(std::lround((x - g.x0) / g.res)); }
    int cj(double y) const { return static_cast<int>(std::lround((y - g.y0) / g.res)); }
    bool mat(int i, int j) const { return g.inside(i, j) && g.material[g.idx(i, j)]; }
    bool allowedAt(QPointF p) const {
        const int i = ci(p.x()), j = cj(p.y());
        return g.inside(i, j) && g.allowed[g.idx(i, j)];
    }
    // Doğru parçasının tüm noktaları izinli hücrelerde mi (çeyrek hücre aralıkla)
    bool segAllowed(QPointF a, QPointF b) const {
        const int n = std::max(1, static_cast<int>(std::ceil(hyp(a, b) / (g.res * 0.25))));
        for (int k = 0; k <= n; ++k)
            if (!allowedAt(a + (b - a) * (double(k) / n))) return false;
        return true;
    }
    int discCount(int i, int j, bool wide = false) const {
        int c = 0;
        for (const auto &o : (wide ? discWide : disc)) c += mat(i + o.first, j + o.second) ? 1 : 0;
        return c;
    }
    void stamp(int i, int j) {
        for (const auto &o : disc) {
            const int a = i + o.first, b = j + o.second;
            if (!g.inside(a, b)) continue;
            unsigned char &m = g.material[g.idx(a, b)];
            if (m) {
                m = 0;
                ++removed;
            }
        }
    }
    void stampAt(QPointF p) { stamp(ci(p.x()), cj(p.y())); }
    // (i,j) merkezli diskten (i+di, j+dj) merkezli diske geçince yeni giren hücreler
    const std::vector<std::pair<int, int>> &crescent(int di, int dj) {
        const long long key = (static_cast<long long>(di) << 32) ^ static_cast<unsigned int>(dj);
        auto it = crescents.find(key);
        if (it != crescents.end()) return it->second;
        std::vector<std::pair<int, int>> v;
        for (const auto &o : disc) {
            const int a = o.first + di, b = o.second + dj;
            if (a * a + b * b > r2) v.push_back({a, b});
        }
        return crescents.emplace(key, std::move(v)).first->second;
    }
    int crescentCount(int i, int j, int ni, int nj) {
        const auto &c = crescent(ni - i, nj - j);
        int n = 0;
        for (const auto &o : c) n += mat(i + o.first, j + o.second) ? 1 : 0;
        return n;
    }

    // Seviyede düz (kesme ilerlemesiyle) geçilebilir mi: yol izinli ve yol boyunca kavrama hedefi aşmıyor.
    // Geçilebilirse yol boyunca kesilen malzeme ızgaradan silinir.
    bool linkClear(QPointF a, QPointF b) {
        const double L = hyp(a, b);
        if (L > s.maxLink || !segAllowed(a, b)) return false;
        const int n = std::max(1, static_cast<int>(std::ceil(L / s.step)));
        const double limit = targetCells * (L / n) / s.step;
        int pi = ci(a.x()), pj = cj(a.y());
        for (int k = 1; k <= n; ++k) {
            const QPointF q = a + (b - a) * (double(k) / n);
            const int qi = ci(q.x()), qj = cj(q.y());
            if ((qi != pi || qj != pj) && crescentCount(pi, pj, qi, qj) > limit) return false;
            pi = qi;
            pj = qj;
        }
        for (int k = 1; k <= n; ++k) {
            const QPointF q = a + (b - a) * (double(k) / n);
            stamp(ci(q.x()), cj(q.y()));
        }
        return true;
    }

    // Malzeme sınırındaki bir hücrenin yanına, diski malzemeye değmeden konan giriş noktası ara.
    // relaxed: temiz yer yoksa en az malzemeye değen konumu kabul et (kısmi kavramayla dalış).
    bool findOpen(QPointF cur, AdaptivePass &pass, QPointF &matDir, int &triedCell, bool relaxed) {
        const int c0 = std::clamp(ci(cur.x()), 0, g.nx - 1), c1 = std::clamp(cj(cur.y()), 0, g.ny - 1);
        const int maxR = std::max(g.nx, g.ny);
        int bestCount = std::numeric_limits<int>::max();
        QPointF bestQ, bestDir;
        int bestCell = -1;
        const int relaxedLimit = static_cast<int>(std::max(4.0, targetCells * 3));
        double foundAt = -1;  // rahat modda ilk adaydan biraz daha uzağa kadar bak
        for (int r = 0; r <= maxR; ++r) {
            if (foundAt >= 0 && r > foundAt + Rc) break;
            const int i0 = c0 - r, i1 = c0 + r, j0 = c1 - r, j1 = c1 + r;
            if (i0 < 0 && j0 < 0 && i1 >= g.nx && j1 >= g.ny) break;
            auto test = [&](int i, int j) -> bool {
                if (!g.inside(i, j) || !g.material[g.idx(i, j)] || tried[g.idx(i, j)]) return false;
                // Sınır hücresi mi: komşulardan biri malzeme değil
                if (mat(i + 1, j) && mat(i - 1, j) && mat(i, j + 1) && mat(i, j - 1)) return false;
                double nxs = 0, nys = 0;
                for (int dj = -3; dj <= 3; ++dj)
                    for (int di = -3; di <= 3; ++di)
                        if (di * di + dj * dj <= 9 && !mat(i + di, j + dj)) {
                            nxs += di;
                            nys += dj;
                        }
                if (std::hypot(nxs, nys) < 1e-9) return false;
                const QPointF n = unit(QPointF(nxs, nys));
                const QPointF b(g.xAt(i), g.yAt(j));
                const QPointF q = b + n * (s.toolRadius + 1.8 * g.res);
                if (!allowedAt(q)) return false;
                const int cnt = discCount(ci(q.x()), cj(q.y()), true);
                if (cnt == 0) {
                    pass = AdaptivePass{};
                    pass.entry = AdaptivePass::Open;
                    pass.pts.push_back(q);
                    matDir = -n;
                    triedCell = static_cast<int>(g.idx(i, j));
                    return true;
                }
                if (relaxed && cnt < bestCount && cnt <= relaxedLimit) {
                    bestCount = cnt;
                    bestQ = q;
                    bestDir = -n;
                    bestCell = static_cast<int>(g.idx(i, j));
                    if (foundAt < 0) foundAt = r;
                }
                return false;
            };
            if (r == 0) {
                if (test(c0, c1)) return true;
                continue;
            }
            for (int i = std::max(i0, 0); i <= std::min(i1, g.nx - 1); ++i) {
                if (test(i, j0) || test(i, j1)) return true;
            }
            for (int j = std::max(j0 + 1, 0); j <= std::min(j1 - 1, g.ny - 1); ++j) {
                if (test(i0, j) || test(i1, j)) return true;
            }
        }
        if (relaxed && bestCell >= 0) {
            pass = AdaptivePass{};
            pass.entry = AdaptivePass::Plunge;
            pass.pts.push_back(bestQ);
            matDir = bestDir;
            triedCell = bestCell;
            stampAt(bestQ);
            return true;
        }
        return false;
    }

    // Kapalı bölge: malzemenin içinde, yasak bölgeden en uzak noktada helisle dal
    bool findHelix(AdaptivePass &pass, QPointF &matDir) {
        float best = -1;
        size_t bi = 0;
        for (size_t k = 0; k < g.material.size(); ++k)
            if (g.material[k] && g.allowed[k] && distNA[k] > best) {
                best = distNA[k];
                bi = k;
            }
        if (best < 0) return false;
        const int i = static_cast<int>(bi % g.nx), j = static_cast<int>(bi / g.nx);
        const QPointF c(g.xAt(i), g.yAt(j));
        double rh = std::min(s.helixRadius, (std::sqrt(best) - 1.5) * g.res);
        pass = AdaptivePass{};
        matDir = QPointF(1, 0);
        if (rh >= 0.1 * s.toolRadius) {
            // Helis çemberi tamamen izinli olmalı
            bool ok = false;
            for (int tries = 0; tries < 4 && !ok; ++tries) {
                ok = true;
                for (int k = 0; k < 36 && ok; ++k) {
                    const double a = 2 * kPi * k / 36.0;
                    if (!allowedAt(c + QPointF(std::cos(a), std::sin(a)) * rh)) ok = false;
                }
                if (!ok) rh *= 0.6;
            }
            if (ok && rh >= 0.1 * s.toolRadius) {
                pass.entry = AdaptivePass::Helix;
                pass.helixCenter = c;
                pass.helixRadius = rh;
                pass.helixCcw = s.climb;
                pass.pts.push_back(c + QPointF(rh, 0));
                return true;
            }
        }
        pass.entry = AdaptivePass::Plunge;
        pass.pts.push_back(c);
        centerPlunge = true;
        stamp(i, j);
        return true;
    }

    // Malzemeyi sabit kavramayla takip et
    void follow(AdaptivePass &pass, QPointF matDir) {
        QPointF pos = pass.pts.back();
        int i = ci(pos.x()), j = cj(pos.y());
        stamp(i, j);
        // Malzeme sağda (tırmanma): hareket yönü, malzeme yönünün 90° solu
        QPointF h = rot(unit(matDir), -side * kPi / 2);
        const double maxTurn = 150.0 * kPi / 180.0, da = 10.0 * kPi / 180.0;
        const int K = static_cast<int>(std::lround(2 * maxTurn / da));
        std::vector<double> th(K + 1);
        std::vector<int> cnt(K + 1);
        std::vector<char> valid(K + 1);
        size_t lastEngaged = pass.pts.size();
        double air = 0;
        const long maxSteps = 4L * g.nx * g.ny + 1000;
        auto eval = [&](double a, int &count, QPointF &np, int &ni, int &nj) -> bool {
            np = pos + rot(h, a) * s.step;
            ni = ci(np.x());
            nj = cj(np.y());
            if (!g.inside(ni, nj) || !g.allowed[g.idx(ni, nj)] || !segAllowed(pos, np)) return false;
            count = (ni == i && nj == j) ? 0 : crescentCount(i, j, ni, nj);
            return true;
        };
        for (long stepNo = 0; stepNo < maxSteps; ++stepNo) {
            QPointF np;
            int ni = 0, nj = 0, c = 0;
            int first = -1;
            for (int k = 0; k <= K; ++k) {
                th[k] = side * (maxTurn - k * da);
                QPointF q;
                int a, b;
                valid[k] = eval(th[k], cnt[k], q, a, b);
                if (valid[k] && cnt[k] <= targetCells) {
                    first = k;
                    break;
                }
            }
            double chosen = 0;
            bool have = false;
            if (first >= 0 && cnt[first] >= 0.25 * targetCells) {
                chosen = th[first];
                if (first > 0 && valid[first - 1]) {
                    // İkiye bölme: hedef kavramayı veren açı
                    double lo = th[first - 1], hi = th[first];
                    for (int it = 0; it < 4; ++it) {
                        const double m = 0.5 * (lo + hi);
                        int cm;
                        QPointF q;
                        int a, b;
                        if (eval(m, cm, q, a, b) && cm <= targetCells)
                            hi = m;
                        else
                            lo = m;
                    }
                    chosen = hi;
                }
                have = true;
            } else {
                // Kalan açıları da değerlendir
                for (int k = std::max(first + 1, 0); k <= K; ++k) {
                    th[k] = side * (maxTurn - k * da);
                    QPointF q;
                    int a, b;
                    valid[k] = eval(th[k], cnt[k], q, a, b);
                }
                if (first < 0) first = K + 1;
                int bestUnder = -1, bestOver = -1, anyValid = -1;
                for (int k = 0; k <= K; ++k) {
                    if (!valid[k]) continue;
                    if (anyValid < 0 || std::abs(th[k]) < std::abs(th[anyValid])) anyValid = k;
                    if (cnt[k] <= targetCells) {
                        if (cnt[k] > 0 && (bestUnder < 0 || cnt[k] > cnt[bestUnder])) bestUnder = k;
                    } else if (bestOver < 0 || cnt[k] < cnt[bestOver]) {
                        bestOver = k;
                    }
                }
                if (bestUnder >= 0) {
                    chosen = th[bestUnder];
                    have = true;
                } else if (bestOver >= 0) {
                    // Dar bölge: hedeften fazla kavrama kaçınılmaz, en azını seç
                    chosen = th[bestOver];
                    have = true;
                    st.overloadLength += s.step;
                } else if (anyValid >= 0) {
                    // Havada: düz git (veya düze en yakın serbest yöne), kısa süre sonra bitir
                    chosen = th[anyValid];
                    have = true;
                    air += s.step;
                    if (air > s.toolRadius) break;
                }
            }
            if (!have) break;
            if (!eval(chosen, c, np, ni, nj)) break;
            if (c > 0) air = 0;
            h = rot(h, chosen);
            pos = np;
            i = ni;
            j = nj;
            stamp(i, j);
            pass.pts.push_back(pos);
            if (c > 0) lastEngaged = pass.pts.size();
        }
        // Sondaki havada kesme adımlarını at
        if (lastEngaged < pass.pts.size()) pass.pts.resize(std::max<size_t>(1, lastEngaged));
    }
};

// ---------------- Yardımcılar ----------------

struct Builder {
    Toolpath &tp;
    double safeZ;
    QVector3D cur;
    bool hasCur = false;
    Builder(Toolpath &t, double s) : tp(t), safeZ(s) {}
    void add(Move::Type t, double x, double y, double z) {
        const QVector3D p{static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        if (hasCur && (p - cur).lengthSquared() < 1e-10) return;
        tp.moves.push_back({t, p});
        cur = p;
        hasCur = true;
    }
    void rapid(double x, double y, double z) { add(Move::Rapid, x, y, z); }
    void feed(double x, double y, double z) { add(Move::Feed, x, y, z); }
    void plunge(double x, double y, double z) { add(Move::Plunge, x, y, z); }
    void rapidAbove(double x, double y) {
        if (hasCur && cur.z() < safeZ - 1e-6) rapid(cur.x(), cur.y(), safeZ);
        rapid(x, y, safeZ);
    }
    void retract() {
        if (hasCur) rapid(cur.x(), cur.y(), safeZ);
    }
};

// Helisle zFrom'dan zTo'ya in, sonunda z'de bir tam tur at; bitişte takım (center + r, zTo) noktasında.
void helixDown(Builder &b, QPointF c, double r, bool ccw, double zFrom, double zTo, double rampDeg) {
    const double slope = std::tan(std::clamp(rampDeg, 0.5, 30.0) * kPi / 180.0);
    const double perRev = 2 * kPi * r * slope;
    const double revs = std::max(0.0, (zFrom - zTo) / std::max(perRev, 1e-6));
    const int segPerRev = 36;
    const int n = std::max(1, static_cast<int>(std::ceil(revs * segPerRev)));
    const double total = revs * 2 * kPi, dir = ccw ? 1.0 : -1.0;
    for (int k = 0; k <= n; ++k) {
        const double u = double(k) / n;
        const double a = dir * (-total + total * u);
        b.feed(c.x() + r * std::cos(a), c.y() + r * std::sin(a), zFrom + (zTo - zFrom) * u);
    }
    for (int k = 1; k <= segPerRev; ++k) {
        const double a = dir * 2 * kPi * k / segPerRev;
        b.feed(c.x() + r * std::cos(a), c.y() + r * std::sin(a), zTo);
    }
}

// Douglas-Peucker sadeleştirme (sapma tol mm)
void simplify(const std::vector<QPointF> &in, double tol, std::vector<QPointF> &out) {
    out.clear();
    if (in.size() < 3) {
        out = in;
        return;
    }
    std::vector<char> keep(in.size(), 0);
    keep.front() = keep.back() = 1;
    std::vector<std::pair<size_t, size_t>> stack{{0, in.size() - 1}};
    while (!stack.empty()) {
        auto [a, c] = stack.back();
        stack.pop_back();
        if (c <= a + 1) continue;
        const QPointF A = in[a], C = in[c], d = C - A;
        const double L = std::hypot(d.x(), d.y());
        double worst = -1;
        size_t wi = a;
        for (size_t k = a + 1; k < c; ++k) {
            const QPointF v = in[k] - A;
            const double dist = L > 1e-12 ? std::abs(v.x() * d.y() - v.y() * d.x()) / L : std::hypot(v.x(), v.y());
            if (dist > worst) {
                worst = dist;
                wi = k;
            }
        }
        if (worst > tol) {
            keep[wi] = 1;
            stack.push_back({a, wi});
            stack.push_back({wi, c});
        }
    }
    for (size_t k = 0; k < in.size(); ++k)
        if (keep[k]) out.push_back(in[k]);
}

}  // namespace

// ---------------- Uzaklık dönüşümü (Felzenszwalb) ----------------

std::vector<float> distanceTransformSq(const std::vector<unsigned char> &mask, int nx, int ny) {
    const double INF = 1e20;
    std::vector<float> d(mask.size());
    for (size_t k = 0; k < mask.size(); ++k) d[k] = mask[k] ? 0.0f : static_cast<float>(INF);
    const int n = std::max(nx, ny);
    std::vector<double> f(n), out(n), z(n + 1);
    std::vector<int> v(n);
    auto pass1d = [&](int len) {
        int k = 0;
        v[0] = 0;
        z[0] = -INF;
        z[1] = INF;
        for (int q = 1; q < len; ++q) {
            auto inter = [&](int p) { return ((f[q] + double(q) * q) - (f[p] + double(p) * p)) / (2.0 * (q - p)); };
            double sv = inter(v[k]);
            while (k > 0 && sv <= z[k]) {
                --k;
                sv = inter(v[k]);
            }
            ++k;
            v[k] = q;
            z[k] = sv;
            z[k + 1] = INF;
        }
        k = 0;
        for (int q = 0; q < len; ++q) {
            while (z[k + 1] < q) ++k;
            const double dq = double(q - v[k]);
            out[q] = std::min(dq * dq + f[v[k]], INF);
        }
    };
    for (int i = 0; i < nx; ++i) {
        for (int j = 0; j < ny; ++j) f[j] = d[static_cast<size_t>(j) * nx + i];
        pass1d(ny);
        for (int j = 0; j < ny; ++j) d[static_cast<size_t>(j) * nx + i] = static_cast<float>(out[j]);
    }
    for (int j = 0; j < ny; ++j) {
        for (int i = 0; i < nx; ++i) f[i] = d[static_cast<size_t>(j) * nx + i];
        pass1d(nx);
        for (int i = 0; i < nx; ++i) d[static_cast<size_t>(j) * nx + i] = static_cast<float>(out[i]);
    }
    return d;
}

std::vector<AdaptivePass> adaptiveClear(AdaptiveGrid &g, const AdaptiveSettings &s, QPointF start, AdaptiveStats *stats,
                                        const std::function<bool()> &cancel) {
    if (g.nx <= 0 || g.ny <= 0) return {};
    Engine e(g, s);
    return e.run(start, stats, cancel);
}

// ---------------- 3D adaptif kaba işleme ----------------

bool computeAdaptiveRough(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.mesh || ctx.mesh->empty()) {
        op.warnings << QStringLiteral("Adaptif kaba işleme için 3D model gerekli.");
        return false;
    }
    if (!isCuttingMill(tool.type) && tool.type != ToolType::Lollipop) {
        op.warnings << QStringLiteral("Adaptif kaba işleme için parmak, köşe radyuslu veya küre uçlu freze seçin.");
        return false;
    }
    const double R = tool.diameter / 2.0;
    const double resF = std::clamp(p.resolution, 0.05, 2.0);
    // Kavrama ızgarası: takım çapının ~1/40'ı, ince hesap ızgarasının katı
    const int k = std::max(1, static_cast<int>(std::floor(std::max(resF, tool.diameter / 40.0) / resF + 1e-9)));
    const double resC = k * resF;
    if (R < 4.5 * resC) {
        op.warnings << QStringLiteral("Takım bu hesap hassasiyeti için çok küçük; hassasiyeti küçültün.");
        return false;
    }
    const double extra = std::max({double(ctx.model.min.x() - ctx.stock.min.x()), double(ctx.model.min.y() - ctx.stock.min.y()),
                                   double(ctx.stock.max.x() - ctx.model.max.x()), double(ctx.stock.max.y() - ctx.model.max.y()), 0.0});
    const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, resF, extra + R + 8 * resC + 2, ctx.model.min.z());
    if (ctx.progress && !ctx.progress(0.02)) return false;
    HeightMap cl = computeClMap(hm, tool, p.effXY());
    rough::applyZAllowance(cl, p);
    if (ctx.progress && !ctx.progress(0.08)) return false;

    // Kaba ızgara: her hücre, kapsadığı ince hücrelerin en kötü (en yüksek) değerini alır
    AdaptiveGrid g;
    g.nx = std::max(1, cl.nx / k);
    g.ny = std::max(1, cl.ny / k);
    g.res = resC;
    g.x0 = cl.x0 + (k - 1) * 0.5 * resF;
    g.y0 = cl.y0 + (k - 1) * 0.5 * resF;
    const size_t N = static_cast<size_t>(g.nx) * g.ny;
    std::vector<float> clC(N), hmC(N);
    for (int J = 0; J < g.ny; ++J)
        for (int I = 0; I < g.nx; ++I) {
            float c = -1e30f, h = -1e30f;
            for (int j = J * k; j < J * k + k; ++j)
                for (int i = I * k; i < I * k + k; ++i) {
                    const int ii = std::clamp(i, 0, cl.nx - 1), jj = std::clamp(j, 0, cl.ny - 1);
                    c = std::max(c, cl.at(ii, jj));
                    h = std::max(h, hm.at(ii, jj));
                }
            clC[g.idx(I, J)] = c;
            hmC[g.idx(I, J)] = h;
        }

    // Takım merkezi ham parça kenarından tamamen dışarı çıkabilir (açık kenardan giriş)
    // Açık cepleri kapa: takım merkezi ham parça sınırında kalır, malzemeye içeriden helisle girer
    const double sOff = std::max(0.0, p.stockOffset);
    const double sx0 = ctx.stock.min.x() - sOff, sy0 = ctx.stock.min.y() - sOff, sx1 = ctx.stock.max.x() + sOff, sy1 = ctx.stock.max.y() + sOff;
    const double regM = p.closeOpenPockets ? 0.0 : R + 5 * resC;
    const double rx0 = sx0 - regM, ry0 = sy0 - regM;
    const double rx1 = sx1 + regM, ry1 = sy1 + regM;
    auto inReg = [&](int I, int J) {
        const double x = g.xAt(I), y = g.yAt(J);
        return x >= rx0 && x <= rx1 && y >= ry0 && y <= ry1;
    };
    auto inStock = [&](int I, int J) {
        const double x = g.xAt(I), y = g.yAt(J);
        return x >= sx0 && x <= sx1 && y >= sy0 && y <= sy1 && ctx.inStockXY(x, y, sOff);
    };

    const double stockTopZ = ctx.stock.max.z() + sOff;
    const double top = p.useStockTop ? stockTopZ : std::min(p.topZ, stockTopZ);
    double minCl = 1e30;
    for (int J = 0; J < g.ny; ++J)
        for (int I = 0; I < g.nx; ++I)
            if (inReg(I, J) && inStock(I, J)) minCl = std::min<double>(minCl, clC[g.idx(I, J)]);
    double bottom = std::max(minCl, double(ctx.model.min.z()));
    if (p.limitBottom) bottom = std::max(bottom, p.bottomZ);
    std::vector<double> flats;
    if (p.detectFlats || p.prismatic) {
        const double w = p.flatMinWidth > 0 ? p.flatMinWidth : (p.detectFlats ? tool.diameter : R / 2.0);
        flats = rough::findFlats(cl, {}, std::max(4.0, 0.785 * (w / resF) * (w / resF)), top, bottom);
    }
    const std::vector<double> zs = rough::levels(top, bottom, p, flats);
    if (zs.empty()) {
        op.warnings << QStringLiteral("Kaldırılacak malzeme bulunamadı.");
        return false;
    }

    const double bottomRise = tool.type == ToolType::BallEndMill ? R : std::min(tool.cornerRadius, R);
    std::vector<float> stockTop(N);
    for (int J = 0; J < g.ny; ++J)
        for (int I = 0; I < g.nx; ++I) stockTop[g.idx(I, J)] = inStock(I, J) ? std::max(static_cast<float>(top), hmC[g.idx(I, J)]) : hmC[g.idx(I, J)];
    if (ctx.stockBody) {  // gerçek kütük: üstünde malzeme olmayan yerler havadır
        const std::vector<float> body = stockBodyTops(*ctx.stockBody, g.x0, g.y0, resC, g.nx, g.ny);
        for (size_t q = 0; q < N; ++q)
            stockTop[q] = body[q] <= kEmptyStock ? hmC[q] : std::max(hmC[q], std::min(stockTop[q], body[q] + static_cast<float>(sOff)));
    }

    AdaptiveSettings as;
    as.toolRadius = R;
    as.engagement = std::max(resC, tool.diameter * std::clamp(p.stepOverPct, 2.0, 50.0) / 100.0);
    as.step = std::clamp(0.2 * tool.diameter, 3 * resC, 4.0);
    as.climb = p.climb;
    as.helixRadius = std::max(resC, tool.diameter * std::clamp(p.maxHelixPct, 5.0, 100.0) / 200.0);
    as.maxLink = 3 * tool.diameter;
    const double r2 = std::floor((R / resC - 0.5) * (R / resC - 0.5) + 1e-9);  // yarım hücre tolerans: duvar dibinde ince şerit kalabilir
    const double stampR = R - 0.5 * resC;  // Ham parça yüksekliği güncellemesinde emniyetli taraf

    Builder b{op.path, top + p.safeZ};
    // Takım yarıçapı içindeki en yüksek ham parça noktası (doğru boyunca)
    const int rCells = static_cast<int>(std::ceil((R + resC) / resC));
    auto stockMaxAlong = [&](QPointF a, QPointF c, double extraR = 0) {
        const double L = hyp(a, c);
        const int n = std::max(1, static_cast<int>(std::ceil(L / resC)));
        const int rr = std::max(0, rCells + static_cast<int>(std::ceil(extraR / resC)));
        double mx = -1e30;
        for (int s = 0; s <= n; ++s) {
            const QPointF q = a + (c - a) * (double(s) / n);
            const int ic = static_cast<int>(std::lround((q.x() - g.x0) / resC)), jc = static_cast<int>(std::lround((q.y() - g.y0) / resC));
            for (int j = std::max(0, jc - rr); j <= std::min(g.ny - 1, jc + rr); ++j)
                for (int i = std::max(0, ic - rr); i <= std::min(g.nx - 1, ic + rr); ++i) {
                    if ((i - ic) * (i - ic) + (j - jc) * (j - jc) > rr * rr) continue;
                    mx = std::max<double>(mx, stockTop[g.idx(i, j)]);
                }
        }
        return mx;
    };
    // Takım diskinin (merkez uzaklığı <= rad) altındaki en yüksek ham parça noktası
    // Model duvarı hücreleri (model bu seviyenin üstünde) ızgara yuvarlaması yüzünden diskin kenarına düşebilir;
    // onlar yalnız diskin içindeyse sayılır, ham parça hücreleri ise biraz geniş diskte aranır.
    auto stockMaxInDisc = [&](QPointF c, double rad, double z) {
        const double radW = rad + 0.75 * resC, radM = rad - 0.75 * resC;
        const int rr = static_cast<int>(std::ceil(radW / resC));
        const int ic = static_cast<int>(std::lround((c.x() - g.x0) / resC)), jc = static_cast<int>(std::lround((c.y() - g.y0) / resC));
        double mx = -1e30;
        for (int j = std::max(0, jc - rr); j <= std::min(g.ny - 1, jc + rr); ++j)
            for (int i = std::max(0, ic - rr); i <= std::min(g.nx - 1, ic + rr); ++i) {
                const double d = std::hypot(g.xAt(i) - c.x(), g.yAt(j) - c.y());
                const bool wall = hmC[g.idx(i, j)] > z + 1e-3;
                if (d <= (wall ? radM : radW)) mx = std::max<double>(mx, stockTop[g.idx(i, j)]);
            }
        return mx;
    };
    auto stamp = [&](QPointF a, QPointF c, double z) {
        const double zr = z + bottomRise;
        const int i0 = std::max(0, static_cast<int>(std::floor((std::min(a.x(), c.x()) - R - g.x0) / resC)));
        const int i1 = std::min(g.nx - 1, static_cast<int>(std::ceil((std::max(a.x(), c.x()) + R - g.x0) / resC)));
        const int j0 = std::max(0, static_cast<int>(std::floor((std::min(a.y(), c.y()) - R - g.y0) / resC)));
        const int j1 = std::min(g.ny - 1, static_cast<int>(std::ceil((std::max(a.y(), c.y()) + R - g.y0) / resC)));
        const QPointF d = c - a;
        const double dd = d.x() * d.x() + d.y() * d.y();
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const QPointF q(g.xAt(i), g.yAt(j));
                double t = dd > 1e-12 ? ((q.x() - a.x()) * d.x() + (q.y() - a.y()) * d.y()) / dd : 0.0;
                t = std::clamp(t, 0.0, 1.0);
                if (hyp(q, a + d * t) > stampR) continue;
                float &stv = stockTop[g.idx(i, j)];
                stv = std::min(stv, static_cast<float>(std::max<double>(zr, hmC[g.idx(i, j)])));
            }
    };

    // Seçili unsurlar: takım merkezi yalnızca bu bölgede dolaşır
    std::vector<unsigned char> regionMask;
    if (ctx.region) regionMask = rasterizeRegion(*ctx.region, g.x0, g.y0, resC, g.nx, g.ny);

    AdaptiveStats stats;
    QPointF cur = p.autoStart ? QPointF(sx0 - R, sy0 - R) : QPointF(p.startX, p.startY);
    const double ad = std::max(0.05, p.approachDist);
    const double safeTop = top + p.safeZ;
    int cleanupRings = 0;
    bool atLevel = false;
    bool cancelled = false;
    for (size_t li = 0; li < zs.size() && !cancelled; ++li) {
        const double z = zs[li];
        if (ctx.progress && !ctx.progress(0.1 + 0.9 * double(li) / zs.size())) {
            cancelled = true;
            break;
        }
        // İzinli hücreler: takım bu seviyeye oymadan iner; 8 komşusu da uygun (hücre içinde her konum güvenli)
        std::vector<unsigned char> base(N, 0);
        for (int J = 0; J < g.ny; ++J)
            for (int I = 0; I < g.nx; ++I) base[g.idx(I, J)] = (inReg(I, J) && clC[g.idx(I, J)] <= z + 1e-6) ? 1 : 0;
        rough::applyIslandOffset(base, g.nx, g.ny, resC, p.islandOffset);
        g.allowed.assign(N, 0);
        for (int J = 1; J < g.ny - 1; ++J)
            for (int I = 1; I < g.nx - 1; ++I) {
                bool ok = true;
                for (int dj = -1; dj <= 1 && ok; ++dj)
                    for (int di = -1; di <= 1 && ok; ++di) ok = base[g.idx(I + di, J + dj)] != 0;
                g.allowed[g.idx(I, J)] = ok ? 1 : 0;
            }
        if (!regionMask.empty())
            for (size_t q = 0; q < N; ++q) g.allowed[q] = g.allowed[q] && regionMask[q];
        // Bu seviyede kaldırılacak malzeme: takım diskinin ulaşabildiği ve ham parçanın hâlâ bulunduğu hücreler
        const std::vector<float> dA = distanceTransformSq(g.allowed, g.nx, g.ny);
        g.material.assign(N, 0);
        int matCount = 0;
        for (size_t q = 0; q < N; ++q)
            if (dA[q] <= r2 && stockTop[q] > z + bottomRise + 0.05) {
                g.material[q] = 1;
                ++matCount;
            }
        if (matCount == 0) continue;

        op.path.levelStarts.push_back(op.path.moves.size());
        auto passes = adaptiveClear(g, as, b.hasCur ? QPointF(b.cur.x(), b.cur.y()) : cur, &stats,
                                    [&] { return ctx.progress && !ctx.progress(0.1 + 0.9 * double(li) / zs.size()); });
        for (AdaptivePass &ps : passes) {
            std::vector<QPointF> pts;
            simplify(ps.pts, std::min(0.01, 0.05 * resC), pts);
            if (pts.empty()) continue;
            if (p.smoothRadius > 1e-6 && pts.size() > 2) {
                // Radyus yumuşat: köşeler yuvarlatılır; yuvarlatılmış yol izinli bölgeden çıkıyorsa eskisi kalır
                std::vector<QPointF> f = leadlink::fillet(pts, p.smoothRadius, false, std::max(0.02, 0.5 * resC));
                bool ok = true;
                for (const QPointF &q : f) {
                    const int I = static_cast<int>(std::lround((q.x() - g.x0) / resC)), J = static_cast<int>(std::lround((q.y() - g.y0) / resC));
                    if (I < 0 || J < 0 || I >= g.nx || J >= g.ny || !g.allowed[g.idx(I, J)]) {
                        ok = false;
                        break;
                    }
                }
                if (ok) pts = std::move(f);
            }
            const QPointF e = pts.front();
            const QPointF here(b.cur.x(), b.cur.y());
            const size_t linkFrom = op.path.moves.size();
            if (ps.linkFeed && (p.linkMethod == 0 || p.linkMethod == 3) && atLevel && b.hasCur && std::abs(b.cur.z() - z) < 1e-6) {
                if (p.linkLift > 1e-6) {
                    // Geçiş yüksekliği: temiz bölgede tabana sürtmeden geç
                    b.feed(here.x(), here.y(), z + p.linkLift);
                    b.feed(e.x(), e.y(), z + p.linkLift);
                }
                b.feed(e.x(), e.y(), z);
                // Geçişte yüksek ilerleme: temiz bölgedeki bağlantı hareketleri
                if (p.linkHighFeed)
                    for (size_t q = linkFrom; q < op.path.moves.size(); ++q) op.path.moves[q].feedPct = 300.f;
            } else {
                // Ham parçanın üstünden geç; yol çok yüksekse güvenli yüksekliğe çık
                // Giriş noktasında takımın altındaki en yüksek malzeme (takım diskinin içi; yandaki duvarlar sayılmaz)
                const double startTop = ps.entry == AdaptivePass::Helix ? stockMaxInDisc(ps.helixCenter, R + ps.helixRadius, z) : stockMaxInDisc(e, R, z);
                double hop = std::max(z, startTop) + ad;
                if (b.hasCur && p.linkMethod != 2 && (p.linkMethod == 1 || p.linkTip != 0)) {
                    const double pass = std::max(stockMaxAlong(here, e), z) + ad;
                    if (pass < safeTop - 1e-6 && b.cur.z() <= safeTop - 1e-6) {
                        hop = std::max({hop, pass, double(b.cur.z())});
                        b.rapid(here.x(), here.y(), hop);
                        b.rapid(e.x(), e.y(), hop);
                    } else {
                        b.rapidAbove(e.x(), e.y());
                    }
                } else {
                    b.rapidAbove(e.x(), e.y());
                }
                const double pa = p.passApproach >= 0 ? std::max(0.05, p.passApproach) : ad;
                const double approach = p.approachFromSafety ? std::min(std::max(z, startTop) + pa, safeTop) : safeTop;
                b.rapid(e.x(), e.y(), approach);
                // Malzeme sığsa (en fazla dalma derinliği) veya dik dalış seçiliyse helis yerine doğrudan in
                const bool shallow = startTop - (z + bottomRise) <= p.maxPlunge;
                if (ps.entry == AdaptivePass::Helix && !shallow && p.approach != 3 && !p.noHelixRound) {
                    helixDown(b, ps.helixCenter, ps.helixRadius, ps.helixCcw, approach, z, p.rampAngle);
                    for (int s = 0; s < 36; ++s) {
                        const double a0 = 2 * kPi * s / 36.0, a1 = 2 * kPi * (s + 1) / 36.0;
                        stamp(ps.helixCenter + QPointF(std::cos(a0), std::sin(a0)) * ps.helixRadius,
                              ps.helixCenter + QPointF(std::cos(a1), std::sin(a1)) * ps.helixRadius, z);
                    }
                } else {
                    if (ps.entry == AdaptivePass::Helix && !shallow && p.approach != 3) {
                        // Yuvarlamayı önle: helis yerine helis çapı boyunca düz rampa
                        const QPointF hs(ps.helixCenter.x() + ps.helixRadius, ps.helixCenter.y());
                        const QPointF he(ps.helixCenter.x() - ps.helixRadius, ps.helixCenter.y());
                        b.rapid(hs.x(), hs.y(), approach);
                        const double tanA = std::tan(std::clamp(p.rampAngle, 0.5, 45.0) * kPi / 180.0);
                        const double L = 2 * ps.helixRadius;
                        double zc = approach;
                        bool fwd = true;
                        while (zc > z + 1e-6) {
                            zc = std::max(z, zc - L * tanA);
                            const QPointF t = fwd ? he : hs;
                            b.feed(t.x(), t.y(), zc);
                            fwd = !fwd;
                        }
                        stamp(hs, he, z);
                        b.feed(e.x(), e.y(), z);
                    } else {
                        if (!p.plungeAtFeed) {
                            const double fast = std::max(z, startTop) + pa;
                            if (b.cur.z() > fast + 1e-6) b.rapid(e.x(), e.y(), fast);
                        }
                        b.plunge(e.x(), e.y(), z);
                    }
                }
            }
            stamp(e, e, z);
            for (size_t q = 1; q < pts.size(); ++q) {
                b.feed(pts[q].x(), pts[q].y(), z);
                stamp(pts[q - 1], pts[q], z);
            }
            atLevel = true;
        }
        if (p.cleanupPass) {
            // Temizleme pasosu: takım merkezinin dolaşabildiği bölgenin sınırı boyunca (duvarlarda kalan şeritler)
            const Clipper2Lib::PathsD rings = rough::maskToPaths(g.allowed, g.nx, g.ny, g.x0, g.y0, resC);
            for (const auto &ring : rings) {
                std::vector<QPointF> pts;
                for (const auto &q : ring) pts.emplace_back(q.x, q.y);
                if (pts.size() < 3) continue;
                bool touchesStock = false;
                for (const QPointF &q : pts) touchesStock = touchesStock || (q.x() > sx0 - R && q.x() < sx1 + R && q.y() > sy0 - R && q.y() < sy1 + R);
                if (!touchesStock) continue;
                if (!p.climb) std::reverse(pts.begin(), pts.end());
                pts.push_back(pts.front());
                const QPointF e = pts.front();
                const double hopZ = std::min(safeTop, std::max(z, stockMaxAlong(e, e)) + ad);
                b.rapidAbove(e.x(), e.y());
                b.rapid(e.x(), e.y(), hopZ);
                b.plunge(e.x(), e.y(), z);
                for (size_t q = 1; q < pts.size(); ++q) {
                    b.feed(pts[q].x(), pts[q].y(), z);
                    stamp(pts[q - 1], pts[q], z);
                }
                ++cleanupRings;
            }
            atLevel = false;
        }
    }
    if (p.endRetract == 0) b.retract();
    if (cancelled) {
        op.path = Toolpath{};
        op.warnings << QStringLiteral("Hesap iptal edildi.");
        return false;
    }
    if (op.path.empty()) {
        op.warnings << QStringLiteral("Kaldırılacak malzeme bulunamadı.");
        return false;
    }
    if (stats.overloadLength > 3 * tool.diameter)
        op.warnings << QStringLiteral("Dar bölgelerde %1 mm yol hedef kavramanın üstünde kesiliyor; daha küçük takım düşünün.")
                           .arg(stats.overloadLength, 0, 'f', 0);
    if (stats.plunges > 0)
        op.warnings << QStringLiteral("%1 yerde helis sığmadığı için dik dalış var; takımın merkezden kesebildiğinden emin olun.").arg(stats.plunges);
    return true;
}

// ---------------- 2D trokoidal kanal ----------------

bool computeTrochoidalSlot(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    if (!ctx.drawing || p.geometry.empty()) {
        op.warnings << QStringLiteral("Trokoidal kanal için çizimden kanal orta çizgisini (kontur) seçin.");
        return false;
    }
    const double R = tool.diameter / 2.0;
    const double width = std::max(p.slotWidth, tool.diameter);
    const double rt = (width - tool.diameter) / 2.0 - std::max(0.0, p.allowance);  // trokoid çemberi yarıçapı
    if (rt < 0.05 * R) {
        op.warnings << QStringLiteral("Kanal genişliği takım çapından en az %1 mm büyük olmalı (trokoid için yer yok).")
                           .arg(0.1 * R + 2 * std::max(0.0, p.allowance), 0, 'f', 2);
        return false;
    }
    const double ae = std::clamp(tool.diameter * p.stepOverPct / 100.0, 0.02 * tool.diameter, rt * 1.5);
    if (width > 2.0 * tool.diameter)
        op.warnings << QStringLiteral("Kanal takım çapının iki katından geniş; adaptif cep daha verimli olabilir.");

    std::vector<double> zs;
    {
        const double step = std::max(0.05, p.stepDown);
        if (p.bottomZ >= p.topZ) {
            op.warnings << QStringLiteral("Üst Z, alt Z'den yüksek olmalı.");
            return false;
        }
        const int n = std::max(1, static_cast<int>(std::ceil((p.topZ - p.bottomZ) / step - 1e-9)));
        for (int k = 1; k <= n; ++k) zs.push_back(p.topZ - (p.topZ - p.bottomZ) * k / n);
    }
    Builder b{op.path, ctx.stock.max.z() + p.safeZ};
    const double dir = p.climb ? 1.0 : -1.0;  // tırmanmada saat yönünün tersi döner
    const int segPerLoop = 24;
    for (int gi : p.geometry) {
        if (gi < 0 || gi >= static_cast<int>(ctx.drawing->items.size())) continue;
        std::vector<QPointF> pl = ctx.drawing->items[static_cast<size_t>(gi)].pts;
        if (ctx.drawing->items[static_cast<size_t>(gi)].closed && !pl.empty()) pl.push_back(pl.front());
        if (pl.size() < 2) continue;
        // Yay uzunluğu parametresi
        std::vector<double> cum{0};
        for (size_t k = 1; k < pl.size(); ++k) cum.push_back(cum.back() + hyp(pl[k - 1], pl[k]));
        const double total = cum.back();
        if (total < 1e-6) continue;
        auto at = [&](double u, QPointF &pt, QPointF &tan) {
            u = std::clamp(u, 0.0, total);
            size_t k = static_cast<size_t>(std::upper_bound(cum.begin(), cum.end(), u) - cum.begin());
            k = std::clamp<size_t>(k, 1, pl.size() - 1);
            const double L = std::max(cum[k] - cum[k - 1], 1e-12);
            const double t = (u - cum[k - 1]) / L;
            pt = pl[k - 1] + (pl[k] - pl[k - 1]) * t;
            tan = unit(pl[k] - pl[k - 1]);
        };
        double zPrev = std::max(p.topZ, double(ctx.stock.max.z()));
        for (double z : zs) {
            QPointF c0, t0;
            at(0, c0, t0);
            // Giriş: kanal başında trokoid çemberi üzerinde helis
            const QPointF n0(-t0.y(), t0.x());
            b.rapidAbove(c0.x() + rt * t0.x(), c0.y() + rt * t0.y());
            const double approach = (z == zs.front()) ? zPrev + std::max(0.05, p.approachDist) : zPrev + std::min(0.5, std::max(0.05, p.approachDist));
            b.rapid(c0.x() + rt * t0.x(), c0.y() + rt * t0.y(), approach);
            // helixDown x ekseni açısı 0'dan başlar: yerel çerçeveyi kullanmak için noktaları elle üret
            {
                const double slope = std::tan(std::clamp(p.rampAngle, 0.5, 30.0) * kPi / 180.0);
                const double revs = std::max(0.0, (approach - z) / std::max(2 * kPi * rt * slope, 1e-6));
                const int n = std::max(1, static_cast<int>(std::ceil(revs - 1e-9))) * 36;
                for (int k = 0; k <= n + 36; ++k) {
                    const double a = dir * 2 * kPi * k / 36.0;
                    const double zz = k <= n ? approach + (z - approach) * double(k) / n : z;
                    const QPointF q = c0 + (t0 * std::cos(a) + n0 * std::sin(a)) * rt;
                    b.feed(q.x(), q.y(), zz);
                }
            }
            // Trokoid: merkez her turda ae kadar ilerler
            const int loops = std::max(1, static_cast<int>(std::ceil(total / ae)));
            const int nSeg = loops * segPerLoop;
            for (int k = 1; k <= nSeg; ++k) {
                const double u = total * k / nSeg;
                QPointF c, t;
                at(u, c, t);
                const QPointF n(-t.y(), t.x());
                const double a = dir * 2 * kPi * k / segPerLoop;
                const QPointF q = c + (t * std::cos(a) + n * std::sin(a)) * rt;
                b.feed(q.x(), q.y(), z);
            }
            // Kanal sonunda tam tur
            {
                QPointF c, t;
                at(total, c, t);
                const QPointF n(-t.y(), t.x());
                for (int k = 1; k <= segPerLoop; ++k) {
                    const double a = dir * 2 * kPi * (nSeg + k) / segPerLoop;
                    const QPointF q = c + (t * std::cos(a) + n * std::sin(a)) * rt;
                    b.feed(q.x(), q.y(), z);
                }
            }
            b.retract();
            zPrev = z;
        }
    }
    if (op.path.empty()) {
        op.warnings << QStringLiteral("Seçilen geometriden trokoidal yol üretilemedi.");
        return false;
    }
    return true;
}
