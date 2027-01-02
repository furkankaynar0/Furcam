#include "RotaryContact.h"
#include "Parallel.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = 180.0 / kPi;
constexpr double kNone = -1e30;

double wrapPi(double d) { return d - 2 * kPi * std::round(d / (2 * kPi)); }

struct V3 {
    double x, y, z;
};

// Takım: düz taban yarıçapı f + köşe radyusu rc (küre: f = 0, parmak: rc = 0). Dönen: radyus merkezinin yüksekliği
struct Cutter {
    double f = 0, rc = 0;
    double R() const { return f + rc; }
};

double pointDrop(const Cutter &c, double rho2, double z) {
    const double R = c.R();
    if (rho2 > R * R) return kNone;
    const double g = std::max(0.0, std::sqrt(rho2) - c.f);
    return z + std::sqrt(std::max(0.0, c.rc * c.rc - g * g));
}

// Kenar: merkez yüksekliği kenar boyunca içbükeydir, en büyüğü kürede kapalı formülle, öbürlerinde aramayla bulunur
double edgeDrop(const Cutter &c, const V3 &p, const V3 &q, double x, double y) {
    const double dx = q.x - p.x, dy = q.y - p.y, dz = q.z - p.z, h2 = dx * dx + dy * dy;
    if (h2 < 1e-16) return kNone;  // dik kenar: köşeler yeter
    const double R = c.R(), t0 = ((x - p.x) * dx + (y - p.y) * dy) / h2;
    const double ex = p.x + t0 * dx - x, ey = p.y + t0 * dy - y, e2 = ex * ex + ey * ey;
    if (e2 >= R * R) return kNone;
    const double h = std::sqrt(h2), half = std::sqrt(R * R - e2) / h;
    double lo = std::max(0.0, t0 - half), hi = std::min(1.0, t0 + half);
    if (lo > hi) return kNone;
    if (c.f <= 0) {
        // z(s) = p.z + m s + sqrt(w2 - (s - s0)^2), s yatay yol
        const double m = dz / h, w = std::sqrt(R * R - e2), s = t0 + w * m / std::sqrt(1 + m * m) / h, t = std::clamp(s, lo, hi), u = (t - t0) * h;
        return p.z + t * dz + std::sqrt(std::max(0.0, w * w - u * u));
    }
    auto val = [&](double t) {
        const double u = (t - t0) * h;
        return pointDrop(c, std::min(R * R, e2 + u * u), p.z + t * dz);
    };
    for (int k = 0; k < 46 && hi - lo > 1e-9; ++k) {
        const double a = lo + (hi - lo) * 0.382, b = lo + (hi - lo) * 0.618;
        if (val(a) < val(b)) lo = a;
        else hi = b;
    }
    return std::max({val(lo), val(hi), val((lo + hi) / 2)});
}

double triDrop(const Cutter &c, const V3 *v, double x, double y) {
    double best = kNone;
    for (int k = 0; k < 3; ++k) {
        const double dx = v[k].x - x, dy = v[k].y - y;
        best = std::max(best, pointDrop(c, dx * dx + dy * dy, v[k].z));
        best = std::max(best, edgeDrop(c, v[k], v[(k + 1) % 3], x, y));
    }
    const V3 a{v[1].x - v[0].x, v[1].y - v[0].y, v[1].z - v[0].z}, b{v[2].x - v[0].x, v[2].y - v[0].y, v[2].z - v[0].z};
    double nx = a.y * b.z - a.z * b.y, ny = a.z * b.x - a.x * b.z, nz = a.x * b.y - a.y * b.x;
    const double nl = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (nl < 1e-14) return best;
    const double s = (nz < 0 ? -1.0 : 1.0) / nl;
    nx *= s, ny *= s, nz *= s;
    if (nz < 1e-5) return best;
    const double nh = std::hypot(nx, ny), fx = nh > 1e-9 ? c.f * nx / nh : 0, fy = nh > 1e-9 ? c.f * ny / nh : 0;
    const double px = x - fx - c.rc * nx, py = y - fy - c.rc * ny;  // değme noktası (yatay)
    const double det = a.x * b.y - a.y * b.x;
    if (std::abs(det) < 1e-16) return best;
    const double qx = px - v[0].x, qy = py - v[0].y, w1 = (qx * b.y - qy * b.x) / det, w2 = (a.x * qy - a.y * qx) / det;
    if (w1 < -1e-9 || w2 < -1e-9 || w1 + w2 > 1 + 1e-9) return best;
    return std::max(best, v[0].z + w1 * a.z + w2 * b.z + c.rc * nz);
}

// Takım ölçüsü: pay, takım büyütülmüş gibi eklenir. tipOff: uç = radyus merkezi + tipOff
Cutter cutterOf(const Tool &tool, double allowance, double &tipOff) {
    Cutter c;
    double rc = tool.type == ToolType::BallEndMill ? tool.diameter / 2.0 : std::clamp(tool.cornerRadius, 0.0, tool.diameter / 2.0);
    c.f = tool.diameter / 2.0 - rc;
    if (rc > 1e-9) rc += allowance;
    else c.f += allowance;
    c.rc = rc;
    tipOff = allowance - rc;
    return c;
}

constexpr double kSlack = 0.05;  // üçgen ile gerçek yüzey arasında beklenen en büyük fark (mm)

// STEP: en yüksek değen yüzler
struct Touch {
    struct Cand {
        int face, tri;
        double z;
    };
    std::array<Cand, 8> c;
    int n = 0;
    void add(int face, int tri, double z) {
        int low = 0;
        for (int k = 0; k < n; ++k) {
            Cand &q = c[size_t(k)];
            if (q.face == face) {
                if (z > q.z) q = {face, tri, z};
                return;
            }
            if (q.z < c[size_t(low)].z) low = k;
        }
        if (n < int(c.size())) c[size_t(n++)] = {face, tri, z};
        else if (z > c[size_t(low)].z) c[size_t(low)] = {face, tri, z};
    }
    // Değen yüzün üçgen değeri, gerçek yüzeyde çözülen kesin değmeyle değişir
    double solve(const Mesh &tris, const Mesh &m, const Cutter &cut, double x, double y, double best) const {
        double out = kNone;
        for (int k = 0; k < n; ++k) {
            const Cand &q = c[size_t(k)];
            double tip = 0;
            const bool ok = q.face >= 0 && q.z >= best - kSlack && m.surfaceContact(tris.triangles[size_t(q.tri)], x, y, cut.rc, cut.f, tip);
            out = std::max(out, ok && std::abs(tip + cut.rc - q.z) < kSlack ? tip + cut.rc : q.z);
        }
        return out;
    }
};
}  // namespace

struct RotaryContact::Impl {
    struct Tri {
        V3 v[3];  // eksene göre
        float rMax = 0;
        int src = -1;
    };
    std::shared_ptr<const Mesh> fine;  // STEP: sık ağ
    const Mesh &mesh;
    Cutter c;
    double tipOff = 0, allow = 0, aY = 0, aZ = 0, x0 = 0, x1 = 0, top = 0;
    double bx0 = 0, bw = 1;
    int nbx = 1, nba = 1;
    std::vector<Tri> tris;
    std::vector<int> start, items;  // kova başına üçgenler, en yüksek önce
    mutable std::once_flag once;
    mutable std::vector<double> fill;  // model olmayan yer: o X'teki en yüksek değer

    explicit Impl(const Mesh &m) : fine(m.fineSurface()), mesh(fine ? *fine : m) {}

    double raw(double aDeg, double x) const {
        const double a = std::fmod(aDeg, 360.0) / kDeg, cs = std::cos(a), sn = std::sin(a);
        const int bx = std::clamp(int(std::floor((x - bx0) / bw)), 0, nbx - 1);
        int ba = int(std::floor((a < 0 ? a + 2 * kPi : a) / (2 * kPi) * nba));
        ba = std::clamp(ba, 0, nba - 1);
        const size_t cell = size_t(bx) * size_t(nba) + size_t(ba);
        double best = kNone;
        Touch touch;
        const bool real = mesh.hasSurface();
        const double slack = real ? kSlack : 0.0, R = c.R();
        for (int q = start[cell]; q < start[cell + 1]; ++q) {
            const Tri &t = tris[size_t(items[size_t(q)])];
            if (t.rMax + c.rc + slack <= best) break;  // sıralı: kalanlar daha alçak
            V3 v[3];
            for (int k = 0; k < 3; ++k) v[k] = {t.v[k].x, cs * t.v[k].y - sn * t.v[k].z, sn * t.v[k].y + cs * t.v[k].z};
            if (std::min({v[0].x, v[1].x, v[2].x}) > x + R || std::max({v[0].x, v[1].x, v[2].x}) < x - R) continue;
            if (std::min({v[0].y, v[1].y, v[2].y}) > R || std::max({v[0].y, v[1].y, v[2].y}) < -R) continue;
            if (std::max({v[0].z, v[1].z, v[2].z}) + c.rc + slack <= best) continue;
            const double z = triDrop(c, v, x, 0);
            if (z <= kNone) continue;
            best = std::max(best, z);
            if (real) touch.add(mesh.triangles[size_t(t.src)].face, t.src, z);
        }
        if (real && touch.n > 0 && c.rc > 1e-6) {
            // yüzey tanımı ortak, yalnız dönüşümü bu açıya göre (üçgenler kopyalanmaz)
            QMatrix4x4 rot, toAxis;
            rot(1, 1) = float(cs), rot(1, 2) = float(-sn), rot(2, 1) = float(sn), rot(2, 2) = float(cs);
            toAxis.translate(0, float(-aY), float(-aZ));
            thread_local Mesh m;
            m.surface = mesh.surface;
            m.surfaceXf = rot * toAxis * mesh.surfaceXf;
            best = touch.solve(mesh, m, c, x, 0, best);
        }
        return best <= kNone ? kNone : best + tipOff;
    }
};

bool RotaryContact::supports(const Tool &tool, double allowance) {
    switch (tool.type) {
    case ToolType::BallEndMill:
    case ToolType::BullNose:
    case ToolType::FlatEndMill:
    case ToolType::SlotDrill:
    case ToolType::FaceMill: return tool.diameter / 2.0 + allowance > 0.05 && (tool.cornerRadius <= 0 || tool.type == ToolType::BallEndMill || tool.cornerRadius + allowance > 0.01);
    default: return false;
    }
}

RotaryContact::RotaryContact(const Mesh &model, const Tool &tool, double allowance, double aY, double aZ, double x0, double x1) : d(std::make_unique<Impl>(model)) {
    Impl &m = *d;
    const Mesh &mesh = m.mesh;
    m.c = cutterOf(tool, allowance, m.tipOff);
    m.aY = aY, m.aZ = aZ, m.x0 = x0, m.x1 = x1;
    const double R = m.c.R();
    double top = 0;
    for (size_t i = 0; i < mesh.triangles.size(); ++i) {
        const Triangle &t = mesh.triangles[i];
        if (std::min({t.v[0].x(), t.v[1].x(), t.v[2].x()}) > x1 + R || std::max({t.v[0].x(), t.v[1].x(), t.v[2].x()}) < x0 - R) continue;
        Impl::Tri q;
        q.src = int(i);
        double r = 0;
        for (int k = 0; k < 3; ++k) {
            q.v[k] = {t.v[k].x(), t.v[k].y() - aY, t.v[k].z() - aZ};
            r = std::max(r, std::hypot(q.v[k].y, q.v[k].z));
        }
        q.rMax = float(r + 1e-5);
        top = std::max(top, r);
        m.tris.push_back(q);
    }
    m.top = top + std::max(0.0, allowance);
    // Kovalar: X dilimi x açı dilimi. Üçgen, takımın ona değebileceği bütün dilimlere yazılır
    m.bx0 = x0;
    m.bw = std::max({R, 0.5, (x1 - x0) / 4000});
    m.nbx = std::max(1, int(std::ceil((x1 - x0) / m.bw)));
    m.nba = std::clamp(int(2 * kPi * std::max(1.0, top) / std::max(R, 0.5)), 12, 1440);
    const double da = 2 * kPi / m.nba;
    auto range = [&](const Impl::Tri &t, int &b0, int &b1, int &k0, int &k1) {
        b0 = std::clamp(int(std::floor((std::min({t.v[0].x, t.v[1].x, t.v[2].x}) - R - m.bx0) / m.bw)), 0, m.nbx - 1);
        b1 = std::clamp(int(std::floor((std::max({t.v[0].x, t.v[1].x, t.v[2].x}) + R - m.bx0) / m.bw)), 0, m.nbx - 1);
        k0 = 0, k1 = m.nba - 1;
        double near = 1e30;
        for (int k = 0; k < 3; ++k) {
            const V3 &p = t.v[k], &q = t.v[(k + 1) % 3];
            const double dy = q.y - p.y, dz = q.z - p.z, L2 = dy * dy + dz * dz, s = L2 > 1e-18 ? std::clamp(-(p.y * dy + p.z * dz) / L2, 0.0, 1.0) : 0.0;
            near = std::min(near, std::hypot(p.y + s * dy, p.z + s * dz));
        }
        const double t0 = std::atan2(t.v[0].y, t.v[0].z), d1 = wrapPi(std::atan2(t.v[1].y, t.v[1].z) - t0), d2 = wrapPi(std::atan2(t.v[2].y, t.v[2].z) - t0);
        const double lo = std::min({0.0, d1, d2}), hi = std::max({0.0, d1, d2});
        if (near <= R * 1.01 || hi - lo > kPi / 2) return;  // eksene yakın ya da geniş: bütün açılar
        const double pad = std::asin(R / near) + 1e-6;
        const int a = int(std::floor((t0 + lo - pad) / da)), b = int(std::floor((t0 + hi + pad) / da));
        if (b - a + 1 < m.nba) k0 = a, k1 = b;
    };
    std::vector<int> order(m.tris.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return m.tris[size_t(a)].rMax > m.tris[size_t(b)].rMax; });
    m.start.assign(size_t(m.nbx) * size_t(m.nba) + 1, 0);
    for (int pass = 0; pass < 2; ++pass) {
        for (int i : order) {
            int b0, b1, k0, k1;
            range(m.tris[size_t(i)], b0, b1, k0, k1);
            for (int b = b0; b <= b1; ++b)
                for (int k = k0; k <= k1; ++k) {
                    const size_t cell = size_t(b) * size_t(m.nba) + size_t(((k % m.nba) + m.nba) % m.nba);
                    if (pass == 0) ++m.start[cell + 1];
                    else m.items[size_t(m.start[cell]++)] = i;
                }
        }
        if (pass == 0) {
            for (size_t k = 1; k < m.start.size(); ++k) m.start[k] += m.start[k - 1];
            m.items.resize(size_t(m.start.back()));
        } else {  // ikinci geçiş başlangıçları bir kova ileri kaydırdı
            for (size_t k = m.start.size() - 1; k > 0; --k) m.start[k] = m.start[k - 1];
            m.start[0] = 0;
        }
    }
}

RotaryContact::~RotaryContact() = default;

double RotaryContact::rMax() const { return d->top; }

double RotaryContact::at(double aDeg, double x) const {
    const double r = d->raw(aDeg, x);
    if (r > -0.5) return std::max(0.0, r);
    std::call_once(d->once, [&] {
        const int n = std::clamp(int((d->x1 - d->x0) / 0.5) + 2, 2, 4000);
        d->fill.assign(size_t(n), -1);
        parallelFor(n, [&](int i) {
            for (int k = 0; k < 360; ++k) d->fill[size_t(i)] = std::max(d->fill[size_t(i)], d->raw(k, d->x0 + (d->x1 - d->x0) * i / (n - 1)));
        });
        for (double &v : d->fill)
            if (v < 0) v = d->top;
    });
    const double f = std::clamp((x - d->x0) / std::max(1e-9, d->x1 - d->x0), 0.0, 1.0) * double(d->fill.size() - 1);
    const size_t i = std::min(d->fill.size() - 2, size_t(f));
    return std::max(d->fill[i], d->fill[i + 1]);
}

struct PlaneContact::Impl {
    std::shared_ptr<const Mesh> mesh;
    double x0 = 0, y0 = 0, w = 1;
    int nx = 1, ny = 1;
    std::vector<int> start, items;
    std::vector<float> zMax;  // kovanın en yükseği
};

PlaneContact::PlaneContact(std::shared_ptr<const Mesh> mesh) : d(std::make_unique<Impl>()) {
    Impl &m = *d;
    m.mesh = mesh->fineSurface();
    if (!m.mesh) m.mesh = std::move(mesh);
    const Bounds b = m.mesh->bounds();
    const double sx = std::max(1e-3, double(b.size().x())), sy = std::max(1e-3, double(b.size().y()));
    m.x0 = b.min.x(), m.y0 = b.min.y();
    m.w = std::clamp(std::sqrt(sx * sy * 6 / std::max<double>(1, double(m.mesh->triangles.size()))), 0.3, 5.0);
    m.w = std::max(m.w, std::sqrt(sx * sy / 4e6));
    m.nx = int(sx / m.w) + 1, m.ny = int(sy / m.w) + 1;
    m.start.assign(size_t(m.nx) * size_t(m.ny) + 1, 0);
    m.zMax.assign(size_t(m.nx) * size_t(m.ny), -1e30f);
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0; i < m.mesh->triangles.size(); ++i) {
            const QVector3D *v = m.mesh->triangles[i].v;
            const int i0 = std::clamp(int((std::min({v[0].x(), v[1].x(), v[2].x()}) - m.x0) / m.w), 0, m.nx - 1), i1 = std::clamp(int((std::max({v[0].x(), v[1].x(), v[2].x()}) - m.x0) / m.w), 0, m.nx - 1);
            const int j0 = std::clamp(int((std::min({v[0].y(), v[1].y(), v[2].y()}) - m.y0) / m.w), 0, m.ny - 1), j1 = std::clamp(int((std::max({v[0].y(), v[1].y(), v[2].y()}) - m.y0) / m.w), 0, m.ny - 1);
            const float z = std::max({v[0].z(), v[1].z(), v[2].z()});
            for (int j = j0; j <= j1; ++j)
                for (int k = i0; k <= i1; ++k) {
                    const size_t cell = size_t(j) * size_t(m.nx) + size_t(k);
                    m.zMax[cell] = std::max(m.zMax[cell], z);
                    if (pass == 0) ++m.start[cell + 1];
                    else m.items[size_t(m.start[cell]++)] = int(i);
                }
        }
        if (pass == 0) {
            for (size_t k = 1; k < m.start.size(); ++k) m.start[k] += m.start[k - 1];
            m.items.resize(size_t(m.start.back()));
        } else {
            for (size_t k = m.start.size() - 1; k > 0; --k) m.start[k] = m.start[k - 1];
            m.start[0] = 0;
        }
    }
}

PlaneContact::~PlaneContact() = default;

double PlaneContact::at(const Tool &tool, double allowance, double x, double y, double low) const {
    const Impl &m = *d;
    double tipOff = 0;
    const Cutter c = cutterOf(tool, allowance, tipOff);
    const double R = c.R();
    const bool real = m.mesh->hasSurface() && c.rc > 1e-6;
    const double slack = real ? kSlack : 0.0;
    double best = low - tipOff - slack;
    Touch touch;
    const int i0 = std::max(0, int(std::floor((x - R - m.x0) / m.w))), i1 = std::min(m.nx - 1, int(std::floor((x + R - m.x0) / m.w)));
    const int j0 = std::max(0, int(std::floor((y - R - m.y0) / m.w))), j1 = std::min(m.ny - 1, int(std::floor((y + R - m.y0) / m.w)));
    for (int j = j0; j <= j1; ++j)
        for (int i = i0; i <= i1; ++i) {
            const size_t cell = size_t(j) * size_t(m.nx) + size_t(i);
            const double ex = std::max({m.x0 + i * m.w - x, 0.0, x - m.x0 - (i + 1) * m.w}), ey = std::max({m.y0 + j * m.w - y, 0.0, y - m.y0 - (j + 1) * m.w});
            // kovanın takıma en yakın köşesinde bile mevcut en iyiyi geçemiyorsa atlanır
            const double up = pointDrop(c, std::max(0.0, ex * ex + ey * ey - 1e-4), double(m.zMax[cell]));
            if (up + slack <= best) continue;
            for (int q = m.start[cell]; q < m.start[cell + 1]; ++q) {
                const int id = m.items[size_t(q)];
                const QVector3D *t = m.mesh->triangles[size_t(id)].v;
                if (std::max({t[0].z(), t[1].z(), t[2].z()}) + c.rc + slack <= best) continue;
                if (std::min({t[0].x(), t[1].x(), t[2].x()}) > x + R || std::max({t[0].x(), t[1].x(), t[2].x()}) < x - R) continue;
                if (std::min({t[0].y(), t[1].y(), t[2].y()}) > y + R || std::max({t[0].y(), t[1].y(), t[2].y()}) < y - R) continue;
                const V3 v[3] = {{t[0].x(), t[0].y(), t[0].z()}, {t[1].x(), t[1].y(), t[1].z()}, {t[2].x(), t[2].y(), t[2].z()}};
                const double z = triDrop(c, v, x, y);
                if (z <= kNone) continue;
                best = std::max(best, z);
                if (real) touch.add(m.mesh->triangles[size_t(id)].face, id, z);
            }
        }
    if (real) return std::max(low, touch.n > 0 ? touch.solve(*m.mesh, *m.mesh, c, x, y, best) + tipOff : low);
    return best + tipOff;
}

std::vector<RotaryKnot> followRotary(const std::vector<RotaryKnot> &corners, const std::function<double(double, double)> &f, double radius, double step, double tol,
                                     const std::function<bool(double)> &progress) {
    struct Leg {
        size_t c;
        double t0, t1;
    };
    // Uzun parçalar bölünür ki çekirdeklere eşit dağılsın
    std::vector<Leg> legs;
    auto length = [&](const RotaryKnot &p, const RotaryKnot &q) { return std::hypot(q.x - p.x, (q.a - p.a) / kDeg * radius); };
    for (size_t c = 0; c + 1 < corners.size(); ++c) {
        const double L = length(corners[c], corners[c + 1]);
        if (L < 1e-9) continue;
        const int n = std::max(1, int(std::ceil(L / 60.0)));
        for (int k = 0; k < n; ++k) legs.push_back({c, double(k) / n, double(k + 1) / n});
    }
    if (corners.empty()) return {};
    std::vector<std::vector<RotaryKnot>> part(legs.size());
    std::atomic<int> done{0};
    std::atomic<bool> stop{false};
    const auto mainId = std::this_thread::get_id();
    parallelFor(int(legs.size()), [&](int i) {
        if (stop) return;
        const Leg &l = legs[size_t(i)];
        const RotaryKnot &p = corners[l.c], &q = corners[l.c + 1];
        auto knot = [&](double t) {
            RotaryKnot k{p.x + (q.x - p.x) * t, p.a + (q.a - p.a) * t, 0};
            k.r = f(k.a, k.x);
            return k;
        };
        std::vector<RotaryKnot> &out = part[size_t(i)];
        std::function<void(const RotaryKnot &, const RotaryKnot &, double, double, int)> split = [&](const RotaryKnot &a, const RotaryKnot &b, double ta, double tb, int depth) {
            const double L = length(a, b), dr = b.r - a.r;
            if (L > 0.004 && depth < 12) {
                const double tm = (ta + tb) / 2;
                const RotaryKnot m = knot(tm);
                const double off = std::abs(m.r - (a.r + b.r) / 2) * L / std::hypot(L, dr);  // doğruya dik uzaklık
                if (depth == 0 || off > tol) {
                    split(a, m, ta, tm, depth + 1);
                    split(m, b, tm, tb, depth + 1);
                    return;
                }
                if (off > tol * 0.05) out.push_back(m);
            }
            out.push_back(b);
        };
        const int n = std::max(1, int(std::ceil(length(p, q) * (l.t1 - l.t0) / step)));
        RotaryKnot a = knot(l.t0);
        for (int k = 1; k <= n; ++k) {
            const double ta = l.t0 + (l.t1 - l.t0) * (k - 1) / n, tb = l.t0 + (l.t1 - l.t0) * k / n;
            const RotaryKnot b = knot(tb);
            split(a, b, ta, tb, 0);
            a = b;
        }
        ++done;
        if (progress && std::this_thread::get_id() == mainId && !progress(double(done) / double(legs.size()))) stop = true;
    });
    if (stop) return {};
    std::vector<RotaryKnot> out;
    RotaryKnot first = corners.front();
    first.r = f(first.a, first.x);
    out.push_back(first);
    for (auto &p : part) out.insert(out.end(), p.begin(), p.end());
    return out;
}
