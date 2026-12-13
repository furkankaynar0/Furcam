#include "LatheProject.h"

#include <QDataStream>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <cstring>

namespace lathe {
namespace {

constexpr char kMagic[] = "FURCAMTC";
constexpr qint32 kVersion = 1;

void writePoly(QDataStream &s, const Poly &p) {
    s << quint32(p.size());
    for (const QPointF &q : p) s << q;
}
void readPoly(QDataStream &s, Poly &p) {
    quint32 n = 0;
    s >> n;
    if (s.status() != QDataStream::Ok || n > 50000000u) { s.setStatus(QDataStream::ReadCorruptData); return; }
    p.resize(n);
    for (QPointF &q : p) s >> q;
}

void writeOp(QDataStream &s, const Operation &op) {
    s << qint32(op.kind) << op.dirty;
    s << quint32(op.moves.size());
    for (const Move &m : op.moves) s << qint8(m.type) << m.z << m.r << m.feedPct << m.c << m.y;
    s << op.warnings;
    writePoly(s, op.cycleContour);
    s << op.threadRootR << op.threadMajorR << op.threadHeight;
    writePoly(s, op.compContour);
    s << op.cycleShiftX << op.cycleShiftZ << qint32(op.cyclePasses) << op.facingCycle;
    s << quint32(op.cycles.size());
    for (const Operation::NcCycle &c : op.cycles) {
        s << qint32(c.type) << qint32(c.from) << qint32(c.to) << c.zA << c.rA << c.zB << c.rB << c.step << c.peck;
        writePoly(s, c.pts);
    }
}

void readOp(QDataStream &s, Operation &op) {
    qint32 kind = 0;
    s >> kind >> op.dirty;
    op.kind = OpKind(kind);
    quint32 n = 0;
    s >> n;
    if (s.status() != QDataStream::Ok || n > 50000000u) { s.setStatus(QDataStream::ReadCorruptData); return; }
    op.moves.resize(n);
    for (Move &m : op.moves) {
        qint8 t = 0;
        s >> t >> m.z >> m.r >> m.feedPct >> m.c >> m.y;
        m.type = Move::Type(t);
    }
    s >> op.warnings;
    readPoly(s, op.cycleContour);
    s >> op.threadRootR >> op.threadMajorR >> op.threadHeight;
    readPoly(s, op.compContour);
    qint32 passes = 0;
    s >> op.cycleShiftX >> op.cycleShiftZ >> passes >> op.facingCycle;
    op.cyclePasses = passes;
    s >> n;
    if (s.status() != QDataStream::Ok || n > 10000000u) { s.setStatus(QDataStream::ReadCorruptData); return; }
    op.cycles.resize(n);
    for (Operation::NcCycle &c : op.cycles) {
        qint32 ty = 0, from = 0, to = 0;
        s >> ty >> from >> to >> c.zA >> c.rA >> c.zB >> c.rB >> c.step >> c.peck;
        c.type = ty;
        c.from = from;
        c.to = to;
        readPoly(s, c.pts);
    }
}

}  // namespace

void copyComputed(const Operation &from, Operation &to) {
    to.moves = from.moves;
    to.warnings = from.warnings;
    to.cycleContour = from.cycleContour;
    to.threadRootR = from.threadRootR;
    to.threadMajorR = from.threadMajorR;
    to.threadHeight = from.threadHeight;
    to.compContour = from.compContour;
    to.cycleShiftX = from.cycleShiftX;
    to.cycleShiftZ = from.cycleShiftZ;
    to.cyclePasses = from.cyclePasses;
    to.facingCycle = from.facingCycle;
    to.cycles = from.cycles;
    to.dirty = from.dirty;
}

bool isProjectFile(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    return f.read(8) == QByteArray(kMagic, 8);
}

bool saveProjectFile(const QString &path, const ProjectFile &d, QString *error) {
    QJsonObject head = d.state;
    head["program"] = QStringLiteral("FurCam Torna");
    head["meshName"] = d.mesh.name;
    head["cadSuffix"] = d.cadSuffix;
    QByteArray body;
    {
        QDataStream s(&body, QIODevice::WriteOnly);
        s.setVersion(QDataStream::Qt_6_0);
        s.setFloatingPointPrecision(QDataStream::DoublePrecision);
        s << QJsonDocument(head).toJson(QJsonDocument::Compact);
        // Asıl STEP / IGES (yüzeyler ve yüz numaraları açarken bundan yeniden okunur)
        s << d.cadData;
        // Model üçgenleri (yüz numarası ve yüzey uv dahil; STEP okunamazsa bunlar kullanılır)
        s << quint32(d.mesh.triangles.size());
        for (const Triangle &t : d.mesh.triangles) {
            s << t.v[0] << t.v[1] << t.v[2] << qint32(t.face);
            for (float u : t.uv) s << u;
        }
        // Hesaplanmış işlemler
        s << quint32(d.ops.size());
        for (const Operation &op : d.ops) writeOp(s, op);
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

bool loadProjectFile(const QString &path, ProjectFile &d, QString *error) {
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
        if (error) *error = QStringLiteral("Bu dosya bir FurCam Torna projesi (.tcam) değil.");
        return false;
    }
    in >> ver >> z;
    if (ver > kVersion) {
        if (error) *error = QStringLiteral("Proje daha yeni bir FurCam Torna sürümüyle kaydedilmiş (biçim %1). Programı güncelleyin.").arg(ver);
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
    ProjectFile r;
    r.state = head;
    r.mesh.name = head.value("meshName").toString();
    r.cadSuffix = head.value("cadSuffix").toString();
    s >> r.cadData;
    quint32 n = 0;
    s >> n;
    if (s.status() != QDataStream::Ok || n > 100000000u) {
        if (error) *error = QStringLiteral("Proje dosyası bozuk (model).");
        return false;
    }
    r.mesh.triangles.resize(n);
    for (Triangle &t : r.mesh.triangles) {
        qint32 face = -1;
        s >> t.v[0] >> t.v[1] >> t.v[2] >> face;
        t.face = face;
        for (float &u : t.uv) s >> u;
    }
    if (!r.mesh.triangles.empty()) r.mesh.recomputeNormals();
    s >> n;
    if (s.status() != QDataStream::Ok || n > 100000u) {
        if (error) *error = QStringLiteral("Proje dosyası bozuk (işlemler).");
        return false;
    }
    r.ops.resize(n);
    for (Operation &op : r.ops) readOp(s, op);
    if (s.status() != QDataStream::Ok) {
        if (error) *error = QStringLiteral("Proje dosyası eksik ya da bozuk.");
        return false;
    }
    d = std::move(r);
    return true;
}

}  // namespace lathe
