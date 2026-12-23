#include "UndercutDialog.h"

#include "OpForm.h"
#include "OpMemoryDialogs.h"
#include "OpMemoryMill.h"
#include "OpShell.h"
#include "Pictograms.h"
#include "Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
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

UndercutDialog::UndercutDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : OpDialogBase(parent), m_op(op), m_ctx(ctx), m_material(material), m_maxRpm(maxRpm) {
    setWindowTitle(QStringLiteral("Ters Açı İşleme"));
    setWindowIcon(strategyIcon(Pic::Undercut, 32));
    if (m_op.name.isEmpty()) m_op.name = QStringLiteral("Ters açı");
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    auto *tabs = new QTabWidget;
    auto page = [tabs](const QString &name, std::initializer_list<QWidget *> parts) {
        auto *w = new QWidget;
        auto *v = new QVBoxLayout(w);
        for (QWidget *part : parts) v->addWidget(part);
        tabs->addTab(OpForm::page(OpForm::take(w), tabs->count() == 0), name);
    };
    auto *txt = new QLabel(QStringLiteral("<b>Ters açı</b><br>Üstten görünmeyen yerleri (T kanal, yan yuva, çıkıntı altı) bulur ve yandan girerek işler. "
                                          "Üstü açık boşluk, örneğin kanalın ağzı, bundan önce işlenmiş olmalı.<br>"
                                          "Takımın boyun çapı ve kesme boyu depoda doğru yazılı olmalı."));
    txt->setWordWrap(true);

    auto *gCut = new QGroupBox(QStringLiteral("Kesim"));
    auto *fc = new QFormLayout(gCut);
    m_stepDown = dspin(0.05, 100, op.p.stepDown, 2, QStringLiteral(" mm"));
    m_stepDown->setToolTip(QStringLiteral("T kanal frezesinde kesme boyundan büyük olamaz. Lolipopta küçük adım daha düzgün yüzey verir."));
    fc->addRow(QStringLiteral("Z adımı"), m_stepDown);
    m_stepOver = dspin(1, 100, op.p.stepOverPct, 1, QStringLiteral(" % çap"));
    m_stepOver->setToolTip(QStringLiteral("Yana doğru her pasoda alınan malzeme."));
    fc->addRow(QStringLiteral("Yan paso"), m_stepOver);
    m_allow = dspin(0, 20, op.p.allowance, 3, QStringLiteral(" mm"));
    fc->addRow(QStringLiteral("Pay"), m_allow);
    m_dir = new QComboBox;
    m_dir->addItems({QStringLiteral("Aynı yönlü"), QStringLiteral("Zıt yönlü")});
    m_dir->setCurrentIndex(op.p.cutDir == 1 ? 1 : 0);
    fc->addRow(QStringLiteral("Kesim yönü"), m_dir);

    auto *gTool = new QGroupBox(QStringLiteral("Kesme değerleri"));
    auto *ft = new QFormLayout(gTool);
    m_rpm = new QSpinBox;
    m_rpm->setRange(50, std::max(100, maxRpm));
    m_rpm->setValue(std::clamp(op.p.rpm, 50, std::max(100, maxRpm)));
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

    auto *gArea = new QGroupBox(QStringLiteral("Z aralığı"));
    auto *fa = new QFormLayout(gArea);
    m_range = new QCheckBox(QStringLiteral("Yalnız bu yükseklikler arasında çalış"));
    m_range->setChecked(op.p.limitBottom || !op.p.useStockTop);
    m_top = dspin(-5000, 5000, op.p.useStockTop ? ctx.model.max.z() : op.p.topZ, 2, QStringLiteral(" mm"));
    m_bottom = dspin(-5000, 5000, op.p.limitBottom ? op.p.bottomZ : ctx.model.min.z(), 2, QStringLiteral(" mm"));
    fa->addRow(m_range);
    fa->addRow(QStringLiteral("Takım ucu en üst (model Z)"), m_top);
    fa->addRow(QStringLiteral("Takım ucu en alt (model Z)"), m_bottom);
    auto sync = [this] {
        m_top->setEnabled(m_range->isChecked());
        m_bottom->setEnabled(m_range->isChecked());
    };
    connect(m_range, &QCheckBox::toggled, this, sync);
    sync();
    m_safe = dspin(1, 500, op.p.safeZ, 1, QStringLiteral(" mm"));
    fa->addRow(QStringLiteral("Güvenli yükseklik (kütük üstünden)"), m_safe);

    page(QStringLiteral("Kesme"), {txt, gCut, gTool});
    page(QStringLiteral("Alan"), {gArea});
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
    auto *shell = new OpShell(opTypePicture(int(op.type)), windowTitle(), opToolTitle(ctx, op.p.toolNumber), tabs, nullptr, foot, this);
    shell->build({});
    lay->addWidget(shell);
    resize(760, 540);
    if (op.p.rpm == OpParams{}.rpm && std::abs(op.p.feed - OpParams{}.feed) < 1e-9) applyCutting();
}

void UndercutDialog::applyCutting() {
    const Tool *t = m_ctx.tools ? m_ctx.tools->find(m_op.p.toolNumber) : nullptr;
    if (!t) return;
    bool mine = false;
    const CuttingData cd = opmem::suggest(*t, m_material, m_maxRpm, m_op.type, &mine);
    m_rpm->setValue(cd.rpm);
    m_feed->setValue(cd.feed);
    m_plunge->setValue(cd.plungeFeed);
    markOwnCut(m_rpm, m_feed, mine);
}

Operation UndercutDialog::result() const {
    Operation o = m_op;
    o.p.rpm = m_rpm->value();
    o.p.feed = m_feed->value();
    o.p.plungeFeed = m_plunge->value();
    o.p.stepDown = m_stepDown->value();
    o.p.stepOverPct = m_stepOver->value();
    o.p.allowance = m_allow->value();
    o.p.cutDir = m_dir->currentIndex();
    o.p.safeZ = m_safe->value();
    o.p.useStockTop = o.p.limitBottom = false;
    if (m_range->isChecked()) {
        o.p.limitBottom = true;
        o.p.topZ = std::max(m_top->value(), m_bottom->value());
        o.p.bottomZ = std::min(m_top->value(), m_bottom->value());
    } else {
        o.p.useStockTop = true;
    }
    o.dirty = true;
    return o;
}
