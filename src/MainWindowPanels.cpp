// EdgeCAM düzeninde çerçeve öğeleri: Başlangıç ekranı (yeni oturum, son dosyalar / klasörler),
// Katmanlar paneli (model, kütük, çizim, unsur tipleri, takım yolları göster / gizle),
// Takip (anlık X Y Z, G54'e göre) ve Bilgi Penceresi (durum mesajları geçmişi), Pencereler menüsü.
#include "MainWindow.h"
#include "RibbonIcons.h"
#include "TestParts.h"
#include "Viewer.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
constexpr int kRoleLayer = Qt::UserRole + 7;
constexpr int kMaxRecent = 12;

QDockWidget *panelDock(QMainWindow *w, const QString &title, const QString &name, QWidget *content) {
    auto *dock = new QDockWidget(title, w);
    dock->setObjectName(name);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
    dock->setStyleSheet(QStringLiteral("QDockWidget { font-size: 15px; } QDockWidget::title { padding: 4px 6px; background: palette(window); }"));
    return dock;
}

QString featureLayerName(int type) {
    switch (type) {
    case 0: return QStringLiteral("Delik");
    case 1: return QStringLiteral("Cep");
    case 2: return QStringLiteral("3B Boşluk");
    case 3: return QStringLiteral("Düz Yüzey");
    case 4: return QStringLiteral("Ada");
    case 5: return QStringLiteral("Açık Cep");
    case 6: return QStringLiteral("Dış Kontur");
    }
    return QStringLiteral("Unsur");
}

QStringList recentFiles() {
    QSettings st;
    QStringList l = st.value(QStringLiteral("recent/files")).toStringList();
    l.erase(std::remove_if(l.begin(), l.end(), [](const QString &p) { return !QFileInfo::exists(p); }), l.end());
    return l;
}
}  // namespace

// ============================================================================================
// Başlangıç ekranı
// ============================================================================================
QWidget *MainWindow::buildStartPage() {
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("startPage"));
    page->setStyleSheet(QStringLiteral(
        "#startPage { background: palette(base); }"
        "QLabel#startTitle { font-size: 30px; font-weight: 300; }"
        "QLabel#startHead { font-size: 18px; color: palette(link); margin-top: 6px; }"
        "QPushButton.startTile { text-align: left; padding: 12px 14px; font-size: 15px; border: 1px solid palette(mid);"
        " background: palette(button); min-width: 250px; }"
        "QPushButton.startTile:hover { background: palette(highlight); color: palette(highlighted-text); }"
        "QListWidget { border: 1px solid palette(mid); font-size: 14px; }"
        "QListWidget::item { padding: 6px; }"));
    auto *outer = new QVBoxLayout(page);
    outer->setContentsMargins(40, 28, 40, 28);
    auto *title = new QLabel(QStringLiteral("Başlangıç"));
    title->setObjectName(QStringLiteral("startTitle"));
    outer->addWidget(title);
    auto *cols = new QHBoxLayout;
    cols->setSpacing(28);
    outer->addLayout(cols, 1);

    auto head = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName(QStringLiteral("startHead"));
        return l;
    };
    auto tile = [this](Cmd ic, const QString &t, const QString &sub, auto &&fn) {
        auto *b = new QPushButton(cmdIcon(ic), t + QStringLiteral("\n") + sub);
        b->setProperty("class", QStringLiteral("startTile"));
        b->setIconSize(QSize(36, 36));
        b->setCursor(Qt::PointingHandCursor);
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };

    // ---- Yeni Dosyalar ----
    auto *c1 = new QVBoxLayout;
    c1->addWidget(head(QStringLiteral("Yeni Dosyalar")));
    c1->addWidget(tile(Cmd::Machine, QStringLiteral("Freze"), QStringLiteral("Freze ortamı için yeni bir oturum"), [this] { showWorkspace(); }));
    c1->addWidget(tile(Cmd::Part, QStringLiteral("Torna"), QStringLiteral("FurCam Torna'yı açar"), [this] {
        QString exe = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("FurCamTorna"));
#ifdef Q_OS_WIN
        exe += QStringLiteral(".exe");
#endif
        if (!QProcess::startDetached(exe, {})) statusBar()->showMessage(QStringLiteral("FurCam Torna başlatılamadı: %1").arg(exe), 6000);
    }));
    c1->addWidget(tile(Cmd::FeatWire, QStringLiteral("Tel Erozyon"), QStringLiteral("FurCam Tel Erozyon'u açar"), [this] {
        QString exe = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("FurCamTel"));
#ifdef Q_OS_WIN
        exe += QStringLiteral(".exe");
#endif
        if (!QProcess::startDetached(exe, {})) statusBar()->showMessage(QStringLiteral("FurCam Tel Erozyon başlatılamadı: %1").arg(exe), 6000);
    }));
    c1->addWidget(tile(Cmd::Open, QStringLiteral("Model Aç"), QStringLiteral("STEP, IGES veya STL"), [this] { onOpen(); }));
    c1->addWidget(tile(Cmd::Open, QStringLiteral("Proje Aç"), QStringLiteral("Kayıtlı FurCam projesi (.fcam)"), [this] { onOpenProject(); }));
    c1->addWidget(tile(Cmd::ImportDxf, QStringLiteral("DXF / DWG İçe Aktar"), QStringLiteral("2B çizimden program"), [this] { onImportDxf(); }));
    c1->addWidget(tile(Cmd::TestPart, QStringLiteral("Test Parçası"), QStringLiteral("Hazır örnek kalıp plakası"), [this] { loadTestPart(3); }));
    c1->addStretch(1);
    cols->addLayout(c1);

    // ---- Son Kullanılan Dosyalar ----
    auto *c2 = new QVBoxLayout;
    c2->addWidget(head(QStringLiteral("Son Kullanılan Dosyalar")));
    m_recentList = new QListWidget;
    m_recentList->setIconSize(QSize(28, 28));
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem *it) { openRecent(it->data(Qt::UserRole).toString()); });
    connect(m_recentList, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) { openRecent(it->data(Qt::UserRole).toString()); });
    c2->addWidget(m_recentList, 1);
    cols->addLayout(c2, 3);

    // ---- Son Kullanılan Klasörler ----
    auto *c3 = new QVBoxLayout;
    c3->addWidget(head(QStringLiteral("Son Kullanılan Klasörler")));
    m_recentDirs = new QListWidget;
    m_recentDirs->setIconSize(QSize(24, 24));
    connect(m_recentDirs, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Dosya aç"), it->data(Qt::UserRole).toString(),
                                                          QStringLiteral("FurCam dosyaları (*.fcam *.step *.stp *.igs *.iges *.stl *.dxf *.dwg);;Tüm dosyalar (*)"));
        if (!path.isEmpty()) openRecent(path);
    });
    c3->addWidget(m_recentDirs, 1);
    cols->addLayout(c3, 2);

    refreshStartPage();
    return page;
}

void MainWindow::refreshStartPage() {
    if (!m_recentList) return;
    m_recentList->clear();
    m_recentDirs->clear();
    const QStringList files = recentFiles();
    QStringList dirs;
    for (const QString &f : files) {
        const QFileInfo fi(f);
        const QString suf = fi.suffix().toLower();
        const Cmd ic = suf == QLatin1String("fcam") ? Cmd::Open : (suf == QLatin1String("dxf") || suf == QLatin1String("dwg")) ? Cmd::ImportDxf : Cmd::Part;
        auto *it = new QListWidgetItem(cmdIcon(ic), QStringLiteral("%1\n%2  ·  %3")
                                                        .arg(fi.fileName(), QDir::toNativeSeparators(fi.absolutePath()),
                                                             fi.lastModified().toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
        it->setData(Qt::UserRole, f);
        it->setToolTip(QDir::toNativeSeparators(f));
        m_recentList->addItem(it);
        if (!dirs.contains(fi.absolutePath())) dirs << fi.absolutePath();
    }
    if (files.isEmpty()) {
        auto *it = new QListWidgetItem(QStringLiteral("Henüz dosya açılmadı."));
        it->setFlags(Qt::NoItemFlags);
        m_recentList->addItem(it);
    }
    for (const QString &d : dirs) {
        auto *it = new QListWidgetItem(style()->standardIcon(QStyle::SP_DirIcon), QDir::toNativeSeparators(d));
        it->setData(Qt::UserRole, d);
        m_recentDirs->addItem(it);
    }
}

void MainWindow::addRecent(const QString &path) {
    if (path.isEmpty()) return;
    const QString abs = QFileInfo(path).absoluteFilePath();
    QSettings st;
    QStringList l = st.value(QStringLiteral("recent/files")).toStringList();
    l.removeAll(abs);
    l.prepend(abs);
    while (l.size() > kMaxRecent) l.removeLast();
    st.setValue(QStringLiteral("recent/files"), l);
    refreshStartPage();
}

void MainWindow::openRecent(const QString &path) {
    if (path.isEmpty()) return;
    if (!QFileInfo::exists(path)) {
        statusBar()->showMessage(QStringLiteral("Dosya bulunamadı: %1").arg(path), 6000);
        refreshStartPage();
        return;
    }
    const QString suf = QFileInfo(path).suffix().toLower();
    if (suf == QLatin1String("fcam")) openProject(path);
    else if (suf == QLatin1String("dxf") || suf == QLatin1String("dwg")) openDxf(path);
    else openModel(path);
}

void MainWindow::showWorkspace() {
    if (m_centerStack) m_centerStack->setCurrentIndex(1);
}

void MainWindow::showStartPage() {
    if (!m_centerStack) return;
    refreshStartPage();
    m_centerStack->setCurrentIndex(0);
}

// ============================================================================================
// Katmanlar, Takip, Bilgi Penceresi
// ============================================================================================
void MainWindow::buildExtraPanels() {
    // ---- Katmanlar ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(4, 4, 4, 4);
        auto *hint = new QLabel(QStringLiteral("İşaretini kaldırdığınız katman ekranda gizlenir. Hesaplara etkisi yoktur."));
        hint->setWordWrap(true);
        v->addWidget(hint);
        m_layerTree = new QTreeWidget;
        m_layerTree->setColumnCount(2);
        m_layerTree->setHeaderLabels({QStringLiteral("Ad"), QStringLiteral("Göster")});
        m_layerTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        m_layerTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        m_layerTree->setRootIsDecorated(true);
        connect(m_layerTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int col) {
            if (col != 0) return;
            const QString key = it->data(0, kRoleLayer).toString();
            if (key.isEmpty()) return;
            const bool on = it->checkState(0) == Qt::Checked;
            {
                const QSignalBlocker b(m_layerTree);
                it->setText(1, on ? QStringLiteral("Evet") : QStringLiteral("Hayır"));
                for (int i = 0; i < it->childCount(); ++i) {
                    it->child(i)->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
                    it->child(i)->setText(1, on ? QStringLiteral("Evet") : QStringLiteral("Hayır"));
                    const QString ck = it->child(i)->data(0, kRoleLayer).toString();
                    if (on) m_layerOff.erase(ck); else m_layerOff.insert(ck);
                }
            }
            if (on) m_layerOff.erase(key); else m_layerOff.insert(key);
            applyLayers();
        });
        connect(m_layerTree, &QTreeWidget::itemDoubleClicked, this, [](QTreeWidgetItem *it, int) {
            if (it->flags() & Qt::ItemIsUserCheckable) it->setCheckState(0, it->checkState(0) == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        });
        v->addWidget(m_layerTree, 1);
        auto *row = new QHBoxLayout;
        auto *all = new QPushButton(QStringLiteral("Hepsini Göster"));
        connect(all, &QPushButton::clicked, this, [this] {
            m_layerOff.clear();
            m_layerKeys.clear();
            refreshLayers();
            applyLayers();
        });
        row->addWidget(all);
        row->addStretch(1);
        v->addLayout(row);
        m_layersDock = panelDock(this, QStringLiteral("Katmanlar"), QStringLiteral("layersDock"), w);
        addDockWidget(Qt::LeftDockWidgetArea, m_layersDock);
        tabifyDockWidget(m_ncDock, m_layersDock);
    }
    // ---- Takip ----
    {
        auto *w = new QWidget;
        auto *g = new QGridLayout(w);
        g->setContentsMargins(10, 6, 10, 6);
        auto big = [](const QString &t, const QString &col) {
            auto *l = new QLabel(t);
            l->setStyleSheet(QStringLiteral("font: bold 16px 'Consolas'; color: %1;").arg(col));
            return l;
        };
        m_trackX = big(QStringLiteral("X  —"), QStringLiteral("#d84040"));
        m_trackY = big(QStringLiteral("Y  —"), QStringLiteral("#2f9a3a"));
        m_trackZ = big(QStringLiteral("Z  —"), QStringLiteral("#3a6fd8"));
        m_trackWhat = new QLabel(QStringLiteral("Simülasyonda takım ucu, ya da modelde tıklanan nokta (G54'e göre)"));
        m_trackWhat->setWordWrap(true);
        g->addWidget(m_trackX, 0, 0);
        g->addWidget(m_trackY, 0, 1);
        g->addWidget(m_trackZ, 0, 2);
        g->addWidget(m_trackWhat, 1, 0, 1, 3);
        g->setColumnStretch(3, 1);
        m_trackDock = panelDock(this, QStringLiteral("Takip"), QStringLiteral("trackDock"), w);
        addDockWidget(Qt::BottomDockWidgetArea, m_trackDock);
    }
    // ---- Bilgi Penceresi ----
    {
        m_infoList = new QListWidget;
        m_infoList->setStyleSheet(QStringLiteral("QListWidget { font-size: 13px; }"));
        m_infoList->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(m_infoList, &QListWidget::customContextMenuRequested, this, [this](const QPoint &p) {
            QMenu m;
            m.addAction(QStringLiteral("Temizle"), m_infoList, &QListWidget::clear);
            m.exec(m_infoList->viewport()->mapToGlobal(p));
        });
        connect(statusBar(), &QStatusBar::messageChanged, this, [this](const QString &msg) { logInfo(msg); });
        m_infoDock = panelDock(this, QStringLiteral("Bilgi Penceresi"), QStringLiteral("infoDock"), m_infoList);
        addDockWidget(Qt::BottomDockWidgetArea, m_infoDock);
        tabifyDockWidget(m_infoDock, m_trackDock);
        if (m_movesDock) tabifyDockWidget(m_infoDock, m_movesDock);
        m_infoDock->raise();
        resizeDocks({m_infoDock}, {110}, Qt::Vertical);
    }
    QSettings st;
    if (!st.value(QStringLiteral("ui/bottomPanels"), true).toBool()) {
        m_infoDock->hide();
        m_trackDock->hide();
    }
    refreshLayers();
    m_setupDock->raise();
    // Sekme adları kısaltılmasın (çok panel yan yana): kaydırma okları kullanılır
    QTimer::singleShot(0, this, [this] {
        for (QTabBar *tb : findChildren<QTabBar *>()) {
            if (tb->parent() != this) continue;
            tb->setElideMode(Qt::ElideNone);
            tb->setUsesScrollButtons(true);
        }
    });
}

void MainWindow::logInfo(const QString &msg) {
    if (!m_infoList || msg.trimmed().isEmpty() || msg == m_lastInfo) return;
    m_lastInfo = msg;
    m_infoList->addItem(QStringLiteral("%1   %2").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), msg));
    while (m_infoList->count() > 400) delete m_infoList->takeItem(0);
    m_infoList->scrollToBottom();
}

void MainWindow::setTrackPosition(const QVector3D &world, const QString &what) {
    if (!m_trackX) return;
    const Bounds mb = modelBounds();
    const QVector3D o = mb.valid ? m_stock.originPoint(mb) : QVector3D();
    const QVector3D p = world - o;
    m_trackX->setText(QStringLiteral("X %1").arg(p.x(), 9, 'f', 3));
    m_trackY->setText(QStringLiteral("Y %1").arg(p.y(), 9, 'f', 3));
    m_trackZ->setText(QStringLiteral("Z %1").arg(p.z(), 9, 'f', 3));
    m_trackWhat->setText(what);
}

QMenu *MainWindow::makeWindowsMenu() {
    auto *menu = new QMenu(this);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        const std::pair<QDockWidget *, QString> docks[] = {
            {m_setupDock, QStringLiteral("Ayar")},          {m_featDock, QStringLiteral("Unsurlar")},
            {m_opsDock, QStringLiteral("İşlem")},           {m_ncDock, QStringLiteral("NC Kod")},
            {m_layersDock, QStringLiteral("Katmanlar")},    {m_keysDock, QStringLiteral("Kısayollar")},
            {m_infoDock, QStringLiteral("Bilgi Penceresi")}, {m_trackDock, QStringLiteral("Takip")},
            {m_movesDock, QStringLiteral("Hareketler")},
        };
        for (const auto &[d, name] : docks) {
            if (!d) continue;
            QAction *a = menu->addAction(name);
            a->setCheckable(true);
            a->setChecked(d->isVisible());
            connect(a, &QAction::toggled, this, [this, d](bool on) {
                d->setVisible(on);
                if (on) d->raise();
                if (d == m_infoDock || d == m_trackDock)
                    QSettings().setValue(QStringLiteral("ui/bottomPanels"), m_infoDock->isVisible() || m_trackDock->isVisible());
            });
        }
        menu->addSeparator();
        menu->addAction(QStringLiteral("Başlangıç Ekranı"), this, &MainWindow::showStartPage);
        menu->addAction(QStringLiteral("Varsayılan düzene dön"), this, [this] {
            for (QDockWidget *d : {m_setupDock, m_featDock, m_opsDock, m_ncDock, m_layersDock, m_keysDock}) {
                if (!d) continue;
                d->setFloating(false);
                addDockWidget(Qt::LeftDockWidgetArea, d);
                d->show();
            }
            tabifyDockWidget(m_setupDock, m_featDock);
            tabifyDockWidget(m_featDock, m_opsDock);
            tabifyDockWidget(m_opsDock, m_ncDock);
            tabifyDockWidget(m_ncDock, m_keysDock);
            tabifyDockWidget(m_keysDock, m_layersDock);
            for (QDockWidget *d : {m_infoDock, m_trackDock}) {
                d->setFloating(false);
                addDockWidget(Qt::BottomDockWidgetArea, d);
                d->show();
            }
            tabifyDockWidget(m_infoDock, m_trackDock);
            m_infoDock->raise();
            resizeDocks({m_setupDock}, {380}, Qt::Horizontal);
            resizeDocks({m_infoDock}, {110}, Qt::Vertical);
            m_setupDock->raise();
            QSettings().setValue(QStringLiteral("ui/bottomPanels"), true);
        });
    });
    return menu;
}

// Katman listesi: sabit katmanlar + modeldeki unsur tipleri + işlemlerdeki takımlar.
// Liste yalnız katman kümesi değişince yeniden kurulur (işaretler korunur).
void MainWindow::refreshLayers() {
    if (!m_layerTree) return;
    struct L {
        QString key, name, parent;
        Cmd icon;
    };
    std::vector<L> want;
    if (!m_mesh.empty()) want.push_back({QStringLiteral("model"), QStringLiteral("Parça: %1").arg(m_mesh.name), {}, Cmd::Part});
    if (modelBounds().valid) want.push_back({QStringLiteral("stock"), QStringLiteral("Kütük"), {}, Cmd::Stock});
    if (!m_drawing.empty()) want.push_back({QStringLiteral("drawing"), QStringLiteral("Geometri: %1").arg(m_drawing.name), {}, Cmd::ImportDxf});
    want.push_back({QStringLiteral("axes"), QStringLiteral("G54 sıfır eksenleri"), {}, Cmd::Origin});
    std::set<int> ftypes;
    for (const Feature &f : m_features) ftypes.insert(int(f.type));
    if (!ftypes.empty()) {
        want.push_back({QStringLiteral("feat"), QStringLiteral("Unsurlar"), {}, Cmd::FindFeatures});
        for (int t : ftypes) want.push_back({QStringLiteral("feat:%1").arg(t), featureLayerName(t), QStringLiteral("feat"), Cmd::FeatMill});
    }
    std::set<int> tools;
    for (const Operation &op : m_ops) tools.insert(op.p.toolNumber);
    if (!tools.empty()) {
        want.push_back({QStringLiteral("paths"), QStringLiteral("Takım yolları"), {}, Cmd::ToolLib});
        for (int n : tools) {
            QString nm = QStringLiteral("T%1").arg(n);
            if (const Tool *t = m_tools.find(n)) nm += QStringLiteral(" · Ø%1 %2").arg(t->diameter, 0, 'g', 4).arg(toolTypeName(t->type));
            want.push_back({QStringLiteral("tool:%1").arg(n), nm, QStringLiteral("paths"), Cmd::ToolLib});
        }
    }
    QStringList keys;
    for (const L &l : want) keys << l.key + QLatin1Char('|') + l.name;
    if (keys == m_layerKeys) return;
    m_layerKeys = keys;
    const QSignalBlocker b(m_layerTree);
    m_layerTree->clear();
    std::map<QString, QTreeWidgetItem *> byKey;
    for (const L &l : want) {
        QTreeWidgetItem *par = l.parent.isEmpty() ? nullptr : byKey[l.parent];
        auto *it = par ? new QTreeWidgetItem(par) : new QTreeWidgetItem(m_layerTree);
        it->setText(0, l.name);
        it->setIcon(0, cmdIcon(l.icon));
        it->setData(0, kRoleLayer, l.key);
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        const bool on = !m_layerOff.count(l.key);
        it->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        it->setText(1, on ? QStringLiteral("Evet") : QStringLiteral("Hayır"));
        byKey[l.key] = it;
    }
    m_layerTree->expandAll();
}

bool MainWindow::layerOn(const QString &key) const { return !m_layerOff.count(key); }

void MainWindow::applyLayers() {
    m_viewer->setMeshVisible(layerOn(QStringLiteral("model")));
    m_viewer->setAxesVisible(layerOn(QStringLiteral("axes")));
    if (m_showStock && m_showStock->isChecked() != layerOn(QStringLiteral("stock"))) m_showStock->setChecked(layerOn(QStringLiteral("stock")));
    refreshOverlay();
}
