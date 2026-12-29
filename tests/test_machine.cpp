// Tezgah gövdeleri (.tzg), kumanda ekranları ve tuşları (kumanda.js)
#include "MachineBody.h"
#include "MachineControl.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QPainter>
#include <cmath>
#include <cstdio>
#include <cstring>

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { ++g_fail; std::printf("HATA %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

using machine::Body;

static int colorsIn(const QImage &im) {
    QSet<QRgb> s;
    for (int y = 0; y < im.height(); y += 3)
        for (int x = 0; x < im.width(); x += 3) s.insert(im.pixel(x, y));
    return int(s.size());
}

static MachineControl::Setup setup(MachineControl::Kind k) {
    MachineControl::Setup s;
    s.kind = k;
    if (k == MachineControl::Mill) {
        s.axes = {"X", "Y", "Z", "A"};
        s.home = {{"X", 0.0}, {"Y", 0.0}, {"Z", 380.0}, {"A", 0.0}};
        s.limit = {{"X", QVariantList{-550, 550}}, {"Y", QVariantList{-300, 300}}, {"Z", QVariantList{-220, 380}}};
        s.machineZero = {{"Z", 380.0}};
    } else if (k == MachineControl::Lathe) {
        s.axes = {"X", "Z"};
        s.home = {{"X", 260.0}, {"Z", 200.0}};
        s.limit = {{"X", QVariantList{-10, 260}}, {"Z", QVariantList{-300, 200}}};
    } else {
        s.axes = {"X", "Y", "U", "V"};
        s.home = {{"X", 0.0}, {"Y", 0.0}, {"U", 0.0}, {"V", 0.0}};
        s.limit = {{"X", QVariantList{-175, 175}}, {"Y", QVariantList{-125, 125}}};
        s.rapid = 900;
        s.jog = 600;
    }
    return s;
}

static void testBody(const char *id, const QStringList &groups, MachineControl::Kind kind) {
    QElapsedTimer t;
    t.start();
    const auto b = machine::body(id);
    const double ms = double(t.nsecsElapsed()) / 1e6;
    CHECK(b->parts.size() > 5);
    CHECK(b->faces.size() > 5);
    size_t tri = 0;
    int live = 0, lamps = 0;
    QSet<QString> seen;
    for (const auto &p : b->parts) {
        CHECK(!p.mesh.empty());
        CHECK(p.mesh.colors.size() == p.mesh.triangles.size());
        CHECK(p.mesh.vnormals.size() == p.mesh.triangles.size() * 3);
        CHECK(groups.contains(p.group));
        seen << p.group;
        tri += p.mesh.triangles.size();
        if (p.tag == "isik") ++lamps;
    }
    for (const QString &g : groups) CHECK(seen.contains(g));
    CHECK(lamps > 0 || !strcmp(id, "sodick"));  // VZ300L içinde çalışma lambası yok
    CHECK(b->box.min.z() > -60 && b->box.max.z() > 1500 && b->box.max.z() < 3500);
    CHECK(b->panel.height > 50 && b->whole.height > 500);
    MachineControl c(setup(kind));
    CHECK(c.ok());
    c.setProgram("O1\nG0 X10. Y0.\nG1 X20. F100\nM30\n", "O0001", {{true, 0, 0, 10, 0}, {false, 10, 0, 20, 0}});
    c.sync({{"cur", 2}, {"at", 1}, {"part", 0.5}});
    const QByteArray out = qgetenv("FURCAM_KUMANDA_RESIM");
    double worst = 0, screen = 0;
    int regions = 0;
    for (const auto &f : b->faces) {
        CHECK(f.w > 0 && f.h > 0);
        if (f.live.isEmpty()) {
            CHECK(!f.image.isNull());
            continue;
        }
        ++live;
        std::vector<MachineControl::Region> r;
        t.start();
        const QImage im = c.draw(f.live, QSizeF(f.w, f.h), f.scale, r);
        const double ms = double(t.nsecsElapsed()) / 1e6;
        worst = std::max(worst, ms);
        if (f.glow) screen = std::max(screen, ms);
        regions += int(r.size());
        CHECK(colorsIn(im) > 1);
        if (!out.isEmpty()) im.save(QString::fromLocal8Bit(out) + "/" + id + "-" + f.live + ".png");
    }
    CHECK(live >= 2);
    CHECK(regions > 20);
    std::printf("%s: %zu üçgen, %zu parça, %zu yüz (%d canlı, %d tuş), okuma %.0f ms, en uzun çizim %.1f ms, ekran %.1f ms\n", id, tri, b->parts.size(), b->faces.size(), live, regions, ms, worst, screen);
}

static void testButtons() {
    MachineControl c(setup(MachineControl::Mill));
    QStringList sent;
    QObject::connect(&c, &MachineControl::command, [&](const QString &s) { sent << s; });
    c.setProgram("O1\nG0 X10. Y0.\nG1 X20. F100\nM30\n", "O0001", {{true, 0, 0, 10, 0}, {false, 10, 0, 20, 0}});
    c.press("start");
    CHECK(sent == QStringList{"start"});
    c.setRunning(true);
    c.press("jog:X+");  // çalışırken elle hareket yok
    CHECK(!c.tick(0.1));
    c.press("hold");
    CHECK(sent.last() == "hold");
    c.setRunning(false);
    const double x = c.axis("X");
    c.press("jog:X+");
    for (int i = 0; i < 10; ++i) c.tick(0.05);
    CHECK(c.axis("X") > x + 1);
    CHECK(c.manual());
    c.release();
    const double y = c.axis("X");
    c.tick(0.1);
    CHECK(c.axis("X") == y);
    c.press("jog:X+");  // strok sonunda durur
    for (int i = 0; i < 2000; ++i) c.tick(0.05);
    CHECK(c.axis("X") <= 550.001);
    c.release();
    c.press("reset");
    CHECK(sent.last() == "reset");
    c.sync({{"ax", QVariantMap{{"X", 12.5}, {"Y", 3.0}, {"Z", 5.0}, {"A", 0.0}}}, {"cur", 2}});
    CHECK(std::abs(c.axis("X") - 12.5) < 1e-9);
    CHECK(!c.manual());
    c.press("door");
    CHECK(sent.last() == "door");
    const int n = int(sent.size());
    c.press("estop");
    c.press("start");  // acil stopta başlamaz
    CHECK(!sent.mid(n).contains("start"));
}

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    testBody("wellon", {"base", "column", "saddle", "table", "head"}, MachineControl::Mill);
    testBody("smec", {"base", "bolme", "cz", "cx", "tail"}, MachineControl::Lathe);
    testBody("sodick", {"base", "low", "up"}, MachineControl::Wire);
    testBody("fx30", {"base", "low", "up"}, MachineControl::Wire);
    testButtons();
    std::printf(g_fail ? "%d HATA\n" : "Tezgah testleri geçti\n", g_fail);
    return g_fail ? 1 : 0;
}
