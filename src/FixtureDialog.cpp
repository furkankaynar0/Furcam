#include "FixtureDialog.h"
#include "DialogUndo.h"
#include "Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using machine::Fixture;

// Bağlamanın yandan görünüşü (ağız açıklığı yatay), ölçekli
class FixtureSketch : public QWidget {
public:
    explicit FixtureSketch(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(380, 340); }
    void set(const Fixture &f, const Bounds &stock) { m_f = f; m_stock = stock; QWidget::update(); }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Theme &th = currentTheme();
        const QColor text = th.ribbon.text, dim = th.ribbon.dim, line = th.ribbon.border;
        QLinearGradient bg(0, 0, 0, height());
        bg.setColorAt(0, th.view1);
        bg.setColorAt(1, th.view2);
        p.setPen(QPen(line, 1));
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        Bounds sb = m_stock;
        if (!sb.valid) { sb.expand({-50, -50, -30}); sb.expand({50, 50, 0}); }
        Fixture f = m_f;
        const QVector3D s = sb.size();
        if (f.kind == Fixture::Auto) {
            f = Fixture();
            f.kind = s.y() <= f.maxOpen && s.x() <= 700 ? Fixture::Vise : Fixture::Clamps;
        }
        const bool vise = f.kind == Fixture::Vise;
        const double open = vise ? (f.turned ? s.x() : s.y()) : s.x(), H = s.z();
        const double grip = f.gripFor(sb), jawTop = vise ? f.bodyHeight + f.jawHeight : 0;
        const double zb = vise ? jawTop - grip : f.kind == Fixture::Clamps ? f.tableGap : 0;  // kütük altı, tabladan
        const double bodyL = vise ? std::max(f.bodyLength, open + 2 * (f.jawThick + 45)) : open + 2 * (f.clampLength + 25);
        const double totH = std::max(zb + H, jawTop) + 22;
        const double k = std::min((width() - 60) / (bodyL * 1.04), (height() - 80) / totH);
        const double ox = width() / 2.0, oy = height() - 38;
        auto R = [&](double y0, double z0, double y1, double z1) { return QRectF(QPointF(ox + y0 * k, oy - z1 * k), QPointF(ox + y1 * k, oy - z0 * k)); };
        const QColor body(0x4A, 0x6E, 0x8C), steel(0x9A, 0xA3, 0xAD), table(0x6B, 0x72, 0x7B), part(0xF0, 0xC0, 0x7A);
        auto box = [&](const QRectF &r, const QColor &c) {
            QLinearGradient g(r.topLeft(), r.bottomLeft());
            g.setColorAt(0, c.lighter(112));
            g.setColorAt(1, c.darker(112));
            p.setPen(QPen(c.darker(150), 1));
            p.setBrush(g);
            p.drawRect(r);
        };
        box(QRectF(16, oy, width() - 32, 14), table);
        if (vise) {
            box(R(-bodyL / 2, 0, bodyL / 2, f.bodyHeight - 4), body);
            box(R(-bodyL / 2 + 25, f.bodyHeight - 4, bodyL / 2 - 25, f.bodyHeight), steel);
            if (zb > f.bodyHeight + 1)
                for (int sg : {-1, 1}) box(R(sg * open * 0.3 - 4, f.bodyHeight, sg * open * 0.3 + 4, zb), steel);
        } else if (f.kind == Fixture::Clamps && zb > 1)
            for (int sg : {-1, 1}) box(R(sg * open * 0.35 - 15, 0, sg * open * 0.35 + 15, zb), steel);
        box(R(-open / 2, zb, open / 2, zb + H), part);
        if (vise)
            for (int sg : {-1, 1}) {
                const double a = sg * (open / 2), b = sg * (open / 2 + f.jawThick), c = sg * (open / 2 + f.jawThick + 45);
                box(R(std::min(b, c), f.bodyHeight - 4, std::max(b, c), jawTop), body);
                box(R(std::min(a, b), f.bodyHeight, std::max(a, b), jawTop), steel);
            }
        if (f.kind == Fixture::Clamps)
            for (int sg : {-1, 1}) {
                const double a = sg * (open / 2 + 5), b = sg * (open / 2 + 5 + f.clampLength), ch = std::min(H * 0.5, f.clampHeight) + f.tableGap;
                box(R(std::min(a, b), 0, std::max(a, b), ch), QColor(0x3E, 0x46, 0x50));
                box(R((a + b) / 2 - 8, ch, (a + b) / 2 + 8, ch + 22), steel);
            }
        // ölçüler
        QFont fn = p.font();
        fn.setPointSizeF(std::max(8.0, fn.pointSizeF() - 0.5));
        p.setFont(fn);
        auto n = [](double v) { return QString::number(v, 'f', std::abs(v - std::round(v)) < 0.05 ? 0 : 1); };
        auto label = [&](const QPointF &c, const QString &t, const QColor &col) {
            const QRectF b = QRectF(p.fontMetrics().boundingRect(t)).adjusted(-5, -2, 5, 2);
            const QRectF r(c.x() - b.width() / 2, c.y() - b.height() / 2, b.width(), b.height());
            QColor bgc = th.ribbon.page;
            bgc.setAlpha(225);
            p.setPen(Qt::NoPen);
            p.setBrush(bgc);
            p.drawRoundedRect(r, 4, 4);
            p.setPen(col);
            p.drawText(r, Qt::AlignCenter, t);
        };
        auto dimH = [&](double y0, double y1, double z, const QString &t) {
            const QPointF a(ox + y0 * k, oy - z * k), b(ox + y1 * k, oy - z * k);
            p.setPen(QPen(text, 1));
            p.drawLine(a, b);
            for (const QPointF &q : {a, b}) p.drawLine(q + QPointF(0, -5), q + QPointF(0, 5));
            label((a + b) / 2, t, text);
        };
        auto dimV = [&](double y, double z0, double z1, const QString &t, const QColor &col) {
            const QPointF a(ox + y * k, oy - z0 * k), b(ox + y * k, oy - z1 * k);
            p.setPen(QPen(col, 1.4));
            p.drawLine(a, b);
            for (const QPointF &q : {a, b}) p.drawLine(q + QPointF(-5, 0), q + QPointF(5, 0));
            label((a + b) / 2, t, col);
        };
        dimH(-open / 2, open / 2, std::max(zb + H, jawTop) + 12 / std::max(0.05, k), QStringLiteral("%1 %2").arg(vise && f.turned ? QStringLiteral("X") : vise ? QStringLiteral("Y") : QStringLiteral("X"), n(open)));
        if (vise) dimV(0, zb, jawTop, QStringLiteral("tutma %1").arg(n(grip)), th.ribbon.accentBright);
        if (vise) dimV(-bodyL / 2 + 14 / std::max(0.05, k), 0, f.bodyHeight, n(f.bodyHeight), th.dark ? text : QColor(0x1D, 0x2A, 0x36));
        p.setPen(dim);
        p.drawText(QRectF(12, 8, width() - 24, 20), Qt::AlignLeft,
                   f.kind == Fixture::None ? QStringLiteral("Mıknatıs / vakum tabla") : vise ? QStringLiteral("Mengene, %1 yönünde sıkıyor").arg(f.turned ? QStringLiteral("X") : QStringLiteral("Y")) : QStringLiteral("Tablaya pabuçla"));
    }

private:
    Fixture m_f;
    Bounds m_stock;
};

std::vector<Fixture> FixtureDialog::savedVises() {
    std::vector<Fixture> v;
    for (const auto &j : QJsonDocument::fromJson(QSettings().value(QStringLiteral("mill/vises")).toByteArray()).array()) v.push_back(Fixture::fromJson(j.toObject()));
    return v;
}
static void saveVises(const std::vector<Fixture> &v) {
    QJsonArray a;
    for (const Fixture &f : v) a.append(f.toJson());
    QSettings().setValue(QStringLiteral("mill/vises"), QJsonDocument(a).toJson(QJsonDocument::Compact));
}

FixtureDialog::FixtureDialog(const Fixture &f, const Bounds &stock, QWidget *parent) : QDialog(parent), m_stock(stock) {
    setWindowTitle(QStringLiteral("Mengene / Bağlama"));
    auto *root = new QVBoxLayout(this);
    auto *cols = new QHBoxLayout;
    cols->setSpacing(18);
    root->addLayout(cols, 1);
    auto *left = new QVBoxLayout;
    cols->addLayout(left);
    auto spin = [this](double lo, double hi, const QString &tip) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(1);
        s->setSuffix(QStringLiteral(" mm"));
        s->setToolTip(tip);
        s->setMinimumWidth(130);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
        return s;
    };
    auto *top = new QFormLayout;
    left->addLayout(top);
    m_kind = new QComboBox;
    m_kind->addItems({QStringLiteral("Otomatik"), QStringLiteral("Mengene"), QStringLiteral("Tablaya pabuçla"), QStringLiteral("Mıknatıs / vakum tabla")});
    top->addRow(QStringLiteral("Bağlama"), m_kind);
    m_show = new QCheckBox;
    makeSwitch(m_show);
    m_show->setToolTip(QStringLiteral("Kapalı: simülasyonda çizilmez, çarpışmada kontrol edilmez. Ölçüler kaybolmaz"));
    connect(m_show, &QCheckBox::toggled, this, [this] { refresh(); });
    top->addRow(QStringLiteral("Simülasyonda göster"), m_show);
    // mengene
    m_viseBox = new QWidget;
    auto *vf = new QFormLayout(m_viseBox);
    vf->setContentsMargins(0, 0, 0, 0);
    m_name = new QComboBox;
    auto *save = new QPushButton(QStringLiteral("Kaydet"));
    save->setToolTip(QStringLiteral("Bu ölçüleri adıyla mengene listesine kaydet"));
    auto *del = new QPushButton(QStringLiteral("Sil"));
    save->setAutoDefault(false);
    del->setAutoDefault(false);
    auto *nr = new QHBoxLayout;
    nr->addWidget(m_name, 1);
    nr->addWidget(save);
    nr->addWidget(del);
    vf->addRow(QStringLiteral("Mengenem"), nr);
    m_jawW = spin(10, 1000, QStringLiteral("Çenenin genişliği"));
    m_open = spin(10, 1200, QStringLiteral("Mengenenin açılabildiği en büyük ağız"));
    m_jawH = spin(5, 300, QStringLiteral("Rayın (parçanın / paralelin oturduğu yüzey) üstünden çene ucuna"));
    m_jawT = spin(3, 150, QStringLiteral("Çene plakasının kalınlığı"));
    m_bodyH = spin(10, 400, QStringLiteral("Tabladan raya kadar mengene yüksekliği"));
    m_bodyL = spin(50, 1500, QStringLiteral("Mengene gövdesinin boyu (çenelerin açıldığı yönde)"));
    m_grip = spin(0, 300, QStringLiteral("Çenenin parçayı tuttuğu derinlik, kütüğün altından. 0: otomatik"));
    m_grip->setSpecialValueText(QStringLiteral("Otomatik"));
    m_dir = new QComboBox;
    m_dir->addItems({QStringLiteral("Y yönünde"), QStringLiteral("X yönünde (90° dönük)")});
    m_count = new QSpinBox;
    m_count->setRange(1, 4);
    m_space = spin(20, 1000, QStringLiteral("Yan yana mengenelerin merkezleri arası"));
    vf->addRow(QStringLiteral("Çene genişliği"), m_jawW);
    vf->addRow(QStringLiteral("En büyük ağız"), m_open);
    vf->addRow(QStringLiteral("Çene yüksekliği"), m_jawH);
    vf->addRow(QStringLiteral("Çene kalınlığı"), m_jawT);
    vf->addRow(QStringLiteral("Tabladan raya"), m_bodyH);
    vf->addRow(QStringLiteral("Gövde boyu"), m_bodyL);
    vf->addRow(QStringLiteral("Tutma derinliği"), m_grip);
    vf->addRow(QStringLiteral("Sıkma"), m_dir);
    vf->addRow(QStringLiteral("Mengene sayısı"), m_count);
    vf->addRow(QStringLiteral("Mengene arası"), m_space);
    m_shift = spin(-1000, 1000, QStringLiteral("Mengenenin çene boyunca kütük ortasından kaçıklığı"));
    vf->addRow(QStringLiteral("Kaydırma"), m_shift);
    left->addWidget(m_viseBox);
    // pabuç
    m_clampBox = new QWidget;
    auto *cf = new QFormLayout(m_clampBox);
    cf->setContentsMargins(0, 0, 0, 0);
    m_clH = spin(3, 200, QStringLiteral("Pabucun yüksekliği"));
    m_clL = spin(10, 300, QStringLiteral("Pabucun X yönündeki boyu"));
    m_clW = spin(10, 200, QStringLiteral("Pabucun Y yönündeki eni"));
    m_gap = spin(0, 300, QStringLiteral("Parçanın altındaki takoz / paralel yüksekliği"));
    cf->addRow(QStringLiteral("Pabuç yüksekliği"), m_clH);
    cf->addRow(QStringLiteral("Pabuç boyu"), m_clL);
    cf->addRow(QStringLiteral("Pabuç eni"), m_clW);
    cf->addRow(QStringLiteral("Alttaki takoz"), m_gap);
    left->addWidget(m_clampBox);
    left->addStretch();
    auto *right = new QVBoxLayout;
    cols->addLayout(right, 1);
    m_sketch = new FixtureSketch;
    right->addWidget(m_sketch, 1);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_note->setMinimumHeight(m_note->fontMetrics().height() * 3);
    m_note->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    right->addWidget(m_note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(bb);

    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_dir, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_count, &QSpinBox::valueChanged, this, [this] { refresh(); });
    connect(m_name, &QComboBox::activated, this, [this](int i) {
        const auto v = savedVises();
        if (i < 1 || i > int(v.size())) return;
        Fixture g = v[size_t(i - 1)];
        const Fixture now = fixture();
        g.kind = Fixture::Vise;
        g.grip = now.grip;  // parçaya özgü olanlar kalır
        g.turned = now.turned;
        g.count = now.count;
        g.spacing = now.spacing;
        load(g);
    });
    connect(save, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString cur = m_name->currentIndex() > 0 ? m_name->currentText() : QStringLiteral("Mengenem");
        const QString name = QInputDialog::getText(this, QStringLiteral("Mengeneyi kaydet"), QStringLiteral("Ad:"), QLineEdit::Normal, cur, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        Fixture f = fixture();
        f.name = name;
        auto v = savedVises();
        const auto it = std::find_if(v.begin(), v.end(), [&](const Fixture &o) { return o.name == name; });
        if (it != v.end()) *it = f;
        else v.push_back(f);
        saveVises(v);
        refreshNames(name);
    });
    connect(del, &QPushButton::clicked, this, [this] {
        auto v = savedVises();
        const int i = m_name->currentIndex() - 1;
        if (i < 0 || i >= int(v.size())) return;
        v.erase(v.begin() + i);
        saveVises(v);
        refreshNames(QString());
    });
    connect(m_name, &QComboBox::currentIndexChanged, del, [del](int i) { del->setEnabled(i > 0); });
    del->setEnabled(false);
    load(f);
    resize(820, 600);
    // Saklanan mengeneler
    const auto saved = [] { return QSettings().value(QStringLiteral("mill/vises")).toByteArray(); };
    dialogundo::addExtra(this, {saved, [saved] { return std::make_shared<const QByteArray>(saved()); }, [this](const void *p) {
                                    const QString name = m_name->currentText();
                                    QSettings().setValue(QStringLiteral("mill/vises"), *static_cast<const QByteArray *>(p));
                                    refreshNames(name);
                                }});
}

void FixtureDialog::refreshNames(const QString &select) {
    const QSignalBlocker b(m_name);
    m_name->clear();
    m_name->addItem(QStringLiteral("Kayıtsız ölçü"));
    for (const Fixture &f : savedVises()) m_name->addItem(f.name);
    m_name->setCurrentIndex(std::max(0, m_name->findText(select, Qt::MatchExactly)));
}

void FixtureDialog::load(const Fixture &f) {
    m_loading = true;
    m_kind->setCurrentIndex(int(f.kind));
    m_show->setChecked(!f.hidden);
    refreshNames(f.name);
    m_jawW->setValue(f.jawWidth); m_open->setValue(f.maxOpen); m_jawH->setValue(f.jawHeight); m_jawT->setValue(f.jawThick);
    m_bodyH->setValue(f.bodyHeight); m_bodyL->setValue(f.bodyLength); m_grip->setValue(f.grip); m_dir->setCurrentIndex(f.turned ? 1 : 0);
    m_count->setValue(f.count); m_space->setValue(f.spacing); m_shift->setValue(f.shift);
    m_clH->setValue(f.clampHeight); m_clL->setValue(f.clampLength); m_clW->setValue(f.clampWidth); m_gap->setValue(f.tableGap);
    m_loading = false;
    refresh();
}

Fixture FixtureDialog::fixture() const {
    Fixture f;
    f.kind = Fixture::Kind(m_kind->currentIndex());
    f.hidden = !m_show->isChecked();
    f.name = m_name->currentIndex() > 0 ? m_name->currentText() : QString();
    f.jawWidth = m_jawW->value(); f.maxOpen = m_open->value(); f.jawHeight = m_jawH->value(); f.jawThick = m_jawT->value();
    f.bodyHeight = m_bodyH->value(); f.bodyLength = m_bodyL->value(); f.grip = m_grip->value(); f.turned = m_dir->currentIndex() == 1;
    f.count = m_count->value(); f.spacing = m_space->value(); f.shift = m_shift->value();
    f.clampHeight = m_clH->value(); f.clampLength = m_clL->value(); f.clampWidth = m_clW->value(); f.tableGap = m_gap->value();
    return f;
}

void FixtureDialog::refresh() {
    if (m_loading) return;
    const Fixture f = fixture();
    m_viseBox->setVisible(f.kind == Fixture::Vise);
    m_clampBox->setVisible(f.kind == Fixture::Clamps);
    m_space->setEnabled(f.count > 1);
    m_show->setEnabled(f.kind != Fixture::None);
    m_sketch->set(f, m_stock);
    const QStringList bad = machine::fixtureIssues(m_stock, f);
    if (!bad.isEmpty()) m_note->setText(QStringLiteral("<span style='color:#C0392B'><b>Dikkat:</b> %1</span>").arg(bad.join(QStringLiteral("<br>")).toHtmlEscaped().replace(QStringLiteral("&lt;br&gt;"), QStringLiteral("<br>"))));
    else if (f.hidden && f.kind != Fixture::None) m_note->setText(QStringLiteral("Mengene kapalı: simülasyonda çizilmez, çarpışmada yalnız tabla kontrol edilir."));
    else if (f.kind == Fixture::Auto) m_note->setText(QStringLiteral("Kütük ağza sığıyorsa standart mengene, büyükse pabuç çizilir. Kendi ölçülerin için Mengene seç."));
    else if (f.kind == Fixture::None) m_note->setText(QStringLiteral("Çarpışmada yalnız tabla kontrol edilir."));
    else m_note->setText(QStringLiteral("Simülasyondaki çizim ve çarpışma kontrolü bu ölçülerle yapılır."));
}
