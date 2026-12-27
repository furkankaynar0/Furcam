#include "SlotDialog.h"
#include "TopDepth.h"
#include "EcSub.h"
#include "Features.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <algorithm>

SlotDialog::SlotDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Kanal İşleme"));
    const OpParams &p = op.p;
    m_openCurves = true;

    // =================== GENEL ===================
    Form g = newForm();
    m_strategy = radios(g, 0, QStringLiteral("Strateji"), {QStringLiteral("2D"), QStringLiteral("3D")}, p.slot3D ? 1 : 0);
    m_strategy->button(0)->setToolTip(QStringLiteral("2D: takım merkezi çizgi üzerinde, başlangıç derinliğinden kesme derinliğine sabit Z pasoları."));
    m_strategy->button(1)->setToolTip(QStringLiteral("3D: çizgi model yüzeyine izdüşürülür; kanal yüzeyi izler, derinlik yüzeyden ölçülür (3D model gerekir)."));
    next(g);
    next(g);
    m_dir = combo({QStringLiteral("Tek Yön"), QStringLiteral("Zigzag"), QStringLiteral("Ters Yön")}, std::clamp(p.slotDir, 0, 2));
    m_dir->setToolTip(QStringLiteral("Tek yön: her paso çizgi yönünde. Zigzag: açık çizgide pasolar gidiş-dönüş (kalkmadan). Ters yön: çizginin tersi yönde."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_dir);
    next(g);
    m_order = combo({QStringLiteral("En Kısa"), QStringLiteral("Seçim Sırası")}, std::clamp(p.order, 0, 1));
    m_order->setToolTip(QStringLiteral("En kısa: her çizgiden sonra en yakın çizgiye geçilir (kapalılar en yakın köşeden başlar). Seçim sırası: listedeki sıra."));
    field(g, 0, QStringLiteral("Bağlantı Kontrolü"), m_order);
    next(g);
    QStringList fnames{QStringLiteral("(çizim)")};
    if (ctx.features)
        for (size_t i = 0; i < ctx.features->size(); ++i) fnames << QStringLiteral("%1. %2").arg(i + 1).arg((*ctx.features)[i].describe());
    const int fsel = p.features.size() == 1 ? p.features.front() + 1 : 0;
    m_feature = combo(fnames, std::clamp(fsel, 0, int(fnames.size()) - 1));
    m_feature->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_feature->setMinimumContentsLength(14);
    m_feature->setToolTip(QStringLiteral("Bir unsur seçilirse kanal o unsurun sınırını izler (çizim yerine)."));
    field(g, 0, QStringLiteral("Unsur Adı"), m_feature);
    next(g);
    m_tol = num(p.resolution, 0.001, 1, 3);
    m_tol->setToolTip(QStringLiteral("Çizgi bu tolerans içinde sadeleştirilir; 3D'de yüzey örnekleme aralığını da belirler."));
    field(g, 0, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_noColl = check(g, 0, QStringLiteral("Çarpma Kontrolünü İptal Et"), p.noCollision);
    m_noColl->setToolTip(QStringLiteral("İşaretli: bağlantılar modeli denetlemeden ham parça üstünden geçer; 3D'de takım zarfı yerine yalnız merkez noktasındaki yüzey izlenir."));
    m_comment = new QLineEdit(p.comment);
    field(g, 1, QStringLiteral("Açıklama"), m_comment);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 6);
    connect(m_strategy, &QButtonGroup::idClicked, this, &SlotDialog::refresh);
    connect(m_dir, &QComboBox::currentIndexChanged, this, &SlotDialog::refresh);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_end = radios(d, 0, QStringLiteral("İşlem Sonunda"), {QStringLiteral("Dip"), QStringLiteral("Geri Çekil"), QStringLiteral("Emniyet Mesafesi")},
                   p.endRetract == 1 ? 0 : p.endRetract == 2 ? 1 : 2);
    m_end->button(1)->setToolTip(QStringLiteral("Son kesimden Geri Çekilme kadar ilerlemeyle kalkılır."));
    for (int k = 0; k < 3; ++k) next(d);
    m_linked = combo({QStringLiteral("Yok"), QStringLiteral("Unsur Derinliği")}, p.zFromFeatures ? 1 : 0);
    m_linked->setToolTip(QStringLiteral("Unsur derinliği: unsur seçiliyse başlangıç / kesme derinliği unsurdan alınır."));
    field(d, 0, QStringLiteral("Bağlantılı Derinlik"), m_linked);
    next(d);
    m_feedAppr = check(d, 0, QStringLiteral("İlerleme Hızıyla Yaklaş"), p.slotFeedApproach);
    m_feedAppr->setToolTip(QStringLiteral("Paso inişleri ve rampa kesme ilerlemesiyle; değilse dalma ilerlemesiyle."));
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_retract = num(p.slotRetract, 0.01, 500, 2);
    field(d, 0, QStringLiteral("Geri Çekilme"), m_retract);
    next(d);
    m_top = num(topdepth::toUi(p, ctx), -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("Kanalın başladığı Z. 3D'de yalnız başlangıç ile kesme derinliği farkı kullanılır (yüzeyden derinlik). ") + QString::fromUtf8(topdepth::tip()));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(topdepth::depthToUi(p, ctx), 0, 2000, 3, QStringLiteral("Model tabanı"));
    m_bottom->setToolTip(QString::fromUtf8(topdepth::depthTip()));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_step = num(p.stepDown, 0, 500, 3, QStringLiteral("Tek paso"));
    m_step->setToolTip(QStringLiteral("Paso miktarı; boş (0): tek pasoda kesme derinliğine."));
    field(d, 0, QStringLiteral("Paso Miktarı"), m_step);
    next(d);
    m_final = num(p.slotFinal, 0, 500, 3, QStringLiteral("Yok"));
    m_final->setToolTip(QStringLiteral("Kesme derinliğinin son bu kadarı ayrı pasoda alınır."));
    field(d, 0, QStringLiteral("Son Paso Miktarı"), m_final);
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 5);
    connect(m_final, &QDoubleSpinBox::valueChanged, this, &SlotDialog::refresh);

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadType = combo({QStringLiteral("Yok"), QStringLiteral("Yatay"), QStringLiteral("Teğet"), QStringLiteral("Dikey"), QStringLiteral("İşleme Yönüne Dik")}, std::clamp(p.leadType, 0, 4));
    field(a, 0, QStringLiteral("Tip"), m_leadType);
    next(a);
    m_leadFeed = num(p.leadFeedPct, 1, 1000, 0);
    field(a, 0, QStringLiteral("İlerleme Yüzdesi"), m_leadFeed);
    next(a);
    m_same = check(a, 0, QStringLiteral("Giriş/Çıkış Aynı"), p.leadSame);
    next(a);
    m_clear = num(p.approachDist, 0.1, 100, 2);
    m_clear->setToolTip(QStringLiteral("Malzemeye bu yükseklikten yaklaşılır."));
    field(a, 0, QStringLiteral("Güvenlik Mesafesi"), m_clear);
    next(a);
    m_startExt = num(p.startExt, 0, 500, 3);
    m_startExt->setToolTip(QStringLiteral("Açık çizgi başı bu kadar geriye uzatılır."));
    field(a, 0, QStringLiteral("Başlangıç"), m_startExt);
    next(a);
    m_endExt = num(p.endExt, 0, 500, 3);
    field(a, 0, QStringLiteral("Bitiş"), m_endExt);
    next(a);
    m_overlap = num(p.overlap, 0, 500, 3);
    m_overlap->setToolTip(QStringLiteral("Kapalı çizgide başlangıcı geçip üst üste kesilen uzunluk."));
    field(a, 0, QStringLiteral("Taşma"), m_overlap);
    m_rampBtn = new QPushButton(QStringLiteral("Düzenle..."));
    field(a, 1, QStringLiteral("Rampa"), m_rampBtn);
    next(a);
    section(a, QStringLiteral("Giriş"));
    m_inAngle = num(p.leadInAngle, 0, 180, 2);
    m_inRadius = num(p.leadInRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_inAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_inRadius);
    next(a);
    m_inLength = num(p.leadInLength, 0, 500, 3);
    field(a, 0, QStringLiteral("Uzunluk"), m_inLength);
    next(a);
    section(a, QStringLiteral("Çıkış"));
    m_outAngle = num(p.leadSame ? p.leadInAngle : p.leadOutAngle, 0, 180, 2);
    m_outRadius = num(p.leadSame ? p.leadInRadius : p.leadOutRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_outAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_outRadius);
    next(a);
    m_outLength = num(p.leadSame ? p.leadInLength : p.leadOutLength, 0, 500, 3);
    field(a, 0, QStringLiteral("Uzunluk"), m_outLength);
    next(a);
    m_picLead = addTab(QStringLiteral("Yaklaşma"), a, 4);
    auto mirror = [this](QDoubleSpinBox *src, QDoubleSpinBox *dst) {
        connect(src, &QDoubleSpinBox::valueChanged, this, [this, dst](double v) {
            if (m_same->isChecked()) dst->setValue(v);
        });
        connect(dst, &QDoubleSpinBox::valueChanged, this, [this, dst] {
            if (dst->hasFocus() && m_same->isChecked()) m_same->setChecked(false);
        });
    };
    mirror(m_inAngle, m_outAngle);
    mirror(m_inLength, m_outLength);
    mirror(m_inRadius, m_outRadius);
    connect(m_leadType, &QComboBox::currentIndexChanged, this, &SlotDialog::refresh);
    connect(m_rampBtn, &QPushButton::clicked, this, [this] {
        ecsub::SubDialog s(this, QStringLiteral("Rampa"), QStringLiteral("Her pasoya dik dalmak yerine çizgi boyunca bu açıyla inilir; rampa kısmı sonra tam derinlikte tekrar kesilir."));
        auto *on = new QCheckBox(QStringLiteral("Rampa ile in"));
        on->setChecked(m_x.slotRamp);
        auto *ang = ecsub::spin(m_x.rampAngle, 0.5, 45, 1, QStringLiteral(" °"));
        auto *len = ecsub::spin(m_x.slotRampLen, 0, 1000, 2, QStringLiteral(" mm"));
        len->setSpecialValueText(QStringLiteral("Açıdan"));
        s.form->addRow(on);
        s.form->addRow(QStringLiteral("Açı"), ang);
        s.form->addRow(QStringLiteral("En fazla uzunluk"), len);
        if (!s.run()) return;
        m_x.slotRamp = on->isChecked();
        m_x.rampAngle = ang->value();
        m_x.slotRampLen = len->value();
        updateTips();
    });

    // =================== BAĞLANTILAR ===================
    Form b = newForm();
    m_long = radios(b, 0, QStringLiteral("Uzun Bağlantı Tipi"), {QStringLiteral("Optimize"), QStringLiteral("Emniyet Mesafesi")}, std::clamp(p.longLink, 0, 1));
    next(b);
    next(b);
    m_short = radios(b, 0, QStringLiteral("Kısa Bağlantı Tipi"), {QStringLiteral("Düz"), QStringLiteral("Basamak"), QStringLiteral("Yumuşak")}, std::clamp(p.shortLink, 0, 2));
    for (int k = 0; k < 3; ++k) next(b);
    m_shortDist = num(p.shortLinkDist, 0, 5000, 2);
    field(b, 0, QStringLiteral("Kısa Bağlantı Mesafesi"), m_shortDist);
    next(b);
    m_linkFeed = num(p.linkFeedPct, 1, 1000, 0);
    field(b, 0, QStringLiteral("İlerleme Yüzdesi"), m_linkFeed);
    next(b);
    m_fromSafety = check(b, 0, QStringLiteral("Emniyet Mesafesinden Yaklaş"), p.approachFromSafety);
    m_plungeFeed = check(b, 1, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    next(b);
    m_picLink = addTab(QStringLiteral("Bağlantılar"), b, 5);
    connect(m_long, &QButtonGroup::idClicked, this, &SlotDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &SlotDialog::refresh);

    finish(true, QStringLiteral("Kanal çizgileri (açık veya kapalı)"));
    keepExtra(m_x, [this] {
        updateTips();
        refresh();
    });
    updateTips();
    refresh();
}

void SlotDialog::updateTips() {
    m_rampBtn->setText(m_x.slotRamp ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle..."));
    m_rampBtn->setToolTip(m_x.slotRamp ? QStringLiteral("Rampa %1°").arg(m_x.rampAngle) : QStringLiteral("Rampa kapalı (dik dalış)"));
}

void SlotDialog::refresh() {
    if (!m_picLink) return;
    m_picGen->setPixmap(oppic::slot(m_strategy->checkedId() == 1, m_dir->currentIndex(), 230, 165));
    m_picDepth->setPixmap(oppic::slotDepth(m_final->value() > 1e-9, 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->currentIndex(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
}

void SlotDialog::applyParams(OpParams &p) const {
    p.ecLinks = true;
    p.slotRamp = m_x.slotRamp;
    p.rampAngle = m_x.rampAngle;
    p.slotRampLen = m_x.slotRampLen;
    p.slot3D = m_strategy->checkedId() == 1;
    p.slotDir = m_dir->currentIndex();
    p.cutDir = p.slotDir == 2 ? 1 : 0;
    p.order = m_order->currentIndex();
    p.features.clear();
    if (m_feature->currentIndex() > 0) p.features.push_back(m_feature->currentIndex() - 1);
    p.modelType = p.features.empty() ? 1 : 0;
    p.resolution = m_tol->value();
    p.noCollision = m_noColl->isChecked();
    p.comment = m_comment->text();
    p.endRetract = m_end->checkedId() == 0 ? 1 : m_end->checkedId() == 1 ? 2 : 0;
    p.zFromFeatures = m_linked->currentIndex() == 1;
    p.slotFeedApproach = m_feedAppr->isChecked();
    p.safeZ = m_safe->value();
    p.slotRetract = m_retract->value();
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value());
    p.stepDown = m_step->value();
    p.slotFinal = m_final->value();
    p.leadType = m_leadType->currentIndex();
    p.leadFeedPct = m_leadFeed->value();
    p.leadSame = m_same->isChecked();
    p.approachDist = m_clear->value();
    p.startExt = m_startExt->value();
    p.endExt = m_endExt->value();
    p.overlap = m_overlap->value();
    p.leadInAngle = m_inAngle->value();
    p.leadInLength = m_inLength->value();
    p.leadInRadius = m_inRadius->value();
    p.leadOutAngle = m_outAngle->value();
    p.leadOutLength = m_outLength->value();
    p.leadOutRadius = m_outRadius->value();
    p.longLink = m_long->checkedId();
    p.shortLink = m_short->checkedId();
    p.shortLinkDist = m_shortDist->value();
    p.linkFeedPct = m_linkFeed->value();
    p.approachFromSafety = m_fromSafety->isChecked();
    p.plungeAtFeed = m_plungeFeed->isChecked();
}

QString SlotDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul><li><b>Strateji</b>: 2D (sabit derinlik) / 3D (yüzeyi izler).</li>"
            "<li><b>İşleme yönü</b>: tek yön / zigzag / ters. <b>Bağlantı kontrolü</b>: en kısa / seçim sırası.</li>"
            "<li><b>Unsur adı</b>, <b>tolerans</b>, <b>çarpma kontrolünü iptal et</b>, <b>açıklama</b>.</li></ul>");
    case 1:
        return QStringLiteral(
            "<b>Derinlik</b><ul><li><b>İşlem sonunda</b>: dip / geri çekil / emniyet. <b>Bağlantılı derinlik</b>: unsurdan.</li>"
            "<li><b>Başlangıç / kesme derinliği</b>, <b>paso</b>, <b>son paso</b>, <b>geri çekilme</b>, <b>ilerleme hızıyla yaklaş</b>.</li></ul>");
    case 2:
        return QStringLiteral("<b>Yaklaşma</b><ul><li><b>Tip</b>, ilerleme yüzdesi, güvenlik mesafesi, başlangıç / bitiş uzatması, taşma, <b>rampa</b>, giriş / çıkış.</li></ul>");
    default:
        return QStringLiteral("<b>Bağlantılar</b><ul><li>Uzun: optimize / emniyet. Kısa: düz / basamak / yumuşak. İlerleme yüzdesi, emniyet mesafesinden yaklaş, ilerleme hızıyla dal.</li></ul>");
    }
}
