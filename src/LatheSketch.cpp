#include "LatheSketch.h"

#include <QJsonArray>
#include <algorithm>
#include <cmath>

namespace lathe {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kChord = 0.002;

double dist(const QPointF &a, const QPointF &b) { return std::hypot(b.x() - a.x(), b.y() - a.y()); }

// a'dan b'ye R yarıçaplı kısa yay; bulge: malzeme dışa bombeli (merkez eksen tarafında)
bool arcTo(std::vector<QPointF> &out, const QPointF &a, const QPointF &b, double R, bool bulge) {
    const double c = dist(a, b);
    if (c < 1e-9 || R < c / 2 - 1e-6) return false;
    const double h = std::sqrt(std::max(0.0, R * R - c * c / 4));
    const QPointF mid = (a + b) / 2, n((b.y() - a.y()) / c, -(b.x() - a.x()) / c);  // kirişe dik
    // iki merkezden eksene yakın olan (dik kirişte aynaya yakın olan) dışa bombeli yayındır
    QPointF c1 = mid + n * h, c2 = mid - n * h;
    const bool firstLow = std::abs(c1.y() - c2.y()) > 1e-9 ? c1.y() < c2.y() : c1.x() < c2.x();
    const QPointF ctr = firstLow == bulge ? c1 : c2;
    double a0 = std::atan2(a.y() - ctr.y(), a.x() - ctr.x()), a1 = std::atan2(b.y() - ctr.y(), b.x() - ctr.x());
    double d = a1 - a0;
    while (d > kPi) d -= 2 * kPi;
    while (d < -kPi) d += 2 * kPi;
    const int k = std::clamp(int(std::ceil(std::abs(d) / (2 * std::acos(std::max(0.0, 1 - kChord / R))))), 2, 400);
    for (int i = 1; i < k; ++i) out.emplace_back(ctr.x() + R * std::cos(a0 + d * i / k), ctr.y() + R * std::sin(a0 + d * i / k));
    out.push_back(b);
    return true;
}

QJsonArray write(const std::vector<SketchPoint> &v) {
    QJsonArray a;
    for (const SketchPoint &p : v) a.append(QJsonObject{{"dia", p.dia}, {"z", p.z}, {"arc", p.arc}, {"arcR", p.arcR}, {"corner", p.corner}, {"size", p.size}});
    return a;
}
std::vector<SketchPoint> read(const QJsonArray &a) {
    std::vector<SketchPoint> v;
    for (const QJsonValue &x : a) {
        const QJsonObject o = x.toObject();
        SketchPoint p;
        p.dia = o.value("dia").toDouble(p.dia); p.z = o.value("z").toDouble(p.z);
        p.arc = std::clamp(o.value("arc").toInt(), 0, 2); p.arcR = o.value("arcR").toDouble(p.arcR);
        p.corner = std::clamp(o.value("corner").toInt(), 0, 2); p.size = o.value("size").toDouble(p.size);
        v.push_back(p);
    }
    return v;
}
}  // namespace

QJsonObject LatheSketch::toJson() const { return {{"outer", write(outer)}, {"inner", write(inner)}}; }
void LatheSketch::fromJson(const QJsonObject &o) {
    outer = read(o.value("outer").toArray());
    inner = read(o.value("inner").toArray());
}

std::vector<QPointF> sketchChain(const LatheSketch &s, bool inner, SketchError *err) {
    const std::vector<SketchPoint> &v = inner ? s.inner : s.outer;
    auto fail = [&](int row, const QString &t) {
        if (err) *err = {t, inner, row};
        return std::vector<QPointF>();
    };
    const int n = int(v.size());
    if (n < 2) return fail(-1, inner ? QStringLiteral("Delik için en az iki nokta gerekir") : QStringLiteral("Dış profil için en az iki nokta gerekir"));
    const double zEnd = s.outer.empty() ? v.back().z : s.outer.back().z;
    for (int i = 0; i < n; ++i) {
        if (v[size_t(i)].dia < 0) return fail(i, QStringLiteral("Çap eksi olamaz"));
        if (i && v[size_t(i)].z > v[size_t(i - 1)].z + 1e-9) return fail(i, QStringLiteral("Z geri gidiyor: noktalar alından aynaya doğru sıralanmalı"));
        if (i && std::abs(v[size_t(i)].z - v[size_t(i - 1)].z) < 1e-9 && std::abs(v[size_t(i)].dia - v[size_t(i - 1)].dia) < 1e-9)
            return fail(i, QStringLiteral("Bu nokta bir öncekiyle aynı"));
    }
    auto at = [&](int i) { return QPointF(v[size_t(i)].z, v[size_t(i)].dia / 2); };
    // Uçlardaki köşeler alın yüzleriyle kırılır: önceki / sonraki nokta alın boyunca
    const bool blind = inner && v.back().z > zEnd + 1e-6;
    auto before = [&](int i) { return i > 0 ? at(i - 1) : QPointF(at(0).x(), inner ? 1e6 : -1e6); };
    auto after = [&](int i) { return i + 1 < n ? at(i + 1) : QPointF(at(n - 1).x(), inner && !blind ? 1e6 : -1e6); };
    std::vector<double> cut(size_t(n), 0.0);  // köşenin iki yandan yediği boy
    std::vector<std::vector<QPointF>> corner(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const SketchPoint &p = v[size_t(i)];
        const QPointF c = at(i), a = before(i), b = after(i);
        if (p.corner == 0 || p.size < 1e-6) { corner[size_t(i)] = {c}; continue; }
        if ((i > 0 && p.arc) || (i + 1 < n && v[size_t(i + 1)].arc)) return fail(i, QStringLiteral("Pah ve radyus yalnız iki doğru arasında olur, yayın ucunda olmaz"));
        const double la = dist(c, a), lb = dist(c, b);
        const QPointF ua = (a - c) / la, ub = (b - c) / lb;
        const double ang = std::acos(std::clamp(ua.x() * ub.x() + ua.y() * ub.y(), -1.0, 1.0));
        if (ang > kPi - 1e-4) return fail(i, QStringLiteral("Burada köşe yok, pah / radyus verilemez"));
        const double t = p.corner == 1 ? p.size : p.size / std::tan(ang / 2);
        cut[size_t(i)] = t;
        const QPointF pa = c + ua * t, pb = c + ub * t;
        auto &out = corner[size_t(i)];
        out.push_back(pa);
        if (p.corner == 1) out.push_back(pb);
        else {
            const QPointF dir = ua + ub;
            const double k = p.size / std::sin(ang / 2) / std::hypot(dir.x(), dir.y());
            const QPointF ctr = c + dir * k;
            double a0 = std::atan2(pa.y() - ctr.y(), pa.x() - ctr.x()), d = std::atan2(pb.y() - ctr.y(), pb.x() - ctr.x()) - a0;
            while (d > kPi) d -= 2 * kPi;
            while (d < -kPi) d += 2 * kPi;
            const int m = std::clamp(int(std::ceil(std::abs(d) / (2 * std::acos(std::max(0.0, 1 - kChord / p.size))))), 2, 200);
            for (int q = 1; q < m; ++q) out.emplace_back(ctr.x() + p.size * std::cos(a0 + d * q / m), ctr.y() + p.size * std::sin(a0 + d * q / m));
            out.push_back(pb);
        }
    }
    for (int i = 0; i < n; ++i) {
        const double room = i > 0 ? dist(at(i - 1), at(i)) : 1e9;
        if (i > 0 && cut[size_t(i)] + cut[size_t(i - 1)] > room + 1e-6) return fail(cut[size_t(i)] > 0 ? i : i - 1, QStringLiteral("Pah / radyus bu kenara sığmıyor (kenar %1 mm)").arg(room, 0, 'f', 2));
    }
    if (!inner && cut[0] > at(0).y() + 1e-6) return fail(0, QStringLiteral("Pah / radyus alına sığmıyor"));
    std::vector<QPointF> out;
    for (int i = 0; i < n; ++i) {
        const SketchPoint &p = v[size_t(i)];
        if (i > 0 && p.arc) {
            if (!arcTo(out, at(i - 1), at(i), p.arcR, p.arc == 1)) return fail(i, QStringLiteral("Yay yarıçapı en az %1 mm olmalı").arg(dist(at(i - 1), at(i)) / 2, 0, 'f', 2));
            continue;
        }
        for (const QPointF &q : corner[size_t(i)])
            if (out.empty() || dist(out.back(), q) > 1e-7) out.push_back(q);
    }
    for (size_t i = 1; i < out.size(); ++i) {
        if (out[i].x() > out[i - 1].x() + 1e-6) return fail(-1, QStringLiteral("Yay geriye dönüyor: yarıçapı büyütün ya da yayı ikiye bölün"));
        if (out[i].y() < -1e-6) return fail(-1, QStringLiteral("Profil eksenin altına iniyor"));
    }
    return out;
}

Drawing2D sketchDrawing(const LatheSketch &s, SketchError *err) {
    SketchError e;
    Drawing2D d;
    const std::vector<QPointF> out = sketchChain(s, false, &e);
    if (!e.ok()) { if (err) *err = e; return d; }
    std::vector<QPointF> in;
    const double z0 = s.outer.front().z, z1 = s.outer.back().z;
    if (z0 - z1 < 0.05) { if (err) *err = {QStringLiteral("Parçanın boyu yok"), false, -1}; return d; }
    if (!s.inner.empty()) {
        in = sketchChain(s, true, &e);
        if (e.ok() && std::abs(s.inner.front().z - z0) > 1e-6) e = {QStringLiteral("Delik alından başlamalı (Z%1)").arg(z0), true, 0};
        if (e.ok() && s.inner.back().z < z1 - 1e-6) e = {QStringLiteral("Delik parçadan uzun"), true, int(s.inner.size()) - 1};
        // et kalınlığı: her Z'de delik dıştan küçük
        auto rAt = [](const std::vector<QPointF> &c, double z, bool low) {
            double r = low ? 1e30 : -1;
            for (size_t i = 1; i < c.size(); ++i) {
                const QPointF &a = c[i - 1], &b = c[i];
                if (z > a.x() + 1e-9 || z < b.x() - 1e-9) continue;
                const double q = a.x() - b.x() < 1e-9 ? (low ? std::min(a.y(), b.y()) : std::max(a.y(), b.y())) : a.y() + (b.y() - a.y()) * (a.x() - z) / (a.x() - b.x());
                r = low ? std::min(r, q) : std::max(r, q);
            }
            return r;
        };
        for (double z = z0 - 0.05; e.ok() && z > std::max(z1, s.inner.back().z) + 0.05; z -= 0.1)
            if (rAt(in, z, false) > rAt(out, z, true) - 0.01) e = {QStringLiteral("Z%1'de delik dış çapı geçiyor").arg(z, 0, 'f', 1), true, -1};
        if (!e.ok()) { if (err) *err = e; return d; }
    }
    Polyline2D p;
    p.closed = true;
    if (in.empty()) p.pts.emplace_back(z0, 0);
    for (const QPointF &q : out) p.pts.push_back(q);
    if (in.empty()) p.pts.emplace_back(z1, 0);
    else {
        if (s.inner.back().z > z1 + 1e-6) {  // kör delik
            p.pts.emplace_back(z1, 0);
            if (in.back().y() > 1e-9) p.pts.emplace_back(in.back().x(), 0);
        }
        for (auto it = in.rbegin(); it != in.rend(); ++it) p.pts.push_back(*it);
    }
    d.items.push_back(std::move(p));
    d.name = QStringLiteral("Çizilen profil");
    if (err) *err = {};
    return d;
}

LatheSketch sketchExample(int kind) {
    LatheSketch s;
    if (kind == 1) {
        s.outer = {{50, 0, 0, 5, 1, 1}, {50, -20}, {38, -20, 0, 5, 2, 1}, {38, -45, 0, 5, 1, 1}};
        s.inner = {{26, 0, 0, 5, 1, 1}, {26, -30}, {20, -30}, {20, -45, 0, 5, 1, 0.5}};
    } else {
        s.outer = {{20, 0, 0, 5, 1, 1.5}, {20, -25, 0, 5, 2, 2}, {32, -25, 0, 5, 1, 1}, {32, -50}, {44, -62, 1, 14}, {44, -80}};
    }
    return s;
}

}  // namespace lathe
