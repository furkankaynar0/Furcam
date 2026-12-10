#include "PathFit.h"

#include <algorithm>
#include <cmath>

namespace {

struct P3 {
    double x, y, z;
};

constexpr double kPi = 3.14159265358979323846;

// a..b doğrusu, aradaki tüm noktaları tolerans içinde ve geri dönmeden kapsıyor mu?
bool lineFits(const std::vector<P3> &P, int i, int j, double tol) {
    const P3 &a = P[i], &b = P[j];
    const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
    const double L2 = dx * dx + dy * dy + dz * dz;
    if (L2 < 1e-12) {
        for (int k = i + 1; k < j; ++k)
            if (std::hypot(P[k].x - a.x, std::hypot(P[k].y - a.y, P[k].z - a.z)) > tol) return false;
        return true;
    }
    const double L = std::sqrt(L2);
    double prevT = 0;
    for (int k = i + 1; k < j; ++k) {
        const double px = P[k].x - a.x, py = P[k].y - a.y, pz = P[k].z - a.z;
        const double t = (px * dx + py * dy + pz * dz) / L2;
        if (t < -tol / L || t > 1 + tol / L) return false;
        if (t < prevT - tol / L) return false;  // yön değiştirme (geri dönüş) birleştirilmez
        prevT = std::max(prevT, t);
        const double tc = std::clamp(t, 0.0, 1.0);
        const double ex = px - tc * dx, ey = py - tc * dy, ez = pz - tc * dz;
        if (ex * ex + ey * ey + ez * ez > tol * tol) return false;
    }
    return true;
}

struct Arc {
    double cx, cy, r;
    bool ccw;
};

// i..j noktaları XY'de tek bir yaya (Z doğrusal → helis) tolerans içinde oturuyor mu?
bool arcFits(const std::vector<P3> &P, int i, int j, const FitOptions &opt, Arc *out) {
    const int m = (i + j) / 2;
    const P3 &a = P[i], &b = P[m], &c = P[j];
    const double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::abs(d) < 1e-9) return false;
    const double a2 = a.x * a.x + a.y * a.y, b2 = b.x * b.x + b.y * b.y, c2 = c.x * c.x + c.y * c.y;
    const double cx = (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d;
    const double cy = (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d;
    const double r = std::hypot(a.x - cx, a.y - cy);
    if (r < opt.minArcRadius || r > opt.maxArcRadius) return false;

    const double half = opt.tolerance * 0.5;  // yarısı nokta sapması, yarısı kiriş sehimi
    // Dönüş yönü: ilk adımın işareti
    int dir = 0;
    double sweep = 0;
    std::vector<double> acc(j - i + 1, 0.0);
    for (int k = i; k <= j; ++k) {
        if (std::abs(std::hypot(P[k].x - cx, P[k].y - cy) - r) > half) return false;
        if (k == i) continue;
        const double ux = P[k - 1].x - cx, uy = P[k - 1].y - cy, vx = P[k].x - cx, vy = P[k].y - cy;
        const double ang = std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
        const double chord = std::hypot(P[k].x - P[k - 1].x, P[k].y - P[k - 1].y);
        if (chord < 1e-9) {
            acc[k - i] = sweep;
            continue;
        }
        const int s = ang > 0 ? 1 : -1;
        if (dir == 0) dir = s;
        if (s != dir) return false;
        if (std::abs(ang) > kPi / 2) return false;  // seyrek noktalar: yay tahmini güvenilmez
        // Kiriş sehimi
        const double hc = chord / 2;
        if (hc >= r) return false;
        if (r - std::sqrt(r * r - hc * hc) > half) return false;
        sweep += std::abs(ang);
        acc[k - i] = sweep;
    }
    if (dir == 0 || sweep < 1e-6 || sweep > 2 * kPi - 0.05) return false;
    // Z, açı ile doğrusal değişmeli (Z sabit ya da helis)
    const double z0 = P[i].z, dzTot = P[j].z - z0;
    for (int k = i + 1; k < j; ++k)
        if (std::abs(P[k].z - (z0 + dzTot * acc[k - i] / sweep)) > opt.tolerance) return false;
    // Yay, tüm noktaları kapsıyor ama düz bir çizgiden ayırt edilemiyorsa doğru tercih edilir
    out->cx = cx;
    out->cy = cy;
    out->r = r;
    out->ccw = dir > 0;
    return true;
}

}  // namespace

std::vector<FitSegment> fitPath(const QVector3D &start, const std::vector<QVector3D> &pts, const FitOptions &opt) {
    std::vector<FitSegment> out;
    if (pts.empty()) return out;
    // Çakışık ardışık noktaları at
    std::vector<P3> P;
    P.reserve(pts.size() + 1);
    P.push_back({start.x(), start.y(), start.z()});
    for (const QVector3D &q : pts) {
        const P3 p{q.x(), q.y(), q.z()};
        const P3 &l = P.back();
        if (std::abs(p.x - l.x) < 1e-6 && std::abs(p.y - l.y) < 1e-6 && std::abs(p.z - l.z) < 1e-6) continue;
        P.push_back(p);
    }
    const int n = static_cast<int>(P.size());
    const double tol = std::max(opt.tolerance, 1e-6);
    const int cap = std::max(2, opt.maxPointsPerSegment);

    int i = 0;
    while (i < n - 1) {
        // En uzun doğru
        int jL = i + 1;
        for (int j = i + 2; j < n && j - i <= cap; ++j) {
            if (!lineFits(P, i, j, tol)) break;
            jL = j;
        }
        // En uzun yay (en az 4 nokta); birkaç başarısız denemeye kadar ilerle
        int jA = -1;
        Arc best{};
        if (opt.arcs && i + 3 < n) {
            int fails = 0;
            for (int j = i + 3; j < n && j - i <= cap; ++j) {
                Arc a;
                if (arcFits(P, i, j, opt, &a)) {
                    jA = j;
                    best = a;
                    fails = 0;
                } else if (++fails > 3) {
                    break;
                }
            }
        }
        FitSegment s;
        if (jA > jL) {
            s.kind = best.ccw ? FitSegment::ArcCCW : FitSegment::ArcCW;
            s.end = QVector3D(P[jA].x, P[jA].y, P[jA].z);
            s.center = QVector3D(best.cx, best.cy, P[i].z);
            i = jA;
        } else {
            s.kind = FitSegment::Line;
            s.end = QVector3D(P[jL].x, P[jL].y, P[jL].z);
            i = jL;
        }
        out.push_back(s);
    }
    return out;
}
