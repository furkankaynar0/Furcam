#include "PathOptions.h"
#include "Parallel.h"

#include "HeightMap.h"
#include "LeadLink.h"
#include "RoughExtras.h"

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
std::vector<Cut> finalStepPasses(std::vector<Cut> &cuts, const Env &e, int &skipped, std::vector<double> widths = {}) {
    if (widths.empty()) widths.push_back(e.D * e.p.finalStepPct / 100.0);
    std::vector<Cut> out;
    for (Cut &c : cuts) {
        for (const double w : widths)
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
    // Ardışık kesimler arasındaki yüzey yükseklikleri önceden, paralel hesaplanır (her biri bağımsız)
    struct Gap {
        QVector3D from, to;
        bool ready = false;
        double top = 0;             // surfMax(from, to)
        std::vector<double> along;  // komşu pasoya yüzeyi izleyerek geçişteki ara noktalar
    };
    auto stepsOf = [&](double d) { return std::max(1, static_cast<int>(std::ceil(d / e.res))); };
    auto follows = [&](const Cut &c, double d) { return p.linkMethod == 0 && !c.flat && d <= 2.0 * e.stepXY + 1e-6; };
    auto between = [&](const QVector3D &E, const QVector3D &S, const Cut &c) {
        Gap g{E, S, true, 0, {}};
        const double d = hyp(xy(E), xy(S));
        if (follows(c, d)) {
            const int n = stepsOf(d);
            for (int k = 1; k < n; ++k) {
                const QPointF q = xy(E) + (xy(S) - xy(E)) * (double(k) / n);
                g.along.push_back(e.clExact(q.x(), q.y()));
            }
        } else {
            g.top = e.surfMax(xy(E), xy(S));
        }
        return g;
    };
    std::vector<Gap> gaps(cuts.size());
    if (surf && e.mesh)
        parallelFor(static_cast<int>(cuts.size()), [&](int k) {
            if (k > 0) gaps[size_t(k)] = between(cuts[size_t(k) - 1].back(), cuts[size_t(k)].front(), cuts[size_t(k)]);
        });
    for (size_t ci = 0; ci < cuts.size(); ++ci) {
        const Cut &c = cuts[ci];
        const QVector3D S = c.front();
        bool linked = false;
        if (!b.has) {
            if (!p.autoStart) b.rapid(p.startX, p.startY, e.safeTop);
            b.rapid(S.x(), S.y(), e.safeTop);
        } else {
            const QVector3D E = b.cur;
            const double d = hyp(xy(E), xy(S));
            Gap &g = gaps[ci];
            if (surf && e.mesh && !(g.ready && g.from == E && g.to == S)) g = between(E, S, c);
            const double top = surf && e.mesh ? g.top : e.surfMax(xy(E), xy(S));
            if (surf && e.mesh && p.linkMethod == 0) {
                if (follows(c, d)) {
                    // Komşu paso: yüzeyi izleyerek (geçiş yüksekliği kadar kalkık) geç
                    const double lift = std::max(0.0, p.linkLift);
                    const int n = stepsOf(d);
                    if (lift > 0) b.feed(E.x(), E.y(), E.z() + lift);
                    for (int k = 1; k < n; ++k) {
                        const QPointF q = xy(E) + (xy(S) - xy(E)) * (double(k) / n);
                        b.feed(q.x(), q.y(), g.along[size_t(k) - 1] + lift);
                    }
                    b.feed(S.x(), S.y(), S.z() + lift);
                    if (lift > 0) b.plunge(S.x(), S.y(), S.z());
                    linked = true;
                } else if (d <= std::max(2.0 * e.R, 2.0 * e.stepXY) + 1e-6) {
                    const double hl = std::max({double(E.z()), double(S.z()), top}) + std::max(0.0, p.linkLift);
                    if (hl <= std::max(E.z(), S.z()) + e.ad + 1e-6) {
                        if (hl > E.z() + 1e-6) b.feed(E.x(), E.y(), hl);
                        b.feed(S.x(), S.y(), hl);
                        b.plunge(S.x(), S.y(), S.z());
                        linked = true;
                    }
                }
            }
            if (!linked) {
                double hz = p.linkMethod == 2 ? e.safeTop : std::max({top, double(E.z()), double(S.z())}) + e.ad;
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

// ---------------- Z seviye işleme (EdgeCAM düzeni): başlangıç / bitiş, helisel, zikzak, köşe, giriş-çıkış ----------------

double cutLength(const Cut &c) {
    double L = 0;
    for (size_t i = 1; i < c.mv.size(); ++i) L += hyp(xy(c.mv[i - 1].p), xy(c.mv[i].p));
    return L;
}

double signedAreaXY(const Cut &c) {
    double a = 0;
    for (size_t i = 1; i < c.mv.size(); ++i) a += c.mv[i - 1].p.x() * c.mv[i].p.y() - c.mv[i].p.x() * c.mv[i - 1].p.y();
    return a / 2;
}

// Kapalı kesimin noktaları (son = ilk olmadan)
std::vector<QVector3D> ringPts(const Cut &c) {
    std::vector<QVector3D> r;
    for (size_t i = 0; i + 1 < c.mv.size(); ++i) r.push_back(c.mv[i].p);
    return r;
}

Cut fromPts(const std::vector<QVector3D> &pts, const Cut &like) {
    Cut c;
    c.side = like.side;
    for (size_t i = 0; i < pts.size(); ++i) c.mv.push_back({i == 0 ? Move::Rapid : Move::Feed, pts[i]});
    classify(c);
    retype(c);
    return c;
}

// Halka boyunca, i. noktadan başlayıp d mesafe ileri (dir +1) / geri (-1) giden noktalar (başlangıç hariç)
std::vector<QVector3D> walkRing(const std::vector<QVector3D> &r, size_t i, double d, int dir) {
    std::vector<QVector3D> out;
    const size_t n = r.size();
    if (n < 2 || d <= 1e-9) return out;
    size_t cur = i;
    double left = d;
    for (size_t guard = 0; guard < 4 * n + 4; ++guard) {
        const size_t nx = dir > 0 ? (cur + 1) % n : (cur + n - 1) % n;
        const QVector3D a = r[cur], b = r[nx];
        const double L = (b - a).length();
        if (L >= left - 1e-9) {
            out.push_back(a + (b - a) * float(L > 1e-12 ? left / L : 0));
            return out;
        }
        out.push_back(b);
        left -= L;
        cur = nx;
    }
    return out;
}

void zlevelFinish(std::vector<Cut> &cuts, Operation &op, const Env &e) {
    const OpParams &p = op.p;
    auto safeAt = [&](QPointF q, double z) { return !e.mesh || e.clExact(q.x(), q.y()) <= z + 0.002; };
    auto lineSafe = [&](QPointF a, QPointF b, double z) {
        const int n = std::max(2, static_cast<int>(std::ceil(hyp(a, b) / std::max(0.05, e.res * 0.5))));
        for (int k = 0; k <= n; ++k)
            if (!safeAt(a + (b - a) * (double(k) / n), z)) return false;
        return true;
    };
    // Alttan üste: art arda inen seviye dizilerinde seviye grupları ters sırada
    if (p.bottomUp && cuts.size() > 1) {
        std::vector<Cut> out;
        size_t s = 0;
        while (s < cuts.size()) {
            size_t t = s + 1;
            while (t < cuts.size() && cuts[t].z <= cuts[t - 1].z + 1e-6) ++t;
            std::vector<std::vector<Cut>> groups;
            for (size_t k = s; k < t; ++k) {
                if (groups.empty() || std::abs(groups.back().front().z - cuts[k].z) > 1e-6) groups.emplace_back();
                groups.back().push_back(cuts[k]);
            }
            for (size_t g = groups.size(); g-- > 0;)
                for (Cut &c : groups[g]) out.push_back(std::move(c));
            s = t;
        }
        cuts = std::move(out);
    }
    // Boş terskesimleri sil: takım çapından kısa konturlar
    if (p.deleteEmpty) {
        const size_t before = cuts.size();
        cuts.erase(std::remove_if(cuts.begin(), cuts.end(), [&](const Cut &c) { return cutLength(c) < e.D; }), cuts.end());
        if (before != cuts.size()) op.warnings << QStringLiteral("Boş terskesimleri sil: %1 kısa kontur atıldı.").arg(before - cuts.size());
    }
    // 3D eğri: sadeleştirme (sapma toleransın altında, yeni doğru modeli oymuyorsa)
    if (p.curveTol > 1e-6) {
        for (Cut &c : cuts) {
            if (!c.flat || c.mv.size() < 4) continue;
            std::vector<QVector3D> pts;
            for (const Move &m : c.mv) pts.push_back(m.p);
            std::vector<QVector3D> out{pts.front()};
            size_t a = 0;
            while (a + 1 < pts.size()) {
                size_t best = a + 1;
                for (size_t j = a + 2; j < pts.size(); ++j) {
                    const QPointF A = xy(pts[a]), B = xy(pts[j]);
                    const double L = hyp(A, B);
                    bool ok = L > 1e-9;
                    for (size_t k = a + 1; k < j && ok; ++k) {
                        const QPointF q = xy(pts[k]);
                        const double dist = std::abs((B.x() - A.x()) * (A.y() - q.y()) - (A.x() - q.x()) * (B.y() - A.y())) / L;
                        ok = dist <= p.curveTol;
                    }
                    if (ok) ok = lineSafe(A, B, c.z);
                    if (!ok) break;
                    best = j;
                }
                out.push_back(pts[best]);
                a = best;
            }
            const bool wasClosed = c.closed;
            c = fromPts(out, c);
            c.closed = wasClosed && c.closed;
        }
    }
    // Başlangıç / bitiş ayarları (kapalı konturlar): yön, başlangıç noktası, taşma, uzatma, çıkış noktası
    for (Cut &c : cuts) {
        if (!c.flat) continue;
        if (c.closed) {
            const double ar = signedAreaXY(c);
            if ((p.closedDir == 1 && ar > 0) || (p.closedDir == 2 && ar < 0)) reverseCut(c);
            std::vector<QVector3D> r = ringPts(c);
            const size_t n = r.size();
            if (n < 3) continue;
            size_t si = 0;
            auto nearestTo = [&](double x, double y) {
                size_t b = 0;
                double bd = 1e300;
                for (size_t k = 0; k < n; ++k) {
                    const double d = hyp(xy(r[k]), QPointF(x, y));
                    if (d < bd) bd = d, b = k;
                }
                return b;
            };
            switch (p.startMode) {
            case 0:
                if (p.entryMode == 1) si = nearestTo(p.entryX, p.entryY);
                break;
            case 1: {
                double bv = -1e300;
                for (size_t k = 0; k < n; ++k) {
                    const double v = p.minMaxAxis == 0 ? r[k].x() : p.minMaxAxis == 1 ? -r[k].x() : p.minMaxAxis == 2 ? r[k].y() : -r[k].y();
                    if (v > bv + 1e-9) bv = v, si = k;
                }
                break;
            }
            case 2: {
                double bl = -1;
                size_t bi = 0;
                for (size_t k = 0; k < n; ++k) {
                    const double L = (r[(k + 1) % n] - r[k]).length();
                    if (L > bl) bl = L, bi = k;
                }
                if (p.longEdgePos == 1) si = bi;
                else if (p.longEdgePos == 2) si = (bi + 1) % n;
                else {
                    const double t = std::clamp(p.edgeRatio, 0.0, 1.0);
                    const QVector3D q = r[bi] + (r[(bi + 1) % n] - r[bi]) * float(t);
                    if (t > 1e-6 && t < 1 - 1e-6) {
                        r.insert(r.begin() + static_cast<long>(bi + 1), q);
                        si = bi + 1;
                    } else {
                        si = t < 0.5 ? bi : (bi + 1) % n;
                    }
                }
                break;
            }
            case 3: {
                double bt = -1;
                for (size_t k = 0; k < n; ++k) {
                    const QPointF a = xy(r[(k + n - 1) % n]), b = xy(r[k]), d = xy(r[(k + 1) % n]);
                    const QPointF u = b - a, v = d - b;
                    const double lu = std::hypot(u.x(), u.y()), lv = std::hypot(v.x(), v.y());
                    if (lu < 1e-9 || lv < 1e-9) continue;
                    const double t = std::acos(std::clamp((u.x() * v.x() + u.y() * v.y()) / (lu * lv), -1.0, 1.0));
                    if (t > bt) bt = t, si = k;
                }
                break;
            }
            default: si = nearestTo(p.entryX, p.entryY); break;
            }
            const size_t m = r.size();
            std::vector<QVector3D> loop;
            // Başlangıç uzatması: başlangıçtan geriye doğru
            std::vector<QVector3D> back = walkRing(r, si, p.startExt, -1);
            for (size_t k = back.size(); k-- > 0;) loop.push_back(back[k]);
            for (size_t k = 0; k <= m; ++k) loop.push_back(r[(si + k) % m]);
            // Taşma + bitiş uzatması: başlangıçtan sonra devam
            const std::vector<QVector3D> fwd = walkRing(r, si, p.overlap + p.endExt, +1);
            loop.insert(loop.end(), fwd.begin(), fwd.end());
            // Çıkış noktası: seçiliyse kontur o noktaya en yakın yere kadar sürer
            if (p.exitMode == 1) {
                size_t ei = 0;
                double bd = 1e300;
                for (size_t k = 0; k < m; ++k) {
                    const double d = hyp(xy(r[k]), QPointF(p.exitX, p.exitY));
                    if (d < bd) bd = d, ei = k;
                }
                for (size_t k = 1; k <= (ei + m - si) % m; ++k) loop.push_back(r[(si + k) % m]);
            }
            const int side = c.side;
            c = fromPts(loop, c);
            c.side = side;
        } else if (p.startExt > 1e-6 || p.endExt > 1e-6) {
            // Açık kontur: teğet uzatma, modele çarpmadan gidilebildiği kadar
            std::vector<QVector3D> pts;
            for (const Move &mm : c.mv) pts.push_back(mm.p);
            auto extend = [&](const QVector3D &P, QVector3D dir, double d) {
                std::vector<QVector3D> v;
                dir.setZ(0);
                if (dir.length() < 1e-6) return v;
                dir.normalize();
                const double st = std::max(0.05, e.res);
                double s = 0;
                QVector3D last = P;
                while (s < d - 1e-9) {
                    s = std::min(d, s + st);
                    const QVector3D q = P + dir * float(s);
                    if (!safeAt(xy(q), P.z())) break;
                    last = q;
                }
                if ((last - P).length() > 1e-4f) v.push_back(last);
                return v;
            };
            if (p.startExt > 1e-6 && pts.size() >= 2) {
                const auto v = extend(pts.front(), pts.front() - pts[1], p.startExt);
                pts.insert(pts.begin(), v.begin(), v.end());
            }
            if (p.endExt > 1e-6 && pts.size() >= 2) {
                const auto v = extend(pts.back(), pts.back() - pts[pts.size() - 2], p.endExt);
                pts.insert(pts.end(), v.begin(), v.end());
            }
            const int side = c.side;
            c = fromPts(pts, c);
            c.side = side;
        }
    }
    // Açılı kesim: açık konturlar bir üst seviyeden eğimle inilerek (kontur üzerinde, oymadan) kesilir
    if (p.angledOpen) {
        const double tanA = std::tan(std::clamp(p.angledOpenDeg, 0.5, 60.0) * kPi / 180.0);
        const double h = std::max(0.01, p.zStep);
        for (Cut &c : cuts) {
            if (!c.flat || c.closed || c.mv.size() < 2) continue;
            const double L = cutLength(c);
            const double hh = std::min(h, L * tanA);
            double s = 0;
            for (size_t i = 0; i < c.mv.size(); ++i) {
                if (i > 0) s += hyp(xy(c.mv[i - 1].p), xy(c.mv[i].p));
                c.mv[i].p.setZ(float(std::max(c.z, c.z + hh - s * tanA)));
            }
            const int side = c.side;
            classify(c);
            retype(c);
            c.side = side;
        }
    }
    // Helisel: kapalı konturlar seviyeden seviyeye kontur boyunca rampayla, kesintisiz
    if (p.helical) {
        std::vector<Cut> out;
        int chains = 0;
        for (size_t i = 0; i < cuts.size();) {
            Cut c0 = cuts[i];
            if (!(c0.flat && c0.closed)) {
                out.push_back(std::move(c0));
                ++i;
                continue;
            }
            std::vector<QVector3D> path;
            for (const Move &m : c0.mv) path.push_back(m.p);
            size_t j = i + 1;
            double zPrev = c0.z;
            while (j < cuts.size()) {
                const Cut &c = cuts[j];
                const double dzc = zPrev - c.z;
                if (!(c.flat && c.closed) || dzc <= 1e-6 || dzc > 1.6 * std::max(0.01, p.zStep) + 1e-6) break;
                std::vector<QVector3D> r = ringPts(c);
                if (r.size() < 3) break;
                const QPointF endXY = xy(path.back());
                size_t bi = 0;
                double bd = 1e300;
                for (size_t k = 0; k < r.size(); ++k) {
                    const double d = hyp(endXY, xy(r[k]));
                    if (d < bd) bd = d, bi = k;
                }
                if (bd > std::max(e.D, 4 * dzc) || !lineSafe(endXY, xy(r[bi]), zPrev)) break;
                // Kontur boyunca zPrev'den c.z'ye rampa
                std::vector<QVector3D> loop;
                for (size_t k = 0; k <= r.size(); ++k) loop.push_back(r[(bi + k) % r.size()]);
                double L = 0;
                for (size_t k = 1; k < loop.size(); ++k) L += hyp(xy(loop[k - 1]), xy(loop[k]));
                double s = 0;
                for (size_t k = 0; k < loop.size(); ++k) {
                    if (k > 0) s += hyp(xy(loop[k - 1]), xy(loop[k]));
                    QVector3D q = loop[k];
                    q.setZ(float(zPrev - (zPrev - c.z) * (L > 1e-9 ? s / L : 1.0)));
                    path.push_back(q);
                }
                zPrev = c.z;
                ++j;
            }
            if (j > i + 1) {
                // Sondaki düz tur (temizleme pasosu), iptal edilmediyse
                if (!p.noFinalHelixPass) {
                    const Cut &last = cuts[j - 1];
                    std::vector<QVector3D> r = ringPts(last);
                    const QPointF endXY = xy(path.back());
                    size_t bi = 0;
                    double bd = 1e300;
                    for (size_t k = 0; k < r.size(); ++k) {
                        const double d = hyp(endXY, xy(r[k]));
                        if (d < bd) bd = d, bi = k;
                    }
                    for (size_t k = 1; k <= r.size(); ++k) path.push_back(r[(bi + k) % r.size()]);
                }
                Cut h = fromPts(path, c0);
                h.side = c0.side;
                out.push_back(std::move(h));
                ++chains;
            } else {
                out.push_back(std::move(c0));
            }
            i = j;
        }
        cuts = std::move(out);
        if (chains == 0) op.warnings << QStringLiteral("Helisel: seviyeden seviyeye bağlanabilen kapalı kontur bulunamadı.");
    }
    // Zigzag genişliği: art arda açık konturlar, uçlar bu mesafeden yakınsa kalkmadan bağlanır
    if (p.zigzagWidth > 0.011) {
        std::vector<Cut> out;
        for (Cut &c : cuts) {
            if (!out.empty() && !out.back().closed && !c.closed) {
                Cut &pv = out.back();
                const QVector3D E = pv.back(), S = c.front();
                const double hz = std::max(E.z(), S.z());
                if (hyp(xy(E), xy(S)) <= p.zigzagWidth + 1e-6 && lineSafe(xy(E), xy(S), hz)) {
                    if (E.z() < hz - 1e-6) pv.mv.push_back({Move::Feed, QVector3D(E.x(), E.y(), float(hz))});
                    pv.mv.push_back({Move::Feed, QVector3D(S.x(), S.y(), float(hz))});
                    for (size_t k = 0; k < c.mv.size(); ++k) pv.mv.push_back({Move::Feed, c.mv[k].p});
                    const int side = pv.side;
                    classify(pv);
                    retype(pv);
                    pv.side = side;
                    continue;
                }
            }
            out.push_back(std::move(c));
        }
        cuts = std::move(out);
    }
    // Köşede yavaşla
    if (p.cornerSlow) {
        const double lim = std::clamp(p.cornerAngle, 1.0, 179.0) * kPi / 180.0;
        for (Cut &c : cuts) {
            const size_t n = c.mv.size();
            if (n < 3) continue;
            std::vector<double> s(n, 0);
            for (size_t i = 1; i < n; ++i) s[i] = s[i - 1] + hyp(xy(c.mv[i - 1].p), xy(c.mv[i].p));
            std::vector<double> corners;
            for (size_t i = 1; i + 1 < n; ++i) {
                const QPointF u = xy(c.mv[i].p) - xy(c.mv[i - 1].p), v = xy(c.mv[i + 1].p) - xy(c.mv[i].p);
                const double lu = std::hypot(u.x(), u.y()), lv = std::hypot(v.x(), v.y());
                if (lu < 1e-9 || lv < 1e-9) continue;
                const double t = std::acos(std::clamp((u.x() * v.x() + u.y() * v.y()) / (lu * lv), -1.0, 1.0));
                if (kPi - t <= lim) corners.push_back(s[i]);  // iç açı sınırın altında: keskin köşe
            }
            for (size_t i = 1; i < n; ++i)
                for (double cs : corners)
                    if (s[i] >= cs - p.cornerDist - 1e-9 && s[i - 1] <= cs + p.cornerDist + 1e-9) {
                        c.mv[i].feedPct = float(p.cornerFeedPct);
                        break;
                    }
        }
    }
}

// Delik sırası (EdgeCAM Sırala): 0 yok, 1 başa dön, 2 en yakın, 3 X çift, 4 X tek, 5 Y çift, 6 Y tek, 7 ters
std::vector<size_t> holeOrderIdx(const std::vector<QPointF> &h, int mode, int corner, double band, QPointF pos, bool havePos) {
    std::vector<size_t> idx(h.size());
    for (size_t i = 0; i < h.size(); ++i) idx[i] = i;
    if (h.empty() || mode == 0 || mode == 1) return idx;
    if (mode == 7) {
        std::reverse(idx.begin(), idx.end());
        return idx;
    }
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const QPointF &q : h) x0 = std::min(x0, q.x()), y0 = std::min(y0, q.y()), x1 = std::max(x1, q.x()), y1 = std::max(y1, q.y());
    const bool right = corner == 1 || corner == 3, top = corner == 2 || corner == 3;
    const QPointF cornerPt(right ? x1 : x0, top ? y1 : y0);
    if (mode == 2) {
        QPointF cur = havePos ? pos : cornerPt;
        std::vector<char> used(h.size(), 0);
        for (size_t k = 0; k < h.size(); ++k) {
            size_t best = 0;
            double bd = 1e300;
            for (size_t i = 0; i < h.size(); ++i)
                if (!used[i] && hyp(h[i], cur) < bd) bd = hyp(h[i], cur), best = i;
            used[best] = 1;
            cur = h[best];
            idx[k] = best;
        }
        return idx;
    }
    // Satır / sütun bantları
    const bool alongX = mode == 3 || mode == 4, zig = mode == 3 || mode == 5;
    const double bw = std::max(1e-3, band);
    auto rowCoord = [&](const QPointF &q) { return alongX ? (top ? y1 - q.y() : q.y() - y0) : (right ? x1 - q.x() : q.x() - x0); };
    auto colCoord = [&](const QPointF &q) { return alongX ? (right ? x1 - q.x() : q.x() - x0) : (top ? y1 - q.y() : q.y() - y0); };
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t c) { return rowCoord(h[a]) < rowCoord(h[c]); });
    std::vector<std::vector<size_t>> rows;
    double rowStart = -1e300;
    for (size_t i : idx) {
        if (rows.empty() || rowCoord(h[i]) > rowStart + bw) {
            rows.push_back({});
            rowStart = rowCoord(h[i]);
        }
        rows.back().push_back(i);
    }
    std::vector<size_t> out;
    for (size_t r = 0; r < rows.size(); ++r) {
        auto &row = rows[r];
        std::sort(row.begin(), row.end(), [&](size_t a, size_t c) { return colCoord(h[a]) < colCoord(h[c]); });
        if (zig && (r % 2 == 1)) std::reverse(row.begin(), row.end());
        out.insert(out.end(), row.begin(), row.end());
    }
    return out;
}

void applyDrill(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    const OpParams &p = op.p;
    const double stockTop = ctx.stock.max.z() + std::max(0.0, p.stockOffset);
    const double safeTop = stockTop + p.safeZ;
    const double ad = std::max(0.1, p.approachDist);
    const double modelTop = ctx.model.valid ? ctx.model.max.z() : stockTop;
    const double tipLen = (tool.type == ToolType::Drill || tool.type == ToolType::CenterDrill || tool.type == ToolType::Chamfer) && tool.pointAngle > 1
                              ? tool.diameter / 2.0 / std::tan(tool.pointAngle / 2.0 * kPi / 180.0)
                              : 0.0;
    QPointF pos = p.autoStart ? (op.path.cycles.empty() || op.path.cycles.front().holes.empty() ? QPointF() : op.path.cycles.front().holes.front())
                              : QPointF(p.startX, p.startY);
    bool havePos = !p.autoStart;
    const int mode = p.holeOrder >= 0 ? p.holeOrder : (p.order == 0 ? 2 : 0);
    const double band = p.holeZigzag > 1e-9 ? p.holeZigzag : tool.diameter / 2.0;
    for (DrillCycle &c : op.path.cycles) {
        // R düzlemi referansı: unsur (delik ağzı), model üstü, mevcut kütük
        const double ref = p.rRef == 0 ? c.topZ : p.rRef == 1 ? std::max(c.topZ, modelTop) : std::max(c.topZ, stockTop);
        c.rPlane = std::max(ad, ref + ad - c.topZ);
        c.retractToR = p.endRetract == 1 || p.useCurrentPlane;
        c.sub = p.holeSub;
        c.returnStart = p.holeOrder == 1;
        // Derinlik: şapka (havşa çapına kadar uçla), diş (diş boyu), tam çap (uç boyu kadar derin)
        if (p.depthMode == 1 && p.csDia > 1e-9) {
            if (tipLen > 1e-9) c.depthZ = c.topZ - (p.csDia / 2.0) / (tool.diameter / 2.0) * tipLen;
            else op.warnings << QStringLiteral("Şapka derinliği için uçlu (matkap / pah) takım gerekli; tam derinlik kullanıldı.");
        } else if (p.depthMode == 2 && p.threadLen > 1e-9) {
            c.depthZ = c.topZ - p.threadLen;
        }
        if (p.depthType == 1 && p.depthMode != 1) c.depthZ -= tipLen;
        // Sıra
        std::vector<size_t> idx = holeOrderIdx(c.holes, mode, p.holeStartPos, band, pos, havePos);
        if (p.altSolution && mode >= 2 && mode <= 6) {
            auto len = [&](const std::vector<size_t> &v) {
                double L = havePos ? hyp(pos, c.holes[v.front()]) : 0;
                for (size_t k = 1; k < v.size(); ++k) L += hyp(c.holes[v[k - 1]], c.holes[v[k]]);
                return L;
            };
            for (int alt = 0; alt < 4; ++alt) {
                const std::vector<size_t> v = holeOrderIdx(c.holes, mode, alt, band, pos, false);
                if (len(v) < len(idx) - 1e-6) idx = v;
            }
        }
        std::vector<QPointF> nh;
        std::vector<double> nd;
        for (size_t i : idx) {
            nh.push_back(c.holes[i]);
            nd.push_back(i < c.dias.size() ? c.dias[i] : tool.diameter);
        }
        c.holes = std::move(nh);
        c.dias = std::move(nd);
        if (!c.holes.empty()) {
            pos = c.holes.back();
            havePos = true;
        }
    }
    const bool helix = p.holeStrategy == 4, gun = p.holeStrategy == 5;
    const bool zoned = p.entryDepth > 1e-9 || p.breakDepth > 1e-9 || p.voidTo > p.voidFrom + 1e-9;
    bool explicitMoves = helix || gun || p.noCycle || zoned;
    for (const DrillCycle &c : op.path.cycles)
        if ((c.kind == DrillCycle::Peck || c.kind == DrillCycle::ChipBreak) && (p.peckClear > 1e-9 || p.peckReduce > 1e-9)) explicitMoves = true;
    bool tapKept = false;
    if (explicitMoves && !helix && !gun)
        for (const DrillCycle &c : op.path.cycles) tapKept |= c.kind == DrillCycle::Tap;
    if (tapKept) {
        op.warnings << QStringLiteral("Kılavuz çevrimsiz yazılamaz (senkron gerekir): G84 çevrimi kullanıldı.");
        explicitMoves = false;
    }

    op.path.codes.clear();
    Toolpath tp;
    Out b(tp);
    auto code = [&](const QString &s) { op.path.codes.push_back({tp.moves.size(), s}); };
    // pct: Genel > İlerleme'nin yüzdesi. Post dik inişleri dalma ilerlemesiyle yazar; delmede iniş de kesme ilerlemesidir
    auto feedTo = [&](double x, double y, double z, double pct) {
        const size_t n = tp.moves.size();
        const QVector3D from = b.cur;
        b.feed(x, y, z);
        if (tp.moves.size() > n) {
            if (vertDown(from, tp.moves.back().p)) pct *= p.feed / std::max(1.0, p.plungeFeed);
            tp.moves.back().feedPct = float(pct);
        }
    };
    auto pctOf = [&](double f) { return std::clamp(f / std::max(1.0, p.feed) * 100.0, 1.0, 10000.0); };
    auto spindle = [&](int dir, double rpm) {
        if (dir == 0) return QStringLiteral("M5");
        return QStringLiteral("S%1 %2").arg(static_cast<int>(std::lround(rpm))).arg(dir == 2 ? QStringLiteral("M4") : QStringLiteral("M3"));
    };
    for (const DrillCycle &c : op.path.cycles) {
        const double rz = c.topZ + c.rPlane;
        const double initial = std::max(safeTop, rz);
        for (size_t hi = 0; hi < c.holes.size(); ++hi) {
            const QPointF h = c.holes[hi];
            if (!b.has) b.rapid(h.x(), h.y(), initial);
            else b.rapid(h.x(), h.y(), b.cur.z());
            b.rapid(h.x(), h.y(), rz);
            const double top = c.topZ, bot = c.depthZ;
            // Bölgesel ilerleme: [za, zb] aralığında (za > zb) inişi bölgelere bölerek yazar
            auto drillDown = [&](double za, double zb) {
                if (!zoned) {
                    feedTo(h.x(), h.y(), zb, 100);
                    return;
                }
                std::vector<double> cuts{za, zb};
                auto addCut = [&](double z) {
                    if (z < za - 1e-6 && z > zb + 1e-6) cuts.push_back(z);
                };
                addCut(top);
                if (p.entryDepth > 1e-9) addCut(top - p.entryDepth);
                if (p.breakDepth > 1e-9) addCut(bot + p.breakDepth);
                if (p.voidTo > p.voidFrom + 1e-9) {
                    addCut(top - p.voidFrom);
                    addCut(top - p.voidTo);
                }
                std::sort(cuts.begin(), cuts.end(), std::greater<double>());
                for (size_t k = 1; k < cuts.size(); ++k) {
                    const double mid = (cuts[k - 1] + cuts[k]) / 2, d = top - mid;
                    double pct = 100;
                    if (p.voidTo > p.voidFrom + 1e-9 && d > p.voidFrom && d < p.voidTo) pct = p.voidFeedPct;
                    if (p.breakDepth > 1e-9 && mid < bot + p.breakDepth) pct = p.breakFeedPct;
                    if (p.entryDepth > 1e-9 && d > 0 && d < p.entryDepth) pct = p.entryFeedPct;
                    if (d < 0) pct = 100;  // ağzın üstü: yaklaşma
                    feedTo(h.x(), h.y(), cuts[k], std::clamp(pct, 1.0, 1000.0));
                }
            };
            if (!explicitMoves) {
                b.plunge(h.x(), h.y(), bot);
            } else if (helix) {
                // Helisel frezeleme: merkezden duvara (yaklaşma açısıyla), hatveyle helis, dipte tam tur, isteğe bağlı taban ve pah
                const double R = tool.diameter / 2.0, Dh = hi < c.dias.size() ? c.dias[hi] : tool.diameter;
                const double r = (Dh - tool.diameter) / 2.0 - p.helixXYOffset;
                const double sgn = p.helixCW ? -1.0 : 1.0;
                const double pitch = p.helixPitch > 1e-9 ? p.helixPitch : std::max(0.05, tool.diameter * 0.1);
                const double res = std::max(0.02, std::min(0.25, std::max(0.05, r) * 0.1));
                auto helixDown = [&](double z0, double z1, double pch, const std::function<double(double)> &radiusAt, double a0) {
                    // z0 -> z1 arası, açı a0'dan; radiusAt(derinlik) ile yarıçap
                    double a = a0, z = z0;
                    const double rr0 = std::max(0.01, radiusAt(z0));
                    const double da = std::clamp(res / rr0, 0.02, 0.2);
                    while (z > z1 + 1e-9) {
                        a += sgn * da;
                        z = std::max(z1, z - pch * da / (2 * kPi));
                        const double rr = radiusAt(z);
                        feedTo(h.x() + rr * std::cos(a), h.y() + rr * std::sin(a), z, 100);
                    }
                    return a;
                };
                if (r < 0.02) {
                    op.warnings << QStringLiteral("Helisel: Ø%1 delik takım çapından (Ø%2) büyük değil, dik dalındı.").arg(Dh, 0, 'f', 2).arg(tool.diameter, 0, 'f', 2);
                    b.plunge(h.x(), h.y(), bot);
                } else {
                    b.plunge(h.x(), h.y(), top + std::min(ad, 0.5));
                    // Yaklaşma: iç noktadan duvara (yaklaşma genişliği), açıyla inerek
                    const double aw = std::clamp(p.helixApproachWidth, 0.0, r);
                    const double rin = r - aw;
                    if (rin > 1e-6) feedTo(h.x() + rin, h.y(), b.cur.z(), 100);
                    double zw = top;
                    if (p.helixApproachAngle > 1e-6) zw = std::max(bot, top - (aw > 1e-6 ? aw : r) * std::tan(std::clamp(p.helixApproachAngle, 0.0, 60.0) * kPi / 180.0));
                    if (aw > 1e-6) {
                        // Yay giriş: rin'den r'ye çeyrek yay
                        const int n = 12;
                        for (int k = 1; k <= n; ++k) {
                            const double t = double(k) / n;
                            const double rr = rin + (r - rin) * std::sin(t * kPi / 2);
                            const double aa = sgn * (kPi / 2) * t;
                            feedTo(h.x() + rr * std::cos(aa), h.y() + rr * std::sin(aa), top + (zw - top) * t, 100);
                        }
                    } else {
                        feedTo(h.x() + r, h.y(), zw, 100);
                    }
                    double a = aw > 1e-6 ? sgn * kPi / 2 : 0.0;
                    a = helixDown(zw, bot, pitch, [r](double) { return r; }, a);
                    // Dipte tam tur
                    const double a1 = a + sgn * 2 * kPi;
                    for (double t = a; sgn > 0 ? t < a1 : t > a1; t += sgn * std::clamp(res / r, 0.02, 0.2))
                        feedTo(h.x() + r * std::cos(t), h.y() + r * std::sin(t), bot, 100);
                    feedTo(h.x() + r * std::cos(a1), h.y() + r * std::sin(a1), bot, 100);
                    // Tabanı işle: içe doğru halkalar
                    if (p.helixFloor && r > R * 0.8) {
                        for (double rr = r - R * 0.8; rr > 1e-6; rr -= R * 0.8) {
                            feedTo(h.x() + rr * std::cos(a1), h.y() + rr * std::sin(a1), bot, 100);
                            for (int k = 1; k <= 72; ++k) {
                                const double t = a1 + sgn * 2 * kPi * k / 72.0;
                                feedTo(h.x() + rr * std::cos(t), h.y() + rr * std::sin(t), bot, 100);
                            }
                        }
                    }
                    // Geri çekilme: boşta (merkeze gel, çık) / duvarda hızlı
                    if (p.helixRetract == 0) feedTo(h.x(), h.y(), std::min(bot + 0.2, top), 100);
                    b.rapid(b.cur.x(), b.cur.y(), rz);
                    // Pah: pah çapından delik çapına konik helis
                    if (p.helixChamferDia > Dh + 1e-6) {
                        const double half = std::clamp(p.helixChamferAngle, 10.0, 170.0) / 2.0 * kPi / 180.0;
                        const double hc = (p.helixChamferDia - Dh) / 2.0 / std::tan(half);
                        const double cpch = p.helixChamferPitch > 1e-9 ? p.helixChamferPitch : pitch;
                        auto rc = [&](double z) { return std::max(r, p.helixChamferDia / 2.0 - (top - z) * std::tan(half) - R); };
                        const double z1 = std::max(bot, top - hc);
                        const double r0 = rc(top);
                        b.rapid(h.x() + r0 * 0, h.y(), rz);
                        b.rapid(h.x(), h.y(), top + std::min(ad, 0.5));
                        feedTo(h.x() + r0, h.y(), top, 100);
                        double aa = helixDown(top, z1, cpch, rc, 0.0);
                        const double rr = rc(z1);
                        for (int k = 1; k <= 72; ++k) {
                            const double t = aa + sgn * 2 * kPi * k / 72.0;
                            feedTo(h.x() + rr * std::cos(t), h.y() + rr * std::sin(t), z1, 100);
                        }
                        if (p.helixRetract == 0) feedTo(h.x(), h.y(), z1, 100);
                        b.rapid(b.cur.x(), b.cur.y(), rz);
                    }
                }
            } else if (gun) {
                // Derin delik: yaklaşma (delik ağzına) -> ilk derinlik -> delme -> başlangıca dön
                code(spindle(p.gunAppDir, p.gunAppRpm));
                code(p.gunAppCool ? QStringLiteral("M8") : QStringLiteral("M9"));
                code(p.gunAppInCool ? QStringLiteral("M88 (ICTEN SOGUTMA ACIK)") : QStringLiteral("M89 (ICTEN SOGUTMA KAPALI)"));
                feedTo(h.x(), h.y(), top, pctOf(p.gunAppFeed));
                const double first = p.gunFirstToolDia ? tool.diameter : p.gunFirstDepth;
                if (first > 1e-9) {
                    code(spindle(1, p.gunFirstRpm));
                    code(p.gunFirstCool ? QStringLiteral("M8") : QStringLiteral("M9"));
                    code(p.gunFirstInCool ? QStringLiteral("M88 (ICTEN SOGUTMA ACIK)") : QStringLiteral("M89 (ICTEN SOGUTMA KAPALI)"));
                    feedTo(h.x(), h.y(), std::max(bot, top - first), pctOf(p.gunFirstFeed));
                }
                code(spindle(1, p.rpm));
                code(p.coolant ? QStringLiteral("M8") : QStringLiteral("M9"));
                feedTo(h.x(), h.y(), bot, 100);
                code(spindle(p.gunRetDir, p.gunRetRpm));
                code(p.gunRetCool ? QStringLiteral("M8") : QStringLiteral("M9"));
                code(p.gunRetInCool ? QStringLiteral("M88 (ICTEN SOGUTMA ACIK)") : QStringLiteral("M89 (ICTEN SOGUTMA KAPALI)"));
                feedTo(h.x(), h.y(), rz, pctOf(p.gunRetFeed));
                code(spindle(1, p.rpm));
                code(p.coolant ? QStringLiteral("M8") : QStringLiteral("M9"));
                code(QStringLiteral("M89 (ICTEN SOGUTMA KAPALI)"));
            } else {
                // Çevrimsiz / gagalama ayarlı: açık G0 / G1
                switch (c.kind) {
                case DrillCycle::Peck:
                case DrillCycle::ChipBreak: {
                    const double q0 = c.peck > 1e-9 ? c.peck : top - bot;
                    const double clr = p.peckClear > 1e-9 ? p.peckClear : (c.kind == DrillCycle::Peck ? 1.0 : 0.3);
                    double z = top;
                    b.plunge(h.x(), h.y(), top + std::min(ad, 0.5));
                    int k = 0;
                    while (z > bot + 1e-9) {
                        const double q = std::max(q0 * 0.25, q0 - k * std::max(0.0, p.peckReduce));
                        const double zn = std::max(bot, z - q);
                        if (k > 0) b.rapid(h.x(), h.y(), z + clr);
                        drillDown(k > 0 ? z + clr : top + std::min(ad, 0.5), zn);
                        z = zn;
                        ++k;
                        if (z > bot + 1e-9) b.rapid(h.x(), h.y(), c.kind == DrillCycle::Peck ? rz : z + clr);
                    }
                    if (c.dwell > 0) code(QStringLiteral("G4 P%1").arg(static_cast<int>(c.dwell * 1000)));
                    break;
                }
                case DrillCycle::Ream:
                    drillDown(rz, bot);
                    if (c.dwell > 0) code(QStringLiteral("G4 P%1").arg(static_cast<int>(c.dwell * 1000)));
                    feedTo(h.x(), h.y(), rz, 100);
                    break;
                case DrillCycle::Bore:
                    feedTo(h.x(), h.y(), bot, 100);
                    if (c.dwell > 0) code(QStringLiteral("G4 P%1").arg(static_cast<int>(c.dwell * 1000)));
                    code(QStringLiteral("M5"));
                    b.rapid(h.x(), h.y(), rz);
                    code(spindle(1, p.rpm));
                    break;
                default:
                    drillDown(rz, bot);
                    if (c.dwell > 0) code(QStringLiteral("G4 P%1").arg(static_cast<int>(c.dwell * 1000)));
                    break;
                }
            }
            b.rapid(h.x(), h.y(), c.retractToR ? rz : initial);
        }
        if (c.returnStart && !c.holes.empty()) b.rapid(c.holes.front().x(), c.holes.front().y(), b.cur.z());
    }
    if (p.endRetract == 0 && b.has) b.rapid(b.cur.x(), b.cur.y(), safeTop);
    op.path.moves = std::move(tp.moves);
    if (explicitMoves) op.path.cycles.clear();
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
        applyDrill(op, ctx, tool);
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
        double dz = (p.useXYZAllowance ? p.zAllowance : p.allowance) - allowanceUsed;
        if (op.type == OpType::ZConstFinish) {
            if (p.offset3D) dz = 0;                       // 3D dikey ofset: pay yüzey normalinde tek değer
            else if (!p.offsetToSolid) dz = -allowanceUsed;  // Ofset katıya uygulanmaz: Z payı yok
        }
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
                op.warnings << QStringLiteral("Kaba işleme takımı T%1 programda yok; artık bölge süzmesi yapılmadı.").arg(p.refToolNumber);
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
        if ((p.finalStepPct > 1e-6 || (op.type == OpType::ZConstFinish && p.multiPassCount > 1)) && e.mesh) {
            int skipped = 0;
            std::vector<double> widths;
            if (op.type == OpType::ZConstFinish && p.multiPassCount > 1)
                for (int k = std::min(p.multiPassCount, 20) - 1; k >= 1; --k) widths.push_back(k * std::max(0.001, p.multiPassStep));
            if (p.finalStepPct > 1e-6) widths.insert(widths.begin(), e.D * p.finalStepPct / 100.0);
            std::sort(widths.begin(), widths.end(), std::greater<double>());
            cuts = finalStepPasses(cuts, e, skipped, widths);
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
    if (op.type == OpType::ZConstFinish && surf) zlevelFinish(cuts, op, e);
    if (op.type == OpType::ZConstFinish && surf && p.ecLinks) {
        // Giriş / çıkış ve bağlantılar (Yaklaşma / Bağlantılar sekmeleri)
        std::vector<leadlink::Cut> lc;
        for (const Cut &c : cuts) {
            leadlink::Cut l;
            for (const Move &m : c.mv) {
                l.pts.push_back(m.p);
                l.pct.push_back(m.feedPct);
            }
            l.away = c.side < 0 ? -1 : 1;
            double zmax = -1e30;
            for (const QVector3D &q : l.pts) zmax = std::max<double>(zmax, q.z());
            l.topZ = zmax;
            l.group = c.flat ? static_cast<int>(std::lround(c.z * 1000)) : -1;
            lc.push_back(std::move(l));
        }
        leadlink::Env le;
        le.safeTop = e.safeTop;
        le.clearance = e.ad;
        le.res = std::max(0.02, e.res);
        le.passApproach = p.passApproach;
        le.stockTop = e.stockTop;
        if (e.mesh) {
            le.linkTop = [&e](QPointF a, QPointF b) { return e.surfMax(a, b); };
            if (p.protectSolid) le.safe = [&e](const QVector3D &q) { return e.clExact(q.x(), q.y()) <= q.z() + 0.002; };
            if (p.contactMode)
                le.surfaceLink = [&e, &p](const QVector3D &E, const QVector3D &S) {
                    std::vector<QVector3D> v;
                    const double L = hyp(xy(E), xy(S));
                    if (L > 2 * e.D || L < 1e-6) return v;
                    const QPointF mid = (xy(E) + xy(S)) * 0.5;
                    if (e.slopeAt(mid.x(), mid.y()) >= p.contactAngle) return v;
                    const int n = std::max(2, static_cast<int>(std::ceil(L / std::max(0.05, e.res))));
                    for (int k = 1; k < n; ++k) {
                        const QPointF q = xy(E) + (xy(S) - xy(E)) * (double(k) / n);
                        v.push_back(v3(q, std::max(e.clExact(q.x(), q.y()), std::min<double>(E.z(), S.z()))));
                    }
                    return v;
                };
        }
        Toolpath out;
        if (!p.autoStart) out.moves.push_back({Move::Rapid, QVector3D(float(p.startX), float(p.startY), float(e.safeTop))});
        leadlink::build(lc, p, le, out);
        // Ham parça üstü + güvenlik mesafesinin altındaki hızlı hareketler ilerlemeyle (önceki işlemden kalan malzeme bilinmez)
        for (size_t i = 1; i < out.moves.size(); ++i) {
            Move &m = out.moves[i];
            if (m.type != Move::Rapid || m.p.z() >= e.stockTop + e.ad - 1e-4) continue;
            const QVector3D a = out.moves[i - 1].p;
            m.type = vertDown(a, m.p) ? Move::Plunge : Move::Feed;
        }
        if (e.mesh && !p.protectSolid) op.warnings << QStringLiteral("Katıyı koru kapalı: giriş / çıkış ve bağlantılar modele göre denetlenmedi.");
        // Geri çekilme: kesim sonunda bağlantıdan önce ilerlemeyle kalk
        if (p.retractDist > 1e-6) {
            std::vector<Move> mv;
            for (size_t i = 0; i < out.moves.size(); ++i) {
                const Move &m = out.moves[i];
                if (m.type == Move::Rapid && i > 0 && out.moves[i - 1].type != Move::Rapid && m.p.z() > out.moves[i - 1].p.z() + 1e-4) {
                    const QVector3D a = out.moves[i - 1].p;
                    Move r;
                    r.type = Move::Feed;
                    r.p = QVector3D(a.x(), a.y(), std::min(m.p.z(), float(a.z() + p.retractDist)));
                    mv.push_back(r);
                }
                mv.push_back(m);
            }
            out.moves = std::move(mv);
        }
        // Seviye başlangıçları (altprogram): düz kesim seviyesi değişince, önceki seviyenin son kesim hareketinden sonra
        double curZ = 1e30;
        size_t lastCut = 0;
        for (size_t i = 1; i < out.moves.size(); ++i) {
            const Move &m = out.moves[i], &pm = out.moves[i - 1];
            if (m.type != Move::Feed || std::abs(m.p.z() - pm.p.z()) > 1e-5f || std::abs(m.feedPct - 100.f) > 1e-3f) continue;
            if (std::abs(m.p.z() - curZ) > 1e-4) {
                out.levelStarts.push_back(out.levelStarts.empty() ? 0 : lastCut + 1);
                curZ = m.p.z();
            }
            lastCut = i;
        }
        op.path.moves = std::move(out.moves);
        op.path.levelStarts = std::move(out.levelStarts);
        if (p.findUndercut && e.ctx.mesh) roughx::undercutNote(op, e.ctx);
        return;
    }
    relink(cuts, op.path, e);
    if (op.type == OpType::ZConstFinish && surf && p.findUndercut && e.ctx.mesh) roughx::undercutNote(op, e.ctx);
}

}  // namespace pathopt
