#include "ToolMesh.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
struct PP {
    double r, z;
};
constexpr double kPi = 3.14159265358979323846;

void revolve(Mesh &m, const std::vector<PP> &prof, const QVector3D &col, int n) {
    for (size_t k = 0; k + 1 < prof.size(); ++k) {
        const PP a = prof[k], b = prof[k + 1];
        if (std::abs(a.r - b.r) < 1e-9 && std::abs(a.z - b.z) < 1e-9) continue;
        for (int s = 0; s < n; ++s) {
            const double t0 = 2 * kPi * s / n, t1 = 2 * kPi * (s + 1) / n;
            auto P = [](double r, double z, double t) { return QVector3D(float(r * std::cos(t)), float(r * std::sin(t)), float(z)); };
            const QVector3D a0 = P(a.r, a.z, t0), a1 = P(a.r, a.z, t1), b0 = P(b.r, b.z, t0), b1 = P(b.r, b.z, t1);
            if (a.r > 1e-9) {
                m.triangles.push_back({{a0, a1, b1}, {}});
                m.colors.push_back(col);
            }
            if (b.r > 1e-9) {
                m.triangles.push_back({{a0, b1, b0}, {}});
                m.colors.push_back(col);
            }
        }
    }
}
}  // namespace

Mesh toolAssemblyMesh(const Tool &t, int n) {
    Mesh m;
    m.name = QStringLiteral("takim");
    const double R = std::max(0.05, t.diameter / 2.0);
    const double flute = std::max(t.fluteLength, 0.5);
    const double stick = std::max(t.stickout, flute);
    const double shR = std::max(0.3, t.shankDiameter / 2.0);
    const QVector3D gold(0.86f, 0.68f, 0.22f), silver(0.78f, 0.8f, 0.84f), holderCol(0.42f, 0.45f, 0.5f), nutCol(0.3f, 0.32f, 0.36f);

    // Kesici profil (uçtan yukarı)
    std::vector<PP> cut;
    auto cone = [&](double r0, double angleDeg) {
        const double cot = 1.0 / std::tan(std::clamp(angleDeg, 5.0, 175.0) / 2.0 * kPi / 180.0);
        cut.push_back({0, 0});
        cut.push_back({r0, 0});
        cut.push_back({R, std::min(flute, (R - r0) * cot)});
    };
    switch (t.type) {
    case ToolType::BallEndMill:
    case ToolType::Lollipop:
        for (int i = 0; i <= 8; ++i) {
            const double a = kPi / 2 * i / 8;
            cut.push_back({R * std::sin(a), R - R * std::cos(a)});
        }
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
        cut.push_back({0, 0});
        if (rc > 1e-6) {
            for (int i = 0; i <= 6; ++i) {
                const double a = kPi / 2 * i / 6;
                cut.push_back({R - rc + rc * std::sin(a), rc - rc * std::cos(a)});
            }
        } else {
            cut.push_back({R, 0});
        }
    }
    }
    cut.push_back({R, flute});
    if (t.type == ToolType::Lollipop || t.type == ToolType::TSlot || t.type == ToolType::Dovetail) cut.back().z = std::min(flute, R);
    cut.push_back({std::min(R, shR), cut.back().z});
    revolve(m, cut, gold, n);

    // Sap
    const double z0 = cut.back().z;
    revolve(m, {{std::min(R, shR), z0}, {shR, z0}, {shR, stick}}, silver, n);

    // Tutucu: somun/ağız + gövde + BT40 flanş
    const double noseR = std::max(shR + 2.0, t.holder.noseDiameter / 2.0);
    const double noseL = std::max(20.0, t.holder.noseLength);
    const double nutH = std::min(noseL * 0.35, 28.0);
    const double flangeR = 31.75, flangeH = 16.0;
    const double bodyTop = stick + noseL - flangeH;
    revolve(m, {{shR, stick}, {noseR, stick}, {noseR, stick + nutH}}, nutCol, n);
    revolve(m, {{noseR, stick + nutH}, {std::max(noseR * 0.85, 20.0), stick + nutH}, {std::max(noseR * 0.85, 22.0), bodyTop}}, holderCol, n);
    revolve(m, {{std::max(noseR * 0.85, 22.0), bodyTop}, {flangeR, bodyTop}, {flangeR, bodyTop + flangeH}, {22.0, bodyTop + flangeH}, {12.5, bodyTop + flangeH + 60}, {0, bodyTop + flangeH + 60}},
            holderCol, n);
    m.recomputeNormals();
    return m;
}
