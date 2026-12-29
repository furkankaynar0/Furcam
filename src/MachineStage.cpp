#include "MachineStage.h"
#include "MachineBody.h"
#include "MachineParts.h"

#include <cmath>

using machine::BodyBase;
using machine::BodyFace;
using machine::BodyPart;

namespace {
// Işın ile ağın en yakın kesişimi (birim yönde uzaklık); yoksa sonsuz
float hitMesh(const Mesh &m, const QVector3D &o, const QVector3D &d) {
    float best = INFINITY;
    for (const Triangle &t : m.triangles) {
        const QVector3D e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0], p = QVector3D::crossProduct(d, e2);
        const float det = QVector3D::dotProduct(e1, p);
        if (std::abs(det) < 1e-9f) continue;
        const QVector3D s = o - t.v[0];
        const float u = QVector3D::dotProduct(s, p) / det;
        if (u < 0 || u > 1) continue;
        const QVector3D q = QVector3D::crossProduct(s, e1);
        const float v = QVector3D::dotProduct(d, q) / det;
        if (v < 0 || u + v > 1) continue;
        if (const float k = QVector3D::dotProduct(e2, q) / det; k > 0) best = std::min(best, k);
    }
    return best;
}
}  // namespace

MachineStage::MachineStage(Viewer *view, const QString &body, const MachineControl::Setup &setup, QObject *parent)
    : QObject(parent), m_view(view), m_body(machine::body(body)), m_control(setup) {
    m_timer.setInterval(33);
    connect(&m_timer, &QTimer::timeout, this, &MachineStage::step);
    connect(&m_control, &MachineControl::command, this, [this](const QString &c) {
        if (c == QLatin1String("door")) setDoor(!doorOpen());
        else emit command(c);
    });
}

bool MachineStage::ok() const { return !m_body->parts.empty() && m_control.ok(); }

void MachineStage::attach(std::vector<Mesh> own) {
    m_first = int(own.size());
    for (const BodyPart &p : m_body->parts) own.push_back(p.mesh);
    m_view->setParts(std::move(own));
    std::vector<Viewer::Face> faces;
    for (const BodyFace &f : m_body->faces) {
        Viewer::Face v;
        v.w = f.w;
        v.h = f.h;
        v.image = f.image;
        v.glow = f.glow;
        faces.push_back(std::move(v));
    }
    m_view->setFaces(std::move(faces));
    m_regions.assign(m_body->faces.size(), {});
    for (size_t i = 0; i < m_body->parts.size(); ++i) {
        const int n = m_first + int(i);
        m_view->setPartOwn(n);
        if (m_body->parts[i].glass > 0) m_view->setPartGlass(n, m_body->parts[i].glass);
        else if (m_body->parts[i].cover) m_view->setPartShadow(n, false);  // kabin içi aydınlık kalsın
    }
    m_sig.clear();
    m_lampKey.clear();
    m_seen = -1;
    m_view->setPressHook([this](Viewer::Press w, const QVector3D &o, const QVector3D &d) { return press(w, o, d); });
    m_clock.start();
    m_timer.start();
    place();
    refresh(true);
}

void MachineStage::detach() {
    if (m_first < 0) return;
    m_first = -1;
    m_timer.stop();
    m_view->setPressHook({});
}

QMatrix4x4 MachineStage::placeOf(const BodyBase &b) const { return m_groups.value(b.group) * b.placed(m_door); }

bool MachineStage::shown(const BodyBase &b) const { return m_mode != Inside || !(b.cover || b.panel); }

void MachineStage::move(const QString &group, const QMatrix4x4 &m) {
    QMatrix4x4 &g = m_groups[group];
    if (g == m) return;
    g = m;
    if (m_first < 0) return;
    for (size_t i = 0; i < m_body->parts.size(); ++i)
        if (m_body->parts[i].group == group) m_view->setPartTransform(m_first + int(i), placeOf(m_body->parts[i]));
    for (size_t i = 0; i < m_body->faces.size(); ++i)
        if (const BodyFace &f = m_body->faces[i]; f.group == group) m_view->setFacePlace(int(i), placeOf(f) * f.local, shown(f));
}

void MachineStage::hide(const QString &group, bool back, bool below) { m_hide[group] = {back, below}; }

void MachineStage::place() {
    if (m_first < 0) return;
    for (size_t i = 0; i < m_body->parts.size(); ++i) {
        const BodyPart &p = m_body->parts[i];
        const int n = m_first + int(i);
        const auto h = m_mode == Inside ? m_hide.value(p.group) : QPair<bool, bool>();
        m_view->setPartTransform(n, placeOf(p));
        m_view->setPartVisible(n, shown(p));
        m_view->setPartHide(n, h.first, h.second);
    }
    for (size_t i = 0; i < m_body->faces.size(); ++i) m_view->setFacePlace(int(i), placeOf(m_body->faces[i]) * m_body->faces[i].local, shown(m_body->faces[i]));
}

void MachineStage::setView(View v, bool fly) {
    m_mode = v;
    place();
    if (fly && m_first >= 0) {
        if (v == Inside) {
            if (onInside) onInside();
        } else {
            const machine::BodyView &c = v == Whole ? m_body->whole : m_body->panel;
            const QMatrix4x4 &g = m_groups[QStringLiteral("base")];
            const float aspect = float(m_view->width()) / float(std::max(1, m_view->height())), need = v == Whole ? 1.45f : 1.05f;
            const float h = float(c.height) * (v == Panel ? 1.16f : 1.0f) * std::max(1.0f, need / std::max(0.2f, aspect));
            // kumanda, üstteki düğme çubuğunun altında kalmasın
            const QVector3D up = v == Panel ? QVector3D(0, 0, h * 0.09f) : QVector3D();
            m_view->setCamera(g.map(c.at) + up, g.mapVector(c.dir), h);
        }
    }
    refresh(true);
    emit viewChanged(int(v));
}

void MachineStage::setDoor(bool open) {
    if (doorOpen() == open) return;
    m_doorTo = open ? 1.0f : 0.0f;
    emit doorChanged(open);
}

void MachineStage::setRunning(bool on) {
    m_control.setRunning(on);
    refresh();
}

void MachineStage::sync(const QVariantMap &state) {
    m_control.sync(state);
    refresh();
}

double MachineStage::feedFactor() const { return ok() ? m_control.value(QStringLiteral("ovr")).toDouble() / 100 : 1; }
bool MachineStage::single() const { return m_control.value(QStringLiteral("single")).toBool(); }

// Aydınlatma ve ışıklı kule: durum değişince rengi değişir
void MachineStage::lamps() {
    const auto is = [this](const char *n) { return m_control.value(QLatin1String(n)).toBool(); };
    const bool on = is("on"), alarm = !m_control.value(QStringLiteral("alarm")).toString().isEmpty(), run = is("run");
    const bool lit[4] = {on && is("light"), on && run, on && !run && !alarm, on && alarm};  // ışık, yeşil, sarı, kırmızı
    QString key;
    for (bool b : lit) key += b ? QLatin1Char('1') : QLatin1Char('0');
    if (key == m_lampKey) return;
    const QString before = std::exchange(m_lampKey, key);
    static const QStringList tags{QStringLiteral("isik"), QStringLiteral("kule0"), QStringLiteral("kule1"), QStringLiteral("kule2")};
    for (size_t i = 0; i < m_body->parts.size(); ++i) {
        const int t = int(tags.indexOf(m_body->parts[i].tag));
        if (t < 0 || (before.size() == 4 && before[t] == key[t])) continue;
        Mesh m = m_body->parts[i].mesh;
        for (QVector3D &c : m.colors) {
            const QVector3D own = c - QVector3D(2, 0, 0);  // boyalı yüzey (MachineParts.h)
            c = lit[t] ? (t ? machine::paint(own.x() * 1.5f + 0.15f, own.y() * 1.5f + 0.15f, own.z() * 1.5f + 0.15f) : c) : machine::paint(t ? own.x() * 0.42f : 0.62f, t ? own.y() * 0.42f : 0.63f, t ? own.z() * 0.42f : 0.63f);
        }
        m_view->setPartMesh(m_first + int(i), m);
    }
}

void MachineStage::refresh(bool now) {
    if (m_first < 0) return;
    const int ver = m_control.version();
    if (!now && (ver == m_seen || (m_drawn.isValid() && m_drawn.elapsed() < 100))) return;
    lamps();
    if (m_mode == Inside) return;  // kumanda görünmüyor
    m_seen = ver;
    m_drawn.start();
    const QString sig = m_control.signature();
    const bool all = sig != m_sig || now;
    m_sig = sig;
    for (size_t i = 0; i < m_body->faces.size(); ++i) {
        const BodyFace &f = m_body->faces[i];
        if (f.live.isEmpty() || (!all && !f.glow)) continue;  // tuşlar yalnız basılınca, lambası değişince
        m_view->setFaceImage(int(i), m_control.draw(f.live, QSizeF(f.w, f.h), f.scale, m_regions[i]));
    }
}

void MachineStage::step() {
    const double dt = std::min(0.1, m_clock.restart() / 1000.0);
    if (m_door != m_doorTo) {
        const float s = float(dt) * 1.4f;
        m_door = m_door < m_doorTo ? std::min(m_doorTo, m_door + s) : std::max(m_doorTo, m_door - s);
        place();
    }
    if (m_control.tick(dt) && onManual) onManual();
    refresh();
}

QString MachineStage::commandAt(const QVector3D &o, const QVector3D &d, bool solid) const {
    QString found;
    float best = INFINITY;
    for (size_t i = 0; i < m_body->faces.size(); ++i) {
        const BodyFace &f = m_body->faces[i];
        if (f.live.isEmpty() || !shown(f)) continue;
        const QMatrix4x4 inv = (placeOf(f) * f.local).inverted();
        const QVector3D a = inv.map(o), v = inv.mapVector(d);
        if (v.z() >= -1e-6f) continue;
        const float k = -a.z() / v.z();
        const QVector3D q = a + v * k;
        if (k <= 0 || k >= best || std::abs(q.x()) > f.w / 2 || std::abs(q.y()) > f.h / 2) continue;
        best = k;
        found.clear();
        const QPointF at(double(q.x() + f.w / 2), double(f.h / 2 - q.y()));
        for (auto r = m_regions[i].rbegin(); r != m_regions[i].rend(); ++r)
            if (r->r.contains(at)) {
                found = r->command;
                break;
            }
    }
    for (const BodyPart &p : m_body->parts) {
        if (p.act.isEmpty() || !shown(p)) continue;
        const QMatrix4x4 inv = placeOf(p).inverted();
        if (const float k = hitMesh(p.mesh, inv.map(o), inv.mapVector(d)); k < best) best = k, found = p.act;
    }
    if (found.isEmpty() || !solid) return found;
    for (const BodyPart &p : m_body->parts) {  // önünde kapak ya da gövde var mı
        if (!p.act.isEmpty() || p.glass > 0 || !shown(p)) continue;
        const QMatrix4x4 inv = placeOf(p).inverted();
        if (hitMesh(p.mesh, inv.map(o), inv.mapVector(d)) < best - 12) return {};
    }
    return found;
}

bool MachineStage::press(Viewer::Press what, const QVector3D &o, const QVector3D &d) {
    if (m_first < 0 || (m_mode == Inside && what != Viewer::Press::Up)) return false;
    if (what == Viewer::Press::Hover) return !commandAt(o, d, false).isEmpty();
    if (what == Viewer::Press::Down) {
        m_pressed = commandAt(o, d, true);
        if (m_pressed.isEmpty()) return false;
        ++m_flash;
        m_control.press(m_pressed);
        refresh(true);
        return true;
    }
    // Basılan tuşun rengi kısa süre kalır; elle hareket hemen durur
    const bool jog = m_pressed.startsWith(QLatin1String("jog"));
    QTimer::singleShot(jog ? 0 : 140, this, [this, n = m_flash] {
        if (n != m_flash) return;
        m_control.release();
        refresh(true);
    });
    return true;
}
