// Tezgah gövdeleri (.tzg), kumanda ekranları ve tuşları (kumanda.js)
#include "MachineBody.h"
#include "MachineControl.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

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

// Yürüyen parçalar strokun her yerinde birbirinin içine girmez: üçgen üçgene kesişim aranır
namespace clash {
struct Tri { QVector3D v[3], lo, hi; };
struct Set {
    std::vector<Tri> t;
    QHash<quint64, std::vector<int>> grid;
};
constexpr float kCell = 40;
quint64 key(int x, int y, int z) { return quint64(x + 1000) << 40 | quint64(y + 1000) << 20 | quint64(z + 1000); }
template <class F> void cells(const QVector3D &lo, const QVector3D &hi, F f) {
    const auto c = [](float v) { return int(std::floor(v / kCell)); };
    for (int x = c(lo.x()); x <= c(hi.x()); ++x)
        for (int y = c(lo.y()); y <= c(hi.y()); ++y)
            for (int z = c(lo.z()); z <= c(hi.z()); ++z) f(key(x, y, z));
}
Set gather(const Body &b, const QString &group, float door) {
    Set s;
    for (const auto &p : b.parts) {
        if (p.group != group) continue;
        const QMatrix4x4 m = p.placed(door);
        for (const auto &q : p.mesh.triangles) {
            Tri t{{m.map(q.v[0]), m.map(q.v[1]), m.map(q.v[2])}, {}, {}};
            for (int a = 0; a < 3; ++a) {
                t.lo[a] = std::min({t.v[0][a], t.v[1][a], t.v[2][a]});
                t.hi[a] = std::max({t.v[0][a], t.v[1][a], t.v[2][a]});
            }
            s.t.push_back(t);
        }
    }
    for (int i = 0; i < int(s.t.size()); ++i) cells(s.t[size_t(i)].lo, s.t[size_t(i)].hi, [&](quint64 k) { s.grid[k].push_back(i); });
    return s;
}
// Kenar üçgeni deler mi: iki ucu da yüzeyden en az 0,7 mm uzakta (değen yüzler sayılmaz)
bool pierce(const QVector3D &a, const QVector3D &b, const Tri &t, QVector3D &at) {
    const QVector3D e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0], n = QVector3D::crossProduct(e1, e2).normalized();
    const float da = QVector3D::dotProduct(a - t.v[0], n), db = QVector3D::dotProduct(b - t.v[0], n);
    if (da * db >= 0 || std::min(std::abs(da), std::abs(db)) < 0.7f) return false;
    at = a + (b - a) * (da / (da - db));
    for (int k = 0; k < 3; ++k)
        if (QVector3D::dotProduct(QVector3D::crossProduct(t.v[(k + 1) % 3] - t.v[k], at - t.v[k]), n) < 0) return false;
    return true;
}
// a grubu d kadar kayınca s ile kesişen yerler (a'nın kendi ölçüsünde değil, s'nin yerinde)
std::vector<QVector3D> hits(const Set &a, const QVector3D &d, const Set &s) {
    std::vector<QVector3D> out;
    std::vector<int> stamp(s.t.size(), -1);
    for (int i = 0; i < int(a.t.size()); ++i) {
        Tri t = a.t[size_t(i)];
        for (auto &v : t.v) v += d;
        t.lo += d, t.hi += d;
        cells(t.lo, t.hi, [&](quint64 k) {
            const auto it = s.grid.constFind(k);
            if (it == s.grid.constEnd()) return;
            for (int j : *it) {
                if (std::exchange(stamp[size_t(j)], i) == i) continue;
                const Tri &o = s.t[size_t(j)];
                if (t.lo.x() > o.hi.x() || t.lo.y() > o.hi.y() || t.lo.z() > o.hi.z() || t.hi.x() < o.lo.x() || t.hi.y() < o.lo.y() || t.hi.z() < o.lo.z()) continue;
                QVector3D p;
                for (int e = 0; e < 3; ++e)
                    if (pierce(t.v[e], t.v[(e + 1) % 3], o, p) || pierce(o.v[e], o.v[(e + 1) % 3], t, p)) {
                        out.push_back(p);
                        break;
                    }
            }
        });
    }
    return out;
}
struct Axis { float lo, hi; };
}  // namespace clash

// Freze: kızak Y'de, tabla ve divizör X Y'de, kafa Z'de yürür. Kafanın divizöre çarpması tezgahta da olur, aranmaz
static void testMillClash() {
    const auto b = machine::body("wellon");
    int bad = 0;
    for (float door : {0.0f, 1.0f}) {
        const auto g = [&](const char *n) { return clash::gather(*b, n, door); };
        const clash::Set base = g("base"), column = g("column"), saddle = g("saddle"), table = g("table"), div = g("divizor"), head = g("head");
        const auto look = [&](const char *what, const clash::Set &a, const QVector3D &d, const clash::Set &s) {
            Bounds box;
            int n = 0;
            for (const QVector3D &p : clash::hits(a, d, s)) box.expand(p), ++n;
            if (!n) return;
            ++bad;
            std::printf("wellon iç içe: %s kapı %.0f kayma %.0f %.0f %.0f: %d yer, x %.0f..%.0f y %.0f..%.0f z %.0f..%.0f\n", what, double(door), double(d.x()), double(d.y()), double(d.z()), n, double(box.min.x()), double(box.max.x()), double(box.min.y()), double(box.max.y()), double(box.min.z()), double(box.max.z()));
        };
        for (float y : {-300.0f, 0.0f, 300.0f}) {
            look("kızak - gövde", saddle, {0, y, 0}, base);
            look("kızak - kolon", saddle, {0, y, 0}, column);
            for (float x : {-550.0f, 0.0f, 550.0f}) {
                const QVector3D d(x, y, 0);
                look("tabla - gövde", table, d, base), look("tabla - kolon", table, d, column);
                look("divizör - gövde", div, d, base), look("divizör - kolon", div, d, column);
                if (y == 0) look("tabla - kızak", table, d, saddle);
                for (float z : {-140.0f, 0.0f, 460.0f}) look("kafa - tabla", head, QVector3D(0, 0, z) - d, table);
            }
            for (float z : {-140.0f, 0.0f, 460.0f}) look("kafa - kızak", head, {0, -y, z}, saddle);
        }
        for (float z : {-140.0f, 0.0f, 150.0f, 300.0f, 460.0f}) look("kafa - gövde", head, {0, 0, z}, base), look("kafa - kolon", head, {0, 0, z}, column);
    }
    CHECK(bad == 0);
}

// allow: bilerek içinden geçilen yerler (alt kolun tank arkasındaki sızdırmazlığı), gövde ölçüsünde
static void testClash(const char *id, bool table, clash::Axis X, clash::Axis Y, clash::Axis Z, float uv, const std::vector<Bounds> &allow) {
    const auto b = machine::body(id);
    int bad = 0;
    for (float door : {0.0f, 1.0f}) {
        const clash::Set base = clash::gather(*b, "base", door), tabla = clash::gather(*b, "tabla", door), low = clash::gather(*b, "low", door), up = clash::gather(*b, "up", door), head = clash::gather(*b, "head", door);
        const auto look = [&](const char *what, const clash::Set &a, const QVector3D &d, const clash::Set &s, const QVector3D &off = {}) {
            Bounds box;
            int n = 0;
            for (const QVector3D &p : clash::hits(a, d, s)) {
                const QVector3D q = p + off;
                bool ok = false;
                for (const Bounds &w : allow) ok = ok || (q.x() >= w.min.x() && q.x() <= w.max.x() && q.y() >= w.min.y() && q.y() <= w.max.y() && q.z() >= w.min.z() && q.z() <= w.max.z());
                if (!ok) box.expand(q), ++n;
            }
            if (!n) return;
            ++bad;
            std::printf("%s iç içe: %s kapı %.0f kayma %.0f %.0f %.0f: %d yer, x %.0f..%.0f y %.0f..%.0f z %.0f..%.0f\n", id, what, double(door), double(d.x()), double(d.y()), double(d.z()), n, double(box.min.x()), double(box.max.x()), double(box.min.y()), double(box.max.y()), double(box.min.z()), double(box.max.z()));
        };
        for (float x : {X.lo, 0.0f, X.hi})
            for (float y : {Y.lo, 0.0f, Y.hi}) {
                const QVector3D xy(x, y, 0);
                if (table) look("tabla - gövde", tabla, xy, base), look("alt kol - tabla", low, -xy, tabla, xy);
                else look("alt kol - gövde", low, xy, base), look("kafa sacı - gövde", head, xy, base);
                for (float z : {Z.lo, 0.0f, Z.hi})
                    for (float u : {-uv, 0.0f, uv})
                        for (float v : {-uv, 0.0f, uv}) {
                            const QVector3D k(u, v, z);
                            if (table) {
                                look("kafa - tabla", up, k - xy, tabla, xy);
                                if (x == 0 && y == 0) look("kafa - gövde", up, k, base), look("kafa - alt kol", up, k, low);
                            } else {
                                look("kafa - gövde", up, xy + k, base);
                                if (x == 0 && y == 0) look("kafa - kafa sacı", up, k, head);
                                if (x == 0 && y == 0) look("kafa - alt kol", up, k, low);
                            }
                        }
            }
    }
    CHECK(bad == 0);
}

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    testBody("wellon", {"base", "column", "saddle", "table", "divizor", "head"}, MachineControl::Mill);
    testBody("smec", {"base", "bolme", "cz", "cx", "tail"}, MachineControl::Lathe);
    testBody("sodick", {"base", "tabla", "low", "up"}, MachineControl::Wire);
    testBody("fx30", {"base", "head", "low", "up"}, MachineControl::Wire);
    testMillClash();
    // Alt kol tankın arkasından sızdırmazlığın içinden geçer
    const auto seal = [](float x, float dx, float y0, float y1) {
        Bounds w;
        w.expand({x - dx - 60, y0, 725});
        w.expand({x + dx + 60, y1, 895});
        return std::vector<Bounds>{w};
    };
    testClash("sodick", true, {-175, 175}, {-125, 125}, {-39, 180}, 40, seal(565, 175, 690, 1000));
    testClash("fx30", false, {-375, 375}, {-250, 250}, {-59, 290}, 100, seal(850, 375, 1060, 1810));
    testButtons();
    std::printf(g_fail ? "%d HATA\n" : "Tezgah testleri geçti\n", g_fail);
    return g_fail ? 1 : 0;
}
