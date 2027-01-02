#include <QTemporaryFile>
// FurCAM çekirdek testleri: STL okuma/yazma, ham parça, G54, takım doğrulama, test parçaları.
#include <QRegularExpression>
#include <QSet>
#include <functional>
#include "ToolFromModel.h"
#include "JobArchive.h"
#include "Trial.h"
#include <QRegularExpression>
#include "ZipFile.h"
#include <QtEndian>
#include "OpMemoryLathe.h"
#include "OpMemoryMill.h"
#include "NcReader.h"
#include "Adaptive.h"
#include "Checks.h"
#include "Features.h"
#include "Geometry2D.h"
#include "HeightMap.h"
#include "Lathe.h"
#include "Lathe3D.h"
#include "LatheMilled.h"
#include "MachineModel.h"
#include "MillMachine.h"
#include "LatheFeatures.h"
#include "LatheStrategy.h"
#include "LatheSpecial.h"
#include "LatheProject.h"
#include "ImageRelief.h"
#include "Material.h"
#include "Mesh.h"
#include "Operations.h"
#include "PathTransform.h"
#include "WireClamp.h"
#include "WireEdm.h"
#include "WireDbFind.h"
#include "CadImport.h"
#include <QElapsedTimer>
#include "SurfaceSelect.h"
#include "StrategyRules.h"
#include "PathFit.h"
#include "PostM80.h"

#include <QGuiApplication>
#include "Simulation.h"
#include "RotarySim.h"
#include "SimSurface.h"
#include "ToolMesh.h"
#include "TopDepth.h"
#include "ProjectIO.h"
#include "StockBody.h"
#include "PartLayout.h"
#include "PathEdit.h"
#include "Measure.h"
#include "UpdateInfo.h"
#include "ToolLife.h"
#include "Costing.h"
#include "NcDiff.h"
#include "SafeFile.h"
#include "Backup.h"
#include "FeatureMatch.h"
#include <QSettings>
#include "WireSim.h"
#include "WireSimNc.h"
#include <QPolygonF>
#include <QLineF>
#include "Thumbnail.h"
#include "Stock.h"
#include "TestParts.h"
#include "Tool.h"

#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonObject>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <cstdio>
#include <cstdlib>

static int g_fail = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "HATA %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_fail;                                                        \
        }                                                                    \
    } while (0)

static bool near(double a, double b, double eps = 1e-3) { return std::abs(a - b) < eps; }

static void testAsciiStl(const QString &dir) {
    const QString p = dir + "/kup.stl";
    QFile f(p);
    f.open(QIODevice::WriteOnly);
    f.write("solid test\n"
            "facet normal 0 0 1\n outer loop\n  vertex 0 0 0\n  vertex 10 0 0\n  vertex 10 20 5\n endloop\nendfacet\n"
            "facet normal 0 0 1\n outer loop\n  vertex 0 0 0\n  vertex 10 20 5\n  vertex -3 20 5\n endloop\nendfacet\n"
            "endsolid test\n");
    f.close();
    Mesh m;
    QString err;
    CHECK(m.loadStl(p, &err));
    CHECK(m.triangles.size() == 2);
    const Bounds b = m.bounds();
    CHECK(near(b.min.x(), -3) && near(b.max.x(), 10));
    CHECK(near(b.max.y(), 20) && near(b.max.z(), 5));
}

static void testBinaryRoundTrip(const QString &dir) {
    Mesh m = makeTestPart(TestPart::HemisphereCavity, 4.0);
    CHECK(!m.empty());
    const QString p = dir + "/yarim_kure.stl";
    QString err;
    CHECK(m.saveStlBinary(p, &err));
    Mesh r;
    CHECK(r.loadStl(p, &err));
    CHECK(r.triangles.size() == m.triangles.size());
    const Bounds a = m.bounds(), b = r.bounds();
    CHECK(near(a.max.x(), b.max.x()) && near(a.min.z(), b.min.z()));
}

static void testBadStl(const QString &dir) {
    const QString p = dir + "/bozuk.stl";
    QFile f(p);
    f.open(QIODevice::WriteOnly);
    f.write("bu bir stl degil");
    f.close();
    Mesh m;
    QString err;
    CHECK(!m.loadStl(p, &err));
    CHECK(!err.isEmpty());
    CHECK(!m.loadStl(dir + "/olmayan.stl", &err));
}

static void testTestParts() {
    const Bounds h = makeTestPart(TestPart::HemisphereCavity).bounds();
    CHECK(near(h.size().x(), 120) && near(h.size().y(), 120) && near(h.max.z(), 40) && near(h.min.z(), 0));
    const Bounds s = makeTestPart(TestPart::SlopedPocket).bounds();
    CHECK(near(s.size().x(), 150) && near(s.size().y(), 100));
    const Bounds r = makeTestPart(TestPart::DeepRibs).bounds();
    CHECK(near(r.size().x(), 160) && near(r.max.z(), 50));
    // Yarım küre boşluğun tabanı 40 - 35 = 5 mm'de olmalı
    const Mesh hm = makeTestPart(TestPart::HemisphereCavity);
    bool floorFound = false;
    for (const auto &t : hm.triangles)
        for (const auto &v : t.v)
            if (near(v.x(), 60) && near(v.y(), 60) && near(v.z(), 5)) floorFound = true;
    CHECK(floorFound);
}

static void testStock() {
    Bounds model;
    model.expand({0, 0, 0});
    model.expand({100, 50, 30});
    Stock s;
    s.offsetXY = 2;
    s.offsetTop = 1;
    s.offsetBottom = 0;
    const Bounds b = s.box(model);
    CHECK(near(b.min.x(), -2) && near(b.max.x(), 102) && near(b.max.y(), 52) && near(b.max.z(), 31) && near(b.min.z(), 0));

    s.origin = OriginMode::TopCenter;
    QVector3D o = s.originPoint(model);
    CHECK(near(o.x(), 50) && near(o.y(), 25) && near(o.z(), 31));
    s.origin = OriginMode::TopFrontLeft;
    o = s.originPoint(model);
    CHECK(near(o.x(), -2) && near(o.y(), -2) && near(o.z(), 31));
    s.origin = OriginMode::BottomCenter;
    o = s.originPoint(model);
    CHECK(near(o.z(), 0));

    // Silindir kütük: çap 0 = model köşegeninden otomatik
    {
        Stock c;
        c.offsetXY = 2;
        c.shape = 1;
        QPointF cc;
        double r = 0;
        CHECK(c.cylinder(model, cc, r));
        CHECK(near(cc.x(), 50) && near(cc.y(), 25));
        CHECK(near(r, std::hypot(100.0, 50.0) / 2 + 2));
        const Bounds cb = c.box(model);
        CHECK(near(cb.max.x() - cb.min.x(), 2 * r) && near(cb.max.y() - cb.min.y(), 2 * r));
        c.diameter = 150;
        CHECK(c.cylinder(model, cc, r) && near(r, 75));
        c.shape = 0;
        CHECK(!c.cylinder(model, cc, r));
        MachiningContext k;
        k.stockCyl = true;
        k.stockC = {50, 25};
        k.stockR = 10;
        CHECK(k.inStockXY(55, 25) && !k.inStockXY(61, 25) && k.inStockXY(61, 25, 2));
    }
    MachineLimits m;
    CHECK(s.checkFits(model, m).isEmpty());
    Bounds big;
    big.expand({0, 0, 0});
    big.expand({1200, 100, 100});
    CHECK(!s.checkFits(big, m).isEmpty());
}

static void testTools(const QString &dir) {
    ToolLibrary lib = ToolLibrary::defaults();
    CHECK(lib.tools.size() >= 5);
    for (const Tool &t : lib.tools) {
        const QStringList e = t.validate();
        if (!e.isEmpty()) std::fprintf(stderr, "T%d: %s\n", t.number, qPrintable(e.join("; ")));
        CHECK(e.isEmpty());
    }

    Tool bad;
    bad.shankDiameter = 25;  // ER32 en fazla 20 mm
    CHECK(!bad.validate().isEmpty());
    Tool ball;
    ball.type = ToolType::BallEndMill;
    ball.diameter = 6;
    ball.cornerRadius = 1;
    CHECK(!ball.validate().isEmpty());
    ball.cornerRadius = 3;
    ball.shankDiameter = 6;
    CHECK(ball.validate().isEmpty());

    const QString p = dir + "/takimlar.json";
    QString err;
    CHECK(lib.save(p, &err));
    ToolLibrary r;
    CHECK(r.load(p, &err));
    CHECK(r.tools.size() == lib.tools.size());
    CHECK(r.tools[2].type == lib.tools[2].type && near(r.tools[2].cornerRadius, lib.tools[2].cornerRadius));
    CHECK(r.tools[0].holder.name == QStringLiteral("BT40 ER32"));
    CHECK(lib.nextFreeNumber() == 18);

    // v0.7 alanları: kaydet / yükle
    Tool x = lib.tools[0];
    x.type = ToolType::ThreadMill;
    x.offset = 31;
    x.groupCode = QStringLiteral("G1");
    x.codeNo = QStringLiteral("K-77");
    x.smallDiameter = 4.5;
    x.threadAngle = 55;
    x.pocket = 12;
    x.spindleCCW = true;
    x.defaultRpm = 9000;
    x.defaultFeed = 0.05;
    x.feedMode = FeedMode::PerRev;
    x.coolant = Coolant::Air;
    x.inchUnits = true;
    const Tool y = Tool::fromJson(x.toJson());
    CHECK(y.type == ToolType::ThreadMill && y.offset == 31 && y.groupCode == QStringLiteral("G1") && y.codeNo == QStringLiteral("K-77"));
    CHECK(near(y.smallDiameter, 4.5) && near(y.threadAngle, 55) && y.pocket == 12 && y.spindleCCW && y.defaultRpm == 9000);
    CHECK(y.feedMode == FeedMode::PerRev && y.coolant == Coolant::Air && y.inchUnits);
    CHECK(y.hOffset() == 31 && y.atcPocket() == 12);
    // Eski (v0.6) kayıt: yeni alanlar varsayılan
    const Tool old = Tool::fromJson(QJsonObject{{"number", 5}, {"name", "eski"}, {"type", 1}, {"diameter", 6.0}, {"cornerRadius", 3.0}});
    CHECK(old.offset == 0 && old.hOffset() == 5 && old.atcPocket() == 5 && old.coolant == Coolant::Flood && old.mountName == QStringLiteral("BT40 ER32"));
    // Kategoriler
    CHECK(toolCategory(ToolType::Reamer) == ToolCategory::Hole && toolCategory(ToolType::Probe) == ToolCategory::Probe);
    CHECK(toolCategory(ToolType::ThreadMill) == ToolCategory::Milling && toolCategory(ToolType::Nozzle) == ToolCategory::Additive);
    size_t total = 0;
    for (ToolCategory c : {ToolCategory::Milling, ToolCategory::Hole, ToolCategory::Probe, ToolCategory::Additive}) total += toolTypesIn(c).size();
    CHECK(total == static_cast<size_t>(ToolType::Count));
    CHECK(toolTypeNames().size() == static_cast<int>(ToolType::Count));
    // ATC uyarısı
    Tool far = lib.tools[0];
    far.number = 30;
    CHECK(far.warnings(24, 12000).isEmpty());  // magazin dizilimi tutulmaz: büyük T numarası uyarı vermez
    // Takıma özel kesme verisi öneriyi geçer, devir sınırı uygulanır
    Tool own = lib.tools[1];
    own.defaultRpm = 15000;
    own.defaultFeed = 0.1;
    own.feedMode = FeedMode::PerRev;
    const CuttingData cd = suggestCutting(own, MaterialGroup::Aluminium, 12000);
    CHECK(cd.rpm == 12000 && near(cd.feed, 1200));
}

static Tool ballTool(int n, double d) {
    Tool t;
    t.number = n;
    t.type = ToolType::BallEndMill;
    t.diameter = d;
    t.cornerRadius = d / 2;
    t.shankDiameter = d;
    t.fluteLength = 50;
    t.stickout = 60;
    return t;
}

// Hızlı CL haritası eski kaba kuvvet yöntemiyle bit bit aynı olmalı: düz, küre, radyuslu, V uç; paylı / paysız
static void testFastClMapExact() {
    const Mesh mold = makeTestPart(TestPart::MoldPlate, 0.5);
    const Mesh cav = makeTestPart(TestPart::HemisphereCavity, 0.5);
    std::vector<Tool> tools(5);
    tools[0].type = ToolType::FlatEndMill;
    tools[0].diameter = 10;
    tools[1].type = ToolType::BallEndMill;
    tools[1].diameter = 6;
    tools[2].type = ToolType::BullNose;
    tools[2].diameter = 12;
    tools[2].cornerRadius = 2;
    tools[3].type = ToolType::Engraver;
    tools[3].diameter = 6;
    tools[3].pointAngle = 60;
    tools[3].smallDiameter = 0.2;
    tools[4].type = ToolType::FlatEndMill;
    tools[4].diameter = 0.4;  // ızgaradan küçük takım
    int bad = 0;
    for (const Mesh *m : {&mold, &cav})
        for (double res : {0.25, 0.4})
            for (const Tool &t : tools)
                for (double al : {0.0, 0.3, -0.05}) {
                    const HeightMap h = HeightMap::fromMesh(*m, res, t.diameter / 2 + 1, m->bounds().min.z() - 1);
                    const HeightMap a = computeClMap(h, t, al), b = computeClMapReference(h, t, al);
                    if (a.z != b.z) ++bad;
                }
    CHECK(bad == 0);
    // clAtPoint blok indeksiyle (hızlı) ve indekssiz (tüm hücreler) aynı değeri vermeli
    int badP = 0;
    for (const Mesh *m : {&mold, &cav})
        for (const Tool &t : tools)
            for (double al : {0.0, 0.3}) {
                const HeightMap h = HeightMap::fromMesh(*m, 0.1, t.diameter / 2 + 1, m->bounds().min.z() - 1);
                HeightMap plain = h;
                plain.blockMax.clear();
                const Bounds b = m->bounds();
                for (int k = 0; k < 400; ++k) {
                    const double x = b.min.x() + (b.max.x() - b.min.x()) * ((k * 37) % 400) / 400.0;
                    const double y = b.min.y() + (b.max.y() - b.min.y()) * ((k * 91) % 400) / 400.0;
                    if (clAtPoint(h, t, al, x, y) != clAtPoint(plain, t, al, x, y)) ++badP;
                }
            }
    CHECK(badP == 0);
}

static void testHeightMapAndCl() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 0.5);
    const HeightMap h = HeightMap::fromMesh(m, 0.25, 6, 0);
    CHECK(near(h.sample(60, 60), 5, 0.05));     // boşluk tabanı
    CHECK(near(h.sample(10, 10), 40, 0.01));    // üst yüzey
    // R5 küre uç R35 küresel boşlukta: merkezde uç tabana (Z=5) iner
    const HeightMap cl = computeClMap(h, ballTool(1, 10), 0.0);
    CHECK(near(cl.sample(60, 60), 5, 0.1));
    // Oyma kontrolü: her hücrede takım profili modelin altına inmemeli (küre: |p-c| >= R)
    int gouges = 0;
    for (int j = 0; j < cl.ny; j += 7)
        for (int i = 0; i < cl.nx; i += 7) {
            const double cx = cl.xAt(i), cy = cl.yAt(j), cz = cl.at(i, j) + 5.0;  // küre merkezi
            for (int dj = -20; dj <= 20; ++dj)
                for (int di = -20; di <= 20; ++di) {
                    const int ii = i + di, jj = j + dj;
                    if (!h.inside(ii, jj)) continue;
                    const double dx = h.xAt(ii) - cx, dy = h.yAt(jj) - cy, dz = h.at(ii, jj) - cz;
                    if (dx * dx + dy * dy < 25.0 && dx * dx + dy * dy + dz * dz < 25.0 - 0.05 && h.at(ii, jj) > cz) ++gouges;
                }
        }
    CHECK(gouges == 0);
    // Pay: 0.5 mm payla uç 0.5 mm yukarıda kalmalı
    const HeightMap cl2 = computeClMap(h, ballTool(1, 10), 0.5);
    CHECK(near(cl2.sample(60, 60), 5.5, 0.1));
}

static void testDxf(const QString &dir) {
    const QString p = dir + "/plaka.dxf";
    QFile f(p);
    f.open(QIODevice::WriteOnly);
    // 100x60 kare (4 LINE), Ø10 daire, köşesi bulge ile yuvarlatılmış LWPOLYLINE
    QByteArray d = "0\nSECTION\n2\nENTITIES\n";
    auto line = [&](double x1, double y1, double x2, double y2) {
        d += QStringLiteral("0\nLINE\n8\n0\n10\n%1\n20\n%2\n11\n%3\n21\n%4\n").arg(x1).arg(y1).arg(x2).arg(y2).toUtf8();
    };
    line(0, 0, 100, 0);
    line(100, 0, 100, 60);
    line(0, 60, 100, 60);  // ters yönde: zincirleme ters çevirmeli
    line(0, 0, 0, 60);
    d += "0\nCIRCLE\n8\n0\n10\n50\n20\n30\n40\n5\n";
    d += "0\nLWPOLYLINE\n8\n0\n90\n2\n70\n1\n10\n200\n20\n0\n42\n1\n10\n220\n20\n0\n42\n1\n";  // Ø20 daire (2 yarım yay)
    d += "0\nENDSEC\n0\nEOF\n";
    f.write(d);
    f.close();
    Drawing2D dr;
    QString err;
    CHECK(dr.loadDxf(p, &err));
    int closedRects = 0, circles = 0, bulgeCircle = 0;
    for (const auto &it : dr.items) {
        if (it.isCircle) {
            ++circles;
            CHECK(near(it.diameter, 10));
            CHECK(near(it.center.x(), 50) && near(it.center.y(), 30));
        } else if (it.closed) {
            QPointF mn, mx;
            it.bounds(mn, mx);
            if (near(mx.x() - mn.x(), 100) && near(mx.y() - mn.y(), 60)) ++closedRects;
            if (near(mx.x() - mn.x(), 20, 0.05) && near(mx.y() - mn.y(), 20, 0.05)) ++bulgeCircle;
        }
    }
    CHECK(closedRects == 1);
    CHECK(circles == 1);
    CHECK(bulgeCircle == 1);
}

static void testPathTransform() {
    Operation op;
    op.path.moves = {{Move::Rapid, {10, 0, 5}}, {Move::Plunge, {10, 0, -1}}, {Move::Feed, {20, 0, -1}}, {Move::Rapid, {20, 0, 5}}};
    op.path.codes = {{1, QStringLiteral("M8")}};
    Operation a = op;
    a.p.xfMode = 1;
    a.p.xfDx = 50;
    a.p.xfCopies = 2;
    pathxf::apply(a, 10);
    // 3 kopya (asıl + 2), aralarda güvenli yükseklikte geçiş
    int plunges = 0;
    float maxX = -1e9f;
    for (const Move &m : a.path.moves) {
        if (m.type == Move::Plunge) ++plunges;
        maxX = std::max(maxX, m.p.x());
    }
    CHECK(plunges == 3 && near(maxX, 120));
    CHECK(a.path.codes.size() == 3);
    for (size_t i = 1; i < a.path.moves.size(); ++i)  // kesim yüksekliğinde hızlı yatay hareket yok
        if (a.path.moves[i].type == Move::Rapid && a.path.moves[i - 1].p.z() < 0) CHECK(a.path.moves[i].p.z() > a.path.moves[i - 1].p.z());
    Operation r = op;
    r.p.xfMode = 2;
    r.p.xfAngle = 90;
    r.p.xfCopies = 1;
    r.p.xfKeepOrig = false;
    pathxf::apply(r, 10);
    CHECK(r.path.moves.size() == 4 && near(r.path.moves[2].p.x(), 0) && near(r.path.moves[2].p.y(), 20));
    Operation m = op;
    m.p.xfMode = 3;
    m.p.xfMirror = 1;
    m.p.xfCx = 0;
    m.p.xfKeepOrig = false;
    pathxf::apply(m, 10);
    CHECK(near(m.path.moves[2].p.x(), -20) && !m.warnings.isEmpty());
    Operation d;
    DrillCycle c;
    c.holes = {{5, 5}};
    c.dias = {6};
    d.path.cycles.push_back(c);
    d.p.xfMode = 1;
    d.p.xfDy = 10;
    d.p.xfCopies = 3;
    pathxf::apply(d, 10);
    CHECK(d.path.cycles[0].holes.size() == 4 && near(d.path.cycles[0].holes[3].y(), 35) && d.path.cycles[0].dias.size() == 4);
}

static MachiningContext makeCtx(const Mesh *mesh, const Drawing2D *dr, const ToolLibrary *lib, Bounds model, double off = 0) {
    MachiningContext c;
    c.mesh = mesh;
    c.drawing = dr;
    c.tools = lib;
    c.model = model;
    Stock s;
    s.offsetXY = off;
    s.offsetTop = 1;
    c.stock = s.box(model);
    return c;
}

// ---- NC okuyucu: yazılan kod okununca aynı takım yolu çıkmalı ----
static double segDist(const QVector3D &p, const QVector3D &a, const QVector3D &b) {
    const QVector3D d = b - a;
    const float l2 = d.lengthSquared();
    const float t = l2 > 1e-12f ? std::clamp(QVector3D::dotProduct(p - a, d) / l2, 0.f, 1.f) : 0.f;
    return double((p - (a + d * t)).length());
}
// pts: takım yolunun kesme noktaları. İki yönde en büyük sapma
static double ncDeviation(const nc::Program &pr, const std::vector<std::pair<QVector3D, QVector3D>> &path, bool both = true) {
    double worst = 0;
    std::vector<std::pair<QVector3D, QVector3D>> got;
    for (const nc::Step &s : pr.steps)
        if (s.type != nc::Step::Rapid) got.emplace_back(s.from, s.to);
    auto one = [&](const auto &from, const auto &to) {
        const size_t st = std::max<size_t>(1, from.size() / 700);
        for (size_t i = 0; i < from.size(); i += st) {
            double best = 1e9;
            for (const auto &q : to) best = std::min(best, segDist(from[i].second, q.first, q.second));
            worst = std::max(worst, best);
        }
    };
    if (got.empty() || path.empty()) return 1e9;
    one(path, got);
    if (both) one(got, path);
    return worst;
}
static void reportNc(const char *name, const nc::Program &p, double dev) {
    std::printf("  NC okuma %s: %d satir, %zu hareket, sapma %.4f mm, %.1f dk\n", name, p.lines, p.steps.size(), dev, p.seconds / 60);
    for (const nc::Issue &i : p.issues) std::printf("    satir %d: %s\n", i.line + 1, qPrintable(i.text));
}

static void testNcReader() {
    using namespace nc;
    auto has = [](const Program &p, const char *t, int line = -2) {
        for (const Issue &i : p.issues)
            if (i.text.contains(QString::fromUtf8(t)) && (line == -2 || i.line == line)) return true;
        return false;
    };
    // Freze: yay, artımsal, delik çevrimi, altprogram
    const QString m = QStringLiteral("%\nO0001\nG21 G90 G40\nT1 M06 (FREZE D10)\nG54\nS3000 M3\nG0 X0. Y0.\nG43 Z50. H1\nZ2.\nG1 Z-1. F200\nX10. F500\nG2 X20. Y-10. I0. J-10.\n"
                                     "G91 G1 Y-5.\nG90 G3 X10. Y-25. R10.\nG0 Z50.\nG98 G81 X30. Y30. Z-10. R2. F100\nX40.\nG80\nM98 H900\nG0 Z50.\nM30\nN900\nG0 X60. Y0.\nG1 Z-3. F100\nM99\n%");
    Program p = read(m, Dialect::Mill);
    for (const Issue &i : p.issues) std::printf("    %d: %s\n", i.line + 1, qPrintable(i.text));
    CHECK(p.issues.empty());
    CHECK(p.tools.size() == 1 && p.tools[0].comment == QStringLiteral("FREZE D10"));
    CHECK(near(p.cutBounds.min.z(), -10, 1e-4) && near(p.cutBounds.max.x(), 60, 1e-4) && near(p.cutBounds.min.y(), -25, 1e-3));
    const Step &arcEnd = p.steps[size_t(p.stepAtLine(11))];
    CHECK(near(arcEnd.to.x(), 20, 1e-4) && near(arcEnd.to.y(), -10, 1e-4));
    for (const Step &s : p.steps)
        if (s.line == 11) CHECK(near(std::hypot(s.to.x() - 10, s.to.y() + 10), 10, 0.02));
    // Hatalar
    p = read(QStringLiteral("T1 M06\nG0 X0. Y0.\nZ5.\nG1 Z-1.\nG2 X10. Y0. I3. J0. F100\nX10\nG68 R45.\nM30"), Dialect::Mill);
    CHECK(has(p, "F yazılmadan", 3) && has(p, "İş mili", 3) && has(p, "G43", 3) && has(p, "Yay hatalı", 4) && has(p, "ondalık", 5) && has(p, "G68", 6));
    CHECK(has(read(QStringLiteral("G0 X0. Y0. Z5.\nG1 Z0. F100"), Dialect::Mill), "Program sonu yok"));
    // Torna: çevrimler, WHILE, takım çağırma
    p = read(QStringLiteral("G54 G21 G40 G97 G99\nT0101\nG97 S1000 M03\nG00 X50. Z2.\nG71 U2. R0.5\nG71 P10 Q20 U0.4 W0.1 F0.25\nN10 G00 X20.\nG01 Z-20. F0.1\nG02 X30. Z-25. R5.\nN20 G01 X50.\nG70 P10 Q20\n"
                             "G28 U0.\nG28 W0.\n#101=1\nWHILE[#101LE3]DO1\nT0202\nG00 X52. Z-[#101*10]\nG75 R0.5\nG75 X40. Z-[#101*10] P2000 Q2000 F0.1\n#101=#101+1\nEND1\nM30"), Dialect::Lathe);
    for (const Issue &i : p.issues) std::printf("    %d: %s\n", i.line + 1, qPrintable(i.text));
    CHECK(p.issues.empty());
    CHECK(near(p.cutBounds.min.x(), -30, 1e-4) && near(p.cutBounds.min.z(), 10, 1e-4));
    int loops = 0;
    for (const Step &s : p.steps) loops = std::max(loops, s.loop);
    CHECK(loops == 2);
    p = read(QStringLiteral("T0101\nG99 S500 M03\nG00 X40. Z1.\nG01 Z-10. F100\nT0202\nG96 S200\nM30"), Dialect::Lathe);
    CHECK(has(p, "çok büyük", 3) && has(p, "dibinde", 4) && has(p, "G50", 5));
    // Bitmeyen döngü takılmaz
    CHECK(read(QStringLiteral("WHILE[1EQ1]DO1\nEND1\nM30"), Dialect::Lathe).truncated);
}

static void testPocketContourDrill() {
    Drawing2D dr;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {{0, 0}, {100, 0}, {100, 60}, {0, 60}};
    dr.items.push_back(sq);
    Polyline2D hole;
    hole.isCircle = true;
    hole.closed = true;
    hole.center = {50, 30};
    hole.diameter = 8.5;
    appendArc(hole.pts, hole.center, 4.25, 0, 6.283185307, true, 0.01);
    hole.pts.pop_back();
    dr.items.push_back(hole);
    Bounds model;
    model.expand({-10, -10, 0});
    model.expand({110, 70, 20});
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(nullptr, &dr, &lib, model, 0);

    // Cep: D10 düz parmak (T2), 5 mm derin. Tüm hareketler cep sınırı içinde (R kadar içeride) kalmalı
    Operation pocket;
    pocket.type = OpType::Pocket2D;
    pocket.p = defaultParams(OpType::Pocket2D, ctx);
    pocket.p.toolNumber = 2;
    pocket.p.geometry = {0};
    CHECK(computeOperation(pocket, ctx));
    bool inside = true, reachedBottom = false;
    for (const Move &m : pocket.path.moves) {
        if (m.type == Move::Rapid) continue;
        if (m.p.x() < 5 - 0.01 || m.p.x() > 95 + 0.01 || m.p.y() < 5 - 0.01 || m.p.y() > 55 + 0.01) inside = false;
        if (near(m.p.z(), 15)) reachedBottom = true;
    }
    CHECK(inside);
    CHECK(reachedBottom);

    // Dış kontur: takım merkezi 5 mm dışarıda
    Operation contour;
    contour.type = OpType::Contour2D;
    contour.p = defaultParams(OpType::Contour2D, ctx);
    contour.p.toolNumber = 2;
    contour.p.geometry = {0};
    contour.p.side = ContourSide::Outside;
    CHECK(computeOperation(contour, ctx));
    double minX = 1e9;
    for (const Move &m : contour.path.moves)
        if (m.type != Move::Rapid) minX = std::min<double>(minX, m.p.x());
    CHECK(near(minX, -5, 0.02));
    // Kontur köşe tipleri: keskin köşe (-5,-5)'e uzanır, döngü köşeden dışarı taşar; hiçbiri parçayı oymaz
    for (int ct : {1, 2}) {
        Operation c = contour;
        c.p.contourCorner = ct;
        c.path = Toolpath{};
        CHECK(computeOperation(c, ctx));
        bool corner = false, gouge = false;
        double lx = 1e9;
        for (const Move &m : c.path.moves) {
            if (m.type == Move::Rapid) continue;
            if (near(m.p.x(), -5, 0.02) && near(m.p.y(), -5, 0.02)) corner = true;
            if (m.p.x() > -4.98 && m.p.x() < 104.98 && m.p.y() > -4.98 && m.p.y() < 64.98) gouge = true;
            lx = std::min<double>(lx, m.p.x());
        }
        CHECK(corner && !gouge);
        if (ct == 2) CHECK(lx < -7.5);
    }
    // Talaş inceltme: %10 yan pasoda ilerleme ×1,67
    CHECK(near(chipThinFactor(0.1), 1.0 / 0.6, 1e-6) && near(chipThinFactor(0.5), 1.0) && near(chipThinFactor(0.02), 2.0));
    {
        Operation pt = pocket;
        pt.path = Toolpath{};
        pt.p.stepOverPct = 10;
        pt.p.chipThinning = true;
        CHECK(computeOperation(pt, ctx));
        int boosted = 0, plain = 0;
        for (const Move &m : pt.path.moves)
            if (m.type == Move::Feed) (std::abs(m.feedPct - 100.f / 0.6f) < 0.1f ? boosted : plain)++;
        CHECK(boosted > 10);
    }

    // Delik: G83
    Operation drill;
    drill.type = OpType::Drilling;
    drill.p = defaultParams(OpType::Drilling, ctx);
    drill.p.toolNumber = 6;
    drill.p.geometry = {1};
    CHECK(computeOperation(drill, ctx));
    CHECK(drill.path.cycles.size() == 1 && drill.path.cycles[0].holes.size() == 1);
    // Kopan parça: iç konturla boydan boya kesilen ada kütükten ayrılır
    {
        Operation cut = contour;
        cut.path = Toolpath{};
        cut.p.side = ContourSide::Inside;
        cut.p.useStockTop = true;
        cut.p.limitBottom = true;
        cut.p.bottomZ = ctx.stock.min.z() - 0.5;
        cut.p.stepDown = 30;
        CHECK(computeOperation(cut, ctx));
        const SimResult sr = simulate({&cut}, ctx, 1.0);
        CHECK(sr.loosePieces == 1 && sr.looseArea > 2800 && sr.looseArea < 3600);
        const SimResult none = simulate({&pocket}, ctx, 1.0);
        CHECK(none.loosePieces == 0);
        // Boru kütük: iç boşluk malzeme sayılmaz
        MachiningContext tube = ctx;
        tube.stockCyl = true;
        tube.stockC = QPointF(50, 30);
        tube.stockR = 40;
        tube.stockInnerR = 20;
        CHECK(tube.inStockXY(50 + 30, 30) && !tube.inStockXY(50 + 10, 30) && !tube.inStockXY(50 + 45, 30));
        const SimResult ts = simulate({}, tube, 1.0);
        CHECK(near(ts.stock.sample(50, 30), ts.stock.floorZ, 1e-3) && ts.stock.sample(80, 30) > ts.stock.floorZ + 1);
    }
    // Takım değişimini azaltan sıra
    {
        const std::vector<size_t> o = orderByTool({3, 1, 3, 2, 1});
        CHECK((o == std::vector<size_t>{0, 2, 1, 4, 3}));
    }
    // Bölgesel ilerleme: giriş, boşluk ve delip çıkışta ayrı ilerleme; çevrim yerine açık hareket
    {
        Operation dz = drill;
        dz.path = Toolpath{};
        dz.p.entryDepth = 2;
        dz.p.entryFeedPct = 50;
        dz.p.voidFrom = 4;
        dz.p.voidTo = 6;
        dz.p.voidFeedPct = 30;
        dz.p.breakDepth = 1;
        dz.p.breakFeedPct = 40;
        dz.p.cycle = DrillCycle::Spot;
        dz.p.holeStrategy = 0;
        dz.p.peck = 0;
        CHECK(computeOperation(dz, ctx));
        CHECK(dz.path.cycles.empty());
        const double top = dz.p.topZ, bot = dz.p.bottomZ;
        std::map<int, float> pctAt;  // derinlik (0,1 mm) -> yüzde
        QVector3D prev;
        for (const Move &m : dz.path.moves) {
            if (m.type == Move::Feed && m.p.z() < prev.z() - 1e-3)
                pctAt[int(std::lround((top - (m.p.z() + prev.z()) / 2) * 10))] = m.feedPct;
            prev = m.p;
        }
        auto at = [&](double d) {
            for (auto &kv : pctAt)
                if (std::abs(kv.first / 10.0 - d) < 1.01) return kv.second;
            return -1.f;
        };
        const float full = at(3.0);
        CHECK(full > 0 && near(at(1.0) / full, 0.5, 1e-3) && near(at(5.0) / full, 0.3, 1e-3));
        CHECK(near(at(top - bot - 0.5) / full, 0.4, 1e-3));
    }

    // Post: G54 sıfırı üst merkez
    PostOptions po;
    Stock st;
    st.offsetXY = 0;
    st.offsetTop = 1;
    po.workOrigin = st.originPoint(model);
    QStringList warn;
    const QString g = postMitsubishiM80({&pocket, &contour, &drill}, lib, po, &warn);
    {
        const nc::Program pr = nc::read(g, nc::Dialect::Mill);
        std::vector<std::pair<QVector3D, QVector3D>> path;
        for (const Operation *o : {&pocket, &contour}) {
            for (size_t i = 1; i < o->path.moves.size(); ++i)
                if (o->path.moves[i].type != Move::Rapid) path.emplace_back(o->path.moves[i - 1].p - po.workOrigin, o->path.moves[i].p - po.workOrigin);
        }
        for (const DrillCycle &c : drill.path.cycles)
            for (const QPointF &h : c.holes) path.emplace_back(QVector3D(h.x(), h.y(), c.topZ + c.rPlane) - po.workOrigin, QVector3D(h.x(), h.y(), c.depthZ) - po.workOrigin);
        const double dev = ncDeviation(pr, path);
        reportNc("freze", pr, dev);
        CHECK(dev < 0.03);
        CHECK(pr.count(nc::Issue::Error) == 0 && pr.count(nc::Issue::Warning) == 0);
        CHECK(pr.tools.size() == 2);
    }
    // İki bağlama tek programda: arada M00, ikincisi kendi sıfırına göre; iş milindeki takım yeniden çağrılmaz
    {
        PostOptions p2 = po;
        PostSetup s1, s2;
        s1.origin = po.workOrigin; s1.name = QStringLiteral("Üst yüz");
        s2.wcs = 55; s2.origin = po.workOrigin + QVector3D(10, 0, 0); s2.name = QStringLiteral("Alt yüz");
        p2.setups = {s1, s2};
        p2.setupOf = {0, 1};
        const QString d = postMitsubishiM80({&pocket, &contour}, lib, p2);
        const int m00 = int(d.indexOf(QStringLiteral("M00")));
        CHECK(d.count(QStringLiteral("M00")) == 1 && d.contains(QStringLiteral("BAGLAMA 2: ALT YUZ - SIFIR G55")));
        CHECK(d.count(QStringLiteral("T2 M06")) == 1 && d.indexOf(QStringLiteral("\nG54\n")) < m00 && d.indexOf(QStringLiteral("\nG55\n")) > m00);
        CHECK(d.indexOf(QStringLiteral("G43"), m00) > 0 && d.indexOf(QStringLiteral(" M3"), m00) > 0);
        CHECK(d.lastIndexOf(QStringLiteral("G28 G91 Z0"), m00) > 0);
        PostOptions o2 = po;
        o2.wcs = 55;
        o2.workOrigin = s2.origin;
        const QString only = postMitsubishiM80({&contour}, lib, o2);
        const auto tail = [](const QString &c) { return c.mid(c.lastIndexOf(QStringLiteral("G43"))); };
        CHECK(tail(only) == tail(d));  // ikinci bağlamanın hareketleri tek başına yazılanla aynı
        CHECK(!only.contains(QStringLiteral("G54")));
        const nc::Program pr = nc::read(d, nc::Dialect::Mill);
        CHECK(pr.count(nc::Issue::Error) == 0 && pr.count(nc::Issue::Warning) == 0);
    }
    CHECK(g.startsWith("%\nO0001"));
    CHECK(g.contains("T2 M06"));
    CHECK(g.contains("T6 M06"));
    CHECK(g.contains("G43 Z") && g.contains(" H2"));
    // EdgeCAM Mitsubishi 3 eksen postu düzeni
    CHECK(g.contains("G28 G91 Z0 H0\nG28 X0 Y0\nG90 G94\nT2 M06"));
    CHECK(g.contains("G54\nT6\n"));  // sıradaki takım hazırlığı
    CHECK(g.contains("G49\nS"));
    CHECK(g.contains("M9\nM5\nG28 G91 Z0\nG28 G91 Y0\nM30\n%"));
    CHECK(!g.contains("G5 P10000"));
    if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::printf("%s", qPrintable(g));
    CHECK(g.contains("G98 G83 X0. Y0."));  // delik G54 merkezinde (50,30)
    CHECK(g.contains("M30"));
    // T2 iki işlemde ardışık: yalnızca bir kez takım değişimi
    CHECK(g.count("T2 M06") == 1);
    // Cep tabanı: model Z 15, G54 Z = 21 → -6
    CHECK(g.contains("Z-6."));
}

static void testRoughAndFinish() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 2);
    Operation rough;
    rough.type = OpType::ZLevelRough;
    rough.p = defaultParams(OpType::ZLevelRough, ctx);
    rough.p.toolNumber = 2;  // D10 düz
    rough.p.resolution = 0.5;
    rough.p.stepDown = 2;
    CHECK(computeOperation(rough, ctx));
    // Kaba işleme yolu modeli (pay dahil) oymamalı: düz takım altında model yüksekliği <= z - pay
    const HeightMap h = HeightMap::fromMesh(m, 0.5, 20, 0);
    int bad = 0;
    for (const Move &mv : rough.path.moves) {
        if (mv.type == Move::Rapid) continue;
        for (int a = 0; a < 16; ++a)
            for (double r : {0.0, 2.5, 4.9}) {
                const double x = mv.p.x() + r * std::cos(a * 0.3927), y = mv.p.y() + r * std::sin(a * 0.3927);
                if (x < 0 || y < 0 || x > 120 || y > 120) continue;
                if (h.sample(x, y) > mv.p.z() - 0.3 + 0.05) ++bad;
            }
    }
    CHECK(bad == 0);
    // Boşluğun içine indi (merkez çevresi); dışarıdaki 2 mm ham parça payı ise model tabanına kadar alınır
    double minZ = 1e9;
    for (const Move &mv : rough.path.moves)
        if (std::hypot(mv.p.x() - 60, mv.p.y() - 60) < 20) minZ = std::min<double>(minZ, mv.p.z());
    CHECK(minZ < 15 && minZ > 4);

    Operation fin;
    fin.type = OpType::ParallelFinish;
    fin.p = defaultParams(OpType::ParallelFinish, ctx);
    fin.p.toolNumber = 3;  // D10 R5 küre
    fin.p.resolution = 0.25;
    fin.p.stepOverPct = 20;
    CHECK(computeOperation(fin, ctx));
    double fz = 1e9;
    for (const Move &mv : fin.path.moves) fz = std::min<double>(fz, mv.p.z());
    CHECK(near(fz, 5, 0.15));
}

static void testMaterial() {
    Tool t = ToolLibrary::defaults().tools[1];  // D10 düz, 4 ağız
    const CuttingData c = suggestCutting(t, MaterialGroup::ToolSteelSoft, 8000);
    CHECK(c.rpm > 3000 && c.rpm < 6000);
    CHECK(c.feed > 300 && c.feed < 2000);
    const CuttingData a = suggestCutting(t, MaterialGroup::Aluminium, 8000);
    CHECK(a.rpm == 8000);  // makine sınırı
    Tool tap = ToolLibrary::defaults().tools[6];
    const CuttingData ct = suggestCutting(tap, MaterialGroup::ToolSteelSoft, 8000);
    CHECK(near(ct.feed, std::round(ct.rpm * 1.5 / 10.0) * 10.0, 0.01));
}

static void testFaz3() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);

    // Kaba (D16 R0.8) + artık (D10) + Z-sabit bitirme (D10 küre, yalnız dik) + paralel (yalnız yatık)
    Operation rough;
    rough.type = OpType::ZLevelRough;
    rough.name = "kaba";
    rough.p = defaultParams(OpType::ZLevelRough, ctx);
    rough.p.toolNumber = 1;
    rough.p.stepDown = 2;
    rough.p.resolution = 0.5;
    CHECK(computeOperation(rough, ctx));

    Operation rest;
    rest.type = OpType::RestRough;
    rest.name = "artik";
    rest.p = defaultParams(OpType::RestRough, ctx);
    rest.p.toolNumber = 2;
    rest.p.refToolNumber = 1;
    rest.p.refAllowance = 0.3;
    rest.p.stepDown = 1;
    rest.p.resolution = 0.5;
    CHECK(computeOperation(rest, ctx));
    // Artık işleme yalnızca önceki takımın ulaşamadığı yerde keser: üst seviyelerde boşluğun ortasına girmez
    int centerCuts = 0;
    for (const Move &mv : rest.path.moves)
        if (mv.type == Move::Feed && mv.p.z() > 30 && std::hypot(mv.p.x() - 60, mv.p.y() - 60) < 15) ++centerCuts;
    CHECK(centerCuts == 0);
    {
        const SimResult a = simulate({&rough}, ctx, 0.5), b2 = simulate({&rough, &rest}, ctx, 0.5);
        CHECK(b2.removedVolume > a.removedVolume + 1.0);  // artık işleme gerçekten malzeme kaldırıyor
        CHECK(b2.rapidCollisions == 0);
    }

    Operation wl;
    wl.type = OpType::ZConstFinish;
    wl.name = "zsabit";
    wl.p = defaultParams(OpType::ZConstFinish, ctx);
    wl.p.toolNumber = 3;
    wl.p.resolution = 0.25;
    wl.p.zStep = 1.0;
    CHECK(computeOperation(wl, ctx));
    // Z-sabit yolları sabit Z'de: kesme hareketlerinin çoğu yatay
    int flat = 0, total = 0;
    for (size_t k = 1; k < wl.path.moves.size(); ++k)
        if (wl.path.moves[k].type == Move::Feed) {
            ++total;
            if (std::abs(wl.path.moves[k].p.z() - wl.path.moves[k - 1].p.z()) < 1e-4) ++flat;
        }
    CHECK(total > 100 && flat > total * 0.9);

    Operation par;
    par.type = OpType::ParallelFinish;
    par.name = "paralel";
    par.p = defaultParams(OpType::ParallelFinish, ctx);
    par.p.toolNumber = 3;
    par.p.resolution = 0.25;
    par.p.stepOverPct = 10;
    par.p.slopeMode = 1;
    CHECK(computeOperation(par, ctx));

    // Simülasyon: oyma olmamalı; bitirme sonrası kalan malzeme sınırlı
    const SimResult sr = simulate({&rough, &rest, &wl, &par}, ctx, 0.5);
    CHECK(sr.hasModel);
    if (sr.gougeCells > 0) std::fprintf(stderr, "oyma %d hucre, en fazla %.3f mm\n", sr.gougeCells, sr.maxGouge);
    CHECK(sr.maxGouge < 0.1);
    CHECK(sr.rapidCollisions == 0);
    CHECK(sr.removedVolume > 50);  // yarım küre ~89.8 cm3 + 1 mm üst pay
    CHECK(sr.mesh.colors.size() == sr.mesh.triangles.size());

    // Bilerek hatalı hızlı hareket: malzemenin içinden G00
    Operation bad = rough;
    bad.path.moves.clear();
    bad.path.moves.push_back({Move::Rapid, QVector3D(-20, 60, 60)});
    bad.path.moves.push_back({Move::Rapid, QVector3D(140, 60, 20)});
    const SimResult sb = simulate({&bad}, ctx, 1.0);
    CHECK(sb.rapidCollisions > 0);

    // İlerleme bildirilir ve iptal çalışır (arayüz arka planda hesaplatıp iptal edebilir)
    {
        double lastF = -1;
        int calls = 0;
        const SimResult sp = simulate({&rough, &rest, &wl, &par}, ctx, 0.5, 0.35, [&](double f) {
            CHECK(f >= lastF - 1e-9 && f <= 1.0);
            lastF = f;
            ++calls;
            return true;
        });
        CHECK(!sp.cancelled && calls > 2);
        CHECK(std::abs(sp.removedVolume - sr.removedVolume) < 1e-6);
        const SimResult sc = simulate({&rough, &rest, &wl, &par}, ctx, 0.5, 0.35, [](double) { return false; });
        CHECK(sc.cancelled);
    }

    // Oynatma: sona gidince tam simülasyonla aynı ham parça; geri sarınca baştan, parça parça ilerleyince aynı sonuç
    {
        SimPlayback pb({&rough, &rest, &wl, &par}, ctx, 0.5);
        CHECK(pb.totalLength() > 100 && pb.segmentCount() > 10);
        CHECK(pb.currentTool() != nullptr);
        pb.seek(pb.totalLength() * 0.5);
        const Mesh half = pb.stockMesh();
        CHECK(!half.triangles.empty());
        for (int i = 1; i <= 37; ++i) pb.seek(pb.totalLength() * (0.5 + 0.5 * i / 37.0));
        auto vol = [&](const Mesh &m) {
            Bounds b = m.bounds();
            return b.valid ? double(b.size().z()) : 0.0;
        };
        CHECK(vol(pb.stockMesh()) > 0);
        CHECK(std::abs(pb.toolPosition().distanceToPoint(par.path.moves.back().p)) < 1e-3);
        SimPlayback whole({&rough, &rest, &wl, &par}, ctx, 0.5);
        whole.seek(whole.totalLength());
        const Mesh a = pb.stockMesh(1e9), b = whole.stockMesh(1e9);
        CHECK(a.triangles.size() == b.triangles.size());
        double maxD = 0;
        for (size_t k = 0; k < std::min(a.triangles.size(), b.triangles.size()); ++k)
            for (int v = 0; v < 3; ++v) maxD = std::max(maxD, double(std::abs(a.triangles[k].v[v].z() - b.triangles[k].v[v].z())));
        if (maxD >= 0.05) std::fprintf(stderr, "oynatma farki %.4f\n", maxD);
        CHECK(maxD < 0.05);  // eğik hareketler parça parça damgalanınca örnek noktaları biraz kayar
        // Tam simülasyonla aynı yüzey
        double maxS = 0;
        const HeightMap &hs = sr.stock;
        for (size_t k = 0; k < b.triangles.size(); ++k)
            for (int v = 0; v < 3; ++v) {
                const QVector3D p = b.triangles[k].v[v];
                const int i = int(std::lround((p.x() - hs.x0) / hs.res)), j = int(std::lround((p.y() - hs.y0) / hs.res));
                if (!hs.inside(i, j) || p.z() <= hs.floorZ + 1e-3) continue;
                // Duvar noktaları görüntüde gerçek kenara kaydırılır (en çok 1,5 hücre), yüksekliği değişmez; ötekiler yerindedir
                const bool moved = std::hypot(p.x() - hs.xAt(i), p.y() - hs.yAt(j)) > 1e-3;
                double near = std::abs(p.z() - hs.at(i, j));
                for (int b2 = -2; moved && b2 <= 2; ++b2)
                    for (int a2 = -2; a2 <= 2; ++a2)
                        if (hs.inside(i + a2, j + b2)) near = std::min(near, double(std::abs(p.z() - hs.at(i + a2, j + b2))));
                maxS = std::max(maxS, near);
            }
        CHECK(maxS < 1e-4);
        pb.seek(pb.totalLength() * 0.25);  // geri
        CHECK(std::abs(pb.position() - pb.totalLength() * 0.25) < 1e-6);
        std::printf("  oynatma: %d parça, %.0f mm, fark %.2g\n", pb.segmentCount(), pb.totalLength(), maxS);
        const Mesh tm = toolAssemblyMesh(*pb.currentTool());
        CHECK(tm.triangles.size() > 100 && tm.colors.size() == tm.triangles.size());
        CHECK(tm.bounds().min.z() > -1e-3 && tm.bounds().max.z() > 60);
    }

    // Yatay kanal: D10 düz takım, 2 mm derin, X boyunca. Kanal genişliği 10 mm, kenarlar dokunulmamış
    {
        Operation slot = rough;
        slot.p.toolNumber = 2;  // D10 düz
        slot.path.moves.clear();
        const float top = ctx.stock.max.z();
        slot.path.moves.push_back({Move::Rapid, QVector3D(-10, 60, top + 5)});
        slot.path.moves.push_back({Move::Feed, QVector3D(-10, 60, top - 2)});
        slot.path.moves.push_back({Move::Feed, QVector3D(130, 60, top - 2)});
        const SimResult ss = simulate({&slot}, ctx, 0.25);
        CHECK(near(ss.stock.sample(30, 60), top - 2, 1e-3));
        CHECK(near(ss.stock.sample(30, 64.5), top - 2, 1e-3));
        CHECK(near(ss.stock.sample(30, 55.5), top - 2, 1e-3));
        CHECK(near(ss.stock.sample(30, 65.5), top, 1e-3));
        CHECK(near(ss.stock.sample(30, 54.5), top, 1e-3));
        CHECK(near(ss.removedVolume, 120.0 * 10.0 * 2.0 / 1000.0, 0.1));
    }

    // Pah: 90° pah takımı, 0.5 mm pah, 0.3 mm uç payı → takım ekseni kenardan 0.3 mm dışarıda, uç 0.8 mm aşağıda
    Drawing2D dr;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {{0, 0}, {50, 0}, {50, 30}, {0, 30}};
    dr.items.push_back(sq);
    Bounds mb;
    mb.expand({0, 0, 0});
    mb.expand({50, 30, 10});
    const MachiningContext c2 = makeCtx(nullptr, &dr, &lib, mb, 5);
    Operation ch;
    ch.type = OpType::Chamfer2D;
    ch.p = defaultParams(OpType::Chamfer2D, c2);
    ch.p.toolNumber = 8;
    ch.p.geometry = {0};
    CHECK(computeOperation(ch, c2));
    double minX = 1e9, minZ = 1e9;
    for (const Move &mv : ch.path.moves)
        if (mv.type != Move::Rapid) {
            minX = std::min<double>(minX, mv.p.x());
            minZ = std::min<double>(minZ, mv.p.z());
        }
    CHECK(near(minX, -0.3, 0.02));
    CHECK(near(minZ, 10 - 0.8, 0.001));
}

static void testFaz4() {
    // Uzaklık dönüşümü
    {
        std::vector<unsigned char> m(25, 0);
        m[12] = 1;  // 5x5 ortası
        const auto d = distanceTransformSq(m, 5, 5);
        CHECK(near(d[12], 0) && near(d[13], 1) && near(d[0], 8) && near(d[2], 4));
    }

    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 2);
    Operation ad;
    ad.type = OpType::AdaptiveRough;
    ad.name = "adaptif";
    ad.p = defaultParams(OpType::AdaptiveRough, ctx);
    ad.p.toolNumber = 2;  // D10 düz
    ad.p.stepDown = 5;
    ad.p.stepOverPct = 10;
    CHECK(computeOperation(ad, ctx));
    CHECK(ad.path.moves.size() > 100);
    // Pay korunuyor: düz takımın altında ve 0.2 mm dışında model, pay kadar aşağıda
    {
        const HeightMap h = HeightMap::fromMesh(m, 0.25, 20, 0);
        int bad = 0;
        for (size_t k = 1; k < ad.path.moves.size(); ++k) {
            if (ad.path.moves[k].type == Move::Rapid) continue;
            const QVector3D a = ad.path.moves[k - 1].p, b = ad.path.moves[k].p;
            const int n = std::max(1, static_cast<int>(std::ceil((b - a).length() / 0.5)));
            for (int s2 = 0; s2 <= n; ++s2) {
                const QVector3D p = a + (b - a) * (float(s2) / n);
                for (int an = 0; an < 16; ++an)
                    for (double r : {0.0, 2.5, 4.9, 5.2}) {
                        const double x = p.x() + r * std::cos(an * 0.3927), y = p.y() + r * std::sin(an * 0.3927);
                        const double lim = r > 5 ? p.z() : p.z() - 0.3;
                        if (h.sample(x, y) > lim + 0.06) ++bad;
                    }
            }
        }
        if (bad) std::fprintf(stderr, "adaptif pay ihlali: %d\n", bad);
        CHECK(bad == 0);
    }
    // Kavrama sınırlı: dalışlar az, helisle giriş var
    int plunges = 0, helixFeeds = 0;
    for (size_t k = 1; k < ad.path.moves.size(); ++k) {
        if (ad.path.moves[k].type == Move::Plunge) ++plunges;
        if (ad.path.moves[k].type == Move::Feed && ad.path.moves[k].p.z() < ad.path.moves[k - 1].p.z() - 1e-4) ++helixFeeds;
    }
    CHECK(plunges < 80);
    CHECK(helixFeeds > 20);

    // Aynı paso derinliğinde Z-seviye kabaya göre: daha çok malzeme, daha kısa süre, oyma ve G00 çarpması yok
    Operation zl;
    zl.type = OpType::ZLevelRough;
    zl.name = "zseviye";
    zl.p = defaultParams(OpType::ZLevelRough, ctx);
    zl.p.toolNumber = 2;
    zl.p.stepDown = 5;
    zl.p.resolution = 0.25;
    zl.p.detectFlats = false;  // adaptif düz alan seviyesi eklemiyor: aynı koşulda karşılaştır
    CHECK(computeOperation(zl, ctx));
    const SimResult sa = simulate({&ad}, ctx, 0.5), sz = simulate({&zl}, ctx, 0.5);
    CHECK(sa.gougeCells == 0);
    CHECK(sa.rapidCollisions == 0);
    // v0.43: Z-seviye paralel taramaya duvar pasosu eklendi (duvarda yan paso kadar malzeme kalmıyor); adaptif yine
    // ona yakın malzeme almalı
    if (sa.removedVolume <= sz.removedVolume * 0.92) std::fprintf(stderr, "hacim adaptif %.2f zseviye %.2f\n", sa.removedVolume, sz.removedVolume);
    CHECK(sa.removedVolume > sz.removedVolume * 0.92);
    MachineLimits ml;
    const double ta = estimateSeconds(ad.path, ad.p, ml), tz = estimateSeconds(zl.path, zl.p, ml);
    // v0.6.2: Z-seviye kaba artık en yakın sıralama ve kısa bağlantılarla çok daha kısa sürüyor; aynı ilerlemede
    // adaptif ondan hızlı olmak zorunda değil. Z-seviye de oymamalı ve G00 ile malzemeye çarpmamalı.
    CHECK(ta > 0 && tz > 0);
    CHECK(sz.gougeCells == 0);
    CHECK(sz.rapidCollisions == 0);

    // Süre tahmini: 1000 mm düz kesme F1000 -> ~60 sn (ivme payı ile biraz fazla)
    {
        Toolpath tp;
        tp.moves.push_back({Move::Feed, QVector3D(0, 0, 0)});
        tp.moves.push_back({Move::Feed, QVector3D(1000, 0, 0)});
        OpParams p;
        p.feed = 1000;
        const double t = estimateSeconds(tp, p, ml);
        CHECK(t > 60 && t < 61);
        // Zikzak: her köşede durup kalkma süreyi uzatır
        Toolpath zz;
        for (int k = 0; k <= 100; ++k) zz.moves.push_back({Move::Feed, QVector3D(k % 2 ? 10.0f : 0.0f, float(k) * 0.0f + float(k / 2), 0)});
        CHECK(estimateSeconds(zz, p, ml) > zz.feedLength() / 1000.0 * 60.0);
        CHECK(formatDuration(3725) == "1 sa 2 dk");
        CHECK(formatDuration(95) == "1 dk 35 sn");
        std::vector<const Operation *> two{&ad, &zl};
        CHECK(near(estimateProgramSeconds(two, ml), ta + tz + ml.toolChangeSec, 0.01));  // aynı takım: tek değişim
    }

    // Tutucu kontrolü: 40 mm derin boşlukta 20 mm taşma boyu yetmez
    {
        Tool t = lib.tools[1];
        t.stickout = 20;
        double need = 0;
        const QStringList w = checkHolderClearance(ad.path, m, t, &need);
        CHECK(!w.isEmpty());
        CHECK(need > 20);
        t.stickout = need + 1;
        CHECK(checkHolderClearance(ad.path, m, t).isEmpty());
    }

    // Makine stroğu: X'te 1200 mm yayılan yol uyarı verir
    {
        Operation big = zl;
        big.path.moves = {{Move::Feed, QVector3D(0, 0, 0)}, {Move::Feed, QVector3D(1200, 0, 0)}};
        CHECK(!checkMachineTravel({&big}, lib, ml).isEmpty());
        CHECK(checkMachineTravel({&zl}, lib, ml).isEmpty());
    }

    // Trokoidal kanal: 100 mm düz kanal, genişlik 15, D10 -> takım zarfı kanal içinde, ileri ae ile ilerler
    {
        Drawing2D dr;
        Polyline2D ln;
        ln.pts = {{0, 0}, {100, 0}};
        dr.items.push_back(ln);
        Bounds b;
        b.expand({-20, -20, 0});
        b.expand({120, 20, 20});
        const MachiningContext c2 = makeCtx(nullptr, &dr, &lib, b, 0);
        Operation tr;
        tr.type = OpType::TrochoidalSlot;
        tr.p = defaultParams(OpType::TrochoidalSlot, c2);
        tr.p.toolNumber = 2;
        tr.p.geometry = {0};
        tr.p.slotWidth = 15;
        tr.p.topZ = 20;
        tr.p.bottomZ = 10;
        tr.p.stepDown = 10;
        tr.p.stepOverPct = 10;
        CHECK(computeOperation(tr, c2));
        double maxY = 0, minX = 1e9, maxX = -1e9;
        int atDepth = 0;
        for (const Move &mv : tr.path.moves) {
            if (mv.type == Move::Rapid) continue;
            maxY = std::max<double>(maxY, std::abs(mv.p.y()));
            minX = std::min<double>(minX, mv.p.x());
            maxX = std::max<double>(maxX, mv.p.x());
            if (near(mv.p.z(), 10)) ++atDepth;
        }
        CHECK(maxY <= 2.5 + 1e-3);           // (15 - 10) / 2
        CHECK(near(maxY, 2.5, 0.05));
        CHECK(minX >= -2.5 - 1e-3 && maxX <= 102.5 + 1e-3);
        CHECK(atDepth > 100 * 24 / 1 / 2);   // 100 tur x 24 parça
        // Kanal takımdan dar: hata
        tr.p.slotWidth = 10;
        CHECK(!computeOperation(tr, c2));
    }
}

// Kademeli delikler: havuzlu, havşalı, pahlı cıvata delikleri tek unsur, otomatik programda matkap + havuz + havşa
// Tablada çoklu parça: G52 dizisi ve ayrı sıfırlar; NC okuyucuyla geri okunur
// Yeni sürüm yanıtı: kurulum dosyası, doğrulama özeti; yabancı adres ve özetsiz dosya kabul edilmez
void testUpdateInfo() {
    using namespace updates;
    const QByteArray good = R"({"tag_name":"v0.90.0","html_url":"https://github.com/furkankaynar0/Furcam/releases/tag/v0.90.0","body":"## What's Changed\r\n* Tel: STEP (v0.90) by @x in https://github.com/a/b/pull/1\r\n\r\n**Full**","assets":[{"name":"FurCAM-v0.90.0-windows-x64.zip","size":5,"digest":"sha256:00","browser_download_url":"https://github.com/furkankaynar0/Furcam/releases/download/v0.90.0/x.zip"},{"name":"FurCAM-Setup-v0.90.0.exe","size":97616529,"digest":"sha256:97BC98c1eca947b296ef6bc5084a28a2413a0e4e530712b7be6a6b055bb646ed","browser_download_url":"https://github.com/furkankaynar0/Furcam/releases/download/v0.90.0/FurCAM-Setup-v0.90.0.exe"}]})";
    Release r;
    CHECK(parseRelease(good, r) && r.version == "0.90.0" && r.size == 97616529 && r.sha256.startsWith("97bc98") && r.url.endsWith("Setup-v0.90.0.exe"));
    CHECK(r.notes == QStringList{QStringLiteral("Tel: STEP (v0.90)")});
    CHECK(!parseRelease(QByteArray(good).replace("https://github.com/furkankaynar0/Furcam/releases/download", "https://example.com/furkankaynar0/Furcam/releases/download"), r));
    CHECK(!parseRelease(QByteArray(good).replace("sha256:97BC", "md5:97BC"), r));
    CHECK(!parseRelease("{}", r) && !parseRelease("<html>", r));
    CHECK(isNewer("0.90.0", "0.83.0") && isNewer("0.100.0", "0.99.1") && !isNewer("0.83.0", "0.83.0") && !isNewer("0.82.9", "0.83.0") && !isNewer("", "0.83.0"));
}

// Tutma bağı: gece bağa kadar, gündüz bağlar; yol konturun üstünde, çıkışlar atık tarafında
void testWireTabs() {
    using namespace wire;
    Drawing2D d;
    {
        Polyline2D p;  // köşeleri yuvarlatılmış dikdörtgen
        p.closed = true;
        const double w = 40, h = 24, r = 5;
        const QPointF c[4] = {{w - r, h - r}, {r, h - r}, {r, r}, {w - r, r}};
        for (int k = 0; k < 4; ++k) appendArc(p.pts, c[k], r, k * 3.14159265358979 / 2, (k + 1) * 3.14159265358979 / 2, true, 0.01);
        p.pts.push_back(p.pts.front());
        d.items.push_back(p);
        Polyline2D q;
        q.closed = q.isCircle = true;
        q.center = QPointF(70, 12);
        q.diameter = 10;
        appendArc(q.pts, q.center, 5, 0, 2 * 3.14159265358979, true, 0.01);
        d.items.push_back(q);
    }
    for (Machine m : {Machine::Sodick, Machine::MitsubishiFx})
        for (CutKind kind : {CutKind::Die, CutKind::Punch})
            for (int skims : {0, 1, 2, 3})
                for (bool night : {true, false})
                    for (bool cw : {true, false}) {
                        Settings s = defaults(m);
                        s.kind = kind;
                        s.cw = cw;
                        s.skims.assign(size_t(skims), Pass{s.condCut, 1232, 4.0, 0.135});
                        const auto plain = post(plan(d, s), s);
                        s.tabs = true;
                        s.tabSkims = night;
                        const std::vector<Cut> cuts = plan(d, s);
                        CHECK(cuts.size() == 2);
                        const Program pr = schedule(cuts, s);
                        // Erkekte parça bağla birlikte düşer: bütün ince pasolar önce, bağda tek paso
                        const bool drops = kind == CutKind::Punch, before = night || drops;
                        CHECK(pr.day == 2 * (before ? 1 + skims : 1) && int(pr.runs.size()) == pr.day + 2 * (drops ? 1 : 1 + skims));
                        std::map<int, double> rough;
                        for (size_t i = 0; i < pr.runs.size(); ++i) {
                            const Run &r = pr.runs[i];
                            const Polyline2D &pl = d.items[size_t(cuts[size_t(r.cut)].item)];
                            CHECK(r.thread == (i == 0 || pr.runs[i - 1].cutWire));
                            if (!r.thread) CHECK(QLineF(r.from, pr.runs[i - 1].out).length() < 1e-9);
                            CHECK((int(i) < pr.day) == !(r.tab || (!before && r.pass > 1)) && r.release == (r.tab && r.pass == 1));
                            for (const QPointF &p : tessellateSegs(r.on, r.segs, 0.01)) {
                                double dd = 1e9;
                                for (size_t k = 1; k < pl.pts.size(); ++k) {
                                    const QPointF a = pl.pts[k - 1], b = pl.pts[k] - a;
                                    const double u = std::clamp(QPointF::dotProduct(p - a, b) / std::max(1e-12, QPointF::dotProduct(b, b)), 0.0, 1.0);
                                    dd = std::min(dd, QLineF(p, a + b * u).length());
                                }
                                CHECK(dd < 0.03);
                            }
                            CHECK(QPolygonF(QList<QPointF>(pl.pts.begin(), pl.pts.end())).containsPoint(r.out, Qt::OddEvenFill) == (kind == CutKind::Die));
                            if (r.pass == 1) rough[r.cut] += pathLength(r.on, r.segs);
                            // Telafi hep atık tarafında
                            const QPointF q = tessellateSegs(r.on, r.segs, 0.01)[1] - r.on;
                            const QPointF side = (r.right ? QPointF(q.y(), -q.x()) : QPointF(-q.y(), q.x())) / std::hypot(q.x(), q.y());
                            CHECK(QPolygonF(QList<QPointF>(pl.pts.begin(), pl.pts.end())).containsPoint(r.on + q * 0.5 + side * 0.3, Qt::OddEvenFill) == (kind == CutKind::Die));
                        }
                        for (const auto &[c, L] : rough) {
                            const double full = pathLength(cuts[size_t(c)].entry, cuts[size_t(c)].segs);
                            CHECK(std::abs(L - full - 0.5) < 1e-6);
                        }
                        const QString nc = post(cuts, s);
                        CHECK(nc != plain && nc.count(QStringLiteral("(TUTMA BAGLARI)")) == 1);
                        CHECK(nc.section(QStringLiteral("(TUTMA BAGLARI)"), 0, 0).count(QStringLiteral("M00")) == 1 && !nc.section(QStringLiteral("(TUTMA BAGLARI)"), 0, 0).contains(QStringLiteral("M01")));
                        CHECK(nc.count(QStringLiteral("G40 ")) == int(pr.runs.size()));
                        if (qEnvironmentVariableIsSet("FURCAM_PRINT_TABS") && kind == CutKind::Die && skims == 1 && night && cw) printf("%s\n", qPrintable(nc));
                        const ::nc::Program rd = ::nc::read(nc, nc::Dialect::Wire);
                        CHECK(rd.count(::nc::Issue::Error) == 0);
                    }
    // 3B simülasyon: hacimler, konik duvar, telin yeri
    for (CutKind kind : {CutKind::Die, CutKind::Punch, CutKind::OnLine})
        for (double angle : {0.0, 2.0})
            for (bool tabs : {false, true}) {
                Settings s = defaults(Machine::MitsubishiFx);
                s.kind = kind;
                s.tabs = tabs;
                s.axes = angle > 0 ? Axes::Taper : Axes::Two;
                s.taperAngle = angle;
                const double H = 30;
                const Sim sim(d, plan(d, s), s, H);
                CHECK(sim.pieces() == 2 && sim.total() > 0);
                const double kerf = 2 * s.offCut;
                for (int k = 0; k < 2; ++k) {
                    CHECK(sim.piece(k).bounds().size().z() > H - 0.01);
                    const double hole = sim.plateVolume(k) - sim.plateVolume(k + 1), body = sim.pieceVolume(k);
                    CHECK(hole > body && hole - body < kerf * H * 130 + 3.2 * H);  // aradaki fark: tel boşluğu + başlangıç deliği
                    if (kind == CutKind::Punch && body < 5000) {  // Ø10: konikte üst 30 tan2 kadar dar
                        const double r1 = 5 - (angle > 0 ? H * std::tan(angle * 3.14159265358979 / 180) : 0);
                        CHECK(std::abs(body - 3.14159265358979 * H / 3 * (25 + 5 * r1 + r1 * r1)) < 8);
                    }
                }
                const SimPose p = sim.at(sim.total() * 0.4);
                CHECK(p.step > 0 && std::abs(p.up.z() - H) < 1e-3 && p.low.z() == 0);
                if (angle == 0) CHECK((p.up - p.low).toVector2D().length() < 1e-4);
            }
    // 4 eksen / çizgi üstü: bağ yok, kesim yine tam
    Settings s = defaults(Machine::Sodick);
    s.tabs = true;
    s.kind = CutKind::OnLine;
    const Program pr = schedule(plan(d, s), s);
    CHECK(pr.day == 0 && pr.runs.size() == 2 && !pr.runs[0].tab);
}

// Simülasyonda yürüyen NC: her hareket satırının bittiği anda tel, satırda yazan X Y'dedir
void testWireSimNc() {
    using namespace wire;
    Drawing2D d;
    {
        Polyline2D p;
        p.closed = true;
        const double w = 40, h = 24, r = 5;
        const QPointF c[4] = {{w - r, h - r}, {r, h - r}, {r, r}, {w - r, r}};
        for (int k = 0; k < 4; ++k) appendArc(p.pts, c[k], r, k * M_PI / 2, (k + 1) * M_PI / 2, true, 0.01);
        p.pts.push_back(p.pts.front());
        d.items.push_back(p);
        Polyline2D q;
        q.closed = q.isCircle = true;
        q.center = QPointF(70, 12);
        q.diameter = 5;
        appendArc(q.pts, q.center, 2.5, 0, 2 * M_PI, true, 0.01);
        d.items.push_back(q);
    }
    static const QRegularExpression rx(QStringLiteral("X(-?[\\d.]+)")), ry(QStringLiteral("Y(-?[\\d.]+)"));
    int cases = 0, checked = 0;
    // 0 dik, 1 konik, 2 ağızlı, 3 dört eksen; sonuna pulsuz kesim
    for (int style : {0, 1, 2})  // Sodick örnek, Sodick tezgah, Mitsubishi
        for (int shape : {0, 1, 2, 3, 4})
            for (int skims : {0, 2})
                for (bool tabs : {false, true})
                    for (int dual : {0, 1}) {
                        if (dual && shape != 3) continue;
                        Settings s = defaults(style == 2 ? Machine::MitsubishiFx : Machine::Sodick);
                        s.sodickStyle = style == 1;
                        s.partHeight = 30;
                        s.tp = 30, s.tn = 0;
                        s.dualFormat = dual;
                        s.tabs = tabs;
                        s.skims.assign(size_t(skims), Pass{s.condCut, 1232, 4.0, 0.135});
                        s.axes = shape == 1 ? Axes::Taper : shape == 2 ? Axes::Step : shape == 3 ? Axes::Xyuv : Axes::Two;
                        s.taperAngle = shape == 1 || shape == 2 ? 1 : 0;
                        s.landLen = 5;
                        if (shape == 2) setStepPlanes(s);
                        s.noCore = shape == 4;
                        Drawing2D dd = d;
                        if (shape == 3) dd.items[0].upper = {{4, 3}, {36, 1}, {37, 22}, {2, 20}};
                        const std::vector<Cut> cuts = plan(dd, s);
                        const Sim sim(dd, cuts, s, 30);
                        const NcSync y = syncNc(sim, cuts, s);
                        ++cases;
                        CHECK(!y.lines.empty() && y.lines.size() == size_t(y.text.size()));
                        const double zr = refPlane(s, 30);
                        double nx = 0, ny = 0, prev = 0, worst = 0;
                        int moves = 0;
                        QString bad;
                        for (size_t i = 0; i < y.lines.size(); ++i) {
                            const NcLine &l = y.lines[i];
                            CHECK(l.from >= prev - 1e-9 && l.to >= l.from && l.to <= sim.total() + 1e-6);
                            prev = l.from;
                            if (!l.motion) continue;
                            const QString t = y.text[int(i)].section(QStringLiteral(" : "), 0, 0);
                            if (const auto m = rx.match(t); m.hasMatch()) nx = m.captured(1).toDouble();
                            if (const auto m = ry.match(t); m.hasMatch()) ny = m.captured(1).toDouble();
                            if (y.text[int(i)].contains(QStringLiteral(" : "))) continue;  // solda üst düzlem yazılıdır, aşağıda ayrıca bakılır
                            ++moves;
                            const SimPose p = sim.at(l.to);
                            const QVector3D w = p.low + (p.up - p.low) * float((shape == 3 ? 0 : zr) / 30);
                            const double off = std::hypot(double(w.x()) - nx, double(w.y()) - ny);
                            if (off > worst) worst = off, bad = y.text[int(i)];
                        }
                        const double comp = std::max({std::fabs(s.offCut), 0.135, std::fabs(s.offAdjust)});
                        if (worst > comp + 0.03 || (moves < 4 && shape != 3)) std::printf("wiresimnc style %d shape %d skims %d tabs %d dual %d: %g mm, %s\n", style, shape, skims, tabs, dual, worst, qPrintable(bad));
                        CHECK(worst <= comp + 0.03);
                        // Kontur satırları ile simülasyondaki parçalar bire bir
                        for (const SimStep &st : sim.steps())
                            if (st.kind == SimStep::Cut) CHECK(!st.knots.empty() && st.knots.back() == int(st.low.size()) - 1 && std::is_sorted(st.knots.begin(), st.knots.end()));
                        CHECK(int(y.stops.size()) == y.text.filter(QRegularExpression(QStringLiteral("^N\\d+ M00"))).size());
                        // Düşen göbekten sonra durur; bağdan önceki duruş kesimden öncedir
                        for (const NcStop &p : y.stops) {
                            CHECK(y.lineAt(p.t) >= p.line);
                            for (const SimStep &st : sim.steps())
                                if (st.kind == SimStep::Drop && !p.beforeTab && st.t0 < p.t) CHECK(st.t1 <= p.t + 1e-6);
                        }
                        int seen = 0;
                        for (int i = y.step(-1, 1); i >= 0; i = y.step(i, 1)) ++seen;
                        for (int i = y.step(int(y.lines.size()), -1); i >= 0; i = y.step(i, -1)) --seen;
                        CHECK(seen == 0);
                        checked += moves;
                    }
    CHECK(cases == 72 && checked > 1000);
}

// 4 eksen: birbirine benzemeyen alt ve üst şekilde hiçbir köşe atlanmaz, tel geri dönmez
void testWireUvShapes() {
    using namespace wire;
    const auto round = [](double x0, double y0, double x1, double y1, double r) {
        Polyline2D p;
        p.closed = true;
        if (r <= 0) p.pts = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        else {
            appendArc(p.pts, {x1 - r, y0 + r}, r, -M_PI / 2, 0, true, 0.01);
            appendArc(p.pts, {x1 - r, y1 - r}, r, 0, M_PI / 2, true, 0.01);
            appendArc(p.pts, {x0 + r, y1 - r}, r, M_PI / 2, M_PI, true, 0.01);
            appendArc(p.pts, {x0 + r, y0 + r}, r, M_PI, 1.5 * M_PI, true, 0.01);
        }
        return p;
    };
    const auto circle = [](double x, double y, double r) {
        Polyline2D p;
        p.closed = true;
        appendArc(p.pts, {x, y}, r, 0, 2 * M_PI, true, 0.01);
        p.pts.pop_back();
        return p;
    };
    const auto star = [](int n, double r0, double r1) {
        Polyline2D p;
        p.closed = true;
        for (int k = 0; k < 2 * n; ++k) p.pts.emplace_back(25 + (k % 2 ? r1 : r0) * std::cos(M_PI * k / n), 18 + (k % 2 ? r1 : r0) * std::sin(M_PI * k / n));
        return p;
    };
    std::vector<Polyline2D> shapes = {round(0, 0, 50, 36, 6), round(0, 0, 50, 36, 0), circle(25, 18, 12), round(15, 10, 35, 26, 2), star(3, 20, 11), star(6, 17, 15), circle(27, 20, 4)};
    {
        Polyline2D el;  // L biçimi
        el.closed = true;
        el.pts = {{5, 5}, {45, 5}, {45, 15}, {20, 15}, {20, 31}, {5, 31}};
        shapes.push_back(el);
    }
    int n = 0;
    for (size_t i = 0; i < shapes.size(); ++i)
        for (size_t j = 0; j < shapes.size(); ++j)
            for (bool cw : {false, true}) {
                if (i == j) continue;
                Drawing2D d;
                d.items = {shapes[i]};
                d.items[0].upper = shapes[j].pts;
                Settings s = defaults(Machine::Sodick);
                s.axes = Axes::Xyuv;
                s.cw = cw;
                const std::vector<Cut> cuts = plan(d, s, {0});
                CHECK(cuts.size() == 1 && cuts[0].xyuv());
                if (cuts.empty() || !cuts[0].xyuv()) continue;
                const Cut &c = cuts[0];
                const auto area = [](const std::vector<QPointF> &v) {
                    double a = 0;
                    for (size_t k = 1; k < v.size(); ++k) a += v[k - 1].x() * v[k].y() - v[k].x() * v[k - 1].y();
                    return std::fabs(a) / 2;
                };
                // Şeklin her noktası yolun üstünde, alan aynı: ne eksik köşe ne geri dönüş
                const auto off = [](const std::vector<QPointF> &pts, const std::vector<QPointF> &path) {
                    double worst = 0;
                    for (const QPointF &q : pts) {
                        double near = 1e18;
                        for (size_t k = 1; k < path.size(); ++k) {
                            const QPointF ab = path[k] - path[k - 1];
                            const double l = QPointF::dotProduct(ab, ab), t = l > 0 ? std::clamp(QPointF::dotProduct(q - path[k - 1], ab) / l, 0.0, 1.0) : 0;
                            const QPointF e = path[k - 1] + ab * t - q;
                            near = std::min(near, std::hypot(e.x(), e.y()));
                        }
                        worst = std::max(worst, near);
                    }
                    return worst;
                };
                const double lo = off(shapes[i].pts, c.lower), up = off(shapes[j].pts, c.upper);
                const double da = std::fabs(area(c.lower) - std::fabs(shapes[i].signedArea())), db = std::fabs(area(c.upper) - std::fabs(shapes[j].signedArea()));
                if (lo > 0.02 || up > 0.02 || da > 0.5 || db > 0.5) std::printf("uv %zu %zu cw %d: alt %g ust %g alan %g %g\n", i, j, cw, lo, up, da, db);
                CHECK(lo < 0.02 && up < 0.02 && da < 0.5 && db < 0.5);
                if (i == 0 && j == 2) {  // köşeli alt, yuvarlak üst: tel düzgün döner, ileri geri oynamaz
                    double jump = 0;
                    for (size_t k = 2; k < c.lower.size(); ++k) {
                        const auto dir = [&](size_t q) { const QPointF w = c.upper[q] - c.lower[q]; return std::atan2(w.y(), w.x()); };
                        const double t1 = std::remainder(dir(k) - dir(k - 1), 2 * M_PI), t0 = std::remainder(dir(k - 1) - dir(k - 2), 2 * M_PI);
                        if (t0 * t1 < 0) jump = std::max(jump, std::min(std::fabs(t0), std::fabs(t1)));
                    }
                    CHECK(jump < 0.02);
                    if (jump >= 0.02) std::printf("uv dalga %g\n", jump);
                }
                ++n;
            }
    CHECK(n == 112);
}

// Takım ömrü, maliyet, NC karşılaştırma
void testShopTools() {
    {
        QTemporaryDir tmp;
        const QByteArray old = qgetenv("FURCAM_DATA_DIR");
        qputenv("FURCAM_DATA_DIR", tmp.path().toUtf8());
        const std::vector<toollife::Use> uses{{"freze|a", "T1", "Parmak 10", 6}, {"freze|b", "T2", "Küre 6", 2}, {"freze|a", "T4", "Parmak 10", 4}};
        CHECK(toollife::warnings(uses).isEmpty() && toollife::merged(uses).size() == 2 && toollife::merged(uses)[0].t == "T1, T4");
        toollife::Record r = toollife::find("freze|a");
        r.tool = "Parmak 10";
        r.limit = 45;
        r.price = 900;
        CHECK(toollife::put(r));
        CHECK(std::abs(toollife::costPerPart(uses) - 200) < 1e-9);
        CHECK(toollife::addParts(uses, 3) && std::abs(toollife::find("freze|a").used - 30) < 1e-9 && std::abs(toollife::find("freze|b").used - 6) < 1e-9);
        CHECK(toollife::partsLeft(toollife::find("freze|a"), 10) == 1 && toollife::partsLeft(toollife::find("freze|b"), 2) == -1);
        CHECK(toollife::warnings(uses).isEmpty() && toollife::warnings(uses, 2).size() == 1);
        CHECK(toollife::addParts(uses, 2) && toollife::warnings(uses).size() == 1 && toollife::warnings(uses)[0].contains("doldu"));
        CHECK(toollife::canUndo() && toollife::undoParts() && !toollife::canUndo() && std::abs(toollife::find("freze|a").used - 30) < 1e-9);
        CHECK(toollife::addParts(uses, 1) && toollife::renew("freze|a") && toollife::undoParts());
        CHECK(toollife::find("freze|a").used == 0 && toollife::find("freze|a").changed == 1 && std::abs(toollife::find("freze|b").used - 6) < 1e-9);
        if (old.isEmpty()) qunsetenv("FURCAM_DATA_DIR");
        else qputenv("FURCAM_DATA_DIR", old);
    }
    {
        cost::Input in;
        in.quantity = 10;
        in.cycleMin = 25;
        in.loadMin = 5;
        in.setupMin = 60;
        in.hourRate = 1000;
        in.kg = cost::weightKg(1000, 7.85);
        in.kgPrice = 100;
        in.toolPerPart = 15;
        in.otherPerPart = 100;
        in.profitPct = 25;
        in.vatPct = 20;
        const cost::Result r = cost::compute(in);
        CHECK(std::abs(r.machine - 500) < 1e-9 && std::abs(r.setup - 100) < 1e-9 && std::abs(r.material - 785) < 1e-9);
        CHECK(std::abs(r.cost - 1500) < 1e-9 && std::abs(r.unit - 1875) < 1e-9 && std::abs(r.net - 18750) < 1e-9 && std::abs(r.total - 22500) < 1e-6 && std::abs(r.lotHours - 6) < 1e-9);
        CHECK(cost::money(1234.5, "TL") == QStringLiteral("1.234,50 TL"));
    }
    {
        using ncdiff::Row;
        const QStringList a = QStringLiteral("%\nO1 (12.01)\nN10 G0 X10. Y5.\nN20 G1 Z-1. F200\nN30 X20.\nN40 M30").split('\n');
        const QStringList b = QStringLiteral("%\nO1 (23.12)\nN10 G0X10.Y5.\nN20 G1 Z-1.5 F200\nN25 M8\nN35 X20.\nN45 M30").split('\n');
        const ncdiff::Result r = ncdiff::compare(a, b);
        CHECK(r.changed == 1 && r.added == 1 && r.removed == 0 && r.blocks.size() == 1 && r.rows.size() == 7);
        CHECK(r.rows[3].kind == Row::Changed && r.rows[4].kind == Row::Added && r.rows[4].b == 4 && r.rows[5].a == 4 && r.rows[5].b == 5);
        CHECK(!ncdiff::compare(a, b, {false, false}).same() && ncdiff::compare(a, a).same() && ncdiff::compare(b, a).removed == 1);
        CHECK(ncdiff::compare({}, a).added == 6);
        std::vector<ncdiff::Word> x, y;
        ncdiff::wordDiff(a[3], b[3], x, y);
        CHECK(x.size() == 1 && y.size() == 1 && b[3].mid(y[0].at, y[0].size) == "Z-1.5");
        // Uzun program: hızlı ve doğru (her satır yerinde, sıra bozulmaz)
        QStringList la, lb;
        for (int i = 0; i < 60000; ++i) {
            const QString l = QStringLiteral("X%1 Y%2").arg(i * 0.013, 0, 'f', 3).arg((i * 7919) % 1000);
            la << l;
            if (i % 500 != 0) lb << l;
            if (i % 700 == 0) lb << QStringLiteral("M%1").arg(i);
        }
        QElapsedTimer t;
        t.start();
        const ncdiff::Result big = ncdiff::compare(la, lb);
        CHECK(big.changed + big.removed == 120 && big.changed + big.added == 86 && t.elapsed() < 5000);
        int pa = 0, pb = 0;
        for (const Row &w : big.rows) {
            if (w.a >= 0) CHECK(w.a == pa++);
            if (w.b >= 0) CHECK(w.b == pb++);
            if (w.kind == Row::Same) CHECK(la[w.a] == lb[w.b]);
        }
        CHECK(pa == la.size() && pb == lb.size());
    }
}

// Ölçme aracı: düz yüzey, et kalınlığı, delik çapı, eksenler arası, açı
void testMeasure() {
    using namespace measure;
    const Mesh m = makeTestPart(TestPart::BoltPlate);  // 160x100x30 plaka
    Finder f;
    f.setMesh(&m);
    auto at = [&](QVector3D o, QVector3D d) { QVector3D h; const int t = hitMesh(m, o, d.normalized(), h); return t < 0 ? Element() : f.at(t, h); };
    const Bounds b = m.bounds();
    const Element top = at({80, 50, 200}, {0, 0, -1}), bottom = at({80, 50, -200}, {0, 0, 1}), side = at({-50, 50, 15}, {1, 0, 0});
    CHECK(top.kind == Element::Plane && std::abs(top.thickness - 30) < 1e-3 && side.kind == Element::Plane);
    CHECK(between(top, bottom).title == QStringLiteral("30 mm"));
    CHECK(between(top, side).title == QStringLiteral("90°"));
    CHECK(describe(top, b.max).lines.first() == QStringLiteral("Z 0"));
    // Delikler: iç yüzeye eğik ışın
    const std::vector<Feature> feats = recognizeFeatures(m);
    std::vector<std::pair<Element, const Feature *>> holes;
    for (const Feature &h : feats) {
        if (h.type != Feature::Hole) continue;
        const float r = float(h.diameter / 2);
        const QVector3D c(float(h.center.x()), float(h.center.y()), float((h.topZ + h.bottomZ) / 2));
        const Element e = at(c, {1, 0.03f, 0});
        if (qEnvironmentVariableIsSet("FURCAM_TEST_MEASURE")) std::fprintf(stderr, "delik %s: tür %d r %.3f boy %.2f\n", qPrintable(h.describe()), int(e.kind), e.r, e.length);
        CHECK(e.kind == Element::Cylinder && e.inner && e.r < r + 0.02 && r - e.r < 0.52);  // pahlı delikte unsur çapı ağız çapıdır
        CHECK(std::hypot(e.center.x() - c.x(), e.center.y() - c.y()) < 0.01);
        holes.push_back({e, &h});
    }
    CHECK(holes.size() >= 2);
    if (holes.size() >= 2) {
        const Result r = between(holes.front().first, holes.back().first);
        const QPointF d = holes.back().second->center - holes.front().second->center;
        const double want = std::hypot(d.x(), d.y());
        CHECK(!r.marks.empty() && std::abs((r.marks[0].second - r.marks[0].first).length() - want) < 0.02);
        const Result w = between(holes.front().first, side);  // eksenden duvara
        CHECK(!w.marks.empty() && std::abs((w.marks[0].second - w.marks[0].first).length() - holes.front().second->center.x()) < 0.02);
    }
    // Yarım küre boşluk: R35
    const Mesh s = makeTestPart(TestPart::HemisphereCavity);
    f.setMesh(&s);
    QVector3D h;
    const int t = hitMesh(s, {70, 65, 100}, {0, 0, -1}, h);
    const Element ball = f.at(t, h);
    if (qEnvironmentVariableIsSet("FURCAM_TEST_MEASURE")) std::fprintf(stderr, "küre: tür %d r %.3f, %zu üçgen\n", int(ball.kind), ball.r, ball.tris.size());
    CHECK(ball.kind == Element::Sphere && ball.inner && std::abs(ball.r - 35) < 0.1);
    // 2B çizim
    Drawing2D dr;
    Polyline2D sq; sq.closed = true; sq.pts = {{0, 0}, {40, 0}, {40, 30}, {0, 30}};
    Polyline2D ci; ci.closed = true; ci.isCircle = true; ci.center = {20, 15}; ci.diameter = 10;
    for (int i = 0; i < 64; ++i) ci.pts.push_back(ci.center + QPointF(5 * std::cos(i * 0.09817477), 5 * std::sin(i * 0.09817477)));
    dr.items = {sq, ci};
    const Pick2D e1 = pick2D(dr, {0.2, 12}, 1), e2 = pick2D(dr, {39.7, 9}, 1), k = pick2D(dr, {24.9, 15.2}, 1), v = pick2D(dr, {39.6, 29.8}, 1), e3 = pick2D(dr, {15, 0.1}, 1);
    CHECK(between2D(e1, e2).title == QStringLiteral("40 mm") && between2D(e1, e3).title == QStringLiteral("90°"));
    CHECK(describe2D(k).title == QStringLiteral("Ø10") && between2D(k, e1).title == QStringLiteral("20 mm") && between2D(k, v).title == QStringLiteral("25 mm"));
}

// Yolu elle düzeltme: silme, bölme, kırpma, geçiş yüksekliği; yol kopuk olmaz, hızlı hareket malzemeye girmez
void testPathEdit() {
    using namespace pathedit;
    auto mv = [](Move::Type t, float x, float y, float z) { Move m; m.type = t; m.p = QVector3D(x, y, z); return m; };
    Toolpath tp;  // üç düz paso, Y 0 / 10 / 20, Z -1, güvenli 10
    for (int k = 0; k < 3; ++k) {
        const float y = 10.f * k;
        tp.moves.push_back(mv(Move::Rapid, 0, y, 10));
        tp.moves.push_back(mv(Move::Rapid, 0, y, 2));
        tp.moves.push_back(mv(Move::Plunge, 0, y, -1));
        tp.moves.push_back(mv(Move::Feed, 100, y, -1));
        tp.moves.push_back(mv(Move::Rapid, 100, y, 10));
    }
    CHECK(passes(tp).size() == 3 && std::abs(passes(tp)[1].length - 103) < 1e-3);
    // Boştaki hareket hiçbir zaman kütük üstünün (0) altında yana gitmez, inişte 0'ın altına hızlı inmez
    auto sane = [](const Toolpath &t) {
        for (size_t i = 1; i < t.moves.size(); ++i)
            if (t.moves[i].type == Move::Rapid && (t.moves[i].p.z() < 0 || (t.moves[i - 1].p.z() < 0 && std::hypot(t.moves[i].p.x() - t.moves[i - 1].p.x(), t.moves[i].p.y() - t.moves[i - 1].p.y()) > 1e-3))) return false;
        return t.moves.back().type == Move::Rapid && t.moves.back().p.z() >= 9.9f;
    };
    for (int k = 0; k < 3; ++k) {
        Toolpath t = tp;
        Edit e; e.passes = {k};
        CHECK(apply(t, e) && passes(t).size() == 2 && sane(t));
        CHECK(std::abs(passes(t)[0].length - 103) < 1e-3 && std::abs(t.moves[passes(t)[0].from].p.y() - (k == 0 ? 10 : 0)) < 1e-3);
    }
    {   // bölme + yarısını silme
        Toolpath t = tp;
        const Hit h = pick(t, QVector3D(40, 10.2f, 100), QVector3D(0, 0, -1), 1.0);
        CHECK(h.pass == 1 && std::abs(h.p.x() - 40) < 0.01);
        CHECK(pick(t, QVector3D(40, 5, 100), QVector3D(0, 0, -1), 1.0).pass == -1);
        Edit e; e.kind = Edit::Split; e.move = h.move; e.v[0] = h.t; e.enterZ = 1;
        CHECK(apply(t, e) && passes(t).size() == 4 && sane(t));
        CHECK(std::abs(passes(t)[1].length - 43) < 0.02 && std::abs(passes(t)[2].length - 62) < 0.02);
        Edit d; d.passes = {2};
        CHECK(apply(t, d) && passes(t).size() == 3 && sane(t));
    }
    for (bool in : {true, false}) {  // kırpma: X 30-60
        Toolpath t = tp;
        Edit e; e.kind = Edit::Crop; e.enterZ = 1; e.keepInside = in;
        const double box[6] = {30, 60, -5, 25, -5, 5};
        std::copy(box, box + 6, e.v);
        CHECK(apply(t, e) && passes(t).size() == (in ? 3u : 6u) && sane(t));
        double cut = 0;
        for (const Pass &p : passes(t))
            for (size_t i = p.from; i <= p.to; ++i) if (t.moves[i].type == Move::Feed) cut += t.segLength(i);
        CHECK(std::abs(cut - (in ? 90 : 210)) < 0.05);
        CHECK(!apply(t, e) || !in);  // ikinci kez kırpınca değişen yok
    }
    {   // geçiş yüksekliği ve ilerleme
        Toolpath t = tp;
        Edit e; e.kind = Edit::Retract; e.passes = {1}; e.v[0] = 3;
        CHECK(apply(t, e) && passes(t).size() == 3);
        const size_t f = passes(t)[1].from;
        float top = -1e9f;
        for (size_t i = passes(t)[0].to + 1; i < f; ++i) top = std::max(top, t.moves[i].p.z());
        CHECK(std::abs(top - 3) < 1e-4);
        Edit s; s.kind = Edit::Feed; s.passes = {0}; s.v[0] = 50;
        CHECK(apply(t, s) && std::abs(t.moves[passes(t)[0].to].feedPct - 50) < 1e-3 && std::abs(t.moves[passes(t)[1].to].feedPct - 100) < 1e-3);
        QByteArray k;
        const std::vector<Edit> back = fromText(toText({e, s}, "abc"), &k);
        CHECK(k == "abc" && back.size() == 2 && back[0].kind == Edit::Retract && back[0].v[0] == 3 && back[1].passes == std::vector<int>{0});
    }
    // Gerçek işlem: düzeltme yeniden hesapta sürer, ayar değişince uygulanmaz ve uyarır
    const Mesh m = makeTestPart(TestPart::SlopedPocket);
    ToolLibrary lib;
    Tool tool; tool.number = 1; tool.type = ToolType::FlatEndMill; tool.diameter = 12; tool.fluteLength = 40; tool.stickout = 60; tool.shankDiameter = 12;
    lib.tools.push_back(tool);
    MachiningContext ctx;
    ctx.mesh = &m; ctx.tools = &lib; ctx.model = m.bounds();
    ctx.stock = ctx.model;
    ctx.stock.max += QVector3D(0, 0, 1);
    Operation op;
    op.type = OpType::ZLevelRough;
    op.p = defaultParams(op.type, ctx);
    op.p.toolNumber = 1; op.p.stepDown = 4;
    CHECK(computeOperation(op, ctx) && blocked(op).isEmpty());
    const size_t n = passes(op.path).size();
    CHECK(n > 3);
    Edit crop; crop.kind = Edit::Crop; crop.enterZ = ctx.stock.max.z() + 1; crop.keepInside = false;
    const double box[6] = {60, 90, 30, 70, -100, 100};
    std::copy(box, box + 6, crop.v);
    Edit del; del.passes = {1};
    for (Edit *e : {&crop, &del}) e->enterZ = ctx.stock.max.z() + 1, e->reach = tool.diameter + 1;
    op.p.pathEdits = toText({del, crop}, key(op.path));
    CHECK(computeOperation(op, ctx));
    const QByteArray k1 = key(op.path);
    CHECK(op.warnings.isEmpty() && passes(op.path).size() != n);
    const SimResult r = simulate({&op}, ctx, 0.5);
    if (qEnvironmentVariableIsSet("FURCAM_TEST_UNDER")) {
        Operation raw = op;
        raw.p.pathEdits.clear();
        computeOperation(raw, ctx);
        const SimResult r0 = simulate({&raw}, ctx, 0.5);
        std::fprintf(stderr, "düzeltilen yol: oyma %.3f G0 %d, asıl: oyma %.3f G0 %d %s\n", r.maxGouge, r.rapidCollisions, r0.maxGouge, r0.rapidCollisions, qPrintable(r.messages.join('|')));
    }
    CHECK(r.rapidCollisions == 0 && r.maxGouge < 0.1);
    CHECK(computeOperation(op, ctx) && key(op.path) == k1);
    op.p.stepDown = 3;
    CHECK(computeOperation(op, ctx) && op.warnings.join(' ').contains(QStringLiteral("uygulanmadı")));
}

// Ters açı: T kanal frezesiyle T kanal; takım modele girmez, iki duvara ve tabana değer
void testUndercut() {
    Mesh m = makeTestPart(TestPart::TSlotPlate);
    ToolLibrary lib;
    auto tool = [&](int n, ToolType type, double d, double flute, double neck) {
        Tool t;
        t.number = n; t.type = type; t.diameter = d; t.fluteLength = flute; t.smallDiameter = neck; t.shankDiameter = 12; t.stickout = 60;
        lib.tools.push_back(t);
    };
    tool(1, ToolType::TSlot, 16, 6, 5);
    tool(2, ToolType::TSlot, 22, 10, 10);
    tool(3, ToolType::Lollipop, 8, 8, 3);
    tool(4, ToolType::TSlot, 30, 6, 8);
    tool(5, ToolType::FlatEndMill, 10, 30, 0);
    MachiningContext ctx;
    ctx.mesh = &m; ctx.tools = &lib; ctx.model = m.bounds();
    ctx.stock.min = ctx.model.min; ctx.stock.max = ctx.model.max;
    auto run = [&](int n, double step, double allow = 0) {
        Operation op;
        op.type = OpType::Undercut;
        op.p = defaultParams(OpType::Undercut, ctx);
        op.p.useStockTop = true; op.p.limitBottom = false;
        op.p.toolNumber = n; op.p.stepDown = step; op.p.allowance = allow;
        CHECK(computeOperation(op, ctx) == (n < 4));
        return op;
    };
    // Dikdörtgen kesit: takım merkezi y'de ±(11 - R - pay) dışına çıkamaz, kanal içindeyken
    for (int n : {1, 2, 3}) {
        const double mouth = n == 3 ? 9 : 6;
        if (n == 3)  // lolipop için ağzı genişlet: 12 -> 18
            for (Triangle &t : m.triangles)
                for (QVector3D &v : t.v) if (std::abs(std::abs(v.y() - 40) - 6) < 0.01f) v.setY(v.y() < 40 ? 31 : 49);
        for (double allow : {0.0, 0.3}) {
            if (n == 2 && allow > 0) continue;
            const Tool &t = *lib.find(n);
            const Operation op = run(n, n == 3 ? 1.0 : 5.0, allow);
            double yLo = 1e9, yHi = -1e9, zLo = 1e9, zHi = -1e9;
            bool bad = false, rapidIn = false;
            QVector3D prev;
            for (size_t i = 0; i < op.path.moves.size(); ++i) {
                const Move &mv = op.path.moves[i];
                if (mv.p.z() < 40) {
                    if (mv.type == Move::Feed && i && (prev.x() - 60) * (mv.p.x() - 60) <= 0) {  // kanal ortasından geçerken
                        const double u = std::abs(mv.p.x() - prev.x()) > 1e-6 ? (60 - prev.x()) / (mv.p.x() - prev.x()) : 0.0;
                        const double y = prev.y() + u * (mv.p.y() - prev.y());
                        yLo = std::min(yLo, y), yHi = std::max(yHi, y);
                        zLo = std::min(zLo, double(mv.p.z())), zHi = std::max(zHi, double(mv.p.z()));
                    }
                    const bool over = mv.p.x() > 0.5 && mv.p.x() < 119.5;
                    if (over && std::abs(mv.p.y() - 40) > 11 - t.diameter / 2 - allow + 0.03) bad = true;
                    if (over && std::abs(mv.p.y() - 40) > mouth - t.smallDiameter / 2) bad = true;
                    if (over && (mv.p.z() < 15 + allow - 0.01)) bad = true;
                    if (over && mv.type != Move::Feed && i && (mv.p - prev).z() != 0) rapidIn = true;  // kapalı yerde dikey hareket
                }
                prev = mv.p;
            }
            if (qEnvironmentVariableIsSet("FURCAM_TEST_UNDER"))
                std::fprintf(stderr, "T%d pay %.1f: %zu hareket y %.3f..%.3f z %.3f..%.3f %s\n", n, allow, op.path.moves.size(), yLo, yHi, zLo, zHi, qPrintable(op.warnings.join(QLatin1Char('|'))));
            CHECK(!bad && !rapidIn);
            const double reach = std::min(11 - t.diameter / 2 - allow, mouth - t.smallDiameter / 2 - 0.2);
            CHECK(std::abs(yLo - (40 - reach)) < 0.05 && std::abs(yHi - (40 + reach)) < 0.05);
            CHECK(std::abs(zLo - (15 + allow)) < 0.02);
            CHECK(op.warnings.isEmpty());
        }
    }
    CHECK(!run(4, 5).warnings.isEmpty());
    // Simülasyon: ağız önce Ø12 ile açılır, ters açı takımı çıkıntıya oyma saymaz, boynu ağza sığar
    const Mesh slot = makeTestPart(TestPart::TSlotPlate);
    ctx.mesh = &slot;
    Operation mouth;
    mouth.type = OpType::Contour2D;
    mouth.p.toolNumber = 6;
    tool(6, ToolType::FlatEndMill, 12, 40, 0);
    auto add = [&](Move::Type t, float x, float z) { Move q; q.type = t; q.p = QVector3D(x, 40, z); mouth.path.moves.push_back(q); };
    add(Move::Rapid, -10, 60);
    add(Move::Rapid, -10, 42);
    for (float z : {30.f, 20.f, 15.f}) {
        add(Move::Plunge, -10, z); add(Move::Feed, 130, z); add(Move::Rapid, 130, 60); add(Move::Rapid, -10, 60);
    }
    mouth.dirty = false;
    const Operation under = run(1, 5);
    const SimResult sr = simulate({&mouth, &under}, ctx, 0.5);
    if (qEnvironmentVariableIsSet("FURCAM_TEST_UNDER")) std::fprintf(stderr, "ters açı sim: oyma %.3f, G0 %d, sap %d, tutucu %d\n", sr.maxGouge, sr.rapidCollisions, sr.shankCollisions, sr.holderCollisions);
    CHECK(sr.maxGouge < 0.1 && sr.rapidCollisions == 0 && sr.shankCollisions == 0 && sr.holderCollisions == 0);
    CHECK(!run(5, 5).warnings.isEmpty());
}

static void testPartLayout() {
    ToolLibrary lib;
    for (int n : {1, 2}) {
        Tool t;
        t.number = n;
        t.type = n == 1 ? ToolType::FlatEndMill : ToolType::Drill;
        t.diameter = 10;
        lib.tools.push_back(t);
    }
    Operation a;
    a.name = "CEVRE";
    a.p.toolNumber = 1;
    a.p.rpm = 3000; a.p.feed = 500; a.p.plungeFeed = 200;
    auto mv = [&](Move::Type ty, float x, float y, float z) { Move m; m.type = ty; m.p = {x, y, z}; a.path.moves.push_back(m); };
    mv(Move::Rapid, -6, -6, 5); mv(Move::Plunge, -6, -6, -5); mv(Move::Feed, 56, -6, -5); mv(Move::Feed, 56, 36, -5); mv(Move::Rapid, 56, 36, 5);
    Operation b;
    b.name = "DELIK";
    b.type = OpType::Drilling;
    b.p.toolNumber = 2;
    b.p.rpm = 1000; b.p.feed = 100;
    DrillCycle c;
    c.kind = DrillCycle::Peck;
    c.holes = {{10, 10}, {40, 20}};
    c.topZ = 0; c.depthZ = -12; c.rPlane = 2; c.peck = 3;
    b.path.cycles.push_back(c);
    PartLayout l;
    l.kind = PartLayout::Grid;
    l.nx = 3; l.ny = 2; l.dx = 80; l.dy = 60;
    CHECK(l.parts() == 6 && near(l.offset(3).x(), 160, 1e-6) && near(l.offset(3).y(), 60, 1e-6) && near(l.offset(5).x(), 0, 1e-6));
    PostOptions po;
    const QString one = postMitsubishiM80({&a, &b}, lib, po);
    CHECK(!one.contains("G52") && !one.contains("M98"));
    po.single.copies = l.selects(54);
    po.single.copyRestore = l.restore(54);
    po.single.copyNote = l.describe(54);
    po.single.clearZ = 10;
    const QString code = postMitsubishiM80({&a, &b}, lib, po);
    if (qEnvironmentVariableIsSet("FURCAM_TEST_LAYOUT")) std::fprintf(stderr, "%s\n", qPrintable(code));
    CHECK(code.count("M06") == 2 && code.count("M98 H8001") == 6 && code.count("M98 H8002") == 6 && code.count("G52 X0. Y0.") == 5);
    nc::Options no;
    no.knownTools = {1, 2};
    const nc::Program p1 = nc::read(one, nc::Dialect::Mill, no), p6 = nc::read(code, nc::Dialect::Mill, no);
    for (const nc::Issue &i : p6.issues) std::fprintf(stderr, "  çoklu parça NC: %d %s\n", i.line + 1, qPrintable(i.text));
    CHECK(p6.count(nc::Issue::Error) == 0 && p6.count(nc::Issue::Warning) == p1.count(nc::Issue::Warning));
    CHECK(near(p6.feedLength, 6 * p1.feedLength, 0.01));
    CHECK(near(p6.cutBounds.max.x(), p1.cutBounds.max.x() + 160, 0.01) && near(p6.cutBounds.max.y(), p1.cutBounds.max.y() + 60, 0.01));
    // Parçalar arası yatay hareket yalnız geçiş yüksekliğinde
    for (const nc::Step &s : p6.steps)
        if (s.type == nc::Step::Rapid && std::hypot(s.to.x() - s.from.x(), s.to.y() - s.from.y()) > 45) CHECK(s.from.z() >= 9.99 && s.to.z() >= 9.99);
    PartLayout w;
    w.kind = PartLayout::Offsets;
    w.count = 3;
    po.single.copies = w.selects(54);
    po.single.copyRestore = w.restore(54);
    const QString off = postMitsubishiM80({&a, &b}, lib, po);
    CHECK(off.contains("\nG55\nG0 X-6. Y-6.\nZ10.\nM98 H8001") && off.contains("\nG56\n") && nc::read(off, nc::Dialect::Mill, no).count(nc::Issue::Error) == 0);
    w.extended = true;
    CHECK(w.selects(54)[2] == "G54.1 P3");
    po.single.copies = w.selects(54);
    CHECK(near(nc::read(postMitsubishiM80({&a, &b}, lib, po), nc::Dialect::Mill, no).feedLength, 3 * p1.feedLength, 0.01));
    // Uyarılar
    Bounds sb;
    sb.expand({0, 0, -20});
    sb.expand({50, 30, 0});
    MachineLimits m;
    CHECK(l.issues(sb, {&a}, lib, m, 54, {}).isEmpty());
    PartLayout tight = l;
    tight.dx = 58;
    CHECK(l.issues(sb, {&a}, lib, m, 54, {}).isEmpty() && tight.issues(sb, {&a}, lib, m, 54, {}).size() == 1);
    tight.dx = 40;
    CHECK(tight.issues(sb, {&a}, lib, m, 54, {}).size() == 1);
    tight.dx = 600;
    CHECK(tight.issues(sb, {&a}, lib, m, 54, {}).size() == 1);
    w.extended = false;
    CHECK(w.issues(sb, {&a}, lib, m, 54, {55}).size() == 1 && w.issues(sb, {&a}, lib, m, 58, {}).size() == 1);
    CHECK(PartLayout::fromJson(l.toJson()) == l);
}

// Gerçek kütük: birinci bağlamadan kalan parça ikincinin kütüğü olur
static void testStockBody() {
    Mesh box = makeTestPart(TestPart::BoltPlate);  // 160x100x30
    ToolLibrary lib;
    Tool t;
    t.number = 1;
    t.type = ToolType::FlatEndMill;
    t.diameter = 20;
    t.fluteLength = 60;
    lib.tools.push_back(t);
    MachiningContext c;
    c.mesh = &box;
    c.model = box.bounds();
    Stock st;
    st.offsetXY = 5;
    st.offsetTop = 1;
    st.offsetBottom = 5;
    c.stock = st.box(c.model);
    c.tools = &lib;
    const Bounds sb = c.stock;
    // Elle yazılmış yol: sol kenarda tabana kadar 15 mm kesik, ortada 10 mm derin kanal
    Operation op;
    op.p.toolNumber = 1;
    const float xl = sb.min.x() + 5, cy = 0.5f * (sb.min.y() + sb.max.y()), top = sb.max.z();
    auto mv = [&](Move::Type ty, float x, float y, float z) { Move m; m.type = ty; m.p = {x, y, z}; op.path.moves.push_back(m); };
    mv(Move::Rapid, xl, sb.min.y() - 15, top + 5);
    mv(Move::Plunge, xl, sb.min.y() - 15, sb.min.z() - 1);
    mv(Move::Feed, xl, sb.max.y() + 15, sb.min.z() - 1);
    mv(Move::Rapid, xl, sb.max.y() + 15, top + 5);
    mv(Move::Rapid, sb.max.x() + 15, cy, top + 5);
    mv(Move::Plunge, sb.max.x() + 15, cy, top - 10);
    mv(Move::Feed, sb.min.x() + 40, cy, top - 10);
    mv(Move::Rapid, sb.min.x() + 40, cy, top + 5);
    const auto left = remainingStock({&op}, c);
    CHECK(left && !left->empty());
    if (!left) return;
    Bounds lb = left->bounds();
    std::fprintf(stderr, "  kalan kütük: %zu üçgen, X %.2f..%.2f\n", left->triangles.size(), lb.min.x(), lb.max.x());
    CHECK(near(lb.min.x(), sb.min.x() + 15, 0.5) && near(lb.max.x(), sb.max.x(), 0.01) && near(lb.min.z(), sb.min.z(), 0.01) && near(lb.max.z(), top, 0.01));
    // Kapalı ağ: işaretli hacim beklenen değere yakın
    double vol = 0;
    for (const Triangle &q : left->triangles) vol += double(QVector3D::dotProduct(q.v[0], QVector3D::crossProduct(q.v[1], q.v[2]))) / 6.0;
    const double L = sb.size().x(), W = sb.size().y(), H = sb.size().z();
    const double expect = (L - 15) * W * H - 10 * 20 * (L - 40) - 10 * 157.08;
    std::fprintf(stderr, "  hacim %.0f, beklenen %.0f\n", vol, expect);
    CHECK(near(vol, expect, expect * 0.01));
    {   // Çevresi bitmiş parça: kalan kütüğün sınırı tam parçanın kenarıdır (G55 sıfırı ızgara kadar kaymaz)
        Operation o2 = op;
        o2.path.moves.clear();
        const Bounds &b = c.model;
        const float r = 10.05f, z = sb.min.z() - 1;
        const float X0 = b.min.x() - r, X1 = b.max.x() + r, Y0 = b.min.y() - r, Y1 = b.max.y() + r;
        for (const auto &[x, y, ty] : {std::tuple{X0, Y0, Move::Rapid}, {X1, Y0, Move::Feed}, {X1, Y1, Move::Feed}, {X0, Y1, Move::Feed}, {X0, Y0, Move::Feed}}) {
            Move m;
            m.type = ty;
            m.p = {x, y, z};
            o2.path.moves.push_back(m);
        }
        const auto k = remainingStock({&o2}, c);
        CHECK(k != nullptr);
        if (k) {
            const Bounds q = k->bounds();
            std::fprintf(stderr, "  bitmiş çevre: X %.3f..%.3f Y %.3f..%.3f, parça X %.3f..%.3f Y %.3f..%.3f\n", q.min.x(), q.max.x(), q.min.y(), q.max.y(), b.min.x(), b.max.x(), b.min.y(), b.max.y());
            CHECK(near(q.min.x(), b.min.x(), 0.01) && near(q.max.x(), b.max.x(), 0.01) && near(q.min.y(), b.min.y(), 0.01) && near(q.max.y(), b.max.y(), 0.01));
        }
    }
    // Çevrilmiş hali kütük: üstten düz, kesik taraf boş; projeyle gidip gelir
    QMatrix4x4 m;
    const QVector3D cc = c.model.center();
    m.translate(cc);
    m.rotate(180, 1, 0, 0);
    m.translate(-cc);
    auto fl = std::make_shared<Mesh>(*left);
    fl->transform(m);
    Stock s2;
    s2.setBody(fl, QStringLiteral("Bağlama 1"), "k");
    Mesh part = box;
    part.transform(m);
    MachiningContext c2 = c;
    c2.mesh = &part;
    c2.model = part.bounds();
    c2.stock = s2.box(c2.model);
    c2.stockBody = s2.body;
    const SimResult r = simulate({}, c2, 0.5);
    const double y = c2.model.center().y();
    CHECK(near(r.stock.sample(c2.stock.min.x() + 20, y), c2.stock.max.z(), 0.02));
    CHECK(near(c2.stock.min.x(), sb.min.x() + 15, 0.5));
    // İkinci bağlamadan sonra alttaki kanal korunur (alt yüzey kütükten gelir)
    const auto left2 = remainingStock({}, c2);
    CHECK(left2 != nullptr);
    if (left2) {
        double v2 = 0;
        for (const Triangle &q : left2->triangles) v2 += double(QVector3D::dotProduct(q.v[0], QVector3D::crossProduct(q.v[1], q.v[2]))) / 6.0;
        std::fprintf(stderr, "  ikinci bağlama hacim %.0f\n", v2);
        CHECK(near(v2, expect, expect * 0.015));
    }
    ProjectData d, e;
    d.mesh = part;
    d.stock = s2;
    d.tools = lib;
    QTemporaryDir dir;
    CHECK(saveProject(dir.filePath("a.fcam"), d) && loadProject(dir.filePath("a.fcam"), e));
    CHECK(e.stock.body && e.stock.body->triangles.size() == fl->triangles.size() && e.stock.bodyKey == "k" && e.stock.bodyName == s2.bodyName);
    CHECK(e.stock.manual && near(e.stock.manualBox.max.z(), s2.manualBox.max.z(), 1e-3));
    s2.clearBody();
    CHECK(!s2.manual && s2.box(c2.model).valid);
    // Kaba işleme: kesilmiş kenarda havada dolaşmaz (yol dolu kutudan kısa), sonuç oymasız
    auto rough = [&](bool real, OpType ty) {
        MachiningContext k = c;
        Mesh cut = *left;
        if (real) k.stockBody = std::make_shared<const Mesh>(cut);
        Operation o;
        o.type = ty;
        o.p = defaultParams(ty, k);
        o.p.toolNumber = 1;
        CHECK(computeOperation(o, k));
        double len = 0;
        for (size_t i = 1; i < o.path.moves.size(); ++i)
            if (o.path.moves[i].type != Move::Rapid) len += (o.path.moves[i].p - o.path.moves[i - 1].p).length();
        k.stockBody = std::make_shared<const Mesh>(cut);
        const SimResult q = simulate({&o}, k, 0.5);
        std::fprintf(stderr, "  %s %s: %.0f mm, oyma %.2f, G0 çarpma %d\n", qPrintable(o.typeName()), real ? "gerçek kütük" : "kutu", len, q.maxGouge, q.rapidCollisions);
        CHECK(q.rapidCollisions == 0);  // oyma aranmaz: kesik parçanın içinden geçiyor
        return len;
    };
    for (OpType ty : {OpType::ZLevelRough, OpType::AdaptiveRough}) {
        const double a = rough(false, ty), b = rough(true, ty);
        CHECK(b < a * 0.99);
    }
}

static void testStepHoles() {
    const Mesh m = makeTestPart(TestPart::BoltPlate);
    const std::vector<Feature> raw = recognizeFeatures(m);
    FeatureSearchOptions o;
    const std::vector<Feature> F = filterFeatures(raw, o);
    int cb = 0, sink = 0, cham = 0, steps = 0, holes = 0;
    for (const Feature &f : F) {
        if (f.type == Feature::Hole || f.type == Feature::StepBore || f.type == Feature::Cavity) std::fprintf(stderr, "  %s\n", qPrintable(f.describe()));
        holes += f.type == Feature::Hole;
        steps += f.type == Feature::StepBore;
        if (f.type == Feature::Hole) {
            CHECK(!f.steps.isEmpty() && near(f.topZ, 30, 0.01));
            if (near(f.diameter, 9, 0.02)) { ++cb; CHECK(f.through); }
            if (near(f.diameter, 6.6, 0.02)) { ++sink; CHECK(f.through); }
            if (near(f.diameter, 10, 0.02)) { ++cham; CHECK(!f.through && near(f.bottomZ, 10, 0.05)); }
        }
        if (f.type == Feature::StepBore && near(f.diameter, 15, 0.02)) CHECK(f.coneAngle == 0 && near(f.bottomZ, 21.4, 0.01) && !f.through && near(f.innerDiameter, 9, 0.02));
        if (f.type == Feature::StepBore && near(f.diameter, 12, 0.02)) CHECK(near(f.coneAngle, 90, 0.6) && near(f.bottomZ, 27.3, 0.01));
    }
    CHECK(holes == 8 && cb == 4 && sink == 2 && cham == 2 && steps == 8);
    // birleştirme kapalı: eskisi gibi ayrı delikler, ama havuz artık boydan boya sayılmaz
    o.mergeCoaxial = false;
    int cbSep = 0;
    for (const Feature &f : filterFeatures(raw, o)) {
        CHECK(f.type != Feature::StepBore);
        if (f.type == Feature::Hole && near(f.diameter, 15, 0.02)) { ++cbSep; CHECK(!f.through && near(f.bottomZ, 21.4, 0.01)); }
    }
    CHECK(cbSep == 4);
    // plan ve yollar
    ToolLibrary lib = ToolLibrary::defaults();
    int no = 900;
    for (double d : {9.0, 6.6, 10.0}) { Tool t = *lib.find(6); t.type = ToolType::Drill; t.diameter = d; t.number = ++no; lib.tools.push_back(t); }
    { Tool t; t.type = ToolType::Countersink; t.diameter = 12; t.smallDiameter = 1; t.pointAngle = 90; t.fluteLength = 6; t.stickout = 40; t.number = ++no; lib.tools.push_back(t); }
    strat::RuleSet rules = strat::RuleSet::defaults();
    const strat::Plan p = strat::planFeatures(F, {}, lib, rules, 30, 30);
    std::fprintf(stderr, "  eksik: %s\n", qPrintable(p.missing.join("; ")));
    int nDrill = 0, nCb = 0, nSink = 0;
    MachiningContext ctx;
    ctx.mesh = &m;
    ctx.features = &F;
    ctx.tools = &lib;
    ctx.model = ctx.stock = m.bounds();
    for (const strat::PlannedOp &po : p.ops) {
        std::fprintf(stderr, "  %d %s | %s\n", po.stage, qPrintable(po.name), qPrintable(po.toolText));
        const bool pool = po.name.startsWith(QStringLiteral("Havuz")), cone = po.name.startsWith(QStringLiteral("Havşa"));
        nDrill += po.name.startsWith(QStringLiteral("Delik"));
        nCb += pool;
        nSink += cone;
        if (!pool && !cone) continue;
        CHECK(po.type == OpType::Drilling && po.features.size() == (pool ? 4u : 2u));
        ::Operation op;
        op.type = po.type;
        op.p = defaultParams(op.type, ctx);
        op.p.toolNumber = po.toolNumber;
        op.p.features = po.features;
        op.p.modelType = 0;
        op.p.holeStrategy = po.holeStrategy;
        op.p.zFromFeatures = !po.fixedDepth;
        if (po.fixedDepth) { op.p.useStockTop = false; op.p.topZ = po.topZ; op.p.bottomZ = po.topZ - po.depth; }
        CHECK(computeOperation(op, ctx));
        double zmin = 1e9;
        for (const ::Move &mv : op.path.moves) zmin = std::min<double>(zmin, mv.p.z());
        const double want = pool ? 21.4 : near(F[size_t(po.features[0])].diameter, 12, 0.1) ? 30 - 5.5 : 30 - 5.0;
        CHECK(near(zmin, want, 0.03));
        for (const QString &w : op.warnings) std::fprintf(stderr, "    uyarı: %s\n", qPrintable(w));
    }
    CHECK(nDrill == 3 && nCb == 1 && nSink == 2);
    // yalnız delik seçilince havuzu da gelir
    int first = -1;
    for (int i = 0; i < int(F.size()); ++i) if (first < 0 && F[size_t(i)].type == Feature::Hole && near(F[size_t(i)].diameter, 9, 0.02)) first = i;
    const strat::Plan one = strat::planFeatures(F, {first}, lib, rules, 30, 30);
    CHECK(std::any_of(one.ops.begin(), one.ops.end(), [](const strat::PlannedOp &q) { return q.name.startsWith(QStringLiteral("Havuz")) && q.features.size() == 1; }));
}

static void testFaz5() {
    // Unsur tanıma: kalıp plakası (4 boydan boya Ø10.5, 2 kör Ø8.5x20, cep 80x50x15 + tabanında Ø6.6x10, dairesel cep Ø40x8)
    const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
    const std::vector<Feature> F = recognizeFeatures(m);
    int through = 0, blind = 0, floorHole = 0, pocket = -1, circ = -1, flats = 0;
    for (size_t i = 0; i < F.size(); ++i) {
        const Feature &f = F[i];
        if (f.type == Feature::Hole && std::abs(f.diameter - 10.5) < 0.2 && f.through) ++through;
        if (f.type == Feature::Hole && std::abs(f.diameter - 8.5) < 0.2 && !f.through && std::abs(f.bottomZ - 20) < 0.6) ++blind;
        if (f.type == Feature::Hole && std::abs(f.diameter - 6.6) < 0.2 && std::abs(f.topZ - 25) < 0.1 && std::abs(f.bottomZ - 15) < 0.6) ++floorHole;
        if (f.type == Feature::Hole && std::abs(f.diameter - 40) < 0.5) circ = int(i);
        if (f.type == Feature::Pocket) pocket = int(i);
        if (f.type == Feature::Flat) ++flats;
    }
    CHECK(through == 4);
    CHECK(blind == 2);
    CHECK(floorHole == 1);
    CHECK(circ >= 0 && std::abs(F[size_t(circ)].bottomZ - 32) < 0.6);
    CHECK(pocket >= 0 && std::abs(F[size_t(pocket)].bottomZ - 25) < 0.1 && std::abs(F[size_t(pocket)].topZ - 40) < 0.1);
    CHECK(flats >= 2);
    if (pocket < 0 || circ < 0) return;

    ToolLibrary lib = ToolLibrary::defaults();
    MachiningContext c;
    c.mesh = &m;
    c.tools = &lib;
    c.model = m.bounds();
    c.features = &F;
    Stock s;
    s.offsetXY = 0;
    s.offsetTop = 0;
    c.stock = s.box(c.model);

    // Seçili cebe adaptif kaba: takım merkezi cep içinde kalır, tabana iner, oyma yok
    Operation a;
    a.type = OpType::AdaptiveRough;
    a.p = defaultParams(a.type, c);
    a.p.toolNumber = 2;  // D10
    a.p.stepDown = 8;
    a.p.features = {pocket};
    CHECK(computeOperation(a, c));
    double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9, zmin = 1e9;
    for (const auto &mv : a.path.moves)
        if (mv.type != Move::Rapid) {
            x0 = std::min<double>(x0, mv.p.x());
            x1 = std::max<double>(x1, mv.p.x());
            y0 = std::min<double>(y0, mv.p.y());
            y1 = std::max<double>(y1, mv.p.y());
            zmin = std::min<double>(zmin, mv.p.z());
        }
    CHECK(x0 > 40 + 5 - 0.1 && x1 < 120 - 5 + 0.1 && y0 > 35 + 5 - 0.1 && y1 < 85 - 5 + 0.1);  // cep 40..120 x 35..85, R5
    CHECK(x0 < 47 && x1 > 113 && y0 < 42 && y1 > 78);  // cebin tamamı işlenir
    CHECK(zmin < 25.5 && zmin > 25.0);
    const SimResult ra = simulate({&a}, c, 0.5);
    CHECK(ra.maxGouge < 0.05);
    CHECK(ra.rapidCollisions == 0);

    // Dairesel cebe 2D cep: Z unsurdan alınır
    Operation p2;
    p2.type = OpType::Pocket2D;
    p2.p = defaultParams(p2.type, c);
    p2.p.toolNumber = 2;
    p2.p.features = {circ};
    CHECK(computeOperation(p2, c));
    CHECK(std::abs(p2.p.topZ - 40) < 0.1 && std::abs(p2.p.bottomZ - F[size_t(circ)].bottomZ) < 0.01);
    const SimResult rp = simulate({&p2}, c, 0.5);
    CHECK(rp.maxGouge < 0.05);

    // Delik unsurları: derinliğe göre gruplanır, boydan boya delikte uç alttan çıkar
    std::vector<int> holes;
    for (size_t i = 0; i < F.size(); ++i)
        if (F[i].type == Feature::Hole && F[i].diameter < 12) holes.push_back(int(i));
    Operation d;
    d.type = OpType::Drilling;
    d.p = defaultParams(d.type, c);
    d.p.toolNumber = 6;
    d.p.features = holes;
    CHECK(computeOperation(d, c));
    CHECK(d.path.cycles.size() == 3);
    size_t nh = 0;
    bool throughOk = false, floorOk = false;
    for (const auto &cy : d.path.cycles) {
        nh += cy.holes.size();
        if (cy.holes.size() == 4 && cy.depthZ < -1.0) throughOk = true;
        if (cy.holes.size() == 1 && std::abs(cy.topZ - 25) < 0.1 && std::abs(cy.depthZ - 15) < 0.6) floorOk = true;
    }
    CHECK(nh == 7);
    CHECK(throughOk);
    CHECK(floorOk);

    // Bitirme yolu seçili cebe kırpılır
    Operation f;
    f.type = OpType::ParallelFinish;
    f.p = defaultParams(f.type, c);
    f.p.toolNumber = 4;
    f.p.resolution = 0.25;
    f.p.stepOverPct = 25;
    f.p.features = {pocket};
    CHECK(computeOperation(f, c));
    bool inside = true;
    for (const auto &mv : f.path.moves)
        if (mv.type == Move::Feed && (mv.p.x() < 39.5 || mv.p.x() > 120.5 || mv.p.y() < 34.5 || mv.p.y() > 85.5)) inside = false;
    CHECK(inside);
    CHECK(f.path.feedLength() > 1000);

    // Bölge testleri
    const auto reg = featureRegion(F, {pocket});
    CHECK(regionContains(reg, QPointF(80, 60)));
    CHECK(!regionContains(reg, QPointF(10, 10)));
}

static void testFaz6() {
    ToolLibrary lib = ToolLibrary::defaults();
    auto mk = [&](const Mesh &m, const std::vector<Feature> *F, MachiningContext &c) {
        c.mesh = &m;
        c.tools = &lib;
        c.model = m.bounds();
        c.features = F;
        Stock s;
        s.offsetXY = 0;
        s.offsetTop = 0;
        c.stock = s.box(c.model);
    };
    auto run = [&](OpType t, int tool, const MachiningContext &c, double res, std::vector<int> feats = {}) {
        Operation o;
        o.type = t;
        o.p = defaultParams(t, c);
        o.p.toolNumber = tool;
        o.p.resolution = res;
        o.p.features = feats;
        const bool ok = computeOperation(o, c);
        if (!ok) std::fprintf(stderr, "  %s: %s\n", o.typeName().toUtf8().constData(), o.warnings.join(" | ").toUtf8().constData());
        return std::make_pair(ok, o);
    };
    {  // Kalıp plakası: taban finiş cep tabanını (Z=25) ve ada/kat tabanlarını sabit Z'de işler
        const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
        const std::vector<Feature> F = recognizeFeatures(m);
        MachiningContext c;
        mk(m, &F, c);
        auto [ok, o] = run(OpType::FloorFinish, 2, c, 0.5);
        CHECK(ok);
        bool floor25 = false;
        for (const Move &mv : o.path.moves)
            if (mv.type == Move::Feed && std::abs(mv.p.z() - 25) < 0.05) floor25 = true;
        CHECK(floor25);
        // Delikleri kapat: paralel bitirmede takım Ø10.5 deliklere inmez
        {
            Operation pf;
            pf.type = OpType::ParallelFinish;
            pf.p = defaultParams(pf.type, c);
            pf.p.toolNumber = 3;
            pf.p.resolution = 0.5;
            pf.p.stepOverPct = 20;
            Operation cap = pf;
            cap.p.capHoles = true;
            CHECK(computeOperation(pf, c) && computeOperation(cap, c));
            auto deepInHoles = [&](const Operation &o) {
                int n = 0;
                for (const Feature &f : F)
                    if (f.type == Feature::Hole)
                        for (const Move &mv : o.path.moves)
                            if (mv.type != Move::Rapid && std::hypot(mv.p.x() - f.center.x(), mv.p.y() - f.center.y()) < 0.5 && mv.p.z() < f.topZ - 1) ++n;
                return n;
            };
            CHECK(deepInHoles(cap) == 0);
        }
        // Delik unsurundan diş açma: helis üst Z'ye çıkar, sabit yarıçapta
        int hole = -1;
        for (size_t i = 0; i < F.size(); ++i)
            if (F[i].type == Feature::Hole && std::abs(F[i].diameter - 10.5) < 0.2) hole = int(i);
        CHECK(hole >= 0);
        if (hole >= 0) {
            Operation th;
            th.type = OpType::ThreadMill;
            th.p = defaultParams(th.type, c);
            th.p.toolNumber = 2;
            th.p.threadDia = 10.5;
            th.p.threadPitch = 1.5;
            th.p.topZ = 40;
            th.p.bottomZ = 30;
            th.p.features = {hole};
            th.p.zFromFeatures = false;
            Operation th2 = th;
            th2.p.toolNumber = 1;
            const bool okT = computeOperation(th2, c);
            // T1 (küçük takım) deliğe sığar; yol var ve helis merkez çevresinde
            if (okT) {
                double maxz = -1e9;
                for (const Move &mv : th2.path.moves) maxz = std::max<double>(maxz, mv.type == Move::Feed ? mv.p.z() : -1e9);
                CHECK(maxz > 39 && maxz <= 40.01);
            }
            // Çok ağızlı diş: 2 ağız = iki helis, her biri yarı tur sayısında
            Operation th3 = th2;
            th3.p.threadStarts = 2;
            if (okT && computeOperation(th3, c)) {
                int plunges2 = 0, plunges1 = 0;
                for (const Move &mv : th3.path.moves) plunges2 += mv.type == Move::Plunge;
                for (const Move &mv : th2.path.moves) plunges1 += mv.type == Move::Plunge;
                CHECK(plunges2 == 2 * plunges1);
                CHECK(std::abs(double(th3.path.moves.size()) - double(th2.path.moves.size())) < th2.path.moves.size() * 0.2);
            }
        }
    }
    {  // Yarım küre: ofset (sabit aralıklı), yansıtma, çürüterek kaba, köşe temizleme, yüzey formu, son pas
        const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
        MachiningContext c;
        mk(m, nullptr, c);
        const HeightMap h = HeightMap::fromMesh(m, 0.25, 20, 0);
        for (OpType t : {OpType::Scallop, OpType::ProjectBoundary, OpType::ProjectCircular, OpType::SurfaceForm, OpType::SpringPass}) {
            auto [ok, o] = run(t, 3, c, 0.25);
            CHECK(ok);
            // Küre uçlu takım: hiçbir kesme noktası modelin içine girmemeli
            int bad = 0;
            for (const Move &mv : o.path.moves) {
                if (mv.type == Move::Rapid) continue;
                if (mv.p.x() < 8 || mv.p.y() < 8 || mv.p.x() > 112 || mv.p.y() > 112) continue;
                if (h.sample(mv.p.x(), mv.p.y()) > mv.p.z() + 0.2) ++bad;
            }
            if (bad) std::fprintf(stderr, "  %s: %d nokta modelin içinde\n", o.typeName().toUtf8().constData(), bad);
            CHECK(bad == 0);
        }
        auto [okP, p] = run(OpType::PlungeRough, 2, c, 0.5);
        CHECK(okP && !p.path.moves.empty());
        double zmin = 1e9;
        for (const Move &mv : p.path.moves) zmin = std::min<double>(zmin, mv.p.z());
        CHECK(zmin > 4 && zmin < 20);
    }
    {  // Köşe temizleme: eğimli cebin R5 köşelerinde ve taban birleşiminde çizgi bulur
        const Mesh m = makeTestPart(TestPart::SlopedPocket, 1.0);
        MachiningContext c;
        mk(m, nullptr, c);
        auto [ok, o] = run(OpType::CornerClean, 3, c, 0.2);
        CHECK(ok);
        CHECK(o.path.moves.size() > 50);
        // Artık köşe: önceki takım D10 küre (T3) sonrası D4 küre (T5) köşe bandını pasolarla alır
        Operation rc;
        rc.type = OpType::CornerClean;
        rc.p = defaultParams(rc.type, c);
        rc.p.toolNumber = 5;
        rc.p.resolution = 0.2;
        rc.p.stockType = 1;
        rc.p.refToolNumber = 3;
        rc.p.stepOverPct = 30;
        const bool okRc = computeOperation(rc, c);
        if (!okRc) std::fprintf(stderr, "  artik kose: %s\n", rc.warnings.join(" | ").toUtf8().constData());
        CHECK(okRc && rc.path.feedLength() > 20);
        CHECK(rc.path.notes.join(" ").contains(QStringLiteral("Artık köşe")));
    }
}

// v0.6.2: işlem penceresinin yeni kaba işleme ayarları motorda çalışıyor, oyma / G00 çarpması yok
static void testRoughOptions() {
    const Mesh m = makeTestPart(TestPart::DeepRibs, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 2);
    struct Case { const char *name; std::function<void(OpParams &)> set; OpType type; };
    const std::vector<Case> cases = {
        {"forma gore", [](OpParams &p) { p.roughStrategy = 0; }, OpType::ZLevelRough},
        {"forma gore + son paso + yumusat", [](OpParams &p) { p.roughStrategy = 0; p.finalStepPct = 10; p.smoothCorners = true; }, OpType::ZLevelRough},
        {"paralel 45 + son paso", [](OpParams &p) { p.angleDeg = 45; p.finalStepPct = 10; p.cutDir = 0; }, OpType::ZLevelRough},
        {"ara kaba + duz alan + esit", [](OpParams &p) { p.interRough = true; p.detectFlats = true; p.evenSteps = true; p.stepDown = 6; }, OpType::ZLevelRough},
        {"bolgesel + helis", [](OpParams &p) { p.regional = true; p.approach = 1; p.roughStrategy = 0; }, OpType::ZLevelRough},
        {"dik dalis + guvenli baglanti", [](OpParams &p) { p.approach = 3; p.centerCutting = true; p.linkMethod = 2; p.order = 1; }, OpType::ZLevelRough},
        {"acik cep kapali + xy/z pay", [](OpParams &p) { p.closeOpenPockets = true; p.useXYZAllowance = true; p.xyAllowance = 0.5; p.zAllowance = 0.2; }, OpType::ZLevelRough},
        {"adaptif temizleme + kaldirma", [](OpParams &p) { p.cleanupPass = true; p.linkLift = 0.2; p.detectFlats = true; }, OpType::AdaptiveRough},
        {"adaptif acik cep kapali", [](OpParams &p) { p.closeOpenPockets = true; p.linkMethod = 1; p.approachDist = 2; }, OpType::AdaptiveRough},
    };
    for (const Case &c : cases) {
        Operation op;
        op.type = c.type;
        op.name = c.name;
        op.p = defaultParams(c.type, ctx);
        op.p.toolNumber = 2;  // D10 düz
        op.p.resolution = 0.5;
        op.p.stepDown = c.type == OpType::AdaptiveRough ? 10 : 5;
        c.set(op.p);
        const bool ok = computeOperation(op, ctx);
        const SimResult s = ok ? simulate({&op}, ctx, 0.5) : SimResult{};
        std::fprintf(stderr, "  %-34s ok=%d hareket=%zu hacim=%.0f oyma=%d G00=%d\n", c.name, ok, op.path.moves.size(), s.removedVolume, s.gougeCells,
                     s.rapidCollisions);
        CHECK(ok);
        CHECK(s.gougeCells == 0);
        CHECK(s.rapidCollisions == 0);
        CHECK(s.removedVolume > 50);
    }
}

// Sadeleştirilmiş yolu ince örnekleyip orijinal noktalara en büyük uzaklığı bulur
static double fitDeviation(const QVector3D &start, const std::vector<QVector3D> &pts, const std::vector<FitSegment> &segs) {
    std::vector<QVector3D> dense;
    QVector3D cur = start;
    dense.push_back(cur);
    for (const FitSegment &s : segs) {
        if (s.kind == FitSegment::Line) {
            for (int k = 1; k <= 200; ++k) dense.push_back(cur + (s.end - cur) * (k / 200.0f));
        } else {
            const double a0 = std::atan2(cur.y() - s.center.y(), cur.x() - s.center.x());
            double a1 = std::atan2(s.end.y() - s.center.y(), s.end.x() - s.center.x());
            const double r = std::hypot(cur.x() - s.center.x(), cur.y() - s.center.y());
            if (s.kind == FitSegment::ArcCCW) { while (a1 <= a0) a1 += 2 * M_PI; }
            else { while (a1 >= a0) a1 -= 2 * M_PI; }
            for (int k = 1; k <= 400; ++k) {
                const double t = k / 400.0, a = a0 + (a1 - a0) * t;
                dense.emplace_back(s.center.x() + r * std::cos(a), s.center.y() + r * std::sin(a), cur.z() + (s.end.z() - cur.z()) * t);
            }
        }
        cur = s.end;
    }
    double worst = 0;
    for (const QVector3D &p : pts) {
        double best = 1e9;
        for (size_t k = 1; k < dense.size(); ++k) {
            const QVector3D a = dense[k - 1], d = dense[k] - a;
            const float L2 = QVector3D::dotProduct(d, d);
            const float t = L2 > 0 ? std::clamp(QVector3D::dotProduct(p - a, d) / L2, 0.0f, 1.0f) : 0.0f;
            best = std::min<double>(best, (p - (a + d * t)).length());
        }
        worst = std::max(worst, best);
    }
    // Son nokta tam olmalı
    worst = std::max<double>(worst, (cur - pts.back()).length());
    return worst;
}

static void testPathFit() {
    FitOptions fo;
    fo.tolerance = 0.01;
    // 1) X boyunca her 0.1 mm nokta (ekran görüntüsündeki durum) → tek G1
    {
        std::vector<QVector3D> pts;
        for (int k = 1; k <= 50; ++k) pts.emplace_back(14.0f - 0.1f * k, -35.0f, -2.0f);
        const auto segs = fitPath(QVector3D(14, -35, -2), pts, fo);
        CHECK(segs.size() == 1 && segs[0].kind == FitSegment::Line);
        CHECK(near(segs[0].end.x(), 9.0));
    }
    // 2) Köşe korunur: L şekli → iki G1
    {
        std::vector<QVector3D> pts;
        for (int k = 1; k <= 100; ++k) pts.emplace_back(0.1f * k, 0, 0);
        for (int k = 1; k <= 100; ++k) pts.emplace_back(10, 0.1f * k, 0);
        const auto segs = fitPath(QVector3D(0, 0, 0), pts, fo);
        CHECK(segs.size() == 2);
        CHECK(fitDeviation(QVector3D(0, 0, 0), pts, segs) <= 0.0101);
    }
    // 3) R20 çeyrek daire, 0.1 mm adım → tek G3 yay
    {
        std::vector<QVector3D> pts;
        const double r = 20;
        const int n = 314;
        for (int k = 1; k <= n; ++k) {
            const double a = (M_PI / 2) * k / n;
            pts.emplace_back(r * std::cos(a), r * std::sin(a), -1);
        }
        const auto segs = fitPath(QVector3D(r, 0, -1), pts, fo);
        CHECK(segs.size() == 1 && segs[0].kind == FitSegment::ArcCCW);
        CHECK(near(segs[0].center.x(), 0, 0.01) && near(segs[0].center.y(), 0, 0.01));
        CHECK(fitDeviation(QVector3D(r, 0, -1), pts, segs) <= 0.0101);
        // Ters yön → G2
        std::vector<QVector3D> rev(pts.rbegin() + 1, pts.rend());
        rev.emplace_back(r, 0, -1);
        const auto segs2 = fitPath(pts.back(), rev, fo);
        CHECK(segs2.size() == 1 && segs2[0].kind == FitSegment::ArcCW);
        // Yay kapalıyken çok sayıda kısa G1 olur ama tolerans yine tutar
        FitOptions noArc = fo;
        noArc.arcs = false;
        const auto segs3 = fitPath(QVector3D(r, 0, -1), pts, noArc);
        CHECK(segs3.size() > 5 && segs3.size() < 100);
        CHECK(fitDeviation(QVector3D(r, 0, -1), pts, segs3) <= 0.0101);
    }
    // 4) Rastgele 3D eğri (yüzey bitirme benzeri): sapma toleransı aşmamalı
    {
        std::vector<QVector3D> pts;
        for (int k = 1; k <= 1500; ++k) {
            const double x = 0.1 * k;
            pts.emplace_back(x, 3 * std::sin(x / 7), 2 * std::cos(x / 3) + 0.5 * std::sin(x));
        }
        const QVector3D st(0, 0, 2);
        const auto segs = fitPath(st, pts, fo);
        CHECK(segs.size() < pts.size() / 2);
        CHECK(fitDeviation(st, pts, segs) <= 0.0101);
    }

    // 5) Post: düz hat tek blok, yay G2/G3 I J
    {
        ToolLibrary lib = ToolLibrary::defaults();
        Operation op;
        op.name = "Deneme";
        op.type = OpType::Contour2D;
        op.p.toolNumber = lib.tools.front().number;
        op.p.feed = 1000;
        op.p.plungeFeed = 300;
        op.path.moves.push_back({Move::Rapid, QVector3D(20, 0, 5)});
        op.path.moves.push_back({Move::Plunge, QVector3D(20, 0, -1)});
        for (int k = 1; k <= 314; ++k) {
            const double a = (M_PI / 2) * k / 314;
            op.path.moves.push_back({Move::Feed, QVector3D(20 * std::cos(a), 20 * std::sin(a), -1)});
        }
        for (int k = 1; k <= 200; ++k) op.path.moves.push_back({Move::Feed, QVector3D(-0.1f * k, 20, -1)});
        op.path.moves.push_back({Move::Rapid, QVector3D(-20, 20, 5)});
        PostOptions po;
        const QString g = postMitsubishiM80({&op}, lib, po);
        // Çeyrek daire tek G03 (teğet doğrunun ilk birkaç noktası tolerans içinde yaya katılabilir)
        CHECK(g.count("G3 ") == 1 && g.contains(" I-20.0") && !g.contains("G2 "));
        CHECK(g.count("G1 ") == 2);  // dalma + yay sonrası düz hat
        CHECK(g.contains("G1 X-20."));
        CHECK(!g.contains("X-0.1\n"));
        po.tolerance = 0;  // eski davranış: her nokta
        const QString g0 = postMitsubishiM80({&op}, lib, po);
        CHECK(g0.count('\n') > g.count('\n') + 400);
    }
}


// v0.10: işlem penceresindeki ortak ayarlar tüm stratejilerde takım yoluna ve G-koda yansır
static double feedLen(const Operation &o) { return o.path.feedLength(); }
static double minCutZ(const Operation &o) {
    double z = 1e9;
    for (const Move &m : o.path.moves)
        if (m.type != Move::Rapid) z = std::min<double>(z, m.p.z());
    return z;
}
static void testCommonOptions() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    const double safeTop = ctx.stock.max.z() + 10;
    Operation rough;
    rough.type = OpType::ZLevelRough;
    rough.name = "kaba";
    rough.p = defaultParams(OpType::ZLevelRough, ctx);
    rough.p.toolNumber = 1;
    rough.p.stepDown = 2;
    rough.p.resolution = 0.5;
    CHECK(computeOperation(rough, ctx));

    auto make = [&](OpType t, const std::function<void(OpParams &)> &f) {
        Operation o;
        o.type = t;
        o.name = "op";
        o.p = defaultParams(t, ctx);
        o.p.toolNumber = 3;
        o.p.resolution = 0.25;
        o.p.zStep = 1.0;
        o.p.stepOverPct = 15;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        return o;
    };
    auto safe = [&](const Operation &o, const char *what) {
        const SimResult r = simulate({&rough, &o}, ctx, 0.5);
        if (r.maxGouge >= 0.1 || r.rapidCollisions != 0)
            std::fprintf(stderr, "  %s: oyma %.3f mm, G00 carpma %d\n", what, r.maxGouge, r.rapidCollisions);
        CHECK(r.maxGouge < 0.1);
        CHECK(r.rapidCollisions == 0);
    };
    const Operation base = make(OpType::ZConstFinish, [](OpParams &) {});
    safe(base, "zsabit");
    // İşleme yönü: aynı / ters yönlü farklı yol, ikisi de güvenli
    const Operation conv = make(OpType::ZConstFinish, [](OpParams &q) { q.cutDir = 1; });
    safe(conv, "ters yonlu");
    CHECK(conv.path.moves.size() > 10 && base.path.moves.size() > 10);
    bool differs = false;
    for (size_t k = 0; k < std::min(base.path.moves.size(), conv.path.moves.size()) && !differs; ++k)
        differs = (base.path.moves[k].p - conv.path.moves[k].p).length() > 0.01f;
    CHECK(differs);
    // Derinlik sınırları
    const Operation lim = make(OpType::ZConstFinish, [](OpParams &q) {
        q.useStockTop = false;
        q.topZ = 15;
        q.limitBottom = true;
        q.bottomZ = 9;
    });
    double zmax = -1e9;
    for (size_t k = 1; k < lim.path.moves.size(); ++k)
        if (lim.path.moves[k].type == Move::Feed && std::abs(lim.path.moves[k].p.z() - lim.path.moves[k - 1].p.z()) < 1e-4)
            zmax = std::max<double>(zmax, lim.path.moves[k].p.z());
    CHECK(zmax <= 15 + 1e-3);
    CHECK(minCutZ(lim) >= 9 - 1e-3);
    // Z payı ayrı: paralel bitirmede taban 0,5 mm yukarıda
    const Operation zal = make(OpType::ParallelFinish, [](OpParams &q) {
        q.useXYZAllowance = true;
        q.xyAllowance = 0;
        q.zAllowance = 0.5;
    });
    CHECK(near(minCutZ(zal), 5.5, 0.2));
    // Bağlantı: her zaman emniyet -> geçişler emniyet yüksekliğinden; İşlem sonunda yerinde kal
    const Operation lnk = make(OpType::ZConstFinish, [](OpParams &q) {
        q.linkMethod = 2;
        q.endRetract = 1;
    });
    int atSafeB = 0, atSafeL = 0;
    for (const Move &mv : base.path.moves) atSafeB += mv.type == Move::Rapid && near(mv.p.z(), safeTop, 0.01);
    for (const Move &mv : lnk.path.moves) atSafeL += mv.type == Move::Rapid && near(mv.p.z(), safeTop, 0.01);
    CHECK(atSafeL > atSafeB);
    CHECK(lnk.path.moves.back().p.z() < safeTop - 1);
    safe(lnk, "baglanti");
    // Yaklaşma: helis ve rampa, güvenli
    const Operation hel = make(OpType::ZConstFinish, [](OpParams &q) { q.approach = 1; });
    safe(hel, "helis");
    CHECK(hel.path.moves.size() > base.path.moves.size());
    const Operation rmp = make(OpType::ParallelFinish, [](OpParams &q) {
        q.approach = 2;
        q.cutDir = 0;
    });
    safe(rmp, "rampa");
    // Köşe yumuşatma, son paso, temizleme pasosu, bölgesel, ara kaba, düz alan
    safe(make(OpType::ZConstFinish, [](OpParams &q) { q.smoothCorners = true; }), "yumusatma");
    const Operation fs = make(OpType::ZConstFinish, [](OpParams &q) { q.finalStepPct = 20; });
    CHECK(feedLen(fs) > feedLen(base) * 1.3);
    safe(fs, "son paso");
    const Operation cu = make(OpType::ZConstFinish, [](OpParams &q) { q.cleanupPass = true; });
    CHECK(feedLen(cu) > feedLen(base) * 1.5);
    safe(make(OpType::ZConstFinish, [](OpParams &q) { q.regional = true; }), "bolgesel");
    const Operation ir = make(OpType::ZConstFinish, [](OpParams &q) {
        q.interRough = true;
        q.slopeMode = 0;
    });
    const Operation irBase = make(OpType::ZConstFinish, [](OpParams &q) { q.slopeMode = 0; });
    CHECK(feedLen(ir) > feedLen(irBase));
    safe(ir, "ara kaba");
    // Ön pasolar: önceki pay 1 mm, paso 0,3 -> 4 kat
    const Operation mp = make(OpType::ZConstFinish, [](OpParams &q) {
        q.refAllowance = 1.0;
        q.stepDown = 0.3;
    });
    CHECK(feedLen(mp) > feedLen(base) * 3.5);
    // Artık bölge: büyük takımın (D16) bıraktığı yerler -> daha kısa yol
    const Operation restBase = make(OpType::ZConstFinish, [](OpParams &q) {
        q.toolNumber = 5;
        q.slopeMode = 0;
    });
    const Operation rest = make(OpType::ZConstFinish, [](OpParams &q) {
        q.toolNumber = 5;
        q.stockType = 1;
        q.refToolNumber = 3;
        q.refAllowance = 0.3;
        q.slopeMode = 0;
    });
    CHECK(feedLen(rest) > 1 && feedLen(rest) < feedLen(restBase) * 0.9);
    // Eğim süzmesi (motoru eğimi bilmeyen strateji): sabit aralıklı + yalnız yatık
    const Operation sc = make(OpType::Scallop, [](OpParams &) {});
    const Operation scf = make(OpType::Scallop, [](OpParams &q) { q.slopeMode = 1; });
    CHECK(feedLen(scf) < feedLen(sc));
    // Başlangıç noktası
    const Operation st = make(OpType::ZConstFinish, [](OpParams &q) {
        q.autoStart = false;
        q.startX = 3;
        q.startY = 4;
    });
    CHECK(near(st.path.moves.front().p.x(), 3) && near(st.path.moves.front().p.y(), 4));
    // Model tipi çizgi: kapalı çizim işleme sınırı
    {
        Drawing2D dr;
        Polyline2D sq;
        sq.closed = true;
        sq.pts = {{30, 30}, {60, 30}, {60, 90}, {30, 90}};
        dr.items.push_back(sq);
        MachiningContext c2 = ctx;
        c2.drawing = &dr;
        Operation o;
        o.type = OpType::ParallelFinish;
        o.p = defaultParams(o.type, c2);
        o.p.toolNumber = 3;
        o.p.resolution = 0.5;
        o.p.modelType = 1;
        o.p.geometry = {0};
        CHECK(computeOperation(o, c2));
        bool in = true;
        for (const Move &mv : o.path.moves)
            if (mv.type == Move::Feed && mv.p.z() < ctx.stock.max.z() - 0.5) in = in && mv.p.x() > 29.9 && mv.p.x() < 60.1 && mv.p.y() > 29.9 && mv.p.y() < 90.1;
        CHECK(in);
    }

    // ---- 2D ----
    Drawing2D dr;
    Polyline2D a, b;
    a.closed = b.closed = true;
    a.pts = {{0, 0}, {40, 0}, {40, 30}, {0, 30}};
    b.pts = {{60, 0}, {100, 0}, {100, 30}, {60, 30}};
    dr.items = {a, b};
    Bounds model;
    model.expand({-10, -10, 0});
    model.expand({110, 40, 20});
    const MachiningContext c2 = makeCtx(nullptr, &dr, &lib, model, 0);
    auto make2 = [&](OpType t, const std::function<void(OpParams &)> &f) {
        Operation o;
        o.type = t;
        o.name = "op2";
        o.p = defaultParams(t, c2);
        o.p.toolNumber = 2;
        o.p.geometry = {0, 1};
        f(o.p);
        CHECK(computeOperation(o, c2));
        return o;
    };
    // Cep: bölgesel -> ilk cep tabanına inmeden ikinci cebe geçilmez
    auto firstBottomBeforeOther = [](const Operation &o) {
        bool bottomA = false;
        for (const Move &mv : o.path.moves) {
            if (mv.type == Move::Rapid) continue;
            if (mv.p.x() < 50 && near(mv.p.z(), 15)) bottomA = true;
            if (mv.p.x() > 50 && mv.p.z() < 19.9) return bottomA;
        }
        return bottomA;
    };
    CHECK(!firstBottomBeforeOther(make2(OpType::Pocket2D, [](OpParams &) {})));
    CHECK(firstBottomBeforeOther(make2(OpType::Pocket2D, [](OpParams &q) { q.regional = true; })));
    // Cep: helis girişi cep içinde, dik dalış uyarısı
    const Operation ph = make2(OpType::Pocket2D, [](OpParams &q) { q.approach = 1; });
    bool inPocket = true;
    for (const Move &mv : ph.path.moves)
        if (mv.type != Move::Rapid && mv.p.z() < 20) inPocket = inPocket && ((mv.p.x() > 4.99 && mv.p.x() < 35.01) || (mv.p.x() > 64.99 && mv.p.x() < 95.01));
    CHECK(inPocket);
    CHECK(ph.path.moves.size() != make2(OpType::Pocket2D, [](OpParams &) {}).path.moves.size());
    const Operation pd = make2(OpType::Pocket2D, [](OpParams &q) {
        q.approach = 3;
        q.centerCutting = false;
    });
    CHECK(pd.warnings.join(" ").contains("dik dalış"));
    // Kontur: eşit dağıtma kapalı -> 18, 16, 15; son paso -> önce 1 mm dışarıda
    const Operation ce = make2(OpType::Contour2D, [](OpParams &q) {
        q.evenSteps = false;
        q.stepDown = 2;
        q.topZ = 20;
        q.bottomZ = 15;
        q.finalStepPct = 10;
    });
    bool z18 = false, z16 = false, semi = false;
    for (const Move &mv : ce.path.moves) {
        if (mv.type == Move::Rapid) continue;
        z18 = z18 || near(mv.p.z(), 18);
        z16 = z16 || near(mv.p.z(), 16);
        semi = semi || near(mv.p.x(), -6, 0.02);
    }
    CHECK(z18 && z16 && semi);
    // Alın frezeleme tek yönlü: kesme satırları hep +X
    const Operation fc = make2(OpType::Facing, [](OpParams &q) {
        q.cutDir = 0;
        q.topZ = 21;
        q.bottomZ = 20;
    });
    bool allPlus = true;
    for (size_t k = 1; k < fc.path.moves.size(); ++k) {
        const Move &mv = fc.path.moves[k];
        if (mv.type == Move::Feed && std::abs(mv.p.z() - 20) < 1e-3 && std::abs(mv.p.y() - fc.path.moves[k - 1].p.y()) < 1e-4)
            allPlus = allPlus && mv.p.x() >= fc.path.moves[k - 1].p.x() - 1e-4;
    }
    CHECK(allPlus);
    // Delik: yerinde kal -> G99; açıklama ve sonraki işlemde önce Z yükselişi G-kodda
    Drawing2D dh;
    for (double x : {10.0, 80.0, 40.0}) {
        Polyline2D h;
        h.isCircle = h.closed = true;
        h.center = {x, 15};
        h.diameter = 8.5;
        appendArc(h.pts, h.center, 4.25, 0, 6.283185307, true, 0.05);
        dh.items.push_back(h);
    }
    const MachiningContext c3 = makeCtx(nullptr, &dh, &lib, model, 0);
    Operation dr1;
    dr1.type = OpType::Drilling;
    dr1.name = "delik";
    dr1.p = defaultParams(OpType::Drilling, c3);
    dr1.p.toolNumber = 6;
    dr1.p.geometry = {0, 1, 2};
    dr1.p.endRetract = 1;
    dr1.p.order = 1;
    dr1.p.comment = QStringLiteral("Kalıp pimi delikleri");
    CHECK(computeOperation(dr1, c3));
    CHECK(dr1.path.cycles.size() == 1 && near(dr1.path.cycles[0].holes[1].x(), 80));  // sıralı: çizim sırası
    Operation dr2 = dr1;
    dr2.p.order = 0;
    CHECK(computeOperation(dr2, c3));
    CHECK(near(dr2.path.cycles[0].holes[1].x(), 40));  // en yakın
    Operation ct = make2(OpType::Contour2D, [](OpParams &q) { q.endRetract = 1; });
    ct.p.toolNumber = 2;
    PostOptions po;
    Stock sto;
    sto.offsetTop = 1;
    po.workOrigin = sto.originPoint(model);
    const QString g = postMitsubishiM80({&ct, &dr1}, lib, po);
    CHECK(g.contains("G99 G83"));
    CHECK(g.contains("(KALIP PIMI DELIKLERI)"));
    Operation ct2 = make2(OpType::Contour2D, [](OpParams &q) { q.endRetract = 1; });
    const QString g2 = postMitsubishiM80({&ct, &ct2}, lib, po);
    if (qEnvironmentVariableIsSet("FURCAM_DUMP2")) std::printf("%s", qPrintable(g2));
    const int second = g2.indexOf("(OP2", g2.indexOf("(OP2") + 1);
    CHECK(second > 0 && g2.indexOf("G0 Z", second) > 0 && g2.indexOf("G0 Z", second) < g2.indexOf("G0 X", second));
}

// Fotoğraftan kabartma: gri ton -> yükseklik, kapalı model, V uç CL profili ve gravür yolu
static void testPhotoRelief() {
    // Soldan sağa siyahtan beyaza geçen resim
    QImage img(200, 100, QImage::Format_RGB32);
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 200; ++x) {
            const int g = x * 255 / 199;
            img.setPixel(x, y, qRgb(g, g, g));
        }
    ReliefParams rp;
    rp.widthMm = 100;
    rp.heightMm = 50;
    rp.depthMm = 3;
    rp.baseMm = 2;
    rp.smoothMm = 0;
    rp.resolution = 0.5;
    QString err;
    const Mesh m = makeReliefMesh(img, rp, &err);
    CHECK(!m.empty());
    const Bounds b = m.bounds();
    CHECK(near(b.min.x(), 0) && near(b.max.x(), 100) && near(b.min.y(), 0) && near(b.max.y(), 50));
    CHECK(near(b.max.z(), 0, 0.05) && near(b.min.z(), -5));
    // Kapalı model: tüm normaller dışa bakıyorsa işaretli hacim pozitif ve kutu hacmine yakın
    double vol = 0;
    for (const Triangle &t : m.triangles) vol += QVector3D::dotProduct(t.v[0], QVector3D::crossProduct(t.v[1], t.v[2])) / 6.0;
    // Doğrusal rampa: ortalama derinlik 1.5 -> hacim = 100*50*(5-1.5)
    CHECK(near(vol, 100.0 * 50.0 * 3.5, 100.0 * 50.0 * 0.1));
    const HeightMap hm = HeightMap::fromMesh(m, 0.5, 0, b.min.z());
    CHECK(near(hm.sample(1, 25), -3, 0.15));   // koyu: derin
    CHECK(near(hm.sample(99, 25), 0, 0.15));   // açık: yüksek
    CHECK(near(hm.sample(50, 25), -1.5, 0.15));
    rp.invert = true;
    const HeightMap hi = HeightMap::fromMesh(makeReliefMesh(img, rp), 0.5, 0, -10);
    CHECK(near(hi.sample(1, 25), 0, 0.15) && near(hi.sample(99, 25), -3, 0.15));
    rp.invert = false;
    // Çerçeve: model yalnız iç alanı kapsar (çerçeve kütük payı olarak kalır)
    rp.frameMm = 5;
    const Mesh fm = makeReliefMesh(img, rp);
    CHECK(near(fm.bounds().min.x(), 5) && near(fm.bounds().max.x(), 95) && near(fm.bounds().min.y(), 5) && near(fm.bounds().max.y(), 45));
    const HeightMap hf = HeightMap::fromMesh(fm, 0.5, 0, -10);
    CHECK(near(hf.sample(5.5, 25), -3, 0.2) && near(hf.sample(94.5, 25), 0, 0.2));
    rp.frameMm = 0;
    // Hücre sınırı: dev boyutta çözünürlük büyütülür
    ReliefParams big = rp;
    big.widthMm = big.heightMm = 2000;
    big.resolution = 0.05;
    int nx = 0, ny = 0;
    CHECK(reliefGridSize(big, nx, ny) > 0.05 && static_cast<long long>(nx) * ny <= 700000);

    // V uç profili: 60° gravür, uç çapı 0.2. Merkezden 1 mm uzaktaki tek yüksek nokta takımı (1-0.1)*cot30 kaldırır
    ToolLibrary lib = ToolLibrary::defaults();
    const Tool *v = lib.find(17);
    CHECK(v && v->type == ToolType::Engraver);
    HeightMap pk;
    pk.res = 0.1;
    pk.nx = pk.ny = 81;
    pk.x0 = pk.y0 = -4;
    pk.floorZ = -10;
    pk.z.assign(81 * 81, -10.0f);
    pk.at(50, 40) = 0;  // x = 1, y = 0
    CHECK(near(clAtPoint(pk, *v, 0, 0, 0), -0.9 * std::sqrt(3.0), 1e-3));
    const HeightMap pkc = computeClMap(pk, *v, 0);
    CHECK(near(pkc.at(40, 40), -0.9 * std::sqrt(3.0), 1e-3));

    // Gravür yolu: V uç kabartma yüzeyini izler; koyu tarafta ~3 mm derin, açık tarafta yüzeyde
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, b, 0);
    Operation op;
    op.type = OpType::ParallelFinish;
    op.p = defaultParams(op.type, ctx);
    op.p.toolNumber = 17;
    op.p.allowance = 0;
    op.p.stepOverPct = 1.0 / 6.0 * 100.0;  // 1 mm çizgi aralığı
    op.p.resolution = 0.25;
    CHECK(computeOperation(op, ctx));
    double zmin = 1e9, zLeft = 1e9, zRight = -1e9;
    for (const Move &mv : op.path.moves) {
        if (mv.type == Move::Rapid) continue;
        zmin = std::min<double>(zmin, mv.p.z());
        if (mv.p.x() < 2 && mv.p.y() > 10 && mv.p.y() < 40) zLeft = std::min<double>(zLeft, mv.p.z());
        if (mv.p.x() > 98 && mv.p.y() > 10 && mv.p.y() < 40) zRight = std::max<double>(zRight, mv.p.z());
    }
    CHECK(zmin > -3.1);
    CHECK(near(zLeft, -3, 0.2));
    CHECK(zRight > -0.2);

    // Videodaki foto gravür: en az derinlik + çerçeve; resim alanı sınır (Model tipi Çizgi) olunca takım çerçeveye değmez
    ReliefParams g = rp;
    g.frameMm = 4;
    g.minDepthMm = 0.1;
    g.depthMm = 1.2;
    const Mesh gm = makeReliefMesh(img, g);
    const HeightMap gh = HeightMap::fromMesh(gm, 0.5, 0, -10);
    CHECK(near(gh.sample(95, 25), -0.1, 0.06));                          // en açık ton: en az derinlik
    CHECK(near(gh.sample(5, 25), -1.2, 0.1));                            // en koyu ton
    MachiningContext gctx = makeCtx(&gm, nullptr, &lib, gm.bounds(), 4);
    Operation gop;
    gop.type = OpType::ParallelFinish;
    gop.p = defaultParams(gop.type, gctx);
    gop.p.toolNumber = 17;
    gop.p.allowance = 0;
    gop.p.stepOverPct = 1.0 / 6.0 * 100.0;
    gop.p.resolution = 0.25;
    gop.p.linkMethod = 1;     // satırlar arasında emniyet mesafesine kalk (videodaki gibi ayrı oluklar)
    gop.p.shortLinkDist = 0;
    CHECK(computeOperation(gop, gctx));
    bool inside = true, allCut = true;
    int rows = 0;
    for (size_t k = 1; k < gop.path.moves.size(); ++k) {
        const Move &mv = gop.path.moves[k];
        if (mv.type != Move::Feed) continue;
        if (mv.p.x() < 3.99 || mv.p.x() > 96.01 || mv.p.y() < 3.99 || mv.p.y() > 46.01) inside = false;  // çerçeve içinde
        if (mv.p.z() > -0.09 && mv.p.z() < 0.5) allCut = false;  // yüzeye sürtünme yok: kesme en az derinlikte, geçişler havada
        if (gop.path.moves[k - 1].type == Move::Plunge) ++rows;
    }
    CHECK(inside);
    CHECK(allCut);
    CHECK(rows >= 42);  // 1 mm aralıkla 42 mm yükseklikte 43 çizgi, her biri ayrı oluk
}

// Yüzey temizleme (EdgeCAM penceresi): her ayar yola / G-koda yansır
static void testFacingEc() {
    ToolLibrary lib = ToolLibrary::defaults();
    Drawing2D dr;
    Polyline2D a, b;
    a.closed = b.closed = true;
    a.pts = {{0, 0}, {40, 0}, {40, 30}, {0, 30}};
    b.pts = {{60, 0}, {100, 0}, {100, 30}, {60, 30}};
    dr.items = {a, b};
    Bounds model;
    model.expand({0, 0, 0});
    model.expand({100, 60, 20});
    const MachiningContext c = makeCtx(nullptr, &dr, &lib, model, 0);
    const double D = lib.find(2)->diameter;
    auto mk = [&](const std::function<void(OpParams &)> &f) {
        Operation o;
        o.type = OpType::Facing;
        o.name = "yuzey";
        o.p = defaultParams(OpType::Facing, c);
        o.p.toolNumber = 2;
        o.p.topZ = 21;
        o.p.bottomZ = 20;
        f(o.p);
        CHECK(computeOperation(o, c));
        return o;
    };
    auto cutMoves = [](const Operation &o, double z) {
        std::vector<const Move *> v;
        for (const Move &m : o.path.moves)
            if (m.type == Move::Feed && std::abs(m.p.z() - z) < 1e-3 && std::abs(m.feedPct - 100) < 1e-3) v.push_back(&m);
        return v;
    };
    // Varsayılan: paralel, aynı yönlü, sol -> +X; tek paso (paso miktarı boş)
    const Operation base = mk([](OpParams &) {});
    double zMin = 1e9;
    for (const Move &m : base.path.moves) zMin = std::min<double>(zMin, m.p.z());
    CHECK(near(zMin, 20));
    // Açı 90: kesmeler Y boyunca
    const Operation a90 = mk([](OpParams &q) { q.angleDeg = 90; });
    bool alongY = true;
    for (size_t k = 1; k < a90.path.moves.size(); ++k) {
        const Move &m = a90.path.moves[k], &pm = a90.path.moves[k - 1];
        if (m.type == Move::Feed && near(m.p.z(), 20) && near(pm.p.z(), 20) && std::abs(m.feedPct - 100) < 1e-3)
            alongY = alongY && std::abs(m.p.x() - pm.p.x()) < 1e-3;
    }
    CHECK(alongY);
    // Dışarıdan içeriye: kapalı halkalar, ilk halka ham parça kenarını taşar
    const Operation sp = mk([](OpParams &q) { q.faceStrategy = 0; });
    double maxX = -1e9;
    for (const Move &m : sp.path.moves)
        if (m.type == Move::Feed && near(m.p.z(), 20)) maxX = std::max<double>(maxX, m.p.x());
    CHECK(maxX > c.stock.max.x());
    CHECK(sp.path.moves.size() != base.path.moves.size());
    // Paso miktarı: 3 seviye
    const Operation lv = mk([](OpParams &q) {
        q.topZ = 23;
        q.stepDown = 1;
    });
    CHECK(!cutMoves(lv, 22).empty() && !cutMoves(lv, 21).empty() && !cutMoves(lv, 20).empty());
    // Kalkmadan kes: seviyeler arasında emniyete çıkmaz
    auto rapidsToSafe = [&](const Operation &o) {
        int n = 0;
        for (const Move &m : o.path.moves)
            if (m.type == Move::Rapid && near(m.p.z(), c.stock.max.z() + o.p.safeZ)) ++n;
        return n;
    };
    const Operation nl = mk([](OpParams &q) {
        q.topZ = 23;
        q.stepDown = 1;
        q.cutDir = 2;
        q.noLiftCut = true;
    });
    const Operation wl = mk([](OpParams &q) {
        q.topZ = 23;
        q.stepDown = 1;
        q.cutDir = 2;
    });
    CHECK(rapidsToSafe(nl) < rapidsToSafe(wl));
    // İşlem sonunda dip: son hareket kesme seviyesinde
    const Operation dip = mk([](OpParams &q) { q.endRetract = 1; });
    CHECK(dip.path.moves.back().p.z() < 20.5f);
    CHECK(base.path.moves.back().p.z() > 21.f);
    // Kütük tipi profil: yalnız seçili dikdörtgen (x 0..40) çevresi
    const Operation pr = mk([](OpParams &q) {
        q.faceStock = 0;
        q.geometry = {0};
    });
    bool inProfile = true;
    for (const Move &m : pr.path.moves)
        if (m.type != Move::Rapid && near(m.p.z(), 20)) inProfile = inProfile && m.p.x() < 40 + D / 2 + 8;
    CHECK(inProfile);
    // Profil, iki bölge, bölgesel: ilk bölgenin tüm seviyeleri ikinciden önce
    const Operation rg = mk([](OpParams &q) {
        q.faceStock = 0;
        q.geometry = {0, 1};
        q.topZ = 22;
        q.stepDown = 1;
        q.regional = true;
    });
    bool seenSecond = false, okReg = true;
    for (const Move &m : rg.path.moves) {
        if (m.type == Move::Rapid) continue;
        if (m.p.x() > 70) seenSecond = true;
        if (seenSecond && m.p.x() < 30 && near(m.p.z(), 20)) okReg = false;
    }
    CHECK(seenSecond && okReg);
    // Giriş / çıkış ilerleme yüzdesi G-koda yansır
    const Operation ld = mk([](OpParams &q) {
        q.leadType = 1;
        q.leadInAngle = 90;
        q.leadInRadius = 5;
        q.leadFeedPct = 50;
        q.feed = 1000;
    });
    bool half = false;
    for (const Move &m : ld.path.moves) half = half || near(m.feedPct, 50);
    CHECK(half);
    PostOptions po;
    const QString g = postMitsubishiM80({&ld}, lib, po);
    CHECK(g.contains("F500"));
    CHECK(g.contains("F1000"));
    // Yumuşak kısa bağlantı: zikzak dönüşü eğri (düz bağlantıdan çok nokta)
    const Operation sm = mk([](OpParams &q) {
        q.cutDir = 2;
        q.shortLink = 2;
    });
    const Operation st = mk([](OpParams &q) { q.cutDir = 2; });
    CHECK(sm.path.moves.size() > st.path.moves.size() + 10);
    // Uzun bağlantı optimize: aynı yönlü dönüşler emniyet yüksekliğine çıkmaz
    const Operation op = mk([](OpParams &q) {
        q.longLink = 0;
        q.safeZ = 20;
    });
    const Operation em = mk([](OpParams &q) { q.safeZ = 20; });
    CHECK(rapidsToSafe(op) < rapidsToSafe(em));
    // Son pasoyu düzenle: son paso ilk pasoyla aynı taşar
    const Operation ev = mk([](OpParams &q) { q.faceEvenLast = true; });
    double yMin = 1e9, yMax = -1e9;
    for (const auto *m : cutMoves(ev, 20)) yMin = std::min<double>(yMin, m->p.y()), yMax = std::max<double>(yMax, m->p.y());
    CHECK(near(yMin - c.stock.min.y(), c.stock.max.y() - yMax, 0.01));
    // Simülasyon: hızlı harekette malzemeye çarpma yok
    for (const Operation *o : {&base, &sp, &lv, &nl, &ld, &sm, &op, &rg}) {
        const SimResult r = simulate({o}, c, 1.0);
        CHECK(r.rapidCollisions == 0);
    }
}

static Mesh boxMesh(QVector3D lo, QVector3D hi) {
    Mesh m;
    const QVector3D p[8] = {{lo.x(), lo.y(), lo.z()}, {hi.x(), lo.y(), lo.z()}, {hi.x(), hi.y(), lo.z()}, {lo.x(), hi.y(), lo.z()},
                            {lo.x(), lo.y(), hi.z()}, {hi.x(), lo.y(), hi.z()}, {hi.x(), hi.y(), hi.z()}, {lo.x(), hi.y(), hi.z()}};
    const int f[6][4] = {{4, 5, 6, 7}, {3, 2, 1, 0}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}};
    for (const auto &q : f)
        for (int t = 0; t < 2; ++t) {
            Triangle tr;
            tr.v[0] = p[q[0]];
            tr.v[1] = p[q[t == 0 ? 1 : 2]];
            tr.v[2] = p[q[t == 0 ? 2 : 3]];
            m.triangles.push_back(tr);
        }
    m.recomputeNormals();
    return m;
}


// Paralel işleme (EdgeCAM penceresi): açı, talaş yüksekliği, yön, temas açısı, derinlik, yukarı / aşağı, çapraz pasolar, köşeler
static void testParallelEc() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    PostOptions po;
    int runNo = 0;
    auto make = [&](const std::function<void(OpParams &)> &f, bool simCheck = true) {
        ++runNo;
        Operation o;
        o.type = OpType::ParallelFinish;
        o.name = "paralel";
        o.p = defaultParams(OpType::ParallelFinish, ctx);
        o.p.toolNumber = 4;  // D6 küre
        o.p.stepOverPct = 20;
        o.p.stepDown = 0;
        o.p.resolution = 0.01;
        o.p.leadType = 0;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        if (!ok) for (const QString &w : o.warnings) std::fprintf(stderr, "  paralel #%d: %s\n", runNo, qPrintable(w));
        if (!simCheck) return o;
        const SimResult r = simulate({&o}, ctx, 0.5);
        if (r.maxGouge >= 0.1 || r.rapidCollisions != 0) std::fprintf(stderr, "  paralel #%d: oyma %.3f mm, G00 carpma %d\n", runNo, r.maxGouge, r.rapidCollisions);
        CHECK(r.maxGouge < 0.1);
        CHECK(r.rapidCollisions == 0);
        return o;
    };
    auto dirStats = [](const Operation &o) {  // kesim hareketlerinin baskın doğrultusu (derece) ve +X / -X sayıları
        double sx = 0, sy = 0;
        int pos = 0, neg = 0;
        for (size_t k = 1; k < o.path.moves.size(); ++k) {
            const Move &a = o.path.moves[k - 1], &b = o.path.moves[k];
            if (b.type != Move::Feed) continue;
            const double dx = b.p.x() - a.p.x(), dy = b.p.y() - a.p.y();
            sx += std::abs(dx), sy += std::abs(dy);
            if (dx > 0.5) ++pos;
            if (dx < -0.5) ++neg;
        }
        return std::make_tuple(sx, sy, pos, neg);
    };
    const Operation base = make([](OpParams &) {});
    {
        auto [sx, sy, pos, neg] = dirStats(base);
        CHECK(sx > sy * 5);  // açı 0: X yönünde
        CHECK(pos > 5 && neg > 5);  // karışık (zikzak) varsayılan
    }
    {
        auto [sx, sy, pos, neg] = dirStats(make([](OpParams &q) { q.angleDeg = 90; }));
        CHECK(sy > sx * 5);
    }
    {
        auto [sx, sy, pos, neg] = dirStats(make([](OpParams &q) { q.angleDeg = 45; }));
        CHECK(sx > sy * 0.6 && sy > sx * 0.6);
    }
    {
        auto [sx, sy, pos, neg] = dirStats(make([](OpParams &q) { q.cutDir = 0; }));
        CHECK(pos > 5 && neg == 0);
        auto [sx2, sy2, pos2, neg2] = dirStats(make([](OpParams &q) { q.cutDir = 1; }));
        CHECK(neg2 > 5 && pos2 == 0);
    }
    // Talaş yüksekliği: küçük -> sık paso (uzun yol)
    CHECK(feedLen(make([](OpParams &q) { q.scallopHeight = 0.005; })) > feedLen(base) * 1.5);
    // Frezeleme tipi sağ: ilk kesim Y'nin büyük tarafında
    {
        const Operation l = make([](OpParams &q) { q.millStart = 0; });
        const Operation r = make([](OpParams &q) { q.millStart = 1; });
        auto firstY = [](const Operation &o) {
            for (const Move &mv : o.path.moves)
                if (mv.type == Move::Feed) return double(mv.p.y());
            return 0.0;
        };
        CHECK(firstY(r) > firstY(l) + 5);
    }
    // Temas açısı: yalnız dik (>= 30°) -> düz taban yok, daha kısa
    const Operation steep = make([](OpParams &q) { q.contactMin = 30; });
    CHECK(feedLen(steep) < feedLen(base) * 0.7);
    const Operation shallow = make([](OpParams &q) { q.contactMax = 30; });
    CHECK(feedLen(shallow) < feedLen(base));
    // Düzlemsel alanlar hariç
    CHECK(feedLen(make([](OpParams &q) { q.excludeFlat = true; })) < feedLen(base) * 0.9);
    // Derinlik sınırı: kesme derinliği -> en alçak nokta sınırda
    {
        const double mid = (m.bounds().min.z() + m.bounds().max.z()) / 2;
        const Operation lim = make([mid](OpParams &q) { q.limitBottom = true; q.bottomZ = mid; });
        double zmin = 1e9;
        for (const Move &mv : lim.path.moves) if (mv.type == Move::Feed) zmin = std::min<double>(zmin, mv.p.z());
        CHECK(zmin >= mid - 0.01);
    }
    // Paso miktarı: yukarıdan inen pasolar -> daha uzun yol
    CHECK(feedLen(make([](OpParams &q) { q.stepDown = 3; })) > feedLen(base) * 1.2);
    // Yukarı / aşağı kesim: yalnız biri -> daha kısa; yalnız yukarıda hiçbir kesim alçalmaz
    {
        const Operation up = make([](OpParams &q) { q.upDown = 1; });
        int down = 0;
        for (size_t k = 1; k < up.path.moves.size(); ++k)
            if (up.path.moves[k].type == Move::Feed && up.path.moves[k].p.z() < up.path.moves[k - 1].p.z() - 0.05f &&
                std::hypot(up.path.moves[k].p.x() - up.path.moves[k - 1].p.x(), up.path.moves[k].p.y() - up.path.moves[k - 1].p.y()) > 0.01)
                ++down;
        CHECK(down < 5);
    }
    // Çapraz pasolar ekler
    CHECK(feedLen(make([](OpParams &q) { q.steepCross = true; q.steepAngle = 40; })) > feedLen(base) * 1.05);
    // Dış kenarları yoksay: daha dar alan
    CHECK(feedLen(make([](OpParams &q) { q.ignoreOuter = true; })) < feedLen(base));
    // 3D dikey ofset: pay ile farklı yol
    {
        const Operation a = make([](OpParams &q) { q.allowance = 0.5; });
        const Operation b = make([](OpParams &q) { q.allowance = 0.5; q.offset3D = true; });
        CHECK(std::abs(feedLen(a) - feedLen(b)) > 0.5);
    }
    // Köşede yavaşla: bazı hareketlerde ilerleme düşer
    {
        const Operation c = make([](OpParams &q) { q.cornerSlow = true; q.cornerAngle = 170; q.cornerFeedPct = 40; });
        int slow = 0;
        for (const Move &mv : c.path.moves) if (std::abs(mv.feedPct - 40.f) < 0.01f) ++slow;
        CHECK(slow > 0);
    }
    // Nokta dağılımı: en büyük aralık 1 mm -> daha çok nokta
    CHECK(make([](OpParams &q) { q.maxPointDist = 1; }).path.moves.size() > base.path.moves.size() * 1.3);
    // Tolerans: kaba toleransta daha az nokta
    CHECK(make([](OpParams &q) { q.resolution = 0.2; }).path.moves.size() < base.path.moves.size());
    // Uzatma
    {
        // Uzatma iç yolu değiştirmez (aynısı benzetimle denetlendi); eklenen hareketler kesin CL altına inmez.
        // Benzetim ızgarası uzayan yolla kaydığından dik duvar örneklemesi değişir, bu yüzden burada kesin denetim yapılır.
        const Operation ex = make([](OpParams &q) { q.startExt = 2; q.endExt = 2; }, false);
        CHECK(feedLen(ex) >= feedLen(base) + 10);
        const HeightMap hh = HeightMap::fromMesh(m, 0.1, 8, 0);
        std::set<std::tuple<int, int, int>> bs;
        auto key = [](const Move &mv) { return std::make_tuple(int(std::lround(mv.p.x() * 100)), int(std::lround(mv.p.y() * 100)), int(std::lround(mv.p.z() * 100))); };
        for (const Move &mv : base.path.moves) bs.insert(key(mv));
        double worst = 0;
        int added = 0;
        for (size_t k = 1; k < ex.path.moves.size(); ++k) {
            const Move &a = ex.path.moves[k - 1], &b = ex.path.moves[k];
            if (bs.count(key(a)) && bs.count(key(b))) continue;
            ++added;
            const int n = std::max(1, int((b.p - a.p).length() / 0.2f));
            for (int t = 0; t <= n; ++t) {
                const QVector3D q = a.p + (b.p - a.p) * (float(t) / n);
                worst = std::max(worst, clAtPoint(hh, lib.tools[3], 0.0, q.x(), q.y()) - q.z());
            }
        }
        CHECK(added > 20);
        CHECK(worst < 0.05);
    }
    // Çıkıntıyı kırp (model dışı)
    CHECK(feedLen(make([](OpParams &q) { q.clipOverhang = true; q.closeOpenPockets = false; })) <= feedLen(make([](OpParams &q) { q.closeOpenPockets = false; })));
    // Yaklaşma: dikey giriş
    CHECK(make([](OpParams &q) { q.leadType = 3; q.leadInRadius = q.leadOutRadius = 2; }).path.moves.size() > base.path.moves.size());
    std::printf("  paralel: %d durum, taban %.0f mm\n", runNo, feedLen(base));
}

// Gravür / yazı (EdgeCAM penceresi): stratejiler, telkafes / yansıtma, derinlik, ofsetler, çıkıntıyı kırp, yazı tipi
static void testEngraveEc() {
    Drawing2D dr;
    Polyline2D sq;  // 20x10 dikdörtgen
    sq.closed = true;
    sq.pts = {{10, 10}, {30, 10}, {30, 20}, {10, 20}};
    dr.items.push_back(sq);
    Polyline2D ln;  // açık çizgi, ham parça dışına taşar
    ln.pts = {{40, 30}, {140, 30}};
    dr.items.push_back(ln);
    Bounds model;
    model.expand({0, 0, 0});
    model.expand({100, 50, 20});
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(nullptr, &dr, &lib, model, 0);
    int runNo = 0;
    auto make = [&](OpType t, const MachiningContext &c, const std::function<void(OpParams &)> &f) {
        ++runNo;
        Operation o;
        o.type = t;
        o.name = "gravur";
        o.p = defaultParams(t, c);
        o.p.toolNumber = 2;  // D10 düz
        o.p.geometry = {0};
        o.p.modelType = 1;
        o.p.topZ = 20;
        o.p.bottomZ = 19.5;
        o.p.stepDown = 0;
        o.p.leadType = 0;
        o.p.resolution = 0.01;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, c);
        CHECK(ok);
        if (!ok) for (const QString &w : o.warnings) std::fprintf(stderr, "  gravur #%d: %s\n", runNo, qPrintable(w));
        return o;
    };
    auto E = [&](const std::function<void(OpParams &)> &f) { return make(OpType::Engrave, ctx, f); };
    auto feedPts = [](const Operation &o) {
        std::vector<QVector3D> v;
        for (const Move &m : o.path.moves)
            if (m.type == Move::Feed) v.push_back(m.p);
        return v;
    };
    // Geometriyi izle: takım merkezi dikdörtgen üzerinde, 19.5'te
    {
        const Operation g = E([](OpParams &q) { q.engraveStrategy = 2; });
        bool on = true;
        for (const QVector3D &q : feedPts(g)) {
            const bool edge = (std::abs(q.x() - 10) < 0.02 || std::abs(q.x() - 30) < 0.02 || std::abs(q.y() - 10) < 0.02 || std::abs(q.y() - 20) < 0.02);
            if (!edge || std::abs(q.z() - 19.5) > 1e-3) on = false;
        }
        CHECK(on);
    }
    // Finish: sınır konturu R + ofset içeride: x 15..25, y = 15 (10 mm genişlikte tek çizgi) -> D4 takımla deneyelim
    {
        const Operation f = E([](OpParams &q) { q.engraveStrategy = 1; q.toolNumber = 5; });  // D4 küre
        bool in = !feedPts(f).empty();
        for (const QVector3D &q : feedPts(f))
            if (q.x() < 12 - 0.02 || q.x() > 28 + 0.02 || q.y() < 12 - 0.02 || q.y() > 18 + 0.02) in = false;
        CHECK(in);
        // Zemin temizle: daha uzun yol (içi de boşaltılır); dış formu işle: sınır bir kez daha
        const Operation z = E([](OpParams &q) { q.engraveStrategy = 0; q.toolNumber = 5; q.stepOverPct = 40; });
        const Operation zo = E([](OpParams &q) { q.engraveStrategy = 0; q.toolNumber = 5; q.stepOverPct = 40; q.engraveOuter = true; });
        CHECK(feedLen(z) > feedLen(f) * 1.5);
        CHECK(feedLen(zo) > feedLen(z) + 30);
        // XY ofset: halka daha içeride
        const Operation xo = E([](OpParams &q) { q.engraveStrategy = 1; q.toolNumber = 5; q.engraveXY = 1; });
        CHECK(feedLen(xo) < feedLen(f) - 5);
    }
    // Merkez çizgisi (V uç T17 60°): derinlik genişlikle sınırlı; dikdörtgenin ortasında en derin
    {
        const Operation c = E([](OpParams &q) { q.engraveStrategy = 3; q.toolNumber = 17; q.bottomZ = 10; q.stepOverPct = 5; });
        double zmin = 1e9, zmax = -1e9;
        for (const QVector3D &q : feedPts(c)) zmin = std::min<double>(zmin, q.z()), zmax = std::max<double>(zmax, q.z());
        // yarı genişlik 5 mm, 30° yarım açı: en derin ≈ (5 - 0.2) / tan30 ≈ 8.3 mm -> z ≈ 11.7
        CHECK(zmin > 11 && zmin < 12.5);
        CHECK(zmax > 19.3);  // kenara yakın halkalar sığ
    }
    // Paso miktarı: 0.2 -> 3 seviye
    {
        const Operation p3 = E([](OpParams &q) { q.engraveStrategy = 2; q.stepDown = 0.2; });
        std::vector<double> zs;
        for (const QVector3D &q : feedPts(p3)) {
            const double z = std::round(q.z() * 1000) / 1000;
            if (std::find(zs.begin(), zs.end(), z) == zs.end()) zs.push_back(z);
        }
        CHECK(zs.size() == 3);
    }
    // Gravür derinliği 0.3: kesme derinliği yerine 19.7
    {
        const Operation gd = E([](OpParams &q) { q.engraveStrategy = 2; q.engraveDepth = 0.3; });
        bool ok = !feedPts(gd).empty();
        for (const QVector3D &q : feedPts(gd)) if (std::abs(q.z() - 19.7) > 1e-3) ok = false;
        CHECK(ok);
    }
    // Z ofset ve ofset (pay): yukarı
    {
        const Operation zo = E([](OpParams &q) { q.engraveStrategy = 2; q.zOffset = 0.1; });
        CHECK(std::abs(feedPts(zo).front().z() - 19.6) < 1e-3);
    }
    // Ters yön
    {
        const Operation a = E([](OpParams &q) { q.engraveStrategy = 2; q.geometry = {1}; });
        const Operation b = E([](OpParams &q) { q.engraveStrategy = 2; q.geometry = {1}; q.cutDir = 1; });
        auto firstLast = [](const Operation &o) {
            std::vector<double> xs;
            for (const Move &m : o.path.moves)
                if (m.type != Move::Rapid && m.p.z() < 19.6f) xs.push_back(m.p.x());
            return xs.empty() ? 0.0 : xs.back() - xs.front();
        };
        CHECK(firstLast(a) > 50 && firstLast(b) < -50);
        // Çıkıntıyı kırp (telkafes): ham parça dışı (x>100) atılır
        const Operation cl = E([](OpParams &q) { q.engraveStrategy = 2; q.geometry = {1}; q.clipOverhang = true; });
        double xmax = 0;
        for (const QVector3D &q : feedPts(cl)) xmax = std::max<double>(xmax, q.x());
        CHECK(xmax < 101);
        CHECK(feedLen(cl) < feedLen(a) - 30);
    }
    // Yansıtma: model yüzeyini izler
    {
        const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
        const Bounds b = m.bounds();
        Drawing2D d3;
        Polyline2D l3;
        l3.pts = {{b.min.x() + 5, (b.min.y() + b.max.y()) / 2}, {b.max.x() - 5, (b.min.y() + b.max.y()) / 2}};
        d3.items.push_back(l3);
        const MachiningContext c3 = makeCtx(&m, &d3, &lib, b, 0);
        const Operation pr = make(OpType::Engrave, c3, [](OpParams &q) { q.engraveStrategy = 2; q.engraveModel = 1; q.toolNumber = 17; q.topZ = 10; q.bottomZ = 9.8; q.resolution = 0.02; });
        double zmin = 1e9, zmax = -1e9;
        for (const QVector3D &q : feedPts(pr)) zmin = std::min<double>(zmin, q.z()), zmax = std::max<double>(zmax, q.z());
        CHECK(zmax - zmin > 2);
    }
    // Yazı: yazı tipi, kalın / italik yolu değiştirir (yazı tipi sistemi yoksa, örn. Windows'ta ekransız test, atlanır)
    if (QGuiApplication::instance()) {
        auto T = [&](const std::function<void(OpParams &)> &f) {
            return make(OpType::TextEngrave, ctx, [&](OpParams &q) {
                q.text = QStringLiteral("FUR");
                q.textHeight = 8;
                q.textX = 5;
                q.textY = 5;
                q.engraveStrategy = 2;
                q.toolNumber = 17;
                f(q);
            });
        };
        const Operation t0 = T([](OpParams &) {});
        const Operation tb = T([](OpParams &q) { q.textBold = true; });
        const Operation ti = T([](OpParams &q) { q.textItalic = true; });
        CHECK(!t0.path.moves.empty());
        CHECK(std::abs(feedLen(tb) - feedLen(t0)) > 0.5 || tb.path.moves.size() != t0.path.moves.size());
        double ax = 0, bx = 0;
        for (const QVector3D &q : feedPts(t0)) ax = std::max<double>(ax, q.x());
        for (const QVector3D &q : feedPts(ti)) bx = std::max<double>(bx, q.x());
        CHECK(std::abs(ax - bx) > 0.05 || feedLen(ti) != feedLen(t0));
        // Zemin temizle yazıda da çalışır (D0.4 uçlu V takım, merkez çizgisi)
        const Operation tc = T([](OpParams &q) { q.engraveStrategy = 3; q.bottomZ = 18; });
        CHECK(!tc.path.moves.empty());
    }
    std::printf("  gravur: %d durum\n", runNo);
}

// Pah (EdgeCAM penceresi): eksen uzaklığı / uç derinliği, temas noktası, pah tipi, pasolar, köşe, başlangıç / bitiş, telafi
static void testChamferEc() {
    Drawing2D dr;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {{0, 0}, {100, 0}, {100, 60}, {0, 60}};
    dr.items.push_back(sq);
    Polyline2D hole;
    hole.isCircle = true;
    hole.closed = true;
    hole.center = {50, 30};
    hole.diameter = 8.5;
    appendArc(hole.pts, hole.center, 4.25, 0, 6.283185307, true, 0.01);
    hole.pts.pop_back();
    dr.items.push_back(hole);
    Polyline2D in;  // iç kare (cep kenarı)
    in.closed = true;
    in.pts = {{10, 10}, {30, 10}, {30, 30}, {10, 30}};
    dr.items.push_back(in);
    Polyline2D open;  // açık kenar
    open.pts = {{0, -20}, {50, -20}};
    dr.items.push_back(open);
    Bounds model;
    model.expand({-10, -30, 0});
    model.expand({110, 70, 20});
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(nullptr, &dr, &lib, model, 0);
    PostOptions po;
    int runNo = 0;
    auto make = [&](const std::function<void(OpParams &)> &f) {
        ++runNo;
        Operation o;
        o.type = OpType::Chamfer2D;
        o.name = "pah";
        o.p = defaultParams(OpType::Chamfer2D, ctx);
        o.p.toolNumber = 8;  // 90°, uç çapı 1
        o.p.geometry = {0};
        o.p.modelType = 1;
        o.p.topZ = 20;
        o.p.resolution = 0.01;
        o.p.leadType = 0;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        if (!ok) for (const QString &w : o.warnings) std::fprintf(stderr, "  pah #%d: %s\n", runNo, qPrintable(w));
        return o;
    };
    auto cuts = [](const Operation &o, double z) {  // z seviyesindeki ilerleme noktaları
        std::vector<QVector3D> v;
        for (const Move &m : o.path.moves)
            if (m.type == Move::Feed && std::abs(m.p.z() - z) < 1e-3) v.push_back(m.p);
        return v;
    };
    auto rectDist = [](const QVector3D &q) {  // kareye (dışarıdan) uzaklık
        const double dx = std::max({0.0 - q.x(), 0.0, double(q.x()) - 100}), dy = std::max({0.0 - q.y(), 0.0, double(q.y()) - 60});
        return std::hypot(dx, dy);
    };
    auto allAt = [&](const Operation &o, double z, double dist) {
        const auto v = cuts(o, z);
        if (v.size() < 4) return false;
        for (const QVector3D &q : v)
            if (std::abs(rectDist(q) - dist) > 0.02) return false;
        return true;
    };
    // Uç ofseti 0.3, pah 0.5: uç 0.8 derinde, eksen kenardan 0.5 + 0.3 = 0.8
    const Operation base = make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferTipClear = 0.3; });
    CHECK(allAt(base, 19.2, 0.8));
    // Temas noktası çapı 3: uç 0.25 + 1 = 1.25 derinde, eksen 1.5 - 0.25 = 1.25
    CHECK(allAt(make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferContact = 3; }), 18.75, 1.25));
    // Pah var: çizgi pahın üst kenarı -> eksen 0.8 - 0.5 = 0.3
    CHECK(allAt(make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferTipClear = 0.3; q.chamferType = 1; }), 19.2, 0.3));
    // Z ofseti
    CHECK(allAt(make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferTipClear = 0.3; q.zOffset = 0.1; }), 19.3, 0.8));
    // Kesme pasoları 0.2: 3 seviye
    {
        const Operation st = make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferTipClear = 0.3; q.chamferStep = 0.2; });
        CHECK(!cuts(st, 19.2).empty() && !cuts(st, 19.4).empty() && !cuts(st, 19.6).empty());
    }
    // Zigzag genişliği 0.2: 4 yana paso (0.8, 1.0, 1.2, 1.3), yönler değişir
    {
        const Operation zz = make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferTipClear = 0.3; q.chamferZigzag = 0.2; });
        CHECK(feedLen(zz) > feedLen(base) * 3.5);
    }
    // İç delik: içe 0.8 -> yarıçap 3.45
    {
        const Operation h = make([](OpParams &q) { q.geometry = {1}; q.chamferWidth = 0.5; q.chamferTipClear = 0.3; });
        bool ok = true;
        for (const QVector3D &q : cuts(h, 19.2))
            if (std::abs(std::hypot(q.x() - 50, q.y() - 30) - 3.45) > 0.02) ok = false;
        CHECK(ok && cuts(h, 19.2).size() > 10);
    }
    // Köşe stratejisi keskin: (-0.8,-0.8) köşesi var; yuvarlakta yok
    auto hasCorner = [&](const Operation &o) {
        for (const QVector3D &q : cuts(o, 19.2))
            if (std::abs(q.x() + 0.8) < 0.01 && std::abs(q.y() + 0.8) < 0.01) return true;
        return false;
    };
    CHECK(!hasCorner(base));
    CHECK(hasCorner(make([](OpParams &q) { q.chamferWidth = 0.5; q.chamferTipClear = 0.3; q.cornerStrategy = 1; })));
    // Minimum yarıçap: iç karenin köşeleri yuvarlanır (iç kare içe 0.8 -> köşe (10.8,10.8))
    auto innerCorner = [&](const Operation &o) {
        for (const QVector3D &q : cuts(o, 19.2))
            if (std::abs(q.x() - 10.8) < 0.01 && std::abs(q.y() - 10.8) < 0.01) return true;
        return false;
    };
    CHECK(innerCorner(make([](OpParams &q) { q.geometry = {2}; })));
    CHECK(!innerCorner(make([](OpParams &q) { q.geometry = {2}; q.minRadius = 3; })));
    // İşleme yönü: ters yönlü -> dönüş yönü değişir
    auto signedArea = [&](const Operation &o) {
        const auto v = cuts(o, 19.2);
        double a = 0;
        for (size_t k = 0; k + 1 < v.size(); ++k) a += v[k].x() * v[k + 1].y() - v[k + 1].x() * v[k].y();
        return a;
    };
    CHECK(signedArea(base) * signedArea(make([](OpParams &q) { q.cutDir = 1; })) < 0);
    CHECK(signedArea(make([](OpParams &q) { q.closedDir = 2; })) > 0);  // saat yönü tersi
    CHECK(signedArea(make([](OpParams &q) { q.closedDir = 1; })) < 0);
    // Başlangıç: +X en uç -> ilk kesim noktası x ≈ 100.8
    {
        const Operation mm = make([](OpParams &q) { q.startMode = 1; q.minMaxAxis = 0; });
        const auto v = cuts(mm, 19.2);
        CHECK(!v.empty() && v.front().x() > 100.5);
    }
    // XY yaklaşma: ilk kesim noktası yandan 5 mm dışarıda
    {
        const Operation xa = make([](OpParams &q) { q.xyApproach = 5; });
        bool side = false;
        for (const Move &m : xa.path.moves)
            if (m.type != Move::Rapid && std::abs(m.p.z() - 19.2) < 1e-3 && rectDist(m.p) > 4.9) side = true;
        CHECK(side);
    }
    // Taşma
    CHECK(feedLen(make([](OpParams &q) { q.overlap = 10; })) > feedLen(base) + 9);
    // Fikstür: kenarın bir kısmı fikstür altında -> daha kısa
    {
        const Operation fx = make([](OpParams &q) {
            q.fixtureCheck = true;
            q.fixtures = {OpParams::Fixture{40, -10, 60, 10, 25}};
        });
        CHECK(feedLen(fx) < feedLen(base) - 15);
        double top = 0;
        for (const Move &m : fx.path.moves) top = std::max<double>(top, m.p.z());
        CHECK(top >= 26);
    }
    // Çarpma kontrol boşluğu: iki kenar arası bağlantı daha yüksek
    {
        const Operation g0 = make([](OpParams &q) { q.geometry = {0, 1}; q.longLink = 0; });
        const Operation g5 = make([](OpParams &q) { q.geometry = {0, 1}; q.longLink = 0; q.collisionGap = 5; });
        auto maxLink = [](const Operation &o) {
            double z = 0;
            for (size_t k = 1; k + 1 < o.path.moves.size(); ++k) z = std::max<double>(z, o.path.moves[k].p.z());
            return z;
        };
        CHECK(maxLink(g5) > maxLink(g0) + 2);
    }
    // Açık kenar: takım sola (y = -20 + 0.8) kayar
    {
        const Operation op = make([](OpParams &q) { q.geometry = {3}; });
        const auto v = cuts(op, 19.2);
        bool ok = !v.empty();
        for (const QVector3D &q : v)
            if (std::abs(q.y() - (-19.2)) > 0.02) ok = false;
        CHECK(ok);
    }
    // İşlem sonunda
    CHECK(near(make([](OpParams &q) { q.endRetract = 1; }).path.moves.back().p.z(), 19.2));
    {
        const Operation r = make([](OpParams &q) { q.endRetract = 2; q.approachDist = 3; });
        CHECK(near(r.path.moves.back().p.z(), 23) && r.path.moves.back().type == Move::Feed);
    }
    // Telafi ve kayıt
    {
        const Operation c = make([](OpParams &q) { q.radiusComp = 1; q.compRegister = 58; });
        const QString nc = postMitsubishiM80({&c}, lib, po);
        CHECK(nc.contains("G41 D58"));
    }
    // NC çıktı tipi: çizgi yay -> deliğin çevresi G2/G3
    {
        const Operation a0 = make([](OpParams &q) { q.geometry = {1}; q.ncOutput = 1; });
        const Operation a2 = make([](OpParams &q) { q.geometry = {1}; q.ncOutput = 2; });
        const QString n0 = postMitsubishiM80({&a0}, lib, po), n2 = postMitsubishiM80({&a2}, lib, po);
        CHECK(!n0.contains("G03") && !n0.contains("G02") && (n2.contains("G03") || n2.contains("G02") || n2.contains("G2") || n2.contains("G3")));
    }
    std::printf("  pah: taban %zu hareket, %.0f mm\n", base.path.moves.size(), feedLen(base));
}

// Kanal işleme (EdgeCAM penceresi): 2D / 3D, yön, derinlik pasoları, son paso, rampa, uzatma, işlem sonu, bağlantılar
static void testSlotEc() {
    Drawing2D dr;
    Polyline2D ln;  // açık çizgi
    ln.closed = false;
    ln.pts = {{10, 10}, {60, 10}, {60, 40}};
    dr.items.push_back(ln);
    Polyline2D sq;  // kapalı çizgi
    sq.closed = true;
    sq.pts = {{75, 10}, {95, 10}, {95, 30}, {75, 30}};
    dr.items.push_back(sq);
    Bounds model;
    model.expand({0, 0, 0});
    model.expand({100, 50, 20});
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(nullptr, &dr, &lib, model, 0);
    PostOptions po;
    int runNo = 0;
    auto make = [&](const std::function<void(OpParams &)> &f) {
        ++runNo;
        Operation o;
        o.type = OpType::Slot;
        o.name = "kanal";
        o.p = defaultParams(OpType::Slot, ctx);
        o.p.toolNumber = 2;
        o.p.geometry = {0};
        o.p.topZ = 20;
        o.p.bottomZ = 17;
        o.p.stepDown = 1;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        if (!ok) for (const QString &w : o.warnings) std::fprintf(stderr, "  kanal #%d: %s\n", runNo, qPrintable(w));
        return o;
    };
    auto cutZs = [](const Operation &o) {
        std::vector<double> zs;
        for (size_t k = 1; k < o.path.moves.size(); ++k) {
            const Move &a = o.path.moves[k - 1], &b = o.path.moves[k];
            if (b.type == Move::Feed && std::abs(a.p.z() - b.p.z()) < 1e-4 && (a.p - b.p).length() > 1.0f) {
                const double z = std::round(b.p.z() * 1000) / 1000;
                if (std::find(zs.begin(), zs.end(), z) == zs.end()) zs.push_back(z);
            }
        }
        std::sort(zs.begin(), zs.end());
        return zs;
    };
    auto minZ = [](const Operation &o) {
        double z = 1e9;
        for (const Move &m : o.path.moves) z = std::min<double>(z, m.p.z());
        return z;
    };
    auto onLine = [](const Operation &o) {  // kesim hareketleri çizgi üzerinde (takım merkezi)
        for (const Move &m : o.path.moves) {
            if (m.type == Move::Rapid || m.p.z() > 19.99f) continue;
            const bool a = std::abs(m.p.y() - 10) < 0.02 && m.p.x() > 9.98 && m.p.x() < 60.02;
            const bool b = std::abs(m.p.x() - 60) < 0.02 && m.p.y() > 9.98 && m.p.y() < 40.02;
            if (!a && !b) return false;
        }
        return true;
    };
    const Operation base = make([](OpParams &) {});
    CHECK(onLine(base));
    CHECK(cutZs(base).size() == 3);  // 19, 18, 17
    CHECK(near(minZ(base), 17));
    // Paso yok: tek seviye
    CHECK(cutZs(make([](OpParams &q) { q.stepDown = 0; })).size() == 1);
    // Son paso 0.2: 17.2'ye kadar pasolar, sonra 17
    const Operation fin = make([](OpParams &q) { q.slotFinal = 0.2; });
    const auto fz = cutZs(fin);
    CHECK(fz.size() == 4 && near(fz[0], 17) && near(fz[1], 17.2));
    // Tek yön: her seviye aynı noktadan başlar (çizgi başına dönüş); zigzag: dönüş yok -> daha kısa toplam yol
    const Operation zig = make([](OpParams &q) { q.slotDir = 1; });
    CHECK(onLine(zig));
    auto totalLen = [](const Operation &o) {
        double L = 0;
        for (size_t k = 1; k < o.path.moves.size(); ++k) L += (o.path.moves[k].p - o.path.moves[k - 1].p).length();
        return L;
    };
    CHECK(totalLen(zig) < totalLen(base) - 30);
    // Ters yön: ilk kesim (60,40)'tan başlar
    const Operation rev = make([](OpParams &q) { q.slotDir = 2; });
    {
        QVector3D first;
        for (const Move &m : rev.path.moves)
            if (m.type != Move::Rapid && m.p.z() < 19.5f) { first = m.p; break; }
        CHECK(std::abs(first.x() - 60) < 0.05 && std::abs(first.y() - 40) < 0.05);
    }
    // Rampa: dik dalış yok, eğimli inişler var
    const Operation ramp = make([](OpParams &q) { q.slotRamp = true; q.rampAngle = 5; });
    {
        int sloped = 0, vertical = 0;
        double deepest = 1e9;  // malzemeye dik dalış: o ana kadar kesilen en derin seviyenin altına dik iniş
        for (size_t k = 1; k < ramp.path.moves.size(); ++k) {
            const Move &a = ramp.path.moves[k - 1], &b = ramp.path.moves[k];
            if (b.type != Move::Rapid && b.p.z() < a.p.z() - 1e-4 && b.p.z() <= 19.99f) {
                const double xy = std::hypot(b.p.x() - a.p.x(), b.p.y() - a.p.y());
                if (xy < 1e-3 && b.p.z() < deepest - 1e-3) ++vertical;
                else if (xy >= 1e-3) ++sloped;
            }
            if (b.type != Move::Rapid) deepest = std::min<double>(deepest, b.p.z());
        }
        CHECK(sloped > 0);
        CHECK(vertical == 0);
    }
    // İlerleme hızıyla yaklaş: iniş F değişir
    const QString ncPl = postMitsubishiM80({&base}, lib, po);
    const Operation fa = make([](OpParams &q) { q.slotFeedApproach = true; });
    const QString ncFa = postMitsubishiM80({&fa}, lib, po);
    CHECK(ncPl != ncFa);
    // Başlangıç / bitiş uzatması: yol çizginin ötesine (x<10 ve y>40)
    const Operation ext = make([](OpParams &q) { q.startExt = 3; q.endExt = 4; });
    {
        bool before = false, after = false;
        for (const Move &m : ext.path.moves) {
            if (m.type == Move::Rapid) continue;
            if (m.p.x() < 7.5f && std::abs(m.p.y() - 10) < 0.02) before = true;
            if (m.p.y() > 43.5f && std::abs(m.p.x() - 60) < 0.02) after = true;
        }
        CHECK(before && after);
    }
    // Kapalı çizgi + taşma: başlangıç noktası üst üste kesilir
    const Operation clo = make([](OpParams &q) { q.geometry = {1}; q.stepDown = 0; });
    const Operation ovl = make([](OpParams &q) { q.geometry = {1}; q.stepDown = 0; q.overlap = 5; });
    CHECK(feedLen(ovl) > feedLen(clo) + 4.5);
    // İki çizgi, en kısa / seçim sırası
    const Operation two = make([](OpParams &q) { q.geometry = {1, 0}; q.order = 1; });
    const Operation twoS = make([](OpParams &q) { q.geometry = {1, 0}; q.order = 0; });
    CHECK(two.path.moves.size() > 10 && twoS.path.moves.size() > 10);
    // İşlem sonunda: dip / geri çekil / emniyet
    const Operation endDip = make([](OpParams &q) { q.endRetract = 1; });
    const Operation endRet = make([](OpParams &q) { q.endRetract = 2; q.slotRetract = 2.5; });
    const Operation endSafe = make([](OpParams &q) { q.endRetract = 0; });
    CHECK(near(endDip.path.moves.back().p.z(), 17));
    CHECK(near(endRet.path.moves.back().p.z(), 19.5));
    CHECK(endRet.path.moves.back().type == Move::Feed);
    CHECK(endSafe.path.moves.back().p.z() > 21);
    // Tolerans: kaba toleransta çember daha az noktayla
    {
        Drawing2D d2;
        Polyline2D c;
        c.closed = true;
        appendArc(c.pts, {50, 25}, 15, 0, 6.283185307, true, 0.001);
        c.pts.pop_back();
        d2.items.push_back(c);
        const MachiningContext c2 = makeCtx(nullptr, &d2, &lib, model, 0);
        auto run = [&](double tol) {
            Operation o;
            o.type = OpType::Slot;
            o.p = defaultParams(OpType::Slot, c2);
            o.p.toolNumber = 2;
            o.p.geometry = {0};
            o.p.topZ = 20;
            o.p.bottomZ = 19;
            o.p.stepDown = 0;
            o.p.resolution = tol;
            o.p.ecLinks = true;
            CHECK(computeOperation(o, c2));
            return o.path.moves.size();
        };
        CHECK(run(0.2) < run(0.001));
    }
    // 3D: model yüzeyini izler (yüzeyden 1 mm derinde); model yoksa uyarı
    {
        const Operation no3d = [&] {
            Operation o;
            o.type = OpType::Slot;
            o.p = defaultParams(OpType::Slot, ctx);
            o.p.toolNumber = 2;
            o.p.geometry = {0};
            o.p.slot3D = true;
            o.p.ecLinks = true;
            computeOperation(o, ctx);
            return o;
        }();
        CHECK(no3d.path.moves.empty());
        const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
        const Bounds b = m.bounds();
        Drawing2D d3;
        Polyline2D l3;
        l3.pts = {{b.min.x() + 5, (b.min.y() + b.max.y()) / 2}, {b.max.x() - 5, (b.min.y() + b.max.y()) / 2}};
        d3.items.push_back(l3);
        const MachiningContext c3 = makeCtx(&m, &d3, &lib, b, 0);
        Operation o;
        o.type = OpType::Slot;
        o.p = defaultParams(OpType::Slot, c3);
        o.p.toolNumber = 3;
        o.p.geometry = {0};
        o.p.slot3D = true;
        o.p.topZ = 10;
        o.p.bottomZ = 9;
        o.p.stepDown = 0;
        o.p.resolution = 0.1;
        o.p.ecLinks = true;
        CHECK(computeOperation(o, c3));
        double zmin = 1e9, zmax = -1e9;
        for (const Move &mv : o.path.moves)
            if (mv.type == Move::Feed) zmin = std::min<double>(zmin, mv.p.z()), zmax = std::max<double>(zmax, mv.p.z());
        CHECK(zmax - zmin > 2);  // yüzeyi izler (düz değil)
        // Çarpma kontrolü iptal: farklı yol
        Operation o2 = o;
        o2.p.noCollision = true;
        o2.path = Toolpath{};
        CHECK(computeOperation(o2, c3));
        CHECK(o2.path.moves.size() != o.path.moves.size() || totalLen(o2) != totalLen(o));
    }
    // Yaklaşma: dikey giriş ekler
    const Operation lead = make([](OpParams &q) { q.leadType = 3; q.leadInRadius = q.leadOutRadius = 3; q.leadInAngle = q.leadOutAngle = 90; });
    CHECK(lead.path.moves.size() > base.path.moves.size());
    // Bağlantılar: emniyet mesafesi uzun bağlantı daha yüksek
    const Operation lsafe = make([](OpParams &q) { q.geometry = {0, 1}; q.longLink = 1; });
    const Operation lopt = make([](OpParams &q) { q.geometry = {0, 1}; q.longLink = 0; });
    CHECK(totalLen(lsafe) >= totalLen(lopt));
    std::printf("  kanal: taban %zu hareket, zigzag %.0f / tek yön %.0f mm\n", base.path.moves.size(), totalLen(zig), totalLen(base));
}

// Taban finish penceresi (EdgeCAM): stratejiler, son paso, duvar ofseti, ara pasolar, açılı kesim, uzatma, bağlantılar; hepsi güvenli
static void testFloorEc() {
    const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    PostOptions po;
    Operation rough;
    rough.type = OpType::ZLevelRough;
    rough.name = "kaba";
    rough.p = defaultParams(OpType::ZLevelRough, ctx);
    rough.p.toolNumber = 2;
    rough.p.stepDown = 3;
    rough.p.resolution = 0.5;
    CHECK(computeOperation(rough, ctx));
    int runNo = 0;
    auto make = [&](const std::function<void(OpParams &)> &f) {
        ++runNo;
        Operation o;
        o.type = OpType::FloorFinish;
        o.name = "taban";
        o.p = defaultParams(OpType::FloorFinish, ctx);
        o.p.toolNumber = 2;
        o.p.resolution = 0.5;
        o.p.stepOverPct = 50;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        if (!ok) for (const QString &w : o.warnings) std::fprintf(stderr, "  taban-ec #%d: %s\n", runNo, qPrintable(w));
        const SimResult r = simulate({&rough, &o}, ctx, 0.5);
        if (r.maxGouge >= 0.1 || r.rapidCollisions != 0) std::fprintf(stderr, "  taban-ec #%d: oyma %.3f mm, G00 carpma %d\n", runNo, r.maxGouge, r.rapidCollisions);
        CHECK(r.maxGouge < 0.1);
        CHECK(r.rapidCollisions == 0);
        return o;
    };
    auto flatZs = [](const Operation &o) {
        std::vector<double> zs;
        for (size_t k = 1; k < o.path.moves.size(); ++k) {
            const Move &a = o.path.moves[k - 1], &b = o.path.moves[k];
            if (b.type == Move::Feed && std::abs(a.p.z() - b.p.z()) < 1e-4 && (a.p - b.p).length() > 0.05f) {
                const double z = std::round(b.p.z() * 1000) / 1000;
                if (std::find(zs.begin(), zs.end(), z) == zs.end()) zs.push_back(z);
            }
        }
        std::sort(zs.begin(), zs.end());
        return zs;
    };
    const Operation forma = make([](OpParams &q) { q.floorStrategy = 0; });
    const Operation par = make([](OpParams &q) { q.floorStrategy = 1; q.angleDeg = 30; });
    const Operation wall = make([](OpParams &q) { q.floorStrategy = 2; });
    CHECK(feedLen(wall) < feedLen(forma) * 0.7);
    CHECK(feedLen(par) > feedLen(wall));
    // Son paso yok: duvar dibi halkası tek kez
    const Operation noFinal = make([](OpParams &q) { q.floorFinalPass = false; });
    CHECK(feedLen(noFinal) < feedLen(forma));
    // Duvar ofseti: takım duvardan uzak (kısa yol)
    const Operation wo = make([](OpParams &q) { q.floorStrategy = 2; q.wallOffset = 1; });
    CHECK(feedLen(wo) < feedLen(wall));
    // Ara taban finish: 3 paso -> 3 kat seviye
    const Operation ip = make([](OpParams &q) { q.floorStrategy = 2; q.floorPasses = 3; q.floorPassStep = 0.3; });
    CHECK(flatZs(ip).size() >= flatZs(wall).size() * 2);
    // Minimum genişlik: çok büyük -> hiçbir taban yok
    {
        Operation o;
        o.type = OpType::FloorFinish;
        o.p = defaultParams(OpType::FloorFinish, ctx);
        o.p.toolNumber = 2;
        o.p.resolution = 0.5;
        o.p.ecLinks = true;
        o.p.floorMinWidth = 5000;
        CHECK(!computeOperation(o, ctx));
    }
    // Açılı kesim, uzatma / taşma, yuvarlamayı önle, karışık yön, ters yön, açık cepler
    make([](OpParams &q) { q.angledCut = true; q.angledDeg = 5; });
    const Operation ov = make([](OpParams &q) { q.floorStrategy = 2; q.overlap = 3; q.startExt = 1; q.endExt = 1; });
    CHECK(feedLen(ov) > feedLen(wall));
    make([](OpParams &q) { q.floorNoRound = true; q.cutDir = 2; });
    make([](OpParams &q) { q.cutDir = 1; q.floorStrategy = 1; });
    make([](OpParams &q) { q.closeOpenPockets = false; });
    make([](OpParams &q) { q.floorIslands = false; });
    // Giriş / çıkış ve bağlantılar
    for (int t = 0; t <= 4; ++t) make([t](OpParams &q) { q.leadType = t; q.leadApply = 1; q.leadInRadius = 2; q.leadInAngle = 90; });
    make([](OpParams &q) { q.longLink = 0; q.shortLink = 2; q.shortLinkDist = 15; });
    const Operation er = make([](OpParams &q) { q.endRetract = 1; });
    CHECK(er.path.moves.back().p.z() < ctx.stock.max.z());
    // NC çıktı tipi: çizgi yay -> G2/G3, spline -> sıkı toleransla yay
    Operation arcs = forma;
    arcs.p.ncOutput = 2;
    CHECK(postMitsubishiM80({&arcs}, lib, po).contains("G3") || postMitsubishiM80({&arcs}, lib, po).contains("G2"));
    arcs.p.ncOutput = 3;
    CHECK(postMitsubishiM80({&arcs}, lib, po).contains("G3") || postMitsubishiM80({&arcs}, lib, po).contains("G2"));
}

// Delik penceresi (EdgeCAM): strateji çevrimleri, kılavuz, sıralama, R referansı, derinlik, altprogram, çevrimsiz, filtre, helisel, derin delik
static void testDrillEc() {
    Drawing2D dr;
    auto circle = [&](double x, double y, double d) {
        Polyline2D c;
        c.isCircle = true;
        c.closed = true;
        c.center = {x, y};
        c.diameter = d;
        appendArc(c.pts, c.center, d / 2, 0, 6.283185307, true, 0.01);
        c.pts.pop_back();
        dr.items.push_back(c);
    };
    const std::vector<QPointF> grid = {{10, 10}, {30, 10}, {50, 10}, {10, 30}, {30, 30}, {50, 30}};
    for (const QPointF &q : grid) circle(q.x(), q.y(), 8.5);  // 0..5
    circle(80, 20, 20);                                          // 6: helisel
    {
        Polyline2D arc;  // 7: tamamlanmamış yay (Ø8.5, 180°)
        appendArc(arc.pts, QPointF(80, 50), 4.25, 0, 3.14159265, true, 0.01);
        dr.items.push_back(arc);
    }
    Bounds model;
    model.expand({0, 0, 0});
    model.expand({100, 60, 20});
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(nullptr, &dr, &lib, model, 0);
    PostOptions po;
    auto make = [&](int toolNo, std::vector<int> geo, const std::function<void(OpParams &)> &f) {
        Operation o;
        o.type = OpType::Drilling;
        o.name = "delik";
        o.p = defaultParams(OpType::Drilling, ctx);
        o.p.toolNumber = toolNo;
        o.p.geometry = std::move(geo);
        o.p.modelType = 1;
        o.p.zFromFeatures = false;
        o.p.topZ = 20;
        o.p.bottomZ = 5;
        o.p.peck = 0;
        o.p.holeStrategy = 0;
        o.p.holeOrder = 0;
        f(o.p);
        CHECK(computeOperation(o, ctx));
        return o;
    };
    const std::vector<int> six = {0, 1, 2, 3, 4, 5};
    auto post = [&](const Operation &o) { return postMitsubishiM80({&o}, lib, po); };
    // Strateji -> çevrim
    CHECK(post(make(6, six, [](OpParams &) {})).contains(" G81 "));
    CHECK(post(make(6, six, [](OpParams &q) { q.dwell = 0.5; })).contains(" G82 "));
    CHECK(post(make(6, six, [](OpParams &q) { q.peck = 2; })).contains(" G73 "));
    CHECK(post(make(6, six, [](OpParams &q) { q.holeStrategy = 1; q.peck = 2; })).contains(" G83 "));
    CHECK(post(make(6, six, [](OpParams &q) { q.holeStrategy = 2; })).contains(" G85 "));
    CHECK(post(make(6, six, [](OpParams &q) { q.holeStrategy = 2; q.dwell = 1; })).contains(" G89 "));
    CHECK(post(make(6, six, [](OpParams &q) { q.holeStrategy = 3; })).contains(" G86 "));
    // Kılavuz: G84 / G74, rijit ,R1, ilerleme yüzdesi
    {
        const Operation t = make(7, six, [](OpParams &q) { q.tapRigid = 1; q.rpm = 400; });
        const QString g = post(t);
        CHECK(g.contains(" G84 ") && g.contains(",R1") && g.contains(QRegularExpression("G84 .* F1\\.5 ,R1")));
        const QString gl = post(make(7, six, [](OpParams &q) { q.tapLeft = true; q.tapRigid = 0; q.tapFeedPct = 95; q.rpm = 400; }));
        CHECK(gl.contains(" G74 ") && !gl.contains(",R1") && gl.contains("F1.425"));
        const QString gp = post(make(7, six, [](OpParams &q) { q.tapPeck = 4.5; q.tapRigid = 1; q.rpm = 400; }));
        CHECK(gp.contains(QRegularExpression("G84 X10\\. .* Q4\\.5 F1\\.5 ,R1")) && trial::used(trial::Program::Mill, gp).contains(QStringLiteral("kilavuz-gaga")));
        CHECK(!trial::used(trial::Program::Mill, g).contains(QStringLiteral("kilavuz-gaga")));
        // Çevrimin F'si sonraki işleme kalmaz, okuyucu süreyi devir x adımla hesaplar
        const nc::Program np = nc::read(g, nc::Dialect::Mill);
        CHECK(np.count(nc::Issue::Error) == 0);
        const Operation d0 = make(6, six, [](OpParams &) {});
        CHECK(d0.path.cycles.size() >= 1);
        const nc::Program bad = nc::read(QString(g).replace(" F1.5 ", " F600 "), nc::Dialect::Mill);
        CHECK(bad.count(nc::Issue::Warning) > np.count(nc::Issue::Warning));
    }
    // Sıralama
    auto order = [](const Operation &o) {
        std::vector<QPointF> v;
        for (const auto &c : o.path.cycles) v.insert(v.end(), c.holes.begin(), c.holes.end());
        return v;
    };
    {
        const auto n0 = order(make(6, six, [](OpParams &q) { q.holeOrder = 0; }));
        CHECK(n0.size() == 6 && near(n0[0].x(), 10) && near(n0[1].x(), 30) && near(n0[3].y(), 30));
        const auto rv = order(make(6, six, [](OpParams &q) { q.holeOrder = 7; }));
        CHECK(near(rv[0].x(), 50) && near(rv[0].y(), 30));
        const auto xz = order(make(6, {5, 0, 4, 1, 3, 2}, [](OpParams &q) { q.holeOrder = 3; }));
        CHECK(near(xz[0].x(), 10) && near(xz[2].x(), 50) && near(xz[3].x(), 50) && near(xz[3].y(), 30) && near(xz[5].x(), 10));
        const auto xt = order(make(6, {5, 0, 4, 1, 3, 2}, [](OpParams &q) { q.holeOrder = 4; }));
        CHECK(near(xt[3].x(), 10) && near(xt[3].y(), 30));
        const auto tr = order(make(6, six, [](OpParams &q) { q.holeOrder = 4; q.holeStartPos = 3; }));
        CHECK(near(tr[0].x(), 50) && near(tr[0].y(), 30) && near(tr[1].x(), 30));
        const auto yz = order(make(6, six, [](OpParams &q) { q.holeOrder = 5; }));
        CHECK(near(yz[0].x(), 10) && near(yz[1].x(), 10) && near(yz[1].y(), 30) && near(yz[2].x(), 30) && near(yz[2].y(), 30));
        const QString bs = post(make(6, six, [](OpParams &q) { q.holeOrder = 1; }));
        CHECK(bs.indexOf("G0 X", bs.indexOf("G80")) > 0);
    }
    // Mevcut düzlem G99, R referansı
    CHECK(post(make(6, six, [](OpParams &q) { q.useCurrentPlane = true; })).contains("G99 G81"));
    {
        const Operation r0 = make(6, six, [](OpParams &q) { q.rRef = 0; q.approachDist = 1; });
        const Operation r2 = make(6, six, [](OpParams &q) { q.rRef = 2; q.approachDist = 1; });
        CHECK(near(r0.path.cycles[0].rPlane, 1) && near(r2.path.cycles[0].rPlane, 2));
    }
    // Derinlik: diş boyu, tam çap (uç boyu), şapka (pah takımı)
    {
        const double tip = 4.25 / std::tan(59.0 * 3.14159265358979 / 180.0);
        CHECK(near(make(6, six, [](OpParams &q) { q.depthMode = 2; q.threadLen = 8; }).path.cycles[0].depthZ, 12));
        CHECK(near(make(6, six, [](OpParams &q) { q.depthType = 1; }).path.cycles[0].depthZ, 5 - tip, 0.01));
        CHECK(near(make(8, six, [](OpParams &q) { q.depthMode = 1; q.csDia = 6; }).path.cycles[0].depthZ, 20 - 3, 0.01));
    }
    // Altprogram: konumlar M98 H, M30'dan sonra M99
    {
        const QString g = post(make(6, six, [](OpParams &q) { q.holeSub = true; }));
        CHECK(g.contains("M98 H95"));
        CHECK(g.indexOf("DELIK KONUMLARI") > g.indexOf("M30") && g.contains("M99"));
    }
    // Çevrimsiz: G8x yok, her delikte G1 iniş
    {
        const Operation nc = make(6, six, [](OpParams &q) { q.noCycle = true; q.dwell = 0.5; });
        CHECK(nc.path.cycles.empty());
        const QString g = post(nc);
        CHECK(!g.contains(" G81 ") && g.count("G80") == 1 && g.contains("G4 P500"));  // G80 yalnız başlık satırında
        int downs = 0;
        for (const Move &m : nc.path.moves) downs += m.type != Move::Rapid && near(m.p.z(), 5);
        CHECK(downs == 6);
    }
    // Gagalama güvenlik mesafesi + azalma: açık gagalar, gagalar kısalır
    {
        const Operation pk = make(6, {0}, [](OpParams &q) { q.holeStrategy = 1; q.peck = 4; q.peckReduce = 1; q.peckClear = 0.5; });
        CHECK(pk.path.cycles.empty());
        std::vector<double> bottoms;
        double lastZ = 1e9;
        for (const Move &m : pk.path.moves)
            if (m.type == Move::Feed) lastZ = m.p.z();
            else if (lastZ < 1e8) bottoms.push_back(lastZ), lastZ = 1e9;
        CHECK(bottoms.size() >= 4);
        if (bottoms.size() >= 3) CHECK(near(20 - bottoms[0], 4, 0.01) && near(bottoms[0] - bottoms[1], 3, 0.01) && near(bottoms[1] - bottoms[2], 2, 0.01));
    }
    // Filtre
    {
        const Operation fmax = make(6, {0, 6}, [](OpParams &q) { q.filterMaxDia = 10; });
        CHECK(order(fmax).size() == 1);
        CHECK(order(make(6, {0, 6}, [](OpParams &q) { q.filterToolDia = true; })).size() == 1);
        CHECK(order(make(6, {0, 7}, [](OpParams &q) { q.filterArcs = true; })).size() == 2);
        const auto a = order(make(6, {7}, [](OpParams &q) { q.filterArcs = true; }));
        CHECK(a.size() == 1 && near(a[0].x(), 80, 0.05) && near(a[0].y(), 50, 0.05));
    }
    // Helisel: D10 ile Ø20 delik, yarıçap 5 (XY ofset 0.2 -> 4.8), dipte tam tur, pah, taban
    {
        const Operation hx = make(2, {6}, [](OpParams &q) {
            q.holeStrategy = 4;
            q.helixXYOffset = 0.2;
            q.helixPitch = 1;
        });
        CHECK(hx.path.cycles.empty());
        double rmax = 0, zmin = 1e9;
        int turnsAtBottom = 0;
        for (const Move &m : hx.path.moves) {
            if (m.type == Move::Rapid) continue;
            rmax = std::max(rmax, std::hypot(m.p.x() - 80.0, m.p.y() - 20.0));
            zmin = std::min<double>(zmin, m.p.z());
            turnsAtBottom += near(m.p.z(), 5) ? 1 : 0;
        }
        CHECK(near(rmax, 4.8, 0.01));
        CHECK(near(zmin, 5));
        CHECK(turnsAtBottom > 20);
        CHECK(post(hx).contains("G3") || post(hx).contains("G2"));
        const Operation ch = make(2, {6}, [](OpParams &q) {
            q.holeStrategy = 4;
            q.helixChamferDia = 24;
            q.helixChamferAngle = 90;
        });
        double rch = 0;
        for (const Move &m : ch.path.moves)
            if (m.type != Move::Rapid) rch = std::max(rch, std::hypot(m.p.x() - 80.0, m.p.y() - 20.0));
        CHECK(near(rch, 12 - 5, 0.05));
        const Operation fl = make(2, {6}, [](OpParams &q) { q.holeStrategy = 4; q.helixFloor = true; });
        bool center = false;
        for (const Move &m : fl.path.moves) center |= m.type != Move::Rapid && near(m.p.z(), 5) && std::hypot(m.p.x() - 80.0, m.p.y() - 20.0) < 1.5;
        CHECK(center);
        const Operation hc = make(2, {6}, [](OpParams &q) { q.holeStrategy = 4; q.radiusComp = 1; });
        CHECK(post(hc).contains("G41 D2"));
    }
    // Derin delik: yaklaşma iş mili durur, içten soğutma, ayrı ilerleme / devir
    {
        Operation gd = make(6, {0}, [](OpParams &q) {
            q.holeStrategy = 5;
            q.rpm = 3000;
            q.feed = 200;
            q.gunAppDir = 0;
            q.gunAppFeed = 400;
            q.gunFirstDepth = 3;
            q.gunFirstRpm = 1000;
            q.gunFirstFeed = 100;
            q.gunFirstInCool = true;
            q.gunRetDir = 2;
            q.gunRetRpm = 500;
            q.gunRetFeed = 800;
        });
        CHECK(gd.path.cycles.empty());
        const QString g = post(gd);
        const int m5 = g.indexOf("\nM5\n"), s1000 = g.indexOf("S1000 M3"), s3000 = g.indexOf("S3000 M3", s1000), s500 = g.indexOf("S500 M4");
        CHECK(m5 > 0 && s1000 > m5 && s3000 > s1000 && s500 > s3000);
        CHECK(g.contains("M88") && g.contains("M89"));
        CHECK(g.contains("F400") && g.contains("F100") && g.contains("F800"));
    }
}

// Z Seviye İşleme (EdgeCAM penceresi): yeni ayarların takım yoluna / G-koda etkisi, hepsi güvenli
static void testZLevelEc() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    Drawing2D dr;
    {
        Polyline2D sq;  // kontrol yüzeyi: model ortasında kare
        sq.closed = true;
        sq.pts = {{40, 50}, {60, 50}, {60, 70}, {40, 70}};
        dr.items.push_back(sq);
    }
    const MachiningContext ctx = makeCtx(&m, &dr, &lib, m.bounds(), 0);
    PostOptions po;
    Operation rough;
    rough.type = OpType::ZLevelRough;
    rough.name = "kaba";
    rough.p = defaultParams(OpType::ZLevelRough, ctx);
    rough.p.toolNumber = 1;
    rough.p.stepDown = 2;
    rough.p.resolution = 0.5;
    CHECK(computeOperation(rough, ctx));
    int runNo = 0;
    auto make = [&](const std::function<void(OpParams &)> &f) {
        ++runNo;
        Operation o;
        o.type = OpType::ZConstFinish;
        o.name = "zsev";
        o.p = defaultParams(OpType::ZConstFinish, ctx);
        o.p.toolNumber = 3;
        o.p.resolution = 0.25;
        o.p.zStep = 1.0;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        CHECK(o.path.moves.size() > 10);
        const SimResult r = simulate({&rough, &o}, ctx, 0.5);
        if (r.maxGouge >= 0.1 || r.rapidCollisions != 0) std::fprintf(stderr, "  zsev-ec #%d: oyma %.3f mm, G00 carpma %d\n", runNo, r.maxGouge, r.rapidCollisions);
        CHECK(r.maxGouge < 0.1);
        CHECK(r.rapidCollisions == 0);
        return o;
    };
    auto rapids = [](const Operation &o) {
        int n = 0;
        for (const Move &mv : o.path.moves) n += mv.type == Move::Rapid;
        return n;
    };
    auto flatZs = [](const Operation &o) {
        std::vector<double> zs;
        for (size_t k = 1; k < o.path.moves.size(); ++k) {
            const Move &a = o.path.moves[k - 1], &b = o.path.moves[k];
            if (b.type == Move::Feed && std::abs(a.p.z() - b.p.z()) < 1e-4 && (a.p - b.p).length() > 0.05f) {
                const double z = std::round(b.p.z() * 1000) / 1000;
                if (zs.empty() || zs.back() != z) zs.push_back(z);
            }
        }
        return zs;
    };
    const Operation base = make([](OpParams &) {});
    // Helisel: seviyeler arası kalkış azalır
    const Operation hel = make([](OpParams &q) { q.helical = true; });
    CHECK(rapids(hel) < rapids(base));
    // Alttan üste: ilk seviye son seviyeden aşağıda
    const Operation bu = make([](OpParams &q) { q.bottomUp = true; });
    const auto zb = flatZs(base), zu = flatZs(bu);
    CHECK(zb.size() > 2 && zu.size() > 2);
    if (zb.size() > 2 && zu.size() > 2) {
        CHECK(zb.front() > zb.back());
        CHECK(zu.front() < zu.back());
    }
    // Çoklu paso: 3 paso -> yol ~3 kat
    const Operation mp = make([](OpParams &q) {
        q.multiPassCount = 3;
        q.multiPassStep = 0.3;
    });
    CHECK(feedLen(mp) > feedLen(base) * 2.2);
    // Sığ alanlar: atla -> daha kısa; paralel -> atladan uzun
    const Operation shSkip = make([](OpParams &q) { q.shallowMode = 1; q.shallowAngle = 30; });
    const Operation shPar = make([](OpParams &q) { q.shallowMode = 2; q.shallowAngle = 30; q.shallowStepPct = 20; });
    CHECK(feedLen(shSkip) < feedLen(base));
    CHECK(feedLen(shPar) > feedLen(shSkip));
    // Talaş yüksekliği: sığ yerlere ara seviye
    const Operation sc = make([](OpParams &q) { q.scallopHeight = 0.02; });
    CHECK(flatZs(sc).size() > flatZs(base).size());
    // Geri çekilme: rapidden önce düşey yukarı G01
    const Operation rt = make([](OpParams &q) { q.retractDist = 2; });
    bool upFeed = false;
    for (size_t k = 1; k < rt.path.moves.size(); ++k) {
        const Move &a = rt.path.moves[k - 1], &b = rt.path.moves[k];
        upFeed |= b.type == Move::Feed && b.p.z() > a.p.z() + 1.9f && std::abs(a.p.x() - b.p.x()) < 1e-4f && std::abs(a.p.y() - b.p.y()) < 1e-4f;
    }
    CHECK(upFeed);
    // Kontrol yüzeyi: karenin içine (takım yarıçapı + boşluk küçültülmüş) kesim girmez
    const Operation cg = make([](OpParams &q) {
        q.checkGeom = {0};
        q.checkClear = 0.5;
    });
    int inside = 0, insideBase = 0;
    for (const Move &mv : cg.path.moves) inside += mv.type != Move::Rapid && mv.p.x() > 41 && mv.p.x() < 59 && mv.p.y() > 51 && mv.p.y() < 69;
    for (const Move &mv : base.path.moves) insideBase += mv.type != Move::Rapid && mv.p.x() > 41 && mv.p.x() < 59 && mv.p.y() > 51 && mv.p.y() < 69;
    CHECK(insideBase > 0);
    CHECK(inside == 0);
    // Köşede yavaşla: hareket başına ilerleme yüzdesi < 100 olan hareketler
    {
        // Kaburgalı cep: iç köşelerde (kaburga - duvar) ilerleme düşer
        const Mesh bx = makeTestPart(TestPart::DeepRibs, 1.0);
        const MachiningContext bctx = makeCtx(&bx, nullptr, &lib, bx.bounds(), 0);
        Operation cs;
        cs.type = OpType::ZConstFinish;
        cs.p = defaultParams(OpType::ZConstFinish, bctx);
        cs.p.toolNumber = 2;
        cs.p.resolution = 0.5;
        cs.p.zStep = 10;
        cs.p.ecLinks = true;
        cs.p.cornerSlow = true;
        cs.p.cornerAngle = 100;
        cs.p.cornerFeedPct = 50;
        cs.p.cornerDist = 2;
        CHECK(computeOperation(cs, bctx));
        int slow = 0, all = 0;
        for (const Move &mv : cs.path.moves) {
            all += mv.type == Move::Feed;
            slow += mv.type == Move::Feed && std::abs(mv.feedPct - 50.f) < 1e-3f;
        }
        CHECK(slow > 0 && slow < all);
    }
    // Uzatma / taşma: kapalı konturlarda yol uzar
    const Operation ov = make([](OpParams &q) { q.overlap = 3; q.endExt = 1; q.startExt = 1; });
    CHECK(feedLen(ov) > feedLen(base));
    // Yön, başlangıç ayarları, giriş noktası, çıkış noktası, sürekli temas, prizmatik, boş sil, 3D eğri, açılı kesim: güvenli
    make([](OpParams &q) { q.closedDir = 1; });
    make([](OpParams &q) { q.closedDir = 2; q.startMode = 1; q.minMaxAxis = 3; });
    make([](OpParams &q) { q.startMode = 2; q.longEdgePos = 0; q.edgeRatio = 0.3; });
    make([](OpParams &q) { q.startMode = 3; });
    const Operation en = make([](OpParams &q) {
        q.entryMode = 1;
        q.entryX = 10;
        q.entryY = 10;
        q.autoStart = false;
        q.startX = 10;
        q.startY = 10;
        q.startMode = 4;
        q.exitMode = 1;
        q.exitX = 90;
        q.exitY = 90;
    });
    CHECK(near(en.path.moves.front().p.x(), 10) && near(en.path.moves.front().p.y(), 10));
    make([](OpParams &q) { q.contactMode = true; q.contactAngle = 40; });
    make([](OpParams &q) { q.prismatic = true; q.deleteEmpty = true; q.curveTol = 0.01; });
    make([](OpParams &q) { q.angledOpen = true; q.angledOpenDeg = 10; q.cutDir = 2; });
    make([](OpParams &q) { q.offset3D = true; q.allowance = 0.2; });
    make([](OpParams &q) { q.offsetToSolid = false; q.allowance = 0.2; });
    // Yaklaşma tipleri ve bağlantılar
    for (int t = 0; t <= 4; ++t)
        make([t](OpParams &q) {
            q.leadType = t;
            q.leadApply = 1;
            q.leadInAngle = 90;
            q.leadInRadius = 2;
            q.leadInLength = 1;
        });
    make([](OpParams &q) { q.longLink = 0; q.shortLink = 1; q.shortLinkDist = 20; });
    make([](OpParams &q) { q.longLink = 0; q.shortLink = 2; q.shortLinkDist = 20; q.passApproach = 0.5; });
    const Operation er = make([](OpParams &q) { q.endRetract = 2; q.approachDist = 3; });
    CHECK(near(er.path.moves.back().p.z(), ctx.stock.max.z() + 3, 0.01));
    // Altprogram: seviyeler
    const Operation sp = make([](OpParams &q) { q.useSubprogram = true; });
    CHECK(sp.path.levelStarts.size() >= 3);
    // Post: radyus telafisi G41 / G40, yay ilerlemesi ayarı
    Operation comp = base;
    comp.p.radiusComp = 1;
    const QString g1 = postMitsubishiM80({&comp}, lib, po);
    CHECK(g1.contains("G41 D3"));
    CHECK(g1.contains("G40"));
    CHECK(g1.lastIndexOf("G40") > g1.indexOf("G41 D3"));
    comp.p.radiusComp = 2;
    CHECK(postMitsubishiM80({&comp}, lib, po).contains("G42 D3"));
    Operation af = base;
    af.p.ncOutput = 2;
    const QString gNo = postMitsubishiM80({&af}, lib, po);
    af.p.arcFeedAdjust = true;
    const QString gAdj = postMitsubishiM80({&af}, lib, po);
    auto fset = [](const QString &g) {
        QSet<QString> fs;
        static const QRegularExpression re(QStringLiteral("F(\\d+)"));
        auto it = re.globalMatch(g);
        while (it.hasNext()) fs.insert(it.next().captured(1));
        return fs.size();
    };
    CHECK(fset(gAdj) > fset(gNo));
    // Fikstür kontrolü: kutudan uzak dur
    const Operation fx = make([&](OpParams &q) {
        q.fixtureCheck = true;
        q.fixtures = {{-30, 20, 5, 40, ctx.stock.max.z() + 5}};
        q.fixtureClear = 2;
    });
    double dmin = 1e9;
    for (const Move &mv : fx.path.moves) {
        const double dx = std::max({-30.0 - mv.p.x(), 0.0, mv.p.x() - 5.0}), dy = std::max({20.0 - mv.p.y(), 0.0, mv.p.y() - 40.0});
        if (mv.p.z() < ctx.stock.max.z() + 5) dmin = std::min(dmin, std::hypot(dx, dy));
    }
    if (dmin < 6.2) std::fprintf(stderr, "  fikstur dmin %.3f\n", dmin);
    CHECK(dmin >= 6.2);  // takım yarıçapı (D10 küre: 5) + pay 2, hücre payı
}

static void testRoughEc() {
    ToolLibrary lib = ToolLibrary::defaults();
    PostOptions po;
    int runNo = 0;
    auto run = [&](const Mesh &mesh, double off, OpType type, const std::function<void(OpParams &)> &f, bool sim = true) {
        ++runNo;
        const MachiningContext ctx = makeCtx(&mesh, nullptr, &lib, mesh.bounds(), off);
        Operation op;
        op.type = type;
        op.name = "kaba";
        op.p = defaultParams(type, ctx);
        op.p.toolNumber = 2;  // D10 düz
        op.p.resolution = 0.5;
        op.p.stepDown = 5;
        f(op.p);
        const bool ok = computeOperation(op, ctx);
        CHECK(ok);
        if (ok && sim) {
            const SimResult s = simulate({&op}, ctx, 0.5);
            CHECK(s.gougeCells == 0);
            CHECK(s.rapidCollisions == 0);
            if (s.gougeCells || s.rapidCollisions) std::fprintf(stderr, "  kaba-ec #%d oyma=%d G00=%d\n", runNo, s.gougeCells, s.rapidCollisions);
        }
        return op;
    };
    auto rapidsAbove = [](const Operation &o, double z) {
        int n = 0;
        for (const Move &m : o.path.moves) n += (m.type == Move::Rapid && m.p.z() > z) ? 1 : 0;
        return n;
    };
    auto cutZs = [](const Operation &o) {
        std::vector<double> zs;
        for (const Move &m : o.path.moves)
            if (m.type == Move::Feed) {
                const double z = std::round(m.p.z() * 1000) / 1000;
                if (std::find(zs.begin(), zs.end(), z) == zs.end()) zs.push_back(z);
            }
        return zs;
    };
    const Mesh box = boxMesh({0, 0, 0}, {100, 60, 20});
    const double stockTop = 21;
    // Altprogram: aynı tekrar eden seviyeler M98 H ile çağrılır, gövde program sonunda
    const Operation sub = run(box, 10, OpType::ZLevelRough, [](OpParams &q) {
        q.roughStrategy = 0;
        q.evenSteps = true;
        q.useSubprogram = true;
    });
    CHECK(sub.path.levelStarts.size() >= 3);
    const QString gs = postMitsubishiM80({&sub}, lib, po);
    CHECK(gs.count("M98 H") >= 2);
    CHECK(gs.contains("M99"));
    CHECK(gs.indexOf("M99") > gs.indexOf("M30"));
    CHECK(gs.contains("G91"));
    // İşlem sonunda güvenlik mesafesi: son nokta ham parça üstü + güvenlik mesafesi
    const Operation er = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.endRetract = 2; q.approachDist = 3; });
    CHECK(near(er.path.moves.back().p.z(), stockTop + 3, 0.01));
    // Bağlantı: her zaman kalk (emniyet) > otomatik; dipte kal en az kalkış
    const Operation lAlways = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.linkMethod = 2; q.roughStrategy = 1; });
    const Operation lAuto = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.linkMethod = 0; q.roughStrategy = 1; });
    const Operation lStay = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.linkMethod = 3; q.roughStrategy = 1; });
    const Operation lTip0 = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.linkMethod = 0; q.linkTip = 0; q.roughStrategy = 1; });
    CHECK(rapidsAbove(lAlways, stockTop + 5) > rapidsAbove(lAuto, stockTop + 5));
    CHECK(rapidsAbove(lTip0, stockTop + 5) > rapidsAbove(lAuto, stockTop + 5));
    CHECK(lStay.path.rapidLength() <= lAuto.path.rapidLength() + 1e-6);
    // Fikstür: fikstür kutusunun (pay + yarıçap) üstünde ancak fikstür üstünden geçilir
    const Operation fx = run(box, 10, OpType::ZLevelRough, [](OpParams &q) {
        q.fixtureCheck = true;
        q.fixtures.push_back({-9, 10, -3, 50, 30});
        q.fixtureClear = 1;
    }, false);
    bool fixOk = true;
    for (const Move &m : fx.path.moves) {
        const double fdx = std::max({-9.0 - m.p.x(), 0.0, m.p.x() + 3.0}), fdy = std::max({10.0 - m.p.y(), 0.0, m.p.y() - 50.0});
        if (std::hypot(fdx, fdy) < 6 - 0.6 && m.p.z() < 31 - 1e-3) {
            if (fixOk) std::fprintf(stderr, "  fikstur ihlali t%d %.3f %.3f %.3f\n", int(m.type), m.p.x(), m.p.y(), m.p.z());
            fixOk = false;
        }
    }
    CHECK(fixOk);
    CHECK(postMitsubishiM80({&fx}, lib, po).contains("FIKSTUR KONTROLU"));
    // Kısmi işleme: yalnız X <= 30
    const Operation pt = run(box, 10, OpType::ZLevelRough, [](OpParams &q) {
        q.partial = true;
        q.partX0 = -50;
        q.partX1 = 30;
        q.partY0 = -50;
        q.partY1 = 200;
    });
    bool inPart = true;
    for (const Move &m : pt.path.moves)
        if (m.type == Move::Feed && m.p.z() < stockTop && m.p.x() > 30.6) inPart = false;
    CHECK(inPart);
    // Terskesim: kutuda yok
    const Operation uc = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.findUndercut = true; }, false);
    CHECK(postMitsubishiM80({&uc}, lib, po).contains("TERSKESIM YOK"));
    // Pasoya yaklaşma: hızlı iniş malzemenin daha yukarısında durur
    auto minRapidZ = [](const Operation &o) {
        double z = 1e9;
        for (size_t k = 1; k < o.path.moves.size(); ++k)
            if (o.path.moves[k].type == Move::Rapid && o.path.moves[k].p.z() < o.path.moves[k - 1].p.z() - 1e-4) z = std::min<double>(z, o.path.moves[k].p.z());
        return z;
    };
    const Operation pa = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.passApproach = 4; q.approachDist = 1; });
    const Operation pa0 = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.approachDist = 1; });
    CHECK(minRapidZ(pa) > minRapidZ(pa0) + 2);
    // Yaklaşma yüzdeleri: dalma %50, devir %80 -> G-kodda S değişir
    const Operation ap = run(box, 10, OpType::ZLevelRough, [](OpParams &q) {
        q.approach = 3;
        q.centerCutting = true;
        q.plungeFeedPct = 50;
        q.approachRpmPct = 80;
        q.rpm = 5000;
    });
    bool halfPlunge = false;
    for (const Move &m : ap.path.moves) halfPlunge = halfPlunge || (m.type == Move::Plunge && near(m.feedPct, 50));
    CHECK(halfPlunge);
    const QString ga = postMitsubishiM80({&ap}, lib, po);
    CHECK(ga.contains("\nS4000\n"));
    CHECK(ga.contains("\nS5000\n"));
    // Ön delik: dalış yerleri kaydedilir, G-kodda yorum
    const Operation pd = run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.preDrillCreate = true; q.roughStrategy = 0; });
    CHECK(!pd.path.preDrill.empty());
    CHECK(postMitsubishiM80({&pd}, lib, po).contains("ON DELIK"));
    // XY yaklaşma: paralel pasolara geriden girilir
    run(box, 10, OpType::ZLevelRough, [](OpParams &q) { q.xyApproach = 3; q.roughStrategy = 1; });

    // Cep parçası: ada ofseti, zigzag genişliği, prizmatik, tam genişlik seçenekleri, NC çıktı tipi
    const Mesh ribs = makeTestPart(TestPart::DeepRibs, 1.0);
    const Operation r0 = run(ribs, 2, OpType::ZLevelRough, [](OpParams &q) { q.roughStrategy = 0; });
    const Operation ri = run(ribs, 2, OpType::ZLevelRough, [](OpParams &q) { q.roughStrategy = 0; q.islandOffset = 3; });
    CHECK(ri.path.feedLength() != r0.path.feedLength());
    const Operation zz = run(ribs, 2, OpType::ZLevelRough, [](OpParams &q) { q.roughStrategy = 0; q.zigzagWidth = 1000; });
    CHECK(zz.path.moves.size() != r0.path.moves.size());
    const Mesh mold = makeTestPart(TestPart::MoldPlate, 1.0);
    const Operation pr = run(mold, 2, OpType::ZLevelRough, [](OpParams &q) { q.prismatic = true; q.stepDown = 8; });
    const Operation pn = run(mold, 2, OpType::ZLevelRough, [](OpParams &q) { q.stepDown = 8; });
    CHECK(cutZs(pr) != cutZs(pn));
    const Operation tr = run(ribs, 2, OpType::ZLevelRough, [](OpParams &q) { q.avoidSlot = true; q.roughStrategy = 1; });
    const Operation af = run(ribs, 2, OpType::ZLevelRough, [](OpParams &q) { q.adaptFeed = true; q.slotFeedPct = 70; q.roughStrategy = 1; });
    bool varied = false;
    for (const Move &m : af.path.moves) varied = varied || (m.type == Move::Feed && std::abs(m.feedPct - 100) > 1);
    CHECK(varied);
    run(ribs, 2, OpType::ZLevelRough, [](OpParams &q) { q.angledCut = true; q.roughStrategy = 1; });
    CHECK(tr.path.moves.size() >= r0.path.moves.size() / 4);
    const Mesh hemi = makeTestPart(TestPart::HemisphereCavity, 1.0);
    const Operation h1 = run(hemi, 2, OpType::ZLevelRough, [](OpParams &q) { q.roughStrategy = 0; q.ncOutput = 1; }, false);
    const Operation h2 = run(hemi, 2, OpType::ZLevelRough, [](OpParams &q) { q.roughStrategy = 0; q.ncOutput = 2; }, false);
    const QString g1 = postMitsubishiM80({&h1}, lib, po), g2 = postMitsubishiM80({&h2}, lib, po);
    CHECK(!g1.contains("\nG2 ") && !g1.contains("\nG3 "));
    CHECK(g2.contains("\nG2 ") || g2.contains("\nG3 "));
    // Dalgaformu: geçişte yüksek ilerleme, radyus yumuşat, yuvarlamayı önle, dipte kal
    const Operation ad = run(ribs, 2, OpType::AdaptiveRough, [](OpParams &q) {
        q.stepDown = 10;
        q.linkHighFeed = true;
        q.smoothRadius = 1;
        q.noHelixRound = true;
        q.linkMethod = 3;
        q.islandOffset = 1;
    });
    bool high = false;
    for (const Move &m : ad.path.moves) high = high || near(m.feedPct, 300);
    CHECK(high);
}

// Sabit aralıklı (EdgeCAM penceresi): 3D eş uzaklık halkaları, yön, işleme yönü, paso adedi, temas açısı, derinlik
static constexpr double kPiT = 3.14159265358979323846;
static void testRelativeDepth() {
    // Kesme derinliği göreli: 5 = başlangıçtan 5 mm aşağı; 0 = model tabanı (tamamı)
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    const double top = topdepth::ref(ctx);
    auto run = [&](double depth) {
        Operation o;
        o.type = OpType::ZLevelRough;
        o.name = "derinlik";
        o.p = defaultParams(OpType::ZLevelRough, ctx);
        o.p.toolNumber = 2;
        o.p.stepDown = 2;
        o.p.resolution = 0.5;
        topdepth::fromUi(o.p, top, 0.0);
        topdepth::depthFromUi(o.p, depth);
        CHECK(computeOperation(o, ctx));
        double zmin = 1e9;
        for (const Move &mv : o.path.moves)
            if (mv.type != Move::Rapid) zmin = std::min(zmin, double(mv.p.z()));
        // pencereye geri okununca aynı değer
        CHECK(std::abs(topdepth::depthToUi(o.p, ctx) - depth) < 1e-6);
        return zmin;
    };
    // Çıkış noktası (tüm stratejiler): son hareket emniyet yüksekliğinde çıkış noktası
    {
        Operation o;
        o.type = OpType::ParallelFinish;
        o.name = "cikis";
        o.p = defaultParams(o.type, ctx);
        o.p.toolNumber = 3;
        o.p.stepOverPct = 30;
        o.p.exitMode = 1;
        o.p.exitX = -30;
        o.p.exitY = 77;
        CHECK(computeOperation(o, ctx));
        const QVector3D e = o.path.moves.back().p;
        CHECK(std::abs(e.x() + 30) < 1e-3 && std::abs(e.y() - 77) < 1e-3 && e.z() > top);
        CHECK(o.path.moves.back().type == Move::Rapid);
        const SimResult sr = simulate({&o}, ctx, 1.0);
        CHECK(sr.rapidCollisions == 0);
    }
    const double z5 = run(5), zAll = run(0);
    std::printf("  derinlik: ust %.2f, 5 mm -> %.2f, model tabani -> %.2f\n", top, z5, zAll);
    CHECK(z5 >= top - 5 - 1e-3 && z5 <= top - 4);
    CHECK(zAll < top - 10);
}


// STEP / IGES: OpenCASCADE ile kutu + silindir yazılır, FurCAM okur; boyut, birim ve yüzey yönü doğru olmalı
#ifdef FURCAM_HAVE_OCCT
#include "CadImport.h"
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <QElapsedTimer>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRep_Builder.hxx>
#include <IGESControl_Controller.hxx>
#include <IGESControl_Writer.hxx>
#include <STEPControl_Writer.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
static void testCadImport() {
    TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, -30), 100, 60, 30).Shape();
    TopoDS_Shape cyl = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(150, 30, -30), gp_Dir(0, 0, 1)), 10, 30).Shape();
    TopoDS_Compound comp;
    BRep_Builder bb;
    bb.MakeCompound(comp);
    bb.Add(comp, box);
    bb.Add(comp, cyl);
    const QString dir = QDir::tempPath();
    const QString stp = dir + QStringLiteral("/furcam_test.step"), igs = dir + QStringLiteral("/furcam_test.igs");
    {
        STEPControl_Writer w;
        w.Transfer(comp, STEPControl_AsIs);
        CHECK(w.Write(stp.toLocal8Bit().constData()) == IFSelect_RetDone);
    }
    {
        IGESControl_Controller::Init();
        IGESControl_Writer w("MM", 1);
        w.AddShape(comp);
        w.ComputeModel();
        CHECK(w.Write(igs.toLocal8Bit().constData()));
    }
    CHECK(cadimport::available());
    CHECK(cadimport::isCadFile(QStringLiteral("a/B.STP")) && cadimport::isCadFile(QStringLiteral("x.iges")) && !cadimport::isCadFile(QStringLiteral("x.stl")));
    for (const QString &p : {stp, igs}) {
        Mesh m;
        QString err;
        const bool ok = cadimport::load(p, m, 0.01, &err);
        CHECK(ok);
        if (!ok) {
            std::printf("  %s: %s\n", qPrintable(p), qPrintable(err));
            continue;
        }
        const Bounds b = m.bounds();
        CHECK(std::abs(b.min.x()) < 0.01 && std::abs(b.max.x() - 160) < 0.05);
        CHECK(std::abs(b.min.z() + 30) < 0.01 && std::abs(b.max.z()) < 0.01);
        CHECK(std::abs(b.max.y() - 60) < 0.01);
        // İşaretli hacim: kutu 100*60*30 + silindir pi*100*30 (normaller dışa bakıyorsa pozitif)
        double vol = 0;
        for (const Triangle &t : m.triangles) vol += QVector3D::dotProduct(t.v[0], QVector3D::crossProduct(t.v[1], t.v[2])) / 6.0;
        const double want = 100.0 * 60 * 30 + M_PI * 100 * 30;
        CHECK(std::abs(vol - want) < want * 0.01);
        std::printf("  %s: %zu üçgen, hacim %.0f (beklenen %.0f)\n", qPrintable(QFileInfo(p).fileName()), m.triangles.size(), vol, want);
    }
    // Türkçe harfli klasör ve dosya adı (SolidWorks "Parça1.step"): Windows'ta ANSI yol yüzünden açılmıyordu
    {
        const QString tdir = dir + QStringLiteral("/furcam_çğış Ü");
        QDir().mkpath(tdir);
        for (const QString &src : {stp, igs}) {
            const QString p = tdir + QStringLiteral("/Parça1_ĞÜŞİÖÇ.") + QFileInfo(src).suffix();
            QFile::remove(p);
            CHECK(QFile::copy(src, p));
            Mesh m;
            QString err;
            const bool ok = cadimport::load(p, m, 0.01, &err);
            CHECK(ok);
            if (!ok) std::printf("  %s: %s\n", qPrintable(p), qPrintable(err));
            else CHECK(std::abs(m.bounds().max.x() - 160) < 0.05);
        }
        // Türkçe harfli yola STEP kaydetme
        QFile f(igs);
        CHECK(f.open(QIODevice::ReadOnly));
        const QString out = tdir + QStringLiteral("/Çıktı.step");
        QString err;
        CHECK(cadimport::saveAsStep(f.readAll(), QStringLiteral("igs"), out, &err));
        Mesh m;
        CHECK(cadimport::load(out, m, 0.01, &err));
        QDir(tdir).removeRecursively();
    }
    // IGES'ten STEP'e kaydetme: yüzeyler korunur
    {
        QFile f(igs);
        CHECK(f.open(QIODevice::ReadOnly));
        const QByteArray data = f.readAll();
        const QString out = dir + QStringLiteral("/furcam_test_out.step");
        QString err;
        CHECK(cadimport::saveAsStep(data, QStringLiteral("igs"), out, &err));
        Mesh m;
        CHECK(cadimport::load(out, m, 0.01, &err));
        CHECK(std::abs(m.bounds().max.x() - 160) < 0.05);
        QFile::remove(out);
    }
    QFile::remove(stp);
    QFile::remove(igs);
    // Torna: X ekseni boyunca kademeli, kör delikli mil STEP'ten dönme profili
    {
        TopoDS_Shape big = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 10, 7), gp_Dir(1, 0, 0)), 20, 50).Shape();
        TopoDS_Shape small = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(50, 10, 7), gp_Dir(1, 0, 0)), 12.5, 30).Shape();
        TopoDS_Shape hole = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(40, 10, 7), gp_Dir(1, 0, 0)), 5, 41).Shape();
        TopoDS_Shape sh = BRepAlgoAPI_Cut(BRepAlgoAPI_Fuse(big, small).Shape(), hole).Shape();
        const QString lp = dir + QStringLiteral("/furcam_torna.step");
        STEPControl_Writer w;
        w.Transfer(sh, STEPControl_AsIs);
        CHECK(w.Write(lp.toLocal8Bit().constData()) == IFSelect_RetDone);
        Mesh m;
        QString err;
        CHECK(cadimport::load(lp, m, 0.01, &err));
        lathe::Profile pr;
        lathe::ProfileSetup su;
        CHECK(lathe::guessAxis(m) == 0);
        CHECK(lathe::extractProfile(m, su, pr, &err));
        CHECK(std::abs(pr.zMin + 80) < 0.01);
        CHECK(std::abs(pr.outerAt(-10) - 12.5) < 0.02);
        CHECK(std::abs(pr.outerAt(-60) - 20) < 0.02);
        CHECK(std::abs(pr.innerAt(-20) - 5) < 0.02);
        CHECK(pr.innerAt(-60) < 0.01);
        std::printf("  torna STEP: dis %zu, ic %zu nokta, Ø%.3f\n", pr.outer.size(), pr.inner.size(), 2 * pr.maxR);
        QFile::remove(lp);
    }
    // Yüzeyden hesap: yatay silindir (R20, X ekseni boyunca) kaba üçgenlenir (0.5 mm); yükseklik haritası yine de
    // gerçek yüzeyden gelmeli: z = sqrt(R² - y²)
    {
        TopoDS_Shape cy = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(1, 0, 0)), 20, 80).Shape();
        const QString p = dir + QStringLiteral("/furcam_cyl.step");
        STEPControl_Writer w;
        w.Transfer(cy, STEPControl_AsIs);
        CHECK(w.Write(p.toLocal8Bit().constData()) == IFSelect_RetDone);
        Mesh m;
        QString err;
        CHECK(cadimport::load(p, m, 0.5, &err));
        CHECK(m.hasSurface());
        // Sıfır noktası taşıma gibi: modeli kaydır, yüzey de birlikte gitmeli
        m.translate(QVector3D(5, 3, -20));
        Mesh plain = m;
        plain.surface.reset();
        const HeightMap hs = HeightMap::fromMesh(m, 0.5, 0, -100);
        const HeightMap ht = HeightMap::fromMesh(plain, 0.5, 0, -100);
        double maxErrS = 0, maxErrT = 0;
        for (int j = 0; j < hs.ny; ++j)
            for (int i = 0; i < hs.nx; ++i) {
                const double x = hs.xAt(i) - 5, y = hs.yAt(j) - 3;
                if (x < 1 || x > 79 || std::abs(y) > 19) continue;
                const double want = std::sqrt(400 - y * y) - 20;
                maxErrS = std::max(maxErrS, std::abs(hs.at(i, j) - want));
                maxErrT = std::max(maxErrT, std::abs(ht.at(i, j) - want));
            }
        std::printf("  silindir yüksekliği: yüzeyden en büyük hata %.5f mm, üçgenden %.3f mm\n", maxErrS, maxErrT);
        CHECK(maxErrS < 2e-4);
        CHECK(maxErrT > 1e-3);  // üçgenler gerçekten yaklaşık (açı sapması 0.25 rad)
        // Takımın tam değmesi: küre D10 ve radyuslu D10 R1, CL ucu analitik değerle karşılaştırılır
        Tool ball;
        ball.type = ToolType::BallEndMill;
        ball.diameter = 10;
        Tool bull;
        bull.type = ToolType::BullNose;
        bull.diameter = 10;
        bull.cornerRadius = 1;
        double eBallS = 0, eBallT = 0, eBullS = 0;
        for (double yy = -17; yy <= 17; yy += 0.37) {
            const double x = 40 + 5, y = yy + 3;
            const double wantBall = std::sqrt(625 - yy * yy) - 5 - 20;
            eBallS = std::max(eBallS, std::abs(clAtPoint(hs, ball, 0, x, y) - wantBall));
            eBallT = std::max(eBallT, std::abs(clAtPoint(ht, ball, 0, x, y) - wantBall));
            if (std::abs(yy) > 5) {
                const double wantBull = std::sqrt(441 - (std::abs(yy) - 4) * (std::abs(yy) - 4)) - 1 - 20;
                eBullS = std::max(eBullS, std::abs(clAtPoint(hs, bull, 0, x, y) - wantBull));
            }
        }
        std::printf("  tam değme: küre yüzeyden %.5f / üçgen ızgaradan %.4f mm, radyuslu yüzeyden %.5f mm\n", eBallS, eBallT, eBullS);
        CHECK(eBallS < 1e-4);
        CHECK(eBullS < 1e-4);
        // Pay: 0.3 mm payla CL 0.3 yukarıda
        CHECK(std::abs(clAtPoint(hs, ball, 0.3, 45, 3 + 8) - (std::sqrt(25.3 * 25.3 - 64) - 5 - 20)) < 1e-3);
        QFile::remove(p);
    }
    // Bitirme yolu yüzeyden: kutu içinde küresel boşluk (R40, taban Z5). Paralel bitirme (D10 küre) noktaları
    // analitik ofset yüzeyine tam oturmalı; aynı model yüzeysiz (STL gibi) hesaplanınca hata daha büyük.
    {
        TopoDS_Shape bx = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 120, 120, 20).Shape();
        TopoDS_Shape sp = BRepPrimAPI_MakeSphere(gp_Pnt(60, 60, 45), 40).Shape();
        TopoDS_Shape cav = BRepAlgoAPI_Cut(bx, sp).Shape();
        const QString p = dir + QStringLiteral("/furcam_cav.step");
        STEPControl_Writer w;
        w.Transfer(cav, STEPControl_AsIs);
        CHECK(w.Write(p.toLocal8Bit().constData()) == IFSelect_RetDone);
        Mesh m;
        QString err;
        CHECK(cadimport::load(p, m, 0.01, &err));
        QFile::remove(p);
        Mesh plain = m;
        plain.surface.reset();
        ToolLibrary lib = ToolLibrary::defaults();
        double errs[2] = {0, 0}, secs[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
            const Mesh &mm = k == 0 ? m : plain;
            const MachiningContext ctx = makeCtx(&mm, nullptr, &lib, mm.bounds(), 2);
            Operation fin;
            fin.type = OpType::ParallelFinish;
            fin.p = defaultParams(OpType::ParallelFinish, ctx);
            fin.p.toolNumber = 3;  // D10 R5 küre
            fin.p.resolution = 0.25;
            fin.p.stepOverPct = 20;
            fin.p.allowance = 0;
            fin.p.useXYZAllowance = false;
            QElapsedTimer tm;
            tm.start();
            CHECK(computeOperation(fin, ctx));
            secs[k] = tm.elapsed() / 1000.0;
            for (const Move &mv : fin.path.moves) {
                if (mv.type != Move::Feed) continue;
                const double d = std::hypot(mv.p.x() - 60, mv.p.y() - 60);
                if (d > 24) continue;  // takım boşluğun üst kenarına değmeyen bölge (kenar R31.2)
                const double want = 45 - std::sqrt(35.0 * 35.0 - d * d) - 5;
                if (std::abs(mv.p.z() - want) > errs[k] && qEnvironmentVariableIsSet("FURCAM_DBG"))
                    std::printf("    k%d %.3f %.3f %.4f want %.4f\n", k, mv.p.x(), mv.p.y(), mv.p.z(), want);
                errs[k] = std::max(errs[k], std::abs(mv.p.z() - want));
            }
        }
        // Z-sabit bitirme: kontur noktaları seviyesinde ofset kürenin tam yarıçapında olmalı
        {
            double zerr[2] = {0, 0};
            for (int k = 0; k < 2; ++k) {
                const Mesh &mm = k == 0 ? m : plain;
                const MachiningContext ctx = makeCtx(&mm, nullptr, &lib, mm.bounds(), 2);
                Operation wl;
                wl.type = OpType::ZConstFinish;
                wl.p = defaultParams(OpType::ZConstFinish, ctx);
                wl.p.toolNumber = 3;
                wl.p.resolution = 0.25;
                wl.p.zStep = 2;
                wl.p.allowance = 0;
                wl.p.useXYZAllowance = false;
                CHECK(computeOperation(wl, ctx));
                for (const Move &mv : wl.path.moves) {
                    if (mv.type != Move::Feed) continue;
                    const double zc = mv.p.z() + 5;  // küre merkezi
                    if (zc > 45 - 35 * std::cos(0.7) || zc < 11) continue;  // kenara değmeyen bölge
                    const double want = std::sqrt(35.0 * 35.0 - (45 - zc) * (45 - zc));
                    const double d = std::hypot(mv.p.x() - 60, mv.p.y() - 60);
                    if (std::abs(d - want) > 0.05) continue;  // giriş / çıkış ve bağlantı hareketleri (konturda değil)
                    if (std::abs(d - want) > 0.01 && k == 0 && qEnvironmentVariableIsSet("FURCAM_DBG"))
                        std::printf("    zc %.3f x %.3f y %.3f d %.4f want %.4f\n", zc, mv.p.x(), mv.p.y(), d, want);
                    zerr[k] = std::max(zerr[k], std::abs(d - want));
                }
            }
            std::printf("  küresel boşluk Z-sabit: yüzeyden en büyük hata %.4f mm, üçgenden %.4f mm\n", zerr[0], zerr[1]);
            CHECK(zerr[0] < 2e-3);
        }
        // Kaba işleme (D10 düz, 0.3 pay): takım tabanı hiçbir yerde gerçek yüzey + paydan aşağı inmemeli
        {
            const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 2);
            Operation r;
            r.type = OpType::ZLevelRough;
            r.p = defaultParams(OpType::ZLevelRough, ctx);
            r.p.toolNumber = 2;
            r.p.resolution = 0.5;
            r.p.stepDown = 2;
            r.p.allowance = 0.3;
            r.p.useXYZAllowance = false;
            CHECK(computeOperation(r, ctx));
            double worst = 1e9;
            for (const Move &mv : r.path.moves) {
                const double d = std::hypot(mv.p.x() - 60, mv.p.y() - 60);
                if (d + 5 > 31) continue;
                const double surf = 45 - std::sqrt(1600 - (d + 5) * (d + 5));
                worst = std::min(worst, mv.p.z() - surf);
            }
            std::printf("  küresel boşluk kaba: gerçek yüzeye en yakın %.4f mm (pay 0.3)\n", worst);
            CHECK(worst > 0.3 - 0.02);
        }
        std::printf("  küresel boşluk paralel bitirme: yüzeyden en büyük hata %.4f mm (%.1f s), üçgenden %.4f mm (%.1f s)\n", errs[0], secs[0],
                    errs[1], secs[1]);
        CHECK(errs[0] < 2e-3);
        CHECK(errs[0] < errs[1]);
    }
    // Unsurlar gerçek yüzeyden: Ø8.437 boydan boya delik (23.71, 41.13), cep tabanı Z-7.333
    {
        TopoDS_Shape bx = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, -20), 100, 80, 20).Shape();
        bx = BRepAlgoAPI_Cut(bx, BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(23.71, 41.13, -30), gp_Dir(0, 0, 1)), 8.437 / 2, 40).Shape()).Shape();
        bx = BRepAlgoAPI_Cut(bx, BRepPrimAPI_MakeBox(gp_Pnt(50, 20, -7.333), 30, 40, 10).Shape()).Shape();
        const QString p = dir + QStringLiteral("/furcam_feat.step");
        STEPControl_Writer w;
        w.Transfer(bx, STEPControl_AsIs);
        CHECK(w.Write(p.toLocal8Bit().constData()) == IFSelect_RetDone);
        Mesh m;
        CHECK(cadimport::load(p, m, 0.05));
        QFile::remove(p);
        m.translate(QVector3D(1, 2, 0));
        const std::vector<Feature> fs = recognizeFeatures(m);
        bool hole = false, pocket = false;
        for (const Feature &ft : fs) {
            if (ft.type == Feature::Hole) {
                std::printf("  delik: Ø%.6f merkez %.6f %.6f\n", ft.diameter, ft.center.x(), ft.center.y());
                hole = std::abs(ft.diameter - 8.437) < 1e-6 && std::abs(ft.center.x() - 24.71) < 1e-5 && std::abs(ft.center.y() - 43.13) < 1e-5;
            }
            if (ft.type == Feature::Pocket) {
                std::printf("  cep tabanı Z%.6f\n", ft.bottomZ);
                pocket = std::abs(ft.bottomZ + 7.333) < 1e-5;
            }
        }
        CHECK(hole);
        CHECK(pocket);
    }
    Mesh bad;
    CHECK(!cadimport::load(dir + QStringLiteral("/yok.step"), bad));
}
#else
static void testCadImport() {}
#endif

// v0.43: kaba işleme düzeltmeleri ve hız
// - Forma göre: halkalar parçanın formundan dışa; maçada takım havadan girer (malzemeye rampa yok)
// - Paralel tarama: duvar boyunca kontur pasosu (duvara paralel kenarlarda yan paso kadar malzeme kalmaz)
// - Havada kalan pasolar elenir; CL haritası önbelleği aynı sonucu verir
static void testRoughV042() {
    ToolLibrary lib = ToolLibrary::defaults();
    auto ctxFor = [&](const Mesh &m) {
        MachiningContext c;
        c.mesh = &m;
        c.tools = &lib;
        c.model = m.bounds();
        Stock st;
        st.offsetXY = 2;
        st.offsetTop = 1;
        c.stock = st.box(c.model);
        return c;
    };
    auto rough = [&](const MachiningContext &c, int strategy) {
        Operation op;
        op.type = OpType::ZLevelRough;
        op.p = defaultParams(OpType::ZLevelRough, c);
        op.p.toolNumber = 2;  // D10 düz
        op.p.stepDown = 2;
        op.p.roughStrategy = strategy;
        CHECK(computeOperation(op, c));
        return op;
    };
    auto ramps = [](const Operation &op) {
        int n = 0;
        for (size_t k = 1; k < op.path.moves.size(); ++k)
            if (op.path.moves[k].type == Move::Feed && op.path.moves[k].p.z() < op.path.moves[k - 1].p.z() - 1e-4) ++n;
        return n;
    };
    // Maça: açık bölge, takım her seviyede havadan girer
    const Mesh core = makeTestPart(TestPart::Core, 1.0);
    const MachiningContext cc = ctxFor(core);
    const Operation cf = rough(cc, 0), cp = rough(cc, 1);
    std::printf("  maça forma göre: %zu hareket, rampa %d; paralel %zu hareket\n", cf.path.moves.size(), ramps(cf), cp.path.moves.size());
    if (qEnvironmentVariableIsSet("FURCAM_DBG"))
        for (size_t k = 1; k < cf.path.moves.size(); ++k)
            if (cf.path.moves[k].type == Move::Feed && cf.path.moves[k].p.z() < cf.path.moves[k - 1].p.z() - 1e-4)
                for (size_t q = k - 3; q < k + 3; ++q)
                    std::printf("    %zu t%d %.3f %.3f %.3f\n", q, int(cf.path.moves[q].type), cf.path.moves[q].p.x(), cf.path.moves[q].p.y(), cf.path.moves[q].p.z());
    CHECK(ramps(cf) == 0);
    const SimResult scf = simulate({&cf}, cc, 0.5), scp = simulate({&cp}, cc, 0.5);
    CHECK(scf.gougeCells == 0 && scp.gougeCells == 0);
    CHECK(scf.rapidCollisions == 0 && scp.rapidCollisions == 0);
    CHECK(std::abs(scf.removedVolume - scp.removedVolume) < 0.02 * scf.removedVolume);
    // Eğimli cep: paralel tarama artık duvarda malzeme bırakmıyor (forma göre ile aynı hacim)
    const Mesh pocket = makeTestPart(TestPart::SlopedPocket, 1.0);
    const MachiningContext pc = ctxFor(pocket);
    const Operation pf = rough(pc, 0), pp = rough(pc, 1);
    const SimResult spf = simulate({&pf}, pc, 0.5), spp = simulate({&pp}, pc, 0.5);
    std::printf("  eğimli cep hacim: forma göre %.2f, paralel %.2f cm3\n", spf.removedVolume, spp.removedVolume);
    CHECK(spf.gougeCells == 0 && spp.gougeCells == 0);
    CHECK(std::abs(spf.removedVolume - spp.removedVolume) < 0.01 * spf.removedVolume);
    // Forma göre, eski yönteme göre çift / havada paso yok: kesme boyu paralel taramayla aynı düzeyde
    CHECK(pf.path.feedLength() < 1.25 * pp.path.feedLength());
    // CL önbelleği: aynı girdi aynı sonucu verir
    const HeightMap h = HeightMap::fromMesh(pocket, 0.5, 6, 0);
    const HeightMap a = computeClMap(h, lib.tools[2], 0.2), b = computeClMap(h, lib.tools[2], 0.2);
    clearClMapCache();
    const HeightMap c2 = computeClMap(h, lib.tools[2], 0.2), ref = computeClMapReference(h, lib.tools[2], 0.2);
    CHECK(a.z == b.z && a.z == c2.z && a.z == ref.z);
}

// Artık kaba, önceki BÜTÜN işlemlerden gerçekten kalan malzemeyi işler
static void testRestV088() {
    ToolLibrary lib = ToolLibrary::defaults();
    Tool six = *lib.find(2);  // D10 düz -> D6 düz
    six.number = 77;
    six.diameter = 6;
    lib.tools.push_back(six);
    const int big = 1, mid = 2, small = 77;  // D16 R0.8, D10, D6
    for (TestPart kind : {TestPart::SlopedPocket, TestPart::MoldPlate}) {
        const Mesh m = makeTestPart(kind, 1.0);
        MachiningContext c;
        c.mesh = &m;
        c.tools = &lib;
        c.model = m.bounds();
        Stock st;
        st.offsetXY = 2;
        st.offsetTop = 1;
        c.stock = st.box(c.model);
        auto make = [&](OpType t, int tool, int source) {
            Operation op;
            op.type = t;
            op.p = defaultParams(t, c);
            op.p.toolNumber = tool;
            op.p.refToolNumber = big;
            op.p.restSource = source;
            op.p.stepDown = 1;
            op.p.stepOverPct = 40;
            op.p.allowance = op.p.refAllowance = 0.3;
            op.p.resolution = 0.3;
            return op;
        };
        Operation none = make(OpType::RestRough, small, 1);
        CHECK(!computeOperation(none, c) && !none.warnings.isEmpty());  // önce işlem yok: yol çıkmaz, nedeni yazılır
        Operation a = make(OpType::ZLevelRough, big, 0);
        CHECK(computeOperation(a, c));
        c.before = std::make_shared<const std::vector<Operation>>(std::vector<Operation>{a});
        Operation b = make(OpType::RestRough, mid, 1);
        CHECK(computeOperation(b, c));
        c.before = std::make_shared<const std::vector<Operation>>(std::vector<Operation>{a, b});
        Operation real = make(OpType::RestRough, small, 1), guess = make(OpType::RestRough, small, 0), full = make(OpType::ZLevelRough, small, 0);
        QElapsedTimer t;
        t.start();
        CHECK(computeOperation(real, c));
        const qint64 ms = t.elapsed();
        CHECK(computeOperation(guess, c));
        CHECK(computeOperation(full, c));
        const SimResult sr = simulate({&a, &b, &real}, c, 0.3), sf = simulate({&a, &b, &full}, c, 0.3), sb = simulate({&a, &b}, c, 0.3);
        std::printf("  kalan malzeme: kesme boyu gerçek %.0f, tahmin %.0f, tüm %.0f mm; hacim %.3f -> %.3f / %.3f cm3; %lld ms\n", real.path.feedLength(), guess.path.feedLength(),
                    full.path.feedLength(), sb.removedVolume, sr.removedVolume, sf.removedVolume, ms);
        CHECK(sr.gougeCells == 0 && sr.rapidCollisions == 0);
        CHECK(real.path.feedLength() < 0.6 * full.path.feedLength());
        CHECK(sf.removedVolume - sr.removedVolume < 0.12 * (sf.removedVolume - sb.removedVolume) + 0.02);  // tam kabanın alabildiğinin neredeyse hepsi
        // Aynı takımla bir daha: alınacak bir şey kalmamıştır
        c.before = std::make_shared<const std::vector<Operation>>(std::vector<Operation>{a, b, real});
        Operation again = make(OpType::RestRough, small, 1);
        const bool more = computeOperation(again, c);
        std::printf("    tekrar: %.0f mm\n", more ? again.path.feedLength() : 0.0);
        CHECK(!more || again.path.feedLength() < 0.1 * real.path.feedLength());
    }
}

// Program başı / takım değişimi / son satırları
static void testPostTemplate(const QString &dir) {
    const PostTemplate def;
    CHECK(def.check().errors.isEmpty() && def.check().warnings.isEmpty());
    auto bad = [&](int block, const char *text) {
        PostTemplate t;
        t.text[size_t(block)] = QString::fromUtf8(text);
        return !t.check().errors.isEmpty();
    };
    CHECK(bad(PostTemplate::Change, "G90\nT{T} M06\nG{SIFR}"));
    CHECK(bad(PostTemplate::Change, "G90\nT{T} M06"));                 // iş sıfırı yok
    CHECK(bad(PostTemplate::Change, "T{T} M06\nG{SIFIR}"));            // G91 kalıyor
    CHECK(bad(PostTemplate::Change, "G90\nT{T} M06\nG{SIFIR}\nG91"));
    CHECK(bad(PostTemplate::Start, "G20 G90"));
    CHECK(bad(PostTemplate::Start, "G90 (yorum"));
    CHECK(bad(PostTemplate::Start, "G90 (TAKIM ÖLÇ)"));
    CHECK(bad(PostTemplate::Start, "{T}"));
    CHECK(bad(PostTemplate::End, "M9\nM5"));
    CHECK(!bad(PostTemplate::End, "M09\nM05\nG53 G0 Z0\n{A_SIFIR}\nM99"));
    CHECK(!bad(PostTemplate::Change, "G90 G94\nM6 T{T}\nG{SIFIR}\nG200"));
    PostTemplate t;
    t.text[PostTemplate::Leave] = QStringLiteral("M9");
    CHECK(t.check().errors.isEmpty() && t.check().warnings.size() == 1);
    CHECK(t.lines(PostTemplate::Change, {{QStringLiteral("T"), QStringLiteral("5")}, {QStringLiteral("TAKIM"), QStringLiteral("X")}, {QStringLiteral("SIFIR"), QStringLiteral("55")}}) ==
          QStringList({QStringLiteral("G90 G94"), QStringLiteral("T5 M06 (X)"), QStringLiteral("G55"), QStringLiteral("G49")}));
    QSettings st(dir + QStringLiteral("/satir.ini"), QSettings::IniFormat);
    t.save(st);
    CHECK(PostTemplate::load(st) == t);
    PostTemplate broken;
    broken.text[PostTemplate::End] = QStringLiteral("M5");
    broken.save(st);
    CHECK(PostTemplate::load(st) == def);
    def.save(st);
    CHECK(!st.contains(QStringLiteral("post/satirlar")));
}

// Tezgah denemeleri: programlar hatasız okunur, güvenli bölgede kalır, kullandığı kod tanınır; sonuç uyarıyı kapatır
static void testTrials(const QString &dir) {
    // Sonuçlar QSettings'te: firma adı olmadan Windows'ta hiçbir şey saklanmaz; kayıt defteri yerine geçici ini
    const QString org = QCoreApplication::organizationName();
    const QSettings::Format format = QSettings::defaultFormat();
    QCoreApplication::setOrganizationName(QStringLiteral("FurCamSinama"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir + QStringLiteral("/ayar"));
    using namespace trial;
    trial::Machine m;
    m.wire = wire::defaults(wire::Machine::Sodick);
    auto dialect = [](trial::Program p) { return p == trial::Program::Mill ? nc::Dialect::Mill : p == trial::Program::Lathe ? nc::Dialect::Lathe : nc::Dialect::Wire; };
    for (int variant = 0; variant < 3; ++variant) {
        if (variant == 1) m.aClamp = m.inverseTime = true, m.wcs = 56, m.lathe.g28OneLine = true, m.wire = wire::defaults(wire::Machine::MitsubishiFx);
        if (variant == 2) m.lathe.tapM.clear(), m.lathe.liveTapM.clear(), m.wire.tabSkims = false;
        for (const Item &i : trial::items()) {
            const QString c = trial::code(i.id, m);
            if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "==== %s\n%s\n", qPrintable(i.id), qPrintable(c));
            CHECK(!c.isEmpty() && i.prepare.size() >= 2 && !i.expect.isEmpty());
            const bool silent = i.id == QStringLiteral("ters-aci") || i.id == QStringLiteral("tel-bag") || i.id == QStringLiteral("tel-sira") || i.id == QStringLiteral("tel-agiz");  // koddan anlaşılmaz
            CHECK(silent ? used(i.program, c).filter(i.id).isEmpty() : used(i.program, c).contains(i.id));
            const nc::Program p = nc::read(c, dialect(i.program));
            CHECK(i.program == trial::Program::Mill || p.steps.size() >= 3);  // frezede takım Z'de başlangıca çıkar, yer bilinmez
            for (const nc::Issue &s : p.issues) {
                if (i.program == trial::Program::Mill && (s.text.startsWith(QStringLiteral("İş mili dönmeden")) || s.text.startsWith(QStringLiteral("Takımın yeri")))) continue;  // boşta deneme
                if (s.level == nc::Issue::Error) std::fprintf(stderr, "%s %d: %s\n", qPrintable(i.id), s.line, qPrintable(s.text));
                CHECK(s.level != nc::Issue::Error);
            }
            if (i.program == trial::Program::Mill) CHECK(!c.contains(QStringLiteral("M3")) || c.contains(QStringLiteral("M30")));
            if (i.program == trial::Program::Mill && i.id != QStringLiteral("ters-aci") && i.id != QStringLiteral("kilavuz-freze") && i.id != QStringLiteral("kilavuz-gaga")) CHECK(!QString(c).remove(QRegularExpression(QStringLiteral("\\([^)]*\\)"))).contains(QRegularExpression(QStringLiteral("Z(?!0\\n)"))));
            if (i.program == trial::Program::Lathe)
                for (auto it = QRegularExpression(QStringLiteral("Z([0-9.-]+)")).globalMatch(QString(c).remove(QRegularExpression(QStringLiteral("\\([^)]*\\)")))); it.hasNext();) CHECK(it.next().captured(1).toDouble() >= 30);
        }
    }
    CHECK(trial::code(QStringLiteral("dort-eksen"), m).contains(QStringLiteral("G93\nG1 X30. A180. F10.\nG94")));
    CHECK(trial::code(QStringLiteral("coklu-g541"), m).contains(QStringLiteral("G54.1 P2")) && trial::code(QStringLiteral("coklu-g52"), m).contains(QStringLiteral("\nG56\n")));
    CHECK(trial::code(QStringLiteral("tel-konik-a"), m).contains(QStringLiteral(" A1")) && trial::items(trial::Program::Wire).size() == 8);
    // Uyarı: denenmedi, sorun var, çalıştı
    const QString nc = QStringLiteral("G0 X0. Y0.\n(M98 H1 YORUM)\nG54.1 P1\nM30");
    const QString id = QStringLiteral("coklu-g541");
    const Result keep = trial::result(id);
    trial::setResult(id, {});
    CHECK(used(trial::Program::Mill, nc) == QStringList{id} && trial::warnings(trial::Program::Mill, nc).value(0).contains(QStringLiteral("denenmemiş")));
    trial::setResult(id, {State::Problem, QDate(2026, 12, 24), QStringLiteral("P62")});
    CHECK(trial::warnings(trial::Program::Mill, nc).value(0).contains(QStringLiteral("24.12.2026")) && trial::warnings(trial::Program::Mill, nc).value(0).contains(QStringLiteral("P62")));
    trial::setResult(id, {State::Works, QDate(2026, 12, 24), QString()});
    CHECK(trial::warnings(trial::Program::Mill, nc).isEmpty());
    trial::setResult(id, keep);
    CHECK(QFile::exists(QFileInfo(QSettings().fileName()).absoluteFilePath()) && QSettings().fileName().startsWith(dir));
    CHECK(trial::warnings(trial::Program::Mill, QStringLiteral("G0 X0.\nG1 Z-1. F100\nM30")).isEmpty());
    QSettings::setDefaultFormat(format);
    QCoreApplication::setOrganizationName(org);
}

// v0.92: DXF'te spline, elips, blok, birim ve ters yüz; giriş / çıkışın düz parçası
// v0.94: tutma köprüsü, gagalı kılavuz, işlemden başlatma
#define CHECK_NEAR(a, b, tol)                                                                              \
    do {                                                                                                   \
        const double va_ = (a), vb_ = (b);                                                                 \
        if (std::abs(va_ - vb_) > (tol)) printf("  %d: %s = %g, beklenen %g\n", __LINE__, #a, va_, vb_);    \
        CHECK(std::abs(va_ - vb_) <= (tol));                                                               \
    } while (0)

// v0.95: Unsur Bul seçenekleri, yandan açılan delikler, takım ölçüsünü çizimden okuma
static void testV095(const QString &dir) {
    {   // cep ört + kontür cep: kalıp plakası
        const Mesh m = makeTestPart(TestPart::MoldPlate);
        const std::vector<Feature> all = recognizeFeatures(m);
        FeatureSearchOptions o;
        const auto plain = filterFeatures(all, o);
        o.capPockets = true;
        o.contourPocket = true;
        const auto capped = filterFeatures(all, o);
        CHECK(plain.size() == capped.size());
        double a0 = 0, a1 = 0;
        for (const Feature &f : plain) if (f.type == Feature::Flat && std::abs(f.topZ - 40) < 0.01) a0 += f.area;
        for (const Feature &f : capped) if (f.type == Feature::Flat && std::abs(f.topZ - 40) < 0.01) a1 += f.area;
        CHECK(a0 < 29000);
        CHECK_NEAR(a1, 200.0 * 150.0, 5);
        Feature p;  // boydan boya cep: planda cep yerine kontur
        p.type = Feature::Pocket;
        p.through = true;
        p.boundary = {{0, 0}, {60, 0}, {60, 40}, {0, 40}};
        p.topZ = 20;
        p.center = {30, 20};
        p.area = 2400;
        const auto one = filterFeatures({p}, o);
        CHECK(one.size() == 1 && one[0].variant == Feature::ContourOnly);
        ToolLibrary lib = ToolLibrary::defaults();
        const strat::Plan pl = strat::planFeatures(one, {}, lib, strat::RuleSet::defaults(), 0, 0);
        CHECK(!pl.ops.empty());
        for (const auto &q : pl.ops) CHECK(q.type != OpType::Pocket2D);
    }
    {   // 3 boyut ada: kubbeli maça; kontür ada: basamak
        const auto all = recognizeFeatures(makeTestPart(TestPart::Core));
        FeatureSearchOptions o;
        const size_t n0 = filterFeatures(all, o).size();
        o.island3D = true;
        const auto f3 = filterFeatures(all, o);
        for (const Feature &f : f3) if (f.type == Feature::Island) printf("  %s\n", qPrintable(f.describe()));
        CHECK(f3.size() == n0 + 1);
        Mesh step;  // 60x40x10 taban, kenara dayanan 20x40x20 çıkıntı
        const auto box = [&](QVector3D a, QVector3D b) {
            const QVector3D v[8] = {{a.x(), a.y(), a.z()}, {b.x(), a.y(), a.z()}, {b.x(), b.y(), a.z()}, {a.x(), b.y(), a.z()},
                                    {a.x(), a.y(), b.z()}, {b.x(), a.y(), b.z()}, {b.x(), b.y(), b.z()}, {a.x(), b.y(), b.z()}};
            const int f[12][3] = {{0, 2, 1}, {0, 3, 2}, {4, 5, 6}, {4, 6, 7}, {0, 1, 5}, {0, 5, 4}, {1, 2, 6}, {1, 6, 5}, {2, 3, 7}, {2, 7, 6}, {3, 0, 4}, {3, 4, 7}};
            for (const auto &t : f) { Triangle q; for (int k = 0; k < 3; ++k) q.v[k] = v[t[k]]; step.triangles.push_back(q); }
        };
        box({20, 0, 0}, {60, 40, 10});
        box({0, 0, 0}, {20, 40, 20});
        const auto s = recognizeFeatures(step);
        FeatureSearchOptions e;
        const size_t s0 = filterFeatures(s, e).size();
        e.contourIsland = true;
        const auto se = filterFeatures(s, e);
        CHECK(se.size() == s0 + 1);
        for (const Feature &f : se) if (f.variant == Feature::EdgeIsland) { CHECK_NEAR(f.topZ, 20, 0.01); CHECK_NEAR(f.bottomZ, 10, 0.05); CHECK_NEAR(f.area, 800, 2); }
    }
    if (cadimport::available()) {  // Ø50 mil, eksen X: Ø6 radyal delik 10 derin
        const QString path = dir + "/radyal.step";
        CHECK(cadimport::makeCAxisTestPart(path));
        Mesh m;
        CHECK(cadimport::load(path, m));
        QMatrix4x4 r;
        r.rotate(90, 0, 1, 0);
        m.transform(r);
        const std::vector<double> ang = radialHoleAngles(m);
        CHECK(!ang.empty());
        int found = 0;
        for (double a : ang)
            for (const Feature &f : indexedFaceFeatures(m, a, 0, 0))
                if (f.type == Feature::Hole && std::abs(f.diameter - 6) < 0.05) {
                    ++found;
                    printf("  A%g %s merkez %g %g\n", a, qPrintable(f.describe()), f.center.x(), f.center.y());
                    CHECK_NEAR(f.center.y(), 0, 0.02);
                    CHECK_NEAR(f.bottomZ, 15, 0.1);
                    CHECK(!f.through);
                }
        CHECK(found == 1);
    }
    {   // takım çizimden
        const auto turned = [](std::vector<QPointF> prof, bool flip) {  // (r, z)
            Mesh m;
            const int N = 72;
            for (size_t i = 0; i + 1 < prof.size(); ++i)
                for (int k = 0; k < N; ++k) {
                    const auto P = [&](QPointF q, int j) {
                        const double t = 2 * 3.14159265358979 * j / N;
                        return QVector3D(float(3 + q.x() * std::cos(t)), float(-2 + q.x() * std::sin(t)), float(flip ? 80 - q.y() : q.y()));
                    };
                    Triangle a, b;
                    a.v[0] = P(prof[i], k); a.v[1] = P(prof[i], k + 1); a.v[2] = P(prof[i + 1], k + 1);
                    b.v[0] = P(prof[i], k); b.v[1] = P(prof[i + 1], k + 1); b.v[2] = P(prof[i + 1], k);
                    m.triangles.push_back(a); m.triangles.push_back(b);
                }
            return m;
        };
        const auto arc = [](double R, double c) {
            std::vector<QPointF> v{{0, 0}};
            for (int k = 0; k <= 24; ++k) { const double t = k * 3.14159265358979 / 48; v.push_back({R - c + c * std::sin(t), c - c * std::cos(t)}); }
            return v;
        };
        toolmodel::Result r;
        QString e;
        auto p = arc(5, 1);  // Ø10 R1, 25 kesme, Ø12 sap
        for (QPointF q : {QPointF(5, 25), QPointF(6, 26), QPointF(6, 80), QPointF(0, 80)}) p.push_back(q);
        for (bool flip : {false, true}) {
            CHECK(toolmodel::read(turned(p, flip), r, &e));
            CHECK_NEAR(r.diameter, 10, 0.02);
            CHECK_NEAR(r.cornerRadius, 1, 0.06);
            CHECK_NEAR(r.shankDiameter, 12, 0.02);
            CHECK_NEAR(r.fluteLength, 25, 0.5);
        }
        Tool t;
        toolmodel::apply(r, t);
        CHECK(t.type == ToolType::BullNose);
        p = arc(4, 4);
        for (QPointF q : {QPointF(4, 80), QPointF(0, 80)}) p.push_back(q);
        CHECK(toolmodel::read(turned(p, false), r, &e) && r.ball && r.fluteLength == 0);
        CHECK_NEAR(r.diameter, 8, 0.02);
        const double h = 3.4 / std::tan(59 * 3.14159265358979 / 180);
        CHECK(toolmodel::read(turned({{0, 0}, {3.4, h}, {3.4, 80}, {0, 80}}, false), r, &e));
        CHECK_NEAR(r.pointAngle, 118, 1);
        CHECK_NEAR(r.diameter, 6.8, 0.02);
        CHECK(toolmodel::read(turned({{0, 0}, {5, 0}, {5, 80}, {0, 80}}, false), r, &e) && r.cornerRadius == 0 && r.pointAngle == 0);
    }
    {   // mengene kaydırma
        Bounds sb;
        sb.expand({-100, -40, -30});
        sb.expand({100, 40, 0});
        machine::Fixture f;
        f.kind = machine::Fixture::Vise;
        const auto jawX = [&] { for (const auto &b : machine::buildMill(sb, f).fixed) if (b.name.contains(QStringLiteral("ene"))) return double(b.b.center().x()); return 1e9; };
        const double x0 = jawX();
        f.shift = 30;
        CHECK_NEAR(jawX() - x0, 30, 0.01);
        CHECK(machine::fixtureIssues(sb, f).isEmpty());
        CHECK(machine::Fixture::fromJson(f.toJson()) == f);
        f.shift = 200;
        CHECK(!machine::fixtureIssues(sb, f).isEmpty());
    }
}

static void testV094() {
    Drawing2D dr;
    Polyline2D rect;
    rect.closed = true;
    rect.pts = {{0, 0}, {80, 0}, {80, 50}, {0, 50}};
    dr.items.push_back(rect);
    Polyline2D circ;
    circ.closed = circ.isCircle = true;
    circ.center = {40, 25};
    circ.diameter = 30;
    appendArc(circ.pts, circ.center, 15, 0, 2 * M_PI, true, 0.01);
    circ.pts.pop_back();
    dr.items.push_back(circ);
    Bounds model;
    model.expand({0, 0, 0});
    model.expand({80, 50, 6});
    ToolLibrary lib = ToolLibrary::defaults();
    lib.tools[0].type = ToolType::FlatEndMill;
    lib.tools[0].diameter = 8;
    lib.tools[0].cornerRadius = 0;
    MachiningContext ctx = makeCtx(nullptr, &dr, &lib, model, 0);
    ctx.stock.min = QVector3D(-15, -15, -0.5f);
    ctx.stock.max = QVector3D(95, 65, 6);
    for (int item : {0, 1})
        for (int approach : {0, 3})
            for (bool regional : {true, false}) {
                Operation o;
                o.type = OpType::Contour2D;
                o.p = defaultParams(OpType::Contour2D, ctx);
                o.p.toolNumber = lib.tools[0].number;
                o.p.geometry = {item};
                o.p.modelType = 1;
                o.p.zFromFeatures = false;
                o.p.side = item ? ContourSide::Inside : ContourSide::Outside;
                o.p.allowance = 0;
                o.p.topZ = 6;
                o.p.bottomZ = -0.5;
                o.p.stepDown = 2;
                o.p.approach = approach;
                o.p.regional = regional;
                o.p.finalStepPct = item ? 0 : 20;
                Operation plain = o;
                CHECK(computeOperation(plain, ctx));
                o.p.tabCount = 4;
                o.p.tabWidth = 6;
                o.p.tabHeight = 1.5;
                CHECK(computeOperation(o, ctx) && o.path.notes.join(' ').contains(QStringLiteral("4 tutma")));
                // Kesme bandının ortası boyunca kalan yükseklik: dördünde 1,0'e kadar malzeme, aralarında boş
                const SimResult r = simulate({&o}, ctx, 0.25, 0.35);
                const SimResult q = simulate({&plain}, ctx, 0.25, 0.35);
                CHECK(r.rapidCollisions == q.rapidCollisions && r.gougeCells == q.gougeCells);
                std::vector<double> hs;
                const double R = 4;
                const int N = 2000;
                for (int k = 0; k < N; ++k) {
                    const double t = double(k) / N;
                    QPointF p;
                    if (item) p = QPointF(40 + (15 - R) * std::cos(2 * M_PI * t), 25 + (15 - R) * std::sin(2 * M_PI * t));
                    else {
                        double s = t * 260;
                        if (s < 80) p = {s, -R};
                        else if ((s -= 80) < 50) p = {80 + R, s};
                        else if ((s -= 50) < 80) p = {80 - s, 50 + R};
                        else p = {-R, 50 - (s - 80)};
                    }
                    hs.push_back(r.stock.sample(p.x(), p.y()));
                }
                int runs = 0;
                for (int k = 0; k < N; ++k) {
                    const bool a = hs[size_t(k)] > 0.9, b = hs[size_t((k + 1) % N)] > 0.9;
                    runs += !a && b;
                    CHECK(hs[size_t(k)] < 1.1);
                }
                CHECK(runs == 4);
                // Kalan köprü genişliği (düz kenarda) 6 mm
                if (!item) CHECK(near(double(std::count_if(hs.begin(), hs.end(), [](double h) { return h > 0.9; })) * 260 / N, 24, 1.5));
                for (size_t k = 1; k < o.path.moves.size(); ++k) CHECK((o.path.moves[k].p - o.path.moves[k - 1].p).length() > 1e-5f);
            }
}

static void testV092(const QString &dir) {
    auto dxf = [&](const QByteArray &units, const QByteArray &blocks, const QByteArray &ents) {
        const QString p = dir + QStringLiteral("/v092.dxf");
        QFile f(p);
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1015\n9\n$INSUNITS\n70\n" + units + "\n0\nENDSEC\n0\nSECTION\n2\nBLOCKS\n" + blocks + "0\nENDSEC\n0\nSECTION\n2\nENTITIES\n" + ents + "0\nENDSEC\n0\nEOF\n");
        f.close();
        return p;
    };
    auto g = [](std::initializer_list<std::pair<int, const char *>> l) {
        QByteArray b;
        for (const auto &x : l) b += QByteArray::number(x.first) + "\n" + x.second + "\n";
        return b;
    };
    // Yarım çember (rasyonel spline, R10) + iki çizgi: tek kapalı kontur
    const QByteArray half = g({{0, "SPLINE"}, {70, "8"}, {71, "2"}, {40, "0"}, {40, "0"}, {40, "0"}, {40, "1"}, {40, "1"}, {40, "2"}, {40, "2"}, {40, "2"}, {41, "1"}, {41, "0.7071067811865476"}, {41, "1"},
                               {41, "0.7071067811865476"}, {41, "1"}, {10, "10"}, {20, "0"}, {10, "10"}, {20, "10"}, {10, "0"}, {20, "10"}, {10, "-10"}, {20, "10"}, {10, "-10"}, {20, "0"}});
    const QByteArray close = g({{0, "LINE"}, {10, "-10"}, {20, "0"}, {11, "10"}, {21, "0"}});
    {
        Drawing2D d;
        DxfReport r;
        CHECK(d.loadDxf(dxf("4", "", half + close), nullptr, 0.01, &r));
        CHECK(d.items.size() == 1 && d.items[0].closed && r.unitName.isEmpty() && r.skipped.isEmpty());
        CHECK(near(std::abs(d.items[0].signedArea()), 157.08, 0.4));
        for (const QPointF &q : d.items[0].pts) CHECK(near(q.y(), 0, 1e-6) || near(std::hypot(q.x(), q.y()), 10, 1e-6));
        // inç: 25,4 kat; geri ölçekleme
        CHECK(d.loadDxf(dxf("1", "", half + close), nullptr, 0.01, &r));
        QPointF a, b;
        d.bounds(a, b);
        CHECK(near(b.x() - a.x(), 508, 1e-6) && near(r.unit, 25.4) && r.unitName == QStringLiteral("inç"));
        d.scale(1 / r.unit);
        d.bounds(a, b);
        CHECK(near(b.x() - a.x(), 20, 1e-6));
    }
    {
        Drawing2D d;
        DxfReport r;
        CHECK(d.loadDxf(dxf("4", "", g({{0, "ELLIPSE"}, {10, "5"}, {20, "5"}, {11, "0"}, {21, "20"}, {40, "0.5"}, {41, "0"}, {42, "6.283185307179586"}}) +
                                          g({{0, "REGION"}}) + g({{0, "MTEXT"}, {1, "yazi"}})), nullptr, 0.01, &r));
        CHECK(d.items.size() == 1 && d.items[0].closed && near(std::abs(d.items[0].signedArea()), 628.32, 1.5));
        CHECK(r.skipped.size() == 1 && r.skipped.first() == 1);
        // Yalnız geçiş noktası olan spline noktalardan geçer
        CHECK(d.loadDxf(dxf("4", "", g({{0, "SPLINE"}, {71, "3"}, {11, "0"}, {21, "0"}, {11, "10"}, {21, "5"}, {11, "20"}, {21, "0"}}))));
        double best = 1e9;
        for (const QPointF &q : d.items.at(0).pts) best = std::min(best, std::hypot(q.x() - 10, q.y() - 5));
        CHECK(best < 1e-9 && !d.items[0].closed && d.items[0].pts.size() > 8);
    }
    {
        // Blok: 90 derece dönük, 2 kat, 2 sütun; içinde daire ve başka blok
        const QByteArray blk = g({{0, "BLOCK"}, {2, "ic"}, {10, "0"}, {20, "0"}, {0, "CIRCLE"}, {10, "1"}, {20, "0"}, {40, "1"}, {0, "ENDBLK"}}) +
                               g({{0, "BLOCK"}, {2, "Dis"}, {10, "5"}, {20, "0"}, {0, "INSERT"}, {2, "IC"}, {10, "10"}, {20, "0"}, {0, "ENDBLK"}});
        Drawing2D d;
        DxfReport r;
        CHECK(d.loadDxf(dxf("0", blk, g({{0, "INSERT"}, {2, "DIS"}, {10, "100"}, {20, "50"}, {41, "2"}, {42, "2"}, {50, "90"}, {70, "2"}, {44, "30"}})), nullptr, 0.01, &r));
        CHECK(d.items.size() == 2 && r.skipped.isEmpty());
        for (const Polyline2D &p : d.items) CHECK(p.isCircle && near(p.diameter, 4) && near(p.center.x(), 100) && (near(p.center.y(), 62) || near(p.center.y(), 92)));
        // Eni boyu farklı ölçek daireyi elips yapar
        CHECK(d.loadDxf(dxf("0", blk, g({{0, "INSERT"}, {2, "IC"}, {10, "0"}, {20, "0"}, {41, "3"}, {42, "1"}}))));
        CHECK(d.items.size() == 1 && !d.items[0].isCircle && near(std::abs(d.items[0].signedArea()), 3 * 3.14159, 0.1));
        CHECK(!d.loadDxf(dxf("0", "", g({{0, "INSERT"}, {2, "YOK"}, {10, "0"}, {20, "0"}})), nullptr, 0.01, &r) && r.skipped.value(QStringLiteral("blok")) == 1);
        // Ters yüzden çizilmiş yay X'te aynalanır
        CHECK(d.loadDxf(dxf("0", "", g({{0, "ARC"}, {10, "10"}, {20, "0"}, {40, "5"}, {50, "0"}, {51, "90"}, {230, "-1"}}))));
        CHECK(near(d.items.at(0).pts.front().x(), -15) && near(d.items[0].pts.back().y(), 5) && near(d.items[0].pts.back().x(), -10));
    }
    // T kanallı parça, 5 mm düz çıkış: kanal ağzındaki köşe kesilmemeli
    {
        const Mesh m = makeTestPart(TestPart(6), 0.5);
        const auto feats = filterFeatures(recognizeFeatures(m), FeatureSearchOptions());
        ToolLibrary lib = ToolLibrary::defaults();
        MachiningContext x;
        x.mesh = &m;
        x.model = x.stock = m.bounds();
        x.stock.min -= QVector3D(2, 2, 0);
        x.stock.max += QVector3D(2, 2, 1);
        x.tools = &lib;
        x.features = &feats;
        Operation o;
        o.type = OpType::ZConstFinish;
        o.p = defaultParams(o.type, x);
        for (const Tool &t : lib.tools)
            if (t.type == ToolType::BallEndMill && near(t.diameter, 6)) o.p.toolNumber = t.number;
        o.p.ecLinks = true;
        o.p.leadType = 1;
        o.p.leadInLength = o.p.leadOutLength = 5;
        o.p.leadInRadius = o.p.leadOutRadius = 0;
        CHECK(computeOperation(o, x));
        const SimResult r = simulate({&o}, x, 0.25);
        if (r.maxGouge > 0.05) std::fprintf(stderr, "düz çıkış oyması %.3f\n", r.maxGouge);
        CHECK(r.maxGouge < 0.05);
    }
}

// İş arşivi: klasör adları, yarım kayıt, arama, eski kaydın durması
static void testArchive(const QString &dir) {
    using namespace archive;
    CHECK(safeName(QStringLiteral(" A/B:C*. ")) == QStringLiteral("A-B-C-"));
    CHECK(safeName(QStringLiteral("con")) == QStringLiteral("_con") && safeName(QStringLiteral("..")) == QStringLiteral("_") && safeName(QStringLiteral("Çelik İş")) == QStringLiteral("Çelik İş"));
    const QString r = dir + QStringLiteral("/arşiv");
    auto put = [&](const Info &i, const char *text, bool good = true) {
        Save s;
        QString err;
        const bool ok = store(r, i, QStringLiteral("0.90.0"), [&](const QString &d) {
            Written w;
            QFile f(d + QStringLiteral("/p.fcam"));
            if (f.open(QIODevice::WriteOnly)) f.write(text);
            w.project = QStringLiteral("p.fcam");
            if (!good) w.error = QStringLiteral("disk dolu");
            return w;
        }, &s, &err);
        CHECK(ok == good && (good || err == QStringLiteral("disk dolu")));
        return s;
    };
    const Info a{QStringLiteral("Işık Kalıp"), QStringLiteral("KP-12/3"), QStringLiteral("A"), QStringLiteral("plaka"), QStringLiteral("ilk hali"), QStringLiteral("freze")};
    Info b = a, c = a;
    b.note = QStringLiteral("cep derinleşti");
    c.customer = QString(), c.part = QStringLiteral("mil"), c.program = QStringLiteral("torna");
    const Save s1 = put(a, "bir"), s2 = put(b, "iki");
    put(c, "uc");
    put(a, "yarim", false);
    CHECK(s1.dir != s2.dir);
    QFile first(s1.dir + QStringLiteral("/p.fcam"));
    CHECK(first.open(QIODevice::ReadOnly) && first.readAll() == "bir");
    const std::vector<Job> all = scan(r);
    CHECK(all.size() == 2 && scan(r, QStringLiteral("torna")).size() == 1);
    const std::vector<Job> mill = scan(r, QStringLiteral("freze"));
    CHECK(mill.size() == 1 && mill[0].saves.size() == 2 && mill[0].saves[0].info.note == b.note && mill[0].info.part == a.part);
    CHECK(filter(all, QStringLiteral("ışık kp-12")).size() == 1 && filter(all, QStringLiteral("DERİNLEŞTİ")).size() == 1 && filter(all, QStringLiteral("ışık mil")).empty() && filter(all, QString()).size() == 2);
    CHECK(scan(dir + QStringLiteral("/yok")).empty());
}

// Hata bildirimi zip'i: başlıklar, CRC ve sıkıştırma
static void testZip() {
    const QByteArray big = QByteArray("takim yolu ").repeated(5000);
    const QByteArray z = zipfile::pack({{QStringLiteral("açıklama.txt"), QByteArray("abc")}, {QStringLiteral("b.bin"), big}, {QStringLiteral("bos"), QByteArray()}});
    CHECK(z.startsWith("PK\3\4") && z.size() < big.size() / 4);
    CHECK(quint32(qFromLittleEndian<quint32>(z.constData() + 14)) == 0x352441C2u);  // crc32("abc")
    const qsizetype end = z.lastIndexOf("PK\5\6");
    CHECK(end == z.size() - 22 && qFromLittleEndian<quint16>(z.constData() + end + 10) == 3 && z.mid(qFromLittleEndian<quint32>(z.constData() + end + 16), 4) == "PK\1\2");
    if (const QString out = qEnvironmentVariable("FURCAM_ZIPOUT"); !out.isEmpty()) {
        QFile f(out);
        CHECK(f.open(QIODevice::WriteOnly) && f.write(z) == z.size());
    }
}

// Simülasyon: çıkıntı altındaki boşluk ve hassas bölge
static void testSimV089() {
    ToolLibrary lib;
    auto tool = [&](int n, ToolType type, double d, double flute, double neck) {
        Tool t;
        t.number = n, t.type = type, t.diameter = d, t.fluteLength = flute, t.smallDiameter = neck, t.shankDiameter = 8, t.stickout = 80;
        lib.tools.push_back(t);
    };
    tool(1, ToolType::FlatEndMill, 12, 40, 0);
    tool(2, ToolType::TSlot, 20, 6, 8);
    tool(3, ToolType::BallEndMill, 10, 30, 0);
    tool(4, ToolType::Lollipop, 16, 16, 5);
    MachiningContext ctx;
    ctx.tools = &lib;
    ctx.stock.min = {0, 0, 0};
    ctx.stock.max = {60, 50, 30};
    ctx.stock.valid = true;
    ctx.model = ctx.stock;
    auto op = [](int t, std::vector<QVector3D> pts) {
        Operation o;
        o.p.toolNumber = t;
        for (const QVector3D &p : pts) {
            Move m;
            m.type = o.path.moves.empty() ? Move::Rapid : Move::Feed;
            m.p = p;
            o.path.moves.push_back(m);
        }
        return o;
    };
    // Ağın yatay yüzlerinden hacim: çatlak, ters yüz ya da çizilmeyen tavan varsa tutmaz
    auto meshVolume = [](const Mesh &m) {
        double v = 0;
        for (const Triangle &t : m.triangles) {
            const QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]) * 0.5f;
            v += n.z() * (t.v[0].z() + t.v[1].z() + t.v[2].z()) / 3.0;
        }
        return v / 1000;
    };
    const double block = 60 * 50 * 30 / 1000.0;
    const Operation mouth = op(1, {{-20, 25, 10}, {80, 25, 10}});
    // Boydan boya T kanal
    const Operation tee = op(2, {{-20, 25, 10}, {80, 25, 10}});
    const double want = (12 * 20 + 8 * 6) * 60 / 1000.0;
    for (double res : {0.5, 0.2}) {
        const SimResult r = simulate({&mouth, &tee}, ctx, res);
        std::printf("  T kanal %.1f: kalkan %.2f (beklenen %.2f), ağ hacmi %.2f / %.2f, sap %d\n", res, r.removedVolume, want, meshVolume(r.mesh), block - want, r.shankCollisions);
        CHECK(std::abs(r.removedVolume - want) < want * 0.06 * res / 0.2);
        CHECK(std::abs(meshVolume(r.mesh) - (block - r.removedVolume)) < want * 0.08 * res / 0.2);
        CHECK(r.shankCollisions == 0 && r.rapidCollisions == 0);
        CHECK(std::abs(r.stock.sample(30, 33) - 30) < 0.01);  // çıkıntının üstü duruyor
    }
    // Kütüğün içinde biten kanal, sonra çıkıntı frezelenince boşluk açılır
    const Operation shortTee = op(2, {{-20, 25, 10}, {30, 25, 10}}), shave = op(1, {{-20, 37, 12}, {80, 37, 12}});
    {
        const SimResult a = simulate({&mouth, &shortTee}, ctx, 0.2);
        CHECK(std::abs(meshVolume(a.mesh) - (block - a.removedVolume)) < 0.6);
        const SimResult b = simulate({&mouth, &shortTee, &shave}, ctx, 0.2);
        CHECK(std::abs(b.stock.sample(15, 33) - 10) < 0.01 && std::abs(b.stock.sample(50, 33) - 12) < 0.01);
        CHECK(std::abs(meshVolume(b.mesh) - (block - b.removedVolume)) < 0.6);
        // Oynatma aynı boşluğu gösterir, geri sarınca kapanır
        SimPlayback play({&mouth, &shortTee}, ctx, 0.5);
        play.seek(play.totalLength());
        const double full = meshVolume(play.stockMesh());
        CHECK(std::abs(full - (block - a.removedVolume)) < 1.0);
        play.seek(0);
        CHECK(std::abs(meshVolume(play.stockMesh()) - block) < 0.01);
        play.seek(play.totalLength());
        CHECK(std::abs(meshVolume(play.stockMesh()) - full) < 1e-3);
    }
    {   // lolipop: boşluğun kesiti dairedir
        const Operation lol = op(4, {{-20, 25, 6}, {80, 25, 6}});
        const SimResult r = simulate({&mouth, &lol}, ctx, 0.2);
        double area = 12 * 20;
        for (double y = 0; y < 8; y += 0.001) {
            const double h = std::sqrt(64 - y * y), lo = 14 - h, hi = 14 + h;
            area += 2 * 0.001 * (y < 6 ? std::max(0.0, 10 - lo) : hi - lo);
        }
        std::printf("  lolipop: %.2f, beklenen %.2f\n", r.removedVolume, area * 0.06);
        CHECK(std::abs(r.removedVolume - area * 0.06) < 0.5);
    }
    // Hassas bölge: küre ucun bıraktığı iz ve eğimli hareket formülle aynı
    {
        std::vector<QVector3D> pts;
        for (int k = 0; k <= 60; ++k) pts.push_back({k % 2 ? 70.f : -10.f, 10 + k * 0.5f, 20}), pts.push_back({k % 2 ? -10.f : 70.f, 10 + k * 0.5f, 20});
        const Operation rows = op(3, pts);
        const SimResult r = simulateRegion({&rows}, ctx, QPointF(30, 25), 10);
        const auto z = std::minmax_element(r.stock.z.begin(), r.stock.z.end());
        const double cusp = 5 - std::sqrt(25 - 0.0625);
        std::printf("  küre izi: %.5f, beklenen %.5f, ızgara %.3f\n", *z.second - *z.first, cusp, r.stock.res);
        CHECK(std::abs(r.stock.res - 0.01) < 1e-9 && std::abs(*z.first - 20) < 1e-4 && std::abs(*z.second - *z.first - cusp) < 2e-4);
        CHECK(std::abs(meshVolume(r.mesh) - (3.0 - r.removedVolume)) < 0.01);
        const Operation ramp = op(3, {{-10, 25, 25}, {70, 25, 5}});
        const SimResult s = simulateRegion({&ramp}, ctx, QPointF(30, 25), 5);
        const double slope = -20.0 / 80;
        for (double x : {28.0, 30.0, 32.0}) CHECK(std::abs(s.stock.sample(x, 25) - (25 + (x + 10) * slope + 5 - 5 * std::sqrt(1 + slope * slope))) < 1e-3);
        // T kanalda bütün parça simülasyonuyla aynı hacim
        const SimResult t = simulateRegion({&mouth, &tee}, ctx, QPointF(30, 25), 40);
        std::printf("  bölge T kanal: %.3f / %.3f, ağ %.3f\n", t.removedVolume, want * 40 / 60, meshVolume(t.mesh));
        CHECK(std::abs(t.removedVolume - want * 40 / 60) < 0.1 && std::abs(meshVolume(t.mesh) - (48 - t.removedVolume)) < 0.15);
        CHECK(simulateRegion({&ramp}, ctx, QPointF(200, 25), 5).mesh.empty());
        const SimResult c = simulateRegion({&rows}, ctx, QPointF(30, 25), 10, [](double) { return false; });
        CHECK(c.cancelled);
    }
    // Gerçek parçada: bitirme yolundan sonra dalma yok, kalan bütün parçadakinden fazla değil
    {
        const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
        ToolLibrary all = ToolLibrary::defaults();
        MachiningContext c;
        c.mesh = &m, c.tools = &all, c.model = m.bounds(), c.stock = c.model;
        c.stock.max += QVector3D(0, 0, 1);
        int ball = 0;
        for (const Tool &t : all.tools)
            if (t.type == ToolType::BallEndMill && (!ball || t.diameter > all.find(ball)->diameter)) ball = t.number;
        Operation fin;
        fin.type = OpType::ParallelFinish;
        fin.p = defaultParams(fin.type, c);
        fin.p.toolNumber = ball;
        CHECK(computeOperation(fin, c));
        const QVector3D mid = c.model.center();
        const auto t0 = std::chrono::steady_clock::now();
        const SimResult r = simulateRegion({&fin}, c, QPointF(mid.x(), mid.y()), 20);
        std::printf("  kalıp 20 mm: %.2f sn, %zu hareket, dalma %.4f (%d), kalan %.3f\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), fin.path.moves.size(), r.maxGouge, r.gougeCells, r.maxRemaining);
        CHECK(r.hasModel && r.maxGouge < 0.06);
    }
}

// Yüzey seçerek işleme: yol yalnız seçilen yüzeylere değer, korunan yüzeye yaklaşmaz
static void testFacesV088() {
    ToolLibrary lib = ToolLibrary::defaults();
    int ball = 0, flat = 2;
    for (const Tool &t : lib.tools)
        if (t.type == ToolType::BallEndMill && (!ball || t.diameter > lib.find(ball)->diameter)) ball = t.number;
    CHECK(ball > 0);
    const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
    const std::vector<int> ids = facesel::faceIds(m);
    const std::vector<facesel::Face> faces = facesel::describe(m, ids);
    std::printf("  yüzey: %zu üçgen, %zu yüzey\n", m.triangles.size(), faces.size());
    CHECK(faces.size() > 8 && faces.size() < 200);
    // Cebin tabanı: yukarı bakan, üstten aşağıda en büyük yüzey
    int floor = -1, top = -1;
    for (size_t k = 0; k < faces.size(); ++k) {
        if (faces[k].normal.z() < 0.99f) continue;
        const bool up = faces[k].center.z() > m.bounds().max.z() - 0.01f;
        int &best = up ? top : floor;
        if (best < 0 || faces[k].area > faces[size_t(best)].area) best = int(k);
    }
    CHECK(floor >= 0 && top >= 0);
    // Tabana bitişik cep duvarları
    std::vector<int> walls;
    for (size_t k = 0; k < faces.size(); ++k)
        if (std::abs(faces[k].normal.z()) < 0.01f && std::abs(faces[k].box.min.z() - faces[size_t(floor)].center.z()) < 0.01f &&
            faces[k].center.x() > faces[size_t(floor)].box.min.x() - 1 && faces[k].center.x() < faces[size_t(floor)].box.max.x() + 1 &&
            faces[k].center.y() > faces[size_t(floor)].box.min.y() - 1 && faces[k].center.y() < faces[size_t(floor)].box.max.y() + 1)
            walls.push_back(int(k));
    CHECK(!walls.empty());
    MachiningContext c;
    c.mesh = &m;
    c.tools = &lib;
    c.model = m.bounds();
    Stock st;
    st.offsetXY = 2;
    st.offsetTop = 1;
    c.stock = st.box(c.model);
    auto run = [&](OpType t, int tool, std::vector<int> f, std::vector<int> g, bool ec = false) {
        Operation op;
        op.type = t;
        op.p = defaultParams(t, c);
        op.p.toolNumber = tool;
        op.p.allowance = 0;
        op.p.resolution = 0.2;
        op.p.stepOverPct = 10;
        op.p.stepDown = 1;
        op.p.ecLinks = ec;
        op.p.faces = std::move(f);
        op.p.guardFaces = std::move(g);
        const bool ok = computeOperation(op, c);
        if (!ok) std::printf("    %s: %s\n", qPrintable(op.typeName()), qPrintable(op.warnings.join(" / ")));
        CHECK(ok);
        return op;
    };
    auto cutBox = [](const Operation &op) {
        Bounds b;
        for (size_t k = 1; k < op.path.moves.size(); ++k)
            if (op.path.moves[k].type != Move::Rapid) b.expand(op.path.moves[k].p);
        return b;
    };
    const Bounds &fb = faces[size_t(floor)].box;
    const float R = float(lib.find(ball)->diameter / 2);
    for (bool ec : {false, true}) {
        const Operation all = run(OpType::ParallelFinish, ball, {}, {}, ec), part = run(OpType::ParallelFinish, ball, {floor}, {}, ec);
        const Bounds b = cutBox(part);
        std::printf("  paralel (pencere %d): tüm model %.0f mm, cep tabanı %.0f mm, hızlı %.0f mm\n", int(ec), all.path.feedLength(), part.path.feedLength(), part.path.rapidLength());
        CHECK(part.path.feedLength() < 0.6 * all.path.feedLength() && part.path.feedLength() > 100);
        CHECK(b.min.x() > fb.min.x() - 0.5f && b.max.x() < fb.max.x() + 0.5f && b.min.y() > fb.min.y() - 0.5f && b.max.y() < fb.max.y() + 0.5f);
        CHECK(simulate({&part}, c, 0.4).gougeCells == 0);
        // Taban, seçimli yolda da baştan başa işlenir
        double got = 0;
        for (size_t k = 1; k < part.path.moves.size(); ++k)
            if (part.path.moves[k].type != Move::Rapid) got = std::max(got, double(part.path.moves[k].p.x()));
        CHECK(got > fb.max.x() - R - 1.5f);
    }
    // Dik duvar: Z seviye yalnız cep duvarlarını döner
    const Operation wall = run(OpType::ZConstFinish, flat, walls, {});
    const Bounds wb = cutBox(wall);
    std::printf("  Z seviye duvar: %zu yüzey, %.0f mm\n", walls.size(), wall.path.feedLength());
    CHECK(wb.min.x() > fb.min.x() - 1 && wb.max.x() < fb.max.x() + 1 && wb.min.y() > fb.min.y() - 1 && wb.max.y() < fb.max.y() + 1);
    CHECK(wb.min.z() < fb.center().z() + 1.1f);
    // Korunan duvar: taban işlenirken takım duvarlara 1 mm'den fazla yaklaşmaz
    Operation keep;
    keep.type = OpType::ParallelFinish;
    keep.p = run(OpType::ParallelFinish, ball, {floor}, {}).p;
    keep.p.guardFaces = walls;
    keep.p.guardClear = 1.0;
    CHECK(computeOperation(keep, c));
    const Bounds kb = cutBox(keep);
    CHECK(kb.min.x() > fb.min.x() + R + 0.95f && kb.max.x() < fb.max.x() - R - 0.95f && kb.min.y() > fb.min.y() + R + 0.95f && kb.max.y() < fb.max.y() - R - 0.95f);
    // Kaybolan yüzey: yol tüm modele yayılmaz
    Operation lost = keep;
    lost.p.faces = {-1};
    CHECK(!computeOperation(lost, c) && lost.path.moves.empty());
    // Yeni modelde yüzey numarası değişse de aynı yüzey bulunur
    const Mesh m2 = makeRevisedMoldPlate();
    const auto faces2 = facesel::describe(m2, facesel::faceIds(m2));
    const std::vector<int> now = facesel::remap({floor}, faces, faces2);
    CHECK(now.size() == 1 && now[0] >= 0 && (faces2[size_t(now[0])].center - faces[size_t(floor)].center).length() < 3.5f);
    CHECK(facesel::remap({}, faces, faces2).empty());
    CHECK(facesel::remap({int(faces.size()) + 5}, faces, faces2) == std::vector<int>{-1});
}

static void testProjectFile() {
    // Proje dosyası: kaydet / aç sonrası ayarlar, takım yolları ve G-kod birebir aynı
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    Drawing2D dw;
    Polyline2D pl;
    pl.pts = {QPointF(0, 0), QPointF(50, 0), QPointF(50, 30), QPointF(0, 30)};
    pl.closed = true;
    pl.layer = QStringLiteral("KATMAN");
    dw.items.push_back(pl);
    Polyline2D c;
    c.isCircle = true;
    c.center = QPointF(10, 10);
    c.diameter = 8;
    c.pts = {QPointF(14, 10), QPointF(10, 14), QPointF(6, 10), QPointF(10, 6)};
    c.closed = true;
    dw.items.push_back(c);
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    ProjectData d;
    d.mesh = m;
    d.mesh.name = QStringLiteral("yarimkure");
    d.drawing = dw;
    d.tools = lib;
    d.stock.offsetXY = 3.5;
    d.stock.useCustom = true;
    d.stock.customPoint = QVector3D(1, 2, 3);
    d.material = 3;
    d.maxRpm = 9000;
    Operation a;
    a.type = OpType::ZLevelRough;
    a.name = QStringLiteral("kaba ğüşiöç");
    a.p = defaultParams(a.type, ctx);
    a.p.toolNumber = 2;
    a.p.stepDown = 4;
    CHECK(computeOperation(a, ctx));
    a.p.features = {1, 3};
    a.p.fixtures.push_back({1, 2, 3, 4, 5});
    a.p.text = QStringLiteral("Yazı");
    a.dirty = false;
    Operation b;
    b.type = OpType::Drilling;
    b.name = QStringLiteral("delik");
    b.p = defaultParams(b.type, ctx);
    b.path.cycles.push_back({});
    b.path.cycles[0].holes = {QPointF(1, 2), QPointF(3, 4)};
    b.path.cycles[0].dias = {5, 6};
    b.path.cycles[0].tapRigid = 1;
    b.path.codes.push_back({0, QStringLiteral("M8")});
    b.path.notes << QStringLiteral("not");
    b.path.levelStarts = {0, 5};
    b.path.preDrill.push_back(QVector3D(1, 1, -5));
    b.dirty = false;
    d.ops = {a, b};
    const QString path = QDir::temp().filePath(QStringLiteral("furcam_test.fcam"));
    QString err;
    CHECK(saveProject(path, d, &err));
    {
        // Önizleme resmi: parça çizilir, köşeler saydam kalır; DLL'in okuduğu ham dosya boyutu tutar
        const QImage th = thumb::forFile(path, 96, &err);
        CHECK(th.width() == 96 && th.height() == 96);
        CHECK(!th.isNull() && qAlpha(th.pixel(48, 48)) == 255 && qAlpha(th.pixel(0, 0)) == 0);
        const QString raw = QDir::temp().filePath(QStringLiteral("furcam_test.fcth"));
        CHECK(thumb::runCommand(path, raw, 96) == 0);
        CHECK(QFileInfo(raw).size() == 12 + 96 * 96 * 4);
        QFile::remove(raw);
        CHECK(thumb::runCommand(QStringLiteral("/yok/yok.fcam"), raw, 96) != 0);
    }
    ProjectData r;
    CHECK(loadProject(path, r, &err));
    if (!err.isEmpty()) std::fprintf(stderr, "proje: %s\n", qPrintable(err));
    CHECK(r.mesh.triangles.size() == m.triangles.size());
    CHECK(r.mesh.name == d.mesh.name);
    CHECK(r.drawing.items.size() == 2 && r.drawing.items[0].layer == QStringLiteral("KATMAN") && r.drawing.items[1].isCircle && r.drawing.items[1].diameter == 8);
    CHECK(r.tools.tools.size() == lib.tools.size());
    CHECK(r.stock.offsetXY == 3.5 && r.stock.useCustom && r.stock.customPoint == QVector3D(1, 2, 3));
    CHECK(r.material == 3 && r.maxRpm == 9000);
    CHECK(r.ops.size() == 2);
    CHECK(r.ops[0].name == a.name && r.ops[0].type == a.type && !r.ops[0].dirty);
    CHECK(opParamsToJson(r.ops[0].p) == opParamsToJson(a.p));
    CHECK(r.ops[0].p.features == a.p.features && r.ops[0].p.fixtures.size() == 1 && r.ops[0].p.fixtures[0].top == 5);
    CHECK(r.ops[0].path.moves.size() == a.path.moves.size());
    bool same = true;
    for (size_t k = 0; k < a.path.moves.size() && k < r.ops[0].path.moves.size(); ++k)
        same = same && a.path.moves[k].p == r.ops[0].path.moves[k].p && a.path.moves[k].type == r.ops[0].path.moves[k].type &&
               a.path.moves[k].feedPct == r.ops[0].path.moves[k].feedPct;
    CHECK(same);
    const DrillCycle &rc = r.ops[1].path.cycles.at(0);
    CHECK(rc.holes.size() == 2 && rc.dias[1] == 6 && rc.tapRigid == 1);
    CHECK(r.ops[1].path.codes.size() == 1 && r.ops[1].path.codes[0].second == QStringLiteral("M8"));
    CHECK(r.ops[1].path.notes == b.path.notes && r.ops[1].path.levelStarts == b.path.levelStarts && r.ops[1].path.preDrill.size() == 1);
    PostOptions po;
    const QString g1 = postMitsubishiM80({&d.ops[0]}, lib, po), g2 = postMitsubishiM80({&r.ops[0]}, r.tools, po);
    CHECK(!g1.isEmpty() && g1 == g2);
    // Bozuk / yabancı dosya reddedilir
    {
        QFile f(path);
        f.open(QIODevice::WriteOnly);
        f.write("merhaba");
    }
    ProjectData bad;
    CHECK(!loadProject(path, bad, &err));
    QFile::remove(path);
    std::printf("  proje: %d ayar alanı, %zu hareket, G-kod %lld karakter aynı\n", opParamsFieldCount(), a.path.moves.size(), (long long)g1.size());
}

static void testScallopEc() {
    const Mesh m = makeTestPart(TestPart::HemisphereCavity, 1.0);
    ToolLibrary lib = ToolLibrary::defaults();
    const MachiningContext ctx = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    int runNo = 0;
    auto make = [&](const std::function<void(OpParams &)> &f) {
        ++runNo;
        Operation o;
        o.type = OpType::Scallop;
        o.name = "sabit";
        o.p = defaultParams(OpType::Scallop, ctx);
        o.p.toolNumber = 4;  // D6 küre
        o.p.stepOverPct = 20;
        o.p.resolution = 0.01;
        o.p.leadType = 0;
        o.p.ecLinks = true;
        f(o.p);
        const bool ok = computeOperation(o, ctx);
        CHECK(ok);
        if (!ok) for (const QString &w : o.warnings) std::fprintf(stderr, "  sabit #%d: %s\n", runNo, qPrintable(w));
        const SimResult r = simulate({&o}, ctx, 0.5);
        if (r.maxGouge >= 0.1 || r.rapidCollisions != 0) std::fprintf(stderr, "  sabit #%d: oyma %.3f mm, G00 carpma %d\n", runNo, r.maxGouge, r.rapidCollisions);
        CHECK(r.maxGouge < 0.1);
        CHECK(r.rapidCollisions == 0);
        return o;
    };
    // Merkez çevresinde dönülen toplam açı (tur): aynı yönlü halkalar +, ters yönlü -
    auto turns = [&m](const Operation &o) {
        const QVector3D c0 = (m.bounds().min + m.bounds().max) / 2;
        double a = 0;
        for (size_t k = 1; k < o.path.moves.size(); ++k) {
            const Move &p0 = o.path.moves[k - 1], &p1 = o.path.moves[k];
            if (p1.type != Move::Feed) continue;
            const double a0 = std::atan2(p0.p.y() - c0.y(), p0.p.x() - c0.x()), a1 = std::atan2(p1.p.y() - c0.y(), p1.p.x() - c0.x());
            double d = a1 - a0;
            while (d > kPiT) d -= 2 * kPiT;
            while (d < -kPiT) d += 2 * kPiT;
            a += d;
        }
        return a / (2 * kPiT);
    };
    auto firstFeed = [](const Operation &o) {
        for (const Move &mv : o.path.moves)
            if (mv.type == Move::Feed) return mv.p;
        return QVector3D();
    };
    const Operation base = make([](OpParams &) {});
    const QVector3D c = (m.bounds().min + m.bounds().max) / 2;
    std::fprintf(stderr, "  sabit: %zu hareket, %.0f mm\n", base.path.moves.size(), feedLen(base));
    // 3D sabit aralık: dik duvarlı oyukta halkalar XY'de duvarda sık, tabanda seyrek olmalı -> düz paralelden uzun yol
    CHECK(feedLen(base) > 500);
    // Yön: dışarıdan içeri (varsayılan) ilk kesim kenarda, içeriden dışarı ilk kesim ortaya yakın
    {
        const Operation in = make([](OpParams &q) { q.insideOut = true; });
        const QVector3D a = firstFeed(base), b = firstFeed(in);
        CHECK(std::hypot(b.x() - c.x(), b.y() - c.y()) + 10 < std::hypot(a.x() - c.x(), a.y() - c.y()));
    }
    // İşleme yönü: aynı yönlü saat yönünün tersi (+), ters yönlü saat yönü (-)
    const double tb = turns(base), tr = turns(make([](OpParams &q) { q.cutDir = 1; })), tm = turns(make([](OpParams &q) { q.cutDir = 2; }));
    std::fprintf(stderr, "  sabit: tur %.1f / %.1f / %.1f\n", tb, tr, tm);
    CHECK(tb > 5);
    CHECK(tr < -5);
    CHECK(std::abs(tm) < tb * 0.3);
    // Yana kayma / talaş yüksekliği
    CHECK(feedLen(make([](OpParams &q) { q.stepOverPct = 10; })) > feedLen(base) * 1.6);
    CHECK(feedLen(make([](OpParams &q) { q.scallopHeight = 0.005; })) > feedLen(base) * 1.5);
    // Paso adedi: yalnız sınırdan 3 halka
    CHECK(feedLen(make([](OpParams &q) { q.passes = 3; })) < feedLen(base) * 0.5);
    // Temas açısı: yalnız dik yüzeyler -> daha kısa
    CHECK(feedLen(make([](OpParams &q) { q.contactMin = 30; })) < feedLen(base) * 0.8);
    // Kesme derinliği: en alçak kesim sınırda
    {
        const double mid = (m.bounds().min.z() + m.bounds().max.z()) / 2;
        const Operation lim = make([mid](OpParams &q) { q.limitBottom = true; q.bottomZ = mid; });
        double zmin = 1e9;
        for (const Move &mv : lim.path.moves) if (mv.type == Move::Feed) zmin = std::min<double>(zmin, mv.p.z());
        CHECK(zmin >= mid - 0.01);
    }
    // Başlangıç derinliği: üst kısım işlenmez
    {
        const double hi = m.bounds().max.z() - 5;
        const Operation top = make([hi](OpParams &q) { q.useStockTop = false; q.topZ = hi; });
        double zmax = -1e9;
        for (const Move &mv : top.path.moves) if (mv.type == Move::Feed) zmax = std::max<double>(zmax, mv.p.z());
        CHECK(zmax <= hi + 0.05);
    }
    // Ofset ve 3D dikey ofset
    {
        const Operation a = make([](OpParams &q) { q.allowance = 0.5; });
        const Operation b = make([](OpParams &q) { q.allowance = 0.5; q.offset3D = true; });
        CHECK(minCutZ(a) > minCutZ(base) + 0.4);
        CHECK(std::abs(feedLen(a) - feedLen(b)) > 0.5);
    }
    // Tolerans: kaba toleransta daha az nokta
    CHECK(make([](OpParams &q) { q.resolution = 0.2; }).path.moves.size() < base.path.moves.size());
    // Çıkıntıyı kırp
    CHECK(feedLen(make([](OpParams &q) { q.clipOverhang = true; })) <= feedLen(base) + 1);
    // Yaklaşma ve bağlantılar
    CHECK(make([](OpParams &q) { q.leadType = 1; q.leadInRadius = q.leadOutRadius = 2; }).path.moves.size() > base.path.moves.size());
    make([](OpParams &q) { q.longLink = 1; q.shortLink = 2; });
    // Spline çıktısı: sıkı toleransla yaylara oturtulur (düz çizgi çıktısından farklı)
    {
        Operation sp = make([](OpParams &q) { q.ncOutput = 3; });
        Operation ln = base;
        ln.p.ncOutput = 1;
        PostOptions po;
        const int a = int(postMitsubishiM80({&sp}, lib, po).count(QLatin1Char('\n'))), b = int(postMitsubishiM80({&ln}, lib, po).count(QLatin1Char('\n')));
        std::fprintf(stderr, "  sabit: spline %d / dogru %d satir\n", a, b);
        CHECK(a != b);
    }
    std::fprintf(stderr, "  sabit: %d durum\n", runNo);
}

// Standart takım kataloğu: tüm tipler, benzersiz numara, geçerli ölçüler
static void testStandardTools() {
    const ToolLibrary lib = ToolLibrary::standard();
    CHECK(lib.tools.size() > ToolLibrary::defaults().tools.size() + 50);
    std::set<int> nums;
    std::set<int> types;
    for (const Tool &t : lib.tools) {
        CHECK(nums.insert(t.number).second);
        types.insert(int(t.type));
        const QStringList e = t.validate();
        if (!e.isEmpty()) std::fprintf(stderr, "  standart takım %s: %s\n", qPrintable(t.name), qPrintable(e.join("; ")));
        CHECK(e.isEmpty());
    }
    CHECK(types.size() >= 17);
    std::fprintf(stderr, "  standart takımlar: %zu takım, %zu tip\n", lib.tools.size(), types.size());
}


static double regionArea(const lathe::Region &r) {
    double a = 0;
    for (const lathe::Poly &p : r) {
        double s = 0;
        for (size_t i = 0; i < p.size(); ++i) {
            const QPointF &A = p[i], &B = p[(i + 1) % p.size()];
            s += A.x() * B.y() - B.x() * A.y();
        }
        a += 0.5 * s;
    }
    return std::abs(a);
}

static void testLathe() {
    using namespace lathe;
    using lathe::Operation;
    using lathe::SimResult;
    Mesh m = makeTestShaft();
    CHECK(guessAxis(m) == 2);
    Job job;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    const Profile &pr = job.profile;
    CHECK(near(pr.zMin, -80, 1e-3));
    CHECK(near(pr.maxR, 25, 0.01));
    CHECK(near(pr.outerAt(-10), 15, 0.01));
    CHECK(near(pr.outerAt(-62), 21, 0.01));
    CHECK(!pr.inner.empty());
    CHECK(near(pr.innerAt(-10), 8, 0.01));
    CHECK(near(pr.innerAt(-60), 0, 0.01));
    std::fprintf(stderr, "torna profil: dis %zu nokta, ic %zu nokta\n", pr.outer.size(), pr.inner.size());
    // 2D çizimden (yarım profil, eksen Y=0, alın sağda) aynı profil
    {
        Drawing2D d;
        Polyline2D pl;
        pl.closed = true;
        for (const QPointF &q : pr.section()) pl.pts.emplace_back(q.x() + 100, q.y());
        d.items.push_back(pl);
        Profile p2;
        ProfileSetup su;
        su.drawAxis = 0;
        CHECK(extractProfile2D(d, su, p2, &err));
        CHECK(near(p2.zMin, -80, 1e-3));
        CHECK(near(p2.outerAt(-10), 15, 0.01));
        CHECK(near(p2.innerAt(-10), 8, 0.01));
        // tam kesit (simetrik, eksen ortada, 50 yukarıda)
        Drawing2D d2;
        Polyline2D up, dn;
        for (const QPointF &q : pr.outer) { up.pts.emplace_back(q.x(), 50 + q.y()); dn.pts.emplace_back(q.x(), 50 - q.y()); }
        d2.items.push_back(up);
        d2.items.push_back(dn);
        Polyline2D l1, l2;
        l1.pts = {QPointF(0, 50 + pr.outer.front().y()), QPointF(0, 50 - pr.outer.front().y())};
        l2.pts = {QPointF(-80, 50 + pr.outer.back().y()), QPointF(-80, 50 - pr.outer.back().y())};
        d2.items.push_back(l1);
        d2.items.push_back(l2);
        Profile p3;
        ProfileSetup s3;
        CHECK(extractProfile2D(d2, s3, p3, &err));
        CHECK(near(p3.outerAt(-40), pr.outerAt(-40), 0.01));
        CHECK(p3.inner.empty());
    }
    job.stock.diameter = 55;
    job.stock.length = 100;
    job.stock.faceAllow = 1;
    job.stock.grip = 12;
    job.tools = standardTools();
    for (OpKind k : {OpKind::Face, OpKind::CenterDrill, OpKind::Drill, OpKind::RoughOD, OpKind::FinishOD, OpKind::RoughID,
                     OpKind::FinishID, OpKind::GrooveOD, OpKind::ThreadOD, OpKind::Part, OpKind::CDrillAxial})
        job.ops.push_back(makeOperation(k, job));
    for (size_t i = 0; i < job.ops.size(); ++i) {
        Operation &op = job.ops[i];
        if (op.kind == OpKind::ThreadOD) { op.p.threadDia = 30; op.p.threadZ0 = 0; op.p.threadZ1 = -26; }
        const bool ok = compute(op, job, int(i));
        std::fprintf(stderr, "  %s: %zu hareket %s\n", qPrintable(op.title()), op.moves.size(), qPrintable(op.warnings.join("; ")));
        CHECK(ok);
        if (qEnvironmentVariableIsSet("FURCAM_TEST_LATHE") && op.kind == OpKind::GrooveOD)
            for (const lathe::Move &m : op.moves) std::fprintf(stderr, "    %d z%.2f r%.2f\n", int(m.type), m.z, m.r);
    }
    // G71 çevrimi
    job.ops[3].p.useCycle = true;
    compute(job.ops[3], job, 3);
    const SimResult sim = simulate(job);
    for (const QString &w : sim.warnings) std::fprintf(stderr, "  sim: %s\n", qPrintable(w));
    CHECK(sim.gougeArea < 0.05);
    {
        const nc::Program pr = nc::read(postFanuc(job, PostSettings()), nc::Dialect::Lathe);
        // Okunan hareketlerle aynı malzeme kalmalı
        Job j2 = job;
        j2.ops.clear();
        for (const nc::ToolUse &u : pr.tools) {
            Operation o;
            o.p.station = u.number;
            o.name = QStringLiteral("T%1 satir %2").arg(u.number).arg(u.line + 1);
            for (size_t i = u.firstStep; i < u.lastStep; ++i) {
                const nc::Step &st = pr.steps[i];
                if (st.live) continue;
                if (st.type == nc::Step::Thread) o.kind = OpKind::ThreadOD;
                if (o.moves.empty()) o.moves.push_back({lathe::Move::Rapid, double(st.from.x()), double(st.from.z())});
                o.moves.push_back({st.type == nc::Step::Rapid ? lathe::Move::Rapid : st.type == nc::Step::Thread ? lathe::Move::Thread : lathe::Move::Feed, double(st.to.x()), double(st.to.z())});
            }
            j2.ops.push_back(o);
        }
        const SimResult s2 = simulate(j2);
        auto area = [](const lathe::Region &r) { double a = 0; for (const Poly &q : r) a += regionArea({q}); return a; };
        reportNc("torna", pr, std::abs(area(s2.remaining) - area(sim.remaining)));
        for (const QString &w : s2.warnings) std::fprintf(stderr, "  nc sim: %s\n", qPrintable(w));
        CHECK(std::abs(area(s2.remaining) - area(sim.remaining)) < 3.0);
        CHECK(pr.count(nc::Issue::Error) == 0 && pr.count(nc::Issue::Warning) == 0);
    }
    // kalan malzeme ≈ parça (pay yok); parçanın kendisi kesitten büyük olamaz
    const double partA = regionArea(partRegion(job.profile));
    lathe::Region remPart;
    for (const Poly &p : sim.remaining) {
        double zmax = -1e9;
        for (const QPointF &q : p) zmax = std::max(zmax, q.x());
        if (zmax > job.profile.zMin + 0.01) remPart.push_back(p);
    }
    const double remA = regionArea(remPart);
    std::fprintf(stderr, "  parca alani %.2f kalan %.2f\n", partA, remA);
    if (qEnvironmentVariableIsSet("FURCAM_TEST_LATHE"))
        for (const Poly &p : sim.remaining) {
            std::fprintf(stderr, "   kalan poligon %zu:", p.size());
            for (const QPointF &q : p) std::fprintf(stderr, " (%.2f,%.2f)", q.x(), q.y());
            std::fprintf(stderr, "\n");
        }
    CHECK(remA < partA + 0.01 * partA);
    CHECK(remA > partA - 0.02 * partA);  // diş kesimi modelde yok
    CHECK(sim.warnings.isEmpty());
    PostSettings ps;
    QStringList warns;
    const QString nc = postFanuc(job, ps, &warns);
    CHECK(nc.contains("G76 P"));
    CHECK(nc.contains("G74 Z"));
    CHECK(nc.contains("G71 P"));
    CHECK(nc.contains("T0101"));
    CHECK(!nc.contains("G96") && !nc.contains("G50") && nc.contains("G97 S"));
    CHECK(nc.contains("M68"));
    CHECK(nc.contains("M30"));
    CHECK(!nc.contains("nan") && !nc.contains("inf"));
    // Çubuk sürücü + parça tutucu: dayama takımıyla sür, M99 ile başa dön; tutucu kesmede ileri / geri
    {
        PostSettings pb = ps;
        pb.barFeed = true;
        pb.barStopStation = job.ops.front().p.station;
        pb.barStopZ = 1.5;
        pb.barOpenM = "M11";
        pb.barCloseM = "M10";
        pb.partCountM = "M70";
        pb.catcherInM = "M73";
        pb.catcherOutM = "M74";
        QStringList w2;
        const QString nb = postFanuc(job, pb, &w2);
        const int iOpen = nb.indexOf("M11 (AYNA AC)"), iClose = nb.indexOf("M10 (AYNA KAPA)"), iZ = nb.indexOf("G01 Z1.5 F0.5");
        CHECK(iZ > 0 && iOpen > iZ && iClose > iOpen);
        CHECK(nb.contains("M70 (PARCA SAYACI)") && nb.contains("M99") && !nb.contains("M30"));
        const int iIn = nb.indexOf("M73 (PARCA TUTUCU ILERI)"), iOut = nb.indexOf("M74 (PARCA TUTUCU GERI)");
        CHECK(iIn > 0 && iOut > iIn && iOut < iZ);
        pb.barOpenM.clear();  // kod yoksa sürme yazılmaz, uyarı
        w2.clear();
        const QString nc2 = postFanuc(job, pb, &w2);
        CHECK(!nc2.contains("CUBUK SURME") && nc2.contains("M30") && !w2.isEmpty());
        // ayar JSON gidiş-dönüş
        PostSettings back;
        pb.barOpenM = "M11";
        back.fromJson(pb.toJson());
        CHECK(back.barFeed && back.barOpenM == "M11" && back.catcherOutM == "M74" && near(back.barStopZ, 1.5));
    }
    // Kesme kateriyle çubuk çekme + WHILE
    {
        Job jp = job;
        jp.ops.pop_back();  // Kesme son işlem olsun
        Operation &cut = jp.ops.back();
        CHECK(cut.kind == OpKind::Part);
        cut.p.barPull = true;
        cut.p.pullCount = 7;
        const lathe::Tool &ct = *jp.tool(cut.p.station);
        CHECK(ct.refLeft);
        QStringList w;
        const QString n = postFanuc(jp, ps, &w);
        CHECK(w.isEmpty());
        CHECK(n.contains("#100=7 (") && n.contains("#102=0.5 (") && n.contains("WHILE[#101LE#100]DO1") && n.contains("M30"));
        // sıra: gir, son parça denetimi, dur, aç, çek, kapat, devir, kes, say, döngü sonu
        int at = 0;
        for (const char *k : {"WHILE[", "IF[#101GE#100]GOTO90", "M05 (", "G04 X2.", "M11 (AYNA AC)", "G04 X1.5", "G00 Z#102", "M10 (AYNA KAPAT)",
                              "G04 X1.5", "(DEVIR VER)", "G04 X1.", "N90 G01 X", "IF[#101LT#100]THEN #3901=#101", "#101=#101+1", "END1", "M05", "M30"}) {
            const int j = n.indexOf(QLatin1String(k), at);
            CHECK(j >= 0);
            if (j >= 0) at = j + 1;
        }
        // çekmeden sonra döngü sonuna kadar mutlak Z yok
        const int a = n.indexOf("G00 Z#102") + 9;
        CHECK(!n.mid(a, n.indexOf("END1") - a).contains('Z'));
        // giriş yarıçapı
        const double rp = jp.profile.outerAt(jp.profile.zMin + 0.01) - 2.5;
        const QRegularExpressionMatch gm = QRegularExpression(QStringLiteral("X([0-9.]+)( F[0-9.]+)?\nIF\\[")).match(n);
        CHECK(gm.hasMatch() && near(gm.captured(1).toDouble(), 2 * rp, 0.002));
        if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(n));
        // bekleme 0: G04 yok; son parçada çek: IF / N90 yok
        cut.p.pullDwellStop = cut.p.pullDwellOpen = cut.p.pullDwellClose = cut.p.pullDwellStart = 0;
        cut.p.pullLast = true;
        const QString n0 = postFanuc(jp, ps, nullptr);
        const int c0 = n0.indexOf("M05 (AYNA DURDUR)");
        CHECK(c0 > 0 && !n0.mid(c0).contains("G04") && !n0.contains("GOTO") && !n0.contains("N90"));
        // sağ köşe: kesme Z'si ve çekme Z'si uç genişliği kadar kayar
        cut.p.partCorner = 2;
        CHECK(postFanuc(jp, ps, nullptr).contains(QStringLiteral("#102=%1").arg(0.5 + ct.width)));
        // ekran sayacı
        CHECK(n.contains("#3901=0") && n.contains("#3902=#100"));
        cut.p.pullM30Counts = false;
        CHECK(postFanuc(jp, ps, nullptr).contains("\n#3901=#101"));
        cut.p.pullCounter = false;
        CHECK(!postFanuc(jp, ps, nullptr).contains("#39"));
        // parça tutucu iki yolda da çalışır (N90 onda)
        cut.p.pullLast = false;
        PostSettings pc = ps;
        pc.catcherInM = "M73";
        CHECK(postFanuc(jp, pc, nullptr).contains("N90 M73"));
        // G28 yan yana
        PostSettings po = ps;
        po.g28OneLine = true;
        const QString no = postFanuc(jp, po, nullptr), na = postFanuc(jp, ps, nullptr);
        CHECK(no.count("G28 U0. W0.\n") == na.count("G28 U0.\nG28 W0.\n") && no.contains("G28 U0. W0.\n") && !no.contains("G28 W0.") && !na.contains("U0. W0."));
        PostSettings po2;
        po2.fromJson(po.toJson());
        CHECK(po2.g28OneLine && !PostSettings().g28OneLine);
        // Kesme son işlem değilse ya da derinlik parçayı koparıyorsa yazılmaz, uyarı verir
        Job jx = job;
        jx.ops[jx.ops.size() - 2].p.barPull = true;
        w.clear();
        CHECK(!postFanuc(jx, ps, &w).contains("WHILE") && !w.isEmpty());
        cut.p.pullDepth = 500;
        w.clear();
        CHECK(!postFanuc(jp, ps, &w).contains("WHILE") && !w.isEmpty());
        lathe::OpParams bk;
        bk.fromJson(cut.p.toJson());
        CHECK(bk.barPull && bk.pullCount == 7 && bk.partCorner == 2 && near(bk.pullDwellStop, 0));
        PostSettings old;
        old.fromJson(QJsonObject{{"barOpenM", ""}, {"barCloseM", ""}});
        CHECK(old.barOpenM == "M11" && old.barCloseM == "M10");
    }
    QFile f(QDir::tempPath() + "/furcam_torna.nc");
    if (f.open(QIODevice::WriteOnly)) f.write(nc.toUtf8());
    // proje JSON gidiş-dönüş
    Job j2;
    j2.fromJson(job.toJson());
    CHECK(j2.ops.size() == job.ops.size());
    CHECK(j2.tools.size() == job.tools.size());
    CHECK(near(j2.stock.diameter, 55));
    CHECK(j2.ops[3].p.useCycle);
}

// EdgeCAM torna çevrimleri: düz (G90 / G94), dalgaformu, kaba profil (G73), diş profili (G32),
// kanal (G75), finish kanal, yan kanal (G74), alından kaba (G72), G41 / G42, katalog

// İç işlemler: bara delik içindeyken X'te çıkmamalı (önce X delik ortasına, sonra Z dışarı)
static void testLatheInternalExit() {
    using namespace lathe;
    using lathe::Operation;
    Poly outer{{0, 30}, {-60, 30}};
    Poly inner{{0, 12}, {-20, 12}, {-20, 15}, {-25, 15}, {-25, 12}, {-40, 12}, {-40, 0}, {-60, 0}};
    Mesh m = revolve(outer, inner, 64);
    Job job;
    job.setup.axis = 2;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    if (qEnvironmentVariableIsSet("FURCAM_DUMP")) {
        for (const QPointF &q : job.profile.outer) std::fprintf(stderr, "  dis %.3f %.3f\n", q.x(), q.y());
        for (const QPointF &q : job.profile.inner) std::fprintf(stderr, "  ic %.3f %.3f\n", q.x(), q.y());
    }
    job.stock.diameter = 62; job.stock.length = 80; job.stock.faceAllow = 1; job.stock.boreDia = 20; job.stock.grip = 15;
    job.tools = standardTools();
    lathe::Tool ig;
    ig.station = 13; ig.kind = ToolKind::IDGroove; ig.width = 3; ig.depthMax = 6; ig.name = "Ic kanal";
    job.tools.push_back(ig);
    auto add = [&](OpKind k) -> Operation & { job.ops.push_back(makeOperation(k, job)); return job.ops.back(); };
    add(OpKind::RoughID);
    { Operation &o = add(OpKind::FinishID); o.p.compMode = 1; }
    { Operation &o = add(OpKind::GrooveID); o.p.station = 13; }
    { Operation &o = add(OpKind::FinishGroove); o.p.station = 13; }
    { Operation &o = add(OpKind::GrooveID); o.p.station = 13; o.p.autoGroove = false; o.p.grooveZ = -20; o.p.grooveWidth = 5; o.p.grooveDia = 30; o.p.useCycle = true; o.p.grooveFinishPass = false; }
    { Operation &o = add(OpKind::ThreadID); o.p.autoThread = false; o.p.threadDia = 26; o.p.threadZ0 = 0; o.p.threadZ1 = -15; }
    for (size_t i = 0; i < job.ops.size(); ++i) {
        Operation &op = job.ops[i];
        const bool okc = compute(op, job, int(i));
        if (!okc) std::fprintf(stderr, "  %s: %s\n", qPrintable(op.title()), qPrintable(op.warnings.join("; ")));
        CHECK(okc);
        if (qEnvironmentVariableIsSet("FURCAM_DUMP")) for (const lathe::Move &mv : op.moves) std::fprintf(stderr, "    %s Z%.3f R%.3f\n", mv.type == lathe::Move::Rapid ? "G0" : "G1", mv.z, mv.r);
        if (op.moves.empty()) continue;
        const lathe::Move &a = op.moves.front(), &b = op.moves.back();
        std::fprintf(stderr, "  %s: ilk Z%.2f R%.2f son Z%.2f R%.2f %s\n", qPrintable(op.title()), a.z, a.r, b.z, b.r, qPrintable(op.warnings.join("; ")));
        CHECK(b.z >= job.stock.faceAllow - 1e-6);
        CHECK(a.z >= job.stock.faceAllow - 1e-6);
        // delik içinde son hareketler: önce yalnız X (r azalır), sonra yalnız Z
        for (size_t k = 1; k < op.moves.size(); ++k) {
            const lathe::Move &p0 = op.moves[k - 1], &p1 = op.moves[k];
            if (p1.type == lathe::Move::Rapid && p0.z < -0.5 && p1.z < -0.5 && std::abs(p1.z - p0.z) > 1e-6 && std::abs(p1.r - p0.r) > 1e-6)
                CHECK(false && "delik icinde capraz bosta hareket");
        }
        // çıkış yolunda r, deliğin en dar yerinden küçük
        CHECK(b.r < 12 - 0.1);
    }
    // İç kaba, delik delmeden: dolu kütükte X yönünde zikzak; delik duvarını ve dibi aşmaz
    {
        Job js = job;
        js.stock.boreDia = 0;
        for (int mode : {0, 1}) {
            Operation o = makeOperation(OpKind::RoughID, js);
            o.p.idFromSolid = true;
            o.p.idSolidMode = mode;
            o.p.idSolidStep = 1.5;
            CHECK(compute(o, js, 0));
            int up = 0, down = 0;
            double rmax = 0, zmin = 0;
            for (size_t k = 1; k < o.moves.size(); ++k) {
                const lathe::Move &a = o.moves[k - 1], &b = o.moves[k];
                if (b.type != lathe::Move::Feed) continue;
                rmax = std::max(rmax, b.r);
                zmin = std::min(zmin, b.z);
                if (std::abs(a.z - b.z) < 1e-9 && b.r > a.r + 1) ++up;
                if (std::abs(a.z - b.z) < 1e-9 && b.r < a.r - 1) ++down;
            }
            std::fprintf(stderr, "  delik delmeden (%d): %zu hareket, X+ %d, X- %d, Rmax %.3f, Zmin %.3f %s\n", mode, o.moves.size(), up, down, rmax, zmin, qPrintable(o.warnings.join("; ")));
            CHECK(up >= 10);
            CHECK(mode == 1 ? down >= 10 : down == 0);
            CHECK(rmax <= 15 - 0.15 + 1e-6);   // iç kanal (Ø30) ters kesim: girmez; delik Ø24 duvarı payla
            CHECK(rmax <= 12 + 1e-6);
            CHECK(zmin >= -40 + 0.1 - 1e-6);
            js.ops = {o};
            const lathe::SimResult sr = simulate(js);
            for (const QString &w : sr.warnings) std::fprintf(stderr, "    sim: %s\n", qPrintable(w));
            CHECK(sr.gougeArea < 0.05);
        }
    }
    // İç kaba alından (+X): her Z seviyesinde ön delikten profile kadar X yönünde keser; G71 yazılmaz
    {
        Job jf = job;
        Operation o = makeOperation(OpKind::RoughID, jf);
        o.p.cutDir = 2;
        o.p.useCycle = true;
        CHECK(compute(o, jf, 0));
        int xcuts = 0;
        double rmax = 0, zmin = 0;
        for (size_t k = 1; k < o.moves.size(); ++k) {
            const lathe::Move &a = o.moves[k - 1], &b = o.moves[k];
            if (b.type != lathe::Move::Feed) continue;
            if (b.z < -1) rmax = std::max(rmax, b.r);  // alın köşesinde uç yayı dışa taşabilir
            zmin = std::min(zmin, b.z);
            if (std::abs(a.z - b.z) < 1e-9 && b.r > a.r + 0.5) ++xcuts;
        }
        std::fprintf(stderr, "  ic kaba alindan: %zu hareket, +X paso %d, Rmax %.3f, Zmin %.3f %s\n", o.moves.size(), xcuts, rmax, zmin, qPrintable(o.warnings.join("; ")));
        CHECK(xcuts >= 5);
        CHECK(rmax <= 12 - 0.2 + 1e-6);
        CHECK(zmin >= -40 - 1e-6);
        CHECK(o.cycleContour.empty());
        jf.ops = {o};
        const lathe::SimResult sr = simulate(jf);
        CHECK(sr.gougeArea < 0.05);
        const QString nc = postFanuc(jf, PostSettings{});
        CHECK(!nc.contains(QStringLiteral("G71")));
        CHECK(!nc.contains(QStringLiteral("G72")));
    }
    // Flanş yuvası (alında Ø70 × 5 mm, delik Ø50): iç kaba alından yuva tabanına (pay 0.1) kadar iner
    {
        Job jf;
        jf.setup.axis = 2;
        CHECK(extractProfile(revolve(Poly{{0, 60}, {-15, 60}}, Poly{{0, 35}, {-5, 35}, {-5, 25}, {-15, 25}}, 64), jf.setup, jf.profile));
        jf.stock.diameter = 122; jf.stock.length = 30; jf.stock.faceAllow = 1; jf.stock.grip = 8; jf.stock.boreDia = 46;
        jf.tools = standardTools();
        Operation o = makeOperation(OpKind::RoughID, jf);
        o.p.cutDir = 2;
        CHECK(compute(o, jf, 0));
        double floorZ = 0;
        for (const lathe::Move &mv : o.moves)
            if (mv.type == lathe::Move::Feed && mv.r > 30) floorZ = std::min(floorZ, mv.z);
        std::fprintf(stderr, "  flans yuvasi alindan: taban Z%.3f\n", floorZ);
        CHECK(floorZ < -4.85 && floorZ > -4.95);
        // alın payı pasodan büyük: pay halkası da alınır, profil pasosu girişi malzemeye hızlı çarpmaz
        jf.stock.faceAllow = 4;
        Operation o4 = makeOperation(OpKind::RoughID, jf);
        o4.p.cutDir = 2;
        CHECK(compute(o4, jf, 0));
        jf.ops = {o4};
        const lathe::SimResult sr4 = simulate(jf);
        for (const QString &w : sr4.warnings) std::fprintf(stderr, "    sim: %s\n", qPrintable(w));
        CHECK(sr4.warnings.isEmpty());
        CHECK(sr4.gougeArea < 0.05);
    }
    // Terskesimleri yoksay: iç bitirme kanala (ters kesim) girmez; kapatılınca girer
    {
        auto maxIn = [&](bool ignore) {
            Operation o = makeOperation(OpKind::FinishID, job);
            o.p.ignoreUndercuts = ignore;
            o.p.toolAngleLimit = false;
            compute(o, job, 2);
            if (o.moves.empty()) std::fprintf(stderr, "  %s\n", qPrintable(o.warnings.join("; ")));
            double mx = 0;
            for (size_t k = 1; k < o.moves.size(); ++k) {
                const lathe::Move &m0 = o.moves[k - 1], &m1 = o.moves[k];
                if (m1.type != lathe::Move::Feed) continue;
                const double zq = -22.5;
                if ((m0.z - zq) * (m1.z - zq) <= 0 && std::abs(m1.z - m0.z) > 1e-9)
                    mx = std::max(mx, m0.r + (m1.r - m0.r) * (zq - m0.z) / (m1.z - m0.z));
            }
            return mx;
        };
        const double a = maxIn(true), b = maxIn(false);
        std::fprintf(stderr, "  ters kesim: yoksay R%.2f, isle R%.2f\n", a, b);
        CHECK(a < 12.2);
        CHECK(b > 13.5);
        Operation o = makeOperation(OpKind::RoughOD, job);
        CHECK(o.p.ignoreUndercuts);
    }
    PostSettings ps;
    const QString nc = postFanuc(job, ps);
    const QStringList lines = nc.split('\n');
    double z = 1e30;
    int g28 = 0;
    for (const QString &l : lines) {
        const QRegularExpressionMatch mz = QRegularExpression(QStringLiteral("Z(-?[0-9.]+)")).match(l);
        if (l.startsWith(QLatin1String("G28 U0."))) {
            ++g28;
            if (z < 1e29) CHECK(z >= 0);
        }
        if (mz.hasMatch() && !l.startsWith('(')) z = mz.captured(1).toDouble();
    }
    {
        // takım değişimi (G28) yalnız takım değişince: ardışık aynı takımlı işlemler tek blokta
        int groups = 0, last = -1;
        for (const Operation &o : job.ops)
            if (!o.moves.empty() && job.tool(o.p.station)) { if (o.p.station != last) ++groups; last = o.p.station; }
        std::fprintf(stderr, "  G28 U0. sayısı %d, takım grubu %d\n", g28, groups);
        CHECK(g28 == groups + 1);
    }
    // Çıkış uzunluğu: girişten bağımsız, G koduna yansır
    {
        auto feedLen = [&](double outLen) {
            Operation op = makeOperation(OpKind::FinishOD, job);
            op.p.leadInLen = 1; op.p.leadOutAngle = 90; op.p.leadOutLen = outLen;
            CHECK(compute(op, job, 0));
            double s = 0;
            for (size_t i = 1; i < op.moves.size(); ++i)
                if (op.moves[i].type == lathe::Move::Feed) s += std::hypot(op.moves[i].z - op.moves[i - 1].z, op.moves[i].r - op.moves[i - 1].r);
            return s;
        };
        const double d = feedLen(4) - feedLen(0);
        std::fprintf(stderr, "  cikis uzunlugu farki %.3f\n", d);
        CHECK(std::abs(d - 4) < 0.05);
        lathe::OpParams q; q.leadOutAngle = 30; q.leadInLen = 2.5;
        QJsonObject jo = q.toJson();
        CHECK(jo.value("leadOutLen").toDouble() == 0);
        jo.remove("leadOutLen");
        lathe::OpParams q2; q2.fromJson(jo);
        CHECK(std::abs(q2.leadOutLen - 2.5) < 1e-9);  // eski kayıt: giriş uzunluğu
    }
    // Alın, düz, kanal, kesme: işlem başı / sonu giriş-çıkış
    for (int ki = 0; ki < int(OpKind::Count); ++ki) {
        const OpKind k = OpKind(ki);
        if (!opHasSimpleLeads(k)) continue;
        auto run = [&](double len, lathe::SimResult *sr) {
            Job j2 = job;
            j2.ops.clear();
            Operation op = makeOperation(k, j2);
            op.p.useCycle = false;
            if (k == OpKind::FaceGrooveRough || k == OpKind::FaceGrooveFinish) { op.p.fgInnerDia = 34; op.p.fgOuterDia = 44; op.p.fgDepth = 3; }
            if (k == OpKind::GrooveOD || k == OpKind::FinishGroove) { op.p.autoGroove = false; op.p.grooveZ = -30; op.p.grooveWidth = 6; op.p.grooveDia = 54; }
            op.p.leadInLen = op.p.leadOutLen = len;
            if (!compute(op, j2, 0)) return -1.0;
            double s = 0;
            for (size_t i = 1; i < op.moves.size(); ++i)
                if (op.moves[i].type == lathe::Move::Feed) s += std::hypot(op.moves[i].z - op.moves[i - 1].z, op.moves[i].r - op.moves[i - 1].r);
            j2.ops.push_back(op);
            if (sr) *sr = simulate(j2);
            return s;
        };
        lathe::SimResult s0, s1;
        const double a = run(0, &s0), b = run(2, &s1);
        std::fprintf(stderr, "  %s giris/cikis: %.3f -> %.3f, dalma %.3f -> %.3f\n", qPrintable(opKindName(k)), a, b, s0.gougeArea, s1.gougeArea);
        if (a < 0) continue;
        CHECK(b - a > 3.9 && b - a < 4.1);
        CHECK(s1.gougeArea <= s0.gougeArea + 1e-3);
    }
}

// Torna unsur bulma: test milinde profil, yüzeyler, kanallar, diş, eksen deliği; yapay C delikleri
static void testLatheFeatures() {
    using namespace lathe;
    Mesh m = makeTestShaft();
    Job job;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.stock.diameter = 55; job.stock.length = 100; job.stock.faceAllow = 1; job.stock.grip = 12;
    job.tools = standardTools();
    LatheFeatureOptions o;
    std::vector<LatheFeature> fs = findLatheFeatures(job, nullptr, o);
    int prof = 0, face = 0, back = 0, groove = 0, thread = 0, hole = 0;
    for (const LatheFeature &f : fs) {
        std::fprintf(stderr, "  unsur %s: %s\n", qPrintable(f.typeName()), qPrintable(f.describe()));
        if (f.type == LatheFeature::OuterProfile) ++prof;
        if (f.type == LatheFeature::FrontFace) ++face;
        if (f.type == LatheFeature::BackFace) ++back;
        if (f.type == LatheFeature::Groove) ++groove;
        if (f.type == LatheFeature::Thread) { ++thread; CHECK(near(f.dia, 30) && near(f.pitch, 3.5)); }
        if (f.type == LatheFeature::CenterHole) { ++hole; CHECK(near(f.dia, 16, 0.05)); }
    }
    CHECK(prof == 1 && face == 1 && back == 1 && groove == 2 && thread == 1 && hole == 1);
    // unsurdan işlem: kanal
    for (const LatheFeature &f : fs)
        if (f.type == LatheFeature::Groove && f.zFront < -50) {
            lathe::Operation op = makeOperation(OpKind::GrooveOD, job);
            applyFeature(op, f, job);
            CHECK(compute(op, job, 0));
            double zmin = 1e9, zmax = -1e9;
            for (const lathe::Move &mv : op.moves) if (mv.type == lathe::Move::Feed) { zmin = std::min(zmin, mv.z); zmax = std::max(zmax, mv.z); }
            CHECK(zmin > -64.5 && zmax < -59.5);
            // Dalma sırası: ortadan iki yana / ada bırak, aynı dalma noktaları farklı sırayla
            auto plunges = [](const lathe::Operation &o) {
                std::vector<double> z;
                for (size_t i = 1; i < o.moves.size(); ++i)
                    if (o.moves[i].type == lathe::Move::Feed && o.moves[i - 1].type == lathe::Move::Rapid && std::abs(o.moves[i].z - o.moves[i - 1].z) < 1e-9)
                        z.push_back(o.moves[i].z);
                return z;
            };
            op.p.grooveFinishPass = false;
            op.p.stepPct = 50;
            op.p.autoGroove = false;
            op.p.grooveZ = -30;
            op.p.grooveWidth = 14;
            op.p.grooveDia = 54;
            CHECK(compute(op, job, 0));
            const std::vector<double> z0 = plunges(op);
            for (int ord : {1, 2}) {
                lathe::Operation o2 = op;
                o2.p.grooveOrder = ord;
                CHECK(compute(o2, job, 0));
                std::vector<double> z1 = plunges(o2);
                if (z1.size() != z0.size() || z0.size() <= 2) std::fprintf(stderr, "  kanal dalma %zu %zu\n", z0.size(), z1.size());
                CHECK(z1.size() == z0.size() && z0.size() > 2);
                if (z1.size() > 2) CHECK(z1 != z0);
                std::vector<double> a = z0, b = z1;
                std::sort(a.begin(), a.end());
                std::sort(b.begin(), b.end());
                CHECK(a == b);
            }
        }
    // Sadece arka
    o.onlyBack = true;
    for (const LatheFeature &f : findLatheFeatures(job, nullptr, o)) CHECK(f.back);
    // yapay C delikleri: 4 eksenel (daire Ø40, Ø6, 10 derin) + 2 radyal (Z-40, Ø5): yüz numaralı iç silindirler
    Mesh w;
    auto cyl = [&](int face, QVector3D c, QVector3D d, double r, double len) {
        QVector3D e1 = QVector3D::crossProduct(d, std::abs(d.x()) < 0.9f ? QVector3D(1, 0, 0) : QVector3D(0, 1, 0)).normalized();
        QVector3D e2 = QVector3D::crossProduct(d, e1);
        const int N = 24;
        for (int k = 0; k < N; ++k) {
            const double a0 = 2 * 3.14159265358979 * k / N, a1 = 2 * 3.14159265358979 * (k + 1) / N;
            QVector3D p0 = c + (e1 * float(std::cos(a0)) + e2 * float(std::sin(a0))) * float(r), p1 = c + (e1 * float(std::cos(a1)) + e2 * float(std::sin(a1))) * float(r);
            QVector3D q0 = p0 + d * float(len), q1 = p1 + d * float(len);
            for (auto tri : {std::array<QVector3D, 3>{p0, q0, q1}, std::array<QVector3D, 3>{p0, q1, p1}}) {
                Triangle t; t.v[0] = tri[0]; t.v[1] = tri[1]; t.v[2] = tri[2]; t.face = face;
                QVector3D n = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]).normalized();
                const QVector3D mid = (tri[0] + tri[1] + tri[2]) / 3;
                const QVector3D axisPt = c + d * QVector3D::dotProduct(mid - c, d);
                if (QVector3D::dotProduct(n, axisPt - mid) < 0) { std::swap(t.v[1], t.v[2]); n = -n; }
                t.normal = n;
                w.triangles.push_back(t);
            }
        }
    };
    for (int i = 0; i < 4; ++i) {
        const double a = (45 + 90 * i) * 3.14159265358979 / 180;
        cyl(10 + i, latheToWorld(0, 20 * std::cos(a), 20 * std::sin(a)), QVector3D(-1, 0, 0), 3, 10);
    }
    cyl(20, latheToWorld(-40, 25, 0), QVector3D(0, 0, -1), 2.5, 8);
    cyl(21, latheToWorld(-40, -25, 0), QVector3D(0, 0, 1), 2.5, 8);
    LatheFeatureOptions o2;
    o2.findTurn = false;
    int ax = 0, rad = 0;
    for (const LatheFeature &f : findLatheFeatures(job, &w, o2)) {
        std::fprintf(stderr, "  unsur %s: %s\n", qPrintable(f.typeName()), qPrintable(f.describe()));
        if (f.type == LatheFeature::AxialHoles) { ++ax; CHECK(f.count == 4 && near(f.pcd, 40, 0.05) && near(f.dia, 6, 0.05) && near(f.depth, 10, 0.05) && near(f.angle, 45, 0.5)); }
        if (f.type == LatheFeature::RadialHoles) { ++rad; CHECK(f.count == 2 && near(f.zFront, -40, 0.05) && near(f.dia, 5, 0.05)); }
    }
    CHECK(ax == 1 && rad == 1);
    // örnek iş (ekrandaki demo): iç işlem güvenli giriş / çıkış simülasyonda çarpışma vermemeli
    {
        Job j3 = job;
        j3.stock.length = 118; j3.stock.grip = 32;  // ekrandaki örnek: parçaya göre kütük
        j3.ops.clear();
        j3.ops.push_back(makeOperation(OpKind::Face, j3));
        j3.ops.clear();
        for (OpKind k : {OpKind::Face, OpKind::CenterDrill, OpKind::Drill, OpKind::RoughOD, OpKind::FinishOD, OpKind::FinishID, OpKind::GrooveOD, OpKind::ThreadOD, OpKind::Part}) {
            j3.ops.push_back(makeOperation(k, j3));
        }
        for (size_t i = 0; i < j3.ops.size(); ++i) compute(j3.ops[i], j3, int(i));
        for (const lathe::Move &mv : j3.ops[5].moves) if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "    fid %s Z%.3f R%.3f\n", mv.type == lathe::Move::Rapid ? "G0" : "G1", mv.z, mv.r);
        const lathe::SimResult sr = simulate(j3);
        for (const QString &w : sr.warnings) std::fprintf(stderr, "  demo sim: %s\n", qPrintable(w));
        bool rapidHit = false;
        for (const QString &w : sr.warnings) if (w.contains(QStringLiteral("hızlı"))) rapidHit = true;
        CHECK(!rapidHit);
    }
    // Sıfırlama: kütük ön → tüm Z'ler alın payı kadar kayar; eski proje G96 → G97
    {
        Job j2 = job;
        j2.ops.clear();
        j2.ops.push_back(makeOperation(OpKind::Face, j2));
        j2.ops.back().p.css = true;  // eski proje
        CHECK(compute(j2.ops[0], j2, 0));
        PostSettings ps;
        const QString a = postFanuc(j2, ps);
        j2.setup.datumRef = 1;
        const QString b = postFanuc(j2, ps);
        CHECK(!a.contains("G96") && !a.contains("G50") && a.contains("G97 S"));
        CHECK(near(datumZ(j2), 1.0));
        QRegularExpression rz(QStringLiteral("^G00 X[0-9.]+ Z(-?[0-9.]+)"), QRegularExpression::MultilineOption);
        const auto ma = rz.match(a), mb = rz.match(b);
        CHECK(ma.hasMatch() && mb.hasMatch());
        if (ma.hasMatch() && mb.hasMatch()) CHECK(near(ma.captured(1).toDouble() - 1.0, mb.captured(1).toDouble(), 1e-6));
        CHECK(b.contains("SIFIR NOKTASI Z0: KUTUK ON"));
    }
}

// .tcam: torna projesi kaydet / aç (takım yolları, çevrimler, model yüz numaraları, ayarlar aynen geri gelmeli)
// v0.38: aynı takım tek blok, delme çevrimleri (G74 / G83 / G81), iç kaba alından (X), kısmi işleme yok, tek ilerleme
// Dünya noktası parça içinde mi (+x yönünde ışın, kesişim sayısı tek)
static bool insideMesh(const Mesh &m, const QVector3D &p) {
    int n = 0;
    for (const Triangle &t : m.triangles) {
        const QVector3D &a = t.v[0], &b = t.v[1], &c = t.v[2];
        if (std::max({a.x(), b.x(), c.x()}) < p.x()) continue;
        // (y, z) düzleminde nokta üçgende mi
        const double d = (b.y() - a.y()) * (c.z() - a.z()) - (c.y() - a.y()) * (b.z() - a.z());
        if (std::abs(d) < 1e-12) continue;
        const double l1 = ((p.y() - a.y()) * (c.z() - a.z()) - (c.y() - a.y()) * (p.z() - a.z())) / d;
        const double l2 = ((b.y() - a.y()) * (p.z() - a.z()) - (p.y() - a.y()) * (b.z() - a.z())) / d;
        if (l1 < 0 || l2 < 0 || l1 + l2 > 1) continue;
        const double x = a.x() + l1 * (b.x() - a.x()) + l2 * (c.x() - a.x());
        if (x > p.x()) ++n;
    }
    return n % 2 == 1;
}

// v0.95 torna: tırtıl, poligon, kama kanalı vurma, konik boru dişi, devir dalgalandırma
// Tel: ağızlı matris (konik boşluk + dik ağız) ve kaldığı yerden devam
static void testWireLand() {
    using namespace wire;
    Drawing2D d;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {{0, 0}, {20, 0}, {20, 20}, {0, 20}, {0, 0}};
    Polyline2D ci;
    ci.closed = ci.isCircle = true;
    ci.center = {40, 10};
    ci.diameter = 10;
    for (int i = 0; i <= 90; ++i) ci.pts.emplace_back(40 + 5 * std::cos(2 * M_PI * i / 90), 10 + 5 * std::sin(2 * M_PI * i / 90));
    d.items = {sq, ci};
    for (Machine mc : {Machine::Sodick, Machine::MitsubishiFx})
        for (bool bottom : {false, true}) {
            Settings s = defaults(mc);
            s.axes = Axes::Step;
            s.taperAngle = 1;
            s.landLen = 5;
            s.landGap = 0;
            s.landBottom = bottom;
            s.partHeight = 30;
            s.tp = 30; s.tn = 0;
            s.order = 1;
            s.skims = {Pass{s.condCut, 1232, 4.5, 0.13}};
            QStringList notes;
            const std::vector<Cut> cuts = plan(d, s, {}, &notes);
            CHECK(cuts.size() == 4 && notes.isEmpty());
            if (cuts.size() != 4) continue;
            // Ölçü düzleminde boşluk: ağzın bittiği yerde tam ölçü
            const double zl = bottom ? 5 : 25, zp = mc == Machine::Sodick ? 30 : 0, grow = (zl - zp) * std::tan((bottom ? -1 : 1) * M_PI / 180);
            CHECK(cuts[0].relief && cuts[1].cont && !cuts[1].relief && near(cuts[0].taper, bottom ? -1 : 1) && near(cuts[1].taper, 0));
            CHECK(std::hypot(cuts[0].start.x() - cuts[1].start.x(), cuts[0].start.y() - cuts[1].start.y()) < 1e-6);
            CHECK(near(cutLength({cuts[0]}), 80 + 8 * grow, 0.01) && near(cutLength({cuts[1]}), 80, 1e-6));
            CHECK(near(cutLength({cuts[2]}), M_PI * (10 + 2 * grow), 0.01));
            const QString nc = post(cuts, s);
            CHECK(nc.count(mc == Machine::Sodick ? QStringLiteral(" T91;") : QStringLiteral(" M20 ")) == (mc == Machine::Sodick ? 4 : 2));  // Sodick'te konik ile ağız arasında tel kesilir, FX'te kontur başına bir kez takılır
            CHECK(nc.count(QStringLiteral(" M00")) == 2);
            CHECK(nc.count(mc == Machine::Sodick ? QStringLiteral("G50") : QStringLiteral(" A0. ")) == 2);
            const Program pr = schedule(cuts, s);
            CHECK(pr.runs.size() == 6 && pr.runs[0].release && pr.runs[0].stop && !pr.runs[1].release && pr.runs[1].thread == (mc == Machine::Sodick));
            const nc::Program back = nc::read(nc, nc::Dialect::Wire);
            CHECK(back.count(nc::Issue::Error) == 0);
            // 3B: ağız dik, boşluk geniş
            const Sim sim(d, cuts, s, 30);
            const double w0 = 20, t = std::tan(M_PI / 180), sq5 = 5 * w0 * w0;
            double relief = 0;
            for (int k = 0; k < 2000; ++k) { const double z = 25.0 * (k + 0.5) / 2000, w = w0 + 2 * z * t; relief += w * w * 25.0 / 2000; }
            const double hole = sim.plateVolume(0) - sim.plateVolume(1);
            CHECK(std::fabs(hole - (sq5 + relief - M_PI * 30)) < 5);  // başlangıç deliği (Ø2 x 30) önceden boş
            if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "%s\nhole %g want %g\n", qPrintable(nc), hole, sq5 + relief);
        }
    // Sodick: TP tabladan, açının başladığı yer. 50 mm parçada 5 mm ağız: TP 45, iki kesim de çizim ölçüsünde
    for (bool bottom : {false, true}) {
        Settings s = defaults(Machine::Sodick);
        s.axes = Axes::Step; s.taperAngle = 1; s.landLen = 5; s.landGap = 0; s.landBottom = bottom; s.partHeight = 50; s.order = 1; s.skims.clear();
        CHECK(setStepPlanes(s) && near(s.tp, bottom ? 5 : 45) && near(s.tn, bottom ? 50 : 0) && near(refPlane(s, 50), bottom ? 5 : 45));
        const std::vector<Cut> cuts = plan(d, s);
        CHECK(cuts.size() == 4 && near(cutLength({cuts[0]}), 80, 1e-6) && near(cutLength({cuts[1]}), 80, 1e-6) && near(cutLength({cuts[2]}), M_PI * 10, 1e-6));
        const QString nc = post(cuts, s);
        CHECK(nc.contains(bottom ? QStringLiteral("TP5.0;") : QStringLiteral("TP45.0;")) && nc.count(QStringLiteral(" A1.0;")) == 2 && nc.count(QStringLiteral("A0.0;")) == 2);
        const Sim sim(d, cuts, s, 50);
        const double t = std::tan(M_PI / 180);
        double want = 5 * 400.0;
        for (int k = 0; k < 2000; ++k) { const double w = 20 + 2 * 45.0 * (k + 0.5) / 2000 * t; want += w * w * 45.0 / 2000; }
        CHECK(std::fabs(sim.plateVolume(0) - sim.plateVolume(1) - (want - M_PI * 50)) < 10);
        Settings mix = s;  // konik kontur da varsa TP elle verilir
        mix.tp = 12;
        mix.own[1] = mix;
        mix.own[1].axes = Axes::Taper;
        CHECK(!setStepPlanes(mix) && near(mix.tp, 12));
    }
    {   // Zımbada ve kısa parçada ağız yapılmaz, dik kesilir
        Settings s;
        s.axes = Axes::Step; s.kind = CutKind::Punch; s.partHeight = 30;
        QStringList n;
        CHECK(plan(d, s, {0}, &n).size() == 1 && n.size() == 1);
        s.kind = CutKind::Die; s.landLen = 40; n.clear();
        CHECK(plan(d, s, {0}, &n).size() == 1 && n.size() == 1);
    }
    // ---- Kaldığı yerden devam ----
    for (Machine mc : {Machine::Sodick, Machine::MitsubishiFx}) {
        Settings s = defaults(mc);
        s.order = 1;
        s.skims = {Pass{s.condCut, 1232, 4.5, 0.13}, Pass{s.condCut, 1233, 5, 0.12}};
        const std::vector<Cut> cuts = plan(d, s);
        std::vector<NcMark> marks;
        const QString nc = post(cuts, s, &marks);
        CHECK(nc == post(cuts, s));
        const Program pr = schedule(cuts, s);
        CHECK(pr.runs.size() == 6);
        // Her pasonun her parçası bir N satırına bağlı
        for (int r = 0; r < 6; ++r)
            for (int g = 0; g < int(pr.runs[size_t(r)].segs.size()); ++g)
                CHECK(std::count_if(marks.begin(), marks.end(), [&](const NcMark &m) { return m.run == r && m.seg == g; }) == 1);
        // Kare, kaba paso, üçüncü çizgide kalmış
        int line = 0;
        for (const NcMark &m : marks) if (m.run == 0 && m.seg == 2) line = m.n;
        const ResumeAt w = resumeFromLine(marks, pr, line);
        CHECK(w.run == 0 && near(w.at, pathLength(cuts[0].entry, {cuts[0].segs[0], cuts[0].segs[1]})));
        const Resume re = resume(cuts, s, w);
        CHECK(re.backwards && re.program.runs.size() == 6 && re.program.runs[0].custom && re.program.runs[0].thread);
        CHECK(near(re.left, 80 - w.at) && near(pathLength(re.program.runs[0].on, re.program.runs[0].segs), re.left + 0.5, 1e-6));
        const QPointF end = re.program.runs[0].segs.back().end;
        CHECK(near(std::hypot(end.x() - re.brk.x(), end.y() - re.brk.y()), 0.5, 1e-6));  // yarım mm bindirme
        CHECK(re.program.runs[0].right != cuts[0].rightComp && re.program.runs[1].right == cuts[0].rightComp);
        CHECK(near(pathLength(re.program.runs[1].on, re.program.runs[1].segs), 80, 1e-6));
        CHECK(!re.program.runs[0].cutWire && re.program.runs[2].cutWire && !re.program.runs[3].custom);
        for (int k = 0; k < 3; ++k) CHECK(std::hypot(re.program.runs[size_t(k)].out.x() - 10, re.program.runs[size_t(k)].out.y() - 10) < 10 * std::sqrt(2.0));  // tel boşlukta kalır
        QString rn = post(re.cuts, s, nullptr, &re.program, QStringLiteral("DEVAM"));
        CHECK(rn.contains(QStringLiteral("(DEVAM)")) && nc::read(rn, nc::Dialect::Wire).count(nc::Issue::Error) == 0);
        if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(rn));
        // İkinci konturun ince pasosu baştan: kaba paso yazılmaz
        const Resume r2 = resume(cuts, s, {4, 0});
        CHECK(!r2.backwards && r2.program.runs.size() == 2 && r2.program.runs[0].pass == 2 && r2.program.runs[0].thread && !r2.program.runs[0].stop);
        rn = post(r2.cuts, s, nullptr, &r2.program);
        CHECK(!rn.contains(mc == Machine::Sodick ? QStringLiteral("T84") : QStringLiteral("E1231 ")) && !rn.contains(QStringLiteral("M00")));
        // Baştan devam eden konturun kodu aynı
        const Resume r3 = resume(cuts, s, {0, 0});
        CHECK(r3.program.runs.size() == 6);
        // Tutma bağı: telin takıldığı pasodan
        Settings tb = s;
        tb.tabs = true;
        const Program night = schedule(cuts, tb);
        const Resume r4 = resume(cuts, tb, {2, 5});
        CHECK(r4.program.runs.size() == night.runs.size() && r4.program.day == night.day);
        const Resume r5 = resume(cuts, tb, {night.day, 0});
        CHECK(r5.program.day == 0 && r5.program.runs.size() == night.runs.size() - size_t(night.day));
        CHECK(!post(r5.cuts, tb, nullptr, &r5.program).contains(QStringLiteral("TUTMA BAGLARI")));
        // Ağızlı matriste boşluk yarım kaldıysa ağız için tel yeniden takılır
        Settings st = s;
        st.axes = Axes::Step; st.partHeight = 30; st.tp = 30;
        const std::vector<Cut> sc = plan(d, st);
        const Resume r6 = resume(sc, st, {0, 30});
        CHECK(r6.program.runs.size() == schedule(sc, st).runs.size() && !r6.cuts[1].cont && r6.program.runs[1].thread);
        rn = post(r6.cuts, st, nullptr, &r6.program);
        CHECK(rn.count(mc == Machine::Sodick ? QStringLiteral(" T91;") : QStringLiteral(" M20 ")) == (mc == Machine::Sodick ? 4 : 3));
    }
}

static void testLatheSpecial() {
    using namespace lathe;
    using lathe::Operation;
    Job job;
    QString err;
    // Ø30x20 baş, Ø40 gövde, boydan boya Ø20 delik
    Mesh m = revolve(Poly{{0, 15}, {-20, 15}, {-20, 20}, {-50, 20}}, Poly{{0, 10}, {-50, 10}}, 180);
    job.setup.axis = 2;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.stock.diameter = 40; job.stock.length = 80; job.stock.faceAllow = 0; job.stock.grip = 25;
    int st = 1;
    for (const lathe::Tool &c : standardCatalog()) {
        const bool want = (c.kind == ToolKind::Knurl && c.pitch == 1.0) || (c.kind == ToolKind::Polygon && c.teeth == 3) || (c.kind == ToolKind::Broach && (c.width == 5 || c.width == 6)) ||
                          (c.kind == ToolKind::ODThread && c.insert == QStringLiteral("16ER AG60")) || (c.kind == ToolKind::IDThread && c.dia == 18) || c.holder.startsWith(QStringLiteral("PCLNR 2525M12"));
        if (!want) continue;
        lathe::Tool t = c;
        t.station = st++;
        lathe::Tool back;
        back.fromJson(t.toJson());
        CHECK(back.kind == t.kind && back.teeth == t.teeth && near(back.pitch, t.kind == ToolKind::Knurl ? 1.0 : back.pitch));
        CHECK(!t.shape2D().empty() && !t.holder2D().empty());
        job.tools.push_back(t);
    }
    auto run = [&](const Operation &op) { Job j = job; j.ops = {op}; return j; };
    auto code = [&](const Operation &op, QStringList *w = nullptr) { return postFanuc(run(op), PostSettings(), w); };
    auto dump = [](const QString &c) { if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(c)); };
    // Tırtıl: Ø40 gövdede önünde omuz yok (Ø30), teker yarım dışarıdan dalar
    {
        Operation op = makeOperation(OpKind::Knurl, job);
        CHECK_NEAR(op.p.knurlDia, 40, 0.01);
        CHECK(op.p.knurlZ0 < -19.9 && op.p.knurlZ1 < -49.9 && near(op.p.pitch, 1.0));
        op.p.knurlZ1 = -40;
        CHECK(compute(op, job, 0) && op.warnings.isEmpty());
        double rMin = 1e9;
        for (const lathe::Move &mv : op.moves) rMin = std::min(rMin, mv.r);
        CHECK_NEAR(rMin, 19.75, 1e-6);
        CHECK_NEAR(op.moves[2].z, -25, 1e-3);  // teker 10 mm: yarısı omuzdan taşar
        const QString c = code(op);
        dump(c);
        CHECK(c.contains(QStringLiteral("X39.5")) && c.count(QStringLiteral("G04 U1.")) == 2);
        CHECK(simulate(run(op)).warnings.isEmpty());
        op.p.knurlCross = true;
        CHECK(compute(op, job, 0));
        CHECK_NEAR(op.moves[2].r, 20 - 1.0 / 3, 1e-6);
        op.p.knurlZ0 = -30; op.p.knurlZ1 = -35;  // gövdenin ortasında, tekerden kısa
        compute(op, job, 0);
        CHECK(op.warnings.filter(QStringLiteral("kısa")).size() == 1);
    }
    // Poligon: AA 26 altıgen, köşeler Ø30'da
    {
        const Poly s = polygonSection(13, 80, 3, 0, 3600);
        double area = 0, rMin = 1e9, rMax = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            const QPointF a = s[i], b = s[(i + 1) % s.size()];
            area += 0.5 * (a.x() * b.y() - a.y() * b.x());
            rMin = std::min(rMin, std::hypot(a.x(), a.y())); rMax = std::max(rMax, std::hypot(a.x(), a.y()));
        }
        CHECK_NEAR(rMin, 13, 1e-6);
        // bağımsız denetim: uç yolu parça koordinatında doğrudan
        const double Rt = 40, a = 13 + Rt;
        for (int k = 0; k < 3; ++k)
            for (int i = 0; i < 360; ++i) {
                const double th = i * 3.14159265358979 / 180, d = 2 * 3.14159265358979 * k / 3;
                // merkez parça çevresinde -th döner, uç laboratuvarda aynı yönde 2 th + d
                const double x = a * std::cos(-th) + Rt * std::cos(3.14159265358979 + d + 2 * th - th), y = a * std::sin(-th) + Rt * std::sin(3.14159265358979 + d + 2 * th - th);
                const double r = std::hypot(x, y);
                // uç hiçbir yerde kesitin içine girmez: aynı açıda kesit yarıçapı daha küçük ya da eşit
                double f = std::atan2(y, x);
                if (f < 0) f += 2 * 3.14159265358979;
                const QPointF q = s[size_t(std::lround(f / (2 * 3.14159265358979) * 3600)) % 3600];
                CHECK(r >= std::hypot(q.x(), q.y()) - 0.02);
            }
        const double flat = 2 * std::sqrt(3.0) * 13 * 13;
        CHECK(area < flat && area > flat * 0.98);  // yüzler çok az bombeli: köşeye doğru içe döner
        CHECK(polygonBulge(26, 80, 3, 40) > 0.01 && polygonBulge(26, 80, 3, 40) < 0.5);
        CHECK(polygonBulge(26, 160, 3, 40) < polygonBulge(26, 80, 3, 40));

        Operation op = makeOperation(OpKind::Polygon, job);
        CHECK(op.p.polySides == 6 && near(op.p.polyDia, 30, 0.01) && near(op.p.polyAF, 25));
        op.p.polyAF = 26; op.p.polyZ1 = -15;
        CHECK(compute(op, job, 0));
        const QString c = code(op);
        dump(c);
        CHECK(c.contains(QStringLiteral("M61 (POLIGON ACIK)\nG51.2 P1 Q2 ")) && c.contains(QStringLiteral("G50.2\nM62")) && c.contains(QStringLiteral("X26.")));
        CHECK(trial::used(trial::Program::Lathe, c).contains(QStringLiteral("poligon")));
        for (const nc::Issue &i : nc::read(c, nc::Dialect::Lathe).issues) { std::fprintf(stderr, "  poligon %d: %s\n", i.line, qPrintable(i.text)); CHECK(i.level != nc::Issue::Error); }
        // 3 boyutta: Ø30 çubukta 15 mm boyunca altıgen kalır
        Job j = run(op);
        MilledStock ms;
        ms.seek(j, 0, -1);
        const Region bar{Poly{{-20, 0}, {0, 0}, {0, 15}, {-20, 15}}};
        const double v = ms.remainingVolume(bar, 360), full = 3.14159265358979 * 225 * 20;
        double clipped = 0;  // kesit ile Ø30 dairenin ortağı
        for (size_t i = 0; i < s.size(); ++i) { const double r = std::min(15.0, std::hypot(s[i].x(), s[i].y())); clipped += 0.5 * r * r * 2 * 3.14159265358979 / 3600; }
        CHECK_NEAR(v, full - (3.14159265358979 * 225 - clipped) * 15, full * 0.003);
        op.p.polySides = 4;
        CHECK(!compute(op, job, 0) && op.warnings.value(0).contains(QStringLiteral("2 uç gerekir")));
    }
    // Kama kanalı: Ø20 delik, 6x2,8, iki kanal
    {
        Operation op = makeOperation(OpKind::KeySlot, job);
        CHECK(near(op.p.keyBore, 20, 0.01) && near(op.p.keyWidth, 6) && near(op.p.keyDepth, 2.8) && near(op.p.keyZ1, -52, 0.01) && near(job.tool(op.p.station)->width, 6));
        op.p.holeCount = 2;
        CHECK(compute(op, job, 0) && op.warnings.isEmpty());
        const QString c = code(op);
        dump(c);
        CHECK(!c.contains(QRegularExpression(QStringLiteral("M0?3\\b|M13"))) && c.contains(QStringLiteral("G00 C180.")) && c.contains(QStringLiteral("X25.6")) && c.contains(QStringLiteral("F4000")));
        CHECK(trial::used(trial::Program::Lathe, c).contains(QStringLiteral("kama-vurma")));
        for (const nc::Issue &i : nc::read(c, nc::Dialect::Lathe).issues) { std::fprintf(stderr, "  kama %d: %s\n", i.line, qPrintable(i.text)); CHECK(i.level != nc::Issue::Error); }
        CHECK_NEAR(op.moves[2].r, std::sqrt(91.0), 0.051);  // ilk vuruş köşelerden 0,05
        Job j = run(op);
        MilledStock ms;
        ms.seek(j, 0, -1);
        const Region tube{Poly{{-50, 10}, {0, 10}, {0, 20}, {-50, 20}}};
        const double cut = 3.14159265358979 * (400 - 100) * 50 - ms.remainingVolume(tube, 720);
        // delik kirişinin üstünde kalan alan: 6 x (12,8 - 10) + yay parçası
        const double half = std::asin(0.3), seg = 100 * half - 3 * std::sqrt(91.0), one = 6 * (12.8 - std::sqrt(91.0)) - seg;
        CHECK_NEAR(cut, 2 * one * 50, 0.02 * 2 * one * 50);
        op.p.keyZ1 = -30;  // arkası kapalı
        compute(op, job, 0);
        CHECK(op.warnings.filter(QStringLiteral("boşaltma")).size() == 1);
        CHECK(near(keyForBore(30).width, 8) && near(keyForBore(30.1).width, 10) && keyForBore(5).width == 0);
    }
    // Diş tabloları ve konik G76
    {
        for (int s = 1; s < int(ThreadStd::Count); ++s) CHECK(threadTable(ThreadStd(s), false).size() == threadTable(ThreadStd(s), true).size() && threadTable(ThreadStd(s), false).size() >= 9);
        auto find = [](ThreadStd s, bool in, const char *n) {
            for (const ThreadSpec &t : threadTable(s, in)) if (t.size == QString::fromLatin1(n)) return t;
            return ThreadSpec();
        };
        const ThreadSpec npt = find(ThreadStd::NPT, false, "NPT 1/2"), r = find(ThreadStd::R, false, "R 1/2"), g = find(ThreadStd::G, false, "G 1/2"), tr = find(ThreadStd::Tr, true, "Tr 20x4");
        CHECK_NEAR(npt.dia - 2 * npt.depth, 17.813, 0.01);  // ASME K0 = 0.7013 inç
        CHECK_NEAR(npt.pitch, 1.8143, 1e-3);
        CHECK_NEAR(r.dia, 20.955 - 8.2 / 16, 1e-6);
        CHECK_NEAR(g.dia - 2 * g.depth, 18.631, 0.002);     // ISO 228 diş dibi
        CHECK_NEAR(tr.dia, 20.5, 1e-9);
        CHECK_NEAR(tr.dia - 2 * tr.depth, 16, 1e-9);
        Operation op = makeOperation(OpKind::ThreadOD, job);
        op.p.pitch = r.pitch; op.p.threadDia = r.dia; op.p.threadDepth = r.depth; op.p.infeedAngle = r.angle; op.p.threadTaper = r.taper;
        op.p.threadZ0 = 0; op.p.threadZ1 = -13.2;
        CHECK(compute(op, job, 0));
        const QString c = code(op);
        dump(c);
        const auto mm = QRegularExpression(QStringLiteral("G76 X([0-9.]+) Z-13\\.2 R(-[0-9.]+) P")).match(c);
        CHECK(mm.hasMatch());
        CHECK_NEAR(mm.captured(1).toDouble(), r.dia - 2 * r.depth + 13.2 / 16, 0.002);
        CHECK_NEAR(mm.captured(2).toDouble(), -(op.p.threadStartZ() + 13.2) / 32, 0.002);
        CHECK(c.contains(QStringLiteral("55 Q")) && trial::used(trial::Program::Lathe, c).contains(QStringLiteral("konik-dis")));
        Operation in = makeOperation(OpKind::ThreadID, job);
        in.p.threadTaper = 1.0 / 16; in.p.threadDia = 24; in.p.pitch = 1.5; in.p.threadZ0 = 0; in.p.threadZ1 = -15;
        CHECK(compute(in, job, 0));
        const QString ci = code(in);
        dump(ci);
        CHECK(ci.contains(QRegularExpression(QStringLiteral("G76 X23\\.06\\d* Z-15\\. R0\\.6"))));
        op.p.threadTaper = 0;
        compute(op, job, 0);
        CHECK(!code(op).contains(QRegularExpression(QStringLiteral("G76 X.* R"))));
        // eski kayıtta alan yoksa silindirik
        lathe::OpParams q;
        QJsonObject o = q.toJson();
        o.remove(QStringLiteral("threadTaper"));
        lathe::OpParams q2;
        q2.fromJson(o);
        CHECK(q2.threadTaper == 0 && !q2.speedWave);
    }
    // Devir dalgalandırma: yalnız işaretli işlemde, kesmenin iki ucunda
    {
        job.stock.faceAllow = 1;
        Operation op = makeOperation(OpKind::Face, job);
        CHECK(compute(op, job, 0) && !code(op).contains(QStringLiteral("M180")));
        op.p.speedWave = true;
        const QString c = code(op);
        CHECK(c.indexOf(QStringLiteral("M180")) > c.indexOf(QStringLiteral("G97 S")) && c.indexOf(QStringLiteral("M181")) > c.lastIndexOf(QStringLiteral("G01")));
        CHECK(trial::used(trial::Program::Lathe, c).contains(QStringLiteral("devir-dalga")));
        Operation th = makeOperation(OpKind::ThreadOD, job);
        th.p.speedWave = true;
        compute(th, job, 0);
        CHECK(!code(th).contains(QStringLiteral("M180")));
        lathe::OpParams r;
        r.fromJson(op.p.toJson());
        CHECK(r.speedWave);
    }
}

// Tornada kılavuz: eksende G84 (M29), C ekseninde alından G84 / yandan G88, ön delik denetimi
static void testLatheTap() {
    using namespace lathe;
    using lathe::Operation;
    Job job;
    QString err;
    Mesh m = revolve(Poly{{0, 30}, {-60, 30}, {-60, 0}}, Poly{{0, 4.25}, {-30, 4.25}, {-32.6, 0}}, 96);
    job.setup.axis = 2;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.stock.diameter = 62; job.stock.length = 90; job.stock.faceAllow = 1; job.stock.grip = 20;
    int st = 1;
    auto add = [&](ToolKind k, double d, bool tap) {
        for (lathe::Tool t : standardCatalog())
            if (t.kind == k && t.tap == tap && !t.endMill && std::abs(t.dia - d) < 1e-6) { t.station = st++; job.tools.push_back(t); return t.station; }
        lathe::Tool t;
        t.kind = k; t.dia = d; t.station = st++; t.vc = 25; t.feed = 0.1; t.name = QStringLiteral("Matkap");
        job.tools.push_back(t);
        return t.station;
    };
    const int d85 = add(ToolKind::Drill, 8.5, false), m10 = add(ToolKind::Drill, 10, true);
    const int a5 = add(ToolKind::LiveAxial, 5, false), am6 = add(ToolKind::LiveAxial, 6, true);
    const int r5 = add(ToolKind::LiveRadial, 5, false), rm6 = add(ToolKind::LiveRadial, 6, true);
    // kılavuz ile matkap birbirinin yerine seçilmez, depo kaydı kılavuzu korur
    CHECK(makeOperation(OpKind::Drill, job).p.station == d85 && makeOperation(OpKind::Tap, job).p.station == m10);
    CHECK(makeOperation(OpKind::CDrillAxial, job).p.station == a5 && makeOperation(OpKind::CTapAxial, job).p.station == am6);
    CHECK(makeOperation(OpKind::CDrillRadial, job).p.station == r5 && makeOperation(OpKind::CTapRadial, job).p.station == rm6);
    lathe::Tool copy;
    copy.fromJson(job.tool(m10)->toJson());
    CHECK(copy.tap && near(copy.pitch, 1.5));

    auto push = [&](OpKind k) { job.ops.push_back(makeOperation(k, job)); return job.ops.size() - 1; };
    const size_t iD = push(OpKind::Drill);
    job.ops[iD].p.depth = 30; job.ops[iD].p.fullDiaDepth = true;
    const size_t iT = push(OpKind::Tap);
    CHECK(near(job.ops[iT].p.depth, 25) && near(job.ops[iT].p.pitch, 1.5));
    const size_t iA = push(OpKind::CDrillAxial);
    job.ops[iA].p.depth = 20; job.ops[iA].p.holeCount = 3; job.ops[iA].p.pcd = 40;
    const size_t iAT = push(OpKind::CTapAxial);
    CHECK(job.ops[iAT].p.holeCount == 3 && near(job.ops[iAT].p.pcd, 40));
    const size_t iR = push(OpKind::CDrillRadial);
    job.ops[iR].p.depth = 15; job.ops[iR].p.holeCount = 2; job.ops[iR].p.radialZ = -45;
    const size_t iRT = push(OpKind::CTapRadial);
    for (size_t i = 0; i < job.ops.size(); ++i) {
        CHECK(compute(job.ops[i], job, int(i)));
        for (const QString &w : job.ops[i].warnings) std::fprintf(stderr, "  %s: %s\n", qPrintable(job.ops[i].title()), qPrintable(w));
        CHECK(job.ops[i].warnings.isEmpty());
    }
    const PostSettings ps;
    const QString code = postFanuc(job, ps);
    if (qEnvironmentVariableIsSet("FURCAM_DUMP2")) std::fprintf(stderr, "%s\n", qPrintable(code));
    const nc::Program np = nc::read(code, nc::Dialect::Lathe);  // NC Kontrol kendi kodumuza uyarı vermez
    for (const nc::Issue &i : np.issues) std::fprintf(stderr, "  NC %d: %s\n", i.line, qPrintable(i.text));
    CHECK(np.count(nc::Issue::Warning) == 0 && np.count(nc::Issue::Error) == 0);
    const int rpm = job.ops[iT].p.rpm;
    CHECK(code.contains(QStringLiteral("M05\nG00 X0. Z16. M08\nZ6.\nM29 S%1\nG84 X0. Z-25. F1.5\nG80\n").arg(rpm)));
    const int la = job.ops[iAT].p.liveRpm, lr = job.ops[iRT].p.liveRpm;
    CHECK(code.count(QStringLiteral("M29 S%1\nG84 Z-").arg(la)) == 3 && code.count(QStringLiteral("M29 S%1\nG88 X").arg(lr)) == 2);
    CHECK(code.contains(QStringLiteral(" F%1.").arg(la)));  // M6x1: mm/dk = devir
    const lathe::SimResult sr = simulate(job);
    for (const QString &w : sr.warnings) std::fprintf(stderr, "  kılavuz sim: %s\n", qPrintable(w));
    CHECK(sr.warnings.isEmpty());
    // yüzer tutucu: M29 yazılmaz; ayar kayıtta kalır
    PostSettings p2 = ps;
    p2.tapM.clear();
    p2.liveTapM.clear();
    PostSettings p3;
    p3.fromJson(p2.toJson());
    CHECK(p3.tapM.isEmpty() && !postFanuc(job, p3).contains(QStringLiteral("M29")));
    // uyarılar: ön delik yok / yanlış çap / kısa delik
    Job b = job;
    b.ops = {job.ops[iT]};
    compute(b.ops[0], b, 0);
    CHECK(b.ops[0].warnings.join(' ').contains(QStringLiteral("Önce delik gerekli")));
    b = job;
    b.ops[iD].p.depth = 26;
    compute(b.ops[iT], b, int(iT));
    CHECK(b.ops[iT].warnings.join(' ').contains(QStringLiteral("dibe çarpabilir")));
    for (lathe::Tool &t : b.tools) if (t.station == d85) t.dia = 9.5;
    compute(b.ops[iT], b, int(iT));
    CHECK(b.ops[iT].warnings.join(' ').contains(QStringLiteral("Ön delik")));
    b = job;
    b.ops[iAT].p.startAngle += 20;
    compute(b.ops[iAT], b, int(iAT));
    CHECK(!b.ops[iAT].warnings.isEmpty());
}

// Unsurlardan otomatik programlama: takımsız program, takımlar depodan
static void testLatheAuto() {
    using namespace lathe;
    auto show = [](const char *name, const AutoPlan &p) {
        std::fprintf(stderr, "%s\n", name);
        for (const AutoRow &r : p.rows)
            std::fprintf(stderr, "  [%c] T%d %s | %s | %s\n", r.ok ? 'x' : ' ', r.op.p.station, qPrintable(r.op.title()), qPrintable(r.target), qPrintable(r.note));
        std::fprintf(stderr, "  eksik: %s | not: %s\n", qPrintable(p.missing.join("; ")), qPrintable(p.notes.join("; ")));
    };
    auto run = [](Job job, const AutoPlan &p) {  // işaretli satırlar programa girince simülasyon temiz olmalı
        job.tools = p.tools;
        job.ops.clear();
        for (const AutoRow &r : p.rows)
            if (r.ok) job.ops.push_back(r.op);
        const lathe::SimResult sr = simulate(job);
        for (const QString &w : sr.warnings) std::fprintf(stderr, "  sim: %s\n", qPrintable(w));
        CHECK(sr.gougeArea < 0.05);
        CHECK(!postFanuc(job, PostSettings()).isEmpty());
    };
    auto count = [](const AutoPlan &p, OpKind k) { int n = 0; for (const AutoRow &r : p.rows) n += r.op.kind == k; return n; };
    const std::vector<lathe::Tool> depot = standardCatalog();
    QString err;
    Job job;
    CHECK(extractProfile(makeTestShaft(), job.setup, job.profile, &err));
    job.stock.diameter = 55; job.stock.length = 130; job.stock.faceAllow = 1; job.stock.grip = 30;
    const std::vector<LatheFeature> fs = findLatheFeatures(job, nullptr, LatheFeatureOptions());
    const AutoPlan p = planLatheAuto(job, fs, depot, AutoRules());
    show("oto: mil", p);
    CHECK(count(p, OpKind::Face) == 1 && count(p, OpKind::RoughOD) == 1 && count(p, OpKind::FinishOD) == 1 && count(p, OpKind::GrooveOD) >= 1);
    CHECK(count(p, OpKind::Drill) == 1 && count(p, OpKind::CenterDrill) == 1 && count(p, OpKind::Part) == 1);
    CHECK(p.rows.front().op.kind == OpKind::Face && p.rows.back().op.kind == OpKind::Part);
    for (const AutoRow &r : p.rows) CHECK(r.ok == (r.op.kind != OpKind::ThreadOD));  // diş tahmini işaretsiz
    std::set<int> st;
    for (const lathe::Tool &t : p.tools) CHECK(st.insert(t.station).second);
    CHECK(p.fromDepot.size() == p.tools.size());
    run(job, p);
    // programdaki takım önce ve kendi numarasıyla
    Job j2 = job;
    j2.tools = standardTools();
    const AutoPlan p2 = planLatheAuto(j2, fs, depot, AutoRules());
    show("oto: mil, programda takım var", p2);
    for (const AutoRow &r : p2.rows)
        if (r.op.kind == OpKind::Face || r.op.kind == OpKind::RoughOD) CHECK(r.op.p.station == 1);
    run(j2, p2);
    // kurallar: yalnız bitirme; JSON gidiş dönüş
    AutoRules ru;
    ru.face = ru.rough = ru.groove = ru.drill = ru.thread = ru.part = false;
    AutoRules rj;
    rj.fromJson(ru.toJson());
    const AutoPlan p3 = planLatheAuto(job, fs, depot, rj);
    CHECK(p3.rows.size() == 1 && p3.rows[0].op.kind == OpKind::FinishOD);
    // burç: içi tornalanan boydan boya kademeli delik, ön matkap küçük seçilir
    Job b;
    b.setup.axis = 2;
    CHECK(extractProfile(revolve(Poly{{0, 29}, {-1, 30}, {-50, 30}}, Poly{{0, 20}, {-20, 20}, {-20, 15}, {-50, 15}}, 96), b.setup, b.profile, &err));
    b.stock.diameter = 65; b.stock.length = 100; b.stock.faceAllow = 1; b.stock.grip = 25;
    const AutoPlan pb = planLatheAuto(b, findLatheFeatures(b, nullptr, LatheFeatureOptions()), depot, AutoRules());
    show("oto: burç", pb);
    CHECK(count(pb, OpKind::RoughID) == 1 && count(pb, OpKind::FinishID) == 1);
    for (const AutoRow &r : pb.rows)
        for (const lathe::Tool &t : pb.tools)
            if (t.station == r.op.p.station && r.op.kind == OpKind::Drill) CHECK(t.dia <= 29 && t.dia >= 16);
    run(b, pb);
    // diş altı çapında kör delik: matkap + işaretsiz kılavuz önerisi
    Job c;
    c.setup.axis = 2;
    CHECK(extractProfile(revolve(Poly{{0, 20}, {-40, 20}, {-40, 0}}, Poly{{0, 4.25}, {-25, 4.25}, {-27.6, 0}}, 96), c.setup, c.profile, &err));
    c.stock.diameter = 45; c.stock.length = 80; c.stock.faceAllow = 1; c.stock.grip = 20;
    if (qEnvironmentVariableIsSet("FURCAM_DUMP2")) for (const QPointF &q : c.profile.inner) std::fprintf(stderr, "  ic %.3f %.3f\n", q.x(), q.y());
    const AutoPlan pc = planLatheAuto(c, findLatheFeatures(c, nullptr, LatheFeatureOptions()), depot, AutoRules());
    show("oto: M10 delik", pc);
    CHECK(count(pc, OpKind::Tap) == 1);
    for (const AutoRow &r : pc.rows) if (r.op.kind == OpKind::Tap) CHECK(!r.ok && r.op.p.depth < 25 - 2 * 1.5 + 1e-6);
    run(c, pc);
    // boru kütük: matkap yok
    b.stock.boreDia = 28;
    const AutoPlan pt = planLatheAuto(b, findLatheFeatures(b, nullptr, LatheFeatureOptions()), depot, AutoRules());
    show("oto: boru", pt);
    CHECK(count(pt, OpKind::Drill) == 0 && count(pt, OpKind::FinishID) == 1);
    run(b, pt);
}

static void testLatheCMill() {
    using namespace lathe;
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("c-ekseni.step"));
    QString err;
    if (!cadimport::available()) return;
    CHECK(cadimport::makeCAxisTestPart(path, &err));
    if (qEnvironmentVariableIsSet("FURCAM_CMILL_STEP")) QFile::copy(path, qEnvironmentVariable("FURCAM_CMILL_STEP"));
    Mesh mesh;
    CHECK(cadimport::load(path, mesh, 0.01, &err));
    lathe::Job job;
    CHECK(extractProfile(mesh, job.setup, job.profile, &err));
    job.stock.diameter = 52; job.stock.length = 85; job.stock.faceAllow = 1;
    const Mesh world = modelToWorld(mesh, job.profile);
    LatheFeatureOptions fo;
    QElapsedTimer tm;
    tm.start();
    const std::vector<LatheFeature> fs = findLatheFeatures(job, &world, fo);
    std::printf("  C freze unsur bulma: %lld ms\n", static_cast<long long>(tm.elapsed()));
    const LatheFeature *hexF = nullptr, *slotF = nullptr, *keyF = nullptr;
    int radialHoles = 0, nFace = 0, nSide = 0;
    for (const LatheFeature &f : fs) {
        if (f.isMill()) std::printf("  %s: %s\n", qPrintable(f.typeName()), qPrintable(f.describe()));
        if (f.type == LatheFeature::RadialHoles) ++radialHoles;
        if (f.type == LatheFeature::FaceMill) { ++nFace; if (f.mill.open) hexF = &f; else slotF = &f; }
        if (f.type == LatheFeature::SideMill) { ++nSide; keyF = &f; }
    }
    CHECK(radialHoles == 1);
    CHECK(nFace == 2 && nSide == 1);   // radyal delik freze unsuru sayılmaz
    CHECK(hexF && std::abs(hexF->depth - 14) < 0.1);
    CHECK(slotF && std::abs(slotF->depth - 5) < 0.1 && std::abs(slotF->width - 20) < 0.3 && std::abs(slotF->length - 8) < 0.3);
    CHECK(keyF && std::abs(keyF->depth - 4) < 0.15 && std::abs(keyF->length - 28) < 0.3);
    if (!hexF || !slotF || !keyF) return;
    // takımlar: eksenel Ø10 ve Ø6, radyal Ø6 parmak freze
    auto mill = [](int st, ToolKind k, double d) {
        lathe::Tool t;
        t.station = st; t.kind = k; t.dia = d; t.endMill = true; t.fluteLen = 30; t.vc = 100; t.feed = 0.1;
        t.name = QStringLiteral("Freze Ø%1").arg(d);
        t.holder = QStringLiteral("ER20");
        t.deriveHolder();
        return t;
    };
    job.tools = standardTools();
    job.tools.push_back(mill(13, ToolKind::LiveAxial, 10));
    job.tools.push_back(mill(14, ToolKind::LiveAxial, 6));
    job.tools.push_back(mill(15, ToolKind::LiveRadial, 6));
    job.tools.push_back(mill(16, ToolKind::LiveRadial, 8));
    // simülasyon hacmi: tam tornalanmış parçadan frezeler çıkınca STEP modelinin hacmi kalmalı (radyal delik dahil)
    {
        lathe::Job j = job;
        j.ops.clear();
        for (const auto &[f, k, st] : {std::tuple{hexF, OpKind::CMillFace, 13}, std::tuple{slotF, OpKind::CMillFace, 14}, std::tuple{keyF, OpKind::CMillSide, 16}}) {
            lathe::Operation op = makeOperation(k, j);
            op.p.station = st;
            applyFeature(op, *f, j);
            CHECK(compute(op, j, int(j.ops.size())));
            j.ops.push_back(op);
        }
        for (const LatheFeature &f : fs)
            if (f.type == LatheFeature::RadialHoles) {
                j.tools.push_back(mill(17, ToolKind::LiveRadial, f.dia));
                lathe::Operation op = makeOperation(OpKind::CDrillRadial, j);
                applyFeature(op, f, j);
                op.p.station = 17;
                CHECK(compute(op, j, int(j.ops.size())));
                j.ops.push_back(op);
            }
        double partV = 0;
        for (const Triangle &t : world.triangles) partV += QVector3D::dotProduct(t.v[0], QVector3D::crossProduct(t.v[1], t.v[2])) / 6.0;
        partV = std::abs(partV);
        const Region full = partRegion(job.profile);
        MilledStock ms;
        QElapsedTimer mt;
        mt.start();
        const double v0 = ms.remainingVolume(full);
        double prev = v0;
        for (int oi = 0; oi < int(j.ops.size()); ++oi) {
            ms.seek(j, oi, -1);
            const double v = ms.remainingVolume(full);
            std::printf("  freze hacmi %s: %.1f mm³ (%lld ms)\n", qPrintable(j.ops[size_t(oi)].title()), prev - v, static_cast<long long>(mt.restart()));
            CHECK(v < prev - 10);
            prev = v;
        }
        std::printf("  tornalanmış %.1f, kalan %.1f, model %.1f mm³ (fark %.1f)\n", v0, prev, partV, prev - partV);
        CHECK(std::abs(prev - partV) < 0.01 * (v0 - partV) + 0.002 * partV);
        // adım adım ve geri sararak aynı sonuç
        const int last = int(j.ops.size()) - 1, n1 = int(j.ops[1].moves.size());
        ms.seek(j, 1, n1 / 2);
        const double half = ms.volume();
        MilledStock st2;
        for (int i = 0; i <= n1 / 2; i += 3) st2.seek(j, 1, i);
        st2.seek(j, 1, n1 / 2);
        CHECK(std::abs(st2.volume() - half) < 0.5);
        std::printf("  adım adım: %.2f / %.2f (%lld ms)\n", st2.volume(), half, static_cast<long long>(mt.restart()));
        ms.seek(j, last, -1);
        CHECK(std::abs(ms.remainingVolume(full) - prev) < 0.5);
        mt.restart();
        const Mesh mm = ms.mesh(full);
        std::printf("  ağ: %zu üçgen, %lld ms\n", mm.triangles.size(), static_cast<long long>(mt.elapsed()));
        CHECK(!mm.empty() && mm.triangles.size() < 60000);
        // kama kanalının C açısındaki kesit: üst yarı kanal tabanında (r 21), alt yarı tam çapta
        double cKey = 0, zKey = 0;
        for (const lathe::Move &m : j.ops[2].moves) if (m.type != lathe::Move::Rapid) { cKey = m.c; zKey = m.z; }
        double up = 0, down = 0, zLo = 1e9, zHi = -1e9;
        for (const Poly &q : ms.section(full, cKey))
            for (size_t i = 0; i < q.size(); ++i) {
                const QPointF a = q[i], b = q[(i + 1) % q.size()];
                zLo = std::min(zLo, a.x()); zHi = std::max(zHi, a.x());
                if ((a.x() - zKey) * (b.x() - zKey) > 0 || std::abs(a.x() - b.x()) < 1e-9) continue;
                const double r = a.y() + (b.y() - a.y()) * (zKey - a.x()) / (b.x() - a.x());
                up = std::max(up, r); down = std::min(down, r);
            }
        std::printf("  kesit C%.1f Z%.1f: üst %.2f, alt %.2f, Z %.1f / %.1f\n", cKey, zKey, up, down, zLo, zHi);
        CHECK(std::abs(up - 21) < 0.1 && std::abs(down + 25) < 0.1);
        CHECK(std::abs(zLo - job.profile.zMin) < 0.05 && std::abs(zHi) < 0.05);
    }
    struct Case { const LatheFeature *f; OpKind k; int st; int mode = 0; double from = 0, to = 0; };  // from / to: unsur önünden mm, yalnız bu Z aralığı
    for (const Case &c : {Case{hexF, OpKind::CMillFace, 13}, Case{slotF, OpKind::CMillFace, 14}, Case{keyF, OpKind::CMillSide, 15}, Case{keyF, OpKind::CMillSide, 16}, Case{keyF, OpKind::CMillSide, 15, 1},
                          Case{keyF, OpKind::CMillSide, 15, 0, 0, 10}, Case{keyF, OpKind::CMillSide, 15, 0, 9, 19}, Case{keyF, OpKind::CMillSide, 15, 0, 1, 27}, Case{keyF, OpKind::CMillSide, 15, 0, 18, 28},
                          Case{keyF, OpKind::CMillSide, 15, 1, 0, 10}, Case{keyF, OpKind::CMillSide, 15, 1, 9, 19}, Case{keyF, OpKind::CMillSide, 15, 1, 1, 27}, Case{keyF, OpKind::CMillSide, 16, 0, 9, 19}}) {
        lathe::Operation op = makeOperation(c.k, job);
        op.p.station = c.st;
        op.p.millSideMode = c.mode;
        applyFeature(op, *c.f, job);
        const bool part = c.to > c.from;
        if (part) { op.p.zRange = true; op.p.zrFrom = c.f->zFront - c.from; op.p.zrTo = c.f->zFront - c.to; }
        CHECK(compute(op, job, 0));
        const lathe::Tool *t = job.tool(c.st);
        if (!part) {
            lathe::Job j1 = job;
            j1.ops = {op};
            const nc::Program pr = nc::read(postFanuc(j1, PostSettings()), nc::Dialect::Lathe);
            std::vector<std::pair<QVector3D, QVector3D>> path;
            auto P = [](const lathe::Move &q) { const double k = q.c * 3.14159265358979 / 180; return QVector3D(float(q.z), float(q.r * std::sin(k)), float(q.r * std::cos(k))); };
            for (size_t i = 1; i < op.moves.size(); ++i)
                if (op.moves[i].type != lathe::Move::Rapid) path.emplace_back(P(op.moves[i - 1]), P(op.moves[i]));
            const double dev = ncDeviation(pr, path, false);
            reportNc(qPrintable(op.title()), pr, dev);
            CHECK(dev < 0.05);
            CHECK(pr.count(nc::Issue::Error) == 0 && pr.count(nc::Issue::Warning) == 0);
        }
        if (part) {
            // takım kenarı seçilen aralığın dışına taşmaz
            double lo = 1e9, hi = -1e9;
            for (const lathe::Move &m : op.moves) if (m.type != lathe::Move::Rapid) { lo = std::min(lo, m.z - t->dia / 2); hi = std::max(hi, m.z + t->dia / 2); }
            std::printf("  aralık %.3f / %.3f, kesilen %.3f / %.3f\n", op.p.zrFrom, op.p.zrTo, hi, lo);
            CHECK(hi < op.p.zrFrom + 0.05 && lo > op.p.zrTo - 0.05);
        }
        std::printf("  %s: %zu hareket, uyarı: %s\n", qPrintable(op.title()), op.moves.size(), qPrintable(op.warnings.join("; ")));
        // oyma denetimi: takım tabanı çevresi ve gövdesi parçaya girmemeli (0.05 tolerans)
        int gouge = 0, samples = 0;
        double zMinCut = 1e9, rMinCut = 1e9;
        const double rr = t->dia / 2 - 0.05;
        for (size_t i = 1; i < op.moves.size(); ++i) {
            const lathe::Move &a = op.moves[i - 1], &b = op.moves[i];
            if (b.type == lathe::Move::Rapid) continue;
            for (int s = 0; s <= 4; ++s) {
                const double u = s / 4.0;
                // kutupsal/silindirik ara nokta
                lathe::Move m = b;
                if (c.k == OpKind::CMillFace) {
                    const double ca = a.c * M_PI / 180, cb = b.c * M_PI / 180;
                    const double x = (1 - u) * a.r * std::cos(ca) + u * b.r * std::cos(cb), y = (1 - u) * a.r * std::sin(ca) + u * b.r * std::sin(cb);
                    m.z = (1 - u) * a.z + u * b.z;
                    zMinCut = std::min(zMinCut, m.z);
                    for (int k = 0; k < 12; ++k) {
                        const double th = 2 * M_PI * k / 12;
                        for (double h : {0.02, 2.0, 6.0}) {
                            ++samples;
                            if (insideMesh(world, QVector3D(float(m.z + h), float(y + rr * std::sin(th)), float(x + rr * std::cos(th))))) ++gouge;
                        }
                    }
                } else {
                    m.z = (1 - u) * a.z + u * b.z;
                    m.c = (1 - u) * a.c + u * b.c;
                    m.r = (1 - u) * a.r + u * b.r;
                    rMinCut = std::min(rMinCut, m.r);
                    const double cc = m.c * M_PI / 180;
                    const QVector3D ax(0, float(std::sin(cc)), float(std::cos(cc))), tg(0, float(std::cos(cc)), float(-std::sin(cc)));
                    for (int k = 0; k < 12; ++k) {
                        const double th = 2 * M_PI * k / 12;
                        for (double h : {0.02, 1.5, 3.5}) {
                            ++samples;
                            const QVector3D p = QVector3D(float(m.z), 0, 0) + ax * float(m.r + h) + QVector3D(float(rr * std::cos(th)), 0, 0) + tg * float(rr * std::sin(th));
                            if (insideMesh(world, p)) {
                                if (gouge < 6) std::printf("      oyma: hareket %zu y%.0f z %.3f r %.3f c %.3f h %.2f th %d\n", i, b.y, m.z, m.r, m.c, h, k);
                                ++gouge;
                            }
                        }
                    }
                }
            }
        }
        std::printf("    oyma: %d / %d örnek, en derin z %.3f r %.3f\n", gouge, samples, zMinCut, rMinCut);
        CHECK(gouge == 0);
        if (c.k == OpKind::CMillFace) CHECK(std::abs(zMinCut - c.f->zBack) < 0.02);
        else CHECK(std::abs(rMinCut - 21) < (c.st == 16 || c.mode == 1 ? 0.02 : 0.05));  // Ø8 = kanal eni: tam düz taban; Ø6: C bölüntülü pasolar (G07.1: orta paso tam ölçü)
        // NC
        lathe::Job j2 = job;
        j2.ops = {op};
        const QString nc = postFanuc(j2, lathe::PostSettings());
        if (c.k == OpKind::CMillFace) {
            CHECK(nc.contains(QStringLiteral("G12.1")) && nc.contains(QStringLiteral("G13.1")) && nc.contains(QStringLiteral("M67")));
            CHECK(!nc.section(QStringLiteral("G12.1 (KUTUPSAL"), 1).section(QStringLiteral("G13.1"), 0, 0).contains(QStringLiteral("G00")));
        } else if (c.mode == 0) {
            CHECK(!nc.contains(QStringLiteral("G07.1")) && nc.contains(QStringLiteral("M68")));
        } else {
            CHECK(nc.contains(QStringLiteral("G07.1 C")) && nc.contains(QStringLiteral("G07.1 C0")));
            const QStringList blocks = nc.split(QStringLiteral("G07.1 C"));
            for (int i = 1; i < blocks.size(); ++i)
                if (!blocks[i].startsWith('0')) CHECK(!blocks[i].section(QStringLiteral("G07.1 C0"), 0, 0).contains(QStringLiteral("G00")));
        }
        CHECK(nc.contains(QStringLiteral("G98")) && nc.contains(QStringLiteral("M13")));
        if (qEnvironmentVariableIsSet("FURCAM_CMILL_NC")) {
            QFile f(qEnvironmentVariable("FURCAM_CMILL_NC") + QStringLiteral("-%1-%2.nc").arg(c.st).arg(c.mode));
            if (f.open(QIODevice::WriteOnly)) f.write(nc.toUtf8());
        }
        // proje gidiş-dönüş: unsur geometrisi kaydedilir
        lathe::Operation back;
        back.fromJson(op.toJson());
        CHECK(back.mill.valid() && back.mill.zs.size() == op.mill.zs.size());
        CHECK(compute(back, job, 0) && back.moves.size() == op.moves.size());
    }
}

static void testLatheHolders() {
    using namespace lathe;
    // SL 2500M: dış kalemler 25x25 kare saplı, iç kalemler yuvarlak saplı bara
    lathe::Tool t;
    t.kind = ToolKind::ODTurn; t.holder = QStringLiteral("PCLNR 2525M12");
    t.deriveHolder();
    CHECK(!t.roundShank && std::abs(t.shankB - 25) < 1e-9 && std::abs(t.shankH - 25) < 1e-9 && std::abs(t.holderL - 150) < 1e-9);
    CHECK(std::abs(t.holderF - 32) < 1e-9);
    CHECK(!t.holder2D().empty());
    lathe::Tool b;
    b.kind = ToolKind::IDTurn; b.holder = QStringLiteral("S20S-SCLCR09"); b.dia = 25;
    b.deriveHolder();
    CHECK(b.roundShank && std::abs(b.shankB - 20) < 1e-9 && std::abs(b.holderL - 250) < 1e-9);
    for (const lathe::Tool &x : standardTools()) {
        CHECK(!x.holder2D().empty());
        if (x.isInternal()) {
            CHECK(x.roundShank);
        } else if (!x.isLive() && x.kind != ToolKind::Drill && x.kind != ToolKind::CenterDrill) {
            CHECK(!x.roundShank && std::abs(x.shankB - 25) < 1e-9);
        }
    }
    // NC program başında G54
    lathe::Job job;
    job.tools = standardTools();
    Mesh m = makeTestShaft();
    job.setup.axis = 2;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.ops.push_back(makeOperation(OpKind::Face, job));
    compute(job.ops.back(), job, 0);
    lathe::PostSettings ps;
    const QStringList lines = postFanuc(job, ps).split('\n');
    int firstCode = -1;
    for (int i = 0; i < lines.size(); ++i)
        if (!lines[i].startsWith('%') && !lines[i].startsWith('O') && !lines[i].startsWith('(') && !lines[i].trimmed().isEmpty()) { firstCode = i; break; }
    CHECK(firstCode >= 0 && lines[firstCode].startsWith(QStringLiteral("G54")));
}

static void testLatheV038() {
    using namespace lathe;
    using lathe::Operation;
    Mesh m = makeTestShaft();
    Job job;
    job.setup.axis = 2;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.stock.diameter = 55; job.stock.length = 118; job.stock.faceAllow = 1; job.stock.grip = 32;
    job.tools = standardTools();
    PostSettings ps;
    // 1) Alın + kaba + kaba aynı takım (T0101): tek T0101, arada G28 yok
    {
        Job j = job;
        for (OpKind k : {OpKind::Face, OpKind::RoughOD, OpKind::StraightTurn}) j.ops.push_back(makeOperation(k, j));
        j.ops[2].p.station = j.ops[0].p.station;
        j.ops[1].p.station = j.ops[0].p.station;
        j.ops[2].p.straightDia = 52; j.ops[2].p.straightZ = -10;
        for (size_t i = 0; i < j.ops.size(); ++i) CHECK(compute(j.ops[i], j, int(i)));
        const QString nc = postFanuc(j, ps);
        const QString tc = j.tool(j.ops[0].p.station)->tCode();
        CHECK(nc.count(QRegularExpression(QStringLiteral("^%1$").arg(tc), QRegularExpression::MultilineOption)) == 1);
        CHECK(nc.count(QStringLiteral("G28 U0.")) == 2);  // başta ve sonda
        CHECK(nc.count(QStringLiteral("AYNI TAKIM")) == 2);
        CHECK(!nc.contains(QStringLiteral("M01")));
        if (qEnvironmentVariableIsSet("FURCAM_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(nc));
        // simülasyon: aynı takım geçişlerinde hızlı harekette çarpışma yok
        const lathe::SimResult sr = simulate(j);
        for (const QString &w : sr.warnings) std::fprintf(stderr, "  v038 sim: %s\n", qPrintable(w));
        // farklı takım araya girince yine değişim
        j.ops[1].p.station = 2;
        for (size_t i = 0; i < j.ops.size(); ++i) compute(j.ops[i], j, int(i));
        CHECK(postFanuc(j, ps).count(QStringLiteral("G28 U0.")) == 4);
    }
    // 2) Delme çevrimleri
    {
        Job j = job;
        j.ops.push_back(makeOperation(OpKind::Drill, j));
        Operation &d = j.ops[0];
        d.p.depth = 30; d.p.peck = 4; d.p.dwell = 0.3;
        struct C { int cyc; const char *must; const char *mustNot; };
        for (const C &c : {C{0, "G74 Z", "G83"}, C{1, "G83 X0. Z", "G74"}, C{2, "G83 X0. Z", "Q4000"}, C{3, "G81 X0. Z", "G83"}, C{4, "G01 Z", "G83"}}) {
            d.p.drillCycle = c.cyc;
            d.moves.clear();
            CHECK(compute(d, j, 0));
            const QString nc = postFanuc(j, ps);
            const bool ok = nc.contains(QLatin1String(c.must)) && !nc.contains(QLatin1String(c.mustNot));
            if (!ok) std::fprintf(stderr, "  delme çevrimi %d:\n%s\n", c.cyc, qPrintable(nc));
            CHECK(ok);
            if (c.cyc >= 1 && c.cyc <= 3) CHECK(nc.contains(QStringLiteral("\nG80\n")));
            if (c.cyc == 1) CHECK(nc.contains(QStringLiteral("Q4000")) && nc.contains(QStringLiteral(" P300")) && nc.contains(QStringLiteral(" R-1.")));
            double zmin = 0;
            for (const lathe::Move &mv : d.moves) zmin = std::min(zmin, mv.z);
            CHECK(std::abs(zmin + 30) < 1e-6);
        }
    }
    // 3) İç kaba alından (+X): her Z seviyesinde X yönünde kesim, simülasyonda parçaya dalma yok
    {
        Job j;
        j.setup.axis = 2;
        Mesh mi = revolve(Poly{{0, 30}, {-60, 30}}, Poly{{0, 15}, {-20, 15}, {-20, 11}, {-30, 11}, {-30, 8}, {-60, 8}}, 64);
        CHECK(extractProfile(mi, j.setup, j.profile, &err));
        j.stock.diameter = 62; j.stock.length = 80; j.stock.faceAllow = 1; j.stock.boreDia = 16; j.stock.grip = 15;
        j.tools = standardTools();
        j.ops.push_back(makeOperation(OpKind::RoughID, j));
        j.ops[0].p.cutDir = 2;
        for (size_t i = 0; i < j.ops.size(); ++i) CHECK(compute(j.ops[i], j, int(i)));
        const Operation &o = j.ops[0];
        int xCuts = 0, zCuts = 0;
        for (size_t i = 1; i < o.moves.size(); ++i) {
            const lathe::Move &a = o.moves[i - 1], &b = o.moves[i];
            if (b.type != lathe::Move::Feed) continue;
            if (std::abs(b.z - a.z) < 1e-6 && b.r > a.r + 0.5) ++xCuts;
            if (std::abs(b.r - a.r) < 1e-6 && b.z < a.z - 0.5) ++zCuts;
        }
        if (qEnvironmentVariableIsSet("FURCAM_DUMP2")) {
            for (const QPointF &q : j.profile.inner) std::fprintf(stderr, "  ic %.3f %.3f\n", q.x(), q.y());
            for (const lathe::Move &mv : o.moves) std::fprintf(stderr, "    %s Z%.3f R%.3f\n", mv.type == lathe::Move::Rapid ? "G0" : "G1", mv.z, mv.r);
        }
        std::fprintf(stderr, "  iç kaba alından: X kesim %d, Z kesim %d, uyarı: %s\n", xCuts, zCuts, qPrintable(o.warnings.join("; ")));
        CHECK(xCuts >= 3);
        const lathe::SimResult sr = simulate(j);
        for (const QString &w : sr.warnings) std::fprintf(stderr, "  iç alından sim: %s\n", qPrintable(w));
        CHECK(sr.gougeArea < 0.05);
    }
    // 4) Kısmi işleme kaldırıldı: eski kayıttaki Z sınırı yok sayılır; eski ilerleme yüzdesi ilerlemeye katılır
    {
        lathe::OpParams q; q.limitZ = true; q.zFrom = -5; q.zTo = -10; q.limitX = true; q.feed = 0.2; q.feedPct = 50;
        lathe::OpParams q2; q2.fromJson(q.toJson());
        CHECK(!q2.limitZ && !q2.limitX);
        CHECK(std::abs(q2.feed - 0.1) < 1e-9 && std::abs(q2.feedPct - 100) < 1e-9);
        Job j = job;
        j.ops.push_back(makeOperation(OpKind::RoughOD, j));
        CHECK(compute(j.ops[0], j, 0));
        Job j2 = job;
        j2.ops.push_back(makeOperation(OpKind::RoughOD, j2));
        j2.ops[0].p.limitZ = true; j2.ops[0].p.zFrom = -5; j2.ops[0].p.zTo = -10;
        CHECK(compute(j2.ops[0], j2, 0));
        CHECK(j.ops[0].moves.size() == j2.ops[0].moves.size());
    }
}

static void testLatheProjectFile() {
    using namespace lathe;
    using lathe::Operation;
    Mesh m = makeTestShaft();
    m.name = QStringLiteral("Örnek Şaft.step");
    for (size_t i = 0; i < m.triangles.size(); ++i) m.triangles[i].face = int(i % 7);
    Job job;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.stock.diameter = 55;
    job.stock.length = 100;
    job.stock.faceAllow = 1;
    job.stock.grip = 12;
    job.tools = standardTools();
    for (OpKind k : {OpKind::Face, OpKind::Drill, OpKind::RoughOD, OpKind::FinishOD, OpKind::GrooveOD, OpKind::ThreadOD, OpKind::StraightTurn, OpKind::Part}) {
        Operation op = makeOperation(k, job);
        if (k == OpKind::ThreadOD) { op.p.threadDia = 30; op.p.threadZ0 = 0; op.p.threadZ1 = -26; }
        if (k == OpKind::StraightTurn || k == OpKind::Face || k == OpKind::GrooveOD) op.p.useCycle = true;
        job.ops.push_back(op);
    }
    for (int i = 0; i < int(job.ops.size()); ++i) compute(job.ops[size_t(i)], job, i);
    PostSettings post;
    const QString nc = postFanuc(job, post, nullptr);
    CHECK(nc.contains(QStringLiteral("M30")));

    ProjectFile pf;
    pf.state = job.toJson();
    pf.state["nc"] = nc;
    pf.mesh = m;
    pf.cadData = QByteArray("ISO-10303-21; deneme");
    pf.cadSuffix = QStringLiteral("step");
    pf.ops = job.ops;
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("Mil ş.tcam"));
    CHECK(saveProjectFile(path, pf, &err));
    CHECK(isProjectFile(path));
    ProjectFile r;
    CHECK(loadProjectFile(path, r, &err));
    CHECK(r.mesh.name == m.name && r.mesh.triangles.size() == m.triangles.size());
    bool facesOk = r.mesh.triangles.size() == m.triangles.size();
    for (size_t i = 0; facesOk && i < m.triangles.size(); ++i)
        facesOk = r.mesh.triangles[i].face == m.triangles[i].face && r.mesh.triangles[i].v[1] == m.triangles[i].v[1];
    CHECK(facesOk);
    CHECK(r.cadData == pf.cadData && r.cadSuffix == QStringLiteral("step"));
    CHECK(r.state.value("nc").toString() == nc);
    CHECK(r.ops.size() == job.ops.size());
    // ayarlar JSON'dan, hesaplanmış veriler dosyadan: NC kodu bit bit aynı çıkmalı
    Job j2;
    j2.fromJson(r.state);
    j2.profile = job.profile;
    CHECK(j2.ops.size() == job.ops.size() && j2.tools.size() == job.tools.size());
    bool same = j2.ops.size() == r.ops.size();
    for (size_t i = 0; same && i < j2.ops.size(); ++i) {
        copyComputed(r.ops[i], j2.ops[i]);
        const Operation &a = job.ops[i], &b = j2.ops[i];
        same = a.kind == b.kind && a.moves.size() == b.moves.size() && a.cycles.size() == b.cycles.size() &&
               a.cycleContour.size() == b.cycleContour.size() && a.warnings == b.warnings && !b.dirty;
        for (size_t k = 0; same && k < a.moves.size(); ++k)
            same = a.moves[k].type == b.moves[k].type && a.moves[k].z == b.moves[k].z && a.moves[k].r == b.moves[k].r && a.moves[k].feedPct == b.moves[k].feedPct;
    }
    CHECK(same);
    CHECK(postFanuc(j2, post, nullptr) == nc);
    // .tcam olmayan dosya reddedilir
    QFile bad(dir.filePath(QStringLiteral("bozuk.tcam")));
    CHECK(bad.open(QIODevice::WriteOnly));
    bad.write("FURCAMPJ...");
    bad.close();
    CHECK(!isProjectFile(bad.fileName()));
    CHECK(!loadProjectFile(bad.fileName(), r, &err) && !err.isEmpty());
}

static void testLatheCycles() {
    using namespace lathe;
    using lathe::Operation;
    using lathe::SimResult;
    // ISO uç kodu
    {
        lathe::Tool t;
        CHECK(t.applyIsoInsert("DCMT 11T304"));
        CHECK(t.shape == 'D' && near(t.edgeLen, 11) && near(t.noseR, 0.4));
        CHECK(near(t.icDia(), 11 * std::sin(55 * 3.14159265358979 / 180), 1e-6));
        CHECK(t.applyIsoInsert("CNMG120408") && near(t.noseR, 0.8) && t.shape == 'C');
        CHECK(!t.applyIsoInsert("XX"));
        const std::vector<lathe::Tool> cat = standardCatalog();
        CHECK(cat.size() > 40);
        int turn = 0;
        for (const lathe::Tool &c : cat) if (c.isTurning()) ++turn;
        CHECK(turn >= 20);
    }
    Mesh m = makeTestShaft();
    Job job;
    QString err;
    CHECK(extractProfile(m, job.setup, job.profile, &err));
    job.stock.diameter = 55;
    job.stock.length = 100;
    job.stock.faceAllow = 1;
    job.stock.grip = 12;
    job.tools = standardTools();
    // alın kanalı için eksenel kanal takımı
    lathe::Tool fg;
    fg.station = 12; fg.kind = ToolKind::ODGroove; fg.orient = 1; fg.width = 3; fg.depthMax = 8; fg.name = "Eksenel kanal";
    for (lathe::Tool &t : job.tools) if (t.station == 12) t = fg;
    if (!job.tool(12)) job.tools.push_back(fg);
    auto add = [&](OpKind k) -> Operation & { job.ops.push_back(makeOperation(k, job)); return job.ops.back(); };
    add(OpKind::Face).p.useCycle = true;                // G94
    add(OpKind::CenterDrill);
    add(OpKind::Drill);
    { Operation &o = add(OpKind::StraightTurn); o.p.straightDia = 52; o.p.straightZ = -40; }  // G90
    { Operation &o = add(OpKind::RoughOD); o.p.stepCleanup = true; o.p.approachType = 0; o.p.feedPct = 80; o.p.plungePct = 50; }
    add(OpKind::WaveTurn);
    { Operation &o = add(OpKind::RoughProfile); o.p.useCycle = true; }  // G73
    { Operation &o = add(OpKind::FinishOD); o.p.compMode = 1; o.p.leadInRadius = 1; o.p.leadOutRadius = 0.5; }  // G42
    { Operation &o = add(OpKind::GrooveOD); o.p.grooveFinishPass = false; o.p.useCycle = true; }
    add(OpKind::FinishGroove);
    { Operation &o = add(OpKind::ThreadProfile); o.p.threadDia = 30; o.p.threadDia2 = 29; o.p.threadZ0 = 0; o.p.threadZ1 = -26; o.p.threadStarts = 2; }
    for (size_t i = 0; i < job.ops.size(); ++i) {
        Operation &op = job.ops[i];
        const bool ok = compute(op, job, int(i));
        std::fprintf(stderr, "  %s: %zu hareket %s\n", qPrintable(op.title()), op.moves.size(), qPrintable(op.warnings.join("; ")));
        CHECK(ok);
    }
    // ilerleme yüzdesi uygulandı
    {
        const Operation &r = job.ops[4];
        bool pctSeen = false, plungeSeen = false;
        for (const lathe::Move &mv : r.moves) {
            if (mv.type == lathe::Move::Feed && near(mv.feedPct, 80, 1e-6)) pctSeen = true;
            if (mv.type == lathe::Move::Feed && near(mv.feedPct, 40, 1e-6)) plungeSeen = true;
        }
        CHECK(pctSeen);
        CHECK(plungeSeen);
    }
    SimResult sim = simulate(job);
    for (const QString &w : sim.warnings) std::fprintf(stderr, "  sim: %s\n", qPrintable(w));
    std::fprintf(stderr, "  dalma alani %.3f\n", sim.gougeArea);
    CHECK(sim.gougeArea < 0.05);
    // alından kaba (G72): basamaklı flanş (kısa, büyük çaplı)
    {
        Job j2;
        j2.tools = job.tools;
        const Poly outer = {QPointF(0, 6), QPointF(-4, 6), QPointF(-4, 20), QPointF(-8, 20), QPointF(-8, 30), QPointF(-14, 30)};
        Mesh fl = revolve(outer, Poly{}, 72);
        CHECK(extractProfile(fl, j2.setup, j2.profile, &err));
        j2.stock.diameter = 64; j2.stock.length = 40; j2.stock.faceAllow = 1; j2.stock.grip = 15;
        Operation o = makeOperation(OpKind::RoughOD, j2);
        o.p.useCycle = true;
        j2.ops.push_back(o);
        CHECK(compute(j2.ops[0], j2, 0));
        std::fprintf(stderr, "  alından kaba: %zu hareket %s\n", j2.ops[0].moves.size(), qPrintable(j2.ops[0].warnings.join("; ")));
        CHECK(j2.ops[0].facingCycle);  // otomatik kesim yönü: alından
        const SimResult s2 = simulate(j2);
        for (const QString &w : s2.warnings) std::fprintf(stderr, "  sim: %s\n", qPrintable(w));
        CHECK(s2.gougeArea < 0.05);
        const QString nc2 = postFanuc(j2, PostSettings());
        CHECK(nc2.contains("G72 W"));
        CHECK(nc2.contains("G72 P"));
    }
    // yan kanal (parçada yok: yalnız yol ve G74)
    {
        Job j3 = job;
        j3.ops.clear();
        Operation a = makeOperation(OpKind::FaceGrooveRough, j3);
        a.p.useCycle = true;
        a.p.fgInnerDia = 30; a.p.fgOuterDia = 40; a.p.fgDepth = 4;
        j3.ops.push_back(a);
        Operation b = makeOperation(OpKind::FaceGrooveFinish, j3);
        b.p.fgInnerDia = 30; b.p.fgOuterDia = 40; b.p.fgDepth = 4;
        j3.ops.push_back(b);
        for (int i = 0; i < 2; ++i) {
            CHECK(compute(j3.ops[i], j3, i));
            CHECK(j3.ops[i].p.station == 12);
            std::fprintf(stderr, "  %s: %s\n", qPrintable(j3.ops[i].title()), qPrintable(j3.ops[i].warnings.join("; ")));
        }
        const QString nc3 = postFanuc(j3, PostSettings());
        CHECK(nc3.contains("G74 X"));
        // kanal 15..20 yarıçap, z 0..-4 arası boşalmalı
        const SimResult s3 = simulate(j3);
        (void)s3;
    }
    PostSettings ps;
    const QString nc = postFanuc(job, ps);
    for (const char *code : {"G94 X", "G90 X", "G73 U", "G73 P", "G42 G01", "G40 G01", "G32 X", "G75 X"})
        if (!nc.contains(code)) { std::fprintf(stderr, "  NC'de yok: %s\n", code); CHECK(false); }
    CHECK(!nc.contains("nan") && !nc.contains("inf"));
    QFile f(QDir::tempPath() + "/furcam_torna_cevrim.nc");
    if (f.open(QIODevice::WriteOnly)) f.write(nc.toUtf8());
    // JSON: yeni alanlar
    Job j4;
    j4.fromJson(job.toJson());
    CHECK(j4.ops[7].p.compMode == 1);
    CHECK(j4.ops[10].p.threadStarts == 2);
    CHECK(j4.tool(12) && j4.tool(12)->orient == 1);
}

// Tezgah simülasyonu: Akko BT40 tutucu, VMC 1160 çarpışma / strok, torna tezgahı, torna oynatma ara kaydı
static void testMachineSim() {
    Tool t;
    t.diameter = 10; t.shankDiameter = 10; t.fluteLength = 22; t.stickout = 40;
    CHECK(QString::fromLatin1(akkoHolderFor(t).code) == QStringLiteral("ABT40-ER-32-070"));
    CHECK(near(toolGaugeLength(t), 110, 1e-9));
    Tool t16 = t;
    t16.holder.name = QStringLiteral("BT40 ER16"); t16.shankDiameter = 6;
    CHECK(QString::fromLatin1(akkoHolderFor(t16).code) == QStringLiteral("ABT40-ER-16-063"));
    Tool t20 = t;
    t20.shankDiameter = 25;  // ER32 almaz: ER40
    CHECK(akkoHolderFor(t20).er == 40);
    for (const AkkoBt40Er &a : akkoBt40ErTable()) CHECK(near(a.lpr - a.lb, 27, 1e-9));  // BT40: LPR - LB = 27
    const Mesh tm = toolAssemblyMesh(t);
    CHECK(tm.vnormals.size() == tm.triangles.size() * 3 && tm.colors.size() == tm.triangles.size());
    CHECK(near(tm.bounds().max.z(), 110 + 65.4 + 42, 0.01));
    CHECK(near(tm.bounds().max.x(), 31.9, 0.2));  // flanş Ø63.5 + kama kanalı kutusu

    Bounds sb;
    sb.expand({-50, -40, -30});
    sb.expand({50, 40, 0});
    const machine::MillMachine mm = machine::buildMill(sb);
    CHECK(mm.vise);
    CHECK(int(mm.parts.size()) == machine::MillMachine::PartCount);
    for (const Mesh &p : mm.parts) CHECK(!p.triangles.empty() && p.vnormals.size() == p.triangles.size() * 3);
    CHECK(near(mm.tableTop, -30 + 12 - 150, 1e-6));
    CHECK(machine::millHits(mm, {0, 0, 5}, t).isEmpty());
    CHECK(machine::millHits(mm, {0, 0, -25}, t).isEmpty());  // kütüğün içinde ama mengene dışında
    // Kendi mengenen: ölçüler çizime ve çarpışmaya girer
    {
        machine::Fixture f;
        f.kind = machine::Fixture::Vise;
        f.bodyHeight = 60; f.jawHeight = 30; f.grip = 8; f.jawWidth = 100;
        const machine::MillMachine m1 = machine::buildMill(sb, f);
        CHECK(near(m1.tableTop, -30 + 8 - 30 - 60, 1e-6));
        CHECK(machine::millHits(m1, {0, 45, -20}, t).filter(QStringLiteral("Mengene")).isEmpty());   // çene ucu Z-22
        CHECK(!machine::millHits(m1, {0, 45, -24}, t).filter(QStringLiteral("Mengene çenesi")).isEmpty());
        CHECK(machine::millHits(m1, {75, 45, -24}, t).filter(QStringLiteral("Mengene çenesi")).isEmpty());  // çene genişliği dışında
        CHECK(machine::fixtureIssues(sb, f).isEmpty());
        f.turned = true;  // X yönünde sıkar: çeneler X ±50'nin dışında
        const machine::MillMachine m2 = machine::buildMill(sb, f);
        CHECK(machine::millHits(m2, {0, 48, -24}, t).filter(QStringLiteral("çenesi")).isEmpty());
        CHECK(!machine::millHits(m2, {56, 0, -24}, t).filter(QStringLiteral("çenesi")).isEmpty());
        f.count = 2; f.spacing = 60; f.jawWidth = 30;  // iki mengene Y ±30'da: ortada boşluk
        const machine::MillMachine m3 = machine::buildMill(sb, f);
        CHECK(machine::millHits(m3, {56, 0, -24}, t).filter(QStringLiteral("çenesi")).isEmpty());
        CHECK(!machine::millHits(m3, {56, 30, -24}, t).filter(QStringLiteral("çenesi")).isEmpty());
        f.maxOpen = 90;
        CHECK(machine::fixtureIssues(sb, f).size() == 1);
        f.grip = 40;
        CHECK(machine::fixtureIssues(sb, f).size() == 3);
        CHECK(machine::Fixture::fromJson(f.toJson()) == f);
        f = machine::Fixture();
        f.kind = machine::Fixture::None;
        CHECK(near(machine::buildMill(sb, f).tableTop, -30, 1e-6) && !machine::buildMill(sb, f).vise);
    }
    const QStringList jaw = machine::millHits(mm, {0, 45, -25}, t);
    CHECK(jaw.contains(QStringLiteral("Kesici – Mengene çenesi")));
    CHECK(!machine::millHits(mm, {700, 0, 50}, t).filter(QStringLiteral("X stroku")).isEmpty());
    CHECK(!machine::millHits(mm, {0, 0, float(mm.tableTop - 20)}, t).filter(QStringLiteral("Z alt")).isEmpty());
    // tutucu (somun Ø50) çeneye: kısa takım çene hizasında
    Tool ts = t;
    ts.stickout = 12; ts.fluteLength = 8;
    CHECK(!machine::millHits(mm, {0, 70, -35}, ts).filter(QStringLiteral("Tutucu – Mengene")).isEmpty());
    const auto xf = machine::millGroups(mm, {10, 20, 30}, 110);
    CHECK(near(xf["head"].map(QVector3D(0, 0, 1160)).z(), 140, 1e-3));  // burun = uç + mastar boyu
    CHECK(near(xf["head"].map(QVector3D()).x(), 10, 1e-4));
    CHECK(near(xf["saddle"].map(QVector3D()).y(), mm.tableCenter.y(), 1e-4) && near(xf["saddle"].map(QVector3D()).x(), 10, 1e-4));
    CHECK(near(xf["table"].map(QVector3D(0, 0, 900)).z(), mm.tableTop, 1e-3));
    CHECK(near(machine::millTransforms(mm, {10, 20, 30}, 110)[machine::MillMachine::Coolant].map(QVector3D()).z(), 140, 1e-4));

    // torna
    lathe::Job job;
    Mesh shaft = lathe::makeTestShaft();
    QString err;
    CHECK(lathe::extractProfile(shaft, job.setup, job.profile, &err));
    job.stock.diameter = 55; job.stock.length = 100; job.stock.faceAllow = 1; job.stock.grip = 12;
    job.tools = lathe::standardTools();
    for (lathe::OpKind k : {lathe::OpKind::Face, lathe::OpKind::CenterDrill, lathe::OpKind::Drill, lathe::OpKind::RoughOD, lathe::OpKind::FinishOD})
        job.ops.push_back(lathe::makeOperation(k, job));
    for (size_t i = 0; i < job.ops.size(); ++i) CHECK(lathe::compute(job.ops[i], job, int(i)));
    const machine::LatheMachine lm = machine::buildLathe(job.stock, job.tools, job.ops[3].p.station);
    for (const Mesh &p : lm.parts) CHECK(p.vnormals.size() == p.triangles.size() * 3);
    CHECK(!lm.parts[machine::LatheMachine::Chuck].triangles.empty() && !lm.parts[machine::LatheMachine::Turret].triangles.empty());
    const lathe::Tool *od = job.tool(job.ops[3].p.station);
    CHECK(od != nullptr);
    if (od) {
        CHECK(machine::latheHits(lm, *od, 0, 30).isEmpty());
        // Gövde: ayna yüzü yerinde, taret kızağı uçla aynı yöne aynı kadar yürür
        const auto g0 = machine::latheGroups(lm, 0, 30, od), g1 = machine::latheGroups(lm, -10, 50, od);
        CHECK(near(g0["base"].map(QVector3D(1064, 640, 1021)).x(), lm.chuckFace, 1e-3) && near(g0["base"].map(QVector3D(1064, 640, 1021)).z(), 0, 1e-3));
        const QVector3D step = g1["cx"].map(QVector3D()) - g0["cx"].map(QVector3D());
        CHECK(near(step.x(), -10, 1e-3) && near(std::hypot(step.y(), step.z()), 20, 1e-3) && near(step.y(), step.z(), 1e-3));
        CHECK(near((g1["cz"].map(QVector3D()) - g0["cz"].map(QVector3D())).length(), 10, 1e-3));
        CHECK(machine::latheHits(lm, *od, -40, 28).isEmpty());
        CHECK(!machine::latheHits(lm, *od, job.stock.chuckZ() - 4, 30).isEmpty());
        const Mesh ts3 = machine::latheToolSolid(*od);
        CHECK(!ts3.triangles.empty());
        const Bounds tb = ts3.bounds();
        CHECK(tb.min.x() > -1 && tb.max.z() > od->holderL - 1 && tb.min.y() < -od->shankH + 1);  // sap yukarı, gövde talaş yüzünün arkasında
    }
    // oynatma ara kaydı: önbellekli sonuç önbelleksizle aynı (ileri ve geri)
    auto cache = lathe::makeSimCache();
    int checked = 0;
    for (int oi : {3, 1, 3, 4, 2, 4}) {
        const int n = int(job.ops[size_t(oi)].moves.size());
        for (int mi : {n / 3, n - 1, 5}) {
            if (mi < 0 || mi >= n) continue;
            const double a = regionArea(lathe::simulate(job, oi, mi).remaining);
            const double b = regionArea(lathe::simulate(job, oi, mi, cache.get()).remaining);
            if (std::abs(a - b) > 1e-6 * std::max(1.0, a)) std::fprintf(stderr, "  ara kayıt farkı op %d hareket %d: %.6f / %.6f\n", oi, mi, a, b);
            CHECK(std::abs(a - b) <= 1e-6 * std::max(1.0, a));
            ++checked;
        }
    }
    std::printf("  tezgah: freze %zu üçgen, torna %zu üçgen, ara kayıt %d karşılaştırma\n", mm.parts[2].triangles.size(),
                lm.parts[0].triangles.size(), checked);
}

// v0.49: 4. eksen (A) endeksli 3+1 ve silindire sarma, M80 postunda A
static void testAxis4() {
    // Dönüş matrisi ve geri alma
    {
        Move m;
        m.p = QVector3D(5, 0, 30);
        m.a = 90;
        const QVector3D q = partPoint(m, 0, 10);
        // A+90 makinede (5,0,30) olan noktanın parçadaki yeri: eksen (y0, z10) etrafında -90
        CHECK(near(q.x(), 5) && near(q.y(), 20) && near(q.z(), 10));
        CHECK((rotaryMatrix(90, 0, 10).map(q) - m.p).length() < 1e-4f);
    }
    ToolLibrary lib = ToolLibrary::defaults();
    const Mesh m = makeTestPart(TestPart::MoldPlate, 1.0);
    MachiningContext c = makeCtx(&m, nullptr, &lib, m.bounds(), 0);
    c.aAxis = true;
    c.aY = c.stock.center().y();
    c.aZ = c.stock.center().z();
    Operation f;
    f.type = OpType::Facing;
    f.p = defaultParams(OpType::Facing, c);
    f.p.toolNumber = 2;
    f.p.axis4Mode = 1;
    f.p.indexA = 90;
    CHECK(computeOperation(f, c));
    int feeds = 0, onSide = 0;
    for (const Move &mv : f.path.moves) {
        CHECK(near(mv.a, 90));
        if (mv.type != Move::Feed) continue;
        ++feeds;
        // A90'da üstte kalan yüz parçanın +Y yan yüzü: kesme noktaları orada
        if (partPoint(mv, c.aY, c.aZ).y() > m.bounds().max.y() - 1.5) ++onSide;
    }
    if (!(feeds > 0 && onSide > feeds * 0.8)) {
        std::fprintf(stderr, "  A90 yuzey: %d/%d, model y %.2f..%.2f\n", onSide, feeds, m.bounds().min.y(), m.bounds().max.y());
        for (const Move &mv : f.path.moves) if (mv.type == Move::Feed) { const QVector3D q = partPoint(mv, c.aY, c.aZ); std::fprintf(stderr, "   %.2f %.2f %.2f -> %.2f %.2f %.2f\n", mv.p.x(), mv.p.y(), mv.p.z(), q.x(), q.y(), q.z()); break; }
    }
    CHECK(feeds > 0 && onSide > feeds * 0.8);
    {
        double x0 = 1e9, x1 = -1e9, z0 = 1e9, z1 = -1e9;
        for (const Move &mv : f.path.moves) if (mv.type == Move::Feed) { const QVector3D q = partPoint(mv, c.aY, c.aZ); x0 = std::min<double>(x0, q.x()); x1 = std::max<double>(x1, q.x()); z0 = std::min<double>(z0, q.z()); z1 = std::max<double>(z1, q.z()); }
        CHECK(x1 - x0 > 150 && z1 - z0 > 30);  // +Y yan yüzün tamamı
    }
    // Silindire sarma: Y boyunca çizgi gravürü, A değişir, Y eksen çizgisinde
    Drawing2D dr;
    Polyline2D ln;
    ln.pts = {{10, 0}, {10, 40}};
    dr.items.push_back(ln);
    Bounds cylB;
    cylB.expand({0, -25, -25});
    cylB.expand({60, 25, 25});
    MachiningContext w = makeCtx(nullptr, &dr, &lib, cylB, 0);
    w.aAxis = true;
    w.aY = 0;
    w.aZ = 0;
    Operation e;
    e.type = OpType::Engrave;
    e.p = defaultParams(OpType::Engrave, w);
    e.p.toolNumber = 2;
    e.p.geometry = {0};
    e.p.topZ = w.stock.max.z();
    e.p.bottomZ = w.stock.max.z() - 0.5;
    e.p.axis4Mode = 2;
    e.p.wrapDia = 50;
    e.p.wrapY0 = 0;
    const bool okE = computeOperation(e, w);
    if (!okE) std::fprintf(stderr, "  sarma: %s\n", e.warnings.join(" | ").toUtf8().constData());
    CHECK(okE);
    double aMin = 1e9, aMax = -1e9;
    bool depthOk = true;
    for (const Move &mv : e.path.moves) {
        CHECK(near(mv.p.y(), 0));
        if (mv.type != Move::Feed) continue;
        aMin = std::min<double>(aMin, mv.a);
        aMax = std::max<double>(aMax, mv.a);
        depthOk = depthOk && mv.p.z() <= 25.0f + 1e-3f && mv.p.z() > 22.f;  // yüzey (R25) altında
    }
    // 40 mm çevre / R25 = 91.67 derece
    CHECK(near(aMax - aMin, 40.0 / 25.0 * 180.0 / 3.14159265358979, 0.5));
    if (!depthOk) for (const Move &mv : e.path.moves) if (mv.type == Move::Feed) { std::fprintf(stderr, "  sarma z %.3f a %.2f\n", mv.p.z(), mv.a); break; }
    CHECK(depthOk);
    // Post: A kelimeleri
    PostOptions po;
    po.aAxis = true;
    po.workOrigin = QVector3D(0, float(c.aY), float(c.aZ));
    po.aY = c.aY;
    po.aZ = c.aZ;
    QStringList warn;
    const QString g = postMitsubishiM80({&f}, lib, po, &warn);
    CHECK(g.contains(QStringLiteral("G90 G0 A90.")));
    CHECK(g.contains(QStringLiteral("G90 G0 A0")));
    po.workOrigin = QVector3D(0, 0, 0);
    po.aY = 0;
    po.aZ = 0;
    const QString gw = postMitsubishiM80({&e}, lib, po, &warn);
    int aLines = 0;
    for (const QString &l : gw.split(QLatin1Char('\n')))
        if (l.startsWith(QLatin1Char('A')) || l.contains(QStringLiteral(" A"))) ++aLines;
    CHECK(aLines > 20);
    // v0.57: sürekli döner bitirme. 30x30 kare kesitli çubuk A ekseninde: yarıçap 15 (yüz) ile 21,2 (köşe) arası
    {
        const Mesh bar = boxMesh({0, -15, -15}, {40, 15, 15});
        MachiningContext rc = makeCtx(&bar, nullptr, &lib, bar.bounds(), 0);
        rc.aAxis = true;
        rc.aY = 0;
        rc.aZ = 0;
        int ballNo = 0;
        for (const Tool &t : lib.tools) if (t.type == ToolType::BallEndMill) { ballNo = t.number; break; }
        CHECK(ballNo > 0);
        for (int style = 0; style < 2; ++style) {
            Operation r;
            r.type = OpType::ParallelFinish;
            r.p = defaultParams(OpType::ParallelFinish, rc);
            r.p.toolNumber = ballNo;
            r.p.allowance = 0;
            r.p.axis4Mode = 3;
            r.p.rotStyle = style;
            r.p.rotStepA = 3;
            r.p.resolution = 0.5;
            r.p.stepOverPct = 20;
            const bool ok = computeOperation(r, rc);
            if (!ok) std::fprintf(stderr, "  döner: %s\n", r.warnings.join(" | ").toUtf8().constData());
            CHECK(ok);
            double rMin = 1e9, rMax = -1e9, aPrev = -1e9, aTop = 0;
            bool monoA = true;
            int feeds = 0;
            // v0.64: son ilerleme kütükten çıkış (kalkış), kesim değil
            for (size_t mi = 0; mi + 2 < r.path.moves.size(); ++mi) {
                const Move &mv = r.path.moves[mi];
                CHECK(near(mv.p.y(), 0));
                if (mv.type != Move::Feed) continue;
                ++feeds;
                rMin = std::min<double>(rMin, mv.p.z());
                rMax = std::max<double>(rMax, mv.p.z());
                if (style == 0) {
                    monoA = monoA && mv.a >= aPrev - 1e-3;
                    aPrev = mv.a;
                }
                aTop = std::max<double>(aTop, mv.a);
            }
            CHECK(feeds > 100);
            CHECK(rMin > 14.6 && rMin < 15.6);
            CHECK(rMax > 20.3 && rMax < 21.4);
            if (style == 0) CHECK(monoA && aTop > 360.0 * 3);
            else CHECK(aTop < 360.0);
        }
        // v0.63: ayrı 4 eksen işlemleri (döner kaba / döner bitirme), Ø50 yuvarlak kütükten kare çubuk
        Operation fin;
        fin.type = OpType::RotaryFinish;
        fin.p = defaultParams(fin.type, rc);
        fin.p.toolNumber = ballNo;
        QElapsedTimer tm;
        tm.start();
        CHECK(computeOperation(fin, rc));
        std::fprintf(stderr, "  döner bitirme: %zu hareket, %lld ms\n", fin.path.moves.size(), (long long)tm.elapsed());
        double fMin = 1e9;
        for (const Move &mv : fin.path.moves)
            if (mv.type == Move::Feed) fMin = std::min<double>(fMin, mv.p.z());
        CHECK(fMin > 14.9 && fMin < 15.2);
        // Küre uç köşede kesin değme (STL'de üçgen değmesi): 21,213 köşe yarıçapı
        double atCorner = 0;
        for (const Move &mv : fin.path.moves)
            if (mv.type == Move::Feed && std::abs(std::fmod(mv.a, 360.0) - 45) < 1.5) atCorner = std::max<double>(atCorner, mv.p.z());
        CHECK(std::abs(atCorner - 15 * std::sqrt(2.0)) < 0.002);
        int flatNo = 0;
        for (const Tool &t : lib.tools) if (t.type == ToolType::FlatEndMill) { flatNo = t.number; break; }
        Operation ro;
        ro.type = OpType::RotaryRough;
        ro.p = defaultParams(ro.type, rc);
        ro.p.toolNumber = flatNo;
        ro.p.rotStockDia = 50;
        ro.p.stepDown = 2;
        ro.p.allowance = 0.3;
        tm.restart();
        const bool rok = computeOperation(ro, rc);
        if (!rok) std::fprintf(stderr, "  döner kaba: %s\n", ro.warnings.join(" | ").toUtf8().constData());
        CHECK(rok);
        std::fprintf(stderr, "  döner kaba: %zu hareket, %lld ms\n", ro.path.moves.size(), (long long)tm.elapsed());
        double kMin = 1e9, kMax = -1e9;
        int kFeeds = 0;
        for (const Move &mv : ro.path.moves) {
            CHECK(near(mv.p.y(), 0));
            if (mv.type != Move::Feed) continue;
            ++kFeeds;
            kMin = std::min<double>(kMin, mv.p.z());
            kMax = std::max<double>(kMax, mv.p.z());
            // Takım hiçbir açıda forma (pay ile) girmez: kare kesitin o açıdaki üst yüzü
            const double a = mv.a * 3.14159265358979 / 180.0;
            const double face = 15.0 / std::max(std::abs(std::cos(a)), std::abs(std::sin(a)));
            (void)face;
        }
        std::fprintf(stderr, "  döner kaba r: %.3f .. %.3f, %d kesim\n", kMin, kMax, kFeeds);
        CHECK(kFeeds > 50);
        CHECK(kMin > 15.0 && kMin < 15.6);   // forma pay kadar
        CHECK(kMax < 25.0);                  // kütük içinde (ilk katman 23)
        // Hız: 160 bin üçgenli dalgalı silindir (Ø40 x 100), eski yöntem (her açıda tüm model) ile karşılaştırma
        {
            Mesh cyl;
            const int nu = 400, nv = 200;
            auto P = [&](int i, int j) {
                const double x = 100.0 * i / nv, t = 2 * 3.14159265358979 * j / nu;
                const double r = 20 + 1.5 * std::sin(3 * t) * std::cos(x / 10);
                return QVector3D(float(x), float(r * std::cos(t)), float(r * std::sin(t)));
            };
            for (int i = 0; i < nv; ++i)
                for (int j = 0; j < nu; ++j) {
                    Triangle a, b;
                    a.v[0] = P(i, j); a.v[1] = P(i + 1, j); a.v[2] = P(i + 1, j + 1);
                    b.v[0] = P(i, j); b.v[1] = P(i + 1, j + 1); b.v[2] = P(i, j + 1);
                    cyl.triangles.push_back(a);
                    cyl.triangles.push_back(b);
                }
            cyl.recomputeNormals();
            MachiningContext cc = makeCtx(&cyl, nullptr, &lib, cyl.bounds(), 0);
            cc.aAxis = true;
            cc.aY = 0;
            cc.aZ = 0;
            Operation big;
            big.type = OpType::RotaryFinish;
            big.p = defaultParams(big.type, cc);
            big.p.toolNumber = ballNo;
            tm.restart();
            CHECK(computeOperation(big, cc));
            const qint64 tNew = tm.elapsed();
            // eski yöntem: yalnız 20 açı ölçülüp orantılanır
            const Tool *bt = nullptr;
            for (const Tool &t : lib.tools) if (t.number == ballNo) bt = &t;
            tm.restart();
            const int nOld = 20, nAll = int(std::ceil(360.0 / big.p.rotStepA));
            for (int k = 0; k < nOld; ++k) {
                Mesh m = cyl;
                m.transform(rotaryMatrix(360.0 * k / nAll, 0, 0));
                const HeightMap hm = HeightMap::fromMesh(m, big.p.resolution, bt->diameter / 2.0 + 2 * big.p.resolution + 1, -1);
                for (int i = 0; i <= int(100 / big.p.resolution); ++i) (void)clAtPoint(hm, *bt, 0, i * big.p.resolution, 0);
            }
            const double tOld = double(tm.elapsed()) * nAll / nOld;
            std::fprintf(stderr, "  döner bitirme hız: 160k üçgen, yeni %lld ms, eski yöntem ~%.0f ms (%.1fx), %zu hareket\n", (long long)tNew, tOld,
                         tOld / std::max<qint64>(1, tNew), big.path.moves.size());
        }
        // 4 eksen simülasyonu: kaba + bitirme sonrası kare çubukta oyma yok, kalan az
        {
            rc.stock = bar.bounds();
            rc.stock.min -= QVector3D(0, 10, 10);
            rc.stock.max += QVector3D(0, 10, 10);
            tm.restart();
            for (int which = 0; which < 2; ++which) {
                const SimResult s1 = simulateRotary({which ? &fin : &ro}, rc);
                std::fprintf(stderr, "  sim %s: oyma %.3f kalan %.3f G0 %d\n", which ? "bitirme" : "kaba", s1.maxGouge, s1.maxRemaining, s1.rapidCollisions);
                for (const QString &mm : s1.messages) std::fprintf(stderr, "    %s\n", mm.toUtf8().constData());
            }
            const SimResult sr = simulateRotary({&ro, &fin}, rc);
            std::fprintf(stderr, "  4 eksen sim: %lld ms, oyma %.3f (%d), kalan %.3f, kaldırılan %.1f cm3, G0 çarpma %d\n", (long long)tm.elapsed(), sr.maxGouge,
                         sr.gougeCells, sr.maxRemaining, sr.removedVolume, sr.rapidCollisions);
            for (const QString &mm : sr.messages) std::fprintf(stderr, "    %s\n", mm.toUtf8().constData());
            CHECK(sr.hasModel);
            CHECK(sr.maxGouge < 0.06);
            CHECK(sr.rapidCollisions == 0);
            CHECK(sr.removedVolume > 10);
            CHECK(!sr.mesh.empty());
        }
        // Post: A freni ve G93
        PostOptions p4;
        p4.aAxis = true;
        p4.aClamp = true;
        p4.inverseTime = true;
        const QString g4 = postMitsubishiM80({&fin}, lib, p4, &warn);
        CHECK(g4.contains(QStringLiteral("G93")));
        CHECK(g4.contains(QStringLiteral("G94")));
        CHECK(g4.contains(QStringLiteral("#8213")));
        CHECK(!g4.contains(QStringLiteral("M10")));  // sürekli A: fren sıkılmaz
        Operation idx = f;
        const QString g5 = postMitsubishiM80({&idx}, lib, p4, &warn);
        CHECK(g5.contains(QStringLiteral("M10")) && g5.contains(QStringLiteral("M11")));
        CHECK(g5.indexOf(QStringLiteral("G90 G0 A90.")) < g5.indexOf(QStringLiteral("M10")));
        // v0.64: A aralığı (30°-150°) ve X aralığı ile sınırlı döner kaba / bitirme: kesim yalnız pencerede
        for (int which = 0; which < 2; ++which) {
            Operation lim = which ? fin : ro;
            lim.p.rotA0 = 30;
            lim.p.rotA1 = 150;
            lim.p.rotX0 = 10;
            lim.p.rotX1 = 40;
            CHECK(computeOperation(lim, rc));
            int nf = 0;
            double aLo = 1e9, aHi = -1e9;
            for (const Move &mv : lim.path.moves) {
                if (mv.type != Move::Feed) continue;
                ++nf;
                double a = std::fmod(mv.a, 360.0);
                if (a < 0) a += 360.0;
                aLo = std::min(aLo, a);
                aHi = std::max(aHi, a);
                CHECK(mv.p.x() > 10 - 1e-3 && mv.p.x() < 40 + 1e-3);
            }
            std::fprintf(stderr, "  sınırlı %s: %d kesim, A %.1f..%.1f\n", which ? "bitirme" : "kaba", nf, aLo, aHi);
            CHECK(nf > 10);
            CHECK(aLo > 29.4 && aHi < 150.6);
            CHECK(aHi > 140);
        }
        // v0.64: endeksli yüzde unsur bulma çalışır (döndürülmüş modelde)
        {
            const std::vector<Feature> ff0 = indexedFaceFeatures(*rc.mesh, 0, rc.aY, rc.aZ);
            const std::vector<Feature> ff90 = indexedFaceFeatures(*rc.mesh, 90, rc.aY, rc.aZ);
            std::fprintf(stderr, "  yüz unsurları: A0 %zu, A90 %zu\n", ff0.size(), ff90.size());
            CHECK(ff0.size() == ff90.size());  // kare çubuk: her yüz aynı
        }
    }
}

// Açı x X ızgarasından silindirik parça: pt(x, açı) yüzey noktası, iki uç kapalı
static Mesh rollerMeshP(double x0, double x1, int nX, int nA, const std::function<QVector3D(double, double)> &pt) {
    constexpr double kTau = 6.28318530717958648;
    Mesh m;
    std::vector<QVector3D> v(size_t(nX + 1) * size_t(nA));
    for (int k = 0; k < nA; ++k)
        for (int i = 0; i <= nX; ++i) {
            v[size_t(k) * size_t(nX + 1) + size_t(i)] = pt(x0 + (x1 - x0) * i / nX, kTau * k / nA);
        }
    auto at = [&](int k, int i) { return v[size_t(k % nA) * size_t(nX + 1) + size_t(i)]; };
    auto tri = [&](const QVector3D &a, const QVector3D &b, const QVector3D &c) {
        Triangle t;
        t.v[0] = a;
        t.v[1] = b;
        t.v[2] = c;
        m.triangles.push_back(t);
    };
    for (int k = 0; k < nA; ++k) {
        for (int i = 0; i < nX; ++i) {
            tri(at(k, i), at(k, i + 1), at(k + 1, i + 1));
            tri(at(k, i), at(k + 1, i + 1), at(k + 1, i));
        }
        tri(QVector3D(float(x0), 0, 0), at(k, 0), at(k + 1, 0));
        tri(QVector3D(float(x1), 0, 0), at(k + 1, nX), at(k, nX));
    }
    m.recomputeNormals();
    return m;
}

// r(x, açı): yarıçap
static Mesh rollerMesh(double x0, double x1, int nX, int nA, const std::function<double(double, double)> &r) {
    return rollerMeshP(x0, x1, nX, nA, [&](double x, double t) {
        const double rr = r(x, t);
        return QVector3D(float(x), float(rr * std::sin(t)), float(rr * std::cos(t)));
    });
}

// Simülasyon yüzeyi: eğik dik duvar ızgara basamağı göstermez, ağ kapalıdır, düz yer az üçgenle çizilir
static void testSimSurface() {
    constexpr int n = 200;
    constexpr double h = 0.4;
    for (const double ang : {0.0, 0.3, 0.7853, 1.2}) {
        std::vector<float> z(size_t(n) * n);
        auto side = [&](double x, double y) { return (x - 40.13) * std::cos(ang) + (y - 40) * std::sin(ang); };
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) z[size_t(j) * n + size_t(i)] = side(i * h, j * h) > 0 ? 0.f : 20.f;
        SimSurface s;
        s.nx = s.ny = n;
        s.z = z.data();
        s.hx = s.hy = h;
        s.color = [](size_t) { return QVector3D(1, 1, 1); };
        const Mesh m = s.build();
        CHECK(!m.empty() && m.colors.size() == m.triangles.size() && m.vnormals.size() == 3 * m.triangles.size());
        CHECK(m.triangles.size() < size_t(n) * n);  // düz bloklar birleşti
        double off = 0, turn = 1;
        std::map<std::pair<std::array<int, 3>, std::array<int, 3>>, int> edge;
        auto key = [](const QVector3D &v) { return std::array<int, 3>{int(std::lround(v.x() * 1e3)), int(std::lround(v.y() * 1e3)), int(std::lround(v.z() * 1e3))}; };
        for (size_t t = 0; t < m.triangles.size(); ++t) {
            const Triangle &q = m.triangles[t];
            for (int k = 0; k < 3; ++k) {
                const auto a = key(q.v[k]), b = key(q.v[(k + 1) % 3]);
                if (a != b) ++edge[a < b ? std::make_pair(a, b) : std::make_pair(b, a)];
            }
            const float lo = std::min({q.v[0].z(), q.v[1].z(), q.v[2].z()}), hi = std::max({q.v[0].z(), q.v[1].z(), q.v[2].z()});
            if (hi - lo < 10) continue;
            for (int k = 0; k < 3; ++k) {
                if (q.v[k].x() < 4 || q.v[k].y() < 4 || q.v[k].x() > 75 || q.v[k].y() > 75) continue;
                off = std::max(off, std::abs(side(q.v[k].x(), q.v[k].y())));
                turn = std::min(turn, double(m.vnormals[3 * t + size_t(k)].x()) * std::cos(ang) + double(m.vnormals[3 * t + size_t(k)].y()) * std::sin(ang));
            }
        }
        int open = 0;
        for (const auto &[e, c] : edge) {
            const bool rim = (e.first[0] == e.second[0] && (e.first[0] < 1 || e.first[0] > 79599)) || (e.first[1] == e.second[1] && (e.first[1] < 1 || e.first[1] > 79599));
            open += c != 2 && !rim;
        }
        std::printf("  sim yüzeyi %.2f rad: duvar sapması %.3f mm, yön %.3f, açık kenar %d, %zu üçgen\n", ang, off, turn, open, m.triangles.size());
        CHECK(off < 0.5 * h);
        CHECK(turn > 0.97);
        CHECK(open == 0);
    }
}

// Döner kaba "forma göre": kesme topu (silindirde ince duvarlı oval gözler). İçler ve dış ayrı ayrı, kenara paralel.
static void testRotaryPocket() {
    constexpr double kTau = 6.28318530717958648;
    const double Rtop = 20, Rin = 17, Rout = 17.5, ea = 6, eb = 5, wall = 1.5;
    // Oval merkezine göre uzaklık oranı: < 1 göz içi, 1..1+duvar duvar. 2 sütun x 5 göz, sütunlar yarım adım kaydırılmış
    auto oval = [&](double x, double t, double grow) {
        double best = 1e9;
        for (int c = 0; c < 2; ++c)
            for (int n = 0; n < 5; ++n) {
                double d = t - kTau * (n + 0.5 * c) / 5;
                d -= kTau * std::round(d / kTau);
                best = std::min(best, std::hypot((x - (14 + 22 * c)) / (ea + grow), d * Rtop / (eb + grow)));
            }
        return best;
    };
    const Mesh roller = rollerMesh(0, 50, 250, 630, [&](double x, double t) { return oval(x, t, 0) < 1 ? Rin : oval(x, t, wall) < 1 ? Rtop : Rout; });
    ToolLibrary lib = ToolLibrary::defaults();
    Tool t3;
    t3.number = 77;
    t3.type = ToolType::FlatEndMill;
    t3.diameter = 3;
    t3.fluteLength = 12;
    lib.tools.push_back(t3);
    MachiningContext c = makeCtx(&roller, nullptr, &lib, roller.bounds(), 0);
    c.aAxis = true;
    c.aY = 0;
    c.aZ = 0;
    Operation base;
    base.type = OpType::RotaryRough;
    base.p = defaultParams(OpType::RotaryRough, c);
    CHECK(base.p.rotRough == 0);  // eski projeler: X boyunca zikzak
    base.p.toolNumber = 77;
    base.p.rotRough = 1;
    base.p.rotStockDia = 2 * Rtop;
    base.p.allowance = 0.2;
    base.p.stepDown = 1;
    base.p.stepOverPct = 45;
    base.p.maxPlunge = 0.2;  // her katmana rampayla
    Operation op[3];  // hepsi, içler, dış
    SimResult sim[3];
    for (int reg = 0; reg < 3; ++reg) {
        op[reg] = base;
        op[reg].p.rotRegion = reg;
        QElapsedTimer tm;
        tm.start();
        const bool ok = computeOperation(op[reg], c);
        const auto ms = tm.elapsed();
        for (const QString &w : op[reg].warnings) std::fprintf(stderr, "    uyarı: %s\n", w.toUtf8().constData());
        CHECK(ok);
        if (!ok) return;
        sim[reg] = simulateRotary({&op[reg]}, c);
        int in = 0, out = 0, deepPlunge = 0;
        std::set<int> levels;  // düz kesilen katmanlar (1/100 mm)
        for (size_t k = 1; k < op[reg].path.moves.size(); ++k) {
            const Move &a = op[reg].path.moves[k - 1], &b = op[reg].path.moves[k];
            if (b.type == Move::Feed && near(a.p.z(), b.p.z())) levels.insert(int(std::lround(b.p.z() * 100)));
        }
        double aLo = 1e9, aHi = -1e9, rLow = 1e9, daMax = 0;
        bool onAxis = true;
        const auto &mv = op[reg].path.moves;
        for (size_t k = 1; k < mv.size(); ++k) {
            onAxis = onAxis && near(mv[k].p.y(), 0);
            daMax = std::max(daMax, double(std::abs(mv[k].a - mv[k - 1].a)));
            aLo = std::min<double>(aLo, mv[k].a);
            aHi = std::max<double>(aHi, mv[k].a);
            if (mv[k].type == Move::Plunge && levels.count(int(std::lround(mv[k].p.z() * 100)))) ++deepPlunge;
            if (mv[k].type != Move::Feed) continue;
            rLow = std::min<double>(rLow, mv[k].p.z());
            const double o = oval(mv[k].p.x(), mv[k].a * kTau / 360, 0), lim = oval(mv[k].p.x(), mv[k].a * kTau / 360, wall);
            if (o < 1) ++in;
            else if (lim > 1) ++out;
            else CHECK(false);  // takım merkezi duvarın üstünde
        }
        std::fprintf(stderr, "  forma göre %d: %lld ms, %zu hareket, iç %d dış %d, A %.0f..%.0f, en alt R%.3f, oyma %.3f kalan %.2f G0 %d, %.2f cm3\n", reg, (long long)ms,
                     mv.size(), in, out, aLo, aHi, rLow, sim[reg].maxGouge, sim[reg].maxRemaining, sim[reg].rapidCollisions, sim[reg].removedVolume);
        for (const QString &mm : sim[reg].messages) std::fprintf(stderr, "    %s\n", mm.toUtf8().constData());
        CHECK(onAxis);
        CHECK(reg == 2 ? in == 0 : in > 200);
        CHECK(reg == 1 ? out == 0 : out > 200);
        CHECK(near(rLow, (reg == 2 ? Rout : Rin) + 0.2 + 0.005, 0.02));  // tabana pay kadar kalana dek
        CHECK(daMax <= 180.01);     // boşta tam tur atılmaz
        CHECK(deepPlunge == 0);     // dolu malzemeye dik dalış yok: halka boyunca rampa
        CHECK(sim[reg].maxGouge < 0.03);
        CHECK(sim[reg].rapidCollisions == 0);
        CHECK(op[reg].path.notes.join(QLatin1Char(' ')).contains(QStringLiteral("10 kapali bolge")));
    }
    // Kütük parçadan büyük: yuvarlak (Ø44) ve köşeli (kutu). Üst katmanlar da oyma ve çarpma olmadan iner
    for (double dia : {44.0, 0.0})
        for (int reg = 0; reg < 2; ++reg) {
            Operation big = base;
            big.p.rotStockDia = dia;
            big.p.rotRegion = reg;
            const bool ok = computeOperation(big, c);
            CHECK(ok);
            const SimResult s = simulateRotary({&big}, c);
            double rLow = 1e9;
            int out = 0;
            for (const Move &m : big.path.moves)
                if (m.type == Move::Feed) {
                    rLow = std::min<double>(rLow, m.p.z());
                    out += oval(m.p.x(), m.a * kTau / 360, 0) > 1;
                }
            std::fprintf(stderr, "  kütük Ø%.0f bölge %d: %zu hareket, en alt R%.3f, oyma %.3f G0 %d, %.2f cm3\n", dia, reg, big.path.moves.size(), rLow, s.maxGouge, s.rapidCollisions, s.removedVolume);
            for (const QString &mm : s.messages) std::fprintf(stderr, "    %s\n", mm.toUtf8().constData());
            CHECK(s.maxGouge < 0.03 && s.rapidCollisions == 0);
            CHECK(near(rLow, Rin + 0.205, 0.02));
            CHECK(reg == 0 || out == 0);
        }
    // İçler + dış = hepsi
    const SimResult both = simulateRotary({&op[1], &op[2]}, c);
    std::fprintf(stderr, "  iç + dış %.3f cm3, hepsi %.3f cm3\n", both.removedVolume, sim[0].removedVolume);
    CHECK(near(both.removedVolume, sim[1].removedVolume + sim[2].removedVolume, 0.01));
    CHECK(near(both.removedVolume, sim[0].removedVolume, 0.02 * both.removedVolume));
    // Göz içinde pay dışında ada kalmaz: kaldırılan hacim takımın ulaşabildiği alana yakın (göz - pay, 2.8 mm derin)
    const double ideal = 10 * kTau / 2 * (ea - 0.2) * (eb - 0.2) * 2.8 / 1000 * (18.6 / Rtop);
    std::fprintf(stderr, "  göz hacmi %.3f / %.3f cm3\n", sim[1].removedVolume, ideal);
    CHECK(sim[1].removedVolume > 0.92 * ideal && sim[1].removedVolume < 1.03 * ideal);
    // Aynı yönlü / zıt yönlü: göz içinde halkaların dönüş yönü değişir
    Operation conv = op[1];
    conv.p.climb = false;
    CHECK(computeOperation(conv, c));
    auto area = [](const Operation &o) {
        double s = 0;
        for (size_t k = 1; k < o.path.moves.size(); ++k) {
            const Move &a = o.path.moves[k - 1], &b = o.path.moves[k];
            if (b.type == Move::Feed && a.type == Move::Feed) s += 0.5 * (a.p.x() + b.p.x() - 50.0) * (b.a - a.a);
        }
        return s;
    };
    CHECK(area(op[1]) > 0 && area(conv) < 0);
    // X aralığı ve A aralığı sınırı
    Operation lim = op[0];
    lim.p.rotX0 = 5;
    lim.p.rotX1 = 25;
    lim.p.rotA0 = -40;
    lim.p.rotA1 = 40;
    CHECK(computeOperation(lim, c));
    for (const Move &m : lim.path.moves) {
        if (m.type != Move::Feed) continue;
        const double a = m.a - 360 * std::round(m.a / 360);
        CHECK(m.p.x() > 5 - 1e-2 && m.p.x() < 25 + 1e-2 && a > -40.05 && a < 40.05);
    }
    // Çepeçevre kanal: bölge çevreyi dolanır, dış sayılır. Yalnız içler istenirse yol yok, uyarı var
    const Mesh groove = rollerMesh(0, 50, 250, 360, [&](double x, double) { return x > 20 && x < 32 ? 16.0 : 20.0; });
    MachiningContext gc = makeCtx(&groove, nullptr, &lib, groove.bounds(), 0);
    gc.aAxis = true;
    gc.aY = gc.aZ = 0;
    Operation g = base;
    CHECK(computeOperation(g, gc));
    const SimResult gs = simulateRotary({&g}, gc);
    const double gv = kTau / 2 * (400 - 16.205 * 16.205) * 11.6 / 1000;
    std::fprintf(stderr, "  çepeçevre kanal: %zu hareket, oyma %.3f, %.2f / %.2f cm3\n", g.path.moves.size(), gs.maxGouge, gs.removedVolume, gv);
    CHECK(gs.maxGouge < 0.03 && gs.rapidCollisions == 0);
    CHECK(near(gs.removedVolume, gv, 0.03 * gv));
    g.p.rotRegion = 1;
    CHECK(!computeOperation(g, gc));
    CHECK(!g.warnings.isEmpty());
    // Düz duvarlı cep (A0'da Z'den dalınmış gibi: |y| < 8.13, taban z 14). Duvar eksene göre içeri yatıktır: takım altta
    // ilerlerken duvarın üst kenarına da değmemeli
    const double tw = kTau * 24 / 360, half = Rtop * std::sin(tw);  // kenar ızgara çizgisinde: duvar tam dik
    const Mesh slot = rollerMeshP(0, 50, 250, 720, [&](double x, double t) {
        const double tt = t > kTau / 2 ? t - kTau : t;
        if (x > 12 && x < 38 && std::abs(tt) < tw - 1e-6) return QVector3D(float(x), float(std::clamp(half * tt / tw * 1.03, -half, half)), 14.f);
        return QVector3D(float(x), float(Rtop * std::sin(t)), float(Rtop * std::cos(t)));
    });
    MachiningContext sc = makeCtx(&slot, nullptr, &lib, slot.bounds(), 0);
    sc.aAxis = true;
    sc.aY = sc.aZ = 0;
    Operation so = base;
    so.p.rotRegion = 1;
    CHECK(computeOperation(so, sc));
    double gap = 1e9, aSide = 0;
    for (const Move &m : so.path.moves) {
        if (m.type == Move::Rapid) continue;
        aSide = std::max<double>(aSide, std::abs(m.a - 360 * std::round(m.a / 360)));
        for (double side : {-half, half})
            for (double z = 14; z <= Rtop * std::cos(tw); z += 0.02) {
                // duvar noktası parça A kadar dönünce takımın önünde nerede: yana uzaklık takım yarıçapından küçük olamaz
                const QVector3D q = rotaryMatrix(m.a, 0, 0).map(QVector3D(0, float(side), float(z)));
                if (q.z() > m.p.z() - 1e-3) gap = std::min<double>(gap, std::abs(q.y()));
            }
    }
    std::fprintf(stderr, "  düz duvarlı cep: %zu hareket, A ±%.1f, takım merkezi - duvar en az %.3f (yarıçap 1.5 + pay 0.2)\n", so.path.moves.size(), aSide, gap);
    CHECK(gap > 1.67 && gap < 1.8);
    CHECK(aSide > 15);
    // Post: çok turlu A kesintisiz yazılır
    Operation turns = op[2];
    for (Move &m : turns.path.moves) m.a += 3600;
    PostOptions po;
    po.aAxis = true;
    QStringList warn;
    const QString nc = postMitsubishiM80({&turns}, lib, po, &warn);
    CHECK(nc.contains(QStringLiteral("A36")) && !nc.contains(QStringLiteral("A999.99")));
}



// Alt / üst çokgenden kapalı prizma (yan yüzler + kapaklar)
static Mesh prismMesh(const std::vector<QPointF> &bot, const std::vector<QPointF> &top, double h) {
    Mesh m;
    const size_t n = bot.size();
    auto tri = [&](QVector3D a, QVector3D b, QVector3D c) { Triangle t; t.v[0] = a; t.v[1] = b; t.v[2] = c; m.triangles.push_back(t); };
    auto B = [&](size_t i) { return QVector3D(float(bot[i % n].x()), float(bot[i % n].y()), 0.f); };
    auto T = [&](size_t i) { return QVector3D(float(top[i % n].x()), float(top[i % n].y()), float(h)); };
    for (size_t i = 0; i < n; ++i) {
        tri(B(i), B(i + 1), T(i + 1));
        tri(B(i), T(i + 1), T(i));
    }
    for (size_t i = 1; i + 1 < n; ++i) {
        tri(B(0), B(i + 1), B(i));
        tri(T(0), T(i), T(i + 1));
    }
    m.recomputeNormals();
    return m;
}

// v0.59: çizgi üstü (ofsetsiz) kesim, açık çizgi, sabit konik açı, STL'den 4 eksen XYUV
static void testWireV059() {
    Drawing2D q;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {QPointF(0, 0), QPointF(20, 0), QPointF(20, 10), QPointF(0, 10)};
    q.items.push_back(sq);
    Polyline2D ln;  // açık çizgi
    ln.pts = {QPointF(30, 0), QPointF(40, 0)};
    q.items.push_back(ln);
    wire::Settings s;
    s.leadLen = 2;
    // Dişi: açık çizgi kesilmez
    QStringList notes;
    CHECK(wire::plan(q, s, {}, &notes).size() == 1);
    // Çizgi üstü: telafi yok, açık çizgi de kesilir, uçlardan giriş uzunluğu kadar taşar
    s.kind = wire::CutKind::OnLine;
    s.skims.push_back(wire::Pass{QStringLiteral("x"), 1, 2, 0.1});
    auto on = wire::plan(q, s, {}, &notes);
    CHECK(on.size() == 2);
    const QString sod = wire::post(on, s);
    CHECK(!sod.contains(QStringLiteral("G41")) && !sod.contains(QStringLiteral("G42")) && !sod.contains(QStringLiteral(" H001;")));
    CHECK(!sod.contains(QStringLiteral("C002")));  // ofsetsiz: tek paso
    for (const auto &c : on) {
        CHECK(!c.comp);
        if (c.open) {
            CHECK(std::hypot(c.start.x() - 28, c.start.y()) < 1e-6);
            CHECK(std::hypot(c.finish.x() - 42, c.finish.y()) < 1e-6);
        } else {
            // kontur tam çizginin üstünde: bütün noktalar karenin kenarında
            for (const QPointF &p : wire::tessellate(c)) {
                const double dx = std::min(std::fabs(p.x()), std::fabs(p.x() - 20)), dy = std::min(std::fabs(p.y()), std::fabs(p.y() - 10));
                CHECK(std::min(dx, dy) < 1e-6);
            }
        }
    }
    wire::Settings fx = wire::defaults(wire::Machine::MitsubishiFx);
    fx.kind = wire::CutKind::OnLine;
    fx.leadLen = 2;
    const QString m = wire::post(wire::plan(q, fx), fx);
    CHECK(!m.contains(QStringLiteral("G41")) && !m.contains(QStringLiteral("G42")) && !m.contains(QStringLiteral("G40")));
    CHECK(m.contains(QStringLiteral("G01 X42. ")));
    // Sabit konik: şekil alttan geniş, saat yönünde G52, tersinde G51; çıkışta G50
    wire::Settings t;
    t.leadLen = 2;
    t.axes = wire::Axes::Taper;
    t.taperAngle = 1.5;
    QString g = wire::post(wire::plan(q, t, {0}), t);
    CHECK(g.contains(QRegularExpression(QStringLiteral(" G42 G52 H000;\r\n\\S+ G01 X\\S+ Y\\S+;\r\n\\S+ C001;\r\n\\S+ H001;\r\n\\S+ A1.5;"))) && g.contains(QRegularExpression(QStringLiteral(" H000;\r\n\\S+ A0.0;\r\n\\S+ G40 G50 G01"))));
    t.cw = false;
    CHECK(wire::post(wire::plan(q, t, {0}), t).contains(QStringLiteral("G41 G51 H000")));
    t.taperAngle = -1.5;
    CHECK(wire::post(wire::plan(q, t, {0}), t).contains(QStringLiteral("G41 G52 H000")));
    fx.kind = wire::CutKind::Die;
    fx.axes = wire::Axes::Taper;
    fx.taperAngle = 0.5;
    g = wire::post(wire::plan(q, fx, {0}), fx);
    CHECK(g.contains(QRegularExpression(QStringLiteral("G41 G01 X\\S+ Y\\S+ A\\.5 H1 "))) && g.contains(QRegularExpression(QStringLiteral("G40 G01 .*A0\\. "))) && g.contains(QStringLiteral("(taper mode)")));
    CHECK(!g.contains(QStringLiteral("G51")) && !g.contains(QStringLiteral("G50")));
    fx.taperFlip = true;
    CHECK(wire::post(wire::plan(q, fx, {0}), fx).contains(QStringLiteral(" A-.5 H1 ")));
    fx.taperFormat = 1;
    CHECK(wire::post(wire::plan(q, fx, {0}), fx).contains(QStringLiteral("G51 A.5 ")));

    // STL: kare kesik piramit zımba (alt 20x20, üst 18x18, 10 mm) + dik silindir
    std::vector<QPointF> bot{{0, 0}, {20, 0}, {20, 20}, {0, 20}}, top{{1, 1}, {19, 1}, {19, 19}, {1, 19}};
    Mesh mesh = prismMesh(bot, top, 10);
    std::vector<QPointF> cb, ct;
    for (int i = 0; i < 48; ++i) {
        const double a = 2 * M_PI * i / 48;
        cb.emplace_back(40 + 3 * std::cos(a), 10 + 3 * std::sin(a));
    }
    ct = cb;
    Mesh cyl = prismMesh(cb, ct, 10);
    mesh.triangles.insert(mesh.triangles.end(), cyl.triangles.begin(), cyl.triangles.end());
    Drawing2D d;
    double h = 0;
    QString err;
    CHECK(wire::drawingFromMesh(mesh, d, &h, &err));
    CHECK(std::fabs(h - 10) < 1e-4);
    CHECK(d.items.size() == 2);
    int nUp = 0, nCircle = 0;
    for (const auto &pl : d.items) {
        nUp += pl.upper.empty() ? 0 : 1;
        if (pl.isCircle) {
            ++nCircle;
            CHECK(std::fabs(pl.diameter - 6) < 0.02);
        }
    }
    CHECK(nUp == 1 && nCircle == 1);
    wire::Settings u;
    u.kind = wire::CutKind::Punch;
    u.axes = wire::Axes::Xyuv;
    u.leadLen = 3;
    auto uc = wire::plan(d, u, {}, &notes);
    CHECK(uc.size() == 2);
    int nx = 0;
    for (const auto &c : uc) {
        if (!c.xyuv()) continue;
        ++nx;
        CHECK(c.lower.size() >= 5);
        // her alt noktanın üst eşi 1 mm içeride (köşelerde √2)
        for (size_t i = 0; i < c.lower.size(); ++i) {
            const double dd = std::hypot(c.lower[i].x() - c.upper[i].x(), c.lower[i].y() - c.upper[i].y());
            CHECK(dd > 0.99 && dd < 1.4143);
        }
    }
    CHECK(nx == 1);
    u.dualFormat = 1;
    g = wire::post(uc, u);
    CHECK(g.contains(QStringLiteral("G74")) && g.contains(QStringLiteral("G75")) && g.contains(QStringLiteral(" U1.0 V1.0")));
    if (qEnvironmentVariableIsSet("FURCAM_WIRE_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(g));
    CHECK(g.contains(QStringLiteral("(4 AXIS PROFILING")) && g.contains(QStringLiteral("(2 AXIS PROFILING")));
}

// v0.99: kontura özel ayar, işe göre sıra, gidiş dönüş ince pasolar, ofsetli açık kontur, iki profilli Sodick satırı
// Bağlama: kafa ile pabuç arasındaki uzaklık elle hesaplananla aynı
static void testWireClamps() {
    using namespace wire;
    Drawing2D d;
    Polyline2D p;
    p.closed = true;
    p.pts = {{0, 0}, {40, 0}, {40, 30}, {0, 30}};
    d.items = {p};
    for (Machine m : {Machine::Sodick, Machine::MitsubishiFx}) {
        Settings s = defaults(m);
        s.kind = CutKind::Die;
        s.headDia = 30;
        s.headGap = 0.1;
        s.clamps = {{{65, 15}, 30, 20, 15, false}};  // sol kenarı X50: tele 10 mm, kafa 15 mm
        const std::vector<Cut> cuts = plan(d, s, {0});
        std::vector<ClampHit> h = clampHits(cuts, s, schedule(cuts, s));
        CHECK(h.size() == 1 && h[0].upper && !h[0].rapid && std::fabs(h[0].depth - 5) < 0.01 && std::fabs(h[0].at.x() - 40) < 0.01);
        CHECK(clampTexts(h, cuts, schedule(cuts, s), {QStringLiteral("M1")}).value(0) == QStringLiteral("M1 kesilirken üst kafa 1. pabuca 5.0 mm giriyor."));
        s.headGap = 16;  // kafa pabucun üstünden geçer
        CHECK(clampHits(cuts, s, schedule(cuts, s)).empty());
        s.headGap = 0.1;
        s.clamps[0].below = true;
        h = clampHits(cuts, s, schedule(cuts, s));
        CHECK(h.size() == 1 && !h[0].upper);
        s.clamps[0] = {{71, 15}, 30, 20, 15, false};  // 16 mm uzakta
        CHECK(clampHits(cuts, s, schedule(cuts, s)).empty());
        // İki kontur arasında duran pabuç: yalnız boşta giderken
        Drawing2D two = d;
        for (QPointF &q : p.pts) q += QPointF(200, 0);
        two.items.push_back(p);
        s.clamps[0] = {{120, 15}, 30, 40, 15, false};
        const std::vector<Cut> c2 = plan(two, s, {0, 1});
        h = clampHits(c2, s, schedule(c2, s));
        CHECK(h.size() == 1 && h[0].rapid);
    }
}

// Elle kaydırılan eşleme: üst kare bir kenar döner, tel her köşede bir köşe ileriye gider
static void testWireUpperShift() {
    using namespace wire;
    Drawing2D d;
    Polyline2D p;
    p.closed = true;
    p.pts = {{0, 0}, {20, 0}, {20, 20}, {0, 20}};
    p.upper = {{2, 2}, {18, 2}, {18, 18}, {2, 18}, {2, 2}};
    d.items = {p};
    Settings s = defaults(Machine::Sodick);
    s.kind = CutKind::Die;
    s.axes = Axes::Xyuv;
    const auto lean = [&](int shift) {
        d.items[0].upperShift = shift;
        const std::vector<Cut> c = plan(d, s, {0});
        double most = 0;
        CHECK(c.size() == 1 && c[0].xyuv());
        for (size_t i = 0; i < c[0].lower.size(); ++i) most = std::max(most, std::hypot(c[0].lower[i].x() - c[0].upper[i].x(), c[0].lower[i].y() - c[0].upper[i].y()));
        return most;
    };
    CHECK(std::fabs(lean(0) - std::hypot(2, 2)) < 0.01);
    CHECK(std::fabs(lean(1) - std::hypot(2, 18)) < 0.01);
    CHECK(std::fabs(lean(4) - lean(0)) < 0.01);
    CHECK(std::fabs(lean(2) - std::hypot(18, 18)) < 0.01);
}

static void testWireV099() {
    testWireClamps();
    testWireUpperShift();
    using namespace wire;
    Drawing2D d;
    const auto box = [](double x0, double y0, double x1, double y1) {
        Polyline2D p;
        p.closed = true;
        p.pts = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        return p;
    };
    d.items = {box(0, 0, 100, 60), box(10, 10, 40, 40), box(60, 10, 90, 30)};
    Polyline2D ln;
    ln.pts = {{10, 50}, {90, 50}};
    d.items.push_back(ln);
    for (Machine mc : {Machine::Sodick, Machine::MitsubishiFx}) {
        const bool sod = mc == Machine::Sodick;
        Settings s = defaults(mc);
        s.order = 1;
        s.skims = {Pass{s.condCut, 1232, 4.5, 0.13}, Pass{s.condCut, 1233, 5, 0.12}};
        const QString plain = post(plan(d, s, {1, 2}), s);
        // Aynı değerlerle kontura özel ayar kodu değiştirmez
        s.own[2] = s;
        CHECK(post(plan(d, s, {1, 2}), s) == plain);
        // Dişi ve erkek aynı programda, zımba başka koşulla
        s.own[0] = s;
        s.own[0].kind = CutKind::Punch;
        s.own[0].offCut = 0.2;
        s.own[0].eCode = 1500;
        s.own[0].skims.resize(1);
        const std::vector<Cut> cuts = plan(d, s, {0, 1, 2});
        CHECK(cuts.size() == 3 && cuts[0].rightComp != cuts[1].rightComp && cuts[0].start.y() * 1.0 != cuts[1].start.y());
        CHECK(skimCount(cuts[0], s) == 1 && skimCount(cuts[1], s) == 2);
        QString nc = post(cuts, s);
        if (sod) CHECK(nc.contains(QStringLiteral("H011   = + 000000.2000 (OP2-CUT1)")) && nc.contains(QStringLiteral(" H011;")) && nc.contains(QStringLiteral(" C012;")) && !nc.contains(QStringLiteral(" C013;")));
        else CHECK(nc.contains(QStringLiteral("H11=.2 ")) && nc.contains(QStringLiteral(" H11 ")) && nc.contains(QStringLiteral("E1500 ")) && nc.contains(QStringLiteral(" H12 ")));
        CHECK(nc::read(nc, nc::Dialect::Wire).issues.empty());
        // Proje dosyası için gidiş dönüş
        CHECK(contourToJson(contourFromJson(contourToJson(s.own[0]))) == contourToJson(s.own[0]));

        // İşe göre: önce kabalar (bağlı), sonra göbek ayırma, sonra bütün inceler
        Settings p = s;
        p.own.clear();
        p.sequence = Sequence::Phases;
        for (bool tabs : {true, false}) {
            p.tabs = tabs;
            const std::vector<Cut> cs = plan(d, p, {1, 2});
            const Program pr = schedule(cs, p);
            CHECK(int(pr.runs.size()) == (tabs ? 8 : 6) && pr.day == (tabs ? 2 : 0));
            double L = 0;
            for (size_t i = 0; i < pr.runs.size(); ++i) {
                const Run &r = pr.runs[i];
                CHECK(i == 0 || r.phase >= pr.runs[i - 1].phase);
                CHECK((r.phase == 2) == (r.pass > 1) && r.release == (r.phase == 1));
                CHECK(r.thread == (i == 0 || pr.runs[i - 1].cutWire));
                if (r.pass == 1) L += pathLength(r.on, r.segs);
            }
            CHECK(near(L, 120 + 100 + (tabs ? 1.0 : 0.0), 1e-6) && pr.minutes.size() == pr.runs.size());
            nc = post(cs, p);
            CHECK(nc.count(QStringLiteral("(INCE PASOLAR)")) == 1 && nc.count(QStringLiteral("M00")) == (tabs ? 3 : 2));
            CHECK(nc::read(nc, nc::Dialect::Wire).issues.empty());
            // Aşamanın elle sırası
            p.phaseOrder[2] = {2, 1};
            const Program sw = schedule(cs, p);
            CHECK(cs[size_t(sw.runs.back().cut)].item == 1 && cs[size_t(sw.runs[0].cut)].item == 1);
            p.phaseOrder[2].clear();
            // İnce paso bölümünden devam
            const int k = int(pr.runs.size()) - 2;
            const Resume re = resume(cs, p, {k, 0});
            CHECK(re.program.runs.size() == 2 && re.program.runs[0].thread && re.program.day == 0);
        }
        // Elle sıra
        Settings m = s;
        m.own.clear();
        m.order = 3;
        m.manual = {2, 1};
        CHECK(plan(d, m, {1, 2})[0].item == 2);

        // Gidiş dönüş ince pasolar: telafi tarafı hep atıkta, tel aynı noktalara döner
        Settings a = s;
        a.own.clear();
        a.alternate = true;
        a.leadArc = true;
        const std::vector<Cut> ac = plan(d, a, {1});
        const Program ap = schedule(ac, a);
        CHECK(ap.runs.size() == 3 && ap.runs[1].right != ap.runs[0].right && ap.runs[2].right == ap.runs[0].right && ap.runs[0].stop);
        for (const Run &r : ap.runs) {
            CHECK(near(pathLength(r.on, r.segs), 120, 1e-6) && r.lead.size() == 2);
            // teğet yayın sonundaki yön, konturun ilk yönüyle aynı
            const auto l = tessellateSegs(r.from, r.lead, 0.0001);
            const QPointF u = l.back() - l[l.size() - 2], v = r.segs[0].end - r.on;
            CHECK(QPointF::dotProduct(u, v) / std::hypot(u.x(), u.y()) / std::hypot(v.x(), v.y()) > 0.999);
        }
        nc = post(ac, a);
        CHECK(nc.count(QStringLiteral("G41")) + nc.count(QStringLiteral("G42")) == 3 && nc.contains(QStringLiteral("G41")) && nc.contains(QStringLiteral("G42")));
        CHECK(nc.count(QStringLiteral("M00")) == 1 && nc::read(nc, nc::Dialect::Wire).issues.empty());
        CHECK(resume(ac, a, {1, 30}).program.runs.size() == 3);

        // Ofsetli açık kontur: çizginin yanı, ince pasolar ters yönde
        Settings o = s;
        o.own.clear();
        o.own[3] = o;
        o.own[3].openSide = 1;
        const std::vector<Cut> oc = plan(d, o, {3});
        CHECK(oc.size() == 1 && oc[0].comp && oc[0].open && !oc[0].rightComp);
        const Program op = schedule(oc, o);
        CHECK(op.runs.size() == 3 && op.runs[1].right && near(op.runs[1].on.x(), 90) && near(op.runs[1].out.x(), 10 - o.leadLen) && !op.runs[0].release && op.runs[2].cutWire);
        CHECK(nc::read(post(oc, o), nc::Dialect::Wire).issues.empty());
        // Süre kalınlıkla orantılı, iki tezgahta da var
        o.partHeight = 20;
        const double t20 = runMinutes(op.runs[0], oc[0], o);
        o.partHeight = 40;
        CHECK(t20 > 0 && near(runMinutes(op.runs[0], oc[0], o), 2 * t20, 1e-9));
        // Tek pasoda göbek için durur
        Settings one = defaults(mc);
        CHECK(post(plan(d, one, {1, 2}), one).count(QStringLiteral("M00")) == 2);
        one.stopForCore = false;
        CHECK(post(plan(d, one, {1, 2}), one).count(QStringLiteral("M00")) == 0);
    }
    // Sodick iki profil: yaylar yay kalır, okuyunca alt ve üst profil geri gelir
    Drawing2D u;
    Polyline2D c;
    c.closed = c.isCircle = true;
    c.center = {30, 20};
    c.diameter = 20;
    appendArc(c.pts, c.center, 10, 0, 2 * M_PI, true, 0.002);
    appendArc(c.upper, c.center, 8, 0, 2 * M_PI, true, 0.002);
    Polyline2D sq = box(60, 0, 80, 20);
    sq.upper = {{61, 1}, {79, 1}, {79, 19}, {61, 19}};
    u.items = {c, sq};
    for (bool topFirst : {true, false}) {
        Settings s = defaults(Machine::Sodick);
        s.axes = Axes::Xyuv;
        s.order = 1;
        s.tp = topFirst ? 30 : 0;
        s.tn = topFirst ? 0 : 30;
        const std::vector<Cut> cs = plan(u, s);
        CHECK(cs.size() == 2 && cs[0].xyuv() && cs[1].xyuv());
        const QString nc = post(cs, s);
        if (qEnvironmentVariableIsSet("FURCAM_WIRE_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(nc));
        CHECK(nc.contains(QStringLiteral("G142 H000;")) && nc.count(QStringLiteral("G140;")) == 2 && !nc.contains(QStringLiteral("G74")) && !nc.contains(QStringLiteral(" U")));
        CHECK(nc.count(QRegularExpression(QStringLiteral("G0[23] [^:]*: G0[23]"))) >= 2 && nc.count(QLatin1Char('\n')) < 75);
        const nc::Program rd = nc::read(nc, nc::Dialect::Wire);
        CHECK(rd.issues.empty());
        int seen = 0;
        for (const nc::Step &st : rd.steps) {
            const QPointF lo = st.to.toPointF(), up = lo + st.uvTo.toPointF();
            const double rl = std::hypot(lo.x() - 30, lo.y() - 20), ru = std::hypot(up.x() - 30, up.y() - 20);
            if (std::fabs(rl - 10) < 0.02) { ++seen; CHECK(std::fabs(ru - 8) < 0.03); }
        }
        CHECK(seen > 20);
    }
}

static void testWireEdm() {
    // Furkan'ın Sodick VZ300L örneğinin (34KLP2.nc) ilk iki deliği birebir
    Drawing2D d;
    auto hole = [&](double x, double y) {
        Polyline2D pl;
        pl.isCircle = true;
        pl.closed = true;
        pl.center = QPointF(x, y);
        pl.diameter = 1.6;
        appendArc(pl.pts, pl.center, 0.8, 0, 6.283185307179586, true, 0.01);
        d.items.push_back(pl);
    };
    hole(65.70195, -109.50353);
    hole(67.24811, -101.97981);
    wire::Settings s;
    s.programName = QStringLiteral("34KLP2");
    s.stopForCore = false;  // örnekte göbek için durma yok
    s.entryAngle = -10;  // örnekteki girişler 0° noktasının biraz altında
    QStringList notes;
    auto cuts = wire::plan(d, s, {}, &notes);
    CHECK(cuts.size() == 2);
    if (cuts.size() != 2) return;
    CHECK(cuts[0].item == 1);  // sıfıra yakın olan önce
    // Örnekteki giriş noktaları (EdgeCAM'in seçtiği)
    const QPointF e0(68.04571, -102.04181), e1(66.49472, -109.61085);
    cuts[0].entry = e0; cuts[0].segs.back().end = e0;
    cuts[1].entry = e1; cuts[1].segs.back().end = e1;
    const QString got = wire::post(cuts, s);
    const QString exp = QStringLiteral("(1);\r\n(34KLP2);\r\n();\r\n(SODICK-PEPS NC MM);\r\n(           ON OFF   IP HRP MAO     SV   V   SF C PIK CTRL  WK  WT  WS  WP   PC SK);\r\nC000   =   012 012 2215 000 250 +045.0 8.0 9105 0 000 0000 025 160 130 045 0000 00;\r\nC001   =   014 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00;\r\n();\r\nH000   = + 000000.0100 (OP1-APPROACH)                                  ;\r\nH001   = + 000000.1450 (OP1-CUT1)                                      ;\r\n();\r\n();\r\nN10 G90;\r\nN20 T94;\r\nN30 G54;\r\nN40 G00 X0.0 Y0.0;\r\nN50 TP12.0;\r\nN60 TN0.0;\r\nN70 (2 AXIS PROFILING OF OP1-CUT1);\r\nN80 M03;\r\nN90 G00 X67.24811 Y-101.97981;\r\nN100 T91;\r\nN110 T94;\r\nN120 T84;\r\nN130 C000;\r\nN140 G42 H000;\r\nN150 G01 X68.04571 Y-102.04181;\r\nN160 C001;\r\nN170 H001;\r\nN180 G02 X68.04811 Y-101.97981 I-0.7976 J0.062;\r\nN190 G02 X68.04571 Y-102.04181 I-0.8 J0.0;\r\nN200 H000;\r\nN210 G40 G01 X67.24811 Y-101.97981;\r\nN220 T85;\r\nN230 (2 AXIS PROFILING OF OP1-CUT1);\r\nN240 M03;\r\nN250 T90;\r\nN260 G00 X65.70195 Y-109.50353;\r\nN270 T91;\r\nN280 T94;\r\nN290 T84;\r\nN300 C000;\r\nN310 G42 H000;\r\nN320 G01 X66.49472 Y-109.61085;\r\nN330 C001;\r\nN340 H001;\r\nN350 G02 X66.50195 Y-109.50353 I-0.79277 J0.10732;\r\nN360 G02 X66.49472 Y-109.61085 I-0.8 J0.0;\r\nN370 H000;\r\nN380 G40 G01 X65.70195 Y-109.50353;\r\nN390 T85;\r\nN400 T90;\r\nN410 M02;\r\n\r\n");
    {
        const nc::Program pr = nc::read(got, nc::Dialect::Wire);
        reportNc("tel", pr, 0);
        CHECK(pr.issues.empty() && std::abs(pr.feedLength - wire::cutLength(cuts)) < 5 && near(pr.cutBounds.max.x(), 67.24811 + 0.8, 0.01));
    }
    CHECK(got == exp);
    if (got != exp) {
        const QStringList a = got.split(QStringLiteral("\r\n")), b = exp.split(QStringLiteral("\r\n"));
        for (int i = 0; i < std::max(a.size(), b.size()); ++i)
            if (a.value(i) != b.value(i)) { qWarning("tel satir %d: '%s' != '%s'", i, qPrintable(a.value(i)), qPrintable(b.value(i))); break; }
    }
    CHECK(wire::num(0) == QStringLiteral("0.0") && wire::num(-0.8) == QStringLiteral("-0.8") && wire::num(12) == QStringLiteral("12.0"));
    // Kare matris (iç) ve zımba (dış): telafi tarafı, başlangıç içeride/dışarıda, kontur kapalı
    Drawing2D q;
    Polyline2D sq;
    sq.closed = true;
    sq.pts = {QPointF(0, 0), QPointF(20, 0), QPointF(20, 10), QPointF(0, 10)};
    q.items.push_back(sq);
    s.leadLen = 2;
    auto die = wire::plan(q, s);
    CHECK(die.size() == 1);
    if (die.size() == 1) {
        CHECK(die[0].rightComp);
        CHECK(die[0].start.x() > 0 && die[0].start.x() < 20 && die[0].start.y() > 0 && die[0].start.y() < 10);
        CHECK(std::fabs(wire::cutLength(die) - 60) < 1e-3);
        const auto pts = wire::tessellate(die[0]);
        CHECK(std::hypot(pts.back().x() - pts.front().x(), pts.back().y() - pts.front().y()) < 1e-4);
    }
    s.kind = wire::CutKind::Punch;
    auto punch = wire::plan(q, s);
    CHECK(punch.size() == 1 && !punch[0].rightComp);
    if (punch.size() == 1) CHECK(punch[0].start.x() < 0 || punch[0].start.x() > 20 || punch[0].start.y() < 0 || punch[0].start.y() > 10);
    // Faz 1: yay girişi, pulsuz kesim, elle başlangıç, sıra
    {
        Drawing2D q2;
        Polyline2D sq2;
        sq2.closed = true;
        sq2.pts = {QPointF(0, 0), QPointF(20, 0), QPointF(20, 10), QPointF(0, 10)};
        q2.items.push_back(sq2);
        Polyline2D h2;
        h2.isCircle = true;
        h2.closed = true;
        h2.center = QPointF(40, 5);
        h2.diameter = 3;
        appendArc(h2.pts, h2.center, 1.5, 0, 6.283185307179586, true, 0.01);
        q2.items.push_back(h2);
        wire::Settings a = wire::defaults(wire::Machine::Sodick);
        a.leadArc = true;
        a.leadArcR = 1.0;
        a.noCore = true;
        a.noCoreMaxDia = 4;
        a.order = 1;
        const auto cs = wire::plan(q2, a);
        CHECK(cs.size() == 2 && cs[0].item == 0 && cs[1].item == 1);
        if (cs.size() == 2) {
            // yay girişi: doğru + yay, yay giriş noktasında biter ve yarıçapı R
            CHECK(cs[0].lead.size() == 2 && cs[0].lead[1].arc);
            if (cs[0].lead.size() == 2) {
                const auto &l = cs[0].lead;
                CHECK(std::hypot(l[1].end.x() - cs[0].entry.x(), l[1].end.y() - cs[0].entry.y()) < 1e-9);
                CHECK(std::fabs(std::hypot(l[0].end.x() - l[1].center.x(), l[0].end.y() - l[1].center.y()) - 1.0) < 1e-9);
                CHECK(std::fabs(std::hypot(cs[0].entry.x() - l[1].center.x(), cs[0].entry.y() - l[1].center.y()) - 1.0) < 1e-9);
                // yay merkezi içeride (matris), giriş kenara teğet: merkez-giriş kenara dik
                CHECK(l[1].center.y() > 0 && l[1].center.y() < 10);
            }
            // pulsuz: halkalar merkezden, en dış halka r - telafi - pay, sonunda merkeze dönüş
            const auto &r = cs[1].rough;
            CHECK(r.size() >= 4 && !r.back().arc && std::hypot(r.back().end.x() - 40, r.back().end.y() - 5) < 1e-9);
            double rmax = 0;
            for (const auto &sg : r) rmax = std::max(rmax, std::hypot(sg.end.x() - 40, sg.end.y() - 5));
            CHECK(std::fabs(rmax - (1.5 - a.offCut - a.noCoreAllowance)) < 1e-9);
            a.skims.push_back({QStringLiteral("1 2 3"), 0, 0, 0.1});
            const QString nc = wire::post(cs, a);
            CHECK(nc.contains(QStringLiteral("(NO CORE ROUGHING);")) && nc.count(QStringLiteral("M00;")) == 1);  // pulsuz delikte göbek durması yok
            a.machine = wire::Machine::MitsubishiFx;
            const QString fx = wire::post(cs, a);
            CHECK(fx.contains(QStringLiteral("(no core roughing)")));
        }
        // elle başlangıç: kare içinde (5,8) -> giriş üst kenarda (5,10)
        wire::Settings b = wire::defaults(wire::Machine::Sodick);
        std::map<int, QPointF> st{{0, QPointF(5, 8)}, {1, QPointF(40, 6)}};
        const auto cm = wire::plan(q2, b, {}, nullptr, st);
        CHECK(cm.size() == 2);
        for (const auto &c : cm) {
            if (c.item == 0) CHECK(std::hypot(c.entry.x() - 5, c.entry.y() - 10) < 1e-6 && std::hypot(c.start.x() - 5, c.start.y() - 8) < 1e-9);
            if (c.item == 1) CHECK(std::hypot(c.entry.x() - 40, c.entry.y() - 6.5) < 1e-6);
        }
        b.order = 2;
        const auto co = wire::plan(q2, b);
        CHECK(co.size() == 2 && co[0].item == 0);
    }
    // Koşul veritabanı (uydurma değerler; gerçek tablolar depoya konmaz) + çok pasolu kesim
    {
        QTemporaryFile f;
        CHECK(f.open());
        f.write("FURCAM-TEL-KOSUL;1\nseq;machine;tech;material;wire_type;wire_dia_mm;wire;thickness_mm;cuts;nozzle;cutchar;surface;ra;cut_no;offset_mm;h;e;feed_mm_min;cond\n"
                "7;VZ;T1;Steel;1;0.25;Brass 0.25;30;2;1;Close;3.0 Ry;0.5;1;0.2;1;1;3;11.0 12.0 2215.0 0.0 230.0 41.0 8.0 45.0 0.0 0.0 0.0 25.0 160.0 130.0 50.0 0.0 0.0\n"
                "7;VZ;T1;Steel;1;0.25;Brass 0.25;30;2;1;Close;3.0 Ry;0.5;2;0.14;2;2;6;2.0 10.0 2215.0 0.0 0.0 -5.5 6.0 1078.0 0.0 0.0 0.0 25.0 180.0 130.0 140.0 0.0 0.0\n"
                "7;VZ;T1;Steel;1;0.25;Brass 0.25;30;2;1;Close;3.0 Ry;0.5;100;0.01;0;0;0;12.0 13.0 2215.0 0.0 240.0 40.0 8.0 45.0 0.0 0.0 0.0 25.0 160.0 130.0 45.0 0.0 0.0\n"
                "9;FXX;;Steel;1;0.25;Brass 0.25;30;2;0;STD;4 Rz;0.6;1;0.22;1;1331;2.1;\n"
                "9;FXX;;Steel;1;0.25;Brass 0.25;30;2;0;STD;4 Rz;0.6;2;0.17;2;1332;4.4;\n");
        f.close();
        QString err;
        const auto rec = wire::loadRecipes(f.fileName(), &err);
        CHECK(rec.size() == 2);
        if (rec.size() == 2) {
            CHECK(rec[0].passes.size() == 3 && rec[0].passes.back().cutNo == 100 && rec[0].thickness == 30);
            CHECK(wire::sodickCond(rec[0].pass(100)->cond) == QStringLiteral("012 013 2215 000 240 +040.0 8.0 0045 0 000 0000 025 160 130 045 0000 00"));
            CHECK(wire::sodickCond(rec[0].pass(2)->cond).contains(QStringLiteral(" -005.5 6.0 1078 ")));
            wire::Settings ss = wire::defaults(wire::Machine::Sodick);
            wire::applyRecipe(rec[0], ss);
            CHECK(ss.skims.size() == 1 && std::fabs(ss.offCut - 0.2) < 1e-9 && std::fabs(ss.skims[0].off - 0.14) < 1e-9);
            const QString nc = wire::post(cuts, ss);
            CHECK(nc.contains(QStringLiteral("C002   =   002 010 2215")) && nc.contains(QStringLiteral("H002   = + 000000.1400 (OP1-CUT2)")));
            CHECK(nc.count(QStringLiteral("M00;")) == 2 && nc.count(QStringLiteral(" C002;")) == 2 && nc.count(QStringLiteral(" H002;")) == 2);
            wire::Settings ms = wire::defaults(wire::Machine::MitsubishiFx);
            wire::applyRecipe(rec[1], ms);
            ms.offAdjust = -0.02;
            CHECK(wire::post(cuts, ms).contains(QStringLiteral("H1=.2 \r\n")));
            ms.offAdjust = 0;
            CHECK(ms.eCode == 1331 && std::fabs(ms.feed - 2.1) < 1e-9 && ms.skims.size() == 1 && ms.skims[0].e == 1332);
            const QString fx = wire::post(cuts, ms);
            CHECK(fx.contains(QStringLiteral("H2=.17 \r\n")) && fx.contains(QStringLiteral("E1332 F4.4 ")) && fx.contains(QStringLiteral(" H2 \r\n")) && fx.count(QStringLiteral("M00 ")) == 2);
        }
    }
    // Furkan'ın EdgeCAM 2026 Sodick örnekleri: Ø20 dişi (açı telafili) ve 50x50 (köşe stratejili), 15 mm
    {
        const auto body = [](const QString &nc) {
            QStringList v;
            for (QString l : nc.split(QStringLiteral("\r\n"))) {
                const bool c = l.startsWith(QLatin1Char('C')) || l.startsWith(QLatin1Char('H')) || l.startsWith(QLatin1Char('N'));
                if (c) v << l.simplified().replace(QStringLiteral(" ;"), QStringLiteral(";"));
            }
            return v;
        };
        const auto same = [&](const QString &nc, const QStringList &want) {
            const QStringList got = body(nc);
            CHECK(got == want);
            for (int i = 0; i < std::max(got.size(), want.size()); ++i)
                if (got.value(i) != want.value(i)) { qWarning("par20 satir %d: '%s' != '%s'", i, qPrintable(got.value(i)), qPrintable(want.value(i))); break; }
            const nc::Program pr = nc::read(nc, nc::Dialect::Wire);
            CHECK(pr.issues.empty());
            CHECK(pr.cutBounds.max.x() < 25.01 && pr.cutBounds.min.x() < -9.99);
        };
        wire::Settings p = wire::defaults(wire::Machine::Sodick);
        p.programName = QStringLiteral("PAR20");
        p.sodickStyle = 1;
        p.g54 = false;
        p.stopForCore = false;
        p.tp = 15;
        p.condApproach = QStringLiteral("008 015 2215 000 270 +050.0 8.0 0080 0 000 0000 025 160 080 040 0000 00");
        p.condCut = QStringLiteral("013 013 3215 000 440 +027.0 8.0 0078 0 000 0000 025 160 115 063 0000 00");
        p.offCut = 0.168;
        p.tiltCut = 0.002;
        Drawing2D a;
        Polyline2D ci;
        ci.isCircle = ci.closed = true;
        ci.diameter = 20;
        appendArc(ci.pts, {}, 10, 0, 6.283185307179586, true, 0.01);
        a.items = {ci};
        same(wire::post(wire::plan(a, p), p), {
            "C000 = 008 015 2215 000 270 +050.0 8.0 0080 0 000 0000 025 160 080 040 0000 00;", "C001 = 013 013 3215 000 440 +027.0 8.0 0078 0 000 0000 025 160 115 063 0000 00;",
            "H000 = + 000000.0100 (OP1-APPROACH);", "H001 = + 000000.1680 (OP1-CUT1);",
            "N1 G90;", "N2 T94;", "N3 (2 AXIS PROFILING OF OP1-CUT1);", "N4 TP15.0;", "N5 TN0.0;", "N6 T91;", "N7 T94;", "N8 T84;", "N9 C000;", "N10 G42 G52 H000;", "N11 G01 X10.0 Y0.0;", "N12 C001;",
            "N13 H001;", "N14 A0.002;", "N15 G02 X-10.0 Y0.0 I-10.0 J0.0;", "N16 G02 X10.0 Y0.0 I10.0 J0.0;", "N17 H000;", "N18 A0.0;", "N19 G40 G50 G01 X0.0 Y0.0;", "N20 T85;", "N21 T90;", "N22 M02;"});
        // Kare: giriş örnekteki noktada (EdgeCAM'in seçtiği yer), tel sıfırda
        p.condApproach = QStringLiteral("012 013 2215 000 240 +040.0 8.0 0065 0 000 0000 025 160 130 045 0000 00");
        p.condCut = QStringLiteral("013 013 2215 000 244 +032.0 8.0 0065 0 000 0000 025 160 130 055 0000 00");
        p.offCut = 0.159;
        p.tiltCut = 0;
        p.corner = 1;
        Drawing2D b;
        Polyline2D q5;
        q5.closed = true;
        q5.pts = {QPointF(-25, -25), QPointF(25, -25), QPointF(25, 25), QPointF(-25, 25)};
        b.items = {q5};
        auto cq = wire::plan(b, p, {}, nullptr, {{0, QPointF(5, -2.35242)}});
        CHECK(cq.size() == 1);
        if (cq.size() == 1) {
            cq[0].start = QPointF(0, 0);
            const QString nc = wire::post(cq, p);
            same(nc, {
                "C000 = 012 013 2215 000 240 +040.0 8.0 0065 0 000 0000 025 160 130 045 0000 00;", "C001 = 013 013 2215 000 244 +032.0 8.0 0065 0 000 0000 025 160 130 055 0000 00;",
                "H000 = + 000000.0100 (OP1-APPROACH);", "H001 = + 000000.1590 (OP1-CUT1);",
                "N1 G90;", "N2 T94;", "N3 (2 AXIS PROFILING OF OP1-CUT1);", "N4 TP15.0;", "N5 TN0.0;", "N6 T91;", "N7 T94;", "N8 T84;", "N9 C000;", "N10 G42 H000;", "N11 G01 X25.0 Y-2.35242;", "N12 C001;",
                "N13 H001;", "N14 G104 X1.0;", "N15 G01 X25.0 Y-25.0;", "N16 G01 X-25.0 Y-25.0;", "N17 G01 X-25.0 Y25.0;", "N18 G01 X25.0 Y25.0;", "N19 G01 X25.0 Y-2.35242;", "N20 H000;",
                "N21 G40 G01 X0.0 Y0.0;", "N22 G105;", "N23 T85;", "N24 T90;", "N25 M02;"});
        }
        // Üst kısım harfi harfine (Furkan'ın "normalde bu şekilde" dediği program), Ø20'de köşe stratejisi
        {
            QString nc = wire::post(wire::plan(a, p), p);
            const QString top = QStringLiteral("(1);\r\n(PAR20);\r\n();\r\n(SODICK-PEPS NC MM);\r\n(           ON OFF   IP HRP MAO     SV   V   SF C PIK CTRL  WK  WT  WS  WP   PC SK);\r\n"
                                               "C000   =   012 013 2215 000 240 +040.0 8.0 0065 0 000 0000 025 160 130 045 0000 00;\r\nC001   =   013 013 2215 000 244 +032.0 8.0 0065 0 000 0000 025 160 130 055 0000 00;\r\n();\r\n"
                                               "H000   = + 000000.0100 (OP1-APPROACH)                                  ;\r\nH001   = + 000000.1590 (OP1-CUT1)                                      ;\r\n();\r\n();\r\n(ESTIMATED CYCLE TIME ");
            CHECK(nc.startsWith(top));
            CHECK(nc.endsWith(QStringLiteral("N13 H001;\r\nN14 G104 X1.0;\r\nN15 G02 X-10.0 Y0.0 I-10.0 J0.0;\r\nN16 G02 X10.0 Y0.0 I10.0 J0.0;\r\nN17 H000;\r\nN18 G40 G01 X0.0 Y0.0;\r\nN19 G105;\r\nN20 T85;\r\nN21 T90;\r\nN22 M02;\r\n\r\n")));
        }
        // İnce paso ve ikinci delik: yalnız telafisi olan pasoda A, köşe yalnız kaba pasoda, sonraki delik M03 / G00 ile
        p.tiltCut = 0.002;
        p.skims = {{p.condCut, 0, 0, 0.13, 0}};
        Drawing2D two = a;
        two.items.push_back(ci);
        two.items[1].center = QPointF(50, 0);
        for (QPointF &x : two.items[1].pts) x += QPointF(50, 0);
        for (const bool tabs : {false, true}) {
            p.tabs = tabs;
            const QString nc = wire::post(wire::plan(two, p), p);
            CHECK(nc.count(QStringLiteral(" A0.002;")) == nc.count(QStringLiteral(" A0.0;")) && nc.count(QStringLiteral(" A0.0;")) == nc.count(QStringLiteral("G40 G50 ")) && nc.count(QRegularExpression(QStringLiteral(" G5[12] H000;"))) == nc.count(QStringLiteral(" A0.0;")));
            CHECK(nc.count(QStringLiteral("G104 X1.0;")) == nc.count(QStringLiteral("G105;")) && nc.count(QStringLiteral(" A0.0;")) >= 2 && nc.count(QStringLiteral("TP15.0;")) == 1);
            CHECK(nc.count(QStringLiteral(" T91;")) == nc.count(QStringLiteral(" M03;")) + 1 && nc.contains(QStringLiteral("G00 X50.0 Y0.0;")));
            CHECK(nc::read(nc, nc::Dialect::Wire).issues.empty());
        }
        // C satırı iki biçimde
        CHECK(wire::condLine(p.condCut) == p.condCut && wire::condLine(p.condCut + QStringLiteral("0000 000000")) == p.condCut && wire::condLine(QStringLiteral("1 2 3")) == QStringLiteral("1 2 3"));
        // BSA (Furkan'ın 10X10 programı): QAIC H satırlarından sonra, G149G249 son T85'ten sonra
        {
            QTemporaryFile f;
            CHECK(f.open());
            f.write("FURCAM-TEL-KOSUL;1\nseq;machine;tech;material;wire_type;wire_dia_mm;wire;thickness_mm;cuts;nozzle;cutchar;surface;ra;cut_no;offset_mm;h;e;feed_mm_min;cond;ints;a_deg;reals;aic\n"
                    "1;X;T;Steel;1;0.25;B;40;1;1;Close;20 Ry;2.5;1;0.166;1;1;0;13.0 13.0 2215.0 0.0 234.0 31.0 8.0 45.0 0.0 0.0 0.0 25.0 160.0 130.0 55.0 0.0 0.0;3;0;4 2.5 3.4 37.0 15.3;0.1250|002.0|0.1650|0.0400|016.0|0011|0038|15|035\n"
                    "2;X;T;Steel;1;0.25;B;50;1;1;Close;20 Ry;2.5;1;0.166;1;1;0;13.0 13.0 2215.0 0.0 234.0 31.0 8.0 45.0 0.0 0.0 0.0 25.0 160.0 130.0 55.0 0.0 0.0;3;0;4 2.5 3.4 37.0 15.3;0.0000|000.0|0.0000\n");
            f.close();
            const auto rec = wire::loadRecipes(f.fileName());
            CHECK(rec.size() == 2 && rec.back().aic.isEmpty());
            wire::Settings t = wire::defaults(wire::Machine::Sodick);
            t.sodickStyle = 1;
            if (!rec.empty()) wire::applyRecipe(rec[0], t);
            CHECK(!wire::post(wire::plan(a, t), t).contains(QStringLiteral("QAIC")));
            t.bsa = true;
            const QString q = QStringLiteral("QAIC(2,1,0.1250,002.0,0.1650,0.0400,016.0,0011,0038,15,035);\r\n");
            QString nc = wire::post(wire::plan(a, t), t);
            CHECK(nc.count(QStringLiteral("QAIC")) == 1 && nc.indexOf(q) > nc.indexOf(QStringLiteral("H001 ")) && nc.indexOf(q) < nc.indexOf(QStringLiteral("N1 G90;\r\nN2 T94;\r\nN3 G54;")));
            CHECK(nc.count(QStringLiteral("G149G249;")) == 1 && nc.indexOf(QStringLiteral("G149G249;")) > nc.lastIndexOf(QStringLiteral("T85;")));
            for (const auto &i : nc::read(nc, nc::Dialect::Wire).issues) std::fprintf(stderr, "HATA %d %s\n", i.line, qPrintable(i.text));
            CHECK(nc::read(nc, nc::Dialect::Wire).issues.empty());
            // Kendi değeri olan kontur gelince QAIC yenilenir
            Drawing2D two = a;
            two.items.push_back(ci);
            two.items[1].center = QPointF(50, 0);
            for (QPointF &x : two.items[1].pts) x += QPointF(50, 0);
            t.own[1] = t;
            t.own[1].aic = QStringLiteral("0.2000,001.0");
            nc = wire::post(wire::plan(two, t), t);
            CHECK(nc.count(QStringLiteral("QAIC")) == 2 && nc.contains(QStringLiteral("QAIC(2,1,0.2000,001.0);")));
            CHECK(wire::contourFromJson(wire::contourToJson(t.own[1]), wire::ContourSettings()).aic == t.own[1].aic);
            // Bütün gözlerde: kendi değeri olmayan göz programınkini alır; köşe de her gözde
            t.own[1].aic.clear();
            t.corner = 1;
            nc = wire::post(wire::plan(two, t), t);
            CHECK(nc.count(q) == 2 && nc.count(QStringLiteral("G149G249;")) == 2 && nc.count(QStringLiteral("G29;")) == 2);
            CHECK(nc.count(QStringLiteral("G104 X1.0;")) == 2 && nc.count(QStringLiteral("G105;")) == 2);
            // Kapalıyken hiçbiri yazılmaz
            t.bsa = false;
            t.corner = 0;
            nc = wire::post(wire::plan(two, t), t);
            for (const char *w : {"QAIC", "G149", "G249", "G29", "G104", "G105"}) CHECK(!nc.contains(QLatin1String(w)));
            t.bsa = true;
            t.aic.clear();
            t.own.clear();
            nc = wire::post(wire::plan(a, t), t);
            CHECK(!nc.contains(QStringLiteral("QAIC")) && !nc.contains(QStringLiteral("G149")));
        }
        // Ağızlı matris (Furkan'ın tezgahtaki 14X30DD programı): konik 7.1 TP36'da, tel kesilir, sonra dik 7.15
        {
            Polyline2D slot;
            slot.closed = true;
            const double r = 7.15;
            slot.pts.push_back(QPointF(-8, r));
            for (int side = 0; side < 2; ++side)
                for (int i = 0; i <= 48; ++i) {
                    const double q = M_PI / 2 - M_PI * i / 48 - side * M_PI;
                    slot.pts.push_back(QPointF((side ? -8 : 8) + r * std::cos(q), r * std::sin(q)));
                }
            Drawing2D dd;
            dd.items.push_back(slot);
            wire::Settings t = wire::defaults(wire::Machine::Sodick);
            t.sodickStyle = 1;
            t.axes = wire::Axes::Step;
            t.taperAngle = 1.5;
            t.partHeight = 40;
            t.landLen = 4;
            CHECK(wire::setStepPlanes(t));
            const QString nc = wire::post(wire::plan(dd, t, {}, nullptr, {{0, QPointF(0, 0)}}), t);
            QStringList l;
            for (const QString &x : nc.split(QStringLiteral(";\r\n"))) l << x.section(QLatin1Char(' '), 1);
            const auto after = [&](const QStringList &want) {  // satırlar bu sırayla geçer
                int at = -1;
                for (const QString &w : want) {
                    at = int(l.indexOf(w, at + 1));
                    if (at < 0) { std::fprintf(stderr, "HATA yok: %s\n%s\n", qPrintable(w), qPrintable(nc)); return false; }
                }
                return true;
            };
            CHECK(after({"G90", "T94", "G54", "TP36.0", "TN0.0", "T91", "T84", "C000", "G42 G52 H000", "G01 X0.0 Y7.1", "C001", "H001", "A1.5", "H000", "A0.0", "G40 G50 G01 X0.0 Y0.0", "T85",
                         "T90", "T91", "T84", "C000", "G42 H000", "G01 X0.0 Y7.15", "C001", "H001", "H000", "G40 G01 X0.0 Y0.0", "T85", "T90", "M02"}));
            CHECK(nc.count(QStringLiteral("G54")) == 1 && nc::read(nc, nc::Dialect::Wire).issues.empty());
            // Tıklanarak seçilen kesim (tür + giriş yeri) genel ayarla kesilenle aynı kod; genel tür ne olursa olsun
            {
                wire::Settings c = t;
                c.kind = wire::CutKind::Punch;
                c.axes = wire::Axes::Two;
                c.taperAngle = 0;
                c.roles[0] = {wire::CutKind::Die, wire::Axes::Step, 1.5};
                c.entries[0] = QPointF(0, 7.15);
                CHECK(wire::post(wire::plan(dd, c, {}, nullptr, {{0, QPointF(0, 0)}}), c) == nc);
                c.entries[0] = QPointF(3, 7.15);
                const auto ec = wire::plan(dd, c, {}, nullptr, {{0, QPointF(3, 1)}});
                CHECK(ec.size() == 2 && QLineF(ec[1].entry, QPointF(3, 7.15)).length() < 1e-6 && std::fabs(wire::cutLength({ec[1]}) - wire::cutLength({wire::plan(dd, t)[1]})) < 1e-3);
            }
            // STEP'ten gelen tam yaylarla kod fotoğraftakiyle satır satır aynı
            Polyline2D ex = slot;
            ex.exact = {{false, false, QPointF(8, r), {}}, {true, true, QPointF(8, -r), QPointF(8, 0)}, {false, false, QPointF(-8, -r), {}}, {true, true, QPointF(-8, r), QPointF(-8, 0)}};
            dd.items = {ex};
            QStringList want{"G01 X0.0 Y7.1", "C001", "H001", "A1.5", "G01 X8.0 Y7.1", "G02 X8.0 Y-7.1 I0.0 J-7.1", "G01 X-8.0 Y-7.1", "G02 X-8.0 Y7.1 I0.0 J7.1", "G01 X0.0 Y7.1", "H000", "A0.0", "G40 G50 G01 X0.0 Y0.0",
                             "G01 X0.0 Y7.15", "G01 X8.0 Y7.15", "G02 X8.0 Y-7.15 I0.0 J-7.15", "G01 X-8.0 Y-7.15", "G02 X-8.0 Y7.15 I0.0 J7.15", "G01 X0.0 Y7.15"};
            l.clear();
            const QString en = wire::post(wire::plan(dd, t, {}, nullptr, {{0, QPointF(0, 0)}}), t);
            for (const QString &x : en.split(QStringLiteral(";\r\n"))) l << x.section(QLatin1Char(' '), 1);
            if (!after(want)) std::fprintf(stderr, "%s\n", qPrintable(en));
            CHECK(after(want));
            // Köşeli tam kontur: iki doğrunun köşesi yeniden kesişir
            Polyline2D sq;
            sq.closed = true;
            sq.pts = {{-5, -5}, {5, -5}, {5, 5}, {-5, 5}, {-5, -5}};
            sq.exact = {{false, false, {5, -5}, {}}, {false, false, {5, 5}, {}}, {false, false, {-5, 5}, {}}, {false, false, {-5, -5}, {}}};
            dd.items = {sq};
            const auto sc = wire::plan(dd, t);
            CHECK(sc.size() == 2 && std::fabs(wire::cutLength({sc[0]}) - 39.6) < 1e-6 && std::fabs(wire::cutLength({sc[1]}) - 40) < 1e-6);
            dd.items = {slot};
            // Her göz ve paso için FIG satırı, gerçek kesim sırasıyla
            {
                wire::Settings f = wire::defaults(wire::Machine::Sodick);
                f.figNotes = true;
                f.sequence = wire::Sequence::Phases;
                f.skims = {{}, {}};
                Drawing2D four;
                for (int k = 0; k < 4; ++k) {
                    Polyline2D q = slot;
                    for (QPointF &x : q.pts) x += QPointF(50 * k, 0);
                    four.items.push_back(q);
                }
                f.order = 1;
                QStringList figs;
                for (const QString &x : wire::post(wire::plan(four, f), f).split(QStringLiteral(";\r\n")))
                    if (x.contains(QStringLiteral("FIG-"))) figs << x.section(QStringLiteral("FIG-"), 1).section(QLatin1Char(' '), 0, 2);
                CHECK(figs == QStringList({"1  1ST", "2  1ST", "3  1ST", "4  1ST", "1  2ND", "1  3RD", "2  2ND", "2  3RD", "3  2ND", "3  3RD", "4  2ND", "4  3RD"}));
                if (figs.size() != 12) std::fprintf(stderr, "%s\n", qPrintable(figs.join('|')));
                t.figNotes = true;
                const QString two = wire::post(wire::plan(dd, t), t);
                CHECK(two.contains(QStringLiteral("( FIG-1  1ST ALL CIRCUMFERENCE);")) && two.contains(QStringLiteral("( FIG-2  1ST ALL CIRCUMFERENCE);")) && two.count(QStringLiteral("FIG-")) == 2);
                t.figNotes = false;
            }
            t.g54 = false;
            CHECK(!wire::post(wire::plan(dd, t), t).contains(QStringLiteral("G54")));
        }
        // İki pasolu, paylı, BSA'lı erkek: tezgahtaki TRMN1 programı
        {
            struct Move { int kind; double x, y, i, j; };  // 0 G01, 1 G02, 2 G03
            const std::vector<std::pair<double, std::vector<Move>>> figs = {
                {0, {{0, -4, -3.69, 0, 0}, {1, -8.2303, -5.4945, -2.5, 0}, {0, -32.2654, 17.5529, 0, 0}, {2, -32.4043, 17.6086, -0.1384, -0.1444}, {0, -35.8822, 17.6013, 0, 0}, {1, -36.0613, 18.1213, 0.0239, 0.299}, {0, -34.4755, 19.355, 0, 0}, {2, -34.4599, 19.6572, -0.1228, 0.1579}, {0, -51.3549, 35.8579, 0, 0}, {2, -51.701, 35.997, -0.3461, -0.3609}, {0, -76.5, 35.997, 0, 0}, {1, -79, 38.497, 0, 2.5}, {0, -79, 41.497, 0, 0}, {1, -76.5, 43.997, 2.5, 0}, {0, -6.5, 43.997, 0, 0}, {1, -4, 41.497, 0, -2.5}}},
            };
            Drawing2D d;
            for (const auto &f : figs) {
                Polyline2D p;
                p.closed = true;
                QPointF at(f.first - 4, 0);
                p.pts.push_back(at);
                std::vector<Move> path = f.second;
                path.push_back({0, -4, 0, 0, 0});
                for (const Move &m : path) {
                    PathSeg2D q;
                    q.arc = m.kind > 0;
                    q.cw = m.kind == 1;
                    q.end = QPointF(f.first + m.x, m.y);
                    q.center = at + QPointF(m.i, m.j);
                    if (q.arc) {
                        const QPointF a = at - q.center, b = q.end - q.center;
                        double t = std::atan2(a.x() * b.y() - a.y() * b.x(), a.x() * b.x() + a.y() * b.y());
                        if (q.cw && t > 0) t -= 2 * M_PI;
                        if (!q.cw && t < 0) t += 2 * M_PI;
                        for (int k = 1; k < 40; ++k) {
                            const double g = t * k / 40, c = std::cos(g), s = std::sin(g);
                            p.pts.push_back(q.center + QPointF(a.x() * c - a.y() * s, a.x() * s + a.y() * c));
                        }
                    }
                    if (&m != &path.back()) p.pts.push_back(q.end);
                    p.exact.push_back(q);
                    at = q.end;
                }
                d.items.push_back(p);
            }
            wire::Settings e = wire::defaults(wire::Machine::Sodick);
            e.kind = wire::CutKind::Punch;
            e.cw = false;
            e.sodickStyle = 1;
            e.figNotes = e.tabs = e.bsa = true;
            e.tabLen = 35;
            e.aic = QStringLiteral("0.1250,005.0,0.1700,0.0600,024.0,0007,0025,15,035");
            e.skims = {wire::Pass{e.condCut, 1232, 4.0, 0.143}};
            for (bool cw : {true, false}) {
                e.cw = cw;
                const QString nc = wire::post(wire::plan(d, e, {}, nullptr, {{0, QPointF(0, 0)}}), e);
                const int a = nc.indexOf(QStringLiteral("( FIG-1  1ST REMAINS);")), b = nc.indexOf(QStringLiteral("( FIG-1  2ND RECIPROCATE);")), c = nc.indexOf(QStringLiteral("( FIG-1  CUT);"));
                CHECK(a > 0 && b > a && c > b && nc.count(QStringLiteral("FIG-")) == 3);
                const QString p1 = nc.mid(a, b - a), p2 = nc.mid(b, c - b), p3 = nc.mid(c);
                CHECK(p1.contains(QStringLiteral("G29;")) && p1.indexOf(QStringLiteral("G149G249;")) > p1.indexOf(QStringLiteral("T85;")));
                CHECK(!p2.contains(QStringLiteral("QAIC")) && !p2.contains(QStringLiteral("G29;")) && !p2.contains(QStringLiteral("T84")) && !p2.contains(QStringLiteral("T85")) && !p2.contains(QStringLiteral("G149")));
                CHECK(p1.contains(QStringLiteral("G42 ")) != p2.contains(QStringLiteral("G42 ")) && p2.contains(QStringLiteral("G40 G01 X0.0 Y0.0;")));
                CHECK(p3.contains(QStringLiteral("QAIC")) && p3.contains(QStringLiteral("G29;")) && p3.contains(QStringLiteral("H003;")) && p3.count(QStringLiteral("G149G249;")) == 1 && p3.count(QStringLiteral("M00")) == 2);
                CHECK(!p3.contains(QStringLiteral("T91")) && nc.count(QStringLiteral("T90")) == 1);  // bağ aynı telle kesilir
                CHECK(nc::read(nc, nc::Dialect::Wire).issues.empty());
                if (qEnvironmentVariableIsSet("FURCAM_PRINT_TRMN")) printf("%s\n", qPrintable(nc));
            }
        }
        // Paylı kesim: tezgahtaki ERDKLP programının ilk iki gözü. Önce paylı, sonra bütün paylar ters yönde
        {
        struct Move { int kind; double x, y, i, j; };  // 0 G01, 1 G02, 2 G03
        const std::vector<std::pair<double, std::vector<Move>>> figs = {
{0, {{0, -4, 3.75, 0, 0}, {1, -2, 5.75, 2, 0}, {0, 0.7127, 5.75, 0, 0}, {1, 1.0116, 5.4754, 0, -0.3}, {2, 7.4884, 5.4754, 3.2384, 0.2746}, {1, 7.7873, 5.75, 0.2989, -0.0254}, {0, 10.5, 5.75, 0, 0}, {1, 12.5, 3.75, 0, -2}, {0, 12.5, -3.75, 0, 0}, {1, 10.5, -5.75, -2, 0}, {0, 7.7873, -5.75, 0, 0}, {1, 7.4884, -5.4754, 0, 0.3}, {2, 1.0116, -5.4754, -3.2384, -0.2746}, {1, 0.7127, -5.75, -0.2989, 0.0254}, {0, -2, -5.75, 0, 0}, {1, -4, -3.75, 0, 2}}},
{26.5, {{0, -4, 4.75, 0, 0}, {1, -2, 6.75, 2, 0}, {0, 0.7099, 6.75, 0, 0}, {1, 1.0092, 6.4698, 0, -0.3}, {2, 9.4908, 6.4698, 4.2408, 0.2802}, {1, 9.7901, 6.75, 0.2993, -0.0198}, {0, 12.5, 6.75, 0, 0}, {1, 14.5, 4.75, 0, -2}, {0, 14.5, -4.75, 0, 0}, {1, 12.5, -6.75, -2, 0}, {0, 9.7901, -6.75, 0, 0}, {1, 9.4908, -6.4698, 0, 0.3}, {2, 1.0092, -6.4698, -4.2408, -0.2802}, {1, 0.7099, -6.75, -0.2993, 0.0198}, {0, -2, -6.75, 0, 0}, {1, -4, -4.75, 0, 2}}},
        };
        Drawing2D d;
        for (const auto &f : figs) {
            Polyline2D p;
            p.closed = true;
            QPointF at(f.first - 4, 0);
            p.pts.push_back(at);
            std::vector<Move> path = f.second;
            path.push_back({0, -4, 0, 0, 0});
            for (const Move &m : path) {
                PathSeg2D q;
                q.arc = m.kind > 0;
                q.cw = m.kind == 1;
                q.end = QPointF(f.first + m.x, m.y);
                q.center = at + QPointF(m.i, m.j);
                if (q.arc) {
                    const QPointF a = at - q.center, b = q.end - q.center;
                    double t = std::atan2(a.x() * b.y() - a.y() * b.x(), a.x() * b.x() + a.y() * b.y());
                    if (q.cw && t > 0) t -= 2 * M_PI;
                    if (!q.cw && t < 0) t += 2 * M_PI;
                    for (int k = 1; k < 40; ++k) {
                        const double g = t * k / 40, c = std::cos(g), s = std::sin(g);
                        p.pts.push_back(q.center + QPointF(a.x() * c - a.y() * s, a.x() * s + a.y() * c));
                    }
                }
                if (&m != &path.back()) p.pts.push_back(q.end);
                p.exact.push_back(q);
                at = q.end;
            }
            d.items.push_back(p);
        }
            wire::Settings e = wire::defaults(wire::Machine::Sodick);
            e.sodickStyle = 1;
            e.figNotes = e.tabs = true;
            e.tabLen = 1;
            e.tp = 36;
            const std::map<int, QPointF> holes{{0, QPointF(0, 0)}, {1, QPointF(26.5, 0)}};
            const std::vector<wire::Cut> ec = wire::plan(d, e, {}, nullptr, holes);
            CHECK(QLineF(ec[0].entry, QPointF(-4, 0)).length() < 1e-9);  // yay 3.90, düz kenar 4.00 uzakta: düz kenar
            CHECK(ec.size() == 2 && wire::canTab(ec[0]) && wire::canTab(ec[1]));
            const QString nc = wire::post(ec, e);
            const int r1 = nc.indexOf(QStringLiteral("( FIG-1  1ST REMAINS);")), r2 = nc.indexOf(QStringLiteral("( FIG-2  1ST REMAINS);"));
            const int c1 = nc.indexOf(QStringLiteral("( FIG-1  CUT);")), c2 = nc.indexOf(QStringLiteral("( FIG-2  CUT);"));
            CHECK(r1 > 0 && r2 > r1 && c1 > r2 && c2 > c1 && nc.count(QStringLiteral("FIG-")) == 4 && !nc.contains(QStringLiteral("CIRCUMFERENCE")));
            CHECK(!nc.left(c1).contains(QStringLiteral("M00")) && nc.count(QStringLiteral("M00")) == 4);  // her bağda kesmeden önce ve kesince
            const QString rem = nc.mid(r2, c1 - r2), cut = nc.mid(c2);
            CHECK(rem.contains(QStringLiteral("G42 H000")) && rem.contains(QStringLiteral("G01 X22.5 Y-1.0;")));
            CHECK(rem.contains(QStringLiteral("G03 X35.9908 Y6.4698 I4.2408 J0.2802;")));
            CHECK(cut.indexOf(QStringLiteral("M00")) < cut.indexOf(QStringLiteral("T91")) && nc.lastIndexOf(QStringLiteral("T90"), c2) > nc.lastIndexOf(QStringLiteral("T85"), c2));
            CHECK(cut.contains(QStringLiteral("C001")) && !cut.contains(QStringLiteral("C000")) && cut.contains(QStringLiteral("G41 H000")));
            CHECK(cut.contains(QStringLiteral("G01 X22.5 Y0.0;")) && cut.contains(QStringLiteral("G01 X22.5 Y-1.5;")));
            // Düşürmenin kendi H satırı: varsayılan kaba ofseti, elle 0 yazılabilir
            const auto hOf = [](const QString &nc, const char *h) { return nc.section(QStringLiteral("\r\n%1 ").arg(h), 1, 1).section(QLatin1Char('('), 0, 0).section(QLatin1Char('='), 1).simplified().remove(QLatin1Char(' ')).toDouble(); };
            CHECK(cut.contains(QStringLiteral("H002")) && std::fabs(hOf(nc, "H002") - e.offCut) < 1e-9 && e.offCut > 0.05);
            e.dropOff = 0;
            CHECK(hOf(wire::post(ec, e), "H002") == 0 && std::fabs(hOf(wire::post(ec, e), "H001") - e.offCut) < 1e-9);
            e.dropOff = -1;
            e.stopForCore = false;
            CHECK(wire::post(wire::plan(d, e, {}, nullptr, holes), e).count(QStringLiteral("M00")) == 1);
        }
        // Veritabanını bilgisayarda bulma: kök sırası, alt klasör, büyük / küçük harf
        {
            QTemporaryDir dir;
            const QString a1 = dir.path() + "/a", b1 = dir.path() + "/b";
            QDir().mkpath(a1 + "/x/Data");
            QDir().mkpath(b1);
            const auto put = [](const QString &f, const char *t) { QFile o(f); CHECK(o.open(QIODevice::WriteOnly)); o.write(t); };
            put(b1 + "/SODICK.MDB", "x");
            put(a1 + "/sodick.mdb.txt", "x");
            CHECK(wiredb::find("Sodick.mdb", {a1, b1}) == b1 + "/SODICK.MDB");
            put(a1 + "/x/Data/Sodick.mdb", "x");
            CHECK(wiredb::find("Sodick.mdb", {a1, b1}) == a1 + "/x/Data/Sodick.mdb");
            CHECK(wiredb::find("Mitsubishi.mdb", {a1, b1, dir.path() + "/yok"}).isEmpty());
            CHECK(wiredb::find("Sodick.mdb", {a1}, [] { return true; }).isEmpty());
            put(a1 + "/eski.csv", "FURCAM-TEL-KOSUL;1\nseq;cond;ints\n");
            put(a1 + "/yeni.csv", "FURCAM-TEL-KOSUL;1\nseq;cond;ints;a_deg;reals;aic\n");
            CHECK(!wiredb::ready(a1 + "/eski.csv") && wiredb::ready(a1 + "/yeni.csv") && !wiredb::ready(a1 + "/yok.csv"));
        }
        // Tablodan: açı telafisi, hız ve EdgeCAM'in süresi (17.6 dk) aynı çıkar
        {
            QTemporaryFile f;
            CHECK(f.open());
            f.write("FURCAM-TEL-KOSUL;1\nseq;machine;tech;material;wire_type;wire_dia_mm;wire;thickness_mm;cuts;nozzle;cutchar;surface;ra;cut_no;offset_mm;h;e;feed_mm_min;cond;ints;a_deg;reals\n"
                    "1;X;T;Steel;1;0.25;B;15;1;4;Open;20 Ry;2.5;1;0.168;1;1;0;13.0 13.0 3215.0 0.0 440.0 27.0 8.0 78.0 0.0 0.0 0.0 25.0 160.0 115.0 63.0 0.0 0.0;3;0.002;4 4.2 5.2 31.0 8.5\n"
                    "1;X;T;Steel;1;0.25;B;15;1;4;Open;20 Ry;2.5;100;0.01;0;0;0;8.0 15.0 2215.0 0.0 270.0 50.0 8.0 80.0 0.0 0.0 0.0 25.0 160.0 80.0 40.0 0.0 0.0;3;0.002;4 99.9 99.9 999.0 99.9\n");
            f.close();
            const auto rec = wire::loadRecipes(f.fileName());
            CHECK(rec.size() == 1);
            wire::Settings t = wire::defaults(wire::Machine::Sodick);
            t.sodickStyle = 1;
            t.g54 = false;
            t.tp = 15;
            t.stopForCore = false;
            if (!rec.empty()) wire::applyRecipe(rec[0], t);
            CHECK(!rec.empty() && rec[0].full && rec[0].pass(100)->speed == 0 && t.tiltCut == 0.002);
            const QString nc = wire::post(wire::plan(a, t), t);
            CHECK(nc.contains(QStringLiteral("(ESTIMATED CYCLE TIME 17.6 MINS)")) && nc.contains(QStringLiteral("N14 A0.002;")) && nc.contains(QStringLiteral("013 013 3215 000 440 +027.0 8.0 0078 0 000 0000 025 160 115 063 0000 00;")));
        }
        // Kafa durumu EdgeCAM'deki özellik yazısından
        wire::Recipe r;
        const std::pair<const char *, int> heads[] = {{"Water3-33, Open-U", 1}, {"Water3, Open", 3}, {"Water3, Close", 0}, {"STD", 4}, {"ACU", 4}, {"Water3, Open-L", 2}, {"SPD, Open-D", 2}, {"STD_VL, Close", 0}, {"STD_VL, Open", 3}, {"Oil, Distanced", 3}, {"", 4}};
        for (const auto &[t, h] : heads) {
            r.cutChar = QString::fromLatin1(t);
            CHECK(r.head() == h);
        }
        r.cutChar = QStringLiteral("Water3-33, Open-U");
        CHECK(r.water() == QStringLiteral("Water3-33"));
        const auto js = wire::contourFromJson(wire::contourToJson(p));
        CHECK(js.tiltCut == p.tiltCut);
    }
    // Furkan'ın Mitsubishi FX30 örneği (121.NC): Ø10 delik, merkezden giriş
    {
        Drawing2D h;
        Polyline2D pl;
        pl.isCircle = true;
        pl.closed = true;
        pl.center = QPointF(213.27, 151.883);
        pl.diameter = 10;
        appendArc(pl.pts, pl.center, 5, 0, 6.283185307179586, true, 0.01);
        h.items.push_back(pl);
        wire::Settings m = wire::defaults(wire::Machine::MitsubishiFx);
        m.stopForCore = false;
        const QString fx = wire::post(wire::plan(h, m), m);
        const QString exp = QStringLiteral(
            "%\r\nL/\r\nH1=.165 \r\nN0001 G90 \r\nN0003 Z1=0. Z2=15. Z5=30. \r\nN0005 M20 \r\nN0007 M90 \r\n"
            "N0009 G92 X213.27 Y151.883 \r\nN0011 (2-axis mode)\r\nN0013 E1231 F2.5 \r\nN0015 M78 M78\r\nN0017 M80 M82 M84\r\n"
            "N0019 G41 G01 X218.27 Y151.883 H1 \r\nN0021 G03 X208.27 I-5. \r\nN0023 G03 X218.27 I5. \r\nN0025 M01 \r\n"
            "N0027 G40 G01 X217.77 \r\nN0029 M21 \r\nN0031 M91 \r\nN0033 G01 X213.27 F200. \r\n"
            "N0035 ( Bearbeitungszeit:  36.92 min     )\r\nN0037 M02\r\n%\r\n");
        CHECK(fx == exp);
        if (fx != exp) {
            const QStringList a = fx.split(QStringLiteral("\r\n")), b = exp.split(QStringLiteral("\r\n"));
            for (int i = 0; i < std::max(a.size(), b.size()); ++i)
                if (a.value(i) != b.value(i)) { qWarning("fx satir %d: '%s' != '%s'", i, qPrintable(a.value(i)), qPrintable(b.value(i))); break; }
        }
        CHECK(wire::numFx(0.165) == QStringLiteral(".165") && wire::numFx(-5) == QStringLiteral("-5.") && wire::numFx(-0.5) == QStringLiteral("-.5"));
    }
}

// Strateji Yöneticisi: kurallarla otomatik programlama
static void testStrategyRules() {
    using namespace strat;
    auto rect = [](double x0, double y0, double x1, double y1) {
        return std::vector<QPointF>{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    };
    auto hole = [](double x, double y, double d, double depth, bool through) {
        Feature f;
        f.type = Feature::Hole;
        f.center = {x, y};
        f.diameter = d;
        f.topZ = 0;
        f.bottomZ = -depth;
        f.through = through;
        for (int k = 0; k < 24; ++k) f.boundary.emplace_back(x + d / 2 * std::cos(k * 2 * M_PI / 24), y + d / 2 * std::sin(k * 2 * M_PI / 24));
        return f;
    };
    std::vector<Feature> feats;
    feats.push_back(hole(0, 0, 6.8, 25, false));   // M8 kılavuz deliği, derin: gagalı
    feats.push_back(hole(20, 0, 5.0, 10, true));
    feats.push_back(hole(30, 0, 5.0, 10, true));
    Feature pocket;
    pocket.type = Feature::Pocket;
    pocket.boundary = rect(50, 0, 90, 20);
    pocket.topZ = 0;
    pocket.bottomZ = -8;
    feats.push_back(pocket);
    Feature flat;
    flat.type = Feature::Flat;
    flat.boundary = rect(-10, -10, 100, 30);
    feats.push_back(flat);

    CHECK(std::abs(inscribedDiameter(pocket.boundary) - 20.0) < 0.05);
    double pitch = 0;
    CHECK(tapForDrill(6.8, &pitch) == 8 && std::abs(pitch - 1.25) < 1e-9);
    CHECK(tapForDrill(6.0) == 0);

    ToolLibrary lib;
    auto tool = [&](int n, ToolType t, double d) {
        Tool x;
        x.number = n;
        x.type = t;
        x.diameter = d;
        x.pointAngle = t == ToolType::CenterDrill ? 90 : 118;
        x.stickout = 40;
        lib.tools.push_back(x);
    };
    tool(1, ToolType::CenterDrill, 6);
    tool(2, ToolType::Drill, 6.8);
    tool(3, ToolType::Drill, 5.0);
    tool(4, ToolType::FlatEndMill, 10);
    tool(5, ToolType::FlatEndMill, 6);
    tool(6, ToolType::Tap, 8);

    RuleSet rules = RuleSet::defaults();
    Plan p = planFeatures(feats, {}, lib, rules, 0, 0);
    // Cep kaba (Ø10) + bitirme (Ø6), punta (Ø6,8 ve Ø5 delikler ayrı derinlik), Ø6,8 gagalı, Ø5
    CHECK(p.ops.size() == 6);
    CHECK(p.missing.isEmpty());
    if (p.ops.size() == 6) {
        CHECK(p.ops[0].type == OpType::Pocket2D && p.ops[0].toolNumber == 4 && std::abs(p.ops[0].xyAllow - 0.3) < 1e-9);
        CHECK(p.ops[1].type == OpType::Pocket2D && p.ops[1].toolNumber == 5 && std::abs(p.ops[1].xyAllow) < 1e-9 && std::abs(p.ops[1].stepDown - 3) < 1e-9);
        CHECK(p.ops[2].toolNumber == 1 && p.ops[2].fixedDepth && p.ops[2].features.size() == 1 && std::abs(p.ops[2].depth - 3) < 1e-6);
        CHECK(p.ops[3].toolNumber == 1 && p.ops[3].features.size() == 2 && std::abs(p.ops[3].depth - 2.5) < 1e-6);
        CHECK(p.ops[4].toolNumber == 2 && p.ops[4].holeStrategy == 1 && p.ops[4].peck >= 1);
        CHECK(p.ops[5].toolNumber == 3 && p.ops[5].holeStrategy == 0 && p.ops[5].features.size() == 2);
        CHECK(p.ops[4].name == QStringLiteral("Delik Ø6.8 × 1") && p.ops[4].toolText.startsWith(QStringLiteral("T2  Ø6.8")));
    }
    // Kılavuz kuralı açılınca Ø6,8 delik M8 kılavuzla çekilir; Ø5 genel kurala düşer
    rules.holes[0].enabled = true;
    p = planFeatures(feats, {}, lib, rules, 0, 0);
    CHECK(std::any_of(p.ops.begin(), p.ops.end(), [](const PlannedOp &o) { return o.toolNumber == 6 && o.stage == 40 && o.features.size() == 1; }));
    // Seçim: yalnız Ø5 delikler; yüzey frezesi yok (kütük üstü = model üstü)
    p = planFeatures(feats, {1, 2}, lib, rules, 0, 0);
    CHECK(p.ops.size() == 2);
    // Büyük delik: helisel freze kuralı
    feats.push_back(hole(0, 50, 40, 10, true));
    p = planFeatures(feats, {5}, lib, rules, 0, 0);
    CHECK(p.ops.size() == 1 && p.ops[0].type == OpType::Pocket2D && p.ops[0].toolNumber == 4);  // Ø10 < Ø40/2: daire cep
    feats.back().diameter = 18;
    p = planFeatures(feats, {5}, lib, rules, 0, 0);
    CHECK(p.ops.size() == 2 && p.ops[1].holeStrategy == 4 && p.ops[1].toolNumber == 4);  // punta + Ø10 ile helisel
    feats.pop_back();
    // Kütük yüksek: önce yüzey frezeleme (alın frezesi yoksa en büyük parmak freze)
    p = planFeatures(feats, {1}, lib, rules, 2, 0);
    CHECK(!p.ops.empty() && p.ops.front().type == OpType::Facing && p.ops.front().toolNumber == 4);
    // Matkap yok -> helisel freze; freze de sığmıyorsa eksik takım
    lib.tools.erase(lib.tools.begin() + 2);  // Ø5 matkap
    p = planFeatures(feats, {1, 2}, lib, rules, 0, 0);
    CHECK(std::any_of(p.ops.begin(), p.ops.end(), [](const PlannedOp &o) { return o.holeStrategy == 4 && o.features.size() == 2; }) == false);
    CHECK(!p.missing.isEmpty());
    tool(7, ToolType::FlatEndMill, 3);
    p = planFeatures(feats, {1, 2}, lib, rules, 0, 0);
    CHECK(std::any_of(p.ops.begin(), p.ops.end(), [](const PlannedOp &o) { return o.holeStrategy == 4 && o.toolNumber == 7 && o.features.size() == 2; }));
    // JSON gidiş-dönüş
    RuleSet back;
    CHECK(back.fromJson(rules.toJson()));
    CHECK(back.holes.size() == rules.holes.size() && back.mills.size() == rules.mills.size());
    CHECK(back.holes[0].enabled && back.holes[1].steps[1].diaMode == DiaMode::FeatureOffset && std::abs(back.holes[1].steps[1].value + 0.2) < 1e-9);
    CHECK(back.mills[4].steps[1].op == OpType::ZConstFinish);
    CHECK(!back.fromJson("{}"));
}

// İki ayrı işte aynı T9: her proje dosyası kendi takımını ve ayarını taşır, karışmaz
static void testToolsPerProject(const QString &dir) {
    for (const double dia : {10.0, 12.0}) {
        ProjectData d;
        Tool t;
        t.number = 9;
        t.diameter = dia;
        t.stickout = dia + 30;
        d.tools.tools = {t};
        CHECK(saveProject(QStringLiteral("%1/t9-%2.fcam").arg(dir).arg(dia), d));
        lathe::ProjectFile lf;
        lathe::Tool lt;
        lt.station = 9;
        lt.dia = dia;
        lathe::Job lj;
        lj.tools = {lt};
        lf.state = lj.toJson();
        CHECK(lathe::saveProjectFile(QStringLiteral("%1/t9-%2.tcam").arg(dir).arg(dia), lf));
    }
    for (const double dia : {10.0, 12.0, 10.0}) {
        ProjectData d;
        CHECK(loadProject(QStringLiteral("%1/t9-%2.fcam").arg(dir).arg(dia), d));
        const Tool *t = d.tools.find(9);
        CHECK(d.tools.tools.size() == 1 && t && std::abs(t->diameter - dia) < 1e-9 && std::abs(t->stickout - dia - 30) < 1e-9);
        lathe::ProjectFile lf;
        CHECK(lathe::loadProjectFile(QStringLiteral("%1/t9-%2.tcam").arg(dir).arg(dia), lf));
        lathe::Job lj;
        lj.fromJson(lf.state);
        const lathe::Tool *lt = lj.tool(9);
        CHECK(lj.tools.size() == 1 && lt && std::abs(lt->dia - dia) < 1e-9);
    }
}

// Tornada "yalnız seçilen Z aralığı": aralığın dışından talaş kalkmaz, parçaya dalınmaz, hızlı hareket malzemeye girmez
static double latheAreaZ(const lathe::Region &r, double zLo, double zHi) {
    // dilim dilim (0.05 mm) kesit alanı; delikli bölgeler tek-çift kuralıyla
    double a = 0;
    for (double z = zLo + 0.025; z < zHi; z += 0.05) {
        std::vector<double> xs;
        for (const auto &q : r)
            for (size_t i = 0; i < q.size(); ++i) {
                const QPointF u = q[i], v = q[(i + 1) % q.size()];
                if ((u.x() <= z) == (v.x() <= z)) continue;
                xs.push_back(u.y() + (v.y() - u.y()) * (z - u.x()) / (v.x() - u.x()));
            }
        std::sort(xs.begin(), xs.end());
        for (size_t i = 0; i + 1 < xs.size(); i += 2) a += 0.05 * (xs[i + 1] - xs[i]);
    }
    return a;
}

static void testLatheZRange() {
    using namespace lathe;
    using lathe::Operation;
    using lathe::Tool;
    using lathe::OpParams;
    using lathe::SimResult;
    const bool say = qEnvironmentVariableIsSet("FURCAM_TEST_ZRANGE_LOG");
    Poly bore{{0, 14}, {-100, 14}};
    auto baseJob = [&bore] {
        Job j;
        j.setup.axis = 2;
        const Mesh m = revolve(Poly{{0, 20}, {-60, 20}, {-60, 17}, {-66, 17}, {-66, 20}, {-80, 20}, {-80, 25}, {-100, 25}}, bore, 96);
        extractProfile(m, j.setup, j.profile);
        j.stock.diameter = 55; j.stock.length = 140; j.stock.faceAllow = 1; j.stock.grip = 25;
        j.tools = standardTools();
        for (Tool c : standardCatalog())
            if (c.kind == ToolKind::IDGroove) { c.station = 21; c.dia = 16; c.deriveHolder(); j.tools.push_back(c); break; }
        for (Tool &t : j.tools) if (t.kind == ToolKind::IDTurn || t.kind == ToolKind::IDGroove) t.dia = std::min(t.dia, 16.0);
        return j;
    };
    // pre: önceki işlemler (tam boy); k: denenen işlem
    auto run = [&](const char *name, std::vector<OpKind> pre, OpKind k, double z0, double z1, const std::function<void(Operation &, Job &)> &set = {}) {
        Job j = baseJob();
        for (OpKind q : pre) {
            Operation o = makeOperation(q, j);
            if (q == OpKind::Drill) { o.p.depth = 105; for (Tool &t : j.tools) if (t.station == o.p.station) t.dia = 20; }
            j.ops.push_back(o);
            compute(j.ops.back(), j, int(j.ops.size()) - 1);
        }
        Operation o = makeOperation(k, j);
        o.p.zRange = true; o.p.zrFrom = z0; o.p.zrTo = z1;
        if (set) set(o, j);
        const int i = int(j.ops.size());
        const Region before = i ? simulate(j, i - 1).remaining : stockRegion(j.stock);
        const QStringList w0 = i ? simulate(j, i - 1).warnings : QStringList();
        const double g0 = i ? simulate(j, i - 1).gougeArea : 0;
        j.ops.push_back(o);
        const bool ok = compute(j.ops.back(), j, i);
        const SimResult s = simulate(j);
        const double front = latheAreaZ(before, z0 + 0.02, 5) - latheAreaZ(s.remaining, z0 + 0.02, 5);
        const double back = latheAreaZ(before, -139, z1 - 0.02) - latheAreaZ(s.remaining, -139, z1 - 0.02);
        const double in = latheAreaZ(before, z1, z0) - latheAreaZ(s.remaining, z1, z0);
        if (say) {
            std::printf("%-22s ok %d in %.2f front %.3f back %.3f gouge %.3f moves %zu\n", name, ok, in, front, back, s.gougeArea - g0, j.ops.back().moves.size());
            for (const QString &w : j.ops.back().warnings) std::printf("      ! %s\n", w.toUtf8().constData());
            for (const QString &w : s.warnings) if (!w0.contains(w)) std::printf("      sim %s\n", w.toUtf8().constData());
            if (qEnvironmentVariable("FURCAM_TEST_ZRANGE_LOG") == QLatin1String(name)) {
                PostSettings ps;
                std::printf("%s\n", postFanuc(j, ps).toUtf8().constData());
            }
        }
        CHECK(ok);
        CHECK(in > 1.0);
        if (z0 < 0) CHECK(front < 0.06);
        CHECK(back < 0.06);
        CHECK(s.gougeArea - g0 < 0.05);
        for (const QString &w : s.warnings) CHECK(w0.contains(w));
        return j;
    };
    using K = OpKind;
    auto cyc = [](Operation &o, Job &) { o.p.useCycle = true; };
    auto sharp = [](Operation &o, Job &j) { for (Tool &t : j.tools) if (t.station == o.p.station) { t.applyIsoInsert(QStringLiteral("VNMG 160404")); t.kappa = 93; } };
    run("kaba-alindan", {}, K::RoughOD, 0, -20);
    run("kaba-orta-dolu", {}, K::RoughOD, -20, -40);
    run("kaba-orta-sivri", {}, K::RoughOD, -20, -45, sharp);
    run("finish-orta", {K::RoughOD}, K::FinishOD, -20, -40);
    run("finish-orta-sivri", {K::RoughOD}, K::FinishOD, -20, -40, sharp);
    run("finish-alindan", {K::RoughOD}, K::FinishOD, 0, -20);
    run("dalga", {}, K::WaveTurn, 0, -20);
    run("kaba-profil", {K::Face}, K::RoughProfile, 0, -20);
    run("duz-alindan", {}, K::StraightTurn, 0, -20, [](Operation &o, Job &) { o.p.straightDia = 45; });
    run("duz-orta-dolu", {}, K::StraightTurn, -20, -60, [&](Operation &o, Job &j) { o.p.straightDia = 50; sharp(o, j); });
    run("duz-pay", {}, K::StraightTurn, 0, -20, [](Operation &o, Job &) { o.p.straightDia = 45; o.p.allowZ = 0.5; });
    run("ic-kaba", {K::Drill}, K::RoughID, 0, -20);
    run("ic-kaba-orta", {K::Drill}, K::RoughID, -20, -60);
    run("ic-finish-orta", {K::Drill, K::RoughID}, K::FinishID, -20, -60);
    run("ic-dolu", {}, K::RoughID, 0, -20, [](Operation &o, Job &) { o.p.idFromSolid = true; });
    run("kanal-kismi", {K::RoughOD, K::FinishOD}, K::GrooveOD, -61, -65);
    run("delik", {}, K::Drill, 0, -20, [](Operation &o, Job &j) { o.p.depth = 105; for (Tool &t : j.tools) if (t.station == o.p.station) t.dia = 20; });
    run("alindan-orta", {}, K::RoughOD, -20, -60, [&](Operation &o, Job &j) { o.p.cutDir = 2; sharp(o, j); });
    run("finish-G42", {K::RoughOD}, K::FinishOD, 0, -20, [](Operation &o, Job &) { o.p.compMode = 1; });
    run("kanal-finish", {K::RoughOD, K::FinishOD, K::GrooveOD}, K::GrooveOD, -60, -66, [](Operation &o, Job &j) { j.ops.pop_back(); o.p.grooveFinishAllow = 0; });
    bore = {{0, 14}, {-40, 14}, {-40, 17}, {-48, 17}, {-48, 14}, {-100, 14}};
    run("ic-kanal", {K::Drill, K::RoughID, K::FinishID}, K::GrooveID, -40, -44);
    run("ic-kanal-orta", {K::Drill, K::RoughID, K::FinishID}, K::GrooveID, -41, -46);
    bore = {{0, 14}, {-100, 14}};
    // diş: NC'de G76 ve G32 yalnız aralığın sonuna kadar
    for (K k : {K::ThreadOD, K::ThreadID, K::ThreadProfile}) {
        Job j = baseJob();
        Operation o = makeOperation(k, j);
        o.p.threadDia = k == K::ThreadID ? 30 : 40; o.p.threadZ0 = 0; o.p.threadZ1 = -50;
        o.p.zRange = true; o.p.zrFrom = 0; o.p.zrTo = -20;
        j.ops.push_back(o);
        CHECK(compute(j.ops[0], j, 0));
        const QString nc = postFanuc(j, PostSettings());
        CHECK(nc.contains(QRegularExpression(k != K::ThreadProfile ? QStringLiteral("G76 X[0-9.]+ Z-20\\. ") : QStringLiteral("G32 X[0-9.]+ Z-20\\. "))));
        CHECK(!nc.contains(QStringLiteral("Z-50.")));
        j.ops[0].p.zrFrom = -20; j.ops[0].p.zrTo = -40;  // önü dolu: uyarı
        compute(j.ops[0], j, 0);
        CHECK(!j.ops[0].warnings.isEmpty());
    }
    // C ekseni alından freze: unsurun yalnız ilk 2 mm'si; unsur olduğu gibi kalır
    {
        Job j = baseJob();
        Operation o = makeOperation(K::CMillFace, j);
        for (const Tool &c : standardCatalog())
            if (c.endMill && c.kind == ToolKind::LiveAxial && std::abs(c.dia - 6) < 1e-6)
                for (Tool &t : j.tools) if (t.station == o.p.station) { const int st = t.station; t = c; t.station = st; }
        o.mill.type = 0;
        o.mill.zs = {0, -5};
        o.mill.remove = {{Poly{{-10, -6}, {10, -6}, {10, 6}, {-10, 6}}}};
        o.mill.keepOut = {{Poly{{-25, -25}, {25, -25}, {25, 25}, {-25, 25}}, Poly{{-10, -6}, {-10, 6}, {10, 6}, {10, -6}}}};
        for (auto [a, b] : {std::pair<double, double>{0, -2}, {-2, -5}}) {
            o.p.zRange = true; o.p.zrFrom = a; o.p.zrTo = b;
            CHECK(compute(o, j, 0));
            double lo = 1e9, hiCut = -1e9;
            for (const lathe::Move &m : o.moves) { lo = std::min(lo, m.z); if (m.type == lathe::Move::Feed) hiCut = std::max(hiCut, m.z); if (m.type == lathe::Move::Rapid) CHECK(m.z > 0.4); }
            CHECK(std::abs(lo - b) < 1e-6);
            CHECK(hiCut <= a + 1e-6);
            CHECK(o.mill.zs.size() == 2 && o.mill.zBottom() == -5);
        }
    }
    // iki yarım aralık: ikincisi birincinin bittiği yerden, önü açık
    for (bool cy : {false, true}) {
        Job j = baseJob();
        for (int n = 0; n < 2; ++n) {
            Operation o = makeOperation(K::RoughOD, j);
            o.p.zRange = true; o.p.useCycle = cy; o.p.zrFrom = -20.0 * n; o.p.zrTo = -20.0 * (n + 1);
            j.ops.push_back(o);
            CHECK(compute(j.ops.back(), j, n));
            CHECK(j.ops.back().warnings.isEmpty());
            if (say) for (const QString &w : j.ops.back().warnings) std::printf("ardisik %d ! %s\n", n, w.toUtf8().constData());
        }
        const SimResult s = simulate(j);
        // arada halka kalmaz: iki aralık tek seferde 0..-40 ile aynı malzemeyi bırakır
        Job one = baseJob();
        Operation w = makeOperation(K::RoughOD, one);
        w.p.zRange = true; w.p.zrTo = -40;
        one.ops.push_back(w);
        CHECK(compute(one.ops.back(), one, 0));
        const double d = latheAreaZ(s.remaining, -40, 0) - latheAreaZ(simulate(one).remaining, -40, 0);
        if (say) std::printf("ardisik fark %.3f\n", d);
        CHECK(std::abs(d) < 0.1);
        CHECK(s.warnings.isEmpty());
        CHECK(s.gougeArea < 0.05);
        const QString nc = postFanuc(j, PostSettings());
        CHECK(nc.contains(QStringLiteral("(YALNIZ Z-20. / Z-40. ARASI)")));
        CHECK(nc.count(QStringLiteral("G71 U")) == (cy ? 2 : 0));
        if (say) std::printf("ardisik cevrim %d\n%s\n", cy, nc.toUtf8().constData());
    }
    // kapalıyken yol eskisiyle aynı, kayıt gidiş-dönüş
    {
        Job j = baseJob();
        Operation a = makeOperation(K::RoughOD, j), b = a;
        b.p.zrFrom = -30; b.p.zrTo = -35;
        compute(a, j, 0); compute(b, j, 0);
        CHECK(a.moves.size() == b.moves.size());
        b.p.zRange = true;
        OpParams q;
        q.fromJson(b.p.toJson());
        CHECK(q.zRange && std::abs(q.zrFrom + 30) < 1e-9 && std::abs(q.zrTo + 35) < 1e-9);
        // diş: aralıktan başlayan diş, tam boy dişle aynı adımda tutar
        q.threadZ0 = 0; q.threadZ1 = -50; q.pitch = 1.5;
        OpParams full = q; full.zRange = false;
        const double d = (full.threadStartZ() - q.threadStartZ()) / 1.5;
        CHECK(std::abs(d - std::round(d)) < 1e-9);
        CHECK(q.threadStartZ() >= -30 + 4.5 - 1e-9 && std::abs(q.threadEndZ() + 35) < 1e-9);
        (void)cyc;
    }
}

// Saklanan kesme değerleri ve işlem şablonları
static void testOpMemory(const QString &dir) {
    const QByteArray old = qgetenv("FURCAM_DATA_DIR");
    qputenv("FURCAM_DATA_DIR", dir.toUtf8());
    opmem::reload();
    CHECK(opmem::cuts().empty());
    Tool t;
    t.number = 4;
    t.name = QStringLiteral("D10");
    t.diameter = 10;
    Operation op;
    op.type = OpType::Pocket2D;
    op.p.toolNumber = 4;
    op.p.rpm = 4000;
    op.p.feed = 900;
    op.p.plungeFeed = 200;
    opmem::rememberCut(opmem::millCut(op, t, MaterialGroup::Aluminium));
    op.p.feed = 1000;
    opmem::rememberCut(opmem::millCut(op, t, MaterialGroup::Aluminium));  // üzerine yazar
    opmem::reload();
    CHECK(opmem::cuts().size() == 1);
    bool mine = false;
    Tool moved = t;
    moved.number = 9;  // T numarası değişse de aynı takım
    CuttingData c = opmem::suggest(moved, MaterialGroup::Aluminium, 12000, OpType::Pocket2D, &mine);
    CHECK(mine && c.rpm == 4000 && c.feed == 1000 && c.plungeFeed == 200);
    c = opmem::suggest(t, MaterialGroup::Aluminium, 2000, OpType::Pocket2D, &mine);
    CHECK(mine && c.rpm == 2000 && c.feed == 500);  // devir sınırında diş başı ilerleme aynı
    opmem::suggest(t, MaterialGroup::Aluminium, 12000, OpType::Contour2D, &mine);
    CHECK(!mine);
    Tool d12 = t;
    d12.number = 6;
    d12.diameter = 12;
    opmem::suggest(d12, MaterialGroup::Aluminium, 12000, OpType::Pocket2D, &mine);
    CHECK(!mine);

    // Şablon: unsurlar türüne / çapına, derinlikler parçaya göre
    auto hole = [](double d, double top, double bottom) {
        Feature f;
        f.type = Feature::Hole;
        f.diameter = d;
        f.topZ = top;
        f.bottomZ = bottom;
        return f;
    };
    Feature pocket;
    pocket.type = Feature::Pocket;
    Bounds m1, s1, m2, s2;
    m1.expand({0, 0, 0}); m1.expand({100, 80, 30});
    s1.expand({-2, -2, 0}); s1.expand({102, 82, 31});
    m2.expand({0, 0, 0}); m2.expand({200, 80, 20});
    s2.expand({-2, -2, 0}); s2.expand({202, 82, 23});
    Operation drill, face, cont, thru;
    drill.type = OpType::Drilling;
    drill.p.toolNumber = 4;
    drill.p.features = {1};
    drill.p.topZ = 30; drill.p.bottomZ = 5;
    face.type = OpType::Facing;
    face.p.toolNumber = 5;
    face.p.topZ = 31; face.p.bottomZ = 30;
    cont.type = OpType::Contour2D;
    cont.p.toolNumber = 4;
    cont.p.geometry = {0};
    cont.p.topZ = 30; cont.p.bottomZ = 2;
    thru.type = OpType::Contour2D;
    thru.p.toolNumber = 4;
    thru.p.topZ = 30; thru.p.bottomZ = -1;
    thru.p.xfMode = 2; thru.p.xfCx = 50; thru.p.xfCy = 40;
    ToolLibrary lib;
    Tool t5 = t;
    t5.number = 5;
    t5.name = QStringLiteral("D50");
    lib.tools = {t, t5, d12};
    const std::vector<Feature> f1 = {pocket, hole(8.5, 30, 0), hole(12, 30, 0)}, f2 = {hole(12, 20, 0), hole(8.52, 20, 0), pocket, hole(8.5, 20, 0)};
    const QJsonObject tpl = opmem::millTemplate(QStringLiteral("deneme"), {&drill, &face, &cont, &thru}, lib, f1, m1, s1, MaterialGroup::Copper);
    CHECK(opmem::saveTemplate(tpl) && opmem::saveTemplate(tpl));
    CHECK(opmem::templates(QStringLiteral("freze")).size() == 1 && opmem::templates(QStringLiteral("torna")).empty());
    CHECK(opmem::millTools(tpl).size() == 2 && opmem::sameTool(opmem::millTools(tpl)[0], moved));
    const std::vector<opmem::MillRow> rows = opmem::planMill(opmem::templates(QStringLiteral("freze"))[0], f2, m2, s2);
    CHECK(rows.size() == 4);
    if (rows.size() == 4) {
        CHECK(rows[0].ok && rows[0].op.p.features == std::vector<int>({1, 3}));
        CHECK(rows[1].ok && std::abs(rows[1].op.p.topZ - 23) < 1e-6 && std::abs(rows[1].op.p.bottomZ - 20) < 1e-6);
        CHECK(!rows[2].ok && rows[2].op.p.geometry.empty() && rows[2].op.p.bottomZ == 0 && !rows[2].note.isEmpty());  // 28 mm derinlik 20 mm parçada durur
        CHECK(rows[3].ok && std::abs(rows[3].op.p.bottomZ + 1) < 1e-6 && std::abs(rows[3].op.p.xfCx - 100) < 1e-6);
    }
    const auto none = opmem::planMill(tpl, {pocket}, m2, s2);
    CHECK(!none[0].ok && none[0].op.p.features.empty());
    opmem::removeTemplate(QStringLiteral("freze"), QStringLiteral("deneme"));
    CHECK(opmem::templates(QStringLiteral("freze")).empty());

    // Torna: kesme hızı saklanır, devir çapa göre; aynı çapta yazılan devir aynen
    lathe::Job job;
    job.stock.diameter = 50;
    lathe::Tool lt;
    lt.station = 3;
    lt.name = QStringLiteral("CNMG");
    job.tools = {lt};
    lathe::Operation lo;
    lo.kind = lathe::OpKind::RoughOD;
    lo.p.station = 3;
    lo.p.rpm = 1234;
    lo.p.feed = 0.31;
    lo.p.doc = 1.7;
    opmem::rememberCut(opmem::latheCut(lo, lt, job));
    lathe::Operation ln;
    ln.kind = lathe::OpKind::RoughOD;
    ln.p.station = 3;
    CHECK(opmem::applyCut(ln, job) && ln.p.rpm == 1234 && ln.p.feed == 0.31 && ln.p.doc == 1.7);
    job.stock.diameter = 100;
    CHECK(opmem::applyCut(ln, job) && std::abs(ln.p.rpm - 617) <= 5);
    ln.kind = lathe::OpKind::FinishOD;
    CHECK(!opmem::applyCut(ln, job));
    if (old.isEmpty()) qunsetenv("FURCAM_DATA_DIR");
    else qputenv("FURCAM_DATA_DIR", old);
    opmem::reload();
}

// STEP'ten tel profili: tam ölçülü yay ve daireler, yön bulma, konik ve kademeli delik
void testWireStep() {
#ifdef FURCAM_HAVE_OCCT
    using namespace wire;
    const auto cyl = [](double x, double y, double z, double r, double h) { return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x, y, z), gp_Dir(0, 0, 1)), r, h).Shape(); };
    TopoDS_Shape part = BRepPrimAPI_MakeBox(gp_Pnt(0, 0, 0), 80, 50, 30).Shape();
    // Yuvarlak uçlu kanal: R5, merkezler arası 20
    part = BRepAlgoAPI_Cut(part, BRepPrimAPI_MakeBox(gp_Pnt(15, 10, -1), 20, 10, 40).Shape()).Shape();
    part = BRepAlgoAPI_Cut(part, cyl(15, 15, -1, 5, 40)).Shape();
    part = BRepAlgoAPI_Cut(part, cyl(35, 15, -1, 5, 40)).Shape();
    part = BRepAlgoAPI_Cut(part, cyl(60.123, 12.457, -1, 4.0085, 40)).Shape();          // Ø8.017
    part = BRepAlgoAPI_Cut(part, cyl(60, 35, -1, 3, 40)).Shape();                       // kademeli Ø6 / Ø11
    part = BRepAlgoAPI_Cut(part, cyl(60, 35, 20, 5.5, 20)).Shape();
    part = BRepAlgoAPI_Cut(part, cyl(12, 38, 20, 2.5, 20)).Shape();                     // kör delik
    part = BRepAlgoAPI_Cut(part, BRepPrimAPI_MakeCone(gp_Ax2(gp_Pnt(35, 36, 0), gp_Dir(0, 0, 1)), 6, 5, 30).Shape()).Shape();  // konik
    QTemporaryDir tmp;
    for (int turned = 0; turned < 2; ++turned) {
        TopoDS_Shape shape = part;
        if (turned) {
            gp_Trsf t;
            t.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 1, 0)), 3.14159265358979 / 2);
            shape = BRepBuilderAPI_Transform(part, t, Standard_True).Shape();
        }
        STEPControl_Writer w;
        w.Transfer(shape, STEPControl_AsIs);
        const QString file = tmp.filePath(QStringLiteral("tel%1.step").arg(turned));
        CHECK(w.Write(file.toUtf8().constData()) == IFSelect_RetDone);
        Drawing2D d;
        double h = 0;
        QStringList notes;
        QString err;
        CHECK(drawingFromCad(file, d, &h, &notes, &err));
        CHECK(std::abs(h - 30) < 1e-3 && d.items.size() == 5 && notes.size() == 2 + turned);
        if (d.items.size() != 5) {
            printf("STEP tel: %d kontur, h %f, %s %s\n", int(d.items.size()), h, qPrintable(notes.join('|')), qPrintable(err));
            continue;
        }
        int circles = 0, tapered = 0, slotCount = 0;
        for (const Polyline2D &p : d.items) {
            if (p.isCircle) {
                ++circles;
                CHECK(std::abs(p.diameter - 8.017) < 1e-5 || std::abs(p.diameter - 6) < 1e-5);
                if (!turned && p.diameter > 7) CHECK(QLineF(p.center, QPointF(60.123, 12.457)).length() < 1e-5);
            }
            if (!p.upper.empty()) {
                ++tapered;
                CHECK(std::abs(std::abs(p.signedArea()) - 3.14159265 * (turned ? 25 : 36)) < 0.2 || std::abs(std::abs(p.signedArea()) - 3.14159265 * (turned ? 36 : 25)) < 0.2);
            }
            if (p.exact.size() == 4 && std::count_if(p.exact.begin(), p.exact.end(), [](const PathSeg2D &s) { return s.arc; }) == 2) {
                ++slotCount;
                for (const PathSeg2D &s : p.exact)
                    if (s.arc) CHECK(std::abs(QLineF(s.end, s.center).length() - 5) < 1e-6);
            }
        }
        CHECK(circles == 2 && tapered == 1 && slotCount == 1);
        // Yol: tam ölçü, her iki yönde kapalı; proje dosyasından aynen döner
        const Drawing2D back = drawingFromJson(drawingToJson(d));
        for (bool cw : {true, false}) {
            Settings s = defaults(Machine::Sodick);
            s.cw = cw;
            const std::vector<Cut> cuts = plan(d, s);
            CHECK(cuts.size() == 5 && post(cuts, s) == post(plan(back, s), s));
            for (const Cut &c : cuts) {
                const Polyline2D &p = d.items[size_t(c.item)];
                CHECK(QLineF(c.segs.back().end, c.entry).length() < 1e-9);
                if (p.exact.size() == 4 && std::abs(p.signedArea()) < 1000) {
                    CHECK(std::abs(pathLength(c.entry, c.segs) - (40 + 10 * 3.14159265358979)) < 1e-5);
                    for (const Seg &g : c.segs) CHECK(!g.arc || g.cw == cw);
                }
                if (std::abs(p.signedArea()) > 3000) CHECK(std::abs(pathLength(c.entry, c.segs) - 260) < 1e-5 && c.segs.size() == 5);
            }
            s.tabs = true;
            CHECK(schedule(plan(d, s), s).day == 5);
        }
    }
    // Karmaşık 3B duvar: altta R1.5 köşeli, üstte R2.5 köşeli ve 6 derece burulmuş şekil; yan yüzler düz çizgili (ruled)
    {
        const auto wire4 = [](double z, double w, double h, double r, double turnBy) {
            BRepBuilderAPI_MakeWire mk;
            const auto P = [&](double x, double y) {
                const double c = std::cos(turnBy), s = std::sin(turnBy);
                return gp_Pnt(x * c - y * s, x * s + y * c, z);
            };
            const double k = r * (1 - std::sqrt(0.5));
            const double sx[4] = {1, 1, -1, -1}, sy[4] = {-1, 1, 1, -1};
            for (int i = 0; i < 4; ++i) {  // köşe yayı, sonra kenar
                const double x = sx[i] * w, y = sy[i] * h, nx = sx[(i + 1) % 4] * w, ny = sy[(i + 1) % 4] * h;
                const bool up = i % 2 == 0;  // kenar Y boyunca
                const gp_Pnt a = up ? P(x - sx[i] * r, y) : P(x, y - sy[i] * r), b = up ? P(x, y - sy[i] * r) : P(x - sx[i] * r, y), m = P(x - sx[i] * k, y - sy[i] * k);
                mk.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(a, m, b).Value()).Edge());
                const gp_Pnt e = up ? P(nx, ny - sy[(i + 1) % 4] * r) : P(nx - sx[(i + 1) % 4] * r, ny);
                mk.Add(BRepBuilderAPI_MakeEdge(b, e).Edge());
            }
            return mk.Wire();
        };
        for (int kind = 0; kind < 2; ++kind) {  // 0: burulmuş, 1: her yerde 1.5 derece
            const double grow = 20 * std::tan(1.5 * M_PI / 180);
            BRepOffsetAPI_ThruSections loft(Standard_True, Standard_True);
            loft.AddWire(wire4(0, 9, 7, 1.5, 0));
            loft.AddWire(kind ? wire4(20, 9 + grow, 7 + grow, 1.5 + grow, 0) : wire4(20, 8, 6.5, 2.5, 6 * M_PI / 180));
            loft.Build();
            STEPControl_Writer w;
            w.Transfer(loft.Shape(), STEPControl_AsIs);
            const QString file = tmp.filePath(QStringLiteral("loft%1.step").arg(kind));
            CHECK(w.Write(file.toUtf8().constData()) == IFSelect_RetDone);
            Drawing2D d;
            double h = 0;
            QStringList notes;
            CHECK(drawingFromCad(file, d, &h, &notes, nullptr));
            CHECK(std::abs(h - 20) < 1e-3 && d.items.size() == 1 && d.items[0].paired && notes.isEmpty());
            if (d.items.size() != 1 || !d.items[0].paired) {
                std::fprintf(stderr, "loft %d: %d kontur, %s\n", kind, int(d.items.size()), qPrintable(notes.join('|')));
                continue;
            }
            const Drawing2D back = drawingFromJson(drawingToJson(d));
            Settings s = defaults(Machine::Sodick);
            s.sodickStyle = 1;
            s.kind = CutKind::Punch;
            s.axes = Axes::Xyuv;
            s.dualFormat = 1;
            s.tp = 20;
            s.tn = 0;
            s.partHeight = h;
            for (bool cw : {true, false}) {
                s.cw = cw;
                const std::vector<Cut> cuts = plan(d, s);
                CHECK(cuts.size() == 1 && cuts[0].xyuv() && cuts[0].lower.size() < 90 && post(cuts, s) == post(plan(back, s), s));
                // Tel boydan boya yüzün üstünde: her çift, çift arası dahil, modele uzaklığı
                double off = 0;
                for (size_t i = 1; i < cuts[0].lower.size(); ++i)
                    for (double t : {0.0, 0.5})
                        for (double z : {2.0, 10.0, 18.0}) {
                            const QPointF a = cuts[0].lower[i - 1] * (1 - t) + cuts[0].lower[i] * t, b = cuts[0].upper[i - 1] * (1 - t) + cuts[0].upper[i] * t, p = a + (b - a) * (z / 20);
                            BRepExtrema_DistShapeShape ds(BRepBuilderAPI_MakeVertex(gp_Pnt(p.x(), p.y(), z)).Vertex(), loft.Shape(), Extrema_ExtFlag_MIN);
                            if (ds.InnerSolution()) off = std::max(off, BRepExtrema_DistShapeShape(BRepBuilderAPI_MakeVertex(gp_Pnt(p.x(), p.y(), z)).Vertex(), TopExp_Explorer(loft.Shape(), TopAbs_SHELL).Current(), Extrema_ExtFlag_MIN).Value());
                            else off = std::max(off, ds.Value());
                        }
                if (off > 0.006) std::fprintf(stderr, "loft %d cw %d: tel yüzden %.4f mm ayrıldı\n", kind, cw, off);
                CHECK(off <= 0.006);
            }
            const QString nc = post(plan(d, s), s);
            if (qEnvironmentVariableIsSet("FURCAM_WIRE_DUMP")) std::fprintf(stderr, "%s\n", qPrintable(nc));
            CHECK(nc.contains(QRegularExpression(QStringLiteral("TP20.0;\r\n\\S+ TN0.0;"))) && nc.contains(QRegularExpression(QStringLiteral(" G74;\r\n\\S+ G4[12] H000;\r\n\\S+ G01 X\\S+ Y\\S+ U\\S+ V\\S+;\r\n\\S+ C001;\r\n\\S+ H001;"))));
            // EN66'nın sonu
            CHECK(nc.contains(QRegularExpression(QStringLiteral(" H000;\r\n\\S+ G01 X\\S+ Y\\S+ U0.0 V0.0;\r\n\\S+ G40;\r\n\\S+ G75;\r\n\\S+ G01 X\\S+ Y\\S+;\r\n\\S+ G01 X\\S+ Y\\S+;\r\n\\S+ T85;"))));
            CHECK(nc::read(nc, nc::Dialect::Wire).issues.empty());
            Settings back2 = s;  // TP ile TN ters girilse de X Y altta
            back2.tp = 0;
            back2.tn = 20;
            CHECK(post(plan(d, back2), back2) == nc);
            // Sabit açı: konik kesimde açı modelden, ölçü TP düzleminden
            const double a = uniformTaper(d.items[0], h);
            CHECK(kind ? std::abs(a + 1.5) < 0.01 : a == 0);
            s.axes = Axes::Taper;
            s.taperAngle = 1;
            notes.clear();
            const std::vector<Cut> tc = plan(d, s, {}, &notes);
            CHECK(tc.size() == 1 && notes.size() == 1 && std::abs(tc[0].taper - (kind ? a : 1)) < 1e-9);
            if (kind) CHECK(std::abs(tc[0].start.x() * 0 + cutLength(tc) - (4 * (9 + 7 - 3) + 2 * M_PI * (1.5 + grow))) < 0.02);
        }
    }

#endif
}

// v0.87: güvenli yazma, ayar yedeği, unsur eşleme
void testSafety(const QString &dir) {
    const QString f = dir + QStringLiteral("/güvenli.nc");
    QString err;
    CHECK(safefile::write(f, "G0 X1\n", &err) && err.isEmpty());
    CHECK(safefile::write(f, "G0 X2\n", &err));
    QFile in(f);
    CHECK(in.open(QIODevice::ReadOnly) && in.readAll() == "G0 X2\n");
    CHECK(!safefile::write(dir + QStringLiteral("/yok/a.nc"), "x", &err) && !err.isEmpty());

    const QByteArray old = qgetenv("FURCAM_DATA_DIR");
    const QString data = dir + QStringLiteral("/veri");
    QDir().mkpath(data);
    qputenv("FURCAM_DATA_DIR", data.toUtf8());
    {
        QSettings st(dir + QStringLiteral("/ayar.ini"), QSettings::IniFormat);
        st.setValue(QStringLiteral("post/tolerance"), 0.02);
        st.setValue(QStringLiteral("main/geometry"), QByteArray("yer"));
        CHECK(safefile::write(data + QStringLiteral("/takimlar.json"), R"({"tools":[1,2,3]})"));
        const QByteArray pack = backup::collect(st, QStringLiteral("0.87.0"));
        backup::Info info;
        CHECK(backup::inspect(pack, info, &err) && info.files == 1 && info.version == QStringLiteral("0.87.0") && info.settings == 1);
        CHECK(!backup::inspect("bozuk", info, &err) && !err.isEmpty());
        CHECK(!backup::inspect(pack.left(pack.size() / 2), info, &err));
        CHECK(backup::daily(st, QStringLiteral("0.87.0")) && backup::dailyList().size() == 1);
        st.setValue(QStringLiteral("post/tolerance"), 0.5);
        st.setValue(QStringLiteral("main/geometry"), QByteArray("başka"));
        CHECK(safefile::write(data + QStringLiteral("/takimlar.json"), "yarım"));
        CHECK(backup::latestFile(QStringLiteral("takimlar.json")).contains("tools"));
        CHECK(backup::restore(pack, st, &err));
        CHECK(near(st.value(QStringLiteral("post/tolerance")).toDouble(), 0.02) && st.value(QStringLiteral("main/geometry")).toByteArray() == QByteArray("başka"));
        QFile back(data + QStringLiteral("/takimlar.json"));
        CHECK(back.open(QIODevice::ReadOnly) && back.readAll().contains("tools"));
    }
    if (old.isEmpty()) qunsetenv("FURCAM_DATA_DIR");
    else qputenv("FURCAM_DATA_DIR", old);

    using revise::Link;
    const Mesh a = makeTestPart(TestPart::MoldPlate), b = makeRevisedMoldPlate();
    const FeatureSearchOptions o;
    const auto fa = filterFeatures(recognizeFeatures(a), o), fb = filterFeatures(recognizeFeatures(b), o);
    for (const Link &l : revise::match(fa, fa)) CHECK(l.state == Link::Same && l.from == l.to);
    const auto links = revise::match(fa, fb);
    const auto find = [&](Feature::Type t, double x, double y) {
        for (int i = 0; i < int(fa.size()); ++i)
            if (fa[size_t(i)].type == t && std::hypot(fa[size_t(i)].center.x() - x, fa[size_t(i)].center.y() - y) < 0.5) return i;
        return -1;
    };
    const int corner = find(Feature::Hole, 12, 12), gone = find(Feature::Hole, 12, 138), wide = find(Feature::Hole, 160, 120), left = find(Feature::Hole, 40, 120), pocket = find(Feature::Pocket, 80, 60);
    CHECK(corner >= 0 && gone >= 0 && wide >= 0 && left >= 0 && pocket >= 0);
    if (corner < 0 || gone < 0 || wide < 0 || left < 0 || pocket < 0) return;
    const auto link = [&](int i) { return links[size_t(i)]; };
    CHECK(link(corner).state == Link::Same && link(left).state == Link::Same && link(gone).state == Link::Gone);
    CHECK(link(wide).state == Link::Changed && link(wide).what.contains(QStringLiteral("Ø8,5 → Ø10,2")) && link(wide).what.contains(QStringLiteral("kaydı")));
    CHECK(link(pocket).state == Link::Changed && link(pocket).what.contains(QStringLiteral("derinlik 15 → 18")));
    CHECK(near(fb[size_t(link(left).to)].center.x(), 40, 0.05) && link(left).to != left);  // sıra numarası kaydı ama doğru delik
    CHECK(std::count_if(links.begin(), links.end(), [](const Link &l) { return l.state == Link::Added; }) == 1);
    int lost = 0;
    CHECK(revise::remap({gone, left}, links, &lost) == std::vector<int>{link(left).to} && lost == 1);
    CHECK(revise::allLost(revise::remap({gone}, links)) && revise::remap({}, links).empty());
    // kayan sıfır
    Mesh c = b;
    c.translate({30, -12, 5});
    const QVector3D d = revise::alignShift(fa, a.bounds(), filterFeatures(recognizeFeatures(c), o), c.bounds());
    CHECK((d - QVector3D(-30, 12, -5)).length() < 0.05f);
    CHECK(revise::alignShift(fa, a.bounds(), fb, b.bounds()).isNull());
    // yol geçerliliği
    const revise::ChangeMap same(a, a), diff(a, b);
    CHECK(same.valid() && !same.any() && diff.valid() && diff.any());
    Operation op;
    op.type = OpType::Drilling;
    op.dirty = false;
    DrillCycle cy;
    cy.holes = {QPointF(40, 120)};
    op.path.cycles.push_back(cy);
    op.p.features = {left};
    CHECK(revise::stillValid(op, links, diff, 8.5));
    op.p.features = {wide};
    CHECK(!revise::stillValid(op, links, diff, 8.5));
    op.p.features = {left};
    op.path.cycles[0].holes = {QPointF(100, 130)};  // yolu yeni açılan deliğin üstünden geçiyor
    CHECK(!revise::stillValid(op, links, diff, 8.5));
    op.p.features.clear();
    CHECK(!revise::stillValid(op, links, same, 8.5));
    // unsuru kalmayan endeksli / düz işlem tüm modele yayılmaz
    const ToolLibrary lib = ToolLibrary::defaults();
    MachiningContext ctx;
    ctx.mesh = &b;
    ctx.model = b.bounds();
    ctx.stock = ctx.model;
    ctx.tools = &lib;
    ctx.features = &fb;
    for (const bool indexed : {false, true}) {
        Operation z;
        z.type = OpType::ZLevelRough;
        z.p = defaultParams(z.type, ctx);
        z.p.features = {-1};
        if (indexed) {
            ctx.aAxis = true;
            z.p.axis4Mode = 1;
            z.p.featAtA = true;
        }
        CHECK(!computeOperation(z, ctx) && z.path.empty() && !z.warnings.isEmpty());
    }
}

// v0.120: döner işlemlerde yol ızgaradan okunmaz, yüzeyi 0,005 mm içinde izler (duvarda tırtır yok).
// Ø50 mil, üstünde Ø12, tabanı R22'de düz göz: küre ucun değmesi analitik bilinir.
static void testRotarySmooth(const QString &dir) {
#ifdef FURCAM_HAVE_OCCT
    const double Rc = 25, rh = 6, zf = 22, tr = 1.5, kPi = 3.14159265358979323846;
    const TopoDS_Shape bar = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(-15, 0, 0), gp_Dir(1, 0, 0)), Rc, 30).Shape();
    const TopoDS_Shape hole = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, zf), gp_Dir(0, 0, 1)), rh, 20).Shape();
    const QString path = dir + QStringLiteral("/goz.step");
    STEPControl_Writer w;
    w.Transfer(BRepAlgoAPI_Cut(bar, hole).Shape(), STEPControl_AsIs);
    CHECK(w.Write(path.toLocal8Bit().constData()) == IFSelect_RetDone);
    Mesh step;
    CHECK(cadimport::load(path, step));
    // Takım merkezinin eksenden yüksekliği: silindir, gözün üst kenarı, göz duvarı (kenar üstünden) ve düz taban
    auto truth = [&](double aDeg, double x) {
        const double a = aDeg * kPi / 180, c = std::cos(a), sn = std::sin(a);
        double best = -1e30;
        // silindire değme noktası (takım ekseninin altı) gözün dışında mı
        if (x * x + Rc * Rc * sn * sn >= rh * rh || c < 0) best = Rc + tr;
        for (int k = 0; k < 14400; ++k) {
            const double t = 2 * kPi * k / 14400, ex = rh * std::cos(t), ey = rh * std::sin(t);
            for (double ez : {std::sqrt(Rc * Rc - ey * ey), zf}) {
                const double y = c * ey - sn * ez, z = sn * ey + c * ez, d2 = (ex - x) * (ex - x) + y * y;
                if (d2 <= tr * tr) best = std::max(best, z + std::sqrt(tr * tr - d2));
            }
        }
        // düz taban: değme noktası = merkez - tr * normal
        const double ny = -sn, nz = c, yc = -tr * ny;  // döndürülmüş normal (0, -sin, cos)
        const double v = (yc + sn * zf) / c, z = sn * v + c * zf;
        if (c > 0.1 && x * x + v * v <= rh * rh) best = std::max(best, z + tr * nz);
        return best - tr;
    };
    MachiningContext cx;
    Mesh stl = step;
    stl.surface.reset();
    for (Triangle &q : stl.triangles) q.face = -1;
    for (const Mesh *m : {&step, &stl}) {
        cx.mesh = m;
        cx.model = cx.stock = m->bounds();
        cx.aAxis = true;
        ToolLibrary lib;
        Tool ball;
        ball.number = 1;
        ball.type = ToolType::BallEndMill;
        ball.diameter = 2 * tr;
        lib.tools = {ball};
        cx.tools = &lib;
        for (int style : {0, 1}) {
            Operation op;
            op.type = OpType::RotaryFinish;
            op.p = defaultParams(op.type, cx);
            op.p.toolNumber = 1;
            op.p.rotStyle = style;
            op.p.rotX0 = -8;
            op.p.rotX1 = 8;
            op.p.stepOverPct = 20;
            CHECK(computeOperation(op, cx));
            double low = 0, high = 0;
            const auto &mv = op.path.moves;
            int n = 0;
            for (size_t i = 1; i < mv.size(); ++i) {
                if (mv[i].type != Move::Feed || mv[i - 1].type != Move::Feed) continue;
                const double am = std::remainder((mv[i].a + mv[i - 1].a) / 2, 360.0), da = (mv[i].a - mv[i - 1].a) * kPi / 180 * Rc;
                if (std::abs(am) > 17 || ++n % 6) continue;
                const double dx = mv[i].p.x() - mv[i - 1].p.x(), dr = mv[i].p.z() - mv[i - 1].p.z(), h = std::hypot(dx, da);
                if (h < 1e-6) continue;
                const double e = ((mv[i].p.z() + mv[i - 1].p.z()) / 2 - truth(am, (mv[i].p.x() + mv[i - 1].p.x()) / 2)) * h / std::hypot(h, dr);
                low = std::min(low, e);
                high = std::max(high, e);
            }
            std::fprintf(stderr, "  döner pürüzsüzlük %s stil %d: %zu hareket, sapma %.4f .. %.4f\n", m == &step ? "STEP" : "STL", style, mv.size(), low, high);
            const double lim = m == &step ? 0.005 : 0.008;  // STL: üçgen kirişi kadar fazla
            CHECK(n > 300 && low > -lim && high < lim);
        }
        // Çok yüzlü 3+1: aynı gözde paralel bitirme, A 20
        Operation ix;
        ix.type = OpType::ParallelFinish;
        ix.p = defaultParams(ix.type, cx);
        ix.p.toolNumber = 1;
        ix.p.axis4Mode = 1;
        ix.p.indexA = 0;
        ix.p.stepOverPct = 10;
        CHECK(computeOperation(ix, cx));
        double off = 0;
        int n = 0;
        for (size_t i = 1; i < ix.path.moves.size(); ++i) {
            const Move &p = ix.path.moves[i - 1], &q = ix.path.moves[i];
            if (q.type != Move::Feed || p.type != Move::Feed || std::abs(p.p.y() - q.p.y()) > 1e-5) continue;
            const double x = (p.p.x() + q.p.x()) / 2, y = q.p.y(), h = std::abs(q.p.x() - p.p.x()), dr = q.p.z() - p.p.z();
            if (h < 1e-6 || std::abs(y) > 8 || std::abs(x) > 9) continue;
            // dikey takım: silindir, kenar, taban
            double best = -1e30;
            const double yc = y * Rc / (Rc + tr);
            if (x * x + yc * yc >= rh * rh) best = std::sqrt((Rc + tr) * (Rc + tr) - y * y);
            if (x * x + y * y <= rh * rh) best = std::max(best, zf + tr);
            for (int k = 0; k < 14400; ++k) {
                const double t = 2 * kPi * k / 14400, ex = rh * std::cos(t), ey = rh * std::sin(t), d2 = (ex - x) * (ex - x) + (ey - y) * (ey - y);
                if (d2 <= tr * tr) best = std::max(best, std::sqrt(Rc * Rc - ey * ey) + std::sqrt(tr * tr - d2));
            }
            ++n;
            off = std::max(off, std::abs((p.p.z() + q.p.z()) / 2 - (best - tr)) * h / std::hypot(h, dr));
        }
        std::fprintf(stderr, "  3+1 paralel: %d parça, en büyük sapma %.4f\n", n, off);
        CHECK(n > 300 && off < (m == &step ? 0.005 : 0.01));
    }
#else
    (void)dir;
#endif
}

int main() {
    testFastClMapExact();
#ifndef _WIN32
    // Yazı tipi sistemi (yazı gravürü testleri) için ekransız Qt uygulaması
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    static int qargc = 1;
    static char qarg0[] = "furcam_tests";
    static char *qargv[] = {qarg0, nullptr};
    static QGuiApplication qapp(qargc, qargv);
#endif
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 2;
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V087")) { testSafety(tmp.path()); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_MEM")) { testOpMemory(tmp.path()); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_A4S")) { testRotarySmooth(tmp.path()); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_SIM")) { testSimSurface(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_A4")) { testAxis4(); testRotaryPocket(); testRotarySmooth(tmp.path()); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_NC")) { testNcReader(); testPocketContourDrill(); testLathe(); testLatheCMill(); testWireEdm(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_LTAP")) { testLatheTap(); testLatheAuto(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_MEASURE")) { testMeasure(); testUpdateInfo(); testShopTools(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_UNDER")) { testUndercut(); testPathEdit(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_LAYOUT")) { testPartLayout(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_STOCK")) { testStockBody(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V083")) { testStepHoles(); testFaz5(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_WIRE")) { testWireEdm(); testWireV059(); testWireV099(); testWireTabs(); testWireSimNc(); testWireUvShapes(); testWireStep(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_ROUGH")) { testRoughV042(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V096")) { testWireLand(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V095")) { testV095(tmp.path()); testLatheSpecial(); testTrials(tmp.path()); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V094")) { testV094(); testTrials(tmp.path()); testDrillEc(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V092")) { testV092(tmp.path()); testTrials(tmp.path()); testDrillEc(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V090")) { testTrials(tmp.path()); testPostTemplate(tmp.path()); testArchive(tmp.path()); testZip(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V089")) { testSimV089(); testUndercut(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V088")) { if (qEnvironmentVariable("FURCAM_TEST_V088") != "yuzey") testRestV088(); testFacesV088(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_ZRANGE")) { testLatheZRange(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_LATHE")) { testLathe(); testLatheInternalExit(); testLatheFeatures(); testLatheCycles(); testLatheV038(); testLatheHolders(); testLatheCMill(); testLatheZRange(); if (qEnvironmentVariableIsEmpty("FURCAM_TEST_LATHE_ONLY")) testCadImport(); return g_fail ? 1 : 0; }
    if (qEnvironmentVariableIsSet("FURCAM_TEST_TOOLS")) { testToolsPerProject(tmp.path()); return g_fail ? 1 : 0; }
    testSafety(tmp.path());
    testV092(tmp.path());
    testV094();
    testV095(tmp.path());
    testLatheSpecial();
    testWireLand();
    testTrials(tmp.path());
    testPostTemplate(tmp.path());
    testArchive(tmp.path());
    testZip();
    testSimV089();
    testRestV088();
    testFacesV088();
    testOpMemory(tmp.path());
    testToolsPerProject(tmp.path());
    testNcReader();
    testAsciiStl(tmp.path());
    testBinaryRoundTrip(tmp.path());
    testBadStl(tmp.path());
    testTestParts();
    testStock();
    testPathTransform();
    testAxis4();
    testSimSurface();
    testRotaryPocket();
    testRotarySmooth(tmp.path());
    testWireEdm();
    testWireV059();
    testWireV099();
    testStrategyRules();
    testTools(tmp.path());
    testHeightMapAndCl();
    testDxf(tmp.path());
    testPocketContourDrill();
    testRoughAndFinish();
    testMaterial();
    testFaz3();
    testFaz4();
    testStepHoles();
    testStockBody();
    testUndercut();
    testPathEdit();
    testMeasure();
    testUpdateInfo();
    testShopTools();
    testWireTabs();
    testWireSimNc();
    testWireUvShapes();
    testWireStep();
    testPartLayout();
    testFaz5();
    testFaz6();
    testRoughOptions();
    testPathFit();
    testCommonOptions();
    testPhotoRelief();
    testFacingEc();
    testRoughEc();
    testZLevelEc();
    testDrillEc();
    testFloorEc();
    testSlotEc();
    testChamferEc();
    testEngraveEc();
    testParallelEc();
    testScallopEc();
    testStandardTools();
    testLathe();
    testLatheInternalExit();
    testLatheFeatures();
    testLatheCycles();
    testLatheV038();
    testLatheZRange();
    testLatheHolders();
    testLatheTap();
    testLatheAuto();
    testLatheCMill();
    testLatheProjectFile();
    testMachineSim();
    testRelativeDepth();
    testRoughV042();
    testProjectFile();
    testCadImport();
    if (g_fail) {
        std::fprintf(stderr, "%d test başarısız\n", g_fail);
        return 1;
    }
    std::printf("Tüm testler geçti\n");
    return 0;
}
