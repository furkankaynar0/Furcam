#include "Pictograms.h"
#include "MainWindow.h"
#include "FeatureDialogs.h"
#include <QScrollArea>
#include "CrashGuard.h"

#include "Checks.h"

#include "OperationDialog.h"
#include "PostM80.h"
#include "Simulation.h"
#include "TestParts.h"
#include "ToolEditDialog.h"
#include <QTabBar>
#include <QTabWidget>
#include "ToolLibraryDialog.h"
#include "ToolPictures.h"
#include "Viewer.h"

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
#include <QProgressDialog>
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
#include <cmath>

namespace {
constexpr int kRoleOp = Qt::UserRole + 1;    // İşlem indeksi
constexpr int kRoleFeat = Qt::UserRole + 2;  // Unsur indeksi
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("FurCAM %1").arg(QApplication::applicationVersion()));
    resize(1400, 860);

    m_viewer = new Viewer(this);
    setCentralWidget(m_viewer);
    connect(m_viewer, &Viewer::pointPicked, this, &MainWindow::onPointPicked);
    connect(m_viewer, &Viewer::emptyPicked, this, [this](bool add) {
        if (add || m_features.empty()) return;
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });

    // Takım kütüphanesini kullanıcı klasöründen yükle, yoksa varsayılanları kullan
    if (!m_tools.load(toolLibraryPath())) m_tools = ToolLibrary::defaults();

    buildMenus();
    buildSetupPanel();
    refreshTree();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("Hazır. Dosya menüsünden STL modeli veya DXF çizimi açın, ya da test parçası oluşturun."));
}

QString MainWindow::toolLibraryPath() const {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/takimlar.json");
}

void MainWindow::buildMenus() {
    QMenu *file = menuBar()->addMenu(QStringLiteral("&Dosya"));
    QAction *open = file->addAction(QStringLiteral("Model &aç (STL)…"), this, &MainWindow::onOpen);
    open->setShortcut(QKeySequence::Open);
    file->addAction(QStringLiteral("&DXF içe aktar (2D çizim)…"), this, &MainWindow::onImportDxf);
    QMenu *test = file->addMenu(QStringLiteral("&Test parçası oluştur"));
    const QStringList names = testPartNames();
    for (int i = 0; i < names.size(); ++i) test->addAction(names[i], this, [this, i] { loadTestPart(i); });
    file->addAction(QStringLiteral("Modeli STL olarak &kaydet…"), this, [this] {
        if (m_mesh.empty()) return;
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("STL kaydet"), m_mesh.name + QStringLiteral(".stl"),
                                                       QStringLiteral("STL (*.stl)"));
        QString err;
        if (!p.isEmpty() && !m_mesh.saveStlBinary(p, &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
    });
    file->addSeparator();
    QAction *gcode = file->addAction(QStringLiteral("&G-code kaydet (Mitsubishi M80)…"), this, &MainWindow::onSaveGcode);
    gcode->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
    file->addSeparator();
    QAction *quit = file->addAction(QStringLiteral("Çı&kış"), qApp, &QApplication::quit);
    quit->setShortcut(QKeySequence::Quit);

    QMenu *view = menuBar()->addMenu(QStringLiteral("&Görünüm"));
    QToolBar *tb = addToolBar(QStringLiteral("Görünüm"));
    tb->setObjectName(QStringLiteral("viewToolbar"));
    struct V { QString name; Viewer::View v; QString key; };
    for (const V &v : {V{QStringLiteral("İzometrik"), Viewer::View::Iso, QStringLiteral("0")},
                       V{QStringLiteral("Üst"), Viewer::View::Top, QStringLiteral("1")},
                       V{QStringLiteral("Ön"), Viewer::View::Front, QStringLiteral("2")},
                       V{QStringLiteral("Sağ"), Viewer::View::Right, QStringLiteral("3")}}) {
        QAction *a = view->addAction(v.name, this, [this, vv = v.v] { m_viewer->setView(vv); });
        a->setShortcut(QKeySequence(v.key));
        tb->addAction(a);
    }
    QAction *fit = view->addAction(QStringLiteral("Tümünü sığdır"), m_viewer, &Viewer::fitAll);
    fit->setShortcut(QKeySequence(QStringLiteral("F")));
    tb->addAction(fit);

    QMenu *ops = menuBar()->addMenu(QStringLiteral("İş&lemler"));
    QToolBar *otb = addToolBar(QStringLiteral("İşlemler"));
    otb->setObjectName(QStringLiteral("opsToolbar"));
    // EdgeCAM "Freze çevrimi" düzeni: gruplu menü, her strateji simgeli
    populateStrategyMenu(ops, otb);
    ops->addSeparator();
    ops->addAction(QStringLiteral("Bulunan delikleri programla (otomatik)"), this, &MainWindow::onAutoDrillHoles);
    ops->addAction(QStringLiteral("Unsur bul…"), this, &MainWindow::onFindFeatures);
    ops->addAction(QStringLiteral("Unsurları yeniden bul"), this, [this] {
        recomputeFeatures();
        refreshTree();
        refreshOverlay();
    });
    ops->addSeparator();
    ops->addAction(QStringLiteral("Tümünü yeniden hesapla"), this, &MainWindow::onRecomputeAll);

    QMenu *sim = menuBar()->addMenu(QStringLiteral("&Simülasyon"));
    QAction *runSim = sim->addAction(QStringLiteral("Tüm işlemleri &simüle et"), this, [this] { onSimulate(false); });
    runSim->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    sim->addAction(QStringLiteral("Seçili işleme kadar simüle et"), this, [this] { onSimulate(true); });
    sim->addAction(QStringLiteral("&Modeli göster"), this, &MainWindow::onShowModel);
    QToolBar *stb = addToolBar(QStringLiteral("Simülasyon"));
    stb->setObjectName(QStringLiteral("simToolbar"));
    stb->addAction(runSim);

    QMenu *tools = menuBar()->addMenu(QStringLiteral("&Takımlar"));
    tools->addAction(QStringLiteral("Takım &kütüphanesi…"), this, &MainWindow::onToolLibrary);

    QMenu *help = menuBar()->addMenu(QStringLiteral("&Yardım"));
    help->addAction(QStringLiteral("FurCAM &hakkında"), this, &MainWindow::onAbout);
}

void MainWindow::buildSetupPanel() {
    auto *panel = new QWidget;
    auto *lay = new QVBoxLayout(panel);

    m_tree = new QTreeWidget;
    m_tree->setHeaderLabel(QStringLiteral("İş"));
    m_tree->setMinimumHeight(220);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::onTreeContextMenu);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onTreeSelection);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        const QVariant v = it->data(0, kRoleOp);
        if (v.isValid()) onEditOperation(v.toInt());
    });
    lay->addWidget(m_tree, 2);

    auto *stockBox = new QGroupBox(QStringLiteral("Ham parça (blok)"));
    auto *form = new QFormLayout(stockBox);
    auto spin = [this](double v) {
        auto *s = new QDoubleSpinBox;
        s->setRange(0, 500);
        s->setDecimals(2);
        s->setSingleStep(0.5);
        s->setSuffix(QStringLiteral(" mm"));
        s->setValue(v);
        connect(s, &QDoubleSpinBox::valueChanged, this, &MainWindow::onStockOffsetEdited);
        return s;
    };
    m_offXY = spin(m_stock.offsetXY);
    m_offTop = spin(m_stock.offsetTop);
    m_offBottom = spin(m_stock.offsetBottom);
    m_dxfThickness = spin(20);
    m_dxfThickness->setToolTip(QStringLiteral("3D model yokken DXF çizimi için parça kalınlığı. Çizim Z = kalınlık seviyesine yerleşir."));
    form->addRow(QStringLiteral("X/Y payı (her yana)"), m_offXY);
    form->addRow(QStringLiteral("Üst pay"), m_offTop);
    form->addRow(QStringLiteral("Alt pay"), m_offBottom);
    form->addRow(QStringLiteral("Parça kalınlığı (yalnız DXF)"), m_dxfThickness);
    m_showStock = new QCheckBox(QStringLiteral("Ham parçayı göster"));
    m_showStock->setChecked(true);
    connect(m_showStock, &QCheckBox::toggled, m_viewer, &Viewer::setStockVisible);
    form->addRow(m_showStock);
    lay->addWidget(stockBox);

    lay->addWidget(buildAyarWidget());

    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    lay->addWidget(m_info, 1);

    auto *dock = new QDockWidget(QStringLiteral("Kurulum"), this);
    dock->setObjectName(QStringLiteral("setupDock"));
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(panel);
    dock->setWidget(scroll);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::LeftDockWidgetArea, dock);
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
    c.tools = &m_tools;
    c.features = m_features.empty() ? nullptr : &m_features;
    return c;
}

bool MainWindow::openModel(const QString &path) {
    CrashGuard::breadcrumb(QStringLiteral("Model açılıyor: %1").arg(path));
    Mesh m;
    QString err;
    if (!m.loadStl(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Model açılamadı"), err);
        return false;
    }
    m_mesh = std::move(m);
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    recomputeFeatures();
    m_stock.manual = false;
    m_stock.useCustom = false;
    m_rotCenterSet = false;
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    statusBar()->showMessage(QStringLiteral("%1 açıldı (%2 üçgen)").arg(QFileInfo(path).fileName()).arg(m_mesh.triangles.size()));
    return true;
}

bool MainWindow::openDxf(const QString &path) {
    Drawing2D d;
    QString err;
    if (!d.loadDxf(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("DXF açılamadı"), err);
        return false;
    }
    m_drawing = std::move(d);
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
    return true;
}

void MainWindow::loadTestPart(int index) {
    m_mesh = makeTestPart(static_cast<TestPart>(index), 0.5);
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
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Model aç"), {}, QStringLiteral("STL dosyaları (*.stl *.STL)"));
    if (!path.isEmpty()) openModel(path);
}

void MainWindow::onImportDxf() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("DXF içe aktar"), {}, QStringLiteral("DXF dosyaları (*.dxf *.DXF)"));
    if (!path.isEmpty()) openDxf(path);
}

void MainWindow::onStockChanged() {
    m_stock.offsetXY = m_offXY->value();
    m_stock.offsetTop = m_offTop->value();
    m_stock.offsetBottom = m_offBottom->value();
    syncOriginFromUi();
    const Bounds mb = modelBounds();
    m_viewer->setStock(m_stock.box(mb));
    m_viewer->setOrigin(mb.valid ? m_stock.originPoint(mb) : QVector3D());
    for (auto &op : m_ops) op.dirty = true;  // Ham parça değişti: yollar yeniden hesaplanmalı
    refreshTree();
    refreshOverlay();
    updateInfo();
}

QProgressDialog &MainWindow::progressDialog() {
    if (!m_progressDlg) {
        m_progressDlg = new QProgressDialog(QString(), QStringLiteral("İptal"), 0, 0, this);
        m_progressDlg->setWindowTitle(QStringLiteral("FurCAM hesaplıyor"));
        m_progressDlg->setWindowModality(Qt::WindowModal);
        m_progressDlg->setAutoReset(false);
        m_progressDlg->setAutoClose(false);
        connect(m_progressDlg, &QProgressDialog::canceled, this, [this] {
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

bool MainWindow::computeOp(Operation &op) {
    // Hesap arka plan iş parçacığında yapılır: arayüz donmaz, uzun hesaplarda ilerleme penceresi açılır ve iptal edilebilir.
    m_lastCancelled = false;
    MachiningContext ctx = context();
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
    dlg.setMinimumDuration(400);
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
    if (!worker->isFinished()) loop.exec();
    worker->wait();
    delete worker;
    timer.stop();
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
    statusBar()->showMessage(QStringLiteral("%1 hesaplandı (%2 sn)").arg(op.name).arg(t.elapsed() / 1000.0, 0, 'f', 1));
    return ok;
}

void MainWindow::onAddOperation(OpType type) {
    CrashGuard::breadcrumb(QStringLiteral("İşlem ekle penceresi: tür %1").arg(static_cast<int>(type)));
    const MachiningContext ctx = context();
    if (!ctx.model.valid) {
        QMessageBox::information(this, QStringLiteral("İşlem ekle"), QStringLiteral("Önce bir STL modeli, DXF çizimi veya test parçası açın."));
        return;
    }
    Operation op;
    op.type = type;
    op.p = defaultParams(type, ctx);
    // Uygun bir varsayılan takım seç
    auto pick = [&](std::initializer_list<ToolType> prefs) {
        for (ToolType tt : prefs)
            for (const Tool &t : m_tools.tools)
                if (t.type == tt) return t.number;
        return m_tools.tools.empty() ? 1 : m_tools.tools.front().number;
    };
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
    case OpType::TrochoidalSlot:
        op.p.toolNumber = pick({ToolType::FlatEndMill});
        for (const Tool &t : m_tools.tools)
            if (t.number == op.p.toolNumber) {
                op.p.slotWidth = std::round(t.diameter * 1.5 * 10) / 10.0;
                op.p.stepDown = std::max(1.0, std::floor(std::min(op.p.topZ - op.p.bottomZ, 0.8 * t.fluteLength)));
            }
        break;
    case OpType::ParallelFinish:
    case OpType::ZConstFinish: op.p.toolNumber = pick({ToolType::BallEndMill}); break;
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
            op.p.refToolNumber = prev->number;
            op.p.refAllowance = prevAllow;
            op.p.allowance = prevAllow;
            double best = 0;
            for (const Tool &t : m_tools.tools)
                if ((t.type == ToolType::FlatEndMill || t.type == ToolType::BullNose || t.type == ToolType::BallEndMill) &&
                    t.diameter < prev->diameter - 1e-6 && t.diameter > best) {
                    best = t.diameter;
                    op.p.toolNumber = t.number;
                }
        } else {
            op.p.toolNumber = pick({ToolType::FlatEndMill});
        }
        break;
    }
    default: op.p.toolNumber = pick({ToolType::FlatEndMill}); break;
    }
    // Seçili unsurlar varsa işlem yalnız onlarda çalışır
    op.p.features = selectedFeatures();
    if ((type == OpType::Drilling || type == OpType::GunDrill) && !op.p.features.empty()) {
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
    OperationDialog dlg(op, ctx, m_material, m_maxRpm, this);
    dlg.setToolLibrary(&m_tools);
    const bool accepted = dlg.exec() == QDialog::Accepted;
    if (dlg.libraryChanged()) toolLibraryChanged();
    if (!accepted) return;
    Operation res = dlg.result();
    computeOp(res);
    m_ops.push_back(std::move(res));
    m_selectedOp = static_cast<int>(m_ops.size()) - 1;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onEditOperation(int index) {
    if (index < 0 || index >= static_cast<int>(m_ops.size())) return;
    OperationDialog dlg(m_ops[static_cast<size_t>(index)], context(), m_material, m_maxRpm, this);
    dlg.setToolLibrary(&m_tools);
    const bool accepted = dlg.exec() == QDialog::Accepted;
    if (dlg.libraryChanged()) toolLibraryChanged();
    if (!accepted) return;
    Operation res = dlg.result();
    computeOp(res);
    m_ops[static_cast<size_t>(index)] = std::move(res);
    m_selectedOp = index;
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onRecomputeAll() {
    for (auto &op : m_ops) {
        computeOp(op);
        if (m_lastCancelled) break;
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
}

void MainWindow::onTreeContextMenu(const QPoint &pos) {
    QTreeWidgetItem *it = m_tree->itemAt(pos);
    if (it && (it->data(0, kRoleFeat).isValid() || it->text(0).startsWith(QStringLiteral("Unsurlar")))) {
        QMenu menu(this);
        const std::vector<int> sel = selectedFeatures();
        QMenu *sub = menu.addMenu(sel.empty() ? QStringLiteral("İşlem ekle (unsur seçilmedi: tüm parça)")
                                              : QStringLiteral("Seçili %1 unsura işlem ekle").arg(sel.size()));
        populateStrategyMenu(sub, nullptr);
        menu.addAction(QStringLiteral("Delikleri programla (otomatik)"), this, &MainWindow::onAutoDrillHoles);
        menu.addSeparator();
        menu.addAction(QStringLiteral("Tüm delikleri seç"), this, [this] {
            for (size_t k = 0; k < m_features.size(); ++k) m_featSel[k] = m_features[k].type == Feature::Hole;
            updateFeatureSelectionInTree();
            refreshOverlay();
        });
        menu.addAction(QStringLiteral("Seçimi temizle"), this, [this] {
            std::fill(m_featSel.begin(), m_featSel.end(), 0);
            updateFeatureSelectionInTree();
            refreshOverlay();
        });
        menu.exec(m_tree->viewport()->mapToGlobal(pos));
        return;
    }
    if (!it || !it->data(0, kRoleOp).isValid()) return;
    const int idx = it->data(0, kRoleOp).toInt();
    QMenu menu(this);
    menu.addAction(QStringLiteral("Düzenle…"), this, [this, idx] { onEditOperation(idx); });
    menu.addAction(QStringLiteral("Yeniden hesapla"), this, [this, idx] {
        computeOp(m_ops[static_cast<size_t>(idx)]);
        refreshTree();
        refreshOverlay();
        updateInfo();
    });
    menu.addAction(QStringLiteral("Kopyala"), this, [this, idx] {
        Operation c = m_ops[static_cast<size_t>(idx)];
        c.name += QStringLiteral(" (kopya)");
        m_ops.insert(m_ops.begin() + idx + 1, c);
        refreshTree();
    });
    menu.addSeparator();
    QAction *up = menu.addAction(QStringLiteral("Yukarı taşı"), this, [this, idx] {
        std::swap(m_ops[static_cast<size_t>(idx)], m_ops[static_cast<size_t>(idx - 1)]);
        m_selectedOp = idx - 1;
        refreshTree();
    });
    up->setEnabled(idx > 0);
    QAction *down = menu.addAction(QStringLiteral("Aşağı taşı"), this, [this, idx] {
        std::swap(m_ops[static_cast<size_t>(idx)], m_ops[static_cast<size_t>(idx + 1)]);
        m_selectedOp = idx + 1;
        refreshTree();
    });
    down->setEnabled(idx + 1 < static_cast<int>(m_ops.size()));
    menu.addSeparator();
    menu.addAction(QStringLiteral("Sil"), this, [this, idx] {
        if (QMessageBox::question(this, QStringLiteral("İşlemi sil"), QStringLiteral("\"%1\" silinsin mi?").arg(m_ops[static_cast<size_t>(idx)].name)) !=
            QMessageBox::Yes)
            return;
        m_ops.erase(m_ops.begin() + idx);
        m_selectedOp = -1;
        refreshTree();
        refreshOverlay();
        updateInfo();
    });
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

void MainWindow::onTreeSelection() {
    const auto sel = m_tree->selectedItems();
    int idx = -1;
    std::vector<char> fs(m_features.size(), 0);
    for (QTreeWidgetItem *it : sel) {
        if (idx < 0 && it->data(0, kRoleOp).isValid()) idx = it->data(0, kRoleOp).toInt();
        if (it->data(0, kRoleFeat).isValid()) {
            const int f = it->data(0, kRoleFeat).toInt();
            if (f >= 0 && f < static_cast<int>(fs.size())) fs[static_cast<size_t>(f)] = 1;
        }
    }
    if (idx == m_selectedOp && fs == m_featSel) return;
    m_selectedOp = idx;
    m_featSel = fs;
    refreshOverlay();
    updateInfo();
}

void MainWindow::recomputeFeatures() {
    m_featuresAll = m_mesh.empty() ? std::vector<Feature>{} : recognizeFeatures(m_mesh);
    m_features = filterFeatures(m_featuresAll, m_featOpts);
    m_featSel.assign(m_features.size(), 0);
}

std::vector<int> MainWindow::selectedFeatures() const {
    std::vector<int> r;
    for (size_t k = 0; k < m_featSel.size() && k < m_features.size(); ++k)
        if (m_featSel[k]) r.push_back(static_cast<int>(k));
    return r;
}

void MainWindow::updateFeatureSelectionInTree() {
    const QSignalBlocker block(m_tree);
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        const QVariant v = (*it)->data(0, kRoleFeat);
        if (v.isValid()) {
            const int f = v.toInt();
            (*it)->setSelected(f >= 0 && f < static_cast<int>(m_featSel.size()) && m_featSel[static_cast<size_t>(f)]);
        } else if ((*it)->data(0, kRoleOp).isValid()) {
            (*it)->setSelected(false);
        }
    }
    m_selectedOp = -1;
    updateInfo();
}

void MainWindow::onPointPicked(QVector3D p, bool additive) {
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
    if (m_features.empty() || m_showingSim) return;
    // Tıklanan noktayı içeren en küçük unsur (Z aralığı da tutmalı)
    int best = -1;
    double bestArea = 1e30;
    const QPointF xy(p.x(), p.y());
    for (size_t k = 0; k < m_features.size(); ++k) {
        const Feature &f = m_features[k];
        const double tol = 0.3;
        if (p.z() > f.topZ + tol || p.z() < f.bottomZ - tol) continue;
        if (f.type == Feature::Flat && std::abs(p.z() - f.topZ) > tol) continue;
        // Delik/cep duvarına tıklanınca da seçilsin: sınırın biraz dışına tolerans
        if (!f.contains(xy) && !(f.type != Feature::Flat && regionContains({f.boundary}, xy))) continue;
        if (f.area < bestArea) {
            bestArea = f.area;
            best = static_cast<int>(k);
        }
    }
    if (best < 0) {
        // Duvar üzerindeki noktalar sınırın hemen dışında kalabilir: 0.5 mm içeri doğru tekrar dene
        for (size_t k = 0; k < m_features.size(); ++k) {
            const Feature &f = m_features[k];
            if (f.type == Feature::Flat || p.z() > f.topZ + 0.3 || p.z() < f.bottomZ - 0.3) continue;
            double dmin = 1e30;
            const auto &b = f.boundary;
            for (size_t i = 0, j = b.size() - 1; i < b.size(); j = i++) {
                const QPointF a = b[j], c = b[i], d = c - a;
                const double L2 = d.x() * d.x() + d.y() * d.y();
                const double t = L2 > 0 ? std::clamp(((xy.x() - a.x()) * d.x() + (xy.y() - a.y()) * d.y()) / L2, 0.0, 1.0) : 0.0;
                dmin = std::min(dmin, std::hypot(xy.x() - a.x() - t * d.x(), xy.y() - a.y() - t * d.y()));
            }
            if (dmin < 0.8 && f.area < bestArea) {
                bestArea = f.area;
                best = static_cast<int>(k);
            }
        }
    }
    if (!additive) std::fill(m_featSel.begin(), m_featSel.end(), 0);
    if (best >= 0) {
        m_featSel[static_cast<size_t>(best)] = additive ? !m_featSel[static_cast<size_t>(best)] : 1;
        statusBar()->showMessage(QStringLiteral("Seçildi: %1  (Ctrl ile çoklu seçim, sağ tık > işlem ekle)").arg(m_features[static_cast<size_t>(best)].describe()));
    }
    updateFeatureSelectionInTree();
    refreshOverlay();
}

void MainWindow::onAutoDrillHoles() {
    if (m_features.empty()) {
        if (!m_quiet) QMessageBox::information(this, QStringLiteral("Delik programı"), QStringLiteral("Önce bir STL modeli veya test parçası açın."));
        return;
    }
    // Seçili delikler, seçim yoksa tüm delikler; çapa göre gruplanır
    std::vector<int> sel = selectedFeatures();
    std::vector<int> holes;
    for (size_t k = 0; k < m_features.size(); ++k)
        if (m_features[k].type == Feature::Hole && m_features[k].diameter <= m_featOpts.maxHoleDiameter &&
            (sel.empty() || std::find(sel.begin(), sel.end(), int(k)) != sel.end()))
            holes.push_back(static_cast<int>(k));
    if (holes.empty()) {
        if (!m_quiet) QMessageBox::information(this, QStringLiteral("Delik programı"), QStringLiteral("Delinecek delik bulunamadı (Ø25 üstü dairesel cepler frezeyle işlenir)."));
        return;
    }
    std::vector<std::pair<double, std::vector<int>>> groups;
    for (int h : holes) {
        const double d = m_features[static_cast<size_t>(h)].diameter;
        auto it = std::find_if(groups.begin(), groups.end(), [&](const auto &g) { return m_featOpts.groupSimilarHoles && std::abs(g.first - d) < 0.1; });
        if (it == groups.end()) groups.push_back({d, {h}});
        else it->second.push_back(h);
    }
    std::sort(groups.begin(), groups.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
    const MachiningContext ctx = context();
    QStringList missing, made;
    for (const auto &g : groups) {
        const Tool *drill = nullptr;
        for (const Tool &t : m_tools.tools)
            if (t.type == ToolType::Drill && std::abs(t.diameter - g.first) <= 0.05) drill = &t;
        if (!drill) {
            missing << QStringLiteral("Ø%1 (%2 delik)").arg(g.first, 0, 'f', 2).arg(g.second.size());
            continue;
        }
        double maxDepth = 0;
        for (int h : g.second) maxDepth = std::max(maxDepth, m_features[static_cast<size_t>(h)].topZ - m_features[static_cast<size_t>(h)].bottomZ);
        Operation op;
        op.type = OpType::Drilling;
        op.p = defaultParams(op.type, ctx);
        op.p.toolNumber = drill->number;
        op.p.features = g.second;
        op.p.zFromFeatures = true;
        // Derin deliklerde gagalı delme (G83), kısa deliklerde G81
        op.p.cycle = maxDepth > 3.0 * drill->diameter ? DrillCycle::Peck : DrillCycle::Spot;
        op.p.peck = std::max(1.0, std::round(drill->diameter * 10) / 10.0);
        const CuttingData c = suggestCutting(*drill, m_material, m_maxRpm);
        op.p.rpm = c.rpm;
        op.p.feed = c.feed;
        op.p.plungeFeed = c.plungeFeed;
        op.name = QStringLiteral("Delik Ø%1 × %2").arg(g.first, 0, 'f', 2).arg(g.second.size());
        computeOp(op);
        if (m_lastCancelled) break;
        m_ops.push_back(op);
        made << op.name;
    }
    m_selectedOp = made.isEmpty() ? m_selectedOp : static_cast<int>(m_ops.size()) - 1;
    refreshTree();
    refreshOverlay();
    updateInfo();
    QString msg = made.isEmpty() ? QStringLiteral("Hiç delik işlemi eklenmedi.") : QStringLiteral("Eklenen işlemler:\n• ") + made.join(QStringLiteral("\n• "));
    if (!missing.isEmpty())
        msg += QStringLiteral("\n\nKütüphanede uygun matkap yok: %1\nTakımlar > Takım kütüphanesi'nden bu çaplarda matkap ekleyip tekrar çalıştırın.").arg(missing.join(QStringLiteral(", ")));
    if (m_quiet) statusBar()->showMessage(msg.replace('\n', ' '));
    else QMessageBox::information(this, QStringLiteral("Delik programı"), msg);
}

int MainWindow::selfTest() {
    m_quiet = true;
    int failures = 0;
    auto step = [&](const QString &what) { CrashGuard::breadcrumb(QStringLiteral("SELFTEST ") + what); };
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
            OperationDialog dlg(o, ctx, m_material, m_maxRpm, this);
            for (int pg = 0; pg < dlg.pageCount(); ++pg)
                for (int tb = 0; tb < (pg == 0 ? dlg.tabCount() : 1); ++tb) {
                    dlg.showPage(pg, pg == 0 ? tb : -1);
                    QCoreApplication::processEvents();
                }
            const Operation r = dlg.result();
            if (r.name.isEmpty()) ++failures;
        }
    }
    // Takım pencereleri: her sekme ve her takım tipi resmiyle açılıp kapanır
    {
        step(QStringLiteral("takım deposu penceresi"));
        ToolLibraryDialog lib(m_tools, this);
        lib.setMachine(m_material, m_maxRpm, kAtcPockets);
        lib.show();
        for (int c = 0; c < 4; ++c) {
            lib.findChild<QTabBar *>()->setCurrentIndex(c);
            QCoreApplication::processEvents();
        }
        lib.close();
        for (int ty = 0; ty < static_cast<int>(ToolType::Count); ++ty) {
            step(QStringLiteral("takım penceresi, tip %1").arg(ty));
            Tool t = m_tools.tools.empty() ? Tool() : m_tools.tools.front();
            t.type = static_cast<ToolType>(ty);
            if (t.type == ToolType::BallEndMill || t.type == ToolType::Lollipop) t.cornerRadius = t.diameter / 2;
            ToolEditDialog ed(t, &m_tools, this, m_material, m_maxRpm, kAtcPockets);
            ed.show();
            auto *tabs = ed.findChild<QTabWidget *>();
            for (int i = 0; tabs && i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                QCoreApplication::processEvents();
            }
            if (!ed.tool().validate().isEmpty() && ty == static_cast<int>(ToolType::FlatEndMill)) ++failures;
            ed.close();
        }
    }
    step(QStringLiteral("TAMAM, hata %1").arg(failures));
    m_quiet = false;
    return failures;
}

void MainWindow::addFeatureDemo() {
    m_quiet = true;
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
    refreshTree();
    refreshOverlay();
    updateInfo();
    m_quiet = false;
}

void MainWindow::refreshOverlay() {
    std::vector<Viewer::Segment> segs;
    // 2D çizim: model üstünde (veya DXF kalınlığında) mor çizgiler
    if (!m_drawing.empty()) {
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
    // Unsurlar: seçili olanlar sarı (üst ve alt kenar), diğerleri silik turuncu
    for (size_t k = 0; k < m_features.size() && !m_showingSim; ++k) {
        const Feature &f = m_features[k];
        const bool on = k < m_featSel.size() && m_featSel[k];
        if (!on && f.type == Feature::Flat) continue;
        const QVector3D col = on ? QVector3D(1.0f, 0.92f, 0.1f) : QVector3D(0.55f, 0.4f, 0.2f);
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
    // Takım yolları: seçili işlem parlak, diğerleri soluk
    for (int k = 0; k < static_cast<int>(m_ops.size()); ++k) {
        const Operation &op = m_ops[static_cast<size_t>(k)];
        const bool selected = (m_selectedOp < 0) || k == m_selectedOp;
        const float dim = selected ? 1.0f : 0.35f;
        const QVector3D cRapid = QVector3D(0.9f, 0.3f, 0.3f) * dim;
        const QVector3D cFeed = QVector3D(0.2f, 0.85f, 0.95f) * dim;
        const QVector3D cPlunge = QVector3D(0.95f, 0.85f, 0.2f) * dim;
        const auto &mv = op.path.moves;
        for (size_t i = 1; i < mv.size(); ++i) {
            const QVector3D c = mv[i].type == Move::Rapid ? cRapid : (mv[i].type == Move::Plunge ? cPlunge : cFeed);
            segs.push_back({mv[i - 1].p, mv[i].p, c});
        }
    }
    m_viewer->setOverlay(std::move(segs));
}

void MainWindow::updateInfo() {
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
                    .arg(formatDuration(estimateProgramSeconds(list, m_machine)), allDone ? QString() : QStringLiteral("+"))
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

void MainWindow::refreshTree() {
    const QSignalBlocker block(m_tree);
    m_tree->clear();
    new QTreeWidgetItem(m_tree, {QStringLiteral("Model: %1").arg(m_mesh.empty() ? QStringLiteral("yok") : m_mesh.name)});
    if (!m_drawing.empty())
        new QTreeWidgetItem(m_tree, {QStringLiteral("Çizim: %1 (%2 eleman)").arg(m_drawing.name).arg(m_drawing.items.size())});
    new QTreeWidgetItem(m_tree, {QStringLiteral("G54: %1").arg(originDescription())});
    auto *tools = new QTreeWidgetItem(m_tree, {QStringLiteral("Takımlar (%1)").arg(m_tools.tools.size())});
    {
        std::vector<const Tool *> sorted;
        for (const Tool &t : m_tools.tools) sorted.push_back(&t);
        std::sort(sorted.begin(), sorted.end(), [](const Tool *a, const Tool *b) { return a->number < b->number; });
        for (const Tool *t : sorted) {
            auto *it = new QTreeWidgetItem(tools, {QStringLiteral("T%1  %2").arg(t->number).arg(t->name)});
            it->setIcon(0, toolTypeIcon(t->type, 16));
            it->setToolTip(0, QStringLiteral("%1, Ø%2 mm").arg(toolTypeName(t->type)).arg(t->diameter));
        }
    }
    if (!m_features.empty()) {
        auto *fg = new QTreeWidgetItem(m_tree, {QStringLiteral("Unsurlar (%1)").arg(m_features.size())});
        fg->setToolTip(0, QStringLiteral("Unsura tıklayın veya 3D ekranda üstüne tıklayın (Ctrl ile çoklu seçim). Sağ tık: seçili unsurlara işlem ekle."));
        for (size_t k = 0; k < m_features.size(); ++k) {
            auto *it = new QTreeWidgetItem(fg, {QStringLiteral("%1. %2").arg(k + 1).arg(m_features[k].describe())});
            it->setData(0, kRoleFeat, static_cast<int>(k));
            if (k < m_featSel.size() && m_featSel[k]) it->setSelected(true);
        }
        fg->setExpanded(true);
    }
    auto *ops = new QTreeWidgetItem(m_tree, {QStringLiteral("İşlemler (%1)").arg(m_ops.size())});
    for (int i = 0; i < static_cast<int>(m_ops.size()); ++i) {
        const Operation &op = m_ops[static_cast<size_t>(i)];
        QString label = QStringLiteral("%1. %2  [T%3]").arg(i + 1).arg(op.name).arg(op.p.toolNumber);
        if (op.dirty) label += QStringLiteral("  (hesaplanmadı)");
        else if (!op.warnings.isEmpty()) label += QStringLiteral("  (uyarı var)");
        auto *it = new QTreeWidgetItem(ops, {label});
        it->setData(0, kRoleOp, i);
        it->setToolTip(0, op.warnings.join('\n'));
        if (i == m_selectedOp) it->setSelected(true);
    }
    ops->setExpanded(true);
    tools->setExpanded(false);
}

void MainWindow::onSaveGcode() {
    if (m_ops.empty()) {
        QMessageBox::information(this, QStringLiteral("G-code"), QStringLiteral("Önce İşlemler menüsünden en az bir işlem ekleyin."));
        return;
    }
    // Hesaplanmamış işlemleri önce hesapla
    for (auto &op : m_ops)
        if (op.dirty) {
            computeOp(op);
            if (m_lastCancelled) return;
        }
    std::vector<const Operation *> list;
    for (const auto &op : m_ops) list.push_back(&op);

    const QString base = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("G-code kaydet (Mitsubishi M80)"), base + QStringLiteral(".nc"),
                                                      QStringLiteral("G-code (*.nc *.tap *.txt)"));
    if (path.isEmpty()) return;
    PostOptions po;
    po.programName = base;
    po.workOrigin = m_stock.originPoint(modelBounds());
    po.maxRpm = m_maxRpm;
    po.tolerance = m_postTolerance;
    po.arcs = m_postArcs;
    po.shopName = m_shopName;
    po.highSpeed = m_postHighSpeed;
    po.cycleMinutes = estimateProgramSeconds(list, m_machine) / 60.0;
    QStringList warnings;
    const QString code = postMitsubishiM80(list, m_tools, po, &warnings);
    warnings << checkMachineTravel(list, m_tools, m_machine);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Hata"), QStringLiteral("Dosya yazılamadı: %1").arg(path));
        return;
    }
    f.write(code.toLatin1());
    f.close();
    refreshTree();
    QString msg = QStringLiteral("G-code kaydedildi:\n%1\n\n%2 satır.").arg(QDir::toNativeSeparators(path)).arg(code.count('\n'));
    if (!warnings.isEmpty()) msg += QStringLiteral("\n\nUyarılar:\n• ") + warnings.join(QStringLiteral("\n• "));
    msg += QStringLiteral("\n\nMakinede çalıştırmadan önce simülasyonda ve havada deneyin.");
    QMessageBox::information(this, QStringLiteral("G-code"), msg);
}

void MainWindow::onSimulate(bool uptoSelected) {
    if (m_simRunning) return;
    if (m_ops.empty()) {
        QMessageBox::information(this, QStringLiteral("Simülasyon"), QStringLiteral("Önce en az bir işlem ekleyin."));
        return;
    }
    for (auto &op : m_ops)
        if (op.dirty) {
            computeOp(op);
            if (m_lastCancelled) return;
        }
    std::vector<const Operation *> list;
    const int last = uptoSelected && m_selectedOp >= 0 ? m_selectedOp : static_cast<int>(m_ops.size()) - 1;
    for (int i = 0; i <= last; ++i) list.push_back(&m_ops[static_cast<size_t>(i)]);

    // Hassasiyet: ham parça büyüdükçe ızgara kabalaşır (yaklaşık 1 milyon hücre sınırı, en ince 0,2 mm)
    const Bounds sb = m_stock.box(modelBounds());
    const double area = std::max(1.0, double(sb.size().x()) * double(sb.size().y()));
    const double res = std::clamp(std::sqrt(area / 1.0e6), 0.2, 2.0);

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
    if (r.rapidCollisions + r.shankCollisions + r.holderCollisions == 0) {
        msg += QStringLiteral("<span style='color:#2a9a40'>Hızlı hareket, sap ve tutucu çarpışması bulunmadı.</span>");
    } else {
        msg += QStringLiteral("<br><span style='color:#d03030'><b>Çarpışma uyarıları:</b></span><br>• ") + r.messages.join(QStringLiteral("<br>• "));
    }
    msg += QStringLiteral("<br><br><i>Not: Simülasyon %1 mm ızgarayla yapılır; çok ince detaylar görünmeyebilir. Makinede yine de havada deneyin.</i>")
               .arg(res, 0, 'f', 2);
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("Simülasyon"));
    box.setTextFormat(Qt::RichText);
    box.setText(msg);
    box.setIcon(r.gougeCells > 0 || r.rapidCollisions + r.holderCollisions + r.shankCollisions > 0 ? QMessageBox::Warning : QMessageBox::Information);
    box.exec();
}

void MainWindow::onShowModel() {
    if (!m_showingSim) return;
    m_viewer->setMesh(m_mesh);
    m_viewer->setStockVisible(m_showStock->isChecked());
    m_showingSim = false;
}

void MainWindow::onToolLibrary() {
    ToolLibraryDialog dlg(m_tools, this);
    dlg.setStoragePath(toolLibraryPath());  // her değişiklik hemen dosyaya yazılır
    dlg.setMachine(m_material, m_maxRpm, kAtcPockets);
    dlg.exec();
    if (!dlg.modified()) return;
    m_tools = dlg.library();
    for (auto &op : m_ops) op.dirty = true;
    refreshTree();
}

void MainWindow::toolLibraryChanged() {
    QString err;
    if (!m_tools.save(toolLibraryPath(), &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
    for (auto &op : m_ops) op.dirty = true;
    refreshTree();
}

void MainWindow::onAbout() {
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("FurCAM hakkında"));
    box.setIconPixmap(QPixmap(QStringLiteral(":/furcam-logo.png"))
                          .scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    box.setText(QStringLiteral("<b>FurCAM %1</b><br>Kalıp işleme odaklı CAM programı.<br><br>"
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
    m_features = filterFeatures(m_featuresAll, m_featOpts);
    m_featSel.assign(m_features.size(), 0);
    for (auto &op : m_ops) {
        if (!op.p.features.empty()) op.dirty = true;
        op.p.features.clear();  // unsur numaraları değişti
    }
    refreshTree();
    refreshOverlay();
    updateInfo();
    statusBar()->showMessage(QStringLiteral("%1 unsur bulundu.").arg(m_features.size()), 6000);
}

// Strateji menüsü: gruplu, simgeli. Desteklenmeyen EdgeCAM çevrimleri soluk gösterilir.
void MainWindow::populateStrategyMenu(QMenu *menu, QToolBar *tb) {
    const QStringList names = opTypeNames();
    auto add = [&](QMenu *m, OpType t, Pic pic, bool toolbar = false) {
        const int i = static_cast<int>(t);
        QAction *a = m->addAction(strategyIcon(pic), names[i] + QStringLiteral("…"), this, [this, t] { onAddOperation(t); });
        if (tb && toolbar) tb->addAction(a);
    };
    auto grey = [&](QMenu *m, const QString &name, Pic pic) {
        QAction *a = m->addAction(strategyIcon(pic), name);
        a->setEnabled(false);
        a->setToolTip(QStringLiteral("Bu sürümde yok"));
    };
    QMenu *g2 = menu->addMenu(QStringLiteral("2D / 2.5D çevrimler"));
    add(g2, OpType::Facing, Pic::Facing, true);
    add(g2, OpType::Contour2D, Pic::Contour, true);
    add(g2, OpType::Pocket2D, Pic::Pocket, true);
    add(g2, OpType::TrochoidalSlot, Pic::Slot, true);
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
    grey(gf, QStringLiteral("Yüzey hattında tarama (gerçek yüzey gerekir)"), Pic::IsoLines);
    QMenu *gp = menu->addMenu(QStringLiteral("Yansıtma"));
    add(gp, OpType::ProjectCurve, Pic::ProjCurve);
    add(gp, OpType::ProjectBoundary, Pic::ProjBoundary);
    add(gp, OpType::ProjectFlow, Pic::ProjFlow);
    add(gp, OpType::ProjectCircular, Pic::ProjCircular);
    QMenu *gx = menu->addMenu(QStringLiteral("Çok eksen (bu sürümde yok)"));
    grey(gx, QStringLiteral("3-5 eksen döndür"), Pic::FiveAxis);
    grey(gx, QStringLiteral("Beş eksen"), Pic::FiveAxis);
    grey(gx, QStringLiteral("İleri beş eksen"), Pic::FiveAxis);
    grey(gx, QStringLiteral("Eklemeli imalat"), Pic::Additive);
}
