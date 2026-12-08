#include "Tool.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

QStringList toolTypeNames() {
    return {QStringLiteral("Düz parmak freze"), QStringLiteral("Küre uçlu freze"), QStringLiteral("Köşe radyuslu freze"),
            QStringLiteral("Alın frezesi"),     QStringLiteral("Matkap"),          QStringLiteral("Kılavuz"),
            QStringLiteral("Pah frezesi")};
}

QStringList Tool::validate() const {
    QStringList e;
    if (number < 1 || number > 999) e << QStringLiteral("T numarası 1 ile 999 arasında olmalı.");
    if (diameter <= 0) e << QStringLiteral("Takım çapı sıfırdan büyük olmalı.");
    if (cornerRadius < 0) e << QStringLiteral("Köşe radyusu negatif olamaz.");
    if (cornerRadius > diameter / 2.0 + 1e-9) e << QStringLiteral("Köşe radyusu takım yarıçapından büyük olamaz.");
    if (type == ToolType::BallEndMill && std::abs(cornerRadius - diameter / 2.0) > 1e-6)
        e << QStringLiteral("Küre uçlu frezede köşe radyusu çapın yarısı olmalı.");
    if (fluteLength <= 0) e << QStringLiteral("Kesme boyu sıfırdan büyük olmalı.");
    if (stickout < fluteLength) e << QStringLiteral("Taşma boyu kesme boyundan kısa olamaz.");
    if (shankDiameter > holder.maxShankDiameter + 1e-9)
        e << QStringLiteral("%1 sap çapı %2 tutucunun alabileceği en büyük çaptan (%3 mm) büyük.")
                 .arg(shankDiameter)
                 .arg(holder.name)
                 .arg(holder.maxShankDiameter);
    if (shankDiameter < holder.minShankDiameter - 1e-9)
        e << QStringLiteral("Sap çapı %1 tutucu için çok küçük (en az %2 mm).").arg(holder.name).arg(holder.minShankDiameter);
    if (type == ToolType::Tap && pitch <= 0) e << QStringLiteral("Kılavuz için adım (mm) girilmeli.");
    if (flutes < 1) e << QStringLiteral("Ağız sayısı en az 1 olmalı.");
    return e;
}

QJsonObject Tool::toJson() const {
    QJsonObject h{{"name", holder.name},
                  {"maxShankDiameter", holder.maxShankDiameter},
                  {"minShankDiameter", holder.minShankDiameter},
                  {"noseDiameter", holder.noseDiameter},
                  {"noseLength", holder.noseLength}};
    return QJsonObject{{"number", number},         {"name", name},
                       {"type", static_cast<int>(type)}, {"diameter", diameter},
                       {"cornerRadius", cornerRadius}, {"shankDiameter", shankDiameter},
                       {"fluteLength", fluteLength},   {"stickout", stickout},
                       {"pointAngle", pointAngle},     {"pitch", pitch},
                       {"flutes", flutes},             {"holder", h}};
}

Tool Tool::fromJson(const QJsonObject &o) {
    Tool t;
    t.number = o.value("number").toInt(t.number);
    t.name = o.value("name").toString();
    t.type = static_cast<ToolType>(std::clamp(o.value("type").toInt(0), 0, static_cast<int>(ToolType::Chamfer)));
    t.diameter = o.value("diameter").toDouble(t.diameter);
    t.cornerRadius = o.value("cornerRadius").toDouble(t.cornerRadius);
    t.shankDiameter = o.value("shankDiameter").toDouble(t.shankDiameter);
    t.fluteLength = o.value("fluteLength").toDouble(t.fluteLength);
    t.stickout = o.value("stickout").toDouble(t.stickout);
    t.pointAngle = o.value("pointAngle").toDouble(t.pointAngle);
    t.pitch = o.value("pitch").toDouble(t.pitch);
    t.flutes = o.value("flutes").toInt(t.flutes);
    const QJsonObject h = o.value("holder").toObject();
    if (!h.isEmpty()) {
        t.holder.name = h.value("name").toString(t.holder.name);
        t.holder.maxShankDiameter = h.value("maxShankDiameter").toDouble(t.holder.maxShankDiameter);
        t.holder.minShankDiameter = h.value("minShankDiameter").toDouble(t.holder.minShankDiameter);
        t.holder.noseDiameter = h.value("noseDiameter").toDouble(t.holder.noseDiameter);
        t.holder.noseLength = h.value("noseLength").toDouble(t.holder.noseLength);
    }
    return t;
}

static Tool make(int n, const QString &name, ToolType type, double d, double r, double flute, double stick, int flutes = 4) {
    Tool t;
    t.number = n;
    t.name = name;
    t.type = type;
    t.diameter = d;
    t.cornerRadius = r;
    t.shankDiameter = std::min(d, 20.0);
    t.fluteLength = flute;
    t.stickout = stick;
    t.flutes = flutes;
    return t;
}

ToolLibrary ToolLibrary::defaults() {
    // ER32 pensle tutulabilen tipik kalıpçı takımları (örnek değerler)
    ToolLibrary lib;
    lib.tools = {
        make(1, QStringLiteral("D16 R0.8 kaba"), ToolType::BullNose, 16, 0.8, 32, 60),
        make(2, QStringLiteral("D10 düz parmak"), ToolType::FlatEndMill, 10, 0, 22, 45),
        make(3, QStringLiteral("D10 R5 küre"), ToolType::BallEndMill, 10, 5, 20, 50, 2),
        make(4, QStringLiteral("D6 R3 küre"), ToolType::BallEndMill, 6, 3, 12, 40, 2),
        make(5, QStringLiteral("D4 R2 küre"), ToolType::BallEndMill, 4, 2, 8, 30, 2),
        make(6, QStringLiteral("D8.5 matkap"), ToolType::Drill, 8.5, 0, 45, 70, 2),
        make(7, QStringLiteral("M10 kılavuz"), ToolType::Tap, 10, 0, 20, 70, 3),
        make(8, QStringLiteral("D10 90° pah"), ToolType::Chamfer, 10, 0, 5, 40, 4),
        make(9, QStringLiteral("D6.6 matkap (M6 boşluk)"), ToolType::Drill, 6.6, 0, 35, 60, 2),
        make(10, QStringLiteral("D10.5 matkap (M10 boşluk)"), ToolType::Drill, 10.5, 0, 55, 90, 2),
        make(11, QStringLiteral("D6.8 matkap (M8 kılavuz)"), ToolType::Drill, 6.8, 0, 35, 60, 2),
    };
    lib.tools[0].shankDiameter = 16;
    lib.tools[5].pointAngle = 118;
    lib.tools[6].pitch = 1.5;
    lib.tools[7].pointAngle = 90;
    return lib;
}

bool ToolLibrary::load(const QString &path, QString *error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Takım kütüphanesi açılamadı: %1").arg(path);
        return false;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("Takım kütüphanesi okunamadı: %1").arg(pe.errorString());
        return false;
    }
    tools.clear();
    for (const auto &v : doc.object().value("tools").toArray()) tools.push_back(Tool::fromJson(v.toObject()));
    return true;
}

bool ToolLibrary::save(const QString &path, QString *error) const {
    QJsonArray arr;
    for (const auto &t : tools) arr.append(t.toJson());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = QStringLiteral("Takım kütüphanesi kaydedilemedi: %1").arg(path);
        return false;
    }
    f.write(QJsonDocument(QJsonObject{{"version", 1}, {"tools", arr}}).toJson());
    return true;
}

int ToolLibrary::nextFreeNumber() const {
    int n = 1;
    for (const auto &t : tools) n = std::max(n, t.number + 1);
    return n;
}
