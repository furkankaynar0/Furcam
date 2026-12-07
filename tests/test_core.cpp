// FurCAM çekirdek testleri: STL okuma/yazma, ham parça, G54, takım doğrulama, test parçaları.
#include "Mesh.h"
#include "Stock.h"
#include "TestParts.h"
#include "Tool.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cmath>
#include <cstdio>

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
    CHECK(lib.nextFreeNumber() == 9);
}

int main() {
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 2;
    testAsciiStl(tmp.path());
    testBinaryRoundTrip(tmp.path());
    testBadStl(tmp.path());
    testTestParts();
    testStock();
    testTools(tmp.path());
    if (g_fail) {
        std::fprintf(stderr, "%d test başarısız\n", g_fail);
        return 1;
    }
    std::printf("Tüm testler geçti\n");
    return 0;
}
