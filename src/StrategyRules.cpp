#include "StrategyRules.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <clipper2/clipper.h>
#include <cmath>

using namespace Clipper2Lib;

namespace strat {

namespace {
constexpr double kPi = 3.14159265358979323846;

struct TapSize { double nominal, pitch, drill; };
// Metrik kaba diş (ISO 261) ve kılavuz matkap çapları
const TapSize kTaps[] = {{3, 0.5, 2.5},  {4, 0.7, 3.3},  {5, 0.8, 4.2},  {6, 1.0, 5.0},   {8, 1.25, 6.8},
                         {10, 1.5, 8.5}, {12, 1.75, 10.2}, {14, 2.0, 12.0}, {16, 2.0, 14.0}, {20, 2.5, 17.5}};

bool isMillTool(ToolType t, bool ballOk) {
    switch (t) {
    case ToolType::FlatEndMill:
    case ToolType::SlotDrill:
    case ToolType::BullNose: return true;
    case ToolType::BallEndMill: return ballOk;
    default: return false;
    }
}

QString num(double v) {
    QString s = QString::number(v, 'f', 2);
    while (s.endsWith(QLatin1Char('0'))) s.chop(1);
    if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    return s;
}

PathD toPathD(const std::vector<QPointF> &pts) {
    PathD p;
    p.reserve(pts.size());
    for (const QPointF &q : pts) p.emplace_back(q.x(), q.y());
    return p;
}
} // namespace

double tapForDrill(double drillDia, double *pitch) {
    for (const TapSize &t : kTaps)
        if (std::abs(t.drill - drillDia) <= 0.06) {
            if (pitch) *pitch = t.pitch;
            return t.nominal;
        }
    return 0;
}

double inscribedDiameter(const std::vector<QPointF> &boundary, const std::vector<std::vector<QPointF>> &islands) {
    if (boundary.size() < 3) return 0;
    PathsD region{toPathD(boundary)};
    if (!islands.empty()) {
        PathsD holes;
        for (const auto &i : islands)
            if (i.size() >= 3) holes.push_back(toPathD(i));
        region = Difference(region, holes, FillRule::NonZero, 4);
    }
    if (region.empty()) return 0;
    const RectD b = GetBounds(region);
    double lo = 0, hi = std::min(b.Width(), b.Height()) / 2.0 + 1e-6;
    for (int it = 0; it < 22 && hi - lo > 1e-3; ++it) {
        const double mid = (lo + hi) / 2;
        const PathsD in = InflatePaths(region, -mid, JoinType::Round, EndType::Polygon, 2.0, 4, 0.01);
        double a = 0;
        for (const PathD &p : in) a += Area(p);
        if (std::abs(a) > 1e-6) lo = mid;
        else hi = mid;
    }
    return 2 * lo;
}

QString holeKindName(HoleKind k) {
    switch (k) {
    case HoleKind::Spot: return QStringLiteral("Punta");
    case HoleKind::Drill: return QStringLiteral("Matkap");
    case HoleKind::Ream: return QStringLiteral("Rayba");
    case HoleKind::Bore: return QStringLiteral("Bara");
    case HoleKind::Tap: return QStringLiteral("Kılavuz");
    case HoleKind::Chamfer: return QStringLiteral("Pah");
    case HoleKind::Helical: return QStringLiteral("Helisel freze");
    }
    return {};
}

QString millKindName(MillKind k) {
    switch (k) {
    case MillKind::Rough: return QStringLiteral("Kaba");
    case MillKind::Finish: return QStringLiteral("Bitirme");
    case MillKind::Wall: return QStringLiteral("Duvar bitirme");
    case MillKind::Floor: return QStringLiteral("Taban bitirme");
    }
    return {};
}

QString diaModeName(DiaMode m) {
    switch (m) {
    case DiaMode::Feature: return QStringLiteral("Delik çapı");
    case DiaMode::FeatureOffset: return QStringLiteral("Delik çapı + değer");
    case DiaMode::Fixed: return QStringLiteral("Sabit çap");
    case DiaMode::TapDrill: return QStringLiteral("Kılavuz (delik = kılavuz matkabı)");
    }
    return {};
}

QString featureTypeName(Feature::Type t) {
    Feature f;
    f.type = t;
    return f.typeName();
}

RuleSet RuleSet::defaults() {
    RuleSet r;
    auto hs = [](HoleKind k, DiaMode m = DiaMode::Feature, double v = 0, bool on = true) {
        HoleStep s;
        s.kind = k;
        s.diaMode = m;
        s.value = v;
        s.enabled = on;
        return s;
    };
    HoleRule tap;
    tap.name = QStringLiteral("Kılavuz delikleri (M3-M20, delik kılavuz matkabı çapında)");
    tap.enabled = false;  // modelde diş bilgisi yok: delik çapından tahmin edilir, isteyen açar
    tap.dMin = 2.4;
    tap.dMax = 17.6;
    tap.steps = {hs(HoleKind::Spot), hs(HoleKind::Drill), hs(HoleKind::Tap, DiaMode::TapDrill), hs(HoleKind::Chamfer, DiaMode::Feature, 0, false)};
    HoleRule ream;
    ream.name = QStringLiteral("Hassas delik (matkap -0,2 + rayba)");
    ream.enabled = false;
    ream.dMin = 3;
    ream.dMax = 20;
    ream.steps = {hs(HoleKind::Spot), hs(HoleKind::Drill, DiaMode::FeatureOffset, -0.2), hs(HoleKind::Ream)};
    HoleRule gen;
    gen.name = QStringLiteral("Genel delik");
    gen.dMin = 0;
    gen.dMax = 25;
    gen.steps = {hs(HoleKind::Spot), hs(HoleKind::Drill)};
    HoleRule big;
    big.name = QStringLiteral("Büyük delik (parmak freze ile helisel)");
    big.dMin = 25;
    big.dMax = 500;
    big.steps = {hs(HoleKind::Helical)};
    r.holes = {tap, ream, gen, big};

    auto ms = [](MillKind k, OpType op, double f, double xy, double z, double so, double sd) {
        MillStep s;
        s.kind = k;
        s.op = op;
        s.toolFactor = f;
        s.xyAllow = xy;
        s.zAllow = z;
        s.stepOverPct = so;
        s.stepDown = sd;
        return s;
    };
    auto mr = [](const QString &n, Feature::Type t, std::vector<MillStep> st, bool on = true) {
        MillRule m;
        m.name = n;
        m.type = t;
        m.steps = std::move(st);
        m.enabled = on;
        return m;
    };
    r.mills = {
        mr(QStringLiteral("Cep"), Feature::Pocket,
           {ms(MillKind::Rough, OpType::Pocket2D, 0.6, 0.3, 0.1, 45, 2), ms(MillKind::Finish, OpType::Pocket2D, 0.4, 0, 0, 40, 0)}),
        mr(QStringLiteral("Açık cep"), Feature::OpenPocket,
           {ms(MillKind::Rough, OpType::Pocket2D, 0.6, 0.3, 0.1, 45, 2), ms(MillKind::Finish, OpType::Pocket2D, 0.4, 0, 0, 40, 0)}),
        mr(QStringLiteral("Dış kontur"), Feature::OuterContour,
           {ms(MillKind::Rough, OpType::Contour2D, 0.6, 0.3, 0, 45, 2), ms(MillKind::Finish, OpType::Contour2D, 0.4, 0, 0, 45, 0)}),
        mr(QStringLiteral("Ada"), Feature::Island, {ms(MillKind::Finish, OpType::Contour2D, 0.4, 0, 0, 45, 0)}, false),
        mr(QStringLiteral("Serbest form boşluk"), Feature::Cavity,
           {ms(MillKind::Rough, OpType::ZLevelRough, 0.6, 0.3, 0.3, 40, 1), ms(MillKind::Finish, OpType::ZConstFinish, 0.3, 0, 0, 10, 0.3)}),
    };
    return r;
}

// ---- JSON ----
QByteArray RuleSet::toJson() const {
    QJsonObject root;
    root[QStringLiteral("format")] = QStringLiteral("FURCAM-STRATEJI");
    root[QStringLiteral("version")] = 1;
    QJsonArray ha;
    for (const HoleRule &h : holes) {
        QJsonObject o;
        o[QStringLiteral("name")] = h.name;
        o[QStringLiteral("enabled")] = h.enabled;
        o[QStringLiteral("dMin")] = h.dMin;
        o[QStringLiteral("dMax")] = h.dMax;
        o[QStringLiteral("depthMode")] = h.depthMode;
        QJsonArray sa;
        for (const HoleStep &s : h.steps)
            sa.append(QJsonObject{{QStringLiteral("kind"), int(s.kind)},
                                  {QStringLiteral("diaMode"), int(s.diaMode)},
                                  {QStringLiteral("value"), s.value},
                                  {QStringLiteral("enabled"), s.enabled}});
        o[QStringLiteral("steps")] = sa;
        ha.append(o);
    }
    root[QStringLiteral("holes")] = ha;
    QJsonArray ma;
    for (const MillRule &m : mills) {
        QJsonObject o;
        o[QStringLiteral("name")] = m.name;
        o[QStringLiteral("enabled")] = m.enabled;
        o[QStringLiteral("type")] = int(m.type);
        QJsonArray sa;
        for (const MillStep &s : m.steps)
            sa.append(QJsonObject{{QStringLiteral("kind"), int(s.kind)},
                                  {QStringLiteral("op"), int(s.op)},
                                  {QStringLiteral("toolFactor"), s.toolFactor},
                                  {QStringLiteral("xyAllow"), s.xyAllow},
                                  {QStringLiteral("zAllow"), s.zAllow},
                                  {QStringLiteral("stepOverPct"), s.stepOverPct},
                                  {QStringLiteral("stepDown"), s.stepDown},
                                  {QStringLiteral("enabled"), s.enabled}});
        o[QStringLiteral("steps")] = sa;
        ma.append(o);
    }
    root[QStringLiteral("mills")] = ma;
    QJsonObject op;
    op[QStringLiteral("spotAlways")] = opt.spotAlways;
    op[QStringLiteral("spotMinDia")] = opt.spotMinDia;
    op[QStringLiteral("chamferHoles")] = opt.chamferHoles;
    op[QStringLiteral("holeChamfer")] = opt.holeChamfer;
    op[QStringLiteral("peckLD")] = opt.peckLD;
    op[QStringLiteral("helicalIfNoDrill")] = opt.helicalIfNoDrill;
    op[QStringLiteral("faceTop")] = opt.faceTop;
    op[QStringLiteral("chamferEdges")] = opt.chamferEdges;
    op[QStringLiteral("edgeChamfer")] = opt.edgeChamfer;
    op[QStringLiteral("drillTol")] = opt.drillTol;
    op[QStringLiteral("orderByTool")] = opt.orderByTool;
    root[QStringLiteral("options")] = op;
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

bool RuleSet::fromJson(const QByteArray &data, QString *error) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (!doc.isObject()) {
        if (error) *error = pe.errorString();
        return false;
    }
    const QJsonObject root = doc.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String("FURCAM-STRATEJI")) {
        if (error) *error = QStringLiteral("FurCam strateji dosyası değil.");
        return false;
    }
    RuleSet r;
    for (const QJsonValue &v : root.value(QStringLiteral("holes")).toArray()) {
        const QJsonObject o = v.toObject();
        HoleRule h;
        h.name = o.value(QStringLiteral("name")).toString();
        h.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        h.dMin = o.value(QStringLiteral("dMin")).toDouble();
        h.dMax = o.value(QStringLiteral("dMax")).toDouble(25);
        h.depthMode = std::clamp(o.value(QStringLiteral("depthMode")).toInt(), 0, 2);
        for (const QJsonValue &sv : o.value(QStringLiteral("steps")).toArray()) {
            const QJsonObject so = sv.toObject();
            HoleStep s;
            s.kind = HoleKind(std::clamp(so.value(QStringLiteral("kind")).toInt(), 0, int(HoleKind::Helical)));
            s.diaMode = DiaMode(std::clamp(so.value(QStringLiteral("diaMode")).toInt(), 0, int(DiaMode::TapDrill)));
            s.value = so.value(QStringLiteral("value")).toDouble();
            s.enabled = so.value(QStringLiteral("enabled")).toBool(true);
            h.steps.push_back(s);
        }
        r.holes.push_back(h);
    }
    for (const QJsonValue &v : root.value(QStringLiteral("mills")).toArray()) {
        const QJsonObject o = v.toObject();
        MillRule m;
        m.name = o.value(QStringLiteral("name")).toString();
        m.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        m.type = Feature::Type(std::clamp(o.value(QStringLiteral("type")).toInt(), 0, int(Feature::OuterContour)));
        for (const QJsonValue &sv : o.value(QStringLiteral("steps")).toArray()) {
            const QJsonObject so = sv.toObject();
            MillStep s;
            s.kind = MillKind(std::clamp(so.value(QStringLiteral("kind")).toInt(), 0, int(MillKind::Floor)));
            s.op = OpType(so.value(QStringLiteral("op")).toInt(int(OpType::Pocket2D)));
            s.toolFactor = so.value(QStringLiteral("toolFactor")).toDouble(0.6);
            s.xyAllow = so.value(QStringLiteral("xyAllow")).toDouble();
            s.zAllow = so.value(QStringLiteral("zAllow")).toDouble();
            s.stepOverPct = so.value(QStringLiteral("stepOverPct")).toDouble(45);
            s.stepDown = so.value(QStringLiteral("stepDown")).toDouble(2);
            s.enabled = so.value(QStringLiteral("enabled")).toBool(true);
            m.steps.push_back(s);
        }
        r.mills.push_back(m);
    }
    const QJsonObject op = root.value(QStringLiteral("options")).toObject();
    Options d;
    r.opt.spotAlways = op.value(QStringLiteral("spotAlways")).toBool(d.spotAlways);
    r.opt.spotMinDia = op.value(QStringLiteral("spotMinDia")).toDouble(d.spotMinDia);
    r.opt.chamferHoles = op.value(QStringLiteral("chamferHoles")).toBool(d.chamferHoles);
    r.opt.holeChamfer = op.value(QStringLiteral("holeChamfer")).toDouble(d.holeChamfer);
    r.opt.peckLD = op.value(QStringLiteral("peckLD")).toDouble(d.peckLD);
    r.opt.helicalIfNoDrill = op.value(QStringLiteral("helicalIfNoDrill")).toBool(d.helicalIfNoDrill);
    r.opt.faceTop = op.value(QStringLiteral("faceTop")).toBool(d.faceTop);
    r.opt.chamferEdges = op.value(QStringLiteral("chamferEdges")).toBool(d.chamferEdges);
    r.opt.edgeChamfer = op.value(QStringLiteral("edgeChamfer")).toDouble(d.edgeChamfer);
    r.opt.drillTol = op.value(QStringLiteral("drillTol")).toDouble(d.drillTol);
    r.opt.orderByTool = op.value(QStringLiteral("orderByTool")).toBool(d.orderByTool);
    *this = std::move(r);
    return true;
}

// ---- Planlama ----
namespace {

struct Planner {
    const std::vector<Feature> &feats;
    const ToolLibrary &lib;
    const RuleSet &rules;
    Plan plan;

    void missing(const QString &s) {
        if (!plan.missing.contains(s)) plan.missing << s;
    }

    const Tool *byType(std::initializer_list<ToolType> types, double dia, double tol) const {
        const Tool *best = nullptr;
        for (const Tool &t : lib.tools)
            if (std::find(types.begin(), types.end(), t.type) != types.end() && std::abs(t.diameter - dia) <= tol)
                if (!best || std::abs(t.diameter - dia) < std::abs(best->diameter - dia)) best = &t;
        return best;
    }

    // En büyük uygun freze: çap <= hedef (yoksa en dar genişliğe sığan en küçük)
    const Tool *mill(double target, double width, bool ballOk, bool preferBall, double depth) const {
        const Tool *best = nullptr;
        auto score = [&](const Tool &t) {
            double s = t.diameter;
            if (preferBall && t.type == ToolType::BallEndMill) s += 1000;
            if (!preferBall && t.type == ToolType::BullNose) s -= 200;  // 2D'de köşe radyuslu tabanda radyus bırakır
            if (t.stickout + 1e-6 < depth) s -= 500;  // boyu yetmeyen takım son seçenek
            return s;
        };
        for (const Tool &t : lib.tools) {
            if (!isMillTool(t.type, ballOk) || t.diameter > target + 1e-6 || t.diameter >= width * 0.95) continue;
            if (!best || score(t) > score(*best)) best = &t;
        }
        if (best) return best;
        for (const Tool &t : lib.tools) {
            if (!isMillTool(t.type, ballOk) || t.diameter >= width * 0.95) continue;
            if (!best || t.diameter < best->diameter) best = &t;
        }
        return best;
    }

    // Aynı türde, aynı takımla ve aynı ayarla yapılan işlemler birleşir
    void add(PlannedOp p, int feature, bool sameDepthOnly) {
        for (PlannedOp &q : plan.ops) {
            if (q.type != p.type || q.toolNumber != p.toolNumber || q.stage != p.stage || q.holeStrategy != p.holeStrategy ||
                std::abs(q.peck - p.peck) > 1e-6 || q.fixedDepth != p.fixedDepth || std::abs(q.depth - p.depth) > 1e-6 ||
                std::abs(q.xyAllow - p.xyAllow) > 1e-6 || std::abs(q.zAllow - p.zAllow) > 1e-6 ||
                std::abs(q.stepOverPct - p.stepOverPct) > 1e-6 || std::abs(q.stepDown - p.stepDown) > 1e-6 || q.side != p.side ||
                std::abs(q.chamferWidth - p.chamferWidth) > 1e-6 || q.name != p.name)
                continue;
            if (p.fixedDepth && std::abs(q.topZ - p.topZ) > 1e-3) continue;
            if (sameDepthOnly && !q.features.empty()) {
                const Feature &a = feats[size_t(q.features.front())], &b = feats[size_t(feature)];
                if (std::abs(a.topZ - b.topZ) > 1e-3 || std::abs(a.bottomZ - b.bottomZ) > 1e-3) continue;
            }
            if (feature >= 0) q.features.push_back(feature);
            return;
        }
        if (feature >= 0) p.features = {feature};
        plan.ops.push_back(std::move(p));
    }

    void hole(int fi) {
        const Feature &f = feats[size_t(fi)];
        const double d = f.diameter, depth = std::max(0.0, f.topZ - f.bottomZ);
        const HoleRule *rule = nullptr;
        for (const HoleRule &r : rules.holes) {
            if (!r.enabled || d < r.dMin - 1e-6 || d > r.dMax + 1e-6) continue;
            if ((r.depthMode == 1 && !f.through) || (r.depthMode == 2 && f.through)) continue;
            // Kılavuz kuralı yalnız kılavuz matkabı çapındaki deliklere uyar
            const bool hasTap = std::any_of(r.steps.begin(), r.steps.end(), [](const HoleStep &s) { return s.enabled && s.diaMode == DiaMode::TapDrill; });
            if (hasTap && tapForDrill(d) <= 0) continue;
            rule = &r;
            break;
        }
        if (!rule) {
            plan.notes << QStringLiteral("Ø%1 delik: uyan kural yok, atlandı.").arg(num(d));
            return;
        }
        const Options &o = rules.opt;
        bool chamfered = false;
        for (const HoleStep &s : rule->steps) {
            if (!s.enabled) continue;
            PlannedOp p;
            p.type = OpType::Drilling;
            switch (s.kind) {
            case HoleKind::Spot: {
                if (!o.spotAlways || (o.spotMinDia > 0 && d < o.spotMinDia - 1e-6)) break;
                const Tool *t = nullptr;
                for (const Tool &c : lib.tools)
                    if (c.type == ToolType::CenterDrill && (!t || c.diameter > t->diameter)) t = &c;
                if (!t) {
                    missing(QStringLiteral("Punta matkabı"));
                    break;
                }
                const double half = std::clamp(t->pointAngle, 60.0, 150.0) / 2.0 * kPi / 180.0;
                const double sd = std::min(d, t->diameter) / 2.0;
                p.stage = 10;
                p.toolNumber = t->number;
                p.fixedDepth = true;
                p.topZ = f.topZ;
                p.depth = s.value > 0 ? s.value : std::max(0.3, std::round(sd / std::tan(half) * 100) / 100);
                p.name = QStringLiteral("Punta (Ø%1 delik)").arg(num(d));
                add(p, fi, false);
                break;
            }
            case HoleKind::Drill:
            case HoleKind::Helical: {
                const double target = s.diaMode == DiaMode::Fixed ? s.value : s.diaMode == DiaMode::FeatureOffset ? d + s.value : d;
                const Tool *t = s.kind == HoleKind::Drill ? byType({ToolType::Drill}, target, o.drillTol) : nullptr;
                if (t) {
                    p.stage = 20;
                    p.toolNumber = t->number;
                    const bool peck = depth > o.peckLD * t->diameter;
                    p.holeStrategy = peck ? 1 : 0;
                    p.peck = peck ? std::max(1.0, std::round(t->diameter)) : 0;
                    p.name = QStringLiteral("Delik Ø%1").arg(num(t->diameter));
                    add(p, fi, false);
                    break;
                }
                if (s.kind == HoleKind::Drill && !o.helicalIfNoDrill) {
                    missing(QStringLiteral("Ø%1 matkap").arg(num(target)));
                    break;
                }
                const Tool *m = mill(target * 0.8, target, false, false, depth);
                if (!m || m->diameter < target * 0.1) {
                    missing(QStringLiteral("Ø%1 matkap (ya da Ø%2-%3 parmak freze)").arg(num(target), num(target * 0.5), num(target * 0.8)));
                    break;
                }
                p.stage = 20;
                p.toolNumber = m->number;
                if (m->diameter >= target * 0.5 - 1e-6) {
                    // Takım yarıçaptan büyük: helisel iniş ortada göbek bırakmaz
                    p.holeStrategy = 4;
                    p.name = QStringLiteral("Helisel Ø%1").arg(num(target));
                    add(p, fi, false);
                } else {
                    // Küçük takımla daire cep (helisel ortada göbek bırakırdı)
                    p.type = OpType::Pocket2D;
                    p.side = ContourSide::Inside;
                    p.stepOverPct = 45;
                    p.stepDown = std::max(0.5, m->diameter / 2.0);
                    p.name = QStringLiteral("Daire cep Ø%1").arg(num(target));
                    add(p, fi, true);
                }
                break;
            }
            case HoleKind::Ream:
            case HoleKind::Bore: {
                const double target = s.diaMode == DiaMode::Fixed ? s.value : s.diaMode == DiaMode::FeatureOffset ? d + s.value : d;
                const bool ream = s.kind == HoleKind::Ream;
                const Tool *t = ream ? byType({ToolType::Reamer}, target, 0.02) : byType({ToolType::Boring}, target, target * 0.5);
                if (!t) {
                    missing(QStringLiteral("Ø%1 %2").arg(num(target), ream ? QStringLiteral("rayba") : QStringLiteral("bara")));
                    break;
                }
                p.stage = 30;
                p.toolNumber = t->number;
                p.holeStrategy = ream ? 2 : 3;
                p.name = QStringLiteral("%1 Ø%2").arg(ream ? QStringLiteral("Rayba") : QStringLiteral("Bara"), num(target));
                add(p, fi, false);
                break;
            }
            case HoleKind::Tap: {
                double pitch = 0;
                const double nom = s.diaMode == DiaMode::Fixed ? s.value : tapForDrill(d, &pitch);
                if (nom <= 0) break;
                const Tool *t = byType({ToolType::Tap}, nom, 0.05);
                if (!t) {
                    missing(QStringLiteral("M%1 kılavuz").arg(num(nom)));
                    break;
                }
                p.stage = 40;
                p.toolNumber = t->number;
                p.name = QStringLiteral("Kılavuz M%1").arg(num(nom));
                add(p, fi, false);
                break;
            }
            case HoleKind::Chamfer:
                chamfered = true;
                chamfer(fi, d, s.value > 0 ? s.value : o.holeChamfer, ContourSide::Inside);
                break;
            }
        }
        if (o.chamferHoles && !chamfered && f.steps.isEmpty()) chamfer(fi, d, o.holeChamfer, ContourSide::Inside);
    }

    // Kademeli deliğin geniş ağzı. Havuz: düz tabanlı parmak freze; havşa: açısı uyan havşa / pah takımı
    void stepBore(int fi) {
        const Feature &f = feats[size_t(fi)];
        const double D = f.diameter, depth = std::max(0.0, f.topZ - f.bottomZ);
        PlannedOp p;
        p.type = OpType::Drilling;
        p.stage = 25;
        if (f.coneAngle > 0) {
            const Tool *plunge = nullptr;
            for (const Tool &c : lib.tools) {
                if (c.type != ToolType::Chamfer && c.type != ToolType::Countersink) continue;
                if (std::abs(c.pointAngle - f.coneAngle) > 1.0 || c.smallDiameter >= f.innerDiameter) continue;
                if (c.diameter >= D - 0.01 && (!plunge || c.diameter < plunge->diameter)) plunge = &c;
            }
            const double t = std::tan(f.coneAngle / 2 * kPi / 180.0);
            p.name = QStringLiteral("Havşa Ø%1").arg(num(D));
            if (plunge) {
                p.toolNumber = plunge->number;
                p.fixedDepth = true;
                p.topZ = f.topZ;
                p.depth = std::round((D - plunge->smallDiameter) / 2 / t * 1000) / 1000;  // uç düzlüğü varsa o kadar az
                add(p, fi, false);
            } else
                missing(QStringLiteral("Ø%1 %2° havşa").arg(num(D), num(f.coneAngle)));
            return;
        }
        // orta delik önceden delindiği için takım yalnız aradaki halkayı kapsamalı
        const Tool *m = mill(D * 0.8, D, false, false, depth);
        if (!m) {
            missing(QStringLiteral("Ø%1 havuz için Ø%2 altı parmak freze").arg(num(D), num(D * 0.95)));
            return;
        }
        p.toolNumber = m->number;
        p.name = QStringLiteral("Havuz Ø%1").arg(num(D));
        if (m->diameter >= D * 0.5 - 1e-6 || m->diameter >= (D - f.innerDiameter) / 2 + 0.2) {
            p.holeStrategy = 4;
            add(p, fi, false);
        } else {
            p.type = OpType::Pocket2D;
            p.side = ContourSide::Inside;
            p.stepOverPct = 45;
            p.stepDown = std::max(0.5, m->diameter / 2.0);
            add(p, fi, true);
        }
    }

    void chamfer(int fi, double edgeDia, double width, ContourSide side) {
        const Tool *t = nullptr;
        for (const Tool &c : lib.tools) {
            if (c.type != ToolType::Chamfer && c.type != ToolType::Countersink) continue;
            // Delikte takımın ucu deliğe girmeli
            if (side == ContourSide::Inside && edgeDia > 0 && c.smallDiameter >= edgeDia) continue;
            if (!t || c.diameter > t->diameter) t = &c;
        }
        if (!t) {
            missing(QStringLiteral("Pah frezesi"));
            return;
        }
        PlannedOp p;
        p.type = OpType::Chamfer2D;
        p.stage = 60;
        p.toolNumber = t->number;
        p.side = side;
        p.chamferWidth = width;
        p.name = QStringLiteral("Pah %1").arg(num(width));
        add(p, fi, false);
    }

    void millFeature(int fi) {
        const Feature &f = feats[size_t(fi)];
        const MillRule *rule = nullptr;
        for (const MillRule &r : rules.mills)
            if (r.enabled && r.type == (f.variant == Feature::FreeIsland ? Feature::Cavity : f.type)) {
                rule = &r;
                break;
            }
        if (!rule) return;
        const bool outside = f.type == Feature::OuterContour || f.type == Feature::Island;
        const double width = outside ? 1e9 : inscribedDiameter(f.boundary, f.islands);
        const double depth = std::max(0.0, f.topZ - f.bottomZ);
        const QString what = f.variant == Feature::Plain ? rule->name : f.typeName();
        if (f.variant == Feature::ContourOnly)
            plan.notes << QStringLiteral("%1: ortadaki parça kopar, kontur işlemine tutma köprüsü ekleyin.").arg(f.describe());
        if (!outside && width < 0.5) {
            plan.notes << QStringLiteral("%1: çok dar, atlandı.").arg(f.describe());
            return;
        }
        for (const MillStep &s : rule->steps) {
            if (!s.enabled) continue;
            const bool surf3D = s.op == OpType::ZConstFinish || s.op == OpType::ParallelFinish || s.op == OpType::Scallop;
            // Dış konturda genişlik sınırı yok: katsayı 20 mm'lik takıma göre
            const double target = outside ? 20.0 * s.toolFactor / 0.6 : width * s.toolFactor;
            const Tool *t = mill(target, width, surf3D || f.type == Feature::Cavity, surf3D, depth);
            if (!t) {
                missing(QStringLiteral("Ø%1 altı parmak freze (%2)").arg(num(std::min(width * 0.95, target)), rule->name));
                continue;
            }
            if (t->stickout + 1e-6 < depth)
                plan.notes << QStringLiteral("%1: T%2 boyu (%3) derinliğe (%4) yetmiyor.").arg(rule->name).arg(t->number).arg(num(t->stickout), num(depth));
            PlannedOp p;
            p.type = f.variant == Feature::ContourOnly && s.op == OpType::Pocket2D ? OpType::Contour2D : s.op;
            p.toolOutside = f.variant == Feature::FreeIsland;
            p.stage = s.kind == MillKind::Rough ? 1 : 2;
            p.toolNumber = t->number;
            p.xyAllow = s.xyAllow;
            p.zAllow = s.zAllow;
            p.stepOverPct = s.stepOverPct;
            p.stepDown = s.stepDown > 0 ? s.stepDown : std::max(0.5, t->diameter / 2.0);
            p.side = outside ? ContourSide::Outside : ContourSide::Inside;
            p.name = QStringLiteral("%1 %2").arg(what, millKindName(s.kind).toLower());
            add(p, fi, s.op == OpType::Pocket2D || s.op == OpType::Contour2D);
        }
        if (rules.opt.chamferEdges && (f.type == Feature::Pocket || f.type == Feature::OuterContour))
            chamfer(fi, 0, rules.opt.edgeChamfer, outside ? ContourSide::Outside : ContourSide::Inside);
    }
};

} // namespace

Plan planFeatures(const std::vector<Feature> &features, const std::vector<int> &selection, const ToolLibrary &tools, const RuleSet &rules,
                  double stockTop, double modelTop) {
    Planner pl{features, tools, rules, {}};
    std::vector<int> idx = selection;
    if (idx.empty())
        for (int i = 0; i < int(features.size()); ++i) idx.push_back(i);
    // seçili kademeli deliğin havuzu / havşası da birlikte
    for (size_t k = 0, n = idx.size(); k < n; ++k)
        if (idx[k] >= 0 && idx[k] < int(features.size()) && features[size_t(idx[k])].type == Feature::Hole && features[size_t(idx[k])].group)
            for (int i = 0; i < int(features.size()); ++i)
                if (features[size_t(i)].type == Feature::StepBore && features[size_t(i)].group == features[size_t(idx[k])].group && std::find(idx.begin(), idx.end(), i) == idx.end()) idx.push_back(i);
    if (rules.opt.faceTop && stockTop > modelTop + 0.01) {
        const Tool *t = nullptr;
        for (const Tool &c : tools.tools)
            if (c.type == ToolType::FaceMill && (!t || c.diameter > t->diameter)) t = &c;
        if (!t)
            for (const Tool &c : tools.tools)
                if ((c.type == ToolType::FlatEndMill || c.type == ToolType::BullNose) && (!t || c.diameter > t->diameter)) t = &c;
        if (t) {
            PlannedOp p;
            p.type = OpType::Facing;
            p.stage = 0;
            p.toolNumber = t->number;
            p.name = QStringLiteral("Yüzey frezeleme");
            pl.plan.ops.push_back(p);
        } else {
            pl.missing(QStringLiteral("Yüzey frezesi"));
        }
    }
    for (int fi : idx) {
        if (fi < 0 || fi >= int(features.size())) continue;
        if (features[size_t(fi)].type == Feature::Hole) pl.hole(fi);
        else if (features[size_t(fi)].type == Feature::StepBore) pl.stepBore(fi);
        else if (features[size_t(fi)].type != Feature::Flat) pl.millFeature(fi);
    }
    sortPlan(pl.plan, rules);
    for (PlannedOp &p : pl.plan.ops) {
        if (!p.features.empty()) p.name += QStringLiteral(" × %1").arg(p.features.size());
        if (const Tool *t = tools.find(p.toolNumber))
            p.toolText = QStringLiteral("%1Ø%2  %3").arg(toolNumberPrefix(t->number), num(t->diameter), t->name.isEmpty() ? toolTypeName(t->type) : t->name);
    }
    return pl.plan;
}

void sortPlan(Plan &plan, const RuleSet &rules) {
    std::stable_sort(plan.ops.begin(), plan.ops.end(), [&](const PlannedOp &a, const PlannedOp &b) {
        if (a.indexA != b.indexA) return a.indexA < b.indexA;  // her yüz bitince tabla döner
        if (a.stage != b.stage) return a.stage < b.stage;
        if (rules.opt.orderByTool && a.toolNumber != b.toolNumber) return a.toolNumber < b.toolNumber;
        return false;
    });
}

} // namespace strat
