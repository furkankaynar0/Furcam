#include "Viewer.h"

#include <QMouseEvent>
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
uniform vec3 uOffset;
out vec3 vNormal;
out vec3 vColor;
void main() {
    vNormal = mat3(uView) * aNormal;
    vColor = aColor;
    gl_Position = uMvp * vec4(aPos + uOffset, 1.0);
})";

const char *kMeshFs = R"(#version 330 core
in vec3 vNormal;
in vec3 vColor;
out vec4 fragColor;
void main() {
    vec3 uColor = vColor;
    vec3 n = normalize(vNormal);
    if (!gl_FrontFacing) n = -n;
    vec3 l = normalize(vec3(0.3, 0.5, 1.0));
    float diff = max(dot(n, l), 0.0);
    float spec = pow(max(dot(reflect(-l, n), vec3(0, 0, 1)), 0.0), 32.0);
    fragColor = vec4(uColor * (0.25 + 0.75 * diff) + vec3(0.25) * spec, 1.0);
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
    setMinimumSize(400, 300);
}

Viewer::~Viewer() {
    makeCurrent();
    m_meshVbo.destroy();
    m_toolVbo.destroy();
    m_toolVao.destroy();
    m_lineVbo.destroy();
    m_meshVao.destroy();
    m_lineVao.destroy();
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

void Viewer::setView(Viewer::View v) {
    switch (v) {
    case View::Iso: m_yaw = -45; m_pitch = 35; break;
    case View::Top: m_yaw = 0; m_pitch = 90; break;
    case View::Front: m_yaw = 0; m_pitch = 0; break;
    case View::Right: m_yaw = -90; m_pitch = 0; break;
    }
    fitAll();
}

Bounds Viewer::sceneBounds() const {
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
    const QVector3D base(0.62f, 0.68f, 0.76f);
    for (size_t k = 0; k < mesh.triangles.size(); ++k) {
        const auto &t = mesh.triangles[k];
        const QVector3D c = hasColors ? mesh.colors[k] : base;
        for (const auto &v : t.v)
            data.insert(data.end(), {v.x(), v.y(), v.z(), t.normal.x(), t.normal.y(), t.normal.z(), c.x(), c.y(), c.z()});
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
    const QVector3D grid(0.24f, 0.27f, 0.31f);
    for (float x = gx0; x <= c.x() + ext; x += step) line({x, gy0, gz}, {x, c.y() + ext, gz}, grid);
    for (float y = gy0; y <= c.y() + ext; y += step) line({gx0, y, gz}, {c.x() + ext, y, gz}, grid);

    // Ham parça tel kafes
    if (m_stockVisible && m_stock.valid) {
        const QVector3D a = m_stock.min, b = m_stock.max, col(0.95f, 0.75f, 0.2f);
        const QVector3D p[8] = {{a.x(), a.y(), a.z()}, {b.x(), a.y(), a.z()}, {b.x(), b.y(), a.z()}, {a.x(), b.y(), a.z()},
                                {a.x(), a.y(), b.z()}, {b.x(), a.y(), b.z()}, {b.x(), b.y(), b.z()}, {a.x(), b.y(), b.z()}};
        const int e[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
        for (const auto &ed : e) line(p[ed[0]], p[ed[1]], col);
    }

    for (const Segment &sg : m_overlay) line(sg.a, sg.b, sg.color);

    // G54 eksenleri: X kırmızı, Y yeşil, Z mavi
    const float axLen = std::max(15.0f, sb.size().length() * 0.15f);
    line(m_origin, m_origin + QVector3D(axLen, 0, 0), {0.95f, 0.3f, 0.3f});
    line(m_origin, m_origin + QVector3D(0, axLen, 0), {0.3f, 0.9f, 0.3f});
    line(m_origin, m_origin + QVector3D(0, 0, axLen), {0.35f, 0.55f, 1.0f});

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

void Viewer::resizeGL(int, int) {}

QMatrix4x4 Viewer::viewMatrix() const {
    // Z yukarı CNC koordinatları. Kamera hedefin etrafında yaw/pitch ile döner.
    const float yaw = qDegreesToRadians(m_yaw), pitch = qDegreesToRadians(m_pitch);
    const QVector3D dir(std::cos(pitch) * std::sin(-yaw), -std::cos(pitch) * std::cos(yaw), std::sin(pitch));
    const QVector3D eye = m_target + dir * (m_scale * 10.0f);
    QVector3D up(0, 0, 1);
    if (std::abs(m_pitch) > 89.0f) up = QVector3D(-std::sin(yaw), std::cos(yaw), 0);  // üstten bakışta Y yukarı
    QMatrix4x4 m;
    m.lookAt(eye, m_target, up);
    return m;
}

QMatrix4x4 Viewer::projMatrix() const {
    const float aspect = height() > 0 ? float(width()) / float(height()) : 1.0f;
    QMatrix4x4 p;
    p.ortho(-m_scale * aspect, m_scale * aspect, -m_scale, m_scale, 0.1f, m_scale * 40.0f);
    return p;
}

void Viewer::paintGL() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (m_meshDirty) uploadMesh();
    if (m_linesDirty) rebuildLines();
    if (m_toolDirty) {
        m_toolVertexCount = uploadTo(m_toolMesh, m_toolVao, m_toolVbo);
        m_toolDirty = false;
    }

    const QMatrix4x4 view = viewMatrix();
    const QMatrix4x4 mvp = projMatrix() * view;

    if (m_meshVertexCount > 0) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", QVector3D());
        m_meshVao.bind();
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        glDisable(GL_POLYGON_OFFSET_FILL);
        m_meshVao.release();
        m_meshProg->release();
    }

    if (m_toolVertexCount > 0) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", m_toolPos);
        m_toolVao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_toolVertexCount);
        m_toolVao.release();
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
}

void Viewer::mousePressEvent(QMouseEvent *e) {
    m_lastPos = m_pressPos = e->position().toPoint();
    m_dragged = false;
}

void Viewer::mouseReleaseEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton || m_dragged) return;
    const bool add = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    QVector3D hit;
    if (pick(e->position().toPoint(), hit)) emit pointPicked(hit, add);
    else emit emptyPicked(add);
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
