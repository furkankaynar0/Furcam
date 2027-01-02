#include "SimSurface.h"
#include "Parallel.h"

#include <QElapsedTimer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int B = 8;        // blok (hücre)
constexpr int W = 3;        // kenar çizgisi penceresi: (2W + 1) x (2W + 1)
constexpr double kRad = W + 0.5;
constexpr float kJump = 2, kSheer = 8;  // iki nokta arası yükseklik / aralık: uçurum için en az, kesin uçurum

// Koni ağırlıklı dairede, düz kenarın merkeze uzaklığı d iken dolu yanın payı (d: -kRad..kRad)
struct EdgeTable {
    static constexpr int N = 256;
    std::array<double, N + 1> f{};
    EdgeTable() {
        double sum = 0;
        for (int k = 0; k <= N; ++k) {
            const double p = -kRad + 2 * kRad * k / N;
            double line = 0;
            for (int q = -64; q <= 64; ++q) line += std::max(0.0, 1 - std::hypot(p, kRad * q / 64) / kRad);
            f[size_t(k)] = sum += line;
        }
        for (double &v : f) v /= sum;
    }
    double distance(double share) const {
        const auto it = std::lower_bound(f.begin(), f.end(), share);
        if (it == f.begin()) return -kRad;
        if (it == f.end()) return kRad;
        const double a = *(it - 1), b = *it, u = b > a ? (share - a) / (b - a) : 0;
        return -kRad + 2 * kRad * (double(it - f.begin()) - 1 + u) / N;
    }
};

struct Builder {
    const SimSurface &s;
    const int nx, ny;
    const float jump;
    std::vector<unsigned char> code;
    std::vector<QVector3D> palette;
    std::vector<char> flat;
    std::vector<int> wallOf;  // nokta -> wall sırası, yoksa -1
    struct Wall {
        float dx, dy;  // kayma (ızgara birimi)
        float nx, ny;  // duvarın baktığı yön (ızgara birimi)
    };
    std::vector<Wall> wall;
    int bx = 0, by = 0;
    int reach = 1;  // düz blokta yön hesabının adımı

    explicit Builder(const SimSurface &q) : s(q), nx(q.nx), ny(q.ny), jump(float(kJump * std::min(q.hx, q.hy))) {}

    int row(int j) const { return s.cylinder ? ((j % ny) + ny) % ny : j; }
    bool inside(int i, int j) const { return i >= 0 && i < nx && (s.cylinder || (j >= 0 && j < ny)); }
    size_t at(int i, int j) const { return size_t(row(j)) * size_t(nx) + size_t(i); }
    float z(int i, int j) const { return s.z[at(i, j)]; }
    // (i, j) ile yanındaki nokta arasında uçurum mu var, yoksa birkaç noktaya yayılan dik bir yüzey mi? İkincisinde yüzey
    // olduğu gibi çizilir: gölge yönü eğimden gelir, noktalar kaydırılmaz
    bool cliff(int i, int j, int di, int dj) const {
        if (!inside(i + di, j + dj)) return false;
        const float a = z(i, j), b = z(i + di, j + dj), d = std::abs(b - a), h = float(di ? s.hx : s.hy);
        if (d <= kJump * h) return false;
        if (d > kSheer * h) return true;
        const float p = inside(i - di, j - dj) ? std::abs(a - z(i - di, j - dj)) : 0, q = inside(i + 2 * di, j + 2 * dj) ? std::abs(z(i + 2 * di, j + 2 * dj) - b) : 0;
        return std::max(p, q) < 0.15f * d;
    }
    int lastX(int b) const { return std::min(nx - 1, (b + 1) * B); }
    int lastY(int b) const { return std::min(s.cylinder ? ny : ny - 1, (b + 1) * B); }

    void colors() {
        const size_t n = size_t(nx) * size_t(ny);
        code.resize(n);
        for (size_t k = 0; k < n; ++k) {
            const QVector3D c = s.color(k);
            size_t p = k ? code[k - 1] : 0;  // komşu çoğunlukla aynı renktedir
            if (p >= palette.size() || (palette[p] - c).lengthSquared() > 4e-4f) {
                p = 0;
                while (p < palette.size() && (palette[p] - c).lengthSquared() > 4e-4f) ++p;
                if (p == palette.size()) {
                    if (palette.size() < 255) palette.push_back(c);
                    else p = 254;
                }
            }
            code[k] = static_cast<unsigned char>(p);
        }
    }

    // Duvar dibindeki ve üstündeki noktalar: çevredeki dolu / boş dağılımından kenarın yeri ve yönü
    void walls() {
        static const EdgeTable table;
        wallOf.assign(size_t(nx) * size_t(ny), -1);
        std::vector<char> fixed;  // çağıranın çizdiği hücrelerin köşeleri kaymaz
        if (!s.skip.empty()) {
            fixed.assign(wallOf.size(), 0);
            for (int j = 0; j + 1 < ny; ++j)
                for (int i = 0; i + 1 < nx; ++i)
                    if (s.skip[at(i, j)]) fixed[at(i, j)] = fixed[at(i + 1, j)] = fixed[at(i, j + 1)] = fixed[at(i + 1, j + 1)] = 1;
        }
        const int parts = std::max(1, std::min(64, ny / 8));
        std::vector<std::vector<std::pair<size_t, Wall>>> found(static_cast<size_t>(parts));
        parallelFor(parts, [&](int part) {
            for (int j = int(qint64(ny) * part / parts); j < int(qint64(ny) * (part + 1) / parts); ++j)
                for (int i = 1; i + 1 < nx; ++i) {
                    if (!s.cylinder && (j == 0 || j == ny - 1)) continue;
                    if (!fixed.empty() && fixed[at(i, j)]) continue;
                    const float zc = z(i, j);
                    float lo = zc, hi = zc;
                    bool steep = false;
                    for (int b = -1; b <= 1; ++b)
                        for (int a = -1; a <= 1; ++a) lo = std::min(lo, z(i + a, j + b)), hi = std::max(hi, z(i + a, j + b));
                    if (hi - lo <= jump) continue;
                    for (int b = -1; b <= 1; ++b) steep = steep || cliff(i, j + b, 1, 0) || cliff(i, j + b, -1, 0);
                    for (int a = -1; a <= 1; ++a) steep = steep || cliff(i + a, j, 0, 1) || cliff(i + a, j, 0, -1);
                    if (!steep) continue;
                    const float mid = (lo + hi) / 2;
                    double full = 0, sum = 0, gx = 0, gy = 0;
                    for (int b = -W; b <= W; ++b)
                        for (int a = -W; a <= W; ++a) {
                            const double w = 1 - std::hypot(double(a), double(b)) / kRad;
                            if (w <= 0 || !inside(i + a, j + b)) continue;
                            sum += w;
                            if (z(i + a, j + b) > mid) full += w, gx += a * w, gy += b * w;
                        }
                    const double g = std::hypot(gx, gy);
                    if (sum <= 0 || g < 0.12 * sum) continue;  // ince kaburga / tek nokta: yön belirsiz, yerinde kalır
                    gx /= g, gy /= g;
                    double d = table.distance(full / sum);
                    // yüksek nokta kenarın içinde, alçak nokta dışında: ikisi de kenara gelir, en çok bir buçuk hücre
                    if ((zc > mid) != (d > 0)) d = 0;
                    d = std::clamp(d, -1.5, 1.5);
                    found[size_t(part)].push_back({at(i, j), {float(-gx * d), float(-gy * d), float(-gx), float(-gy)}});
                }
        });
        for (auto &f : found)
            for (auto &w : f) {
                wallOf[w.first] = int(wall.size());
                wall.push_back(w.second);
            }
    }

    void blocks() {
        bx = (nx - 2) / B + 1;
        by = s.cylinder ? ny / B : (ny - 2) / B + 1;
        flat.assign(size_t(bx) * size_t(by), 0);
        std::vector<float> dev(flat.size(), 1e30f);  // bloğun köşelerden gerilen yüzeyden en büyük sapması
        parallelFor(by, [&](int q) {
            for (int p = 0; p < bx; ++p) {
                const int i0 = p * B, i1 = lastX(p), j0 = q * B, j1 = lastY(q);
                if (i1 - i0 < 2 || j1 - j0 < 2) continue;
                const unsigned char c = code[at(i0, j0)];
                const double a = z(i0, j0), b = z(i1, j0), d = z(i0, j1), e = z(i1, j1);
                double worst = 0;
                bool ok = true;
                for (int j = j0; ok && j <= j1; ++j)
                    for (int i = i0; i <= i1; ++i) {
                        if (code[at(i, j)] != c || (!s.skip.empty() && i < i1 && j < j1 && s.skip[at(i, j)])) {
                            ok = false;
                            break;
                        }
                        const double u = double(i - i0) / (i1 - i0), v = double(j - j0) / (j1 - j0);
                        worst = std::max(worst, std::abs(z(i, j) - ((a * (1 - u) + b * u) * (1 - v) + (d * (1 - u) + e * u) * v)));
                    }
                if (ok) dev[size_t(q) * size_t(bx) + size_t(p)] = float(worst);
            }
        });
        for (const double tol : {0.004, 0.015, 0.035, 0.07, 0.15}) {
            size_t count = 0;
            for (size_t k = 0; k < flat.size(); ++k) {
                flat[k] = dev[k] <= tol;
                count += flat[k] ? 8 : 2 * B * B;
            }
            reach = tol > 0.01 ? B / 2 : 1;
            if (count < s.maxTriangles) break;
        }
    }
    bool isFlat(int p, int q) const {
        if (s.cylinder) q = ((q % by) + by) % by;
        return p >= 0 && p < bx && q >= 0 && q < by && flat[size_t(q) * size_t(bx) + size_t(p)];
    }

    QVector3D pos(int i, int j) const {
        double x = i, y = j;
        const size_t k = at(i, j);
        if (const int w = wallOf[k]; w >= 0) x += wall[size_t(w)].dx, y += wall[size_t(w)].dy;
        if (!s.cylinder) return QVector3D(float(s.x0 + x * s.hx), float(s.y0 + y * s.hy), s.z[k]);
        const double th = 2 * kPi * y / ny, r = s.z[k];
        return QVector3D(float(s.x0 + x * s.hx), float(s.y0 + r * std::sin(th)), float(s.z0 + r * std::cos(th)));
    }
    // (gx, gy, gz): X, çevre (ya da Y) ve yüzeyden dışarı yönündeki bileşen
    QVector3D turned(double gx, double gy, double gz, int j) const {
        if (!s.cylinder) return QVector3D(float(gx), float(gy), float(gz)).normalized();
        const double th = 2 * kPi * row(j) / ny, sn = std::sin(th), cs = std::cos(th);
        return QVector3D(float(gx), float(gy * cs + gz * sn), float(-gy * sn + gz * cs)).normalized();
    }
    QVector3D normal(int i, int j, int step) const {
        const float zc = z(i, j);
        // İki yandan eğim; arada uçurum varsa o yan sayılmaz
        auto slope = [&](int di, int dj, double h) {
            double sum = 0;
            int n = 0;
            for (const int way : {1, -1}) {
                const int a = di * way, b = dj * way;
                if (cliff(i, j, a, b) || !inside(i + a, j + b)) continue;
                int st = step;
                while (st > 1 && (!inside(i + a * st, j + b * st) || std::abs(z(i + a * st, j + b * st) - zc) > jump)) st /= 2;
                sum += way * (z(i + a * st, j + b * st) - zc) / (h * st), ++n;
            }
            return n ? sum / n : 0.0;
        };
        const double hy = s.cylinder ? std::max(0.01, double(zc)) * 2 * kPi / ny : s.hy;
        return turned(-slope(1, 0, s.hx), -slope(0, 1, hy), 1, j);
    }

    struct Node {
        int i, j;
    };
    void add(Mesh &m, Node a, Node b, Node c, bool fan) const {
        const float za = z(a.i, a.j), zb = z(b.i, b.j), zc = z(c.i, c.j);
        if (za <= s.floor && zb <= s.floor && zc <= s.floor) return;
        Triangle t;
        t.v[0] = pos(a.i, a.j), t.v[1] = pos(b.i, b.j), t.v[2] = pos(c.i, c.j);
        const QVector3D f = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        if (f.lengthSquared() < 1e-14f) return;  // kenara oturan noktalar üst üste geldi
        t.normal = f.normalized();
        // Duvarın rengi dibinden: kesilen yüzeyin rengi kenar boyunca dalgalanmaz
        const Node low = za <= zb && za <= zc ? a : zb <= zc ? b : c;
        m.triangles.push_back(t);
        m.colors.push_back(palette[code[at(low.i, low.j)]]);
        bool side = false;
        if (std::max({za, zb, zc}) - std::min({za, zb, zc}) > jump)
            for (const auto &[p, q] : {std::pair<Node, Node>{a, b}, {b, c}, {c, a}})
                if (p.i == q.i || p.j == q.j) side = side || (std::abs(q.i - p.i) + std::abs(q.j - p.j) == 1 ? cliff(p.i, p.j, q.i - p.i, q.j - p.j) : true);
        for (const Node &n : {a, b, c}) {
            QVector3D v;
            if (side) {
                v = t.normal;
                if (const int w = wallOf[at(n.i, n.j)]; w >= 0) {
                    const QVector3D e = turned(wall[size_t(w)].nx, wall[size_t(w)].ny, 0, n.j);
                    if (QVector3D::dotProduct(e, t.normal) > 0.2f) v = e;
                }
            } else {
                v = normal(n.i, n.j, fan ? reach : 1);
            }
            m.vnormals.push_back(v);
        }
    }

    void blockRow(int q, Mesh &m) const {
        std::vector<Node> rim;
        const int j0 = q * B, j1 = lastY(q);
        for (int p = 0; p < bx; ++p) {
            const int i0 = p * B, i1 = lastX(p);
            if (isFlat(p, q)) {
                // Çevre noktaları yalnız iki yan da düzse atlanır: çatlak olmaz. Ortadan yelpaze
                rim.clear();
                const int sj0 = isFlat(p, q - 1) ? i1 - i0 : 1, si1 = isFlat(p + 1, q) ? j1 - j0 : 1, sj1 = isFlat(p, q + 1) ? i1 - i0 : 1, si0 = isFlat(p - 1, q) ? j1 - j0 : 1;
                for (int i = i0; i < i1; i += sj0) rim.push_back({i, j0});
                for (int j = j0; j < j1; j += si1) rim.push_back({i1, j});
                for (int i = i1; i > i0; i -= sj1) rim.push_back({i, j1});
                for (int j = j1; j > j0; j -= si0) rim.push_back({i0, j});
                const Node mid{(i0 + i1) / 2, (j0 + j1) / 2};
                for (size_t k = 0; k < rim.size(); ++k) add(m, mid, rim[k], rim[(k + 1) % rim.size()], true);
                continue;
            }
            for (int j = j0; j < j1; ++j)
                for (int i = i0; i < i1; ++i) {
                    if (!s.skip.empty() && s.skip[at(i, j)]) continue;
                    // Köşegen, yükseklik farkı az olan yönde: kenar testere dişi gibi kırılmaz
                    if (std::abs(z(i, j) - z(i + 1, j + 1)) <= std::abs(z(i + 1, j) - z(i, j + 1))) {
                        add(m, {i, j}, {i + 1, j}, {i + 1, j + 1}, false);
                        add(m, {i, j}, {i + 1, j + 1}, {i, j + 1}, false);
                    } else {
                        add(m, {i, j}, {i + 1, j}, {i, j + 1}, false);
                        add(m, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}, false);
                    }
                }
        }
    }
};
}  // namespace

Mesh SimSurface::build() const {
    Mesh out;
    if (nx < 3 || ny < 3 || !z || !color) return out;
    Builder b(*this);
    QElapsedTimer clock;
    clock.start();
    b.colors();
    b.walls();
    b.blocks();
    std::vector<Mesh> part(static_cast<size_t>(b.by));
    parallelFor(b.by, [&](int q) { b.blockRow(q, part[size_t(q)]); });
    size_t n = 0;
    std::vector<size_t> from;
    for (const Mesh &m : part) from.push_back(n), n += m.triangles.size();
    out.triangles.resize(n);
    out.colors.resize(n);
    out.vnormals.resize(n * 3);
    parallelFor(b.by, [&](int q) {
        const Mesh &m = part[size_t(q)];
        std::copy(m.triangles.begin(), m.triangles.end(), out.triangles.begin() + std::ptrdiff_t(from[size_t(q)]));
        std::copy(m.colors.begin(), m.colors.end(), out.colors.begin() + std::ptrdiff_t(from[size_t(q)]));
        std::copy(m.vnormals.begin(), m.vnormals.end(), out.vnormals.begin() + std::ptrdiff_t(from[size_t(q)] * 3));
    });
    if (qEnvironmentVariableIsSet("FURCAM_SIMLOG")) std::fprintf(stderr, "sim yüzeyi: %d x %d, %zu üçgen, %lld ms\n", nx, ny, n, static_cast<long long>(clock.elapsed()));
    return out;
}
