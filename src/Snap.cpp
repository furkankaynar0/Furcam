#include "Snap.h"

#include <QHash>
#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace {
constexpr double kPi = 3.14159265358979323846;
}

QString snapKindName(SnapPoint::Kind k) {
    switch (k) {
    case SnapPoint::End: return QStringLiteral("Uç");
    case SnapPoint::Mid: return QStringLiteral("Orta");
    case SnapPoint::Center: return QStringLiteral("Merkez");
    case SnapPoint::Quadrant: return QStringLiteral("Çeyrek");
    }
    return {};
}

namespace {
struct Key {
    qint64 x, y, z;
    bool operator==(const Key &o) const { return x == o.x && y == o.y && z == o.z; }
};
struct KeyHash {
    size_t operator()(const Key &k) const { return size_t(k.x * 73856093LL ^ k.y * 19349663LL ^ k.z * 83492791LL); }
};
Key keyOf(const QVector3D &p) { return {qint64(std::llround(p.x() * 1000)), qint64(std::llround(p.y() * 1000)), qint64(std::llround(p.z() * 1000))}; }
}  // namespace

std::vector<SnapPoint> snapCandidates(const Mesh *mesh, const Drawing2D *drawing, double drawingZ, const std::vector<Feature> *features,
                                      double sharpDeg, size_t maxPoints) {
    std::vector<SnapPoint> out;
    std::unordered_map<Key, int, KeyHash> seen;
    auto add = [&](const QVector3D &p, SnapPoint::Kind k) {
        if (out.size() >= maxPoints) return;
        const Key key = keyOf(p);
        if (seen.count(key)) return;
        seen.emplace(key, int(out.size()));
        out.push_back({p, k});
    };
    // Unsurlar: delik merkezleri (ağız ve dip), cep / ada sınır köşeleri
    if (features)
        for (const Feature &f : *features) {
            if (f.type == Feature::Hole) {
                add(QVector3D(float(f.center.x()), float(f.center.y()), float(f.topZ)), SnapPoint::Center);
                add(QVector3D(float(f.center.x()), float(f.center.y()), float(f.bottomZ)), SnapPoint::Center);
                const double r = f.diameter / 2;
                for (int q = 0; q < 4; ++q)
                    add(QVector3D(float(f.center.x() + r * std::cos(q * kPi / 2)), float(f.center.y() + r * std::sin(q * kPi / 2)), float(f.topZ)),
                        SnapPoint::Quadrant);
            }
        }
    // Çizim
    if (drawing)
        for (const Polyline2D &pl : drawing->items) {
            const float z = float(drawingZ);
            if (pl.isCircle) {
                add(QVector3D(float(pl.center.x()), float(pl.center.y()), z), SnapPoint::Center);
                const double r = pl.diameter / 2;
                for (int q = 0; q < 4; ++q)
                    add(QVector3D(float(pl.center.x() + r * std::cos(q * kPi / 2)), float(pl.center.y() + r * std::sin(q * kPi / 2)), z), SnapPoint::Quadrant);
                continue;
            }
            const size_t n = pl.pts.size();
            if (n == 0) continue;
            // Yaylar kısa parçalara bölündüğünden yalnız köşeler (yön değişimi büyük) ve uzun parçaların ortası alınır
            for (size_t i = 0; i < n; ++i) {
                const bool endPt = !pl.closed && (i == 0 || i + 1 == n);
                bool corner = endPt;
                if (!corner) {
                    const QPointF a = pl.pts[(i + n - 1) % n], b = pl.pts[i], c = pl.pts[(i + 1) % n];
                    const QPointF u = b - a, v = c - b;
                    const double lu = std::hypot(u.x(), u.y()), lv = std::hypot(v.x(), v.y());
                    if (lu > 1e-9 && lv > 1e-9) {
                        const double cosA = (u.x() * v.x() + u.y() * v.y()) / (lu * lv);
                        corner = cosA < std::cos(20.0 * kPi / 180.0);
                    }
                }
                if (corner) add(QVector3D(float(pl.pts[i].x()), float(pl.pts[i].y()), z), SnapPoint::End);
                if (i + 1 < n || pl.closed) {
                    const QPointF a = pl.pts[i], b = pl.pts[(i + 1) % n];
                    if (std::hypot(b.x() - a.x(), b.y() - a.y()) > 2.0)
                        add(QVector3D(float((a.x() + b.x()) / 2), float((a.y() + b.y()) / 2), z), SnapPoint::Mid);
                }
            }
        }
    // Model: keskin kenarlar (iki yüz arasındaki açı büyük ya da açık kenar)
    if (mesh && !mesh->triangles.empty()) {
        struct Edge {
            int tri = -1, tri2 = -1;
            QVector3D a, b;
        };
        std::unordered_map<Key, int, KeyHash> vid;
        std::vector<QVector3D> verts;
        auto idOf = [&](const QVector3D &p) {
            const Key k = keyOf(p);
            auto it = vid.find(k);
            if (it != vid.end()) return it->second;
            vid.emplace(k, int(verts.size()));
            verts.push_back(p);
            return int(verts.size()) - 1;
        };
        std::unordered_map<qint64, Edge> edges;
        edges.reserve(mesh->triangles.size() * 2);
        for (int t = 0; t < int(mesh->triangles.size()); ++t) {
            const Triangle &tr = mesh->triangles[size_t(t)];
            int ids[3];
            for (int k = 0; k < 3; ++k) ids[k] = idOf(tr.v[k]);
            for (int k = 0; k < 3; ++k) {
                int i = ids[k], j = ids[(k + 1) % 3];
                if (i == j) continue;
                if (i > j) std::swap(i, j);
                const qint64 key = (qint64(i) << 32) | qint64(j);
                Edge &e = edges[key];
                if (e.tri < 0) e.tri = t, e.a = verts[size_t(i)], e.b = verts[size_t(j)];
                else e.tri2 = t;
            }
        }
        const float cosSharp = float(std::cos(sharpDeg * kPi / 180.0));
        for (const auto &kv : edges) {
            const Edge &e = kv.second;
            bool sharp = e.tri2 < 0;
            if (!sharp) {
                const QVector3D n1 = mesh->triangles[size_t(e.tri)].normal, n2 = mesh->triangles[size_t(e.tri2)].normal;
                sharp = QVector3D::dotProduct(n1, n2) < cosSharp;
            }
            if (!sharp) continue;
            add(e.a, SnapPoint::End);
            add(e.b, SnapPoint::End);
            if ((e.b - e.a).length() > 2.0f) add((e.a + e.b) * 0.5f, SnapPoint::Mid);
        }
    }
    return out;
}

int featureAtPoint(const std::vector<Feature> &features, const QVector3D &p) {
    int best = -1;
    double bestArea = 1e30;
    const QPointF xy(p.x(), p.y());
    for (size_t k = 0; k < features.size(); ++k) {
        const Feature &f = features[k];
        const double tol = 0.3;
        if (p.z() > f.topZ + tol || p.z() < f.bottomZ - tol) continue;
        if (f.type == Feature::Flat && std::abs(p.z() - f.topZ) > tol) continue;
        if (!f.contains(xy) && !(f.type != Feature::Flat && regionContains({f.boundary}, xy))) continue;
        if (f.area < bestArea) bestArea = f.area, best = int(k);
    }
    if (best >= 0) return best;
    // Duvar üzerindeki noktalar sınırın hemen dışında kalabilir
    for (size_t k = 0; k < features.size(); ++k) {
        const Feature &f = features[k];
        if (f.type == Feature::Flat || p.z() > f.topZ + 0.3 || p.z() < f.bottomZ - 0.3 || f.boundary.empty()) continue;
        double dmin = 1e30;
        const auto &b = f.boundary;
        for (size_t i = 0, j = b.size() - 1; i < b.size(); j = i++) {
            const QPointF a = b[j], c = b[i], d = c - a;
            const double L2 = d.x() * d.x() + d.y() * d.y();
            const double t = L2 > 0 ? std::clamp(((xy.x() - a.x()) * d.x() + (xy.y() - a.y()) * d.y()) / L2, 0.0, 1.0) : 0.0;
            dmin = std::min(dmin, std::hypot(xy.x() - a.x() - t * d.x(), xy.y() - a.y() - t * d.y()));
        }
        if (dmin < 0.8 && f.area < bestArea) bestArea = f.area, best = int(k);
    }
    return best;
}
