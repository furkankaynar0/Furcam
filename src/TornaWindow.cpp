// FurCam Torna: ana pencere, şerit ve .tcam proje dosyası
#include "DialogUndo.h"
#include "UndoWatch.h"
#include "Guide.h"
#include "BugReport.h"
#include "SetupSheet.h"
#include "BackupMenu.h"
#include "DialogCheck.h"
#include "TornaWindow.h"
#include "ToolLifeDialog.h"
#include "Updater.h"
#include "NcCheckDialog.h"
#include "RecentFiles.h"

#include "CadImport.h"
#include "CrashGuard.h"
#include "LatheDialogs.h"
#include "LatheAutoDialog.h"
#include "LatheProject.h"
#include "LatheWorkspace.h"
#include "ProjectGuard.h"
#include "ProjectIO.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "Art.h"
#include "Theme.h"
#include "Viewer.h"

#include <QTreeWidget>
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDockWidget>
#include <QToolBar>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QJsonArray>
#include <QLabel>
#include <QCursor>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

using lathe::OpKind;

namespace {
const QString kTcamFilter = QStringLiteral("FurCam Torna projesi (*.tcam)");
const QString kOpenFilter = QStringLiteral("FurCam Torna projesi (*.tcam);;Eski FurCAM projesi, torna işi (*.fcam)");
// Adımlar FurCam Freze ile aynı düzende
enum Page { PageFile, PageSetup, PageFeatures, PageMachining, PageSim, PageNc };

QDockWidget *makeDock(QMainWindow *w, const QString &title, const QString &name, QWidget *content) {
    auto *dock = new QDockWidget(title, w);
    dock->setObjectName(name);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    makeFlat(dock);
    return dock;
}

// Sol panelin ait olduğu şerit sekmesi
int pageForPanel(int panel) {
    switch (panel) {
    case LatheWorkspace::PanelSetup: case LatheWorkspace::PanelTools: return PageSetup;
    case LatheWorkspace::PanelFeatures: return PageFeatures;
    case LatheWorkspace::PanelNc: return PageNc;
    default: return PageMachining;
    }
}
}  // namespace

TornaWindow::TornaWindow(QWidget *parent) : QMainWindow(parent) {
    setAppModule(AppModule::Lathe);
    applyAppTheme(savedTheme());  // parçalar kurulmadan önce: yazı tipi ve renkler hepsine ulaşsın
    resize(1500, 950);
    // FurCam Freze düzeni: şerit üstte, solda sekmeli paneller (Ayar / Unsurlar / İşlem / Takımlar / NC Kod), ortada görünüm
    m_ribbon = new Ribbon(this);
    setMenuWidget(m_ribbon);
    m_lathe = new LatheWorkspace;
    setCentralWidget(m_lathe);
    setDockNestingEnabled(false);
    {
        struct D { int panel; QString title, name; };
        const D ds[] = {{LatheWorkspace::PanelSetup, QStringLiteral("Parça"), QStringLiteral("tornaSetupDock")},
                        {LatheWorkspace::PanelFeatures, QStringLiteral("Unsurlar"), QStringLiteral("tornaFeatDock")},
                        {LatheWorkspace::PanelOps, QStringLiteral("İşlemler"), QStringLiteral("tornaOpsDock")},
                        {LatheWorkspace::PanelTools, QStringLiteral("Takımlar"), QStringLiteral("tornaToolsDock")},
                        {LatheWorkspace::PanelNc, QStringLiteral("NC Kod"), QStringLiteral("tornaNcDock")}};
        QDockWidget *prev = nullptr;
        for (const D &d : ds) {
            QDockWidget *dock = makeDock(this, d.title, d.name, m_lathe->panel(d.panel));
            m_docks[d.panel] = dock;
            if (d.panel == LatheWorkspace::PanelOps) dock->setTitleBarWidget(m_lathe->opsHeader());
            addDockWidget(Qt::LeftDockWidgetArea, dock);
            if (prev) tabifyDockWidget(prev, dock);
            prev = dock;
            const int panel = d.panel;
            connect(dock, &QDockWidget::visibilityChanged, this, [this, panel](bool vis) {
                if (vis) m_lathe->setCurrentPanel(panel);
            });
        }
        resizeDocks({m_docks[LatheWorkspace::PanelSetup]}, {330}, Qt::Horizontal);
        m_docks[LatheWorkspace::PanelSetup]->raise();
    }
    connect(m_lathe, &LatheWorkspace::panelRequested, this, [this](int panel) { raisePanel(panel); });
    connect(m_lathe, &LatheWorkspace::message, this, [this](const QString &t) { statusBar()->showMessage(t, 8000); });
    connect(m_lathe, &LatheWorkspace::changed, this, [this] {
        if (m_loading) return;
        ++m_changeNo;
        if (m_modified) return;
        m_modified = true;
        updateWindowTitle();
    });
    connect(m_lathe, &LatheWorkspace::undoChanged, this, &TornaWindow::updateUndoActions);
    m_lathe->cadSource = [this] { return std::pair{m_cadData, m_cadSuffix}; };
    m_lathe->setCadSource = [this](const QByteArray &d, const QString &s) {
        m_cadData = d;
        m_cadSuffix = s;
    };
    new UndoWatch(this, [this] { m_lathe->settleUndo(); });
    makeFlat(statusBar());
    buildGuard();
    buildRibbon();
    updateUndoActions();
    applyTheme(QSettings().value(QStringLiteral("ui/theme"), 0).toInt());
    connect(m_ribbon, &Ribbon::pageChanged, this, &TornaWindow::onRibbonPage);
    connect(m_ribbon, &Ribbon::stepClicked, this, [this](int page) {
        // Simülasyon adımı: her şey hesaplıysa hemen başlar
        if (page != PageSim || m_lathe->job().ops.empty()) return;
        for (const auto &o : m_lathe->job().ops)
            if (o.dirty) return;
        m_lathe->startSimulation();
    });
    connect(m_lathe, &LatheWorkspace::changed, this, &TornaWindow::updateSteps);
    updateSteps();
    m_ribbon->setCurrentPage(PageSetup);
    onRibbonPage(PageSetup);
    updateWindowTitle();
    statusBar()->showMessage(QStringLiteral("FurCam Torna: SMEC SL 2500M / Fanuc 0i-TF Plus"), 5000);
}

void TornaWindow::showRibbonPage(int page) { m_ribbon->setCurrentPage(page); }

void TornaWindow::raisePanel(int panel) {
    QDockWidget *d = m_docks[std::clamp(panel, 0, int(LatheWorkspace::PanelCount) - 1)];
    if (!d) return;
    for (QDockWidget *o : m_docks)  // solda tek panel durur; ayrılmış paneller yerinde kalır
        if (o && o != d && !o->isFloating()) o->hide();
    d->show();
    d->raise();
    m_lathe->setCurrentPanel(panel);
    // şerit sekmesi panele uysun (FurCam Freze gibi)
    const int pg = pageForPanel(panel);
    if (m_ribbon->currentPage() != PageFile && m_ribbon->currentPage() != pg && !(m_ribbon->currentPage() == PageSim && pg == PageMachining)) {
        m_syncPage = true;
        m_ribbon->setCurrentPage(pg);
        m_syncPage = false;
    }
}

// Simülasyon kendi zeminini korur, öteki adımlar sade zeminde
void TornaWindow::paintBackground() {
    const bool sim = m_ribbon->currentPage() == PageSim;
    const auto [top, bottom] = sim ? std::pair{currentTheme().view1, currentTheme().view2} : flatView();
    m_lathe->setViewColors(top, bottom);
}

void TornaWindow::onRibbonPage(int page) {
    updateSteps();
    paintBackground();
    if (m_syncPage || page == PageFile) return;
    // sekmenin paneli öne gelir; o sekmeye ait bir panel zaten öndeyse o kalır (ör. AYAR'da Takımlar)
    const int cur = m_lathe->currentPanel();
    int panel = LatheWorkspace::PanelOps;
    if (pageForPanel(cur) == page) panel = cur;
    else if (page == PageSetup) panel = LatheWorkspace::PanelSetup;
    else if (page == PageFeatures) panel = LatheWorkspace::PanelFeatures;
    else if (page == PageNc) panel = LatheWorkspace::PanelNc;
    raisePanel(panel);
    if (page == PageNc && (m_lathe->ncText().isEmpty() || m_lathe->ncStale()) && !m_lathe->job().ops.empty()) m_lathe->generateNc();
}

void TornaWindow::updateSteps() {
    const lathe::Job &j = m_lathe->job();
    bool ready = !j.ops.empty();
    for (const auto &o : j.ops) ready = ready && !o.dirty;
    m_ribbon->setStepDone(PageSetup, j.profile.valid());
    m_ribbon->setStepDone(PageFeatures, m_lathe->featureCount() > 0);
    m_ribbon->setStepDone(PageMachining, ready);
    m_ribbon->setStepDone(PageNc, !m_lathe->ncText().isEmpty());
}

void TornaWindow::updateWindowTitle() {
    QString t = QStringLiteral("FurCam Torna %1").arg(QApplication::applicationVersion());
    if (!m_projectPath.isEmpty()) t = QFileInfo(m_projectPath).fileName() + (m_modified ? QStringLiteral(" *") : QString()) + QStringLiteral(" - ") + t;
    else if (m_modified) t = QStringLiteral("Adsız * - ") + t;
    setWindowTitle(t);
    m_ribbon->setFileName((m_projectPath.isEmpty() ? (m_modified ? QStringLiteral("Adsız") : QString()) : QFileInfo(m_projectPath).fileName()) + (m_modified ? QStringLiteral(" *") : QString()));
}

// ============================================================================
// Şerit
// ============================================================================
void TornaWindow::buildRibbon() {
    buildFilePage();
    buildLathePage();
    buildQuickAccess();
}

void TornaWindow::buildQuickAccess() {
    m_ribbon->setModuleName(QStringLiteral("Torna"));
    QToolBar *qa = m_ribbon->quickAccess();
    QAction *save = qa->addAction(cmdIcon(Cmd::SaveStl), QString());
    save->setToolTip(QStringLiteral("Projeyi kaydet (Ctrl+S)"));
    connect(save, &QAction::triggered, this, [this] { onSaveProject(false); });
    auto undoAct = [this, qa](const QString &icon, const QString &text, const QKeySequence &key, auto fn) {
        auto *a = new QAction(art::line(icon), text, this);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
        qa->addAction(a);
        return a;
    };
    m_aUndo = undoAct(QStringLiteral("undo-2"), QStringLiteral("Geri al"), QKeySequence(QStringLiteral("Ctrl+Z")), [this] { m_lathe->undo(); });
    m_aRedo = undoAct(QStringLiteral("redo-2"), QStringLiteral("Yinele"), QKeySequence(QStringLiteral("Ctrl+Y")), [this] { m_lathe->redo(); });
    m_aRedo->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Y")), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    auto *gear = new QToolButton;
    gear->setIcon(art::line(QStringLiteral("settings")));
    gear->setToolTip(QStringLiteral("Tema, paneller, tezgah / post ayarları"));
    gear->setPopupMode(QToolButton::InstantPopup);
    gear->setProperty("noArrow", true);
    auto *gm = new QMenu(gear);
    QAction *themeSub = gm->addAction(art::line(QStringLiteral("palette")), QStringLiteral("Tema"));
    themeSub->setMenu(makeThemeMenu());
    Viewer::makeRealAction(gm);
    QMenu *panels = gm->addMenu(art::line(QStringLiteral("panel-left")), QStringLiteral("Paneller"));
    const std::pair<int, QString> ps[] = {{LatheWorkspace::PanelSetup, QStringLiteral("Parça")}, {LatheWorkspace::PanelFeatures, QStringLiteral("Unsurlar")},
                                          {LatheWorkspace::PanelOps, QStringLiteral("İşlemler")}, {LatheWorkspace::PanelTools, QStringLiteral("Programdaki takımlar")},
                                          {LatheWorkspace::PanelNc, QStringLiteral("NC Kod")}};
    for (const auto &[panel, name] : ps) panels->addAction(name, this, [this, panel = panel] { raisePanel(panel); });
    gm->addMenu(m_guard->makeMenu(gear));
    gm->addMenu(backup::makeMenu(this, gear));
    gm->addSeparator();
    gm->addAction(cmdIcon(Cmd::Machine), QStringLiteral("Tezgah / post ayarları…"), this, [this] { m_lathe->postSettingsDialog(); });
    gm->addAction(art::line(QStringLiteral("star")), QStringLiteral("Kesme değerlerim…"), this, [this] { m_lathe->cutListDialog(); });
    QAction *help = gm->addAction(art::line(QStringLiteral("circle-help")), QStringLiteral("Kılavuz"), this, [this] {
        guide::open(this, QLatin1Char('T'), m_ribbon->currentPage(), [this] { openSampleJob(); });
    });
    help->setShortcut(QKeySequence(QStringLiteral("F1")));
    addAction(help);
    gm->addAction(art::line(QStringLiteral("triangle-alert")), QStringLiteral("Hata bildir…"), this, [this] {
        const bool any = m_lathe->job().profile.valid() || !m_lathe->job().ops.empty();
        bugreport::open(this, QStringLiteral("FurCam Torna"), QStringLiteral("tcam"), any ? m_guard->hooks().writer() : std::function<bool(const QString &)>());
    });
    gm->addSeparator();
    auto *updater = new Updater(this);
    updater->addTo(gm);
    updater->startQuietly();
    gm->addAction(cmdIcon(Cmd::About), QStringLiteral("Hakkında"), this, [this] { onAbout(); });
    gear->setMenu(gm);
    qa->addWidget(gear);
}

void TornaWindow::buildFilePage() {
    auto act = [this](Cmd icon, const QString &text, const QString &tip, const QString &key, auto fn) {
        auto *a = new QAction(cmdIcon(icon), text, this);
        a->setToolTip(key.isEmpty() ? tip : tip + QStringLiteral(" (") + key + QStringLiteral(")"));
        a->setStatusTip(a->toolTip());
        if (!key.isEmpty()) {
            a->setShortcut(QKeySequence(key));
            addAction(a);
        }
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Dosya"));
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Proje"));
        g->addLarge(act(Cmd::Session, QStringLiteral("Yeni"), QStringLiteral("Yeni torna projesi (tezgah ayarları kalır, takım listesi boş başlar)"), QStringLiteral("Ctrl+N"),
                        [this] { if (maybeSave()) newProject(); }),
                    QStringLiteral("Yeni\nProje"));
        g->addLarge(act(Cmd::Open, QStringLiteral("Proje Aç"),
                        QStringLiteral("Kaydedilmiş torna projesini aç (.tcam): model, takımlar, işlemler, takım yolları, unsurlar, NC kod"),
                        QStringLiteral("Ctrl+O"), [this] { onOpenProject(); }),
                    QStringLiteral("Proje\nAç"));
        g->addLarge(act(Cmd::SaveStl, QStringLiteral("Projeyi Kaydet"),
                        QStringLiteral("Her şey tek dosyada (.tcam): model, kütük, ayar, takımlar, işlemler, takım yolları, unsurlar, post ayarları, NC kod"),
                        QStringLiteral("Ctrl+S"), [this] { onSaveProject(false); }),
                    QStringLiteral("Projeyi\nKaydet"));
        g->addLarge(act(Cmd::SaveStl, QStringLiteral("Farklı Kaydet"), QStringLiteral("Projeyi yeni bir .tcam dosyasına kaydet"), QStringLiteral("Ctrl+Shift+S"),
                        [this] { onSaveProject(true); }),
                    QStringLiteral("Farklı\nKaydet"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Arşiv"));
        auto *arc = new QAction(art::line(QStringLiteral("package-open")), QStringLiteral("İş Arşivi"), this);
        arc->setToolTip(QStringLiteral("Müşteri, parça no ve revizyona göre eski işler: ara, aç, önceki kayda dön"));
        connect(arc, &QAction::triggered, this, [this] { archive::browse(archiveHooks(), this); });
        auto *put = new QAction(art::line(QStringLiteral("package")), QStringLiteral("Arşive Kaydet"), this);
        put->setToolTip(QStringLiteral("Proje, NC kodu ve tezgah kağıdı birlikte arşive yeni kayıt olarak eklenir"));
        connect(put, &QAction::triggered, this, [this] { archive::saveCurrent(archiveHooks(), this); });
        g->addLarge(arc, QStringLiteral("İş\nArşivi"));
        g->addLarge(put, QStringLiteral("Arşive\nKaydet"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Parça"));
        g->addLarge(act(Cmd::Open, QStringLiteral("Model Aç"), QStringLiteral("STEP / IGES / STL parça aç ve dönme profilini çıkar"), QStringLiteral("Ctrl+M"),
                        [this] { onOpenModel(); }),
                    QStringLiteral("Model\nAç"));
        g->addLarge(act(Cmd::ImportDxf, QStringLiteral("DXF / DWG Aç"), QStringLiteral("2D çizimden (yarım profil veya tam kesit) torna profili"), QStringLiteral("Ctrl+I"),
                        [this] { onOpenDrawing(); }),
                    QStringLiteral("Çizim\nAç"));
        g->addLarge(act(Cmd::TestPart, QStringLiteral("Örnek Mil"), QStringLiteral("Deneme için kademeli, delikli, dişli örnek mil"), QString(), [this] {
                        m_cadData.clear();
                        m_cadSuffix.clear();
                        m_lathe->loadTestPart();
                        m_ribbon->setCurrentPage(PageSetup);
                    }),
                    QStringLiteral("Örnek\nMil"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Çıktı"));
        g->addLarge(act(Cmd::SaveGcode, QStringLiteral("NC Kodu Kaydet"), QStringLiteral("Fanuc 0i-TF Plus NC kodunu dosyaya kaydet"), QStringLiteral("Ctrl+G"),
                        [this] { m_lathe->saveNc(); }),
                    QStringLiteral("NC Kodu\nKaydet"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Görünüm"));
        auto *aTheme = new QAction(themeSwatch(themes()[0]), QStringLiteral("Tema"), this);
        aTheme->setToolTip(QStringLiteral("Arayüz teması: Açık, Koyu, Mavi, Grafit, Çelik Yeşil. Seçim kalıcıdır."));
        g->addLarge(aTheme, QStringLiteral("Tema\nSeç"), makeThemeMenu());
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Program"));
        g->addLarge(act(Cmd::About, QStringLiteral("Hakkında"), QStringLiteral("FurCam Torna hakkında"), QString(), [this] { onAbout(); }), QStringLiteral("Hakkında\n"));
        g->addLarge(act(Cmd::Exit, QStringLiteral("Çıkış"), QStringLiteral("Programı kapat"), QStringLiteral("Ctrl+Q"), [this] { close(); }), QStringLiteral("Çıkış\n"));
    }
}

void TornaWindow::buildLathePage() {
    auto act = [this](const QIcon &icon, const QString &text, const QString &tip, auto fn) {
        auto *a = new QAction(icon, text, this);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        connect(a, &QAction::triggered, this, fn);
        return a;
    };
    auto opAct = [this](OpKind k, const QString &text) {
        auto *a = new QAction(latheOpIcon(k, 32), text, this);
        a->setToolTip(lathe::opKindName(k) + QStringLiteral(": yeni torna işlemi ekler (seçili işlemin altına)"));
        a->setStatusTip(a->toolTip());
        connect(a, &QAction::triggered, this, [this, k] { m_lathe->addOperation(k); });
        return a;
    };
    QAction *aCalc = act(cmdIcon(Cmd::Recompute), QStringLiteral("Hesapla"), QStringLiteral("Tüm torna işlemlerini yeniden hesapla (F5)"),
                         [this] { m_lathe->computeAll(); });
    aCalc->setShortcut(QKeySequence(QStringLiteral("F5")));
    addAction(aCalc);
    QAction *aSim = act(cmdIcon(Cmd::Simulate), QStringLiteral("Simüle Et"), QStringLiteral("Talaş kaldırma simülasyonu (çarpışma ve parçaya dalma kontrolü) (Ctrl+R)"),
                        [this] { m_lathe->startSimulation(); });
    aSim->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    addAction(aSim);
    QAction *aPost = act(cmdIcon(Cmd::Machine), QStringLiteral("Tezgah"), QStringLiteral("SMEC SL 2500M / Fanuc 0i-TF Plus post ayarları"),
                         [this] { m_lathe->postSettingsDialog(); });
    QAction *aStore = act(cmdIcon(Cmd::ToolLib), QStringLiteral("Takım Deposu"),
                          QStringLiteral("Torna takım deposu: ISO standart tutucu ve uçlar. Seçtiğiniz takım Takım No / Ofset ile programa eklenir"),
                          [this] { m_lathe->addFromLibrary(); });
    QAction *aTurret = act(cmdIcon(Cmd::FeatTurn), QStringLiteral("Programdaki Takımlar"), QStringLiteral("Bu programa eklenen takımlar"), [this] { m_lathe->editTools(); });
    QAction *a3d = act(cmdIcon(Cmd::ViewIso), QStringLiteral("3D Görünüm"), QStringLiteral("2D kesit ile 3D gölgeli görünüm arasında geç"),
                       [this] { m_lathe->set3D(!m_lathe->is3D()); });
    QAction *aFind = act(cmdIcon(Cmd::FindFeatures), QStringLiteral("Unsur Bul"),
                         QStringLiteral("Parçanın işlenebilecek yerlerini unsur olarak bul: torna profili, ön / arka yüzey, kanal, diş, iç çap, eksen deliği, C ekseni delikleri"),
                         [this] { m_lathe->findFeatures(true); });

    QAction *aAuto = act(cmdIcon(Cmd::FindFeatures), QStringLiteral("Unsur İşle"),
                         QStringLiteral("Bulunan unsurlardan bütün işlemleri kurallarla kendiliğinden hazırla: alın, delik, kaba, bitirme, kanal, C ekseni, kesme"),
                         [this] { m_lathe->autoProgram(true); });

    // ================= AYAR =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Parça"));
        {
            RibbonGroup *g = pg->addGroup(QStringLiteral("Parça"));
            g->addLarge(act(cmdIcon(Cmd::Open), QStringLiteral("Model Aç"), QStringLiteral("STEP / IGES / STL parça aç ve dönme profilini çıkar"),
                            [this] { onOpenModel(); }),
                        QStringLiteral("Model\nAç"));
            g->addLarge(act(cmdIcon(Cmd::ImportDxf), QStringLiteral("DXF / DWG Aç"), QStringLiteral("2D çizimden (yarım profil veya tam kesit) torna profili"),
                            [this] { onOpenDrawing(); }),
                        QStringLiteral("Çizim\nAç"));
            g->addLarge(act(cmdIcon(Cmd::TestPart), QStringLiteral("Örnek Mil"), QStringLiteral("Deneme için kademeli, delikli, dişli örnek mil"), [this] {
                            m_cadData.clear();
                            m_cadSuffix.clear();
                            m_lathe->loadTestPart();
                        }),
                        QStringLiteral("Örnek\nMil"));
            g->addLarge(a3d, QStringLiteral("2D /\n3D"));
        }
        {
            RibbonGroup *g = pg->addGroup(QStringLiteral("Kütük"));
            g->addLarge(act(cmdIcon(Cmd::StockSetup), QStringLiteral("Kütük"), QStringLiteral("Çubuk çapı, boyu, alın payı, bağlama boyu"),
                            [this] { m_lathe->showTab(LatheWorkspace::PanelSetup); }),
                        QStringLiteral("Kütük\nAyarı"));
        }
        {
            RibbonGroup *g = pg->addGroup(QStringLiteral("Takım"));
            g->addLarge(aStore, QStringLiteral("Takım\nDeposu"));
            g->addLarge(aTurret, QStringLiteral("Programdaki\nTakımlar"));
        }
        {
            RibbonGroup *g = pg->addGroup(QStringLiteral("Tezgah"));
            g->addLarge(aPost, QStringLiteral("Tezgah\nAyarı"));
        }
        {
            RibbonGroup *g = pg->addGroup(QStringLiteral("Panel"));
            g->addLarge(act(cmdIcon(Cmd::SetupPanel), QStringLiteral("Ayar Paneli"), QStringLiteral("Soldaki Ayar panelini öne getir"),
                            [this] { raisePanel(LatheWorkspace::PanelSetup); }),
                        QStringLiteral("Ayar\nPaneli"));
        }
    }

    // ================= UNSURLAR =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Unsurlar"));
        RibbonGroup *g = pg->addGroup(QStringLiteral("Unsur"));
        g->addLarge(aFind, QStringLiteral("Unsur\nBul"));
        g->addLarge(aAuto, QStringLiteral("Unsur\nİşle"));
        g->addLarge(act(cmdIcon(Cmd::FeatTurn), QStringLiteral("Unsurlar"), QStringLiteral("Bulunan unsurlar paneli"),
                        [this] { raisePanel(LatheWorkspace::PanelFeatures); }),
                    QStringLiteral("Unsur\nPaneli"));
        RibbonGroup *g2 = pg->addGroup(QStringLiteral("Görünüm"));
        g2->addLarge(act(cmdIcon(Cmd::ViewIso), QStringLiteral("3D Görünüm"), QStringLiteral("2D kesit ile 3D gölgeli görünüm arasında geç"),
                         [this] { m_lathe->set3D(!m_lathe->is3D()); }),
                     QStringLiteral("2D /\n3D"));
    }

    // ================= İŞLEME: strateji kartları =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("İşleme"));
        auto cards = [&](const QString &tab, std::initializer_list<std::pair<OpKind, const char *>> list) {
            RibbonGroup *g = pg->addTab(tab);
            for (auto [k, name] : list) g->addCard(opAct(k, QString::fromUtf8(name)));
        };
        cards(QStringLiteral("Dış"),
              {{OpKind::Face, "Alın tornalama"}, {OpKind::RoughOD, "Kaba tornalama"}, {OpKind::FinishOD, "Finish tornalama"}, {OpKind::GrooveOD, "Kaba kanal"},
               {OpKind::FinishGroove, "Finish kanal"}, {OpKind::ThreadOD, "Diş (G76)"}, {OpKind::Part, "Kesme"}, {OpKind::StraightTurn, "Düz tornalama"},
               {OpKind::WaveTurn, "Dalgaformu"}, {OpKind::RoughProfile, "Kaba profil"}, {OpKind::ThreadProfile, "Diş profili"},
               {OpKind::FaceGrooveRough, "Yan kaba kanal"}, {OpKind::FaceGrooveFinish, "Yan finish kanal"}, {OpKind::Knurl, "Tırtıl"}, {OpKind::Polygon, "Poligon"}});
        cards(QStringLiteral("İç"), {{OpKind::RoughID, "İç kaba"}, {OpKind::FinishID, "İç bitirme"}, {OpKind::GrooveID, "İç kanal"}, {OpKind::ThreadID, "İç diş"}, {OpKind::KeySlot, "Kama kanalı"}});
        cards(QStringLiteral("Delik"), {{OpKind::CenterDrill, "Punta"}, {OpKind::Drill, "Delme"}, {OpKind::Tap, "Kılavuz"}});
        cards(QStringLiteral("C ekseni"),
              {{OpKind::CDrillAxial, "Alından delik"}, {OpKind::CDrillRadial, "Yandan delik"}, {OpKind::CTapAxial, "Alından kılavuz"}, {OpKind::CTapRadial, "Yandan kılavuz"}, {OpKind::CMillFace, "Alından freze"}, {OpKind::CMillSide, "Yandan freze"}});
        RibbonGroup *g = pg->addTab(QStringLiteral("Araçlar"));
        g->addLarge(aStore, QStringLiteral("Takım\ndeposu"));
        g->addLarge(aTurret, QStringLiteral("Programdaki\ntakımlar"));
        g->addLarge(aPost, QStringLiteral("Tezgah\nayarı"));
        QAction *aTpl = new QAction(art::line(QStringLiteral("layers")), QStringLiteral("İşlem Şablonları"), this);
        aTpl->setToolTip(QStringLiteral("Beğendiğiniz işlemleri ayarlarıyla saklayın, başka parçaya uygulayın"));
        QMenu *tplMenu = m_lathe->makeTemplateMenu(this);
        connect(aTpl, &QAction::triggered, this, [tplMenu] { tplMenu->popup(QCursor::pos()); });
        g->addLarge(aTpl, QStringLiteral("İşlem\nşablonları"), tplMenu);
        QAction *aCuts = new QAction(art::line(QStringLiteral("star")), QStringLiteral("Kesme Değerlerim"), this);
        aCuts->setToolTip(QStringLiteral("Tezgahta denediğiniz kesme hızı ve ilerlemeler: yeni işlemde kendiliğinden gelir"));
        connect(aCuts, &QAction::triggered, this, [this] { m_lathe->cutListDialog(); });
        g->addLarge(aCuts, QStringLiteral("Kesme\ndeğerlerim"));
        g->addLarge(a3d, QStringLiteral("2D / 3D\ngörünüm"));
        pg->addSide(aFind, QStringLiteral("Unsur bul"));
        pg->addSide(aAuto, QStringLiteral("Unsur işle"));
        pg->addSide(aCalc, QStringLiteral("Tümünü hesapla"));
    }

    // ================= SİMÜLASYON =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Simülasyon"));
        RibbonGroup *g = pg->addGroup(QStringLiteral("Simülasyon"));
        g->addLarge(aSim, QStringLiteral("Simüle\net"));
        g->addLarge(act(cmdIcon(Cmd::ShowModel), QStringLiteral("Simülasyonu Kapat"), QStringLiteral("Simülasyonu kapat, parçaya dön"), [this] { m_lathe->closeSimulation(); }),
                    QStringLiteral("Parçaya\ndön"));
        RibbonGroup *k = pg->addGroup(QStringLiteral("Görünüm"));
        k->addLarge(a3d, QStringLiteral("2D / 3D\ngörünüm"));
        k->addLarge(aCalc, QStringLiteral("Tümünü\nhesapla"));
    }

    // ================= NC KOD =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("NC Kod"));
        {
            RibbonGroup *g = pg->addGroup(QStringLiteral("Eylemler"));
            g->addLarge(act(cmdIcon(Cmd::FeatTurn), QStringLiteral("Takımları Düzenle"), QStringLiteral("Bu programa eklenen takımlar"), [this] { m_lathe->editTools(); }),
                        QStringLiteral("Takımları\nDüzenle"));
            g->addLarge(act(cmdIcon(Cmd::Simulate), QStringLiteral("Simüle Et"), aSim->toolTip(), [this] { m_lathe->startSimulation(); }),
                        QStringLiteral("Simüle\nEt"));
            g->addLarge(act(cmdIcon(Cmd::SaveGcode), QStringLiteral("NC Kod"), QStringLiteral("Fanuc 0i-TF Plus NC kodunu oluştur"),
                            [this] { m_lathe->generateNc(); raisePanel(LatheWorkspace::PanelNc); }),
                        QStringLiteral("NC Kod\nOluştur"));
            g->addLarge(act(cmdIcon(Cmd::SaveStl), QStringLiteral("NC Kaydet"), QStringLiteral("Torna NC kodunu dosyaya kaydet"), [this] { m_lathe->saveNc(); }),
                        QStringLiteral("NC Kodu\nKaydet"));
            g->addLarge(act(cmdIcon(Cmd::SaveStl), QStringLiteral("Projeyi Kaydet"), QStringLiteral("Tüm torna işini .tcam dosyasına kaydet (Ctrl+S)"),
                            [this] { onSaveProject(false); }),
                        QStringLiteral("Projeyi\nKaydet"));
        }
        {
            QAction *aSheet = new QAction(art::line(QStringLiteral("printer")), QStringLiteral("Tezgah Başı Kağıdı"), this);
            aSheet->setToolTip(QStringLiteral("Resim, sıfır yeri, bağlama, takımlar ve süre tek kağıtta: PDF olarak kaydet ya da yazdır"));
            connect(aSheet, &QAction::triggered, this, [this] { m_lathe->setupSheetDialog(m_projectPath); });
            RibbonGroup *g = pg->addGroup(QStringLiteral("Kontrol"));
            g->addLarge(aSheet, QStringLiteral("Tezgah\nkağıdı"));
            g->addLarge(act(cmdIcon(Cmd::Machine), QStringLiteral("Seçenekler"), aPost->toolTip(), [this] { m_lathe->postSettingsDialog(); }),
                        QStringLiteral("Seçenekler\n"));
            g->addLarge(act(cmdIcon(Cmd::Simulate), QStringLiteral("NC Kontrol"), QStringLiteral("Yazılan, elle değiştirilen ya da eski bir NC programını oku, çiz, hatalarını bul"),
                            [this] { m_lathe->openNcCheck(); }),
                        QStringLiteral("NC\nKontrol"));
            {
                QAction *a = new QAction(art::line(QStringLiteral("git-compare")), QStringLiteral("NC Karşılaştır"), this);
                a->setToolTip(QStringLiteral("Eski ve yeni program yan yana, değişen yerler renkli"));
                connect(a, &QAction::triggered, this, [this] { m_lathe->compareDialog(); });
                g->addLarge(a, QStringLiteral("NC\nKarşılaştır"));
            }
        {
            QAction *a = new QAction(art::line(QStringLiteral("list-checks")), QStringLiteral("Tezgah Denemeleri"), this);
            a->setToolTip(QStringLiteral("Tezgahta doğrulanmamış kodlar için kısa boşta deneme programları; sonucu işaretlenir"));
            connect(a, &QAction::triggered, this, [this] { m_lathe->trialDialog(); });
            g->addLarge(a, QStringLiteral("Tezgah\ndenemeleri"));
        }
            RibbonGroup *w = pg->addGroup(QStringLiteral("Atölye"));
            w->addLarge(act(art::line(QStringLiteral("coins")), QStringLiteral("Süre ve Maliyet"), QStringLiteral("Parça maliyeti, adet fiyatı ve müşteriye teklif PDF'i"), [this] { m_lathe->costDialog(m_projectPath); }),
                        QStringLiteral("Maliyet\nteklif"));
            w->addLarge(act(art::line(QStringLiteral("clock")), QStringLiteral("Tezgah Süresi"), QStringLiteral("Tezgahın hızları ve ölçülen süreler: tahminler gerçeğe yaklaşır"), [this] { m_lathe->cycleDialog(); }),
                        QStringLiteral("Tezgah\nsüresi"));
            w->addLarge(act(art::line(QStringLiteral("hourglass")), QStringLiteral("Takım Ömrü"), QStringLiteral("Takımların kaç dakika kestiği, sınırı ve kalan parça sayısı"), [this] { m_lathe->toolLifeDialog(); }),
                        QStringLiteral("Takım\nömrü"));
        }
    }
}

QMenu *TornaWindow::makeThemeMenu() {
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

void TornaWindow::applyTheme(int index) {
    const auto &list = themes();
    if (index < 0 || index >= static_cast<int>(list.size())) index = 0;
    m_theme = index;
    const Theme &t = list[size_t(index)];
    applyAppTheme(t);
    m_ribbon->setColors(flatColors());
    refreshFlat(this);
    paintBackground();
    QSettings().setValue(QStringLiteral("ui/theme"), index);
    for (QWidget *w : findChildren<QWidget *>())
        if (!w->styleSheet().isEmpty()) w->setStyleSheet(w->styleSheet());
}

void TornaWindow::onAbout() {
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("FurCam Torna hakkında"));
    box.setIconPixmap(QPixmap(QStringLiteral(":/furcam-logo.png")).scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    box.setText(QStringLiteral("<b>FurCam Torna %1</b><br>CNC torna CAM programı (SMEC SL 2500M, Fanuc 0i-TF Plus, C ekseni).<br><br>"
                               "STEP / IGES / STL ve DXF / DWG'den profil, unsur bulma, kaba / finish / kanal / diş / delik / C ekseni işlemleri, "
                               "simülasyon ve Fanuc NC kodu. Proje dosyası: .tcam<br><br>"
                               "Üretilen NC kodu tezgahta çalıştırılmadan önce mutlaka simülasyonda ve havada denenmelidir.")
                    .arg(QApplication::applicationVersion()));
    box.exec();
}

// ============================================================================
// Dosyalar
// ============================================================================
bool TornaWindow::loadCad(const QByteArray &data, const QString &suffix, Mesh &out) {
    if (data.isEmpty() || suffix.isEmpty() || !cadimport::available()) return false;
    QTemporaryDir tmp;
    if (!tmp.isValid()) return false;
    const QString src = tmp.filePath(QStringLiteral("model.") + suffix);
    QFile f(src);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) return false;
    f.close();
    return cadimport::load(src, out, 0.01, nullptr, nullptr);
}

bool TornaWindow::openModel(const QString &path) {
    CrashGuard::breadcrumb(QStringLiteral("Torna model açılıyor: %1").arg(path));
    Mesh m;
    QString err;
    bool ok;
    const bool cad = cadimport::isCadFile(path);
    if (cad) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        statusBar()->showMessage(QStringLiteral("%1 okunuyor, üçgenlere çevriliyor…").arg(QFileInfo(path).fileName()));
        QApplication::processEvents();
        ok = cadimport::load(path, m, 0.01, &err, nullptr);
        QApplication::restoreOverrideCursor();
    } else {
        ok = m.loadStl(path, &err);
    }
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Model açılamadı"), err);
        return false;
    }
    m.name = QFileInfo(path).fileName();
    m_cadData.clear();
    m_cadSuffix.clear();
    if (cad) {
        QFile cf(path);
        if (cf.open(QIODevice::ReadOnly)) {
            m_cadData = cf.readAll();
            m_cadSuffix = QFileInfo(path).suffix().toLower();
        }
    }
    m_lathe->useModel(m);
    recent::add(QStringLiteral("torna/recent"), path);
    m_ribbon->setCurrentPage(PageSetup);
    statusBar()->showMessage(QStringLiteral("%1 açıldı (%2 üçgen)").arg(m.name).arg(m.triangles.size()), 6000);
    return true;
}

bool TornaWindow::openDrawing(const QString &path) {
    const bool ok = m_lathe->openDrawing(path);
    if (ok) recent::add(QStringLiteral("torna/recent"), path);
    if (ok) m_ribbon->setCurrentPage(PageSetup);
    return ok;
}

void TornaWindow::onOpenModel() {
    const QString dir = QSettings().value(QStringLiteral("lathe/modelDir")).toString();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Torna parçası aç"), dir,
                                                      QStringLiteral("Modeller (*.step *.stp *.STEP *.STP *.igs *.iges *.IGS *.IGES *.stl *.STL)"));
    if (path.isEmpty()) return;
    QSettings().setValue(QStringLiteral("lathe/modelDir"), QFileInfo(path).absolutePath());
    openModel(path);
}

void TornaWindow::onOpenDrawing() {
    const QString dir = QSettings().value(QStringLiteral("lathe/dxfDir")).toString();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Torna çizimi aç"), dir, QStringLiteral("Çizimler (*.dxf *.DXF *.dwg *.DWG)"));
    if (path.isEmpty()) return;
    QSettings().setValue(QStringLiteral("lathe/dxfDir"), QFileInfo(path).absolutePath());
    openDrawing(path);
}

void TornaWindow::newProject() {
    m_loading = true;
    m_lathe->newProject();
    m_loading = false;
    m_cadData.clear();
    m_cadSuffix.clear();
    m_projectPath.clear();
    m_modified = false;
    m_lathe->clearUndo();
    m_guard->markSaved();
    updateWindowTitle();
    statusBar()->showMessage(QStringLiteral("Yeni torna projesi"), 4000);
}

std::function<bool(const QString &, QString *)> TornaWindow::projectWriter() const {
    auto pf = std::make_shared<lathe::ProjectFile>();
    pf->state = m_lathe->projectState();
    pf->mesh = m_lathe->sourceMesh();
    pf->cadData = m_cadData;
    pf->cadSuffix = m_cadSuffix;
    pf->ops = m_lathe->job().ops;
    return [pf](const QString &path, QString *err) { return lathe::saveProjectFile(path, *pf, err); };
}

void TornaWindow::buildGuard() {
    ProjectGuard::Hooks h;
    h.fingerprint = [this] {
        if (m_lathe->job().ops.empty() && m_projectPath.isEmpty()) return QByteArray();  // yalnız parça açık: sorulmaz
        return QByteArray::number(m_changeNo);
    };
    h.writer = [this] {
        auto w = projectWriter();
        return [w](const QString &file) { return w(file, nullptr); };
    };
    h.save = [this] { return onSaveProject(false); };
    h.projectPath = [this] { return m_projectPath; };
    h.displayName = [this] {
        if (!m_projectPath.isEmpty()) return QFileInfo(m_projectPath).fileName();
        return m_lathe->partName().isEmpty() ? QStringLiteral("Adsız torna işi") : m_lathe->partName();
    };
    h.restore = [this](const QString &file, const QString &original) {
        m_recovering = true;
        const bool ok = openProject(file);
        m_recovering = false;
        if (!ok) return false;
        m_projectPath = original;
        m_modified = true;
        updateWindowTitle();
        statusBar()->showMessage(QStringLiteral("Otomatik kayıt geri yüklendi (%1 işlem). Projeyi Kaydet ile kalıcı yapın.").arg(m_lathe->job().ops.size()), 12000);
        return true;
    };
    m_guard = new ProjectGuard(this, QStringLiteral("torna"), QStringLiteral("tcam"), h);
}

NcCheckDialog *TornaWindow::openNcCheck(const QString &file) { return m_lathe->openNcCheck(file); }

void TornaWindow::updateUndoActions() {
    if (!m_aUndo) return;
    const QString u = m_lathe->undoLabel(), r = m_lathe->redoLabel();
    m_aUndo->setEnabled(!u.isEmpty());
    m_aRedo->setEnabled(!r.isEmpty());
    m_aUndo->setToolTip(u.isEmpty() ? QStringLiteral("Geri al (Ctrl+Z)") : QStringLiteral("Geri al: %1 (Ctrl+Z)").arg(u));
    m_aRedo->setToolTip(r.isEmpty() ? QStringLiteral("Yinele (Ctrl+Y)") : QStringLiteral("Yinele: %1 (Ctrl+Y)").arg(r));
}

bool TornaWindow::saveProjectTo(const QString &path) {
    QString err;
    if (!projectWriter()(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje kaydedilemedi"), err);
        return false;
    }
    m_projectPath = path;
    m_modified = false;
    m_guard->markSaved();
    updateWindowTitle();
    QSettings().setValue(QStringLiteral("lathe/projectDir"), QFileInfo(path).absolutePath());
    statusBar()->showMessage(QStringLiteral("Proje kaydedildi: %1 (%2 işlem, %3 takım)")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(m_lathe->job().ops.size())
                                 .arg(m_lathe->job().tools.size()),
                             6000);
    return true;
}

bool TornaWindow::onSaveProject(bool saveAs) {
    QString path = m_projectPath;
    if (saveAs || path.isEmpty() || !path.endsWith(QStringLiteral(".tcam"), Qt::CaseInsensitive)) {
        QString base = QFileInfo(m_lathe->partName()).completeBaseName();
        if (base.isEmpty()) base = QStringLiteral("torna");
        const QString dir = QSettings().value(QStringLiteral("lathe/projectDir")).toString();
        path = QFileDialog::getSaveFileName(this, QStringLiteral("Torna projesini kaydet"),
                                            dir.isEmpty() ? base + QStringLiteral(".tcam") : dir + QLatin1Char('/') + base + QStringLiteral(".tcam"), kTcamFilter);
        if (path.isEmpty()) return false;
        if (!path.endsWith(QStringLiteral(".tcam"), Qt::CaseInsensitive)) path += QStringLiteral(".tcam");
    }
    return saveProjectTo(path);
}

void TornaWindow::onOpenProject() {
    if (!maybeSave()) return;
    const QString dir = QSettings().value(QStringLiteral("lathe/projectDir")).toString();
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Torna projesi aç"), dir, kOpenFilter);
    if (!path.isEmpty()) openProject(path);
}

bool TornaWindow::openProject(const QString &path) {
    if (path.endsWith(QStringLiteral(".fcam"), Qt::CaseInsensitive) && !lathe::isProjectFile(path)) return importFcam(path);
    lathe::ProjectFile pf;
    QString err;
    if (!lathe::loadProjectFile(path, pf, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje açılamadı"), err);
        return false;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // Gerçek yüzeyler: kaynak STEP / IGES yeniden okunur (üçgen sayısı aynıysa)
    Mesh mesh = std::move(pf.mesh);
    {
        Mesh cm;
        if (loadCad(pf.cadData, pf.cadSuffix, cm) && cm.triangles.size() == mesh.triangles.size()) {
            cm.name = mesh.name;
            mesh = std::move(cm);
        }
    }
    m_loading = true;
    m_lathe->restoreProject(pf.state, mesh.empty() ? nullptr : &mesh, &pf.ops);
    m_loading = false;
    QApplication::restoreOverrideCursor();
    m_cadData = pf.cadData;
    m_cadSuffix = pf.cadSuffix;
    m_projectPath = path;
    if (!m_recovering) recent::add(QStringLiteral("torna/recent"), path);
    m_modified = false;
    m_lathe->clearUndo();
    m_guard->markSaved();
    updateWindowTitle();
    m_ribbon->setCurrentPage(pageForPanel(m_lathe->currentPanel()));
    raisePanel(m_lathe->currentPanel());
    if (!m_recovering) QSettings().setValue(QStringLiteral("lathe/projectDir"), QFileInfo(path).absolutePath());
    int ready = 0;
    for (const lathe::Operation &op : m_lathe->job().ops) ready += !op.dirty && !op.moves.empty();
    statusBar()->showMessage(QStringLiteral("Proje açıldı: %1 — %2 işlem (%3 hesaplı), %4 takım, %5 unsur")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(m_lathe->job().ops.size())
                                 .arg(ready)
                                 .arg(m_lathe->job().tools.size())
                                 .arg(m_lathe->features().size()),
                             8000);
    return true;
}

bool TornaWindow::importFcam(const QString &path) {
    // Eski tek programlı FurCAM'in .fcam dosyasındaki torna işi (model + torna ayarları)
    ProjectData d;
    QString err;
    if (!loadProject(path, d, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje açılamadı"), err);
        return false;
    }
    if (!d.settings.contains(QStringLiteral("lathe"))) {
        QMessageBox::information(this, QStringLiteral("Torna işi yok"),
                                 QStringLiteral("Bu .fcam dosyasında torna işi yok. Freze projelerini FurCam Freze ile açın."));
        return false;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString suffix = d.settings.value(QStringLiteral("cadSuffix")).toString();
    const QByteArray cad = suffix.isEmpty() ? QByteArray() : qUncompress(QByteArray::fromBase64(d.settings.value(QStringLiteral("cadData")).toString().toLatin1()));
    Mesh mesh = d.mesh;
    m_cadData.clear();
    m_cadSuffix.clear();
    {
        Mesh cm;
        const QJsonArray xf = d.settings.value(QStringLiteral("cadXf")).toArray();
        bool identity = true;
        if (xf.size() == 16)
            for (int k = 0; k < 16; ++k) identity = identity && std::abs(xf[k].toDouble() - ((k % 5) == 0 ? 1.0 : 0.0)) < 1e-9;
        if (loadCad(cad, suffix, cm)) {
            if (!identity) {
                float v[16];
                for (int k = 0; k < 16; ++k) v[k] = float(xf[k].toDouble());
                cm.transform(QMatrix4x4(v).transposed());
            }
            if (cm.triangles.size() == mesh.triangles.size()) {
                cm.name = mesh.name;
                mesh = std::move(cm);
                // Freze tarafında taşınmamış model: STEP aynen projeye girer (taşınmışsa üçgenler yeterli)
                if (identity) { m_cadData = cad; m_cadSuffix = suffix; }
            }
        }
    }
    m_loading = true;
    m_lathe->restoreProject(d.settings.value(QStringLiteral("lathe")).toObject(), mesh.empty() ? nullptr : &mesh, nullptr);
    m_loading = false;
    QApplication::restoreOverrideCursor();
    m_projectPath.clear();  // .tcam olarak kaydedilecek
    m_modified = true;
    m_lathe->clearUndo();
    m_guard->markUnsaved();
    updateWindowTitle();
    m_ribbon->setCurrentPage(PageMachining);
    statusBar()->showMessage(QStringLiteral("%1 içindeki torna işi alındı. Projeyi Kaydet ile .tcam olarak kaydedin.").arg(QFileInfo(path).fileName()), 10000);
    return true;
}

bool TornaWindow::maybeSave() { return m_guard->maybeSave(); }

void TornaWindow::closeEvent(QCloseEvent *e) {
    if (!maybeSave()) {
        e->ignore();
        return;
    }
    m_guard->closed();
    e->accept();
}

// ============================================================================
// Tanıtım, ekran görüntüsü, sınama
// ============================================================================
void TornaWindow::latheDemo(double simFraction, int tab) {
    m_ribbon->setCurrentPage(PageMachining);
    m_lathe->demo(simFraction);
    m_lathe->showTab(tab);
    // FURCAM_LATHE_FEATURES=<seçili unsur sırası>: unsurları bul; FURCAM_LATHE_3D=1: 3D görünüm
    if (qEnvironmentVariableIsSet("FURCAM_LATHE_FEATURES")) {
        m_lathe->findFeatures(false);
        m_lathe->selectFeature(qEnvironmentVariableIntValue("FURCAM_LATHE_FEATURES"));
        if (tab != 3) m_lathe->showTab(tab);
    }
    if (qEnvironmentVariableIntValue("FURCAM_LATHE_3D") == 1) m_lathe->set3D(true);
    // FURCAM_LATHE_VIEW=2d / 3d: simülasyon tezgahsız, kesit ya da 3B parça
    if (const QString v = qEnvironmentVariable("FURCAM_LATHE_VIEW"); !v.isEmpty()) {
        m_lathe->showMachine(false);
        m_lathe->set3D(v == QLatin1String("3d"));
    }
    m_modified = false;
    updateWindowTitle();
    // Ekran görüntüsü: FURCAM_LATHE_DLG=op:<sıra>:<dosya> veya tool:<sıra>:<dosya>
    const QStringList dlg = qEnvironmentVariable("FURCAM_LATHE_DLG").split(':');
    if (dlg.size() < 3) return;
    const int i = dlg[1].toInt();
    const QString file = dlg[0] == QLatin1String("newop") && dlg.size() >= 4 ? dlg.mid(3).join(':') : dlg.mid(2).join(':');
    QDialog *d = nullptr;
    static lathe::Operation op;
    static lathe::Tool tl;
    static lathe::LatheFeatureOptions fo;
    if (dlg[0] == QLatin1String("store")) {
        d = new LatheToolStoreDialog(this, true);
        if (auto *tb = d->findChild<QTabBar *>()) tb->setCurrentIndex(i);
    } else if (dlg[0] == QLatin1String("features")) {
        auto *fd = new LatheFeatureDialog(fo, this);
        if (i == 1) {
            qputenv("FURCAM_SHOT_DIALOG", file.toLocal8Bit());
            fd->showTornaOptions();
            QApplication::quit();
            return;
        }
        d = fd;
    } else if (dlg[0] == QLatin1String("auto")) {
        d = new LatheAutoDialog(LatheWorkspace::autoRules(), [this](const lathe::AutoRules &r) { return m_lathe->autoPlan(r); }, {}, 0, this);
    } else if (dlg[0] == QLatin1String("post")) {
        qputenv("FURCAM_LATHE_POSTSHOT", file.toLocal8Bit());
        m_lathe->postSettingsDialog();
        QApplication::quit();
        return;
    } else if (dlg[0] == QLatin1String("newop")) {
        op = lathe::makeOperation(lathe::OpKind(i), m_lathe->job());
        if (qEnvironmentVariableIsSet("FURCAM_LATHE_PULL")) op.p.barPull = true;  // Kesme: çubuk çekme açık
        lathe::compute(op, m_lathe->job(), int(m_lathe->job().ops.size()));
        d = new LatheOpDialog(op, m_lathe->job(), this);
        if (dlg.size() >= 4)
            if (auto *tw = d->findChild<QTabWidget *>()) tw->setCurrentIndex(dlg[2].toInt());
    } else if (dlg[0] == QLatin1String("op") && i < int(m_lathe->job().ops.size())) {
        op = m_lathe->job().ops[size_t(i)];
        d = new LatheOpDialog(op, m_lathe->job(), this);
    } else if (i < int(m_lathe->job().tools.size())) {
        tl = m_lathe->job().tools[size_t(i)];
        d = new LatheToolDialog(tl, this);
    }
    if (!d) return;
    d->show();
    // FURCAM_LATHE_SUB=<satır etiketi>: işlem penceresindeki alt pencereyi (ör. Kesim Stratejileri) açıp onu kaydet
    const QString sub = qEnvironmentVariable("FURCAM_LATHE_SUB");
    if (!sub.isEmpty()) {
        QTimer::singleShot(800, this, [d, file, sub] {
            QTimer::singleShot(900, [file] {
                if (QWidget *m = QApplication::activeModalWidget()) m->grab().save(file);
                QApplication::quit();
            });
            for (QFormLayout *fl : d->findChildren<QFormLayout *>()) {
                for (int r = 0; r < fl->rowCount(); ++r) {
                    auto *li = fl->itemAt(r, QFormLayout::LabelRole), *fi = fl->itemAt(r, QFormLayout::FieldRole);
                    auto *lab = li ? qobject_cast<QLabel *>(li->widget()) : nullptr;
                    auto *btn = fi ? qobject_cast<QPushButton *>(fi->widget()) : nullptr;
                    if (lab && btn && lab->text() == sub) { btn->click(); return; }
                }
            }
        });
        return;
    }
    QTimer::singleShot(1200, this, [d, file] {
        d->grab().save(file);
        QApplication::quit();
    });
}

int TornaWindow::selfTest() {
    int failures = 0;
    auto step = [](const QString &s) { CrashGuard::breadcrumb(QStringLiteral("selftest: ") + s); };
    auto check = [&failures](bool ok, const QString &what) {
        if (!ok) {
            ++failures;
            CrashGuard::breadcrumb(QStringLiteral("HATA: ") + what);
        }
    };
    // Programın başındaki tarih / saat satırı karşılaştırılmaz: dakika dönerse aynı kod farklı görünüyordu
    const auto undated = [](QString nc) {
        static const QRegularExpression date(QStringLiteral("\\(FURCAM \\d\\d\\.\\d\\d\\.\\d{4} \\d\\d:\\d\\d\\)"));
        return nc.replace(date, QStringLiteral("(FURCAM)"));
    };
    step(QStringLiteral("tanıtım işi"));
    m_lathe->demo(0.5);
    m_lathe->findFeatures(false);
    QCoreApplication::processEvents();
    const auto &job = m_lathe->job();
    for (const auto &op : job.ops) check(!op.moves.empty(), op.title() + QStringLiteral(": yol yok"));
    check(m_lathe->ncText().contains(QStringLiteral("M30")), QStringLiteral("NC kodunda M30 yok"));
    const std::vector<lathe::Operation> ops0 = job.ops;
    const QString nc0 = m_lathe->ncText();
    const size_t tools0 = job.tools.size(), feats0 = m_lathe->features().size();
    check(feats0 > 0, QStringLiteral("unsur bulunamadı"));

    step(QStringLiteral(".tcam kaydet / aç"));
    QTemporaryDir tmp;
    const QString file = tmp.filePath(QStringLiteral("Örnek Şaft.tcam"));
    check(saveProjectTo(file), QStringLiteral(".tcam kaydedilemedi"));
    newProject();
    check(m_lathe->job().ops.empty() && m_lathe->ncText().isEmpty(), QStringLiteral("yeni proje boş değil"));
    check(openProject(file), QStringLiteral(".tcam açılamadı"));
    const auto &j2 = m_lathe->job();
    check(j2.ops.size() == ops0.size(), QStringLiteral("işlem sayısı farklı"));
    check(j2.tools.size() == tools0, QStringLiteral("takım sayısı farklı"));
    check(m_lathe->features().size() == feats0, QStringLiteral("unsur sayısı farklı"));
    check(m_lathe->ncText() == nc0, QStringLiteral("NC kodu farklı"));
    for (size_t i = 0; i < std::min(ops0.size(), j2.ops.size()); ++i) {
        const auto &a = ops0[i], &b = j2.ops[i];
        bool same = a.kind == b.kind && a.moves.size() == b.moves.size() && a.dirty == b.dirty;
        for (size_t k = 0; same && k < a.moves.size(); ++k)
            same = a.moves[k].type == b.moves[k].type && a.moves[k].z == b.moves[k].z && a.moves[k].r == b.moves[k].r && a.moves[k].c == b.moves[k].c;
        check(same, QStringLiteral("N%1 takım yolu farklı").arg(i + 1));
    }
    m_lathe->generateNc();
    check(undated(m_lathe->ncText()) == undated(nc0), QStringLiteral("açıldıktan sonra üretilen NC kodu farklı"));
    // Her işlem penceresi: kesik düğme / yazı var mı, "Düzenle" pencereleri dahil
    for (int k = 0; k < 64; ++k) {
        if (lathe::opKindName(lathe::OpKind(k)).isEmpty()) break;
        lathe::Operation op = lathe::makeOperation(lathe::OpKind(k), m_lathe->job());
        LatheOpDialog dlg(op, m_lathe->job(), this);
        dlg.show();
        auto *tw = dlg.findChild<QTabWidget *>();
        for (int t = 0; tw && t < tw->count(); ++t) {
            tw->setCurrentIndex(t);
            for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
            QStringList bad = dialogcheck::clipped(&dlg);
            dialogcheck::shoot(&dlg, QStringLiteral("islem-%1-%2").arg(k, 2, 10, QLatin1Char('0')).arg(t));
            bad += dialogcheck::openSubDialogs(&dlg, qEnvironmentVariable("FURCAM_DLGSHOT"));
            for (const QString &b : bad) {
                check(false, QStringLiteral("kesik: ") + b);
                fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
            }
        }
        dlg.hide();
    }
    {
        std::vector<lathe::Tool> tools = m_lathe->job().tools;
        lathe::LatheFeatureOptions fo;
        std::vector<std::unique_ptr<QDialog>> list;
        for (lathe::Tool &t : tools) list.push_back(std::make_unique<LatheToolDialog>(t, this));
        list.push_back(std::make_unique<LatheFeatureDialog>(fo, this));
        list.push_back(std::make_unique<LatheToolStoreDialog>(this, false));
        int shot = 0;
        for (auto &d : list) {
            d->show();
            auto *tw = d->findChild<QTabWidget *>();
            for (int t = 0; t < (tw ? tw->count() : 1); ++t) {
                if (tw) tw->setCurrentIndex(t);
                for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
                dialogcheck::shoot(d.get(), QStringLiteral("diger-%1-%2").arg(shot++, 2, 10, QLatin1Char('0')).arg(t));
                for (const QString &b : dialogcheck::clipped(d.get())) {
                    check(false, QStringLiteral("kesik: ") + b);
                    fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
                }
            }
            if (qobject_cast<LatheToolStoreDialog *>(d.get())) {  // sık kullanılan işareti
                if (tw) tw->setCurrentIndex(1);
                const auto tree = tw ? tw->currentWidget()->findChildren<QTreeWidget *>() : QList<QTreeWidget *>();
                QTreeWidget *t = tw ? qobject_cast<QTreeWidget *>(tw->currentWidget()) : nullptr;
                if (!t && !tree.isEmpty()) t = tree.front();
                check(t && t->topLevelItemCount() > 0, QStringLiteral("takım deposu boş"));
                if (t && t->topLevelItemCount() > 0) {
                    t->setCurrentItem(t->topLevelItem(0));
                    for (QPushButton *b : d->findChildren<QPushButton *>())
                        if (b->text().startsWith(QStringLiteral("Sık Kullanılan")))
                            for (const QString &x : dialogundo::checkAction(d.get(), QStringLiteral("sık kullanılan"), [b] { b->click(); })) check(false, x);
                }
            }
            d->hide();
        }
    }
    // FURCAM_TORNA_STEP=<dosya>: STEP modelle kaydet / aç (STEP projeye gömülür, yüz numaraları ve unsurlar aynı)
    const QString stepFile = qEnvironmentVariable("FURCAM_TORNA_STEP");
    if (!stepFile.isEmpty()) {
        step(QStringLiteral("STEP: ") + stepFile);
        check(openModel(stepFile), QStringLiteral("STEP açılamadı"));
        check(!m_cadData.isEmpty(), QStringLiteral("STEP verisi alınmadı"));
        m_lathe->findFeatures(false);
        m_lathe->addOperation(OpKind::Face, false);
        m_lathe->generateNc();
        const size_t f1 = m_lathe->features().size(), t1 = m_lathe->sourceMesh().triangles.size();
        const QString nc1 = m_lathe->ncText();
        const QString f2 = tmp.filePath(QStringLiteral("Çelik mil.tcam"));
        check(saveProjectTo(f2), QStringLiteral("STEP projesi kaydedilemedi"));
        newProject();
        check(openProject(f2), QStringLiteral("STEP projesi açılamadı"));
        check(m_lathe->sourceMesh().hasSurface() == cadimport::available(), QStringLiteral("STEP yüzeyleri yeniden okunmadı"));
        check(m_lathe->sourceMesh().triangles.size() == t1, QStringLiteral("STEP üçgen sayısı farklı"));
        check(m_lathe->features().size() == f1, QStringLiteral("STEP unsur sayısı farklı"));
        check(undated(m_lathe->ncText()) == undated(nc1), QStringLiteral("STEP NC kodu farklı"));
        CrashGuard::breadcrumb(QStringLiteral("STEP: %1 üçgen, %2 unsur, NC %3 satır").arg(t1).arg(f1).arg(nc1.count('\n')));
    }
    // Geri al / yinele: sil, geri al (yol aynı), yinele, ayar değişikliği
    {
        step(QStringLiteral("geri al / yinele"));
        m_lathe->demo(-1);
        m_lathe->clearUndo();
        const auto ops = m_lathe->job().ops;
        const double dia = m_lathe->job().stock.diameter;
        m_lathe->selectOp(1);
        m_lathe->deleteSelected();
        m_lathe->settleUndo();
        check(m_lathe->job().ops.size() == ops.size() - 1 && !m_lathe->undoLabel().isEmpty(), QStringLiteral("silme geçmişe girmedi"));
        m_lathe->undo();
        check(m_lathe->job().ops.size() == ops.size() && m_lathe->job().ops[1].kind == ops[1].kind && m_lathe->job().ops[1].moves.size() == ops[1].moves.size() &&
                  !m_lathe->job().ops[2].dirty,
              QStringLiteral("geri al işlemi getirmedi"));
        m_lathe->redo();
        check(m_lathe->job().ops.size() == ops.size() - 1, QStringLiteral("yinele"));
        m_lathe->undo();
        m_lathe->movePart(-3);
        m_lathe->settleUndo();
        check(!m_lathe->undoLabel().isEmpty() && m_lathe->redoLabel().isEmpty(), QStringLiteral("kütük değişikliği geçmişe girmedi"));
        m_lathe->undo();
        check(m_lathe->job().stock.diameter == dia && !m_lathe->job().ops[0].dirty, QStringLiteral("kütük geri gelmedi"));
        m_lathe->flipPart();
        m_lathe->settleUndo();
        m_lathe->undo();
        check(m_lathe->job().setup.frontAtMax && !m_lathe->job().ops[0].dirty, QStringLiteral("ters çevirme geri gelmedi"));
        // Başka model açmak da geri alınır: parça, STEP verisi, işlemler ve yolları
        m_lathe->settleUndo();
        const QString name = m_lathe->partName();
        const size_t tris = m_lathe->sourceMesh().triangles.size(), nOps = m_lathe->job().ops.size();
        const QByteArray cad = m_cadData;
        Mesh other = m_lathe->sourceMesh();
        other.name = QStringLiteral("baska.stl");
        other.triangles.resize(other.triangles.size() / 2);
        m_cadData = "x";
        m_lathe->useModel(other);
        m_lathe->settleUndo();
        check(m_lathe->undoLabel().contains(QStringLiteral("baska.stl")), QStringLiteral("model açma adım olmadı"));
        m_lathe->undo();
        check(m_lathe->partName() == name && m_lathe->sourceMesh().triangles.size() == tris && m_cadData == cad && m_lathe->job().ops.size() == nOps && !m_lathe->job().ops[0].dirty,
              QStringLiteral("önceki parça geri gelmedi"));
        m_lathe->redo();
        check(m_lathe->partName() == QStringLiteral("baska.stl") && m_cadData == "x", QStringLiteral("model açma yinelenmedi"));
        m_lathe->undo();
    }
    // Otomatik kayıt: değişen iş kurtarma dosyasına yazılır, aynı iş olarak açılır
    {
        step(QStringLiteral("otomatik kayıt"));
        check(m_guard->isModified(), QStringLiteral("değişiklik fark edilmedi"));
        check(m_guard->autoSaveNow(true), QStringLiteral("otomatik kayıt yazılamadı"));
        lathe::ProjectFile pf;
        check(lathe::loadProjectFile(m_guard->autoFile(), pf) && pf.ops.size() == m_lathe->job().ops.size(), QStringLiteral("otomatik kayıt okunamadı"));
        check(!m_guard->autoSaveNow(true), QStringLiteral("değişmeyen iş yeniden yazıldı"));
        const QString f = m_guard->autoFile();
        m_guard->closed();
        check(!QFile::exists(f), QStringLiteral("kapanınca kurtarma dosyası kaldı"));
    }
    // NC Kontrol: programın kendi yazdığı kod okununca hareketler çıkmalı, uyarı olmamalı, pencerede kesik yazı kalmamalı
    {
        m_lathe->demo(-1);
        step(QStringLiteral("tezgah kumandası"));
        for (const QString &b : m_lathe->stageTest()) {
            check(false, b);
            fprintf(stderr, "SELFTEST %s\n", qPrintable(b));
        }
        step(QStringLiteral("NC kontrol"));
        m_lathe->demo(-1);
        NcCheckDialog *nd = openNcCheck();
        for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
        check(nd->program().steps.size() > 50, QStringLiteral("NC kontrol: hareket okunmadı"));
        check(nd->program().count(nc::Issue::Error) == 0, QStringLiteral("NC kontrol: kendi kodunda hata buldu"));
        nd->gotoLine(int(nd->program().steps.size()) / 2);
        for (const QString &b : dialogcheck::clipped(nd)) {
            check(false, QStringLiteral("kesik: ") + b);
            fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        }
        delete nd;
    }
    // Simülasyon: çubuk çekme ve C ekseni frezenin talaşı
    {
        step(QStringLiteral("çubuk çekme / C ekseni talaşı"));
        qputenv("FURCAM_LATHE_PULL", "0");
        m_lathe->demo(1);
        check(m_lathe->showBarPull(0) == 0, QStringLiteral("çubuk erken çekildi"));
        const double full = m_lathe->showBarPull(25), half = m_lathe->showBarPull(10);
        check(full > 10 && half > 0.3 * full && half < 0.5 * full, QStringLiteral("çubuk çekme boyu"));
        qunsetenv("FURCAM_LATHE_PULL");
        if (cadimport::available()) {
            qputenv("FURCAM_LATHE_CMILL", tmp.filePath(QStringLiteral("c.step")).toLocal8Bit());
            m_lathe->demo(1);
            check(!m_lathe->milledStock().empty(), QStringLiteral("C ekseni talaşı yok"));
            qunsetenv("FURCAM_LATHE_CMILL");
        }
    }
    // Şablon, saklanan kesme değerleri, tezgah başı kağıdı
    {
        step(QStringLiteral("şablon / kesme değerleri / kağıt"));
        const QByteArray old = qgetenv("FURCAM_DATA_DIR");
        qputenv("FURCAM_DATA_DIR", tmp.path().toUtf8());
        opmem::reload();
        auto view = [&](QDialog &d, const QString &shot) {
            d.show();
            for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(&d, shot);
            for (const QString &b : dialogcheck::clipped(&d)) {
                check(false, QStringLiteral("kesik: ") + b);
                fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
            }
        };
        m_lathe->demo(-1);
        m_lathe->settleUndo();
        const std::vector<lathe::Operation> first = m_lathe->job().ops;
        const std::vector<lathe::Tool> tools = m_lathe->job().tools;
        std::vector<const lathe::Operation *> ptr;
        for (const auto &o : first) ptr.push_back(&o);
        check(opmem::saveTemplate(opmem::latheTemplate(QStringLiteral("Kademeli mil"), ptr, m_lathe->job())), QStringLiteral("şablon yazılamadı"));
        const QJsonObject tpl = opmem::templates(QStringLiteral("torna")).at(0);
        m_lathe->job().ops.clear();
        TemplateApplyDialog ad(QStringLiteral("torna"), lathe::latheMaterials(), m_lathe->job().material, {}, [this](const QJsonObject &t) { return m_lathe->templatePreview(t); }, QString(), this);
        view(ad, QStringLiteral("torna-sablon-uygula"));
        check(ad.selected().size() == first.size(), QStringLiteral("aynı parçada eşleşmeyen işlem: %1 / %2").arg(ad.selected().size()).arg(first.size()));
        const int added = m_lathe->applyTemplate(tpl, ad.selected(), ad.numbers(), false);
        const auto &now = m_lathe->job().ops;
        check(added == int(first.size()) && now.size() == first.size(), QStringLiteral("şablon uygulanmadı"));
        for (size_t i = 0; i < std::min(first.size(), now.size()); ++i)
            check(now[i].kind == first[i].kind && !now[i].dirty && (first[i].kind == lathe::OpKind::ThreadOD  // örnek dişin çapı elle: şablonda profilden, kesme hızı aynı
                       ? std::abs(now[i].p.rpm * lathe::rpmRefDia(now[i], m_lathe->job()) / (first[i].p.rpm * lathe::rpmRefDia(first[i], m_lathe->job())) - 1) < 0.02
                       : now[i].moves.size() == first[i].moves.size() && std::abs(now[i].p.rpm - first[i].p.rpm) <= 1),
                  QStringLiteral("şablon farkı: %1 (%2 / %3 hareket, S%4 / S%5)").arg(first[i].title()).arg(now[i].moves.size()).arg(first[i].moves.size()).arg(now[i].p.rpm).arg(first[i].p.rpm));
        check(m_lathe->job().tools.size() == tools.size(), QStringLiteral("şablon takımı iki kez ekledi"));
        // Saklanan kesme hızı: yeni işlemde aynı m/dk, devir çapa göre
        m_lathe->job().ops[0].p.rpm = 777;
        m_lathe->job().ops[0].p.feed = 0.17;
        const lathe::OpKind k = m_lathe->job().ops[0].kind;
        const int station = m_lathe->job().ops[0].p.station;
        m_lathe->rememberCut(0);
        lathe::Operation fresh = lathe::makeOperation(k, m_lathe->job());
        fresh.p.station = station;
        const bool found = opmem::applyCut(fresh, m_lathe->job());
        check(found && std::abs(fresh.p.rpm - 777) <= 2 && std::abs(fresh.p.feed - 0.17) < 1e-9, QStringLiteral("saklı kesme değeri %3 S%1 F%2").arg(fresh.p.rpm).arg(fresh.p.feed).arg(found));
        CutListDialog cl(QStringLiteral("torna"), lathe::latheMaterials(), [](int q) { return lathe::opKindName(lathe::OpKind(q)); }, [](int q) { return opmem::usesLiveTool(lathe::OpKind(q)); }, this);
        view(cl, QStringLiteral("torna-kesme-degerlerim"));
        const sheet::Sheet s = m_lathe->buildSheet();
        check(s.pages.size() == 1 && s.pages[0].ops.size() == first.size() && !s.pages[0].tools.empty() && !s.pages[0].picture.isNull(), QStringLiteral("kağıt içeriği"));
        const QString pdf = tmp.filePath(QStringLiteral("kağıt.pdf"));
        check(sheet::writePdf(s, pdf) && QFileInfo(pdf).size() > 20000, QStringLiteral("PDF yazılamadı"));
        if (const QString dir = qEnvironmentVariable("FURCAM_DLGSHOT"); !dir.isEmpty()) {
            QFile::remove(dir + QStringLiteral("/torna-kagit.pdf"));
            QFile::copy(pdf, dir + QStringLiteral("/torna-kagit.pdf"));
        }
        sheet::Dialog sd(s, QString(), this);
        view(sd, QStringLiteral("torna-tezgah-kagidi"));
        const std::vector<toollife::Use> uses = toollife::merged(m_lathe->toolUses());
        check(!uses.empty() && uses[0].minutes > 0, QStringLiteral("takım kesme süresi yok"));
        for (const toollife::Use &u : uses) {
            toollife::Record r = toollife::find(u.key);
            r.limit = 20;
            r.price = 60;
            r.used = 14;
            toollife::put(r);
        }
        ToolLifeDialog tl(uses, QString(), this);
        view(tl, QStringLiteral("torna-takim-omru"));
        const cost::Job cj = m_lathe->costJob(QString());
        check(cj.cycleMin > 0 && cj.volumeCm3 > 0 && cj.toolPerPart > 0, QStringLiteral("maliyet bilgisi eksik"));
        cost::Dialog cd(cj, this);
        view(cd, QStringLiteral("torna-maliyet"));
        cd.showQuote();
        view(cd, QStringLiteral("torna-teklif"));
        if (old.isEmpty()) qunsetenv("FURCAM_DATA_DIR");
        else qputenv("FURCAM_DATA_DIR", old);
        opmem::reload();
    }
    m_modified = false;
    step(QStringLiteral("TAMAM, hata %1").arg(failures));
    step(QStringLiteral("tırtıl, poligon, kama, konik diş"));
    for (const QString &b : m_lathe->specialSelfTest()) check(false, QStringLiteral("v0.95: ") + b);
    check(openSampleJob() && m_lathe->job().ops.size() >= 8 && m_projectPath.isEmpty(), QStringLiteral("kılavuzdaki örnek iş açılmadı"));
    return failures;
}

archive::Hooks TornaWindow::archiveHooks() {
    archive::Hooks h;
    h.program = QStringLiteral("torna");
    h.suffix = QStringLiteral("tcam");
    h.guard = m_guard;
    h.nc = [this](QString *ext) {
        *ext = QStringLiteral("nc");
        if (m_lathe->job().ops.empty()) return QString();
        m_lathe->generateNc();
        return m_lathe->ncText();
    };
    h.sheet = [this](const QString &path) { return m_lathe->job().profile.valid() && sheet::writePdf(m_lathe->buildSheet(), path); };
    return h;
}

bool TornaWindow::openSampleJob() {
    if (!maybeSave()) return false;
    newProject();
    m_lathe->demo(-1);
    m_guard->markSaved();
    updateWindowTitle();
    statusBar()->showMessage(QStringLiteral("Örnek iş açıldı: kademeli mil, %1 işlem. Adımları sırayla gezin.").arg(m_lathe->job().ops.size()), 12000);
    return true;
}
