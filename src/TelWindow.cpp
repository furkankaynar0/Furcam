#include "DialogUndo.h"
#include "UndoWatch.h"
#include "TrialDialog.h"
#include "Guide.h"
#include "BugReport.h"
#include "BackupMenu.h"
#include "TelWindow.h"
#include "CadImport.h"
#include "NcCompareDialog.h"
#include "WireResumeDialog.h"
#include "WireSimDialog.h"
#include "Updater.h"

#include "DialogCheck.h"
#include "CrashGuard.h"
#include "DwgImport.h"
#include "DxfNotice.h"
#include "Mesh.h"
#include "WireEdm.h"
#include "NcCheckDialog.h"
#include "ProjectGuard.h"
#include "RecentFiles.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "Art.h"
#include "Theme.h"
#include <QPushButton>
#include <QEventLoop>
#include <QMenu>
#include <QToolButton>
#include "Theme.h"
#include "Viewer.h"
#include "WireContour.h"
#include "WirePick.h"
#include "WireDialog.h"
#include "WireDbFind.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QProcess>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <cmath>
#include <map>

namespace {
QString launchExe(const QString &name) {
    QString exe = QDir(QCoreApplication::applicationDirPath()).filePath(name);
#ifdef Q_OS_WIN
    exe += QStringLiteral(".exe");
#endif
    return exe;
}

enum Page { PageFile, PageDrawing, PageCut, PageNc };

Polyline2D rectPl(double x0, double y0, double x1, double y1, double r) {
    Polyline2D pl;
    pl.closed = true;
    if (r <= 0) {
        pl.pts = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
        return pl;
    }
    appendArc(pl.pts, {x1 - r, y0 + r}, r, -M_PI / 2, 0, true, 0.01);
    appendArc(pl.pts, {x1 - r, y1 - r}, r, 0, M_PI / 2, true, 0.01);
    appendArc(pl.pts, {x0 + r, y1 - r}, r, M_PI / 2, M_PI, true, 0.01);
    appendArc(pl.pts, {x0 + r, y0 + r}, r, M_PI, 1.5 * M_PI, true, 0.01);
    return pl;
}

Polyline2D circlePl(double cx, double cy, double d) {
    Polyline2D pl;
    pl.closed = true;
    pl.isCircle = true;
    pl.center = {cx, cy};
    pl.diameter = d;
    appendArc(pl.pts, pl.center, d / 2, 0, 2 * M_PI, true, 0.01);
    if (pl.pts.size() > 2) pl.pts.pop_back();
    return pl;
}
}  // namespace

// ============================================================================
TelWindow::TelWindow(QWidget *parent) : QMainWindow(parent) {
    setAppModule(AppModule::Wire);
    applyAppTheme(savedTheme());  // parçalar kurulmadan önce: yazı tipi ve renkler hepsine ulaşsın
    resize(1500, 950);
    m_ribbon = new Ribbon(this);
    setMenuWidget(m_ribbon);

    m_center = new QWidget;
    auto *cl = new QVBoxLayout(m_center);
    cl->setContentsMargins(0, 0, 0, 0);
    setCentralWidget(m_center);

    makeFlat(statusBar());
    buildGuard();
    buildRibbon();
    connect(m_ribbon, &Ribbon::pageChanged, this, &TelWindow::onRibbonPage);
    applyTheme(QSettings().value(QStringLiteral("ui/theme"), 0).toInt());
    resetWire();
    m_guard->markSaved();
    clearUndo();
    new UndoWatch(this, [this] { settleUndo(); });
    updateTitle();
    statusBar()->showMessage(QStringLiteral("FurCam Tel Erozyon: Sodick VZ300L / Mitsubishi FX30. Çizim Aç ile DXF / DWG çizimi, STEP ya da STL model açın."), 8000);
}

// Çizim: yalnız çizim. Kesim: solda ayarlar, sağda çizim. NC Kod: önizleme ve program yan yana.
void TelWindow::onRibbonPage(int page) {
    if (!m_wire || page == PageFile) return;
    m_wire->setStage(page == PageCut ? 1 : page == PageNc ? 2 : 0);
}

void TelWindow::updateSteps() {
    const bool cuts = m_wire && !m_wire->cutItems().empty();
    m_ribbon->setStepDone(PageDrawing, !m_drawing.empty());
    m_ribbon->setStepDone(PageCut, cuts);
}

void TelWindow::showRibbonPage(int page) { m_ribbon->setCurrentPage(page); }

void TelWindow::updateTitle() {
    QString t = QStringLiteral("FurCam Tel Erozyon %1").arg(QApplication::applicationVersion());
    const QString star = m_guard->isModified() ? QStringLiteral(" *") : QString();
    const QString name = m_projectPath.isEmpty() ? QFileInfo(m_drawing.name).fileName() : QFileInfo(m_projectPath).fileName();
    if (!name.isEmpty()) t = name + star + QStringLiteral(" - ") + t;
    setWindowTitle(t);
    m_ribbon->setFileName(name.isEmpty() ? QString() : name + star);
    updateSteps();
}

void TelWindow::applyTheme(int index) {
    const auto &list = themes();
    if (index < 0 || index >= static_cast<int>(list.size())) index = 0;
    const Theme &t = list[size_t(index)];
    applyAppTheme(t);
    m_ribbon->setColors(flatColors());
    refreshFlat(this);
    for (QWidget *w : findChildren<QWidget *>())
        if (!w->styleSheet().isEmpty()) w->setStyleSheet(w->styleSheet());
}

// ============================================================================
// Şerit
// ============================================================================
void TelWindow::buildRibbon() {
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
    auto openDlg = [this] {
        const QString dir = QSettings().value(QStringLiteral("tel/dir")).toString();
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Tel erozyon çizimi aç"), dir,
                                                          QStringLiteral("Çizim / model (*.dxf *.dwg *.step *.stp *.igs *.iges *.stl *.DXF *.DWG *.STEP *.STP *.IGS *.IGES *.STL);;DXF (*.dxf *.DXF);;DWG (*.dwg *.DWG);;STEP / IGES (*.step *.stp *.igs *.iges *.STEP *.STP *.IGS *.IGES);;STL (*.stl *.STL)"));
        if (path.isEmpty()) return;
        QSettings().setValue(QStringLiteral("tel/dir"), QFileInfo(path).absolutePath());
        if (m_guard->maybeSave()) openDrawing(path);
    };
    auto start = [this](const QString &exe) {
        if (!QProcess::startDetached(launchExe(exe), {})) statusBar()->showMessage(QStringLiteral("%1 başlatılamadı").arg(exe), 6000);
    };

    QAction *aNew = act(Cmd::Session, QStringLiteral("Yeni"), QStringLiteral("Çizimi kapat, boş başla (tezgah ve koşul ayarları kalır)"), QStringLiteral("Ctrl+N"), [this] {
        if (m_guard->maybeSave()) newProject();
    });
    QAction *aOpenPrj = act(Cmd::Open, QStringLiteral("Proje Aç"), QStringLiteral("Kaydedilmiş tel erozyon projesini aç (.telcam)"), QStringLiteral("Ctrl+Shift+O"),
                            [this] { onOpenProject(); });
    QAction *aSavePrj = act(Cmd::SaveStl, QStringLiteral("Projeyi Kaydet"),
                            QStringLiteral("Çizim, seçilen konturlar, başlangıç delikleri, pasolar ve bütün ayarlar tek dosyada (.telcam)"), QStringLiteral("Ctrl+S"),
                            [this] { onSaveProject(false); });
    QAction *aSaveAs = act(Cmd::SaveStl, QStringLiteral("Farklı Kaydet"), QStringLiteral("Projeyi yeni bir .telcam dosyasına kaydet"), QStringLiteral("Ctrl+Shift+S"),
                           [this] { onSaveProject(true); });
    QAction *aOpen = act(Cmd::ImportDxf, QStringLiteral("Çizim Aç"),
                         QStringLiteral("DXF / DWG çizimi, STEP / IGES ya da STL model aç: modelde alt ve üst kesit alınır"),
                         QStringLiteral("Ctrl+O"), openDlg);
    QAction *aSample = act(Cmd::TestPart, QStringLiteral("Örnek Plaka"), QStringLiteral("Deneme için matris delikli kalıp plakası"), QString(),
                           [this] { if (m_guard->maybeSave()) loadSample(); });
    QAction *aSave = act(Cmd::SaveGcode, QStringLiteral("NC Kaydet"), QStringLiteral("Tel erozyon programını dosyaya kaydet"), QStringLiteral("Ctrl+G"),
                         [this] { if (m_wire) m_wire->saveNcFile(); });

    // ---- Dosya menüsü ----
    RibbonPage *pg = m_ribbon->addPage(QStringLiteral("Dosya"));
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Proje"));
        g->addLarge(aOpenPrj, QStringLiteral("Proje\nAç"));
        g->addLarge(aSavePrj, QStringLiteral("Projeyi\nKaydet"));
        g->addLarge(aSaveAs, QStringLiteral("Farklı\nKaydet"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Arşiv"));
        auto *arc = new QAction(art::line(QStringLiteral("package-open")), QStringLiteral("İş Arşivi"), this);
        arc->setToolTip(QStringLiteral("Müşteri, parça no ve revizyona göre eski işler: ara, aç, önceki kayda dön"));
        connect(arc, &QAction::triggered, this, [this] { archive::browse(archiveHooks(), this); });
        auto *put = new QAction(art::line(QStringLiteral("package")), QStringLiteral("Arşive Kaydet"), this);
        put->setToolTip(QStringLiteral("Proje ve NC kodu birlikte arşive yeni kayıt olarak eklenir"));
        connect(put, &QAction::triggered, this, [this] { archive::saveCurrent(archiveHooks(), this); });
        g->addLarge(arc, QStringLiteral("İş\nArşivi"));
        g->addLarge(put, QStringLiteral("Arşive\nKaydet"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Çizim"));
        g->addLarge(aNew);
        g->addLarge(aOpen, QStringLiteral("Çizim\nAç"));
        g->addLarge(aSample, QStringLiteral("Örnek\nPlaka"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Çıktı"));
        g->addLarge(aSave, QStringLiteral("NC\nKaydet"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("FurCam"));
        g->addLarge(act(Cmd::Machine, QStringLiteral("Freze"), QStringLiteral("FurCam Freze'yi aç"), QString(), [start] { start(QStringLiteral("FurCamFreze")); }));
        g->addLarge(act(Cmd::Part, QStringLiteral("Torna"), QStringLiteral("FurCam Torna'yı aç"), QString(), [start] { start(QStringLiteral("FurCamTorna")); }));
        g->addLarge(act(Cmd::Exit, QStringLiteral("Çıkış"), QStringLiteral("Programı kapat"), QString(), [this] { close(); }));
    }

    // ---- Çizim ----
    pg = m_ribbon->addPage(QStringLiteral("Çizim"));
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Çizim"));
        g->addLarge(aOpen, QStringLiteral("Çizim\naç"));
        g->addLarge(aSample, QStringLiteral("Örnek\nplaka"));
        g->addLarge(aNew, QStringLiteral("Yeni"));
    }

    // ---- Kesim: dört kesim, gerisi soldaki ayarlarda ----
    pg = m_ribbon->addPage(QStringLiteral("Kesim"));
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Yeni kesim"));
        const auto card = [&](const QString &pic, const QString &text, const QString &tip, int kind) {
            auto *a = new QAction(art::picture(pic), text, this);
            a->setToolTip(tip);
            a->setStatusTip(tip);
            connect(a, &QAction::triggered, this, [this, kind] { beginCut(kind); });
            g->addCard(a);
        };
        card(QStringLiteral("w_matris"), QStringLiteral("Dişi"), QStringLiteral("Matris ve delik: içi düşer, plaka kalır. Dik ya da açılı"), 0);
        card(QStringLiteral("w_zimba"), QStringLiteral("Erkek"), QStringLiteral("Zımba: kesilen parça alınır. Dik ya da açılı"), 1);
        card(QStringLiteral("w_agiz"), QStringLiteral("Ağızlı"), QStringLiteral("Matris ağzı dik, altı açılı. Önce açılı, sonra dik kesilir"), 2);
        card(QStringLiteral("w_4eks"), QStringLiteral("4 eksen"), QStringLiteral("Üstü ve altı farklı şekil (X Y U V)"), 3);
        const auto line = [this](const QString &icon, const QString &text, const QString &tip, auto fn) {
            auto *a = new QAction(art::line(icon), text, this);
            a->setToolTip(tip);
            a->setStatusTip(tip);
            connect(a, &QAction::triggered, this, fn);
            return a;
        };
        RibbonGroup *o = pg->addGroup(QStringLiteral("Program"));
        o->addLarge(line(QStringLiteral("crosshair"), QStringLiteral("Sıfır Noktası"), QStringLiteral("Programın X0 Y0 noktasını çizimden seç: köşe, delik merkezi, kenar ortası"), [this] { pickZero(); }), QStringLiteral("Sıfır\nnoktası"));
        o->addLarge(act(Cmd::Simulate, QStringLiteral("3B Simülasyon"), QStringLiteral("Telin kesmesi, düşen göbek ve açılı duvar"), QStringLiteral("F8"), [this] { openSim(); }), QStringLiteral("3B\nsimülasyon"));
        const auto key = [this](const QKeySequence &k, auto fn) {
            auto *a = new QAction(this);
            a->setShortcut(k);
            addAction(a);
            connect(a, &QAction::triggered, this, fn);
        };
        key(QKeySequence(Qt::Key_Escape), [this] { if (m_wire) m_wire->cancelCut(); });
        key(QKeySequence(Qt::Key_T), [this] { if (m_wire) m_wire->topView(); });
    }

    // ---- NC Kod ----
    pg = m_ribbon->addPage(QStringLiteral("NC Kod"));
    pg->addGroup(QStringLiteral("Çıktı"))->addLarge(aSave, QStringLiteral("NC kodu\nkaydet"));
    pg->addGroup(QStringLiteral("Kontrol"))
        ->addLarge(act(Cmd::Simulate, QStringLiteral("NC Kontrol"), QStringLiteral("Yazılan, elle değiştirilen ya da eski bir NC programını oku, çiz, hatalarını bul"), QString(),
                       [this] { openNcCheck(); }),
                   QStringLiteral("NC\nkontrol"));
    {
        auto *a = new QAction(art::line(QStringLiteral("step-forward")), QStringLiteral("Kaldığı Yerden Devam"), this);
        a->setToolTip(QStringLiteral("Tel koptu ya da elektrik gitti: yalnız kalan kısmın programını hazırla"));
        connect(a, &QAction::triggered, this, [this] { openResume(); });
        pg->addGroup(QStringLiteral("Devam"))->addLarge(a, QStringLiteral("Kaldığı yerden\ndevam"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Atölye"));
        auto *c = new QAction(art::line(QStringLiteral("git-compare")), QStringLiteral("NC Karşılaştır"), this);
        c->setToolTip(QStringLiteral("Eski ve yeni program yan yana, değişen yerler renkli"));
        connect(c, &QAction::triggered, this, [this] {
            auto *d = new NcCompareDialog(m_drawing.empty() ? QString() : m_wire->ncText(), QFileInfo(m_drawing.name).completeBaseName() + QStringLiteral(" (projedeki kod)"), this);
            d->setAttribute(Qt::WA_DeleteOnClose);
            d->show();
        });
        g->addLarge(c, QStringLiteral("NC\nkarşılaştır"));
        {
            QAction *a = new QAction(art::line(QStringLiteral("list-checks")), QStringLiteral("Tezgah Denemeleri"), this);
            a->setToolTip(QStringLiteral("Tezgahta doğrulanmamış kodlar için kısa boşta deneme programları; sonucu işaretlenir"));
            connect(a, &QAction::triggered, this, [this] { trial::Machine t;
                if (m_wire) t.wire = m_wire->currentSettings();
                trial::Dialog(trial::Program::Wire, t, this).exec(); });
            g->addLarge(a, QStringLiteral("Tezgah\ndenemeleri"));
        }
        auto *m = new QAction(art::line(QStringLiteral("coins")), QStringLiteral("Süre ve Maliyet"), this);
        m->setToolTip(QStringLiteral("Parça maliyeti, adet fiyatı ve müşteriye teklif PDF'i"));
        connect(m, &QAction::triggered, this, [this] {
            cost::Dialog d(costJob(), this);
            d.exec();
        });
        g->addLarge(m, QStringLiteral("Maliyet\nteklif"));
    }

    m_ribbon->setModuleName(QStringLiteral("Tel Erozyon"));
    QToolBar *qa = m_ribbon->quickAccess();
    qa->addAction(aSavePrj);
    qa->addAction(aSave);
    auto undoAct = [this, qa](const QString &icon, const QString &text, const QString &key, auto fn) {
        auto *a = new QAction(art::line(icon), text, this);
        a->setShortcut(QKeySequence(key));
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
        qa->addAction(a);
        return a;
    };
    m_aUndo = undoAct(QStringLiteral("undo-2"), QStringLiteral("Geri al"), QStringLiteral("Ctrl+Z"), [this] { stepUndo(m_undo, m_redo, QStringLiteral("Geri alındı")); });
    m_aRedo = undoAct(QStringLiteral("redo-2"), QStringLiteral("Yinele"), QStringLiteral("Ctrl+Y"), [this] { stepUndo(m_redo, m_undo, QStringLiteral("Yinelendi")); });
    m_aRedo->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Y")), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    auto *gear = new QToolButton;
    gear->setIcon(art::line(QStringLiteral("settings")));
    gear->setToolTip(QStringLiteral("Tema, otomatik kayıt"));
    gear->setPopupMode(QToolButton::InstantPopup);
    gear->setProperty("noArrow", true);
    auto *tm = new QMenu(gear);
    for (int i = 0; i < int(themes().size()); ++i)
        tm->addAction(themeSwatch(themes()[size_t(i)]), themes()[size_t(i)].name, this, [this, i] {
            QSettings().setValue(QStringLiteral("ui/theme"), i);
            applyTheme(i);
        });
    Viewer::makeRealAction(tm);
    tm->addSeparator();
    tm->addMenu(m_guard->makeMenu(tm));
    tm->addMenu(backup::makeMenu(this, tm));
    QAction *help = tm->addAction(art::line(QStringLiteral("circle-help")), QStringLiteral("Kılavuz"), this, [this] {
        guide::open(this, QLatin1Char('W'), m_ribbon->currentPage(), [this] {
            if (m_guard->maybeSave()) loadSample();
        });
    });
    help->setShortcut(QKeySequence(QStringLiteral("F1")));
    addAction(help);
    tm->addAction(art::line(QStringLiteral("triangle-alert")), QStringLiteral("Hata bildir…"), this, [this] {
        bugreport::open(this, QStringLiteral("FurCam Tel Erozyon"), QStringLiteral("telcam"), !m_drawing.empty() && m_wire ? m_guard->hooks().writer() : std::function<bool(const QString &)>());
    });
    tm->addSeparator();
    auto *updater = new Updater(this);
    updater->addTo(tm);
    updater->startQuietly();
    gear->setMenu(tm);
    qa->addWidget(gear);
    m_ribbon->setCurrentPage(PageDrawing);
}

// ============================================================================
// Çizim
// ============================================================================
bool TelWindow::openDrawing(const QString &pathIn) {
    CrashGuard::breadcrumb(QStringLiteral("Tel çizimi açılıyor: %1").arg(pathIn));
    if (pathIn.endsWith(QLatin1String(".telcam"), Qt::CaseInsensitive)) return openProject(pathIn);
    if (pathIn.endsWith(QLatin1String(".stl"), Qt::CaseInsensitive) || cadimport::isCadFile(pathIn)) return openModel(pathIn);
    QString path = pathIn, err;
    const bool dwgFile = pathIn.endsWith(QLatin1String(".dwg"), Qt::CaseInsensitive);
    if (dwgFile && !dwg::toDxf(pathIn, path, &err)) {
        QMessageBox::warning(this, QStringLiteral("DWG açılamadı"), err + QStringLiteral("\n\n") + dwg::downloadHint());
        return false;
    }
    Drawing2D d;
    DxfReport rep;
    const bool ok = d.loadDxf(path, &err, 0.01, &rep);
    if (dwgFile) QFile::remove(path);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Çizim açılamadı"), err);
        return false;
    }
    dxfnotice::show(this, d, rep);
    d.name = QFileInfo(pathIn).fileName();
    adoptDrawing(std::move(d), pathIn);
    m_ribbon->setCurrentPage(PageCut);
    statusBar()->showMessage(QStringLiteral("%1 açıldı: %2 eleman").arg(m_drawing.name).arg(m_drawing.items.size()), 6000);
    return true;
}

void TelWindow::adoptDrawing(Drawing2D d, const QString &path) {
    m_drawing = std::move(d);
    m_drawingCopy.reset();
    m_path = path;
    m_projectPath.clear();
    recent::add(QStringLiteral("tel/recent"), path);
    resetWire();
    m_wire->setPartHeight(0, false);
    m_guard->markSaved();  // yeni açılan çizim: kullanıcı bir şey değiştirene kadar sorulmaz
    updateTitle();
}

// STL / STEP: parçanın alt ve üst kesiti. Alt kesit kesilir; üstü farklı olan konturlar 4 eksen (XYUV).
bool TelWindow::openModel(const QString &path) {
    Drawing2D d;
    double h = 0;
    QString err;
    QStringList notes;
    if (cadimport::isCadFile(path)) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = wire::drawingFromCad(path, d, &h, &notes, &err);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            QMessageBox::warning(this, QStringLiteral("Modelden kontur çıkarılamadı"), err);
            return false;
        }
    } else {
        Mesh mesh;
        if (!mesh.loadStl(path, &err)) {
            QMessageBox::warning(this, QStringLiteral("STL açılamadı"), err);
            return false;
        }
        if (!wire::drawingFromMesh(mesh, d, &h, &err)) {
            QMessageBox::warning(this, QStringLiteral("STL'den kontur çıkarılamadı"), err);
            return false;
        }
    }
    d.name = QFileInfo(path).fileName();
    const bool anyUpper = std::any_of(d.items.begin(), d.items.end(), [](const Polyline2D &p) { return !p.upper.empty(); });
    m_drawing = std::move(d);
    m_drawingCopy.reset();
    m_path = path;
    m_projectPath.clear();
    recent::add(QStringLiteral("tel/recent"), path);
    resetWire();
    m_wire->setPartHeight(h, anyUpper);
    m_guard->markSaved();  // yeni açılan çizim: kullanıcı bir şey değiştirene kadar sorulmaz
    updateTitle();
    m_ribbon->setCurrentPage(PageCut);
    int nUp = 0;
    for (const Polyline2D &p : m_drawing.items) nUp += p.upper.empty() ? 0 : 1;
    statusBar()->showMessage(QStringLiteral("%1 açıldı: %2 şekil, kalınlık %3 mm%4").arg(m_drawing.name).arg(m_drawing.items.size()).arg(h, 0, 'f', 3)
                                 .arg(nUp ? QStringLiteral(", %1 açılı kontur (4 eksen)").arg(nUp) : QString()) + (notes.isEmpty() ? QString() : QStringLiteral(".  ") + notes.join(QLatin1Char(' '))),
                             15000);
    return true;
}

void TelWindow::loadSample() {
    Drawing2D d;
    d.name = QStringLiteral("ornek-plaka.dxf");
    d.items.push_back(rectPl(0, 0, 160, 100, 0));          // plaka dışı
    d.items.push_back(rectPl(20, 30, 70, 70, 4));          // matris 1
    d.items.push_back(rectPl(90, 35, 140, 65, 2));         // matris 2
    {
        Polyline2D l;  // L biçimli matris
        l.closed = true;
        l.pts = {{100, 75}, {140, 75}, {140, 90}, {115, 90}, {115, 85}, {100, 85}};
        d.items.push_back(l);
    }
    for (QPointF c : {QPointF(10, 10), QPointF(150, 10), QPointF(150, 90), QPointF(10, 90)}) d.items.push_back(circlePl(c.x(), c.y(), 8));
    d.items.push_back(circlePl(45, 15, 6));
    d.items.push_back(circlePl(80, 15, 6));
    {
        Polyline2D l;  // açık çizgi (ölçü / yardımcı): kesilemez
        l.pts = {{0, -8}, {160, -8}};
        d.items.push_back(l);
    }
    m_drawing = std::move(d);
    m_drawingCopy.reset();
    m_path.clear();
    m_projectPath.clear();
    resetWire();
    m_guard->markSaved();  // yeni açılan çizim: kullanıcı bir şey değiştirene kadar sorulmaz
    updateTitle();
    m_ribbon->setCurrentPage(PageCut);
}

// ============================================================================
// Proje dosyası (.telcam)
// ============================================================================
namespace {
const QString kTelFilter = QStringLiteral("FurCam Tel Erozyon projesi (*.telcam)");
}

void TelWindow::buildGuard() {
    ProjectGuard::Hooks h;
    h.fingerprint = [this] {
        if (m_drawing.empty() || !m_wire) return QByteArray();
        QByteArray b = QJsonDocument(m_wire->state()).toJson(QJsonDocument::Compact);
        return b + m_drawing.name.toUtf8() + QByteArray::number(qulonglong(m_drawing.items.size()));
    };
    h.writer = [this] {
        const wire::ProjectFile p{m_drawing, m_wire->state()};
        return [p](const QString &file) { return wire::saveProjectFile(file, p); };
    };
    h.save = [this] { return onSaveProject(false); };
    h.projectPath = [this] { return m_projectPath; };
    h.displayName = [this] { return m_projectPath.isEmpty() ? m_drawing.name : QFileInfo(m_projectPath).fileName(); };
    h.restore = [this](const QString &file, const QString &original) {
        m_recovering = true;
        const bool ok = openProject(file);
        m_recovering = false;
        if (!ok) return false;
        m_projectPath = original;
        statusBar()->showMessage(QStringLiteral("Otomatik kayıt geri yüklendi. Projeyi Kaydet ile kalıcı yapın."), 12000);
        return true;
    };
    m_guard = new ProjectGuard(this, QStringLiteral("tel"), QStringLiteral("telcam"), h);
    connect(m_guard, &ProjectGuard::modifiedChanged, this, [this] { updateTitle(); });
}

void TelWindow::closeEvent(QCloseEvent *e) {
    if (!m_guard->maybeSave()) {
        e->ignore();
        return;
    }
    m_guard->closed();
    e->accept();
}

WireSimDialog *TelWindow::openSim() {
    if (!m_wire || m_wire->cuts().empty()) {
        QMessageBox::information(this, QStringLiteral("3B Simülasyon"), QStringLiteral("Önce Dişi, Erkek, Ağızlı ya da 4 Eksen ile bir kesim ekle."));
        return nullptr;
    }
    auto *d = new WireSimDialog(m_drawing, m_wire->cuts(), m_wire->currentSettings(), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->onClamps = [this](const std::vector<wire::Clamp> &c, double dia, double gap) { m_wire->setClamps(c, dia, gap); };
    d->show();
    return d;
}

WireResumeDialog *TelWindow::openResume() {
    if (!m_wire || m_wire->cuts().empty()) {
        QMessageBox::information(this, QStringLiteral("Kaldığı Yerden Devam"), QStringLiteral("Önce yarım kalan işin projesini aç ya da bir kesim ekle."));
        return nullptr;
    }
    auto *d = new WireResumeDialog(m_wire);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
    return d;
}

cost::Job TelWindow::costJob() const {
    cost::Job j;
    j.module = QStringLiteral("tel");
    j.accent = QColor(0x2B, 0x6C, 0xD9);
    j.part = QFileInfo(m_drawing.name).completeBaseName();
    j.cycleMin = std::max(0.0, m_minutes);
    j.cycleNote = m_minutes > 0 ? QStringLiteral("Tahmin. Tezgah süresini yazın.") : QStringLiteral("Tahmin yok, tezgahtaki süreyi yazın.");
    j.materials = QStringList{QStringLiteral("Takım çeliği (1.2379, 1.2344)"), QStringLiteral("Yapı çeliği"), QStringLiteral("Paslanmaz"), QStringLiteral("Alüminyum"), QStringLiteral("Bakır"), QStringLiteral("Karbür (sert metal)")};
    j.densities = {7.7, 7.85, 7.9, 2.8, 8.9, 14.9};
    QPointF a, b;
    if (m_drawing.bounds(a, b)) {
        j.areaCm2 = (b.x() - a.x()) * (b.y() - a.y()) / 100;
        j.stockText = QStringLiteral("%1 × %2").arg(b.x() - a.x(), 0, 'f', 1).arg(b.y() - a.y(), 0, 'f', 1);
        j.thickness = m_wire->state().value("height").toDouble();
    }
    if (!m_projectPath.isEmpty()) j.path = QFileInfo(m_projectPath).absolutePath() + QLatin1Char('/');
    return j;
}

NcCheckDialog *TelWindow::openNcCheck(const QString &file) {
    NcCheckSetup s;
    s.dialect = nc::Dialect::Wire;
    s.control = QStringLiteral("Tel erozyon");
    s.code = m_drawing.empty() ? QString() : m_wire->ncText();
    s.baseName = QFileInfo(m_drawing.name).completeBaseName();
    if (const double h = m_wire->state().value("height").toDouble(); h > 0) s.wireHeight = h;
    s.scene = [](Viewer *v) { v->setStockVisible(false); };
    auto *d = new NcCheckDialog(std::move(s), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    if (!file.isEmpty()) d->openFile(file);
    d->show();
    return d;
}

void TelWindow::newProject() {
    m_drawing = Drawing2D();
    m_drawingCopy.reset();
    m_path.clear();
    m_projectPath.clear();
    resetWire();
    m_guard->markSaved();
    clearUndo();
    updateTitle();
}

bool TelWindow::saveProjectTo(const QString &path) {
    QString err;
    if (!wire::saveProjectFile(path, {m_drawing, m_wire->state()}, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje kaydedilemedi"), err);
        return false;
    }
    m_projectPath = path;
    m_guard->markSaved();
    updateTitle();
    recent::add(QStringLiteral("tel/recent"), path);
    QSettings().setValue(QStringLiteral("tel/projectDir"), QFileInfo(path).absolutePath());
    statusBar()->showMessage(QStringLiteral("Proje kaydedildi: %1").arg(QFileInfo(path).fileName()), 6000);
    return true;
}

bool TelWindow::onSaveProject(bool saveAs) {
    if (m_drawing.empty()) {
        QMessageBox::information(this, QStringLiteral("Proje"), QStringLiteral("Kaydedilecek bir şey yok: önce çizim ya da model açın."));
        return false;
    }
    QString path = m_projectPath;
    if (saveAs || path.isEmpty()) {
        QString dir = QSettings().value(QStringLiteral("tel/projectDir")).toString();
        if (dir.isEmpty() && !m_path.isEmpty()) dir = QFileInfo(m_path).absolutePath();
        const QString name = QFileInfo(m_projectPath.isEmpty() ? m_drawing.name : m_projectPath).completeBaseName() + QStringLiteral(".telcam");
        path = QFileDialog::getSaveFileName(this, QStringLiteral("Tel erozyon projesini kaydet"), dir.isEmpty() ? name : dir + QLatin1Char('/') + name, kTelFilter);
        if (path.isEmpty()) return false;
        if (!path.endsWith(QStringLiteral(".telcam"), Qt::CaseInsensitive)) path += QStringLiteral(".telcam");
    }
    return saveProjectTo(path);
}

void TelWindow::onOpenProject() {
    if (!m_guard->maybeSave()) return;
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Tel erozyon projesi aç"), QSettings().value(QStringLiteral("tel/projectDir")).toString(), kTelFilter);
    if (!path.isEmpty()) openProject(path);
}

bool TelWindow::openProject(const QString &path) {
    wire::ProjectFile p;
    QString err;
    if (!wire::loadProjectFile(path, p, &err)) {
        QMessageBox::warning(this, QStringLiteral("Proje açılamadı"), err);
        return false;
    }
    m_drawing = std::move(p.drawing);
    m_drawingCopy.reset();
    m_path.clear();
    m_projectPath = path;
    resetWire();
    m_wire->restoreState(p.state);
    m_guard->markSaved();
    clearUndo();
    if (!m_recovering) {
        recent::add(QStringLiteral("tel/recent"), path);
        QSettings().setValue(QStringLiteral("tel/projectDir"), QFileInfo(path).absolutePath());
    }
    updateTitle();
    m_ribbon->setCurrentPage(PageCut);
    statusBar()->showMessage(QStringLiteral("Proje açıldı: %1, %2 kontur kesilecek").arg(QFileInfo(path).fileName()).arg(m_wire->cutItems().size()), 8000);
    return true;
}

void TelWindow::resetWire() {
    if (m_wire) {
        m_center->layout()->removeWidget(m_wire);
        delete m_wire;
        m_wire = nullptr;
    }
    m_wire = new WireDialog(m_drawing, m_center);
    m_wire->setEmbedded();
    m_center->layout()->addWidget(m_wire);
    m_wire->show();
    onRibbonPage(m_ribbon->currentPage());
    connect(m_wire, &WireDialog::zeroRequested, this, &TelWindow::pickZero, Qt::QueuedConnection);
    connect(m_wire, &WireDialog::rebuilt, this, [this](int, double, double min) {
        m_minutes = min;
        updateSteps();
    });
    m_wire->onUpper = [this](int item, const std::vector<QPointF> &upper, int shift) { setUpper(item, upper, shift); };
    m_wire->setCutItems({});  // çizim açılınca hiçbir şekil kendiliğinden kesilmez
}

// ============================================================================
// Geri al / yinele: her fare / klavye işinden sonra son hal ile karşılaştırılır (UndoWatch)
// ============================================================================
TelWindow::UndoState TelWindow::undoState() {
    if (!m_drawingCopy) m_drawingCopy = std::make_shared<Drawing2D>(m_drawing);
    return {m_drawingCopy, m_path, m_projectPath, QString(), m_wire->state()};
}

void TelWindow::clearUndo() {
    m_undo.clear();
    m_redo.clear();
    m_base = undoState();
    updateUndoActions();
}

void TelWindow::settleUndo() {
    UndoState now = undoState();
    if (now.drawing == m_base.drawing && now.wire == m_base.wire) return;
    if (m_base.drawing->empty()) {  // boş sayfa: ilk çizim başlangıçtır
        m_base = std::move(now);
        return;
    }
    QString label = QStringLiteral("kesim ayarı");
    auto differs = [&](const char *k) { return now.wire.value(QLatin1String(k)) != m_base.wire.value(QLatin1String(k)); };
    if (now.drawing != m_base.drawing && now.path == m_base.path && now.drawing->items.size() == m_base.drawing->items.size() && now.drawing->name == m_base.drawing->name) label = differs("zero") ? QStringLiteral("sıfır noktası") : QStringLiteral("4 eksen kesim");
    else if (now.drawing != m_base.drawing) label = QStringLiteral("\"%1\" açıldı").arg(m_drawing.name);
    else if (differs("machine")) label = QStringLiteral("tezgah");
    else if (differs("items") || differs("roles") || differs("entries")) label = QStringLiteral("kesim seçimi");
    else if (differs("kind")) label = QStringLiteral("kesim tipi");
    else if (differs("sequence") || differs("manual") || differs("phaseOrder")) label = QStringLiteral("paso sırası");
    else if (differs("own")) label = QStringLiteral("kesimin ayarı");
    else if (differs("clamps")) label = QStringLiteral("bağlama");
    else if (differs("starts")) label = QStringLiteral("giriş deliği");
    else if (differs("passes")) label = QStringLiteral("paso ayarı");
    const qint64 t = QDateTime::currentMSecsSinceEpoch();
    const bool merge = label == QStringLiteral("kesim ayarı") && !m_undo.empty() && m_undo.back().label == label && t - m_undoAt < 1500;  // art arda artan değer
    m_undoAt = t;
    if (!merge) {
        m_base.label = label;
        m_undo.push_back(std::move(m_base));
        if (m_undo.size() > 100) m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
    m_base = std::move(now);
    updateUndoActions();
}

void TelWindow::stepUndo(std::vector<UndoState> &from, std::vector<UndoState> &to, const QString &text) {
    settleUndo();
    if (from.empty()) {
        statusBar()->showMessage(QStringLiteral("Yapılacak bir adım yok."), 3000);
        return;
    }
    UndoState s = std::move(from.back()), cur = undoState();
    from.pop_back();
    cur.label = s.label;
    to.push_back(std::move(cur));
    if (s.drawing != m_drawingCopy) {
        m_drawing = *s.drawing;
        m_drawingCopy = s.drawing;
        m_path = s.path;
        m_projectPath = s.projectPath;
        resetWire();
    }
    m_wire->restoreState(s.wire);
    m_base = undoState();
    updateTitle();
    updateUndoActions();
    statusBar()->showMessage(QStringLiteral("%1: %2").arg(text, s.label), 5000);
}

void TelWindow::updateUndoActions() {
    if (!m_aUndo) return;
    m_aUndo->setEnabled(!m_undo.empty());
    m_aRedo->setEnabled(!m_redo.empty());
    m_aUndo->setToolTip(m_undo.empty() ? QStringLiteral("Geri al (Ctrl+Z)") : QStringLiteral("Geri al: %1 (Ctrl+Z)").arg(m_undo.back().label));
    m_aRedo->setToolTip(m_redo.empty() ? QStringLiteral("Yinele (Ctrl+Y)") : QStringLiteral("Yinele: %1 (Ctrl+Y)").arg(m_redo.back().label));
}

// ============================================================================
// Kesim ekleme
// ============================================================================
void TelWindow::beginCut(int card) {
    if (m_drawing.empty()) {
        QMessageBox::information(this, QStringLiteral("Kesim"), QStringLiteral("Önce çizim ya da model aç."));
        return;
    }
    m_ribbon->setCurrentPage(PageCut);
    m_wire->beginCut(card);
}

// 4 eksen: üst şekil çizime yazılır, program sonra hesaplanır
void TelWindow::setUpper(int item, const std::vector<QPointF> &upper, int shift) {
    settleUndo();
    Polyline2D &p = m_drawing.items[size_t(item)];
    p.paired = p.paired && p.upper == upper;
    p.upper = upper;
    p.upperShift = upper.empty() ? 0 : shift;
    m_drawingCopy.reset();
}

void TelWindow::pickZero() {
    if (m_drawing.empty()) {
        QMessageBox::information(this, QStringLiteral("Sıfır Noktası"), QStringLiteral("Önce çizim ya da model aç."));
        return;
    }
    wireui::ZeroDialog d(m_drawing, m_wire->selectedContours(), m_wire->drawingZero(), this);
    if (d.exec() == QDialog::Accepted) setZero(d.zero());
}

void TelWindow::setZero(QPointF at) {
    if (std::hypot(at.x(), at.y()) < 1e-9) return;
    settleUndo();
    m_drawing.translate(-at);
    m_drawingCopy.reset();
    m_wire->moveDrawing(-at);
    statusBar()->showMessage(QStringLiteral("Sıfır noktası değişti. Tezgahta da aynı yeri sıfırla."), 8000);
}

// Örnek plakada tıklanarak eklenen kesimler (ekran görüntüsü, sınama)
void TelWindow::contourDemo(int page) {
    if (qEnvironmentVariableIsSet("FURCAM_TELMAK")) m_wire->setMachine(qEnvironmentVariableIntValue("FURCAM_TELMAK"));  // 0 Sodick, 1 FX30
    const auto add = [this](int card, double angle, QPointF shape, QPointF hole, QPointF entry) {
        beginCut(card);
        if (card < 2) m_wire->setWall(angle != 0, angle);
        for (QPointF p : {shape, hole, entry}) m_wire->clickPreview(p);
        m_wire->cancelCut();
    };
    if (page == 6 || page == 7) {  // yan yana çizilmiş üst (daire) ve alt (köşeleri yuvarlak kare) şekil
        m_drawing = Drawing2D();
        m_drawing.name = QStringLiteral("ust-alt.dxf");
        m_drawing.items = {rectPl(0, 0, 50, 36, 6), circlePl(90, 18, 24), circlePl(25, 18, 1)};
        m_drawingCopy.reset();
        resetWire();
        m_wire->setThickness(40);
        beginCut(3);
        m_wire->setSide(0);
        m_wire->clickPreview({102, 18});
        m_wire->clickPreview({0, 18});
        if (page == 6) return m_wire->hoverPreview({25.4, 18});
        m_wire->clickPreview({25, 18});
        m_wire->clickPreview({0, 18});
        m_wire->cancelCut();
        return;
    }
    if (m_drawing.empty()) loadSample();
    add(0, 0, {20, 50}, {30, 50}, {20, 50});
    add(0, 1.5, {90, 50}, {115, 50}, {90, 50});
    add(0, 0, {45, 18}, {45, 15}, {45, 18});
    if (page == 5) add(0, 0, {150, 86}, {150, 90}, {150, 86});  // pabucun yanındaki delik
    else add(1, 0, {0, 50}, {-6, 50}, {0, 50});
    if (page == 2) m_wire->orderPreset(0), m_wire->showOrder();
    if (page == 3) {
        beginCut(0);
        m_wire->setWall(true, 1);
        m_wire->clickPreview({120, 90});
        m_wire->clickPreview({128, 82});
        m_wire->hoverPreview({140, 82.4});
    }
    if (page == 8) {
        m_wire->setThickness(40);
        m_wire->isoView();
        beginCut(0);
        m_wire->setWall(true, 1);
        m_wire->clickPreview({120, 90});
        m_wire->clickPreview({128, 82});
        m_wire->hoverPreview({140, 82.4});
    }
    if (page == 4) QTimer::singleShot(300, m_wire, [this] { m_wire->editContours({1}); });
    if (page == 5) m_wire->setClamps({{{-8, 50}}, {{160, 90}, 60, 25, 20}}, 40, 0.1);
}


void TelWindow::findDatabase(const QStringList &where) {
    if (!m_dbFinder) {
        m_dbFinder = new wiredb::Finder(this);
        connect(m_dbFinder, &wiredb::Finder::found, this, [this](bool sodick, const QString &file) {
            statusBar()->showMessage(QStringLiteral("Kesim koşulu veritabanı bulundu, alınıyor: %1").arg(QDir::toNativeSeparators(file)), 60000);
            if (m_wire) m_wire->dbSearch(sodick, file);
        });
        connect(m_dbFinder, &wiredb::Finder::done, this, [this](bool sodick, bool ok) {
            statusBar()->showMessage((ok ? QStringLiteral("%1 koşul tablosu hazır: Kesim > Koşullar") : QStringLiteral("%1 koşul veritabanı okunamadı: Koşullar'dan kendin seç"))
                                         .arg(sodick ? QStringLiteral("Sodick") : QStringLiteral("Mitsubishi")), 15000);
            if (m_wire) m_wire->dbArrived(sodick, ok);
        });
    }
    m_dbFinder->start(where.isEmpty() ? wiredb::roots() : where);
}

int TelWindow::databaseTest(const QString &dir) {
    loadSample();
    if (!m_wire) return 2;
    QEventLoop loop;
    findDatabase({dir});
    connect(m_dbFinder, &wiredb::Finder::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    loop.exec();
    m_wire->setMachine(0);  // önceki oturum Mitsubishi'de kalmış olabilir
    return wiredb::ready(wiredb::csvPath(true)) && m_wire->dbRows() > 0 ? 0 : 1;
}

int TelWindow::selfTest() {
    // Örnek plaka: matrisler ve delikler genel ayarla kesilir (eski projeler gibi)
    const auto sample = [this] {
        loadSample();
        m_wire->setCutItems({1, 2, 3, 4, 5, 6, 7, 8, 9});
    };
    const auto pump = [](int n = 6) { for (int k = 0; k < n; ++k) QCoreApplication::processEvents(); };
    loadSample();
    int fails = wheelSelfTest(this);
    auto check = [&](bool ok, const QString &what) {
        if (!ok) {
            ++fails;
            CrashGuard::breadcrumb(QStringLiteral("SINAMA HATASI: %1").arg(what));
            qWarning("%s", qPrintable(what));
        }
    };
    check(m_wire && m_wire->cutItems().empty() && m_wire->ncText().isEmpty() && !m_wire->cutting(), QStringLiteral("çizim açılınca kendiliğinden kesim seçildi"));
    sample();
    check(m_wire->cutItems().size() == 9 && !m_wire->ncText().isEmpty(), QStringLiteral("NC üretilmedi"));
    m_wire->setCutItems({});
    check(m_wire->ncText().isEmpty(), QStringLiteral("kesim kalmayınca NC boş olmalı"));
    // Proje: seçim, başlangıç deliği, tezgah ve pasolar kaydedilip aynı NC ile açılmalı
    for (int machine : {0, 1}) {
        sample();
        QJsonObject st = m_wire->state();
        st["machine"] = machine;
        st["items"] = QJsonArray{1, 3, 5};
        st["starts"] = QJsonArray{QJsonArray{1, 30.0, 40.0}};
        st["name"] = QStringLiteral("DENEME");
        st["passes"] = QJsonArray{QJsonObject{{"cond", "014 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00"}, {"e", 1231}, {"f", 2.5}, {"off", 0.17}},
                                  QJsonObject{{"cond", "002 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00"}, {"e", 1232}, {"f", 4.5}, {"off", 0.13}}};
        m_wire->restoreState(st);
        check(m_guard->isModified(), QStringLiteral("değişiklik fark edilmedi"));
        const QString nc = m_wire->ncText();
        check(m_wire->cutItems() == std::vector<int>({1, 3, 5}) && (machine == 1 || nc.contains(QStringLiteral("DENEME"))), QStringLiteral("durum yüklenemedi"));
        QTemporaryDir tmp;
        const QString file = tmp.filePath(QStringLiteral("Örnek Kalıp.telcam"));
        check(saveProjectTo(file) && !m_guard->isModified(), QStringLiteral(".telcam kaydedilemedi"));
        newProject();
        check(m_wire->ncText().isEmpty(), QStringLiteral("yeni proje boş değil"));
        check(openProject(file), QStringLiteral(".telcam açılamadı"));
        check(m_wire->ncText() == nc, QStringLiteral("açılan projenin NC kodu farklı"));
        check(m_wire->cutItems() == std::vector<int>({1, 3, 5}), QStringLiteral("seçim farklı"));
        check(!m_guard->isModified(), QStringLiteral("açılan proje değişmiş sayıldı"));
        m_wire->setAxes(1 - m_wire->state().value("axes").toInt());
        check(m_guard->autoSaveNow(true), QStringLiteral("otomatik kayıt yazılamadı"));
    }
    m_wire->setAxes(0);
    sample();
    // Geri al / yinele: her ayar, seçim, tezgah ve çizim açma
    {
        const QJsonObject keep = m_wire->state();  // ayarlar bilgisayarda saklanır: sınama iz bırakmasın
        clearUndo();
        settleUndo();
        check(m_undo.empty(), QStringLiteral("geri al: değişiklik yokken adım yazıldı"));
        std::vector<QJsonObject> states;
        std::vector<QString> ncs;
        auto step = [&](const char *label, const std::function<void()> &change) {
            states.push_back(m_wire->state());
            ncs.push_back(m_wire->ncText());
            m_undoAt = 0;
            change();
            settleUndo();
            check(m_undo.size() == states.size() && m_undo.back().label == QString::fromUtf8(label), QStringLiteral("geri al: adım yazılmadı: ") + QString::fromUtf8(label));
        };
        auto set = [&](const char *k, const QJsonValue &v) {
            QJsonObject o = m_wire->state();
            o[QLatin1String(k)] = v;
            m_wire->restoreState(o);
        };
        step("kesim seçimi", [&] { m_wire->setCutItems({1, 2, 3, 4, 5, 6, 7, 8, 9, 10}); });
        step("giriş deliği", [&] { set("starts", QJsonArray{QJsonArray{1, 30.0, 40.0}}); });
        step("kesim ayarı", [&] { set("lead", 9.5 - m_wire->state().value("lead").toDouble()); });
        step("kesim tipi", [&] { set("kind", 1 - m_wire->state().value("kind").toInt()); });
        step("kesimin ayarı", [&] { m_wire->setOwn({1, 4}, [](wire::ContourSettings &c) { c.leadLen = 4.5; c.cw = !c.cw; }); });
        step("paso sırası", [&] { m_wire->orderPreset(m_wire->state().value("sequence").toInt() == 0 ? 0 : 1); });
        step("tezgah", [&] { set("machine", 1 - m_wire->state().value("machine").toInt()); });
        step("\"baska.dxf\" açıldı", [&] {
            Drawing2D d;
            d.name = QStringLiteral("baska.dxf");
            d.items.push_back(rectPl(0, 0, 30, 20, 2));
            m_drawing = std::move(d);
            m_drawingCopy.reset();
            resetWire();
        });
        const QJsonObject last = m_wire->state();
        for (int round = 0; round < 2; ++round) {
            for (size_t i = states.size(); i-- > 0;) {
                stepUndo(m_undo, m_redo, QStringLiteral("Geri alındı"));
                check(m_wire->state() == states[i] && m_wire->ncText() == ncs[i], QStringLiteral("geri al: %1. adım geri gelmedi").arg(i + 1));
            }
            check(m_undo.empty() && m_drawing.items.size() == 11, QStringLiteral("geri al: başa dönülmedi"));
            for (size_t i = 0; i < states.size(); ++i) stepUndo(m_redo, m_undo, QStringLiteral("Yinelendi"));
            check(m_wire->state() == last && m_drawing.items.size() == 1, QStringLiteral("yinele: son hal gelmedi"));
        }
        m_wire->restoreState(keep);
        sample();
        clearUndo();
    }
    // NC Kontrol: programın kendi yazdığı kod okununca hareketler çıkmalı, uyarı olmamalı, pencerede kesik yazı kalmamalı
    {
        NcCheckDialog *nd = openNcCheck();
        for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
        check(nd->program().steps.size() > 5, QStringLiteral("NC kontrol: hareket okunmadı"));
        check(nd->program().count(nc::Issue::Error) == 0, QStringLiteral("NC kontrol: kendi kodunda hata buldu"));
        nd->gotoLine(int(nd->program().steps.size()) / 2);
        for (const QString &b : dialogcheck::clipped(nd)) {
            check(false, QStringLiteral("kesik: ") + b);
            fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        }
        delete nd;
    }
    // 3B simülasyon: düşen her göbek plakadan eksilir
    {
        m_wire->setTabs(true);
        WireSimDialog *sd = openSim();
        check(sd && sd->sim().pieces() == int(m_wire->cuts().size()), QStringLiteral("simülasyonda düşen parça sayısı"));
        if (sd) {
            sd->setTime(sd->total() * 0.93);
            for (int k = 0; k < 6; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(sd, QStringLiteral("tel-simulasyon"));
            for (const QString &b : dialogcheck::clipped(sd)) check(false, QStringLiteral("kesik: ") + b);
            for (const QString &b : dialogundo::checkAction(sd, QStringLiteral("pabuç ekleme"), [sd] { sd->cornerClamps(); })) check(false, b);
            delete sd;
        }
        m_wire->setTabs(false);
        const QJsonObject keep = m_wire->state();
        for (int machine : {0, 1}) {
            QJsonObject o = keep;
            o["machine"] = machine;
            m_wire->restoreState(o);
            if (WireSimDialog *d = openSim()) {
                for (const QString &b : d->stageTest()) check(false, b);
                delete d;
            }
        }
        m_wire->restoreState(keep);
    }
    // Kontura özel ayar, paso sırası ve delik pencereleri
    for (int machine : {0, 1}) {
        const QJsonObject keep = m_wire->state();
        QJsonObject o = keep;
        o["machine"] = machine;
        o["passes"] = QJsonArray{QJsonObject{{"cond", "014 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00"}, {"e", 1231}, {"f", 2.5}, {"off", 0.198}},
                                 QJsonObject{{"cond", "002 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00"}, {"e", 1232}, {"f", 4.5}, {"off", 0.143}},
                                 QJsonObject{{"cond", "001 014 2215 000 282 +040.0 8.0 0105 0 000 0000 025 160 130 050 0000 00"}, {"e", 1233}, {"f", 5.5}, {"off", 0.131}}};
        m_wire->restoreState(o);
        const QString plain = m_wire->ncText();
        for (int page : {1, 2}) {
            m_ribbon->setCurrentPage(PageCut);
            m_wire->orderPreset(0);
            m_wire->setOwn({3}, [](wire::ContourSettings &c) { c.axes = wire::Axes::Taper; });
            m_wire->setOwn({8, 9}, [](wire::ContourSettings &c) { c.noCore = true; });
            if (page == 2) m_wire->showOrder();
            else m_wire->showContours();
            for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
            for (const QString &b : dialogcheck::clipped(this)) check(false, QStringLiteral("kesik: ") + b);
            dialogcheck::shoot(this, QStringLiteral("tel-kontur-%1-%2").arg(machine).arg(page));
        }
        const wire::Settings s = m_wire->currentSettings();
        check(s.own.size() == 3 && s.sequence == wire::Sequence::Phases && m_wire->ncText() != plain, QStringLiteral("kontura özel ayar programa geçmedi"));
        check(nc::read(m_wire->ncText(), nc::Dialect::Wire).count(nc::Issue::Error) == 0, QStringLiteral("paso sırası programında hata"));
        for (QListWidget *l : m_wire->findChildren<QListWidget *>()) {  // sürüklenen satır: ilk aşamada son kontur başa
            if (!l->dragEnabled() || l->count() != 9) continue;
            const int last = wire::schedule(m_wire->cuts(), s).runs.front().cut;
            l->model()->moveRow({}, l->count() - 1, {}, 0);
            for (int k = 0; k < 3; ++k) QCoreApplication::processEvents();
            const wire::Program pr = wire::schedule(m_wire->cuts(), m_wire->currentSettings());
            check(m_wire->currentSettings().phaseOrder[0].size() == 9 && pr.runs.front().cut != last && m_wire->cuts()[size_t(pr.runs.front().cut)].item == m_wire->currentSettings().phaseOrder[0].front(),
                  QStringLiteral("sürüklenen paso sırası programa geçmedi"));
            break;
        }
        for (int item : {1, 3, 8, 10}) {  // köşeli, konik, daire, açık çizgi
            wireui::ContourDialog cd(m_drawing, {item}, s, {}, QString(), true, this);
            check(wire::contourToJson(cd.value()) == wire::contourToJson(wire::settingsFor(s, item)) || item == 10, QStringLiteral("kontur penceresi ayarı değiştirdi: %1").arg(item));
            cd.show();
            for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
            if (machine == 1) dialogcheck::shoot(&cd, QStringLiteral("tel-ayar-%1").arg(item));
            for (const QString &b : dialogcheck::clipped(&cd)) check(false, QStringLiteral("kesik: ") + b);
            for (const char *name : {"+ Paso", "− Paso"})
                for (QPushButton *b : cd.findChildren<QPushButton *>())
                    if (b->text() == QString::fromUtf8(name))
                        for (const QString &x : dialogundo::checkAction(&cd, b->text(), [b] { b->click(); })) check(false, x);
        }
        m_wire->restoreState(keep);
    }
    // Otomatik bul, 3B seçim, üst profil, şablon ve bağlama
    {
        const QJsonObject keep = m_wire->state();
        const auto show = [&](QWidget *w, const QString &name) {
            w->show();
            for (int k = 0; k < 6; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(w, name);
            for (const QString &b : dialogcheck::clipped(w)) check(false, QStringLiteral("kesik: ") + b);
        };
        const Drawing2D sample0 = m_drawing;
        // Sıfır noktası: örnek plakada delik merkezi
        {
            clearUndo();
            wire::Settings before = m_wire->currentSettings();
            m_wire->setClamps({{{-8, 50}}}, before.headDia, before.headGap);
            m_wire->setStarts({{1, {45, 50}}}, 0);
            settleUndo();
            const std::vector<int> chosen = m_wire->cutItems();
            const QString nc = m_wire->ncText();
            const QPointF hole = m_drawing.items[4].center;
            const std::vector<wire::Cut> was = m_wire->cuts();
            wireui::ZeroDialog zd(m_drawing, {}, m_wire->drawingZero(), this);
            check(m_drawing.items[4].isCircle && zd.clickAt(hole + QPointF(0.3, 0.2), 1) && zd.zero() == hole, QStringLiteral("sıfır noktası: delik merkezine oturmadı"));
            show(&zd, QStringLiteral("tel-sifir"));
            zd.setCorner(1, 1);
            QPointF lo, hi;
            m_drawing.bounds(lo, hi);
            check(std::hypot(zd.zero().x() - (lo.x() + hi.x()) / 2, zd.zero().y() - (lo.y() + hi.y()) / 2) < 1e-6, QStringLiteral("sıfır noktası: plaka ortası"));
            zd.setCorner(0, 0);
            check(std::hypot(zd.zero().x(), zd.zero().y() - 100) < 1e-6, QStringLiteral("sıfır noktası: sol üst köşe"));
            setZero(hole);
            settleUndo();
            const wire::Settings s = m_wire->currentSettings();
            check(m_wire->cutItems() == chosen && std::hypot(m_drawing.items[4].center.x(), m_drawing.items[4].center.y()) < 1e-9, QStringLiteral("sıfır noktası: çizim kaymadı ya da seçim değişti"));
            check(s.clamps.size() == 1 && std::hypot(s.clamps[0].at.x() + 8 + hole.x(), s.clamps[0].at.y() - 50 + hole.y()) < 1e-9, QStringLiteral("sıfır noktası: pabuç kaymadı"));
            check(m_wire->cuts().size() == was.size(), QStringLiteral("sıfır noktası: kontur sayısı değişti"));
            for (const wire::Cut &a : was)
                for (const wire::Cut &b : m_wire->cuts())
                    if (a.item == b.item && a.cont == b.cont) check(std::hypot(b.start.x() + hole.x() - a.start.x(), b.start.y() + hole.y() - a.start.y()) < 1e-6, QStringLiteral("sıfır noktası: giriş yeri kaymadı"));
            check(m_wire->ncText() != nc && !m_undo.empty() && m_undo.back().label == QStringLiteral("sıfır noktası"), QStringLiteral("sıfır noktası: geri al adımı yok"));
            check(std::hypot(m_wire->drawingZero().x() + hole.x(), m_wire->drawingZero().y() + hole.y()) < 1e-9, QStringLiteral("sıfır noktası: eski yeri unutuldu"));
            m_wire->showGeneral();
            show(this, QStringLiteral("tel-sifir-sonra"));
            stepUndo(m_undo, m_redo, QStringLiteral("Geri alındı"));
            check(m_wire->ncText() == nc, QStringLiteral("sıfır noktası geri alınınca kod aynı değil"));
            stepUndo(m_redo, m_undo, QStringLiteral("Yinelendi"));
            setZero(m_wire->drawingZero());
            check(m_wire->ncText() == nc, QStringLiteral("çizimin kendi sıfırına dönünce kod aynı değil"));
        }
        // Küçük daire giriş deliği: plakasız matris, tıklama girişi değiştirmez, TP ile ağızlı kesim
        m_drawing = Drawing2D();
        m_drawing.items = {rectPl(0, 0, 60, 40, 6), circlePl(30, 30, 1), rectPl(100, 0, 130, 30, 0), circlePl(110, 10, 3)};
        m_drawingCopy.reset();
        resetWire();
        m_wire->setMachine(0);
        m_wire->setCutItems({0, 2, 3});
        {
            const auto start = [&](int item) {
                for (const wire::Cut &c : m_wire->cuts())
                    if (c.item == item) return c.start;
                return QPointF(-999, -999);
            };
            const auto at = [](QPointF a, double x, double y) { return std::hypot(a.x() - x, a.y() - y) < 1e-6; };
            const auto cutsItem = [&](int item) { return std::any_of(m_wire->cuts().begin(), m_wire->cuts().end(), [&](const wire::Cut &c) { return c.item == item; }); };
            check(at(start(0), 30, 30) && !cutsItem(1), QStringLiteral("küçük daire giriş deliği olmadı"));
            check(cutsItem(3), QStringLiteral("Ø3 delik kesilmiyor"));
            const QString nc = m_wire->ncText();
            for (int stage : {0, 1, 2}) {
                m_wire->setStage(stage);
                m_wire->clickPreview({8, 9});
                m_wire->clickPreview({50, 20});
            }
            m_wire->setStage(1);
            m_wire->showConditions();
            m_wire->clickPreview({8, 9});
            check(m_wire->ncText() == nc, QStringLiteral("çizime tıklayınca giriş yeri değişti"));
            m_wire->setKind(0);
            m_wire->setAxes(3);
            m_wire->setThickness(50);
            m_wire->setLandTp(45);
            const wire::Settings s = m_wire->currentSettings();
            check(s.machine == wire::Machine::Sodick, QStringLiteral("tezgah Sodick değil"));
            {
                check(std::fabs(s.landLen - 5) < 1e-9 && s.tp == 45 && s.tn == 0 && m_wire->ncText().contains(QStringLiteral("TP45.0;")), QStringLiteral("TP 45: ağız 5 mm olmadı"));
                check(m_wire->cuts().size() >= 2 && m_wire->cuts()[0].relief && std::fabs(wire::cutLength({m_wire->cuts()[0]}) - wire::cutLength({m_wire->cuts()[1]})) < 0.5, QStringLiteral("TP 45: açılı ve dik kesim aynı ölçüde değil"));
            }
            const QJsonObject st = m_wire->state();
            m_wire->restoreState(st);
            check(m_wire->state() == st, QStringLiteral("TP / giriş deliği ayarı projeden geri gelmedi"));
            if (wireui::ContourDialog cd(m_drawing, {0}, m_wire->currentSettings(), {}, QString(), false, this); true) {
                cd.show();
                for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
                dialogcheck::shoot(&cd, QStringLiteral("tel-kontur-tp"));
                for (const QString &b : dialogcheck::clipped(&cd)) check(false, QStringLiteral("kesik: ") + b);
            }
            m_wire->showGeneral();
            m_wire->setHighlight({});
            for (int k = 0; k < 6; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(this, QStringLiteral("tel-giris-tp"));
        }
        // Koşul tablosu: malzeme, tel, kalınlık ya da kafa durumu değişince kesim değerleri de değişir (uydurma tablo)
        {
            QTemporaryDir tmp;
            const QString csv = tmp.filePath(QStringLiteral("kosul.csv"));
            {
                QFile f(csv);
                check(f.open(QIODevice::WriteOnly), QStringLiteral("koşul tablosu yazılamadı"));
                f.write("FURCAM-TEL-KOSUL;1\nseq;machine;tech;material;wire_type;wire_dia_mm;wire;thickness_mm;cuts;nozzle;cutchar;surface;ra;cut_no;offset_mm;h;e;feed_mm_min;cond;ints\n");
                int seq = 0;
                const char *heads[] = {"Water3, Close", "Water3, Open-U", "Water3, Open", "Water3-33, Open"};
                for (const char *mat : {"Steel", "WC", "Al"})
                    for (const char *w : {"0.2mm Brass", "0.25mm Brass", "0.25mm SZW"})
                        for (int th : {15, 20})
                            for (const char *h : heads)
                                for (int cuts = 1; cuts <= 3; ++cuts) {
                                    ++seq;
                                    const double dia = QByteArray(w).startsWith("0.25") ? 0.25 : 0.2;
                                    for (int c : {1, 2, 3, 100}) {
                                        if (c != 100 && c > cuts) continue;
                                        const double off = c == 100 ? 0.01 : dia / 2 + 0.045 - 0.012 * (c - 1) + 0.0001 * (seq % 50);
                                        f.write(QStringLiteral("%1;VL;SODICK;%2;1;%3;%4;%5;%6;;%7;%8 Ry;;%9;%10;%11;0;0;%12 13 2215 0 %13 40 8 65 0 0 0 25 160 130 45 0 0 0;\n")
                                                    .arg(seq).arg(QLatin1String(mat)).arg(dia).arg(QLatin1String(w)).arg(th).arg(cuts).arg(QLatin1String(h)).arg(cuts == 1 ? 20 : cuts == 2 ? 15 : 8)
                                                    .arg(c).arg(off, 0, 'f', 4).arg(c % 100).arg(8 + seq % 10).arg(200 + seq).toUtf8());
                                    }
                                }
            }
            qputenv("FURCAM_TELDB", csv.toUtf8());
            m_wire->setAxes(0);
            m_wire->setThickness(15);
            m_wire->restoreState(m_wire->state());  // tabloyu okur
            const wire::Settings before = m_wire->currentSettings();
            check(before.condCut == wire::defaults(wire::Machine::Sodick).condCut || !before.condCut.isEmpty(), QStringLiteral("tablo okununca koşul silindi"));
            const auto cond = [&] { return m_wire->currentSettings().condCut + QString::number(m_wire->currentSettings().offCut); };
            QStringList seen;
            const auto differs = [&](const QString &what) {
                check(!seen.contains(cond()), QStringLiteral("koşul değişmedi: ") + what);
                seen << cond();
            };
            check(m_wire->pickDb(QStringLiteral("Steel"), QStringLiteral("0.25mm Brass"), 0, 1), QStringLiteral("tabloda çelik satırı yok"));
            differs(QStringLiteral("ilk seçim"));
            check(m_wire->pickDb(QStringLiteral("WC"), QStringLiteral("0.25mm Brass"), 0, 1), QStringLiteral("tabloda WC yok"));
            differs(QStringLiteral("malzeme"));
            check(m_wire->pickDb(QStringLiteral("WC"), QStringLiteral("0.2mm Brass"), 0, 1), QStringLiteral("tabloda 0,2 tel yok"));
            differs(QStringLiteral("tel"));
            check(m_wire->pickDb(QStringLiteral("WC"), QStringLiteral("0.2mm Brass"), 1, 1), QStringLiteral("üst kafa havada yok"));
            differs(QStringLiteral("üst kafa havada"));
            check(m_wire->pickDb(QStringLiteral("WC"), QStringLiteral("0.2mm Brass"), 3, 1), QStringLiteral("iki kafa havada yok"));
            differs(QStringLiteral("iki kafa havada"));
            check(m_wire->pickDb(QStringLiteral("Steel"), QStringLiteral("0.25mm Brass"), 3, 3) && m_wire->currentSettings().skims.size() == 2, QStringLiteral("3 pasolu satır iki ince paso vermedi"));
            const QString at15 = cond();
            m_wire->setThickness(20);
            check(cond() != at15, QStringLiteral("kalınlık değişince koşul değişmedi"));
            m_wire->setThickness(15);
            check(cond() == at15, QStringLiteral("kalınlık geri gelince koşul geri gelmedi"));
            const QJsonObject st = m_wire->state();
            m_wire->restoreState(st);
            check(m_wire->state() == st && cond() == at15, QStringLiteral("koşul seçimi projeden geri gelmedi"));
            m_wire->showConditions();
            for (int k = 0; k < 6; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(this, QStringLiteral("tel-kosul"));
            for (const QString &b : dialogcheck::clipped(this)) check(false, QStringLiteral("kesik: ") + b);
            QJsonObject o = st;
            o["sodickStyle"] = 1;
            o["corner"] = true;
            m_wire->restoreState(o);
            check(m_wire->ncText().contains(QStringLiteral("G104 X1.0;")) && m_wire->ncText().contains(QStringLiteral("N1 G90;\r\nN2 T94;\r\nN3 G54;")), QStringLiteral("EdgeCAM biçimi yazılmadı"));
            m_wire->showSodick();
            for (int k = 0; k < 6; ++k) QCoreApplication::processEvents();
            dialogcheck::shoot(this, QStringLiteral("tel-kosul-alt"));
            m_wire->restoreState(st);
            const std::vector<wire::Recipe> rec = wire::loadRecipes(csv);
            if (wireui::ContourDialog cd(m_drawing, {0}, m_wire->currentSettings(), rec, QStringLiteral("VL"), false, this); true) {
                cd.show();
                for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
                dialogcheck::shoot(&cd, QStringLiteral("tel-kontur-kosul"));
                for (const QString &b : dialogcheck::clipped(&cd)) check(false, QStringLiteral("kesik: ") + b);
            }
            qunsetenv("FURCAM_TELDB");
        }
        m_drawing = sample0;
        m_drawingCopy.reset();
        resetWire();
        clearUndo();
        // Dört kesim, tıklanarak: dik / açılı, şekil, giriş deliği, giriş yeri
        const QJsonObject before = m_wire->state();
        for (int machine : {0, 1}) {
            loadSample();
            m_wire->setMachine(machine);
            m_wire->setThickness(50);
            clearUndo();
            const auto cutOf = [&](int item) {
                for (const wire::Cut &c : m_wire->cuts())
                    if (c.item == item && !c.cont) return c;
                return wire::Cut();
            };
            const auto near = [](QPointF a, QPointF b) { return std::hypot(a.x() - b.x(), a.y() - b.y()) < 0.02; };
            using Step = WireDialog::CutStep;
            m_wire->clickPreview({20, 50});
            check(m_wire->cutItems().empty(), QStringLiteral("tür seçilmeden tıklayınca kesim eklendi"));
            beginCut(0);
            m_wire->clickPreview({20, 50});
            check(m_wire->cutStep() == Step::Choice, QStringLiteral("dik / açılı seçilmeden şekle geçildi"));
            m_wire->setWall(false);
            pump();
            if (machine == 0) dialogcheck::shoot(this, QStringLiteral("tel-secim-1"));
            for (const QString &b : dialogcheck::clipped(this)) check(false, QStringLiteral("kesik: ") + b);
            m_wire->clickPreview({80, -8});
            check(m_wire->cutStep() == Step::Shape, QStringLiteral("açık çizgi şekil sayıldı"));
            m_wire->clickPreview({20, 50});
            m_wire->clickPreview({10, 50});
            check(m_wire->cutStep() == Step::Start, QStringLiteral("dişide dışarıdaki giriş deliği kabul edildi"));
            m_wire->clickPreview({30.02, 45});
            check(m_wire->cutStep() == Step::Entry, QStringLiteral("giriş deliği alınmadı"));
            check(m_wire->cutItems().empty(), QStringLiteral("adımlar bitmeden kesim eklendi"));
            m_wire->isoView();  // döndürülmüş görünümde de tıklanan yer alınır
            pump();
            m_wire->pokePreview({20, 45});
            m_wire->topView();
            check(m_wire->cutItems() == std::vector<int>{1} && m_wire->cutStep() == Step::Shape, QStringLiteral("dişi kesim eklenmedi"));
            check(near(cutOf(1).start, {30, 45}) && near(cutOf(1).entry, {20, 45}), QStringLiteral("giriş deliği ya da giriş yeri tıklanan yer değil"));
            // Dairenin içindeki delik: merkezi alınır
            m_wire->clickPreview({48, 15});
            m_wire->clickPreview({45.3, 15.2});
            m_wire->clickPreview({48, 15});
            check(near(cutOf(8).start, {45, 15}) && near(cutOf(8).entry, {48, 15}), QStringLiteral("dairede giriş merkeze oturmadı"));
            // Açılı erkek: tür yalnız yeni şekle uygulanır
            beginCut(1);
            m_wire->setWall(true, -2);
            m_wire->clickPreview({0, 50});
            m_wire->clickPreview({30, 50});
            check(m_wire->cutStep() == Step::Start, QStringLiteral("erkekte içerideki delik kabul edildi"));
            m_wire->clickPreview({-6, 50});
            m_wire->clickPreview({160, 50});
            check(m_wire->cutStep() == Step::Entry, QStringLiteral("parçayı kesen giriş kabul edildi"));
            m_wire->clickPreview({0, 50});
            const wire::Settings s = m_wire->currentSettings();
            check(wire::settingsFor(s, 1).kind == wire::CutKind::Die && wire::settingsFor(s, 1).axes == wire::Axes::Two && cutOf(1).taper == 0, QStringLiteral("önceki kesimin türü değişti"));
            check(wire::settingsFor(s, 0).kind == wire::CutKind::Punch && std::fabs(cutOf(0).taper + 2) < 1e-9, QStringLiteral("açılı erkek kesim olmadı"));
            m_wire->cancelCut();
            pump();
            if (machine == 0) dialogcheck::shoot(this, QStringLiteral("tel-secim-2"));
            for (const QString &b : dialogcheck::clipped(this)) check(false, QStringLiteral("kesik: ") + b);
            settleUndo();
            check(!m_undo.empty() && m_undo.back().label == QStringLiteral("kesim seçimi"), QStringLiteral("kesim seçimi geri al adımı yok"));
            check(nc::read(m_wire->ncText(), nc::Dialect::Wire).count(nc::Issue::Error) == 0, QStringLiteral("tıklanan kesimlerin programında hata"));
            // Proje ve sıfır noktası: aynı kod
            const QString nc = m_wire->ncText();
            QTemporaryDir tmp;
            check(saveProjectTo(tmp.filePath(QStringLiteral("a.telcam"))) && openProject(tmp.filePath(QStringLiteral("a.telcam"))) && m_wire->ncText() == nc, QStringLiteral("tıklanan kesimler projede saklanmadı"));
            setZero({10, 10});
            check(near(cutOf(1).entry, {10, 35}), QStringLiteral("sıfır değişince giriş yeri kaymadı"));
            setZero(m_wire->drawingZero());
            check(m_wire->ncText() == nc, QStringLiteral("sıfır geri gelince kod aynı değil"));
            // Aynı şekil yeniden seçilince türü değişir, sil çıkarır; ağızlı ile açılı Sodick'te birlikte olmaz
            beginCut(2);
            m_wire->clickPreview({20, 50});
            check((m_wire->cutStep() == Step::Start) == (machine == 1), QStringLiteral("ağızlı ile açılı kesim denetimi"));
            m_wire->cancelCut();
            m_wire->removeCuts({0});
            check(m_wire->cutItems() == std::vector<int>({1, 8}), QStringLiteral("silinen kesim durdu"));
            beginCut(2);
            m_wire->setLandTp(45);
            pump();
            m_wire->clickPreview({20, 50});
            m_wire->clickPreview({30, 45});
            m_wire->hoverPreview({20.2, 45});
            pump();
            if (machine == 0) dialogcheck::shoot(this, QStringLiteral("tel-secim-3"));
            for (const QString &b : dialogcheck::clipped(this)) check(false, QStringLiteral("kesik: ") + b);
            m_wire->clickPreview({20, 45});
            m_wire->cancelCut();
            check(m_wire->cuts().size() == 3 && std::count_if(m_wire->cuts().begin(), m_wire->cuts().end(), [](const wire::Cut &c) { return c.item == 1 && c.relief && std::fabs(c.taper - 2) < 1e-9; }) == 1, QStringLiteral("ağızlı kesim olmadı"));
            if (machine == 0) check(m_wire->ncText().contains(QStringLiteral("TP45.0;")), QStringLiteral("ağızlı kesimde TP 45 yazılmadı"));
        }
        // Paylı iki göz ve iki pasolu erkek: tıklanan giriş yeri bağda ve ince pasoda da aynı
        loadSample();
        m_wire->setMachine(0);
        m_wire->setThickness(36);
        beginCut(0);
        m_wire->setWall(false);
        for (QPointF p : {QPointF(20, 50), QPointF(30, 50), QPointF(20, 50), QPointF(90, 50), QPointF(100, 50), QPointF(90, 50)}) m_wire->clickPreview(p);
        m_wire->cancelCut();
        m_wire->setOwn({1, 2}, [](wire::ContourSettings &c) { c.tabs = true, c.tabLen = 1, c.skims = {wire::Pass{c.condCut, c.eCode, c.feed, 0.13}}; });
        {
            const QString nc = m_wire->ncText();
            const wire::Settings s = m_wire->currentSettings();
            check(nc.count(QStringLiteral("REMAINS")) == 2 && nc.count(QStringLiteral("  CUT)")) == 2, QStringLiteral("tıklanan paylı kesimde REMAINS / CUT yok"));
            check(nc.contains(QStringLiteral("G01 X20.0 Y50.0")) && nc.contains(QStringLiteral("G01 X90.0 Y50.0")) && nc::read(nc, nc::Dialect::Wire).count(nc::Issue::Error) == 0, QStringLiteral("paylı kesimde giriş yeri tıklanan yer değil"));
            check(s.entries.size() == 2 && wire::settingsFor(s, 1).tabs, QStringLiteral("kesimin kendi bağı uygulanmadı"));
        }
        // 4 eksen: tek çizimde önce üst, sonra alt şekil; simülasyonda NC telle yürür
        for (int machine : {0, 1}) {
            loadSample();
            m_wire->setMachine(machine);
            contourDemo(6);
            pump();
            if (machine == 0) dialogcheck::shoot(this, QStringLiteral("tel-ust-alt"));
            for (const QString &b : dialogcheck::clipped(this)) check(false, QStringLiteral("kesik: ") + b);
            contourDemo(7);
            const wire::Settings s = m_wire->currentSettings();
            check(int(s.machine) == machine && m_wire->cuts().size() == 1 && m_wire->cuts()[0].xyuv() && std::fabs(wire::partThickness(s) - 40) < 1e-6, QStringLiteral("iki şekilden 4 eksen çıkmadı"));
            if (m_wire->cuts().empty()) continue;
            QPointF a, b;
            Polyline2D up;
            up.pts = m_drawing.items[0].upper;
            up.bounds(a, b);
            check(std::hypot((a.x() + b.x()) / 2 - 25, (a.y() + b.y()) / 2 - 18) < 0.05, QStringLiteral("yan yana çizilen üst şekil altın ortasına gelmedi"));
            check(std::hypot(m_wire->cuts()[0].start.x() - 25, m_wire->cuts()[0].start.y() - 18) < 1e-6 && std::hypot(m_wire->cuts()[0].entry.x(), m_wire->cuts()[0].entry.y() - 18) < 0.02, QStringLiteral("4 eksende giriş tıklanan yer değil"));
            check(std::fabs((machine ? s.z2 - s.z1 : std::fabs(s.tp - s.tn)) - 40) < 1e-6, QStringLiteral("düzlemler kalınlığa gelmedi"));
            check(nc::read(m_wire->ncText(), nc::Dialect::Wire).count(nc::Issue::Error) == 0, QStringLiteral("iki şekil programında hata"));
            {
                QTemporaryDir tmp;
                const QString nc = m_wire->ncText();
                check(saveProjectTo(tmp.filePath(QStringLiteral("a.telcam"))) && openProject(tmp.filePath(QStringLiteral("a.telcam"))) && m_wire->ncText() == nc, QStringLiteral("4 eksen kesim projede saklanmadı"));
            }
            if (WireSimDialog *sd = openSim()) {
                check(sd->nc().text.join(QStringLiteral("\r\n")).trimmed() == m_wire->ncText().trimmed(), QStringLiteral("simülasyondaki kod programla aynı değil"));
                for (int mode : {0, 1, 2, 3}) {
                    sd->setGlass(mode % 2 == 0);
                    sd->setAngleColors(mode < 2);
                    sd->setLines(mode);
                    sd->look(mode);
                    sd->setFollow(mode == 3);
                    sd->setTime(sd->total() * (0.2 + 0.2 * mode));
                    QCoreApplication::processEvents();
                }
                sd->look(0);
                sd->setFollow(false);
                sd->setTime(0);
                int steps = 0;
                for (int was = -2; sd->line() != was && steps < 5000; ++steps) was = sd->line(), sd->stepLine(1);
                check(steps > 10, QStringLiteral("satır satır yürümedi"));
                sd->setTime(0);
                int stops = 0;
                for (int k = 0; k < 50 && sd->time() < sd->total() - 1e-6; ++k) stops += sd->advance(sd->total());
                check(stops == int(sd->nc().stops.size()) && stops > 0, QStringLiteral("M00'da durmadı"));
                sd->setTime(sd->total() * 0.55);
                show(sd, QStringLiteral("tel-simulasyon-uv"));
                delete sd;
            }
            sample();
        }
        m_wire->restoreState(before);
        // Bağlama: kafanın girdiği pabuç bulunur, kaldırınca uyarı biter
        contourDemo(5);
        WireSimDialog *sd = openSim();
        check(sd && !sd->hits().empty() && sd->hits()[0].clamp == 1, QStringLiteral("bağlama çarpması bulunmadı"));
        if (sd) {
            sd->showClamps(true);
            sd->gotoHit(0);
            show(sd, QStringLiteral("tel-baglama"));
            const wire::SimPose at = sd->sim().at(sd->time());
            check(std::hypot(double(at.low.x()) - sd->hits()[0].at.x(), double(at.low.y()) - sd->hits()[0].at.y()) < 0.5, QStringLiteral("çarpma yerine gidilmedi"));
            delete sd;
        }
        m_wire->setClamps({}, 50, 0.1);
        sample();
        m_wire->restoreState(keep);
        clearUndo();
    }
    // Ağızlı matris ve kaldığı yerden devam
    for (int machine : {0, 1}) {
        const QJsonObject keep = m_wire->state();
        QJsonObject o = keep;
        o["machine"] = machine;
        o["tp"] = 30.0; o["tn"] = 0.0; o["z1"] = 0.0; o["z2"] = 30.0; o["z5"] = 45.0;
        o["land"] = 6.0; o["taper"] = 1.0; o["landSide"] = 0;
        m_wire->restoreState(o);
        const size_t plain = m_wire->cuts().size();
        m_wire->setAxes(3);
        check(m_wire->cuts().size() == 2 * plain, QStringLiteral("ağızlı matris: iki kesim olmalı"));
        for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
        if (machine == 0) dialogcheck::shoot(this, QStringLiteral("tel-agiz"));
        if (WireSimDialog *sd = openSim()) {
            check(sd->sim().pieces() == int(plain), QStringLiteral("ağızlı matris: düşen parça sayısı"));
            sd->setTime(sd->total());
            for (int k = 0; k < 6; ++k) QCoreApplication::processEvents();
            if (machine == 0) dialogcheck::shoot(sd, QStringLiteral("tel-agiz-sim"));
            delete sd;
        }
        m_wire->setAxes(0);
        if (WireResumeDialog *rd = openResume()) {
            for (const QString &b : dialogundo::checkAction(rd, QStringLiteral("kaldığı yer"), [rd] { rd->setPlace(0, 5); })) check(false, b);
            int line = 0;  // köşeli ilk konturun kaba pasosunda ortadaki satır
            const wire::Program pr = wire::schedule(m_wire->cuts(), m_wire->currentSettings());
            for (const wire::NcMark &m : m_wire->marks())
                if (m.seg == 4 && !line) line = m.n;
            check(line > 0 && pr.runs[size_t(wire::resumeFromLine(m_wire->marks(), pr, line).run)].pass == 1, QStringLiteral("N satırından yer"));
            rd->setLine(line);
            for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
            check(rd->plan().backwards && !rd->code().isEmpty() && rd->code() != m_wire->ncText(), QStringLiteral("devam programı"));
            check(nc::read(rd->code(), nc::Dialect::Wire).count(nc::Issue::Error) == 0, QStringLiteral("devam programında hata"));
            if (machine == 0) dialogcheck::shoot(rd, QStringLiteral("tel-devam"));
            for (const QString &b : dialogcheck::clipped(rd)) check(false, QStringLiteral("kesik: ") + b);
            delete rd;
        }
        m_wire->restoreState(keep);
    }
    {
        cost::Dialog cd(costJob(), this);
        cd.show();
        for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
        dialogcheck::shoot(&cd, QStringLiteral("tel-maliyet"));
        for (const QString &b : dialogcheck::clipped(&cd)) {
            check(false, QStringLiteral("kesik: ") + b);
            fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        }
    }
    // Yazılar ve düğmeler sığıyor mu
    show();
    for (QTabWidget *tw : findChildren<QTabWidget *>())
        for (int i = 0; i < tw->count(); ++i) {
            tw->setCurrentIndex(i);
            for (int k = 0; k < 3; ++k) QCoreApplication::processEvents();
            for (const QString &b : dialogcheck::clipped(this)) {
                check(false, QStringLiteral("kesik: ") + b);
                fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
            }
        }
    return fails == 0 ? 0 : 1;
}

archive::Hooks TelWindow::archiveHooks() {
    archive::Hooks h;
    h.program = QStringLiteral("tel");
    h.suffix = QStringLiteral("telcam");
    h.guard = m_guard;
    h.nc = [this](QString *ext) {
        *ext = QStringLiteral("nc");
        return m_wire ? m_wire->ncText() : QString();
    };
    h.picture = [this] { return centralWidget()->grab().toImage().scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation); };
    return h;
}
