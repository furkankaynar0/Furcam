#include "Viewer.h"

#include <QMouseEvent>
#include <QVector4D>
#include <QPainter>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace {

const char *kMeshVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform mat4 uMvp;
uniform mat4 uView;
uniform mat4 uModel;
uniform vec3 uOffset;
out vec3 vNormal;
out vec3 vColor;
out vec3 vWorld;
void main() {
    vNormal = mat3(uView) * (mat3(uModel) * aNormal);
    vColor = aColor;
    vWorld = (uModel * vec4(aPos, 1.0)).xyz + uOffset;
    gl_Position = uMvp * vec4(vWorld, 1.0);
})";

const char *kMeshFs = R"(#version 330 core
in vec3 vNormal;
in vec3 vColor;
in vec3 vWorld;
uniform vec4 uClip;     // kesit düzlemi: dot(xyz, p) > w olan taraf gizlenir
uniform int uClipOn;
out vec4 fragColor;
void main() {
    if (uClipOn != 0 && dot(uClip.xyz, vWorld) > uClip.w) discard;
    vec3 uColor = vColor;
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing) n = -n;
    if (uClipOn != 0 && !gl_FrontFacing) {  // kesit yüzü: içi görünen kısım düz renkte
        fragColor = vec4(0.86, 0.42, 0.30, 1.0);
        return;
    }
    vec3 l = normalize(vec3(0.3, 0.5, 1.0));
    vec3 l2 = normalize(vec3(-0.6, -0.2, 0.5));
    float diff = max(dot(n, l), 0.0);
    float diff2 = max(dot(n, l2), 0.0);
    float hemi = 0.5 + 0.5 * n.y;  // gökyüzü / zemin ortam ışığı
    float spec = pow(max(dot(reflect(-l, n), vec3(0, 0, 1)), 0.0), 32.0);
    fragColor = vec4(uColor * (0.36 + 0.14 * hemi + 0.46 * diff + 0.16 * diff2) + vec3(0.10) * spec, 1.0);
})";

const char *kLineVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aColor;
uniform mat4 uMvp;
out vec3 vColor;
void main() {
    vColor = aColor;
    gl_Position = uMvp * vec4(aPos, 1.0);
})";

const char *kLineFs = R"(#version 330 core
in vec3 vColor;
out vec4 fragColor;
void main() { fragColor = vec4(vColor, 1.0); })";

}  // namespace

Viewer::Viewer(QWidget *parent) : QOpenGLWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(400, 300);
}

Viewer::~Viewer() {
    makeCurrent();
    m_parts.clear();
    m_meshVbo.destroy();
    m_toolVbo.destroy();
    m_toolVao.destroy();
    m_lineVbo.destroy();
    m_meshVao.destroy();
    m_lineVao.destroy();
    m_bgVbo.destroy();
    m_bgVao.destroy();
    doneCurrent();
}

void Viewer::setMesh(const Mesh &mesh) {
    m_mesh = mesh;
    m_meshDirty = true;
    m_linesDirty = true;
    update();
}

void Viewer::replaceMesh(const Mesh &mesh) {
    m_mesh = mesh;
    m_meshDirty = true;
    update();
}

void Viewer::setToolMesh(const Mesh &mesh) {
    m_toolMesh = mesh;
    m_toolDirty = true;
    update();
}

void Viewer::setToolPosition(const QVector3D &tip) {
    m_toolPos = tip;
    update();
}

void Viewer::setToolTransform(const QMatrix4x4 &m) {
    m_toolXf = m;
    update();
}

void Viewer::setParts(std::vector<Mesh> parts) {
    makeCurrent();
    m_parts.clear();
    doneCurrent();
    for (Mesh &m : parts) {
        auto p = std::make_unique<Part>();
        p->mesh = std::move(m);
        m_parts.push_back(std::move(p));
    }
    m_linesDirty = true;
    update();
}

void Viewer::setPartMesh(int i, const Mesh &mesh) {
    if (i < 0 || i >= int(m_parts.size())) return;
    m_parts[size_t(i)]->mesh = mesh;
    m_parts[size_t(i)]->dirty = true;
    update();
}

void Viewer::setPartTransform(int i, const QMatrix4x4 &m) {
    if (i < 0 || i >= int(m_parts.size())) return;
    m_parts[size_t(i)]->xf = m;
    update();
}

void Viewer::setPartVisible(int i, bool v) {
    if (i < 0 || i >= int(m_parts.size())) return;
    m_parts[size_t(i)]->visible = v;
    update();
}

void Viewer::setSnapPoints(std::vector<SnapPoint> pts) {
    m_snaps = std::move(pts);
    m_hoverValid = false;
    update();
}

void Viewer::setSnapEnabled(bool on) {
    m_snapOn = on;
    m_hoverValid = false;
    update();
}

void Viewer::setPickPlane(bool on, double z) {
    m_planeOn = on;
    m_planeZ = z;
}

void Viewer::setHint(const QString &text) {
    m_hint = text;
    update();
}

void Viewer::hoverAt(const QVector3D &p) {
    const QVector3D c = (projMatrix() * viewMatrix()).map(p);
    updateHover(QPoint(int(std::lround((c.x() * 0.5 + 0.5) * width())) + 3, int(std::lround((0.5 - c.y() * 0.5) * height())) + 2));
}

void Viewer::updateHover(const QPoint &p) {
    const bool was = m_hoverValid;
    const QVector3D old = m_hover.p;
    m_hoverValid = false;
    if (m_snapOn && !m_snaps.empty() && width() > 0 && height() > 0) {
        const QMatrix4x4 mvp = projMatrix() * viewMatrix();
        const float w = float(width()), h = float(height());
        const float r2max = 14.0f * 14.0f;
        float best = r2max;
        float bestDepth = 2.0f;
        for (const SnapPoint &sp : m_snaps) {
            const QVector3D c = mvp.map(sp.p);
            const float sx = (c.x() * 0.5f + 0.5f) * w, sy = (0.5f - c.y() * 0.5f) * h;
            const float dx = sx - float(p.x()), dy = sy - float(p.y());
            const float d2 = dx * dx + dy * dy;
            // Eşit uzaklıkta kameraya yakın olan (görünen) tercih edilir; merkez noktaları öncelikli
            const float score = d2 - (sp.kind == SnapPoint::Center ? 20.0f : 0.0f);
            if (d2 < r2max && (score < best - 1e-3f || (std::abs(score - best) < 1e-3f && c.z() < bestDepth))) {
                best = score;
                bestDepth = c.z();
                m_hover = sp;
                m_hoverValid = true;
            }
        }
    }
    if (was != m_hoverValid || (m_hoverValid && old != m_hover.p)) update();
}

void Viewer::setStock(const Bounds &stock) {
    m_stock = stock;
    m_linesDirty = true;
    update();
}

void Viewer::setOrigin(const QVector3D &origin) {
    m_origin = origin;
    m_linesDirty = true;
    update();
}

namespace {
// Torna eksen işareti (sol alt): X yukarı (kırmızı), Z (mavi), iş miline dik mavi halka. GL üstünde ayrı saydam katman
class TriadOverlay : public QWidget {
public:
    explicit TriadOverlay(Viewer *v) : QWidget(v), m_v(v) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setFixedSize(130, 130);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter pa(this);
        pa.setRenderHint(QPainter::Antialiasing);
        const QMatrix4x4 view = m_v->currentView();
        const QPointF c0(62, height() - 62);
        auto proj = [&](const QVector3D &d) { const QVector3D v = view.mapVector(d); return QPointF(c0.x() + v.x() * 42, c0.y() - v.y() * 42); };
        QPolygonF ring;
        for (int k = 0; k <= 48; ++k) {
            const double t = 2 * 3.14159265358979 * k / 48;
            ring << proj(QVector3D(0, float(0.55 * std::cos(t)), float(0.55 * std::sin(t))));
        }
        pa.setPen(QPen(QColor(25, 40, 200), 3));
        pa.setBrush(Qt::NoBrush);
        pa.drawPolyline(ring);
        auto arrow = [&](const QVector3D &d, const QColor &col, const QString &lab) {
            const QPointF e = proj(d);
            pa.setPen(QPen(col, 3));
            pa.drawLine(c0, e);
            const QPointF dv = e - c0;
            const double L = std::hypot(dv.x(), dv.y());
            if (L > 4) {
                const QPointF u = dv / L, n(-u.y(), u.x());
                pa.setBrush(col);
                pa.setPen(Qt::NoPen);
                pa.drawPolygon(QPolygonF{e + u * 4, e - u * 8 + n * 5, e - u * 8 - n * 5});
            }
            QFont f = pa.font();
            f.setPointSizeF(11);
            f.setBold(true);
            pa.setFont(f);
            pa.setPen(QColor(20, 20, 20));
            const QPointF lp = L > 4 ? e + dv / L * 12 : e + QPointF(8, -8);
            pa.drawText(QRectF(lp.x() - 8, lp.y() - 9, 16, 18), Qt::AlignCenter, lab);
        };
        arrow(QVector3D(0, 0, 1), QColor(220, 40, 40), QStringLiteral("X"));
        arrow(QVector3D(1, 0, 0), QColor(25, 60, 210), QStringLiteral("Z"));
        pa.setBrush(QColor(200, 200, 200));
        pa.setPen(QPen(QColor(80, 80, 80), 1));
        pa.drawEllipse(c0, 4, 4);
    }
private:
    Viewer *m_v;
};
}  // namespace

void Viewer::setLatheMode(bool on) {
    m_lathe = on;
    if (on) { m_yaw = -30.0f; m_pitch = 25.0f; }
    if (on && !m_triad) m_triad = new TriadOverlay(this);
    if (m_triad) { m_triad->setVisible(on); m_triad->move(0, height() - m_triad->height()); }
    m_linesDirty = true;
    update();
}

void Viewer::setOverlay(std::vector<Segment> segs) {
    m_overlay = std::move(segs);
    m_linesDirty = true;
    update();
}

void Viewer::setStockVisible(bool v) {
    m_stockVisible = v;
    m_linesDirty = true;
    update();
}

void Viewer::setStockCylinder(bool cyl, double innerDia) {
    m_stockCyl = cyl;
    m_stockInnerD = float(innerDia);
    m_linesDirty = true;
    update();
}

void Viewer::setSection(int axis, double pos, bool flip) {
    m_clipAxis = std::clamp(axis, 0, 3);
    m_clipPos = pos;
    m_clipFlip = flip;
    update();
}

void Viewer::setMeshVisible(bool v) {
    m_meshVisible = v;
    update();
}

void Viewer::setAxesVisible(bool v) {
    m_axesVisible = v;
    m_linesDirty = true;
    update();
}

void Viewer::setView(Viewer::View v) {
    switch (v) {
    case View::Iso: m_yaw = m_lathe ? -30 : -45; m_pitch = m_lathe ? 25 : 35; break;
    case View::Top: m_yaw = 0; m_pitch = 90; break;
    case View::Front: m_yaw = 0; m_pitch = 0; break;
    case View::Right: m_yaw = -90; m_pitch = 0; break;
    }
    fitAll();
}

Bounds Viewer::sceneBounds() const {
    if (m_fitBox.valid) return m_fitBox;
    Bounds b = m_mesh.bounds();
    if (m_stock.valid) {
        b.expand(m_stock.min);
        b.expand(m_stock.max);
    }
    if (!b.valid) {
        b.expand({-50, -50, 0});
        b.expand({50, 50, 50});
    }
    return b;
}

void Viewer::fitAll() {
    const Bounds b = sceneBounds();
    m_target = b.center();
    const float radius = b.size().length() * 0.5f;
    m_scale = std::max(radius * 1.15f, 10.0f);
    update();
}

void Viewer::initializeGL() {
    initializeOpenGLFunctions();
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.16f, 0.18f, 0.21f, 1.0f);

    m_meshProg = std::make_unique<QOpenGLShaderProgram>();
    m_meshProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kMeshVs);
    m_meshProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kMeshFs);
    m_meshProg->link();

    m_lineProg = std::make_unique<QOpenGLShaderProgram>();
    m_lineProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kLineVs);
    m_lineProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kLineFs);
    m_lineProg->link();

    m_meshVao.create();
    m_meshVbo.create();
    m_lineVao.create();
    m_lineVbo.create();
    m_toolVao.create();
    m_toolVbo.create();
    m_toolDirty = true;
    m_meshDirty = true;
    m_linesDirty = true;
}

int Viewer::uploadTo(const Mesh &mesh, QOpenGLVertexArrayObject &vao, QOpenGLBuffer &vbo) {
    std::vector<float> data;
    data.reserve(mesh.triangles.size() * 27);
    const bool hasColors = mesh.colors.size() == mesh.triangles.size();
    const bool hasVn = mesh.vnormals.size() == mesh.triangles.size() * 3;
    const QVector3D base(0.74f, 0.78f, 0.83f);
    for (size_t k = 0; k < mesh.triangles.size(); ++k) {
        const auto &t = mesh.triangles[k];
        const QVector3D c = hasColors ? mesh.colors[k] : base;
        for (int i = 0; i < 3; ++i) {
            const QVector3D &v = t.v[i];
            const QVector3D &nn = hasVn ? mesh.vnormals[k * 3 + size_t(i)] : t.normal;
            data.insert(data.end(), {v.x(), v.y(), v.z(), nn.x(), nn.y(), nn.z(), c.x(), c.y(), c.z()});
        }
    }
    vao.bind();
    vbo.bind();
    vbo.allocate(data.data(), static_cast<int>(data.size() * sizeof(float)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), reinterpret_cast<void *>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), reinterpret_cast<void *>(6 * sizeof(float)));
    vao.release();
    return static_cast<int>(mesh.triangles.size() * 3);
}

void Viewer::uploadMesh() {
    m_meshVertexCount = uploadTo(m_mesh, m_meshVao, m_meshVbo);
    m_meshDirty = false;
}

void Viewer::rebuildLines() {
    std::vector<LineVertex> v;
    auto line = [&](const QVector3D &a, const QVector3D &b, const QVector3D &c) {
        v.push_back({a, c});
        v.push_back({b, c});
    };

    // Zemin ızgarası (Z = model alt seviyesi), 10 mm aralık
    const Bounds sb = sceneBounds();
    const float step = 10.0f;
    const float ext = std::ceil(std::max(sb.size().x(), sb.size().y()) * 0.75f / step + 2) * step;
    const QVector3D c = sb.center();
    const float gz = sb.min.z();
    const float gx0 = std::floor((c.x() - ext) / step) * step, gy0 = std::floor((c.y() - ext) / step) * step;
    const QVector3D bg(m_bgBottom.redF(), m_bgBottom.greenF(), m_bgBottom.blueF());
    const QVector3D grid = lightBackground() ? bg * 0.945f : bg * 1.35f + QVector3D(0.03f, 0.03f, 0.03f);
    if (m_gridOn && !m_lathe && m_parts.empty()) {  // tezgah gösterilirken zemin ızgarası yok (tabla var)
        for (float x = gx0; x <= c.x() + ext; x += step) line({x, gy0, gz}, {x, c.y() + ext, gz}, grid);
        for (float y = gy0; y <= c.y() + ext; y += step) line({gx0, y, gz}, {c.x() + ext, y, gz}, grid);
    }

    // Ham parça tel kafes
    if (m_stockVisible && m_stock.valid && m_stockCyl) {
        const QVector3D a = m_stock.min, b = m_stock.max, col = lightBackground() ? QVector3D(0.62f, 0.46f, 0.08f) : QVector3D(0.95f, 0.75f, 0.2f);
        const float cx = 0.5f * (a.x() + b.x()), cy = 0.5f * (a.y() + b.y()), r = 0.5f * std::min(b.x() - a.x(), b.y() - a.y());
        const int n = 72;
        for (int k = 0; k < n; ++k) {
            const float t0 = 6.2831853f * k / n, t1 = 6.2831853f * (k + 1) / n;
            const QVector3D p0(cx + r * std::cos(t0), cy + r * std::sin(t0), 0), p1(cx + r * std::cos(t1), cy + r * std::sin(t1), 0);
            line(p0 + QVector3D(0, 0, a.z()), p1 + QVector3D(0, 0, a.z()), col);
            line(p0 + QVector3D(0, 0, b.z()), p1 + QVector3D(0, 0, b.z()), col);
            if (k % (n / 4) == 0) line(p0 + QVector3D(0, 0, a.z()), p0 + QVector3D(0, 0, b.z()), col);
            const float ri = std::min(0.5f * m_stockInnerD, r - 0.5f);
            if (ri > 0.1f) {  // boru: iç duvar
                const QVector3D q0(cx + ri * std::cos(t0), cy + ri * std::sin(t0), 0), q1(cx + ri * std::cos(t1), cy + ri * std::sin(t1), 0);
                line(q0 + QVector3D(0, 0, a.z()), q1 + QVector3D(0, 0, a.z()), col);
                line(q0 + QVector3D(0, 0, b.z()), q1 + QVector3D(0, 0, b.z()), col);
                if (k % (n / 4) == 0) line(q0 + QVector3D(0, 0, a.z()), q0 + QVector3D(0, 0, b.z()), col);
            }
        }
    } else if (m_stockVisible && m_stock.valid) {
        const QVector3D a = m_stock.min, b = m_stock.max, col = lightBackground() ? QVector3D(0.62f, 0.46f, 0.08f) : QVector3D(0.95f, 0.75f, 0.2f);
        const QVector3D p[8] = {{a.x(), a.y(), a.z()}, {b.x(), a.y(), a.z()}, {b.x(), b.y(), a.z()}, {a.x(), b.y(), a.z()},
                                {a.x(), a.y(), b.z()}, {b.x(), a.y(), b.z()}, {b.x(), b.y(), b.z()}, {a.x(), b.y(), b.z()}};
        const int e[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto &ed : e) line(p[ed[0]], p[ed[1]], col);
    }

    for (const Segment &sg : m_overlay) line(sg.a, sg.b, sg.color);

    // G54 eksenleri: X kırmızı, Y yeşil, Z mavi
    const float axLen = std::max(15.0f, sb.size().length() * 0.15f);
    if (m_lathe) {
        // torna: Z (dünya X) mavi, X (dünya Z) kırmızı; dönme ekseni kesikli çizgi
        line(m_origin, m_origin + QVector3D(axLen, 0, 0), {0.1f, 0.25f, 0.85f});
        line(m_origin, m_origin + QVector3D(0, 0, axLen), {0.85f, 0.15f, 0.15f});
        const float x0 = sb.min.x() - 20, x1 = sb.max.x() + 20;
        for (float x = x0; x < x1; x += 6) line({x, 0, 0}, {std::min(x + 3.5f, x1), 0, 0}, {0.75f, 0.25f, 0.25f});
    } else if (m_axesVisible) {
        line(m_origin, m_origin + QVector3D(axLen, 0, 0), {0.88f, 0.2f, 0.2f});
        line(m_origin, m_origin + QVector3D(0, axLen, 0), {0.1f, 0.65f, 0.25f});
        line(m_origin, m_origin + QVector3D(0, 0, axLen), {0.35f, 0.55f, 1.0f});
    }

    m_lineVertexCount = static_cast<int>(v.size());
    m_lineVao.bind();
    m_lineVbo.bind();
    m_lineVbo.allocate(v.data(), static_cast<int>(v.size() * sizeof(LineVertex)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), reinterpret_cast<void *>(sizeof(QVector3D)));
    m_lineVao.release();
    m_linesDirty = false;
}

void Viewer::resizeGL(int, int) {
    if (m_triad) m_triad->move(0, height() - m_triad->height());
}

QMatrix4x4 Viewer::viewMatrix() const {
    // Z yukarı CNC koordinatları. Kamera hedefin etrafında yaw/pitch ile döner.
    const float yaw = qDegreesToRadians(m_yaw), pitch = qDegreesToRadians(m_pitch);
    const QVector3D dir(std::cos(pitch) * std::sin(-yaw), -std::cos(pitch) * std::cos(yaw), std::sin(pitch));
    const QVector3D eye = m_target + dir * eyeDistance();
    QVector3D up(0, 0, 1);
    if (std::abs(m_pitch) > 89.0f) up = QVector3D(-std::sin(yaw), std::cos(yaw), 0);  // üstten bakışta Y yukarı
    QMatrix4x4 m;
    m.lookAt(eye, m_target, up);
    return m;
}

float Viewer::eyeDistance() const {
    // Tezgah gösterilirken kamera, yakınlaştırılmış olsa da tüm tezgahın önünde kalsın (ortografik: görüntü değişmez)
    return m_parts.empty() ? m_scale * 10.0f : std::max(m_scale * 10.0f, 9000.0f);
}

QMatrix4x4 Viewer::projMatrix() const {
    const float aspect = height() > 0 ? float(width()) / float(height()) : 1.0f;
    QMatrix4x4 p;
    p.ortho(-m_scale * aspect, m_scale * aspect, -m_scale, m_scale, 0.1f, eyeDistance() + std::max(m_scale * 30.0f, m_parts.empty() ? 0.0f : 9000.0f));
    return p;
}

void Viewer::setBackground(const QColor &top, const QColor &bottom) {
    m_bgTop = top;
    m_bgBottom = bottom;
    m_linesDirty = true;
    update();
}

// Tüm ekranı kaplayan iki üçgen, yukarıdan aşağı renk geçişi
void Viewer::paintBackground() {
    const QVector3D t(m_bgTop.redF(), m_bgTop.greenF(), m_bgTop.blueF()), b(m_bgBottom.redF(), m_bgBottom.greenF(), m_bgBottom.blueF());
    const LineVertex v[6] = {{{-1, -1, 0}, b}, {{1, -1, 0}, b}, {{1, 1, 0}, t}, {{-1, -1, 0}, b}, {{1, 1, 0}, t}, {{-1, 1, 0}, t}};
    if (!m_bgVao.isCreated()) m_bgVao.create();
    if (!m_bgVbo.isCreated()) m_bgVbo.create();
    glDisable(GL_DEPTH_TEST);
    m_lineProg->bind();
    m_lineProg->setUniformValue("uMvp", QMatrix4x4());
    m_bgVao.bind();
    m_bgVbo.bind();
    m_bgVbo.allocate(v, sizeof(v));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), reinterpret_cast<void *>(sizeof(QVector3D)));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    m_bgVao.release();
    m_lineProg->release();
    glEnable(GL_DEPTH_TEST);
}

void Viewer::paintGL() {
    glEnable(GL_DEPTH_TEST);  // QPainter (yakalama işareti) durumu değiştirebilir
    glDisable(GL_BLEND);
    glClearColor(m_bgBottom.redF(), m_bgBottom.greenF(), m_bgBottom.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    paintBackground();
    if (m_meshDirty) uploadMesh();
    if (m_linesDirty) rebuildLines();
    if (m_toolDirty) {
        m_toolVertexCount = uploadTo(m_toolMesh, m_toolVao, m_toolVbo);
        m_toolDirty = false;
    }

    const QMatrix4x4 view = viewMatrix();
    const QMatrix4x4 mvp = projMatrix() * view;

    if (m_meshVertexCount > 0 && m_meshVisible) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", QVector3D());
        m_meshProg->setUniformValue("uModel", QMatrix4x4());
        m_meshProg->setUniformValue("uClipOn", m_clipAxis > 0 ? 1 : 0);
        if (m_clipAxis > 0) {
            QVector4D pl(0, 0, 0, 0);
            const float sgn = m_clipFlip ? -1.f : 1.f;
            pl[m_clipAxis - 1] = sgn;
            pl[3] = sgn * float(m_clipPos);
            m_meshProg->setUniformValue("uClip", pl);
        }
        m_meshVao.bind();
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        glDisable(GL_POLYGON_OFFSET_FILL);
        m_meshVao.release();
        m_meshProg->setUniformValue("uClipOn", 0);
        m_meshProg->release();
    }

    if (m_toolVertexCount > 0) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uClipOn", 0);
        m_meshProg->setUniformValue("uOffset", m_toolPos);
        m_meshProg->setUniformValue("uModel", m_toolXf);
        m_toolVao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_toolVertexCount);
        m_toolVao.release();
        m_meshProg->release();
    }

    // Tezgah parçaları (her biri kendi dönüşümüyle)
    if (!m_parts.empty()) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", QVector3D());
        for (auto &p : m_parts) {
            if (p->dirty) {
                if (!p->vao.isCreated()) p->vao.create();
                if (!p->vbo.isCreated()) p->vbo.create();
                p->count = uploadTo(p->mesh, p->vao, p->vbo);
                p->dirty = false;
            }
            if (p->count <= 0 || !p->visible) continue;
            m_meshProg->setUniformValue("uModel", p->xf);
            p->vao.bind();
            glDrawArrays(GL_TRIANGLES, 0, p->count);
            p->vao.release();
        }
        m_meshProg->release();
    }

    if (m_lineVertexCount > 0) {
        m_lineProg->bind();
        m_lineProg->setUniformValue("uMvp", mvp);
        m_lineVao.bind();
        glDrawArrays(GL_LINES, 0, m_lineVertexCount);
        m_lineVao.release();
        m_lineProg->release();
    }

    if (m_triad) m_triad->update();
    if (m_hoverValid || !m_hint.isEmpty()) {
        QPainter pa(this);
        pa.setRenderHint(QPainter::Antialiasing);
        if (m_hoverValid) {
            const QVector3D c = (projMatrix() * view).map(m_hover.p);
            const QPointF sp((c.x() * 0.5 + 0.5) * width(), (0.5 - c.y() * 0.5) * height());
            pa.setPen(QPen(QColor(40, 255, 90), 2));
            pa.setBrush(Qt::NoBrush);
            const double r = 7;
            switch (m_hover.kind) {
            case SnapPoint::End: pa.drawRect(QRectF(sp.x() - r, sp.y() - r, 2 * r, 2 * r)); break;
            case SnapPoint::Mid: pa.drawPolygon(QPolygonF({QPointF(sp.x(), sp.y() - r), QPointF(sp.x() + r, sp.y() + r * 0.8), QPointF(sp.x() - r, sp.y() + r * 0.8)})); break;
            case SnapPoint::Center:
                pa.drawEllipse(sp, r, r);
                pa.drawLine(sp + QPointF(-3, 0), sp + QPointF(3, 0));
                pa.drawLine(sp + QPointF(0, -3), sp + QPointF(0, 3));
                break;
            case SnapPoint::Quadrant: pa.drawPolygon(QPolygonF({QPointF(sp.x(), sp.y() - r), QPointF(sp.x() + r, sp.y()), QPointF(sp.x(), sp.y() + r), QPointF(sp.x() - r, sp.y())})); break;
            }
            const QString t = QStringLiteral("%1  X%2 Y%3 Z%4").arg(snapKindName(m_hover.kind)).arg(m_hover.p.x(), 0, 'f', 2).arg(m_hover.p.y(), 0, 'f', 2).arg(m_hover.p.z(), 0, 'f', 2);
            QFont f = pa.font();
            f.setPointSizeF(9);
            pa.setFont(f);
            const QRectF tr = QRectF(pa.fontMetrics().boundingRect(t)).adjusted(-4, -2, 4, 2).translated(sp + QPointF(12, 22));
            pa.fillRect(tr, QColor(0, 0, 0, 170));
            pa.setPen(QColor(230, 255, 230));
            pa.drawText(tr, Qt::AlignCenter, t);
        }
        if (!m_hint.isEmpty()) {
            QFont f = pa.font();
            f.setPointSizeF(10);
            f.setBold(true);
            pa.setFont(f);
            const QRectF tr = QRectF(pa.fontMetrics().boundingRect(QRect(0, 0, width() - 40, 200), Qt::TextWordWrap, m_hint)).adjusted(-8, -5, 8, 5).translated(14, 12);
            pa.fillRect(tr, QColor(212, 169, 12, 230));
            pa.setPen(Qt::black);
            pa.drawText(tr, Qt::AlignCenter | Qt::TextWordWrap, m_hint);
        }
    }
}

void Viewer::mousePressEvent(QMouseEvent *e) {
    m_lastPos = m_pressPos = e->position().toPoint();
    m_dragged = false;
}

void Viewer::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton || m_dragged) return;
    const bool add = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    updateHover(e->position().toPoint());
    QVector3D hit;
    if (m_hoverValid) emit pointPicked(m_hover.p, add);
    else if (pick(e->position().toPoint(), hit)) emit pointPicked(hit, add);
    else if (m_planeOn && width() > 0 && height() > 0) {
        // Çizim düzlemi ile ışın kesişimi
        const QMatrix4x4 inv = (projMatrix() * viewMatrix()).inverted();
        const QPoint sp = e->position().toPoint();
        const float nx = 2.0f * (sp.x() + 0.5f) / width() - 1.0f, ny = 1.0f - 2.0f * (sp.y() + 0.5f) / height();
        const QVector3D o = inv.map(QVector3D(nx, ny, -1.0f)), d = inv.map(QVector3D(nx, ny, 1.0f)) - o;
        if (std::abs(d.z()) > 1e-9f) emit pointPicked(o + d * float((m_planeZ - o.z()) / d.z()), add);
        else emit emptyPicked(add);
    } else
        emit emptyPicked(add);
}

// Ekran noktasından ışın gönderip modelle en yakın kesişimi bulur (Möller–Trumbore)
bool Viewer::pick(const QPoint &sp, QVector3D &hit) const {
    if (m_mesh.empty() || width() <= 0 || height() <= 0) return false;
    const QMatrix4x4 inv = (projMatrix() * viewMatrix()).inverted();
    const float nx = 2.0f * (sp.x() + 0.5f) / width() - 1.0f, ny = 1.0f - 2.0f * (sp.y() + 0.5f) / height();
    const QVector3D o = inv.map(QVector3D(nx, ny, -1.0f)), far = inv.map(QVector3D(nx, ny, 1.0f));
    const QVector3D d = far - o;
    float best = 2.0f;
    for (const Triangle &t : m_mesh.triangles) {
        const QVector3D e1 = t.v[1] - t.v[0], e2 = t.v[2] - t.v[0];
        const QVector3D pv = QVector3D::crossProduct(d, e2);
        const float det = QVector3D::dotProduct(e1, pv);
        if (std::abs(det) < 1e-12f) continue;
        const float id = 1.0f / det;
        const QVector3D tv = o - t.v[0];
        const float u = QVector3D::dotProduct(tv, pv) * id;
        if (u < 0 || u > 1) continue;
        const QVector3D qv = QVector3D::crossProduct(tv, e1);
        const float v = QVector3D::dotProduct(d, qv) * id;
        if (v < 0 || u + v > 1) continue;
        const float tt = QVector3D::dotProduct(e2, qv) * id;
        if (tt > 0 && tt < best) best = tt;
    }
    if (best > 1.0f) return false;
    hit = o + d * best;
    return true;
}

void Viewer::mouseMoveEvent(QMouseEvent *e) {
    const QPoint p = e->position().toPoint();
    const QPoint d = p - m_lastPos;
    m_lastPos = p;
    if ((p - m_pressPos).manhattanLength() > 3) m_dragged = true;
    if (!(e->buttons() & (Qt::LeftButton | Qt::MiddleButton | Qt::RightButton))) {
        updateHover(p);
        return;
    }
    m_hoverValid = false;
    if (e->buttons() & Qt::LeftButton) {
        m_yaw += d.x() * 0.4f;
        m_pitch = std::clamp(m_pitch + d.y() * 0.4f, -90.0f, 90.0f);
    } else if (e->buttons() & (Qt::MiddleButton | Qt::RightButton)) {
        // Ekran düzleminde kaydır
        const QMatrix4x4 v = viewMatrix();
        const QVector3D right(v(0, 0), v(0, 1), v(0, 2));
        const QVector3D up(v(1, 0), v(1, 1), v(1, 2));
        const float mmPerPx = 2.0f * m_scale / std::max(1, height());
        m_target -= right * (d.x() * mmPerPx);
        m_target += up * (d.y() * mmPerPx);
    }
    update();
}

void Viewer::wheelEvent(QWheelEvent *e) {
    const float steps = e->angleDelta().y() / 120.0f;
    m_scale = std::clamp(m_scale * std::pow(0.85f, steps), 1.0f, 20000.0f);
    update();
}
