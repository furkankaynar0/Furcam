#include "FacingDialog.h"
#include "TopDepth.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>

#include <algorithm>

FacingDialog::FacingDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent) {
    setWindowTitle(QStringLiteral("Yüzey Temizleme"));
    const OpParams &p = op.p;

    // =================== GENEL ===================
    Form g = newForm();
    m_strategy = radios(g, 0, QStringLiteral("Strateji"), {QStringLiteral("Dışarıdan İçeriye"), QStringLiteral("Paralel")}, p.faceStrategy);
    m_strategy->button(0)->setToolTip(QStringLiteral("Kütük sınırından içeri doğru halkalar (spiral)."));
    m_strategy->button(1)->setToolTip(QStringLiteral("Açı yönünde paralel pasolar."));
    next(g);
    next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Karışık")}, p.cutDir);
    m_cutDir->setToolTip(QStringLiteral("Aynı yönlü: tırmanma frezeleme (malzeme takımın sağında). Ters yönlü: karşı frezeleme.\n"
                                        "Karışık: paralelde zikzak (dönüşler kısa bağlantı), halkalarda yön halka halka değişir."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_stepOver = num(p.stepOverPct, 1, 100, 1);
    m_stepOver->setToolTip(QStringLiteral("Yan paso, takım çapının yüzdesi. Alın frezesinde %60–75 önerilir."));
    field(g, 0, QStringLiteral("Yana Kayma %"), m_stepOver);
    next(g);
    m_angle = num(p.angleDeg, -360, 360, 2);
    m_angle->setToolTip(QStringLiteral("Paralel: pasoların X eksenine göre açısı. Dışarıdan içeriye: başlangıç noktasının yönü."));
    field(g, 0, QStringLiteral("Açı"), m_angle);
    next(g);
    m_side = combo({QStringLiteral("Sol"), QStringLiteral("Sağ")}, p.faceSide);
    m_side->setToolTip(QStringLiteral("Sol: ilk paso kesme yönünün solundaki kenardan başlar ve sağa doğru ilerler. Sağ: tersi.\n"
                                      "Aynı / ters yönlü ile birlikte kesme yönünü belirler (tırmanma korunur)."));
    field(g, 0, QStringLiteral("Frezeleme Tipi"), m_side);
    next(g);
    m_evenLast = check(g, 0, QStringLiteral("Son Pasoyu Düzenle"), p.faceEvenLast);
    m_evenLast->setToolTip(QStringLiteral("İşaretli: yan paso eşit dağıtılır, son paso da kenardan ilk paso kadar taşar.\n"
                                          "İşaretsiz: tam yan paso, kalan genişlik son pasoda."));
    m_tol = num(p.resolution, 0.001, 1, 3);
    m_tol->setToolTip(QStringLiteral("Yay ve köşe yuvarlatmalarının nokta aralığı (tolerans)."));
    field(g, 1, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_stockType = radios(g, 0, QStringLiteral("Kütük Tipi"), {QStringLiteral("Profil"), QStringLiteral("3D Model"), QStringLiteral("Mevcut Kütük")}, p.faceStock, 3);
    m_stockType->button(0)->setToolTip(QStringLiteral("Sınır sayfasında seçili kapalı çizimler işlenecek alandır."));
    m_stockType->button(1)->setToolTip(QStringLiteral("Modelin XY sınırı işlenir."));
    m_stockType->button(2)->setToolTip(QStringLiteral("Ham parça kutusunun tamamı işlenir."));
    m_stockOffset = num(p.stockOffset, 0, 100, 2);
    m_stockOffset->setToolTip(QStringLiteral("İşlenecek alanı (ve ham parça üstünü) bu kadar büyüt."));
    field(g, 1, QStringLiteral("Kütük Ofseti"), m_stockOffset);
    next(g);
    m_comment = new QLineEdit(p.comment);
    m_comment->setToolTip(QStringLiteral("G-koda yorum satırı olarak yazılır."));
    field(g, 1, QStringLiteral("Açıklama"), m_comment);
    next(g);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 6);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_end = radios(d, 0, QStringLiteral("İşlem Sonunda"), {QStringLiteral("Dip"), QStringLiteral("Emniyet Mesafesi")}, p.endRetract == 1 ? 0 : 1);
    next(d);
    next(d);
    m_regional = check(d, 0, QStringLiteral("Bölgesel İşle"), p.regional);
    m_regional->setToolTip(QStringLiteral("Birden çok profilde: her bölge tüm pasolarıyla bitirilir, sonra diğerine geçilir."));
    next(d);
    m_noLift = check(d, 0, QStringLiteral("Kalkmadan Kes"), p.noLiftCut);
    m_noLift->setToolTip(QStringLiteral("Paso / bölge değişiminde emniyete çıkmadan, bulunulan seviyede ilerleyip bir sonraki pasoya dalar."));
    next(d);
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    m_safe->setToolTip(QStringLiteral("Hızlı hareket yüksekliği: ham parça üstünden yukarı."));
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_top = num(topdepth::toUi(p, ctx), -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("İlk pasonun üstü. ") + QString::fromUtf8(topdepth::tip()));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(topdepth::depthToUi(p, ctx, false), 0, 2000, 3);
    m_bottom->setToolTip(QStringLiteral("Başlangıç derinliğinden aşağı mm (ör. 5 = 5 mm derin)."));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_step = num(p.stepDown, 0, 100, 3, QStringLiteral("Tek paso"));
    m_step->setToolTip(QStringLiteral("Boş (0): tek pasoda kesme derinliğine iner. Değer verilirse derinlik eşit pasolara bölünür."));
    field(d, 0, QStringLiteral("Paso Miktarı"), m_step);
    field(d, 1, QStringLiteral("Teknoloji"), techCombo());
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 5);

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadForm = radios(a, 0, QStringLiteral("Biçim"), {QStringLiteral("Yatay"), QStringLiteral("Dikey")}, p.leadType == 3 ? 1 : 0);
    m_leadForm->button(0)->setToolTip(QStringLiteral("Giriş / çıkış yayı yatay düzlemde (XY), malzemesiz taraftan."));
    m_leadForm->button(1)->setToolTip(QStringLiteral("Giriş / çıkış yayı düşey düzlemde: takım yukarıdan yay çizerek pasoya iner."));
    next(a);
    next(a);
    m_apply = combo({QStringLiteral("İlk ve Son Kesimde"), QStringLiteral("Tüm Kesimlerde")}, p.leadApply);
    m_apply->setToolTip(QStringLiteral("İlk ve son kesimde: yalnız uzun bağlantıdan sonra giriş, uzun bağlantıdan önce çıkış.\nTüm kesimlerde: her pasoda giriş ve çıkış."));
    field(a, 0, QStringLiteral("Uygula"), m_apply);
    next(a);
    m_leadFeed = num(p.leadFeedPct, 1, 1000, 0);
    m_leadFeed->setToolTip(QStringLiteral("Giriş / çıkış hareketlerinin ilerlemesi, kesme ilerlemesinin yüzdesi (G-kodda F)."));
    field(a, 0, QStringLiteral("İlerleme Yüzdesi"), m_leadFeed);
    next(a);
    m_same = check(a, 0, QStringLiteral("Giriş/Çıkış Aynı"), p.leadSame);
    m_same->setToolTip(QStringLiteral("Çıkış, giriş değerleriyle yapılır. Çıkış alanı değiştirilince kendiliğinden kalkar."));
    next(a);
    section(a, QStringLiteral("Giriş"));
    m_inAngle = num(p.leadInAngle, 0, 180, 2);
    m_inAngle->setToolTip(QStringLiteral("Girişin pasoya göre açısı (yay ne kadar döner). 0: düz uzatma."));
    m_inRadius = num(p.leadInRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_inAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_inRadius);
    next(a);
    m_round = check(a, 0, QStringLiteral("Yuvarla"), p.leadRound);
    m_round->setToolTip(QStringLiteral("Halka köşeleri ve (karışık yönde) zikzak dönüşleri Yuvarlama Mesafesi yarıçapıyla yuvarlatılır."));
    m_roundDist = num(p.leadRoundDist, 0, 500, 3);
    field(a, 1, QStringLiteral("Yuvarlama Mesafesi"), m_roundDist);
    next(a);
    m_inLength = num(p.leadInLength, 0, 500, 3);
    m_inLength->setToolTip(QStringLiteral("Yaydan önceki düz giriş uzunluğu."));
    field(a, 0, QStringLiteral("Yaklaşma Uzunluğu"), m_inLength);
    next(a);
    section(a, QStringLiteral("Çıkış"));
    m_outAngle = num(p.leadSame ? p.leadInAngle : p.leadOutAngle, 0, 180, 2);
    m_outRadius = num(p.leadSame ? p.leadInRadius : p.leadOutRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_outAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_outRadius);
    next(a);
    m_outLength = num(p.leadSame ? p.leadInLength : p.leadOutLength, 0, 500, 3);
    field(a, 0, QStringLiteral("Yaklaşma Uzunluğu"), m_outLength);
    next(a);
    m_picLead = addTab(QStringLiteral("Yaklaşma"), a, 5);
    // Giriş/çıkış aynı: girişi çıkışa kopyala; çıkış elle değişince "aynı" kalkar
    auto mirror = [this](QDoubleSpinBox *src, QDoubleSpinBox *dst) {
        connect(src, &QDoubleSpinBox::valueChanged, this, [this, dst](double v) {
            if (m_same->isChecked()) dst->setValue(v);
        });
        connect(dst, &QDoubleSpinBox::valueChanged, this, [this, dst] {
            if (dst->hasFocus() && m_same->isChecked()) m_same->setChecked(false);
        });
    };
    mirror(m_inAngle, m_outAngle);
    mirror(m_inRadius, m_outRadius);
    mirror(m_inLength, m_outLength);
    connect(m_same, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) return;
        m_outAngle->setValue(m_inAngle->value());
        m_outRadius->setValue(m_inRadius->value());
        m_outLength->setValue(m_inLength->value());
    });
    connect(m_roundDist, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_roundDist->hasFocus() && !m_round->isChecked()) m_round->setChecked(true);
    });

    // =================== BAĞLANTILAR ===================
    Form b = newForm();
    m_long = radios(b, 0, QStringLiteral("Uzun Bağlantı Tipi"), {QStringLiteral("Optimize"), QStringLiteral("Emniyet Mesafesi")}, p.longLink);
    m_long->button(0)->setToolTip(QStringLiteral("Malzemenin güvenlik mesafesi kadar üstünden geçer (emniyete çıkmaz)."));
    m_long->button(1)->setToolTip(QStringLiteral("Her uzun bağlantıda emniyet yüksekliğine çıkar."));
    next(b);
    next(b);
    m_short = radios(b, 0, QStringLiteral("Kısa Bağlantı Tipi"), {QStringLiteral("Düz"), QStringLiteral("Yumuşak")}, p.shortLink == 2 ? 1 : 0);
    m_short->button(0)->setToolTip(QStringLiteral("Kesme seviyesinde düz çizgi."));
    m_short->button(1)->setToolTip(QStringLiteral("Kesme seviyesinde, pasolara teğet yumuşak eğri."));
    next(b);
    next(b);
    m_shortDist = num(p.shortLinkDist, 0, 5000, 2);
    m_shortDist->setToolTip(QStringLiteral("Bu mesafeden kısa geçişler kesme seviyesinde (kısa bağlantı), uzunlar kalkarak yapılır."));
    field(b, 0, QStringLiteral("Kısa Bağlantı Mesafesi"), m_shortDist);
    next(b);
    m_clear = num(p.approachDist, 0.1, 100, 2);
    m_clear->setToolTip(QStringLiteral("Malzemeye yaklaşırken ve optimize bağlantıda malzeme üstünde bırakılan boşluk."));
    field(b, 0, QStringLiteral("Güvenlik Mesafesi"), m_clear);
    next(b);
    m_linkFeed = num(p.linkFeedPct, 1, 1000, 0);
    m_linkFeed->setToolTip(QStringLiteral("Kısa bağlantıların ilerlemesi, kesme ilerlemesinin yüzdesi."));
    field(b, 0, QStringLiteral("İlerleme Yüzdesi"), m_linkFeed);
    m_fromSafety = check(b, 1, QStringLiteral("Emniyet Mesafesinden Yaklaş"), p.approachFromSafety);
    m_fromSafety->setToolTip(QStringLiteral("İşaretli: emniyet yüksekliğinden güvenlik mesafesine hızlı (G00) iner. Değilse emniyetten dalma ilerlemesiyle iner."));
    next(b);
    m_plungeFeed = check(b, 0, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    m_plungeFeed->setToolTip(QStringLiteral("İşaretli: güvenlik mesafesinden kesme seviyesine dalma ilerlemesiyle (G01).\n"
                                            "Değilse malzeme dışından başlayan pasolarda kesme seviyesine hızlı (G00) iner."));
    next(b);
    m_picLink = addTab(QStringLiteral("Bağlantılar"), b, 6);

    finish(true, QStringLiteral("Profil (kütük tipi Profil iken işlenecek kapalı çizimler)"));
    refresh();
}

void FacingDialog::refresh() {
    if (!m_picLink) return;  // kurulum sürüyor
    m_picGen->setPixmap(oppic::faceGeneral(m_strategy->checkedId(), m_angle->value(), 230, 165));
    m_picDepth->setPixmap(oppic::depth(false, 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadForm->checkedId() == 1 ? 3 : 1, 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId() == 1 ? 2 : 0, 230, 165));
}

void FacingDialog::applyParams(OpParams &p) const {
    p.faceStrategy = m_strategy->checkedId();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.stepOverPct = m_stepOver->value();
    p.angleDeg = m_angle->value();
    p.faceSide = m_side->currentIndex();
    p.faceEvenLast = m_evenLast->isChecked();
    p.faceStock = m_stockType->checkedId();
    p.resolution = m_tol->value();
    p.stockOffset = m_stockOffset->value();
    p.comment = m_comment->text();
    p.endRetract = m_end->checkedId() == 0 ? 1 : 0;
    p.regional = m_regional->isChecked();
    p.noLiftCut = m_noLift->isChecked();
    p.safeZ = m_safe->value();
    p.useStockTop = false;
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value(), false);
    p.limitBottom = true;
    p.stepDown = m_step->value();
    p.leadType = m_leadForm->checkedId() == 1 ? 3 : 1;
    p.leadApply = m_apply->currentIndex();
    p.leadFeedPct = m_leadFeed->value();
    p.leadSame = m_same->isChecked();
    p.leadInAngle = m_inAngle->value();
    p.leadInRadius = m_inRadius->value();
    p.leadInLength = m_inLength->value();
    p.leadRound = m_round->isChecked();
    p.leadRoundDist = m_roundDist->value();
    p.leadOutAngle = m_outAngle->value();
    p.leadOutRadius = m_outRadius->value();
    p.leadOutLength = m_outLength->value();
    p.longLink = m_long->checkedId();
    p.shortLink = m_short->checkedId() == 1 ? 2 : 0;
    p.shortLinkDist = m_shortDist->value();
    p.approachDist = m_clear->value();
    p.linkFeedPct = m_linkFeed->value();
    p.plungeAtFeed = m_plungeFeed->isChecked();
    p.approachFromSafety = m_fromSafety->isChecked();
}

QString FacingDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul>"
            "<li><b>Strateji</b>: Dışarıdan içeriye = kütük sınırından içeri halkalar; Paralel = açı yönünde pasolar.</li>"
            "<li><b>İşleme yönü</b>: aynı yönlü (tırmanma), ters yönlü (karşı), karışık (zikzak / halka halka değişen).</li>"
            "<li><b>Yana kayma %</b>: yan paso, takım çapının yüzdesi. <b>Açı</b>: paso yönü (halkalarda başlangıç yönü).</li>"
            "<li><b>Frezeleme tipi</b>: ilk pasonun başladığı kenar (sol / sağ).</li>"
            "<li><b>Son pasoyu düzenle</b>: pasolar eşit, son paso kenardan ilk paso kadar taşar.</li>"
            "<li><b>Kütük tipi</b>: Profil (Sınır sayfasındaki kapalı çizimler), 3D model sınırı veya mevcut kütük.</li>"
            "<li><b>Tolerans</b>: yay / yuvarlatma nokta aralığı. <b>Kütük ofseti</b>: alanı büyütür. <b>Açıklama</b>: G-koda yorum.</li></ul>");
    case 1:
        return QStringLiteral(
            "<b>Derinlik</b><ul>"
            "<li><b>İşlem sonunda</b>: dipte kal veya emniyet mesafesine çık.</li>"
            "<li><b>Bölgesel işle</b>: her profil bütün pasolarıyla bitirilir. <b>Kalkmadan kes</b>: paso değişiminde kalkmaz.</li>"
            "<li><b>Emniyet mesafesi</b>: hızlı hareket yüksekliği (ham parça üstü).</li>"
            "<li><b>Başlangıç / kesme derinliği</b>: Z aralığı. <b>Paso miktarı</b>: boşsa tek paso.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Yaklaşma</b><ul>"
            "<li><b>Biçim</b>: giriş / çıkış yayı yatay (XY) veya dikey düzlemde.</li>"
            "<li><b>Uygula</b>: yalnız ilk ve son kesimde (uzun bağlantılarda) ya da tüm kesimlerde.</li>"
            "<li><b>İlerleme yüzdesi</b>: giriş / çıkış F değeri.</li>"
            "<li><b>Açı / yarıçap / uzunluk</b>: yayın dönüşü, yarıçapı ve öncesindeki düz uzunluk. Açı 0 = düz uzatma.</li>"
            "<li><b>Yuvarla</b>: halka köşeleri ve zikzak dönüşleri yuvarlatılır (yuvarlama mesafesi = yarıçap).</li></ul>");
    default:
        return QStringLiteral(
            "<b>Bağlantılar</b><ul>"
            "<li><b>Uzun bağlantı</b>: optimize (malzeme üstünden güvenlik mesafesiyle) veya emniyet mesafesi.</li>"
            "<li><b>Kısa bağlantı</b>: kısa bağlantı mesafesinden kısa geçişler kesme seviyesinde düz ya da yumuşak eğriyle.</li>"
            "<li><b>Güvenlik mesafesi</b>: malzeme üstü boşluk. <b>İlerleme yüzdesi</b>: kısa bağlantı F değeri.</li>"
            "<li><b>İlerleme hızıyla dal</b>: güvenlik mesafesinden G01; değilse malzeme dışında G00.</li>"
            "<li><b>Emniyet mesafesinden yaklaş</b>: emniyetten güvenlik mesafesine G00.</li></ul>");
    }
}
