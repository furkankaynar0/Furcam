#include "OpMemoryLathe.h"
#include "OpMemoryMill.h"
#include "PathOptions.h"
#include "ProjectIO.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace opmem {
namespace {
constexpr double kPi = 3.14159265358979323846;

// Kesme hızından devir. Çap saklandığı zamankiyle aynıysa kullanıcının yazdığı devir aynen kalır (yuvarlanmaz)
int rpmFor(double vc, int savedRpm, double dia) {
    if (savedRpm > 0 && std::abs(kPi * dia * savedRpm / 1000.0 - vc) < 0.002 * vc) return std::min(savedRpm, 4000);
    return lathe::rpmFromVc(vc, dia, 4000);
}

QString num(double v) { return QString::number(v, 'g', 6); }

QJsonDocument readJson(const QString &name) {
    QFile f(dataFile(name));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()) : QJsonDocument();
}

bool writeJson(const QString &name, const QJsonDocument &d) {
    QSaveFile f(dataFile(name));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(d.toJson());
    return f.commit();
}

struct CutStore {
    bool loaded = false;
    std::vector<CutRecord> list;
};
CutStore &store() {
    static CutStore s;
    return s;
}

const QString kCutFile = QStringLiteral("kesme-degerleri.json");
const QString kTplFile = QStringLiteral("islem-sablonlari.json");
}  // namespace

QString dataFile(const QString &name) {
    QString dir = qEnvironmentVariable("FURCAM_DATA_DIR");
    if (dir.isEmpty()) dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QLatin1Char('/') + name;
}

// ============================================================================================
// Kesme değerleri
// ============================================================================================
QString toolKey(const ::Tool &t) {
    return QStringList{t.name.trimmed(), QString::number(int(t.type)), num(t.diameter), num(t.cornerRadius), QString::number(t.flutes), num(t.pitch), t.toolMaterial}
        .join(QLatin1Char('|'));
}

QString toolKey(const lathe::Tool &t) {
    return QStringList{t.name.trimmed(), QString::number(int(t.kind)), t.insert.trimmed(), num(t.noseR), num(t.dia), num(t.width), QString::number(int(t.endMill))}
        .join(QLatin1Char('|')) +
           (t.tap ? QStringLiteral("|kilavuz") + num(t.pitch) : QString());
}

void reload() {
    CutStore &s = store();
    s.loaded = true;
    s.list.clear();
    for (const QJsonValue &v : readJson(kCutFile).array()) {
        const QJsonObject o = v.toObject();
        CutRecord r;
        r.program = o["program"].toString();
        r.key = o["key"].toString();
        r.tool = o["tool"].toString();
        r.material = o["material"].toInt();
        r.use = o["use"].toInt();
        r.rpm = o["rpm"].toInt();
        r.vc = o["vc"].toDouble();
        r.feed = o["feed"].toDouble();
        r.plunge = o["plunge"].toDouble();
        r.depth = o["depth"].toDouble();
        r.stepPct = o["stepPct"].toDouble();
        r.date = o["date"].toString();
        if (!r.program.isEmpty() && !r.key.isEmpty() && r.feed > 0) s.list.push_back(std::move(r));
    }
}

const std::vector<CutRecord> &cuts() {
    if (!store().loaded) reload();
    return store().list;
}

void setCuts(std::vector<CutRecord> list) {
    store().loaded = true;
    store().list = std::move(list);
    QJsonArray a;
    for (const CutRecord &r : store().list) {
        QJsonObject o;
        o["program"] = r.program;
        o["key"] = r.key;
        o["tool"] = r.tool;
        o["material"] = r.material;
        o["use"] = r.use;
        o["rpm"] = r.rpm;
        o["vc"] = r.vc;
        o["feed"] = r.feed;
        o["plunge"] = r.plunge;
        o["depth"] = r.depth;
        o["stepPct"] = r.stepPct;
        o["date"] = r.date;
        a.append(o);
    }
    writeJson(kCutFile, QJsonDocument(a));
}

void rememberCut(CutRecord r) {
    reload();  // öbür program da yazmış olabilir
    std::vector<CutRecord> list = cuts();
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const CutRecord &o) { return o.program == r.program && o.key == r.key && o.material == r.material && o.use == r.use; }),
               list.end());
    list.insert(list.begin(), std::move(r));
    setCuts(std::move(list));
}

const CutRecord *findCut(const QString &program, const QString &key, int material, int use) {
    for (const CutRecord &r : cuts())
        if (r.use == use && r.material == material && r.program == program && r.key == key) return &r;
    return nullptr;
}

CutRecord millCut(const Operation &op, const ::Tool &t, MaterialGroup m) {
    CutRecord r;
    r.program = QStringLiteral("freze");
    r.key = toolKey(t);
    r.tool = t.name;
    r.material = int(m);
    r.use = int(op.type);
    r.rpm = op.p.rpm;
    r.feed = op.p.feed;
    r.plunge = op.p.plungeFeed;
    const auto fam = pathopt::familyOf(op.type);
    if (fam != pathopt::Family::Drill) {
        r.depth = op.p.stepDown;
        r.stepPct = op.p.stepOverPct;
    }
    r.date = QDate::currentDate().toString(Qt::ISODate);
    return r;
}

bool usesLiveTool(lathe::OpKind k) { return lathe::isCDrill(k) || lathe::isCMill(k); }

CutRecord latheCut(const lathe::Operation &op, const lathe::Tool &t, const lathe::Job &job) {
    CutRecord r;
    r.program = QStringLiteral("torna");
    r.key = toolKey(t);
    r.tool = t.name;
    r.material = job.material;
    r.use = int(op.kind);
    if (usesLiveTool(op.kind)) {
        r.rpm = op.p.liveRpm;
        r.feed = op.p.liveFeed;
        r.depth = lathe::isCMill(op.kind) ? op.p.millDoc : 0;
    } else {
        r.rpm = op.p.rpm;
        r.vc = op.p.css ? op.p.vc : kPi * lathe::rpmRefDia(op, job) * op.p.rpm / 1000.0;
        r.feed = op.p.feed;
        r.depth = op.p.doc;
    }
    r.date = QDate::currentDate().toString(Qt::ISODate);
    return r;
}

CuttingData suggest(const ::Tool &t, MaterialGroup m, int maxRpm, OpType use, bool *mine) {
    CuttingData c = suggestCutting(t, m, maxRpm);
    const CutRecord *r = findCut(QStringLiteral("freze"), toolKey(t), int(m), int(use));
    if (mine) *mine = r != nullptr;
    if (!r) return c;
    c.rpm = std::min(r->rpm, maxRpm);
    // Devir tezgah sınırına takılırsa diş başı ilerleme aynı kalsın
    const double k = r->rpm > 0 ? double(c.rpm) / r->rpm : 1.0;
    c.feed = r->feed * k;
    if (r->plunge > 0) c.plungeFeed = r->plunge * k;
    return c;
}

bool applyCut(lathe::Operation &op, const lathe::Job &job) {
    const lathe::Tool *t = job.tool(op.p.station);
    if (!t) return false;
    const CutRecord *r = findCut(QStringLiteral("torna"), toolKey(*t), job.material, int(op.kind));
    if (!r) return false;
    lathe::OpParams &p = op.p;
    if (usesLiveTool(op.kind)) {
        if (r->rpm > 0) p.liveRpm = r->rpm;
        p.liveFeed = r->feed;
        if (lathe::isCMill(op.kind) && r->depth > 0) p.millDoc = r->depth;
        return true;
    }
    if (r->vc > 0) {
        p.css = false;
        p.rpmDirect = true;
        p.vc = r->vc;
        p.rpm = rpmFor(r->vc, r->rpm, lathe::rpmRefDia(op, job));
    }
    if (op.kind != lathe::OpKind::ThreadOD && op.kind != lathe::OpKind::ThreadID && op.kind != lathe::OpKind::ThreadProfile) {
        p.feed = r->feed;
        if (r->depth > 0) p.doc = r->depth;
    }
    return true;
}

// ============================================================================================
// Şablonlar
// ============================================================================================
std::vector<QJsonObject> templates(const QString &program) {
    std::vector<QJsonObject> v;
    for (const QJsonValue &j : readJson(kTplFile).array())
        if (j.toObject()["program"].toString() == program) v.push_back(j.toObject());
    std::sort(v.begin(), v.end(), [](const QJsonObject &a, const QJsonObject &b) { return a["name"].toString().localeAwareCompare(b["name"].toString()) < 0; });
    return v;
}

namespace {
QJsonArray without(const QString &program, const QString &name) {
    QJsonArray out;
    for (const QJsonValue &j : readJson(kTplFile).array()) {
        const QJsonObject o = j.toObject();
        if (o["program"].toString() != program || o["name"].toString() != name) out.append(o);
    }
    return out;
}
}  // namespace

bool saveTemplate(const QJsonObject &t) {
    QJsonArray a = without(t["program"].toString(), t["name"].toString());
    a.append(t);
    return writeJson(kTplFile, QJsonDocument(a));
}

void removeTemplate(const QString &program, const QString &name) { writeJson(kTplFile, QJsonDocument(without(program, name))); }

bool sameTool(::Tool a, const ::Tool &b) {
    a.number = b.number;
    a.offset = b.offset;
    a.pocket = b.pocket;
    a.favorite = b.favorite;
    // Dosyadan okunan takımda boş alanlar tamamlanır: ikisi de aynı yoldan geçirilir
    return ::Tool::fromJson(a.toJson()).toJson() == ::Tool::fromJson(b.toJson()).toJson();
}

bool sameTool(lathe::Tool a, const lathe::Tool &b) {
    a.station = b.station;
    a.offset = b.offset;
    a.favorite = b.favorite;
    return a.toJson() == b.toJson();
}

std::vector<::Tool> millTools(const QJsonObject &tpl) {
    std::vector<::Tool> v;
    for (const QJsonValue &t : tpl["tools"].toArray()) v.push_back(::Tool::fromJson(t.toObject()));
    return v;
}

std::vector<lathe::Tool> latheTools(const QJsonObject &tpl) {
    std::vector<lathe::Tool> v;
    for (const QJsonValue &t : tpl["tools"].toArray()) {
        lathe::Tool x;
        x.fromJson(t.toObject());
        v.push_back(x);
    }
    return v;
}

// ---- Freze ----
QJsonObject millTemplate(const QString &name, const std::vector<const Operation *> &ops, const ToolLibrary &tools,
                         const std::vector<Feature> &features, const Bounds &model, const Bounds &stock, MaterialGroup m) {
    QJsonObject t;
    t["program"] = QStringLiteral("freze");
    t["name"] = name;
    t["material"] = int(m);
    t["date"] = QDate::currentDate().toString(Qt::ISODate);
    QJsonArray list, toolList;
    std::set<int> used;
    for (const Operation *op : ops) {
        QJsonObject o;
        o["type"] = int(op->type);
        o["name"] = op->name;
        OpParams p = op->p;
        // Unsur seçimi numarayla değil türüyle (delikte çapıyla) saklanır
        std::set<int> types;
        QJsonArray dias;
        std::set<long> seen;
        if (!p.featAtA)
            for (int fi : p.features)
                if (fi >= 0 && fi < int(features.size())) {
                    const Feature &f = features[size_t(fi)];
                    types.insert(int(f.type));
                    if (f.type == Feature::Hole && seen.insert(std::lround(f.diameter * 100)).second) dias.append(f.diameter);
                }
        QJsonArray ty;
        for (int x : types) ty.append(x);
        o["featTypes"] = ty;
        o["holeDias"] = dias;
        o["hadFeatures"] = !p.features.empty();
        o["hadGeometry"] = !p.geometry.empty();
        o["hadCheck"] = !p.checkGeom.empty() || !p.fixtures.empty();
        // Derinlikler parçaya göre: üst model üstünden (yüzey temizlemede kütük üstünden), alt model altındaysa alttan
        const double top = op->type == OpType::Facing ? stock.max.z() : model.max.z();
        o["topRel"] = p.topZ - top;
        const bool atBottom = std::abs(p.bottomZ - model.min.z()) < 0.01 || p.bottomZ < model.min.z();
        o["fromBottom"] = atBottom;
        o["bottomRel"] = p.bottomZ - (atBottom ? model.min.z() : model.max.z());
        o["cx"] = model.center().x();
        o["cy"] = model.center().y();
        p.features.clear();
        if (!p.faces.empty()) p.faces = {-1};  // yüzey numarası yalnız bu modele aittir; yeni parçada seçilmesi gerekir
        p.guardFaces.clear();
        p.geometry.clear();
        p.checkGeom.clear();
        p.fixtures.clear();
        p.pathEdits.clear();  // elle düzeltme yalnız bu parçanın yoluna aittir
        o["params"] = opParamsToJson(p);
        list.append(o);
        for (int n : {p.toolNumber, op->type == OpType::RestRough ? p.refToolNumber : p.toolNumber})
            if (used.insert(n).second)
                if (const ::Tool *tl = tools.find(n)) toolList.append(tl->toJson());
    }
    t["ops"] = list;
    t["tools"] = toolList;
    return t;
}

std::vector<MillRow> planMill(const QJsonObject &tpl, const std::vector<Feature> &features, const Bounds &model, const Bounds &stock) {
    std::vector<MillRow> rows;
    for (const QJsonValue &v : tpl["ops"].toArray()) {
        const QJsonObject o = v.toObject();
        MillRow r;
        QStringList notes;
        r.op.type = static_cast<OpType>(o["type"].toInt());
        r.op.name = o["name"].toString();
        OpParams &p = r.op.p;
        opParamsFromJson(o["params"].toObject(), p);
        p.topZ = (r.op.type == OpType::Facing ? stock.max.z() : model.max.z()) + o["topRel"].toDouble();
        p.bottomZ = (o["fromBottom"].toBool() ? model.min.z() : model.max.z()) + o["bottomRel"].toDouble();
        if (!o["fromBottom"].toBool() && p.bottomZ < model.min.z() - 1e-6) {
            p.bottomZ = model.min.z();
            notes << QStringLiteral("parça daha ince: derinlik parça altında durduruldu");
        }
        const double dx = model.center().x() - o["cx"].toDouble(), dy = model.center().y() - o["cy"].toDouble();
        p.xfCx += dx;
        p.xfCy += dy;
        p.textX += dx;
        p.textY += dy;
        p.wrapY0 += dy;
        // Yalnız eski parçada anlamlı noktalar ve bölgeler
        if (p.partial || !p.autoStart || p.entryMode || p.exitMode || p.rotX0 != p.rotX1)
            notes << QStringLiteral("elle verilen nokta / bölge sınırı aktarılmadı");
        p.partial = false;
        p.autoStart = true;
        p.entryMode = p.exitMode = 0;
        p.rotX0 = p.rotX1 = 0;
        p.fixtureCheck = false;
        if (o["hadCheck"].toBool()) notes << QStringLiteral("kontrol yüzeyi / fikstür seçimi aktarılmadı");

        std::set<int> types;
        for (const QJsonValue &t : o["featTypes"].toArray()) types.insert(t.toInt());
        const QJsonArray dias = o["holeDias"].toArray();
        if (o["hadFeatures"].toBool()) {
            std::map<QString, int> count;
            if (!p.featAtA)
                for (size_t i = 0; i < features.size(); ++i) {
                    const Feature &f = features[i];
                    if (!types.count(int(f.type))) continue;
                    if (f.type == Feature::Hole &&
                        std::none_of(dias.begin(), dias.end(), [&](const QJsonValue &d) { return std::abs(d.toDouble() - f.diameter) < 0.06; }))
                        continue;
                    p.features.push_back(int(i));
                    ++count[f.type == Feature::Hole ? QStringLiteral("Ø%1 delik").arg(std::round(f.diameter * 100) / 100) : f.typeName()];
                }
            QStringList parts;
            for (const auto &[n, c] : count) parts << QStringLiteral("%1 × %2").arg(c).arg(n);
            r.target = parts.join(QStringLiteral(", "));
            if (p.features.empty()) {
                r.ok = false;
                p.featAtA = false;
                QStringList want;
                for (const QJsonValue &d : dias) want << QStringLiteral("Ø%1").arg(std::round(d.toDouble() * 100) / 100);
                r.target = QStringLiteral("yok");
                notes.prepend(want.isEmpty() ? QStringLiteral("bu parçada uygun unsur bulunamadı") : QStringLiteral("bu parçada %1 delik yok").arg(want.join(QStringLiteral(" / "))));
            }
        } else if (!p.faces.empty()) {
            r.ok = false;
            r.target = QStringLiteral("yüzey");
            notes.prepend(QStringLiteral("yüzey seçimi aktarılamaz: ekledikten sonra işleme sağ tıklayıp yüzeylerini seçin"));
        } else if (o["hadGeometry"].toBool()) {
            r.ok = false;
            r.target = QStringLiteral("çizim");
            notes.prepend(QStringLiteral("çizim seçimi aktarılamaz: ekledikten sonra işlemi açıp çizgiyi seçin"));
        } else {
            r.target = r.op.type == OpType::Facing ? QStringLiteral("Kütük üstü") : QStringLiteral("Tüm parça");
        }
        r.note = notes.join(QStringLiteral("; "));
        r.op.dirty = true;
        rows.push_back(std::move(r));
    }
    return rows;
}

// ---- Torna ----
QJsonObject latheTemplate(const QString &name, const std::vector<const lathe::Operation *> &ops, const lathe::Job &job) {
    QJsonObject t;
    t["program"] = QStringLiteral("torna");
    t["name"] = name;
    t["material"] = job.material;
    t["date"] = QDate::currentDate().toString(Qt::ISODate);
    QJsonArray list, tools;
    std::set<int> used;
    for (const lathe::Operation *op : ops) {
        QJsonObject o;
        lathe::Operation c = *op;
        c.mill = {};
        o["op"] = c.toJson();
        o["vc"] = op->p.css ? op->p.vc : kPi * lathe::rpmRefDia(*op, job) * op->p.rpm / 1000.0;
        list.append(o);
        if (used.insert(op->p.station).second)
            if (const lathe::Tool *tl = job.tool(op->p.station)) tools.append(tl->toJson());
    }
    t["ops"] = list;
    t["tools"] = tools;
    return t;
}

std::vector<LatheRow> planLathe(const QJsonObject &tpl, const lathe::Job &job, const std::vector<lathe::LatheFeature> &features) {
    using lathe::OpKind;
    std::vector<LatheRow> rows;
    std::map<int, int> taken;  // işlem türü -> kullanılan unsur sayısı
    for (const QJsonValue &v : tpl["ops"].toArray()) {
        const QJsonObject o = v.toObject();
        lathe::Operation old;
        old.fromJson(o["op"].toObject());
        const OpKind k = old.kind;
        LatheRow r;
        QStringList notes;
        const lathe::Operation fresh = lathe::makeOperation(k, job);  // bu parçanın ölçüleri
        r.op.kind = k;
        r.op.name = old.name;
        r.op.p = old.p;
        lathe::OpParams &p = r.op.p;
        const lathe::OpParams &n = fresh.p;
        p.grooveZ = n.grooveZ;
        p.grooveWidth = n.grooveWidth;
        p.grooveDia = n.grooveDia;
        p.threadDia = n.threadDia;
        p.threadZ0 = n.threadZ0;
        p.threadZ1 = n.threadZ1;
        p.depth = k == OpKind::CenterDrill ? old.p.depth : n.depth;
        p.straightDia = n.straightDia;
        p.straightZ = n.straightZ;
        p.fgOuterDia = n.fgOuterDia;
        p.fgInnerDia = n.fgInnerDia;
        p.fgDepth = n.fgDepth;
        p.fgFaceZ = n.fgFaceZ;
        p.pcd = n.pcd;
        p.radialZ = n.radialZ;
        p.startDia = 0;
        if (p.faceToDia > 0) p.faceToDia = n.faceToDia;
        if (p.zRange) notes << QStringLiteral("Z aralığı aktarılmadı, tüm boy işlenir");
        p.zRange = false;

        // Ölçüsünü unsurdan alan işlemler: aynı türden i'inci işlem i'inci unsura
        const bool groove = (k == OpKind::GrooveOD || k == OpKind::GrooveID || k == OpKind::FinishGroove) && !p.autoGroove;
        const bool thread = k == OpKind::ThreadOD || k == OpKind::ThreadID || k == OpKind::ThreadProfile;
        const bool cAxis = usesLiveTool(k), drill = k == OpKind::Drill || k == OpKind::Tap;
        r.target = QStringLiteral("Profil");
        if (groove || thread || cAxis || drill) {
            std::vector<const lathe::LatheFeature *> fit;
            for (const lathe::LatheFeature &f : features) {
                if (f.back) continue;
                const std::vector<OpKind> ks = lathe::featureOps(f);
                if (std::find(ks.begin(), ks.end(), k) == ks.end()) continue;
                if (drill && f.type != lathe::LatheFeature::CenterHole) continue;
                fit.push_back(&f);
            }
            int &at = taken[int(k)];
            if (at < int(fit.size())) {
                const lathe::LatheFeature &f = *fit[size_t(at)];
                const double pitch = p.pitch;
                lathe::applyFeature(r.op, f, job);
                r.target = f.typeName();
                if (thread && std::abs(p.pitch - pitch) > 1e-6) notes << QStringLiteral("diş adımı %1 (şablonda %2)").arg(p.pitch).arg(pitch);
            } else if (drill && fit.empty()) {
                r.target = QStringLiteral("Eksen");
                notes << QStringLiteral("parçada eksen deliği yok: derinliği (%1 mm) kontrol edin").arg(p.depth);
            } else if (thread) {
                r.target = QStringLiteral("Profil");
                notes << QStringLiteral("diş çapı ve boyu profilden önerildi, kontrol edin");
            } else if (drill) {
                lathe::applyFeature(r.op, *fit.back(), job);  // aynı deliği büyüten ikinci matkap
                r.target = fit.back()->typeName();
            } else {
                r.ok = false;
                r.target = QStringLiteral("yok");
                notes << QStringLiteral("bu parçada uygun unsur bulunamadı");
            }
            ++at;
        } else if (k == OpKind::FaceGrooveRough || k == OpKind::FaceGrooveFinish || k == OpKind::StraightTurn) {
            notes << QStringLiteral("ölçüler bu parçaya göre yeniden önerildi, kontrol edin");
        }
        if (!cAxis) {  // devir yeni çapa göre, kesme hızı aynı
            const double vc = o["vc"].toDouble();
            if (vc > 0) {
                p.vc = vc;
                p.css = false;
                p.rpmDirect = true;
                p.rpm = rpmFor(vc, old.p.rpm, lathe::rpmRefDia(r.op, job));
            }
        }
        r.note = notes.join(QStringLiteral("; "));
        r.op.dirty = true;
        rows.push_back(std::move(r));
    }
    return rows;
}

}  // namespace opmem
