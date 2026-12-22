// Şeritli üst menü (DOSYA, AYAR, UNSURLAR, İŞLEME, NC KOD) ve soldaki paneller:
// Ayar, Unsurlar (araç çubuklu unsur ağacı), İşlem (takım > strateji ağacı), NC Kod (önizleme).
#include "Checks.h"
#include "MainWindow.h"
#include "ToolLibraryDialog.h"
#include "CadImport.h"
#include <QPainter>
#include <QSettings>
#include "PhotoReliefDialog.h"
#include "Pictograms.h"
#include "Ribbon.h"
#include "RibbonIcons.h"
#include "TestParts.h"
#include "Theme.h"
#include "ToolPictures.h"
#include "Viewer.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QSyntaxHighlighter>
#include <QTextBrowser>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

namespace {
constexpr int kRoleOp = Qt::UserRole + 1;    // İşlem indeksi (MainWindow.cpp ile aynı)
constexpr int kRoleFeat = Qt::UserRole + 2;  // Unsur indeksi
constexpr int kRoleTool = Qt::UserRole + 3;  // Takım değiştir düğümü: T numarası

enum Page { PageFile, PageSetup, PageFeatures, PageMachining, Page4Axis, PageNc };

Pic opPic(OpType t) {
    switch (t) {
    case OpType::Facing: return Pic::Facing;
    case OpType::Contour2D: return Pic::Contour;
    case OpType::Pocket2D: return Pic::Pocket;
    case OpType::Drilling: return Pic::Drill;
    case OpType::ZLevelRough: return Pic::ZRough;
    case OpType::ParallelFinish: return Pic::Parallel;
    case OpType::ZConstFinish: return Pic::ZConst;
    case OpType::RestRough: return Pic::RestRough;
    case OpType::Chamfer2D: return Pic::Chamfer;
    case OpType::AdaptiveRough: return Pic::Adaptive;
    case OpType::TrochoidalSlot: return Pic::Slot;
    case OpType::Slot: return Pic::Slot;
    case OpType::FloorFinish: return Pic::Floor;
    case OpType::CornerClean: return Pic::Corner;
    case OpType::SpringPass: return Pic::Spring;
    case OpType::Scallop: return Pic::Scallop;
    case OpType::PlungeRough: return Pic::PlungeRough;
    case OpType::ThreadMill: return Pic::Thread;
    case OpType::GunDrill: return Pic::GunDrill;
    case OpType::Engrave: return Pic::Engrave;
    case OpType::TextEngrave: return Pic::Text;
    case OpType::ProjectCurve: return Pic::ProjCurve;
    case OpType::ProjectBoundary: return Pic::ProjBoundary;
    case OpType::ProjectFlow: return Pic::ProjFlow;
    case OpType::ProjectCircular: return Pic::ProjCircular;
    case OpType::SurfaceForm: return Pic::IsoLines;
    case OpType::RotaryRough: return Pic::RotRough;
    case OpType::RotaryFinish: return Pic::RotFinish;
    }
    return Pic::Contour;
}

Cmd featureIcon(Feature::Type t) {
    switch (t) {
    case Feature::Hole: return Cmd::FeatHole;
    case Feature::Pocket: return Cmd::FeatMill;
    case Feature::Cavity: return Cmd::FeatSurface;
    case Feature::Flat: return Cmd::FeatFlat;
    case Feature::Island: return Cmd::FeatMixed;
    case Feature::OpenPocket:
    case Feature::OuterContour: return Cmd::FeatOpen;
    }
    return Cmd::FeatMill;
}

QString toolLabel(const ToolLibrary &lib, int number) {
    for (const Tool &t : lib.tools)
        if (t.number == number)
            return QStringLiteral("T%1  Ø%2 %3%4")
                .arg(t.number)
                .arg(t.diameter, 0, 'g', 4)
                .arg(toolTypeName(t.type), t.name.isEmpty() ? QString() : QStringLiteral(" · ") + t.name);
    return QStringLiteral("T%1 (kütüphanede yok)").arg(number);
}

// NC kod renklendirme: açıklama gri, G mavi, M kırmızı, T/S/F turuncu, koordinatlar yeşil
class NcHighlighter : public QSyntaxHighlighter {
public:
    explicit NcHighlighter(QTextDocument *doc) : QSyntaxHighlighter(doc) { setDark(false); }
    void setDark(bool dark) {
        auto fmt = [](QColor c, bool b = false, bool it = false) {
            QTextCharFormat f;
            f.setForeground(c);
            if (b) f.setFontWeight(QFont::Bold);
            f.setFontItalic(it);
            return f;
        };
        const auto pick = [dark](QColor light, QColor darkC) { return dark ? darkC : light; };
        m_rules = {{QRegularExpression(QStringLiteral("\\b[Gg]\\d+(\\.\\d+)?")), fmt(pick(QColor(25, 85, 190), QColor(110, 170, 255)), true)},
                   {QRegularExpression(QStringLiteral("\\b[Mm]\\d+")), fmt(pick(QColor(200, 40, 40), QColor(255, 110, 100)), true)},
                   {QRegularExpression(QStringLiteral("\\b[TSFHDtsfhd]-?\\d+(\\.\\d*)?")), fmt(pick(QColor(200, 110, 0), QColor(255, 180, 80)), true)},
                   {QRegularExpression(QStringLiteral("\\b[XYZIJKRQPxyzijkrqp]-?\\d*\\.?\\d+")), fmt(pick(QColor(20, 130, 60), QColor(120, 215, 140)))},
                   {QRegularExpression(QStringLiteral("^\\s*[Nn]\\d+")), fmt(QColor(130, 130, 130))},
                   {QRegularExpression(QStringLiteral("^\\s*[%Oo]\\d*")), fmt(pick(QColor(120, 40, 160), QColor(200, 140, 255)), true)},
                   {QRegularExpression(QStringLiteral("\\([^)]*\\)|;.*$")), fmt(pick(QColor(128, 136, 148), QColor(140, 148, 160)), false, true)}};
        rehighlight();
    }

protected:
    void highlightBlock(const QString &text) override {
        for (const auto &r : m_rules) {
            auto it = r.first.globalMatch(text);
            while (it.hasNext()) {
                const auto m = it.next();
                setFormat(int(m.capturedStart()), int(m.capturedLength()), r.second);
            }
        }
    }

private:
    std::vector<std::pair<QRegularExpression, QTextCharFormat>> m_rules;
};

QToolBar *panelToolbar() {
    auto *tb = new QToolBar;
    tb->setIconSize(QSize(18, 18));
    tb->setStyleSheet(QStringLiteral("QToolBar { border: none; background: transparent; spacing: 2px; }"));
    return tb;
}

QDockWidget *makeDock(QMainWindow *w, const QString &title, const QString &name, QWidget *content) {
    auto *dock = new QDockWidget(title, w);
    dock->setObjectName(name);
    dock->setWidget(content);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    dock->setStyleSheet(QStringLiteral("QDockWidget { font-size: 15px; } QDockWidget::title { padding: 4px 6px; background: palette(window); }"));
    return dock;
}
}  // namespace

Pic opPicFor(OpType t) { return opPic(t); }

// ============================================================================================
// Şerit
// ============================================================================================
void MainWindow::buildMenus() {
    // G-code (post) ayarları kalıcıdır
    {
        QSettings st;
        m_postTolerance = st.value(QStringLiteral("post/tolerance"), m_postTolerance).toDouble();
        m_postArcs = st.value(QStringLiteral("post/arcs"), m_postArcs).toBool();
        m_shopName = st.value(QStringLiteral("post/shopName"), m_shopName).toString();
        m_postHighSpeed = st.value(QStringLiteral("post/highSpeed"), m_postHighSpeed).toBool();
        m_postAClamp = st.value(QStringLiteral("post/aClamp"), m_postAClamp).toBool();
        m_postAClampOn = st.value(QStringLiteral("post/aClampOn"), m_postAClampOn).toString();
        m_postAClampOff = st.value(QStringLiteral("post/aClampOff"), m_postAClampOff).toString();
        m_postInverseTime = st.value(QStringLiteral("post/inverseTime"), m_postInverseTime).toBool();
    }

    m_ribbon = new Ribbon(this);
    setMenuWidget(m_ribbon);

    auto act = [this](Cmd icon, const QString &text, const QString &tip, auto slot) {
        QAction *a = new QAction(cmdIcon(icon), text, this);
        a->setToolTip(tip);
        a->setStatusTip(tip);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    auto disabled = [this](Cmd icon, const QString &text) {
        QAction *a = new QAction(cmdIcon(icon), text, this);
        a->setEnabled(false);
        a->setToolTip(text + QStringLiteral(": bu sürümde yok"));
        return a;
    };
    auto stratAct = [this](OpType t, const QString &text) {
        QAction *a = new QAction(strategyIcon(opPic(t), 32), text, this);
        const QString full = opTypeNames().value(static_cast<int>(t));
        a->setToolTip(full + QStringLiteral(": seçili takımla (yoksa uygun takımla) yeni işlem ekler"));
        a->setStatusTip(a->toolTip());
        connect(a, &QAction::triggered, this, [this, t] { onAddOperation(t); });
        return a;
    };

    // ---- Ortak eylemler ----
    QAction *aOpen = act(Cmd::Open, QStringLiteral("Model Aç"), QStringLiteral("Model aç: STL, STEP (.step .stp) veya IGES (.igs .iges)"), &MainWindow::onOpen);
    aOpen->setShortcut(QKeySequence::Open);
    QAction *aOpenPrj = act(Cmd::Open, QStringLiteral("Proje Aç"), QStringLiteral("Kaydedilmiş FurCam Freze projesini aç (.fcam): model, çizim, işlemler ve takım yolları (Ctrl+Shift+O)"),
                            &MainWindow::onOpenProject);
    aOpenPrj->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    QAction *aSavePrj = act(Cmd::SaveStl, QStringLiteral("Projeyi Kaydet"),
                            QStringLiteral("Model, DXF, ham parça, takımlar, işlemler ve takım yolları tek dosyada (.fcam) (Ctrl+S)"), [this] { onSaveProject(false); });
    aSavePrj->setShortcut(QKeySequence::Save);
    QAction *aSavePrjAs = act(Cmd::SaveStl, QStringLiteral("Farklı Kaydet"), QStringLiteral("Projeyi yeni bir dosyaya kaydet (Ctrl+Shift+S)"),
                              [this] { onSaveProject(true); });
    aSavePrjAs->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    QAction *aDxf = act(Cmd::ImportDxf, QStringLiteral("DXF İçe Aktar"), QStringLiteral("2D DXF çizimi içe aktar"), &MainWindow::onImportDxf);
    QAction *aRelief = new QAction(photoReliefIcon(32), QStringLiteral("Fotoğraftan Kabartma"), this);
    aRelief->setToolTip(QStringLiteral("Fotoğrafı kabartma modeline çevir ve küre uç ya da V uçla işlem ekle"));
    aRelief->setStatusTip(aRelief->toolTip());
    connect(aRelief, &QAction::triggered, this, &MainWindow::onPhotoRelief);
    QAction *aSaveStl = act(Cmd::SaveStl, QStringLiteral("Modeli Kaydet"),
                            QStringLiteral("Modeli kaydet: STEP (gerçek yüzeyler, model STEP/IGES ise) veya STL"), [this] {
        if (m_mesh.empty()) return;
        const bool cad = !m_cadData.isEmpty();
        const QString fStep = QStringLiteral("STEP (*.step *.stp)"), fStl = QStringLiteral("STL (*.stl)");
        QString sel = cad ? fStep : fStl;
        const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("Modeli kaydet"),
                                                       m_mesh.name + (cad ? QStringLiteral(".step") : QStringLiteral(".stl")),
                                                       cad ? fStep + QStringLiteral(";;") + fStl : fStl, &sel);
        if (p.isEmpty()) return;
        QString err;
        const QString suf = QFileInfo(p).suffix().toLower();
        const bool asStep = cad && (suf == QLatin1String("step") || suf == QLatin1String("stp") || (suf.isEmpty() && sel == fStep));
        const bool ok = asStep ? cadimport::saveAsStep(m_cadData, m_cadSuffix, p, &err) : m_mesh.saveStlBinary(p, &err);
        if (!ok) QMessageBox::warning(this, QStringLiteral("Hata"), err);
        else statusBar()->showMessage(QStringLiteral("Model kaydedildi: %1").arg(QFileInfo(p).fileName()), 5000);
    });
    QAction *aGcode = act(Cmd::SaveGcode, QStringLiteral("NC Kodu Kaydet"), QStringLiteral("G-code kaydet, Mitsubishi M80 (Ctrl+G)"),
                          &MainWindow::onSaveGcode);
    aGcode->setShortcut(QKeySequence(QStringLiteral("Ctrl+G")));
    QAction *aQuit = act(Cmd::Exit, QStringLiteral("Çıkış"), QStringLiteral("Programı kapat"), [] { QApplication::quit(); });
    aQuit->setShortcut(QKeySequence::Quit);
    QAction *aAbout = act(Cmd::About, QStringLiteral("Hakkında"), QStringLiteral("FurCam Freze hakkında"), &MainWindow::onAbout);
    QAction *aToolLib = act(Cmd::ToolLib, QStringLiteral("Takım Deposu"), QStringLiteral("Takım kütüphanesini aç: takım ekle, düzenle"),
                            &MainWindow::onToolLibrary);
    QAction *aRecompute = act(Cmd::Recompute, QStringLiteral("Tümünü Hesapla"), QStringLiteral("Tüm işlemleri yeniden hesapla"),
                              &MainWindow::onRecomputeAll);
    QAction *aSim = act(Cmd::Simulate, QStringLiteral("Simülasyon"), QStringLiteral("Tüm işlemleri simüle et (Ctrl+R)"), [this] { onSimulate(false); });
    aSim->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    QAction *aSimUpTo = act(Cmd::SimUpTo, QStringLiteral("Seçili işleme kadar"), QStringLiteral("Seçili işleme kadar simüle et"),
                            [this] { onSimulate(true); });
    QAction *aShowModel = act(Cmd::ShowModel, QStringLiteral("Modeli göster"), QStringLiteral("Simülasyondan modele dön"), &MainWindow::onShowModel);
    auto *simMenu = new QMenu(this);
    simMenu->addAction(aSim);
    simMenu->addAction(aSimUpTo);
    simMenu->addAction(aShowModel);
    QAction *aFind = act(Cmd::FindFeatures, QStringLiteral("Unsur Bul"), QStringLiteral("Modelde delik, cep, düz yüzey gibi unsurları bul"),
                         &MainWindow::onFindFeatures);
    QAction *aRefind = act(Cmd::Refresh, QStringLiteral("Yeniden Bul"), QStringLiteral("Unsurları modelden yeniden bul"), [this] {
        recomputeFeatures();
        refreshTree();
        refreshOverlay();
    });
    QAction *aSelAll = act(Cmd::SelectAll, QStringLiteral("Tümünü Seç"), QStringLiteral("Bulunan tüm unsurları seç"), [this] {
        std::fill(m_featSel.begin(), m_featSel.end(), 1);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });
    QAction *aClearSel = act(Cmd::ClearSel, QStringLiteral("Seçimi Temizle"), QStringLiteral("Unsur seçimini kaldır"), [this] {
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });
    QAction *aAutoDrill = act(Cmd::FeatGroupHoles, QStringLiteral("Unsur İşle"),
                              QStringLiteral("Bulunan unsurları (delik, cep, kontur, boşluk) Strateji Yöneticisi kurallarıyla otomatik programla"),
                              &MainWindow::onAutoDrillHoles);
    QAction *aStratMgr = act(Cmd::Setup, QStringLiteral("Strateji Yöneticisi"),
                             QStringLiteral("Otomatik programlama kuralları: delik (punta, matkap, kılavuz, rayba, pah) ve freze (kaba, bitirme) adımları"),
                             &MainWindow::strategyManager);
    QAction *aShowStock = new QAction(cmdIcon(Cmd::StockShow), QStringLiteral("Kütüğü Göster"), this);
    aShowStock->setCheckable(true);
    aShowStock->setChecked(m_showStock->isChecked());
    aShowStock->setToolTip(QStringLiteral("Kütüğü (ham parçayı) 3D ekranda göster / gizle"));
    connect(aShowStock, &QAction::toggled, m_showStock, &QCheckBox::setChecked);
    connect(m_showStock, &QCheckBox::toggled, aShowStock, &QAction::setChecked);

    // ---- Hızlı erişim çubuğu (sekmelerin üstü) ----
    QToolBar *qa = m_ribbon->quickAccess();
    {
        auto *logo = new QLabel;
        logo->setPixmap(windowIcon().pixmap(18, 18));
        logo->setContentsMargins(2, 0, 6, 0);
        qa->addWidget(logo);
    }
    qa->addAction(aOpen);
    qa->addAction(aSaveStl);
    qa->addAction(aGcode);
    qa->addAction(aAbout);
    qa->addSeparator();
    qa->addAction(aRecompute);
    qa->addAction(aSim);
    qa->addSeparator();
    {
        auto *tb = new QToolButton;
        tb->setIcon(themeSwatch(themes()[0]));
        tb->setToolTip(QStringLiteral("Tema seç"));
        tb->setPopupMode(QToolButton::InstantPopup);
        tb->setMenu(makeThemeMenu());
        tb->setAutoRaise(true);
        qa->addWidget(tb);
    }

    // ---- Sağdaki görünüm düğmeleri (3D ekranın yanında, dikey) ----
    QToolBar *vt = new QToolBar(QStringLiteral("Görünüm"), this);
    vt->setObjectName(QStringLiteral("viewToolbar"));
    vt->setIconSize(QSize(28, 28));
    vt->setMovable(false);
    addToolBar(Qt::RightToolBarArea, vt);
    struct V { QString name; Viewer::View v; QString key; Cmd icon; };
    for (const V &v : {V{QStringLiteral("İzometrik"), Viewer::View::Iso, QStringLiteral("0"), Cmd::ViewIso},
                       V{QStringLiteral("Üst"), Viewer::View::Top, QStringLiteral("1"), Cmd::ViewTop},
                       V{QStringLiteral("Ön"), Viewer::View::Front, QStringLiteral("2"), Cmd::ViewFront},
                       V{QStringLiteral("Sağ"), Viewer::View::Right, QStringLiteral("3"), Cmd::ViewRight}}) {
        QAction *a = act(v.icon, v.name, QStringLiteral("%1 görünüm (%2)").arg(v.name, v.key), [this, vv = v.v] { m_viewer->setView(vv); });
        bindKey(a, v.key, QStringLiteral("Görünüm"));
        vt->addAction(a);
    }
    QAction *fit = act(Cmd::Fit, QStringLiteral("Tümünü sığdır"), QStringLiteral("Tümünü ekrana sığdır (F)"), [this] { m_viewer->fitAll(); });
    bindKey(fit, QStringLiteral("F"), QStringLiteral("Görünüm"));
    vt->addAction(fit);
    vt->addSeparator();
    vt->addAction(aShowStock);
    {
        // Nesne yakalama (osnap): uç, orta, merkez, çeyrek
        QPixmap pm(32, 32);
        pm.fill(Qt::transparent);
        QPainter pp(&pm);
        pp.setRenderHint(QPainter::Antialiasing);
        pp.setPen(QPen(QColor(90, 90, 90), 1.5));
        pp.drawLine(QPointF(3, 27), QPointF(27, 5));
        pp.setPen(QPen(QColor(20, 170, 60), 2.4));
        pp.drawRect(QRectF(9, 9, 13, 13));
        pp.end();
        QAction *aSnap = new QAction(QIcon(pm), QStringLiteral("Nesne yakalama"), this);
        aSnap->setCheckable(true);
        aSnap->setChecked(QSettings().value(QStringLiteral("ui/snap"), true).toBool());
        aSnap->setToolTip(QStringLiteral("Nesne yakalama: fare uç, orta, merkez ve çeyrek noktalarına yapışır (AutoCAD osnap gibi)"));
        bindKey(aSnap, QStringLiteral("F3"), QStringLiteral("Görünüm"));
        m_viewer->setSnapEnabled(aSnap->isChecked());
        connect(aSnap, &QAction::toggled, this, [this](bool on) {
            m_viewer->setSnapEnabled(on);
            QSettings().setValue(QStringLiteral("ui/snap"), on);
        });
        vt->addAction(aSnap);
        addAction(aSnap);
    }
    // Kısayollar sekme gizliyken de çalışsın; hepsi Kısayollar sekmesinde listelenir
    {
        const QString gF = QStringLiteral("Dosya"), gI = QStringLiteral("İşleme"), gU = QStringLiteral("Unsurlar"), gN = QStringLiteral("NC Kod"),
                      gS = QStringLiteral("Simülasyon"), gG = QStringLiteral("Görünüm"), gA = QStringLiteral("Ayar");
        bindKey(aOpen, QStringLiteral("Ctrl+O"), gF);
        bindKey(aOpenPrj, QStringLiteral("Ctrl+Shift+O"), gF);
        bindKey(aSavePrj, QStringLiteral("Ctrl+S"), gF);
        bindKey(aSavePrjAs, QStringLiteral("Ctrl+Shift+S"), gF);
        bindKey(aDxf, QStringLiteral("Ctrl+I"), gF);
        bindKey(aSaveStl, QStringLiteral("Ctrl+Shift+E"), gF);
        bindKey(aGcode, QStringLiteral("Ctrl+G"), gF);
        bindKey(aQuit, QStringLiteral("Ctrl+Q"), gF);
        bindKey(aToolLib, QStringLiteral("Ctrl+T"), gI);
        bindKey(aRecompute, QStringLiteral("Ctrl+F5"), gI);
        bindKey(aFind, QStringLiteral("Ctrl+U"), gU);
        bindKey(aRefind, QStringLiteral("Ctrl+Shift+U"), gU);
        bindKey(aSelAll, QStringLiteral("Ctrl+A"), gU);
        bindKey(aClearSel, QStringLiteral("Ctrl+Shift+A"), gU);
        bindKey(aAutoDrill, QStringLiteral("Ctrl+H"), gU);
        bindKey(aSim, QStringLiteral("Ctrl+R"), gS);
        bindKey(aSimUpTo, QStringLiteral("Ctrl+Shift+R"), gS);
        bindKey(aShowModel, QStringLiteral("Ctrl+M"), gS);
        bindKey(aShowStock, QStringLiteral("Ctrl+B"), gA);
        (void)gN;
        (void)gG;
    }

    // ================= DOSYA =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("DOSYA"));
        RibbonGroup *pj = pg->addGroup(QStringLiteral("Proje"));
        pj->addLarge(act(Cmd::Open, QStringLiteral("Başlangıç"), QStringLiteral("Başlangıç ekranı: yeni oturum, son kullanılan dosyalar ve klasörler"),
                         [this] { showStartPage(); }),
                     QStringLiteral("Başlangıç\n"));
        pj->addLarge(aOpenPrj, QStringLiteral("Proje\nAç"));
        pj->addLarge(aSavePrj, QStringLiteral("Projeyi\nKaydet"));
        pj->addLarge(aSavePrjAs, QStringLiteral("Farklı\nKaydet"));
        RibbonGroup *g = pg->addGroup(QStringLiteral("Dosya"));
        g->addLarge(aOpen, QStringLiteral("Model\nAç"));
        g->addLarge(aDxf, QStringLiteral("DXF İçe\nAktar"));
        auto *testMenu = new QMenu(this);
        const QStringList names = testPartNames();
        for (int i = 0; i < names.size(); ++i) testMenu->addAction(cmdIcon(Cmd::TestPart), names[i], this, [this, i] { loadTestPart(i); });
        QAction *aTest = new QAction(cmdIcon(Cmd::TestPart), QStringLiteral("Test Parçası"), this);
        aTest->setToolTip(QStringLiteral("Hazır test parçası oluştur"));
        g->addLarge(aTest, QStringLiteral("Test\nParçası"), testMenu);
        g->addLarge(aRelief, QStringLiteral("Fotoğraftan\nKabartma"));
        g->addLarge(aSaveStl, QStringLiteral("Modeli\nKaydet"));
        RibbonGroup *o = pg->addGroup(QStringLiteral("Çıktı"));
        o->addLarge(aGcode, QStringLiteral("NC Kodu\nKaydet"));
        RibbonGroup *th = pg->addGroup(QStringLiteral("Görünüm"));
        QAction *aTheme = new QAction(themeSwatch(themes()[0]), QStringLiteral("Tema"), this);
        aTheme->setToolTip(QStringLiteral("Arayüz teması: Açık, Koyu, Mavi, Grafit, Çelik Yeşil. Seçim kalıcıdır."));
        th->addLarge(aTheme, QStringLiteral("Tema\nSeç"), makeThemeMenu());
        RibbonGroup *p = pg->addGroup(QStringLiteral("Program"));
        p->addLarge(aAbout, QStringLiteral("Hakkında\n"));
        p->addLarge(aQuit, QStringLiteral("Çıkış\n"));
    }

    // ================= AYAR =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("AYAR"));
        RibbonGroup *k = pg->addGroup(QStringLiteral("Kütük"));
        k->addLarge(disabled(Cmd::StockDb, QStringLiteral("Kütük Veritabanı")), QStringLiteral("Kütük\nVeritabanı"));
        QAction *aStock = act(Cmd::StockSetup, QStringLiteral("Kütük Oluştur"), QStringLiteral("Kütük paylarını ayarla: kütük parçanın etrafına verilen paylarla oluşur"),
                              [this] {
                                  m_setupDock->show();
                                  m_setupDock->raise();
                                  if (auto *sa = qobject_cast<QScrollArea *>(m_setupDock->widget())) sa->ensureWidgetVisible(m_stockSection);
                                  m_offXY->setFocus();
                                  m_offXY->selectAll();
                              });
        bindKey(aStock, QStringLiteral("Ctrl+K"), QStringLiteral("Ayar"));
        k->addLarge(aStock, QStringLiteral("Kütük\nOluştur"));
        k->addLarge(aShowStock, QStringLiteral("Kütüğü\nGöster"));
        RibbonGroup *z = pg->addGroup(QStringLiteral("Sıfırlama"));
        z->addLarge(act(Cmd::PickPoint, QStringLiteral("Nokta Seç"), QStringLiteral("G54 sıfır noktasını 3D modelde tıklayarak seç"),
                        [this] {
                            m_pickMode = 1;
                            statusBar()->showMessage(QStringLiteral("Sıfır noktası için 3D modelde bir noktaya tıklayın."));
                        }),
                    QStringLiteral("Sıfır\nNoktası Seç"));
        z->addLarge(act(Cmd::RotCenter, QStringLiteral("Dönme Merkezi"), QStringLiteral("Döndürme merkezini 3D modelde seç"),
                        [this] {
                            m_pickMode = 2;
                            statusBar()->showMessage(QStringLiteral("Dönme merkezi için 3D modelde bir noktaya tıklayın."));
                        }),
                    QStringLiteral("Dönme\nMerkezi"));
        RibbonGroup *t = pg->addGroup(QStringLiteral("Tezgah"));
        t->addLarge(disabled(Cmd::Fixture, QStringLiteral("Fikstür Veritabanı")), QStringLiteral("Fikstür\nVeritabanı"));
        t->addLarge(disabled(Cmd::Fixture, QStringLiteral("Fikstür Ekle")), QStringLiteral("Fikstür\nEkle"));
        auto *machMenu = new QMenu(this);
        QAction *mAct = machMenu->addAction(cmdIcon(Cmd::Machine), m_machine.name + QStringLiteral(" · Mitsubishi M80"));
        mAct->setCheckable(true);
        mAct->setChecked(true);
        machMenu->addSeparator();
        machMenu->addAction(QStringLiteral("Tezgah bilgisi…"), this, [this] {
            QMessageBox::information(this, QStringLiteral("Tezgah"),
                                     QStringLiteral("<b>%1</b><br>Kontrol: Mitsubishi M80<br>Tutucu: BT40 ER32 pens<br>İş mili sınırı: %2 dev/dk<br><br>"
                                                    "İş mili sınırını Ayar panelindeki Oturum bölümünden değiştirebilirsiniz.")
                                         .arg(m_machine.name)
                                         .arg(m_maxRpm));
        });
        QAction *aMach = new QAction(cmdIcon(Cmd::Machine), QStringLiteral("Tezgah Seç"), this);
        aMach->setToolTip(QStringLiteral("Tezgah ve kontrol ünitesi"));
        t->addLarge(aMach, QStringLiteral("Tezgah\nSeç"), machMenu);
        RibbonGroup *m = pg->addGroup(QStringLiteral("Malzeme"));
        auto *matMenu = new QMenu(this);
        connect(matMenu, &QMenu::aboutToShow, this, [this, matMenu] {
            matMenu->clear();
            const QStringList mats = materialNames();
            for (int i = 0; i < mats.size(); ++i) {
                QAction *a = matMenu->addAction(mats[i], this, [this, i] { m_materialCombo->setCurrentIndex(i); });
                a->setCheckable(true);
                a->setChecked(i == static_cast<int>(m_material));
            }
        });
        QAction *aMat = new QAction(cmdIcon(Cmd::Material), QStringLiteral("Malzeme"), this);
        aMat->setToolTip(QStringLiteral("İş parçası malzemesi: kesme değerleri buna göre önerilir"));
        m->addLarge(aMat, QStringLiteral("Malzeme\nSeç"), matMenu);
        RibbonGroup *pn = pg->addGroup(QStringLiteral("Panel"));
        pn->addLarge(act(Cmd::SetupPanel, QStringLiteral("Ayar Paneli"), QStringLiteral("Soldaki Ayar panelini göster"), [this] {
                         m_setupDock->show();
                         m_setupDock->raise();
                     }),
                     QStringLiteral("Ayar\nPaneli"));
        pn->addLarge(act(Cmd::Help, QStringLiteral("Kısayollar"), QStringLiteral("Tüm kısayol tuşlarını açıklamalarıyla göster (F1)"), [this] {
                         m_keysDock->show();
                         m_keysDock->raise();
                     }),
                     QStringLiteral("Kısayol\nTuşları"));
        QAction *aWin = new QAction(cmdIcon(Cmd::SetupPanel), QStringLiteral("Pencereler"), this);
        aWin->setToolTip(QStringLiteral("Panelleri aç / kapat: Ayar, Unsurlar, İşlem, NC Kod, Katmanlar, Bilgi Penceresi, Takip"));
        pn->addLarge(aWin, QStringLiteral("Pencereler\n"), makeWindowsMenu());
        pn->addLarge(act(Cmd::FeatMixed, QStringLiteral("Katmanlar"), QStringLiteral("Katmanlar paneli: model, kütük, çizim, unsurlar ve takım yollarını göster / gizle"), [this] {
                         m_layersDock->show();
                         m_layersDock->raise();
                     }),
                     QStringLiteral("Katmanlar\n"));
    }

    // ================= UNSURLAR =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("UNSURLAR"));
        RibbonGroup *b = pg->addGroup(QStringLiteral("Unsur Bulma"));
        b->addLarge(aFind, QStringLiteral("Unsur\nBul"));
        RibbonGroup *u = pg->addGroup(QStringLiteral("Unsurlar"));
        auto sel = [&](Cmd ic, const QString &text, const QString &tip, std::initializer_list<int> types) {
            std::vector<int> ts(types);
            return act(ic, text, tip, [this, ts] {
                std::fill(m_featSel.begin(), m_featSel.end(), 0);
                for (size_t k = 0; k < m_features.size(); ++k)
                    for (int t : ts)
                        if (m_features[k].type == t) m_featSel[k] = 1;
                updateFeatureSelectionInTree();
                refreshOverlay();
                m_featDock->raise();
                int n = 0;
                for (char c : m_featSel) n += c ? 1 : 0;
                statusBar()->showMessage(n ? QStringLiteral("%1 unsur seçildi. İŞLEME sekmesinden bu unsurlara işlem ekleyebilirsiniz.").arg(n)
                                           : QStringLiteral("Bu türde unsur yok. Önce Unsur Bul'u çalıştırın."),
                                         6000);
            });
        };
        auto *holeMenu = new QMenu(this);
        holeMenu->addAction(sel(Cmd::FeatHole, QStringLiteral("Tüm delikler"), QStringLiteral("Bütün delikleri seç"), {Feature::Hole}));
        holeMenu->addAction(act(Cmd::FeatHole, QStringLiteral("Boydan boya delikler"), QStringLiteral("Yalnız boydan boya delikleri seç"), [this] {
            for (size_t k = 0; k < m_features.size(); ++k) m_featSel[k] = m_features[k].type == Feature::Hole && m_features[k].through;
            updateFeatureSelectionInTree();
            refreshOverlay();
        }));
        holeMenu->addAction(act(Cmd::FeatHole, QStringLiteral("Kör delikler"), QStringLiteral("Yalnız kör delikleri seç"), [this] {
            for (size_t k = 0; k < m_features.size(); ++k) m_featSel[k] = m_features[k].type == Feature::Hole && !m_features[k].through;
            updateFeatureSelectionInTree();
            refreshOverlay();
        }));
        holeMenu->addSeparator();
        holeMenu->addAction(aAutoDrill);
        holeMenu->addAction(aStratMgr);
        u->addLarge(sel(Cmd::FeatHole, QStringLiteral("Delik"), QStringLiteral("Delik unsurlarını seç"), {Feature::Hole}), QStringLiteral("Delik\n"), holeMenu);
        auto *millMenu = new QMenu(this);
        millMenu->addAction(sel(Cmd::FeatMill, QStringLiteral("Tüm freze unsurları"), QStringLiteral("Cep, boşluk ve adaları seç"),
                                {Feature::Pocket, Feature::Cavity, Feature::Island}));
        millMenu->addAction(sel(Cmd::FeatMill, QStringLiteral("2D cepler"), QStringLiteral("Dik duvarlı cepleri seç"), {Feature::Pocket}));
        millMenu->addAction(sel(Cmd::FeatSurface, QStringLiteral("3D boşluklar"), QStringLiteral("Eğimli / serbest form boşlukları seç"), {Feature::Cavity}));
        millMenu->addAction(sel(Cmd::FeatMixed, QStringLiteral("Adalar"), QStringLiteral("Çevresinden yükselen adaları seç"), {Feature::Island}));
        u->addLarge(sel(Cmd::FeatMill, QStringLiteral("Freze"), QStringLiteral("Freze unsurlarını (cep, boşluk, ada) seç"),
                        {Feature::Pocket, Feature::Cavity, Feature::Island}),
                    QStringLiteral("Freze\n"), millMenu);
        u->addLarge(disabled(Cmd::FeatWire, QStringLiteral("Telkafes Freze Unsuru")), QStringLiteral("Telkafes Freze\nUnsuru"));
        u->addLarge(sel(Cmd::FeatFlat, QStringLiteral("Düz Yüzey"), QStringLiteral("Yukarı bakan düz yüzeyleri seç"), {Feature::Flat}),
                    QStringLiteral("Düz\nYüzey"));
        u->addSmall(sel(Cmd::FeatOpen, QStringLiteral("Açık Freze"), QStringLiteral("Model kenarına açılan cepleri ve dış konturu seç"),
                        {Feature::OpenPocket, Feature::OuterContour}));
        u->addSmall(disabled(Cmd::FeatMixed, QStringLiteral("Karma")));
        u->addSmall(disabled(Cmd::FeatSurface, QStringLiteral("Yüzey")));
        u->addSmall(disabled(Cmd::FeatSpiral, QStringLiteral("Sarmal")));
        QAction *aGroup = new QAction(cmdIcon(Cmd::FeatGroupHoles), QStringLiteral("Delik Unsurlarını Grupla"), this);
        aGroup->setCheckable(true);
        aGroup->setChecked(m_featOpts.groupSimilarHoles);
        aGroup->setToolTip(QStringLiteral("Aynı çaplı delikler otomatik programda tek işlemde toplanır"));
        connect(aGroup, &QAction::toggled, this, [this](bool on) { m_featOpts.groupSimilarHoles = on; });
        u->addSmall(aGroup);
        RibbonGroup *s = pg->addGroup(QStringLiteral("Seçim"));
        s->addSmall(aRefind);
        s->addSmall(aSelAll);
        s->addSmall(aClearSel);
    }

    // ================= İŞLEME =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("İŞLEME"));
        RibbonGroup *t = pg->addGroup(QStringLiteral("Takım"));
        QAction *aTool = new QAction(cmdIcon(Cmd::ToolLib), QStringLiteral("Takım Deposu"), this);
        aTool->setToolTip(QStringLiteral("Depodan takımı seçin, T numarasını yazın: eklenen stratejiler bu takımın altına gelir."));
        connect(aTool, &QAction::triggered, this, &MainWindow::pickToolFromStore);
        t->addLarge(aTool, QStringLiteral("Takım\nDeposu"));
        RibbonGroup *o = pg->addGroup(QStringLiteral("Otomatik İşleme"));
        o->addLarge(aAutoDrill, QStringLiteral("Unsur\nİşle"));
        o->addLarge(aStratMgr, QStringLiteral("Strateji\nYöneticisi"));
        o->addLarge(aRelief, QStringLiteral("Foto\nKabartma"));
        o->addLarge(aRecompute, QStringLiteral("Tümünü\nHesapla"));
        o->addLarge(aSim, QStringLiteral("Simüle\nEt"), simMenu);
        RibbonGroup *f = pg->addGroup(QStringLiteral("Freze Operasyonları"));
        f->addLarge(stratAct(OpType::Facing, QStringLiteral("Yüzey Temizleme")), QStringLiteral("Yüzey\nTemizleme"));
        auto *roughMenu = new QMenu(this);
        for (OpType ty : {OpType::AdaptiveRough, OpType::ZLevelRough, OpType::PlungeRough, OpType::RestRough})
            roughMenu->addAction(stratAct(ty, opTypeNames().value(static_cast<int>(ty)) + QStringLiteral("…")));
        f->addLarge(stratAct(OpType::AdaptiveRough, QStringLiteral("Kaba İşleme")), QStringLiteral("Kaba\nİşleme"), roughMenu);
        f->addLarge(stratAct(OpType::ZConstFinish, QStringLiteral("Z Seviyeli İşleme")), QStringLiteral("Z Seviyeli\nİşleme"));
        auto *drillMenu = new QMenu(this);
        for (OpType ty : {OpType::Drilling, OpType::GunDrill, OpType::ThreadMill})
            drillMenu->addAction(stratAct(ty, opTypeNames().value(static_cast<int>(ty)) + QStringLiteral("…")));
        f->addLarge(stratAct(OpType::Drilling, QStringLiteral("Delik")), QStringLiteral("Delik\n"), drillMenu);
        auto *moreMenu = new QMenu(this);
        populateStrategyMenu(moreMenu, nullptr);
        QAction *aMore = new QAction(strategyIcon(Pic::Scallop, 32), QStringLiteral("Daha"), this);
        aMore->setToolTip(QStringLiteral("Tüm stratejiler: 2D, delik, 3D kaba, 3D bitirme, yansıtma"));
        f->addLarge(aMore, QStringLiteral("Daha…\n"), moreMenu);
        RibbonGroup *d2 = pg->addGroup(QStringLiteral("2D Çevrimler"));
        for (auto [ty, name] : std::initializer_list<std::pair<OpType, const char *>>{
                 {OpType::Contour2D, "Kontur"}, {OpType::Pocket2D, "Cep"}, {OpType::Slot, "Kanal"}, {OpType::TrochoidalSlot, "Trokoidal Kanal"},
                 {OpType::Chamfer2D, "Pah Kırma"}, {OpType::Engrave, "Gravür"}, {OpType::TextEngrave, "Yazı"}})
            d2->addSmall(stratAct(ty, QString::fromUtf8(name)));
        RibbonGroup *d3 = pg->addGroup(QStringLiteral("3D Bitirme"));
        for (auto [ty, name] : std::initializer_list<std::pair<OpType, const char *>>{
                 {OpType::ParallelFinish, "Paralel"}, {OpType::FloorFinish, "Taban Finiş"}, {OpType::Scallop, "Sabit Aralıklı"},
                 {OpType::CornerClean, "Köşe Temizleme"}, {OpType::SpringPass, "Son Paso"}, {OpType::SurfaceForm, "Yüzey Formu"}})
            d3->addSmall(stratAct(ty, QString::fromUtf8(name)));
        RibbonGroup *xf = pg->addGroup(QStringLiteral("Dönüştür"));
        xf->addLarge(act(Cmd::Move, QStringLiteral("Taşı / Döndür / Aynala"),
                         QStringLiteral("Seçili işlemin takım yolunu kopyalarla taşı, merkez etrafında döndür ya da aynala"),
                         [this] { transformSelectedOp(); }),
                     QStringLiteral("İşlemeyi\nDönüştür"));
        xf->addLarge(act(Cmd::Rotate, QStringLiteral("4. Eksen (A)"),
                         QStringLiteral("Seçili işlemi 4. eksende yap: endeksli A açısında (3+1) ya da çizimi silindire sararak"),
                         [this] { axis4SelectedOp(); }),
                     QStringLiteral("4. Eksen\n(A)"));
    }

    // ================= 4 EKSEN =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("4 EKSEN"));
        auto rotAct = [this](Pic pic, const QString &text, const QString &tip, auto slot) {
            QAction *a = new QAction(strategyIcon(pic, 32), text, this);
            a->setToolTip(tip);
            a->setStatusTip(tip);
            connect(a, &QAction::triggered, this, slot);
            return a;
        };
        RibbonGroup *g = pg->addGroup(QStringLiteral("Döner Tabla (A, X etrafında)"));
        g->addLarge(rotAct(Pic::RotRough, QStringLiteral("Döner Kaba"), QStringLiteral("Kütükten forma, A ekseni döndürülerek yarıçap katmanlarıyla kaba"),
                           [this] { onAddOperation(OpType::RotaryRough); }),
                    QStringLiteral("Döner\nKaba"));
        g->addLarge(rotAct(Pic::RotFinish, QStringLiteral("Döner Bitirme"), QStringLiteral("Sürekli A ile helis (ya da zikzak) bitirme"),
                           [this] { onAddOperation(OpType::RotaryFinish); }),
                    QStringLiteral("Döner\nBitirme"));
        g->addLarge(rotAct(Pic::RotIndex, QStringLiteral("Çok Yüzlü (3+1)"), QStringLiteral("Bir işlemi seçilen A açılarında (ör. 0/90/180/270) tekrarla"),
                           [this] { axis4MultiFace(); }),
                    QStringLiteral("Çok Yüzlü\n3+1"));
        auto *wrapMenu = new QMenu(this);
        for (auto [ty, name] : std::initializer_list<std::pair<OpType, const char *>>{
                 {OpType::Contour2D, "Kontur"}, {OpType::Pocket2D, "Cep"}, {OpType::Slot, "Kanal"}, {OpType::Engrave, "Gravür"}, {OpType::TextEngrave, "Yazı"}})
            wrapMenu->addAction(strategyIcon(opPic(ty), 24), QString::fromUtf8(name) + QStringLiteral(" (silindire sar)…"), this, [this, ty] { axis4Wrap(ty); });
        QAction *aWrap = rotAct(Pic::RotWrap, QStringLiteral("Silindire Sar"), QStringLiteral("Düz çizimdeki kanal / kontur / gravürü silindir yüzeyine sar (A ile)"),
                                [this] { axis4Wrap(OpType::Slot); });
        g->addLarge(aWrap, QStringLiteral("Silindire\nSar"), wrapMenu);
        RibbonGroup *k = pg->addGroup(QStringLiteral("Ayar"));
        k->addLarge(act(Cmd::Rotate, QStringLiteral("Seçili İşlem"), QStringLiteral("Seçili işlemi A açısına al ya da silindire sar"), [this] { axis4SelectedOp(); }),
                    QStringLiteral("Seçili\nİşlem"));
        k->addLarge(act(Cmd::SetupPanel, QStringLiteral("Döner Tabla Aç"), QStringLiteral("Ayar paneli > Kütük: 4. eksen döner tabla ve eksen merkezi"), [this] {
                        ensureRotary();
                        m_ribbon->setCurrentPage(PageSetup);
                    }),
                    QStringLiteral("Döner\nTabla"));
        k->addLarge(aSim, QStringLiteral("Simüle\nEt"), simMenu);
    }

    // ================= NC KOD =================
    {
        RibbonPage *pg = m_ribbon->addPage(QStringLiteral("NC KOD"));
        RibbonGroup *e = pg->addGroup(QStringLiteral("Eylemler"));
        e->addLarge(act(Cmd::ToolLib, QStringLiteral("Takımları Düzenle"), QStringLiteral("Takım kütüphanesini düzenle"), &MainWindow::onToolLibrary),
                    QStringLiteral("Takımları\nDüzenle"));
        e->addLarge(act(Cmd::Recompute, QStringLiteral("Optimize"), QStringLiteral("Tüm işlemleri yeniden hesapla ve NC kodu güncelle"), [this] {
                        onRecomputeAll();
                        onGcodePreview();
                    }),
                    QStringLiteral("Optimize\n"));
        e->addLarge(aSim, QStringLiteral("Simüle\nEt"), simMenu);
        e->addLarge(bindKey(act(Cmd::SaveGcode, QStringLiteral("NC Kod Oluştur"), QStringLiteral("G kodunu oluştur ve soldaki NC Kod panelinde göster"),
                                &MainWindow::onGcodePreview),
                            QStringLiteral("F9"), QStringLiteral("NC Kod")),
                    QStringLiteral("NC Kod\nOluştur"));
        e->addLarge(act(Cmd::SaveStl, QStringLiteral("NC Kodu Kaydet"), QStringLiteral("G kodunu dosyaya kaydet (Ctrl+G)"), &MainWindow::onSaveGcode),
                    QStringLiteral("NC Kodu\nKaydet"));
        e->addLarge(bindKey(act(Cmd::ProgramTime, QStringLiteral("Güncel İş Raporu"), QStringLiteral("Takım listesi, işlemler ve süreler"), &MainWindow::onJobReport),
                            QStringLiteral("Ctrl+P"), QStringLiteral("NC Kod")),
                    QStringLiteral("Güncel İş\nRaporu"));
        RibbonGroup *k = pg->addGroup(QStringLiteral("Kontrol"));
        k->addLarge(bindKey(act(Cmd::SetupPanel, QStringLiteral("Seçenekler"), QStringLiteral("Post seçenekleri: tolerans, yay, yüksek hız, firma adı"),
                                &MainWindow::onPostSettings),
                            QStringLiteral("Ctrl+Shift+P"), QStringLiteral("NC Kod")),
                    QStringLiteral("Seçenekler\n"));
        k->addLarge(act(Cmd::SelectAll, QStringLiteral("Sonuçlar"), QStringLiteral("Kontrol sonuçları: strok, tutucu, işlem uyarıları"),
                        &MainWindow::onCheckResults),
                    QStringLiteral("Sonuçlar\n"));
        k->addLarge(act(Cmd::ClearSel, QStringLiteral("Sonuçları Temizle"), QStringLiteral("NC kod önizlemesini temizle"), [this] {
                        m_ncView->clear();
                        m_ncInfo->setText(QStringLiteral("Önizleme temizlendi."));
                    }),
                    QStringLiteral("Sonuçları\nTemizle"));
    }

    buildEditActions();
    buildShortcutPanel();
    applyTheme(QSettings().value(QStringLiteral("ui/theme"), 0).toInt());
    connect(m_ribbon, &Ribbon::pageChanged, this, &MainWindow::onRibbonPage);
    m_ribbon->setCurrentPage(PageSetup);
    onRibbonPage(PageSetup);
}

void MainWindow::showRibbonPage(int page) { m_ribbon->setCurrentPage(page); }

void MainWindow::onRibbonPage(int page) {
    if (!m_setupDock) return;
    QDockWidget *d = m_opsDock;
    if (page == PageSetup) d = m_setupDock;
    else if (page == PageFeatures) d = m_featDock;
    else if (page == PageNc) d = m_ncDock;
    d->show();
    d->raise();
    if (page == PageNc && !m_ops.empty()) {
        bool allDone = true;
        for (const auto &op : m_ops) allDone = allDone && !op.dirty;
        if (allDone) onGcodePreview();  // hesaplı ise hemen göster (ağır hesap başlatmaz)
        else m_ncInfo->setText(QStringLiteral("Hesaplanmamış işlem var. <b>NC Kod Oluştur</b> düğmesine basın."));
    }
}

// ============================================================================================
// Sol paneller
// ============================================================================================
void MainWindow::buildSetupPanel() {
    // ---- Ayar ----
    {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(buildAyarWidget());
        m_setupDock = makeDock(this, QStringLiteral("Ayar"), QStringLiteral("setupDock"), scroll);
    }

    // ---- Unsurlar ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(2, 2, 2, 2);
        QToolBar *tb = panelToolbar();
        tb->addAction(cmdIcon(Cmd::FindFeatures), QStringLiteral("Unsur bul"), this, &MainWindow::onFindFeatures);
        tb->addAction(cmdIcon(Cmd::Refresh), QStringLiteral("Unsurları yeniden bul"), this, [this] {
            recomputeFeatures();
            refreshTree();
            refreshOverlay();
        });
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::SelectAll), QStringLiteral("Tümünü seç"), this, [this] {
            std::fill(m_featSel.begin(), m_featSel.end(), 1);
            updateFeatureSelectionInTree();
            refreshOverlay();
        });
        tb->addAction(cmdIcon(Cmd::FeatHole), QStringLiteral("Delikleri seç"), this, [this] { selectFeatureTypes({Feature::Hole}); });
        tb->addAction(cmdIcon(Cmd::ClearSel), QStringLiteral("Seçimi temizle"), this, [this] {
            std::fill(m_featSel.begin(), m_featSel.end(), 0);
            updateFeatureSelectionInTree();
            refreshOverlay();
        });
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::FeatGroupHoles), QStringLiteral("Delikleri programla (otomatik)"), this, &MainWindow::onAutoDrillHoles);
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::ExpandAll), QStringLiteral("Tümünü aç"), this, [this] { m_featTree->expandAll(); });
        tb->addAction(cmdIcon(Cmd::CollapseAll), QStringLiteral("Tümünü kapat"), this, [this] { m_featTree->collapseAll(); });
        v->addWidget(tb);
        m_featTree = new QTreeWidget;
        m_featTree->setHeaderHidden(true);
        m_featTree->setIconSize(QSize(20, 20));
        m_featTree->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_featTree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_featTree->setToolTip(QStringLiteral("Unsura tıklayın veya 3D ekranda üstüne tıklayın (Ctrl ile çoklu seçim). Sağ tık: seçili unsurlara işlem ekle."));
        connect(m_featTree, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onFeatureTreeSelection);
        connect(m_featTree, &QTreeWidget::customContextMenuRequested, this,
                [this](const QPoint &p) { showFeatureMenu(m_featTree->viewport()->mapToGlobal(p)); });
        v->addWidget(m_featTree, 1);
        m_featDock = makeDock(this, QStringLiteral("Unsurlar"), QStringLiteral("featDock"), w);
    }

    // ---- İşlem: takım > strateji ağacı ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(2, 2, 2, 2);
        QToolBar *tb = panelToolbar();
        tb->addAction(cmdIcon(Cmd::Recompute), QStringLiteral("Tümünü yeniden hesapla"), this, &MainWindow::onRecomputeAll);
        auto *toolBtn = new QToolButton;
        toolBtn->setIcon(cmdIcon(Cmd::ToolLib));
        toolBtn->setText(QStringLiteral("Takım"));
        toolBtn->setToolTip(QStringLiteral("Takım deposundan takım seç ve T numarasını ver"));
        toolBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        connect(toolBtn, &QToolButton::clicked, this, &MainWindow::pickToolFromStore);
        tb->addWidget(toolBtn);
        auto *addBtn = new QToolButton;
        addBtn->setIcon(strategyIcon(Pic::Adaptive, 32));
        addBtn->setText(QStringLiteral("Strateji"));
        addBtn->setToolTip(QStringLiteral("Seçili takımın altına strateji ekle"));
        addBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        addBtn->setPopupMode(QToolButton::InstantPopup);
        auto *sm = new QMenu(addBtn);
        populateStrategyMenu(sm, nullptr);
        addBtn->setMenu(sm);
        tb->addWidget(addBtn);
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::Simulate), QStringLiteral("Simüle et"), this, [this] { onSimulate(false); });
        tb->addAction(cmdIcon(Cmd::SaveGcode), QStringLiteral("NC kodu göster"), this, [this] {
            m_ribbon->setCurrentPage(PageNc);
        });
        v->addWidget(tb);
        m_tree = new QTreeWidget;
        m_tree->setHeaderLabel(QStringLiteral("Talimatlar"));
        m_tree->setIconSize(QSize(20, 20));
        m_tree->setMinimumHeight(220);
        m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_tree->setSelectionMode(QAbstractItemView::SingleSelection);
        connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &MainWindow::onTreeContextMenu);
        connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &MainWindow::onTreeSelection);
        connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
            const QVariant v = it->data(0, kRoleOp);
            if (v.isValid()) onEditOperation(v.toInt());
        });
        v->addWidget(m_tree, 3);
        m_info = new QLabel;
        m_info->setWordWrap(true);
        m_info->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        m_info->setStyleSheet(QStringLiteral("QLabel { background: palette(alternate-base); border: 1px solid palette(mid); padding: 6px; }"));
        v->addWidget(m_info, 1);
        m_opsDock = makeDock(this, QStringLiteral("İşlem"), QStringLiteral("opsDock"), w);
    }

    // ---- NC Kod önizleme ----
    {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        v->setContentsMargins(2, 2, 2, 2);
        QToolBar *tb = panelToolbar();
        tb->addAction(cmdIcon(Cmd::Refresh), QStringLiteral("NC kodu yeniden oluştur"), this, &MainWindow::onGcodePreview);
        tb->addAction(cmdIcon(Cmd::SaveStl), QStringLiteral("Dosyaya kaydet"), this, &MainWindow::onSaveGcode);
        tb->addAction(cmdIcon(Cmd::SelectAll), QStringLiteral("Panoya kopyala"), this, [this] {
            QApplication::clipboard()->setText(m_ncView->toPlainText());
            statusBar()->showMessage(QStringLiteral("NC kod panoya kopyalandı."), 3000);
        });
        tb->addSeparator();
        tb->addAction(cmdIcon(Cmd::ToolLib), QStringLiteral("İşlem ağacına dön"), this, [this] {
            m_opsDock->show();
            m_opsDock->raise();
        });
        v->addWidget(tb);
        m_ncView = new QPlainTextEdit;
        m_ncView->setReadOnly(true);
        m_ncView->setLineWrapMode(QPlainTextEdit::NoWrap);
        QFont mono(QStringLiteral("Consolas"));
        mono.setStyleHint(QFont::Monospace);
        mono.setPointSize(10);
        m_ncView->setFont(mono);
        m_ncView->setStyleSheet(QStringLiteral("QPlainTextEdit { background: palette(base); border: 1px solid palette(mid); }"));
        m_ncView->setPlaceholderText(QStringLiteral("NC kod burada görünecek.\n\nİŞLEME sekmesinden işlem ekleyin, sonra NC KOD sekmesinde\n\"NC Kod Oluştur\" düğmesine basın."));
        m_ncHighlighter = new NcHighlighter(m_ncView->document());
        v->addWidget(m_ncView, 1);
        m_ncInfo = new QLabel;
        m_ncInfo->setWordWrap(true);
        m_ncInfo->setStyleSheet(QStringLiteral("QLabel { background: palette(alternate-base); border: 1px solid palette(mid); padding: 6px; }"));
        v->addWidget(m_ncInfo);
        m_ncDock = makeDock(this, QStringLiteral("NC Kod"), QStringLiteral("ncDock"), w);
    }

    for (QDockWidget *d : {m_setupDock, m_featDock, m_opsDock, m_ncDock}) addDockWidget(Qt::LeftDockWidgetArea, d);
    tabifyDockWidget(m_setupDock, m_featDock);
    tabifyDockWidget(m_featDock, m_opsDock);
    tabifyDockWidget(m_opsDock, m_ncDock);
    resizeDocks({m_setupDock}, {380}, Qt::Horizontal);
    m_setupDock->raise();
}

// ---- İşlem ağacı (EdgeCAM düzeni): Talimatlar > Operasyon 1: post: süre > numaralı düz liste ----
// Takım satırı (T.. Freze Takımları : ..), ikinci takımdan itibaren önce "Takımdeğiştir", işlemler açılır okla
// (altında süre / uzunluk / uyarılar). Takım deposu bu panelde gösterilmez.
static QString clockDuration(double s) {
    const double t = std::max(0.0, s);
    const long cs = std::lround(t * 100.0);
    const long h = cs / 360000, mi = (cs / 6000) % 60, se = (cs / 100) % 60, c = cs % 100;
    return QStringLiteral("%1:%2:%3.%4").arg(h, 2, 10, QLatin1Char('0')).arg(mi, 2, 10, QLatin1Char('0')).arg(se, 2, 10, QLatin1Char('0')).arg(c, 2, 10, QLatin1Char('0'));
}

static QString toolInstruction(const ToolLibrary &lib, int number) {
    for (const Tool &t : lib.tools)
        if (t.number == number) {
            const QString cat = isHoleTool(t.type) ? QStringLiteral("Delik Takımları") : t.type == ToolType::Engraver ? QStringLiteral("Gravür Takımları") : QStringLiteral("Freze Takımları");
            const QString d = QStringLiteral("%1 MM ÇAP %2").arg(t.diameter, 0, 'f', 1).arg(toolTypeName(t.type).toUpper());
            return QStringLiteral("T%1 %2 : %3").arg(t.number).arg(cat, d);
        }
    return QStringLiteral("T%1 (kütüphanede yok)").arg(number);
}

void MainWindow::refreshTree() {
    {
        const QSignalBlocker block(m_tree);
        m_tree->clear();
        std::vector<const Operation *> list;
        for (const auto &o : m_ops) list.push_back(&o);
        const QString head = QStringLiteral("Operasyon 1: Mitsubishi M80 %1 eksen: %2").arg(m_stock.rotary ? 4 : 3).arg(clockDuration(m_ops.empty() ? 0.0 : estimateProgramSeconds(list, m_machine)));
        auto *root = new QTreeWidgetItem(m_tree, {head});
        root->setIcon(0, cmdIcon(Cmd::SaveGcode));
        root->setToolTip(0, QStringLiteral("Post: Mitsubishi M80 · Tezgah: %1 · Toplam tahmini süre").arg(m_machine.name));
        int n = 1;
        auto *setup = new QTreeWidgetItem(root, {QStringLiteral("%1 Ayar · G54: %2").arg(n++).arg(originDescription())});
        setup->setIcon(0, cmdIcon(Cmd::Origin));
        if (!m_drawing.empty()) {
            auto *dr = new QTreeWidgetItem(root, {QStringLiteral("%1 Çizim: %2 (%3 eleman)").arg(n++).arg(m_drawing.name).arg(m_drawing.items.size())});
            dr->setIcon(0, cmdIcon(Cmd::ImportDxf));
        }
        int groupTool = -1;
        int toolCount = 0;
        auto toolNode = [&](int number, bool pending) {
            if (toolCount++ > 0) {  // ikinci takımdan itibaren takım değiştirme talimatı
                auto *tc = new QTreeWidgetItem(root, {QStringLiteral("%1 Takımdeğiştir").arg(n++)});
                tc->setIcon(0, cmdIcon(Cmd::ToolLib));
                tc->setData(0, kRoleTool, number);
            }
            auto *g = new QTreeWidgetItem(root, {QStringLiteral("%1 %2%3").arg(n++).arg(toolInstruction(m_tools, number), pending ? QStringLiteral("  (strateji ekleyin)") : QString())});
            g->setIcon(0, cmdIcon(Cmd::ToolLib));
            for (const Tool &tl : m_tools.tools)
                if (tl.number == number) g->setIcon(0, toolTypeIcon(tl.type, 20));
            g->setData(0, kRoleTool, number);
            g->setToolTip(0, toolLabel(m_tools, number) + QStringLiteral("\nTıklayın: bu takımı seçer; yeni stratejiler bunun altına eklenir"));
            if (number == m_activeTool) {
                QFont f = g->font(0);
                f.setBold(true);
                g->setFont(0, f);
                g->setForeground(0, QColor(31, 95, 168));
            }
            if (pending) g->setForeground(0, QColor(120, 128, 140));
        };
        for (int i = 0; i < static_cast<int>(m_ops.size()); ++i) {
            const Operation &op = m_ops[static_cast<size_t>(i)];
            if (op.p.toolNumber != groupTool) {
                toolNode(op.p.toolNumber, false);
                groupTool = op.p.toolNumber;
            }
            QString label = QStringLiteral("%1 %2").arg(n++).arg(op.name);
            if (op.dirty) label += QStringLiteral("  (hesaplanmadı)");
            else if (!op.warnings.isEmpty()) label += QStringLiteral("  (uyarı var)");
            auto *it = new QTreeWidgetItem(root, {label});
            it->setIcon(0, strategyIcon(opPic(op.type), 32));
            it->setData(0, kRoleOp, i);
            it->setToolTip(0, op.warnings.join('\n'));
            if (!op.warnings.isEmpty()) it->setForeground(0, QColor(190, 100, 0));
            if (i == m_selectedOp) it->setSelected(true);
            // Açılır ayrıntı: süre, kesme uzunluğu, hareket sayısı, uyarılar
            auto detail = [&](const QString &t, QColor c = QColor()) {
                auto *d = new QTreeWidgetItem(it, {t});
                d->setData(0, kRoleOp, i);
                if (c.isValid()) d->setForeground(0, c);
            };
            if (!op.dirty && !op.path.moves.empty()) {
                detail(QStringLiteral("Süre: %1").arg(clockDuration(estimateSeconds(op.path, op.p, m_machine))));
                detail(QStringLiteral("Kesme uzunluğu: %1 mm · %2 hareket").arg(op.path.feedLength(), 0, 'f', 0).arg(op.path.moves.size()));
            }
            for (const QString &w : op.warnings) detail(w, QColor(190, 100, 0));
        }
        // Seçilmiş ama henüz işlemi olmayan takım: sonda bekler
        bool activeUsed = false;
        for (const auto &o : m_ops) activeUsed = activeUsed || o.p.toolNumber == m_activeTool;
        if (m_activeTool > 0 && !activeUsed) toolNode(m_activeTool, true);
        if (m_ops.empty() && m_activeTool <= 0) {
            auto *hint = new QTreeWidgetItem(root, {QStringLiteral("Takım Deposu'ndan takım seçip T numarasını verin, sonra strateji ekleyin")});
            hint->setForeground(0, QColor(120, 128, 140));
        }
        root->setExpanded(true);  // işlemler kapalı: ok ile açılır
    }
    refreshFeatureTree();
    refreshComponents();
}

void MainWindow::refreshFeatureTree() {
    if (!m_featTree) return;
    const QSignalBlocker block(m_featTree);
    m_featTree->clear();
    if (m_features.empty()) {
        auto *it = new QTreeWidgetItem(m_featTree, {m_mesh.empty() ? QStringLiteral("Model yok: DOSYA sekmesinden model açın")
                                                                   : QStringLiteral("Unsur bulunmadı: Unsur Bul'u çalıştırın")});
        it->setForeground(0, QColor(120, 128, 140));
        return;
    }
    auto *root = new QTreeWidgetItem(m_featTree, {QStringLiteral("%1 · %2 unsur").arg(m_mesh.name).arg(m_features.size())});
    root->setIcon(0, cmdIcon(Cmd::Part));
    const std::pair<Feature::Type, const char *> groups[] = {
        {Feature::Hole, "Delikler"},      {Feature::Pocket, "Cepler"},         {Feature::Cavity, "3D boşluklar"},
        {Feature::Island, "Adalar"},      {Feature::OpenPocket, "Açık cepler"}, {Feature::Flat, "Düz yüzeyler"},
        {Feature::OuterContour, "Dış kontur"}};
    for (const auto &g : groups) {
        QTreeWidgetItem *gi = nullptr;
        for (size_t k = 0; k < m_features.size(); ++k) {
            if (m_features[k].type != g.first) continue;
            if (!gi) {
                gi = new QTreeWidgetItem(root, {QString::fromUtf8(g.second)});
                gi->setIcon(0, cmdIcon(featureIcon(g.first)));
                gi->setFlags(gi->flags() & ~Qt::ItemIsSelectable);
            }
            auto *it = new QTreeWidgetItem(gi, {QStringLiteral("%1. %2").arg(k + 1).arg(m_features[k].describe())});
            it->setIcon(0, cmdIcon(featureIcon(m_features[k].type)));
            it->setData(0, kRoleFeat, static_cast<int>(k));
            if (k < m_featSel.size() && m_featSel[k]) it->setSelected(true);
        }
        if (gi) gi->setText(0, gi->text(0) + QStringLiteral(" (%1)").arg(gi->childCount()));
    }
    m_featTree->expandAll();
}

void MainWindow::onTreeSelection() {
    const auto sel = m_tree->selectedItems();
    int idx = -1;
    for (QTreeWidgetItem *it : sel) {
        if (it->data(0, kRoleOp).isValid()) idx = it->data(0, kRoleOp).toInt();
        else if (it->data(0, kRoleTool).isValid()) {
            const int t = it->data(0, kRoleTool).toInt();
            QTimer::singleShot(0, this, [this, t] { setActiveTool(t); });  // ağaç sinyal içindeyken yenilenmesin
        }
    }
    if (idx == m_selectedOp) return;
    m_selectedOp = idx;
    if (idx >= 0 && !m_featSel.empty()) {
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        const QSignalBlocker b(m_featTree);
        m_featTree->clearSelection();
    }
    refreshOverlay();
    updateInfo();
}

void MainWindow::onFeatureTreeSelection() {
    std::vector<char> fs(m_features.size(), 0);
    for (QTreeWidgetItem *it : m_featTree->selectedItems())
        if (it->data(0, kRoleFeat).isValid()) {
            const int f = it->data(0, kRoleFeat).toInt();
            if (f >= 0 && f < static_cast<int>(fs.size())) fs[static_cast<size_t>(f)] = 1;
        }
    if (fs == m_featSel) return;
    m_featSel = fs;
    if (m_selectedOp >= 0) {
        m_selectedOp = -1;
        const QSignalBlocker b(m_tree);
        m_tree->clearSelection();
    }
    refreshOverlay();
    updateInfo();
}

void MainWindow::updateFeatureSelectionInTree() {
    if (m_featTree) {
        const QSignalBlocker block(m_featTree);
        for (QTreeWidgetItemIterator it(m_featTree); *it; ++it) {
            const QVariant v = (*it)->data(0, kRoleFeat);
            if (!v.isValid()) continue;
            const int f = v.toInt();
            (*it)->setSelected(f >= 0 && f < static_cast<int>(m_featSel.size()) && m_featSel[static_cast<size_t>(f)]);
        }
    }
    {
        const QSignalBlocker block(m_tree);
        m_tree->clearSelection();
    }
    m_selectedOp = -1;
    updateInfo();
}

void MainWindow::selectFeatureTypes(std::initializer_list<int> types) {
    for (size_t k = 0; k < m_features.size(); ++k) {
        bool on = false;
        for (int t : types) on = on || m_features[k].type == t;
        m_featSel[k] = on;
    }
    updateFeatureSelectionInTree();
    refreshOverlay();
}

void MainWindow::showFeatureMenu(const QPoint &globalPos) {
    QMenu menu(this);
    const std::vector<int> sel = selectedFeatures();
    QMenu *sub = menu.addMenu(strategyIcon(Pic::Pocket, 32), sel.empty() ? QStringLiteral("İşlem ekle (unsur seçilmedi: tüm parça)")
                                                                          : QStringLiteral("Seçili %1 unsura işlem ekle").arg(sel.size()));
    populateStrategyMenu(sub, nullptr);
    menu.addAction(cmdIcon(Cmd::FeatGroupHoles), QStringLiteral("Delikleri programla (otomatik)"), this, &MainWindow::onAutoDrillHoles);
    menu.addSeparator();
    menu.addAction(cmdIcon(Cmd::FeatHole), QStringLiteral("Tüm delikleri seç"), this, [this] { selectFeatureTypes({Feature::Hole}); });
    menu.addAction(cmdIcon(Cmd::ClearSel), QStringLiteral("Seçimi temizle"), this, [this] {
        std::fill(m_featSel.begin(), m_featSel.end(), 0);
        updateFeatureSelectionInTree();
        refreshOverlay();
    });
    menu.exec(globalPos);
}

// ---- Takım seçimi (önce takım, sonra strateji) ----
void MainWindow::setActiveTool(int number) {
    if (number == m_activeTool) return;
    m_activeTool = number;
    refreshTree();
    if (number > 0)
        statusBar()->showMessage(QStringLiteral("Seçili takım: %1. Eklenen stratejiler bu takımın altına gelir.").arg(toolLabel(m_tools, number)), 8000);
    else
        statusBar()->showMessage(QStringLiteral("Takım seçimi otomatik: her strateji için uygun takım önerilir."), 6000);
}

void MainWindow::pickToolFromStore() {
    std::map<int, QString> used;
    auto use = [&](int n) {
        if (const Tool *t = m_tools.find(n)) used[n] = t->name;
    };
    for (const Operation &o : m_ops) use(o.p.toolNumber);
    if (m_activeTool > 0) use(m_activeTool);
    ToolLibraryDialog dlg(m_tools, this, ToolLibraryDialog::Mode::Select);
    dlg.setMachine(m_material, m_maxRpm, kAtcPockets);
    dlg.setProgramTools(used);
    if (dlg.exec() != QDialog::Accepted || dlg.assignedNumber() <= 0) return;
    const Tool *src = m_tools.find(dlg.selectedNumber());
    if (!src) return;
    Tool t = *src;
    t.number = dlg.assignedNumber();
    t.offset = 0;
    t.pocket = 0;
    auto &v = m_tools.tools;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Tool &o) { return o.number == t.number; }), v.end());
    v.push_back(t);
    for (Operation &o : m_ops)
        if (o.p.toolNumber == t.number) o.dirty = true;
    m_activeTool = 0;
    setActiveTool(t.number);
}

// ---- NC KOD ----
void MainWindow::onGcodePreview() {
    if (!m_ncView) return;
    if (m_ops.empty()) {
        m_ncView->clear();
        m_ncInfo->setText(QStringLiteral("İşlem yok. İŞLEME sekmesinden takım seçip strateji ekleyin."));
        return;
    }
    const QString base = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
    QString code;
    QStringList warnings;
    if (!generateGcode(code, warnings, base)) {
        m_ncInfo->setText(QStringLiteral("Hesap iptal edildi."));
        return;
    }
    m_ncView->setPlainText(code);
    refreshTree();
    std::vector<const Operation *> list;
    for (const auto &o : m_ops) list.push_back(&o);
    QString info = QStringLiteral("<b>%1 satır</b> · %2 işlem · süre %3")
                       .arg(code.count('\n'))
                       .arg(m_ops.size())
                       .arg(formatDuration(estimateProgramSeconds(list, m_machine)));
    if (!warnings.isEmpty())
        info += QStringLiteral("<br><span style='color:#c05000'><b>Uyarılar:</b><br>• %1</span>").arg(warnings.join(QStringLiteral("<br>• ")));
    m_ncInfo->setText(info);
    m_ncDock->show();
    m_ncDock->raise();
}

void MainWindow::onPostSettings() {
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("NC Kod Seçenekleri (Mitsubishi M80)"));
    dlg.setWindowIcon(cmdIcon(Cmd::SaveGcode));
    auto *form = new QFormLayout(&dlg);
    auto *pic = new QLabel;
    pic->setPixmap(cmdIcon(Cmd::SaveGcode).pixmap(48, 48));
    form->addRow(pic, new QLabel(QStringLiteral("G kodu çıkışının ayarları.\nDeğerler bir sonraki açılışta da geçerli kalır.")));
    auto *tolSpin = new QDoubleSpinBox;
    tolSpin->setDecimals(3);
    tolSpin->setRange(0, 0.1);
    tolSpin->setSingleStep(0.005);
    tolSpin->setValue(m_postTolerance);
    tolSpin->setSuffix(QStringLiteral(" mm"));
    tolSpin->setSpecialValueText(QStringLiteral("Kapalı (her nokta)"));
    tolSpin->setToolTip(QStringLiteral("Aynı doğrudaki noktalar tek G1'de birleşir, yaya oturanlar G2/G3 olur.\n"
                                       "Yol, hesaplanan noktalardan en fazla bu kadar sapar. EdgeCAM postunda da 0.01 mm."));
    form->addRow(QStringLiteral("G-code toleransı"), tolSpin);
    auto *arcChk = new QCheckBox(QStringLiteral("Yayları G2/G3 olarak yaz"));
    arcChk->setChecked(m_postArcs);
    form->addRow(QString(), arcChk);
    auto *hsChk = new QCheckBox(QStringLiteral("Yüksek hız modu (G5 P10000)"));
    hsChk->setChecked(m_postHighSpeed);
    hsChk->setToolTip(QStringLiteral("Mitsubishi M80 yüksek hızlı yüksek hassasiyet kontrolü. Takım değişiminden sonra açılır, değişimden önce G5 P0 ile kapanır.\n"
                                     "Makinenizde bu opsiyon yoksa alarm verir; emin değilseniz kapalı bırakın."));
    form->addRow(QString(), hsChk);
    auto *a4 = new QLabel(QStringLiteral("<b>4. eksen (A)</b>"));
    form->addRow(a4);
    auto *clampChk = new QCheckBox(QStringLiteral("A freni: endeksli işlemde sık, dönmeden önce bırak"));
    clampChk->setChecked(m_postAClamp);
    clampChk->setToolTip(QStringLiteral("Döner tablanın fren (kelepçe) M kodları. Makinenizin kılavuzundaki kodları girin; yoksa kapalı bırakın."));
    form->addRow(QString(), clampChk);
    auto *clampOn = new QLineEdit(m_postAClampOn), *clampOff = new QLineEdit(m_postAClampOff);
    auto *clampRow = new QHBoxLayout;
    clampRow->addWidget(new QLabel(QStringLiteral("Sık")));
    clampRow->addWidget(clampOn);
    clampRow->addWidget(new QLabel(QStringLiteral("Bırak")));
    clampRow->addWidget(clampOff);
    form->addRow(QStringLiteral("Fren kodları"), clampRow);
    auto *invChk = new QCheckBox(QStringLiteral("Sürekli A hareketinde G93 ters zaman ilerlemesi"));
    invChk->setChecked(m_postInverseTime);
    invChk->setToolTip(QStringLiteral("M80'de G93: her blok F = 1/süre (dk). A ve XYZ birlikte tam hesaplanan sürede biter, yüzey hızı sabit kalır.\n"
                                      "Kapalıysa G94 ile her blokta düzeltilmiş F yazılır (her kontrolde çalışır)."));
    form->addRow(QString(), invChk);
    auto *shopEdit = new QLineEdit(m_shopName);
    shopEdit->setPlaceholderText(QStringLiteral("Program başlığına yazılır (boş bırakılabilir)"));
    form->addRow(QStringLiteral("Firma adı"), shopEdit);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);
    if (dlg.exec() != QDialog::Accepted) return;
    m_postTolerance = tolSpin->value();
    m_postArcs = arcChk->isChecked();
    m_postHighSpeed = hsChk->isChecked();
    m_postAClamp = clampChk->isChecked();
    m_postAClampOn = clampOn->text().trimmed().toUpper();
    m_postAClampOff = clampOff->text().trimmed().toUpper();
    m_postInverseTime = invChk->isChecked();
    m_shopName = shopEdit->text();
    QSettings st;
    st.setValue(QStringLiteral("post/tolerance"), m_postTolerance);
    st.setValue(QStringLiteral("post/arcs"), m_postArcs);
    st.setValue(QStringLiteral("post/highSpeed"), m_postHighSpeed);
    st.setValue(QStringLiteral("post/aClamp"), m_postAClamp);
    st.setValue(QStringLiteral("post/aClampOn"), m_postAClampOn);
    st.setValue(QStringLiteral("post/aClampOff"), m_postAClampOff);
    st.setValue(QStringLiteral("post/inverseTime"), m_postInverseTime);
    st.setValue(QStringLiteral("post/shopName"), m_shopName);
    if (!m_ncView->toPlainText().isEmpty()) onGcodePreview();
}

void MainWindow::onJobReport() {
    const Bounds mb = modelBounds();
    std::vector<const Operation *> list;
    for (const auto &o : m_ops) list.push_back(&o);
    auto v3 = [](const QVector3D &v) { return QStringLiteral("%1 × %2 × %3 mm").arg(v.x(), 0, 'f', 1).arg(v.y(), 0, 'f', 1).arg(v.z(), 0, 'f', 1); };
    QString h = QStringLiteral("<h2>Güncel İş Raporu</h2><table cellpadding=3>");
    h += QStringLiteral("<tr><td><b>Parça</b></td><td>%1</td></tr>").arg(m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("-") : m_drawing.name) : m_mesh.name);
    if (mb.valid) {
        h += QStringLiteral("<tr><td><b>Model</b></td><td>%1</td></tr>").arg(v3(mb.size()));
        h += QStringLiteral("<tr><td><b>Kütük</b></td><td>%1</td></tr>").arg(v3(m_stock.box(mb).size()));
    }
    h += QStringLiteral("<tr><td><b>G54</b></td><td>%1</td></tr>").arg(originDescription());
    h += QStringLiteral("<tr><td><b>Malzeme</b></td><td>%1</td></tr>").arg(materialNames().value(static_cast<int>(m_material)));
    h += QStringLiteral("<tr><td><b>Tezgah</b></td><td>%1 · Mitsubishi M80</td></tr>").arg(m_machine.name);
    if (!m_ops.empty()) h += QStringLiteral("<tr><td><b>Toplam süre</b></td><td>%1</td></tr>").arg(formatDuration(estimateProgramSeconds(list, m_machine)));
    h += QStringLiteral("</table><h3>Takım listesi</h3><table border=1 cellspacing=0 cellpadding=3><tr><th>T</th><th>Takım</th><th>Taşma</th></tr>");
    std::vector<int> used;
    for (const auto &o : m_ops)
        if (std::find(used.begin(), used.end(), o.p.toolNumber) == used.end()) used.push_back(o.p.toolNumber);
    for (int t : used) {
        double stick = 0;
        for (const Tool &tl : m_tools.tools)
            if (tl.number == t) stick = tl.stickout;
        h += QStringLiteral("<tr><td>T%1</td><td>%2</td><td>%3 mm</td></tr>").arg(t).arg(toolLabel(m_tools, t)).arg(stick, 0, 'f', 0);
    }
    h += QStringLiteral("</table><h3>İşlemler</h3><table border=1 cellspacing=0 cellpadding=3><tr><th>#</th><th>İşlem</th><th>T</th><th>Durum</th></tr>");
    for (size_t i = 0; i < m_ops.size(); ++i) {
        const Operation &o = m_ops[i];
        h += QStringLiteral("<tr><td>%1</td><td>%2</td><td>T%3</td><td>%4</td></tr>")
                 .arg(i + 1)
                 .arg(o.name)
                 .arg(o.p.toolNumber)
                 .arg(o.dirty ? QStringLiteral("hesaplanmadı") : o.warnings.isEmpty() ? QStringLiteral("hazır") : o.warnings.join(QStringLiteral("<br>")));
    }
    h += QStringLiteral("</table>");
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Güncel İş Raporu"));
    dlg.resize(640, 560);
    auto *v = new QVBoxLayout(&dlg);
    auto *tb = new QTextBrowser;
    tb->setHtml(h);
    v->addWidget(tb);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    QPushButton *copy = bb->addButton(QStringLiteral("Panoya kopyala"), QDialogButtonBox::ActionRole);
    connect(copy, &QPushButton::clicked, &dlg, [tb] { QApplication::clipboard()->setText(tb->toPlainText()); });
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);
    dlg.exec();
}

void MainWindow::onCheckResults() {
    QStringList res;
    const Bounds mb = modelBounds();
    if (mb.valid) {
        const QString fit = m_stock.checkFits(mb, m_machine);
        if (!fit.isEmpty()) res << QStringLiteral("Kütük: ") + fit;
    }
    std::vector<const Operation *> list;
    for (const auto &o : m_ops) list.push_back(&o);
    res << checkMachineTravel(list, m_tools, m_machine);
    for (size_t i = 0; i < m_ops.size(); ++i) {
        if (m_ops[i].dirty) res << QStringLiteral("%1. %2: hesaplanmadı").arg(i + 1).arg(m_ops[i].name);
        for (const QString &w : m_ops[i].warnings) res << QStringLiteral("%1. %2: %3").arg(i + 1).arg(m_ops[i].name, w);
    }
    m_ncInfo->setText(res.isEmpty() ? QStringLiteral("<span style='color:#2a8a3a'><b>Kontrol tamam:</b> strok, tutucu ve işlem kontrollerinde sorun yok.</span>")
                                    : QStringLiteral("<span style='color:#c05000'><b>Kontrol sonuçları (%1):</b><br>• %2</span>")
                                          .arg(res.size())
                                          .arg(res.join(QStringLiteral("<br>• "))));
    m_ncDock->show();
    m_ncDock->raise();
}

// ---- Temalar ----
QMenu *MainWindow::makeThemeMenu() {
    auto *menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        const auto &list = themes();
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            QAction *a = menu->addAction(themeSwatch(list[size_t(i)]), list[size_t(i)].name, this, [this, i] { applyTheme(i); });
            a->setToolTip(list[size_t(i)].description);
            a->setCheckable(true);
            a->setChecked(i == m_theme);
        }
    });
    return menu;
}

void MainWindow::applyTheme(int index) {
    const auto &list = themes();
    if (index < 0 || index >= static_cast<int>(list.size())) index = 0;
    m_theme = index;
    const Theme &t = list[size_t(index)];
    applyAppTheme(t);
    m_ribbon->setColors(t.ribbon);
    if (m_ncHighlighter) static_cast<NcHighlighter *>(m_ncHighlighter)->setDark(t.dark);
    QSettings().setValue(QStringLiteral("ui/theme"), index);
    // Panellerin palette() başvurulu stilleri yeni renklerle yeniden çizilsin
    for (QWidget *w : findChildren<QWidget *>())
        if (!w->styleSheet().isEmpty()) w->setStyleSheet(w->styleSheet());
    statusBar()->showMessage(QStringLiteral("Tema: %1").arg(t.name), 3000);
}
