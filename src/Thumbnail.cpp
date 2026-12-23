#include "Thumbnail.h"
#include "WireEdm.h"
#include "CadImport.h"
#include "Lathe3D.h"
#include "LatheProject.h"
#include "ProjectIO.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr int kSuper = 4;  // kenar yumuşatma: bu kat büyük çizilip küçültülür

struct Seg {
    QVector3D a, b;
    QRgb color;
};

struct Scene {
    Mesh mesh;
    std::vector<Seg> segs;
    QVector3D right{1, 0, 0}, up{0, 0, 1}, toEye{0, -1, 0};
    bool pathsOnTop = false;  // yollar parçanın arkasında da görünsün (tornada kesit düzlemi)
};

void setView(Scene &s, double azimuth, double elevation) {
    const double a = azimuth * kPi / 180, e = elevation * kPi / 180;
    s.toEye = QVector3D(float(std::cos(e) * std::cos(a)), float(std::cos(e) * std::sin(a)), float(std::sin(e)));
    s.right = QVector3D(float(-std::sin(a)), float(std::cos(a)), 0);
    s.up = QVector3D::crossProduct(s.toEye, s.right).normalized();
}

QRgb opColor(size_t i) {
    static const QRgb c[] = {qRgb(238, 108, 20), qRgb(22, 148, 72), qRgb(214, 40, 90), qRgb(140, 60, 200), qRgb(0, 140, 170), qRgb(200, 150, 0)};
    return c[i % (sizeof c / sizeof c[0])];
}

QImage render(const Scene &sc, int size, const Bounds *include = nullptr, std::function<QPointF(const QVector3D &)> *map = nullptr) {
    if (sc.mesh.empty()) return {};
    const int N = size * kSuper;
    auto view = [&](const QVector3D &p) {
        return QVector3D(QVector3D::dotProduct(p, sc.right), QVector3D::dotProduct(p, sc.up), QVector3D::dotProduct(p, sc.toEye));
    };
    // Sığdırma parçaya göre: uzak yaklaşma hareketleri parçayı küçültmesin
    Bounds b;
    for (const Triangle &t : sc.mesh.triangles)
        for (const QVector3D &v : t.v) b.expand(view(v));
    if (include && include->valid)
        for (int i = 0; i < 8; ++i)
            b.expand(view({(i & 1) ? include->max.x() : include->min.x(), (i & 2) ? include->max.y() : include->min.y(), (i & 4) ? include->max.z() : include->min.z()}));
    const float span = std::max({b.size().x(), b.size().y(), 1e-3f});
    const float k = 0.90f * float(N) / span, cx = b.center().x(), cy = b.center().y();
    auto toPx = [&](const QVector3D &p) {
        const QVector3D v = view(p);
        return QVector3D((v.x() - cx) * k + N * 0.5f, N * 0.5f - (v.y() - cy) * k, v.z() * k);
    };
    if (map)
        *map = [right = sc.right, up = sc.up, k, cx, cy, N](const QVector3D &p) {
            return QPointF((QVector3D::dotProduct(p, right) - cx) * k + N * 0.5f, N * 0.5f - (QVector3D::dotProduct(p, up) - cy) * k) / kSuper;
        };

    QImage img(N, N, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    std::vector<float> depth(size_t(N) * size_t(N), -std::numeric_limits<float>::infinity());
    std::vector<QVector3D> normals(depth.size());
    auto *px = reinterpret_cast<QRgb *>(img.bits());

    const bool byDepth = include && sc.toEye.z() > 0.99f;
    const float zTop = b.max.z() * k, zSpan = std::max(1e-3f, b.size().z() * k);
    const QVector3D light = (sc.toEye * 0.75f + sc.up * 0.55f - sc.right * 0.35f).normalized();
    for (const Triangle &t : sc.mesh.triangles) {
        const QVector3D p0 = toPx(t.v[0]), p1 = toPx(t.v[1]), p2 = toPx(t.v[2]);
        const float area = (p1.x() - p0.x()) * (p2.y() - p0.y()) - (p1.y() - p0.y()) * (p2.x() - p0.x());
        if (std::fabs(area) < 1e-6f) continue;
        QVector3D n = t.normal;
        if (QVector3D::dotProduct(n, sc.toEye) < 0) n = -n;
        const float d = 0.42f + 0.58f * std::max(0.f, QVector3D::dotProduct(n, light));
        const QRgb col = qRgb(int(178 * d), int(200 * d), int(228 * d));
        const int x0 = std::max(0, int(std::floor(std::min({p0.x(), p1.x(), p2.x()})))), x1 = std::min(N - 1, int(std::ceil(std::max({p0.x(), p1.x(), p2.x()}))));
        const int y0 = std::max(0, int(std::floor(std::min({p0.y(), p1.y(), p2.y()})))), y1 = std::min(N - 1, int(std::ceil(std::max({p0.y(), p1.y(), p2.y()}))));
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const float fx = x + 0.5f, fy = y + 0.5f;
                const float w0 = ((p1.x() - fx) * (p2.y() - fy) - (p1.y() - fy) * (p2.x() - fx)) / area;
                const float w1 = ((p2.x() - fx) * (p0.y() - fy) - (p2.y() - fy) * (p0.x() - fx)) / area;
                const float w2 = 1 - w0 - w1;
                if (w0 < -1e-4f || w1 < -1e-4f || w2 < -1e-4f) continue;
                const float z = w0 * p0.z() + w1 * p1.z() + w2 * p2.z();
                const size_t i = size_t(y) * size_t(N) + size_t(x);
                if (z <= depth[i]) continue;
                depth[i] = z;
                normals[i] = n;
                if (byDepth) {  // üstten bakışta cep ve basamaklar derinliğe göre koyulaşır
                    const float g = 1.f - 0.42f * std::clamp((zTop - z) / zSpan, 0.f, 1.f);
                    px[i] = qRgb(int(qRed(col) * g), int(qGreen(col) * g), int(qBlue(col) * g));
                } else {
                    px[i] = col;
                }
            }
    }

    // Kenar çizgileri: siluet, derinlik atlaması veya keskin normal değişimi
    const QRgb edge = qRgb(38, 52, 74);
    const int r = std::max(1, kSuper / 2);
    std::vector<char> isEdge(depth.size(), 0);
    for (int y = r; y < N - r; ++y)
        for (int x = r; x < N - r; ++x) {
            const size_t i = size_t(y) * size_t(N) + size_t(x);
            if (std::isinf(depth[i])) continue;
            for (const size_t j : {i + size_t(r), i - size_t(r), i + size_t(r) * size_t(N), i - size_t(r) * size_t(N)}) {
                if (std::isinf(depth[j]) || depth[i] - depth[j] > float(N) * 0.02f ||
                    QVector3D::dotProduct(normals[i], normals[j]) < 0.80f) {
                    isEdge[i] = 1;
                    break;
                }
            }
        }
    for (size_t i = 0; i < isEdge.size(); ++i)
        if (isEdge[i]) px[i] = edge;

    // Takım yolları: derinlik sınamasıyla (parçanın arkasında kalan görünmez)
    // Sık yollar parçayı örtmesin diye yarı saydam: aynı noktadan kaç kez geçilirse geçilsin bir kez boyanır
    std::vector<QRgb> paths(depth.size(), 0);
    const float half = std::max(1.f, float(kSuper) * std::max(1.f, size / 160.f) * 0.5f);
    const float bias = float(N) * 0.012f;
    for (const Seg &s : sc.segs) {
        const QVector3D a = toPx(s.a), c = toPx(s.b);
        const int steps = std::clamp(int(std::max(std::fabs(c.x() - a.x()), std::fabs(c.y() - a.y()))) + 1, 1, 4 * N);
        for (int q = 0; q <= steps; ++q) {
            const QVector3D p = a + (c - a) * (float(q) / steps);
            for (int y = int(std::floor(p.y() - half)); y < int(std::ceil(p.y() + half)); ++y)
                for (int x = int(std::floor(p.x() - half)); x < int(std::ceil(p.x() + half)); ++x) {
                    if (x < 0 || y < 0 || x >= N || y >= N) continue;
                    const size_t i = size_t(y) * size_t(N) + size_t(x);
                    if (sc.pathsOnTop || p.z() + bias >= depth[i]) paths[i] = s.color;
                }
        }
    }
    for (size_t i = 0; i < paths.size(); ++i) {
        if (!paths[i]) continue;
        if (qAlpha(px[i]) == 0) { px[i] = paths[i]; continue; }
        auto mix = [](int over, int under) { return (over * 68 + under * 32) / 100; };
        px[i] = qRgb(mix(qRed(paths[i]), qRed(px[i])), mix(qGreen(paths[i]), qGreen(px[i])), mix(qBlue(paths[i]), qBlue(px[i])));
    }
    return img.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QImage renderDrawing(const Drawing2D &d, int size) {
    QPointF mn, mx;
    if (!d.bounds(mn, mx)) return {};
    const double span = std::max({mx.x() - mn.x(), mx.y() - mn.y(), 1e-6});
    const double k = 0.88 * size / span;
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    auto T = [&](const QPointF &q) {
        return QPointF((q.x() - (mn.x() + mx.x()) / 2) * k + size / 2.0, size / 2.0 - (q.y() - (mn.y() + mx.y()) / 2) * k);
    };
    QPainterPath closed, open;
    for (const Polyline2D &pl : d.items) {
        if (pl.pts.size() < 2) continue;
        QPainterPath &dst = pl.closed ? closed : open;
        dst.moveTo(T(pl.pts[0]));
        for (size_t i = 1; i < pl.pts.size(); ++i) dst.lineTo(T(pl.pts[i]));
        if (pl.closed) dst.closeSubpath();
    }
    const QPen pen(QColor(24, 84, 170), std::max(1.0, size / 90.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(QColor(178, 200, 228, 150));  // tek-çift kuralı: delikler boş kalır
    p.drawPath(closed);
    p.setBrush(Qt::NoBrush);
    p.drawPath(open);
    return img;
}

bool millScene(const QString &path, Scene &s, Drawing2D &drawing, QString *error) {
    ProjectData d;
    if (!loadProject(path, d, error)) return false;
    drawing = d.drawing;
    s.mesh = std::move(d.mesh);
    setView(s, -60, 38);
    for (size_t oi = 0; oi < d.ops.size(); ++oi) {
        const Toolpath &tp = d.ops[oi].path;
        for (size_t i = 1; i < tp.moves.size(); ++i)
            if (tp.moves[i].type != Move::Rapid)
                s.segs.push_back({partPoint(tp.moves[i - 1], tp.aY, tp.aZ), partPoint(tp.moves[i], tp.aY, tp.aZ), opColor(oi)});
        for (const DrillCycle &c : tp.cycles)
            for (const QPointF &h : c.holes)
                s.segs.push_back({QVector3D(float(h.x()), float(h.y()), float(c.topZ + c.rPlane)), QVector3D(float(h.x()), float(h.y()), float(c.depthZ)), opColor(oi)});
    }
    return true;
}

bool latheScene(const QString &path, Scene &s, QString *error) {
    lathe::ProjectFile pf;
    if (!lathe::loadProjectFile(path, pf, error)) return false;
    lathe::Job job;
    job.fromJson(pf.state);
    if (job.source == 1) {
        Drawing2D dr;
        for (const QJsonValue &v : pf.state.value("drawing").toArray()) {
            Polyline2D pl;
            pl.closed = v.toObject().value("closed").toBool();
            const QJsonArray pts = v.toObject().value("pts").toArray();
            for (int i = 0; i + 1 < pts.size(); i += 2) pl.pts.emplace_back(pts[i].toDouble(), pts[i + 1].toDouble());
            dr.items.push_back(pl);
        }
        if (!lathe::extractProfile2D(dr, job.setup, job.profile, error)) return false;
        s.mesh = lathe::revolvedToWorld(lathe::revolve(job.profile.outer, job.profile.inner, 96));
    } else {
        if (job.setup.hasRotation()) pf.mesh.transform(job.setup.rotation());
        if (!lathe::extractProfile(pf.mesh, job.setup, job.profile, error)) return false;
        s.mesh = lathe::modelToWorld(pf.mesh, job.profile);
    }
    setView(s, -62, 24);
    s.pathsOnTop = true;
    auto P = [](const lathe::Move &m) {
        const double c = m.c * kPi / 180;
        return lathe::latheToWorld(m.z, m.r * std::cos(c), m.r * std::sin(c));
    };
    for (size_t oi = 0; oi < pf.ops.size(); ++oi) {
        const auto &mv = pf.ops[oi].moves;
        for (size_t i = 1; i < mv.size(); ++i)
            if (mv[i].type != lathe::Move::Rapid) s.segs.push_back({P(mv[i - 1]), P(mv[i]), opColor(oi)});
    }
    return true;
}
}  // namespace

QImage thumb::forFile(const QString &path, int size, QString *error) {
    const QString suf = QFileInfo(path).suffix().toLower();
    Scene s;
    if (suf == QLatin1String("fcam")) {
        Drawing2D dr;
        if (!millScene(path, s, dr, error)) return {};
        return s.mesh.empty() ? renderDrawing(dr, size) : render(s, size);
    }
    if (suf == QLatin1String("tcam")) return latheScene(path, s, error) ? render(s, size) : QImage();
    if (suf == QLatin1String("telcam")) {
        wire::ProjectFile pf;
        return wire::loadProjectFile(path, pf, error) ? renderDrawing(pf.drawing, size) : QImage();
    }
    if (suf == QLatin1String("dxf")) {
        Drawing2D dr;
        return dr.loadDxf(path, error) ? renderDrawing(dr, size) : QImage();
    }
    setView(s, -60, 34);
    if (suf == QLatin1String("stl")) return s.mesh.loadStl(path, error) ? render(s, size) : QImage();
    if (cadimport::isCadFile(path)) return cadimport::load(path, s.mesh, 0.1, error) ? render(s, size) : QImage();
    return {};
}

thumb::Picture thumb::part(const Mesh &mesh, const Bounds &include, double azimuth, double elevation, int size) {
    Picture p;
    Scene s;
    s.mesh = mesh;
    setView(s, azimuth, elevation);
    p.image = render(s, size, &include, &p.map);
    return p;
}

int thumb::runCommand(const QString &in, const QString &out, int size) {
    try {
        size = std::clamp(size, 16, 1024);
        const QImage img = forFile(in, size);
        if (img.isNull()) return 1;
        if (out.endsWith(QLatin1String(".png"), Qt::CaseInsensitive)) return img.save(out, "PNG") ? 0 : 1;
        // Masaüstünde duvar kağıdı koyu olabilir: açık renkli kart üzerine
        QImage card(size, size, QImage::Format_ARGB32_Premultiplied);
        card.fill(Qt::transparent);
        QPainter p(&card);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(244, 246, 249));
        p.drawRoundedRect(QRectF(0, 0, size, size), size * 0.04, size * 0.04);
        p.drawImage(0, 0, img);
        p.end();
        QFile f(out);
        if (!f.open(QIODevice::WriteOnly)) return 1;
        const quint32 wh[2] = {quint32(size), quint32(size)};
        const qint64 bytes = qint64(size) * size * 4;
        const bool ok = f.write("FCTH", 4) == 4 && f.write(reinterpret_cast<const char *>(wh), 8) == 8 &&
                        f.write(reinterpret_cast<const char *>(card.constBits()), bytes) == bytes;
        return ok ? 0 : 1;
    } catch (const std::exception &) {
        return 1;  // bozuk dosya
    }
}
