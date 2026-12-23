#include "MachineModel.h"
#include "MillMachine.h"

#include "Lathe.h"
#include "MeshBuild.h"
#include "Tool.h"
#include "ToolMesh.h"

#include <algorithm>
#include <cmath>

namespace machine {

namespace {
constexpr double kPi = 3.14159265358979323846;
const QVector3D cWhite(0.90f, 0.91f, 0.92f), cGrey(0.58f, 0.61f, 0.65f), cDark(0.22f, 0.24f, 0.27f), cCast(0.36f, 0.38f, 0.41f);
const QVector3D cBlue(0.12f, 0.38f, 0.72f), cSteel(0.76f, 0.78f, 0.81f), cGround(0.86f, 0.88f, 0.90f), cBlack(0.10f, 0.11f, 0.12f);
const QVector3D cVise(0.20f, 0.26f, 0.44f), cScreen(0.20f, 0.42f, 0.55f), cGold(0.86f, 0.68f, 0.22f), cGoldDark(0.55f, 0.42f, 0.12f);
const QVector3D cHolder(0.80f, 0.80f, 0.76f), cOrange(0.88f, 0.42f, 0.08f);

QVector3D V(double x, double y, double z) { return QVector3D(float(x), float(y), float(z)); }

bool cylBox(double cx, double cy, double z0, double z1, double r, const Bounds &b) {
    if (z1 < b.min.z() || z0 > b.max.z()) return false;
    const double qx = std::clamp(cx, double(b.min.x()), double(b.max.x())), qy = std::clamp(cy, double(b.min.y()), double(b.max.y()));
    return (qx - cx) * (qx - cx) + (qy - cy) * (qy - cy) < r * r;
}
bool boxBox(const Bounds &a, const Bounds &b) {
    return a.min.x() < b.max.x() && a.max.x() > b.min.x() && a.min.y() < b.max.y() && a.max.y() > b.min.y() && a.min.z() < b.max.z() && a.max.z() > b.min.z();
}
Bounds bx(const QVector3D &c, const QVector3D &s) {
    Bounds b;
    b.expand(c - s * 0.5f);
    b.expand(c + s * 0.5f);
    return b;
}

// Helisli şeritli kesici (yerel +Z ekseni boyunca, z0..z1, yarıçap R)
void fluted(MeshBuild &b, double R, double z0, double z1, int flutes, double helixDeg = 35) {
    const int na = std::max(48, flutes * 12), nz = std::max(2, int((z1 - z0) / 1.5));
    const double tw = std::tan(helixDeg * kPi / 180.0) / std::max(0.5, R);
    for (int j = 0; j < nz; ++j) {
        const double za = z0 + (z1 - z0) * j / nz, zb = z0 + (z1 - z0) * (j + 1) / nz;
        for (int i = 0; i < na; ++i) {
            const double a0 = 2 * kPi * i / na, a1 = 2 * kPi * (i + 1) / na;
            double u = std::fmod(((a0 + a1) / 2 - (za + zb) / 2 * tw) * flutes / (2 * kPi), 1.0);
            if (u < 0) u += 1;
            const bool g = u > 0.62;
            const double r = g ? R * 0.985 : R;
            const QVector3D col = g ? cGoldDark : cGold;
            const QVector3D n0(float(std::cos(a0)), float(std::sin(a0)), 0), n1(float(std::cos(a1)), float(std::sin(a1)), 0);
            b.tri(V(r * std::cos(a0), r * std::sin(a0), za), V(r * std::cos(a1), r * std::sin(a1), za), V(r * std::cos(a1), r * std::sin(a1), zb), n0, n1, n1, col);
            b.tri(V(r * std::cos(a0), r * std::sin(a0), za), V(r * std::cos(a1), r * std::sin(a1), zb), V(r * std::cos(a0), r * std::sin(a0), zb), n0, n1, n0, col);
        }
    }
    b.revolve({{0, z0}, {R, z0}}, 48, cGold);
}
}  // namespace

// ===================================================================== Freze
double Fixture::gripFor(const Bounds &stock) const { return grip > 0 ? grip : std::clamp(double(stock.size().z()) * 0.4, 5.0, 30.0); }

QJsonObject Fixture::toJson() const {
    return {{"kind", int(kind)}, {"name", name}, {"jawWidth", jawWidth}, {"jawHeight", jawHeight}, {"jawThick", jawThick}, {"maxOpen", maxOpen},
            {"bodyHeight", bodyHeight}, {"bodyLength", bodyLength}, {"grip", grip}, {"turned", turned}, {"count", count}, {"spacing", spacing},
            {"clampHeight", clampHeight}, {"clampLength", clampLength}, {"clampWidth", clampWidth}, {"tableGap", tableGap}};
}

Fixture Fixture::fromJson(const QJsonObject &o) {
    Fixture f;
    auto d = [&](const char *k, double &v, double lo, double hi) { v = std::clamp(o.value(QLatin1String(k)).toDouble(v), lo, hi); };
    f.kind = Kind(std::clamp(o.value("kind").toInt(0), 0, 3));
    f.name = o.value("name").toString();
    d("jawWidth", f.jawWidth, 10, 1000); d("jawHeight", f.jawHeight, 5, 300); d("jawThick", f.jawThick, 3, 150); d("maxOpen", f.maxOpen, 10, 1200);
    d("bodyHeight", f.bodyHeight, 10, 400); d("bodyLength", f.bodyLength, 50, 1500); d("grip", f.grip, 0, 300); d("spacing", f.spacing, 20, 1000);
    d("clampHeight", f.clampHeight, 3, 200); d("clampLength", f.clampLength, 10, 300); d("clampWidth", f.clampWidth, 10, 200); d("tableGap", f.tableGap, 0, 300);
    f.turned = o.value("turned").toBool();
    f.count = std::clamp(o.value("count").toInt(1), 1, 4);
    return f;
}

QStringList fixtureIssues(const Bounds &sb, const Fixture &f) {
    QStringList out;
    if (!sb.valid || f.kind != Fixture::Vise) return out;
    const QVector3D s = sb.size();
    const double open = f.turned ? s.x() : s.y(), along = f.turned ? s.y() : s.x(), g = f.gripFor(sb);
    const auto n = [](double v) { return QString::number(v, 'f', std::abs(v - std::round(v)) < 0.05 ? 0 : 1); };
    if (open > f.maxOpen + 1e-6) out << QStringLiteral("Kütük mengeneye sığmıyor: ağız %1 mm açılıyor, kütük %2 mm.").arg(n(f.maxOpen), n(open));
    if (g > f.jawHeight + 1e-6) out << QStringLiteral("Tutma derinliği (%1 mm) çene yüksekliğinden (%2 mm) fazla: kütük raya oturur.").arg(n(g), n(f.jawHeight));
    if (g < 3) out << QStringLiteral("Tutma derinliği çok az (%1 mm).").arg(n(g));
    if (g >= s.z() - 1e-6) out << QStringLiteral("Çeneler kütüğün üst yüzünü geçiyor (kütük %1 mm).").arg(n(s.z()));
    if (f.count > 1 && (f.count - 1) * f.spacing > along) out << QStringLiteral("Dıştaki mengeneler kütüğün dışında kalıyor: ara %1 mm, kütük %2 mm.").arg(n(f.spacing), n(along));
    return out;
}

MillMachine buildMill(const Bounds &sbIn, const Fixture &fixture) {
    MillMachine M;
    M.parts.resize(MillMachine::PartCount);
    Bounds sb = sbIn;
    if (!sb.valid) {
        sb.expand({-50, -50, -30});
        sb.expand({50, 50, 0});
    }
    const QVector3D sc = sb.center(), ss = sb.size();
    Fixture fx = fixture;
    if (fx.kind == Fixture::Auto) {
        const Fixture std;
        fx = Fixture();
        fx.kind = ss.y() <= std.maxOpen && ss.x() <= 700 ? Fixture::Vise : Fixture::Clamps;
    }
    M.vise = fx.kind == Fixture::Vise;
    double TT, jawTop = 0;
    if (M.vise) {
        jawTop = sb.min.z() + fx.gripFor(sb);
        TT = jawTop - fx.jawHeight - fx.bodyHeight;
    } else
        TT = sb.min.z() - (fx.kind == Fixture::Clamps ? fx.tableGap : 0);
    M.tableTop = TT;
    M.tableCenter = V(sc.x(), sc.y(), TT);
    const double tx = sc.x(), ty = sc.y();

    // --- Tabla + mengene (parçayla sabit)
    {
        MeshBuild b(M.parts[MillMachine::Table]);
        b.cbox(V(tx, ty, TT - 37), V(1380, 600, 50), 6, cCast);
        const double slotY[] = {-200, -100, 0, 100, 200};
        const double sw = 18;
        std::vector<double> e = {-300};
        for (double s : slotY) { e.push_back(s - sw / 2); e.push_back(s + sw / 2); }
        e.push_back(300);
        for (size_t i = 0; i + 1 < e.size(); i += 2) b.box(V(tx, ty + (e[i] + e[i + 1]) / 2, TT - 6), V(1200, e[i + 1] - e[i], 12), cGround);
        for (double s : slotY) b.box(V(tx, ty + s, TT - 10), V(1200, sw, 4), cBlack);
        for (int s = -1; s <= 1; s += 2) b.cbox(V(tx + s * 660, ty, TT - 20), V(60, 600, 40), 5, cCast);
        M.fixed.push_back({QStringLiteral("Tabla"), bx(V(tx, ty, TT - 31), V(1380, 600, 62))});
        if (M.vise) {
            // Yerel eksenler: x = çene genişliği, y = ağız açıklığı. turned: 90° döner
            const double open = fx.turned ? ss.x() : ss.y(), along = fx.turned ? ss.y() : ss.x();
            const double railZ = TT + fx.bodyHeight, W = fx.jawWidth, bodyH = fx.bodyHeight - 4;
            const double back = 45, baseLen = std::max(fx.bodyLength, open + 2 * (fx.jawThick + back));
            const QMatrix4x4 world = b.xf;
            for (int v = 0; v < fx.count; ++v) {
                const double off = (v - (fx.count - 1) / 2.0) * fx.spacing;
                b.xf = world;
                b.xf.translate(float(tx), float(ty), 0);
                if (fx.turned) b.xf.rotate(90, 0, 0, 1);
                b.xf.translate(float(off), 0, 0);
                auto block = [&](const QString &name, const QVector3D &c, const QVector3D &s) {
                    const QVector3D cw = fx.turned ? V(tx - c.y(), ty + c.x() + off, c.z()) : V(tx + c.x() + off, ty + c.y(), c.z());
                    M.fixed.push_back({name, bx(cw, fx.turned ? V(s.y(), s.x(), s.z()) : s)});
                };
                b.cbox(V(0, 0, TT + bodyH / 2), V(W, baseLen, bodyH), 6, cVise);
                b.box(V(0, 0, railZ - 2), V(W * 0.85, baseLen - 50, 4), cGround);
                block(QStringLiteral("Mengene gövdesi"), V(0, 0, TT + bodyH / 2), V(W, baseLen, bodyH));
                const double jh = fx.jawHeight + std::min(7.0, bodyH / 2);
                for (int s = -1; s <= 1; s += 2) {
                    const double yj = s * (open / 2 + fx.jawThick / 2), yb = s * (open / 2 + fx.jawThick + back / 2);
                    b.cbox(V(0, yb, (railZ - 4 + jawTop) / 2), V(W, back, jawTop - railZ + 4), 5, cVise);
                    b.box(V(0, yj, jawTop - jh / 2), V(W - 6, fx.jawThick, jh), cSteel);
                    for (double z = jawTop - 4; z > railZ + 2; z -= 5.8) b.box(V(0, yj - s * (fx.jawThick / 2 + 0.1), z), V(W - 6, 0.6, 1.2), cGrey);  // çene dişleri
                    for (int k = -1; k <= 1; k += 2) b.box(V(k * W * 0.28, yb - s * (back / 2 + 0.2), railZ + fx.jawHeight * 0.65), V(14, 1, 14), cBlack);
                    block(QStringLiteral("Mengene çenesi"), V(0, yj, jawTop - jh / 2), V(W - 6, fx.jawThick, jh));
                    block(QStringLiteral("Mengene çenesi"), V(0, yb, (railZ - 4 + jawTop) / 2), V(W, back, jawTop - railZ + 4));
                }
                // paraleller
                const double ph = sb.min.z() - railZ;
                if (ph > 1)
                    for (int s = -1; s <= 1; s += 2) b.box(V(0, s * open * 0.3, railZ + ph / 2), V(std::min(along, W - 6), 8, ph), cGround);
                // mil, kol (operatör tarafı)
                const QMatrix4x4 keep = b.xf;
                const double zs = TT + bodyH * 0.53;
                b.xf.translate(0, float(-baseLen / 2), float(zs));
                b.xf.rotate(90, 1, 0, 0);
                b.cyl(18, 0, 60, 24, cGround);
                b.cyl(28, 60, 90, 6, cDark);
                b.xf = keep;
                b.box(V(60, -baseLen / 2 - 80, zs), V(220, 16, 16), cGround);
                b.xf.translate(165, float(-baseLen / 2 - 80), float(zs));
                b.xf.rotate(90, 1, 0, 0);
                b.cyl(12, 0, 60, 16, cBlack);
                b.xf = keep;
                for (int s = -1; s <= 1; s += 2) b.box(V(s * (W / 2 + 32), 0, TT + 10), V(60, 100, 20), cDark);
            }
            b.xf = world;
        } else if (fx.kind == Fixture::Clamps) {
            // yanlardan pabuçlar: kütüğün alt kenarına basar
            const double ch = std::min(ss.z() * 0.5 + fx.tableGap, fx.clampHeight + fx.tableGap);
            for (int s = -1; s <= 1; s += 2) {
                const double x = s > 0 ? sb.max.x() + fx.clampLength / 2 + 5 : sb.min.x() - fx.clampLength / 2 - 5;
                b.box(V(x, ty, TT + ch / 2), V(fx.clampLength, fx.clampWidth, ch), cDark);
                const QMatrix4x4 keep = b.xf;
                b.xf.translate(float(x), float(ty), 0);
                b.cyl(8, TT + ch, TT + ch + 22, 12, cGround);
                b.xf = keep;
                M.fixed.push_back({QStringLiteral("Pabuç"), bx(V(x, ty, TT + (ch + 22) / 2), V(fx.clampLength, fx.clampWidth, ch + 22))});
            }
            if (fx.tableGap > 1)
                for (int s = -1; s <= 1; s += 2) b.box(V(tx + s * ss.x() * 0.35, ty, TT + fx.tableGap / 2), V(30, std::max(10.0, double(ss.y())), fx.tableGap), cGround);
        }
    }
    // --- Kızak (Y'de tablayla, X'te iş miliyle): yerel x iş mili, y tabla ortası
    {
        MeshBuild b(M.parts[MillMachine::Saddle]);
        b.cbox(V(0, 0, TT - 135), V(980, 820, 110), 10, cCast);
        for (int s = -1; s <= 1; s += 2) b.box(V(0, s * 220, TT - 72), V(1200, 45, 20), cGround);
        for (int x = -1; x <= 1; x += 2)
            for (int y = -1; y <= 1; y += 2) b.box(V(x * 330, y * 300, TT - 200), V(100, 120, 40), cDark);
        // X körükleri (tabla iki yanında)
        for (int s = -1; s <= 1; s += 2)
            for (int k = 0; k < 10; ++k) b.box(V(s * (720 + k * 26), 0, TT - 70), V(14, 560, 30), k % 2 ? cDark : cBlack);
    }
    // --- Gövde + kolon + magazin + pano: yerel orijin iş mili ekseni
    {
        MeshBuild b(M.parts[MillMachine::Column]);
        b.cbox(V(0, 250, TT - 890), V(2300, 2500, 120), 15, cDark);
        b.cbox(V(0, 300, TT - 530), V(1700, 2100, 600), 30, cCast);
        b.cbox(V(0, 250, TT - 260), V(2200, 2300, 60), 10, cGrey);
        for (int s = -1; s <= 1; s += 2) {
            b.box(V(s * 330, 100, TT - 210), V(45, 1800, 40), cGround);
            b.box(V(s * 330, 100, TT - 223), V(70, 1800, 18), cDark);
        }
        // Y körükleri
        for (int k = 0; k < 12; ++k) b.box(V(0, -560 - k * 28, TT - 205), V(900, 14, 40), k % 2 ? cDark : cBlack);
        b.cbox(V(0, 1060, TT + 875), V(1150, 820, 2250), 30, cWhite);
        b.cbox(V(0, 760, TT - 50), V(1000, 300, 400), 20, cCast);
        for (int s = -1; s <= 1; s += 2) b.cbox(V(s * 560, 1060, TT + 750), V(60, 700, 2000), 15, cGrey);
        b.cbox(V(0, 1060, TT + 2040), V(1180, 850, 80), 15, cBlue);
        for (int s = -1; s <= 1; s += 2) b.box(V(s * 300, 640, TT + 900), V(50, 40, 2000), cGround);
        // Z körüğü (kafa altında kolon önü)
        for (int k = 0; k < 14; ++k) b.box(V(0, 655, TT + 60 + k * 30), V(520, 20, 16), k % 2 ? cDark : cBlack);
        // takım magazini (24 cep)
        QMatrix4x4 keep = b.xf;
        b.xf.translate(-830, 800, float(TT + 1100));
        b.xf.rotate(90, 0, 1, 0);
        b.cyl(470, -150, 150, 64, cWhite);
        b.cyl(480, 150, 174, 64, cBlue);
        for (int i = 0; i < 24; ++i) {
            const double a = 2 * kPi * i / 24;
            b.box(V(440 * std::cos(a), 440 * std::sin(a), -170), V(56, 56, 40), cDark);
        }
        b.xf = keep;
        b.cbox(V(-830, 800, TT + 400), V(120, 120, 700), 20, cGrey);
        // kumanda panosu (ön sağ)
        b.cbox(V(1250, -700, TT + 450), V(500, 120, 700), 15, cDark);
        b.box(V(1250, -762, TT + 560), V(380, 4, 260), cScreen);
        b.box(V(1250, -762, TT + 300), V(400, 4, 200), cGrey);
        b.box(V(1440, -764, TT + 180), V(40, 6, 40), V(0.85, 0.1, 0.1));
        // ışıklı kule
        for (int k = 0; k < 3; ++k) b.cyl(40, TT + 2100 + k * 70, TT + 2165 + k * 70, 24, k == 0 ? V(0.1, 0.65, 0.25) : k == 1 ? V(0.95, 0.75, 0.0) : V(0.85, 0.1, 0.1));
    }
    // --- Kafa (Z): yerel orijin iş mili burnu (mastar hattı)
    {
        MeshBuild b(M.parts[MillMachine::Head]);
        // iş mili burnu Ø190 (BT40 kartuş), ön yüzde bilezik
        b.revolve({{0, 150}, {95, 150}, {95, 10}, {88, 0}, {70, 0}}, 64, cWhite);
        b.revolve({{70, 0}, {70, -1}, {33, -1}, {33, 0}}, 64, cGround);
        for (int s = -1; s <= 1; s += 2) b.box(V(s * 58, 0, -8), V(26, 30, 16), cDark);
        b.cbox(V(0, 40, 230), V(420, 420, 160), 40, cWhite);
        b.cbox(V(0, 300, 560), V(560, 760, 820), 40, cWhite);
        b.cbox(V(0, 300, 900), V(580, 780, 60), 20, cBlue);
        QMatrix4x4 keep = b.xf;
        b.xf.translate(0, 250, 0);
        b.cyl(130, 990, 1350, 48, cDark);
        for (int i = 0; i < 16; ++i) {
            const double a = 2 * kPi * i / 16;
            QMatrix4x4 k2 = b.xf;
            b.xf.rotate(float(a * 180 / kPi), 0, 0, 1);
            b.box(V(136, 0, 1170), V(26, 6, 320), cDark);
            b.xf = k2;
        }
        b.cyl(140, 1350, 1380, 48, cBlue);
        b.xf = keep;
        // soğutma hortumları (loc-line): burun çevresinden takıma doğru
        for (int h = 0; h < 2; ++h) {
            const double a = h ? 2.4 : 0.6;
            const QVector3D p0 = V(110 * std::cos(a), 110 * std::sin(a), 40), p1 = V(60 * std::cos(a), 60 * std::sin(a), -70);
            const int nseg = 8;
            for (int k = 0; k < nseg; ++k) {
                const QVector3D c = p0 + (p1 - p0) * (float(k) + 0.5f) / nseg;
                QMatrix4x4 k2 = b.xf;
                b.xf.translate(c);
                b.revolve({{0, -6}, {5, -6}, {7, -3}, {7, 3}, {5, 6}, {0, 6}}, 16, k == nseg - 1 ? cOrange : V(0.16, 0.38, 0.82));
                b.xf = k2;
            }
        }
    }
    // sığdırma kutusu: çalışma alanı (tabla, mengene, kafa altı); tezgahın tamamı için uzaklaştırılır
    M.fit.expand(V(tx - 720, ty - 450, TT - 250));
    M.fit.expand(V(tx + 720, ty + 650, TT + 700));
    return M;
}

std::vector<QMatrix4x4> millTransforms(const MillMachine &m, const QVector3D &tip, double gauge) {
    std::vector<QMatrix4x4> x(MillMachine::PartCount);
    x[MillMachine::Saddle].translate(tip.x(), m.tableCenter.y(), 0);
    x[MillMachine::Column].translate(tip.x(), tip.y(), 0);
    x[MillMachine::Head].translate(tip.x(), tip.y(), float(tip.z() + gauge));
    return x;
}

QStringList millHits(const MillMachine &m, const QVector3D &tip, const Tool &t) {
    QStringList out;
    auto add = [&](const QString &s) { if (!out.contains(s)) out << s; };
    const double R = std::max(0.05, t.diameter / 2.0), flute = std::max(t.fluteLength, 0.5), stick = std::max(t.stickout, flute);
    const double shR = std::max(0.3, t.shankDiameter / 2.0);
    const AkkoBt40Er &ak = akkoHolderFor(t);
    const double g = stick + ak.lpr, z = tip.z();
    struct Seg { QString n; double z0, z1, r; };
    const Seg segs[] = {
        {QStringLiteral("Kesici"), z, z + flute, R},
        {QStringLiteral("Şaft"), z + flute, z + stick, shR},
        {QStringLiteral("Tutucu"), z + stick, z + g - 27, ak.bd / 2},
        {QStringLiteral("Tutucu flanşı"), z + g - 27, z + g, 31.75},
        {QStringLiteral("İş mili burnu"), z + g, z + g + 150, 95},
    };
    for (const Seg &s : segs)
        for (const auto &f : m.fixed)
            if (cylBox(tip.x(), tip.y(), s.z0 + 0.01, s.z1, s.r, f.b)) add(QStringLiteral("%1 – %2").arg(s.n, f.name));
    const Bounds heads[] = {bx(V(tip.x(), tip.y() + 40, z + g + 230), V(420, 420, 160)), bx(V(tip.x(), tip.y() + 300, z + g + 560), V(560, 760, 820))};
    for (const Bounds &h : heads)
        for (const auto &f : m.fixed)
            if (boxBox(h, f.b)) add(QStringLiteral("Kafa – %1").arg(f.name));
    const double dx = tip.x() - m.tableCenter.x(), dy = tip.y() - m.tableCenter.y(), nose = z + g - m.tableTop;
    if (std::abs(dx) > m.travelX / 2) add(QStringLiteral("X stroku aşıldı (tabla ortasından %1 mm)").arg(dx, 0, 'f', 0));
    if (std::abs(dy) > m.travelY / 2) add(QStringLiteral("Y stroku aşıldı (tabla ortasından %1 mm)").arg(dy, 0, 'f', 0));
    if (nose < m.noseMin) add(QStringLiteral("Z alt sınırı: iş mili burnu tablaya %1 mm").arg(nose, 0, 'f', 0));
    if (nose > m.noseMax) add(QStringLiteral("Z üst stroku aşıldı (burun tabladan %1 mm)").arg(nose, 0, 'f', 0));
    return out;
}

// ===================================================================== Torna
namespace {
// Lathe3D ekseni: dünya X = torna Z, Z = yarıçap (taret yönü), Y teğet. Takım düzlemi (z, r) -> dünya (X, Z)
QMatrix4x4 planeXf() {
    // yerel x -> X, yerel y -> Z, yerel z -> -Y (sap gövdesi talaş yüzünün arkasında)
    return QMatrix4x4(1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, 0, 0, 0, 1);
}
// Yerel +Z eksenini dünya +X'e çeviren
QMatrix4x4 axisX() {
    QMatrix4x4 m;
    m.rotate(90, 0, 1, 0);
    return m;
}

// Kalemin taret diskine bağlanışı (disk koordinatı: merkez orijinde, eksen X, istasyon yönü -Z, disk X ±60)
struct Mount {
    double ox = 0;     // uç, disk merkezine göre eksen (X) yönünde
    double reach = 0;  // uç, disk çevresinin altında (disk merkezinden TR + reach)
    bool axial = false;
    double axisR = 0;  // eksenel takım: sap ekseninin uca göre yarıçap konumu
    double dia = 25;
    // bağlama bloğu (disk koordinatında): X aralığı, disk çevresinden aşağı yükseklik, genişlik (Y)
    double bx0 = -48, bx1 = 48, bh = 50, bw = 90;
};
constexpr double kTR = 195;     // disk yarıçapı
constexpr double kFront = -105; // eksenel tutucu bloğunun ön yüzü (disk ön yüzünden 45 önde)
double liveStick(const lathe::Tool &t) { return std::max((t.endMill ? std::max(2.0, t.fluteLen) : std::max(5.0, t.dia * 3)) + 12, 30.0); }
Mount mountOf(const lathe::Tool &t) {
    using lathe::ToolKind;
    Mount m;
    const double b = std::max(1.0, t.shankB), L = std::max(20.0, t.holderL), f = std::max(0.0, t.holderF);
    // eksenel: sap ekseni disk çevresinden ra aşağıda; blok ekseni sarar
    auto axial = [&](double dia, double axisR, double holdStart) {
        m.axial = true;
        m.dia = dia;
        m.axisR = axisR;
        const double ra = dia / 2 + 22;
        m.reach = ra + axisR;                 // uç = eksen − axisR
        m.ox = kFront - holdStart;            // tutucunun başladığı yer blok ön yüzünde
        m.bx0 = kFront;
        m.bx1 = 55;
        m.bh = ra + dia / 2 + 14;
        m.bw = dia + 44;
    };
    switch (t.kind) {
    case ToolKind::IDTurn:
    case ToolKind::IDThread:
    case ToolKind::IDGroove:
        // bara: arka ucu bloğun arkasında, bloktan dışarı uzanan boy = L − 160
        axial(b, -f, std::max(L - (55 - kFront), std::min(L - 20, 3 * b)));
        break;
    case ToolKind::Drill:
    case ToolKind::CenterDrill:
        axial(b, 0, 40);  // matkap gövdesi 0..40, tutucu 40'tan sonra blokta
        break;
    case ToolKind::LiveAxial:
        axial(42, 0, liveStick(t) + 20);  // ER somunu bloğun ön yüzünde
        break;
    case ToolKind::LiveRadial: {
        // radyal tahrikli: somun bloğun alt yüzünde, gövde blok içinde
        m.bh = 60;
        m.bw = 90;
        m.bx0 = -50;
        m.bx1 = 50;
        m.reach = liveStick(t) + 20 + m.bh;
        m.ox = 0;
        break;
    }
    default:
        m.ox = -(f - b / 2);
        m.reach = L - 45;
        break;
    }
    return m;
}

// Tahrikli takım: kesici (ayrı ağ, döner) + ER25 somun + gövde. Yerel: uç orijinde, takım ekseni +Z
void liveTool(const lathe::Tool &t, MeshBuild &body, MeshBuild *cutter) {
    const double R = std::max(0.5, t.dia / 2), fl = t.endMill ? std::max(2.0, t.fluteLen) : std::max(5.0, t.dia * 3);
    const double stick = std::max(fl + 12, 30.0);
    if (cutter) {
        if (t.endMill) fluted(*cutter, R, 0, fl, 3);
        else {
            const double cone = R / std::tan(std::clamp(t.pointAngle, 60.0, 179.0) / 2 * kPi / 180);
            cutter->revolve({{0, 0}, {R, cone}}, 32, cGold);
            fluted(*cutter, R, cone, fl, 2, 30);
        }
        cutter->revolve({{R, fl}, {R * 0.97, fl}, {R * 0.97, stick + 1}, {0, stick + 1}}, 32, cSteel);
    }
    body.revolve({{0, stick}, {17.5, stick}, {21, stick + 2.5}, {21, stick + 18}, {19, stick + 20}, {17, stick + 20}}, 48, V(0.66, 0.69, 0.73));
    for (int i = 0; i < 6; ++i) {
        QMatrix4x4 k = body.xf;
        body.xf.rotate(float(60 * i), 0, 0, 1);
        body.box(V(20.6, 0, stick + 9), V(2, 5, 8), cDark);
        body.xf = k;
    }
    body.revolve({{17, stick + 20}, {17, stick + 34}, {24, stick + 38}, {24, stick + 52}, {0, stick + 52}}, 48, cSteel);
}
}  // namespace

Mesh latheToolSolid(const lathe::Tool &t, bool withCutter) {
    using lathe::ToolKind;
    Mesh m;
    MeshBuild b(m);
    const double sg = t.isInternal() ? -1.0 : 1.0;
    const double bS = std::max(1.0, t.shankB), H = std::max(1.0, t.shankH);
    if (t.isLive()) {
        if (t.kind == ToolKind::LiveAxial) b.xf = axisX();
        liveTool(t, b, withCutter ? &b : nullptr);
        return m;
    }
    if (t.kind == ToolKind::Drill || t.kind == ToolKind::CenterDrill) {
        b.xf = axisX();
        const double R = std::max(0.5, t.dia / 2);
        const double cone = R / std::tan(std::clamp(t.pointAngle, 60.0, 179.0) / 2 * kPi / 180);
        b.revolve({{0, 0}, {R, cone}}, 32, cGold);
        fluted(b, R, cone, 40, 2, 30);
        b.revolve({{R, 40}, {bS / 2, 40}, {bS / 2, 40 + std::max(20.0, t.holderL)}, {0, 40 + std::max(20.0, t.holderL)}}, 48, cHolder);
        return m;
    }
    b.xf = planeXf();
    // kesici uç (talaş yüzü Y = 0'ın biraz üstünde)
    b.prism(t.shape2D(), -0.3, 4.76, cGold);
    const auto hp = t.holder2D();
    if (t.isInternal()) {
        // yuvarlak bara: eksen (z, r = -f), Y = 0; baş kısmı yarım (talaş yüzü açık)
        const double f = std::max(0.0, t.holderF), L = std::max(20.0, t.holderL), c = sg * f;
        double z0 = std::max(1.0, 0.25 * std::max(t.edgeLen, 4.0));
        if (t.kind == ToolKind::IDGroove && !hp.empty()) {
            b.prism(hp.front(), 0, std::min(H, bS) * 0.45, cHolder);
            z0 = hp.front()[1].x();
        }
        const double headL = std::max(bS * 1.4, 18.0);
        QMatrix4x4 keep = b.xf;
        b.xf = QMatrix4x4();
        b.xf.translate(0, 0, float(c));
        b.xf = b.xf * axisX();
        // yerel Z = dünya X; yerel X = dünya -Z, yerel Y = dünya Y: arka yarı (Y < 0) açı aralığı pi..2pi
        b.revolve({{0, z0 + headL}, {bS / 2, z0 + headL}, {bS / 2, L}, {0, L}}, 48, cHolder);
        b.revolve({{bS / 2, z0 + 1}, {bS / 2, z0 + headL}}, 48, cHolder, kPi, 2 * kPi);
        b.revolve({{0, z0 + 1}, {bS / 2, z0 + 1}}, 48, cHolder, kPi, 2 * kPi);
        b.xf = keep;
        // kesit düzlemi (Y = 0) ve uç burnu
        b.prism({{z0 + 1, c - bS / 2}, {z0 + headL, c - bS / 2}, {z0 + headL, c + bS / 2}, {z0 + 1, c + bS / 2}}, 0, 0.2, cHolder);
        b.prism({{0.8, -0.3 * sg}, {z0 + headL * 0.6, c * 0.2}, {z0 + headL * 0.8, c}, {z0 + 1, c}}, 0.2, bS * 0.35, cHolder);
        return m;
    }
    // dış kalemler: kafa + sap prizmaları (Akko PCLNR 2525M12 vb. ölçüler: f = WF, l1 = LF, h = H, b = B)
    for (size_t i = 0; i < hp.size(); ++i) b.prism(hp[i], 0.0, H, cHolder);
    // uç vidası / kol (P tipi: merkez vida; C/D: üst pabuç)
    {
        const lathe::Poly sh = t.shape2D();
        double cz = 0, cr = 0;
        for (const QPointF &q : sh) { cz += q.x(); cr += q.y(); }
        if (!sh.empty()) { cz /= double(sh.size()); cr /= double(sh.size()); }
        const QString h = t.holder.toUpper();
        QMatrix4x4 keep = b.xf;
        b.xf.translate(float(cz), float(cr), -0.3f);
        b.xf.rotate(180, 1, 0, 0);  // yerel +Z -> dünya +Y (talaş yüzünden dışarı)
        if (h.startsWith('C') || h.startsWith('D') || h.startsWith('M')) {
            b.cbox(V(t.edgeLen * 0.25, 0, 2.2), V(t.edgeLen * 0.8, t.edgeLen * 0.6, 4.4), 1, cBlack);
            b.cyl(3, 4.4, 6.5, 6, cDark);
        } else
            b.cyl(std::max(2.0, t.edgeLen * 0.17), 0, 1.0, 6, cBlack);
        b.xf = keep;
    }
    return m;
}

void latheTurretMeshes(const std::vector<lathe::Tool> &tools, int active, Mesh &turret, Mesh &liveCutter) {
    turret = Mesh();
    liveCutter = Mesh();
    const double TR = kTR;
    const lathe::Tool *at = nullptr;
    for (const auto &t : tools)
        if (t.station == active) at = &t;
    const Mount ma = at ? mountOf(*at) : Mount{-12.5, 105, false, 0, 25};
    // disk koordinatından aktif uç koordinatına
    QMatrix4x4 toTip;
    toTip.translate(float(-ma.ox), 0, float(TR + ma.reach));
    MeshBuild b(turret);
    // disk (12 köşe, eksen X) + gövde
    b.xf = toTip * axisX();
    b.revolve({{0, -60}, {TR, -60}, {TR, 60}, {0, 60}}, 12, V(0.84, 0.86, 0.88));
    b.revolve({{0, 60}, {120, 60}, {120, 190}, {0, 190}}, 48, cGround);
    b.revolve({{0, 190}, {105, 190}, {105, 400}, {0, 400}}, 48, cDark);
    b.xf = toTip;
    b.cbox(V(330, 0, 260), V(360, 380, 320), 30, cWhite);
    b.cbox(V(250, 0, 470), V(800, 560, 70), 12, cCast);
    for (int i = 0; i < 12; ++i) {
        const int st = i + 1;
        const double ang = (st - (active > 0 ? active : 1)) * 30.0;
        QMatrix4x4 rs = toTip;
        rs.rotate(float(ang), 1, 0, 0);
        b.xf = rs;
        const lathe::Tool *tt = nullptr;
        for (const auto &t : tools)
            if (t.station == st) tt = &t;
        // istasyon cıvataları
        for (int s = -1; s <= 1; s += 2) b.box(V(-61, s * 35, -(TR - 30)), V(3, 12, 12), cBlack);
        if (!tt) continue;
        const Mount mk = mountOf(*tt);
        // bağlama bloğu (disk çevresine 5 mm gömülü)
        b.cbox(V((mk.bx0 + mk.bx1) / 2, 0, -(TR - 5 + (mk.bh + 5) / 2)), V(mk.bx1 - mk.bx0, mk.bw, mk.bh + 5), 6, cDark);
        if (tt->isLive()) {  // tahrik kutusu (blok arkasında)
            b.cbox(V(mk.axial ? 20 : 0, 0, -(TR - 5 + 10)), V(mk.axial ? 70 : 80, mk.bw * 0.8, 20), 4, cGrey);
        }
        QMatrix4x4 place = rs;
        place.translate(float(mk.ox), 0, float(-(TR + mk.reach)));
        Mesh solid = latheToolSolid(*tt, !(tt->isLive() && st == active));
        solid.transform(place);
        // transform yüz normallerini yeniledi; köşe normalleri de döndü
        turret.triangles.insert(turret.triangles.end(), solid.triangles.begin(), solid.triangles.end());
        turret.colors.insert(turret.colors.end(), solid.colors.begin(), solid.colors.end());
        turret.vnormals.insert(turret.vnormals.end(), solid.vnormals.begin(), solid.vnormals.end());
        if (tt->isLive() && st == active) {
            MeshBuild c(liveCutter);
            if (tt->kind == lathe::ToolKind::LiveAxial) c.xf = axisX();
            Mesh scratch;
            MeshBuild sb(scratch);
            liveTool(*tt, sb, &c);
        }
    }
}

LatheMachine buildLathe(const lathe::Stock &s, const std::vector<lathe::Tool> &tools, int active) {
    LatheMachine M;
    M.parts.resize(LatheMachine::PartCount);
    const double R = s.diameter / 2;
    const double cf = s.faceAllow - s.length - 4;  // ayna ön yüzü (çene arkası)
    const double jf = s.chuckZ();
    const double Rb = std::max(127.0, R + 45);
    const double h1 = std::clamp(Rb - R - 20, 8.0, 40.0);
    M.chuckFace = cf;
    M.jawFront = jf;
    M.chuckR = Rb;
    M.jawOuter = R + h1 + 14;
    // --- Gövde (sabit)
    {
        MeshBuild b(M.parts[LatheMachine::Body]);
        const double hx = cf - 115 - 80;
        b.xf = axisX();
        b.revolve({{0, hx - 40}, {175, hx - 40}, {175, hx + 40}, {160, hx + 80}, {0, hx + 80}}, 64, cWhite);
        b.xf = QMatrix4x4();
        b.cbox(V(hx - 430, 0, 20), V(780, 1000, 900), 40, cWhite);
        b.cbox(V(hx - 430, 0, 480), V(800, 1020, 60), 20, cBlue);
        QMatrix4x4 keep = b.xf;
        b.xf.translate(float(hx - 870), 0, 0);
        b.xf = b.xf * axisX();
        b.cyl(130, 0, 220, 48, cDark);
        b.xf = keep;
        // eğik yatak (45°), taban, talaş tavası
        b.xf.translate(float(s.faceAllow + 300), 600, -330);
        b.xf.rotate(45, 1, 0, 0);
        b.cbox(V(0, 0, 0), V(2700, 900, 160), 20, cCast);
        for (int k = -1; k <= 1; k += 2) b.box(V(0, k * 300, 90), V(2600, 50, 20), cGround);
        b.xf = keep;
        b.cbox(V(s.faceAllow + 100, 350, -600), V(3000, 1500, 720), 40, cCast);
        b.cbox(V(s.faceAllow + 100, 300, -1030), V(3300, 1900, 140), 20, cDark);
        b.xf.translate(float(s.faceAllow + 300), -120, -280);
        b.xf.rotate(float(-0.45 * 180 / kPi), 1, 0, 0);
        b.box(V(0, 0, 0), V(2800, 700, 20), V(0.30, 0.32, 0.35));
        b.xf = keep;
        // punta (geride)
        const double tx = std::max(s.faceAllow + 700, 600.0);
        b.cbox(V(tx + 160, 120, -60), V(460, 520, 420), 40, cWhite);
        b.cbox(V(tx + 160, 120, 170), V(470, 530, 40), 15, cBlue);
        b.xf.translate(float(tx - 310), 0, 0);
        b.xf = b.xf * axisX();
        b.cyl(50, 0, 280, 48, cGround);
        b.revolve({{0, -85}, {20, -55}, {32, -40}, {32, 0}, {0, 0}}, 32, cSteel);
        b.xf = keep;
        // pano (ön sağ)
        b.cbox(V(s.faceAllow + 1250, -700, 300), V(450, 120, 650), 15, cDark);
        b.box(V(s.faceAllow + 1250, -762, 420), V(340, 4, 240), cScreen);
        b.box(V(s.faceAllow + 1250, -762, 180), V(360, 4, 180), cGrey);
    }
    // --- Ayna (X ekseni etrafında döner)
    {
        MeshBuild b(M.parts[LatheMachine::Chuck]);
        b.xf = axisX();
        // yerel z = dünya X
        b.revolve({{0, cf - 115}, {Rb, cf - 115}, {Rb, cf - 12}, {Rb - 10, cf}, {std::min(55.0, R * 0.8), cf}, {std::min(55.0, R * 0.8), cf - 30}, {0, cf - 30}}, 96, cSteel);
        b.revolve({{Rb + 2, cf - 100}, {Rb + 2, cf - 60}}, 96, cDark);  // flanş bandı
        for (int j = 0; j < 3; ++j) {
            const double a = 90 + 120 * j;
            QMatrix4x4 k = QMatrix4x4();
            k.rotate(float(a), 1, 0, 0);
            b.xf = k;
            // dünya: X eksen, Z yarıçap
            const double jl = std::max(8.0, jf - cf);
            b.box(V(cf - 2, 0, (R + Rb) / 2 + 4), V(6, 34, Rb - R), cBlack);                        // T kanal
            b.box(V(cf + 6, 0, std::max(R + h1 + 10, Rb * 0.7)), V(14, 30, 34), cDark);             // ana çene
            b.box(V(cf + jl / 2, 0, R + h1 / 2), V(jl, 32, h1), cSteel);                             // ön basamak
            b.box(V(cf + std::max(6.0, jl * 0.45) / 2, 0, R + h1 + 7), V(std::max(6.0, jl * 0.45), 32, 14), cSteel);
            for (int k2 = 0; k2 < 2; ++k2) {
                QMatrix4x4 kk = b.xf;
                b.xf.translate(float(cf + std::max(6.0, jl * 0.45) + 0.1), 0, float(R + h1 + 3 + k2 * 9));
                b.xf = b.xf * axisX();
                b.cyl(4, 0, 2, 6, cBlack);
                b.xf = kk;
            }
        }
    }
    latheTurretMeshes(tools, active, M.parts[LatheMachine::Turret], M.parts[LatheMachine::LiveCutter]);
    // sığdırma: ayna, kütük, takım bölgesi
    M.fit.expand(V(cf - 60, -Rb, -Rb * 0.8));
    M.fit.expand(V(s.faceAllow + 160, Rb, Rb + 60));
    return M;
}

std::vector<QMatrix4x4> latheTransforms(const LatheMachine &, double z, double r, double chuckDeg, double liveDeg, const lathe::Tool *t) {
    std::vector<QMatrix4x4> x(LatheMachine::PartCount);
    x[LatheMachine::Chuck].rotate(float(chuckDeg), 1, 0, 0);
    QMatrix4x4 tur;
    tur.rotate(-45, 1, 0, 0);  // eğik yatak: taret arkadan-üstten gelir
    tur.translate(float(z), 0, float(r));
    x[LatheMachine::Turret] = tur;
    QMatrix4x4 live = tur;
    if (t && t->kind == lathe::ToolKind::LiveAxial) live.rotate(float(liveDeg), 1, 0, 0);
    else live.rotate(float(liveDeg), 0, 0, 1);
    x[LatheMachine::LiveCutter] = live;
    return x;
}

QStringList latheHits(const LatheMachine &m, const lathe::Tool &t, double z, double r) {
    QStringList out;
    auto add = [&](const QString &s) { if (!out.contains(s)) out << s; };
    auto check = [&](const lathe::Poly &p, const QString &who) {
        for (const QPointF &q : p) {
            const double pz = z + q.x(), pr = std::abs(r + q.y());
            if (pz < m.jawFront - 0.05 && pz > m.chuckFace - 0.05 && pr < m.jawOuter) add(QStringLiteral("%1 – Ayna çenesi").arg(who));
            else if (pz < m.chuckFace && pz > m.chuckFace - 115 && pr < m.chuckR) add(QStringLiteral("%1 – Ayna").arg(who));
        }
    };
    if (!t.isLive() && t.kind != lathe::ToolKind::Drill && t.kind != lathe::ToolKind::CenterDrill) check(t.shape2D(), QStringLiteral("Kesici uç"));
    for (const auto &hp : t.holder2D()) check(hp, QStringLiteral("Kalem tutucu"));
    const Mount ma = mountOf(t);
    const double dz = z - ma.ox, dr = r + m.discR + ma.reach;  // disk merkezi = uç − ox
    const double nearR = std::max(m.chuckR, m.jawOuter);
    if (dz - 60 < m.jawFront && dz + 60 > m.chuckFace - 115 && dr - m.discR < nearR) add(QStringLiteral("Taret – Ayna"));
    // bağlama bloğu: disk çevresinden bh aşağı (eksenel blok diskin önüne taşar)
    if (dz + ma.bx0 < m.jawFront && dz + ma.bx1 > m.chuckFace - 115 && dr - m.discR - ma.bh < nearR) add(QStringLiteral("Tutucu bloğu – Ayna"));
    return out;
}

}  // namespace machine
