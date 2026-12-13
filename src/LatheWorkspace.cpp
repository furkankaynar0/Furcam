// Torna modu ekranı
#include "LatheWorkspace.h"

#include "DwgImport.h"
#include "LatheDialogs.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <array>
#include <functional>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QRegularExpression>
#include <cmath>

using namespace lathe;

namespace {
const QColor kStock(240, 196, 130), kStockEdge(190, 130, 60), kPart(176, 186, 200), kPartEdge(52, 64, 82);
const QColor kRapid(220, 60, 60), kFeed(31, 95, 168), kThread(170, 60, 190), kChuck(95, 100, 110);

QPolygonF polyTo(const Poly &p, const std::function<QPointF(double, double)> &f, bool mirror) {
    QPolygonF q;
    for (const QPointF &pt : p) q << f(pt.x(), mirror ? -pt.y() : pt.y());
    return q;
}

class NcHl : public QSyntaxHighlighter {
public:
    explicit NcHl(QTextDocument *d) : QSyntaxHighlighter(d) {
        auto fmt = [](QColor c, bool bold = false) { QTextCharFormat f; f.setForeground(c); if (bold) f.setFontWeight(QFont::Bold); return f; };
        m_rules = {{QRegularExpression(QStringLiteral("\\([^)]*\\)")), fmt(QColor(110, 130, 110))},
                   {QRegularExpression(QStringLiteral("\\bG0?0\\b")), fmt(QColor(200, 60, 60), true)},
                   {QRegularExpression(QStringLiteral("\\bG\\d+")), fmt(QColor(31, 95, 168), true)},
                   {QRegularExpression(QStringLiteral("\\bM\\d+")), fmt(QColor(170, 60, 190), true)},
                   {QRegularExpression(QStringLiteral("\\bT\\d{4}")), fmt(QColor(200, 120, 0), true)},
                   {QRegularExpression(QStringLiteral("^N\\d+")), fmt(QColor(0, 120, 120), true)}};
    }
protected:
    void highlightBlock(const QString &text) override {
        for (auto &r : m_rules) {
            auto it = r.first.globalMatch(text);
            while (it.hasNext()) { auto m = it.next(); setFormat(int(m.capturedStart()), int(m.capturedLength()), r.second); }
        }
    }
private:
    std::vector<std::pair<QRegularExpression, QTextCharFormat>> m_rules;
};

constexpr int kRoleOp = Qt::UserRole + 1;
}  // namespace

// ============================================================================
// LatheView
// ============================================================================

LatheView::LatheView(QWidget *parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(400, 300);
    setFocusPolicy(Qt::StrongFocus);
}

void LatheView::setJob(const Job *job) {
    m_job = job;
    m_fitted = false;
    fit();
}

void LatheView::setTool(const Tool *t, double z, double r, double c) {
    m_tool = t;
    m_tz = z;
    m_tr = r;
    m_tc = c;
    update();
}

void LatheView::fit() {
    if (!m_job || width() < 10) return;
    const Stock &s = m_job->stock;
    const double z0 = s.faceAllow - s.length - 5, z1 = s.faceAllow + 15;
    const double r1 = s.diameter / 2 + 25;
    const double sw = (width() - 40) / (z1 - z0), sh = (height() - 50) / (2 * r1);
    m_s = std::max(0.05, std::min(sw, sh));
    m_ox = 20 + (width() - 40 - (z1 - z0) * m_s) / 2 - z0 * m_s;
    m_oy = height() / 2.0;
    m_fitted = true;
    update();
}

void LatheView::resizeEvent(QResizeEvent *) {
    if (!m_fitted) fit();
    else {
        m_oy = height() / 2.0;
    }
}

void LatheView::wheelEvent(QWheelEvent *e) {
    const QPointF mp = e->position();
    const QPointF w = toWorld(mp);
    const double f = std::pow(1.0015, e->angleDelta().y());
    m_s = std::clamp(m_s * f, 0.02, 400.0);
    m_ox = mp.x() - w.x() * m_s;
    m_oy = mp.y() + w.y() * m_s;
    update();
}

void LatheView::mousePressEvent(QMouseEvent *e) {
    m_drag = e->pos();
    m_dragging = true;
}
void LatheView::mouseMoveEvent(QMouseEvent *e) {
    m_mouse = e->position();
    if (m_dragging && (e->buttons() & (Qt::LeftButton | Qt::MiddleButton | Qt::RightButton))) {
        const QPoint d = e->pos() - m_drag;
        m_ox += d.x();
        m_oy += d.y();
        m_drag = e->pos();
    }
    update();
}
void LatheView::mouseReleaseEvent(QMouseEvent *) { m_dragging = false; }

void LatheView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const bool dark = pal.color(QPalette::Window).lightness() < 110;
    QLinearGradient bg(0, 0, 0, height());
    bg.setColorAt(0, dark ? QColor(42, 46, 54) : QColor(250, 251, 253));
    bg.setColorAt(1, dark ? QColor(28, 30, 36) : QColor(222, 229, 238));
    p.fillRect(rect(), bg);
    const QColor textC = dark ? QColor(220, 225, 232) : QColor(40, 52, 70);
    if (!m_job) return;
    auto S = [this](double z, double r) { return toScreen(z, r); };
    const Stock &st = m_job->stock;
    const Profile &pr = m_job->profile;

    // ızgara
    {
        double step = 10;
        while (step * m_s < 40) step *= 2;
        while (step * m_s > 160) step /= 2;
        p.setPen(QPen(dark ? QColor(60, 66, 76) : QColor(226, 232, 240), 1));
        const QPointF w0 = toWorld(QPointF(0, height())), w1 = toWorld(QPointF(width(), 0));
        for (double z = std::floor(w0.x() / step) * step; z <= w1.x(); z += step) p.drawLine(S(z, w0.y()), S(z, w1.y()));
        for (double r = std::floor(w0.y() / step) * step; r <= w1.y(); r += step) p.drawLine(S(w0.x(), r), S(w1.x(), r));
    }

    // ayna çeneleri
    {
        const double zc = st.chuckZ(), zb = st.faceAllow - st.length - 4;
        const double R = st.diameter / 2;
        for (int m : {1, -1}) {
            QRectF jr(S(zb, m * (R + 18)), S(zc, m * R));
            p.setPen(QPen(kChuck.darker(140), 1));
            p.setBrush(kChuck);
            p.drawRect(jr.normalized());
            QRectF body(S(zb - 30, m * (R + 60)), S(zb, m * 2));
            p.setBrush(kChuck.darker(120));
            p.drawRect(body.normalized());
        }
    }

    // kütük (veya simülasyonda kalan malzeme)
    for (int m : {1, -1}) {
        p.setPen(QPen(kStockEdge, 1));
        p.setBrush(QColor(kStock.red(), kStock.green(), kStock.blue(), m_remaining ? 235 : 150));
        const Region reg = m_remaining ? *m_remaining : stockRegion(st);
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        for (const Poly &q : reg) path.addPolygon(polyTo(q, S, m < 0));
        p.drawPath(path);
    }

    // parça kesiti
    if (pr.valid()) {
        const Poly sec = pr.section();
        for (int m : {1, -1}) {
            QPolygonF poly = polyTo(sec, S, m < 0);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(kPart.red(), kPart.green(), kPart.blue(), m_remaining ? 70 : 200));
            if (!m_remaining || m < 0) p.drawPolygon(poly);
            p.setPen(QPen(kPartEdge, m_remaining ? 1.0 : 1.6));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(poly);
        }
    }

    // eksen ve sıfır noktası
    p.setPen(QPen(QColor(200, 60, 60), 1, Qt::DashDotLine));
    p.drawLine(QPointF(0, m_oy), QPointF(width(), m_oy));
    {
        const QPointF o = S(0, 0);
        p.setPen(QPen(QColor(31, 95, 168), 2));
        p.drawLine(o, o + QPointF(40, 0));
        p.drawLine(o, o + QPointF(0, -40));
        p.drawText(o + QPointF(42, 4), QStringLiteral("Z"));
        p.drawText(o + QPointF(-4, -44), QStringLiteral("X"));
        p.setBrush(Qt::white);
        p.drawEllipse(o, 4, 4);
    }

    // takım yolları (üst yarı)
    for (int oi = 0; oi < int(m_job->ops.size()); ++oi) {
        const Operation &op = m_job->ops[oi];
        if (!m_allPaths && oi != m_sel) continue;
        if (m_limOp >= 0 && oi > m_limOp) break;
        const bool selected = oi == m_sel || m_sel < 0;
        const int alpha = selected ? 255 : 70;
        const int nm = (m_limOp == oi && m_limMove >= 0) ? std::min<int>(int(op.moves.size()), m_limMove + 1) : int(op.moves.size());
        for (int i = 1; i < nm; ++i) {
            const Move &a = op.moves[i - 1], &b = op.moves[i];
            QColor c = b.type == Move::Rapid ? kRapid : b.type == Move::Thread ? kThread : kFeed;
            c.setAlpha(alpha);
            QPen pen(c, b.type == Move::Rapid ? 1.0 : (selected ? 1.6 : 1.0), b.type == Move::Rapid ? Qt::DashLine : Qt::SolidLine);
            p.setPen(pen);
            p.drawLine(S(a.z, a.r), S(b.z, b.r));
        }
    }

    // takım
    if (m_tool) {
        const Poly sh = m_tool->shape2D();
        QPolygonF poly;
        for (const QPointF &q : sh) poly << S(q.x() + m_tz, q.y() + m_tr);
        p.setPen(QPen(QColor(120, 90, 20), 1.5));
        p.setBrush(m_tool->isLive() ? QColor(80, 170, 90, 230) : QColor(214, 168, 60, 235));
        p.drawPolygon(poly);
        // tutucu (basit): ucun arkasında
        p.setPen(QPen(QColor(60, 65, 75), 1));
        p.setBrush(QColor(90, 95, 105, 200));
        double zmin = 1e9, zmax = -1e9, rmin = 1e9, rmax = -1e9;
        for (const QPointF &q : sh) { zmin = std::min(zmin, q.x()); zmax = std::max(zmax, q.x()); rmin = std::min(rmin, q.y()); rmax = std::max(rmax, q.y()); }
        if (m_tool->isInternal()) p.drawRect(QRectF(S(m_tz + zmax - 2, m_tr + rmin + 1), S(m_tz + zmax + 60, m_tr + rmin - m_tool->dia * 0.4)).normalized());
        else if (m_tool->kind == ToolKind::Drill || m_tool->kind == ToolKind::CenterDrill || m_tool->kind == ToolKind::LiveAxial) {
        } else p.drawRect(QRectF(S(m_tz + zmin, m_tr + rmax), S(m_tz + std::max(zmax, zmin + 25), m_tr + rmax + 25)).normalized());
        p.setPen(QPen(QColor(200, 40, 40), 1.5));
        const QPointF o = S(m_tz, m_tr);
        p.drawLine(o + QPointF(-5, 0), o + QPointF(5, 0));
        p.drawLine(o + QPointF(0, -5), o + QPointF(0, 5));
    }

    // bilgi
    p.setPen(textC);
    const QPointF w = toWorld(m_mouse);
    p.drawText(QRectF(8, height() - 22, width() - 16, 18), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Z %1   X %2 (çap)").arg(w.x(), 0, 'f', 3).arg(2 * w.y(), 0, 'f', 3));
    QString info = QStringLiteral("Kütük Ø%1 × %2   alın payı %3   ayna ağzı Z%4").arg(st.diameter).arg(st.length).arg(st.faceAllow).arg(st.chuckZ(), 0, 'f', 1);
    if (pr.valid()) info += QStringLiteral("   |   Parça Ø%1 × %2%3").arg(2 * pr.maxR, 0, 'f', 2).arg(-pr.zMin, 0, 'f', 2)
                               .arg(pr.inner.empty() ? QString() : QStringLiteral("  (delikli)"));
    p.drawText(QRectF(8, 6, width() - 16, 18), Qt::AlignLeft | Qt::AlignVCenter, info);
    if (!pr.valid()) {
        QFont f = p.font();
        f.setPointSizeF(f.pointSizeF() * 1.3);
        p.setFont(f);
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("TORNA: şeritten STEP / STL model veya DXF / DWG çizim açın\nya da \"Örnek Mil\" ile deneyin"));
    }
}

// ============================================================================
// LatheWorkspace
// ============================================================================

LatheWorkspace::LatheWorkspace(QWidget *parent) : QWidget(parent) {
    m_job.tools = standardTools();
    {
        // kayıtlı taret ve post ayarları
        QSettings s;
        const QByteArray t = s.value(QStringLiteral("lathe/tools")).toByteArray();
        if (!t.isEmpty()) {
            const QJsonArray a = QJsonDocument::fromJson(t).array();
            if (!a.isEmpty()) {
                m_job.tools.clear();
                for (const QJsonValue &v : a) { Tool tl; tl.fromJson(v.toObject()); m_job.tools.push_back(tl); }
            }
        }
        m_post.fromJson(QJsonDocument::fromJson(s.value(QStringLiteral("lathe/post")).toByteArray()).object());
    }
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    auto *split = new QSplitter(Qt::Horizontal);
    h->addWidget(split);
    m_tabs = new QTabWidget;
    m_tabs->addTab(buildPartTab(), QStringLiteral("Parça"));
    m_tabs->addTab(buildOpsTab(), QStringLiteral("İşlemler"));
    m_tabs->addTab(buildToolsTab(), QStringLiteral("Takımlar"));
    m_tabs->setMinimumWidth(300);
    split->addWidget(m_tabs);
    // orta: görünüm + simülasyon çubuğu
    {
        auto *mid = new QWidget;
        auto *v = new QVBoxLayout(mid);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        m_view = new LatheView;
        m_view->setJob(&m_job);
        v->addWidget(m_view, 1);
        auto *bar = new QWidget;
        auto *bl = new QHBoxLayout(bar);
        bl->setContentsMargins(6, 3, 6, 3);
        m_playBtn = new QToolButton;
        m_playBtn->setText(QStringLiteral("▶"));
        m_playBtn->setToolTip(QStringLiteral("Simülasyonu oynat / durdur"));
        auto *startBtn = new QToolButton;
        startBtn->setText(QStringLiteral("⏮"));
        startBtn->setToolTip(QStringLiteral("Başa"));
        auto *endBtn = new QToolButton;
        endBtn->setText(QStringLiteral("⏭"));
        endBtn->setToolTip(QStringLiteral("Sona (tüm talaş)"));
        auto *closeBtn = new QToolButton;
        closeBtn->setText(QStringLiteral("✕"));
        closeBtn->setToolTip(QStringLiteral("Simülasyonu kapat"));
        m_simSlider = new QSlider(Qt::Horizontal);
        m_simSpeed = new QComboBox;
        m_simSpeed->addItems({QStringLiteral("Yavaş"), QStringLiteral("Normal"), QStringLiteral("Hızlı"), QStringLiteral("Çok hızlı")});
        m_simSpeed->setCurrentIndex(1);
        m_simLabel = new QLabel(QStringLiteral("Simülasyon kapalı"));
        m_simLabel->setMinimumWidth(260);
        bl->addWidget(startBtn);
        bl->addWidget(m_playBtn);
        bl->addWidget(endBtn);
        bl->addWidget(m_simSlider, 1);
        bl->addWidget(m_simSpeed);
        bl->addWidget(m_simLabel);
        bl->addWidget(closeBtn);
        v->addWidget(bar);
        split->addWidget(mid);
        m_simTimer = new QTimer(this);
        m_simTimer->setInterval(40);
        connect(m_simTimer, &QTimer::timeout, this, [this] {
            const int step = std::array<int, 4>{1, 2, 6, 20}[std::clamp(m_simSpeed->currentIndex(), 0, 3)];
            const int v = m_simSlider->value() + step;
            if (v >= m_simSlider->maximum()) {
                m_simSlider->setValue(m_simSlider->maximum());
                m_simTimer->stop();
                m_playBtn->setText(QStringLiteral("▶"));
            } else
                m_simSlider->setValue(v);
        });
        connect(m_simSlider, &QSlider::valueChanged, this, [this](int v) { simSeek(v); });
        connect(m_playBtn, &QToolButton::clicked, this, [this] {
            if (!m_simOn) startSimulation();
            if (m_simTimer->isActive()) { m_simTimer->stop(); m_playBtn->setText(QStringLiteral("▶")); }
            else {
                if (m_simSlider->value() >= m_simSlider->maximum()) m_simSlider->setValue(0);
                m_simTimer->start();
                m_playBtn->setText(QStringLiteral("⏸"));
            }
        });
        connect(startBtn, &QToolButton::clicked, this, [this] { if (!m_simOn) startSimulation(); m_simSlider->setValue(0); });
        connect(endBtn, &QToolButton::clicked, this, [this] { if (!m_simOn) startSimulation(); m_simSlider->setValue(m_simSlider->maximum()); });
        connect(closeBtn, &QToolButton::clicked, this, [this] {
            m_simTimer->stop();
            m_simOn = false;
            m_playBtn->setText(QStringLiteral("▶"));
            m_view->setRemaining(nullptr);
            m_view->setTool(nullptr, 0, 0);
            m_view->setPathLimit(-1, -1);
            m_simLabel->setText(QStringLiteral("Simülasyon kapalı"));
        });
    }
    split->addWidget(buildNcPanel());
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 0);
    split->setSizes({330, 800, 330});
    refreshTools();
    refreshOps();
    refreshInfo();
}

QWidget *LatheWorkspace::buildPartTab() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(6, 6, 6, 6);
    auto *g = new QGroupBox(QStringLiteral("Parça profili"));
    auto *f = new QFormLayout(g);
    m_axis = new QComboBox;
    m_axis->addItems({QStringLiteral("Otomatik"), QStringLiteral("X ekseni"), QStringLiteral("Y ekseni"), QStringLiteral("Z ekseni")});
    m_front = new QComboBox;
    m_front->addItems({QStringLiteral("Eksenin + ucu (sağ / üst)"), QStringLiteral("Eksenin - ucu (sol / alt)")});
    m_drawAxis = new QComboBox;
    m_drawAxis->addItems({QStringLiteral("Otomatik"), QStringLiteral("Y = 0 çizgisi"), QStringLiteral("Çizimin alt kenarı"), QStringLiteral("Çizimin ortası (tam kesit)")});
    f->addRow(QStringLiteral("Dönme ekseni (3D)"), m_axis);
    f->addRow(QStringLiteral("Alın (Z0) tarafı"), m_front);
    f->addRow(QStringLiteral("Eksen (2D çizim)"), m_drawAxis);
    m_partInfo = new QLabel;
    m_partInfo->setWordWrap(true);
    f->addRow(m_partInfo);
    v->addWidget(g);
    auto reex = [this] {
        if (m_block) return;
        m_job.setup.axis = m_axis->currentIndex() - 1;
        m_job.setup.frontAtMax = m_front->currentIndex() == 0;
        m_job.setup.drawAxis = m_drawAxis->currentIndex() - 1;
        reextract();
    };
    connect(m_axis, qOverload<int>(&QComboBox::currentIndexChanged), this, reex);
    connect(m_front, qOverload<int>(&QComboBox::currentIndexChanged), this, reex);
    connect(m_drawAxis, qOverload<int>(&QComboBox::currentIndexChanged), this, reex);

    auto *gs = new QGroupBox(QStringLiteral("Kütük (çubuk)"));
    auto *fs = new QFormLayout(gs);
    auto mk = [this](double lo, double hi, int dec) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setSuffix(QStringLiteral(" mm"));
        connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { syncStockFromUi(); });
        return s;
    };
    m_stD = mk(1, 2000, 2);
    m_stL = mk(1, 5000, 2);
    m_stFace = mk(0, 50, 2);
    m_stBore = mk(0, 2000, 2);
    m_stGrip = mk(0, 1000, 1);
    fs->addRow(QStringLiteral("Çap"), m_stD);
    fs->addRow(QStringLiteral("Boy"), m_stL);
    fs->addRow(QStringLiteral("Alın payı"), m_stFace);
    fs->addRow(QStringLiteral("İç çap (boru)"), m_stBore);
    fs->addRow(QStringLiteral("Aynada bağlama boyu"), m_stGrip);
    auto *fromPart = new QPushButton(QStringLiteral("Parçaya göre kütük"));
    fromPart->setToolTip(QStringLiteral("Çap: parça çapı + 2 mm (yukarı yuvarlanır), boy: parça + alın payı + kesme payı + bağlama"));
    connect(fromPart, &QPushButton::clicked, this, [this] { stockFromProfile(); });
    fs->addRow(fromPart);
    v->addWidget(gs);
    auto *post = new QPushButton(QStringLiteral("Tezgah / post ayarları…"));
    connect(post, &QPushButton::clicked, this, [this] { postSettingsDialog(); });
    v->addWidget(post);
    v->addStretch(1);
    syncStockToUi();
    return w;
}

QWidget *LatheWorkspace::buildOpsTab() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(2, 2, 2, 2);
    auto *tb = new QToolBar;
    tb->setIconSize(QSize(20, 20));
    auto *addMenu = new QMenu(this);
    for (int k = 0; k < int(OpKind::Count); ++k)
        addMenu->addAction(latheOpIcon(OpKind(k), 20), opKindName(OpKind(k)), this, [this, k] { addOperation(OpKind(k)); });
    auto *addBtn = new QToolButton;
    addBtn->setText(QStringLiteral("İşlem ekle"));
    addBtn->setIcon(latheOpIcon(OpKind::RoughOD, 20));
    addBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    addBtn->setPopupMode(QToolButton::InstantPopup);
    addBtn->setMenu(addMenu);
    tb->addWidget(addBtn);
    tb->addSeparator();
    tb->addAction(QStringLiteral("Düzenle"), this, [this] { if (m_sel >= 0) editOperation(m_sel); });
    tb->addAction(QStringLiteral("Sil"), this, [this] { deleteOp(); });
    tb->addAction(QStringLiteral("▲"), this, [this] { moveOp(-1); });
    tb->addAction(QStringLiteral("▼"), this, [this] { moveOp(1); });
    tb->addAction(QStringLiteral("Hesapla"), this, [this] { computeAll(); });
    v->addWidget(tb);
    m_opsTree = new QTreeWidget;
    m_opsTree->setHeaderLabels({QStringLiteral("İşlem"), QStringLiteral("Takım")});
    m_opsTree->setIconSize(QSize(28, 28));
    m_opsTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_opsTree->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(m_opsTree, 1);
    connect(m_opsTree, &QTreeWidget::itemSelectionChanged, this, [this] {
        auto *it = m_opsTree->currentItem();
        while (it && it->parent()) it = it->parent();
        m_sel = it ? it->data(0, kRoleOp).toInt() : -1;
        m_view->setSelectedOp(m_sel);
    });
    connect(m_opsTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        while (it && it->parent()) it = it->parent();
        if (it) editOperation(it->data(0, kRoleOp).toInt());
    });
    connect(m_opsTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu m;
        m.addAction(QStringLiteral("Düzenle…"), this, [this] { if (m_sel >= 0) editOperation(m_sel); });
        m.addAction(QStringLiteral("Kopyala"), this, [this] {
            if (m_sel < 0) return;
            Operation c = m_job.ops[m_sel];
            m_job.ops.insert(m_job.ops.begin() + m_sel + 1, c);
            opsChanged();
        });
        m.addAction(QStringLiteral("Sil"), this, [this] { deleteOp(); });
        m.addSeparator();
        m.addAction(QStringLiteral("Yukarı taşı"), this, [this] { moveOp(-1); });
        m.addAction(QStringLiteral("Aşağı taşı"), this, [this] { moveOp(1); });
        m.exec(m_opsTree->viewport()->mapToGlobal(pos));
    });
    return w;
}

QWidget *LatheWorkspace::buildToolsTab() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(2, 2, 2, 2);
    auto *tb = new QToolBar;
    tb->addAction(QStringLiteral("Yeni"), this, [this] {
        Tool t;
        int st = 1;
        for (const Tool &o : m_job.tools) st = std::max(st, o.station + 1);
        t.station = st;
        t.name = QStringLiteral("Yeni takım");
        LatheToolDialog d(t, this, &m_job.tools);
        if (d.exec() != QDialog::Accepted) return;
        m_job.tools.push_back(t);
        refreshTools();
    });
    tb->addAction(QStringLiteral("Takım Deposu..."), this, [this] { addFromLibrary(); });
    tb->addAction(QStringLiteral("Düzenle"), this, [this] {
        auto *it = m_toolsTree->currentItem();
        if (!it) return;
        const int i = it->data(0, kRoleOp).toInt();
        if (i < 0 || i >= int(m_job.tools.size())) return;
        LatheToolDialog d(m_job.tools[i], this, &m_job.tools);
        if (d.exec() == QDialog::Accepted) {
            for (Operation &o : m_job.ops) o.dirty = true;
            refreshTools();
            refreshOps();
        }
    });
    tb->addAction(QStringLiteral("Sil"), this, [this] {
        auto *it = m_toolsTree->currentItem();
        if (!it) return;
        const int i = it->data(0, kRoleOp).toInt();
        if (i >= 0 && i < int(m_job.tools.size())) m_job.tools.erase(m_job.tools.begin() + i);
        refreshTools();
    });
    tb->addAction(QStringLiteral("Standart taret"), this, [this] {
        if (QMessageBox::question(this, QStringLiteral("Standart taret"), QStringLiteral("Takım listesi 12 istasyonluk örnek taretle değiştirilsin mi?")) != QMessageBox::Yes) return;
        m_job.tools = standardTools();
        refreshTools();
    });
    v->addWidget(tb);
    m_toolsTree = new QTreeWidget;
    m_toolsTree->setHeaderLabels({QStringLiteral("T"), QStringLiteral("Takım"), QStringLiteral("Uç")});
    m_toolsTree->setIconSize(QSize(28, 28));
    m_toolsTree->setRootIsDecorated(false);
    v->addWidget(m_toolsTree, 1);
    connect(m_toolsTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        const int i = it->data(0, kRoleOp).toInt();
        if (i < 0 || i >= int(m_job.tools.size())) return;
        LatheToolDialog d(m_job.tools[i], this, &m_job.tools);
        if (d.exec() == QDialog::Accepted) {
            for (Operation &o : m_job.ops) o.dirty = true;
            refreshTools();
            refreshOps();
        }
    });
    return w;
}

QWidget *LatheWorkspace::buildNcPanel() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(4, 4, 4, 4);
    auto *h = new QHBoxLayout;
    auto *gen = new QPushButton(QStringLiteral("NC Kod Oluştur"));
    auto *save = new QPushButton(QStringLiteral("Kaydet…"));
    h->addWidget(gen);
    h->addWidget(save);
    v->addLayout(h);
    m_nc = new QPlainTextEdit;
    m_nc->setReadOnly(true);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(10);
    m_nc->setFont(mono);
    m_nc->setPlaceholderText(QStringLiteral("Fanuc 0i-TF Plus NC kodu burada görünecek."));
    new NcHl(m_nc->document());
    v->addWidget(m_nc, 1);
    m_ncInfo = new QLabel;
    m_ncInfo->setWordWrap(true);
    v->addWidget(m_ncInfo);
    connect(gen, &QPushButton::clicked, this, [this] { generateNc(); });
    connect(save, &QPushButton::clicked, this, [this] { saveNc(); });
    w->setMinimumWidth(260);
    return w;
}

void LatheWorkspace::showTab(int i) { m_tabs->setCurrentIndex(i); }

void LatheWorkspace::syncStockToUi() {
    m_block = true;
    m_stD->setValue(m_job.stock.diameter);
    m_stL->setValue(m_job.stock.length);
    m_stFace->setValue(m_job.stock.faceAllow);
    m_stBore->setValue(m_job.stock.boreDia);
    m_stGrip->setValue(m_job.stock.grip);
    m_axis->setCurrentIndex(m_job.setup.axis + 1);
    m_front->setCurrentIndex(m_job.setup.frontAtMax ? 0 : 1);
    m_drawAxis->setCurrentIndex(m_job.setup.drawAxis + 1);
    m_block = false;
}

void LatheWorkspace::syncStockFromUi() {
    if (m_block) return;
    m_job.stock.diameter = m_stD->value();
    m_job.stock.length = m_stL->value();
    m_job.stock.faceAllow = m_stFace->value();
    m_job.stock.boreDia = m_stBore->value();
    m_job.stock.grip = m_stGrip->value();
    for (Operation &o : m_job.ops) o.dirty = true;
    m_view->fit();
    refreshOps();
    emit changed();
}

void LatheWorkspace::stockFromProfile() {
    if (!m_job.profile.valid()) return;
    const double d = 2 * m_job.profile.maxR + 2;
    m_job.stock.diameter = std::ceil(d / 5.0) * 5.0;  // 5 mm katları
    m_job.stock.faceAllow = 1;
    m_job.stock.grip = std::max(15.0, std::min(40.0, -m_job.profile.zMin * 0.4));
    m_job.stock.length = -m_job.profile.zMin + m_job.stock.faceAllow + 5 + m_job.stock.grip;
    m_job.stock.boreDia = 0;
    syncStockToUi();
    syncStockFromUi();
}

bool LatheWorkspace::reextract() {
    QString err;
    bool ok = false;
    if (m_job.source == 1) ok = extractProfile2D(m_drawing, m_job.setup, m_job.profile, &err);
    else if (!m_mesh.empty()) ok = extractProfile(m_mesh, m_job.setup, m_job.profile, &err);
    else { m_job.profile = Profile(); err = QStringLiteral("Model yok"); }
    if (!ok && !err.isEmpty()) emit message(QStringLiteral("Profil: ") + err);
    for (Operation &o : m_job.ops) o.dirty = true;
    refreshInfo();
    refreshOps();
    m_view->fit();
    emit changed();
    return ok;
}

bool LatheWorkspace::useModel(const Mesh &mesh) {
    m_mesh = mesh;
    m_modelName = mesh.name;
    m_job.source = 0;
    const bool first = !m_job.profile.valid();
    const bool ok = reextract();
    if (ok && (first || m_job.stock.diameter < 2 * m_job.profile.maxR)) stockFromProfile();
    return ok;
}

bool LatheWorkspace::useDrawing(const Drawing2D &d, const QString &name) {
    m_drawing = d;
    m_drawingName = name;
    m_job.source = 1;
    const bool first = !m_job.profile.valid();
    const bool ok = reextract();
    if (ok && (first || m_job.stock.diameter < 2 * m_job.profile.maxR)) stockFromProfile();
    return ok;
}

bool LatheWorkspace::openDrawing(const QString &path) {
    QString dxf = path, err;
    if (path.endsWith(QLatin1String(".dwg"), Qt::CaseInsensitive)) {
        if (!dwg::toDxf(path, dxf, &err)) {
            QMessageBox::warning(this, QStringLiteral("DWG açılamadı"), err);
            return false;
        }
    }
    Drawing2D d;
    if (!d.loadDxf(dxf, &err)) {
        QMessageBox::warning(this, QStringLiteral("Çizim açılamadı"), err);
        return false;
    }
    const bool ok = useDrawing(d, QFileInfo(path).fileName());
    if (!ok)
        QMessageBox::information(this, QStringLiteral("Torna profili"),
                                 QStringLiteral("Çizimden dönme profili çıkarılamadı.\n\nÇizimde parçanın yarım profili (eksen yatay, Y = 0 veya alt kenar) "
                                                "ya da tam kesiti kapalı kontur olarak olmalı. Parça solğa doğru uzanır, alın sağdadır."));
    return ok;
}

void LatheWorkspace::loadTestPart() {
    Mesh m = makeTestShaft();
    m_job.setup = ProfileSetup();
    syncStockToUi();
    useModel(m);
}

void LatheWorkspace::refreshInfo() {
    const Profile &p = m_job.profile;
    if (!p.valid()) {
        m_partInfo->setText(QStringLiteral("Profil yok. Şeritten model / çizim açın."));
        return;
    }
    QString src = m_job.source == 1 ? QStringLiteral("2D çizim: %1").arg(m_drawingName) : QStringLiteral("3D model: %1").arg(m_modelName);
    m_partInfo->setText(QStringLiteral("%1<br>Boy <b>%2</b> mm, en büyük çap <b>Ø%3</b>%4<br>Profil: dış %5 nokta%6")
                            .arg(src.toHtmlEscaped())
                            .arg(-p.zMin, 0, 'f', 3)
                            .arg(2 * p.maxR, 0, 'f', 3)
                            .arg(p.inner.empty() ? QString() : QStringLiteral(", delikli"))
                            .arg(p.outer.size())
                            .arg(p.inner.empty() ? QString() : QStringLiteral(", iç %1 nokta").arg(p.inner.size())));
}

void LatheWorkspace::refreshTools() {
    m_toolsTree->clear();
    for (int i = 0; i < int(m_job.tools.size()); ++i) {
        const Tool &t = m_job.tools[i];
        auto *it = new QTreeWidgetItem(m_toolsTree, {t.tCode(), t.name + QStringLiteral("\n") + toolKindName(t.kind),
                                                     t.insert + (t.isTurning() ? QStringLiteral("  R%1").arg(t.noseR) : QString())});
        it->setIcon(1, latheToolIcon(t, 28));
        it->setData(0, kRoleOp, i);
    }
    m_toolsTree->resizeColumnToContents(0);
    m_toolsTree->resizeColumnToContents(1);
    QJsonArray a;
    for (const Tool &t : m_job.tools) a.append(t.toJson());
    QSettings().setValue(QStringLiteral("lathe/tools"), QJsonDocument(a).toJson(QJsonDocument::Compact));
}

void LatheWorkspace::refreshOps() {
    const int keep = m_sel;
    m_opsTree->blockSignals(true);
    m_opsTree->clear();
    for (int i = 0; i < int(m_job.ops.size()); ++i) {
        const Operation &op = m_job.ops[i];
        const Tool *t = m_job.tool(op.p.station);
        auto *it = new QTreeWidgetItem(m_opsTree, {QStringLiteral("N%1  %2").arg(i + 1).arg(op.title()),
                                                   t ? t->tCode() + QStringLiteral(" ") + t->name : QStringLiteral("T%1 yok").arg(op.p.station)});
        it->setIcon(0, latheOpIcon(op.kind, 28));
        it->setData(0, kRoleOp, i);
        if (op.dirty) it->setForeground(0, QColor(150, 150, 150));
        for (const QString &w : op.warnings) {
            auto *c = new QTreeWidgetItem(it, {QStringLiteral("⚠ ") + w});
            c->setForeground(0, QColor(200, 110, 0));
        }
        if (!op.dirty && !op.moves.empty()) {
            int nf = 0;
            for (const Move &m : op.moves) nf += m.type != Move::Rapid;
            auto *c = new QTreeWidgetItem(it, {QStringLiteral("%1 hareket").arg(op.moves.size())});
            c->setForeground(0, QColor(110, 120, 135));
        }
        it->setExpanded(!op.warnings.isEmpty());
        if (i == keep) it->setSelected(true), m_opsTree->setCurrentItem(it);
    }
    m_opsTree->blockSignals(false);
    m_sel = keep < int(m_job.ops.size()) ? keep : -1;
    m_view->setSelectedOp(m_sel);
    m_view->update();
}

void LatheWorkspace::opsChanged() {
    if (m_simOn) { m_simOn = false; m_simTimer->stop(); m_view->setRemaining(nullptr); m_view->setTool(nullptr, 0, 0); m_view->setPathLimit(-1, -1); }
    refreshOps();
    emit changed();
}

void LatheWorkspace::addOperation(OpKind k, bool showDialog) {
    Operation op = makeOperation(k, m_job);
    if (showDialog) {
        LatheOpDialog d(op, m_job, this);
        if (d.exec() != QDialog::Accepted) return;
    }
    const int at = m_sel >= 0 ? m_sel + 1 : int(m_job.ops.size());
    m_job.ops.insert(m_job.ops.begin() + at, op);
    m_sel = at;
    compute(m_job.ops[at], m_job, at);
    m_tabs->setCurrentIndex(1);
    opsChanged();
}

void LatheWorkspace::editOperation(int i) {
    if (i < 0 || i >= int(m_job.ops.size())) return;
    LatheOpDialog d(m_job.ops[i], m_job, this);
    if (d.exec() != QDialog::Accepted) return;
    compute(m_job.ops[i], m_job, i);
    // sonraki işlemler bunun sonucuna bağlı olabilir (ön delik)
    for (int j = i + 1; j < int(m_job.ops.size()); ++j) m_job.ops[j].dirty = true;
    opsChanged();
}

void LatheWorkspace::editTools() { m_tabs->setCurrentIndex(2); }

void LatheWorkspace::addFromLibrary() {
    m_tabs->setCurrentIndex(2);
    LatheToolStoreDialog store(this, true);
    if (store.exec() != QDialog::Accepted || !store.hasSelection()) return;
    Tool t = store.selectedTool();
    t.library = t.name;
    // ilk boş istasyon (12 istasyonlu taret)
    int st = 0;
    for (int s = 1; s <= 12 && !st; ++s)
        if (!m_job.tool(s)) st = s;
    if (!st) {
        st = 1;
        for (const Tool &o : m_job.tools) st = std::max(st, o.station + 1);
    }
    t.station = st;
    t.offset = 0;
    LatheToolDialog d(t, this, &m_job.tools);
    if (d.exec() != QDialog::Accepted) return;
    for (int i = 0; i < int(m_job.tools.size()); ++i)
        if (m_job.tools[i].station == t.station) {
            if (QMessageBox::question(this, QStringLiteral("Takım No"),
                                      QStringLiteral("T%1 istasyonunda %2 var. Değiştirilsin mi?").arg(t.station).arg(m_job.tools[i].name)) != QMessageBox::Yes)
                return;
            m_job.tools.erase(m_job.tools.begin() + i);
            break;
        }
    m_job.tools.push_back(t);
    std::sort(m_job.tools.begin(), m_job.tools.end(), [](const Tool &a, const Tool &b) { return a.station < b.station; });
    for (Operation &o : m_job.ops)
        if (o.p.station == t.station) o.dirty = true;
    refreshTools();
    refreshOps();
    emit message(QStringLiteral("%1 %2 tarete eklendi").arg(t.tCode(), t.name));
}

void LatheWorkspace::deleteOp() {
    if (m_sel < 0 || m_sel >= int(m_job.ops.size())) return;
    m_job.ops.erase(m_job.ops.begin() + m_sel);
    if (m_sel >= int(m_job.ops.size())) m_sel = int(m_job.ops.size()) - 1;
    opsChanged();
}

void LatheWorkspace::moveOp(int dir) {
    const int j = m_sel + dir;
    if (m_sel < 0 || j < 0 || j >= int(m_job.ops.size())) return;
    std::swap(m_job.ops[m_sel], m_job.ops[j]);
    m_sel = j;
    for (Operation &o : m_job.ops) o.dirty = true;
    opsChanged();
}

void LatheWorkspace::computeAll() {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (int i = 0; i < int(m_job.ops.size()); ++i) compute(m_job.ops[i], m_job, i);
    QApplication::restoreOverrideCursor();
    opsChanged();
}

int LatheWorkspace::simTotal() const {
    int n = 0;
    for (const Operation &op : m_job.ops) n += int(op.moves.size());
    return n;
}

void LatheWorkspace::startSimulation() {
    bool dirty = false;
    for (const Operation &op : m_job.ops) dirty = dirty || op.dirty;
    if (dirty) computeAll();
    m_simOn = true;
    m_simSlider->blockSignals(true);
    m_simSlider->setRange(0, std::max(0, simTotal() - 1));
    m_simSlider->setValue(0);
    m_simSlider->blockSignals(false);
    simSeek(0);
}

void LatheWorkspace::simSeek(int g) {
    if (!m_simOn) return;
    int oi = 0, mi = g;
    while (oi < int(m_job.ops.size()) && mi >= int(m_job.ops[oi].moves.size())) { mi -= int(m_job.ops[oi].moves.size()); ++oi; }
    if (oi >= int(m_job.ops.size())) { oi = int(m_job.ops.size()) - 1; mi = oi >= 0 ? int(m_job.ops[oi].moves.size()) - 1 : 0; }
    if (oi < 0) return;
    m_sim = simulate(m_job, oi, mi);
    m_view->setRemaining(&m_sim.remaining);
    m_view->setPathLimit(oi, mi);
    const Operation &op = m_job.ops[oi];
    const Tool *t = m_job.tool(op.p.station);
    if (mi >= 0 && mi < int(op.moves.size())) m_view->setTool(t, op.moves[mi].z, op.moves[mi].r, op.moves[mi].c);
    m_simLabel->setText(QStringLiteral("N%1 %2  %3/%4%5").arg(oi + 1).arg(op.title()).arg(g + 1).arg(simTotal())
                            .arg(m_sim.warnings.isEmpty() ? QString() : QStringLiteral("  ⚠ %1").arg(m_sim.warnings.size())));
    m_simLabel->setToolTip(m_sim.warnings.join('\n'));
}

void LatheWorkspace::generateNc() {
    bool dirty = false;
    for (const Operation &op : m_job.ops) dirty = dirty || op.dirty;
    if (dirty) computeAll();
    QStringList warns;
    const QString code = postFanuc(m_job, m_post, &warns);
    m_nc->setPlainText(code);
    const SimResult sim = simulate(m_job);
    warns << sim.warnings;
    for (const Operation &op : m_job.ops)
        for (const QString &w : op.warnings) warns << op.title() + QStringLiteral(": ") + w;
    m_ncInfo->setText(QStringLiteral("<b>%1 satır</b>, tahmini süre <b>%2 dk</b>%3")
                          .arg(code.count('\n'))
                          .arg(cycleMinutes(m_job), 0, 'f', 1)
                          .arg(warns.isEmpty() ? QStringLiteral("<br><span style='color:#2a7a2a'>Çarpışma / dalma yok</span>")
                                               : QStringLiteral("<br><span style='color:#b86e00'>⚠ ") + warns.join(QStringLiteral("<br>⚠ ")).toHtmlEscaped() + QStringLiteral("</span>")));
}

QString LatheWorkspace::ncText() const { return m_nc->toPlainText(); }

bool LatheWorkspace::saveNc(const QString &pathIn) {
    if (m_nc->toPlainText().isEmpty()) generateNc();
    QString path = pathIn;
    if (path.isEmpty()) {
        QSettings s;
        path = QFileDialog::getSaveFileName(this, QStringLiteral("Torna NC kodunu kaydet"),
                                            s.value(QStringLiteral("lathe/ncDir")).toString() + QStringLiteral("/O%1.nc").arg(m_post.programNumber, 4, 10, QChar('0')),
                                            QStringLiteral("NC (*.nc *.tap *.txt);;Tümü (*)"));
        if (path.isEmpty()) return false;
        s.setValue(QStringLiteral("lathe/ncDir"), QFileInfo(path).absolutePath());
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Kaydedilemedi"), f.errorString());
        return false;
    }
    f.write(m_nc->toPlainText().toLatin1());  // Fanuc: ASCII
    emit message(QStringLiteral("Torna NC kodu kaydedildi: %1").arg(path));
    return true;
}

void LatheWorkspace::postSettingsDialog() {
    QDialog d(this);
    d.setWindowTitle(QStringLiteral("Torna tezgah / post ayarları (SMEC SL2500BM, Fanuc 0i-TF Plus)"));
    auto *f = new QFormLayout(&d);
    auto *prog = new QSpinBox; prog->setRange(1, 9999); prog->setValue(m_post.programNumber);
    auto *name = new QLineEdit(m_post.programName);
    auto *shop = new QLineEdit(m_post.shopName);
    auto *rpm = new QSpinBox; rpm->setRange(100, 10000); rpm->setValue(m_post.maxRpm); rpm->setSuffix(QStringLiteral(" dev/dk"));
    auto *dir = new QComboBox; dir->addItems({QStringLiteral("M03"), QStringLiteral("M04")}); dir->setCurrentIndex(m_post.spindleCCW ? 1 : 0);
    auto *home = new QComboBox; home->addItems({QStringLiteral("G28 U0. / G28 W0. (referans)"), QStringLiteral("G00 sabit nokta")}); home->setCurrentIndex(m_post.g28Home ? 0 : 1);
    auto *tcx = new QDoubleSpinBox; tcx->setRange(-1000, 2000); tcx->setValue(m_post.toolChangeX); tcx->setPrefix(QStringLiteral("X "));
    auto *tcz = new QDoubleSpinBox; tcz->setRange(-1000, 2000); tcz->setValue(m_post.toolChangeZ); tcz->setPrefix(QStringLiteral("Z "));
    auto *m01 = new QCheckBox(QStringLiteral("İşlemler arası M01")); m01->setChecked(m_post.optionalStop);
    auto *conv = new QCheckBox(QStringLiteral("Talaş konveyörü (M33 / M34)")); conv->setChecked(m_post.chipConveyor);
    auto *arcs = new QCheckBox(QStringLiteral("Yayları G02 / G03 yaz")); arcs->setChecked(m_post.arcs);
    auto *tol = new QDoubleSpinBox; tol->setDecimals(4); tol->setRange(0.0005, 0.1); tol->setValue(m_post.tolerance); tol->setSuffix(QStringLiteral(" mm"));
    auto *con = new QLineEdit(m_post.cAxisOn); con->setPlaceholderText(QStringLiteral("boş: yazılmaz (ör. M18 / M45)"));
    auto *coff = new QLineEdit(m_post.cAxisOff); coff->setPlaceholderText(QStringLiteral("boş: yazılmaz"));
    auto *live = new QComboBox; live->addItems({QStringLiteral("M13 (saat yönü)"), QStringLiteral("M14 (saat yönü tersi)")}); live->setCurrentIndex(m_post.liveDir == 14 ? 1 : 0);
    f->addRow(QStringLiteral("Program no (O)"), prog);
    f->addRow(QStringLiteral("Program adı"), name);
    f->addRow(QStringLiteral("Firma adı"), shop);
    f->addRow(QStringLiteral("İş mili en yüksek devir"), rpm);
    f->addRow(QStringLiteral("İş mili yönü"), dir);
    f->addRow(QStringLiteral("Takım değişimi"), home);
    auto *tch = new QHBoxLayout; tch->addWidget(tcx); tch->addWidget(tcz);
    f->addRow(QStringLiteral("Sabit nokta (çap, Z)"), tch);
    f->addRow(m01);
    f->addRow(conv);
    f->addRow(arcs);
    f->addRow(QStringLiteral("Yay toleransı"), tol);
    f->addRow(QStringLiteral("C ekseni açma kodu"), con);
    f->addRow(QStringLiteral("C ekseni kapama kodu"), coff);
    f->addRow(QStringLiteral("Tahrikli takım yönü"), live);
    auto *note = new QLabel(QStringLiteral("C ekseni fren: M68 tak / M67 çöz. Tahrikli takım M13/M14, durdur M15. Uç telafisi CAM'de yapılır: ofset sayfasında R ve T sıfır olmalı."));
    note->setWordWrap(true);
    f->addRow(note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    m_post.programNumber = prog->value();
    m_post.programName = name->text();
    m_post.shopName = shop->text();
    m_post.maxRpm = rpm->value();
    m_post.spindleCCW = dir->currentIndex() == 1;
    m_post.g28Home = home->currentIndex() == 0;
    m_post.toolChangeX = tcx->value();
    m_post.toolChangeZ = tcz->value();
    m_post.optionalStop = m01->isChecked();
    m_post.chipConveyor = conv->isChecked();
    m_post.arcs = arcs->isChecked();
    m_post.tolerance = tol->value();
    m_post.cAxisOn = con->text().trimmed();
    m_post.cAxisOff = coff->text().trimmed();
    m_post.liveDir = live->currentIndex() == 1 ? 14 : 13;
    QSettings().setValue(QStringLiteral("lathe/post"), QJsonDocument(m_post.toJson()).toJson(QJsonDocument::Compact));
    if (!m_nc->toPlainText().isEmpty()) generateNc();
}

QJsonObject LatheWorkspace::toJson() const {
    QJsonObject o = m_job.toJson();
    o["post"] = m_post.toJson();
    if (m_job.source == 1 && !m_drawing.empty()) {
        QJsonArray items;
        for (const Polyline2D &pl : m_drawing.items) {
            QJsonArray pts;
            for (const QPointF &q : pl.pts) { pts.append(q.x()); pts.append(q.y()); }
            QJsonObject it;
            it["closed"] = pl.closed;
            it["pts"] = pts;
            items.append(it);
        }
        o["drawing"] = items;
        o["drawingName"] = m_drawingName;
    }
    return o;
}

void LatheWorkspace::fromJson(const QJsonObject &o, const Mesh *mesh) {
    m_job.fromJson(o);
    if (o.contains("post")) m_post.fromJson(o.value("post").toObject());
    m_drawing = Drawing2D();
    for (const QJsonValue &v : o.value("drawing").toArray()) {
        Polyline2D pl;
        pl.closed = v.toObject().value("closed").toBool();
        const QJsonArray pts = v.toObject().value("pts").toArray();
        for (int i = 0; i + 1 < pts.size(); i += 2) pl.pts.emplace_back(pts[i].toDouble(), pts[i + 1].toDouble());
        m_drawing.items.push_back(pl);
    }
    m_drawingName = o.value("drawingName").toString();
    if (mesh) { m_mesh = *mesh; m_modelName = mesh->name; }
    syncStockToUi();
    if (o.contains("tools")) refreshTools();
    reextract();
    if (m_job.profile.valid() || !m_job.ops.empty()) {
        for (int i = 0; i < int(m_job.ops.size()); ++i) compute(m_job.ops[i], m_job, i);
        refreshOps();
    }
}

void LatheWorkspace::demo(double frac) {
    if (!m_job.profile.valid()) loadTestPart();
    m_job.ops.clear();
    // FURCAM_LATHE_CYCLES: yeni çevrimlerle örnek (G94, G90, dalgaformu, G42, G75, finish kanal, G32)
    const bool cycles = qEnvironmentVariableIsSet("FURCAM_LATHE_CYCLES");
    const std::vector<OpKind> kinds = cycles ? std::vector<OpKind>{OpKind::Face, OpKind::CenterDrill, OpKind::Drill, OpKind::StraightTurn,
                                                                   OpKind::WaveTurn, OpKind::FinishOD, OpKind::FinishID, OpKind::GrooveOD,
                                                                   OpKind::FinishGroove, OpKind::ThreadProfile, OpKind::Part}
                                             : std::vector<OpKind>{OpKind::Face, OpKind::CenterDrill, OpKind::Drill, OpKind::RoughOD, OpKind::FinishOD,
                                                                   OpKind::FinishID, OpKind::GrooveOD, OpKind::ThreadOD, OpKind::Part};
    for (OpKind k : kinds) {
        Operation op = makeOperation(k, m_job);
        if (k == OpKind::ThreadOD || k == OpKind::ThreadProfile) { op.p.threadDia = 30; op.p.threadZ0 = 0; op.p.threadZ1 = -26; }
        if (cycles) {
            if (k == OpKind::Face || k == OpKind::StraightTurn || k == OpKind::GrooveOD) op.p.useCycle = true;
            if (k == OpKind::StraightTurn) { op.p.straightDia = 52; op.p.straightZ = -60; }
            if (k == OpKind::FinishOD) { op.p.compMode = 1; op.p.leadInRadius = 1; }
            if (k == OpKind::GrooveOD) op.p.grooveFinishPass = false;
        }
        m_job.ops.push_back(op);
    }
    computeAll();
    generateNc();
    m_tabs->setCurrentIndex(1);
    if (frac >= 0) {
        startSimulation();
        m_simSlider->setValue(int(frac * m_simSlider->maximum()));
    }
}
