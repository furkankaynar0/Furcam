#include "LatheMilled.h"
#include "Lathe3D.h"
#include "LatheSpecial.h"

#include "clipper2/clipper.h"
#include <manifold/manifold.h>

#include <algorithm>
#include <cmath>
#include <map>

using manifold::Manifold;
using manifold::vec3;

namespace lathe {

namespace {
constexpr double kPiM = 3.14159265358979323846;
double rad(double deg) { return deg * kPiM / 180.0; }

// Çalışma koordinatı: x, y = yarıçap bileşenleri (C = 0 yönü +x), z = torna Z
bool isMilling(OpKind k) { return k == OpKind::CMillFace || k == OpKind::CMillSide || isCDrill(k) || k == OpKind::Polygon || k == OpKind::KeySlot; }

int circleSegments(double r) { return std::clamp(int(std::ceil(2 * kPiM * std::sqrt(std::max(0.5, r)) * 2.2)), 20, 72); }

// Tahrikli takım: uçtan geriye yarıçap profili (parmak freze silindir, matkap konik uçlu)
struct Cutter {
    double r = 5, tip = 0;  // tip: matkap ucunun yüksekliği
    double back = 0;        // eksen boyunca kütüğün dışına kadar
};

vec3 axisOf(bool axial, double c) { return axial ? vec3(0, 0, 1) : vec3(std::cos(rad(c)), std::sin(rad(c)), 0); }
vec3 tipOf(const Move &m) { return vec3(m.r * std::cos(rad(m.c)), m.r * std::sin(rad(m.c)), m.z); }

void addPose(std::vector<vec3> &pts, const Cutter &k, bool axial, const Move &m, double outer) {
    const vec3 ax = axisOf(axial, m.c), p = tipOf(m);
    const vec3 u = axial ? vec3(1, 0, 0) : vec3(0, 0, 1), v = axial ? vec3(0, 1, 0) : vec3(-ax.y, ax.x, 0);
    const double len = std::max(k.tip + 0.5, outer - (axial ? m.z : m.r));
    const int n = circleSegments(k.r);
    for (int i = 0; i < n; ++i) {
        const double t = 2 * kPiM * i / n;
        const vec3 q = p + u * (k.r * std::cos(t)) + v * (k.r * std::sin(t));
        pts.push_back(q + ax * k.tip);
        pts.push_back(q + ax * len);
    }
    if (k.tip > 0) pts.push_back(p);
}

Manifold hullOf(const std::vector<vec3> &pts) { return Manifold::Hull(pts); }

Manifold turned(const Region &region, int segments) {
    manifold::Polygons ps;
    for (const Poly &q : region) {
        manifold::SimplePolygon s;
        for (const QPointF &pt : q) s.push_back({std::max(0.0, pt.y()), pt.x()});
        std::reverse(s.begin(), s.end());  // (z, r) → (r, z): yön döner
        if (s.size() >= 3) ps.push_back(std::move(s));
    }
    return ps.empty() ? Manifold() : Manifold::Revolve(ps, segments);
}
}  // namespace

struct MilledStock::Impl {
    Manifold cut;
    int op = 0, move = 0;             // cut bu işlemin bu hareketine kadar (dahil)
    std::map<int, Manifold> atStart;  // işlem başındaki hacim

    void merge(std::vector<Manifold> parts) {
        if (parts.empty()) return;
        parts.push_back(cut);
        cut = Manifold::BatchBoolean(parts, manifold::OpType::Add);
        cut.Status();
    }

    // Poligon: kesit dışında kalan halka. Kama kanalı: kalem genişliğinde kutu
    void addShaped(const Job &job, const Operation &op, const Tool &t, int from, int to) {
        const double edge = t.refLeft ? 0 : -std::max(0.5, t.width);  // sol köşe
        std::vector<Manifold> parts;
        for (int i = std::max(1, from + 1); i <= to && i < int(op.moves.size()); ++i) {
            const Move &a = op.moves[size_t(i - 1)], &b = op.moves[size_t(i)];
            if (b.type == Move::Rapid || a.z - b.z < 1e-4 || std::abs(a.r - b.r) > 1e-6) continue;  // yalnız aynaya doğru kesme
            if (op.kind == OpKind::KeySlot) {
                parts.push_back(Manifold::Cube(vec3(b.r, op.p.keyWidth > 0 ? t.width : 1, a.z - b.z), false).Translate({0, -t.width / 2, b.z}).Rotate(0, 0, b.c));
                continue;
            }
            manifold::SimplePolygon ring, hole;
            const double R = job.stock.diameter / 2 + 2;
            for (int k = 0; k < 96; ++k) ring.push_back({R * std::cos(2 * kPiM * k / 96), R * std::sin(2 * kPiM * k / 96)});
            for (const QPointF &q : polygonSection(b.r, t.dia, t.teeth, 0, 240)) hole.push_back({q.x(), q.y()});
            std::reverse(hole.begin(), hole.end());
            parts.push_back(Manifold::Extrude({ring, hole}, a.z - b.z).Translate({0, 0, b.z + edge}));
        }
        merge(std::move(parts));
    }

    // (from, to] hareketlerinin süpürdüğü hacmi ekler
    void add(const Job &job, const Operation &op, int from, int to) {
        const Tool *t = job.tool(op.p.station);
        if (!t || !isMilling(op.kind) || op.moves.empty()) return;
        if (op.kind == OpKind::Polygon || op.kind == OpKind::KeySlot) { addShaped(job, op, *t, from, to); return; }
        const bool axial = op.kind == OpKind::CMillFace || op.kind == OpKind::CDrillAxial || op.kind == OpKind::CTapAxial;
        Cutter k;
        k.r = std::max(0.05, (t->tap ? t->tapDrillDia() : t->dia) / 2);
        if (!t->endMill && !t->tap) k.tip = k.r / std::tan(rad(std::clamp(t->pointAngle, 30.0, 179.0) / 2));
        const double outer = (axial ? job.stock.faceAllow : job.stock.diameter / 2) + 5;
        std::vector<Manifold> parts;
        // Alından freze: aynı Z'deki hareketler tek 2B alan olarak toplanır (kontur köşeleri tam çıkar)
        std::map<long long, Clipper2Lib::PathsD> level;
        for (int i = std::max(1, from + 1); i <= to && i < int(op.moves.size()); ++i) {
            const Move &a = op.moves[size_t(i - 1)], &b = op.moves[size_t(i)];
            if (b.type == Move::Rapid) continue;
            const bool above = axial ? std::min(a.z, b.z) >= job.stock.faceAllow : std::min(a.r, b.r) >= job.stock.diameter / 2;
            if (above) continue;
            if (axial && k.tip <= 0 && std::abs(a.z - b.z) < 1e-6) {
                const vec3 pa = tipOf(a), pb = tipOf(b);
                Clipper2Lib::PathD line{{pa.x, pa.y}};
                if (std::hypot(pa.x - pb.x, pa.y - pb.y) > 1e-6) line.emplace_back(pb.x, pb.y);
                auto &lv = level[std::llround(b.z * 1e5)];
                for (auto &q : Clipper2Lib::InflatePaths({line}, k.r, Clipper2Lib::JoinType::Round, Clipper2Lib::EndType::Round, 2.0, 5, 0.005))
                    lv.push_back(std::move(q));
                continue;
            }
            const int n = axial ? 1 : std::max(1, int(std::ceil(std::abs(b.c - a.c) / 3.0)));
            Move p = a;
            for (int s = 1; s <= n; ++s) {
                const double f = double(s) / n;
                Move q = b;
                q.z = a.z + (b.z - a.z) * f;
                q.r = a.r + (b.r - a.r) * f;
                q.c = a.c + (b.c - a.c) * f;
                std::vector<vec3> pts;
                addPose(pts, k, axial, p, outer);
                addPose(pts, k, axial, q, outer);
                parts.push_back(hullOf(pts));
                p = q;
            }
        }
        for (auto &[key, paths] : level) {
            const double z = key / 1e5;
            const auto u = Clipper2Lib::SimplifyPaths(Clipper2Lib::Union(paths, Clipper2Lib::FillRule::NonZero, 5), 0.002);
            manifold::Polygons ps;
            for (const auto &q : u) {
                manifold::SimplePolygon s;
                for (const auto &pt : q) s.push_back({pt.x, pt.y});
                if (s.size() >= 3) ps.push_back(std::move(s));
            }
            if (!ps.empty()) parts.push_back(Manifold::Extrude(ps, std::max(0.5, outer - z)).Translate({0, 0, z}));
        }
        if (parts.empty()) return;
        parts.push_back(cut);
        cut = Manifold::BatchBoolean(parts, manifold::OpType::Add);
        cut.Status();  // hesabı burada bitir: işlem ağacı oynatma boyunca büyümesin
    }
};

MilledStock::MilledStock() : d(std::make_unique<Impl>()) {}
MilledStock::~MilledStock() = default;
void MilledStock::clear() { d = std::make_unique<Impl>(); }
bool MilledStock::empty() const { return d->cut.IsEmpty(); }
double MilledStock::volume() const { return d->cut.Volume(); }

void MilledStock::seek(const Job &job, int op, int move) {
    op = std::min(op, int(job.ops.size()) - 1);
    if (op < 0) return;
    if (move < 0) move = int(job.ops[size_t(op)].moves.size()) - 1;
    if (op < d->op || (op == d->op && move < d->move)) {
        // geri: bu işlemin başındaki kayıt
        const auto it = d->atStart.find(op);
        if (it != d->atStart.end()) { d->cut = it->second; d->op = op; }
        else { d->cut = Manifold(); d->op = 0; }
        d->move = 0;
    }
    while (d->op < op) {
        const Operation &o = job.ops[size_t(d->op)];
        d->atStart.try_emplace(d->op, d->move == 0 ? d->cut : Manifold());
        d->add(job, o, d->move, int(o.moves.size()) - 1);
        ++d->op;
        d->move = 0;
        d->atStart[d->op] = d->cut;
    }
    d->add(job, job.ops[size_t(op)], d->move, move);
    d->move = std::max(0, move);
}

Mesh MilledStock::mesh(const Region &remaining, int segments) const {
    const Manifold body = turned(remaining, segments);
    if (body.Status() != Manifold::Error::NoError) return revolveRegion(remaining, segments);
    const manifold::MeshGL64 g = (body - d->cut).GetMeshGL64();
    Mesh m;
    m.triangles.reserve(g.NumTri());
    auto at = [&](size_t tri, int k) {
        const size_t v = size_t(g.triVerts[3 * tri + size_t(k)]) * g.numProp;
        return latheToWorld(g.vertProperties[v + 2], g.vertProperties[v], g.vertProperties[v + 1]);
    };
    for (size_t i = 0; i < g.NumTri(); ++i) {
        Triangle t;
        t.v[0] = at(i, 0);
        t.v[1] = at(i, 2);  // dünya eksenleri aynalı: sıra ters
        t.v[2] = at(i, 1);
        const QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        if (n.lengthSquared() < 1e-16f) continue;
        t.normal = n.normalized();
        m.triangles.push_back(t);
    }
    return m;
}

double MilledStock::remainingVolume(const Region &remaining, int segments) const { return (turned(remaining, segments) - d->cut).Volume(); }

Region MilledStock::section(const Region &remaining, double cDeg, int segments) const {
    // C yönü +x'e, sonra kesit düzlemi (x, z) yatay düzleme döndürülür
    const Manifold b = (turned(remaining, segments) - d->cut).Rotate(0, 0, -cDeg).Rotate(-90, 0, 0);
    Region out;
    for (const auto &q : b.Slice(1e-4)) {
        Poly p;
        for (const auto &pt : q) p.push_back(QPointF(pt.y, pt.x));  // x = r; Rotate(-90): z → +y
        out.push_back(std::move(p));
    }
    return out;
}

}  // namespace lathe
