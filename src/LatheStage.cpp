// Torna simülasyonunda SMEC SL 2500M gövdesi ve Fanuc 0i-TF Plus kumandası: görünüm seçimi, eksenler, canlı ekran, tuşlar.
#include "LatheSim.h"
#include "LatheWorkspace.h"
#include "MachineBody.h"
#include "MachineStage.h"
#include "SimUi.h"
#include "Theme.h"
#include "Viewer.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <cmath>
#include <limits>

using namespace lathe;

void LatheWorkspace::buildStage() {
    if (m_stage) return;
    MachineControl::Setup s;
    s.kind = MachineControl::Lathe;
    s.axes = {QStringLiteral("X"), QStringLiteral("Z")};
    s.home = {{QStringLiteral("X"), 260.0}, {QStringLiteral("Z"), 160.0}};
    s.limit = {{QStringLiteral("X"), QVariantList{-12.0, 300.0}}, {QStringLiteral("Z"), QVariantList{-370.0, 170.0}}};
    s.machineZero = {{QStringLiteral("X"), 300.0}, {QStringLiteral("Z"), 170.0}};
    s.jog = 2500;
    s.smax = 3500;
    m_stage = new MachineStage(m_view3d, QStringLiteral("smec"), s, this);
    m_stage->hide(QStringLiteral("base"), true, true);
    m_stage->hide(QStringLiteral("bolme"), true, true, true);  // ayna tarafındaki sac, soldan bakınca tareti örter
    m_stage->hide(QStringLiteral("cz"), true, true);
    m_stage->hide(QStringLiteral("cx"), true, true);
    m_stage->onInside = [this] {
        if (m_machine3d) m_view3d->setFitBox(m_machine3d->m.fit);
        m_view3d->fitAll();
    };
    m_stage->onManual = [this] {  // elle hareket: taret yürür, malzeme kesilmez
        placeStage(m_stage->control().axis(QStringLiteral("Z")) + datumZ(m_job), m_stage->control().axis(QStringLiteral("X")) / 2);
    };
    connect(m_stage, &MachineStage::command, this, [this](const QString &c) {
        const bool playing = m_simTimer->isActive();
        if (c == QLatin1String("start") ? !playing : playing) m_playBtn->click();
        if (c == QLatin1String("reset")) m_simSlider->setValue(0);
    });
    m_stageModes = new ModeBar(m_view3d);
    static const char *names[] = {"Çalışma alanı", "Tüm tezgah", "Kumanda"};
    static const char *tips[] = {"Ayna, taret ve parça", "SMEC SL 2500M'in tamamı: kabin, kapı, konveyör ve Fanuc kumanda",
                                 "Fanuc 0i-TF Plus kumandaya yaklaşır: ekranda program satırı ve koordinatlar yürür, tuşlara basılabilir.\nElle hareket ve MDI yalnız tareti yürütür, malzeme kesmez."};
    for (int i = 0; i < 3; ++i) {
        m_stageBtn[i] = m_stageModes->add(QString::fromUtf8(names[i]), QString::fromUtf8(tips[i]));
        m_stageBtn[i]->setProperty("fcNoUndo", true);
        connect(m_stageBtn[i], &QToolButton::clicked, this, [this, i] { setStageView(i); });
    }
    m_stageDoor = new QCheckBox(QStringLiteral("Kapı açık"));
    makeSwitch(m_stageDoor);
    m_stageDoor->setFocusPolicy(Qt::NoFocus);
    m_stageDoor->setProperty("fcNoUndo", true);
    m_stageDoor->setChecked(true);
    auto *box = new QWidget;
    auto *l = new QHBoxLayout(box);
    l->setContentsMargins(10, 0, 8, 0);
    l->addWidget(m_stageDoor);
    m_stageModes->addPanel(box);
    connect(m_stageDoor, &QCheckBox::toggled, m_stage, &MachineStage::setDoor);
    connect(m_stage, &MachineStage::doorChanged, this, [this](bool open) {
        const QSignalBlocker b(m_stageDoor);
        m_stageDoor->setChecked(open);
    });
    m_stageView = std::clamp(QSettings().value(QStringLiteral("lathe/simView"), 0).toInt(), 0, 2);
}

void LatheWorkspace::setStageView(int v) {
    m_stageView = std::clamp(v, 0, 2);
    QSettings().setValue(QStringLiteral("lathe/simView"), m_stageView);
    for (int i = 0; i < 3; ++i) m_stageBtn[i]->setChecked(i == m_stageView);
    m_stageDoor->parentWidget()->setVisible(m_stageView != 0);
    m_stageModes->place();
    if (!m_stage->attached() || !m_machine3d) return;
    if (m_stageView != 0) readStageProgram();
    placeStage(m_simZ, m_simR);
    if (m_stageView != 0) {
        const QVector3D o = m_stage->groupOrigin(QStringLiteral("base"));
        Bounds b;
        b.expand(machine::body(QStringLiteral("smec"))->box.min + o);
        b.expand(machine::body(QStringLiteral("smec"))->box.max + o);
        m_view3d->setFitBox(b);
    }
    m_stage->setView(MachineStage::View(m_stageView));
    syncStage(true);
}

// Taret uca, gövde aynaya göre yerleşir
void LatheWorkspace::placeStage(double z, double r) {
    if (!m_machine3d) return;
    const auto xf = machine::latheTransforms(m_machine3d->m, z, r, chuckDeg(), m_liveSpin, m_simTool);
    for (int i = 0; i < int(xf.size()); ++i) m_view3d->setPartTransform(i, xf[size_t(i)]);
    if (!m_stage || !m_stage->attached()) return;
    const auto g = machine::latheGroups(m_machine3d->m, z, r, m_simTool);
    for (auto it = g.begin(); it != g.end(); ++it) m_stage->move(it.key(), it.value());
}

// Kumanda ekranındaki program, ilk gerektiğinde üretilir
void LatheWorkspace::readStageProgram() {
    if (!m_machine3d || m_machine3d->tracked) return;
    m_machine3d->tracked = true;
    QStringList warns;
    const QString code = postFanuc(m_job, m_post, &warns);
    static const QRegularExpression head(QStringLiteral("^N\\d+ \\(|- AYNI TAKIM T\\d+\\)$"));
    m_machine3d->ops.clear();
    for (int i = 0; i < int(m_job.ops.size()); ++i)
        if (!m_job.ops[size_t(i)].moves.empty() && m_job.tool(m_job.ops[size_t(i)].p.station)) m_machine3d->ops.push_back(i);
    std::vector<int> at;
    const QStringList lines = code.split(QLatin1Char('\n'));
    for (int l = 0; l < lines.size() && at.size() < m_machine3d->ops.size(); ++l)
        if (lines[l].contains(head)) at.push_back(l);
    at.resize(m_machine3d->ops.size(), -1);
    m_machine3d->track = NcTrack(code, nc::Dialect::Lathe, at);
    std::vector<MachineControl::Seg> path;
    for (const NcTrack::Seg &s : m_machine3d->track.graph()) path.push_back({s.rapid, s.a.x(), 2 * s.a.z(), s.b.x(), 2 * s.b.z()});
    static const QRegularExpression no(QStringLiteral("(?:^|\\n)O(\\d{1,8})"));
    const auto m = no.match(code);
    m_stage->control().setProgram(code, m.hasMatch() ? m.captured(1).rightJustified(4, QLatin1Char('0')) : QStringLiteral("0001"), path);
    QStringList rows;
    QList<int> nums;
    for (const Tool &t : m_job.tools) {
        nums << t.station;
        rows << QStringLiteral("%1  %2").arg(t.tCode(), t.name);
    }
    m_stage->control().setTools(rows, nums);
}

int LatheWorkspace::stageLine() const {
    if (!m_machine3d || !m_machine3d->tracked || m_simOp < 0 || m_simOp >= int(m_job.ops.size())) return -1;
    const auto it = std::find(m_machine3d->ops.begin(), m_machine3d->ops.end(), m_simOp);
    if (it == m_machine3d->ops.end()) return -1;
    const NcTrack::At a = m_machine3d->track.find(int(it - m_machine3d->ops.begin()), stageFraction(), stagePoint());
    return a.step < 0 ? -1 : a.line;
}

// İşlemin yolunun ne kadarı yürüdü (0-1)
double LatheWorkspace::stageFraction() const {
    const auto &mv = m_job.ops[size_t(m_simOp)].moves;
    double done = 0, all = 0;
    for (size_t i = 1; i < mv.size(); ++i) {
        all += std::hypot(mv[i].z - mv[i - 1].z, mv[i].r - mv[i - 1].r);
        if (int(i) == m_simMove) done = all;
    }
    return all > 0 ? done / all : 0;
}

QVector3D LatheWorkspace::stagePoint() const {
    if (const OpKind k = m_job.ops[size_t(m_simOp)].kind; isCDrill(k) || isCMill(k) || k == OpKind::KeySlot) return QVector3D(std::numeric_limits<float>::quiet_NaN(), 0, 0);
    return QVector3D(float(m_simZ - m_simShift - datumZ(m_job)), 0, float(m_simR));
}

void LatheWorkspace::stagePlaying(bool on) {
    if (!m_stage || !m_stage->attached()) return;
    if (on) {
        if (m_stage->control().manual()) placeStage(m_simZ, m_simR);  // elle hareketten programın yerine
        if (m_stage->single()) readStageProgram();
        m_stageLine = stageLine();
        m_stepRest = 0;
    }
    m_stage->setRunning(on);
    syncStage(true);
}

void LatheWorkspace::syncStage(bool force) {
    if (!m_stage || !m_stage->attached() || m_stageView == 0 || m_simOp < 0 || m_simOp >= int(m_job.ops.size())) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now - m_stageSynced < 95) return;
    m_stageSynced = now;
    const bool run = m_simTimer->isActive();
    const auto xz = [](double x, double z) { return QVariantMap{{QStringLiteral("X"), x}, {QStringLiteral("Z"), z}}; };
    const Operation &op = m_job.ops[size_t(m_simOp)];
    const double z0 = datumZ(m_job);
    QVariantMap s{{QStringLiteral("ax"), xz(2 * m_simR, m_simZ - z0)}, {QStringLiteral("target"), xz(2 * m_simR, m_simZ - z0)}};
    const auto it = std::find(m_machine3d->ops.begin(), m_machine3d->ops.end(), m_simOp);
    if (it != m_machine3d->ops.end()) {
        const NcTrack::At a = m_machine3d->track.find(int(it - m_machine3d->ops.begin()), stageFraction(), stagePoint());
        if (a.step >= 0) {
            s[QStringLiteral("cur")] = m_simSlider->value() >= m_simSlider->maximum() ? std::max(0, m_machine3d->track.program().lines - 2) : a.line;
            s[QStringLiteral("at")] = m_machine3d->track.graphIndex(a.step);
            s[QStringLiteral("part")] = a.part;
        }
    }
    const bool rapid = m_simMove >= 0 && m_simMove < int(op.moves.size()) && op.moves[size_t(m_simMove)].type == Move::Rapid;
    s[QStringLiteral("F")] = op.p.feed;
    s[QStringLiteral("S")] = op.p.css ? rpmFromVc(op.p.vc, std::max(1.0, 2 * m_simR), op.p.maxRpm) : op.p.rpm;
    s[QStringLiteral("T")] = op.p.station;
    s[QStringLiteral("spin")] = run ? 1 : 0;
    s[QStringLiteral("cool")] = run && op.p.coolant;
    s[QStringLiteral("cutting")] = run && !rapid;
    s[QStringLiteral("cyc")] = m_simSlider->secondsAt(m_simSlider->value());
    m_stage->sync(s);
}

QStringList LatheWorkspace::stageTest() {
    const int before = m_stageView;
    startSimulation();
    showMachine(true);
    if (!m_stage || !m_stage->attached()) return {QStringLiteral("torna tezgahı açılmadı")};
    m_simSlider->setValue(int(0.3 * m_simSlider->maximum()));
    QStringList bad;
    for (int v : {0, 1, 2}) {
        setStageView(v);
        for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
    }
    bad += m_stage->selfTest([this] { return m_simTimer->isActive(); }, [this] { return double(m_simSlider->value()); });
    setStageView(before);
    return bad;
}
