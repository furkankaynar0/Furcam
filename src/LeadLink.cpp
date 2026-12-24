#include "LeadLink.h"

#include <algorithm>
#include <cmath>

namespace leadlink {

namespace {

constexpr double kPi = 3.14159265358979323846;

double hyp(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
QPointF xy(const QVector3D &v) { return QPointF(v.x(), v.y()); }

struct Lead {
    double angle = 0, radius = 0, length = 0, perp = 0;
};

// Yön vektörü (XY, birim) a -> b; çok kısaysa sonraki noktalara bakılır
QVector3D dirAt(const std::vector<QVector3D> &pts, bool atStart) {
    const size_t n = pts.size();
    if (atStart) {
        for (size_t k = 1; k < n; ++k) {
            QVector3D d = pts[k] - pts[0];
            d.setZ(0);
            if (d.length() > 1e-4f) return d.normalized();
        }
    } else {
        for (size_t k = n - 1; k-- > 0;) {
            QVector3D d = pts[n - 1] - pts[k];
            d.setZ(0);
            if (d.length() > 1e-4f) return d.normalized();
        }
    }
    return QVector3D(1, 0, 0);
}

QVector3D leftOf(const QVector3D &u) { return QVector3D(-u.y(), u.x(), 0); }

// Giriş noktaları (başlangıçtan A'ya doğru, A hariç). type: 1 yatay, 2 teğet, 3 dikey, 4 dik
std::vector<QVector3D> leadIn(const QVector3D &A, const QVector3D &u, int away, int type, const Lead &L, double res) {
    std::vector<QVector3D> out;
    if (type <= 0) return out;
    const QVector3D side = leftOf(u) * float(away >= 0 ? 1 : -1);
    const QVector3D v = type == 3 ? QVector3D(0, 0, 1) : side;
    if (type == 2) {
        const double len = std::max(L.length, L.radius);
        if (len < 1e-6) return out;
        QVector3D s = A - u * float(len);
        if (L.perp > 1e-6) out.push_back(s + side * float(L.perp));
        out.push_back(s);
        return out;
    }
    if (type == 4) {
        const double len = std::max(L.length, L.radius);
        if (len < 1e-6) return out;
        QVector3D s = A + side * float(len);
        if (L.perp > 1e-6) out.push_back(s - u * float(L.perp));
        out.push_back(s);
        return out;
    }
    const double s = std::clamp(L.angle, 0.0, 180.0) * kPi / 180.0;
    const double r = std::max(0.0, L.radius);
    std::vector<QVector3D> arc;  // A'dan geriye doğru
    QVector3D start = A;
    if (r > 1e-6 && s > 1e-6) {
        const int n = std::max(2, static_cast<int>(std::ceil(r * s / std::max(0.02, res))));
        for (int k = 1; k <= n; ++k) {
            const double ph = s * k / n;
            arc.push_back(A + u * float(-r * std::sin(ph)) + v * float(r * (1 - std::cos(ph))));
        }
        start = arc.back();
    }
    const QVector3D t = u * float(std::cos(s)) - v * float(std::sin(s));  // başlangıçtaki ileri yön
    std::vector<QVector3D> pre;
    if (L.length > 1e-6) {
        const QVector3D ls = start - t * float(L.length);
        pre.push_back(ls);
        start = ls;
    }
    if (L.perp > 1e-6) out.push_back(start + v * float(L.perp));
    out.insert(out.end(), pre.begin(), pre.end());
    for (size_t k = arc.size(); k-- > 0;)
        if (k + 1 < arc.size() || pre.empty() || (arc[k] - pre.back()).length() > 1e-5f) out.push_back(arc[k]);
    // Yinelenenleri ayıkla
    std::vector<QVector3D> clean;
    for (const QVector3D &q : out)
        if (clean.empty() || (q - clean.back()).length() > 1e-5f) clean.push_back(q);
    if (!clean.empty() && (clean.back() - A).length() < 1e-5f) clean.pop_back();
    return clean;
}

// Çıkış noktaları (B'den sonra, B hariç)
std::vector<QVector3D> leadOut(const QVector3D &B, const QVector3D &u, int away, int type, const Lead &L, double res) {
    // Giriş geometrisinin aynası: yönü ters çevrilmiş kesime giriş yapılıp sıra ters alınır
    std::vector<QVector3D> in = leadIn(B, -u, -away, type, L, res);
    std::reverse(in.begin(), in.end());
    return in;
}

struct Out {
    Toolpath &tp;
    QVector3D cur;
    bool has = false;
    void add(Move::Type t, const QVector3D &q, float pct = 100.f) {
        if (has && (q - cur).lengthSquared() < 1e-10f) return;
        Move m;
        m.type = t;
        m.p = q;
        m.feedPct = pct;
        tp.moves.push_back(m);
        cur = q;
        has = true;
    }
};

// Giriş / çıkışın tamamı modele değmiyor mu: düz parçaların arası da örneklenir (yalnız uçlara bakmak köşeyi kaçırır).
// cut: kesimin giriş / çıkıştaki noktası; hemen yanındaki örnekler atlanır, takım orada zaten yüzeye değer.
bool safePath(const std::vector<QVector3D> &v, const QVector3D &cut, bool cutFirst, const Env &e) {
    if (v.empty()) return true;
    for (const QVector3D &q : v)
        if (!e.safe(q)) return false;
    const double step = std::clamp(e.res, 0.05, 0.25);
    auto seg = [&](const QVector3D &a, const QVector3D &b) {
        const double L = double((b - a).length());
        const int m = static_cast<int>(std::ceil(L / step));
        for (int k = 1; k < m; ++k) {
            const QVector3D q = a + (b - a) * float(double(k) / m);
            if (double((q - cut).length()) > 2 * step && !e.safe(q)) return false;
        }
        return true;
    };
    for (size_t k = 1; k < v.size(); ++k)
        if (!seg(v[k - 1], v[k])) return false;
    return cutFirst ? seg(cut, v.front()) : seg(v.back(), cut);
}

// Hermite eğrisi: a'dan b'ye, ta / tb teğetleriyle (yumuşak bağlantı)
std::vector<QVector3D> hermite(const QVector3D &a, const QVector3D &ta, const QVector3D &b, const QVector3D &tb, double res) {
    std::vector<QVector3D> v;
    const double L = std::max(1e-3, double(hyp(xy(a), xy(b))));
    const QVector3D m0 = ta * float(L), m1 = tb * float(L);
    const int n = std::clamp(static_cast<int>(std::ceil(1.6 * L / std::max(0.05, res))), 6, 400);
    for (int k = 1; k <= n; ++k) {
        const double t = double(k) / n, t2 = t * t, t3 = t2 * t;
        const double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
        QVector3D q = a * float(h00) + m0 * float(h10) + b * float(h01) + m1 * float(h11);
        q.setZ(float(a.z() + (b.z() - a.z()) * t));
        v.push_back(q);
    }
    return v;
}

}  // namespace

std::vector<QPointF> fillet(const std::vector<QPointF> &in, double r, bool closed, double res) {
    if (r <= 1e-6 || in.size() < 3) return in;
    std::vector<QPointF> pts = in;
    if (closed && hyp(pts.front(), pts.back()) < 1e-6) pts.pop_back();
    const size_t n = pts.size();
    if (n < 3) return in;
    std::vector<QPointF> out;
    auto norm = [](QPointF d) {
        const double l = std::hypot(d.x(), d.y());
        return l > 1e-12 ? d / l : QPointF(0, 0);
    };
    for (size_t i = 0; i < n; ++i) {
        const bool end = !closed && (i == 0 || i == n - 1);
        const QPointF P = pts[i];
        if (end) {
            out.push_back(P);
            continue;
        }
        const QPointF A = pts[(i + n - 1) % n], B = pts[(i + 1) % n];
        const QPointF d1 = norm(P - A), d2 = norm(B - P);
        const double cr = d1.x() * d2.y() - d1.y() * d2.x(), dt = d1.x() * d2.x() + d1.y() * d2.y();
        const double turn = std::atan2(cr, dt);
        if (std::abs(turn) < 8 * kPi / 180.0 || std::abs(turn) > 175 * kPi / 180.0) {
            out.push_back(P);
            continue;
        }
        // Teğet uzaklığı r*tan(turn/2), komşu kenarların yarısıyla sınırlı
        double t = r * std::tan(std::abs(turn) / 2);
        t = std::min({t, hyp(P, A) / 2, hyp(P, B) / 2});
        const double rr = t / std::tan(std::abs(turn) / 2);
        const QPointF s = P - d1 * t, e = P + d2 * t;
        const QPointF nrm = turn > 0 ? QPointF(-d1.y(), d1.x()) : QPointF(d1.y(), -d1.x());
        const QPointF c = s + nrm * rr;
        const double a0 = std::atan2(s.y() - c.y(), s.x() - c.x());
        const int m = std::max(2, static_cast<int>(std::ceil(rr * std::abs(turn) / std::max(0.02, res))));
        for (int k = 0; k <= m; ++k) {
            const double a = a0 + turn * k / m;
            out.push_back(c + QPointF(std::cos(a), std::sin(a)) * rr);
        }
        (void)e;
    }
    if (closed) out.push_back(out.front());
    return out;
}

void build(const std::vector<Cut> &cuts, const OpParams &p, const Env &e, Toolpath &tp) {
    Out o{tp};
    if (!tp.moves.empty()) {
        o.cur = tp.moves.back().p;
        o.has = true;
    }
    const double ad = std::max(0.05, e.clearance);
    const Lead lin{p.leadInAngle, p.leadInRadius, p.leadInLength, p.leadInPerp};
    const Lead lout = p.leadSame ? lin : Lead{p.leadOutAngle, p.leadOutRadius, p.leadOutLength, p.leadOutPerp};
    const float leadPct = float(std::clamp(p.leadFeedPct, 1.0, 1000.0));
    const float linkPct = float(std::clamp(p.linkFeedPct, 1.0, 1000.0));
    const size_t n = cuts.size();
    if (n == 0) return;

    // Önce bağlantı türleri: kesim i'den önceki bağlantı kısa mı (kesim uçlarına göre, girişler eklenmeden)
    std::vector<char> shortBefore(n, 0);
    for (size_t i = 1; i < n; ++i) {
        const QVector3D E = cuts[i - 1].pts.back(), S = cuts[i].pts.front();
        const bool sameGroup = cuts[i].group == cuts[i - 1].group;
        const double L = hyp(xy(E), xy(S));
        bool ok = sameGroup && L <= p.shortLinkDist + 1e-6 && std::abs(E.z() - S.z()) < 1e-4;
        if (ok && e.safe) {
            const int m = std::max(2, static_cast<int>(std::ceil(L / std::max(0.05, e.res))));
            for (int k = 1; k < m && ok; ++k) ok = e.safe(E + (S - E) * float(double(k) / m));
        }
        if (ok) shortBefore[i] = 1;
        else if (e.noLift) shortBefore[i] = 2;  // kalkmadan: kesme seviyesinde geç, sonra dal
    }
    auto linkTop = [&](QPointF a, QPointF b, size_t i) {
        double t = std::max(cuts[i].topZ, cuts[i - 1].topZ);
        if (e.linkTop) t = std::max(t, e.linkTop(a, b));
        return t;
    };

    for (size_t i = 0; i < n; ++i) {
        const Cut &c = cuts[i];
        if (c.pts.size() < 2) continue;
        const bool longBefore = i == 0 || shortBefore[i] == 0;
        const bool longAfter = i + 1 == n || shortBefore[i + 1] == 0;
        const bool inLead = p.leadType > 0 && (p.leadApply == 1 || longBefore);
        const int outApply = p.leadOutApply >= 0 ? p.leadOutApply : p.leadApply;
        const bool outLead = p.leadType > 0 && (outApply == 1 || longAfter);
        std::vector<QVector3D> li = inLead ? leadIn(c.pts.front(), dirAt(c.pts, true), c.away, p.leadType, lin, e.res) : std::vector<QVector3D>{};
        std::vector<QVector3D> lo = outLead ? leadOut(c.pts.back(), dirAt(c.pts, false), c.away, p.leadType, lout, e.res) : std::vector<QVector3D>{};
        // Açılı yaklaş: giriş güvenlik mesafesinden eğimle iner (dikey tipte zaten düşey)
        if (p.leadAngled && p.leadType != 3 && !li.empty()) {
            double total = 0;
            std::vector<double> acc(li.size(), 0);
            QVector3D prev = c.pts.front();
            for (size_t k = li.size(); k-- > 0;) {
                total += double((li[k] - prev).length());
                acc[k] = total;
                prev = li[k];
            }
            for (size_t k = 0; k < li.size(); ++k) li[k].setZ(float(li[k].z() + ad * acc[k] / std::max(1e-6, total)));
        }
        // Katıyı koru: modeli oyan giriş / çıkış kullanılmaz
        if (e.safe) {
            if (!safePath(li, c.pts.front(), false, e)) li.clear();
            if (!safePath(lo, c.pts.back(), true, e)) lo.clear();
        }
        const QVector3D S = li.empty() ? c.pts.front() : li.front();
        const double pa = e.passApproach >= 0 ? std::max(0.05, e.passApproach) : ad;
        const bool startOutside = c.outsideStart || !li.empty();

        // ---- Bağlantı / yaklaşma ----
        if (!o.has || i == 0) {
            // İlk yaklaşma: emniyet yüksekliğinden
            if (o.has && o.cur.z() < e.safeTop - 1e-6) o.add(Move::Rapid, QVector3D(o.cur.x(), o.cur.y(), float(e.safeTop)));
            o.add(Move::Rapid, QVector3D(S.x(), S.y(), float(e.safeTop)));
            const double clr = std::min(e.safeTop, std::max(c.topZ, double(S.z())) + pa);
            if (p.approachFromSafety) {
                o.add(Move::Rapid, QVector3D(S.x(), S.y(), float(clr)));
                if (!p.plungeAtFeed && startOutside) o.add(Move::Rapid, S);
                else o.add(Move::Plunge, S);
            } else {
                o.add(Move::Plunge, S);
            }
        } else if (shortBefore[i] == 1) {
            const QVector3D E = o.cur;
            if (p.shortLink == 2) {
                // Yumuşak: çıkış ve giriş yönlerine teğet eğri
                const Cut &pc = cuts[i - 1];
                const QVector3D ta = dirAt(pc.pts, false);
                const QVector3D tb = li.empty() ? dirAt(c.pts, true) : dirAt(std::vector<QVector3D>{li.front(), li.size() > 1 ? li[1] : c.pts.front()}, true);
                for (const QVector3D &q : hermite(E, ta, S, tb, e.res)) o.add(Move::Feed, q, linkPct);
            } else if (p.shortLink == 1) {
                // Basamak: güvenlik mesafesi kadar kalk, geç, in
                const double h = std::max<double>(E.z(), S.z()) + ad;
                o.add(Move::Feed, QVector3D(E.x(), E.y(), float(h)), linkPct);
                o.add(Move::Feed, QVector3D(S.x(), S.y(), float(h)), linkPct);
                o.add(Move::Plunge, S);
            } else {
                o.add(Move::Feed, S, linkPct);
            }
        } else if (shortBefore[i] == 2) {
            // Kalkmadan kes: bulunduğu seviyede başlangıcın üstüne ilerle, sonra dal
            const QVector3D E = o.cur;
            const double z = std::max<double>(E.z(), S.z());
            o.add(Move::Feed, QVector3D(S.x(), S.y(), float(z)), linkPct);
            o.add(Move::Plunge, S);
        } else {
            // Uzun bağlantı (sürekli temasta önce yüzeyi izleyen yol denenir)
            const QVector3D E = o.cur;
            std::vector<QVector3D> sl;
            if (e.surfaceLink) sl = e.surfaceLink(E, S);
            if (!sl.empty()) {
                for (const QVector3D &q : sl) o.add(Move::Feed, q, linkPct);
                o.add(Move::Feed, S, linkPct);
                goto cutBody;
            }
            double h = e.safeTop;
            if (p.longLink == 0) h = std::min(e.safeTop, std::max({linkTop(xy(E), xy(S), i), double(E.z()), double(S.z())}) + ad);
            o.add(Move::Rapid, QVector3D(E.x(), E.y(), float(std::max<double>(h, E.z()))));
            o.add(Move::Rapid, QVector3D(S.x(), S.y(), float(std::max<double>(h, E.z()))));
            const double clr = std::min(e.safeTop, std::max(c.topZ, double(S.z())) + pa);
            if (o.cur.z() > clr + 1e-6) o.add(Move::Rapid, QVector3D(S.x(), S.y(), float(clr)));
            if (!p.plungeAtFeed && startOutside) o.add(Move::Rapid, S);
            else o.add(Move::Plunge, S);
        }
    cutBody:
        // ---- Giriş, kesim, çıkış ----
        for (size_t k = 1; k < li.size(); ++k) o.add(Move::Feed, li[k], leadPct);
        if (!li.empty()) o.add(Move::Feed, c.pts.front(), leadPct);
        for (size_t k = 1; k < c.pts.size(); ++k) o.add(Move::Feed, c.pts[k], c.pct.size() == c.pts.size() ? c.pct[k] : 100.f);
        for (const QVector3D &q : lo) o.add(Move::Feed, q, leadPct);
    }
    if (p.endRetract == 0 && o.has) o.add(Move::Rapid, QVector3D(o.cur.x(), o.cur.y(), float(e.safeTop)));
    if (p.endRetract == 2 && o.has && o.cur.z() < e.stockTop + ad)
        o.add(Move::Rapid, QVector3D(o.cur.x(), o.cur.y(), float(std::min(e.safeTop, e.stockTop + ad))));
}

}  // namespace leadlink
