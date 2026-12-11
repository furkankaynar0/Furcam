#include "Tool.h"

#include <QFile>
#include <tuple>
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

// Standart takım kataloğu: örnek takımlara ek olarak kalıpçılıkta yaygın ölçüler (karbür, ER32 pens; büyük saplı
// takımlar ve alın frezesi kendi tutucusunda). Numaralar örnek takımlardan sonra sırayla verilir.
ToolLibrary ToolLibrary::standard() {
    ToolLibrary lib = defaults();
    int n = 0;
    for (const Tool &t : lib.tools) n = std::max(n, t.number);
    auto add = [&](const QString &name, ToolType type, double d, double r, double flute, double stick, int flutes) -> Tool & {
        Tool t = make(++n, name, type, d, r, flute, stick, flutes);
        if (!isHoleTool(type) && d < 6) t.shankDiameter = 6;  // küçük frezeler Ø6 saplı
        lib.tools.push_back(t);
        return lib.tools.back();
    };
    auto fmt = [](double v) { return QString::number(v, 'g', 4); };
    // Düz parmak frezeler
    for (double d : {1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0, 12.0, 16.0, 20.0})
        add(QStringLiteral("D%1 düz parmak").arg(fmt(d)), ToolType::FlatEndMill, d, 0, std::max(3.0, 2.2 * d), std::max(25.0, 3.5 * d + 15), d < 3 ? 2 : 4);
    // Küre uçlu
    for (double d : {1.0, 2.0, 3.0, 8.0, 12.0, 16.0})
        add(QStringLiteral("D%1 R%2 küre").arg(fmt(d), fmt(d / 2)), ToolType::BallEndMill, d, d / 2, std::max(2.0, 2 * d), std::max(25.0, 3.5 * d + 15), 2);
    // Köşe radyuslu
    for (auto [d, r] : std::initializer_list<std::pair<double, double>>{{4, 0.5}, {6, 0.5}, {8, 0.5}, {10, 1}, {16, 1}, {20, 1}, {20, 2}})
        add(QStringLiteral("D%1 R%2 köşe radyuslu").arg(fmt(d), fmt(r)), ToolType::BullNose, d, r, 2.2 * d, std::max(30.0, 3 * d + 15), 4);
    // Kanal frezeleri
    for (double d : {4.0, 6.0, 10.0, 12.0})
        add(QStringLiteral("D%1 kanal frezesi").arg(fmt(d)), ToolType::SlotDrill, d, 0, 2.2 * d, std::max(30.0, 3 * d + 15), 2);
    // Alın (yüzey) frezesi: kabuk freze bağlama
    {
        Tool &t = add(QStringLiteral("D50 alın frezesi"), ToolType::FaceMill, 50, 0.8, 6, 45, 5);
        t.shankDiameter = 22;
        t.holder.name = QStringLiteral("BT40 Kabuk frezesi");
        t.holder.minShankDiameter = 22;
        t.holder.maxShankDiameter = 22;
        t.holder.noseDiameter = 48;
        t.holder.noseLength = 60;
        t.mountName = t.holder.name;
    }
    // Matkaplar (kılavuz ve boşluk delikleri)
    for (double d : {2.5, 3.0, 3.3, 3.4, 4.0, 4.2, 4.5, 5.0, 5.5, 6.0, 8.0, 9.0, 10.0, 12.0, 14.0, 16.0}) {
        Tool &t = add(QStringLiteral("D%1 matkap").arg(fmt(d)), ToolType::Drill, d, 0, std::max(12.0, 5 * d), std::max(40.0, 6 * d + 20), 2);
        t.shankDiameter = d;
        t.pointAngle = 140;
    }
    // Kılavuzlar: kılavuz pensli tutucu
    for (auto [m, pch] : std::initializer_list<std::pair<double, double>>{{3, 0.5}, {4, 0.7}, {5, 0.8}, {6, 1.0}, {8, 1.25}, {12, 1.75}}) {
        Tool &t = add(QStringLiteral("M%1 kılavuz").arg(fmt(m)), ToolType::Tap, m, 0, 2 * m, std::max(45.0, 6 * m + 20), 3);
        t.pitch = pch;
        t.threadAngle = 60;
        t.shankDiameter = std::max(3.5, m * 0.8);
        t.holder.name = QStringLiteral("BT40 Kılavuz tutucu");
        t.holder.minShankDiameter = 2.5;
        t.holder.maxShankDiameter = 16;
        t.mountName = t.holder.name;
    }
    // Punta, havşa, pah
    {
        Tool &c = add(QStringLiteral("D6 punta matkabı"), ToolType::CenterDrill, 6, 0, 4, 35, 2);
        c.pointAngle = 90;
        c.smallDiameter = 1;
        Tool &k = add(QStringLiteral("D12 90° havşa"), ToolType::Countersink, 12, 0, 6, 40, 3);
        k.pointAngle = 90;
        k.smallDiameter = 1;
        for (double d : {6.0, 12.0, 16.0}) {
            Tool &p = add(QStringLiteral("D%1 90° pah").arg(fmt(d)), ToolType::Chamfer, d, 0, d / 2, 40, 4);
            p.pointAngle = 90;
            p.smallDiameter = d < 8 ? 0.5 : 1;
        }
    }
    // Raybalar
    for (double d : {8.0, 10.0, 12.0}) {
        Tool &t = add(QStringLiteral("D%1 H7 rayba").arg(fmt(d)), ToolType::Reamer, d, 0, 3 * d, 6 * d + 20, 6);
        t.shankDiameter = d;
    }
    // Diş frezeleri
    for (auto [m, pch, dd] : std::initializer_list<std::tuple<double, double, double>>{{6, 1.0, 4.8}, {10, 1.5, 8.0}}) {
        Tool &t = add(QStringLiteral("M%1x%2 diş frezesi").arg(fmt(m), fmt(pch)), ToolType::ThreadMill, dd, 0, 2 * m, 40, 3);
        t.pitch = pch;
        t.threadAngle = 60;
        t.smallDiameter = dd * 0.7;
        t.shankDiameter = std::ceil(dd);
    }
    // Gravür (V uç)
    for (auto [d, a] : std::initializer_list<std::pair<double, double>>{{3, 30}, {6, 90}}) {
        Tool &t = add(QStringLiteral("D%1 %2° gravür").arg(fmt(d)).arg(fmt(a)), ToolType::Engraver, d, 0, 4, 30, 2);
        t.pointAngle = a;
        t.smallDiameter = 0.1;
    }
    // Özel frezeler
    {
        Tool &l = add(QStringLiteral("D6 lolipop"), ToolType::Lollipop, 6, 3, 6, 40, 4);
        l.smallDiameter = 3.5;
        Tool &tp = add(QStringLiteral("D4 1° konik freze"), ToolType::TaperMill, 4, 0, 20, 45, 2);
        tp.pointAngle = 1;
        Tool &ts = add(QStringLiteral("D20 T-kanal frezesi"), ToolType::TSlot, 20, 0, 6, 45, 6);
        ts.smallDiameter = 9;
        ts.shankDiameter = 16;
        Tool &dv = add(QStringLiteral("D20 60° kırlangıç"), ToolType::Dovetail, 20, 0, 8, 45, 6);
        dv.pointAngle = 60;
        dv.smallDiameter = 10;
        dv.shankDiameter = 16;
    }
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
