#include "WireSim.h"

#include "clipper2/clipper.h"
#include <manifold/manifold.h>

#include <algorithm>
#include <cmath>
#include <map>

using manifold::Manifold;

namespace wire {
namespace {
constexpr double kPi = 3.14159265358979323846;
using Ring = std::vector<QPointF>;

double areaOf(const Ring &v) {
    double a = 0;
    for (size_t i = 0; i < v.size(); ++i) a += v[i].x() * v[(i + 1) % v.size()].y() - v[(i + 1) % v.size()].x() * v[i].y();
    return a / 2;
}
bool contains(const Ring &v, QPointF p) {
    bool in = false;
    for (size_t i = 0, j = v.size() - 1; i < v.size(); j = i++)
        if ((v[i].y() > p.y()) != (v[j].y() > p.y()) && p.x() < (v[j].x() - v[i].x()) * (p.y() - v[i].y()) / (v[j].y() - v[i].y()) + v[i].x()) in = !in;
    return in;
}
Ring clean(const Ring &in) {
    Ring v;
    for (const QPointF &p : in)
        if (v.empty() || std::hypot(p.x() - v.back().x(), p.y() - v.back().y()) > 1e-5) v.push_back(p);
    while (v.size() > 1 && std::hypot(v.front().x() - v.back().x(), v.front().y() - v.back().y()) < 1e-5) v.pop_back();
    return v;
}
// Kontur (saatin tersine) d kadar büyütülür / küçültülür; en büyük parça alınır
Ring grown(const Ring &v, double d) {
    if (std::fabs(d) < 1e-6) return v;
    Clipper2Lib::PathD p;
    for (const QPointF &q : v) p.emplace_back(q.x(), q.y());
    Ring best;
    for (const auto &r : Clipper2Lib::InflatePaths({p}, d, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Polygon, 2, 4, 0.01)) {
        Ring w;
        for (const auto &q : r) w.emplace_back(q.x, q.y);
        w = clean(w);
        if (w.size() >= 3 && areaOf(w) > areaOf(best)) best = std::move(w);
    }
    return best;
}
// Her köşe açıortay boyunca kayar: nokta sayısı değişmez (konik duvarın üstü)
Ring shifted(const Ring &v, double d) {
    Ring out(v.size());
    const size_t n = v.size();
    for (size_t i = 0; i < n; ++i) {
        const auto normal = [&](QPointF a, QPointF b) {
            const QPointF t = b - a;
            const double l = std::hypot(t.x(), t.y());
            return l > 0 ? QPointF(t.y() / l, -t.x() / l) : QPointF();
        };
        const QPointF n0 = normal(v[(i + n - 1) % n], v[i]), n1 = normal(v[i], v[(i + 1) % n]);
        const double c = std::max(0.25, (1 + n0.x() * n1.x() + n0.y() * n1.y()) / 2);
        out[i] = v[i] + (n0 + n1) * (0.5 * d / c);
    }
    return out;
}
// Alt ve üst profilden katı. up boş: dik
Manifold solid(const Ring &low, const Ring &up, double z0, double z1) {
    manifold::SimplePolygon s;
    for (const QPointF &p : low) s.push_back({p.x(), p.y()});
    Manifold m = Manifold::Extrude({s}, z1 - z0);
    if (up.size() == low.size()) {
        std::map<std::pair<long long, long long>, QPointF> to;
        const auto key = [](double x, double y) { return std::pair{std::llround(x * 1e5), std::llround(y * 1e5)}; };
        for (size_t i = 0; i < low.size(); ++i) to[key(low[i].x(), low[i].y())] = up[i];
        const double h = z1 - z0;
        m = m.Warp([&](manifold::vec3 &v) {
            if (v.z < h / 2) return;
            const auto it = to.find(key(v.x, v.y));
            if (it == to.end()) return;
            v.x = it->second.x();
            v.y = it->second.y();
        });
    }
    return m.Translate({0, 0, z0});
}
Mesh meshOf(const Manifold &m) {
    const manifold::MeshGL64 g = m.GetMeshGL64();
    Mesh out;
    out.triangles.reserve(g.NumTri());
    for (size_t i = 0; i < g.NumTri(); ++i) {
        Triangle t;
        for (int k = 0; k < 3; ++k) {
            const size_t v = size_t(g.triVerts[3 * i + size_t(k)]) * g.numProp;
            t.v[k] = QVector3D(float(g.vertProperties[v]), float(g.vertProperties[v + 1]), float(g.vertProperties[v + 2]));
        }
        const QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        if (n.lengthSquared() < 1e-16f) continue;
        t.normal = n.normalized();
        out.triangles.push_back(t);
    }
    return out;
}
double dist(QVector3D a, QVector3D b) { return double((a - b).length()); }
// tessellateSegs çıktısında her parçanın son noktasının sırası
std::vector<int> knotsOf(QPointF from, const std::vector<Seg> &segs, double tol) {
    std::vector<int> out;
    int at = 0;
    for (const Seg &g : segs) {
        at += int(tessellateSegs(from, {g}, tol).size()) - 1;
        out.push_back(at);
        from = g.end;
    }
    return out;
}
}  // namespace

PartShapes partShapes(const Drawing2D &d, double height) {
    PartShapes out;
    out.items.resize(d.items.size());
    std::vector<std::pair<Ring, Manifold>> all;
    for (size_t i = 0; i < d.items.size(); ++i) {
        const Polyline2D &p = d.items[i];
        if (!(p.closed || p.isCircle) || p.pts.size() < 3) continue;
        Ring v = clean(p.pts);
        if (v.size() < 3) continue;
        if (areaOf(v) < 0) std::reverse(v.begin(), v.end());
        Manifold m = solid(v, {}, 0, height);
        if (!p.upper.empty()) {  // üst profil ayrı: iki kesitin dış zarfı yeterince iyi bir görüntüdür
            Ring u = clean(p.upper);
            std::vector<manifold::vec3> pts;
            for (const QPointF &q : v) pts.push_back({q.x(), q.y(), 0});
            for (const QPointF &q : u) pts.push_back({q.x(), q.y(), height});
            if (const Manifold h = Manifold::Hull(pts); h.Volume() > 0) m = h;
        }
        out.items[i] = meshOf(m);
        all.emplace_back(std::move(v), std::move(m));
    }
    std::stable_sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return areaOf(a.first) > areaOf(b.first); });
    Manifold plate;
    for (size_t i = 0; i < all.size(); ++i) {
        int depth = 0;
        for (size_t j = 0; j < i; ++j) depth += contains(all[j].first, all[i].first.front());
        if (depth % 2) plate -= all[i].second.Scale({1, 1, (height + 0.02) / height}).Translate({0, 0, -0.01});
        else plate += all[i].second;
    }
    out.plate = meshOf(plate);
    return out;
}

struct Sim::Impl {
    Manifold stock;
    std::vector<Manifold> holes;  // her düşen parçanın plakada bıraktığı boşluk
    Manifold after(int n) const {
        if (n <= 0) return stock;
        return stock - Manifold::BatchBoolean(std::vector<Manifold>(holes.begin(), holes.begin() + std::min<std::ptrdiff_t>(n, std::ptrdiff_t(holes.size()))), manifold::OpType::Add);
    }
};

Sim::Sim(const Drawing2D &draw, const std::vector<wire::Cut> &cuts, const Settings &s, double height) : d(new Impl), m_h(height), m_prog(schedule(cuts, s)) {
    const double zp = refPlane(s, height);  // çizim ölçüsünün tutulduğu düzlem

    // ---- Plaka: kesilmeyen dış kontur varsa o, yoksa çizimi saran dikdörtgen ----
    Ring outline;
    std::vector<bool> isCut(draw.items.size(), false);
    for (const wire::Cut &c : cuts)
        if (c.item >= 0 && c.item < int(isCut.size())) isCut[size_t(c.item)] = true;
    for (size_t i = 0; i < draw.items.size() && !cuts.empty(); ++i) {
        const Polyline2D &p = draw.items[i];
        if (isCut[i] || !(p.closed || p.isCircle) || p.pts.size() < 3) continue;
        Ring v = clean(p.pts);
        if (areaOf(v) < 0) std::reverse(v.begin(), v.end());
        if (v.size() < 3 || areaOf(v) < areaOf(outline)) continue;
        if (std::all_of(cuts.begin(), cuts.end(), [&](const wire::Cut &c) { return contains(v, c.entry) && contains(v, c.start); })) outline = std::move(v);
    }
    if (outline.empty()) {
        QPointF a(1e18, 1e18), b(-1e18, -1e18);
        const auto take = [&](QPointF p) {
            a = QPointF(std::min(a.x(), p.x()), std::min(a.y(), p.y()));
            b = QPointF(std::max(b.x(), p.x()), std::max(b.y(), p.y()));
        };
        for (const wire::Cut &c : cuts) {
            take(c.start);
            take(c.finish);
            for (const QPointF &p : tessellate(c, 0.05)) take(p);
            for (const QPointF &p : c.upper) take(p);
        }
        if (cuts.empty()) a = QPointF(0, 0), b = QPointF(10, 10);
        const double m = std::max(6.0, 0.08 * std::max(b.x() - a.x(), b.y() - a.y()));
        a -= QPointF(m, m);
        b += QPointF(m, m);
        outline = {a, {b.x(), a.y()}, b, {a.x(), b.y()}};
    }
    d->stock = solid(outline, {}, 0, height);
    std::vector<Manifold> drills;
    for (const wire::Cut &c : cuts) {
        if (c.open || !contains(outline, c.start)) continue;
        double r = std::max(0.1, s.holeDia / 2);
        for (const QPointF &p : tessellate(c, 0.05)) r = std::min(r, 0.7 * std::hypot(p.x() - c.start.x(), p.y() - c.start.y()));
        if (r > 0.1) drills.push_back(Manifold::Cylinder(height + 2, r, r, 24).Translate({c.start.x(), c.start.y(), -1}));
    }
    const Manifold drill = Manifold::BatchBoolean(drills, manifold::OpType::Add);
    d->stock -= drill;

    // ---- Zaman çizelgesi ve düşen parçalar ----
    const double rough = s.areaRate > 0 ? s.areaRate / height : 2.0;  // mm/dk
    double now = 0;
    QPointF at = cuts.empty() ? QPointF() : cuts.front().start;
    const auto P = [&](QPointF p, bool up) { return QVector3D(float(p.x()), float(p.y()), up ? float(height) : 0.f); };
    const auto add = [&](SimStep st, double sec) {
        st.t0 = now;
        st.t1 = now += std::max(0.05, sec);
        m_steps.push_back(std::move(st));
    };
    QVector3D backLow, backUp;  // FX30: pasolar arasında tel deliğe dönmez, konturdan exitBack kadar çıkar
    bool back = false;
    for (int ri = 0; ri < int(m_prog.runs.size()); ++ri) {
        const Run &r = m_prog.runs[size_t(ri)];
        const wire::Cut &c = cuts[size_t(r.cut)];
        const Settings &own = c.of(s);
        const double kerf = std::max(0.05, 2 * std::fabs(own.offCut + s.offAdjust));
        const double tanA = std::tan(c.taper * kPi / 180);
        const auto grow = [&](double z) { return -(z - zp) * tanA; };  // pozitif açı: alt geniş
        const double feed = r.pass > 1 ? skimFeed(own, r.pass) : rough;
        const double comp = c.comp ? std::fabs((r.pass > 1 ? own.skims[size_t(r.pass) - 2].off : own.offCut) + s.offAdjust) : 0;
        if (r.thread) {
            SimStep mv;
            mv.kind = SimStep::Move;
            mv.run = ri;
            mv.low = {P(at, false), P(r.from, false)};
            mv.up = {P(at, true), P(r.from, true)};
            add(std::move(mv), 5);
            SimStep th;
            th.kind = SimStep::Thread;
            th.run = ri;
            th.low = {P(r.from, false)};
            th.up = {P(r.from, true)};
            add(std::move(th), 20);
        }
        // Telin merkezi: kontur telafi kadar atık tarafına, konikte alt ve üst ayrı kayar
        SimStep cut;
        cut.kind = SimStep::Cut;
        cut.run = ri;
        if (!c.rough.empty() && r.pass == 1) {
            SimStep b;
            b.kind = SimStep::Cut;
            b.run = ri;
            for (const QPointF &p : tessellateSegs(c.start, c.rough, 0.02)) b.low.push_back(P(p, false)), b.up.push_back(P(p, true));
            b.knots = knotsOf(c.start, c.rough, 0.02);
            double L = 0;
            for (size_t i = 1; i < b.low.size(); ++i) L += dist(b.low[i - 1], b.low[i]);
            add(std::move(b), L / rough * 60);
        }
        if (c.xyuv()) {
            for (size_t i = 0; i < c.lower.size(); ++i) cut.low.push_back(P(c.lower[i], false)), cut.up.push_back(P(c.upper[i], true));
            if (s.machine == Machine::Sodick && s.dualFormat == 0) {  // iki profil: her satır bir parça çifti
                size_t k = 0;
                for (const DualSeg &q : c.dual) {
                    while (k + 1 < c.lower.size() && (++k, std::hypot(c.lower[k].x() - q.low.end.x(), c.lower[k].y() - q.low.end.y()) + std::hypot(c.upper[k].x() - q.up.end.x(), c.upper[k].y() - q.up.end.y()) > 1e-6)) {}
                    cut.knots.push_back(int(k));
                }
            } else {
                for (size_t i = 1; i < c.lower.size(); ++i) cut.knots.push_back(int(i));
            }
        } else {
            cut.knots = knotsOf(r.on, r.segs, 0.01);
            const std::vector<QPointF> pts = tessellateSegs(r.on, r.segs, 0.01);
            const double side = r.right ? 1 : -1;
            // Kesilen şeklin dışı: matriste atık içeride, zımbada dışarıda
            const bool wasteIn = [&] {
                const Ring v = clean(tessellate(c, 0.02));
                return v.size() >= 3 && (areaOf(v) > 0) != c.rightComp;
            }();
            for (size_t i = 0; i < pts.size(); ++i) {
                QPointF t = pts[std::min(i + 1, pts.size() - 1)] - pts[i ? i - 1 : 0];
                const double l = std::hypot(t.x(), t.y());
                if (l > 0) t /= l;
                const QPointF n = QPointF(t.y(), -t.x()) * side;  // atık tarafı
                const auto shift = [&](double z) { return comp + (wasteIn ? -1 : 1) * (c.open ? 0 : grow(z)); };
                cut.low.push_back(P(pts[i] + n * shift(0), false));
                cut.up.push_back(P(pts[i] + n * shift(height), true));
            }
        }
        if (cut.low.empty()) continue;
        SimStep in;
        in.kind = SimStep::Lead;
        in.run = ri;
        if (r.lead.empty()) in.low = {P(r.from, false)}, in.up = {P(r.from, true)};
        else
            for (const QPointF &p : tessellateSegs(r.from, std::vector<Seg>(r.lead.begin(), r.lead.end() - 1), 0.02)) in.low.push_back(P(p, false)), in.up.push_back(P(p, true));
        if (r.lead.size() > 1) in.knots = knotsOf(r.from, std::vector<Seg>(r.lead.begin(), r.lead.end() - 1), 0.02);
        in.knots.push_back(int(in.low.size()));
        in.low.push_back(cut.low.front());
        in.up.push_back(cut.up.front());
        if (back && !r.thread) in.low.front() = backLow, in.up.front() = backUp;
        back = false;
        double Li = 0, Lc = 0;
        for (size_t i = 1; i < in.low.size(); ++i) Li += dist(in.low[i - 1], in.low[i]);
        for (size_t i = 1; i < cut.low.size(); ++i) Lc += dist(cut.low[i - 1], cut.low[i]);
        const QVector3D el = cut.low.back(), eu = cut.up.back();
        add(std::move(in), Li / feed * 60);
        add(std::move(cut), Lc / feed * 60);
        if (r.release) {
            // Göbek (matris, çizgi üstü) ya da parça (zımba)
            Ring low, up;
            const bool uv = c.xyuv();
            if (uv) low = c.lower, up = c.upper;
            else low = clean(tessellate(c, 0.01));
            if (uv && low.size() > 1) low.pop_back(), up.pop_back();
            if (areaOf(low) < 0) std::reverse(low.begin(), low.end()), std::reverse(up.begin(), up.end());
            const bool die = c.comp && (areaOf(clean(tessellate(c, 0.02))) > 0) != c.rightComp;
            const double outer = !c.comp ? kerf / 2 : die ? 0 : kerf, inner = !c.comp ? -kerf / 2 : die ? -kerf : 0;
            const auto make = [&](double off) {
                if (uv) return solid(shifted(low, off), shifted(up, off), 0, height);
                const Ring base = grown(low, off);
                if (base.size() < 3) return Manifold();
                if (std::fabs(tanA) < 1e-9) return solid(base, {}, 0, height);
                const Manifold m = solid(shifted(base, grow(0)), shifted(base, grow(height)), 0, height);
                return m.Status() == Manifold::Error::NoError && m.Volume() > 0 ? m : solid(base, {}, 0, height);
            };
            const Manifold body = make(inner) - drill;
            // Boşluk plakanın yüzlerinden biraz taşar ki ince zar kalmasın
            Manifold hole = make(outer);
            // Ağızlı matris: göbek düştükten sonra ağız dik kesilir, boşlukta kalan ince pay da gider
            if (c.relief && size_t(r.cut) + 1 < cuts.size() && cuts[size_t(r.cut) + 1].cont) {
                Ring v = clean(tessellate(cuts[size_t(r.cut) + 1], 0.01));
                if (areaOf(v) < 0) std::reverse(v.begin(), v.end());
                hole += solid(v, {}, 0, height);
            }
            const double k = (height + 0.02) / height;
            hole = hole.Scale({1, 1, k}).Translate({0, 0, -0.01});
            if (!body.IsEmpty() && !hole.IsEmpty()) {
                d->holes.push_back(hole);
                m_pieces.push_back(meshOf(body));
                m_volume.push_back(body.Volume());
                SimStep dr;
                dr.kind = SimStep::Drop;
                dr.run = ri;
                dr.low = {el};
                dr.up = {eu};
                dr.piece = int(m_pieces.size()) - 1;
                add(std::move(dr), 0);  // süresi aşağıda
            }
        }
        SimStep out;
        out.kind = SimStep::Exit;
        out.run = ri;
        out.low = {el, P(r.out, false)};
        out.up = {eu, P(r.out, true)};
        if (const double dl = std::hypot(c.start.x() - c.entry.x(), c.start.y() - c.entry.y()); s.machine == Machine::MitsubishiFx && r.plain && !c.open && dl > 1e-6 && ri + 1 < int(m_prog.runs.size()) &&
            m_prog.runs[size_t(ri) + 1].cut == r.cut && !m_prog.runs[size_t(ri) + 1].thread) {
            const QPointF ex = c.entry + (c.start - c.entry) * (std::min(s.exitBack, dl) / dl);
            backLow = out.low[1] = P(ex, false);
            backUp = out.up[1] = P(c.xyuv() ? ex + (c.upper.front() - c.lower.front()) : ex, true);
            back = true;
        }
        const double Lx = dist(out.low[0], out.low[1]);
        add(std::move(out), Lx / std::max(feed, 60.0) * 60);
        at = r.out;
    }
    // Düşme gerçek sürede görünmeyecek kadar kısa: toplamın yüzde biri kadar gösterilir
    const double drop = std::max(3.0, now * 0.012);
    double shift = 0;
    for (SimStep &st : m_steps) {
        st.t0 += shift;
        if (st.kind == SimStep::Drop) shift += drop;
        st.t1 += shift;
    }
    m_bounds = meshOf(d->stock).bounds();
}

Sim::~Sim() = default;

Mesh Sim::plate(int n) const { return meshOf(d->after(n)); }
double Sim::plateVolume(int n) const { return d->after(n).Volume(); }

double SimStep::timeOf(int point) const {
    double L = 0, at = 0;
    for (int i = 1; i < int(low.size()); ++i) {
        L += std::max(dist(low[size_t(i) - 1], low[size_t(i)]), dist(up[size_t(i) - 1], up[size_t(i)]));
        if (i == point) at = L;
    }
    return point <= 0 ? t0 : L > 0 && point + 1 < int(low.size()) ? t0 + (t1 - t0) * at / L : t1;
}

SimPose Sim::at(double t) const {
    SimPose p;
    if (m_steps.empty()) return p;
    const auto it = std::lower_bound(m_steps.begin(), m_steps.end(), t, [](const SimStep &s, double v) { return s.t1 < v; });
    const SimStep &s = it == m_steps.end() ? m_steps.back() : *it;
    p.step = int((it == m_steps.end() ? m_steps.end() - 1 : it) - m_steps.begin());
    p.u = std::clamp((t - s.t0) / std::max(1e-9, s.t1 - s.t0), 0.0, 1.0);
    p.threaded = s.kind != SimStep::Move && !(s.kind == SimStep::Thread && p.u < 0.5);
    p.cutting = s.kind == SimStep::Cut || s.kind == SimStep::Lead;
    if (s.low.size() < 2) {
        p.low = s.low.front();
        p.up = s.up.front();
        return p;
    }
    // Yol boyunca: uzunluk alt ve üstün büyüğüne göre
    double L = 0;
    for (size_t i = 1; i < s.low.size(); ++i) L += std::max(dist(s.low[i - 1], s.low[i]), dist(s.up[i - 1], s.up[i]));
    double want = L * p.u;
    for (size_t i = 1; i < s.low.size(); ++i) {
        const double l = std::max(dist(s.low[i - 1], s.low[i]), dist(s.up[i - 1], s.up[i]));
        if (want <= l || i + 1 == s.low.size()) {
            const float k = l > 1e-12 ? float(std::clamp(want / l, 0.0, 1.0)) : 1.f;
            p.low = s.low[i - 1] + (s.low[i] - s.low[i - 1]) * k;
            p.up = s.up[i - 1] + (s.up[i] - s.up[i - 1]) * k;
            return p;
        }
        want -= l;
    }
    return p;
}
}  // namespace wire
