#include "ToolFromModel.h"

#include <algorithm>
#include <cmath>

namespace toolmodel {
namespace {
constexpr double kPi = 3.14159265358979;

// h: uçtan yukarı yükseklik, r: eksene uzaklık
struct Axis {
    int k = 2;
    bool flip = false;
    double c1 = 0, c2 = 0, z0 = 0, z1 = 0;
    double h(const QVector3D &p) const { return flip ? z1 - p[k] : p[k] - z0; }
    double r(const QVector3D &p) const { return std::hypot(p[(k + 1) % 3] - c1, p[(k + 2) % 3] - c2); }
};

// [h0, h1] aralığında en büyük yarıçap, n dilimde
std::vector<double> profile(const Mesh &m, const Axis &a, double h0, double h1, int n) {
    std::vector<double> out(size_t(n), 0.0);
    const double w = (h1 - h0) / n;
    auto put = [&](double h, double r) {
        const int i = int(std::floor((h - h0) / w));
        if (i >= 0 && i < n) out[size_t(i)] = std::max(out[size_t(i)], r);
    };
    for (const Triangle &t : m.triangles)
        for (int e = 0; e < 3; ++e) {
            const QVector3D p = t.v[e], q = t.v[(e + 1) % 3];
            const double hp = a.h(p), hq = a.h(q);
            if (std::max(hp, hq) < h0 || std::min(hp, hq) > h1) continue;
            const int s = std::max(1, int(std::ceil(std::abs(hq - hp) / w * 2)));
            for (int i = 0; i <= s; ++i) {
                const QVector3D x = p + (q - p) * (float(i) / float(s));
                put(a.h(x), a.r(x));
            }
        }
    for (size_t i = 1; i < out.size(); ++i)
        if (out[i] == 0) out[i] = out[i - 1];
    return out;
}
double snap(double v, double step) {
    const double s = std::round(v / step) * step;
    return std::abs(s - v) < 0.02 ? s : std::round(v * 1000) / 1000;
}
}  // namespace

bool read(const Mesh &mesh, Result &r, QString *error) {
    auto fail = [&](const QString &e) {
        if (error) *error = e;
        return false;
    };
    const Bounds b = mesh.bounds();
    if (mesh.empty() || !b.valid) return fail(QStringLiteral("Model boş."));
    const QVector3D s = b.size();
    Axis a;
    for (int k = 0; k < 3; ++k)
        if (s[k] > s[a.k]) a.k = k;
    if (s[a.k] < 1.5 * std::max(s[(a.k + 1) % 3], s[(a.k + 2) % 3])) {  // kısa alın frezesi: ekseni diğer ikisi eşit olan
        for (int k = 0; k < 3; ++k)
            if (std::abs(s[(k + 1) % 3] - s[(k + 2) % 3]) < 0.03 * s[(k + 1) % 3]) { a.k = k; break; }
    }
    a.z0 = b.min[a.k];
    a.z1 = b.max[a.k];
    const double L = a.z1 - a.z0;
    // Eksen, dönen gövdenin kutusunun ortası; sap yuvarlak olduğu için iki uçtaki dilimlerden yuvarlak olanı kullanılır
    auto endBox = [&](bool top, double &c1, double &c2, double &out) {
        double lo1 = 1e30, hi1 = -1e30, lo2 = 1e30, hi2 = -1e30;
        for (const Triangle &t : mesh.triangles)
            for (const QVector3D &p : t.v) {
                const double z = p[a.k];
                if (top ? z < a.z1 - 0.02 * L : z > a.z0 + 0.02 * L) continue;
                lo1 = std::min<double>(lo1, p[(a.k + 1) % 3]); hi1 = std::max<double>(hi1, p[(a.k + 1) % 3]);
                lo2 = std::min<double>(lo2, p[(a.k + 2) % 3]); hi2 = std::max<double>(hi2, p[(a.k + 2) % 3]);
            }
        c1 = (lo1 + hi1) / 2;
        c2 = (lo2 + hi2) / 2;
        out = std::abs((hi1 - lo1) - (hi2 - lo2)) + (hi1 - lo1 < 0.2 ? 1e3 : 0);
    };
    double t1, t2, tOut, l1, l2, lOut;
    endBox(true, t1, t2, tOut);
    endBox(false, l1, l2, lOut);
    a.c1 = tOut <= lOut ? t1 : l1;
    a.c2 = tOut <= lOut ? t2 : l2;
    // Uç: ayrıntısı (üçgeni) çok olan taraf; eşitse alt taraf
    size_t lowN = 0, highN = 0;
    for (const Triangle &t : mesh.triangles) {
        const double z = (t.v[0][a.k] + t.v[1][a.k] + t.v[2][a.k]) / 3;
        if (z < a.z0 + 0.25 * L) ++lowN;
        if (z > a.z1 - 0.25 * L) ++highN;
    }
    a.flip = double(highN) > 1.3 * double(lowN);

    const std::vector<double> whole = profile(mesh, a, 0, L * 1.0001, 1000);
    const double first = *std::max_element(whole.begin(), whole.begin() + 250);
    // Kesici çap: uçtan ilk sabit çapa kadarki en büyük yarıçap (sap daha kalın olabilir)
    double R = 0;
    size_t flat = 0;
    for (size_t i = 1; i < whole.size(); ++i) {
        R = std::max(R, whole[i]);
        flat = std::abs(whole[i] - whole[i - 1]) < 1e-3 * R + 1e-4 ? flat + 1 : 0;
        if (flat * L / 1000 > 0.15 * R && R > 0.05) break;
    }
    if (R <= 0) R = first;
    if (R <= 0.02) return fail(QStringLiteral("Modelde dönen bir takım bulunamadı."));
    r = Result();
    r.length = L;
    r.diameter = snap(2 * R, 0.05);
    r.shankDiameter = snap(2 * whole[size_t(990)], 0.05);
    for (size_t i = 0; i < whole.size(); ++i)
        if (whole[i] > 0.995 * R) {  // ucun bittiği yerden sonra çapın değiştiği ilk yer
            for (size_t j = i; j < whole.size(); ++j)
                if (std::abs(whole[j] - R) > 0.01 * R + 0.02) { r.fluteLength = snap(double(j) * L / 1000, 0.5); break; }
            break;
        }
    // Uç biçimi
    const double span = std::min(L, 6 * R);
    const int n = 3000;
    const std::vector<double> tip = profile(mesh, a, 0, span, n);
    const double r0 = tip[0];
    double h1 = span;
    for (int i = 0; i < n; ++i)
        if (tip[size_t(i)] > 0.997 * R) { h1 = (i + 0.5) * span / n; break; }
    if (h1 > 0.01 * R + 2 * span / n && R - r0 > 0.02 * R) {
        const double mid = tip[size_t(std::clamp(int(h1 / 2 / span * n), 0, n - 1))];
        const double line = (r0 + R) / 2;
        if (mid > line + 0.06 * (R - r0)) {  // dışbükey: yuvarlak köşe. Orta noktadan yarıçap: (R - rm) = c - sqrt(c² - (c - h)²)
            const double e = R - mid, h = h1 / 2;
            double lo = 0.01 * R, hi = R * 1.05;
            for (int k = 0; k < 60; ++k) {
                const double c = (lo + hi) / 2, d = c > h ? c - std::sqrt(std::max(0.0, c * c - (c - h) * (c - h))) : 0;
                (d < e ? lo : hi) = c;
            }
            r.cornerRadius = snap((lo + hi) / 2, 0.05);
            r.ball = r.cornerRadius > 0.95 * R;
            if (r.ball) r.cornerRadius = r.diameter / 2;
        } else {
            r.pointAngle = std::round(2 * std::atan2(R - r0, h1) * 180 / kPi);
            r.tipDiameter = r0 < 0.05 * R ? 0 : snap(2 * r0, 0.05);
        }
    }
    return true;
}

QStringList apply(const Result &r, Tool &t) {
    const auto n = [](double v) { return QString::number(v, 'g', 6).replace('.', ','); };
    QStringList out{QStringLiteral("Çap Ø%1").arg(n(r.diameter))};
    t.diameter = r.diameter;
    const bool cylMill = t.type == ToolType::FlatEndMill || t.type == ToolType::BullNose || t.type == ToolType::BallEndMill;
    if (r.ball) {
        if (cylMill) t.type = ToolType::BallEndMill;
        out << QStringLiteral("Küre uç");
    } else if (r.cornerRadius > 0) {
        if (cylMill) t.type = ToolType::BullNose;
        out << QStringLiteral("Köşe R%1").arg(n(r.cornerRadius));
    } else if (r.pointAngle > 0) {
        if (cylMill) t.type = r.tipDiameter > 0 ? ToolType::Chamfer : ToolType::Drill;
        t.pointAngle = r.pointAngle;
        t.smallDiameter = r.tipDiameter;
        out << QStringLiteral("Uç açısı %1°").arg(n(r.pointAngle));
    } else if (cylMill) {
        t.type = ToolType::FlatEndMill;
        out << QStringLiteral("Düz uç");
    }
    t.cornerRadius = r.cornerRadius;
    t.shankDiameter = r.shankDiameter;
    out << QStringLiteral("Sap Ø%1").arg(n(r.shankDiameter));
    if (r.fluteLength > 0) {
        t.fluteLength = r.fluteLength;
        out << QStringLiteral("Kesme boyu %1 mm (çapın değiştiği yer)").arg(n(r.fluteLength));
        if (t.stickout < t.fluteLength) t.stickout = t.fluteLength;
    } else {
        out << QStringLiteral("Kesme boyu modelden anlaşılmıyor, elle yazın");
    }
    out << QStringLiteral("Model boyu %1 mm. Ağız sayısını ve taşmayı elle kontrol edin").arg(n(r.length));
    return out;
}
}  // namespace toolmodel
