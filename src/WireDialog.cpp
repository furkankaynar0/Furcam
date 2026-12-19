#include "WireDialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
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
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>
#include <cmath>

// Konturları, giriş çizgilerini ve kesim sırasını gösteren 2B önizleme
class WirePreview : public QWidget {
public:
    explicit WirePreview(const Drawing2D &d, QWidget *p = nullptr) : QWidget(p), m_d(d) {
        setMinimumSize(420, 320);
        setAutoFillBackground(false);
    }
    void setCuts(std::vector<wire::Cut> c) {
        m_cuts = std::move(c);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);
        g.fillRect(rect(), QColor(28, 32, 38));
        QPointF mn, mx;
        if (!m_d.bounds(mn, mx)) {
            g.setPen(Qt::lightGray);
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
        auto T = [&](QPointF p) { return QPointF(ox + p.x() * sc, oy - p.y() * sc); };
        // sıfır noktası
        g.setPen(QPen(QColor(120, 200, 120), 1));
        const QPointF z = T({0, 0});
        g.drawLine(z, z + QPointF(18, 0));
        g.drawLine(z, z - QPointF(0, 18));
        g.drawText(z + QPointF(4, 14), QStringLiteral("X0 Y0"));
        g.setPen(QPen(QColor(110, 118, 130), 1));
        for (const auto &pl : m_d.items) {
            if (pl.pts.size() < 2) continue;
            QPainterPath pp(T(pl.pts.front()));
            for (size_t i = 1; i < pl.pts.size(); ++i) pp.lineTo(T(pl.pts[i]));
            if (pl.closed) pp.closeSubpath();
            g.drawPath(pp);
        }
        QPointF prev = QPointF(0, 0);
        int k = 1;
        for (const auto &c : m_cuts) {
            g.setPen(QPen(QColor(90, 100, 120), 1, Qt::DotLine));
            g.drawLine(T(prev), T(c.start));
            const auto pts = wire::tessellate(c, 0.02);
            QPainterPath pp(T(pts.front()));
            for (size_t i = 1; i < pts.size(); ++i) pp.lineTo(T(pts[i]));
            g.setPen(QPen(QColor(80, 170, 255), 2));
            g.drawPath(pp);
            g.setPen(QPen(QColor(255, 160, 60), 1.5));
            g.drawLine(T(c.start), T(c.entry));
            g.setBrush(QColor(230, 70, 70));
            g.setPen(Qt::NoPen);
            g.drawEllipse(T(c.start), 3.5, 3.5);
            g.setBrush(Qt::NoBrush);
            g.setPen(QColor(235, 235, 235));
            g.drawText(T(c.start) + QPointF(5, -5), QString::number(k++));
            prev = c.start;
        }
    }

private:
    const Drawing2D &m_d;
    std::vector<wire::Cut> m_cuts;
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
    resize(1180, 760);
    auto *root = new QHBoxLayout(this);

    // ---- sol: ayarlar ----
    auto *left = new QVBoxLayout;
    auto *gen = new QGroupBox(QStringLiteral("Genel"));
    auto *gf = new QFormLayout(gen);
    m_machine = new QComboBox;
    m_machine->addItems({QStringLiteral("Sodick VZ300L"), QStringLiteral("Mitsubishi FX30")});
    m_name = new QLineEdit;
    m_kind = new QComboBox;
    m_kind->addItems({QStringLiteral("Matris / delik (iç kontur)"), QStringLiteral("Zımba (dış kontur)")});
    m_dir = new QComboBox;
    m_dir->addItems({QStringLiteral("Saat yönünde (G02)"), QStringLiteral("Saatin tersine (G03)")});
    m_lead = dspin(0.1, 50, 2, 0.5, QStringLiteral(" mm"));
    m_angle = dspin(-360, 360, 1, 15, QStringLiteral("°"));
    gf->addRow(QStringLiteral("Tezgah"), m_machine);
    gf->addRow(QStringLiteral("Program adı"), m_name);
    gf->addRow(QStringLiteral("Kesim tipi"), m_kind);
    gf->addRow(QStringLiteral("Kesim yönü"), m_dir);
    gf->addRow(QStringLiteral("Giriş uzunluğu"), m_lead);
    gf->addRow(QStringLiteral("Daire giriş açısı"), m_angle);
    left->addWidget(gen);

    m_sodick = new QGroupBox(QStringLiteral("Sodick koşulları"));
    auto *sf = new QFormLayout(m_sodick);
    m_c0 = new QLineEdit;
    m_c1 = new QLineEdit;
    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_c0->setFont(mono);
    m_c1->setFont(mono);
    m_c0->setToolTip(QStringLiteral("ON OFF IP HRP MAO SV V SF C PIK CTRL WK WT WS WP PC SK"));
    m_c1->setToolTip(m_c0->toolTip());
    m_h0 = dspin(-9, 9, 4, 0.005, QStringLiteral(" mm"));
    m_h1 = dspin(-9, 9, 4, 0.005, QStringLiteral(" mm"));
    m_tp = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_tn = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    sf->addRow(QStringLiteral("C000 (giriş)"), m_c0);
    sf->addRow(QStringLiteral("C001 (kesim)"), m_c1);
    sf->addRow(QStringLiteral("H000 giriş telafisi"), m_h0);
    sf->addRow(QStringLiteral("H001 kesim telafisi"), m_h1);
    sf->addRow(QStringLiteral("TP"), m_tp);
    sf->addRow(QStringLiteral("TN"), m_tn);
    left->addWidget(m_sodick);

    m_fx = new QGroupBox(QStringLiteral("Mitsubishi koşulları"));
    auto *ff = new QFormLayout(m_fx);
    m_hFx = dspin(-9, 9, 4, 0.005, QStringLiteral(" mm"));
    m_e = new QSpinBox;
    m_e->setRange(0, 99999);
    m_feed = dspin(0, 999, 2, 0.1);
    m_z1 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_z2 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_z5 = dspin(-999, 999, 3, 1, QStringLiteral(" mm"));
    m_back = dspin(0, 20, 2, 0.1, QStringLiteral(" mm"));
    m_rate = dspin(0.1, 999, 2, 0.5, QStringLiteral(" mm²/dk"));
    ff->addRow(QStringLiteral("H1 telafi"), m_hFx);
    ff->addRow(QStringLiteral("E koşul no"), m_e);
    ff->addRow(QStringLiteral("F"), m_feed);
    ff->addRow(QStringLiteral("Z1 (alt kılavuz)"), m_z1);
    ff->addRow(QStringLiteral("Z2 (parça üstü)"), m_z2);
    ff->addRow(QStringLiteral("Z5 (üst kılavuz)"), m_z5);
    ff->addRow(QStringLiteral("Çıkışta geri çekme"), m_back);
    ff->addRow(QStringLiteral("Kesim hızı (süre için)"), m_rate);
    left->addWidget(m_fx);

    auto *lg = new QGroupBox(QStringLiteral("Kesilecek konturlar"));
    auto *ll = new QVBoxLayout(lg);
    m_list = new QListWidget;
    for (int i = 0; i < int(m_drawing.items.size()); ++i) {
        const Polyline2D &pl = m_drawing.items[i];
        auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(pl.describe()), m_list);
        const bool ok = pl.closed || pl.isCircle;
        it->setFlags(ok ? (Qt::ItemIsUserCheckable | Qt::ItemIsEnabled) : Qt::NoItemFlags);
        it->setCheckState(ok ? Qt::Checked : Qt::Unchecked);
        it->setData(Qt::UserRole, i);
    }
    ll->addWidget(m_list);
    left->addWidget(lg, 1);
    auto *lw = new QWidget;
    lw->setLayout(left);
    lw->setFixedWidth(430);
    root->addWidget(lw);

    // ---- sağ: önizleme + NC ----
    auto *right = new QVBoxLayout;
    auto *split = new QSplitter(Qt::Vertical);
    m_preview = new WirePreview(m_drawing);
    m_text = new QPlainTextEdit;
    m_text->setReadOnly(true);
    m_text->setFont(mono);
    m_text->setLineWrapMode(QPlainTextEdit::NoWrap);
    split->addWidget(m_preview);
    split->addWidget(m_text);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    right->addWidget(split, 1);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    right->addWidget(m_info);
    auto *bb = new QDialogButtonBox;
    auto *save = bb->addButton(QStringLiteral("NC Kaydet…"), QDialogButtonBox::ActionRole);
    bb->addButton(QStringLiteral("Kapat"), QDialogButtonBox::RejectRole);
    connect(save, &QPushButton::clicked, this, &WireDialog::saveNc);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    right->addWidget(bb);
    root->addLayout(right, 1);

    loadSettings();
    if (m_name->text().isEmpty()) m_name->setText(m_drawing.name.isEmpty() ? QStringLiteral("FURCAM") : QFileInfo(m_drawing.name).baseName().toUpper());

    auto re = [this] { if (!m_loading) rebuild(); };
    connect(m_machine, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!m_loading) machineChanged(); });
    for (QComboBox *c : {m_kind, m_dir}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, re);
    for (QLineEdit *e : {m_name, m_c0, m_c1}) connect(e, &QLineEdit::textChanged, this, re);
    for (QDoubleSpinBox *s : {m_lead, m_angle, m_h0, m_h1, m_tp, m_tn, m_hFx, m_feed, m_z1, m_z2, m_z5, m_back, m_rate})
        connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, re);
    connect(m_e, qOverload<int>(&QSpinBox::valueChanged), this, re);
    connect(m_list, &QListWidget::itemChanged, this, re);
    m_sodick->setVisible(m_machine->currentIndex() == 0);
    m_fx->setVisible(m_machine->currentIndex() == 1);
    rebuild();
}

wire::Settings WireDialog::settings() const {
    wire::Settings s = wire::defaults(wire::Machine(m_machine->currentIndex()));
    s.programName = m_name->text().trimmed().isEmpty() ? QStringLiteral("FURCAM") : m_name->text().trimmed();
    s.kind = wire::CutKind(m_kind->currentIndex());
    s.cw = m_dir->currentIndex() == 0;
    s.leadLen = m_lead->value();
    s.entryAngle = m_angle->value();
    if (s.machine == wire::Machine::Sodick) {
        s.condApproach = m_c0->text();
        s.condCut = m_c1->text();
        s.offApproach = m_h0->value();
        s.offCut = m_h1->value();
        s.tp = m_tp->value();
        s.tn = m_tn->value();
    } else {
        s.offCut = m_hFx->value();
        s.eCode = m_e->value();
        s.feed = m_feed->value();
        s.z1 = m_z1->value();
        s.z2 = m_z2->value();
        s.z5 = m_z5->value();
        s.exitBack = m_back->value();
        s.areaRate = m_rate->value();
    }
    return s;
}

void WireDialog::loadSettings() {
    m_loading = true;
    QSettings q;
    q.beginGroup(QStringLiteral("wire"));
    const wire::Settings ds = wire::defaults(wire::Machine::Sodick), dm = wire::defaults(wire::Machine::MitsubishiFx);
    const int mc = q.value(QStringLiteral("machine"), 0).toInt();
    m_machine->setCurrentIndex(mc);
    m_kind->setCurrentIndex(q.value(QStringLiteral("kind"), 0).toInt());
    m_dir->setCurrentIndex(q.value(QStringLiteral("cw"), (mc == 0 ? ds : dm).cw).toBool() ? 0 : 1);
    m_lead->setValue(q.value(QStringLiteral("lead"), ds.leadLen).toDouble());
    m_angle->setValue(q.value(QStringLiteral("angle"), ds.entryAngle).toDouble());
    m_c0->setText(q.value(QStringLiteral("c0"), ds.condApproach).toString());
    m_c1->setText(q.value(QStringLiteral("c1"), ds.condCut).toString());
    m_h0->setValue(q.value(QStringLiteral("h0"), ds.offApproach).toDouble());
    m_h1->setValue(q.value(QStringLiteral("h1"), ds.offCut).toDouble());
    m_tp->setValue(q.value(QStringLiteral("tp"), ds.tp).toDouble());
    m_tn->setValue(q.value(QStringLiteral("tn"), ds.tn).toDouble());
    m_hFx->setValue(q.value(QStringLiteral("hfx"), dm.offCut).toDouble());
    m_e->setValue(q.value(QStringLiteral("e"), dm.eCode).toInt());
    m_feed->setValue(q.value(QStringLiteral("f"), dm.feed).toDouble());
    m_z1->setValue(q.value(QStringLiteral("z1"), dm.z1).toDouble());
    m_z2->setValue(q.value(QStringLiteral("z2"), dm.z2).toDouble());
    m_z5->setValue(q.value(QStringLiteral("z5"), dm.z5).toDouble());
    m_back->setValue(q.value(QStringLiteral("back"), dm.exitBack).toDouble());
    m_rate->setValue(q.value(QStringLiteral("rate"), dm.areaRate).toDouble());
    m_loading = false;
}

void WireDialog::saveSettings() {
    QSettings q;
    q.beginGroup(QStringLiteral("wire"));
    q.setValue(QStringLiteral("machine"), m_machine->currentIndex());
    q.setValue(QStringLiteral("kind"), m_kind->currentIndex());
    q.setValue(QStringLiteral("cw"), m_dir->currentIndex() == 0);
    q.setValue(QStringLiteral("lead"), m_lead->value());
    q.setValue(QStringLiteral("angle"), m_angle->value());
    q.setValue(QStringLiteral("c0"), m_c0->text());
    q.setValue(QStringLiteral("c1"), m_c1->text());
    q.setValue(QStringLiteral("h0"), m_h0->value());
    q.setValue(QStringLiteral("h1"), m_h1->value());
    q.setValue(QStringLiteral("tp"), m_tp->value());
    q.setValue(QStringLiteral("tn"), m_tn->value());
    q.setValue(QStringLiteral("hfx"), m_hFx->value());
    q.setValue(QStringLiteral("e"), m_e->value());
    q.setValue(QStringLiteral("f"), m_feed->value());
    q.setValue(QStringLiteral("z1"), m_z1->value());
    q.setValue(QStringLiteral("z2"), m_z2->value());
    q.setValue(QStringLiteral("z5"), m_z5->value());
    q.setValue(QStringLiteral("back"), m_back->value());
    q.setValue(QStringLiteral("rate"), m_rate->value());
}

void WireDialog::machineChanged() {
    // Yön ve telafi tarafı tezgahın örnek programına göre
    const wire::Settings d = wire::defaults(wire::Machine(m_machine->currentIndex()));
    m_loading = true;
    m_dir->setCurrentIndex(d.cw ? 0 : 1);
    m_loading = false;
    m_sodick->setVisible(m_machine->currentIndex() == 0);
    m_fx->setVisible(m_machine->currentIndex() == 1);
    rebuild();
}

void WireDialog::rebuild() {
    std::vector<int> ids;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked) ids.push_back(m_list->item(i)->data(Qt::UserRole).toInt());
    const wire::Settings s = settings();
    QStringList notes;
    std::vector<wire::Cut> cuts = ids.empty() ? std::vector<wire::Cut>{} : wire::plan(m_drawing, s, ids, &notes);
    m_nc = cuts.empty() ? QString() : wire::post(cuts, s);
    QString shown = m_nc;
    shown.remove(QLatin1Char('\r'));
    m_text->setPlainText(shown);
    m_preview->setCuts(cuts);
    QString info = QStringLiteral("%1 kontur, kesim uzunluğu %2 mm").arg(cuts.size()).arg(wire::cutLength(cuts), 0, 'f', 2);
    if (s.machine == wire::Machine::MitsubishiFx) info += QStringLiteral(", tahmini süre %1 dk").arg(wire::cutMinutes(cuts, s), 0, 'f', 1);
    info += QStringLiteral(". Koordinatlar çizimin sıfırına göre.");
    if (!notes.isEmpty()) info += QStringLiteral("\n") + notes.join(QStringLiteral("\n"));
    m_info->setText(info);
    saveSettings();
}

void WireDialog::saveNc() {
    if (m_nc.isEmpty()) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Kesilecek kapalı kontur seçilmedi."));
        return;
    }
    QSettings q;
    const QString dir = q.value(QStringLiteral("wire/dir")).toString();
    const QString ext = m_machine->currentIndex() == 0 ? QStringLiteral("nc") : QStringLiteral("NC");
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Tel erozyon programını kaydet"),
                                                      QStringLiteral("%1/%2.%3").arg(dir, m_name->text().trimmed(), ext),
                                                      QStringLiteral("NC programı (*.nc *.NC);;Tüm dosyalar (*)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(m_nc.toLatin1()) < 0) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Dosya yazılamadı: %1").arg(path));
        return;
    }
    q.setValue(QStringLiteral("wire/dir"), QFileInfo(path).absolutePath());
}
