#include <atomic>
#include <QThread>
#include <QProgressDialog>
#include <QEventLoop>
#include "NcCheckDialog.h"
#include "RotarySim.h"
// Simülasyon oynatma: takım + tutucu yol boyunca hareket eder, ham parça kademeli işlenir.
#include "MainWindow.h"
#include "MachineStage.h"
#include "MillSim.h"
#include "Checks.h"
#include "Simulation.h"
#include "SimUi.h"
#include "Theme.h"
#include "ToolMesh.h"
#include "Viewer.h"

#include <QComboBox>
#include <QSettings>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QSlider>
#include <QStatusBar>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QTableView>
#include <QHeaderView>
#include <QDockWidget>
#include <QCheckBox>
#include <QAbstractTableModel>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kSliderMax = 10000;
}

// Simülasyonda güncel işlemin hareketleri (G54'e göre): sıra, tip, X Y Z, ilerleme yüzdesi
class SimMovesModel : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;
    void setMoves(const std::vector<Move> *moves, QVector3D origin) {
        beginResetModel();
        m_copy = moves ? *moves : std::vector<Move>{};  // kopya: işlem sonradan değişse de güvenli
        m_moves = moves ? &m_copy : nullptr;
        m_origin = origin;
        endResetModel();
    }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() || !m_moves ? 0 : int(m_moves->size()); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : 6; }
    QVariant headerData(int section, Qt::Orientation o, int role) const override {
        if (role != Qt::DisplayRole) return {};
        if (o == Qt::Vertical) return section + 1;
        static const char *names[] = {"Tip", "X (G54)", "Y (G54)", "Z (G54)", "İlerleme %", "Uzunluk"};
        return QString::fromUtf8(names[section]);
    }
    QVariant data(const QModelIndex &ix, int role) const override {
        if (!m_moves || !ix.isValid() || ix.row() >= int(m_moves->size())) return {};
        const Move &m = (*m_moves)[size_t(ix.row())];
        if (role == Qt::ForegroundRole && m.type == Move::Rapid) return QColor(220, 60, 60);
        if (role == Qt::TextAlignmentRole) return int(ix.column() == 0 ? Qt::AlignLeft | Qt::AlignVCenter : Qt::AlignRight | Qt::AlignVCenter);
        if (role != Qt::DisplayRole) return {};
        const QVector3D q = m.p - m_origin;
        switch (ix.column()) {
        case 0: return m.type == Move::Rapid ? QStringLiteral("G0 hızlı") : m.type == Move::Plunge ? QStringLiteral("G1 dalış") : QStringLiteral("G1 kesme");
        case 1: return QString::number(q.x(), 'f', 3);
        case 2: return QString::number(q.y(), 'f', 3);
        case 3: return QString::number(q.z(), 'f', 3);
        case 4: return m.type == Move::Rapid ? QString() : QString::number(m.feedPct, 'f', 0);
        case 5: return ix.row() == 0 ? QString() : QString::number(((*m_moves)[size_t(ix.row())].p - (*m_moves)[size_t(ix.row() - 1)].p).length(), 'f', 3);
        }
        return {};
    }

private:
    std::vector<Move> m_copy;
    const std::vector<Move> *m_moves = nullptr;
    QVector3D m_origin;
};

void MainWindow::buildSimBar() {
    m_simBar = new QWidget(this);
    m_simBar->setObjectName(QStringLiteral("simBar"));
    auto *h = new QHBoxLayout(m_simBar);
    h->setContentsMargins(12, 6, 10, 6);
    h->setSpacing(6);
    const auto add = [h](const QString &icon, const QString &tip) {
        QToolButton *b = simButton(icon, tip);
        h->addWidget(b);
        return b;
    };
    QToolButton *first = add(QStringLiteral("skip-back"), QStringLiteral("Baştan"));
    QToolButton *prevOp = add(QStringLiteral("chevron-left"), QStringLiteral("Bir önceki işlemin başına git"));
    m_simPlayBtn = simPlayButton();
    m_simPlayBtn->setToolTip(QStringLiteral("Başlat / Durdur (Boşluk)"));
    m_simPlayBtn->setShortcut(Qt::Key_Space);
    h->addWidget(m_simPlayBtn);
    QToolButton *nextOp = add(QStringLiteral("chevron-right"), QStringLiteral("Güncel işlemi bitir, sonraki işlemin başına git"));
    QToolButton *last = add(QStringLiteral("skip-forward"), QStringLiteral("Sona git ve sonucu göster (oyma / kalan malzeme renkli)"));
    m_simTime = new QLabel;
    m_simTime->setTextFormat(Qt::RichText);
    m_simTime->setAlignment(Qt::AlignCenter);
    m_simTime->setMinimumWidth(110);
    m_simTime->setToolTip(QStringLiteral("Geçen süre / toplam süre (tahmini işleme süresi)"));
    h->addWidget(m_simTime);
    m_simSlider = new TimeBar;
    m_simSlider->setRange(0, kSliderMax);
    h->addWidget(m_simSlider, 1);
    m_simSpeed = new QComboBox;
    for (auto [txt, v] : {std::pair{"Çok yavaş", 10}, {"Yavaş", 50}, {"Normal", 250}, {"Hızlı", 1500}, {"Çok hızlı", 8000}, {"En hızlı", 40000}})
        m_simSpeed->addItem(QString::fromUtf8(txt), v);
    m_simSpeed->setCurrentIndex(2);
    m_simSpeed->setToolTip(QStringLiteral("Oynatma hızı"));
    h->addSpacing(6);
    h->addWidget(m_simSpeed);
    m_simStopOp = new QCheckBox(QStringLiteral("İşlem sonunda dur"));
    m_simStopOp->setProperty("fcSwitch", true);
    m_simStopOp->setToolTip(QStringLiteral("Oynatma her işlemin sonunda durur (işlem işlem inceleme)"));
    m_simStopOp->setChecked(QSettings().value(QStringLiteral("sim/stopAtOp"), false).toBool());
    h->addSpacing(6);
    h->addWidget(m_simStopOp);
    QToolButton *movesBtn = add(QStringLiteral("list"), QStringLiteral("Hareketler: güncel işlemin hareket listesi (satıra tıklayınca o harekete gider)"));
    QToolButton *close = add(QStringLiteral("x"), QStringLiteral("Simülasyonu kapat, modele dön"));

    // 3B ekranın üstünde görünüm seçimi
    m_simModes = new ModeBar(m_viewer);
    m_simMachineBtn = m_simModes->add(QStringLiteral("Tezgah"), QStringLiteral("Tezgah görünümü: Wellon VMC 1160 tabla, kolon, kafa, takım magazini, mengene ve Akko BT40 tutucu.\n"
                                                                               "Tutucu / iş mili / kafa ile mengene ve tabla çarpışması, strok sınırları kontrol edilir."));
    m_simWholeBtn = m_simModes->add(QStringLiteral("Tüm tezgah"), QStringLiteral("Wellon VMC 1160'ın tamamı: kabin, kapılar ve M80 kumanda. Kabin durur, tabla ve kafa yürür."));
    m_simPanelBtn = m_simModes->add(QStringLiteral("Kumanda"), QStringLiteral("M80 kumandaya yaklaşır: ekranda program satırı ve koordinatlar yürür, tuşlara basılabilir.\n"
                                                                              "Elle hareket ve MDI yalnız tezgahı yürütür, malzeme kesmez."));
    m_simToolBtn = m_simModes->add(QStringLiteral("Takım"), QStringLiteral("Tezgah gizlenir, yalnız parça ve takım görünür"));
    m_simViewMode = !QSettings().value(QStringLiteral("sim/machine"), true).toBool() ? 3 : std::clamp(QSettings().value(QStringLiteral("sim/view"), 0).toInt(), 0, 2);
    m_simSectionBtn = m_simModes->add(QStringLiteral("Kesit"), QStringLiteral("Kesit görünümü: parça bir düzlemle kesilir, kesilen yüz renkli görünür"));
    m_simResultBtn = m_simModes->add(QStringLiteral("Kalan talaş"), QStringLiteral("Sona gider ve sonucu renkli gösterir: oyma kırmızı, kalan malzeme mavi"));
    m_simFineBtn = m_simModes->add(QStringLiteral("Hassas bölge"), QStringLiteral("Parçada bir yere tıklayın: yalnız o bölge yüzde birlik ızgarayla yeniden kesilir.\n"
                                                                                  "Takım izleri, ince kalan malzeme ve küçük dalmalar görünür."));
    auto *finePanel = new QWidget;
    auto *fl = new QHBoxLayout(finePanel);
    fl->setContentsMargins(8, 0, 6, 0);
    m_simFineSize = new QComboBox;
    for (int mm : {5, 10, 20, 40, 80}) m_simFineSize->addItem(QStringLiteral("%1 × %1 mm").arg(mm), mm);
    m_simFineSize->setCurrentIndex(2);
    m_simFineSize->setToolTip(QStringLiteral("Bölgenin boyu. Küçük bölge daha ince hesaplanır: 10 mm'de 0,01 mm"));
    fl->addWidget(m_simFineSize);
    m_simModes->addPanel(finePanel);
    finePanel->hide();
    connect(m_simFineBtn, &QToolButton::toggled, finePanel, [this, finePanel](bool on) {
        finePanel->setVisible(on);
        m_simModes->place();
    });
    connect(m_simFineBtn, &QToolButton::clicked, this, [this](bool on) {
        simSetPlaying(false);
        if (on) statusBar()->showMessage(QStringLiteral("Yakından bakılacak yere tıklayın."), 8000);
        else simFineOff();
    });
    connect(m_simFineSize, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (m_simFineShown) simFineAt(m_simFinePoint);
    });
    auto *secPanel = new QWidget;
    auto *sl = new QHBoxLayout(secPanel);
    sl->setContentsMargins(8, 0, 6, 0);
    sl->setSpacing(6);
    m_secAxis = new QComboBox;
    m_secAxis->addItems({QStringLiteral("Yok"), QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")});
    m_secAxis->setToolTip(QStringLiteral("Kesit düzleminin dik olduğu eksen"));
    m_secSlider = new QSlider(Qt::Horizontal);
    m_secSlider->setRange(0, 1000);
    m_secSlider->setValue(500);
    m_secSlider->setFixedWidth(160);
    m_secSlider->setToolTip(QStringLiteral("Kesit düzleminin konumu (kütük boyunca)"));
    m_secFlip = new QCheckBox(QStringLiteral("Ters"));
    m_secFlip->setProperty("fcSwitch", true);
    m_secFlip->setToolTip(QStringLiteral("Düzlemin diğer yanını göster"));
    sl->addWidget(m_secAxis);
    sl->addWidget(m_secSlider);
    sl->addWidget(m_secFlip);
    m_simVise = new QCheckBox(QStringLiteral("Mengene"));
    makeSwitch(m_simVise);
    m_simVise->setFocusPolicy(Qt::NoFocus);
    m_simVise->setToolTip(QStringLiteral("Açık: mengene (ya da pabuç) çizilir ve çarpışmada kontrol edilir.\n"
                                         "Kapalı: parça mengenesiz görünür, mengeneye çarpma kontrol edilmez. Ölçüler kaybolmaz."));
    auto *viseBox = new QWidget;
    auto *vl = new QHBoxLayout(viseBox);
    vl->setContentsMargins(10, 0, 8, 0);
    vl->addWidget(m_simVise);
    m_simModes->addPanel(viseBox);
    connect(m_simVise, &QCheckBox::toggled, this, &MainWindow::setFixtureShown);
    m_simDoor = new QCheckBox(QStringLiteral("Kapı açık"));
    makeSwitch(m_simDoor);
    m_simDoor->setFocusPolicy(Qt::NoFocus);
    m_simDoor->setChecked(true);
    m_simDoor->setToolTip(QStringLiteral("Tezgahın kapılarını açar, kapatır"));
    auto *doorBox = new QWidget;
    auto *dl = new QHBoxLayout(doorBox);
    dl->setContentsMargins(10, 0, 8, 0);
    dl->addWidget(m_simDoor);
    m_simModes->addPanel(doorBox);
    connect(m_simDoor, &QCheckBox::toggled, this, [this](bool on) { if (m_stage) m_stage->setDoor(on); });
    m_simDivider = new QCheckBox(QStringLiteral("Döner eksen"));
    makeSwitch(m_simDivider);
    m_simDivider->setFocusPolicy(Qt::NoFocus);
    m_simDivider->setChecked(QSettings().value(QStringLiteral("sim/divider"), true).toBool());
    auto *divBox = new QWidget;
    auto *dv = new QHBoxLayout(divBox);
    dv->setContentsMargins(10, 0, 8, 0);
    dv->addWidget(m_simDivider);
    m_simModes->addPanel(divBox);
    connect(m_simDivider, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("sim/divider"), on);
        simShowDivider();
    });
    m_simPath = new QCheckBox(QStringLiteral("Takım yolu"));
    makeSwitch(m_simPath);
    m_simPath->setFocusPolicy(Qt::NoFocus);
    m_simPath->setToolTip(QStringLiteral("Açık: takım yolu çizgileri simülasyonda parçanın üstünde görünür.\nKapalı: yalnız parça, takım ve tezgah görünür."));
    m_simPath->setChecked(QSettings().value(QStringLiteral("sim/path"), true).toBool());
    auto *pathBox = new QWidget;
    auto *pl = new QHBoxLayout(pathBox);
    pl->setContentsMargins(10, 0, 8, 0);
    pl->addWidget(m_simPath);
    m_simModes->addPanel(pathBox);
    connect(m_simPath, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("sim/path"), on);
        if (m_showingSim && !m_simFineShown) refreshOverlay();  // hassas bölgede çizgi zaten yok
    });
    m_simModes->addPanel(secPanel);
    secPanel->hide();
    int mode = 0;
    for (QToolButton *b : {m_simMachineBtn, m_simWholeBtn, m_simPanelBtn, m_simToolBtn}) connect(b, &QToolButton::clicked, this, [this, k = mode++] { simSetView(k); });
    simSetView(m_simViewMode);
    connect(m_simSectionBtn, &QToolButton::clicked, this, [this](bool on) { m_secAxis->setCurrentIndex(on ? 2 : 0); });
    connect(m_secAxis, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, secPanel](int i) {
        m_simSectionBtn->setChecked(i > 0);
        secPanel->setVisible(i > 0);
        m_simModes->place();
    });
    connect(m_simResultBtn, &QToolButton::clicked, this, [this](bool on) {
        simSetPlaying(false);
        if (on) simFinish();
        else if (m_player) simSeek(m_player->position(), true);  // renksiz simülasyona dön
    });
    m_simCard = new SimCard(m_viewer, Qt::BottomLeftCorner);
    connect(prevOp, &QToolButton::clicked, this, [this] { simStep(-1); });
    connect(nextOp, &QToolButton::clicked, this, [this] { simStep(+1); });
    connect(m_simStopOp, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("sim/stopAtOp"), on); });
    connect(m_secAxis, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { applySection(); });
    connect(m_secSlider, &QSlider::valueChanged, this, [this] { applySection(); });
    connect(m_secFlip, &QCheckBox::toggled, this, [this] { applySection(); });
    connect(movesBtn, &QToolButton::clicked, this, [this] {
        if (!m_movesDock) return;
        m_movesDock->show();
        m_movesDock->raise();
        refreshMovesList();
    });

    // Hareket listesi paneli (alt bölge, Bilgi / Takip ile sekmeli)
    m_movesModel = new SimMovesModel(this);
    m_movesView = new QTableView;
    m_movesView->setModel(m_movesModel);
    m_movesView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_movesView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_movesView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_movesView->verticalHeader()->setDefaultSectionSize(20);
    m_movesView->horizontalHeader()->setStretchLastSection(true);
    connect(m_movesView, &QTableView::clicked, this, [this](const QModelIndex &ix) {
        if (!m_player || m_movesOp < 0) return;
        simSetPlaying(false);
        simSeek(m_player->moveStart(m_movesOp, ix.row()), true);
    });
    m_movesDock = new QDockWidget(QStringLiteral("Hareketler"), this);
    m_movesDock->setObjectName(QStringLiteral("movesDock"));
    m_movesDock->setWidget(m_movesView);
    addDockWidget(Qt::BottomDockWidgetArea, m_movesDock);
    m_movesDock->hide();
    m_simBar->hide();

    m_simClock = new QElapsedTimer;
    m_simTimer = new QTimer(this);
    m_simTimer->setInterval(30);
    connect(m_simTimer, &QTimer::timeout, this, &MainWindow::simTick);
    connect(m_simPlayBtn, &QToolButton::clicked, this, [this] {
        if (!m_player) return;
        if (!m_simPlaying && m_player->position() >= m_player->totalLength() - 1e-6) simSeek(0, true);
        simSetPlaying(!m_simPlaying);
    });
    connect(first, &QToolButton::clicked, this, [this] {
        simSetPlaying(false);
        simSeek(0, true);
    });
    connect(last, &QToolButton::clicked, this, [this] {
        simSetPlaying(false);
        simFinish();
    });
    connect(close, &QToolButton::clicked, this, &MainWindow::onShowModel);
    connect(m_simSlider, &QSlider::sliderMoved, this, [this](int v) {
        if (!m_player) return;
        simSeek(m_player->totalLength() * v / kSliderMax, true);
    });
    connect(m_simSlider, &QSlider::sliderPressed, this, [this] { m_simTimer->stop(); });
    connect(m_simSlider, &QSlider::sliderReleased, this, [this] {
        if (m_simPlaying) {
            m_simLastTick = m_simClock->elapsed();
            m_simTimer->start();
        }
    });
}

bool MainWindow::prepareSimOps(bool uptoSelected, std::vector<const Operation *> &list, double &res) {
    if (m_ops.empty()) {
        QMessageBox::information(this, QStringLiteral("Simülasyon"), QStringLiteral("Önce en az bir işlem ekleyin."));
        return false;
    }
    if (!finishBackground()) return false;
    for (auto &op : m_ops)
        if (op.dirty) {
            computeOp(op);
            if (m_lastCancelled) return false;
        }
    list.clear();
    const int lastOp = uptoSelected && m_selectedOp >= 0 ? m_selectedOp : static_cast<int>(m_ops.size()) - 1;
    int skipped4 = 0;
    m_simOpMap.clear();
    for (int i = 0; i <= lastOp; ++i) {
        const Operation &op = m_ops[static_cast<size_t>(i)];
        bool rot = false;
        for (const Move &m : op.path.moves) rot = rot || m.a != 0.f;
        if (rot) {  // 4. eksen işlemleri (A ≠ 0) Z-harita simülasyonunda gösterilemez
            ++skipped4;
            continue;
        }
        list.push_back(&op);
        m_simOpMap.push_back(i);
    }
    if (skipped4) statusBar()->showMessage(QStringLiteral("%1 adet 4. eksen işlemi (A ≠ 0) simülasyonda atlandı.").arg(skipped4), 6000);
    if (list.empty()) {
        QMessageBox::information(this, QStringLiteral("Simülasyon"), QStringLiteral("Simüle edilecek 3 eksen işlemi yok."));
        return false;
    }
    const Bounds sb = m_stock.box(modelBounds());
    const double area = std::max(1.0, double(sb.size().x()) * double(sb.size().y()));
    res = std::clamp(std::sqrt(area / 1.0e6), 0.2, 2.0);
    return true;
}

// 4. eksen işlemi varsa simülasyon radyal (A ekseni çevresinde) modelle yapılır: tüm işlemler aynı kütükte
bool MainWindow::maybeRotarySim(bool uptoSelected, double fraction) {
    if (!m_stock.rotary || m_ops.empty()) return false;
    if (!finishBackground()) return true;
    for (auto &op : m_ops)
        if (op.dirty) {
            computeOp(op);
            if (m_lastCancelled) return true;
        }
    std::vector<const Operation *> list;
    const int lastOp = uptoSelected && m_selectedOp >= 0 ? m_selectedOp : static_cast<int>(m_ops.size()) - 1;
    for (int i = 0; i <= lastOp; ++i) list.push_back(&m_ops[static_cast<size_t>(i)]);
    if (!hasRotaryMoves(list)) return false;
    simClose();
    const MachiningContext ctx = context();
    m_simRunning = true;
    std::atomic<int> progress{0};
    std::atomic<bool> cancel{false};
    SimResult r;
    QElapsedTimer t;
    t.start();
    QThread *worker = QThread::create([&] {
        r = simulateRotary(list, ctx, fraction, [&](double f) {
            progress.store(static_cast<int>(f * 1000));
            return !cancel.load();
        });
    });
    QProgressDialog &dlg = progressDialog();
    dlg.setLabelText(QStringLiteral("4 eksen simülasyonu hesaplanıyor..."));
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
    if (!m_quiet) dlg.show();
    if (!worker->isFinished()) loop.exec();
    worker->wait();
    delete worker;
    timer.stop();
    m_cancelFlag = nullptr;
    dlg.hide();
    m_simRunning = false;
    if (r.cancelled) {
        statusBar()->showMessage(QStringLiteral("Simülasyon iptal edildi."), 5000);
        return true;
    }
    m_viewer->setMesh(r.mesh);
    m_viewer->setStockVisible(false);
    m_viewer->setOverlay({});  // takım yolu çizgileri sonucu örtmesin (Modeli göster ile geri gelir)
    m_showingSim = true;
    updateViewCard();
    statusBar()->showMessage(QStringLiteral("4 eksen simülasyonu tamamlandı (%1 sn): %2, G0 çarpma %3. Simülasyon > Modeli göster ile geri dönün.")
                                 .arg(t.elapsed() / 1000.0, 0, 'f', 1)
                                 .arg(!r.hasModel ? QStringLiteral("model yok") : r.gougeCells > 0 ? QStringLiteral("oyma en fazla %1 mm").arg(r.maxGouge, 0, 'f', 2) : QStringLiteral("oyma yok"))
                                 .arg(r.rapidCollisions > 0 ? QStringLiteral("VAR") : QStringLiteral("yok")));
    QString msg = QStringLiteral("<b>4 eksen simülasyonu</b> (%1 işlem, A ekseni çevresinde)<br><br>").arg(list.size());
    msg += QStringLiteral("Kaldırılan malzeme: %1 cm³<br>").arg(r.removedVolume, 0, 'f', 1);
    if (r.hasModel) {
        if (r.gougeCells > 0)
            msg += QStringLiteral("<span style='color:#d03030'><b>Oyma:</b> en fazla %1 mm (kırmızı alanlar)</span><br>").arg(r.maxGouge, 0, 'f', 2);
        else
            msg += QStringLiteral("<span style='color:#2a9a40'>Modelde oyma yok.</span><br>");
        msg += QStringLiteral("Modelin üstünde kalan en fazla malzeme: %1 mm (mavi alanlar)<br>").arg(r.maxRemaining, 0, 'f', 2);
    }
    if (r.rapidCollisions == 0) msg += QStringLiteral("<span style='color:#2a9a40'>Hızlı hareketlerde malzemeye çarpma yok.</span>");
    else msg += QStringLiteral("<span style='color:#d03030'><b>Uyarı:</b> ") + r.messages.join(QStringLiteral("<br>")) + QStringLiteral("</span>");
    msg += QStringLiteral("<br><br><i>Not: Hesap aralığı %1° x %2 mm. Makinede yine de havada deneyin.</i>").arg(r.gridA, 0, 'f', 2).arg(r.gridX, 0, 'f', 2);
    if (m_quiet) {
        for (const QString &m : r.messages) { logInfo(QStringLiteral("4 eksen sim: ") + m); if (qEnvironmentVariableIsSet("FURCAM_SIMLOG")) fprintf(stderr, "%s\n", qPrintable(m)); }
        return true;
    }
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("4 Eksen Simülasyonu"));
    box.setTextFormat(Qt::RichText);
    box.setText(msg);
    box.setIcon(r.gougeCells > 0 || r.rapidCollisions > 0 ? QMessageBox::Warning : QMessageBox::Information);
    box.exec();
    return true;
}

void MainWindow::onSimulate(bool uptoSelected) {
    if (m_simRunning) return;
    if (maybeRotarySim(uptoSelected)) return;
    std::vector<const Operation *> list;
    double res = 0.5;
    if (!prepareSimOps(uptoSelected, list, res)) return;
    simSetPlaying(false);
    // Oynatmada ızgara biraz daha kaba tutulur (akıcılık için); sonuç ekranı ince ızgarayla ayrıca hesaplanır
    const MachiningContext ctx = context();
    m_player = std::make_unique<SimPlayback>(list, ctx, std::max(res, 0.4));
    m_simUpto = uptoSelected;
    m_simShownTool = nullptr;
    m_viewer->replaceMesh(m_player->stockMesh());
    m_viewer->setStockVisible(false);
    m_showingSim = true;
    if (!m_simPath->isChecked()) refreshOverlay();
    updateViewCard();
    simBuildParts();
    m_simBar->show();
    m_simModes->show();
    simBuildMachine();
    if (simMachineOn()) simApplyMachine(true);
    simSeek(0, true);
    if (m_player->totalLength() <= 0) {
        statusBar()->showMessage(QStringLiteral("Simüle edilecek takım yolu yok."), 5000);
        return;
    }
    simSetPlaying(true);
}

void MainWindow::simSetPlaying(bool on) {
    m_simPlaying = on && m_player;
    if (m_simPlayBtn) setPlayIcon(m_simPlayBtn, m_simPlaying);
    if (m_simMachine) m_simMachine->stopAt = m_simPlaying ? simBlockEnd() : -1;
    if (m_stage && m_stage->attached()) {
        if (m_simPlaying && m_stage->control().manual()) simSeek(m_player->position(), false);  // elle hareketten programın yerine
        m_stage->setRunning(m_simPlaying);
        simSyncStage(true);
    }
    if (m_simPlaying) {
        if (!m_simClock->isValid()) m_simClock->start();
        m_simLastTick = m_simClock->elapsed();
        m_simTimer->start();
    } else if (m_simTimer) {
        m_simTimer->stop();
        if (m_player) {
            m_viewer->replaceMesh(m_player->stockMesh());
            m_simLastMesh = m_simClock->isValid() ? m_simClock->elapsed() : 0;
        }
    }
}

void MainWindow::simTick() {
    if (!m_player || !m_simPlaying) return;
    const qint64 now = m_simClock->elapsed();
    const double dt = std::min(0.2, (now - m_simLastTick) / 1000.0);
    m_simLastTick = now;
    m_simSpin = std::fmod(m_simSpin + dt * (m_player->currentRapid() ? 0.0 : 1440.0), 360.0);  // görsel iş mili dönüşü (derece)
    double speed = m_simSpeed->currentData().toDouble();
    if (m_player->currentRapid()) speed *= 4;  // hızlı hareketler (G00) daha çabuk geçer
    else if (m_stage && m_stage->attached()) speed *= m_stage->feedFactor();  // kumandadaki ilerleme düğmesi
    double s = m_player->position() + speed * dt;
    if (m_simMachine && m_simMachine->stopAt >= 0 && s >= m_simMachine->stopAt && m_simMachine->stopAt < m_player->totalLength() - 1e-6) {
        const double e = m_simMachine->stopAt;  // tek blok: satırın sonunda durur
        simSetPlaying(false);
        simSeek(e, true);
        return;
    }
    if (m_simStopOp && m_simStopOp->isChecked()) {
        const double e = m_player->opEnd(m_player->currentOpIndex());
        if (e >= 0 && m_player->position() < e - 1e-6 && s >= e - 1e-6 && e < m_player->totalLength() - 1e-6) {
            simSetPlaying(false);
            simSeek(e, true);
            statusBar()->showMessage(QStringLiteral("İşlem bitti: %1").arg(m_player->currentOpName()), 4000);
            return;
        }
    }
    if (s >= m_player->totalLength()) {
        simSetPlaying(false);
        simFinish();
        return;
    }
    simSeek(s, false);
}

void MainWindow::simSeek(double s, bool forceMesh) {
    if (!m_player) return;
    simFineReset();
    m_player->seek(s);
    if (m_simResultBtn) m_simResultBtn->setChecked(false);
    const Tool *t = m_player->currentTool();
    if (t != m_simShownTool) {
        m_simShownTool = t;
        m_viewer->setToolMesh(t ? toolAssemblyMesh(*t) : Mesh());
    }
    m_viewer->setToolPosition(m_player->toolPosition());
    {
        QMatrix4x4 spin;
        spin.rotate(float(-m_simSpin), 0, 0, 1);  // M03: üstten bakışta saat yönü
        m_viewer->setToolTransform(spin);
    }
    if (m_simMachine && m_viewer->partCount() > 0 && t) {
        simPlaceMachine(m_player->toolPosition());
        simSyncStage(forceMesh);
        // soğutma: işlemde açıksa ve takım keserken akar
        const int oi = m_player->currentOpIndex();
        const int op = oi >= 0 && oi < int(m_simOpMap.size()) ? m_simOpMap[size_t(oi)] : -1;
        m_viewer->setPartVisible(machine::MillMachine::Coolant, op >= 0 && op < int(m_ops.size()) && m_ops[size_t(op)].p.coolant && !m_player->currentRapid());
    }
    if (!m_simClock->isValid()) m_simClock->start();
    const qint64 now = m_simClock->elapsed();
    if (forceMesh || now - m_simLastMesh > 120) {
        m_viewer->replaceMesh(m_player->stockMesh());
        m_simLastMesh = m_simClock->elapsed();
    }
    simUpdateUi();
}

void MainWindow::simUpdateUi() {
    if (!m_player) return;
    refreshMovesList();
    const double L = m_player->totalLength();
    const double f = L > 0 ? m_player->position() / L : 0;
    if (!m_simSlider->isSliderDown()) {
        QSignalBlocker b(m_simSlider);
        m_simSlider->setValue(static_cast<int>(std::lround(f * kSliderMax)));
    }
    const Tool *t = m_player->currentTool();
    const QVector3D p = m_player->toolPosition();
    setTrackPosition(p, QStringLiteral("Takım ucu · %1. %2%3").arg(m_player->currentOpIndex() + 1).arg(m_player->currentOpName(),
                         t ? QStringLiteral(" · T%1").arg(t->number) : QString()));
    const double sec = m_simSlider->secondsAt(f * kSliderMax), total = m_simSlider->totalSeconds();
    m_simTime->setText(QStringLiteral("<b>%1</b> <span style='color:%3'>/ %2</span>").arg(simClock(sec), simClock(total), currentTheme().ribbon.dim.name()));
    const Bounds mb = modelBounds();
    const QVector3D q = p - (mb.valid ? m_stock.originPoint(mb) : QVector3D());
    const auto n = [](float v) { return QString::number(double(v), 'f', 2); };
    const int si = m_player->currentOpIndex();
    const int oi = si >= 0 && si < int(m_simOpMap.size()) ? m_simOpMap[size_t(si)] : -1;
    QList<QPair<QString, QString>> rows = {{QStringLiteral("Şu an"), QStringLiteral("%1. %2").arg(oi >= 0 ? oi + 1 : si + 1).arg(m_player->currentOpName())},
                                           {QStringLiteral("Takım"), t ? QStringLiteral("T%1 Ø%2 %3").arg(t->number).arg(t->diameter, 0, 'g', 4).arg(toolTypeName(t->type)) : QStringLiteral("yok")},
                                           {QStringLiteral("Konum"), QStringLiteral("X %1  Y %2  Z %3").arg(n(q.x()), n(q.y()), n(q.z()))}};
    if (oi >= 0 && oi < int(m_ops.size())) {
        const OpParams &op = m_ops[size_t(oi)].p;
        rows.push_back({QStringLiteral("Hız"), m_player->currentRapid() ? QStringLiteral("S%1  hızlı hareket").arg(op.rpm) : QStringLiteral("S%1  F%2").arg(op.rpm).arg(op.feed, 0, 'f', 0)});
    }
    SimCard::State state = SimCard::Plain;
    QString title = QStringLiteral("Simülasyon");
    if (m_simMachine && t && simMachineOn()) {
        const QStringList hits = machine::millHits(m_simMachine->m, p, *t);
        rows.push_back({QStringLiteral("Tutucu"), QString::fromLatin1(akkoHolderFor(*t).code)});
        if (m_setups[size_t(m_setup)].fixture.hidden) rows.push_back({QStringLiteral("Mengene"), QStringLiteral("Kapalı, kontrol edilmiyor")});
        for (const QString &hit : hits) rows.push_back({QStringLiteral("Dikkat"), hit});
        state = hits.isEmpty() ? SimCard::Good : SimCard::Bad;
        title = hits.isEmpty() ? QStringLiteral("Bu konumda çarpışma yok") : QStringLiteral("Çarpışma var");
    }
    m_simCard->setInfo(state, title, rows);
}

// Zaman çubuğunun parçaları: her işlem yol uzunluğu kadar yer kaplar, süresi tahmini işleme süresidir
void MainWindow::simBuildParts() {
    std::vector<TimeBar::Part> parts;
    const double L = m_player ? m_player->totalLength() : 0;
    for (int i = 0; L > 0 && i < m_player->opCount() && i < int(m_simOpMap.size()); ++i) {
        const double a = m_player->opStart(i), b = m_player->opEnd(i);
        const int oi = m_simOpMap[size_t(i)];
        if (a < 0 || b <= a || oi < 0 || oi >= int(m_ops.size())) continue;
        const Operation &op = m_ops[size_t(oi)];
        TimeBar::Part q;
        q.from = parts.empty() ? 0 : parts.back().to;
        q.to = int(std::lround(b / L * kSliderMax));
        q.number = QString::number(oi + 1);
        q.name = op.name;
        q.seconds = estimateSeconds(op.path, op.p, m_machine);
        parts.push_back(q);
    }
    m_simSlider->setParts(std::move(parts));
}

void MainWindow::simBuildMachine() {
    const machine::Fixture &f = m_setups[size_t(m_setup)].fixture;
    m_simMachine = std::make_shared<MillMachineHolder>();
    m_simMachine->m = machine::buildMill(context().stock, f);
    m_simMachine->m.travelX = m_machine.travelX;
    m_simMachine->m.travelY = m_machine.travelY;
    const QSignalBlocker block(m_simVise);
    m_simVise->setChecked(!f.hidden && f.kind != machine::Fixture::None);
}

void MainWindow::setFixtureShown(bool on) {
    machine::Fixture &f = m_setups[size_t(m_setup)].fixture;
    f.hidden = !on;
    if (on && f.kind == machine::Fixture::None) f.kind = machine::Fixture::Auto;
    if (!m_player || !m_simMachine) return;
    simBuildMachine();
    if (simMachineOn()) simApplyMachine(true, true);
    simSeek(m_player->position(), false);
}

void MainWindow::simApplyMachine(bool on, bool keepView) {
    if (on && m_simMachine) {
        simBuildStage();
        if (m_stage->ok()) m_stage->attach(m_simMachine->m.parts);
        else m_viewer->setParts(m_simMachine->m.parts);
        {
            Viewer::Real R;
            const Bounds sb = context().stock;
            const QVector3D c = m_simMachine->m.tableCenter;
            R.kind = 1, R.stockMin = sb.min, R.stockMax = sb.max;
            R.envMin = c + QVector3D(-1290, -800, -330), R.envMax = c + QVector3D(1290, 640, 1180);
            m_viewer->setReal(R);
        }
        m_viewer->setPartLiquid(machine::MillMachine::Coolant, true);
        m_simGauge = -1;
        m_viewer->setFitBox(m_simMachine->m.fit);
        if (m_stage->attached() && m_player) {
            simPlaceMachine(m_player->toolPosition());
            if (!keepView) {
                simShowStage();
                return;
            }
            simShowDivider();  // mengene takıldı, söküldü: divizörün yeri değişmiş olabilir
            m_stage->setView(MachineStage::View(m_simViewMode), false);
            if (m_simViewMode != 0) simReadProgram();
        }
    } else {
        if (m_stage) m_stage->detach();
        m_viewer->setParts({});
        m_viewer->setFitBox(Bounds());
    }
    if (!keepView) m_viewer->fitAll();
}

QStringList MainWindow::simMachineHits(const std::vector<const Operation *> &list) const {
    // Tüm hareketlerde tezgah çarpışması / strok: her hareketin uçları ve ara noktaları
    QStringList out;
    const MachiningContext ctx = context();
    machine::MillMachine mm = machine::buildMill(ctx.stock, m_setups[size_t(m_setup)].fixture);
    mm.travelX = m_machine.travelX;
    mm.travelY = m_machine.travelY;
    for (const Operation *op : list) {
        const Tool *t = nullptr;
        for (const Tool &tt : m_tools.tools)
            if (tt.number == op->p.toolNumber) t = &tt;
        if (!t) continue;
        const auto &mv = op->path.moves;
        for (size_t i = 0; i < mv.size(); ++i) {
            const int n = i == 0 ? 1 : std::clamp(int((mv[i].p - mv[i - 1].p).length() / 20.0f), 1, 50);
            for (int k = 1; k <= n; ++k) {
                const QVector3D q = i == 0 ? mv[0].p : mv[i - 1].p + (mv[i].p - mv[i - 1].p) * (float(k) / n);
                for (const QString &h : machine::millHits(mm, q, *t)) {
                    const QString line = QStringLiteral("%1: %2").arg(op->name, h);
                    if (!out.contains(line)) out << line;
                }
            }
            if (out.size() > 12) return out;
        }
    }
    return out;
}

void MainWindow::simFinish() {
    if (!m_player) return;
    simSeek(m_player->totalLength(), true);
    // Sonuç: ince ızgarayla renkli simülasyon ve çarpışma raporu; takım son konumunda kalır
    runFullSimulation(m_simUpto);
    if (m_player && m_simResultBtn) m_simResultBtn->setChecked(true);
    simUpdateUi();
}

// Hassas bölge: tıklanan yerin çevresi ince ızgarayla bütün işlemler için yeniden kesilir
void MainWindow::simFineAt(const QVector3D &p) {
    if (!m_player || m_simRunning) return;
    std::vector<const Operation *> list;
    double coarse = 0;
    if (!prepareSimOps(m_simUpto, list, coarse)) return;
    const double size = m_simFineSize->currentData().toDouble();
    const MachiningContext ctx = context();
    simSetPlaying(false);
    m_simRunning = true;
    std::atomic<int> progress{0};
    std::atomic<bool> cancel{false};
    SimResult r;
    QString failure;
    QThread *worker = QThread::create([&] {
        try {
            r = simulateRegion(list, ctx, QPointF(p.x(), p.y()), size, [&](double f) {
                progress = int(f * 1000);
                return !cancel.load();
            });
        } catch (const std::exception &e) {
            failure = QString::fromLocal8Bit(e.what());
        }
    });
    QProgressDialog &dlg = progressDialog();
    dlg.setLabelText(QStringLiteral("Hassas bölge hesaplanıyor..."));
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
    if (!m_quiet) dlg.show();
    if (!worker->isFinished()) loop.exec();
    worker->wait();
    delete worker;
    timer.stop();
    m_cancelFlag = nullptr;
    dlg.hide();
    m_simRunning = false;
    if (!m_simFineShown) m_simFineBtn->setChecked(true);
    if (!failure.isEmpty() || r.cancelled || r.mesh.empty()) {
        statusBar()->showMessage(!failure.isEmpty() ? QStringLiteral("Hassas bölge hesaplanamadı: %1").arg(failure)
                                 : r.cancelled ? QStringLiteral("Hassas bölge iptal edildi.") : QStringLiteral("Burada kütük yok, parçanın üstüne tıklayın."), 6000);
        return;
    }
    m_simFineShown = true;
    m_simFinePoint = p;
    m_simResultBtn->setChecked(false);
    if (m_stage) m_stage->detach();
    m_viewer->setParts({});
    m_viewer->setToolMesh(Mesh());
    m_viewer->setOverlay({});  // yol çizgileri ince izleri örter
    m_viewer->setMesh(r.mesh);
    Bounds b = r.mesh.bounds();
    // Yalnız üst yüzeyin bulunduğu yükseklik ekrana sığar (kütüğün altı değil)
    const auto z = std::minmax_element(r.stock.z.begin(), r.stock.z.end());
    b.min.setZ(std::max(b.min.z(), std::min(*z.first, *z.second - float(size) * 0.1f)));
    b.max.setZ(*z.second);
    m_viewer->setFitBox(b);
    m_viewer->fitAll();
    m_showingSim = true;
    const auto mm = [](double v, int dec) { return QString::number(v, 'f', dec).replace(QLatin1Char('.'), QLatin1Char(',')); };
    QList<QPair<QString, QString>> rows{{QStringLiteral("Bölge"), QStringLiteral("%1 × %1 mm").arg(size)},
                                        {QStringLiteral("Izgara"), QStringLiteral("%1 mm").arg(mm(r.stock.res, 3))}};
    if (r.hasModel) {
        rows.push_back({QStringLiteral("Dalma"), r.gougeCells ? QStringLiteral("en fazla %1 mm (kırmızı)").arg(mm(r.maxGouge, 3)) : QStringLiteral("yok")});
        rows.push_back({QStringLiteral("Kalan"), r.maxRemaining > 0.001 ? QStringLiteral("en fazla %1 mm (mavi)").arg(mm(r.maxRemaining, 3)) : QStringLiteral("yok")});
    }
    m_simCard->setInfo(!r.hasModel ? SimCard::Plain : r.gougeCells ? SimCard::Bad : SimCard::Good, QStringLiteral("Hassas bölge"), rows);
    statusBar()->showMessage(QStringLiteral("Hassas bölge: 0,02 mm'den çok kalan yerler mavi, dalma kırmızı. Bütün parçaya dönmek için Hassas bölge'ye yeniden basın."), 9000);
}

void MainWindow::simFineReset() {
    if (m_simFineBtn && !m_simRunning) m_simFineBtn->setChecked(false);
    if (!m_simFineShown) return;
    m_simFineShown = false;
    if (simMachineOn()) simApplyMachine(true, true);
    else m_viewer->setFitBox(Bounds());
    m_simShownTool = nullptr;  // takım yeniden çizilir
    m_viewer->replaceMesh(m_player->stockMesh());
    refreshOverlay();
    m_viewer->fitAll();
}

void MainWindow::simFineOff() {
    if (m_simFineShown && m_player) simSeek(m_player->position(), true);
}

void MainWindow::simClose() {
    m_simFineShown = false;
    if (m_simFineBtn) m_simFineBtn->setChecked(false);
    simSetPlaying(false);
    m_player.reset();
    m_movesOp = m_movesRow = -1;
    if (m_movesModel) m_movesModel->setMoves(nullptr, {});
    m_viewer->setSection(0, 0);
    if (m_secAxis) {
        m_secAxis->setCurrentIndex(0);  // Kesit ayarları da kapanır
    }
    m_simShownTool = nullptr;
    if (m_simBar) m_simBar->hide();
    if (m_simModes) m_simModes->hide();
    if (m_simCard) m_simCard->hide();
    if (m_simSectionBtn) {
        QSignalBlocker b(m_simSectionBtn);
        m_simSectionBtn->setChecked(false);
    }
    m_viewer->setToolMesh(Mesh());
    m_viewer->setToolTransform(QMatrix4x4());
    if (m_stage) m_stage->detach();
    if (m_viewer->partCount() > 0) {
        m_viewer->setParts({});
        m_viewer->setFitBox(Bounds());
    }
    m_simMachine.reset();
}

void MainWindow::simulateDemo(double fraction) {
    {
        const bool q = m_quiet;
        m_quiet = true;  // ekran görüntüsü: sonuç penceresi açılmaz
        const bool done = maybeRotarySim(false, std::clamp(fraction, 0.0, 1.0));
        m_quiet = q;
        if (done) return;
    }
    if (qEnvironmentVariableIsSet("FURCAM_NOVISE")) setFixtureShown(false);  // ekran görüntüsü: mengenesiz
    onSimulate(false);
    if (!m_player) return;
    simSetPlaying(false);
    simSeek(m_player->totalLength() * std::clamp(fraction, 0.0, 1.0), true);
    // Ekran görüntüsü: FURCAM_STAGE=0-3 tezgah görünümü, FURCAM_PRESS=tuş,tuş kumandaya basar
    if (qEnvironmentVariableIsSet("FURCAM_STAGE")) simSetView(qEnvironmentVariableIntValue("FURCAM_STAGE"));
    if (m_stage)
        for (const QString &c : qEnvironmentVariable("FURCAM_PRESS").split(QLatin1Char(','), Qt::SkipEmptyParts)) m_stage->control().press(c);
    // Ekran görüntüsü: FURCAM_SIMSEC=<eksen 1-3> kesit, FURCAM_SIMMOVES=1 hareket listesi
    if (const int ax = qEnvironmentVariableIntValue("FURCAM_SIMSEC"); ax > 0 && m_secAxis) m_secAxis->setCurrentIndex(std::min(ax, 3));
    if (qEnvironmentVariableIsSet("FURCAM_SIMMOVES") && m_movesDock) {
        m_movesDock->show();
        m_movesDock->raise();
        refreshMovesList();
    }
    // Ekran görüntüsü: FURCAM_SIMFINE=x,y,boy hassas bölge
    if (const QStringList f = qEnvironmentVariable("FURCAM_SIMFINE").split(QLatin1Char(',')); f.size() == 3) {
        const QSignalBlocker block(m_simFineSize);
        m_simFineSize->setCurrentIndex(std::max(0, m_simFineSize->findData(f[2].toInt())));
        simFineAt(QVector3D(f[0].toFloat(), f[1].toFloat(), 0));
    }
    // Tanıtım / ekran görüntüsü: FURCAM_SIMVIEW=close takım çevresine yakınlaştırır
    if (qEnvironmentVariable("FURCAM_SIMVIEW") == QLatin1String("close") && m_player) {
        Bounds b;
        const QVector3D p = m_player->toolPosition();
        const float zr = qEnvironmentVariableIntValue("FURCAM_SIMZOOM") > 0 ? float(qEnvironmentVariableIntValue("FURCAM_SIMZOOM")) : 170.0f;
        b.expand(p - QVector3D(zr, zr, zr * 0.35f));
        b.expand(p + QVector3D(zr, zr, zr * 1.35f));
        m_viewer->setFitBox(b);
        m_viewer->fitAll();
    }
}

// Önceki / sonraki işlemin başına git (işlem işlem oynatma)
void MainWindow::simStep(int dir) {
    if (!m_player) return;
    simSetPlaying(false);
    const int cur = m_player->currentOpIndex();
    const double pos = m_player->position();
    if (dir < 0) {
        // İşlemin ortasındaysa önce kendi başına, baştaysa bir öncekinin başına
        const double st = m_player->opStart(cur);
        int target = cur;
        if (st < 0 || pos <= st + 1e-6) target = cur - 1;
        while (target >= 0 && m_player->opStart(target) < 0) --target;
        simSeek(target < 0 ? 0.0 : m_player->opStart(target), true);
        return;
    }
    int target = cur + 1;
    while (target < m_player->opCount() && m_player->opStart(target) < 0) ++target;
    if (target >= m_player->opCount()) {
        simFinish();
        return;
    }
    simSeek(m_player->opStart(target), false);
}

void MainWindow::applySection() {
    if (!m_secAxis || !m_viewer) return;
    const int ax = m_secAxis->currentIndex();
    const Bounds b = m_stock.box(modelBounds());
    if (ax == 0 || !b.valid) {
        m_viewer->setSection(0, 0);
        return;
    }
    const double f = m_secSlider->value() / 1000.0;
    const double lo = b.min[ax - 1], hi = b.max[ax - 1];
    m_viewer->setSection(ax, lo + (hi - lo) * f, m_secFlip->isChecked());
}

void MainWindow::refreshMovesList() {
    if (!m_movesDock || !m_movesDock->isVisible() || !m_player) return;
    const int op = m_player->currentOpIndex();  // simülasyon listesindeki sıra
    const int oi = op >= 0 && op < int(m_simOpMap.size()) ? m_simOpMap[size_t(op)] : op;
    if (op < 0 || oi < 0 || oi >= int(m_ops.size())) return;
    if (op != m_movesOp) {
        m_movesOp = op;
        m_movesRow = -1;
        const Bounds mb = modelBounds();
        m_movesModel->setMoves(&m_ops[size_t(oi)].path.moves, mb.valid ? m_stock.originPoint(mb) : QVector3D());
        m_movesDock->setWindowTitle(QStringLiteral("Hareketler · %1. %2").arg(oi + 1).arg(m_ops[size_t(oi)].name));
    }
    const int row = m_player->currentMoveIndex();
    if (row != m_movesRow && row >= 0 && row < m_movesModel->rowCount()) {
        m_movesRow = row;
        m_movesView->selectRow(row);
        m_movesView->scrollTo(m_movesModel->index(row, 0), QAbstractItemView::PositionAtCenter);
    }
}

// ============================================================================================
// NC Kontrol: yazılan koddan çizim ve talaş kaldırma
// ============================================================================================
// Okunan kodun etkin bağlamada kaldırdığı talaş. Dönen işlev kendi kopyalarını kullanır, arka planda çalışabilir
std::function<NcMaterialResult(const nc::Program &, const std::function<bool(double)> &)> MainWindow::ncMaterial() const {
    const MachiningContext c = context();
    const bool hasPart = c.model.valid;
    const auto mesh = std::make_shared<Mesh>(m_mesh);
    const auto tools = std::make_shared<ToolLibrary>(m_tools);
    const QVector3D origin = hasPart ? m_stock.originPoint(c.model) : QVector3D();
    return [mesh, tools, c, hasPart, origin](const nc::Program &p, const std::function<bool(double)> &progress) {
        NcMaterialResult r;
        ToolLibrary lib = *tools;
        for (const nc::ToolDef &d : p.toolDefs) {  // dosyanın başındaki takım listesi, projede olmayanlar için
            if (std::any_of(lib.tools.begin(), lib.tools.end(), [&](const Tool &t) { return t.number == d.number; }) || d.diameter <= 0) continue;
            Tool t;
            t.number = d.number;
            t.name = d.name;
            t.diameter = d.diameter;
            t.cornerRadius = std::min(d.corner, d.diameter / 2);
            t.type = d.corner >= d.diameter / 2 - 1e-6 ? ToolType::BallEndMill : d.corner > 0 ? ToolType::BullNose : ToolType::FlatEndMill;
            lib.tools.push_back(t);
        }
        MachiningContext ctx = c;
        ctx.mesh = mesh->empty() ? nullptr : mesh.get();
        ctx.drawing = nullptr;
        ctx.features = nullptr;
        ctx.tools = &lib;
        if (!hasPart) {  // parça açık değil: kesilen alan kadar kütük, üstü Z0
            ctx.stock = p.cutBounds;
            ctx.stock.min -= QVector3D(2, 2, 2);
            ctx.stock.max += QVector3D(2, 2, 0);
            ctx.stock.max.setZ(std::max(0.f, ctx.stock.min.z() + 1));
            ctx.model = ctx.stock;
        }
        std::vector<Operation> ops;
        QStringList skipped;
        for (const nc::ToolUse &u : p.tools) {
            if (u.lastStep <= u.firstStep) continue;
            if (std::none_of(lib.tools.begin(), lib.tools.end(), [&](const Tool &t) { return t.number == u.number; })) {
                const QString n = QStringLiteral("T%1").arg(u.number);
                if (!skipped.contains(n)) skipped << n;
                continue;
            }
            Operation o;
            o.name = QStringLiteral("T%1 (satır %2)").arg(u.number).arg(u.line + 1);
            o.p.toolNumber = u.number;
            bool rotated = false;
            for (size_t i = u.firstStep; i < u.lastStep; ++i) {
                const nc::Step &st = p.steps[i];
                rotated = rotated || std::abs(st.a) > 1e-6f || std::abs(st.a0) > 1e-6f;
                if (o.path.moves.empty() || (o.path.moves.back().p - (st.from + origin)).length() > 1e-3f) {
                    Move m;
                    m.type = Move::Rapid;
                    m.p = st.from + origin;
                    o.path.moves.push_back(m);
                }
                Move m;
                m.type = st.type == nc::Step::Rapid ? Move::Rapid : Move::Feed;
                m.p = st.to + origin;
                o.path.moves.push_back(m);
            }
            if (rotated) {
                r.error = QStringLiteral("Programda A ekseni dönüyor: burada yalnız yol çizilir. Talaş kaldırma için Simülasyon adımını kullanın.");
                return r;
            }
            ops.push_back(std::move(o));
        }
        if (ops.empty()) {
            r.error = QStringLiteral("Programdaki takımların ölçüsü bilinmiyor (%1). Takımları aynı T numarasıyla projeye ekleyin.").arg(skipped.join(QStringLiteral(", ")));
            return r;
        }
        std::vector<const Operation *> list;
        for (const Operation &o : ops) list.push_back(&o);
        const QVector3D sz = ctx.stock.size();
        const double res = std::clamp(std::sqrt(double(sz.x()) * double(sz.y()) / 400000.0), 0.15, 2.0);
        const SimResult sim = simulate(list, ctx, res, 0.35, progress);
        if (sim.cancelled) return r;
        r.ok = true;
        r.mesh = sim.mesh;
        if (sim.maxGouge > 0.15) r.messages << QStringLiteral("Parçaya dalma var: en fazla %1 mm (kırmızı yerler)").arg(sim.maxGouge, 0, 'f', 2);
        if (sim.rapidCollisions) r.messages << QStringLiteral("Hızlı harekette malzemeye çarpma: %1 yerde").arg(sim.rapidCollisions);
        if (sim.shankCollisions) r.messages << QStringLiteral("Takım sapı malzemeye sürtüyor: %1 yerde").arg(sim.shankCollisions);
        if (sim.holderCollisions) r.messages << QStringLiteral("Tutucu malzemeye çarpıyor: %1 yerde").arg(sim.holderCollisions);
        if (!r.messages.isEmpty()) r.messages << sim.messages;
        if (!skipped.isEmpty()) r.messages << QStringLiteral("%1 ölçüsü bilinmediği için hesaba katılmadı").arg(skipped.join(QStringLiteral(", ")));
        return r;
    };
}

NcCheckDialog *MainWindow::openNcCheck(const QString &file) {
    NcCheckSetup s;
    s.dialect = nc::Dialect::Mill;
    s.control = QStringLiteral("Mitsubishi M80");
    s.options.maxRpm = m_maxRpm;
    s.options.rapid = m_machine.rapidXY;
    s.options.toolChangeSec = m_machine.toolChangeSec;
    if (!m_ops.empty())
        for (const Tool &t : m_tools.tools) s.options.knownTools.push_back(t.number);
    s.baseName = m_mesh.empty() ? (m_drawing.empty() ? QStringLiteral("program") : m_drawing.name) : m_mesh.name;
    bool ready = !m_ops.empty();
    for (const auto &o : m_ops) ready = ready && !o.dirty;
    if (ready) {
        QStringList warnings;
        generateGcode(s.code, warnings, s.baseName, false);  // yalnız etkin bağlama: çizim tek konumda anlamlı
    }
    const MachiningContext c = context();
    const bool hasPart = c.model.valid;
    if (hasPart) s.origin = m_stock.originPoint(c.model);
    if (c.aAxis) {
        s.aY = c.aY - double(s.origin.y());
        s.aZ = c.aZ - double(s.origin.z());
    }
    // Pencerenin kendi kopyaları: hesap arka planda sürerken proje değişse de güvenli
    const auto mesh = std::make_shared<Mesh>(m_mesh);
    const auto tools = std::make_shared<ToolLibrary>(m_tools);
    const QVector3D origin = s.origin;
    s.scene = [mesh, c, hasPart, origin](Viewer *v) {
        v->setMesh(*mesh);
        v->setMeshVisible(true);
        v->setOrigin(origin);
        if (hasPart) {
            v->setStock(c.stock);
            v->setStockCylinder(c.stockCyl, 2 * c.stockInnerR);
            v->setStockBody(c.stockBody);
        }
        v->setStockVisible(hasPart);
    };
    s.toolMesh = [tools](int n) {
        for (const Tool &t : tools->tools)
            if (t.number == n) return toolAssemblyMesh(t);
        return Mesh();
    };
    s.material = ncMaterial();
    auto *d = new NcCheckDialog(std::move(s), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    if (!file.isEmpty()) d->openFile(file);
    d->show();
    return d;
}
