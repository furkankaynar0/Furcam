// Torna modu: TORNA şerit sekmesi ve ana pencere bağlantısı
#include "LatheDialogs.h"
#include "LatheWorkspace.h"
#include "MainWindow.h"
#include "Ribbon.h"
#include "RibbonIcons.h"

#include <QAction>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QToolButton>
#include <QToolBar>
#include <QTimer>
#include <QApplication>
#include <QDialog>

using lathe::OpKind;

void MainWindow::buildLatheRibbon() {
    RibbonPage *pg = m_ribbon->addPage(QStringLiteral("TORNA"));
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
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Parça"));
        g->addLarge(act(cmdIcon(Cmd::Open), QStringLiteral("Model Aç"), QStringLiteral("STEP / IGES / STL parça aç ve dönme profilini çıkar"), [this] {
                        const QString dir = QSettings().value(QStringLiteral("lathe/modelDir")).toString();
                        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Torna parçası aç"), dir,
                                                                          QStringLiteral("Modeller (*.step *.stp *.STEP *.STP *.igs *.iges *.IGS *.IGES *.stl *.STL)"));
                        if (path.isEmpty()) return;
                        QSettings().setValue(QStringLiteral("lathe/modelDir"), QFileInfo(path).absolutePath());
                        if (openModel(path)) latheUseModel();
                        m_ribbon->setCurrentPage(5);
                    }),
                    QStringLiteral("Model\nAç"));
        g->addLarge(act(cmdIcon(Cmd::ImportDxf), QStringLiteral("DXF / DWG Aç"), QStringLiteral("2D çizimden (yarım profil veya tam kesit) torna profili"), [this] {
                        const QString dir = QSettings().value(QStringLiteral("lathe/dxfDir")).toString();
                        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Torna çizimi aç"), dir,
                                                                          QStringLiteral("Çizimler (*.dxf *.DXF *.dwg *.DWG)"));
                        if (path.isEmpty()) return;
                        QSettings().setValue(QStringLiteral("lathe/dxfDir"), QFileInfo(path).absolutePath());
                        m_lathe->openDrawing(path);
                    }),
                    QStringLiteral("Çizim\nAç"));
        g->addLarge(act(cmdIcon(Cmd::Part), QStringLiteral("Açık Modelden"), QStringLiteral("Freze tarafında açık olan modelden profil çıkar"),
                        [this] { latheUseModel(); }),
                    QStringLiteral("Açık\nModel"));
        g->addLarge(act(cmdIcon(Cmd::TestPart), QStringLiteral("Örnek Mil"), QStringLiteral("Deneme için kademeli, delikli, dişli örnek mil"),
                        [this] { m_lathe->loadTestPart(); }),
                    QStringLiteral("Örnek\nMil"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Ayar"));
        g->addLarge(act(cmdIcon(Cmd::StockSetup), QStringLiteral("Kütük"), QStringLiteral("Çubuk çapı, boyu, alın payı, bağlama boyu"),
                        [this] { m_lathe->showTab(0); }),
                    QStringLiteral("Kütük\n"));
        g->addLarge(act(cmdIcon(Cmd::ToolLib), QStringLiteral("Taret"), QStringLiteral("Torna takımları: kesici uç, tutucu, istasyon"),
                        [this] { m_lathe->editTools(); }),
                    QStringLiteral("Taret /\nTakımlar"));
        g->addLarge(act(cmdIcon(Cmd::Machine), QStringLiteral("Tezgah"), QStringLiteral("SMEC SL2500BM / Fanuc 0i-TF Plus post ayarları"),
                        [this] { m_lathe->postSettingsDialog(); }),
                    QStringLiteral("Tezgah\nAyarı"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Dış İşleme"));
        g->addLarge(opAct(OpKind::Face, QStringLiteral("Alın")), QStringLiteral("Alın\n"));
        g->addLarge(opAct(OpKind::RoughOD, QStringLiteral("Dış Kaba")), QStringLiteral("Dış\nKaba"));
        g->addLarge(opAct(OpKind::FinishOD, QStringLiteral("Dış Bitirme")), QStringLiteral("Dış\nBitirme"));
        g->addLarge(opAct(OpKind::GrooveOD, QStringLiteral("Kanal")), QStringLiteral("Kanal\n"));
        g->addLarge(opAct(OpKind::ThreadOD, QStringLiteral("Diş")), QStringLiteral("Diş\n(G76)"));
        g->addLarge(opAct(OpKind::Part, QStringLiteral("Kesme")), QStringLiteral("Kesme\n"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("İç İşleme / Delik"));
        g->addSmall(opAct(OpKind::CenterDrill, QStringLiteral("Punta")));
        g->addSmall(opAct(OpKind::Drill, QStringLiteral("Delme (G74)")));
        g->addSmall(opAct(OpKind::RoughID, QStringLiteral("İç Kaba")));
        g->addSmall(opAct(OpKind::FinishID, QStringLiteral("İç Bitirme")));
        g->addSmall(opAct(OpKind::GrooveID, QStringLiteral("İç Kanal")));
        g->addSmall(opAct(OpKind::ThreadID, QStringLiteral("İç Diş")));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("C Ekseni"));
        g->addLarge(opAct(OpKind::CDrillAxial, QStringLiteral("Eksenel Delik")), QStringLiteral("Alından\nDelik"));
        g->addLarge(opAct(OpKind::CDrillRadial, QStringLiteral("Radyal Delik")), QStringLiteral("Yandan\nDelik"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Sonuç"));
        g->addLarge(act(cmdIcon(Cmd::Recompute), QStringLiteral("Hesapla"), QStringLiteral("Tüm torna işlemlerini yeniden hesapla"),
                        [this] { m_lathe->computeAll(); }),
                    QStringLiteral("Tümünü\nHesapla"));
        g->addLarge(act(cmdIcon(Cmd::Simulate), QStringLiteral("Simüle Et"), QStringLiteral("Talaş kaldırma simülasyonu (çarpışma ve parçaya dalma kontrolü)"),
                        [this] { m_lathe->startSimulation(); }),
                    QStringLiteral("Simüle\nEt"));
        g->addLarge(act(cmdIcon(Cmd::SaveGcode), QStringLiteral("NC Kod"), QStringLiteral("Fanuc 0i-TF Plus NC kodunu oluştur"),
                        [this] { m_lathe->generateNc(); }),
                    QStringLiteral("NC Kod\nOluştur"));
        g->addLarge(act(cmdIcon(Cmd::SaveStl), QStringLiteral("NC Kaydet"), QStringLiteral("Torna NC kodunu dosyaya kaydet"),
                        [this] { m_lathe->saveNc(); }),
                    QStringLiteral("NC Kodu\nKaydet"));
    }
}

void MainWindow::latheUseModel() {
    if (m_mesh.empty()) {
        statusBar()->showMessage(QStringLiteral("Açık model yok: önce STEP / STL model açın"), 6000);
        return;
    }
    Mesh m = m_mesh;
    if (m.name.isEmpty()) m.name = QFileInfo(m_projectPath).fileName();
    m_lathe->useModel(m);
}

void MainWindow::setLatheMode(bool on) {
    if (on == m_latheMode) return;
    m_latheMode = on;
    if (on) {
        m_latheHidden.clear();
        for (QDockWidget *d : findChildren<QDockWidget *>())
            if (d->isVisible()) {
                m_latheHidden.push_back(d);
                d->hide();
            }
        for (QToolBar *t : findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly))
            if (t->isVisible()) {
                m_latheHiddenBars.push_back(t);
                t->hide();
            }
        m_centralStack->setCurrentWidget(m_lathe);
        statusBar()->showMessage(QStringLiteral("TORNA modu: SMEC SL2500BM / Fanuc 0i-TF Plus"), 5000);
    } else {
        m_centralStack->setCurrentIndex(0);
        for (QDockWidget *d : m_latheHidden) d->show();
        for (QToolBar *t : m_latheHiddenBars) t->show();
        m_latheHiddenBars.clear();
        m_latheHidden.clear();
    }
}

void MainWindow::latheDemo(double simFraction, int tab) {
    m_ribbon->setCurrentPage(5);
    m_lathe->demo(simFraction);
    m_lathe->showTab(tab);
    // Ekran görüntüsü: FURCAM_LATHE_DLG=op:<sıra>:<dosya> veya tool:<sıra>:<dosya>
    const QStringList dlg = qEnvironmentVariable("FURCAM_LATHE_DLG").split(':');
    if (dlg.size() >= 3) {
        const int i = dlg[1].toInt();
        const QString file = dlg.mid(2).join(':');
        QDialog *d = nullptr;
        static lathe::Operation op;
        static lathe::Tool tl;
        if (dlg[0] == QLatin1String("op") && i < int(m_lathe->job().ops.size())) {
            op = m_lathe->job().ops[i];
            d = new LatheOpDialog(op, m_lathe->job(), this);
        } else if (i < int(m_lathe->job().tools.size())) {
            tl = m_lathe->job().tools[i];
            d = new LatheToolDialog(tl, this);
        }
        if (d) {
            d->show();
            QTimer::singleShot(1200, this, [d, file] {
                d->grab().save(file);
                QApplication::quit();
            });
        }
    }
}
