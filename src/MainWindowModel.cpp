// Modelleme bölümü ile ana pencerenin bağlantısı: şerit, Parça adımına aktarma
#include "MainWindow.h"
#include "Art.h"
#include "CadImport.h"
#include "ModelWorkspace.h"
#include "Ribbon.h"
#include "Viewer.h"

#include <QAction>
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>

namespace {
constexpr int kPageSetup = 1, kPageModel = 6;
}

bool MainWindow::modelActive() const { return m_modeler && m_centerStack && m_centerStack->currentWidget() == m_modeler; }
Viewer *MainWindow::activeView() const { return modelActive() ? m_modeler->view() : m_viewer; }

void MainWindow::buildModelPage() {
    if (!SolidModel::available()) return;
    RibbonPage *pg = m_ribbon->addModePage(QStringLiteral("Modelleme"), art::line(QStringLiteral("m_modelleme")),
                                           QStringLiteral("Parçayı kendin çiz: serbest çizim, ölçü, katı model. Bitince Parça adımına aktarılır."));
    pg->setTabColumns(1);
    using V = ModelView;
    RibbonGroup *c = pg->addTab(QStringLiteral("Çizim"));
    c->setSmallRows(2);
    const std::vector<std::vector<V::Tool>> sets = {
        {V::Select, V::Construction},
        {V::Line, V::Arc, V::Circle, V::Rect, V::Polygon, V::Slot, V::Spline, V::Text},
        {V::Trim, V::Extend, V::Fillet, V::Chamfer, V::Offset, V::Mirror, V::Pattern, V::Move, V::Project},
        {V::Dim, V::Tangent, V::Concentric, V::Perp, V::Parallel, V::Equal, V::Horizontal, V::Vertical, V::Coincident, V::Midpoint, V::Symmetric, V::Fix}};
    for (size_t i = 0; i < sets.size(); ++i) {
        if (i) c->addSeparator();
        for (V::Tool t : sets[i]) c->addSmall(m_modeler->toolAction(t));
    }
    RibbonGroup *k = pg->addTab(QStringLiteral("Katı"));
    k->setCardWidth(74);
    using W = ModelWorkspace;
    k->addCard(m_modeler->command(W::CSketch));
    k->addSeparator();
    const std::vector<std::vector<W::Command>> cards = {{W::CExtrude, W::CCut, W::CRevolve, W::CSweep, W::CLoft},
                                                        {W::CHole, W::CFillet, W::CChamfer, W::CShell, W::CDraft, W::CRib, W::CWrap},
                                                        {W::CRefPlane, W::CHelix},
                                                        {W::CPattern, W::CMirror, W::CCombine},
                                                        {W::CBlock, W::CCylinder, W::CRemoveFaces, W::CTransform}};
    for (size_t i = 0; i < cards.size(); ++i) {
        if (i) k->addSeparator();
        for (W::Command x : cards[i]) k->addCard(m_modeler->command(x));
    }
    RibbonGroup *z = pg->addTab(QStringLiteral("Kalıp, resim"));
    z->setCardWidth(110);
    if (qEnvironmentVariableIsSet("FURCAM_MODELTAB")) QTimer::singleShot(0, pg, [pg] { pg->setCurrentTab(2); });  // ekran görüntüsü
    z->addCard(m_modeler->checkAction());
    z->addCard(m_modeler->command(W::CMold));
    z->addCard(m_modeler->command(W::CStandard));
    z->addCard(m_modeler->command(W::CElectrode));
    z->addSeparator();
    z->addCard(m_modeler->command(W::CGear));
    z->addSeparator();
    z->addCard(m_modeler->drawingAction());
    pg->addSide(m_modeler->finishAction(), QString(), true);

    connect(m_modeler, &ModelWorkspace::sketchModeChanged, this, [this, pg](bool on) {
        if (on || pg->currentTab() == 0) pg->setCurrentTab(on ? 0 : 1);  // Kalıp sekmesi açıksa orada kalır
    });
    // Modelleme'nin görünüş çubuğu kendi ekranının üstünde: sağdaki genel çubuk o sırada gizlenir
    if (m_aMeasure) m_modeler->addViewAction(m_aMeasure);
    connect(m_centerStack, &QStackedWidget::currentChanged, this, [this] {
        if (auto *vt = findChild<QToolBar *>(QStringLiteral("viewToolbar"))) vt->setVisible(!modelActive());
    });
    connect(m_modeler, &ModelWorkspace::message, this, [this](const QString &t) { statusBar()->showMessage(t, 7000); });
    connect(m_modeler, &ModelWorkspace::changed, this, [this] {
        m_modelerDirty = true;
        updateUndoActions();
    });
    connect(m_modeler, &ModelWorkspace::transferRequested, this, &MainWindow::modelToPart);
    m_modeler->currentPart = [this] {
        // Yalnız gerçek katı (STEP) düzenlenebilir; STL üçgenlerinden olmaz
        const bool step = m_cadSuffix == QLatin1String("step") || m_cadSuffix == QLatin1String("stp");
        return step ? m_cadData : QByteArray();
    };
}

void MainWindow::openModeler(int demo) {
    if (!SolidModel::available()) return;
    m_ribbon->setCurrentPage(kPageModel);
    if (!modelActive()) onRibbonPage(kPageModel);
    if (demo) m_modeler->buildDemo(demo);
    else m_modeler->applyColors();  // açık parça değişmiş olabilir: ağaçtaki seçenekler yenilenir
}

void MainWindow::modelToPart() {
    QString err;
    const QByteArray step = m_modeler->model().stepData(&err);
    QTemporaryDir tmp;
    const QString file = tmp.filePath(QStringLiteral("model.step"));
    QFile f(file);
    Mesh m;
    std::vector<cadimport::CadPoint> pts;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = !step.isEmpty() && f.open(QIODevice::WriteOnly) && f.write(step) == step.size() && (f.close(), cadimport::load(file, m, 0.01, &err, &pts));
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Parçaya aktar"), err.isEmpty() ? QStringLiteral("Model aktarılamadı.") : err);
        return;
    }
    const bool same = !m_modelerName.isEmpty() && m_mesh.name == m_modelerName;
    int ops = int(m_ops.size());
    for (const MillSetup &x : m_setups) ops += int(x.ops.size());
    const bool more = m_setups.size() > 1;
    if (!same && ops && !m_quiet &&
        QMessageBox::question(this, QStringLiteral("Parçaya aktar"),
                              QStringLiteral("Parça adımında başka bir parça ve %1 işlem var. Yerine bu model gelsin mi? ").arg(ops) +
                                  (more ? QStringLiteral("Yalnız açık bağlamanın işlemleri kalır, öbür bağlamalar silinir.") : QStringLiteral("İşlemler kalır, yeniden hesaplanmaları gerekir.")),
                              QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
        return;
    m_modelerName = QStringLiteral("Model.step");
    m.name = m_modelerName;
    if (same) {  // çizimin yeni hali: unsurlar yeniden eşlenir, bekleyen bağlamalar da yeni modeli kendi konumunda alır
        if (applyRevision(std::move(m), std::move(pts), step, QStringLiteral("step"), ops > 0 && !m_quiet)) m_ribbon->setCurrentPage(kPageSetup);
        return;
    }
    resetSetups();
    const std::vector<Feature> old = m_features;
    remapFaces(m_mesh, m, m_ops);
    m_mesh = std::move(m);
    m_cadSnaps = std::move(pts);
    m_cadData = step;
    m_cadSuffix = QStringLiteral("step");
    simClose();
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    recomputeFeatures();
    const auto links = revise::match(old, m_features);
    for (Operation &o : m_ops)
        if (!o.p.featAtA) o.p.features = revise::remap(o.p.features, links);
    m_stock.manual = false;
    m_stock.useCustom = false;
    m_rotCenterSet = false;
    m_ribbon->setCurrentPage(kPageSetup);
    onStockChanged();
    m_viewer->setView(Viewer::View::Iso);
    updateWindowTitle();
    statusBar()->showMessage(m_ops.empty() ? QStringLiteral("Model Parça adımına geçti: %1 unsur bulundu.").arg(m_features.size())
                                           : QStringLiteral("Model Parça adımına geçti: %1 unsur bulundu. %2 işlem yeniden hesaplanmalı.").arg(m_features.size()).arg(m_ops.size()),
                             9000);
}
