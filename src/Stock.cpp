#include "Stock.h"

#include <algorithm>
#include <cmath>

QStringList originModeNames() {
    return {QStringLiteral("Üst yüzey, merkez"), QStringLiteral("Üst yüzey, sol ön köşe (X- Y-)"),
            QStringLiteral("Üst yüzey, sol arka köşe (X- Y+)"), QStringLiteral("Alt yüzey, merkez")};
}

Bounds Stock::box(const Bounds &m) const {
    Bounds b;
    if (!m.valid) return b;
    if (manual && manualBox.valid) return manualBox;
    const float xy = static_cast<float>(offsetXY);
    b.min = m.min - QVector3D(xy, xy, static_cast<float>(offsetBottom));
    b.max = m.max + QVector3D(xy, xy, static_cast<float>(offsetTop));
    if (shape == 1) {
        const QVector3D c = m.center(), sz = m.size();
        const double r = diameter > 1e-6 ? diameter / 2.0 : 0.5 * std::hypot(double(sz.x()), double(sz.y())) + offsetXY;
        b.min.setX(float(c.x() - r));
        b.min.setY(float(c.y() - r));
        b.max.setX(float(c.x() + r));
        b.max.setY(float(c.y() + r));
    }
    b.valid = true;
    return b;
}

void Stock::setBody(std::shared_ptr<const Mesh> m, const QString &name, const QByteArray &key) {
    if (!m || m->empty()) return clearBody();
    manualBox = m->bounds();
    manual = true;
    body = std::move(m);
    bodyName = name;
    bodyKey = key;
}

void Stock::clearBody() {
    if (!body) return;
    body.reset();
    bodyName.clear();
    bodyKey.clear();
    manual = false;
}

void Stock::transformBody(const QMatrix4x4 &m) {
    if (!body) return;
    auto b = std::make_shared<Mesh>(*body);
    b->transform(m);
    setBody(std::move(b), bodyName, bodyKey);
}

bool Stock::cylinder(const Bounds &model, QPointF &c, double &r) const {
    if (shape != 1 || body) return false;
    const Bounds b = box(model);
    if (!b.valid) return false;
    const QVector3D bc = b.center(), sz = b.size();
    c = QPointF(bc.x(), bc.y());
    r = 0.5 * std::min(double(sz.x()), double(sz.y()));
    return r > 1e-6;
}

bool Stock::rotaryCenter(const Bounds &model, double &y, double &z) const {
    if (!rotary) return false;
    if (rotAuto) {
        // Döner işlemde çubuk eksene ortalı bağlanır: eksen parçanın Y/Z merkezinde (kütük payı alt/üst farklı olabilir)
        const Bounds b = model.valid ? model : box(model);
        if (!b.valid) return false;
        y = b.center().y();
        z = b.center().z();
    } else {
        y = rotY;
        z = rotZ;
    }
    return true;
}

QVector3D Stock::originPoint(const Bounds &model) const {
    const Bounds b = box(model);
    if (!b.valid) return {};
    // 4. eksen: G54 Y0 Z0 her zaman döner eksenin merkezi (endeksli / döner işlemler buna göre); X seçilen sıfırdan
    if (rotary && !useCustom) {
        Stock plain = *this;
        plain.rotary = false;
        QVector3D o = plain.originPoint(model);
        double y = 0, z = 0;
        if (rotaryCenter(model, y, z)) {
            o.setY(float(y));
            o.setZ(float(z));
        }
        return o;
    }
    const QVector3D c = b.center();
    if (useCustom) return customPoint;
    if (useGrid) {
        const Bounds &r = (refPart && model.valid) ? model : b;
        auto pick = [](int g, float lo, float hi) { return g <= 0 ? lo : g == 1 ? 0.5f * (lo + hi) : hi; };
        return {pick(gridX, r.min.x(), r.max.x()), pick(gridY, r.min.y(), r.max.y()), pick(gridZ, r.min.z(), r.max.z())};
    }
    switch (origin) {
    case OriginMode::TopCenter: return {c.x(), c.y(), b.max.z()};
    case OriginMode::TopFrontLeft: return {b.min.x(), b.min.y(), b.max.z()};
    case OriginMode::TopBackLeft: return {b.min.x(), b.max.y(), b.max.z()};
    case OriginMode::BottomCenter: return {c.x(), c.y(), b.min.z()};
    }
    return c;
}

QString Stock::checkFits(const Bounds &model, const MachineLimits &m) const {
    const Bounds b = box(model);
    if (!b.valid) return {};
    const QVector3D s = b.size();
    QStringList problems;
    if (s.x() > m.travelX) problems << QStringLiteral("X %1 mm > %2 mm").arg(s.x(), 0, 'f', 1).arg(m.travelX);
    if (s.y() > m.travelY) problems << QStringLiteral("Y %1 mm > %2 mm").arg(s.y(), 0, 'f', 1).arg(m.travelY);
    if (s.z() > m.travelZ) problems << QStringLiteral("Z %1 mm > %2 mm").arg(s.z(), 0, 'f', 1).arg(m.travelZ);
    if (problems.isEmpty()) return {};
    return QStringLiteral("Ham parça makine stroğunu aşıyor: ") + problems.join(QStringLiteral(", "));
}
