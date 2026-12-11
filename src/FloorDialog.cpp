#include "FloorDialog.h"
#include "EcSub.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

#include <algorithm>

FloorDialog::FloorDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Taban Finish İşleme"));
    const OpParams &p = op.p;
    const bool ec = p.ecLinks;

    // =================== GENEL ===================
    Form g = newForm();
    m_model = radios(g, 0, QStringLiteral("Model Tipi"), {QStringLiteral("Çizgi"), QStringLiteral("Yüzey")}, p.modelType == 1 ? 0 : 1);
    m_model->button(0)->setToolTip(QStringLiteral("Çizgi: Sınır sayfasında seçili kapalı çizimlerin içindeki tabanlar."));
    m_model->button(1)->setToolTip(QStringLiteral("Yüzey: modeldeki tüm yatay tabanlar."));
    next(g);
    next(g);
    m_strategy = radios(g, 0, QStringLiteral("Strateji"), {QStringLiteral("Forma Göre"), QStringLiteral("Paralel"), QStringLiteral("Sadece Duvar Dibi")}, std::clamp(p.floorStrategy, 0, 2), 3);
    m_strategy->button(0)->setToolTip(QStringLiteral("Tabanın şekline göre içe doğru ofset halkaları."));
    m_strategy->button(1)->setToolTip(QStringLiteral("Açı yönünde paralel pasolar."));
    m_strategy->button(2)->setToolTip(QStringLiteral("Yalnız duvar dibinde tek kontur (köşe / duvar dibi temizliği)."));
    for (int k = 0; k < 3; ++k) next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Karışık")}, std::clamp(p.cutDir, 0, 2));
    m_cutDir->setToolTip(QStringLiteral("Aynı yönlü: tırmanma (duvar takımın sağında). Ters yönlü: karşı. Karışık: halka / paso değiştikçe yön değişir."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_stepOver = num(p.stepOverPct, 1, 100, 1);
    m_stepOver->setToolTip(QStringLiteral("Yan paso, takım çapının yüzdesi."));
    field(g, 0, QStringLiteral("Yana Kayma %"), m_stepOver);
    m_tol = num(p.resolution, 0.05, 1, 3);
    m_tol->setToolTip(QStringLiteral("Hesap toleransı (yükseklik haritası hücre boyu)."));
    field(g, 1, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_ofs = num(p.allowance, -10, 10, 3);
    m_ofs->setToolTip(QStringLiteral("Tabanda ve duvarda bırakılan pay."));
    field(g, 0, QStringLiteral("Ofset"), m_ofs);
    m_comment = new QLineEdit(p.comment);
    m_comment->setToolTip(QStringLiteral("G-koda yorum satırı olarak yazılır."));
    field(g, 1, QStringLiteral("Açıklama"), m_comment);
    next(g);
    m_angle = num(p.angleDeg, -360, 360, 2);
    m_angle->setToolTip(QStringLiteral("Paralel stratejide pasoların X eksenine göre açısı."));
    field(g, 0, QStringLiteral("Açı"), m_angle);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 5);
    connect(m_strategy, &QButtonGroup::idClicked, this, &FloorDialog::refresh);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_end = radios(d, 0, QStringLiteral("İşlem Sonunda"), {QStringLiteral("Dip"), QStringLiteral("Emniyet Mesafesi")}, p.endRetract == 1 ? 0 : 1);
    next(d);
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    m_safe->setToolTip(QStringLiteral("Hızlı hareket yüksekliği: ham parça üstünden yukarı."));
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_top = num(p.useStockTop ? -2001 : p.topZ, -2001, 2000, 3, QStringLiteral("Kütük üstü"));
    m_top->setToolTip(QStringLiteral("Bu yükseklikten yukarıdaki tabanlar işlenmez. En küçük değer: sınırsız (kütük üstü)."));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(p.limitBottom ? p.bottomZ : -2000, -2000, 2000, 3, QStringLiteral("Model tabanı"));
    m_bottom->setToolTip(QStringLiteral("Bu yükseklikten aşağıdaki tabanlar işlenmez. En küçük değer: sınırsız."));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 4);

    // =================== KONTROL ===================
    Form c = newForm();
    m_closeOpen = check(c, 0, QStringLiteral("Açık Cepleri Kapa"), p.closeOpenPockets);
    m_closeOpen->setToolTip(QStringLiteral("İşaretli: takım model sınırında kalır. Değilse açık kenarlarda takım model dışına taşar (kenar tam temizlenir)."));
    next(c);
    m_final = check(c, 0, QStringLiteral("Son Paso Ekle"), p.floorFinalPass);
    m_final->setToolTip(QStringLiteral("Duvar dibi konturu en sonda ayrı paso olarak alınır."));
    next(c);
    m_island = check(c, 0, QStringLiteral("Ada"), p.floorIslands);
    m_island->setToolTip(QStringLiteral("İşaretli: ada (çevresi alçak plato) üstleri de işlenir. Değilse atlanır."));
    next(c);
    m_noRound = check(c, 0, QStringLiteral("Yuvarlamayı Önle"), p.floorNoRound);
    m_noRound->setToolTip(QStringLiteral("Ofset halkalarının köşeleri yuvarlatılmaz (keskin köşe)."));
    next(c);
    m_ncOut = radios(c, 0, QStringLiteral("NC Çıktı Tipi"), {QStringLiteral("Yok"), QStringLiteral("Çizgi Yay"), QStringLiteral("Spline")}, p.ncOutput == 3 ? 2 : p.ncOutput == 2 ? 1 : 0, 3);
    m_ncOut->button(0)->setToolTip(QStringLiteral("Post ayarı."));
    m_ncOut->button(1)->setToolTip(QStringLiteral("Doğrular G1, yaylar G2 / G3."));
    m_ncOut->button(2)->setToolTip(QStringLiteral("Eğriler 0,005 mm toleransla G2 / G3 yaylarına oturtulur (M80'de spline yerine)."));
    for (int k = 0; k < 3; ++k) next(c);
    m_wallOfs = num(p.wallOffset, 0, 100, 3);
    m_wallOfs->setToolTip(QStringLiteral("Takım duvarlardan bu kadar ek uzak durur (duvar payı)."));
    field(c, 0, QStringLiteral("Duvar Ofseti"), m_wallOfs);
    m_minW = num(p.floorMinWidth, 0, 5000, 3);
    m_minW->setToolTip(QStringLiteral("Bundan dar tabanlar atlanır."));
    field(c, 1, QStringLiteral("Minimum Genişlik"), m_minW);
    next(c);
    section(c, QStringLiteral("Sınır Kontrolü"));
    m_bctrl = radios(c, 0, QStringLiteral("Takım Kontrolü"), {QStringLiteral("Merkezde"), QStringLiteral("İçerde"), QStringLiteral("Dışarda")}, std::clamp(p.boundaryCtrl, 0, 2), 3);
    m_bofs = num(p.boundaryOffset, -100, 100, 3);
    field(c, 1, QStringLiteral("Ofset"), m_bofs);
    for (int k = 0; k < 3; ++k) next(c);
    m_interBtn = new QPushButton(QStringLiteral("Düzenle..."));
    m_angledBtn = new QPushButton(QStringLiteral("Düzenle..."));
    field(c, 0, QStringLiteral("Ara Taban Finish"), m_interBtn);
    field(c, 1, QStringLiteral("Açılı Kesim"), m_angledBtn);
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 6);
    connect(m_interBtn, &QPushButton::clicked, this, [this] {
        ecsub::SubDialog s(this, QStringLiteral("Ara Taban Finish"), QStringLiteral("Her taban, üstünden başlayarak bu kadar pasoda (aralıkla) alınır. Paso sayısı 1: tek paso."));
        auto *n = new QSpinBox;
        n->setRange(1, 20);
        n->setValue(m_x.floorPasses);
        auto *st = ecsub::spin(m_x.floorPassStep, 0.001, 20, 3, QStringLiteral(" mm"));
        s.form->addRow(QStringLiteral("Paso sayısı"), n);
        s.form->addRow(QStringLiteral("Paso aralığı"), st);
        if (!s.run()) return;
        m_x.floorPasses = n->value();
        m_x.floorPassStep = st->value();
        updateTips();
    });
    connect(m_angledBtn, &QPushButton::clicked, this, [this] {
        ecsub::SubDialog s(this, QStringLiteral("Açılı Kesim"), QStringLiteral("Her kesime güvenlik mesafesi yüksekliğinden bu açıyla inilir; inilen kısım taban seviyesinde tekrar kesilir."));
        auto *on = new QCheckBox(QStringLiteral("Açılı kesim"));
        on->setChecked(m_x.angledCut);
        auto *ang = ecsub::spin(m_x.angledDeg, 0.5, 45, 1, QStringLiteral(" °"));
        s.form->addRow(on);
        s.form->addRow(QStringLiteral("Açı"), ang);
        if (!s.run()) return;
        m_x.angledCut = on->isChecked();
        m_x.angledDeg = ang->value();
        updateTips();
    });

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadType = combo({QStringLiteral("Yok"), QStringLiteral("Yatay"), QStringLiteral("Teğet"), QStringLiteral("Dikey"), QStringLiteral("İşleme Yönüne Dik")}, ec ? std::clamp(p.leadType, 0, 4) : 1);
    field(a, 0, QStringLiteral("Tip"), m_leadType);
    next(a);
    m_startExt = num(p.startExt, 0, 500, 3);
    m_startExt->setToolTip(QStringLiteral("Kesim başlangıcı geriye uzatılır (modele girmeyecek kadar)."));
    field(a, 0, QStringLiteral("Başlangıç"), m_startExt);
    next(a);
    m_endExt = num(p.endExt, 0, 500, 3);
    field(a, 0, QStringLiteral("Bitiş"), m_endExt);
    next(a);
    m_overlap = num(p.overlap, 0, 500, 3);
    m_overlap->setToolTip(QStringLiteral("Kapalı konturda başlangıcı geçip üst üste kesilen uzunluk."));
    field(a, 0, QStringLiteral("Taşma"), m_overlap);
    next(a);
    m_leadFeed = num(p.leadFeedPct, 1, 1000, 0);
    field(a, 0, QStringLiteral("İlerleme Yüzdesi"), m_leadFeed);
    m_same = check(a, 1, QStringLiteral("Giriş/Çıkış Aynı"), p.leadSame);
    next(a);
    m_leadAngled = check(a, 0, QStringLiteral("Açılı Yaklaş"), p.leadAngled);
    next(a);
    section(a, QStringLiteral("Giriş"));
    m_inAngle = num(ec ? p.leadInAngle : 90, 0, 180, 2);
    m_inLength = num(ec ? p.leadInLength : 0, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_inAngle);
    field(a, 1, QStringLiteral("Uzunluk"), m_inLength);
    next(a);
    m_inRadius = num(ec ? p.leadInRadius : 5, 0, 500, 3);
    field(a, 0, QStringLiteral("Yaklaşma Yarıçapı"), m_inRadius);
    m_inLong = check(a, 1, QStringLiteral("Sadece Uzun Bağlantıda"), p.leadApply == 0);
    next(a);
    section(a, QStringLiteral("Çıkış"));
    const bool sm = p.leadSame || !ec;
    m_outAngle = num(sm ? m_inAngle->value() : p.leadOutAngle, 0, 180, 2);
    m_outLength = num(sm ? m_inLength->value() : p.leadOutLength, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_outAngle);
    field(a, 1, QStringLiteral("Uzunluk"), m_outLength);
    next(a);
    m_outRadius = num(sm ? m_inRadius->value() : p.leadOutRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Yaklaşma Yarıçapı"), m_outRadius);
    m_outLong = check(a, 1, QStringLiteral("Sadece Uzun Bağlantıda"), p.leadOutApply < 0 ? p.leadApply == 0 : p.leadOutApply == 0);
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
    connect(m_leadType, &QComboBox::currentIndexChanged, this, &FloorDialog::refresh);

    // =================== BAĞLANTILAR ===================
    Form b = newForm();
    m_long = radios(b, 0, QStringLiteral("Uzun Bağlantı Tipi"), {QStringLiteral("Optimize"), QStringLiteral("Emniyet Mesafesi")}, std::clamp(p.longLink, 0, 1));
    next(b);
    next(b);
    m_short = radios(b, 0, QStringLiteral("Kısa Bağlantı Tipi"), {QStringLiteral("Düz"), QStringLiteral("Basamak"), QStringLiteral("Yumuşak")}, std::clamp(p.shortLink, 0, 2));
    for (int k = 0; k < 3; ++k) next(b);
    m_shortDist = num(p.shortLinkDist, 0, 5000, 2);
    field(b, 0, QStringLiteral("Kısa Bağlantı Mesafesi"), m_shortDist);
    m_fromSafety = check(b, 1, QStringLiteral("Emniyet Mesafesinden Yaklaş"), p.approachFromSafety);
    next(b);
    m_clear = num(p.approachDist, 0.1, 100, 2);
    field(b, 0, QStringLiteral("Güvenlik Mesafesi"), m_clear);
    next(b);
    m_linkFeed = num(p.linkFeedPct, 1, 1000, 0);
    field(b, 0, QStringLiteral("İlerleme Yüzdesi"), m_linkFeed);
    next(b);
    m_plungeFeed = check(b, 0, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    next(b);
    m_picLink = addTab(QStringLiteral("Bağlantılar"), b, 5);
    connect(m_long, &QButtonGroup::idClicked, this, &FloorDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &FloorDialog::refresh);

    finish(true, QStringLiteral("Çizgi (model tipi Çizgi iken işleme sınırı olan kapalı çizimler)"));
    updateTips();
    refresh();
}

void FloorDialog::updateTips() {
    m_interBtn->setText(m_x.floorPasses > 1 ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle..."));
    m_interBtn->setToolTip(m_x.floorPasses > 1 ? QStringLiteral("%1 paso, aralık %2 mm").arg(m_x.floorPasses).arg(m_x.floorPassStep) : QStringLiteral("Tek paso"));
    m_angledBtn->setText(m_x.angledCut ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle..."));
    m_angledBtn->setToolTip(m_x.angledCut ? QStringLiteral("Açılı kesim %1°").arg(m_x.angledDeg) : QStringLiteral("Açılı kesim kapalı"));
}

void FloorDialog::refresh() {
    if (!m_picLink) return;
    m_picGen->setPixmap(oppic::general(m_strategy->checkedId() == 1 ? 1 : 0, 230, 165));
    m_picDepth->setPixmap(oppic::depth(true, 230, 165));
    m_picCtrl->setPixmap(oppic::general(0, 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->currentIndex(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
}

void FloorDialog::applyParams(OpParams &p) const {
    p.ecLinks = true;
    p.floorPasses = m_x.floorPasses;
    p.floorPassStep = m_x.floorPassStep;
    p.angledCut = m_x.angledCut;
    p.angledDeg = m_x.angledDeg;
    p.modelType = m_model->checkedId() == 0 ? 1 : 0;
    p.floorStrategy = m_strategy->checkedId();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.stepOverPct = m_stepOver->value();
    p.resolution = m_tol->value();
    p.allowance = m_ofs->value();
    p.useXYZAllowance = false;
    p.comment = m_comment->text();
    p.angleDeg = m_angle->value();
    p.endRetract = m_end->checkedId() == 0 ? 1 : 0;
    p.safeZ = m_safe->value();
    p.useStockTop = m_top->value() <= m_top->minimum() + 1e-9;
    if (!p.useStockTop) p.topZ = m_top->value();
    p.limitBottom = m_bottom->value() > m_bottom->minimum() + 1e-9;
    if (p.limitBottom) p.bottomZ = m_bottom->value();
    p.closeOpenPockets = m_closeOpen->isChecked();
    p.floorFinalPass = m_final->isChecked();
    p.floorIslands = m_island->isChecked();
    p.floorNoRound = m_noRound->isChecked();
    p.ncOutput = m_ncOut->checkedId() == 2 ? 3 : m_ncOut->checkedId() == 1 ? 2 : 0;
    p.wallOffset = m_wallOfs->value();
    p.floorMinWidth = m_minW->value();
    p.boundaryCtrl = m_bctrl->checkedId();
    p.boundaryOffset = m_bofs->value();
    p.leadType = m_leadType->currentIndex();
    p.startExt = m_startExt->value();
    p.endExt = m_endExt->value();
    p.overlap = m_overlap->value();
    p.leadFeedPct = m_leadFeed->value();
    p.leadSame = m_same->isChecked();
    p.leadAngled = m_leadAngled->isChecked();
    p.leadInAngle = m_inAngle->value();
    p.leadInLength = m_inLength->value();
    p.leadInRadius = m_inRadius->value();
    p.leadOutAngle = m_outAngle->value();
    p.leadOutLength = m_outLength->value();
    p.leadOutRadius = m_outRadius->value();
    p.leadApply = m_inLong->isChecked() ? 0 : 1;
    p.leadOutApply = m_outLong->isChecked() ? 0 : 1;
    p.longLink = m_long->checkedId();
    p.shortLink = m_short->checkedId();
    p.shortLinkDist = m_shortDist->value();
    p.approachDist = m_clear->value();
    p.linkFeedPct = m_linkFeed->value();
    p.plungeAtFeed = m_plungeFeed->isChecked();
    p.approachFromSafety = m_fromSafety->isChecked();
}

QString FloorDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul><li><b>Strateji</b>: forma göre (ofset halkaları), paralel (açı yönünde), sadece duvar dibi.</li>"
            "<li><b>İşleme yönü</b>, <b>yana kayma %</b>, <b>ofset</b> (pay), <b>açı</b>, <b>tolerans</b>, <b>açıklama</b>.</li></ul>");
    case 1:
        return QStringLiteral("<b>Derinlik</b><ul><li><b>İşlem sonunda</b>: dip / emniyet. <b>Başlangıç / kesme derinliği</b>: bu aralıktaki tabanlar işlenir.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul><li><b>Açık cepleri kapa</b>, <b>son paso ekle</b> (duvar dibi sonda), <b>ada</b> (plato üstleri), <b>yuvarlamayı önle</b>.</li>"
            "<li><b>NC çıktı tipi</b>, <b>duvar ofseti</b>, <b>minimum genişlik</b>, <b>sınır kontrolü</b>.</li>"
            "<li><b>Ara taban finish</b>: aynı tabana birkaç paso. <b>Açılı kesim</b>: kesime eğimle iniş.</li></ul>");
    case 3:
        return QStringLiteral("<b>Yaklaşma</b><ul><li><b>Tip</b>, <b>başlangıç / bitiş uzatması</b>, <b>taşma</b>, giriş / çıkış açı, uzunluk, yarıçap, sadece uzun bağlantıda.</li></ul>");
    default:
        return QStringLiteral("<b>Bağlantılar</b><ul><li>Uzun: optimize / emniyet. Kısa: düz / basamak / yumuşak. Güvenlik mesafesi, ilerleme yüzdesi, ilerleme hızıyla dal, emniyet mesafesinden yaklaş.</li></ul>");
    }
}
