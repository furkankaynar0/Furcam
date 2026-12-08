#include "MainWindow.h"

#include "Checks.h"

#include "OperationDialog.h"
#include "PostM80.h"
#include "Simulation.h"
#include "TestParts.h"
#include "ToolLibraryDialog.h"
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
#include <QProgressDialog>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace {
constexpr int kRoleOp = Qt::UserRole + 1;  // İşlem indeksi
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("FurCAM %1").arg(QApplication::applicationVersion()));
    resize(1400, 860);

    m_viewer = new Viewer(this);
    setCentralWidget(m_viewer);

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
    const QStringList opNames = opTypeNames();
    // Menü sırası: 2D işlemler, sonra 3D işlemler
    const int order[] = {0, 1, 2, 10, 8, 3, -1, 9, 4, 7, 5, 6};
    for (int i : order) {
        if (i < 0) {
            ops->addSeparator();
            otb->addSeparator();
            continue;
        }
        QAction *a = ops->addAction(opNames[i] + QStringLiteral("…"), this, [this, i] { onAddOperation(static_cast<OpType>(i)); });
        otb->addAction(a);
    }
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
        connect(s, &QDoubleSpinBox::valueChanged, this, &MainWindow::onStockChanged);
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

    auto *originBox = new QGroupBox(QStringLiteral("İş parçası sıfırı (G54) ve malzeme"));
    auto *of = new QFormLayout(originBox);
    m_origin = new QComboBox;
    m_origin->addItems(originModeNames());
    connect(m_origin, &QComboBox::currentIndexChanged, this, &MainWindow::onStockChanged);
    of->addRow(QStringLiteral("G54 konumu"), m_origin);
    m_materialCombo = new QComboBox;
    m_materialCombo->addItems(materialNames());
    connect(m_materialCombo, &QComboBox::currentIndexChanged, this, [this](int i) { m_material = static_cast<MaterialGroup>(i); });
    of->addRow(QStringLiteral("Malzeme"), m_materialCombo);
    m_maxRpmSpin = new QSpinBox;
    m_maxRpmSpin->setRange(1000, 30000);
    m_maxRpmSpin->setSingleStep(500);
    m_maxRpmSpin->setValue(m_maxRpm);
    m_maxRpmSpin->setSuffix(QStringLiteral(" dev/dk"));
    m_maxRpmSpin->setToolTip(QStringLiteral("Wellon VMC 1160 iş mili en yüksek devri. Makinenizin etiketine göre düzeltin."));
    connect(m_maxRpmSpin, &QSpinBox::valueChanged, this, [this](int v) { m_maxRpm = v; });
    of->addRow(QStringLiteral("İş mili sınırı"), m_maxRpmSpin);
    lay->addWidget(originBox);

    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    lay->addWidget(m_info, 1);

    auto *dock = new QDockWidget(QStringLiteral("Kurulum"), this);
    dock->setObjectName(QStringLiteral("setupDock"));
    dock->setWidget(panel);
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
    return c;
}

bool MainWindow::openModel(const QString &path) {
    Mesh m;
    QString err;
    if (!m.loadStl(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Model açılamadı"), err);
        return false;
    }
    m_mesh = std::move(m);
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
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
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    statusBar()->showMessage(QStringLiteral("Test parçası oluşturuldu: %1").arg(testPartNames().value(index)));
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
    m_stock.origin = static_cast<OriginMode>(m_origin->currentIndex());
    const Bounds mb = modelBounds();
    m_viewer->setStock(m_stock.box(mb));
    m_viewer->setOrigin(mb.valid ? m_stock.originPoint(mb) : QVector3D());
    for (auto &op : m_ops) op.dirty = true;  // Ham parça değişti: yollar yeniden hesaplanmalı
    refreshTree();
    refreshOverlay();
    updateInfo();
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
    QThread *worker = QThread::create([&] { ok = computeOperation(work, ctx); });
    QProgressDialog dlg(QStringLiteral("%1 hesaplanıyor...").arg(op.name), QStringLiteral("İptal"), 0, 0, this);
    dlg.setWindowTitle(QStringLiteral("Takım yolu"));
    dlg.setWindowModality(Qt::WindowModal);
    dlg.setAutoReset(false);
    dlg.setAutoClose(false);
    dlg.setMinimumDuration(400);
    connect(&dlg, &QProgressDialog::canceled, &dlg, [&] {
        cancel.store(true);
        dlg.setLabelText(QStringLiteral("İptal ediliyor..."));
    });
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
    const bool wasCancelled = cancel.load();  // close() de canceled sinyali verir: önce oku
    dlg.disconnect();
    dlg.close();
    QApplication::restoreOverrideCursor();
    if (wasCancelled) {
        m_lastCancelled = true;
        op.dirty = true;
        statusBar()->showMessage(QStringLiteral("%1 hesabı iptal edildi.").arg(op.name), 5000);
        return false;
    }
    op = std::move(work);
    statusBar()->showMessage(QStringLiteral("%1 hesaplandı (%2 sn)").arg(op.name).arg(t.elapsed() / 1000.0, 0, 'f', 1));
    return ok;
}

void MainWindow::onAddOperation(OpType type) {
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
    case OpType::Drilling: op.p.toolNumber = pick({ToolType::Drill}); break;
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
    case OpType::Chamfer2D: op.p.toolNumber = pick({ToolType::Chamfer}); break;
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
    OperationDialog dlg(op, ctx, m_material, m_maxRpm, this);
    if (dlg.exec() != QDialog::Accepted) return;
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
    if (dlg.exec() != QDialog::Accepted) return;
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
    if (!sel.isEmpty() && sel.front()->data(0, kRoleOp).isValid()) idx = sel.front()->data(0, kRoleOp).toInt();
    if (idx == m_selectedOp) return;
    m_selectedOp = idx;
    refreshOverlay();
    updateInfo();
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

    if (m_selectedOp >= 0 && m_selectedOp < static_cast<int>(m_ops.size())) {
        const Operation &op = m_ops[static_cast<size_t>(m_selectedOp)];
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
    new QTreeWidgetItem(m_tree, {QStringLiteral("G54: %1").arg(originModeNames().value(static_cast<int>(m_stock.origin)))});
    auto *tools = new QTreeWidgetItem(m_tree, {QStringLiteral("Takımlar (%1)").arg(m_tools.tools.size())});
    for (const Tool &t : m_tools.tools) new QTreeWidgetItem(tools, {QStringLiteral("T%1  %2").arg(t.number).arg(t.name)});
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
    QThread *worker = QThread::create([&] {
        r = simulate(list, ctx, res, 0.35, [&](double f) {
            progress.store(static_cast<int>(f * 1000));
            return !cancel.load();
        });
    });
    QProgressDialog dlg(QStringLiteral("Simülasyon hesaplanıyor... (ızgara %1 mm)").arg(res, 0, 'f', 2), QStringLiteral("İptal"), 0, 1000, this);
    dlg.setWindowTitle(QStringLiteral("Simülasyon"));
    dlg.setWindowModality(Qt::WindowModal);
    dlg.setAutoReset(false);
    dlg.setAutoClose(false);
    dlg.setMinimumDuration(0);
    dlg.setValue(0);
    connect(&dlg, &QProgressDialog::canceled, &dlg, [&] {
        cancel.store(true);
        dlg.setLabelText(QStringLiteral("İptal ediliyor..."));
    });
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
    dlg.close();
    m_simRunning = false;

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
    if (dlg.exec() != QDialog::Accepted) return;
    m_tools = dlg.library();
    QString err;
    if (!m_tools.save(toolLibraryPath(), &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
    for (auto &op : m_ops) op.dirty = true;
    refreshTree();
}

void MainWindow::onAbout() {
    QMessageBox::about(this, QStringLiteral("FurCAM hakkında"),
                       QStringLiteral("<b>FurCAM %1</b><br>Kalıp işleme odaklı CAM programı.<br><br>"
                                      "2D/2.5D işlemler, pah, Z-seviye ve artık kaba işleme, paralel ve Z-sabit bitirme, simülasyon, Mitsubishi M80 G-code.<br><br>"
                                      "Üretilen G-code makinede çalıştırılmadan önce mutlaka simülasyonda ve havada denenmelidir.")
                           .arg(QApplication::applicationVersion()));
}
