#include "WireSimDialog.h"
#include "Art.h"
#include "MachineParts.h"
#include "SimUi.h"
#include "Theme.h"
#include "Viewer.h"
#include "WireContour.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kTick = 33;
constexpr int kBar = 10000;

const QVector3D kBrass(0.86f, 0.62f, 0.20f), kSteel(0.52f, 0.55f, 0.60f), kPiece(0.30f, 0.62f, 0.44f), kSlug(0.80f, 0.50f, 0.30f);

// Tel kılavuzu: ucu (z = 0) parçaya bakan koni
Mesh head(double size, bool upper, bool hit = false) {
    Mesh m;
    MeshBuild b(m);
    if (!upper) b.xf.rotate(180, 1, 0, 0);
    const double r = size;
    b.revolve({{0.0, 0.0}, {0.35 * r, 0.0}, {0.5 * r, 0.25 * r}, {r, 1.1 * r}, {r, 1.9 * r}, {0.0, 1.9 * r}}, 40, hit ? machine::paint(0.86f, 0.20f, 0.10f) : machine::ground(0.62f, 0.65f, 0.70f));
    b.revolve({{r * 1.01, 1.25 * r}, {r * 1.08, 1.3 * r}, {r * 1.08, 1.6 * r}, {r * 1.01, 1.65 * r}}, 40, machine::paint(0.12f, 0.30f, 0.62f));
    return m;
}
// Bağlama pabucu: çubuk, cıvata ve tablaya inen ayak (z = 0 parça yüzü, yukarı doğru)
Mesh clampMesh(const wire::Clamp &c, double thick, QPointF centre, bool hit) {
    Mesh m;
    MeshBuild b(m);
    const QVector3D dark = hit ? machine::paint(0.86f, 0.26f, 0.08f) : machine::paint(0.25f, 0.31f, 0.36f), bolt = machine::ground(0.16f, 0.18f, 0.20f);
    const float w = float(c.w), d = float(c.d), h = float(c.h);
    b.cbox({0, 0, h / 2}, {w, d, h}, std::min({w, d, h}) * 0.06f, dark);
    if (!c.below) {
        // Ayak, parçanın dışında kalan uçta
        const QPointF out = c.at - centre;
        const bool alongX = c.w >= c.d;
        const float side = float(alongX ? out.x() : out.y()) < 0 ? -1.f : 1.f, len = float(thick) + h;
        const float leg = std::min(w, d) * 0.55f, off = side * ((alongX ? w : d) / 2 - leg / 2);
        b.box(alongX ? QVector3D(off, 0, h - len / 2 - h * 0.5f) : QVector3D(0, off, h - len / 2 - h * 0.5f), {leg, leg, len}, dark * 0.8f);
        b.cyl(double(std::min(w, d)) * 0.24, double(h), double(h) * 1.45, 6, bolt);
    } else {
        b.xf.setToIdentity();
    }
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
    m_clampBtn = new QToolButton;
    m_clampBtn->setText(QStringLiteral("Bağlama"));
    m_clampBtn->setIcon(art::line(QStringLiteral("fence")));
    m_clampBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_clampBtn->setCheckable(true);
    m_clampBtn->setToolTip(QStringLiteral("Parçayı tutan pabuçlar ve kafa ölçüsü; çarpma varsa kesmeden önce uyarır"));
    top->addWidget(m_clampBtn);
    v->addLayout(top);
    m_warn = new QWidget;
    m_warn->setObjectName(QStringLiteral("clampWarn"));
    m_warn->setAttribute(Qt::WA_StyledBackground);
    m_warn->setStyleSheet(QStringLiteral("#clampWarn{background:#FDEEE6;border:1px solid #D8481B;border-radius:8px;} #clampWarn QLabel{color:#8A2A0B;}"));
    {
        auto *wl = new QHBoxLayout(m_warn);
        m_warnText = new QLabel;
        m_warnText->setWordWrap(true);
        wl->addWidget(m_warnText, 1);
        auto *go = new QPushButton(QStringLiteral("Yerini göster"));
        go->setAutoDefault(false);
        wl->addWidget(go);
        connect(go, &QPushButton::clicked, this, [this] { gotoHit(0); });
    }
    v->addWidget(m_warn);
    m_view = new Viewer;
    m_view->setSnapEnabled(false);
    m_view->setStockVisible(false);
    m_view->setMinimumSize(480, 320);
    m_view->setBackground(currentTheme().view1, currentTheme().view2);
    auto *mid = new QHBoxLayout;
    mid->addWidget(m_view, 1);
    m_side = new QWidget;
    m_side->setFixedWidth(420);
    {
        auto *sv = new QVBoxLayout(m_side);
        sv->setContentsMargins(0, 0, 0, 0);
        auto *l = new QLabel(QStringLiteral("X ve Y pabucun ortasıdır, çizimin sıfırına göre. Çıkıntı parça yüzünden ölçülür. Alttaki, parçanın altındaki altlıktır."));
        l->setWordWrap(true);
        sv->addWidget(l);
        m_table = new QTableWidget(0, 6);
        m_table->setHorizontalHeaderLabels({QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("X boyu"), QStringLiteral("Y boyu"), QStringLiteral("Çıkıntı"), QStringLiteral("Altta")});
        m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        m_table->verticalHeader()->setDefaultSectionSize(30);
        sv->addWidget(m_table, 1);
        auto *h = new QHBoxLayout;
        auto *add = new QPushButton(QStringLiteral("+ Pabuç")), *del = new QPushButton(QStringLiteral("− Sil")), *two = new QPushButton(QStringLiteral("Sağa ve sola koy"));
        for (QPushButton *b : {add, del, two}) b->setAutoDefault(false), h->addWidget(b);
        sv->addLayout(h);
        auto *f = new QFormLayout;
        m_headDia = new QDoubleSpinBox;
        m_headDia->setRange(5, 300);
        m_headDia->setSuffix(QStringLiteral(" mm"));
        m_headDia->setValue(s.headDia);
        m_headGap = new QDoubleSpinBox;
        m_headGap->setRange(0, 300);
        m_headGap->setSingleStep(0.1);
        m_headGap->setSuffix(QStringLiteral(" mm"));
        m_headGap->setValue(s.headGap);
        m_headGap->setToolTip(QStringLiteral("Kafa pabuçtan yukarıda çalışıyorsa bu aralığı yaz, çarpma sayılmaz."));
        f->addRow(QStringLiteral("Kafa çapı (tezgahta ölç)"), m_headDia);
        f->addRow(QStringLiteral("Kafa ile parça arası"), m_headGap);
        sv->addLayout(f);
        connect(add, &QPushButton::clicked, this, [this] {
            const Bounds b = m_sim->bounds();
            wire::Clamp c;
            c.at = QPointF(double(b.min.x()), double(b.max.y() + b.min.y()) / 2);
            m_s.clamps.push_back(c);
            fillClamps();
            clampsChanged();
        });
        connect(del, &QPushButton::clicked, this, [this] {
            if (m_s.clamps.empty()) return;
            const int r = m_table->currentRow() >= 0 ? m_table->currentRow() : int(m_s.clamps.size()) - 1;
            m_s.clamps.erase(m_s.clamps.begin() + r);
            fillClamps();
            clampsChanged();
        });
        connect(two, &QPushButton::clicked, this, [this] { cornerClamps(); });
        connect(m_table, &QTableWidget::itemChanged, this, [this] {
            if (m_filling) return;
            readClamps();
            clampsChanged();
        });
        for (QDoubleSpinBox *b : {m_headDia, m_headGap})
            connect(b, &QDoubleSpinBox::valueChanged, this, [this] {
                m_s.headDia = m_headDia->value();
                m_s.headGap = m_headGap->value();
                clampsChanged();
            });
    }
    mid->addWidget(m_side);
    m_side->hide();
    connect(m_clampBtn, &QToolButton::toggled, m_side, &QWidget::setVisible);
    v->addLayout(mid, 1);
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
    fillClamps();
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
    // Bağlama varsa kafa gerçek çapında çizilir
    const double size = m_s.clamps.empty() ? std::clamp(span * 0.045, 3.0, 14.0) : m_s.headDia / 2 / 1.08;
    parts[UpHead] = head(size, true);
    parts[LowHead] = head(size, false);
    parts[HitHead] = head(size, true, true);
    for (int i = 0; i < m_sim->pieces(); ++i) {
        Mesh m = m_sim->piece(i);
        const bool punch = m_s.kind == wire::CutKind::Punch;
        m.colors.assign(m.triangles.size(), punch ? kPiece : kSlug);
        parts.push_back(std::move(m));
    }
    const QPointF centre((double(b.min.x()) + double(b.max.x())) / 2, (double(b.min.y()) + double(b.max.y())) / 2);
    updateHits();
    for (int i = 0; i < int(m_s.clamps.size()); ++i)
        parts.push_back(clampMesh(m_s.clamps[size_t(i)], height, centre, std::any_of(m_hits.begin(), m_hits.end(), [&](const wire::ClampHit &h) { return h.clamp == i; })));
    m_view->setParts(std::move(parts));
    for (int i = 0; i < int(m_s.clamps.size()); ++i) {
        const wire::Clamp &c = m_s.clamps[size_t(i)];
        QMatrix4x4 m;
        m.translate(float(c.at.x()), float(c.at.y()), c.below ? 0.f : float(height));
        if (c.below) m.rotate(180, 1, 0, 0);
        m_view->setPartTransform(clampPart(i), m);
    }
    m_view->setPartVisible(HitHead, !m_hits.empty());
    if (!m_hits.empty()) {
        QMatrix4x4 m;
        m.translate(float(m_hits[0].at.x()), float(m_hits[0].at.y()), m_hits[0].upper ? float(height + m_s.headGap) : -float(m_s.headGap));
        if (!m_hits[0].upper) m.rotate(180, 1, 0, 0);
        m_view->setPartTransform(HitHead, m);
    }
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

void WireSimDialog::updateHits() {
    wire::Settings s = m_s;
    s.partHeight = m_sim->height();
    m_hits = wire::clampHits(m_cuts, s, m_sim->program());
    std::stable_sort(m_hits.begin(), m_hits.end(), [](const auto &a, const auto &b) { return a.depth > b.depth; });
    m_warn->setVisible(!m_hits.empty());
    QStringList t = wire::clampTexts(m_hits, m_cuts, m_sim->program(), wireui::contourNames(m_draw));
    if (t.size() > 3) t = t.mid(0, 3) << QStringLiteral("ve %1 yer daha.").arg(m_hits.size() - 3);
    m_warnText->setText(QStringLiteral("<b>Çarpma uyarısı.</b> %1 Pabucu kaydır ya da konturu ayrı bağlamada kes.").arg(t.join(QLatin1Char(' '))));
}

void WireSimDialog::gotoHit(int i) {
    if (i < 0 || i >= int(m_hits.size())) return;
    const wire::ClampHit &h = m_hits[size_t(i)];
    double best = 1e18, at = 0;
    for (const wire::SimStep &s : m_sim->steps()) {
        if (s.run != h.run || s.low.size() < 2 || (s.kind == wire::SimStep::Move) != h.rapid) continue;
        double L = 0, l = 0;
        for (size_t k = 1; k < s.low.size(); ++k) L += double((s.low[k] - s.low[k - 1]).length());
        for (size_t k = 1; k < s.low.size(); ++k) {
            const QPointF a = s.low[k - 1].toPointF(), ab = s.low[k].toPointF() - a;
            const double len = std::hypot(ab.x(), ab.y()), t = len > 0 ? std::clamp(QPointF::dotProduct(h.at - a, ab) / (len * len), 0.0, 1.0) : 0;
            const QPointF q = a + ab * t - h.at;
            if (const double d = std::hypot(q.x(), q.y()); d < best) best = d, at = s.t0 + (s.t1 - s.t0) * (L > 0 ? (l + len * t) / L : 0);
            l += len;
        }
    }
    if (best < 1e17) play(false), setTime(at);
}

void WireSimDialog::showClamps(bool on) { m_clampBtn->setChecked(on); }

void WireSimDialog::cornerClamps() {
    const Bounds b = m_sim->bounds();
    m_s.clamps.clear();
    for (double x : {double(b.min.x()) - 5, double(b.max.x()) + 5}) {
        wire::Clamp c;
        c.at = QPointF(x, (double(b.min.y()) + double(b.max.y())) / 2);
        m_s.clamps.push_back(c);
    }
    fillClamps();
    clampsChanged();
}

void WireSimDialog::fillClamps() {
    m_filling = true;
    m_table->setRowCount(int(m_s.clamps.size()));
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const wire::Clamp &c = m_s.clamps[size_t(r)];
        const double v[5] = {c.at.x(), c.at.y(), c.w, c.d, c.h};
        for (int k = 0; k < 5; ++k) m_table->setItem(r, k, new QTableWidgetItem(QString::number(v[k], 'g', 7)));
        auto *it = new QTableWidgetItem;
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        it->setCheckState(c.below ? Qt::Checked : Qt::Unchecked);
        m_table->setItem(r, 5, it);
    }
    m_filling = false;
}

void WireSimDialog::readClamps() {
    for (int r = 0; r < m_table->rowCount() && r < int(m_s.clamps.size()); ++r) {
        wire::Clamp &c = m_s.clamps[size_t(r)];
        const auto num = [&](int k, double old, double least) {
            bool ok = false;
            const double v = QLocale::c().toDouble(m_table->item(r, k)->text().trimmed().replace(QLatin1Char(','), QLatin1Char('.')), &ok);
            return ok ? std::max(least, v) : old;
        };
        c.at = QPointF(num(0, c.at.x(), -1e6), num(1, c.at.y(), -1e6));
        c.w = num(2, c.w, 1);
        c.d = num(3, c.d, 1);
        c.h = num(4, c.h, 0.1);
        c.below = m_table->item(r, 5)->checkState() == Qt::Checked;
    }
    fillClamps();
}

void WireSimDialog::clampsChanged() {
    const double t = m_t;
    rebuild(m_sim->height());
    setTime(t);
    if (onClamps) onClamps(m_s.clamps, m_s.headDia, m_s.headGap);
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
    const double h = m_sim->height(), gap = m_s.clamps.empty() ? std::max(6.0, h * 0.4) : m_s.headGap;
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
    // Çarpma yerindeki kırmızı kafa; gerçek kafa oraya gelince onun yerine geçer
    if (!m_hits.empty()) {
        const QPointF off = (m_hits[0].upper ? b : a).toPointF() - m_hits[0].at;
        const bool here = std::hypot(off.x(), off.y()) < 1;
        m_view->setPartVisible(m_hits[0].upper ? UpHead : LowHead, !here);
    }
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
