#include "Pictograms.h"
#include "MainWindow.h"
#include "PathEditDialog.h"
#include "ModelWorkspace.h"
#include "NcCheckDialog.h"
#include "FixtureDialog.h"
#include "ProjectGuard.h"
#include "Theme.h"
#include "ViewCard.h"
#include "DialogCheck.h"
#include <QToolButton>
#include <QPushButton>
#include "CadImport.h"
#include <map>
#include "FeatureDialogs.h"
#include <QSettings>
#include <QScrollArea>
#include "CrashGuard.h"

#include "Checks.h"

#include "OpDialogBase.h"
#include "OperationDialog.h"

#include <memory>
#include "PostM80.h"
#include "FaceBar.h"
#include "SurfaceSelect.h"
#include "StockBody.h"
#include "Simulation.h"
#include "Snap.h"
#include "TestParts.h"
#include "ToolEditDialog.h"
#include <QTabBar>
#include <QTabWidget>
#include "ToolLibraryDialog.h"
#include "ToolPictures.h"
#include "Viewer.h"
#include "Ribbon.h"
#include "DwgImport.h"
#include "DxfNotice.h"
#include "UndoWatch.h"
#include <QStackedWidget>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include <algorithm>
#include <atomic>
#include <limits>
#include <cmath>

namespace {
constexpr int kRoleOp = Qt::UserRole + 1;    // İşlem indeksi
constexpr int kRoleTool = Qt::UserRole + 3;  // Takım düğümü: T numarası
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setAppModule(AppModule::Mill);
    applyAppTheme(savedTheme());  // parçalar kurulmadan önce: yazı tipi ve renkler hepsine ulaşsın
    setWindowTitle(QStringLiteral("FurCam Freze %1").arg(QApplication::applicationVersion()));
    resize(1400, 860);

    {
        auto *central = new QWidget;
        auto *cl = new QVBoxLayout(central);
        cl->setContentsMargins(0, 0, 0, 0);
        cl->setSpacing(0);
        m_viewer = new Viewer(central);
        cl->addWidget(m_setupBar = new QWidget(central));  // bağlama sekmeleri: birden çok bağlama varsa görünür
        m_setupBar->hide();
        cl->addWidget(m_viewer, 1);
        m_centerStack = new QStackedWidget;
        setCentralWidget(m_centerStack);
        buildSimBar();
        cl->addWidget(m_simBar);
        m_centerStack->addWidget(new QWidget);  // 0: başlangıç ekranı (aşağıda kurulur)
        m_centerStack->addWidget(central);       // 1: 3B çalışma alanı
        m_modeler = new ModelWorkspace;
        m_centerStack->addWidget(m_modeler);     // 2: Modelleme
    }
    m_viewCard = new ViewCard(m_viewer);
    applyCycleSettings();
    connect(m_viewCard->primary(), &QPushButton::clicked, this, [this] {
        if (m_selectedOp >= 0) onEditOperation(m_selectedOp);
        else showRibbonPage(3);  // seçili unsurlara işlem ekle: İşleme adımı
    });
    connect(m_viewCard->secondary(), &QPushButton::clicked, this, [this] {
        if (m_selectedOp >= 0) onSimulate(true);
        else {
            std::fill(m_featSel.begin(), m_featSel.end(), 0);
            updateFeatureSelectionInTree();
            refreshOverlay();
        }
    });
    connect(m_viewer, &Viewer::pointPicked, this, &MainWindow::onPointPicked);
    connect(m_viewer, &Viewer::emptyPicked, this, [this](bool add) {
        if (add || m_features.empty()) return;
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });

    loadDepot();
    buildGuard();
    m_undoWatch = new UndoWatch(this, [this] { settleUndo(); }, [this] { return !m_simRunning && !m_cancelFlag && !modelActive(); });
    clearUndo();

    buildSetupPanel();
    buildMenus();
    {
        QWidget *old = m_centerStack->widget(0);
        m_centerStack->removeWidget(old);
        old->deleteLater();
        m_centerStack->insertWidget(0, buildStartPage());
        m_centerStack->setCurrentIndex(0);
    }
    buildExtraPanels();
    connect(m_showStock, &QCheckBox::toggled, this, [this](bool on) {
        if (on == layerOn(QStringLiteral("stock"))) return;
        if (on) m_layerOff.erase(QStringLiteral("stock")); else m_layerOff.insert(QStringLiteral("stock"));
        m_layerKeys.clear();
        refreshLayers();
    });
    refreshTree();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("Hazır. Dosya menüsünden STL modeli veya DXF çizimi açın, ya da test parçası oluşturun."));
}

QString MainWindow::toolLibraryPath() const {
    return opmem::dataFile(QStringLiteral("takimlar.json"));
}



Bounds MainWindow::modelBounds() const {
    Bounds b = m_mesh.bounds();
    if (b.valid) return b;
    QPointF mn, mx;
    if (m_drawing.bounds(mn, mx)) {
        b.expand(QVector3D(float(mn.x()), float(mn.y()), 0));
        b.expand(QVector3D(float(mx.x()), float(mx.y()), float(m_dxfThickness ? m_dxfThickness->value() : 20.0)));
    }
    return b;
}

MachiningContext MainWindow::context() const {
    MachiningContext c;
    c.mesh = m_mesh.empty() ? nullptr : &m_mesh;
    c.drawing = m_drawing.empty() ? nullptr : &m_drawing;
    c.model = modelBounds();
    c.stock = m_stock.box(c.model);
    c.stockCyl = m_stock.cylinder(c.model, c.stockC, c.stockR);
    if (c.stockCyl && m_stock.innerDiameter > 1e-6) c.stockInnerR = std::min(m_stock.innerDiameter / 2.0, c.stockR - 0.5);
    c.stockBody = m_stock.body;
    c.aAxis = m_stock.rotaryCenter(c.model, c.aY, c.aZ);
    c.tools = &m_tools;
    c.features = m_features.empty() ? nullptr : &m_features;
    return c;
}

bool MainWindow::openModel(const QString &path) {
    CrashGuard::breadcrumb(QStringLiteral("Model açılıyor: %1").arg(path));
    Mesh m;
    QString err;
    bool ok;
    std::vector<cadimport::CadPoint> cadPts;
    if (cadimport::isCadFile(path)) {
        // STEP / IGES: katı model üçgenlere çevrilir (büyük dosyada birkaç saniye sürebilir)
        QApplication::setOverrideCursor(Qt::WaitCursor);
        statusBar()->showMessage(QStringLiteral("%1 okunuyor, üçgenlere çevriliyor…").arg(QFileInfo(path).fileName()));
        QApplication::processEvents();
        ok = cadimport::load(path, m, 0.01, &err, &cadPts);
        QApplication::restoreOverrideCursor();
    } else {
        ok = m.loadStl(path, &err);
    }
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Model açılamadı"), err);
        return false;
    }
    resetSetups();
    m_ops.clear();  // eski parçanın işlemleri: unsur numaraları bu modelde başka yerleri gösterirdi
    m_selectedOp = -1;
    m_mesh = std::move(m);
    m_cadSnaps = std::move(cadPts);  // STEP/IGES: gerçek kenar uçları, yay merkezleri (STL'de boş)
    m_cadData.clear();
    m_cadSuffix.clear();
    if (cadimport::isCadFile(path)) {
        QFile cf(path);
        if (cf.open(QIODevice::ReadOnly)) {
            m_cadData = cf.readAll();
            m_cadSuffix = QFileInfo(path).suffix().toLower();
        }
    }
    simClose();
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    recomputeFeatures();
    m_stock.manual = false;
    m_stock.useCustom = false;
    m_rotCenterSet = false;
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    statusBar()->showMessage(QStringLiteral("%1 açıldı (%2 üçgen)").arg(QFileInfo(path).fileName()).arg(m_mesh.triangles.size()));
    addRecent(path);
    return true;
}

bool MainWindow::openDxf(const QString &pathIn) {
    Drawing2D d;
    DxfReport rep;
    QString err;
    QString path = pathIn;
    if (pathIn.endsWith(QLatin1String(".dwg"), Qt::CaseInsensitive) && !dwg::toDxf(pathIn, path, &err)) {
        QMessageBox::warning(this, QStringLiteral("DWG açılamadı"), err);
        return false;
    }
    if (!d.loadDxf(path, &err, 0.01, &rep)) {
        QMessageBox::warning(this, QStringLiteral("DXF açılamadı"), err);
        return false;
    }
    dxfnotice::show(this, d, rep);
    m_drawing = std::move(d);
    updateSnaps();
    m_stock.manual = false;
    m_stock.useCustom = false;
    m_rotCenterSet = false;
    onStockChanged();
    m_viewer->fitAll();
    int circles = 0, closed = 0;
    for (const auto &it : m_drawing.items) {
        if (it.isCircle) ++circles;
        else if (it.closed) ++closed;
    }
    statusBar()->showMessage(QStringLiteral("%1 açıldı: %2 kapalı kontur, %3 daire, %4 açık çizgi")
                                 .arg(QFileInfo(path).fileName())
                                 .arg(closed)
                                 .arg(circles)
                                 .arg(int(m_drawing.items.size()) - closed - circles));
    addRecent(pathIn);
    return true;
}

void MainWindow::loadTestPart(int index) {
    resetSetups();
    m_mesh = makeTestPart(static_cast<TestPart>(index), 0.5);
    m_cadSnaps.clear();
    m_cadData.clear();
    m_cadSuffix.clear();
    simClose();
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    recomputeFeatures();
    m_stock.manual = false;
    m_stock.useCustom = false;
    m_rotCenterSet = false;
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    statusBar()->showMessage(QStringLiteral("Test parçası oluşturuldu: %1 (%2 unsur bulundu)").arg(testPartNames().value(index)).arg(m_features.size()));
}

void MainWindow::addDemoOperations() {
    if (m_tools.tools.empty()) m_tools = m_depot;  // tanıtım: takımlar depodaki sırayla
    const MachiningContext ctx = context();
    Operation r;
    r.type = OpType::AdaptiveRough;
    r.name = QStringLiteral("Adaptif kaba D16");
    r.p = defaultParams(r.type, ctx);
    r.p.toolNumber = 1;
    r.p.stepDown = 10;
    Operation f;
    f.type = OpType::ParallelFinish;
    f.name = QStringLiteral("Bitirme D10 küre");
    f.p = defaultParams(f.type, ctx);
    f.p.toolNumber = 3;
    f.p.stepOverPct = 8;
    for (Operation *op : {&r, &f}) {
        for (const Tool &t : m_tools.tools)
            if (t.number == op->p.toolNumber) {
                const CuttingData c = suggestCutting(t, m_material, m_maxRpm);
                op->p.rpm = c.rpm;
                op->p.feed = c.feed;
                op->p.plungeFeed = c.plungeFeed;
                if (op->type == OpType::AdaptiveRough) op->p.feed = std::round(c.feed * 1.6);  // %10 kavramada talaş incelmesi
            }
        computeOp(*op);
        m_ops.push_back(*op);
    }
    m_selectedOp = -1;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onOpen() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Model aç"), {},
                                                      QStringLiteral("Modeller (*.stl *.STL *.step *.STEP *.stp *.STP *.igs *.IGS *.iges *.IGES);;"
                                                                     "STL (*.stl *.STL);;STEP (*.step *.STEP *.stp *.STP);;IGES (*.igs *.IGS *.iges *.IGES)"));
    if (!path.isEmpty()) openModelAsk(path);
}

void MainWindow::onImportDxf() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("DXF / DWG içe aktar"), {}, QStringLiteral("Çizimler (*.dxf *.DXF *.dwg *.DWG);;DXF (*.dxf *.DXF);;DWG (*.dwg *.DWG)"));
    if (!path.isEmpty()) openDxf(path);
}

void MainWindow::onStockChanged() {
    updateStockBodyUi();
    m_stock.offsetXY = m_offXY->value();
    m_stock.offsetTop = m_offTop->value();
    m_stock.offsetBottom = m_offBottom->value();
    if (m_stockShape) m_stock.shape = m_stockShape->currentIndex();
    if (m_stockDia) m_stock.diameter = m_stockDia->value();
    if (m_stockInner) m_stock.innerDiameter = m_stockInner->value();
    if (m_rotary) {
        m_stock.rotary = m_rotary->isChecked();
        m_stock.rotAuto = m_rotAuto->isChecked();
        if (m_stock.rotAuto) {  // otomatikte kutular güncel merkezi gösterir
            double y = 0, z = 0;
            Stock t = m_stock;
            t.rotary = true;
            if (t.rotaryCenter(modelBounds(), y, z)) {
                const QSignalBlocker b1(m_rotY), b2(m_rotZ);
                m_rotY->setValue(y);
                m_rotZ->setValue(z);
            }
        }
        m_stock.rotY = m_rotY->value();
        m_stock.rotZ = m_rotZ->value();
    }
    syncOriginFromUi();
    const Bounds mb = modelBounds();
    if (mb.valid) showWorkspace();
    m_viewer->setStock(m_stock.box(mb));
    m_viewer->setStockCylinder(m_stock.shape == 1, m_stock.shape == 1 ? m_stock.innerDiameter : 0.0);
    m_viewer->setStockBody(m_stock.body);
    m_viewer->setOrigin(mb.valid ? m_stock.originPoint(mb) : QVector3D());
    for (auto &op : m_ops) op.dirty = true;  // Ham parça değişti: yollar yeniden hesaplanmalı
    refreshTree();
    refreshOverlay();
    updateInfo();
}

QProgressDialog &MainWindow::progressDialog() {
    if (!m_progressDlg) {
        m_progressDlg = new QProgressDialog(QString(), QStringLiteral("İptal"), 0, 0, this);
        m_progressDlg->setWindowTitle(QStringLiteral("FurCam Freze hesaplıyor"));
        m_progressDlg->setWindowModality(Qt::WindowModal);
        m_progressDlg->setAutoReset(false);
        m_progressDlg->setAutoClose(false);
        m_progressDlg->reset();  // kurulurken başlayan 4 sn'lik kendiliğinden açılma zamanlayıcısı durur
        connect(m_progressDlg, &QProgressDialog::canceled, this, [this] {
            if (m_waitFlag) m_waitFlag->store(true);
            if (m_cancelFlag) {
                m_cancelFlag->store(true);
                m_progressDlg->setLabelText(QStringLiteral("İptal ediliyor..."));
            }
        });
    }
    m_progressDlg->hide();
    m_progressDlg->setCancelButtonText(QStringLiteral("İptal"));
    return *m_progressDlg;
}

void MainWindow::addPreDrill(const Operation &op) {
    // Ön delik çizgileri: dalış yerleri çizime daire olarak eklenir (aynı yerde varsa tekrar eklenmez)
    if (!op.path.preDrill.empty()) {
        double dia = 10;
        for (const Tool &tl : m_tools.tools)
            if (tl.number == op.p.toolNumber) dia = tl.diameter;
        int added = 0;
        for (const QVector3D &q : op.path.preDrill) {
            bool dup = false;
            for (const Polyline2D &pl : m_drawing.items)
                dup = dup || (pl.isCircle && std::hypot(pl.center.x() - q.x(), pl.center.y() - q.y()) < 0.01 && std::abs(pl.diameter - dia) < 1e-3);
            if (dup) continue;
            Polyline2D c;
            c.closed = true;
            c.isCircle = true;
            c.center = QPointF(q.x(), q.y());
            c.diameter = dia;
            c.layer = op.p.preDrillGroup + QStringLiteral(" / ") + op.p.preDrillLayer;
            for (int k = 0; k < 48; ++k)
                c.pts.emplace_back(q.x() + dia / 2 * std::cos(2 * M_PI * k / 48), q.y() + dia / 2 * std::sin(2 * M_PI * k / 48));
            m_drawing.items.push_back(std::move(c));
            ++added;
        }
        if (added && m_drawing.name.isEmpty()) m_drawing.name = QStringLiteral("Ön delikler");
    }
}

bool MainWindow::computeOp(Operation &op, int index) {
    // Hesap arka plan iş parçacığında yapılır: arayüz donmaz, uzun hesaplarda ilerleme penceresi açılır ve iptal edilebilir.
    m_lastCancelled = false;
    op.queued = false;  // arka planda sıradaysa o iş düşer
    op.job = 0;
    MachiningContext ctx = context();
    if (op.type == OpType::RestRough && op.p.restSource == 1) {
        for (size_t k = 0; k < m_ops.size() && index < 0; ++k)
            if (&m_ops[k] == &op) index = static_cast<int>(k);
        const size_t n = index < 0 ? m_ops.size() : std::min(static_cast<size_t>(index), m_ops.size());
        // Eskimiş önceki yollar önce yenilenir: kalan malzeme onlardan çıkar
        for (size_t k = 0; k < n; ++k)
            if (m_ops[k].dirty) {
                computeOp(m_ops[k], static_cast<int>(k));
                if (m_lastCancelled) return false;
            }
        auto prev = std::make_shared<std::vector<Operation>>(m_ops.begin(), m_ops.begin() + static_cast<std::ptrdiff_t>(n));
        op.p.restKey = QString::fromLatin1(pathsKey(*prev).toHex());
        ctx.before = std::move(prev);
    }
    std::atomic<int> progress{-1};
    std::atomic<bool> cancel{false};
    ctx.progress = [&](double f) {
        progress.store(static_cast<int>(std::clamp(f, 0.0, 1.0) * 1000));
        return !cancel.load();
    };
    Operation work = op;
    bool ok = false;
    QElapsedTimer t;
    t.start();
    QString failure;
    CrashGuard::breadcrumb(QStringLiteral("Hesap başladı: %1 (tür %2, takım T%3)").arg(op.name).arg(static_cast<int>(op.type)).arg(op.p.toolNumber));
    QThread *worker = QThread::create([&] {
        try {
            ok = computeOperation(work, ctx);
        } catch (const std::exception &e) {
            failure = QString::fromLocal8Bit(e.what());
            ok = false;
        } catch (...) {
            failure = QStringLiteral("bilinmeyen hata");
            ok = false;
        }
    });
    worker->setStackSize(256u * 1024u * 1024u);  // Windows'ta varsayılan 1 MB derin hesaplara yetmeyebilir
    // Tek bir ilerleme penceresi yeniden kullanılır: her seferinde yığında oluşturup yok etmek, Windows'ta erişilebilirlik
    // (UI Automation) kayıtlarını bozup ikinci hesapta çökmeye yol açıyordu.
    QProgressDialog &dlg = progressDialog();
    dlg.setLabelText(QStringLiteral("%1 hesaplanıyor...").arg(op.name));
    dlg.setRange(0, 0);
    // Pencereyi 0,4 sn sonra kendimiz açarız: QProgressDialog'un kendi zamanlayıcısı kısa hesapta
    // iş bittikten sonra çalışıp ilerleme penceresini ekranda bırakıyordu
    dlg.setMinimumDuration(std::numeric_limits<int>::max());
    QTimer showTimer;
    showTimer.setSingleShot(true);
    connect(&showTimer, &QTimer::timeout, &dlg, [&dlg] { dlg.show(); });
    m_cancelFlag = &cancel;
    QTimer timer;
    connect(&timer, &QTimer::timeout, &dlg, [&] {
        const int v = progress.load();
        if (v >= 0) {
            if (dlg.maximum() == 0) dlg.setRange(0, 1000);
            dlg.setValue(std::min(999, v));
        }
    });
    QEventLoop loop;
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    QApplication::setOverrideCursor(Qt::BusyCursor);
    worker->start();
    timer.start(100);
    showTimer.start(400);
    if (!worker->isFinished()) loop.exec();
    worker->wait();
    delete worker;
    timer.stop();
    showTimer.stop();
    const bool wasCancelled = cancel.load();
    m_cancelFlag = nullptr;
    dlg.hide();
    QApplication::restoreOverrideCursor();
    if (wasCancelled) {
        m_lastCancelled = true;
        op.dirty = true;
        statusBar()->showMessage(QStringLiteral("%1 hesabı iptal edildi.").arg(op.name), 5000);
        return false;
    }
    CrashGuard::breadcrumb(QStringLiteral("Hesap bitti: %1, %2 hareket, %3 sn%4").arg(op.name).arg(work.path.moves.size()).arg(t.elapsed() / 1000.0, 0, 'f', 1)
                               .arg(failure.isEmpty() ? QString() : QStringLiteral(", HATA: ") + failure));
    if (!failure.isEmpty()) {
        op.dirty = true;
        QMessageBox::warning(this, QStringLiteral("Takım yolu hesaplanamadı"),
                             QStringLiteral("%1 hesaplanırken hata oluştu: %2\n\nBellek yetersiz olabilir: ham parçayı küçültmeyi veya çözünürlüğü (mm) büyütmeyi deneyin.")
                                 .arg(op.name, failure));
        return false;
    }
    op = std::move(work);
    addPreDrill(op);
    statusBar()->showMessage(QStringLiteral("%1 hesaplandı (%2 sn)").arg(op.name).arg(t.elapsed() / 1000.0, 0, 'f', 1));
    return ok;
}

void MainWindow::onAddOperation(OpType type, int rotRough) {
    CrashGuard::breadcrumb(QStringLiteral("İşlem ekle penceresi: tür %1").arg(static_cast<int>(type)));
    const MachiningContext ctx = context();
    if (!ctx.model.valid) {
        QMessageBox::information(this, QStringLiteral("İşlem ekle"), QStringLiteral("Önce bir STL modeli, DXF çizimi veya test parçası açın."));
        return;
    }
    if (isRotaryType(type) && m_rotary && !m_rotary->isChecked()) {
        ensureRotary();
        onAddOperation(type, rotRough);
        return;
    }
    Operation op;
    op.type = type;
    op.p = defaultParams(type, ctx);
    // Uygun bir varsayılan takım seç
    auto pick = [&](std::initializer_list<ToolType> prefs) {
        if (m_activeTool > 0 && m_tools.find(m_activeTool)) return m_activeTool;  // İŞLEME'de takım seçildiyse işlem o takımın altına eklenir
        for (ToolType tt : prefs)
            for (const Tool &t : m_tools.tools)
                if (t.type == tt) return t.number;
        // Programda uygun takım yok: depodan seçtir, T numarasını orada kullanıcı verir
        const int n = pickDepotTool(this, prefs.size() > 0 ? toolCategory(*prefs.begin()) : ToolCategory::Milling);
        if (n > 0) m_activeTool = n;
        return n;
    };
    const UndoState start = snapshot(QString());
    switch (type) {
    case OpType::Facing: op.p.toolNumber = pick({ToolType::FaceMill, ToolType::BullNose, ToolType::FlatEndMill}); break;
    case OpType::Drilling:
    case OpType::GunDrill: op.p.toolNumber = pick({ToolType::Drill}); break;
    case OpType::PlungeRough: op.p.toolNumber = pick({ToolType::FlatEndMill, ToolType::BullNose}); break;
    case OpType::FloorFinish: op.p.toolNumber = pick({ToolType::FlatEndMill, ToolType::BullNose}); break;
    case OpType::CornerClean:
    case OpType::SpringPass:
    case OpType::Scallop:
    case OpType::SurfaceForm:
    case OpType::ProjectCurve:
    case OpType::ProjectBoundary:
    case OpType::ProjectFlow:
    case OpType::ProjectCircular: op.p.toolNumber = pick({ToolType::BallEndMill}); break;
    case OpType::Engrave:
    case OpType::TextEngrave: op.p.toolNumber = pick({ToolType::Engraver, ToolType::Chamfer, ToolType::BallEndMill, ToolType::FlatEndMill}); break;
    case OpType::ThreadMill: op.p.toolNumber = pick({ToolType::ThreadMill, ToolType::FlatEndMill}); break;
    case OpType::ZLevelRough: op.p.toolNumber = pick({ToolType::BullNose, ToolType::FlatEndMill}); break;
    case OpType::AdaptiveRough:
        op.p.toolNumber = pick({ToolType::BullNose, ToolType::FlatEndMill});
        // Adaptif işlemede paso derinliği kesme boyunun büyük kısmı kadar olabilir (en fazla 2×D)
        for (const Tool &t : m_tools.tools)
            if (t.number == op.p.toolNumber) op.p.stepDown = std::max(1.0, std::floor(std::min(2.0 * t.diameter, 0.8 * t.fluteLength)));
        break;
    case OpType::Slot: op.p.toolNumber = pick({ToolType::SlotDrill, ToolType::FlatEndMill, ToolType::BallEndMill}); break;
    case OpType::TrochoidalSlot:
        op.p.toolNumber = pick({ToolType::FlatEndMill});
        for (const Tool &t : m_tools.tools)
            if (t.number == op.p.toolNumber) {
                op.p.slotWidth = std::round(t.diameter * 1.5 * 10) / 10.0;
                op.p.stepDown = std::max(1.0, std::floor(std::min(op.p.topZ - op.p.bottomZ, 0.8 * t.fluteLength)));
            }
        break;
    case OpType::ParallelFinish:
    case OpType::RotaryFinish:
    case OpType::ZConstFinish: op.p.toolNumber = pick({ToolType::BallEndMill}); break;
    case OpType::Undercut:
        op.p.toolNumber = 0;
        if (const Tool *t = m_tools.find(m_activeTool); t && (t->type == ToolType::TSlot || t->type == ToolType::Lollipop || t->type == ToolType::Dovetail)) op.p.toolNumber = t->number;
        else m_activeTool = 0;  // seçili takım bu işe uymuyor
        if (!op.p.toolNumber) op.p.toolNumber = pick({ToolType::TSlot, ToolType::Lollipop, ToolType::Dovetail});
        if (const Tool *t = m_tools.find(op.p.toolNumber)) {
            const bool ball = t->type == ToolType::Lollipop;
            op.p.stepDown = ball ? std::max(0.1, std::round(t->diameter) / 20) : std::max(0.5, 0.9 * t->fluteLength);
            op.p.stepOverPct = ball ? 10 : 20;
        }
        break;
    case OpType::RotaryRough:
        op.p.toolNumber = pick({ToolType::FlatEndMill, ToolType::BullNose});
        op.p.rotRough = rotRough;
        if (rotRough == 1) {  // dolu malzemede halka: paso takım çapının üçte biri kadar
            op.p.stepOverPct = 45;
            if (const Tool *t = m_tools.find(m_activeTool > 0 ? m_activeTool : op.p.toolNumber)) op.p.stepDown = std::clamp(std::round(t->diameter * 3) / 10.0, 0.1, 2.0);
        }
        break;
    case OpType::Chamfer2D: op.p.toolNumber = pick({ToolType::Chamfer, ToolType::Countersink, ToolType::Engraver}); break;
    case OpType::RestRough: {
        // Önceki kaba işlemin takımını referans al, ondan küçük bir takım öner
        const Tool *prev = nullptr;
        double prevAllow = 0.3;
        for (const auto &o : m_ops)
            if (o.type == OpType::ZLevelRough || o.type == OpType::RestRough)
                for (const Tool &t : m_tools.tools)
                    if (t.number == o.p.toolNumber) {
                        prev = &t;
                        prevAllow = o.p.allowance;
                    }
        if (prev) {
            op.p.restSource = 1;
            op.p.refToolNumber = prev->number;
            op.p.refAllowance = prevAllow;
            op.p.allowance = prevAllow;
            double best = 0;
            op.p.toolNumber = 0;
            for (const Tool &t : m_tools.tools)
                if ((t.type == ToolType::FlatEndMill || t.type == ToolType::BullNose || t.type == ToolType::BallEndMill) &&
                    t.diameter < prev->diameter - 1e-6 && t.diameter > best) {
                    best = t.diameter;
                    op.p.toolNumber = t.number;
                }
            if (op.p.toolNumber <= 0) op.p.toolNumber = pick({});
        } else {
            op.p.toolNumber = pick({ToolType::FlatEndMill});
        }
        break;
    }
    default: op.p.toolNumber = pick({ToolType::FlatEndMill}); break;
    }
    if (op.p.toolNumber <= 0) return;  // depoda vazgeçildi
    if (m_activeTool > 0) op.p.toolNumber = m_activeTool;
    markToolChanges(start.tools);
    refreshTree();
    // Seçili unsurlar varsa işlem yalnız onlarda çalışır
    op.p.features = selectedFeatures();
    if (m_faces.on && m_faces.op < 0 && facesel::supports(type)) {
        op.p.faces = markedFaces(1);
        op.p.guardFaces = markedFaces(2);
        op.p.guardClear = m_faceBar->guardClear();
    }
    if (m_activeTool <= 0 && (type == OpType::Drilling || type == OpType::GunDrill) && !op.p.features.empty()) {
        // Seçili deliklerin çapına en yakın matkabı öner
        double want = 0;
        for (int fi : op.p.features)
            if (m_features[static_cast<size_t>(fi)].type == Feature::Hole) want = std::max(want, m_features[static_cast<size_t>(fi)].diameter);
        double bestErr = 1e30;
        for (const Tool &t : m_tools.tools)
            if (t.type == ToolType::Drill && t.diameter <= want + 0.05 && want - t.diameter < bestErr) {
                bestErr = want - t.diameter;
                op.p.toolNumber = t.number;
            }
    }
    UndoState before = snapshot(QString());
    std::unique_ptr<OpDialogBase> dlg(createOpDialog(op, ctx, m_material, m_maxRpm, this));
    if (dlg->exec() != QDialog::Accepted) return;
    Operation res = dlg->result();
    // Seçili takımın son işleminin arkasına ekle (ağaçta o takımın altına düşer); yoksa sona
    size_t at = m_ops.size();
    if (m_activeTool > 0)
        for (size_t k = m_ops.size(); k-- > 0;)
            if (m_ops[k].p.toolNumber == res.p.toolNumber) {
                at = k + 1;
                break;
            }
    res.queued = false;
    if (!backgroundOn()) computeOp(res, static_cast<int>(at));
    if (!res.p.faces.empty() || !res.p.guardFaces.empty()) endFaceSelect();
    before.label = QStringLiteral("\"%1\" eklendi").arg(res.name);
    commitUndo(std::move(before));
    m_ops.insert(m_ops.begin() + static_cast<std::ptrdiff_t>(at), std::move(res));
    m_selectedOp = static_cast<int>(at);
    if (backgroundOn()) queueCompute(at);
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onEditOperation(int index) {
    if (index < 0 || index >= static_cast<int>(m_ops.size())) return;
    if (revise::allLost(m_ops[static_cast<size_t>(index)].p.features) && !m_quiet)
        QMessageBox::information(this, QStringLiteral("Unsur seçin"),
                                 QStringLiteral("Bu işlemin unsuru modelde artık yok. Açılacak pencerede işlenecek unsuru seçin; seçmezseniz işlem tüm modele uygulanır."));
    UndoState before = snapshot(QStringLiteral("\"%1\" düzenlendi").arg(m_ops[static_cast<size_t>(index)].name));
    std::unique_ptr<OpDialogBase> dlg(createOpDialog(m_ops[static_cast<size_t>(index)], context(), m_material, m_maxRpm, this));
    if (dlg->exec() != QDialog::Accepted) return;
    Operation res = dlg->result();
    if (!backgroundOn()) computeOp(res, index);
    commitUndo(std::move(before));
    m_ops[static_cast<size_t>(index)] = std::move(res);
    m_selectedOp = index;
    if (backgroundOn()) queueCompute(static_cast<size_t>(index));
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onRecomputeAll() {
    for (size_t k = 0; k < m_ops.size(); ++k) {
        computeIndex(k);
        if (!backgroundOn() && m_lastCancelled) break;
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onTreeContextMenu(const QPoint &pos) {
    QTreeWidgetItem *it = m_tree->itemAt(pos);
    if (it && it->data(0, kRoleTool).isValid()) {
        const int number = it->data(0, kRoleTool).toInt();
        QMenu menu(this);
        menu.addAction(QStringLiteral("Takımı düzenle / T numarasını değiştir…"), this, [this, number] { editProgramTool(number); });
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
        return;
    }
    if (!it || !it->data(0, kRoleOp).isValid()) return;
    const int idx = it->data(0, kRoleOp).toInt();
    QMenu menu(this);
    menu.addAction(QStringLiteral("Düzenle…\tCtrl+E"), this, [this, idx] { onEditOperation(idx); });
    {  // takım strateji penceresinde değil burada değişir
        QMenu *tm = menu.addMenu(QStringLiteral("Takımını değiştir"));
        for (const Tool &t : m_tools.tools) {
            const int n = t.number;
            QAction *a = tm->addAction(QStringLiteral("T%1  %2").arg(n).arg(t.name), this, [this, idx, n] { setOpTool(idx, n); });
            a->setCheckable(true);
            a->setChecked(n == m_ops[static_cast<size_t>(idx)].p.toolNumber);
        }
        tm->addSeparator();
        tm->addAction(QStringLiteral("Takım Deposu…"), this, [this, idx] {
            const Tool *cur = m_tools.find(m_ops[static_cast<size_t>(idx)].p.toolNumber);
            UndoState before = snapshot(QString());
            const int n = pickDepotTool(this, cur ? cur->category() : ToolCategory::Milling);
            if (n <= 0) return;
            markToolChanges(before.tools);
            setOpTool(idx, n, &before);
        });
    }
    menu.addAction(QStringLiteral("Yeniden hesapla\tF5"), this, [this, idx] {
        computeIndex(static_cast<size_t>(idx));
        refreshTree();
        refreshOverlay();
        updateInfo();
    });
    menu.addAction(QStringLiteral("Kesme değerlerini sakla (denendi)"), this, [this, idx] { rememberOpCut(idx); });
    m_selectedOp = idx;
    menu.addAction(QStringLiteral("Kopyala\tCtrl+D"), this, [this] { duplicateSelectedOp(); });
    menu.addAction(QStringLiteral("Taşı / Döndür / Aynala…"), this, [this] { transformSelectedOp(); });
    menu.addAction(QStringLiteral("Yolu Düzelt…"), this, [this, idx] { editPath(idx); });
    menu.addAction(QStringLiteral("Programı Buradan Başlat…"), this, [this, idx] { saveFromOp(idx); })->setEnabled(m_ops.size() > 1);
    if (facesel::supports(m_ops[static_cast<size_t>(idx)].type)) menu.addAction(QStringLiteral("Yüzeylerini değiştir…"), this, [this, idx] { startFaceSelect(idx); });
    menu.addAction(QStringLiteral("4. Eksen (A)…"), this, [this] { axis4SelectedOp(); });
    menu.addSeparator();
    QAction *up = menu.addAction(QStringLiteral("Yukarı taşı\tCtrl+Yukarı"), this, [this] { moveSelectedOp(-1); });
    up->setEnabled(idx > 0);
    QAction *down = menu.addAction(QStringLiteral("Aşağı taşı\tCtrl+Aşağı"), this, [this] { moveSelectedOp(+1); });
    menu.addAction(QStringLiteral("Takıma göre sırala\tCtrl+Shift+T"), this, [this] { sortOpsByTool(); });
    down->setEnabled(idx + 1 < static_cast<int>(m_ops.size()));
    menu.addSeparator();
    menu.addAction(QStringLiteral("Sil\tDel"), this, [this] { deleteSelectedOp(); });
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}


void MainWindow::recomputeFeatures() {
    m_featuresAll = m_mesh.empty() ? std::vector<Feature>{} : recognizeFeatures(m_mesh);
    m_features = filterFeatures(m_featuresAll, m_featOpts);
    m_featSel.assign(m_features.size(), 0);
    updateSnaps();
}

void MainWindow::snapDemo() {
    QTimer::singleShot(800, this, [this] {
        for (const Feature &f : m_featuresAll)
            if (f.type == Feature::Hole) {
                m_viewer->hoverAt(QVector3D(float(f.center.x()), float(f.center.y()), float(f.topZ)));
                break;
            }
    });
}

void MainWindow::updateSnaps() {
    const double dz = modelBounds().valid ? modelBounds().max.z() : 0.0;
    std::vector<SnapPoint> pts = snapCandidates(m_mesh.empty() ? nullptr : &m_mesh, m_drawing.empty() ? nullptr : &m_drawing, dz, &m_featuresAll);
    // STEP/IGES modelinde tam geometri noktaları önce gelir (üçgen kenarından değil, gerçek yay merkezinden)
    if (!m_mesh.empty() && !m_cadSnaps.empty()) {
        std::vector<SnapPoint> exact;
        exact.reserve(m_cadSnaps.size() + pts.size());
        // Noktalar dosya koordinatında tutulur; sıfır noktası taşıma / döndürme surfaceXf ile uygulanır
        const QMatrix4x4 &X = m_mesh.surfaceXf;
        for (const cadimport::CadPoint &c : m_cadSnaps) exact.push_back({X.map(c.p), static_cast<SnapPoint::Kind>(std::clamp(c.kind, 0, 3))});
        exact.insert(exact.end(), pts.begin(), pts.end());
        pts = std::move(exact);
    }
    m_viewer->setSnapPoints(pts);
    m_viewer->setPickPlane(!m_drawing.empty(), dz);
}

std::vector<int> MainWindow::selectedFeatures() const {
    std::vector<int> r;
    for (size_t k = 0; k < m_featSel.size() && k < m_features.size(); ++k)
        if (m_featSel[k]) r.push_back(static_cast<int>(k));
    return r;
}


void MainWindow::onPointPicked(QVector3D p, bool additive) {
    setTrackPosition(p, QStringLiteral("Tıklanan nokta (G54'e göre)"));
    if (m_pickMode != 0) {
        if (m_pickMode == 1) {
            m_stock.useCustom = true;
            m_stock.customPoint = p;
            onStockChanged();
        } else {
            m_rotCenterSet = true;
            m_rotCenter = p;
            statusBar()->showMessage(QStringLiteral("Dönme merkezi: X%1 Y%2 Z%3").arg(p.x(), 0, 'f', 2).arg(p.y(), 0, 'f', 2).arg(p.z(), 0, 'f', 2), 5000);
        }
        m_pickMode = 0;
        return;
    }
    if (m_player && m_simFineBtn && m_simFineBtn->isChecked()) {
        simFineAt(p);
        return;
    }
    if (m_faces.on) {
        toggleFace(m_viewer->pickedTriangle(), additive || m_faceBar->guardMode());
        return;
    }
    if (m_features.empty() || m_showingSim) return;
    const int best = featureAtPoint(m_features, p);
    if (!additive) std::fill(m_featSel.begin(), m_featSel.end(), 0);
    if (best >= 0) {
        m_featSel[static_cast<size_t>(best)] = additive ? !m_featSel[static_cast<size_t>(best)] : 1;
        statusBar()->showMessage(QStringLiteral("Seçildi: %1  (Ctrl ile çoklu seçim, sağ tık > işlem ekle)").arg(m_features[static_cast<size_t>(best)].describe()));
    }
    updateFeatureSelectionInTree();
    refreshOverlay();
}

int MainWindow::selfTest() {
    m_quiet = true;
    m_tools = m_depot;  // sınama işlemleri T1, T2, T3 kullanır
    int failures = 0;
    auto step = [&](const QString &what) { CrashGuard::breadcrumb(QStringLiteral("SELFTEST ") + what); };
    step(QStringLiteral("fare tekerleği"));
    failures += wheelSelfTest(this);
    if (qEnvironmentVariable("FURCAM_SELFTEST_ONLY") == QLatin1String("yenile")) {
        reviseSelfTest(failures);
        faceSelfTest(failures);
        backgroundSelfTest(failures);
        return failures;
    }
    for (int part : {0, 3, 1}) {
        step(QStringLiteral("parça %1 yükleniyor").arg(part));
        loadTestPart(part);
        m_ops.clear();
        const MachiningContext ctx = context();
        Operation r;
        r.type = OpType::ZLevelRough;
        r.name = QStringLiteral("Kaba");
        r.p = defaultParams(r.type, ctx);
        r.p.toolNumber = 1;
        step(QStringLiteral("kaba hesapla (varsayılan)"));
        if (!computeOp(r)) ++failures;
        m_ops.push_back(r);
        m_selectedOp = 0;
        refreshTree();
        refreshOverlay();
        updateInfo();
        QCoreApplication::processEvents();
        for (double sd : {5.0, 0.5}) {
            step(QStringLiteral("düzenle: paso %1").arg(sd));
            Operation e = m_ops[0];
            e.p.stepDown = sd;
            e.dirty = true;
            if (!computeOp(e)) ++failures;
            m_ops[0] = std::move(e);
            m_selectedOp = 0;
            refreshTree();
            refreshOverlay();
            updateInfo();
            QCoreApplication::processEvents();
        }
        step(QStringLiteral("otomatik delik"));
        onAutoDrillHoles();
        QCoreApplication::processEvents();
        step(QStringLiteral("bitti: %1 işlem").arg(m_ops.size()));
        if (qEnvironmentVariable("FURCAM_SELFTEST_ONLY") == QLatin1String("kumanda")) {
            for (const QString &e : simStageTest()) {
                ++failures;
                fprintf(stderr, "SELFTEST %s\n", qPrintable(e));
            }
            return failures;
        }
    }
    // Serbest dönüş: her yöne tam tur atılır; hiçbir adımda atlama olmaz ve tur sonunda aynı bakışa gelinir
    {
        step(QStringLiteral("serbest dönüş"));
        auto apart = [](const QMatrix4x4 &a, const QMatrix4x4 &b) {  // iki bakış arasındaki açı (derece)
            double tr = 0;
            for (int i = 0; i < 3; ++i)
                for (int k = 0; k < 3; ++k) tr += double(a(i, k)) * double(b(i, k));
            return qRadiansToDegrees(std::acos(std::clamp((tr - 1) / 2, -1.0, 1.0)));
        };
        for (const QPointF d : {QPointF(5, 0), QPointF(0, 5), QPointF(0, -5), QPointF(-5, 0)}) {
            m_viewer->setView(Viewer::View::Iso);
            const QMatrix4x4 first = m_viewer->currentView();
            QMatrix4x4 last = first;
            double far = 0;
            bool jump = false;
            for (int i = 0; i < 180; ++i) {  // 180 × 5 piksel × 0,4° = 360°
                m_viewer->orbit(float(d.x()), float(d.y()));
                const QMatrix4x4 v = m_viewer->currentView();
                jump |= std::abs(apart(last, v) - 2.0) > 0.1;
                far = std::max(far, apart(first, v));
                last = v;
            }
            if (jump || far < 178 || apart(first, last) > 0.5) ++failures, fprintf(stderr, "SELFTEST serbest dönüş bozuk (%g, %g)\n", d.x(), d.y());
        }
        m_viewer->setView(Viewer::View::Iso);
    }
    // İşlem penceresi: her strateji için açılır, tüm sayfa / sekmeler gezilir, sonuç okunur
    {
        const MachiningContext ctx = context();
        const int nTypes = static_cast<int>(opTypeNames().size());
        for (int ti = 0; ti < nTypes; ++ti) {
            step(QStringLiteral("işlem penceresi: %1").arg(opTypeNames().value(ti)));
            Operation o;
            o.type = static_cast<OpType>(ti);
            o.p = defaultParams(o.type, ctx);
            std::unique_ptr<OpDialogBase> dp(createOpDialog(o, ctx, m_material, m_maxRpm, this));
            OpDialogBase &dlg = *dp;
            // Belge için ekran görüntüsü: FURCAM_DLGSHOT=klasör ise Z-sabit penceresinin dört sekmesi kaydedilir
            const QString shotDir = qEnvironmentVariable("FURCAM_DLGSHOT");
            if (!shotDir.isEmpty() && (o.type == OpType::ZConstFinish || o.type == OpType::Facing || o.type == OpType::ZLevelRough || o.type == OpType::Drilling || o.type == OpType::FloorFinish || o.type == OpType::Slot || o.type == OpType::Chamfer2D || o.type == OpType::Engrave || o.type == OpType::TextEngrave || o.type == OpType::ParallelFinish || o.type == OpType::Scallop)) {
                dlg.show();
                for (int tb = 0; tb < dlg.tabCount(); ++tb) {
                    dlg.showPage(0, tb);
                    QCoreApplication::processEvents();
                    dlg.grab().save(QStringLiteral("%1/%2-sekme%3.png").arg(shotDir, o.type == OpType::Facing ? QStringLiteral("yuzey") : o.type == OpType::ZLevelRough ? QStringLiteral("kaba") : o.type == OpType::Drilling ? QStringLiteral("delik") : o.type == OpType::FloorFinish ? QStringLiteral("taban") : o.type == OpType::Slot ? QStringLiteral("kanal") : o.type == OpType::Chamfer2D ? QStringLiteral("pah") : o.type == OpType::Engrave ? QStringLiteral("gravur") : o.type == OpType::TextEngrave ? QStringLiteral("yazi") : o.type == OpType::ParallelFinish ? QStringLiteral("paralel") : o.type == OpType::Scallop ? QStringLiteral("sabit") : QStringLiteral("islem")).arg(tb + 1));
                }
                dlg.showPage(1);  // sınır
                for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
                dlg.grab().save(QStringLiteral("%1/sinir-%2.png").arg(shotDir).arg(static_cast<int>(o.type)));
                dlg.hide();
            }
            for (int pg = 0; pg < dlg.pageCount(); ++pg)
                for (int tb = 0; tb < (pg == 0 ? dlg.tabCount() : 1); ++tb) {
                    dlg.showPage(pg, pg == 0 ? tb : -1);
                    QCoreApplication::processEvents();
                }
            // Kesik düğme / yazı: her bölüm ve her "Düzenle" penceresi
            dlg.show();
            for (int pg = 0; pg < dlg.pageCount(); ++pg)
                for (int tb = 0; tb < (pg == 0 ? dlg.tabCount() : 1); ++tb) {
                    dlg.showPage(pg, pg == 0 ? tb : -1);
                    for (int k = 0; k < 3; ++k) QCoreApplication::processEvents();
                    QStringList bad = dialogcheck::clipped(&dlg);
                    bad += dialogcheck::openSubDialogs(&dlg, shotDir);
                    for (const QString &b : bad) ++failures, fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
                }
            dlg.hide();
            if (auto *fold = dlg.findChild<QToolButton *>(QStringLiteral("opFold")); fold && (o.type == OpType::ZLevelRough || o.type == OpType::Contour2D || o.type == OpType::RotaryRough)) {
                // başlıktaki küçültme düğmesi: yalnız başlık kalır, tekrar basınca eski boyut
                dlg.show();
                dlg.showPage(0, 0);
                QCoreApplication::processEvents();
                if (!shotDir.isEmpty()) dlg.grab().save(QStringLiteral("%1/pencere-%2.png").arg(shotDir).arg(static_cast<int>(o.type)));
                const int full = dlg.height();
                fold->click();
                QCoreApplication::processEvents();
                if (dlg.height() > 110) ++failures, qWarning("%s: pencere küçülmedi (%d)", qPrintable(o.typeName()), dlg.height());
                fold->click();
                QCoreApplication::processEvents();
                if (dlg.height() != full) ++failures, qWarning("%s: pencere eski boyuta dönmedi (%d / %d)", qPrintable(o.typeName()), dlg.height(), full);
                dlg.hide();
            }
            const Operation r = dlg.result();
            if (r.name.isEmpty()) ++failures;
        }
    }
    // Takım pencereleri: her sekme ve her takım tipi resmiyle açılıp kapanır
    {
        step(QStringLiteral("takım deposu penceresi"));
        ToolLibraryDialog lib(m_depot, this);
        lib.setMachine(m_material, m_maxRpm, kAtcPockets);
        lib.show();
        const QString toolShot = qEnvironmentVariable("FURCAM_DLGSHOT");
        for (int c = 0; c < 5; ++c) {
            lib.findChild<QTabBar *>()->setCurrentIndex(c);
            QCoreApplication::processEvents();
            for (const QString &b : dialogcheck::clipped(&lib)) ++failures, fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
            if (!toolShot.isEmpty()) lib.grab().save(QStringLiteral("%1/takimdeposu-%2.png").arg(toolShot).arg(c + 1));
        }
        if (!toolShot.isEmpty()) {
            lib.selectNumber(3);
            QCoreApplication::processEvents();
            lib.grab().save(QStringLiteral("%1/takimdeposu-secili.png").arg(toolShot));
            QDir().mkpath(toolShot + QStringLiteral("/takimlar"));
            for (const Tool &t : ToolLibrary::standard().tools)
                toolProfilePicture(t, ToolDim::None, 160, 260, true).save(QStringLiteral("%1/takimlar/T%2.png").arg(toolShot).arg(t.number, 3, 10, QLatin1Char('0')));
            int hk = 0;
            for (const char *hn : {"BT40 ER32", "BT40 Weldon", "BT40 Hidrolik", "BT40 Shrink-fit", "BT40 Matkap mandreni", "BT40 Kılavuz tutucu", "BT40 Kabuk frezesi"}) {
                Tool t = ToolLibrary::defaults().tools[2];
                t.holder.name = QString::fromUtf8(hn);
                toolProfilePicture(t, ToolDim::None, 220, 380, true).save(QStringLiteral("%1/tutucu-%2.png").arg(toolShot).arg(++hk));
            }
        }
        lib.close();
        for (int ty = 0; ty < static_cast<int>(ToolType::Count); ++ty) {
            step(QStringLiteral("takım penceresi, tip %1").arg(ty));
            Tool t = m_depot.tools.empty() ? Tool() : m_depot.tools.front();
            t.type = static_cast<ToolType>(ty);
            if (t.type == ToolType::BallEndMill || t.type == ToolType::Lollipop) t.cornerRadius = t.diameter / 2;
            ToolEditDialog ed(t, &m_depot, this, m_material, m_maxRpm, kAtcPockets);
            ed.show();
            auto *tabs = ed.findChild<QTabWidget *>();
            for (int i = 0; tabs && i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                QCoreApplication::processEvents();
                for (const QString &b : dialogcheck::clipped(&ed)) ++failures, fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
                if (!toolShot.isEmpty() && (ty == 0 || ty == 1)) ed.grab().save(QStringLiteral("%1/takim-%2-sekme%3.png").arg(toolShot).arg(ty).arg(i + 1));
            }
            if (!ed.tool().validate().isEmpty() && ty == static_cast<int>(ToolType::FlatEndMill)) ++failures;
            ed.close();
        }
    }
    // Şerit sekmeleri, NC kod önizlemesi ve temalar
    {
        step(QStringLiteral("adımlar ve NC kod önizlemesi"));
        for (int pg = 0; pg < m_ribbon->pageCount(); ++pg) {
            showRibbonPage(pg);
            QCoreApplication::processEvents();
        }
        onGcodePreview();
        if (!m_ops.empty() && m_ncView->toPlainText().isEmpty()) ++failures;
        const int saved = m_theme;
        for (int t = 0; t < 5; ++t) {
            step(QStringLiteral("tema %1").arg(t));
            applyTheme(t);
            QCoreApplication::processEvents();
        }
        applyTheme(saved);
        showRibbonPage(1);
    }
    // Proje dosyası: kaydet, boş parçaya geç, aç: işlemler hesaplı gelmeli ve G-kod hesaplamadan alınabilmeli
    {
        step(QStringLiteral("proje kaydet / aç"));
        loadTestPart(3);
        m_ops.clear();
        addFeatureDemo();
        const size_t n = m_ops.size();
        const QString prj = QDir::temp().filePath(QStringLiteral("furcam_selftest.fcam"));
        if (n == 0 || !saveProjectTo(prj)) ++failures;
        loadTestPart(0);
        m_ops.clear();
        if (!openProject(prj) || m_ops.size() != n) ++failures;
        for (const Operation &op : m_ops)
            if (op.dirty || op.path.empty()) ++failures;
        if (m_mesh.triangles.empty()) ++failures;
        QFile::remove(prj);
        m_projectPath.clear();
        updateWindowTitle();
    }
    // Programdaki takımlar: her .fcam kendi T'lerini taşır, depo karışmaz; T değişince işlemler de değişir
    {
        step(QStringLiteral("programdaki takımlar"));
        auto fail = [&](const char *why) {
            ++failures;
            fprintf(stderr, "SELFTEST takımlar: %s\n", why);
        };
        const std::vector<Tool> depot = m_depot.tools;
        const QString prj[2] = {QDir::temp().filePath(QStringLiteral("furcam_t9a.fcam")), QDir::temp().filePath(QStringLiteral("furcam_t9b.fcam"))};
        const double dia[2] = {10, 12};
        for (int i = 0; i < 2; ++i) {
            Tool t = depot.front();
            t.number = 9;
            t.diameter = dia[i];
            Tool t4 = t;
            t4.number = 4;
            t4.diameter = 6;
            m_tools.tools = {t4, t};
            m_ops.clear();
            for (int n : {9, 4}) {
                Operation o;
                o.name = QStringLiteral("T%1").arg(n);
                o.p.toolNumber = n;
                m_ops.push_back(o);
            }
            m_activeTool = 9;
            if (!saveProjectTo(prj[i])) fail("kaydedilemedi");
        }
        for (int i : {0, 1, 0}) {
            if (!openProject(prj[i])) fail("açılamadı");
            const Tool *t = m_tools.find(9);
            if (m_tools.tools.size() != 2 || !t || std::abs(t->diameter - dia[i]) > 1e-9) fail("T9 karıştı");
        }
        if (m_depot.tools.size() != depot.size()) fail("depo değişti");
        Tool t = *m_tools.find(9);
        t.number = 4;
        changeProgramTool(9, t);  // T9 <-> T4 takas
        if (m_ops[0].p.toolNumber != 4 || m_ops[1].p.toolNumber != 9 || m_tools.find(4)->diameter != 10 || m_tools.find(9)->diameter != 6 || m_activeTool != 4) fail("takas");
        t = *m_tools.find(4);
        t.number = 21;
        changeProgramTool(4, t);
        if (m_ops[0].p.toolNumber != 21 || m_tools.find(4) || m_tools.tools.size() != 2) fail("T değiştirme");
        undo();
        if (m_ops[0].p.toolNumber != 4 || !m_tools.find(4)) fail("T geri al");
        setOpTool(0, 9);  // işlem listesinden takım değiştirme
        if (m_ops[0].p.toolNumber != 9 || m_activeTool != 9) fail("işlemin takımı");
        undo();
        if (m_ops[0].p.toolNumber != 4) fail("işlemin takımı geri al");
        std::map<int, int> given;
        const ToolLibrary plan = planningTools();
        if (plan.tools.size() != depot.size() + 2) fail("plan takımları");
        if (!assignToolNumbers(plan, {4, kDepotNumberBase, kDepotNumberBase + 1, kDepotNumberBase}, false, given) || given.size() != 2 || !m_tools.find(given[kDepotNumberBase])) fail("T verme");
        for (const QString &p : prj) QFile::remove(p);
        m_ops.clear();
        clearUndo();
        m_activeTool = 0;
        m_tools = m_depot;
        m_projectPath.clear();
        loadTestPart(3);
        addFeatureDemo();
        m_quiet = true;
        updateWindowTitle();
    }
    // STEP proje: aç, taşı, kaydet, aç: gerçek yüzeyler ve konum korunmalı (FURCAM_STEPTEST=dosya.step)
    if (const QString stp = qEnvironmentVariable("FURCAM_STEPTEST"); !stp.isEmpty() && cadimport::available()) {
        step(QStringLiteral("STEP proje"));
        auto fail = [&](const char *why) {
            ++failures;
            fprintf(stderr, "SELFTEST STEP: %s\n", why);
        };
        if (!openModel(stp) || !m_mesh.hasSurface() || m_cadSnaps.empty()) fail("açılamadı");
        else {
            moveSetup(QVector3D(7, -4, 2), true, true);
            const QVector3D v0 = m_mesh.triangles[0].v[0];
            const QString prj = QDir::temp().filePath(QStringLiteral("furcam_step.fcam"));
            if (!saveProjectTo(prj)) fail("kaydedilemedi");
            loadTestPart(0);
            if (!openProject(prj)) fail("proje açılamadı");
            else {
                if (!m_mesh.hasSurface()) fail("yüzey yok");
                if ((m_mesh.triangles[0].v[0] - v0).length() > 1e-3f) fail("konum farklı");
                double z = 0;
                const Triangle &t = m_mesh.triangles[0];
                const QVector3D c = (t.v[0] + t.v[1] + t.v[2]) / 3.0f;
                if (std::abs(t.normal.z()) > 0.1f && (!m_mesh.surfaceZ(t, c.x(), c.y(), z) || std::abs(z - c.z()) > 0.05)) fail("yüzey konumu");
                if (m_cadSnaps.empty() || m_cadData.isEmpty()) fail("yakalama / veri yok");
            }
            QFile::remove(prj);
            m_projectPath.clear();
        }
    }
    // Modelleme: çizimden katıya, ölçü değişimi, geri al, bütün pencereler, Parça adımına aktarma, projeye kaydetme
    if (SolidModel::available()) {
        step(QStringLiteral("modelleme"));
        auto fail = [&](const QString &why) {
            ++failures;
            fprintf(stderr, "SELFTEST modelleme: %s\n", why.toUtf8().constData());
        };
        const auto ops = m_ops;
        openModeler();
        QString why;
        if (!m_modeler->selfTest(&why)) fail(why);
        m_modeler->buildDemo(3);
        m_modeler->accept();
        modelToPart();
        if (modelActive()) fail(QStringLiteral("aktarınca Parça adımı açılmadı"));
        if (!m_mesh.hasSurface() || m_cadData.isEmpty()) fail(QStringLiteral("parça STEP olarak gelmedi"));
        int holes = 0;
        for (const Feature &f : m_features) holes += f.type == Feature::Hole;
        if (m_features.empty()) fail(QStringLiteral("unsur bulunamadı"));
        const QString prj = QDir::temp().filePath(QStringLiteral("furcam_model.fcam"));
        const QJsonObject doc = m_modeler->toJson();
        if (!saveProjectTo(prj)) fail(QStringLiteral("kaydedilemedi"));
        m_modeler->load({});
        loadTestPart(0);
        if (!openProject(prj)) fail(QStringLiteral("proje açılamadı"));
        else if (m_modeler->toJson() != doc) fail(QStringLiteral("proje açılınca model farklı"));
        else if (std::abs(m_modeler->model().exactBounds().size().x() - 188) > 0.01) fail(QStringLiteral("açılan modelin ölçüsü"));
        QFile::remove(prj);
        m_projectPath.clear();
        m_modeler->load({});
        fprintf(stderr, "SELFTEST modelleme bitti: %d unsur, %d delik\n", int(m_features.size()), holes);
        loadTestPart(1);
        m_ops = ops;
        refreshTree();
    }
    // Geri al / yinele: sil, kopyala, taşı; kısayollar çakışmamalı
    {
        step(QStringLiteral("geri al / yinele"));
        const size_t n = m_ops.size();
        clearUndo();
        auto fail = [&](const char *why) {
            ++failures;
            fprintf(stderr, "SELFTEST geri al: %s\n", why);
        };
        if (n < 2) fail("işlem yok");
        else {
            const QString first = m_ops[0].name, second = m_ops[1].name;
            m_selectedOp = 0;
            deleteSelectedOp();
            if (m_ops.size() != n - 1 || m_ops[0].name != second) fail("silme");
            undo();
            if (m_ops.size() != n || m_ops[0].name != first || m_ops[0].path.empty()) fail("geri al");
            redo();
            if (m_ops.size() != n - 1) fail("yinele");
            undo();
            m_selectedOp = 0;
            moveSelectedOp(+1);
            if (m_ops[1].name != first || m_selectedOp != 1) fail("taşı");
            duplicateSelectedOp();
            if (m_ops.size() != n + 1) fail("kopyala");
            undo();
            undo();
            if (m_ops.size() != n || m_ops[0].name != first || redoCount() != 2) fail("çoklu geri al");
            undoSelfTest(failures);
        }
        std::map<QString, QString> seen;
        for (QAction *a : findChildren<QAction *>())
            for (const QKeySequence &k : a->shortcuts()) {
                const QString ks = k.toString();
                if (seen.count(ks) && seen[ks] != a->text()) {
                    fprintf(stderr, "SELFTEST kısayol çakışması: %s (%s / %s)\n", qPrintable(ks), qPrintable(seen[ks]), qPrintable(a->text()));
                    ++failures;
                }
                seen[ks] = a->text();
            }
        if (m_keys.size() < 30) fail("kısayol listesi kısa");
        const QString shot = qEnvironmentVariable("FURCAM_DLGSHOT");
        if (!shot.isEmpty()) {
            resize(1500, 950);
            show();
            m_keysDock->show();
            m_keysDock->raise();
            for (int k = 0; k < 20; ++k) QApplication::processEvents();
            grab().save(shot + QStringLiteral("/kisayollar.png"));
        }
    }
    step(QStringLiteral("şablon, kesme değerleri, kağıt"));
    extrasSelfTest(failures);
    step(QStringLiteral("model yenileme, kaydetme kontrolü"));
    reviseSelfTest(failures);
    faceSelfTest(failures);
    backgroundSelfTest(failures);
    // Bağlamalar: parçayı çevir, işlem ekle, geç, kaydet / aç, tek programda G54 + M00 + G55
    {
        step(QStringLiteral("bağlamalar"));
        auto check = [&failures](bool ok, const char *what) {
            if (ok) return;
            ++failures;
            fprintf(stderr, "SELFTEST bağlama: %s\n", what);
        };
        loadTestPart(3);
        m_ops.clear();
        addFeatureDemo();
        m_quiet = true;
        const size_t n = m_ops.size();
        const QVector3D v0 = m_mesh.triangles[0].v[0];
        const Bounds b0 = modelBounds();
        newSetupDialog();
        setupDemo();
        check(m_setups.size() == 2 && m_setup == 1 && m_ops.size() == 1 && !m_ops[0].path.empty(), "ikinci bağlama işlemi");
        check(std::abs(m_stock.offsetBottom) < 1e-6, "işlenen yüzde pay kaldı");
        const QVector3D v1 = m_mesh.triangles[0].v[0];
        check(std::abs((v0.z() + v1.z()) - (b0.min.z() + b0.max.z())) < 1e-3 && std::abs(v0.x() - v1.x()) < 1e-3, "parça çevrilmedi");
        QString code, one;
        QStringList w;
        check(generateGcode(code, w, QStringLiteral("CIFT")), "NC");
        const int a = int(code.indexOf(QStringLiteral("\nG54\n"))), m = int(code.indexOf(QStringLiteral("M00"))), b = int(code.indexOf(QStringLiteral("\nG55\n")));
        check(a > 0 && m > a && b > m && code.indexOf(QStringLiteral("\nG54\n"), m) < 0, "G54 / M00 / G55 sırası");
        // İşlemden başlatma: önceki işlemler ve bağlamalar yazılmaz, takım baştan alınır
        activateSetup(0);
        if (m_ops.size() > 1) {
            QString from;
            m_startOp = 1;
            check(generateGcode(from, w, QStringLiteral("BURADAN")), "işlemden başlatma");
            m_startOp = -1;
            check(!from.contains(ncOpHeader(m_ops[0])) && from.contains(ncOpHeader(m_ops[1])) && from.contains(QStringLiteral("2. ISLEMDEN BASLAR")) && from.contains(QStringLiteral("G55")), "başlatılan programın içeriği");
            const int t = int(from.indexOf(QRegularExpression(QStringLiteral("T%1 M0*6").arg(m_ops[1].p.toolNumber)))), g43 = int(from.indexOf(QStringLiteral("G43 Z"))), h = int(from.indexOf(ncOpHeader(m_ops[1])));
            check(t > h && g43 > t && from.indexOf(QRegularExpression(QStringLiteral("S\\d+ M[34]"))) < g43, "takım, devir ve boy telafisi baştan yazılmadı");
            const auto parts = ncSaveSyntax(from);
            check(parts.size() == 1 && nc::read(from, nc::Dialect::Mill, parts[0].options).count(nc::Issue::Error) == 0, "başlatılan programda hata");
        }
        activateSetup(1);
        check(generateGcode(one, w, QStringLiteral("TEK"), false) && !one.contains(QStringLiteral("M00")) && !one.contains(QStringLiteral("\nG54\n")), "tek bağlama NC");
        m_setups[1].fixture.kind = machine::Fixture::Vise;
        m_setups[1].fixture.jawWidth = 123;
        const QString prj = QDir::temp().filePath(QStringLiteral("furcam_baglama.fcam"));
        check(saveProjectTo(prj), "kaydet");
        loadTestPart(0);
        check(m_setups.size() == 1, "yeni parçada eski bağlama kaldı");
        check(openProject(prj) && m_setups.size() == 2 && m_setup == 1 && m_ops.size() == 1 && m_setups[1].fixture.jawWidth == 123, "aç");
        check(!m_guard->isModified(), "açılan proje değişmiş sayıldı");
        activateSetup(0);
        check(m_ops.size() == n && (m_mesh.triangles[0].v[0] - v0).length() < 1e-3, "ilk bağlama geri gelmedi");
        for (const Operation &o : m_ops) check(!o.dirty && !o.path.empty(), "ilk bağlamanın yolları");
        QString again;
        auto body = [](const QString &c) { return c.mid(c.indexOf(QStringLiteral("CEVRIM"))); };
        check(generateGcode(again, w, QStringLiteral("CIFT")) && body(again) == body(code), "açınca NC farklı");
        const Tool *t = m_tools.find(m_ops[0].p.toolNumber);
        if (t && m_setups[1].ops[0].p.toolNumber == t->number) {
            Tool c = *t;
            const int old = c.number;
            c.number = 77;
            changeProgramTool(old, c);
            check(m_setups[1].ops[0].p.toolNumber == 77, "öbür bağlamanın T'si değişmedi");
            undo();
            check(m_setups[1].ops[0].p.toolNumber == old, "öbür bağlamanın T'si geri gelmedi");
        }
        {   // mengene aç / kapat: çizim ve çarpışma birlikte değişir, ölçüler kaybolmaz
            machine::Fixture f = m_setups[size_t(m_setup)].fixture;
            const Bounds sb = m_stock.box(modelBounds());
            f.kind = machine::Fixture::Vise;
            f.hidden = false;
            const machine::MillMachine on = machine::buildMill(sb, f);
            f.hidden = true;
            const machine::MillMachine off = machine::buildMill(sb, f);
            check(on.fixed.size() > 1 && off.fixed.size() == 1 && off.tableTop < sb.min.z() && !off.vise, "mengenesiz tezgah");
            check(machine::Fixture::fromJson(f.toJson()) == f && f.hidden, "mengene kapalı bilgisi saklanmıyor");
            const machine::Fixture was = m_setups[size_t(m_setup)].fixture;
            setFixtureShown(false);
            check(m_setups[size_t(m_setup)].fixture.hidden, "mengene kapatma");
            setFixtureShown(true);
            check(m_setups[size_t(m_setup)].fixture == was, "mengene açınca ölçüler değişti");
        }
        {   // çoklu parça: NC, süre, kayıt
            PartLayout l;
            l.kind = PartLayout::Grid;
            l.nx = 2; l.ny = 2; l.dx = 400; l.dy = 300;
            QString c1, c4;
            generateGcode(c1, w, QStringLiteral("A"), false);
            const double before = extraPartSeconds(false);
            setPartLayout(l);
            generateGcode(c4, w, QStringLiteral("A"), false);
            check(!c1.contains(QStringLiteral("G52")) && c4.contains(QStringLiteral("G52 X400. Y300.")) && before == 0 && extraPartSeconds(false) > 0, "çoklu parça NC");
            layoutDialog();
            check(saveProjectTo(prj) && openProject(prj) && m_setups[size_t(m_setup)].layout == l, "çoklu parça saklanmıyor");
            setPartLayout(PartLayout());
        }
        {   // gerçek kütük: önceki bağlamadan, bayatlama, dosyadan, kaldırma
            activateSetup(1);
            check(stockFromPrevious() && m_stock.body && !stockBodyStale(), "önceki bağlamadan kütük");
            const Bounds mb = modelBounds(), sb = m_stock.box(mb);
            bool covers = sb.valid;
            for (int k = 0; k < 3; ++k) covers = covers && sb.min[k] < mb.min[k] + 0.6f && sb.max[k] > mb.max[k] - 0.6f;
            check(covers && context().stockBody == m_stock.body, "kalan kütük parçayı içermiyor");
            check(!m_offXY->isEnabled(), "gerçek kütükte pay kutusu açık");
            const auto keep = m_setups[0].ops;
            m_setups[0].ops.clear();
            check(stockBodyStale(), "değişen önceki bağlama fark edilmedi");
            m_setups[0].ops = keep;
            const QString stl = QDir::temp().filePath(QStringLiteral("furcam-kutuk.stl"));
            check(m_stock.body->saveStlBinary(stl) && openStockBody(stl) && m_stock.body && m_stock.bodyKey.isEmpty(), "dosyadan kütük");
            QFile::remove(stl);
            m_stock.clearBody();
            onStockChanged();
            check(!m_stock.body && !context().stockBody && m_offXY->isEnabled(), "kütük kaldırma");
            activateSetup(0);
        }
        removeSetup(1);
        check(m_setups.size() == 1 && m_ops.size() == n, "bağlama silme");
        {
            const Bounds mb = modelBounds();
            for (int k = 0; k < 4; ++k) {
                machine::Fixture f;
                f.kind = machine::Fixture::Kind(k);
                f.count = 2;
                f.hidden = k == 1;
                FixtureDialog d(f, m_stock.box(mb), this);
                d.show();
                for (int q = 0; q < 5; ++q) QCoreApplication::processEvents();
                dialogcheck::shoot(&d, QStringLiteral("baglama-%1").arg(k));
                for (const QString &t2 : dialogcheck::clipped(&d)) {
                    ++failures;
                    fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(t2));
                }
                check(d.fixture().toJson() == f.toJson(), "pencere ölçüleri değiştirdi");
            }
        }
        QFile::remove(prj);
        m_projectPath.clear();
        clearUndo();
        updateWindowTitle();
    }
    {
        auto check = [&failures](bool ok, const QString &what) {
            if (ok) return;
            ++failures;
            fprintf(stderr, "SELFTEST HATA: %s\n", qPrintable(what));
        };
    // NC Kontrol: programın kendi yazdığı kod okununca hareketler çıkmalı, uyarı olmamalı, pencerede kesik yazı kalmamalı
    {
        step(QStringLiteral("tezgah kumandası"));
        for (const QString &b : simStageTest()) {
            check(false, b);
            fprintf(stderr, "SELFTEST %s\n", qPrintable(b));
        }
        step(QStringLiteral("NC kontrol"));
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
        {
            FeatureSearchOptions o;
            FeatureFindDialog a(o, this);
            MillOptionsDialog b(o, this);
            HoleOptionsDialog c(o, this);
            int k = 0;
            for (QDialog *d : std::initializer_list<QDialog *>{&a, &b, &c}) {
                d->show();
                for (int q = 0; q < 5; ++q) QCoreApplication::processEvents();
                dialogcheck::shoot(d, QStringLiteral("unsur-bul-%1").arg(++k));
                for (const QString &t : dialogcheck::clipped(d)) check(false, QStringLiteral("kesik: ") + t);
            }
        }
        // Yandan delik: 4. eksende delinir, NC'de A açısı var
        if (cadimport::available()) {
            check(radialDemo(), QStringLiteral("radyal delik işlemi yok"));
            QString code;
            QStringList w;
            for (Operation &o : m_ops)
                if (o.p.axis4Mode == 1) check(!o.dirty && !o.path.cycles.empty(), QStringLiteral("%1: %2").arg(o.name, o.warnings.join(' ')));
            check(generateGcode(code, w, QStringLiteral("RADYAL")) && code.contains(QRegularExpression(QStringLiteral("A(270|-90)"))), QStringLiteral("radyal NC"));
            m_featOpts = FeatureSearchOptions();
            loadTestPart(0);
            // Mengene kaydırma ve çevirme
            const Bounds sb = m_stock.box(modelBounds());
            machine::Fixture &f = m_setups[size_t(m_setup)].fixture;
            f = machine::Fixture();
            moveSetup(QVector3D(10, 0, 0), false, false, 1);
            check(f.shift == 10 && (m_stock.box(modelBounds()).min - sb.min).length() < 1e-4, QStringLiteral("mengene kaymadı"));
            moveSetup(QVector3D(4, 0, 0), true, true, 0);
            check(std::abs(f.shift - 6) < 1e-6, QStringLiteral("mengene yerinde kalmadı"));
            moveSetup(QVector3D(0, 5, 0), true, true);
            check(std::abs(f.shift - 6) < 1e-6, QStringLiteral("birlikte taşımada mengene kaydı"));
            turnFixture(90);
            check(f.turned, QStringLiteral("mengene dönmedi"));
            f = machine::Fixture();
        }
    }
    step(QStringLiteral("TAMAM, hata %1").arg(failures));
    m_quiet = false;
    showRibbonPage(1);
    QCoreApplication::processEvents();
    return failures;
}

void MainWindow::addFeatureDemo() {
    m_quiet = true;
    if (m_tools.tools.empty()) m_tools = m_depot;  // tanıtım: takımlar depodaki sırayla
    if (qEnvironmentVariableIsSet("FURCAM_STOCKCYL") && m_stockShape) m_stockShape->setCurrentIndex(1);  // silindir kütük ekran görüntüsü
    if (qEnvironmentVariableIsSet("FURCAM_STOCKTUBE") && m_stockInner) m_stockInner->setValue(qEnvironmentVariable("FURCAM_STOCKTUBE").toDouble());  // boru
    const MachiningContext ctx = context();
    int pocket = -1;
    for (size_t k = 0; k < m_features.size(); ++k)
        if (m_features[k].type == Feature::Pocket) pocket = static_cast<int>(k);
    if (pocket >= 0) {
        Operation r;
        r.type = OpType::AdaptiveRough;
        r.name = QStringLiteral("Cep adaptif kaba D10");
        r.p = defaultParams(r.type, ctx);
        r.p.toolNumber = 2;
        r.p.stepDown = 8;
        r.p.features = {pocket};
        for (const Tool &t : m_tools.tools)
            if (t.number == r.p.toolNumber) {
                const CuttingData c = suggestCutting(t, m_material, m_maxRpm);
                r.p.rpm = c.rpm;
                r.p.feed = std::round(c.feed * 1.6);
                r.p.plungeFeed = c.plungeFeed;
            }
        computeOp(r);
        m_ops.push_back(r);
    }
    onAutoDrillHoles();
    if (pocket >= 0) m_featSel[static_cast<size_t>(pocket)] = 1;
    m_selectedOp = -1;
    if (qEnvironmentVariableIsSet("FURCAM_A4SHOT") && !m_ops.empty() && m_rotary) {  // 4. eksen penceresi + A90 yüzey işlemi
        m_rotary->setChecked(true);
        Operation fo;
        fo.type = OpType::Facing;
        fo.name = QStringLiteral("Yan yüzey A90");
        fo.p = defaultParams(fo.type, context());
        fo.p.toolNumber = 2;
        m_ops.push_back(fo);
        m_selectedOp = static_cast<int>(m_ops.size()) - 1;
        axis4SelectedOp();
    }
    if (qEnvironmentVariableIsSet("FURCAM_XFSHOT") && !m_ops.empty()) {  // dönüştürme penceresi + sonucu ekran görüntüsü
        m_selectedOp = static_cast<int>(m_ops.size()) - 1;  // son delik: kütük merkezi etrafında 4'lü dizi
        transformSelectedOp();
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
    m_quiet = false;
}

void MainWindow::refreshOverlay() {
    std::vector<Viewer::Segment> segs;
    // 2D çizim: model üstünde (veya DXF kalınlığında) mor çizgiler
    refreshLayers();
    if (!m_drawing.empty() && layerOn(QStringLiteral("drawing"))) {
        const float z = modelBounds().max.z();
        const QVector3D col(0.85f, 0.35f, 0.95f);
        for (const auto &pl : m_drawing.items) {
            const size_t n = pl.pts.size();
            if (n < 2) continue;
            const size_t segCount = pl.closed ? n : n - 1;
            for (size_t i = 0; i < segCount; ++i) {
                const QPointF a = pl.pts[i], b = pl.pts[(i + 1) % n];
                segs.push_back({QVector3D(float(a.x()), float(a.y()), z), QVector3D(float(b.x()), float(b.y()), z), col});
            }
        }
    }
    // Unsurlar: seçili olanlar turkuaz (üst ve alt kenar), diğerleri silik gri
    for (size_t k = 0; k < m_features.size() && !m_showingSim; ++k) {
        const Feature &f = m_features[k];
        const bool on = k < m_featSel.size() && m_featSel[k];
        if (!on && f.type == Feature::Flat) continue;
        if (!layerOn(QStringLiteral("feat:%1").arg(int(f.type)))) continue;
        const QVector3D col = on ? QVector3D(0.05f, 0.62f, 0.56f) : QVector3D(0.42f, 0.5f, 0.57f);
        auto loop = [&](const std::vector<QPointF> &pl, double z) {
            for (size_t i = 0; i < pl.size(); ++i) {
                const QPointF a = pl[i], b = pl[(i + 1) % pl.size()];
                segs.push_back({QVector3D(float(a.x()), float(a.y()), float(z) + 0.05f), QVector3D(float(b.x()), float(b.y()), float(z) + 0.05f), col});
            }
        };
        loop(f.boundary, f.topZ);
        if (on) {
            if (f.type != Feature::Flat) loop(f.boundary, f.bottomZ);
            for (const auto &isl : f.islands) loop(isl, f.topZ);
        }
    }
    // Model yenilendiyse değişen yerler: turuncu değişti, yeşil yeni, kırmızı artık yok
    if (!m_showingSim && layerOn(QStringLiteral("revision")))
        for (const revise::Mark &k : m_revMarks) {
            if (k.setup != m_setup) continue;
            const QVector3D col = k.state == revise::Link::Gone ? QVector3D(0.86f, 0.16f, 0.12f) : k.state == revise::Link::Added ? QVector3D(0.08f, 0.68f, 0.3f) : QVector3D(1.0f, 0.5f, 0.0f);
            const size_t n = k.boundary.size();
            for (size_t i = 0; i < n; ++i) {
                const QPointF a = k.boundary[i], b = k.boundary[(i + 1) % n];
                for (const double z : {k.topZ + 0.1, k.topZ + 0.6, k.bottomZ + 0.1})
                    segs.push_back({QVector3D(float(a.x()), float(a.y()), float(z)), QVector3D(float(b.x()), float(b.y()), float(z)), col});
                if (i % std::max<size_t>(1, n / 12) == 0)
                    segs.push_back({QVector3D(float(a.x()), float(a.y()), float(k.topZ) + 0.6f), QVector3D(float(a.x()), float(a.y()), float(k.bottomZ)), col});
            }
        }
    // Takım yolları: seçili işlem parlak, diğerleri soluk
    const bool paths = !m_faces.on && !(m_showingSim && m_simPath && !m_simPath->isChecked());  // yüzey seçerken yollar yüzeyleri örtmesin
    for (int k = 0; paths && k < static_cast<int>(m_ops.size()); ++k) {
        const Operation &op = m_ops[static_cast<size_t>(k)];
        if (!layerOn(QStringLiteral("tool:%1").arg(op.p.toolNumber))) continue;
        const bool selected = m_pathEdit ? k == m_pathEditOp : (m_selectedOp < 0) || k == m_selectedOp;
        // Kesme: programın vurgu rengi, hızlı: mavi, dalış: yeşil. Seçili olmayan yollar arka plana karışır.
        auto tone = [&](const QColor &c) {
            const QColor bg = currentTheme().view2;
            const float k = selected ? 1.0f : 0.38f;
            return QVector3D(c.redF() * k + bg.redF() * (1 - k), c.greenF() * k + bg.greenF() * (1 - k), c.blueF() * k + bg.blueF() * (1 - k));
        };
        const QVector3D cRapid = tone(currentTheme().dark ? QColor(0x6FB2FF) : QColor(0x1F7AE0));
        const QVector3D cFeed = tone(currentTheme().ribbon.accentBright);
        const QVector3D cPlunge = tone(currentTheme().dark ? QColor(0x5CCB8F) : QColor(0x1B7F4B));
        const bool editing = m_pathEdit && k == m_pathEditOp;
        const Toolpath &shown = editing ? m_pathEdit->path() : op.path;
        const auto &mv = shown.moves;
        const std::vector<char> hot = editing ? m_pathEdit->selectedMoves() : std::vector<char>();
        const QVector3D cHot = currentTheme().dark ? QVector3D(1.0f, 0.25f, 0.85f) : QVector3D(0.85f, 0.0f, 0.55f);
        // 4. eksen: yol makine koordinatında; parça üzerinde göstermek için A açısı geri alınır
        double ay = 0, az = 0;
        m_stock.rotaryCenter(modelBounds(), ay, az);
        for (size_t i = 1; i < mv.size(); ++i) {
            const QVector3D c = i < hot.size() && hot[i] ? cHot : mv[i].type == Move::Rapid ? cRapid : (mv[i].type == Move::Plunge ? cPlunge : cFeed);
            if (mv[i].a != 0.f || mv[i - 1].a != 0.f) segs.push_back({partPoint(mv[i - 1], ay, az), partPoint(mv[i], ay, az), c});
            else segs.push_back({mv[i - 1].p, mv[i].p, c});
        }
    }
    m_viewer->setOverlay(std::move(segs));
}

// Seçili işlem: devir, ilerleme, derinlik, süre. İşlem yoksa seçili unsurlar.
void MainWindow::updateViewCard() {
    if (!m_viewCard) return;
    if (m_faces.on) {
        // Model / bağlama değiştiyse ya da simülasyon açıldıysa seçim biter
        if (m_showingSim || m_faces.setup != m_setup || m_faces.ids.size() != m_mesh.triangles.size()) {
            endFaceSelect();
            return;
        }
        m_viewCard->hide();
        return;
    }
    if (!m_showingSim && m_selectedOp >= 0 && m_selectedOp < static_cast<int>(m_ops.size())) {
        const Operation &op = m_ops[static_cast<size_t>(m_selectedOp)];
        QList<QPair<QString, QString>> v = {{QStringLiteral("Devir"), QString::number(op.p.rpm)},
                                            {QStringLiteral("İlerleme"), QString::number(op.p.feed, 'f', 0)}};
        if (!op.dirty && !op.path.moves.empty()) {
            float zmin = 1e9f;
            for (const Move &m : op.path.moves)
                if (m.type != Move::Rapid) zmin = std::min(zmin, m.p.z());
            const Bounds mb = modelBounds();
            if (mb.valid && zmin < 1e8f) v.push_back({QStringLiteral("En derin Z"), QString::number(double(zmin - m_stock.originPoint(mb).z()), 'f', 2)});
            v.push_back({QStringLiteral("Süre"), formatDuration(estimateSeconds(op.path, op.p, m_machine))});
        }
        m_viewCard->primary()->setText(QStringLiteral("Ayarları aç"));
        m_viewCard->secondary()->setText(QStringLiteral("İzle"));
        m_viewCard->show(QStringLiteral("%1. %2").arg(m_selectedOp + 1).arg(op.name), v, op.warnings.join('\n'));
        return;
    }
    const std::vector<int> fs = m_showingSim ? std::vector<int>{} : selectedFeatures();
    if (fs.empty()) {
        m_viewCard->hide();
        return;
    }
    m_viewCard->primary()->setText(QStringLiteral("İşlem ekle"));
    m_viewCard->secondary()->setText(QStringLiteral("Seçimi kaldır"));
    m_viewCard->show(fs.size() == 1 ? m_features[size_t(fs[0])].describe() : QStringLiteral("%1 unsur seçili").arg(fs.size()), {});
}

void MainWindow::updateInfo() {
    updateViewCard();
    const Bounds mb = modelBounds();
    if (!mb.valid) {
        m_info->setText(QStringLiteral("<b>Makine:</b> %1<br>Model veya çizim yüklü değil.").arg(m_machine.name));
        return;
    }
    const Bounds sb = m_stock.box(mb);
    const QVector3D ms = mb.size(), ss = sb.size(), o = m_stock.originPoint(mb);
    auto v3 = [](const QVector3D &v) {
        return QStringLiteral("%1 × %2 × %3 mm").arg(v.x(), 0, 'f', 2).arg(v.y(), 0, 'f', 2).arg(v.z(), 0, 'f', 2);
    };
    const double deepest = mb.min.z() - o.z();
    QString text = QStringLiteral("<b>Makine:</b> %1<br><b>Model:</b> %2<br><b>Ham parça:</b> %3<br>"
                                  "<b>En derin nokta:</b> Z %4 mm (G54'e göre)")
                       .arg(m_machine.name, v3(ms), v3(ss))
                       .arg(deepest, 0, 'f', 2);
    const QString fit = m_stock.checkFits(mb, m_machine);
    if (!fit.isEmpty()) text += QStringLiteral("<br><span style='color:#e05050'><b>Uyarı:</b> %1</span>").arg(fit);
    if (!m_ops.empty()) {
        std::vector<const Operation *> list;
        bool allDone = true;
        for (const auto &o : m_ops) {
            list.push_back(&o);
            allDone = allDone && !o.dirty;
        }
        text += QStringLiteral("<br><b>Program süresi:</b> %1%2 (%3 işlem, takım değişimleri dahil)")
                    .arg(formatDuration(estimateProgramSeconds(list, m_machine) + extraPartSeconds(false)), allDone ? QString() : QStringLiteral("+"))
                    .arg(m_ops.size());
    }

    const std::vector<int> fsel = selectedFeatures();
    if (!fsel.empty()) {
        text += QStringLiteral("<hr><b>Seçili unsurlar (%1):</b>").arg(fsel.size());
        for (size_t k = 0; k < fsel.size() && k < 8; ++k)
            text += QStringLiteral("<br>• %1").arg(m_features[static_cast<size_t>(fsel[k])].describe().toHtmlEscaped());
        if (fsel.size() > 8) text += QStringLiteral("<br>…");
        text += QStringLiteral("<br><i>Eklenen işlem yalnız bu unsurlarda çalışır.</i>");
    }
    if (m_selectedOp >= 0 && m_selectedOp < static_cast<int>(m_ops.size())) {
        const Operation &op = m_ops[static_cast<size_t>(m_selectedOp)];
        if (!op.p.features.empty()) text += QStringLiteral("<hr>Unsur sınırlı: %1 unsur").arg(op.p.features.size());
        if (!op.p.faces.empty() && facesel::supports(op.type)) text += QStringLiteral("<hr>Yüzey sınırlı: %1 yüzey").arg(op.p.faces.size());
        if (!op.p.guardFaces.empty() && facesel::supports(op.type)) text += QStringLiteral("<br>Korunan: %1 yüzey").arg(op.p.guardFaces.size());
        const double feedLen = op.path.feedLength(), rapidLen = op.path.rapidLength();
        // Süre tahmini: ivmelenme ve köşelerde yavaşlama dahil
        text += QStringLiteral("<hr><b>%1</b> (%2)<br>T%3, S%4, F%5<br>Kesme yolu: %6 m, hızlı: %7 m<br>Tahmini süre: %8")
                    .arg(op.name.toHtmlEscaped(), op.typeName())
                    .arg(op.p.toolNumber)
                    .arg(op.p.rpm)
                    .arg(op.p.feed, 0, 'f', 0)
                    .arg(feedLen / 1000.0, 0, 'f', 2)
                    .arg(rapidLen / 1000.0, 0, 'f', 2)
                    .arg(formatDuration(estimateSeconds(op.path, op.p, m_machine)));
        if (!op.path.cycles.empty()) text += QStringLiteral("<br>Delik sayısı: %1").arg(op.path.cycles.front().holes.size());
        for (const QString &w : op.warnings) text += QStringLiteral("<br><span style='color:#e0a030'>• %1</span>").arg(w.toHtmlEscaped());
    }
    m_info->setText(text);
}


bool MainWindow::generateGcode(QString &code, QStringList &warnings, const QString &programName, bool allSetups) {
    if (!finishBackground()) return false;
    allSetups = allSetups && m_postAllSetups && m_setups.size() > 1;
    if (allSetups) {
        // Bekleyen bağlamalardaki hesaplanmamış işlemler
        for (int i = 0; i < int(m_setups.size()); ++i) {
            if (i == m_setup || std::none_of(m_setups[size_t(i)].ops.begin(), m_setups[size_t(i)].ops.end(), [](const Operation &o) { return o.dirty; })) continue;
            const int back = m_setup;
            swapSetupData(i);
            bool cancelled = false;
            for (auto &op : m_ops)
                if (op.dirty && !cancelled) {
                    computeOp(op);
                    cancelled = m_lastCancelled;
                }
            swapSetupData(back);
            if (cancelled) return false;
        }
    }
    const auto &others = m_setups;
    if (m_ops.empty() && (!allSetups || std::all_of(others.begin(), others.end(), [](const MillSetup &s) { return s.ops.empty(); }))) return false;
    // Hesaplanmamış işlemleri önce hesapla
    for (auto &op : m_ops)
        if (op.dirty) {
            computeOp(op);
            if (m_lastCancelled) return false;
        }
    std::vector<const Operation *> list;
    PostOptions po;
    QStringList layoutWarnings;
    auto fillCopies = [&](PostSetup &p, int i, const Bounds &box) {
        const MillSetup &s = m_setups[size_t(i)];
        if (s.layout.parts() < 2) return;
        p.copies = s.layout.selects(s.wcs);
        p.copyRestore = s.layout.restore(s.wcs);
        p.copyNote = s.layout.describe(s.wcs);
        p.clearZ = double(box.max.z()) + 10;
        std::vector<int> used;
        for (int k = 0; allSetups && k < int(m_setups.size()); ++k)
            if (k != i) used.push_back(m_setups[size_t(k)].wcs);
        std::vector<const Operation *> mine;
        for (const Operation &op : i == m_setup ? m_ops : s.ops) mine.push_back(&op);
        layoutWarnings << s.layout.issues(box, mine, m_tools, m_machine, s.wcs, used);
    };
    if (allSetups)
        for (int i = 0; i < int(m_setups.size()); ++i) {
            const MillSetup &s = m_setups[size_t(i)];
            const bool cur = i == m_setup;
            const Stock &st = cur ? m_stock : s.stock;
            Bounds mb = cur ? modelBounds() : s.mesh.bounds();
            if (!mb.valid && !cur) {  // yalnız çizimden bağlama
                const int back = m_setup;
                swapSetupData(i);
                mb = modelBounds();
                swapSetupData(back);
            }
            PostSetup p;
            p.wcs = s.wcs;
            p.name = s.name;
            p.origin = st.originPoint(mb);
            p.aAxis = st.rotaryCenter(mb, p.aY, p.aZ);
            fillCopies(p, i, st.box(mb));
            po.setups.push_back(p);
            for (const Operation &op : cur ? m_ops : s.ops) {
                // İşlemden başlatma: önceki bağlamalar ve işlemler yazılmaz
                if (m_startOp >= 0 && (i < m_setup || (cur && &op < &m_ops[size_t(m_startOp)]))) continue;
                list.push_back(&op);
                po.setupOf.push_back(i);
            }
        }
    else
        for (size_t i = size_t(std::max(0, m_startOp)); i < m_ops.size(); ++i) list.push_back(&m_ops[i]);
    if (m_startOp >= 0) po.startNote = QStringLiteral("%1. ISLEMDEN BASLAR: %2").arg(m_startOp + 1).arg(m_ops[size_t(m_startOp)].name);
    po.wcs = m_setups[size_t(m_setup)].wcs;
    if (!allSetups) fillCopies(po.single, m_setup, m_stock.box(modelBounds()));
    po.programName = programName;
    po.workOrigin = m_stock.originPoint(modelBounds());
    po.maxRpm = m_maxRpm;
    po.tolerance = m_postTolerance;
    po.arcs = m_postArcs;
    po.shopName = m_shopName;
    po.highSpeed = m_postHighSpeed;
    po.tpl = m_postTpl;
    po.aClamp = m_postAClamp;
    po.aClampCode = m_postAClampOn;
    po.aUnclampCode = m_postAClampOff;
    po.inverseTime = m_postInverseTime;
    po.aAxis = m_stock.rotaryCenter(modelBounds(), po.aY, po.aZ);
    po.cycleMinutes = (estimateProgramSeconds(list, m_machine) + extraPartSeconds(allSetups)) / 60.0;
    warnings.clear();
    warnings << layoutWarnings;
    code = postMitsubishiM80(list, m_tools, po, &warnings);
    warnings << checkMachineTravel(list, m_tools, m_machine);
    return true;
}

void MainWindow::runFullSimulation(bool uptoSelected) {
    if (m_simRunning) return;
    if (maybeRotarySim(uptoSelected)) return;
    std::vector<const Operation *> list;
    double res = 0.5;
    if (!prepareSimOps(uptoSelected, list, res)) return;

    // Hesap arka plan iş parçacığında yapılır; arayüz donmaz, ilerleme gösterilir ve iptal edilebilir.
    // İlerleme penceresi kipli olduğundan hesap sürerken işlemler/takımlar değiştirilemez.
    const MachiningContext ctx = context();
    m_simRunning = true;
    std::atomic<int> progress{0};
    std::atomic<bool> cancel{false};
    SimResult r;
    QElapsedTimer t;
    t.start();
    QString simFailure;
    CrashGuard::breadcrumb(QStringLiteral("Simülasyon başladı: %1 işlem, ızgara %2 mm").arg(list.size()).arg(res));
    QThread *worker = QThread::create([&] {
        try {
            r = simulate(list, ctx, res, 0.35, [&](double f) {
                progress.store(static_cast<int>(f * 1000));
                return !cancel.load();
            });
        } catch (const std::exception &e) {
            simFailure = QString::fromLocal8Bit(e.what());
            r.cancelled = true;
        } catch (...) {
            simFailure = QStringLiteral("bilinmeyen hata");
            r.cancelled = true;
        }
    });
    worker->setStackSize(256u * 1024u * 1024u);
    QProgressDialog &dlg = progressDialog();
    dlg.setLabelText(QStringLiteral("Simülasyon hesaplanıyor... (ızgara %1 mm)").arg(res, 0, 'f', 2));
    dlg.setRange(0, 1000);
    dlg.setMinimumDuration(0);
    dlg.setValue(0);
    m_cancelFlag = &cancel;
    QTimer timer;
    connect(&timer, &QTimer::timeout, &dlg, [&] { dlg.setValue(std::min(999, progress.load())); });
    QEventLoop loop;
    connect(worker, &QThread::finished, &loop, &QEventLoop::quit);
    worker->start();
    timer.start(100);
    dlg.show();
    if (!worker->isFinished()) loop.exec();
    worker->wait();
    delete worker;
    timer.stop();
    m_cancelFlag = nullptr;
    dlg.hide();
    m_simRunning = false;

    if (!simFailure.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Simülasyon"), QStringLiteral("Simülasyon hesaplanamadı: %1").arg(simFailure));
        return;
    }
    if (r.cancelled) {
        statusBar()->showMessage(QStringLiteral("Simülasyon iptal edildi."), 5000);
        return;
    }

    m_viewer->setMesh(r.mesh);
    m_viewer->setStockVisible(false);
    m_showingSim = true;
    updateViewCard();
    statusBar()->showMessage(QStringLiteral("Simülasyon tamamlandı (%1 sn, ızgara %2 mm). Simülasyon > Modeli göster ile geri dönün.")
                                 .arg(t.elapsed() / 1000.0, 0, 'f', 1)
                                 .arg(res, 0, 'f', 2));

    QString msg = QStringLiteral("<b>Simülasyon sonucu</b> (%1 işlem)<br><br>").arg(list.size());
    msg += QStringLiteral("Kaldırılan malzeme: %1 cm³<br>").arg(r.removedVolume, 0, 'f', 1);
    if (r.hasModel) {
        if (r.gougeCells > 0)
            msg += QStringLiteral("<span style='color:#d03030'><b>Oyma:</b> en fazla %1 mm (kırmızı alanlar)</span><br>").arg(r.maxGouge, 0, 'f', 2);
        else
            msg += QStringLiteral("<span style='color:#2a9a40'>Modelde oyma yok.</span><br>");
        msg += QStringLiteral("Modelin üstünde kalan en fazla malzeme: %1 mm (mavi alanlar)<br>").arg(r.maxRemaining, 0, 'f', 2);
    }
    if (r.loosePieces > 0)
        msg += QStringLiteral("<span style='color:#d03030'><b>Kopan parça:</b> %1 parça (%2 mm²) kütükten tamamen ayrılıyor; tutma bırakın ya da bağlayın.</span><br>")
                   .arg(r.loosePieces)
                   .arg(r.looseArea, 0, 'f', 0);
    if (r.rapidCollisions + r.shankCollisions + r.holderCollisions == 0) {
        msg += QStringLiteral("<span style='color:#2a9a40'>Hızlı hareket, sap ve tutucu çarpışması bulunmadı.</span>");
    } else {
        msg += QStringLiteral("<br><span style='color:#d03030'><b>Çarpışma uyarıları:</b></span><br>• ") + r.messages.join(QStringLiteral("<br>• "));
    }
    {
        const QStringList mh = simMachineHits(list);
        const bool noVise = m_setups[size_t(m_setup)].fixture.hidden;
        if (mh.isEmpty())
            msg += QStringLiteral("<br><span style='color:#2a9a40'>Tezgah (Wellon VMC 1160, %1, Akko BT40 tutucu): çarpışma ve strok aşımı yok.</span>")
                       .arg(noVise ? QStringLiteral("tabla") : QStringLiteral("mengene"));
        else
            msg += QStringLiteral("<br><span style='color:#d03030'><b>Tezgah uyarıları:</b></span><br>• ") + mh.join(QStringLiteral("<br>• ")).toHtmlEscaped().replace(QStringLiteral("&lt;br&gt;"), QStringLiteral("<br>"));
        if (noVise) msg += QStringLiteral("<br>Mengene kapalı: mengeneye çarpma kontrol edilmedi.");
    }
    msg += QStringLiteral("<br><br><i>Not: Simülasyon %1 mm ızgarayla yapılır; çok ince detaylar görünmeyebilir. Makinede yine de havada deneyin.</i>")
               .arg(res, 0, 'f', 2);
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("Simülasyon"));
    box.setTextFormat(Qt::RichText);
    box.setText(msg);
    box.setIcon(r.gougeCells > 0 || r.loosePieces > 0 || r.rapidCollisions + r.holderCollisions + r.shankCollisions > 0 ? QMessageBox::Warning : QMessageBox::Information);
    QPushButton *stlBtn = box.addButton(QStringLiteral("STL Olarak Kaydet…"), QMessageBox::ActionRole);
    stlBtn->setToolTip(QStringLiteral("Simülasyon sonucunu (işlenmiş kütük) STL dosyası olarak kaydet"));
    box.addButton(QMessageBox::Ok);
    if (m_quiet) return;
    box.exec();
    if (box.clickedButton() == stlBtn) {
        const QString fn = QFileDialog::getSaveFileName(this, QStringLiteral("Simülasyon sonucunu kaydet"), QStringLiteral("simulasyon.stl"),
                                                        QStringLiteral("STL (*.stl)"));
        QString err;
        if (!fn.isEmpty() && !r.mesh.saveStlBinary(fn, &err))
            QMessageBox::warning(this, QStringLiteral("Simülasyon"), QStringLiteral("STL yazılamadı: %1").arg(err));
        else if (!fn.isEmpty())
            statusBar()->showMessage(QStringLiteral("Simülasyon STL olarak kaydedildi: %1").arg(fn));
    }
}

void MainWindow::onShowModel() {
    simClose();
    if (!m_showingSim) return;
    m_viewer->setMesh(m_mesh);
    m_viewer->setStockVisible(m_showStock->isChecked());
    m_showingSim = false;
    refreshOverlay();
    updateViewCard();
}

void MainWindow::onAbout() {
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("FurCam Freze hakkında"));
    box.setIconPixmap(QPixmap(QStringLiteral(":/furcam-logo.png"))
                          .scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    box.setText(QStringLiteral("<b>FurCam Freze %1</b><br>Kalıp işleme odaklı freze CAM programı.<br><br>"
                                      "2D/2.5D işlemler, pah, Z-seviye ve artık kaba işleme, paralel ve Z-sabit bitirme, simülasyon, Mitsubishi M80 G-code.<br><br>"
                                      "Üretilen G-code makinede çalıştırılmadan önce mutlaka simülasyonda ve havada denenmelidir.")
                    .arg(QApplication::applicationVersion()));
    box.exec();
}

void MainWindow::onFindFeatures() {
    if (m_mesh.empty()) {
        QMessageBox::information(this, QStringLiteral("Unsur bul"), QStringLiteral("Önce bir STL modeli veya test parçası açın."));
        return;
    }
    FeatureFindDialog dlg(m_featOpts, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_featOpts = dlg.options();
    const std::vector<Feature> old = m_features;
    m_features = filterFeatures(m_featuresAll, m_featOpts);
    m_featSel.assign(m_features.size(), 0);
    const auto links = revise::match(old, m_features);
    int lost = 0;
    for (auto &op : m_ops) {
        if (op.p.featAtA || op.p.features.empty()) continue;  // endeksli yüz unsurları kendi açısında bulunur, A0 listesinden bağımsız
        const std::vector<int> now = revise::remap(op.p.features, links);
        if (now.size() != op.p.features.size() || revise::allLost(now)) op.dirty = true;
        if (revise::allLost(now)) ++lost;
        op.p.features = now;
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
    int side = 0;
    for (const SideFace &s : sideHoles()) side += int(s.holes.size());
    statusBar()->showMessage(QStringLiteral("%1 unsur bulundu.").arg(m_features.size()) +
                                 (m_featOpts.radialHoles ? QStringLiteral(" Yandan açılan delik: %1. Unsur İşle bunları 4. eksende deler.").arg(side) : QString()) +
                                 (lost ? QStringLiteral(" %1 işlemin unsuru bu seçeneklerle listede yok.").arg(lost) : QString()), 6000);
}

// Strateji menüsü (sağ tık): gruplu, resimli.
void MainWindow::populateStrategyMenu(QMenu *menu, QToolBar *tb) {
    const QStringList names = opTypeNames();
    auto add = [&](QMenu *m, OpType t, Pic pic, bool toolbar = false) {
        const int i = static_cast<int>(t);
        QAction *a = m->addAction(strategyIcon(pic), names[i] + QStringLiteral("…"), this, [this, t] { onAddOperation(t); });
        if (tb && toolbar) tb->addAction(a);
    };
    QMenu *g2 = menu->addMenu(QStringLiteral("2D / 2.5D çevrimler"));
    add(g2, OpType::Facing, Pic::Facing, true);
    add(g2, OpType::Contour2D, Pic::Contour, true);
    add(g2, OpType::Pocket2D, Pic::Pocket, true);
    add(g2, OpType::Slot, Pic::Slot);
    add(g2, OpType::TrochoidalSlot, Pic::Trochoidal, true);
    add(g2, OpType::Chamfer2D, Pic::Chamfer, true);
    add(g2, OpType::Engrave, Pic::Engrave);
    add(g2, OpType::TextEngrave, Pic::Text);
    QMenu *gd = menu->addMenu(QStringLiteral("Delik çevrimleri"));
    add(gd, OpType::Drilling, Pic::Drill, true);
    add(gd, OpType::GunDrill, Pic::GunDrill);
    add(gd, OpType::ThreadMill, Pic::Thread);
    if (tb) tb->addSeparator();
    QMenu *gr = menu->addMenu(QStringLiteral("3D kaba işleme"));
    add(gr, OpType::AdaptiveRough, Pic::Adaptive, true);
    add(gr, OpType::ZLevelRough, Pic::ZRough, true);
    add(gr, OpType::PlungeRough, Pic::PlungeRough);
    add(gr, OpType::RestRough, Pic::RestRough, true);
    QMenu *gf = menu->addMenu(QStringLiteral("3D bitirme"));
    add(gf, OpType::ZConstFinish, Pic::ZConst, true);
    add(gf, OpType::FloorFinish, Pic::Floor);
    add(gf, OpType::ParallelFinish, Pic::Parallel, true);
    add(gf, OpType::Scallop, Pic::Scallop);
    add(gf, OpType::CornerClean, Pic::Corner);
    add(gf, OpType::SpringPass, Pic::Spring);
    add(gf, OpType::SurfaceForm, Pic::IsoLines);
    add(gf, OpType::Undercut, Pic::Undercut);
    QMenu *gp = menu->addMenu(QStringLiteral("Yansıtma"));
    add(gp, OpType::ProjectCurve, Pic::ProjCurve);
    add(gp, OpType::ProjectBoundary, Pic::ProjBoundary);
    add(gp, OpType::ProjectFlow, Pic::ProjFlow);
    add(gp, OpType::ProjectCircular, Pic::ProjCircular);
    QMenu *g4 = menu->addMenu(strategyIcon(Pic::RotFinish), QStringLiteral("4 eksen (A)"));
    add(g4, OpType::RotaryRough, Pic::RotRough);
    g4->addAction(strategyIcon(Pic::RotPocket), QStringLiteral("Döner cep (kesme topu, merdane)…"), this, [this] { onAddOperation(OpType::RotaryRough, 1); });
    add(g4, OpType::RotaryFinish, Pic::RotFinish);
    g4->addAction(strategyIcon(Pic::RotIndex), QStringLiteral("Çok yüzlü endeksli (3+1)…"), this, [this] { axis4MultiFace(); });
    g4->addAction(strategyIcon(Pic::RotWrap), QStringLiteral("Silindire sar (kanal)…"), this, [this] { axis4Wrap(OpType::Slot); });
    g4->addAction(strategyIcon(Pic::RotIndex), QStringLiteral("Seçili işlemi 4. eksene al…"), this, [this] { axis4SelectedOp(); });
}
