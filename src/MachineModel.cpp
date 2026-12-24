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
constexpr double kHoseAngle[] = {0.35, 2.8, 4.35};  // soğutma hortumlarının burun çevresindeki yeri (radyan)
}

Mesh millCoolant(double gauge) {
    Mesh m;
    MeshBuild b(m);
    for (const double a : kHoseAngle) {
        const QVector3D hose = V(std::cos(a) * 96, std::sin(a) * 96, -48), from = hose + (V(0, 0, -112) - hose).normalized() * 25;
        const QVector3D to = V(std::cos(a) * 2, std::sin(a) * 2, -gauge + 3), mid = (from + to) * 0.5f + V(0, 0, 4);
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

    // --- Tabla + mengene (parçayla sabit)
    {
        MeshBuild b(M.parts[MillMachine::Table]);
        // T kanallı tabla: kesiti X boyunca uzatılır (18H8 kanal, altta geniş oyuk)
        b.xf = QMatrix4x4(0, 0, 1, float(tx), 1, 0, 0, float(ty), 0, 1, 0, float(TT), 0, 0, 0, 1);
        std::vector<QPointF> prof{{-300, -4}, {-296, 0}};
        for (double c : {-200, -100, 0, 100, 200}) {
            const std::vector<QPointF> slot{{c - 9, 0}, {c - 9, -19}, {c - 16, -19}, {c - 16, -33}, {c + 16, -33}, {c + 16, -19}, {c + 9, -19}, {c + 9, 0}};
            prof.insert(prof.end(), slot.begin(), slot.end());
        }
        const std::vector<QPointF> under{{296, 0}, {300, -4}, {300, -50}, {270, -62}, {-270, -62}, {-300, -50}};
        prof.insert(prof.end(), under.begin(), under.end());
        b.prism(prof, -600, 600, cGround);
        b.xf = QMatrix4x4();
        for (int s = -1; s <= 1; s += 2) {  // uçlardaki sıvı toplama olukları
            rbox(b, V(tx + s * 645, ty, TT - 46), V(90, 600, 30), 6, cCast);
            rbox(b, V(tx + s * 684, ty, TT - 30), V(12, 600, 50), 4, cCast);
        }
        for (int k = -2; k <= 2; ++k) {  // ön yüzde strok dayama kanalı ve civataları
            QMatrix4x4 keep = b.xf;
            b.xf.translate(float(tx + k * 230), float(ty - 300), float(TT - 30));
            b.xf.rotate(90, 1, 0, 0);
            capScrew(b, 0, 0, 0, 7, cDark);
            b.xf = keep;
        }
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
    // --- Kızak (Y'de tablayla, X'te iş miliyle): yerel x iş mili, y tabla ortası
    {
        MeshBuild b(M.parts[MillMachine::Saddle]);
        rbox(b, V(0, 0, TT - 158), V(1300, 560, 84), 10, cCast);
        rbox(b, V(0, 0, TT - 126), V(900, 640, 60), 10, cCast);
        // X teleskopik sacları tablanın altından iki yana uzanır
        for (int s = -1; s <= 1; s += 2) teleCover(b, s * 20.0, s * 1240.0, 500, TT - 66, 6, 60);
        for (int s = -1; s <= 1; s += 2) {  // merkezi yağlama bloğu
            rbox(b, V(s * 380, -334, TT - 130), V(90, 26, 40), 3, cGrey);
            for (int k = -1; k <= 1; ++k) tube(b, {V(s * 380 + k * 22, -345, TT - 118), V(s * 380 + k * 24, -368, TT - 128), V(s * 380 + k * 26, -350, TT - 160)}, 3, cBrass);
        }
    }
    // --- Gövde + kolon + takım değiştirici: yerel orijin iş mili ekseni
    constexpr double xw = 1290, yf = -800, yb = 640;  // kabin iç yüzleri
    const double zw = TT - 330, zt = TT + 1180;
    {
        MeshBuild b(M.parts[MillMachine::Frame]);
        rbox(b, V(0, 260, TT - 800), V(2420, 2260, 200), 25, cAnthracite);
        rbox(b, V(0, 200, TT - 560), V(940, 1980, 360), 30, cCast);
        for (int s = -1; s <= 1; s += 2) {  // kabinin alt çerçevesi
            rbox(b, V(s * (xw + 22), (yf + yb) / 2, zw - 150), V(44, yb - yf + 88, 420), 10, cAnthracite);
            for (int k = -1; k <= 1; k += 2) b.revolve({{60, TT - 940}, {70, TT - 930}, {70, TT - 915}, {28, TT - 910}, {28, TT - 895}}, 28, cDark);
        }
        rbox(b, V(0, yf - 22, zw - 150), V(2 * xw + 88, 44, 420), 10, cAnthracite);
        // Y teleskopik sacları (önde ve arkada), altta kızak
        b.xf.rotate(90, 0, 0, 1);
        teleCover(b, -90, yf + 6, 860, TT - 206, 4, 130);
        teleCover(b, -110, yb - 4, 860, TT - 206, 4, 130);
    }
    {
        MeshBuild b(M.parts[MillMachine::Column]);
        // kolon: geniş ayak, dar gövde, önde kızak yüzü
        rbox(b, V(0, 1120, TT - 330), V(1180, 940, 640), 50, cCast);
        rbox(b, V(0, 1110, TT + 760), V(840, 800, 2000), 45, cWhite);
        for (int s = -1; s <= 1; s += 2) {
            rbox(b, V(s * 425, 1110, TT + 780), V(24, 560, 1700), 8, cPanel);
            for (int k = 0; k < 8; ++k) rbox(b, V(s * 439, 1110, TT + 1300 + k * 34), V(6, 380, 12), 2, cAnthracite);  // havalandırma
        }
        rbox(b, V(0, 1110, TT + 1772), V(860, 820, 36), 12, cAnthracite);
        for (int s = -1; s <= 1; s += 2) {  // Z kızak rayları
            b.box(V(s * 285, 694, TT + 760), V(46, 34, 1960), cGround);
            for (int k = 0; k < 18; ++k) {
                const QMatrix4x4 keep = b.xf;
                b.xf.translate(float(s * 285), 677, float(TT - 170 + k * 108));
                b.xf.rotate(90, 1, 0, 0);
                b.revolve({{8, 0.2}, {0, 0.2}}, 14, cDark);
                b.xf = keep;
            }
        }
        for (int k = 0; k < 8; ++k) {  // Z teleskopik sacları
            const double z0 = TT - 230 + k * 246;
            b.box(V(0, 698 - k * 2.5, z0 + 123), V(500 - k * 6, 8, 246), cGround);
            b.box(V(0, 693 - k * 2.5, z0 + 3), V(496 - k * 6, 5, 6), cBlack);
        }
        // Z servo motoru ve vidalı mil yatağı
        rbox(b, V(0, 800, TT + 1830), V(220, 180, 90), 12, cCast);
        rbox(b, V(0, 800, TT + 1960), V(150, 150, 170), 14, cAnthracite);
        rbox(b, V(0, 800, TT + 2075), V(110, 110, 60), 16, cBlack);
        tube(b, {V(60, 830, TT + 2070), V(160, 900, TT + 2110), V(260, 1050, TT + 1980), V(300, 1150, TT + 1780)}, 11, cBlack, true);
        for (int sx = -1; sx <= 1; sx += 2) {  // kaldırma mapaları
            const QMatrix4x4 keep = b.xf;
            b.xf.translate(float(sx * 340), 1380, float(TT + 1790));
            b.cyl(22, 0, 14, 24, cSteel);
            std::vector<QVector3D> eye;
            for (int k = 0; k <= 12; ++k) eye.push_back(V(26 * std::sin(k * kPi / 6), 0, 40 - 26 * std::cos(k * kPi / 6)));
            tube(b, eye, 7, cSteel);
            b.xf = keep;
        }
        // kollu takım değiştirici: disk magazin (24 cep), döner kol
        QMatrix4x4 keep = b.xf;
        b.xf.translate(-800, 960, float(TT + 1130));
        b.xf.rotate(90, 0, 1, 0);
        b.revolve({{0, -160}, {410, -160}, {440, -130}, {440, 60}, {425, 75}, {0, 75}}, 72, cWhite);
        b.revolve({{443, -60}, {443, -40}}, 72, cAnthracite);
        b.revolve({{0, -176}, {150, -176}, {165, -160}}, 48, cAnthracite);
        for (int i = 0; i < 24; ++i) {  // ceplerdeki BT40 tutucular (kapak önünde görünen sıra)
            const double a = 2 * kPi * i / 24;
            const QMatrix4x4 k2 = b.xf;
            b.xf.translate(float(352 * std::cos(a)), float(352 * std::sin(a)), 75);
            b.revolve({{40, 0}, {40, 20}, {34, 24}, {0, 24}}, 24, cBlack);
            b.revolve({{31, 24}, {31, 30}, {27, 34}, {31, 38}, {31, 46}, {22, 48}, {22, 84}, {17, 90}, {0, 90}}, 24, i % 5 == 3 ? cDark : cSteel);
            if (i % 5 != 3) b.revolve({{4.0 + i % 4 * 2, 90}, {4.0 + i % 4 * 2, 120.0 + i % 3 * 14}, {0, 120.0 + i % 3 * 14}}, 16, i % 3 ? cGold : cGrey);
            b.xf = k2;
        }
        b.xf = keep;
        rbox(b, V(-560, 860, TT + 1130), V(260, 240, 300), 25, cCast);
        rbox(b, V(-440, 560, TT + 1010), V(150, 320, 230), 25, cCast);
        b.xf.translate(-420, 330, 0);
        b.revolve({{62, TT + 800}, {70, TT + 810}, {70, TT + 1000}, {80, TT + 1010}, {80, TT + 1110}, {0, TT + 1110}}, 40, cAnthracite);
        b.cyl(38, TT + 700, TT + 805, 32, cGround);
        b.xf.rotate(97, 0, 0, 1);
        {
            // kol: ortada göbek, uçlarda V kanallı kavrama çeneleri
            std::vector<QPointF> arm;
            auto end = [&](double sgn) {
                for (const QPointF &q : std::vector<QPointF>{{70, -42}, {190, -36}, {262, -52}, {322, -50}, {318, -34}, {296, -30}, {280, 0}, {296, 30}, {318, 34}, {322, 50}, {262, 52}, {190, 36}, {70, 42}}) arm.push_back(q * sgn);
            };
            end(1);
            end(-1);
            b.prism(arm, TT + 712, TT + 744, cSteel);
            b.cyl(66, TT + 700, TT + 756, 40, cGrey);
            for (int k = 0; k < 6; ++k) {
                QMatrix4x4 k2 = b.xf;
                b.xf.translate(float(50 * std::cos(k * kPi / 3)), float(50 * std::sin(k * kPi / 3)), float(TT + 700));
                b.xf.rotate(180, 1, 0, 0);
                capScrew(b, 0, 0, 0, 6, cDark);
                b.xf = k2;
            }
        }
        b.xf = keep;
        // durum lambası
        b.xf.translate(330, 760, float(TT + 1790));
        b.cyl(9, 0, 110, 16, cSteel);
        const QVector3D lamp[] = {paint(0.10f, 0.72f, 0.28f), paint(0.95f, 0.66f, 0.05f), paint(0.86f, 0.10f, 0.10f)};
        for (int k = 0; k < 3; ++k) b.revolve({{0, 110 + k * 52.0}, {27, 110 + k * 52.0}, {27, 158 + k * 52.0}, {0, 158 + k * 52.0}}, 28, lamp[k]);
        b.revolve({{0, 266}, {28, 266}, {24, 276}, {0, 278}}, 28, cBlack);
        b.xf = keep;
    }
    // --- Kabin: içeri bakan tek yüzlü saclar. Bakana dönük duvar çizilmez, çalışma alanı her yönden açık kalır
    {
        MeshBuild b(M.parts[MillMachine::Cabin]);
        const double H = zt - zw, D = yb - yf;
        auto left = [&](double y, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(-xw + in, y, z), V(0, w, 0), V(0, 0, h), c); };
        auto right = [&](double y, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(xw - in, y, z), V(0, 0, h), V(0, w, 0), c); };
        auto back = [&](double x, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(x, yb - in, z), V(w, 0, 0), V(0, 0, h), c); };
        auto front = [&](double x, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(x, yf + in, z), V(0, 0, h), V(w, 0, 0), c); };
        for (const auto &side : {std::function<void(double, double, double, double, double, const QVector3D &)>(left), std::function<void(double, double, double, double, double, const QVector3D &)>(right)}) {
            side(yf, zw, D, H, 0, cPanel);
            side(yf, zw, D, 250, 1.5, cGround);  // altta paslanmaz sıçrama sacı
            for (double y : {yf + D / 3, yf + 2 * D / 3}) side(y - 2, zw + 250, 4, H - 250, 1.5, cSeam);
            side(yf, zw + 248, D, 5, 2.5, cSeam);
            side(yf + 420, zt - 170, 620, 46, 6, cLight);  // LED aydınlatma
        }
        for (int s = -1; s <= 1; s += 2) {
            const double x0 = s < 0 ? -xw : 450, w = xw - 450;
            back(x0, zw, w, H, 0, cPanel);
            back(x0, zw, w, 250, 1.5, cGround);
            back(x0, zw + 248, w, 5, 2.5, cSeam);
            back(x0 + w / 2 - 2, zw + 250, 4, H - 250, 1.5, cSeam);
            back(s < 0 ? -454 : 450, zw, 4, H, 3, cSeam);
        }
        // ön: ortadan açılan iki kapı, camlı
        front(-xw, zw, 2 * xw, H, 0, cPanel);
        front(-xw, zw, 2 * xw, 250, 1.5, cGround);
        for (int s = -1; s <= 1; s += 2) {
            const double x0 = s < 0 ? -760 : 10;
            front(x0, zw + 262, 750, H - 340, 8, cWhite);
            front(x0 + 90, zw + 400, 570, 640, 10, cSeam);
            front(x0 + 100, zw + 410, 550, 620, 12, cGlass);
        }
        // tavan kenarı, talaş kanalları (iki yanda helezonlu)
        for (int s = -1; s <= 1; s += 2) {
            const double xo = s * xw, xi = s * 610, xt = s * 440;
            const QVector3D A = V(xo, yf, zw), B = V(xi, yf, TT - 480), dy = V(0, D, 0);
            if (s < 0) wall(b, A, B - A, dy, cGround);
            else wall(b, B, A - B, dy, cGround);
            const double x0 = std::min(xi, xt), w = std::abs(xi - xt);
            wall(b, V(x0, yf, TT - 560), V(w, 0, 0), dy, cDark);
            if (s < 0) wall(b, V(xi, yf, TT - 560), V(0, D, 0), V(0, 0, 80), cGround);
            else wall(b, V(xi, yf, TT - 560), V(0, 0, 80), V(0, D, 0), cGround);
            std::vector<QVector3D> helix;
            const double xm = (xi + xt) / 2;
            for (int k = 0; k <= 88; ++k) helix.push_back(V(xm + 52 * std::cos(k * kPi / 4), yf + 20 + k * (D - 40) / 88, TT - 505 + 52 * std::sin(k * kPi / 4)));
            MeshBuild screw(M.parts[MillMachine::Frame]);  // alttan bakışta taban ile birlikte gizlenir
            screw.xf = b.xf;
            tube(screw, helix, 9, cSteel);
            screw.xf.translate(float(xm), float(yf), float(TT - 505));
            screw.xf.rotate(-90, 1, 0, 0);
            screw.cyl(16, 0, D, 20, cSteel);
        }
    }
    // --- Kafa (Z): yerel orijin iş mili burnu (mastar hattı)
    {
        MeshBuild b(M.parts[MillMachine::Head]);
        // iş mili burnu (BT40): koni ağzı, taşlanmış alın, civatalı flanş
        b.revolve({{22, 40}, {33, 0}}, 48, cSteel);
        b.revolve({{33, 0}, {62, 0}, {66, 4}, {66, 9}}, 64, cGround);
        b.revolve({{66, 9}, {90, 9}, {95, 14}, {95, 62}}, 64, cSteel);
        b.revolve({{95, 62}, {112, 62}, {118, 68}, {118, 150}, {0, 150}}, 64, cCast);
        for (int s = -1; s <= 1; s += 2) rbox(b, V(s * 50, 0, -7), V(20, 16, 14), 1.5f, cDark);
        for (int k = 0; k < 8; ++k) {
            const double a = kPi / 8 + k * kPi / 4;
            const QMatrix4x4 keep = b.xf;
            b.xf.translate(float(79 * std::cos(a)), float(79 * std::sin(a)), 9);
            b.xf.rotate(180, 1, 0, 0);
            capScrew(b, 0, 0, 0, 6.5, cDark);
            b.xf = keep;
        }
        // soğutma halkası ve memeler
        b.revolve({{118, 84}, {132, 84}, {136, 88}, {136, 108}, {132, 112}, {118, 112}}, 64, cGrey);
        for (int k = 0; k < 6; ++k) {
            const double a = k * kPi / 3 + 0.3;
            const QMatrix4x4 keep = b.xf;
            b.xf.translate(float(127 * std::cos(a)), float(127 * std::sin(a)), 84);
            b.xf.rotate(float(a * 180 / kPi), 0, 0, 1);
            b.xf.rotate(24, 0, 1, 0);
            b.revolve({{0, -20}, {3, -20}, {6, -8}, {9, -6}, {9, 2}}, 16, cBrass);
            b.xf = keep;
        }
        // döküm gövde, sac kaporta
        rbox(b, V(0, 250, 232), V(380, 800, 164), 26, cCast);
        rbox(b, V(0, 296, 636), V(540, 744, 660), 48, cWhite);
        rbox(b, V(0, 296, 330), V(552, 752, 22), 8, cAnthracite);
        rbox(b, V(0, -74, 640), V(330, 10, 430), 4.5f, cAnthracite);
        for (int k = 0; k < 9; ++k) rbox(b, V(0, -79, 500 + k * 34), V(260, 5, 12), 2, cBlack);
        for (int s = -1; s <= 1; s += 2) {
            rbox(b, V(s * 270, 300, 640), V(8, 520, 460), 3.5f, cPanel);
            for (int k = 0; k < 4; ++k) {
                const QMatrix4x4 keep = b.xf;
                b.xf.translate(float(s * 274), float(60 + (k % 2) * 480), float(430 + (k / 2) * 420));
                b.xf.rotate(float(s * 90), 0, 1, 0);
                capScrew(b, 0, 0, 0, 7, cSteel);
                b.xf = keep;
            }
        }
        // iş mili motoru: kanatlı gövde, fan kapağı, klemens kutusu
        {
            const QMatrix4x4 keep = b.xf;
            b.xf.translate(0, 130, 0);
            rbox(b, V(0, 0, 982), V(300, 300, 40), 10, cCast);
            b.cyl(118, 1000, 1330, 56, cAnthracite);
            for (int i = 0; i < 36; ++i) {
                const QMatrix4x4 k2 = b.xf;
                b.xf.rotate(10.0f * i, 0, 0, 1);
                b.box(V(126, 0, 1160), V(20, 4, 290), cAnthracite);
                b.xf = k2;
            }
            b.revolve({{118, 1318}, {140, 1318}, {142, 1324}, {142, 1392}, {132, 1402}, {0, 1402}}, 56, cBlack);
            for (int k = 0; k < 5; ++k) b.revolve({{24.0 + k * 22, 1403}, {28.0 + k * 22, 1405}, {32.0 + k * 22, 1403}}, 48, cGrey);
            rbox(b, V(165, 0, 1190), V(70, 130, 110), 10, cAnthracite);
            tube(b, {V(170, 40, 1135), V(190, 120, 1080), V(215, 330, 1040), V(230, 480, 1010), V(230, 520, 960)}, 15, cBlack, true);
            b.xf = keep;
        }
        // hidrolik takım sökme silindiri ve boruları
        rbox(b, V(-150, 420, 1010), V(150, 180, 100), 12, cGrey);
        tube(b, {V(-150, 480, 1055), V(-150, 540, 1110), V(-60, 600, 1080), V(-40, 620, 960)}, 9, cBlack, true);
        // eklemli soğutma hortumları: burundan takıma doğru kıvrılır
        for (const double a : kHoseAngle) {
            const double c = std::cos(a), sn = std::sin(a);
            rbox(b, V(c * 142, sn * 142, 98), V(26, 26, 26), 5, cGrey);
            const std::vector<QVector3D> way{V(c * 146, sn * 146, 84), V(c * 172, sn * 172, 30), V(c * 150, sn * 150, -20), V(c * 96, sn * 96, -48)};
            tube(b, way, 7.5, cHose, true);
            const QVector3D tip = way.back(), dir = (V(0, 0, -112) - tip).normalized();
            tube(b, {tip, tip + dir * 12, tip + dir * 26}, 4.5, cOrange);
        }
    }
    M.parts[MillMachine::Coolant] = millCoolant(140);
    for (Mesh &m : M.parts) fixWinding(m);
    // sığdırma kutusu: çalışma alanı (tabla, mengene, kafa altı); tezgahın tamamı için uzaklaştırılır
    M.fit.expand(V(tx - 720, ty - 450, TT - 250));
    M.fit.expand(V(tx + 720, ty + 650, TT + 700));
    return M;
}

std::vector<QMatrix4x4> millTransforms(const MillMachine &m, const QVector3D &tip, double gauge) {
    std::vector<QMatrix4x4> x(MillMachine::PartCount);
    x[MillMachine::Saddle].translate(tip.x(), m.tableCenter.y(), 0);
    x[MillMachine::Column].translate(tip.x(), tip.y(), 0);
    x[MillMachine::Cabin] = x[MillMachine::Frame] = x[MillMachine::Column];
    x[MillMachine::Coolant].translate(tip.x(), tip.y(), float(tip.z() + gauge));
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

void latheTurretMeshes(const std::vector<lathe::Tool> &tools, int active, Mesh &turret, Mesh &liveCutter, Mesh &body) {
    turret = Mesh();
    body = Mesh();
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
    b.revolve({{0, -76}, {62, -76}, {74, -70}, {78, -60}}, 56, cGround);
    b.revolve({{112, -61.5}, {118, -61.5}}, 72, cDark);
    b.revolve({{128, 60}, {128, 78}, {118, 84}, {118, 116}, {0, 116}}, 56, cGround);
    {
        // taret gövdesi, indeksleme ve tahrik motorları, X kızağı (yatağa oturur)
        MeshBuild b(body);
        b.xf = toTip;
        rbox(b, V(262, 10, 0), V(300, 350, 330), 42, cWhite);
        rbox(b, V(262, 10, 0), V(306, 300, 30), 4, cAnthracite);
        rbox(b, V(270, 208, 0), V(390, 74, 470), 12, cCast);
        for (int sx = -1; sx <= 1; sx += 2)
            for (int su = -1; su <= 1; su += 2) {
                const QMatrix4x4 keep = b.xf;
                b.xf.translate(float(270 + sx * 172), 171, float(su * 205));
                b.xf.rotate(90, 1, 0, 0);
                capScrew(b, 0, 0, 0, 11, cDark);
                b.xf = keep;
            }
        b.xf = toTip * axisX();
        {
            const QMatrix4x4 keep = b.xf;
            b.xf.translate(-60, -40, 0);
            b.cyl(82, 410, 560, 44, cAnthracite);
            b.revolve({{82, 560}, {86, 566}, {86, 620}, {76, 632}, {0, 632}}, 44, cBlack);
            b.xf = keep;
            b.xf.translate(85, 40, 0);
            b.cyl(58, 410, 540, 40, cAnthracite);
            b.revolve({{58, 540}, {62, 544}, {62, 588}, {54, 596}, {0, 596}}, 40, cBlack);
            b.xf = keep;
        }
        b.xf = toTip;
        tube(b, {V(330, 60, 160), V(350, 60, 230), V(430, 90, 300), V(560, 150, 330), V(690, 230, 300)}, 17, cBlack, true);
        tube(b, {V(280, 90, 160), V(300, 95, 250), V(400, 130, 340), V(560, 190, 380), V(700, 250, 350)}, 12, cBlack, true);
    }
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
        rbox(b, V((mk.bx0 + mk.bx1) / 2, 0, -(TR - 5 + (mk.bh + 5) / 2)), V(mk.bx1 - mk.bx0, mk.bw, mk.bh + 5), 6, cGrey);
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
    fixWinding(body);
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
    // Eğik yatak (45°) koordinatı: x torna Z'si, y yatağa doğru (arka-alt), z taretin X yönü (arka-üst)
    QMatrix4x4 slant;
    slant.rotate(-45, 1, 0, 0);
    const double hx = cf - 115 - 80, tx = std::max(s.faceAllow + 700, 600.0);  // iş mili burnu, punta ucu
    const double x0 = hx + 30, x1 = std::max(s.faceAllow + 1150, tx + 470), xm = (x0 + x1) / 2, len = x1 - x0;
    constexpr double bed = 330;  // iş mili ekseninden yatak sacına
    constexpr double yf = -640, yr = 728, zt = 760;
    // --- Gövde (sabit)
    {
        MeshBuild b(M.parts[LatheMachine::Body]);
        // iş mili burnu
        b.xf = axisX();
        b.revolve({{0, x0 - 10}, {182, x0 - 10}, {182, x0 + 14}, {174, x0 + 22}, {150, x0 + 22}, {150, hx + 74}, {144, hx + 80}, {0, hx + 80}}, 72, cGround);
        for (int k = 0; k < 8; ++k) capScrew(b, 164 * std::cos(k * kPi / 4 + 0.2), 164 * std::sin(k * kPi / 4 + 0.2), x0 + 21, 8, cDark);
        b.xf = QMatrix4x4();
        b.xf.translate(float(x0 - 830), 0, 0);
        b.xf = b.xf * axisX();
        b.revolve({{0, -190}, {100, -190}, {118, -176}, {118, 20}}, 48, cAnthracite);  // hidrolik silindir
        // punta: eğik yatakta kendi kızağında
        b.xf = slant;
        rbox(b, V(tx + 235, 285, -30), V(440, 70, 330), 10, cCast);
        rbox(b, V(tx + 235, 140, -10), V(400, 260, 250), 40, cWhite);
        b.xf = QMatrix4x4();
        b.xf.translate(float(tx), 0, 0);
        b.xf = b.xf * axisX();
        b.revolve({{58, 40}, {112, 40}, {124, 52}, {124, 425}, {112, 440}, {0, 440}}, 56, cWhite);
        b.revolve({{50, 30}, {76, 30}, {80, 34}, {80, 42}}, 48, cSteel);
        b.cyl(50, -190, 60, 56, cGround);
        // döner punta
        b.revolve({{0, -310}, {5, -303}, {24, -262}, {24, -250}, {40, -246}, {42, -242}, {42, -206}, {38, -202}, {38, -190}}, 48, cSteel);
        b.revolve({{42.4, -230}, {42.4, -218}}, 48, cDark);
        b.xf = QMatrix4x4();
    }
    // --- Eğik yatak ve taban (arkadan / alttan bakışta gizlenir)
    {
        MeshBuild b(M.parts[LatheMachine::Bed]);
        // iş mili kutusu
        rbox(b, V(x0 - 420, 40, 40), V(800, 1240, 1300), 45, cWhite);
        rbox(b, V(x0 - 420, -588, 60), V(620, 20, 900), 8, cPanel);
        rbox(b, V(x0 - 420, 40, 694), V(812, 1252, 26), 10, cAnthracite);
        // yatak dökümü
        b.xf = slant;
        rbox(b, V(xm, bed + 170, 190), V(len + 40, 250, 1060), 25, cCast);
        // Z teleskopik sacları: üstü operatöre bakar
        b.xf = slant * QMatrix4x4(1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 200, 0, 0, 0, 1);
        const double mid = s.faceAllow + 330;
        teleCover(b, mid, x0 + 4, 1000, -bed, 4, 46);
        teleCover(b, mid, x1 - 4, 1000, -bed, 5, 46);
        b.xf = QMatrix4x4();
        rbox(b, V(xm - 200, 160, -800), V(len + 1240, 1660, 300), 30, cAnthracite);
        rbox(b, V(xm, 420, -590), V(len, 560, 240), 25, cCast);
    }
    // --- Kabin: içeri bakan tek yüzlü saclar (bakana dönük duvar çizilmez)
    {
        MeshBuild b(M.parts[LatheMachine::Cabin]);
        const double zp = -520;  // talaş tavasının ön kenarı
        const QVector3D X = V(len, 0, 0);
        auto left = [&](double y, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(x0 + in, y, z), V(0, w, 0), V(0, 0, h), c); };
        auto right = [&](double y, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(x1 - in, y, z), V(0, 0, h), V(0, w, 0), c); };
        auto front = [&](double x, double z, double w, double h, double in, const QVector3D &c) { wall(b, V(x, yf + in, z), V(0, 0, h), V(w, 0, 0), c); };
        left(yf, zp - 120, yr - yf, zt - zp + 120, 0, cGround);
        for (double y : {-330.0, 330.0}) left(y, zp, 4, zt - zp, 1.5, cSeam);
        right(yf, zp - 120, yr - yf, zt - zp + 120, 0, cPanel);
        right(yf, zp - 120, yr - yf, 420, 1.5, cGround);
        right(yf, zp + 298, yr - yf, 5, 2.5, cSeam);
        // arka üst sac, LED aydınlatma
        const double zb = 262;
        wall(b, V(x0, yr, zb), X, V(0, 0, zt - zb), cPanel);
        wall(b, V(x0 + 200, yr - 5, zt - 110), V(len - 400, 0, 0), V(0, 0, 44), cLight);
        for (int k = 1; k < 4; ++k) wall(b, V(x0 + len * k / 4, yr - 1.5, zb), V(4, 0, 0), V(0, 0, zt - zb), cSeam);
        // yatağın altından öne inen tava ve talaş konveyörü
        wall(b, V(x0, -290, zp - 10), X, V(0, 320, 75), cGround);
        wall(b, V(x0, yf, zp - 90), X, V(0, 350, 0), cDark);
        wall(b, V(x0, -290, zp - 90), X, V(0, 0, 80), cGround);
        MeshBuild under(M.parts[LatheMachine::Bed]);
        under.xf = b.xf;
        const int slats = int(len / 62);
        for (int k = 0; k < slats; ++k) {
            const double x = x0 + 31 + k * 62;
            rbox(under, V(x, (yf - 290) / 2, zp - 78), V(56, 330, 8), 3, cDark);
            if (k % 4 == 0) rbox(under, V(x + 22, (yf - 290) / 2, zp - 64), V(8, 320, 26), 2, cSteel);
        }
        // ön: camlı sürgülü kapı
        front(x0, zp - 120, len, zt - zp + 120, 0, cPanel);
        front(x0 + 60, zp + 190, len * 0.72, 960, 8, cWhite);
        front(x0 + 190, zp + 390, len * 0.72 - 260, 560, 10, cSeam);
        front(x0 + 200, zp + 400, len * 0.72 - 280, 540, 12, cGlass);
    }
    // --- Z arabası (yerel x: taret disk ortası): eğik yatakta kayar, üstünde X teleskopik sacları
    {
        MeshBuild b(M.parts[LatheMachine::Carriage]);
        b.xf = slant;
        rbox(b, V(270, bed - 32, 330), V(520, 56, 1000), 12, cCast);
        for (int sx = -1; sx <= 1; sx += 2) b.box(V(270 + sx * 225, bed - 62, 330), V(40, 12, 960), cGround);
        b.xf = slant * QMatrix4x4(0, -1, 0, 270, 0, 0, -1, 0, 1, 0, 0, 0, 0, 0, 0, 1);
        teleCover(b, 430, 830, 400, -(bed - 78), 4, 26);
        teleCover(b, 430, -160, 400, -(bed - 78), 4, 26);
        b.xf = slant;
        // X servo motoru (üst uçta)
        rbox(b, V(270, bed - 90, 880), V(170, 150, 110), 14, cCast);
        rbox(b, V(270, bed - 90, 1000), V(130, 130, 140), 14, cAnthracite);
        rbox(b, V(270, bed - 90, 1090), V(96, 96, 50), 14, cBlack);
    }
    // --- Ayna (X ekseni etrafında döner)
    {
        MeshBuild b(M.parts[LatheMachine::Chuck]);
        b.xf = axisX();
        // yerel z = dünya X; ön yüzde kütüğün geçtiği delik
        const double rh = std::min(55.0, R * 0.8);
        b.revolve({{0, cf - 115}, {Rb - 14, cf - 115}, {Rb - 8, cf - 109}, {Rb - 8, cf - 84}, {Rb - 1, cf - 80}, {Rb, cf - 76}, {Rb, cf - 14}, {Rb - 9, cf - 3}, {Rb - 14, cf}, {rh + 6, cf}, {rh, cf - 6}, {rh, cf - 30}, {0, cf - 30}}, 96, cSteel);
        b.revolve({{Rb + 0.3, cf - 50}, {Rb + 0.3, cf - 46}}, 96, cDark);
        b.revolve({{Rb * 0.60, cf + 0.2}, {Rb * 0.59, cf + 0.2}}, 96, cDark);
        for (int j = 0; j < 3; ++j) {
            const double a = 90 + 120 * j;
            b.xf = QMatrix4x4();
            b.xf.rotate(float(a + 60), 1, 0, 0);  // çeneler arasında gövde civataları
            {
                const QMatrix4x4 keep = b.xf;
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
    latheTurretMeshes(tools, active, M.parts[LatheMachine::Turret], M.parts[LatheMachine::LiveCutter], M.parts[LatheMachine::TurretBody]);
    for (int i : {LatheMachine::Body, LatheMachine::Bed, LatheMachine::Chuck, LatheMachine::Carriage, LatheMachine::Cabin}) fixWinding(M.parts[size_t(i)]);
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
    x[LatheMachine::Turret] = x[LatheMachine::TurretBody] = tur;
    QMatrix4x4 live = tur;
    if (t && t->kind == lathe::ToolKind::LiveAxial) live.rotate(float(liveDeg), 1, 0, 0);
    else live.rotate(float(liveDeg), 0, 0, 1);
    x[LatheMachine::LiveCutter] = live;
    x[LatheMachine::Coolant] = tur;
    x[LatheMachine::Carriage].translate(float(z - (t ? mountOf(*t).ox : 0.0)), 0, 0);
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
