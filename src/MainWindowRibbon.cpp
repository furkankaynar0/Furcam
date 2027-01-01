// Üst alan (Dosya menüsü; Parça, Unsurlar, İşleme, Simülasyon, NC Kod adımları) ve soldaki paneller:
// Parça, Unsurlar, İşlemler (takım > işlem listesi), NC Kod (önizleme).
#include "BugReport.h"
#include "JobArchiveDialog.h"
#include "BackupMenu.h"
#include "ProjectGuard.h"
#include "Checks.h"
#include "MainWindow.h"
#include "Updater.h"
#include "ModelWorkspace.h"
#include "ToolLibraryDialog.h"
#include "CadImport.h"
#include <QCursor>
#include <QPainter>
#include <QSettings>
#include "PhotoReliefDialog.h"
#include "Pictograms.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "Art.h"
#include "NcPanel.h"
#include "PostM80.h"
#include "StockBody.h"
#include "SimUi.h"
#include "ToolMesh.h"
#include "ViewCard.h"
#include "OpListDelegate.h"
#include "TestParts.h"
#include "Theme.h"
#include "ToolPictures.h"
#include "Viewer.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStatusBar>
#include <QSyntaxHighlighter>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace {
constexpr int kRoleOp = Qt::UserRole + 1;    // İşlem indeksi (MainWindow.cpp ile aynı)
constexpr int kRoleFeat = Qt::UserRole + 2;  // Unsur indeksi
constexpr int kRoleTool = Qt::UserRole + 3;  // Takım değiştir düğümü: T numarası

enum Page { PageFile, PageSetup, PageFeatures, PageMachining, PageSim, PageNc, PageModel };

Pic opPic(OpType t) {
    switch (t) {
    case OpType::Facing: return Pic::Facing;
    case OpType::Contour2D: return Pic::Contour;
    case OpType::Pocket2D: return Pic::Pocket;
    case OpType::Drilling: return Pic::Drill;
    case OpType::ZLevelRough: return Pic::ZRough;
    case OpType::ParallelFinish: return Pic::Parallel;
    case OpType::ZConstFinish: return Pic::ZConst;
    case OpType::RestRough: return Pic::RestRough;
    case OpType::Chamfer2D: return Pic::Chamfer;
    case OpType::AdaptiveRough: return Pic::Adaptive;
    case OpType::TrochoidalSlot: return Pic::Trochoidal;
    case OpType::Slot: return Pic::Slot;
    case OpType::FloorFinish: return Pic::Floor;
    case OpType::CornerClean: return Pic::Corner;
    case OpType::SpringPass: return Pic::Spring;
    case OpType::Scallop: return Pic::Scallop;
    case OpType::PlungeRough: return Pic::PlungeRough;
    case OpType::ThreadMill: return Pic::Thread;
    case OpType::GunDrill: return Pic::GunDrill;
    case OpType::Engrave: return Pic::Engrave;
    case OpType::TextEngrave: return Pic::Text;
    case OpType::ProjectCurve: return Pic::ProjCurve;
    case OpType::ProjectBoundary: return Pic::ProjBoundary;
    case OpType::ProjectFlow: return Pic::ProjFlow;
    case OpType::ProjectCircular: return Pic::ProjCircular;
    case OpType::SurfaceForm: return Pic::IsoLines;
    case OpType::RotaryRough: return Pic::RotRough;
    case OpType::RotaryFinish: return Pic::RotFinish;
    case OpType::Undercut: return Pic::Undercut;
    }
    return Pic::Contour;
}

Cmd featureIcon(Feature::Type t) {
    switch (t) {
    case Feature::Hole: return Cmd::FeatHole;
    case Feature::Pocket: return Cmd::FeatMill;
    case Feature::Cavity: return Cmd::FeatSurface;
    case Feature::Flat: return Cmd::FeatFlat;
    case Feature::Island: return Cmd::FeatMixed;
    case Feature::OpenPocket:
    case Feature::OuterContour: return Cmd::FeatOpen;
    case Feature::StepBore: return Cmd::FeatHole;
    }
    return Cmd::FeatMill;
}

QString toolLabel(const ToolLibrary &lib, int number) {
    for (const Tool &t : lib.tools)
        if (t.number == number)
            return QStringLiteral("T%1  Ø%2 %3%4")
                .arg(t.number)
                .arg(t.diameter, 0, 'g', 4)
                .arg(toolTypeName(t.type), t.name.isEmpty() ? QString() : QStringLiteral(" · ") + t.name);
    return QStringLiteral("T%1 (programda yok)").arg(number);
}

QToolBar *panelToolbar() {
    auto *tb = new QToolBar;
    tb->setIconSize(QSize(18, 18));
    tb->setStyleSheet(QStringLiteral("QToolBar { border: none; background: transparent; spacing: 2px; }"));
    return tb;
}

QDockWidget *makeDock(QMainWindow *w, const QString &title, const QString &name, QWidget *content) {
    auto *dock = new QDockWidget(title, w);
    dock->setObjectName(name);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    makeFlat(dock);
    return dock;
}
}  // namespace

Pic opPicFor(OpType t) { return opPic(t); }
QIcon opTypePicture(int t) { return strategyIcon(opPic(static_cast<OpType>(t)), 64); }

// ============================================================================================
// Şerit
// ============================================================================================
void MainWindow::buildMenus() {
    // G-code (post) ayarları kalıcıdır
    {
        QSettings st;
        m_postTolerance = st.value(QStringLiteral("post/tolerance"), m_postTolerance).toDouble();
        m_postArcs = st.value(QStringLiteral("post/arcs"), m_postArcs).toBool();
        m_shopName = st.value(QStringLiteral("post/shopName"), m_shopName).toString();
        m_postAllSetups = st.value(QStringLiteral("post/allSetups"), true).toBool();
        m_postTpl = PostTemplate::load(st);
        m_postHighSpeed = st.value(QStringLiteral("post/highSpeed"), m_postHighSpeed).toBool();
        m_postAClamp = st.value(QStringLiteral("post/aClamp"), m_postAClamp).toBool();
        m_postAClampOn = st.value(QStringLiteral("post/aClampOn"), m_postAClampOn).toString();
        m_postAClampOff = st.value(QStringLiteral("post/aClampOff"), m_postAClampOff).toString();
        m_postInverseTime = st.value(QStringLiteral("post/inverseTime"), m_postInverseTime).toBool();
    }

    m_ribbon = new Ribbon(this);
    setMenuWidget(m_ribbon);

    auto act = [this](Cmd icon, const QString &text, const QString &tip, auto slot) {
        QAction *a = new QAction(cmdIcon(icon), text, this);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    auto stratAct = [this](OpType t, const QString &text) {
        QAction *a = new QAction(strategyIcon(opPic(t), 32), text, this);
        const QString full = opTypeNames().value(static_cast<int>(t));
        a->setToolTip(full + QStringLiteral(": seçili takımla (yoksa uygun takımla) yeni işlem ekler"));
        a->setStatusTip(a->toolTip());
        connect(a, &QAction::triggered, this, [this, t] { onAddOperation(t); });
        return a;
    };

    // ---- Ortak eylemler ----
    QAction *aOpen = act(Cmd::Open, QStringLiteral("Model Aç"), QStringLiteral("Model aç: STL, STEP (.step .stp) veya IGES (.igs .iges)"), &MainWindow::onOpen);
    aOpen->setShortcut(QKeySequence::Open);
    QAction *aRevise = act(Cmd::Refresh, QStringLiteral("Modeli Yenile"), QStringLiteral("Çizimden parçanın değişmiş hali geldi: işlemler kalır, yalnız değişen yerler yeniden hesaplanır"),
                           &MainWindow::reviseDialog);
    QAction *aOpenPrj = act(Cmd::Open, QStringLiteral("Proje Aç"), QStringLiteral("Kaydedilmiş FurCam Freze projesini aç (.fcam): model, çizim, işlemler ve takım yolları (Ctrl+Shift+O)"),
                            &MainWindow::onOpenProject);
    aOpenPrj->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    QAction *aSavePrj = act(Cmd::SaveStl, QStringLiteral("Projeyi Kaydet"),
                            QStringLiteral("Model, DXF, ham parça, takımlar, işlemler ve takım yolları tek dosyada (.fcam) (Ctrl+S)"), [this] { onSaveProject(false); });
    aSavePrj->setShortcut(QKeySequence::Save);
    QAction *aSavePrjAs = act(Cmd::SaveStl, QStringLiteral("Farklı Kaydet"), QStringLiteral("Projeyi yeni bir dosyaya kaydet (Ctrl+Shift+S)"),
                              [this] { onSaveProject(true); });
    aSavePrjAs->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    QAction *aDxf = act(Cmd::ImportDxf, QStringLiteral("DXF İçe Aktar"), QStringLiteral("2D DXF çizimi içe aktar"), &MainWindow::onImportDxf);
    QAction *aRelief = new QAction(photoReliefIcon(32), QStringLiteral("Fotoğraftan Kabartma"), this);
    aRelief->setToolTip(QStringLiteral("Fotoğrafı kabartma modeline çevir ve küre uç ya da V uçla işlem ekle"));
    aRelief->setStatusTip(aRelief->toolTip());
    connect(aRelief, &QAction::triggered, this, &MainWindow::onPhotoRelief);
    QAction *aSaveStl = act(Cmd::SaveStl, QStringLiteral("Modeli Kaydet"),
                            QStringLiteral("Modeli kaydet: STEP (gerçek yüzeyler, model STEP/IGES ise) veya STL"), [this] {
        if (m_mesh.empty()) return;
        const bool cad = !m_cadData.isEmpty();
        const QString fStep = QStringLiteral("STEP (*.step *.stp)"), fStl = QStringLiteral("STL (*.stl)");
        QString sel = cad ? fStep : fStl;
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Modeli kaydet"),
                                                       m_mesh.name + (cad ? QStringLiteral(".step") : QStringLiteral(".stl")),
                                                       cad ? fStep + QStringLiteral(";;") + fStl : fStl, &sel);
        if (p.isEmpty()) return;
        QString err;
        const QString suf = QFileInfo(p).suffix().toLower();
        const bool asStep = cad && (suf == QLatin1String("step") || suf == QLatin1String("stp") || (suf.isEmpty() && sel == fStep));
        const bool ok = asStep ? cadimport::saveAsStep(m_cadData, m_cadSuffix, p, &err) : m_mesh.saveStlBinary(p, &err);
        if (!ok) QMessageBox::warning(this, QStringLiteral("Hata"), err);
        else statusBar()->showMessage(QStringLiteral("Model kaydedildi: %1").arg(QFileInfo(p).fileName()), 5000);
    });
    QAction *aGcode = act(Cmd::SaveGcode, QStringLiteral("NC Kodu Kaydet"), QStringLiteral("G-code kaydet, Mitsubishi M80 (Ctrl+G)"),
                          &MainWindow::onSaveGcode);
    aGcode->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
    QAction *aQuit = act(Cmd::Exit, QStringLiteral("Çıkış"), QStringLiteral("Programı kapat"), [] { QApplication::quit(); });
    aQuit->setShortcut(QKeySequence::Quit);
    QAction *aAbout = act(Cmd::About, QStringLiteral("Hakkında"), QStringLiteral("FurCam Freze hakkında"), &MainWindow::onAbout);
    QAction *aToolLib = act(Cmd::ToolLib, QStringLiteral("Takım Deposu"), QStringLiteral("Takım kütüphanesini aç: takım ekle, düzenle"),
                            &MainWindow::onToolLibrary);
    QAction *aRecompute = act(Cmd::Recompute, QStringLiteral("Tümünü Hesapla"), QStringLiteral("Tüm işlemleri yeniden hesapla"),
                              &MainWindow::onRecomputeAll);
    QAction *aSim = act(Cmd::Simulate, QStringLiteral("Simülasyon"), QStringLiteral("Tüm işlemleri simüle et (Ctrl+R)"), [this] { onSimulate(false); });
    aSim->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    QAction *aSimUpTo = act(Cmd::SimUpTo, QStringLiteral("Seçili işleme kadar"), QStringLiteral("Seçili işleme kadar simüle et"),
                            [this] { onSimulate(true); });
    QAction *aShowModel = act(Cmd::ShowModel, QStringLiteral("Modeli göster"), QStringLiteral("Simülasyondan modele dön"), &MainWindow::onShowModel);
    QAction *aFind = act(Cmd::FindFeatures, QStringLiteral("Unsur Bul"), QStringLiteral("Modelde delik, cep, düz yüzey gibi unsurları bul"),
                         &MainWindow::onFindFeatures);
    QAction *aRefind = act(Cmd::Refresh, QStringLiteral("Yeniden Bul"), QStringLiteral("Unsurları modelden yeniden bul"), [this] {
        recomputeFeatures();
        refreshTree();
        refreshOverlay();
    });
    QAction *aSelAll = act(Cmd::SelectAll, QStringLiteral("Tümünü Seç"), QStringLiteral("Bulunan tüm unsurları seç"), [this] {
        std::fill(m_featSel.begin(), m_featSel.end(), 1);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });
    QAction *aClearSel = act(Cmd::ClearSel, QStringLiteral("Seçimi Temizle"), QStringLiteral("Unsur seçimini kaldır"), [this] {
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });
    QAction *aAutoDrill = act(Cmd::FeatGroupHoles, QStringLiteral("Unsur İşle"),
                              QStringLiteral("Bulunan unsurları (delik, cep, kontur, boşluk) Strateji Yöneticisi kurallarıyla otomatik programla"),
                              &MainWindow::onAutoDrillHoles);
    QAction *aStratMgr = act(Cmd::Setup, QStringLiteral("Strateji Yöneticisi"),
                             QStringLiteral("Otomatik programlama kuralları: delik (punta, matkap, kılavuz, rayba, pah) ve freze (kaba, bitirme) adımları"),
                             &MainWindow::strategyManager);
    QAction *aShowStock = new QAction(cmdIcon(Cmd::StockShow), QStringLiteral("Kütüğü Göster"), this);
    aShowStock->setCheckable(true);
    aShowStock->setChecked(m_showStock->isChecked());
    aShowStock->setToolTip(QStringLiteral("Kütüğü (ham parçayı) 3D ekranda göster / gizle"));
    connect(aShowStock, &QAction::toggled, m_showStock, &QCheckBox::setChecked);
    connect(m_showStock, &QCheckBox::toggled, aShowStock, &QAction::setChecked);

    // ---- Üst çubuk: geri al / yinele (buildEditActions ekler), kaydet, ayar menüsü ----
    m_ribbon->setModuleName(QStringLiteral("Freze"));
    QToolBar *qa = m_ribbon->quickAccess();
    qa->addAction(aSavePrj);
    {
        auto *gear = new QToolButton;
        gear->setIcon(art::line(QStringLiteral("settings")));
        gear->setToolTip(QStringLiteral("Tema, pencereler, NC kod seçenekleri, kısayollar"));
        gear->setPopupMode(QToolButton::InstantPopup);
        auto *gm = new QMenu(gear);
        QAction *themeSub = gm->addAction(art::line(QStringLiteral("palette")), QStringLiteral("Tema"));
        themeSub->setMenu(makeThemeMenu());
        Viewer::makeRealAction(gm);
        QAction *winSub = gm->addAction(art::line(QStringLiteral("panel-left")), QStringLiteral("Pencereler"));
        winSub->setMenu(makeWindowsMenu());
        gm->addMenu(m_guard->makeMenu(gear));
        gm->addMenu(backup::makeMenu(this, gear));
        gm->addSeparator();
        gm->addAction(cmdIcon(Cmd::SaveGcode), QStringLiteral("NC kod seçenekleri…"), this, &MainWindow::onPostSettings);
        gm->addAction(art::line(QStringLiteral("list")), QStringLiteral("Program başı ve sonu…"), this, &MainWindow::postTemplateDialog);
        gm->addAction(cmdIcon(Cmd::Setup), QStringLiteral("Strateji Yöneticisi…"), this, &MainWindow::strategyManager);
        gm->addAction(art::line(QStringLiteral("star")), QStringLiteral("Kesme değerlerim…"), this, [this] { cutListDialog(); });
        QAction *help = gm->addAction(art::line(QStringLiteral("circle-help")), QStringLiteral("Kılavuz"), this, &MainWindow::openGuide);
        help->setToolTip(QStringLiteral("Aranabilir, resimli kılavuz: bulunduğun adımın sayfası açılır"));
        addAction(bindKey(help, QStringLiteral("F1"), QStringLiteral("Yardım")));
        gm->addAction(cmdIcon(Cmd::Help), QStringLiteral("Kısayol tuşları"), this, [this] {
            m_keysDock->show();
            m_keysDock->raise();
        });
        gm->addAction(art::line(QStringLiteral("triangle-alert")), QStringLiteral("Hata bildir…"), this, [this] {
            const bool any = !m_mesh.empty() || !m_drawing.empty() || !m_ops.empty();
            bugreport::open(this, QStringLiteral("FurCam Freze"), QStringLiteral("fcam"), any ? m_guard->hooks().writer() : std::function<bool(const QString &)>());
        });
        gm->addSeparator();
        m_updater = new Updater(this);
        m_updater->addTo(gm);
        m_updater->startQuietly();
        gm->addAction(aAbout);
        gear->setMenu(gm);
        gear->setProperty("noArrow", true);
        qa->addWidget(gear);
    }

    // ---- Sağdaki görünüm düğmeleri (3D ekranın yanında, dikey) ----
    QToolBar *vt = new QToolBar(QStringLiteral("Görünüm"), this);
    vt->setObjectName(QStringLiteral("viewToolbar"));
    vt->setIconSize(QSize(21, 21));
    vt->setMovable(false);
    addToolBar(Qt::RightToolBarArea, vt);
    makeFlat(vt);
    makeFlat(statusBar());
    struct V { QString name; Viewer::View v; QString key; Cmd icon; };
    for (const V &v : {V{QStringLiteral("İzometrik"), Viewer::View::Iso, QStringLiteral("0"), Cmd::ViewIso},
                       V{QStringLiteral("Üst"), Viewer::View::Top, QStringLiteral("1"), Cmd::ViewTop},
                       V{QStringLiteral("Ön"), Viewer::View::Front, QStringLiteral("2"), Cmd::ViewFront},
                       V{QStringLiteral("Sağ"), Viewer::View::Right, QStringLiteral("3"), Cmd::ViewRight}}) {
        QAction *a = act(v.icon, v.name, QStringLiteral("%1 görünüm (%2)").arg(v.name, v.key), [this, vv = v.v] { activeView()->setView(vv); });
        bindKey(a, v.key, QStringLiteral("Görünüm"));
        vt->addAction(a);
    }
    QAction *fit = act(Cmd::Fit, QStringLiteral("Tümünü sığdır"), QStringLiteral("Tümünü ekrana sığdır (F)"), [this] { modelActive() ? m_modeler->view()->fitModel() : m_viewer->fitAll(); });
    bindKey(fit, QStringLiteral("F"), QStringLiteral("Görünüm"));
    vt->addAction(fit);
    vt->addSeparator();
    vt->addAction(aShowStock);
    {
        // Nesne yakalama (osnap): uç, orta, merkez, çeyrek
        QAction *aSnap = new QAction(art::line(QStringLiteral("magnet")), QStringLiteral("Nesne yakalama"), this);
        aSnap->setCheckable(true);
        aSnap->setChecked(QSettings().value(QStringLiteral("ui/snap"), true).toBool());
        aSnap->setToolTip(QStringLiteral("Nesne yakalama: fare uç, orta, merkez ve çeyrek noktalarına yapışır (AutoCAD osnap gibi)"));
        bindKey(aSnap, QStringLiteral("F3"), QStringLiteral("Görünüm"));
        m_viewer->setSnapEnabled(aSnap->isChecked());
        connect(aSnap, &QAction::toggled, this, [this](bool on) {
            m_viewer->setSnapEnabled(on);
            QSettings().setValue(QStringLiteral("ui/snap"), on);
        });
        vt->addAction(aSnap);
        addAction(aSnap);
        QAction *aMeasure = new QAction(art::line(QStringLiteral("ruler")), QStringLiteral("Ölç"), this);
        aMeasure->setCheckable(true);
        aMeasure->setToolTip(QStringLiteral("Ölç: parçada iki yer arası uzaklık, çap, radüs, açı ve et kalınlığı"));
        bindKey(aMeasure, QStringLiteral("M"), QStringLiteral("Görünüm"));
        connect(aMeasure, &QAction::toggled, this, [this](bool on) { activeView()->setMeasure(on); });
        m_aMeasure = aMeasure;
        connect(m_viewer, &Viewer::measureChanged, aMeasure, &QAction::setChecked);
        if (m_modeler) connect(m_modeler->view(), &Viewer::measureChanged, aMeasure, &QAction::setChecked);
        if (m_centerStack) connect(m_centerStack, &QStackedWidget::currentChanged, this, [this] {
            m_viewer->setMeasure(false);
            if (m_modeler) m_modeler->view()->setMeasure(false);
        });
        vt->addAction(aMeasure);
        addAction(aMeasure);
    }
    // Kısayollar sekme gizliyken de çalışsın; hepsi Kısayollar sekmesinde listelenir
    {
        const QString gF = QStringLiteral("Dosya"), gI = QStringLiteral("İşleme"), gU = QStringLiteral("Unsurlar"), gN = QStringLiteral("NC Kod"),
                      gS = QStringLiteral("Simülasyon"), gG = QStringLiteral("Görünüm"), gA = QStringLiteral("Ayar");
        bindKey(aOpen, QStringLiteral("Ctrl+O"), gF);
        bindKey(aOpenPrj, QStringLiteral("Ctrl+Shift+O"), gF);
        bindKey(aSavePrj, QStringLiteral("Ctrl+S"), gF);
        bindKey(aSavePrjAs, QStringLiteral("Ctrl+Shift+S"), gF);
        bindKey(aDxf, QStringLiteral("Ctrl+I"), gF);
        bindKey(aSaveStl, QStringLiteral("Ctrl+Shift+E"), gF);
        bindKey(aGcode, QStringLiteral("Ctrl+G"), gF);
        bindKey(aQuit, QStringLiteral("Ctrl+Q"), gF);
        bindKey(aToolLib, QStringLiteral("Ctrl+T"), gI);
        bindKey(aRecompute, QStringLiteral("Ctrl+F5"), gI);
        bindKey(aFind, QStringLiteral("Ctrl+U"), gU);
        bindKey(aRefind, QStringLiteral("Ctrl+Shift+U"), gU);
        bindKey(aSelAll, QStringLiteral("Ctrl+A"), gU);
        bindKey(aClearSel, QStringLiteral("Ctrl+Shift+A"), gU);
        bindKey(aAutoDrill, QStringLiteral("Ctrl+H"), gU);
        bindKey(aSim, QStringLiteral("Ctrl+R"), gS);
        bindKey(aSimUpTo, QStringLiteral("Ctrl+Shift+R"), gS);
        bindKey(aShowModel, QStringLiteral("Ctrl+M"), gS);
        bindKey(aShowStock, QStringLiteral("Ctrl+B"), gA);
        (void)gN;
        (void)gG;
    }

    // ================= DOSYA =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Dosya"));
        RibbonGroup *pj = pg->addGroup(QStringLiteral("Proje"));
        pj->addLarge(act(Cmd::Open, QStringLiteral("Başlangıç"), QStringLiteral("Başlangıç ekranı: yeni oturum, son kullanılan dosyalar ve klasörler"),
                         [this] { showStartPage(); }),
                     QStringLiteral("Başlangıç\n"));
        pj->addLarge(aOpenPrj, QStringLiteral("Proje\nAç"));
        pj->addLarge(aSavePrj, QStringLiteral("Projeyi\nKaydet"));
        pj->addLarge(aSavePrjAs, QStringLiteral("Farklı\nKaydet"));
        RibbonGroup *ar = pg->addGroup(QStringLiteral("Arşiv"));
        QAction *aArc = new QAction(art::line(QStringLiteral("package-open")), QStringLiteral("İş Arşivi"), this);
        aArc->setToolTip(QStringLiteral("Müşteri, parça no ve revizyona göre eski işler: ara, aç, önceki kayda dön"));
        connect(aArc, &QAction::triggered, this, [this] { archive::browse(archiveHooks(), this); });
        QAction *aArcSave = new QAction(art::line(QStringLiteral("package")), QStringLiteral("Arşive Kaydet"), this);
        aArcSave->setToolTip(QStringLiteral("Proje, NC kodu ve tezgah kağıdı birlikte arşive yeni kayıt olarak eklenir"));
        connect(aArcSave, &QAction::triggered, this, [this] { archive::saveCurrent(archiveHooks(), this); });
        ar->addLarge(aArc, QStringLiteral("İş\nArşivi"));
        ar->addLarge(aArcSave, QStringLiteral("Arşive\nKaydet"));
        RibbonGroup *g = pg->addGroup(QStringLiteral("Dosya"));
        g->addLarge(aOpen, QStringLiteral("Model\nAç"));
        g->addLarge(aRevise, QStringLiteral("Modeli\nYenile"));
        g->addLarge(aDxf, QStringLiteral("DXF İçe\nAktar"));
        auto *testMenu = new QMenu(this);
        const QStringList names = testPartNames();
        for (int i = 0; i < names.size(); ++i) testMenu->addAction(cmdIcon(Cmd::TestPart), names[i], this, [this, i] {
                if (m_guard && !m_guard->maybeSave()) return;
                m_projectPath.clear();  // yoksa Kaydet açık projenin üstüne yazar
                loadTestPart(i);
                updateWindowTitle();
            });
        QAction *aTest = new QAction(cmdIcon(Cmd::TestPart), QStringLiteral("Test Parçası"), this);
        aTest->setToolTip(QStringLiteral("Hazır test parçası oluştur"));
        g->addLarge(aTest, QStringLiteral("Test\nParçası"), testMenu);
        g->addLarge(aRelief, QStringLiteral("Fotoğraftan\nKabartma"));
        g->addLarge(aSaveStl, QStringLiteral("Modeli\nKaydet"));
        RibbonGroup *o = pg->addGroup(QStringLiteral("Çıktı"));
        o->addLarge(aGcode, QStringLiteral("NC Kodu\nKaydet"));
        RibbonGroup *th = pg->addGroup(QStringLiteral("Görünüm"));
        QAction *aTheme = new QAction(themeSwatch(themes()[0]), QStringLiteral("Tema"), this);
        aTheme->setToolTip(QStringLiteral("Arayüz teması: Açık, Koyu, Mavi, Grafit, Çelik Yeşil. Seçim kalıcıdır."));
        th->addLarge(aTheme, QStringLiteral("Tema\nSeç"), makeThemeMenu());
        RibbonGroup *p = pg->addGroup(QStringLiteral("Program"));
        p->addLarge(aAbout, QStringLiteral("Hakkında\n"));
        p->addLarge(aQuit, QStringLiteral("Çıkış\n"));
    }

    // ================= AYAR =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Parça"));
        RibbonGroup *k = pg->addGroup(QStringLiteral("Kütük"));
        QAction *aStock = act(Cmd::StockSetup, QStringLiteral("Kütük Oluştur"), QStringLiteral("Kütük paylarını ayarla: kütük parçanın etrafına verilen paylarla oluşur"),
                              [this] {
                                  m_setupDock->show();
                                  m_setupDock->raise();
                                  if (auto *sa = m_setupDock->widget()->findChild<QScrollArea *>()) sa->ensureWidgetVisible(m_stockSection);
                                  if (!m_offXY->isEnabled()) return;  // gerçek kütükte pay yok
                                  m_offXY->setFocus();
                                  m_offXY->selectAll();
                              });
        bindKey(aStock, QStringLiteral("Ctrl+K"), QStringLiteral("Ayar"));
        k->addLarge(aStock, QStringLiteral("Kütük\nOluştur"));
        k->addLarge(aShowStock, QStringLiteral("Kütüğü\nGöster"));
        RibbonGroup *z = pg->addGroup(QStringLiteral("Sıfırlama"));
        z->addLarge(act(Cmd::PickPoint, QStringLiteral("Nokta Seç"), QStringLiteral("G54 sıfır noktasını 3D modelde tıklayarak seç"),
                        [this] {
                            m_pickMode = 1;
                            statusBar()->showMessage(QStringLiteral("Sıfır noktası için 3D modelde bir noktaya tıklayın."));
                        }),
                    QStringLiteral("Sıfır\nNoktası Seç"));
        z->addLarge(act(Cmd::RotCenter, QStringLiteral("Dönme Merkezi"), QStringLiteral("Döndürme merkezini 3D modelde seç"),
                        [this] {
                            m_pickMode = 2;
                            statusBar()->showMessage(QStringLiteral("Dönme merkezi için 3D modelde bir noktaya tıklayın."));
                        }),
                    QStringLiteral("Dönme\nMerkezi"));
        RibbonGroup *fxg = pg->addGroup(QStringLiteral("Bağlama"));
        fxg->addLarge(act(Cmd::Fixture, QStringLiteral("Mengene / Bağlama"), QStringLiteral("Parçanın bağlanması: kendi mengenenin ölçüleri, pabuç ya da mıknatıs tabla. Çizim ve çarpışma kontrolü buna göre yapılır"),
                          [this] { fixtureDialog(); }),
                      QStringLiteral("Mengene /\nBağlama"));
        fxg->addLarge(act(Cmd::Rotate, QStringLiteral("Parçayı Çevir"), QStringLiteral("Parçayı çevirip ikinci bağlama ekle (G55): alt yüz ya da yan yüz aynı projede işlenir"),
                          [this] { newSetupDialog(); }),
                      QStringLiteral("Parçayı\nÇevir"));
        fxg->addLarge(act(Cmd::PartCopies, QStringLiteral("Çoklu Parça"), QStringLiteral("Tablaya aynı parçadan birden çok bağla: dizi ya da her parçaya ayrı sıfır (G54 - G59). Her takım bütün parçaları işler"),
                          [this] { layoutDialog(); }),
                      QStringLiteral("Çoklu\nParça"));
        RibbonGroup *t = pg->addGroup(QStringLiteral("Tezgah"));
        auto *machMenu = new QMenu(this);
        QAction *mAct = machMenu->addAction(cmdIcon(Cmd::Machine), m_machine.name + QStringLiteral(" · Mitsubishi M80"));
        mAct->setCheckable(true);
        mAct->setChecked(true);
        machMenu->addSeparator();
        machMenu->addAction(QStringLiteral("Tezgah bilgisi…"), this, [this] {
            QMessageBox::information(this, QStringLiteral("Tezgah"),
                                     QStringLiteral("<b>%1</b><br>Kontrol: Mitsubishi M80<br>Tutucu: BT40 ER32 pens<br>İş mili sınırı: %2 dev/dk<br><br>"
                                                    "İş mili sınırını Ayar panelindeki Oturum bölümünden değiştirebilirsiniz.")
                                         .arg(m_machine.name)
                                         .arg(m_maxRpm));
        });
        machMenu->addAction(QStringLiteral("Tezgah süresi…"), this, &MainWindow::cycleDialog);
        QAction *aMach = new QAction(cmdIcon(Cmd::Machine), QStringLiteral("Tezgah Seç"), this);
        aMach->setToolTip(QStringLiteral("Tezgah ve kontrol ünitesi"));
        t->addLarge(aMach, QStringLiteral("Tezgah\nSeç"), machMenu);
        RibbonGroup *m = pg->addGroup(QStringLiteral("Malzeme"));
        auto *matMenu = new QMenu(this);
        connect(matMenu, &QMenu::aboutToShow, this, [this, matMenu] {
            matMenu->clear();
            const QStringList mats = materialNames();
            for (int i = 0; i < mats.size(); ++i) {
                QAction *a = matMenu->addAction(mats[i], this, [this, i] { m_materialCombo->setCurrentIndex(i); });
                a->setCheckable(true);
                a->setChecked(i == static_cast<int>(m_material));
            }
        });
        QAction *aMat = new QAction(cmdIcon(Cmd::Material), QStringLiteral("Malzeme"), this);
        aMat->setToolTip(QStringLiteral("İş parçası malzemesi: kesme değerleri buna göre önerilir"));
        m->addLarge(aMat, QStringLiteral("Malzeme\nSeç"), matMenu);
        RibbonGroup *pn = pg->addGroup(QStringLiteral("Panel"));
        pn->addLarge(act(Cmd::SetupPanel, QStringLiteral("Ayar Paneli"), QStringLiteral("Soldaki Ayar panelini göster"), [this] {
                         m_setupDock->show();
                         m_setupDock->raise();
                     }),
                     QStringLiteral("Ayar\nPaneli"));
        pn->addLarge(act(Cmd::Help, QStringLiteral("Kısayollar"), QStringLiteral("Tüm kısayol tuşlarını açıklamalarıyla göster (Shift+F1)"), [this] {
                         m_keysDock->show();
                         m_keysDock->raise();
                     }),
                     QStringLiteral("Kısayol\nTuşları"));
        QAction *aWin = new QAction(cmdIcon(Cmd::SetupPanel), QStringLiteral("Pencereler"), this);
        aWin->setToolTip(QStringLiteral("Panelleri aç / kapat: Ayar, Unsurlar, İşlem, NC Kod, Katmanlar, Bilgi Penceresi, Takip"));
        pn->addLarge(aWin, QStringLiteral("Pencereler\n"), makeWindowsMenu());
        pn->addLarge(act(Cmd::FeatMixed, QStringLiteral("Katmanlar"), QStringLiteral("Katmanlar paneli: model, kütük, çizim, unsurlar ve takım yollarını göster / gizle"), [this] {
                         m_layersDock->show();
                         m_layersDock->raise();
                     }),
                     QStringLiteral("Katmanlar\n"));
    }

    // ================= UNSURLAR =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Unsurlar"));
        RibbonGroup *b = pg->addGroup(QStringLiteral("Unsur Bulma"));
        b->addLarge(aFind, QStringLiteral("Unsur\nBul"));
        RibbonGroup *u = pg->addGroup(QStringLiteral("Unsurlar"));
        auto sel = [&](Cmd ic, const QString &text, const QString &tip, std::initializer_list<int> types) {
            std::vector<int> ts(types);
            return act(ic, text, tip, [this, ts] {
                std::fill(m_featSel.begin(), m_featSel.end(), 0);
                for (size_t k = 0; k < m_features.size(); ++k)
                    for (int t : ts)
                        if (m_features[k].type == t) m_featSel[k] = 1;
                updateFeatureSelectionInTree();
                refreshOverlay();
                m_featDock->raise();
                int n = 0;
                for (char c : m_featSel) n += c ? 1 : 0;
                statusBar()->showMessage(n ? QStringLiteral("%1 unsur seçildi. İşleme adımından bu unsurlara işlem ekleyebilirsiniz.").arg(n)
                                           : QStringLiteral("Bu türde unsur yok. Önce Unsur Bul'u çalıştırın."),
                                         6000);
            });
        };
        auto *holeMenu = new QMenu(this);
        holeMenu->addAction(sel(Cmd::FeatHole, QStringLiteral("Tüm delikler"), QStringLiteral("Bütün delikleri seç"), {Feature::Hole}));
        holeMenu->addAction(act(Cmd::FeatHole, QStringLiteral("Boydan boya delikler"), QStringLiteral("Yalnız boydan boya delikleri seç"), [this] {
            for (size_t k = 0; k < m_features.size(); ++k) m_featSel[k] = m_features[k].type == Feature::Hole && m_features[k].through;
            updateFeatureSelectionInTree();
            refreshOverlay();
        }));
        holeMenu->addAction(act(Cmd::FeatHole, QStringLiteral("Kör delikler"), QStringLiteral("Yalnız kör delikleri seç"), [this] {
            for (size_t k = 0; k < m_features.size(); ++k) m_featSel[k] = m_features[k].type == Feature::Hole && !m_features[k].through;
            updateFeatureSelectionInTree();
            refreshOverlay();
        }));
        holeMenu->addSeparator();
        holeMenu->addAction(aAutoDrill);
        holeMenu->addAction(aStratMgr);
        u->addLarge(sel(Cmd::FeatHole, QStringLiteral("Delik"), QStringLiteral("Delik unsurlarını seç"), {Feature::Hole}), QStringLiteral("Delik\n"), holeMenu);
        auto *millMenu = new QMenu(this);
        millMenu->addAction(sel(Cmd::FeatMill, QStringLiteral("Tüm freze unsurları"), QStringLiteral("Cep, boşluk ve adaları seç"),
                                {Feature::Pocket, Feature::Cavity, Feature::Island}));
        millMenu->addAction(sel(Cmd::FeatMill, QStringLiteral("2D cepler"), QStringLiteral("Dik duvarlı cepleri seç"), {Feature::Pocket}));
        millMenu->addAction(sel(Cmd::FeatSurface, QStringLiteral("3D boşluklar"), QStringLiteral("Eğimli / serbest form boşlukları seç"), {Feature::Cavity}));
        millMenu->addAction(sel(Cmd::FeatMixed, QStringLiteral("Adalar"), QStringLiteral("Çevresinden yükselen adaları seç"), {Feature::Island}));
        u->addLarge(sel(Cmd::FeatMill, QStringLiteral("Freze"), QStringLiteral("Freze unsurlarını (cep, boşluk, ada) seç"),
                        {Feature::Pocket, Feature::Cavity, Feature::Island}),
                    QStringLiteral("Freze\n"), millMenu);
        u->addLarge(sel(Cmd::FeatFlat, QStringLiteral("Düz Yüzey"), QStringLiteral("Yukarı bakan düz yüzeyleri seç"), {Feature::Flat}),
                    QStringLiteral("Düz\nYüzey"));
        u->addSmall(sel(Cmd::FeatOpen, QStringLiteral("Açık Freze"), QStringLiteral("Model kenarına açılan cepleri ve dış konturu seç"),
                        {Feature::OpenPocket, Feature::OuterContour}));
        QAction *aGroup = new QAction(cmdIcon(Cmd::FeatGroupHoles), QStringLiteral("Delik Unsurlarını Grupla"), this);
        aGroup->setCheckable(true);
        aGroup->setChecked(m_featOpts.groupSimilarHoles);
        aGroup->setToolTip(QStringLiteral("Aynı çaplı delikler otomatik programda tek işlemde toplanır"));
        connect(aGroup, &QAction::toggled, this, [this](bool on) { m_featOpts.groupSimilarHoles = on; });
        u->addSmall(aGroup);
        RibbonGroup *s = pg->addGroup(QStringLiteral("Seçim"));
        s->addSmall(aRefind);
        s->addSmall(aSelAll);
        s->addSmall(aClearSel);
    }

    // ================= İŞLEME: strateji kartları =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("İşleme"));
        auto cards = [&](RibbonGroup *g, std::initializer_list<std::pair<OpType, const char *>> list) {
            for (auto [ty, name] : list) g->addCard(stratAct(ty, QString::fromUtf8(name)));
        };
        cards(pg->addTab(QStringLiteral("Kaba")),
              {{OpType::Facing, "Yüzey temizleme"}, {OpType::AdaptiveRough, "Kaba işleme"}, {OpType::ZLevelRough, "Z seviye kaba"},
               {OpType::RestRough, "Artık kaba"}, {OpType::PlungeRough, "Çürüterek kaba"}, {OpType::TrochoidalSlot, "Trokoidal kanal"},
               {OpType::Pocket2D, "2D cep"}, {OpType::Contour2D, "2D kontur"}, {OpType::Slot, "Kanal"}});
        cards(pg->addTab(QStringLiteral("Bitirme")),
              {{OpType::ZConstFinish, "Z seviye"}, {OpType::ParallelFinish, "Paralel"}, {OpType::Scallop, "Sabit aralık"},
               {OpType::FloorFinish, "Taban finiş"}, {OpType::CornerClean, "Köşe temizleme"}, {OpType::SpringPass, "Son paso"},
               {OpType::SurfaceForm, "Yüzey formu"}, {OpType::ProjectCurve, "Eğri yansıtma"}, {OpType::ProjectBoundary, "Sınır yansıtma"},
               {OpType::ProjectFlow, "Akış yansıtma"}, {OpType::ProjectCircular, "Daire yansıtma"}, {OpType::Undercut, "Ters açı"}});
        cards(pg->addTab(QStringLiteral("2D")),
              {{OpType::Contour2D, "Kontur"}, {OpType::Pocket2D, "Cep"}, {OpType::Slot, "Kanal"}, {OpType::TrochoidalSlot, "Trokoidal kanal"},
               {OpType::Chamfer2D, "Pah kırma"}, {OpType::Engrave, "Gravür"}, {OpType::TextEngrave, "Yazı"}});
        cards(pg->addTab(QStringLiteral("Delik")),
              {{OpType::Drilling, "Delik"}, {OpType::GunDrill, "Derin delik"}, {OpType::ThreadMill, "Diş frezeleme"}});
        // 4. eksen
        {
            RibbonGroup *g = pg->addTab(QStringLiteral("4 Eksen"));
            auto rotAct = [this](const QIcon &ic, const QString &text, const QString &tip, auto slot) {
                QAction *a = new QAction(ic, text, this);
                a->setToolTip(tip);
                a->setStatusTip(tip);
                connect(a, &QAction::triggered, this, slot);
                return a;
            };
            g->addCard(rotAct(strategyIcon(Pic::RotRough), QStringLiteral("Döner kaba"), QStringLiteral("Kütükten forma, A ekseni döndürülerek yarıçap katmanlarıyla kaba"),
                              [this] { onAddOperation(OpType::RotaryRough); }));
            g->addCard(rotAct(strategyIcon(Pic::RotPocket), QStringLiteral("Döner cep"),
                              QStringLiteral("Silindirdeki göz, cep ve kanallar (kesme topu, merdane) bölge bölge, kenara paralel: hepsi, yalnız içler ya da yalnız dış"),
                              [this] { onAddOperation(OpType::RotaryRough, 1); }));
            g->addCard(rotAct(strategyIcon(Pic::RotFinish), QStringLiteral("Döner bitirme"), QStringLiteral("Sürekli A ile helis (ya da zikzak) bitirme"),
                              [this] { onAddOperation(OpType::RotaryFinish); }));
            g->addCard(rotAct(strategyIcon(Pic::RotIndex), QStringLiteral("Çok yüzlü 3+1"), QStringLiteral("Bir işlemi seçilen A açılarında (ör. 0/90/180/270) tekrarla"),
                              [this] { axis4MultiFace(); }));
            auto *wrapMenu = new QMenu(this);
            for (auto [ty, name] : std::initializer_list<std::pair<OpType, const char *>>{
                     {OpType::Contour2D, "Kontur"}, {OpType::Pocket2D, "Cep"}, {OpType::Slot, "Kanal"}, {OpType::Engrave, "Gravür"}, {OpType::TextEngrave, "Yazı"}})
                wrapMenu->addAction(strategyIcon(opPic(ty), 24), QString::fromUtf8(name) + QStringLiteral(" (silindire sar)…"), this, [this, ty] { axis4Wrap(ty); });
            g->addCard(rotAct(strategyIcon(Pic::RotWrap), QStringLiteral("Silindire sar"), QStringLiteral("Düz çizimdeki kanal / kontur / gravürü silindir yüzeyine sar (A ile)"),
                              [this] { axis4Wrap(OpType::Slot); }),
                       QString(), wrapMenu);
            g->addLarge(act(Cmd::Rotate, QStringLiteral("Seçili İşlemi 4. Eksene Al"),
                            QStringLiteral("Seçili işlemi 4. eksende yap: endeksli A açısında (3+1) ya da çizimi silindire sararak"), [this] { axis4SelectedOp(); }),
                        QStringLiteral("Seçili işlemi\n4. eksene al"));
            g->addLarge(act(Cmd::Machine, QStringLiteral("Döner Tabla Aç"), QStringLiteral("Parça adımı > Kütük: 4. eksen döner tabla ve eksen merkezi"), [this] {
                            ensureRotary();
                            m_ribbon->setCurrentPage(PageSetup);
                        }),
                        QStringLiteral("Döner tabla\nayarı"));
        }
        // Diğer araçlar
        {
            RibbonGroup *g = pg->addTab(QStringLiteral("Araçlar"));
            QAction *aTool = new QAction(cmdIcon(Cmd::ToolLib), QStringLiteral("Depodan Takım Ekle"), this);
            aTool->setToolTip(QStringLiteral("Depodan takımı seçin, T numarasını yazın: eklenen stratejiler bu takımın altına gelir."));
            connect(aTool, &QAction::triggered, this, &MainWindow::pickToolFromStore);
            g->addLarge(aTool, QStringLiteral("Depodan\ntakım ekle"));
            g->addLarge(aToolLib, QStringLiteral("Takım\ndeposu"));
            g->addLarge(aStratMgr, QStringLiteral("Strateji\nyöneticisi"));
            QAction *aTpl = new QAction(art::line(QStringLiteral("layers")), QStringLiteral("İşlem Şablonları"), this);
            aTpl->setToolTip(QStringLiteral("Beğendiğiniz işlemleri ayarlarıyla saklayın, başka parçaya uygulayın"));
            QMenu *tplMenu = makeTemplateMenu();
            connect(aTpl, &QAction::triggered, this, [tplMenu] { tplMenu->popup(QCursor::pos()); });
            g->addLarge(aTpl, QStringLiteral("İşlem\nşablonları"), tplMenu);
            QAction *aCuts = new QAction(art::line(QStringLiteral("star")), QStringLiteral("Kesme Değerlerim"), this);
            aCuts->setToolTip(QStringLiteral("Tezgahta denediğiniz devir ve ilerlemeler: yeni işlemde kendiliğinden gelir"));
            connect(aCuts, &QAction::triggered, this, [this] { cutListDialog(); });
            g->addLarge(aCuts, QStringLiteral("Kesme\ndeğerlerim"));
            g->addLarge(aRelief, QStringLiteral("Fotoğraftan\nkabartma"));
            g->addLarge(act(Cmd::Move, QStringLiteral("Taşı / Döndür / Aynala"),
                            QStringLiteral("Seçili işlemin takım yolunu kopyalarla taşı, merkez etrafında döndür ya da aynala"), [this] { transformSelectedOp(); }),
                        QStringLiteral("İşlemi taşı /\ndöndür"));
            QAction *aEdit = new QAction(art::line(QStringLiteral("scissors")), QStringLiteral("Yolu Düzelt"), this);
            aEdit->setToolTip(QStringLiteral("Seçili işlemin yolunu elle düzelt: paso sil, böl, kırp, geçiş yüksekliğini değiştir"));
            connect(aEdit, &QAction::triggered, this, [this] { editPath(); });
            g->addLarge(aEdit, QStringLiteral("Yolu\ndüzelt"));
        }
        QAction *aFaces = new QAction(art::line(QStringLiteral("mouse-pointer-click")), QStringLiteral("Yüzey Seç"), this);
        aFaces->setToolTip(QStringLiteral("Modelde işlenecek ve korunacak yüzeylere tıklayın; bitirme yalnız seçtiğiniz yerde çalışır"));
        connect(aFaces, &QAction::triggered, this, [this] { m_faces.on ? endFaceSelect() : startFaceSelect(); });
        pg->addSide(aFaces, QStringLiteral("Yüzey seç"));
        pg->addSide(aAutoDrill, QStringLiteral("Unsurları otomatik işle"));
        pg->addSide(aRecompute, QStringLiteral("Tümünü hesapla"));
    }

    // ================= SİMÜLASYON =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Simülasyon"));
        RibbonGroup *g = pg->addGroup(QStringLiteral("Simülasyon"));
        g->addLarge(aSim, QStringLiteral("Tümünü\nsimüle et"));
        g->addLarge(aSimUpTo, QStringLiteral("Seçili\nişleme kadar"));
        g->addLarge(aShowModel, QStringLiteral("Modele\ndön"));
        RibbonGroup *k = pg->addGroup(QStringLiteral("Kontrol"));
        k->addLarge(aRecompute, QStringLiteral("Tümünü\nhesapla"));
    }

    // ================= NC KOD =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("NC Kod"));
        RibbonGroup *e = pg->addGroup(QStringLiteral("Eylemler"));
        e->addLarge(act(Cmd::ToolLib, QStringLiteral("Takımları Düzenle"), QStringLiteral("Takım kütüphanesini düzenle"), &MainWindow::onToolLibrary),
                    QStringLiteral("Takımları\nDüzenle"));
        e->addLarge(act(Cmd::Recompute, QStringLiteral("Optimize"), QStringLiteral("Tüm işlemleri yeniden hesapla ve NC kodu güncelle"), [this] {
                        onRecomputeAll();
                        onGcodePreview();
                    }),
                    QStringLiteral("Optimize\n"));
        e->addLarge(bindKey(act(Cmd::SaveGcode, QStringLiteral("NC Kod Oluştur"), QStringLiteral("G kodunu oluştur ve soldaki NC Kod panelinde göster"),
                                &MainWindow::onGcodePreview),
                            QStringLiteral("F9"), QStringLiteral("NC Kod")),
                    QStringLiteral("NC Kod\nOluştur"));
        e->addLarge(act(Cmd::SaveStl, QStringLiteral("NC Kodu Kaydet"), QStringLiteral("G kodunu dosyaya kaydet (Ctrl+G)"), &MainWindow::onSaveGcode),
                    QStringLiteral("NC Kodu\nKaydet"));
        e->addLarge(bindKey(act(Cmd::ProgramTime, QStringLiteral("Güncel İş Raporu"), QStringLiteral("Takım listesi, işlemler ve süreler"), &MainWindow::onJobReport),
                            QStringLiteral("Ctrl+P"), QStringLiteral("NC Kod")),
                    QStringLiteral("Güncel İş\nRaporu"));
        QAction *aSheet = new QAction(art::line(QStringLiteral("printer")), QStringLiteral("Tezgah Başı Kağıdı"), this);
        aSheet->setToolTip(QStringLiteral("Resim, sıfır yeri, bağlama, takımlar ve süre tek kağıtta: PDF olarak kaydet ya da yazdır"));
        connect(aSheet, &QAction::triggered, this, [this] { setupSheetDialog(); });
        e->addLarge(aSheet, QStringLiteral("Tezgah\nkağıdı"));
        RibbonGroup *w = pg->addGroup(QStringLiteral("Atölye"));
        const auto shop = [this](const QString &icon, const QString &text, const QString &tip, void (MainWindow::*fn)()) {
            QAction *a = new QAction(art::line(icon), text, this);
            a->setToolTip(tip);
            connect(a, &QAction::triggered, this, fn);
            return a;
        };
        w->addLarge(shop(QStringLiteral("coins"), QStringLiteral("Süre ve Maliyet"), QStringLiteral("Parça maliyeti, adet fiyatı ve müşteriye teklif PDF'i"), &MainWindow::costDialog),
                    QStringLiteral("Maliyet\nteklif"));
        w->addLarge(shop(QStringLiteral("clock"), QStringLiteral("Tezgah Süresi"), QStringLiteral("Tezgahın hızları ve ölçülen süreler: tahminler gerçeğe yaklaşır"), &MainWindow::cycleDialog),
                    QStringLiteral("Tezgah\nsüresi"));
        w->addLarge(shop(QStringLiteral("hourglass"), QStringLiteral("Takım Ömrü"), QStringLiteral("Takımların kaç dakika kestiği, sınırı ve kalan parça sayısı"), &MainWindow::toolLifeDialog),
                    QStringLiteral("Takım\nömrü"));
        RibbonGroup *k = pg->addGroup(QStringLiteral("Kontrol"));
        k->addLarge(bindKey(act(Cmd::SetupPanel, QStringLiteral("Seçenekler"), QStringLiteral("Post seçenekleri: tolerans, yay, yüksek hız, firma adı"),
                                &MainWindow::onPostSettings),
                            QStringLiteral("Ctrl+Shift+P"), QStringLiteral("NC Kod")),
                    QStringLiteral("Seçenekler\n"));
        k->addLarge(bindKey(act(Cmd::Simulate, QStringLiteral("NC Kontrol"),
                                QStringLiteral("Yazılan, elle değiştirilen ya da eski bir NC programını oku, çiz, hatalarını bul"), [this] { openNcCheck(); }),
                            QStringLiteral("Ctrl+Shift+K"), QStringLiteral("NC Kod")),
                    QStringLiteral("NC\nKontrol"));
        {
            QAction *a = new QAction(art::line(QStringLiteral("git-compare")), QStringLiteral("NC Karşılaştır"), this);
            a->setToolTip(QStringLiteral("Eski ve yeni program yan yana, değişen yerler renkli"));
            connect(a, &QAction::triggered, this, [this] { compareDialog(); });
            k->addLarge(a, QStringLiteral("NC\nKarşılaştır"));
        }
        {
            QAction *a = new QAction(art::line(QStringLiteral("list-checks")), QStringLiteral("Tezgah Denemeleri"), this);
            a->setToolTip(QStringLiteral("Tezgahta doğrulanmamış kodlar için kısa boşta deneme programları; sonucu işaretlenir"));
            connect(a, &QAction::triggered, this, [this] { trialDialog(); });
            k->addLarge(a, QStringLiteral("Tezgah\ndenemeleri"));
        }
        k->addLarge(act(Cmd::SelectAll, QStringLiteral("Sonuçlar"), QStringLiteral("Kontrol sonuçları: strok, tutucu, işlem uyarıları"),
                        &MainWindow::onCheckResults),
                    QStringLiteral("Sonuçlar\n"));
        k->addLarge(act(Cmd::ClearSel, QStringLiteral("Sonuçları Temizle"), QStringLiteral("NC kod önizlemesini temizle"), [this] {
                        m_ncView->clear();
                        m_ncInfo->setText(QStringLiteral("Önizleme temizlendi."));
                    }),
                    QStringLiteral("Sonuçları\nTemizle"));
    }

    buildModelPage();
    buildEditActions();
    buildShortcutPanel();
    applyTheme(QSettings().value(QStringLiteral("ui/theme"), 0).toInt());
    connect(m_ribbon, &Ribbon::pageChanged, this, &MainWindow::onRibbonPage);
    connect(m_ribbon, &Ribbon::stepClicked, this, [this](int page) {
        if (page == PageModel && !modelActive()) onRibbonPage(page);  // başlangıç ekranından dönüş
        // Simülasyon adımı: her şey hesaplıysa hemen başlar
        if (page != PageSim || m_ops.empty() || m_showingSim) return;
        for (const auto &o : m_ops)
            if (o.dirty) return;
        onSimulate(false);
    });
    m_ribbon->setCurrentPage(PageSetup);
    onRibbonPage(PageSetup);
}

void MainWindow::showRibbonPage(int page) { m_ribbon->setCurrentPage(page); }

// Simülasyon kendi zeminini korur, öteki adımlar sade zeminde
void MainWindow::paintBackground() {
    const bool sim = m_ribbon->currentPage() == PageSim;
    const auto [top, bottom] = sim ? std::pair{currentTheme().view1, currentTheme().view2} : flatView();
    m_viewer->setBackground(top, bottom);
}

void MainWindow::onRibbonPage(int page) {
    if (!m_setupDock) return;
    paintBackground();
    if (page == PageModel) {
        // Modelleme kendi panelleriyle tam ekran çalışır
        for (QDockWidget *o : {m_setupDock, m_featDock, m_opsDock, m_ncDock})
            if (o->isVisible() && !o->isFloating() && !o->visibleRegion().isEmpty()) m_dockWidth[m_dockWide] = o->width();
        for (QDockWidget *o : {m_setupDock, m_featDock, m_opsDock, m_ncDock, m_layersDock, m_keysDock})
            if (o && !o->isFloating()) o->hide();
        m_centerStack->setCurrentIndex(2);
        updateUndoActions();
        return;
    }
    if (modelActive()) {
        m_modeler->accept();
        m_centerStack->setCurrentIndex(1);
        updateUndoActions();
    }
    QDockWidget *d = m_opsDock;
    if (page == PageSetup) d = m_setupDock;
    else if (page == PageFeatures) d = m_featDock;
    else if (page == PageNc) d = m_ncDock;
    // NC Kod adımında panel geniş açılır; elle verilen genişlik o adım için hatırlanır
    const int wide = page == PageNc ? 1 : 0;
    for (QDockWidget *o : {m_setupDock, m_featDock, m_opsDock, m_ncDock})
        if (o->isVisible() && !o->isFloating() && !o->visibleRegion().isEmpty()) m_dockWidth[m_dockWide] = o->width();
    // Solda yalnız adımın paneli durur; ayrılmış (yüzen) paneller yerinde kalır
    for (QDockWidget *o : {m_setupDock, m_featDock, m_opsDock, m_ncDock, m_layersDock, m_keysDock})
        if (o && o != d && !o->isFloating()) o->hide();
    d->show();
    d->raise();
    if (wide != m_dockWide) {
        m_dockWide = wide;
        if (!d->isFloating()) resizeDocks({d}, {m_dockWidth[wide]}, Qt::Horizontal);
    }
    if (page == PageNc && !m_ops.empty()) {
        bool allDone = true;
        for (const auto &op : m_ops) allDone = allDone && !op.dirty;
        if (allDone) onGcodePreview();  // hesaplı ise hemen göster (ağır hesap başlatmaz)
        else m_ncInfo->setText(QStringLiteral("Hesaplanmamış işlem var. <b>NC Kod Oluştur</b> düğmesine basın."));
    }
}

// ============================================================================================
// Sol paneller
// ============================================================================================
void MainWindow::buildSetupPanel() {
    // ---- Ayar ----
    {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(buildAyarWidget());
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 0);
        v->addWidget(scroll, 1);
        m_info = new QLabel;
        m_info->setWordWrap(true);
        m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        m_info->setStyleSheet(QStringLiteral("QLabel { background: palette(alternate-base); border-top: 1px solid palette(mid); padding: 8px 10px; }"));
        v->addWidget(m_info);
        m_setupDock = makeDock(this, QStringLiteral("Parça"), QStringLiteral("setupDock"), w);
    }

    // ---- Unsurlar ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(2, 2, 2, 2);
        QToolBar *tb = panelToolbar();
        tb->addAction(cmdIcon(Cmd::FindFeatures), QStringLiteral("Unsur bul"), this, &MainWindow::onFindFeatures);
        tb->addAction(cmdIcon(Cmd::Refresh), QStringLiteral("Unsurları yeniden bul"), this, [this] {
            recomputeFeatures();
            refreshTree();
            refreshOverlay();
        });
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::SelectAll), QStringLiteral("Tümünü seç"), this, [this] {
            std::fill(m_featSel.begin(), m_featSel.end(), 1);
            updateFeatureSelectionInTree();
            refreshOverlay();
        });
        tb->addAction(cmdIcon(Cmd::FeatHole), QStringLiteral("Delikleri seç"), this, [this] { selectFeatureTypes({Feature::Hole}); });
        tb->addAction(cmdIcon(Cmd::ClearSel), QStringLiteral("Seçimi temizle"), this, [this] {
            std::fill(m_featSel.begin(), m_featSel.end(), 0);
            updateFeatureSelectionInTree();
            refreshOverlay();
        });
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::FeatGroupHoles), QStringLiteral("Delikleri programla (otomatik)"), this, &MainWindow::onAutoDrillHoles);
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::ExpandAll), QStringLiteral("Tümünü aç"), this, [this] { m_featTree->expandAll(); });
        tb->addAction(cmdIcon(Cmd::CollapseAll), QStringLiteral("Tümünü kapat"), this, [this] { m_featTree->collapseAll(); });
        v->addWidget(tb);
        m_featTree = new QTreeWidget;
        m_featTree->setHeaderHidden(true);
        m_featTree->setIconSize(QSize(20, 20));
        m_featTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_featTree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_featTree->setToolTip(QStringLiteral("Unsura tıklayın veya 3D ekranda üstüne tıklayın (Ctrl ile çoklu seçim). Sağ tık: seçili unsurlara işlem ekle."));
        connect(m_featTree, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onFeatureTreeSelection);
        connect(m_featTree, &QTreeWidget::customContextMenuRequested, this,
                [this](const QPoint &p) { showFeatureMenu(m_featTree->viewport()->mapToGlobal(p)); });
        v->addWidget(m_featTree, 1);
        m_featDock = makeDock(this, QStringLiteral("Unsurlar"), QStringLiteral("featDock"), w);
    }

    // ---- İşlemler: takım başlığı, altında işlemleri ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(8, 2, 8, 8);
        v->setSpacing(6);
        auto *head = new QHBoxLayout;
        auto *title = new QLabel(QStringLiteral("İşlemler"));
        title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 15px;").arg(art::condensed()));
        head->addWidget(title);
        head->addStretch(1);
        m_opsTime = new QLabel;
        m_opsTime->setToolTip(QStringLiteral("Toplam tahmini süre, takım değişimleri dahil"));
        head->addWidget(m_opsTime);
        auto *bar = new QWidget;  // panelin başlık çubuğu: ad solda, süre sağda
        bar->setLayout(head);
        head->setContentsMargins(12, 9, 10, 3);
        m_tree = new QTreeWidget;
        oplist::setup(m_tree);
        m_tree->setMinimumHeight(160);
        m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
        connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::onTreeContextMenu);
        connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onTreeSelection);
        connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
            const QVariant v = it->data(0, kRoleOp);
            if (v.isValid()) onEditOperation(v.toInt());
            else if (it->data(0, kRoleTool).isValid()) editProgramTool(it->data(0, kRoleTool).toInt());
        });
        v->addWidget(m_tree, 1);
        auto *add = new QPushButton(art::line(QStringLiteral("plus")), QStringLiteral("Depodan takım ekle"));
        add->setToolTip(QStringLiteral("Takım deposundan takım seç ve T numarasını ver. Yeni işlemler bu takımın altına gelir."));
        add->setAutoDefault(false);
        add->setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: 1px solid palette(mid); padding: 5px; } QPushButton:hover { background: palette(highlight); }"));
        connect(add, &QPushButton::clicked, this, &MainWindow::pickToolFromStore);
        v->addWidget(add);
        m_opsFoot = new QLabel;
        m_opsFoot->setWordWrap(true);
        m_opsFoot->setStyleSheet(QStringLiteral("color: palette(dark); font-size: 13px;"));
        v->addWidget(m_opsFoot);
        m_opsDock = makeDock(this, QStringLiteral("İşlemler"), QStringLiteral("opsDock"), w);
        m_opsDock->setTitleBarWidget(bar);
    }

    // ---- NC Kod önizleme ----
    {
        m_ncPanel = new NcPanel;
        m_ncPanel->setControl(QStringLiteral("Mitsubishi M80"));
        m_ncView = m_ncPanel->view();
        m_ncInfo = m_ncPanel->info();
        m_ncView->setPlaceholderText(QStringLiteral("NC kod burada görünecek.\n\nİşleme adımından işlem ekleyin, sonra NC Kod adımında\n\"NC Kod Oluştur\" düğmesine basın."));
        connect(m_ncPanel->refresh(), &QToolButton::clicked, this, &MainWindow::onGcodePreview);
        connect(m_ncPanel->save(), &QPushButton::clicked, this, &MainWindow::onSaveGcode);
        connect(m_ncPanel->options(), &QPushButton::clicked, this, &MainWindow::onPostSettings);
        connect(m_ncPanel, &NcPanel::copied, this, [this] { statusBar()->showMessage(QStringLiteral("NC kod panoya kopyalandı."), 3000); });
        connect(m_ncPanel, &NcPanel::linePicked, this, &MainWindow::onNcLine);
        connect(m_ncPanel, &NcPanel::closed, this, &MainWindow::clearNcLine);
        m_ncDock = makeDock(this, QStringLiteral("NC Kod"), QStringLiteral("ncDock"), m_ncPanel);
    }

    for (QDockWidget *d : {m_setupDock, m_featDock, m_opsDock, m_ncDock}) addDockWidget(Qt::LeftDockWidgetArea, d);
    tabifyDockWidget(m_setupDock, m_featDock);
    tabifyDockWidget(m_featDock, m_opsDock);
    tabifyDockWidget(m_opsDock, m_ncDock);
    resizeDocks({m_setupDock}, {330}, Qt::Horizontal);
    m_setupDock->raise();
}

// ---- İşlem listesi: takım başlığı (kRoleTool), altında o takımın işlemleri (kRoleOp) ----
void MainWindow::markStaleRest() {
    for (size_t k = 0; k < m_ops.size(); ++k) {
        Operation &o = m_ops[k];
        if (o.dirty || o.type != OpType::RestRough || o.p.restSource != 1) continue;
        o.dirty = std::any_of(m_ops.begin(), m_ops.begin() + static_cast<std::ptrdiff_t>(k), [](const Operation &q) { return q.dirty; }) ||
                  QString::fromLatin1(pathsKey(m_ops, k).toHex()) != o.p.restKey;
    }
}

void MainWindow::refreshTree() {
    markStaleRest();
    {
        const QSignalBlocker block(m_tree);
        m_tree->clear();
        std::vector<const Operation *> list;
        bool allDone = true;
        for (const auto &o : m_ops) {
            list.push_back(&o);
            allDone = allDone && !o.dirty;
        }
        m_opsTime->setText(m_ops.empty() ? QString()
                                         : QStringLiteral("Süre <b>%1%2</b>").arg(oplist::shortTime(estimateProgramSeconds(list, m_machine) + extraPartSeconds(false)), allDone ? QString() : QStringLiteral("+")));
        QString foot = QStringLiteral("%1 · G%3 %2").arg(materialNames().value(static_cast<int>(m_material)), originDescription()).arg(m_setups[size_t(m_setup)].wcs);
        if (m_stock.rotary) foot += QStringLiteral(" · 4 eksen");
        if (!m_drawing.empty()) foot += QStringLiteral(" · Çizim: %1 (%2 eleman)").arg(m_drawing.name).arg(m_drawing.items.size());
        m_opsFoot->setText(foot);

        auto toolNode = [&](int number) {
            auto *g = new QTreeWidgetItem(m_tree);
            QString name = QStringLiteral("programda yok");
            QIcon icon = cmdIcon(Cmd::ToolLib);
            for (const Tool &tl : m_tools.tools)
                if (tl.number == number) {
                    name = QStringLiteral("Ø%1 %2").arg(QString::number(tl.diameter, 'g', 6), toolTypeName(tl.type).toLower());
                    icon = toolTypeIcon(tl.type, 24);
                }
            g->setText(0, name);
            g->setIcon(0, icon);
            g->setData(0, oplist::RoleKind, int(oplist::Tool));
            g->setData(0, oplist::RoleTag, QStringLiteral("T%1").arg(number));
            g->setData(0, oplist::RoleActive, number == m_activeTool);
            g->setData(0, kRoleTool, number);
            g->setToolTip(0, toolLabel(m_tools, number) + QStringLiteral("\nTıklayın: bu takımı seçer; yeni stratejiler bunun altına eklenir\nÇift tık: takımı düzenle, T numarasını değiştir"));
            return g;
        };
        QTreeWidgetItem *group = nullptr;
        int groupTool = -1;
        for (int i = 0; i < static_cast<int>(m_ops.size()); ++i) {
            const Operation &op = m_ops[static_cast<size_t>(i)];
            if (op.p.toolNumber != groupTool || !group) {
                group = toolNode(op.p.toolNumber);
                groupTool = op.p.toolNumber;
            }
            auto *it = new QTreeWidgetItem(group, {op.name});
            it->setIcon(0, strategyIcon(opPic(op.type), 32));
            it->setData(0, kRoleOp, i);
            it->setData(0, oplist::RoleKind, int(oplist::Op));
            it->setData(0, oplist::RoleTag, QStringLiteral("%1.").arg(i + 1));
            it->setData(0, oplist::RoleState, int(op.queued && runningJob() == op.job ? oplist::Busy : op.queued ? oplist::Waiting : op.dirty ? oplist::Dirty : op.warnings.isEmpty() ? oplist::Ready : oplist::Warning));
            QString tip = QStringLiteral("%1 (%2)").arg(op.name, op.typeName());
            if (op.queued) tip += QStringLiteral("\nArka planda hesaplanıyor, bu sırada çalışmaya devam edebilirsiniz");
            else if (op.dirty) tip += QStringLiteral("\nHesaplanmadı: Tümünü hesapla ya da F5");
            else if (!op.path.moves.empty()) {
                const double sec = estimateSeconds(op.path, op.p, m_machine);
                it->setData(0, oplist::RoleRight, oplist::shortTime(sec));
                tip += QStringLiteral("\nSüre %1 · kesme %2 mm · %3 hareket").arg(oplist::shortTime(sec)).arg(op.path.feedLength(), 0, 'f', 0).arg(op.path.moves.size());
            }
            for (const QString &w : op.warnings) tip += QStringLiteral("\nUyarı: ") + w;
            it->setToolTip(0, tip);
            if (i == m_selectedOp) it->setSelected(true);
        }
        // Seçilmiş ama henüz işlemi olmayan takım: sonda bekler
        bool activeUsed = false;
        for (const auto &o : m_ops) activeUsed = activeUsed || o.p.toolNumber == m_activeTool;
        auto hint = [&](QTreeWidgetItem *it, const QString &t) {
            it->setText(0, t);
            it->setData(0, oplist::RoleKind, int(oplist::Hint));
            it->setFlags(Qt::ItemIsEnabled);
        };
        if (m_activeTool > 0 && !activeUsed) hint(new QTreeWidgetItem(toolNode(m_activeTool)), QStringLiteral("Yukarıdan bir strateji seçin, bu takımın altına eklenir."));
        if (m_ops.empty() && m_activeTool <= 0)
            hint(new QTreeWidgetItem(m_tree), QStringLiteral("Henüz işlem yok. Depodan takım ekleyip T numarasını verin, sonra yukarıdan strateji seçin."));
        m_tree->expandAll();
    }
    bool ready = !m_ops.empty();
    for (const auto &o : m_ops) ready = ready && !o.dirty;
    m_ribbon->setStepDone(PageSetup, modelBounds().valid);
    m_ribbon->setStepDone(PageFeatures, !m_features.empty());
    m_ribbon->setStepDone(PageMachining, ready);
    refreshFeatureTree();
    refreshComponents();
}

void MainWindow::refreshFeatureTree() {
    if (!m_featTree) return;
    const QSignalBlocker block(m_featTree);
    m_featTree->clear();
    if (m_features.empty()) {
        auto *it = new QTreeWidgetItem(m_featTree, {m_mesh.empty() ? QStringLiteral("Model yok: Dosya menüsünden model açın")
                                                                   : QStringLiteral("Unsur bulunmadı: Unsur Bul'u çalıştırın")});
        it->setForeground(0, QColor(120, 128, 140));
        return;
    }
    auto *root = new QTreeWidgetItem(m_featTree, {QStringLiteral("%1 · %2 unsur").arg(m_mesh.name).arg(m_features.size())});
    root->setIcon(0, cmdIcon(Cmd::Part));
    const std::pair<Feature::Type, const char *> groups[] = {
        {Feature::Hole, "Delikler"}, {Feature::StepBore, "Delik havuz ve havşaları"},     {Feature::Pocket, "Cepler"},         {Feature::Cavity, "3D boşluklar"},
        {Feature::Island, "Adalar"},      {Feature::OpenPocket, "Açık cepler"}, {Feature::Flat, "Düz yüzeyler"},
        {Feature::OuterContour, "Dış kontur"}};
    for (const auto &g : groups) {
        QTreeWidgetItem *gi = nullptr;
        for (size_t k = 0; k < m_features.size(); ++k) {
            if (m_features[k].type != g.first) continue;
            if (!gi) {
                gi = new QTreeWidgetItem(root, {QString::fromUtf8(g.second)});
                gi->setIcon(0, cmdIcon(featureIcon(g.first)));
                gi->setFlags(gi->flags() & ~Qt::ItemIsSelectable);
            }
            auto *it = new QTreeWidgetItem(gi, {QStringLiteral("%1. %2").arg(k + 1).arg(m_features[k].describe())});
            it->setIcon(0, cmdIcon(featureIcon(m_features[k].type)));
            it->setData(0, kRoleFeat, static_cast<int>(k));
            if (k < m_featSel.size() && m_featSel[k]) it->setSelected(true);
        }
        if (gi) gi->setText(0, gi->text(0) + QStringLiteral(" (%1)").arg(gi->childCount()));
    }
    m_featTree->expandAll();
}

void MainWindow::onTreeSelection() {
    const auto sel = m_tree->selectedItems();
    int idx = -1;
    for (QTreeWidgetItem *it : sel) {
        if (it->data(0, kRoleOp).isValid()) idx = it->data(0, kRoleOp).toInt();
        else if (it->data(0, kRoleTool).isValid()) {
            const int t = it->data(0, kRoleTool).toInt();
            if (t == m_activeTool) continue;
            m_activeTool = t;
            // Ağaç hemen yenilenirse çift tık (takımı düzenle) kaybolur: yenileme çift tık süresi kadar bekler
            QTimer::singleShot(QApplication::doubleClickInterval() + 50, this, [this, t] {
                if (m_activeTool != t) return;
                m_activeTool = 0;
                setActiveTool(t);
            });
        }
    }
    if (idx == m_selectedOp) return;
    m_selectedOp = idx;
    if (idx >= 0 && !m_featSel.empty()) {
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        const QSignalBlocker b(m_featTree);
        m_featTree->clearSelection();
    }
    refreshOverlay();
    updateInfo();
}

void MainWindow::onFeatureTreeSelection() {
    std::vector<char> fs(m_features.size(), 0);
    for (QTreeWidgetItem *it : m_featTree->selectedItems())
        if (it->data(0, kRoleFeat).isValid()) {
            const int f = it->data(0, kRoleFeat).toInt();
            if (f >= 0 && f < static_cast<int>(fs.size())) fs[static_cast<size_t>(f)] = 1;
        }
    if (fs == m_featSel) return;
    m_featSel = fs;
    if (m_selectedOp >= 0) {
        m_selectedOp = -1;
        const QSignalBlocker b(m_tree);
        m_tree->clearSelection();
    }
    refreshOverlay();
    updateInfo();
}

void MainWindow::updateFeatureSelectionInTree() {
    if (m_featTree) {
        const QSignalBlocker block(m_featTree);
        for (QTreeWidgetItemIterator it(m_featTree); *it; ++it) {
            const QVariant v = (*it)->data(0, kRoleFeat);
            if (!v.isValid()) continue;
            const int f = v.toInt();
            (*it)->setSelected(f >= 0 && f < static_cast<int>(m_featSel.size()) && m_featSel[static_cast<size_t>(f)]);
        }
    }
    {
        const QSignalBlocker block(m_tree);
        m_tree->clearSelection();
    }
    m_selectedOp = -1;
    updateInfo();
}

void MainWindow::selectFeatureTypes(std::initializer_list<int> types) {
    for (size_t k = 0; k < m_features.size(); ++k) {
        bool on = false;
        for (int t : types) on = on || m_features[k].type == t;
        m_featSel[k] = on;
    }
    updateFeatureSelectionInTree();
    refreshOverlay();
}

void MainWindow::showFeatureMenu(const QPoint &globalPos) {
    QMenu menu(this);
    const std::vector<int> sel = selectedFeatures();
    QMenu *sub = menu.addMenu(strategyIcon(Pic::Pocket, 32), sel.empty() ? QStringLiteral("İşlem ekle (unsur seçilmedi: tüm parça)")
                                                                          : QStringLiteral("Seçili %1 unsura işlem ekle").arg(sel.size()));
    populateStrategyMenu(sub, nullptr);
    menu.addAction(cmdIcon(Cmd::FeatGroupHoles), QStringLiteral("Delikleri programla (otomatik)"), this, &MainWindow::onAutoDrillHoles);
    menu.addSeparator();
    menu.addAction(cmdIcon(Cmd::FeatHole), QStringLiteral("Tüm delikleri seç"), this, [this] { selectFeatureTypes({Feature::Hole}); });
    menu.addAction(cmdIcon(Cmd::ClearSel), QStringLiteral("Seçimi temizle"), this, [this] {
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });
    menu.exec(globalPos);
}

// ---- Takım seçimi (önce takım, sonra strateji) ----
void MainWindow::setActiveTool(int number) {
    if (number == m_activeTool) return;
    m_activeTool = number;
    refreshTree();
    if (number > 0)
        statusBar()->showMessage(QStringLiteral("Seçili takım: %1. Eklenen stratejiler bu takımın altına gelir.").arg(toolLabel(m_tools, number)), 8000);
    else
        statusBar()->showMessage(QStringLiteral("Takım seçimi otomatik: her strateji için uygun takım önerilir."), 6000);
}

// ---- NC KOD ----
void MainWindow::onGcodePreview() {
    if (!m_ncView) return;
    if (m_ops.empty() && m_setups.size() < 2) {
        m_ncView->clear();
        m_ncInfo->setText(QStringLiteral("İşlem yok. İşleme adımından takım seçip strateji ekleyin."));
        return;
    }
    const QString base = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
    QString code;
    QStringList warnings;
    if (!generateGcode(code, warnings, base)) {
        m_ncInfo->setText(QStringLiteral("Hesap iptal edildi."));
        return;
    }
    warnings << toollife::warnings(toolUses(), partsPerCycle());
    m_ncView->setPlainText(code);
    {
        // İşlemlerin koddaki yeri: başlık satırları sırayla aranır
        std::vector<NcMark> marks;
        const QStringList lines = code.split(QLatin1Char('\n'));
        int at = 0;
        m_ncTo = int(lines.size());
        // Birden çok bağlama: yalnız etkin bağlamanın bölümü 3B ekranla eşleşir
        for (int i = 0; m_postAllSetups && m_setups.size() > 1 && i < int(lines.size()); ++i) {
            if (!lines[i].startsWith(QStringLiteral("(*** BAGLAMA "))) continue;
            const int no = lines[i].mid(13).section(QLatin1Char(':'), 0, 0).toInt();
            if (no == m_setup + 1) at = i;
            else if (no > m_setup + 1) { m_ncTo = i; break; }
        }
        // Çoklu parçada işlemlerin gövdesi M30'dan sonraki altprogramlarda: orası 3B ekranla eşleşmez
        if (m_setups[size_t(m_setup)].layout.parts() > 1)
            if (const int end = int(lines.indexOf(QStringLiteral("M30"), at)); end >= 0) m_ncTo = std::min(m_ncTo, end);
        m_ncFrom = at;
        for (int i = 0; i < int(m_ops.size()); ++i) {
            const int l = int(lines.indexOf(ncOpHeader(m_ops[size_t(i)]), at));
            if (l < 0) continue;
            marks.push_back({l, i, m_ops[size_t(i)].name});
            at = l + 1;
        }
        m_ncPanel->setMarks(std::move(marks));
    }
    clearNcLine();
    refreshTree();
    std::vector<const Operation *> list;
    for (const auto &o : m_ops) list.push_back(&o);
    if (m_postAllSetups)
        for (const MillSetup &st : m_setups)
            for (const auto &o : st.ops) list.push_back(&o);
    QString info = QStringLiteral("<b>%1 satır</b> · %2 işlem · süre %3")
                       .arg(code.count('\n'))
                       .arg(list.size())
                       .arg(formatDuration(estimateProgramSeconds(list, m_machine) + extraPartSeconds(m_postAllSetups)));
    if (!warnings.isEmpty())
        info += QStringLiteral("<br><span style='color:#c05000'><b>Uyarılar:</b><br>• %1</span>").arg(warnings.join(QStringLiteral("<br>• ")));
    m_ncInfo->setText(info);
    m_ncDock->show();
    m_ncDock->raise();
}

// Koddaki satır: takım o satırın sonundaki yerinde gösterilir (3 eksen; simülasyon açıkken karışmaz)
void MainWindow::onNcLine(int line) {
    if (m_showingSim || m_player || !m_ncPanel->isVisible()) return;
    if (line < m_ncFrom || line >= m_ncTo) { clearNcLine(); return; }  // başka bağlamanın satırı
    const int oi = m_ncPanel->opAt(line);
    const Tool *t = nullptr;
    if (oi >= 0 && oi < int(m_ops.size()))
        for (const Tool &x : m_tools.tools)
            if (x.number == m_ops[size_t(oi)].p.toolNumber) t = &x;
    const NcPosition pos = ncPositionAt(m_ncView->toPlainText(), line);
    clearNcLine();
    if (!t || !pos.hasX || !pos.hasY || !pos.hasZ) return;
    const auto n = [](double v) { return QString::number(v, 'f', 3); };
    QList<QPair<QString, QString>> rows = {{QStringLiteral("İşlem"), QStringLiteral("%1. %2").arg(oi + 1).arg(m_ops[size_t(oi)].name)},
                                           {QStringLiteral("Konum"), QStringLiteral("X %1  Y %2  Z %3").arg(n(pos.x), n(pos.y), n(pos.z))}};
    if (std::abs(pos.a) > 1e-9) rows.push_back({QStringLiteral("A açısı"), n(pos.a)});
    m_viewCard->hide();
    m_ncToolShown = true;
    m_simCard->setInfo(SimCard::Plain, QStringLiteral("Satır %1").arg(line + 1), rows);
    if (std::abs(pos.a) > 1e-9) return;  // parça dönmüş durumda: takım modelin üstünde yanlış yerde görünür
    const Bounds mb = modelBounds();
    const QVector3D p = QVector3D(float(pos.x), float(pos.y), float(pos.z)) + (mb.valid ? m_stock.originPoint(mb) : QVector3D());
    m_viewer->setToolMesh(toolAssemblyMesh(*t));
    m_viewer->setToolTransform(QMatrix4x4());
    m_viewer->setToolPosition(p);
    setTrackPosition(p, QStringLiteral("NC kod satırı %1").arg(line + 1));
}

void MainWindow::clearNcLine() {
    if (!m_ncToolShown) return;
    m_ncToolShown = false;
    if (m_player) return;
    m_viewer->setToolMesh(Mesh());
    m_simCard->hide();
    updateViewCard();
}

void MainWindow::onPostSettings() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("NC Kod Seçenekleri (Mitsubishi M80)"));
    dlg.setWindowIcon(cmdIcon(Cmd::SaveGcode));
    auto *form = new QFormLayout(&dlg);
    auto *pic = new QLabel;
    pic->setPixmap(cmdIcon(Cmd::SaveGcode).pixmap(48, 48));
    form->addRow(pic, new QLabel(QStringLiteral("G kodu çıkışının ayarları.\nDeğerler bir sonraki açılışta da geçerli kalır.")));
    auto *tolSpin = new QDoubleSpinBox;
    tolSpin->setDecimals(3);
    tolSpin->setRange(0, 0.1);
    tolSpin->setSingleStep(0.005);
    tolSpin->setValue(m_postTolerance);
    tolSpin->setSuffix(QStringLiteral(" mm"));
    tolSpin->setSpecialValueText(QStringLiteral("Kapalı (her nokta)"));
    tolSpin->setToolTip(QStringLiteral("Aynı doğrudaki noktalar tek G1'de birleşir, yaya oturanlar G2/G3 olur.\n"
                                       "Yol, hesaplanan noktalardan en fazla bu kadar sapar. Önerilen 0.01 mm."));
    form->addRow(QStringLiteral("G-code toleransı"), tolSpin);
    auto *arcChk = new QCheckBox(QStringLiteral("Yayları G2/G3 olarak yaz"));
    arcChk->setChecked(m_postArcs);
    form->addRow(QString(), arcChk);
    auto *hsChk = new QCheckBox(QStringLiteral("Yüksek hız modu (G5 P10000)"));
    hsChk->setChecked(m_postHighSpeed);
    hsChk->setToolTip(QStringLiteral("Mitsubishi M80 yüksek hızlı yüksek hassasiyet kontrolü. Takım değişiminden sonra açılır, değişimden önce G5 P0 ile kapanır.\n"
                                     "Makinenizde bu opsiyon yoksa alarm verir; emin değilseniz kapalı bırakın."));
    form->addRow(QString(), hsChk);
    auto *a4 = new QLabel(QStringLiteral("<b>4. eksen (A)</b>"));
    form->addRow(a4);
    auto *clampChk = new QCheckBox(QStringLiteral("A freni: endekste sık, dönmeden bırak"));
    clampChk->setChecked(m_postAClamp);
    clampChk->setToolTip(QStringLiteral("Döner tablanın fren (kelepçe) M kodları. Makinenizin kılavuzundaki kodları girin; yoksa kapalı bırakın."));
    form->addRow(QString(), clampChk);
    auto *clampOn = new QLineEdit(m_postAClampOn), *clampOff = new QLineEdit(m_postAClampOff);
    auto *clampRow = new QHBoxLayout;
    clampRow->addWidget(new QLabel(QStringLiteral("Sık")));
    clampRow->addWidget(clampOn);
    clampRow->addWidget(new QLabel(QStringLiteral("Bırak")));
    clampRow->addWidget(clampOff);
    form->addRow(QStringLiteral("Fren kodları"), clampRow);
    auto *invChk = new QCheckBox(QStringLiteral("Sürekli A hareketinde G93 ters zaman ilerlemesi"));
    invChk->setChecked(m_postInverseTime);
    invChk->setToolTip(QStringLiteral("M80'de G93: her blok F = 1/süre (dk). A ve XYZ birlikte tam hesaplanan sürede biter, yüzey hızı sabit kalır.\n"
                                      "Kapalıysa G94 ile her blokta düzeltilmiş F yazılır (her kontrolde çalışır)."));
    form->addRow(QString(), invChk);
    auto *shopEdit = new QLineEdit(m_shopName);
    shopEdit->setPlaceholderText(QStringLiteral("Program başlığına yazılır (boş bırakılabilir)"));
    form->addRow(QStringLiteral("Firma adı"), shopEdit);
    auto *tplBtn = new QPushButton(QStringLiteral("Program başı, takım değişimi ve son satırları…"));
    tplBtn->setAutoDefault(false);
    connect(tplBtn, &QPushButton::clicked, this, &MainWindow::postTemplateDialog);
    form->addRow(QString(), tplBtn);
    auto *allChk = new QCheckBox(QStringLiteral("Bütün bağlamaları tek programa yaz (arada M00)"));
    allChk->setChecked(m_postAllSetups);
    allChk->setToolTip(QStringLiteral("Açık: G54 ve G55 işlemleri art arda, arada takım yukarı çıkar, tabla öne gelir ve M00 ile durur.\n"
                                      "Kapalı: yalnız ekrandaki bağlamanın programı yazılır."));
    form->addRow(QString(), allChk);
    auto *chkSave = new QCheckBox(QStringLiteral("Kaydetmeden önce kodu denetle (çarpma, dalma, bozuk satır)"));
    chkSave->setChecked(ncsave::enabled());
    chkSave->setToolTip(QStringLiteral("Program yazdığı kodu geri okur, talaş kaldırmayı parçayla karşılaştırır.\nSorun bulursa dosyayı kaydetmeden önce sorar."));
    form->addRow(QString(), chkSave);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    dlg.setMinimumWidth(520);
    if (dlg.exec() != QDialog::Accepted) return;
    m_postTolerance = tolSpin->value();
    m_postArcs = arcChk->isChecked();
    m_postHighSpeed = hsChk->isChecked();
    m_postAClamp = clampChk->isChecked();
    m_postAClampOn = clampOn->text().trimmed().toUpper();
    m_postAClampOff = clampOff->text().trimmed().toUpper();
    m_postInverseTime = invChk->isChecked();
    m_shopName = shopEdit->text();
    m_postAllSetups = allChk->isChecked();
    ncsave::setEnabled(chkSave->isChecked());
    QSettings st;
    st.setValue(QStringLiteral("post/allSetups"), m_postAllSetups);
    st.setValue(QStringLiteral("post/tolerance"), m_postTolerance);
    st.setValue(QStringLiteral("post/arcs"), m_postArcs);
    st.setValue(QStringLiteral("post/highSpeed"), m_postHighSpeed);
    st.setValue(QStringLiteral("post/aClamp"), m_postAClamp);
    st.setValue(QStringLiteral("post/aClampOn"), m_postAClampOn);
    st.setValue(QStringLiteral("post/aClampOff"), m_postAClampOff);
    st.setValue(QStringLiteral("post/inverseTime"), m_postInverseTime);
    st.setValue(QStringLiteral("post/shopName"), m_shopName);
    if (!m_ncView->toPlainText().isEmpty()) onGcodePreview();
}

void MainWindow::onJobReport() {
    const Bounds mb = modelBounds();
    std::vector<const Operation *> list;
    for (const auto &o : m_ops) list.push_back(&o);
    auto v3 = [](const QVector3D &v) { return QStringLiteral("%1 × %2 × %3 mm").arg(v.x(), 0, 'f', 1).arg(v.y(), 0, 'f', 1).arg(v.z(), 0, 'f', 1); };
    QString h = QStringLiteral("<h2>Güncel İş Raporu</h2><table cellpadding=3>");
    h += QStringLiteral("<tr><td><b>Parça</b></td><td>%1</td></tr>").arg(m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("-") : m_drawing.name) : m_mesh.name);
    if (mb.valid) {
        h += QStringLiteral("<tr><td><b>Model</b></td><td>%1</td></tr>").arg(v3(mb.size()));
        h += QStringLiteral("<tr><td><b>Kütük</b></td><td>%1</td></tr>").arg(v3(m_stock.box(mb).size()));
    }
    h += QStringLiteral("<tr><td><b>G%2</b></td><td>%1</td></tr>").arg(originDescription()).arg(m_setups[size_t(m_setup)].wcs);
    h += QStringLiteral("<tr><td><b>Malzeme</b></td><td>%1</td></tr>").arg(materialNames().value(static_cast<int>(m_material)));
    h += QStringLiteral("<tr><td><b>Tezgah</b></td><td>%1 · Mitsubishi M80</td></tr>").arg(m_machine.name);
    if (!m_ops.empty()) h += QStringLiteral("<tr><td><b>Toplam süre</b></td><td>%1</td></tr>").arg(formatDuration(estimateProgramSeconds(list, m_machine) + extraPartSeconds(false)));
    h += QStringLiteral("</table><h3>Takım listesi</h3><table border=1 cellspacing=0 cellpadding=3><tr><th>T</th><th>Takım</th><th>Taşma</th></tr>");
    std::vector<int> used;
    for (const auto &o : m_ops)
        if (std::find(used.begin(), used.end(), o.p.toolNumber) == used.end()) used.push_back(o.p.toolNumber);
    for (int t : used) {
        double stick = 0;
        for (const Tool &tl : m_tools.tools)
            if (tl.number == t) stick = tl.stickout;
        h += QStringLiteral("<tr><td>T%1</td><td>%2</td><td>%3 mm</td></tr>").arg(t).arg(toolLabel(m_tools, t)).arg(stick, 0, 'f', 0);
    }
    h += QStringLiteral("</table><h3>İşlemler</h3><table border=1 cellspacing=0 cellpadding=3><tr><th>#</th><th>İşlem</th><th>T</th><th>Durum</th></tr>");
    for (size_t i = 0; i < m_ops.size(); ++i) {
        const Operation &o = m_ops[i];
        h += QStringLiteral("<tr><td>%1</td><td>%2</td><td>T%3</td><td>%4</td></tr>")
                 .arg(i + 1)
                 .arg(o.name)
                 .arg(o.p.toolNumber)
                 .arg(o.dirty ? QStringLiteral("hesaplanmadı") : o.warnings.isEmpty() ? QStringLiteral("hazır") : o.warnings.join(QStringLiteral("<br>")));
    }
    h += QStringLiteral("</table>");
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Güncel İş Raporu"));
    dlg.resize(640, 560);
    auto *v = new QVBoxLayout(&dlg);
    auto *tb = new QTextBrowser;
    tb->setHtml(h);
    v->addWidget(tb);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    QPushButton *copy = bb->addButton(QStringLiteral("Panoya kopyala"), QDialogButtonBox::ActionRole);
    copy->setAutoDefault(false);
    bb->button(QDialogButtonBox::Close)->setDefault(true);
    connect(copy, &QPushButton::clicked, &dlg, [tb] { QApplication::clipboard()->setText(tb->toPlainText()); });
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    dlg.exec();
}

void MainWindow::onCheckResults() {
    QStringList res;
    const Bounds mb = modelBounds();
    if (mb.valid) {
        const QString fit = m_stock.checkFits(mb, m_machine);
        if (!fit.isEmpty()) res << QStringLiteral("Kütük: ") + fit;
    }
    std::vector<const Operation *> list;
    for (const auto &o : m_ops) list.push_back(&o);
    res << checkMachineTravel(list, m_tools, m_machine);
    for (size_t i = 0; i < m_ops.size(); ++i) {
        if (m_ops[i].dirty) res << QStringLiteral("%1. %2: hesaplanmadı").arg(i + 1).arg(m_ops[i].name);
        for (const QString &w : m_ops[i].warnings) res << QStringLiteral("%1. %2: %3").arg(i + 1).arg(m_ops[i].name, w);
    }
    m_ncInfo->setText(res.isEmpty() ? QStringLiteral("<span style='color:#2a8a3a'><b>Kontrol tamam:</b> strok, tutucu ve işlem kontrollerinde sorun yok.</span>")
                                    : QStringLiteral("<span style='color:#c05000'><b>Kontrol sonuçları (%1):</b><br>• %2</span>")
                                          .arg(res.size())
                                          .arg(res.join(QStringLiteral("<br>• "))));
    m_ncDock->show();
    m_ncDock->raise();
}

// ---- Temalar ----
QMenu *MainWindow::makeThemeMenu() {
    auto *menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        const auto &list = themes();
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            QAction *a = menu->addAction(themeSwatch(list[size_t(i)]), list[size_t(i)].name, this, [this, i] { applyTheme(i); });
            a->setToolTip(list[size_t(i)].description);
            a->setCheckable(true);
            a->setChecked(i == m_theme);
        }
    });
    return menu;
}

void MainWindow::applyTheme(int index) {
    const auto &list = themes();
    if (index < 0 || index >= static_cast<int>(list.size())) index = 0;
    m_theme = index;
    const Theme &t = list[size_t(index)];
    applyAppTheme(t);
    m_ribbon->setColors(flatColors());
    refreshFlat(this);
    paintBackground();
    if (m_modeler) m_modeler->applyColors();
    refreshOverlay();
    QSettings().setValue(QStringLiteral("ui/theme"), index);
    // Panellerin palette() başvurulu stilleri yeni renklerle yeniden çizilsin
    for (QWidget *w : findChildren<QWidget *>())
        if (!w->styleSheet().isEmpty()) w->setStyleSheet(w->styleSheet());
    statusBar()->showMessage(QStringLiteral("Tema: %1").arg(t.name), 3000);
}
