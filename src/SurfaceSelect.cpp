#include "SurfaceSelect.h"

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_map>

namespace facesel {
namespace {

double triArea(const Triangle &t) { return 0.5 * double(QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).length()); }

struct Join {
    std::vector<int> up;
    explicit Join(size_t n) : up(n) { std::iota(up.begin(), up.end(), 0); }
    int find(int a) {
        while (up[size_t(a)] != a) a = up[size_t(a)] = up[size_t(up[size_t(a)])];
        return a;
    }
    void join(int a, int b) {
        a = find(a);
        b = find(b);
        if (a != b) up[size_t(std::max(a, b))] = std::min(a, b);
    }
};

// Ortak kenarı olan üçgen çiftleri ve kenar boyu
struct Edge {
    int a, b;
    float len;
};
std::vector<Edge> sharedEdges(const Mesh &mesh) {
    struct Key {
        qint64 x, y, z;
        bool operator==(const Key &o) const { return x == o.x && y == o.y && z == o.z; }
    };
    struct Hash {
        size_t operator()(const Key &k) const { return size_t(k.x * 73856093LL ^ k.y * 19349663LL ^ k.z * 83492791LL); }
    };
    const size_t n = mesh.triangles.size();
    std::unordered_map<Key, int, Hash> pos;
    pos.reserve(n);
    struct Half {
        quint64 key;
        int tri;
        float len;
    };
    std::vector<Half> half;
    half.reserve(n * 3);
    for (size_t t = 0; t < n; ++t) {
        quint64 id[3];
        const Triangle &tr = mesh.triangles[t];
        for (int i = 0; i < 3; ++i) {
            const QVector3D &v = tr.v[i];
            id[i] = quint64(pos.try_emplace(Key{std::llround(v.x() * 1000.0), std::llround(v.y() * 1000.0), std::llround(v.z() * 1000.0)}, int(pos.size())).first->second);
        }
        for (int i = 0; i < 3; ++i) {
            const quint64 a = id[i], b = id[(i + 1) % 3];
            if (a != b) half.push_back({std::min(a, b) << 32 | std::max(a, b), int(t), (tr.v[(i + 1) % 3] - tr.v[i]).length()});
        }
    }
    std::vector<Edge> out;
    std::vector<Half> open;  // eşi olmayan kenarlar
    auto pairUp = [&](std::vector<Half> &list, bool keepOpen) {
        std::sort(list.begin(), list.end(), [](const Half &x, const Half &y) { return x.key < y.key || (x.key == y.key && x.tri < y.tri); });
        for (size_t i = 0; i < list.size();) {
            size_t j = i + 1;
            while (j < list.size() && list[j].key == list[i].key) ++j;
            if (j - i == 2) out.push_back({list[i].tri, list[i + 1].tri, list[i].len});
            else if (j - i == 1 && keepOpen) open.push_back(list[i]);
            i = j;
        }
    };
    pairUp(half, true);
    if (open.empty()) return out;
    // Komşusu kenarı bölmüş üçgenler (STL'de sık): açık kenar, üstüne düşen köşelerden bölünür ve yeniden eşlenir
    std::vector<QVector3D> at(pos.size());
    for (const auto &[k, i] : pos) at[size_t(i)] = QVector3D(float(double(k.x) / 1000.0), float(double(k.y) / 1000.0), float(double(k.z) / 1000.0));
    std::vector<int> ends;
    double total = 0;
    for (const Half &h : open) {
        ends.push_back(int(h.key >> 32));
        ends.push_back(int(h.key & 0xffffffffu));
        total += h.len;
    }
    std::sort(ends.begin(), ends.end());
    ends.erase(std::unique(ends.begin(), ends.end()), ends.end());
    const double cell = std::max(0.5, 2.0 * total / double(open.size()));
    auto cellOf = [&](const QVector3D &v) { return Key{qint64(std::floor(v.x() / cell)), qint64(std::floor(v.y() / cell)), qint64(std::floor(v.z() / cell))}; };
    std::unordered_map<Key, std::vector<int>, Hash> grid;
    for (int v : ends) grid[cellOf(at[size_t(v)])].push_back(v);
    std::vector<Half> pieces;
    for (const Half &h : open) {
        const int a = int(h.key >> 32), b = int(h.key & 0xffffffffu);
        const QVector3D pa = at[size_t(a)], d = at[size_t(b)] - pa;
        const float len = d.length();
        if (len < 1e-4f) continue;
        std::vector<std::pair<float, int>> on{{0.f, a}, {len, b}};
        std::vector<Key> seen;
        const int steps = std::max(1, int(std::ceil(len / cell)));
        for (int s = 0; s <= steps; ++s) {
            const Key c = cellOf(pa + d * (float(s) / float(steps)));
            for (qint64 dx = -1; dx <= 1; ++dx)
                for (qint64 dy = -1; dy <= 1; ++dy)
                    for (qint64 dz = -1; dz <= 1; ++dz) {
                        const Key q{c.x + dx, c.y + dy, c.z + dz};
                        if (std::find(seen.begin(), seen.end(), q) != seen.end()) continue;
                        seen.push_back(q);
                        const auto it = grid.find(q);
                        if (it == grid.end()) continue;
                        for (int v : it->second) {
                            if (v == a || v == b) continue;
                            const QVector3D w = at[size_t(v)] - pa;
                            const float t = QVector3D::dotProduct(w, d) / len;
                            if (t > 1e-3f && t < len - 1e-3f && (w - d * (t / len)).length() < 3e-3f) on.push_back({t, v});
                        }
                    }
        }
        std::sort(on.begin(), on.end());
        for (size_t k = 1; k < on.size(); ++k) {
            const quint64 u = quint64(on[k - 1].second), v = quint64(on[k].second);
            if (u != v) pieces.push_back({std::min(u, v) << 32 | std::max(u, v), h.tri, on[k].first - on[k - 1].first});
        }
    }
    pairUp(pieces, false);
    return out;
}

std::vector<int> compact(const std::vector<int> &raw) {
    std::unordered_map<int, int> no;
    std::vector<int> out(raw.size());
    for (size_t k = 0; k < raw.size(); ++k) out[k] = no.try_emplace(raw[k], int(no.size())).first->second;
    return out;
}

std::vector<char> flags(const std::vector<int> &faces, const std::vector<int> &ids) {
    const int top = ids.empty() ? 0 : *std::max_element(ids.begin(), ids.end()) + 1;
    std::vector<char> on(size_t(top), 0);
    for (int f : faces)
        if (f >= 0 && f < top) on[size_t(f)] = 1;
    return on;
}

// Yalnız verilen yüzeylerin yükseklik haritası. Dik yüzeylerin üstten izdüşümü olmadığından yüzeyler ayrıca noktalanır.
HeightMap faceMap(const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces, double res, double margin) {
    const std::vector<char> on = flags(faces, ids);
    Mesh part;
    for (size_t k = 0; k < mesh.triangles.size(); ++k)
        if (on[size_t(ids[k])]) part.triangles.push_back(mesh.triangles[k]);
    if (part.empty()) return {};
    const double floorZ = double(mesh.bounds().min.z()) - 1.0e4;
    HeightMap h = HeightMap::fromMesh(part, res, margin, floorZ);
    h.src.reset();
    h.cellTri.clear();
    for (const Triangle &t : part.triangles) {
        const QVector3D a = t.v[1] - t.v[0], b = t.v[2] - t.v[0];
        const QVector3D nn = QVector3D::crossProduct(a, b).normalized();
        if (std::abs(nn.z()) > 0.5f) continue;  // yatığa yakın: raster yeterli
        // Üst kenar en yüksek noktayı verir: üçgen yatayda sık, dikeyde kabaca taranır
        const auto horiz = [](const QVector3D &v) { return std::hypot(double(v.x()), double(v.y())); };
        const int n = std::clamp(int(std::ceil(std::max({horiz(a), horiz(b), horiz(b - a)}) / (0.5 * res))), 1, 4000);
        for (int e = 0; e < 3; ++e) {
            const QVector3D p = t.v[e], q = t.v[(e + 1) % 3];
            for (int s = 0; s <= n; ++s) {
                const QVector3D c = p + (q - p) * (float(s) / float(n));
                const int i = int(std::lround((c.x() - h.x0) / h.res)), j = int(std::lround((c.y() - h.y0) / h.res));
                if (h.inside(i, j)) h.at(i, j) = std::max(h.at(i, j), c.z());
            }
        }
    }
    h.buildIndex();
    return h;
}

}  // namespace

std::vector<int> faceIds(const Mesh &mesh) {
    const size_t n = mesh.triangles.size();
    std::vector<int> ids(n, 0);
    if (n == 0) return ids;
    if (std::all_of(mesh.triangles.begin(), mesh.triangles.end(), [](const Triangle &t) { return t.face >= 0; })) {
        for (size_t k = 0; k < n; ++k) ids[k] = mesh.triangles[k].face;
        return ids;  // dosyadaki yüz numarası: model yeniden okununca da aynı
    }
    // STL: önce aynı düzlemdeki üçgenler, sonra yumuşak dönen dar şeritler (silindir, radyus, serbest yüzey) birleşir
    const std::vector<Edge> edges = sharedEdges(mesh);
    auto cosDeg = [](double d) { return float(std::cos(qDegreesToRadians(d))); };
    const float flat = cosDeg(0.4), smooth = cosDeg(25.0);
    std::vector<QVector3D> un(n);
    for (size_t k = 0; k < n; ++k) un[k] = QVector3D::crossProduct(mesh.triangles[k].v[1] - mesh.triangles[k].v[0], mesh.triangles[k].v[2] - mesh.triangles[k].v[0]).normalized();
    Join plane(n);
    for (const Edge &e : edges)
        if (QVector3D::dotProduct(un[size_t(e.a)], un[size_t(e.b)]) > flat) plane.join(e.a, e.b);
    std::vector<int> g(n);
    for (size_t k = 0; k < n; ++k) g[k] = plane.find(int(k));
    std::vector<double> area(n, 0), rim(n, 0);
    for (size_t k = 0; k < n; ++k) area[size_t(g[k])] += triArea(mesh.triangles[k]);
    struct Near {
        double width = 0, len = 0;
    };
    for (const Edge &e : edges)
        if (g[size_t(e.a)] != g[size_t(e.b)]) {
            rim[size_t(g[size_t(e.a)])] += e.len;
            rim[size_t(g[size_t(e.b)])] += e.len;
        }
    auto width = [&](int q) { return rim[size_t(q)] > 1e-9 ? 2.0 * area[size_t(q)] / rim[size_t(q)] : 1e9; };
    std::vector<Near> near(n);
    for (const Edge &e : edges) {
        const int a = g[size_t(e.a)], b = g[size_t(e.b)];
        if (a == b || QVector3D::dotProduct(un[size_t(e.a)], un[size_t(e.b)]) < smooth) continue;
        near[size_t(a)].width += width(b) * e.len;
        near[size_t(a)].len += e.len;
        near[size_t(b)].width += width(a) * e.len;
        near[size_t(b)].len += e.len;
    }
    // Komşu şeritlerinden çok geniş olan parça gerçek düzlemdir, eğri yüzeye katılmaz
    auto plain = [&](int q) { return near[size_t(q)].len < 1e-9 || width(q) > 3.0 * near[size_t(q)].width / near[size_t(q)].len; };
    Join all(n);
    for (size_t k = 0; k < n; ++k) all.join(int(k), g[k]);
    for (const Edge &e : edges) {
        const int a = g[size_t(e.a)], b = g[size_t(e.b)];
        if (a != b && QVector3D::dotProduct(un[size_t(e.a)], un[size_t(e.b)]) > smooth && !plain(a) && !plain(b)) all.join(a, b);
    }
    for (size_t k = 0; k < n; ++k) ids[k] = all.find(int(k));
    return compact(ids);
}

std::vector<Face> describe(const Mesh &mesh, const std::vector<int> &ids) {
    std::vector<Face> out;
    if (ids.size() != mesh.triangles.size() || ids.empty()) return out;
    out.resize(size_t(*std::max_element(ids.begin(), ids.end())) + 1);
    for (size_t k = 0; k < ids.size(); ++k) {
        Face &f = out[size_t(ids[k])];
        const Triangle &t = mesh.triangles[k];
        const double a = triArea(t);
        f.area += a;
        f.center += (t.v[0] + t.v[1] + t.v[2]) * float(a / 3.0);
        f.normal += QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]) * 0.5f;
        for (const QVector3D &v : t.v) f.box.expand(v);
    }
    for (Face &f : out)
        if (f.area > 1e-12) {
            f.center /= float(f.area);
            f.normal /= float(f.area);  // kapalı silindirde sıfıra yakın: o da bir işarettir
        }
    return out;
}

std::vector<int> remap(const std::vector<int> &selection, const std::vector<Face> &before, const std::vector<Face> &after, int *lost) {
    if (lost) *lost = 0;
    if (selection.empty()) return {};
    std::vector<int> out;
    int gone = 0;
    std::vector<char> taken(after.size(), 0);
    for (int s : selection) {
        int best = -1;
        double bestScore = 1.0;
        if (s >= 0 && s < int(before.size())) {
            const Face &a = before[size_t(s)];
            const double size = std::max(1.0, double(a.box.size().length()));
            for (size_t k = 0; k < after.size(); ++k) {
                const Face &b = after[k];
                if (taken[k] || b.area <= 0 || (a.normal - b.normal).length() > 0.2f) continue;
                const double move = double((a.center - b.center).length()) / size;
                const double grow = std::abs(std::log(std::max(1e-6, b.area) / std::max(1e-6, a.area)));
                const double corner = double((a.box.min - b.box.min).length() + (a.box.max - b.box.max).length()) / size;
                const double score = 2.0 * move + 0.7 * grow + corner;
                if (score < bestScore) bestScore = score, best = int(k);
            }
        }
        if (best < 0) {
            ++gone;
            continue;
        }
        taken[size_t(best)] = 1;
        out.push_back(best);
    }
    if (lost) *lost = gone;
    if (out.empty()) return {-1};
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<int> tangents(const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces) {
    std::vector<char> on = flags(faces, ids);
    std::vector<std::pair<int, int>> links;
    const float lim = float(std::cos(qDegreesToRadians(12.0)));
    auto unit = [&](int k) {
        const Triangle &t = mesh.triangles[size_t(k)];
        return QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).normalized();
    };
    for (const Edge &e : sharedEdges(mesh)) {
        const int a = ids[size_t(e.a)], b = ids[size_t(e.b)];
        if (a != b && QVector3D::dotProduct(unit(e.a), unit(e.b)) > lim) links.push_back({a, b});
    }
    for (bool more = true; more;) {
        more = false;
        for (const auto &[a, b] : links)
            if (on[size_t(a)] != on[size_t(b)]) on[size_t(a)] = on[size_t(b)] = 1, more = true;
    }
    std::vector<int> out;
    for (size_t k = 0; k < on.size(); ++k)
        if (on[k]) out.push_back(int(k));
    return out;
}

bool supports(OpType t) {
    switch (t) {
    case OpType::ParallelFinish:
    case OpType::ZConstFinish:
    case OpType::Scallop:
    case OpType::FloorFinish:
    case OpType::CornerClean:
    case OpType::SpringPass:
    case OpType::SurfaceForm: return true;
    default: return false;
    }
}

Bounds bounds(const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces) {
    Bounds b;
    const std::vector<char> on = flags(faces, ids);
    for (size_t k = 0; k < ids.size(); ++k)
        if (on[size_t(ids[k])])
            for (const QVector3D &v : mesh.triangles[k].v) b.expand(v);
    return b;
}

ClipResult clip(Toolpath &path, const Mesh &mesh, const std::vector<int> &ids, const std::vector<int> &faces, const std::vector<int> &guard, double guardClear,
                const Tool &tool, double allowance, double res, double safeZ, const std::function<bool(double)> &progress) {
    ClipResult r;
    if ((faces.empty() && guard.empty()) || path.moves.size() < 2 || ids.size() != mesh.triangles.size()) return r;
    const double R = tool.diameter / 2.0;
    const double g = std::clamp(res, 0.05, 0.3);
    // Değme payı: ızgara hücresi + yolun kiriş sapması
    const double touch = allowance + 0.75 * g + 0.02;
    const double keepOff = std::max(0.0, guardClear) + 0.5 * g;
    const HeightMap sel = faces.empty() ? HeightMap() : faceMap(mesh, ids, faces, g, R + std::abs(touch) + 2 * g);
    const HeightMap prot = guard.empty() ? HeightMap() : faceMap(mesh, ids, guard, g, R + keepOff + 2 * g);
    if (!faces.empty() && sel.nx == 0) {  // seçili yüzey modelde yok
        path.moves.clear();
        r.changed = true;
        return r;
    }
    auto reaches = [&](const HeightMap &h, const QVector3D &p, double grow) {
        if (h.nx == 0 || p.x() < h.x0 || p.y() < h.y0 || p.x() > h.xAt(h.nx - 1) || p.y() > h.yAt(h.ny - 1)) return false;
        return clAtPoint(h, tool, grow, p.x(), p.y()) >= p.z();
    };
    enum State : char { Off, On, Forbidden };
    auto stateAt = [&](const QVector3D &p) {
        if (reaches(prot, p, keepOff)) return Forbidden;
        return faces.empty() || reaches(sel, p, touch) ? On : Off;
    };
    HeightMap whole;  // bağlantılar için tüm model; gerekirse kurulur
    Toolpath out;
    QVector3D cur;
    bool has = false;
    auto put = [&](const Move &proto, Move::Type t, const QVector3D &p) {
        if (has && (p - cur).lengthSquared() < 1e-10f) return;
        Move m = proto;
        m.type = t;
        m.p = p;
        out.moves.push_back(m);
        cur = p;
        has = true;
    };
    const Move plainMove{Move::Rapid, QVector3D()};
    auto enter = [&](const Move &proto, const QVector3D &a) {
        if (has && (cur - a).lengthSquared() < 1e-8f) return;
        // Yakın geçiş: model yüzeyini izleyerek kesme ilerlemesiyle (zikzak dönüşü, küçük boşluk)
        const double d = std::hypot(double(a.x() - cur.x()), double(a.y() - cur.y()));
        if (has && d <= R + 1.0 && std::abs(a.z() - cur.z()) <= R) {
            if (whole.nx == 0) whole = HeightMap::fromMesh(mesh, g, R + std::abs(allowance) + 2, mesh.bounds().min.z());
            const int n = std::max(1, int(std::ceil(d / (2 * g))));
            std::vector<QVector3D> via;
            bool ok = true;
            for (int s = 1; s <= n && ok; ++s) {
                QVector3D q = cur + (a - cur) * (float(s) / float(n));
                if (s < n) q.setZ(std::max(q.z(), float(clAtPoint(whole, tool, allowance, q.x(), q.y()) + 0.02)));
                ok = stateAt(q) != Forbidden && double(q.z()) <= std::max(cur.z(), a.z()) + R;
                via.push_back(q);
            }
            if (ok) {
                for (const QVector3D &q : via) put(proto, Move::Feed, q);
                return;
            }
        }
        if (has) put(plainMove, Move::Rapid, QVector3D(cur.x(), cur.y(), float(safeZ)));
        put(plainMove, Move::Rapid, QVector3D(a.x(), a.y(), float(safeZ)));
        put(plainMove, Move::Rapid, QVector3D(a.x(), a.y(), float(std::min(safeZ, double(a.z()) + 2.0))));
        put(plainMove, Move::Plunge, a);
    };
    const auto &mv = path.moves;
    const double ds = std::max(0.2, 1.5 * g);
    std::vector<State> st;
    std::vector<QVector3D> pt;
    const float shortGap = float(std::max(1.0, 3 * ds));
    std::vector<size_t> at(mv.size(), 0);  // eski hareket sırası -> yeni sıra (araya yazılan NC satırları için)
    for (size_t k = 1; k < mv.size(); ++k) {
        at[k] = out.moves.size();
        if (progress && k % 4096 == 0 && !progress(double(k) / double(mv.size()))) {
            r.cancelled = true;
            return r;
        }
        if (mv[k].type == Move::Rapid) continue;
        const QVector3D a = mv[k - 1].p, c = mv[k].p;
        if (mv[k].type == Move::Plunge && std::abs(a.x() - c.x()) < 1e-4f && std::abs(a.y() - c.y()) < 1e-4f) continue;
        const float len = (c - a).length();
        const int n = std::max(1, int(std::ceil(len / ds)));
        st.assign(size_t(n) + 1, Off);
        pt.resize(size_t(n) + 1);
        for (int s = 0; s <= n; ++s) {
            pt[size_t(s)] = a + (c - a) * (float(s) / float(n));
            st[size_t(s)] = stateAt(pt[size_t(s)]);
        }
        // Parça içindeki çok kısa boşluk (ızgara gürültüsü) yolu bölmez
        for (int s = 0; s <= n;) {
            if (st[size_t(s)] != On) {
                ++s;
                continue;
            }
            int last = s;
            for (int q = s + 1; q <= n && st[size_t(q)] != Forbidden && (pt[size_t(q)] - pt[size_t(last)]).length() <= shortGap; ++q)
                if (st[size_t(q)] == On) last = q;
            if (last > s) {
                enter(mv[k], pt[size_t(s)]);
                put(mv[k], mv[k].type, pt[size_t(last)]);
            }
            if (s > 0 || last < n) r.changed = true;
            s = last + 1;
        }
        if (std::none_of(st.begin(), st.end(), [](State q) { return q == On; })) r.changed = true;
    }
    if (!r.changed) return r;
    if (has) put(plainMove, Move::Rapid, QVector3D(cur.x(), cur.y(), float(safeZ)));
    path.moves = std::move(out.moves);
    for (auto &c : path.codes) c.first = std::min(c.first < at.size() ? at[c.first] : path.moves.size(), path.moves.size());
    path.levelStarts.clear();
    return r;
}

}  // namespace facesel
