#include "LatheSpecial.h"

#include <cmath>

namespace lathe {
namespace {
constexpr double kPi = 3.14159265358979323846;

void add(Operation &op, Move::Type type, double z, double r, double pct = 100, double c = 0) {
    Move m;
    m.type = type; m.z = z; m.r = r; m.feedPct = pct; m.c = c;
    op.moves.push_back(m);
}
double stockRadius(const Job &job) { return job.stock.diameter / 2; }
}  // namespace

// ---------------- Standart dişler ----------------

QStringList threadStdNames() {
    return {QStringLiteral("Elle"),         QStringLiteral("Metrik (kaba adım)"),   QStringLiteral("Metrik (ince adım)"), QStringLiteral("Boru G (BSP, silindirik)"),
            QStringLiteral("Boru R (BSPT, konik 1:16)"), QStringLiteral("Boru NPT (konik 1:16)"), QStringLiteral("Trapez Tr (30°)")};
}

std::vector<ThreadSpec> threadTable(ThreadStd s, bool internal) {
    std::vector<ThreadSpec> v;
    auto metric = [&](std::initializer_list<std::pair<double, double>> list) {
        for (const auto &[d, p] : list) {
            ThreadSpec t;
            t.size = QStringLiteral("M%1x%2").arg(d).arg(p);
            t.pitch = p; t.dia = d; t.depth = (internal ? 0.5413 : 0.6134) * p;
            v.push_back(t);
        }
    };
    switch (s) {
    case ThreadStd::Metric:
        metric({{5, 0.8}, {6, 1}, {8, 1.25}, {10, 1.5}, {12, 1.75}, {14, 2}, {16, 2}, {18, 2.5}, {20, 2.5}, {22, 2.5}, {24, 3}, {27, 3}, {30, 3.5}, {33, 3.5}, {36, 4}, {39, 4},
                {42, 4.5}, {45, 4.5}, {48, 5}, {52, 5}, {56, 5.5}, {60, 5.5}, {64, 6}});
        break;
    case ThreadStd::MetricFine:
        metric({{8, 1}, {10, 1}, {10, 1.25}, {12, 1.25}, {12, 1.5}, {14, 1.5}, {16, 1.5}, {18, 1.5}, {20, 1.5}, {22, 1.5}, {24, 1.5}, {24, 2}, {25, 1.5}, {27, 2}, {28, 1.5}, {30, 1.5}, {30, 2},
                {32, 1.5}, {33, 2}, {35, 1.5}, {36, 1.5}, {36, 3}, {40, 1.5}, {42, 1.5}, {42, 2}, {45, 1.5}, {48, 1.5}, {50, 1.5}, {52, 1.5}, {60, 2}});
        break;
    case ThreadStd::G:
    case ThreadStd::R: {
        // ad, büyük çap, inçte diş, (konik) ölçü düzlemi boyu, faydalı boy
        struct Row { const char *n; double d; int tpi; double gauge, len; };
        static const Row rows[] = {{"1/8", 9.728, 28, 4.0, 6.5},   {"1/4", 13.157, 19, 6.0, 9.7},  {"3/8", 16.662, 19, 6.4, 10.1},  {"1/2", 20.955, 14, 8.2, 13.2},
                                   {"3/4", 26.441, 14, 9.5, 14.5}, {"1", 33.249, 11, 10.4, 16.8},  {"1 1/4", 41.910, 11, 12.7, 19.1}, {"1 1/2", 47.803, 11, 12.7, 19.1},
                                   {"2", 59.614, 11, 15.9, 23.4}};
        for (const Row &r : rows) {
            ThreadSpec t;
            const bool cone = s == ThreadStd::R;
            t.size = (cone ? QStringLiteral("R ") : QStringLiteral("G ")) + QString::fromLatin1(r.n);
            t.pitch = 25.4 / r.tpi;
            t.angle = 55;
            t.depth = 0.640327 * t.pitch;
            t.taper = cone ? 1.0 / 16 : 0;
            // konik dış dişte alındaki çap ölçü düzleminden küçüktür; iç dişte ölçü düzlemi alındadır
            t.dia = cone && !internal ? r.d - r.gauge / 16 : r.d;
            t.length = cone ? r.len : 0;
            v.push_back(t);
        }
        break;
    }
    case ThreadStd::NPT: {
        // ASME B1.20.1 (inç): boru çapı, inçte diş, elle sıkma boyu L1, faydalı boy L2
        struct Row { const char *n; double d, tpi, l1, l2; };
        static const Row rows[] = {{"1/8", 0.405, 27, 0.1615, 0.2639}, {"1/4", 0.540, 18, 0.2278, 0.4018}, {"3/8", 0.675, 18, 0.240, 0.4078},   {"1/2", 0.840, 14, 0.320, 0.5337},
                                   {"3/4", 1.050, 14, 0.339, 0.5457},  {"1", 1.315, 11.5, 0.400, 0.6828},  {"1 1/4", 1.660, 11.5, 0.420, 0.7068}, {"1 1/2", 1.900, 11.5, 0.420, 0.7235},
                                   {"2", 2.375, 11.5, 0.436, 0.7565}};
        for (const Row &r : rows) {
            ThreadSpec t;
            t.size = QStringLiteral("NPT ") + QString::fromLatin1(r.n);
            const double p = 1 / r.tpi, h = 0.8 * p;                      // diş yüksekliği
            const double e0 = r.d - (0.05 * r.d + 1.1) * p;                // küçük uçta bölüm çapı
            const double e = internal ? e0 + r.l1 / 16 : e0;               // iç dişte ağızda E1
            t.pitch = 25.4 * p;
            t.dia = 25.4 * (e + h);
            t.depth = 25.4 * h;
            t.taper = 1.0 / 16;
            t.length = 25.4 * r.l2;
            v.push_back(t);
        }
        break;
    }
    case ThreadStd::Tr: {
        static const std::pair<double, double> rows[] = {{10, 2}, {12, 3}, {14, 3}, {16, 4}, {18, 4}, {20, 4}, {22, 5}, {24, 5}, {26, 5}, {28, 5}, {30, 6}, {32, 6}, {36, 6}, {40, 7}, {44, 7}, {48, 8}, {50, 8}, {52, 8}, {60, 9}};
        for (const auto &[d, p] : rows) {
            ThreadSpec t;
            const double ac = p < 5.5 ? 0.25 : 0.5;  // ISO 2904 diş üstü boşluğu
            t.size = QStringLiteral("Tr %1x%2").arg(d).arg(p);
            t.pitch = p;
            t.angle = 30;
            t.dia = internal ? d + 2 * ac : d;
            t.depth = p / 2 + ac;
            v.push_back(t);
        }
        break;
    }
    default: break;
    }
    return v;
}

double threadGrow(const OpParams &p, bool outside, double z) { return (outside ? 1 : -1) * p.threadTaper / 2 * (p.threadZ0 - z); }

// ---------------- Tırtıl ----------------

void computeKnurl(Operation &op, const Job &job, const Tool &t) {
    const OpParams &p = op.p;
    const double R = p.knurlDia / 2, w = std::max(0.5, t.width);
    // 90° dişte dalma: düz tırtılda adımın 0,25'i, çaprazda 0,33'ü (DIN 82: çap 0,5 / 0,67 adım büyür)
    const double h = p.knurlDepth > 0 ? p.knurlDepth : p.pitch * (p.knurlCross ? 1.0 / 3 : 0.25);
    if (p.knurlZ1 >= p.knurlZ0 - 0.1) { op.warnings << QStringLiteral("Tırtıl sonu başlangıçtan geride olmalı"); return; }
    if (R <= h + 0.5) { op.warnings << QStringLiteral("Tırtıl çapı çok küçük"); return; }
    if (std::abs(t.pitch - p.pitch) > 1e-3) op.warnings << QStringLiteral("Takımdaki tekerin adımı %1 mm, işlemdeki %2 mm").arg(t.pitch).arg(p.pitch);
    const double land = p.knurlZ0 - p.knurlZ1;
    // Alından başlıyorsa tekerin yarısı dışarıda dalar (kuvvet azalır), önünde omuz varsa teker tam içeride
    const double ahead = job.profile.valid() ? job.profile.outerAt(p.knurlZ0 + 0.3) : -1;
    const bool free = p.knurlZ0 > -0.01 || (ahead >= 0 && ahead < R - h - 0.05);
    const double dz = t.refLeft ? 0 : w;  // ölçü köşesi sağdaysa yol genişlik kadar öne
    double zs = p.knurlZ0 - (free ? std::min(w, land) / 2 : w);
    if (zs < p.knurlZ1 - 1e-6) {
        if (!free) op.warnings << QStringLiteral("Tırtıl boyu (%1 mm) tekerden (%2 mm) kısa").arg(land).arg(w);
        zs = p.knurlZ1;
    }
    const double out = std::max(R, job.profile.valid() ? job.profile.maxR : R) + p.clearance;
    const double plunge = std::clamp(5.0 / std::max(0.01, p.feed), 10.0, 100.0);  // dalma 0,05 mm/dev
    add(op, Move::Rapid, zs + dz, out);
    add(op, Move::Rapid, zs + dz, R + std::min(1.0, p.clearance));
    add(op, Move::Feed, zs + dz, R - h, plunge);
    if (zs > p.knurlZ1 + 1e-6) add(op, Move::Feed, p.knurlZ1 + dz, R - h);
    add(op, Move::Rapid, p.knurlZ1 + dz, out);
}

// ---------------- Poligon tornalama ----------------

int polygonSides(const Tool &t) { return 2 * std::max(1, t.teeth); }

Poly polygonSection(double minR, double toolDia, int teeth, double phaseDeg, int samples) {
    // Uç, parçaya göre a e^(-iθ) - Rt e^(iθ) çizer: küçük yarı ekseni a - Rt, büyüğü a + Rt olan elips.
    // Her uç elipsi 180°/uç kadar döndürür, kesit bütün elipslerin ortak alanıdır.
    const int n = std::max(1, teeth);
    const double A = minR + std::max(1.0, toolDia);
    Poly out;
    out.reserve(size_t(samples));
    for (int i = 0; i < samples; ++i) {
        const double a = 2 * kPi * i / samples;
        double r = 1e30;
        for (int k = 0; k < n; ++k) {
            const double f = a - phaseDeg * kPi / 180 - k * kPi / n;
            r = std::min(r, minR * A / std::hypot(A * std::cos(f), minR * std::sin(f)));
        }
        out.emplace_back(r * std::cos(a), r * std::sin(a));
    }
    return out;
}

double polygonBulge(double af, double toolDia, int teeth, double cornerDia) {
    const double b = af / 2, A = b + std::max(1.0, toolDia);
    // köşeye (ya da kütük çapına) kadar olan yüzde teğetten sapma
    double worst = 0;
    const double half = kPi / (2 * std::max(1, teeth));
    for (int i = 0; i <= 100; ++i) {
        const double f = half * i / 100, r = b * A / std::hypot(A * std::cos(f), b * std::sin(f));
        if (2 * r > cornerDia + 1e-6) break;
        worst = std::max(worst, b - r * std::cos(f));
    }
    return worst;
}

void computePolygon(Operation &op, const Job &job, const Tool &t) {
    const OpParams &p = op.p;
    const int sides = polygonSides(t);
    const double r = p.polyAF / 2;
    if (p.polyZ1 >= p.polyZ0 - 0.1) { op.warnings << QStringLiteral("Poligon sonu başlangıçtan geride olmalı"); return; }
    if (p.polySides != sides) {
        op.warnings << QStringLiteral("%1 köşe için takımda %2 uç gerekir, takımda %3 uç var (çıkan köşe sayısı %4)").arg(p.polySides).arg(p.polySides / 2).arg(t.teeth).arg(sides);
        return;
    }
    const double rs = p.polyDia > 0 ? p.polyDia / 2 : stockRadius(job);  // önce tornalanan çap
    if (rs <= r + 1e-3) { op.warnings << QStringLiteral("Anahtar ağzı tornalanan çaptan küçük olmalı"); return; }
    const double full = p.polyAF / std::cos(kPi / sides);
    if (2 * rs < full - 0.02)
        op.warnings << QStringLiteral("Köşeler Ø%1'de yuvarlak kalır (keskin köşe Ø%2)").arg(2 * rs, 0, 'f', 2).arg(full, 0, 'f', 2);
    const double liveMax = 6000;
    if (2.0 * p.rpm > liveMax) op.warnings << QStringLiteral("Tahrikli takım milin 2 katı döner: %1 devir çok yüksek").arg(2 * p.rpm);
    const double total = rs - r;
    const int n = std::max(1, int(std::ceil(total / std::max(0.05, p.doc) - 1e-9)));
    const double zs = p.polyZ0 + p.clearance, out = rs + p.clearance;
    const double dz = t.refLeft ? 0 : std::max(0.5, t.width);
    add(op, Move::Rapid, zs + dz, out);
    for (int i = 1; i <= n; ++i) {
        const double x = rs - total * i / n;
        add(op, Move::Rapid, zs + dz, x);
        add(op, Move::Feed, p.polyZ1 + dz, x);
        add(op, Move::Feed, p.polyZ1 + dz, out, 300);  // omuzdan ilerlemede çıkar
        add(op, Move::Rapid, zs + dz, out);
    }
}

// ---------------- Kama kanalı vurma ----------------

KeySize keyForBore(double d) {
    static const struct { double upTo, w, t; } rows[] = {{8, 2, 1.0},    {10, 3, 1.4},   {12, 4, 1.8},   {17, 5, 2.3},   {22, 6, 2.8},   {30, 8, 3.3},   {38, 10, 3.3},  {44, 12, 3.3},
                                                         {50, 14, 3.8},  {58, 16, 4.3},  {65, 18, 4.4},  {75, 20, 4.9},  {85, 22, 5.4},  {95, 25, 5.4},  {110, 28, 6.4}};
    if (d <= 6) return {};
    for (const auto &r : rows)
        if (d <= r.upTo) return {r.w, r.t};
    return {};
}

void computeKeySlot(Operation &op, const Job &job, const Tool &t) {
    const OpParams &p = op.p;
    const double R = p.keyBore / 2;
    if (p.keyZ1 >= p.keyZ0 - 0.1) { op.warnings << QStringLiteral("Kanal sonu başlangıçtan geride olmalı"); return; }
    if (R < 2) { op.warnings << QStringLiteral("Delik çapını girin"); return; }
    if (std::abs(t.width - p.keyWidth) > 0.005)
        op.warnings << QStringLiteral("Kalem genişliği %1 mm, kanal %2 mm: kanal kalem genişliğinde çıkar").arg(t.width).arg(p.keyWidth);
    if (t.dia > p.keyBore + 1e-3) op.warnings << QStringLiteral("Kalem en az Ø%1 deliğe girer, delik Ø%2").arg(t.dia).arg(p.keyBore);
    if (t.depthMax < p.keyDepth - 1e-3) op.warnings << QStringLiteral("Kalemin ağız boyu %1 mm, kanal derinliği %2 mm").arg(t.depthMax).arg(p.keyDepth);
    if (job.profile.valid()) {
        const bool through = p.keyZ1 <= job.profile.zMin + 1e-6;
        const double end = through ? 0 : job.profile.innerAt(p.keyZ1 - 0.3);
        if (!through && end < R + p.keyDepth - 0.05)
            op.warnings << QStringLiteral("Kanalın sonu kapalı: kalemin çıkacağı boşaltma kanalı yok (Z%1)").arg(p.keyZ1);
        const double bore = job.profile.innerAt((p.keyZ0 + p.keyZ1) / 2);
        if (bore > 0.5 && std::abs(bore - R) > 0.05) op.warnings << QStringLiteral("Parçada delik Ø%1, işlemde Ø%2").arg(2 * bore, 0, 'f', 2).arg(p.keyBore, 0, 'f', 2);
    }
    const double front = std::max(p.keyZ0, 0.0) + (p.keyZ0 > -1e-6 ? job.stock.faceAllow : 0.0);
    // Kalemin düz ağzı önce köşeleriyle değer: ilk vuruş delik tepesinden değil, kirişten başlar
    const double hw = std::min(t.width / 2, R * 0.95), touch = std::sqrt(R * R - hw * hw);
    const double zs = front + p.clearance, back = touch - std::min(0.5, touch / 4), total = R + p.keyDepth - touch;
    const double step = std::max(0.01, p.keyStep);
    const int cuts = std::max(1, int(std::ceil(total / step - 1e-9))), count = std::clamp(p.holeCount, 1, 60);
    for (int s = 0; s < count; ++s) {
        const double c = p.startAngle + 360.0 * s / count;
        add(op, Move::Rapid, zs + 5, back, 100, c);
        add(op, Move::Rapid, zs, back, 100, c);
        for (int i = 1; i <= cuts + std::max(0, p.springPasses); ++i) {
            const double r = touch + total * std::min(i, cuts) / cuts;
            add(op, Move::Rapid, zs, r, 100, c);
            add(op, Move::Feed, p.keyZ1, r, 100, c);
            add(op, Move::Rapid, p.keyZ1, back, 100, c);
            add(op, Move::Rapid, zs, back, 100, c);
        }
        add(op, Move::Rapid, zs + 5, back, 100, c);
    }
}

}  // namespace lathe
