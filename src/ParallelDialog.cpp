#include "ParallelDialog.h"
#include "TopDepth.h"
#include "EcSub.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>

#include <algorithm>

ParallelDialog::ParallelDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Paralel İşleme"));
    const OpParams &p = op.p;
    const bool ec = p.ecLinks;

    // =================== GENEL ===================
    Form g = newForm();
    m_selOnly = check(g, 0, QStringLiteral("İşlenecek Yüzeyi Seç"), ec ? p.selectedOnly : false);
    m_selOnly->setToolTip(QStringLiteral("İşaretli: yalnız seçili unsurlar (yüzeyler) işlenir. Değilse tüm model."));
    next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Karışık")}, ec ? std::clamp(p.cutDir, 0, 2) : 2);
    m_cutDir->setToolTip(QStringLiteral("Aynı / ters yönlü: tüm pasolar tek yönde (açı yönünde / tersinde). Karışık: zikzak."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_ofs = num(p.allowance, -10, 10, 3);
    field(g, 0, QStringLiteral("Ofset"), m_ofs);
    next(g);
    m_stepOver = num(p.stepOverPct, 0.1, 100, 2);
    field(g, 0, QStringLiteral("Yana Kayma %"), m_stepOver);
    next(g);
    m_scallop = num(p.scallopHeight, 0, 5, 4, QStringLiteral("Yok"));
    m_scallop->setToolTip(QStringLiteral("Verilirse yan paso bu talaş (tepe) yüksekliğine göre hesaplanır."));
    field(g, 0, QStringLiteral("Talaş Yüksekliği"), m_scallop);
    next(g);
    m_angle = num(p.angleDeg, -360, 360, 2);
    m_angle->setToolTip(QStringLiteral("Pasoların X eksenine göre açısı (her açı)."));
    field(g, 0, QStringLiteral("Açı"), m_angle);
    next(g);
    m_millType = combo({QStringLiteral("Sol"), QStringLiteral("Sağ")}, std::clamp(p.millStart, 0, 1));
    m_millType->setToolTip(QStringLiteral("Pasolar alanın solundan (küçük taraf) veya sağından başlar."));
    field(g, 0, QStringLiteral("Frezeleme Tipi"), m_millType);
    next(g);
    m_tol = num(p.resolution, 0.001, 1, 3);
    m_tol->setToolTip(QStringLiteral("Yol bu tolerans içinde sadeleştirilir."));
    field(g, 0, QStringLiteral("Tolerans"), m_tol);
    m_comment = new QLineEdit(p.comment);
    field(g, 1, QStringLiteral("Açıklama"), m_comment);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 7);
    connect(m_angle, &QDoubleSpinBox::valueChanged, this, &ParallelDialog::refresh);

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
    m_step = num(ec ? p.stepDown : 0, 0, 100, 3, QStringLiteral("Tek paso"));
    m_step->setToolTip(QStringLiteral("Verilirse yüzey ham parça üstünden bu adımlarla inen pasolarla alınır (her paso bir öncekinin altını keser)."));
    field(d, 0, QStringLiteral("Paso Miktarı"), m_step);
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
    m_noFlat = check(c, 0, QStringLiteral("Düzlemsel Alanlar Hariç"), p.excludeFlat);
    next(c);
    m_noOuter = check(c, 0, QStringLiteral("Dış Kenarları Yoksay"), p.ignoreOuter);
    m_noOuter->setToolTip(QStringLiteral("Takım model dış kenarlarından yarıçapı kadar içeride kalır (kenardan dönmez)."));
    next(c);
    m_ncOut = combo({QStringLiteral("Yok"), QStringLiteral("Çizgi Yay"), QStringLiteral("Spline")}, p.ncOutput == 3 ? 2 : p.ncOutput == 2 ? 1 : 0);
    field(c, 0, QStringLiteral("NC Çıktı Tipi"), m_ncOut);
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
    section(c, QStringLiteral("Köşeler"));
    m_steepBtn = new QPushButton;
    m_upDownBtn = new QPushButton;
    m_extBtn = new QPushButton;
    m_cornerBtn = new QPushButton;
    m_checkBtn = new QPushButton;
    m_pointBtn = new QPushButton;
    field(c, 0, QStringLiteral("Dikey"), m_steepBtn);
    field(c, 1, QStringLiteral("Yukarı/Aşağı Kesim"), m_upDownBtn);
    next(c);
    field(c, 0, QStringLiteral("Uzatma"), m_extBtn);
    field(c, 1, QStringLiteral("Köşeler"), m_cornerBtn);
    next(c);
    field(c, 0, QStringLiteral("Kontrol Yüzeyleri"), m_checkBtn);
    field(c, 1, QStringLiteral("Nokta Dağılımı"), m_pointBtn);
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 6);
    using ecsub::SubDialog;
    using ecsub::spin;
    connect(m_steepBtn, &QPushButton::clicked, this, [this] {
        SubDialog s(this, QStringLiteral("Dikey"), QStringLiteral("Dik alanlarda (eğim bu açının üstünde) pasolara dik ek pasolar alınır; paralel pasoların seyrek kaldığı duvarlar temizlenir."));
        auto *on = new QCheckBox(QStringLiteral("Dik alanlarda çapraz pasolar"));
        on->setChecked(m_x.steepCross);
        auto *ang = spin(m_x.steepAngle, 1, 89, 1, QStringLiteral(" °"));
        s.form->addRow(on);
        s.form->addRow(QStringLiteral("Dik alan açısı"), ang);
        if (!s.run()) return;
        m_x.steepCross = on->isChecked();
        m_x.steepAngle = ang->value();
        updateTips();
    });
    connect(m_upDownBtn, &QPushButton::clicked, this, [this] {
        SubDialog s(this, QStringLiteral("Yukarı/Aşağı Kesim"), QStringLiteral("Hareket yönünde yükselen (yukarı) veya alçalan (aşağı) kesimlerden yalnız biri alınabilir."));
        auto *cb = new QComboBox;
        cb->addItems({QStringLiteral("İkisi de"), QStringLiteral("Yalnız yukarı"), QStringLiteral("Yalnız aşağı")});
        cb->setCurrentIndex(std::clamp(m_x.upDown, 0, 2));
        s.form->addRow(QStringLiteral("Kesim"), cb);
        if (!s.run()) return;
        m_x.upDown = cb->currentIndex();
        updateTips();
    });
    connect(m_extBtn, &QPushButton::clicked, this, [this] {
        SubDialog s(this, QStringLiteral("Uzatma"), QStringLiteral("Pasolar başında ve sonunda hareket doğrultusunda uzatılır (yüzeye girmeyecek kadar)."));
        auto *a = spin(m_x.startExt, 0, 500, 3, QStringLiteral(" mm"));
        auto *b = spin(m_x.endExt, 0, 500, 3, QStringLiteral(" mm"));
        s.form->addRow(QStringLiteral("Başlangıç"), a);
        s.form->addRow(QStringLiteral("Bitiş"), b);
        if (!s.run()) return;
        m_x.startExt = a->value();
        m_x.endExt = b->value();
        updateTips();
    });
    connect(m_cornerBtn, &QPushButton::clicked, this, [this] {
        SubDialog s(this, QStringLiteral("Köşeler"), QStringLiteral("Tepe ve çukurlarda (yolun keskin döndüğü yerler) ilerleme düşürülür."));
        auto *slow = new QCheckBox(QStringLiteral("Köşede yavaşla"));
        slow->setChecked(m_x.cornerSlow);
        auto *ang = spin(m_x.cornerAngle, 1, 179, 1, QStringLiteral(" °"));
        auto *pct = spin(m_x.cornerFeedPct, 1, 100, 0, QStringLiteral(" %"));
        auto *dist = spin(m_x.cornerDist, 0.01, 100, 2, QStringLiteral(" mm"));
        s.form->addRow(slow);
        s.form->addRow(QStringLiteral("Köşe açısı (altı)"), ang);
        s.form->addRow(QStringLiteral("İlerleme"), pct);
        s.form->addRow(QStringLiteral("Mesafe"), dist);
        if (!s.run()) return;
        m_x.cornerSlow = slow->isChecked();
        m_x.cornerAngle = ang->value();
        m_x.cornerFeedPct = pct->value();
        m_x.cornerDist = dist->value();
        updateTips();
    });
    connect(m_checkBtn, &QPushButton::clicked, this, [this] {
        SubDialog s(this, QStringLiteral("Kontrol Yüzeyleri"), QStringLiteral("İşaretli kapalı çizimlerin içine takım girmez (takım yarıçapı + boşluk)."));
        auto *list = new QListWidget;
        list->setMinimumSize(360, 180);
        if (m_ctx.drawing)
            for (size_t i = 0; i < m_ctx.drawing->items.size(); ++i) {
                const Polyline2D &pl = m_ctx.drawing->items[i];
                if (!pl.closed) continue;
                auto *it = new QListWidgetItem(QStringLiteral("Çizim %1  %2").arg(i + 1).arg(pl.describe()));
                it->setData(Qt::UserRole, static_cast<int>(i));
                it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                it->setCheckState(std::find(m_x.checkGeom.begin(), m_x.checkGeom.end(), static_cast<int>(i)) != m_x.checkGeom.end() ? Qt::Checked : Qt::Unchecked);
                list->addItem(it);
            }
        if (list->count() == 0) list->addItem(QStringLiteral("(kapalı çizim yok)"));
        auto *clr = spin(m_x.checkClear, 0, 100, 2, QStringLiteral(" mm"));
        s.form->addRow(list);
        s.form->addRow(QStringLiteral("Boşluk"), clr);
        if (!s.run()) return;
        m_x.checkGeom.clear();
        for (int r = 0; r < list->count(); ++r)
            if (list->item(r)->checkState() == Qt::Checked) m_x.checkGeom.push_back(list->item(r)->data(Qt::UserRole).toInt());
        m_x.checkClear = clr->value();
        updateTips();
    });
    connect(m_pointBtn, &QPushButton::clicked, this, [this] {
        SubDialog s(this, QStringLiteral("Nokta Dağılımı"), QStringLiteral("Yol noktaları arası en fazla bu kadar olur (düz kısımlarda da ara nokta; makine ileri bakışı için)."));
        auto *d2 = spin(m_x.maxPointDist, 0, 100, 3, QStringLiteral(" mm"));
        d2->setSpecialValueText(QStringLiteral("Sınırsız"));
        s.form->addRow(QStringLiteral("En büyük aralık"), d2);
        if (!s.run()) return;
        m_x.maxPointDist = d2->value();
        updateTips();
    });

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
    connect(m_leadType, &QButtonGroup::idClicked, this, &ParallelDialog::refresh);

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
    connect(m_long, &QButtonGroup::idClicked, this, &ParallelDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &ParallelDialog::refresh);

    finish(true, QStringLiteral("Sınır (kapalı çizimler; seçilirse yalnız içleri işlenir)"));
    keepExtra(m_x, [this] {
        updateTips();
        refresh();
    });
    updateTips();
    refresh();
}

void ParallelDialog::updateTips() {
    auto mark = [](QPushButton *b, bool on, const QString &tip) {
        b->setText(on ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle..."));
        b->setToolTip(tip);
    };
    mark(m_steepBtn, m_x.steepCross, m_x.steepCross ? QStringLiteral("Çapraz pasolar, %1° üstü").arg(m_x.steepAngle) : QStringLiteral("Kapalı"));
    static const char *ud[] = {"İkisi de", "Yalnız yukarı", "Yalnız aşağı"};
    mark(m_upDownBtn, m_x.upDown != 0, QString::fromUtf8(ud[std::clamp(m_x.upDown, 0, 2)]));
    mark(m_extBtn, m_x.startExt > 1e-9 || m_x.endExt > 1e-9, QStringLiteral("Başlangıç %1, bitiş %2 mm").arg(m_x.startExt).arg(m_x.endExt));
    mark(m_cornerBtn, m_x.cornerSlow, m_x.cornerSlow ? QStringLiteral("Köşede %%1 ilerleme").arg(m_x.cornerFeedPct) : QStringLiteral("Kapalı"));
    mark(m_checkBtn, !m_x.checkGeom.empty(), QStringLiteral("%1 kontrol çizimi").arg(m_x.checkGeom.size()));
    mark(m_pointBtn, m_x.maxPointDist > 1e-9, m_x.maxPointDist > 1e-9 ? QStringLiteral("En fazla %1 mm").arg(m_x.maxPointDist) : QStringLiteral("Sınırsız"));
}

void ParallelDialog::refresh() {
    if (!m_picLink) return;
    m_picGen->setPixmap(oppic::faceGeneral(1, m_angle->value(), 230, 165));
    m_picDepth->setPixmap(oppic::depth(false, 230, 165));
    m_picCtrl->setPixmap(oppic::general(1, 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->checkedId(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
}

void ParallelDialog::applyParams(OpParams &p) const {
    p.ecLinks = true;
    p.steepCross = m_x.steepCross;
    p.steepAngle = m_x.steepAngle;
    p.upDown = m_x.upDown;
    p.startExt = m_x.startExt;
    p.endExt = m_x.endExt;
    p.cornerSlow = m_x.cornerSlow;
    p.cornerAngle = m_x.cornerAngle;
    p.cornerFeedPct = m_x.cornerFeedPct;
    p.cornerDist = m_x.cornerDist;
    p.checkGeom = m_x.checkGeom;
    p.checkClear = m_x.checkClear;
    p.maxPointDist = m_x.maxPointDist;
    p.selectedOnly = m_selOnly->isChecked();
    p.cutDir = m_cutDir->currentIndex();
    p.allowance = m_ofs->value();
    p.useXYZAllowance = false;
    p.stepOverPct = m_stepOver->value();
    p.scallopHeight = m_scallop->value();
    p.angleDeg = m_angle->value();
    p.millStart = m_millType->currentIndex();
    p.resolution = m_tol->value();
    p.comment = m_comment->text();
    p.safeZ = m_safe->value();
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value());
    p.stepDown = m_step->value();
    p.clipOverhang = m_clip->isChecked();
    p.contactMin = m_minA->value();
    p.contactMax = m_maxA->value();
    p.excludeFlat = m_noFlat->isChecked();
    p.ignoreOuter = m_noOuter->isChecked();
    p.ncOutput = m_ncOut->currentIndex() == 2 ? 3 : m_ncOut->currentIndex() == 1 ? 2 : 0;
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

QString ParallelDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul><li><b>İşlenecek yüzeyi seç</b>, <b>işleme yönü</b> (tek yön / zikzak), <b>ofset</b>, <b>yana kayma</b> veya <b>talaş yüksekliği</b>, "
            "<b>açı</b> (her açı), <b>frezeleme tipi</b> (soldan / sağdan başla), <b>tolerans</b>.</li></ul>");
    case 1:
        return QStringLiteral("<b>Derinlik</b><ul><li>Emniyet, başlangıç / kesme derinliği, <b>paso miktarı</b> (yukarıdan inen pasolar), <b>çıkıntıyı kırp</b>.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul><li><b>Min / max temas açısı</b>, <b>düzlemsel alanlar hariç</b>, <b>dış kenarları yoksay</b>, NC çıktı, <b>3D dikey ofset</b>, sınır kontrolü.</li>"
            "<li>Köşeler: dikey (çapraz pasolar), yukarı / aşağı kesim, uzatma, köşede yavaşla, kontrol yüzeyleri, nokta dağılımı.</li></ul>");
    case 3:
        return QStringLiteral("<b>Yaklaşma</b><ul><li>Tip, ilerleme yüzdesi, giriş / çıkış açı, uzunluk, yarıçap, sadece uzun bağlantıda.</li></ul>");
    default:
        return QStringLiteral("<b>Bağlantılar</b><ul><li>Uzun: optimize / emniyet. Kısa: düz / basamak / yumuşak. Güvenlik mesafesi, ilerleme yüzdesi, ilerleme hızıyla dal.</li></ul>");
    }
}
