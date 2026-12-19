#include "ScallopDialog.h"
#include "TopDepth.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>

#include <algorithm>

ScallopDialog::ScallopDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent) {
    setWindowTitle(QStringLiteral("Sabit Aralıklı İşleme"));
    const OpParams &p = op.p;
    const bool ec = p.ecLinks;
    m_ncKeep = p.ncOutput;

    // =================== GENEL ===================
    Form g = newForm();
    m_dir = radios(g, 0, QStringLiteral("Yön"), {QStringLiteral("İçeriden-dışarı"), QStringLiteral("Dışarıdan-içeri")}, p.insideOut ? 0 : 1);
    next(g);
    next(g);
    m_selOnly = check(g, 0, QStringLiteral("İşlenecek Yüzeyi Seç"), ec ? p.selectedOnly : false);
    m_selOnly->setToolTip(QStringLiteral("İşaretli: yalnız seçili unsurlar (yüzeyler) işlenir. Değilse tüm model."));
    next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Karışık")}, ec ? std::clamp(p.cutDir, 0, 2) : (p.climb ? 0 : 1));
    m_cutDir->setToolTip(QStringLiteral("Aynı yönlü: halkalar saat yönünün tersine (tırmanma). Ters: saat yönünde. Karışık: halkadan halkaya değişir."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_ofs = num(p.allowance, -10, 10, 3);
    field(g, 0, QStringLiteral("Ofset"), m_ofs);
    next(g);
    m_stepOver = num(p.stepOverPct, 0.1, 100, 2);
    m_stepOver->setToolTip(QStringLiteral("Halkalar arası, yüzey üzerinde ölçülen uzaklık (takım çapının yüzdesi)."));
    field(g, 0, QStringLiteral("Yana Kayma %"), m_stepOver);
    next(g);
    m_scallop = num(p.scallopHeight, 0, 5, 4, QStringLiteral("Yok"));
    m_scallop->setToolTip(QStringLiteral("Verilirse halka aralığı bu talaş (tepe) yüksekliğine göre hesaplanır."));
    field(g, 0, QStringLiteral("Talaş Yüksekliği"), m_scallop);
    next(g);
    m_passes = new QSpinBox;
    m_passes->setRange(0, 100000);
    m_passes->setValue(std::max(0, p.passes));
    m_passes->setSpecialValueText(QStringLiteral("0 (tümü)"));
    m_passes->setToolTip(QStringLiteral("Sınırdan itibaren alınacak halka sayısı. 0: alanın tamamı."));
    field(g, 0, QStringLiteral("Paso Adedi"), m_passes);
    m_tol = num(p.resolution, 0.001, 1, 3);
    m_tol->setToolTip(QStringLiteral("Yol bu tolerans içinde sadeleştirilir."));
    field(g, 1, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_comment = new QLineEdit(p.comment);
    field(g, 0, QStringLiteral("Açıklama"), m_comment);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 7);
    connect(m_dir, &QButtonGroup::idClicked, this, &ScallopDialog::refresh);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_safe = num(p.safeZ, 0.5, 500, 2);
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_top = num(topdepth::toUi(p, ctx), -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("Bu yükseklikten yukarısı işlenmez. ") + QString::fromUtf8(topdepth::tip()));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(topdepth::depthToUi(p, ctx), 0, 2000, 3, QStringLiteral("Model tabanı"));
    m_bottom->setToolTip(QString::fromUtf8(topdepth::depthTip()));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_clip = check(d, 0, QStringLiteral("Çıkıntıyı Kırp"), p.clipOverhang);
    m_clip->setToolTip(QStringLiteral("Takım merkezinin model dışında kaldığı (yüzey olmayan) yerler işlenmez."));
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 4);

    // =================== KONTROL ===================
    Form c = newForm();
    m_minA = num(p.contactMin, 0, 90, 2);
    m_minA->setToolTip(QStringLiteral("Bundan yatık yüzeyler işlenmez (derece)."));
    field(c, 0, QStringLiteral("Minimum Temas Açısı"), m_minA);
    next(c);
    m_maxA = num(p.contactMax, 0, 90, 2);
    m_maxA->setToolTip(QStringLiteral("Bundan dik yüzeyler işlenmez (derece)."));
    field(c, 0, QStringLiteral("Maksimum Temas Açısı"), m_maxA);
    next(c);
    m_spline = check(c, 0, QStringLiteral("Spline Çıktısı"), p.ncOutput == 3);
    m_spline->setToolTip(QStringLiteral("İşaretli: yol sıkı toleransla yaylara oturtulur (yumuşak NC çıktısı)."));
    next(c);
    m_ofs3D = check(c, 0, QStringLiteral("3D Dikey Ofset Çıktısı"), p.offset3D);
    m_ofs3D->setToolTip(QStringLiteral("İşaretli: ofset yüzey normalinde (takım şişirilir). Değilse ofset düşeyde eklenir."));
    next(c);
    m_capHoles = check(c, 0, QStringLiteral("Delikleri Kapat"), p.capHoles);
    m_capHoles->setToolTip(QStringLiteral("Yüzeydeki delik unsurları ağzından kapatılır: takım deliğe inmeden üstünden geçer."));
    m_capDia = num(p.capMaxDia, 0, 500, 2);
    m_capDia->setToolTip(QStringLiteral("Bundan büyük delikler kapatılmaz (0 = hepsi)."));
    field(c, 1, QStringLiteral("En Büyük Delik Çapı"), m_capDia);
    next(c);
    section(c, QStringLiteral("Sınır Kontrolü"));
    m_bctrl = combo({QStringLiteral("Merkezde"), QStringLiteral("İçerde"), QStringLiteral("Dışarda")}, std::clamp(p.boundaryCtrl, 0, 2));
    field(c, 0, QStringLiteral("Takım Kontrolü"), m_bctrl);
    m_bofs = num(p.boundaryOffset, -100, 100, 3);
    field(c, 1, QStringLiteral("Ofset"), m_bofs);
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 4);

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadType = radios(a, 0, QStringLiteral("Tip"), {QStringLiteral("Yok"), QStringLiteral("Yatay"), QStringLiteral("Teğet"), QStringLiteral("Dikey"), QStringLiteral("İşleme Yönüne Dik")},
                        ec ? std::clamp(p.leadType, 0, 4) : 3, 5);
    for (int k = 0; k < 5; ++k) next(a);
    m_leadFeed = num(p.leadFeedPct, 1, 1000, 0);
    field(a, 0, QStringLiteral("İlerleme Yüzdesi"), m_leadFeed);
    next(a);
    m_same = check(a, 0, QStringLiteral("Giriş/Çıkış Aynı"), p.leadSame);
    next(a);
    section(a, QStringLiteral("Giriş"));
    m_inAngle = num(ec ? p.leadInAngle : 90, 0, 180, 2);
    m_inRadius = num(ec ? p.leadInRadius : 5, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_inAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_inRadius);
    next(a);
    m_inLength = num(ec ? p.leadInLength : 0, 0, 500, 3);
    field(a, 0, QStringLiteral("Uzunluk"), m_inLength);
    m_inLong = check(a, 1, QStringLiteral("Sadece Uzun Bağlantıda"), ec ? p.leadApply == 0 : false);
    next(a);
    section(a, QStringLiteral("Çıkış"));
    const bool sm = p.leadSame || !ec;
    m_outAngle = num(sm ? m_inAngle->value() : p.leadOutAngle, 0, 180, 2);
    m_outRadius = num(sm ? m_inRadius->value() : p.leadOutRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_outAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_outRadius);
    next(a);
    m_outLength = num(sm ? m_inLength->value() : p.leadOutLength, 0, 500, 3);
    field(a, 0, QStringLiteral("Uzunluk"), m_outLength);
    m_outLong = check(a, 1, QStringLiteral("Sadece Uzun Bağlantıda"), ec ? (p.leadOutApply < 0 ? p.leadApply == 0 : p.leadOutApply == 0) : false);
    next(a);
    m_picLead = addTab(QStringLiteral("Yaklaşma"), a, 5);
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
    connect(m_leadType, &QButtonGroup::idClicked, this, &ScallopDialog::refresh);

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
    m_clear = num(p.approachDist, 0.1, 100, 2);
    field(b, 0, QStringLiteral("Güvenlik Mesafesi"), m_clear);
    next(b);
    m_linkFeed = num(p.linkFeedPct, 1, 1000, 0);
    field(b, 0, QStringLiteral("İlerleme Yüzdesi"), m_linkFeed);
    next(b);
    m_plungeFeed = check(b, 0, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    next(b);
    m_picLink = addTab(QStringLiteral("Bağlantılar"), b, 5);
    connect(m_long, &QButtonGroup::idClicked, this, &ScallopDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &ScallopDialog::refresh);

    finish(true, QStringLiteral("Sınır (kapalı çizimler; seçilirse yalnız içleri işlenir)"));
    refresh();
}

void ScallopDialog::refresh() {
    if (!m_picLink) return;
    m_picGen->setPixmap(oppic::general(0, 230, 165));
    m_picDepth->setPixmap(oppic::depth(false, 230, 165));
    m_picCtrl->setPixmap(oppic::general(0, 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->checkedId(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
}

void ScallopDialog::applyParams(OpParams &p) const {
    p.ecLinks = true;
    p.insideOut = m_dir->checkedId() == 0;
    p.selectedOnly = m_selOnly->isChecked();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.allowance = m_ofs->value();
    p.useXYZAllowance = false;
    p.stepOverPct = m_stepOver->value();
    p.scallopHeight = m_scallop->value();
    p.passes = m_passes->value();
    p.resolution = m_tol->value();
    p.comment = m_comment->text();
    p.safeZ = m_safe->value();
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value());
    p.clipOverhang = m_clip->isChecked();
    p.contactMin = m_minA->value();
    p.contactMax = m_maxA->value();
    p.ncOutput = m_spline->isChecked() ? 3 : (m_ncKeep == 3 ? 0 : m_ncKeep);
    p.offset3D = m_ofs3D->isChecked();
    p.capHoles = m_capHoles->isChecked();
    p.capMaxDia = m_capDia->value();
    p.boundaryCtrl = m_bctrl->currentIndex();
    p.boundaryOffset = m_bofs->value();
    p.leadType = m_leadType->checkedId();
    p.leadFeedPct = m_leadFeed->value();
    p.leadSame = m_same->isChecked();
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
}

QString ScallopDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul><li>Halkalar işlenecek alanın sınırından, yüzey üzerinde (3D) eşit aralıklıdır; dik duvarlarda da yan paso sabit kalır.</li>"
            "<li><b>Yön</b>: içeriden dışarı / dışarıdan içeri. <b>İşleme yönü</b>: aynı (tırmanma) / ters / karışık. <b>Ofset</b>, <b>yana kayma</b> veya <b>talaş yüksekliği</b>, "
            "<b>paso adedi</b> (sınırdan kaç halka; 0 = tümü), <b>tolerans</b>.</li></ul>");
    case 1:
        return QStringLiteral("<b>Derinlik</b><ul><li>Emniyet, başlangıç / kesme derinliği (bu aralık dışı işlenmez), <b>çıkıntıyı kırp</b>.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul><li><b>Min / max temas açısı</b>: aralık dışındaki yüzeyler alan dışında kalır, halkalar o sınırdan başlar.</li>"
            "<li><b>Spline çıktısı</b>, <b>3D dikey ofset</b>, sınır kontrolü (merkezde / içerde / dışarda + ofset).</li></ul>");
    case 3:
        return QStringLiteral("<b>Yaklaşma</b><ul><li>Tip, ilerleme yüzdesi, giriş / çıkış açı, uzunluk, yarıçap, sadece uzun bağlantıda.</li></ul>");
    default:
        return QStringLiteral("<b>Bağlantılar</b><ul><li>Uzun: optimize / emniyet. Kısa: düz / basamak / yumuşak. Güvenlik mesafesi, ilerleme yüzdesi, ilerleme hızıyla dal.</li></ul>");
    }
}
