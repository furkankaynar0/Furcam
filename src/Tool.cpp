#include "Tool.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <algorithm>
#include <cmath>

QStringList toolTypeNames() {
    return {QStringLiteral("Parmak freze"),     QStringLiteral("Küre uçlu freze"),  QStringLiteral("Köşe radyuslu freze"),
            QStringLiteral("Alın frezesi"),     QStringLiteral("Matkap"),           QStringLiteral("Kılavuz"),
            QStringLiteral("Pah frezesi"),      QStringLiteral("Kanal frezesi"),    QStringLiteral("Diş frezesi"),
            QStringLiteral("T-kanal frezesi"),  QStringLiteral("Lolipop freze"),    QStringLiteral("Konik freze"),
            QStringLiteral("Kırlangıç frezesi"), QStringLiteral("Gravür (V uç)"),   QStringLiteral("Rayba"),
            QStringLiteral("Bara"),             QStringLiteral("Punta matkabı"),    QStringLiteral("Havşa"),
            QStringLiteral("Prob"),             QStringLiteral("Nozul")};
}

QString toolTypeName(ToolType t) { return toolTypeNames().value(static_cast<int>(t)); }

ToolCategory toolCategory(ToolType t) {
    switch (t) {
    case ToolType::Drill:
    case ToolType::Tap:
    case ToolType::Reamer:
    case ToolType::Boring:
    case ToolType::CenterDrill:
    case ToolType::Countersink: return ToolCategory::Hole;
    case ToolType::Probe: return ToolCategory::Probe;
    case ToolType::Nozzle: return ToolCategory::Additive;
    default: return ToolCategory::Milling;
    }
}

QString toolCategoryName(ToolCategory c) {
    switch (c) {
    case ToolCategory::Milling: return QStringLiteral("Freze");
    case ToolCategory::Hole: return QStringLiteral("Delik");
    case ToolCategory::Probe: return QStringLiteral("Prob");
    case ToolCategory::Additive: return QStringLiteral("Eklemeli");
    }
    return {};
}

std::vector<ToolType> toolTypesIn(ToolCategory c) {
    switch (c) {
    case ToolCategory::Milling:
        return {ToolType::FlatEndMill, ToolType::BallEndMill, ToolType::BullNose,   ToolType::SlotDrill, ToolType::FaceMill,
                ToolType::Chamfer,     ToolType::Engraver,    ToolType::TaperMill,  ToolType::Dovetail,  ToolType::TSlot,
                ToolType::Lollipop,    ToolType::ThreadMill};
    case ToolCategory::Hole:
        return {ToolType::Drill, ToolType::CenterDrill, ToolType::Reamer, ToolType::Tap, ToolType::Countersink, ToolType::Boring};
    case ToolCategory::Probe: return {ToolType::Probe};
    case ToolCategory::Additive: return {ToolType::Nozzle};
    }
    return {};
}

bool isCuttingMill(ToolType t) {
    switch (t) {
    case ToolType::FlatEndMill:
    case ToolType::BallEndMill:
    case ToolType::BullNose:
    case ToolType::FaceMill:
    case ToolType::SlotDrill: return true;
    default: return false;
    }
}

bool isHoleTool(ToolType t) { return toolCategory(t) == ToolCategory::Hole; }

QStringList Tool::validate() const {
    QStringList e;
    if (number < 1 || number > 999) e << QStringLiteral("Takım No 1 ile 999 arasında olmalı.");
    if (offset < 0 || offset > 999) e << QStringLiteral("Ofset 0 ile 999 arasında olmalı (0 = takım numarası).");
    if (diameter <= 0) e << QStringLiteral("Takım çapı sıfırdan büyük olmalı.");
    if (cornerRadius < 0) e << QStringLiteral("Uç radyusu negatif olamaz.");
    if (cornerRadius > diameter / 2.0 + 1e-9) e << QStringLiteral("Uç radyusu takım yarıçapından büyük olamaz.");
    if ((type == ToolType::BallEndMill || type == ToolType::Lollipop) && std::abs(cornerRadius - diameter / 2.0) > 1e-6)
        e << QStringLiteral("Küre takımda uç radyusu çapın yarısı olmalı.");
    if (smallDiameter < 0 || smallDiameter > diameter + 1e-9) e << QStringLiteral("Küçük çap 0 ile takım çapı arasında olmalı.");
    if (pointAngle < 0 || pointAngle > 180) e << QStringLiteral("Açı 0° ile 180° arasında olmalı.");
    if (type != ToolType::Probe && type != ToolType::Nozzle) {
        if (fluteLength <= 0) e << QStringLiteral("Takım kesme boyu sıfırdan büyük olmalı.");
        if (stickout < fluteLength) e << QStringLiteral("Max kesme boyu (taşma) takım kesme boyundan kısa olamaz.");
    }
    if (shankDiameter > holder.maxShankDiameter + 1e-9)
        e << QStringLiteral("%1 sap çapı %2 tutucunun alabileceği en büyük çaptan (%3 mm) büyük.")
                 .arg(shankDiameter)
                 .arg(holder.name)
                 .arg(holder.maxShankDiameter);
    if (shankDiameter < holder.minShankDiameter - 1e-9)
        e << QStringLiteral("Sap çapı %1 tutucu için çok küçük (en az %2 mm).").arg(holder.name).arg(holder.minShankDiameter);
    if ((type == ToolType::Tap || type == ToolType::ThreadMill) && pitch <= 0)
        e << QStringLiteral("Kılavuz ve diş frezesi için adım (mm) girilmeli (Diğer sekmesi).");
    if (flutes < 1) e << QStringLiteral("Ağız sayısı en az 1 olmalı.");
    if (pocket < 0) e << QStringLiteral("Magazin cebi negatif olamaz.");
    if (defaultRpm < 0 || defaultFeed < 0 || defaultPlunge < 0) e << QStringLiteral("Devir ve ilerleme negatif olamaz.");
    return e;
}

QStringList Tool::warnings(int atcSize, int maxRpm) const {
    QStringList w;
    if (atcPocket() > atcSize)
        w << QStringLiteral("Magazin cebi %1: makinenin takım deposunda %2 cep var. Takımı elle takmanız gerekir.").arg(atcPocket()).arg(atcSize);
    if (defaultRpm > maxRpm) w << QStringLiteral("Varsayılan devir %1, iş mili sınırı %2 dev/dk: %2 kullanılacak.").arg(defaultRpm).arg(maxRpm);
    if (angleHead) w << QStringLiteral("Açılı kafa bilgisi saklanır ama Mitsubishi M80 postu açılı kafa kodu üretmez.");
    if (spindleCCW && type != ToolType::Tap) w << QStringLiteral("İş mili ters yönde (M4) seçili.");
    return w;
}

QJsonObject Tool::toJson() const {
    QJsonObject h{{"name", holder.name},
                  {"maxShankDiameter", holder.maxShankDiameter},
                  {"minShankDiameter", holder.minShankDiameter},
                  {"noseDiameter", holder.noseDiameter},
                  {"noseLength", holder.noseLength}};
    QJsonObject o{{"number", number},
                  {"offset", offset},
                  {"name", name},
                  {"mountName", mountName},
                  {"description", description},
                  {"groupCode", groupCode},
                  {"codeNo", codeNo},
                  {"type", static_cast<int>(type)},
                  {"diameter", diameter},
                  {"cornerRadius", cornerRadius},
                  {"pointAngle", pointAngle},
                  {"threadAngle", threadAngle},
                  {"smallDiameter", smallDiameter},
                  {"inchUnits", inchUnits},
                  {"feedMode", static_cast<int>(feedMode)},
                  {"shankDiameter", shankDiameter},
                  {"fluteLength", fluteLength},
                  {"stickout", stickout},
                  {"pitch", pitch},
                  {"flutes", flutes},
                  {"toolMaterial", toolMaterial},
                  {"note", note},
                  {"holder", h},
                  {"pocket", pocket},
                  {"fixedPocket", fixedPocket},
                  {"spindleCCW", spindleCCW},
                  {"defaultRpm", defaultRpm},
                  {"defaultFeed", defaultFeed},
                  {"defaultPlunge", defaultPlunge},
                  {"coolant", static_cast<int>(coolant)},
                  {"angleHead", angleHead},
                  {"angleHeadAngle", angleHeadAngle},
                  {"angleHeadOffset", angleHeadOffset}};
    return o;
}

Tool Tool::fromJson(const QJsonObject &o) {
    Tool t;
    t.number = o.value("number").toInt(t.number);
    t.offset = o.value("offset").toInt(t.offset);
    t.name = o.value("name").toString();
    t.mountName = o.value("mountName").toString();
    t.description = o.value("description").toString();
    t.groupCode = o.value("groupCode").toString();
    t.codeNo = o.value("codeNo").toString();
    t.type = static_cast<ToolType>(std::clamp(o.value("type").toInt(0), 0, static_cast<int>(ToolType::Count) - 1));
    t.diameter = o.value("diameter").toDouble(t.diameter);
    t.cornerRadius = o.value("cornerRadius").toDouble(t.cornerRadius);
    t.pointAngle = o.value("pointAngle").toDouble(t.pointAngle);
    t.threadAngle = o.value("threadAngle").toDouble(t.threadAngle);
    t.smallDiameter = o.value("smallDiameter").toDouble(t.smallDiameter);
    t.inchUnits = o.value("inchUnits").toBool(false);
    t.feedMode = o.value("feedMode").toInt(0) == 1 ? FeedMode::PerRev : FeedMode::PerMinute;
    t.shankDiameter = o.value("shankDiameter").toDouble(t.shankDiameter);
    t.fluteLength = o.value("fluteLength").toDouble(t.fluteLength);
    t.stickout = o.value("stickout").toDouble(t.stickout);
    t.pitch = o.value("pitch").toDouble(t.pitch);
    t.flutes = o.value("flutes").toInt(t.flutes);
    t.toolMaterial = o.value("toolMaterial").toString(t.toolMaterial);
    t.note = o.value("note").toString();
    const QJsonObject h = o.value("holder").toObject();
    if (!h.isEmpty()) {
        t.holder.name = h.value("name").toString(t.holder.name);
        t.holder.maxShankDiameter = h.value("maxShankDiameter").toDouble(t.holder.maxShankDiameter);
        t.holder.minShankDiameter = h.value("minShankDiameter").toDouble(t.holder.minShankDiameter);
        t.holder.noseDiameter = h.value("noseDiameter").toDouble(t.holder.noseDiameter);
        t.holder.noseLength = h.value("noseLength").toDouble(t.holder.noseLength);
    }
    if (t.mountName.isEmpty()) t.mountName = t.holder.name;
    t.pocket = o.value("pocket").toInt(0);
    t.fixedPocket = o.value("fixedPocket").toBool(false);
    t.spindleCCW = o.value("spindleCCW").toBool(false);
    t.defaultRpm = o.value("defaultRpm").toInt(0);
    t.defaultFeed = o.value("defaultFeed").toDouble(0);
    t.defaultPlunge = o.value("defaultPlunge").toDouble(0);
    t.coolant = static_cast<Coolant>(std::clamp(o.value("coolant").toInt(1), 0, 3));
    t.angleHead = o.value("angleHead").toBool(false);
    t.angleHeadAngle = o.value("angleHeadAngle").toDouble(90);
    t.angleHeadOffset = o.value("angleHeadOffset").toDouble(0);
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
    t.mountName = t.holder.name;
    t.description = name.toUpper();
    if (type == ToolType::Drill || type == ToolType::Tap || type == ToolType::Reamer || type == ToolType::CenterDrill) t.coolant = Coolant::Flood;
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
        make(12, QStringLiteral("D8 kanal frezesi"), ToolType::SlotDrill, 8, 0, 19, 40, 2),
        make(13, QStringLiteral("D12 R1 köşe radyuslu"), ToolType::BullNose, 12, 1, 26, 50),
        make(14, QStringLiteral("D10 punta matkabı"), ToolType::CenterDrill, 10, 0, 6, 40, 2),
        make(15, QStringLiteral("D6 H7 rayba"), ToolType::Reamer, 6, 0, 20, 55, 6),
        make(16, QStringLiteral("M8x1.25 diş frezesi"), ToolType::ThreadMill, 6.3, 0, 12, 40, 3),
        make(17, QStringLiteral("D6 60° gravür"), ToolType::Engraver, 6, 0, 5, 35, 2),
    };
    lib.tools[0].shankDiameter = 16;
    lib.tools[5].pointAngle = 118;
    lib.tools[6].pitch = 1.5;
    lib.tools[6].threadAngle = 60;
    lib.tools[7].pointAngle = 90;
    lib.tools[7].smallDiameter = 1;
    lib.tools[13].pointAngle = 90;
    lib.tools[13].smallDiameter = 2;
    lib.tools[15].pitch = 1.25;
    lib.tools[15].threadAngle = 60;
    lib.tools[15].smallDiameter = 4.5;
    lib.tools[15].shankDiameter = 8;
    lib.tools[16].pointAngle = 60;
    lib.tools[16].smallDiameter = 0.2;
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
    f.write(QJsonDocument(QJsonObject{{"version", 2}, {"tools", arr}}).toJson());
    return true;
}

const Tool *ToolLibrary::find(int number) const {
    for (const Tool &t : tools)
        if (t.number == number) return &t;
    return nullptr;
}

int ToolLibrary::nextFreeNumber() const {
    int n = 1;
    for (const auto &t : tools) n = std::max(n, t.number + 1);
    return n;
}
