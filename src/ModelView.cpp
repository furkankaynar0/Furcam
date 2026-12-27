#include "ModelView.h"
#include "Art.h"
#include "Theme.h"

#include <QKeyEvent>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace {
double len(QPointF p) { return std::hypot(p.x(), p.y()); }
double dot(QPointF a, QPointF b) { return a.x() * b.x() + a.y() * b.y(); }
double cross(QPointF a, QPointF b) { return a.x() * b.y() - a.y() * b.x(); }
QPointF unit(QPointF p) {
    const double l = len(p);
    return l > 1e-12 ? p / l : QPointF(1, 0);
}
QPointF perpLeft(QPointF p) { return {-p.y(), p.x()}; }
constexpr double kPi = 3.14159265358979323846;

QString num(double v, int dec = 3) {
    QString s = QString::number(v, 'f', dec);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(QLatin1Char('.'))) s.chop(1);
    }
    return s == QLatin1String("-0") ? QStringLiteral("0") : s;
}

const QColor kInk(0x15, 0x24, 0x2F), kDim(0x1F, 0x5F, 0xB0), kOk(0x1B, 0x7F, 0x4B);
QColor accent() { return currentTheme().ribbon.accentBright; }
// Koyu temada çizgiler açık renk olur
QColor ink(const Viewer *v) { return v->lightBackground() ? kInk : QColor(0xE6, 0xEC, 0xF1); }
QColor dimInk(const Viewer *v) { return v->lightBackground() ? kDim : QColor(0x7F, 0xB2, 0xF2); }

QFont cond(double px, bool bold = true) {
    QFont f(art::condensed());
    f.setPixelSize(int(px));
    f.setBold(bold);
    return f;
}

// Yuvarlak köşeli etiket; dikdörtgenini döndürür
QRectF pill(QPainter &p, QPointF c, const QString &t, const QColor &fill, const QColor &border, const QColor &text, double px = 14) {
    p.setFont(cond(px));
    const double w = QFontMetricsF(p.font()).horizontalAdvance(t) + 14, h = px + 8;
    const QRectF r(c.x() - w / 2, c.y() - h / 2, w, h);
    p.setPen(QPen(border, 1.2));
    p.setBrush(fill);
    p.drawRoundedRect(r, 5, 5);
    p.setPen(text);
    p.drawText(r, Qt::AlignCenter, t);
    return r;
}

void arrowHead(QPainter &p, QPointF tip, QPointF dir, const QColor &c, double s = 9) {
    const QPointF u = unit(dir), n = perpLeft(u);
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawPolygon(QPolygonF({tip, tip - u * s + n * s * 0.36, tip - u * s - n * s * 0.36}));
}

bool isRound(const SkEntity &e) { return e.type == SkEntity::Arc || e.type == SkEntity::Circle; }
SkConstraint make(SkConstraint::Type t, std::vector<int> p, std::vector<int> e, double v = 0) {
    SkConstraint c;
    c.type = t;
    c.p = std::move(p);
    c.e = std::move(e);
    c.value = v;
    return c;
}
}  // namespace

// Çizgi, ölçü ve işaretler: OpenGL ekranının üstünde saydam katman (OpenGL içinde QPainter her sürücüde çizmiyor)
class ModelView::TopLayer : public QWidget {
public:
    explicit TopLayer(ModelView *v) : QWidget(v), m_v(v) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override { m_v->paintTop(); }

private:
    ModelView *m_v;
};

ModelView::ModelView(QWidget *parent) : Viewer(parent) {
    m_top = new TopLayer(this);
    setStockVisible(false);
    setSnapEnabled(false);
    setFocusPolicy(Qt::StrongFocus);
}

void ModelView::setModel(SolidModel *m) { m_model = m; }

// ============================================================================================
// Dönüşümler
// ============================================================================================
const QMatrix4x4 &ModelView::mvp() const {
    const QVector<float> k{m_rot.scalar(), m_rot.x(), m_rot.y(), m_rot.z(), m_scale, m_target.x(), m_target.y(), m_target.z(), float(width()), float(height())};
    if (k != m_mvpKey) {
        m_mvpKey = k;
        m_mvp = projMatrix() * viewMatrix();
    }
    return m_mvp;
}
QPointF ModelView::toScreen(const Vec3 &p) const {
    const QVector3D c = mvp().map(p.q());
    return {(c.x() * 0.5 + 0.5) * width(), (0.5 - c.y() * 0.5) * height()};
}
double ModelView::mmPerPx() const { return 2.0 * m_scale / std::max(1, height()); }

void ModelView::ray(QPointF s, Vec3 &o, Vec3 &d) const {
    // Ortografik: yön bütün ekranda aynı
    const QMatrix4x4 v = viewMatrix();
    const Vec3 right{v(0, 0), v(0, 1), v(0, 2)}, up{v(1, 0), v(1, 1), v(1, 2)}, back{v(2, 0), v(2, 1), v(2, 2)};
    const double k = mmPerPx();
    const Vec3 t{m_target.x(), m_target.y(), m_target.z()};
    d = back * -1;
    o = t + right * ((s.x() - width() / 2.0) * k) + up * ((height() / 2.0 - s.y()) * k) + back * double(eyeDistance());
}
bool ModelView::toPlane(QPointF s, const Frame &f, QPointF &q) const {
    Vec3 o, d;
    ray(s, o, d);
    const double k = d.dot(f.n);
    if (std::abs(k) < 1e-3) return false;
    q = f.to2d(o + d * ((f.o - o).dot(f.n) / k));
    return true;
}

void ModelView::lookAt(const Frame &f) {
    if (std::abs(f.n.z) > 0.9999) m_rot = lookFrom(0, f.n.z > 0 ? 90 : -90);
    else m_rot = lookFrom(float(std::atan2(-f.n.x, -f.n.y) * 180 / kPi), float(std::asin(std::clamp(f.n.z, -1.0, 1.0)) * 180 / kPi));
    update();
}

// ============================================================================================
// Model
// ============================================================================================
void ModelView::refreshModel() {
    if (!m_model) return;
    m_hFace = m_hEdge = m_hRegion = -1;
    refreshColors();
    // Kenar çizgileri
    std::vector<Segment> seg;
    const QVector3D col = lightBackground() ? QVector3D(0.13f, 0.2f, 0.26f) : QVector3D(0.05f, 0.07f, 0.09f);
    if (m_display != 1 && m_clipAxis == 0)
        for (const ModelEdge &e : m_model->edges())
            for (size_t i = 0; i + 1 < e.pts.size(); ++i) seg.push_back({e.pts[i], e.pts[i + 1], col});
    m_overlay = seg;
    m_gridStep = 0;
    // Sahne sınırı: parça ve görünen çizimler
    Bounds b = m_model->mesh().bounds();
    for (const auto &f : m_model->features) {
        if (f.type != ModelFeature::SketchF || (!shownSketches.count(f.id) && f.id != m_sketch)) continue;
        Frame fr;
        QPointF a, z;
        if (!m_model->frame(f, fr) || !f.sketch.bounds(a, z)) continue;
        b.expand(fr.at(a).q());
        b.expand(fr.at(z).q());
    }
    for (const RefShape &r : refShapes)
        if (!r.plane && r.on)
            for (const QVector3D &p : r.pts) b.expand(p);
    setFitBox(b);
    if (m_sketch) {
        const ModelFeature *f = m_model->find(m_sketch);
        if (f) m_model->frame(*f, m_frame);
    }
    m_linesDirty = true;
    update();
}

void ModelView::refreshColors() {
    if (!m_model) return;
    const bool check = !m_check.empty();
    Mesh m = check ? m_check : m_model->mesh();
    const auto &faces = m_model->faces();
    std::vector<char> on(faces.size(), 0);
    const QString tag = QStringLiteral("f%1:").arg(m_accent);
    for (size_t i = 0; i < faces.size(); ++i)
        if (m_accent && faces[i].ref.key.startsWith(tag)) on[i] = 1;
    for (const Sel &s : selection)
        if (s.face) {
            const int k = m_model->faceIndex(s.ref);
            if (k >= 0) on[size_t(k)] = 2;
        }
    if (m_hFace >= 0 && m_hFace < int(on.size()) && on[size_t(m_hFace)] != 2) on[size_t(m_hFace)] = 3;
    const QVector3D c[4] = {{0.74f, 0.78f, 0.83f}, {0.98f, 0.66f, 0.40f}, {0.97f, 0.50f, 0.20f}, {0.86f, 0.80f, 0.74f}};
    m.colors.resize(m.triangles.size());
    for (size_t i = 0; i < m.triangles.size(); ++i) {
        const int k = on[size_t(std::clamp(m.triangles[i].face, 0, int(on.size()) - 1))];
        if (!check) m.colors[i] = c[k];
        else if (k == 2 || k == 3) m.colors[i] = m.colors[i] * 0.55f + QVector3D(1, 1, 1) * (k == 2 ? 0.45f : 0.2f);  // seçili yüzey açılır, rengi okunur kalır
    }
    m_mesh = std::move(m);
    m_meshDirty = true;
    update();
}

// Görünen her şeyi, sağdaki pencerenin örtmediği alana sığdırır
void ModelView::fitModel() {
    const QMatrix4x4 v = viewMatrix();
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    auto add = [&](const QVector3D &p) {
        const QVector3D q = v.map(p);
        x0 = std::min<double>(x0, q.x()), x1 = std::max<double>(x1, q.x());
        y0 = std::min<double>(y0, q.y()), y1 = std::max<double>(y1, q.y());
    };
    for (const Triangle &t : m_mesh.triangles)
        for (const QVector3D &p : t.v) add(p);
    for (const RefShape &r : refShapes)
        if (!r.plane && r.on)
            for (const QVector3D &p : r.pts) add(p);
    if (m_model) {
        std::set<int> ids = shownSketches;
        if (m_sketch) ids.insert(m_sketch);
        for (int id : ids) {
            const ModelFeature *f = m_model->find(id);
            Frame fr;
            if (!f || !m_model->frame(*f, fr)) continue;
            for (const auto &e : f->sketch.ents)
                if (!Sketch::reserved(e.first))
                    for (QPointF q : f->sketch.polyline(e.first, 0.5)) add(fr.at(q).q());
        }
    }
    if (x1 < x0) {
        fitAll();
        m_scale = 90;
        return;
    }
    const double w = std::max(200, width() - m_covered), h = std::max(100, height());
    const double mm = std::max({(x1 - x0) / (w * 0.84), (y1 - y0) / (h * 0.74), 1e-3});
    m_scale = std::max(1.0f, float(mm * h / 2));
    const QVector3D c = v.map(m_target);
    const QVector3D d(float((x0 + x1) / 2 + m_covered * mm / 2) - c.x(), float((y0 + y1) / 2) - c.y(), 0);
    m_target += v.inverted().mapVector(d);
    update();
}

void ModelView::setPick(Pick p) {
    m_pick = p;
    m_hEdge = m_hRegion = -1;
    if (m_hFace >= 0) {
        m_hFace = -1;
        refreshColors();
    }
    update();
}
void ModelView::setCheck(Mesh m) { m_check = std::move(m); }
void ModelView::setAccentFeature(int id) {
    if (m_accent == id) return;
    m_accent = id;
    refreshColors();
}
void ModelView::setRegions(int sketchId, std::vector<SketchRegion> r, std::vector<char> on) {
    m_regionSketch = sketchId;
    m_regions = std::move(r);
    m_regionOn = std::move(on);
    m_regionOn.resize(m_regions.size(), 0);
    m_hRegion = -1;
    update();
}
void ModelView::setArrow(bool on, const Vec3 &o, const Vec3 &dir, double l, const QString &t) {
    m_arrow = on;
    m_arrowO = o;
    m_arrowD = dir;
    m_arrowL = l;
    m_arrowT = t;
    update();
}

int ModelView::rayFace(QPointF s, Vec3 *hit) const {
    Vec3 o, d;
    ray(s, o, d);
    double best = 1e300;
    int face = -1;
    for (const Triangle &t : m_mesh.triangles) {
        const Vec3 a{t.v[0].x(), t.v[0].y(), t.v[0].z()}, b{t.v[1].x(), t.v[1].y(), t.v[1].z()}, c{t.v[2].x(), t.v[2].y(), t.v[2].z()};
        const Vec3 e1 = b - a, e2 = c - a, pv = d.cross(e2);
        const double det = e1.dot(pv);
        if (std::abs(det) < 1e-14) continue;
        const Vec3 tv = o - a;
        const double u = tv.dot(pv) / det;
        if (u < 0 || u > 1) continue;
        const Vec3 qv = tv.cross(e1);
        const double v = d.dot(qv) / det;
        if (v < 0 || u + v > 1) continue;
        const double k = e2.dot(qv) / det;
        if (k < best) {
            best = k;
            face = t.face;
        }
    }
    if (face >= 0 && hit) *hit = o + d * best;
    return face;
}

int ModelView::nearEdge(QPointF s) const {
    if (!m_model) return -1;
    Vec3 o, d, hit;
    ray(s, o, d);
    const double depth = rayFace(s, &hit) >= 0 ? (hit - o).dot(d) : 1e300;
    const double slack = 8 * mmPerPx() + 1e-3;
    int best = -1;
    double bd = 7;
    for (size_t i = 0; i < m_model->edges().size(); ++i) {
        const auto &pts = m_model->edges()[i].pts;
        QPointF a = toScreen({pts[0].x(), pts[0].y(), pts[0].z()});
        for (size_t k = 1; k < pts.size(); ++k) {
            const QPointF b = toScreen({pts[k].x(), pts[k].y(), pts[k].z()});
            const QPointF ab = b - a;
            const double t = std::clamp(dot(s - a, ab) / std::max(1e-9, dot(ab, ab)), 0.0, 1.0);
            const double dd = len(a + ab * t - s);
            if (dd < bd) {
                const QVector3D q = pts[k - 1] + (pts[k] - pts[k - 1]) * float(t);
                if ((Vec3{q.x(), q.y(), q.z()} - o).dot(d) <= depth + slack) {
                    bd = dd;
                    best = int(i);
                }
            }
            a = b;
        }
    }
    return best;
}

int ModelView::regionAt(QPointF s) const {
    if (!m_model || m_regions.empty()) return -1;
    const ModelFeature *f = m_model->find(m_regionSketch);
    Frame fr;
    QPointF q;
    if (!f || !m_model->frame(*f, fr) || !toPlane(s, fr, q)) return -1;
    int best = -1;
    for (size_t i = 0; i < m_regions.size(); ++i)
        if (m_regions[i].contains(q) && (best < 0 || m_regions[i].area < m_regions[size_t(best)].area)) best = int(i);
    return best;
}

void ModelView::hoverSolid(QPointF s) {
    int face = -1, edge = -1, reg = -1;
    if (m_pick == PickRegions) reg = regionAt(s);
    if (m_pick == PickEdges || m_pick == PickAny) edge = nearEdge(s);
    if ((m_pick == PickFaces || m_pick == PickAny) && edge < 0) face = rayFace(s);
    if (edge != m_hEdge || reg != m_hRegion) {
        m_hEdge = edge;
        m_hRegion = reg;
        update();
    }
    if (face != m_hFace) {
        m_hFace = face;
        refreshColors();
    }
    setCursor(face >= 0 || edge >= 0 || reg >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

// ============================================================================================
// Çizim: başlat / bitir
// ============================================================================================
Sketch *ModelView::sketch() const {
    ModelFeature *f = m_model ? m_model->find(m_sketch) : nullptr;
    return f ? &f->sketch : nullptr;
}

void ModelView::beginSketch(int id) {
    m_sketch = id;
    setAxesVisible(false);
    const ModelFeature *f = m_model->find(id);
    if (f) m_model->frame(*f, m_frame);
    selPts.clear();
    selEnts.clear();
    selCons.clear();
    m_tool = Select;
    m_clicks.clear();
    m_relP.clear();
    m_relE.clear();
    m_hasPreview = false;
    m_hFace = m_hEdge = -1;
    lookAt(m_frame);
    refreshModel();
    refreshSketch();
    // Boş çizimde A4 kadar alan, doluysa çizim sığar
    QPointF a, b;
    if (f && f->sketch.bounds(a, b)) {
        const double w = b.x() - a.x(), h = b.y() - a.y(), asp = double(std::max(1, width())) / std::max(1, height());
        m_target = m_frame.at((a + b) / 2).q();
        m_scale = float(std::max({h * 0.75, w * 0.75 / asp, 5.0}));
    } else if (m_model->hasSolid()) fitAll();
    else {
        m_target = m_frame.o.q();
        m_scale = 100;
    }
    setFocus();
    emit toolChanged();
}

void ModelView::endSketch() {
    if (m_editor) m_editor->deleteLater();
    m_editor = nullptr;
    m_editCon = 0;
    m_sketch = 0;
    setAxesVisible(true);
    m_clicks.clear();
    m_hasPreview = false;
    m_fields.clear();
    m_labels.clear();
    m_badges.clear();
    m_overlay.clear();
    setCursor(Qt::ArrowCursor);
    refreshModel();
}

void ModelView::sketchReset() {
    selPts.clear();
    selEnts.clear();
    selCons.clear();
    m_clicks.clear();
    m_relP.clear();
    m_relE.clear();
    m_drag = NoDrag;
    if (m_editor) m_editor->deleteLater();
    m_editor = nullptr;
    m_editCon = 0;
    refreshSketch();
    updatePreview();
}

void ModelView::refreshSketch() {
    Sketch *s = sketch();
    if (!s) return;
    m_hEnt = m_hPt = m_hCon = -1;
    for (auto *st : {&selEnts, &selPts})
        for (auto it = st->begin(); it != st->end();) {
            const bool ok = st == &selEnts ? s->ents.count(*it) > 0 : s->pts.count(*it) > 0;
            it = ok ? std::next(it) : st->erase(it);
        }
    m_free = s->freePoints();
    m_skRegions = m_model->regions(*s);
    // Açık uçlar: başka bir çizgiye değmeyen
    std::map<int, int> n;
    for (const auto &e : s->ents) {
        if (Sketch::reserved(e.first) || e.second.construction) continue;
        if (e.second.type == SkEntity::Line) ++n[e.second.p[0]], ++n[e.second.p[1]];
        else if (e.second.type == SkEntity::Arc) ++n[e.second.p[1]], ++n[e.second.p[2]];
        else if (e.second.type == SkEntity::Spline) ++n[e.second.p.front()], ++n[e.second.p.back()];
    }
    m_open.clear();
    for (const auto &k : n) {
        if (k.second != 1) continue;
        const QPointF q = s->at(k.first);
        bool touch = false;
        for (const auto &e : s->ents) {
            if (Sketch::reserved(e.first) || e.second.construction || e.second.type == SkEntity::Text) continue;
            if (std::find(e.second.p.begin(), e.second.p.end(), k.first) != e.second.p.end()) continue;
            if (s->distanceTo(e.first, q) < 1e-4) touch = true;
        }
        if (!touch) m_open.push_back(q);
    }
    update();
}

double ModelView::smallestInner() const {
    const Sketch *s = sketch();
    double r = -1;
    if (s)
        for (const auto &e : s->ents)
            if (e.second.type == SkEntity::Arc && !e.second.construction && (r < 0 || e.second.r < r)) r = e.second.r;
    return r;
}

void ModelView::setTool(Tool t) {
    const bool sel = t == Mirror || t == Pattern || t == Move;
    m_tool = t;
    m_clicks.clear();
    m_relP.clear();
    m_relE.clear();
    m_fields.clear();
    m_field = 0;
    m_selecting = sel && selEnts.empty();
    if (t >= Tangent && t <= Construction) {
        // Seçim yeterliyse bağ hemen kurulur
        m_relP.assign(selPts.begin(), selPts.end());
        m_relE.assign(selEnts.begin(), selEnts.end());
        if (tryRelation()) {
            m_tool = Select;
        } else {
            m_relP.clear();
            m_relE.clear();
        }
    } else if (t == Dim) {
        if (selPts.size() + selEnts.size() <= 2) {
            m_relP.assign(selPts.begin(), selPts.end());
            m_relE.assign(selEnts.begin(), selEnts.end());
        }
    }
    if (!sel && t != Select) {
        selPts.clear();
        selEnts.clear();
        selCons.clear();
    }
    setCursor(m_tool == Select ? Qt::ArrowCursor : Qt::CrossCursor);
    m_hEdge = -1;
    refreshFields();
    updatePreview();
    emit toolChanged();
    emit statusChanged();
}

void ModelView::optionsChanged() {
    refreshFields();
    updatePreview();
}

QString ModelView::prompt() const {
    const size_t n = m_clicks.size();
    auto T = [](const char *s) { return QString::fromUtf8(s); };
    switch (m_tool) {
    case Select: return T("Seç, sürükle; değiştirmek için ölçüye tıkla");
    case Line: return n ? T("Çizgi: noktaya tıkla ya da boy ve açı yaz") : T("Çizgi: ilk noktaya tıkla");
    case Arc: return n == 0 ? T("Yay: baş noktaya tıkla") : n == 1 ? T("Yay: son noktaya tıkla") : T("Yay: ortasından bir yere tıkla ya da R yaz");
    case Circle: return n ? T("Daire: kenarına tıkla ya da çap yaz") : T("Daire: merkeze tıkla");
    case Rect: return n ? T("Dikdörtgen: karşı köşeye tıkla ya da en, boy yaz (Tab ile geç)") : opt.rectCenter ? T("Dikdörtgen: ortasına tıkla") : T("Dikdörtgen: ilk köşeye tıkla");
    case Polygon: return n ? T("Çokgen: köşesine tıkla ya da çap yaz") : T("Çokgen: merkeze tıkla");
    case Slot: return n == 0 ? T("Kanal: ilk merkeze tıkla") : n == 1 ? T("Kanal: ikinci merkeze tıkla") : T("Kanal: kenarına tıkla ya da genişlik yaz");
    case Spline: return n < 2 ? T("Eğri: geçeceği noktalara tıkla") : T("Eğri: devam et; Enter bitirir, ilk noktaya tıklayınca kapanır");
    case Text: return T("Yazı: sol alt köşesine tıkla");
    case Trim: return T("Kırp: silinecek parçaya tıkla");
    case Extend: return T("Uzat: uzayacak uca yakın tıkla");
    case Fillet: return m_relE.empty() ? T("Köşe R: köşeye tıkla ya da R yaz, Enter") : T("Köşe R: ikinci çizgiye tıkla");
    case Chamfer: return m_relE.empty() ? T("Köşe pah: köşeye tıkla ya da pah yaz, Enter") : T("Köşe pah: ikinci çizgiye tıkla");
    case Offset: return n ? T("Ofset: tarafına tıkla ya da mesafe yaz") : T("Ofset: çizgiye tıkla (bağlı olanlar birlikte)");
    case Mirror: return m_selecting ? T("Aynala: çizgileri seç, Enter'a bas") : T("Aynala: ayna çizgisine ya da eksene tıkla");
    case Pattern: return m_selecting ? T("Çoğalt: çizgileri seç, sonra sağda adedi gir") : T("Çoğalt: sağda adet ve aralık gir, Uygula");
    case Move: return m_selecting ? T("Taşı: çizgileri seç, sonra sağda değer gir") : T("Taşı: sağda değer gir, Uygula");
    case Dim: return m_relP.empty() && m_relE.empty() ? T("Ölçü: çizgiye, daireye ya da noktaya tıkla") : T("Ölçü: yazının yerine tıkla ya da ikinci çizgiyi seç");
    case Tangent: return T("Teğet: iki çizgiye tıkla (biri yay ya da daire)");
    case Concentric: return T("Eş merkez: iki daireye ya da yaya tıkla");
    case Perp: return T("Dik: iki çizgiye tıkla");
    case Parallel: return T("Paralel: iki çizgiye tıkla");
    case Equal: return T("Eşit: iki çizgiye ya da iki daireye tıkla");
    case Horizontal: return T("Yatay: çizgiye ya da iki noktaya tıkla");
    case Vertical: return T("Düşey: çizgiye ya da iki noktaya tıkla");
    case Symmetric: return T("Simetrik: iki noktaya, sonra ayna çizgisine tıkla");
    case Coincident: return T("Çakıştır: noktaya, sonra öteki noktaya ya da çizgiye tıkla");
    case Midpoint: return T("Orta nokta: noktaya, sonra çizgiye tıkla");
    case Fix: return T("Sabitle: noktaya ya da çizgiye tıkla");
    case Construction: return T("Yardımcı: çizgiye tıkla (kesikli olur, bölge oluşturmaz)");
    case Project: return T("Kenar al: parçanın kenarına tıkla");
    case ToolCount: break;
    }
    return {};
}

// ============================================================================================
// Yakalama
// ============================================================================================
QPointF ModelView::tidy(QPointF q) const {
    double st;
    if (opt.snapGrid && m_gridStep > 0) st = m_gridStep;
    else st = std::pow(10.0, std::floor(std::log10(std::max(1e-6, mmPerPx() * 4))));
    return {std::round(q.x() / st) * st, std::round(q.y() / st) * st};
}

int ModelView::pointAt(QPointF s) const {
    const Sketch *k = sketch();
    if (!k) return -1;
    int best = -1;
    double bd = 9;
    const std::set<int> used = k->usedPoints();
    for (const auto &p : k->pts) {
        if (p.first != Sketch::kOrigin && (Sketch::reserved(p.first) || !used.count(p.first))) continue;
        const double d = len(toScreen(m_frame.at(p.second.q())) - s) + (p.first == Sketch::kOrigin ? 0.5 : 0);
        if (d < bd) {
            bd = d;
            best = p.first;
        }
    }
    return best;
}

int ModelView::entAt(QPointF s, bool axes) const {
    const Sketch *k = sketch();
    QPointF q;
    if (!k || !toPlane(s, m_frame, q)) return -1;
    const double mm = mmPerPx();
    int best = -1;
    double bd = 8 * mm;
    for (const auto &e : k->ents) {
        if (Sketch::reserved(e.first)) continue;
        double d;
        if (e.second.type == SkEntity::Text) {
            QRectF r;
            for (const auto &l : k->textLoops(e.first)) r |= QPolygonF(QList<QPointF>(l.begin(), l.end())).boundingRect();
            d = r.contains(q) ? 0.5 * mm : 1e300;
        } else d = k->distanceTo(e.first, q);
        if (d < bd) {
            bd = d;
            best = e.first;
        }
    }
    if (best < 0 && axes) {
        if (std::abs(q.y()) < 7 * mm) return Sketch::kAxisX;
        if (std::abs(q.x()) < 7 * mm) return Sketch::kAxisY;
    }
    return best;
}

ModelView::Snap ModelView::snapAt(QPointF scr) const {
    Snap r;
    const Sketch *k = sketch();
    QPointF q;
    if (!k || !toPlane(scr, m_frame, q)) return r;
    r.q = q;
    const double mm = mmPerPx(), tol = 9 * mm;
    const size_t n = m_clicks.size();
    const bool dirTool = (m_tool == Line && n == 1) || (m_tool == Slot && n == 1) || (m_tool == Polygon && n == 1);
    const bool hasFrom = dirTool || (m_tool == Circle && n == 1);
    const Snap *from = hasFrom ? &m_clicks.back() : nullptr;

    if (opt.snapPoint) {
        const int p = pointAt(scr);
        if (p >= 0 && !(from && from->point == p)) {
            r.point = p;
            r.q = k->at(p);
            r.kind = Snap::End;
            for (const auto &e : k->ents)
                if (isRound(e.second) && e.second.p[0] == p) r.kind = Snap::Center;
            return r;
        }
        if (m_tool == Spline && n > 2 && len(m_clicks[0].q - q) < tol) {
            r.q = m_clicks[0].q;
            r.kind = Snap::End;
            return r;
        }
    }
    // Yakındaki çizgiler
    std::vector<std::pair<double, int>> near;
    for (const auto &e : k->ents) {
        if (e.second.type == SkEntity::Text) continue;
        const double d = Sketch::reserved(e.first) ? std::abs(e.first == Sketch::kAxisX ? q.y() : q.x()) : k->distanceTo(e.first, q);
        if (d < tol) near.push_back({d + (Sketch::reserved(e.first) ? tol * 0.3 : 0), e.first});
    }
    std::sort(near.begin(), near.end());
    if (opt.snapPoint && near.size() >= 2) {
        for (QPointF x : k->intersections(near[0].second, near[1].second))
            if (len(x - q) < tol) {
                r.q = x;
                r.kind = Snap::Cross;
                r.ent = near[0].second;
                r.ent2 = near[1].second;
                return r;
            }
    }
    const int ent = near.empty() ? -1 : near[0].second;
    const SkEntity *E = ent >= 0 ? &k->ents.at(ent) : nullptr;
    if (opt.snapPoint && E && !Sketch::reserved(ent)) {
        if (E->type == SkEntity::Line) {
            const QPointF m = (k->at(E->p[0]) + k->at(E->p[1])) / 2;
            if (len(m - q) < tol) {
                r.q = m;
                r.ent = ent;
                r.kind = Snap::Mid;
                return r;
            }
        }
    }
    if (from && opt.snapDir) {
        const QPointF f = from->q, d = q - f;
        // Başlangıcın bağlı olduğu eğriye teğet / dik
        if (dirTool && from->point >= 0 && len(d) > tol) {
            for (const auto &e : k->ents) {
                if (Sketch::reserved(e.first) || e.second.construction) continue;
                QPointF t;
                bool line = false;
                if (e.second.type == SkEntity::Arc && (e.second.p[1] == from->point || e.second.p[2] == from->point)) t = perpLeft(f - k->at(e.second.p[0]));
                else if (e.second.type == SkEntity::Line && (e.second.p[0] == from->point || e.second.p[1] == from->point)) {
                    t = perpLeft(k->at(e.second.p[1]) - k->at(e.second.p[0]));
                    line = true;
                } else continue;
                t = unit(t);
                const double off = std::abs(cross(t, d));
                const bool hv = std::abs(t.x()) < 1e-6 || std::abs(t.y()) < 1e-6;
                if (off < tol * 0.7 && !hv) {
                    r.q = f + t * dot(t, d);
                    (line ? r.perp : r.tangent) = e.first;
                    r.guide = {f, r.q};
                    r.kind = Snap::Free;
                    r.q = f + t * (std::round(dot(t, d) / std::max(1e-9, mm * 2)) * mm * 2);
                    return r;
                }
            }
        }
        if (dirTool && std::abs(d.y()) < tol * 0.7 && std::abs(d.x()) > tol) r.dir = 'H';
        else if (dirTool && std::abs(d.x()) < tol * 0.7 && std::abs(d.y()) > tol) r.dir = 'V';
        if (E && isRound(*E) && dirTool) {
            // Dışarıdan daireye teğet nokta
            const QPointF c = k->at(E->p[0]), v = c - f;
            const double D = len(v);
            if (D > E->r + 1e-6) {
                const double a = std::acos(E->r / D), b = std::atan2(-v.y(), -v.x());
                for (double s : {1.0, -1.0}) {
                    const QPointF t = c + QPointF(std::cos(b + s * a), std::sin(b + s * a)) * E->r;
                    if (len(t - q) < tol * 1.6 && k->distanceTo(ent, t) < 1e-6) {
                        r.q = t;
                        r.ent = ent;
                        r.dir = 0;
                        r.kind = Snap::TanPt;
                        return r;
                    }
                }
            }
        }
        if (E && E->type == SkEntity::Line) {
            const QPointF a = k->at(E->p[0]), u = unit(k->at(E->p[1]) - a), foot = a + u * dot(f - a, u);
            if (len(foot - q) < tol * 1.2 && len(foot - f) > 1e-6 && (Sketch::reserved(ent) || k->distanceTo(ent, foot) < 1e-6)) {
                r.q = foot;
                r.ent = ent;
                r.dir = 0;
                r.kind = Snap::Foot;
                return r;
            }
        }
        if (r.dir) {
            if (E) {
                // Yatay / düşey ile çizginin kesişimi
                Sketch t = *k;
                const QPointF far = r.dir == 'H' ? QPointF(q.x() > f.x() ? 1e4 : -1e4, 0) : QPointF(0, q.y() > f.y() ? 1e4 : -1e4);
                const int l = t.addLine(f, f + far);
                for (QPointF x : t.intersections(l, ent))
                    if (len(x - q) < tol * 1.5) {
                        r.q = r.dir == 'H' ? QPointF(x.x(), f.y()) : QPointF(f.x(), x.y());
                        r.ent = ent;
                        r.kind = Snap::On;
                        r.guide = {f, r.q};
                        return r;
                    }
            }
            const QPointF c = tidy(q);
            r.q = r.dir == 'H' ? QPointF(c.x(), f.y()) : QPointF(f.x(), c.y());
            // Başka noktayla aynı hiza
            for (int p : k->usedPoints()) {
                const QPointF g = k->at(p);
                if (r.dir == 'H' && std::abs(g.x() - q.x()) < tol * 0.6) r.q.setX(g.x()), r.guide = {g, r.q};
                if (r.dir == 'V' && std::abs(g.y() - q.y()) < tol * 0.6) r.q.setY(g.y()), r.guide = {g, r.q};
            }
            if (r.guide.empty()) r.guide = {f, r.q};
            return r;
        }
    }
    if (E && opt.snapPoint) {
        QPointF c = q;
        if (Sketch::reserved(ent)) {
            const QPointF t = tidy(q);
            c = ent == Sketch::kAxisX ? QPointF(t.x(), 0) : QPointF(0, t.y());
        } else k->distanceTo(ent, q, &c);
        // Dairenin çeyrek noktaları
        if (isRound(*E))
            for (int i = 0; i < 4; ++i) {
                const QPointF u = k->at(E->p[0]) + QPointF(i == 0 ? 1 : i == 2 ? -1 : 0, i == 1 ? 1 : i == 3 ? -1 : 0) * E->r;
                if (len(u - q) < tol && k->distanceTo(ent, u) < 1e-6) {
                    r.q = u;
                    r.ent = ent;
                    r.kind = Snap::Quad;
                    return r;
                }
            }
        r.q = c;
        r.ent = ent;
        r.kind = Snap::On;
        return r;
    }
    r.q = tidy(q);
    if (opt.snapGrid) r.kind = Snap::Grid;
    if (opt.snapDir && (m_tool >= Line && m_tool <= Text)) {
        double bx = tol * 0.6, by = tol * 0.6;
        QPointF gx, gy;
        bool hx = false, hy = false;
        for (int p : k->usedPoints()) {
            const QPointF g = k->at(p);
            if (std::abs(g.x() - q.x()) < bx) bx = std::abs(g.x() - q.x()), gx = g, hx = true;
            if (std::abs(g.y() - q.y()) < by) by = std::abs(g.y() - q.y()), gy = g, hy = true;
        }
        if (hx) r.q.setX(gx.x());
        if (hy) r.q.setY(gy.y());
        if (hx) r.guide.insert(r.guide.end(), {gx, r.q});
        if (hy) r.guide.insert(r.guide.end(), {gy, r.q});
    }
    return r;
}

// ============================================================================================
// Klavyeden ölçü
// ============================================================================================
void ModelView::refreshFields() {
    std::vector<Field> f;
    const size_t n = m_clicks.size();
    auto add = [&](const char *l, const char *u, double v) { f.push_back({QString::fromUtf8(l), QString::fromUtf8(u), {}, v}); };
    const QPointF c = m_cur.q, a = n ? m_clicks.back().q : QPointF(), d = c - a;
    double ang = std::atan2(d.y(), d.x()) * 180 / kPi;
    if (ang < 0) ang += 360;
    if ((m_tool == Line || m_tool == Slot) && n == 1) {
        add("Boy", "", len(d));
        add("Açı", "°", ang);
    } else if (m_tool == Circle && n == 1) add("Ø", "", 2 * len(d));
    else if (m_tool == Polygon && n == 1) add("Ø", "", 2 * len(d));
    else if (m_tool == Rect && n == 1) {
        const double k = opt.rectCenter ? 2 : 1;
        add("En", "", std::abs(d.x()) * k);
        add("Boy", "", std::abs(d.y()) * k);
    } else if (m_tool == Arc && n == 2) {
        const QPointF p = m_clicks[0].q, q = m_clicks[1].q;
        const double A = len(p - q), B = len(q - c), C = len(c - p), S = std::abs(cross(q - p, c - p)) / 2;
        add("R", "", S > 1e-9 ? A * B * C / (4 * S) : 0);
    } else if (m_tool == Slot && n == 2) {
        const QPointF u = unit(m_clicks[1].q - m_clicks[0].q);
        add("Genişlik", "", 2 * std::abs(cross(u, c - m_clicks[0].q)));
    } else if (m_tool == Offset && n == 1) add("Mesafe", "", m_clicks[0].ent >= 0 && sketch() && sketch()->ents.count(m_clicks[0].ent) ? [&] {
        double b = 1e300;
        for (int e : sketch()->chain(m_clicks[0].ent)) b = std::min(b, sketch()->distanceTo(e, c));
        const double st = std::pow(10.0, std::floor(std::log10(std::max(1e-6, mmPerPx() * 4))));
        return std::max(st, std::round(b / st) * st);
    }() : 0);
    else if (m_tool == Fillet) add("R", "", opt.fillet);
    else if (m_tool == Chamfer) add("Pah", "", opt.chamfer);
    for (size_t i = 0; i < f.size() && i < m_fields.size() && f.size() == m_fields.size(); ++i) f[i].typed = m_fields[i].typed;
    m_fields = std::move(f);
    if (m_field >= int(m_fields.size())) m_field = 0;
}

double ModelView::fieldValue(int i, bool *typed) const {
    double v = 0;
    const bool ok = i < int(m_fields.size()) && !m_fields[size_t(i)].typed.isEmpty() && evalExpression(m_fields[size_t(i)].typed, v);
    if (typed) *typed = ok;
    return ok ? v : i < int(m_fields.size()) ? m_fields[size_t(i)].value : 0;
}

void ModelView::applyTyped(Snap &c) const {
    bool t0 = false, t1 = false;
    const double v0 = fieldValue(0, &t0), v1 = fieldValue(1, &t1);
    if (!t0 && !t1) return;
    const size_t n = m_clicks.size();
    const QPointF a = n ? m_clicks.back().q : QPointF();
    QPointF d = c.q - a;
    c.point = c.ent = c.ent2 = -1;
    c.kind = Snap::Free;
    if ((m_tool == Line || m_tool == Slot) && n == 1) {
        if (t1) {
            d = QPointF(std::cos(v1 * kPi / 180), std::sin(v1 * kPi / 180)) * std::max(1e-3, t0 ? v0 : std::abs(len(d)));
            c.dir = 0;
            c.tangent = c.perp = -1;
            const double m = std::fmod(std::fmod(v1, 180) + 180, 180);
            if (m < 1e-9) c.dir = 'H', d.setY(0);
            else if (std::abs(m - 90) < 1e-9) c.dir = 'V', d.setX(0);
        } else d = unit(d) * v0;
        c.q = a + d;
    } else if (m_tool == Circle || m_tool == Polygon) c.q = a + unit(d) * (v0 / 2);
    else if (m_tool == Rect && n == 1) {
        const double k = opt.rectCenter ? 0.5 : 1;
        if (t0) d.setX(std::copysign(v0 * k, d.x()));
        if (t1) d.setY(std::copysign(v1 * k, d.y()));
        c.q = a + d;
    } else if (m_tool == Arc && n == 2) {
        const QPointF p = m_clicks[0].q, q = m_clicks[1].q, m = (p + q) / 2, u = unit(q - p), nn = perpLeft(u);
        const double h = len(q - p) / 2, r = std::max(v0, h), side = cross(u, c.q - m) >= 0 ? 1 : -1;
        const double s = std::sqrt(std::max(0.0, r * r - h * h));
        const bool big = std::abs(cross(u, c.q - m)) > h;
        c.q = m + nn * (side * (big ? r + s : r - s));
    } else if (m_tool == Slot && n == 2) {
        const QPointF p = m_clicks[0].q, u = unit(m_clicks[1].q - p), nn = perpLeft(u);
        c.q = p + nn * (std::copysign(v0 / 2, cross(u, c.q - p)));
    }
}

// ============================================================================================
// Araçların şekli: ön izleme ve son hali aynı yerden
// ============================================================================================
int ModelView::pointFor(Sketch &s, const Snap &c, bool cons) const {
    if (c.point >= 0 && s.pts.count(c.point)) return c.point;
    const int p = s.addPoint(c.q);
    if (cons && c.ent >= 0) s.addConstraint(make(c.kind == Snap::Mid ? SkConstraint::Midpoint : SkConstraint::PointOn, {p}, {c.ent}));
    if (cons && c.ent2 >= 0) s.addConstraint(make(SkConstraint::PointOn, {p}, {c.ent2}));
    return p;
}

// Çap yazısının yeri: aynı merkezdeki öteki çapların yazısıyla üst üste gelmesin diye sırayla dört yöne
static QPointF circleLabel(const Sketch &s, int center, double r, double off) {
    int n = 0;
    for (const auto &c : s.cons)
        if ((c.type == SkConstraint::Diameter || c.type == SkConstraint::Radius) && !c.e.empty() && s.ents.count(c.e[0]) && len(s.at(s.ents.at(c.e[0]).p[0]) - s.at(center)) < 1e-6) ++n;
    static const double dir[] = {45, 225, 135, 315, 70, 250, 110, 290};
    const double a = dir[n % 8] * 3.14159265358979 / 180;
    return s.at(center) + QPointF(std::cos(a), std::sin(a)) * (r + off);
}

bool ModelView::build(Sketch &s, const Snap &c, bool fin, QString *why, bool *more) const {
    const size_t n = m_clicks.size();
    if (more) *more = false;
    auto need = [&] {
        if (more) *more = true;
        return false;
    };
    auto con = [&](SkConstraint k) {
        if (fin) s.tryConstraint(k);
    };
    const double off = 26 * mmPerPx();
    auto dim = [&](SkConstraint k, QPointF label) {
        if (!fin) return;
        k.name = s.nextDimName(k.type);
        k.label = label;
        k.value = s.measure(k);
        s.tryConstraint(k);
    };
    auto bad = [&](const char *m) {
        if (why) *why = QString::fromUtf8(m);
        return false;
    };
    bool t0 = false, t1 = false;
    fieldValue(0, &t0);
    fieldValue(1, &t1);
    auto segDim = [&](int a, int b) {
        const QPointF p = s.at(a), q = s.at(b);
        dim(make(SkConstraint::Distance, {a, b}, {}), (p + q) / 2 + perpLeft(unit(q - p)) * off);
    };
    switch (m_tool) {
    case Line: {
        if (n < 1) return need();
        const int a = pointFor(s, m_clicks[0], fin), b = pointFor(s, c, fin);
        if (a == b || len(s.at(a) - s.at(b)) < 1e-6) return bad("İki nokta aynı yerde.");
        const int l = s.addLine(a, b);
        if (!l) return bad("Bu çizgi zaten var.");
        if (c.kind == Snap::TanPt) con(make(SkConstraint::Tangent, {}, {l, c.ent}));
        else if (c.kind == Snap::Foot) con(make(SkConstraint::Perpendicular, {}, {l, c.ent}));
        if (c.dir == 'H') con(make(SkConstraint::Horizontal, {}, {l}));
        if (c.dir == 'V') con(make(SkConstraint::Vertical, {}, {l}));
        if (c.tangent >= 0) con(make(SkConstraint::Tangent, {}, {l, c.tangent}));
        if (c.perp >= 0) con(make(SkConstraint::Perpendicular, {}, {l, c.perp}));
        if (t0) segDim(a, b);
        if (t1 && !c.dir) {
            SkConstraint k = make(SkConstraint::Angle, {}, {Sketch::kAxisX, l});
            k.sgn = {1, 1, 1};
            const QPointF u = s.at(b) - s.at(a);
            if (u.y() < 0) k.sgn = {1, 1, -1};
            const double th = std::atan2(u.y(), u.x()) / 2;
            dim(k, s.at(a) + QPointF(std::cos(th), std::sin(th)) * off * 2);
        }
        return true;
    }
    case Arc: {
        if (n < 1) return need();
        const int a = pointFor(s, m_clicks[0], fin);
        if (n == 1) {
            const int l = s.addLine(a, pointFor(s, c, false), true);
            Q_UNUSED(l)
            return need();
        }
        const int b = pointFor(s, m_clicks[1], fin);
        if (a == b) return bad("Yayın iki ucu aynı yerde.");
        const int id = s.addArc3(a, b, c.q);
        if (!id) return bad("Üç nokta aynı doğru üstünde.");
        if (fin && opt.snapDir) {
            // Bağlı çizgilere neredeyse teğetse tam teğet olur
            const SkEntity e = s.ents.at(id);
            std::vector<int> tan;
            for (int p : {a, b})
                for (const auto &o : s.ents) {
                    if (o.first == id || o.second.type != SkEntity::Line || Sketch::reserved(o.first) || (o.second.p[0] != p && o.second.p[1] != p)) continue;
                    const QPointF u = unit(s.at(o.second.p[1]) - s.at(o.second.p[0])), r = unit(s.at(p) - s.at(e.p[0]));
                    if (std::abs(dot(u, r)) < 0.09) tan.push_back(o.first);
                }
            for (int o : tan) con(make(SkConstraint::Tangent, {}, {o, id}));
        }
        if (t0) dim(make(SkConstraint::Radius, {}, {id}), s.at(s.ents.at(id).p[0]) + unit(c.q - s.at(s.ents.at(id).p[0])) * (s.ents.at(id).r + off));
        return true;
    }
    case Circle: {
        if (n < 1) return need();
        const double r = len(c.q - m_clicks[0].q);
        if (r < 1e-6) return bad("Çap sıfır olamaz.");
        const int o = pointFor(s, m_clicks[0], fin), id = s.addCircle(o, r);
        if (c.point >= 0) con(make(SkConstraint::PointOn, {c.point}, {id}));
        else if (c.kind == Snap::Foot) con(make(SkConstraint::Tangent, {}, {id, c.ent}));
        if (t0) dim(make(SkConstraint::Diameter, {}, {id}), circleLabel(s, o, r, off));
        return true;
    }
    case Rect: {
        if (n < 1) return need();
        const QPointF a = m_clicks[0].q, b = c.q;
        if (std::abs(a.x() - b.x()) < 1e-6 || std::abs(a.y() - b.y()) < 1e-6) return bad("Dikdörtgenin eni ya da boyu sıfır.");
        int k[4];
        if (opt.rectCenter) {
            const QPointF h(std::abs(b.x() - a.x()), std::abs(b.y() - a.y()));
            k[0] = s.addPoint(a - h);
            k[1] = s.addPoint(a + QPointF(h.x(), -h.y()));
            k[2] = s.addPoint(a + h);
            k[3] = s.addPoint(a + QPointF(-h.x(), h.y()));
        } else {
            k[0] = pointFor(s, m_clicks[0], fin);
            k[1] = s.addPoint({b.x(), a.y()});
            k[2] = pointFor(s, c, fin);
            k[3] = s.addPoint({a.x(), b.y()});
        }
        int l[4];
        for (int i = 0; i < 4; ++i) l[i] = s.addLine(k[i], k[(i + 1) % 4]);
        con(make(SkConstraint::Horizontal, {}, {l[0]}));
        con(make(SkConstraint::Vertical, {}, {l[1]}));
        con(make(SkConstraint::Horizontal, {}, {l[2]}));
        con(make(SkConstraint::Vertical, {}, {l[3]}));
        if (opt.rectCenter) {
            const int o = pointFor(s, m_clicks[0], fin), g = s.addLine(k[0], k[2], true);
            con(make(SkConstraint::Midpoint, {o}, {g}));
        }
        const double x0 = std::min(s.at(k[0]).x(), s.at(k[2]).x()), y0 = std::min(s.at(k[0]).y(), s.at(k[2]).y());
        const QPointF m = (s.at(k[0]) + s.at(k[2])) / 2;
        if (t0) dim(make(SkConstraint::Distance, {k[0], k[1]}, {}), {m.x(), y0 - off});
        if (t1) dim(make(SkConstraint::Distance, {k[1], k[2]}, {}), {x0 - off, m.y()});
        return true;
    }
    case Polygon: {
        if (n < 1) return need();
        const double r = len(c.q - m_clicks[0].q);
        if (r < 1e-6) return bad("Çap sıfır olamaz.");
        const int N = std::clamp(opt.sides, 3, 60);
        const int o = pointFor(s, m_clicks[0], fin), g = s.addCircle(o, r, true);
        const double a0 = std::atan2(c.q.y() - m_clicks[0].q.y(), c.q.x() - m_clicks[0].q.x());
        std::vector<int> p, l;
        for (int i = 0; i < N; ++i) p.push_back(s.addPoint(m_clicks[0].q + QPointF(std::cos(a0 + 2 * kPi * i / N), std::sin(a0 + 2 * kPi * i / N)) * r));
        for (int i = 0; i < N; ++i) l.push_back(s.addLine(p[size_t(i)], p[size_t((i + 1) % N)]));
        if (fin) {
            for (int q : p) s.addConstraint(make(SkConstraint::PointOn, {q}, {g}));
            for (int i = 1; i < N; ++i) s.addConstraint(make(SkConstraint::Equal, {}, {l[0], l[size_t(i)]}));
            s.solve();
        }
        if (c.dir) con(make(c.dir == 'H' ? SkConstraint::Horizontal : SkConstraint::Vertical, {o, p[0]}, {}));
        if (t0) dim(make(SkConstraint::Diameter, {}, {g}), circleLabel(s, o, r, off));
        return true;
    }
    case Slot: {
        if (n < 1) return need();
        const int a = pointFor(s, m_clicks[0], fin);
        if (n == 1) {
            s.addLine(a, pointFor(s, c, false), true);
            return need();
        }
        const int b = pointFor(s, m_clicks[1], fin);
        const QPointF A = s.at(a), B = s.at(b), u = unit(B - A), nn = perpLeft(u);
        const double w = std::abs(cross(u, c.q - A));
        if (a == b || len(A - B) < 1e-6 || w < 1e-6) return bad("Kanalın boyu ya da genişliği sıfır.");
        const int g = s.addLine(a, b, true);
        const int p1 = s.addPoint(A + nn * w), p2 = s.addPoint(B + nn * w), p3 = s.addPoint(B - nn * w), p4 = s.addPoint(A - nn * w);
        const int l1 = s.addLine(p1, p2), e2 = s.addArc(b, p3, p2), l3 = s.addLine(p3, p4), e4 = s.addArc(a, p1, p4);
        for (int l : {l1, l3})
            for (int e : {e2, e4}) con(make(SkConstraint::Tangent, {}, {l, e}));
        if (m_clicks[1].dir) con(make(m_clicks[1].dir == 'H' ? SkConstraint::Horizontal : SkConstraint::Vertical, {}, {g}));
        if (t0) dim(make(SkConstraint::LineLine, {}, {l1, l3}), B + u * (w + off));
        return true;
    }
    case Text: {
        if (opt.text.trimmed().isEmpty()) return bad("Yazıyı sağdaki kutuya girin.");
        s.addText(pointFor(s, c, fin), opt.text, opt.textH, opt.textA);
        return true;
    }
    case Offset: {
        if (n < 1) return need();
        return s.offset(m_clicks[0].ent, fieldValue(0), c.q, why);
    }
    default: return need();
    }
}

void ModelView::updatePreview() {
    m_hasPreview = false;
    m_previewNew.clear();
    const Sketch *s = sketch();
    if (!s || !m_hasCur) {
        update();
        return;
    }
    if (m_tool == Spline && !m_clicks.empty()) {
        m_preview = *s;
        std::vector<int> p;
        for (const Snap &c : m_clicks) p.push_back(m_preview.addPoint(c.q));
        const bool close = m_clicks.size() > 2 && len(m_cur.q - m_clicks[0].q) < 1e-9;
        p.push_back(close ? p[0] : m_preview.addPoint(m_cur.q));
        if (len(m_cur.q - m_clicks.back().q) > 1e-6) m_preview.addSpline(p);
        m_hasPreview = true;
    } else if ((m_tool >= Line && m_tool <= Text) || (m_tool == Offset && !m_clicks.empty())) {
        m_preview = *s;
        Snap c = m_cur;
        applyTyped(c);
        build(m_preview, c, false);
        m_hasPreview = true;
    } else if (m_tool == Pattern && !m_selecting) {
        m_preview = *s;
        const std::vector<int> sel(selEnts.begin(), selEnts.end());
        int ctr = Sketch::kOrigin;
        if (!selPts.empty()) ctr = *selPts.begin();
        if (opt.round ? opt.n > 1 && opt.n <= 200 : opt.nx * opt.ny > 1 && opt.nx * opt.ny <= 400) {
            if (opt.round) m_preview.patternRound(sel, ctr, opt.n, opt.angle);
            else m_preview.pattern(sel, opt.nx, opt.ny, opt.dx, opt.dy);
        }
        m_hasPreview = true;
    } else if ((m_tool == Fillet || m_tool == Chamfer) && m_hPt >= 0) {
        std::vector<int> e;
        for (const auto &x : s->ents)
            if (!Sketch::reserved(x.first) && !x.second.construction && x.second.type <= SkEntity::Arc)
                for (size_t i = x.second.type == SkEntity::Arc ? 1 : 0; i < x.second.p.size(); ++i)
                    if (x.second.p[i] == m_hPt) e.push_back(x.first);
        if (e.size() == 2) {
            m_preview = *s;
            if (m_tool == Fillet ? m_preview.fillet(e[0], e[1], fieldValue(0)) : m_preview.chamfer(e[0], e[1], fieldValue(0))) m_hasPreview = true;
        }
    }
    if (m_hasPreview)
        for (const auto &e : m_preview.ents)
            if (!s->ents.count(e.first)) m_previewNew.insert(e.first);
    update();
}

void ModelView::commit(const QString &what) {
    refreshSketch();
    emit sketchChanged(what);
    emit selectionChanged();
    emit statusChanged();
}

// ============================================================================================
// Tıklama
// ============================================================================================
void ModelView::click(const Snap &raw, bool ctrl) {
    Sketch *s = sketch();
    if (!s) return;
    Q_UNUSED(ctrl)
    static const char *names[] = {"Seçim", "Çizgi", "Yay", "Daire", "Dikdörtgen", "Çokgen", "Kanal", "Eğri", "Yazı", "Kırp", "Uzat", "Köşe R", "Köşe pah", "Ofset", "Aynala"};
    Snap c = raw;
    applyTyped(c);
    QString why;
    if (m_tool == Spline) {
        if (m_clicks.size() > 2 && len(c.q - m_clicks[0].q) < 1e-9) return finishSpline(true);
        if (m_clicks.empty() || len(c.q - m_clicks.back().q) > 1e-6) m_clicks.push_back(c);
    } else if (m_tool >= Line && m_tool <= Text) {
        Sketch t = *s;
        bool more = false;
        if (build(t, c, true, &why, &more)) {
            if (!t.solve()) {
                emit message(QStringLiteral("Bu çizim önceki bağlarla çelişiyor."));
                return;
            }
            const bool chain = m_tool == Line;
            const bool closes = c.point >= 0;
            int last = -1;
            if (chain)
                for (const auto &e : t.ents)
                    if (!s->ents.count(e.first)) last = e.second.p[1];
            *s = std::move(t);
            m_clicks.clear();
            for (Field &f : m_fields) f.typed.clear();
            m_field = 0;
            if (chain && !closes && last >= 0) {
                Snap k;
                k.point = last;
                k.q = s->at(last);
                m_clicks.push_back(k);
            }
            commit(QString::fromUtf8(names[m_tool]));
        } else if (more) {
            if (!m_clicks.empty() && len(c.q - m_clicks.back().q) < 1e-6) return;
            m_clicks.push_back(c);
            for (Field &f : m_fields) f.typed.clear();
            m_field = 0;
        } else if (!why.isEmpty()) emit message(why);
    } else if (m_tool == Offset) {
        if (m_clicks.empty()) {
            if (m_hEnt < 0) return;
            Snap k = c;
            k.ent = m_hEnt;
            m_clicks.push_back(k);
        } else {
            QString w;
            const double d = fieldValue(0);
            if (s->offset(m_clicks[0].ent, d, raw.q, &w)) {
                m_clicks.clear();
                m_fields.clear();
                opt.offset = d;
                commit(QStringLiteral("Ofset"));
            } else emit message(w.isEmpty() ? QStringLiteral("Bu mesafede ofset yapılamadı.") : w);
        }
    }
    refreshFields();
    updatePreview();
    emit statusChanged();
}

void ModelView::finishSpline(bool closed) {
    Sketch *s = sketch();
    if (!s || m_clicks.size() < 2) return;
    std::vector<int> p;
    for (const Snap &c : m_clicks) p.push_back(pointFor(*s, c, true));
    if (closed) p.push_back(p[0]);
    s->addSpline(p);
    s->solve();
    m_clicks.clear();
    commit(QStringLiteral("Eğri"));
    refreshFields();
    updatePreview();
}

void ModelView::cancelStep() {
    if (!m_fields.empty() && std::any_of(m_fields.begin(), m_fields.end(), [](const Field &f) { return !f.typed.isEmpty(); })) {
        for (Field &f : m_fields) f.typed.clear();
    } else if (m_tool == Spline && m_clicks.size() >= 2) {
        finishSpline(false);
        return;
    } else if (!m_clicks.empty() || !m_relE.empty() || !m_relP.empty()) {
        m_clicks.clear();
        m_relE.clear();
        m_relP.clear();
        m_fields.clear();
    } else if (m_tool != Select) {
        setTool(Select);
        return;
    } else {
        selPts.clear();
        selEnts.clear();
        selCons.clear();
        emit selectionChanged();
    }
    refreshFields();
    updatePreview();
    emit statusChanged();
}

void ModelView::relationClick(const Snap &) {
    Sketch *s = sketch();
    if (!s) return;
    if (m_tool == Trim || m_tool == Extend) {
        QPointF q = m_cur.q;
        QString why;
        if (m_hEnt < 0) return;
        const bool ok = m_tool == Trim ? s->trim(m_hEnt, q, &why) : s->extend(m_hEnt, q, &why);
        if (ok) commit(m_tool == Trim ? QStringLiteral("Kırp") : QStringLiteral("Uzat"));
        else emit message(why.isEmpty() ? QStringLiteral("Burada yapılamadı.") : why);
        return;
    }
    if (m_tool == Fillet || m_tool == Chamfer) {
        std::vector<int> e;
        if (m_hPt >= 0) {
            for (const auto &x : s->ents)
                if (!Sketch::reserved(x.first) && !x.second.construction && x.second.type <= SkEntity::Arc)
                    for (size_t i = x.second.type == SkEntity::Arc ? 1 : 0; i < x.second.p.size(); ++i)
                        if (x.second.p[i] == m_hPt) e.push_back(x.first);
        } else if (m_hEnt >= 0) {
            m_relE.push_back(m_hEnt);
            if (m_relE.size() == 2) e = m_relE, m_relE.clear();
            else {
                emit statusChanged();
                update();
                return;
            }
        }
        if (e.size() != 2) {
            if (m_hPt >= 0) emit message(QStringLiteral("Köşede tam iki çizgi olmalı."));
            return;
        }
        QString why;
        const double v = fieldValue(0);
        if (m_tool == Fillet ? s->fillet(e[0], e[1], v, &why) : s->chamfer(e[0], e[1], v, &why)) {
            (m_tool == Fillet ? opt.fillet : opt.chamfer) = v;
            for (Field &f : m_fields) f.typed.clear();
            commit(m_tool == Fillet ? QStringLiteral("Köşe R") : QStringLiteral("Köşe pah"));
            emit toolChanged();
        } else emit message(why);
        return;
    }
    if (m_tool == Mirror || m_tool == Pattern || m_tool == Move) {
        if (m_tool == Mirror && !m_selecting) {
            const int l = m_hEnt;
            if (l < 0 || s->ents.at(l).type != SkEntity::Line) {
                emit message(QStringLiteral("Ayna olarak düz bir çizgi ya da eksen seçin."));
                return;
            }
            QString why;
            if (s->mirror(std::vector<int>(selEnts.begin(), selEnts.end()), l, &why)) {
                selEnts.clear();
                commit(QStringLiteral("Aynala"));
                setTool(Select);
            } else emit message(why.isEmpty() ? QStringLiteral("Aynalanamadı.") : why);
            return;
        }
        if (m_hEnt >= 0) {
            if (!selEnts.erase(m_hEnt)) selEnts.insert(m_hEnt);
            if (m_tool != Mirror) m_selecting = selEnts.empty();
        } else if (m_hPt >= 0) selPts = {m_hPt};
        emit selectionChanged();
        updatePreview();
        return;
    }
    // Bağlar
    if (m_hPt >= 0 && m_tool != Tangent && m_tool != Concentric && m_tool != Perp && m_tool != Parallel && m_tool != Equal && m_tool != Construction) m_relP.push_back(m_hPt);
    else if (m_hEnt >= 0) m_relE.push_back(m_hEnt);
    else return;
    if (tryRelation()) {
        m_relP.clear();
        m_relE.clear();
    }
    emit statusChanged();
    update();
}

bool ModelView::tryRelation() {
    Sketch *s = sketch();
    if (!s) return false;
    const auto &P = m_relP, &E = m_relE;
    const size_t np = P.size(), ne = E.size();
    auto line = [&](size_t i) { return i < ne && s->ents.at(E[i]).type == SkEntity::Line; };
    auto round = [&](size_t i) { return i < ne && isRound(s->ents.at(E[i])); };
    std::vector<SkConstraint> c;
    QString name;
    bool full = false;  // yeterli seçim var (uygunsuz olsa bile)
    switch (m_tool) {
    case Tangent:
        name = QStringLiteral("Teğet");
        if (ne >= 2) {
            full = true;
            if (round(0) || round(1)) c.push_back(make(SkConstraint::Tangent, {}, {E[0], E[1]}));
        }
        break;
    case Concentric:
        name = QStringLiteral("Eş merkez");
        if (ne >= 2) {
            full = true;
            if (round(0) && round(1)) c.push_back(make(SkConstraint::Concentric, {}, {E[0], E[1]}));
        }
        break;
    case Perp:
    case Parallel:
        name = m_tool == Perp ? QStringLiteral("Dik") : QStringLiteral("Paralel");
        if (ne >= 2) {
            full = true;
            if (line(0) && line(1)) c.push_back(make(m_tool == Perp ? SkConstraint::Perpendicular : SkConstraint::Parallel, {}, {E[0], E[1]}));
        }
        break;
    case Equal:
        name = QStringLiteral("Eşit");
        if (ne >= 2) {
            full = true;
            for (size_t i = 1; i < ne; ++i)
                if ((line(0) && line(i)) || (round(0) && round(i))) c.push_back(make(SkConstraint::Equal, {}, {E[0], E[i]}));
        }
        break;
    case Horizontal:
    case Vertical: {
        name = m_tool == Horizontal ? QStringLiteral("Yatay") : QStringLiteral("Düşey");
        const auto t = m_tool == Horizontal ? SkConstraint::Horizontal : SkConstraint::Vertical;
        if (ne) {
            full = true;
            for (size_t i = 0; i < ne; ++i)
                if (line(i)) c.push_back(make(t, {}, {E[i]}));
        } else if (np >= 2) {
            full = true;
            c.push_back(make(t, {P[0], P[1]}, {}));
        }
        break;
    }
    case Symmetric:
        name = QStringLiteral("Simetrik");
        if (np >= 2 && ne >= 1) {
            full = true;
            if (line(0)) c.push_back(make(SkConstraint::Symmetric, {P[0], P[1]}, {E[0]}));
        }
        break;
    case Coincident:
        name = QStringLiteral("Çakıştır");
        if (np >= 2) {
            full = true;
            c.push_back(make(SkConstraint::Coincident, {P[0], P[1]}, {}));
        } else if (np && ne) {
            full = true;
            c.push_back(make(SkConstraint::PointOn, {P[0]}, {E[0]}));
        }
        break;
    case Midpoint:
        name = QStringLiteral("Orta nokta");
        if (np && ne) {
            full = true;
            if (line(0)) c.push_back(make(SkConstraint::Midpoint, {P[0]}, {E[0]}));
        }
        break;
    case Fix: {
        name = QStringLiteral("Sabitle");
        std::set<int> all(P.begin(), P.end());
        for (int e : E) all.insert(s->ents.at(e).p.begin(), s->ents.at(e).p.end());
        full = !all.empty();
        for (int p : all)
            if (!Sketch::reserved(p)) c.push_back(make(SkConstraint::Fix, {p}, {}));
        for (SkConstraint &k : c) {
            k.value = s->at(k.p[0]).x();
            k.value2 = s->at(k.p[0]).y();
        }
        break;
    }
    case Construction: {
        bool any = false;
        for (int e : E)
            if (!Sketch::reserved(e)) {
                s->ents[e].construction = !s->ents[e].construction;
                any = true;
            }
        if (any) commit(QStringLiteral("Yardımcı çizgi"));
        return any;
    }
    default: return false;
    }
    if (!full) return false;
    if (c.empty()) {
        emit message(QStringLiteral("Bu ikisine \"%1\" uygulanamaz.").arg(name));
        return true;
    }
    int ok = 0;
    QString why;
    for (const SkConstraint &k : c) ok += s->tryConstraint(k, &why);
    if (ok) commit(name);
    else emit message(why);
    return true;
}

// ---- Ölçü ----
bool ModelView::dimFrom(QPointF label, SkConstraint &c) const {
    const Sketch *s = sketch();
    if (!s) return false;
    std::vector<int> P = m_relP, L;
    int circ = -1;
    for (int e : m_relE) {
        if (!s->ents.count(e)) return false;
        const SkEntity &E = s->ents.at(e);
        if (E.type == SkEntity::Line) L.push_back(e);
        else if (isRound(E)) {
            if (m_relE.size() + m_relP.size() == 1) circ = e;
            else P.push_back(E.p[0]);
        } else return false;
    }
    if (circ >= 0) c = make(s->ents.at(circ).type == SkEntity::Circle ? SkConstraint::Diameter : SkConstraint::Radius, {}, {circ});
    else if (L.size() == 2 && P.empty()) {
        const auto &a = s->ents.at(L[0]), &b = s->ents.at(L[1]);
        const QPointF u = s->at(a.p[1]) - s->at(a.p[0]), w = s->at(b.p[1]) - s->at(b.p[0]);
        if (std::abs(cross(unit(u), unit(w))) < 1e-4) c = make(SkConstraint::LineLine, {}, L);
        else {
            c = make(SkConstraint::Angle, {}, L);
            // Yazının durduğu bölmenin açısı
            const QPointF A = s->at(a.p[0]), d = s->at(b.p[0]) - A;
            const QPointF I = A + u * (cross(d, w) / cross(u, w)), v = label - I;
            const double x = cross(v, w) / cross(u, w), y = cross(u, v) / cross(u, w);
            const int s1 = x < 0 ? -1 : 1, s2 = y < 0 ? -1 : 1;
            c.sgn = {s1, s2, cross(u * s1, w * s2) < 0 ? -1 : 1};
        }
    } else if (L.size() == 1 && P.size() == 1) c = make(SkConstraint::PointLine, {P[0]}, L);
    else {
        if (L.size() == 1 && P.empty()) P = {s->ents.at(L[0]).p[0], s->ents.at(L[0]).p[1]};
        if (P.size() != 2 || P[0] == P[1] || Sketch::reserved(L.empty() ? 99 : L[0])) return false;
        const QPointF a = s->at(P[0]), b = s->at(P[1]);
        const double x0 = std::min(a.x(), b.x()), x1 = std::max(a.x(), b.x()), y0 = std::min(a.y(), b.y()), y1 = std::max(a.y(), b.y());
        auto t = SkConstraint::Distance;
        if (x1 - x0 > 1e-6 && y1 - y0 > 1e-6) {
            const bool inX = label.x() > x0 && label.x() < x1, inY = label.y() > y0 && label.y() < y1;
            if (inX && !inY) t = SkConstraint::DistanceX;
            else if (inY && !inX) t = SkConstraint::DistanceY;
        }
        c = make(t, P, {});
    }
    c.label = label;
    c.value = s->measure(c);
    return c.value > 1e-9;
}

void ModelView::dimClick(const Snap &c, QPointF) {
    SkConstraint k;
    const int obj = m_hPt >= 0 ? m_hPt : m_hEnt;
    const bool have = !m_relP.empty() || !m_relE.empty();
    if (obj >= 0 && m_relP.size() + m_relE.size() < 2) {
        const auto p = m_relP, e = m_relE;
        const bool dup = m_hPt >= 0 ? std::count(p.begin(), p.end(), obj) > 0 : std::count(e.begin(), e.end(), obj) > 0;
        if (!dup) {
            (m_hPt >= 0 ? m_relP : m_relE).push_back(obj);
            if (have && !dimFrom(c.q, k)) {
                m_relP = p;
                m_relE = e;
                emit message(QStringLiteral("Bu ikisi arasına ölçü verilemiyor."));
            }
            emit statusChanged();
            update();
            return;
        }
    }
    if (!have) return;
    if (!dimFrom(c.q, k)) {
        emit message(QStringLiteral("Bir çizgi, daire ya da iki nokta seçin."));
        return;
    }
    m_relP.clear();
    m_relE.clear();
    placeDimension(k);
}

void ModelView::placeDimension(const SkConstraint &c0) {
    Sketch *s = sketch();
    SkConstraint c = c0;
    c.name = s->nextDimName(c.type);
    QString why;
    if (!s->tryConstraint(c, &why)) {
        emit message(QStringLiteral("Bu ölçü verilemez: ötekiler onu zaten belirliyor. (%1)").arg(why));
        update();
        return;
    }
    const int id = s->cons.back().id;
    commit(QStringLiteral("Ölçü"));
    editDimension(id);
}

void ModelView::editDimension(int id) {
    repaint();  // etiketin yeri
    for (const auto &l : m_labels)
        if (l.first == id) return openEditor(id, l.second);
}

bool ModelView::isEditingValue() const { return m_editor != nullptr; }

void ModelView::openEditor(int id, QRectF r) {
    const Sketch *s = sketch();
    const SkConstraint *c = s ? s->constraint(id) : nullptr;
    if (!c) return;
    if (m_editor) m_editor->deleteLater();
    m_editCon = id;
    m_editor = new QLineEdit(this);
    m_editor->setText(num(c->value));
    m_editor->setAlignment(Qt::AlignCenter);
    m_editor->setFont(cond(15));
    m_editor->setStyleSheet(QStringLiteral("QLineEdit { border: 2px solid %1; border-radius: 6px; background: white; color: #15242f; padding: 0; min-height: 0; }").arg(accent().name()));
    if (m_editBox) m_editBox->deleteLater();
    auto *f = new QFrame(this);
    m_editBox = f;
    const RibbonColors &rc = currentTheme().ribbon;
    f->setStyleSheet(QStringLiteral("QFrame { background: %1; border: 1px solid %2; border-radius: 4px; } QLabel { border: none; color: %3; } QPushButton { border: none; background: transparent; padding: 0; min-height: 0; } QPushButton:hover { background: %4; border-radius: 3px; }")
                         .arg(rc.page.name(), rc.disabled.name(), rc.text.name(), rc.accentSoft.name()));
    const QSize bs(222, 76);
    const QPoint o(std::clamp(int(r.center().x()) + 26, 4, std::max(4, width() - bs.width() - 4)), std::clamp(int(r.center().y()) - 20, 4, std::max(4, height() - bs.height() - 4)));
    f->setGeometry(QRect(o, bs));
    auto *head = new QLabel(QStringLiteral("Değiştir"), f), *name = new QLabel(c->name, f);
    head->setGeometry(10, 5, 90, 24);
    name->setGeometry(106, 40, 110, 24);
    head->setFont(cond(15));
    name->setFont(cond(14, false));
    const struct { const char *ic, *tip; QColor col; int todo; } bt[] = {{"trash-2", "Ölçüyü sil", rc.text, 2}, {"check", "Tamam (Enter)", kOk, 1}, {"x", "Vazgeç (Esc)", QColor(0xC6, 0x28, 0x28), 0}};
    for (int i = 0; i < 3; ++i) {
        auto *b = new QPushButton(art::line(QString::fromUtf8(bt[i].ic), bt[i].col), QString(), f);
        b->setToolTip(QString::fromUtf8(bt[i].tip));
        b->setIconSize(QSize(18, 18));
        b->setFocusPolicy(Qt::NoFocus);
        b->setGeometry(130 + i * 29, 4, 28, 26);
        connect(b, &QPushButton::clicked, this, [this, todo = bt[i].todo, id] {
            closeEditor(todo == 1);
            if (todo != 2) return;
            if (Sketch *k = sketch(); k && k->constraint(id)) {
                k->removeConstraint(id);
                selCons.clear();
                commit(QStringLiteral("Ölçü silindi"));
            }
        });
    }
    f->show();
    m_editor->setGeometry(o.x() + 9, o.y() + 37, 90, 30);
    m_editor->raise();
    m_editor->installEventFilter(this);
    m_editor->show();
    m_editor->setFocus();
    m_editor->selectAll();
}

void ModelView::closeEditor(bool take, bool focus) {
    if (!m_editor) return;
    QLineEdit *ed = m_editor;
    const int id = m_editCon;
    m_editor = nullptr;
    m_editCon = 0;
    double v = 0;
    Sketch *s = sketch();
    if (take && s && s->constraint(id)) {
        if (!evalExpression(ed->text(), v)) emit message(QStringLiteral("Sayı anlaşılamadı: %1").arg(ed->text()));
        else if (std::abs(v - s->constraint(id)->value) > 1e-9) {
            QString why;
            if (s->setDimension(id, v, &why)) commit(QStringLiteral("Ölçü değişti"));
            else emit message(why);
        }
    }
    ed->hide();
    ed->deleteLater();
    if (m_editBox) m_editBox->deleteLater(), m_editBox = nullptr;
    if (focus) setFocus();
    update();
}
bool ModelView::eventFilter(QObject *o, QEvent *e) {
    if (o != m_editor || !m_editor) return Viewer::eventFilter(o, e);
    if (e->type() == QEvent::ShortcutOverride) {
        e->accept();
        return true;
    }
    bool take = false, close = false;
    if (e->type() == QEvent::KeyPress) {
        const int k = static_cast<QKeyEvent *>(e)->key();
        if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Tab) take = close = true;
        if (k == Qt::Key_Escape) close = true;
    } else if (e->type() == QEvent::FocusOut) take = close = true;
    if (!close) return Viewer::eventFilter(o, e);
    const bool key = e->type() != QEvent::FocusOut;
    closeEditor(take, key);
    return e->type() == QEvent::KeyPress;
}

void ModelView::projectEdge(int i) {
    Sketch *s = sketch();
    if (!s || i < 0) return;
    const ModelEdge &e = m_model->edges()[size_t(i)];
    const Sketch old = *s;
    std::vector<int> made;
    auto pt = [&](QPointF q) {
        for (const auto &p : s->pts)
            if (!Sketch::reserved(p.first) && len(p.second.q() - q) < 1e-6) return p.first;
        const int p = s->addPoint(q);
        made.push_back(p);
        return p;
    };
    auto to = [&](const QVector3D &q) { return m_frame.to2d({q.x(), q.y(), q.z()}); };
    int id = 0;
    if (e.kind == ModelEdge::Line) {
        const int a = pt(to(e.pts.front())), b = pt(to(e.pts.back()));
        if (a != b) id = s->addLine(a, b);
    } else if (e.kind == ModelEdge::Circle && std::abs(e.dir.dot(m_frame.n)) > 0.99999) {
        if (e.closed) {
            const int c = pt(m_frame.to2d(e.center));
            id = s->addCircle(c, e.radius);
            SkConstraint d = make(SkConstraint::Diameter, {}, {id}, 2 * e.radius);
            d.name = s->nextDimName(d.type);
            d.label = circleLabel(*s, c, e.radius, 26 * mmPerPx());
            s->addConstraint(d);
        } else {
            const int a = pt(to(e.pts.front())), b = pt(to(e.pts.back()));
            id = s->addArc3(a, b, to(e.pts[e.pts.size() / 2]));
            if (id) made.push_back(s->ents.at(id).p[0]);
        }
    } else {
        std::vector<int> p;
        const size_t st = std::max<size_t>(1, e.pts.size() / 24);
        for (size_t k = 0; k + 1 < e.pts.size(); k += st) p.push_back(pt(to(e.pts[k])));
        p.push_back(pt(to(e.pts.back())));
        p.erase(std::unique(p.begin(), p.end()), p.end());
        if (p.size() > 1) id = s->addSpline(p);
    }
    if (!id) {
        *s = old;
        emit message(QStringLiteral("Bu kenar çizim düzleminde bir nokta olarak görünüyor ya da zaten alınmış."));
        return;
    }
    for (int p : made) {
        SkConstraint f = make(SkConstraint::Fix, {p}, {}, s->at(p).x());
        f.value2 = s->at(p).y();
        s->addConstraint(f);
    }
    commit(QStringLiteral("Kenar al"));
}

bool ModelView::applyPanelTool() {
    Sketch *s = sketch();
    if (!s) return false;
    if (selEnts.empty()) {
        emit message(QStringLiteral("Önce çizgileri seçin."));
        return false;
    }
    const std::vector<int> sel(selEnts.begin(), selEnts.end());
    if (m_tool == Pattern) {
        const int ctr = selPts.empty() ? Sketch::kOrigin : *selPts.begin();
        const bool ok = opt.round ? s->patternRound(sel, ctr, opt.n, opt.angle) : s->pattern(sel, opt.nx, opt.ny, opt.dx, opt.dy);
        if (!ok) {
            emit message(QStringLiteral("Çoğaltılamadı: adet en az 2 olmalı."));
            return false;
        }
        selEnts.clear();
        commit(QStringLiteral("Çoğalt"));
    } else if (m_tool == Move) {
        QPointF a, b, c;
        std::set<int> p;
        for (int e : sel)
            for (int q : s->ents.at(e).p) p.insert(q);
        for (int q : p) c += s->at(q) / double(p.size());
        const Sketch old = *s;
        s->transform(sel, {opt.mx, opt.my}, opt.rot, opt.scale / 100, c);
        if (!s->solve()) {
            *s = old;
            emit message(QStringLiteral("Bağlar ve ölçüler taşımaya izin vermiyor."));
            return false;
        }
        commit(QStringLiteral("Taşı"));
    } else return false;
    setTool(Select);
    return true;
}

void ModelView::deleteSelection() {
    Sketch *s = sketch();
    if (!s || (selPts.empty() && selEnts.empty() && selCons.empty())) return;
    for (int c : selCons) s->removeConstraint(c);
    for (int e : selEnts)
        if (!Sketch::reserved(e) && s->ents.count(e)) s->removeEntity(e);
    for (int p : selPts)
        if (!Sketch::reserved(p) && s->pts.count(p)) s->removePoint(p);
    selPts.clear();
    selEnts.clear();
    selCons.clear();
    commit(QStringLiteral("Sil"));
}

// ============================================================================================
// Fare ve klavye
// ============================================================================================
void ModelView::step(QPointF pos) {
    const Sketch *s = sketch();
    if (!s) return;
    m_hPt = m_hEnt = m_hCon = -1;
    m_hEdge = -1;
    const bool draw = m_tool >= Line && m_tool <= Text;
    if (draw || (m_tool == Offset && !m_clicks.empty())) {
        m_cur = m_tool == Offset ? Snap{} : snapAt(pos);
        if (m_tool == Offset) toPlane(pos, m_frame, m_cur.q);
    } else {
        m_cur = Snap{};
        toPlane(pos, m_frame, m_cur.q);
        const bool noPts = m_tool == Trim || m_tool == Extend || m_tool == Offset || m_tool == Tangent || m_tool == Concentric || m_tool == Perp || m_tool == Parallel ||
                           m_tool == Equal || m_tool == Construction || m_tool == Mirror || m_tool == Move || m_tool == Project;
        const bool axes = m_tool == Dim || m_tool == Mirror || m_tool == Symmetric || m_tool == Coincident || m_tool == Tangent || m_tool == Perp || m_tool == Parallel;
        if (m_tool == Select)
            for (const auto &l : m_labels)
                if (l.second.contains(pos)) m_hCon = l.first;
        if (m_tool == Select && m_hCon < 0)
            for (const auto &l : m_badges)
                if (l.second.contains(pos)) m_hCon = l.first;
        if (m_tool == Project) m_hEdge = nearEdge(pos);
        else if (m_hCon < 0) {
            if (!noPts) m_hPt = pointAt(pos);
            if (m_hPt < 0) m_hEnt = entAt(pos, axes && !(m_tool == Mirror && m_selecting));
        }
        if (m_tool == Select) setCursor(m_hCon >= 0 || m_hPt >= 0 || m_hEnt >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }
    m_hasCur = true;
    refreshFields();
    updatePreview();
    emit statusChanged();
}

void ModelView::simMove(QPointF q) { step(screenOf(q)); }
void ModelView::simClick(QPointF q, bool ctrl) {
    const QPointF p = screenOf(q);
    QMouseEvent a(QEvent::MouseButtonPress, p, mapToGlobal(p), Qt::LeftButton, Qt::LeftButton, ctrl ? Qt::ControlModifier : Qt::NoModifier);
    step(p);
    mousePressEvent(&a);
    QMouseEvent b(QEvent::MouseButtonRelease, p, mapToGlobal(p), Qt::LeftButton, Qt::NoButton, ctrl ? Qt::ControlModifier : Qt::NoModifier);
    mouseReleaseEvent(&b);
}
void ModelView::simKeys(const QString &t) {
    for (QChar c : t) {
        const int k = c == QLatin1Char('\n') ? int(Qt::Key_Return) : c == QLatin1Char('\t') ? int(Qt::Key_Tab) : c == QChar(0x1b) ? int(Qt::Key_Escape) : int(c.toUpper().unicode());
        QKeyEvent e(QEvent::KeyPress, k, Qt::NoModifier, c == QLatin1Char('\n') || c == QChar(0x1b) || c == QLatin1Char('\t') ? QString() : QString(c));
        if (m_editor) {
            QPointer<QLineEdit> ed = m_editor;
            if (!eventFilter(ed, &e) && ed) ed->event(&e);
        } else keyPressEvent(&e);
    }
}

void ModelView::mousePressEvent(QMouseEvent *e) {
    if (measuring()) return Viewer::mousePressEvent(e);
    setFocus();
    const QPointF pos = e->position();
    if (m_zoomArea) {
        if (e->button() != Qt::LeftButton) return setZoomArea(false);
        m_zoomDrag = true;
        m_boxA = m_boxB = pos;
        return;
    }
    remember();
    m_lastPos = m_pressPos = pos.toPoint();
    m_dragged = false;
    m_pressed = true;
    if (!m_sketch) {
        // Yükseklik oku
        if (m_arrow && e->button() == Qt::LeftButton) {
            const QPointF a = toScreen(m_arrowO), b = toScreen(m_arrowO + m_arrowD * m_arrowL), ab = b - a;
            const double t = std::clamp(dot(pos - a, ab) / std::max(1e-9, dot(ab, ab)), 0.0, 1.0);
            const QPointF tip = b + unit(ab) * 14;
            if (len(a + ab * t - pos) < 9 || len(tip - pos) < 16) m_arrowDrag = true;
        }
        return;
    }
    m_moved = false;
    m_drag = NoDrag;
    if (e->button() != Qt::LeftButton) {
        m_drag = DragPan;
        return;
    }
    step(pos);
    if (m_tool != Select) return;
    m_dragFrom = m_cur.q;
    m_boxA = m_boxB = pos;
    const Sketch *s = sketch();
    if (m_hCon >= 0) {
        m_drag = DragLabel;
        m_dragId = m_hCon;
    } else if (m_hPt >= 0 && !Sketch::reserved(m_hPt)) {
        m_drag = DragPoint;
        m_dragId = m_hPt;
    } else if (m_hEnt >= 0 && !Sketch::reserved(m_hEnt)) {
        m_drag = isRound(s->ents.at(m_hEnt)) ? DragRadius : DragEnt;
        m_dragId = m_hEnt;
    } else if (m_hPt < 0 && m_hEnt < 0) m_drag = DragBox;
}

void ModelView::mouseMoveEvent(QMouseEvent *e) {
    if (measuring()) return Viewer::mouseMoveEvent(e);
    const QPointF pos = e->position();
    if (m_zoomArea) {
        m_boxB = pos;
        return update();
    }
    if (e->buttons() && (pos.toPoint() - m_pressPos).manhattanLength() > 4) emit cameraMoving();
    if (!m_sketch) {
        if (m_arrowDrag && (e->buttons() & Qt::LeftButton)) {
            // Ok boyunca: ekrandaki izdüşümden
            const QPointF a = toScreen(m_arrowO), u = toScreen(m_arrowO + m_arrowD * 100) - a;
            if (len(u) > 4) {
                double l = dot(pos - unit(u) * 14 - a, u) / dot(u, u) * 100;
                const double st = std::max(0.1, std::pow(10.0, std::floor(std::log10(std::max(1e-6, mmPerPx() * 4)))));
                l = std::round(l / st) * st;
                m_dragged = true;
                emit arrowDragged(l);
            }
            return;
        }
        Viewer::mouseMoveEvent(e);
        if (!e->buttons()) {
            hoverSolid(pos);
            const int k = (planesShown || (m_pick == PickAny && !refShapes.empty())) && m_hFace < 0 ? planeAt(pos) : -1;
            if (k != m_hPlane) m_hPlane = k, update();
        }
        return;
    }
    if (!e->buttons()) {
        step(pos);
        return;
    }
    if ((pos.toPoint() - m_pressPos).manhattanLength() > 4) m_moved = true;
    if (!m_moved) return;
    Sketch *s = sketch();
    QPointF q;
    toPlane(pos, m_frame, q);
    switch (m_drag) {
    case DragPan: {
        const QPointF d = pos - QPointF(m_lastPos);
        const QMatrix4x4 v = viewMatrix();
        const float k = float(mmPerPx());
        m_target -= QVector3D(v(0, 0), v(0, 1), v(0, 2)) * float(d.x()) * k;
        m_target += QVector3D(v(1, 0), v(1, 1), v(1, 2)) * float(d.y()) * k;
        break;
    }
    case DragPoint: {
        // Hedefte başka nokta varsa ona yapışır
        QPointF t = tidy(q);
        for (int p : s->usedPoints())
            if (p != m_dragId && opt.snapPoint && len(toScreen(m_frame.at(s->at(p))) - pos) < 9) t = s->at(p);
        if (opt.snapPoint && len(toScreen(m_frame.at({0, 0})) - pos) < 9) t = {0, 0};
        s->dragPoint(m_dragId, t);
        m_cur.q = t;
        break;
    }
    case DragEnt:
        s->dragEntity(m_dragId, q - m_dragFrom);
        m_dragFrom = q;
        break;
    case DragRadius: {
        const double st = std::pow(10.0, std::floor(std::log10(std::max(1e-6, mmPerPx() * 4))));
        s->dragRadius(m_dragId, std::max(st, std::round(len(q - s->at(s->ents.at(m_dragId).p[0])) / st) * st));
        break;
    }
    case DragLabel:
        if (SkConstraint *c = s->constraint(m_dragId)) c->label = q;
        break;
    case DragBox: m_boxB = pos; break;
    case NoDrag: break;
    }
    m_lastPos = pos.toPoint();
    if (m_drag == DragPoint || m_drag == DragEnt || m_drag == DragRadius) emit sketchMoving();
    emit statusChanged();
    update();
}

void ModelView::mouseReleaseEvent(QMouseEvent *e) {
    if (measuring()) return Viewer::mouseReleaseEvent(e);
    const QPointF pos = e->position();
    const bool add = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    if (m_zoomArea) {
        const QRectF r = QRectF(m_boxA, pos).normalized();
        if (!m_zoomDrag) return;
        setZoomArea(false);
        if (r.width() < 6 || r.height() < 6) return;
        remember();
        const QPointF d = r.center() - QPointF(width() / 2.0, height() / 2.0);
        const QMatrix4x4 v = viewMatrix();
        const float k = float(mmPerPx());
        m_target += QVector3D(v(0, 0), v(0, 1), v(0, 2)) * float(d.x()) * k;
        m_target -= QVector3D(v(1, 0), v(1, 1), v(1, 2)) * float(d.y()) * k;
        m_scale *= float(std::max(r.width() / std::max(1, width()), r.height() / std::max(1, height())));
        return update();
    }
    if (!m_pressed) return;
    m_pressed = false;
    if (!m_sketch) {
        if (m_arrowDrag) {
            m_arrowDrag = false;
            if (m_dragged) emit arrowReleased();
            return;
        }
        if (m_dragged) return;
        if (e->button() == Qt::RightButton) {
            emit rightClicked(e->globalPosition().toPoint());
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        if (m_pick == PickRegions) {
            const int r = regionAt(pos);
            if (r >= 0) emit regionClicked(r);
            return;
        }
        if (m_pick == PickNone) return;
        int edge = m_pick == PickEdges || m_pick == PickAny ? nearEdge(pos) : -1;
        Vec3 hit;
        const int face = rayFace(pos, &hit);
        if (m_pick == PickFaces && face >= 0) {
            // Delik yeri: dairenin merkezi, köşe ya da çizim noktası yakınsa ona yapışır
            const Vec3 n = m_model->faces()[size_t(face)].normal;
            double bd = 12;
            Vec3 best = hit;
            auto cand = [&](const Vec3 &p) {
                const double d = len(toScreen(p) - pos);
                if (d < bd && std::abs((p - hit).dot(n)) < 1e-3) bd = d, best = p;
            };
            for (const ModelEdge &x : m_model->edges())
                if (x.f1 == face || x.f2 == face) {
                    if (x.kind == ModelEdge::Circle) cand(x.center);
                    cand({x.pts.front().x(), x.pts.front().y(), x.pts.front().z()});
                    cand({x.pts.back().x(), x.pts.back().y(), x.pts.back().z()});
                }
            for (int id : shownSketches)
                if (const ModelFeature *f = m_model->find(id)) {
                    Frame fr;
                    if (!m_model->frame(*f, fr)) continue;
                    for (int p : f->sketch.usedPoints()) {
                        Vec3 v = fr.at(f->sketch.at(p));
                        v = v + n * (hit - v).dot(n);  // başka yükseklikteki çizim: yüzeye izdüşüm
                        cand(v);
                    }
                }
            hit = best;
        }
        if (face < 0 && edge < 0 && (planesShown || !refShapes.empty())) {
            if (const int k = planeAt(pos); k >= 0) return emit planePicked(planeCode(k));
        }
        emit picked(edge >= 0 ? -1 : face, edge, hit.q(), add);
        return;
    }
    Sketch *s = sketch();
    if (!s) return;
    if (m_drag == DragPan) {
        m_drag = NoDrag;
        if (!m_moved && e->button() == Qt::RightButton) cancelStep();
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    const Drag d = m_drag;
    m_drag = NoDrag;
    if (m_tool != Select) {
        if (m_moved && len(pos - QPointF(m_pressPos)) > 12 && m_clicks.size() == 1 && m_tool != Offset && m_tool != Spline) step(pos);  // basılı tutup çekerek çizenler
        if (m_tool == Dim) dimClick(m_cur, pos);
        else if (m_tool == Project) projectEdge(m_hEdge);
        else if ((m_tool >= Line && m_tool <= Text) || m_tool == Offset) click(m_cur, add);
        else relationClick(m_cur);
        if (m_sketch) step(pos);
        return;
    }
    if (m_moved && d != NoDrag) {
        if (d == DragBox) {
            const QRectF r = QRectF(m_boxA, m_boxB).normalized();
            if (!add) selPts.clear(), selEnts.clear(), selCons.clear();
            const bool cross_ = m_boxB.x() < m_boxA.x();  // sağdan sola: değenleri de al
            for (const auto &x : s->ents) {
                if (Sketch::reserved(x.first)) continue;
                std::vector<QPointF> pl;
                if (x.second.type == SkEntity::Text) {
                    for (const auto &l : s->textLoops(x.first)) pl.insert(pl.end(), l.begin(), l.end());
                } else pl = s->polyline(x.first, mmPerPx());
                bool all = !pl.empty(), any = false;
                for (size_t i = 0; i < pl.size(); ++i) {
                    const QPointF a = screenOf(pl[i]);
                    const bool in = r.contains(a);
                    all = all && in;
                    any = any || in;
                    if (cross_ && !any && i + 1 < pl.size())
                        for (int t = 1; t < 16; ++t) any = any || r.contains(a + (screenOf(pl[i + 1]) - a) * (t / 16.0));
                }
                if (cross_ ? any : all) selEnts.insert(x.first);
            }
            emit selectionChanged();
            update();
            return;
        }
        if (d == DragPoint && opt.snapPoint && s->pts.count(m_dragId)) {
            // Bırakılan noktadaki nokta ile birleşir
            const QPointF q = s->at(m_dragId);
            std::set<int> u = s->usedPoints();
            u.insert(Sketch::kOrigin);
            for (int p : u)
                if (p != m_dragId && len(s->at(p) - q) < 1e-6) {
                    s->tryConstraint(make(SkConstraint::Coincident, {m_dragId, p}, {}));
                    break;
                }
        }
        commit(d == DragLabel ? QStringLiteral("Ölçü yeri") : QStringLiteral("Taşı"));
        return;
    }
    if (!add) selPts.clear(), selEnts.clear(), selCons.clear();
    auto flip = [&](std::set<int> &st, int id) {
        if (!st.erase(id)) st.insert(id);
    };
    if (m_hCon >= 0) {
        flip(selCons, m_hCon);
        const SkConstraint *c = s->constraint(m_hCon);
        if (d == DragLabel && !add && c && c->isDimension())  // ölçüye tıklayınca değiştirme kutusu
            for (const auto &l : m_labels)
                if (l.first == m_hCon) {
                    openEditor(m_hCon, l.second);
                    break;
                }
    } else if (m_hPt >= 0) flip(selPts, m_hPt);
    else if (m_hEnt >= 0) flip(selEnts, m_hEnt);
    emit selectionChanged();
    update();
}

void ModelView::mouseDoubleClickEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton) return;
    const QPointF pos = e->position();
    if (!m_sketch) {
        m_pressed = false;
        const int f = rayFace(pos);
        if (f >= 0 && m_pick == PickAny) emit doubleClicked(f);
        return;
    }
    if (m_tool == Spline) {
        m_pressed = false;
        finishSpline(false);
        return;
    }
    if (m_tool != Select) {  // hızlı iki tıklama: ikincisi de tıklama sayılır
        mousePressEvent(e);
        return;
    }
    m_pressed = false;
    step(pos);
    const Sketch *s = sketch();
    if (m_hCon >= 0 && s->constraint(m_hCon) && s->constraint(m_hCon)->isDimension()) {
        for (const auto &l : m_labels)
            if (l.first == m_hCon) return openEditor(m_hCon, l.second);
    } else if (m_hEnt >= 0 && s->ents.at(m_hEnt).type == SkEntity::Text) emit textEditRequested(m_hEnt);
    else if (m_hEnt >= 0 && !Sketch::reserved(m_hEnt)) {  // bağlı bütün çizgiler
        for (int i : s->chain(m_hEnt)) selEnts.insert(i);
        emit selectionChanged();
        update();
    }
}

void ModelView::wheelEvent(QWheelEvent *e) {
    // İmlecin altındaki nokta yerinde kalır
    if (!m_wheelAt.isValid() || m_wheelAt.elapsed() > 700) remember();
    m_wheelAt.start();
    emit cameraMoving();
    const double k0 = mmPerPx();
    Viewer::wheelEvent(e);
    const double k1 = mmPerPx();
    const QPointF p = e->position() - QPointF(width() / 2.0, height() / 2.0);
    const QMatrix4x4 v = viewMatrix();
    m_target += QVector3D(v(0, 0), v(0, 1), v(0, 2)) * float(p.x() * (k0 - k1));
    m_target -= QVector3D(v(1, 0), v(1, 1), v(1, 2)) * float(p.y() * (k0 - k1));
    if (m_sketch) step(e->position());
    e->accept();
}

void ModelView::leaveEvent(QEvent *e) {
    Viewer::leaveEvent(e);
    m_hasCur = false;
    m_hPt = m_hEnt = m_hCon = m_hEdge = m_hRegion = m_hPlane = -1;
    if (m_hFace >= 0) {
        m_hFace = -1;
        refreshColors();
    }
    updatePreview();
}

bool ModelView::event(QEvent *e) {
    // Çizerken tek tuşlar pencere kısayolu değil, çizim aracı ya da ölçüdür
    if (e->type() == QEvent::ShortcutOverride && m_sketch) {
        auto *k = static_cast<QKeyEvent *>(e);
        if (!(k->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) && k->key() != Qt::Key_F && (k->key() < Qt::Key_F1 || k->key() > Qt::Key_F35)) {
            e->accept();
            return true;
        }
    }
    if (e->type() == QEvent::KeyPress && m_sketch && static_cast<QKeyEvent *>(e)->key() == Qt::Key_Tab) {
        keyPressEvent(static_cast<QKeyEvent *>(e));
        return true;
    }
    return Viewer::event(e);
}

void ModelView::keyPressEvent(QKeyEvent *e) {
    if (measuring()) return Viewer::keyPressEvent(e);
    if (!m_sketch) {
        e->ignore();
        return;
    }
    const int k = e->key();
    const QString t = e->text();
    const bool ctrl = e->modifiers() & (Qt::ControlModifier | Qt::AltModifier);
    if (k == Qt::Key_Escape) return cancelStep();
    if (k == Qt::Key_Delete || (k == Qt::Key_Backspace && m_fields.empty())) return deleteSelection();
    if (!m_fields.empty() && !ctrl) {
        Field &f = m_fields[size_t(m_field)];
        const bool typing = !f.typed.isEmpty();
        if (!t.isEmpty() && (t[0].isDigit() || t[0] == QLatin1Char('.') || t[0] == QLatin1Char(',') || t[0] == QLatin1Char('-') || (typing && QStringLiteral("+*/()").contains(t[0])))) {
            f.typed += t;
            updatePreview();
            return;
        }
        if (k == Qt::Key_Backspace) {
            f.typed.chop(1);
            updatePreview();
            return;
        }
        if (k == Qt::Key_Tab) {
            m_field = (m_field + 1) % int(m_fields.size());
            update();
            return;
        }
    }
    if (k == Qt::Key_Return || k == Qt::Key_Enter) {
        bool a = false, b = false;
        fieldValue(0, &a);
        fieldValue(1, &b);
        if (m_tool == Fillet || m_tool == Chamfer) {
            if (a && fieldValue(0) > 0) {
                (m_tool == Fillet ? opt.fillet : opt.chamfer) = fieldValue(0);
                m_fields.clear();
                refreshFields();
                emit toolChanged();
            }
        } else if (a || b) {
            const Snap c = m_cur;
            click(c, false);
        } else if (m_tool == Spline) finishSpline(false);
        else if (m_tool == Mirror && m_selecting && !selEnts.empty()) {
            m_selecting = false;
            emit statusChanged();
        } else if (m_tool != Select) cancelStep();
        updatePreview();
        return;
    }
    if (!ctrl && k == Qt::Key_S) return emit shortcutBox();
    if (!ctrl) {
        static const std::map<int, Tool> keys = {{Qt::Key_L, Line}, {Qt::Key_A, Arc}, {Qt::Key_C, Circle}, {Qt::Key_R, Rect}, {Qt::Key_P, Polygon}, {Qt::Key_K, Slot},
                                                 {Qt::Key_E, Spline}, {Qt::Key_T, Trim}, {Qt::Key_U, Extend}, {Qt::Key_Q, Fillet}, {Qt::Key_O, Offset}, {Qt::Key_D, Dim}, {Qt::Key_G, Construction}};
        const auto it = keys.find(k);
        if (it != keys.end()) return setTool(it->second);
    }
    e->ignore();
}

// ============================================================================================
// Boyama
// ============================================================================================
void ModelView::paintGrid() {
    const double mm = mmPerPx();
    double st = std::pow(10.0, std::ceil(std::log10(mm * 9)));
    if (st / 2 / mm >= 9) st /= 2;
    QPointF c;
    toPlane({width() / 2.0, height() / 2.0}, m_frame, c);
    const double ext = std::hypot(width(), height()) * mm;
    if (st == m_gridStep && len(c - m_gridAt) < ext * 0.4 && ext < m_gridExt && ext > m_gridExt * 0.4) return;
    m_gridStep = st;
    m_gridAt = c;
    m_gridExt = ext * 1.5;
    std::vector<Segment> g;
    const double e = m_gridExt;
    auto line = [&](QPointF a, QPointF b, const QVector3D &col) { g.push_back({m_frame.at(a).q(), m_frame.at(b).q(), col}); };
    line({c.x() - e, 0}, {c.x() + e, 0}, {0.80f, 0.33f, 0.36f});
    line({0, c.y() - e}, {0, c.y() + e}, {0.25f, 0.60f, 0.42f});
    const QVector3D col(0.35f, 0.42f, 0.48f);
    for (const ModelEdge &ed : m_model->edges())
        for (size_t i = 0; i + 1 < ed.pts.size(); ++i) g.push_back({ed.pts[i], ed.pts[i + 1], col});
    m_overlay = std::move(g);
    m_linesDirty = true;
}

void ModelView::paintGL() {
    if (m_sketch && m_model) paintGrid();
    Viewer::paintGL();
    m_top->update();
}
void ModelView::resizeGL(int w, int h) {
    Viewer::resizeGL(w, h);
    m_top->setGeometry(rect());
}
void ModelView::paintTop() {
    if (!m_model) return;
    QPainter p(m_top);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_sketch) paintSketch(p);
    else paintSolid(p);
    paintTriad(p);
    if (m_zoomDrag) {
        p.setPen(QPen(accent(), 1.4, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(m_boxA, m_boxB).normalized());
    }
}

void ModelView::drawEnt(QPainter &p, const Sketch &s, int id) const {
    const SkEntity &e = s.ents.at(id);
    QPainterPath path;
    auto add = [&](const std::vector<QPointF> &pl, bool close) {
        for (size_t i = 0; i < pl.size(); ++i) {
            const QPointF q = toScreen(m_frame.at(pl[i]));
            if (i) path.lineTo(q);
            else path.moveTo(q);
        }
        if (close) path.closeSubpath();
    };
    if (e.type == SkEntity::Text)
        for (const auto &l : s.textLoops(id)) add(l, true);
    else add(s.polyline(id, mmPerPx() * 0.2), e.type == SkEntity::Circle);
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
}

void ModelView::paintSketch(QPainter &p) {
    const Sketch *sp = sketch();
    if (!sp) return;
    const Sketch &s = m_hasPreview && (m_tool == Fillet || m_tool == Chamfer) ? m_preview : *sp;
    const QColor line = ink(this), acc = accent();
    auto S = [&](QPointF q) { return toScreen(m_frame.at(q)); };
    // Kapalı bölgeler
    if (m_drag == NoDrag || m_drag == DragBox || m_drag == DragPan || m_drag == DragLabel)
        for (const SketchRegion &r : m_skRegions) {
            QPainterPath path;
            for (const auto &l : r.loops) {
                QPolygonF g;
                for (QPointF q : l) g << S(q);
                path.addPolygon(g);
                path.closeSubpath();
            }
            p.fillPath(path, QColor(0x4F, 0x8F, 0xD0, 34));
        }
    auto pen = [&](const QColor &c, double w, bool dash) {
        QPen q(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        if (dash) q.setDashPattern({5, 3.5});
        return q;
    };
    const std::set<int> rel(m_relE.begin(), m_relE.end());
    for (const auto &e : s.ents) {
        if (Sketch::reserved(e.first)) {
            if (e.first == m_hEnt || rel.count(e.first)) {
                QPointF c;
                toPlane({width() / 2.0, height() / 2.0}, m_frame, c);
                const double L = std::hypot(width(), height()) * mmPerPx();
                p.setPen(pen(acc, 2.4, false));
                if (e.first == Sketch::kAxisX) p.drawLine(S({c.x() - L, 0}), S({c.x() + L, 0}));
                else p.drawLine(S({0, c.y() - L}), S({0, c.y() + L}));
            }
            continue;
        }
        const bool sel = selEnts.count(e.first) || rel.count(e.first) || (m_tool == Offset && !m_clicks.empty() && m_clicks[0].ent == e.first);
        bool loose = false;
        for (int q : e.second.p) loose = loose || m_free.count(q);
        QColor c = e.second.construction ? QColor(line.red(), line.green(), line.blue(), 150) : loose ? dimInk(this) : line;
        double w = e.second.construction ? 1.3 : 2.2;
        if (e.first == m_hEnt) c = m_tool == Trim ? QColor(0xC6, 0x28, 0x28) : acc.lighter(115), w = 3;
        if (sel || m_previewNew.count(e.first)) c = acc, w = 3;
        p.setPen(pen(c, w, e.second.construction));
        drawEnt(p, s, e.first);
    }
    // Ön izleme
    if (m_hasPreview && &s != &m_preview)
        for (int id : m_previewNew) {
            const bool con = m_preview.ents.at(id).construction;
            p.setPen(pen(acc, con ? 1.4 : 2.6, con || m_tool == Line || m_tool == Spline));
            drawEnt(p, m_preview, id);
        }
    // Yardımcı hizalama çizgileri
    p.setPen(QPen(kOk, 1, Qt::DashLine));
    if (m_hasCur && m_tool >= Line && m_tool <= Text)
        for (size_t i = 0; i + 1 < m_cur.guide.size(); i += 2) p.drawLine(S(m_cur.guide[i]), S(m_cur.guide[i + 1]));
    // Noktalar
    const std::set<int> relP(m_relP.begin(), m_relP.end());
    std::set<int> used = s.usedPoints();
    used.insert(Sketch::kOrigin);
    for (int q : used) {
        const bool hot = q == m_hPt || selPts.count(q) || relP.count(q);
        const QPointF c = S(s.at(q));
        if (q == Sketch::kOrigin) {
            p.setPen(QPen(hot ? acc : line, 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, 4, 4);
            continue;
        }
        p.setPen(QPen(hot ? acc : m_free.count(q) ? dimInk(this) : line, hot ? 2.2 : 1.4));
        p.setBrush(selPts.count(q) || relP.count(q) ? acc : QColor(255, 255, 255));
        p.drawEllipse(c, hot ? 4.6 : 3.0, hot ? 4.6 : 3.0);
    }
    if (m_clicks.empty() && m_drag == NoDrag)
        for (QPointF q : m_open) {
            p.setPen(QPen(QColor(0xC6, 0x28, 0x28), 1.8));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(S(q), 7, 7);
        }
    for (const Snap &c : m_clicks) {
        p.setPen(QPen(acc, 2));
        p.setBrush(Qt::white);
        p.drawEllipse(S(c.q), 4.2, 4.2);
    }
    if (m_tool == Project && m_hEdge >= 0) {
        QPolygonF g;
        for (const QVector3D &q : m_model->edges()[size_t(m_hEdge)].pts) g << toScreen({q.x(), q.y(), q.z()});
        p.setPen(pen(acc, 3.4, false));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(g);
    }
    paintDims(p);

    if (m_drag == DragBox && m_moved) {
        const bool cr = m_boxB.x() < m_boxA.x();
        p.setPen(QPen(cr ? kOk : kDim, 1, cr ? Qt::DashLine : Qt::SolidLine));
        p.setBrush(QColor((cr ? kOk : kDim).red(), (cr ? kOk : kDim).green(), (cr ? kOk : kDim).blue(), 30));
        p.drawRect(QRectF(m_boxA, m_boxB).normalized());
    }
    // Yakalama işareti
    if (m_hasCur && m_tool >= Line && m_tool <= Text) {
        Snap c = m_cur;
        applyTyped(c);
        const QPointF q = S(c.q);
        QString t;
        switch (c.kind) {
        case Snap::End: t = QStringLiteral("Uç nokta"); break;
        case Snap::Center: t = QStringLiteral("Merkez"); break;
        case Snap::Mid: t = QStringLiteral("Orta nokta"); break;
        case Snap::Cross: t = QStringLiteral("Kesişme"); break;
        case Snap::Quad: t = QStringLiteral("Çeyrek nokta"); break;
        case Snap::TanPt: t = QStringLiteral("Teğet"); break;
        case Snap::Foot: t = QStringLiteral("Dik"); break;
        case Snap::On: t = QStringLiteral("Çizgi üstünde"); break;
        default: break;
        }
        if (c.point == Sketch::kOrigin) t = QStringLiteral("Sıfır noktası");
        if (c.dir == 'H') t = t.isEmpty() ? QStringLiteral("Yatay") : t + QStringLiteral(", yatay");
        if (c.dir == 'V') t = t.isEmpty() ? QStringLiteral("Düşey") : t + QStringLiteral(", düşey");
        if (c.tangent >= 0) t = QStringLiteral("Teğet");
        if (c.perp >= 0) t = QStringLiteral("Dik");
        if (c.kind != Snap::Free && c.kind != Snap::Grid) {
            p.setPen(QPen(kOk, 2.4));
            p.setBrush(Qt::NoBrush);
            p.drawRect(QRectF(q.x() - 8, q.y() - 8, 16, 16));
        }
        p.setPen(QPen(acc, 2));
        p.setBrush(Qt::white);
        p.drawEllipse(q, 4, 4);
        if (!t.isEmpty()) {
            p.setFont(cond(14));
            const double w = QFontMetricsF(p.font()).horizontalAdvance(t) + 14;
            pill(p, q + QPointF(q.x() - w - 14 > 0 ? -w / 2 - 14 : w / 2 + 14, 22), t, kOk, kOk, Qt::white);
        }
    }
    // Boy / açı kutusu
    if (m_hasCur && !m_fields.empty()) {
        const QFont f = cond(14);
        const QFontMetricsF fm(f);
        double w = 14;
        std::vector<double> lw, vw;
        std::vector<QString> txt;
        for (size_t i = 0; i < m_fields.size(); ++i) {
            const Field &x = m_fields[i];
            txt.push_back(x.typed.isEmpty() ? QString::number(x.value, 'f', x.unit.isEmpty() ? 3 : 1) + x.unit : x.typed + QLatin1Char('|'));
            lw.push_back(fm.horizontalAdvance(x.label) + 5);
            vw.push_back(std::max(34.0, fm.horizontalAdvance(txt.back()) + 12));
            w += lw.back() + vw.back() + (i ? 10 : 0);
        }
        QPointF o = S(m_cur.q) + QPointF(14, -58);
        o.setX(std::clamp(o.x(), 4.0, std::max(4.0, width() - w - 4)));
        o.setY(std::max(4.0, o.y()));
        p.setPen(Qt::NoPen);
        p.setBrush(kInk);
        p.drawRoundedRect(QRectF(o.x(), o.y(), w, 30), 8, 8);
        p.setFont(f);
        double x = o.x() + 7;
        for (size_t i = 0; i < m_fields.size(); ++i) {
            if (i) x += 10;
            p.setPen(Qt::white);
            p.drawText(QRectF(x, o.y(), lw[i], 30), Qt::AlignVCenter | Qt::AlignLeft, m_fields[i].label);
            x += lw[i];
            const bool on = int(i) == m_field && m_fields.size() > 1;
            p.setPen(on ? QPen(acc, 2) : QPen(Qt::NoPen));
            p.setBrush(Qt::white);
            p.drawRoundedRect(QRectF(x, o.y() + 5, vw[i], 20), 4, 4);
            p.setPen(m_fields[i].typed.isEmpty() ? kInk : currentTheme().ribbon.accent);
            p.drawText(QRectF(x, o.y() + 5, vw[i], 20), Qt::AlignCenter, txt[i]);
            x += vw[i];
        }
    }
}

void ModelView::paintDims(QPainter &p) {
    const Sketch *sp = sketch();
    const Sketch &s = m_hasPreview && (m_tool == Fillet || m_tool == Chamfer) ? m_preview : *sp;
    m_labels.clear();
    m_badges.clear();
    auto S = [&](QPointF q) { return toScreen(m_frame.at(q)); };
    const QColor blue = ink(this);
    auto thin = [&](QPointF a, QPointF b) {
        p.setPen(QPen(blue, 1));
        p.drawLine(a, b);
    };
    auto draw = [&](const SkConstraint &c, bool ghost) {
        QString t = num(c.isDimension() && c.type != SkConstraint::Offset && !ghost ? c.value : s.measure(c));
        QPointF L = S(c.label);
        auto between = [&](QPointF a, QPointF b, QPointF dir) {
            // a, b: ölçülen iki nokta (ekran); dir: ölçü çizgisinin yönü
            dir = unit(dir);
            const QPointF n = perpLeft(dir);
            const QPointF a2 = a + n * dot(L - a, n), b2 = b + n * dot(L - b, n);
            thin(a, a2 + unit(a2 - a) * 5);
            thin(b, b2 + unit(b2 - b) * 5);
            p.setPen(QPen(blue, 1.4));
            p.drawLine(a2, b2);
            const double t0 = dot(L - a2, unit(b2 - a2));
            if (t0 < 0) p.drawLine(L, a2);
            if (t0 > len(b2 - a2)) p.drawLine(L, b2);
            if (len(b2 - a2) > 24) {
                arrowHead(p, a2, a2 - b2, blue);
                arrowHead(p, b2, b2 - a2, blue);
            } else {
                arrowHead(p, a2, b2 - a2, blue);
                arrowHead(p, b2, a2 - b2, blue);
            }
        };
        switch (c.type) {
        case SkConstraint::Distance: between(S(s.at(c.p[0])), S(s.at(c.p[1])), S(s.at(c.p[1])) - S(s.at(c.p[0]))); break;
        case SkConstraint::DistanceX: between(S(s.at(c.p[0])), S(s.at(c.p[1])), S({1, 0}) - S({0, 0})); break;
        case SkConstraint::DistanceY: between(S(s.at(c.p[0])), S(s.at(c.p[1])), S({0, 1}) - S({0, 0})); break;
        case SkConstraint::PointLine:
        case SkConstraint::LineLine: {
            const SkEntity &e = s.ents.at(c.e[0]);
            const QPointF a = s.at(e.p[0]), u = unit(s.at(e.p[1]) - a);
            const QPointF q = c.type == SkConstraint::PointLine ? s.at(c.p[0]) : s.at(s.ents.at(c.e[1]).p[0]);
            const QPointF f = a + u * dot(q - a, u);
            between(S(q), S(f), S(f) - S(q));
            break;
        }
        case SkConstraint::Radius:
        case SkConstraint::Diameter: {
            const SkEntity &e = s.ents.at(c.e[0]);
            const QPointF o = S(s.at(e.p[0]));
            QPointF d = L - o;
            const QPointF rim = o + unit(d) * (e.r / mmPerPx());
            if (e.type == SkEntity::Arc) {
                // Ok yayın dışına düşüyorsa yay ince çizgiyle oraya kadar uzatılır
                const QPointF C = s.at(e.p[0]), A = s.at(e.p[1]) - C, B = s.at(e.p[2]) - C, D = c.label - C;
                const double tau = 6.28318530717959, a0 = std::atan2(A.y(), A.x());
                auto turn = [&](QPointF v) { double w = std::fmod(std::atan2(v.y(), v.x()) - a0, tau); return w < 0 ? w + tau : w; };
                const double end = turn(B), at = turn(D);
                if (at > end) {
                    const bool fromEnd = at - end < tau - at;
                    const double f = a0 + (fromEnd ? end : at), l = fromEnd ? at - end : tau - at;
                    QPolygonF g;
                    for (int i = 0; i <= 40; ++i) g << S(C + QPointF(std::cos(f + l * i / 40), std::sin(f + l * i / 40)) * e.r);
                    p.setPen(QPen(blue, 1));
                    p.setBrush(Qt::NoBrush);
                    p.drawPolyline(g);
                }
            }
            p.setPen(QPen(blue, 1.4));
            if (len(d) < e.r / mmPerPx()) {  // yazı içeride
                p.drawLine(L, rim);
                arrowHead(p, rim, d, blue);
            } else {
                p.drawLine(L, rim);
                arrowHead(p, rim, d * -1, blue);
            }
            t = (c.type == SkConstraint::Radius ? QStringLiteral("R") : QStringLiteral("Ø")) + t;
            break;
        }
        case SkConstraint::Angle: {
            const SkEntity &a = s.ents.at(c.e[0]), &b = s.ents.at(c.e[1]);
            const QPointF A = s.at(a.p[0]), B = s.at(b.p[0]);
            const double s1 = c.sgn.size() > 0 ? c.sgn[0] : 1, s2 = c.sgn.size() > 1 ? c.sgn[1] : 1;
            const QPointF u = unit(s.at(a.p[1]) - A) * s1, w = unit(s.at(b.p[1]) - B) * s2;
            const double k = cross(u, w);
            if (std::abs(k) > 1e-9) {
                const QPointF I = A + u * (cross(B - A, w) / k);
                const double r = len(c.label - I), a0 = std::atan2(u.y(), u.x());
                const double sw = std::atan2(cross(u, w), dot(u, w));
                QPolygonF g;
                for (int i = 0; i <= 40; ++i) g << S(I + QPointF(std::cos(a0 + sw * i / 40), std::sin(a0 + sw * i / 40)) * r);
                thin(S(I), g.front());
                thin(S(I), g.back());
                p.setPen(QPen(blue, 1.4));
                p.setBrush(Qt::NoBrush);
                p.drawPolyline(g);
                arrowHead(p, g[0], g[0] - g[2], blue);
                arrowHead(p, g[40], g[40] - g[38], blue);
            }
            t += QStringLiteral("°");
            break;
        }
        case SkConstraint::Offset: {
            t = num(c.value);
            if (c.label.isNull() && !c.e.empty()) {
                const auto pl = s.polyline(c.e.size() > 1 ? c.e[1] : c.e[0], 1);
                if (!pl.empty()) L = S(pl[pl.size() / 2]) + QPointF(16, -16);
            }
            break;
        }
        default: break;
        }
        const bool sel = selCons.count(c.id) > 0, hot = c.id == m_hCon;
        const QColor bc = sel || hot || ghost ? accent() : kDim;
        p.setFont(cond(16, false));
        const double tw = QFontMetricsF(p.font()).horizontalAdvance(t) + 8;
        const QRectF r(L.x() - tw / 2, L.y() - 10, tw, 20);
        QColor bk = currentTheme().view2;
        p.fillRect(r, bk);
        p.setPen(sel || hot || ghost ? bc : blue);
        p.drawText(r, Qt::AlignCenter, t);
        if (!ghost) m_labels.push_back({c.id, r.adjusted(-2, -2, 2, 2)});
    };
    // Bağ işaretleri
    if (opt.badges) {
        std::map<std::pair<int, int>, int> stack;  // aynı yerdekiler yan yana
        for (const auto &c : s.cons) {
            QString ic;
            QPointF at;
            auto mid = [&](int e) {
                const auto &E = s.ents.at(e);
                if (E.type == SkEntity::Line && !Sketch::reserved(e)) return S((s.at(E.p[0]) + s.at(E.p[1])) / 2);
                if (isRound(E)) return S(s.at(E.p[0]) + QPointF(0, E.type == SkEntity::Circle ? -E.r : 0));
                return S({0, 0});
            };
            auto beside = [&](int e) {
                const auto &E = s.ents.at(e);
                if (E.type != SkEntity::Line) return mid(e);
                return mid(e) + perpLeft(unit(S(s.at(E.p[1])) - S(s.at(E.p[0])))) * 15;
            };
            switch (c.type) {
            case SkConstraint::Tangent: {
                ic = QStringLiteral("m_teget");
                // Değme noktası: ortak uç ya da en yakın yer
                const SkEntity &a = s.ents.at(c.e[0]), &b = s.ents.at(c.e[1]);
                const SkEntity &r = isRound(a) ? a : b;
                const int o = isRound(a) ? c.e[1] : c.e[0];
                QPointF q;
                s.distanceTo(o, s.at(r.p[0]), &q);
                for (int x : a.p)
                    for (int y : b.p)
                        if (x == y && !(isRound(a) && x == a.p[0])) q = s.at(x);
                at = S(q) + unit(S(q) - S(s.at(r.p[0]))) * 18;
                break;
            }
            case SkConstraint::Concentric:
                ic = QStringLiteral("m_es_merkez");
                at = S(s.at(s.ents.at(c.e[0]).p[0])) + QPointF(0, 26);
                break;
            case SkConstraint::Horizontal: ic = QStringLiteral("m_yatay"); at = c.e.empty() ? (S(s.at(c.p[0])) + S(s.at(c.p[1]))) / 2 + QPointF(0, 14) : beside(c.e[0]); break;
            case SkConstraint::Vertical: ic = QStringLiteral("m_dusey"); at = c.e.empty() ? (S(s.at(c.p[0])) + S(s.at(c.p[1]))) / 2 + QPointF(14, 0) : beside(c.e[0]); break;
            case SkConstraint::Parallel: ic = QStringLiteral("m_paralel"); at = beside(c.e[1]); break;
            case SkConstraint::Perpendicular: ic = QStringLiteral("m_dik"); at = beside(c.e[0]); break;
            case SkConstraint::Equal: ic = QStringLiteral("m_esit"); at = beside(c.e[1]); break;
            case SkConstraint::Midpoint: ic = QStringLiteral("m_orta_nokta"); at = S(s.at(c.p[0])) + QPointF(0, 16); break;
            case SkConstraint::Fix: ic = QStringLiteral("m_sabitle"); at = S(s.at(c.p[0])) + QPointF(12, -12); break;
            case SkConstraint::Symmetric:
                if (c.p.empty()) continue;
                ic = QStringLiteral("m_simetrik");
                at = S(s.at(c.p[0])) + QPointF(14, 12);
                break;
            default: continue;
            }
            int &n = stack[{int(std::floor(at.x() / 14)), int(std::floor(at.y() / 14))}];
            at += QPointF(n * 19, 0);
            ++n;
            const bool big = c.type == SkConstraint::Tangent || c.type == SkConstraint::Concentric;
            const double h = big ? 11 : 8;
            const QRectF r(at.x() - h, at.y() - h, 2 * h, 2 * h);
            const bool sel = selCons.count(c.id) > 0 || c.id == m_hCon;
            p.setPen(QPen(sel ? accent() : QColor(0x1B, 0x7F, 0x4B, big ? 255 : 130), sel ? 2 : 1));
            p.setBrush(sel ? currentTheme().ribbon.accentSoft : QColor(0xE3, 0xF3, 0xEA, big ? 255 : 215));
            p.drawRoundedRect(r, big ? 6 : 4, big ? 6 : 4);
            const int px = int(2 * h - 5);
            art::line(ic, kOk).paint(&p, QRect(int(std::round(at.x() - px / 2.0)), int(std::round(at.y() - px / 2.0)), px, px));
            m_badges.push_back({c.id, r});
        }
    }
    for (const auto &c : s.cons)
        if (c.isDimension() && c.id != m_editCon) draw(c, false);
        else if (c.id == m_editCon) m_labels.push_back({c.id, QRectF(S(c.label) - QPointF(20, 11), QSizeF(40, 22))});
    if (m_tool == Dim && m_hasCur && (!m_relP.empty() || !m_relE.empty())) {
        SkConstraint c;
        if (dimFrom(m_cur.q, c)) draw(c, true);
    }
}

// 0..2 ana düzlemler, 3.. düzlem adımları
bool ModelView::planeOn(int i) const {
    if (i < 3) return i == planeSel || (planesShown & (1 << i));
    const RefShape &r = refShapes[size_t(i - 3)];
    return r.plane && (r.on || r.id == refSel || planesShown == 7);
}
QPolygonF ModelView::planeShape(int i) const {
    const Frame f = i < 3 ? SolidModel::planeFrame(i, 0) : refShapes[size_t(i - 3)].f;
    const Bounds b = m_model->mesh().bounds();
    QPointF a(-45, -45), z(45, 45);
    if (b.valid) {
        // Parçanın düzleme izdüşümü, biraz taşmış; sıfır noktası hep içinde
        if (i < 3) a = z = QPointF(0, 0);
        else a = QPointF(1e300, 1e300), z = -a;
        for (int k = 0; k < 8; ++k) {
            const QPointF q = f.to2d({k & 1 ? b.max.x() : b.min.x(), k & 2 ? b.max.y() : b.min.y(), k & 4 ? b.max.z() : b.min.z()});
            a = {std::min(a.x(), q.x()), std::min(a.y(), q.y())};
            z = {std::max(z.x(), q.x()), std::max(z.y(), q.y())};
        }
        const double m = 0.1 * std::max(z.x() - a.x(), z.y() - a.y()) + 1;
        a -= QPointF(m, m);
        z += QPointF(m, m);
    }
    QPolygonF g;
    for (QPointF q : {QPointF(a.x(), z.y()), QPointF(z.x(), z.y()), QPointF(z.x(), a.y()), QPointF(a.x(), a.y())}) g << toScreen(f.at(q));
    return g;
}
int ModelView::planeAt(QPointF s) const {
    // Önce kenarına yakın olan, sonra içi
    int in = -1;
    for (int i = 0; i < 3 + int(refShapes.size()); ++i) {
        if (!planeOn(i)) continue;
        const QPolygonF g = planeShape(i);
        for (int k = 0; k < 4; ++k) {
            const QPointF a = g[k], ab = g[(k + 1) % 4] - a;
            const double t = std::clamp(dot(s - a, ab) / std::max(1e-9, dot(ab, ab)), 0.0, 1.0);
            if (len(a + ab * t - s) < 8) return i;
        }
        if (in < 0 && g.containsPoint(s, Qt::OddEvenFill)) in = i;
    }
    return in;
}
void ModelView::paintPlanes(QPainter &p) {
    static const char *n[] = {"Üst düzlem", "Ön düzlem", "Yan düzlem"};
    for (const RefShape &r : refShapes) {
        if (r.plane || (!r.on && r.id != refSel)) continue;
        QPainterPath path;
        for (size_t k = 0; k < r.pts.size(); ++k) {
            const QPointF q = toScreen(Vec3{r.pts[k].x(), r.pts[k].y(), r.pts[k].z()});
            if (k) path.lineTo(q);
            else path.moveTo(q);
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(r.id == refSel ? accent() : dimInk(this), r.id == refSel ? 2.4 : 1.8));
        p.drawPath(path);
    }
    for (int i = 0; i < 3 + int(refShapes.size()); ++i) {
        if (i > 2 && !refShapes[size_t(i - 3)].plane) continue;
        const bool sel = i == planeSel || i == m_hPlane || (i > 2 && refShapes[size_t(i - 3)].id == refSel);
        if (!sel && !planeOn(i)) continue;
        const QPolygonF g = planeShape(i);
        QColor c = sel ? accent() : dimInk(this);
        p.setPen(QPen(c, sel ? 2 : 1.3));
        c.setAlpha(sel ? 38 : 16);
        p.setBrush(c);
        p.drawPolygon(g);
        p.setPen(sel ? ink(this) : dimInk(this));
        p.setFont(cond(14));
        p.drawText(g[0] + QPointF(7, 18), i < 3 ? QString::fromUtf8(n[i]) : refShapes[size_t(i - 3)].name);
    }
}

// Köşedeki eksen işareti
void ModelView::paintTriad(QPainter &p) {
    const QPointF o(46, height() - 96), b0 = toScreen(Vec3());
    const struct { Vec3 d; QColor c; const char *n; } ax[] = {{{1, 0, 0}, QColor(0xC6, 0x28, 0x28), "X"}, {{0, 1, 0}, QColor(0x1B, 0x7F, 0x4B), "Y"}, {{0, 0, 1}, dimInk(this), "Z"}};
    for (const auto &x : ax) {
        const QPointF d = (toScreen(x.d * (100 * mmPerPx())) - b0) * 0.34;
        if (len(d) < 6) continue;
        p.setPen(QPen(x.c, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(o, o + d);
        arrowHead(p, o + d + unit(d) * 6, d, x.c, 9);
        p.setFont(cond(14));
        p.setPen(x.c);
        p.drawText(QRectF(o + d + unit(d) * 15 - QPointF(8, 8), QSizeF(16, 16)), Qt::AlignCenter, QLatin1String(x.n));
    }
}

// ---- Görünüş ----
void ModelView::setDisplay(int style) {
    m_display = std::clamp(style, 0, 2);
    m_noEdges = m_display == 1;
    setMeshVisible(m_display != 2);
    refreshModel();
}
void ModelView::cut(int axis, double pos, bool flip) {
    setSection(axis, pos, flip);
    refreshModel();
}
void ModelView::remember() {
    if (!m_cams.empty() && m_cams.back().rot == m_rot && qFuzzyCompare(m_cams.back().scale, m_scale) && m_cams.back().target == m_target) return;
    m_cams.push_back({m_rot, m_scale, m_target});
    if (m_cams.size() > 40) m_cams.erase(m_cams.begin());
}
bool ModelView::previousView() {
    while (!m_cams.empty()) {
        const Cam c = m_cams.back();
        m_cams.pop_back();
        if (c.rot == m_rot && qFuzzyCompare(c.scale, m_scale) && c.target == m_target) continue;
        m_rot = c.rot, m_scale = c.scale, m_target = c.target;
        update();
        return true;
    }
    return false;
}
void ModelView::setZoomArea(bool on) {
    m_zoomArea = on;
    m_zoomDrag = false;
    if (on) setCursor(Qt::CrossCursor);
    else unsetCursor();
    update();
}

void ModelView::paintSolid(QPainter &p) {
    // Görünen çizimler
    for (const auto &f : m_model->features) {
        if (f.type != ModelFeature::SketchF || !shownSketches.count(f.id)) continue;
        Frame fr;
        if (!m_model->frame(f, fr)) continue;
        if (f.id == m_regionSketch)
            for (size_t i = 0; i < m_regions.size(); ++i) {
                const bool on = m_regionOn[i], hot = int(i) == m_hRegion;
                if (!on && !hot && m_pick != PickRegions) continue;
                QPainterPath path;
                for (const auto &l : m_regions[i].loops) {
                    QPolygonF g;
                    for (QPointF q : l) g << toScreen(fr.at(q));
                    path.addPolygon(g);
                    path.closeSubpath();
                }
                QColor c = on ? accent() : kDim;
                c.setAlpha(hot ? 110 : on ? 60 : 26);
                p.fillPath(path, c);
            }
        for (const auto &e : f.sketch.ents) {
            if (Sketch::reserved(e.first)) continue;
            QPainterPath path;
            auto add = [&](const std::vector<QPointF> &pl) {
                for (size_t i = 0; i < pl.size(); ++i) {
                    if (i) path.lineTo(toScreen(fr.at(pl[i])));
                    else path.moveTo(toScreen(fr.at(pl[i])));
                }
            };
            if (e.second.type == SkEntity::Text)
                for (const auto &l : f.sketch.textLoops(e.first)) add(l);
            else add(f.sketch.polyline(e.first, mmPerPx() * 0.3));
            QPen pen(dimInk(this), e.second.construction ? 1.1 : 1.8);
            if (e.second.construction) pen.setStyle(Qt::DashLine);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        }
    }
    auto edge = [&](int i, const QColor &c, double w) {
        if (i < 0 || i >= int(m_model->edges().size())) return;
        QPolygonF g;
        for (const QVector3D &q : m_model->edges()[size_t(i)].pts) g << toScreen({q.x(), q.y(), q.z()});
        p.setPen(QPen(c, w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(g);
    };
    for (const Sel &s : selection)
        if (!s.face) edge(m_model->edgeIndex(s.ref), accent(), 3.6);
    edge(m_hEdge, accent().lighter(125), 3.6);
    for (const Vec3 &m : m_marks) {
        const QPointF c = toScreen(m);
        p.setPen(QPen(accent(), 2));
        p.setBrush(Qt::white);
        p.drawEllipse(c, 4, 4);
        p.drawLine(c - QPointF(9, 0), c + QPointF(9, 0));
        p.drawLine(c - QPointF(0, 9), c + QPointF(0, 9));
    }
    paintPlanes(p);
    if (m_arrow) {
        const QColor c = currentTheme().ribbon.accent;
        const QPointF a = toScreen(m_arrowO), b = toScreen(m_arrowO + m_arrowD * m_arrowL);
        QPointF u = b - a;
        if (len(u) < 1) u = toScreen(m_arrowO + m_arrowD * 100) - a;
        if (len(u) > 0.5) {
            const QPointF tip = b + unit(u) * 26;
            p.setPen(QPen(c, 5, Qt::SolidLine, Qt::FlatCap));
            p.drawLine(a, b + unit(u) * 8);
            arrowHead(p, tip, u, c, 24);
            p.setPen(QPen(c, 2.4));
            p.setBrush(Qt::white);
            p.drawEllipse(a, 5.5, 5.5);
            if (!m_arrowT.isEmpty()) pill(p, tip + QPointF(34, 6), m_arrowT, accent(), c, kInk, 15);
        }
    }
}
