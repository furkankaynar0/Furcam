#include "Sketch.h"

#include <QFont>
#include <QFontDatabase>
#include <QJsonArray>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <functional>

namespace {
constexpr double PI = 3.14159265358979323846;
double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
double len(QPointF a) { return std::hypot(a.x(), a.y()); }
double norm2pi(double a) {
    a = std::fmod(a, 2 * PI);
    return a < 0 ? a + 2 * PI : a;
}
QPointF polar(QPointF c, double r, double a) { return {c.x() + r * std::cos(a), c.y() + r * std::sin(a)}; }
double angleOf(QPointF v) { return std::atan2(v.y(), v.x()); }
void fail(QString *why, const char *msg) {
    if (why) *why = QString::fromUtf8(msg);
}

// Kesişim için sade eğri
struct Curve {
    bool circ = false;
    QPointF a, b;              // doğru
    QPointF c;                 // daire
    double r = 0;
};
std::vector<QPointF> meet(const Curve &u, const Curve &v) {
    std::vector<QPointF> o;
    if (!u.circ && !v.circ) {
        const QPointF d = u.b - u.a, e = v.b - v.a;
        const double k = cross(d, e);
        if (std::abs(k) < 1e-12 * std::max(1.0, len(d) * len(e))) return o;
        o.push_back(u.a + d * (cross(v.a - u.a, e) / k));
    } else if (u.circ != v.circ) {
        const Curve &l = u.circ ? v : u, &c = u.circ ? u : v;
        const QPointF d = l.b - l.a;
        const double L = len(d);
        if (L < 1e-12) return o;
        const QPointF n = d / L, m = l.a + n * dot(c.c - l.a, n);
        const double h2 = c.r * c.r - dot(m - c.c, m - c.c);
        if (h2 < -1e-7 * std::max(1.0, c.r)) return o;
        const double h = std::sqrt(std::max(0.0, h2));
        o.push_back(m + n * h);
        if (h > 1e-7) o.push_back(m - n * h);
    } else {
        const QPointF d = v.c - u.c;
        const double L = len(d);
        if (L < 1e-9) return o;
        const double a = (u.r * u.r - v.r * v.r + L * L) / (2 * L), h2 = u.r * u.r - a * a;
        if (h2 < -1e-7 * std::max(1.0, u.r)) return o;
        const double h = std::sqrt(std::max(0.0, h2));
        const QPointF n = d / L, m = u.c + n * a, k(-n.y(), n.x());
        o.push_back(m + k * h);
        if (h > 1e-7) o.push_back(m - k * h);
    }
    return o;
}
}  // namespace

// ============================================================================================
// Temel
// ============================================================================================
Sketch::Sketch() {
    pts[0] = {0, 0};
    pts[1] = {100, 0};
    pts[2] = {0, 100};
    SkEntity x;
    x.p = {0, 1};
    x.construction = true;
    ents[kAxisX] = x;
    x.p = {0, 2};
    ents[kAxisY] = x;
}

bool Sketch::empty() const {
    for (const auto &e : ents)
        if (!reserved(e.first)) return false;
    return true;
}

int Sketch::addPoint(QPointF q) {
    const int id = newId();
    pts[id] = {q.x(), q.y()};
    return id;
}

int Sketch::addLine(int a, int b, bool construction) {
    if (a == b) return 0;
    SkEntity e;
    e.p = {a, b};
    e.construction = construction;
    const int id = newId();
    ents[id] = e;
    return id;
}

int Sketch::addCircle(int c, double r, bool construction) {
    SkEntity e;
    e.type = SkEntity::Circle;
    e.p = {c};
    e.r = r;
    e.construction = construction;
    const int id = newId();
    ents[id] = e;
    return id;
}

int Sketch::addArc(int c, int s, int e) {
    SkEntity a;
    a.type = SkEntity::Arc;
    a.p = {c, s, e};
    a.r = len(at(s) - at(c));
    const int id = newId();
    ents[id] = a;
    return id;
}

int Sketch::addArc3(int a, int b, QPointF m) {
    const QPointF A = at(a), B = at(b);
    const double d = 2 * cross(B - A, m - A);
    if (std::abs(d) < 1e-9 * std::max(1.0, len(B - A))) return 0;
    const QPointF u = B - A, v = m - A;
    const QPointF c = A + QPointF(v.y() * dot(u, u) - u.y() * dot(v, v), u.x() * dot(v, v) - v.x() * dot(u, u)) / d;
    const double s = angleOf(A - c);
    const bool ccw = norm2pi(angleOf(m - c) - s) < norm2pi(angleOf(B - c) - s);
    const int ci = addPoint(c);
    return ccw ? addArc(ci, a, b) : addArc(ci, b, a);
}

int Sketch::addSpline(const std::vector<int> &p) {
    if (p.size() < 2) return 0;
    SkEntity e;
    e.type = SkEntity::Spline;
    e.p = p;
    const int id = newId();
    ents[id] = e;
    return id;
}

int Sketch::addText(int p, const QString &text, double height, double angle, const QString &font) {
    SkEntity e;
    e.type = SkEntity::Text;
    e.p = {p};
    e.text = text;
    e.height = height;
    e.angle = angle;
    e.font = font;
    const int id = newId();
    ents[id] = e;
    return id;
}

int Sketch::addConstraint(SkConstraint c) {
    c.id = newId();
    if (c.isDimension() && c.name.isEmpty()) c.name = nextDimName(c.type);
    cons.push_back(c);
    return c.id;
}

QString Sketch::nextDimName(SkConstraint::Type t) const {
    const char *base = t == SkConstraint::Diameter ? "Çap" : t == SkConstraint::Radius ? "Yarıçap" : t == SkConstraint::Angle ? "Açı" : t == SkConstraint::Offset ? "Ofset" : t == SkConstraint::PointLine || t == SkConstraint::LineLine ? "Aralık" : "Boy";
    for (int i = 1;; ++i) {
        const QString n = QStringLiteral("%1 %2").arg(QString::fromUtf8(base)).arg(i);
        if (std::none_of(cons.begin(), cons.end(), [&](const SkConstraint &c) { return c.name == n; })) return n;
    }
}

SkConstraint *Sketch::constraint(int id) {
    for (auto &c : cons)
        if (c.id == id) return &c;
    return nullptr;
}

std::set<int> Sketch::usedPoints() const {
    std::set<int> s;
    for (const auto &e : ents) s.insert(e.second.p.begin(), e.second.p.end());
    return s;
}

void Sketch::prunePoints() {
    const std::set<int> used = usedPoints();
    std::set<int> gone;
    for (auto it = pts.begin(); it != pts.end();) {
        if (!reserved(it->first) && !used.count(it->first)) {
            gone.insert(it->first);
            it = pts.erase(it);
        } else ++it;
    }
    if (gone.empty()) return;
    cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkConstraint &c) {
        return std::any_of(c.p.begin(), c.p.end(), [&](int p) { return gone.count(p) > 0; });
    }), cons.end());
}

void Sketch::removeEntity(int id) {
    if (reserved(id)) return;
    ents.erase(id);
    cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkConstraint &c) { return std::find(c.e.begin(), c.e.end(), id) != c.e.end(); }), cons.end());
    prunePoints();
}

void Sketch::removePoint(int id) {
    if (reserved(id)) return;
    std::vector<int> del;
    for (auto &e : ents) {
        auto &p = e.second.p;
        if (std::find(p.begin(), p.end(), id) == p.end()) continue;
        if (e.second.type == SkEntity::Spline && p.size() > 2) p.erase(std::remove(p.begin(), p.end(), id), p.end());
        else del.push_back(e.first);
    }
    for (int e : del) removeEntity(e);
    prunePoints();
}

void Sketch::removeConstraint(int id) {
    cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkConstraint &c) { return c.id == id; }), cons.end());
}

bool Sketch::mergePoints(int keep, int drop) {
    if (keep == drop) return true;
    if (reserved(drop)) std::swap(keep, drop);
    if (reserved(drop)) return false;
    // Aynı çizginin iki ucu birleşmez
    for (const auto &e : ents) {
        const auto &p = e.second.p;
        if (e.second.type != SkEntity::Spline && std::count(p.begin(), p.end(), keep) && std::count(p.begin(), p.end(), drop)) return false;
    }
    for (auto &e : ents) std::replace(e.second.p.begin(), e.second.p.end(), drop, keep);
    for (auto &c : cons) std::replace(c.p.begin(), c.p.end(), drop, keep);
    cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkConstraint &c) {
        if (c.type == SkConstraint::Copy || c.type == SkConstraint::Rotate) return false;
        return c.p.size() >= 2 && c.p[0] == c.p[1];
    }), cons.end());
    pts.erase(drop);
    return true;
}

// ============================================================================================
// Geometri
// ============================================================================================
double Sketch::arcStart(const SkEntity &a) const { return angleOf(at(a.p[1]) - at(a.p[0])); }
double Sketch::arcSweep(const SkEntity &a) const {
    const double s = norm2pi(angleOf(at(a.p[2]) - at(a.p[0])) - arcStart(a));
    return s < 1e-9 ? 2 * PI : s;
}

// Geçtiği noktalardan C2 kübik eğri (doğal uçlar; ilk ve son nokta aynıysa kapalı). Düğümler kiriş uzunluğudur
std::vector<QPointF> Sketch::bezier(const SkEntity &sp, std::vector<double> *knots) const {
    const size_t n = sp.p.size();
    std::vector<QPointF> P(n);
    for (size_t i = 0; i < n; ++i) P[i] = at(sp.p[i]);
    std::vector<double> t(n, 0);
    for (size_t i = 1; i < n; ++i) t[i] = t[i - 1] + std::max(1e-6, len(P[i] - P[i - 1]));
    if (knots) *knots = t;
    // Türevler m: tridiagonal sistem (kapalıda çevrimsel; küçük olduğundan yoğun Gauss yeter)
    const bool closed = n > 3 && sp.p.front() == sp.p.back();
    const size_t N = closed ? n - 1 : n;
    std::vector<std::vector<double>> A(N, std::vector<double>(N + 2, 0));
    auto h = [&](size_t i) { return t[i + 1] - t[i]; };
    for (size_t i = 0; i < N; ++i) {
        const bool first = i == 0, last = i == N - 1 && !closed;
        if (!closed && (first || last)) {
            const size_t k = first ? 0 : n - 2;
            const QPointF s = (P[k + 1] - P[k]) * (3.0 / h(k));
            A[i][first ? 0 : N - 1] = 2;
            A[i][first ? 1 : N - 2] = 1;
            A[i][N] = s.x();
            A[i][N + 1] = s.y();
            continue;
        }
        const size_t prev = i == 0 ? N - 1 : i - 1, next = (i + 1) % N;
        const double h0 = closed && i == 0 ? h(N - 1) : h(i - 1), h1 = h(i);
        const QPointF s0 = (P[i] - P[closed && i == 0 ? N - 1 : i - 1]) / h0, s1 = (P[i + 1] - P[i]) / h1;
        A[i][prev] += h1;
        A[i][i] += 2 * (h0 + h1);
        A[i][next] += h0;
        const QPointF b = (s0 * h1 + s1 * h0) * 3;
        A[i][N] = b.x();
        A[i][N + 1] = b.y();
    }
    for (size_t c = 0; c < N; ++c) {
        size_t piv = c;
        for (size_t r = c + 1; r < N; ++r)
            if (std::abs(A[r][c]) > std::abs(A[piv][c])) piv = r;
        std::swap(A[c], A[piv]);
        if (std::abs(A[c][c]) < 1e-15) continue;
        for (size_t r = 0; r < N; ++r) {
            if (r == c || A[r][c] == 0) continue;
            const double f = A[r][c] / A[c][c];
            for (size_t k = c; k < N + 2; ++k) A[r][k] -= f * A[c][k];
        }
    }
    auto m = [&](size_t i) {
        i %= N;
        const double d = std::abs(A[i][i]) < 1e-15 ? 1 : A[i][i];
        return QPointF(A[i][N] / d, A[i][N + 1] / d);
    };
    std::vector<QPointF> o;
    for (size_t i = 0; i + 1 < n; ++i) {
        const double w = h(i) / 3;
        o.insert(o.end(), {P[i], P[i] + m(i) * w, P[i + 1] - m(i + 1) * w, P[i + 1]});
    }
    return o;
}

std::vector<QPointF> Sketch::polyline(int id, double tol) const {
    const SkEntity &e = ents.at(id);
    std::vector<QPointF> o;
    auto arc = [&](QPointF c, double r, double a, double sw) {
        const double st = 2 * std::acos(std::max(0.0, 1 - tol / std::max(r, tol * 1.01)));
        const int n = std::max(8, std::min(720, int(std::ceil(sw / std::max(st, 1e-3)))));
        for (int i = 0; i <= n; ++i) o.push_back(polar(c, r, a + sw * i / n));
    };
    switch (e.type) {
    case SkEntity::Line: o = {at(e.p[0]), at(e.p[1])}; break;
    case SkEntity::Circle: arc(at(e.p[0]), e.r, 0, 2 * PI); break;
    case SkEntity::Arc:
        arc(at(e.p[0]), e.r, arcStart(e), arcSweep(e));
        o.front() = at(e.p[1]);
        o.back() = at(e.p[2]);
        break;
    case SkEntity::Spline: {
        const auto b = bezier(e);
        for (size_t i = 0; i + 3 < b.size(); i += 4) {
            const double L = len(b[i + 1] - b[i]) + len(b[i + 2] - b[i + 1]) + len(b[i + 3] - b[i + 2]);
            const int n = std::max(6, std::min(80, int(std::ceil(std::sqrt(L / std::max(tol, 1e-3)) * 0.8))));
            for (int k = i == 0 ? 0 : 1; k <= n; ++k) {
                const double t = double(k) / n, u = 1 - t;
                o.push_back(b[i] * (u * u * u) + b[i + 1] * (3 * u * u * t) + b[i + 2] * (3 * u * t * t) + b[i + 3] * (t * t * t));
            }
        }
        break;
    }
    case SkEntity::Text: break;
    }
    return o;
}

std::vector<std::vector<QPointF>> Sketch::textLoops(int id) const {
    const SkEntity &e = ents.at(id);
    std::vector<std::vector<QPointF>> o;
    if (e.type != SkEntity::Text || e.text.isEmpty()) return o;
    QFont f(e.font.isEmpty() ? QStringLiteral("Arial") : e.font);
    f.setPixelSize(100);
    QPainterPath path;
    path.addText(0, 0, f, e.text);
    // Büyük harf yüksekliği istenen boya getirilir
    QPainterPath cap;
    cap.addText(0, 0, f, QStringLiteral("H"));
    const double ch = cap.boundingRect().height();
    const double k = e.height / (ch > 1 ? ch : 72);
    const double ca = std::cos(e.angle * PI / 180), sa = std::sin(e.angle * PI / 180);
    const QPointF org = at(e.p[0]);
    // Üst üste binen harf parçaları tek dış çizgi olsun
    const QPainterPath flat = path.simplified();
    QTransform up;
    up.scale(20, 20);  // eğrileri ince bölmek için
    for (const QPolygonF &poly : flat.toSubpathPolygons(up)) {
        std::vector<QPointF> l;
        for (QPointF q : poly) {
            q /= 20;
            const double x = q.x() * k, y = -q.y() * k;
            const QPointF w(org.x() + x * ca - y * sa, org.y() + x * sa + y * ca);
            if (l.empty() || len(l.back() - w) > 0.01) l.push_back(w);
        }
        while (l.size() > 1 && len(l.front() - l.back()) < 0.01) l.pop_back();
        if (l.size() >= 3) o.push_back(l);
    }
    return o;
}

double Sketch::length(int id) const {
    const SkEntity &e = ents.at(id);
    if (e.type == SkEntity::Circle) return 2 * PI * e.r;
    if (e.type == SkEntity::Arc) return arcSweep(e) * e.r;
    const auto p = polyline(id, 0.001);
    double L = 0;
    for (size_t i = 1; i < p.size(); ++i) L += len(p[i] - p[i - 1]);
    return L;
}

double Sketch::distanceTo(int id, QPointF q, QPointF *closest) const {
    const SkEntity &e = ents.at(id);
    QPointF best;
    double bd = 1e300;
    auto seg = [&](QPointF a, QPointF b) {
        const QPointF d = b - a;
        const double l2 = dot(d, d), t = l2 > 0 ? std::clamp(dot(q - a, d) / l2, 0.0, 1.0) : 0;
        const QPointF c = a + d * t;
        if (len(q - c) < bd) {
            bd = len(q - c);
            best = c;
        }
    };
    if (e.type == SkEntity::Circle || e.type == SkEntity::Arc) {
        const QPointF c = at(e.p[0]);
        const double a = angleOf(q - c);
        if (e.type == SkEntity::Circle || norm2pi(a - arcStart(e)) <= arcSweep(e)) {
            best = polar(c, e.r, a);
            bd = len(q - best);
        } else {
            for (int k : {1, 2})
                if (len(q - at(e.p[size_t(k)])) < bd) {
                    best = at(e.p[size_t(k)]);
                    bd = len(q - best);
                }
        }
    } else if (e.type == SkEntity::Text) {
        for (const auto &l : textLoops(id))
            for (size_t i = 0; i < l.size(); ++i) seg(l[i], l[(i + 1) % l.size()]);
    } else {
        const auto p = polyline(id);
        for (size_t i = 1; i < p.size(); ++i) seg(p[i - 1], p[i]);
    }
    if (closest) *closest = best;
    return bd;
}

bool Sketch::bounds(QPointF &mn, QPointF &mx) const {
    bool any = false;
    auto put = [&](QPointF q) {
        if (!any) mn = mx = q;
        any = true;
        mn = {std::min(mn.x(), q.x()), std::min(mn.y(), q.y())};
        mx = {std::max(mx.x(), q.x()), std::max(mx.y(), q.y())};
    };
    for (const auto &e : ents) {
        if (reserved(e.first)) continue;
        if (e.second.type == SkEntity::Text) {
            for (const auto &l : textLoops(e.first))
                for (QPointF q : l) put(q);
        } else
            for (QPointF q : polyline(e.first, 0.5)) put(q);
    }
    return any;
}

std::vector<QPointF> Sketch::intersections(int i1, int i2, bool infinite) const {
    const SkEntity &a = ents.at(i1), &b = ents.at(i2);
    std::vector<QPointF> o;
    if (a.type == SkEntity::Text || b.type == SkEntity::Text) return o;
    auto curves = [&](int id, const SkEntity &e) {
        std::vector<Curve> v;
        if (e.type == SkEntity::Circle || e.type == SkEntity::Arc) {
            Curve c;
            c.circ = true;
            c.c = at(e.p[0]);
            c.r = e.r;
            v.push_back(c);
        } else {
            const auto p = polyline(id, 0.002);
            for (size_t i = 1; i < p.size(); ++i) {
                Curve c;
                c.a = p[i - 1];
                c.b = p[i];
                v.push_back(c);
            }
        }
        return v;
    };
    auto inside = [&](const SkEntity &e, const Curve &c, QPointF q) {
        const double tol = 1e-6;
        if (!c.circ) {
            if (infinite && e.type == SkEntity::Line) return true;
            const QPointF d = c.b - c.a;
            const double L = len(d), t = dot(q - c.a, d) / std::max(L, 1e-12);
            return t >= -tol && t <= L + tol;
        }
        if (e.type == SkEntity::Circle || infinite) return true;
        const double t = norm2pi(angleOf(q - c.c) - arcStart(e)), sw = arcSweep(e), at_ = tol / std::max(e.r, 1e-6);
        return t <= sw + at_ || t >= 2 * PI - at_;
    };
    for (const Curve &u : curves(i1, a))
        for (const Curve &v : curves(i2, b))
            for (QPointF q : meet(u, v))
                if (inside(a, u, q) && inside(b, v, q) && std::none_of(o.begin(), o.end(), [&](QPointF p) { return len(p - q) < 1e-6; })) o.push_back(q);
    return o;
}

// ============================================================================================
// Çözücü: bağların sapması sıfırlanana kadar en küçük değişiklik (en küçük normlu Gauss-Newton)
// ============================================================================================
struct Sketch::System {
    const Sketch &s;
    std::map<int, int> ip, ir;   // nokta -> değişken sırası (x, y ardışık), daire/yay -> yarıçap değişkeni
    std::vector<double> x;
    std::vector<int> pid;        // değişken -> nokta (yarıçapta eksi çizgi numarası)
    struct Eq {
        std::function<double(const System &)> f;
        std::vector<int> v;      // ilgili değişkenler
    };
    std::vector<Eq> eq;

    explicit System(const Sketch &sk) : s(sk) {
        for (const auto &p : s.pts) {
            if (reserved(p.first)) continue;
            ip[p.first] = int(x.size());
            x.push_back(p.second.x);
            x.push_back(p.second.y);
            pid.push_back(p.first);
            pid.push_back(p.first);
        }
        for (const auto &e : s.ents)
            if (e.second.type == SkEntity::Circle || e.second.type == SkEntity::Arc) {
                ir[e.first] = int(x.size());
                x.push_back(e.second.r);
                pid.push_back(-e.first);
            }
        for (const auto &e : s.ents)
            if (e.second.type == SkEntity::Arc)
                for (int k : {1, 2}) {
                    const int c = e.second.p[0], q = e.second.p[size_t(k)], id = e.first;
                    add([=](const System &y) { return len(y.P(q) - y.P(c)) - y.R(id); }, {c, q}, {id});
                }
        for (const auto &c : s.cons) build(c);
    }
    QPointF P(int id) const {
        const auto it = ip.find(id);
        if (it == ip.end()) return s.pts.at(id).q();
        return {x[size_t(it->second)], x[size_t(it->second) + 1]};
    }
    double R(int id) const { return x[size_t(ir.at(id))]; }
    void add(std::function<double(const System &)> f, std::vector<int> points, std::vector<int> radii = {}) {
        Eq e;
        e.f = std::move(f);
        for (int p : points) {
            const auto it = ip.find(p);
            if (it == ip.end()) continue;
            for (int k : {it->second, it->second + 1})
                if (std::find(e.v.begin(), e.v.end(), k) == e.v.end()) e.v.push_back(k);
        }
        for (int r : radii) e.v.push_back(ir.at(r));
        eq.push_back(std::move(e));
    }
    // q noktasının a-b doğrusuna işaretli uzaklığı
    static double side(QPointF a, QPointF b, QPointF q) { return cross(b - a, q - a) / std::max(1e-9, len(b - a)); }
    bool round(int e) const { return ir.count(e) > 0; }
    void same(int p, int q) {
        add([=](const System &y) { return y.P(q).x() - y.P(p).x(); }, {p, q});
        add([=](const System &y) { return y.P(q).y() - y.P(p).y(); }, {p, q});
    }
    void build(const SkConstraint &c) {
        auto E = [&](size_t i) -> const SkEntity & { return s.ents.at(c.e[i]); };
        const double v = c.value;
        switch (c.type) {
        case SkConstraint::Horizontal:
        case SkConstraint::Vertical: {
            const int a = c.e.empty() ? c.p[0] : E(0).p[0], b = c.e.empty() ? c.p[1] : E(0).p[1];
            if (c.type == SkConstraint::Horizontal) add([=](const System &y) { return y.P(b).y() - y.P(a).y(); }, {a, b});
            else add([=](const System &y) { return y.P(b).x() - y.P(a).x(); }, {a, b});
            break;
        }
        case SkConstraint::Parallel:
        case SkConstraint::Perpendicular: {
            const int a = E(0).p[0], b = E(0).p[1], d = E(1).p[0], e = E(1).p[1];
            const bool par = c.type == SkConstraint::Parallel;
            add([=](const System &y) {
                const QPointF u = y.P(b) - y.P(a), w = y.P(e) - y.P(d);
                return (par ? cross(u, w) : dot(u, w)) / std::max(1e-9, std::max(len(u), 1e-3));
            }, {a, b, d, e});
            break;
        }
        case SkConstraint::Tangent: {
            int i = c.e[0], j = c.e[1];
            if (round(i) && !round(j)) std::swap(i, j);
            const SkEntity &A = s.ents.at(i), &B = s.ents.at(j);
            // Uç uca bağlıysa koşul o noktada yazılır (uzaklık koşulu orada tekil olur)
            int sh = -1;
            for (size_t k = A.type == SkEntity::Line ? 0 : 1; k < A.p.size(); ++k)
                for (size_t m = 1; m < B.p.size(); ++m)
                    if (A.p[k] == B.p[m]) sh = A.p[k];
            if (!round(i)) {
                const int a = A.p[0], b = A.p[1], o = B.p[0];
                if (sh >= 0) add([=](const System &y) { const QPointF u = y.P(b) - y.P(a); return dot(u, y.P(sh) - y.P(o)) / std::max(1e-9, len(u)); }, {a, b, o, sh});
                else add([=](const System &y) { return std::abs(side(y.P(a), y.P(b), y.P(o))) - y.R(j); }, {a, b, o}, {j});
            } else {
                const int o1 = A.p[0], o2 = B.p[0];
                if (sh >= 0) add([=](const System &y) { const QPointF u = y.P(o1) - y.P(sh); return cross(u, y.P(o2) - y.P(sh)) / std::max(1e-9, len(u)); }, {o1, o2, sh});
                else {
                    const double d = len(s.at(o1) - s.at(o2));
                    const bool ext = std::abs(d - A.r - B.r) <= std::abs(d - std::abs(A.r - B.r));
                    add([=](const System &y) { const double L = len(y.P(o1) - y.P(o2)); return ext ? L - y.R(i) - y.R(j) : L - std::abs(y.R(i) - y.R(j)); }, {o1, o2}, {i, j});
                }
            }
            break;
        }
        case SkConstraint::Equal: {
            const int i = c.e[0], j = c.e[1];
            if (round(i) && round(j)) add([=](const System &y) { return y.R(i) - y.R(j); }, {}, {i, j});
            else if (!round(i) && !round(j)) {
                const int a = E(0).p[0], b = E(0).p[1], d = E(1).p[0], e = E(1).p[1];
                add([=](const System &y) { return len(y.P(b) - y.P(a)) - len(y.P(e) - y.P(d)); }, {a, b, d, e});
            }
            break;
        }
        case SkConstraint::Concentric:
            if (E(0).p[0] != E(1).p[0]) same(E(0).p[0], E(1).p[0]);
            break;
        case SkConstraint::Coincident: same(c.p[0], c.p[1]); break;
        case SkConstraint::PointOn: {
            const int q = c.p[0], i = c.e[0];
            const SkEntity &e = E(0);
            if (round(i)) {
                const int o = e.p[0];
                add([=](const System &y) { return len(y.P(q) - y.P(o)) - y.R(i); }, {q, o}, {i});
            } else if (e.type == SkEntity::Line) {
                const int a = e.p[0], b = e.p[1];
                add([=](const System &y) { return side(y.P(a), y.P(b), y.P(q)); }, {a, b, q});
            }
            break;
        }
        case SkConstraint::Midpoint: {
            const int q = c.p[0], a = E(0).p[0], b = E(0).p[1];
            add([=](const System &y) { return y.P(q).x() - (y.P(a).x() + y.P(b).x()) / 2; }, {q, a, b});
            add([=](const System &y) { return y.P(q).y() - (y.P(a).y() + y.P(b).y()) / 2; }, {q, a, b});
            break;
        }
        case SkConstraint::Symmetric: {
            const int a = E(0).p[0], b = E(0).p[1];
            for (size_t k = 0; k + 1 < c.p.size(); k += 2) {
                const int p = c.p[k], q = c.p[k + 1];
                add([=](const System &y) { return side(y.P(a), y.P(b), (y.P(p) + y.P(q)) / 2); }, {a, b, p, q});
                if (p != q) add([=](const System &y) { const QPointF u = y.P(b) - y.P(a); return dot(u, y.P(q) - y.P(p)) / std::max(1e-9, len(u)); }, {a, b, p, q});
            }
            for (size_t k = 1; k + 1 < c.e.size(); k += 2) {
                const int i = c.e[k], j = c.e[k + 1];
                if (round(i) && round(j)) add([=](const System &y) { return y.R(i) - y.R(j); }, {}, {i, j});
            }
            break;
        }
        case SkConstraint::Fix: {
            const int q = c.p[0];
            const double w = c.value2;
            add([=](const System &y) { return y.P(q).x() - v; }, {q});
            add([=](const System &y) { return y.P(q).y() - w; }, {q});
            break;
        }
        case SkConstraint::Offset:
            for (size_t k = 0; k + 1 < c.e.size(); k += 2) {
                const int i = c.e[k], j = c.e[k + 1];
                const double d = v * c.sgn[k / 2];
                const SkEntity &A = s.ents.at(i), &B = s.ents.at(j);
                if (round(i)) {
                    if (A.p[0] != B.p[0]) same(A.p[0], B.p[0]);
                    add([=](const System &y) { return y.R(j) - y.R(i) - d; }, {}, {i, j});
                } else {
                    const int a = A.p[0], b = A.p[1];
                    for (int q : {B.p[0], B.p[1]}) add([=](const System &y) { return side(y.P(a), y.P(b), y.P(q)) - d; }, {a, b, q});
                }
            }
            break;
        case SkConstraint::Copy:
        case SkConstraint::Rotate: {
            // Copy: kopya = asıl + (value, value2). Rotate: ilk nokta merkez, value derece
            const bool rot = c.type == SkConstraint::Rotate;
            const double w = c.value2, ca = std::cos(v * PI / 180), sa = std::sin(v * PI / 180);
            const int o = rot ? c.p[0] : 0;
            for (size_t k = rot ? 1 : 0; k + 1 < c.p.size(); k += 2) {
                const int p = c.p[k], q = c.p[k + 1];
                if (p == q) continue;
                auto want = [=](const System &y) {
                    if (!rot) return y.P(p) + QPointF(v, w);
                    const QPointF u = y.P(p) - y.P(o);
                    return y.P(o) + QPointF(u.x() * ca - u.y() * sa, u.x() * sa + u.y() * ca);
                };
                add([=](const System &y) { return y.P(q).x() - want(y).x(); }, {p, q, o});
                add([=](const System &y) { return y.P(q).y() - want(y).y(); }, {p, q, o});
            }
            for (size_t k = 0; k + 1 < c.e.size(); k += 2) {
                const int i = c.e[k], j = c.e[k + 1];
                if (round(i) && round(j)) add([=](const System &y) { return y.R(i) - y.R(j); }, {}, {i, j});
            }
            break;
        }
        case SkConstraint::Distance: {
            const int a = c.p[0], b = c.p[1];
            add([=](const System &y) { return len(y.P(b) - y.P(a)) - v; }, {a, b});
            break;
        }
        case SkConstraint::DistanceX:
        case SkConstraint::DistanceY: {
            const int a = c.p[0], b = c.p[1];
            const double d = v * (c.sgn.empty() ? 1 : c.sgn[0]);
            const bool h = c.type == SkConstraint::DistanceX;
            add([=](const System &y) { const QPointF u = y.P(b) - y.P(a); return (h ? u.x() : u.y()) - d; }, {a, b});
            break;
        }
        case SkConstraint::PointLine:
        case SkConstraint::LineLine: {
            const int a = E(0).p[0], b = E(0).p[1];
            const double d = v * (c.sgn.empty() ? 1 : c.sgn[0]);
            std::vector<int> q = c.p;
            if (c.type == SkConstraint::LineLine) q = {E(1).p[0], E(1).p[1]};
            for (int k : q) add([=](const System &y) { return side(y.P(a), y.P(b), y.P(k)) - d; }, {a, b, k});
            break;
        }
        case SkConstraint::Radius:
        case SkConstraint::Diameter: {
            const int i = c.e[0];
            const double t = c.type == SkConstraint::Radius ? v : v / 2;
            add([=](const System &y) { return y.R(i) - t; }, {}, {i});
            break;
        }
        case SkConstraint::Angle: {
            // sgn[0], sgn[1]: çizgilerin hangi ucundan bakıldığı
            const int a = E(0).p[0], b = E(0).p[1], d = E(1).p[0], e = E(1).p[1];
            const double s1 = c.sgn.size() > 0 ? c.sgn[0] : 1, s2 = c.sgn.size() > 1 ? c.sgn[1] : 1, dir = c.sgn.size() > 2 ? c.sgn[2] : 1;
            const double t = v * PI / 180 * dir;
            add([=](const System &y) {
                const QPointF u = (y.P(b) - y.P(a)) * s1, w = (y.P(e) - y.P(d)) * s2;
                double k = std::atan2(cross(u, w), dot(u, w)) - t;
                while (k > PI) k -= 2 * PI;
                while (k < -PI) k += 2 * PI;
                return k * 20;
            }, {a, b, d, e});
            break;
        }
        }
    }
    std::vector<double> residual() const {
        std::vector<double> r(eq.size());
        for (size_t i = 0; i < eq.size(); ++i) r[i] = eq[i].f(*this);
        return r;
    }
    std::vector<std::vector<double>> jacobian() {
        std::vector<std::vector<double>> J(eq.size());
        for (size_t i = 0; i < eq.size(); ++i) {
            J[i].resize(eq[i].v.size());
            for (size_t k = 0; k < eq[i].v.size(); ++k) {
                double &u = x[size_t(eq[i].v[k])];
                const double old = u, h = 1e-6 * std::max(1.0, std::abs(old));
                u = old + h;
                const double a = eq[i].f(*this);
                u = old - h;
                const double b = eq[i].f(*this);
                u = old;
                J[i][k] = (a - b) / (2 * h);
            }
        }
        return J;
    }
    static double maxAbs(const std::vector<double> &r) {
        double m = 0;
        for (double v : r) m = std::max(m, std::isfinite(v) ? std::abs(v) : 1e30);
        return m;
    }
    static double sum2(const std::vector<double> &r) {
        double m = 0;
        for (double v : r) m += v * v;
        return std::isfinite(m) ? m : 1e60;
    }
    bool solve(const std::set<int> &heavy) {
        const size_t m = eq.size();
        std::vector<double> w(x.size(), 1.0);
        for (size_t i = 0; i < x.size(); ++i)
            if (heavy.count(pid[i])) w[i] = 1e-6;
        std::vector<double> r = residual();
        double lambda = 1e-10;
        for (int it = 0; it < 80; ++it) {
            if (maxAbs(r) < 1e-9) return true;
            const auto J = jacobian();
            // A = J W Jt (seyrek satırlardan)
            std::vector<std::vector<std::pair<int, double>>> col(x.size());
            for (size_t i = 0; i < m; ++i)
                for (size_t k = 0; k < J[i].size(); ++k)
                    if (J[i][k] != 0) col[size_t(eq[i].v[k])].push_back({int(i), J[i][k]});
            std::vector<double> A(m * m, 0);
            for (size_t v = 0; v < x.size(); ++v)
                for (const auto &a : col[v])
                    for (const auto &b : col[v])
                        if (b.first <= a.first) A[size_t(a.first) * m + size_t(b.first)] += w[v] * a.second * b.second;
            double tr = 1e-12;
            for (size_t i = 0; i < m; ++i) tr = std::max(tr, A[i * m + i]);
            const double before = sum2(r);
            bool ok = false;
            const std::vector<double> x0 = x;
            for (int tryN = 0; tryN < 12 && !ok; ++tryN) {
                std::vector<double> L = A;
                bool pd = true;
                for (size_t i = 0; i < m && pd; ++i) {
                    L[i * m + i] += lambda * tr;
                    for (size_t j = 0; j <= i; ++j) {
                        double s2 = L[i * m + j];
                        for (size_t k = 0; k < j; ++k) s2 -= L[i * m + k] * L[j * m + k];
                        if (i == j) {
                            if (s2 <= 0) { pd = false; break; }
                            L[i * m + i] = std::sqrt(s2);
                        } else L[i * m + j] = s2 / L[j * m + j];
                    }
                }
                if (pd) {
                    std::vector<double> y(m);
                    for (size_t i = 0; i < m; ++i) {
                        double s2 = -r[i];
                        for (size_t k = 0; k < i; ++k) s2 -= L[i * m + k] * y[k];
                        y[i] = s2 / L[i * m + i];
                    }
                    for (size_t i = m; i-- > 0;) {
                        double s2 = y[i];
                        for (size_t k = i + 1; k < m; ++k) s2 -= L[k * m + i] * y[k];
                        y[i] = s2 / L[i * m + i];
                    }
                    double step = 1;
                    for (int h = 0; h < 8 && !ok; ++h, step *= 0.5) {
                        for (size_t v = 0; v < x.size(); ++v) {
                            double d = 0;
                            for (const auto &a : col[v]) d += a.second * y[size_t(a.first)];
                            x[v] = x0[v] + step * w[v] * d;
                        }
                        const auto r2 = residual();
                        if (sum2(r2) < before * (1 - 1e-4 * step) || maxAbs(r2) < 1e-9) {
                            r = r2;
                            ok = true;
                        }
                    }
                }
                if (ok) lambda = std::max(1e-12, lambda * 0.2);
                else {
                    x = x0;
                    lambda = std::max(lambda * 30, 1e-12);
                }
            }
            if (!ok) break;
        }
        return maxAbs(residual()) < 1e-6;
    }
    // İndirgenmiş satır biçimi: kaç bağımsız koşul var, hangi değişken kesin
    int rank(std::vector<char> *determined = nullptr) {
        const auto J = jacobian();
        const size_t n = x.size();
        std::vector<std::vector<double>> M(eq.size(), std::vector<double>(n, 0));
        for (size_t i = 0; i < eq.size(); ++i) {
            double g = 0;
            for (size_t k = 0; k < J[i].size(); ++k) g = std::max(g, std::abs(J[i][k]));
            for (size_t k = 0; k < J[i].size(); ++k) M[i][size_t(eq[i].v[k])] = J[i][k] / std::max(g, 1e-12);
        }
        size_t row = 0;
        std::vector<int> piv;
        for (size_t c = 0; c < n && row < M.size(); ++c) {
            size_t b = row;
            for (size_t i = row + 1; i < M.size(); ++i)
                if (std::abs(M[i][c]) > std::abs(M[b][c])) b = i;
            if (std::abs(M[b][c]) < 1e-6) continue;
            std::swap(M[b], M[row]);
            const double d = M[row][c];
            for (double &v : M[row]) v /= d;
            for (size_t i = 0; i < M.size(); ++i) {
                if (i == row || std::abs(M[i][c]) < 1e-14) continue;
                const double f = M[i][c];
                for (size_t k = c; k < n; ++k) M[i][k] -= f * M[row][k];
            }
            piv.push_back(int(c));
            ++row;
        }
        if (determined) {
            determined->assign(n, 0);
            for (size_t i = 0; i < piv.size(); ++i) {
                bool only = true;
                for (size_t k = 0; k < n && only; ++k)
                    if (int(k) != piv[i] && std::abs(M[i][k]) > 1e-6) only = false;
                (*determined)[size_t(piv[i])] = only;
            }
        }
        return int(row);
    }
    void write(Sketch &o) const {
        for (const auto &p : ip) o.pts[p.first] = {x[size_t(p.second)], x[size_t(p.second) + 1]};
        for (const auto &e : ir) o.ents[e.first].r = x[size_t(e.second)];
    }
};

bool Sketch::solve(const std::vector<int> &heavy) {
    System y(*this);
    const bool ok = y.solve(std::set<int>(heavy.begin(), heavy.end()));
    if (!ok) return false;
    // Çizgi noktaya, daire sıfıra çöktüyse çözüm sayılmaz
    for (const auto &e : ents) {
        if (reserved(e.first)) continue;
        if (e.second.type == SkEntity::Line && len(y.P(e.second.p[0]) - y.P(e.second.p[1])) < 1e-5) return false;
        if (y.round(e.first) && y.R(e.first) < 1e-5) return false;
    }
    y.write(*this);
    return true;
}

double Sketch::error() const {
    System y(*this);
    return System::maxAbs(y.residual());
}

int Sketch::freedom() const {
    System y(*this);
    return int(y.x.size()) - y.rank();
}

std::set<int> Sketch::freePoints() const {
    System y(*this);
    std::vector<char> det;
    y.rank(&det);
    std::set<int> o;
    for (size_t i = 0; i < y.x.size(); ++i)
        if (y.pid[i] >= 0 && !det[i]) o.insert(y.pid[i]);
    return o;
}

bool Sketch::tryConstraint(SkConstraint c, QString *why) {
    const Sketch old = *this;
    System before(*this);
    const int r0 = before.rank();
    addConstraint(c);
    System y(*this);
    if (y.rank() <= r0) {
        const bool already = System::maxAbs(y.residual()) < 1e-6;
        *this = old;
        fail(why, already ? "Bu bağ zaten sağlanıyor, eklemeye gerek yok." : "Bu bağ öncekilerle çelişiyor.");
        return false;
    }
    if (!solve()) {
        *this = old;
        fail(why, "Bu bağ öncekilerle çelişiyor.");
        return false;
    }
    return true;
}

bool Sketch::setDimension(int id, double value, QString *why) {
    SkConstraint *c = constraint(id);
    if (!c) return false;
    if (value <= 0 && c->type != SkConstraint::DistanceX && c->type != SkConstraint::DistanceY) {
        fail(why, "Ölçü sıfırdan büyük olmalı.");
        return false;
    }
    if (value < 0) {
        fail(why, "Ölçü eksi olamaz.");
        return false;
    }
    const Sketch old = *this;
    const double from = c->value;
    c->value = value;
    if (solve()) return true;
    // Büyük değişiklik: adım adım
    *this = old;
    for (int n : {10, 60}) {
        bool ok = true;
        for (int i = 1; i <= n && ok; ++i) {
            constraint(id)->value = from + (value - from) * i / n;
            ok = solve();
        }
        if (ok) return true;
        *this = old;
    }
    fail(why, "Bu ölçüyle çizim kurulamıyor, eski ölçü kaldı.");
    return false;
}

bool Sketch::dragPoint(int id, QPointF to) {
    if (reserved(id)) return false;
    const Sketch old = *this;
    pts[id] = {to.x(), to.y()};
    if (solve({id})) return true;
    *this = old;
    return false;
}

bool Sketch::dragEntity(int id, QPointF d) {
    if (reserved(id)) return false;
    const Sketch old = *this;
    std::vector<int> h;
    for (int p : ents.at(id).p)
        if (!reserved(p)) {
            pts[p].x += d.x();
            pts[p].y += d.y();
            h.push_back(p);
        }
    if (solve(h)) return true;
    *this = old;
    return false;
}

bool Sketch::dragRadius(int id, double r) {
    if (r < 1e-3) return false;
    const Sketch old = *this;
    SkEntity &e = ents[id];
    const double k = r / e.r;
    e.r = r;
    if (e.type == SkEntity::Arc)
        for (int i : {1, 2})
            if (!reserved(e.p[size_t(i)])) {
                const QPointF q = at(e.p[0]) + (at(e.p[size_t(i)]) - at(e.p[0])) * k;
                pts[e.p[size_t(i)]] = {q.x(), q.y()};
            }
    if (solve({e.p[0], -id})) return true;
    *this = old;
    return false;
}

double Sketch::measure(const SkConstraint &c) const {
    auto E = [&](size_t i) -> const SkEntity & { return ents.at(c.e[i]); };
    switch (c.type) {
    case SkConstraint::Distance: return len(at(c.p[1]) - at(c.p[0]));
    case SkConstraint::DistanceX: return std::abs(at(c.p[1]).x() - at(c.p[0]).x());
    case SkConstraint::DistanceY: return std::abs(at(c.p[1]).y() - at(c.p[0]).y());
    case SkConstraint::PointLine: return std::abs(System::side(at(E(0).p[0]), at(E(0).p[1]), at(c.p[0])));
    case SkConstraint::LineLine: return std::abs(System::side(at(E(0).p[0]), at(E(0).p[1]), (at(E(1).p[0]) + at(E(1).p[1])) / 2));
    case SkConstraint::Radius: return E(0).r;
    case SkConstraint::Diameter: return 2 * E(0).r;
    case SkConstraint::Angle: {
        const double s1 = c.sgn.size() > 0 ? c.sgn[0] : 1, s2 = c.sgn.size() > 1 ? c.sgn[1] : 1;
        const QPointF u = (at(E(0).p[1]) - at(E(0).p[0])) * s1, w = (at(E(1).p[1]) - at(E(1).p[0])) * s2;
        return std::abs(std::atan2(cross(u, w), dot(u, w))) * 180 / PI;
    }
    default: return c.value;
    }
}

// ============================================================================================
// Düzenleme araçları
// ============================================================================================
namespace {
// Eğri üstünde yer: doğruda 0..1, dairede ve yayda baştan açı
double place(const Sketch &s, const SkEntity &e, QPointF q) {
    if (e.type == SkEntity::Line) {
        const QPointF a = s.at(e.p[0]), d = s.at(e.p[1]) - a;
        return dot(q - a, d) / std::max(1e-12, dot(d, d));
    }
    const double a0 = e.type == SkEntity::Arc ? s.arcStart(e) : 0;
    return norm2pi(angleOf(q - s.at(e.p[0])) - a0);
}
}  // namespace

bool Sketch::trim(int id, QPointF pick, QString *why) {
    if (reserved(id) || !ents.count(id)) return false;
    const SkEntity e = ents.at(id);
    if (e.type == SkEntity::Spline || e.type == SkEntity::Text) {
        fail(why, "Eğri ve yazı kırpılmaz; silmek için seçip Del'e basın.");
        return false;
    }
    struct Hit { double t; QPointF q; int by; };
    std::vector<Hit> hits;
    const double full = e.type == SkEntity::Line ? 1 : e.type == SkEntity::Arc ? arcSweep(e) : 2 * PI;
    const double eps = e.type == SkEntity::Line ? 1e-6 / std::max(1e-6, length(id)) : 1e-6 / std::max(e.r, 1e-6);
    for (const auto &o : ents) {
        if (o.first == id || reserved(o.first)) continue;
        for (QPointF q : intersections(id, o.first)) {
            const double t = place(*this, e, q);
            if (e.type != SkEntity::Circle && (t < eps * 10 || t > full - eps * 10)) continue;
            hits.push_back({t, q, o.first});
        }
    }
    std::sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.t < b.t; });
    hits.erase(std::unique(hits.begin(), hits.end(), [&](const Hit &a, const Hit &b) { return std::abs(a.t - b.t) < eps * 10; }), hits.end());
    if (hits.empty() || (e.type == SkEntity::Circle && hits.size() < 2)) {
        removeEntity(id);  // kesen yok: hepsi gider
        return true;
    }
    const double tp = std::clamp(place(*this, e, pick), 0.0, e.type == SkEntity::Circle ? 2 * PI : full);
    auto cutPoint = [&](const Hit &h) {
        // Kesen çizginin ucu tam oradaysa o nokta paylaşılır, değilse üstünde kalan yeni nokta
        for (int p : ents.at(h.by).p)
            if ((ents.at(h.by).type == SkEntity::Line || ents.at(h.by).type == SkEntity::Spline || p != ents.at(h.by).p[0]) && len(at(p) - h.q) < 1e-6) return p;
        const int p = addPoint(h.q);
        SkConstraint c;
        c.type = SkConstraint::PointOn;
        c.p = {p};
        c.e = {h.by};
        if (ents.at(h.by).type != SkEntity::Spline && ents.at(h.by).type != SkEntity::Text) addConstraint(c);
        return p;
    };
    if (e.type == SkEntity::Circle) {
        const Hit *lo = &hits.back(), *hi = &hits.front();
        for (size_t i = 0; i + 1 < hits.size(); ++i)
            if (tp >= hits[i].t && tp <= hits[i + 1].t) {
                lo = &hits[i];
                hi = &hits[i + 1];
            }
        SkEntity a = e;
        a.type = SkEntity::Arc;
        const int s = cutPoint(*hi), t = cutPoint(*lo);
        a.p = {e.p[0], s, t};
        ents[id] = a;
        return solve() || true;
    }
    const Hit *lo = nullptr, *hi = nullptr;
    for (const Hit &h : hits) {
        if (h.t <= tp) lo = &h;
        else if (!hi) hi = &h;
    }
    const size_t A = e.type == SkEntity::Line ? 0 : 1, B = A + 1;
    // Kalan ölçüler kopan uca bağlıysa uçla birlikte silinir (prunePoints)
    if (lo && hi) {
        const int q1 = cutPoint(*lo), q2 = cutPoint(*hi);
        SkEntity rest = e;
        rest.p[A] = q2;
        ents[id].p[B] = q1;
        const int n = newId();
        ents[n] = rest;
        SkConstraint c;
        if (e.type == SkEntity::Line) {
            c.type = SkConstraint::PointOn;
            c.e = {id};
            for (int p : {q2, e.p[1]}) {
                c.p = {p};
                addConstraint(c);
            }
        } else {
            c.type = SkConstraint::Equal;
            c.e = {id, n};
            addConstraint(c);
        }
    } else if (lo) ents[id].p[B] = cutPoint(*lo);
    else ents[id].p[A] = cutPoint(*hi);
    // Bütün boyu veren ölçü / eşitlik / orta nokta artık geçersiz
    cons.erase(std::remove_if(cons.begin(), cons.end(), [&](const SkConstraint &c) {
        const bool has = std::find(c.e.begin(), c.e.end(), id) != c.e.end();
        if (!has) return false;
        return c.type == SkConstraint::Midpoint || (c.type == SkConstraint::Equal && e.type == SkEntity::Line);
    }), cons.end());
    prunePoints();
    solve();
    return true;
}

bool Sketch::extend(int id, QPointF pick, QString *why) {
    if (reserved(id) || !ents.count(id)) return false;
    const SkEntity e = ents.at(id);
    if (e.type != SkEntity::Line && e.type != SkEntity::Arc) {
        fail(why, "Yalnız çizgi ve yay uzatılır.");
        return false;
    }
    const size_t A = e.type == SkEntity::Line ? 0 : 1, B = A + 1;
    const bool atEnd = len(pick - at(e.p[B])) < len(pick - at(e.p[A]));
    const double full = e.type == SkEntity::Line ? 1 : arcSweep(e);
    double best = 1e300;
    QPointF q;
    int by = 0;
    for (const auto &o : ents) {
        if (o.first == id || reserved(o.first) || o.second.type == SkEntity::Text) continue;
        for (QPointF c : intersections(id, o.first, true)) {
            if (distanceTo(o.first, c) > 1e-5) continue;
            const double t = place(*this, e, c);
            double d;
            if (e.type == SkEntity::Line) d = atEnd ? t - 1 : -t;
            else d = atEnd ? t - full : 2 * PI - t;
            if (d > 1e-7 && d < best) {
                best = d;
                q = c;
                by = o.first;
            }
        }
    }
    if (!by) {
        fail(why, "Uzatınca değeceği bir çizgi yok.");
        return false;
    }
    int np = 0;
    for (int p : ents.at(by).p)
        if (len(at(p) - q) < 1e-6 && !(ents.at(by).type != SkEntity::Line && ents.at(by).type != SkEntity::Spline && p == ents.at(by).p[0])) np = p;
    if (!np) {
        np = addPoint(q);
        SkConstraint c;
        c.type = SkConstraint::PointOn;
        c.p = {np};
        c.e = {by};
        if (ents.at(by).type != SkEntity::Spline) addConstraint(c);
    }
    ents[id].p[atEnd ? B : A] = np;
    prunePoints();
    solve();
    return true;
}

bool Sketch::shareCorner(int e1, int e2, int &corner) const {
    auto endsOf = [&](int i) {
        const SkEntity &e = ents.at(i);
        return e.type == SkEntity::Line ? std::vector<int>{e.p[0], e.p[1]} : e.type == SkEntity::Arc ? std::vector<int>{e.p[1], e.p[2]} : std::vector<int>{};
    };
    for (int a : endsOf(e1))
        for (int b : endsOf(e2))
            if (a == b) {
                corner = a;
                return true;
            }
    return false;
}

bool Sketch::fillet(int e1, int e2, double r, QString *why) {
    int corner = -1;
    if (e1 == e2 || reserved(e1) || reserved(e2) || !ents.count(e1) || !ents.count(e2) || !shareCorner(e1, e2, corner)) {
        fail(why, "Köşe R için uç uca bağlı iki çizgi seçin.");
        return false;
    }
    const Sketch old = *this;
    const QPointF K = at(corner);
    auto offs = [&](int i) {
        const SkEntity &e = ents.at(i);
        std::vector<Curve> v;
        for (double s : {1.0, -1.0}) {
            Curve c;
            if (e.type == SkEntity::Line) {
                const QPointF a = at(e.p[0]), d = at(e.p[1]) - a, n = QPointF(-d.y(), d.x()) / len(d) * (r * s);
                c.a = a + n;
                c.b = a + d + n;
            } else {
                c.circ = true;
                c.c = at(e.p[0]);
                c.r = e.r + r * s;
                if (c.r < 1e-6) continue;
            }
            v.push_back(c);
        }
        return v;
    };
    auto touch = [&](int i, QPointF c) {  // merkezden eğriye değme noktası
        const SkEntity &e = ents.at(i);
        if (e.type == SkEntity::Line) {
            const QPointF a = at(e.p[0]), d = at(e.p[1]) - a;
            return a + d * (dot(c - a, d) / dot(d, d));
        }
        return polar(at(e.p[0]), e.r, angleOf(c - at(e.p[0])));
    };
    double best = 1e300;
    QPointF bc, b1, b2;
    for (const Curve &u : offs(e1))
        for (const Curve &v : offs(e2))
            for (QPointF c : meet(u, v)) {
                const QPointF t1 = touch(e1, c), t2 = touch(e2, c);
                if (distanceTo(e1, t1) > 1e-6 || distanceTo(e2, t2) > 1e-6) continue;
                if (len(t1 - t2) < 1e-6) continue;
                const double d = len(c - K);
                if (d < best) {
                    best = d;
                    bc = c;
                    b1 = t1;
                    b2 = t2;
                }
            }
    // Değme noktası çizginin öteki ucunu geçmemeli
    auto otherEnd = [&](int i) {
        const SkEntity &e = ents.at(i);
        const size_t A = e.type == SkEntity::Line ? 0 : 1;
        return at(e.p[A] == corner ? e.p[A + 1] : e.p[A]);
    };
    if (best > 1e299 || len(b1 - otherEnd(e1)) < 1e-6 || len(b2 - otherEnd(e2)) < 1e-6) {
        fail(why, "Bu radüs köşeye sığmıyor, daha küçük girin.");
        return false;
    }
    const int p1 = addPoint(b1), p2 = addPoint(b2), c = addPoint(bc);
    auto swapEnd = [&](int i, int np) {
        SkEntity &e = ents[i];
        for (size_t k = e.type == SkEntity::Line ? 0 : 1; k < e.p.size(); ++k)
            if (e.p[k] == corner) e.p[k] = np;
    };
    swapEnd(e1, p1);
    swapEnd(e2, p2);
    // Köşeye verilmiş ölçüler kaybolmasın: köşe, iki çizginin uzantısında duran nokta olarak kalır
    bool needed = false;
    for (const auto &k : cons) needed = needed || std::count(k.p.begin(), k.p.end(), corner);
    for (const auto &e : ents) needed = needed || std::count(e.second.p.begin(), e.second.p.end(), corner);
    if (needed && !reserved(corner) && ents.at(e1).type == SkEntity::Line && ents.at(e2).type == SkEntity::Line) {
        const int h1 = addLine(p1, corner, true), h2 = addLine(p2, corner, true);
        SkConstraint k;
        k.type = SkConstraint::Parallel;
        k.e = {e1, h1};
        addConstraint(k);
        k.e = {e2, h2};
        addConstraint(k);
    }
    const bool ccw = cross(b1 - bc, b2 - bc) > 0;
    const int arc = ccw ? addArc(c, p1, p2) : addArc(c, p2, p1);
    SkConstraint k;
    k.type = SkConstraint::Tangent;
    k.e = {e1, arc};
    addConstraint(k);
    k.e = {e2, arc};
    addConstraint(k);
    k = {};
    k.type = SkConstraint::Radius;
    k.e = {arc};
    k.value = r;
    const QPointF mid = (b1 + b2) / 2 - bc;
    k.label = bc - (len(mid) > 1e-9 ? mid / len(mid) : QPointF(1, 0)) * (r * 0.4);
    addConstraint(k);
    prunePoints();
    if (!solve()) {
        *this = old;
        fail(why, "Bu köşeye radüs verilemedi.");
        return false;
    }
    return true;
}

bool Sketch::chamfer(int e1, int e2, double d, QString *why) {
    int corner = -1;
    if (e1 == e2 || !ents.count(e1) || !ents.count(e2) || reserved(e1) || reserved(e2) || ents.at(e1).type != SkEntity::Line || ents.at(e2).type != SkEntity::Line ||
        !shareCorner(e1, e2, corner)) {
        fail(why, "Köşe pah için uç uca bağlı iki çizgi seçin.");
        return false;
    }
    if (length(e1) <= d + 1e-6 || length(e2) <= d + 1e-6) {
        fail(why, "Bu pah köşeye sığmıyor, daha küçük girin.");
        return false;
    }
    int np[2];
    int i = 0;
    for (int id : {e1, e2}) {
        SkEntity &e = ents[id];
        const size_t k = e.p[0] == corner ? 0 : 1;
        const QPointF K = at(corner), u = at(e.p[1 - k]) - K;
        np[i] = addPoint(K + u / len(u) * d);
        ents[id].p[k] = np[i++];
    }
    addLine(np[0], np[1]);
    prunePoints();
    solve();
    return true;
}

std::vector<int> Sketch::chain(int start) const {
    auto endsOf = [&](int i) -> std::pair<int, int> {
        const SkEntity &e = ents.at(i);
        if (e.type == SkEntity::Line) return {e.p[0], e.p[1]};
        if (e.type == SkEntity::Arc) return {e.p[1], e.p[2]};
        if (e.type == SkEntity::Spline) return {e.p.front(), e.p.back()};
        return {-1, -1};
    };
    std::vector<int> o{start};
    if (endsOf(start).first < 0) return o;
    for (int pass = 0; pass < 2; ++pass) {
        int p = pass == 0 ? endsOf(start).second : endsOf(start).first;
        for (;;) {
            int next = 0, n = 0;
            for (const auto &e : ents) {
                if (reserved(e.first) || e.second.construction || std::count(o.begin(), o.end(), e.first)) continue;
                const auto q = endsOf(e.first);
                if (q.first == p || q.second == p) {
                    next = e.first;
                    ++n;
                }
            }
            if (n != 1) break;  // uç ya da çatal
            if (pass == 0) o.push_back(next);
            else o.insert(o.begin(), next);
            const auto q = endsOf(next);
            p = q.first == p ? q.second : q.first;
        }
    }
    return o;
}

bool Sketch::offset(int ent, double d, QPointF sidePt, QString *why) {
    if (reserved(ent) || !ents.count(ent)) return false;
    if (d <= 0) return false;
    const std::vector<int> ch = chain(ent);
    for (int i : ch)
        if (ents.at(i).type == SkEntity::Spline || ents.at(i).type == SkEntity::Text) {
            fail(why, "Eğri ve yazıda ofset yok.");
            return false;
        }
    const Sketch old = *this;
    // Her parçanın gidiş yönü (zincir boyunca)
    auto ends = [&](int i) {
        const SkEntity &e = ents.at(i);
        return e.type == SkEntity::Line ? std::pair<int, int>{e.p[0], e.p[1]} : e.type == SkEntity::Arc ? std::pair<int, int>{e.p[1], e.p[2]} : std::pair<int, int>{-1, -1};
    };
    const size_t n = ch.size();
    std::vector<char> fwd(n, 1);
    if (n > 1) {
        const auto a = ends(ch[0]), b = ends(ch[1]);
        fwd[0] = a.second == b.first || a.second == b.second;
        if (n == 2 && (a.first == b.first || a.first == b.second)) fwd[0] = 1;
        int p = fwd[0] ? a.second : a.first;
        for (size_t i = 1; i < n; ++i) {
            const auto q = ends(ch[i]);
            fwd[i] = q.first == p;
            p = fwd[i] ? q.second : q.first;
        }
    }
    const bool closed = n > 1 && (fwd[0] ? ends(ch[0]).first : ends(ch[0]).second) == (fwd[n - 1] ? ends(ch[n - 1]).second : ends(ch[n - 1]).first);
    // Taraf: tıklanan yer zincirin solunda mı
    const auto idx = size_t(std::find(ch.begin(), ch.end(), ent) - ch.begin());
    double left;
    {
        const SkEntity &e = ents.at(ent);
        if (e.type == SkEntity::Line) left = System::side(at(e.p[0]), at(e.p[1]), sidePt) > 0 ? 1 : -1;
        else left = len(sidePt - at(e.p[0])) < e.r ? 1 : -1;  // yay saat yönünün tersi: içi solda
        if (!fwd[idx]) left = -left;
    }
    std::vector<Curve> cv(n);
    std::vector<int> sg(n);
    for (size_t i = 0; i < n; ++i) {
        const SkEntity &e = ents.at(ch[i]);
        const double l = fwd[i] ? left : -left;
        if (e.type == SkEntity::Line) {
            const QPointF a = at(e.p[0]), v = at(e.p[1]) - a, m = QPointF(-v.y(), v.x()) / len(v) * (d * l);
            cv[i].a = a + m;
            cv[i].b = a + v + m;
            sg[i] = l > 0 ? 1 : -1;
        } else {
            cv[i].circ = true;
            cv[i].c = at(e.p[0]);
            cv[i].r = e.r - d * l;
            sg[i] = l > 0 ? -1 : 1;
            if (cv[i].r < 1e-6) {
                fail(why, "Ofset yayın içine sığmıyor, daha küçük girin.");
                return false;
            }
        }
    }
    SkConstraint k;
    k.type = SkConstraint::Offset;
    k.value = d;
    if (n == 1 && ents.at(ch[0]).type == SkEntity::Circle) {
        const int c = addCircle(ents.at(ch[0]).p[0], cv[0].r);
        k.e = {ch[0], c};
        k.sgn = {sg[0]};
        k.label = polar(cv[0].c, (cv[0].r + ents.at(ch[0]).r) / 2, 0.6);
        addConstraint(k);
        return true;
    }
    // Birleşme noktaları
    auto endAt = [&](size_t i, bool last) {
        const SkEntity &e = ents.at(ch[i]);
        const auto q = ends(ch[i]);
        const QPointF p = at((last == bool(fwd[i])) ? q.second : q.first);
        if (e.type == SkEntity::Line) {
            const QPointF v = at(e.p[1]) - at(e.p[0]);
            return p + QPointF(-v.y(), v.x()) / len(v) * (d * sg[i]);
        }
        return polar(cv[i].c, cv[i].r, angleOf(p - cv[i].c));
    };
    std::vector<int> joint(n + 1, 0);
    for (size_t i = 0; i <= n; ++i) {
        if (closed && i == n) {
            joint[n] = joint[0];
            break;
        }
        const bool free = !closed && (i == 0 || i == n);
        if (free) {
            joint[i] = addPoint(i == 0 ? endAt(0, false) : endAt(n - 1, true));
            continue;
        }
        const size_t a = i == 0 ? n - 1 : i - 1, b = i;
        const QPointF ea = endAt(a, true), eb = endAt(b, false);
        if (len(ea - eb) < 1e-7) {
            joint[i] = addPoint(ea);
            continue;
        }
        const auto m = meet(cv[a], cv[b]);
        if (m.empty()) {
            *this = old;
            fail(why, "Ofset köşede birleşmiyor, daha küçük girin.");
            return false;
        }
        QPointF q = m[0];
        for (QPointF c : m)
            if (len(c - ea) + len(c - eb) < len(q - ea) + len(q - eb)) q = c;
        joint[i] = addPoint(q);
    }
    for (size_t i = 0; i < n; ++i) {
        const SkEntity e = ents.at(ch[i]);
        const int a = fwd[i] ? joint[i] : joint[i + 1], b = fwd[i] ? joint[i + 1] : joint[i];
        int id;
        if (e.type == SkEntity::Line) {
            id = addLine(a, b);
            // Yön dönmüşse parça kaybolmuş demektir
            if (dot(at(b) - at(a), at(e.p[1]) - at(e.p[0])) <= 0) {
                *this = old;
                fail(why, "Ofset çizgileri birbirine giriyor, daha küçük girin.");
                return false;
            }
        } else id = addArc(e.p[0], a, b);
        k.e.push_back(ch[i]);
        k.e.push_back(id);
        k.sgn.push_back(sg[i]);
    }
    const auto a = polyline(ch[idx]), b = polyline(k.e[idx * 2 + 1]);
    k.label = (a[a.size() / 2] + a[(a.size() - 1) / 2] + b[b.size() / 2] + b[(b.size() - 1) / 2]) / 4;
    addConstraint(k);
    if (error() > 1e-5 && !solve()) {
        *this = old;
        fail(why, "Ofset kurulamadı.");
        return false;
    }
    return true;
}

std::vector<int> Sketch::duplicate(const std::vector<int> &sel, std::map<int, int> *pm) {
    std::map<int, int> m;
    std::vector<int> o;
    for (int id : sel) {
        if (reserved(id) || !ents.count(id)) continue;
        SkEntity e = ents.at(id);
        for (int &p : e.p) {
            if (!m.count(p)) m[p] = addPoint(at(p));
            p = m[p];
        }
        const int n = newId();
        ents[n] = e;
        o.push_back(n);
    }
    if (pm) *pm = m;
    return o;
}

bool Sketch::mirror(const std::vector<int> &sel, int line, QString *why) {
    if (!ents.count(line) || ents.at(line).type != SkEntity::Line) {
        fail(why, "Ayna çizgisi olarak düz bir çizgi seçin.");
        return false;
    }
    std::vector<int> src;
    for (int id : sel)
        if (id != line && !reserved(id) && ents.count(id) && ents.at(id).type != SkEntity::Text) src.push_back(id);
    if (src.empty()) {
        fail(why, "Önce aynalanacak çizgileri seçin.");
        return false;
    }
    const QPointF a = at(ents.at(line).p[0]), v = at(ents.at(line).p[1]) - a, u = v / len(v);
    auto ref = [&](QPointF q) { const QPointF w = q - a; return a + u * (2 * dot(w, u)) - w; };
    SkConstraint k;
    k.type = SkConstraint::Symmetric;
    k.e = {line};
    std::map<int, int> m;
    for (int id : src) {
        SkEntity e = ents.at(id);
        for (int &p : e.p) {
            if (!m.count(p)) {
                const QPointF q = at(p), r = ref(q);
                if (len(r - q) < 1e-6) m[p] = p;  // ayna üstündeki nokta ortak
                else {
                    m[p] = addPoint(r);
                    k.p.push_back(p);
                    k.p.push_back(m[p]);
                }
            }
            p = m[p];
        }
        if (e.type == SkEntity::Arc) std::swap(e.p[1], e.p[2]);
        // Aynada kendi üstüne düşen çizgi yinelenmez
        if (e.p == ents.at(id).p || (e.type == SkEntity::Line && e.p[0] == ents.at(id).p[1] && e.p[1] == ents.at(id).p[0])) continue;
        const int n = newId();
        ents[n] = e;
        k.e.push_back(id);
        k.e.push_back(n);
    }
    if (!k.p.empty()) addConstraint(k);
    return true;
}

bool Sketch::pattern(const std::vector<int> &sel, int nx, int ny, double dx, double dy) {
    bool any = false;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            if (i == 0 && j == 0) continue;
            std::map<int, int> m;
            std::vector<int> src;
            for (int id : sel)
                if (!reserved(id) && ents.count(id)) src.push_back(id);
            const auto n = duplicate(src, &m);
            SkConstraint k;
            k.type = SkConstraint::Copy;
            k.value = i * dx;
            k.value2 = j * dy;
            for (const auto &p : m) {
                pts[p.second].x += k.value;
                pts[p.second].y += k.value2;
                k.p.push_back(p.first);
                k.p.push_back(p.second);
            }
            for (size_t q = 0; q < n.size(); ++q) {
                k.e.push_back(src[q]);
                k.e.push_back(n[q]);
            }
            if (!n.empty()) {
                addConstraint(k);
                any = true;
            }
        }
    return any;
}

bool Sketch::patternRound(const std::vector<int> &sel, int center, int n, double total) {
    if (n < 2 || !pts.count(center)) return false;
    const double step = std::abs(std::abs(total) - 360) < 1e-6 ? total / n : total / (n - 1);
    const QPointF c = at(center);
    std::vector<int> src;
    for (int id : sel)
        if (!reserved(id) && ents.count(id)) src.push_back(id);
    if (src.empty()) return false;
    for (int i = 1; i < n; ++i) {
        std::map<int, int> m;
        const auto nw = duplicate(src, &m);
        const double a = step * i * PI / 180;
        SkConstraint k;
        k.type = SkConstraint::Rotate;
        k.value = step * i;
        k.p = {center};
        for (const auto &p : m) {
            if (p.first == center) {  // merkez ortak kalır
                for (int e : nw) std::replace(ents[e].p.begin(), ents[e].p.end(), p.second, center);
                continue;
            }
            const QPointF u = at(p.first) - c;
            const QPointF q = c + QPointF(u.x() * std::cos(a) - u.y() * std::sin(a), u.x() * std::sin(a) + u.y() * std::cos(a));
            pts[p.second] = {q.x(), q.y()};
            k.p.push_back(p.first);
            k.p.push_back(p.second);
        }
        for (size_t q = 0; q < nw.size(); ++q) {
            k.e.push_back(src[q]);
            k.e.push_back(nw[q]);
            if (ents[nw[q]].type == SkEntity::Text) ents[nw[q]].angle += step * i;
        }
        addConstraint(k);
    }
    prunePoints();
    return true;
}

void Sketch::transform(const std::vector<int> &sel, QPointF mv, double rot, double scale, QPointF about) {
    std::set<int> P;
    for (int id : sel) {
        if (reserved(id) || !ents.count(id)) continue;
        SkEntity &e = ents[id];
        e.r *= scale;
        if (e.type == SkEntity::Text) {
            e.height *= scale;
            e.angle += rot;
        }
        P.insert(e.p.begin(), e.p.end());
    }
    const double a = rot * PI / 180;
    for (int p : P) {
        if (reserved(p)) continue;
        const QPointF u = (at(p) - about) * scale;
        const QPointF q = about + mv + QPointF(u.x() * std::cos(a) - u.y() * std::sin(a), u.x() * std::sin(a) + u.y() * std::cos(a));
        pts[p] = {q.x(), q.y()};
    }
    // Dönen / ölçeklenen çizimde artık tutmayan bağlar bırakılır (taşımada yalnız dışarıya bağlı olanlar tutmaz)
    std::vector<SkConstraint> keep;
    for (const SkConstraint &c : cons) {
        Sketch t = *this;
        t.cons = {c};
        if (t.error() < 1e-5) keep.push_back(c);
        else if (c.isDimension() && std::abs(scale - 1) > 1e-9) {
            SkConstraint k = c;
            k.value = c.type == SkConstraint::Offset ? c.value * scale : measure(c);
            t.cons = {k};
            if (t.error() < 1e-5) keep.push_back(k);
        }
    }
    cons = keep;
}

// ============================================================================================
// Kayıt
// ============================================================================================
QJsonObject Sketch::toJson() const {
    auto ints = [](const std::vector<int> &v) { QJsonArray a; for (int i : v) a.append(i); return a; };
    QJsonArray P, E, C;
    for (const auto &p : pts)
        if (!reserved(p.first)) P.append(QJsonArray{p.first, p.second.x, p.second.y});
    for (const auto &e : ents) {
        if (reserved(e.first)) continue;
        QJsonObject o{{QStringLiteral("id"), e.first}, {QStringLiteral("t"), int(e.second.type)}, {QStringLiteral("p"), ints(e.second.p)}};
        if (e.second.r > 0) o[QStringLiteral("r")] = e.second.r;
        if (e.second.construction) o[QStringLiteral("c")] = true;
        if (e.second.type == SkEntity::Text) {
            o[QStringLiteral("text")] = e.second.text;
            o[QStringLiteral("font")] = e.second.font;
            o[QStringLiteral("h")] = e.second.height;
            o[QStringLiteral("a")] = e.second.angle;
        }
        E.append(o);
    }
    for (const auto &c : cons) {
        QJsonObject o{{QStringLiteral("id"), c.id}, {QStringLiteral("t"), int(c.type)}};
        if (!c.p.empty()) o[QStringLiteral("p")] = ints(c.p);
        if (!c.e.empty()) o[QStringLiteral("e")] = ints(c.e);
        if (!c.sgn.empty()) o[QStringLiteral("s")] = ints(c.sgn);
        if (c.value != 0) o[QStringLiteral("v")] = c.value;
        if (c.value2 != 0) o[QStringLiteral("w")] = c.value2;
        if (c.isDimension()) {
            o[QStringLiteral("n")] = c.name;
            o[QStringLiteral("l")] = QJsonArray{c.label.x(), c.label.y()};
        }
        C.append(o);
    }
    return {{QStringLiteral("next"), m_next}, {QStringLiteral("points"), P}, {QStringLiteral("entities"), E}, {QStringLiteral("constraints"), C}};
}

Sketch Sketch::fromJson(const QJsonObject &o) {
    Sketch s;
    auto ints = [](const QJsonValue &v) { std::vector<int> r; for (const auto &i : v.toArray()) r.push_back(i.toInt()); return r; };
    for (const auto &v : o[QStringLiteral("points")].toArray()) {
        const QJsonArray a = v.toArray();
        s.pts[a[0].toInt()] = {a[1].toDouble(), a[2].toDouble()};
    }
    for (const auto &v : o[QStringLiteral("entities")].toArray()) {
        const QJsonObject j = v.toObject();
        SkEntity e;
        e.type = SkEntity::Type(std::clamp(j[QStringLiteral("t")].toInt(), 0, int(SkEntity::Text)));
        e.p = ints(j[QStringLiteral("p")]);
        e.r = j[QStringLiteral("r")].toDouble();
        e.construction = j[QStringLiteral("c")].toBool();
        e.text = j[QStringLiteral("text")].toString();
        e.font = j[QStringLiteral("font")].toString();
        e.height = j[QStringLiteral("h")].toDouble(10);
        e.angle = j[QStringLiteral("a")].toDouble();
        const size_t need = e.type == SkEntity::Line || e.type == SkEntity::Spline ? 2 : e.type == SkEntity::Arc ? 3 : 1;
        // Bozuk dosyada eksik noktalı çizgi atlanır
        if (e.p.size() < need || !std::all_of(e.p.begin(), e.p.end(), [&](int p) { return s.pts.count(p) > 0; })) continue;
        s.ents[j[QStringLiteral("id")].toInt()] = e;
    }
    for (const auto &v : o[QStringLiteral("constraints")].toArray()) {
        const QJsonObject j = v.toObject();
        SkConstraint c;
        c.id = j[QStringLiteral("id")].toInt();
        c.type = SkConstraint::Type(std::clamp(j[QStringLiteral("t")].toInt(), 0, int(SkConstraint::Angle)));
        c.p = ints(j[QStringLiteral("p")]);
        c.e = ints(j[QStringLiteral("e")]);
        c.sgn = ints(j[QStringLiteral("s")]);
        c.value = j[QStringLiteral("v")].toDouble();
        c.value2 = j[QStringLiteral("w")].toDouble();
        c.name = j[QStringLiteral("n")].toString();
        const QJsonArray l = j[QStringLiteral("l")].toArray();
        if (l.size() == 2) c.label = {l[0].toDouble(), l[1].toDouble()};
        if (!std::all_of(c.p.begin(), c.p.end(), [&](int p) { return s.pts.count(p) > 0; }) ||
            !std::all_of(c.e.begin(), c.e.end(), [&](int e) { return s.ents.count(e) > 0; })) continue;
        s.cons.push_back(c);
    }
    s.m_next = std::max(int(kFirstId), o[QStringLiteral("next")].toInt());
    for (const auto &p : s.pts) s.m_next = std::max(s.m_next, p.first + 1);
    for (const auto &e : s.ents) s.m_next = std::max(s.m_next, e.first + 1);
    for (const auto &c : s.cons) s.m_next = std::max(s.m_next, c.id + 1);
    return s;
}

// ============================================================================================
// Hesap: + - * / ve parantez
// ============================================================================================
bool evalExpression(const QString &text, double &out) {
    QString t = text;
    t.remove(QLatin1Char(' '));
    t.replace(QLatin1Char(','), QLatin1Char('.'));
    t.remove(QStringLiteral("mm"));
    t.remove(QChar(0xB0));
    t.remove(QChar(0xD8));
    if (t.startsWith(QLatin1Char('='))) t.remove(0, 1);
    int i = 0;
    bool ok = !t.isEmpty();
    std::function<double()> sum, prod, atom;
    atom = [&]() -> double {
        if (i >= t.size()) { ok = false; return 0; }
        if (t[i] == QLatin1Char('-')) { ++i; return -atom(); }
        if (t[i] == QLatin1Char('+')) { ++i; return atom(); }
        if (t[i] == QLatin1Char('(')) {
            ++i;
            const double v = sum();
            if (i < t.size() && t[i] == QLatin1Char(')')) ++i;
            else ok = false;
            return v;
        }
        const int s = i;
        while (i < t.size() && (t[i].isDigit() || t[i] == QLatin1Char('.'))) ++i;
        bool k = false;
        const double v = t.mid(s, i - s).toDouble(&k);
        ok = ok && k;
        return v;
    };
    prod = [&]() -> double {
        double v = atom();
        while (ok && i < t.size() && (t[i] == QLatin1Char('*') || t[i] == QLatin1Char('/'))) {
            const bool mul = t[i++] == QLatin1Char('*');
            const double w = atom();
            if (!mul && w == 0) ok = false;
            v = mul ? v * w : v / (w == 0 ? 1 : w);
        }
        return v;
    };
    sum = [&]() -> double {
        double v = prod();
        while (ok && i < t.size() && (t[i] == QLatin1Char('+') || t[i] == QLatin1Char('-'))) {
            const bool plus = t[i++] == QLatin1Char('+');
            const double w = prod();
            v = plus ? v + w : v - w;
        }
        return v;
    };
    const double v = sum();
    if (!ok || i != t.size() || !std::isfinite(v)) return false;
    out = v;
    return true;
}
