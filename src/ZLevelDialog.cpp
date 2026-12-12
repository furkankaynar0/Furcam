#include "ZLevelDialog.h"
#include "TopDepth.h"
#include "EcSub.h"
#include "Geometry2D.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>

#include <algorithm>

using ecsub::spin;
using ecsub::SubDialog;

namespace {
constexpr double kBlank = -100.0;  // XY / Z ofseti boş (genel ofset kullanılır)
}

ZLevelDialog::ZLevelDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Z Seviye İşleme"));
    const OpParams &p = op.p;

    // =================== GENEL ===================
    Form g = newForm();
    m_model = radios(g, 0, QStringLiteral("Model Tipi"), {QStringLiteral("Çizgi"), QStringLiteral("Yüzey")}, p.modelType == 1 ? 0 : 1);
    m_model->button(0)->setToolTip(QStringLiteral("Çizgi: Sınır sayfasında seçili kapalı çizimlerin içindeki model işlenir."));
    m_model->button(1)->setToolTip(QStringLiteral("Yüzey: 3D modelin tamamı (veya seçili unsurlar)."));
    next(g);
    next(g);
    m_selOnly = check(g, 0, QStringLiteral("İşlenecek Yüzeyi Seç"), p.selectedOnly && !p.features.empty());
    m_selOnly->setToolTip(QStringLiteral("İşaretli: yalnız Unsurlar panelinde seçili unsurlar işlenir. Değilse tüm model."));
    next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Çift Yönlü")}, p.cutDir);
    m_cutDir->setToolTip(QStringLiteral("Aynı yönlü: tırmanma. Ters yönlü: karşı frezeleme. Çift yönlü: açık konturlarda gidiş-dönüş (zikzak)."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_ofs = num(p.allowance, -50, 50, 3);
    m_ofs->setToolTip(QStringLiteral("Yüzeyde bırakılacak pay (XY / Z ofseti boşsa ikisi için de)."));
    field(g, 0, QStringLiteral("Ofset"), m_ofs);
    next(g);
    m_xyOfs = num(p.useXYZAllowance ? p.xyAllowance : kBlank, kBlank, 50, 3, QStringLiteral(" "));
    m_xyOfs->setToolTip(QStringLiteral("Duvar (yan) payı. Boş: Ofset değeri."));
    field(g, 0, QStringLiteral("XY Ofset"), m_xyOfs);
    m_tol = num(p.resolution, 0.01, 2, 3);
    m_tol->setToolTip(QStringLiteral("Hesap toleransı (yükseklik haritası hücre boyu). Küçük değer daha hassas, daha yavaş."));
    field(g, 1, QStringLiteral("Tolerans"), m_tol);
    next(g);
    m_zOfs = num(p.useXYZAllowance ? p.zAllowance : kBlank, kBlank, 50, 3, QStringLiteral(" "));
    m_zOfs->setToolTip(QStringLiteral("Taban (Z) payı. Boş: Ofset değeri."));
    field(g, 0, QStringLiteral("Z Ofset"), m_zOfs);
    m_multiBtn = editButton();
    connect(m_multiBtn, &QPushButton::clicked, this, &ZLevelDialog::editMultiPass);
    field(g, 1, QStringLiteral("Çoklu Paso"), m_multiBtn);
    next(g);
    m_minR = num(p.minRadius, 0, 100, 3, QStringLiteral(" "));
    m_minR->setToolTip(QStringLiteral("Kontur köşeleri bu yarıçapla yuvarlatılır. Boş: keskin köşe."));
    field(g, 0, QStringLiteral("Minimum Yarıçap"), m_minR);
    m_toolNo = new QSpinBox;
    m_toolNo->setRange(0, 999);
    m_toolNo->setValue(p.toolNumber);
    m_toolNo->setToolTip(QStringLiteral("Takım sayfasındaki takımla eşlenir."));
    field(g, 1, QStringLiteral("Takım No"), m_toolNo);
    next(g);
    m_comp = combo({QStringLiteral("Yok"), QStringLiteral("Sol (G41)"), QStringLiteral("Sağ (G42)")}, std::clamp(p.radiusComp, 0, 2));
    m_comp->setToolTip(QStringLiteral("Yol takım merkezidir; seçilirse G-koda G41 / G42 D<takım no> yazılır, makinedeki D değeri aşınma düzeltmesi olarak eklenir.\n"
                                      "Hızlı hareketlerden önce G40 ile kapatılır."));
    field(g, 0, QStringLiteral("Radyus Telafisi"), m_comp);
    next(g);
    m_comment = new QLineEdit(p.comment);
    m_comment->setToolTip(QStringLiteral("G-koda yorum satırı olarak yazılır."));
    field(g, 0, QStringLiteral("Açıklama"), m_comment);
    next(g);
    feedSection(g);
    m_arcFeed = check(g, 0, QStringLiteral("Yay ilerlemesini ayarla"), p.arcFeedAdjust);
    m_arcFeed->setToolTip(QStringLiteral("İç (içbükey) yaylarda takım kenarı merkezden hızlı döner; merkez ilerlemesi r / (r + R) oranında düşürülür (G2/G3 satırında F)."));
    next(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 5);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_end = combo({QStringLiteral("Emniyet Mesafesi"), QStringLiteral("Güvenlik Mesafesi"), QStringLiteral("Dip")}, p.endRetract == 2 ? 1 : p.endRetract == 1 ? 2 : 0);
    m_end->setToolTip(QStringLiteral("İşlem sonunda: emniyet yüksekliğine, malzeme üstü güvenlik mesafesine çık veya dipte kal."));
    field(d, 0, QStringLiteral("İşlem Sonunda"), m_end);
    next(d);
    m_helical = check(d, 0, QStringLiteral("Helisel"), p.helical);
    m_helical->setToolTip(QStringLiteral("Kapalı konturlar seviyeden seviyeye sürekli inen helisle kesilir (seviye geçişinde iz kalmaz)."));
    next(d);
    m_noClean = check(d, 0, QStringLiteral("Temizleme Pasosunu İptal Et"), p.noFinalHelixPass);
    m_noClean->setToolTip(QStringLiteral("Helisel: en alttaki düz temizleme turu yapılmaz."));
    next(d);
    m_sub = check(d, 0, QStringLiteral("Altprogram Kullan"), p.useSubprogram);
    m_sub->setToolTip(QStringLiteral("Aynı tekrar eden seviyeler M98 H yerel altprogramla yazılır (G91 gövde)."));
    next(d);
    m_flats = check(d, 0, QStringLiteral("Düzlemsel Alan Algıla"), p.detectFlats);
    m_flats->setToolTip(QStringLiteral("Düz tabanların yüksekliğine ayrıca seviye eklenir."));
    next(d);
    m_bottomUp = check(d, 0, QStringLiteral("Alttan Üste"), p.bottomUp);
    m_bottomUp->setToolTip(QStringLiteral("Seviyeler alttan yukarı doğru işlenir."));
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    m_safe->setToolTip(QStringLiteral("Hızlı hareket yüksekliği: ham parça üstünden yukarı."));
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_retract = num(p.retractDist, 0, 100, 2, QStringLiteral(" "));
    m_retract->setToolTip(QStringLiteral("Kesim sonunda bağlantıdan önce bu kadar ilerlemeyle (G01) kalkılır."));
    field(d, 0, QStringLiteral("Geri Çekilme"), m_retract);
    next(d);
    m_top = num(topdepth::toUi(p, ctx), -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("İlk seviyenin üstü (Z). ") + QString::fromUtf8(topdepth::tip()));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(topdepth::depthToUi(p, ctx), 0, 2000, 3, QStringLiteral("Model tabanı"));
    m_bottom->setToolTip(QString::fromUtf8(topdepth::depthTip()));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_step = num(p.zStep, 0.01, 50, 3);
    m_step->setToolTip(QStringLiteral("Z seviyeleri arası mesafe."));
    field(d, 0, QStringLiteral("Paso Miktarı"), m_step);
    next(d);
    m_even = check(d, 0, QStringLiteral("Pasoları Eşit Dağıt"), p.evenSteps);
    m_even->setToolTip(QStringLiteral("Seviyeler başlangıç ile kesme derinliği arasında eşit aralıklı dağıtılır."));
    next(d);
    m_scallop = num(p.scallopHeight, 0, 5, 3, QStringLiteral(" "));
    m_scallop->setToolTip(QStringLiteral("Sığ eğimlerde iki seviye arasındaki yüzey izi bu yüksekliği aşarsa ara seviye eklenir. Boş: kapalı."));
    field(d, 0, QStringLiteral("Talaş Yüksekliği"), m_scallop);
    next(d);
    m_contact = check(d, 0, QStringLiteral("Sürekli Temas Modu"), p.contactMode);
    m_contact->setToolTip(QStringLiteral("Sığ yerlerde konturlar arası geçiş kalkmadan yüzeyi izleyerek yapılır."));
    next(d);
    m_contactAng = num(p.contactAngle, 0, 90, 1);
    m_contactAng->setToolTip(QStringLiteral("Bu eğimin altındaki yerlerde sürekli temas geçişi yapılır."));
    field(d, 0, QStringLiteral("Sürekli Temas Açısı"), m_contactAng);
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 5);
    connect(m_contactAng, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_contactAng->hasFocus() && !m_contact->isChecked()) m_contact->setChecked(true);
    });
    connect(m_noClean, &QCheckBox::toggled, this, [this](bool on) {
        if (on && !m_helical->isChecked()) m_helical->setChecked(true);
    });

    // =================== KONTROL ===================
    Form c = newForm();
    m_regional = check(c, 0, QStringLiteral("Bölgesel İşle"), p.regional);
    m_regional->setToolTip(QStringLiteral("Her bölge (ayrı cep / çıkıntı) tabanına kadar bitirilip diğerine geçilir."));
    next(c);
    m_order = combo({QStringLiteral("En Yakına"), QStringLiteral("Sıralı")}, std::clamp(p.order, 0, 1));
    field(c, 0, QStringLiteral("Sırala"), m_order);
    next(c);
    m_zigzag = num(p.zigzagWidth, 0, 1000, 3, QStringLiteral(" "));
    m_zigzag->setToolTip(QStringLiteral("Çift yönlü: uçları bu mesafeden yakın açık konturlar gidiş-dönüş birleştirilir."));
    field(c, 0, QStringLiteral("Zigzag Genişliği"), m_zigzag);
    next(c);
    m_fixture = check(c, 0, QStringLiteral("Fikstür Kontrolü Kullan"), p.fixtureCheck);
    m_fixture->setToolTip(QStringLiteral("İşaretleyince fikstür kutuları penceresi açılır; takım fikstürlerden pay kadar uzak durur."));
    next(c);
    m_protect = check(c, 0, QStringLiteral("Katıyı Koru"), p.protectSolid);
    m_protect->setToolTip(QStringLiteral("Giriş / çıkış ve bağlantılar modele göre denetlenir; modeli oyan giriş atılır, kısa bağlantı kalkarak yapılır."));
    next(c);
    m_ofsSolid = check(c, 0, QStringLiteral("Ofseti Katıya Uygula"), p.offsetToSolid);
    m_ofsSolid->setToolTip(QStringLiteral("İşaretli: pay katının her yerine (taban dahil). Değilse yalnız duvarlarda, seviyeler model yüksekliğinde."));
    next(c);
    m_undercut = check(c, 0, QStringLiteral("Terskesim"), p.findUndercut);
    m_undercut->setToolTip(QStringLiteral("Modelde ters açılı (alttan görünen) yüzey varsa G-koda not ve uyarı yazılır."));
    m_prism = check(c, 1, QStringLiteral("Prizmatik Geometri"), p.prismatic);
    m_prism->setToolTip(QStringLiteral("Düz tabanlar bulunur, seviyeler tabanlar arasında eşit dağıtılır (taban yüksekliğinde mutlaka seviye)."));
    next(c);
    m_ncOut = combo({QStringLiteral("Yok"), QStringLiteral("Çizgi"), QStringLiteral("Yay")}, std::clamp(p.ncOutput, 0, 2));
    m_ncOut->setToolTip(QStringLiteral("Yok: post ayarı. Çizgi: yalnız G1. Yay: G2/G3'e oturt."));
    field(c, 0, QStringLiteral("NC Çıktı Tipi"), m_ncOut);
    m_ofs3d = check(c, 1, QStringLiteral("3D Dikey Ofset Çıktısı"), p.offset3D);
    m_ofs3d->setToolTip(QStringLiteral("Pay yüzey normali doğrultusunda: seviyeler Z payıyla kaydırılmaz (yalnız XY)."));
    next(c);
    m_delEmpty = check(c, 0, QStringLiteral("Boş Terskesimleri Sil"), p.deleteEmpty);
    m_delEmpty->setToolTip(QStringLiteral("Takım çapından kısa (işe yaramayan) konturlar atılır."));
    m_cutEdges = check(c, 1, QStringLiteral("Kenarları Kes"), !p.closeOpenPockets);
    m_cutEdges->setToolTip(QStringLiteral("İşaretli: model kenarlarında takım dışarı taşabilir. Değilse model sınırında kalınır."));
    next(c);
    section(c, QStringLiteral("Sınır Kontrolü"));
    m_bctrl = combo({QStringLiteral("Merkezde"), QStringLiteral("İçerde"), QStringLiteral("Dışarda")}, std::clamp(p.boundaryCtrl, 0, 2));
    field(c, 0, QStringLiteral("Takım Kontrolü"), m_bctrl);
    m_bofs = num(p.boundaryOffset, -100, 100, 3);
    field(c, 1, QStringLiteral("Ofset"), m_bofs);
    next(c);
    section(c, QStringLiteral("Seçenekler"));
    m_cornerBtn = editButton();
    m_shallowBtn = editButton();
    field(c, 0, QStringLiteral("Köşe Stratejisi"), m_cornerBtn);
    field(c, 1, QStringLiteral("Sığ Alanlar"), m_shallowBtn);
    next(c);
    m_checkBtn = editButton();
    m_interBtn = editButton();
    field(c, 0, QStringLiteral("Kontrol Yüzeyleri"), m_checkBtn);
    field(c, 1, QStringLiteral("Ara Z Seviye İşleme"), m_interBtn);
    next(c);
    m_angledBtn = editButton();
    m_curveBtn = editButton();
    field(c, 0, QStringLiteral("Açılı Kesim"), m_angledBtn);
    field(c, 1, QStringLiteral("3D Eğri"), m_curveBtn);
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 6);
    connect(m_cornerBtn, &QPushButton::clicked, this, &ZLevelDialog::editCorner);
    connect(m_shallowBtn, &QPushButton::clicked, this, &ZLevelDialog::editShallow);
    connect(m_checkBtn, &QPushButton::clicked, this, &ZLevelDialog::editCheckGeom);
    connect(m_interBtn, &QPushButton::clicked, this, &ZLevelDialog::editInterZ);
    connect(m_angledBtn, &QPushButton::clicked, this, &ZLevelDialog::editAngled);
    connect(m_curveBtn, &QPushButton::clicked, this, &ZLevelDialog::editCurve);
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

    // =================== BAŞLANGIÇ / BİTİŞ ===================
    Form s = newForm();
    m_entry = combo({QStringLiteral("Otomatik"), QStringLiteral("Nokta")}, std::clamp(p.entryMode, 0, 1));
    m_entry->setToolTip(QStringLiteral("Nokta: ilk hareket bu noktadan başlar; Giriş Noktasına Yakın seçiliyse konturlar buna en yakın yerden başlar."));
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
    m_exit->setToolTip(QStringLiteral("Nokta: kapalı konturlar bu noktaya en yakın yerde biter."));
    field(s, 0, QStringLiteral("Çıkış Noktası"), m_exit);
    next(s);
    m_exitX = num(p.exitX, -10000, 10000, 3);
    m_exitY = num(p.exitY, -10000, 10000, 3);
    field(s, 0, QStringLiteral("Çıkış X"), withPick(m_exitX, pickButton(m_exitX, m_exitY, QStringLiteral("çıkış noktasını"), QColor(230, 60, 60), [this] { m_exit->setCurrentIndex(1); }, [this] { return m_exit->currentIndex() == 1; })));
    next(s);
    field(s, 0, QStringLiteral("Çıkış Y"), m_exitY);
    next(s);
    m_closedDir = combo({QStringLiteral("<Yok>"), QStringLiteral("Saat Yönü"), QStringLiteral("Saat Yönü Tersi")}, std::clamp(p.closedDir, 0, 2));
    m_closedDir->setToolTip(QStringLiteral("Kapalı konturların dönüş yönü. <Yok>: İşleme Yönü ayarına göre."));
    field(s, 0, QStringLiteral("İşleme Yönü"), m_closedDir);
    next(s);
    m_startExt = num(p.startExt, 0, 500, 3);
    m_startExt->setToolTip(QStringLiteral("Kontur başlangıcı geriye doğru uzatılır (kapalıda geriden, açıkta teğet)."));
    field(s, 0, QStringLiteral("Başlangıç Uzatması"), m_startExt);
    next(s);
    m_endExt = num(p.endExt, 0, 500, 3);
    field(s, 0, QStringLiteral("Bitiş Uzatması"), m_endExt);
    m_minMax = combo({QStringLiteral("+X"), QStringLiteral("-X"), QStringLiteral("+Y"), QStringLiteral("-Y")}, std::clamp(p.minMaxAxis, 0, 3));
    field(s, 1, QStringLiteral("Min/Max"), m_minMax);
    next(s);
    m_overlap = num(p.overlap, 0, 500, 3);
    m_overlap->setToolTip(QStringLiteral("Kapalı konturda başlangıcı geçip bu kadar üst üste kesilir."));
    field(s, 0, QStringLiteral("Taşma"), m_overlap);
    m_longEdge = combo({QStringLiteral("Mesafe Oranı"), QStringLiteral("Kenar Başı"), QStringLiteral("Kenar Sonu")}, std::clamp(p.longEdgePos, 0, 2));
    field(s, 1, QStringLiteral("En Uzun Kenar"), m_longEdge);
    next(s);
    m_ratio = num(p.edgeRatio, 0, 1, 3);
    field(s, 1, QStringLiteral("Mesafe Oranı"), m_ratio);
    m_startMode = radios(s, 0, QStringLiteral("Başlangıç/Bitiş Ayarları"),
                         {QStringLiteral("Seç"), QStringLiteral("Min/Max"), QStringLiteral("En Uzun Kenar"), QStringLiteral("Keskin Köşe"),
                          QStringLiteral("Giriş Noktasına Yakın")},
                         std::clamp(p.startMode, 0, 4), 5);
    m_startMode->button(0)->setToolTip(QStringLiteral("Seç: kontur başlangıcı strateji sırasına göre (en yakın)."));
    m_startMode->button(1)->setToolTip(QStringLiteral("Min/Max: konturun seçilen eksende en uç noktası."));
    m_startMode->button(2)->setToolTip(QStringLiteral("En uzun kenar üzerinde (oran / baş / son)."));
    m_startMode->button(3)->setToolTip(QStringLiteral("En keskin köşede (iz köşede kalır)."));
    m_startMode->button(4)->setToolTip(QStringLiteral("Giriş noktasına en yakın yerde."));
    for (int k = 0; k < 5; ++k) next(s);
    m_picSE = addTab(QStringLiteral("Başlangıç/Bitiş"), s, 5);
    connect(m_startMode, &QButtonGroup::idClicked, this, &ZLevelDialog::refresh);

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_leadType = combo({QStringLiteral("Yok"), QStringLiteral("Yatay"), QStringLiteral("Teğet"), QStringLiteral("Dikey"), QStringLiteral("İşleme Yönüne Dik")},
                       p.ecLinks ? std::clamp(p.leadType, 0, 4) : 1);
    m_leadType->setToolTip(QStringLiteral("Yatay: XY yayı. Teğet: düz uzatma. Dikey: düşey yay (yukarıdan). Dik: kesime dik düz giriş."));
    field(a, 0, QStringLiteral("Tip"), m_leadType);
    next(a);
    m_leadAngled = check(a, 0, QStringLiteral("Açılı Yaklaş"), p.leadAngled);
    m_leadAngled->setToolTip(QStringLiteral("Giriş, güvenlik mesafesinden eğimle iner."));
    next(a);
    m_leadFeed = num(p.leadFeedPct, 1, 1000, 0);
    m_leadFeed->setToolTip(QStringLiteral("Giriş / çıkış ilerlemesi, kesme ilerlemesinin yüzdesi."));
    field(a, 0, QStringLiteral("İlerleme Yüzdesi"), m_leadFeed);
    next(a);
    m_same = check(a, 0, QStringLiteral("Giriş/Çıkış Aynı"), p.leadSame);
    next(a);
    section(a, QStringLiteral("Giriş"));
    m_inAngle = num(p.ecLinks ? p.leadInAngle : 90, 0, 180, 2);
    m_inRadius = num(p.ecLinks ? p.leadInRadius : 5, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_inAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_inRadius);
    next(a);
    m_inLength = num(p.ecLinks ? p.leadInLength : 0, 0, 500, 3);
    m_inPerp = num(p.leadInPerp, 0, 500, 3);
    m_inPerp->setToolTip(QStringLiteral("Girişten önce kesime dik düz parça."));
    field(a, 0, QStringLiteral("Uzunluk"), m_inLength);
    field(a, 1, QStringLiteral("Dik"), m_inPerp);
    next(a);
    m_inLongOnly = check(a, 0, QStringLiteral("Sadece Uzun Bağlantıda"), p.leadApply == 0);
    m_inLongOnly->setToolTip(QStringLiteral("İşaretli: giriş yalnız uzun bağlantıdan sonra. Değilse her kesimde."));
    next(a);
    section(a, QStringLiteral("Çıkış"));
    const bool sm = p.leadSame || !p.ecLinks;
    m_outAngle = num(sm ? m_inAngle->value() : p.leadOutAngle, 0, 180, 2);
    m_outRadius = num(sm ? m_inRadius->value() : p.leadOutRadius, 0, 500, 3);
    field(a, 0, QStringLiteral("Açı"), m_outAngle);
    field(a, 1, QStringLiteral("Yaklaşma Yarıçapı"), m_outRadius);
    next(a);
    m_outLength = num(sm ? m_inLength->value() : p.leadOutLength, 0, 500, 3);
    m_outPerp = num(sm ? p.leadInPerp : p.leadOutPerp, 0, 500, 3);
    field(a, 0, QStringLiteral("Uzunluk"), m_outLength);
    field(a, 1, QStringLiteral("Dik"), m_outPerp);
    next(a);
    m_outLongOnly = check(a, 0, QStringLiteral("Sadece Uzun Bağlantıda"), p.leadOutApply < 0 ? p.leadApply == 0 : p.leadOutApply == 0);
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
    mirror(m_inRadius, m_outRadius);
    mirror(m_inLength, m_outLength);
    mirror(m_inPerp, m_outPerp);
    connect(m_same, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) return;
        m_outAngle->setValue(m_inAngle->value());
        m_outRadius->setValue(m_inRadius->value());
        m_outLength->setValue(m_inLength->value());
        m_outPerp->setValue(m_inPerp->value());
    });
    connect(m_leadType, &QComboBox::currentIndexChanged, this, &ZLevelDialog::refresh);

    // =================== BAĞLANTILAR ===================
    Form b = newForm();
    m_long = radios(b, 0, QStringLiteral("Uzun Bağlantı Tipi"), {QStringLiteral("Optimize"), QStringLiteral("Emniyet Mesafesi")}, std::clamp(p.longLink, 0, 1));
    m_long->button(0)->setToolTip(QStringLiteral("Malzemenin güvenlik mesafesi kadar üstünden geçer. Ham parça üstünün altındaki geçişler G01 yazılır."));
    m_long->button(1)->setToolTip(QStringLiteral("Her uzun bağlantıda emniyet yüksekliğine çıkar."));
    next(b);
    next(b);
    m_short = radios(b, 0, QStringLiteral("Kısa Bağlantı Tipi"), {QStringLiteral("Düz"), QStringLiteral("Basamak"), QStringLiteral("Yumuşak")}, std::clamp(p.shortLink, 0, 2));
    next(b);
    next(b);
    next(b);
    m_shortDist = num(p.shortLinkDist, 0, 5000, 2);
    m_shortDist->setToolTip(QStringLiteral("Bu mesafeden kısa geçişler kesme seviyesinde (kısa bağlantı)."));
    field(b, 0, QStringLiteral("Kısa Bağlantı Mesafesi"), m_shortDist);
    m_linkFeed = num(p.linkFeedPct, 1, 1000, 0);
    m_linkFeed->setToolTip(QStringLiteral("Kısa bağlantı ilerlemesi, kesme ilerlemesinin yüzdesi."));
    field(b, 1, QStringLiteral("İlerleme Yüzdesi"), m_linkFeed);
    next(b);
    m_clear = num(p.approachDist, 0.1, 100, 2);
    m_clear->setToolTip(QStringLiteral("Malzemeye yaklaşırken ve optimize bağlantıda malzeme üstünde bırakılan boşluk."));
    field(b, 0, QStringLiteral("Güvenlik Mesafesi"), m_clear);
    m_plungeFeed = check(b, 1, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    next(b);
    m_passApp = num(p.passApproach, -1, 100, 2, QStringLiteral(" "));
    m_passApp->setToolTip(QStringLiteral("Girişte hızlı inişin malzeme üstünde durduğu mesafe. Boş: güvenlik mesafesi."));
    field(b, 0, QStringLiteral("Pasoya Yaklaşma"), m_passApp);
    next(b);
    m_fromSafety = check(b, 0, QStringLiteral("Emniyet Mesafesinden Yaklaş"), p.approachFromSafety);
    next(b);
    m_picLink = addTab(QStringLiteral("Bağlantılar"), b, 5);
    connect(m_long, &QButtonGroup::idClicked, this, &ZLevelDialog::refresh);
    connect(m_short, &QButtonGroup::idClicked, this, &ZLevelDialog::refresh);

    finish(true, QStringLiteral("Çizgi (model tipi Çizgi iken işleme sınırı olan kapalı çizimler)"));
    // Takım No <-> Takım sayfası
    if (QComboBox *tc = toolCombo()) {
        m_toolNo->setValue(tc->currentData().toInt());
        connect(m_toolNo, &QSpinBox::valueChanged, this, [tc](int n) {
            const int i = tc->findData(n);
            if (i >= 0 && i != tc->currentIndex()) tc->setCurrentIndex(i);
        });
        connect(tc, &QComboBox::currentIndexChanged, this, [this, tc] {
            const QSignalBlocker bl(m_toolNo);
            m_toolNo->setValue(tc->currentData().toInt());
        });
    }
    updateTips();
    refresh();
}

QPushButton *ZLevelDialog::editButton() {
    auto *b = new QPushButton(QStringLiteral("Düzenle..."));
    b->setMinimumWidth(120);
    return b;
}

void ZLevelDialog::updateTips() {
    auto mark = [](QPushButton *b, bool on, const QString &tip) {
        b->setText(on ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle..."));
        b->setToolTip(tip);
    };
    mark(m_multiBtn, m_x.multiPassCount > 1, m_x.multiPassCount > 1 ? QStringLiteral("%1 paso, aralık %2 mm").arg(m_x.multiPassCount).arg(m_x.multiPassStep) : QStringLiteral("Tek paso"));
    mark(m_cornerBtn, m_x.cornerMode == 1 || m_x.cornerSlow,
         QStringLiteral("%1%2").arg(m_x.cornerMode == 1 ? QStringLiteral("Köşeler yuvarlatılır") : QStringLiteral("Keskin köşe"),
                                    m_x.cornerSlow ? QStringLiteral(", köşede %%1 ilerleme").arg(m_x.cornerFeedPct, 0, 'f', 0) : QString()));
    mark(m_checkBtn, !m_x.checkGeom.empty(), QStringLiteral("%1 kontrol çizimi").arg(m_x.checkGeom.size()));
    mark(m_angledBtn, m_x.angledOpen, m_x.angledOpen ? QStringLiteral("Açılı kesim %1°").arg(m_x.angledOpenDeg) : QStringLiteral("Açılı kesim kapalı"));
    static const char *sh[] = {"Sığ alanlar Z seviyede", "Sığ alanlar atlanır", "Sığ alanlar paralel pasolarla"};
    mark(m_shallowBtn, m_x.shallowMode != 0, QString::fromUtf8(sh[std::clamp(m_x.shallowMode, 0, 2)]));
    mark(m_interBtn, m_x.interRough, m_x.interRough ? QStringLiteral("Ara Z seviye açık") : QStringLiteral("Ara Z seviye kapalı"));
    mark(m_curveBtn, m_x.curveTol > 1e-9, m_x.curveTol > 1e-9 ? QStringLiteral("3D eğri toleransı %1 mm").arg(m_x.curveTol) : QStringLiteral("3D eğri kapalı"));
}

void ZLevelDialog::editMultiPass() {
    SubDialog s(this, QStringLiteral("Çoklu Paso"), QStringLiteral("Her seviyede duvardan uzakta ön pasolar atılır, son paso duvarda. "
                                                                  "Paso sayısı 1: tek paso."));
    auto *n = new QSpinBox;
    n->setRange(1, 20);
    n->setValue(m_x.multiPassCount);
    auto *st = spin(m_x.multiPassStep, 0.001, 50, 3, QStringLiteral(" mm"));
    s.form->addRow(QStringLiteral("Paso sayısı"), n);
    s.form->addRow(QStringLiteral("Paso aralığı"), st);
    if (!s.run()) return;
    m_x.multiPassCount = n->value();
    m_x.multiPassStep = st->value();
    updateTips();
}

void ZLevelDialog::editCorner() {
    SubDialog s(this, QStringLiteral("Köşe Stratejisi"), QStringLiteral("Köşeler Genel > Minimum Yarıçap ile yuvarlatılabilir. Köşede yavaşla: "
                                                                       "bu açıdan keskin köşelerin çevresinde ilerleme düşer."));
    auto *mode = new QComboBox;
    mode->addItems({QStringLiteral("Keskin"), QStringLiteral("Yuvarlat")});
    mode->setCurrentIndex(std::clamp(m_x.cornerMode, 0, 1));
    auto *slow = new QCheckBox(QStringLiteral("Köşede yavaşla"));
    slow->setChecked(m_x.cornerSlow);
    auto *ang = spin(m_x.cornerAngle, 1, 179, 1, QStringLiteral(" °"));
    auto *pct = spin(m_x.cornerFeedPct, 1, 100, 0, QStringLiteral(" %"));
    auto *dist = spin(m_x.cornerDist, 0.01, 100, 2, QStringLiteral(" mm"));
    s.form->addRow(QStringLiteral("Köşe"), mode);
    s.form->addRow(slow);
    s.form->addRow(QStringLiteral("Köşe açısı (altı)"), ang);
    s.form->addRow(QStringLiteral("İlerleme"), pct);
    s.form->addRow(QStringLiteral("Mesafe"), dist);
    if (!s.run()) return;
    m_x.cornerMode = mode->currentIndex();
    m_x.cornerSlow = slow->isChecked();
    m_x.cornerAngle = ang->value();
    m_x.cornerFeedPct = pct->value();
    m_x.cornerDist = dist->value();
    if (m_x.cornerMode == 1 && m_minR->value() <= 1e-9) m_minR->setValue(m_ctx.tools ? 1.0 : 1.0);
    updateTips();
}

void ZLevelDialog::editCheckGeom() {
    SubDialog s(this, QStringLiteral("Kontrol Yüzeyleri"), QStringLiteral("İşaretli kapalı çizimlerin içine takım girmez (takım yarıçapı + boşluk). "
                                                                         "Mengene ağzı, korunacak bölge gibi."));
    auto *list = new QListWidget;
    list->setMinimumSize(360, 180);
    if (m_ctx.drawing) {
        for (size_t i = 0; i < m_ctx.drawing->items.size(); ++i) {
            const Polyline2D &pl = m_ctx.drawing->items[i];
            if (!pl.closed) continue;
            auto *it = new QListWidgetItem(QStringLiteral("Çizim %1  (%2 nokta)%3").arg(i + 1).arg(pl.pts.size()).arg(pl.layer.isEmpty() ? QString() : QStringLiteral("  ") + pl.layer));
            it->setData(Qt::UserRole, static_cast<int>(i));
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(std::find(m_x.checkGeom.begin(), m_x.checkGeom.end(), static_cast<int>(i)) != m_x.checkGeom.end() ? Qt::Checked : Qt::Unchecked);
            list->addItem(it);
        }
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
}

void ZLevelDialog::editAngled() {
    SubDialog s(this, QStringLiteral("Açılı Kesim"), QStringLiteral("Açık konturlar bir üst seviyeden bu açıyla eğimli inerek kesilir (seviye geçiş izi kalmaz)."));
    auto *on = new QCheckBox(QStringLiteral("Açılı kesim"));
    on->setChecked(m_x.angledOpen);
    auto *ang = spin(m_x.angledOpenDeg, 0.5, 60, 1, QStringLiteral(" °"));
    s.form->addRow(on);
    s.form->addRow(QStringLiteral("Açı"), ang);
    if (!s.run()) return;
    m_x.angledOpen = on->isChecked();
    m_x.angledOpenDeg = ang->value();
    updateTips();
}

void ZLevelDialog::editShallow() {
    SubDialog s(this, QStringLiteral("Sığ Alanlar"), QStringLiteral("Eğimi sınır açısından az olan (yataya yakın) alanlar Z seviyede seyrek kalır. "
                                                                   "Atla: yalnız dik alanlar işlenir. Paralel: sığ alanlar ayrıca paralel pasolarla işlenir."));
    auto *mode = new QComboBox;
    mode->addItems({QStringLiteral("Z seviyede işle"), QStringLiteral("Atla"), QStringLiteral("Paralel pasolarla işle")});
    mode->setCurrentIndex(std::clamp(m_x.shallowMode, 0, 2));
    auto *ang = spin(m_x.shallowAngle, 1, 89, 1, QStringLiteral(" °"));
    auto *st = spin(m_x.shallowStepPct, 1, 100, 1, QStringLiteral(" %"));
    auto *dir = spin(m_x.shallowDir, -360, 360, 1, QStringLiteral(" °"));
    s.form->addRow(QStringLiteral("Sığ alanlar"), mode);
    s.form->addRow(QStringLiteral("Sınır açısı"), ang);
    s.form->addRow(QStringLiteral("Paralel yana kayma (% çap)"), st);
    s.form->addRow(QStringLiteral("Paralel açı"), dir);
    if (!s.run()) return;
    m_x.shallowMode = mode->currentIndex();
    m_x.shallowAngle = ang->value();
    m_x.shallowStepPct = st->value();
    m_x.shallowDir = dir->value();
    updateTips();
}

void ZLevelDialog::editInterZ() {
    SubDialog s(this, QStringLiteral("Ara Z Seviye İşleme"), QStringLiteral("Seviyeler arasında sığ yerlerde kalan basamaklar ara seviyelerle alınır. "
                                                                           "Ara paso 0: paso miktarının yarısı."));
    auto *on = new QCheckBox(QStringLiteral("Ara Z seviye"));
    on->setChecked(m_x.interRough);
    auto *st = spin(m_x.interStep, 0, 50, 3, QStringLiteral(" mm"));
    s.form->addRow(on);
    s.form->addRow(QStringLiteral("Ara paso"), st);
    if (!s.run()) return;
    m_x.interRough = on->isChecked();
    m_x.interStep = st->value();
    updateTips();
}

void ZLevelDialog::editCurve() {
    SubDialog s(this, QStringLiteral("3D Eğri"), QStringLiteral("Konturlar bu toleransla sadeleştirilir (daha az nokta, daha düzgün eğri). 0: kapalı."));
    auto *tol = spin(m_x.curveTol, 0, 1, 4, QStringLiteral(" mm"));
    s.form->addRow(QStringLiteral("Tolerans"), tol);
    if (!s.run()) return;
    m_x.curveTol = tol->value();
    updateTips();
}

void ZLevelDialog::refresh() {
    if (!m_picLink) return;  // kurulum sürüyor
    m_picGen->setPixmap(oppic::zlevelGeneral(230, 165));
    m_picDepth->setPixmap(oppic::depth(m_flats->isChecked() || m_prism->isChecked(), 230, 165));
    m_picCtrl->setPixmap(oppic::control(m_order->currentIndex(), m_regional->isChecked(), 230, 165));
    m_picSE->setPixmap(oppic::startEnd(m_startMode->checkedId(), 230, 165));
    m_picLead->setPixmap(oppic::lead(m_leadType->currentIndex(), 230, 165));
    m_picLink->setPixmap(oppic::links(m_long->checkedId(), m_short->checkedId(), 230, 165));
}

void ZLevelDialog::applyParams(OpParams &p) const {
    // Düzenle... pencereleri
    p.multiPassCount = m_x.multiPassCount;
    p.multiPassStep = m_x.multiPassStep;
    p.cornerMode = m_x.cornerMode;
    p.cornerSlow = m_x.cornerSlow;
    p.cornerAngle = m_x.cornerAngle;
    p.cornerFeedPct = m_x.cornerFeedPct;
    p.cornerDist = m_x.cornerDist;
    p.checkGeom = m_x.checkGeom;
    p.checkClear = m_x.checkClear;
    p.angledOpen = m_x.angledOpen;
    p.angledOpenDeg = m_x.angledOpenDeg;
    p.shallowMode = m_x.shallowMode;
    p.shallowAngle = m_x.shallowAngle;
    p.shallowStepPct = m_x.shallowStepPct;
    p.shallowDir = m_x.shallowDir;
    p.interRough = m_x.interRough;
    p.interStep = m_x.interStep;
    p.curveTol = m_x.curveTol;
    p.fixtureCheck = m_fixture->isChecked() && m_x.fixtureCheck;
    p.fixtures = m_x.fixtures;
    p.fixtureClear = m_x.fixtureClear;
    p.ecLinks = true;
    // Genel
    p.modelType = m_model->checkedId() == 0 ? 1 : 0;
    p.selectedOnly = m_selOnly->isChecked();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.allowance = m_ofs->value();
    const bool xy = m_xyOfs->value() > kBlank + 1e-9, z = m_zOfs->value() > kBlank + 1e-9;
    p.useXYZAllowance = xy || z;
    p.xyAllowance = xy ? m_xyOfs->value() : p.allowance;
    p.zAllowance = z ? m_zOfs->value() : p.allowance;
    p.minRadius = m_minR->value();
    p.smoothCorners = m_x.cornerMode == 1;
    p.radiusComp = m_comp->currentIndex();
    p.comment = m_comment->text();
    p.resolution = m_tol->value();
    p.arcFeedAdjust = m_arcFeed->isChecked();
    // Derinlik
    p.endRetract = m_end->currentIndex() == 1 ? 2 : m_end->currentIndex() == 2 ? 1 : 0;
    p.helical = m_helical->isChecked();
    p.noFinalHelixPass = m_noClean->isChecked();
    p.useSubprogram = m_sub->isChecked();
    p.detectFlats = m_flats->isChecked();
    p.bottomUp = m_bottomUp->isChecked();
    p.safeZ = m_safe->value();
    p.retractDist = m_retract->value();
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value());
    p.zStep = m_step->value();
    p.evenSteps = m_even->isChecked();
    p.scallopHeight = m_scallop->value();
    p.contactMode = m_contact->isChecked();
    p.contactAngle = m_contactAng->value();
    // Kontrol
    p.regional = m_regional->isChecked();
    p.order = m_order->currentIndex();
    p.zigzagWidth = m_zigzag->value();
    p.protectSolid = m_protect->isChecked();
    p.offsetToSolid = m_ofsSolid->isChecked();
    p.findUndercut = m_undercut->isChecked();
    p.prismatic = m_prism->isChecked();
    p.ncOutput = m_ncOut->currentIndex();
    p.offset3D = m_ofs3d->isChecked();
    p.deleteEmpty = m_delEmpty->isChecked();
    p.closeOpenPockets = !m_cutEdges->isChecked();
    p.boundaryCtrl = m_bctrl->currentIndex();
    p.boundaryOffset = m_bofs->value();
    // Başlangıç / Bitiş
    p.entryMode = m_entry->currentIndex();
    p.entryX = m_entryX->value();
    p.entryY = m_entryY->value();
    p.autoStart = p.entryMode == 0;
    p.startX = p.entryX;
    p.startY = p.entryY;
    p.exitMode = m_exit->currentIndex();
    p.exitX = m_exitX->value();
    p.exitY = m_exitY->value();
    p.closedDir = m_closedDir->currentIndex();
    p.startExt = m_startExt->value();
    p.endExt = m_endExt->value();
    p.overlap = m_overlap->value();
    p.startMode = m_startMode->checkedId();
    p.minMaxAxis = m_minMax->currentIndex();
    p.longEdgePos = m_longEdge->currentIndex();
    p.edgeRatio = m_ratio->value();
    // Yaklaşma
    p.leadType = m_leadType->currentIndex();
    p.leadAngled = m_leadAngled->isChecked();
    p.leadFeedPct = m_leadFeed->value();
    p.leadSame = m_same->isChecked();
    p.leadInAngle = m_inAngle->value();
    p.leadInRadius = m_inRadius->value();
    p.leadInLength = m_inLength->value();
    p.leadInPerp = m_inPerp->value();
    p.leadOutAngle = m_outAngle->value();
    p.leadOutRadius = m_outRadius->value();
    p.leadOutLength = m_outLength->value();
    p.leadOutPerp = m_outPerp->value();
    p.leadApply = m_inLongOnly->isChecked() ? 0 : 1;
    p.leadOutApply = m_outLongOnly->isChecked() ? 0 : 1;
    // Bağlantılar
    p.longLink = m_long->checkedId();
    p.shortLink = m_short->checkedId();
    p.shortLinkDist = m_shortDist->value();
    p.approachDist = m_clear->value();
    p.passApproach = m_passApp->value() <= m_passApp->minimum() + 1e-9 ? -1 : m_passApp->value();
    p.linkFeedPct = m_linkFeed->value();
    p.plungeAtFeed = m_plungeFeed->isChecked();
    p.approachFromSafety = m_fromSafety->isChecked();
}

QString ZLevelDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul>"
            "<li><b>Model tipi</b>: Çizgi = Sınır sayfasındaki kapalı çizimlerin içi; Yüzey = tüm model.</li>"
            "<li><b>İşlenecek yüzeyi seç</b>: yalnız seçili unsurlar.</li>"
            "<li><b>İşleme yönü</b>: aynı / ters / çift yönlü (açık konturlarda zikzak).</li>"
            "<li><b>Ofset / XY / Z ofset</b>: pay. <b>Minimum yarıçap</b>: köşe yuvarlatma.</li>"
            "<li><b>Radyus telafisi</b>: G41 / G42 D. <b>Çoklu paso</b>: duvardan ön pasolar.</li>"
            "<li><b>Yay ilerlemesini ayarla</b>: iç yaylarda F düşer.</li></ul>");
    case 1:
        return QStringLiteral(
            "<b>Derinlik</b><ul>"
            "<li><b>Helisel</b>: kapalı konturlar kesintisiz helis; <b>Temizleme pasosunu iptal et</b>: sondaki düz tur yok.</li>"
            "<li><b>Altprogram</b>: tekrar eden seviyeler M98 H. <b>Düzlemsel alan</b>: düz tabanlara seviye. <b>Alttan üste</b>.</li>"
            "<li><b>Geri çekilme</b>: bağlantıdan önce G01 ile kalkış.</li>"
            "<li><b>Paso miktarı</b>: seviye aralığı; <b>Talaş yüksekliği</b>: sığ yerlerde ara seviye.</li>"
            "<li><b>Sürekli temas</b>: sığ yerlerde geçiş yüzeyi izler.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul>"
            "<li><b>Bölgesel işle / Sırala / Zigzag genişliği</b>.</li>"
            "<li><b>Fikstür kontrolü</b>, <b>Katıyı koru</b> (giriş / bağlantı denetimi), <b>Ofseti katıya uygula</b>.</li>"
            "<li><b>Terskesim</b>: ters açılı yüzey notu. <b>Boş terskesimleri sil</b>: kısa konturlar atılır.</li>"
            "<li><b>Prizmatik</b>: seviyeler düz tabanlar arasında eşit. <b>3D dikey ofset</b>. <b>Kenarları kes</b>.</li>"
            "<li><b>Seçenekler</b>: köşe stratejisi, kontrol yüzeyleri, açılı kesim, sığ alanlar, ara Z seviye, 3D eğri.</li></ul>");
    case 3:
        return QStringLiteral(
            "<b>Başlangıç/Bitiş</b><ul>"
            "<li><b>Giriş / çıkış noktası</b>: otomatik veya verilen nokta.</li>"
            "<li><b>İşleme yönü</b>: kapalı konturların dönüşü.</li>"
            "<li><b>Başlangıç / bitiş uzatması, taşma</b>.</li>"
            "<li><b>Başlangıç/Bitiş ayarları</b>: seç, min/max, en uzun kenar, keskin köşe, giriş noktasına yakın.</li></ul>");
    case 4:
        return QStringLiteral(
            "<b>Yaklaşma</b><ul>"
            "<li><b>Tip</b>: yok / yatay / teğet / dikey / işleme yönüne dik. <b>Açılı yaklaş</b>.</li>"
            "<li><b>Açı / yarıçap / uzunluk / dik</b>; <b>Sadece uzun bağlantıda</b> giriş ve çıkış için ayrı.</li></ul>");
    default:
        return QStringLiteral(
            "<b>Bağlantılar</b><ul>"
            "<li><b>Uzun bağlantı</b>: optimize / emniyet mesafesi. <b>Kısa bağlantı</b>: düz / basamak / yumuşak.</li>"
            "<li><b>Güvenlik mesafesi</b>, <b>Pasoya yaklaşma</b>, <b>İlerleme yüzdesi</b>, <b>İlerleme hızıyla dal</b>, "
            "<b>Emniyet mesafesinden yaklaş</b>.</li></ul>");
    }
}
