#pragma once
#include <QColor>
// Torna modu ekranı: solda Parça / İşlemler / Takımlar, ortada 2D torna görünümü ve simülasyon,
// sağda NC kod (Fanuc 0i-TF Plus, SMEC SL 2500M).
#include "Lathe.h"
#include "LatheMilled.h"
#include "LatheFeatures.h"
#include "LatheStrategy.h"
#include "OpMemoryDialogs.h"
#include "OpMemoryLathe.h"
#include "SetupSheet.h"
#include "CostDialog.h"
#include "ToolLife.h"

#include <QJsonObject>
#include <QWidget>

#include <algorithm>
#include <map>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPlainTextEdit;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTimer;
class QToolButton;
class QTreeWidget;
class QCheckBox;
class QLineEdit;
class QStackedWidget;
class QRadioButton;
class Viewer;

// 2D torna görünümü: kesit (üst yarı + aynası), kütük, ayna, takım yolları, simülasyon
class LatheView : public QWidget {
    Q_OBJECT
public:
    explicit LatheView(QWidget *parent = nullptr);
    void setJob(const lathe::Job *job);
    void setSelectedOp(int i) { m_sel = i; update(); }
    // Kalan malzeme kesiti (nullptr: yok). bothSides: iki yarı da verilmiş (C ekseni freze: kesit simetrik değil)
    void setRemaining(const lathe::Region *r, bool bothSides = false) { m_remaining = r; m_bothSides = bothSides; update(); }
    void setPartShift(double dz) { m_shift = dz; update(); }  // Çubuk çekilince parça ve yollar aynadan bu kadar uzakta
    void setTool(const lathe::Tool *t, double z, double r, double c = 0);  // t = nullptr: gizle
    void setPathLimit(int op, int move) { m_limOp = op; m_limMove = move; update(); }
    void setShowAllPaths(bool on) { m_allPaths = on; update(); }
    void setSimPaths(bool on) { m_simPaths = on; update(); }  // simülasyonda takım yolu çizgileri
    // Seçili unsurun (z, r) yolu vurgulanır (boş: yok)
    void setHighlight(const lathe::Poly &p) { m_hl = p; update(); }
    void setBackground(const QColor &top, const QColor &bottom) { m_top = top; m_bottom = bottom; update(); }
    void fit();

protected:
    void paintEvent(QPaintEvent *) override;
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *) override { fit(); }
    void resizeEvent(QResizeEvent *) override;

private:
    QColor m_top, m_bottom;  // arka plan
    QPointF toScreen(double z, double r) const { return QPointF(m_ox + z * m_s, m_oy - r * m_s); }
    QPointF toWorld(const QPointF &p) const { return QPointF((p.x() - m_ox) / m_s, (m_oy - p.y()) / m_s); }
    const lathe::Job *m_job = nullptr;
    const lathe::Region *m_remaining = nullptr;
    bool m_bothSides = false;
    double m_shift = 0;
    const lathe::Tool *m_tool = nullptr;  // m_toolCopy ya da yok: iş değişince takım listesi yeniden kurulabilir
    lathe::Tool m_toolCopy;
    double m_tz = 0, m_tr = 0, m_tc = 0;
    int m_sel = -1, m_limOp = -1, m_limMove = -1;
    bool m_simPaths = true;
    bool m_allPaths = true;
    double m_s = 4, m_ox = 0, m_oy = 0;
    bool m_fitted = false;
    QPoint m_drag;
    bool m_dragging = false;
    QPointF m_mouse;
    lathe::Poly m_hl;
};

class LatheWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit LatheWorkspace(QWidget *parent = nullptr);

    lathe::Job &job() { return m_job; }
    // Profil kaynağı
    bool useModel(const Mesh &mesh);          // 3D model (STEP / STL)
    bool openDrawing(const QString &path);    // DXF / DWG
    bool useDrawing(const Drawing2D &d, const QString &name);
    bool specialDemo(int kind, double frac);  // 1 tırtıl, 2 poligon, 3 kama kanalı
    QStringList specialSelfTest();            // boş: sorun yok
    void loadTestPart();                      // örnek mil
    void addOperation(lathe::OpKind k, bool showDialog = true);
    void editOperation(int i);
    void editTools();
    // Freze İşlem düzeni: önce takım seçilir, eklenen işlemler o takımın altına gelir (0 = otomatik)
    int activeTool() const { return m_activeTool; }
    void setActiveTool(int station);
    void addFromLibrary();                    // takım deposundan seç, Takım No / Ofset ver, tarete ekle
    void computeAll();
    void generateNc();
    bool saveNc(const QString &path = QString());
    void startSimulation();
    QStringList stageTest();  // sınama: kumanda tuşlarına fareyle basar
    void postSettingsDialog();
    void trialDialog();  // tezgah deneme programları
    // Şablonlar, saklanan kesme değerleri, tezgah başı kağıdı (LatheExtras.cpp)
    void rememberCut(int index);
    void cutListDialog();
    class QMenu *makeTemplateMenu(QWidget *parent);
    void saveTemplateDialog();
    void applyTemplateDialog(const QString &name);
    TemplateApplyDialog::Preview templatePreview(const QJsonObject &tpl) const;
    int applyTemplate(const QJsonObject &tpl, const std::vector<int> &rows, const std::map<int, int> &numbers, bool recalc);
    sheet::Sheet buildSheet() const;
    void setupSheetDialog(const QString &projectPath);
    // Takım ömrü, maliyet, NC karşılaştırma
    std::vector<toollife::Use> toolUses(QString *note = nullptr) const;
    cost::Job costJob(const QString &projectPath) const;
    void toolLifeDialog();
    void cycleDialog();  // tezgah hızları, ölçülen süre
    void applyCycleSettings();
    void costDialog(const QString &projectPath);
    void compareDialog();
    QString ncText() const;
    bool ncStale() const { return m_ncStale; }
    int selectedOp() const { return m_sel; }
    // İş, post ve çizim ayarları (projectState'in parçası)
    QJsonObject toJson() const;
    void setModelName(const QString &n) { m_modelName = n; }
    // .tcam proje dosyası: tüm durum (iş, post, çizim, unsur ayarları ve bulunanlar, NC, görünüm)
    QJsonObject projectState() const;
    // Kayıtlı durumu yükler. computed: kayıtlı takım yolları (sayı eşleşirse yeniden hesaplanmaz)
    void restoreProject(const QJsonObject &state, const Mesh *mesh, const std::vector<lathe::Operation> *computed);
    void newProject();                        // boş iş (taret ve post ayarları korunur)
    const Mesh &sourceMesh() const { return m_mesh; }
    QString partName() const { return m_job.source == 1 ? m_drawingName : m_modelName; }
    // Ekran görüntüsü / test: örnek işlemler ekleyip hesaplar, simülasyonu sona götürür
    void demo(double simFraction = 1.0);
    // Sol paneller (pencerede sekmeli yuvalar, FurCam Freze gibi): 0 Ayar, 1 İşlem, 2 Takımlar, 3 Unsurlar, 4 NC Kod
    enum Panel { PanelSetup, PanelOps, PanelTools, PanelFeatures, PanelNc, PanelCount };
    QWidget *panel(int i) const { return m_panels[std::clamp(i, 0, PanelCount - 1)]; }
    void showTab(int i);                      // paneli öne getirir (panelRequested)
    int currentPanel() const { return m_panel; }
    void setCurrentPanel(int i) { m_panel = i; }  // pencere: yuva öne gelince
    // 2D / 3D görünüm
    void set3D(bool on);
    bool is3D() const;
    // Unsur Bul: pencere (showDialog) ve bulunan unsurlar
    void findFeatures(bool showDialog = true);
    const std::vector<lathe::LatheFeature> &features() const { return m_features; }
    // Unsur İşle: unsurlardan kurallarla işlem listesi (LatheExtras.cpp). showDialog kapalıysa işaretli gelenler eklenir
    void autoProgram(bool showDialog = true);
    lathe::AutoPlan autoPlan(const lathe::AutoRules &rules) const;
    static lathe::AutoRules autoRules();      // saklanan kurallar
    int applyAutoPlan(const lathe::AutoPlan &plan, const std::vector<int> &rows, const std::map<int, int> &numbers, bool replace);
    void addOperationForFeature(int feature, lathe::OpKind k, bool showDialog = true);
    void selectFeature(int i);
    // Ayar paneli işlemleri
    void rotateModel(int axis, double deg);   // axis 0: torna X (radyal), 1: torna Z (iş mili)
    void movePart(double dz);                 // parçayı kütük içinde Z'de taşır (alın payı)
    void flipPart();                          // Parçayı Ters Çevir
    void pickRadialFace();                    // Radyal Eksene Paralel Yüzey: 3D'de yüzey seçtirir

    QWidget *opsHeader() const { return m_opsHeader; }  // İşlemler panelinin başlık çubuğu: ad ve toplam süre
    void setViewColors(const QColor &top, const QColor &bottom);
    void closeSimulation();
    int featureCount() const { return int(m_features.size()); }

    // Geri al / yinele: işlemler, takımlar, kütük, ayar ve post. Model / çizim açmak da geri alınır
    void undo();
    void redo();
    void clearUndo();
    // Pencerenin sakladığı STEP verisi de adımla birlikte gider gelir
    std::function<std::pair<QByteArray, QString>()> cadSource;
    std::function<void(const QByteArray &, const QString &)> setCadSource;
    void settleUndo();                        // bekleyen değişikliği hemen geçmişe yazar
    QString undoLabel() const { return m_undo.empty() ? QString() : m_undo.back().label; }
    QString redoLabel() const { return m_redo.empty() ? QString() : m_redo.back().label; }
    class NcCheckDialog *openNcCheck(const QString &file = QString());  // NC Kontrol: kodu oku, çiz, talaş kaldır
    struct NcCheckSetup ncCheckSetup() const;
    void selectOp(int i);
    void deleteSelected();

signals:
    void changed();
    void undoChanged();
    void message(const QString &text);
    void panelRequested(int panel);

private:
    std::vector<opmem::LatheRow> templatePlan(const QJsonObject &tpl) const;
    QWidget *buildPartTab();
    QWidget *buildOpsTab();
    QWidget *buildToolsTab();
    QWidget *buildNcPanel();
    void refreshProfile();
    void refreshOps();
    void refreshTools();
    void refreshInfo();
    void syncStockFromUi();
    void syncStockToUi();
    void stockFromProfile();
    void opsChanged();
    void moveOp(int dir);
    void deleteOp();
    void simSeek(int globalMove);
    void simTo(double frac);                  // kaydırıcıyla birlikte (0..1)
    void closeSim();
    void simUpdate();
    int simTotal() const;
    bool reextract();
    QWidget *buildSetupPanel();
    QWidget *buildFeaturesTab();
    void refreshFeatures();
    void viewsChanged(bool meshToo = false);   // 2D yeniden çiz, 3D görünür ise güncelle
    void rebuild3DMesh();
    void rebuild3DOverlay();
    void alignFaceAt(const QVector3D &worldPoint);
    void syncSetupToUi();

    lathe::Job m_job;
    lathe::PostSettings m_post;
    struct UndoState {
        lathe::Job job;
        lathe::PostSettings post;
        int sel = -1, activeTool = 0;
        QByteArray key;       // ayarların tamamı (JSON): değişti mi
        // Açılan model / çizim: adımlar arasında paylaşılır
        struct Source {
            Mesh mesh;
            Drawing2D drawing;
            QString modelName, drawingName;
            QByteArray cadData;
            QString cadSuffix;
            int rev = 0;
        };
        std::shared_ptr<const Source> source;
        lathe::LatheFeatureOptions featOpt;
        bool featuresFound = false;
        QString label;
    };
    UndoState undoState() const;
    int m_sourceRev = 1;      // model / çizim her değiştiğinde artar
    void applyUndo(const UndoState &s);
    std::vector<UndoState> m_undo, m_redo;
    UndoState m_base;         // son yerleşmiş durum
    QTimer *m_undoTimer = nullptr;
    qint64 m_undoAt = 0;      // son kaydın zamanı: art arda aynı ayar tek adım sayılır
    bool m_undoing = false;
    bool m_ncStale = false;   // iş, ekrandaki NC kodu üretildikten sonra değişti
    Mesh m_mesh;              // 3D kaynak (kopya)
    Drawing2D m_drawing;      // 2D kaynak
    QString m_modelName, m_drawingName;
    int m_sel = -1;
    int m_activeTool = 0;
    int insertIndexFor(int station) const;
    void applyActiveTool(lathe::Operation &op) const;
    // Programdaki takımlar: yalnız bu işe ait, T numarasını kullanıcı verir, .tcam ile saklanır
    std::map<int, QString> usedTools() const;  // işlemlerde kullanılan + seçili takım: T -> ad
    void putTool(const lathe::Tool &t);        // aynı T varsa yerine geçer
    int pickDepotTool(QWidget *parent);        // depodan programa alır; verilen T, vazgeçilirse 0
    void toolsUpdated(const std::vector<lathe::Tool> &before);
    void editProgramTool(int station);
    void changeProgramTool(int station, const lathe::Tool &t);  // T değiştiyse işlemler de yeni numarayı alır
    bool ensureToolFor(lathe::OpKind k, bool ask);
    void setOpTool(int index, int station);  // işlemi başka program takımına geçirir
    lathe::SimResult m_sim;
    bool m_simOn = false;

    LatheView *m_view = nullptr;
    QWidget *m_panels[PanelCount] = {};
    int m_panel = PanelSetup;
    QLabel *m_opsInfo = nullptr, *m_opsFoot = nullptr, *m_opsTime = nullptr;
    QWidget *m_opsHeader = nullptr;
    class ViewCard *m_card = nullptr;
    void updateCard();
    QTreeWidget *m_opsTree = nullptr, *m_toolsTree = nullptr;
    QLabel *m_partInfo = nullptr, *m_ncInfo = nullptr, *m_simTime = nullptr;
    QComboBox *m_axis = nullptr, *m_front = nullptr, *m_drawAxis = nullptr;
    QDoubleSpinBox *m_stD = nullptr, *m_stL = nullptr, *m_stFace = nullptr, *m_stBore = nullptr, *m_stGrip = nullptr;
    QPlainTextEdit *m_nc = nullptr;
    class TimeBar *m_simSlider = nullptr;
    class SimCard *m_simCard = nullptr;
    class NcPanel *m_ncPanel = nullptr;
    void simBuildParts();
    void setNcMarks();
    void onNcLine(int line);
    void clearNcLine();
    bool m_ncToolShown = false;
    QToolButton *m_playBtn = nullptr;
    QComboBox *m_simSpeed = nullptr;
    QTimer *m_simTimer = nullptr;
    bool m_block = false;
    // 3D
    Viewer *m_view3d = nullptr;
    QStackedWidget *m_viewStack = nullptr;
    QToolButton *m_b2d = nullptr, *m_b3d = nullptr;
    QWidget *m_view3dBar = nullptr;
    bool m_3dMeshDirty = true, m_3dFitted = false, m_pickFace = false;
    Mesh m_meshXf;            // döndürülmüş model (profil çıkarımı bundan)
    Mesh m_partWorld;         // 3D görünümde parça (dünya koordinatı)
    // Unsurlar
    lathe::LatheFeatureOptions m_featOpt;
    std::vector<lathe::LatheFeature> m_features;
    bool m_featuresFound = false;
    int m_selFeature = -1;
    QTreeWidget *m_featTree = nullptr;
    QLabel *m_featInfo = nullptr;
    // Ayar paneli
    QComboBox *m_material = nullptr;
    QRadioButton *m_datumPart = nullptr, *m_datumStock = nullptr, *m_datumFront = nullptr, *m_datumBack = nullptr;
    QDoubleSpinBox *m_moveStep = nullptr, *m_rotStep = nullptr;
    QLabel *m_setupModel = nullptr;
    // simülasyondaki takım (3D)
    const lathe::Tool *m_simTool = nullptr;  // m_simToolCopy ya da yok (m_job.tools değişince geçersiz kalmasın)
    lathe::Tool m_simToolCopy;
    double m_simZ = 0, m_simR = 0, m_simC = 0;
    int m_simOp = -1, m_simMove = -1;
    // Tezgah görünümü (SMEC SL 2500M: ayna, taret, Akko kalemleri) ve oynatma ara kaydı
    QToolButton *m_simMachineBtn = nullptr;
    QToolButton *m_simPathBtn = nullptr;
    std::shared_ptr<lathe::SimCache> m_simCache;
    // C ekseni frezenin kaldırdığı hacim ve çubuk çekme
    lathe::MilledStock m_milled;
    lathe::Region m_simRaw;                 // kalan malzeme, çubuk çekilmeden önceki konumda
    lathe::BarPullInfo m_pull;
    int m_pullAt = -1, m_pullStep = 0;      // çekmenin olduğu genel hareket no; oynatmada çekme karesi
    double m_simShift = 0;
    std::shared_ptr<const lathe::Region> m_pullRegion;  // kater kanaldayken kalan malzeme
    void simReset();
public:
    void showMachine(bool on);
    double showBarPull(int frame);  // simülasyonu çubuk çekmenin bu karesine getirir, çekilen boyu verir (sınama, resim)
    const lathe::MilledStock &milledStock() const { return m_milled; }
private:
    std::shared_ptr<struct LatheMachineHolder> m_machine3d;
    int m_machineStation = -2;
    bool m_machineShown = false;
    // SMEC gövdesi ve Fanuc kumanda (LatheStage.cpp)
    class MachineStage *m_stage = nullptr;
    class ModeBar *m_stageModes = nullptr;
    QToolButton *m_stageBtn[3] = {};
    class QCheckBox *m_stageDoor = nullptr;
    int m_stageView = 0;         // 0 çalışma alanı, 1 tüm tezgah, 2 kumanda
    int m_stageLine = -1;        // tek blok: başlanan satır
    double m_stepRest = 0;       // ilerleme düğmesinden kalan kesirli adım
    qint64 m_stageSynced = -1000;
    void buildStage();
    void setStageView(int v);
    void placeStage(double z, double r);
    void readStageProgram();
    int stageLine() const;       // o anki NC satırı; bilinmiyorsa -1
    double stageFraction() const;
    QVector3D stagePoint() const;
    void syncStage(bool force);
    void stagePlaying(bool on);
    double m_chuckSpin = 0, m_liveSpin = 0;
    bool machineView() const;
    double chuckDeg() const;
    void updateMachine3D();
    QStringList m_machineHits;
};
