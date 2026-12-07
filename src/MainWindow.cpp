#include "MainWindow.h"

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
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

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
    statusBar()->showMessage(QStringLiteral("Hazır. Dosya > Model aç ile bir STL açın veya Test parçası oluşturun."));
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
    m_tree->setMinimumHeight(180);
    lay->addWidget(m_tree);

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
    form->addRow(QStringLiteral("X/Y payı (her yana)"), m_offXY);
    form->addRow(QStringLiteral("Üst pay"), m_offTop);
    form->addRow(QStringLiteral("Alt pay"), m_offBottom);
    m_showStock = new QCheckBox(QStringLiteral("Ham parçayı göster"));
    m_showStock->setChecked(true);
    connect(m_showStock, &QCheckBox::toggled, m_viewer, &Viewer::setStockVisible);
    form->addRow(m_showStock);
    lay->addWidget(stockBox);

    auto *originBox = new QGroupBox(QStringLiteral("İş parçası sıfırı (G54)"));
    auto *of = new QFormLayout(originBox);
    m_origin = new QComboBox;
    m_origin->addItems(originModeNames());
    connect(m_origin, &QComboBox::currentIndexChanged, this, &MainWindow::onStockChanged);
    of->addRow(QStringLiteral("Konum"), m_origin);
    lay->addWidget(originBox);

    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(m_info);
    lay->addStretch();

    auto *dock = new QDockWidget(QStringLiteral("Kurulum"), this);
    dock->setObjectName(QStringLiteral("setupDock"));
    dock->setWidget(panel);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::LeftDockWidgetArea, dock);
}

bool MainWindow::openModel(const QString &path) {
    Mesh m;
    QString err;
    if (!m.loadStl(path, &err)) {
        QMessageBox::warning(this, QStringLiteral("Model açılamadı"), err);
        return false;
    }
    m_mesh = std::move(m);
    m_viewer->setMesh(m_mesh);
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    statusBar()->showMessage(QStringLiteral("%1 açıldı (%2 üçgen)").arg(QFileInfo(path).fileName()).arg(m_mesh.triangles.size()));
    return true;
}

void MainWindow::loadTestPart(int index) {
    m_mesh = makeTestPart(static_cast<TestPart>(index), 0.5);
    m_viewer->setMesh(m_mesh);
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    statusBar()->showMessage(QStringLiteral("Test parçası oluşturuldu: %1").arg(testPartNames().value(index)));
}

void MainWindow::onOpen() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Model aç"), {}, QStringLiteral("STL dosyaları (*.stl *.STL)"));
    if (!path.isEmpty()) openModel(path);
}

void MainWindow::onStockChanged() {
    m_stock.offsetXY = m_offXY->value();
    m_stock.offsetTop = m_offTop->value();
    m_stock.offsetBottom = m_offBottom->value();
    m_stock.origin = static_cast<OriginMode>(m_origin->currentIndex());
    const Bounds mb = m_mesh.bounds();
    m_viewer->setStock(m_stock.box(mb));
    m_viewer->setOrigin(mb.valid ? m_stock.originPoint(mb) : QVector3D());
    refreshTree();
    updateInfo();
}

void MainWindow::updateInfo() {
    const Bounds mb = m_mesh.bounds();
    if (!mb.valid) {
        m_info->setText(QStringLiteral("<b>Makine:</b> %1<br>Model yüklü değil.").arg(m_machine.name));
        return;
    }
    const Bounds sb = m_stock.box(mb);
    const QVector3D ms = mb.size(), ss = sb.size(), o = m_stock.originPoint(mb);
    auto v3 = [](const QVector3D &v) {
        return QStringLiteral("%1 × %2 × %3 mm").arg(v.x(), 0, 'f', 2).arg(v.y(), 0, 'f', 2).arg(v.z(), 0, 'f', 2);
    };
    // G54'e göre model alt noktası (en derin Z)
    const double deepest = mb.min.z() - o.z();
    QString text = QStringLiteral("<b>Makine:</b> %1<br><b>Model:</b> %2<br><b>Ham parça:</b> %3<br>"
                                  "<b>En derin nokta:</b> Z %4 mm (G54'e göre)")
                       .arg(m_machine.name, v3(ms), v3(ss))
                       .arg(deepest, 0, 'f', 2);
    const QString fit = m_stock.checkFits(mb, m_machine);
    if (!fit.isEmpty()) text += QStringLiteral("<br><span style='color:#e05050'><b>Uyarı:</b> %1</span>").arg(fit);
    m_info->setText(text);
}

void MainWindow::refreshTree() {
    m_tree->clear();
    auto *model = new QTreeWidgetItem(m_tree, {QStringLiteral("Model: %1").arg(m_mesh.empty() ? QStringLiteral("yok") : m_mesh.name)});
    auto *stock = new QTreeWidgetItem(m_tree, {QStringLiteral("Ham parça")});
    auto *origin = new QTreeWidgetItem(m_tree, {QStringLiteral("G54: %1").arg(originModeNames().value(static_cast<int>(m_stock.origin)))});
    auto *tools = new QTreeWidgetItem(m_tree, {QStringLiteral("Takımlar (%1)").arg(m_tools.tools.size())});
    for (const Tool &t : m_tools.tools)
        new QTreeWidgetItem(tools, {QStringLiteral("T%1  %2").arg(t.number).arg(t.name)});
    new QTreeWidgetItem(m_tree, {QStringLiteral("İşlemler (Faz 2'de eklenecek)")});
    Q_UNUSED(model);
    Q_UNUSED(stock);
    Q_UNUSED(origin);
    tools->setExpanded(true);
}

void MainWindow::onToolLibrary() {
    ToolLibraryDialog dlg(m_tools, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_tools = dlg.library();
    QString err;
    if (!m_tools.save(toolLibraryPath(), &err)) QMessageBox::warning(this, QStringLiteral("Hata"), err);
    refreshTree();
}

void MainWindow::onAbout() {
    QMessageBox::about(this, QStringLiteral("FurCAM hakkında"),
                       QStringLiteral("<b>FurCAM %1</b><br>Kalıp işleme odaklı CAM programı.<br><br>"
                                      "Faz 1: model açma, ham parça, G54 ve takım kütüphanesi.<br>"
                                      "Üretilen G-code makinede çalıştırılmadan önce mutlaka simülasyonda ve havada denenmelidir.")
                           .arg(QApplication::applicationVersion()));
}
