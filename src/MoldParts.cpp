#include "MoldParts.h"

#include <QSaveFile>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kPi = 3.14159265358979323846;
QString tr8(const char *s) { return QString::fromUtf8(s); }
QString num(double v) {
    QString s = QString::number(v, 'f', 3);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    return s;
}
}  // namespace

namespace moldparts {

QString kindName(Kind k) {
    static const char *n[] = {"Kolon", "Kolon burcu", "İtici pim", "İmbus cıvata", "Merkezleme pimi"};
    return tr8(n[std::clamp(int(k), 0, int(KindCount) - 1)]);
}
QString standard(Kind k) {
    static const char *n[] = {"ISO 8017 B", "ISO 8018 A", "ISO 6751", "ISO 4762", "ISO 8734"};
    return tr8(n[std::clamp(int(k), 0, int(KindCount) - 1)]);
}

const std::vector<Size> &sizes(Kind k) {
    static const std::vector<Size> pillar = {{"Ø12", 12, 18, 22, 4}, {"Ø16", 16, 22, 26, 6}, {"Ø20", 20, 28, 32, 6}, {"Ø25", 25, 32, 36, 6}, {"Ø32", 32, 40, 45, 8}, {"Ø40", 40, 50, 56, 8}, {"Ø50", 50, 63, 71, 8}};
    static const std::vector<Size> ejector = {{"Ø2", 2, 0, 4, 2},     {"Ø2.5", 2.5, 0, 5, 2},   {"Ø3", 3, 0, 6, 3},     {"Ø4", 4, 0, 8, 3},   {"Ø5", 5, 0, 10, 3},  {"Ø6", 6, 0, 12, 5},
                                              {"Ø8", 8, 0, 14, 5},    {"Ø10", 10, 0, 16, 5},    {"Ø12", 12, 0, 18, 7},  {"Ø16", 16, 0, 22, 7}, {"Ø20", 20, 0, 26, 8}, {"Ø25", 25, 0, 32, 10}};
    static const std::vector<Size> bolt = {{"M4", 4, 0, 7, 4},     {"M5", 5, 0, 8.5, 5},   {"M6", 6, 0, 10, 6},    {"M8", 8, 0, 13, 8},    {"M10", 10, 0, 16, 10},
                                           {"M12", 12, 0, 18, 12}, {"M14", 14, 0, 21, 14}, {"M16", 16, 0, 24, 16}, {"M20", 20, 0, 30, 20}, {"M24", 24, 0, 36, 24}};
    static const std::vector<Size> dowel = {{"Ø4", 4}, {"Ø5", 5}, {"Ø6", 6}, {"Ø8", 8}, {"Ø10", 10}, {"Ø12", 12}, {"Ø16", 16}, {"Ø20", 20}};
    switch (k) {
    case Ejector: return ejector;
    case Bolt: return bolt;
    case Dowel: return dowel;
    default: return pillar;
    }
}

Shape shape(const Spec &s) {
    Shape o;
    const Size &z = s.s;
    const double r = z.d / 2;
    const auto fail = [&](const char *t) {
        o.error = tr8(t);
        return o;
    };
    if (z.d <= 0) return fail("Çap sıfırdan büyük olmalı.");
    // Kesit: (yarıçap, derinlik) köşeleri, eksenden başlayıp eksende biter
    switch (s.kind) {
    case Pillar:
    case Bush: {
        const double f = z.fit / 2, h = z.head / 2, k = z.headH, L = s.plate;
        if (f <= r) return fail("Oturan çap, kayan çaptan büyük olmalı.");
        if (h <= f || k <= 0) return fail("Baş çapı oturan çaptan büyük olmalı.");
        if (L <= k) return fail("Plaka, elemanın başından kalın olmalı.");
        o.hole = {{0, -1}, {h + 0.5, -1}, {h + 0.5, k}, {f, k}, {f, L}, {0, L}};
        o.fit = QStringLiteral("Ø%1 H7").arg(num(z.fit));
        if (s.kind == Bush) {
            o.body = {{0, 0}, {h, 0}, {h, k}, {f, k}, {f, L - 1}, {f - 0.5, L}, {0, L}};
            o.bore = z.d;
            break;
        }
        if (s.length <= 0) return fail("Kolonun plakadan çıkan boyu sıfırdan büyük olmalı.");
        const double c = std::min({0.1 * z.d, s.length / 2, r - 0.5}), e = L + s.length;
        o.body = {{0, 0}, {h, 0}, {h, k}, {f, k}, {f, L}, {r, L}, {r, e - 2 * c}, {r - c, e}, {0, e}};  // ucu burca alıştıran koni
        break;
    }
    case Ejector: {
        const double h = z.head / 2, k = z.headH, T = s.depth, a = std::max(0.0, s.away);
        if (h <= r || k <= 0) return fail("Baş çapı pim çapından büyük olmalı.");
        if (T <= 0) return fail("Pimin geçeceği blok bulunamadı. Bloğun alt yüzeyine tıklayın.");
        if (s.seal <= 0) return fail("Tam çaplı delik boyu sıfırdan büyük olmalı.");
        const double g = r + std::max(0.0, s.play) / 2, w = std::max(0.0, T - s.seal), e = T + z.d;
        if (w > 0 && g > r) o.hole = {{0, -1}, {g, -1}, {g, w}, {r, w}, {r, e}, {0, e}};
        else o.hole = {{0, -1}, {r, -1}, {r, e}, {0, e}};
        o.body = {{0, -a - k}, {h, -a - k}, {h, -a}, {r, -a}, {r, T}, {0, T}};
        o.fit = QStringLiteral("Ø%1 H7, son %2 mm").arg(num(z.d), num(std::min(s.seal, T)));
        break;
    }
    case Bolt: {
        // Fatura DIN 974-1, boşluk ISO 273 orta, diş altı ISO 2306; anahtar ağzı ISO 4762
        struct B { double d, cb, cbT, clear, tap, hex, hexT; };
        static const B t[] = {{4, 8, 4.4, 4.5, 3.3, 3, 2},         {5, 10, 5.4, 5.5, 4.2, 4, 2.5},      {6, 11, 6.4, 6.6, 5, 5, 3},          {8, 15, 8.6, 9, 6.8, 6, 4},          {10, 18, 10.6, 11, 8.5, 8, 5},
                              {12, 20, 12.6, 13.5, 10.2, 10, 6},   {14, 24, 14.6, 15.5, 12, 12, 7},     {16, 26, 16.6, 17.5, 14, 14, 8},     {20, 33, 20.6, 22, 17.5, 17, 10},    {24, 40, 24.8, 26, 21, 19, 12}};
        const B *b = nullptr;
        for (const B &x : t)
            if (std::abs(x.d - z.d) < 1e-6) b = &x;
        if (!b) return fail("Cıvata ölçüsünü listeden seçin.");
        const double L = s.plate, tip = b->cbT + s.length, end = tip + std::max(2.0, z.d / 2);
        if (L <= b->cbT) return fail("Üst plaka cıvata başından kalın olmalı.");
        if (tip <= L + 0.5 * z.d) return fail("Cıvata alt plakaya yeterince girmiyor. Boyunu uzatın ya da plaka kalınlığını azaltın.");
        const double T = b->tap / 2, cone = T / std::tan(118 * kPi / 360), C = b->clear / 2, H = b->cb / 2, hd = z.head / 2, ch = 0.08 * z.d;
        o.hole = {{0, -1}, {H, -1}, {H, b->cbT}, {C, b->cbT}, {C, L}, {T, L}, {T, end}, {0, end + cone}};
        const double top = b->cbT - z.headH;
        o.body = {{0, top}, {hd - ch, top}, {hd, top + ch}, {hd, b->cbT}, {r, b->cbT}, {r, L}, {T, L}, {T, tip - ch}, {T - ch, tip}, {0, tip}};  // dişte iç içe geçmesin: diş altı çapında
        o.hex = b->hex, o.hexTop = top, o.hexT = b->hexT;
        o.fit = QStringLiteral("M%1 diş altı Ø%2, dişe giren boy %3 mm").arg(num(z.d), num(b->tap), num(tip - L));
        break;
    }
    case Dowel: {
        const double L = s.length, c = 0.15 * z.d;
        if (L <= 2 * c) return fail("Pim boyu çok kısa.");
        o.hole = {{0, -1}, {r, -1}, {r, L + 1}, {0, L + 1}};
        o.body = {{0, 0}, {r - c / 2, 0}, {r, c}, {r, L - c}, {r - c / 2, L}, {0, L}};
        o.fit = QStringLiteral("Ø%1 H7").arg(num(z.d));
        break;
    }
    case KindCount: break;
    }
    return o;
}

}  // namespace moldparts

namespace gear {
namespace {
double inv(double a) { return std::tan(a) - a; }
QPointF polar(double r, double t) { return {r * std::cos(t), r * std::sin(t)}; }

// p[a] ile p[b] arasına ortadaki noktadan geçen yay: bulge ve en büyük sapma
double bulgeOf(const std::vector<QPointF> &p, size_t a, size_t b, double *err) {
    const QPointF A = p[a], B = p[b], d = B - A;
    const double c = std::hypot(d.x(), d.y());
    *err = 0;
    if (b == a + 1 || c < 1e-12) return 0;
    const QPointF u = d / c, m = (A + B) / 2;
    const QPointF M = p[(a + b) / 2] - A;
    // M'den geçen yayın sehim yüksekliği (kirişin sağı artı: bulge > 0 saat yönünün tersi)
    const double x = M.x() * u.x() + M.y() * u.y() - c / 2, h = M.x() * u.y() - M.y() * u.x();
    double s = 0;
    if (std::abs(h) > 1e-9) {
        const double k = (c * c / 4 - x * x - h * h) / (2 * h);  // merkezin kirişe uzaklığı (sola)
        const double R = std::hypot(c / 2, k);
        s = h > 0 ? R - k : -(R + k);
    }
    const double k = std::abs(s) > 1e-9 ? (c * c / 4 - s * s) / (2 * s) : 0, R = std::abs(s) > 1e-9 ? std::hypot(c / 2, k) : 0;
    const QPointF n(-u.y(), u.x()), O = m + n * k;
    for (size_t i = a + 1; i < b; ++i) {
        const QPointF q = p[i] - A;
        const double e = R > 0 ? std::abs(std::hypot(p[i].x() - O.x(), p[i].y() - O.y()) - R) : std::abs(q.x() * u.y() - q.y() * u.x());
        *err = std::max(*err, e);
    }
    return 2 * s / c;
}
}  // namespace

Outline outline(const Spec &s) {
    Outline o;
    const auto fail = [&](const QString &t) {
        o.error = t;
        return o;
    };
    const double m = s.module, al = s.angle * kPi / 180;
    const int z = s.teeth;
    if (m < 0.05 || m > 100) return fail(tr8("Modül 0,05 ile 100 arasında olmalı."));
    if (z < 5 || z > 400) return fail(tr8("Diş sayısı 5 ile 400 arasında olmalı."));
    if (s.angle < 10 || s.angle > 35) return fail(tr8("Kavrama açısı 10 ile 35 derece arasında olmalı."));
    const double r = m * z / 2, rb = r * std::cos(al), add = s.inner ? 1.25 : 1, ded = s.inner ? 1 : 1.25;
    // İç dişlide boşluk büyür, dış dişlide diş incelir
    const double thin = s.inner ? -s.play : s.play;
    const double ra = r + m * (add + s.shift), rf = r - m * (ded - s.shift);
    o.pitch = 2 * r, o.base = 2 * rb, o.tip = 2 * ra, o.root = 2 * rf;
    if (rf <= 0) return fail(tr8("Diş dibi çapı sıfırın altında kalıyor."));
    if (std::abs(s.shift) > 1.2) return fail(tr8("Profil kaydırma -1,2 ile 1,2 arasında olmalı."));
    const double psi = (kPi / 2 + 2 * s.shift * std::tan(al)) / z - thin / (2 * r) + inv(al);
    // Dişin yarım açısı; diş ortası sıfır
    const auto half = [&](double q) { return psi - inv(std::acos(std::min(1.0, rb / q))); };
    if (half(ra) * ra < 0.02 * m) return fail(tr8("Diş ucu sivriliyor. Profil kaydırmayı azaltın ya da diş sayısını artırın."));
    if (half(r) * r < 0.2 * m) return fail(tr8("Boşluk diş için fazla büyük."));

    // Diş dibi: kremayer bıçağın yuvarlak ucunun çizdiği eğri (oyulmayı da verir). Boşluğun ortasından açı
    const double w0 = kPi * m / 4 + thin / 2;
    double rho = (s.inner ? 0.2 : 0.38) * m, xc = 0, q = 0;
    for (int i = 0; i < 40; ++i, rho *= 0.85) {
        const double yc = ded * m - rho;
        xc = w0 - yc * std::tan(al) - rho / std::cos(al);
        q = yc - s.shift * m;
        if (xc >= 0 && q > 1e-6 * m) break;
    }
    if (xc < 0 || q <= 0) return fail(tr8("Bu profil kaydırmayla diş dibi oluşmuyor."));
    const auto troch = [&](double u) {  // yarıçap, boşluk yarım açısı
        const double sft = u - xc, l = std::hypot(u, q);
        const QPointF K(u + rho * u / l, r - q - rho * q / l);
        return QPointF(std::hypot(K.x(), K.y()), std::atan2(K.x(), K.y()) - sft / r);
    };
    double ue = q / std::tan(al);
    o.undercut = q + rho * std::sin(al) > r * std::sin(al) * std::sin(al) + 1e-9;
    if (o.undercut) {
        const auto diff = [&](double u) {
            const QPointF t = troch(u);
            return t.x() < rb ? 1.0 : t.y() - (kPi / z - half(t.x()));
        };
        // Eğri evolventi son kez içeriden dışarıya geçtiği yerde bırakır
        const int n = 400;
        double hi = -1;
        for (int i = 1; i <= n; ++i)
            if (const double u = 4 * ue * i / n; diff(u) < 0) {
                hi = u;
                break;
            }
        if (hi < 0) return fail(tr8("Diş dibi oyulması dişi kesiyor. Diş sayısını ya da profil kaydırmayı artırın."));
        double lo = hi - 4 * ue / n;
        for (int i = 0; i < 60; ++i) {
            const double c = (lo + hi) / 2;
            (diff(c) < 0 ? hi : lo) = c;
        }
        ue = (lo + hi) / 2;
    }
    const double r1 = std::max(rb, troch(ue).x());
    if (r1 >= ra) return fail(tr8("Diş dibi eğrisi dişin ucuna ulaşıyor."));
    std::vector<QPointF> tr, fl;   // (yarıçap, diş ortasından açı): dipten uca
    const int nt = 20, nf = 20;
    for (int i = 0; i <= nt; ++i) {
        const QPointF t = troch(ue * i / nt);
        tr.push_back({t.x(), kPi / z - t.y()});
    }
    tr.back().setX(r1);
    tr.back().setY(half(r1));
    const double a0 = std::sqrt(std::max(0.0, r1 * r1 / (rb * rb) - 1)), a1 = std::sqrt(ra * ra / (rb * rb) - 1);
    for (int i = 0; i <= nf; ++i) {
        const double a = a0 + (a1 - a0) * i / nf, R = rb * std::sqrt(1 + a * a);
        fl.push_back({R, psi - (a - std::atan(a))});
    }
    fl.front() = tr.back();
    for (int k = 0; k < z; ++k) {
        const double c = 2 * kPi * k / z, next = 2 * kPi / z;
        const auto at = [&](QPointF p, int side) { return polar(p.x(), c + side * p.y()); };
        Seg a, b, tip, d, e, root;
        for (const QPointF &p : tr) a.pts.push_back(at(p, -1));
        for (const QPointF &p : fl) b.pts.push_back(at(p, -1));
        tip.arc = root.arc = true;
        tip.pts = {b.pts.back(), polar(ra, c), at(fl.back(), 1)};
        for (size_t i = fl.size(); i-- > 0;) d.pts.push_back(at(fl[i], 1));
        for (size_t i = tr.size(); i-- > 0;) e.pts.push_back(at(tr[i], 1));
        root.pts = {e.pts.back(), polar(rf, c + next / 2), polar(rf, c + next - tr.front().y())};
        for (Seg *x : {&a, &b, &tip, &d, &e}) o.segs.push_back(*x);
        if (xc > 1e-6 * m) o.segs.push_back(root);
    }
    // Uçlar bire bir aynı nokta olsun
    for (size_t i = 0; i < o.segs.size(); ++i) o.segs[(i + 1) % o.segs.size()].pts.front() = o.segs[i].pts.back();
    // Diş üstü ölçüsü (Wk)
    if (!s.inner) {
        o.span = std::max(2, int(std::lround(z * s.angle / 180 + 0.5 + 2 * s.shift / (kPi * std::tan(al)))));
        o.w = m * std::cos(al) * (kPi * (o.span - 0.5) + z * inv(al)) + 2 * s.shift * m * std::sin(al) - s.play * std::cos(al);
    }
    return o;
}

std::vector<std::pair<QPointF, double>> bulges(const std::vector<Seg> &segs, double tol) {
    std::vector<std::pair<QPointF, double>> v;
    for (const Seg &s : segs) {
        size_t a = 0;
        while (a + 1 < s.pts.size()) {
            size_t b = s.pts.size() - 1;
            double e = 0, k = bulgeOf(s.pts, a, b, &e);
            while (!s.arc && b > a + 2 && e > tol) k = bulgeOf(s.pts, a, --b, &e);
            v.push_back({s.pts[a], k});
            a = b;
        }
    }
    return v;
}

std::vector<std::pair<QPointF, double>> boreOutline(double bore, double w, double t) {
    const double r = bore / 2;
    if (bore <= 0) return {};
    if (w <= 0 || t <= 0) return {{{r, 0}, 1}, {{-r, 0}, 1}};
    const double y = std::sqrt(std::max(0.0, r * r - w * w / 4)), a = std::asin(std::min(1.0, w / bore));
    // Sol ağızdan alttan dolanıp sağ ağza, sonra kanal
    return {{{-w / 2, y}, std::tan((2 * kPi - 2 * a) / 8)}, {{0, -r}, std::tan((2 * kPi - 2 * a) / 8)}, {{w / 2, y}, 0}, {{w / 2, r + t}, 0}, {{-w / 2, r + t}, 0}};
}

bool writeDxf(const QString &path, const Outline &o, double phase, double bore, double kw, double kt, QString *error) {
    if (!o.error.isEmpty()) {
        if (error) *error = o.error;
        return false;
    }
    QByteArray d("0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1015\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n");
    const double c = std::cos(phase * kPi / 180), s = std::sin(phase * kPi / 180);
    const auto put = [&](const std::vector<std::pair<QPointF, double>> &v) {
        if (v.empty()) return;
        d += "0\nLWPOLYLINE\n8\nDISLI\n90\n" + QByteArray::number(int(v.size())) + "\n70\n1\n";
        for (const auto &p : v)
            d += "10\n" + QByteArray::number(p.first.x() * c - p.first.y() * s, 'f', 6) + "\n20\n" + QByteArray::number(p.first.x() * s + p.first.y() * c, 'f', 6) + "\n42\n" + QByteArray::number(p.second, 'f', 9) + "\n";
    };
    put(bulges(o.segs, 0.0005));
    put(boreOutline(bore, kw, kt));
    d += "0\nENDSEC\n0\nEOF\n";
    QSaveFile f(path);
    if (f.open(QIODevice::WriteOnly) && f.write(d) == d.size() && f.commit()) return true;
    if (error) *error = f.errorString();
    return false;
}

}  // namespace gear
