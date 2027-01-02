#include "PathEdit.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

namespace pathedit {
namespace {
struct Cut {
    std::vector<Move> lead;  // pasodan önceki hızlı hareketler; sonuncusu başlangıç noktası
    std::vector<Move> cut;
    bool relink = false;     // öncesindeki bağlantı yeniden kurulacak
    double height = NAN;     // verilmişse bağlantı bu Z'den
};

Move at(const Move &m, const QVector3D &p, Move::Type t) {
    Move r = m;
    r.p = p;
    r.type = t;
    r.feedPct = r.rpmPct = 100;
    return r;
}
Move mix(const Move &a, const Move &b, double t) {
    Move m = b;
    m.p = a.p + (b.p - a.p) * float(t);
    m.a = a.a + (b.a - a.a) * double(t);
    return m;
}

struct Broken {
    std::vector<Cut> cuts;
    std::vector<Move> tail;
    double high = -1e9;
    bool tailMoved = false;  // son pasonun bitişi değişti
};

Broken split(const Toolpath &tp) {
    Broken b;
    Cut c;
    for (const Move &m : tp.moves) {
        if (m.type == Move::Rapid) {
            b.high = std::max(b.high, double(m.p.z()));
            if (!c.cut.empty()) b.cuts.push_back(std::move(c)), c = Cut();
            c.lead.push_back(m);
        } else {
            c.cut.push_back(m);
        }
    }
    if (!c.cut.empty()) b.cuts.push_back(std::move(c));
    else b.tail = std::move(c.lead);
    return b;
}

// Önceki pasonun sonundan yukarı, H'de karşıya, pasonun kendi inişiyle aşağı
void link(std::vector<Move> &out, const Cut &c, double H) {
    size_t top = 0;
    for (size_t i = 1; i < c.lead.size(); ++i)
        if (c.lead[i].p.z() >= c.lead[top].p.z() - 1e-4f) top = i;
    const Move &land = c.lead[top];
    H = std::max(H, double(c.lead.back().p.z()));
    if (!out.empty()) {
        H = std::max(H, double(out.back().p.z()));
        const Move e = out.back();
        out.push_back(at(e, QVector3D(e.p.x(), e.p.y(), float(H)), Move::Rapid));
    }
    out.push_back(at(land, QVector3D(land.p.x(), land.p.y(), float(H)), Move::Rapid));
    for (size_t i = top; i < c.lead.size(); ++i)
        if ((c.lead[i].p - out.back().p).length() > 1e-4f && c.lead[i].p.z() <= H + 1e-4) out.push_back(c.lead[i]);
}

void join(Toolpath &tp, const Broken &b) {
    std::vector<Move> out;
    bool dropped = false;
    for (const Cut &c : b.cuts) {
        if (c.cut.empty()) { dropped = true; continue; }
        if (c.relink || dropped || !std::isnan(c.height)) link(out, c, std::isnan(c.height) ? b.high : c.height);
        else out.insert(out.end(), c.lead.begin(), c.lead.end());
        out.insert(out.end(), c.cut.begin(), c.cut.end());
        dropped = false;
    }
    if (!out.empty()) {
        if (dropped || b.tail.empty() || b.tailMoved) {
            const Move e = out.back();
            out.push_back(at(e, QVector3D(e.p.x(), e.p.y(), float(std::max(b.high, double(e.p.z())))), Move::Rapid));
        } else {
            out.insert(out.end(), b.tail.begin(), b.tail.end());
        }
    }
    tp.moves = std::move(out);
    tp.levelStarts.clear();
}

struct Seg { QVector3D a, b; };
double distXY(const Seg &s, const QVector3D &p) {
    const double dx = s.b.x() - s.a.x(), dy = s.b.y() - s.a.y(), l2 = dx * dx + dy * dy;
    const double t = l2 > 1e-12 ? std::clamp(((p.x() - s.a.x()) * dx + (p.y() - s.a.y()) * dy) / l2, 0.0, 1.0) : 0.0;
    return std::hypot(s.a.x() + t * dx - p.x(), s.a.y() + t * dy - p.y());
}

// Silinen pasonun malzemesi yerinde duruyor: o bölgeye sonradan hızlı inen pasolar kütük üstünden ilerlemeyle iner
void guard(Broken &b, const std::vector<std::vector<Seg>> &removed, double enterZ, double reach) {
    std::vector<Seg> gone;
    for (size_t k = 0; k < b.cuts.size(); ++k) {
        Cut &c = b.cuts[k];
        bool hit = false;
        for (size_t i = 0; i < c.lead.size() && !hit && !c.cut.empty(); ++i) {
            const QVector3D p = c.lead[i].p;
            if (p.z() >= enterZ - 1e-3) continue;
            const Seg way{i ? c.lead[i - 1].p : p, p};
            const int n = std::max(1, int(std::ceil(std::hypot(way.b.x() - way.a.x(), way.b.y() - way.a.y()) / std::max(0.5, reach / 4))));
            for (int s = 0; s <= n && !hit; ++s) {
                const QVector3D q = way.a + (way.b - way.a) * (float(s) / n);
                hit = std::any_of(gone.begin(), gone.end(), [&](const Seg &g) { return distXY(g, q) < reach; });
            }
        }
        if (hit) {
            const Move start = c.lead.back();
            const QVector3D s = start.p;
            c.lead = {at(start, QVector3D(s.x(), s.y(), float(std::max(b.high, enterZ))), Move::Rapid), at(start, QVector3D(s.x(), s.y(), float(std::max(enterZ, double(s.z())))), Move::Rapid)};
            c.cut.insert(c.cut.begin(), at(start, s, Move::Plunge));
            c.relink = true;
        }
        if (k < removed.size()) gone.insert(gone.end(), removed[k].begin(), removed[k].end());
    }
}

// Pasonun ortasından giriş: kütük üstüne hızlı, oradan dalma ilerlemesiyle
Cut enterAt(const Move &m, double enterZ, double high) {
    Cut c;
    const double z = std::max(double(m.p.z()), std::min(enterZ, std::max(high, double(m.p.z()))));
    c.lead.push_back(at(m, QVector3D(m.p.x(), m.p.y(), float(std::max(z, high))), Move::Rapid));
    c.lead.push_back(at(m, QVector3D(m.p.x(), m.p.y(), float(z)), Move::Rapid));
    c.cut.push_back(at(m, m.p, Move::Plunge));
    c.relink = true;
    return c;
}
}  // namespace

std::vector<Pass> passes(const Toolpath &tp) {
    std::vector<Pass> out;
    const auto &mv = tp.moves;
    for (size_t i = 0; i < mv.size();) {
        if (mv[i].type == Move::Rapid) { ++i; continue; }
        Pass p;
        p.from = i;
        p.zMin = 1e9, p.zMax = -1e9;
        for (; i < mv.size() && mv[i].type != Move::Rapid; ++i) {
            if (i) p.length += tp.segLength(i);
            p.zMin = std::min(p.zMin, double(mv[i].p.z()));
            p.zMax = std::max(p.zMax, double(mv[i].p.z()));
        }
        p.to = i - 1;
        out.push_back(p);
    }
    return out;
}

QString blocked(const Operation &op) {
    if (op.dirty || op.path.empty()) return QStringLiteral("İşlem henüz hesaplanmadı.");
    if (!op.path.cycles.empty() || op.path.moves.empty()) return QStringLiteral("Delik çevrimlerinde paso yok. İstenmeyen deliği işlemin unsur seçiminden çıkarın.");
    if (!op.path.codes.empty()) return QStringLiteral("Bu işlemin içinde devir ve soğutma komutları var, yolu elle değiştirilemez.");
    if (op.path.moves.front().type != Move::Rapid) return QStringLiteral("Bu yol hızlı hareketle başlamıyor, elle değiştirilemez.");
    return {};
}

bool apply(Toolpath &tp, const Edit &e) {
    Broken b = split(tp);
    const int n = int(b.cuts.size());
    if (!n || b.cuts.front().lead.empty()) return false;
    std::vector<char> on(size_t(n), e.passes.empty());
    for (int k : e.passes)
        if (k >= 0 && k < n) on[size_t(k)] = 1;
    bool changed = false;
    std::vector<std::vector<Seg>> removed(static_cast<size_t>(n));  // pasoların silinen parçaları
    switch (e.kind) {
    case Edit::Delete:
        for (int k = 0; k < n; ++k)
            if (on[size_t(k)]) {
                Cut &c = b.cuts[size_t(k)];
                QVector3D prev = c.lead.back().p;
                for (const Move &m : c.cut) removed[size_t(k)].push_back({prev, m.p}), prev = m.p;
                c.cut.clear();
                changed = true;
            }
        guard(b, removed, e.enterZ, e.reach);
        break;
    case Edit::Feed:
        if (!(e.v[0] > 0)) return false;
        for (int k = 0; k < n; ++k)
            if (on[size_t(k)])
                for (Move &m : b.cuts[size_t(k)].cut)
                    if (m.type == Move::Feed) m.feedPct = float(std::clamp(m.feedPct * e.v[0] / 100.0, 1.0, 1000.0)), changed = true;
        break;
    case Edit::Retract:
        for (int k = 0; k < n; ++k)
            if (on[size_t(k)]) b.cuts[size_t(k)].height = e.v[0], changed = true;
        break;
    case Edit::Split: {
        const std::vector<Pass> ps = passes(tp);
        for (int k = 0; k < n; ++k) {
            const Pass &p = ps[size_t(k)];
            if (e.move < int(p.from) || e.move > int(p.to)) continue;
            Cut &c = b.cuts[size_t(k)];
            const size_t j = size_t(e.move) - p.from;
            const Move prev = j ? c.cut[j - 1] : c.lead.back();
            const Move m = mix(prev, c.cut[j], std::clamp(e.v[0], 0.0, 1.0));
            if ((j == 0 && (m.p - prev.p).length() < 0.01f) || (j + 1 == c.cut.size() && (m.p - c.cut[j].p).length() < 0.01f)) return false;
            Cut second = enterAt(m, e.enterZ, b.high);
            second.cut.insert(second.cut.end(), c.cut.begin() + long(j), c.cut.end());
            c.cut.resize(j);
            c.cut.push_back(m);
            b.cuts.insert(b.cuts.begin() + k + 1, std::move(second));
            changed = true;
            break;
        }
        break;
    }
    case Edit::Crop: {
        std::vector<Cut> out;
        removed.clear();
        bool moved = false;  // önceki pasonun bitişi değişti: bağlantı yeni yerden kurulur
        for (int k = 0; k < n; ++k) {
            Cut &c = b.cuts[size_t(k)];
            c.relink = c.relink || moved;
            moved = false;
            if (!on[size_t(k)]) { out.push_back(std::move(c)); removed.emplace_back(); continue; }
            std::vector<Seg> lost;
            // Hareketin kutu içindeki parçası [t0, t1]
            auto inside = [&](const QVector3D &p, const QVector3D &q, double &t0, double &t1) {
                t0 = 0, t1 = 1;
                for (int a = 0; a < 3; ++a) {
                    const double lo = e.v[2 * a], hi = e.v[2 * a + 1], s = p[a], d = q[a] - p[a];
                    if (std::abs(d) < 1e-9) {
                        if (s < lo - 1e-4 || s > hi + 1e-4) return false;
                        continue;
                    }
                    double u = (lo - s) / d, w = (hi - s) / d;
                    if (u > w) std::swap(u, w);
                    t0 = std::max(t0, u), t1 = std::min(t1, w);
                }
                return t1 >= t0;
            };
            std::vector<Cut> parts;
            bool open = false, cutAny = false;
            Move prev = c.lead.back();
            for (size_t j = 0; j < c.cut.size(); ++j) {
                const Move &m = c.cut[j];
                double t0, t1;
                const bool in = inside(prev.p, m.p, t0, t1);
                std::vector<std::pair<double, double>> keep;
                if (e.keepInside) {
                    if (in) keep.push_back({t0, t1});
                } else if (!in) {
                    keep.push_back({0, 1});
                } else {
                    if (t0 > 1e-6) keep.push_back({0, t0});
                    if (t1 < 1 - 1e-6) keep.push_back({t1, 1});
                }
                const bool whole = keep.size() == 1 && keep[0].first <= 1e-6 && keep[0].second >= 1 - 1e-6;
                if (!whole) {
                    cutAny = true;
                    const QVector3D d = m.p - prev.p;
                    double from = 0;
                    for (const auto &[u, w] : keep) {
                        if (u > from + 1e-6) lost.push_back({prev.p + d * float(from), prev.p + d * float(u)});
                        from = w;
                    }
                    if (from < 1 - 1e-6) lost.push_back({prev.p + d * float(from), m.p});
                }
                double endsAt = -1;
                for (const auto &[u, w] : keep) {
                    if ((w - u) * (m.p - prev.p).length() < 1e-3 && !whole) continue;
                    if (!open || u > 1e-6) {
                        if (j == 0 && u <= 1e-6) {
                            Cut s;
                            s.lead = c.lead;
                            s.relink = c.relink;
                            parts.push_back(std::move(s));
                        } else {
                            parts.push_back(enterAt(mix(prev, m, u), e.enterZ, b.high));
                        }
                    }
                    parts.back().cut.push_back(w >= 1 - 1e-6 ? m : mix(prev, m, w));
                    open = true;
                    endsAt = w;
                }
                if (endsAt < 1 - 1e-6) open = false;
                prev = m;
            }
            if (!cutAny) { out.push_back(std::move(c)); removed.emplace_back(); continue; }
            changed = true;
            // Yalnız dalıştan ibaret kalan parça işe yaramaz
            parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Cut &q) {
                return std::none_of(q.cut.begin(), q.cut.end(), [](const Move &m) { return m.type == Move::Feed; });
            }), parts.end());
            if (parts.empty()) {
                Cut gone;
                gone.lead = c.lead;
                parts.push_back(std::move(gone));
            }
            const Cut &end = parts.back();
            moved = !end.cut.empty() && (end.cut.back().p - prev.p).length() > 1e-4f;
            for (Cut &q : parts) out.push_back(std::move(q)), removed.emplace_back();
            removed.back() = std::move(lost);
        }
        b.tailMoved = moved;
        b.cuts = std::move(out);
        guard(b, removed, e.enterZ, e.reach);
        break;
    }
    }
    if (changed) join(tp, b);
    return changed;
}

QByteArray key(const Toolpath &tp) {
    QCryptographicHash h(QCryptographicHash::Md5);
    h.addData(QByteArray::number(qint64(tp.moves.size())));
    for (const Move &m : tp.moves) {
        // Kayan nokta farkı (başka derleyici) parmak izini bozmasın: 0,1 mm
        const int v[5] = {int(m.type), int(std::lround(m.p.x() * 10)), int(std::lround(m.p.y() * 10)), int(std::lround(m.p.z() * 10)), int(std::lround(m.a * 10))};
        h.addData(QByteArray(reinterpret_cast<const char *>(v), sizeof v));
    }
    return h.result().toHex();
}

QString toText(const std::vector<Edit> &list, const QByteArray &key) {
    if (list.empty()) return {};
    QJsonArray a;
    for (const Edit &e : list) {
        QJsonArray p, v;
        for (int k : e.passes) p.append(k);
        for (double d : e.v) v.append(d);
        a.append(QJsonObject{{"k", int(e.kind)}, {"p", p}, {"m", e.move}, {"v", v}, {"z", e.enterZ}, {"in", e.keepInside}, {"r", e.reach}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"key", QString::fromLatin1(key)}, {"edits", a}}).toJson(QJsonDocument::Compact));
}

std::vector<Edit> fromText(const QString &text, QByteArray *key) {
    std::vector<Edit> list;
    const QJsonObject o = QJsonDocument::fromJson(text.toUtf8()).object();
    if (key) *key = o["key"].toString().toLatin1();
    for (const QJsonValue &x : o["edits"].toArray()) {
        const QJsonObject q = x.toObject();
        Edit e;
        e.kind = Edit::Kind(std::clamp(q["k"].toInt(), 0, int(Edit::Feed)));
        for (const QJsonValue &p : q["p"].toArray()) e.passes.push_back(p.toInt());
        const QJsonArray v = q["v"].toArray();
        for (int i = 0; i < 6; ++i) e.v[i] = v.at(i).toDouble();
        e.move = q["m"].toInt(-1);
        e.enterZ = q["z"].toDouble();
        e.keepInside = q["in"].toBool(true);
        e.reach = q["r"].toDouble();
        list.push_back(std::move(e));
    }
    return list;
}

void reapply(Operation &op) {
    if (op.p.pathEdits.isEmpty() || op.path.empty()) return;
    QByteArray k;
    const std::vector<Edit> list = fromText(op.p.pathEdits, &k);
    if (list.empty()) return;
    if (k != key(op.path)) {
        op.warnings << QStringLiteral("Elle yapılan %1 yol düzeltmesi uygulanmadı: hesaplanan yol değişti. Yolu Düzelt'i açıp yeniden düzeltin.").arg(list.size());
        return;
    }
    for (const Edit &e : list) apply(op.path, e);
    op.path.notes << QStringLiteral("Yol elle duzeltildi: %1 adim").arg(list.size());
}

Hit pick(const Toolpath &tp, const QVector3D &o, const QVector3D &dir, double maxDist) {
    Hit h;
    const QVector3D d = dir.normalized();
    double best = maxDist, depth = 1e18;
    const std::vector<Pass> ps = passes(tp);
    for (size_t k = 0; k < ps.size(); ++k)
        for (size_t i = std::max<size_t>(1, ps[k].from); i <= ps[k].to; ++i) {
            const QVector3D a = tp.moves[i - 1].p, s = tp.moves[i].p - a, w = a - o;
            // Işına dik düzleme izdüşüm
            const QVector3D sp = s - d * QVector3D::dotProduct(s, d), wp = w - d * QVector3D::dotProduct(w, d);
            const double l2 = sp.lengthSquared();
            const double t = l2 > 1e-10 ? std::clamp(-double(QVector3D::dotProduct(wp, sp)) / l2, 0.0, 1.0) : 0.0;
            const double dist = (wp + sp * float(t)).length();
            const QVector3D p = a + s * float(t);
            const double z = QVector3D::dotProduct(p - o, d);
            // Üst üste pasolarda bakana en yakın olan
            if (dist < best - 0.05 * maxDist || (dist < best + 0.05 * maxDist && dist <= maxDist && z < depth)) {
                best = std::min(best, dist);
                depth = z;
                h = {int(k), int(i), t, p};
            }
        }
    return h;
}
}  // namespace pathedit
