#pragma once
#include <QColor>
#include "Measure.h"
#include "Mesh.h"
#include "Snap.h"

#include <QMatrix4x4>
#include <QVector4D>
#include <QQuaternion>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QImage>
#include <QOpenGLWidget>
#include <QPoint>
#include <QElapsedTimer>
#include <QTimer>
#include <functional>
#include <memory>
#include <vector>

// 3D görüntüleyici: model (gölgeli), ham parça (tel kafes) ve G54 eksenleri.
// Fare: sol tuş döndür, orta/sağ tuş kaydır, tekerlek yakınlaştır.
class QAction;
class QMenu;
class QPainter;

// Yüzey yönlerini (vnormals) hesaplar: arası 30 dereceden az dönen yüzler yumuşak birleşir, silindir köşeli görünmez
void smoothNormals(Mesh &m);

class Viewer : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT
public:
    enum class View { Iso, Top, Front, Right };

    // Takım yolu ve 2D çizim gibi ek çizgiler (renkli doğru parçaları)
    struct Segment {
        QVector3D a, b, color;
        int width = 1;  // ekranda piksel; yakınlaşınca kalınlaşmaz
    };

    explicit Viewer(QWidget *parent = nullptr);
    ~Viewer() override;

    void setMesh(const Mesh &mesh, bool colorEdges = false);  // colorEdges: üçgen renkli sahnede de keskin kenarlar çizilir
    void setStock(const Bounds &stock);
    void setOrigin(const QVector3D &origin);
    void setStockVisible(bool v);
    // Kütük silindir mi (ekseni Z, kütük kutusunun içine oturur)
    void setStockCylinder(bool cyl, double innerDia = 0);
    // Gerçek kütük: kutu yerine ağın keskin kenarları çizilir (boş: kutu / silindir)
    void setStockBody(std::shared_ptr<const Mesh> body);
    // Tablada aynı parçadan birden çok: model ve kütük bu kaymalarla yeniden çizilir (tezgah görünümünde çizilmez)
    void setCopies(std::vector<QVector3D> offsets);
    // Modeli göster / gizle (Katmanlar)
    void setMeshVisible(bool v);
    // Kesit görünümü: axis 0 kapalı, 1 X, 2 Y, 3 Z; pos düzlemin konumu (model), flip: diğer yarı gizlenir
    void setSection(int axis, double pos, bool flip = false);
    // Sıfır eksenlerini göster / gizle (Katmanlar)
    void setAxesVisible(bool v);
    void setOverlay(std::vector<Segment> segs);
    // Arka plan geçişi (tema): üst ve alt renk.
    void setBackground(const QColor &top, const QColor &bottom);
    bool lightBackground() const { return m_bgBottom.lightnessF() > 0.45f; }
    // Simülasyon için hareketli takım + tutucu modeli (uç noktası orijinde). Boş ağ = gizle.
    void setToolMesh(const Mesh &mesh);
    void setToolPosition(const QVector3D &tip);
    // Takım ağına uygulanan yerel dönüşüm (ör. iş mili dönüşü), konumdan önce
    void setToolTransform(const QMatrix4x4 &m);
    // Tezgah parçaları: her biri ayrı ağ ve dönüşüm (tabla, kızak, kolon, kafa / ayna, taret ...). Boş liste = yok
    void setParts(std::vector<Mesh> parts);
    void setPartMesh(int i, const Mesh &mesh);
    void setPartTransform(int i, const QMatrix4x4 &m);
    void setPartVisible(int i, bool v);
    // Kamera tezgahın arkasına / altına geçince bu parça yavaşça kaybolur, içerisi görünür kalır
    void setPartHide(int i, bool fromBack, bool fromBelow, bool fromLeft = false);
    void setPartLiquid(int i, bool on);  // açık: yarı saydam çizilir, gölge düşürmez
    void setPartOwn(int i) { m_parts[size_t(i)]->own = true; }  // tezgah gövdesi: cam parça görünümünde de kendi boyası
    void setPartGlass(int i, float glass);  // 0 dolu, 1 görünmez: iki yüzü de saydam çizilir, gölge düşürmez
    struct Real { int kind = 0; QVector3D envMin, envMax, stockMin, stockMax; float stockR = 0; };
    void setReal(const Real &r) { m_real = r; update(); }  // malzeme: 1 freze kütüğü, 2 torna parçası, 4 tel parçası, 0 düz model
    const Real &real() const { return m_real; }
    static bool realOn();                           // ayar "view/real"
    static QAction *makeRealAction(QMenu *menu);  // ayar menüsü: gerçekçi görünümü aç / kapat
    void setMeshGlass(float glass);         // model cam gibi: içindeki çizgi ve parçalar görünür
    void setPartShadow(int i, bool on);  // kapalı: gölge düşürmez (kabin duvarları)
    int partCount() const { return int(m_parts.size()); }
    const Mesh &partMesh(int i) const { return m_parts[size_t(i)]->mesh; }
    const QMatrix4x4 &partTransform(int i) const { return m_parts[size_t(i)]->xf; }
    bool partShown(int i) const { return m_parts[size_t(i)]->visible; }
    // Resimli yüzler (tezgah etiketi, kumanda ekranı, tuş takımı): ortası orijinde, +Z'ye bakar. setParts hepsini siler
    struct Face {
        QMatrix4x4 xf;
        float w = 0, h = 0;
        QImage image;       // RGBA8888_Premultiplied
        bool glow = false;  // ışıktan etkilenmez
        bool visible = true;
    };
    void setFaces(std::vector<Face> faces);
    void setFaceImage(int i, const QImage &image);
    void setFacePlace(int i, const QMatrix4x4 &xf, bool visible);
    // Tezgahın sabit duran yeri: değişince kamera da kayar, tezgah ekranda durur, tabla yürür
    void setAnchor(const QVector3D &p);
    void clearAnchor() { m_anchored = false; }
    // Kamerayı yerleştirir. dir: bakılan yerden göze doğru yön, scale: görünen yarı yükseklik (mm)
    void setCamera(const QVector3D &target, const QVector3D &dir, float scale);
    // Fare ışını önce buna sorulur; true dönerse döndürme ve seçme yapılmaz
    enum class Press { Down, Up, Hover };
    using PressHook = std::function<bool(Press, const QVector3D &origin, const QVector3D &dir)>;
    void setPressHook(PressHook h) { m_pressHook = std::move(h); }
    // Ağı değiştirir ama kamera sınırlarını korur (oynatma sırasında)
    void replaceMesh(const Mesh &mesh);
    static constexpr QVector3D kMeshColor{0.75f, 0.775f, 0.80f};
    void setFaceColors(std::vector<QVector3D> colors);  // üçgen başına renk (yüzey seçimi); boş: modelin kendi rengi
    // Ekran noktasındaki en yakın üçgen
    bool pick(const QPoint &screen, QVector3D &hit, int *triangle = nullptr) const;
    int pickedTriangle() const { return m_pickedTri; }  // son pointPicked'in üçgeni
    // Nesne yakalama: fare yakın bir yakalama noktasına gelince işaret gösterilir, tıklama o noktayı verir
    void setSnapPoints(std::vector<SnapPoint> pts);
    void setSnapEnabled(bool on);
    bool snapEnabled() const { return m_snapOn; }
    // Model yoksa (yalnız çizim) tıklama bu Z düzleminde bir nokta verir
    void setPickPlane(bool on, double z = 0);
    // Açıkken tıklama model yerine bakış ışınını verir (takım yolu seçme)
    void setRayPick(bool on) { m_rayPick = on; }
    // Görünümün üstünde gösterilen yönerge (boş = yok)
    void setHint(const QString &text);
    // Torna görünümü: açık arka plan, G54 eksenleri yok; sol altta X / Z eksen işareti,
    // sıfır noktasında torna eksenleri (dünya X = torna Z, dünya Z = torna X)
    void setLatheMode(bool on);
    // Parçalar varken de paralel bakış (ölçü doğru görünür); kapalı: perspektif
    void setParallel(bool on);
    // Tekerlek ekranın ortasına değil fareye yakınlaşır
    void setZoomToCursor(bool on) { m_zoomCursor = on; }
    void shiftTarget(const QVector3D &d) { m_target += d; update(); }  // kamera sahnedeki bir gövdeyle birlikte yürür
    void lookAt(const QVector3D &target, float scale = 0);  // scale: görünen yarı yükseklik (mm), 0 aynı kalır
    float viewScale() const { return m_scale; }
    // Modelin üstünde yuvarlak etiketler (kontur numarası)
    struct Label {
        QVector3D at;
        QString text;
        bool active = false;
    };
    void setLabels(std::vector<Label> labels);
    void setActiveLabel(const QString &text);
    void setLabelsShown(bool on) { m_labelsShown = on; update(); }
    // Sığdır / görünüm düğmeleri bu kutuyu sığdırır (geçersiz kutu: tüm sahne)
    void setFitBox(const Bounds &b) { m_fitBox = b; }
    bool latheMode() const { return m_lathe; }
    QMatrix4x4 currentView() const { return viewMatrix(); }
    std::pair<QVector3D, QVector3D> rayAt(const QPointF &screen) const;
    QPointF screenAt(const QVector3D &p) const;  // noktanın ekrandaki yeri
    void orbit(float dx, float dy);  // fare sürüklemesi kadar serbest dönüş (piksel)
    // Kamerayı korur, yalnız ağı değiştirir (setMesh görünümü değiştirmez; ilk açılışta fitAll çağrılmalı)
    // Tanıtım / test: farenin bu model noktasının üstünde durduğunu varsay (yakalama işareti)
    void hoverAt(const QVector3D &p);
    bool hoverSnap(SnapPoint &out) const { out = m_hover; return m_hoverValid; }

    // Ölçme aracı: açıkken tıklamalar ölçer, seçim ve başka tıklama işleri durur. Esc / sağ tık temizler, boşken kapatır
    void setMeasure(bool on);
    bool measuring() const { return m_measure; }
    void measureAt(const QVector3D &o, const QVector3D &d);  // bakış ışını (tıklama ve sınama)
    measure::Result measured() const;

signals:
    void measureChanged(bool on);
    // Sol tuşla tıklama (sürüklemeden): modelin tıklanan noktası. additive: Ctrl basılı (seçime ekle)
    void pointPicked(QVector3D point, bool additive);
    // Boş alana tıklandı
    void emptyPicked(bool additive);
    void rayPicked(QVector3D origin, QVector3D dir, double mmPerPixel, bool additive);

public slots:
    void setView(Viewer::View v);
    void fitAll();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void keyPressEvent(QKeyEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;

protected:  // modelleme görünümü (ModelView) kamerayı ve seçimi kullanır
    struct LineVertex {
        QVector3D pos;
        QVector3D color;
    };

    void uploadMesh();
    int uploadTo(const Mesh &mesh, QOpenGLVertexArrayObject &vao, QOpenGLBuffer &vbo);
    void rebuildLines();
    QMatrix4x4 viewMatrix() const;
    QMatrix4x4 projMatrix() const;
    float eyeDistance() const;
    Bounds sceneBounds() const;

    Mesh m_mesh;
    std::vector<SnapPoint> m_snaps;
    bool m_snapOn = true;
    bool m_hoverValid = false;
    SnapPoint m_hover;
    bool m_planeOn = false;
    bool m_rayPick = false;
    bool m_measure = false;
    measure::Finder m_finder;
    std::vector<measure::Element> m_picks;  // en çok iki
    QWidget *m_measureLayer = nullptr;
    void paintMeasure(QPainter &p);
    void addMeasure(const measure::Element &e);
    friend class MeasureLayer;
    double m_planeZ = 0;
    QString m_hint;
    void updateHover(const QPoint &p);
    Mesh m_toolMesh;
    QVector3D m_toolPos;
    QMatrix4x4 m_toolXf;
    struct Part {
        Mesh mesh;
        QMatrix4x4 xf;
        bool visible = true;
        bool shadow = true, hideBack = false, hideBelow = false, hideLeft = false, liquid = false;
        bool own = false;  // hep kendi renk ve malzemesiyle
        float glass = 0;
        bool dirty = true;
        int count = 0;
        QOpenGLVertexArrayObject vao;
        QOpenGLBuffer vbo{QOpenGLBuffer::VertexBuffer};
        ~Part() { vbo.destroy(); vao.destroy(); }
    };
    std::vector<std::unique_ptr<Part>> m_parts;
    struct FaceTex {
        Face face;
        GLuint tex = 0;
        QSize size;
        bool dirty = true;
    };
    std::vector<FaceTex> m_faces;
    std::vector<GLuint> m_deadTex;
    std::unique_ptr<QOpenGLShaderProgram> m_faceProg;
    void paintFaces(const QMatrix4x4 &mvp, const QMatrix4x4 &view);
    PressHook m_pressHook;
    bool m_hooked = false, m_hand = false, m_anchored = false;
    QVector3D m_anchor;
    bool m_toolDirty = false;
    int m_toolVertexCount = 0;
    QOpenGLVertexArrayObject m_toolVao;
    QOpenGLBuffer m_toolVbo{QOpenGLBuffer::VertexBuffer};
    std::vector<Segment> m_overlay;
    Bounds m_stock;
    QVector3D m_origin;
    bool m_stockVisible = true;
    bool m_stockCyl = false;
    std::shared_ptr<const Mesh> m_stockBody;
    std::vector<QVector3D> m_copies;
    std::vector<QVector3D> m_stockEdges;
    float m_stockInnerD = 0;
    bool m_meshVisible = true;
    int m_clipAxis = 0;
    double m_clipPos = 0;
    bool m_clipFlip = false;
    bool m_axesVisible = true;
    bool m_lathe = false;
    QColor m_bgTop{0xEEF2F5}, m_bgBottom{0xC6D2DB};
    void paintBackground();
    // Gölge haritası, zemin gölgesi ve parçanın keskin kenar çizgileri
    void initShadow();
    bool paintShadow();
    void paintFloor(const QMatrix4x4 &mvp);
    void paintEdges(const QMatrix4x4 &mvp);
    QVector4D clipPlane() const;
    std::unique_ptr<QOpenGLShaderProgram> m_depthProg, m_floorProg;
    QOpenGLVertexArrayObject m_edgeVao, m_floorVao;
    QOpenGLBuffer m_edgeVbo{QOpenGLBuffer::VertexBuffer}, m_floorVbo{QOpenGLBuffer::VertexBuffer};
    bool m_noEdges = false;  // Modelleme: "Kenar çizgisiz"
    std::vector<QVector3D> m_edges;
    bool m_edgesDirty = false;
    bool m_shadowOk = false;
    GLuint m_shadowFbo = 0, m_shadowTex = 0;
    QMatrix4x4 m_shadowXf;
    QVector3D m_lightDir{-0.36f, -0.26f, 0.9f};
    Bounds m_fitBox;
    float m_glass = 0;
    Real m_real;
    std::unique_ptr<QOpenGLShaderProgram> m_realProg, m_aoProg;
    GLuint m_aoFbo = 0, m_aoTex = 0, m_zFbo = 0, m_zTex = 0;
    int m_aoW = 0, m_aoH = 0;
    QOpenGLVertexArrayObject m_quadVao;
    void paintAo(const QMatrix4x4 &mvp, const QMatrix4x4 &view);
    void paintScene();
    GLuint m_mapC = 0, m_mapN = 0, m_envTex = 0, m_rawSampler = 0;
    bool m_realReady = false, m_texOk = false;  // yüklenebildi / kullanılıyor
    bool m_quick = false;
    QElapsedTimer m_sincePaint;
    QTimer m_settle;
    bool loadMaterials();
    float m_shadowSoft = 1;
    int partKind() const { return m_parts.empty() && m_real.kind < 3 ? 3 : m_real.kind ? m_real.kind : 3; }
    bool m_parallel = false, m_zoomCursor = false;
    std::vector<Label> m_labels;
    QWidget *m_labelLayer = nullptr;
    bool m_labelsShown = true;
    friend class LabelLayer;
    QWidget *m_triad = nullptr;
    bool m_meshDirty = false;
    bool m_linesDirty = true;

    // Kamera (ortografik)
    static QQuaternion lookFrom(float yaw, float pitch);
    QQuaternion m_rot = lookFrom(-45, 35);  // dünya -> kamera dönüşü
    float m_scale = 150.0f;  // Görünen yarı yükseklik (mm)
    QVector3D m_target{0, 0, 0};
    QPoint m_lastPos;
    QPoint m_pressPos;
    int m_pickedTri = -1;
    bool m_dragged = false;

    std::unique_ptr<QOpenGLShaderProgram> m_meshProg;
    std::unique_ptr<QOpenGLShaderProgram> m_lineProg;
    QOpenGLVertexArrayObject m_meshVao, m_lineVao, m_bgVao;
    QOpenGLBuffer m_meshVbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer m_lineVbo{QOpenGLBuffer::VertexBuffer}, m_bgVbo{QOpenGLBuffer::VertexBuffer};
    int m_meshVertexCount = 0;
    int m_lineVertexCount = 0;
    std::vector<std::pair<int, int>> m_boldRuns;  // çizgi arabelleğinde 2, 3 ... piksel kalınların yeri (başlangıç, sayı)
};
