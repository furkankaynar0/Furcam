#include "StockBody.h"
#include "Simulation.h"

#include <QCryptographicHash>
#include <algorithm>
#include <cmath>

void rasterStock(HeightMap &st, const Bounds &stock, bool cyl, QPointF c, double r, double ri, const Mesh *body, double res) {
    st.res = res;
    st.x0 = stock.min.x();
    st.y0 = stock.min.y();
    st.nx = static_cast<int>(std::ceil(stock.size().x() / res)) + 1;
    st.ny = static_cast<int>(std::ceil(stock.size().y() / res)) + 1;
    st.floorZ = stock.min.z();
    st.z.assign(static_cast<size_t>(st.nx) * st.ny, float(stock.max.z()));
    if (body && !body->empty()) {
        const HeightMap hm = HeightMap::fromMesh(*body, res, 0, st.floorZ);
        auto top = [&](int i, int j) {
            const int hi = int(std::lround((st.xAt(i) - hm.x0) / res)), hj = int(std::lround((st.yAt(j) - hm.y0) / res));
            return hm.inside(hi, hj) ? hm.at(hi, hj) : float(st.floorZ);
        };
        for (int j = 0; j < st.ny; ++j)
            for (int i = 0; i < st.nx; ++i) {
                float z = top(i, j);
                // Son sütun / satır kütüğün dışına taşabilir (boy ızgaraya tam bölünmez): kenardaki değer sürer
                if (z <= float(st.floorZ) && (i == st.nx - 1 || j == st.ny - 1)) z = top(i == st.nx - 1 ? std::max(0, i - 1) : i, j == st.ny - 1 ? std::max(0, j - 1) : j);
                st.at(i, j) = std::clamp(z, float(st.floorZ), float(stock.max.z()));
            }
        return;
    }
    if (!cyl) return;
    // Silindir kütük: dairenin dışındaki hücreler boş (taban yüksekliğinde, çizilmez)
    for (int j = 0; j < st.ny; ++j)
        for (int i = 0; i < st.nx; ++i) {
            const double dx = st.xAt(i) - c.x(), dy = st.yAt(j) - c.y(), d2 = dx * dx + dy * dy;
            if (d2 > r * r || (ri > 1e-9 && d2 < ri * ri)) st.at(i, j) = float(st.floorZ);  // boru: iç boşluk
        }
}

std::vector<float> stockBodyTops(const Mesh &body, double x0, double y0, double res, int nx, int ny) {
    std::vector<float> out(size_t(nx) * size_t(ny), kEmptyStock);
    if (body.empty()) return out;
    const HeightMap hm = HeightMap::fromMesh(body, res, 0, kEmptyStock);
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const int hi = int(std::lround((x0 + i * res - hm.x0) / res)), hj = int(std::lround((y0 + j * res - hm.y0) / res));
            float z = kEmptyStock;
            for (int dj = -1; dj <= 1; ++dj)
                for (int di = -1; di <= 1; ++di)
                    if (hm.inside(hi + di, hj + dj)) z = std::max(z, hm.at(hi + di, hj + dj));
            out[size_t(j) * size_t(nx) + size_t(i)] = z;
        }
    return out;
}

namespace {
// Kesilip ayrılan bölümler: parçanın çoğunu taşıyan (model yoksa en büyük) bölüm dışındakiler silinir
void dropLoose(const HeightMap &top, const std::vector<float> &bot, std::vector<char> &solid, const MachiningContext &ctx) {
    std::vector<int> comp(solid.size(), -1);
    std::vector<double> weight;
    std::vector<size_t> stack;
    HeightMap part;
    const bool model = ctx.mesh && !ctx.mesh->empty();
    if (model) part = HeightMap::fromMesh(*ctx.mesh, top.res, 0, kEmptyStock);
    for (size_t s = 0; s < solid.size(); ++s) {
        if (!solid[s] || comp[s] >= 0) continue;
        const int id = int(weight.size());
        double w = 0;
        comp[s] = id;
        stack.push_back(s);
        while (!stack.empty()) {
            const size_t c = stack.back();
            stack.pop_back();
            const int i = int(c % size_t(top.nx)), j = int(c / size_t(top.nx));
            if (model) {
                const int pi = int(std::lround((top.xAt(i) - part.x0) / part.res)), pj = int(std::lround((top.yAt(j) - part.y0) / part.res));
                if (part.inside(pi, pj) && part.at(pi, pj) > kEmptyStock) w += 1;
            } else {
                w += top.z[c] - bot[c];
            }
            const int di[4] = {1, -1, 0, 0}, dj[4] = {0, 0, 1, -1};
            for (int k = 0; k < 4; ++k) {
                if (!top.inside(i + di[k], j + dj[k])) continue;
                const size_t q = size_t(j + dj[k]) * size_t(top.nx) + size_t(i + di[k]);
                if (!solid[q] || comp[q] >= 0) continue;
                comp[q] = id;
                stack.push_back(q);
            }
        }
        weight.push_back(w);
    }
    if (weight.size() < 2) return;
    const int keep = int(std::max_element(weight.begin(), weight.end()) - weight.begin());
    for (size_t s = 0; s < solid.size(); ++s)
        if (comp[s] != keep) solid[s] = 0;
}
}  // namespace

std::shared_ptr<Mesh> remainingStock(const std::vector<const Operation *> &ops, const MachiningContext &ctx, const std::function<bool(double)> &progress) {
    if (!ctx.stock.valid) return {};
    const double area = double(ctx.stock.size().x()) * double(ctx.stock.size().y());
    const double res = std::clamp(std::sqrt(area / 1.2e5), 0.25, 3.0);
    const SimResult r = simulate(ops, ctx, res, 0.35, progress);
    if (r.cancelled) return {};
    const HeightMap &top = r.stock;
    const size_t N = top.z.size();
    std::vector<float> bot(N, ctx.stock.min.z());
    if (ctx.stockBody && !ctx.stockBody->empty()) {  // alt yüzey: kütüğün aşağıdan görünüşü
        Mesh down = *ctx.stockBody;
        down.surface.reset();
        for (Triangle &t : down.triangles)
            for (QVector3D &v : t.v) v.setZ(-v.z());
        const HeightMap lo = HeightMap::fromMesh(down, res, 0, kEmptyStock);
        for (int j = 0; j < top.ny; ++j)
            for (int i = 0; i < top.nx; ++i)
                if (lo.inside(i, j) && lo.at(i, j) > kEmptyStock) bot[size_t(j) * size_t(top.nx) + size_t(i)] = -lo.at(i, j);
    }
    std::vector<char> solid(N);
    for (size_t k = 0; k < N; ++k) solid[k] = top.z[k] > bot[k] + 0.01f;
    dropLoose(top, bot, solid, ctx);

    auto body = std::make_shared<Mesh>();
    auto id = [&](int i, int j) { return size_t(j) * size_t(top.nx) + size_t(i); };
    // Boş hücreye inen uçlar malzemeyi bir hücreye kadar büyütür. Parçanın kenarı bitmişse uç tam o kenara çekilir:
    // kütük ortasına / köşesine konan sıfır ızgara kadar kaymasın
    // (malzemeli hücrede yalnız 0,1 mm'ye kadar: simülasyon toleransı, bitirme payı sayılmaz)
    auto snap = [](float v, float lo, float hi, float cell) { return v < lo && v > lo - cell ? lo : v > hi && v < hi + cell ? hi : v; };
    auto P = [&](int i, int j, bool upper) {
        const size_t k = id(i, j);
        float x = std::min(float(top.xAt(i)), ctx.stock.max.x()), y = std::min(float(top.yAt(j)), ctx.stock.max.y());
        if (ctx.model.valid) {
            const float reach = solid[k] ? 0.1f : float(res) + 0.1f;
            x = snap(x, ctx.model.min.x(), ctx.model.max.x(), reach);
            y = snap(y, ctx.model.min.y(), ctx.model.max.y(), reach);
        }
        return QVector3D(x, y, upper && solid[k] ? top.z[k] : bot[k]);
    };
    auto tri = [&](const QVector3D &a, const QVector3D &b, const QVector3D &c) { body->triangles.push_back({{a, b, c}, {}}); };
    // Üst ve alt yüzey boş hücrelerde birleşir; ayrıca yan duvar yalnız ızgaranın dış kenarında gerekir
    for (int j = 0; j + 1 < top.ny; ++j)
        for (int i = 0; i + 1 < top.nx; ++i) {
            const bool a = solid[id(i, j)], b = solid[id(i + 1, j)], c = solid[id(i + 1, j + 1)], d = solid[id(i, j + 1)];
            if (a || b || c) {
                tri(P(i, j, true), P(i + 1, j, true), P(i + 1, j + 1, true));
                tri(P(i, j, false), P(i + 1, j + 1, false), P(i + 1, j, false));
            }
            if (a || c || d) {
                tri(P(i, j, true), P(i + 1, j + 1, true), P(i, j + 1, true));
                tri(P(i, j, false), P(i, j + 1, false), P(i + 1, j + 1, false));
            }
        }
    auto wall = [&](int i, int j, int i2, int j2) {
        if (!solid[id(i, j)] && !solid[id(i2, j2)]) return;
        tri(P(i, j, false), P(i2, j2, false), P(i2, j2, true));
        tri(P(i, j, false), P(i2, j2, true), P(i, j, true));
    };
    for (int i = 0; i + 1 < top.nx; ++i) {
        wall(i, 0, i + 1, 0);
        wall(i + 1, top.ny - 1, i, top.ny - 1);
    }
    for (int j = 0; j + 1 < top.ny; ++j) {
        wall(0, j + 1, 0, j);
        wall(top.nx - 1, j, top.nx - 1, j + 1);
    }
    if (body->empty()) return {};
    body->recomputeNormals();
    return body;
}

QByteArray pathsKey(const std::vector<Operation> &ops, size_t count) {
    QCryptographicHash h(QCryptographicHash::Md5);
    for (size_t n = 0; n < std::min(count, ops.size()); ++n) {
        const Operation &op = ops[n];
        const qint32 head[2] = {op.p.toolNumber, qint32(op.path.moves.size())};
        h.addData(QByteArray::fromRawData(reinterpret_cast<const char *>(head), sizeof head));
        for (const Move &m : op.path.moves) {
            const float v[4] = {m.p.x(), m.p.y(), m.p.z(), float(m.a)};
            h.addData(QByteArray::fromRawData(reinterpret_cast<const char *>(v), sizeof v));
        }
    }
    return h.result();
}
