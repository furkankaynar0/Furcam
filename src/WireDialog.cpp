#include "TrialDialog.h"
#include "NcPanel.h"
#include "WireClamp.h"
#include "WireContour.h"
#include "WirePick.h"
#include "WireDialog.h"
#include "WireDbFind.h"
#include "NcSaveCheck.h"
#include "SafeFile.h"
#include "Art.h"
#include "Theme.h"
#include <QLinearGradient>
#include <QCheckBox>
#include <QMouseEvent>
#include <functional>
#include <algorithm>
#include <QTableWidget>
#include <QTabWidget>
#include <QStandardPaths>
#include <QProgressDialog>
#include <QProcess>
#include <QLocale>
#include <QHeaderView>
#include <QDir>
#include <QCoreApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QJsonArray>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QTextDocument>
#include <QToolButton>
#include "Measure.h"
#include <QVBoxLayout>
#include <cmath>

// Konturları, giriş çizgilerini ve kesim sırasını gösteren 2B önizleme
class WirePreview : public QWidget {
public:
    explicit WirePreview(const Drawing2D &d, QWidget *p = nullptr) : QWidget(p), m_d(d) {
        setMinimumSize(420, 320);
        setAutoFillBackground(false);
        m_ruler = new QToolButton(this);
        m_ruler->setText(QStringLiteral("Ölç"));
        m_ruler->setIcon(art::line(QStringLiteral("ruler")));
        m_ruler->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_ruler->setCheckable(true);
        m_ruler->setCursor(Qt::ArrowCursor);
        m_ruler->setToolTip(QStringLiteral("Çizimde iki yer arası uzaklık, çap, çizgi boyu ve açı"));
        connect(m_ruler, &QToolButton::toggled, this, [this](bool on) {
            m_picks.clear();
            setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
            update();
        });
    }
    QToolButton *ruler() const { return m_ruler; }
    void measureAt(QPointF w, double tol) {
        const measure::Pick2D p = measure::pick2D(m_d, w, tol);
        if (!p.ok) return;
        if (m_picks.size() >= 2) m_picks.clear();
        m_picks.push_back(p);
        update();
    }
    measure::Result measured() const {
        return m_picks.empty() ? measure::Result() : m_picks.size() == 1 ? measure::describe2D(m_picks[0]) : measure::between2D(m_picks[0], m_picks[1]);
    }
    void setCuts(std::vector<wire::Cut> c, const wire::Settings &s) {
        m_cuts = std::move(c);
        m_tabs.clear();
        for (const wire::Run &r : wire::schedule(m_cuts, s).runs)
            if (r.tab && r.pass == 1) m_tabs.push_back(wire::tessellateSegs(r.on, r.segs, 0.02));
        m_names = wireui::contourNames(m_d);
        m_colors.clear();
        for (const wire::Cut &c : m_cuts) m_colors.push_back(wireui::contourColor(m_d.items[size_t(c.item)], c.of(s)));
        update();
    }
    void setHighlight(std::vector<int> h) {
        m_hl = std::move(h);
        update();
    }
    std::function<void(QPointF, bool, bool)> onPick;  // tıklanan çizim noktası, sağ tık mı, çift tık mı
    double scale() const { return m_sc; }

protected:
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        if (m_ruler->isChecked()) mousePressEvent(e);
        else if (m_sc > 0 && onPick && e->button() == Qt::LeftButton) onPick(QPointF((e->position().x() - m_ox) / m_sc, (m_oy - e->position().y()) / m_sc), false, true);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (m_sc <= 0) return;
        if (m_ruler->isChecked()) {
            if (e->button() == Qt::RightButton) m_picks.clear(), update();
            else measureAt(QPointF((e->position().x() - m_ox) / m_sc, (m_oy - e->position().y()) / m_sc), 9 / m_sc);
            return;
        }
        if (!onPick) return;
        const QPointF w((e->position().x() - m_ox) / m_sc, (m_oy - e->position().y()) / m_sc);
        onPick(w, e->button() == Qt::RightButton, false);
    }

    void resizeEvent(QResizeEvent *) override {
        m_ruler->adjustSize();
        m_ruler->move(width() - m_ruler->width() - 10, 10);
    }
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        const Theme &th = currentTheme();
        QLinearGradient bg(0, 0, 0, height());
        bg.setColorAt(0, th.view1);
        bg.setColorAt(1, th.view2);
        g.fillRect(rect(), bg);
        const QColor ink = th.ribbon.text, dimInk = th.ribbon.dim;
        QPointF mn, mx;
        if (!m_d.bounds(mn, mx)) {
            g.setPen(dimInk);
            g.drawText(rect(), Qt::AlignCenter, QStringLiteral("Çizim yok"));
            return;
        }
        for (const auto &c : m_cuts) {
            mn.setX(std::min(mn.x(), c.start.x())); mn.setY(std::min(mn.y(), c.start.y()));
            mx.setX(std::max(mx.x(), c.start.x())); mx.setY(std::max(mx.y(), c.start.y()));
        }
        mn.setX(std::min(mn.x(), 0.0)); mn.setY(std::min(mn.y(), 0.0));
        mx.setX(std::max(mx.x(), 0.0)); mx.setY(std::max(mx.y(), 0.0));
        const double w = std::max(1e-3, mx.x() - mn.x()), h = std::max(1e-3, mx.y() - mn.y());
        const double sc = std::min((width() - 40) / w, (height() - 40) / h);
        const double ox = (width() - w * sc) / 2 - mn.x() * sc, oy = (height() + h * sc) / 2 + mn.y() * sc;
        m_sc = sc;
        m_ox = ox;
        m_oy = oy;
        auto T = [&](QPointF p) { return QPointF(ox + p.x() * sc, oy - p.y() * sc); };
        auto poly = [&](const std::vector<QPointF> &pts) {
            QPainterPath pp(T(pts.front()));
            for (size_t i = 1; i < pts.size(); ++i) pp.lineTo(T(pts[i]));
            return pp;
        };
        // sıfır noktası
        g.setPen(QPen(th.ribbon.ok, 1));
        const QPointF z = T({0, 0});
        g.drawLine(z, z + QPointF(18, 0));
        g.drawLine(z, z - QPointF(0, 18));
        g.drawText(z + QPointF(4, 14), QStringLiteral("X0 Y0"));
        g.setPen(QPen(dimInk, 1));
        for (const auto &pl : m_d.items) {
            if (pl.pts.size() < 2) continue;
            QPainterPath pp(T(pl.pts.front()));
            for (size_t i = 1; i < pl.pts.size(); ++i) pp.lineTo(T(pl.pts[i]));
            if (pl.closed) pp.closeSubpath();
            g.drawPath(pp);
        }
        QPointF prev = QPointF(0, 0);
        int k = 1;
        for (size_t ci = 0; ci < m_cuts.size(); ++ci) {
            const wire::Cut &c = m_cuts[ci];
            const QColor col = m_colors[ci];
            g.setPen(QPen(dimInk, 1, Qt::DotLine));
            g.drawLine(T(prev), T(c.start));
            const auto pts = wire::tessellate(c, 0.02);
            QPainterPath pp(T(pts.front()));
            for (size_t i = 1; i < pts.size(); ++i) pp.lineTo(T(pts[i]));
            if (!c.open && !c.cont) g.fillPath(pp, QColor(col.red(), col.green(), col.blue(), 34));
            g.setPen(QPen(col, 2.4));
            g.drawPath(pp);
            if (c.xyuv()) {  // 4 eksen: üst profil ve birkaç tel çizgisi
                g.setPen(QPen(QColor(230, 90, 230), 1.5, Qt::DashLine));
                QPainterPath up(T(c.upper.front()));
                for (size_t i = 1; i < c.upper.size(); ++i) up.lineTo(T(c.upper[i]));
                g.drawPath(up);
                g.setPen(QPen(QColor(230, 90, 230, 110), 1));
                const size_t stepN = std::max<size_t>(1, c.lower.size() / 24);
                for (size_t i = 0; i < c.lower.size(); i += stepN) g.drawLine(T(c.lower[i]), T(c.upper[i]));
            }
            if (c.open) {
                g.setPen(QPen(QColor(0xF0641E), 1.5));
                g.drawLine(T(c.segs.empty() ? c.entry : c.segs.back().end), T(c.finish));
            }
            if (!c.rough.empty()) {
                g.setPen(QPen(col, 0.7));
                g.drawPath(poly(wire::tessellateSegs(c.start, c.rough, 0.02)));
            }
            g.setPen(QPen(QColor(0xF0641E), 1.5));
            if (c.lead.empty()) g.drawLine(T(c.start), T(c.entry));
            else g.drawPath(poly(wire::tessellateSegs(c.start, c.lead, 0.01)));
            g.setBrush(QColor(230, 70, 70));
            g.setPen(Qt::NoPen);
            g.drawEllipse(T(c.start), 3.5, 3.5);
            g.setBrush(Qt::NoBrush);
            g.setPen(ink);
            if (!c.cont) g.drawText(T(c.start) + QPointF(5, -5), QString::number(k++));  // ağızlı matriste iki kesim tek kontur
            prev = c.start;
        }
        // Adlar: büyük konturda ortada (girişle çakışmasın diye biraz aşağıda), küçükte dışında
        QFont nameFont = font();
        nameFont.setBold(true);
        const QFontMetricsF nm(nameFont);
        g.setFont(nameFont);
        g.setPen(ink);
        for (const auto &c : m_cuts) {
            if (c.cont) continue;
            QPointF a, b;
            m_d.items[size_t(c.item)].bounds(a, b);
            const QString &n = m_names[size_t(c.item)];
            const double nw = nm.horizontalAdvance(n);
            const QPointF at = T({(a.x() + b.x()) / 2, (a.y() + b.y()) / 2}), ur = T(b);
            if (!c.open && (b.x() - a.x()) * sc > nw + 40 && (b.y() - a.y()) * sc > 60) g.drawText(QPointF(at.x() - nw / 2, at.y() + 20), n);
            else g.drawText(QPointF(ur.x() + 4, ur.y() + 4), n);
        }
        g.setFont(font());
        for (const auto &t : m_tabs) {
            g.setPen(QPen(QColor(0xE8, 0xB1, 0x00), 7, Qt::SolidLine, Qt::FlatCap));
            g.drawPath(poly(t));
        }
        // Unsur ağacında seçilen konturlar
        g.setBrush(Qt::NoBrush);
        g.setPen(QPen(QColor(0xF0A01E), 4));
        for (int i : m_hl) {
            if (i < 0 || i >= int(m_d.items.size()) || m_d.items[size_t(i)].pts.size() < 2) continue;
            const Polyline2D &pl = m_d.items[size_t(i)];
            QPainterPath pp = poly(pl.pts);
            if (pl.closed) pp.closeSubpath();
            g.drawPath(pp);
        }
        if (m_ruler->isChecked()) paintMeasure(g, T);
    }
    template <class F>
    void paintMeasure(QPainter &g, F T) {
        const RibbonColors &c = currentTheme().ribbon;
        const QColor cols[2] = {QColor(0xE0218A), QColor(0x1F7AE0)};
        for (size_t k = 0; k < m_picks.size(); ++k) {
            const measure::Pick2D &p = m_picks[k];
            g.setPen(QPen(cols[k], 3));
            g.setBrush(Qt::NoBrush);
            if (p.length > 0) g.drawLine(T(p.a), T(p.b));
            if (p.dia > 0) g.drawEllipse(T(p.p), p.dia / 2 * m_sc, p.dia / 2 * m_sc);
            g.setBrush(cols[k]);
            g.setPen(QPen(Qt::white, 1.5));
            g.drawEllipse(T(p.p), 4.5, 4.5);
        }
        const measure::Result r = measured();
        g.setPen(QPen(QColor(0xD24A00), 2.2));
        for (const auto &[a, b] : r.marks) g.drawLine(T(a.toPointF()), T(b.toPointF()));
        QString html = QStringLiteral("<b style='font-size:17pt'>%1</b>").arg(r.title.isEmpty() ? QStringLiteral("Ölçme") : r.title);
        for (const QString &l : r.lines) html += QStringLiteral("<br>") + l;
        html += QStringLiteral("<br><span style='color:%1'>%2</span>").arg(c.dim.name(), m_picks.empty() ? QStringLiteral("Köşeye, çizgiye ya da daireye tıklayın.") : m_picks.size() == 1 ? QStringLiteral("Uzaklık için ikinci yere tıklayın.") : QStringLiteral("Yeni ölçü için tekrar tıklayın."));
        QTextDocument doc;
        doc.setDefaultFont(font());
        doc.setHtml(QStringLiteral("<div style='color:%1'>%2</div>").arg(c.text.name(), html));
        const QSizeF s = doc.size();
        g.setPen(QPen(c.border, 1));
        g.setBrush(c.field);
        g.drawRoundedRect(QRectF(QPointF(12, 12), s + QSizeF(16, 10)), 10, 10);
        g.translate(20, 17);
        doc.drawContents(&g);
        g.resetTransform();
    }

private:
    QToolButton *m_ruler = nullptr;
    std::vector<measure::Pick2D> m_picks;
    const Drawing2D &m_d;
    std::vector<wire::Cut> m_cuts;
    std::vector<QString> m_names;
    std::vector<QColor> m_colors;
    std::vector<std::vector<QPointF>> m_tabs;  // tutma bağları
    std::vector<int> m_hl;
    double m_sc = 0, m_ox = 0, m_oy = 0;
};

namespace {
QDoubleSpinBox *dspin(double lo, double hi, int dec, double step, const QString &suffix = {}) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setSingleStep(step);
    if (!suffix.isEmpty()) s->setSuffix(suffix);
    return s;
}
}  // namespace

WireDialog::WireDialog(const Drawing2D &drawing, QWidget *parent) : QDialog(parent), m_drawing(drawing) {
    setWindowTitle(QStringLiteral("Tel Erozyon"));
    resize(1240, 800);
    auto *root = new QHBoxLayout(this);
    const QFont mono = art::mono(9.5);
    auto *tabs = new QTabWidget;
    m_tabs = tabs;
    tabs->setFixedWidth(450);

    // ================= Konturlar =================
    m_contourPage = new QWidget;
    {
        auto *v = new QVBoxLayout(m_contourPage);
        m_tree = new wireui::ContourTree;
        v->addWidget(m_tree, 1);
        auto *h = new QHBoxLayout;
        auto *edit = new QPushButton(QStringLiteral("Kontur ayarı…"));
        auto *holes = new QPushButton(QStringLiteral("Başlangıç delikleri…"));
        h->addWidget(edit);
        h->addWidget(holes);
        v->addLayout(h);
        auto *l = new QLabel(QStringLiteral("Kontura çift tıklayınca kendi kesim ayarı açılır; önizlemede de olur. Kontur seçiliyken üstteki kesim kartları yalnız ona uygulanır."));
        l->setWordWrap(true);
        v->addWidget(l);
        connect(edit, &QPushButton::clicked, this, [this] { editContours(); });
        connect(holes, &QPushButton::clicked, this, [this] { editHoles(); });
        m_tree->onSelect = [this](const std::vector<int> &v) { m_preview->setHighlight(v); };
        // pencere kapanınca liste yeniden dolar: çift tıklama olayı bitsin
        m_tree->onOpen = [this](const std::vector<int> &v) { QMetaObject::invokeMethod(this, [this, v] { editContours(v); }, Qt::QueuedConnection); };
    }
    tabs->addTab(m_contourPage, QStringLiteral("Konturlar"));

    // ================= Paso sırası =================
    m_orderPage = new QWidget;
    {
        auto *v = new QVBoxLayout(m_orderPage);
        m_orderPanel = new wireui::OrderPanel;
        v->addWidget(m_orderPanel, 1);
        auto *l = new QLabel(QStringLiteral("Satırı sürükleyip sırayı değiştir."));
        v->addWidget(l);
        auto *pg = new QGroupBox(QStringLiteral("Hazır sıralar"));
        auto *h = new QHBoxLayout(pg);
        const char *names[3] = {"Gece / gündüz", "Kontur kontur", "En yakın"};
        const char *tips[3] = {"Önce bütün kabalar (göbekler bağla tutulur), sonra başında göbek ayırma, sonra bütün ince pasolar",
                               "Her kontur baştan sona biter, sonra diğerine geçilir; tutma bağı bırakılmaz", "Elle verilen sırayı siler, en yakın kontura gidilir"};
        for (int i = 0; i < 3; ++i) {
            m_preset[i] = new QPushButton(QString::fromUtf8(names[i]));
            m_preset[i]->setToolTip(QString::fromUtf8(tips[i]));
            m_preset[i]->setCheckable(i < 2);
            h->addWidget(m_preset[i]);
            connect(m_preset[i], &QPushButton::clicked, this, [this, i] { orderPreset(i); });
        }
        v->addWidget(pg);
        m_orderPanel->onSelect = [this](int i) { m_preview->setHighlight({i}); };
        m_orderPanel->onOrder = [this](int phase, const std::vector<int> &items) {
            if (m_sequence == wire::Sequence::Phases) {
                m_phaseOrder[size_t(phase)] = items;
            } else {
                m_manual = items;
                m_loading = true;
                m_order->setCurrentIndex(3);
                m_loading = false;
            }
            rebuild();
        };
    }
    tabs->addTab(m_orderPage, QStringLiteral("Paso sırası"));

    // ================= Genel =================
    auto *genPage = new QWidget;
    auto *left = new QVBoxLayout(genPage);
    auto *gen = new QGroupBox(QStringLiteral("Genel"));
    auto *gf = new QFormLayout(gen);
    m_machine = new QComboBox;
    m_machine->addItems({QStringLiteral("Sodick VZ300L"), QStringLiteral("Mitsubishi FX30")});
    m_name = new QLineEdit;
    m_kind = new QComboBox;
    m_kind->addItems({QStringLiteral("Dişi: matris, delik (iç, ofsetli)"), QStringLiteral("Erkek: zımba (dış kontur, ofsetli)"),
                      QStringLiteral("Çizgi üstü: tel merkezi çizgiden (ofsetsiz)")});
    m_kind->setToolTip(QStringLiteral("Çizgi üstü: tele ofset verilmez (G40), tel merkezi tam çizginin üstünden gider; açık çizgiler de kesilir."));
    m_dir = new QComboBox;
    m_dir->addItems({QStringLiteral("Saat yönünde (G02)"), QStringLiteral("Saatin tersine (G03)")});
    m_lead = dspin(0.1, 50, 2, 0.5, QStringLiteral(" mm"));
    m_angle = dspin(-360, 360, 1, 15, QStringLiteral("°"));
    m_core = new QCheckBox(QStringLiteral("Kaba pasodan sonra dur (M00, göbeği al)"));
    m_leadType = new QComboBox;
    m_leadType->addItems({QStringLiteral("Doğru"), QStringLiteral("Doğru + teğet yay")});
    m_leadR = dspin(0.05, 20, 2, 0.25, QStringLiteral(" mm"));
    m_order = new QComboBox;
    m_order->addItems({QStringLiteral("En yakın"), QStringLiteral("Çizim sırası"), QStringLiteral("Satır satır (soldan sağa)"), QStringLiteral("Elle (Paso sırası sekmesi)")});
    m_noCore = new QCheckBox(QStringLiteral("Küçük deliklerde pulsuz kes (göbek bırakma)"));
    m_noCoreDia = dspin(0.5, 50, 2, 0.5, QStringLiteral(" mm"));
    m_noCoreStep = dspin(0.02, 2, 3, 0.01, QStringLiteral(" mm"));
    gf->addRow(QStringLiteral("Tezgah"), m_machine);
    gf->addRow(QStringLiteral("Program adı"), m_name);
    m_thick = dspin(0.5, 1000, 2, 5, QStringLiteral(" mm"));
    m_thick->setKeyboardTracking(false);
    m_thick->setToolTip(QStringLiteral("Parça tablada durur, yükseklikler tabladan ölçülür. Süre, simülasyon ve ağızlı kesim bu kalınlığı kullanır."));
    gf->addRow(QStringLiteral("Kesim tipi"), m_kind);
    gf->addRow(QStringLiteral("Kesim yönü"), m_dir);
    gf->addRow(QStringLiteral("Giriş uzunluğu"), m_lead);
    gf->addRow(QStringLiteral("Daire giriş açısı"), m_angle);
    gf->addRow(QStringLiteral("Giriş tipi"), m_leadType);
    gf->addRow(QStringLiteral("Giriş yayı yarıçapı"), m_leadR);
    gf->addRow(QStringLiteral("Kesim sırası"), m_order);
    m_alt = new QCheckBox(QStringLiteral("İnce pasolar gidiş dönüş"));
    m_alt->setToolTip(QStringLiteral("Çift pasolar ters yönde kesilir (G41 / G42 yer değiştirir)."));
    gf->addRow(m_core);
    gf->addRow(m_alt);
    gf->addRow(m_noCore);
    gf->addRow(QStringLiteral("Pulsuz: en büyük çap"), m_noCoreDia);
    gf->addRow(QStringLiteral("Pulsuz: halka aralığı"), m_noCoreStep);
    left->addWidget(gen);
    // ---- Giriş deliği ----
    auto *hg = new QGroupBox(QStringLiteral("Giriş deliği"));
    auto *hf = new QFormLayout(hg);
    m_startAuto = new QCheckBox(QStringLiteral("Çizimdeki küçük daire giriş deliği"));
    m_startAuto->setToolTip(QStringLiteral("Matrisin içindeki (zımbanın yanındaki) küçük daireden tel takılır, daire ayrıca kesilmez."));
    m_startMax = dspin(0.1, 20, 2, 0.5, QStringLiteral(" mm"));
    m_startMax->setKeyboardTracking(false);
    m_startInfo = new QLabel;
    m_startInfo->setWordWrap(true);
    m_startPick = new QPushButton(QStringLiteral("Girişi elle seç"));
    m_startPick->setCheckable(true);
    m_startPick->setToolTip(QStringLiteral("Bas, sonra çizimde yeni giriş yerine tıkla. Sağ tık elle verilen yeri siler."));
    hf->addRow(m_startAuto);
    hf->addRow(QStringLiteral("En büyük çap"), m_startMax);
    hf->addRow(m_startInfo);
    hf->addRow(m_startPick);
    left->addWidget(hg);
    // ---- Tutma bağı ----
    auto *tg = new QGroupBox(QStringLiteral("Gece çalışması"));
    auto *tf = new QFormLayout(tg);
    m_tabs2 = new QCheckBox(QStringLiteral("Göbekler bağla tutulsun, bağlar en sona"));
    m_tabs2->setToolTip(QStringLiteral("Bütün konturlar bağa kadar kesilir, göbek düşmez; tezgah başında durmak gerekmez. Sonra M00 ile durur, bağlar sırayla kesilir."));
    m_tabLen = dspin(0.5, 50, 1, 0.5, QStringLiteral(" mm"));
    m_tabSkims = new QCheckBox(QStringLiteral("İnce pasolar da gece kesilsin"));
    m_tabSkims->setToolTip(QStringLiteral("Açık: ince pasolar göbek içerideyken, bağ yerinde küçük iz kalabilir. Kapalı: göbek alındıktan sonra tam tur."));
    tf->addRow(m_tabs2);
    tf->addRow(QStringLiteral("Bağ boyu"), m_tabLen);
    tf->addRow(m_tabSkims);
    m_dropOff = dspin(-0.001, 2, 3, 0.001, QStringLiteral(" mm"));
    m_dropOff->setSpecialValueText(QStringLiteral("Kaba ofseti"));
    m_dropOff->setToolTip(QStringLiteral("Sodick: bağ kesilirken (düşürme) kullanılan ofset. Programda ayrı H satırıdır. En küçük değerde kaba ofseti kullanılır."));
    tf->addRow(QStringLiteral("Düşürme ofseti"), m_dropOff);
    left->addWidget(tg);
    // ---- Açılı kesim ----
    auto *ax = new QGroupBox(QStringLiteral("Parça ve duvar"));
    auto *af = new QGridLayout(ax);
    af->setColumnStretch(1, 1);
    // Izgara: QFormLayout satır gizlenince (Qt 6) bellek dışına yazıyor
    const auto axRow = [this, af](QWidget *label, QWidget *field) {
        const int r = af->rowCount();
        af->addWidget(label, r, 0);
        af->addWidget(field, r, 1);
        m_axLabel[field] = label;
    };
    m_axes = new QComboBox;
    m_axes->addItems({QStringLiteral("2 eksen (dik kesim)"), QStringLiteral("Sabit açı (konik)"),
                      QStringLiteral("4 eksen: üst / alt farklı profil (XYUV, STL)"), QStringLiteral("Ağız düz, altı konik (matris)")});
    m_land = dspin(0.5, 200, 2, 1, QStringLiteral(" mm"));
    m_landGap = dspin(0, 1, 3, 0.01, QStringLiteral(" mm"));
    m_landGap->setToolTip(QStringLiteral("Konik kesim ağız ölçüsünden her yanda bu kadar küçük yapılır, ağzı yalnız ikinci kesim çizer.\nKonik biraz aşağıda başladığı için düz ağız biraz uzar. 0: pay yok."));
    m_land->setToolTip(QStringLiteral("Kesen ağzın dik kalan boyu. Geri kalanı konik açıyla genişler, göbek ve kesilen parça rahat düşer."));
    m_landSide = new QComboBox;
    m_landSide->addItems({QStringLiteral("Ağız üstte"), QStringLiteral("Ağız altta")});
    m_landSide->setToolTip(QStringLiteral("Kesen ağız parça tezgaha bağlandığında hangi yüzde"));
    m_taper = dspin(-30, 30, 3, 0.25, QStringLiteral("°"));
    m_taper->setToolTip(QStringLiteral("Pozitif: kesilen şekil alttan geniş (matriste boşluk açısı). Negatif: üstten geniş."));
    m_uv = new QComboBox;
    m_uv->addItems({QStringLiteral("U V = üst − alt (fark)"), QStringLiteral("U V = üst profil koordinatı")});
    m_axInfo = new QLabel;
    m_axInfo->setWordWrap(true);
    axRow(new QLabel(QStringLiteral("Parça kalınlığı")), m_thick);
    axRow(new QLabel(QStringLiteral("Duvar")), m_axes);
    {
        auto *zr = new QHBoxLayout;
        m_zeroInfo = new QLabel;
        auto *zb = new QPushButton(QStringLiteral("Seç…"));
        zb->setToolTip(QStringLiteral("Programın X0 Y0 noktasını çizimden seç"));
        zr->addWidget(m_zeroInfo, 1);
        zr->addWidget(zb);
        connect(zb, &QPushButton::clicked, this, [this] { emit zeroRequested(); });
        af->addWidget(new QLabel(QStringLiteral("Sıfır noktası")), 0, 0);
        af->addLayout(zr, 0, 1);
    }
    m_landTp = dspin(0, 1000, 2, 1, QStringLiteral(" mm"));
    m_landTp->setKeyboardTracking(false);
    m_landTp->setToolTip(QStringLiteral("Açının başladığı yükseklik. Parça 50 mm iken 45 yazılırsa üstte 5 mm düz ağız kalır."));
    m_landTpText = new QLabel;
    axRow(m_landTpText, m_landTp);
    axRow(new QLabel(QStringLiteral("Ağız boyu")), m_land);
    axRow(new QLabel(QStringLiteral("Ağız payı")), m_landGap);
    axRow(new QLabel(QStringLiteral("Konik açı")), m_taper);
    axRow(new QLabel(QStringLiteral("Ağız yeri")), m_landSide);
    axRow(new QLabel(QStringLiteral("U V biçimi")), m_uv);
    af->addWidget(m_axInfo, af->rowCount(), 0, 1, 2);
    left->insertWidget(0, ax);
    auto *lg = new QGroupBox(QStringLiteral("Kesilecek konturlar"));
    m_listGroup = lg;
    auto *ll = new QVBoxLayout(lg);
    m_list = new QListWidget;
    for (int i = 0; i < int(m_drawing.items.size()); ++i) {
        const Polyline2D &pl = m_drawing.items[i];
        auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(pl.describe()), m_list);
        const bool ok = pl.closed || pl.isCircle;
        it->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);  // açık çizgi yalnız çizgi üstü kesimde kesilir
        it->setCheckState(ok ? Qt::Checked : Qt::Unchecked);
        it->setData(Qt::UserRole, i);
    }
    ll->addWidget(m_list);
    left->addWidget(lg, 1);
    auto *genScroll = new QScrollArea;  // küçük ekranda sığmayan ayarlar kaydırılır
    genScroll->setWidget(genPage);
    genScroll->setWidgetResizable(true);
    genScroll->setFrameShape(QFrame::NoFrame);
    genScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (QComboBox *c : genScroll->findChildren<QComboBox *>()) {  // uzun seçenek paneli genişletip sağını kesmesin
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(12);
        c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    tabs->addTab(genScroll, QStringLiteral("Genel"));

    // ================= Koşullar =================
    auto *condPage = new QWidget;
    auto *cl = new QVBoxLayout(condPage);
    auto *db = new QGroupBox(QStringLiteral("Koşul tablosu (tezgah veritabanı)"));
    auto *df = new QFormLayout(db);
    m_dbTable = new QComboBox;
    m_dbMat = new QComboBox;
    m_dbWire = new QComboBox;
    m_dbThick = new QComboBox;
    m_dbHead = new QComboBox;
    m_dbHead->setToolTip(QStringLiteral("Kılavuz kafaları parçaya yapışık mı, havada mı. Kesim değerleri buna göre değişir."));
    m_dbRecipe = new QTableWidget(0, 4);
    m_dbRecipe->setHorizontalHeaderLabels({QStringLiteral("Paso"), QStringLiteral("Özellik"), QStringLiteral("Yüzey"), QStringLiteral("Kaba ofset")});
    m_dbRecipe->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_dbRecipe->setSelectionMode(QAbstractItemView::SingleSelection);
    m_dbRecipe->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_dbRecipe->verticalHeader()->hide();
    m_dbRecipe->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_dbRecipe->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_dbRecipe->setMinimumHeight(190);
    m_dbInfo = new QLabel;
    m_dbInfo->setWordWrap(true);
    auto *imp = new QPushButton(QStringLiteral("Veritabanını Aktar (.mdb)…"));
    df->addRow(imp);
    df->addRow(QStringLiteral("Tablo"), m_dbTable);
    df->addRow(QStringLiteral("Malzeme"), m_dbMat);
    df->addRow(QStringLiteral("Tel"), m_dbWire);
    df->addRow(QStringLiteral("Kalınlık"), m_dbThick);
    df->addRow(QStringLiteral("Kafalar"), m_dbHead);
    df->addRow(m_dbRecipe);
    df->addRow(m_dbInfo);
    cl->addWidget(db);

    auto *pg = new QGroupBox(QStringLiteral("Pasolar (1 = kaba, sonrakiler bitirme)"));
    auto *pl = new QVBoxLayout(pg);
    m_passes = new QTableWidget(0, 5);
    m_passes->setHorizontalHeaderLabels({QStringLiteral("C koşulu (ON OFF IP …)"), QStringLiteral("E"), QStringLiteral("F"), QStringLiteral("Ofset mm"), QStringLiteral("A °")});
    m_passes->horizontalHeaderItem(4)->setToolTip(QStringLiteral("Dik kesimde açı telafisi (derece). 0: yazılmaz. Örnek: 0.002 yazınca G42 G52 H000, A0.002, sonda A0.0 G40 G50."));
    m_passes->setFont(mono);
    m_passes->horizontalHeader()->setStretchLastSection(false);
    m_passes->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_passes->setMinimumHeight(150);
    pl->addWidget(m_passes);
    auto *pb = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("+ Paso"));
    auto *del = new QPushButton(QStringLiteral("− Paso"));
    pb->addWidget(add);
    pb->addWidget(del);
    pb->addStretch();
    pb->addWidget(new QLabel(QStringLiteral("Ofset düzeltmesi")));
    m_adj = dspin(-1, 1, 4, 0.001, QStringLiteral(" mm"));
    m_adj->setToolTip(QStringLiteral("Bütün kesim pasolarının ofsetine eklenir (tezgaha özel). Ör. tablo 0,162, tezgahta 0,145 kullanılıyorsa -0,017."));
    pb->addWidget(m_adj);
    pl->addLayout(pb);
    cl->addWidget(pg);

    m_sodick = new QGroupBox(QStringLiteral("Sodick"));
    auto *sf = new QFormLayout(m_sodick);
    m_c0 = new QLineEdit;
    m_c0->setFont(mono);
    m_c0->setToolTip(QStringLiteral("ON OFF IP HRP MAO SV V SF C PIK CTRL WK WT WS WP PC SK"));
    m_h0 = dspin(-9, 9, 4, 0.005, QStringLiteral(" mm"));
    m_tp = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_tn = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    sf->addRow(QStringLiteral("C000 (giriş)"), m_c0);
    sf->addRow(QStringLiteral("H000 giriş telafisi"), m_h0);
    sf->addRow(QStringLiteral("TP"), m_tp);
    sf->addRow(QStringLiteral("TN"), m_tn);
    m_planeInfo = new QLabel;
    m_planeInfo->setWordWrap(true);
    sf->addRow(m_planeInfo);
    m_sodickStyle = new QComboBox;
    m_sodickStyle->addItems({QStringLiteral("Eski örnek (N10, N20)"), QStringLiteral("Yeni (N1, N2)")});
    m_sodickStyle->setToolTip(QStringLiteral("İlki eski 34KLP2 programındaki gibi: G54 ve G00 X0 Y0 yazılır, satırlar onar artar.\n"
                                             "İkincisi par20.nc gibi: satırlar birer artar, G54 aşağıdaki ayara göre yazılır. C ve H satırları ikisinde aynıdır."));
    sf->addRow(QStringLiteral("Program biçimi"), m_sodickStyle);
    m_g54 = new QCheckBox(QStringLiteral("G54 yaz"));
    m_g54->setToolTip(QStringLiteral("Programın başında G90 ve T94'ten sonra G54 yazılır. Eski örnek biçiminde G54 hep vardır."));
    sf->addRow(m_g54);
    m_fig = new QCheckBox(QStringLiteral("Her göze FIG satırı"));
    m_fig->setToolTip(QStringLiteral("Her göz ve kesimden önce ( FIG-1  1ST ALL CIRCUMFERENCE) açıklaması yazılır. Hareketi değiştirmez."));
    sf->addRow(m_fig);
    connect(m_sodickStyle, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int i) { m_g54->setEnabled(i == 1); });
    m_corner = new QCheckBox(QStringLiteral("Köşe stratejisi (G104 / G105)"));
    m_corner->setToolTip(QStringLiteral("Kapalıyken koda hiçbir şey yazılmaz. Açınca bütün gözlerin kaba ve düşürme kesiminde H'den sonra G104 X yazılır, çıkıştan sonra G105 ile kapanır."));
    m_cornerX = dspin(0.1, 99, 2, 0.1, QString());
    sf->addRow(m_corner);
    sf->addRow(QStringLiteral("G104 X değeri"), m_cornerX);
    m_bsa = new QCheckBox(QStringLiteral("BSA (tel aşınma telafisi)"));
    m_bsa->setToolTip(QStringLiteral("Kapalıyken koda hiçbir şey yazılmaz. Açınca bütün gözlerin kaba ve düşürme kesiminde QAIC(2,1,..) ve G29, kesim bitince G149G249 yazılır."));
    m_aic = new QLineEdit;
    m_aic->setFont(mono);
    m_aic->setPlaceholderText(QStringLiteral("Koşul tablosundan gelir"));
    m_aic->setToolTip(QStringLiteral("QAIC(2,1, ..) içindeki 9 değer. Koşul tablosunda satır seçince dolar."));
    sf->addRow(m_bsa);
    sf->addRow(QStringLiteral("QAIC değerleri"), m_aic);
    m_dualFormat = new QComboBox;
    m_dualFormat->addItems({QStringLiteral("G141 / G142, iki yol \" : \" ile"), QStringLiteral("G74, X Y U V")});
    m_dualFormat->setToolTip(QStringLiteral("Üstü altı farklı kesimde programın yazılışı. İlki Sodick'in kendi programının (IntelliQvic) çıktısı gibidir."));
    sf->addRow(QStringLiteral("4 eksen yazılışı"), m_dualFormat);
    cl->addWidget(m_sodick);

    m_fx = new QGroupBox(QStringLiteral("Mitsubishi"));
    auto *ff = new QFormLayout(m_fx);
    m_z1 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_z2 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_z5 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_back = dspin(0, 20, 2, 0.1, QStringLiteral(" mm"));
    m_rate = dspin(0.1, 999, 2, 0.5, QStringLiteral(" mm²/dk"));
    ff->addRow(QStringLiteral("Z1 (alt kılavuz)"), m_z1);
    ff->addRow(QStringLiteral("Z2 (parça üstü)"), m_z2);
    ff->addRow(QStringLiteral("Z5 (üst kılavuz)"), m_z5);
    ff->addRow(QStringLiteral("Çıkışta geri çekme"), m_back);
    m_taperFormat = new QComboBox;
    m_taperFormat->addItems({QStringLiteral("A hareket satırında"), QStringLiteral("G51 / G52 A ayrı satırda")});
    m_taperFlip = new QCheckBox(QStringLiteral("Konik A işareti ters"));
    m_taperFlip->setToolTip(QStringLiteral("Denemede tel öbür yana yatarsa işaretle."));
    ff->addRow(QStringLiteral("Konik yazılışı"), m_taperFormat);
    ff->addRow(m_taperFlip);
    cl->addWidget(m_fx);
    auto *tmg = new QGroupBox(QStringLiteral("Süre tahmini"));
    auto *tmf = new QFormLayout(tmg);
    tmf->addRow(QStringLiteral("Kaba kesim hızı"), m_rate);
    cl->addWidget(tmg);
    cl->addStretch();
    auto *condScroll = new QScrollArea;
    condScroll->setWidget(condPage);
    condScroll->setWidgetResizable(true);
    condScroll->setFrameShape(QFrame::NoFrame);
    condScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (QComboBox *c : condPage->findChildren<QComboBox *>()) {
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(12);
        c->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    m_condPage = condScroll;
    tabs->addTab(condScroll, QStringLiteral("Koşullar"));
    root->addWidget(tabs);

    // ================= sağ: önizleme + NC =================
    auto *right = new QVBoxLayout;
    auto *split = m_split = new QSplitter(Qt::Vertical);
    m_preview = new WirePreview(m_drawing);
    m_ncPanel = new NcPanel;
    m_ncPanel->setSimple();
    m_text = m_ncPanel->view();
    connect(m_ncPanel->save(), &QPushButton::clicked, this, &WireDialog::saveNc);
    split->addWidget(m_preview);
    split->addWidget(m_ncPanel);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    right->addWidget(split, 1);
    m_timeline = new wireui::Timeline;
    right->addWidget(m_timeline);
    m_timeline->hide();
    connect(tabs, &QTabWidget::currentChanged, this, [this] { m_timeline->setVisible(m_stage == 1 && m_tabs->currentWidget() == m_orderPage); });
    m_info = new QLabel;
    m_info->setWordWrap(true);
    right->addWidget(m_info);
    auto *bb = new QDialogButtonBox;
    auto *save = bb->addButton(QStringLiteral("NC Kaydet…"), QDialogButtonBox::ActionRole);
    m_saveBtn = save;
    m_closeBtn = bb->addButton(QStringLiteral("Kapat"), QDialogButtonBox::RejectRole);
    connect(save, &QPushButton::clicked, this, &WireDialog::saveNc);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    right->addWidget(bb);
    root->addLayout(right, 1);

    loadSettings();
    if (m_name->text().isEmpty()) m_name->setText(m_drawing.name.isEmpty() ? QStringLiteral("FURCAM") : QFileInfo(m_drawing.name).baseName().toUpper());

    auto re = [this] { if (!m_loading) rebuild(); };
    // Birbirine bağlı kutular hesaptan önce eşitlenir
    connect(m_thick, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncThickness(true), syncLand(false), followThickness(); });
    for (QDoubleSpinBox *b : {m_tp, m_tn, m_z1, m_z2}) connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncThickness(false), syncLand(false), followThickness(); });
    connect(m_land, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncLand(false); });
    connect(m_landSide, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) syncLand(false); });
    connect(m_landTp, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) syncLand(true); });
    for (QDoubleSpinBox *b : {m_thick, m_landTp, m_startMax}) connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_startAuto, &QCheckBox::toggled, this, re);
    connect(m_startAuto, &QCheckBox::toggled, this, [this] { if (!m_loading) emit startRuleChanged(); });
    connect(m_startMax, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { if (!m_loading) emit startRuleChanged(); });
    connect(m_startPick, &QPushButton::toggled, m_preview, [this](bool on) { m_preview->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor); });
    connect(m_machine, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) machineChanged(); });
    for (QComboBox *c : {m_kind, m_dir, m_leadType, m_order, m_axes, m_uv, m_landSide, m_dualFormat, m_taperFormat, m_sodickStyle}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, re);
    connect(m_kind, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int k) { if (!m_loading) emit kindChanged(k); });
    for (QDoubleSpinBox *b : {m_taper, m_land, m_landGap}) connect(b, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_noCore, &QCheckBox::toggled, this, re);
    m_preview->onPick = [this](QPointF w, bool right, bool twice) { previewClick(w, right, twice); };
    for (QLineEdit *e : {m_name, m_c0, m_aic}) connect(e, &QLineEdit::textChanged, this, re);
    for (QDoubleSpinBox *sp : {m_cornerX, m_leadR, m_noCoreDia, m_noCoreStep, m_adj, m_lead, m_angle, m_h0, m_tp, m_tn, m_z1, m_z2, m_z5, m_back, m_rate})
        connect(sp, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    for (QCheckBox *c : {m_core, m_alt, m_taperFlip, m_tabs2, m_tabSkims, m_corner, m_bsa, m_g54, m_fig}) connect(c, &QCheckBox::toggled, this, re);
    connect(m_tabLen, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_dropOff, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_list, &QListWidget::itemChanged, this, re);
    // Elle yazılan değer tablodan ayrılır: kalınlık değişince üstüne yazılmaz
    const auto byHand = [this] {
        if (m_loading || !m_dbUsed) return;
        m_dbUsed = false;
        m_dbInfo->setText(QStringLiteral("Koşul elle değiştirildi. Tablodaki değerlere dönmek için bir satıra tıkla."));
    };
    connect(m_passes, &QTableWidget::itemChanged, this, byHand);
    connect(m_c0, &QLineEdit::textEdited, this, byHand);
    connect(m_h0, qOverload<double>(&QDoubleSpinBox::valueChanged), this, byHand);
    connect(m_passes, &QTableWidget::itemChanged, this, re);
    connect(add, &QPushButton::clicked, this, [this, byHand] {
        byHand();
        const int r = m_passes->rowCount();
        m_loading = true;
        m_passes->insertRow(r);
        for (int c = 0; c < 5; ++c) m_passes->setItem(r, c, new QTableWidgetItem(r > 0 && m_passes->item(r - 1, c) ? m_passes->item(r - 1, c)->text() : QString()));
        m_passes->setVerticalHeaderItem(r, new QTableWidgetItem(QString::number(r + 1)));
        m_loading = false;
        rebuild();
    });
    connect(del, &QPushButton::clicked, this, [this, byHand] {
        byHand();
        if (m_passes->rowCount() > 1) m_passes->removeRow(m_passes->rowCount() - 1);
        rebuild();
    });
    connect(imp, &QPushButton::clicked, this, &WireDialog::importDb);
    // Malzeme, tel, kalınlık ya da kafa değişince kesim değerleri hemen değişir
    connect(m_dbRecipe, &QTableWidget::itemSelectionChanged, this, [this] { if (!m_loading) applyDbRecipe(); });
    connect(m_dbRecipe, &QTableWidget::itemClicked, this, [this] { if (!m_loading && !m_dbUsed) applyDbRecipe(); });
    connect(m_dbTable, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(1), applyDbRecipe(); });
    connect(m_dbMat, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(2), applyDbRecipe(); });
    connect(m_dbWire, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(3), applyDbRecipe(); });
    connect(m_dbThick, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(4), applyDbRecipe(); });
    connect(m_dbHead, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) fillDbCombos(5), applyDbRecipe(); });
    m_sodick->setVisible(m_machine->currentIndex() == 0);
    m_fx->setVisible(m_machine->currentIndex() == 1);
    updatePassColumns();
    loadDb();
    rebuild();
    if (qEnvironmentVariableIsSet("FURCAM_WIRETAB")) {  // ekran görüntüsü: Koşullar sekmesi + reçete uygula
        tabs->setCurrentIndex(qEnvironmentVariableIntValue("FURCAM_WIRETAB"));
        if (!m_db.empty()) applyDbRecipe();
    }
}

void WireDialog::setStage(int stage) {
    m_stage = stage;
    m_timeline->setVisible(stage == 1 && m_tabs->currentWidget() == m_orderPage);
    m_tabs->setVisible(stage == 1);
    m_ncPanel->setVisible(stage == 2);
    m_saveBtn->setVisible(stage == 1);
    m_split->setOrientation(stage == 2 ? Qt::Horizontal : Qt::Vertical);
    if (stage == 2) m_split->setSizes({m_split->width() / 2, m_split->width() / 2});
}
void WireDialog::setKind(int kind) {
    const bool own = cardsToSelection([kind](wire::ContourSettings &c) { c.kind = wire::CutKind(kind); });
    if (!own) m_kind->setCurrentIndex(kind);
}
QString WireDialog::programName() const { return m_name->text().trimmed(); }
void WireDialog::setAxes(int mode) {
    const bool own = cardsToSelection([mode](wire::ContourSettings &c) { c.axes = wire::Axes(mode); });
    if (own) return;
    m_axes->setCurrentIndex(mode);
    if (mode == 1 || mode == 3) showGeneral();  // açı ve TP kutuları orada
}
void WireDialog::setMachine(int machine) { m_machine->setCurrentIndex(machine); }
void WireDialog::showGeneral() {
    for (int i = 0; i < m_tabs->count(); ++i)
        if (m_tabs->tabText(i) == QStringLiteral("Genel")) m_tabs->setCurrentIndex(i);
}
void WireDialog::showConditions() { m_tabs->setCurrentWidget(m_condPage); }
void WireDialog::showSodick() {
    showConditions();
    if (auto *a = qobject_cast<QScrollArea *>(m_condPage)) QCoreApplication::processEvents(), a->ensureWidgetVisible(m_corner, 0, 200);
}
void WireDialog::showOrder() { m_tabs->setCurrentWidget(m_orderPage); }
void WireDialog::showContours() { m_tabs->setCurrentWidget(m_contourPage); }

// ---------------- kontura özel ayar, delikler, sıra ----------------

void WireDialog::setOwn(const std::vector<int> &items, const std::function<void(wire::ContourSettings &)> &change) {
    const wire::Settings s = settings();
    for (int i : items) {
        wire::ContourSettings c = wire::settingsFor(s, i);
        change(c);
        m_own[i] = c;
    }
    rebuild();
}

// Kesim kartları: Konturlar sekmesinde seçim varsa yalnız seçilenlere
bool WireDialog::cardsToSelection(const std::function<void(wire::ContourSettings &)> &change) {
    if (m_stage != 1 || m_tabs->currentWidget() != m_contourPage) return false;
    const std::vector<int> sel = m_tree->selected();
    if (sel.empty()) return false;
    setOwn(sel, change);
    return true;
}

void WireDialog::editContours(std::vector<int> items) {
    if (items.empty()) items = m_tree->selected();
    if (items.empty()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Önce listeden ya da önizlemeden bir kontur seç."));
        return;
    }
    const bool own = std::any_of(items.begin(), items.end(), [this](int i) { return m_own.count(i) > 0; });
    wireui::ContourDialog d(m_drawing, items, settings(), m_db, m_dbTable->currentText(), own, this);
    const int r = d.exec();
    if (r == wireui::ContourDialog::Cancel) return;
    if (r == wireui::ContourDialog::UseProgram) {
        for (int i : items) m_own.erase(i);
    } else {
        if (r == wireui::ContourDialog::ApplySimilar) items = wireui::similar(m_drawing, items.front(), cutItems());
        const wire::ContourSettings c = d.value();
        for (int i : items) m_own[i] = c;
    }
    rebuild();
}

void WireDialog::editHoles() {
    if (m_cuts.empty()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Önce kesilecek konturları seç."));
        return;
    }
    wireui::HolesDialog d(m_drawing, m_cuts, m_starts, m_holeDia, this);
    if (d.exec() != QDialog::Accepted) return;
    m_starts = d.starts();
    m_holeDia = d.diameter();
    rebuild();
}

void WireDialog::orderPreset(int preset) {
    m_loading = true;
    if (preset == 2) {
        m_order->setCurrentIndex(0);
        m_manual.clear();
        for (auto &p : m_phaseOrder) p.clear();
    } else {
        m_sequence = preset == 0 ? wire::Sequence::Phases : wire::Sequence::ByContour;
        m_tabs2->setChecked(preset == 0);
        for (auto &[i, c] : m_own) c.tabs = preset == 0;
    }
    m_loading = false;
    rebuild();
}

void WireDialog::setClamps(const std::vector<wire::Clamp> &c, double headDia, double headGap) {
    m_clamps = c;
    m_headDia = headDia;
    m_headGap = headGap;
    rebuild();
}

void WireDialog::setStarts(const std::map<int, QPointF> &starts, double dia) {
    for (const auto &[i, p] : starts) m_starts[i] = p;
    if (dia > 0) m_holeDia = dia;
    rebuild();
}

void WireDialog::setThickness(double mm) { m_thick->setValue(mm); }
void WireDialog::setLandTp(double mm) { m_landTp->setValue(mm); }
void WireDialog::armStartPick() { m_startPick->setChecked(true); }

void WireDialog::moveDrawing(QPointF by) {
    for (auto &[i, p] : m_starts) p += by;
    for (wire::Clamp &c : m_clamps) c.at += by;
    m_zero += by;
    rebuild();
}

double WireDialog::startHoleMax() const { return m_startAuto->isChecked() ? m_startMax->value() : 0; }

// Ağız boyu ile açının başladığı yer aynı şeydir: biri değişince öbürü
void WireDialog::syncLand(bool fromTp) {
    const bool old = m_loading;
    m_loading = true;
    const bool bottom = m_landSide->currentIndex() == 1;
    const double h = m_thick->value();
    if (fromTp) m_land->setValue(bottom ? m_landTp->value() : h - m_landTp->value());
    m_landTp->setValue(bottom ? m_land->value() : std::max(0.0, h - m_land->value()));
    m_loading = old;
}

double WireDialog::planesThickness() const { return m_machine->currentIndex() == 0 ? std::fabs(m_tp->value() - m_tn->value()) : m_z2->value() - m_z1->value(); }

// Mitsubishi'de Z1 / Z2, Sodick'te dik ve 4 eksen kesimde TP / TN parçanın iki yüzüdür.
// Sodick'te konik ve ağızlı kesimde TP ölçü düzlemidir, kalınlıktan ayrı durur.
void WireDialog::syncThickness(bool fromThickness) {
    const bool sod = m_machine->currentIndex() == 0;
    const int axes = m_axes->currentIndex();
    if (sod && (axes == 1 || axes == 3)) return;
    const bool old = m_loading;
    m_loading = true;
    if (!fromThickness) {
        if (const double h = planesThickness(); h > 0.5) m_thick->setValue(h);
    } else if (sod) {
        QDoubleSpinBox *hi = m_tp->value() >= m_tn->value() ? m_tp : m_tn, *lo = hi == m_tp ? m_tn : m_tp;
        hi->setValue(lo->value() + m_thick->value());
    } else {
        const double gap = std::max(0.0, m_z5->value() - m_z2->value());
        m_z2->setValue(m_z1->value() + m_thick->value());
        m_z5->setValue(m_z2->value() + gap);
    }
    m_loading = old;
}

void WireDialog::previewClick(QPointF w, bool right, bool twice) {
    if (m_startPick->isChecked()) {
        m_startPick->setChecked(false);
        pickStart(w, right);
        return;
    }
    const int i = wireui::contourAt(m_drawing, cutItems(), w, m_preview->scale() > 0 ? 9 / m_preview->scale() : 1);
    if (m_stage != 1 || (m_tabs->currentWidget() != m_contourPage && m_tabs->currentWidget() != m_orderPage)) {
        m_preview->setHighlight(i < 0 ? std::vector<int>{} : std::vector<int>{i});
        return;
    }
    if (i < 0) {
        m_tree->clearSelection();
        m_preview->setHighlight({});
        return;
    }
    m_tree->selectItem(i);
    m_preview->setHighlight({i});
    if (twice) QMetaObject::invokeMethod(this, [this, i] { editContours({i}); }, Qt::QueuedConnection);
}

void WireDialog::setEmbedded() {
    setWindowFlags(Qt::Widget);
    if (m_listGroup) m_listGroup->hide();
    if (m_closeBtn) m_closeBtn->hide();
    // liste gizlenince Genel sekmesinin altı boş kalmasın
    if (auto *v = qobject_cast<QVBoxLayout *>(m_listGroup ? m_listGroup->parentWidget()->layout() : nullptr)) v->addStretch(1);
}

void WireDialog::setCutItems(const std::vector<int> &items) {
    const bool old = m_loading;
    m_loading = true;
    for (int r = 0; r < m_list->count(); ++r) {
        QListWidgetItem *it = m_list->item(r);
        if (!(it->flags() & Qt::ItemIsUserCheckable)) continue;
        const int idx = it->data(Qt::UserRole).toInt();
        it->setCheckState(std::find(items.begin(), items.end(), idx) != items.end() ? Qt::Checked : Qt::Unchecked);
    }
    m_loading = old;
    rebuild();
}

std::vector<int> WireDialog::cutItems() const {
    std::vector<int> out;
    for (int r = 0; r < m_list->count(); ++r)
        if (m_list->item(r)->checkState() == Qt::Checked) out.push_back(m_list->item(r)->data(Qt::UserRole).toInt());
    return out;
}

void WireDialog::setHighlight(const std::vector<int> &items) { m_preview->setHighlight(items); }

std::vector<int> WireDialog::selectedContours() const { return m_tree->selected(); }

int WireDialog::cutKind() const { return m_kind->currentIndex(); }

void WireDialog::setPartHeight(double h, bool hasUpper) {
    m_height = h;
    m_loading = true;
    if (h > 0) m_thick->setValue(h);
    if (hasUpper) m_axes->setCurrentIndex(2);
    else if (m_axes->currentIndex() == 2) m_axes->setCurrentIndex(0);  // üst profil yok: XYUV anlamsız
    m_loading = false;
    followThickness();  // koşul tablosundaki kalınlık da modeli izler
    syncLand(false);
    rebuild();
}

void WireDialog::updatePassColumns() {
    const bool sod = m_machine->currentIndex() == 0;
    m_passes->setColumnHidden(0, !sod);
    m_passes->setColumnHidden(1, sod);
    m_passes->setColumnHidden(2, sod);
    m_passes->setColumnHidden(4, !sod);
    m_passes->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    if (!sod) {
        m_passes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        m_passes->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
        m_passes->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    } else {
        m_passes->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
        m_passes->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
        m_passes->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    }
}

void WireDialog::setPasses(const wire::Settings &s) {
    const bool old = m_loading;
    m_loading = true;
    m_passes->setRowCount(0);
    auto row = [&](const QString &c, int e, double f, double off, double tilt) {
        const int r = m_passes->rowCount();
        m_passes->insertRow(r);
        m_passes->setVerticalHeaderItem(r, new QTableWidgetItem(QString::number(r + 1)));
        m_passes->setItem(r, 0, new QTableWidgetItem(c));
        m_passes->setItem(r, 1, new QTableWidgetItem(QString::number(e)));
        m_passes->setItem(r, 2, new QTableWidgetItem(QString::number(f, 'g', 6)));
        m_passes->setItem(r, 3, new QTableWidgetItem(QString::number(off, 'f', 4)));
        m_passes->setItem(r, 4, new QTableWidgetItem(QString::number(tilt, 'g', 6)));
    };
    row(s.condCut, s.eCode, s.feed, s.offCut, s.tiltCut);
    for (const wire::Pass &p : s.skims) row(p.cond, p.e, p.feed, p.off, p.tilt);
    m_loading = old;
}

wire::Settings WireDialog::settings() const {
    wire::Settings s = wire::defaults(wire::Machine(m_machine->currentIndex()));
    s.programName = m_name->text().trimmed().isEmpty() ? QStringLiteral("FURCAM") : m_name->text().trimmed();
    s.kind = wire::CutKind(m_kind->currentIndex());
    s.cw = m_dir->currentIndex() == 0;
    s.leadLen = m_lead->value();
    s.entryAngle = m_angle->value();
    s.stopForCore = m_core->isChecked();
    s.offAdjust = m_adj->value();
    s.leadArc = m_leadType->currentIndex() == 1;
    s.leadArcR = m_leadR->value();
    s.order = m_order->currentIndex();
    s.noCore = m_noCore->isChecked();
    s.noCoreMaxDia = m_noCoreDia->value();
    s.noCoreStep = m_noCoreStep->value();
    s.tabs = m_tabs2->isChecked();
    s.tabLen = m_tabLen->value();
    s.tabSkims = m_tabSkims->isChecked();
    s.dropOff = m_dropOff->value() < -1e-9 ? -1 : m_dropOff->value();
    s.axes = wire::Axes(m_axes->currentIndex());
    s.taperAngle = m_taper->value();
    s.landLen = m_land->value();
    s.landGap = m_landGap->value();
    s.landBottom = m_landSide->currentIndex() == 1;
    s.uvMode = m_uv->currentIndex();
    s.partHeight = s.axes == wire::Axes::Xyuv && m_height > 0 ? m_height : m_thick->value();
    s.alternate = m_alt->isChecked();
    s.dualFormat = m_dualFormat->currentIndex();
    s.taperFormat = m_taperFormat->currentIndex();
    s.sodickStyle = m_sodickStyle->currentIndex();
    s.bsa = m_bsa->isChecked();
    s.g54 = m_g54->isChecked();
    s.figNotes = m_fig->isChecked();
    s.aic = m_aic->text().simplified();
    s.corner = m_corner->isChecked() ? m_cornerX->value() : 0;
    s.taperFlip = m_taperFlip->isChecked();
    s.areaRate = m_rate->value();
    s.holeDia = m_holeDia;
    s.clamps = m_clamps;
    s.headDia = m_headDia;
    s.headGap = m_headGap;
    s.sequence = m_sequence;
    s.manual = m_manual;
    s.phaseOrder = m_phaseOrder;
    s.own = m_own;
    auto txt = [&](int r, int c) { return m_passes->item(r, c) ? m_passes->item(r, c)->text().trimmed() : QString(); };
    auto dbl = [&](int r, int c) { return QLocale::c().toDouble(txt(r, c).replace(QLatin1Char(','), QLatin1Char('.'))); };
    for (int r = 0; r < m_passes->rowCount(); ++r) {
        wire::Pass p;
        p.cond = txt(r, 0);
        p.e = txt(r, 1).toInt();
        p.feed = dbl(r, 2);
        p.off = dbl(r, 3);
        p.tilt = dbl(r, 4);
        if (r == 0) {
            s.condCut = p.cond;
            s.eCode = p.e;
            s.feed = p.feed;
            s.offCut = p.off;
            s.tiltCut = p.tilt;
        } else {
            s.skims.push_back(p);
        }
    }
    if (s.machine == wire::Machine::Sodick) {
        s.condApproach = m_c0->text();
        s.offApproach = m_h0->value();
        s.tp = m_tp->value();
        s.tn = m_tn->value();
    } else {
        s.z1 = m_z1->value();
        s.z2 = m_z2->value();
        s.z5 = m_z5->value();
        s.exitBack = m_back->value();
    }
    wire::setStepPlanes(s);
    return s;
}

namespace {
QString key(int machine, const char *k) { return QStringLiteral("%1/%2").arg(machine == 0 ? QStringLiteral("sodick") : QStringLiteral("fx"), QLatin1String(k)); }
}  // namespace

void WireDialog::loadSettings() {
    m_loading = true;
    QSettings q;
    q.beginGroup(QStringLiteral("wire"));
    const int mc = q.value(QStringLiteral("machine"), 0).toInt();
    const wire::Settings d = wire::defaults(wire::Machine(mc));
    m_machine->setCurrentIndex(mc);
    m_kind->setCurrentIndex(q.value(QStringLiteral("kind"), 0).toInt());
    m_dir->setCurrentIndex(q.value(key(mc, "cw"), d.cw).toBool() ? 0 : 1);
    m_lead->setValue(q.value(QStringLiteral("lead"), d.leadLen).toDouble());
    m_angle->setValue(q.value(QStringLiteral("angle"), d.entryAngle).toDouble());
    m_core->setChecked(q.value(QStringLiteral("core"), true).toBool());
    // Ofsetler tablodan aynen alınır (Furkan); düzeltme varsayılanı 0
    m_adj->setValue(q.value(key(mc, "adj"), 0.0).toDouble());
    m_leadType->setCurrentIndex(q.value(QStringLiteral("leadArc"), false).toBool() ? 1 : 0);
    m_leadR->setValue(q.value(QStringLiteral("leadR"), d.leadArcR).toDouble());
    m_order->setCurrentIndex(q.value(QStringLiteral("order"), 0).toInt());
    m_noCore->setChecked(q.value(QStringLiteral("noCore"), false).toBool());
    m_noCoreDia->setValue(q.value(QStringLiteral("noCoreDia"), d.noCoreMaxDia).toDouble());
    m_noCoreStep->setValue(q.value(QStringLiteral("noCoreStep"), d.noCoreStep).toDouble());
    if (m_order->currentIndex() == 3 && m_manual.empty()) m_order->setCurrentIndex(0);  // elle sıra çizime özeldir
    m_alt->setChecked(q.value(QStringLiteral("alternate"), false).toBool());
    m_dualFormat->setCurrentIndex(q.value(QStringLiteral("dualYazim"), 1).toInt());
    m_taperFormat->setCurrentIndex(q.value(QStringLiteral("taperFormat"), 0).toInt());
    m_taperFlip->setChecked(q.value(QStringLiteral("taperFlip"), false).toBool());
    m_sodickStyle->setCurrentIndex(q.value(QStringLiteral("sodickStyle"), 1).toInt());
    m_fig->setChecked(q.value(QStringLiteral("figNotes"), true).toBool());
    m_g54->setChecked(q.value(QStringLiteral("g54"), true).toBool());
    m_bsa->setChecked(false);  // BSA ve köşe her yeni işte kapalı başlar; açıksa projede saklanır
    m_aic->setText(q.value(QStringLiteral("aic")).toString());
    m_corner->setChecked(false);
    m_cornerX->setValue(q.value(QStringLiteral("cornerX"), 1.0).toDouble());
    m_holeDia = q.value(QStringLiteral("holeDia"), d.holeDia).toDouble();
    m_headDia = q.value(key(mc, "headDia"), d.headDia).toDouble();
    m_sequence = wire::Sequence(q.value(QStringLiteral("sequence"), 0).toInt());
    m_tabs2->setChecked(q.value(QStringLiteral("tabs"), false).toBool());
    m_tabLen->setValue(q.value(QStringLiteral("tabLen"), d.tabLen).toDouble());
    m_tabSkims->setChecked(q.value(QStringLiteral("tabSkims"), d.tabSkims).toBool());
    m_dropOff->setValue(q.value(QStringLiteral("dropOff"), d.dropOff).toDouble());
    m_axes->setCurrentIndex(q.value(QStringLiteral("axes"), 0).toInt());
    m_taper->setValue(q.value(QStringLiteral("taper"), d.taperAngle).toDouble());
    m_uv->setCurrentIndex(q.value(QStringLiteral("uv"), 0).toInt());
    m_landGap->setValue(q.value(QStringLiteral("landGap"), d.landGap).toDouble());
    m_land->setValue(q.value(QStringLiteral("land"), d.landLen).toDouble());
    m_landSide->setCurrentIndex(q.value(QStringLiteral("landSide"), 0).toInt());
    const wire::Settings ds = wire::defaults(wire::Machine::Sodick), dm = wire::defaults(wire::Machine::MitsubishiFx);
    m_c0->setText(q.value(QStringLiteral("c0"), ds.condApproach).toString());
    m_h0->setValue(q.value(QStringLiteral("h0"), ds.offApproach).toDouble());
    m_tp->setValue(q.value(QStringLiteral("tp"), ds.tp).toDouble());
    m_tn->setValue(q.value(QStringLiteral("tn"), ds.tn).toDouble());
    m_z1->setValue(q.value(QStringLiteral("z1"), dm.z1).toDouble());
    m_z2->setValue(q.value(QStringLiteral("z2"), dm.z2).toDouble());
    m_z5->setValue(q.value(QStringLiteral("z5"), dm.z5).toDouble());
    m_back->setValue(q.value(QStringLiteral("back"), dm.exitBack).toDouble());
    m_startAuto->setChecked(q.value(QStringLiteral("startAuto"), true).toBool());
    m_startMax->setValue(q.value(QStringLiteral("startMax"), 1.0).toDouble());
    {
        const double h = planesThickness() > 0.5 ? planesThickness() : 20;
        const bool own = mc == 0 && (m_axes->currentIndex() == 1 || m_axes->currentIndex() == 3);  // TP kalınlık değil
        m_thick->setValue(m_height > 0 ? m_height : own ? q.value(QStringLiteral("thick"), h).toDouble() : h);
        syncLand(false);
    }
    m_rate->setValue(q.value(mc == 1 ? QStringLiteral("rate") : QStringLiteral("sodick/rate"), d.areaRate).toDouble());
    // Pasolar: "koşul|E|F|ofset" listesi, tezgaha göre ayrı
    wire::Settings ps = d;
    const QStringList rows = q.value(key(mc, "passes")).toStringList();
    if (!rows.isEmpty()) {
        ps.skims.clear();
        for (int i = 0; i < rows.size(); ++i) {
            const QStringList f = rows[i].split(QLatin1Char('|'));
            if (f.size() < 4) continue;
            wire::Pass p{f[0], f[1].toInt(), f[2].toDouble(), f[3].toDouble(), f.value(4).toDouble()};
            if (i == 0) {
                ps.condCut = p.cond;
                ps.eCode = p.e;
                ps.feed = p.feed;
                ps.offCut = p.off;
                ps.tiltCut = p.tilt;
            } else {
                ps.skims.push_back(p);
            }
        }
    }
    setPasses(ps);
    m_loading = false;
}

void WireDialog::saveSettings() {
    QSettings q;
    q.beginGroup(QStringLiteral("wire"));
    const int mc = m_machine->currentIndex();
    q.setValue(QStringLiteral("machine"), mc);
    q.setValue(QStringLiteral("kind"), m_kind->currentIndex());
    q.setValue(key(mc, "cw"), m_dir->currentIndex() == 0);
    q.setValue(QStringLiteral("lead"), m_lead->value());
    q.setValue(QStringLiteral("angle"), m_angle->value());
    q.setValue(QStringLiteral("core"), m_core->isChecked());
    q.setValue(key(mc, "adj"), m_adj->value());
    q.setValue(QStringLiteral("leadArc"), m_leadType->currentIndex() == 1);
    q.setValue(QStringLiteral("leadR"), m_leadR->value());
    q.setValue(QStringLiteral("order"), m_order->currentIndex());
    q.setValue(QStringLiteral("noCore"), m_noCore->isChecked());
    q.setValue(QStringLiteral("noCoreDia"), m_noCoreDia->value());
    q.setValue(QStringLiteral("noCoreStep"), m_noCoreStep->value());
    q.setValue(QStringLiteral("tabs"), m_tabs2->isChecked());
    q.setValue(QStringLiteral("tabLen"), m_tabLen->value());
    q.setValue(QStringLiteral("tabSkims"), m_tabSkims->isChecked());
    q.setValue(QStringLiteral("dropOff"), m_dropOff->value());
    q.setValue(QStringLiteral("axes"), m_axes->currentIndex());
    q.setValue(QStringLiteral("taper"), m_taper->value());
    q.setValue(QStringLiteral("land"), m_land->value());
    q.setValue(QStringLiteral("landGap"), m_landGap->value());
    q.setValue(QStringLiteral("g54"), m_g54->isChecked());
    q.setValue(QStringLiteral("figNotes"), m_fig->isChecked());
    q.setValue(QStringLiteral("landSide"), m_landSide->currentIndex());
    q.setValue(QStringLiteral("thick"), m_thick->value());
    q.setValue(QStringLiteral("startAuto"), m_startAuto->isChecked());
    q.setValue(QStringLiteral("startMax"), m_startMax->value());
    q.setValue(QStringLiteral("uv"), m_uv->currentIndex());
    q.setValue(QStringLiteral("c0"), m_c0->text());
    q.setValue(QStringLiteral("h0"), m_h0->value());
    q.setValue(QStringLiteral("tp"), m_tp->value());
    q.setValue(QStringLiteral("tn"), m_tn->value());
    q.setValue(QStringLiteral("z1"), m_z1->value());
    q.setValue(QStringLiteral("z2"), m_z2->value());
    q.setValue(QStringLiteral("z5"), m_z5->value());
    q.setValue(QStringLiteral("back"), m_back->value());
    q.setValue(mc == 1 ? QStringLiteral("rate") : QStringLiteral("sodick/rate"), m_rate->value());
    q.setValue(QStringLiteral("alternate"), m_alt->isChecked());
    q.setValue(QStringLiteral("dualYazim"), m_dualFormat->currentIndex());
    q.setValue(QStringLiteral("taperFormat"), m_taperFormat->currentIndex());
    q.setValue(QStringLiteral("taperFlip"), m_taperFlip->isChecked());
    q.setValue(QStringLiteral("sodickStyle"), m_sodickStyle->currentIndex());
    q.setValue(QStringLiteral("aic"), m_aic->text());
    q.setValue(QStringLiteral("cornerX"), m_cornerX->value());
    q.setValue(QStringLiteral("holeDia"), m_holeDia);
    q.setValue(key(mc, "headDia"), m_headDia);
    q.setValue(QStringLiteral("sequence"), int(m_sequence));
    const wire::Settings s = settings();
    QStringList rows;
    rows << QStringLiteral("%1|%2|%3|%4|%5").arg(s.condCut).arg(s.eCode).arg(s.feed, 0, 'g', 8).arg(s.offCut, 0, 'g', 8).arg(s.tiltCut, 0, 'g', 8);
    for (const wire::Pass &p : s.skims) rows << QStringLiteral("%1|%2|%3|%4|%5").arg(p.cond).arg(p.e).arg(p.feed, 0, 'g', 8).arg(p.off, 0, 'g', 8).arg(p.tilt, 0, 'g', 8);
    q.setValue(key(mc, "passes"), rows);
    q.setValue(key(mc, "dbPick"), QStringList{m_dbPick.mat, m_dbPick.wire, m_dbPick.water, QString::number(m_dbPick.head), QString::number(m_dbPick.cuts), m_dbUsed ? QStringLiteral("1") : QStringLiteral("0")});
}

QJsonObject WireDialog::state() const {
    const wire::Settings s = settings();
    QJsonObject o{{"machine", m_machine->currentIndex()}, {"name", m_name->text()}, {"kind", m_kind->currentIndex()}, {"dir", m_dir->currentIndex()},
                  {"lead", m_lead->value()}, {"angle", m_angle->value()}, {"core", m_core->isChecked()}, {"adj", m_adj->value()},
                  {"leadType", m_leadType->currentIndex()}, {"leadR", m_leadR->value()}, {"order", m_order->currentIndex()},
                  {"noCore", m_noCore->isChecked()}, {"noCoreDia", m_noCoreDia->value()}, {"noCoreStep", m_noCoreStep->value()},
                  {"axes", m_axes->currentIndex()}, {"taper", m_taper->value()}, {"land", m_land->value()}, {"landSide", m_landSide->currentIndex()}, {"uv", m_uv->currentIndex()}, {"height", m_height},
                  {"tabs", m_tabs2->isChecked()}, {"tabLen", m_tabLen->value()}, {"tabSkims", m_tabSkims->isChecked()}, {"dropOff", m_dropOff->value()},
                  {"c0", m_c0->text()}, {"h0", m_h0->value()}, {"tp", m_tp->value()}, {"tn", m_tn->value()},
                  {"z1", m_z1->value()}, {"z2", m_z2->value()}, {"z5", m_z5->value()}, {"back", m_back->value()}, {"rate", m_rate->value()}};
    QJsonArray passes{QJsonObject{{"cond", s.condCut}, {"e", s.eCode}, {"f", s.feed}, {"off", s.offCut}, {"a", s.tiltCut}}};
    for (const wire::Pass &p : s.skims) passes.append(QJsonObject{{"cond", p.cond}, {"e", p.e}, {"f", p.feed}, {"off", p.off}, {"a", p.tilt}});
    o["passes"] = passes;
    QJsonArray items, starts;
    for (int i : cutItems()) items.append(i);
    for (const auto &[i, p] : m_starts) starts.append(QJsonArray{i, p.x(), p.y()});
    o["thick"] = m_thick->value();
    o["zero"] = QJsonArray{m_zero.x(), m_zero.y()};
    o["startAuto"] = m_startAuto->isChecked();
    o["startMax"] = m_startMax->value();
    o["alternate"] = m_alt->isChecked();
    o["dualFormat"] = m_dualFormat->currentIndex();
    o["taperFormat"] = m_taperFormat->currentIndex();
    o["taperFlip"] = m_taperFlip->isChecked();
    o["sodickStyle"] = m_sodickStyle->currentIndex();
    o["landGap"] = m_landGap->value();
    o["g54"] = m_g54->isChecked();
    o["figNotes"] = m_fig->isChecked();
    o["bsa"] = m_bsa->isChecked();
    o["aic"] = m_aic->text();
    o["corner"] = m_corner->isChecked();
    o["cornerX"] = m_cornerX->value();
    o["db"] = QJsonObject{{"table", m_dbPick.table}, {"mat", m_dbPick.mat}, {"wire", m_dbPick.wire}, {"thick", m_dbPick.thick}, {"head", m_dbPick.head},
                          {"cuts", m_dbPick.cuts}, {"water", m_dbPick.water}, {"used", m_dbUsed}};
    o["holeDia"] = m_holeDia;
    o["sequence"] = int(m_sequence);
    o["headDia"] = m_headDia;
    o["headGap"] = m_headGap;
    QJsonArray clamps;
    for (const wire::Clamp &c : m_clamps) clamps.append(QJsonArray{c.at.x(), c.at.y(), c.w, c.d, c.h, c.below ? 1 : 0});
    o["clamps"] = clamps;
    const auto list = [](const std::vector<int> &v) {
        QJsonArray a;
        for (int i : v) a.append(i);
        return a;
    };
    o["manual"] = list(m_manual);
    o["phaseOrder"] = QJsonArray{list(m_phaseOrder[0]), list(m_phaseOrder[1]), list(m_phaseOrder[2])};
    QJsonArray own;
    for (const auto &[i, c] : m_own) own.append(QJsonObject{{"item", i}, {"set", wire::contourToJson(c)}});
    o["own"] = own;
    o["items"] = items;
    o["starts"] = starts;
    return o;
}

void WireDialog::restoreState(const QJsonObject &o) {
    m_loading = true;
    auto combo = [&](QComboBox *c, const char *k) { if (o.contains(QLatin1String(k))) c->setCurrentIndex(std::clamp(o.value(QLatin1String(k)).toInt(), 0, c->count() - 1)); };
    auto num = [&](QDoubleSpinBox *b, const char *k) { if (o.contains(QLatin1String(k))) b->setValue(o.value(QLatin1String(k)).toDouble()); };
    combo(m_machine, "machine");
    const int mc = m_machine->currentIndex();
    m_sodick->setVisible(mc == 0);
    m_fx->setVisible(mc == 1);
    updatePassColumns();
    loadDb();
    m_loading = true;
    m_name->setText(o.value("name").toString());
    combo(m_kind, "kind"); combo(m_dir, "dir"); combo(m_leadType, "leadType"); combo(m_order, "order"); combo(m_axes, "axes"); combo(m_uv, "uv"); combo(m_landSide, "landSide");
    num(m_lead, "lead"); num(m_angle, "angle"); num(m_adj, "adj"); num(m_leadR, "leadR"); num(m_noCoreDia, "noCoreDia"); num(m_noCoreStep, "noCoreStep");
    num(m_taper, "taper"); num(m_land, "land"); num(m_h0, "h0"); num(m_tp, "tp"); num(m_tn, "tn"); num(m_z1, "z1"); num(m_z2, "z2"); num(m_z5, "z5"); num(m_back, "back"); num(m_rate, "rate");
    m_core->setChecked(o.value("core").toBool(true));
    m_noCore->setChecked(o.value("noCore").toBool());
    m_tabs2->setChecked(o.value("tabs").toBool());
    num(m_tabLen, "tabLen");
    m_tabSkims->setChecked(o.value("tabSkims").toBool(true));
    m_dropOff->setValue(o.value("dropOff").toDouble(-1));
    if (o.contains("c0")) m_c0->setText(o.value("c0").toString());
    m_height = o.value("height").toDouble();
    m_thick->setValue(o.contains("thick") ? o.value("thick").toDouble() : m_height > 0 ? m_height : planesThickness() > 0.5 ? planesThickness() : 20);
    syncLand(false);
    m_startAuto->setChecked(o.value("startAuto").toBool());  // eski projede küçük daireler kesiliyordu
    num(m_startMax, "startMax");
    m_drawnDia = -1;
    m_zero = QPointF(o.value("zero").toArray().at(0).toDouble(), o.value("zero").toArray().at(1).toDouble());
    m_startPick->setChecked(false);
    const QJsonArray passes = o.value("passes").toArray();
    if (!passes.isEmpty()) {
        wire::Settings s = settings();
        s.skims.clear();
        for (int i = 0; i < passes.size(); ++i) {
            const QJsonObject p = passes[i].toObject();
            const wire::Pass w{p.value("cond").toString(), p.value("e").toInt(), p.value("f").toDouble(), p.value("off").toDouble(), p.value("a").toDouble()};
            if (i == 0) {
                s.condCut = w.cond;
                s.eCode = w.e;
                s.feed = w.feed;
                s.offCut = w.off;
                s.tiltCut = w.tilt;
            } else {
                s.skims.push_back(w);
            }
        }
        setPasses(s);
    }
    // Eski projelerde bu alanlar yok: varsayılana döner
    m_alt->setChecked(o.value("alternate").toBool());
    combo(m_dualFormat, "dualFormat"); combo(m_taperFormat, "taperFormat");
    if (o.contains("taperFlip")) m_taperFlip->setChecked(o.value("taperFlip").toBool());
    m_landGap->setValue(o.value("landGap").toDouble(0.05));
    m_fig->setChecked(o.value("figNotes").toBool(true));
    m_g54->setChecked(o.value("g54").toBool(true));
    m_bsa->setChecked(o.value("bsa").toBool());
    m_aic->setText(o.value("aic").toString());
    m_corner->setChecked(o.value("corner").toBool());
    num(m_cornerX, "cornerX");
    m_sodickStyle->setCurrentIndex(std::clamp(o.value("sodickStyle").toInt(1), 0, 1));
    {
        const QJsonObject b = o.value("db").toObject();
        m_dbUsed = b.value("used").toBool();
        if (!b.value("mat").toString().isEmpty()) {
            m_dbPick = {b.value("table").toString(), b.value("mat").toString(), b.value("wire").toString(), b.value("water").toString(), b.value("thick").toDouble(), b.value("head").toInt(), b.value("cuts").toInt()};
            if (const int i = m_dbTable->findText(m_dbPick.table); i >= 0) m_dbTable->setCurrentIndex(i);
            fillDbCombos(1, true);
        }
    }
    m_holeDia = o.value("holeDia").toDouble(2.0);
    m_sequence = wire::Sequence(std::clamp(o.value("sequence").toInt(), 0, 1));
    if (o.contains("headDia")) m_headDia = o.value("headDia").toDouble();
    m_headGap = o.value("headGap").toDouble(0.1);
    m_clamps.clear();
    for (const QJsonValue &v : o.value("clamps").toArray()) {
        const QJsonArray a = v.toArray();
        m_clamps.push_back({QPointF(a.at(0).toDouble(), a.at(1).toDouble()), a.at(2).toDouble(), a.at(3).toDouble(), a.at(4).toDouble(), a.at(5).toInt() == 1});
    }
    const int count = int(m_drawing.items.size());
    const auto ints = [count](const QJsonValue &v) {
        std::vector<int> out;
        for (const QJsonValue &x : v.toArray())
            if (const int i = x.toInt(-1); i >= 0 && i < count) out.push_back(i);
        return out;
    };
    m_manual = ints(o.value("manual"));
    for (int k = 0; k < 3; ++k) m_phaseOrder[size_t(k)] = ints(o.value("phaseOrder").toArray().at(k));
    m_own.clear();
    for (const QJsonValue &v : o.value("own").toArray())
        if (const int i = v.toObject().value("item").toInt(-1); i >= 0 && i < count) m_own[i] = wire::contourFromJson(v.toObject().value("set").toObject());
    m_starts.clear();
    for (const QJsonValue &v : o.value("starts").toArray()) {
        const QJsonArray a = v.toArray();
        m_starts[a.at(0).toInt()] = QPointF(a.at(1).toDouble(), a.at(2).toDouble());
    }
    m_loading = false;
    std::vector<int> items;
    for (const QJsonValue &v : o.value("items").toArray()) items.push_back(v.toInt());
    setCutItems(items);  // yeniden hesaplar
}

void WireDialog::machineChanged() {
    // Yön, telafi tarafı ve pasolar tezgaha göre (her tezgahın kendi kaydı)
    saveSettings();
    const int mc = m_machine->currentIndex();
    QSettings q;
    q.setValue(QStringLiteral("wire/machine"), mc);
    loadSettings();
    m_sodick->setVisible(mc == 0);
    m_fx->setVisible(mc == 1);
    updatePassColumns();
    loadDb();
    // Koşul, ofset ve yön tezgaha aittir: kontura özel ayarlar yeni tezgahın genel değerlerini alır
    const wire::Settings s = settings();
    for (auto &[i, c] : m_own) {
        c.aic = s.aic; c.condApproach = s.condApproach; c.condCut = s.condCut; c.eCode = s.eCode; c.feed = s.feed;
        c.offApproach = s.offApproach; c.offCut = s.offCut; c.skims = s.skims; c.cw = s.cw;
    }
    rebuild();
}

// ---------------- koşul veritabanı ----------------

QString WireDialog::dbCsvPath() const {
    return wiredb::csvPath(m_machine->currentIndex() == 0);
}

void WireDialog::dbSearch(bool sodick, const QString &file) {
    if (sodick != (m_machine->currentIndex() == 0)) return;
    m_dbInfo->setText(QStringLiteral("Koşul veritabanı bulundu, alınıyor: %1. Bu sırada çalışmaya devam edebilirsin.").arg(QDir::toNativeSeparators(file)));
}

void WireDialog::dbArrived(bool sodick, bool ok) {
    if (sodick != (m_machine->currentIndex() == 0)) return;
    if (ok) {
        loadDb();
        m_dbInfo->setText(QStringLiteral("Koşul tablosu bu bilgisayardan kendiliğinden alındı. ") + m_dbInfo->text());
    } else {
        m_dbInfo->setText(QStringLiteral("Bulunan koşul veritabanı okunamadı. Dosyayı düğmeyle kendin seç."));
    }
}

void WireDialog::importDb() {
    const bool sod = m_machine->currentIndex() == 0;
    QSettings q;
    const QString mdb = QFileDialog::getOpenFileName(this, sod ? QStringLiteral("Sodick koşul veritabanı") : QStringLiteral("Mitsubishi koşul veritabanı"),
                                                     q.value(QStringLiteral("wire/mdbDir")).toString(),
                                                     QStringLiteral("Access veritabanı (*.mdb);;FurCam koşul CSV (*.csv)"));
    if (mdb.isEmpty()) return;
    q.setValue(QStringLiteral("wire/mdbDir"), QFileInfo(mdb).absolutePath());
    const QString out = dbCsvPath();
    if (mdb.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive)) {
        QFile::remove(out);
        QFile::copy(mdb, out);
        loadDb();
        return;
    }
#ifdef Q_OS_WIN
    QProcess *proc = wiredb::startExport(mdb, out, sod, this);
    QProgressDialog pd(QStringLiteral("Koşul veritabanı aktarılıyor… (büyük dosyada birkaç dakika sürebilir)"), QString(), 0, 0, this);
    pd.setWindowModality(Qt::WindowModal);
    pd.setMinimumDuration(0);
    pd.show();
    while (!proc->waitForFinished(100)) {
        QCoreApplication::processEvents();
        if (proc->state() == QProcess::NotRunning) break;
    }
    pd.close();
    QString log;
    const bool ok = wiredb::exported(proc, &log);
    proc->deleteLater();
    if (!ok) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Veritabanı aktarılamadı.\n\n%1").arg(log.left(1500)));
        return;
    }
    loadDb();
#else
    QMessageBox::information(this, windowTitle(), QStringLiteral(".mdb aktarma yalnız Windows'ta çalışır (32 bit Jet sürücüsü). CSV seçebilirsiniz."));
#endif
}

void WireDialog::loadDb() {
    m_db.clear();
    QString err;
    if (QFileInfo::exists(dbCsvPath())) m_db = wire::loadRecipes(dbCsvPath(), &err);
    const bool old = m_loading;
    m_loading = true;
    m_dbTable->clear();
    QStringList tables;
    for (const auto &r : m_db)
        if (!tables.contains(r.machine)) tables << r.machine;
    m_dbTable->addItems(tables);
    // Varsayılan tablo: Sodick VZ (VZ300L; Furkan'ın son örneği bu tablodan), Mitsubishi FX30 = FXG
    const QString want = m_machine->currentIndex() == 0 ? QStringLiteral("VZ") : QStringLiteral("FXG");
    for (int i = 0; i < tables.size(); ++i)
        if (tables[i].contains(want, Qt::CaseInsensitive)) { m_dbTable->setCurrentIndex(i); break; }
    QSettings q;
    const QString last = q.value(key(m_machine->currentIndex(), "dbTable")).toString();
    if (tables.contains(last)) m_dbTable->setCurrentText(last);
    m_loading = old;
    for (QComboBox *c : {m_dbTable, m_dbMat, m_dbWire, m_dbThick, m_dbHead}) c->setEnabled(!m_db.empty());
    m_dbRecipe->setVisible(!m_db.empty());
    if (m_db.empty())
        m_dbInfo->setText(err.isEmpty() ? QStringLiteral("Henüz koşul veritabanı aktarılmadı. Tezgahın .mdb dosyasını seçin (ör. Masaüstü\\%1\\Data\\%1.mdb).")
                                              .arg(m_machine->currentIndex() == 0 ? QStringLiteral("Sodick") : QStringLiteral("Mitsubishi"))
                                        : err);
    {
        const QString g = key(m_machine->currentIndex(), "dbPick");
        const QStringList v = q.value(g).toStringList();  // malzeme, tel, özellik, kafa, paso, uygulandı
        m_dbPick = DbPick();
        m_dbPick.mat = v.value(0);
        m_dbPick.wire = v.value(1);
        m_dbPick.water = v.value(2);
        m_dbPick.head = v.value(3).toInt();
        m_dbPick.cuts = v.value(4).toInt();
        m_dbUsed = v.value(5) == QLatin1String("1") && !m_db.empty();
    }
    fillDbCombos(1, true);
}

// level: hangi kutudan sonrası yeniden dolar (1 malzeme .. 4 kafa, 5 satırlar). fromPick: seçim m_dbPick'ten gelir, yoksa kutulardan
void WireDialog::fillDbCombos(int level, bool fromPick) {
    const bool old = m_loading;
    m_loading = true;
    const QString tab = m_dbTable->currentText();
    if (!fromPick) {
        if (level > 1) m_dbPick.mat = m_dbMat->currentText();
        if (level > 2) m_dbPick.wire = m_dbWire->currentData().toString();
        if (level > 3) m_dbPick.thick = m_dbThick->currentData().toDouble();
        if (level > 4) m_dbPick.head = m_dbHead->currentData().toInt();
    }
    const DbPick want = m_dbPick;
    const auto steel = [](const QString &m) {
        return m.compare(QLatin1String("ST"), Qt::CaseInsensitive) == 0 || m.contains(QLatin1String("steel"), Qt::CaseInsensitive) || m.contains(QStringLiteral("çelik"), Qt::CaseInsensitive);
    };
    if (level <= 1) {
        m_dbMat->clear();
        QStringList v;
        for (const auto &r : m_db)
            if (r.machine == tab && !v.contains(r.material)) v << r.material;
        m_dbMat->addItems(v);
        int idx = int(v.indexOf(want.mat));
        if (idx < 0)
            for (int i = 0; i < v.size() && idx < 0; ++i)
                if (steel(v[i])) idx = i;
        m_dbMat->setCurrentIndex(std::max(0, idx));
    }
    const QString mat = m_dbMat->currentText();
    if (level <= 2) {
        m_dbWire->clear();
        std::vector<std::pair<double, QString>> v;
        for (const auto &r : m_db)
            if (r.machine == tab && r.material == mat && std::none_of(v.begin(), v.end(), [&](const auto &x) { return x.second == r.wire; })) v.push_back({r.wireDia, r.wire});
        std::sort(v.begin(), v.end());
        int sel = -1;
        double dia = 0.25;  // Furkan: varsayılan 0,25
        for (const auto &r : m_db)
            if (r.wire == want.wire && r.wireDia > 0) dia = r.wireDia;
        for (size_t i = 0; i < v.size(); ++i) {
            m_dbWire->addItem(QStringLiteral("%1  (Ø%2)").arg(v[i].second).arg(v[i].first, 0, 'f', 2), v[i].second);
            if (v[i].second == want.wire) sel = int(i);
        }
        if (sel < 0) {
            sel = 0;
            for (size_t i = 0; i < v.size(); ++i)
                if (std::fabs(v[i].first - dia) < std::fabs(v[size_t(sel)].first - dia) - 1e-9) sel = int(i);
        }
        m_dbWire->setCurrentIndex(sel);
    }
    const QString wireName = m_dbWire->currentData().toString();
    if (level <= 3) {
        const double th = want.thick > 0 ? want.thick : m_thick->value();
        m_dbThick->clear();
        std::vector<double> v;
        for (const auto &r : m_db)
            if (r.machine == tab && r.material == mat && r.wire == wireName && std::find(v.begin(), v.end(), r.thickness) == v.end()) v.push_back(r.thickness);
        std::sort(v.begin(), v.end());
        int sel = 0;
        for (size_t i = 0; i < v.size(); ++i) {
            m_dbThick->addItem(QStringLiteral("%1 mm").arg(v[i], 0, 'g', 6), v[i]);
            if (std::fabs(v[i] - th) <= std::fabs(v[size_t(sel)] - th) + 1e-9) sel = int(i);  // tam ortadaysa kalını (15 mm: 20)
        }
        m_dbThick->setCurrentIndex(sel);
    }
    const double th = m_dbThick->currentData().toDouble();
    const auto match = [&](const wire::Recipe &r) { return r.machine == tab && r.material == mat && r.wire == wireName && std::fabs(r.thickness - th) < 1e-9; };
    if (level <= 4) {
        m_dbHead->clear();
        for (int h = 0; h <= 4; ++h)
            if (std::any_of(m_db.begin(), m_db.end(), [&](const wire::Recipe &r) { return match(r) && r.head() == h; })) m_dbHead->addItem(wire::headName(h), h);
        m_dbHead->setCurrentIndex(std::max(0, m_dbHead->findData(want.head)));
        m_dbHead->setEnabled(m_dbHead->count() > 1 || (m_dbHead->count() == 1 && m_dbHead->itemData(0).toInt() != 4));  // FXG: tabloda kafa durumu yok
    }
    const int head = m_dbHead->currentData().toInt();
    m_dbRecipe->clearSelection();
    m_dbRecipe->setRowCount(0);
    int sel = -1, best = -1;
    for (int i = 0; i < int(m_db.size()); ++i) {
        const auto &r = m_db[size_t(i)];
        if (!match(r) || r.head() != head) continue;
        const int row = m_dbRecipe->rowCount();
        m_dbRecipe->insertRow(row);
        const QString surface = r.ra > 0 && !r.surface.isEmpty() ? QStringLiteral("%1 (Ra %2)").arg(r.surface).arg(r.ra, 0, 'g', 3) : r.surface;
        const QString text[4] = {QString::number(r.cuts), r.water().isEmpty() ? r.tech : r.water(), surface, r.pass(1) ? QString::number(r.pass(1)->off, 'f', 4) : QString()};
        for (int c = 0; c < 4; ++c) {
            auto *it = new QTableWidgetItem(text[c]);
            it->setData(Qt::UserRole, i);
            it->setToolTip(r.label());
            m_dbRecipe->setItem(row, c, it);
        }
        // Önceki seçime en yakın satır: aynı paso sayısı, aynı özellik. Seçim yoksa en çok pasolu
        const int score = want.cuts > 0 ? (r.cuts == want.cuts ? 200 : 100 - std::abs(r.cuts - want.cuts) * 4) + (r.water() == want.water ? 2 : 0) : r.cuts;
        if (score > best) { best = score; sel = row; }
    }
    if (sel >= 0) m_dbRecipe->selectRow(sel);
    if (!m_db.empty())
        m_dbInfo->setText(sel < 0       ? QStringLiteral("Bu malzeme, tel ve kalınlık için kayıt yok. Başka telin değerleri kullanılmaz.")
                          : m_dbUsed    ? QStringLiteral("Pasolar bu satırdan dolduruldu.")
                                        : QStringLiteral("Bir satıra tıkla: koşullar, pasolar ve ofsetler ona göre dolar."));
    m_loading = old;
}

void WireDialog::applyDbRecipe() {
    const auto rows = m_dbRecipe->selectedItems();
    const int i = rows.isEmpty() ? -1 : rows.front()->data(Qt::UserRole).toInt();
    if (i < 0 || i >= int(m_db.size())) return;
    const wire::Recipe &r = m_db[size_t(i)];
    wire::Settings s = settings();
    wire::applyRecipe(r, s);
    m_loading = true;
    if (s.machine == wire::Machine::Sodick) {
        m_c0->setText(s.condApproach);
        m_aic->setText(s.aic);
        m_aic->setCursorPosition(0);
        m_h0->setValue(s.offApproach);
    }
    m_rate->setValue(s.areaRate);
    m_loading = false;
    setPasses(s);
    m_dbUsed = true;
    m_dbPick = {r.machine, r.material, r.wire, r.water(), r.thickness, r.head(), r.cuts};
    QSettings q;
    const int mc = m_machine->currentIndex();
    q.setValue(key(mc, "dbTable"), r.machine);
    q.setValue(key(mc, "dbMat"), r.material);
    QString note = QStringLiteral("Uygulandı: %1, %2, %3 mm%4, %5 paso.").arg(r.material, r.wire).arg(r.thickness, 0, 'g', 6)
                       .arg(r.head() == 4 ? (r.water().isEmpty() ? QString() : QStringLiteral(", ") + r.water()) : QStringLiteral(", ") + wire::headName(r.head()).toLower()).arg(r.cuts);
    if (std::fabs(r.thickness - m_thick->value()) > 0.01) note += QStringLiteral(" Parça %1 mm, tabloda seçilen kalınlık %2 mm.").arg(m_thick->value(), 0, 'g', 6).arg(r.thickness, 0, 'g', 6);
    if (s.machine == wire::Machine::MitsubishiFx && !r.pass(100)) note += QStringLiteral(" Tabloda giriş koşulu yok: giriş 1. paso koşuluyla yapılır.");
    if (s.machine == wire::Machine::Sodick && !r.full) note += QStringLiteral(" Tablo eski: açı telafisi ve kesim hızı için .mdb dosyasını yeniden aktar.");
    if (!m_own.empty()) note += QStringLiteral(" Kendi ayarı olan %1 kontur değişmedi.").arg(m_own.size());
    m_dbInfo->setText(note);
    rebuild();
}

// Kutulardan seçer gibi (sınama ve ekran görüntüsü)
bool WireDialog::pickDb(const QString &material, const QString &wire, int head, int cuts) {
    const auto set = [](QComboBox *c, int i) { if (i >= 0) c->setCurrentIndex(i); return i >= 0; };
    if (!set(m_dbMat, m_dbMat->findText(material)) || !set(m_dbWire, m_dbWire->findData(wire)) || !set(m_dbHead, m_dbHead->findData(head))) return false;
    for (int r = 0; r < m_dbRecipe->rowCount(); ++r)
        if (m_dbRecipe->item(r, 0)->text().toInt() == cuts) {
            m_dbRecipe->selectRow(r);
            if (!m_dbUsed) applyDbRecipe();
            return true;
        }
    return false;
}

// Parça kalınlığı değişince tablodan seçilmiş koşul da en yakın kalınlığa geçer
void WireDialog::followThickness() {
    if (m_db.empty()) return;
    const double was = m_dbThick->currentData().toDouble();
    m_dbPick.thick = m_thick->value();
    fillDbCombos(3, true);
    m_dbPick.thick = m_dbThick->currentData().toDouble();
    if (m_dbUsed && std::fabs(m_dbPick.thick - was) > 1e-9) {  // henüz satır seçilmediyse yalnız kutu izler, değer yazılmaz
        const DbPick old = m_dbPick;
        applyDbRecipe();
        // İstenen tür ya da paso sayısı bu kalınlıkta yoksa sessizce başkasına geçilmez
        if (m_dbPick.water != old.water || m_dbPick.cuts != old.cuts)
            m_dbInfo->setText(QStringLiteral("DİKKAT: bu kalınlıkta %1 %2 paso yok, %3 %4 paso alındı. ").arg(old.water).arg(old.cuts).arg(m_dbPick.water).arg(m_dbPick.cuts) + m_dbInfo->text());
    }
}

// "Girişi elle seç" basılıyken önizlemede tıklama: en yakın seçili konturun başlangıç deliği bu nokta olur (sağ tık: geri al)
void WireDialog::pickStart(QPointF w, bool clear) {
    int best = -1;
    double bd = 1e18;
    for (int i = 0; i < m_list->count(); ++i) {
        if (m_list->item(i)->checkState() != Qt::Checked) continue;
        const int id = m_list->item(i)->data(Qt::UserRole).toInt();
        const Polyline2D &pl = m_drawing.items[size_t(id)];
        double d = 1e18;
        const size_t n = pl.pts.size();
        for (size_t k = 0; k + 1 < n || (pl.closed && k < n && n > 1); ++k) {
            const QPointF a = pl.pts[k], b = pl.pts[(k + 1) % n];
            const QPointF ab = b - a;
            const double l2 = ab.x() * ab.x() + ab.y() * ab.y();
            double t = l2 > 0 ? ((w.x() - a.x()) * ab.x() + (w.y() - a.y()) * ab.y()) / l2 : 0;
            t = std::clamp(t, 0.0, 1.0);
            const QPointF q = a + ab * t;
            d = std::min(d, std::hypot(q.x() - w.x(), q.y() - w.y()));
        }
        if (d < bd) { bd = d; best = id; }
    }
    if (best < 0) return;
    if (clear) m_starts.erase(best);
    else m_starts[best] = w;
    rebuild();
}

void WireDialog::rebuild() {
    std::vector<int> ids;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked) ids.push_back(m_list->item(i)->data(Qt::UserRole).toInt());
    QStringList notes;
    // Çizimdeki küçük daireler: giriş deliği olur, kesilmez. Elle verilen yer önce gelir
    std::map<int, QPointF> starts;
    {
        const wire::Settings k = settings();
        const wireui::DrawnStarts f = wireui::drawnStarts(m_drawing, ids, [&](int i) { return wire::settingsFor(k, i).kind; }, startHoleMax());
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](int i) { return f.circles.count(i) > 0; }), ids.end());
        starts = f.starts;
        for (const auto &[i, p] : m_starts) starts[i] = p;
        if (m_drawnDia >= 0 && f.dia > 0 && f.dia != m_drawnDia) m_holeDia = f.dia;
        m_drawnDia = f.dia;
        m_startInfo->setText(!m_startAuto->isChecked() ? QStringLiteral("Küçük daireler de kesilir.")
                             : f.starts.empty()        ? QStringLiteral("Çizimde bu ölçüde giriş deliği yok.")
                                                       : QStringLiteral("%1 giriş deliği çizimden alındı.").arg(f.starts.size()));
        if (!f.starts.empty()) notes << QStringLiteral("%1 küçük daire giriş deliği sayıldı, ayrıca kesilmez.").arg(f.circles.size());
        if (f.crowded) notes << QStringLiteral("%1 konturun içinde birden çok küçük daire var, giriş deliği seçilemedi: daireler kesilir. Fazlasının işaretini kaldır ya da Girişi elle seç.").arg(f.crowded);
    }
    m_zeroInfo->setText(std::hypot(m_zero.x(), m_zero.y()) < 1e-9 ? QStringLiteral("Çizimin kendi sıfırı") : QStringLiteral("Seçildi"));
    const wire::Settings s = settings();
    std::vector<wire::Cut> cuts = ids.empty() ? std::vector<wire::Cut>{} : wire::plan(m_drawing, s, ids, &notes, starts);
    m_nc = cuts.empty() ? QString() : wire::post(cuts, s, &m_marks);
    QString shown = m_nc;
    shown.remove(QLatin1Char('\r'));
    m_text->setPlainText(shown);
    m_ncPanel->setControl(s.machine == wire::Machine::Sodick ? QStringLiteral("Sodick VZ300L") : QStringLiteral("Mitsubishi FX30"));
    m_preview->setCuts(cuts, s);
    m_cuts = cuts;
    const wire::Program program = wire::schedule(cuts, s);
    m_tree->fill(m_drawing, ids, s);
    m_orderPanel->fill(m_drawing, cuts, s, program);
    m_timeline->set(m_drawing, cuts, s, program);
    m_preset[0]->setChecked(m_sequence == wire::Sequence::Phases);
    m_preset[1]->setChecked(m_sequence == wire::Sequence::ByContour && program.day == 0);
    m_tabLen->setEnabled(s.tabs);
    m_tabSkims->setEnabled(s.tabs && !s.skims.empty() && s.kind != wire::CutKind::Punch);
    const bool drop = s.machine == wire::Machine::Sodick && s.sodickStyle == 1 && std::any_of(cuts.begin(), cuts.end(), [&](const wire::Cut &c) { return c.of(s).tabs && wire::canTab(c); });
    m_dropOff->setEnabled(drop);
    m_cornerX->setEnabled(m_corner->isChecked());
    m_aic->setEnabled(m_bsa->isChecked());
    if (drop && s.dropOff >= 0) {
        double most = 0;
        for (const wire::Cut &c : cuts)
            if (c.of(s).tabs && wire::canTab(c)) most = std::max(most, c.of(s).offCut + s.offAdjust - s.dropOff);
        if (most > 0.0005) notes << QStringLiteral("Düşürme ofseti kabadan küçük: bağın yerinde tel parçaya %1 mm fazla girer.").arg(most, 0, 'f', 3);
    }
    QString info = QStringLiteral("%1 kontur, kesim uzunluğu %2 mm").arg(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return !c.relief; })).arg(wire::cutLength(cuts), 0, 'f', 2);
    if (!cuts.empty()) info += QStringLiteral(", tahmini süre %1").arg(wireui::minutesText(wire::cutMinutes(cuts, s)));
    if (program.day > 0 && s.sequence == wire::Sequence::ByContour) {
        const int tabs = int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return wire::canTab(c); }));
        const int day = int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return !wire::canTab(c) && !c.open && !c.cont && c.rough.empty(); }));
        info += QStringLiteral(", %1 bağ").arg(tabs);
        info += QStringLiteral(" (gece %1, bağlar %2)").arg(wireui::minutesText(program.nightMin), wireui::minutesText(program.dayMin));
        if (day) notes << QStringLiteral("%1 konturda bağ bırakılamıyor (4 eksen, ağızlı kesim ya da çizgi üstü): bağlarla birlikte gündüz kesilir.").arg(day);
    }
    if (s.machine == wire::Machine::Sodick && s.bsa && !m_nc.contains(QLatin1String("QAIC("))) notes << QStringLiteral("BSA açık ama değeri yok, programa yazılmadı: Koşullar'da tablodan satır seç.");
    info += QStringLiteral(". Koordinatlar X0 Y0 noktasına göre.");
    const bool step = s.axes == wire::Axes::Step;
    m_taper->setEnabled(s.axes == wire::Axes::Taper || step);
    m_land->setEnabled(step);
    m_landGap->setEnabled(step);
    m_landSide->setEnabled(step);
    m_landTp->setEnabled(step);
    m_landTpText->setText(s.machine == wire::Machine::Sodick ? QStringLiteral("TP (tabladan)") : QStringLiteral("Açı başı (alttan)"));
    {
        wire::Settings p = s;
        const bool own = wire::setStepPlanes(p);
        m_tp->setEnabled(!own);
        m_tn->setEnabled(!own);
        m_planeInfo->setText(!own ? QStringLiteral("TP ve TN tabladan ölçülür.") : QStringLiteral("Ağızlı kesimde programa TP %1, TN %2 yazılır (Genel sekmesindeki kalınlık ve ağızdan).").arg(p.tp, 0, 'g', 6).arg(p.tn, 0, 'g', 6));
    }
    m_uv->setEnabled(s.axes == wire::Axes::Xyuv);
    const auto showRow = [this](QWidget *w, bool on) { m_axLabel[w]->setVisible(on), w->setVisible(on); };
    for (QWidget *w : std::initializer_list<QWidget *>{m_landTp, m_land, m_landGap, m_landSide}) showRow(w, step);
    showRow(m_taper, step || s.axes == wire::Axes::Taper);
    showRow(m_uv, s.axes == wire::Axes::Xyuv);
    {
        const bool sod = s.machine == wire::Machine::Sodick;
        QString t;
        if (s.axes == wire::Axes::Taper)
            t = sod ? QStringLiteral("TP: tabladan ölçünün tutulacağı düzleme, TN: konik bölgenin öbür ucuna (Koşullar sekmesi).")
                    : QStringLiteral("Z1 / Z2 / Z5 kılavuz ve parça yüksekliklerine göre olmalı (Koşullar sekmesi).");
        else if (step) {
            const double h = wire::partThickness(s), low = std::max(0.0, h - s.landLen) * std::tan(std::fabs(s.taperAngle) * 3.14159265358979 / 180);
            t = QStringLiteral("Parça %1 mm: ağız %2 mm düz, kalan %3 mm konik. Dar uçta tam ölçü, geniş uçta her yanda %4 mm boşluk. Önce boşluk, sonra ağız kesilir. ")
                    .arg(h, 0, 'f', 2).arg(s.landLen, 0, 'f', 2).arg(std::max(0.0, h - s.landLen), 0, 'f', 2).arg(std::max(0.0, low - s.landGap), 0, 'f', 3);
            if (s.landGap > 1e-6 && std::fabs(s.taperAngle) > 1e-6)
                t += QStringLiteral("Ağız payı %1 mm olduğu için düz ağız gerçekte %2 mm olur. ").arg(s.landGap, 0, 'g', 3).arg(std::min(h, s.landLen + s.landGap / std::tan(std::fabs(s.taperAngle) * 3.14159265358979 / 180)), 0, 'f', 2);
            t += sod ? QStringLiteral("Çizim ölçüsü TP %1'te tutulur.").arg(s.tp, 0, 'g', 6)
                     : QStringLiteral("Z1 parça altı, Z2 parça üstü olmalı (Koşullar sekmesi).");
        } else if (s.axes == wire::Axes::Xyuv) {
            const int nUv = int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return c.xyuv(); }));
            t = QStringLiteral("%1 kontur 4 eksen (X Y alt profil, U V üst profil).").arg(nUv);
            double most = 0, same = 0;
            for (const wire::Cut &c : cuts) most = std::max(most, wire::maxTaper(c, wire::partThickness(s)));
            for (const wire::Cut &c : cuts)
                if (c.xyuv()) {
                    const double a = wire::uniformTaper(m_drawing.items[size_t(c.item)], wire::partThickness(s));
                    if (a == 0 || (same != 0 && std::fabs(a - same) > 0.002)) { same = 0; break; }
                    same = a;
                }
            if (nUv) t += QStringLiteral(" Açı modelden hesaplandı, en çok %1°.").arg(most, 0, 'f', 2);
            if (same != 0) t += QStringLiteral(" Açı her yerde %1°: istersen Duvar'da sabit koniği seç, A ile yazılır.").arg(same, 0, 'g', 4);
            if (m_height > 0) t += QStringLiteral(" Parça yüksekliği %1 mm.").arg(m_height, 0, 'f', 3);
            t += sod ? QStringLiteral(" TP parçanın üst yüzü, TN alt yüzüdür (tabladan).")
                     : QStringLiteral(" Z1 / Z2 / Z5 parça altı ve üstüne göre olmalı.");
            t += QStringLiteral(" İlk parçada kuru deneme yapın.");
        }
        m_axInfo->setText(t);
        m_axInfo->setVisible(!t.isEmpty());
    }
    if (const QStringList hits = wire::clampTexts(wire::clampHits(cuts, s, program), cuts, program, wireui::contourNames(m_drawing)); !hits.isEmpty())
        notes << QStringLiteral("ÇARPMA: ") + hits.mid(0, 2).join(QLatin1Char(' ')) + (hits.size() > 2 ? QStringLiteral(" (%1 yer daha)").arg(hits.size() - 2) : QString());
    if (!notes.isEmpty()) info += QStringLiteral("\n") + notes.join(QStringLiteral("\n"));
    m_info->setText(info);
    saveSettings();
    emit rebuilt(int(std::count_if(cuts.begin(), cuts.end(), [](const wire::Cut &c) { return !c.cont; })), wire::cutLength(cuts), wire::cutMinutes(cuts, s));
}

void WireDialog::saveNc() {
    if (m_nc.isEmpty()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Kesilecek kapalı kontur seçilmedi."));
        return;
    }
    saveCode(window(), m_nc, m_name->text().trimmed(), {});
}

bool WireDialog::saveCode(QWidget *parent, const QString &code, const QString &name, QStringList trials) {
    if (wire::schedule(m_cuts, settings()).day > 0 || std::any_of(m_cuts.begin(), m_cuts.end(), [s = settings()](const wire::Cut &c) { return c.of(s).tabs && wire::canTab(c); })) trials << QStringLiteral("tel-bag");
    if (m_sequence == wire::Sequence::Phases || std::any_of(m_cuts.begin(), m_cuts.end(), [s = settings()](const wire::Cut &c) { return c.of(s).alternate && wire::skimCount(c, s) > 0; })) trials << QStringLiteral("tel-sira");
    if (std::any_of(m_cuts.begin(), m_cuts.end(), [](const wire::Cut &c) { return c.relief; })) trials << QStringLiteral("tel-agiz");
    if (const QStringList hits = wire::clampTexts(wire::clampHits(m_cuts, settings(), wire::schedule(m_cuts, settings())), m_cuts, wire::schedule(m_cuts, settings()), wireui::contourNames(m_drawing)); !hits.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Çarpma uyarısı"), QStringLiteral("Kafa bağlamaya çarpıyor:\n\n%1").arg(hits.mid(0, 8).join(QLatin1Char('\n'))), QMessageBox::NoButton, parent);
        QAbstractButton *go = box.addButton(QStringLiteral("Yine de kaydet"), QMessageBox::AcceptRole);
        box.addButton(QStringLiteral("Vazgeç"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != go) return false;
    }
    ncsave::Part part;
    part.code = code;
    part.dialect = nc::Dialect::Wire;
    if (ncsave::confirm(parent, {part}, trial::warnings(trial::Program::Wire, code, trials), false) != ncsave::Answer::Save) return false;
    QSettings q;
    const QString dir = q.value(QStringLiteral("wire/dir")).toString();
    const QString ext = m_machine->currentIndex() == 0 ? QStringLiteral("nc") : QStringLiteral("NC");
    const QString path = QFileDialog::getSaveFileName(parent, QStringLiteral("Tel erozyon programını kaydet"),
                                                      QStringLiteral("%1/%2.%3").arg(dir, name, ext),
                                                      QStringLiteral("NC programı (*.nc *.NC);;Tüm dosyalar (*)"));
    if (path.isEmpty()) return false;
    QString err;
    if (!safefile::write(path, code.toLatin1(), &err)) {
        QMessageBox::warning(parent, windowTitle(), err);
        return false;
    }
    q.setValue(QStringLiteral("wire/dir"), QFileInfo(path).absolutePath());
    return true;
}
