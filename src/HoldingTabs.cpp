#include "HoldingTabs.h"

#include <algorithm>
#include <cmath>

namespace tabs {
namespace {

double dist(const QPointF &a, const QPointF &b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

// a -> b parçasının köprü dikdörtgeni içinde kalan aralığı [t0, t1]
bool clip(const Toolpath::Tab &t, const QVector3D &a, const QVector3D &b, double &t0, double &t1) {
    t0 = 0, t1 = 1;
    const QPointF n(-t.dir.y(), t.dir.x()), pa = QPointF(a.x(), a.y()) - t.c, pb = QPointF(b.x(), b.y()) - t.c;
    const std::pair<QPointF, double> axes[] = {{t.dir, t.half}, {n, t.reach}};
    for (const auto &[ax, lim] : axes) {
        const double u = QPointF::dotProduct(pa, ax), v = QPointF::dotProduct(pb, ax) - u;
        if (std::abs(v) < 1e-9) {
            if (std::abs(u) > lim) return false;
            continue;
        }
        double s0 = (-lim - u) / v, s1 = (lim - u) / v;
        if (s0 > s1) std::swap(s0, s1);
        t0 = std::max(t0, s0), t1 = std::min(t1, s1);
    }
    return t1 >= t0;
}

}  // namespace

std::vector<Toolpath::Tab> place(const std::vector<QPointF> &ring, bool closed, int count, double width, double toolR, double reach, double top) {
    std::vector<Toolpath::Tab> out;
    if (ring.size() < 2 || count < 1) return out;
    std::vector<QPointF> p = ring;
    if (closed && dist(p.front(), p.back()) > 1e-6) p.push_back(p.front());
    std::vector<double> s(p.size(), 0);
    for (size_t i = 1; i < p.size(); ++i) s[i] = s[i - 1] + dist(p[i - 1], p[i]);
    const double L = s.back(), half = width / 2 + toolR;
    // Köprüler birbirine ve giriş noktasına (yolun başı) değmesin
    const int n = std::min(count, int(std::floor(L / (2 * half + 2))));
    if (n < 1) return out;
    auto at = [&](double q) {
        q = std::clamp(q, 0.0, L);
        const size_t i = std::clamp<size_t>(size_t(std::upper_bound(s.begin(), s.end(), q) - s.begin()), 1, p.size() - 1);
        const double d = s[i] - s[i - 1];
        return d < 1e-12 ? p[i] : p[i - 1] + (p[i] - p[i - 1]) * ((q - s[i - 1]) / d);
    };
    const double pitch = L / n, slack = std::max(0.0, (pitch - 2 * half - 2) / 2);
    for (int k = 0; k < n; ++k) {
        const double mid = pitch * (k + 0.5);
        double best = -1, bs = mid;
        for (int j = 0; j <= 40; ++j) {
            const double off = slack * (j % 2 ? -1 : 1) * ((j + 1) / 2) / 20.0, q = mid + off;  // ortadan dışa doğru
            const double straight = dist(at(q - half), at(q + half)) / (2 * half);
            if (straight > best + 1e-3) best = straight, bs = q;
        }
        const QPointF a = at(bs - half), b = at(bs + half);
        const double d = dist(a, b);
        if (d < 1e-6) continue;
        const QPointF c = at(bs), dir = (b - a) / d;
        // Kavisli kenarda kiriş yayın içinde kalır: yana erişim o kadar artar
        const double sag = std::abs(QPointF::dotProduct(a - c, QPointF(-dir.y(), dir.x())));
        out.push_back({c, dir, half, reach + sag, top});
    }
    return out;
}

int apply(Toolpath &path) {
    if (path.tabs.empty() || path.moves.empty()) return 0;
    std::vector<Move> out;
    out.reserve(path.moves.size() + 64);
    std::vector<char> hit(path.tabs.size(), 0);
    auto put = [&](Move m, Move::Type t, const QVector3D &q) {
        if (!out.empty() && (out.back().p - q).length() < 1e-4f) return;
        m.type = t;
        m.p = q;
        out.push_back(m);
    };
    for (size_t i = 0; i < path.moves.size(); ++i) {
        const Move &m = path.moves[i];
        const QVector3D b = m.p, a = i ? path.moves[i - 1].p : b;
        // Hızlı ve dik inişler köprüye değmez: köprünün üstünde kalır
        if (i == 0 || m.type == Move::Rapid || std::hypot(b.x() - a.x(), b.y() - a.y()) < 1e-6f) {
            QVector3D q = b;
            for (size_t k = 0; k < path.tabs.size(); ++k) {
                const Toolpath::Tab &t = path.tabs[k];
                double t0, t1;
                const double z = t.top + (m.type == Move::Rapid ? 0.5 : 0.0);
                if (q.z() < z && clip(t, b, b, t0, t1)) {
                    q.setZ(float(z));
                    hit[k] = 1;
                }
            }
            put(m, m.type, q);
            continue;
        }
        // Köprü sınırlarında böl
        std::vector<double> cuts{0, 1};
        for (const Toolpath::Tab &t : path.tabs) {
            double t0, t1;
            if (std::min(a.z(), b.z()) >= t.top - 1e-6 || !clip(t, a, b, t0, t1)) continue;
            cuts.push_back(t0), cuts.push_back(t1);
            if (std::abs(b.z() - a.z()) > 1e-6f)  // rampa: köprü üstüne indiği nokta
                if (const double tz = (t.top - a.z()) / (b.z() - a.z()); tz > t0 && tz < t1) cuts.push_back(tz);
        }
        std::sort(cuts.begin(), cuts.end());
        for (size_t c = 1; c < cuts.size(); ++c) {
            if (cuts[c] - cuts[c - 1] < 1e-9) continue;
            QVector3D q0 = a + (b - a) * float(cuts[c - 1]), q1 = a + (b - a) * float(cuts[c]);
            const QVector3D mid = (q0 + q1) / 2;
            for (size_t k = 0; k < path.tabs.size(); ++k) {
                const Toolpath::Tab &t = path.tabs[k];
                double t0, t1;
                if (mid.z() >= t.top - 1e-6 || !clip(t, mid, mid, t0, t1)) continue;
                q0.setZ(std::max(q0.z(), float(t.top)));
                q1.setZ(std::max(q1.z(), float(t.top)));
                hit[k] = 1;
            }
            if (!out.empty() && std::abs(out.back().p.z() - q0.z()) > 1e-4f) put(m, q0.z() > out.back().p.z() ? Move::Feed : Move::Plunge, q0);
            put(m, m.type, q1);
        }
    }
    path.moves = std::move(out);
    return int(std::count(hit.begin(), hit.end(), 1));
}

}  // namespace tabs
