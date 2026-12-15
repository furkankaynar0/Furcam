#include "Mesh.h"

#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <cstring>

void Bounds::expand(const QVector3D &p) {
    if (!valid) {
        min = max = p;
        valid = true;
        return;
    }
    min.setX(std::min(min.x(), p.x()));
    min.setY(std::min(min.y(), p.y()));
    min.setZ(std::min(min.z(), p.z()));
    max.setX(std::max(max.x(), p.x()));
    max.setY(std::max(max.y(), p.y()));
    max.setZ(std::max(max.z(), p.z()));
}

Bounds Mesh::bounds() const {
    Bounds b;
    for (const auto &t : triangles)
        for (const auto &v : t.v) b.expand(v);
    return b;
}

void Mesh::recomputeNormals() {
    for (auto &t : triangles) {
        QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
        t.normal = n.isNull() ? QVector3D(0, 0, 1) : n.normalized();
    }
}

void Mesh::translate(const QVector3D &d) {
    for (auto &t : triangles)
        for (auto &v : t.v) v += d;
    QMatrix4x4 m;
    m.translate(d);
    surfaceXf = m * surfaceXf;
}

void Mesh::transform(const QMatrix4x4 &m) {
    for (auto &t : triangles)
        for (auto &v : t.v) v = m.map(v);
    surfaceXf = m * surfaceXf;
    if (!vnormals.empty()) {
        const QMatrix3x3 nm = m.normalMatrix();
        for (auto &n : vnormals) {
            const QVector3D q(nm(0, 0) * n.x() + nm(0, 1) * n.y() + nm(0, 2) * n.z(), nm(1, 0) * n.x() + nm(1, 1) * n.y() + nm(1, 2) * n.z(),
                              nm(2, 0) * n.x() + nm(2, 1) * n.y() + nm(2, 2) * n.z());
            n = q.normalized();
        }
    }
    recomputeNormals();
}

static bool looksLikeAsciiStl(const QByteArray &data) {
    // "solid" ile başlayıp içinde "facet" geçiyorsa ASCII kabul et.
    // Bazı binary dosyalar da "solid" ile başlar, bu yüzden boyut kontrolü de yapılır.
    if (!data.startsWith("solid")) return false;
    if (data.size() >= 84) {
        quint32 n = 0;
        std::memcpy(&n, data.constData() + 80, 4);
        if (84ull + 50ull * n == static_cast<quint64>(data.size())) return false;
    }
    return data.left(1024).contains("facet") || data.size() < 84;
}

bool Mesh::loadStl(const QString &path, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Dosya açılamadı: %1").arg(path);
        return false;
    }
    const QByteArray data = f.readAll();
    triangles.clear();
    name = QFileInfo(path).completeBaseName();

    if (looksLikeAsciiStl(data)) {
        QTextStream in(data);
        QString tok;
        Triangle tri;
        int vi = 0;
        while (!in.atEnd()) {
            in >> tok;
            if (tok == QLatin1String("vertex")) {
                float x, y, z;
                in >> x >> y >> z;
                if (vi < 3) tri.v[vi++] = QVector3D(x, y, z);
            } else if (tok == QLatin1String("endfacet")) {
                if (vi == 3) triangles.push_back(tri);
                vi = 0;
            }
        }
    } else {
        if (data.size() < 84) {
            if (error) *error = QStringLiteral("Geçersiz STL dosyası (çok kısa).");
            return false;
        }
        quint32 n = 0;
        std::memcpy(&n, data.constData() + 80, 4);
        if (84ull + 50ull * n > static_cast<quint64>(data.size())) {
            if (error) *error = QStringLiteral("Geçersiz STL dosyası (üçgen sayısı dosya boyutuyla uyuşmuyor).");
            return false;
        }
        triangles.reserve(n);
        const char *p = data.constData() + 84;
        for (quint32 i = 0; i < n; ++i, p += 50) {
            float f12[12];
            std::memcpy(f12, p, sizeof(f12));
            Triangle t;
            for (int k = 0; k < 3; ++k) t.v[k] = QVector3D(f12[3 + 3 * k], f12[4 + 3 * k], f12[5 + 3 * k]);
            triangles.push_back(t);
        }
    }

    if (triangles.empty()) {
        if (error) *error = QStringLiteral("STL dosyasında üçgen bulunamadı.");
        return false;
    }
    recomputeNormals();  // Dosyadaki normallere güvenmek yerine yeniden hesapla
    return true;
}

bool Mesh::saveStlBinary(const QString &path, QString *error) const {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = QStringLiteral("Dosya yazılamadı: %1").arg(path);
        return false;
    }
    QByteArray header(80, '\0');
    const QByteArray label = "KalipCAM binary STL";
    std::memcpy(header.data(), label.constData(), label.size());
    f.write(header);
    const quint32 n = static_cast<quint32>(triangles.size());
    f.write(reinterpret_cast<const char *>(&n), 4);
    for (const auto &t : triangles) {
        float buf[12] = {t.normal.x(), t.normal.y(), t.normal.z()};
        for (int k = 0; k < 3; ++k) {
            buf[3 + 3 * k] = t.v[k].x();
            buf[4 + 3 * k] = t.v[k].y();
            buf[5 + 3 * k] = t.v[k].z();
        }
        f.write(reinterpret_cast<const char *>(buf), sizeof(buf));
        const quint16 attr = 0;
        f.write(reinterpret_cast<const char *>(&attr), 2);
    }
    return true;
}
