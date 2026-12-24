#include "FeatureMatch.h"
#include "HeightMap.h"

#include <QStringList>
#include <algorithm>
#include <cmath>

namespace revise {

namespace {

constexpr double kSame = 0.02;  // mm

struct Box {
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    double w() const { return x1 - x0; }
    double h() const { return y1 - y0; }
};

Box boxOf(const Feature &f) {
    Box b;
    for (const QPointF &p : f.boundary) {
        b.x0 = std::min(b.x0, p.x());
        b.y0 = std::min(b.y0, p.y());
        b.x1 = std::max(b.x1, p.x());
        b.y1 = std::max(b.y1, p.y());
    }
    if (f.boundary.empty()) b = {f.center.x(), f.center.y(), f.center.x(), f.center.y()};
    return b;
}

bool round(const Feature &f) { return f.type == Feature::Hole || f.type == Feature::StepBore; }
double sizeOf(const Feature &f, const Box &b) { return round(f) ? f.diameter : std::max(b.w(), b.h()); }
double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

QString num(double v) {
    QString s = QString::number(v, 'f', 2);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    return s.replace(QLatin1Char('.'), QLatin1Char(','));
}

QString arrow(double a, double b) { return num(a) + QStringLiteral(" → ") + num(b); }

// İki unsur arasındaki fark; aynıysa boş
QString difference(const Feature &a, const Feature &b) {
    const Box ba = boxOf(a), bb = boxOf(b);
    QStringList t;
    if (round(a)) {
        if (std::abs(a.diameter - b.diameter) > kSame) t << QStringLiteral("Ø%1 → Ø%2").arg(num(a.diameter), num(b.diameter));
        if (std::abs(a.innerDiameter - b.innerDiameter) > kSame || std::abs(a.coneAngle - b.coneAngle) > 0.5 || std::abs(a.coneBottomZ - b.coneBottomZ) > kSame || a.steps != b.steps)
            t << QStringLiteral("havşa / basamak değişti");
        if (const double d = dist(a.center, b.center); d > kSame) t << QStringLiteral("%1 mm kaydı").arg(num(d));
    } else {
        if (std::abs(ba.w() - bb.w()) > kSame || std::abs(ba.h() - bb.h()) > kSame)
            t << QStringLiteral("ölçü %1 x %2 → %3 x %4").arg(num(ba.w()), num(ba.h()), num(bb.w()), num(bb.h()));
        else if (const double d = std::hypot(ba.x0 - bb.x0, ba.y0 - bb.y0); d > kSame) t << QStringLiteral("%1 mm kaydı").arg(num(d));
        if (t.isEmpty() && (std::abs(a.area - b.area) > std::max(0.05, a.area * 1e-3) || a.islands.size() != b.islands.size()))
            t << QStringLiteral("biçimi değişti");
    }
    const double da = a.topZ - a.bottomZ, db = b.topZ - b.bottomZ;
    if (std::abs(da - db) > kSame) t << QStringLiteral("derinlik %1").arg(arrow(da, db));
    if (std::abs(a.topZ - b.topZ) > kSame) t << QStringLiteral("üst Z %1").arg(arrow(a.topZ, b.topZ));
    if (a.through != b.through) t << (b.through ? QStringLiteral("boydan boya oldu") : QStringLiteral("artık kör"));
    return t.join(QStringLiteral(", "));
}

}  // namespace

std::vector<Link> match(const std::vector<Feature> &before, const std::vector<Feature> &after) {
    struct Pair { double cost; int a, b; };
    std::vector<Pair> pairs;
    std::vector<Box> bb;
    for (const Feature &f : after) bb.push_back(boxOf(f));
    for (int i = 0; i < int(before.size()); ++i) {
        const Feature &a = before[size_t(i)];
        const Box ba = boxOf(a);
        const double sa = sizeOf(a, ba);
        for (int k = 0; k < int(after.size()); ++k) {
            const Feature &b = after[size_t(k)];
            if (a.type != b.type) continue;
            const double d = dist(a.center, b.center);
            if (d > std::max(5.0, 0.5 * sa)) continue;
            double size = std::abs(sa - sizeOf(b, bb[size_t(k)]));
            if (!round(a)) size += std::abs(ba.w() - bb[size_t(k)].w()) + std::abs(ba.h() - bb[size_t(k)].h());
            if (size > std::max(5.0, sa)) continue;  // aynı yerde bambaşka büyüklük: başka unsur
            const double z = std::abs(a.topZ - b.topZ) + std::abs(a.bottomZ - b.bottomZ);
            pairs.push_back({d + size + 0.5 * z, i, k});
        }
    }
    std::stable_sort(pairs.begin(), pairs.end(), [](const Pair &x, const Pair &y) { return x.cost < y.cost; });
    std::vector<int> to(before.size(), -1);
    std::vector<char> used(after.size(), 0);
    for (const Pair &p : pairs)
        if (to[size_t(p.a)] < 0 && !used[size_t(p.b)]) {
            to[size_t(p.a)] = p.b;
            used[size_t(p.b)] = 1;
        }
    std::vector<Link> out;
    for (int i = 0; i < int(before.size()); ++i) {
        Link l;
        l.from = i;
        l.to = to[size_t(i)];
        if (l.to < 0) l.state = Link::Gone;
        else {
            l.what = difference(before[size_t(i)], after[size_t(l.to)]);
            l.state = l.what.isEmpty() ? Link::Same : Link::Changed;
        }
        out.push_back(l);
    }
    for (int k = 0; k < int(after.size()); ++k)
        if (!used[size_t(k)]) out.push_back({-1, k, Link::Added, {}});
    return out;
}

std::vector<int> remap(const std::vector<int> &selection, const std::vector<Link> &links, int *lost) {
    std::vector<int> out;
    int gone = 0;
    for (int i : selection) {
        const auto it = std::find_if(links.begin(), links.end(), [i](const Link &l) { return i >= 0 && l.from == i; });
        if (it != links.end() && it->to >= 0) out.push_back(it->to);
        else ++gone;
    }
    if (lost) *lost = gone;
    if (out.empty() && !selection.empty()) out.push_back(-1);
    return out;
}

bool allLost(const std::vector<int> &selection) {
    return !selection.empty() && std::all_of(selection.begin(), selection.end(), [](int i) { return i < 0; });
}

bool transform(std::vector<Feature> &features, const QMatrix4x4 &m) {
    if (std::abs(m(2, 2) - 1) > 1e-5 || std::abs(m(2, 0)) > 1e-5 || std::abs(m(2, 1)) > 1e-5) return false;
    const auto map = [&m](QPointF &p) {
        const QVector3D q = m.map(QVector3D(float(p.x()), float(p.y()), 0));
        p = QPointF(q.x(), q.y());
    };
    const double dz = m(2, 3);
    for (Feature &f : features) {
        for (QPointF &p : f.boundary) map(p);
        for (auto &isl : f.islands)
            for (QPointF &p : isl) map(p);
        map(f.center);
        f.topZ += dz;
        f.bottomZ += dz;
        f.coneBottomZ += dz;
    }
    return true;
}

QVector3D alignShift(const std::vector<Feature> &before, const Bounds &a, const std::vector<Feature> &after, const Bounds &b) {
    if (!a.valid || !b.valid || before.empty()) return {};
    const auto same = [&](const QVector3D &d) {
        std::vector<Feature> moved = after;
        QMatrix4x4 m;
        m.translate(d);
        transform(moved, m);
        const auto links = match(before, moved);
        return std::count_if(links.begin(), links.end(), [](const Link &l) { return l.state == Link::Same; });
    };
    QVector3D best;
    auto most = same(best);
    for (const QVector3D &d : {a.min - b.min, a.max - b.max, a.center() - b.center()})
        if (d.length() > 0.01f)
            if (const auto n = same(d); n > most) {
                most = n;
                best = d;
            }
    return best;
}

ChangeMap::ChangeMap(const Mesh &before, const Mesh &after) {
    const Bounds a = before.bounds(), b = after.bounds();
    if (!a.valid || !b.valid || (a.min - b.min).length() > 0.01f || (a.max - b.max).length() > 0.01f) return;
    m_res = std::clamp(std::sqrt(double(a.size().x()) * double(a.size().y()) / 1.0e6), 0.05, 1.0);
    const auto raster = [this, &a](const Mesh &m) {
        Mesh flat;  // yalnız üçgenler: gerçek yüzey hesabı burada gerekmez
        flat.triangles = m.triangles;
        return HeightMap::fromMesh(flat, m_res, 0, double(a.min.z()) - 1);
    };
    const HeightMap h = raster(before), g = raster(after);
    if (h.nx != g.nx || h.ny != g.ny) return;
    m_valid = true;
    m_x0 = h.x0;
    m_y0 = h.y0;
    m_nx = h.nx;
    m_ny = h.ny;
    m_sum.assign(size_t(m_nx + 1) * size_t(m_ny + 1), 0);
    for (int j = 0; j < m_ny; ++j)
        for (int i = 0; i < m_nx; ++i) {
            const bool diff = std::abs(h.at(i, j) - g.at(i, j)) > 0.03f;
            m_any = m_any || diff;
            const auto s = [this](int x, int y) -> int & { return m_sum[size_t(y) * size_t(m_nx + 1) + size_t(x)]; };
            s(i + 1, j + 1) = int(diff) + s(i, j + 1) + s(i + 1, j) - s(i, j);
        }
}

bool ChangeMap::hit(double x, double y, double r) const {
    const int i0 = std::clamp(int(std::floor((x - r - m_x0) / m_res)), 0, m_nx), i1 = std::clamp(int(std::ceil((x + r - m_x0) / m_res)) + 1, 0, m_nx);
    const int j0 = std::clamp(int(std::floor((y - r - m_y0) / m_res)), 0, m_ny), j1 = std::clamp(int(std::ceil((y + r - m_y0) / m_res)) + 1, 0, m_ny);
    if (i0 >= i1 || j0 >= j1) return false;
    const auto s = [this](int a, int b) { return m_sum[size_t(b) * size_t(m_nx + 1) + size_t(a)]; };
    return s(i1, j1) - s(i0, j1) - s(i1, j0) + s(i0, j0) > 0;
}

bool ChangeMap::touches(const Toolpath &path, double radius) const {
    if (!m_valid) return true;
    if (!m_any) return false;
    const double r = std::max(radius, m_res);
    for (size_t k = 0; k < path.moves.size(); ++k) {
        const QVector3D b = path.moves[k].p, a = k ? path.moves[k - 1].p : b;
        const int n = std::max(1, int(std::ceil(double((b - a).length()) / r)));
        for (int i = 0; i <= n; ++i) {
            const QVector3D p = a + (b - a) * (float(i) / float(n));
            if (hit(p.x(), p.y(), r)) return true;
        }
    }
    for (const DrillCycle &c : path.cycles)
        for (const QPointF &h : c.holes)
            if (hit(h.x(), h.y(), r)) return true;
    return false;
}

bool stillValid(const Operation &op, const std::vector<Link> &links, const ChangeMap &changes, double toolDiameter) {
    if (op.dirty || op.path.empty() || op.p.features.empty() || !changes.valid()) return false;
    if (op.p.axis4Mode != 0 || op.type == OpType::Undercut || op.type == OpType::RotaryFinish || op.type == OpType::RotaryRough) return false;
    for (int i : op.p.features) {
        const auto it = std::find_if(links.begin(), links.end(), [i](const Link &l) { return l.from == i; });
        if (it == links.end() || it->state != Link::Same) return false;
    }
    return !changes.touches(op.path, toolDiameter / 2 + std::max(1.0, op.p.allowance) + 1);
}

}  // namespace revise
