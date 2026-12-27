#pragma once
// Modelleme bölümünün 3B ekranı: katıda yüzey / kenar / bölge seçimi ve çizim düzleminde serbest çizim araçları.
#include "SolidModel.h"
#include "Viewer.h"

#include <QVector>
#include <functional>
#include <set>

class QLineEdit;

class ModelView : public Viewer {
    Q_OBJECT
public:
    enum Tool {
        Select, Line, Arc, Circle, Rect, Polygon, Slot, Spline, Text, Trim, Extend, Fillet, Chamfer, Offset, Mirror, Pattern, Move,
        Dim, Tangent, Concentric, Perp, Parallel, Equal, Horizontal, Vertical, Symmetric, Coincident, Midpoint, Fix, Construction, Project,
        ToolCount
    };
    struct Options {
        bool snapPoint = true, snapDir = true, snapGrid = false, badges = true;
        bool rectCenter = false;
        int sides = 6;
        double fillet = 5, chamfer = 2, offset = 5;
        QString text = QStringLiteral("FurCam");
        double textH = 10, textA = 0;
        // Çoğalt
        bool round = false;
        int nx = 2, ny = 1, n = 4;
        double dx = 20, dy = 20, angle = 360;
        // Taşı
        double mx = 0, my = 0, rot = 0, scale = 100;
    };

    explicit ModelView(QWidget *parent = nullptr);

    void setModel(SolidModel *m);
    void refreshModel();                 // model yeniden kurulunca
    const Mesh &shownMesh() const { return m_mesh; }
    void fitModel();
    void setCovered(int px) { m_covered = px; }   // sağdaki pencerenin kapladığı en: sığdırırken hesaba katılır

    // ---- Katı ----
    enum Pick { PickAny, PickFaces, PickEdges, PickRegions, PickNone };
    void setPick(Pick p);
    Pick pickMode() const { return m_pick; }
    struct Sel {
        bool face = true;
        ModelRef ref;
        bool operator==(const Sel &o) const { return face == o.face && ref == o.ref; }
    };
    std::vector<Sel> selection;          // değişince update() ve refreshColors()
    void refreshColors();
    void setCheck(Mesh m);               // çıkma kontrolünün boyalı ağı (boş: kapalı); refreshModel() ile görünür
    void setAccentFeature(int id);       // bu adımın yüzeyleri turuncu
    void setRegions(int sketchId, std::vector<SketchRegion> regions, std::vector<char> on);
    void setArrow(bool on, const Vec3 &o = {}, const Vec3 &dir = {}, double len = 0, const QString &text = QString());
    void setMarks(std::vector<Vec3> pts) { m_marks = std::move(pts); update(); }  // delik yerleri
    std::set<int> shownSketches;         // katı ekranında çizgileri görünen çizimler
    int planeSel = -1;                   // ağaçta seçili ana düzlem: 0 üst, 1 ön, 2 yan
    int planesShown = 0;                 // gösterilen ana düzlemler (bit)
    // Düzlem adımları ve helis eğrileri; planePicked bunlarda 100 + adım numarası verir
    struct RefShape {
        int id = 0;
        QString name;
        bool plane = true, on = true;    // on: adımı gizli değil
        Frame f;
        std::vector<QVector3D> pts;
    };
    std::vector<RefShape> refShapes;
    int refSel = 0;                      // seçili ya da düzenlenen düzlem / helis adımı
    void setDisplay(int style);          // 0 kenarlı gölgeli, 1 gölgeli, 2 tel kafes
    int display() const { return m_display; }
    void cut(int axis, double pos, bool flip);   // kesit; axis 0 kapatır
    void remember();                     // önceki görünüş için kamerayı sakla
    bool previousView();
    void setZoomArea(bool on);
    void lookAt(const Frame &f);         // düzleme dik bak

    // ---- Çizim ----
    void beginSketch(int featureId);
    void endSketch();
    int sketchId() const { return m_sketch; }
    Sketch *sketch() const;
    const Frame &frame() const { return m_frame; }
    void setTool(Tool t);
    Tool tool() const { return m_tool; }
    Options opt;
    void optionsChanged();               // panelden değer değişti: ön izleme yenilenir
    bool applyPanelTool();               // Çoğalt / Taşı: Uygula
    void sketchReset();                  // geri al vb. sonrası: seçim ve bölgeler yenilenir
    std::set<int> selPts, selEnts, selCons;
    int regionCount() const { return int(m_skRegions.size()); }
    int openEnds() const { return int(m_open.size()); }
    double smallestInner() const;        // en küçük iç köşe yarıçapı (0 = keskin köşe yok sayılır, -1 = yok)
    void deleteSelection();
    // Test / tanıtım: çizim koordinatında tıklama ve fare
    void simMove(QPointF q);
    void simClick(QPointF q, bool ctrl = false);
    void simKeys(const QString &t);      // rakamlar; \n Enter, \t Tab, \x1b Esc
    QPointF screenOf(QPointF sketchPt) const { return toScreen(m_frame.at(sketchPt)); }
    void editDimension(int id);
    bool isEditingValue() const;

signals:
    void picked(int face, int edge, QVector3D point, bool add);
    void regionClicked(int index);
    void arrowDragged(double len);
    void arrowReleased();
    void doubleClicked(int face);
    void sketchChanged(const QString &what);   // geri al adımı
    void sketchMoving();                       // sürüklerken (kaydedilmez)
    void toolChanged();
    void statusChanged();                      // X Y / yönerge
    void selectionChanged();
    void message(const QString &text);
    void textEditRequested(int ent);
    void rightClicked(QPoint global);
    void planePicked(int plane);
    void cameraMoving();
    void shortcutBox();                        // S: fare yanında komut kutusu

public:
    QString prompt() const;
    QPointF cursor() const { return m_cur.q; }

protected:
    void paintGL() override;
    void resizeGL(int w, int h) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    bool event(QEvent *e) override;
    void leaveEvent(QEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;

private:
    struct Snap {
        QPointF q;
        int point = -1, ent = -1;
        enum Kind { Free, End, Center, Mid, On, Quad, Foot, TanPt, Cross, Grid } kind = Free;
        char dir = 0;            // H / V: önceki noktaya göre
        int tangent = -1, perp = -1;   // çizginin başındaki eğriye teğet / dik
        std::vector<QPointF> guide;    // yardımcı çizgi (iki nokta)
        int ent2 = -1;           // kesişme
    };
    struct Field {
        QString label, unit, typed;
        double value = 0;
    };
    // --- dönüşümler ---
    QPointF toScreen(const Vec3 &p) const;
    void ray(QPointF s, Vec3 &o, Vec3 &d) const;
    bool toPlane(QPointF s, const Frame &f, QPointF &q) const;
    double mmPerPx() const;
    // --- katı ---
    int rayFace(QPointF s, Vec3 *hit = nullptr) const;
    int nearEdge(QPointF s) const;
    int regionAt(QPointF s) const;
    void hoverSolid(QPointF s);
    void paintSolid(QPainter &p);
    void paintPlanes(QPainter &p);
    void paintTriad(QPainter &p);
    QPolygonF planeShape(int i) const;
    bool planeOn(int i) const;
    int planeCode(int i) const { return i < 3 ? i : 100 + refShapes[size_t(i - 3)].id; }
    int planeAt(QPointF s) const;
    void closeEditor(bool take, bool focus = true);
    QWidget *m_editBox = nullptr;
    int m_hPlane = -1, m_display = 0;
    struct Cam { QQuaternion rot; float scale; QVector3D target; };
    std::vector<Cam> m_cams;
    QElapsedTimer m_wheelAt;
    bool m_zoomArea = false, m_zoomDrag = false;
    // --- çizim ---
    Snap snapAt(QPointF s) const;
    void applyTyped(Snap &c) const;
    void refreshFields();
    double fieldValue(int i, bool *typed = nullptr) const;
    int pointFor(Sketch &s, const Snap &c, bool cons) const;
    bool build(Sketch &s, const Snap &c, bool final, QString *why = nullptr, bool *more = nullptr) const;
    void click(const Snap &c, bool ctrl);
    void finishSpline(bool closed);
    void relationClick(const Snap &c);
    bool tryRelation();
    void dimClick(const Snap &c, QPointF s);
    bool dimFrom(QPointF label, SkConstraint &c) const;
    void placeDimension(const SkConstraint &c);
    void projectEdge(int edge);
    void commit(const QString &what);
    void cancelStep();
    void refreshSketch();
    void updatePreview();
    int entAt(QPointF s, bool axes) const;
    int pointAt(QPointF s) const;
    void paintSketch(QPainter &p);
    void paintDims(QPainter &p);
    void paintGrid();
    void drawEnt(QPainter &p, const Sketch &s, int id) const;
    void openEditor(int con, QRectF r);
    void step(QPointF pos);
    QPointF tidy(QPointF q) const;

    class TopLayer;
    void paintTop();
    TopLayer *m_top = nullptr;
    SolidModel *m_model = nullptr;
    Pick m_pick = PickAny;
    int m_accent = 0, m_covered = 0;
    int m_hFace = -1, m_hEdge = -1, m_hRegion = -1;
    int m_regionSketch = 0;
    std::vector<SketchRegion> m_regions;
    std::vector<char> m_regionOn;
    bool m_arrow = false, m_arrowDrag = false;
    Vec3 m_arrowO, m_arrowD;
    double m_arrowL = 0;
    QString m_arrowT;
    std::vector<Vec3> m_marks;
    std::vector<QVector3D> m_baseColors;
    Mesh m_check;

    int m_sketch = 0;
    Frame m_frame;
    Tool m_tool = Select;
    std::vector<Snap> m_clicks;
    Snap m_cur;
    bool m_hasCur = false;
    std::vector<Field> m_fields;
    int m_field = 0;
    std::vector<int> m_relP, m_relE;
    std::set<int> m_free;
    std::vector<QPointF> m_open;
    std::vector<SketchRegion> m_skRegions;
    Sketch m_preview;
    bool m_hasPreview = false;
    std::set<int> m_previewNew;
    std::vector<std::pair<int, QRectF>> m_labels, m_badges;
    int m_hEnt = -1, m_hPt = -1, m_hCon = -1;
    // sürükleme
    enum Drag { NoDrag, DragPoint, DragEnt, DragRadius, DragLabel, DragBox, DragPan } m_drag = NoDrag;
    int m_dragId = -1;
    QPointF m_dragFrom, m_boxA, m_boxB;
    bool m_moved = false, m_pressed = false;
    QLineEdit *m_editor = nullptr;
    int m_editCon = 0;
    bool m_selecting = false;            // Aynala / Çoğalt / Taşı: önce seçim
    double m_gridStep = 0;
    QPointF m_gridAt;
    double m_gridExt = 0;
    mutable QMatrix4x4 m_mvp;
    mutable QVector<float> m_mvpKey;
    const QMatrix4x4 &mvp() const;
};
