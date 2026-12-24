#include "Checks.h"

#include "HeightMap.h"

#include <algorithm>
#include <cmath>

namespace {
const Tool *findTool(const ToolLibrary &lib, int n) {
    for (const Tool &t : lib.tools)
        if (t.number == n) return &t;
    return nullptr;
}

// Hızlanma-yavaşlama profiliyle L uzunluğunu v0'dan başlayıp v1 ile bitirerek, en fazla vmax hızla geçme süresi
double segmentTime(double L, double v0, double v1, double vmax, double a) {
    if (L <= 0) return 0;
    v0 = std::min(v0, vmax);
    v1 = std::min(v1, vmax);
    const double dAcc = (vmax * vmax - v0 * v0) / (2 * a), dDec = (vmax * vmax - v1 * v1) / (2 * a);
    if (dAcc + dDec <= L) return (vmax - v0) / a + (vmax - v1) / a + (L - dAcc - dDec) / vmax;
    // Tepe hıza ulaşılamaz
    const double vp = std::sqrt(std::max(0.0, (2 * a * L + v0 * v0 + v1 * v1) / 2.0));
    if (vp <= std::max(v0, v1)) return L / std::max({v0, v1, 1e-3});
    return (vp - v0) / a + (vp - v1) / a;
}
}  // namespace

double estimateSeconds(const Toolpath &tp, const OpParams &p, const MachineLimits &m) {
    double t = 0;
    const double a = std::max(50.0, m.accel);
    // Kesme ve dalma hareketleri: köşelerde yön değişimine göre yavaşlama
    const auto &mv = tp.moves;
    for (size_t k = 1; k < mv.size(); ++k) {
        const QVector3D d = mv[k].p - mv[k - 1].p;
        const double L = tp.segLength(k);
        if (L < 1e-9) continue;
        if (mv[k].type == Move::Rapid) {
            const double vxy = m.rapidXY / 60.0, vz = m.rapidZ / 60.0;
            const double Lxy = std::hypot(d.x(), d.y()), Lz = std::abs(d.z());
            const double vmax = Lxy > 1e-9 ? (Lz > 1e-9 ? std::min(vxy * L / Lxy, vz * L / Lz) : vxy) : vz;
            t += segmentTime(L, 0, 0, vmax, a * 2);  // hızlı harekette tam dur-kalk
            continue;
        }
        const double v = std::max(1.0, (mv[k].type == Move::Plunge ? p.plungeFeed : p.feed)) / 60.0;
        auto junction = [&](size_t i0, size_t i1, size_t i2) {
            if (i2 >= mv.size() || mv[i2].type == Move::Rapid || mv[i0].type == Move::Rapid) return 0.0;
            const QVector3D u = (mv[i1].p - mv[i0].p).normalized(), w = (mv[i2].p - mv[i1].p).normalized();
            const double c = std::clamp<double>(QVector3D::dotProduct(u, w), -1.0, 1.0);
            return v * std::pow(std::max(0.0, (1 + c) / 2), 2.0);  // düz devamda tam hız, 90°'de dörtte bir
        };
        const double v0 = (k >= 2 && mv[k - 1].type != Move::Rapid) ? junction(k - 2, k - 1, k) : 0.0;
        const double v1 = junction(k - 1, k, k + 1);
        t += segmentTime(L, v0, v1, v, a);
    }
    // Delik çevrimleri: delik başına R düzleminden dibe ilerleme + geri dönüş + konumlama
    for (const DrillCycle &c : tp.cycles) {
        const double depth = std::max(0.0, c.topZ + c.rPlane - c.depthZ);
        double per = depth / std::max(1.0, p.feed) * 60.0;  // delme
        if (c.kind == DrillCycle::Peck && c.peck > 0) per += std::ceil(depth / c.peck) * 2 * (depth * 0.5) / (m.rapidZ / 60.0) + 0.3 * std::ceil(depth / c.peck);
        if (c.kind == DrillCycle::Tap) per *= 2;  // giriş + çıkış
        per += c.dwell + 1.0;                     // dönüş, konumlama
        t += per * c.holes.size();
    }
    return t * m.timeFactor;
}

double estimateProgramSeconds(const std::vector<const Operation *> &ops, const MachineLimits &m) {
    double t = 0;
    int lastTool = -1;
    for (const Operation *op : ops) {
        if (!op || op->path.empty()) continue;
        if (op->p.toolNumber != lastTool) t += m.toolChangeSec;
        lastTool = op->p.toolNumber;
        t += estimateSeconds(op->path, op->p, m);
    }
    return t;
}

double cuttingMinutes(const Toolpath &tp, const OpParams &p) {
    double t = 0;
    for (size_t k = 1; k < tp.moves.size(); ++k)
        if (tp.moves[k].type != Move::Rapid) t += tp.segLength(k) / std::max(1.0, tp.moves[k].type == Move::Plunge ? p.plungeFeed : p.feed);
    for (const DrillCycle &c : tp.cycles) t += std::max(0.0, c.topZ + c.rPlane - c.depthZ) / std::max(1.0, p.feed) * (c.kind == DrillCycle::Tap ? 2 : 1);
    return t;
}

QString formatDuration(double s) {
    const long total = static_cast<long>(std::lround(std::max(0.0, s)));
    const long h = total / 3600, mi = (total % 3600) / 60, se = total % 60;
    if (h > 0) return QStringLiteral("%1 sa %2 dk").arg(h).arg(mi);
    if (mi > 0) return QStringLiteral("%1 dk %2 sn").arg(mi).arg(se);
    return QStringLiteral("%1 sn").arg(se);
}

QStringList checkHolderClearance(const Toolpath &tp, const Mesh &mesh, const Tool &tool, double *requiredStickout) {
    QStringList w;
    if (requiredStickout) *requiredStickout = 0;
    if (mesh.empty() || tp.moves.empty()) return w;
    const Bounds mb = mesh.bounds();
    const double holderR = tool.holder.noseDiameter / 2.0 + 1.0;  // 1 mm emniyet
    const double shankR = std::max(tool.shankDiameter, tool.diameter) / 2.0;
    const double res = std::clamp(holderR / 12.0, 0.5, 2.0);
    const HeightMap hm = HeightMap::fromMesh(mesh, res, holderR + 2, mb.min.z());
    const int hr = static_cast<int>(std::ceil(holderR / res));
    double needHolder = 0;   // gereken taşma boyu (tutucu ağzı)
    double needFlute = 0;    // gereken kesme boyu (sap, kesici çaptan kalınsa)
    QVector3D at;
    const bool thickShank = tool.shankDiameter > tool.diameter + 1e-6;
    for (size_t k = 1; k < tp.moves.size(); ++k) {
        const Move &m1 = tp.moves[k];
        if (m1.type == Move::Rapid) continue;
        const QVector3D a = tp.moves[k - 1].p, b = m1.p;
        // Tutucu en düşük noktası model tepesinin altına inmiyorsa çarpamaz
        if (std::min(a.z(), b.z()) + tool.stickout > mb.max.z() + 0.5 && (!thickShank || std::min(a.z(), b.z()) + tool.fluteLength > mb.max.z())) continue;
        const int n = std::max(1, static_cast<int>(std::ceil((b - a).length() / (2 * res))));
        for (int s = 0; s <= n; ++s) {
            const QVector3D p = a + (b - a) * (float(s) / n);
            const int ic = static_cast<int>(std::lround((p.x() - hm.x0) / res)), jc = static_cast<int>(std::lround((p.y() - hm.y0) / res));
            double hHolder = -1e30, hShank = -1e30;
            for (int dj = -hr; dj <= hr; ++dj)
                for (int di = -hr; di <= hr; ++di) {
                    const int i = ic + di, j = jc + dj;
                    if (!hm.inside(i, j)) continue;
                    const double rho = std::hypot(di * res, dj * res);
                    if (rho > holderR) continue;
                    const double h = hm.at(i, j);
                    hHolder = std::max(hHolder, h);
                    if (thickShank && rho <= shankR + 0.5 && rho > tool.diameter / 2.0 + res) hShank = std::max(hShank, h);
                }
            const double needH = hHolder - p.z() + 2.0;  // tutucu ile model arasında 2 mm boşluk
            if (needH > needHolder) {
                needHolder = needH;
                at = p;
            }
            if (thickShank) needFlute = std::max(needFlute, hShank - p.z() + 0.5);
        }
    }
    if (needHolder > tool.stickout + 1e-6) {
        w << QStringLiteral("T%1 tutucusu (%2) modele çarpabilir (X%3 Y%4 Z%5 yakını). Taşma boyu en az %6 mm olmalı (şu an %7 mm).")
                 .arg(tool.number)
                 .arg(tool.holder.name)
                 .arg(at.x(), 0, 'f', 1)
                 .arg(at.y(), 0, 'f', 1)
                 .arg(at.z(), 0, 'f', 1)
                 .arg(std::ceil(needHolder), 0, 'f', 0)
                 .arg(tool.stickout, 0, 'f', 0);
        if (requiredStickout) *requiredStickout = std::ceil(needHolder);
    }
    if (thickShank && needFlute > tool.fluteLength + 1e-6)
        w << QStringLiteral("T%1 sapı (Ø%2) duvara sürtebilir: en az %3 mm kesme / boyun boyu gerekli (şu an %4 mm).")
                 .arg(tool.number)
                 .arg(tool.shankDiameter, 0, 'f', 1)
                 .arg(std::ceil(needFlute), 0, 'f', 0)
                 .arg(tool.fluteLength, 0, 'f', 0);
    return w;
}

QStringList checkMachineTravel(const std::vector<const Operation *> &ops, const ToolLibrary &tools, const MachineLimits &m) {
    QStringList w;
    double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30, z0 = 1e30, z1 = -1e30, longest = 0;
    for (const Operation *op : ops) {
        if (!op) continue;
        const Tool *t = findTool(tools, op->p.toolNumber);
        if (t) longest = std::max(longest, t->stickout + t->holder.noseLength);
        auto take = [&](double x, double y, double z) {
            x0 = std::min(x0, x); x1 = std::max(x1, x);
            y0 = std::min(y0, y); y1 = std::max(y1, y);
            z0 = std::min(z0, z); z1 = std::max(z1, z);
        };
        for (const Move &mv : op->path.moves) take(mv.p.x(), mv.p.y(), mv.p.z());
        for (const DrillCycle &c : op->path.cycles)
            for (const QPointF &h : c.holes) {
                take(h.x(), h.y(), c.depthZ);
                take(h.x(), h.y(), c.topZ + c.rPlane);
            }
    }
    if (x1 < x0) return w;
    if (x1 - x0 > m.travelX) w << QStringLiteral("Takım yolu X'te %1 mm yayılıyor, X stroğu %2 mm.").arg(x1 - x0, 0, 'f', 1).arg(m.travelX, 0, 'f', 0);
    if (y1 - y0 > m.travelY) w << QStringLiteral("Takım yolu Y'de %1 mm yayılıyor, Y stroğu %2 mm.").arg(y1 - y0, 0, 'f', 1).arg(m.travelY, 0, 'f', 0);
    if (z1 - z0 + longest > m.travelZ)
        w << QStringLiteral("Z yolu (%1 mm) ile en uzun takım (%2 mm) Z stroğunu (%3 mm) aşıyor.")
                 .arg(z1 - z0, 0, 'f', 1)
                 .arg(longest, 0, 'f', 0)
                 .arg(m.travelZ, 0, 'f', 0);
    return w;
}
