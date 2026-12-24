// Yayın öncesi sınama: örnek parçaların NC kodu, saklanan özetle (tests/data/nc-ozet.txt) karşılaştırılır. Bir sürüm
// takım yollarını istemeden değiştirirse burada görülür. Değişiklik bilerek yapıldıysa özet yenilenir:
//   FURCAM_GOLDEN_WRITE=1 furcam_golden_tests      (farkı git diff ile kontrol edin)
#include "Features.h"
#include "Geometry2D.h"
#include "Lathe.h"
#include "LatheFeatures.h"
#include "LatheStrategy.h"
#include "Material.h"
#include "NcReader.h"
#include "Operations.h"
#include "PostM80.h"
#include "TestParts.h"
#include "WireEdm.h"

#include <QFile>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

namespace {

struct Row {
    QString key;
    double value = 0;
};
std::vector<Row> g_rows;
int g_fail = 0;

void add(const QString &program, const QString &what, double v) { g_rows.push_back({program + QLatin1Char('.') + what, v}); }

void record(const QString &name, const QString &code, nc::Dialect d) {
    if (code.isEmpty()) {
        std::fprintf(stderr, "HATA %s: kod boş\n", qPrintable(name));
        ++g_fail;
        return;
    }
    const nc::Program p = nc::read(code, d);
    if (p.count(nc::Issue::Error)) {
        std::fprintf(stderr, "HATA %s: kodda %d hata\n", qPrintable(name), p.count(nc::Issue::Error));
        ++g_fail;
    }
    add(name, QStringLiteral("satir"), p.lines);
    add(name, QStringLiteral("kesme"), p.feedLength);
    add(name, QStringLiteral("bosta"), p.rapidLength);
    add(name, QStringLiteral("sure"), p.seconds);
    for (int k = 0; k < 3; ++k) {
        add(name, QStringLiteral("min%1").arg(QLatin1Char("XYZ"[k])), double(p.cutBounds.min[k]));
        add(name, QStringLiteral("max%1").arg(QLatin1Char("XYZ"[k])), double(p.cutBounds.max[k]));
    }
    std::map<QString, int> codes;  // hareket dışı kodlar: çevrimler, M kodları, takım çağrıları
    static const QRegularExpression word(QStringLiteral("\\b([GMT])0*(\\d+)"));
    for (QString line : code.split(QLatin1Char('\n'))) {
        line.remove(QRegularExpression(QStringLiteral("\\([^)]*\\)")));
        for (auto it = word.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            const int n = m.captured(2).toInt();
            if (m.captured(1) == QLatin1String("G") && n <= 3) continue;
            ++codes[m.captured(1) + QString::number(n)];
        }
    }
    for (const auto &[c, n] : codes) add(name, c, n);
}

struct MillOp {
    OpType type;
    int tool;
    std::vector<Feature::Type> on;  // boş: tüm model
    void (*set)(OpParams &) = nullptr;
};

void mill(const QString &name, TestPart part, const std::vector<MillOp> &list) {
    const Mesh mesh = makeTestPart(part, 0.5);
    const auto feats = filterFeatures(recognizeFeatures(mesh), FeatureSearchOptions());
    const ToolLibrary lib = ToolLibrary::defaults();
    MachiningContext ctx;
    ctx.mesh = &mesh;
    ctx.model = mesh.bounds();
    ctx.stock = ctx.model;
    ctx.stock.min -= QVector3D(2, 2, 0);
    ctx.stock.max += QVector3D(2, 2, 1);
    ctx.tools = &lib;
    ctx.features = &feats;
    std::vector<Operation> ops;
    for (const MillOp &m : list) {
        Operation o;
        o.type = m.type;
        o.name = QStringLiteral("islem %1").arg(ops.size() + 1);
        o.p = defaultParams(m.type, ctx);
        o.p.toolNumber = m.tool;
        for (int i = 0; i < int(feats.size()); ++i)
            if (std::find(m.on.begin(), m.on.end(), feats[size_t(i)].type) != m.on.end()) o.p.features.push_back(i);
        if (m.set) m.set(o.p);
        if (!lib.find(m.tool) || !computeOperation(o, ctx) || o.path.empty()) {
            std::fprintf(stderr, "HATA %s: %d. işlem hesaplanmadı: %s\n", qPrintable(name), int(ops.size()) + 1, qPrintable(o.warnings.join(QStringLiteral("; "))));
            ++g_fail;
            continue;
        }
        ops.push_back(std::move(o));
    }
    std::vector<const Operation *> ptr;
    for (const Operation &o : ops) ptr.push_back(&o);
    PostOptions po;
    po.programName = name.toUpper();
    po.workOrigin = QVector3D(ctx.stock.center().x(), ctx.stock.center().y(), ctx.stock.max.z());
    QStringList w;
    record(name, postMitsubishiM80(ptr, lib, po, &w), nc::Dialect::Mill);
}

void turn(const QString &name, const Mesh &part, double dia, double len) {
    using namespace lathe;
    Job job;
    QString err;
    if (!extractProfile(part, job.setup, job.profile, &err)) {
        std::fprintf(stderr, "HATA %s: %s\n", qPrintable(name), qPrintable(err));
        ++g_fail;
        return;
    }
    job.stock.diameter = dia;
    job.stock.length = len;
    job.stock.faceAllow = 1;
    job.stock.grip = 30;
    const AutoPlan p = planLatheAuto(job, findLatheFeatures(job, nullptr, LatheFeatureOptions()), standardCatalog(), AutoRules());
    job.tools = p.tools;
    for (const AutoRow &r : p.rows)
        if (r.ok) job.ops.push_back(r.op);
    record(name, postFanuc(job, PostSettings()), nc::Dialect::Lathe);
}

void wireCut(const QString &name, wire::CutKind kind) {
    Drawing2D d;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {QPointF(0, 0), QPointF(40, 0), QPointF(40, 25), QPointF(0, 25)};
    d.items.push_back(sq);
    Polyline2D c;
    c.isCircle = c.closed = true;
    c.center = QPointF(70, 10);
    c.diameter = 12;
    appendArc(c.pts, c.center, 6, 0, 2 * 3.14159265358979323846, true, 0.01);
    d.items.push_back(c);
    wire::Settings s;
    s.programName = name.toUpper();
    s.kind = kind;
    const auto cuts = wire::plan(d, s);
    record(name, wire::post(cuts, s), nc::Dialect::Wire);
}

// Aynı sayılan fark: sistemler arası yuvarlama küçük farklar yapar, gerçek değişiklik bunun dışında kalır
bool close(const QString &key, double a, double b) {
    const QString w = key.section(QLatin1Char('.'), -1);
    const double d = std::abs(a - b);
    if (w.startsWith(QLatin1String("min")) || w.startsWith(QLatin1String("max"))) return d <= 0.03;
    if (w == QLatin1String("satir")) return d <= std::max(2.0, 0.03 * std::abs(a));
    if (w == QLatin1String("kesme") || w == QLatin1String("sure")) return d <= std::max(0.5, 0.01 * std::abs(a));
    if (w == QLatin1String("bosta")) return d <= std::max(1.0, 0.03 * std::abs(a));
    return d < 0.5;  // kod sayıları birebir
}

}  // namespace

int main(int argc, char **argv) {
#ifndef _WIN32
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
#else
    (void)argc;
    (void)argv;
#endif
    using F = Feature;
    mill(QStringLiteral("kalip-plakasi"), TestPart::MoldPlate,
         {{OpType::Facing, 1, {}},
          {OpType::AdaptiveRough, 2, {F::Pocket}},
          {OpType::Pocket2D, 2, {F::Pocket}},
          {OpType::Drilling, 4, {F::Hole}, [](OpParams &p) { p.cycle = DrillCycle::Peck; }}});
    mill(QStringLiteral("yarim-kure"), TestPart::HemisphereCavity,
         {{OpType::ZLevelRough, 1, {}}, {OpType::ZConstFinish, 3, {}}, {OpType::ParallelFinish, 3, {}, [](OpParams &p) { p.stepOverPct = 10; }}});
    mill(QStringLiteral("maca"), TestPart::Core, {{OpType::AdaptiveRough, 1, {}}, {OpType::RestRough, 2, {}, [](OpParams &p) { p.refToolNumber = 1; }}, {OpType::Scallop, 3, {}, [](OpParams &p) { p.stepOverPct = 12; }}});
    turn(QStringLiteral("mil"), lathe::makeTestShaft(), 55, 130);
    wireCut(QStringLiteral("tel-matris"), wire::CutKind::Die);
    wireCut(QStringLiteral("tel-zimba"), wire::CutKind::Punch);

    const QString file = QStringLiteral(FURCAM_GOLDEN);
    if (qEnvironmentVariableIsSet("FURCAM_GOLDEN_WRITE")) {
        QFile f(file);
        if (g_fail || !f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 1;
        for (const Row &r : g_rows) f.write((r.key + QLatin1Char(' ') + QString::number(r.value, 'f', 3) + QLatin1Char('\n')).toUtf8());
        std::printf("%zu değer yazıldı\n", g_rows.size());
        return 0;
    }
    std::map<QString, double> want;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "HATA: %s okunamadı\n", qPrintable(file));
        return 1;
    }
    for (const QString &l : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) want[l.section(QLatin1Char(' '), 0, 0)] = l.section(QLatin1Char(' '), 1, 1).toDouble();
    for (const Row &r : g_rows) {
        const auto it = want.find(r.key);
        if (it == want.end() || !close(r.key, it->second, r.value)) {
            ++g_fail;
            std::fprintf(stderr, "FARK %s: önceki %s, şimdi %.3f\n", qPrintable(r.key), it == want.end() ? "yok" : qPrintable(QString::number(it->second, 'f', 3)), r.value);
        }
        if (it != want.end()) want.erase(it);
    }
    for (const auto &[k, v] : want) {
        ++g_fail;
        std::fprintf(stderr, "FARK %s: önceki %.3f, şimdi yok\n", qPrintable(k), v);
    }
    if (g_fail) {
        std::fprintf(stderr, "NC kodu önceki sürümden farklı: %d fark. Bilerek değiştiyse FURCAM_GOLDEN_WRITE=1 ile özeti yenileyin.\n", g_fail);
        return 1;
    }
    std::printf("NC kodları önceki sürümle aynı (%zu değer)\n", g_rows.size());
    return 0;
}
