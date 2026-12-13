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
    h.buildIndex();
    return h;
}

void HeightMap::buildIndex() {
    nbx = (nx + kBlock - 1) / kBlock;
    nby = (ny + kBlock - 1) / kBlock;
    blockMax.assign(static_cast<size_t>(nbx) * nby, -1e30f);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            float &b = blockMax[static_cast<size_t>(j / kBlock) * nbx + i / kBlock];
            b = std::max(b, at(i, j));
        }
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

// Eski (kaba kuvvet) yöntem: her hücrede takım tabanındaki tüm hücreler. Yalnız testte hızlı yöntemle karşılaştırmak için.
HeightMap computeClMapReference(const HeightMap &h, const Tool &tool, double allowance) {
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
    cl.blockMax.clear();  // z değişiyor: blok indeksi geçersiz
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

namespace {
// Bir satırda [i-a, i+a] penceresindeki en büyük değer (van Herk / Gil-Werman, hücre başına sabit iş).
// Dışarısı 'pad' (taban) sayılır. out[i] = max(row[i-a .. i+a]).
void slidingMax(const float *row, int n, int a, float pad, float *out, std::vector<float> &buf) {
    if (a <= 0) {
        std::copy(row, row + n, out);
        return;
    }
    const int w = 2 * a + 1, m = n + 2 * a;
    buf.resize(static_cast<size_t>(3) * m);
    float *src = buf.data(), *g = src + m, *hh = g + m;
    for (int k = 0; k < m; ++k) {
        const int i = k - a;
        src[k] = (i >= 0 && i < n) ? row[i] : pad;
    }
    for (int k = 0; k < m; ++k) g[k] = (k % w == 0) ? src[k] : std::max(g[k - 1], src[k]);
    for (int k = m - 1; k >= 0; --k) hh[k] = (k == m - 1 || (k + 1) % w == 0) ? src[k] : std::max(hh[k + 1], src[k]);
    for (int i = 0; i < n; ++i) out[i] = std::max(hh[i], g[i + w - 1]);  // pencere: src[i .. i+2a]
}
}  // namespace

// Hızlı ve kesin CL haritası (sonuç kaba kuvvet yöntemiyle bit bit aynı):
// 1) Takım tabanının düz kısmı (up == 0, satır satır sürekli) satır kayan-en-büyüğü ile: hücre başına ~(2r+1) iş.
// 2) Takımı içine alan kare penceredeki en yüksek nokta D (ayrışabilir): kalan (eğimli) hücrelerin üst sınırı.
// 3) Eğimli hücreler dz'ye göre sıralı denenir; D - dz mevcut en iyiyi geçemiyorsa durulur.
HeightMap computeClMap(const HeightMap &h, const Tool &tool, double allowance) {
    const double R = tool.diameter / 2.0 + allowance;
    double rc = std::min(tool.cornerRadius, tool.diameter / 2.0);
    if (tool.type == ToolType::BallEndMill) rc = tool.diameter / 2.0;
    if (rc > 0) rc += allowance;
    const double flat = R - rc;
    const VTip vt = vTipOf(tool);

    struct Off { int di, dj; float dz; };
    std::vector<Off> slope;  // up > 0 olan hücreler
    const int rr = static_cast<int>(std::ceil(R / h.res));
    std::vector<int> aZero(2 * rr + 1, -1);  // her dj satırında takım tabanının düz kısmının yarı genişliği
    const float dz0 = static_cast<float>(0.0 - allowance);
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
            const float dz = static_cast<float>(up - allowance);
            if (dz == dz0) aZero[dj + rr] = std::max(aZero[dj + rr], std::abs(di));
            else slope.push_back({di, dj, dz});
        }
    // Satırdaki dairesel bölge simetrik ve süreklidir (up, rho ile artar); yine de emin olmak için denetle
    bool rowsOk = true;
    for (const Off &o : slope)
        if (std::abs(o.di) <= aZero[o.dj + rr]) rowsOk = false;
    if (!rowsOk) return computeClMapReference(h, tool, allowance);
    // Eğimli hücreler halkalara ayrılır (Chebyshev uzaklığı rr/4, rr/2, rr): her halkanın üst sınırı o yarı
    // genişlikteki kare penceredir. İç halkalar önce: iyi bir alt değer erken bulunur, dış halkalar çoğu zaman atlanır.
    std::vector<int> lvR;
    for (int q : {rr / 4, rr / 2, rr})
        if (q >= 1 && (lvR.empty() || q > lvR.back())) lvR.push_back(q);
    if (lvR.empty()) lvR.push_back(std::max(1, rr));
    std::vector<std::vector<Off>> groups(lvR.size());
    for (const Off &o : slope) {
        const int c = std::max(std::abs(o.di), std::abs(o.dj));
        size_t g = 0;
        while (g + 1 < lvR.size() && c > lvR[g]) ++g;
        groups[g].push_back(o);
    }
    for (auto &gr : groups)
        std::sort(gr.begin(), gr.end(), [](const Off &a, const Off &b) {
            if (a.dz != b.dz) return a.dz < b.dz;
            return a.di * a.di + a.dj * a.dj < b.di * b.di + b.dj * b.dj;
        });

    HeightMap cl = h;
    cl.src.reset();  // CL haritası model değil; tam değme bilgisi taşımaz
    cl.cellTri.clear();
    cl.blockMax.clear();  // z değişiyor: blok indeksi geçersiz
    const float pad = static_cast<float>(h.floorZ);
    const int threads = std::max(1u, std::thread::hardware_concurrency());
    auto parallelRows = [&](int n, auto &&fn) {
        std::vector<std::thread> pool;
        for (int t = 0; t < threads; ++t)
            pool.emplace_back([&, t] {
                for (int r = t; r < n; r += threads) fn(r);
            });
        for (auto &th : pool) th.join();
    };
    // Üst sınırlar: her halka için kare penceredeki en yüksek nokta (satır sonra sütun, hücre başına sabit iş)
    std::vector<std::vector<float>> dsq(lvR.size());
    {
        std::vector<float> rowMax(h.z.size());
        for (size_t g = 0; g < lvR.size(); ++g) {
            if (groups[g].empty()) continue;
            const int a = lvR[g];
            dsq[g].resize(h.z.size());
            parallelRows(h.ny, [&](int j) {
                thread_local std::vector<float> buf;
                slidingMax(&h.z[static_cast<size_t>(j) * h.nx], h.nx, a, pad, &rowMax[static_cast<size_t>(j) * h.nx], buf);
            });
            parallelRows(h.nx, [&](int i) {
                thread_local std::vector<float> buf, col, out;
                col.resize(h.ny);
                out.resize(h.ny);
                for (int j = 0; j < h.ny; ++j) col[j] = rowMax[static_cast<size_t>(j) * h.nx + i];
                slidingMax(col.data(), h.ny, a, pad, out.data(), buf);
                for (int j = 0; j < h.ny; ++j) dsq[g][static_cast<size_t>(j) * h.nx + i] = out[j];
            });
        }
    }
    parallelRows(h.ny, [&](int j) {
        thread_local std::vector<float> buf, tmp, zmax;
        tmp.resize(h.nx);
        zmax.assign(h.nx, -1e30f);
        const std::vector<float> padRow(h.nx, pad);
        for (int dj = -rr; dj <= rr; ++dj) {
            const int az = aZero[dj + rr];
            if (az < 0) continue;
            const int s = j + dj;
            const float *row = (s >= 0 && s < h.ny) ? &h.z[static_cast<size_t>(s) * h.nx] : padRow.data();
            slidingMax(row, h.nx, az, pad, tmp.data(), buf);
            for (int i = 0; i < h.nx; ++i) zmax[i] = std::max(zmax[i], tmp[i]);
        }
        const size_t row0 = static_cast<size_t>(j) * h.nx;
        for (int i = 0; i < h.nx; ++i) {
            float best = zmax[i] > -1e29f ? zmax[i] - dz0 : -1e30f;
            for (size_t g = 0; g < groups.size(); ++g) {
                if (groups[g].empty()) continue;
                const float D = dsq[g][row0 + i];
                for (const Off &o : groups[g]) {
                    if (D - o.dz <= best) break;
                    const int ii = i + o.di, jj = j + o.dj;
                    const float zz = h.inside(ii, jj) ? h.at(ii, jj) : pad;
                    best = std::max(best, zz - o.dz);
                }
            }
            cl.at(i, j) = best;
        }
    });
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
    auto upAt = [&](double rho) {
        if (vt.on) return vt.up(rho);
        if (rho > flat && rc > 0) {
            const double u = rho - flat;
            return rc - std::sqrt(std::max(0.0, rc * rc - u * u));
        }
        return 0.0;
    };
    auto visit = [&](int i, int j) {
        const double dx = h.xAt(i) - x, dy = h.yAt(j) - y;
        const double rho = std::sqrt(dx * dx + dy * dy);
        if (rho > R + 1e-9) return;
        const double zz = h.inside(i, j) ? h.at(i, j) : h.floorZ;
        const double cand = zz - (upAt(rho) - allowance);
        if (cand > best) {
            best = cand;
            bi = i;
            bj = j;
        }
    };
    const bool indexed = h.nbx > 0 && h.blockMax.size() == static_cast<size_t>(h.nbx) * h.nby && i0 >= 0 && j0 >= 0 &&
                         i1 < h.nx && j1 < h.ny;
    if (!indexed) {
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) visit(i, j);
    } else {
        // Hızlı yol: önce takım merkezine en yakın hücre, sonra 8x8 bloklar. Bir bloğun en yükseği (takımın o bloğa
        // en yakın noktasındaki yükselmeyle) mevcut en iyiyi geçemiyorsa blok atlanır; hücrede de aynı sınama.
        // up >= 0 olduğundan atlanan hücrelerin adayı mevcut en iyiden büyük olamaz: sonuç kaba taramayla aynı.
        const int ic = std::clamp(static_cast<int>(std::lround((x - h.x0) / h.res)), i0, i1);
        const int jc = std::clamp(static_cast<int>(std::lround((y - h.y0) / h.res)), j0, j1);
        visit(ic, jc);
        const int K = HeightMap::kBlock;
        for (int bj2 = j0 / K; bj2 <= j1 / K; ++bj2)
            for (int bi2 = i0 / K; bi2 <= i1 / K; ++bi2) {
                const int ci0 = std::max(i0, bi2 * K), ci1 = std::min(i1, bi2 * K + K - 1);
                const int cj0 = std::max(j0, bj2 * K), cj1 = std::min(j1, bj2 * K + K - 1);
                // Noktadan blok dikdörtgenine en kısa uzaklık
                const double ex = std::max({h.xAt(ci0) - x, 0.0, x - h.xAt(ci1)});
                const double ey = std::max({h.yAt(cj0) - y, 0.0, y - h.yAt(cj1)});
                const double rmin = std::sqrt(ex * ex + ey * ey);
                if (rmin > R + 1e-9) continue;
                const double bmax = h.blockMax[static_cast<size_t>(bj2) * h.nbx + bi2];
                if (bmax - (upAt(rmin) - allowance) <= best) continue;
                for (int j = cj0; j <= cj1; ++j)
                    for (int i = ci0; i <= ci1; ++i)
                        if (h.at(i, j) + allowance > best) visit(i, j);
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
