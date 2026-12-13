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
#include <QPushButton>
#include <QLabel>
#include <QFormLayout>
#include <QPainter>
#include <QTabWidget>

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
        g->addLarge(act(cmdIcon(Cmd::FindFeatures), QStringLiteral("Unsur Bul"),
                        QStringLiteral("Parçanın işlenebilecek yerlerini unsur olarak bul: torna profili, ön / arka yüzey, kanal, diş, iç çap, eksen deliği, C ekseni delikleri"),
                        [this] { m_lathe->findFeatures(true); }),
                    QStringLiteral("Unsur\nBul"));
        g->addLarge(act(cmdIcon(Cmd::ViewIso), QStringLiteral("3D Görünüm"), QStringLiteral("2D kesit ile 3D gölgeli görünüm arasında geç"),
                        [this] { m_lathe->set3D(!m_lathe->is3D()); }),
                    QStringLiteral("2D /\n3D"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Ayar"));
        g->addLarge(act(cmdIcon(Cmd::StockSetup), QStringLiteral("Kütük"), QStringLiteral("Çubuk çapı, boyu, alın payı, bağlama boyu"),
                        [this] { m_lathe->showTab(0); }),
                    QStringLiteral("Kütük\n"));
        g->addLarge(act(cmdIcon(Cmd::ToolLib), QStringLiteral("Takım Deposu"), QStringLiteral("Torna takım deposu: ISO standart tutucu ve uçlar. Seçtiğiniz takım Takım No / Ofset ile tarete eklenir"),
                        [this] { m_lathe->addFromLibrary(); }),
                    QStringLiteral("Takım\nDeposu"));
        g->addLarge(act(cmdIcon(Cmd::FeatTurn), QStringLiteral("Taret"), QStringLiteral("Taretteki torna takımları"),
                        [this] { m_lathe->editTools(); }),
                    QStringLiteral("Taret /\nTakımlar"));
        g->addLarge(act(cmdIcon(Cmd::Machine), QStringLiteral("Tezgah"), QStringLiteral("SMEC SL2500BM / Fanuc 0i-TF Plus post ayarları"),
                        [this] { m_lathe->postSettingsDialog(); }),
                    QStringLiteral("Tezgah\nAyarı"));
    }
    {
        RibbonGroup *g = pg->addGroup(QStringLiteral("Torna Operasyonları"));
        auto full = [](QToolButton *b) { b->setMinimumWidth(b->sizeHint().width()); };
        full(g->addSmall(opAct(OpKind::RoughOD, QStringLiteral("Kaba Tornalama"))));
        full(g->addSmall(opAct(OpKind::FinishOD, QStringLiteral("Finish Tornalama"))));
        full(g->addSmall(opAct(OpKind::Part, QStringLiteral("Kesme"))));
        full(g->addSmall(opAct(OpKind::GrooveOD, QStringLiteral("Kaba Kanal"))));
        full(g->addSmall(opAct(OpKind::FinishGroove, QStringLiteral("Finish Kanal"))));
        // Torna Çevrimi: tüm çevrimler (EdgeCAM menüsü)
        auto *menu = new QMenu(this);
        auto na = [this, menu](const QIcon &icon, const QString &text, const QString &why) {
            QAction *a = menu->addAction(icon, text);
            a->setEnabled(false);
            a->setToolTip(why);
            a->setStatusTip(text + QStringLiteral(": ") + why);
            return a;
        };
        menu->setToolTipsVisible(true);
        menu->addAction(opAct(OpKind::Drill, QStringLiteral("Delik")));
        menu->addSeparator();
        menu->addAction(opAct(OpKind::StraightTurn, QStringLiteral("Düz Tornalama")));
        menu->addAction(opAct(OpKind::RoughOD, QStringLiteral("Kaba Tornalama")));
        menu->addAction(opAct(OpKind::WaveTurn, QStringLiteral("Dalgaformu Tornalama")));
        menu->addAction(opAct(OpKind::RoughProfile, QStringLiteral("Kaba Profil")));
        na(latheCycleIcon(0, 32), QStringLiteral("B Eksen Kontür"), QStringLiteral("SL2500BM'de B ekseni yok"));
        menu->addAction(opAct(OpKind::Part, QStringLiteral("Kesme")));
        menu->addAction(opAct(OpKind::ThreadProfile, QStringLiteral("Diş Profili")));
        menu->addAction(opAct(OpKind::FinishOD, QStringLiteral("Finish Tornalama")));
        menu->addAction(opAct(OpKind::ThreadOD, QStringLiteral("Diş")));
        menu->addSeparator();
        menu->addAction(opAct(OpKind::GrooveOD, QStringLiteral("Kaba Kanal")));
        menu->addAction(opAct(OpKind::FinishGroove, QStringLiteral("Finish Kanal")));
        menu->addAction(opAct(OpKind::FaceGrooveRough, QStringLiteral("Yan Kaba Kanal")));
        menu->addAction(opAct(OpKind::FaceGrooveFinish, QStringLiteral("Yan Finish Kanal")));
        menu->addSeparator();
        const QString twin = QStringLiteral("SL2500BM tek taretli: ikinci taret / karşı iş mili gerekir");
        na(latheCycleIcon(1, 32), QStringLiteral("Dengeli Kaba Tornalama"), twin);
        na(latheCycleIcon(2, 32), QStringLiteral("Dengeli Düz Tornalama"), twin);
        na(latheCycleIcon(3, 32), QStringLiteral("Aynalı Kaba Tornalama"), twin);
        na(latheCycleIcon(4, 32), QStringLiteral("Aynalı Düz Tornalama"), twin);
        auto *cyc = new QAction(latheOpIcon(OpKind::FinishOD, 32), QStringLiteral("Torna Çevrimi"), this);
        cyc->setToolTip(QStringLiteral("Tüm torna çevrimleri"));
        full(g->addSmall(cyc, menu));
        full(g->addSmall(opAct(OpKind::Face, QStringLiteral("Alın Tornalama"))));
        full(g->addSmall(opAct(OpKind::StraightTurn, QStringLiteral("Düz Tornalama"))));
        full(g->addSmall(opAct(OpKind::ThreadOD, QStringLiteral("Diş (G76)"))));
        m_latheCycleMenu = menu;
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
    // FURCAM_LATHE_FEATURES=<seçili unsur sırası>: unsurları bul; FURCAM_LATHE_3D=1: 3D görünüm
    if (qEnvironmentVariableIsSet("FURCAM_LATHE_FEATURES")) {
        m_lathe->findFeatures(false);
        m_lathe->selectFeature(qEnvironmentVariableIntValue("FURCAM_LATHE_FEATURES"));
        if (tab != 3) m_lathe->showTab(tab);
    }
    if (qEnvironmentVariableIntValue("FURCAM_LATHE_3D") == 1) m_lathe->set3D(true);
    // Ekran görüntüsü: FURCAM_LATHE_DLG=op:<sıra>:<dosya> veya tool:<sıra>:<dosya>
    const QStringList dlg = qEnvironmentVariable("FURCAM_LATHE_DLG").split(':');
    if (dlg.size() >= 3) {
        const int i = dlg[1].toInt();
        const QString file = dlg[0] == QLatin1String("newop") && dlg.size() >= 4 ? dlg.mid(3).join(':') : dlg.mid(2).join(':');
        QDialog *d = nullptr;
        static lathe::Operation op;
        static lathe::Tool tl;
        static lathe::LatheFeatureOptions fo;
        if (dlg[0] == QLatin1String("store")) {
            d = new LatheToolStoreDialog(this, true);
        } else if (dlg[0] == QLatin1String("features")) {
            auto *fd = new LatheFeatureDialog(fo, this);
            if (i == 1) {
                qputenv("FURCAM_SHOT_DIALOG", file.toLocal8Bit());
                fd->showTornaOptions();
                QApplication::quit();
                return;
            }
            d = fd;
        } else if (dlg[0] == QLatin1String("menu")) {
            m_latheCycleMenu->popup(mapToGlobal(QPoint(400, 120)));
            QTimer::singleShot(1200, this, [this, file] {
                QPixmap shot = grab();
                QPainter pp(&shot);
                const QPoint at = mapFromGlobal(m_latheCycleMenu->pos());
                pp.drawPixmap(at, m_latheCycleMenu->grab());
                pp.end();
                shot.save(file);
                QApplication::quit();
            });
            return;
        } else if (dlg[0] == QLatin1String("newop")) {
            op = lathe::makeOperation(lathe::OpKind(i), m_lathe->job());
            lathe::compute(op, m_lathe->job(), int(m_lathe->job().ops.size()));
            d = new LatheOpDialog(op, m_lathe->job(), this);
            const int tab = dlg.size() >= 4 ? dlg[2].toInt() : 0;
            if (dlg.size() >= 4) {
                if (auto *tw = d->findChild<QTabWidget *>()) tw->setCurrentIndex(tab);
            }
        } else if (dlg[0] == QLatin1String("op") && i < int(m_lathe->job().ops.size())) {
            op = m_lathe->job().ops[i];
            d = new LatheOpDialog(op, m_lathe->job(), this);
        } else if (i < int(m_lathe->job().tools.size())) {
            tl = m_lathe->job().tools[i];
            d = new LatheToolDialog(tl, this, &m_lathe->job().tools);
        }
        if (d) {
            d->show();
            // FURCAM_LATHE_SUB=<düğme metni>: işlem penceresindeki alt pencereyi (ör. Kesim Stratejileri) açıp onu kaydet
            const QString sub = qEnvironmentVariable("FURCAM_LATHE_SUB");
            if (!sub.isEmpty()) {
                QTimer::singleShot(800, this, [d, file, sub] {
                    QTimer::singleShot(900, [file] {
                        if (QWidget *m = QApplication::activeModalWidget()) m->grab().save(file);
                        QApplication::quit();
                    });
                    // satır etiketi sub olan Düzenle... düğmesi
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
    }
}
