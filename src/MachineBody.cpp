#include "MachineBody.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtMath>
#include <cmath>

namespace machine {

namespace {
QVector3D vec(const QJsonValue &v) {
    const QJsonArray a = v.toArray();
    return a.size() == 3 ? QVector3D(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble())) : QVector3D();
}
QMatrix4x4 mat(const QJsonValue &v) {  // sütun sırasıyla 16 sayı
    const QJsonArray a = v.toArray();
    QMatrix4x4 m;
    if (a.size() == 16)
        for (int i = 0; i < 16; ++i) m(i % 4, i / 4) = float(a[i].toDouble());
    return m;
}
void readBase(BodyBase &b, const QJsonObject &o, const char *base) {
    b.group = o[QLatin1String("group")].toString();
    b.act = o[QLatin1String("act")].toString();
    b.cover = o[QLatin1String("cover")].toInt() != 0;
    b.panel = o[QLatin1String("panel")].toInt() != 0;
    b.slide = vec(o[QLatin1String("slide")]);
    b.open = vec(o[QLatin1String("open")]);
    b.base = mat(o[QLatin1String(base)]);
}
BodyView viewOf(const QVector3D &at, const QVector3D &dir, double distance) {
    return {at, dir.normalized(), distance * 0.2867};  // taslaktaki bakış açısı 32°
}

// 7 bitlik parçalarla yazılmış sayılar
struct Varint {
    const uchar *p, *end;
    quint32 next() {
        quint32 v = 0;
        for (int s = 0; p < end && s < 32; s += 7) {
            const uchar c = *p++;
            v |= quint32(c & 127) << s;
            if (!(c & 128)) break;
        }
        return v;
    }
    int delta() {
        const quint32 v = next();
        return v & 1 ? -int((v + 1) / 2) : int(v / 2);
    }
};

bool readMesh(Mesh &m, const QJsonObject &o, const std::vector<QVector3D> &pal, const uchar *data, qsizetype &at, qsizetype size) {
    const int nv = o[QLatin1String("nv")].toInt(), nt = o[QLatin1String("nt")].toInt();
    const QVector3D lo = vec(o[QLatin1String("lo")]);
    const float q = float(o[QLatin1String("q")].toDouble());
    const QJsonArray len = o[QLatin1String("len")].toArray();
    if (len.size() != 7 || nv < 0 || nt < 0) return false;
    Varint in[7];
    for (int i = 0; i < 7; ++i) {
        const int n = len[i].toInt();
        if (n < 0 || at + n > size) return false;
        in[i] = {data + at, data + at + n};
        at += n;
    }
    std::vector<QVector3D> pos(static_cast<size_t>(nv)), nor(static_cast<size_t>(nv));
    int k[6] = {};
    for (size_t v = 0; v < size_t(nv); ++v) {
        for (int i = 0; i < 6; ++i) k[i] += in[i].delta();
        pos[v] = lo + QVector3D(float(k[0]), float(k[1]), float(k[2])) * q;
        nor[v] = QVector3D(float(k[3]), float(k[4]), float(k[5])).normalized();
    }
    m.triangles.resize(size_t(nt));
    m.vnormals.resize(size_t(nt) * 3);
    m.colors.reserve(size_t(nt));
    int high = -1;
    for (size_t t = 0; t < size_t(nt); ++t) {
        Triangle &tr = m.triangles[t];
        for (int j = 0; j < 3; ++j) {
            const int i = high + 1 - int(in[6].next());
            if (i < 0 || i >= nv) return false;
            high = std::max(high, i);
            tr.v[j] = pos[size_t(i)];
            m.vnormals[t * 3 + size_t(j)] = nor[size_t(i)];
        }
        tr.normal = QVector3D::normal(tr.v[0], tr.v[1], tr.v[2]);
    }
    for (const QJsonValue &r : o[QLatin1String("runs")].toArray()) {
        const int c = r.toArray()[1].toInt();
        m.colors.insert(m.colors.end(), size_t(r.toArray()[0].toInt()), c >= 0 && c < int(pal.size()) ? pal[size_t(c)] : QVector3D(1, 1, 1));
    }
    return m.colors.size() == size_t(nt);
}

Body load(const QString &id) {
    Body b;
    QFile f(QStringLiteral(":/tezgah/%1.tzg").arg(id));
    if (!f.open(QIODevice::ReadOnly)) return b;
    const QByteArray raw = qUncompress(f.readAll());
    if (raw.size() < 4) return b;
    const uchar *d = reinterpret_cast<const uchar *>(raw.constData());
    const qsizetype head = qsizetype(d[0]) | qsizetype(d[1]) << 8 | qsizetype(d[2]) << 16 | qsizetype(d[3]) << 24;
    if (head < 0 || 4 + head > raw.size()) return b;
    const QJsonObject o = QJsonDocument::fromJson(raw.mid(4, head)).object();
    std::vector<QVector3D> pal;
    for (const QJsonValue &c : o[QLatin1String("pal")].toArray()) pal.push_back(vec(c));
    qsizetype at = 4 + head;
    for (const QJsonValue &v : o[QLatin1String("parts")].toArray()) {
        const QJsonObject q = v.toObject();
        BodyPart p;
        readBase(p, q, "m");
        p.name = q[QLatin1String("name")].toString();
        p.tag = q[QLatin1String("tag")].toString();
        p.glass = float(q[QLatin1String("glass")].toDouble());
        if (!readMesh(p.mesh, q, pal, d, at, raw.size())) return {};
        const Bounds mb = p.mesh.bounds();
        for (int c = 0; mb.valid && c < 8; ++c)
            b.box.expand(p.base.map(QVector3D(c & 1 ? mb.max.x() : mb.min.x(), c & 2 ? mb.max.y() : mb.min.y(), c & 4 ? mb.max.z() : mb.min.z())));
        b.parts.push_back(std::move(p));
    }
    for (const QJsonValue &v : o[QLatin1String("faces")].toArray()) {
        const QJsonObject q = v.toObject();
        BodyFace p;
        readBase(p, q, "base");
        p.local = mat(q[QLatin1String("m")]);
        p.w = float(q[QLatin1String("w")].toDouble());
        p.h = float(q[QLatin1String("h")].toDouble());
        p.live = q[QLatin1String("live")].toString();
        p.scale = q[QLatin1String("q")].toDouble(3);
        p.glow = q[QLatin1String("glow")].toInt() != 0;
        const int n = q[QLatin1String("len")].toInt();
        if (n < 0 || at + n > raw.size()) return {};
        if (n) p.image = QImage::fromData(raw.mid(at, n), "PNG").convertToFormat(QImage::Format_RGBA8888_Premultiplied);
        at += n;
        b.faces.push_back(std::move(p));
    }
    const QJsonObject info = o[QLatin1String("info")].toObject(), pan = info[QLatin1String("panel")].toObject();
    const QVector3D dir = vec(info[QLatin1String("dir")]);
    b.whole = {vec(info[QLatin1String("center")]), (dir.isNull() ? QVector3D(-0.62f, -1, 0.36f) : dir).normalized(), 0};
    b.whole.height = double(b.box.size().length()) * 0.36;
    b.panel = viewOf(vec(pan[QLatin1String("at")]), vec(pan[QLatin1String("dir")]), pan[QLatin1String("d")].toDouble());
    return b;
}
}  // namespace

QMatrix4x4 BodyBase::placed(float t) const {
    QMatrix4x4 m;
    if (!slide.isNull()) m.translate(slide * t);
    m = m * base;
    if (!open.isNull()) {
        m.rotate(qRadiansToDegrees(open.x() * t), 1, 0, 0);
        m.rotate(qRadiansToDegrees(open.y() * t), 0, 1, 0);
        m.rotate(qRadiansToDegrees(open.z() * t), 0, 0, 1);
    }
    return m;
}

std::shared_ptr<const Body> body(const QString &id) {
    static QHash<QString, std::shared_ptr<const Body>> kept;  // yalnız arayüz iş parçacığından
    auto &b = kept[id];
    if (!b) b = std::make_shared<const Body>(load(id));
    return b;
}

}  // namespace machine
