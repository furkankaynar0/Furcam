#include "LatheFeatures.h"
#include "Lathe3D.h"

#include <QJsonArray>
#include <QRegularExpression>
#include <QVector2D>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace lathe {

namespace {
constexpr double kPiF = 3.14159265358979323846;

struct IsoSize { double d, p; };
const std::array<IsoSize, 25> kIso = {{{3, 0.5}, {4, 0.7}, {5, 0.8}, {6, 1.0}, {8, 1.25}, {10, 1.5}, {12, 1.75}, {14, 2.0}, {16, 2.0},
                                       {18, 2.5}, {20, 2.5}, {22, 2.5}, {24, 3.0}, {27, 3.0}, {30, 3.5}, {33, 3.5}, {36, 4.0}, {39, 4.0},
                                       {42, 4.5}, {45, 4.5}, {48, 5.0}, {52, 5.0}, {56, 5.5}, {60, 5.5}, {64, 6.0}}};

QString f2(double v) { return QString::number(std::abs(v) < 5e-4 ? 0.0 : v, 'f', 2).remove(QRegularExpression(QStringLiteral("\\.?0+$"))); }

// (z, r) yolunda z0'dan z1'e kadar olan parça (z azalan)
Poly cutPath(const Poly &p, double z0, double z1) {
    Poly out;
    auto at = [&](size_t i, double z) {
        const QPointF a = p[i], b = p[i + 1];
        const double t = std::abs(b.x() - a.x()) > 1e-12 ? (z - a.x()) / (b.x() - a.x()) : 0;
        return QPointF(z, a.y() + (b.y() - a.y()) * std::clamp(t, 0.0, 1.0));
    };
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        const QPointF a = p[i], b = p[i + 1];
        if (a.x() < z1 - 1e-9) break;
        if (b.x() > z0 + 1e-9) continue;
        if (out.empty()) out.push_back(a.x() > z0 ? at(i, z0) : a);
        if (b.x() < z1) { out.push_back(at(i, z1)); return out; }
        out.push_back(b);
    }
    return out;
}

// Yolun girintilerini doldurur (dış: r hiç inmez, iç: r hiç çıkmaz). Gösterim için
Poly envelope(const Poly &p, bool outside) {
    Poly out;
    double cur = outside ? -1e30 : 1e30;
    for (const QPointF &q : p) {
        const double r = outside ? std::max(cur, q.y()) : std::min(cur, q.y());
        if (!out.empty() && std::abs(r - q.y()) > 1e-6 && std::abs(out.back().y() - r) < 1e-6) {
            out.emplace_back(q.x(), r);
        } else
            out.emplace_back(q.x(), r);
        cur = r;
    }
    return out;
}

struct Cyl { double z0, z1, r; };  // silindirik bölüm (z0 > z1)
std::vector<Cyl> cylinders(const Poly &p, double minLen) {
    std::vector<Cyl> out;
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        const QPointF a = p[i], b = p[i + 1];
        if (std::abs(a.y() - b.y()) < 2e-3 && a.x() - b.x() >= minLen && a.y() > 0.3) out.push_back({a.x(), b.x(), 0.5 * (a.y() + b.y())});
    }
    // ardışık aynı yarıçaplıları birleştir
    std::vector<Cyl> m;
    for (const Cyl &c : out) {
        if (!m.empty() && std::abs(m.back().r - c.r) < 2e-3 && std::abs(m.back().z1 - c.z0) < 1e-3) m.back().z1 = c.z1;
        else m.push_back(c);
    }
    return m;
}

// 3x3 simetrik matrisin en küçük öz değerli öz vektörü (Jacobi)
void eigenSym(double a[3][3], double val[3], double vec[3][3]) {
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) vec[i][j] = i == j ? 1 : 0;
    for (int it = 0; it < 50; ++it) {
        int p = 0, q = 1;
        double mx = std::abs(a[0][1]);
        if (std::abs(a[0][2]) > mx) { mx = std::abs(a[0][2]); p = 0; q = 2; }
        if (std::abs(a[1][2]) > mx) { mx = std::abs(a[1][2]); p = 1; q = 2; }
        if (mx < 1e-14) break;
        const double th = 0.5 * std::atan2(2 * a[p][q], a[q][q] - a[p][p]);
        const double c = std::cos(th), s = std::sin(th);
        for (int k = 0; k < 3; ++k) {
            const double akp = a[k][p], akq = a[k][q];
            a[k][p] = c * akp - s * akq;
            a[k][q] = s * akp + c * akq;
        }
        for (int k = 0; k < 3; ++k) {
            const double apk = a[p][k], aqk = a[q][k];
            a[p][k] = c * apk - s * aqk;
            a[q][k] = s * apk + c * aqk;
        }
        for (int k = 0; k < 3; ++k) {
            const double vkp = vec[k][p], vkq = vec[k][q];
            vec[k][p] = c * vkp - s * vkq;
            vec[k][q] = s * vkp + c * vkq;
        }
    }
    for (int i = 0; i < 3; ++i) val[i] = a[i][i];
}

struct HoleCyl {
    QVector3D c, d;   // eksen üzerinde nokta (ağız tarafı), yön (deliğin içine)
    double r = 0, len = 0;
    double cover = 360;  // yüzeyin eksen etrafındaki açısal kapsamı (derece): yarım silindir 180
};

// Modeldeki iç silindir yüzeyleri (delikler). Yüz numarası olan (STEP / IGES) modellerde
std::vector<HoleCyl> holeCylinders(const Mesh &m) {
    std::map<int, std::vector<int>> faces;
    for (int i = 0; i < int(m.triangles.size()); ++i)
        if (m.triangles[size_t(i)].face >= 0) faces[m.triangles[size_t(i)].face].push_back(i);
    std::vector<HoleCyl> out;
    for (const auto &kv : faces) {
        const std::vector<int> &ids = kv.second;
        if (ids.size() < 4) continue;
        double A[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
        double area = 0;
        for (int i : ids) {
            const Triangle &t = m.triangles[size_t(i)];
            const double w = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length();
            const QVector3D n = t.normal;
            for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) A[r][c] += w * n[r] * n[c];
            area += w;
        }
        if (area < 1e-9) continue;
        double val[3], vec[3][3];
        eigenSym(A, val, vec);
        int iMin = 0;
        for (int k = 1; k < 3; ++k) if (val[k] < val[iMin]) iMin = k;
        double other[2];
        int oi = 0;
        for (int k = 0; k < 3; ++k) if (k != iMin) other[oi++] = val[k];
        if (val[iMin] > 0.02 * area || std::min(other[0], other[1]) < 0.08 * area) continue;  // silindir değil (düzlem vb.)
        QVector3D d{float(vec[0][iMin]), float(vec[1][iMin]), float(vec[2][iMin])};
        d.normalize();
        // eksene dik düzlemde daire uydur (Kasa)
        QVector3D e1 = QVector3D::crossProduct(d, std::abs(d.x()) < 0.9f ? QVector3D(1, 0, 0) : QVector3D(0, 1, 0)).normalized();
        QVector3D e2 = QVector3D::crossProduct(d, e1);
        double Sx = 0, Sy = 0, Sxx = 0, Syy = 0, Sxy = 0, Sxz = 0, Syz = 0, Sz = 0, n = 0;
        double tMin = 1e30, tMax = -1e30;
        for (int i : ids)
            for (const QVector3D &v : m.triangles[size_t(i)].v) {
                const double x = QVector3D::dotProduct(v, e1), y = QVector3D::dotProduct(v, e2), z = x * x + y * y;
                Sx += x; Sy += y; Sxx += x * x; Syy += y * y; Sxy += x * y; Sxz += x * z; Syz += y * z; Sz += z; n += 1;
                const double t = QVector3D::dotProduct(v, d);
                tMin = std::min(tMin, t); tMax = std::max(tMax, t);
            }
        // [Sxx Sxy Sx; Sxy Syy Sy; Sx Sy n] [a b c] = -[Sxz Syz Sz]
        const double M[3][3] = {{Sxx, Sxy, Sx}, {Sxy, Syy, Sy}, {Sx, Sy, n}};
        const double rhs[3] = {-Sxz, -Syz, -Sz};
        const double det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) + M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
        if (std::abs(det) < 1e-12) continue;
        auto solve = [&](int col) {
            double T[3][3];
            for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) T[r][c] = c == col ? rhs[r] : M[r][c];
            return (T[0][0] * (T[1][1] * T[2][2] - T[1][2] * T[2][1]) - T[0][1] * (T[1][0] * T[2][2] - T[1][2] * T[2][0]) + T[0][2] * (T[1][0] * T[2][1] - T[1][1] * T[2][0])) / det;
        };
        const double a = solve(0), b = solve(1), c = solve(2);
        const double cx = -a / 2, cy = -b / 2;
        const double rr = cx * cx + cy * cy - c;
        if (rr <= 1e-6) continue;
        const double R = std::sqrt(rr);
        // uyum ve içe bakan normal (delik)
        double err = 0, inward = 0;
        int cnt = 0;
        for (int i : ids) {
            const Triangle &t = m.triangles[size_t(i)];
            QVector3D cen = (t.v[0] + t.v[1] + t.v[2]) / 3;
            const double x = QVector3D::dotProduct(cen, e1), y = QVector3D::dotProduct(cen, e2);
            for (const QVector3D &v : t.v) {
                const double vx = QVector3D::dotProduct(v, e1), vy = QVector3D::dotProduct(v, e2);
                err = std::max(err, std::abs(std::hypot(vx - cx, vy - cy) - R));
            }
            const QVector3D toC = (e1 * float(cx - x) + e2 * float(cy - y));
            inward += QVector3D::dotProduct(toC, t.normal) > 0 ? 1 : -1;
            ++cnt;
        }
        if (err > std::max(0.03, 0.04 * R) || inward < 0.5 * cnt) continue;
        // açısal kapsam: köşe açılarındaki en büyük boşluğun tümleyeni (cep / kama kanalı ucundaki yarım silindir delik değil)
        std::vector<double> angs;
        for (int i : ids)
            for (const QVector3D &v : m.triangles[size_t(i)].v)
                angs.push_back(std::atan2(QVector3D::dotProduct(v, e2) - cy, QVector3D::dotProduct(v, e1) - cx) * 180 / 3.14159265358979);
        std::sort(angs.begin(), angs.end());
        double gap = angs.front() + 360 - angs.back();
        for (size_t i = 1; i < angs.size(); ++i) gap = std::max(gap, angs[i] - angs[i - 1]);
        HoleCyl h;
        h.cover = 360 - gap;
        h.r = R;
        h.d = d;
        h.c = e1 * float(cx) + e2 * float(cy);
        h.len = tMax - tMin;
        // c: eksen üzerinde tMin noktası; yön sonra parçaya göre düzeltilir
        h.c += d * float(tMin);
        out.push_back(h);
    }
    return out;
}

double normDeg(double a) {
    a = std::fmod(a, 360.0);
    if (a < 0) a += 360;
    if (a > 359.995) a = 0;
    return a;
}

}  // namespace

bool isoMetricThread(double majorDia, double &nominal, double &pitch, double tol) {
    for (const IsoSize &s : kIso)
        if (majorDia <= s.d + 0.05 && majorDia >= s.d - tol) {
            nominal = s.d;
            pitch = s.p;
            return true;
        }
    return false;
}

QString LatheFeature::typeName() const {
    switch (type) {
    case OuterProfile: return QStringLiteral("Torna profili");
    case BackProfile: return QStringLiteral("Arka torna profili");
    case FrontFace: return QStringLiteral("Ön yüzey");
    case BackFace: return QStringLiteral("Arka yüzey");
    case Groove: return QStringLiteral("Kanal");
    case Thread: return QStringLiteral("Diş");
    case InnerProfile: return QStringLiteral("İç çap profili");
    case InnerGroove: return QStringLiteral("İç kanal");
    case InnerThread: return QStringLiteral("İç diş");
    case CenterHole: return QStringLiteral("Eksen deliği");
    case AxialHoles: return QStringLiteral("C eksenel delik");
    case RadialHoles: return QStringLiteral("C radyal delik");
    case AngledHole: return QStringLiteral("Açılı delik");
    case FaceMill: return mill.open ? QStringLiteral("Alın konturu (anahtar ağzı / altıgen)") : QStringLiteral("Alın cebi");
    case SideMill: return QStringLiteral("Yan cep / kama kanalı");
    }
    return QString();
}

QString LatheFeature::describe() const {
    QString s;
    switch (type) {
    case OuterProfile: case BackProfile: case InnerProfile:
        s = QStringLiteral("Z%1 → Z%2, Ø%3 – Ø%4").arg(f2(zFront), f2(zBack), f2(dia), f2(dia2));
        break;
    case FrontFace: case BackFace:
        s = QStringLiteral("Z%1, Ø%2 → Ø%3").arg(f2(zFront), f2(dia2), f2(dia));
        break;
    case Groove: case InnerGroove:
        s = QStringLiteral("Z%1 – Z%2, genişlik %3, Ø%4 dip Ø%5").arg(f2(zFront), f2(zBack), f2(zFront - zBack), f2(dia), f2(dia2));
        break;
    case Thread: case InnerThread:
        s = QStringLiteral("M%1×%2, Z%3 → Z%4").arg(f2(dia), f2(pitch), f2(zFront), f2(zBack));
        break;
    case CenterHole:
        s = QStringLiteral("Ø%1, derinlik %2").arg(f2(dia), f2(depth));
        break;
    case AxialHoles:
        s = QStringLiteral("%1 × Ø%2, daire Ø%3, C%4°, derinlik %5").arg(count).arg(f2(dia), f2(pcd), f2(angle), f2(depth));
        break;
    case RadialHoles:
        s = QStringLiteral("%1 × Ø%2, Z%3, C%4°, derinlik %5").arg(count).arg(f2(dia), f2(zFront), f2(angle), f2(depth));
        break;
    case AngledHole:
        s = QStringLiteral("Ø%1 (eksene açılı: B ekseni yok, işlenemez)").arg(f2(dia));
        break;
    case FaceMill:
        s = mill.open ? QStringLiteral("Z%1 → Z%2, derinlik %3, Ø%4 içinde").arg(f2(zFront), f2(zBack), f2(depth), f2(dia))
                      : QStringLiteral("%1 × %2, Z%3 → Z%4, derinlik %5").arg(f2(width), f2(length), f2(zFront), f2(zBack), f2(depth));
        break;
    case SideMill:
        s = QStringLiteral("en %1, boy %2, derinlik %3, Ø%4, C%5°").arg(f2(width), f2(length), f2(depth), f2(dia), f2(std::fmod(std::round(angle * 10) / 10 + 360, 360)));
        break;
    }
    if (estimated) s += QStringLiteral(" (tahmini)");
    if (back) s += QStringLiteral(" · arka bağlama");
    return s;
}

std::vector<LatheFeature> findLatheFeatures(const Job &job, const Mesh *worldModel, const LatheFeatureOptions &o) {
    std::vector<LatheFeature> out;
    const Profile &pr = job.profile;
    const bool wantFront = !o.onlyBack, wantBack = !o.onlyFront;
    if (pr.valid() && o.findTurn) {
        const Poly &P = pr.outer;
        // en büyük çap ve o çaptaki ilk düz bölümün sonu
        double maxR = 0;
        for (const QPointF &q : P) maxR = std::max(maxR, q.y());
        double zMaxStart = pr.zMin, zMaxEnd = pr.zMin;
        bool seen = false;
        for (size_t i = 0; i < P.size(); ++i)
            if (P[i].y() > maxR - 1e-3) {
                if (!seen) zMaxStart = P[i].x();
                seen = true;
                zMaxEnd = P[i].x();  // en büyük çaptaki son nokta (araya kanal girse de)
            }
        const double frontR = P.front().y();
        const double borR0 = pr.inner.empty() ? 0.0 : std::max(0.0, pr.innerAt(-1e-3));
        // ---- dış profil
        if (o.profile && wantFront) {
            double zB = o.frontEnd == 0 ? zMaxEnd : pr.zMin;
            if (o.turnZLimit > 0) zB = std::max(zB, -o.turnZLimit);
            LatheFeature f;
            f.type = LatheFeature::OuterProfile;
            f.zFront = 0;
            f.zBack = zB;
            Poly path = cutPath(P, 0, zB);
            if (!o.profileIncludesGrooves) path = envelope(path, true);
            if (o.frontStart == 1) path.insert(path.begin(), QPointF(0, borR0));
            f.path = path;
            double mn = 1e30, mx = 0;
            for (const QPointF &q : path) if (q.x() < -1e-6 || o.frontStart == 0) { mn = std::min(mn, q.y()); mx = std::max(mx, q.y()); }
            f.dia = 2 * (mn < 1e29 ? mn : 0);
            f.dia2 = 2 * mx;
            if (path.size() >= 2) out.push_back(f);
            // arka taraf: en büyük çaptan sonrası
            if (o.frontEnd == 0 && zMaxEnd > pr.zMin + 0.05 && wantBack) {
                LatheFeature b;
                b.type = LatheFeature::BackProfile;
                b.back = true;
                b.zFront = zMaxEnd;
                b.zBack = pr.zMin;
                if (o.backTurnZLimit > 0) b.zFront = std::min(b.zFront, pr.zMin + o.backTurnZLimit);
                b.path = cutPath(P, b.zFront, pr.zMin);
                double bm = 1e30, bx = 0;
                for (const QPointF &q : b.path) { bm = std::min(bm, q.y()); bx = std::max(bx, q.y()); }
                b.dia = 2 * (bm < 1e29 ? bm : 0);
                b.dia2 = 2 * bx;
                if (b.path.size() >= 2) out.push_back(b);
            }
        } else if (o.profile && wantBack && o.onlyBack) {
            LatheFeature b;
            b.type = LatheFeature::BackProfile;
            b.back = true;
            b.zFront = zMaxStart;
            b.zBack = pr.zMin;
            b.path = cutPath(P, b.zFront, pr.zMin);
            b.dia = 2 * P.back().y();
            b.dia2 = 2 * maxR;
            if (b.path.size() >= 2) out.push_back(b);
        }
        // ---- ön / arka yüzey
        if (o.frontFace && wantFront && frontR > 0.3) {
            LatheFeature f;
            f.type = LatheFeature::FrontFace;
            const double rEnd = o.frontFaceEnd == 1 ? borR0 : (borR0 > 0.3 ? borR0 : 0.0);
            f.dia = 2 * rEnd;
            f.dia2 = 2 * frontR;
            f.path = {QPointF(0, frontR), QPointF(0, rEnd)};
            out.push_back(f);
        }
        if (o.backFace && wantBack && P.back().y() > 0.3) {
            LatheFeature f;
            f.type = LatheFeature::BackFace;
            f.back = true;
            f.zFront = f.zBack = pr.zMin;
            const double rb = pr.inner.empty() ? 0.0 : std::max(0.0, pr.innerAt(pr.zMin + 1e-3));
            f.dia = o.backFaceEnd == 1 ? 2 * rb : (rb > 0.3 ? 2 * rb : 0.0);
            f.dia2 = 2 * P.back().y();
            f.path = {QPointF(pr.zMin, P.back().y()), QPointF(pr.zMin, f.dia / 2)};
            out.push_back(f);
        }
        // ---- kanallar
        auto grooves = [&](bool outside) {
            std::vector<LatheFeature> gs;
            const std::vector<std::pair<double, double>> rec = profileRecesses(pr, outside);
            for (const auto &g : rec) {
                const double zl = g.first, zr = g.second;
                auto at = [&](double z) { return outside ? pr.outerAt(z) : pr.innerAt(z); };
                const double wl = at(zl - 0.01), wr = at(zr + 0.01);
                if (wl < 0 || wr < 0) continue;
                const double wall = outside ? std::min(wl, wr) : std::max(wl, wr);
                double bot = outside ? 1e30 : -1e30;
                for (double z = zr - 1e-3; z > zl; z -= 0.05) bot = outside ? std::min(bot, at(z)) : std::max(bot, at(z));
                const double depth = outside ? wall - bot : bot - wall;
                if (depth < std::max(0.05, o.grooveMinDepth)) continue;
                if (zr - zl > o.grooveMaxWidth + 1e-6) continue;  // geniş girinti: kanal değil (ters kesim / profil)
                if (o.fullLimit) {
                    const double lim = outside ? o.turnZLimit : o.innerZLimit;
                    if (lim > 0 && zl < -lim) continue;
                }
                LatheFeature f;
                f.type = outside ? LatheFeature::Groove : LatheFeature::InnerGroove;
                f.zFront = zr;
                f.zBack = zl;
                f.dia = 2 * wall;
                f.dia2 = 2 * bot;
                f.depth = depth;
                f.path = cutPath(outside ? pr.outer : pr.inner, zr + 0.01, zl - 0.01);
                if (o.mergeStepGrooves && !gs.empty() && gs.back().zBack - f.zFront < 1.0) {
                    LatheFeature &m = gs.back();
                    m.zBack = f.zBack;
                    m.dia2 = outside ? std::min(m.dia2, f.dia2) : std::max(m.dia2, f.dia2);
                    m.depth = std::max(m.depth, f.depth);
                    m.path.insert(m.path.end(), f.path.begin(), f.path.end());
                } else
                    gs.push_back(f);
            }
            return gs;
        };
        std::vector<LatheFeature> og;
        if (o.groove && wantFront) {
            og = grooves(true);
            out.insert(out.end(), og.begin(), og.end());
        }
        // ---- diş (tahmini): standart metrik çapta silindir + önünde pah veya arkasında kanal
        if (o.thread) {
            for (const Cyl &c : cylinders(P, 3.0)) {
                double nom, pitch;
                if (!isoMetricThread(2 * c.r, nom, pitch)) continue;
                if (std::abs(c.r - maxR) < 1e-3 && c.z1 <= pr.zMin + 0.5) continue;
                bool chamfer = c.z0 > -1e-3 + 0 && frontR < c.r - 0.2;  // alından başlıyor ve alında pah var
                for (size_t i = 0; i + 1 < P.size(); ++i)
                    if (std::abs(P[i + 1].x() - c.z0) < 1e-3 && P[i].y() < c.r - 0.2 && P[i].x() - c.z0 < 4) chamfer = true;
                bool relief = false;
                for (const LatheFeature &g : og)
                    if (std::abs(g.zFront - c.z1) < 0.6) relief = true;
                if (!chamfer && !relief) continue;
                LatheFeature f;
                f.type = LatheFeature::Thread;
                f.estimated = true;
                f.dia = nom;
                f.pitch = pitch;
                f.dia2 = nom - 2 * 0.6134 * pitch;
                f.zFront = c.z0 > -4 ? 0.0 : c.z0;
                f.zBack = c.z1;
                if (o.fullLimit && o.turnZLimit > 0 && f.zBack < -o.turnZLimit) continue;
                f.path = {QPointF(f.zFront, c.r), QPointF(f.zBack, c.r)};
                if (wantFront) out.push_back(f);
            }
        }
        // ---- iç çap
        if (!pr.inner.empty()) {
            const Poly &I = pr.inner;
            double deepest = 0, minR = 1e30, maxRi = 0;
            for (const QPointF &q : I)
                if (q.y() > 0.01) { deepest = std::min(deepest, q.x()); minR = std::min(minR, q.y()); maxRi = std::max(maxRi, q.y()); }
            if (minR < 1e29) {
                // tam çapta derinlik: en küçük çaptaki son nokta
                double fullDepthZ = deepest;
                for (const QPointF &q : I) if (std::abs(q.y() - minR) < 1e-3) fullDepthZ = std::min(fullDepthZ, q.x());
                fullDepthZ = std::max(fullDepthZ, deepest);
                for (size_t i = 0; i + 1 < I.size(); ++i)
                    if (std::abs(I[i].y() - minR) < 1e-3 && std::abs(I[i + 1].y() - minR) < 1e-3) fullDepthZ = std::min(fullDepthZ, I[i + 1].x());
                const bool through = deepest <= pr.zMin + 0.05;
                if (2 * minR < o.minDia && wantFront) {
                    LatheFeature h;
                    h.type = LatheFeature::CenterHole;
                    h.dia = 2 * minR;
                    h.depth = o.innerDepthToDrill ? -fullDepthZ : -deepest;
                    if (through) h.depth = -pr.zMin;
                    h.zFront = 0;
                    h.zBack = -h.depth;
                    h.path = {QPointF(0, minR), QPointF(-h.depth, minR)};
                    out.push_back(h);
                }
                if (o.innerProfile && 2 * maxRi >= o.minDia && wantFront) {
                    // iç profil: alından, çap >= Minimum Çap olan bölüm (Min X Bitir) veya sonuna kadar
                    double zEnd = deepest;
                    if (o.innerFrontEnd == 0) {
                        zEnd = 0;
                        for (size_t i = 0; i < I.size(); ++i) {
                            if (I[i].y() < o.minDia / 2 - 1e-3) break;
                            zEnd = I[i].x();
                        }
                        if (zEnd > -0.01) zEnd = deepest;
                    }
                    if (o.innerZLimit > 0) zEnd = std::max(zEnd, -o.innerZLimit);
                    LatheFeature f;
                    f.type = LatheFeature::InnerProfile;
                    f.zFront = 0;
                    f.zBack = zEnd;
                    Poly path = cutPath(I, 0, zEnd);
                    if (o.removeHoleCenterline) {
                        Poly t;
                        for (const QPointF &q : path) if (q.y() > 0.01) t.push_back(q);
                        path.swap(t);
                    }
                    if (!o.innerIncludesGrooves) path = envelope(path, false);
                    f.path = path;
                    double mn = 1e30, mx = 0;
                    for (const QPointF &q : path) { mn = std::min(mn, q.y()); mx = std::max(mx, q.y()); }
                    f.dia = 2 * (mn < 1e29 ? mn : 0);
                    f.dia2 = 2 * mx;
                    if (path.size() >= 2) out.push_back(f);
                }
                if (o.groove && wantFront) {
                    const std::vector<LatheFeature> ig = grooves(false);
                    out.insert(out.end(), ig.begin(), ig.end());
                }
                if (o.thread) {
                    for (const Cyl &c : cylinders(I, 3.0)) {
                        for (const IsoSize &s : kIso) {
                            const double minor = s.d - 1.0825 * s.p;
                            if (std::abs(2 * c.r - minor) < 0.25) {
                                LatheFeature f;
                                f.type = LatheFeature::InnerThread;
                                f.estimated = true;
                                f.dia = s.d;
                                f.pitch = s.p;
                                f.dia2 = minor;
                                f.zFront = c.z0 > -4 ? 0.0 : c.z0;
                                f.zBack = c.z1;
                                f.path = {QPointF(f.zFront, c.r), QPointF(f.zBack, c.r)};
                                if (wantFront && 2 * c.r < 60) out.push_back(f);
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
    // ---- C ekseni delikleri
    if (worldModel && o.findMill && !worldModel->empty()) {
        struct H { int type; double dia, pcd, z, ang, depth; QVector3D mouth; double cover = 360; };
        std::vector<H> hs;
        for (HoleCyl h : holeCylinders(*worldModel)) {
            if (2 * h.r > o.maxHoleDia + 1e-6) continue;
            const double ax = std::abs(h.d.x());
            if (ax > 0.995) {
                // eksenel: ağız alın tarafı (büyük x)
                if (h.d.x() > 0) { h.c += h.d * float(h.len); h.d = -h.d; }
                const double dist = std::hypot(h.c.y(), h.c.z());
                if (dist < 0.5) continue;  // eksen deliği: iç profilde
                H x{0, 2 * h.r, 2 * dist, h.c.x(), normDeg(std::atan2(h.c.y(), h.c.z()) * 180 / kPiF), h.len, h.c};
                x.depth = h.len - double(h.c.x());  // z = 0'dan delik dibine
                x.cover = h.cover;
                hs.push_back(x);
            } else if (ax < 0.02) {
                // radyal: ekseni torna ekseninden geçmeli
                const QVector2D dyz(h.d.y(), h.d.z());
                const QVector2D cyz(h.c.y(), h.c.z());
                const QVector2D dn = dyz.normalized();
                const double off = std::abs(cyz.x() * dn.y() - cyz.y() * dn.x());
                if (off > 0.5) continue;
                // ağız dışarıda: dışa bakan yön
                QVector3D mouth = h.c, inDir = h.d;
                const QVector3D other = h.c + h.d * float(h.len);
                if (QVector2D(other.y(), other.z()).length() > QVector2D(h.c.y(), h.c.z()).length()) { mouth = other; inDir = -h.d; }
                const double rMouth = QVector2D(mouth.y(), mouth.z()).length();
                const double rIn = QVector2D((mouth + inDir * float(h.len)).y(), (mouth + inDir * float(h.len)).z()).length();
                const double surf = job.profile.valid() ? job.profile.outerAt(mouth.x()) : rMouth;
                H x{1, 2 * h.r, 0, mouth.x(), normDeg(std::atan2(-inDir.y(), -inDir.z()) * 180 / kPiF), (surf > 0 ? surf : rMouth) - rIn, mouth, h.cover};
                hs.push_back(x);
            } else {
                LatheFeature f;
                f.type = LatheFeature::AngledHole;
                f.dia = 2 * h.r;
                f.marks.push_back(h.c);
                out.push_back(f);
            }
        }
        // aynı deliğin parçaları (iki yarım silindir) birleşir
        std::vector<H> u;
        for (const H &h : hs) {
            bool dup = false;
            for (H &e : u)
                if (e.type == h.type && std::abs(e.dia - h.dia) < 0.05 && std::abs(e.pcd - h.pcd) < 0.05 && std::abs(e.z - h.z) < 0.05 &&
                    std::min(std::abs(e.ang - h.ang), 360 - std::abs(e.ang - h.ang)) < 0.5) { e.depth = std::max(e.depth, h.depth); e.cover = std::min(360.0, e.cover + h.cover); dup = true; break; }
            if (!dup) u.push_back(h);
        }
        // tam delik: yüzeyleri ekseni çevreliyor (cep / kama kanalı ucundaki yarım silindir değil)
        u.erase(std::remove_if(u.begin(), u.end(), [](const H &h) { return h.cover < 300; }), u.end());
        // şablon: aynı çap / daire / Z / derinlik, eşit aralık
        std::vector<bool> used(u.size(), false);
        for (size_t i = 0; i < u.size(); ++i) {
            if (used[i]) continue;
            if ((u[i].type == 0 && !o.axialHoles) || (u[i].type == 1 && !o.radialHoles)) { used[i] = true; continue; }
            std::vector<size_t> grp{i};
            if (o.matchPatterns)
                for (size_t j = i + 1; j < u.size(); ++j)
                    if (!used[j] && u[j].type == u[i].type && std::abs(u[j].dia - u[i].dia) < 0.05 && std::abs(u[j].pcd - u[i].pcd) < 0.05 &&
                        std::abs(u[j].z - u[i].z) < 0.05 && std::abs(u[j].depth - u[i].depth) < 0.1)
                        grp.push_back(j);
            std::sort(grp.begin(), grp.end(), [&](size_t a, size_t b) { return u[a].ang < u[b].ang; });
            bool even = grp.size() > 1;
            for (size_t k = 0; k < grp.size() && even; ++k) {
                const double a0 = u[grp[k]].ang, a1 = k + 1 < grp.size() ? u[grp[k + 1]].ang : u[grp[0]].ang + 360;
                if (std::abs((a1 - a0) - 360.0 / double(grp.size())) > 0.5) even = false;
            }
            if (!even) grp.resize(1);
            LatheFeature f;
            f.type = u[i].type == 0 ? LatheFeature::AxialHoles : LatheFeature::RadialHoles;
            f.dia = u[i].dia;
            f.pcd = u[i].pcd;
            f.zFront = f.zBack = u[i].z;
            f.angle = u[grp[0]].ang;
            f.count = int(grp.size());
            f.depth = u[i].depth;
            for (size_t k : grp) { used[k] = true; f.marks.push_back(u[k].mouth); }
            out.push_back(f);
        }
    }
    // ---- C ekseni freze unsurları (alından G12.1 / yandan G07.1)
    if (worldModel && o.findMill && (o.faceMill || o.sideMill) && !worldModel->empty()) {
        const std::vector<LatheFeature> mf = findMillFeatures(job, *worldModel, out, o);
        // Profil kesiti alın cebinden geçince cep "eksen deliği" gibi görünür: delik çemberi cebin
        // içinde kalıyor ve derinlikleri aynıysa bu delik değil, cebin kendisidir.
        auto inPoly = [](const Poly &pl, const QPointF &q) {
            bool in = false;
            for (size_t i = 0, j = pl.size() - 1; i < pl.size(); j = i++)
                if ((pl[i].y() > q.y()) != (pl[j].y() > q.y()) &&
                    q.x() < (pl[j].x() - pl[i].x()) * (q.y() - pl[i].y()) / (pl[j].y() - pl[i].y()) + pl[i].x())
                    in = !in;
            return in;
        };
        out.erase(std::remove_if(out.begin(), out.end(), [&](const LatheFeature &h) {
            if (h.type != LatheFeature::CenterHole) return false;
            for (const LatheFeature &f : mf) {
                if (f.type != LatheFeature::FaceMill || f.mill.remove.empty() || std::abs(f.mill.zBottom() - h.zBack) > 0.1) continue;
                bool all = true;
                for (int k = 0; k < 24 && all; ++k) {
                    const double t = 2 * 3.14159265358979 * k / 24, r = h.dia / 2 * 0.97;
                    const QPointF q(r * std::cos(t), r * std::sin(t));
                    bool any = false;
                    for (const Poly &pl : f.mill.remove.front()) any = any || inPoly(pl, q);
                    all = any;
                }
                if (all) return true;
            }
            return false;
        }), out.end());
        out.insert(out.end(), mf.begin(), mf.end());
    }
    return out;
}

std::vector<OpKind> featureOps(const LatheFeature &f) {
    using K = OpKind;
    switch (f.type) {
    case LatheFeature::OuterProfile: return {K::RoughOD, K::FinishOD, K::WaveTurn, K::RoughProfile};
    case LatheFeature::FrontFace: return {K::Face};
    case LatheFeature::Groove: return {K::GrooveOD, K::FinishGroove};
    case LatheFeature::Thread: return {K::ThreadOD, K::ThreadProfile};
    case LatheFeature::InnerProfile: return {K::RoughID, K::FinishID};
    case LatheFeature::InnerGroove: return {K::GrooveID, K::FinishGroove};
    case LatheFeature::InnerThread: return {K::ThreadID};
    case LatheFeature::CenterHole: return {K::Drill, K::CenterDrill, K::Tap};
    case LatheFeature::AxialHoles: return {K::CDrillAxial, K::CTapAxial};
    case LatheFeature::RadialHoles: return {K::CDrillRadial, K::CTapRadial};
    case LatheFeature::FaceMill: return {K::CMillFace};
    case LatheFeature::SideMill: return {K::CMillSide};
    default: return {};
    }
}

void applyFeature(Operation &op, const LatheFeature &f, const Job &job) {
    OpParams &p = op.p;
    // kör delikte kılavuz dibe 3 adım kala durur, boydan boya delikte 3 adım taşar
    auto tapDepth = [&](bool through) { return through ? f.depth + 3 * p.pitch : std::max(p.pitch, f.depth - 3 * p.pitch); };
    switch (f.type) {
    case LatheFeature::OuterProfile: case LatheFeature::InnerProfile:
        break;  // tüm profil (kısmi işleme v0.38'de kaldırıldı)
    case LatheFeature::FrontFace:
        p.faceToDia = f.dia > 0.01 ? f.dia : -1;
        break;
    case LatheFeature::Groove: case LatheFeature::InnerGroove:
        p.autoGroove = false;  // yalnız bu kanal: elle kanal ölçüleri unsurdan
        p.grooveZ = f.zFront;
        p.grooveWidth = f.zFront - f.zBack;
        p.grooveDia = f.dia2;
        break;
    case LatheFeature::Thread: case LatheFeature::InnerThread:
        p.autoThread = false;
        p.threadDia = f.dia;
        p.threadZ0 = f.zFront;
        p.threadZ1 = f.zBack;
        if (f.pitch > 0) p.pitch = f.pitch;
        break;
    case LatheFeature::CenterHole:
        if (op.kind == OpKind::Drill) { p.depth = f.depth; p.fullDiaDepth = true; }
        if (op.kind == OpKind::Tap) p.depth = tapDepth(job.profile.valid() && f.depth >= -job.profile.zMin - 0.01);
        break;
    case LatheFeature::AxialHoles:
        p.pcd = f.pcd;
        p.holeCount = f.count;
        p.startAngle = f.angle;
        p.depth = isTap(op.kind) ? tapDepth(job.profile.valid() && f.depth >= -job.profile.zMin - 0.01) : f.depth;
        break;
    case LatheFeature::RadialHoles:
        p.radialZ = f.zFront;
        p.holeCount = f.count;
        p.startAngle = f.angle;
        p.depth = isTap(op.kind) ? tapDepth(false) : f.depth;
        break;
    case LatheFeature::FaceMill: case LatheFeature::SideMill:
        op.mill = f.mill;
        break;
    default: break;
    }
    if (op.name.isEmpty()) op.name = opKindName(op.kind) + QStringLiteral(" · ") + f.typeName();
    op.dirty = true;
}

QJsonObject LatheFeatureOptions::toJson() const {
    QJsonObject o;
#define FJ(x) o[QStringLiteral(#x)] = x;
    FJ(findTurn) FJ(onlyFront) FJ(onlyBack) FJ(profile) FJ(frontFace) FJ(backFace) FJ(groove) FJ(thread) FJ(frontStart) FJ(frontEnd)
    FJ(frontFaceEnd) FJ(backStart) FJ(backFaceEnd) FJ(innerProfile) FJ(minDia) FJ(innerFrontStart) FJ(innerFrontEnd) FJ(findMill)
    FJ(axialHoles) FJ(radialHoles) FJ(maxHoleDia) FJ(turnZLimit) FJ(backTurnZLimit) FJ(innerZLimit) FJ(backBarZLimit) FJ(fullLimit)
    FJ(innerDepthToDrill) FJ(removeHoleCenterline) FJ(matchPatterns) FJ(profileIncludesGrooves) FJ(faceIncludesGrooves)
    FJ(innerIncludesGrooves) FJ(includePatternFeatures) FJ(grooveMaxWidth) FJ(grooveMinDepth) FJ(mergeStepGrooves) FJ(faceMill) FJ(sideMill)
#undef FJ
    return o;
}

void LatheFeatureOptions::fromJson(const QJsonObject &o) {
#define FB(x) x = o.value(QStringLiteral(#x)).toBool(x);
#define FI(x) x = o.value(QStringLiteral(#x)).toInt(x);
#define FD(x) x = o.value(QStringLiteral(#x)).toDouble(x);
    FB(findTurn) FB(onlyFront) FB(onlyBack) FB(profile) FB(frontFace) FB(backFace) FB(groove) FB(thread) FI(frontStart) FI(frontEnd)
    FI(frontFaceEnd) FI(backStart) FI(backFaceEnd) FB(innerProfile) FD(minDia) FI(innerFrontStart) FI(innerFrontEnd) FB(findMill)
    FB(axialHoles) FB(radialHoles) FD(maxHoleDia) FD(turnZLimit) FD(backTurnZLimit) FD(innerZLimit) FD(backBarZLimit) FB(fullLimit)
    FB(innerDepthToDrill) FB(removeHoleCenterline) FB(matchPatterns) FB(profileIncludesGrooves) FB(faceIncludesGrooves)
    FB(innerIncludesGrooves) FB(includePatternFeatures) FD(grooveMaxWidth) FD(grooveMinDepth) FB(mergeStepGrooves) FB(faceMill) FB(sideMill)
#undef FB
#undef FI
#undef FD
}

}  // namespace lathe
