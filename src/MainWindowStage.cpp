// Freze simülasyonunda Wellon VMC 1160 gövdesi ve M80 kumandası: görünüm seçimi, eksenler, canlı ekran, tuşlar.
#include "MachineBody.h"
#include "MachineStage.h"
#include "MainWindow.h"
#include "MillSim.h"
#include "PostM80.h"
#include "SimUi.h"
#include "Simulation.h"
#include "ToolMesh.h"
#include "Viewer.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QSettings>
#include <QToolButton>

namespace {
MachineControl::Setup baseSetup() {
    MachineControl::Setup s;
    s.kind = MachineControl::Mill;
    s.axes = {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z"), QStringLiteral("A")};
    return s;
}
}  // namespace

bool MainWindow::simMachineOn() const { return m_simViewMode != 3; }

void MainWindow::simBuildStage() {
    if (m_stage) return;
    m_stage = new MachineStage(m_viewer, QStringLiteral("wellon"), baseSetup(), this);
    m_stage->hide(QStringLiteral("column"), true, false);
    m_stage->hide(QStringLiteral("base"), false, true);
    m_stage->hide(QStringLiteral("saddle"), false, true);
    m_stage->onInside = [this] { m_viewer->fitAll(); };
    m_stage->onManual = [this] {  // elle hareket: takım ve tezgah yürür, malzeme kesilmez
        if (!m_player) return;
        const Bounds mb = modelBounds();
        MachineControl &c = m_stage->control();
        const QVector3D p = (mb.valid ? m_stock.originPoint(mb) : QVector3D()) + QVector3D(float(c.axis(QStringLiteral("X"))), float(c.axis(QStringLiteral("Y"))), float(c.axis(QStringLiteral("Z"))));
        m_viewer->setToolPosition(p);
        simPlaceMachine(p);
    };
    connect(m_stage, &MachineStage::command, this, [this](const QString &c) {
        if (!m_player) return;
        if (c == QLatin1String("start")) {
            if (m_player->position() >= m_player->totalLength() - 1e-6) simSeek(0, true);
            else if (m_stage->control().manual()) simSeek(m_player->position(), false);  // program yerine dön
            simSetPlaying(true);
        } else {
            simSetPlaying(false);
            if (c == QLatin1String("reset")) simSeek(0, true);
        }
    });
    connect(m_stage, &MachineStage::doorChanged, this, [this](bool open) {
        const QSignalBlocker b(m_simDoor);
        m_simDoor->setChecked(open);
    });
}

// 0 çalışma alanı, 1 tüm tezgah, 2 kumanda, 3 yalnız parça ve takım
void MainWindow::simSetView(int mode) {
    const bool was = simMachineOn();
    m_simViewMode = std::clamp(mode, 0, 3);
    QToolButton *btn[] = {m_simMachineBtn, m_simWholeBtn, m_simPanelBtn, m_simToolBtn};
    for (int i = 0; i < 4; ++i) btn[i]->setChecked(i == m_simViewMode);
    m_simVise->parentWidget()->setVisible(simMachineOn());
    m_simDivider->parentWidget()->setVisible(simMachineOn());
    m_simDoor->parentWidget()->setVisible(m_simViewMode == 1 || m_simViewMode == 2);
    m_simModes->place();
    QSettings().setValue(QStringLiteral("sim/machine"), simMachineOn());
    QSettings().setValue(QStringLiteral("sim/view"), m_simViewMode);
    if (!m_player || !m_simMachine) return;
    if (m_simFineShown) simFineReset();
    if (was != simMachineOn() || (simMachineOn() && !m_stage->attached())) simApplyMachine(simMachineOn());
    else if (simMachineOn()) simShowStage();
    simSeek(m_player->position(), false);
}

// Tabladaki döner eksen (divizör): "Döner eksen" anahtarı takar, söker. Tablanın sağında durur; bağlanan parça ya da
// mengene oraya uzanıyorsa anahtar ne olursa olsun sökülmüş sayılır
void MainWindow::simShowDivider() {
    if (!m_stage || !m_stage->attached() || !m_simMachine) return;
    const float right = std::max(context().stock.max.x(), m_simMachine->m.parts[machine::MillMachine::Clamping].bounds().max.x());
    const bool fits = !m_stock.rotary && right < m_simMachine->m.tableCenter.x() + 325;
    m_simDivider->setEnabled(fits);
    m_simDivider->setToolTip(fits ? QStringLiteral("Açık: tabladaki 4. eksen divizörü görünür.\nKapalı: divizör sökülmüş gibi gizlenir. Çarpışma kontrolüne iki durumda da girmez.")
                             : m_stock.rotary ? QStringLiteral("Döner tabla işinde parça divizöre bağlıdır, tabladaki boş divizör çizilmez.")
                                              : QStringLiteral("Parça ya da mengene divizörün yerine uzanıyor, divizör sökülmüş sayılır."));
    m_stage->setShown(QStringLiteral("divizor"), fits && m_simDivider->isChecked());
}

void MainWindow::simShowStage() {
    if (!m_stage || !m_stage->attached()) return;
    if (m_simViewMode != 0) simReadProgram();
    simPlaceMachine(m_player->toolPosition());
    simShowDivider();
    m_viewer->clearAnchor();
    Bounds fit = m_simMachine->m.fit;
    if (m_simViewMode != 0) {
        const QVector3D o = m_stage->groupOrigin(QStringLiteral("base"));
        const Bounds &b = machine::body(QStringLiteral("wellon"))->box;
        fit = Bounds();
        fit.expand(b.min + o);
        fit.expand(b.max + o);
    }
    m_viewer->setFitBox(fit);
    m_stage->setView(MachineStage::View(m_simViewMode));
    simSyncStage(true);
}

// Kumanda ekranındaki program: etkin bağlamanın NC kodu, ilk gerektiğinde üretilir
void MainWindow::simReadProgram() {
    if (!m_simMachine || m_simMachine->tracked || !m_stage) return;
    m_simMachine->tracked = true;
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    QString code;
    QStringList warnings;
    if (generateGcode(code, warnings, QStringLiteral("FURCAM"), false)) {
        const QStringList lines = code.split(QLatin1Char('\n'));
        std::vector<int> at;
        int from = 0;
        for (const int oi : m_simOpMap) {
            const int l = oi >= 0 && oi < int(m_ops.size()) ? int(lines.indexOf(ncOpHeader(m_ops[size_t(oi)]), from)) : -1;
            at.push_back(l);
            if (l >= 0) from = l + 1;
        }
        m_simMachine->track = NcTrack(code, nc::Dialect::Mill, at);
        std::vector<MachineControl::Seg> path;
        for (const NcTrack::Seg &s : m_simMachine->track.graph()) path.push_back({s.rapid, s.a.x(), s.a.y(), s.b.x(), s.b.y()});
        m_stage->control().setProgram(code, QStringLiteral("0001"), path);
        QStringList rows;
        QList<int> nums;
        for (const int oi : m_simOpMap)
            for (const Tool &t : m_tools.tools)
                if (oi >= 0 && oi < int(m_ops.size()) && t.number == m_ops[size_t(oi)].p.toolNumber && !nums.contains(t.number)) {
                    nums << t.number;
                    rows << QStringLiteral("T%1  H%1  D%2 %3").arg(t.number).arg(t.diameter, 0, 'g', 4).arg(toolTypeName(t.type));
                }
        m_stage->control().setTools(rows, nums);
    }
    QGuiApplication::restoreOverrideCursor();
}

// Tezgah parçalarını takım ucuna göre yerleştirir
void MainWindow::simPlaceMachine(const QVector3D &tip) {
    const Tool *t = m_player ? m_player->currentTool() : nullptr;
    if (!m_simMachine || !t || m_viewer->partCount() == 0) return;
    const double g = toolGaugeLength(*t);
    const auto xf = machine::millTransforms(m_simMachine->m, tip, g);
    for (int i = 0; i < int(xf.size()); ++i) m_viewer->setPartTransform(i, xf[size_t(i)]);
    if (std::abs(g - m_simGauge) > 0.01) {
        m_viewer->setPartMesh(machine::MillMachine::Coolant, machine::millCoolant(g));
        m_simGauge = g;
        if (m_stage) {  // elle hareketin sınırları: strok, bu takım boyuna göre
            const machine::MillMachine &m = m_simMachine->m;
            const Bounds mb = modelBounds();
            const QVector3D c = m.tableCenter - (mb.valid ? m_stock.originPoint(mb) : QVector3D());
            MachineControl::Setup s = baseSetup();
            const double lo[] = {c.x() - m.travelX / 2, c.y() - m.travelY / 2, c.z() + m.noseMin - g}, hi[] = {c.x() + m.travelX / 2, c.y() + m.travelY / 2, c.z() + m.noseMax - g};
            for (int i = 0; i < 3; ++i) {
                s.limit[s.axes[i]] = QVariantList{lo[i], hi[i]};
                s.machineZero[s.axes[i]] = hi[i];
            }
            s.home = {{s.axes[0], double(c.x())}, {s.axes[1], double(c.y())}, {s.axes[2], hi[2]}, {s.axes[3], 0.0}};
            m_stage->control().setLimits(s);
        }
    }
    if (!m_stage || !m_stage->attached()) return;
    const auto groups = machine::millGroups(m_simMachine->m, tip, g);
    for (auto it = groups.begin(); it != groups.end(); ++it) m_stage->move(it.key(), it.value());
    // Kabin ekranda durur, tabla yürür (gerçek tezgahtaki gibi); çalışma alanında parça durur
    if (m_simViewMode != 0) m_viewer->setAnchor(m_stage->groupOrigin(QStringLiteral("base")));
}

// Kumanda ekranına simülasyonun o anki durumu
void MainWindow::simSyncStage(bool force) {
    if (!m_stage || !m_stage->attached() || !m_player || m_simViewMode == 0) return;
    if (!m_simClock->isValid()) m_simClock->start();
    const qint64 now = m_simClock->elapsed();
    if (!force && now - m_simMachine->synced < 95) return;
    m_simMachine->synced = now;
    const int si = m_player->currentOpIndex(), oi = si >= 0 && si < int(m_simOpMap.size()) ? m_simOpMap[size_t(si)] : -1;
    const Bounds mb = modelBounds();
    const QVector3D q = m_player->toolPosition() - (mb.valid ? m_stock.originPoint(mb) : QVector3D());
    const auto xyz = [](const QVector3D &v) { return QVariantMap{{QStringLiteral("X"), double(v.x())}, {QStringLiteral("Y"), double(v.y())}, {QStringLiteral("Z"), double(v.z())}, {QStringLiteral("A"), 0.0}}; };
    QVariantMap s{{QStringLiteral("ax"), xyz(q)}, {QStringLiteral("target"), xyz(q)}};
    const double a = m_player->opStart(si), b = m_player->opEnd(si);
    const NcTrack::At at = m_simMachine->track.find(si, b > a ? (m_player->position() - a) / (b - a) : 0, q);
    if (at.step >= 0) {
        s[QStringLiteral("cur")] = m_player->position() >= m_player->totalLength() - 1e-6 ? std::max(0, m_simMachine->track.program().lines - 2) : at.line;
        s[QStringLiteral("at")] = m_simMachine->track.graphIndex(at.step);
        s[QStringLiteral("part")] = at.part;
        s[QStringLiteral("target")] = xyz(m_simMachine->track.program().steps[size_t(at.step)].to);
    }
    if (oi >= 0 && oi < int(m_ops.size())) {
        const OpParams &p = m_ops[size_t(oi)].p;
        const bool rapid = m_player->currentRapid();
        s[QStringLiteral("F")] = double(p.feed);
        s[QStringLiteral("S")] = double(p.rpm);
        s[QStringLiteral("T")] = p.toolNumber;
        s[QStringLiteral("spin")] = m_simPlaying ? 1 : 0;
        s[QStringLiteral("cool")] = m_simPlaying && p.coolant;
        s[QStringLiteral("cutting")] = m_simPlaying && !rapid;
    }
    const double L = m_player->totalLength();
    s[QStringLiteral("cyc")] = L > 0 ? m_simSlider->secondsAt(m_player->position() / L * m_simSlider->maximum()) : 0.0;
    m_stage->sync(s);
}

// Tek blok: başlatılan satırın bittiği konum (mm); kapalıysa -1
double MainWindow::simBlockEnd() {
    if (!m_stage || !m_stage->attached() || !m_stage->single() || !m_player) return -1;
    simReadProgram();
    const int si = m_player->currentOpIndex();
    const double a = m_player->opStart(si), b = m_player->opEnd(si);
    if (b <= a) return -1;
    const Bounds mb = modelBounds();
    const QVector3D q = m_player->toolPosition() - (mb.valid ? m_stock.originPoint(mb) : QVector3D());
    const NcTrack::At at = m_simMachine->track.find(si, (m_player->position() - a) / (b - a), q);
    if (at.step < 0) return -1;
    return std::min(b, m_player->position() + std::max(0.01, at.left * (b - a)));
}

QStringList MainWindow::simStageTest() {
    const int before = m_simViewMode;
    simulateDemo(0.3);
    if (!m_player || !m_stage) return {QStringLiteral("simülasyon açılmadı")};
    QStringList bad;
    for (int v : {0, 1, 3, 2}) {
        simSetView(v);
        for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
        if (m_simViewMode != v || m_stage->attached() != (v != 3)) bad << QStringLiteral("tezgah görünümü %1").arg(v);
    }
    if (m_simDivider->isEnabled()) {  // döner eksen anahtarı: kapatınca gizlenir, açınca geri gelir
        const bool was = m_simDivider->isChecked();
        for (const bool on : {false, true}) {
            m_simDivider->setChecked(on);
            if (m_stage->isShown(QStringLiteral("divizor")) != on) bad << QStringLiteral("döner eksen anahtarı %1").arg(on);
        }
        m_simDivider->setChecked(was);
    }
    bad += m_stage->selfTest([this] { return m_simPlaying; }, [this] { return m_player->position(); });
    simSetView(before);
    simClose();
    if (m_stage->attached()) bad << QStringLiteral("simülasyon kapanınca tezgah kaldı");
    return bad;
}
