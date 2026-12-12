// Simülasyon oynatma: takım + tutucu yol boyunca hareket eder, ham parça kademeli işlenir.
#include "MainWindow.h"
#include "Simulation.h"
#include "ToolMesh.h"
#include "Viewer.h"

#include <QComboBox>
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
    QToolButton *close = btn(QStyle::SP_DialogCloseButton, QStringLiteral("Simülasyonu kapat, modele dön"));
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
    m_simLabel->setText(QStringLiteral("%1. %2  |  %3  |  X%4 Y%5 Z%6  |  %%7")
                            .arg(m_player->currentOpIndex() + 1)
                            .arg(m_player->currentOpName())
                            .arg(t ? QStringLiteral("T%1 Ø%2").arg(t->number).arg(t->diameter, 0, 'g', 4) : QStringLiteral("takım yok"))
                            .arg(p.x(), 0, 'f', 1)
                            .arg(p.y(), 0, 'f', 1)
                            .arg(p.z(), 0, 'f', 1)
                            .arg(f * 100, 0, 'f', 1));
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
}

void MainWindow::simulateDemo(double fraction) {
    onSimulate(false);
    if (!m_player) return;
    simSetPlaying(false);
    simSeek(m_player->totalLength() * std::clamp(fraction, 0.0, 1.0), true);
}
