// Bağlamalar: mengene ölçüleri ve parçayı çevirip aynı projede ikinci yüzü işleme (G54, G55 ...).
// Etkin bağlamanın verileri MainWindow üyelerinde durur; geçişte beklemedekilerle yer değiştirir.
#include "MainWindow.h"
#include "Art.h"
#include "DialogCheck.h"
#include "FixtureDialog.h"
#include "ProjectIO.h"
#include "Theme.h"
#include "Viewer.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QPlainTextEdit>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

void MainWindow::swapSetupData(int i) {
    if (i == m_setup || i < 0 || i >= int(m_setups.size())) return;
    auto exchange = [this](MillSetup &s) {
        std::swap(m_mesh, s.mesh);
        std::swap(m_drawing, s.drawing);
        std::swap(m_stock, s.stock);
        std::swap(m_ops, s.ops);
        std::swap(m_featuresAll, s.featuresAll);
        std::swap(m_features, s.features);
        std::swap(m_featSel, s.featSel);
        std::swap(m_selectedOp, s.selectedOp);
    };
    MillSetup &old = m_setups[size_t(m_setup)];
    exchange(old);
    old.featsReady = true;
    MillSetup &now = m_setups[size_t(i)];
    exchange(now);
    m_setup = i;
    if (!now.featsReady) {
        now.featsReady = true;
        recomputeFeatures();
    }
    // etkin bağlamanın yuvası boş kalır (takım ve işlem taramaları iki kez saymasın)
    now.mesh = Mesh();
    now.drawing = Drawing2D();
    now.ops.clear();
    now.featuresAll.clear();
    now.features.clear();
    now.featSel.clear();
}

void MainWindow::activateSetup(int i) {
    if (i == m_setup || i < 0 || i >= int(m_setups.size())) return;
    if (m_simRunning || m_cancelFlag) return;
    simClose();
    m_showingSim = false;
    swapSetupData(i);
    m_rotCenterSet = false;
    m_pickMode = 0;
    clearUndo();  // geri alma geçmişi bağlamaya özgü
    updateSnaps();
    syncSetupUi();
    m_viewer->setView(Viewer::View::Iso);
    if (m_ncView && !m_ncView->toPlainText().isEmpty()) onGcodePreview();
    statusBar()->showMessage(QStringLiteral("%1 (G%2): %3 işlem").arg(m_setups[size_t(i)].name).arg(m_setups[size_t(i)].wcs).arg(m_ops.size()), 5000);
}

void MainWindow::resetSetups() {
    m_setups.assign(1, MillSetup());
    m_setup = 0;
    refreshSetupBar();
}

QByteArray MainWindow::setupsFingerprint() const {
    QCryptographicHash h(QCryptographicHash::Md5);
    for (int i = 0; i < int(m_setups.size()); ++i) {
        const MillSetup &s = m_setups[size_t(i)];
        h.addData(s.name.toUtf8());
        h.addData(QByteArray::number(s.wcs));
        h.addData(QJsonDocument(s.fixture.toJson()).toJson(QJsonDocument::Compact));
        if (i == m_setup) continue;
        h.addData(projectFingerprint(s.mesh, s.drawing, s.stock, m_machine, m_featOpts, 0, 0, ToolLibrary(), s.ops));
    }
    return h.result();
}

void MainWindow::addSetup(int axis, double degrees, int wcs, bool topDone, bool sidesDone) {
    const Bounds mb = modelBounds();
    if (!mb.valid) return;
    simClose();
    m_showingSim = false;
    MillSetup s;
    s.name = QStringLiteral("Bağlama %1").arg(m_setups.size() + 1);
    s.wcs = wcs;
    s.fixture = m_setups[size_t(m_setup)].fixture;
    const QVector3D c = mb.center();
    QVector3D ax(0, 0, 0);
    ax[axis] = 1;
    QMatrix4x4 m;
    m.translate(c);
    m.rotate(float(degrees), ax);
    m.translate(-c);
    s.mesh = m_mesh;
    if (!s.mesh.empty()) s.mesh.transform(m);
    const bool flip = std::abs(std::abs(degrees) - 180) < 1e-6;
    if (m_mesh.empty() && flip) {  // yalnız çizim: aynalanır
        s.drawing = m_drawing;
        auto map = [&](QPointF &p) {
            const QVector3D q = m.map(QVector3D(float(p.x()), float(p.y()), 0));
            p = QPointF(q.x(), q.y());
        };
        for (auto &pl : s.drawing.items) {
            for (auto &p : pl.pts) map(p);
            map(pl.center);
        }
    }
    // Kütük: işlenen yüzlerin payı kalmaz
    Stock from = m_stock;
    Bounds sb = m_stock.box(mb);
    if (topDone) sb.max.setZ(mb.max.z());
    if (sidesDone) {
        sb.min.setX(mb.min.x()); sb.min.setY(mb.min.y());
        sb.max.setX(mb.max.x()); sb.max.setY(mb.max.y());
    }
    s.stock = Stock();
    s.stock.useGrid = true;
    s.stock.gridX = from.useGrid ? from.gridX : 1;
    s.stock.gridY = from.useGrid ? from.gridY : 1;
    s.stock.gridZ = 2;
    s.stock.refPart = from.refPart;
    if (flip && !from.manual) {
        s.stock.offsetXY = sidesDone ? 0 : from.offsetXY;
        s.stock.offsetTop = from.offsetBottom;
        s.stock.offsetBottom = topDone ? 0 : from.offsetTop;
        s.stock.shape = from.shape;
        s.stock.diameter = from.diameter;
        s.stock.innerDiameter = from.innerDiameter;
    } else {
        Bounds r;
        for (int i = 0; i < 8; ++i)
            r.expand(m.map(QVector3D((i & 1) ? sb.max.x() : sb.min.x(), (i & 2) ? sb.max.y() : sb.min.y(), (i & 4) ? sb.max.z() : sb.min.z())));
        s.stock.manual = true;
        s.stock.manualBox = r;
    }
    m_setups.push_back(std::move(s));
    activateSetup(int(m_setups.size()) - 1);
}

void MainWindow::removeSetup(int i) {
    if (m_setups.size() < 2 || i < 0 || i >= int(m_setups.size())) return;
    if (i == m_setup) activateSetup(i > 0 ? i - 1 : 1);
    if (i == m_setup) return;  // hesap sürüyor
    m_setups.erase(m_setups.begin() + i);
    if (m_setup > i) --m_setup;
    clearUndo();
    refreshSetupBar();
    if (m_ncView && !m_ncView->toPlainText().isEmpty()) onGcodePreview();
}

void MainWindow::refreshSetupBar() {
    if (!m_setupBar) return;
    if (!m_setupTabs) {
        auto *h = new QHBoxLayout(m_setupBar);
        h->setContentsMargins(10, 5, 10, 5);
        h->setSpacing(8);
        m_setupTabs = new QTabBar;
        m_setupTabs->setExpanding(false);
        m_setupTabs->setDrawBase(false);
        m_setupTabs->setContextMenuPolicy(Qt::CustomContextMenu);
        m_setupTabs->setToolTip(QStringLiteral("Bağlamalar. Sağ tık: ad, iş sıfırı, sil"));
        h->addWidget(m_setupTabs);
        auto *add = new QToolButton;
        add->setIcon(art::line(QStringLiteral("plus")));
        add->setToolTip(QStringLiteral("Parçayı çevirip yeni bağlama ekle"));
        add->setAutoRaise(true);
        h->addWidget(add);
        h->addStretch();
        m_setupInfo = new QLabel;
        h->addWidget(m_setupInfo);
        connect(add, &QToolButton::clicked, this, [this] { newSetupDialog(); });
        connect(m_setupTabs, &QTabBar::currentChanged, this, [this](int i) {
            activateSetup(i);
            if (m_setup != i) refreshSetupBar();  // hesap sürerken geçilmez
        });
        connect(m_setupTabs, &QTabBar::customContextMenuRequested, this, [this](const QPoint &p) {
            if (const int i = m_setupTabs->tabAt(p); i >= 0) setupMenu(i, m_setupTabs->mapToGlobal(p));
        });
    }
    const QSignalBlocker b(m_setupTabs);
    while (m_setupTabs->count() > int(m_setups.size())) m_setupTabs->removeTab(m_setupTabs->count() - 1);
    while (m_setupTabs->count() < int(m_setups.size())) m_setupTabs->addTab(QString());
    for (int i = 0; i < int(m_setups.size()); ++i) m_setupTabs->setTabText(i, QStringLiteral("%1 · G%2").arg(m_setups[size_t(i)].name).arg(m_setups[size_t(i)].wcs));
    m_setupTabs->setCurrentIndex(m_setup);
    m_setupInfo->setText(m_postAllSetups ? QStringLiteral("NC: hepsi tek programda, arada M00") : QStringLiteral("NC: yalnız seçili bağlama"));
    m_setupBar->setVisible(m_setups.size() > 1);
}

void MainWindow::setupMenu(int i, const QPoint &pos) {
    QMenu m;
    m.addAction(QStringLiteral("Adını değiştir…"), this, [this, i] {
        bool ok = false;
        const QString n = QInputDialog::getText(this, QStringLiteral("Bağlama adı"), QStringLiteral("Ad:"), QLineEdit::Normal, m_setups[size_t(i)].name, &ok).trimmed();
        if (!ok || n.isEmpty()) return;
        m_setups[size_t(i)].name = n;
        refreshSetupBar();
    });
    QMenu *w = m.addMenu(QStringLiteral("İş sıfırı"));
    for (int g = 54; g <= 59; ++g) {
        QAction *a = w->addAction(QStringLiteral("G%1").arg(g), this, [this, i, g] {
            m_setups[size_t(i)].wcs = g;
            refreshSetupBar();
            refreshTree();
            if (m_ncView && !m_ncView->toPlainText().isEmpty()) onGcodePreview();
        });
        a->setCheckable(true);
        a->setChecked(m_setups[size_t(i)].wcs == g);
    }
    m.addSeparator();
    QAction *d = m.addAction(QStringLiteral("Sil"), this, [this, i] {
        const size_t n = i == m_setup ? m_ops.size() : m_setups[size_t(i)].ops.size();
        if (n > 0 && QMessageBox::question(this, QStringLiteral("Bağlamayı sil"),
                                           QStringLiteral("%1 ve içindeki %2 işlem silinsin mi? Bu geri alınamaz.").arg(m_setups[size_t(i)].name).arg(n)) != QMessageBox::Yes)
            return;
        removeSetup(i);
    });
    d->setEnabled(m_setups.size() > 1);
    m.exec(pos);
}

void MainWindow::newSetupDialog() {
    if (!modelBounds().valid) {
        QMessageBox::information(this, QStringLiteral("Parçayı çevir"), QStringLiteral("Önce bir model ya da çizim açın."));
        return;
    }
    if (m_setups.size() >= 6) {
        QMessageBox::information(this, QStringLiteral("Parçayı çevir"), QStringLiteral("En çok 6 bağlama eklenebilir (G54 - G59)."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Parçayı Çevir: Yeni Bağlama"));
    dlg.setWindowIcon(art::line(QStringLiteral("rotate-3d")));
    auto *lay = new QVBoxLayout(&dlg);
    auto *info = new QLabel(QStringLiteral("Parça çevrilir, alt yüz üste gelir ve kendi iş sıfırıyla işlenir. İlk bağlamanın işlemleri olduğu gibi kalır."));
    info->setWordWrap(true);
    lay->addWidget(info);
    auto *f = new QFormLayout;
    lay->addLayout(f);
    struct Turn { int axis; double deg; };
    static const Turn turns[] = {{0, 180}, {1, 180}, {0, 90}, {0, -90}, {1, 90}, {1, -90}};
    auto *how = new QComboBox;
    how->addItem(QStringLiteral("Alt yüz üste (X etrafında 180°)"));
    how->addItem(QStringLiteral("Alt yüz üste (Y etrafında 180°)"));
    if (!m_mesh.empty()) {
        how->addItem(QStringLiteral("Arka yüz üste (X etrafında 90°)"));
        how->addItem(QStringLiteral("Ön yüz üste (X etrafında -90°)"));
        how->addItem(QStringLiteral("Sol yüz üste (Y etrafında 90°)"));
        how->addItem(QStringLiteral("Sağ yüz üste (Y etrafında -90°)"));
    }
    f->addRow(QStringLiteral("Çevirme"), how);
    auto *wcs = new QComboBox;
    int next = 54;
    for (int g = 54; g <= 59; ++g) wcs->addItem(QStringLiteral("G%1").arg(g));
    for (const MillSetup &s : m_setups) next = std::max(next, s.wcs + 1);
    wcs->setCurrentIndex(std::min(next, 59) - 54);
    f->addRow(QStringLiteral("İş sıfırı"), wcs);
    auto *top = new QCheckBox(QStringLiteral("Üst yüz bu bağlamada işleniyor (o tarafta pay kalmaz)"));
    top->setChecked(!m_ops.empty());
    auto *sides = new QCheckBox(QStringLiteral("Çevresi bu bağlamada işleniyor (yanlarda pay kalmaz)"));
    f->addRow(QString(), top);
    f->addRow(QString(), sides);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    if (m_quiet) {  // sınama
        dlg.show();
        for (int k = 0; k < 5; ++k) QCoreApplication::processEvents();
        dialogcheck::shoot(&dlg, QStringLiteral("parcayi-cevir"));
        for (const QString &b : dialogcheck::clipped(&dlg)) fprintf(stderr, "SELFTEST kesik: %s\n", qPrintable(b));
        return;
    }
    if (dlg.exec() != QDialog::Accepted) return;
    const Turn t = turns[how->currentIndex()];
    addSetup(t.axis, t.deg, 54 + wcs->currentIndex(), top->isChecked(), sides->isChecked());
}

void MainWindow::fixtureDialog() {
    const Bounds mb = modelBounds();
    FixtureDialog dlg(m_setups[size_t(m_setup)].fixture, mb.valid ? m_stock.box(mb) : Bounds(), this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_setups[size_t(m_setup)].fixture = dlg.fixture();
    simClose();  // çizim yeni ölçülerle kurulur
    onShowModel();
    updateInfo();
}

void MainWindow::setupDemo() {
    addSetup(0, 180, 55, true, false);
    Operation o;
    o.type = OpType::Facing;
    o.name = QStringLiteral("Alt yüz temizleme");
    const MachiningContext ctx = context();
    o.p = defaultParams(o.type, ctx);
    o.p.toolNumber = m_tools.tools.empty() ? 1 : m_tools.tools.front().number;
    computeOp(o);
    m_ops.push_back(o);
    refreshTree();
    refreshOverlay();
    updateInfo();
    refreshSetupBar();
}
