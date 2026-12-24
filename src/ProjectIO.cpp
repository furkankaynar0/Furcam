#include "ProjectIO.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <cstring>

namespace {
QJsonObject boundsJson(const Bounds &b) {
    return QJsonObject{{"valid", b.valid},
                       {"min", QJsonArray{b.min.x(), b.min.y(), b.min.z()}},
                       {"max", QJsonArray{b.max.x(), b.max.y(), b.max.z()}}};
}
QVector3D vec(const QJsonValue &v) {
    const QJsonArray a = v.toArray();
    return QVector3D(float(a[0].toDouble()), float(a[1].toDouble()), float(a[2].toDouble()));
}
Bounds boundsFrom(const QJsonObject &o) {
    Bounds b;
    b.valid = o["valid"].toBool();
    b.min = vec(o["min"]);
    b.max = vec(o["max"]);
    return b;
}

#include "ProjectJson.inc"

// Gerçek kütük ağı: üçgenler sıkıştırılmış, base64
QJsonObject stockBodyToJson(const Stock &s) {
    if (!s.body) return {};
    QByteArray raw;
    raw.reserve(qsizetype(s.body->triangles.size() * 36));
    for (const Triangle &t : s.body->triangles)
        for (const QVector3D &v : t.v) {
            const float f[3] = {v.x(), v.y(), v.z()};
            raw.append(reinterpret_cast<const char *>(f), sizeof f);
        }
    return {{"name", s.bodyName}, {"key", QString::fromLatin1(s.bodyKey.toHex())}, {"data", QString::fromLatin1(qCompress(raw, 6).toBase64())}};
}
void stockBodyFromJson(const QJsonObject &o, Stock &s) {
    const QByteArray raw = o.isEmpty() ? QByteArray() : qUncompress(QByteArray::fromBase64(o["data"].toString().toLatin1()));
    if (raw.size() < 36) return;
    auto m = std::make_shared<Mesh>();
    m->triangles.resize(size_t(raw.size() / 36));
    for (size_t i = 0; i < m->triangles.size(); ++i) {
        float f[9];
        std::memcpy(f, raw.constData() + i * 36, sizeof f);
        for (int k = 0; k < 3; ++k) m->triangles[i].v[k] = QVector3D(f[k * 3], f[k * 3 + 1], f[k * 3 + 2]);
    }
    m->recomputeNormals();
    s.setBody(std::move(m), o["name"].toString(), QByteArray::fromHex(o["key"].toString().toLatin1()));
}

constexpr char kMagic[] = "FURCAMPJ";
constexpr qint32 kVersion = 3;  // 2: harekette 4. eksen A açısı, 3: A ekseni konumu (yol uzunluğu için)

void writeToolpath(QDataStream &s, const Toolpath &t) {
    s << quint32(t.moves.size());
    for (const Move &m : t.moves) s << qint8(m.type) << m.p << m.feedPct << m.rpmPct;
    s << quint32(t.cycles.size());
    for (const DrillCycle &c : t.cycles) {
        s << qint8(c.kind) << quint32(c.holes.size());
        for (const QPointF &h : c.holes) s << h;
        s << quint32(c.dias.size());
        for (double d : c.dias) s << d;
        s << c.topZ << c.depthZ << c.rPlane << c.peck << c.dwell << c.retractToR << c.tapLeft << qint32(c.tapRigid) << c.tapFeedPct << c.sub << c.returnStart;
    }
    s << quint32(t.levelStarts.size());
    for (size_t v : t.levelStarts) s << quint64(v);
    s << t.notes;
    s << quint32(t.preDrill.size());
    for (const QVector3D &p : t.preDrill) s << p;
    s << quint32(t.codes.size());
    for (const auto &c : t.codes) s << quint64(c.first) << c.second;
    // Biçim 2: 4. eksen A açıları (hepsi 0 ise yazılmaz)
    bool anyA = false;
    for (const Move &m : t.moves) anyA = anyA || m.a != 0.f;
    s << quint32(anyA ? t.moves.size() : 0);
    if (anyA)
        for (const Move &m : t.moves) s << m.a;
    s << t.aY << t.aZ;  // biçim 3
}

void readToolpath(QDataStream &s, Toolpath &t, qint32 ver) {
    quint32 n = 0;
    s >> n;
    t.moves.resize(n);
    for (Move &m : t.moves) {
        qint8 ty;
        s >> ty >> m.p >> m.feedPct >> m.rpmPct;
        m.type = static_cast<Move::Type>(ty);
    }
    s >> n;
    t.cycles.resize(n);
    for (DrillCycle &c : t.cycles) {
        qint8 k;
        quint32 nh;
        s >> k >> nh;
        c.kind = static_cast<DrillCycle::Kind>(k);
        c.holes.resize(nh);
        for (QPointF &h : c.holes) s >> h;
        s >> nh;
        c.dias.resize(nh);
        for (double &d : c.dias) s >> d;
        qint32 rigid;
        s >> c.topZ >> c.depthZ >> c.rPlane >> c.peck >> c.dwell >> c.retractToR >> c.tapLeft >> rigid >> c.tapFeedPct >> c.sub >> c.returnStart;
        c.tapRigid = rigid;
    }
    s >> n;
    t.levelStarts.resize(n);
    for (size_t &v : t.levelStarts) {
        quint64 x;
        s >> x;
        v = size_t(x);
    }
    s >> t.notes;
    s >> n;
    t.preDrill.resize(n);
    for (QVector3D &p : t.preDrill) s >> p;
    s >> n;
    t.codes.resize(n);
    for (auto &c : t.codes) {
        quint64 i;
        s >> i >> c.second;
        c.first = size_t(i);
    }
    if (ver >= 2) {
        s >> n;
        for (quint32 i = 0; i < n; ++i) {
            float a = 0;
            s >> a;
            if (i < t.moves.size()) t.moves[i].a = a;
        }
    }
    if (ver >= 3) s >> t.aY >> t.aZ;
}
}  // namespace

QJsonObject opParamsToJson(const OpParams &p) { return paramsToJson(p); }
void opParamsFromJson(const QJsonObject &o, OpParams &p) { paramsFromJson(o, p); }
int opParamsFieldCount() { return kparamsFieldCount; }

QByteArray projectFingerprint(const Mesh &mesh, const Drawing2D &drawing, const Stock &stock, const MachineLimits &machine, const FeatureSearchOptions &feat,
                              int material, int maxRpm, const ToolLibrary &tools, const std::vector<Operation> &ops, bool results) {
    QCryptographicHash h(QCryptographicHash::Md5);
    auto add = [&h](const QJsonObject &o) { h.addData(QJsonDocument(o).toJson(QJsonDocument::Compact)); };
    auto raw = [&h](const void *p, qsizetype n) { h.addData(QByteArray::fromRawData(static_cast<const char *>(p), n)); };
    add(stockToJson(stock));
    if (stock.body) h.addData(stock.bodyName.toUtf8() + stock.bodyKey + QByteArray::number(qint64(stock.body->triangles.size())));
    add(machineToJson(machine));
    add(featOptsToJson(feat));
    const qint64 head[4] = {material, maxRpm, qint64(mesh.triangles.size()), qint64(drawing.items.size())};
    raw(head, sizeof head);
    h.addData(mesh.name.toUtf8());
    // Büyük modelde üçgenlerin bir örneği yeter: model yalnız bütünüyle taşınır / döner ya da değişir
    const size_t step = std::max<size_t>(1, mesh.triangles.size() / 4096);
    for (size_t i = 0; i < mesh.triangles.size(); i += step) raw(mesh.triangles[i].v, sizeof mesh.triangles[i].v);
    for (const Polyline2D &p : drawing.items)
        if (!p.pts.empty()) raw(p.pts.data(), qsizetype(p.pts.size() * sizeof(QPointF)));
    for (const Tool &t : tools.tools) add(t.toJson());
    for (const Operation &op : ops) {
        const qint64 st[4] = {qint64(op.type), results && op.dirty, results ? qint64(op.path.moves.size()) : 0, results ? qint64(op.path.cycles.size()) : 0};
        raw(st, sizeof st);
        h.addData(op.name.toUtf8());
        QJsonObject p = paramsToJson(op.p);
        if (!results) p.remove(QStringLiteral("restKey"));  // hesaplanınca yazılır
        add(p);
    }
    return h.result();
}

namespace {
constexpr quint32 kSetupMagic = 0x53455455;  // "SETU": takım yollarından sonra öbür bağlamalar

QJsonArray opsToJson(const std::vector<Operation> &list) {
    QJsonArray ops;
    for (const Operation &op : list) {
        ops.append(QJsonObject{{"type", int(op.type)},
                               {"name", op.name},
                               {"dirty", op.dirty},
                               {"warnings", QJsonArray::fromStringList(op.warnings)},
                               {"params", paramsToJson(op.p)}});
    }
    return ops;
}

std::vector<Operation> opsFromJson(const QJsonArray &a) {
    std::vector<Operation> list;
    for (const auto &v : a) {
        const QJsonObject o = v.toObject();
        Operation op;
        op.type = static_cast<OpType>(o["type"].toInt());
        op.name = o["name"].toString();
        op.dirty = o["dirty"].toBool();
        for (const auto &w : o["warnings"].toArray()) op.warnings << w.toString();
        paramsFromJson(o["params"].toObject(), op.p);
        list.push_back(std::move(op));
    }
    return list;
}

void writeDrawing(QDataStream &s, const Drawing2D &d) {
    s << quint32(d.items.size());
    for (const Polyline2D &pl : d.items) {
        s << quint32(pl.pts.size());
        for (const QPointF &p : pl.pts) s << p;
        s << pl.closed << pl.isCircle << pl.center << pl.diameter << pl.layer;
    }
}

void readDrawing(QDataStream &s, Drawing2D &d) {
    quint32 n = 0;
    s >> n;
    d.items.clear();
    for (quint32 i = 0; i < n && s.status() == QDataStream::Ok; ++i) {
        Polyline2D pl;
        quint32 np = 0;
        s >> np;
        for (quint32 k = 0; k < np && s.status() == QDataStream::Ok; ++k) {
            QPointF p;
            s >> p;
            pl.pts.push_back(p);
        }
        s >> pl.closed >> pl.isCircle >> pl.center >> pl.diameter >> pl.layer;
        d.items.push_back(std::move(pl));
    }
}
}  // namespace

bool saveProject(const QString &path, const ProjectData &d, QString *error) {
    // Ayarlar (okunabilir JSON)
    QJsonObject head;
    head["program"] = QStringLiteral("FurCAM");
    head["stock"] = stockToJson(d.stock);
    if (d.stock.body) head["stockBody"] = stockBodyToJson(d.stock);
    head["machine"] = machineToJson(d.machine);
    head["featOpts"] = featOptsToJson(d.featOpts);
    head["material"] = d.material;
    head["maxRpm"] = d.maxRpm;
    head["settings"] = d.settings;
    head["meshName"] = d.mesh.name;
    head["drawingName"] = d.drawing.name;
    QJsonArray tools;
    for (const Tool &t : d.tools.tools) tools.append(t.toJson());
    head["tools"] = tools;
    head["ops"] = opsToJson(d.ops);

    QByteArray body;
    {
        QDataStream s(&body, QIODevice::WriteOnly);
        s.setVersion(QDataStream::Qt_6_0);
        s.setFloatingPointPrecision(QDataStream::DoublePrecision);
        s << QJsonDocument(head).toJson(QJsonDocument::Compact);
        // Model (dönüştürülmüş haliyle)
        s << quint32(d.mesh.triangles.size());
        for (const Triangle &t : d.mesh.triangles) s << t.v[0] << t.v[1] << t.v[2];
        // Çizim
        writeDrawing(s, d.drawing);
        // Takım yolları
        s << quint32(d.ops.size());
        for (const Operation &op : d.ops) writeToolpath(s, op.path);
        if (!d.others.empty()) {
            s << kSetupMagic << quint32(d.others.size());
            for (const ProjectSetup &o : d.others) {
                s << QJsonDocument(QJsonObject{{"info", o.info}, {"stock", stockToJson(o.stock)}, {"stockBody", stockBodyToJson(o.stock)}, {"drawingName", o.drawing.name}, {"ops", opsToJson(o.ops)}}).toJson(QJsonDocument::Compact);
                writeDrawing(s, o.drawing);
                for (const Operation &op : o.ops) writeToolpath(s, op.path);
            }
        }
    }
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Dosya yazılamadı: %1").arg(path);
        return false;
    }
    QDataStream out(&f);
    out.writeRawData(kMagic, 8);
    out << kVersion << qCompress(body, 6);
    if (!f.commit()) {
        if (error) *error = QStringLiteral("Dosya kaydedilemedi: %1").arg(path);
        return false;
    }
    return true;
}

bool loadProject(const QString &path, ProjectData &d, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Dosya açılamadı: %1").arg(path);
        return false;
    }
    QDataStream in(&f);
    char magic[8];
    qint32 ver = 0;
    QByteArray z;
    if (in.readRawData(magic, 8) != 8 || std::memcmp(magic, kMagic, 8) != 0) {
        if (error) *error = QStringLiteral("Bu dosya bir FurCAM projesi değil.");
        return false;
    }
    in >> ver >> z;
    if (ver > kVersion) {
        if (error) *error = QStringLiteral("Proje daha yeni bir FurCAM sürümüyle kaydedilmiş (biçim %1). Programı güncelleyin.").arg(ver);
        return false;
    }
    const QByteArray body = qUncompress(z);
    if (body.isEmpty()) {
        if (error) *error = QStringLiteral("Proje dosyası bozuk.");
        return false;
    }
    QDataStream s(body);
    s.setVersion(QDataStream::Qt_6_0);
    s.setFloatingPointPrecision(QDataStream::DoublePrecision);
    QByteArray json;
    s >> json;
    QJsonParseError pe;
    const QJsonObject head = QJsonDocument::fromJson(json, &pe).object();
    if (pe.error != QJsonParseError::NoError) {
        if (error) *error = QStringLiteral("Proje ayarları okunamadı: %1").arg(pe.errorString());
        return false;
    }
    ProjectData r;
    stockFromJson(head["stock"].toObject(), r.stock);
    stockBodyFromJson(head["stockBody"].toObject(), r.stock);
    machineFromJson(head["machine"].toObject(), r.machine);
    featOptsFromJson(head["featOpts"].toObject(), r.featOpts);
    r.material = head["material"].toInt();
    r.maxRpm = head["maxRpm"].toInt(12000);
    r.settings = head["settings"].toObject();
    r.mesh.name = head["meshName"].toString();
    r.drawing.name = head["drawingName"].toString();
    for (const auto &t : head["tools"].toArray()) r.tools.tools.push_back(Tool::fromJson(t.toObject()));
    r.ops = opsFromJson(head["ops"].toArray());
    quint32 n = 0;
    s >> n;
    r.mesh.triangles.resize(n);
    for (Triangle &t : r.mesh.triangles) s >> t.v[0] >> t.v[1] >> t.v[2];
    r.mesh.recomputeNormals();
    readDrawing(s, r.drawing);
    s >> n;
    if (n != r.ops.size()) {
        if (error) *error = QStringLiteral("Proje dosyası bozuk (takım yolu sayısı).");
        return false;
    }
    for (Operation &op : r.ops) readToolpath(s, op.path, ver);
    if (!s.atEnd()) {
        quint32 magic = 0;
        s >> magic >> n;
        for (quint32 i = 0; magic == kSetupMagic && i < n && s.status() == QDataStream::Ok; ++i) {
            QByteArray js;
            s >> js;
            const QJsonObject o = QJsonDocument::fromJson(js).object();
            ProjectSetup p;
            p.info = o["info"].toObject();
            stockFromJson(o["stock"].toObject(), p.stock);
            stockBodyFromJson(o["stockBody"].toObject(), p.stock);
            p.drawing.name = o["drawingName"].toString();
            p.ops = opsFromJson(o["ops"].toArray());
            readDrawing(s, p.drawing);
            for (Operation &op : p.ops) readToolpath(s, op.path, ver);
            r.others.push_back(std::move(p));
        }
    }
    if (s.status() != QDataStream::Ok) {
        if (error) *error = QStringLiteral("Proje dosyası eksik ya da bozuk.");
        return false;
    }
    d = std::move(r);
    return true;
}
