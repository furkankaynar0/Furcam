#include "OpMemoryDialogs.h"
#include "OpMemoryMill.h"
#include "RotaryDialog.h"
#include "OpForm.h"
#include "OpShell.h"
#include "Theme.h"

#include "Pictograms.h"

#include <QFrame>
#include <QPushButton>
#include <QTabWidget>
#include <QCheckBox>
#include <QComboBox>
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

// Döner kabanın kendiliğinden verilen adları: yol / bölge değişince ad da değişir, elle verilen ada dokunulmaz
QString roughName(int rough, int region) {
    if (rough != 1) return QStringLiteral("Döner kaba");
    return region == 1 ? QStringLiteral("Döner cep (içler)") : region == 2 ? QStringLiteral("Döner cep (dış)") : QStringLiteral("Döner cep");
}
bool isAutoRoughName(const QString &n) {
    return n.isEmpty() || n == roughName(0, 0) || n == roughName(1, 0) || n == roughName(1, 1) || n == roughName(1, 2);
}
}  // namespace

RotaryDialog::RotaryDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : OpDialogBase(parent), m_op(op), m_ctx(ctx), m_material(material), m_maxRpm(maxRpm) {
    const bool rough = op.type == OpType::RotaryRough;
    const bool pocketStart = rough && op.p.rotRough == 1;
    const QIcon picture = strategyIcon(pocketStart ? Pic::RotPocket : rough ? Pic::RotRough : Pic::RotFinish, 64);
    setWindowTitle(pocketStart ? QStringLiteral("4 Eksen Döner Cep") : rough ? QStringLiteral("4 Eksen Döner Kaba") : QStringLiteral("4 Eksen Döner Bitirme"));
    setWindowIcon(picture);
    if (m_op.name.isEmpty()) m_op.name = rough ? roughName(op.p.rotRough, op.p.rotRegion) : QStringLiteral("Döner bitirme");
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    auto *tabs = new QTabWidget;
    auto page = [tabs](const QString &name, std::initializer_list<QWidget *> parts) {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        for (QWidget *part : parts) v->addWidget(part);
        tabs->addTab(OpForm::page(OpForm::take(w), tabs->count() == 0), name);
    };
    const QString zigText = QStringLiteral("<b>Döner kaba</b><br>Parça A ekseninde döner, takım üstten yarıçap katmanlarıyla kütüğü forma indirir.<br>"
                                           "Yalnız malzeme olan yerler kesilir, pasolar arası kalkmadan döner.");
    const QString pocketText = QStringLiteral("<b>Döner cep</b><br>Silindirdeki gözler, cepler ve kanallar modelden bulunur; her biri duvara paralel halkalarla, içten dışa boşaltılır.<br>"
                                              "X ve A birlikte yürür, katmana halka boyunca rampayla inilir. Düz uçlu ya da köşe radyuslu parmak freze.");
    auto *txt = new QLabel(rough ? (op.p.rotRough == 1 ? pocketText : zigText)
                                 : QStringLiteral("<b>Döner bitirme</b><br>Parça A ekseninde sürekli döner, takım yüzeyi helis ya da X boyunca zikzakla izler.<br>"
                                                  "Küre uçlu takım önerilir."));
    txt->setWordWrap(true);
    auto *closed = new QLabel;
    closed->setWordWrap(true);
    closed->setVisible(!ctx.aAxis);
    if (!ctx.aAxis) {
        closed->setText(QStringLiteral("<span style='color:#c05000'>Döner tabla Ayar panelinde kapalı; Tamam'a basınca otomatik açılır.</span>"));
    }

    auto *gTool = new QGroupBox(QStringLiteral("Kesme değerleri"));
    auto *ft = new QFormLayout(gTool);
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

    auto *gCut = new QGroupBox(QStringLiteral("Kesim"));
    auto *fc = new QFormLayout(gCut);
    if (rough) {
        m_rough = new QComboBox;
        m_rough->addItems({QStringLiteral("X boyunca zikzak"), QStringLiteral("Forma göre")});
        m_rough->setCurrentIndex(std::clamp(op.p.rotRough, 0, 1));
        m_rough->setToolTip(QStringLiteral("X boyunca zikzak: kütüğü genel forma indirir (kare, çokgen, serbest form).\n"
                                           "Forma göre: silindirdeki desen (kesme topu gözleri, merdane, kam kanalı) bölge bölge, kenara paralel."));
        fc->addRow(QStringLiteral("Yol"), m_rough);
        m_region = new QComboBox;
        m_region->addItems({QStringLiteral("Hepsi"), QStringLiteral("Yalnız içler"), QStringLiteral("Yalnız dış")});
        m_region->setCurrentIndex(std::clamp(op.p.rotRegion, 0, 2));
        m_region->setToolTip(QStringLiteral("İç: dört yanı duvarla çevrili göz ya da cep. Her göz dibine kadar bitirilip sıradakine geçilir.\n"
                                            "Dış: gözlerin arası, uçlara açılan ve çevreyi dolanan yerler. İkisi ayrı işlem yapılabilir."));
        fc->addRow(QStringLiteral("Bölge"), m_region);
        m_stepDown = dspin(0.1, 50, op.p.stepDown, 2, QStringLiteral(" mm"));
        m_stepDown->setToolTip(QStringLiteral("Her katmanda yarıçaptan alınan derinlik."));
        fc->addRow(QStringLiteral("Paso derinliği"), m_stepDown);
        m_ramp = dspin(0.2, 45, op.p.rampAngle, 1, QStringLiteral("°"));
        m_ramp->setToolTip(QStringLiteral("Katmana halka boyunca bu açıyla inilir. Küçük açı takımı yormaz, süre biraz uzar."));
        fc->addRow(QStringLiteral("Rampa açısı"), m_ramp);
        auto sync = [this, txt, zigText, pocketText] {
            const bool pocket = m_rough->currentIndex() == 1;
            m_region->setVisible(pocket);
            m_ramp->setVisible(pocket);
            txt->setText(pocket ? pocketText : zigText);
        };
        connect(m_rough, &QComboBox::currentIndexChanged, this, sync);
        sync();
    } else {
        m_style = new QComboBox;
        m_style->addItems({QStringLiteral("Helis (önerilen)"), QStringLiteral("X boyunca zikzak")});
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

    m_info = new QLabel;
    m_info->setWordWrap(true);
    if (ctx.aAxis)
        m_info->setText(QStringLiteral("A ekseni: Y %1, Z %2 (model). G54 Y/Z eksen merkezinde olmalı.").arg(ctx.aY, 0, 'f', 3).arg(ctx.aZ, 0, 'f', 3));

    page(QStringLiteral("Kesme"), {txt, closed, gCut, gTool});
    page(QStringLiteral("Alan"), {gArea, m_info});
    auto *foot = new QFrame;
    foot->setObjectName(QStringLiteral("fcBottom"));
    foot->setStyleSheet(dialogFootStyle());
    auto *fh = new QHBoxLayout(foot);
    fh->setContentsMargins(10, 6, 10, 6);
    fh->addStretch(1);
    auto *ok = new QPushButton(QStringLiteral("TAMAM"));
    ok->setObjectName(QStringLiteral("ok"));
    ok->setDefault(true);
    auto *cancel = new QPushButton(QStringLiteral("İptal"));
    cancel->setObjectName(QStringLiteral("cancel"));
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    fh->addWidget(ok);
    fh->addWidget(cancel);
    auto *shell = new OpShell(picture, windowTitle(), opToolTitle(ctx, op.p.toolNumber), tabs, nullptr, foot, this);
    shell->build({});
    lay->addWidget(shell);
    resize(760, rough ? 590 : 540);
    // Yeni işlemde kesme değerleri takıma göre
    if (op.p.rpm == OpParams{}.rpm && std::abs(op.p.feed - OpParams{}.feed) < 1e-9) applyCutting();
}

void RotaryDialog::applyCutting() {
    if (!m_ctx.tools) return;
    const int num = m_op.p.toolNumber;
    for (const Tool &t : m_ctx.tools->tools)
        if (t.number == num) {
            bool mine = false;
            const CuttingData cd = opmem::suggest(t, m_material, m_maxRpm, m_op.type, &mine);
            m_rpm->setValue(cd.rpm);
            m_feed->setValue(cd.feed);
            m_plunge->setValue(cd.plungeFeed);
            markOwnCut(m_rpm, m_feed, mine);
        }
}

Operation RotaryDialog::result() const {
    Operation o = m_op;
    const bool rough = o.type == OpType::RotaryRough;
    o.p.rpm = m_rpm->value();
    o.p.feed = m_feed->value();
    o.p.plungeFeed = m_plunge->value();
    if (m_stepDown) o.p.stepDown = m_stepDown->value();
    if (m_style) o.p.rotStyle = m_style->currentIndex();
    if (m_rough) {
        o.p.rotRough = m_rough->currentIndex();
        o.p.rotRegion = m_region->currentIndex();
        o.p.rampAngle = m_ramp->value();
        if (isAutoRoughName(o.name)) o.name = roughName(o.p.rotRough, o.p.rotRegion);
    }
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
