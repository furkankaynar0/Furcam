#include "Geometry2D.h"

#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <algorithm>
#include <cmath>

namespace {
constexpr double kPi = 3.14159265358979323846;

double dist(QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()); }
}  // namespace

double Polyline2D::length() const {
    double L = 0;
    for (size_t i = 1; i < pts.size(); ++i) L += dist(pts[i - 1], pts[i]);
    if (closed && pts.size() > 2) L += dist(pts.back(), pts.front());
    return L;
}

double Polyline2D::signedArea() const {
    double a = 0;
    const size_t n = pts.size();
    for (size_t i = 0; i < n; ++i) {
        const QPointF &p = pts[i], &q = pts[(i + 1) % n];
        a += p.x() * q.y() - q.x() * p.y();
    }
    return a * 0.5;
}

void Polyline2D::bounds(QPointF &mn, QPointF &mx) const {
    mn = mx = pts.empty() ? QPointF() : pts.front();
    for (const auto &p : pts) {
        mn.setX(std::min(mn.x(), p.x()));
        mn.setY(std::min(mn.y(), p.y()));
        mx.setX(std::max(mx.x(), p.x()));
        mx.setY(std::max(mx.y(), p.y()));
    }
}

QString Polyline2D::describe() const {
    if (isCircle)
        return QStringLiteral("Daire Ø%1  (X%2 Y%3)").arg(diameter, 0, 'f', 2).arg(center.x(), 0, 'f', 2).arg(center.y(), 0, 'f', 2);
    QPointF mn, mx;
    bounds(mn, mx);
    return QStringLiteral("%1 kontur %2 × %3 mm")
        .arg(closed ? QStringLiteral("Kapalı") : QStringLiteral("Açık"))
        .arg(mx.x() - mn.x(), 0, 'f', 2)
        .arg(mx.y() - mn.y(), 0, 'f', 2);
}

bool Drawing2D::bounds(QPointF &mn, QPointF &mx) const {
    bool first = true;
    for (const auto &it : items) {
        QPointF a, b;
        it.bounds(a, b);
        if (first) {
            mn = a;
            mx = b;
            first = false;
        } else {
            mn.setX(std::min(mn.x(), a.x()));
            mn.setY(std::min(mn.y(), a.y()));
            mx.setX(std::max(mx.x(), b.x()));
            mx.setY(std::max(mx.y(), b.y()));
        }
    }
    return !first;
}

void appendArc(std::vector<QPointF> &out, QPointF c, double r, double a0, double a1, bool ccw, double chordTol) {
    double sweep = a1 - a0;
    if (ccw) {
        while (sweep <= 0) sweep += 2 * kPi;
    } else {
        while (sweep >= 0) sweep -= 2 * kPi;
    }
    const double tol = std::min(std::max(chordTol, 1e-4), r * 0.5);
    const double maxStep = 2.0 * std::acos(std::max(-1.0, 1.0 - tol / std::max(r, 1e-9)));
    const int n = std::max(2, static_cast<int>(std::ceil(std::abs(sweep) / std::max(maxStep, 1e-3))));
    for (int i = 0; i <= n; ++i) {
        const double a = a0 + sweep * i / n;
        out.emplace_back(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
    }
}

namespace {

struct Seg {
    std::vector<QPointF> pts;  // açık zincir parçası
};

// LWPOLYLINE köşelerini bulge değerleriyle noktalara çevir
std::vector<QPointF> bulgePolyline(const std::vector<QPointF> &v, const std::vector<double> &bulge, bool closed, double tol) {
    std::vector<QPointF> out;
    const size_t n = v.size();
    if (n == 0) return out;
    out.push_back(v[0]);
    const size_t segs = closed ? n : n - 1;
    for (size_t i = 0; i < segs; ++i) {
        const QPointF p0 = v[i], p1 = v[(i + 1) % n];
        const double b = i < bulge.size() ? bulge[i] : 0.0;
        if (std::abs(b) < 1e-9) {
            out.push_back(p1);
            continue;
        }
        const double theta = 4.0 * std::atan(b);  // içerilen açı
        const double chord = dist(p0, p1);
        const double r = chord / (2.0 * std::sin(std::abs(theta) / 2.0));
        const QPointF mid = (p0 + p1) / 2.0;
        const double h = std::sqrt(std::max(0.0, r * r - chord * chord / 4.0));
        QPointF dir = (p1 - p0) / chord;
        QPointF nrm(-dir.y(), dir.x());
        // bulge > 0: ccw yay, merkez kirişin solunda (|theta|<pi) veya sağında
        const double side = (b > 0) == (std::abs(theta) < kPi) ? 1.0 : -1.0;
        const QPointF c = mid + nrm * (h * side);
        const double a0 = std::atan2(p0.y() - c.y(), p0.x() - c.x());
        const double a1 = std::atan2(p1.y() - c.y(), p1.x() - c.x());
        std::vector<QPointF> arc;
        appendArc(arc, c, r, a0, a1, b > 0, tol);
        out.insert(out.end(), arc.begin() + 1, arc.end());
    }
    if (closed && out.size() > 1 && dist(out.front(), out.back()) < 1e-9) out.pop_back();
    return out;
}

// Uçları değen açık parçaları zincirle
std::vector<Polyline2D> chainSegments(std::vector<Seg> segs, double tol) {
    std::vector<Polyline2D> result;
    std::vector<bool> used(segs.size(), false);
    for (size_t i = 0; i < segs.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        std::vector<QPointF> chain = segs[i].pts;
        bool grew = true;
        while (grew) {
            grew = false;
            for (size_t j = 0; j < segs.size(); ++j) {
                if (used[j]) continue;
                auto &s = segs[j].pts;
                if (dist(chain.back(), s.front()) < tol) {
                    chain.insert(chain.end(), s.begin() + 1, s.end());
                } else if (dist(chain.back(), s.back()) < tol) {
                    chain.insert(chain.end(), s.rbegin() + 1, s.rend());
                } else if (dist(chain.front(), s.back()) < tol) {
                    chain.insert(chain.begin(), s.begin(), s.end() - 1);
                } else if (dist(chain.front(), s.front()) < tol) {
                    chain.insert(chain.begin(), s.rbegin(), s.rend() - 1);
                } else {
                    continue;
                }
                used[j] = true;
                grew = true;
            }
        }
        Polyline2D pl;
        pl.closed = chain.size() > 2 && dist(chain.front(), chain.back()) < tol;
        if (pl.closed) chain.pop_back();
        pl.pts = std::move(chain);
        result.push_back(std::move(pl));
    }
    return result;
}

}  // namespace

bool Drawing2D::loadDxf(const QString &path, QString *error, double tol) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("DXF dosyası açılamadı: %1").arg(path);
        return false;
    }
    // Grup kodu / değer çiftleri
    std::vector<std::pair<int, QString>> pairs;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString code = in.readLine().trimmed();
        if (in.atEnd()) break;
        const QString val = in.readLine().trimmed();
        bool ok = false;
        const int c = code.toInt(&ok);
        if (!ok) {
            if (error) *error = QStringLiteral("DXF biçimi okunamadı (yalnızca ASCII DXF desteklenir).");
            return false;
        }
        pairs.emplace_back(c, val);
    }

    items.clear();
    name = QFileInfo(path).completeBaseName();
    std::vector<Seg> segs;

    bool inEntities = false;
    size_t i = 0;
    auto num = [&](size_t k) { return pairs[k].second.toDouble(); };
    while (i < pairs.size()) {
        const auto &[code, val] = pairs[i];
        if (code == 2 && val == QLatin1String("ENTITIES")) inEntities = true;
        if (code == 0 && val == QLatin1String("ENDSEC")) inEntities = false;
        if (!inEntities || code != 0) {
            ++i;
            continue;
        }
        const QString type = val;
        size_t j = i + 1;
        // Bu varlığın grup kodlarını topla (bir sonraki 0 koduna kadar)
        auto collectEnd = [&]() {
            size_t k = j;
            while (k < pairs.size() && pairs[k].first != 0) ++k;
            return k;
        };
        if (type == QLatin1String("LINE")) {
            const size_t e = collectEnd();
            double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            for (size_t k = j; k < e; ++k) {
                switch (pairs[k].first) {
                case 10: x1 = num(k); break;
                case 20: y1 = num(k); break;
                case 11: x2 = num(k); break;
                case 21: y2 = num(k); break;
                }
            }
            segs.push_back({{QPointF(x1, y1), QPointF(x2, y2)}});
            i = e;
        } else if (type == QLatin1String("ARC") || type == QLatin1String("CIRCLE")) {
            const size_t e = collectEnd();
            double cx = 0, cy = 0, r = 0, a0 = 0, a1 = 360;
            for (size_t k = j; k < e; ++k) {
                switch (pairs[k].first) {
                case 10: cx = num(k); break;
                case 20: cy = num(k); break;
                case 40: r = num(k); break;
                case 50: a0 = num(k); break;
                case 51: a1 = num(k); break;
                }
            }
            if (type == QLatin1String("CIRCLE")) {
                Polyline2D pl;
                appendArc(pl.pts, {cx, cy}, r, 0, 2 * kPi, true, tol);
                pl.pts.pop_back();
                pl.closed = true;
                pl.isCircle = true;
                pl.center = {cx, cy};
                pl.diameter = 2 * r;
                items.push_back(std::move(pl));
            } else {
                Seg s;
                appendArc(s.pts, {cx, cy}, r, a0 * kPi / 180.0, a1 * kPi / 180.0, true, tol);
                segs.push_back(std::move(s));
            }
            i = e;
        } else if (type == QLatin1String("LWPOLYLINE")) {
            const size_t e = collectEnd();
            std::vector<QPointF> v;
            std::vector<double> bulge;
            bool closed = false;
            for (size_t k = j; k < e; ++k) {
                switch (pairs[k].first) {
                case 70: closed = (pairs[k].second.toInt() & 1) != 0; break;
                case 10: v.emplace_back(num(k), 0); bulge.push_back(0); break;
                case 20: if (!v.empty()) v.back().setY(num(k)); break;
                case 42: if (!bulge.empty()) bulge.back() = num(k); break;
                }
            }
            auto pts = bulgePolyline(v, bulge, closed, tol);
            if (closed) {
                Polyline2D pl;
                pl.pts = std::move(pts);
                pl.closed = true;
                items.push_back(std::move(pl));
            } else if (pts.size() >= 2) {
                segs.push_back({std::move(pts)});
            }
            i = e;
        } else if (type == QLatin1String("POLYLINE")) {
            size_t e = collectEnd();
            bool closed = false;
            for (size_t k = j; k < e; ++k)
                if (pairs[k].first == 70) closed = (pairs[k].second.toInt() & 1) != 0;
            std::vector<QPointF> v;
            std::vector<double> bulge;
            size_t k = e;
            while (k < pairs.size() && pairs[k].first == 0 && pairs[k].second == QLatin1String("VERTEX")) {
                size_t m = k + 1;
                double x = 0, y = 0, b = 0;
                while (m < pairs.size() && pairs[m].first != 0) {
                    if (pairs[m].first == 10) x = num(m);
                    if (pairs[m].first == 20) y = num(m);
                    if (pairs[m].first == 42) b = num(m);
                    ++m;
                }
                v.emplace_back(x, y);
                bulge.push_back(b);
                k = m;
            }
            auto pts = bulgePolyline(v, bulge, closed, tol);
            if (closed) {
                Polyline2D pl;
                pl.pts = std::move(pts);
                pl.closed = true;
                items.push_back(std::move(pl));
            } else if (pts.size() >= 2) {
                segs.push_back({std::move(pts)});
            }
            i = k;
        } else {
            i = j;
        }
    }

    auto chained = chainSegments(std::move(segs), std::max(tol, 1e-3));
    items.insert(items.end(), chained.begin(), chained.end());
    if (items.empty()) {
        if (error) *error = QStringLiteral("DXF dosyasında desteklenen çizim bulunamadı (LINE, ARC, CIRCLE, POLYLINE).");
        return false;
    }
    return true;
}
