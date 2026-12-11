#include "PathOptions.h"

#include "HeightMap.h"

#include <QHash>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <thread>

namespace pathopt {

namespace {

constexpr double kPi = 3.14159265358979323846;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
QPointF xy(const QVector3D &v) { return QPointF(v.x(), v.y()); }
QVector3D v3(QPointF q, double z) { return QVector3D(float(q.x()), float(q.y()), float(z)); }
bool vertDown(const QVector3D &a, const QVector3D &b) {
    return b.z() < a.z() - 1e-5f && std::abs(a.x() - b.x()) < 1e-4f && std::abs(a.y() - b.y()) < 1e-4f;
}

// Kesim: iki hızlı hareket arasındaki ilerleme dizisi. mv[0] başlangıç noktasıdır (türü önemsiz).
struct Cut {
    std::vector<Move> mv;
    bool closed = false;
    bool flat = false;
    double z = 0;
    int side = 0;  // malzeme tarafı: +1 sağda, -1 solda, 0 bilinmiyor (düz kesimlerde)
    QVector3D front() const { return mv.front().p; }
    QVector3D back() const { return mv.back().p; }
};

void classify(Cut &c) {
    c.closed = c.mv.size() >= 4 && (c.front() - c.back()).length() < 2e-3f;
    double zmin = 1e30, zmax = -1e30;
    for (const Move &m : c.mv) {
        zmin = std::min<double>(zmin, m.p.z());
        zmax = std::max<double>(zmax, m.p.z());
    }
    c.flat = zmax - zmin < 1e-4;
    c.z = zmin;
}

// Gövde hareket türlerini yeniden ata: aşağı dik hareket dalma, diğerleri ilerleme
void retype(Cut &c) {
    for (size_t i = 1; i < c.mv.size(); ++i) c.mv[i].type = vertDown(c.mv[i - 1].p, c.mv[i].p) ? Move::Plunge : Move::Feed;
}

void reverseCut(Cut &c) {
    std::reverse(c.mv.begin(), c.mv.end());
    retype(c);
    c.side = -c.side;
}

// Kapalı kesimi k. noktasından başlat
void rotateClosed(Cut &c, size_t k) {
    if (!c.closed || k == 0 || k + 1 >= c.mv.size()) return;
    std::vector<Move> pts(c.mv.begin(), c.mv.end() - 1);  // son nokta = ilk nokta
    std::rotate(pts.begin(), pts.begin() + static_cast<long>(k), pts.end());
    pts.push_back(pts.front());
    c.mv = std::move(pts);
    retype(c);
}

std::vector<Cut> parse(const std::vector<Move> &mv, bool stripPlunge) {
    std::vector<Cut> out;
    Cut cur;
    bool in = false, has = false;
    QVector3D pos;
    for (const Move &m : mv) {
        if (m.type == Move::Rapid) {
            if (in) {
                out.push_back(std::move(cur));
                cur = Cut{};
                in = false;
            }
            pos = m.p;
            has = true;
            continue;
        }
        if (!in) {
            in = true;
            if (stripPlunge && has && vertDown(pos, m.p)) {
                cur.mv.push_back({Move::Feed, m.p});
                pos = m.p;
                continue;
            }
            cur.mv.push_back({Move::Rapid, has ? pos : m.p});
            if (!has) {
                pos = m.p;
                has = true;
                continue;
            }
        }
        cur.mv.push_back(m);
        pos = m.p;
    }
    if (in) out.push_back(std::move(cur));
    out.erase(std::remove_if(out.begin(), out.end(), [](const Cut &c) { return c.mv.size() < 2; }), out.end());
    for (Cut &c : out) classify(c);
    return out;
}

// Ortam: yükseklik haritası ve ayarlar
struct Env {
    const OpParams &p;
    const Tool &tool;
    const MachiningContext &ctx;
    Family fam;
    double stockTop = 0, safeTop = 0, ad = 1, R = 5, D = 10, res = 0.1, stepXY = 1;
    double allowance = 0, zShift = 0;
    bool mesh = false;
    HeightMap hm, cl;

    Env(const OpParams &pp, const Tool &t, const MachiningContext &c, Family f) : p(pp), tool(t), ctx(c), fam(f) {}

    double clExact(double x, double y) const { return clAtPoint(hm, tool, allowance, x, y) + zShift; }
    double clFast(double x, double y) const { return cl.sample(x, y) + zShift; }
    // a-b doğrusu boyunca malzeme / yüzey en yüksek noktası (bağlantı yüksekliği için)
    double surfMax(QPointF a, QPointF b) const {
        if (fam != Family::Surface3D || !mesh) return stockTop;
        const double L = hyp(a, b);
        const int n = std::max(1, static_cast<int>(std::ceil(L / (res * 0.5))));
        double m = -1e30;
        for (int k = 0; k <= n; ++k) {
            const QPointF q = a + (b - a) * (double(k) / n);
            m = std::max(m, clExact(q.x(), q.y()));
        }
        return m + 0.05;
    }
    double slopeAt(double x, double y) const {
        const double e = std::max(res, 0.05);
        const double gx = (clFast(x + e, y) - clFast(x - e, y)) / (2 * e);
        const double gy = (clFast(x, y + e) - clFast(x, y - e)) / (2 * e);
        return std::atan(std::hypot(gx, gy)) * 180.0 / kPi;
    }
};

// Kesim noktalarını koşula göre böl: koşulu sağlamayan noktalar atılır, kalan diziler ayrı kesim olur.
int splitBy(std::vector<Cut> &cuts, const std::function<bool(const QVector3D &)> &keep) {
    int removed = 0;
    std::vector<Cut> out;
    for (const Cut &c : cuts) {
        Cut r;
        auto flush = [&] {
            if (r.mv.size() >= 2) {
                classify(r);
                retype(r);
                out.push_back(std::move(r));
            }
            r = Cut{};
        };
        for (const Move &m : c.mv) {
            if (keep(m.p)) {
                r.mv.push_back(r.mv.empty() ? Move{Move::Rapid, m.p} : m);
            } else {
                ++removed;
                flush();
            }
        }
        flush();
    }
    cuts = std::move(out);
    return removed;
}

// Düz kesimde malzemenin hangi tarafta kaldığı (CL yüzeyi kesim yüksekliğinden yüksek olan taraf)
void findSide(Cut &c, const Env &e) {
    c.side = 0;
    if (!e.mesh || !c.flat) return;
    const size_t n = c.mv.size();
    const size_t stride = std::max<size_t>(1, n / 16);
    const double d = std::max(e.res * 1.5, 0.3);
    int votes = 0;
    for (size_t i = 1; i < n; i += stride) {
        const QPointF a = xy(c.mv[i - 1].p), b = xy(c.mv[i].p);
        const double L = hyp(a, b);
        if (L < 1e-6) continue;
        const QPointF mid = (a + b) * 0.5, nl(-(b.y() - a.y()) / L, (b.x() - a.x()) / L);
        const QPointF ql = mid + nl * d, qr = mid - nl * d;
        const bool l = e.clFast(ql.x(), ql.y()) > c.z + 0.02, r = e.clFast(qr.x(), qr.y()) > c.z + 0.02;
        if (l && !r) --votes;
        if (r && !l) ++votes;
    }
    c.side = votes > 0 ? 1 : votes < 0 ? -1 : 0;
}

// İşleme yönü: 0 aynı yönlü (tırmanma: malzeme sağda), 1 ters yönlü, 2 karışık (serbest)
void orient(std::vector<Cut> &cuts, const Env &e) {
    const int cd = e.p.cutDir;
    if (cd == 2) return;
    QPointF ref(0, 0);
    bool haveRef = false;
    if (e.ctx.mesh) {
        const double a = e.p.angleDeg * kPi / 180.0;
        ref = QPointF(std::cos(a), std::sin(a));
    }
    for (Cut &c : cuts) {
        if (c.flat) findSide(c, e);
        if (c.flat && c.side != 0) {
            if ((cd == 0 && c.side < 0) || (cd == 1 && c.side > 0)) reverseCut(c);
            continue;
        }
        if (c.closed) continue;
        QPointF d = xy(c.back()) - xy(c.front());
        const double L = std::hypot(d.x(), d.y());
        if (L < 1e-6) continue;
        d /= L;
        if (!haveRef) {
            // Paralellik açısına dik kesimlerde ilk kesimin yönü referans alınır
            if (std::abs(d.x() * ref.x() + d.y() * ref.y()) < 0.3) ref = d;
            haveRef = true;
        }
        const double dot = d.x() * ref.x() + d.y() * ref.y();
        if ((cd == 0 && dot < 0) || (cd == 1 && dot > 0)) reverseCut(c);
    }
}

// Kesim kümesini en yakın sırayla diz (kapalılar en yakın köşeden, karışık yönde açıklar ters çevrilebilir)
void nearestOrder(std::vector<Cut> &set, QPointF &pos, bool allowReverse, bool allowRotate) {
    std::vector<Cut> out;
    out.reserve(set.size());
    std::vector<char> used(set.size(), 0);
    for (size_t n = 0; n < set.size(); ++n) {
        double best = 1e300;
        size_t bi = 0, bk = 0;
        bool rev = false;
        for (size_t s = 0; s < set.size(); ++s) {
            if (used[s]) continue;
            const Cut &c = set[s];
            if (c.closed && allowRotate) {
                for (size_t k = 0; k + 1 < c.mv.size(); ++k) {
                    const double d = hyp(pos, xy(c.mv[k].p));
                    if (d < best) best = d, bi = s, bk = k, rev = false;
                }
            } else {
                const double d0 = hyp(pos, xy(c.front()));
                if (d0 < best) best = d0, bi = s, bk = 0, rev = false;
                if (allowReverse && !c.closed) {
                    const double d1 = hyp(pos, xy(c.back()));
                    if (d1 < best) best = d1, bi = s, bk = 0, rev = true;
                }
            }
        }
        used[bi] = 1;
        Cut c = set[bi];
        if (bk > 0) rotateClosed(c, bk);
        if (rev) reverseCut(c);
        pos = xy(c.back());
        out.push_back(std::move(c));
    }
    set = std::move(out);
}

struct BBox {
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    void add(QPointF q) {
        x0 = std::min(x0, q.x()), y0 = std::min(y0, q.y());
        x1 = std::max(x1, q.x()), y1 = std::max(y1, q.y());
    }
    bool overlaps(const BBox &o, double m) const { return x0 - m <= o.x1 && o.x0 - m <= x1 && y0 - m <= o.y1 && o.y0 - m <= y1; }
};
BBox boxOf(const Cut &c) {
    BBox b;
    for (const Move &m : c.mv) b.add(xy(m.p));
    return b;
}

// Sıralama: gruplar (aynı Z'deki düz kesimler / yüzey kesimleri) korunur, grup içinde en yakın.
// Bölgesel: her bölge (üst üste binen kesimler) tabanına kadar bitirilir, sonra diğerine geçilir.
void orderCuts(std::vector<Cut> &cuts, const Env &e, QPointF &pos) {
    if (cuts.empty()) return;
    const OpParams &p = e.p;
    const bool rev = p.cutDir == 2, rot = true;
    if (p.regional) {
        // Bölge ataması: düz kesimler üstten alta; bir üst seviyede tek bir bölgeyle örtüşen kesim o bölgeye katılır,
        // birden çok bölgeyi birleştiren kesim yeni bölge açar (üstteki bölgeler bitince işlenir).
        std::vector<int> region(cuts.size(), -1);
        std::vector<BBox> boxes;
        for (const Cut &c : cuts) boxes.push_back(boxOf(c));
        int nreg = 0;
        const double m = std::max(e.res * 2, e.stepXY * 1.5);
        std::vector<size_t> idx(cuts.size());
        for (size_t i = 0; i < idx.size(); ++i) idx[i] = i;
        std::stable_sort(idx.begin(), idx.end(), [&](size_t a, size_t b) {
            const double za = cuts[a].flat ? cuts[a].z : 1e9, zb = cuts[b].flat ? cuts[b].z : 1e9;
            return za > zb + 1e-6;
        });
        std::vector<size_t> prevLevel, curLevel;
        double curZ = 1e30;
        for (size_t ii = 0; ii < idx.size(); ++ii) {
            const size_t i = idx[ii];
            const double zi = cuts[i].flat ? cuts[i].z : 1e9;
            if (std::abs(zi - curZ) > 1e-6) {
                if (!curLevel.empty()) prevLevel = curLevel;
                curLevel.clear();
                curZ = zi;
            }
            std::vector<int> hits;
            for (size_t j : prevLevel)
                if (boxes[i].overlaps(boxes[j], m) && std::find(hits.begin(), hits.end(), region[j]) == hits.end()) hits.push_back(region[j]);
            // Aynı seviyede örtüşen kesimler (yüzey kesimleri) aynı bölgede
            for (size_t j : curLevel)
                if (boxes[i].overlaps(boxes[j], m) && std::find(hits.begin(), hits.end(), region[j]) == hits.end()) hits.push_back(region[j]);
            region[i] = hits.size() == 1 ? hits.front() : nreg++;
            curLevel.push_back(i);
        }
        std::vector<Cut> out;
        for (int r = 0; r < nreg; ++r) {
            std::vector<Cut> part;
            for (size_t ii = 0; ii < idx.size(); ++ii)
                if (region[idx[ii]] == r) part.push_back(cuts[idx[ii]]);
            // Bölge içinde seviye seviye
            size_t s = 0;
            while (s < part.size()) {
                size_t t = s + 1;
                while (t < part.size() && part[t].flat == part[s].flat && (!part[s].flat || std::abs(part[t].z - part[s].z) < 1e-6)) ++t;
                std::vector<Cut> grp(part.begin() + static_cast<long>(s), part.begin() + static_cast<long>(t));
                if (p.order == 0) nearestOrder(grp, pos, rev, rot);
                else pos = xy(grp.back().back());
                for (Cut &c : grp) out.push_back(std::move(c));
                s = t;
            }
        }
        cuts = std::move(out);
        return;
    }
    if (p.order != 0) {
        pos = xy(cuts.back().back());
        return;
    }
    std::vector<Cut> out;
    size_t s = 0;
    while (s < cuts.size()) {
        size_t t = s + 1;
        while (t < cuts.size() && cuts[t].flat == cuts[s].flat && (!cuts[s].flat || std::abs(cuts[t].z - cuts[s].z) < 1e-6)) ++t;
        std::vector<Cut> grp(cuts.begin() + static_cast<long>(s), cuts.begin() + static_cast<long>(t));
        nearestOrder(grp, pos, rev, rot);
        for (Cut &c : grp) out.push_back(std::move(c));
        s = t;
    }
    cuts = std::move(out);
}

// Köşeleri yumuşat: XY'de yayma (Laplace) ile köşe yuvarlatılır. Düz kesimde oyma yapan nokta eski yerinde kalır;
// yüzey kesiminde Z yeniden CL'den alınır (oyma olmaz).
int smoothCuts(std::vector<Cut> &cuts, const Env &e) {
    const double r = e.p.minRadius > 1e-6 ? e.p.minRadius : 0.2 * e.R;
    int reverted = 0;
    for (Cut &c : cuts) {
        const size_t n = c.mv.size();
        if (n < 4) continue;
        double L = 0;
        for (size_t i = 1; i < n; ++i) L += hyp(xy(c.mv[i - 1].p), xy(c.mv[i].p));
        const double avg = std::max(1e-3, L / (n - 1));
        const int iters = std::clamp(static_cast<int>(std::lround((r / avg) * (r / avg))), 1, 200);
        std::vector<QPointF> q(n), orig(n);
        for (size_t i = 0; i < n; ++i) q[i] = orig[i] = xy(c.mv[i].p);
        const bool closed = c.closed;
        const size_t m = closed ? n - 1 : n;  // kapalıda son nokta ilkin kopyası
        for (int it = 0; it < iters; ++it) {
            std::vector<QPointF> nq = q;
            for (size_t i = 0; i < m; ++i) {
                if (!closed && (i == 0 || i + 1 == n)) continue;
                const QPointF a = q[(i + m - 1) % m], b = q[(i + 1) % m];
                nq[i] = (a + q[i] * 2.0 + b) * 0.25;
            }
            if (closed) nq[n - 1] = nq[0];
            q = std::move(nq);
        }
        for (size_t i = 0; i < n; ++i) {
            if (c.flat) {
                if (e.clExact(q[i].x(), q[i].y()) <= c.z + 0.002) c.mv[i].p = v3(q[i], c.z);
                else ++reverted;
            } else {
                c.mv[i].p = v3(q[i], e.clExact(q[i].x(), q[i].y()));
            }
        }
        if (closed) c.mv[n - 1].p = c.mv[0].p;
        retype(c);
    }
    return reverted;
}

// Son paso yana kayma: düz kesimden önce, malzemeden uzak tarafa w kadar kaydırılmış bir ön paso
std::vector<Cut> finalStepPasses(std::vector<Cut> &cuts, const Env &e, int &skipped) {
    const double w = e.D * e.p.finalStepPct / 100.0;
    std::vector<Cut> out;
    for (Cut &c : cuts) {
        if (c.flat && w > 1e-6) {
            if (c.side == 0) findSide(c, e);
            if (c.side != 0) {
                Cut pre = c;
                const size_t n = c.mv.size();
                const size_t m = c.closed ? n - 1 : n;
                bool ok = true;
                for (size_t i = 0; i < n && ok; ++i) {
                    const size_t ii = c.closed ? i % m : i;
                    const QPointF a = xy(c.mv[c.closed ? (ii + m - 1) % m : (ii > 0 ? ii - 1 : ii)].p);
                    const QPointF b = xy(c.mv[c.closed ? (ii + 1) % m : std::min(ii + 1, n - 1)].p);
                    QPointF d = b - a;
                    const double L = std::hypot(d.x(), d.y());
                    if (L < 1e-9) continue;
                    d /= L;
                    // Malzeme sağdaysa (side +1) boş taraf sol: sol normal (-dy, dx)
                    const QPointF nfree = c.side > 0 ? QPointF(-d.y(), d.x()) : QPointF(d.y(), -d.x());
                    const QPointF q = xy(c.mv[ii].p) + nfree * w;
                    if (e.clExact(q.x(), q.y()) > c.z + 0.002) ok = false;
                    pre.mv[i].p = v3(q, c.z);
                }
                if (ok) {
                    if (c.closed) pre.mv.back().p = pre.mv.front().p;
                    retype(pre);
                    out.push_back(std::move(pre));
                } else {
                    ++skipped;
                }
            }
        }
        out.push_back(std::move(c));
    }
    return out;
}

// Çıkış yolu oluşturucu
struct Out {
    Toolpath &tp;
    QVector3D cur;
    bool has = false;
    explicit Out(Toolpath &t) : tp(t) {}
    void add(Move::Type t, const QVector3D &p) {
        if (has && (p - cur).lengthSquared() < 1e-10f) return;
        tp.moves.push_back({t, p});
        cur = p;
        has = true;
    }
    void rapid(double x, double y, double z) { add(Move::Rapid, QVector3D(float(x), float(y), float(z))); }
    void feed(double x, double y, double z) { add(Move::Feed, QVector3D(float(x), float(y), float(z))); }
    void plunge(double x, double y, double z) { add(Move::Plunge, QVector3D(float(x), float(y), float(z))); }
};

// Havadan yüzeye giriş (3D): helis veya kesim boyunca rampa; olmazsa dik dalış
void enterSurface(Out &b, const Cut &c, const Env &e) {
    const OpParams &p = e.p;
    const QVector3D S = c.front();
    const double zTop = b.cur.z();
    const double slope = std::tan(std::clamp(p.rampAngle, 0.5, 45.0) * kPi / 180.0);
    if (zTop <= S.z() + 1e-6 || p.approach == 0 || p.approach == 3 || !e.mesh) {
        b.plunge(S.x(), S.y(), S.z());
        return;
    }
    if (p.approach == 1) {
        const double rMax = std::max(e.res, e.D * std::clamp(p.maxHelixPct, 1.0, 200.0) / 200.0);
        const double rMin = std::max(e.res, e.D * std::clamp(p.minHelixPct, 1.0, 200.0) / 200.0);
        const bool ccw = p.cutDir != 1;
        for (double r = rMax; r >= rMin - 1e-9; r *= 0.75) {
            for (int k = 0; k < 8; ++k) {
                const double ang = k * kPi / 4;
                const QPointF cc = xy(S) + QPointF(std::cos(ang), std::sin(ang)) * r;
                bool ok = true;
                for (int s = 0; s < 24 && ok; ++s) {
                    const QPointF q = cc + QPointF(std::cos(2 * kPi * s / 24), std::sin(2 * kPi * s / 24)) * r;
                    ok = e.clExact(q.x(), q.y()) <= S.z() + 0.002;
                }
                if (!ok) continue;
                const double a0 = std::atan2(S.y() - cc.y(), S.x() - cc.x());
                const double drop = 2 * kPi * r * slope;
                const int turns = std::max(1, static_cast<int>(std::ceil((zTop - S.z()) / std::max(1e-6, drop))));
                const int steps = turns * 24;
                for (int s = 1; s <= steps; ++s) {
                    const double a = a0 + (ccw ? 1 : -1) * 2 * kPi * s / 24;
                    const double z = zTop - (zTop - S.z()) * s / steps;
                    const QPointF q = s == steps ? xy(S) : cc + QPointF(std::cos(a), std::sin(a)) * r;
                    b.feed(q.x(), q.y(), z);
                }
                return;
            }
            if (r <= rMin + 1e-9) break;
        }
        // Helis sığmadı: rampaya geç
    }
    // Rampa: kesim boyunca eğimle in (yolun üstünde kalır, oyma olmaz), yola oturunca başa dön
    double s = 0;
    size_t merged = 0;
    for (size_t i = 1; i < c.mv.size(); ++i) {
        s += hyp(xy(c.mv[i].p), xy(c.mv[i - 1].p));
        const double zr = zTop - s * slope;
        const double pz = c.mv[i].p.z();
        b.feed(c.mv[i].p.x(), c.mv[i].p.y(), std::max(zr, pz));
        if (zr <= pz + 1e-6) {
            merged = i;
            break;
        }
    }
    if (merged == 0) {
        const QVector3D L = c.back();
        b.plunge(L.x(), L.y(), L.z());
        merged = c.mv.size() - 1;
    }
    for (size_t j = merged; j-- > 0;) b.feed(c.mv[j].p.x(), c.mv[j].p.y(), c.mv[j].p.z());
}

// Bağlantıları yeniden kur: hızlı hareketler, güvenlik mesafesi, yaklaşma ve dalış
void relink(const std::vector<Cut> &cuts, Toolpath &tp, const Env &e) {
    const OpParams &p = e.p;
    Toolpath out;
    Out b(out);
    const bool surf = e.fam == Family::Surface3D;
    for (const Cut &c : cuts) {
        const QVector3D S = c.front();
        bool linked = false;
        if (!b.has) {
            if (!p.autoStart) b.rapid(p.startX, p.startY, e.safeTop);
            b.rapid(S.x(), S.y(), e.safeTop);
        } else {
            const QVector3D E = b.cur;
            const double d = hyp(xy(E), xy(S));
            if (surf && e.mesh && p.linkMethod == 0) {
                if (!c.flat && d <= 2.0 * e.stepXY + 1e-6) {
                    // Komşu paso: yüzeyi izleyerek (geçiş yüksekliği kadar kalkık) geç
                    const double lift = std::max(0.0, p.linkLift);
                    const int n = std::max(1, static_cast<int>(std::ceil(d / e.res)));
                    if (lift > 0) b.feed(E.x(), E.y(), E.z() + lift);
                    for (int k = 1; k < n; ++k) {
                        const QPointF q = xy(E) + (xy(S) - xy(E)) * (double(k) / n);
                        b.feed(q.x(), q.y(), e.clExact(q.x(), q.y()) + lift);
                    }
                    b.feed(S.x(), S.y(), S.z() + lift);
                    if (lift > 0) b.plunge(S.x(), S.y(), S.z());
                    linked = true;
                } else if (d <= std::max(2.0 * e.R, 2.0 * e.stepXY) + 1e-6) {
                    const double hl = std::max({double(E.z()), double(S.z()), e.surfMax(xy(E), xy(S))}) + std::max(0.0, p.linkLift);
                    if (hl <= std::max(E.z(), S.z()) + e.ad + 1e-6) {
                        if (hl > E.z() + 1e-6) b.feed(E.x(), E.y(), hl);
                        b.feed(S.x(), S.y(), hl);
                        b.plunge(S.x(), S.y(), S.z());
                        linked = true;
                    }
                }
            }
            if (!linked) {
                double hz = p.linkMethod == 2 ? e.safeTop : std::max({e.surfMax(xy(E), xy(S)), double(E.z()), double(S.z())}) + e.ad;
                if (hz >= e.safeTop - 1e-6) hz = e.safeTop;
                hz = std::max<double>(hz, E.z());
                // Ham parça üstünün altındaki atlamalar ilerlemeyle (G01): önceki işlemden kalan malzeme bilinmez
                if (surf && hz < e.stockTop + e.ad - 1e-6) {
                    b.feed(E.x(), E.y(), hz);
                    b.feed(S.x(), S.y(), hz);
                } else {
                    b.rapid(E.x(), E.y(), hz);
                    b.rapid(S.x(), S.y(), hz);
                }
            }
        }
        if (!linked) {
            if (surf) {
                // Yaklaşma düzlemi: kesim başlangıcının güvenlik mesafesi kadar üstü
                const double ap = std::min(e.safeTop, double(S.z()) + e.ad);
                // Hızlı iniş sınırı: Emniyet mesafesinden yaklaş -> ham parça üstü + güvenlik mesafesi;
                // İlerleme hızıyla dal kapalı -> önceki pay + güvenlik mesafesi (bırakılan malzemenin hemen üstü)
                double fastTo = p.approachFromSafety ? std::min(e.safeTop, e.stockTop + e.ad) : e.safeTop;
                if (!p.plungeAtFeed) fastTo = std::min(fastTo, std::max(ap, double(S.z()) + std::max(0.0, p.refAllowance) + e.ad));
                if (b.cur.z() > fastTo + 1e-6) b.rapid(S.x(), S.y(), fastTo);
                if (b.cur.z() > ap + 1e-6) b.plunge(S.x(), S.y(), ap);
                enterSurface(b, c, e);
            } else {
                // 2D: kesimin kendi başlangıç noktasına (malzeme üstü veya temizlenmiş bölge) in
                const double hz = b.cur.z();
                if (S.z() >= hz - 1e-6) {
                    b.rapid(S.x(), S.y(), S.z());
                } else if (!p.plungeAtFeed) {
                    b.rapid(S.x(), S.y(), S.z());
                } else {
                    const double fast = p.approachFromSafety ? std::max(double(S.z()), e.stockTop + e.ad) : hz;
                    if (fast < hz - 1e-6) b.rapid(S.x(), S.y(), fast);
                    b.plunge(S.x(), S.y(), S.z());
                }
            }
        }
        for (size_t i = 1; i < c.mv.size(); ++i) b.add(c.mv[i].type == Move::Rapid ? Move::Feed : c.mv[i].type, c.mv[i].p);
    }
    if (p.endRetract == 0 && b.has) b.rapid(b.cur.x(), b.cur.y(), e.safeTop);
    tp.moves = std::move(out.moves);
}

void applyDrill(Operation &op, const MachiningContext &ctx) {
    const OpParams &p = op.p;
    const double stockTop = ctx.stock.max.z() + std::max(0.0, p.stockOffset);
    const double safeTop = stockTop + p.safeZ;
    const double ad = std::max(0.1, p.approachDist);
    QPointF pos = p.autoStart ? (op.path.cycles.empty() || op.path.cycles.front().holes.empty() ? QPointF() : op.path.cycles.front().holes.front())
                              : QPointF(p.startX, p.startY);
    for (DrillCycle &c : op.path.cycles) {
        c.rPlane = std::max(ad, stockTop + ad - c.topZ);  // R düzlemi: malzeme üstünden güvenlik mesafesi
        c.retractToR = p.endRetract == 1;
        if (p.order == 0 && !c.holes.empty()) {
            std::vector<QPointF> ordered;
            std::vector<char> used(c.holes.size(), 0);
            for (size_t k = 0; k < c.holes.size(); ++k) {
                size_t best = 0;
                double bd = 1e300;
                for (size_t i = 0; i < c.holes.size(); ++i)
                    if (!used[i] && hyp(c.holes[i], pos) < bd) bd = hyp(c.holes[i], pos), best = i;
                used[best] = 1;
                pos = c.holes[best];
                ordered.push_back(pos);
            }
            c.holes = std::move(ordered);
        } else if (!c.holes.empty()) {
            pos = c.holes.back();
        }
    }
    // Önizleme hareketleri: G98 başlangıç seviyesine, G99 R düzlemine döner
    Toolpath tp;
    Out b(tp);
    for (const DrillCycle &c : op.path.cycles) {
        const double rz = c.topZ + c.rPlane;
        const double initial = std::max(safeTop, rz);
        for (const QPointF &h : c.holes) {
            if (!b.has) b.rapid(h.x(), h.y(), initial);
            else b.rapid(h.x(), h.y(), b.cur.z());
            b.rapid(h.x(), h.y(), rz);
            b.plunge(h.x(), h.y(), c.depthZ);
            b.rapid(h.x(), h.y(), c.retractToR ? rz : initial);
        }
    }
    if (p.endRetract == 0 && b.has) b.rapid(b.cur.x(), b.cur.y(), safeTop);
    op.path.moves = std::move(tp.moves);
}

const Tool *findToolIn(const MachiningContext &ctx, int n) {
    if (!ctx.tools) return nullptr;
    for (const Tool &t : ctx.tools->tools)
        if (t.number == n) return &t;
    return nullptr;
}

}  // namespace

Family familyOf(OpType t) {
    switch (t) {
    case OpType::ZLevelRough:
    case OpType::RestRough:
    case OpType::AdaptiveRough: return Family::Rough;
    case OpType::Drilling:
    case OpType::GunDrill: return Family::Drill;
    case OpType::ParallelFinish:
    case OpType::ZConstFinish:
    case OpType::FloorFinish:
    case OpType::CornerClean:
    case OpType::SpringPass:
    case OpType::Scallop:
    case OpType::ProjectCurve:
    case OpType::ProjectBoundary:
    case OpType::ProjectFlow:
    case OpType::ProjectCircular:
    case OpType::SurfaceForm: return Family::Surface3D;
    default: return Family::Mill2D;
    }
}

bool nativeSlope(OpType t) {
    return t == OpType::ParallelFinish || t == OpType::ZConstFinish || t == OpType::SurfaceForm || t == OpType::FloorFinish;
}

void apply(Operation &op, const MachiningContext &ctx, const Tool &tool, double allowanceUsed) {
    const Family fam = familyOf(op.type);
    if (fam == Family::Rough) return;
    if (fam == Family::Drill) {
        applyDrill(op, ctx);
        return;
    }
    if (op.path.moves.empty()) return;
    const OpParams &p = op.p;
    Env e(p, tool, ctx, fam);
    e.stockTop = ctx.stock.max.z();
    e.safeTop = e.stockTop + p.safeZ;
    e.ad = std::max(0.05, p.approachDist);
    e.D = tool.diameter;
    e.R = tool.diameter / 2.0;
    e.res = std::clamp(p.resolution, 0.02, 1.0);
    e.stepXY = std::max(e.res, tool.diameter * p.stepOverPct / 100.0);
    e.allowance = allowanceUsed;
    const bool surf = fam == Family::Surface3D;
    if (surf && ctx.mesh && !ctx.mesh->empty()) {
        e.hm = HeightMap::fromMesh(*ctx.mesh, e.res, e.R + 2 * e.res + 1 + std::max(0.0, p.stockOffset), ctx.model.min.z());
        e.cl = computeClMap(e.hm, tool, allowanceUsed);
        e.mesh = true;
    }

    std::vector<Cut> cuts = parse(op.path.moves, surf);
    QPointF pos = p.autoStart ? (cuts.empty() ? QPointF() : xy(cuts.front().front())) : QPointF(p.startX, p.startY);

    if (surf) {
        // Z payı: motor XY payıyla hesapladı, Z farkı yol yüksekliğine eklenir (duvarda XY payı, tabanda Z payı)
        const double dz = (p.useXYZAllowance ? p.zAllowance : p.allowance) - allowanceUsed;
        if (std::abs(dz) > 1e-6) {
            e.zShift = dz;
            for (Cut &c : cuts) {
                for (Move &m : c.mv) m.p.setZ(m.p.z() + float(dz));
                classify(c);
            }
        }
        // Derinlik sınırları: Başlangıç derinliği (kütük seviyesi değilse) ve kesme derinliği (model tabanı değilse)
        if (!p.useStockTop || p.limitBottom) {
            const double top = p.useStockTop ? 1e30 : p.topZ, bot = p.limitBottom ? p.bottomZ : -1e30;
            splitBy(cuts, [&](const QVector3D &q) { return q.z() <= top + 1e-6 && q.z() >= bot - 1e-6; });
            if (cuts.empty()) op.warnings << QStringLiteral("Başlangıç / kesme derinliği aralığında takım yolu kalmadı.");
        }
        // Alan seçimi (eğim): motoru eğimi bilmeyen stratejilerde yol üzerinde süzülür
        if (e.mesh && p.slopeMode != 0 && !nativeSlope(op.type)) {
            splitBy(cuts, [&](const QVector3D &q) {
                const double s = e.slopeAt(q.x(), q.y());
                return p.slopeMode == 1 ? s < p.slopeLimitDeg : s >= p.slopeLimitDeg;
            });
            if (cuts.empty()) op.warnings << QStringLiteral("Alan seçimi (eğim) sonrası işlenecek yüzey kalmadı.");
        }
        // Kütük tipi: önceki takımın bıraktığı -> yalnız artık malzeme olan yerler
        if (e.mesh && p.stockType == 1) {
            const Tool *ref = findToolIn(ctx, p.refToolNumber);
            if (!ref) {
                op.warnings << QStringLiteral("Kaba işleme takımı T%1 kütüphanede yok; artık bölge süzmesi yapılmadı.").arg(p.refToolNumber);
            } else if (ref->diameter <= tool.diameter + 1e-6 && ref->cornerRadius <= tool.cornerRadius + 1e-6) {
                op.warnings << QStringLiteral("Önceki takım (T%1) bu takımdan büyük değil; artık malzeme yok sayıldı, tüm yüzey işlenir.").arg(ref->number);
            } else {
                // Her CL noktasında temas normali (CL yüzeyi eğiminden) bulunur; büyük takım aynı temas noktasına
                // normal doğrultusunda yerleştirildiğinde modele çarpıyorsa (ulaşamıyorsa) orada artık malzeme vardır.
                double rc = std::min(tool.cornerRadius, e.R);
                if (tool.type == ToolType::BallEndMill) rc = e.R;
                rc = std::max(rc, 0.05);
                double rr = std::min(ref->cornerRadius, ref->diameter / 2.0);
                if (ref->type == ToolType::BallEndMill) rr = ref->diameter / 2.0;
                const double ac = allowanceUsed, ar = std::max(0.0, p.refAllowance);
                const double tol = std::max(0.03, e.res * 0.25);
                splitBy(cuts, [&](const QVector3D &q) {
                    const double qz = q.z() - e.zShift;
                    const double d = e.res;
                    const double gx = (e.cl.sample(q.x() + d, q.y()) - e.cl.sample(q.x() - d, q.y())) / (2 * d);
                    const double gy = (e.cl.sample(q.x(), q.y() + d) - e.cl.sample(q.x(), q.y() - d)) / (2 * d);
                    QVector3D n(float(-gx), float(-gy), 1.0f);
                    n.normalize();
                    const QVector3D center(q.x(), q.y(), float(qz + rc));
                    const QVector3D contact = center - n * float(rc + ac);
                    const QVector3D refCenter = contact + n * float(rr + ar);
                    const double refTip = refCenter.z() - rr;
                    return clAtPoint(e.hm, *ref, ar, refCenter.x(), refCenter.y()) > refTip + tol;
                });
                if (cuts.empty()) op.warnings << QStringLiteral("T%1'in bıraktığı artık malzeme bulunamadı.").arg(ref->number);
            }
        }
        if (cuts.empty()) {
            op.path.moves.clear();
            return;
        }
        // Köşeleri yumuşat
        if (p.smoothCorners && e.mesh) {
            const int rev = smoothCuts(cuts, e);
            if (rev > 0) op.warnings << QStringLiteral("Köşe yumuşatma: %1 nokta yüzeye zarar vereceği için yuvarlatılmadı.").arg(rev);
        }
        // Yön ve sıra
        orient(cuts, e);
        orderCuts(cuts, e, pos);
        // Son paso yana kayma: duvar pasolarından önce ön paso
        if (p.finalStepPct > 1e-6 && e.mesh) {
            int skipped = 0;
            cuts = finalStepPasses(cuts, e, skipped);
            if (skipped > 0) op.warnings << QStringLiteral("Son paso kayması: %1 pasoda yer yok (yüzeye çarpar), ön paso atlandı.").arg(skipped);
        }
        // Temizleme pasosu: kapalı duvar pasoları bir tur daha (boşa paso, esnemeyi alır)
        if (p.cleanupPass) {
            int n = 0;
            for (Cut &c : cuts)
                if (c.closed && c.flat) {
                    const size_t m = c.mv.size();
                    for (size_t i = 1; i < m; ++i) c.mv.push_back({Move::Feed, c.mv[i].p});
                    ++n;
                }
            if (n == 0) {
                // Kapalı paso yoksa son kesim tekrarlanır
                Cut last = cuts.back();
                cuts.push_back(last);
            }
        }
        // Önceki pay > paso miktarı ise yüzeye paralel ön pasolar (yukarıdan aşağı)
        const double extra = p.refAllowance - (p.useXYZAllowance ? std::min(p.xyAllowance, p.zAllowance) : p.allowance);
        if (p.stepDown > 1e-6 && extra > p.stepDown + 1e-6) {
            const int n = static_cast<int>(std::ceil(extra / p.stepDown - 1e-9));
            std::vector<Cut> all;
            for (int k = 1; k < n; ++k) {
                const double off = p.evenSteps ? extra * (n - k) / n : extra - p.stepDown * k;
                for (const Cut &c : cuts) {
                    Cut s = c;
                    for (Move &m : s.mv) m.p.setZ(m.p.z() + float(off));
                    classify(s);
                    all.push_back(std::move(s));
                }
            }
            for (Cut &c : cuts) all.push_back(std::move(c));
            cuts = std::move(all);
        }
    } else {
        // 2D: birbirinden bağımsız kesimler (aynı Z aralığındakiler) en yakın sırayla
        const bool independent = op.type == OpType::TextEngrave || op.type == OpType::ThreadMill || op.type == OpType::TrochoidalSlot ||
                                 op.type == OpType::Chamfer2D;
        if (independent && p.order == 0) {
            std::vector<Cut> out;
            size_t s = 0;
            auto sig = [](const Cut &c) {
                double a = 1e30, b2 = -1e30;
                for (const Move &m : c.mv) a = std::min<double>(a, m.p.z()), b2 = std::max<double>(b2, m.p.z());
                return std::make_pair(std::lround(a * 1000), std::lround(b2 * 1000));
            };
            while (s < cuts.size()) {
                size_t t = s + 1;
                while (t < cuts.size() && sig(cuts[t]) == sig(cuts[s])) ++t;
                std::vector<Cut> grp(cuts.begin() + static_cast<long>(s), cuts.begin() + static_cast<long>(t));
                nearestOrder(grp, pos, false, false);
                for (Cut &c : grp) out.push_back(std::move(c));
                s = t;
            }
            cuts = std::move(out);
        }
    }
    relink(cuts, op.path, e);
}

}  // namespace pathopt
