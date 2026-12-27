#include "ToolMesh.h"

#include "MeshBuild.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
constexpr double kPi = 3.14159265358979323846;
const QVector3D kGold(0.86f, 0.68f, 0.22f), kGoldDark(0.55f, 0.42f, 0.12f), kSilver(0.80f, 0.82f, 0.86f);
const QVector3D kHolder(0.74f, 0.77f, 0.81f), kNut(0.66f, 0.69f, 0.73f), kSlot(0.22f, 0.24f, 0.27f), kStud(0.6f, 0.62f, 0.66f);

// ER somunu: dış çap, yükseklik, ağız çapı (Akko / DIN 6499 ölçülerine yakın)
void erNut(int er, double &nd, double &nh, double &mouth) {
    switch (er) {
    case 16: nd = 28; nh = 18; mouth = 17; break;
    case 25: nd = 42; nh = 23; mouth = 26; break;
    case 40: nd = 63; nh = 28; mouth = 41; break;
    default: nd = 50; nh = 25; mouth = 33; break;
    }
}
}  // namespace

const std::vector<AkkoBt40Er> &akkoBt40ErTable() {
    static const std::vector<AkkoBt40Er> t = {
        {"ABT40-ER-16-063", 16, 28, 36, 63},  {"ABT40-ER-16-100", 16, 28, 73, 100}, {"ABT40-ER-16-130", 16, 28, 103, 130},
        {"ABT40-ER-25-060", 25, 42, 33, 60},  {"ABT40-ER-25-100", 25, 42, 73, 100}, {"ABT40-ER-25-130", 25, 42, 103, 130},
        {"ABT40-ER-32-070", 32, 50, 43, 70},  {"ABT40-ER-32-100", 32, 50, 73, 100}, {"ABT40-ER-32-160", 32, 50, 133, 160},
        {"ABT40-ER-40-080", 40, 63, 53, 80},  {"ABT40-ER-40-100", 40, 63, 73, 100}, {"ABT40-ER-40-160", 40, 63, 133, 160},
    };
    return t;
}

const AkkoBt40Er &akkoHolderFor(const Tool &t) {
    const QString n = t.holder.name.toUpper().remove(' ').remove('-');
    int er = 0;
    for (int e : {16, 25, 32, 40})
        if (n.contains(QStringLiteral("ER%1").arg(e))) er = e;
    if (!er) {
        const double nd = t.holder.noseDiameter;
        er = nd < 35 ? 16 : nd < 46 ? 25 : nd < 56 ? 32 : 40;
    }
    // pens sapı alamıyorsa bir büyüğü
    const double sh = t.shankDiameter;
    if (er == 16 && sh > 10) er = 25;
    if (er == 25 && sh > 16) er = 32;
    if (er == 32 && sh > 20) er = 40;
    const AkkoBt40Er *best = nullptr;
    for (const AkkoBt40Er &a : akkoBt40ErTable())
        if (a.er == er && (!best || std::abs(a.lpr - t.holder.noseLength) < std::abs(best->lpr - t.holder.noseLength))) best = &a;
    return best ? *best : akkoBt40ErTable()[6];
}

double toolGaugeLength(const Tool &t) {
    const double flute = std::max(t.fluteLength, 0.5);
    return std::max(t.stickout, flute) + akkoHolderFor(t).lpr;
}

Mesh toolAssemblyMesh(const Tool &t, int n) {
    Mesh m;
    m.name = QStringLiteral("takim");
    MeshBuild b(m);
    n = std::max(16, n);
    const double R = std::max(0.05, t.diameter / 2.0);
    const double flute = std::max(t.fluteLength, 0.5);
    const double stick = std::max(t.stickout, flute);
    const double shR = std::max(0.3, t.shankDiameter / 2.0);

    // --- Kesici uç profili (uçtan yukarı)
    std::vector<QPointF> tip;
    double zCyl = 0;  // helisli silindir kısmının başladığı yükseklik
    auto cone = [&](double r0, double angleDeg) {
        const double cot = 1.0 / std::tan(std::clamp(angleDeg, 5.0, 175.0) / 2.0 * kPi / 180.0);
        tip = {{0, 0}, {r0, 0}, {R, std::min(flute, (R - r0) * cot)}};
        zCyl = tip.back().y();
    };
    switch (t.type) {
    case ToolType::BallEndMill:
    case ToolType::Lollipop:
        for (int i = 0; i <= 12; ++i) {
            const double a = kPi / 2 * i / 12;
            tip.emplace_back(R * std::sin(a), R - R * std::cos(a));
        }
        zCyl = R;
        break;
    case ToolType::Drill:
    case ToolType::CenterDrill:
    case ToolType::Countersink:
        cone(t.type == ToolType::Drill ? 0.0 : std::min(R, t.smallDiameter / 2.0), t.pointAngle);
        break;
    case ToolType::Engraver:
    case ToolType::Chamfer:
        cone(std::min(R, t.smallDiameter / 2.0), t.pointAngle);
        break;
    default: {
        const double rc = std::clamp(t.cornerRadius, 0.0, R);
        tip.emplace_back(0, 0);
        if (rc > 1e-6)
            for (int i = 0; i <= 8; ++i) {
                const double a = kPi / 2 * i / 8;
                tip.emplace_back(R - rc + rc * std::sin(a), rc - rc * std::cos(a));
            }
        else
            tip.emplace_back(R, 0);
        zCyl = tip.back().y();
    }
    }
    double zTop = flute;
    if (t.type == ToolType::Lollipop || t.type == ToolType::TSlot || t.type == ToolType::Dovetail) zTop = std::min(flute, std::max(zCyl, R));
    zCyl = std::min(zCyl, zTop);
    b.revolve(tip, n, kGold);

    // --- Helisli kesme kısmı: ağız sayısı kadar koyu şerit (dönüş görünsün)
    {
        const int fl = std::clamp(t.flutes, 1, 8);
        const int na = std::max(n, fl * 12), nz = std::max(2, int((zTop - zCyl) / 1.5));
        const double helix = (t.type == ToolType::Drill || t.type == ToolType::Reamer) ? 30.0 : 35.0;
        const double tw = std::tan(helix * kPi / 180.0) / R;  // yükseklik başına açı
        for (int j = 0; j < nz; ++j) {
            const double z0 = zCyl + (zTop - zCyl) * j / nz, z1 = zCyl + (zTop - zCyl) * (j + 1) / nz;
            for (int i = 0; i < na; ++i) {
                const double a0 = 2 * kPi * i / na, a1 = 2 * kPi * (i + 1) / na;
                double u = std::fmod(((a0 + a1) / 2 - (z0 + z1) / 2 * tw) * fl / (2 * kPi), 1.0);
                if (u < 0) u += 1;
                const bool groove = u > 0.62;
                const double r = groove ? R * 0.985 : R;
                const bool mill = t.type == ToolType::FaceMill;
                const QVector3D col = mill ? (u < 0.16 && z0 < zCyl + 7 ? kGold : QVector3D(0.30f, 0.32f, 0.35f)) : groove ? kGoldDark : kGold;
                const QVector3D A(float(r * std::cos(a0)), float(r * std::sin(a0)), float(z0)), B(float(r * std::cos(a1)), float(r * std::sin(a1)), float(z0));
                const QVector3D C(float(r * std::cos(a1)), float(r * std::sin(a1)), float(z1)), D(float(r * std::cos(a0)), float(r * std::sin(a0)), float(z1));
                const QVector3D n0(float(std::cos(a0)), float(std::sin(a0)), 0), n1(float(std::cos(a1)), float(std::sin(a1)), 0);
                b.tri(A, B, C, n0, n1, n1, col);
                b.tri(A, C, D, n0, n1, n0, col);
            }
        }
        b.revolve({{R, zTop}, {std::min(R, shR), zTop}}, n, t.type == ToolType::FaceMill ? QVector3D(0.30f, 0.32f, 0.35f) : kGold);
    }

    // --- Sap
    b.revolve({{std::min(R, shR), zTop}, {shR, zTop}, {shR, stick + 1}}, n, kSilver);

    // --- Akko ABT40 ER tutucu (mastar hattı g = stick + LPR; aşağı doğru)
    const AkkoBt40Er &ak = akkoHolderFor(t);
    double nd, nh, mouth;
    erNut(ak.er, nd, nh, mouth);
    const double g = stick + ak.lpr;
    const double yE = stick;             // somun ön yüzü
    const double yN = yE + nh;           // somun üstü
    const double yF = g - 27;            // flanş önü (LB başlangıcı)
    const double bodyR = std::min(22.5, nd / 2 - 3);
    // pens ağzı ve somun
    b.revolve({{shR, yE + 4}, {mouth / 2, yE + 4}, {mouth / 2, yE}, {nd / 2 - 2.5, yE}, {nd / 2, yE + 2.5}, {nd / 2, yN - 1}, {nd / 2 - 1, yN}, {bodyR - 1, yN}}, n, kNut);
    for (int i = 0; i < 6; ++i) {  // somun anahtar kanalları
        QMatrix4x4 s = b.xf;
        b.xf.rotate(float(60.0 * i), 0, 0, 1);
        b.box(QVector3D(float(nd / 2 - 0.6), 0, float(yE + nh * 0.45)), QVector3D(2.4f, float(nd * 0.12), float(nh * 0.42)), kSlot);
        b.xf = s;
    }
    // gövde (somundan flanşa): omuz + bel
    {
        std::vector<QPointF> body = {{bodyR - 1, yN}, {bodyR - 1, yN + 2}};
        const double span = yF - 2 - yN;
        if (span > 24) body.insert(body.end(), {{bodyR - 2.5, yN + 8}, {bodyR - 1.5, yF - 10}, {bodyR + 1, yF - 6}});
        else if (span > 2) body.emplace_back(bodyR - 1.2, (yF - 2 + yN) / 2);
        body.insert(body.end(), {{bodyR + 1, yF - 2}, {bodyR, yF}, {22.2, yF}});
        b.revolve(body, n, kHolder);
    }
    // flanş: Ø63.5, 60° V kanal; boyun Ø44.4
    b.revolve({{22.2, yF}, {22.2, g - 23}, {23, g - 22}, {31, g - 22}, {31.75, g - 21.2}, {31.75, g - 16}, {27.6, g - 11.2}, {27.6, g - 8.6}, {31.75, g - 3.8}, {31.75, g}, {22.2, g}}, n, kHolder);
    // kama kanalları (16.1 x 22) ve oryantasyon çentiği
    for (int s = -1; s <= 1; s += 2) b.box(QVector3D(float(s * 27.4), 0, float(g - 11)), QVector3D(9.0f, 16.1f, 22.0f), kSlot);
    b.box(QVector3D(0, 29.0f, float(g - 19.5)), QVector3D(4, 5, 4), kSlot);
    // 7/24 konik (Ø44.45 → 65.4 boy) + çektirme cıvatası: iş milinin içinde kalır ama çarpışma / görünüm için
    const double L = 65.4, D1 = 44.45, D2 = D1 - L * 7 / 24;
    b.revolve({{22.2, g}, {D1 / 2 - 0.4, g + 1.5}, {D2 / 2 + 0.5, g + L - 1}, {D2 / 2 - 1, g + L}, {8, g + L}}, n, kHolder);
    b.revolve({{8, g + L}, {8, g + L + 4}, {11.5, g + L + 4}, {11.5, g + L + 10}, {8.5, g + L + 14}, {8.5, g + L + 23}, {7, g + L + 25}, {7, g + L + 31}, {11.5, g + L + 35}, {11.5, g + L + 40}, {9, g + L + 42}, {0, g + L + 42}}, 24, kStud);
    return m;
}
