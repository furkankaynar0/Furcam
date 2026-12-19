#include "RoughExtras.h"

#include "Features.h"
#include "HeightMap.h"
#include "Roughing.h"

#include <algorithm>
#include <cmath>

namespace roughx {
namespace {

constexpr double kPi = 3.14159265358979323846;

double hyp2(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }

void addTri(Mesh &m, QVector3D a, QVector3D b, QVector3D c) {
    Triangle t;
    t.v[0] = a;
    t.v[1] = b;
    t.v[2] = c;
    QVector3D n = QVector3D::crossProduct(b - a, c - a);
    if (n.lengthSquared() > 0) n.normalize();
    t.normal = n;
    m.triangles.push_back(t);
}

void addBox(Mesh &m, QVector3D lo, QVector3D hi) {
    const QVector3D p[8] = {{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()}, {hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
                            {lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()}, {hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
    const int f[6][4] = {{4, 5, 6, 7}, {3, 2, 1, 0}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    for (const auto &q : f) {
        addTri(m, p[q[0]], p[q[1]], p[q[2]]);
        addTri(m, p[q[0]], p[q[2]], p[q[3]]);
    }
}

}  // namespace

Mesh withFixtures(const Mesh &mesh, const OpParams &p) {
    Mesh m = mesh;
    if (!p.fixtureCheck || p.fixtures.empty()) return m;
    const Bounds b = mesh.bounds();
    const float c = float(std::max(0.0, p.fixtureClear));
    for (const OpParams::Fixture &f : p.fixtures) {
        const float x0 = float(std::min(f.x0, f.x1)) - c, x1 = float(std::max(f.x0, f.x1)) + c;
        const float y0 = float(std::min(f.y0, f.y1)) - c, y1 = float(std::max(f.y0, f.y1)) + c;
        if (x1 - x0 < 1e-3f || y1 - y0 < 1e-3f) continue;
        addBox(m, QVector3D(x0, y0, b.valid ? b.min.z() : float(f.top) - 1.f), QVector3D(x1, y1, float(f.top) + c));
    }
    return m;
}

Mesh withCappedHoles(const Mesh &mesh, const std::vector<Feature> &features, double maxDia, int *capped) {
    Mesh m = mesh;
    int n = 0;
    for (const Feature &f : features) {
        if (f.type != Feature::Hole || f.diameter <= 0) continue;
        if (maxDia > 1e-6 && f.diameter > maxDia + 1e-6) continue;
        const int seg = 64;
        const float r = float(f.diameter / 2.0 + 0.02);  // ağız kenarıyla aralık kalmasın
        const QVector3D c(float(f.center.x()), float(f.center.y()), float(f.topZ));
        for (int k = 0; k < seg; ++k) {
            const double a0 = 6.283185307179586 * k / seg, a1 = 6.283185307179586 * (k + 1) / seg;
            Triangle t;
            t.v[0] = c;
            t.v[1] = c + QVector3D(float(r * std::cos(a0)), float(r * std::sin(a0)), 0.f);
            t.v[2] = c + QVector3D(float(r * std::cos(a1)), float(r * std::sin(a1)), 0.f);
            t.normal = QVector3D(0, 0, 1);
            t.face = -1;  // gerçek yüzey yok: hesap üçgenin kendisiyle yapılır
            m.triangles.push_back(t);
        }
        ++n;
    }
    if (!m.colors.empty()) m.colors.resize(m.triangles.size(), m.colors.back());
    if (capped) *capped = n;
    return m;
}

double fixtureTop(const OpParams &p) {
    double t = -1e30;
    if (p.fixtureCheck)
        for (const OpParams::Fixture &f : p.fixtures) t = std::max(t, f.top + std::max(0.0, p.fixtureClear));
    return t;
}

void undercutNote(Operation &op, const MachiningContext &ctx) {
    Toolpath &tp = op.path;
        double area = 0;
        Bounds ub;
        for (const Triangle &t : ctx.mesh->triangles) {
            QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
            const double a2 = n.length();
            if (a2 < 1e-12) continue;
            n /= float(a2);
            const float cz = (t.v[0].z() + t.v[1].z() + t.v[2].z()) / 3.f;
            if (n.z() < -0.05f && cz > ctx.model.min.z() + 0.01f) {
                area += 0.5 * a2;
                for (const QVector3D &v : t.v) ub.expand(v);
            }
        }
        if (area > 0.01) {
            tp.notes << QStringLiteral("TERSKESIM: %1 MM2, X%2..%3 Y%4..%5 Z%6..%7 (TAKIM ULASAMAZ)")
                            .arg(area, 0, 'f', 1)
                            .arg(ub.min.x(), 0, 'f', 1).arg(ub.max.x(), 0, 'f', 1)
                            .arg(ub.min.y(), 0, 'f', 1).arg(ub.max.y(), 0, 'f', 1)
                            .arg(ub.min.z(), 0, 'f', 1).arg(ub.max.z(), 0, 'f', 1);
            op.warnings << QStringLiteral("Terskesim bulundu: %1 mm² alttan görünen yüzey; 3 eksende bu bölgeler işlenemez.").arg(area, 0, 'f', 1);
        } else {
            tp.notes << QStringLiteral("TERSKESIM YOK");
        }
    }

void apply(Operation &op, const MachiningContext &ctx, const Tool &tool) {
    OpParams &p = op.p;
    Toolpath &tp = op.path;
    if (tp.moves.empty()) return;
    const double R = tool.diameter / 2.0, D = tool.diameter;
    const double sOff = std::max(0.0, p.stockOffset);
    const double stockTop = ctx.stock.max.z() + sOff;
    const double bottomRise = tool.type == ToolType::BallEndMill ? R : std::min(tool.cornerRadius, R);
    std::vector<Move> &mv = tp.moves;

    // ---- 1) Yaklaşma: dik dalışlar dalma ilerlemesi yüzdesiyle, rampa / helis yaklaşma ilerleme yüzdesiyle; devir yüzdesi ----
    for (size_t i = 1; i < mv.size(); ++i) {
        Move &m = mv[i];
        const QVector3D a = mv[i - 1].p;
        const double dz = m.p.z() - a.z();
        const double dxy = std::hypot(m.p.x() - a.x(), m.p.y() - a.y());
        if (m.type == Move::Rapid || dz > -1e-4) continue;
        if (m.type == Move::Plunge || dxy < 1e-4) m.feedPct = float(m.feedPct * p.plungeFeedPct / 100.0);
        else m.feedPct = float(m.feedPct * p.approachFeedPct / 100.0);
        m.rpmPct = float(p.approachRpmPct);
    }

    // ---- 2) Ön delik: malzemeye inilen her yer bir ön delik; iniş, delikten dik dalışa çevrilir ----
    if (p.preDrillCreate) {
        std::vector<Move> out;
        out.reserve(mv.size());
        std::vector<size_t> remap(mv.size() + 1, 0);
        size_t i = 0;
        auto descending = [&](size_t k) {
            if (k == 0 || mv[k].type == Move::Rapid) return false;
            return mv[k].p.z() < mv[k - 1].p.z() - 1e-4;
        };
        while (i < mv.size()) {
            remap[i] = out.size();
            if (!descending(i)) {
                out.push_back(mv[i++]);
                continue;
            }
            size_t j = i;
            while (j + 1 < mv.size() && descending(j + 1)) ++j;
            const QVector3D S = mv[i - 1].p, E = mv[j].p;
            if (S.z() - E.z() > std::max(0.0, p.maxPlunge) + 1e-3) {
                // Ön delik inişin başladığı yerde: oraya dik dalınır, iniş yolu (rampa / helis) dip seviyede izlenir
                const QVector3D H(S.x(), S.y(), E.z());
                bool dup = false;
                for (const QVector3D &q : tp.preDrill) dup = dup || (std::hypot(q.x() - H.x(), q.y() - H.y()) < 0.01 && std::abs(q.z() - H.z()) < 0.01);
                if (!dup) tp.preDrill.push_back(H);
                Move d = mv[i];
                d.type = Move::Plunge;
                d.p = H;
                d.feedPct = float(p.plungeFeedPct);
                d.rpmPct = float(p.approachRpmPct);
                out.push_back(d);
                QVector3D last = H;
                for (size_t k = i; k <= j; ++k) {
                    remap[k] = out.size();
                    const QVector3D q(mv[k].p.x(), mv[k].p.y(), E.z());
                    if ((q - last).length() < 1e-4f) continue;
                    Move h = mv[k];
                    h.type = Move::Feed;
                    h.p = q;
                    h.feedPct = 100.f;
                    h.rpmPct = 100.f;
                    out.push_back(h);
                    last = q;
                }
            } else {
                for (size_t k = i; k <= j; ++k) {
                    remap[k] = out.size();
                    out.push_back(mv[k]);
                }
            }
            i = j + 1;
        }
        remap[mv.size()] = out.size();
        for (size_t &s : tp.levelStarts) s = remap[std::min(s, mv.size())];
        mv = std::move(out);
        if (!tp.preDrill.empty()) {
            tp.notes << QStringLiteral("ON DELIK %1 / KATMAN %2: %3 NOKTA, MIN CAP %4")
                            .arg(p.preDrillGroup.toUpper(), p.preDrillLayer.toUpper())
                            .arg(tp.preDrill.size())
                            .arg(D, 0, 'f', 1);
            for (const QVector3D &q : tp.preDrill)
                tp.notes << QStringLiteral("ON DELIK X%1 Y%2 Z%3").arg(q.x(), 0, 'f', 3).arg(q.y(), 0, 'f', 3).arg(q.z(), 0, 'f', 3);
            op.warnings << QStringLiteral("Ön delik: %1 dalış yeri en az Ø%2 mm önceden delinmeli (noktalar çizime eklendi).")
                               .arg(tp.preDrill.size())
                               .arg(D, 0, 'f', 1);
        }
    }

    // ---- 3) Kavramaya göre: ilerlemeyi uyarla, tam genişlikte kesim (trokoidal / açılı / talaş ilerlemesi) ----
    const bool engage = p.adaptFeed || std::abs(p.slotFeedPct - 100.0) > 1e-6 || p.avoidSlot || p.trochoidal || p.angledCut;
    if (engage && ctx.mesh && !ctx.mesh->empty()) {
        if (op.type == OpType::RestRough) {
            op.warnings << QStringLiteral("Artık işlemede ham parça önceki takıma göre bilinmediği için kavramaya göre ilerleme / talaş seçenekleri uygulanmadı.");
        } else {
            const double er = std::clamp(D / 25.0, 0.1, 1.0);
            const double sx0 = ctx.stock.min.x() - sOff, sy0 = ctx.stock.min.y() - sOff, sx1 = ctx.stock.max.x() + sOff, sy1 = ctx.stock.max.y() + sOff;
            const double extra = std::max({double(ctx.model.min.x()) - sx0, double(ctx.model.min.y()) - sy0, sx1 - double(ctx.model.max.x()),
                                           sy1 - double(ctx.model.max.y()), 0.0});
            const HeightMap hm = HeightMap::fromMesh(*ctx.mesh, er, extra + D + 3, ctx.model.min.z());
            HeightMap cl = computeClMap(hm, tool, p.effXY());
            rough::applyZAllowance(cl, p);
            const int nx = hm.nx, ny = hm.ny;
            const size_t N = static_cast<size_t>(nx) * ny;
            std::vector<unsigned char> regionMask;
            if (ctx.region) regionMask = rasterizeRegion(*ctx.region, hm.x0, hm.y0, er, nx, ny);
            std::vector<float> st(N);
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const double x = hm.xAt(i), y = hm.yAt(j);
                    const bool in = x >= sx0 && x <= sx1 && y >= sy0 && y <= sy1;
                    st[static_cast<size_t>(j) * nx + i] = in ? std::max(float(stockTop), hm.at(i, j)) : hm.at(i, j);
                }
            const int rc = static_cast<int>(std::ceil(R / er));
            auto cellOf = [&](QPointF q, int &i, int &j) {
                i = static_cast<int>(std::lround((q.x() - hm.x0) / er));
                j = static_cast<int>(std::lround((q.y() - hm.y0) / er));
            };
            // Takımın önündeki yarım diskte malzeme oranı
            auto engagement = [&](QPointF q, QPointF d, double z) {
                int ic, jc;
                cellOf(q, ic, jc);
                int tot = 0, mat = 0;
                for (int j = jc - rc; j <= jc + rc; ++j)
                    for (int i = ic - rc; i <= ic + rc; ++i) {
                        const QPointF c(hm.x0 + i * er, hm.y0 + j * er);
                        const QPointF v = c - q;
                        if (v.x() * v.x() + v.y() * v.y() > R * R || v.x() * d.x() + v.y() * d.y() < 0) continue;
                        ++tot;
                        if (i >= 0 && j >= 0 && i < nx && j < ny && st[static_cast<size_t>(j) * nx + i] > z + bottomRise + 0.05) ++mat;
                    }
                return tot > 0 ? double(mat) / tot : 0.0;
            };
            auto stamp = [&](QPointF a, QPointF c, double z) {
                const double zr = z + bottomRise;
                const int i0 = std::max(0, static_cast<int>(std::floor((std::min(a.x(), c.x()) - R - hm.x0) / er)));
                const int i1 = std::min(nx - 1, static_cast<int>(std::ceil((std::max(a.x(), c.x()) + R - hm.x0) / er)));
                const int j0 = std::max(0, static_cast<int>(std::floor((std::min(a.y(), c.y()) - R - hm.y0) / er)));
                const int j1 = std::min(ny - 1, static_cast<int>(std::ceil((std::max(a.y(), c.y()) + R - hm.y0) / er)));
                const QPointF d = c - a;
                const double dd = d.x() * d.x() + d.y() * d.y();
                for (int j = j0; j <= j1; ++j)
                    for (int i = i0; i <= i1; ++i) {
                        const QPointF q(hm.xAt(i), hm.yAt(j));
                        double t = dd > 1e-12 ? ((q.x() - a.x()) * d.x() + (q.y() - a.y()) * d.y()) / dd : 0.0;
                        t = std::clamp(t, 0.0, 1.0);
                        if (hyp2(q, a + d * t) > R) continue;
                        float &s = st[static_cast<size_t>(j) * nx + i];
                        s = std::min(s, static_cast<float>(std::max<double>(zr, hm.at(i, j))));
                    }
            };
            auto clOK = [&](QPointF q, double z) {
                const double fi = (q.x() - hm.x0) / er, fj = (q.y() - hm.y0) / er;
                const int i0 = static_cast<int>(std::floor(fi)), j0 = static_cast<int>(std::floor(fj));
                for (int j = j0; j <= j0 + 1; ++j)
                    for (int i = i0; i <= i0 + 1; ++i) {
                        if (i < 0 || j < 0 || i >= nx || j >= ny) return false;
                        if (cl.at(i, j) > z + 1e-3) return false;
                        if (!regionMask.empty() && !regionMask[static_cast<size_t>(j) * nx + i]) return false;
                    }
                return true;
            };
            // Yan paso kadar şerit için aynı ölçüyle beklenen oran
            double nominal = 0;
            {
                const double ae = std::clamp(D * p.stepOverPct / 100.0, 0.01, D);
                int tot = 0, in = 0;
                for (int a = -60; a <= 60; ++a)
                    for (int b = 0; b <= 60; ++b) {
                        const double x = a / 60.0 * R, y = b / 60.0 * R;  // y: ileri, x: yanal
                        if (x * x + y * y > R * R) continue;
                        ++tot;
                        if (x > R - ae) ++in;
                    }
                nominal = std::max(0.02, double(in) / std::max(1, tot));
            }
            const double pieceLen = std::max(2 * er, D / 6.0);
            const double tanA = std::tan(std::clamp(p.angledDeg, 0.5, 45.0) * kPi / 180.0);
            int trochCount = 0, angledCount = 0, slotCount = 0;
            std::vector<Move> out;
            out.reserve(mv.size() * 2);
            std::vector<size_t> remap(mv.size() + 1, 0);
            bool lastSimple = false;
            auto pushFeed = [&](const Move &tmpl, QVector3D q, float pct, bool simple) {
                if (simple && lastSimple && !out.empty() && out.size() >= 2 && std::abs(out.back().feedPct - pct) < 1e-3f &&
                    std::abs(out.back().p.z() - q.z()) < 1e-6f && out.back().type == Move::Feed) {
                    const QVector3D a = out[out.size() - 2].p, b = out.back().p;
                    const QPointF u(b.x() - a.x(), b.y() - a.y()), w(q.x() - b.x(), q.y() - b.y());
                    const double cr = u.x() * w.y() - u.y() * w.x(), dt = u.x() * w.x() + u.y() * w.y();
                    if (std::abs(cr) < 1e-6 * std::max(1.0, std::hypot(u.x(), u.y()) * std::hypot(w.x(), w.y())) && dt > 0) {
                        out.back().p = q;
                        return;
                    }
                }
                Move m = tmpl;
                m.type = Move::Feed;
                m.p = q;
                m.feedPct = pct;
                out.push_back(m);
                lastSimple = simple;
            };
            for (size_t k = 0; k < mv.size(); ++k) {
                remap[k] = out.size();
                const Move &m = mv[k];
                if (k == 0) {
                    out.push_back(m);
                    lastSimple = false;
                    continue;
                }
                const QVector3D a3 = mv[k - 1].p;
                const double dz = m.p.z() - a3.z();
                const QPointF a(a3.x(), a3.y()), b(m.p.x(), m.p.y());
                const double L = hyp2(a, b);
                if (m.type != Move::Feed || std::abs(dz) > 1e-4 || L < 1e-3) {
                    out.push_back(m);
                    lastSimple = false;
                    if (m.type != Move::Rapid) stamp(a, b, std::max(a3.z(), m.p.z()));
                    continue;
                }
                const double z = m.p.z();
                const QPointF d = (b - a) / L;
                const int n = std::max(1, static_cast<int>(std::ceil(L / pieceLen)));
                for (int s = 0; s < n; ++s) {
                    const QPointF pa = a + (b - a) * (double(s) / n), pb = a + (b - a) * (double(s + 1) / n);
                    const double f = engagement(pb, d, z);
                    const bool full = f > 0.92;
                    float pct = m.feedPct;
                    if (p.adaptFeed) {
                        const double ad = f < 0.02 ? p.adaptMaxPct : std::clamp(100.0 * nominal / f, p.adaptMinPct, p.adaptMaxPct);
                        pct = float(pct * ad / 100.0);
                    }
                    bool done = false;
                    if (full && (p.avoidSlot || p.trochoidal)) {
                        // Trokoidal: takım merkezi döngülerle ilerler; döngü modeli oyuyorsa düz kesime dönülür
                        const double rt = std::max(er, (p.slotWidth2 > 1e-6 ? p.slotWidth2 : 0.2 * D) / 2.0);
                        const double plen = hyp2(pa, pb);
                        double sl = std::max(er, D * std::max(1.0, p.trochStepPct) / 100.0);
                        const int nl = std::max(1, static_cast<int>(std::ceil(plen / sl)));
                        sl = plen / nl;
                        const int segs = p.slotNoRound ? 6 : 24;
                        QPointF nrm(-d.y(), d.x());
                        if (!p.climb) nrm = -nrm;
                        std::vector<QPointF> pts;
                        pts.push_back(pa - nrm * rt);
                        for (int q = 1; q <= nl * segs; ++q) {
                            const double th = 2 * kPi * q / segs;
                            const QPointF c = pa + d * (sl * th / (2 * kPi));
                            pts.push_back(c + (d * std::sin(th) - nrm * std::cos(th)) * rt);
                        }
                        pts.push_back(pb);
                        bool ok = true;
                        for (const QPointF &q : pts) ok = ok && clOK(q, z);
                        if (ok) {
                            QPointF prev = pa;
                            for (const QPointF &q : pts) {
                                pushFeed(m, QVector3D(float(q.x()), float(q.y()), float(z)), float(m.feedPct), false);
                                stamp(prev, q, z);
                                prev = q;
                            }
                            ++trochCount;
                            done = true;
                        }
                    }
                    if (!done && full && p.angledCut) {
                        // Açılı kesim: tam genişlikteki parça bir üst seviyeden eğimle (zikzak rampa) inilerek kesilir
                        double zTop = z + std::max(0.05, p.stepDown);
                        int ic, jc;
                        cellOf((pa + pb) / 2, ic, jc);
                        double smax = z;
                        for (int j = std::max(0, jc - rc); j <= std::min(ny - 1, jc + rc); ++j)
                            for (int i = std::max(0, ic - rc); i <= std::min(nx - 1, ic + rc); ++i) smax = std::max<double>(smax, st[static_cast<size_t>(j) * nx + i]);
                        zTop = std::min(zTop, smax - bottomRise);
                        const double plen = hyp2(pa, pb);
                        if (zTop > z + 0.01 && plen > 1e-3) {
                            const float sp = float(m.feedPct * p.slotFeedPct / 100.0);
                            pushFeed(m, QVector3D(float(pa.x()), float(pa.y()), float(zTop)), sp, false);
                            double zc = zTop;
                            bool atA = true;
                            while (zc > z + 1e-6) {
                                zc = std::max(z, zc - plen * tanA);
                                const QPointF t = atA ? pb : pa;
                                pushFeed(m, QVector3D(float(t.x()), float(t.y()), float(zc)), sp, false);
                                atA = !atA;
                            }
                            if (atA) pushFeed(m, QVector3D(float(pb.x()), float(pb.y()), float(z)), sp, false);
                            else {
                                pushFeed(m, QVector3D(float(pa.x()), float(pa.y()), float(z)), sp, false);
                                pushFeed(m, QVector3D(float(pb.x()), float(pb.y()), float(z)), sp, false);
                            }
                            ++angledCount;
                            done = true;
                        }
                    }
                    if (!done) {
                        if (full) {
                            pct = float(pct * p.slotFeedPct / 100.0);
                            ++slotCount;
                        }
                        pushFeed(m, QVector3D(float(pb.x()), float(pb.y()), float(z)), pct, true);
                    }
                    stamp(pa, pb, z);
                }
            }
            remap[mv.size()] = out.size();
            for (size_t &s : tp.levelStarts) s = remap[std::min(s, mv.size())];
            mv = std::move(out);
            if (trochCount) op.warnings << QStringLiteral("Tam genişlikte %1 kesim trokoidal yapıldı.").arg(trochCount);
            if (angledCount) op.warnings << QStringLiteral("Tam genişlikte %1 kesim açılı (rampa) yapıldı.").arg(angledCount);
            if (slotCount && std::abs(p.slotFeedPct - 100.0) > 1e-6)
                op.warnings << QStringLiteral("Tam genişlikte %1 parça talaş ilerlemesiyle (%2) kesildi.").arg(slotCount).arg(p.slotFeedPct, 0, 'f', 0);
        }
    }

    // ---- 4) İşlem sonunda güvenlik mesafesine çık ----
    if (p.endRetract == 2 && !mv.empty()) {
        const double zz = std::max<double>(mv.back().p.z(), stockTop + std::max(0.05, p.approachDist));
        if (zz > mv.back().p.z() + 1e-4) {
            Move m;
            m.type = Move::Rapid;
            m.p = QVector3D(mv.back().p.x(), mv.back().p.y(), float(zz));
            mv.push_back(m);
        }
    }

    // ---- 5) Notlar: terskesim, fikstür, kısmi işleme ----
    if (p.findUndercut && ctx.mesh) undercutNote(op, ctx);
    if (p.fixtureCheck && !p.fixtures.empty()) tp.notes << QStringLiteral("FIKSTUR KONTROLU: %1 FIKSTUR, PAY %2").arg(p.fixtures.size()).arg(p.fixtureClear, 0, 'f', 1);
    if (p.partial)
        tp.notes << QStringLiteral("KISMI ISLEME X%1..%2 Y%3..%4")
                        .arg(std::min(p.partX0, p.partX1), 0, 'f', 1).arg(std::max(p.partX0, p.partX1), 0, 'f', 1)
                        .arg(std::min(p.partY0, p.partY1), 0, 'f', 1).arg(std::max(p.partY0, p.partY1), 0, 'f', 1);
}

}  // namespace roughx
