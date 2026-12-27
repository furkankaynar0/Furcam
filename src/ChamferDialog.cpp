#include "ChamferDialog.h"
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

ChamferDialog::ChamferDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Pah"));
    const OpParams &p = op.p;
    const bool ec = p.ecLinks;
    m_openCurves = true;

    // =================== GENEL ===================
    Form g = newForm();
    m_model = radios(g, 0, QStringLiteral("Model Tipi"), {QStringLiteral("Çizgi"), QStringLiteral("Unsur")}, p.modelType == 0 ? 1 : 0);
    m_model->button(0)->setToolTip(QStringLiteral("Çizgi: Sınır sayfasında seçili kenarlar (açık veya kapalı)."));
    m_model->button(1)->setToolTip(QStringLiteral("Unsur: seçili (yoksa tüm uygun) unsurların üst kenarları."));
    next(g);
    next(g);
    m_useFeat = check(g, 0, QStringLiteral("Unsur Bilgisini Kullan"), p.zFromFeatures);
    m_useFeat->setToolTip(QStringLiteral("Unsur seçiliyse pahın üst yüksekliği unsurdan alınır."));
    next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü")}, p.cutDir == 1 ? 1 : 0);
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_type = combo({QStringLiteral("Pah yok"), QStringLiteral("Pah var")}, std::clamp(p.chamferType, 0, 1));
    m_type->setToolTip(QStringLiteral("Pah yok: çizgi keskin kenar. Pah var: çizgi modeldeki pahın üst (iç) kenarı; takım pah genişliği kadar dışarıda."));
    field(g, 0, QStringLiteral("Pah Tipi"), m_type);
    next(g);
    m_minR = num(p.minRadius, 0, 500, 3);
    m_minR->setToolTip(QStringLiteral("İç köşelerde takım yolu en az bu yarıçapla döner."));
    field(g, 0, QStringLiteral("Minimum Yarıçap"), m_minR);
    next(g);
    m_comp = combo({QStringLiteral("Yok"), QStringLiteral("Sol (G41)"), QStringLiteral("Sağ (G42)")}, std::clamp(p.radiusComp, 0, 2));
    m_comp->setToolTip(QStringLiteral("Radyus telafisi: yol takım merkezidir, makinedeki D değeri aşınma düzeltmesi olarak eklenir."));
    field(g, 0, QStringLiteral("Telafi"), m_comp);
    m_compReg = new QSpinBox;
    m_compReg->setRange(0, 999);
    m_compReg->setSpecialValueText(QStringLiteral("Takım no"));
    m_compReg->setValue(p.compRegister);
    m_compReg->setToolTip(QStringLiteral("G41 / G42 ile yazılan D numarası."));
    field(g, 1, QStringLiteral("Radyus Telafisi Kaydı"), m_compReg);
    next(g);
    m_zOfs = num(p.zOffset, -100, 100, 3);
    m_zOfs->setToolTip(QStringLiteral("Kesim yüksekliğine eklenir (artı: yukarı)."));
    field(g, 0, QStringLiteral("Z Ofseti"), m_zOfs);
    m_tol = num(p.resolution, 0.001, 1, 3);
    m_tol->setToolTip(QStringLiteral("Kenarlar bu tolerans içinde sadeleştirilir."));
    field(g, 1, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_comment = new QLineEdit(p.comment);
    field(g, 0, QStringLiteral("Açıklama"), m_comment);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 6);
    connect(m_type, &QComboBox::currentIndexChanged, this, &ChamferDialog::refresh);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_end = radios(d, 0, QStringLiteral("İşlem Sonunda"), {QStringLiteral("Dip"), QStringLiteral("Geri Çekil"), QStringLiteral("Emniyet Mesafesi")},
                   p.endRetract == 1 ? 0 : p.endRetract == 2 ? 1 : 2);
    m_end->button(1)->setToolTip(QStringLiteral("Son kesimden güvenlik mesafesi kadar ilerlemeyle kalkılır."));
    for (int k = 0; k < 3; ++k) next(d);
    m_depth = num(p.chamferWidth, 0, 100, 3);
    m_depth->setToolTip(QStringLiteral("Pahın kenardan aşağı derinliği."));
    field(d, 0, QStringLiteral("Pah Derinliği"), m_depth);
    next(d);
    m_contact = num(p.chamferContact, 0, 100, 3, QStringLiteral("Yok"));
    m_contact->setToolTip(QStringLiteral("Pah ortasının değdiği koni çapı. Verilirse uç ofseti yerine bu kullanılır (aşınmayı kesici boyunca dağıtır)."));
    field(d, 0, QStringLiteral("Takım Temas Noktası"), m_contact);
    next(d);
    m_tipOfs = num(p.chamferTipClear, 0, 50, 3);
    m_tipOfs->setToolTip(QStringLiteral("Takım ucu pahın altına bu kadar iner."));
    field(d, 0, QStringLiteral("Uç Ofseti"), m_tipOfs);
    next(d);
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_step = num(p.chamferStep, 0, 50, 3, QStringLiteral("Tek paso"));
    m_step->setToolTip(QStringLiteral("Pah bu derinlik adımlarıyla birkaç pasoda alınır."));
    field(d, 0, QStringLiteral("Kesme Pasoları"), m_step);
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 5);

    // =================== KONTROL ===================
    Form c = newForm();
    m_order = combo({QStringLiteral("En Yakına"), QStringLiteral("Sıralı")}, std::clamp(p.order, 0, 1));
    field(c, 0, QStringLiteral("Sırala"), m_order);
    next(c);
    m_zigzag = num(p.chamferZigzag, 0, 50, 3, QStringLiteral("Yok"));
    m_zigzag->setToolTip(QStringLiteral("Pah genişliği bu aralıkla yana pasolara bölünür (dıştan içe); pasolar gidiş-dönüş."));
    field(c, 0, QStringLiteral("Zigzag Genişliği"), m_zigzag);
    next(c);
    m_ncOut = combo({QStringLiteral("Yok"), QStringLiteral("Çizgi Yay"), QStringLiteral("Spline")}, p.ncOutput == 3 ? 2 : p.ncOutput == 2 ? 1 : 0);
    m_ncOut->setToolTip(QStringLiteral("Yok: post ayarı. Çizgi yay: G1 / G2 / G3. Spline: 0,005 mm toleransla yay oturtma."));
    field(c, 0, QStringLiteral("NC Çıktı Tipi"), m_ncOut);
    next(c);
    m_gap = num(p.collisionGap, 0, 100, 3);
    m_gap->setToolTip(QStringLiteral("Bağlantılar modelin (yoksa pah üstünün) bu kadar üstünden geçer."));
    field(c, 0, QStringLiteral("Çarpma Kontrol Boşluğu"), m_gap);
    next(c);
    m_xyAppr = num(p.xyApproach, 0, 100, 3);
    m_xyAppr->setToolTip(QStringLiteral("Kesime malzemesiz taraftan, yandan bu mesafeden girilir."));
    field(c, 0, QStringLiteral("XY Yaklaşma"), m_xyAppr);
    next(c);
    m_fixture = check(c, 0, QStringLiteral("Fikstür Kontrolü Kullan"), p.fixtureCheck);
    m_fixture->setToolTip(QStringLiteral("Fikstürlerin yakınındaki kesimler atlanır, emniyet yüksekliği fikstürü aşar. İşaretleyince fikstür listesi açılır."));
    next(c);
    m_cornerBtn = new QPushButton(QStringLiteral("Düzenle..."));
    field(c, 0, QStringLiteral("Köşe Stratejisi"), m_cornerBtn);
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 5);
    connect(m_order, &QComboBox::currentIndexChanged, this, &ChamferDialog::refresh);
    m_fixture->setProperty("fcKept", true);  // değeri m_x'te; geri alırken pencere açılmasın
    connect(m_fixture, &QCheckBox::clicked, this, [this](bool on) {
        if (!on) {
            m_x.fixtureCheck = false;
            return;
        }
        OpParams q = m_x;
        q.fixtureCheck = true;
        if (ecsub::editFixtures(this, m_ctx.stock, q)) m_x = q;
        m_fixture->setChecked(m_x.fixtureCheck);
    });
    connect(m_cornerBtn, &QPushButton::clicked, this, [this] {
        ecsub::SubDialog s(this, QStringLiteral("Köşe Stratejisi"), QStringLiteral("Dış köşelerde takım yolunun biçimi."));
        auto *cb = new QComboBox;
        cb->addItems({QStringLiteral("Yuvarlat"), QStringLiteral("Keskin"), QStringLiteral("Kırık (kare)")});
        cb->setCurrentIndex(std::clamp(m_x.cornerStrategy, 0, 2));
        s.form->addRow(QStringLiteral("Dış köşe"), cb);
        if (!s.run()) return;
        m_x.cornerStrategy = cb->currentIndex();
        updateTips();
    });

    // =================== BAŞLANGIÇ / BİTİŞ ===================
    Form s = newForm();
    m_entry = combo({QStringLiteral("Otomatik"), QStringLiteral("Nokta")}, std::clamp(p.entryMode, 0, 1));
    field(s, 0, QStringLiteral("Giriş Noktası"), m_entry);
    next(s);
    m_entryX = num(p.entryX, -10000, 10000, 3);
    m_entryY = num(p.entryY, -10000, 10000, 3);
    m_ownEntry = m_ownExit = true;
    connect(m_entry, &QComboBox::currentIndexChanged, this, [this] { refreshPickerMarks(); });
    connect(m_exit, &QComboBox::currentIndexChanged, this, [this] { refreshPickerMarks(); });
    field(s, 0, QStringLiteral("Giriş X"), withPick(m_entryX, pickButton(m_entryX, m_entryY, QStringLiteral("giriş noktasını"), QColor(40, 200, 70), [this] { m_entry->setCurrentIndex(1); }, [this] { return m_entry->currentIndex() == 1; })));
    next(s);
    field(s, 0, QStringLiteral("Giriş Y"), m_entryY);
    next(s);
    m_exit = combo({QStringLiteral("Otomatik"), QStringLiteral("Nokta")}, std::clamp(p.exitMode, 0, 1));
    m_exit->setToolTip(QStringLiteral("Nokta: kapalı kenarlar bu noktaya en yakın yerde biter."));
    field(s, 0, QStringLiteral("Çıkış Noktası"), m_exit);
    next(s);
    m_exitX = num(p.exitX, -10000, 10000, 3);
    m_exitY = num(p.exitY, -10000, 10000, 3);
    field(s, 0, QStringLiteral("Çıkış X"), withPick(m_exitX, pickButton(m_exitX, m_exitY, QStringLiteral("çıkış noktasını"), QColor(230, 60, 60), [this] { m_exit->setCurrentIndex(1); }, [this] { return m_exit->currentIndex() == 1; })));
    next(s);
    field(s, 0, QStringLiteral("Çıkış Y"), m_exitY);
    next(s);
    m_closedDir = combo({QStringLiteral("<Yok>"), QStringLiteral("Saat Yönü"), QStringLiteral("Saat Yönü Tersi")}, std::clamp(p.closedDir, 0, 2));
    m_closedDir->setToolTip(QStringLiteral("Kapalı kenarların dönüş yönü. <Yok>: İşleme Yönü ayarına göre."));
    field(s, 0, QStringLiteral("Varsayılan Yön"), m_closedDir);
    next(s);
    m_startExt = num(p.startExt, 0, 500, 3);
    field(s, 0, QStringLiteral("Başlangıç Uzatması"), m_startExt);
    m_minMax = combo({QStringLiteral("+X"), QStringLiteral("-X"), QStringLiteral("+Y"), QStringLiteral("-Y")}, std::clamp(p.minMaxAxis, 0, 3));
    field(s, 1, QStringLiteral("Min/Max"), m_minMax);
    next(s);
    m_endExt = num(p.endExt, 0, 500, 3);
    field(s, 0, QStringLiteral("Bitiş Uzatması"), m_endExt);
    m_longEdge = combo({QStringLiteral("Mesafe Oranı"), QStringLiteral("Kenar Başı"), QStringLiteral("Kenar Sonu")}, std::clamp(p.longEdgePos, 0, 2));
    field(s, 1, QStringLiteral("En Uzun Kenar"), m_longEdge);
    next(s);
    m_overlap = num(p.overlap, 0, 500, 3);
    field(s, 0, QStringLiteral("Taşma"), m_overlap);
    m_ratio = num(p.edgeRatio, 0, 1, 3);
    field(s, 1, QStringLiteral("Mesafe Oranı"), m_ratio);
    next(s);
    m_startMode = radios(s, 0, QStringLiteral("Başlangıç/Bitiş Ayarı"),
                         {QStringLiteral("Seç"), QStringLiteral("Min/Max"), QStringLiteral("En Uzun Kenar"), QStringLiteral("Keskin Köşe"),
                          QStringLiteral("Giriş Noktasına Yakın")},
                         std::clamp(p.startMode, 0, 4), 5);
    for (int k = 0; k < 5; ++k) next(s);
    m_picSE = addTab(QStringLiteral("Başlangıç/Bitiş"), s, 5);
    connect(m_startMode, &QButtonGroup::idClicked, this, &ChamferDialog::refresh);

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadType = radios(a, 0, QStringLiteral("Tip"), {QStringLiteral("Yok"), QStringLiteral("Yatay"), QStringLiteral("Teğet"), QStringLiteral("Dikey"), QStringLiteral("İşleme Yönüne Dik")},
                        ec ? std::clamp(p.leadType, 0, 4) : 1, 5);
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
    m_inRadius = num(ec ? p.leadInRadius : 2, 0, 500, 3);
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
    connect(m_leadType, &QButtonGroup::idClicked, this, &ChamferDialog::refresh);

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
    m_fromSafety = check(b, 1, QStringLiteral("Emniyet Mesafesinden Yaklaş"), p.approachFromSafety);
    next(b);
    m_plungeFeed = check(b, 0, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    next(b);
    m_picLink = addTab(QStringLiteral("Bağlantılar"), b, 5);
    connect(m_long, &QButtonGroup::idClicked, this, &ChamferDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &ChamferDialog::refresh);

    finish(true, QStringLiteral("Pah kenarları (açık veya kapalı çizgiler)"));
    keepExtra(m_x, [this] {
        m_fixture->setChecked(m_x.fixtureCheck);
        updateTips();
        refresh();
    });
    updateTips();
    refresh();
}

void ChamferDialog::updateTips() {
    static const char *names[] = {"yuvarlat", "keskin", "kırık"};
    m_cornerBtn->setText(QStringLiteral("Düzenle... (%1)").arg(QString::fromUtf8(names[std::clamp(m_x.cornerStrategy, 0, 2)])));
}

void ChamferDialog::refresh() {
    if (!m_picLink) return;
    m_picGen->setPixmap(oppic::chamfer(m_type->currentIndex() == 1, 230, 165));
    m_picDepth->setPixmap(oppic::chamfer(false, 230, 165));
    m_picCtrl->setPixmap(oppic::control(m_order->currentIndex(), false, 230, 165));
    m_picSE->setPixmap(oppic::startEnd(m_startMode->checkedId(), 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->checkedId(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
}

void ChamferDialog::applyParams(OpParams &p) const {
    p.ecLinks = true;
    p.cornerStrategy = m_x.cornerStrategy;
    p.fixtureCheck = m_fixture->isChecked() && m_x.fixtureCheck;
    p.fixtures = m_x.fixtures;
    p.fixtureClear = m_x.fixtureClear;
    p.modelType = m_model->checkedId() == 1 ? 0 : 1;
    p.zFromFeatures = m_useFeat->isChecked();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.chamferType = m_type->currentIndex();
    p.minRadius = m_minR->value();
    p.radiusComp = m_comp->currentIndex();
    p.compRegister = m_compReg->value();
    p.zOffset = m_zOfs->value();
    p.resolution = m_tol->value();
    p.comment = m_comment->text();
    p.endRetract = m_end->checkedId() == 0 ? 1 : m_end->checkedId() == 1 ? 2 : 0;
    p.chamferWidth = m_depth->value();
    p.chamferContact = m_contact->value();
    p.chamferTipClear = m_tipOfs->value();
    p.safeZ = m_safe->value();
    p.chamferStep = m_step->value();
    p.order = m_order->currentIndex();
    p.chamferZigzag = m_zigzag->value();
    p.ncOutput = m_ncOut->currentIndex() == 2 ? 3 : m_ncOut->currentIndex() == 1 ? 2 : 0;
    p.collisionGap = m_gap->value();
    p.xyApproach = m_xyAppr->value();
    p.entryMode = m_entry->currentIndex();
    p.entryX = m_entryX->value();
    p.entryY = m_entryY->value();
    p.exitMode = m_exit->currentIndex();
    p.exitX = m_exitX->value();
    p.exitY = m_exitY->value();
    p.closedDir = m_closedDir->currentIndex();
    p.startExt = m_startExt->value();
    p.endExt = m_endExt->value();
    p.overlap = m_overlap->value();
    p.minMaxAxis = m_minMax->currentIndex();
    p.longEdgePos = m_longEdge->currentIndex();
    p.edgeRatio = m_ratio->value();
    p.startMode = m_startMode->checkedId();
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
    p.approachFromSafety = m_fromSafety->isChecked();
    p.plungeAtFeed = m_plungeFeed->isChecked();
}

QString ChamferDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul><li><b>Model tipi</b> çizgi / unsur, <b>unsur bilgisini kullan</b>, <b>işleme yönü</b>.</li>"
            "<li><b>Pah tipi</b>: yok (keskin kenar) / var (çizgi pahın üst kenarı). <b>Minimum yarıçap</b>, <b>telafi</b> G41 / G42 ve <b>kayıt</b> (D), <b>Z ofseti</b>, <b>tolerans</b>.</li></ul>");
    case 1:
        return QStringLiteral(
            "<b>Derinlik</b><ul><li><b>Pah derinliği</b>; uç derinliği <b>uç ofseti</b> veya <b>takım temas noktası</b> çapından ve takım açısından hesaplanır.</li>"
            "<li><b>Kesme pasoları</b>: derinlik adımı. <b>İşlem sonunda</b> dip / geri çekil / emniyet.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul><li><b>Sırala</b>, <b>zigzag genişliği</b> (yana pasolar), <b>NC çıktı tipi</b>, <b>çarpma kontrol boşluğu</b>, "
            "<b>XY yaklaşma</b>, <b>fikstür kontrolü</b>, <b>köşe stratejisi</b>.</li></ul>");
    case 3:
        return QStringLiteral("<b>Başlangıç/Bitiş</b><ul><li>Giriş / çıkış noktası, varsayılan yön, uzatmalar, taşma, başlangıç noktası seçimi.</li></ul>");
    case 4:
        return QStringLiteral("<b>Yaklaşma</b><ul><li>Tip, ilerleme yüzdesi, giriş / çıkış açı, uzunluk, yarıçap, açılı yaklaş.</li></ul>");
    default:
        return QStringLiteral("<b>Bağlantılar</b><ul><li>Uzun: optimize / emniyet. Kısa: düz / basamak / yumuşak. Güvenlik mesafesi, ilerleme yüzdesi.</li></ul>");
    }
}
