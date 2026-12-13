#include "HeightMap.h"

#include <stdexcept>
#include <string>

#include <algorithm>
#include <cmath>
#include <thread>

double HeightMap::sample(double x, double y) const {
    const double fx = (x - x0) / res, fy = (y - y0) / res;
    int i = static_cast<int>(std::floor(fx)), j = static_cast<int>(std::floor(fy));
    i = std::clamp(i, 0, nx - 2);
    j = std::clamp(j, 0, ny - 2);
    const double tx = std::clamp(fx - i, 0.0, 1.0), ty = std::clamp(fy - j, 0.0, 1.0);
    const double a = at(i, j) * (1 - tx) + at(i + 1, j) * tx;
    const double b = at(i, j + 1) * (1 - tx) + at(i + 1, j + 1) * tx;
    return a * (1 - ty) + b * ty;
}

HeightMap HeightMap::fromMesh(const Mesh &mesh, double res, double margin, double floorZ) {
    HeightMap h;
    const Bounds b = mesh.bounds();
    h.res = res;
    h.floorZ = floorZ;
    h.x0 = b.min.x() - margin;
    h.y0 = b.min.y() - margin;
    h.nx = static_cast<int>(std::ceil((b.size().x() + 2 * margin) / res)) + 1;
    h.ny = static_cast<int>(std::ceil((b.size().y() + 2 * margin) / res)) + 1;
    // Çok büyük ızgara belleği tüketip programı kapatır: önce sınırla
    if (h.nx <= 0 || h.ny <= 0 || static_cast<double>(h.nx) * h.ny > 60.0e6)
        throw std::runtime_error("Hesap ızgarası çok büyük (" + std::to_string(h.nx) + " x " + std::to_string(h.ny) +
                                 " hücre). Çözünürlüğü (mm) büyütün.");
    h.z.assign(static_cast<size_t>(h.nx) * h.ny, static_cast<float>(floorZ));

    // Her üçgeni ızgaraya yansıt; hücre merkezinin üçgen içinde kaldığı yerlerde en yüksek Z'yi tut.
    const bool useSurface = mesh.hasSurface();
    if (useSurface) {
        h.src = std::make_shared<const Mesh>(mesh);
        h.cellTri.assign(h.z.size(), -1);
    }
    for (size_t ti = 0; ti < mesh.triangles.size(); ++ti) {
        const Triangle &t = mesh.triangles[ti];
        const QVector3D &a = t.v[0], &bb = t.v[1], &c = t.v[2];
        const double minx = std::min({a.x(), bb.x(), c.x()}), maxx = std::max({a.x(), bb.x(), c.x()});
        const double miny = std::min({a.y(), bb.y(), c.y()}), maxy = std::max({a.y(), bb.y(), c.y()});
        const int i0 = std::max(0, static_cast<int>(std::ceil((minx - h.x0) / res - 1e-9)));
        const int i1 = std::min(h.nx - 1, static_cast<int>(std::floor((maxx - h.x0) / res + 1e-9)));
        const int j0 = std::max(0, static_cast<int>(std::ceil((miny - h.y0) / res - 1e-9)));
        const int j1 = std::min(h.ny - 1, static_cast<int>(std::floor((maxy - h.y0) / res + 1e-9)));
        const double det = (bb.y() - c.y()) * (a.x() - c.x()) + (c.x() - bb.x()) * (a.y() - c.y());
        if (std::abs(det) < 1e-12) {
            // Dik (yan) yüz: üçgen kenarları boyunca en yüksek Z'yi işaretle, böylece dik duvarlar kaybolmaz
            for (int k = 0; k < 3; ++k) {
                const QVector3D &p = t.v[k], &q = t.v[(k + 1) % 3];
                const double len = std::hypot(q.x() - p.x(), q.y() - p.y());
                const int steps = std::max(1, static_cast<int>(std::ceil(len / (res * 0.5))));
                for (int s = 0; s <= steps; ++s) {
                    const double u = double(s) / steps;
                    const double x = p.x() + (q.x() - p.x()) * u, y = p.y() + (q.y() - p.y()) * u;
                    const double zz = std::max(p.z(), q.z());
                    const int i = static_cast<int>(std::lround((x - h.x0) / res)), j = static_cast<int>(std::lround((y - h.y0) / res));
                    if (h.inside(i, j)) h.at(i, j) = std::max(h.at(i, j), static_cast<float>(zz));
                }
            }
            continue;
        }
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const double x = h.xAt(i), y = h.yAt(j);
                const double l1 = ((bb.y() - c.y()) * (x - c.x()) + (c.x() - bb.x()) * (y - c.y())) / det;
                const double l2 = ((c.y() - a.y()) * (x - c.x()) + (a.x() - c.x()) * (y - c.y())) / det;
                const double l3 = 1.0 - l1 - l2;
                if (l1 < -1e-9 || l2 < -1e-9 || l3 < -1e-9) continue;
                double zd = l1 * a.z() + l2 * bb.z() + l3 * c.z();
                // STEP/IGES: üçgen düzlemi yerine gerçek yüzeyin bu noktadaki yüksekliği
                if (useSurface && zd > h.at(i, j) - 0.05) {
                    double zs;
                    if (mesh.surfaceZ(t, x, y, zs)) zd = zs;
                }
                const float zz = static_cast<float>(zd);
                if (zz > h.at(i, j)) {
                    h.at(i, j) = zz;
                    if (useSurface) h.cellTri[static_cast<size_t>(j) * h.nx + i] = static_cast<int>(ti);
                }
            }
    }
    return h;
}

namespace {
// Gravür (V uç) takımı: uçta küçük çaplı düz bölge, dışında koni. pointAngle = koninin tepe açısı.
struct VTip {
    bool on = false;
    double tipR = 0, cot = 1;
    double up(double rho) const { return rho <= tipR ? 0.0 : (rho - tipR) * cot; }
};
VTip vTipOf(const Tool &t) {
    VTip v;
    if (t.type != ToolType::Engraver) return v;
    const double half = std::clamp(t.pointAngle, 5.0, 175.0) / 2.0 * 3.14159265358979323846 / 180.0;
    v.on = true;
    v.tipR = std::clamp(t.smallDiameter / 2.0, 0.0, t.diameter / 2.0);
    v.cot = 1.0 / std::tan(half);
    return v;
}
}  // namespace

HeightMap computeClMap(const HeightMap &h, const Tool &tool, double allowance) {
    // Takım profili: merkezden rho uzaklıkta, takım ucunun bu noktadan ne kadar yukarıda olduğu.
    const double R = tool.diameter / 2.0 + allowance;
    double rc = std::min(tool.cornerRadius, tool.diameter / 2.0);
    if (tool.type == ToolType::BallEndMill) rc = tool.diameter / 2.0;
    if (rc > 0) rc += allowance;
    const double flat = R - rc;  // düz alt bölgenin yarıçapı
    const VTip vt = vTipOf(tool);

    struct Off { int di, dj; float dz; };
    std::vector<Off> offs;
    const int rr = static_cast<int>(std::ceil(R / h.res));
    for (int dj = -rr; dj <= rr; ++dj)
        for (int di = -rr; di <= rr; ++di) {
            const double rho = std::hypot(di * h.res, dj * h.res);
            if (rho > R + 1e-9) continue;
            double up = 0;
            if (vt.on) up = vt.up(rho);
            else if (rho > flat && rc > 0) {
                const double u = rho - flat;
                up = rc - std::sqrt(std::max(0.0, rc * rc - u * u));
            }
            // Pay: takım alttan da allowance kadar büyütülür
            offs.push_back({di, dj, static_cast<float>(up - allowance)});
        }

    HeightMap cl = h;
    cl.src.reset();  // CL haritası model değil; tam değme bilgisi taşımaz
    cl.cellTri.clear();
    const int threads = std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t) {
        pool.emplace_back([&, t] {
            for (int j = t; j < h.ny; j += threads)
                for (int i = 0; i < h.nx; ++i) {
                    float best = -1e30f;
                    for (const Off &o : offs) {
                        const int ii = i + o.di, jj = j + o.dj;
                        const float zz = h.inside(ii, jj) ? h.at(ii, jj) : static_cast<float>(h.floorZ);
                        best = std::max(best, zz - o.dz);
                    }
                    cl.at(i, j) = best;
                }
        });
    }
    for (auto &th : pool) th.join();
    return cl;
}

double clAtPoint(const HeightMap &h, const Tool &tool, double allowance, double x, double y) {
    const double R = tool.diameter / 2.0 + allowance;
    double rc = std::min(tool.cornerRadius, tool.diameter / 2.0);
    if (tool.type == ToolType::BallEndMill) rc = tool.diameter / 2.0;
    if (rc > 0) rc += allowance;
    const double flat = R - rc;
    const VTip vt = vTipOf(tool);
    const int i0 = static_cast<int>(std::floor((x - R - h.x0) / h.res)), i1 = static_cast<int>(std::ceil((x + R - h.x0) / h.res));
    const int j0 = static_cast<int>(std::floor((y - R - h.y0) / h.res)), j1 = static_cast<int>(std::ceil((y + R - h.y0) / h.res));
    double best = -1e30;
    int bi = -1, bj = -1;
    for (int j = j0; j <= j1; ++j)
        for (int i = i0; i <= i1; ++i) {
            const double dx = h.xAt(i) - x, dy = h.yAt(j) - y;
            const double rho = std::sqrt(dx * dx + dy * dy);
            if (rho > R + 1e-9) continue;
            double up = 0;
            if (vt.on) up = vt.up(rho);
            else if (rho > flat && rc > 0) {
                const double u = rho - flat;
                up = rc - std::sqrt(std::max(0.0, rc * rc - u * u));
            }
            const double zz = h.inside(i, j) ? h.at(i, j) : h.floorZ;
            const double cand = zz - (up - allowance);
            if (cand > best) {
                best = cand;
                bi = i;
                bj = j;
            }
        }
    // STEP/IGES: ızgara örnekleri yüzeyin gerçek noktalarıdır, ama takımın değdiği nokta iki örnek arasında
    // olabilir. Değen üçgenin gerçek yüzeyinde tam değme noktası çözülür. Her geçerli yüzey noktası CL için
    // alt sınırdır, bu yüzden en büyüğü alınır (oyma olmaz).
    if (!vt.on && rc > 1e-6 && h.src && !h.cellTri.empty() && h.inside(bi, bj)) {
        const size_t c0 = static_cast<size_t>(bj) * h.nx + bi;
        std::vector<int> tris;
        tris.push_back(h.cellTri[c0]);
        // Komşu hücrelerin üçgenleri: değme noktası yandaki üçgende olabilir
        for (int dj = -1; dj <= 1; ++dj)
            for (int di = -1; di <= 1; ++di)
                if (h.inside(bi + di, bj + dj)) {
                    const int t = h.cellTri[static_cast<size_t>(bj + dj) * h.nx + bi + di];
                    if (std::find(tris.begin(), tris.end(), t) == tris.end()) tris.push_back(t);
                }
        // Değen hücrenin ve komşularının üçgenleri (değme noktası komşu üçgende / yüzde olabilir)
        int doneFaces[9];
        int nDone = 0;
        for (int t : tris) {
            if (t < 0 || t >= static_cast<int>(h.src->triangles.size())) continue;
            // Aynı gerçek yüzde Newton aynı değme noktasına iner: her yüz bir kez
            const int fid = h.src->triangles[static_cast<size_t>(t)].face;
            if (std::find(doneFaces, doneFaces + nDone, fid) != doneFaces + nDone) continue;
            if (nDone < 9) doneFaces[nDone++] = fid;
            double tip;
            if (h.src->surfaceContact(h.src->triangles[static_cast<size_t>(t)], x, y, rc, flat, tip)) {
                best = std::max(best, tip + allowance);
            }
        }
    }
    return best;
}
