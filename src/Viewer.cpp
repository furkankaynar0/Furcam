#include "Viewer.h"
#include "RealShaders.h"

#include <QAction>
#include <QApplication>
#include <QGenericMatrix>
#include <QImage>
#include <QMenu>
#include <QSettings>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QtMath>
#include <QVector4D>
#include <QPainter>
#include "Theme.h"
#include <QPainterPath>
#include <QKeyEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <thread>

namespace {

const char *kMeshVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec3 aColor;
uniform mat4 uMvp;
uniform mat4 uView;
uniform mat4 uModel;
uniform mat4 uShadow;
uniform vec3 uOffset;
out vec3 vLocal;
out vec3 vLocalN;
out vec3 vNormal;
out vec3 vWorldN;
out vec3 vColor;
out vec3 vWorld;
out vec3 vShadow;
out vec2 vNdc;
void main() {
    vWorldN = mat3(uModel) * aNormal;
    vNormal = mat3(uView) * vWorldN;
    vLocal = aPos;
    vLocalN = aNormal;
    vColor = aColor;
    vWorld = (uModel * vec4(aPos, 1.0)).xyz + uOffset;
    vShadow = (uShadow * vec4(vWorld, 1.0)).xyz * 0.5 + 0.5;
    gl_Position = uMvp * vec4(vWorld, 1.0);
    vNdc = gl_Position.xy / gl_Position.w;
})";

// Metal görünümü: stüdyo ışığının (üstte geniş, yanlarda dar şerit ışıklar) yüzeydeki yansıması + gölge haritası
const char *kMeshFs = R"(#version 330 core
in vec3 vNormal;
in vec3 vWorldN;
in vec3 vColor;
in vec3 vWorld;
in vec3 vShadow;
in vec2 vNdc;
in vec3 vLocal;
in vec3 vLocalN;
uniform vec4 uClip;     // kesit düzlemi: dot(xyz, p) > w olan taraf gizlenir
uniform int uClipOn;
uniform int uShadowOn;
uniform sampler2DShadow uShadowMap;
uniform vec3 uLightDir;
uniform float uTexel;
uniform float uGlass;     // 0 dolu, 1 görünmez
uniform float uFade;      // 0 tam görünür, 1 görünmez (arada noktalı geçiş)
out vec4 fragColor;
float band(float x, float c, float w, float soft) { return smoothstep(c - w - soft, c - w + soft, x) * (1.0 - smoothstep(c + w - soft, c + w + soft, x)); }
vec3 studio(vec3 r) {
    vec3 e = mix(vec3(0.46, 0.48, 0.51), vec3(0.62, 0.65, 0.69), smoothstep(-0.85, 0.15, r.y));
    e = mix(e, vec3(0.86, 0.89, 0.93), smoothstep(0.05, 0.95, r.y));
    e += vec3(0.50, 0.50, 0.49) * band(r.x, -0.52, 0.17, 0.16) * smoothstep(-0.55, 0.35, r.y);
    e += vec3(0.30, 0.29, 0.28) * band(r.x, 0.74, 0.08, 0.10) * smoothstep(-0.8, 0.1, r.y);
    return e;
}
float shadow() {
    if (uShadowOn == 0) return 1.0;
    if (any(lessThan(vShadow, vec3(0.0))) || any(greaterThan(vShadow, vec3(1.0)))) return 1.0;
    float s = 0.0;
    for (int i = -2; i <= 2; ++i)
        for (int j = -2; j <= 2; ++j) s += texture(uShadowMap, vec3(vShadow.xy + vec2(i, j) * uTexel * 1.3, vShadow.z - 0.0012));
    return s / 25.0;
}
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
void main() {
    if (uClipOn != 0 && dot(uClip.xyz, vWorld) > uClip.w) discard;
    if (uFade > 0.0 && hash(gl_FragCoord.xy) < uFade) discard;
    int kind = int(floor(vColor.r * 0.5 + 0.001));  // MachineParts.h: 0 metal, 1 boya, 2 mat, 3 taşlanmış / paslanmaz sac
    vec3 col = vColor - vec3(float(kind) * 2.0, 0.0, 0.0);
    vec3 n = normalize(vNormal), wn = normalize(vWorldN);
    if (!gl_FrontFacing) { n = -n; wn = -wn; }
    if (uClipOn != 0 && !gl_FrontFacing) {  // kesit yüzü: içi görünen kısım düz renkte
        fragColor = vec4(0.86, 0.42, 0.30, 1.0);
        return;
    }
    float ndl = dot(wn, uLightDir);
    float lit = smoothstep(0.02, 0.42, ndl) * shadow();
    float occ = mix(0.80, 1.0, lit);
    vec3 r = reflect(normalize(vec3(vNdc * vec2(0.42, 0.30), -1.0)), n);
    float hemi = 0.5 + 0.5 * n.y;
    float light = 0.46 + 0.20 * hemi + 0.30 * max(ndl, 0.0) * mix(0.35, 1.0, lit);
    float fres = pow(1.0 - max(n.z, 0.0), 4.0);
    vec3 h = normalize(vec3(-0.35, 0.62, 0.70) + vec3(0.0, 0.0, 1.0));
    float nh = max(dot(n, h), 0.0);
    vec3 c;
    if (kind == 1) {  // boyalı döküm / sac: kendi rengi ağır basar, üstünde ince parlaklık
        float grain = noise(vLocal.xy * 0.35 + vLocal.z * 0.21) * 0.02 - 0.01;
        light = 0.66 + 0.16 * hemi + 0.24 * max(ndl, 0.0) * lit;  // kabin içi her yandan aydınlık
        c = col * (light + grain) * mix(0.86, 1.0, lit) + studio(r) * (0.05 + 0.35 * fres) * occ + vec3(pow(nh, 40.0) * 0.16 * lit);
    } else if (kind == 2) {  // lastik, körük, plastik
        c = col * light * 1.05 * occ + vec3(pow(nh, 12.0) * 0.05 * lit);
    } else if (kind == 4) {  // sıvı
        fragColor = vec4(col * (0.75 + 0.25 * hemi) + vec3(0.35 * fres), 0.58 + 0.30 * fres);
        return;
    } else {
        vec3 refl = studio(r) * mix(col, vec3(1.0), 0.18 + 0.55 * fres);
        c = (col * light * 0.62 + refl * 0.52) * occ + vec3(pow(nh, 60.0) * 0.22 * lit);
        if (kind == 3) {  // taşlama izi: uzakta kaybolur ki titremesin
            vec3 an = abs(vLocalN);
            vec2 uv = an.z > 0.6 ? vLocal.xy : an.y > 0.6 ? vLocal.xz : vLocal.yz;
            float px = length(fwidth(uv));
            float streak = noise(vec2(uv.x * 0.02, uv.y * 1.3)) - 0.5, fine = noise(vec2(uv.x * 0.06, uv.y * 5.0)) - 0.5;
            c *= 1.0 + streak * 0.12 * clamp(1.4 - px * 0.9, 0.0, 1.0) + fine * 0.10 * clamp(1.2 - px * 4.0, 0.0, 1.0);
        }
    }
    // parlak yüzey düz beyaza patlamasın: 0.72 üstü yumuşakça sıkışır
    c = mix(c, 0.72 + 0.28 * (1.0 - exp(-(c - 0.72) / 0.28)), step(0.72, c));
    if (uGlass > 0.0) c = mix(c, col * (0.70 + 0.30 * hemi), 0.6);  // camda parlama az, renk belli
    fragColor = vec4(c, 1.0 - uGlass);
})";

const char *kDepthVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uShadow;
uniform mat4 uModel;
uniform vec3 uOffset;
out vec3 vWorld;
void main() {
    vWorld = (uModel * vec4(aPos, 1.0)).xyz + uOffset;
    gl_Position = uShadow * vec4(vWorld, 1.0);
})";
const char *kDepthFs = R"(#version 330 core
in vec3 vWorld;
uniform vec4 uClip;
uniform int uClipOn;
void main() { if (uClipOn != 0 && dot(uClip.xyz, vWorld) > uClip.w) discard; }
)";

// Zemindeki yumuşak gölge: parça havada durmasın
const char *kFloorFs = R"(#version 330 core
in vec3 vShadow;
in vec3 vWorld;
uniform sampler2DShadow uShadowMap;
uniform float uTexel;
uniform float uStrength;
uniform vec3 uCenter;
uniform float uRadius;
out vec4 fragColor;
void main() {
    float s = 0.0;
    for (int i = -4; i <= 4; ++i)
        for (int j = -4; j <= 4; ++j) s += texture(uShadowMap, vec3(vShadow.xy + vec2(i, j) * uTexel * 3.2, vShadow.z - 0.001));
    float k = 1.0 - s / 81.0;
    k *= 1.0 - smoothstep(0.7, 1.0, length(vWorld.xy - uCenter.xy) / uRadius);
    fragColor = vec4(0.05, 0.08, 0.12, k * uStrength);
})";

const char *kLineVs = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aColor;
uniform mat4 uMvp;
uniform vec2 uShift;  // ekranda kayma: kalın çizgi birkaç kez çizilir
out vec3 vColor;
void main() {
    vColor = aColor;
    gl_Position = uMvp * vec4(aPos, 1.0);
    gl_Position.xy += uShift * gl_Position.w;
})";

const char *kLineFs = R"(#version 330 core
in vec3 vColor;
out vec4 fragColor;
void main() { fragColor = vec4(vColor, 1.0); })";

// Resimli yüz: köşeler vertex numarasından gelir (iki üçgen)
const char *kFaceVs = R"(#version 330 core
uniform mat4 uMvp;
uniform vec2 uSize;
out vec2 vUv;
void main() {
    vec2 c = vec2[6](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1))[gl_VertexID];
    vUv = vec2(c.x, 1.0 - c.y);
    gl_Position = uMvp * vec4((c - 0.5) * uSize, 0.0, 1.0);
})";
const char *kFaceFs = R"(#version 330 core
in vec2 vUv;
uniform sampler2D uImage;
uniform float uLight;
out vec4 fragColor;
void main() {
    vec4 c = texture(uImage, vUv);
    if (c.a < 0.01) discard;
    fragColor = vec4(c.rgb * uLight, c.a);
})";

}  // namespace

namespace {
// [0, n) aralığını çekirdeklere böler; küçük işte iş parçacığı açılmaz
template <class F>
void inChunks(size_t n, const F &f) {
    const size_t threads = n < 40000 ? 1 : std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8);
    std::vector<std::thread> pool;
    for (size_t k = 1; k < threads; ++k) pool.emplace_back([&f, n, k, threads] { f(n * k / threads, n * (k + 1) / threads); });
    f(size_t(0), n / threads);
    for (std::thread &t : pool) t.join();
}

// Düz üçgenlerden gerçek yüzey: aralarındaki açı küçük olan yüzler yumuşak birleşir, keskin köşeler çizgi olarak döner
std::vector<QVector3D> refineMesh(Mesh &m, bool colorEdges) {
    std::vector<QVector3D> edges;
    const size_t n = m.triangles.size();
    if (n == 0 || n > 3000000) return edges;
    const bool colored = m.colors.size() == n && !colorEdges;  // renkli sahnede yalnız yüzey yumuşar, kenar istenirse çizilir
    // Aynı noktadaki köşeler birleşir (0,001 mm); açık adresli tablo, unordered_map'ten hızlı
    struct Key {
        qint64 x, y, z;
        bool operator==(const Key &o) const { return x == o.x && y == o.y && z == o.z; }
    };
    std::vector<Key> keys(n * 3);
    inChunks(n, [&](size_t a, size_t b) {
        for (size_t t = a; t < b; ++t)
            for (size_t i = 0; i < 3; ++i) {
                const QVector3D &v = m.triangles[t].v[i];
                keys[t * 3 + i] = {std::llround(v.x() * 1000.0), std::llround(v.y() * 1000.0), std::llround(v.z() * 1000.0)};
            }
    });
    size_t cap = 64;
    while (cap < n * 6) cap *= 2;
    std::vector<int> slot(cap, -1), first;  // first: noktanın ilk geçtiği köşe
    std::vector<int> vi(n * 3);
    std::vector<QVector3D> pos;
    for (size_t k = 0; k < n * 3; ++k) {
        const Key &q = keys[k];
        quint64 h = quint64(q.x) * 0x9E3779B97F4A7C15ull ^ quint64(q.y) * 0xC2B2AE3D27D4EB4Full ^ quint64(q.z) * 0x165667B19E3779F9ull;
        size_t at = size_t(h ^ h >> 29) & (cap - 1);
        while (slot[at] >= 0 && !(keys[size_t(first[size_t(slot[at])])] == q)) at = (at + 1) & (cap - 1);
        if (slot[at] < 0) {
            slot[at] = int(pos.size());
            first.push_back(int(k));
            pos.push_back(m.triangles[k / 3].v[k % 3]);
        }
        vi[k] = slot[at];
    }
    std::vector<QVector3D> fn(n);  // alanla ağırlıklı yüz normali
    std::vector<QVector3D> un(n);
    inChunks(n, [&](size_t a, size_t b) {
        for (size_t t = a; t < b; ++t) {
            fn[t] = QVector3D::crossProduct(m.triangles[t].v[1] - m.triangles[t].v[0], m.triangles[t].v[2] - m.triangles[t].v[0]);
            un[t] = fn[t].normalized();
        }
    });

    // Kenarlar: komşu iki yüz 30 dereceden fazla dönüyorsa keskin
    struct Half {
        quint64 key;
        int tri;
    };
    std::vector<Half> half;
    half.reserve(n * 3);
    for (size_t t = 0; t < n; ++t)
        for (size_t i = 0; i < 3; ++i) {
            const quint64 a = quint64(vi[t * 3 + i]), b = quint64(vi[t * 3 + (i + 1) % 3]);
            if (a != b) half.push_back({std::min(a, b) << 32 | std::max(a, b), int(t)});
        }
    std::sort(half.begin(), half.end(), [](const Half &a, const Half &b) { return a.key < b.key; });
    const float edgeCos = std::cos(qDegreesToRadians(30.0f));
    for (size_t i = 0; i < half.size();) {
        size_t j = i + 1;
        while (j < half.size() && half[j].key == half[i].key) ++j;
        if (!colored && j - i == 2 && QVector3D::dotProduct(un[size_t(half[i].tri)], un[size_t(half[i + 1].tri)]) < edgeCos) {
            edges.push_back(pos[size_t(half[i].key >> 32)]);
            edges.push_back(pos[size_t(half[i].key & 0xffffffffu)]);
        }
        i = j;
    }
    if (m.vnormals.size() == n * 3) return edges;

    std::vector<int> start(pos.size() + 1, 0), list(n * 3);
    for (int v : vi) ++start[size_t(v) + 1];
    for (size_t i = 1; i < start.size(); ++i) start[i] += start[i - 1];
    std::vector<int> fill(start.begin(), start.end() - 1);
    for (size_t k = 0; k < vi.size(); ++k) list[size_t(fill[size_t(vi[k])]++)] = int(k / 3);
    const float smoothCos = std::cos(qDegreesToRadians(30.0f));
    m.vnormals.resize(n * 3);
    inChunks(vi.size(), [&](size_t a, size_t b) {
        for (size_t k = a; k < b; ++k) {
            const size_t t = k / 3, v = size_t(vi[k]);
            QVector3D sum;
            for (int q = start[v]; q < start[v + 1]; ++q)
                if (QVector3D::dotProduct(un[size_t(list[size_t(q)])], un[t]) > smoothCos) sum += fn[size_t(list[size_t(q)])];
            m.vnormals[k] = sum.lengthSquared() > 0 ? sum.normalized() : m.triangles[t].normal;
        }
    });
    return edges;
}
}  // namespace

void smoothNormals(Mesh &m) { refineMesh(m, false); }

Viewer::Viewer(QWidget *parent) : QOpenGLWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(400, 300);
    m_settle.setSingleShot(true);
    m_settle.setInterval(200);
    connect(&m_settle, &QTimer::timeout, this, qOverload<>(&QWidget::update));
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
    m_edgeVbo.destroy();
    m_edgeVao.destroy();
    if (m_shadowFbo) glDeleteFramebuffers(1, &m_shadowFbo);
    if (m_shadowTex) glDeleteTextures(1, &m_shadowTex);
    for (GLuint *f : {&m_aoFbo, &m_zFbo})
        if (*f) glDeleteFramebuffers(1, f);
    for (GLuint *t : {&m_aoTex, &m_zTex, &m_mapC, &m_mapN, &m_envTex})
        if (*t) glDeleteTextures(1, t);
    if (m_rawSampler) context()->extraFunctions()->glDeleteSamplers(1, &m_rawSampler);
    for (FaceTex &f : m_faces)
        if (f.tex) glDeleteTextures(1, &f.tex);
    if (!m_deadTex.empty()) glDeleteTextures(GLsizei(m_deadTex.size()), m_deadTex.data());
    m_quadVao.destroy();
    doneCurrent();
}

void Viewer::setMesh(const Mesh &mesh, bool colorEdges) {
    m_mesh = mesh;
    m_edges = refineMesh(m_mesh, colorEdges);
    m_edgesDirty = true;
    m_meshDirty = true;
    m_linesDirty = true;
    m_finder.setMesh(&m_mesh);
    m_picks.clear();
    update();
}

void Viewer::replaceMesh(const Mesh &mesh) {
    m_mesh = mesh;
    m_finder.setMesh(&m_mesh);
    m_picks.clear();
    // Yüzey yönleri verilmemişse (tel: kesilen plaka) silindirler köşeli görünmesin diye burada hesaplanır
    if (m_mesh.vnormals.size() != m_mesh.triangles.size() * 3 && m_mesh.triangles.size() < 300000) m_edges = refineMesh(m_mesh, false);
    else m_edges.clear();
    m_edgesDirty = true;
    m_meshDirty = true;
    update();
}

void Viewer::setFaceColors(std::vector<QVector3D> colors) {
    if (!colors.empty() && colors.size() != m_mesh.triangles.size()) return;
    m_mesh.colors = std::move(colors);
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
    setFaces({});
    m_anchored = false;
    for (Mesh &m : parts) {
        auto p = std::make_unique<Part>();
        p->mesh = std::move(m);
        m_parts.push_back(std::move(p));
    }
    m_linesDirty = true;
    update();
}

void Viewer::setFaces(std::vector<Face> faces) {
    for (FaceTex &f : m_faces)
        if (f.tex) m_deadTex.push_back(f.tex);
    m_faces.clear();
    for (Face &f : faces) {
        FaceTex t;
        t.face = std::move(f);
        m_faces.push_back(std::move(t));
    }
    update();
}

void Viewer::setFaceImage(int i, const QImage &image) {
    if (i < 0 || i >= int(m_faces.size())) return;
    m_faces[size_t(i)].face.image = image;
    m_faces[size_t(i)].dirty = true;
    update();
}

void Viewer::setFacePlace(int i, const QMatrix4x4 &xf, bool visible) {
    if (i < 0 || i >= int(m_faces.size())) return;
    m_faces[size_t(i)].face.xf = xf;
    m_faces[size_t(i)].face.visible = visible;
    update();
}

void Viewer::setAnchor(const QVector3D &p) {
    if (m_anchored) m_target += p - m_anchor;
    m_anchor = p;
    m_anchored = true;
    update();
}

void Viewer::setCamera(const QVector3D &target, const QVector3D &dir, float scale) {
    const QVector3D d = dir.normalized();
    m_rot = lookFrom(qRadiansToDegrees(std::atan2(-d.x(), -d.y())), qRadiansToDegrees(std::asin(std::clamp(d.z(), -1.0f, 1.0f))));
    lookAt(target, scale);
}

// Ekran noktasından geçen ışın: başlangıç ve birim yön
std::pair<QVector3D, QVector3D> Viewer::rayAt(const QPointF &p) const {
    const QMatrix4x4 inv = (projMatrix() * viewMatrix()).inverted();
    const float nx = 2.0f * float(p.x()) / float(std::max(1, width())) - 1.0f, ny = 1.0f - 2.0f * float(p.y()) / float(std::max(1, height()));
    const QVector3D o = inv.map(QVector3D(nx, ny, -1.0f));
    return {o, (inv.map(QVector3D(nx, ny, 1.0f)) - o).normalized()};
}

QPointF Viewer::screenAt(const QVector3D &p) const {
    const QVector3D n = (projMatrix() * viewMatrix()).map(p);
    return {(double(n.x()) + 1) / 2 * width(), (1 - double(n.y())) / 2 * height()};
}

void Viewer::paintFaces(const QMatrix4x4 &mvp, const QMatrix4x4 &view) {
    if (!m_deadTex.empty()) glDeleteTextures(GLsizei(m_deadTex.size()), m_deadTex.data());
    m_deadTex.clear();
    if (m_faces.empty()) return;
    if (!m_faceProg) {
        m_faceProg = std::make_unique<QOpenGLShaderProgram>();
        m_faceProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kFaceVs);
        m_faceProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kFaceFs);
        m_faceProg->link();
    }
    glActiveTexture(GL_TEXTURE0);
    m_faceProg->bind();
    m_faceProg->setUniformValue("uImage", 0);
    glEnable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-1.0f, -2.0f);
    glDepthMask(GL_FALSE);
    m_quadVao.bind();
    for (FaceTex &f : m_faces) {
        if (!f.face.visible || f.face.image.isNull()) continue;
        const QMatrix4x4 m = view * f.face.xf;
        const QVector3D n = m.mapVector(QVector3D(0, 0, 1)).normalized();
        if (QVector3D::dotProduct(n, m.map(QVector3D())) >= 0) continue;  // arkasından bakılıyor
        if (!f.tex) glGenTextures(1, &f.tex);
        glBindTexture(GL_TEXTURE_2D, f.tex);
        if (f.dirty) {
            const QImage &im = f.face.image;
            if (im.size() == f.size) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, im.width(), im.height(), GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
            else {
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, im.width(), im.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, im.constBits());
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                if (context()->hasExtension("GL_EXT_texture_filter_anisotropic") || context()->hasExtension("GL_ARB_texture_filter_anisotropic")) glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8.0f);
                f.size = im.size();
            }
            context()->extraFunctions()->glGenerateMipmap(GL_TEXTURE_2D);
            f.dirty = false;
        }
        m_faceProg->setUniformValue("uMvp", mvp * f.face.xf);
        m_faceProg->setUniformValue("uSize", QVector2D(f.face.w, f.face.h));
        m_faceProg->setUniformValue("uLight", f.face.glow ? 1.0f : 0.70f + 0.24f * std::max(0.0f, n.z() * 0.7f + n.y() * 0.3f));
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    m_quadVao.release();
    m_faceProg->release();
    glDepthMask(GL_TRUE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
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

void Viewer::setPartHide(int i, bool fromBack, bool fromBelow, bool fromLeft) {
    if (i < 0 || i >= int(m_parts.size())) return;
    m_parts[size_t(i)]->hideBack = fromBack;
    m_parts[size_t(i)]->hideBelow = fromBelow;
    m_parts[size_t(i)]->hideLeft = fromLeft;
    update();
}

void Viewer::setPartLiquid(int i, bool on) {
    if (i >= 0 && i < int(m_parts.size())) m_parts[size_t(i)]->liquid = on, m_parts[size_t(i)]->shadow = !on;
    update();
}

void Viewer::setPartGlass(int i, float glass) {
    if (i < 0 || i >= int(m_parts.size())) return;
    m_parts[size_t(i)]->glass = glass;
    m_parts[size_t(i)]->shadow = glass <= 0;
    update();
}

void Viewer::setMeshGlass(float glass) {
    m_glass = glass;
    update();
}

void Viewer::setParallel(bool on) {
    m_parallel = on;
    update();
}

void Viewer::lookAt(const QVector3D &target, float scale) {
    m_target = target;
    if (scale > 0) m_scale = std::clamp(scale, 1.0f, 20000.0f);
    update();
}

// Etiketler ayrı bir katmanda çizilir: kartların altında, 3B'nin üstünde
class LabelLayer : public QWidget {
public:
    explicit LabelLayer(Viewer *v) : QWidget(v), m_v(v) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter pa(this);
        pa.setRenderHint(QPainter::Antialiasing);
        const QMatrix4x4 mvp = m_v->projMatrix() * m_v->viewMatrix();
        const RibbonColors &c = currentTheme().ribbon;
        QFont f = font();
        f.setBold(true);
        pa.setFont(f);
        const QFontMetrics fm(f);
        if (!m_v->m_labelsShown) return;
        for (const Viewer::Label &l : m_v->m_labels) {
            const QVector3D q = mvp.map(l.at);
            if (q.z() > 1) continue;
            const double w = std::max(22, fm.horizontalAdvance(l.text) + 12);
            const QRectF box((q.x() * 0.5 + 0.5) * width() - w / 2, (0.5 - q.y() * 0.5) * height() - 11, w, 22);
            pa.setPen(QPen(c.border, 1));
            pa.setBrush(l.active ? c.accent : c.bar);
            pa.drawRoundedRect(box, 11, 11);
            pa.setPen(l.active ? c.accentOn : c.text);
            pa.drawText(box, Qt::AlignCenter, l.text);
        }
    }

private:
    Viewer *m_v;
};

void Viewer::setLabels(std::vector<Label> labels) {
    m_labels = std::move(labels);
    if (!m_labels.empty() && !m_labelLayer) {
        m_labelLayer = new LabelLayer(this);
        m_labelLayer->setGeometry(rect());
        m_labelLayer->lower();
        m_labelLayer->show();
    }
    update();
}

void Viewer::setActiveLabel(const QString &text) {
    for (Label &l : m_labels) l.active = l.text == text;
    update();
}

void Viewer::setPartShadow(int i, bool on) {
    if (i >= 0 && i < int(m_parts.size())) m_parts[size_t(i)]->shadow = on;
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
    if (on) m_rot = lookFrom(-30.0f, 25.0f);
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

void Viewer::setStockBody(std::shared_ptr<const Mesh> body) {
    if (body == m_stockBody) return;
    m_stockBody = std::move(body);
    m_stockEdges.clear();
    if (m_stockBody) {
        Mesh copy = *m_stockBody;
        copy.surface.reset();
        m_stockEdges = refineMesh(copy, false);
    }
    m_linesDirty = true;
    update();
}

void Viewer::setCopies(std::vector<QVector3D> offsets) {
    if (offsets == m_copies) return;
    m_copies = std::move(offsets);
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
    case View::Iso: m_rot = m_lathe ? lookFrom(-30, 25) : lookFrom(-45, 35); break;
    case View::Top: m_rot = lookFrom(0, 90); break;
    case View::Front: m_rot = lookFrom(0, 0); break;
    case View::Right: m_rot = lookFrom(-90, 0); break;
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
    if (b.valid && m_parts.empty()) {
        const Bounds one = b;
        for (const QVector3D &d : m_copies) {
            b.expand(one.min + d);
            b.expand(one.max + d);
        }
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
    // Ekran görüntüsü: FURCAM_ZOOM=kat,sağ,yukarı (kaymalar yarım pencere boyunda)
    if (const QStringList z = qEnvironmentVariable("FURCAM_ZOOM").split(QLatin1Char(',')); z.size() == 3) {
        m_target += m_rot.conjugated().rotatedVector(QVector3D(z[1].toFloat(), z[2].toFloat(), 0) * m_scale);
        m_scale /= std::max(0.01f, z[0].toFloat());
    }
    update();
}

namespace {
constexpr int kMaterials = 10, kMaterialSize = 512;
constexpr int kEnvW = 256, kEnvH = 7 * 128;  // ortam.png: 7 katman

// Malzeme kaplaması i: renk + pürüzlülük (alfa) ya da normal. Yalnız 1 (taşlanmış), 5 (plastik) ve 9 (siyah oksit) dosyadan gelir, ötekiler düzdür.
QImage materialImage(int i, bool normal) {
    const auto load = [i](const char *what, QImage::Format f) {
        return QImage(QStringLiteral(":/kaplama/%1_%2").arg(i).arg(QLatin1String(what))).convertToFormat(f);
    };
    if (i != 1 && i != 5 && i != 9) {
        QImage flat(kMaterialSize, kMaterialSize, QImage::Format_RGBA8888);
        flat.fill(normal ? QColor(128, 128, 255) : QColor(128, 128, 128));
        return flat;
    }
    QImage im = load(normal ? "normal.jpg" : "renk.jpg", QImage::Format_RGBA8888);
    const QImage alpha = !normal ? load("puruz.jpg", QImage::Format_Grayscale8) : QImage();
    if (im.width() != kMaterialSize || im.height() != kMaterialSize || (!normal && alpha.size() != im.size())) return {};
    if (alpha.size() == im.size())
        for (int y = 0; y < im.height(); ++y) {
            uchar *d = im.scanLine(y);
            const uchar *a = alpha.constScanLine(y);
            for (int k = 0; k < im.width(); ++k) d[4 * k + 3] = a[k];
        }
    return im;
}

// Ekran kartı yoksa (yazılımla çizim) gerçekçi görünüm yavaş kalır: kullanıcı açmadıkça kapalıdır
bool softwareGpu() {
    const QString gpu = qApp->property("furcamGpu").toString();
    for (const char *k : {"llvmpipe", "softpipe", "GDI Generic", "Basic Render", "SwiftShader"})
        if (gpu.contains(QLatin1String(k), Qt::CaseInsensitive)) return true;
    return false;
}
}  // namespace

bool Viewer::realOn() {
    const QVariant v = QSettings().value(QStringLiteral("view/real"));
    return v.isValid() ? v.toBool() : !softwareGpu();
}

QAction *Viewer::makeRealAction(QMenu *menu) {
    auto *a = new QAction(QStringLiteral("Gerçekçi 3B görünüm"), menu);
    a->setCheckable(true);
    a->setToolTip(QStringLiteral("Metal yansıması, malzeme dokusu, yumuşak gölge. 3B ekran ağır dönüyorsa kapatın."));
    // Ekran kartı ilk 3B görünüm açılınca bilinir: işaret menü açılırken tazelenir
    connect(menu, &QMenu::aboutToShow, a, [a] { a->setChecked(realOn()); });
    connect(a, &QAction::triggered, a, [](bool on) {
        QSettings().setValue(QStringLiteral("view/real"), on);
        for (QWidget *w : QApplication::allWidgets())
            if (auto *v = qobject_cast<Viewer *>(w)) v->m_texOk = on && v->m_realReady, v->update();
    });
    menu->addAction(a);
    return a;
}

bool Viewer::loadMaterials() {
    static const std::vector<QImage> images = [] {  // her görünüm kendi ekran kartı kopyasını yükler, dosyalar bir kez açılır
        std::vector<QImage> r;
        for (const bool normal : {false, true})
            for (int i = 0; i < kMaterials; ++i) r.push_back(materialImage(i, normal));
        return r;
    }();
    if (std::any_of(images.begin(), images.end(), [](const QImage &im) { return im.isNull(); })) return false;
    auto *x = context()->extraFunctions();
    for (int k = 0; k < 2; ++k) {
        GLuint &t = k ? m_mapN : m_mapC;
        glGenTextures(1, &t);
        glBindTexture(GL_TEXTURE_2D_ARRAY, t);
        x->glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, kMaterialSize, kMaterialSize, kMaterials, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        for (int i = 0; i < kMaterials; ++i)
            x->glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, i, kMaterialSize, kMaterialSize, 1, GL_RGBA, GL_UNSIGNED_BYTE, images[size_t(k * kMaterials + i)].constBits());
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        if (context()->hasExtension(QByteArrayLiteral("GL_EXT_texture_filter_anisotropic"))) glTexParameterf(GL_TEXTURE_2D_ARRAY, 0x84FE, 8.0f);
    }
    glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    // HDRI ortam: RGBE saklanır, ekran kartına yarım duyarlıklı kayan nokta olarak gider
    static const std::vector<float> env = [] {
        const QImage im = QImage(QStringLiteral(":/kaplama/ortam.png")).convertToFormat(QImage::Format_RGBA8888);
        std::vector<float> d;
        if (im.width() != kEnvW || im.height() != kEnvH) return d;
        d.reserve(size_t(kEnvW) * kEnvH * 3);
        for (int y = 0; y < kEnvH; ++y) {
            const uchar *p = im.constScanLine(y);
            for (int x = 0; x < kEnvW; ++x, p += 4)
                for (int c = 0; c < 3; ++c) d.push_back(std::ldexp(float(p[c]) / 255.0f, int(p[3]) - 128));
        }
        return d;
    }();
    if (env.empty()) return false;
    glGenTextures(1, &m_envTex);
    glBindTexture(GL_TEXTURE_2D, m_envTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB16F, kEnvW, kEnvH, 0, GL_RGB, GL_FLOAT, env.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    // Gölge haritasının ham derinliği (karşılaştırmasız): gölge kenarının genişliği bundan bulunur
    x->glGenSamplers(1, &m_rawSampler);
    x->glSamplerParameteri(m_rawSampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    x->glSamplerParameteri(m_rawSampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    x->glSamplerParameteri(m_rawSampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    x->glSamplerParameteri(m_rawSampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    x->glSamplerParameteri(m_rawSampler, GL_TEXTURE_COMPARE_MODE, GL_NONE);
    return true;
}

void Viewer::initializeGL() {
    initializeOpenGLFunctions();
    if (const auto *gpu = reinterpret_cast<const char *>(glGetString(GL_RENDERER))) qApp->setProperty("furcamGpu", QString::fromLatin1(gpu));  // hata bildirimi
    glEnable(GL_DEPTH_TEST);
    glClearColor(0.16f, 0.18f, 0.21f, 1.0f);

    m_meshProg = std::make_unique<QOpenGLShaderProgram>();
    m_meshProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kMeshVs);
    m_meshProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kMeshFs);
    m_meshProg->link();

    m_realProg = std::make_unique<QOpenGLShaderProgram>();
    m_realProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kMeshVs);
    m_realProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kRealFs);
    m_realProg->link();
    m_aoProg = std::make_unique<QOpenGLShaderProgram>();
    m_aoProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kQuadVs);
    m_aoProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kAoFs);
    m_aoProg->link();
    m_quadVao.create();
    m_realReady = m_realProg->isLinked() && m_aoProg->isLinked() && loadMaterials();
    m_texOk = m_realReady && realOn();

    m_depthProg = std::make_unique<QOpenGLShaderProgram>();
    m_depthProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kDepthVs);
    m_depthProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kDepthFs);
    m_depthProg->link();
    m_floorProg = std::make_unique<QOpenGLShaderProgram>();
    m_floorProg->addShaderFromSourceCode(QOpenGLShader::Vertex, kMeshVs);
    m_floorProg->addShaderFromSourceCode(QOpenGLShader::Fragment, kFloorFs);
    m_floorProg->link();
    initShadow();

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
    std::vector<float> data(mesh.triangles.size() * 27);
    const bool hasColors = mesh.colors.size() == mesh.triangles.size();
    const bool hasVn = mesh.vnormals.size() == mesh.triangles.size() * 3;
    const QVector3D base = kMeshColor;
    inChunks(mesh.triangles.size(), [&](size_t a, size_t b) {
        float *d = data.data() + a * 27;
        for (size_t k = a; k < b; ++k) {
            const auto &t = mesh.triangles[k];
            const QVector3D c = hasColors ? mesh.colors[k] : base;
            for (int i = 0; i < 3; ++i, d += 9) {
                const QVector3D &v = t.v[i];
                const QVector3D &nn = hasVn ? mesh.vnormals[k * 3 + size_t(i)] : t.normal;
                d[0] = v.x(), d[1] = v.y(), d[2] = v.z(), d[3] = nn.x(), d[4] = nn.y(), d[5] = nn.z(), d[6] = c.x(), d[7] = c.y(), d[8] = c.z();
            }
        }
    });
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

    const Bounds sb = sceneBounds();
    const size_t stockFrom = v.size();

    // Ham parça tel kafes
    if (m_stockVisible && m_stock.valid && !m_stockEdges.empty()) {
        const QVector3D col = lightBackground() ? QVector3D(0.62f, 0.46f, 0.08f) : QVector3D(0.95f, 0.75f, 0.2f);
        for (size_t i = 0; i + 1 < m_stockEdges.size(); i += 2) line(m_stockEdges[i], m_stockEdges[i + 1], col);
    } else if (m_stockVisible && m_stock.valid && m_stockCyl) {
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

    if (m_parts.empty())
        for (size_t end = v.size(), c2 = 0; c2 < m_copies.size(); ++c2)
            for (size_t i = stockFrom; i < end; ++i) v.push_back({v[i].pos + m_copies[c2], v[i].color});

    int thick = 1;
    for (const Segment &sg : m_overlay) {
        if (sg.width <= 1) line(sg.a, sg.b, sg.color);
        thick = std::max(thick, sg.width);
    }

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
    m_boldRuns.clear();
    for (int w = 2; w <= thick; ++w) {
        const int from = int(v.size());
        for (const Segment &sg : m_overlay)
            if (sg.width == w) line(sg.a, sg.b, sg.color);
        m_boldRuns.emplace_back(from, int(v.size()) - from);
    }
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

// Z yukarı CNC koordinatlarında bakış: yaw Z etrafında, pitch yatay düzlemden yukarı (derece)
QQuaternion Viewer::lookFrom(float yaw, float pitch) {
    return QQuaternion::fromAxisAndAngle(1, 0, 0, pitch - 90.0f) * QQuaternion::fromAxisAndAngle(0, 0, 1, yaw);
}

// Fareyle serbest dönüş: ekranın kendi eksenlerinde döner, hiçbir yönde sınır ya da atlama yoktur.
// Parçanın ortası ekranda yerinde kalır (tezgah görünümünde ve yakın bakışta ekranın ortası)
void Viewer::orbit(float dx, float dy) {
    const QQuaternion turn = QQuaternion::fromAxisAndAngle(0, 1, 0, dx * 0.4f) * QQuaternion::fromAxisAndAngle(1, 0, 0, dy * 0.4f);
    const Bounds b = m_parts.empty() ? m_mesh.bounds() : Bounds();
    const QVector3D pivot = b.valid ? b.center() : m_target;
    QVector3D off = m_rot.rotatedVector(m_target - pivot);
    const bool keep = std::hypot(off.x(), off.y()) < m_scale;
    m_rot = (turn * m_rot).normalized();
    if (keep) {
        off.setZ(0);
        m_target = pivot + m_rot.conjugated().rotatedVector(off);
    }
    update();
}

QMatrix4x4 Viewer::viewMatrix() const {
    QMatrix4x4 m;
    m.translate(0, 0, -eyeDistance());
    m.rotate(m_rot);
    m.translate(-m_target);
    return m;
}

// Tezgah görünümü perspektiftir (gerçek bakış); parça görünümü ölçü için paralel kalır
constexpr float kPerspTan = 0.21f;  // yarım açı ~12 derece

float Viewer::eyeDistance() const { return m_parts.empty() || m_parallel ? m_scale * 10.0f : m_scale / kPerspTan; }

QMatrix4x4 Viewer::projMatrix() const {
    const float aspect = height() > 0 ? float(width()) / float(height()) : 1.0f;
    QMatrix4x4 p;
    if (!m_parts.empty() && m_parallel) {  // yakın bakışta büyük kafalar gözün arkasında kalmasın
        const float reach = std::max(eyeDistance(), sceneBounds().size().length() * 2.0f);
        p.ortho(-m_scale * aspect, m_scale * aspect, -m_scale, m_scale, eyeDistance() - reach, eyeDistance() + reach);
        return p;
    }
    if (!m_parts.empty()) {
        const float d = eyeDistance(), n = std::max(d * 0.08f, 5.0f), h = n * kPerspTan;
        p.frustum(-h * aspect, h * aspect, -h, h, n, d + 9000.0f);
        return p;
    }
    p.ortho(-m_scale * aspect, m_scale * aspect, -m_scale, m_scale, 0.1f, eyeDistance() + m_scale * 30.0f);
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
    const bool dim = m_texOk && lightBackground() && m_real.kind > 0 && m_real.kind < 3 && !m_parts.empty();
    const bool studio = m_texOk && !dim && lightBackground() && m_meshVertexCount > 0;
    const QVector3D t = studio ? QVector3D(0.73f, 0.775f, 0.82f) : dim ? QVector3D(0.80f, 0.815f, 0.83f) : QVector3D(m_bgTop.redF(), m_bgTop.greenF(), m_bgTop.blueF()), b = studio ? QVector3D(0.965f, 0.97f, 0.975f) : dim ? QVector3D(0.52f, 0.54f, 0.56f) : QVector3D(m_bgBottom.redF(), m_bgBottom.greenF(), m_bgBottom.blueF());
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

void Viewer::initShadow() {
    constexpr int size = 2048;
    glGenTextures(1, &m_shadowTex);
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &m_shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shadowTex, 0);
    const GLenum none = GL_NONE;
    context()->extraFunctions()->glDrawBuffers(1, &none);
    m_shadowOk = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
}

// Işık parçaya göre sabit (sol üst önden); derinlik haritası sahneyi tam kaplar
bool Viewer::paintShadow() {
    if (!m_shadowOk) return false;
    const bool machine = !m_parts.empty();
    Bounds b = m_mesh.bounds();
    if (!b.valid || m_meshVertexCount <= 0 || (!m_meshVisible && !machine)) return false;
    const QVector3D c = b.center();
    // Tezgahta gölge çalışma alanını kaplar; bakış yaklaştıkça harita küçülür, gölge keskinleşir
    const float r = machine ? std::clamp(m_scale * 1.7f, b.size().length() * 0.7f + 60.0f, m_scale > 1200.0f ? 3200.0f : 1500.0f) : std::max(b.size().length() * 0.62f, 5.0f);
    m_lightDir = (machine ? (m_lathe ? QVector3D(0.30f, -0.80f, 0.85f) : QVector3D(-0.45f, -0.80f, 0.95f)) : m_lathe ? QVector3D(-0.30f, -0.62f, 0.95f) : QVector3D(-0.42f, -0.30f, 1.0f)).normalized();
    QMatrix4x4 lv, lp;
    const float back = machine ? 4500.0f : r * 3.0f;
    lv.lookAt(c + m_lightDir * back, c, QVector3D(0, 1, 0));
    lp.ortho(-r, r, -r, r, machine ? 100.0f : r * 1.0f, machine ? 8000.0f : r * 5.5f);
    m_shadowXf = lp * lv;
    m_shadowSoft = (machine ? 7900.0f : r * 4.5f) * (machine ? 0.075f : 0.10f) / (2.0f * r);  // ışık kaynağının genişliği
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
    glViewport(0, 0, 2048, 2048);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(2.0f, 4.0f);
    m_depthProg->bind();
    m_depthProg->setUniformValue("uShadow", m_shadowXf);
    m_depthProg->setUniformValue("uModel", QMatrix4x4());
    m_depthProg->setUniformValue("uOffset", QVector3D());
    m_depthProg->setUniformValue("uClipOn", m_clipAxis > 0 ? 1 : 0);
    if (m_clipAxis > 0) m_depthProg->setUniformValue("uClip", clipPlane());
    if (m_meshVisible && m_glass <= 0) {
        m_meshVao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        m_meshVao.release();
    }
    m_depthProg->setUniformValue("uClipOn", 0);
    if (m_toolVertexCount > 0) {
        m_depthProg->setUniformValue("uModel", m_toolXf);
        m_depthProg->setUniformValue("uOffset", m_toolPos);
        m_toolVao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_toolVertexCount);
        m_toolVao.release();
    }
    if (machine) {
        m_depthProg->setUniformValue("uOffset", QVector3D());
        for (auto &p : m_parts) {
            if (p->count <= 0 || !p->visible || !p->shadow) continue;
            m_depthProg->setUniformValue("uModel", p->xf);
            p->vao.bind();
            glDrawArrays(GL_TRIANGLES, 0, p->count);
            p->vao.release();
        }
    }
    m_depthProg->release();
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
    const qreal dpr = devicePixelRatioF();
    glViewport(0, 0, int(std::lround(width() * dpr)), int(std::lround(height() * dpr)));
    return true;
}

void Viewer::paintFloor(const QMatrix4x4 &mvp) {
    const Bounds b = m_mesh.bounds();
    const Bounds sb = sceneBounds();
    const QVector3D c = b.center();
    const float r = b.size().length() * 1.1f, z = std::min(b.min.z(), sb.min.z()) - 0.02f;
    std::vector<float> d;
    for (const auto &[x, y] : {std::pair{-1.f, -1.f}, {1.f, -1.f}, {1.f, 1.f}, {-1.f, -1.f}, {1.f, 1.f}, {-1.f, 1.f}}) d.insert(d.end(), {c.x() + x * r, c.y() + y * r, z, 0, 0, 1, 1, 1, 1});
    if (!m_floorVao.isCreated()) m_floorVao.create(), m_floorVbo.create();
    m_floorVao.bind();
    m_floorVbo.bind();
    m_floorVbo.allocate(d.data(), int(d.size() * sizeof(float)));
    for (int i = 0; i < 3; ++i) {
        glEnableVertexAttribArray(GLuint(i));
        glVertexAttribPointer(GLuint(i), 3, GL_FLOAT, GL_FALSE, 9 * sizeof(float), reinterpret_cast<void *>(size_t(i) * 3 * sizeof(float)));
    }
    m_floorProg->bind();
    m_floorProg->setUniformValue("uMvp", mvp);
    m_floorProg->setUniformValue("uView", QMatrix4x4());
    m_floorProg->setUniformValue("uModel", QMatrix4x4());
    m_floorProg->setUniformValue("uShadow", m_shadowXf);
    m_floorProg->setUniformValue("uOffset", QVector3D());
    m_floorProg->setUniformValue("uShadowMap", 0);
    m_floorProg->setUniformValue("uTexel", 1.0f / 2048.0f);
    m_floorProg->setUniformValue("uStrength", lightBackground() ? 0.34f : 0.55f);
    m_floorProg->setUniformValue("uCenter", c);
    m_floorProg->setUniformValue("uRadius", r);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
    glDepthMask(GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    m_floorProg->release();
    m_floorVao.release();
}

QVector4D Viewer::clipPlane() const {
    QVector4D pl(0, 0, 0, 0);
    if (m_clipAxis <= 0) return pl;
    const float sgn = m_clipFlip ? -1.f : 1.f;
    pl[m_clipAxis - 1] = sgn;
    pl[3] = sgn * float(m_clipPos);
    return pl;
}

void Viewer::paintEdges(const QMatrix4x4 &mvp) {
    if (m_edgesDirty) {
        std::vector<LineVertex> v;
        v.reserve(m_edges.size());
        for (const QVector3D &p : m_edges) v.push_back({p, QVector3D(0.17f, 0.21f, 0.26f)});
        if (!m_edgeVao.isCreated()) m_edgeVao.create(), m_edgeVbo.create();
        m_edgeVao.bind();
        m_edgeVbo.bind();
        m_edgeVbo.allocate(v.data(), int(v.size() * sizeof(LineVertex)));
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(LineVertex), reinterpret_cast<void *>(sizeof(QVector3D)));
        m_edgeVao.release();
        m_edgesDirty = false;
    }
    if (m_edges.empty() || m_clipAxis > 0 || m_noEdges) return;  // kesitte kesilen taraftaki kenarlar havada kalmasın
    m_lineProg->bind();
    m_lineProg->setUniformValue("uMvp", mvp);
    m_edgeVao.bind();
    glDrawArrays(GL_LINES, 0, int(m_edges.size()));
    m_edgeVao.release();
    m_lineProg->release();
}

void Viewer::paintAo(const QMatrix4x4 &mvp, const QMatrix4x4 &view) {
    const qreal dpr = devicePixelRatioF();
    const int w = int(std::lround(width() * dpr)), h = int(std::lround(height() * dpr));
    if (w != m_aoW || h != m_aoH) {
        if (!m_aoTex) { glGenTextures(1, &m_aoTex); glGenTextures(1, &m_zTex); glGenFramebuffers(1, &m_aoFbo); glGenFramebuffers(1, &m_zFbo); }
        glBindTexture(GL_TEXTURE_2D, m_zTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        for (GLuint t : {m_zTex, m_aoTex}) {
            glBindTexture(GL_TEXTURE_2D, t);
            if (t == m_aoTex) glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, w, h, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, m_zFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_zTex, 0);
        const GLenum none = GL_NONE;
        context()->extraFunctions()->glDrawBuffers(1, &none);
        glBindFramebuffer(GL_FRAMEBUFFER, m_aoFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, m_aoTex, 0);
        m_aoW = w, m_aoH = h;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, m_zFbo);
    glViewport(0, 0, w, h);
    glClear(GL_DEPTH_BUFFER_BIT);
    m_depthProg->bind();
    m_depthProg->setUniformValue("uShadow", mvp);
    m_depthProg->setUniformValue("uOffset", QVector3D());
    m_depthProg->setUniformValue("uModel", QMatrix4x4());
    m_depthProg->setUniformValue("uClipOn", m_clipAxis > 0 ? 1 : 0);
    if (m_clipAxis > 0) m_depthProg->setUniformValue("uClip", clipPlane());
    if (m_meshVisible && m_glass <= 0) {
        m_meshVao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        m_meshVao.release();
    }
    m_depthProg->setUniformValue("uClipOn", 0);
    glEnable(GL_CULL_FACE);
    const bool back = view(2, 1) > 0.12f, below = view(2, 2) < -0.12f, left = view(2, 0) < -0.12f;
    for (auto &p : m_parts) {
        if (p->count <= 0 || !p->visible || p->liquid || p->glass > 0 || (p->hideBack && back) || (p->hideBelow && below) || (p->hideLeft && left)) continue;
        m_depthProg->setUniformValue("uModel", p->xf);
        p->vao.bind();
        glDrawArrays(GL_TRIANGLES, 0, p->count);
        p->vao.release();
    }
    glDisable(GL_CULL_FACE);
    if (m_toolVertexCount > 0) {
        m_depthProg->setUniformValue("uModel", m_toolXf);
        m_depthProg->setUniformValue("uOffset", m_toolPos);
        m_toolVao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_toolVertexCount);
        m_toolVao.release();
    }
    m_depthProg->release();
    glBindFramebuffer(GL_FRAMEBUFFER, m_aoFbo);
    glDisable(GL_DEPTH_TEST);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_zTex);
    m_aoProg->bind();
    m_aoProg->setUniformValue("uDepth", 0);
    m_aoProg->setUniformValue("uProj", projMatrix());
    m_aoProg->setUniformValue("uInv", projMatrix().inverted());
    m_aoProg->setUniformValue("uRadius", std::clamp(m_scale * 0.22f, 10.0f, 170.0f));
    m_quadVao.bind();
    glDrawArrays(GL_TRIANGLES, 0, 3);
    m_quadVao.release();
    m_aoProg->release();
    glEnable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
    glViewport(0, 0, w, h);
}

void Viewer::paintGL() {
    const bool real = m_texOk && m_meshVertexCount >= 0;
    if (!real) return paintScene();
    // Dönerken / oynatırken gölge daha az örnekle çizilir, görüntü durunca tam kalitede yenilenir
    m_quick = m_sincePaint.isValid() && m_sincePaint.elapsed() < 120;
    std::swap(m_meshProg, m_realProg);
    paintScene();
    std::swap(m_meshProg, m_realProg);
    context()->extraFunctions()->glBindSampler(4, 0);
    m_sincePaint.start();
    if (m_quick) m_settle.start();
}

void Viewer::paintScene() {
    const bool real = m_texOk && m_meshVertexCount >= 0;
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

    for (auto &p : m_parts) {
        if (!p->dirty) continue;
        if (!p->vao.isCreated()) p->vao.create();
        if (!p->vbo.isCreated()) p->vbo.create();
        p->count = uploadTo(p->mesh, p->vao, p->vbo);
        p->dirty = false;
    }

    const QMatrix4x4 view = viewMatrix();
    const QMatrix4x4 mvp = projMatrix() * view;
    const bool shaded = paintShadow();
    QVector3D e0 = m_real.envMin, e1 = m_real.envMax;  // yansıma ortamının sınırı
    if (real) {
        paintAo(mvp, view);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, m_aoTex);
        glActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D_ARRAY, m_mapC);
        glActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D_ARRAY, m_mapN);
        glActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D, m_shadowTex);
        context()->extraFunctions()->glBindSampler(4, m_rawSampler);
        glActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D, m_envTex);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    const bool mirrored = real && m_parts.empty() && m_copies.empty() && m_meshVisible && m_glass <= 0 && m_clipAxis == 0 && m_meshVertexCount > 0 && view(2, 2) > 0.02f && lightBackground();
    if (!mirrored && shaded && !m_lathe && m_parts.empty() && view(2, 2) > 0.02f) paintFloor(mvp);  // alttan bakışta zemin parçayı örtmesin
    m_meshProg->bind();
    m_meshProg->setUniformValue("uShadow", m_shadowXf);
    m_meshProg->setUniformValue("uShadowOn", shaded ? 1 : 0);
    m_meshProg->setUniformValue("uShadowMap", 0);
    m_meshProg->setUniformValue("uTexel", 1.0f / 2048.0f);
    m_meshProg->setUniformValue("uLightDir", m_lightDir);
    if (real) {
        m_meshProg->setUniformValue("uAo", 1);
        m_meshProg->setUniformValue("uScreen", QVector2D(float(m_aoW), float(m_aoH)));
        m_meshProg->setUniformValue("uEye", view.inverted().map(QVector3D()));
        if (!m_real.kind || m_real.kind > 2 || m_parts.empty()) {  // kabin yoksa parçanın çevresinde ışıklı oda
            const Bounds mb = m_mesh.bounds();
            const QVector3D c = mb.valid ? mb.center() : QVector3D();
            const float k = std::max(20.0f, mb.valid ? mb.size().length() : 50.0f) * 1.6f;
            e0 = c - QVector3D(k * 1.3f, k, k * 0.8f), e1 = c + QVector3D(k * 1.3f, k, k);
        }
        m_meshProg->setUniformValue("uEnvMin", e0);
        m_meshProg->setUniformValue("uEnvMax", e1);
        // Kabin yoksa ortam bakışla birlikte döner: ışık hep parçanın önünden gelir, düz yüzeyler parlamaz
        QVector2D turn(1, 0);
        if (m_parts.empty() || m_real.kind == 4)
            if (const QVector2D right(view(0, 0), view(0, 1)); right.length() > 0.05f) {
                const QVector2D u = right.normalized() * 0.70710678f;
                turn = QVector2D(u.y() - u.x(), -u.x() - u.y());  // ışıklar sol arkaya gelsin (225°)
            }
        m_meshProg->setUniformValue("uEnv", 5);
        m_meshProg->setUniformValue("uEnvRot", turn);
        m_meshProg->setUniformValue("uEnvGain", m_parts.empty() || m_real.kind == 4 ? 0.72f : 0.6f);
        // Ham yüzey: tel plakasında alt / üst yüz ve dış kenar, ötekilerde kütüğün yüzeyinde kalan yerler
        const Bounds raw = partKind() == 4 ? m_mesh.bounds() : m_real.kind == 1 && !m_parts.empty() ? Bounds{m_real.stockMin, m_real.stockMax, true} : m_stock;
        m_meshProg->setUniformValue("uRawOn", m_lathe ? (m_real.stockR > 0 ? 1 : 0) : !raw.valid || m_stockBody ? 0 : m_stockCyl && partKind() != 4 ? 2 : 1);
        m_meshProg->setUniformValue("uStockMin", raw.min);
        m_meshProg->setUniformValue("uStockMax", raw.max);
        m_meshProg->setUniformValue("uStockR", m_lathe ? m_real.stockR : 0.0f);
        m_meshProg->setUniformValue("uPart", partKind());
        m_meshProg->setUniformValue("uRot", QMatrix3x3());
        m_meshProg->setUniformValue("uMapC", 2);
        m_meshProg->setUniformValue("uMapN", 3);
        m_meshProg->setUniformValue("uShadowRaw", 4);
        m_meshProg->setUniformValue("uOrtho", m_parts.empty() || m_parallel ? 1 : 0);
        m_meshProg->setUniformValue("uFront", QVector3D(view(2, 0), view(2, 1), view(2, 2)));
        m_meshProg->setUniformValue("uSoft", m_shadowSoft);
        m_meshProg->setUniformValue("uTaps", m_quick ? 12 : 40);
        m_meshProg->setUniformValue("uFade", 0.0f);
        m_meshProg->setUniformValue("uGlass", 0.0f);
        m_meshProg->setUniformValue("uMirror", 0);
    }
    if (mirrored) {  // parlak zeminde parçanın yansıması
        const Bounds mb = m_mesh.bounds();
        const float fz = std::min(mb.min.z(), sceneBounds().min.z()) - 0.02f;
        QMatrix4x4 mir;
        mir.translate(0, 0, 2 * fz);
        mir.scale(1, 1, -1);
        m_meshProg->setUniformValue("uMirror", 1);
        m_meshProg->setUniformValue("uFloorZ", fz);
        m_meshProg->setUniformValue("uMirrorH", std::max(mb.size().z() * 1.25f, 0.18f * mb.size().length()));
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", QVector3D());
        m_meshProg->setUniformValue("uModel", mir);
        m_meshProg->setUniformValue("uClipOn", 0);
        m_meshVao.bind();
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthFunc(GL_LEQUAL);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        glDisable(GL_BLEND);
        glDepthFunc(GL_LESS);
        glClear(GL_DEPTH_BUFFER_BIT);
        m_meshVao.release();
        m_meshProg->setUniformValue("uMirror", 0);
        m_meshProg->setUniformValue("uModel", QMatrix4x4());
    }
    m_meshProg->release();
    if (mirrored && shaded) paintFloor(mvp);

    if (m_meshVertexCount > 0 && m_meshVisible && m_glass > 0) paintEdges(mvp);  // gövdesi en son
    if (m_meshVertexCount > 0 && m_meshVisible && m_glass <= 0) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", QVector3D());
        m_meshProg->setUniformValue("uModel", QMatrix4x4());
        m_meshProg->setUniformValue("uClipOn", m_clipAxis > 0 ? 1 : 0);
        if (m_clipAxis > 0) m_meshProg->setUniformValue("uClip", clipPlane());
        m_meshVao.bind();
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
        glDisable(GL_POLYGON_OFFSET_FILL);
        m_meshVao.release();
        m_meshProg->setUniformValue("uClipOn", 0);
        m_meshProg->release();
        if (real) { m_meshProg->bind(); m_meshProg->setUniformValue("uPart", 0); m_meshProg->release(); }
        if (!real || m_parts.empty() || m_real.kind >= 2) paintEdges(mvp);
        if (m_parts.empty() && m_clipAxis == 0)
            for (const QVector3D &d : m_copies) {
                QMatrix4x4 shift;
                shift.translate(d);
                m_meshProg->bind();
                m_meshProg->setUniformValue("uShadowOn", 0);
                m_meshProg->setUniformValue("uModel", shift);
                if (real) {  // her kopya aynı ışığı alır
                    m_meshProg->setUniformValue("uPart", partKind());
                    m_meshProg->setUniformValue("uEnvMin", e0 + d);
                    m_meshProg->setUniformValue("uEnvMax", e1 + d);
                }
                m_meshVao.bind();
                glEnable(GL_POLYGON_OFFSET_FILL);
                glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
                glDisable(GL_POLYGON_OFFSET_FILL);
                m_meshVao.release();
                m_meshProg->setUniformValue("uModel", QMatrix4x4());
                m_meshProg->setUniformValue("uShadowOn", shaded ? 1 : 0);
                if (real) {
                    m_meshProg->setUniformValue("uPart", 0);
                    m_meshProg->setUniformValue("uEnvMin", e0);
                    m_meshProg->setUniformValue("uEnvMax", e1);
                }
                m_meshProg->release();
                paintEdges(mvp * shift);
            }
    }

    if (m_toolVertexCount > 0) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uClipOn", 0);
        m_meshProg->setUniformValue("uOffset", m_toolPos);
        m_meshProg->setUniformValue("uModel", m_toolXf);
        m_meshProg->setUniformValue("uRot", m_toolXf.normalMatrix());
        if (real) m_meshProg->setUniformValue("uPart", 0);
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
        // Arka yüzler çizilmez: kabinin bakana dönük duvarı kendiliğinden açılır, içerisi her yönden görünür
        glEnable(GL_CULL_FACE);
        const float back = std::clamp((view(2, 1) - 0.02f) / 0.2f, 0.0f, 1.0f), below = std::clamp((-view(2, 2) - 0.02f) / 0.2f, 0.0f, 1.0f), left = std::clamp((-view(2, 0) - 0.02f) / 0.2f, 0.0f, 1.0f);
        const int glassKind = m_glass > 0 && m_meshVertexCount > 0 && m_meshVisible ? partKind() : 0;  // cam parçada düşen göbek ve duvar parçanın malzemesiyle
        for (const bool liquid : {false, true}) {
            if (liquid) {
                glEnable(GL_BLEND);
                glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
                glDepthMask(GL_FALSE);
            }
            for (auto &p : m_parts) {
                if (p->count <= 0 || !p->visible || p->liquid != liquid || p->glass > 0) continue;
                const float fade = std::max({p->hideBack ? back : 0.0f, p->hideBelow ? below : 0.0f, p->hideLeft ? left : 0.0f});
                if (fade >= 1.0f) continue;
                m_meshProg->setUniformValue("uModel", p->xf);
                m_meshProg->setUniformValue("uRot", p->xf.normalMatrix());
                m_meshProg->setUniformValue("uFade", fade);
                if (real) m_meshProg->setUniformValue("uPart", p->own ? 0 : glassKind);
                p->vao.bind();
                glDrawArrays(GL_TRIANGLES, 0, p->count);
                p->vao.release();
            }
        }
        if (real) m_meshProg->setUniformValue("uPart", glassKind);
        m_meshProg->setUniformValue("uFade", 0.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        glDisable(GL_CULL_FACE);
        m_meshProg->release();
    }

    if (m_lineVertexCount > 0) {
        m_lineProg->bind();
        m_lineProg->setUniformValue("uMvp", mvp);
        m_lineVao.bind();
        glDrawArrays(GL_LINES, 0, m_lineVertexCount);
        // Kalın çizgi: 1 piksellik çizgi, kalınlığı kadar kaydırılıp yeniden çizilir (çekirdek profilde glLineWidth yok)
        for (size_t i = 0; i < m_boldRuns.size(); ++i) {
            const auto [from, count] = m_boldRuns[i];
            if (count <= 0) continue;
            const float r = float(i + 1) * 0.5f;  // genişlik i + 2
            for (const auto &[dx, dy] : {std::pair{-1.f, 0.f}, {1.f, 0.f}, {0.f, -1.f}, {0.f, 1.f}, {0.f, 0.f}, {-0.7f, -0.7f}, {0.7f, 0.7f}, {-0.7f, 0.7f}, {0.7f, -0.7f}}) {
                m_lineProg->setUniformValue("uShift", QVector2D(dx * r * 2.0f / float(std::max(1, width())), dy * r * 2.0f / float(std::max(1, height()))));
                glDrawArrays(GL_LINES, from, count);
            }
        }
        m_lineProg->setUniformValue("uShift", QVector2D());
        m_lineVao.release();
        m_lineProg->release();
    }

    paintFaces(mvp, view);

    // Saydamlar en son: önce kesilen duvarlar, sonra parçanın gövdesi
    const bool glassMesh = m_glass > 0 && m_meshVertexCount > 0 && m_meshVisible;
    if (glassMesh || std::any_of(m_parts.begin(), m_parts.end(), [](const auto &p) { return p->glass > 0 && p->visible && p->count > 0; })) {
        m_meshProg->bind();
        m_meshProg->setUniformValue("uMvp", mvp);
        m_meshProg->setUniformValue("uView", view);
        m_meshProg->setUniformValue("uOffset", QVector3D());
        m_meshProg->setUniformValue("uShadowOn", 0);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
        glDepthMask(GL_FALSE);
        for (auto &p : m_parts) {
            if (p->count <= 0 || !p->visible || p->glass <= 0) continue;
            m_meshProg->setUniformValue("uGlass", p->glass);
            if (real) m_meshProg->setUniformValue("uPart", p->own || !glassMesh ? 0 : partKind());
            m_meshProg->setUniformValue("uModel", p->xf);
            m_meshProg->setUniformValue("uRot", p->xf.normalMatrix());
            p->vao.bind();
            glDrawArrays(GL_TRIANGLES, 0, p->count);
            p->vao.release();
        }
        if (glassMesh) {
            m_meshProg->setUniformValue("uGlass", m_glass);
            m_meshProg->setUniformValue("uModel", QMatrix4x4());
            if (real) m_meshProg->setUniformValue("uPart", partKind());
            m_meshVao.bind();
            glDrawArrays(GL_TRIANGLES, 0, m_meshVertexCount);
            m_meshVao.release();
        }
        m_meshProg->setUniformValue("uGlass", 0.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        m_meshProg->release();
    }

    if (m_triad) m_triad->update();
    if (m_labelLayer) m_labelLayer->update();
    if (m_measureLayer && m_measure) m_measureLayer->update();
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
    m_hooked = false;
    if (m_pressHook && !m_measure && e->button() == Qt::LeftButton) {
        const auto [o, d] = rayAt(e->position());
        m_hooked = m_pressHook(Press::Down, o, d);
    }
}

// ---- Ölçme ----
class MeasureLayer : public QWidget {
public:
    explicit MeasureLayer(Viewer *v) : QWidget(v), m_v(v) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        m_v->paintMeasure(p);
    }

private:
    Viewer *m_v;
};

void Viewer::setMeasure(bool on) {
    if (m_measure == on) return;
    m_measure = on;
    m_picks.clear();
    if (on && !m_measureLayer) m_measureLayer = new MeasureLayer(this);
    if (m_measureLayer) {
        m_measureLayer->setGeometry(rect());
        m_measureLayer->setVisible(on);
        m_measureLayer->raise();
    }
    if (on) setFocus();
    setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    m_hoverValid = false;
    update();
    emit measureChanged(on);
}

void Viewer::addMeasure(const measure::Element &e) {
    if (m_picks.size() >= 2) m_picks.clear();
    m_picks.push_back(e);
    update();
}

void Viewer::measureAt(const QVector3D &o, const QVector3D &d) {
    QVector3D hit;
    const int tri = m_meshVisible ? measure::hitMesh(m_mesh, o, d, hit) : -1;
    if (tri >= 0) addMeasure(m_finder.at(tri, hit));
}

measure::Result Viewer::measured() const {
    if (m_picks.empty()) return {};
    return m_picks.size() == 1 ? measure::describe(m_picks[0], m_origin, m_lathe) : measure::between(m_picks[0], m_picks[1], m_lathe);
}

void Viewer::paintMeasure(QPainter &p) {
    const QMatrix4x4 view = viewMatrix(), mvp = projMatrix() * view;
    auto S = [&](const QVector3D &q) {
        const QVector3D c = mvp.map(q);
        return QPointF((c.x() * 0.5 + 0.5) * width(), (0.5 - c.y() * 0.5) * height());
    };
    const RibbonColors &c = currentTheme().ribbon;
    const QColor cols[2] = {QColor(0xE0218A), QColor(0x1F7AE0)};
    for (size_t k = 0; k < m_picks.size(); ++k) {
        const measure::Element &e = m_picks[k];
        QPainterPath face;
        face.setFillRule(Qt::WindingFill);
        for (size_t i = 0; i < e.tris.size() && i < 6000; ++i) {
            const Triangle &t = m_mesh.triangles[size_t(e.tris[i])];
            if (view.mapVector(QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0])).z() <= 0) continue;  // arkaya bakan
            QPolygonF poly{S(t.v[0]), S(t.v[1]), S(t.v[2])};
            const double a = (poly[1].x() - poly[0].x()) * (poly[2].y() - poly[0].y()) - (poly[1].y() - poly[0].y()) * (poly[2].x() - poly[0].x());
            if (a < 0) std::swap(poly[1], poly[2]);
            face.addPolygon(poly);
            face.closeSubpath();
        }
        QColor f = cols[k];
        f.setAlpha(90);
        p.fillPath(face, f);
        p.setPen(QPen(Qt::white, 2));
        p.setBrush(cols[k]);
        p.drawEllipse(S(e.p), 5, 5);
    }
    const measure::Result r = measured();
    p.setPen(QPen(QColor(0xD2, 0x4A, 0x00), 2.4));
    p.setBrush(QColor(0xD2, 0x4A, 0x00));
    for (const auto &[a, b] : r.marks) {
        const QPointF x = S(a), y = S(b);
        p.drawLine(x, y);
        for (const QPointF &q : {x, y}) p.drawEllipse(q, 3, 3);
    }
    QFont f = p.font();
    if (!r.label.isEmpty() && !r.marks.empty()) {
        f.setPointSizeF(11);
        f.setBold(true);
        p.setFont(f);
        const QPointF m = (S(r.marks[0].first) + S(r.marks[0].second)) / 2 + QPointF(12, -12);
        const QRectF tr = QRectF(p.fontMetrics().boundingRect(r.label)).adjusted(-7, -4, 7, 4).translated(m);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xD2, 0x4A, 0x00));
        p.drawRoundedRect(tr, 5, 5);
        p.setPen(Qt::white);
        p.drawText(tr, Qt::AlignCenter, r.label);
    }
    // Sol üst köşede sonuç
    QStringList lines = r.lines;
    if (m_picks.empty()) lines << QStringLiteral("Yüzeye, deliğe ya da köşeye tıklayın.");
    else if (m_picks.size() == 1) lines << QStringLiteral("Uzaklık için ikinci yere tıklayın.");
    else lines << QStringLiteral("Yeni ölçü için tekrar tıklayın. Esc: temizle");
    const QString title = r.title.isEmpty() ? QStringLiteral("Ölçme") : r.title;
    QFont big = p.font(), small = p.font();
    big.setPointSizeF(17);
    big.setBold(true);
    small.setPointSizeF(10);
    small.setBold(false);
    const QFontMetricsF fb(big), fs(small);
    double w = fb.horizontalAdvance(title);
    for (const QString &l : lines) w = std::max(w, fs.horizontalAdvance(l));
    const QRectF box(14, 14, w + 28, fb.height() + lines.size() * (fs.height() + 3) + 20);
    p.setPen(QPen(c.border, 1));
    p.setBrush(c.field);
    p.drawRoundedRect(box, 10, 10);
    p.setFont(big);
    p.setPen(c.text);
    p.drawText(QPointF(box.left() + 14, box.top() + 9 + fb.ascent()), title);
    p.setFont(small);
    double y = box.top() + 12 + fb.height();
    for (int i = 0; i < lines.size(); ++i, y += fs.height() + 3) {
        p.setPen(i + 1 == lines.size() ? c.dim : c.text);
        p.drawText(QPointF(box.left() + 14, y + fs.ascent()), lines[i]);
    }
}

void Viewer::keyPressEvent(QKeyEvent *e) {
    if (m_measure && e->key() == Qt::Key_Escape) {
        if (m_picks.empty()) setMeasure(false);
        else m_picks.clear(), update();
        return;
    }
    QOpenGLWidget::keyPressEvent(e);
}

void Viewer::resizeEvent(QResizeEvent *e) {
    QOpenGLWidget::resizeEvent(e);
    if (m_measureLayer) m_measureLayer->setGeometry(rect());
    if (m_labelLayer) m_labelLayer->setGeometry(rect());
}

void Viewer::mouseReleaseEvent(QMouseEvent *e) {
    if (m_hooked) {
        if (e->button() != Qt::LeftButton) return;
        m_hooked = false;
        const auto [o, d] = rayAt(e->position());
        if (m_pressHook) m_pressHook(Press::Up, o, d);
        return;
    }
    if (m_measure && !m_dragged) {
        if (e->button() == Qt::RightButton) m_picks.clear(), update();
        if (e->button() != Qt::LeftButton || width() <= 0 || height() <= 0) return;
        updateHover(e->position().toPoint());
        if (m_hoverValid) {
            measure::Element el;
            el.kind = measure::Element::Point;
            el.p = m_hover.p;
            addMeasure(el);
            return;
        }
        const QMatrix4x4 inv = (projMatrix() * viewMatrix()).inverted();
        const float nx = 2.0f * float(e->position().x()) / width() - 1.0f, ny = 1.0f - 2.0f * float(e->position().y()) / height();
        const QVector3D o = inv.map(QVector3D(nx, ny, -1.0f));
        measureAt(o, (inv.map(QVector3D(nx, ny, 1.0f)) - o).normalized());
        return;
    }
    if (e->button() != Qt::LeftButton || m_dragged) return;
    const bool add = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    if (m_rayPick && width() > 0 && height() > 0) {
        const QMatrix4x4 inv = (projMatrix() * viewMatrix()).inverted();
        const float nx = 2.0f * float(e->position().x()) / width() - 1.0f, ny = 1.0f - 2.0f * float(e->position().y()) / height();
        const QVector3D o = inv.map(QVector3D(nx, ny, -1.0f)), far = inv.map(QVector3D(nx, ny, 1.0f));
        const double px = (inv.map(QVector3D(nx + 2.0f / width(), ny, -1.0f)) - o).length();
        emit rayPicked(o, (far - o).normalized(), px, add);
        return;
    }
    updateHover(e->position().toPoint());
    QVector3D hit;
    if (m_hoverValid) emit pointPicked(m_hover.p, add);
    else if (pick(e->position().toPoint(), hit, &m_pickedTri)) emit pointPicked(hit, add);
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
bool Viewer::pick(const QPoint &sp, QVector3D &hit, int *triangle) const {
    if (m_mesh.empty() || width() <= 0 || height() <= 0) return false;
    const QMatrix4x4 inv = (projMatrix() * viewMatrix()).inverted();
    const float nx = 2.0f * (sp.x() + 0.5f) / width() - 1.0f, ny = 1.0f - 2.0f * (sp.y() + 0.5f) / height();
    const QVector3D o = inv.map(QVector3D(nx, ny, -1.0f)), far = inv.map(QVector3D(nx, ny, 1.0f));
    const QVector3D d = far - o;
    float best = 2.0f;
    for (size_t k = 0; k < m_mesh.triangles.size(); ++k) {
        const Triangle &t = m_mesh.triangles[k];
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
        if (tt > 0 && tt < best) {
            best = tt;
            if (triangle) *triangle = int(k);
        }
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
        bool hand = false;
        if (m_pressHook && !m_measure) {
            const auto [o, dir] = rayAt(e->position());
            hand = m_pressHook(Press::Hover, o, dir);
        }
        if (hand != m_hand) {
            m_hand = hand;
            if (hand) setCursor(Qt::PointingHandCursor);
            else unsetCursor();
        }
        return;
    }
    if (m_hooked) return;
    m_hoverValid = false;
    if (e->buttons() & Qt::LeftButton) {
        orbit(float(d.x()), float(d.y()));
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
    const float steps = e->angleDelta().y() / 120.0f, before = m_scale;
    m_scale = std::clamp(m_scale * std::pow(0.85f, steps), 1.0f, 20000.0f);
    if (m_zoomCursor && height() > 0) {  // farenin altındaki yer ekranda kalır
        const float k = (before - m_scale) * 2.0f / float(height());
        const QVector3D move(float(e->position().x() - width() / 2.0) * k, float(height() / 2.0 - e->position().y()) * k, 0);
        m_target += m_rot.conjugated().rotatedVector(move);
    }
    update();
}
