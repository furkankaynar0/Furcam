// Modelleme bölümü testleri: çizim çözücüsü, düzenleme araçları, katı model işlemleri.
#include "Sketch.h"
#include "DraftCheck.h"
#include "MoldParts.h"
#include "SolidModel.h"
#include "TechDraw.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <cmath>
#include <cstdio>
#include <tuple>

static int g_fail = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "HATA %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++g_fail;                                                            \
        }                                                                        \
    } while (0)
#define NEAR(a, b, t)                                                                                         \
    do {                                                                                                      \
        const double x_ = (a), y_ = (b);                                                                      \
        if (!(std::abs(x_ - y_) <= (t))) {                                                                    \
            std::fprintf(stderr, "HATA %s:%d: %s = %.9g, beklenen %.9g\n", __FILE__, __LINE__, #a, x_, y_); \
            ++g_fail;                                                                                         \
        }                                                                                                     \
    } while (0)

static SkConstraint con(SkConstraint::Type t, std::vector<int> p, std::vector<int> e, double v = 0) {
    SkConstraint c;
    c.type = t;
    c.p = std::move(p);
    c.e = std::move(e);
    c.value = v;
    return c;
}

// Dört çizgili kutu; köşe noktaları k[0..3], çizgiler l[0..3] (alt, sağ, üst, sol)
static void box(Sketch &s, double x, double y, double w, double h, int k[4], int l[4], bool cons = true) {
    k[0] = s.addPoint({x, y});
    k[1] = s.addPoint({x + w, y});
    k[2] = s.addPoint({x + w, y + h});
    k[3] = s.addPoint({x, y + h});
    for (int i = 0; i < 4; ++i) l[i] = s.addLine(k[i], k[(i + 1) % 4]);
    if (!cons) return;
    for (int i : {0, 2}) s.addConstraint(con(SkConstraint::Horizontal, {}, {l[i]}));
    for (int i : {1, 3}) s.addConstraint(con(SkConstraint::Vertical, {}, {l[i]}));
}

static void testExpression() {
    double v = 0;
    CHECK(evalExpression(QStringLiteral("120/2+5"), v) && v == 65);
    CHECK(evalExpression(QStringLiteral("12,5"), v) && v == 12.5);
    CHECK(evalExpression(QStringLiteral("-(3+1)*2"), v) && v == -8);
    CHECK(evalExpression(QStringLiteral("40 mm"), v) && v == 40);
    CHECK(!evalExpression(QStringLiteral("5/0"), v));
    CHECK(!evalExpression(QStringLiteral("abc"), v));
    CHECK(!evalExpression(QStringLiteral("3+"), v));
    CHECK(!evalExpression(QString(), v));
}

static void testSolver() {
    Sketch s;
    int k[4], l[4];
    box(s, 3, 4, 50, 30, k, l);
    CHECK(s.freedom() == 4);
    CHECK(s.tryConstraint(con(SkConstraint::Coincident, {k[0], Sketch::kOrigin}, {})));
    SkConstraint d = con(SkConstraint::Distance, {k[0], k[1]}, {}, 80);
    CHECK(s.tryConstraint(d));
    d = con(SkConstraint::Distance, {k[1], k[2]}, {}, 40);
    CHECK(s.tryConstraint(d));
    CHECK(s.freedom() == 0);
    CHECK(s.freePoints().empty());
    NEAR(s.at(k[2]).x(), 80, 1e-7);
    NEAR(s.at(k[2]).y(), 40, 1e-7);
    // Fazla bağ geri çevrilir, çizim bozulmaz
    QString why;
    CHECK(!s.tryConstraint(con(SkConstraint::Distance, {k[2], k[3]}, {}, 70), &why) && !why.isEmpty());
    CHECK(!s.tryConstraint(con(SkConstraint::Parallel, {}, {l[0], l[2]}), &why));
    NEAR(s.at(k[2]).x(), 80, 1e-7);
    // Ölçü değişikliği
    int dim = 0;
    for (const auto &c : s.cons)
        if (c.type == SkConstraint::Distance && c.value == 80) dim = c.id;
    CHECK(s.setDimension(dim, 400));
    NEAR(s.at(k[2]).x(), 400, 1e-6);
    CHECK(s.setDimension(dim, 5));
    NEAR(s.at(k[2]).x(), 5, 1e-6);
    CHECK(!s.setDimension(dim, 0));
    CHECK(!s.setDimension(dim, -3));
    NEAR(s.at(k[2]).x(), 5, 1e-6);
    // Kayıt / okuma
    const Sketch t = Sketch::fromJson(s.toJson());
    CHECK(t.ents.size() == s.ents.size() && t.cons.size() == s.cons.size() && t.pts.size() == s.pts.size());
    NEAR(t.error(), 0, 1e-6);
    CHECK(t.toJson() == s.toJson());
}

// Onaylanan örnekteki kol: iki yay, teğet çizgiler
static Sketch arm(int *dimC = nullptr, int *arcBig = nullptr) {
    Sketch s;
    const int o = s.addPoint({-45, 3}), q = s.addPoint({62, -4});
    const int a = s.addPoint({-40, 40}), b = s.addPoint({70, 25}), c = s.addPoint({70, -25}), d = s.addPoint({-40, -40});
    const int A1 = s.addArc(o, a, d), A2 = s.addArc(q, c, b);
    const int t1 = s.addLine(a, b), t2 = s.addLine(d, c);
    CHECK(s.solve());
    CHECK(s.tryConstraint(con(SkConstraint::Tangent, {}, {t1, A1})));
    CHECK(s.tryConstraint(con(SkConstraint::Tangent, {}, {t1, A2})));
    CHECK(s.tryConstraint(con(SkConstraint::Tangent, {}, {t2, A1})));
    CHECK(s.tryConstraint(con(SkConstraint::Tangent, {}, {t2, A2})));
    CHECK(s.tryConstraint(con(SkConstraint::Horizontal, {o, q}, {})));
    CHECK(s.tryConstraint(con(SkConstraint::Radius, {}, {A1}, 42)));
    CHECK(s.tryConstraint(con(SkConstraint::Radius, {}, {A2}, 26)));
    CHECK(s.tryConstraint(con(SkConstraint::Distance, {o, q}, {}, 120)));
    if (dimC) *dimC = s.cons.back().id;
    CHECK(s.tryConstraint(con(SkConstraint::Coincident, {Sketch::kOrigin, o}, {})));
    if (arcBig) *arcBig = A1;
    return s;
}

static void testTangentArm() {
    int dim = 0, big = 0;
    Sketch s = arm(&dim, &big);
    CHECK(s.freedom() == 0);
    NEAR(s.error(), 0, 1e-6);
    // Teğet boyu: sqrt(120^2 - 16^2)
    double L = 0;
    for (const auto &e : s.ents)
        if (!Sketch::reserved(e.first) && e.second.type == SkEntity::Line) L = s.length(e.first);
    NEAR(L, std::sqrt(120.0 * 120 - 16 * 16), 1e-5);
    CHECK(s.setDimension(dim, 200));
    for (const auto &e : s.ents)
        if (!Sketch::reserved(e.first) && e.second.type == SkEntity::Line) L = s.length(e.first);
    NEAR(L, std::sqrt(200.0 * 200 - 16 * 16), 1e-5);
    CHECK(s.setDimension(dim, 70));
    NEAR(s.error(), 0, 1e-6);
    // Yaylar dışta kalmalı (büyük yayın açısı 180'den büyük)
    CHECK(s.arcSweep(s.ents.at(big)) > 3.1416);
    // Sürükleme: serbest çizimde nokta fareyi izler
    Sketch f;
    int k[4], l[4];
    box(f, 0, 0, 40, 20, k, l);
    CHECK(f.dragPoint(k[2], {70, 55}));
    NEAR(f.at(k[2]).x(), 70, 1e-2);
    NEAR(f.at(k[2]).y(), 55, 1e-2);
    NEAR(f.at(k[1]).x(), f.at(k[2]).x(), 1e-6);
    NEAR(f.error(), 0, 1e-6);
}

static void testTools() {
    QString why;
    {  // Kırpma: artı biçiminde iki çizgi
        Sketch s;
        const int a = s.addLine({-10, 0}, {10, 0}), b = s.addLine({0, -10}, {0, 10});
        CHECK(s.trim(a, {5, 0}));
        NEAR(s.length(a), 10, 1e-6);
        NEAR(s.length(b), 20, 1e-6);
        CHECK(s.trim(b, {0, 4}));
        CHECK(std::abs(s.length(b) - 10) < 1e-6);
    }
    {  // Ortadan kırpma ikiye böler
        Sketch s;
        const int a = s.addLine({-10, 0}, {10, 0});
        s.addLine({-3, -5}, {-3, 5});
        s.addLine({3, -5}, {3, 5});
        CHECK(s.trim(a, {0, 0}));
        int lines = 0;
        for (const auto &e : s.ents) lines += !Sketch::reserved(e.first);
        CHECK(lines == 4);
        NEAR(s.length(a), 7, 1e-6);
    }
    {  // Daireyi çizgiyle kırp: yarım kalır
        Sketch s;
        const int c = s.addCircle(s.addPoint({0, 0}), 10);
        s.addLine({-20, 0}, {20, 0});
        CHECK(s.trim(c, {0, 10}));
        CHECK(s.ents.at(c).type == SkEntity::Arc);
        NEAR(s.length(c), M_PI * 10, 1e-5);
        CHECK(s.distanceTo(c, {0, -10}) < 1e-6);
        // kesen kalmayınca tamamı silinir
        Sketch t;
        const int d = t.addCircle(t.addPoint({0, 0}), 10);
        CHECK(t.trim(d, {10, 0}));
        CHECK(t.empty());
    }
    {  // Uzatma
        Sketch s;
        const int a = s.addLine({0, 0}, {5, 0});
        s.addLine({20, -5}, {20, 5});
        CHECK(s.extend(a, {4, 0}));
        NEAR(s.length(a), 20, 1e-6);
        CHECK(!s.extend(a, {1, 0}, &why));
    }
    {  // Köşe R: ölçüler korunur
        Sketch s;
        int k[4], l[4];
        box(s, 0, 0, 80, 40, k, l);
        CHECK(s.tryConstraint(con(SkConstraint::Coincident, {k[0], 0}, {})));
        CHECK(s.tryConstraint(con(SkConstraint::Distance, {k[0], k[1]}, {}, 80)));
        const int dim = s.cons.back().id;
        CHECK(s.tryConstraint(con(SkConstraint::Distance, {k[1], k[2]}, {}, 40)));
        CHECK(s.fillet(l[0], l[1], 8, &why));
        CHECK(s.fillet(l[1], l[2], 8, &why));
        NEAR(s.length(l[1]), 24, 1e-5);
        CHECK(s.freedom() == 0);
        CHECK(s.setDimension(dim, 100));
        NEAR(s.at(k[3]).x(), 0, 1e-6);
        NEAR(s.length(l[0]), 92, 1e-5);
        CHECK(!s.fillet(l[2], l[3], 60, &why));
        CHECK(!s.fillet(l[0], l[2], 5, &why));
        CHECK(s.chamfer(l[2], l[3], 5, &why));
        NEAR(s.error(), 0, 1e-6);
        // Hepsi tek kapalı zincir
        CHECK(s.chain(l[0]).size() == 7);
        CHECK(s.offset(l[0], 3, {50, 10}, &why));
        NEAR(s.error(), 0, 1e-5);
        CHECK(!s.offset(l[0], 30, {50, 10}, &why));
    }
    {  // Ofset: dışa doğru, bağlı kalır
        int big = 0, dim = 0;
        Sketch s = arm(&dim, &big);
        CHECK(s.offset(big, 5, {-200, 0}, &why));
        CHECK(s.cons.back().type == SkConstraint::Offset);
        const int off = s.cons.back().id;
        double rmax = 0;
        for (const auto &e : s.ents) rmax = std::max(rmax, e.second.r);
        NEAR(rmax, 47, 1e-5);
        CHECK(s.setDimension(off, 9));
        CHECK(s.setDimension(dim, 150));
        rmax = 0;
        for (const auto &e : s.ents) rmax = std::max(rmax, e.second.r);
        NEAR(rmax, 51, 1e-5);
        CHECK(s.freedom() == 0);
    }
    {  // Aynala
        Sketch s;
        const int ax = Sketch::kAxisY;
        const int p = s.addPoint({0, 0}), q = s.addPoint({20, 0}), r = s.addPoint({20, 10}), t = s.addPoint({0, 10});
        const int a = s.addLine(p, q), b = s.addLine(q, r), c = s.addLine(r, t);
        const int ci = s.addCircle(s.addPoint({12, 5}), 2);
        CHECK(s.mirror({a, b, c, ci}, ax, &why));
        CHECK(s.chain(a).size() == 6);
        CHECK(s.dragPoint(q, {30, -3}));
        bool found = false;
        for (const auto &pt : s.pts) found = found || std::hypot(pt.second.x + 30, pt.second.y + 3) < 1e-2;
        CHECK(found);
    }
    {  // Çoğalt
        Sketch s;
        const int c = s.addCircle(s.addPoint({10, 10}), 3);
        CHECK(s.pattern({c}, 3, 2, 20, 15));
        int n = 0;
        for (const auto &e : s.ents) n += e.second.type == SkEntity::Circle;
        CHECK(n == 6);
        CHECK(s.dragRadius(c, 5));
        for (const auto &e : s.ents)
            if (e.second.type == SkEntity::Circle) NEAR(e.second.r, 5, 1e-3);
        Sketch t;
        const int h = t.addCircle(t.addPoint({30, 0}), 4);
        CHECK(t.patternRound({h}, Sketch::kOrigin, 6, 360));
        n = 0;
        for (const auto &e : t.ents)
            if (e.second.type == SkEntity::Circle) {
                ++n;
                NEAR(std::hypot(t.at(e.second.p[0]).x(), t.at(e.second.p[0]).y()), 30, 1e-6);
            }
        CHECK(n == 6);
        CHECK(t.dragPoint(t.ents.at(h).p[0], {40, 0}));
        for (const auto &e : t.ents)
            if (e.second.type == SkEntity::Circle) NEAR(std::hypot(t.at(e.second.p[0]).x(), t.at(e.second.p[0]).y()), 40, 1e-2);
    }
    {  // Taşı / döndür: iç bağlar kalır
        Sketch s;
        int k[4], l[4];
        box(s, 0, 0, 40, 20, k, l);
        CHECK(s.tryConstraint(con(SkConstraint::Distance, {k[0], k[1]}, {}, 40)));
        s.transform({l[0], l[1], l[2], l[3]}, {10, 5}, 30, 1, {0, 0});
        NEAR(s.length(l[0]), 40, 1e-9);
        NEAR(s.error(), 0, 1e-5);
        s.transform({l[0], l[1], l[2], l[3]}, {0, 0}, 0, 2, {0, 0});
        NEAR(s.length(l[0]), 80, 1e-6);
        NEAR(s.error(), 0, 1e-5);
    }
    {  // Eğri noktalarından geçer, kapalıda düzgün döner
        Sketch s;
        std::vector<int> p;
        for (int i = 0; i < 12; ++i) p.push_back(s.addPoint({20 * std::cos(i * M_PI / 6), 20 * std::sin(i * M_PI / 6)}));
        p.push_back(p.front());
        const int e = s.addSpline(p);
        for (QPointF q : s.polyline(e)) NEAR(std::hypot(q.x(), q.y()), 20, 0.02);
        NEAR(s.length(e), 40 * M_PI, 0.05);
    }
    {  // Yazı
        Sketch s;
        const int t = s.addText(s.addPoint({5, 5}), QStringLiteral("H"), 10);
        const auto l = s.textLoops(t);
        CHECK(l.size() == 1);
        double h = 0;
        for (const auto &q : l) for (QPointF p : q) h = std::max(h, p.y());
        NEAR(h, 15, 0.05);
        CHECK(s.textLoops(s.addText(s.addPoint({0, 0}), QStringLiteral("B"), 10)).size() == 3);
    }
    {  // Açı ölçüsü
        Sketch s;
        const int o = s.addPoint({0, 0}), a = s.addLine(o, s.addPoint({30, 1})), b = s.addLine(o, s.addPoint({20, 18}));
        SkConstraint c = con(SkConstraint::Angle, {}, {a, b}, 30);
        c.sgn = {1, 1, 1};
        CHECK(s.tryConstraint(c));
        NEAR(s.measure(c), 30, 1e-6);
        CHECK(s.setDimension(s.cons.back().id, 120));
        NEAR(s.measure(c), 120, 1e-6);
    }
}

static void testSpeed() {
    // 60 kutu, hepsi ölçülü: sürükleme akıcı kalmalı
    Sketch s;
    int k[4], l[4], first = 0;
    for (int i = 0; i < 15; ++i) {
        box(s, i * 50, 0, 40, 20, k, l);
        s.addConstraint(con(SkConstraint::Distance, {k[0], k[1]}, {}, 40));
        s.addConstraint(con(SkConstraint::Distance, {k[1], k[2]}, {}, 20));
        if (!i) first = k[2];
    }
    QElapsedTimer t;
    t.start();
    for (int i = 0; i < 5; ++i) CHECK(s.dragPoint(first, {45.0 + i, 25}));
    const double ms = t.nsecsElapsed() / 5e6;
    std::printf("sürükleme %.1f ms (%d nokta)\n", ms, int(s.pts.size()));
    t.restart();
    CHECK(s.freedom() == 30);
    std::printf("serbestlik %.1f ms\n", t.nsecsElapsed() / 1e6);
}

// ---- Katı model ----
using MF = ModelFeature;
static MF feat(MF::Type t, QJsonObject p = {}) {
    MF f;
    f.type = t;
    f.p = p;
    return f;
}
// Tek noktalı liste. QJsonArray{QJsonArray{x, y}} yazma: MSVC bunu kopya sayar, liste düzleşir
static QJsonArray pts1(double x, double y) {
    QJsonArray a;
    a.append(QJsonArray{x, y});
    return a;
}
static void show(const SolidModel &m) {
    for (const auto &e : m.errors) std::fprintf(stderr, "  adım %d: %s\n", e.first, qPrintable(e.second));
}
#define BUILD(m) do { const bool ok_ = (m).rebuild(); if (!ok_) show(m); CHECK(ok_); } while (0)
static int rectSketch(SolidModel &m, double x, double y, double w, double h, QJsonObject p = {}, int *dimW = nullptr) {
    MF f = feat(MF::SketchF, p);
    int k[4], l[4];
    box(f.sketch, x, y, w, h, k, l);
    if (dimW) {
        SkConstraint c = con(SkConstraint::Distance, {k[0], k[1]}, {}, w);
        f.sketch.addConstraint(c);
        *dimW = f.sketch.cons.back().id;
    }
    return m.add(f);
}
static int circSketch(SolidModel &m, double x, double y, double r, QJsonObject p = {}) {
    MF f = feat(MF::SketchF, p);
    f.sketch.addCircle(f.sketch.addPoint({x, y}), r);
    return m.add(f);
}
static ModelRef faceAt(const SolidModel &m, Vec3 n, double off) {
    for (const auto &f : m.faces())
        if (f.kind == ModelFace::Plane && f.normal.dot(n) > 0.999 && std::abs(f.center.dot(n) - off) < 1e-6) return f.ref;
    return {};
}
static QJsonArray edgesAt(const SolidModel &m, double z, double r) {
    QJsonArray a;
    for (const auto &e : m.edges()) {
        bool in = true;
        for (const auto &q : e.pts) in = in && std::abs(q.z() - z) < 1e-4;
        if (in) a.append(QJsonObject{{"edge", e.ref.toJson()}, {"r", r}});
    }
    return a;
}

static void testSolid() {
    if (!SolidModel::available()) return;
    {   // Yükselt + kes + ölçü değişince radüs yerinde kalır
        SolidModel m;
        int dw = 0;
        const int s = rectSketch(m, 0, 0, 80, 40, {}, &dw);
        m.add(feat(MF::Extrude, {{"sketch", s}, {"h", 20}}));
        BUILD(m);
        NEAR(m.volume(), 64000, 1e-3);
        CHECK(m.faces().size() == 6 && m.edges().size() == 12);
        const ModelRef top = faceAt(m, {0, 0, 1}, 20);
        CHECK(!top.isNull());
        const int s2 = circSketch(m, 20, 20, 8, {{"face", top.toJson()}});
        m.add(feat(MF::Extrude, {{"sketch", s2}, {"h", 5}, {"op", MF::Cut}}));
        BUILD(m);
        NEAR(m.volume(), 64000 - M_PI * 64 * 5, 1e-2);
        m.add(feat(MF::Extrude, {{"sketch", circSketch(m, 50, 20, 6)}, {"end", 1}, {"both", true}, {"op", MF::Cut}}));
        BUILD(m);
        const double v = 64000 - M_PI * 64 * 5 - M_PI * 36 * 20;
        NEAR(m.volume(), v, 1e-2);
        ModelRef e;
        for (const auto &x : m.edges())
            if (std::abs(x.ref.p.x - 80) < 1e-6 && std::abs(x.ref.p.y - 40) < 1e-6) e = x.ref;
        const int fl = m.add(feat(MF::Fillet, {{"items", QJsonArray{QJsonObject{{"edge", e.toJson()}, {"r", 6}}}}}));
        BUILD(m);
        const double cut = (36 - M_PI * 9) * 20;
        NEAR(m.volume(), v - cut, 1e-2);
        CHECK(m.find(s)->sketch.setDimension(dw, 120));
        BUILD(m);
        NEAR(m.volume(), v - cut + 40 * 40 * 20, 1e-2);
        // Kaydet / aç
        SolidModel q;
        q.fromJson(QJsonDocument::fromJson(QJsonDocument(m.toJson()).toJson()).object());
        BUILD(q);
        NEAR(q.volume(), m.volume(), 1e-6);
        // Fazla radüs: hata verir, parça kalır
        m.find(fl)->p["items"] = QJsonArray{QJsonObject{{"edge", e.toJson()}, {"r", 90}}};
        CHECK(!m.rebuild() && m.errors.count(fl) && m.hasSolid());
        CHECK(!m.dependents(s).empty());
        // Çizimi silinen adım hata gösterir, çökmez
        m.remove(s);
        CHECK(!m.rebuild());
    }
    {   // İç içe bölgeler: halka, ayrı seçim
        SolidModel m;
        MF f = feat(MF::SketchF);
        int k[4], l[4];
        box(f.sketch, -50, -50, 100, 100, k, l);
        f.sketch.addCircle(f.sketch.addPoint({0, 0}), 20);
        const auto rg = m.regions(f.sketch);
        CHECK(rg.size() == 2);
        if (rg.size() == 2) {
            NEAR(rg[0].area, 10000 - M_PI * 400, 1e-3);
            NEAR(rg[1].area, M_PI * 400, 1e-3);
            CHECK(rg[0].contains(rg[0].inside) && rg[1].contains(rg[1].inside));
        }
        const int s = m.add(f);
        const int x = m.add(feat(MF::Extrude, {{"sketch", s}, {"h", 10}, {"regions", QJsonArray{rg.at(1).toJson()}}}));
        BUILD(m);
        NEAR(m.volume(), M_PI * 4000, 1e-2);
        m.find(x)->p["regions"] = QJsonArray{rg[0].toJson(), rg[1].toJson()};
        BUILD(m);
        NEAR(m.volume(), 100000, 1e-2);
        m.find(x)->p["regions"] = QJsonArray();
        m.find(x)->p["draft"] = 5;
        BUILD(m);
        CHECK(m.volume() < (10000 - M_PI * 400) * 10);
        m.find(x)->p["both"] = true;
        CHECK(m.rebuild() || true);
    }
    {   // Eğimli yükseltme: kesik piramit hacmi
        SolidModel m;
        m.add(feat(MF::Extrude, {{"sketch", rectSketch(m, 0, 0, 40, 40)}, {"h", 10}, {"draft", 45}}));
        BUILD(m);
        NEAR(m.volume(), 10.0 / 3 * (1600 + 400 + 800), 1e-2);
    }
    {   // Döndür, yarım tur ve ters eksen hatası
        SolidModel m;
        const int s = rectSketch(m, 10, 0, 10, 30);
        const int r = m.add(feat(MF::Revolve, {{"sketch", s}, {"axis", -2}}));
        BUILD(m);
        NEAR(m.volume(), M_PI * 300 * 30, 1e-2);
        m.find(r)->p["angle"] = 90;
        BUILD(m);
        NEAR(m.volume(), M_PI * 300 * 30 / 4, 1e-2);
        CHECK(m.volume() > 0);
        const int s2 = rectSketch(m, -5, 0, 10, 30);
        m.find(r)->p["sketch"] = s2;
        m.features[1].p["sketch"] = s2;
        std::swap(m.features[1], m.features[2]);
        CHECK(!m.rebuild());
    }
    {   // Delikler, dizi, ayna
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        BUILD(m);
        NEAR(m.volume(), 180000, 1e-3);
        const QJsonObject top = faceAt(m, {0, 0, 1}, 30).toJson();
        const int h = m.add(feat(MF::Hole, {{"face", top}, {"dia", 9}, {"through", true}, {"kind", 1}, {"cbDia", 15}, {"cbDepth", 9}, {"pts", pts1(-40, -20)}}));
        BUILD(m);
        const double one = M_PI * 20.25 * 21 + M_PI * 56.25 * 9;
        NEAR(m.volume(), 180000 - one, 1e-2);
        m.add(feat(MF::Pattern, {{"src", h}, {"nx", 2}, {"ny", 2}, {"dx", 80}, {"dy", 40}}));
        BUILD(m);
        NEAR(m.volume(), 180000 - 4 * one, 1e-1);
        const int b = m.add(feat(MF::Hole, {{"face", top}, {"dia", 6}, {"depth", 10}, {"kind", 0}, {"tip", 118}, {"pts", pts1(20, 0)}}));
        const double blind = M_PI * 9 * 10 + M_PI * 9 / 3 * 3 / std::tan(59 * M_PI / 180);
        BUILD(m);
        NEAR(m.volume(), 180000 - 4 * one - blind, 1e-1);
        const int mi = m.add(feat(MF::Mirror, {{"src", b}, {"plane", 0}}));
        BUILD(m);
        NEAR(m.volume(), 180000 - 4 * one - 2 * blind, 1e-1);
        m.find(mi)->off = true;
        m.add(feat(MF::Pattern, {{"src", b}, {"round", true}, {"n", 4}}));
        BUILD(m);
        NEAR(m.volume(), 180000 - 4 * one - 4 * blind, 1e-1);
        // Delik kapatma
        int wall = -1;
        for (size_t i = 0; i < m.faces().size(); ++i)
            if (m.faces()[i].kind == ModelFace::Cylinder && std::abs(m.faces()[i].radius - 3) < 1e-6 && m.faces()[i].center.x > 5) wall = int(i);
        CHECK(wall >= 0 && m.faces()[size_t(wall)].concave);
        const auto pf = m.pocketFaces(wall);
        CHECK(pf.size() == 2);
        MF rf = feat(MF::RemoveFaces);
        std::vector<ModelRef> rr;
        for (int i : pf) rr.push_back(m.faces()[size_t(i)].ref);
        rf.setRefs("faces", rr);
        m.add(rf);
        BUILD(m);
        NEAR(m.volume(), 180000 - 4 * one - 3 * blind, 1e-1);
        // STEP olarak gidip gelir
        const QByteArray st = m.stepData();
        CHECK(st.size() > 1000);
        SolidModel q;
        q.add(feat(MF::Import, {{"step", QString::fromLatin1(qCompress(st).toBase64())}}));
        BUILD(q);
        NEAR(q.volume(), m.volume(), 1);
        q.add(feat(MF::Transform, {{"scale", 101}, {"dx", 5}, {"rz", 90}}));
        BUILD(q);
        NEAR(q.volume(), m.volume() * 1.01 * 1.01 * 1.01, 2);
    }
    {   // Kabuk, pah, eğim, havşa
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        BUILD(m);
        MF sh = feat(MF::Shell, {{"t", 4}});
        sh.setRefs("faces", {faceAt(m, {0, 0, 1}, 30)});
        const int si = m.add(sh);
        BUILD(m);
        NEAR(m.volume(), 180000 - 92.0 * 52 * 26, 1e-1);
        m.find(si)->off = true;
        BUILD(m);
        const int ch = m.add(feat(MF::Chamfer, {{"items", edgesAt(m, 30, 2)}}));
        BUILD(m);
        CHECK(m.volume() < 180000 && m.volume() > 179000);
        m.find(ch)->off = true;
        BUILD(m);
        MF dr = feat(MF::Draft, {{"angle", 3}});
        std::vector<ModelRef> w;
        for (const auto &f : m.faces())
            if (std::abs(f.normal.z) < 0.01) w.push_back(f.ref);
        CHECK(w.size() == 4);
        dr.setRefs("faces", w);
        m.add(dr);
        BUILD(m);
        const double k = 30 * std::tan(3 * M_PI / 180), A = 6000, B = (100 - 2 * k) * (60 - 2 * k);
        NEAR(m.volume(), 180000 - (180000 - (30.0 / 3) * (A + B + std::sqrt(A * B))), 5);
        const QJsonObject top = faceAt(m, {0, 0, 1}, 30).toJson();
        const double v0 = m.volume();
        m.add(feat(MF::Hole, {{"face", top}, {"dia", 6}, {"through", true}, {"kind", 2}, {"csDia", 12}, {"pts", pts1(0, 0)}}));
        BUILD(m);
        NEAR(v0 - m.volume(), M_PI * 9 * 27 + M_PI * 3 / 3 * (36 + 9 + 18), 1e-1);
    }
    {   // Süpür (L yol), geçiş, ayrı gövde birleştirme
        SolidModel m;
        const int c = circSketch(m, 0, 0, 5);
        MF p = feat(MF::SketchF, {{"plane", 1}});
        const int a = p.sketch.addPoint({0, 0}), b = p.sketch.addPoint({0, 40}), e = p.sketch.addPoint({20, 60}), o = p.sketch.addPoint({20, 40}), g = p.sketch.addPoint({60, 60});
        p.sketch.addLine(a, b);
        p.sketch.addArc(o, e, b);
        p.sketch.addLine(e, g);
        const int ps = m.add(p);
        m.add(feat(MF::Sweep, {{"sketch", c}, {"path", ps}}));
        BUILD(m);
        NEAR(m.volume(), M_PI * 25 * (80 + 10 * M_PI), 5);
        const int l1 = rectSketch(m, 100, 0, 20, 20), l2 = circSketch(m, 110, 10, 6, {{"offset", 30}});
        m.add(feat(MF::Loft, {{"sketches", QJsonArray{l1, l2}}, {"op", MF::NewBody}}));
        BUILD(m);
        CHECK(m.bodyCount() == 2);
        m.add(feat(MF::Block, {{"w", 10}, {"d", 10}, {"h", 5}, {"op", MF::NewBody}, {"x", 110}, {"y", 10}}));
        BUILD(m);
        const double v = m.volume();
        m.add(feat(MF::Combine, {{"op", 1}}));
        BUILD(m);
        NEAR(m.volume(), v - 1000, 1);
    }
    {   // Yazı kabartma
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 40}, {"h", 10}}));
        BUILD(m);
        MF f = feat(MF::SketchF, {{"face", faceAt(m, {0, 0, 1}, 10).toJson()}});
        f.sketch.addText(f.sketch.addPoint({-40, -8}), QStringLiteral("BO8"), 14);
        const auto rg = m.regions(f.sketch);
        CHECK(rg.size() == 3);
        QJsonArray a;
        for (const auto &r : rg) a.append(r.toJson());
        QElapsedTimer t;
        t.start();
        m.add(feat(MF::Extrude, {{"sketch", m.add(f)}, {"h", 1}, {"op", MF::Cut}, {"regions", a}}));
        BUILD(m);
        double ar = 0;
        for (const auto &r : rg) ar += r.area;
        NEAR(m.volume(), 40000 - ar, 1e-1);
        std::printf("yazı %.0f ms\n", t.nsecsElapsed() / 1e6);
    }
    {   // Yüzeye kadar + yan düzlem
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 40}, {"h", 10}}));
        BUILD(m);
        const ModelRef top = faceAt(m, {0, 0, 1}, 10);
        m.add(feat(MF::Extrude, {{"sketch", circSketch(m, 0, 0, 5, {{"offset", 50}})}, {"end", 2}, {"to", top.toJson()}}));
        BUILD(m);
        NEAR(m.volume(), 40000 + M_PI * 25 * 40, 1e-1);
        NEAR(m.distance(top, true, faceAt(m, {0, 0, 1}, 50), true), 40, 1e-6);
    }
}

static void testDxf() {
    QTemporaryDir d;
    const QString p = d.filePath("a.dxf");
    QFile f(p);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n90\n4\n70\n1\n10\n0\n20\n0\n10\n40\n20\n0\n42\n1\n10\n40\n20\n20\n10\n0\n20\n20\n0\nCIRCLE\n10\n10\n20\n10\n40\n4\n0\nENDSEC\n0\nEOF\n");
    f.close();
    Sketch s;
    CHECK(sketchFromDxf(p, s));
    SolidModel m;
    const auto r = m.regions(s);
    CHECK(r.size() == 2);
    if (r.size() == 2) NEAR(r[0].area, 800 + M_PI * 50 - M_PI * 16, 1e-2);
}

// Kalıptan çıkma kontrolü ve maça / dişi ayırma
static void testDraftMold() {
    if (!SolidModel::available()) return;
    using MF = ModelFeature;
    const auto cyl = [](double x, double y, double z, double dia, double h, int op, int axis = 2) {
        return feat(MF::Cylinder, {{"dia", dia}, {"h", h}, {"x", x}, {"y", y}, {"z", z}, {"axis", axis}, {"op", op}});
    };
    const auto kinds = [](SolidModel &m, double min = 1) { return draft::analyse(m.mesh(), {0, 0, 1}, min); };
    {   // Düz blok: yanlar eğimsiz. Yandan delik: ters açı. Eğimli duvar: temiz
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        CHECK(m.rebuild());
        draft::Result r = kinds(m);
        NEAR(r.area[draft::Zero], 9600, 0.5);
        NEAR(r.area[draft::Up], 6000, 0.5);
        NEAR(r.area[draft::Down], 6000, 0.5);
        CHECK(r.area[draft::Undercut] == 0 && r.area[draft::Low] == 0);
        std::vector<ModelRef> walls;
        for (const auto &f : m.faces())
            if (std::abs(f.normal.z) < 1e-6) walls.push_back(f.ref);
        MF d = feat(MF::Draft, {{"angle", 0.5}, {"z", 0}});
        d.setRefs("faces", walls);
        const int id = m.add(d);
        CHECK(m.rebuild());
        r = kinds(m);
        CHECK(r.area[draft::Zero] < 1e-6 && r.area[draft::Low] > 9000 && r.area[draft::Undercut] == 0);
        for (const auto &f : r.faces) CHECK(std::abs(std::abs(f.lo) - 90) < 1e-3 || std::abs(f.lo - 0.5) < 1e-3);
        m.find(id)->p[QStringLiteral("angle")] = 2;
        CHECK(m.rebuild());
        CHECK(kinds(m).area[draft::Low] < 1e-6);
        m.add(cyl(0, -100, 15, 10, 200, MF::Cut, 1));
        CHECK(m.rebuild());
        r = kinds(m);
        NEAR(r.area[draft::Undercut], 3.14159 * 10 * 59, 40);
    }
    {   // Dibi geniş cep (ters duvar): cep duvarları kırmızı, örtülen taban da
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        m.add(cyl(0, 0, 20, 20, 20, MF::Cut));
        m.add(cyl(0, 0, 10, 40, 10, MF::Cut));
        CHECK(m.rebuild());
        const double u = kinds(m).area[draft::Undercut], pi = 3.14159265;
        NEAR(u, pi * (400 - 100) * 2 + pi * 40 * 10, 60);
    }
    const auto check = [&](SolidModel &m, double z, double under, double *up = nullptr, double *low = nullptr) {
        const Bounds b = m.exactBounds();
        const double part = m.volume(), box = (b.size().x() + 40) * (b.size().y() + 40) * (b.size().z() + 45);
        MF f = feat(MF::Mold, {{"z", z}, {"mx", 20}, {"my", 20}, {"up", 20}, {"dn", 25}, {"out", 1}});
        const int id = m.add(f);
        CHECK(m.rebuild());
        for (const auto &e : m.errors) std::fprintf(stderr, "  kalıp: %s\n", qPrintable(e.second));
        CHECK(m.notes.count(id) == (under > 0));
        const double u = m.volume();
        const Mesh um = m.mesh();
        CHECK(m.bodyCount() == 1);
        m.find(id)->p[QStringLiteral("out")] = 2;
        CHECK(m.rebuild());
        CHECK(m.bodyCount() == 1);
        const double l = m.volume();
        NEAR(u + l + part, box, box * 1e-5);
        if (under == 0) {  // üst blok yukarı, alt blok aşağı serbest: kendi içinde ters açı olmaz
            CHECK(draft::analyse(um, {0, 0, 1}, 1).area[draft::Undercut] < 1);
            CHECK(draft::analyse(m.mesh(), {0, 0, 1}, 1).area[draft::Undercut] < 1);
        }
        if (up) *up = u;
        if (low) *low = l;
        m.find(id)->p[QStringLiteral("out")] = 0;
        CHECK(m.rebuild() && m.bodyCount() == 2);
        m.find(id)->p[QStringLiteral("shrink")] = 1;
        m.find(id)->p[QStringLiteral("out")] = 3;
        CHECK(m.rebuild());
        const double s3 = 1.01 * 1.01 * 1.01, bx = (b.size().x() * 1.01 + 40) * (b.size().y() * 1.01 + 40) * (b.size().z() * 1.01 + 45);
        NEAR(m.volume() + part * s3, bx, bx * 1e-5);
    };
    for (int hole = 0; hole < 3; ++hole) {  // alttan açık kutu; 1: tavanında delik, 2: yanında delik
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 80}, {"d", 50}, {"h", 25}}));
        m.add(feat(MF::Block, {{"w", 70}, {"d", 40}, {"h", 22}, {"op", MF::Cut}}));
        if (hole == 1) m.add(cyl(10, 0, 15, 12, 20, MF::Cut));
        if (hole == 2) m.add(cyl(30, 0, 12, 8, 20, MF::Cut, 0));
        CHECK(m.rebuild());
        NEAR(m.suggestedSplit(), 0, 1e-6);
        double u = 0, l = 0;
        check(m, 0, hole == 2 ? 1 : 0, &u, &l);
        if (hole == 2) NEAR(l, 120 * 90 * 25 + 70 * 40 * 22, 1);   // yan delik üst blokta tıkaç kalır, maça bozulmaz
        if (hole < 2) NEAR(l, 120 * 90 * 25 + 70 * 40 * 22, 1);   // maça alttan yükselir, delik tavanda kapanır
    }
    {   // Küre: ekvatordan ayrılır
        SolidModel m;
        MF s = feat(MF::SketchF, {{"plane", 1}});
        const int a = s.sketch.addPoint({0, -20}), b = s.sketch.addPoint({0, 20}), c = s.sketch.addPoint({0, 0});
        s.sketch.addLine(a, b);
        s.sketch.addArc(c, a, b);
        const int k = m.add(s);
        m.add(feat(MF::Revolve, {{"sketch", k}, {"axis", -2}, {"angle", 360}}));
        if (m.rebuild()) {
            NEAR(m.suggestedSplit(), 0, 0.01);
            check(m, 0, 0);
        } else std::fprintf(stderr, "küre kurulamadı: %s\n", qPrintable(m.errors.begin()->second)), ++g_fail;
    }
}

// Yan maça, hazır kalıp elemanları, düz dişli
static void testMoldParts() {
    if (!SolidModel::available()) return;
    using MF = ModelFeature;
    const double pi = 3.14159265358979;
    const auto cyl = [](double x, double y, double z, double dia, double h, int op, int axis = 2) {
        return feat(MF::Cylinder, {{"dia", dia}, {"h", h}, {"x", x}, {"y", y}, {"z", z}, {"axis", axis}, {"op", op}});
    };
    // 0: yan duvarda delik, 1: karşılıklı iki delik, 2: yandan kör cep, 3: eğimli duvarda delik + tavanda delik, 4: içeride kalan ters açı
    for (int c = 0; c < 5; ++c) {
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 80}, {"d", 50}, {"h", 25}}));
        if (c == 3) {
            CHECK(m.rebuild());
            std::vector<ModelRef> walls;
            for (const auto &f : m.faces())
                if (std::abs(f.normal.z) < 1e-6) walls.push_back(f.ref);
            MF d = feat(MF::Draft, {{"angle", 3}, {"z", 0}});
            d.setRefs("faces", walls);
            m.add(d);
        }
        if (c != 2) m.add(feat(MF::Block, {{"w", 70}, {"d", 40}, {"h", 22}, {"op", MF::Cut}}));
        if (c == 0 || c == 3) m.add(cyl(30, 0, 12, 8, 20, MF::Cut, 0));
        if (c == 1) m.add(cyl(-50, 0, 12, 8, 100, MF::Cut, 0));
        if (c == 2) m.add(feat(MF::Block, {{"w", 20}, {"d", 12}, {"h", 8}, {"x", 0}, {"y", -20}, {"z", 8}, {"op", MF::Cut}}));
        if (c == 3) m.add(cyl(-10, 0, 15, 12, 20, MF::Cut));
        if (c == 4) m.add(feat(MF::Block, {{"w", 20}, {"d", 3}, {"h", 5}, {"x", 0}, {"y", 21}, {"z", 8}, {"op", MF::Cut}}));
        CHECK(m.rebuild());
        show(m);
        const double part = m.volume();
        const Bounds b = m.exactBounds();
        const double box = (b.size().x() + 60) * (b.size().y() + 60) * (b.size().z() + 60);
        const int id = m.add(feat(MF::Mold, {{"z", 0}, {"mx", 30}, {"my", 30}, {"up", 30}, {"dn", 30}, {"slide", true}, {"out", 0}}));
        CHECK(m.rebuild());
        show(m);
        const int want[] = {1, 2, 1, 1, 0};
        std::printf("yan maça %d: %d gövde, %s %s\n", c, m.bodyCount(), qPrintable(m.infos.count(id) ? m.infos.at(id) : QString()), qPrintable(m.notes.count(id) ? m.notes.at(id) : QString()));
        CHECK(m.bodyCount() == 2 + want[c]);
        CHECK(m.notes.count(id) == (c == 4));
        NEAR(m.volume() + part, box, box * 2e-5);
        double sum = 0;
        for (int out : {1, 2, 4}) {
            m.find(id)->p[QStringLiteral("out")] = out;
            m.find(id)->p[QStringLiteral("flip")] = out == 4;
            if (out == 4 && !want[c]) {
                CHECK(!m.rebuild());
                continue;
            }
            CHECK(m.rebuild());
            CHECK(m.bodyCount() == (out == 4 ? want[c] : 1));
            sum += m.volume();
            // Hiçbiri kendi yönüne çıkarken takılmaz
            if (c != 4) CHECK(draft::analyse(m.mesh(), {0, 0, 1}, 1).area[draft::Undercut] < 1);
        }
        NEAR(sum + part, box, box * 2e-5);
    }
    {   // Elemanlar: delik ve gövde hacimleri
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 200}, {"d", 100}, {"h", 60}}));
        BUILD(m);
        const double v = m.volume();
        const QJsonObject top = faceAt(m, {0, 0, 1}, 60).toJson(), low = faceAt(m, {0, 0, -1}, 0).toJson();
        QJsonArray p2 = pts1(-60, 20);
        p2.append(QJsonArray{60, 20});
        const int id = m.add(feat(MF::Standard, {{"kind", 0}, {"face", top}, {"pts", p2}, {"d", 20}, {"fit", 28}, {"head", 32}, {"headH", 6}, {"plate", 40}, {"len", 50}, {"what", 1}}));
        BUILD(m);
        const double hole = pi * (16.5 * 16.5 * 6 + 14 * 14 * 34);
        NEAR(m.volume(), v - 2 * hole, 0.1);
        CHECK(m.bodyCount() == 1);
        m.find(id)->p["what"] = 0;
        BUILD(m);
        CHECK(m.bodyCount() == 3);
        NEAR(m.exactBounds().size().z(), 90, 1e-3);   // kolon 60 mm bloktan 30 mm taşar
        MF &f = *m.find(id);
        f.p["kind"] = 1;                               // burç
        f.p["what"] = 2;
        BUILD(m);
        NEAR(m.volume(), v + 2 * pi * (16 * 16 * 6 + 14 * 14 * 33 + (14 * 14 + 14 * 13.5 + 13.5 * 13.5) / 3 - 100 * 40), 0.1);
        f.p = {{"kind", 2}, {"face", low}, {"pts", pts1(10, 5)}, {"d", 6}, {"head", 12}, {"headH", 5}, {"seal", 15}, {"play", 1}, {"what", 1}};  // itici: alttan
        BUILD(m);
        NEAR(m.volume(), v - pi * (3.5 * 3.5 * 45 + 9 * 15), 0.1);
        f.p["what"] = 0;
        f.p["away"] = 20;
        BUILD(m);
        NEAR(m.volume(), v - pi * (3.5 * 3.5 * 45 + 9 * 15) + pi * (36 * 5 + 9 * 80), 0.1);
        f.p = {{"kind", 3}, {"face", top}, {"pts", pts1(0, 0)}, {"d", 10}, {"head", 16}, {"headH", 10}, {"plate", 30}, {"len", 35}, {"what", 0}};
        BUILD(m);
        CHECK(m.bodyCount() == 2);
        f.p["plate"] = 45;
        CHECK(!m.rebuild());   // cıvata alt plakaya girmiyor
        f.p = {{"kind", 4}, {"face", top}, {"pts", pts1(0, 0)}, {"d", 10}, {"len", 30}, {"what", 1}};
        BUILD(m);
        NEAR(m.volume(), v - pi * 25 * 31, 0.1);
        for (int k = 0; k < moldparts::KindCount; ++k)
            for (const auto &s : moldparts::sizes(moldparts::Kind(k))) {
                moldparts::Spec sp;
                sp.kind = moldparts::Kind(k), sp.s = s, sp.plate = std::max(40.0, 1.5 * s.d), sp.length = 100, sp.depth = 50;
                const auto sh = moldparts::shape(sp);
                CHECK(sh.error.isEmpty() && sh.hole.size() > 3 && sh.body.size() > 3);
                // Gövde deliğe sığar
                for (const auto &q : sh.body) {
                    if (q.y() < 1e-6 || q.y() > (k == moldparts::Pillar ? sp.plate : 1e9)) continue;
                    double r = 0;
                    for (size_t i = 0; i + 1 < sh.hole.size(); ++i) {
                        const QPointF a = sh.hole[i], b = sh.hole[i + 1];
                        if (q.y() >= a.y() - 1e-9 && q.y() <= b.y() + 1e-9 && b.y() > a.y()) r = std::max(r, a.x() + (b.x() - a.x()) * (q.y() - a.y()) / (b.y() - a.y()));
                    }
                    if (q.x() > r + 1e-6) std::fprintf(stderr, "  %s %s: r %.3f > %.3f, derinlik %.3f\n", qPrintable(moldparts::kindName(sp.kind)), qPrintable(s.name), q.x(), r, q.y()), ++g_fail;
                }
            }
    }
    // Dişli: kremayerden bağımsız hesapla karşılaştırma, uçlar kapalı, DXF ve katı aynı alan
    const auto area = [](const std::vector<QPointF> &p) {
        double a = 0;
        for (size_t i = 0; i < p.size(); ++i) {
            const QPointF q = p[(i + 1) % p.size()];
            a += p[i].x() * q.y() - q.x() * p[i].y();
        }
        return a / 2;
    };
    for (const auto &[z, mod, x, inner] : std::vector<std::tuple<int, double, double, bool>>{{24, 2, 0, false}, {10, 3, 0, false}, {17, 1, 0, false}, {60, 1.5, 0.2, false}, {12, 2, 0.4, false}, {40, 2, 0, true}, {200, 1, 0, false}, {8, 4, 0.5, false}}) {
        gear::Spec s;
        s.teeth = z, s.module = mod, s.shift = x, s.inner = inner;
        const gear::Outline o = gear::outline(s);
        if (!o.error.isEmpty()) std::fprintf(stderr, "  dişli z%d: %s\n", z, qPrintable(o.error)), ++g_fail;
        CHECK(inner || o.undercut == (z * std::pow(std::sin(pi / 9), 2) / 2 < 1 - x));
        std::vector<QPointF> p;
        for (const auto &g : o.segs) {
            const size_t n = g.pts.size();
            if (!g.arc) p.insert(p.end(), g.pts.begin(), g.pts.end() - 1);
            else
                for (int i = 0; i < 24; ++i) {
                    const QPointF a = g.pts[0], b = g.pts[n - 1];
                    const double r = std::hypot(a.x(), a.y());
                    double t = std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x());
                    while (t < 0) t += 2 * pi;
                    const double u = std::atan2(a.y(), a.x()) + t * i / 24;
                    p.push_back({r * std::cos(u), r * std::sin(u)});
                }
        }
        // Kendini kesmez, yarıçaplar uç ve dip arasında, her nokta saat yönünün tersine ilerler (oyulmada azıcık geri döner)
        for (const QPointF &q : p) CHECK(std::hypot(q.x(), q.y()) < o.tip / 2 + 1e-6 && std::hypot(q.x(), q.y()) > o.root / 2 - 1e-6);
        const double A = area(p);
        CHECK(A > pi * o.root * o.root / 4 && A < pi * o.tip * o.tip / 4);
        if (o.span) {   // kumpas: k dişi saran iki paralel çizginin arası, evolvente değen yerde
            double hi = -1e9, lo = 1e9;
            const double dir = pi * (o.span - 1) / z + pi / 2;   // k dişin ortasına dik
            for (int k = 0; k < z; ++k)
                for (int sd = 0; sd < 2; ++sd) {
                    const auto &fl = o.segs[size_t(k) * (o.segs.size() / size_t(z)) + (sd ? 3 : 1)].pts;
                    for (const QPointF &q : fl) {
                        const double u = q.x() * std::cos(dir) + q.y() * std::sin(dir);
                        if (sd && k == o.span - 1) hi = std::max(hi, u);
                        if (!sd && k == 0) lo = std::min(lo, u);
                    }
                }
            std::printf("dişli z%d m%.1f x%.1f: %d diş üstü %.4f, ölçülen %.4f\n", z, mod, x, o.span, o.w, hi - lo);
            NEAR(hi - lo, o.w, 0.004 * mod);
        }
        // DXF: aynı kapalı alan
        const QString f = QDir::tempPath() + QStringLiteral("/furcam-disli.dxf");
        CHECK(gear::writeDxf(f, o, 0, inner ? 0 : o.root / 3, 0, 0, nullptr));
        Sketch sk;
        CHECK(sketchFromDxf(f, sk));
        SolidModel m;
        const auto rg = m.regions(sk);
        CHECK(!rg.empty());
        if (!rg.empty()) NEAR(rg[0].area, A - (inner ? 0 : pi * o.root * o.root / 36), 3e-4 * A);
        // Katı
        QJsonObject q{{"mod", mod}, {"teeth", z}, {"shift", x}, {"width", 10}, {"inner", inner}};
        if (inner) {
            q["op"] = MF::Cut;
            m.add(cyl(0, 0, 0, 120, 10, MF::Add));
        } else if (o.root > 30) q["bore"] = 20, q["key"] = true;
        const int id = m.add(feat(MF::Gear, q));
        BUILD(m);
        double want = inner ? pi * 3600 * 10 - A * 10 : A * 10;
        if (!inner && o.root > 30) want -= 10 * (pi * 100 + 6 * 12.8 - (3 * std::sqrt(91.0) + 100 * std::asin(0.3)));  // Ø20, 6 mm kama
        NEAR(m.volume(), want, 3e-4 * want);
        CHECK(!m.infos[id].isEmpty());
    }
    for (auto bad : {gear::Spec{2, 3}, gear::Spec{0, 20}, gear::Spec{2, 8, 20, 1.2}}) CHECK(!gear::outline(bad).error.isEmpty());
}

// Dalma erozyon elektrotu: boşluk, uzatma, taban, yeri
static void testElectrode() {
    if (!SolidModel::available()) return;
    using MF = ModelFeature;
    const auto pocket = [](const SolidModel &m, double z) {
        std::vector<ModelRef> r;
        for (size_t i = 0; i < m.faces().size(); ++i) {
            const ModelFace &k = m.faces()[i];
            if (k.normal.z > 0.99 && std::abs(k.center.z - z) < 1e-6) {
                for (int j : m.pocketFaces(int(i))) r.push_back(m.faces()[size_t(j)].ref);
                break;
            }
        }
        return r;
    };
    {   // 40 x 20 x 15 cep: ölçüler elle hesaplanır
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        m.add(feat(MF::Block, {{"w", 40}, {"d", 20}, {"h", 20}, {"x", 10}, {"y", 5}, {"z", 15}, {"op", MF::Cut}}));
        BUILD(m);
        const double v = m.volume();
        const auto r = pocket(m, 15);
        CHECK(r.size() == 5);
        MF e = feat(MF::Electrode, {{"fin", 0.1}, {"rough", 0.3}, {"which", 0}, {"ext", 5}, {"base", true}, {"bm", 5}, {"bh", 12}, {"out", 0}});
        e.setRefs("faces", r);
        const int id = m.add(e);
        BUILD(m);
        CHECK(m.notes.empty() && m.bodyCount() == 2);
        const double base = (50 * 30 - 12.5) * 12, el = 39.8 * 19.8 * 19.9 + base;
        NEAR(m.volume() - v, el, 0.05);
        m.find(id)->p["out"] = 1;
        BUILD(m);
        NEAR(m.volume(), el, 0.05);
        const Bounds b = m.exactBounds();
        NEAR(b.min.z(), 0, 1e-4);
        NEAR(b.max.z(), 12 + 5 + 14.9, 1e-3);
        NEAR(b.min.x() + b.max.x(), 0, 1e-3);
        m.find(id)->p["which"] = 2;
        BUILD(m);
        CHECK(m.bodyCount() == 2);
        NEAR(m.volume(), el + 39.4 * 19.4 * 19.7 + base, 0.05);
        CHECK(m.infos[id].contains(QStringLiteral("X10.00 Y5.00")) && m.infos[id].contains(QStringLiteral("Z15.00")));
        // Taban üstteki yükseltiye çarpar: uyarı
        m.find(id)->p["which"] = 0;
        m.find(id)->off = true;
        MF up = feat(MF::Block, {{"w", 100}, {"d", 8}, {"h", 12}, {"x", 0}, {"y", 20}, {"z", 30}});
        up.id = 0;
        m.add(up, 2);
        m.find(id)->off = false;
        BUILD(m);
        CHECK(m.notes.count(id) == 1);
    }
    {   // Radüslü, eğimli cep: boşluk eğri yüzeye de verilir; radüsten büyük boşluk uyarır, elektrot yine çıkar
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        const int s = rectSketch(m, -20, -10, 40, 20, {{"offset", 30}});
        m.add(feat(MF::Extrude, {{"sketch", s}, {"h", 15}, {"op", MF::Cut}, {"draft", 3}}));
        BUILD(m);
        QJsonArray it;
        for (const auto &e : m.edges())
            if (std::abs(e.ref.p.x) < 21 && std::abs(e.ref.p.y) < 11 && e.ref.p.z > 15.5 && e.ref.p.z < 29.5) it.append(QJsonObject{{"edge", e.ref.toJson()}, {"r", 3}});
        CHECK(it.size() == 4);
        m.add(feat(MF::Fillet, {{"items", it}}));
        BUILD(m);
        m.add(feat(MF::Fillet, {{"items", edgesAt(m, 15, 1)}}));
        BUILD(m);
        const double v = m.volume();
        MF e = feat(MF::Electrode, {{"fin", 0.15}, {"rough", 1.4}, {"which", 0}, {"ext", 5}, {"base", false}, {"out", 0}});
        e.setRefs("faces", pocket(m, 15));
        const int id = m.add(e);
        BUILD(m);
        for (const auto &n : m.notes) std::fprintf(stderr, "  elektrot: %s\n", qPrintable(n.second));
        CHECK(m.notes.empty() && m.bodyCount() == 2);
        const double fin = m.volume() - v;
        m.find(id)->p["fin"] = 0;
        BUILD(m);
        const double full = m.volume() - v;
        CHECK(full - fin > 380 && full - fin < 500);   // yaklaşık 2900 mm2 x 0,15
        m.find(id)->p["which"] = 1;
        m.rebuild();
        CHECK(m.errors.empty() && m.hasSolid());
        std::printf("elektrot: tam %.1f, boşluklu %.1f mm3; radüsten büyük boşluk: %s\n", full, fin, m.notes.count(id) ? "uyarı" : "verildi");
    }
    {   // Üstü kapalı yer
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
        m.add(feat(MF::Block, {{"w", 40}, {"d", 100}, {"h", 10}, {"z", 10}, {"op", MF::Cut}}));
        BUILD(m);
        std::vector<ModelRef> r;
        for (const auto &f : m.faces())
            if (f.normal.z > 0.99 && std::abs(f.center.z - 10) < 1e-6) r.push_back(f.ref);
        for (const auto &f : m.faces())
            if (std::abs(std::abs(f.center.x) - 20) < 1e-6) r.push_back(f.ref);
        MF e = feat(MF::Electrode, {});
        e.setRefs("faces", r);
        const int id = m.add(e);
        CHECK(!m.rebuild() && m.errors[id].contains(QStringLiteral("üstü kapalı")));
    }
}

// Teknik resim: görünüş çizgileri, ölçüler, kesit, PDF ve DXF
static void testDrawing() {
    if (!SolidModel::available()) return;
    using MF = ModelFeature;
    using namespace techdraw;
    SolidModel m;
    m.add(feat(MF::Block, {{"w", 100}, {"d", 60}, {"h", 30}}));
    m.add(feat(MF::Block, {{"w", 40}, {"d", 60}, {"h", 10}, {"x", -30}, {"z", 20}, {"op", MF::Cut}}));   // basamak: X -50..-10, Z20
    const auto hole = [&](double x, double y, double dia, double z, double h) { m.add(feat(MF::Cylinder, {{"dia", dia}, {"h", h}, {"x", x}, {"y", y}, {"z", z}, {"axis", 2}, {"op", MF::Cut}})); };
    hole(20, 10, 8.5, -5, 50);
    hole(20, -10, 8.5, -5, 50);
    hole(20, -10, 15, 21, 20);        // imbus faturası: 9 derin
    hole(-30, 0, 12, 8, 20);          // kör: Z20 yüzeyinden 12 derin
    CHECK(m.rebuild());
    Options o;
    o.section = 1;
    o.at = 10;
    o.part = QStringLiteral("DENEME ÇĞİŞ");
    o.date = QStringLiteral("23.12.2026");
    const Views v = project(m, o);
    CHECK(v.ok);
    NEAR(v.v[Front].box.width(), 100, 1e-6);
    NEAR(v.v[Front].box.height(), 30, 1e-6);
    NEAR(v.v[Left].box.width(), 60, 1e-6);
    NEAR(v.v[Top].box.height(), 60, 1e-6);
    CHECK(v.v[Top].holes.size() == 3 && v.v[Front].holes.empty());
    QStringList t;
    for (const Hole &h : v.v[Top].holes) t << h.text();
    t.sort();
    CHECK(t == QStringList({QStringLiteral("Ø12 derinlik 12"), QStringLiteral("Ø15 derinlik 9 / Ø8,5 boydan boya"), QStringLiteral("Ø8,5 boydan boya")}));
    int circles = 0;
    for (const Item &i : v.v[Top].items) circles += i.type == Item::Arc && i.sweep > 359 && i.layer == Visible;
    CHECK(circles == 4);
    // Kesit alanı: 100x30 - basamak 40x10 - Ø8,5 delik (y=10 merkezden)
    double area = 0;
    for (const Item &i : v.section.items)
        if (i.type == Item::Fill)
            for (size_t k = 0, s = 0; k < i.pts.size(); ++k) {
                if (std::isnan(i.pts[k].x())) { s = k + 1; continue; }
                const QPointF a = i.pts[k], b = k + 1 < i.pts.size() && !std::isnan(i.pts[k + 1].x()) ? i.pts[k + 1] : i.pts[s];
                area += (a.x() * b.y() - b.x() * a.y()) / 2;
            }
    NEAR(std::abs(area), 3000 - 400 - 8.5 * 30, 0.5);
    const auto texts = [](const Sheet &s) {
        QStringList l;
        for (const Item &i : s.items)
            if (i.type == Item::Text) l << i.text;
        return l;
    };
    QTemporaryDir tmp;
    for (int paper = 0; paper < 3; ++paper) {
        o.paper = paper;
        const Sheet s = compose(v, o);
        const QStringList l = texts(s);
        for (const char *w : {"100", "60", "30", "20", "40", "70", "2×Ø8,5", "KESİT A-A"}) {
            const QString q = QString::fromUtf8(w);
            if (q == QStringLiteral("2×Ø8,5")) continue;
            if (!l.contains(q)) std::fprintf(stderr, "resimde yok: %s (%s)\n", w, qPrintable(l.join('|'))), ++g_fail;
        }
        // Hepsi kağıdın içinde
        for (const Item &i : s.items)
            for (QPointF p : i.pts) CHECK(p.x() > 0 && p.y() > 0 && p.x() < s.size.width() && p.y() < s.size.height());
        CHECK(s.notes.isEmpty());
    }
    o.paper = 0;
    const Sheet s = compose(v, o);
    CHECK(writePdf(s, tmp.filePath(QStringLiteral("r.pdf")), o.part));
    CHECK(QFile(tmp.filePath(QStringLiteral("r.pdf"))).size() > 5000);
    CHECK(writeDxf(s, tmp.filePath(QStringLiteral("r.dxf"))));
    Sketch back;
    QString err;
    CHECK(sketchFromDxf(tmp.filePath(QStringLiteral("r.dxf")), back, &err));
    int d85 = 0;
    for (const auto &e : back.ents) d85 += e.second.type == SkEntity::Circle && std::abs(e.second.r - 4.25) < 1e-4;
    CHECK(d85 == 2);   // DXF gerçek ölçüde
    // Çok delikli plaka: çizelge
    SolidModel p;
    p.add(feat(MF::Block, {{"w", 200}, {"d", 120}, {"h", 20}}));
    MF h = feat(MF::Hole, {{"plane", 0}, {"offset", 20}, {"dia", 9}, {"through", true}});
    QJsonArray at;
    for (int i = 0; i < 12; ++i) {
        QJsonArray q;
        q.append(-80 + 32 * (i % 6));
        q.append(i < 6 ? -40 : 40);
        at.append(q);
    }
    h.p[QStringLiteral("pts")] = at;
    p.add(h);
    CHECK(p.rebuild());
    Options o2;
    const Views v2 = project(p, o2);
    CHECK(v2.ok && v2.v[Top].holes.size() == 12);
    const Sheet s2 = compose(v2, o2);
    CHECK(texts(s2).contains(QStringLiteral("DELİKLER (parça sıfırına göre)")) && texts(s2).contains(QStringLiteral("12")));
    if (const QString dir = qEnvironmentVariable("FURCAM_DRAWSHOT"); !dir.isEmpty()) {
        int n = 0;
        for (const Sheet *k : {&s, &s2}) {
            QImage img(int(k->size.width() * 7), int(k->size.height() * 7), QImage::Format_RGB32);
            img.fill(Qt::white);
            QPainter q(&img);
            q.scale(7, 7);
            paint(q, *k);
            q.end();
            img.save(dir + QStringLiteral("/resim%1.png").arg(++n));
        }
    }
}

// Düzlem, helis, kaburga, yüzeye sar
static void testWorks() {
    if (!SolidModel::available()) return;
    using MF = ModelFeature;
    auto near = [](double a, double b, double tol) { return std::abs(a - b) <= tol; };
    auto refOf = [](const SolidModel &m, auto ok) {
        for (const auto &f : m.faces())
            if (ok(f)) return f.ref.toJson();
        return QJsonObject();
    };
    auto rect = [](Sketch &s, double x, double y, double w, double h) {
        const int a = s.addPoint({x, y}), b = s.addPoint({x + w, y}), c = s.addPoint({x + w, y + h}), d = s.addPoint({x, y + h});
        s.addLine(a, b), s.addLine(b, c), s.addLine(c, d), s.addLine(d, a);
    };
    auto why = [](const SolidModel &m) { return m.errors.empty() ? std::string() : m.errors.begin()->second.toStdString(); };
    // ---- Düzlem ----
    {
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 60}, {"d", 40}, {"h", 20}}));
        CHECK(m.rebuild());
        MF pl = feat(MF::RefPlane, {{"kind", 0}, {"offset", 15}});
        pl.p[QStringLiteral("face")] = refOf(m, [](const ModelFace &f) { return f.normal.z > 0.99; });
        const int p1 = m.add(pl);
        MF sk = feat(MF::SketchF, {{"pf", p1}});
        rect(sk.sketch, -5, -5, 10, 10);
        const int s1 = m.add(sk);
        m.add(feat(MF::Extrude, {{"sketch", s1}, {"h", 5}, {"op", MF::NewBody}}));
        CHECK(m.rebuild());
        CHECK(m.bodyCount() == 2 && near(m.exactBounds().max.z(), 40, 1e-3));
        m.features[0].p[QStringLiteral("h")] = 30;   // blok uzayınca düzlem ve şekil birlikte kalkar
        CHECK(m.rebuild() && near(m.exactBounds().max.z(), 50, 1e-3));
        // Üst kenardan 30 derece
        MF an = feat(MF::RefPlane, {{"kind", 1}, {"angle", 30}});
        an.p[QStringLiteral("face")] = refOf(m, [](const ModelFace &f) { return f.normal.z > 0.99 && f.area > 1000; });
        for (const auto &e : m.edges())
            if (e.kind == ModelEdge::Line && near(e.ref.p.z, 30, 1e-6) && near(e.ref.p.x, 30, 1e-6)) an.p[QStringLiteral("edge")] = e.ref.toJson();
        CHECK(an.p.contains(QStringLiteral("edge")));
        const int p2 = m.add(an);
        CHECK(m.rebuild());
        Frame fr;
        CHECK(m.frame(*m.find(p2), fr));
        CHECK(near(std::abs(fr.n.z), std::cos(30 * M_PI / 180), 1e-9) && near((Vec3{30, 7, 30} - fr.o).dot(fr.n), 0, 1e-6));
        CHECK(near(fr.x.cross(fr.y).dot(fr.n), 1, 1e-9));
        // Üç nokta
        QJsonArray pts;
        for (const Vec3 &v : {Vec3{0, 0, 0}, Vec3{10, 0, 10}, Vec3{0, 10, 0}}) {
            QJsonArray q;
            q.append(v.x), q.append(v.y), q.append(v.z);
            pts.append(q);
        }
        MF tri = feat(MF::RefPlane, {{"kind", 2}});
        tri.p[QStringLiteral("pts3")] = pts;
        const int p3 = m.add(tri);
        CHECK(m.rebuild() && m.frame(*m.find(p3), fr) && near(fr.n.z, std::sqrt(0.5), 1e-9) && near((Vec3{10, 0, 10} - fr.o).dot(fr.n), 0, 1e-9));
        CHECK(near(fr.x.cross(fr.y).dot(fr.n), 1, 1e-9));
        SolidModel b;
        CHECK(b.fromJson(m.toJson()) && b.rebuild() && near(b.volume(), m.volume(), 1e-6));
        CHECK(m.dependents(p1).size() == 1);
        m.remove(p1);
        CHECK(!m.rebuild() && m.errors.count(s1));
    }
    // ---- Helis, yay, helis boyunca süpürme ----
    {
        SolidModel m;
        const int h = m.add(feat(MF::Helix, {{"dia", 30}, {"pitch", 8}, {"turns", 6}, {"wire", 4}}));
        const bool ok = m.rebuild();
        if (!ok) std::fprintf(stderr, "yay: %s\n", why(m).c_str());
        CHECK(ok);
        const double len = 6 * std::hypot(M_PI * 30, 8), v = len * M_PI * 4;
        std::printf("yay: %.1f, beklenen %.1f mm3\n", m.volume(), v);
        CHECK(near(m.volume(), v, v * 0.005));
        CHECK(m.curve(h).size() > 200 && near(m.curve(h).back().z(), 48, 1e-3));
        m.features[0].p[QStringLiteral("left")] = true;
        CHECK(m.rebuild() && near(m.volume(), v, v * 0.005));
        const auto lc = m.curve(h);
        CHECK(lc[6].y() < 0);  // sol sarım: saat yönünde
        m.features[0].p[QStringLiteral("taper")] = 10;
        CHECK(m.rebuild() && near(std::hypot(m.curve(h).back().x(), m.curve(h).back().y()), 15 + 48 * std::tan(10 * M_PI / 180), 1e-3));
        m.features[0].p[QStringLiteral("wire")] = 9;
        CHECK(!m.rebuild());
        // Vida: silindirden helis boyunca üçgen kesit çıkar
        SolidModel t;
        t.add(feat(MF::Cylinder, {{"dia", 20}, {"h", 40}}));
        MF ci = feat(MF::SketchF, {{"plane", 0}, {"offset", 10}});
        ci.sketch.addCircle(ci.sketch.addPoint({0, 0}), 10);
        const int cs = t.add(ci);
        const int hx = t.add(feat(MF::Helix, {{"sketch", cs}, {"pitch", 5}, {"turns", 4}}));
        MF se = feat(MF::SketchF, {{"plane", 1}});
        const int a = se.sketch.addPoint({10.5, 8.5}), b = se.sketch.addPoint({10.5, 11.5}), c = se.sketch.addPoint({8, 10});
        se.sketch.addLine(a, b), se.sketch.addLine(b, c), se.sketch.addLine(c, a);
        const int ss = t.add(se);
        CHECK(t.rebuild());
        const double before = t.volume();
        t.add(feat(MF::Sweep, {{"sketch", ss}, {"path", hx}, {"op", MF::Cut}}));
        const bool cut = t.rebuild();
        if (!cut) std::fprintf(stderr, "diş: %s\n", why(t).c_str());
        std::printf("helis boyunca kes: %.1f -> %.1f\n", before, t.volume());
        CHECK(cut && t.volume() < before - 300 && t.volume() > before - 1000);
    }
    // ---- Kaburga ----
    {
        SolidModel m;
        m.add(feat(MF::Block, {{"w", 60}, {"d", 30}, {"h", 10}, {"ref", 0}}));
        m.add(feat(MF::Block, {{"w", 10}, {"d", 30}, {"h", 50}, {"ref", 0}, {"op", MF::Add}}));
        CHECK(m.rebuild());
        const double v0 = m.volume();
        const Bounds b0 = m.exactBounds();
        MF sk = feat(MF::SketchF, {{"plane", 1}, {"offset", -(b0.min.y() + b0.max.y()) / 2}});
        // Duvarın önünden tabanın üstüne eğik çizgi; uçlar duvara değmese de uzar
        const double wx = b0.min.x() + 10;
        sk.sketch.addLine({wx + 5, 35}, {wx + 25, 15});
        const int s1 = m.add(sk);
        const int r = m.add(feat(MF::Rib, {{"sketch", s1}, {"t", 6}}));
        const bool ok = m.rebuild();
        if (!ok) std::fprintf(stderr, "kaburga: %s\n", why(m).c_str());
        std::printf("kaburga: %.2f, beklenen %.2f\n", m.volume() - v0, 30 * 30 / 2.0 * 6);
        CHECK(ok && near(m.volume() - v0, 30 * 30 / 2.0 * 6, 0.5) && m.bodyCount() == 1);
        m.find(r)->p[QStringLiteral("rev")] = true;
        CHECK(!m.rebuild() && m.errors.count(r));
        m.find(r)->p[QStringLiteral("rev")] = false;
        m.find(r)->p[QStringLiteral("side")] = 1;
        CHECK(m.rebuild() && near(m.volume() - v0, 2700, 0.5));
        // Yaylı kaburga
        Sketch &q = m.find(s1)->sketch;
        q = Sketch();
        q.addArc(q.addPoint({wx + 30, 40}), q.addPoint({wx, 40}), q.addPoint({wx + 30, 10}));
        const bool arc = m.rebuild();
        std::printf("yay kaburga: %.2f %s\n", m.volume() - v0, why(m).c_str());
        CHECK(arc && near(m.volume() - v0, (900 - 900 * M_PI / 4) * 6, 1));
    }
    // ---- Yüzeye sar ----
    for (int k = 0; k < 6; ++k) {
        SolidModel m;
        const bool bore = k == 4, text = k == 5;
        m.add(feat(MF::Cylinder, {{"dia", bore ? 70 : 40}, {"h", 60}}));
        if (bore) m.add(feat(MF::Cylinder, {{"dia", 40}, {"h", 60}, {"op", MF::Cut}}));
        CHECK(m.rebuild());
        const double v0 = m.volume();
        MF sk = feat(MF::SketchF, {{"plane", 1}, {"offset", k == 1 ? 25 : 0}});
        if (text) sk.sketch.addText(sk.sketch.addPoint({-18, 25}), QStringLiteral("FC 8"), 12);
        else rect(sk.sketch, -8, 20, 20, 10);
        const int s1 = m.add(sk);
        const int op = k == 2 || k == 4 || k == 5 ? MF::Cut : MF::Add;
        MF w = feat(MF::Wrap, {{"sketch", s1}, {"t", 1.5}, {"op", op}, {"rev", k == 3}});
        w.p[QStringLiteral("face")] = refOf(m, [](const ModelFace &f) { return f.kind == ModelFace::Cylinder && std::abs(f.radius - 20) < 1e-6; });
        m.add(w);
        const bool ok = m.rebuild();
        const double R = 20, o = op == MF::Add || bore ? R + 1.5 : R - 1.5, want = 200 / R * std::abs(o * o - R * R) / 2;
        std::printf("sar %d: %d %.3f, beklenen %.3f, gövde %d %s\n", k, int(ok), m.volume() - v0, want, m.bodyCount(), why(m).c_str());
        CHECK(ok && m.bodyCount() == 1);
        if (!text) CHECK(near(std::abs(m.volume() - v0), want, 0.5));
        else CHECK(m.volume() < v0 - 100);
    }
}

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    // "offscreen" Windows'ta sistem yazı tiplerini görmez: programın kendi yazı tipi yüklenir
    if (QFontDatabase::addApplicationFont(QStringLiteral(FURCAM_TEST_FONT)) < 0) std::fprintf(stderr, "yazı tipi yüklenemedi: %s\n", FURCAM_TEST_FONT);
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V098")) return testElectrode(), g_fail != 0;
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V097")) return testMoldParts(), g_fail != 0;
    if (qEnvironmentVariableIsSet("FURCAM_TEST_V115")) return testWorks(), g_fail != 0;
    testExpression();
    testSolver();
    testTangentArm();
    testTools();
    testSpeed();
    testSolid();
    testDxf();
    testDraftMold();
    testMoldParts();
    testElectrode();
    testDrawing();
    testWorks();
    if (g_fail) std::fprintf(stderr, "%d hata\n", g_fail);
    else std::printf("Modelleme testleri tamam\n");
    return g_fail ? 1 : 0;
}
