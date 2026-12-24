#include "WireSimDialog.h"
#include "Art.h"
#include "MachineParts.h"
#include "SimUi.h"
#include "Theme.h"
#include "Viewer.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kTick = 33;
constexpr int kBar = 10000;
enum Part { Wire, UpHead, LowHead, FirstPiece };

const QVector3D kBrass(0.86f, 0.62f, 0.20f), kSteel(0.52f, 0.55f, 0.60f), kPiece(0.30f, 0.62f, 0.44f), kSlug(0.80f, 0.50f, 0.30f);

// Tel kılavuzu: ucu (z = 0) parçaya bakan koni
Mesh head(double size, bool upper) {
    Mesh m;
    MeshBuild b(m);
    if (!upper) b.xf.rotate(180, 1, 0, 0);
    const double r = size;
    b.revolve({{0.0, 0.0}, {0.35 * r, 0.0}, {0.5 * r, 0.25 * r}, {r, 1.1 * r}, {r, 1.9 * r}, {0.0, 1.9 * r}}, 40, machine::ground(0.62f, 0.65f, 0.70f));
    b.revolve({{r * 1.01, 1.25 * r}, {r * 1.08, 1.3 * r}, {r * 1.08, 1.6 * r}, {r * 1.01, 1.65 * r}}, 40, machine::paint(0.12f, 0.30f, 0.62f));
    return m;
}
}  // namespace

WireSimDialog::WireSimDialog(const Drawing2D &d, std::vector<wire::Cut> cuts, const wire::Settings &s, QWidget *parent)
    : QDialog(parent), m_draw(d), m_cuts(std::move(cuts)), m_s(s) {
    setWindowTitle(QStringLiteral("3B Kesim Simülasyonu"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    resize(1180, 780);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(12, 12, 12, 12);
    v->setSpacing(8);
    auto *top = new QHBoxLayout;
    m_info = new QLabel;
    m_info->setTextFormat(Qt::RichText);
    top->addWidget(m_info, 1);
    top->addWidget(new QLabel(QStringLiteral("Parça kalınlığı")));
    m_height = new QDoubleSpinBox;
    m_height->setRange(0.5, 1000);
    m_height->setDecimals(1);
    m_height->setSuffix(QStringLiteral(" mm"));
    m_height->setKeyboardTracking(false);
    m_height->setValue(wire::partThickness(s));
    m_height->setMinimumWidth(110);
    top->addWidget(m_height);
    v->addLayout(top);
    m_view = new Viewer;
    m_view->setSnapEnabled(false);
    m_view->setStockVisible(false);
    m_view->setMinimumSize(480, 320);
    m_view->setBackground(currentTheme().view1, currentTheme().view2);
    v->addWidget(m_view, 1);
    auto *bar = new QHBoxLayout;
    m_play = simPlayButton();
    m_play->setToolTip(QStringLiteral("Oynat / durdur"));
    m_bar = new TimeBar;
    m_bar->setRange(0, kBar);
    m_speed = new QComboBox;
    for (int k : {10, 50, 200, 1000, 5000}) m_speed->addItem(QStringLiteral("%1×").arg(k), k);
    m_speed->setToolTip(QStringLiteral("Oynatma hızı (gerçek sürenin katı)"));
    bar->addWidget(m_play);
    bar->addWidget(m_bar, 1);
    bar->addWidget(m_speed);
    for (const auto &[txt, w] : {std::pair{"3B", Viewer::View::Iso}, {"Üst", Viewer::View::Top}, {"Ön", Viewer::View::Front}}) {
        auto *b = new QToolButton;
        b->setText(QString::fromUtf8(txt));
        b->setAutoRaise(true);
        connect(b, &QToolButton::clicked, m_view, [this, w = w] { m_view->setView(w); });
        bar->addWidget(b);
    }
    v->addLayout(bar);
    m_timer = new QTimer(this);
    m_timer->setInterval(kTick);
    connect(m_play, &QToolButton::clicked, this, [this] { play(!m_playing); });
    connect(m_bar, &QSlider::valueChanged, this, [this](int x) { if (!m_syncing) setTime(double(x) / kBar * total()); });
    connect(m_timer, &QTimer::timeout, this, [this] {
        setTime(m_t + kTick / 1000.0 * m_speed->currentData().toInt());
        if (m_t >= total()) play(false);
    });
    connect(m_height, &QDoubleSpinBox::valueChanged, this, [this](double h) { rebuild(h); });
    rebuild(m_height->value());
    m_view->setView(Viewer::View::Iso);
    m_view->fitAll();
}

void WireSimDialog::rebuild(double height) {
    play(false);
    m_sim = std::make_unique<wire::Sim>(m_draw, m_cuts, m_s, height);
    m_released = m_drawn = -1;
    const Bounds b = m_sim->bounds();
    const double span = std::max(b.size().x(), b.size().y());
    std::vector<Mesh> parts(FirstPiece);
    {
        MeshBuild w(parts[Wire]);
        w.cyl(std::clamp(span * 0.0022, 0.12, 0.8), 0, 1, 12, kBrass);  // gerçek tel görünmeyecek kadar ince
    }
    const double size = std::clamp(span * 0.045, 3.0, 14.0);
    parts[UpHead] = head(size, true);
    parts[LowHead] = head(size, false);
    for (int i = 0; i < m_sim->pieces(); ++i) {
        Mesh m = m_sim->piece(i);
        const bool punch = m_s.kind == wire::CutKind::Punch;
        m.colors.assign(m.triangles.size(), punch ? kPiece : kSlug);
        parts.push_back(std::move(m));
    }
    m_view->setParts(std::move(parts));
    Bounds fit = b;
    fit.expand(b.max + QVector3D(0, 0, float(size * 3)));
    fit.expand(b.min - QVector3D(0, 0, float(height + size * 3)));
    m_view->setFitBox(fit);
    std::vector<TimeBar::Part> tp;
    const auto &st = m_sim->steps();
    const auto &runs = m_sim->program().runs;
    for (size_t i = 0; i < st.size();) {  // çubukta her tel takma bir bölüm
        size_t j = i + 1;
        while (j < st.size() && st[j].kind != wire::SimStep::Move) ++j;
        const wire::Run &r = runs[size_t(st[i].run)];
        tp.push_back({int(st[i].t0 / total() * kBar), int(st[j - 1].t1 / total() * kBar), QString::number(wire::contourNo(m_cuts, r.cut)),
                      r.tab ? QStringLiteral("Bağ %1").arg(wire::contourNo(m_cuts, r.cut)) : QStringLiteral("Kontur %1").arg(wire::contourNo(m_cuts, r.cut)), st[j - 1].t1 - st[i].t0});
        i = j;
    }
    m_bar->setParts(std::move(tp));
    int best = 0;
    while (best + 1 < m_speed->count() && total() / m_speed->itemData(best).toInt() > 60) ++best;
    m_speed->setCurrentIndex(best);
    setTime(0);
}

void WireSimDialog::play(bool on) {
    if (on && m_sim && m_t >= total()) setTime(0);
    m_playing = on && m_sim && total() > 0;
    setPlayIcon(m_play, m_playing);
    if (m_playing) m_timer->start();
    else m_timer->stop();
}

void WireSimDialog::lines(const wire::SimPose &p) {
    // Kesilen yol: üst ve alt yüzde ince çizgi. Kaba turuncu, ince paso mavi
    std::vector<Viewer::Segment> seg;
    const auto &st = m_sim->steps();
    const float lift = float(m_sim->height() * 0.002 + 0.03);
    for (int i = 0; i <= p.step && i < int(st.size()); ++i) {
        const wire::SimStep &s = st[size_t(i)];
        if (s.kind != wire::SimStep::Cut && s.kind != wire::SimStep::Lead) continue;
        const QVector3D c = m_sim->program().runs[size_t(s.run)].pass > 1 ? QVector3D(0.10f, 0.45f, 0.90f) : QVector3D(0.90f, 0.32f, 0.05f);
        double L = 0, at = 0;
        for (size_t k = 1; k < s.low.size(); ++k) L += double((s.low[k] - s.low[k - 1]).length());
        const double stop = i == p.step ? p.u * L : 1e18;
        for (size_t k = 1; k < s.low.size() && at < stop; ++k) {
            const bool last = at + double((s.low[k] - s.low[k - 1]).length()) >= stop;
            at += double((s.low[k] - s.low[k - 1]).length());
            const QVector3D z(0, 0, lift);
            seg.push_back({s.up[k - 1] + z, (last ? p.up : s.up[k]) + z, c});
            seg.push_back({s.low[k - 1] - z, (last ? p.low : s.low[k]) - z, c});
        }
    }
    m_view->setOverlay(std::move(seg));
}

void WireSimDialog::setTime(double t) {
    m_t = std::clamp(t, 0.0, total());
    m_syncing = true;
    m_bar->setValue(total() > 0 ? int(m_t / total() * kBar) : 0);
    m_syncing = false;
    const wire::SimPose p = m_sim->at(m_t);
    if (p.step < 0) {
        m_info->setText(QStringLiteral("Kesilecek kontur yok."));
        return;
    }
    const auto &st = m_sim->steps();
    int released = 0;
    for (int i = 0; i <= p.step; ++i) released += st[size_t(i)].kind == wire::SimStep::Drop;
    if (released != m_released) {
        m_released = released;
        m_view->replaceMesh(m_sim->plate(released));
    }
    // Düşen parçalar
    const float down = float(m_sim->height() * 1.25 + 4);
    for (int i = 0; i < m_sim->pieces(); ++i) {
        m_view->setPartVisible(FirstPiece + i, i < released);
        float z = down;
        if (st[size_t(p.step)].kind == wire::SimStep::Drop && st[size_t(p.step)].piece == i) z = float(p.u * p.u) * down;
        QMatrix4x4 m;
        m.translate(0, 0, -z);
        m_view->setPartTransform(FirstPiece + i, m);
    }
    // Tel ve kılavuzlar: tel eğikse kılavuzlar telin uzantısında durur
    const double h = m_sim->height(), gap = std::max(6.0, h * 0.4);
    const QVector3D tilt = (p.up - p.low) / float(h);
    const QVector3D a = p.low - tilt * float(gap), b = p.up + tilt * float(gap);
    QMatrix4x4 w(b.x() - a.x(), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1);
    w.setToIdentity();
    w.setColumn(2, QVector4D(b - a, 0));
    w.setColumn(3, QVector4D(a, 1));
    m_view->setPartTransform(Wire, w);
    m_view->setPartVisible(Wire, p.threaded);
    QMatrix4x4 u, l;
    u.translate(b);
    l.translate(a);
    m_view->setPartTransform(UpHead, u);
    m_view->setPartTransform(LowHead, l);
    lines(p);

    const wire::SimStep &s = st[size_t(p.step)];
    const wire::Program &pr = m_sim->program();
    const wire::Run &r = pr.runs[size_t(s.run)];
    QString what;
    switch (s.kind) {
    case wire::SimStep::Move: what = QStringLiteral("Boşta gidiş"); break;
    case wire::SimStep::Thread: what = QStringLiteral("Tel takılıyor"); break;
    case wire::SimStep::Drop: what = m_s.kind == wire::CutKind::Punch ? QStringLiteral("Parça düştü") : QStringLiteral("Göbek düştü"); break;
    default: what = r.tab ? (r.pass == 1 ? QStringLiteral("Bağ kesiliyor") : QStringLiteral("Bağ yeri, %1. paso").arg(r.pass)) : r.pass == 1 ? QStringLiteral("Kaba kesim") : QStringLiteral("%1. paso").arg(r.pass);
    }
    QString part;
    if (m_s.tabs && pr.day > 0) part = s.run < pr.day ? QStringLiteral("  ·  Gece bölümü") : QStringLiteral("  ·  Bağ bölümü (başında durun)");
    m_info->setText(QStringLiteral("<b>Kontur %1 / %2</b>  ·  %3%4  ·  %5 / %6").arg(wire::contourNo(m_cuts, r.cut)).arg(wire::contourNo(m_cuts, int(m_cuts.size()) - 1)).arg(what, part, simClock(m_t), simClock(total())));
}
