#include "RotaryDialog.h"

#include "Pictograms.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
QDoubleSpinBox *dspin(double lo, double hi, double v, int dec, const QString &suffix) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    return s;
}
}  // namespace

RotaryDialog::RotaryDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : OpDialogBase(parent), m_op(op), m_ctx(ctx), m_material(material), m_maxRpm(maxRpm) {
    const bool rough = op.type == OpType::RotaryRough;
    setWindowTitle(rough ? QStringLiteral("4 Eksen Döner Kaba") : QStringLiteral("4 Eksen Döner Bitirme"));
    setWindowIcon(strategyIcon(rough ? Pic::RotRough : Pic::RotFinish, 32));
    if (m_op.name.isEmpty()) m_op.name = rough ? QStringLiteral("Döner kaba") : QStringLiteral("Döner bitirme");
    auto *lay = new QVBoxLayout(this);
    auto *head = new QHBoxLayout;
    auto *pic = new QLabel;
    pic->setPixmap(strategyIcon(rough ? Pic::RotRough : Pic::RotFinish, 64).pixmap(64, 64));
    head->addWidget(pic);
    auto *txt = new QLabel(rough ? QStringLiteral("<b>Döner kaba</b><br>Parça A ekseninde döner, takım üstten yarıçap katmanlarıyla kütüğü forma indirir.<br>"
                                                  "Yalnız malzeme olan yerler kesilir, pasolar arası kalkmadan döner.")
                                 : QStringLiteral("<b>Döner bitirme</b><br>Parça A ekseninde sürekli döner, takım yüzeyi helis ya da X boyunca zikzakla izler.<br>"
                                                  "Küre uçlu takım önerilir."));
    txt->setWordWrap(true);
    head->addWidget(txt, 1);
    lay->addLayout(head);
    if (!ctx.aAxis) {
        auto *w = new QLabel(QStringLiteral("<span style='color:#c05000'>Döner tabla Ayar panelinde kapalı; Tamam'a basınca otomatik açılır.</span>"));
        w->setWordWrap(true);
        lay->addWidget(w);
    }

    auto *gTool = new QGroupBox(QStringLiteral("Takım ve kesme"));
    auto *ft = new QFormLayout(gTool);
    m_tool = new QComboBox;
    fillTools(op.p.toolNumber);
    auto *store = new QPushButton(QStringLiteral("Takım Deposu…"));
    store->setToolTip(QStringLiteral("Depodan takım seç, T numarasını ver ve bu işlemde kullan."));
    connect(store, &QPushButton::clicked, this, [this] {
        const int n = m_pickTool ? m_pickTool(this, ToolCategory::Milling) : 0;
        if (n <= 0) return;
        fillTools(n);
        applyCutting();
    });
    auto *rowTool = new QHBoxLayout;
    rowTool->addWidget(m_tool, 1);
    rowTool->addWidget(store);
    ft->addRow(QStringLiteral("Takım"), rowTool);
    m_rpm = new QSpinBox;
    m_rpm->setRange(100, std::max(100, maxRpm));
    m_rpm->setValue(std::clamp(op.p.rpm, 100, std::max(100, maxRpm)));
    m_rpm->setSuffix(QStringLiteral(" dev/dk"));
    m_feed = dspin(1, 20000, op.p.feed, 0, QStringLiteral(" mm/dk"));
    m_plunge = dspin(1, 20000, op.p.plungeFeed, 0, QStringLiteral(" mm/dk"));
    auto *auto_ = new QPushButton(QStringLiteral("Malzemeye göre"));
    connect(auto_, &QPushButton::clicked, this, [this] { applyCutting(); });
    auto *rowRpm = new QHBoxLayout;
    rowRpm->addWidget(m_rpm, 1);
    rowRpm->addWidget(auto_);
    ft->addRow(QStringLiteral("Devir"), rowRpm);
    ft->addRow(QStringLiteral("İlerleme"), m_feed);
    ft->addRow(QStringLiteral("Dalma ilerlemesi"), m_plunge);
    lay->addWidget(gTool);

    auto *gCut = new QGroupBox(QStringLiteral("Kesim"));
    auto *fc = new QFormLayout(gCut);
    if (rough) {
        m_stepDown = dspin(0.1, 50, op.p.stepDown, 2, QStringLiteral(" mm"));
        m_stepDown->setToolTip(QStringLiteral("Her katmanda yarıçaptan alınan derinlik."));
        fc->addRow(QStringLiteral("Paso derinliği"), m_stepDown);
    } else {
        m_style = new QComboBox;
        m_style->addItems({QStringLiteral("Helis (kesintisiz, önerilen)"), QStringLiteral("X boyunca zikzak")});
        m_style->setCurrentIndex(std::clamp(op.p.rotStyle, 0, 1));
        fc->addRow(QStringLiteral("Yol"), m_style);
    }
    m_stepOver = dspin(1, 95, op.p.stepOverPct, 1, QStringLiteral(" % çap"));
    fc->addRow(QStringLiteral("Yan paso"), m_stepOver);
    m_allow = dspin(-5, 20, op.p.allowance, 3, QStringLiteral(" mm"));
    fc->addRow(QStringLiteral("Pay"), m_allow);
    m_quality = new QComboBox;
    m_quality->addItems({QStringLiteral("Hızlı (taslak)"), QStringLiteral("Normal"), QStringLiteral("Hassas")});
    // Hassasiyet: çözünürlük + açı örneklemesi tek seçimde
    const double r = op.p.resolution;
    m_quality->setCurrentIndex(rough ? (r >= 0.8 ? 0 : r >= 0.4 ? 1 : 2) : (r >= 0.35 ? 0 : r >= 0.15 ? 1 : 2));
    m_quality->setToolTip(QStringLiteral("Hesap ızgarası ve açı adımı. Hassas daha düzgün yüzey verir, hesap biraz uzar."));
    fc->addRow(QStringLiteral("Hassasiyet"), m_quality);
    lay->addWidget(gCut);

    auto *gArea = new QGroupBox(QStringLiteral("Alan"));
    auto *fa = new QFormLayout(gArea);
    m_stockDia = dspin(0, 2000, op.p.rotStockDia, 2, QStringLiteral(" mm"));
    m_stockDia->setSpecialValueText(QStringLiteral("Blok kütük (Ayar paneli)"));
    m_stockDia->setToolTip(QStringLiteral("Yuvarlak çubuk kütükse çapını girin; 0 = Ayar panelindeki blok kütük."));
    fa->addRow(QStringLiteral("Yuvarlak kütük Ø"), m_stockDia);
    // X aralığı model koordinatında (ekrandaki parça ölçüsü)
    const bool hasRange = std::abs(op.p.rotX1 - op.p.rotX0) > 1e-6;
    m_x0 = dspin(-5000, 5000, hasRange ? op.p.rotX0 : ctx.model.min.x(), 2, QStringLiteral(" mm"));
    m_x1 = dspin(-5000, 5000, hasRange ? op.p.rotX1 : ctx.model.max.x(), 2, QStringLiteral(" mm"));
    auto *rowX = new QHBoxLayout;
    rowX->addWidget(m_x0);
    rowX->addWidget(new QLabel(QStringLiteral("→")));
    rowX->addWidget(m_x1);
    auto *full = new QPushButton(QStringLiteral("Tüm parça"));
    connect(full, &QPushButton::clicked, this, [this] {
        m_x0->setValue(m_ctx.model.min.x());
        m_x1->setValue(m_ctx.model.max.x());
    });
    rowX->addWidget(full);
    fa->addRow(QStringLiteral("X aralığı (model)"), rowX);
    m_a0 = dspin(-360, 360, op.p.rotA0, 1, QStringLiteral("°"));
    m_a1 = dspin(-360, 720, op.p.rotA1, 1, QStringLiteral("°"));
    auto *rowA = new QHBoxLayout;
    rowA->addWidget(m_a0);
    rowA->addWidget(new QLabel(QStringLiteral("→")));
    rowA->addWidget(m_a1);
    auto *fullA = new QPushButton(QStringLiteral("Tam tur"));
    connect(fullA, &QPushButton::clicked, this, [this] {
        m_a0->setValue(0);
        m_a1->setValue(0);
    });
    rowA->addWidget(fullA);
    auto *aw = new QWidget;
    aw->setLayout(rowA);
    rowA->setContentsMargins(0, 0, 0, 0);
    aw->setToolTip(QStringLiteral("Yalnız bu A açıları arasındaki bölge işlenir (ör. 30 → 150). İkisi eşitse tam tur.\n"
                                  "Bitirmede aralık verilirse yol X boyunca zikzak olur."));
    fa->addRow(QStringLiteral("A aralığı"), aw);
    lay->addWidget(gArea);

    m_info = new QLabel;
    m_info->setWordWrap(true);
    if (ctx.aAxis)
        m_info->setText(QStringLiteral("A ekseni: Y %1, Z %2 (model). G54 Y/Z eksen merkezinde olmalı.").arg(ctx.aY, 0, 'f', 3).arg(ctx.aZ, 0, 'f', 3));
    lay->addWidget(m_info);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    connect(m_tool, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { applyCutting(); });
    // Yeni işlemde kesme değerleri takıma göre
    if (op.p.rpm == OpParams{}.rpm && std::abs(op.p.feed - OpParams{}.feed) < 1e-9) applyCutting();
}

void RotaryDialog::fillTools(int selectNumber) {
    const QSignalBlocker b(m_tool);
    m_tool->clear();
    if (!m_ctx.tools) return;
    for (const Tool &t : m_ctx.tools->tools) {
        m_tool->addItem(QStringLiteral("T%1  %2").arg(t.number).arg(t.name), t.number);
        if (t.number == selectNumber) m_tool->setCurrentIndex(m_tool->count() - 1);
    }
}

void RotaryDialog::applyCutting() {
    if (!m_ctx.tools) return;
    const int num = m_tool->currentData().toInt();
    for (const Tool &t : m_ctx.tools->tools)
        if (t.number == num) {
            const CuttingData cd = suggestCutting(t, m_material, m_maxRpm);
            m_rpm->setValue(cd.rpm);
            m_feed->setValue(cd.feed);
            m_plunge->setValue(cd.plungeFeed);
        }
}

Operation RotaryDialog::result() const {
    Operation o = m_op;
    const bool rough = o.type == OpType::RotaryRough;
    o.p.toolNumber = m_tool->count() ? m_tool->currentData().toInt() : o.p.toolNumber;
    o.p.rpm = m_rpm->value();
    o.p.feed = m_feed->value();
    o.p.plungeFeed = m_plunge->value();
    if (m_stepDown) o.p.stepDown = m_stepDown->value();
    if (m_style) o.p.rotStyle = m_style->currentIndex();
    o.p.stepOverPct = m_stepOver->value();
    o.p.allowance = m_allow->value();
    const int q = m_quality->currentIndex();
    if (rough) {
        o.p.resolution = q == 0 ? 1.0 : q == 1 ? 0.5 : 0.25;
        o.p.rotStepA = q == 0 ? 4 : q == 1 ? 2 : 1;
    } else {
        o.p.resolution = q == 0 ? 0.4 : q == 1 ? 0.2 : 0.1;
        o.p.rotStepA = q == 0 ? 2 : q == 1 ? 1 : 0.5;
    }
    o.p.rotStockDia = m_stockDia->value();
    const bool full = std::abs(m_x0->value() - m_ctx.model.min.x()) < 1e-3 && std::abs(m_x1->value() - m_ctx.model.max.x()) < 1e-3;
    o.p.rotX0 = full ? 0 : m_x0->value();
    o.p.rotX1 = full ? 0 : m_x1->value();
    o.p.rotA0 = m_a0->value();
    o.p.rotA1 = m_a1->value();
    o.p.axis4Mode = 0;
    o.dirty = true;
    return o;
}
