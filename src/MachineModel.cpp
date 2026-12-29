#include "MachineModel.h"
#include "MillMachine.h"

#include "Lathe.h"
#include "MachineParts.h"
#include "MeshBuild.h"
#include "Tool.h"
#include "ToolMesh.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace machine {

namespace {
constexpr double kPi = 3.14159265358979323846;
// Boyalar ve sac yüzeyler (MachineParts.h malzemeleri), altta metal parçalar
const QVector3D cWhite = paint(0.86f, 0.875f, 0.89f), cPanel = paint(0.77f, 0.79f, 0.81f), cSeam = paint(0.50f, 0.52f, 0.55f);
const QVector3D cAnthracite = paint(0.17f, 0.19f, 0.22f), cCast = paint(0.36f, 0.385f, 0.415f), cGlass = paint(0.13f, 0.17f, 0.21f), cLight = paint(1.35f, 1.35f, 1.32f);
const QVector3D cGround = ground(0.80f, 0.82f, 0.845f), cBlack = matte(0.055f, 0.057f, 0.065f), cHose = matte(0.10f, 0.33f, 0.80f), cOrange = matte(0.90f, 0.40f, 0.06f);
const QVector3D cGrey(0.58f, 0.61f, 0.65f), cDark(0.30f, 0.32f, 0.35f), cSteel(0.76f, 0.78f, 0.81f), cVise(0.40f, 0.425f, 0.455f);
const QVector3D cGold(0.86f, 0.68f, 0.22f), cGoldDark(0.55f, 0.42f, 0.12f), cHolder(0.44f, 0.455f, 0.48f), cBrass(0.80f, 0.62f, 0.30f);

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
namespace {
// Wellon gövdesinde (tools/tezgah/wellon.js): tabla üstü, iş mili burnu ve hortum uçları
constexpr double kTableZ = 900, kNoseZ = 1160;
const QVector3D kHose[] = {{-62, -26, -110}, {62, -26, -110}};  // burna göre
}

Mesh millCoolant(double gauge) {
    Mesh m;
    MeshBuild b(m);
    for (const QVector3D &from : kHose) {
        const QVector3D to = V(from.x() * 0.03, from.y() * 0.03, -std::max(gauge, 118.0) + 3), mid = (from + to) * 0.5f + V(0, 0, 4);
        tube(b, {from, mid, to}, 2.1, liquid(0.72f, 0.86f, 0.95f), true);
    }
    fixWinding(m);
    return m;
}

double Fixture::gripFor(const Bounds &stock) const { return grip > 0 ? grip : std::clamp(double(stock.size().z()) * 0.4, 5.0, 30.0); }

QJsonObject Fixture::toJson() const {
    return {{"kind", int(kind)}, {"name", name}, {"jawWidth", jawWidth}, {"jawHeight", jawHeight}, {"jawThick", jawThick}, {"maxOpen", maxOpen},
            {"bodyHeight", bodyHeight}, {"bodyLength", bodyLength}, {"grip", grip}, {"turned", turned}, {"count", count}, {"spacing", spacing}, {"shift", shift},
            {"clampHeight", clampHeight}, {"clampLength", clampLength}, {"clampWidth", clampWidth}, {"tableGap", tableGap}, {"hidden", hidden}};
}

Fixture Fixture::fromJson(const QJsonObject &o) {
    Fixture f;
    auto d = [&](const char *k, double &v, double lo, double hi) { v = std::clamp(o.value(QLatin1String(k)).toDouble(v), lo, hi); };
    f.kind = Kind(std::clamp(o.value("kind").toInt(0), 0, 3));
    f.name = o.value("name").toString();
    d("jawWidth", f.jawWidth, 10, 1000); d("jawHeight", f.jawHeight, 5, 300); d("jawThick", f.jawThick, 3, 150); d("maxOpen", f.maxOpen, 10, 1200);
    d("bodyHeight", f.bodyHeight, 10, 400); d("bodyLength", f.bodyLength, 50, 1500); d("grip", f.grip, 0, 300); d("spacing", f.spacing, 20, 1000); d("shift", f.shift, -1000, 1000);
    d("clampHeight", f.clampHeight, 3, 200); d("clampLength", f.clampLength, 10, 300); d("clampWidth", f.clampWidth, 10, 200); d("tableGap", f.tableGap, 0, 300);
    f.turned = o.value("turned").toBool();
    f.hidden = o.value("hidden").toBool();
    f.count = std::clamp(o.value("count").toInt(1), 1, 4);
    return f;
}

QStringList fixtureIssues(const Bounds &sb, const Fixture &f) {
    QStringList out;
    if (!sb.valid || f.hidden || f.kind != Fixture::Vise) return out;
    const QVector3D s = sb.size();
    const double open = f.turned ? s.x() : s.y(), along = f.turned ? s.y() : s.x(), g = f.gripFor(sb);
    const auto n = [](double v) { return QString::number(v, 'f', std::abs(v - std::round(v)) < 0.05 ? 0 : 1); };
    if (open > f.maxOpen + 1e-6) out << QStringLiteral("Kütük mengeneye sığmıyor: ağız %1 mm açılıyor, kütük %2 mm.").arg(n(f.maxOpen), n(open));
    if (g > f.jawHeight + 1e-6) out << QStringLiteral("Tutma derinliği (%1 mm) çene yüksekliğinden (%2 mm) fazla: kütük raya oturur.").arg(n(g), n(f.jawHeight));
    if (g < 3) out << QStringLiteral("Tutma derinliği çok az (%1 mm).").arg(n(g));
    if (g >= s.z() - 1e-6) out << QStringLiteral("Çeneler kütüğün üst yüzünü geçiyor (kütük %1 mm).").arg(n(s.z()));
    if (f.count > 1 && (f.count - 1) * f.spacing > along) out << QStringLiteral("Dıştaki mengeneler kütüğün dışında kalıyor: ara %1 mm, kütük %2 mm.").arg(n(f.spacing), n(along));
    if (std::abs(f.shift) + (f.count - 1) * f.spacing / 2 > along / 2 + f.jawWidth / 2 - 5) out << QStringLiteral("Mengene %1 mm kaydırılmış: çene kütüğü tutmuyor.").arg(n(f.shift));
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
        const double shift = fx.shift;
        fx = Fixture();
        fx.shift = shift;
        fx.kind = ss.y() <= std.maxOpen && ss.x() <= 700 ? Fixture::Vise : Fixture::Clamps;
    }
    // Kapalı bağlama: mengene / pabuç yok, parça takoz üstünde durur (boydan boya delikler tablaya değmesin)
    double gap = fx.kind == Fixture::Clamps ? fx.tableGap : 0;
    if (fixture.hidden && fx.kind != Fixture::None) {
        fx.kind = Fixture::None;
        gap = Fixture::kHiddenGap;
    }
    M.vise = fx.kind == Fixture::Vise;
    double TT, jawTop = 0;
    if (M.vise) {
        jawTop = sb.min.z() + fx.gripFor(sb);
        TT = jawTop - fx.jawHeight - fx.bodyHeight;
    } else
        TT = sb.min.z() - gap;
    M.tableTop = TT;
    M.tableCenter = V(sc.x(), sc.y(), TT);
    const double tx = sc.x(), ty = sc.y();

    // --- Mengene / pabuç (parçayla sabit)
    {
        MeshBuild b(M.parts[MillMachine::Clamping]);
        M.fixed.push_back({QStringLiteral("Tabla"), bx(V(tx, ty, TT - 31), V(1380, 600, 62))});
        if (M.vise) {
            // Yerel eksenler: x = çene genişliği, y = ağız açıklığı. turned: 90° döner
            const double open = fx.turned ? ss.x() : ss.y(), along = fx.turned ? ss.y() : ss.x();
            const double railZ = TT + fx.bodyHeight, W = fx.jawWidth, bodyH = fx.bodyHeight - 4;
            const double back = 45, baseLen = std::max(fx.bodyLength, open + 2 * (fx.jawThick + back));
            const double low = bodyH * 0.5, rail = W * 0.33, railX = (W - rail) / 2, zs = TT + low + (bodyH - low) * 0.4;  // alt gövde, ray, mil ekseni
            const double screwR = std::min({15.0, (W - 2 * rail) * 0.28, bodyH * 0.16});
            const QMatrix4x4 world = b.xf;
            for (int v = 0; v < fx.count; ++v) {
                const double off = fx.shift + (v - (fx.count - 1) / 2.0) * fx.spacing;
                b.xf = world;
                b.xf.translate(float(tx), float(ty), 0);
                if (fx.turned) b.xf.rotate(90, 0, 0, 1);
                b.xf.translate(float(off), 0, 0);
                const QMatrix4x4 local = b.xf;
                auto block = [&](const QString &name, const QVector3D &c, const QVector3D &s) {
                    const QVector3D cw = fx.turned ? V(tx - c.y(), ty + c.x() + off, c.z()) : V(tx + c.x() + off, ty + c.y(), c.z());
                    M.fixed.push_back({name, bx(cw, fx.turned ? V(s.y(), s.x(), s.z()) : s)});
                };
                // gövde: iki yan ray, ortada mil yatağı
                rbox(b, V(0, 0, TT + low / 2), V(W, baseLen, low), 5, cVise);
                for (int s = -1; s <= 1; s += 2) {
                    rbox(b, V(s * railX, 0, TT + (low + bodyH) / 2), V(rail, baseLen, bodyH - low + 4), 4, cVise);
                    b.box(V(s * railX, 0, railZ - 2), V(rail - 8, baseLen - 12, 4), cGround);
                    rbox(b, V(0, s * (baseLen / 2 - 14), TT + (low + bodyH) / 2), V(W * 0.68, 28, bodyH - low + 2), 4, cVise);
                }
                b.xf.translate(0, float(-baseLen / 2), float(zs));
                b.xf.rotate(-90, 1, 0, 0);
                b.cyl(screwR, 8, baseLen - 20, 24, cSteel);
                b.xf = local;
                block(QStringLiteral("Mengene gövdesi"), V(0, 0, TT + bodyH / 2), V(W, baseLen, bodyH));
                const double jh = fx.jawHeight + std::min(7.0, bodyH / 2);
                for (int s = -1; s <= 1; s += 2) {
                    const double yj = s * (open / 2 + fx.jawThick / 2), yb = s * (open / 2 + fx.jawThick + back / 2);
                    rbox(b, V(0, yb, (railZ - 4 + jawTop) / 2), V(W, back, jawTop - railZ + 4), 5, cVise);
                    rbox(b, V(0, yj, jawTop - jh / 2), V(W - 6, fx.jawThick, jh), 1.2f, cGround);
                    for (double z = jawTop - 4; z > railZ + 2; z -= 5.8) b.box(V(0, yj - s * (fx.jawThick / 2 + 0.1), z), V(W - 6, 0.6, 1.2), cGrey);  // çene dişleri
                    for (int k = -1; k <= 1; k += 2) {
                        b.xf.translate(float(k * W * 0.35), float(yj - s * fx.jawThick / 2), float(jawTop - fx.jawHeight * 0.8));  // çene civataları (parçaya bakan yüzde, gömme)
                        b.xf.rotate(s > 0 ? 90.0f : -90.0f, 1, 0, 0);
                        b.revolve({{8, 0.1}, {0, 0.1}}, 20, cDark);
                        b.xf = local;
                        capScrew(b, k * W * 0.34, yb, jawTop, 7, cDark);
                    }
                    block(QStringLiteral("Mengene çenesi"), V(0, yj, jawTop - jh / 2), V(W - 6, fx.jawThick, jh));
                    block(QStringLiteral("Mengene çenesi"), V(0, yb, (railZ - 4 + jawTop) / 2), V(W, back, jawTop - railZ + 4));
                }
                // paraleller
                const double ph = sb.min.z() - railZ;
                if (ph > 1)
                    for (int s = -1; s <= 1; s += 2) b.box(V(0, s * open * 0.3, railZ + ph / 2), V(std::min(along, W - 6), 8, ph), cGround);
                // sıkma mili ve kolu (operatör tarafı)
                b.xf.translate(0, float(-baseLen / 2), float(zs));
                b.xf.rotate(90, 1, 0, 0);
                b.revolve({{screwR + 5, 0}, {screwR + 5, 10}, {screwR, 12}, {screwR, 40}}, 28, cSteel);
                b.revolve({{0, 38}, {19, 38}, {24, 42}, {24, 72}, {20, 76}, {0, 76}}, 32, cDark);
                b.xf = local;
                const double yk = -baseLen / 2;
                tube(b, {V(0, yk - 57, zs), V(60, yk - 57, zs + 3), V(130, yk - 60, zs + 10), V(170, yk - 62, zs + 14)}, 8, cSteel);
                b.xf.translate(168, float(yk - 56), float(zs + 14));
                b.xf.rotate(90, 1, 0, 0);
                b.revolve({{0, 0}, {10, 0}, {14, 8}, {15, 40}, {12, 66}, {6, 72}, {0, 73}}, 24, cBlack);
                b.xf = local;
                // tabla bağlama pabuçları
                for (int s = -1; s <= 1; s += 2)
                    for (int k = -1; k <= 1; k += 2) {
                        rbox(b, V(s * (W / 2 + 24), k * 100, TT + 13), V(56, 40, 26), 3, cDark);
                        b.xf.translate(float(s * (W / 2 + 30)), float(k * 100), 0);
                        b.cyl(14, TT + 26, TT + 29, 24, cSteel);
                        b.cyl(11, TT + 29, TT + 41, 6, cDark);
                        b.cyl(6, TT + 41, TT + 54, 16, cSteel);
                        b.xf = local;
                    }
            }
            b.xf = world;
        } else if (fx.kind == Fixture::Clamps) {
            // yanlardan pabuçlar: kütüğün alt kenarına basar
            const double ch = std::min(ss.z() * 0.5 + fx.tableGap, fx.clampHeight + fx.tableGap);
            for (int s = -1; s <= 1; s += 2) {
                const double x = s > 0 ? sb.max.x() + fx.clampLength / 2 + 5 : sb.min.x() - fx.clampLength / 2 - 5;
                rbox(b, V(x, ty, TT + ch / 2), V(fx.clampLength, fx.clampWidth, ch), 3, cDark);
                const QMatrix4x4 keep = b.xf;
                b.xf.translate(float(x), float(ty), 0);
                b.cyl(14, TT + ch, TT + ch + 4, 24, cSteel);
                b.cyl(12, TT + ch + 4, TT + ch + 14, 6, cDark);
                b.cyl(7, TT + ch + 14, TT + ch + 22, 16, cSteel);
                b.xf = keep;
                M.fixed.push_back({QStringLiteral("Pabuç"), bx(V(x, ty, TT + (ch + 22) / 2), V(fx.clampLength, fx.clampWidth, ch + 22))});
            }
        }
        if (!M.vise && gap > 1)  // parça altı takozlar
            for (int s = -1; s <= 1; s += 2) b.box(V(tx + s * ss.x() * 0.35, ty, TT + gap / 2), V(std::min(30.0, ss.x() * 0.25), std::max(10.0, double(ss.y())), gap), cGround);
    }
    M.parts[MillMachine::Coolant] = millCoolant(140);
    for (Mesh &m : M.parts) fixWinding(m);
    // sığdırma kutusu: çalışma alanı (tabla, mengene, kafa altı); tezgahın tamamı için uzaklaştırılır
    M.fit.expand(V(tx - 460, ty - 330, TT - 120));
    M.fit.expand(V(tx + 460, ty + 330, TT + 520));
    return M;
}

std::vector<QMatrix4x4> millTransforms(const MillMachine &, const QVector3D &tip, double gauge) {
    std::vector<QMatrix4x4> x(MillMachine::PartCount);
    x[MillMachine::Coolant].translate(tip.x(), tip.y(), float(tip.z() + gauge));
    return x;
}

QHash<QString, QMatrix4x4> millGroups(const MillMachine &m, const QVector3D &tip, double gauge) {
    const auto at = [](double x, double y, double z) {
        QMatrix4x4 q;
        q.translate(float(x), float(y), float(z));
        return q;
    };
    const double floor = m.tableTop - kTableZ;
    const QMatrix4x4 base = at(tip.x(), tip.y(), floor);
    return {{QStringLiteral("table"), at(m.tableCenter.x(), m.tableCenter.y(), floor)},
            {QStringLiteral("divizor"), at(m.tableCenter.x(), m.tableCenter.y(), floor)},
            {QStringLiteral("saddle"), at(tip.x(), m.tableCenter.y(), floor)},
            {QStringLiteral("base"), base},
            {QStringLiteral("column"), base},
            {QStringLiteral("head"), at(tip.x(), tip.y(), tip.z() + gauge - kNoseZ)}};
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
    case ToolKind::Broach:
        // bara: arka ucu bloğun arkasında, bloktan dışarı uzanan boy = L − 160
        axial(b, -f, std::max(L - (55 - kFront), std::min(L - 20, 3 * b)));
        break;
    case ToolKind::Drill:
    case ToolKind::CenterDrill:
        axial(b, 0, 40);  // matkap gövdesi 0..40, tutucu 40'tan sonra blokta
        break;
    case ToolKind::Polygon:
        axial(b, t.dia / 2, std::max(0.5, t.width) + 12);  // kafa ekseni uçtan yarım çap yukarıda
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
    if (t.kind == ToolKind::Knurl || t.kind == ToolKind::Polygon) {
        // eksen parçanınkine paralel: yerel Z = dünya X, merkez uçtan yarım çap yukarıda
        const double R = std::max(2.0, t.dia / 2), w = std::max(0.5, t.width), z0 = t.refLeft ? 0 : -w;
        QMatrix4x4 ax;
        ax.translate(0, 0, float(R));
        b.xf = ax * axisX();
        if (t.kind == ToolKind::Polygon) {
            b.revolve({{0, z0 + 1}, {R - 3, z0 + 1}, {R - 3, z0 + w + 6}, {bS / 2, z0 + w + 6}, {bS / 2, z0 + w + std::max(20.0, t.holderL)}, {0, z0 + w + std::max(20.0, t.holderL)}}, 64, cHolder);
            for (int i = 0; i < std::max(1, t.teeth); ++i) {
                QMatrix4x4 turn;
                turn.rotate(float(360.0 * i / std::max(1, t.teeth)), 0, 0, 1);
                b.xf = ax * axisX() * turn;
                b.box(V(R - 5, 0, z0 + w / 2), V(10, 5, w), cGold);
            }
            return m;
        }
        b.revolve({{0, z0}, {R - 0.6, z0}, {R, z0 + 0.6}, {R, z0 + w - 0.6}, {R - 0.6, z0 + w}, {0, z0 + w}}, 48, cGold);
        for (int i = 0; i < 48; ++i) {  // dişler
            QMatrix4x4 turn;
            turn.rotate(float(7.5 * i), 0, 0, 1);
            b.xf = ax * axisX() * turn;
            b.box(V(R - 0.1, 0, z0 + w / 2), V(0.7, 0.7, w - 1.2), cDark);
        }
        b.xf = planeXf();
        const auto h = t.holder2D();
        if (h.size() >= 2) {
            const double fz0 = h[0][0].x(), fz1 = h[0][1].x(), r0 = h[0][0].y(), r1 = h[0][2].y();
            b.prism({{fz0, r0}, {z0 - 0.3, r0}, {z0 - 0.3, r1}, {fz0, r1}}, -8, 8, cHolder);  // çatal kolları
            b.prism({{z0 + w + 0.3, r0}, {fz1, r0}, {fz1, r1}, {z0 + w + 0.3, r1}}, -8, 8, cHolder);
            b.prism({{fz0, 2 * R + 1}, {fz1, 2 * R + 1}, {fz1, r1}, {fz0, r1}}, -H / 2, H / 2, cHolder);
            b.prism(h[1], -H / 2, H / 2, cHolder);
        }
        return m;
    }
    b.xf = planeXf();
    // kesici uç (talaş yüzü Y = 0'ın biraz üstünde)
    if (t.kind == ToolKind::Broach) b.prism(t.shape2D(), -t.width / 2, t.width / 2, cGold);
    else b.prism(t.shape2D(), -0.3, 4.76, cGold);
    const auto hp = t.holder2D();
    if (t.isInternal()) {
        // yuvarlak bara: eksen (z, r = -f), Y = 0; baş kısmı yarım (talaş yüzü açık)
        const double f = std::max(0.0, t.holderF), L = std::max(20.0, t.holderL), c = sg * f;
        double z0 = std::max(1.0, 0.25 * std::max(t.edgeLen, 4.0));
        if ((t.kind == ToolKind::IDGroove || t.kind == ToolKind::Broach) && !hp.empty()) {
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

Mesh latheCoolant(const lathe::Tool &t) {
    Mesh m;
    const Mount k = mountOf(t);
    MeshBuild b(m);
    // blok ön yüzünden uca; bloğun ucu geçtiği takımlarda çizilmez
    const double z0 = std::max(4.0, k.reach - k.bh);
    if (k.axial) {
        for (int s = -1; s <= 1; s += 2) tube(b, {V(-k.ox + k.bx0 + 1, s * k.bw * 0.33, z0 + 6), V((-k.ox + k.bx0) * 0.5, s * k.bw * 0.15, z0 * 0.5 + 5), V(1, s * 1.0, 1)}, 1.7, liquid(0.72f, 0.86f, 0.95f), true);
    } else if (z0 > 12) {
        for (int s = -1; s <= 1; s += 2) tube(b, {V(-k.ox + s * 22.0, -k.bw * 0.36, z0), V((-k.ox + s * 22.0) * 0.5, -k.bw * 0.19, z0 * 0.5 + 3), V(s * 0.8, -1.5, 1)}, 1.7, liquid(0.72f, 0.86f, 0.95f), true);
    }
    fixWinding(m);
    return m;
}

// Taret levhasındaki kazınmış numara: yedi çizgili rakamlar, altı aynadan bakınca saat yönünde
static void turretNumber(MeshBuild &b, int n, double r) {
    static const int seg[10] = {0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F};  // üst, sol üst, sağ üst, orta, sol alt, sağ alt, alt
    const QString s = QString::number(n);
    const double w = 4.6, h = 9, pen = 1.5, step = w + 3;
    const auto bar = [&](double v, double u, double dv, double du) { b.box(V(-70.1, -u, -(r + v)), V(0.8, du, dv), cBlack); };  // v dışa, u yukarı
    for (int i = 0; i < s.size(); ++i) {
        const double c = (i - (s.size() - 1) / 2.0) * step;
        const int m = seg[s[i].digitValue()];
        if (m & 1) bar(c, h / 2, w, pen);
        if (m & 2) bar(c - w / 2, h / 4, pen, h / 2);
        if (m & 4) bar(c + w / 2, h / 4, pen, h / 2);
        if (m & 8) bar(c, 0, w, pen);
        if (m & 16) bar(c - w / 2, -h / 4, pen, h / 2);
        if (m & 32) bar(c + w / 2, -h / 4, pen, h / 2);
        if (m & 64) bar(c, -h / 2, w, pen);
    }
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
    // 12 yüzlü disk (eksen X): düz yüzler istasyonlara denk gelir
    b.xf = toTip * axisX();
    auto dodeca = [&](double flat) {
        std::vector<QPointF> p;
        for (int k = 0; k < 12; ++k) p.push_back(QPointF(std::cos(kPi / 12 + k * kPi / 6), std::sin(kPi / 12 + k * kPi / 6)) * (flat / std::cos(kPi / 12)));
        return p;
    };
    b.prism(dodeca(TR), -54, 54, cSteel);
    b.prism(dodeca(TR - 7), -60, 60, cSteel);
    // Ayna tarafı: cıvatalı halka, istasyon numaraları kazınmış levha, göbek
    b.revolve({{0, -70}, {112, -70}, {112, -67}, {139, -67}, {142, -64}, {142, -60}}, 96, cGround);
    b.revolve({{0, -98}, {40, -98}}, 56, cAnthracite);
    b.revolve({{40, -98}, {62, -98}, {67, -93}, {67, -70}}, 56, cGrey);
    const QMatrix4x4 disc = b.xf;
    for (int k = 0; k < 18; ++k) {
        const double a = k * kPi / (k < 12 ? 6 : 3) + kPi / 12, r = k < 12 ? 127 : 30;
        b.xf = disc;
        b.xf.translate(float(r * std::cos(a)), float(r * std::sin(a)), k < 12 ? -67.0f : -98.0f);
        b.xf.rotate(180, 1, 0, 0);
        capScrew(b, 0, 0, 0, k < 12 ? 4.5 : 3.5, cDark);
    }
    b.xf = disc;
    b.revolve({{128, 60}, {128, 78}, {118, 84}, {118, 116}, {0, 116}}, 56, cGround);
    for (int i = 0; i < 12; ++i) {
        const int st = i + 1;
        const double ang = ((active > 0 ? active : 1) - st) * 30.0;  // numaralar aynadan bakınca saatin tersine artar
        QMatrix4x4 rs = toTip;
        rs.rotate(float(ang), 1, 0, 0);
        b.xf = rs;
        turretNumber(b, st, 101);
        b.xf.rotate(-15, 1, 0, 0);
        turretNumber(b, st + 12, 84);  // yarım istasyon
        b.xf = rs;
        const lathe::Tool *tt = nullptr;
        for (const auto &t : tools)
            if (t.station == st) tt = &t;
        // istasyon cıvataları
        for (int s = -1; s <= 1; s += 2) {
            const QMatrix4x4 keep = b.xf;
            b.xf.translate(-60, float(s * 30), float(-(TR - 30)));
            b.xf.rotate(-90, 0, 1, 0);
            capScrew(b, 0, 0, 0, 6.5, cDark);
            b.xf = keep;
        }
        if (!tt) continue;
        const Mount mk = mountOf(*tt);
        // bağlama bloğu (disk çevresine 5 mm gömülü)
        rbox(b, V((mk.bx0 + mk.bx1) / 2, 0, -(TR - 5 + (mk.bh + 5) / 2)), V(mk.bx1 - mk.bx0, mk.bw, mk.bh + 5), 6, cAnthracite);
        for (int sy = -1; sy <= 1; sy += 2)  // blok yanındaki sıkma civataları
            for (int k = -1; k <= 1; k += 2) {
                const QMatrix4x4 keep = b.xf;
                b.xf.translate(float((mk.bx0 + mk.bx1) / 2 + k * (mk.bx1 - mk.bx0) * 0.27), float(sy * mk.bw / 2), float(-(TR + mk.bh * 0.5)));
                b.xf.rotate(float(-sy * 90), 1, 0, 0);
                capScrew(b, 0, 0, 0, std::min(7.0, mk.bh * 0.14), cDark);
                b.xf = keep;
            }
        if (tt->isLive()) {  // tahrik kutusu (blok arkasında)
            b.cbox(V(mk.axial ? 20 : 0, 0, -(TR - 5 + 10)), V(mk.axial ? 70 : 80, mk.bw * 0.8, 20), 4, cDark);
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
    fixWinding(turret);
    fixWinding(liveCutter);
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
    // --- Ayna (X ekseni etrafında döner)
    {
        MeshBuild b(M.parts[LatheMachine::Chuck]);
        b.xf = axisX();
        // yerel z = dünya X; ön yüzde kütüğün geçtiği delik
        const double rh = std::min(55.0, R * 0.8);
        b.revolve({{0, cf - 115}, {Rb - 14, cf - 115}, {Rb - 8, cf - 109}, {Rb - 8, cf - 84}, {Rb - 1, cf - 80}, {Rb, cf - 76}, {Rb, cf - 14}, {Rb - 9, cf - 3}, {Rb - 14, cf}, {rh + 6, cf}, {rh, cf - 6}, {rh, cf - 30}, {0, cf - 30}}, 96, cSteel);
        b.revolve({{Rb + 0.3, cf - 50}, {Rb + 0.3, cf - 46}}, 96, cDark);
        for (double k : {0.46, 0.60, 0.70}) b.revolve({{Rb * k, cf + 0.2}, {Rb * k - 0.9, cf + 0.2}}, 96, cDark);
        for (int j = 0; j < 3; ++j) {
            const double a = 90 + 120 * j;
            b.xf = QMatrix4x4();
            b.xf.rotate(float(a + 60), 1, 0, 0);  // çeneler arasında gövde civataları
            for (int s = -1; s <= 1; s += 2) {
                const QMatrix4x4 keep = b.xf;
                b.xf.rotate(float(s * 13), 1, 0, 0);
                b.xf.translate(float(cf), 0, float(Rb * 0.76));
                b.xf.rotate(90, 0, 1, 0);
                capScrew(b, 0, 0, 0, 8, cDark);
                b.xf = keep;
            }
            b.xf = QMatrix4x4();
            b.xf.rotate(float(a), 1, 0, 0);
            // dünya: X eksen, Z yarıçap
            const double jl = std::max(8.0, jf - cf), back = std::max(6.0, jl * 0.45);
            b.box(V(cf - 2, 0, (R + Rb) / 2 + 4), V(5, 36, Rb - R - 12), cAnthracite);                    // T kanal
            for (int k = 0; k < int((Rb - R - 20) / 5); ++k) b.box(V(cf + 1, 0, R + 14 + k * 5.0), V(2.5, 33, 2.4), cDark);  // tırtıllı ana çene
            rbox(b, V(cf + jl / 2, 0, R + h1 / 2), V(jl, 32, h1), 1.6f, cSteel);                      // ön basamak
            rbox(b, V(cf + back / 2, 0, R + h1 + 7), V(back, 32, 14), 1.6f, cSteel);
            for (int k2 = 0; k2 < 2; ++k2) {
                const QMatrix4x4 kk = b.xf;
                b.xf.translate(float(k2 ? cf + back : cf + jl), 0, float(k2 ? R + h1 + 7 : R + h1 * 0.55));
                b.xf.rotate(90, 0, 1, 0);
                capScrew(b, 0, 0, -1, std::min(6.0, h1 * 0.32), cDark);
                b.xf = kk;
            }
        }
    }
    latheTurretMeshes(tools, active, M.parts[LatheMachine::Turret], M.parts[LatheMachine::LiveCutter]);
    fixWinding(M.parts[LatheMachine::Chuck]);
    M.reach = s.length + s.faceAllow;
    // sığdırma: ayna, kütük, takım bölgesi
    M.fit.expand(V(cf - 60, -Rb, -Rb * 0.8));
    M.fit.expand(V(s.faceAllow + 260, Rb, Rb + 130));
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
    x[LatheMachine::Coolant] = tur;
    return x;
}

QHash<QString, QMatrix4x4> latheGroups(const LatheMachine &m, double z, double r, const lathe::Tool *t) {
    // SMEC gövdesinde (tools/tezgah/smec.js): iş mili ekseni Y640 Z1021, ayna ön yüzü X1064, taret diski ortası X1386, eksenden 330
    constexpr double sy = 640, sz = 1021, face = 1064, discX = 1386, disc = 330;
    const Mount k = t ? mountOf(*t) : Mount{};
    QMatrix4x4 base;
    base.translate(float(m.chuckFace - face), float(-sy), float(-sz));
    const double dx = z - k.ox - (discX + m.chuckFace - face), dr = (r + m.discR + k.reach - disc) * std::sqrt(0.5);
    QMatrix4x4 cz = base, cx = base, tail = base;
    cz.translate(float(dx), 0, 0);
    cx.translate(float(dx), float(dr), float(dr));
    tail.translate(float(std::max(0.0, m.reach + 150 - (2140 - face))), 0, 0);  // uzun parçada punta geriye
    return {{QStringLiteral("base"), base}, {QStringLiteral("bolme"), base}, {QStringLiteral("cz"), cz}, {QStringLiteral("cx"), cx}, {QStringLiteral("tail"), tail}};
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
