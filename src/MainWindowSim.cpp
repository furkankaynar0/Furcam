#include <atomic>
#include <QThread>
#include <QProgressDialog>
#include <QEventLoop>
#include "RotarySim.h"
// Simülasyon oynatma: takım + tutucu yol boyunca hareket eder, ham parça kademeli işlenir.
#include "MainWindow.h"
#include "MillMachine.h"
#include "Simulation.h"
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

struct MillMachineHolder {
    machine::MillMachine m;
};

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
    auto *vbox = new QVBoxLayout(m_simBar);
    vbox->setContentsMargins(8, 4, 8, 4);
    vbox->setSpacing(2);
    auto *h = new QHBoxLayout;
    vbox->addLayout(h);
    auto btn = [&](QStyle::StandardPixmap px, const QString &tip) {
        auto *b = new QToolButton(m_simBar);
        b->setIcon(style()->standardIcon(px));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setIconSize(QSize(22, 22));
        h->addWidget(b);
        return b;
    };
    QToolButton *first = btn(QStyle::SP_MediaSkipBackward, QStringLiteral("Baştan"));
    m_simPlayBtn = btn(QStyle::SP_MediaPlay, QStringLiteral("Başlat / Durdur (Boşluk)"));
    m_simPlayBtn->setShortcut(Qt::Key_Space);
    QToolButton *last = btn(QStyle::SP_MediaSkipForward, QStringLiteral("Sona git ve sonucu göster (oyma / kalan malzeme renkli)"));
    h->addWidget(new QLabel(QStringLiteral("Hız:"), m_simBar));
    m_simSpeed = new QComboBox(m_simBar);
    for (auto [txt, v] : {std::pair{"Çok yavaş", 10}, {"Yavaş", 50}, {"Normal", 250}, {"Hızlı", 1500}, {"Çok hızlı", 8000}, {"En hızlı", 40000}})
        m_simSpeed->addItem(QString::fromUtf8(txt), v);
    m_simSpeed->setCurrentIndex(2);
    m_simSpeed->setToolTip(QStringLiteral("Takımın ekranda ilerleme hızı (mm/sn)"));
    h->addWidget(m_simSpeed);
    m_simSlider = new QSlider(Qt::Horizontal, m_simBar);
    m_simSlider->setRange(0, kSliderMax);
    m_simSlider->setToolTip(QStringLiteral("Simülasyon konumu; sürükleyerek ileri / geri gidin"));
    h->addWidget(m_simSlider, 1);
    m_simLabel = new QLabel(m_simBar);
    m_simLabel->setMinimumWidth(320);
    h->addWidget(m_simLabel);
    m_simMachineBtn = new QToolButton(m_simBar);
    m_simMachineBtn->setText(QStringLiteral("Tezgah"));
    m_simMachineBtn->setCheckable(true);
    m_simMachineBtn->setChecked(QSettings().value(QStringLiteral("sim/machine"), true).toBool());
    m_simMachineBtn->setToolTip(QStringLiteral("Tezgah görünümü: Wellon VMC 1160 tabla, kızak, kolon, kafa, mengene ve Akko BT40 tutucu.\n"
                                               "Tutucu / iş mili / kafa ile mengene ve tabla çarpışması, strok sınırları kontrol edilir."));
    h->insertWidget(h->indexOf(m_simLabel), m_simMachineBtn);
    QToolButton *close = btn(QStyle::SP_DialogCloseButton, QStringLiteral("Simülasyonu kapat, modele dön"));
    // İkinci satır: işlem işlem oynatma, kesit, hareket listesi
    auto *h2 = new QHBoxLayout;
    vbox->addLayout(h2);
    auto btn2 = [&](QStyle::StandardPixmap px, const QString &text, const QString &tip) {
        auto *b = new QToolButton(m_simBar);
        b->setIcon(style()->standardIcon(px));
        b->setText(text);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        h2->addWidget(b);
        return b;
    };
    QToolButton *prevOp = btn2(QStyle::SP_MediaSeekBackward, QStringLiteral("Önceki işlem"), QStringLiteral("Bir önceki işlemin başına git"));
    QToolButton *nextOp = btn2(QStyle::SP_MediaSeekForward, QStringLiteral("Sonraki işlem"), QStringLiteral("Güncel işlemi bitir, sonraki işlemin başına git"));
    m_simStopOp = new QCheckBox(QStringLiteral("İşlem sonunda dur"), m_simBar);
    m_simStopOp->setToolTip(QStringLiteral("Oynatma her işlemin sonunda durur (işlem işlem inceleme)"));
    m_simStopOp->setChecked(QSettings().value(QStringLiteral("sim/stopAtOp"), false).toBool());
    h2->addWidget(m_simStopOp);
    h2->addSpacing(16);
    h2->addWidget(new QLabel(QStringLiteral("Kesit:"), m_simBar));
    m_secAxis = new QComboBox(m_simBar);
    m_secAxis->addItems({QStringLiteral("Yok"), QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")});
    m_secAxis->setToolTip(QStringLiteral("Kesit görünümü: parça bu eksene dik düzlemle kesilir, kesilen yüz renkli görünür"));
    h2->addWidget(m_secAxis);
    m_secSlider = new QSlider(Qt::Horizontal, m_simBar);
    m_secSlider->setRange(0, 1000);
    m_secSlider->setValue(500);
    m_secSlider->setMaximumWidth(220);
    m_secSlider->setToolTip(QStringLiteral("Kesit düzleminin konumu (kütük boyunca)"));
    h2->addWidget(m_secSlider);
    m_secFlip = new QCheckBox(QStringLiteral("Ters"), m_simBar);
    m_secFlip->setToolTip(QStringLiteral("Düzlemin diğer yanını göster"));
    h2->addWidget(m_secFlip);
    h2->addSpacing(16);
    QToolButton *movesBtn = btn2(QStyle::SP_FileDialogDetailedView, QStringLiteral("Hareketler"), QStringLiteral("Güncel işlemin hareket listesi (satıra tıklayınca o harekete gider)"));
    h2->addStretch(1);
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
    connect(m_simMachineBtn, &QToolButton::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("sim/machine"), on);
        simApplyMachine(on);
        if (m_player) simSeek(m_player->position(), false);
    });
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
    msg += QStringLiteral("<br><br><i>Not: Radyal ızgara (0,5° x %1 mm). Makinede yine de havada deneyin.</i>").arg(0.5, 0, 'f', 1);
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
    m_viewer->setMesh(m_player->stockMesh());
    m_viewer->setStockVisible(false);
    m_showingSim = true;
    updateViewCard();
    m_simBar->show();
    m_simMachine = std::make_shared<MillMachineHolder>();
    m_simMachine->m = machine::buildMill(ctx.stock);
    m_simMachine->m.travelX = m_machine.travelX;
    m_simMachine->m.travelY = m_machine.travelY;
    if (m_simMachineBtn->isChecked()) simApplyMachine(true);
    simSeek(0, true);
    if (m_player->totalLength() <= 0) {
        statusBar()->showMessage(QStringLiteral("Simüle edilecek takım yolu yok."), 5000);
        return;
    }
    simSetPlaying(true);
}

void MainWindow::simSetPlaying(bool on) {
    m_simPlaying = on && m_player;
    if (m_simPlayBtn) m_simPlayBtn->setIcon(style()->standardIcon(m_simPlaying ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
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
    double s = m_player->position() + speed * dt;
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
    m_player->seek(s);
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
        const auto xf = machine::millTransforms(m_simMachine->m, m_player->toolPosition(), toolGaugeLength(*t));
        for (int i = 0; i < int(xf.size()); ++i) m_viewer->setPartTransform(i, xf[size_t(i)]);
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
    m_simLabel->setText(QStringLiteral("%1. %2  |  %3  |  X%4 Y%5 Z%6  |  %%7")
                            .arg(m_player->currentOpIndex() + 1)
                            .arg(m_player->currentOpName())
                            .arg(t ? QStringLiteral("T%1 Ø%2").arg(t->number).arg(t->diameter, 0, 'g', 4) : QStringLiteral("takım yok"))
                            .arg(p.x(), 0, 'f', 1)
                            .arg(p.y(), 0, 'f', 1)
                            .arg(p.z(), 0, 'f', 1)
                            .arg(f * 100, 0, 'f', 1));
    if (m_simMachine && t && m_simMachineBtn && m_simMachineBtn->isChecked()) {
        const QStringList hits = machine::millHits(m_simMachine->m, p, *t);
        const AkkoBt40Er &ak = akkoHolderFor(*t);
        m_simLabel->setText(m_simLabel->text() + QStringLiteral("  |  %1").arg(QString::fromLatin1(ak.code)) +
                            (hits.isEmpty() ? QString() : QStringLiteral("  |  ⚠ %1").arg(hits.join(QStringLiteral(", ")))));
        m_simLabel->setStyleSheet(hits.isEmpty() ? QString() : QStringLiteral("color:#e03030;font-weight:bold"));
    } else
        m_simLabel->setStyleSheet(QString());
}

void MainWindow::simApplyMachine(bool on) {
    if (on && m_simMachine) {
        std::vector<Mesh> parts = m_simMachine->m.parts;
        m_viewer->setParts(std::move(parts));
        m_viewer->setFitBox(m_simMachine->m.fit);
    } else {
        m_viewer->setParts({});
        m_viewer->setFitBox(Bounds());
    }
    m_viewer->fitAll();
}

QStringList MainWindow::simMachineHits(const std::vector<const Operation *> &list) const {
    // Tüm hareketlerde tezgah çarpışması / strok: her hareketin uçları ve ara noktaları
    QStringList out;
    const MachiningContext ctx = context();
    machine::MillMachine mm = machine::buildMill(ctx.stock);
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
    simUpdateUi();
}

void MainWindow::simClose() {
    simSetPlaying(false);
    m_player.reset();
    m_movesOp = m_movesRow = -1;
    if (m_movesModel) m_movesModel->setMoves(nullptr, {});
    m_viewer->setSection(0, 0);
    if (m_secAxis) {
        QSignalBlocker b(m_secAxis);
        m_secAxis->setCurrentIndex(0);
    }
    m_simShownTool = nullptr;
    if (m_simBar) m_simBar->hide();
    m_viewer->setToolMesh(Mesh());
    m_viewer->setToolTransform(QMatrix4x4());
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
    onSimulate(false);
    if (!m_player) return;
    simSetPlaying(false);
    simSeek(m_player->totalLength() * std::clamp(fraction, 0.0, 1.0), true);
    // Ekran görüntüsü: FURCAM_SIMSEC=<eksen 1-3> kesit, FURCAM_SIMMOVES=1 hareket listesi
    if (const int ax = qEnvironmentVariableIntValue("FURCAM_SIMSEC"); ax > 0 && m_secAxis) m_secAxis->setCurrentIndex(std::min(ax, 3));
    if (qEnvironmentVariableIsSet("FURCAM_SIMMOVES") && m_movesDock) {
        m_movesDock->show();
        m_movesDock->raise();
        refreshMovesList();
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
