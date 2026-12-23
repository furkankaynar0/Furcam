#include "DraftCheck.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace draft {
namespace {
Vec3 vec(const QVector3D &p) { return {p.x(), p.y(), p.z()}; }
Vec3 unit(const Vec3 &a) {
    const double l = a.length();
    return l > 0 ? a * (1 / l) : Vec3{0, 0, 1};
}
constexpr double kGap = 0.01;     // ışın yüzeyin bu kadar önünden başlar
constexpr double kZero = 0.05;    // bundan küçük eğim dik sayılır (derece)
}  // namespace

Columns::Columns(const Mesh &mesh, const Vec3 &dir) {
    m_w = unit(dir);
    m_u = unit((std::abs(m_w.z) > 0.9 ? Vec3{1, 0, 0} : Vec3{0, 0, 1}).cross(m_w));
    m_v = m_w.cross(m_u);
    double u1 = -1e300, v1 = -1e300;
    m_u0 = m_v0 = 1e300;
    m_tri.reserve(mesh.triangles.size());
    for (const Triangle &t : mesh.triangles) {
        Tri k;
        for (int i = 0; i < 3; ++i) {
            const Vec3 p = vec(t.v[i]);
            k.u[i] = p.dot(m_u), k.v[i] = p.dot(m_v), k.w[i] = p.dot(m_w);
            m_u0 = std::min(m_u0, k.u[i]), u1 = std::max(u1, k.u[i]);
            m_v0 = std::min(m_v0, k.v[i]), v1 = std::max(v1, k.v[i]);
        }
        k.det = (k.u[1] - k.u[0]) * (k.v[2] - k.v[0]) - (k.u[2] - k.u[0]) * (k.v[1] - k.v[0]);
        if (std::abs(k.det) > 1e-10) m_tri.push_back(k);   // ışına paralel üçgen engel değildir
    }
    if (m_tri.empty()) return;
    const double n = std::clamp(std::sqrt(double(m_tri.size())), 8.0, 400.0);
    m_step = std::max({(u1 - m_u0) / n, (v1 - m_v0) / n, 1e-6});
    m_nu = int((u1 - m_u0) / m_step) + 1;
    m_nv = int((v1 - m_v0) / m_step) + 1;
    m_cell.resize(size_t(m_nu) * size_t(m_nv));
    for (size_t i = 0; i < m_tri.size(); ++i) {
        const Tri &k = m_tri[i];
        const auto [ua, ub] = std::minmax({k.u[0], k.u[1], k.u[2]});
        const auto [va, vb] = std::minmax({k.v[0], k.v[1], k.v[2]});
        for (int a = std::max(0, int((ua - m_u0) / m_step - 1e-6)); a <= std::min(m_nu - 1, int((ub - m_u0) / m_step + 1e-6)); ++a)
            for (int b = std::max(0, int((va - m_v0) / m_step - 1e-6)); b <= std::min(m_nv - 1, int((vb - m_v0) / m_step + 1e-6)); ++b) m_cell[size_t(a) * size_t(m_nv) + size_t(b)].push_back(int(i));
    }
}

bool Columns::blocked(const Vec3 &p, int side) const {
    const double u = p.dot(m_u), v = p.dot(m_v), w = p.dot(m_w);
    const int a = int(std::floor((u - m_u0) / m_step)), b = int(std::floor((v - m_v0) / m_step));
    if (m_cell.empty() || a < 0 || b < 0 || a >= m_nu || b >= m_nv) return false;
    for (int i : m_cell[size_t(a) * size_t(m_nv) + size_t(b)]) {
        const Tri &k = m_tri[size_t(i)];
        const double s = ((u - k.u[0]) * (k.v[2] - k.v[0]) - (k.u[2] - k.u[0]) * (v - k.v[0])) / k.det;
        const double t = ((k.u[1] - k.u[0]) * (v - k.v[0]) - (u - k.u[0]) * (k.v[1] - k.v[0])) / k.det;
        if (s < -1e-7 || t < -1e-7 || s + t > 1 + 1e-7) continue;
        if ((k.w[0] + s * (k.w[1] - k.w[0]) + t * (k.w[2] - k.w[0]) - w) * side > 1e-5) return true;
    }
    return false;
}

QVector3D color(Kind k) {
    static const QVector3D c[KindCount] = {{0.86f, 0.16f, 0.16f}, {0.96f, 0.56f, 0.12f}, {0.97f, 0.82f, 0.28f}, {0.36f, 0.72f, 0.44f}, {0.36f, 0.60f, 0.88f}};
    return c[k];
}

Result analyse(const Mesh &in, const Vec3 &dir, double minAngle) {
    Result r;
    const Vec3 d = unit(dir);
    const Columns col(in, d);
    const Bounds bb = in.bounds();
    const double fine = std::max(0.02, double(bb.size().length()) / 260);
    const bool smooth = in.vnormals.size() == in.triangles.size() * 3;
    int nf = 0;
    for (const Triangle &t : in.triangles) nf = std::max(nf, t.face + 1);
    r.faces.resize(size_t(nf));
    using P3 = std::array<Vec3, 3>;
    for (size_t i = 0; i < in.triangles.size(); ++i) {
        const Triangle &t = in.triangles[i];
        const Vec3 n = unit(vec(t.normal));
        const auto kindAt = [&](const P3 &p, const P3 &nn, double a, double b, double c) {
            const Vec3 q = p[0] * a + p[1] * b + p[2] * c + n * kGap;
            const double an = std::asin(std::clamp(unit(nn[0] * a + nn[1] * b + nn[2] * c).dot(d), -1.0, 1.0)) * 180 / M_PI;
            const bool under = col.blocked(q, 1) && col.blocked(q, -1);
            if (t.face >= 0) {
                Result::Face &f = r.faces[size_t(t.face)];
                f.lo = std::min(f.lo, an), f.hi = std::max(f.hi, an);
                f.undercut = f.undercut || under;
            }
            return under ? Undercut : std::abs(an) < kZero ? Zero : std::abs(an) < minAngle - 1e-3 ? Low : an > 0 ? Up : Down;
        };
        const std::function<void(const P3 &, const P3 &, int)> put = [&](const P3 &p, const P3 &nn, int depth) {
            const Kind k = kindAt(p, nn, 1 / 3.0, 1 / 3.0, 1 / 3.0);
            const double e = std::max({(p[1] - p[0]).length(), (p[2] - p[1]).length(), (p[0] - p[2]).length()});
            // Büyük üçgende engel yalnız bir köşede ya da ortada olabilir: iki kademe hep bakılır
            bool split = false;
            if (e > fine && depth < 9 && r.mesh.triangles.size() < 700000) {
                static const double s[6][3] = {{.94, .03, .03}, {.03, .94, .03}, {.03, .03, .94}, {.49, .49, .02}, {.02, .49, .49}, {.49, .02, .49}};
                for (const auto &q : s)
                    if ((split = kindAt(p, nn, q[0], q[1], q[2]) != k)) break;
                split = split || (e > fine * 16);
            }
            if (split) {
                const P3 m{(p[0] + p[1]) * 0.5, (p[1] + p[2]) * 0.5, (p[2] + p[0]) * 0.5};
                const P3 q{unit(nn[0] + nn[1]), unit(nn[1] + nn[2]), unit(nn[2] + nn[0])};
                put({p[0], m[0], m[2]}, {nn[0], q[0], q[2]}, depth + 1);
                put({m[0], p[1], m[1]}, {q[0], nn[1], q[1]}, depth + 1);
                put({m[2], m[1], p[2]}, {q[2], q[1], nn[2]}, depth + 1);
                put(m, q, depth + 1);
                return;
            }
            Triangle o = t;
            for (int c = 0; c < 3; ++c) {
                o.v[c] = p[size_t(c)].q();
                r.mesh.vnormals.push_back(nn[size_t(c)].q());
            }
            r.mesh.triangles.push_back(o);
            r.mesh.colors.push_back(color(k));
            r.area[k] += (p[1] - p[0]).cross(p[2] - p[0]).length() / 2;
        };
        P3 nn{n, n, n};
        if (smooth)
            for (size_t c = 0; c < 3; ++c) nn[c] = unit(vec(in.vnormals[i * 3 + c]));
        put({vec(t.v[0]), vec(t.v[1]), vec(t.v[2])}, nn, 0);
    }
    r.mesh.name = in.name;
    return r;
}
}  // namespace draft
