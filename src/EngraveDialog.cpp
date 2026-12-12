#include "EngraveDialog.h"
#include "TopDepth.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>

#include <algorithm>

EngraveDialog::EngraveDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_text(op.type == OpType::TextEngrave) {
    setWindowTitle(m_text ? QStringLiteral("Yazı Gravür İşleme") : QStringLiteral("Gravür İşleme"));
    const OpParams &p = op.p;
    const bool ec = p.ecLinks;
    m_openCurves = true;

    // =================== GENEL ===================
    Form g = newForm();
    const int model = ec ? std::clamp(p.engraveModel, 0, 2) : (p.modelType == 0 && !m_text ? 2 : 0);
    m_model = radios(g, 0, QStringLiteral("Model Tipi"), {QStringLiteral("Telkafes"), QStringLiteral("Yansıtma"), QStringLiteral("Unsurlar")}, model, 3);
    m_model->button(0)->setToolTip(QStringLiteral("Telkafes: çizgiler düz Z seviyesinde (başlangıç / kesme derinliği)."));
    m_model->button(1)->setToolTip(QStringLiteral("Yansıtma: çizgiler model yüzeyine izdüşürülür; derinlik yüzeyden ölçülür (3D model gerekir)."));
    m_model->button(2)->setToolTip(QStringLiteral("Unsurlar: seçili (yoksa tüm uygun) unsurların sınırları."));
    if (m_text) m_model->button(2)->setToolTip(QStringLiteral("Yazıda unsur kullanılmaz; telkafes gibi işlenir."));
    for (int k = 0; k < 3; ++k) next(g);
    m_strategy = radios(g, 0, QStringLiteral("Strateji"), {QStringLiteral("Zemin Temizle"), QStringLiteral("Finish"), QStringLiteral("Geometriyi İzle"), QStringLiteral("Merkezçizgisi")},
                        ec ? std::clamp(p.engraveStrategy, 0, 3) : 2, 4);
    m_strategy->button(0)->setToolTip(QStringLiteral("Kapalı çizgilerin (harflerin) içi ofset halkalarıyla boşaltılır."));
    m_strategy->button(1)->setToolTip(QStringLiteral("Yalnız sınır konturu (takım yarıçapı kadar içeride)."));
    m_strategy->button(2)->setToolTip(QStringLiteral("Takım merkezi çizginin üzerinde (klasik gravür)."));
    m_strategy->button(3)->setToolTip(QStringLiteral("V uçla merkez çizgisi oyma: içe ofsetler, derinlik genişliğe göre (dar yer sığ, geniş yer derin)."));
    for (int k = 0; k < 4; ++k) next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü")}, p.cutDir == 1 ? 1 : 0);
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_outer = check(g, 0, QStringLiteral("Dış Formu İşle"), p.engraveOuter);
    m_outer->setToolTip(QStringLiteral("Zemin temizlemede sınır konturu en sonda bir kez daha alınır (temiz kenar)."));
    next(g);
    m_ofs = num(p.allowance, -10, 10, 3);
    field(g, 0, QStringLiteral("Ofset"), m_ofs);
    m_stepOver = num(p.stepOverPct, 1, 100, 1);
    field(g, 1, QStringLiteral("Yana Kayma %"), m_stepOver);
    next(g);
    m_xyOfs = num(p.engraveXY, -10, 10, 3);
    m_xyOfs->setToolTip(QStringLiteral("Yalnız yana (XY) eklenen pay."));
    field(g, 0, QStringLiteral("XY Ofset"), m_xyOfs);
    m_tol = num(p.resolution, 0.001, 1, 3);
    field(g, 1, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_zOfs = num(p.zOffset, -10, 10, 3);
    m_zOfs->setToolTip(QStringLiteral("Kesim yüksekliğine eklenir (artı: sığ)."));
    field(g, 0, QStringLiteral("Z Ofset"), m_zOfs);
    m_comment = new QLineEdit(p.comment);
    field(g, 1, QStringLiteral("Açıklama"), m_comment);
    next(g);
    if (m_text) {
        section(g, QStringLiteral("Yazı"));
        m_txt = new QLineEdit(p.text);
        field(g, 0, QStringLiteral("Metin"), m_txt);
        m_font = new QFontComboBox;
        m_font->setCurrentFont(QFont(p.textFont));
        m_font->setToolTip(QStringLiteral("Windows'ta yüklü yazı tipleri."));
        field(g, 1, QStringLiteral("Yazı Tipi"), m_font);
        next(g);
        m_height = num(p.textHeight, 0.1, 1000, 2);
        m_height->setToolTip(QStringLiteral("Büyük harf yüksekliği (mm)."));
        field(g, 0, QStringLiteral("Yükseklik"), m_height);
        auto *st = new QWidget;
        auto *sh = new QHBoxLayout(st);
        sh->setContentsMargins(0, 0, 0, 0);
        m_bold = new QCheckBox(QStringLiteral("Kalın"));
        m_bold->setChecked(p.textBold);
        m_italic = new QCheckBox(QStringLiteral("İtalik"));
        m_italic->setChecked(p.textItalic);
        sh->addWidget(m_bold);
        sh->addWidget(m_italic);
        sh->addStretch();
        field(g, 1, QStringLiteral("Biçim"), st);
        next(g);
        m_tx = num(p.textX, -10000, 10000, 3);
        m_ty = num(p.textY, -10000, 10000, 3);
        field(g, 0, QStringLiteral("X"), m_tx);
        field(g, 1, QStringLiteral("Y"), m_ty);
        next(g);
        m_tang = num(p.textAngle, -360, 360, 2);
        field(g, 0, QStringLiteral("Açı"), m_tang);
        m_preview = new QLabel;
        m_preview->setMinimumHeight(40);
        field(g, 1, QStringLiteral("Önizleme"), m_preview);
        next(g);
        connect(m_txt, &QLineEdit::textChanged, this, &EngraveDialog::refresh);
        connect(m_font, &QFontComboBox::currentFontChanged, this, &EngraveDialog::refresh);
        connect(m_bold, &QCheckBox::toggled, this, &EngraveDialog::refresh);
        connect(m_italic, &QCheckBox::toggled, this, &EngraveDialog::refresh);
    }
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 7);
    connect(m_strategy, &QButtonGroup::idClicked, this, &EngraveDialog::refresh);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_safe = num(p.safeZ, 0.5, 500, 2);
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_top = num(topdepth::toUi(p, ctx), -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("Telkafeste gravürün başladığı yükseklik. Yansıtmada yalnız başlangıç ile kesme farkı (yüzeyden derinlik) kullanılır. ") + QString::fromUtf8(topdepth::tip()));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(topdepth::depthToUi(p, ctx, false), 0, 2000, 3);
    m_bottom->setToolTip(QStringLiteral("Başlangıç derinliğinden aşağı mm (ör. 5 = 5 mm derin)."));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_depth = num(p.engraveDepth, 0, 100, 3, QStringLiteral("Yok"));
    m_depth->setToolTip(QStringLiteral("Verilirse kesme derinliği yerine başlangıçtan bu kadar derin oyulur."));
    field(d, 0, QStringLiteral("Gravür Derinliği"), m_depth);
    m_clip = check(d, 1, QStringLiteral("Çıkıntıyı Kırp"), p.clipOverhang);
    m_clip->setToolTip(QStringLiteral("Yansıtmada model dışına, telkafeste ham parça dışına taşan kısımlar işlenmez."));
    next(d);
    m_step = num(p.stepDown, 0, 100, 3, QStringLiteral("Tek paso"));
    field(d, 0, QStringLiteral("Paso Miktarı"), m_step);
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 3);

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadType = radios(a, 0, QStringLiteral("Tip"), {QStringLiteral("Yok"), QStringLiteral("Yatay"), QStringLiteral("Teğet"), QStringLiteral("Dikey"), QStringLiteral("İşleme Yönüne Dik")},
                        ec ? std::clamp(p.leadType, 0, 4) : 0, 5);
    for (int k = 0; k < 5; ++k) next(a);
    m_leadFeed = num(p.leadFeedPct, 1, 1000, 0);
    field(a, 0, QStringLiteral("İlerleme Yüzdesi"), m_leadFeed);
    next(a);
    m_same = check(a, 0, QStringLiteral("Giriş/Çıkış Aynı"), p.leadSame);
    next(a);
    m_leadAngled = check(a, 0, QStringLiteral("Açılı Yaklaş"), p.leadAngled);
    next(a);
    section(a, QStringLiteral("Giriş"));
    m_inAngle = num(ec ? p.leadInAngle : 90, 0, 180, 2);
    m_inRadius = num(ec ? p.leadInRadius : 5, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_inAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_inRadius);
    next(a);
    m_inLength = num(ec ? p.leadInLength : 0, 0, 500, 3);
    field(a, 0, QStringLiteral("Uzunluk"), m_inLength);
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
    connect(m_leadType, &QButtonGroup::idClicked, this, &EngraveDialog::refresh);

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
    connect(m_long, &QButtonGroup::idClicked, this, &EngraveDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &EngraveDialog::refresh);

    finish(!m_text, QStringLiteral("Gravür çizgileri (açık veya kapalı)"));
    refresh();
}

void EngraveDialog::refresh() {
    if (!m_picLink) return;
    m_picGen->setPixmap(oppic::engrave(m_strategy->checkedId(), 230, 165));
    m_picDepth->setPixmap(oppic::slotDepth(false, 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->checkedId(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
    if (m_preview) {
        QFont f = m_font->currentFont();
        f.setPointSize(16);
        f.setBold(m_bold->isChecked());
        f.setItalic(m_italic->isChecked());
        m_preview->setFont(f);
        m_preview->setText(m_txt->text());
    }
}

void EngraveDialog::applyParams(OpParams &p) const {
    p.ecLinks = true;
    p.engraveModel = m_model->checkedId();
    p.modelType = p.engraveModel == 2 ? 0 : 1;
    p.engraveStrategy = m_strategy->checkedId();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.engraveOuter = m_outer->isChecked();
    p.allowance = m_ofs->value();
    p.useXYZAllowance = false;
    p.engraveXY = m_xyOfs->value();
    p.zOffset = m_zOfs->value();
    p.stepOverPct = m_stepOver->value();
    p.resolution = m_tol->value();
    p.comment = m_comment->text();
    if (m_text) {
        p.text = m_txt->text();
        p.textFont = m_font->currentFont().family();
        p.textHeight = m_height->value();
        p.textBold = m_bold->isChecked();
        p.textItalic = m_italic->isChecked();
        p.textX = m_tx->value();
        p.textY = m_ty->value();
        p.textAngle = m_tang->value();
    }
    p.safeZ = m_safe->value();
    p.useStockTop = false;
    p.limitBottom = true;
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value(), false);
    p.engraveDepth = m_depth->value();
    p.clipOverhang = m_clip->isChecked();
    p.stepDown = m_step->value();
    p.leadType = m_leadType->checkedId();
    p.leadFeedPct = m_leadFeed->value();
    p.leadSame = m_same->isChecked();
    p.leadAngled = m_leadAngled->isChecked();
    p.leadInAngle = m_inAngle->value();
    p.leadInLength = m_inLength->value();
    p.leadInRadius = m_inRadius->value();
    p.leadOutAngle = m_outAngle->value();
    p.leadOutLength = m_outLength->value();
    p.leadOutRadius = m_outRadius->value();
    p.longLink = m_long->checkedId();
    p.shortLink = m_short->checkedId();
    p.shortLinkDist = m_shortDist->value();
    p.approachDist = m_clear->value();
    p.linkFeedPct = m_linkFeed->value();
    p.plungeAtFeed = m_plungeFeed->isChecked();
}

QString EngraveDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul><li><b>Model tipi</b>: telkafes (düz) / yansıtma (yüzeye) / unsurlar.</li>"
            "<li><b>Strateji</b>: zemin temizle / finish / geometriyi izle / merkez çizgisi (V oyma).</li>"
            "<li><b>Dış formu işle</b>, <b>ofset</b>, <b>XY / Z ofset</b>, <b>yana kayma</b>, <b>tolerans</b>.</li>"
            "<li>Yazıda: metin, <b>yazı tipi</b> (Windows yazı tipleri), yükseklik, kalın / italik, konum, açı.</li></ul>");
    case 1:
        return QStringLiteral("<b>Derinlik</b><ul><li>Emniyet, başlangıç / kesme derinliği, <b>gravür derinliği</b>, <b>paso</b>, <b>çıkıntıyı kırp</b>.</li></ul>");
    case 2:
        return QStringLiteral("<b>Yaklaşma</b><ul><li>Tip, ilerleme yüzdesi, giriş / çıkış açı, uzunluk, yarıçap, açılı yaklaş.</li></ul>");
    default:
        return QStringLiteral("<b>Bağlantılar</b><ul><li>Uzun: optimize / emniyet. Kısa: düz / basamak / yumuşak. Güvenlik mesafesi, ilerleme yüzdesi, ilerleme hızıyla dal.</li></ul>");
    }
}
