#pragma once
#include "JobArchiveDialog.h"
#include "PostTemplate.h"
#include "FeatureMatch.h"
#include "NcSaveCheck.h"
#include <memory>
#include "Simulation.h"
#include "Features.h"
#include "StrategyRules.h"
#include "Geometry2D.h"
#include "Material.h"
#include "Mesh.h"
#include "CadImport.h"
#include "MillMachine.h"
#include "OpMemoryDialogs.h"
#include "SetupSheet.h"
#include "CostDialog.h"
#include "ToolLife.h"
#include "PartLayout.h"
#include "Operations.h"
#include "Stock.h"
#include "Tool.h"

#include <QMainWindow>
#include <atomic>
#include <functional>
#include <QVector3D>
#include <map>
#include <set>
#include <vector>

class Viewer;
class QDoubleSpinBox;
class QSpinBox;
class QComboBox;
class QLabel;
class QMenu;
class QToolBar;
class QCheckBox;
class QProgressDialog;
class QTreeWidget;
class QTreeWidgetItem;
class QDockWidget;
class QPlainTextEdit;
class QAbstractButton;
class Ribbon;
struct PhotoReliefSetup;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

    // Komut satırından veya testlerden model açmak için
    bool openModel(const QString &path);
    bool openDxf(const QString &path);
    bool openProject(const QString &path);   // .fcam (MainWindowProject.cpp)
    class NcCheckDialog *openNcCheck(const QString &file = QString());  // NC Kontrol: kodu oku, çiz, talaş kaldır
    std::function<struct NcMaterialResult(const nc::Program &, const std::function<bool(double)> &)> ncMaterial() const;
    // Kaydedilecek kodun parçaları: her bağlama ayrı, çoklu parçada yalnız ilk parça (MainWindowSave.cpp)
    std::vector<ncsave::Part> ncSaveSyntax(const QString &fullCode);  // yalnız satır denetimi
    std::vector<ncsave::Part> ncSaveParts(const QString &fullCode);
    // Modelin yeni hali: işlemler ve bağlamalar kalır (MainWindowRevise.cpp)
    bool reviseModel(const QString &path, bool ask = true);
    void reviseDialog();
    bool applyRevision(Mesh fresh, std::vector<cadimport::CadPoint> pts, const QByteArray &cadData, const QString &cadSuffix, bool ask);
    bool saveProjectTo(const QString &path);
    void openModeler(int demo = 0);              // Modelleme bölümünü aç; demo 1-3: tanıtım parçası
    class ProjectGuard *guard() const { return m_guard; }  // kaydedilmemiş iş uyarısı ve otomatik kayıt
    void loadTestPart(int index);
    // Fotoğraftan kabartma (MainWindowRelief.cpp). showDialog false: varsayılan ayarlarla, pencere açmadan
    bool openPhotoRelief(const QString &imagePath, bool showDialog);
    bool applyPhotoRelief(const PhotoReliefSetup &s);
    // Tanıtım: test parçasına kaba + bitirme işlemlerini ekleyip hesaplar (komut satırı --demo)
    void addDemoOperations();
    // Unsur tanıtımı (komut satırı --demo-features): cep seçilir, adaptif kaba + otomatik delik programı eklenir
    void addFeatureDemo();
    void faceDemo(bool guard);  // yüzey seçimi tanıtımı
    void simulateDemo(double fraction);
    void snapDemo();  // ekran görüntüsü: ilk deliğin merkezinde yakalama işareti  // ekran görüntüsü için: oynatmayı başlatıp konuma gider
    // Kendi kendine sınama (komut satırı --selftest): kullanıcı akışını (kaba işlem ekle, düzenle, otomatik delik) arayüzsüz çalıştırır; 0 = başarılı
    int selfTest();
    // Adımı seç (0 Dosya, 1 Parça, 2 Unsurlar, 3 İşleme, 4 Simülasyon, 5 NC Kod); ekran görüntüsü ve testler için
    void showRibbonPage(int page);

protected:
    void closeEvent(QCloseEvent *e) override;

public:
    void activateSetup(int i);
    // Parça axis etrafında (0 X, 1 Y) degrees döndürülüp yeni bağlama olarak eklenir. topDone / sidesDone: o yüzler bu bağlamada işlendi, pay kalmaz
    // Gerçek kütük (Stock::body)
    void loadStockBody();                        // STL / STEP dosyasından
    bool openStockBody(const QString &path);
    bool stockFromPrevious();                    // önceki bağlamanın simülasyonundan
    std::shared_ptr<const Mesh> simulateRemaining();  // etkin bağlamanın işlemlerinden sonra kalan (iptalde boş)
    bool stockBodyStale() const;                 // önceki bağlamanın yolları sonradan değişti
    void updateStockBodyUi();
    QLabel *m_bodyInfo = nullptr;
    class QPushButton *m_bodyFile = nullptr, *m_bodyPrev = nullptr, *m_bodyClear = nullptr;
    void addSetup(int axis, double degrees, int wcs, bool topDone, bool sidesDone, bool fromSim = false);
    void removeSetup(int i);
    void newSetupDialog();
    void fixtureDialog();
    void editPath(int index = -1);             // Yolu Düzelt (MainWindowExtras.cpp)
    void layoutDialog();                       // Çoklu parça
    class PathEditDialog *m_pathEdit = nullptr;  // açıkken yol bu pencereden çizilir
    int m_pathEditOp = -1;
    QAction *m_aMeasure = nullptr;
    class Updater *m_updater = nullptr;
    void showCopies();                         // öbür parçalar 3B görünümde
    double extraPartSeconds(bool all) const;   // ilk parçadan sonrakilerin kesme süresi (all: bütün bağlamalar)
    void setFixtureShown(bool on);  // simülasyonda mengeneli / mengenesiz görünüm (çarpışma da buna uyar)
    int setupCount() const { return int(m_setups.size()); }
    void setPartLayout(const PartLayout &l);
    void setupDemo();  // ekran görüntüsü
    void undercutDemo();
    void tabDemo(bool dialog);
    bool radialDemo();  // tutma köprülü kontur
    void backgroundDemo();
    void reviseDemo();
    void pathEditDemo(int pass);

private slots:
    void onOpen();
    void openModelAsk(const QString &path);  // işlem varken açılan model: yeni hali mi, başka parça mı?
    void onOpenProject();
    bool onSaveProject(bool saveAs);  // vazgeçilirse / yazılamazsa false
    void onImportDxf();
    void onPhotoRelief();
    void onStockChanged();
    void onToolLibrary();
    void onAddOperation(OpType type, int rotRough = 0);  // rotRough: döner kabada yol (1 = forma göre)
    void onEditOperation(int index);
    void onRecomputeAll();
    void onSaveGcode();
    void onTreeContextMenu(const QPoint &pos);
    void onTreeSelection();
    void onAbout();
    void onSimulate(bool uptoSelected);
    void runFullSimulation(bool uptoSelected);  // renkli sonuç + çarpışma raporu
    void onShowModel();
    void onPointPicked(QVector3D p, bool additive);
    void onStockOffsetEdited();
    void onFindFeatures();

private:
    void buildMenus();                          // Şeritli üst menü (MainWindowRibbon.cpp)
    void populateStrategyMenu(QMenu *menu, QToolBar *tb);
    void buildSetupPanel();                     // Sol paneller: Ayar, Unsurlar, İşlem, NC Kod
    QWidget *buildAyarWidget();                 // Ayar: oturum, sıfırlama, taşı, döndür, kütük, bileşenler
    void refreshComponents();
    void refreshFeatureTree();
    void showFeatureMenu(const QPoint &globalPos);
    void selectFeatureTypes(std::initializer_list<int> types);  // Feature::Type listesi
    void onFeatureTreeSelection();
    void onRibbonPage(int page);
    void buildModelPage();                       // Modelleme bölümünün şeridi
    void modelToPart();                          // biten modeli Parça adımına aktar
    bool modelActive() const;                    // Modelleme ekranı açık
    Viewer *activeView() const;
    void setActiveTool(int number);             // 0 = otomatik takım seçimi
    void pickToolFromStore();  // takım deposundan seç, T numarasını ver, etkin takım yap
    // --- Depo ve programdaki takımlar (MainWindowTools.cpp) ---
    void loadDepot();
    std::map<int, QString> usedTools() const;  // işlemlerde kullanılan + seçili takım: T -> ad
    int pickDepotTool(QWidget *parent, ToolCategory category);  // depodan programa alır; verilen T, vazgeçilirse 0
    void markToolChanges(const ToolLibrary &before);            // takımı değişen işlemler yeniden hesaplanır
    void editProgramTool(int number);
    void changeProgramTool(int number, Tool t);  // T değiştiyse işlemler de yeni numarayı alır
    ToolLibrary planningTools() const;           // programdaki takımlar + geçici numaralı depo
    // Planda kullanılan depo takımlarına T verip programa ekler. map: geçici numara -> T. Vazgeçilirse false
    bool assignToolNumbers(const ToolLibrary &planned, const std::vector<int> &numbers, bool ask, std::map<int, int> &map);
    // G kodu üretir (dosyaya yazmadan); işlem yoksa false
    void saveFromOp(int op);  // programı bu işlemden başlayarak kaydeder (takım kırıldı, iş yarıda kaldı)
    int m_startOp = -1;       // >= 0: kod etkin bağlamanın bu işleminden başlar
    bool generateGcode(QString &code, QStringList &warnings, const QString &programName, bool allSetups = true);
    void onGcodePreview();
    void onPostSettings();
    void onJobReport();
    // --- Şablonlar, saklanan kesme değerleri, tezgah başı kağıdı (MainWindowExtras.cpp) ---
    void rememberOpCut(int index);
    void cutListDialog();
    QMenu *makeTemplateMenu();
    void saveTemplateDialog();
    void applyTemplateDialog(const QString &name);
    TemplateApplyDialog::Preview templatePreview(const QJsonObject &tpl) const;
    // rows: şablondaki sıra, numbers: şablondaki T -> programdaki T. Eklenen işlem sayısı
    int applyTemplate(const QJsonObject &tpl, const std::vector<int> &rows, const std::map<int, int> &numbers, bool recalc);
    sheet::Sheet buildSheet();
    void setupSheetDialog();
    // Takım ömrü, maliyet, NC karşılaştırma
    std::vector<toollife::Use> toolUses(QString *note = nullptr) const;
    int partsPerCycle() const;                  // bir çevrimde tabladaki parça
    cost::Job costJob();
    void toolLifeDialog();
    void cycleDialog();         // tezgah hızları, ölçülen süre
    void applyCycleSettings();  // süre ayarını m_machine'e geçirir
    void costDialog();
    void compareDialog();
    void extrasSelfTest(int &failures);
    void reviseSelfTest(int &failures);         // modeli yenileme ve kaydetme kontrolü
    void onCheckResults();
    void applyTheme(int index);                 // Theme.h listesindeki tema; seçim kalıcı
    QMenu *makeThemeMenu();
    void syncOriginFromUi();
    void moveSetup(const QVector3D &d, bool part, bool stock, int fixture = -1);  // fixture: -1 kütükle birlikte
    void rotateSetup(int axis, double degrees, bool part, bool stock);
    bool moveFixture(const QVector3D &d);  // kütüğe göre; mengene yalnız çene boyunca ve yukarı aşağı kayar
    void turnFixture(double degrees);
    QString originDescription() const;
    void invalidateAfterTransform(const QMatrix4x4 &moved);  // moved: parçaya uygulanan dönüşüm
    void updateInfo();
    void refreshTree();
    void refreshOverlay();
    void recomputeFeatures();
    void updateSnaps();  // nesne yakalama noktaları (model / çizim / unsur değişince)
    void updateFeatureSelectionInTree();
    // Seçili unsurlar (yoksa boş): işlem sadece bunlarda çalışır
    std::vector<int> selectedFeatures() const;
    struct SideFace { double a = 0; std::vector<Feature> features; std::vector<int> holes; };
    std::vector<SideFace> sideHoles() const;
    strat::Plan radialPlan(const strat::RuleSet &rules, const ToolLibrary &tools) const;
    // index: işlemin listedeki yeri (op listede değilse eklenecek / değişecek yer; -1: sona). Artık kaba öncekilere bakar.
    bool computeOp(Operation &op, int index = -1);
    // Yüzey seçerek işleme (MainWindowFaces.cpp)
    void startFaceSelect(int op = -1);  // op: var olan işlemin yüzeyleri değişir
    void endFaceSelect();
    void toggleFace(int triangle, bool guard);
    void showFaceMarks();
    void applyFacesToOp();
    std::vector<int> markedFaces(char kind) const;  // 1 işlenecek, 2 korunacak
    void remapFaces(const Mesh &before, const Mesh &after, std::vector<Operation> &ops) const;
    void faceSelfTest(int &failures);
    // Arka planda hesap (MainWindowBackground.cpp)
    // Simülasyonda hassas bölge
    void simFineAt(const QVector3D &p);
    void simFineReset();
    void simFineOff();
    QToolButton *m_simFineBtn = nullptr;
    QComboBox *m_simFineSize = nullptr;
    bool m_simFineShown = false;
    QVector3D m_simFinePoint;
    static constexpr quint64 kFailedJob = ~quint64(0);
    bool backgroundOn() const;
    void computeIndex(size_t index);  // m_ops[index]: arka planda, sınamada hemen
    void queueCompute(size_t index);
    void pumpBackground();
    void backgroundTick();
    void finishJob();
    void cancelBackground();
    bool finishBackground();  // sıradakiler bitene kadar bekler (simülasyon, NC kodu); iptalde false
    void stopBackground();
    int jobIndex(quint64 id) const;
    quint64 runningJob() const;
    QByteArray jobKey(const Operation &op) const;
    void settleJobs(std::vector<Operation> &ops) const;
    void addPreDrill(const Operation &op);
    void backgroundSelfTest(int &failures);
    std::shared_ptr<struct BackgroundJob> m_job;
    quint64 m_jobCounter = 0;
    bool m_forceBackground = false;
    std::atomic<bool> *m_waitFlag = nullptr;
    class QTimer *m_jobTimer = nullptr;
    QWidget *m_jobBox = nullptr;
    QLabel *m_jobLabel = nullptr;
    class QProgressBar *m_jobBar = nullptr;
    void markStaleRest();  // öncesindeki yollar değişmiş artık kabaları "yeniden hesaplanacak" işaretler
    MachiningContext context() const;
    Bounds modelBounds() const;
    QString toolLibraryPath() const;

    Viewer *m_viewer = nullptr;
    Mesh m_mesh;
    std::vector<cadimport::CadPoint> m_cadSnaps;  // STEP/IGES tam yakalama noktaları (dosya koordinatında; m_mesh.surfaceXf ile)
    QByteArray m_cadData;                         // açılan STEP/IGES dosyasının kendisi (gerçek yüzeyler; projeye girer)
    QString m_cadSuffix;                          // step / stp / igs / iges
    Drawing2D m_drawing;
    Stock m_stock;
    MachineLimits m_machine;
    ToolLibrary m_tools;  // yalnız bu programın takımları (T numaralı); .fcam ile saklanır
    ToolLibrary m_depot;  // takım deposu: tüm programlar için ortak, T numarası kullanılmaz
    std::vector<Operation> m_ops;
    // Bağlamalar (setup): etkin olanın verisi yukarıdaki üyelerde durur, öbürleri burada bekler (MainWindowFixture.cpp)
    struct MillSetup {
        QString name = QStringLiteral("Bağlama 1");
        int wcs = 54;
        machine::Fixture fixture;
        PartLayout layout;     // tabladaki parça sayısı
        // Yalnız etkin değilken dolu
        Mesh mesh;
        Drawing2D drawing;
        Stock stock;
        std::vector<Operation> ops;
        std::vector<Feature> featuresAll, features;
        std::vector<char> featSel;
        bool featsReady = false;
        int selectedOp = -1;
    };
    std::vector<MillSetup> m_setups{1};
    int m_setup = 0;
    bool m_postAllSetups = true;   // NC: bütün bağlamalar tek programda (arada M00)
    int m_ncFrom = 0, m_ncTo = 0;  // koddaki etkin bağlamanın satırları
    class QTabBar *m_setupTabs = nullptr;
    class QWidget *m_setupBar = nullptr;
    QLabel *m_setupInfo = nullptr;
    void swapSetupData(int i);     // etkin verileri i. bağlamanınkilerle değiştirir (arayüze dokunmaz)
    void resetSetups();            // yeni model / proje: tek bağlama
    void refreshSetupBar();
    void setupMenu(int i, const QPoint &globalPos);
    void syncSetupUi();            // kütük / sıfır kutuları ve 3B görünüm etkin bağlamaya göre
    QByteArray setupsFingerprint(bool results = true) const;
    std::vector<revise::Mark> m_revMarks;  // son yenilemede değişen yerler (3B ekranda renkli)
    std::vector<Feature> m_featuresAll;  // Modeldeki tüm unsurlar (süzülmemiş)
    FeatureSearchOptions m_featOpts;     // Unsur Bul seçenekleri
    std::vector<Feature> m_features;   // Modelden bulunan (seçeneklere göre süzülmüş) unsurlar
    std::vector<char> m_featSel;       // m_features ile aynı boyda seçim bayrakları
    int m_selectedOp = -1;
    MaterialGroup m_material = MaterialGroup::ToolSteelSoft;
    int m_maxRpm = 12000;
    static constexpr int kAtcPockets = 24;  // Wellon VMC 1160 takım deposu
    double m_postTolerance = 0.01;  // G-code nokta birleştirme toleransı (mm)
    bool m_postArcs = true;         // G2/G3 yay çıkışı
    QString m_shopName;             // G-code başlığında firma adı
    PostTemplate m_postTpl;         // program başı / sonu satırları
    void postTemplateDialog();
    archive::Hooks archiveHooks();
    void openGuide();
    void trialDialog();  // tezgah deneme programları
    bool openSampleJob();  // kılavuz: işlemleri hazır örnek kalıp plakası
    QString postPreview(const PostTemplate &t);
    bool m_postHighSpeed = false;   // G5 P10000 yüksek hız modu
    bool m_postAClamp = false;      // 4. eksen freni (M10 / M11)
    QString m_postAClampOn = QStringLiteral("M10"), m_postAClampOff = QStringLiteral("M11");
    bool m_postInverseTime = false; // sürekli A'da G93
    bool m_showingSim = false;
    QString m_projectPath;  // açık / kaydedilmiş proje dosyası
    class ProjectGuard *m_guard = nullptr;
    bool m_recovering = false;  // otomatik kayıttan açılıyor: son dosyalara girmez
    void buildGuard();
    std::function<bool(const QString &, QString *)> projectWriter() const;  // verinin kopyasıyla dosyaya yazan iş
    void updateWindowTitle();
    // Simülasyon oynatma (MainWindowSim.cpp)
    void buildSimBar();
    void paintBackground();
    bool prepareSimOps(bool uptoSelected, std::vector<const Operation *> &list, double &res);
    void simTick();
    void simSeek(double s, bool forceMesh);
    void simSetPlaying(bool on);
    void simUpdateUi();
    void simFinish();
    void simClose();
    QStringList simStageTest();  // sınama: kumanda tuşlarına fareyle basar
    std::unique_ptr<SimPlayback> m_player;
    bool m_simUpto = false;
    bool m_simPlaying = false;
    const Tool *m_simShownTool = nullptr;
    QWidget *m_simBar = nullptr;
    class QToolButton *m_simPlayBtn = nullptr;
    class TimeBar *m_simSlider = nullptr;
    QComboBox *m_simSpeed = nullptr;
    QLabel *m_simTime = nullptr;               // geçen / toplam süre
    class SimCard *m_simCard = nullptr;        // çarpışma, takım, konum
    class ModeBar *m_simModes = nullptr;       // Tezgah / Takım / Kesit / Kalan talaş
    class QToolButton *m_simResultBtn = nullptr, *m_simSectionBtn = nullptr;
    void simBuildParts();
    class QTimer *m_simTimer = nullptr;
    qint64 m_simLastTick = 0, m_simLastMesh = 0;
    class QElapsedTimer *m_simClock = nullptr;
    // Tezgah görünümü (Wellon VMC 1160 + Akko tutucu): hareketli parçalar, dönen takım, tezgah çarpışması
    class QToolButton *m_simMachineBtn = nullptr;
    std::shared_ptr<struct MillMachineHolder> m_simMachine;
    double m_simSpin = 0;
    double m_simGauge = -1;  // soğutma sıvısı ağının kurulduğu mastar boyu
    void simApplyMachine(bool on, bool keepView = false);
    void simBuildMachine();  // tezgahı etkin bağlamanın mengenesine göre kurar
    class QCheckBox *m_simVise = nullptr;
    // Tezgah gövdesi ve kumanda (MainWindowStage.cpp)
    class MachineStage *m_stage = nullptr;
    class QToolButton *m_simWholeBtn = nullptr, *m_simPanelBtn = nullptr, *m_simToolBtn = nullptr;
    class QCheckBox *m_simDoor = nullptr;
    class QCheckBox *m_simDivider = nullptr;  // tabladaki 4. eksen divizörü
    int m_simViewMode = 0;  // 0 çalışma alanı, 1 tüm tezgah, 2 kumanda, 3 yalnız takım
    bool simMachineOn() const;
    void simBuildStage();
    void simSetView(int mode);
    void simShowStage();
    void simShowDivider();
    void simReadProgram();
    void simPlaceMachine(const QVector3D &tip);
    void simSyncStage(bool force);
    double simBlockEnd();
    class QCheckBox *m_simPath = nullptr;  // simülasyonda takım yolu çizgileri
    QStringList simMachineHits(const std::vector<const Operation *> &list) const;
    QProgressDialog *m_progressDlg = nullptr;  // yeniden kullanılan ilerleme penceresi
    std::atomic<bool> *m_cancelFlag = nullptr;
    QProgressDialog &progressDialog();
    bool m_simRunning = false;  // Simülasyon arka planda hesaplanıyor
    bool m_lastCancelled = false;
    bool m_quiet = false;  // Tanıtım modunda bilgi pencereleri gösterilmez  // Son işlem hesabı kullanıcı tarafından iptal edildi

    QTreeWidget *m_tree = nullptr;
    QDoubleSpinBox *m_offXY = nullptr;
    QDoubleSpinBox *m_offTop = nullptr;
    QDoubleSpinBox *m_offBottom = nullptr;
    QDoubleSpinBox *m_dxfThickness = nullptr;
    QCheckBox *m_rotary = nullptr, *m_rotAuto = nullptr;   // 4. eksen döner tabla
    QDoubleSpinBox *m_rotY = nullptr, *m_rotZ = nullptr;
    QComboBox *m_stockShape = nullptr;      // Kütük şekli: Dörtgen / Silindir
    QDoubleSpinBox *m_stockDia = nullptr;   // Silindir çapı (0 = otomatik)
    QDoubleSpinBox *m_stockInner = nullptr; // Boru iç çapı (0 = dolu)
    QComboBox *m_materialCombo = nullptr;
    QSpinBox *m_maxRpmSpin = nullptr;
    std::vector<QAbstractButton *> m_gridXY;  // 9 düğme, satır satır (üst satır = Y max)
    std::vector<QAbstractButton *> m_gridZ;   // 3 düğme: üst, orta, alt
    class QRadioButton *m_refStock = nullptr;
    class QRadioButton *m_refPartBtn = nullptr;
    QCheckBox *m_movePart = nullptr, *m_moveStock = nullptr, *m_rotPart = nullptr, *m_rotStock = nullptr, *m_moveFix = nullptr, *m_rotFix = nullptr;
    QDoubleSpinBox *m_moveStep = nullptr, *m_rotAngle = nullptr;
    int m_pickMode = 0;  // 0 yok, 1 sıfır noktası seç, 2 dönme merkezi seç
    bool m_rotCenterSet = false;
    QVector3D m_rotCenter;
    QCheckBox *m_showStock = nullptr;
    QLabel *m_info = nullptr;
    QLabel *m_opsTime = nullptr, *m_opsFoot = nullptr;  // işlem listesinin üstünde süre, altında malzeme / sıfır

    class FaceBar *m_faceBar = nullptr;
    struct {
        bool on = false;
        int op = -1, setup = 0;
        std::vector<int> ids;    // üçgen -> yüzey
        std::vector<char> mark;  // yüzey -> 0, 1 işlenecek, 2 korunacak
    } m_faces;
    class ViewCard *m_viewCard = nullptr;  // 3B ekranda seçili işlem / unsur kartı
    void updateViewCard();

    // Üst alan ve sol paneller
    Ribbon *m_ribbon = nullptr;
    QDockWidget *m_setupDock = nullptr, *m_featDock = nullptr, *m_opsDock = nullptr, *m_ncDock = nullptr;
    QWidget *m_stockSection = nullptr;
    QTreeWidget *m_featTree = nullptr;
    QTreeWidget *m_compTree = nullptr;
    QPlainTextEdit *m_ncView = nullptr;
    QLabel *m_ncInfo = nullptr;
    class NcPanel *m_ncPanel = nullptr;
    void onNcLine(int line);     // koddaki satırın takım konumu 3B ekranda gösterilir
    void clearNcLine();
    bool m_ncToolShown = false;
    int m_dockWidth[2] = {330, 500};  // sol panel genişliği: diğer adımlar, NC Kod
    int m_dockWide = 0;
    int m_theme = 0;
    int m_activeTool = 0;  // İŞLEME: seçili takım; yeni işlemler bu takımla eklenir (0 = otomatik)

    // ---- Geri al / yinele (Ctrl+Z / Ctrl+Y): işlemler, takımlar ve seçili takım ----
public:
    // İşin tamamı: işlemler ve takımlar yanında parça, kütük, sıfır, bağlamalar, malzeme ve NC ayarları. Büyük ve seyrek
    // değişen parçalar (model, öbür bağlamalar) adımlar arasında paylaşılır.
    struct DocPart {
        Mesh mesh;
        std::vector<cadimport::CadPoint> cadSnaps;
        QByteArray cadData;
        QString cadSuffix, modelerName;
        Drawing2D drawing;
        FeatureSearchOptions featOpts;
        std::vector<Feature> featuresAll, features;
        QByteArray key;
        bool empty() const { return mesh.empty() && drawing.empty(); }
    };
    struct DocSetups;
    struct PostUi {
        double tolerance = 0.01;
        bool arcs = true, highSpeed = false, aClamp = false, inverseTime = false, allSetups = true;
        QString shopName, aClampOn, aClampOff;
        PostTemplate tpl;
        QByteArray key() const;
    };
    struct UndoState {
        std::vector<Operation> ops;
        ToolLibrary tools;
        int activeTool = 0;
        int selectedOp = -1;
        QString label;
        std::shared_ptr<const DocPart> part;
        std::shared_ptr<const DocSetups> setups;
        int setup = 0;
        Stock stock;
        MaterialGroup material = MaterialGroup::ToolSteelSoft;
        int maxRpm = 12000;
        PostUi post;
        QByteArray opsKey, toolsKey, stockKey;
        bool sameAs(const UndoState &o) const;  // ayarlar aynı mı (hesap sonucu ve seçim sayılmaz)
        bool blank() const { return part && part->empty() && ops.empty(); }
    };
    // İşlemi başka program takımına geçirir, devir / ilerlemeyi önerir ve yeniden hesaplar. before: depodan seçimden önceki durum
    void setOpTool(int index, int number, UndoState *before = nullptr);
    UndoState snapshot(const QString &label) const;
    void commitUndo(UndoState s);                       // değişiklikten önce alınan durumu geçmişe ekler
    void pushUndo(const QString &label) { commitUndo(snapshot(label)); }
    void undo();
    void redo();
    void clearUndo();
    int undoCount() const { return static_cast<int>(m_undo.size()); }
    int redoCount() const { return static_cast<int>(m_redo.size()); }
    void deleteSelectedOp();
    void duplicateSelectedOp();
    void transformSelectedOp();
    void axis4SelectedOp();
    void axis4MultiFace();
    void axis4Wrap(OpType type);
    void ensureRotary();
    bool maybeRotarySim(bool uptoSelected, double fraction = 1.0);
    void onAutoDrillHoles();   // Unsur İşle: Strateji Yöneticisi kurallarıyla (MainWindowStrategy.cpp)
    void strategyManager();
    void rotaryDemo(int style);  // ekran görüntüsü: döner bitirme işlemi ekler
    void moveSelectedOp(int dir);
    void sortOpsByTool();   // takım değişimini azalt (MainWindowEdit.cpp)
    // Kısayol listesi (Kısayollar paneli bundan doldurulur)
    struct KeyInfo { QString group, key, name, desc; };
    const std::vector<KeyInfo> &shortcutList() const { return m_keys; }

    void undoSelfTest(int &failures);
    void dialogUndoTest(int &failures);  // açılan pencerelerde Ctrl+Z / Ctrl+Y
    void settleUndo();     // son yerleşmiş hale göre değişiklik varsa geçmişe yazar
private:
    void restoreState(UndoState &s);
    PostUi postUi() const;
    void setPostUi(const PostUi &p);  // kalıcı ayara da yazar
    QString changeLabel(const UndoState &a, const UndoState &b) const;
    void trimUndo();
    void rebaseUndo();     // şu anki hal yeni başlangıç: adım yazılmaz (hesap bitti, bağlama değişti)
    UndoState m_base;      // son yerleşmiş hal
    bool m_baseReady = false, m_rebase = false;
    qint64 m_autoUndoAt = 0;
    class UndoWatch *m_undoWatch = nullptr;
    void updateUndoActions();
    QAction *bindKey(QAction *a, const QString &key, const QString &group);
    void addKeyInfo(const QString &group, const QString &key, const QString &name, const QString &desc);
    void buildEditActions();      // geri al, yinele, sil, kopyala, taşı...
    void buildShortcutPanel();    // soldaki "Kısayollar" sekmesi
    void fillShortcutPanel(const QString &filter);
    std::vector<UndoState> m_undo, m_redo;
    QAction *m_aUndo = nullptr, *m_aRedo = nullptr;
    std::vector<KeyInfo> m_keys;
    QDockWidget *m_keysDock = nullptr;

    // ---- MainWindowPanels.cpp: başlangıç ekranı, katmanlar, takip, bilgi penceresi ----
public:
    void showWorkspace();   // başlangıç ekranından 3B çalışma alanına geç
    void showStartPage();
private:
    QWidget *buildStartPage();
    void refreshStartPage();
    void addRecent(const QString &path);
    void openRecent(const QString &path);
    void buildExtraPanels();
    void refreshLayers();
    void applyLayers();
    bool layerOn(const QString &key) const;
    void logInfo(const QString &msg);
    void setTrackPosition(const QVector3D &world, const QString &what);
    class QMenu *makeWindowsMenu();
    class QStackedWidget *m_centerStack = nullptr;
    class ModelWorkspace *m_modeler = nullptr;   // Modelleme: serbest çizim ve katı model
    QString m_modelerName;                       // Parça adımına aktarılan modelin adı
    QByteArray m_modelerHash;                    // belgenin özeti (kaydedilmedi mi?)
    bool m_modelerDirty = true;
    class QListWidget *m_recentList = nullptr, *m_recentDirs = nullptr, *m_infoList = nullptr;
    QDockWidget *m_layersDock = nullptr, *m_trackDock = nullptr, *m_infoDock = nullptr;
    // Simülasyon: hareket listesi, işlem işlem oynatma, kesit
    QDockWidget *m_movesDock = nullptr;
    class QTableView *m_movesView = nullptr;
    class SimMovesModel *m_movesModel = nullptr;
    int m_movesOp = -1, m_movesRow = -1;
    std::vector<int> m_simOpMap;  // simülasyon listesi sırası -> m_ops sırası
    class QCheckBox *m_simStopOp = nullptr, *m_secFlip = nullptr;
    QComboBox *m_secAxis = nullptr;
    class QSlider *m_secSlider = nullptr;
    void simStep(int dir);
    void applySection();
    void refreshMovesList();
    QTreeWidget *m_layerTree = nullptr;
    QLabel *m_trackX = nullptr, *m_trackY = nullptr, *m_trackZ = nullptr, *m_trackWhat = nullptr;
    std::set<QString> m_layerOff;
    QStringList m_layerKeys;
    QString m_lastInfo;
    QTreeWidget *m_keysTree = nullptr;
};
