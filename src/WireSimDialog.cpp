#include "WireSimDialog.h"
#include "DialogUndo.h"
#include "Art.h"
#include "MachineParts.h"
#include "MachineStage.h"
#include "NcPanel.h"
#include "SimUi.h"
#include "Theme.h"
#include "Viewer.h"
#include "WireContour.h"
#include "WireGauges.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kTick = 33;
constexpr float kGlass = 0.80f;
constexpr int kBar = 10000;
constexpr double kPi = 3.14159265358979323846;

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
        b.box(alongX ? QVector3D(off, 0, h - len / 2 - h * 0.5f) : QVector3D(0, off, h - len / 2 - h * 0.5f), {leg, leg, len}, machine::paint(0.20f, 0.25f, 0.29f));
        b.cyl(double(std::min(w, d)) * 0.24, double(h), double(h) * 1.45, 6, bolt);
    }
    return m;
}
Mesh ball() {
    Mesh m;
    MeshBuild b(m);
    std::vector<QPointF> half;
    for (int k = 0; k <= 12; ++k) half.emplace_back(std::sin(kPi * k / 12), -std::cos(kPi * k / 12));
    b.revolve(half, 20, kBrass);
    return m;
}
QVector3D rgb(const QColor &c) { return {float(c.redF()), float(c.greenF()), float(c.blueF())}; }
double angleOf(const QVector3D &low, const QVector3D &up) {
    const QVector3D d = up - low;
    return std::atan2(std::hypot(double(d.x()), double(d.y())), double(d.z())) * 180 / kPi;
}
}  // namespace

WireSimDialog::WireSimDialog(const Drawing2D &d, std::vector<wire::Cut> cuts, const wire::Settings &s, QWidget *parent)
    : QDialog(parent), m_draw(d), m_cuts(std::move(cuts)), m_s(s) {
    setWindowTitle(QStringLiteral("3B Kesim Simülasyonu"));
    setWindowFlags(windowFlags() | Qt::WindowMaximizeButtonHint);
    resize(1280, 800);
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
    m_view->setMinimumSize(640, 420);
    m_view->setZoomToCursor(true);
    m_view->installEventFilter(this);
    m_view->setBackground(currentTheme().view1, currentTheme().view2);
    auto *mid = new QHBoxLayout;
    mid->addWidget(m_view, 1);
    m_side = new QWidget;
    m_side->setFixedWidth(420);
    {
        auto *sv = new QVBoxLayout(m_side);
        sv->setContentsMargins(0, 0, 0, 0);
        auto *l = new QLabel(QStringLiteral("X ve Y pabucun ortasıdır, X0 Y0 noktasına göre. Çıkıntı parça yüzünden ölçülür. Alttaki, parçanın altındaki altlıktır."));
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
    // ---- Görünümün üstündekiler ----
    auto *modes = new ModeBar(m_view);
    const auto pair = [this](QToolButton *a, QToolButton *b) {
        auto *g = new QButtonGroup(this);
        g->addButton(a);
        g->addButton(b);
        a->setChecked(true);
    };
    m_glassBtn = modes->add(QStringLiteral("Cam"), QStringLiteral("Parça cam gibi: telin açtığı duvar içeriden görünür"));
    m_solidBtn = modes->add(QStringLiteral("Katı"), QStringLiteral("Parça dolu görünür"));
    pair(m_glassBtn, m_solidBtn);
    m_passBtn = modes->add(QStringLiteral("Paso rengi"), QStringLiteral("Kaba kesim turuncu, ince pasolar mavi"));
    m_angleBtn = modes->add(QStringLiteral("Açı rengi"), QStringLiteral("Duvar telin yatış açısına göre boyanır: en yatık yer kırmızı"));
    pair(m_passBtn, m_angleBtn);
    m_headBtn = modes->add(QStringLiteral("Kafalar"), QStringLiteral("Üst ve alt kafayı göster / gizle"));
    m_headBtn->setChecked(true);
    m_followBtn = modes->add(QStringLiteral("Teli izle"), QStringLiteral("Kamera kesilen yeri yakından takip eder; tekerlekle yakınlaştır"));
    m_linesBox = new QComboBox;
    m_linesBox->addItem(QStringLiteral("Çizgi: kapalı"), int(Off));
    m_linesBox->addItem(QStringLiteral("Çizgi: satır başına"), int(PerLine));
    m_linesBox->addItem(QStringLiteral("Çizgi: sık"), int(Dense));
    m_linesBox->addItem(QStringLiteral("Çizgi: tüm yol önceden"), int(All));
    m_linesBox->setCurrentIndex(int(Dense));
    m_linesBox->setFocusPolicy(Qt::NoFocus);
    m_linesBox->setToolTip(QStringLiteral("Telin durduğu yerler üstten alta çizgiyle gösterilir. Koyu çizgi NC satırının bittiği yerdir."));
    modes->addPanel(m_linesBox);
    modes->show();
    connect(m_glassBtn, &QToolButton::toggled, this, &WireSimDialog::setGlass);
    connect(m_angleBtn, &QToolButton::toggled, this, &WireSimDialog::setAngleColors);
    connect(m_headBtn, &QToolButton::toggled, this, [this](bool on) { m_heads = on; refresh(); });
    connect(m_followBtn, &QToolButton::toggled, this, &WireSimDialog::setFollow);
    connect(m_linesBox, &QComboBox::currentIndexChanged, this, [this](int i) { setLines(m_linesBox->itemData(i).toInt()); });
    const auto card = [this](Qt::Corner corner, QWidget *w) {
        auto *c = new CornerFrame(m_view, corner);
        auto *l = new QVBoxLayout(c);
        l->setContentsMargins(4, 4, 4, 4);
        l->setSizeConstraint(QLayout::SetFixedSize);
        l->addWidget(w);
        c->show();
        return c;
    };
    buildStageBar();
    m_gauges = new WireGauges;
    card(Qt::BottomLeftCorner, m_gauges);
    m_legend = new WireLegend;
    card(Qt::BottomRightCorner, m_legend);
    m_stopBox = new CornerFrame(m_view, Qt::TopLeftCorner);
    m_stopBox->setDrop(112);
    {
        m_stopBox->setObjectName(QStringLiteral("simStop"));
        m_stopBox->setStyleSheet(QStringLiteral("#simStop{background:#FFF3D6;border:1px solid #C98A00;border-radius:10px;} #simStop QLabel{color:#5A3E00;}"));
        auto *l = new QHBoxLayout(m_stopBox);
        l->setSizeConstraint(QLayout::SetFixedSize);
        m_stopText = new QLabel;
        l->addWidget(m_stopText);
        auto *go = new QPushButton(QStringLiteral("Devam et"));
        go->setAutoDefault(false);
        go->setFocusPolicy(Qt::NoFocus);
        l->addWidget(go);
        connect(go, &QPushButton::clicked, this, [this] { play(true); });
    }
    // ---- Telle birlikte yürüyen program ----
    m_codeBox = new QWidget;
    m_codeBox->setFixedWidth(330);
    {
        auto *cv = new QVBoxLayout(m_codeBox);
        cv->setContentsMargins(0, 0, 0, 0);
        cv->setSpacing(4);
        cv->addWidget(new QLabel(QStringLiteral("<b>NC kod</b>  satıra tıkla, tel oraya gider")));
        m_code = new NcView;
        colorizeNc(m_code);
        cv->addWidget(m_code, 1);
        connect(m_code, &NcView::linePicked, this, [this](int line) { if (!m_syncing) gotoLine(line); });
    }
    m_code->installEventFilter(this);
    mid->addWidget(m_codeBox);
    mid->addWidget(m_side);
    m_side->hide();
    connect(m_clampBtn, &QToolButton::toggled, this, [this](bool on) {
        m_side->setVisible(on);
        m_codeBox->setVisible(!on);
    });
    v->addLayout(mid, 1);
    auto *bar = new QHBoxLayout;
    m_play = simPlayButton();
    m_play->setToolTip(QStringLiteral("Oynat / durdur"));
    m_bar = new TimeBar;
    m_bar->setRange(0, kBar);
    m_speed = new QComboBox;
    for (int k : {10, 50, 200, 1000, 5000}) m_speed->addItem(QStringLiteral("%1×").arg(k), k);
    m_speed->setToolTip(QStringLiteral("Oynatma hızı (gerçek sürenin katı)"));
    auto *back = simButton(QStringLiteral("skip-back"), QStringLiteral("Önceki satır (sol ok)")), *next = simButton(QStringLiteral("skip-forward"), QStringLiteral("Sonraki satır (sağ ok)"));
    connect(back, &QToolButton::clicked, this, [this] { stepLine(-1); });
    connect(next, &QToolButton::clicked, this, [this] { stepLine(1); });
    m_stopBtn = new QToolButton;
    m_stopBtn->setText(QStringLiteral("M00'da dur"));
    m_stopBtn->setToolTip(QStringLiteral("Oynatma, tezgahın durduğu yerlerde durur; çubukta kırmızı köşeyle gösterilir"));
    m_stopBtn->setCheckable(true);
    m_stopBtn->setChecked(true);
    m_stopBtn->setFocusPolicy(Qt::NoFocus);
    bar->addWidget(m_play);
    bar->addWidget(back);
    bar->addWidget(next);
    bar->addWidget(m_bar, 1);
    bar->addWidget(m_stopBtn);
    bar->addWidget(m_speed);
    for (const auto &[key, run] : std::initializer_list<std::pair<int, std::function<void()>>>{
             {Qt::Key_Space, [this] { play(!m_playing); }}, {Qt::Key_Left, [this] { stepLine(-1); }}, {Qt::Key_Right, [this] { stepLine(1); }}})
        connect(new QShortcut(QKeySequence(key), this), &QShortcut::activated, this, run);
    int which = 0;
    for (const char *txt : {"3B", "Üst", "Ön", "Sağ"}) {
        auto *b = new QToolButton;
        b->setText(QString::fromUtf8(txt));
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, this, [this, which] { look(which); });
        ++which;
        bar->addWidget(b);
    }
    v->addLayout(bar);
    m_timer = new QTimer(this);
    m_timer->setInterval(kTick);
    connect(m_play, &QToolButton::clicked, this, [this] { play(!m_playing); });
    connect(m_bar, &QSlider::valueChanged, this, [this](int x) { if (!m_syncing) setTime(double(x) / kBar * total()); });
    connect(m_timer, &QTimer::timeout, this, [this] {
        advance(kTick / 1000.0 * m_speed->currentData().toInt());
        if (m_t >= total()) play(false);
    });
    connect(m_height, &QDoubleSpinBox::valueChanged, this, [this](double h) { rebuild(h); });
    fillClamps();
    for (QWidget *w : std::initializer_list<QWidget *>{m_bar, m_play, m_speed, m_glassBtn, m_solidBtn, m_passBtn, m_angleBtn, m_headBtn, m_followBtn, m_stopBtn, m_linesBox, m_clampBtn})
        w->setProperty("fcNoUndo", true);  // görünüm ve oynatma adım sayılmaz
    m_table->setProperty("fcKept", true);
    dialogundo::keep(this, &m_s.clamps, [this] {
        QByteArray k;
        for (const wire::Clamp &c : m_s.clamps)
            for (double v : {c.at.x(), c.at.y(), c.w, c.d, c.h, c.below ? 1.0 : 0.0}) k += QByteArray::number(v, 'g', 9) + ' ';
        return k;
    }, [this] {
        fillClamps();
        clampsChanged();
    });
    rebuild(m_height->value());
    m_view->setMeshGlass(kGlass);
    look(0);
    showStage(true);
}

void WireSimDialog::rebuild(double height) {
    play(false);
    m_sim = std::make_unique<wire::Sim>(m_draw, m_cuts, m_s, height);
    m_released = m_baseStep = -1;
    m_nc = wire::syncNc(*m_sim, m_cuts, m_s);
    if (const QString code = m_nc.text.join(QLatin1Char('\n')); m_code->toPlainText() != code) {
        m_syncing = true;
        m_code->setPlainText(code);
        m_syncing = false;
        m_line = -1;
    }
    trace();
    const Bounds b = m_sim->bounds();
    const double span = std::max(b.size().x(), b.size().y());
    std::vector<Mesh> parts(FirstPiece);
    {
        MeshBuild w(parts[Wire]);
        w.cyl(1, 0, 1, 12, kBrass);
    }
    m_wireR = std::clamp(span * 0.0022, 0.12, 0.8);  // gerçek tel görünmeyecek kadar ince
    parts[UpDot] = parts[LowDot] = ball();
    // Bağlama varsa kafa gerçek çapında çizilir
    const double size = m_s.clamps.empty() ? std::clamp(span * 0.045, 3.0, 14.0) : m_s.headDia / 2 / 1.08;
    parts[UpHead] = head(size, true);
    parts[LowHead] = head(size, false);
    parts[HitHead] = head(size, true, true);
    for (int i = 0; i < m_sim->pieces(); ++i) {
        Mesh m = m_sim->piece(i);
        const bool punch = m_s.kind == wire::CutKind::Punch;
        smoothNormals(m);
        m.colors.assign(m.triangles.size(), punch ? kPiece : kSlug);
        parts.push_back(std::move(m));
    }
    const QPointF centre((double(b.min.x()) + double(b.max.x())) / 2, (double(b.min.y()) + double(b.max.y())) / 2);
    updateHits();
    for (int i = 0; i < int(m_s.clamps.size()); ++i)
        parts.push_back(clampMesh(m_s.clamps[size_t(i)], height, centre, std::any_of(m_hits.begin(), m_hits.end(), [&](const wire::ClampHit &h) { return h.clamp == i; })));
    if (m_stageView != 0) buildStage();
    if (m_stageView != 0 && m_stage->ok()) {
        m_stage->attach(std::move(parts));
        placeBody();
    } else {
        if (m_stage) m_stage->detach();
        m_view->setParts(std::move(parts));
    }
    {
        Viewer::Real R;
        R.kind = 4;
        m_view->setReal(R);
    }
    m_view->setMeshGlass(m_glass ? kGlass : 0);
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
    fit.expand(b.max + QVector3D(0, 0, float(size * 2 + (m_s.clamps.empty() ? std::max(6.0, height * 0.4) : m_s.headGap + size))));
    fit.expand(b.min - QVector3D(0, 0, float(height + size * 3)));
    m_view->setFitBox(fit);
    m_fitCentre = fit.center();
    m_fitScale = std::max(10.0, double(fit.size().length()) * 0.5 * 1.15);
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
    std::vector<TimeBar::Band> bands;
    for (size_t i = 0; i < st.size();) {
        size_t j = i + 1;
        while (j < st.size() && st[j].run == st[i].run) ++j;
        bands.push_back({int(st[i].t0 / total() * kBar), int(st[j - 1].t1 / total() * kBar), runs[size_t(st[i].run)].pass > 1 ? wiresim::fineColor() : wiresim::roughColor()});
        i = j;
    }
    std::vector<int> stops;
    for (const wire::NcStop &q : m_nc.stops) stops.push_back(int(q.t / total() * kBar));
    m_bar->setBands(std::move(bands), std::move(stops));
    m_legend->set(m_angle, m_most, std::any_of(runs.begin(), runs.end(), [](const wire::Run &q) { return q.pass > 1; }));
    int best = 0;
    while (best + 1 < m_speed->count() && total() / m_speed->itemData(best).toInt() > 60) ++best;
    m_speed->setCurrentIndex(best);
    setTime(0);
    showStage(false);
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
    if (on) showStop(nullptr);
    m_playing = on && m_sim && total() > 0;
    setPlayIcon(m_play, m_playing);
    if (m_playing) m_timer->start();
    else m_timer->stop();
    if (m_stage && m_stage->attached()) {
        if (m_playing && m_stage->control().manual()) refresh();  // elle hareketten programın yerine
        m_stopAt = m_playing && m_stage->single() && m_line >= 0 && m_line < int(m_nc.lines.size()) ? blockEnd() : -1;
        m_stage->setRunning(m_playing);
        syncStage(m_sim->at(m_t), true);
    }
}

// Her kesim adımının izi: telin durduğu yerler, yol noktalarının anı, aynı yeri yeniden kesen paso
void WireSimDialog::trace() {
    const auto &st = m_sim->steps();
    const auto &runs = m_sim->program().runs;
    m_trace.assign(st.size(), {});
    m_most = 0;
    const auto len = [](const wire::SimStep &s, size_t k) { return double(std::max((s.low[k] - s.low[k - 1]).length(), (s.up[k] - s.up[k - 1]).length())); };
    for (size_t i = 0; i < st.size(); ++i) {
        const wire::SimStep &s = st[i];
        if (s.kind != wire::SimStep::Cut) continue;
        Trace &t = m_trace[i];
        const wire::Run &r = runs[size_t(s.run)];
        double L = 0;
        for (size_t k = 1; k < s.low.size(); ++k) L += len(s, k);
        double at = 0;
        t.time.push_back(s.t0);
        for (size_t k = 1; k < s.low.size(); ++k) t.time.push_back(s.t0 + (s.t1 - s.t0) * (L > 0 ? (at += len(s, k)) / L : 1));
        for (size_t k = 0; k < s.low.size(); ++k) t.most = std::max(t.most, angleOf(s.low[k], s.up[k]));
        m_most = std::max(m_most, t.most);
        const bool noCore = i + 1 < st.size() && st[i + 1].kind == wire::SimStep::Lead && st[i + 1].run == s.run;  // iç içe halkalar: duvar değil
        if (noCore) continue;
        t.first = true;
        for (size_t j = 0; j < i; ++j) {
            const wire::Run &q = runs[size_t(st[j].run)];
            if (st[j].kind != wire::SimStep::Cut || m_trace[j].rules.empty() || q.cut != r.cut || q.tab != r.tab) continue;
            t.first = false;
            if (m_trace[j].next < 0 && q.pass < r.pass) m_trace[j].next = int(i);
        }
        // Aradaki çizgiler 1,5 mm'de bir; uzun yolda seyrelir. Satırlar çok sıksa hepsi çizilmez
        const double gap = std::max(1.5, L / 1500), knotGap = L / std::max<size_t>(1, s.knots.size());
        const bool dense = knotGap < 1.5;
        double since = 0;
        size_t knot = 0;
        t.rules.push_back({s.t0, s.low[0], s.up[0], 2});
        for (size_t k = 1; k < s.low.size(); ++k) {
            const double l = len(s, k);
            double from = 0;
            while (since + (l - from) >= gap) {
                from += gap - since;
                since = 0;
                if (l - from < gap * 0.25) break;  // hemen ardından satır sonu geliyor olabilir
                const float f = float(from / l);
                t.rules.push_back({t.time[k - 1] + (t.time[k] - t.time[k - 1]) * double(f), s.low[k - 1] + (s.low[k] - s.low[k - 1]) * f, s.up[k - 1] + (s.up[k] - s.up[k - 1]) * f, 1});
            }
            since += l - from;
            while (knot < s.knots.size() && size_t(s.knots[knot]) < k) ++knot;
            if (knot < s.knots.size() && size_t(s.knots[knot]) == k && (!dense || since >= 0.6 || k + 1 == s.low.size())) {
                t.rules.push_back({t.time[k], s.low[k], s.up[k], dense ? 0 : 2});
                since = 0;
            }
        }
    }
    // Kontur numaraları duvarın ortasında durur
    std::vector<Viewer::Label> labels;
    std::vector<int> have;
    for (size_t i = 0; i < st.size(); ++i) {
        if (m_trace[i].rules.empty()) continue;
        const int no = wire::contourNo(m_cuts, runs[size_t(st[i].run)].cut);
        if (std::find(have.begin(), have.end(), no) != have.end()) continue;
        have.push_back(no);
        const Rule &q = m_trace[i].rules[m_trace[i].rules.size() / 5];
        labels.push_back({q.low + (q.up - q.low) * 0.6f, QString::number(no), false});
    }
    m_view->setLabels(std::move(labels));
}

QVector3D WireSimDialog::colorOf(int run, const QVector3D &low, const QVector3D &up) const {
    if (m_angle) return rgb(wiresim::angleColor(m_most > 0.01 ? angleOf(low, up) / m_most : 0));
    return rgb(m_sim->program().runs[size_t(run)].pass > 1 ? wiresim::fineColor() : wiresim::roughColor());
}

void WireSimDialog::drawTrace(int i, const wire::SimPose &p, bool done, std::vector<Viewer::Segment> &out) const {
    const wire::SimStep &s = m_sim->steps()[size_t(i)];
    const Trace &t = m_trace[size_t(i)];
    if (s.kind != wire::SimStep::Cut && s.kind != wire::SimStep::Lead) return;
    const QVector3D z(0, 0, float(m_sim->height() * 0.002 + 0.03));
    // Üst ve alt yüzdeki yol
    double L = 0, at = 0;
    for (size_t k = 1; k < s.low.size(); ++k) L += double(std::max((s.low[k] - s.low[k - 1]).length(), (s.up[k] - s.up[k - 1]).length()));
    const double stop = done ? 1e18 : p.u * L;
    for (size_t k = 1; k < s.low.size() && at < stop; ++k) {
        at += double(std::max((s.low[k] - s.low[k - 1]).length(), (s.up[k] - s.up[k - 1]).length()));
        const QVector3D lo = at > stop ? p.low : s.low[k], up = at > stop ? p.up : s.up[k], c = colorOf(s.run, lo, up);
        const int w = t.rules.empty() ? 1 : 3;
        out.push_back({s.up[k - 1] + z, up + z, c, w});
        out.push_back({s.low[k - 1] - z, lo - z, c, w});
    }
    // Telin durduğu yerler; ince paso başlayınca kabanınkiler kalkar
    if (m_lines == Off || (t.next >= 0 && p.step >= t.next)) return;
    const QVector3D back = rgb(currentTheme().view2);
    for (const Rule &r : t.rules) {
        if (!done && r.t > m_t) break;
        if (r.width == 1 && m_lines == PerLine) continue;
        const QVector3D c = colorOf(s.run, r.low, r.up);
        out.push_back({r.low, r.up, r.width == 1 ? c * 0.6f + back * 0.4f : c * 0.88f, std::max(1, r.width)});
    }
}

void WireSimDialog::lines(const wire::SimPose &p) {
    const auto &st = m_sim->steps();
    if (p.step != m_baseStep) {
        m_doneLines.clear();
        for (int i = 0; i < p.step; ++i) drawTrace(i, p, true, m_doneLines);
        // Kesilmemiş yol: altta düz, üstte kesikli çizgi
        const Bounds b = m_sim->bounds();
        const float dash = std::max(0.6f, std::max(b.size().x(), b.size().y()) * 0.014f);
        const bool dark = currentTheme().dark;
        const QVector3D low = dark ? QVector3D(0.30f, 0.78f, 0.76f) : QVector3D(0.05f, 0.50f, 0.50f), up = dark ? QVector3D(0.76f, 0.58f, 0.96f) : QVector3D(0.45f, 0.25f, 0.68f);
        const QVector3D ghost = rgb(currentTheme().view2) * 0.72f + QVector3D(0.42f, 0.45f, 0.48f) * 0.28f, z(0, 0, float(m_sim->height() * 0.002 + 0.02));
        for (size_t i = size_t(p.step); i < st.size(); ++i) {
            if (!m_trace[i].first) continue;
            const wire::SimStep &s = st[i];
            float run = 0;
            for (size_t k = 1; k < s.low.size(); ++k) {
                m_doneLines.push_back({s.low[k - 1] - z, s.low[k] - z, low, 1});
                const float l = (s.up[k] - s.up[k - 1]).length();
                for (float a = 0; a < l;) {
                    const float phase = std::fmod(run + a, dash), left = (phase < dash * 0.6f ? dash * 0.6f : dash) - phase, e = std::min(l, a + std::max(left, dash * 0.01f));
                    if (phase < dash * 0.6f) m_doneLines.push_back({s.up[k - 1] + (s.up[k] - s.up[k - 1]) * (a / l) + z, s.up[k - 1] + (s.up[k] - s.up[k - 1]) * (e / l) + z, up, 1});
                    a = e;
                }
                run += l;
            }
            if (m_lines == All)
                for (const Rule &r : m_trace[i].rules) m_doneLines.push_back({r.low, r.up, ghost, 1});
        }
    }
    std::vector<Viewer::Segment> seg = m_doneLines;
    if (p.step >= 0) drawTrace(p.step, p, false, seg);
    m_view->setOverlay(std::move(seg));
}

void WireSimDialog::addWall(Mesh &m, int i, const wire::SimPose &p, bool done) const {
    const wire::SimStep &s = m_sim->steps()[size_t(i)];
    const Trace &t = m_trace[size_t(i)];
    if (t.rules.empty()) return;
    for (size_t k = 1; k < s.low.size(); ++k) {
        if (!done && t.time[k - 1] >= m_t) break;
        const bool last = !done && t.time[k] > m_t;
        const QVector3D l0 = s.low[k - 1], u0 = s.up[k - 1], l1 = last ? p.low : s.low[k], u1 = last ? p.up : s.up[k];
        // Açı parça boyunca değişiyorsa (4 eksen) renk de adım adım değişir
        const int n = m_angle ? std::clamp(int(std::ceil(std::fabs(angleOf(l0, u0) - angleOf(l1, u1)) / 0.25)), 1, 40) : 1;
        for (int q = 0; q < n; ++q) {
            const float f0 = float(q) / float(n), f1 = float(q + 1) / float(n);
            const QVector3D a = l0 + (l1 - l0) * f0, b = l0 + (l1 - l0) * f1, c = u0 + (u1 - u0) * f0, d = u0 + (u1 - u0) * f1;
            const QVector3D rgbc = colorOf(s.run, (a + b) * 0.5f, (c + d) * 0.5f), col = machine::paint(rgbc.x(), rgbc.y(), rgbc.z());
            for (const auto &[x, y, z] : {std::tuple{a, b, d}, {a, d, c}}) {
                Triangle tr;
                tr.v[0] = x, tr.v[1] = y, tr.v[2] = z;
                const QVector3D nrm = QVector3D::crossProduct(y - x, z - x);
                if (nrm.lengthSquared() < 1e-14f) continue;
                tr.normal = nrm.normalized();
                m.triangles.push_back(tr);
                m.colors.push_back(col);
            }
        }
    }
}

// Telin açtığı duvar: biten adımlar bir kez, süren adım her karede örülür
void WireSimDialog::walls(const wire::SimPose &p) {
    if (p.step != m_baseStep) {
        Mesh m;
        for (int i = 0; i < p.step; ++i)
            if (const int next = m_trace[size_t(i)].next; next < 0 || p.step <= next) addWall(m, i, p, true);
        m_view->setPartMesh(WallDone, m);
        m_baseStep = p.step;
    }
    Mesh now;
    addWall(now, p.step, p, false);
    m_view->setPartMesh(WallNow, now);
    for (int part : {int(WallDone), int(WallNow)}) m_view->setPartGlass(part, m_lines == Off ? 0.55f : 0.76f);
}

void WireSimDialog::readings(const wire::SimPose &p) {
    const wire::SimStep &s = m_sim->steps()[size_t(p.step)];
    const wire::Run &r = m_sim->program().runs[size_t(s.run)];
    const wire::Cut &c = m_cuts[size_t(r.cut)];
    const double h = m_sim->height(), plane = wire::refPlane(m_s, h);
    const QVector3D way = p.up - p.low, at = p.low + way * float(c.xyuv() ? 0 : plane / h);
    WireGauges::State g;
    g.x = double(at.x());
    g.y = double(at.y());
    g.u = double(way.x());
    g.v = double(way.y());
    g.angle = p.threaded ? angleOf(p.low, p.up) : 0;
    for (size_t i = 0; i < m_trace.size(); ++i)
        if (m_sim->steps()[i].run == s.run) g.most = std::max(g.most, m_trace[i].most);
    for (double v : {3.0, 5.0, 10.0, 15.0, 30.0, 45.0, 60.0, 90.0})
        if (g.full = v; v >= m_most) break;
    // Parça, gidiş yönünün telafinin tersi tarafındadır
    const double dt = std::max(1e-3, (s.t1 - s.t0) * 1e-3);
    const wire::SimPose a = m_sim->at(std::max(s.t0 + 1e-6, m_t - dt)), b = m_sim->at(std::min(s.t1, m_t + dt));
    const QVector3D go = (b.low + b.up) - (a.low + a.up), part = r.right ? QVector3D(-go.y(), go.x(), 0) : QVector3D(go.y(), -go.x(), 0);
    g.lean = double(QVector3D::dotProduct(way, part));
    g.plane = c.xyuv() ? 0 : plane;
    g.height = h;
    g.planeName = m_s.machine == wire::Machine::Sodick && !c.xyuv() ? QStringLiteral("TP") : QStringLiteral("Z");
    m_gauges->set(g);
    m_axes[0] = g.x, m_axes[1] = g.y, m_axes[2] = g.u, m_axes[3] = g.v;
    m_view->setActiveLabel(QString::number(wire::contourNo(m_cuts, r.cut)));
}

void WireSimDialog::gotoLine(int line) {
    if (line < 0 || line >= int(m_nc.lines.size())) return;
    play(false);
    setTime(m_nc.lines[size_t(line)].to, line);
    for (const wire::NcStop &q : m_nc.stops)
        if (q.line == line) showStop(&q);
}

void WireSimDialog::stepLine(int dir) {
    if (const int i = m_nc.step(m_line, dir); i >= 0) gotoLine(i);
    else play(false), setTime(dir < 0 ? 0 : total());
}

// Tek blokta duracağı an: satırın sonu; satır bitmişse sıradaki hareketin sonu
double WireSimDialog::blockEnd() const {
    int i = m_line;
    while (i >= 0 && m_nc.lines[size_t(i)].to <= m_t + 1e-6) i = m_nc.step(i, 1);
    return i < 0 ? -1 : m_nc.lines[size_t(i)].to;
}

bool WireSimDialog::advance(double seconds) {
    const bool stage = m_playing && m_stage && m_stage->attached();
    const double to = m_t + seconds * (stage ? m_stage->feedFactor() : 1);
    if (stage && m_stopAt >= 0 && to >= m_stopAt) {  // tek blok: satırın sonunda durur
        const double e = m_stopAt;
        play(false);
        setTime(e);
        return true;
    }
    if (m_stopBtn->isChecked())
        for (const wire::NcStop &q : m_nc.stops) {
            // Üstünde durulan M00'dan devam edince aynı yerde bir daha durmaz
            if (q.t <= m_t + 1e-6 || q.t > to) continue;
            play(false);
            setTime(q.t, q.line);
            showStop(&q);
            return true;
        }
    setTime(to);
    return false;
}

void WireSimDialog::showStop(const wire::NcStop *q) {
    if (!q) {
        m_stopBox->hide();
        return;
    }
    const wire::SimPose p = m_sim->at(q->t);
    const wire::SimStep &s = m_sim->steps()[size_t(std::max(0, p.step))];
    const int no = wire::contourNo(m_cuts, m_sim->program().runs[size_t(s.run)].cut);
    const bool punch = m_s.kind == wire::CutKind::Punch;
    m_stopText->setText(q->beforeTab ? QStringLiteral("<b>M00: program durdu.</b> Bağ kesilmeden önce %1 tut.").arg(punch ? QStringLiteral("parçayı") : QStringLiteral("göbeği"))
                                     : QStringLiteral("<b>M00: program durdu.</b> Kontur %1, düşen %2 al.").arg(no).arg(punch ? QStringLiteral("parçayı") : QStringLiteral("göbeği")));
    m_stopBox->show();
    m_stopBox->place();
}

void WireSimDialog::setGlass(bool on) {
    m_glass = on;
    (on ? m_glassBtn : m_solidBtn)->setChecked(true);
    m_view->setMeshGlass(on ? kGlass : 0);
}

void WireSimDialog::setAngleColors(bool on) {
    m_angle = on;
    (on ? m_angleBtn : m_passBtn)->setChecked(true);
    const auto &runs = m_sim->program().runs;
    m_legend->set(on, m_most, std::any_of(runs.begin(), runs.end(), [](const wire::Run &q) { return q.pass > 1; }));
    static_cast<CornerFrame *>(m_legend->parentWidget())->place();
    m_baseStep = -1;
    refresh();
}

void WireSimDialog::setLines(int mode) {
    m_lines = mode;
    m_linesBox->setCurrentIndex(m_linesBox->findData(mode));
    m_baseStep = -1;
    refresh();
}

void WireSimDialog::setFollow(bool on) {
    m_follow = on;
    m_followBtn->setChecked(on);
    if (on && m_stageView < 2) m_view->lookAt({}, float(std::min(m_fitScale, std::clamp(m_sim->height() * 1.1, 14.0, 80.0))));
    else fitView();
    refresh();
}

// Parça, alttaki göstergelerin üstünde kalan yere sığar
void WireSimDialog::fitView() {
    if (m_stageView > 1 && m_look == 0) {
        showStage(true);
        return;
    }
    m_view->fitAll();
    if (m_stageView != 0) return;
    const QMatrix4x4 v = m_view->currentView();
    const float s = m_view->viewScale() * 1.02f;
    m_view->lookAt(m_fitCentre - QVector3D(v(1, 0), v(1, 1), v(1, 2)) * s * 0.16f, s);
}

void WireSimDialog::look(int view) {
    m_look = view;
    m_view->setParallel(view != 0);
    constexpr Viewer::View to[4] = {Viewer::View::Iso, Viewer::View::Top, Viewer::View::Front, Viewer::View::Right};
    m_view->setView(to[std::clamp(view, 0, 3)]);
    fitView();
    if (m_follow) setFollow(true);
    else refresh();
}

bool WireSimDialog::eventFilter(QObject *o, QEvent *e) {
    if (o == m_view && e->type() == QEvent::Wheel) QTimer::singleShot(0, this, [this] { refresh(); });  // telin ekrandaki kalınlığı aynı kalsın
    if (o == m_code && e->type() == QEvent::ShortcutOverride) {  // kodda da boşluk ve oklar simülasyonu yürütür
        const int k = static_cast<QKeyEvent *>(e)->key();
        if (static_cast<QKeyEvent *>(e)->modifiers() == Qt::NoModifier && (k == Qt::Key_Space || k == Qt::Key_Left || k == Qt::Key_Right)) {
            e->ignore();
            return true;
        }
    }
    return QDialog::eventFilter(o, e);
}

void WireSimDialog::setTime(double t, int line) {
    m_t = std::clamp(t, 0.0, total());
    showStop(nullptr);
    m_syncing = true;
    m_bar->setValue(total() > 0 ? int(m_t / total() * kBar) : 0);
    if (!m_nc.lines.empty()) {
        const int now = line >= 0 ? line : m_nc.lineAt(m_t);
        if (now != m_line || m_code->textCursor().blockNumber() != now) {
            m_line = now;
            if (m_code->textCursor().blockNumber() != now) {  // tıklanan satır yerinden oynamaz
                m_code->gotoLine(now);
                const int rows = m_code->viewport()->height() / std::max(1, m_code->fontMetrics().lineSpacing());
                m_code->verticalScrollBar()->setValue(std::max(0, now - rows * 2 / 5));
                m_code->horizontalScrollBar()->setValue(0);
            }
        }
    }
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
    placeWire(p.low, p.up);
    for (int part : {Wire, UpDot, LowDot}) m_view->setPartVisible(part, p.threaded);
    // Üstten bakışta kafa kesilen yeri örter; bağlama varken çarpma için durur
    const bool heads = m_heads && !(m_look == 1 && m_s.clamps.empty()) && !(m_stage && m_stage->attached() && m_s.clamps.empty());
    m_view->setPartVisible(UpHead, heads);
    m_view->setPartVisible(LowHead, heads);
    // Çarpma yerindeki kırmızı kafa; gerçek kafa oraya gelince onun yerine geçer
    if (!m_hits.empty()) {
        const QPointF off = (m_hits[0].upper ? b : a).toPointF() - m_hits[0].at;
        const bool here = std::hypot(off.x(), off.y()) < 1;
        m_view->setPartVisible(m_hits[0].upper ? UpHead : LowHead, heads && !here);
    }
    lines(p);
    walls(p);
    readings(p);
    syncStage(p, !m_playing);
    if (m_follow && m_stageView < 2) m_view->lookAt((p.low + p.up) * 0.5f);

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
