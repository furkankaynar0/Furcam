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
#include <algorithm>
#include <cmath>

namespace {
constexpr int kSliderMax = 10000;
}

struct MillMachineHolder {
    machine::MillMachine m;
};

void MainWindow::buildSimBar() {
    m_simBar = new QWidget(this);
    m_simBar->setObjectName(QStringLiteral("simBar"));
    auto *h = new QHBoxLayout(m_simBar);
    h->setContentsMargins(8, 4, 8, 4);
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
    for (int i = 0; i <= lastOp; ++i) list.push_back(&m_ops[static_cast<size_t>(i)]);
    const Bounds sb = m_stock.box(modelBounds());
    const double area = std::max(1.0, double(sb.size().x()) * double(sb.size().y()));
    res = std::clamp(std::sqrt(area / 1.0e6), 0.2, 2.0);
    return true;
}

void MainWindow::onSimulate(bool uptoSelected) {
    if (m_simRunning) return;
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
    const double s = m_player->position() + speed * dt;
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
    onSimulate(false);
    if (!m_player) return;
    simSetPlaying(false);
    simSeek(m_player->totalLength() * std::clamp(fraction, 0.0, 1.0), true);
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
