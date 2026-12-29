// Tel simülasyonunda Sodick VZ300L / Mitsubishi FX30 gövdesi ve kumandası: görünüm seçimi, eksenler, canlı ekran, tuşlar.
#include "MachineBody.h"
#include "MachineStage.h"
#include "SimUi.h"
#include "Theme.h"
#include "WireGauges.h"
#include "WireSimDialog.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QSettings>
#include <QToolButton>
#include <cmath>

namespace {
// Gövdedeki yerler (tools/tezgah/sodick.js, fx30.js): tabla üstü, tel ekseni, tabla ağzı, kafanın çizildiği parça kalınlığı
struct Place {
    const char *id;
    double top, thick;
    QPointF wire;
    QRectF open;
    double rapid, jog, strokeX, strokeY, uv;
    bool table;  // X Y'yi tabla yürütür (Furkan: Sodick'te tabla, FX30'da kafa); U V Z hep kafadadır
};
const Place &placeOf(wire::Machine m) {
    static const Place sodick{"sodick", 900, 40, {565, 560}, {349, 389, 432, 342}, 900, 600, 350, 250, 40, true};
    static const Place fx{"fx30", 930, 60, {850, 575}, {440, 288, 820, 574}, 1300, 900, 750, 500, 100, false};
    return m == wire::Machine::Sodick ? sodick : fx;
}
QMatrix4x4 at(double x, double y, double z) {
    QMatrix4x4 m;
    m.translate(float(x), float(y), float(z));
    return m;
}
}  // namespace

void WireSimDialog::buildStageBar() {
    m_stageModes = new ModeBar(m_view);
    m_stageModes->setDrop(56);
    const QString name = m_s.machine == wire::Machine::Sodick ? QStringLiteral("Sodick VZ300L") : QStringLiteral("Mitsubishi FX30");
    const QString names[] = {QStringLiteral("Parça"), QStringLiteral("Tezgah"), QStringLiteral("Tüm tezgah"), QStringLiteral("Kumanda")};
    const QString tips[] = {QStringLiteral("Yalnız parça, tel ve kılavuzlar"), name + QStringLiteral(": çalışma alanı, tabla, alt kol ve kafa"), name + QStringLiteral(" tamamı"),
                            QStringLiteral("Kumandaya yaklaşır: ekranda program satırı ve koordinatlar yürür, tuşlara basılabilir.\nElle hareket ve MDI yalnız tezgahı yürütür, parça kesmez.")};
    for (int i = 0; i < 4; ++i) {
        m_stageBtn[i] = m_stageModes->add(names[i], tips[i]);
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
    connect(m_stageDoor, &QCheckBox::toggled, this, [this](bool on) { if (m_stage) m_stage->setDoor(on); });
    m_stageView = std::clamp(QSettings().value(QStringLiteral("tel/simView"), 0).toInt(), 0, 3);
    m_stageModes->show();
}

void WireSimDialog::buildStage() {
    if (m_stage) return;
    const Place &q = placeOf(m_s.machine);
    MachineControl::Setup s;
    s.kind = MachineControl::Wire;
    s.axes = {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("U"), QStringLiteral("V")};
    for (const QString &a : s.axes) s.home[a] = 0.0;
    s.rapid = q.rapid;
    s.jog = q.jog;
    m_stage = new MachineStage(m_view, QString::fromLatin1(q.id), s, this);
    m_stage->onManual = [this] {  // elle hareket: kafa ve tel yürür, parça kesilmez
        const MachineControl &c = m_stage->control();
        const QVector3D low(float(c.axis(QStringLiteral("X"))), float(c.axis(QStringLiteral("Y"))), 0), up = low + QVector3D(float(c.axis(QStringLiteral("U"))), float(c.axis(QStringLiteral("V"))), float(m_sim->height()));
        placeWire(low, up);
    };
    m_stage->onInside = [this] {
        m_view->setParallel(false);
        m_view->setView(Viewer::View::Iso);
        m_view->fitAll();
    };
    connect(m_stage, &MachineStage::command, this, [this](const QString &c) {
        if (c == QLatin1String("start")) play(true);
        else play(false);
        if (c == QLatin1String("reset")) setTime(0);
    });
    connect(m_stage, &MachineStage::doorChanged, this, [this](bool open) {
        const QSignalBlocker b(m_stageDoor);
        m_stageDoor->setChecked(open);
    });
}

void WireSimDialog::setStageView(int v) {
    const bool was = m_stage && m_stage->attached();
    m_stageView = std::clamp(v, 0, 3);
    QSettings().setValue(QStringLiteral("tel/simView"), m_stageView);
    if (was != (m_stageView != 0)) {
        const double t = m_t;
        const int line = m_line;
        rebuild(m_sim->height());  // tezgah parçaları eklenir / çıkar
        setTime(t, line);
        if (m_stageView == 0) look(0);
    }
    showStage(true);
    refresh();
}

// Seçilen görünüme göre düğmeler, göstergeler ve kamera
void WireSimDialog::showStage(bool fly) {
    for (int i = 0; i < 4; ++i) m_stageBtn[i]->setChecked(i == m_stageView);
    m_stageDoor->parentWidget()->setVisible(m_stageView > 1);
    m_stageModes->place();
    m_gauges->parentWidget()->setVisible(m_stageView < 2);
    m_legend->parentWidget()->setVisible(m_stageView < 2);
    m_view->setLabelsShown(m_stageView < 2);
    if (!m_stage || !m_stage->attached()) return;
    const QVector3D o = m_stage->groupOrigin(QStringLiteral("base"));
    Bounds b = m_sim->bounds();
    if (m_stageView > 1) {
        b = Bounds();
        const Bounds &whole = machine::body(QString::fromLatin1(placeOf(m_s.machine).id))->box;
        b.expand(whole.min + o);
        b.expand(whole.max + o);
    } else {
        const QVector3D c = b.center(), s = b.size() * 0.5f, h(std::max(150.0f, s.x() + 50), std::max(130.0f, s.y() + 50), 110);
        b.expand(c - h);
        b.expand(c + h);
    }
    m_view->setFitBox(b);
    if (m_stageView > 1) m_view->setParallel(false);
    m_stage->setView(MachineStage::View(m_stageView - 1), fly);
}

// Parça tablanın ağzına oturur: küçük parça sağ kenarıyla tablaya basar, büyük parça ortalanır
void WireSimDialog::placeBody() {
    const Place &q = placeOf(m_s.machine);
    const Bounds b = m_sim->bounds();
    const QVector3D c = b.center(), s = b.size();
    const double cx = s.x() < q.open.width() + 40 ? q.open.right() + 30 - s.x() / 2 : q.open.center().x();
    m_body = at(c.x() - cx, c.y() - q.open.center().y(), -q.top);
    m_stage->move(q.table ? QStringLiteral("tabla") : QStringLiteral("base"), m_body);
    // Kumandanın yolu ve sınırları
    std::vector<MachineControl::Seg> path;
    size_t points = 0;
    for (const wire::SimStep &t : m_sim->steps()) points += t.low.size();
    const size_t stride = points / 3000 + 1;
    m_stagePath.clear();
    for (const wire::SimStep &t : m_sim->steps()) {
        m_stagePath.push_back(int(path.size()));
        for (size_t k = 0; k + 1 < t.low.size(); k += stride) {
            const QVector3D a = t.low[k], e = t.low[std::min(k + stride, t.low.size() - 1)];
            path.push_back({t.kind == wire::SimStep::Move, a.x(), a.y(), e.x(), e.y()});
        }
    }
    m_stagePath.push_back(int(path.size()));
    m_stage->control().setProgram(m_nc.text.join(QLatin1Char('\n')), QStringLiteral("0001"), path);
    MachineControl::Setup set;
    set.axes = {QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("U"), QStringLiteral("V")};
    set.limit = {{QStringLiteral("X"), QVariantList{c.x() - q.strokeX / 2, c.x() + q.strokeX / 2}}, {QStringLiteral("Y"), QVariantList{c.y() - q.strokeY / 2, c.y() + q.strokeY / 2}},
                 {QStringLiteral("U"), QVariantList{-q.uv, q.uv}}, {QStringLiteral("V"), QVariantList{-q.uv, q.uv}}};
    for (const QString &a : set.axes) set.home[a] = 0.0;
    set.rapid = q.rapid;
    set.jog = q.jog;
    m_stage->control().setLimits(set);
    // Kesim koşulu sayfası: programın başındaki koşul ve ofset satırları
    static const QRegularExpression cond(QStringLiteral("^\\s*(C\\d{3}\\s*=?|H\\d+\\s*=|E\\d+)"));
    QStringList rows;
    for (const QString &l : m_nc.text)
        if (rows.size() < 9 && l.contains(cond)) rows << l.trimmed();
    m_stage->control().setTools(rows, {});
}

// Tabla yürüyen tezgahta parça görünümde sabit tutulur, gövde ters yöne gider. Kamera gövdeyle birlikte
// yürüdüğü için ekranda gövde durur, tabla ve parça yürür
void WireSimDialog::moveBase(const QVector3D &to) {
    const QVector3D d = to - m_stage->groupOrigin(QStringLiteral("base"));
    if (d.isNull()) return;
    m_stage->move(QStringLiteral("base"), at(to.x(), to.y(), to.z()));
    m_view->shiftTarget(d);
    if (m_stageView > 1) {
        const Bounds &whole = machine::body(QString::fromLatin1(placeOf(m_s.machine).id))->box;
        Bounds b;
        b.expand(whole.min + to);
        b.expand(whole.max + to);
        m_view->setFitBox(b);
    }
}

// Tel, kılavuzlar ve tezgahın kolları: alt uç low, üst uç up (parça yüzlerinde)
void WireSimDialog::placeWire(const QVector3D &low, const QVector3D &up) {
    const double h = m_sim->height(), gap = m_s.clamps.empty() ? std::max(6.0, h * 0.4) : m_s.headGap;
    const QVector3D tilt = (up - low) / float(h), a = low - tilt * float(gap), b = up + tilt * float(gap);
    // Yaklaşınca tel kalınlaşmaz, gerçek çapına kadar incelir; tezgahın tamamında görünecek kadar kalın
    const double zoom = double(m_view->viewScale()) / m_fitScale;
    const float thick = float(std::max(0.125, m_wireR * (m_stageView ? std::clamp(zoom, 0.0, 3.0) : std::min(1.0, zoom))));
    QMatrix4x4 w;
    w.scale(thick, thick, 1);
    w.setColumn(2, QVector4D(b - a, 0));
    w.setColumn(3, QVector4D(a, 1));
    m_view->setPartTransform(Wire, w);
    for (const auto &[part, p] : {std::pair{UpDot, up}, {LowDot, low}}) {
        QMatrix4x4 d;
        d.translate(p);
        d.scale(thick * 2.6f);
        m_view->setPartTransform(part, d);
    }
    m_view->setPartTransform(UpHead, at(b.x(), b.y(), b.z()));
    m_view->setPartTransform(LowHead, at(a.x(), a.y(), a.z()));
    if (!m_stage || !m_stage->attached()) return;
    const Place &q = placeOf(m_s.machine);
    if (!q.table) m_stage->move(QStringLiteral("head"), at(low.x() - q.wire.x(), low.y() - q.wire.y(), -q.top));
    if (q.table) moveBase(QVector3D(low.x() - float(q.wire.x()), low.y() - float(q.wire.y()), -float(q.top)));
    m_stage->move(QStringLiteral("low"), at(low.x() - q.wire.x(), low.y() - q.wire.y(), -q.top));
    m_stage->move(QStringLiteral("up"), at(up.x() - q.wire.x(), up.y() - q.wire.y(), h - q.thick - q.top));
}

void WireSimDialog::syncStage(const wire::SimPose &p, bool force) {
    if (!m_stage || !m_stage->attached() || p.step < 0) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!force && now - m_stageSynced < 95) return;
    m_stageSynced = now;
    const wire::SimStep &s = m_sim->steps()[size_t(p.step)];
    double len = 0;
    for (size_t k = 1; k < s.low.size(); ++k) len += double((s.low[k] - s.low[k - 1]).length());
    const QVariantMap ax{{QStringLiteral("X"), m_axes[0]}, {QStringLiteral("Y"), m_axes[1]}, {QStringLiteral("U"), m_axes[2]}, {QStringLiteral("V"), m_axes[3]}};
    const int from = m_stagePath[size_t(p.step)], n = m_stagePath[size_t(p.step) + 1] - from;
    const double along = p.u * n;
    m_stage->sync({{QStringLiteral("ax"), ax},
                   {QStringLiteral("target"), ax},
                   {QStringLiteral("cur"), m_line >= 0 ? m_line : 0},
                   {QStringLiteral("at"), from + std::min(std::max(0, n - 1), int(along))},
                   {QStringLiteral("part"), along - std::floor(along)},
                   {QStringLiteral("F"), s.t1 > s.t0 ? len / (s.t1 - s.t0) * 60 : 0.0},
                   {QStringLiteral("wire"), p.threaded},
                   {QStringLiteral("cool"), m_playing && p.cutting},
                   {QStringLiteral("cutting"), m_playing && p.cutting},
                   {QStringLiteral("cyc"), m_t}});
}

QStringList WireSimDialog::stageTest() {
    const int before = m_stageView;
    QStringList bad;
    setTime(total() * 0.3);
    for (int v : {1, 2, 0, 3}) {
        setStageView(v);
        for (int k = 0; k < 4; ++k) QCoreApplication::processEvents();
        if ((m_stage && m_stage->attached()) != (v != 0)) bad << QStringLiteral("tel tezgahı görünümü %1").arg(v);
    }
    // X Y: Sodick'te tabla gövdeye göre yürür, kafa durur; FX30'da gövde (tabla) durur, kafa yürür
    if (m_stage && m_stage->attached()) {
        const bool table = placeOf(m_s.machine).table;
        const auto pos = [this](const char *g) { return m_stage->groupOrigin(QLatin1String(g)); };
        const auto put = [this](float x, float y, float u) { placeWire({x, y, 0}, {x + u, y, float(m_sim->height())}); };
        const QPointF part0 = m_view->screenAt({}), o0 = m_view->screenAt(pos("base"));
        put(0, 0, 0);
        const QVector3D low0 = pos("low") - pos("base"), up0 = pos("up") - pos("base"), tab0 = pos("tabla") - pos("base");
        put(30, 20, 5);
        const QVector3D low = pos("low") - pos("base") - low0, up = pos("up") - pos("base") - up0, tab = pos("tabla") - pos("base") - tab0;
        const QVector3D head = table ? QVector3D() : QVector3D(30, 20, 0);
        if ((low - head).length() > 0.01f || (up - head - QVector3D(5, 0, 0)).length() > 0.01f || (table && (tab + QVector3D(30, 20, 0)).length() > 0.01f)) bad << QStringLiteral("tel tezgahı eksenleri yanlış yerden yürüyor");
        const QPointF part = m_view->screenAt({}), o = m_view->screenAt(pos("base"));
        if (std::hypot(o.x() - o0.x(), o.y() - o0.y()) > 1 || (table && std::hypot(part.x() - part0.x(), part.y() - part0.y()) < 1)) bad << QStringLiteral("tel tezgahının gövdesi ekranda durmuyor");
        setTime(m_t);
    }
    if (m_stage) bad += m_stage->selfTest([this] { return m_playing; }, [this] { return m_t; });
    play(false);
    setStageView(before);
    return bad;
}
