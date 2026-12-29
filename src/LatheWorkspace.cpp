// Torna modu ekranı
#include "TrialDialog.h"
#include "LatheWorkspace.h"
#include "NcSaveCheck.h"
#include "SafeFile.h"
#include "CadImport.h"
#include "LatheProject.h"

#include "DwgImport.h"
#include "DxfNotice.h"
#include "LatheDialogs.h"
#include "Lathe3D.h"
#include "LatheSim.h"
#include "MachineStage.h"
#include "Viewer.h"
#include "RibbonIcons.h"
#include "Art.h"
#include "NcCheckDialog.h"
#include "NcPanel.h"
#include "SimUi.h"
#include "Theme.h"
#include "OpListDelegate.h"
#include "Theme.h"
#include "ViewCard.h"
#include <QPushButton>
#include <QClipboard>
#include <QButtonGroup>
#include <QQuaternion>
#include <QRadioButton>
#include <QScrollArea>
#include <QStackedWidget>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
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
#include <algorithm>
#include <QMessageBox>
#include <QShortcut>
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
QLabel *infoBox() {
    auto *l = new QLabel;
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    l->setStyleSheet(QStringLiteral("QLabel { background: palette(alternate-base); border-radius: 3px; padding: 8px 10px; }"));
    return l;
}

bool cAxisOp(OpKind k) { return isCDrill(k) || isCMill(k) || k == OpKind::KeySlot; }
}

namespace {
const QColor kStock(240, 196, 130), kStockEdge(190, 130, 60), kPartEdge(52, 64, 82);
const QColor kRapid(31, 122, 224), kFeed(12, 140, 128), kThread(170, 60, 190);

QPolygonF polyTo(const Poly &p, const std::function<QPointF(double, double)> &f, bool mirror) {
    QPolygonF q;
    for (const QPointF &pt : p) q << f(pt.x(), mirror ? -pt.y() : pt.y());
    return q;
}

constexpr int kRoleOp = Qt::UserRole + 1;
constexpr int kRoleTool = Qt::UserRole + 3;  // İşlem ağacında takım düğümü: istasyon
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
    if (t && t != &m_toolCopy) m_toolCopy = *t;
    m_tool = t ? &m_toolCopy : nullptr;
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
    const Theme &th = currentTheme();
    QLinearGradient bg(0, 0, 0, height());
    bg.setColorAt(0, m_top.isValid() ? m_top : th.view1);
    bg.setColorAt(1, m_bottom.isValid() ? m_bottom : th.view2);
    p.fillRect(rect(), bg);
    const QColor textC = th.ribbon.text;
    if (!m_job) return;
    auto S = [this](double z, double r) { return toScreen(z, r); };
    const Stock &st = m_job->stock;
    const Profile &pr = m_job->profile;

    // Yuvarlak metal görünümü: ışık üstten gelir; üst ve alt kenarlar koyulaşır, parlak şerit eksenin üstündedir
    auto cylinder = [&](double r, const QColor &c, int alpha = 255) {
        QLinearGradient g(S(0, r), S(0, -r));
        auto at = [&](double t, int f) {
            QColor q = f >= 100 ? c.lighter(f) : c.darker(10000 / f);
            q.setAlpha(alpha);
            g.setColorAt(t, q);
        };
        at(0.0, 62);
        at(0.10, 84);
        at(0.24, 112);
        at(0.31, 124);
        at(0.40, 110);
        at(0.62, 92);
        at(0.86, 70);
        at(0.95, 60);
        at(1.0, 72);
        return QBrush(g);
    };

    // ayna gövdesi ve çeneler
    {
        const double zc = st.chuckZ(), zb = st.faceAllow - st.length - 4;
        const double R = st.diameter / 2;
        const double rBody = R + 60;
        const QColor steel(118, 125, 136);
        const QRectF body = QRectF(S(zb - 30, rBody), S(zb, -rBody)).normalized();
        const double bev = std::min(4.0 * m_s, body.width() / 4);  // ön kenardaki pah
        QPainterPath bp;
        bp.moveTo(body.topLeft());
        bp.lineTo(body.right() - bev, body.top());
        bp.lineTo(body.right(), body.top() + bev);
        bp.lineTo(body.right(), body.bottom() - bev);
        bp.lineTo(body.right() - bev, body.bottom());
        bp.lineTo(body.bottomLeft());
        bp.closeSubpath();
        p.setPen(QPen(QColor(38, 43, 51), 1));
        p.setBrush(cylinder(rBody, steel));
        p.drawPath(bp);
        QLinearGradient face(body.right() - bev, 0, body.right(), 0);
        face.setColorAt(0, QColor(255, 255, 255, 60));
        face.setColorAt(1, QColor(255, 255, 255, 8));
        p.fillRect(QRectF(body.right() - bev, body.top() + bev, bev, body.height() - 2 * bev), face);
        p.setPen(QPen(QColor(20, 24, 30, 120), 1));
        p.drawLine(QPointF(body.right() - bev, body.top()), QPointF(body.right() - bev, body.bottom()));
        for (int m : {1, -1}) {
            // basamaklı sert çene: arka yarısı daha yüksek
            const double zs = zb + (zc - zb) * 0.45;
            QPolygonF jaw{S(zb, m * R), S(zb, m * (R + 30)), S(zs - 1.5, m * (R + 30)), S(zs, m * (R + 28.5)), S(zs, m * (R + 18)), S(zc - 1.5, m * (R + 18)), S(zc, m * (R + 16.5)), S(zc, m * R)};
            QLinearGradient g(S(0, m > 0 ? R + 30 : -R), S(0, m > 0 ? R : -R - 30));
            g.setColorAt(0.0, m > 0 ? QColor(168, 176, 187) : QColor(112, 119, 130));
            g.setColorAt(0.35, m > 0 ? QColor(140, 148, 160) : QColor(96, 103, 114));
            g.setColorAt(1.0, m > 0 ? QColor(98, 105, 116) : QColor(66, 72, 82));
            p.setPen(QPen(QColor(38, 43, 51), 1));
            p.setBrush(g);
            p.drawPolygon(jaw);
            // bağlantı cıvatası
            const double br = 4.2 * m_s;
            const QPointF bc = S((zb + zs) / 2, m * (R + 15));
            if (br > 3 && (zs - zb) > 11) {
                p.setBrush(QColor(52, 58, 67));
                p.drawEllipse(bc, br, br);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(22, 26, 32));
                QPolygonF hex;
                for (int k = 0; k < 6; ++k) hex << bc + QPointF(std::cos(k * M_PI / 3), std::sin(k * M_PI / 3)) * br * 0.55;
                p.drawPolygon(hex);
            }
        }
    }

    // kütük (veya simülasyonda kalan malzeme): iki yarı tek gövde olarak boyanır
    const double stockR = st.diameter / 2;
    {
        const Region reg = m_remaining ? *m_remaining : stockRegion(st);
        const QColor raw = m_remaining ? QColor(186, 194, 205) : kStock;
        for (int m : {1, -1}) {
            if (m < 0 && m_remaining && m_bothSides) break;
            QPainterPath path;
            path.setFillRule(Qt::OddEvenFill);
            for (const Poly &q : reg) path.addPolygon(polyTo(q, S, m < 0));
            path.closeSubpath();
            p.setPen(QPen(m_remaining ? QColor(74, 84, 98) : kStockEdge, 1));
            p.setBrush(cylinder(stockR, raw, m_remaining ? 255 : 150));
            p.drawPath(path);
        }
    }

    // parça ve yollar: çubuk çekildiyse onunla birlikte kayar
    auto S2 = [this](double z, double r) { return toScreen(z + m_shift, r); };
    // parça kesiti
    if (pr.valid()) {
        const Poly sec = pr.section();
        for (int m : {1, -1}) {
            QPolygonF poly = polyTo(sec, S2, m < 0);
            if (!m_remaining) {
                p.setPen(Qt::NoPen);
                p.setBrush(cylinder(pr.maxR, QColor(188, 196, 207), 240));
                p.drawPolygon(poly);
            }
            p.setPen(QPen(kPartEdge, m_remaining ? 1.0 : 1.4));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(poly);
        }
    }

    // eksen ve sıfır noktası
    p.setPen(QPen(QColor(200, 60, 60), 1, Qt::DashDotLine));
    p.drawLine(QPointF(0, m_oy), QPointF(width(), m_oy));
    {
        const QPointF o = S(datumZ(*m_job), 0);
        p.setPen(QPen(QColor(31, 95, 168), 2));
        p.drawLine(o, o + QPointF(40, 0));
        p.drawLine(o, o + QPointF(0, -40));
        p.drawText(o + QPointF(42, 4), QStringLiteral("Z"));
        p.drawText(o + QPointF(-4, -44), QStringLiteral("X"));
        p.setBrush(Qt::white);
        p.drawEllipse(o, 4, 4);
    }

    // seçili işlemin Z aralığı
    if (m_sel >= 0 && m_sel < int(m_job->ops.size()) && m_job->ops[size_t(m_sel)].p.zRange && opHasZRange(m_job->ops[size_t(m_sel)].kind)) {
        const OpParams &q = m_job->ops[size_t(m_sel)].p;
        const double R = st.diameter / 2 + 6;
        const double za = q.zrFrom >= -1e-6 ? std::max(q.zrFrom, st.faceAllow) : q.zrFrom;
        QColor band = th.ribbon.accentBright;
        band.setAlpha(34);
        p.fillRect(QRectF(S(q.zrTo, R), S(za, -R)), band);
        p.setPen(QPen(th.ribbon.accentBright, 1.6, Qt::DashLine));
        for (double z : {q.zrTo, za}) p.drawLine(S(z, R + 8), S(z, -R));
        p.setPen(textC);
        const QString t = QStringLiteral("Z%1 / Z%2").arg(q.zrFrom).arg(q.zrTo);
        p.drawText(QRectF(S((q.zrTo + za) / 2, R + 8) - QPointF(80, 22), QSizeF(160, 20)), Qt::AlignCenter, t);
    }

    // takım yolları (üst yarı)
    for (int oi = 0; oi < int(m_job->ops.size()); ++oi) {
        const Operation &op = m_job->ops[oi];
        if (!m_allPaths && oi != m_sel) continue;
        if (m_limOp >= 0 && (oi > m_limOp || !m_simPaths)) break;
        const bool selected = oi == m_sel || m_sel < 0;
        const int alpha = selected ? 255 : 70;
        const int nm = (m_limOp == oi && m_limMove >= 0) ? std::min<int>(int(op.moves.size()), m_limMove + 1) : int(op.moves.size());
        for (int i = 1; i < nm; ++i) {
            const Move &a = op.moves[i - 1], &b = op.moves[i];
            QColor c = b.type == Move::Rapid ? kRapid : b.type == Move::Thread ? kThread : kFeed;
            c.setAlpha(alpha);
            QPen pen(c, b.type == Move::Rapid ? 1.0 : (selected ? 1.6 : 1.0), b.type == Move::Rapid ? Qt::DashLine : Qt::SolidLine);
            p.setPen(pen);
            p.drawLine(S2(a.z, a.r), S2(b.z, b.r));
        }
    }

    // seçili unsur
    if (m_hl.size() >= 2) {
        QPolygonF hp;
        for (const QPointF &q : m_hl) hp << S2(q.x(), q.y());
        p.setPen(QPen(QColor(230, 20, 160, 200), 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(hp);
    }

    // takım
    if (m_tool) {
        // tutucu (gerçek ölçülü sap + kafa), sonra kesici uç
        auto metal = [](const QRectF &r, const QColor &c) {  // çelik / karbür yüzeyi: sol üstten ışık
            QLinearGradient g(r.topLeft(), r.width() > r.height() ? r.bottomLeft() : r.topRight());
            g.setColorAt(0.0, c.darker(118));
            g.setColorAt(0.22, c.lighter(135));
            g.setColorAt(0.5, c);
            g.setColorAt(1.0, c.darker(150));
            return QBrush(g);
        };
        p.setPen(QPen(QColor(34, 39, 47), 1));
        for (const Poly &hp : m_tool->holder2D()) {
            QPolygonF hpoly;
            for (const QPointF &q : hp) hpoly << S(q.x() + m_tz, q.y() + m_tr);
            p.setBrush(metal(hpoly.boundingRect(), QColor(92, 99, 111)));
            p.drawPolygon(hpoly);
        }
        const Poly sh = m_tool->shape2D();
        QPolygonF poly;
        for (const QPointF &q : sh) poly << S(q.x() + m_tz, q.y() + m_tr);
        p.setPen(QPen(QColor(96, 70, 14), 1.2));
        p.setBrush(metal(poly.boundingRect(), m_tool->isLive() ? QColor(96, 168, 106) : QColor(218, 170, 58)));
        p.drawPolygon(poly);
        p.setPen(QPen(QColor(200, 40, 40), 1.5));
        const QPointF o = S(m_tz, m_tr);
        p.drawLine(o + QPointF(-5, 0), o + QPointF(5, 0));
        p.drawLine(o + QPointF(0, -5), o + QPointF(0, 5));
    }

    // bilgi
    const QPointF w = toWorld(m_mouse);
    auto note = [&](double y, const QString &t) {  // koyu aynanın üstünde de okunan yazı
        const double tw = p.fontMetrics().horizontalAdvance(t);
        QColor bg = th.ribbon.page;
        bg.setAlpha(225);
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(8, y, tw + 20, 26), 7, 7);
        p.setPen(textC);
        p.drawText(QRectF(18, y, tw + 4, 26), Qt::AlignLeft | Qt::AlignVCenter, t);
    };
    note(height() - 34,
               QStringLiteral("Z %1   X %2 (çap)").arg(w.x(), 0, 'f', 3).arg(2 * w.y(), 0, 'f', 3));
    QString info = QStringLiteral("Kütük Ø%1 × %2   alın payı %3   ayna ağzı Z%4").arg(st.diameter).arg(st.length).arg(st.faceAllow).arg(st.chuckZ(), 0, 'f', 1);
    if (pr.valid()) info += QStringLiteral("   |   Parça Ø%1 × %2%3").arg(2 * pr.maxR, 0, 'f', 2).arg(-pr.zMin, 0, 'f', 2)
                               .arg(pr.inner.empty() ? QString() : QStringLiteral("  (delikli)"));
    note(8, info);
    p.setBrush(Qt::NoBrush);
    if (!pr.valid()) {
        QFont f = p.font();
        f.setPointSizeF(f.pointSizeF() * 1.3);
        p.setFont(f);
        p.drawText(rect(), Qt::AlignCenter, QStringLiteral("STEP / STL model veya DXF / DWG çizim açın\nya da \"Örnek Mil\" ile deneyin"));
    }
}

// ============================================================================
// LatheWorkspace
// ============================================================================

namespace { constexpr int kPullSteps = 25; }  // çubuk çekme animasyonu: 25 kare (1 sn)

LatheWorkspace::LatheWorkspace(QWidget *parent) : QWidget(parent) {
    {
        // Takım listesi boş başlar: her programda takımı ve T numarasını kullanıcı verir. Yalnız post ayarları kayıtlı
        QSettings s;
        m_post.fromJson(QJsonDocument::fromJson(s.value(QStringLiteral("lathe/post")).toByteArray()).object());
        applyCycleSettings();
    }
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    auto *split = new QSplitter(Qt::Horizontal);
    h->addWidget(split);
    // Sol paneller (FurCam Freze düzeni): pencere bunları sekmeli yuvalara (dock) koyar
    m_panels[PanelSetup] = buildPartTab();
    m_panels[PanelOps] = buildOpsTab();
    m_panels[PanelTools] = buildToolsTab();
    m_panels[PanelFeatures] = buildFeaturesTab();
    m_panels[PanelNc] = buildNcPanel();
    // orta: görünüm + simülasyon çubuğu
    {
        auto *mid = new QWidget;
        auto *v = new QVBoxLayout(mid);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(0);
        // görünüm çubuğu: 2D / 3D ve 3D görünüm yönleri
        auto *vbar = new QWidget;
        makeFlat(vbar);
        auto *vb = new QHBoxLayout(vbar);
        vb->setContentsMargins(6, 3, 6, 3);
        m_b2d = new QToolButton;
        m_b2d->setText(QStringLiteral("2D Kesit"));
        m_b2d->setToolTip(QStringLiteral("2D kesit görünümü (simülasyon ayrıntılı)"));
        m_b3d = new QToolButton;
        m_b3d->setText(QStringLiteral("3D"));
        m_b3d->setToolTip(QStringLiteral("3D gölgeli parça, kütük, ayna ve takım yolları"));
        for (QToolButton *b : {m_b2d, m_b3d}) {
            b->setCheckable(true);
            b->setMinimumWidth(70);
            vb->addWidget(b);
        }
        m_b2d->setChecked(true);
        m_view3dBar = new QWidget;
        auto *v3 = new QHBoxLayout(m_view3dBar);
        v3->setContentsMargins(12, 0, 0, 0);
        auto viewBtn = [&](const QString &t, const QString &tip, std::function<void()> fn) {
            auto *b = new QToolButton;
            b->setText(t);
            b->setToolTip(tip);
            connect(b, &QToolButton::clicked, this, fn);
            v3->addWidget(b);
        };
        viewBtn(QStringLiteral("İzometrik"), QStringLiteral("3D izometrik görünüm"), [this] { m_view3d->setView(Viewer::View::Iso); });
        viewBtn(QStringLiteral("Ön (X–Z)"), QStringLiteral("Torna düzlemi: Z sağa, X yukarı"), [this] { m_view3d->setView(Viewer::View::Front); });
        viewBtn(QStringLiteral("Üst"), QStringLiteral("Üstten"), [this] { m_view3d->setView(Viewer::View::Top); });
        viewBtn(QStringLiteral("Alın"), QStringLiteral("Alından (punta tarafından) bakış"), [this] { m_view3d->setView(Viewer::View::Right); });
        viewBtn(QStringLiteral("Sığdır"), QStringLiteral("Tümünü göster"), [this] { m_view3d->fitAll(); });
        auto *ruler = new QToolButton;
        ruler->setText(QStringLiteral("Ölç"));
        ruler->setCheckable(true);
        ruler->setToolTip(QStringLiteral("Parçada iki yer arası uzaklık, çap, radüs, açı ve et kalınlığı"));
        connect(ruler, &QToolButton::toggled, this, [this](bool on) { m_view3d->setMeasure(on); });
        v3->addWidget(ruler);
        m_view3dBar->setVisible(false);
        vb->addWidget(m_view3dBar);
        vb->addStretch(1);
        auto *findBtn = new QToolButton;
        findBtn->setText(QStringLiteral("Unsur bul"));
        findBtn->setToolTip(QStringLiteral("Parçanın işlenebilecek yerlerini (profil, yüzey, kanal, diş, iç çap, delikler) unsur olarak bul"));
        connect(findBtn, &QToolButton::clicked, this, [this] { findFeatures(true); });
        vb->addWidget(findBtn);
        v->addWidget(vbar);
        m_viewStack = new QStackedWidget;
        m_view = new LatheView;
        m_view->setJob(&m_job);
        m_view3d = new Viewer;
        m_view3d->setLatheMode(true);
        m_view3d->setSnapEnabled(false);
        connect(m_view3d, &Viewer::measureChanged, ruler, &QToolButton::setChecked);
        m_viewStack->addWidget(m_view);
        m_viewStack->addWidget(m_view3d);
        v->addWidget(m_viewStack, 1);
        m_card = new ViewCard(m_viewStack);
        connect(m_card->primary(), &QPushButton::clicked, this, [this] { if (m_sel >= 0) editOperation(m_sel); });
        connect(m_card->secondary(), &QPushButton::clicked, this, [this] { startSimulation(); });
        connect(m_b2d, &QToolButton::clicked, this, [this] { set3D(false); });
        connect(m_b3d, &QToolButton::clicked, this, [this] { set3D(true); });
        connect(m_view3d, &Viewer::pointPicked, this, [this](QVector3D pt, bool) { if (m_pickFace) alignFaceAt(pt); });
        connect(m_view3d, &Viewer::emptyPicked, this, [this](bool) {
            if (!m_pickFace) return;
            m_pickFace = false;
            m_view3d->setHint(QString());
        });
        auto *bar = new QWidget;
        auto *bl = new QHBoxLayout(bar);
        bl->setContentsMargins(12, 6, 10, 6);
        bl->setSpacing(6);
        auto *startBtn = simButton(QStringLiteral("skip-back"), QStringLiteral("Başa"));
        auto *prevBtn = simButton(QStringLiteral("chevron-left"), QStringLiteral("Bir önceki işlemin başına git"));
        m_playBtn = simPlayButton();
        m_playBtn->setToolTip(QStringLiteral("Simülasyonu oynat / durdur"));
        auto *nextBtn = simButton(QStringLiteral("chevron-right"), QStringLiteral("Sonraki işlemin başına git"));
        auto *endBtn = simButton(QStringLiteral("skip-forward"), QStringLiteral("Sona (tüm talaş)"));
        auto *closeBtn = simButton(QStringLiteral("x"), QStringLiteral("Simülasyonu kapat"));
        m_simTime = new QLabel;
        m_simTime->setTextFormat(Qt::RichText);
        m_simTime->setAlignment(Qt::AlignCenter);
        m_simTime->setMinimumWidth(100);
        m_simTime->setToolTip(QStringLiteral("Geçen süre / toplam süre (tahmini işleme süresi)"));
        m_simSlider = new TimeBar;
        m_simSlider->setEnabled(false);
        m_simSpeed = new QComboBox;
        m_simSpeed->addItems({QStringLiteral("Yavaş"), QStringLiteral("Normal"), QStringLiteral("Hızlı"), QStringLiteral("Çok hızlı")});
        m_simSpeed->setCurrentIndex(1);
        m_simSpeed->setToolTip(QStringLiteral("Oynatma hızı"));
        for (QWidget *w : std::initializer_list<QWidget *>{startBtn, prevBtn, m_playBtn, nextBtn, endBtn, m_simTime}) bl->addWidget(w);
        bl->addWidget(m_simSlider, 1);
        bl->addSpacing(6);
        bl->addWidget(m_simSpeed);
        m_simMachineBtn = new QToolButton;
        m_simMachineBtn->setText(QStringLiteral("Tezgah"));
        m_simMachineBtn->setCheckable(true);
        m_simMachineBtn->setChecked(QSettings().value(QStringLiteral("lathe/simMachine"), true).toBool());
        m_simMachineBtn->setToolTip(QStringLiteral("3B tezgah görünümü (SMEC SL2500BM): ayna, taret ve tüm istasyonlardaki kalemler (Akko ölçüleri).\n"
                                                   "C ekseni işlemlerinde ayna C açısına döner, tahrikli takım döner. Kalem / taret – ayna çarpışması gösterilir."));
        m_simCard = new SimCard(m_viewStack, Qt::BottomRightCorner);
        const auto jump = [this](int dir) {
            if (!m_simOn) startSimulation();
            if (m_simTimer->isActive()) { m_simTimer->stop(); setPlayIcon(m_playBtn, false); }
            std::vector<int> starts;  // işlemlerin ilk hareketi
            int n = 0;
            for (const Operation &op : m_job.ops) {
                if (!op.moves.empty()) starts.push_back(n);
                n += int(op.moves.size());
            }
            const int v = m_simSlider->value();
            int to = dir > 0 ? m_simSlider->maximum() : 0;
            for (int s : starts) {
                if (dir > 0 && s > v) { to = s; break; }
                if (dir < 0 && s < v) to = s;
            }
            m_simSlider->setValue(to);
        };
        connect(prevBtn, &QToolButton::clicked, this, [jump] { jump(-1); });
        connect(nextBtn, &QToolButton::clicked, this, [jump] { jump(+1); });
        connect(m_simMachineBtn, &QToolButton::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("lathe/simMachine"), on);
            if (on && m_simOn && !is3D()) set3D(true);
            m_3dMeshDirty = true;
            viewsChanged(true);
        });
        m_simPathBtn = new QToolButton;
        m_simPathBtn->setText(QStringLiteral("Takım yolu"));
        m_simPathBtn->setCheckable(true);
        m_simPathBtn->setChecked(QSettings().value(QStringLiteral("lathe/simPath"), true).toBool());
        m_simPathBtn->setToolTip(QStringLiteral("Açık: takım yolu çizgileri simülasyonda görünür.\nKapalı: yalnız parça, takım ve tezgah görünür."));
        m_view->setSimPaths(m_simPathBtn->isChecked());
        connect(m_simPathBtn, &QToolButton::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("lathe/simPath"), on);
            m_view->setSimPaths(on);
            viewsChanged(false);
        });
        bl->addWidget(m_simPathBtn);
        bl->addWidget(m_simMachineBtn);
        bl->addWidget(closeBtn);
        v->addWidget(bar);
        split->addWidget(mid);
        m_simTimer = new QTimer(this);
        m_simTimer->setInterval(40);
        connect(m_simTimer, &QTimer::timeout, this, [this] {
            double pace = std::array<int, 4>{1, 2, 6, 20}[std::clamp(m_simSpeed->currentIndex(), 0, 3)];
            const bool single = machineView() && m_stage && m_stage->attached() && m_stage->single();
            if (machineView() && m_stage && m_stage->attached()) pace *= m_stage->feedFactor();  // kumandadaki ilerleme düğmesi
            m_stepRest += single ? std::min(1.0, pace) : pace;
            const int step = int(m_stepRest);
            m_stepRest -= step;
            if (step < 1) return;
            m_chuckSpin = std::fmod(m_chuckSpin + 37.0, 360.0);  // görsel ayna / tahrikli takım dönüşü
            m_liveSpin = std::fmod(m_liveSpin + 53.0, 360.0);
            const int v = m_simSlider->value() + step;
            if (m_pullAt > 0 && m_simSlider->value() < m_pullAt && v >= m_pullAt && m_pullStep < kPullSteps) {
                // çubuk çekme: kater kanalda beklerken çubuk adım adım gelir
                if (m_simSlider->value() != m_pullAt - 1) { m_simSlider->setValue(m_pullAt - 1); return; }
                ++m_pullStep;
                simSeek(m_pullAt - 1);
                return;
            }
            if (v >= m_simSlider->maximum()) {
                m_simSlider->setValue(m_simSlider->maximum());
                m_simTimer->stop();
                setPlayIcon(m_playBtn, false);
            } else
                m_simSlider->setValue(v);
            if (single && m_simTimer->isActive() && stageLine() != m_stageLine) {  // tek blok: satır bitti
                m_simTimer->stop();
                setPlayIcon(m_playBtn, false);
            }
            if (!m_simTimer->isActive()) stagePlaying(false);
        });
        connect(m_simSlider, &QSlider::valueChanged, this, [this](int v) { m_pullStep = 0; simSeek(v); });
        connect(m_playBtn, &QToolButton::clicked, this, [this] {
            if (!m_simOn) startSimulation();
            if (m_simTimer->isActive()) { m_simTimer->stop(); setPlayIcon(m_playBtn, false); stagePlaying(false); }
            else {
                if (m_simSlider->value() >= m_simSlider->maximum()) m_simSlider->setValue(0);
                m_simTimer->start();
                setPlayIcon(m_playBtn, true);
                stagePlaying(true);
            }
        });
        connect(startBtn, &QToolButton::clicked, this, [this] { if (!m_simOn) startSimulation(); m_simSlider->setValue(0); });
        connect(endBtn, &QToolButton::clicked, this, [this] { if (!m_simOn) startSimulation(); m_simSlider->setValue(m_simSlider->maximum()); });
        connect(closeBtn, &QToolButton::clicked, this, [this] { closeSim(); });
    }
    split->setStretchFactor(0, 1);
    refreshTools();
    refreshOps();
    refreshInfo();
    m_base = undoState();
    m_undoTimer = new QTimer(this);
    m_undoTimer->setSingleShot(true);
    connect(m_undoTimer, &QTimer::timeout, this, &LatheWorkspace::settleUndo);
    connect(this, &LatheWorkspace::changed, this, [this] {
        m_ncStale = true;
        if (!m_undoing) m_undoTimer->start(0);
    });
}

QWidget *LatheWorkspace::buildPartTab() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(6, 6, 6, 6);
    v->addWidget(buildSetupPanel());
    auto *g = new QGroupBox(QStringLiteral("Parça profili"));
    auto *f = new QFormLayout(g);
    f->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_axis = new QComboBox;
    m_axis->addItems({QStringLiteral("Otomatik"), QStringLiteral("X ekseni"), QStringLiteral("Y ekseni"), QStringLiteral("Z ekseni")});
    m_front = new QComboBox;
    m_front->addItems({QStringLiteral("Eksenin + ucu (sağ / üst)"), QStringLiteral("Eksenin - ucu (sol / alt)")});
    m_drawAxis = new QComboBox;
    m_drawAxis->addItems({QStringLiteral("Otomatik"), QStringLiteral("Y = 0 çizgisi"), QStringLiteral("Çizimin alt kenarı"), QStringLiteral("Çizimin ortası (tam kesit)")});
    for (QComboBox *c : {m_axis, m_front, m_drawAxis}) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(10);
    }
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
    m_opsInfo = infoBox();
    v->addWidget(m_opsInfo);
    v->addStretch(1);
    syncStockToUi();
    auto *sa = new QScrollArea;
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setWidget(w);
    return sa;
}

QWidget *LatheWorkspace::buildOpsTab() {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(8, 2, 8, 8);
    v->setSpacing(6);
    m_opsHeader = new QWidget;
    auto *head = new QHBoxLayout(m_opsHeader);
    head->setContentsMargins(12, 9, 10, 3);
    auto *title = new QLabel(QStringLiteral("İşlemler"));
    title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 15px;").arg(art::condensed()));
    head->addWidget(title);
    head->addStretch(1);
    m_opsTime = new QLabel;
    m_opsTime->setToolTip(QStringLiteral("Toplam tahmini süre"));
    head->addWidget(m_opsTime);
    m_opsTree = new QTreeWidget;
    oplist::setup(m_opsTree);
    m_opsTree->setContextMenuPolicy(Qt::CustomContextMenu);
    auto *del = new QShortcut(QKeySequence::Delete, m_opsTree, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(del, &QShortcut::activated, this, [this] { deleteOp(); });
    v->addWidget(m_opsTree, 1);
    auto *add = new QPushButton(art::line(QStringLiteral("plus")), QStringLiteral("Depodan takım ekle"));
    add->setToolTip(QStringLiteral("Takım deposundan takım seç ve T numarasını ver. Yeni işlemler bu takımın altına gelir."));
    add->setAutoDefault(false);
    add->setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: 1px solid palette(mid); padding: 5px; } QPushButton:hover { background: palette(highlight); }"));
    connect(add, &QPushButton::clicked, this, [this] { addFromLibrary(); });
    v->addWidget(add);
    m_opsFoot = new QLabel;
    m_opsFoot->setWordWrap(true);
    m_opsFoot->setStyleSheet(QStringLiteral("color: palette(dark); font-size: 13px;"));
    v->addWidget(m_opsFoot);
    connect(m_opsTree, &QTreeWidget::itemSelectionChanged, this, [this] {
        auto *it = m_opsTree->currentItem();
        const QVariant tv = it ? it->data(0, kRoleTool) : QVariant();
        if (tv.isValid()) {
            // takım düğümü: bu takımı seçer, yeni işlemler altına eklenir
            const int st = tv.toInt();
            if (st != m_activeTool) {
                m_activeTool = st;
                // Ağaç hemen yenilenirse çift tık (takımı düzenle) kaybolur: yenileme çift tık süresi kadar bekler
                QTimer::singleShot(QApplication::doubleClickInterval() + 50, this, [this, st] {
                    if (m_activeTool == st) setActiveTool(st);
                });
            }
            return;
        }
        const QVariant ov = it ? it->data(0, kRoleOp) : QVariant();
        m_sel = ov.isValid() ? ov.toInt() : -1;
        if (m_sel >= 0 && m_sel < int(m_job.ops.size())) m_activeTool = m_job.ops[size_t(m_sel)].p.station;
        m_view->setSelectedOp(m_sel);
        viewsChanged();
    });
    connect(m_opsTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        if (!it) return;
        if (it->data(0, kRoleTool).isValid()) { editProgramTool(it->data(0, kRoleTool).toInt()); return; }
        const QVariant ov = it->data(0, kRoleOp);
        if (ov.isValid()) editOperation(ov.toInt());
    });
    connect(m_opsTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QMenu m;
        if (auto *it = m_opsTree->itemAt(pos); it && it->data(0, kRoleTool).isValid()) {
            const int st = it->data(0, kRoleTool).toInt();
            m.addAction(QStringLiteral("Takımı düzenle / T numarasını değiştir…"), this, [this, st] { editProgramTool(st); });
            m.addAction(QStringLiteral("Sil"), this, [this] { deleteOp(); });
            m.exec(m_opsTree->viewport()->mapToGlobal(pos));
            return;
        }
        m.addAction(QStringLiteral("Düzenle…"), this, [this] { if (m_sel >= 0) editOperation(m_sel); });
        if (m_sel >= 0 && m_sel < int(m_job.ops.size())) {  // takım strateji penceresinde değil burada değişir
            const int idx = m_sel;
            const Operation &op = m_job.ops[size_t(idx)];
            QMenu *tm = m.addMenu(QStringLiteral("Takımını değiştir"));
            for (const Tool &t : m_job.tools) {
                if (!toolFits(op.kind, t) && !toolFits(sideVariant(op.kind, t.isInternal()), t)) continue;
                const int st = t.station;
                QAction *a = tm->addAction(QStringLiteral("%1  %2").arg(t.tCode(), t.name), this, [this, idx, st] { setOpTool(idx, st); });
                a->setCheckable(true);
                a->setChecked(st == op.p.station);
            }
            tm->addSeparator();
            tm->addAction(QStringLiteral("Takım Deposu…"), this, [this, idx] {
                const std::vector<Tool> before = m_job.tools;
                const int st = pickDepotTool(this);
                if (st <= 0) return;
                toolsUpdated(before);
                setOpTool(idx, st);
            });
        }
        m.addAction(QStringLiteral("Kesme değerlerini sakla (denendi)"), this, [this] { rememberCut(m_sel); });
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
        t.name = QStringLiteral("Yeni takım");
        const std::map<int, QString> used = usedTools();
        LatheToolDialog d(t, this, false, &used);
        if (d.exec() != QDialog::Accepted) return;
        const std::vector<Tool> before = m_job.tools;
        putTool(t);
        toolsUpdated(before);
    });
    tb->addAction(QStringLiteral("Takım Deposu..."), this, [this] { addFromLibrary(); });
    auto current = [this] {
        auto *it = m_toolsTree->currentItem();
        const int i = it ? it->data(0, kRoleOp).toInt() : -1;
        return i >= 0 && i < int(m_job.tools.size()) ? m_job.tools[size_t(i)].station : 0;
    };
    tb->addAction(QStringLiteral("Düzenle"), this, [this, current] { editProgramTool(current()); });
    tb->addAction(QStringLiteral("Sil"), this, [this, current] {
        const int st = current();
        const Tool *t = m_job.tool(st);
        if (!t) return;
        for (const Operation &o : m_job.ops)
            if (o.p.station == st) {
                QMessageBox::information(this, QStringLiteral("Takım"), QStringLiteral("%1 %2 işlemlerde kullanılıyor. Önce o işlemleri silin.").arg(t->tCode(), t->name));
                return;
            }
        m_job.tools.erase(m_job.tools.begin() + (t - m_job.tools.data()));
        if (m_activeTool == st) m_activeTool = 0;
        refreshTools();
        refreshOps();
        emit changed();
    });
    v->addWidget(tb);
    m_toolsTree = new QTreeWidget;
    m_toolsTree->setHeaderLabels({QStringLiteral("T"), QStringLiteral("Takım"), QStringLiteral("Uç")});
    m_toolsTree->setIconSize(QSize(28, 28));
    m_toolsTree->setRootIsDecorated(false);
    v->addWidget(m_toolsTree, 1);
    connect(m_toolsTree, &QTreeWidget::itemDoubleClicked, this, [this, current] { editProgramTool(current()); });
    return w;
}

QWidget *LatheWorkspace::buildNcPanel() {
    m_ncPanel = new NcPanel;
    m_ncPanel->setControl(QStringLiteral("Fanuc 0i-TF Plus"));
    m_nc = m_ncPanel->view();
    m_ncInfo = m_ncPanel->info();
    m_nc->setPlaceholderText(QStringLiteral("Fanuc 0i-TF Plus NC kodu burada görünecek.\n\nİşleme adımından işlem ekleyin, sonra NC Kod adımında\n\"NC Kod Oluştur\" düğmesine basın."));
    connect(m_ncPanel->refresh(), &QToolButton::clicked, this, [this] { generateNc(); });
    connect(m_ncPanel->save(), &QPushButton::clicked, this, [this] { saveNc(); });
    connect(m_ncPanel->options(), &QPushButton::clicked, this, [this] { postSettingsDialog(); });
    connect(m_ncPanel, &NcPanel::copied, this, [this] { emit message(QStringLiteral("NC kod panoya kopyalandı.")); });
    connect(m_ncPanel, &NcPanel::linePicked, this, &LatheWorkspace::onNcLine);
    connect(m_ncPanel, &NcPanel::closed, this, &LatheWorkspace::clearNcLine);
    return m_ncPanel;
}

// İşlemlerin koddaki yeri: "N1 (AD)" ya da "(AD - AYNI TAKIM T0101)" satırları. Yolu olmayan işlem kodda yoktur.
void LatheWorkspace::setNcMarks() {
    static const QRegularExpression head(QStringLiteral("^N\\d+ \\(|- AYNI TAKIM T\\d+\\)$"));
    std::vector<int> ops;
    for (int i = 0; i < int(m_job.ops.size()); ++i)
        if (!m_job.ops[size_t(i)].moves.empty() && m_job.tool(m_job.ops[size_t(i)].p.station)) ops.push_back(i);
    std::vector<NcMark> marks;
    const QStringList lines = m_nc->toPlainText().split(QLatin1Char('\n'));
    for (int l = 0; l < lines.size() && marks.size() < ops.size(); ++l)
        if (lines[l].contains(head)) {
            const int op = ops[marks.size()];
            marks.push_back({l, op, m_job.ops[size_t(op)].title()});
        }
    m_ncPanel->setMarks(std::move(marks));
}

void LatheWorkspace::onNcLine(int line) {
    if (m_simOn || !m_ncPanel->isVisible()) return;
    const int oi = m_ncPanel->opAt(line);
    clearNcLine();
    if (oi < 0 || oi >= int(m_job.ops.size())) return;
    const Operation &op = m_job.ops[size_t(oi)];
    const Tool *t = m_job.tool(op.p.station);
    const NcPosition pos = ncPositionAt(m_nc->toPlainText(), line);
    if (!t || !pos.hasX || !pos.hasZ) return;
    m_ncToolShown = true;
    m_view->setTool(t, pos.z, pos.x / 2, pos.c);
    if (m_card) m_card->hide();
    m_simCard->setInfo(SimCard::Plain, QStringLiteral("Satır %1").arg(line + 1),
                       {{QStringLiteral("İşlem"), QStringLiteral("%1. %2").arg(oi + 1).arg(op.title())},
                        {QStringLiteral("Takım"), QStringLiteral("%1 %2").arg(t->tCode(), t->name)},
                        {QStringLiteral("Konum"), QStringLiteral("X %1  Z %2").arg(pos.x, 0, 'f', 3).arg(pos.z, 0, 'f', 3)}});
}

void LatheWorkspace::clearNcLine() {
    if (!m_ncToolShown) return;
    m_ncToolShown = false;
    if (m_simOn) return;
    m_view->setTool(nullptr, 0, 0);
    m_simCard->hide();
    updateCard();
}

void LatheWorkspace::showTab(int i) {
    m_panel = std::clamp(i, 0, PanelCount - 1);
    emit panelRequested(m_panel);
}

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
    syncSetupToUi();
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
    viewsChanged(true);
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
    m_meshXf = Mesh();
    if (m_job.source == 1) ok = extractProfile2D(m_drawing, m_job.setup, m_job.profile, &err);
    else if (!m_mesh.empty()) {
        m_meshXf = m_mesh;
        if (m_job.setup.hasRotation()) m_meshXf.transform(m_job.setup.rotation());
        ok = extractProfile(m_meshXf, m_job.setup, m_job.profile, &err);
    } else { m_job.profile = Profile(); err = QStringLiteral("Model yok"); }
    // 3D görünüm için parça: model veya (çizimden) döndürülmüş profil
    m_partWorld = Mesh();
    if (ok && m_job.source == 0 && !m_meshXf.empty()) m_partWorld = modelToWorld(m_meshXf, m_job.profile);
    else if (ok && m_job.profile.valid()) m_partWorld = revolvedToWorld(revolve(m_job.profile.outer, m_job.profile.inner, 96));
    m_3dFitted = false;
    if (m_featuresFound) {
        m_features = ok ? findLatheFeatures(m_job, m_job.source == 0 ? &m_partWorld : nullptr, m_featOpt) : std::vector<LatheFeature>();
        m_selFeature = -1;
        m_view->setHighlight({});
        refreshFeatures();
    }
    if (!ok && !err.isEmpty()) emit message(QStringLiteral("Profil: ") + err);
    for (Operation &o : m_job.ops) o.dirty = true;
    refreshInfo();
    refreshOps();
    m_view->fit();
    if (m_setupModel) m_setupModel->setText(m_job.source == 1 ? m_drawingName : m_modelName);
    viewsChanged(true);
    if (is3D()) { m_view3d->setView(Viewer::View::Iso); m_3dFitted = true; }
    emit changed();
    return ok;
}

static int g_sourceRev = 1;  // geri alınınca sayı küçülür; yeni model eskisiyle karışmasın diye ayrı sayılır

bool LatheWorkspace::useModel(const Mesh &mesh) {
    m_mesh = mesh;
    m_sourceRev = ++g_sourceRev;
    m_modelName = mesh.name;
    m_job.source = 0;
    const bool first = !m_job.profile.valid();
    const bool ok = reextract();
    if (ok && (first || m_job.stock.diameter < 2 * m_job.profile.maxR)) stockFromProfile();
    return ok;
}

bool LatheWorkspace::useDrawing(const Drawing2D &d, const QString &name) {
    m_drawing = d;
    m_sourceRev = ++g_sourceRev;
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
    DxfReport rep;
    if (!d.loadDxf(dxf, &err, 0.01, &rep)) {
        QMessageBox::warning(this, QStringLiteral("Çizim açılamadı"), err);
        return false;
    }
    dxfnotice::show(this, d, rep);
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
}

void LatheWorkspace::refreshOps() {
    const int keep = m_sel;
    m_opsTree->blockSignals(true);
    m_opsTree->clear();
    // FurCam Freze İşlem ağacı: Operasyon 1 > Ayar > takım > işlemler; ikinci takımdan itibaren önce "Takımdeğiştir"
    Job one = m_job;
    one.ops.clear();
    auto opMinutes = [&](const Operation &op) {
        one.ops.assign(1, op);
        return cycleMinutes(one);
    };
    bool allDone = true;
    for (const Operation &op : m_job.ops) allDone = allDone && !op.dirty;
    m_opsTime->setText(m_job.ops.empty() ? QString()
                                         : QStringLiteral("Süre <b>%1%2</b>").arg(oplist::shortTime(cycleMinutes(m_job) * 60), allDone ? QString() : QStringLiteral("+")));
    {
        const bool stock = m_job.setup.datumRef == 1, back = m_job.setup.datumEnd == 1;
        m_opsFoot->setText(QStringLiteral("Kütük Ø%1 × %2 · G%3 Z0: %4 %5")
                               .arg(m_job.stock.diameter, 0, 'f', 1).arg(m_job.stock.length, 0, 'f', 1).arg(std::clamp(m_post.workOffset, 54, 59))
                               .arg(stock ? QStringLiteral("kütük") : QStringLiteral("parça"), back ? QStringLiteral("arkası") : QStringLiteral("önü")));
    }
    auto toolNode = [&](int st) {
        const Tool *t = m_job.tool(st);
        auto *g = new QTreeWidgetItem(m_opsTree, {t ? t->name : QStringLiteral("programda yok")});
        g->setIcon(0, t ? latheToolIcon(*t, 24) : cmdIcon(Cmd::FeatTurn));
        g->setData(0, kRoleTool, st);
        g->setData(0, oplist::RoleKind, int(oplist::Tool));
        g->setData(0, oplist::RoleTag, t ? t->tCode() : QStringLiteral("T%1").arg(st, 2, 10, QLatin1Char('0')));
        g->setData(0, oplist::RoleActive, st == m_activeTool);
        g->setToolTip(0, (t ? t->tCode() + QStringLiteral(" ") + t->name + QStringLiteral(" · ") + toolKindName(t->kind) + (t->insert.isEmpty() ? QString() : QStringLiteral(" · ") + t->insert) + QStringLiteral("\n") : QString()) +
                             QStringLiteral("Tıklayın: bu takımı seçer; yeni işlemler bunun altına eklenir\nÇift tık: takımı düzenle, T numarasını değiştir"));
        return g;
    };
    QTreeWidgetItem *group = nullptr, *current = nullptr;
    int groupTool = -1;
    for (int i = 0; i < int(m_job.ops.size()); ++i) {
        const Operation &op = m_job.ops[size_t(i)];
        if (op.p.station != groupTool || !group) {
            group = toolNode(op.p.station);
            groupTool = op.p.station;
        }
        auto *it = new QTreeWidgetItem(group, {op.title()});
        it->setIcon(0, latheOpIcon(op.kind, 24));
        it->setData(0, kRoleOp, i);
        it->setData(0, oplist::RoleKind, int(oplist::Op));
        it->setData(0, oplist::RoleTag, QStringLiteral("%1.").arg(i + 1));
        it->setData(0, oplist::RoleState, int(op.dirty ? oplist::Dirty : op.warnings.isEmpty() ? oplist::Ready : oplist::Warning));
        QString tip = op.title();
        if (op.p.zRange && opHasZRange(op.kind)) {
            const QString zr = QStringLiteral("Z%1 / Z%2").arg(op.p.zrFrom).arg(op.p.zrTo);
            it->setText(0, op.title() + QStringLiteral(" · Z%1/%2").arg(op.p.zrFrom).arg(op.p.zrTo));
            tip += QStringLiteral("\nYalnız ") + zr + QStringLiteral(" arası işlenir");
        }
        if (op.dirty) tip += QStringLiteral("\nHesaplanmadı: Tümünü hesapla (F5)");
        else if (!op.moves.empty()) {
            double feedLen = 0;
            for (size_t k = 1; k < op.moves.size(); ++k)
                if (op.moves[k].type != Move::Rapid) feedLen += std::hypot(op.moves[k].z - op.moves[k - 1].z, op.moves[k].r - op.moves[k - 1].r);
            const QString time = oplist::shortTime(opMinutes(op) * 60);
            it->setData(0, oplist::RoleRight, time);
            tip += QStringLiteral("\nSüre %1 · S%2 F%3\nKesme %4 mm · %5 hareket").arg(time).arg(op.p.rpm).arg(op.p.feed).arg(feedLen, 0, 'f', 0).arg(op.moves.size());
        }
        for (const QString &w : op.warnings) tip += QStringLiteral("\nUyarı: ") + w;
        it->setToolTip(0, tip);
        if (i == keep) current = it;
    }
    auto hint = [](QTreeWidgetItem *it, const QString &t) {
        it->setText(0, t);
        it->setData(0, oplist::RoleKind, int(oplist::Hint));
        it->setFlags(Qt::ItemIsEnabled);
    };
    bool activeUsed = false;
    for (const Operation &o : m_job.ops) activeUsed = activeUsed || o.p.station == m_activeTool;
    if (m_activeTool > 0 && !activeUsed) hint(new QTreeWidgetItem(toolNode(m_activeTool)), QStringLiteral("Yukarıdan bir işlem seçin, bu takımın altına eklenir."));
    if (m_job.ops.empty() && m_activeTool <= 0)
        hint(new QTreeWidgetItem(m_opsTree), QStringLiteral("Henüz işlem yok. Depodan takım ekleyip T numarasını verin, sonra yukarıdan işlem seçin."));
    m_opsTree->expandAll();
    if (current) current->setSelected(true), m_opsTree->setCurrentItem(current);
    m_opsTree->blockSignals(false);
    if (m_opsInfo) {
        // FurCam Freze İşlem paneli gibi: makine, kütük, parça, süre
        int changes = 0, last = -1;
        for (const Operation &op : m_job.ops) {
            if (op.p.station != last) ++changes;
            last = op.p.station;
        }
        const Profile &pr = m_job.profile;
        QString t = QStringLiteral("<b>Makine:</b> SMEC SL2500BM (Fanuc 0i-TF Plus)<br><b>Kütük:</b> Ø%1 × %2 mm, alın payı %3<br>")
                        .arg(m_job.stock.diameter, 0, 'f', 2).arg(m_job.stock.length, 0, 'f', 2).arg(m_job.stock.faceAllow, 0, 'f', 2);
        if (pr.valid()) t += QStringLiteral("<b>Parça:</b> Ø%1 × %2 mm%3<br>").arg(2 * pr.maxR, 0, 'f', 2).arg(-pr.zMin, 0, 'f', 2).arg(pr.inner.empty() ? QString() : QStringLiteral(", delikli"));
        t += QStringLiteral("<b>İşlem:</b> %1, takım değişimi %2").arg(m_job.ops.size()).arg(changes);
        if (!m_job.ops.empty())
            t += allDone ? QStringLiteral("<br><b>Program süresi:</b> yaklaşık %1 dk").arg(cycleMinutes(m_job), 0, 'f', 1)
                         : QStringLiteral("<br><i>Hesaplanmamış işlem var (F5).</i>");
        m_opsInfo->setText(t);
    }
    m_sel = keep < int(m_job.ops.size()) ? keep : -1;
    m_view->setSelectedOp(m_sel);
    viewsChanged();
}

// Seçili işlem kartı: devir, ilerleme, süre
void LatheWorkspace::updateCard() {
    if (!m_card) return;
    if (m_simOn || m_sel < 0 || m_sel >= int(m_job.ops.size())) {
        m_card->hide();
        return;
    }
    const Operation &op = m_job.ops[size_t(m_sel)];
    QList<QPair<QString, QString>> v = {{QStringLiteral("S"), QString::number(op.p.rpm)}, {QStringLiteral("F"), QString::number(op.p.feed)}};
    if (op.p.zRange && opHasZRange(op.kind)) v.push_back({QStringLiteral("Z"), QStringLiteral("%1 / %2").arg(op.p.zrFrom).arg(op.p.zrTo)});
    if (!op.dirty && !op.moves.empty()) {
        Job one = m_job;
        one.ops.assign(1, op);
        v.push_back({QStringLiteral("Süre"), oplist::shortTime(cycleMinutes(one) * 60)});
    }
    m_card->primary()->setText(QStringLiteral("Ayarları aç"));
    m_card->secondary()->setText(QStringLiteral("İzle"));
    m_card->show(QStringLiteral("%1. %2").arg(m_sel + 1).arg(op.title()), v, op.warnings.join('\n'));
}

void LatheWorkspace::setViewColors(const QColor &top, const QColor &bottom) {
    if (m_view3d) m_view3d->setBackground(top, bottom);
    if (m_view) m_view->setBackground(top, bottom);
}

void LatheWorkspace::closeSimulation() { closeSim(); }

void LatheWorkspace::opsChanged() {
    if (m_simOn) { m_simOn = false; m_simTimer->stop(); m_view->setRemaining(nullptr); m_view->setTool(nullptr, 0, 0); m_view->setPathLimit(-1, -1); m_simTool = nullptr; m_3dMeshDirty = true;
        m_simCard->hide(); m_simTime->clear(); m_simSlider->setParts({}); m_simSlider->setEnabled(false); setPlayIcon(m_playBtn, false); }
    m_simCache.reset();
    simReset();
    updateMachine3D();
    refreshOps();
    emit changed();
}

void LatheWorkspace::addOperation(OpKind k, bool showDialog) {
    if (showDialog && m_job.tools.empty()) {  // programda takım yok: önce depodan takım ve T numarası
        addFromLibrary();
        if (m_job.tools.empty()) return;
    }
    // Unsurlar sekmesinde uygun bir unsur seçiliyse işlem ona göre açılır
    if (m_panel == PanelFeatures && m_selFeature >= 0 && m_selFeature < int(m_features.size())) {
        const std::vector<OpKind> ks = featureOps(m_features[size_t(m_selFeature)]);
        if (std::find(ks.begin(), ks.end(), k) != ks.end()) { addOperationForFeature(m_selFeature, k, showDialog); return; }
    }
    // Genel (dış) torna işlemi + seçili iç takım (bara) -> iç eşi (EdgeCAM "Kaba Tornalama" gibi).
    // Açıkça iç işlem (İç Kaba, İç Bitirme ...) seçildiyse dış takım yüzünden dışa çevrilmez
    if (const Tool *t = m_activeTool > 0 ? m_job.tool(m_activeTool) : nullptr)
        if (opIsOutside(k, nullptr) && !toolFits(k, *t) && toolFits(sideVariant(k, t->isInternal()), *t)) k = sideVariant(k, t->isInternal());
    if (!ensureToolFor(k, showDialog)) return;
    Operation op = makeOperation(k, m_job);
    applyActiveTool(op);
    opmem::applyCut(op, m_job);
    if (showDialog && !(LatheOpDialog(op, m_job, this).exec() == QDialog::Accepted)) return;
    const int at = insertIndexFor(op.p.station);
    m_job.ops.insert(m_job.ops.begin() + at, op);
    m_sel = at;
    m_activeTool = op.p.station;
    compute(m_job.ops[at], m_job, at);
    showTab(PanelOps);
    opsChanged();
}

void LatheWorkspace::editOperation(int i) {
    if (i < 0 || i >= int(m_job.ops.size())) return;
    if (!(LatheOpDialog(m_job.ops[size_t(i)], m_job, this).exec() == QDialog::Accepted)) return;
    compute(m_job.ops[i], m_job, i);
    // sonraki işlemler bunun sonucuna bağlı olabilir (ön delik)
    for (int j = i + 1; j < int(m_job.ops.size()); ++j) m_job.ops[j].dirty = true;
    opsChanged();
}

void LatheWorkspace::editTools() { showTab(PanelTools); }

int LatheWorkspace::insertIndexFor(int station) const {
    const int n = int(m_job.ops.size());
    if (m_activeTool <= 0) return m_sel >= 0 && m_sel < n ? m_sel + 1 : n;  // otomatik: seçili işlemin altına
    // seçili takımın altına: seçili işlem o takımdansa onun altına, değilse takımın son işleminin altına, yoksa sona (Takımdeğiştir)
    if (m_sel >= 0 && m_sel < n && m_job.ops[size_t(m_sel)].p.station == station) return m_sel + 1;
    for (int i = n - 1; i >= 0; --i)
        if (m_job.ops[size_t(i)].p.station == station) return i + 1;
    return n;
}

void LatheWorkspace::applyActiveTool(Operation &op) const {
    const Tool *t = m_activeTool > 0 ? m_job.tool(m_activeTool) : nullptr;
    if (!t || op.p.station == t->station) return;
    // seçili takım bu işleme uymuyorsa (ör. iç kabada dış kater) işlemin kendi uygun takımı kalır
    if (!toolFits(op.kind, *t)) return;
    OpParams &p = op.p;
    p.station = t->station;
    const bool thread = op.kind == OpKind::ThreadOD || op.kind == OpKind::ThreadID || op.kind == OpKind::ThreadProfile;
    if (!thread && t->vc > 0) p.vc = std::round(t->vc * materialVcFactor(m_job.material));
    if (t->feed > 0) p.feed = t->feed;
    if (isTap(op.kind)) {
        p.pitch = t->pitch;
        p.liveRpm = rpmFromVc(t->vc * materialVcFactor(m_job.material), t->dia, 6000);
    }
    if (t->doc > 0 && !isCDrill(op.kind)) p.doc = t->doc;
    p.rpm = rpmFromVc(p.vc, rpmRefDia(op, m_job), 4000);
}

void LatheWorkspace::setActiveTool(int station) {
    m_activeTool = station > 0 && m_job.tool(station) ? station : 0;
    // seçili işlem başka takımınsa seçim kalkar: yeni işlemler bu takımın altına
    if (m_sel >= 0 && m_sel < int(m_job.ops.size()) && m_activeTool > 0 && m_job.ops[size_t(m_sel)].p.station != m_activeTool) {
        int last = -1;
        for (int i = 0; i < int(m_job.ops.size()); ++i)
            if (m_job.ops[size_t(i)].p.station == m_activeTool) last = i;
        m_sel = last;
    }
    refreshOps();
    showTab(PanelOps);
    if (const Tool *t = m_job.tool(m_activeTool))
        emit message(QStringLiteral("Seçili takım %1 %2: eklenen işlemler bu takımın altına gelir").arg(t->tCode(), t->name));
    else
        emit message(QStringLiteral("Takım otomatik: işleme göre uygun takım seçilir"));
}

std::map<int, QString> LatheWorkspace::usedTools() const {
    std::map<int, QString> used;
    for (const Operation &o : m_job.ops)
        if (const Tool *u = m_job.tool(o.p.station)) used[u->station] = u->name;
    if (const Tool *u = m_activeTool > 0 ? m_job.tool(m_activeTool) : nullptr) used[u->station] = u->name;
    return used;
}

void LatheWorkspace::putTool(const Tool &t) {
    auto &v = m_job.tools;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Tool &o) { return o.station == t.station; }), v.end());
    v.push_back(t);
    std::sort(v.begin(), v.end(), [](const Tool &a, const Tool &b) { return a.station < b.station; });
}

int LatheWorkspace::pickDepotTool(QWidget *parent) {
    LatheToolStoreDialog store(parent, true);
    store.setProgramTools(usedTools());
    if (store.exec() != QDialog::Accepted || !store.hasSelection()) return 0;
    putTool(store.selectedTool());
    return store.selectedTool().station;
}

void LatheWorkspace::toolsUpdated(const std::vector<Tool> &before) {
    auto find = [](const std::vector<Tool> &v, int st) -> const Tool * {
        for (const Tool &t : v)
            if (t.station == st) return &t;
        return nullptr;
    };
    for (Operation &o : m_job.ops) {
        const Tool *a = find(before, o.p.station), *b = m_job.tool(o.p.station);
        if (a && b && a->toJson() != b->toJson()) o.dirty = true;
    }
    refreshTools();
    refreshOps();
    emit changed();
}

void LatheWorkspace::editProgramTool(int station) {
    const Tool *cur = m_job.tool(station);
    if (!cur) return;
    Tool t = *cur;
    std::map<int, QString> used = usedTools();
    used.erase(station);
    LatheToolDialog d(t, this, false, &used, station);
    if (d.exec() != QDialog::Accepted) return;
    changeProgramTool(station, t);
}

void LatheWorkspace::changeProgramTool(int station, const Tool &t) {
    Tool old = *m_job.tool(station);
    const int to = t.station;
    old.station = to;
    old.offset = t.offset;
    const bool geometry = old.toJson() != t.toJson();  // yalnız T değiştiyse yollar geçerli kalır
    const bool swap = to != station && usedTools().count(to) > 0;
    if (to != station) {
        if (swap) {  // iki takımın numaraları takas edilir
            Tool other = *m_job.tool(to);
            other.station = station;
            putTool(other);
        } else {
            auto &v = m_job.tools;
            v.erase(std::remove_if(v.begin(), v.end(), [&](const Tool &o) { return o.station == station; }), v.end());
        }
        for (Operation &o : m_job.ops) {
            if (o.p.station == station) o.p.station = to;
            else if (swap && o.p.station == to) o.p.station = station;
        }
        if (m_activeTool == station) m_activeTool = to;
        else if (swap && m_activeTool == to) m_activeTool = station;
    }
    putTool(t);
    if (geometry)
        for (Operation &o : m_job.ops)
            if (o.p.station == to) o.dirty = true;
    m_simCache.reset();
    m_milled.clear();
    m_pullRegion.reset();
    toolsUpdated(m_job.tools);
}

bool LatheWorkspace::ensureToolFor(OpKind k, bool ask) {
    auto fitting = [&] {
        for (const Tool &t : m_job.tools)
            if (toolFits(k, t)) return true;
        return false;
    };
    if (fitting()) return true;
    const QString text = QStringLiteral("%1 için uygun takım yok: Takım Deposu'ndan %2 ekleyin").arg(opKindName(k), isTap(k) ? toolKindName(defaultToolKind(k)) + QStringLiteral(" (kılavuz)") : toolKindName(defaultToolKind(k)));
    emit message(text);
    if (!ask) return true;  // komut satırı / sınama: işlem uyarıyla eklenir
    addFromLibrary();       // depodan seçtir, T numarasını orada kullanıcı verir
    if (fitting()) return true;
    QMessageBox::information(this, QStringLiteral("Takım"), text + QStringLiteral("."));
    return false;
}

void LatheWorkspace::setOpTool(int index, int station) {
    const Tool *t = m_job.tool(station);
    if (index < 0 || index >= int(m_job.ops.size()) || !t) return;
    Operation &op = m_job.ops[size_t(index)];
    const OpKind k = sideVariant(op.kind, t->isInternal());
    if (!toolFits(op.kind, *t) && !toolFits(k, *t)) {
        QMessageBox::information(this, QStringLiteral("Takım"), QStringLiteral("%1 %2 bu işleme uymuyor, işlemin takımı değişmedi.").arg(t->tCode(), t->name));
        return;
    }
    if (!toolFits(op.kind, *t)) op.kind = k;
    m_activeTool = station;
    applyActiveTool(op);  // takımın kesme değerleri de gelir
    opmem::applyCut(op, m_job);
    m_sel = index;
    compute(op, m_job, index);
    for (int j = index + 1; j < int(m_job.ops.size()); ++j) m_job.ops[size_t(j)].dirty = true;  // sonrakiler buna bağlı olabilir
    opsChanged();
}

void LatheWorkspace::addFromLibrary() {
    const std::vector<Tool> before = m_job.tools;
    const int st = pickDepotTool(this);
    if (st <= 0) return;
    m_activeTool = st;
    toolsUpdated(before);
    showTab(PanelOps);
    const Tool *t = m_job.tool(st);
    emit message(QStringLiteral("%1 %2 programa eklendi ve seçildi: yeni işlemler bu takımın altına gelir").arg(t->tCode(), t->name));
}

void LatheWorkspace::deleteOp() {
    auto usedBy = [this](int st) {
        int c = 0;
        for (const Operation &o : m_job.ops) c += o.p.station == st;
        return c;
    };
    // Takım düğümü seçiliyse: takım işlem listesinden çıkar (altındaki işlemlerle birlikte). Taret / takım deposu değişmez
    auto *it = m_opsTree ? m_opsTree->currentItem() : nullptr;
    const QVariant tv = it ? it->data(0, kRoleTool) : QVariant();
    if (tv.isValid()) {
        const int st = tv.toInt();
        const int c = usedBy(st);
        const Tool *t = m_job.tool(st);
        const QString name = t ? t->tCode() + QStringLiteral(" ") + t->name : QStringLiteral("T%1").arg(st);
        if (c > 0 && QMessageBox::question(this, QStringLiteral("Takımı sil"),
                                           QStringLiteral("%1 ve altındaki %2 işlem silinsin mi?").arg(name).arg(c)) != QMessageBox::Yes)
            return;
        int first = -1;
        for (int i = 0; i < int(m_job.ops.size()); ++i)
            if (m_job.ops[size_t(i)].p.station == st && first < 0) first = i;
        m_job.ops.erase(std::remove_if(m_job.ops.begin(), m_job.ops.end(), [st](const Operation &o) { return o.p.station == st; }), m_job.ops.end());
        for (int j = std::max(0, first); j < int(m_job.ops.size()); ++j) m_job.ops[size_t(j)].dirty = true;
        if (m_activeTool == st) m_activeTool = 0;
        m_sel = -1;
        opsChanged();
        emit message(QStringLiteral("%1 işlem listesinden silindi").arg(name));
        return;
    }
    if (m_sel < 0 || m_sel >= int(m_job.ops.size())) return;
    const int st = m_job.ops[size_t(m_sel)].p.station;
    m_job.ops.erase(m_job.ops.begin() + m_sel);
    // sonraki işlemler bunun sonucuna bağlı olabilir (ön delik, kalan malzeme)
    for (int j = m_sel; j < int(m_job.ops.size()); ++j) m_job.ops[size_t(j)].dirty = true;
    if (m_sel >= int(m_job.ops.size())) m_sel = int(m_job.ops.size()) - 1;
    // takımın son işlemi silindiyse takım da listeden kalkar
    if (usedBy(st) == 0 && m_activeTool == st) m_activeTool = 0;
    if (m_sel >= 0) m_activeTool = m_job.ops[size_t(m_sel)].p.station;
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
    m_ncToolShown = false;
    m_simOn = true;
    updateCard();
    simReset();
    m_simCache = makeSimCache();
    m_pull = barPullInfo(m_job, m_post);
    if (m_pull.op >= 0) {
        m_pullAt = m_pull.move;
        for (int i = 0; i < m_pull.op; ++i) m_pullAt += int(m_job.ops[size_t(i)].moves.size());
    }
    if (m_simMachineBtn && m_simMachineBtn->isChecked() && !is3D()) set3D(true);
    m_simSlider->blockSignals(true);
    m_simSlider->setRange(0, std::max(0, simTotal() - 1));
    m_simSlider->setValue(0);
    simBuildParts();
    m_simSlider->setEnabled(true);
    m_simSlider->blockSignals(false);
    simSeek(0);
}

void LatheWorkspace::simReset() {
    m_milled.clear();
    m_pull = BarPullInfo();
    m_pullAt = -1;
    m_pullStep = 0;
    m_simShift = 0;
    m_pullRegion.reset();
    m_simRaw.clear();
    m_view->setPartShift(0);
}

void LatheWorkspace::simSeek(int g) {
    if (!m_simOn) return;
    int oi = 0, mi = g;
    while (oi < int(m_job.ops.size()) && mi >= int(m_job.ops[oi].moves.size())) { mi -= int(m_job.ops[oi].moves.size()); ++oi; }
    if (oi >= int(m_job.ops.size())) { oi = int(m_job.ops.size()) - 1; mi = oi >= 0 ? int(m_job.ops[oi].moves.size()) - 1 : 0; }
    if (oi < 0) return;
    if (!m_simCache) m_simCache = makeSimCache();
    m_sim = simulate(m_job, oi, mi, m_simCache.get());
    m_milled.seek(m_job, oi, mi);
    const bool pulling = m_pullStep > 0 && g == m_pullAt - 1;
    m_simShift = m_pullAt < 0 ? 0 : g >= m_pullAt ? m_pull.dz : pulling ? m_pull.dz * m_pullStep / kPullSteps : 0;
    if (pulling) {
        if (!m_pullRegion) {
            // kater çekme derinliğinde: hareketin o yarıçapa kadarki kısmı
            Job j = m_job;
            auto &mv = j.ops[size_t(m_pull.op)].moves;
            mv.resize(size_t(m_pull.move) + 1);
            mv.back().r = m_pull.r;
            m_pullRegion = std::make_shared<const Region>(simulate(j, m_pull.op, m_pull.move).remaining);
        }
        m_sim.remaining = *m_pullRegion;
    }
    m_simRaw = m_sim.remaining;
    const double simC = mi >= 0 && mi < int(m_job.ops[size_t(oi)].moves.size()) ? m_job.ops[size_t(oi)].moves[size_t(mi)].c : 0;
    const bool milled = !m_milled.empty();
    if (milled) m_sim.remaining = m_milled.section(m_simRaw, simC);
    if (m_simShift != 0) {
        const double back = m_job.stock.faceAllow - m_job.stock.length + 1e-3;  // çubuğun arkası aynanın içinde: yeri aynı kalır
        for (Poly &q : m_sim.remaining)
            for (QPointF &pt : q) if (pt.x() > back) pt.rx() += m_simShift;
    }
    m_view->setPartShift(m_simShift);
    m_view->setRemaining(&m_sim.remaining, milled);
    m_view->setPathLimit(oi, mi);
    const Operation &op = m_job.ops[oi];
    const Tool *t = m_job.tool(op.p.station);
    if (mi >= 0 && mi < int(op.moves.size())) {
        if (t) m_simToolCopy = *t;
        m_simTool = t ? &m_simToolCopy : nullptr;
        m_simZ = (pulling ? op.moves[size_t(m_pull.move)].z : op.moves[mi].z) + m_simShift;
        m_simR = pulling ? m_pull.r : op.moves[mi].r;
        m_view->setTool(t, m_simZ, m_simR, op.moves[mi].c);
        m_simC = op.moves[mi].c;
    }
    m_simOp = oi;
    m_simMove = mi;
    viewsChanged(true);
    const double sec = m_simSlider->secondsAt(g), total = m_simSlider->totalSeconds();
    m_simTime->setText(QStringLiteral("<b>%1</b> <span style='color:%3'>/ %2</span>").arg(simClock(sec), simClock(total), currentTheme().ribbon.dim.name()));
    QList<QPair<QString, QString>> rows = {{QStringLiteral("Şu an"), QStringLiteral("%1. %2").arg(oi + 1).arg(op.title())},
                                           {QStringLiteral("Takım"), t ? QStringLiteral("%1 %2").arg(t->tCode(), t->name) : QStringLiteral("yok")}};
    if (mi >= 0 && mi < int(op.moves.size()))
        rows.push_back({QStringLiteral("Konum"), QStringLiteral("X %1  Z %2%3").arg(2 * m_simR, 0, 'f', 3).arg(m_simZ, 0, 'f', 3)
                                                     .arg(cAxisOp(op.kind) ? QStringLiteral("  C %1").arg(m_simC, 0, 'f', 3) : QString())});
    rows.push_back({QStringLiteral("Hareket"), QStringLiteral("%1 / %2").arg(g + 1).arg(simTotal())});
    if (m_simShift != 0)
        rows.push_back({QStringLiteral("Çubuk"), pulling ? QStringLiteral("ayna açık, çekiliyor: %1 / %2 mm").arg(m_simShift, 0, 'f', 1).arg(m_pull.dz, 0, 'f', 1)
                                                         : QStringLiteral("%1 mm çekildi").arg(m_pull.dz, 0, 'f', 1)});
    const QStringList hits = m_machineHits + m_sim.warnings;
    for (int i = 0; i < std::min(3, int(hits.size())); ++i) rows.push_back({QStringLiteral("Dikkat"), hits[i].size() > 70 ? hits[i].left(68) + QStringLiteral("…") : hits[i]});
    if (hits.size() > 3) rows.push_back({QString(), QStringLiteral("ve %1 uyarı daha").arg(hits.size() - 3)});
    m_simCard->setInfo(hits.isEmpty() ? SimCard::Good : SimCard::Bad,
                       !m_machineHits.isEmpty() ? QStringLiteral("Çarpışma var") : hits.isEmpty() ? QStringLiteral("Buraya kadar uyarı yok") : QStringLiteral("Uyarı var"), rows);
}

// Zaman çubuğunun parçaları: her işlem hareket sayısı kadar yer kaplar
void LatheWorkspace::simBuildParts() {
    std::vector<TimeBar::Part> parts;
    int n = 0;
    Job one = m_job;
    for (size_t i = 0; i < m_job.ops.size(); ++i) {
        const Operation &op = m_job.ops[i];
        if (op.moves.empty()) continue;
        one.ops.assign(1, op);
        TimeBar::Part p;
        p.from = n;
        n += int(op.moves.size());
        p.to = std::min(n, m_simSlider->maximum());
        p.number = QString::number(i + 1);
        p.name = op.title();
        p.seconds = cycleMinutes(one) * 60;
        parts.push_back(p);
    }
    m_simSlider->setParts(std::move(parts));
}

void LatheWorkspace::generateNc() {
    bool dirty = false;
    for (const Operation &op : m_job.ops) dirty = dirty || op.dirty;
    if (dirty) computeAll();
    QStringList warns;
    const QString code = postFanuc(m_job, m_post, &warns);
    m_nc->setPlainText(code);
    m_ncStale = false;
    setNcMarks();
    const SimResult sim = simulate(m_job);
    warns << sim.warnings;
    for (const Operation &op : m_job.ops)
        for (const QString &w : op.warnings) warns << op.title() + QStringLiteral(": ") + w;
    warns << toollife::warnings(toolUses());
    m_ncInfo->setText(QStringLiteral("<b>%1 satır</b>, tahmini süre <b>%2 dk</b>%3")
                          .arg(code.count('\n'))
                          .arg(cycleMinutes(m_job), 0, 'f', 1)
                          .arg(warns.isEmpty() ? QStringLiteral("<br><span style='color:#2a7a2a'>Çarpışma / dalma yok</span>")
                                               : QStringLiteral("<br><span style='color:#b86e00'>⚠ ") + warns.join(QStringLiteral("<br>⚠ ")).toHtmlEscaped() + QStringLiteral("</span>")));
}

QString LatheWorkspace::ncText() const { return m_nc->toPlainText(); }

bool LatheWorkspace::saveNc(const QString &pathIn) {
    if (m_nc->toPlainText().isEmpty() || (m_ncStale && !m_job.ops.empty())) generateNc();  // iş değiştiyse eski kod kaydedilmez
    QString path = pathIn, checked;
    if (path.isEmpty()) {
        const NcCheckSetup c = ncCheckSetup();
        ncsave::Part part;
        part.code = m_nc->toPlainText();
        part.dialect = c.dialect;
        part.options = c.options;
        if (!m_job.ops.empty()) part.material = c.material;
        const ncsave::Answer a = ncsave::confirm(window(), {part}, trial::warnings(trial::Program::Lathe, part.code), true, &checked);
        if (a == ncsave::Answer::Open) openNcCheck();
        if (a != ncsave::Answer::Save) return false;
        QSettings s;
        path = QFileDialog::getSaveFileName(this, QStringLiteral("Torna NC kodunu kaydet"),
                                            s.value(QStringLiteral("lathe/ncDir")).toString() + QStringLiteral("/O%1.nc").arg(m_post.programNumber, 4, 10, QChar('0')),
                                            QStringLiteral("NC (*.nc *.tap *.txt);;Tümü (*)"));
        if (path.isEmpty()) return false;
        s.setValue(QStringLiteral("lathe/ncDir"), QFileInfo(path).absolutePath());
    }
    QString err, code = m_nc->toPlainText();
#ifdef Q_OS_WIN
    code.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
#endif
    if (!safefile::write(path, code.toLatin1(), &err)) {  // Fanuc: ASCII
        QMessageBox::warning(this, QStringLiteral("Kaydedilemedi"), err);
        return false;
    }
    emit message(QStringLiteral("Torna NC kodu kaydedildi: %1. %2").arg(path, checked));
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
    auto *home = new QComboBox; home->addItems({QStringLiteral("G28 U0. / G28 W0. (alt alta: önce X, sonra Z)"), QStringLiteral("G28 U0. W0. (yan yana: X ve Z birlikte)"), QStringLiteral("G00 sabit nokta")});
    home->setCurrentIndex(!m_post.g28Home ? 2 : m_post.g28OneLine ? 1 : 0);
    home->setToolTip(QStringLiteral("Yan yana yazılınca takım çapraz gider. Punta ya da uzun parça varken alt alta daha güvenlidir."));
    auto *tcx = new QDoubleSpinBox; tcx->setRange(-1000, 2000); tcx->setValue(m_post.toolChangeX); tcx->setPrefix(QStringLiteral("X "));
    auto *tcz = new QDoubleSpinBox; tcz->setRange(-1000, 2000); tcz->setValue(m_post.toolChangeZ); tcz->setPrefix(QStringLiteral("Z "));
    auto *m01 = new QCheckBox(QStringLiteral("İşlemler arası M01")); m01->setChecked(m_post.optionalStop);
    auto *conv = new QCheckBox(QStringLiteral("Talaş konveyörü (M33 / M34)")); conv->setChecked(m_post.chipConveyor);
    auto *arcs = new QCheckBox(QStringLiteral("Yayları G02 / G03 yaz")); arcs->setChecked(m_post.arcs);
    auto *tol = new QDoubleSpinBox; tol->setDecimals(4); tol->setRange(0.0005, 0.1); tol->setValue(m_post.tolerance); tol->setSuffix(QStringLiteral(" mm"));
    auto *con = new QLineEdit(m_post.cAxisOn); con->setPlaceholderText(QStringLiteral("boş: yazılmaz (ör. M18 / M45)"));
    auto *coff = new QLineEdit(m_post.cAxisOff); coff->setPlaceholderText(QStringLiteral("boş: yazılmaz"));
    auto *live = new QComboBox; live->addItems({QStringLiteral("M13 (saat yönü)"), QStringLiteral("M14 (saat yönü tersi)")}); live->setCurrentIndex(m_post.liveDir == 14 ? 1 : 0);
    auto *tapM = new QLineEdit(m_post.tapM), *liveTapM = new QLineEdit(m_post.liveTapM);
    for (QLineEdit *e : {tapM, liveTapM}) {
        e->setPlaceholderText(QStringLiteral("boş: yazılmaz (yüzer tutucu)"));
        e->setToolTip(QStringLiteral("G84 / G88 öncesi S ile yazılan rijit kılavuz kodu"));
    }
    f->addRow(QStringLiteral("Program no (O)"), prog);
    f->addRow(QStringLiteral("Program adı"), name);
    f->addRow(QStringLiteral("Firma adı"), shop);
    auto *wo = new QComboBox;
    for (int g = 54; g <= 59; ++g) wo->addItem(QStringLiteral("G%1").arg(g));
    wo->setCurrentIndex(std::clamp(m_post.workOffset, 54, 59) - 54);
    f->addRow(QStringLiteral("İş koordinatı (program başı)"), wo);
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
    auto pair = [&](const QString &label, QLineEdit *a, QLineEdit *b) {
        auto *h = new QHBoxLayout;
        h->addWidget(a);
        h->addWidget(b);
        f->addRow(label, h);
    };
    pair(QStringLiteral("Rijit kılavuz kodu (eksende / tahrikli)"), tapM, liveTapM);
    auto *polyOn = new QLineEdit(m_post.polyOnM), *polyOff = new QLineEdit(m_post.polyOffM);
    auto *waveOn = new QLineEdit(m_post.waveOnM), *waveOff = new QLineEdit(m_post.waveOffM);
    for (QLineEdit *e : {polyOn, polyOff, waveOn, waveOff}) e->setPlaceholderText(QStringLiteral("boş: yazılmaz"));
    pair(QStringLiteral("Poligon aç / kapat"), polyOn, polyOff);
    pair(QStringLiteral("Devir dalgalandırma aç / kapat"), waveOn, waveOff);
    // Çubuk sürücü ve parça tutucu
    auto *bar = new QCheckBox(QStringLiteral("Çubuk sürücü: program sonunda çubuk sür, başa dön"));
    bar->setChecked(m_post.barFeed);
    auto *barSt = new QSpinBox; barSt->setRange(0, 99); barSt->setValue(m_post.barStopStation); barSt->setSpecialValueText(QStringLiteral("yok"));
    barSt->setToolTip(QStringLiteral("Dayama takımının istasyonu (takım listesinde olmalı)."));
    auto *barZ = new QDoubleSpinBox; barZ->setRange(-500, 500); barZ->setDecimals(2); barZ->setValue(m_post.barStopZ); barZ->setPrefix(QStringLiteral("Z "));
    barZ->setToolTip(QStringLiteral("Dayamanın durduğu Z: bir sonraki parçanın çubuk ön yüzü (alın payı dahil)."));
    auto *barOpen = new QLineEdit(m_post.barOpenM); barOpen->setPlaceholderText(QStringLiteral("ayna aç (tezgahınıza göre)"));
    auto *barClose = new QLineEdit(m_post.barCloseM); barClose->setPlaceholderText(QStringLiteral("ayna kapa"));
    auto *barPush = new QLineEdit(m_post.barPushM); barPush->setPlaceholderText(QStringLiteral("boş: yazılmaz"));
    auto *barCount = new QLineEdit(m_post.partCountM); barCount->setPlaceholderText(QStringLiteral("parça sayacı, boş: yazılmaz"));
    auto *barDw = new QDoubleSpinBox; barDw->setRange(0, 10); barDw->setDecimals(1); barDw->setValue(m_post.barDwell); barDw->setSuffix(QStringLiteral(" sn"));
    auto *barLoop = new QCheckBox(QStringLiteral("Sonda M99 ile başa dön (yoksa M30)")); barLoop->setChecked(m_post.barLoop);
    auto *catIn = new QLineEdit(m_post.catcherInM); catIn->setPlaceholderText(QStringLiteral("parça tutucu ileri, boş: yazılmaz"));
    auto *catOut = new QLineEdit(m_post.catcherOutM); catOut->setPlaceholderText(QStringLiteral("parça tutucu geri"));
    f->addRow(bar);
    auto *bz = new QHBoxLayout; bz->addWidget(barSt); bz->addWidget(barZ);
    f->addRow(QStringLiteral("Dayama takımı / Z"), bz);
    auto *bm = new QHBoxLayout; bm->addWidget(barOpen); bm->addWidget(barClose);
    f->addRow(QStringLiteral("Ayna aç / kapa kodu"), bm);
    f->addRow(QStringLiteral("Çubuk sür kodu"), barPush);
    f->addRow(QStringLiteral("Bekleme"), barDw);
    f->addRow(QStringLiteral("Parça sayacı kodu"), barCount);
    f->addRow(barLoop);
    auto *cm = new QHBoxLayout; cm->addWidget(catIn); cm->addWidget(catOut);
    f->addRow(QStringLiteral("Parça tutucu ileri / geri"), cm);
    auto *note = new QLabel(QStringLiteral("C ekseni fren: M68 tak / M67 çöz. Tahrikli takım M13/M14, durdur M15. Uç telafisi CAM'de yapılır: ofset sayfasında R ve T sıfır olmalı."));
    note->setWordWrap(true);
    f->addRow(note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (qEnvironmentVariableIsSet("FURCAM_LATHE_POSTSHOT")) {  // ekran görüntüsü
        d.show();
        QCoreApplication::processEvents();
        d.grab().save(qEnvironmentVariable("FURCAM_LATHE_POSTSHOT"));
        return;
    }
    if (d.exec() != QDialog::Accepted) return;
    m_post.programNumber = prog->value();
    m_post.programName = name->text();
    m_post.shopName = shop->text();
    m_post.maxRpm = rpm->value();
    m_post.spindleCCW = dir->currentIndex() == 1;
    m_post.g28Home = home->currentIndex() != 2;
    m_post.g28OneLine = home->currentIndex() == 1;
    m_post.toolChangeX = tcx->value();
    m_post.toolChangeZ = tcz->value();
    m_post.optionalStop = m01->isChecked();
    m_post.chipConveyor = conv->isChecked();
    m_post.arcs = arcs->isChecked();
    m_post.tolerance = tol->value();
    m_post.cAxisOn = con->text().trimmed();
    m_post.cAxisOff = coff->text().trimmed();
    m_post.liveDir = live->currentIndex() == 1 ? 14 : 13;
    m_post.tapM = tapM->text().trimmed().toUpper();
    m_post.liveTapM = liveTapM->text().trimmed().toUpper();
    m_post.polyOnM = polyOn->text().trimmed().toUpper();
    m_post.polyOffM = polyOff->text().trimmed().toUpper();
    m_post.waveOnM = waveOn->text().trimmed().toUpper();
    m_post.waveOffM = waveOff->text().trimmed().toUpper();
    m_post.workOffset = 54 + wo->currentIndex();
    m_post.barFeed = bar->isChecked();
    m_post.barStopStation = barSt->value();
    m_post.barStopZ = barZ->value();
    m_post.barOpenM = barOpen->text().trimmed();
    m_post.barCloseM = barClose->text().trimmed();
    m_post.barPushM = barPush->text().trimmed();
    m_post.partCountM = barCount->text().trimmed();
    m_post.barDwell = barDw->value();
    m_post.barLoop = barLoop->isChecked();
    m_post.catcherInM = catIn->text().trimmed();
    m_post.catcherOutM = catOut->text().trimmed();
    QSettings().setValue(QStringLiteral("lathe/post"), QJsonDocument(m_post.toJson()).toJson(QJsonDocument::Compact));
    if (!m_nc->toPlainText().isEmpty()) generateNc();
    emit changed();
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

void LatheWorkspace::closeSim() {
    m_simTimer->stop();
    m_simOn = false;
    updateCard();
    setPlayIcon(m_playBtn, false);
    m_view->setRemaining(nullptr);
    m_view->setTool(nullptr, 0, 0);
    m_view->setPathLimit(-1, -1);
    m_simCard->hide();
    m_simTime->clear();
    m_simSlider->setParts({});
    m_simSlider->setEnabled(false);
    m_simTool = nullptr;
    m_simCache.reset();
    simReset();
    m_machineHits.clear();
    m_3dMeshDirty = true;
    viewsChanged(true);
}

QJsonObject LatheWorkspace::projectState() const {
    QJsonObject o = toJson();
    if (m_job.source == 0) o.remove("drawing");
    o["modelName"] = m_modelName;
    o["featOpt"] = m_featOpt.toJson();
    o["featuresFound"] = m_featuresFound;
    QJsonArray fa;  // bulunan unsurlar (açınca aynı model ve ayarlarla aynen yeniden bulunur; burada okunur liste)
    for (const LatheFeature &f : m_features)
        fa.append(QJsonObject{{"type", int(f.type)}, {"name", f.typeName()}, {"text", f.describe()}, {"back", f.back},
                              {"zFront", f.zFront}, {"zBack", f.zBack}, {"dia", f.dia}, {"dia2", f.dia2}, {"depth", f.depth},
                              {"pitch", f.pitch}, {"pcd", f.pcd}, {"angle", f.angle}, {"count", f.count}});
    o["features"] = fa;
    o["selFeature"] = m_selFeature;
    o["nc"] = m_nc->toPlainText();
    if (m_ncStale) o["ncStale"] = true;
    o["ncInfo"] = m_ncInfo->text();
    o["ui"] = QJsonObject{{"tab", m_panel}, {"view3d", is3D()}, {"selOp", m_sel}, {"activeTool", m_activeTool}};
    return o;
}

void LatheWorkspace::restoreProject(const QJsonObject &o, const Mesh *mesh, const std::vector<Operation> *computed) {
    closeSim();
    m_job = Job();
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
    m_mesh = mesh ? *mesh : Mesh();
    m_sourceRev = ++g_sourceRev;
    m_modelName = o.value("modelName").toString(m_mesh.name);
    if (o.contains("featOpt")) m_featOpt.fromJson(o.value("featOpt").toObject());
    m_featuresFound = o.value("featuresFound").toBool();
    m_features.clear();
    m_selFeature = -1;
    m_sel = -1;
    syncStockToUi();
    refreshTools();
    reextract();  // profil, 3D parça ve (bulunmuşsa) unsurlar
    // Takım yolları: kayıtlı olanlar aynen (yeniden hesaplanmaz); eşleşmezse hesaplanır
    bool restored = computed && computed->size() == m_job.ops.size();
    for (size_t i = 0; restored && i < m_job.ops.size(); ++i) restored = (*computed)[i].kind == m_job.ops[i].kind;
    for (int i = 0; i < int(m_job.ops.size()); ++i) {
        if (restored) copyComputed((*computed)[size_t(i)], m_job.ops[size_t(i)]);
        else compute(m_job.ops[size_t(i)], m_job, i);
    }
    const QJsonObject ui = o.value("ui").toObject();
    const int sel = ui.value("selOp").toInt(-1);
    m_sel = sel >= 0 && sel < int(m_job.ops.size()) ? sel : -1;
    m_activeTool = m_job.tool(ui.value("activeTool").toInt(0)) ? ui.value("activeTool").toInt(0) : 0;
    refreshOps();
    m_nc->setPlainText(o.value("nc").toString());
    m_ncStale = o.value("ncStale").toBool();
    setNcMarks();
    m_ncInfo->setText(o.value("ncInfo").toString());
    if (m_featuresFound) {
        refreshFeatures();
        selectFeature(o.value("selFeature").toInt(-1));
    }
    showTab(std::clamp(ui.value("tab").toInt(1), 0, PanelCount - 1));
    set3D(ui.value("view3d").toBool());
    m_view->fit();
}

// ---------------- Geri al / yinele ----------------
// Her değişiklik changed() ile bildirilir; olay döngüsü boşalınca önceki durumla karşılaştırılır. Yalnız yeniden
// hesaplama ya da görünüm değişikliği adım sayılmaz.
LatheWorkspace::UndoState LatheWorkspace::undoState() const {
    UndoState s;
    s.job = m_job;
    s.post = m_post;
    s.sel = m_sel;
    s.activeTool = m_activeTool;
    QJsonObject o = m_job.toJson();
    o["post"] = m_post.toJson();
    o["featOpt"] = m_featOpt.toJson();
    o["featuresFound"] = m_featuresFound;
    o["sourceRev"] = m_sourceRev;
    s.featOpt = m_featOpt;
    s.featuresFound = m_featuresFound;
    if (m_base.source && m_base.source->rev == m_sourceRev) s.source = m_base.source;
    else {
        auto src = std::make_shared<UndoState::Source>();
        src->mesh = m_mesh;
        src->drawing = m_drawing;
        src->modelName = m_modelName;
        src->drawingName = m_drawingName;
        if (cadSource) std::tie(src->cadData, src->cadSuffix) = cadSource();
        src->rev = m_sourceRev;
        s.source = std::move(src);
    }
    s.key = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return s;
}

void LatheWorkspace::settleUndo() {
    if (m_undoTimer) m_undoTimer->stop();
    if (m_undoing) return;
    UndoState now = undoState();
    if (now.key == m_base.key) {
        m_base = std::move(now);  // yalnız hesaplandı
        return;
    }
    if (m_base.source && m_base.source->mesh.empty() && m_base.source->drawing.empty() && m_base.job.ops.empty()) {
        m_base = std::move(now);  // boş sayfaya açılan ilk parça: başlangıç
        return;
    }
    const Job &a = m_base.job, &b = now.job;
    auto opsJson = [](const Job &j) { return j.toJson().value("ops"); };
    QString label;
    if (m_base.source->rev != now.source->rev) label = QStringLiteral("\"%1\" açıldı").arg(b.source == 1 ? m_drawingName : m_modelName);
    else if (b.ops.size() > a.ops.size()) {
        label = QStringLiteral("işlem eklendi");
        if (m_sel >= 0 && m_sel < int(b.ops.size())) label = QStringLiteral("\"%1\" eklendi").arg(b.ops[size_t(m_sel)].title());
    } else if (b.ops.size() < a.ops.size()) {
        label = QStringLiteral("işlem silindi");
        for (size_t i = 0; i < a.ops.size(); ++i)
            if (i >= b.ops.size() || a.ops[i].kind != b.ops[i].kind || a.ops[i].title() != b.ops[i].title()) {
                label = QStringLiteral("\"%1\" silindi").arg(a.ops[i].title());
                break;
            }
    } else if (opsJson(a) != opsJson(b)) label = QStringLiteral("işlem ayarı");
    else if (a.toJson().value("tools") != b.toJson().value("tools")) label = QStringLiteral("takım");
    else if (a.stock.toJson() != b.stock.toJson()) label = QStringLiteral("kütük ayarı");
    else if (m_base.post.toJson() != m_post.toJson()) label = QStringLiteral("tezgah ayarı");
    else if (m_base.featuresFound != now.featuresFound || m_base.featOpt.toJson() != now.featOpt.toJson()) label = QStringLiteral("unsur bulma");
    else if (a.material != b.material) label = QStringLiteral("malzeme");
    else label = QStringLiteral("parça ayarı");
    const qint64 t = QDateTime::currentMSecsSinceEpoch();
    const bool merge = label == QStringLiteral("kütük ayarı") && !m_undo.empty() && m_undo.back().label == label && t - m_undoAt < 1500;
    m_undoAt = t;
    if (!merge) {
        m_base.label = label;
        m_undo.push_back(std::move(m_base));
        if (m_undo.size() > 60) m_undo.erase(m_undo.begin());
        // Büyük modeller art arda açılırsa en eski adımlar düşer
        size_t sum = 0;
        const UndoState::Source *last = nullptr;
        for (size_t i = m_undo.size(); i-- > 0;) {
            if (m_undo[i].source.get() != last) sum += (last = m_undo[i].source.get())->mesh.triangles.size() * sizeof(Triangle);
            if (sum > size_t(900) << 20 && m_undo.size() - i > 2) {
                m_undo.erase(m_undo.begin(), m_undo.begin() + std::ptrdiff_t(i) + 1);
                break;
            }
        }
    }
    m_redo.clear();
    m_base = std::move(now);
    emit undoChanged();
}

// NC Kontrol: yazılan / elle değiştirilen / eski torna programı
NcCheckSetup LatheWorkspace::ncCheckSetup() const {
    NcCheckSetup s;
    s.dialect = nc::Dialect::Lathe;
    s.control = QStringLiteral("Fanuc 0i-TF Plus");
    s.options.maxRpm = m_post.maxRpm;
    s.options.toolChangeSec = 3;
    s.baseName = QFileInfo(m_job.source == 0 ? m_modelName : m_drawingName).completeBaseName();
    bool ready = !m_job.ops.empty();
    for (const Operation &o : m_job.ops) ready = ready && !o.dirty;
    if (ready) s.code = postFanuc(m_job, m_post, nullptr);
    if (!m_job.ops.empty())
        for (const Tool &t : m_job.tools) s.options.knownTools.push_back(t.station);
    const auto job = std::make_shared<Job>(m_job);
    job->ops.clear();
    const double dz = datumZ(m_job);
    s.origin = QVector3D(float(dz), 0, 0);
    const auto half = [](Viewer *v) { v->setSection(2, 0.02, true); };  // ön yarı kesik: iç işlemler de görünür
    s.scene = [job, half](Viewer *v) {
        v->setLatheMode(true);
        Mesh m;
        if (job->profile.valid()) appendColored(m, revolveRegion(partRegion(job->profile)), QVector3D(0.62f, 0.67f, 0.71f));
        v->setMesh(m);
        half(v);
    };
    s.material = [job, dz](const nc::Program &p, const std::function<bool(double)> &progress) {
        NcMaterialResult r;
        Job j = *job;
        QStringList skipped;
        bool live = false, later = false;
        for (const nc::ToolUse &u : p.tools) {
            if (u.lastStep <= u.firstStep) continue;
            if (!j.tool(u.number)) {
                const QString n = QStringLiteral("T%1").arg(u.number);
                if (!skipped.contains(n)) skipped << n;
                continue;
            }
            Operation o;
            o.p.station = u.number;
            o.name = QStringLiteral("T%1 (satır %2)").arg(u.number).arg(u.line + 1);
            for (size_t i = u.firstStep; i < u.lastStep; ++i) {
                const nc::Step &st = p.steps[i];
                if (st.live) { live = true; continue; }
                if (st.loop > 0) { later = true; continue; }  // seri işlemede ilk parça
                const lathe::Move a{lathe::Move::Rapid, double(st.from.x()) + dz, double(st.from.z())}, b{st.type == nc::Step::Rapid ? lathe::Move::Rapid : st.type == nc::Step::Thread ? lathe::Move::Thread : lathe::Move::Feed, double(st.to.x()) + dz, double(st.to.z())};
                if (st.type == nc::Step::Thread) o.kind = OpKind::ThreadOD;
                if (o.moves.empty() || std::hypot(o.moves.back().z - a.z, o.moves.back().r - a.r) > 1e-3) o.moves.push_back(a);
                o.moves.push_back(b);
            }
            if (!o.moves.empty()) j.ops.push_back(std::move(o));
        }
        if (j.ops.empty()) {
            r.error = QStringLiteral("Programdaki takımlar bu işin taretinde yok (%1).").arg(skipped.join(QStringLiteral(", ")));
            return r;
        }
        SimResult sim;
        const auto cache = makeSimCache();
        for (int i = 0; i < int(j.ops.size()); ++i) {
            if (!progress(double(i) / double(j.ops.size()))) return r;
            sim = simulate(j, i, -1, cache.get());
        }
        r.ok = true;
        appendColored(r.mesh, revolveRegion(sim.remaining), QVector3D(0.86f, 0.66f, 0.36f));
        r.messages = sim.warnings;
        if (live) r.messages << QStringLiteral("Bilgi: tahrikli takım (C ekseni) hareketleri talaş kaldırmada yok, yalnız yolu çizilir");
        if (later) r.messages << QStringLiteral("Bilgi: seri işlemede yalnız ilk parça hesaplandı");
        if (!skipped.isEmpty()) r.messages << QStringLiteral("%1 bu işin takımlarında olmadığı için hesaba katılmadı").arg(skipped.join(QStringLiteral(", ")));
        return r;
    };
    return s;
}

NcCheckDialog *LatheWorkspace::openNcCheck(const QString &file) {
    NcCheckSetup s = ncCheckSetup();
    auto *d = new NcCheckDialog(std::move(s), this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    if (!file.isEmpty()) d->openFile(file);
    d->show();
    return d;
}

void LatheWorkspace::selectOp(int i) {
    m_sel = i;
    refreshOps();
}

void LatheWorkspace::deleteSelected() {
    const int sel = m_sel;
    m_opsTree->setCurrentItem(nullptr);  // takım düğümü değil, işlem silinsin
    m_sel = sel;
    deleteOp();
}

void LatheWorkspace::clearUndo() {
    if (m_undoTimer) m_undoTimer->stop();
    m_undo.clear();
    m_redo.clear();
    m_base = undoState();
    emit undoChanged();
}

void LatheWorkspace::applyUndo(const UndoState &s) {
    m_undoing = true;
    closeSim();
    const bool source = s.source && s.source->rev != m_sourceRev;
    const bool feats = m_featuresFound != s.featuresFound || m_featOpt.toJson() != s.featOpt.toJson();
    const bool setup = source || feats || m_job.toJson().value("setup") != s.job.toJson().value("setup") || m_job.source != s.job.source;
    if (source) {
        m_mesh = s.source->mesh;
        m_drawing = s.source->drawing;
        m_modelName = s.source->modelName;
        m_drawingName = s.source->drawingName;
        m_sourceRev = s.source->rev;
        if (setCadSource) setCadSource(s.source->cadData, s.source->cadSuffix);
    }
    m_featOpt = s.featOpt;
    m_featuresFound = s.featuresFound;
    if (!m_featuresFound) {
        m_features.clear();
        m_selFeature = -1;
        m_view->setHighlight({});
        refreshFeatures();
    }
    m_job = s.job;
    m_post = s.post;
    m_sel = s.sel;
    m_activeTool = s.activeTool;
    syncStockToUi();
    if (setup) {
        reextract();           // 3B parça ve unsurlar o konuma göre; işlemlerin kayıtlı yolları aşağıda geri gelir
        m_job = s.job;
        m_sel = s.sel;
    }
    m_view->setJob(&m_job);
    refreshTools();
    opsChanged();
    refreshInfo();
    m_view->fit();
    viewsChanged(true);
    if (!m_nc->toPlainText().isEmpty()) {  // ekrandaki kod işe uysun
        bool ready = !m_job.ops.empty();
        for (const Operation &op : m_job.ops) ready = ready && !op.dirty;
        if (ready) generateNc();
        else {
            m_nc->clear();
            m_ncPanel->setMarks({});
            m_ncInfo->clear();
        }
    }
    m_undoing = false;
    m_base = undoState();
}

void LatheWorkspace::undo() {
    settleUndo();
    if (m_undo.empty()) {
        emit message(QStringLiteral("Geri alınacak bir şey yok."));
        return;
    }
    UndoState s = std::move(m_undo.back()), cur = undoState();
    m_undo.pop_back();
    cur.label = s.label;
    m_redo.push_back(std::move(cur));
    applyUndo(s);
    emit undoChanged();
    emit message(QStringLiteral("Geri alındı: %1  (Ctrl+Y ile yinele)").arg(s.label));
}

void LatheWorkspace::redo() {
    settleUndo();
    if (m_redo.empty()) {
        emit message(QStringLiteral("Yinelenecek bir şey yok."));
        return;
    }
    UndoState s = std::move(m_redo.back()), cur = undoState();
    m_redo.pop_back();
    cur.label = s.label;
    m_undo.push_back(std::move(cur));
    applyUndo(s);
    emit undoChanged();
    emit message(QStringLiteral("Yinelendi: %1").arg(s.label));
}

void LatheWorkspace::newProject() {
    closeSim();
    m_job = Job();
    m_mesh = Mesh();
    m_sourceRev = ++g_sourceRev;
    m_meshXf = Mesh();
    m_partWorld = Mesh();
    m_drawing = Drawing2D();
    m_modelName.clear();
    m_drawingName.clear();
    m_features.clear();
    m_featuresFound = false;
    m_selFeature = -1;
    m_sel = -1;
    m_view->setHighlight({});
    m_nc->clear();
    m_ncPanel->setMarks({});
    m_ncInfo->clear();
    syncStockToUi();
    refreshTools();
    refreshOps();
    refreshInfo();
    refreshFeatures();
    if (m_featInfo) m_featInfo->setText(QStringLiteral("Şeritten veya buradan Unsur Bul ile parçanın işlenebilecek yerlerini bulun."));
    if (m_setupModel) m_setupModel->clear();
    m_3dMeshDirty = true;
    m_3dFitted = false;
    showTab(PanelSetup);
    set3D(false);
    m_view->fit();
    viewsChanged(true);
}

void LatheWorkspace::simTo(double frac) { m_simSlider->setValue(int(frac * m_simSlider->maximum())); }

void LatheWorkspace::demo(double frac) {
    // FURCAM_LATHE_SPECIAL=1 tırtıl | 2 poligon | 3 kama kanalı
    if (const int k = qEnvironmentVariableIntValue("FURCAM_LATHE_SPECIAL"); k > 0) { specialDemo(k, frac); return; }
    m_job.tools = standardTools();  // tanıtım işi hazır takımlarla
    refreshTools();
    // FURCAM_LATHE_CMILL=<step>: C ekseni freze örneği (STEP'ten unsur bul, alın/yan freze)
    const QString cmillStep = qEnvironmentVariable("FURCAM_LATHE_CMILL");
    if (!cmillStep.isEmpty()) {
        QString err;
        Mesh mesh;
        if (!QFileInfo::exists(cmillStep)) cadimport::makeCAxisTestPart(cmillStep, &err);
        if (cadimport::load(cmillStep, mesh, 0.01, &err)) {
            mesh.name = QFileInfo(cmillStep).fileName();
            m_job.setup = ProfileSetup();
            useModel(mesh);
            m_job.stock.diameter = 52; m_job.stock.length = 100; m_job.stock.faceAllow = 1; m_job.stock.grip = 15;
            syncStockToUi();
            // 11. istasyona eksenel Ø8, 10. istasyona radyal Ø6 parmak freze (12 radyal matkap kalır)
            for (const Tool &c : standardCatalog()) {
                if (!c.endMill) continue;
                const int st = c.kind == ToolKind::LiveAxial && std::abs(c.dia - 8) < 1e-6 ? 11 : c.kind == ToolKind::LiveRadial && std::abs(c.dia - 6) < 1e-6 ? 10 : 0;
                if (!st) continue;
                for (Tool &t : m_job.tools)
                    if (t.station == st) { const int keep = t.station; t = c; t.station = keep; }
            }
            m_job.ops.clear();
            findFeatures(false);
            for (OpKind k : {OpKind::Face, OpKind::RoughOD, OpKind::FinishOD}) m_job.ops.push_back(makeOperation(k, m_job));
            for (const LatheFeature &f : m_features) {
                OpKind k = f.type == LatheFeature::FaceMill ? OpKind::CMillFace : f.type == LatheFeature::SideMill ? OpKind::CMillSide
                          : f.type == LatheFeature::RadialHoles ? OpKind::CDrillRadial : OpKind::Count;
                if (k == OpKind::Count) continue;
                Operation op = makeOperation(k, m_job);
                if (k != OpKind::CDrillRadial) op.p.station = k == OpKind::CMillFace ? 11 : 10;
                applyFeature(op, f, m_job);
                m_job.ops.push_back(op);
            }
            computeAll();
            generateNc();
            const int fi = qEnvironmentVariableIntValue("FURCAM_LATHE_FEATURES");
            showTab(qEnvironmentVariableIsSet("FURCAM_LATHE_FEATURES") ? PanelFeatures : PanelOps);
            if (qEnvironmentVariableIsSet("FURCAM_LATHE_FEATURES")) selectFeature(fi);
            if (frac >= 0) {
                startSimulation();
                m_simSlider->setValue(int(frac * m_simSlider->maximum()));
            }
            return;
        }
    }
    // FURCAM_LATHE_AUTO=<step | 1>: takımsız boş program, unsurlardan otomatik programlama
    if (const QString file = qEnvironmentVariable("FURCAM_LATHE_AUTO"); !file.isEmpty()) {
        m_job.tools.clear();
        m_job.ops.clear();
        if (file != QLatin1String("1")) {
            QString err;
            Mesh mesh;
            if (!QFileInfo::exists(file)) cadimport::makeCAxisTestPart(file, &err);
            if (cadimport::load(file, mesh, 0.01, &err)) {
                mesh.name = QFileInfo(file).fileName();
                m_job.setup = ProfileSetup();
                useModel(mesh);
            }
        } else loadTestPart();
        m_job.stock.diameter = 55; m_job.stock.length = 130; m_job.stock.faceAllow = 1; m_job.stock.grip = 30; m_job.stock.boreDia = 0;
        syncStockToUi();
        findFeatures(false);
        if (qEnvironmentVariableIsSet("FURCAM_LATHE_DLG")) return;  // pencere boş programda açılır
        autoProgram(false);
        generateNc();
        showTab(PanelOps);
        if (frac >= 0) {
            startSimulation();
            m_simSlider->setValue(int(frac * m_simSlider->maximum()));
        }
        return;
    }
    // FURCAM_LATHE_ZRANGE=<baş>:<bitiş>[:<kaba|finish|sivri>]: 100 mm mil, yalnız seçilen Z aralığı
    const QStringList zr = qEnvironmentVariable("FURCAM_LATHE_ZRANGE").split(':');
    if (zr.size() >= 2) {
        Mesh mesh = revolve(Poly{{0, 18}, {-2, 20}, {-100, 20}}, Poly{}, 96);
        mesh.name = QStringLiteral("mil-100.step");
        m_job.setup = ProfileSetup();
        m_job.setup.axis = 2;
        useModel(mesh);
        m_job.stock.diameter = 50; m_job.stock.length = 140; m_job.stock.faceAllow = 1; m_job.stock.grip = 30; m_job.stock.boreDia = 0;
        syncStockToUi();
        m_job.ops.clear();
        const bool sharp = zr.value(2) == QLatin1String("sivri");
        if (sharp)
            for (Tool &t : m_job.tools)
                if (t.station == makeOperation(OpKind::RoughOD, m_job).p.station) { t.applyIsoInsert(QStringLiteral("VNMG 160404")); t.kappa = 93; t.name = QStringLiteral("Dış VNMG"); }
        for (OpKind k : {OpKind::Face, OpKind::RoughOD, OpKind::FinishOD}) {
            Operation op = makeOperation(k, m_job);
            if (k != OpKind::Face) { op.p.zRange = true; op.p.zrFrom = zr[0].toDouble(); op.p.zrTo = zr[1].toDouble(); }
            if (sharp) op.p.station = makeOperation(OpKind::RoughOD, m_job).p.station;
            m_job.ops.push_back(op);
        }
        computeAll();
        generateNc();
        showTab(PanelOps);
        if (frac >= 0) {
            startSimulation();
            m_simSlider->setValue(int(frac * m_simSlider->maximum()));
        } else
            m_sel = 1, refreshOps();
        return;
    }
    // FURCAM_LATHE_FLANS=1: flanş, alında 5 mm derin yuva; iç kaba alından (+X) ile yuva tabanı
    if (qEnvironmentVariableIntValue("FURCAM_LATHE_FLANS") == 1) {
        Mesh mesh = revolve(Poly{{0, 60}, {-15, 60}}, Poly{{0, 35}, {-5, 35}, {-5, 25}, {-15, 25}}, 96);
        mesh.name = QStringLiteral("flans.step");
        m_job.setup = ProfileSetup();
        m_job.setup.axis = 2;
        useModel(mesh);
        m_job.stock.diameter = 122; m_job.stock.length = 30; m_job.stock.faceAllow = 4; m_job.stock.grip = 8; m_job.stock.boreDia = 46;
        syncStockToUi();
        m_job.ops.clear();
        for (OpKind k : {OpKind::RoughID, OpKind::FinishID}) {
            Operation op = makeOperation(k, m_job);
            if (k == OpKind::RoughID) op.p.cutDir = 2;
            m_job.ops.push_back(op);
        }
        computeAll();
        generateNc();
        showTab(PanelOps);
        if (frac >= 0) {
            startSimulation();
            m_simSlider->setValue(int(frac * m_simSlider->maximum()));
        }
        return;
    }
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
        // FURCAM_LATHE_PULL=<kare 0-25>: çubuk çekme açık, simülasyon çekmenin o karesinde
        if (k == OpKind::Part && qEnvironmentVariableIsSet("FURCAM_LATHE_PULL")) op.p.barPull = true;
        m_job.ops.push_back(op);
    }
    computeAll();
    generateNc();
    showTab(PanelOps);
    if (frac >= 0) {
        startSimulation();
        if (m_pullAt > 0) showBarPull(qEnvironmentVariableIntValue("FURCAM_LATHE_PULL"));
        else m_simSlider->setValue(int(frac * m_simSlider->maximum()));
        // Ekran görüntüsü: FURCAM_STAGE=0-2 tezgah görünümü, FURCAM_PRESS=tuş,tuş kumandaya basar
        if (m_stage && qEnvironmentVariableIsSet("FURCAM_STAGE")) setStageView(qEnvironmentVariableIntValue("FURCAM_STAGE"));
        if (m_stage)
            for (const QString &c : qEnvironmentVariable("FURCAM_PRESS").split(QLatin1Char(','), Qt::SkipEmptyParts)) m_stage->control().press(c);
    }
}

void LatheWorkspace::showMachine(bool on) {
    if (m_simMachineBtn && m_simMachineBtn->isChecked() != on) m_simMachineBtn->click();
}

double LatheWorkspace::showBarPull(int frame) {
    if (m_pullAt <= 0) return 0;
    m_simSlider->setValue(frame >= kPullSteps ? m_pullAt : m_pullAt - 1);
    m_pullStep = frame >= kPullSteps ? 0 : std::max(0, frame);
    simSeek(m_simSlider->value());
    return m_simShift;
}

// ---------------- 3D görünüm ----------------

bool LatheWorkspace::is3D() const { return m_viewStack && m_viewStack->currentIndex() == 1; }

void LatheWorkspace::set3D(bool on) {
    m_viewStack->setCurrentIndex(on ? 1 : 0);
    m_b3d->setChecked(on);
    m_b2d->setChecked(!on);
    m_view3dBar->setVisible(on);
    if (on) {
        rebuild3DMesh();
        rebuild3DOverlay();
        if (!m_3dFitted) {
            m_view3d->setView(Viewer::View::Iso);
            m_3dFitted = true;
        }
    } else if (m_pickFace) {
        m_pickFace = false;
        m_view3d->setHint(QString());
    }
}

void LatheWorkspace::viewsChanged(bool meshToo) {
    updateCard();
    if (m_view) m_view->update();
    if (meshToo) m_3dMeshDirty = true;
    if (!is3D()) return;
    if (m_3dMeshDirty) rebuild3DMesh();
    rebuild3DOverlay();
    updateMachine3D();
}

bool LatheWorkspace::machineView() const {
    return m_simOn && m_view3d && is3D() && m_simMachineBtn && m_simMachineBtn->isChecked();
}

void LatheWorkspace::updateMachine3D() {
    if (!m_view3d) return;
    if (!machineView()) {
        m_machineHits.clear();
        if (m_machineShown) {
            if (m_stage) m_stage->detach();
            m_stageModes->hide();
            m_view3d->setParts({});
            m_machineShown = false;
            m_machine3d.reset();
            m_3dMeshDirty = true;
            rebuild3DMesh();
            m_view3d->fitAll();
        }
        return;
    }
    const int st = m_simTool ? m_simTool->station : -1;
    if (!m_machineShown) {
        m_machine3d = std::make_shared<LatheMachineHolder>();
        m_machine3d->m = machine::buildLathe(m_job.stock, m_job.tools, st);
        buildStage();
        if (m_stage->ok()) m_stage->attach(m_machine3d->m.parts);
        else m_view3d->setParts(m_machine3d->m.parts);
        {
            const float x0 = float(m_job.stock.faceAllow - m_job.stock.length - 169);
            Viewer::Real R;
            R.kind = 2, R.stockR = float(m_job.stock.diameter / 2);
            R.envMin = QVector3D(x0, -640, -520), R.envMax = QVector3D(x0 + 1700, 728, 760);
            m_view3d->setReal(R);
        }
        m_view3d->setPartLiquid(machine::LatheMachine::Coolant, true);
        if (m_simTool) m_view3d->setPartMesh(machine::LatheMachine::Coolant, machine::latheCoolant(*m_simTool));
        m_view3d->setFitBox(m_machine3d->m.fit);
        if (const float zr = float(qEnvironmentVariableIntValue("FURCAM_SIMZOOM")); zr > 0) {
            Bounds b;
            b.expand(QVector3D(-zr - 25, -zr, -zr * 0.8f));
            b.expand(QVector3D(zr - 25, zr, zr * 0.8f));
            m_view3d->setFitBox(b);
        }
        m_view3d->fitAll();
        m_machineShown = true;
        m_machineStation = st;
        if (m_stage->attached()) {
            m_stageModes->show();
            setStageView(m_stageView);
        }
    } else if (st != m_machineStation) {
        Mesh tu, lc;
        machine::latheTurretMeshes(m_job.tools, st, tu, lc);
        m_view3d->setPartMesh(machine::LatheMachine::Turret, tu);
        m_view3d->setPartMesh(machine::LatheMachine::LiveCutter, lc);
        m_view3d->setPartMesh(machine::LatheMachine::Coolant, m_simTool ? machine::latheCoolant(*m_simTool) : Mesh());
        m_machineStation = st;
    }
    placeStage(m_simZ, m_simR);
    syncStage(false);
    m_view3d->setPartVisible(machine::LatheMachine::Turret, m_simTool != nullptr);
    m_view3d->setPartVisible(machine::LatheMachine::LiveCutter, m_simTool && m_simTool->isLive());
    {  // soğutma: işlemde açıksa ve takım keserken akar
        bool flow = false;
        if (m_simTool && m_simOp >= 0 && m_simOp < int(m_job.ops.size())) {
            const Operation &op = m_job.ops[size_t(m_simOp)];
            flow = op.p.coolant && m_simMove >= 0 && m_simMove < int(op.moves.size()) && op.moves[size_t(m_simMove)].type != Move::Rapid;
        }
        m_view3d->setPartVisible(machine::LatheMachine::Coolant, flow);
    }
    m_machineHits = m_simTool ? machine::latheHits(m_machine3d->m, *m_simTool, m_simZ, m_simR) : QStringList();
}

// Aynanın açısı. C ekseni: parça (ayna) C açısına döner, takım hep taret yönünde (45°, eğik yatak)
double LatheWorkspace::chuckDeg() const {
    if (m_simShift != 0 && m_pullStep > 0) return 0;  // çubuk çekilirken ayna durur
    const bool cOp = m_simOp >= 0 && m_simOp < int(m_job.ops.size()) && cAxisOp(m_job.ops[size_t(m_simOp)].kind);
    return cOp ? m_simC - 45.0 : m_chuckSpin;
}

void LatheWorkspace::rebuild3DMesh() {
    if (!m_view3d) return;
    Mesh scene;
    const QVector3D partCol(0.76f, 0.79f, 0.83f), stockCol(0.82f, 0.84f, 0.88f), chuckCol(0.52f, 0.55f, 0.60f);
    if (m_simOn) {
        // çapta en çok 0,01 mm sapan silindir
        const int seg = std::clamp(int(std::ceil(3.14159265 / std::acos(1.0 - 0.01 / std::max(1.0, m_job.stock.diameter / 2)))), 64, 256);
        Mesh body = m_milled.empty() ? revolveRegion(m_simRaw, seg) : m_milled.mesh(m_simRaw);
        if (m_simShift != 0) {
            const float back = float(m_job.stock.faceAllow - m_job.stock.length + 1e-3);
            for (Triangle &t : body.triangles)
                for (QVector3D &v : t.v) if (v.x() > back) v.setX(v.x() + float(m_simShift));
        }
        // tezgah görünümünde frezelenen yerler aynayla birlikte döner
        if (machineView() && !m_milled.empty()) {
            QMatrix4x4 rot;
            rot.rotate(float(chuckDeg()), 1, 0, 0);
            body.transform(rot);
        }
        appendColored(scene, body, stockCol);
    }
    else if (!m_partWorld.empty()) appendColored(scene, m_partWorld, partCol);
    if (!machineView()) appendColored(scene, chuckMesh(m_job.stock), chuckCol);
    scene.name = m_modelName;
    {  // kütüğün dış çapında kalan yüzey ham renkte
        Viewer::Real R = m_view3d->real();
        R.stockR = float(m_job.stock.diameter / 2);
        m_view3d->setReal(R);
    }
    m_view3d->setMesh(scene, !m_simOn || m_milled.empty());  // frezelenmiş simülasyon gövdesi ızgaradır, kenarları çizilmez
    m_view3d->setOrigin(latheToWorld(datumZ(m_job), 0, 0));
    if (!machineView()) {
        // sığdır: kütük ve aynanın önü (ayna gövdesi görünür kalır ama ölçeği belirlemez)
        Bounds fb;
        const double R = m_job.stock.diameter / 2 + 4;
        fb.expand(latheToWorld(m_job.stock.faceAllow + 6, R, R));
        fb.expand(latheToWorld(m_job.stock.faceAllow - m_job.stock.length - 10, -R, -R));
        m_view3d->setFitBox(fb);
    }
    m_3dMeshDirty = false;
}

void LatheWorkspace::rebuild3DOverlay() {
    if (!m_view3d) return;
    std::vector<Viewer::Segment> segs;
    auto add = [&](const QVector3D &a, const QVector3D &b, const QVector3D &c) { segs.push_back({a, b, c}); };
    // kütük tel kafes (simülasyonda kalan malzeme gölgeli)
    if (!m_simOn)
        for (const auto &w : stockWire(m_job.stock)) add(w.first, w.second, QVector3D(0.85f, 0.52f, 0.1f));
    // takım yolları: X yukarı düzleminde (C ekseni işlemlerinde C açısında)
    // tezgah görünümünde parça C açısına göre döner, takım 45° (eğik yatak) yönünde durur
    const double rotOff = machineView() ? 45.0 - m_simC : 0.0;
    auto P = [rotOff, this](const Move &m) {
        const double c = (m.c + rotOff) * 3.14159265358979 / 180.0;
        return latheToWorld(m.z + m_simShift, m.r * std::cos(c), m.r * std::sin(c));
    };
    const int limOp = m_simOn ? m_simOp : -1, limMove = m_simOn ? m_simMove : -1;
    for (int oi = 0; oi < int(m_job.ops.size()); ++oi) {
        if (limOp >= 0 && (oi > limOp || (m_simPathBtn && !m_simPathBtn->isChecked()))) break;
        const Operation &op = m_job.ops[size_t(oi)];
        const bool sel = m_sel < 0 || oi == m_sel;
        const int nm = (limOp == oi && limMove >= 0) ? std::min<int>(int(op.moves.size()), limMove + 1) : int(op.moves.size());
        for (int i = 1; i < nm; ++i) {
            const Move &a = op.moves[size_t(i - 1)], &b = op.moves[size_t(i)];
            QVector3D col = b.type == Move::Rapid ? QVector3D(0.9f, 0.2f, 0.2f) : b.type == Move::Thread ? QVector3D(0.65f, 0.2f, 0.75f) : QVector3D(0.1f, 0.3f, 0.85f);
            if (!sel) col = QVector3D(0.68f, 0.70f, 0.74f);
            if (b.type == Move::Rapid) {
                // kesikli
                const QVector3D pa = P(a), pb = P(b);
                const float L = (pb - pa).length();
                const int n = std::max(1, int(L / 3.0f));
                for (int k = 0; k < n; k += 2) add(pa + (pb - pa) * (float(k) / n), pa + (pb - pa) * (float(std::min(k + 1, n)) / n), col);
            } else
                add(P(a), P(b), col);
        }
    }
    // seçili unsur
    if (m_selFeature >= 0 && m_selFeature < int(m_features.size())) {
        const LatheFeature &f = m_features[size_t(m_selFeature)];
        const QVector3D hc(0.95f, 0.1f, 0.65f);
        for (size_t i = 1; f.isMill() && i < f.lines.size(); i += 2) add(f.lines[i - 1], f.lines[i], hc);
        for (size_t i = 1; !f.isMill() && i < f.path.size(); ++i)
            for (int k = 0; k < 16; ++k) {
                const double t = 3.14159265358979 / 8 * k;
                add(latheToWorld(f.path[i - 1].x(), f.path[i - 1].y() * std::cos(t), f.path[i - 1].y() * std::sin(t)),
                    latheToWorld(f.path[i].x(), f.path[i].y() * std::cos(t), f.path[i].y() * std::sin(t)), hc);
            }
        // dönen unsurlar: uçlarda daireler
        for (const QPointF &q : {f.path.empty() ? QPointF() : f.path.front(), f.path.empty() ? QPointF() : f.path.back()}) {
            if (f.isMill() || f.path.empty() || q.y() < 0.2) continue;
            for (int k = 0; k < 48; ++k) {
                const double t0 = 2 * 3.14159265358979 * k / 48, t1 = 2 * 3.14159265358979 * (k + 1) / 48;
                add(latheToWorld(q.x(), q.y() * std::cos(t0), q.y() * std::sin(t0)), latheToWorld(q.x(), q.y() * std::cos(t1), q.y() * std::sin(t1)), hc);
            }
        }
        for (const QVector3D &m : f.marks) {
            if (f.isMill()) break;
            const float r = float(std::max(1.5, f.dia * 0.8));
            add(m - QVector3D(r, 0, 0), m + QVector3D(r, 0, 0), hc);
            add(m - QVector3D(0, r, 0), m + QVector3D(0, r, 0), hc);
            add(m - QVector3D(0, 0, r), m + QVector3D(0, 0, r), hc);
        }
    }
    // simülasyonda takım: uç şekli X yukarı düzleminde
    if (machineView()) {
        // takım katı model olarak taretle çizilir
    } else if (m_simOn && m_simTool && (m_simTool->kind == ToolKind::LiveAxial || m_simTool->kind == ToolKind::LiveRadial)) {
        // tahrikli takım: kesici silindir (altın) + tutucu (gri), takım ekseni boyunca
        const double c = m_simC * 3.14159265358979 / 180.0;
        const QVector3D radial = (latheToWorld(0, std::cos(c), std::sin(c)) - latheToWorld(0, 0, 0)).normalized();
        const QVector3D tip = latheToWorld(m_simZ, m_simR * std::cos(c), m_simR * std::sin(c));
        const bool axial = m_simTool->kind == ToolKind::LiveAxial;
        const QVector3D ax = axial ? (latheToWorld(1, 0, 0) - latheToWorld(0, 0, 0)).normalized() : radial;
        QVector3D e1 = axial ? radial : (latheToWorld(1, 0, 0) - latheToWorld(0, 0, 0)).normalized();
        const QVector3D e2 = QVector3D::crossProduct(ax, e1).normalized();
        auto cyl = [&](float h0, float h1, float rad, const QVector3D &col) {
            const int n = 32;
            for (int k = 0; k < n; ++k) {
                const double t0 = 2 * 3.14159265358979 * k / n, t1 = 2 * 3.14159265358979 * (k + 1) / n;
                const QVector3D a = e1 * float(rad * std::cos(t0)) + e2 * float(rad * std::sin(t0));
                const QVector3D b = e1 * float(rad * std::cos(t1)) + e2 * float(rad * std::sin(t1));
                add(tip + ax * h0 + a, tip + ax * h0 + b, col);
                add(tip + ax * h1 + a, tip + ax * h1 + b, col);
                if (k % 4 == 0) add(tip + ax * h0 + a, tip + ax * h1 + a, col);
            }
        };
        const float rt = float(std::max(0.5, m_simTool->dia / 2));
        const float fl = float(m_simTool->endMill ? std::max(2.0, m_simTool->fluteLen) : std::max(5.0, m_simTool->dia * 4));
        cyl(0, fl, rt, QVector3D(0.85f, 0.6f, 0.05f));
        cyl(fl, fl + 25, std::max(rt * 1.6f, rt + 3), QVector3D(0.45f, 0.48f, 0.55f));
    } else if (m_simOn && m_simTool) {
        const Poly sh = m_simTool->shape2D();
        const double c = m_simC * 3.14159265358979 / 180.0;
        auto T = [&](const QPointF &q) { return latheToWorld(q.x() + m_simZ, (q.y() + m_simR) * std::cos(c), (q.y() + m_simR) * std::sin(c)); };
        const QVector3D tc(0.85f, 0.6f, 0.05f);
        for (size_t i = 0; i < sh.size(); ++i) add(T(sh[i]), T(sh[(i + 1) % sh.size()]), tc);
        const QVector3D hc3(0.45f, 0.48f, 0.55f);
        for (const Poly &hp : m_simTool->holder2D())
            for (size_t i = 0; i < hp.size(); ++i) add(T(hp[i]), T(hp[(i + 1) % hp.size()]), hc3);
    }
    m_view3d->setOverlay(std::move(segs));
}

// ---------------- Ayar paneli ----------------

QWidget *LatheWorkspace::buildSetupPanel() {
    auto *box = new QWidget;
    auto *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    // Ortam / Tezgah tipi / Malzeme
    auto *top = new QGroupBox;
    auto *tf = new QFormLayout(top);
    tf->setLabelAlignment(Qt::AlignRight);
    tf->addRow(QStringLiteral("Ortam"), new QLabel(QStringLiteral("Tornalama")));
    auto *mt = new QLabel(QStringLiteral("Standart Torna"));
    mt->setToolTip(QStringLiteral("SMEC SL2500BM, Fanuc 0i-TF Plus, C ekseni ve tahrikli takım, tek taret (B ekseni yok)"));
    tf->addRow(QStringLiteral("Tezgah Tipi"), mt);
    m_material = new QComboBox;
    m_material->addItems(latheMaterials());
    m_material->setToolTip(QStringLiteral("Yeni işlemlerde kesme hızı malzemeye göre ayarlanır; NC başlığına yazılır"));
    connect(m_material, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int i) {
        if (m_block) return;
        m_job.material = i;
        emit message(QStringLiteral("Malzeme: %1 (yeni işlemlerde kesme hızı ×%2)").arg(latheMaterials().value(i)).arg(materialVcFactor(i), 0, 'f', 2));
        emit changed();
    });
    m_material->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_material->setMinimumContentsLength(10);
    tf->addRow(QStringLiteral("Malzeme"), m_material);
    v->addWidget(top);

    // Ayar başlığı
    auto *band = new QLabel(QStringLiteral("  Ayar"));
    band->setStyleSheet(QStringLiteral("background: palette(window); font-family: '%1'; font-weight: bold; font-size: 14px; padding: 4px;").arg(art::condensed()));
    v->addWidget(band);
    auto *partHdr = new QWidget;
    auto *ph = new QHBoxLayout(partHdr);
    ph->setContentsMargins(4, 0, 4, 0);
    auto *pl = new QLabel(QStringLiteral("Parça"));
    pl->setStyleSheet(QStringLiteral("color: palette(link); font-weight: bold;"));
    ph->addWidget(pl);
    m_setupModel = new QLabel;
    m_setupModel->setStyleSheet(QStringLiteral("color: palette(dark);"));
    ph->addWidget(m_setupModel, 1);
    v->addWidget(partHdr);

    // Sıfırlama
    auto *sg = new QGroupBox(QStringLiteral("Sıfırlama"));
    sg->setToolTip(QStringLiteral("NC programında Z0 noktası: parçanın / kütüğün ön (alın) veya arka ucu"));
    auto *sgl = new QGridLayout(sg);
    m_datumStock = new QRadioButton(QStringLiteral("Kütük"));
    m_datumPart = new QRadioButton(QStringLiteral("Parça"));
    m_datumFront = new QRadioButton(QStringLiteral("Ön"));
    m_datumBack = new QRadioButton(QStringLiteral("Arka"));
    auto *g1 = new QButtonGroup(sg), *g2 = new QButtonGroup(sg);
    g1->addButton(m_datumStock);
    g1->addButton(m_datumPart);
    g2->addButton(m_datumFront);
    g2->addButton(m_datumBack);
    sgl->addWidget(m_datumStock, 0, 0);
    sgl->addWidget(m_datumPart, 1, 0);
    sgl->addWidget(m_datumFront, 0, 1);
    sgl->addWidget(m_datumBack, 1, 1);
    auto datumChanged = [this] {
        if (m_block) return;
        m_job.setup.datumRef = m_datumStock->isChecked() ? 1 : 0;
        m_job.setup.datumEnd = m_datumBack->isChecked() ? 1 : 0;
        viewsChanged(true);
        if (!m_nc->toPlainText().isEmpty()) generateNc();
        emit message(QStringLiteral("Z0 noktası: %1 %2 (Z%3 kaydırma)").arg(m_job.setup.datumRef ? QStringLiteral("kütük") : QStringLiteral("parça"),
                                                                            m_job.setup.datumEnd ? QStringLiteral("arka") : QStringLiteral("ön")).arg(datumZ(m_job), 0, 'f', 3));
        emit changed();
    };
    for (QRadioButton *r : {m_datumStock, m_datumPart, m_datumFront, m_datumBack}) connect(r, &QRadioButton::toggled, this, [datumChanged](bool on) { if (on) datumChanged(); });
    v->addWidget(sg);

    // Taşı / Dön
    auto *tg = new QGroupBox(QStringLiteral("Taşı / Döndür"));
    auto *tgl = new QGridLayout(tg);
    m_moveStep = new QDoubleSpinBox;
    m_moveStep->setRange(0.001, 1000);
    m_moveStep->setDecimals(3);
    m_moveStep->setValue(1);
    m_moveStep->setSuffix(QStringLiteral(" mm"));
    m_rotStep = new QDoubleSpinBox;
    m_rotStep->setRange(0.01, 360);
    m_rotStep->setDecimals(2);
    m_rotStep->setValue(90);
    m_rotStep->setSuffix(QStringLiteral(" derece"));
    tgl->addWidget(m_moveStep, 1, 0);
    tgl->addWidget(m_rotStep, 2, 0);
    tgl->setColumnStretch(0, 1);
    auto mkb = [&](const QString &t, const QString &tip, std::function<void()> fn) {
        auto *b = new QPushButton;
        b->setText(t);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        b->setStyleSheet(QStringLiteral("QPushButton { padding: 4px 9px; min-width: 14px; }"));
        connect(b, &QPushButton::clicked, this, fn);
        return b;
    };
    auto *mv = new QHBoxLayout;
    mv->addWidget(mkb(QStringLiteral("Z−"), QStringLiteral("Parçayı kütük içinde aynaya doğru taşı (alın payı artar)"), [this] { movePart(-m_moveStep->value()); }));
    mv->addWidget(mkb(QStringLiteral("Z+"), QStringLiteral("Parçayı kütük içinde alına doğru taşı (alın payı azalır)"), [this] { movePart(m_moveStep->value()); }));
    tgl->addLayout(mv, 1, 1);
    auto *rt = new QHBoxLayout;
    rt->addWidget(mkb(QStringLiteral("X"), QStringLiteral("Parçayı radyal (X) eksen etrafında döndür: iş mili ekseni değişir"), [this] { rotateModel(0, m_rotStep->value()); }));
    rt->addWidget(mkb(QStringLiteral("Z"), QStringLiteral("Parçayı iş mili (Z) ekseni etrafında döndür: C delik açıları değişir"), [this] { rotateModel(1, m_rotStep->value()); }));
    rt->addWidget(mkb(QStringLiteral("Sıfırla"), QStringLiteral("Döndürmeleri kaldır"), [this] {
        m_job.setup.setRotation(QMatrix4x4());
        reextract();
    }));
    tgl->addLayout(rt, 2, 1);
    auto *radial = new QPushButton(QStringLiteral("  Radyal Eksene Paralel Yüzey"));
    radial->setIcon(art::line(QStringLiteral("rotate-3d")));
    radial->setToolTip(QStringLiteral("3D görünümde düz bir yüzey tıklayın: o yüzey radyal eksene paralel (iş miline dik, alın gibi) olacak şekilde parça döner"));
    connect(radial, &QPushButton::clicked, this, [this] { pickRadialFace(); });
    auto *flip = new QPushButton(QStringLiteral("  Parçayı Ters Çevir"));
    flip->setIcon(art::line(QStringLiteral("refresh-cw")));
    flip->setToolTip(QStringLiteral("Alın ile arka yer değiştirir (ikinci bağlama)"));
    connect(flip, &QPushButton::clicked, this, [this] { flipPart(); });
    tgl->addWidget(radial, 4, 0, 1, 2);
    tgl->addWidget(flip, 5, 0, 1, 2);
    v->addWidget(tg);
    auto *items = new QLabel;
    items->setObjectName(QStringLiteral("setupItems"));
    items->setStyleSheet(QStringLiteral("color: palette(dark); padding-left: 8px;"));
    v->addWidget(items);
    return box;
}

void LatheWorkspace::syncSetupToUi() {
    if (!m_material) return;
    const bool b = m_block;
    m_block = true;
    m_material->setCurrentIndex(std::clamp(m_job.material, 0, m_material->count() - 1));
    (m_job.setup.datumRef == 1 ? m_datumStock : m_datumPart)->setChecked(true);
    (m_job.setup.datumEnd == 1 ? m_datumBack : m_datumFront)->setChecked(true);
    m_block = b;
    if (auto *items = findChild<QLabel *>(QStringLiteral("setupItems")))
        items->setText(QStringLiteral("⚙ %1 Varsayılan<br>⚙ Ayna: 3 çeneli, bağlama %2 mm, ağız Z%3")
                           .arg((m_job.source == 1 ? m_drawingName : m_modelName).toHtmlEscaped())
                           .arg(m_job.stock.grip)
                           .arg(m_job.stock.chuckZ(), 0, 'f', 1));
}

void LatheWorkspace::rotateModel(int axis, double deg) {
    if (m_job.source != 0 || m_mesh.empty()) {
        emit message(QStringLiteral("Döndürme yalnız 3D modelde (STEP / STL)"));
        return;
    }
    const Profile &p = m_job.profile;
    const int a = std::clamp(p.axis, 0, 2), u = (a + 1) % 3;
    QVector3D ax;
    ax[axis == 0 ? u : a] = 1;
    const QVector3D c = m_meshXf.empty() ? QVector3D() : m_meshXf.bounds().center();
    QMatrix4x4 r;
    r.translate(c);
    r.rotate(float(deg), ax);
    r.translate(-c);
    m_job.setup.axis = a;  // iş mili ekseni sabit: parça döner
    m_job.setup.setRotation(r * m_job.setup.rotation());
    syncStockToUi();
    reextract();
    emit message(QStringLiteral("Parça %1 ekseni etrafında %2° döndürüldü").arg(axis == 0 ? QStringLiteral("X (radyal)") : QStringLiteral("Z (iş mili)")).arg(deg));
}

void LatheWorkspace::movePart(double dz) {
    m_job.stock.faceAllow = std::max(0.0, m_job.stock.faceAllow - dz);
    syncStockToUi();
    syncStockFromUi();
    emit message(QStringLiteral("Alın payı %1 mm").arg(m_job.stock.faceAllow, 0, 'f', 3));
}

void LatheWorkspace::flipPart() {
    m_job.setup.frontAtMax = !m_job.setup.frontAtMax;
    syncStockToUi();
    reextract();
    emit message(QStringLiteral("Parça ters çevrildi (alın: eksenin %1 ucu)").arg(m_job.setup.frontAtMax ? QStringLiteral("+") : QStringLiteral("-")));
}

void LatheWorkspace::pickRadialFace() {
    if (m_job.source != 0 || m_mesh.empty()) {
        emit message(QStringLiteral("Radyal Eksene Paralel Yüzey yalnız 3D modelde (STEP / STL)"));
        return;
    }
    set3D(true);
    m_pickFace = true;
    m_view3d->setHint(QStringLiteral("Radyal eksene paralel olacak düz yüzeyi tıklayın (boşluğa tıklama: iptal)"));
}

void LatheWorkspace::alignFaceAt(const QVector3D &pt) {
    m_pickFace = false;
    m_view3d->setHint(QString());
    if (m_partWorld.triangles.size() != m_meshXf.triangles.size() || m_meshXf.empty()) return;
    // tıklanan üçgen: noktaya en yakın (düzlem uzaklığı, üçgen içinde)
    int best = -1;
    double bd = 1e30;
    for (int i = 0; i < int(m_partWorld.triangles.size()); ++i) {
        const Triangle &t = m_partWorld.triangles[size_t(i)];
        const QVector3D e0 = t.v[1] - t.v[0], e1 = t.v[2] - t.v[0], w = pt - t.v[0];
        const QVector3D n = QVector3D::crossProduct(e0, e1);
        const float nn = n.lengthSquared();
        if (nn < 1e-12f) continue;
        const double d = std::abs(QVector3D::dotProduct(w, n)) / std::sqrt(nn);
        if (d > bd || d > 0.5) continue;
        const float b1 = QVector3D::dotProduct(QVector3D::crossProduct(w, e1), n) / nn, b2 = QVector3D::dotProduct(QVector3D::crossProduct(e0, w), n) / nn;
        if (b1 < -0.02f || b2 < -0.02f || b1 + b2 > 1.02f) continue;
        bd = d;
        best = i;
    }
    if (best < 0) return;
    // yüz (aynı yüz numarası) ortalama normali, model koordinatında
    const Triangle &tm = m_meshXf.triangles[size_t(best)];
    QVector3D n;
    double spread = 0;
    {
        QVector3D sum;
        std::vector<QVector3D> ns;
        for (const Triangle &t : m_meshXf.triangles)
            if ((tm.face >= 0 && t.face == tm.face) || &t == &tm) {
                const QVector3D c = QVector3D::crossProduct(t.v[1] - t.v[0], t.v[2] - t.v[0]);
                sum += c;
                if (!c.isNull()) ns.push_back(c.normalized());
            }
        n = sum.isNull() ? QVector3D::crossProduct(tm.v[1] - tm.v[0], tm.v[2] - tm.v[0]) : sum;
        n.normalize();
        for (const QVector3D &q : ns) spread = std::max(spread, double(1 - QVector3D::dotProduct(q, n)));
    }
    if (spread > 0.01) {
        emit message(QStringLiteral("Seçilen yüzey düz değil: düz bir yüzey seçin"));
        return;
    }
    const int a = std::clamp(m_job.profile.axis, 0, 2);
    QVector3D target;
    target[a] = m_job.setup.frontAtMax ? 1.0f : -1.0f;
    const QQuaternion q = QQuaternion::rotationTo(n, target);
    const QVector3D c = m_meshXf.bounds().center();
    QMatrix4x4 r;
    r.translate(c);
    r.rotate(q);
    r.translate(-c);
    m_job.setup.axis = a;
    m_job.setup.setRotation(r * m_job.setup.rotation());
    syncStockToUi();
    reextract();
    emit message(QStringLiteral("Seçilen yüzey radyal eksene paralel (alın yönünde) yapıldı"));
}

// ---------------- Unsurlar ----------------

QWidget *LatheWorkspace::buildFeaturesTab() {
    {
        const QByteArray b = QSettings().value(QStringLiteral("lathe/featureOptions")).toByteArray();
        if (!b.isEmpty()) m_featOpt.fromJson(QJsonDocument::fromJson(b).object());
    }
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(2, 2, 2, 2);
    auto *tb = new QToolBar;
    tb->addAction(QStringLiteral("Unsur Bul..."), this, [this] { findFeatures(true); });
    tb->addAction(QStringLiteral("Yeniden bul"), this, [this] { findFeatures(false); });
    tb->addAction(QStringLiteral("Unsur İşle..."), this, [this] { autoProgram(true); })->setToolTip(QStringLiteral("Bulunan unsurlardan bütün işlemleri kurallarla kendiliğinden hazırla"));
    auto *opBtn = new QToolButton;
    opBtn->setText(QStringLiteral("İşlem ekle"));
    opBtn->setPopupMode(QToolButton::InstantPopup);
    auto *opMenu = new QMenu(opBtn);
    opBtn->setMenu(opMenu);
    connect(opMenu, &QMenu::aboutToShow, this, [this, opMenu] {
        opMenu->clear();
        if (m_selFeature < 0 || m_selFeature >= int(m_features.size())) {
            opMenu->addAction(QStringLiteral("Önce bir unsur seçin"))->setEnabled(false);
            return;
        }
        const LatheFeature &f = m_features[size_t(m_selFeature)];
        for (OpKind k : featureOps(f)) {
            QAction *a = opMenu->addAction(latheOpIcon(k, 20), opKindName(k), this, [this, k] { addOperationForFeature(m_selFeature, k); });
            a->setEnabled(!f.back);
        }
        if (featureOps(f).empty()) opMenu->addAction(QStringLiteral("Bu unsura işlem yok"))->setEnabled(false);
    });
    tb->addWidget(opBtn);
    v->addWidget(tb);
    m_featTree = new QTreeWidget;
    m_featTree->setHeaderLabels({QStringLiteral("Unsur"), QStringLiteral("Ölçüler")});
    m_featTree->setRootIsDecorated(false);
    m_featTree->setIconSize(QSize(24, 24));
    m_featTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_featTree->setContextMenuPolicy(Qt::CustomContextMenu);
    v->addWidget(m_featTree, 1);
    m_featInfo = new QLabel(QStringLiteral("Şeritten veya buradan Unsur Bul ile parçanın işlenebilecek yerlerini bulun. "
                                           "Unsura çift tıklayınca önerilen işlem, sağ tıklayınca diğer işlemler açılır."));
    m_featInfo->setWordWrap(true);
    m_featInfo->setStyleSheet(QStringLiteral("color: palette(dark);"));
    v->addWidget(m_featInfo);
    connect(m_featTree, &QTreeWidget::itemSelectionChanged, this, [this] {
        auto *it = m_featTree->currentItem();
        selectFeature(it ? it->data(0, kRoleOp).toInt() : -1);
    });
    connect(m_featTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) {
        const int i = it->data(0, kRoleOp).toInt();
        if (i < 0 || i >= int(m_features.size())) return;
        const std::vector<OpKind> ks = featureOps(m_features[size_t(i)]);
        if (m_features[size_t(i)].back) {
            emit message(QStringLiteral("Arka bağlama unsuru: önce Ayar panelinde Parçayı Ters Çevir"));
            return;
        }
        if (!ks.empty()) addOperationForFeature(i, ks.front());
    });
    connect(m_featTree, &QTreeWidget::customContextMenuRequested, this, [this, opMenu](const QPoint &pos) {
        if (!m_featTree->itemAt(pos)) return;
        opMenu->exec(m_featTree->viewport()->mapToGlobal(pos));
    });
    return w;
}

void LatheWorkspace::refreshFeatures() {
    if (!m_featTree) return;
    m_featTree->blockSignals(true);
    m_featTree->clear();
    for (int i = 0; i < int(m_features.size()); ++i) {
        const LatheFeature &f = m_features[size_t(i)];
        auto *it = new QTreeWidgetItem(m_featTree, {f.typeName(), f.describe()});
        it->setData(0, kRoleOp, i);
        const std::vector<OpKind> ks = featureOps(f);
        if (!ks.empty()) it->setIcon(0, latheOpIcon(ks.front(), 24));
        if (f.back || ks.empty()) {
            it->setForeground(0, QColor(130, 130, 140));
            it->setForeground(1, QColor(130, 130, 140));
        }
        it->setToolTip(1, f.describe());
        if (i == m_selFeature) it->setSelected(true), m_featTree->setCurrentItem(it);
    }
    m_featTree->blockSignals(false);
    if (m_featInfo && m_featuresFound)
        m_featInfo->setText(m_features.empty() ? QStringLiteral("Unsur bulunamadı (profil yok veya seçenekler kapalı).")
                                               : QStringLiteral("%1 unsur. Çift tık: önerilen işlem; sağ tık: diğer işlemler. Gri: arka bağlama veya işlenemez.").arg(m_features.size()));
}

void LatheWorkspace::findFeatures(bool showDialog) {
    if (showDialog) {
        LatheFeatureDialog d(m_featOpt, this);
        if (d.exec() != QDialog::Accepted) return;
        QSettings().setValue(QStringLiteral("lathe/featureOptions"), QJsonDocument(m_featOpt.toJson()).toJson(QJsonDocument::Compact));
    }
    m_features = findLatheFeatures(m_job, m_job.source == 0 && !m_partWorld.empty() ? &m_partWorld : nullptr, m_featOpt);
    m_featuresFound = true;
    m_selFeature = -1;
    m_view->setHighlight({});
    refreshFeatures();
    showTab(PanelFeatures);
    viewsChanged();
    emit message(QStringLiteral("%1 unsur bulundu").arg(m_features.size()));
}

void LatheWorkspace::selectFeature(int i) {
    m_selFeature = i >= 0 && i < int(m_features.size()) ? i : -1;
    m_view->setHighlight(m_selFeature >= 0 ? m_features[size_t(m_selFeature)].path : Poly());
    if (m_featTree && m_selFeature >= 0) {
        m_featTree->blockSignals(true);
        for (int k = 0; k < m_featTree->topLevelItemCount(); ++k)
            if (m_featTree->topLevelItem(k)->data(0, kRoleOp).toInt() == m_selFeature) m_featTree->setCurrentItem(m_featTree->topLevelItem(k));
        m_featTree->blockSignals(false);
    }
    viewsChanged();
}

void LatheWorkspace::addOperationForFeature(int fi, OpKind k, bool showDialog) {
    if (fi < 0 || fi >= int(m_features.size())) return;
    const LatheFeature f = m_features[size_t(fi)];
    if (const Tool *t = m_activeTool > 0 ? m_job.tool(m_activeTool) : nullptr) {
        const OpKind kk = sideVariant(k, t->isInternal());
        const std::vector<OpKind> ks = featureOps(f);
        if (std::find(ks.begin(), ks.end(), kk) != ks.end()) k = kk;
    }
    if (!ensureToolFor(k, showDialog)) return;
    Operation op = makeOperation(k, m_job);
    applyActiveTool(op);
    applyFeature(op, f, m_job);
    opmem::applyCut(op, m_job);
    if (m_featOpt.profileIncludesGrooves && f.type == LatheFeature::OuterProfile) op.p.ignoreUndercuts = false;
    if (m_featOpt.innerIncludesGrooves && f.type == LatheFeature::InnerProfile) op.p.ignoreUndercuts = false;
    if (showDialog && !(LatheOpDialog(op, m_job, this).exec() == QDialog::Accepted)) return;
    const int at = insertIndexFor(op.p.station);
    m_job.ops.insert(m_job.ops.begin() + at, op);
    m_sel = at;
    m_activeTool = op.p.station;
    compute(m_job.ops[size_t(at)], m_job, at);
    opsChanged();
    emit message(QStringLiteral("%1 eklendi (%2)").arg(op.title(), f.describe()));
}

void LatheWorkspace::trialDialog() {
    trial::Machine m;
    m.lathe = m_post;
    trial::Dialog(trial::Program::Lathe, m, window()).exec();
}
