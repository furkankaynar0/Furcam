#pragma once
#include "OpDialogBase.h"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QRadioButton;
class QSpinBox;
class QStackedWidget;
class QTabWidget;

// İşlem ekleme / düzenleme penceresi (EdgeCAM düzeni): üstte simgeli sayfa şeridi
// (İşlem, Takım, Sınır, Başlangıç noktası, Bilgi), İşlem sayfasında Genel / Derinlik / Kontrol / Yaklaşma sekmeleri.
// Tüm stratejiler aynı düzeni kullanır; stratejiye uymayan alanlar soluk gösterilir.
class OperationDialog : public OpDialogBase {
    Q_OBJECT
public:
    OperationDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent = nullptr);
    Operation result() const override;
    // "Kütüphane…" düğmesi için düzenlenebilir kütüphane (MainWindow'un m_tools'u). Verilmezse yalnız seçim yapılır.
    void setToolLibrary(ToolLibrary *lib) override { m_editLib = lib; }
    bool libraryChanged() const override { return m_libChanged; }

    // Sınama için: sayfa / sekme sayısı
    int pageCount() const override;
    int tabCount() const override;
    void showPage(int page, int tab = -1) override;

private slots:
    void suggest();
    void updateState();
    void showHelp();

private:
    OpType currentType() const;
    void openLibrary();
    void fillToolCombo(QComboBox *c, int selectNumber);

    Operation m_op;
    MachiningContext m_ctx;  // kopya: çağıranın geçici nesnesine bağlı kalmaz
    ToolLibrary *m_editLib = nullptr;
    bool m_libChanged = false;
    MaterialGroup m_material;
    int m_maxRpm;

    // Tip bayrakları
    bool m_roughFamily = false;  // Z-seviye / artık / adaptif: strateji ve kütük tipiyle birbirine geçilebilir
    bool m_is2D = false, m_is3D = false;

    QButtonGroup *m_pages = nullptr;
    QStackedWidget *m_stack = nullptr;
    QTabWidget *m_tabs = nullptr;
    QLabel *m_picGeneral = nullptr, *m_picDepth = nullptr, *m_picControl = nullptr, *m_picApproach = nullptr;

    // Genel
    QLineEdit *m_name = nullptr;
    QRadioButton *m_modelLine = nullptr, *m_modelSurface = nullptr;
    QComboBox *m_strategy = nullptr;
    QComboBox *m_cutDir = nullptr;
    QDoubleSpinBox *m_allow = nullptr;
    QLineEdit *m_xyAllow = nullptr, *m_zAllow = nullptr;
    QDoubleSpinBox *m_res = nullptr;
    QDoubleSpinBox *m_finalStep = nullptr;
    QLineEdit *m_comment = nullptr;
    QCheckBox *m_interRough = nullptr;
    QDoubleSpinBox *m_stepOver = nullptr;
    QDoubleSpinBox *m_angle = nullptr;
    QComboBox *m_stockType = nullptr;
    QComboBox *m_refTool = nullptr;
    QDoubleSpinBox *m_refAllow = nullptr;
    QDoubleSpinBox *m_stockOffset = nullptr;
    QDoubleSpinBox *m_feed = nullptr, *m_plunge = nullptr;
    QSpinBox *m_rpm = nullptr;
    QComboBox *m_tech = nullptr;
    // Stratejiye özel
    QComboBox *m_side = nullptr;
    QComboBox *m_dir = nullptr;
    QDoubleSpinBox *m_chamferW = nullptr, *m_chamferTip = nullptr;
    QDoubleSpinBox *m_slotWidth = nullptr;
    QDoubleSpinBox *m_threadDia = nullptr, *m_threadPitch = nullptr;
    QComboBox *m_threadInt = nullptr;
    QLineEdit *m_text = nullptr, *m_textFont = nullptr;
    QDoubleSpinBox *m_textHeight = nullptr, *m_textX = nullptr, *m_textY = nullptr, *m_textAngle = nullptr;
    QSpinBox *m_passes = nullptr;
    QSpinBox *m_threadStarts = nullptr;
    QCheckBox *m_insideOut = nullptr;

    // Derinlik
    QComboBox *m_endRetract = nullptr;
    QCheckBox *m_detectFlats = nullptr;
    QDoubleSpinBox *m_flatMinW = nullptr;
    QCheckBox *m_flatsFirst = nullptr;
    QDoubleSpinBox *m_safeZ = nullptr;
    QDoubleSpinBox *m_topZ = nullptr, *m_bottomZ = nullptr;
    QCheckBox *m_useStockTop = nullptr, *m_toModelBottom = nullptr;
    double m_topRef = 0;  // başlangıç derinliği 0 noktası (kütük üstü)
    QDoubleSpinBox *m_stepDown = nullptr;
    QCheckBox *m_evenSteps = nullptr;
    QDoubleSpinBox *m_interStep = nullptr;
    QDoubleSpinBox *m_zStep = nullptr;
    QComboBox *m_cycle = nullptr;
    QDoubleSpinBox *m_peck = nullptr, *m_dwell = nullptr;

    // Kontrol
    QComboBox *m_order = nullptr;
    QCheckBox *m_smooth = nullptr, *m_regional = nullptr, *m_closeOpen = nullptr;
    QComboBox *m_contourCorner = nullptr;
    QCheckBox *m_chipThin = nullptr;
    QDoubleSpinBox *m_chipThinMax = nullptr;
    QDoubleSpinBox *m_minRadius = nullptr;
    QComboBox *m_boundaryCtrl = nullptr;
    QDoubleSpinBox *m_boundaryOff = nullptr;
    QComboBox *m_slopeMode = nullptr;
    QDoubleSpinBox *m_slopeLimit = nullptr;
    QDoubleSpinBox *m_linkLift = nullptr;
    QCheckBox *m_cleanup = nullptr;

    // Yaklaşma
    QComboBox *m_approach = nullptr;
    QDoubleSpinBox *m_maxPlunge = nullptr;
    QCheckBox *m_centerCut = nullptr;
    QDoubleSpinBox *m_ramp = nullptr;
    QDoubleSpinBox *m_minHelix = nullptr, *m_maxHelix = nullptr;
    QCheckBox *m_fromSafety = nullptr;
    QComboBox *m_linkMethod = nullptr;
    QDoubleSpinBox *m_approachDist = nullptr;
    QCheckBox *m_plungeAtFeed = nullptr;

    // Takım sayfası
    QComboBox *m_tool = nullptr;
    QLabel *m_toolInfo = nullptr;
    QCheckBox *m_coolant = nullptr;

    // Sınır sayfası
    QListWidget *m_geom = nullptr;
    QListWidget *m_feat = nullptr;
    QCheckBox *m_zFromFeat = nullptr;

    // Başlangıç / çıkış noktası
    QCheckBox *m_autoStart = nullptr;
    QDoubleSpinBox *m_startX = nullptr, *m_startY = nullptr;
    QCheckBox *m_exitOn = nullptr;
    QDoubleSpinBox *m_exitX = nullptr, *m_exitY = nullptr;

    // 3B seçici (Sınır sayfası): parçaya tıklayarak unsur ya da nokta seçimi
    class Viewer *m_picker = nullptr;
    bool m_pickerBuilt = false;
    int m_pickTarget = 0;   // 0 unsur, 1 başlangıç noktası, 2 çıkış noktası
    int m_returnPage = 0;
    MachiningContext m_pctx;
    void buildPicker();
    void refreshPicker();
    void startPick(int target);
};
