#include "RoughDialog.h"
#include "OpPictures.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr double kBlank = -100.0;  // XY / Z ofseti boş (genel ofset kullanılır)

QDoubleSpinBox *spin(double v, double lo, double hi, int dec, const QString &suffix = {}) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    s->setMinimumWidth(120);
    return s;
}

// Küçük ayar penceresi: form + TAMAM / İptal
struct SubDialog {
    QDialog d;
    QFormLayout *form = nullptr;
    SubDialog(QWidget *parent, const QString &title, const QString &info) : d(parent) {
        d.setWindowTitle(title);
        auto *v = new QVBoxLayout(&d);
        if (!info.isEmpty()) {
            auto *l = new QLabel(info);
            l->setWordWrap(true);
            l->setMaximumWidth(420);
            v->addWidget(l);
        }
        form = new QFormLayout;
        v->addLayout(form);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("TAMAM"));
        bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
        QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
        QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        v->addWidget(bb);
    }
    bool run() { return d.exec() == QDialog::Accepted; }
};

}  // namespace

RoughDialog::RoughDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Kaba İşleme"));
    const OpParams &p = op.p;
    const bool adaptive = op.type == OpType::AdaptiveRough;

    // =================== GENEL ===================
    Form g = newForm();
    m_model = radios(g, 0, QStringLiteral("Model Tipi"), {QStringLiteral("Çizgi"), QStringLiteral("Yüzey")}, p.modelType == 1 ? 0 : 1);
    m_model->button(0)->setToolTip(QStringLiteral("Çizgi: Sınır sayfasında seçili kapalı çizimlerin içi işlenir."));
    m_model->button(1)->setToolTip(QStringLiteral("Yüzey: 3D modelin tamamı (veya seçili unsurlar) işlenir."));
    next(g);
    next(g);
    m_strategy = combo({QStringLiteral("Forma Gör"), QStringLiteral("Paralel"), QStringLiteral("Dalgaformu")}, adaptive ? 2 : std::clamp(p.roughStrategy, 0, 1));
    m_strategy->setToolTip(QStringLiteral("Forma Gör: her seviyede şekle göre ofset halkaları.\nParalel: açı yönünde tarama.\n"
                                          "Dalgaformu: sabit kavramalı (adaptif, trokoidal) kaba işleme."));
    field(g, 0, QStringLiteral("Strateji"), m_strategy);
    next(g);
    m_cutDir = combo({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Karışık")}, p.cutDir);
    m_cutDir->setToolTip(QStringLiteral("Aynı yönlü: tırmanma. Ters yönlü: karşı frezeleme. Karışık: paralelde zikzak."));
    field(g, 0, QStringLiteral("İşleme Yönü"), m_cutDir);
    next(g);
    m_ofs = num(p.allowance, -5, 50, 3);
    m_ofs->setToolTip(QStringLiteral("Model yüzeyine bırakılan pay (XY ve Z). XY / Z ofseti girilirse onlar kullanılır."));
    field(g, 0, QStringLiteral("Ofset"), m_ofs);
    next(g);
    m_xyOfs = num(p.useXYZAllowance ? p.xyAllowance : kBlank, kBlank, 50, 3, QStringLiteral(" "));
    m_xyOfs->setToolTip(QStringLiteral("Yan duvar payı. Boş: Ofset değeri."));
    field(g, 0, QStringLiteral("XY Ofset"), m_xyOfs);
    next(g);
    m_zOfs = num(p.useXYZAllowance ? p.zAllowance : kBlank, kBlank, 50, 3, QStringLiteral(" "));
    m_zOfs->setToolTip(QStringLiteral("Taban payı. Boş: Ofset değeri."));
    field(g, 0, QStringLiteral("Z Ofset"), m_zOfs);
    m_inter = check(g, 1, QStringLiteral("Ara Kaba"), p.interRough);
    m_inter->setToolTip(QStringLiteral("Ana seviyeler arasındaki basamaklarda kalan malzeme ara seviyelerde alınır (Derinlik > Ara Dilimleme)."));
    next(g);
    m_selRough = check(g, 0, QStringLiteral("Kaba İşlemeyi Seç"), op.type == OpType::RestRough);
    m_selRough->setToolTip(QStringLiteral("Önceki kaba işlemin takımının bıraktığı malzeme işlenir (Kütük Tipi = Önceki Takım)."));
    m_stepOver = num(p.stepOverPct, 1, 100, 1);
    m_stepOver->setToolTip(QStringLiteral("Yan paso, takım çapının yüzdesi. Dalgaformunda kavrama genişliği."));
    field(g, 1, QStringLiteral("Yana Kayma %"), m_stepOver);
    next(g);
    m_tol = num(p.resolution, 0.01, 2, 3);
    m_tol->setToolTip(QStringLiteral("Hesap ızgarası (mm). Küçük değer daha hassas, daha yavaş."));
    field(g, 0, QStringLiteral("Tolerans"), m_tol);
    m_angle = num(p.angleDeg, -360, 360, 2);
    m_angle->setToolTip(QStringLiteral("Paralel stratejide tarama yönünün X eksenine göre açısı."));
    field(g, 1, QStringLiteral("Paralellik Açısı"), m_angle);
    next(g);
    m_finalStep = num(p.finalStepPct, 0, 100, 1);
    m_finalStep->setToolTip(QStringLiteral("0'dan büyükse duvarda ayrı son paso: önce duvardan bu kadar (çapın %'si) uzakta, sonra duvarda."));
    field(g, 0, QStringLiteral("Son Paso % Yana Kayma"), m_finalStep);
    m_islandBtn = editButton(QString());
    connect(m_islandBtn, &QPushButton::clicked, this, &RoughDialog::editIsland);
    field(g, 1, QStringLiteral("Ada Ofseti"), m_islandBtn);
    next(g);
    m_comment = new QLineEdit(p.comment);
    m_comment->setToolTip(QStringLiteral("G-koda yorum satırı olarak yazılır."));
    field(g, 0, QStringLiteral("Açıklama"), m_comment);
    next(g);
    section(g, QStringLiteral("Kütük"));
    m_stockType = combo({QStringLiteral("Yok"), QStringLiteral("Önceki Takım")}, op.type == OpType::RestRough ? 1 : 0);
    m_stockType->setToolTip(QStringLiteral("Yok: ham parçanın tamamı. Önceki Takım: önceki (büyük) takımın bıraktığı malzeme (artık kaba)."));
    field(g, 0, QStringLiteral("Kütük Tipi"), m_stockType);
    m_stockOffset = num(p.stockOffset, 0, 100, 2);
    m_stockOffset->setToolTip(QStringLiteral("Ham parçayı üstte ve yanlarda bu kadar büyüt."));
    field(g, 1, QStringLiteral("Kütük Ofseti"), m_stockOffset);
    next(g);
    m_undercut = check(g, 0, QStringLiteral("Terskesim Bul"), p.findUndercut);
    m_undercut->setToolTip(QStringLiteral("Modeldeki alttan görünen (ters açılı) yüzeyler bulunur, uyarı ve G-kod yorumu olarak bildirilir."));
    m_refTool = new QComboBox;
    if (ctx.tools)
        for (const Tool &t : ctx.tools->tools) m_refTool->addItem(QStringLiteral("T%1  %2").arg(t.number).arg(t.name), t.number);
    m_refTool->setCurrentIndex(std::max(0, m_refTool->findData(p.refToolNumber)));
    m_refTool->setToolTip(QStringLiteral("Kütük tipi Önceki Takım: malzemeyi bırakan önceki kaba takım."));
    field(g, 1, QStringLiteral("Önceki Takım"), m_refTool);
    next(g);
    m_refAllow = num(p.refAllowance, 0, 20, 3);
    m_refAllow->setToolTip(QStringLiteral("Önceki takımın bıraktığı pay."));
    field(g, 1, QStringLiteral("Önceki Pay"), m_refAllow);
    next(g);
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 6);
    // Bağlı alanlar: Kaba işlemeyi seç = kütük tipi Önceki Takım; dalgaformu artık işlemede kullanılmaz
    connect(m_selRough, &QCheckBox::toggled, this, [this](bool on) { m_stockType->setCurrentIndex(on ? 1 : 0); });
    connect(m_stockType, &QComboBox::currentIndexChanged, this, [this](int i) {
        const QSignalBlocker b(m_selRough);
        m_selRough->setChecked(i == 1);
        if (i == 1 && m_strategy->currentIndex() == 2) m_strategy->setCurrentIndex(0);
    });
    connect(m_strategy, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (i == 2 && m_stockType->currentIndex() == 1) m_stockType->setCurrentIndex(0);
    });

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_end = combo({QStringLiteral("Emniyet M"), QStringLiteral("Güvenlik M"), QStringLiteral("Yerinde Kal")}, p.endRetract == 2 ? 1 : p.endRetract == 1 ? 2 : 0);
    m_end->setToolTip(QStringLiteral("Emniyet M: emniyet yüksekliğine çıkar. Güvenlik M: malzemenin güvenlik mesafesi kadar üstüne çıkar.\nYerinde Kal: son noktada kalır."));
    field(d, 0, QStringLiteral("İşlem Sonunda"), m_end);
    next(d);
    m_sub = check(d, 0, QStringLiteral("Altprogram Kullan"), p.useSubprogram);
    m_sub->setToolTip(QStringLiteral("Aynı şekilde tekrar eden seviyeler bir kez yerel altprogram (N.. G91 ... M99) olarak yazılır,\n"
                                     "her seviyede M98 H.. ile çağrılır. Program kısalır."));
    next(d);
    m_flats = check(d, 0, QStringLiteral("Düzlemsel Alan Algıla"), p.detectFlats);
    m_flats->setToolTip(QStringLiteral("Düz tabanlara ayrıca seviye eklenir (paso aralığına düşmese de)."));
    next(d);
    m_flatW = num(p.flatMinWidth, 0, 1000, 2, QStringLiteral(" "));
    m_flatW->setToolTip(QStringLiteral("Algılanacak düz alanın en küçük genişliği. Boş: takım çapı."));
    field(d, 0, QStringLiteral("Minimum Genişlik"), m_flatW);
    next(d);
    m_flatsFirst = check(d, 0, QStringLiteral("Ek Kesimleri Öncele"), p.flatsFirst);
    m_flatsFirst->setToolTip(QStringLiteral("İşaretli: düz alan seviyeleri yukarıdan aşağı sıraya katılır. Değilse en sonda yapılır."));
    next(d);
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    m_safe->setToolTip(QStringLiteral("Hızlı hareket yüksekliği: ham parça üstünden yukarı."));
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_top = num(p.useStockTop && ctx.stock.valid ? ctx.stock.max.z() : p.topZ, -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("İlk seviyenin üstü (Z). Kütük seviyesini kullan işaretliyse ham parça üstü."));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_useStockTop = check(d, 0, QStringLiteral("Kütük Seviyesini Kullan"), p.useStockTop);
    m_useStockTop->setToolTip(QStringLiteral("Başlangıç derinliği ham parça üstü (kütük ofseti dahil)."));
    next(d);
    m_bottom = num(p.limitBottom ? p.bottomZ : -2000, -2000, 2000, 3, QStringLiteral("Model tabanı"));
    m_bottom->setToolTip(QStringLiteral("En alt seviye (Z). En küçük değerde: modelin en derin yeri."));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_step = num(p.stepDown, 0.05, 100, 3);
    m_step->setToolTip(QStringLiteral("Seviyeler arası derinlik."));
    field(d, 0, QStringLiteral("Paso Miktarı"), m_step);
    m_even = check(d, 1, QStringLiteral("Pasoları Eşit Dağıt"), p.evenSteps);
    m_even->setToolTip(QStringLiteral("Toplam derinlik eşit pasolara bölünür (paso miktarını aşmadan)."));
    next(d);
    m_interBtn = editButton(QString());
    connect(m_interBtn, &QPushButton::clicked, this, &RoughDialog::editInterSlice);
    field(d, 0, QStringLiteral("Ara Dilimleme"), m_interBtn);
    field(d, 1, QStringLiteral("Teknoloji"), techCombo());
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 5);
    connect(m_top, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_top->hasFocus() && m_useStockTop->isChecked()) m_useStockTop->setChecked(false);
    });
    connect(m_useStockTop, &QCheckBox::toggled, this, [this, ctx](bool on) {
        if (on && ctx.stock.valid) m_top->setValue(ctx.stock.max.z() + m_stockOffset->value());
    });
    connect(m_flatW, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_flatW->hasFocus() && !m_flats->isChecked()) m_flats->setChecked(true);
    });

    // =================== KONTROL ===================
    Form c = newForm();
    m_order = combo({QStringLiteral("En Yakına"), QStringLiteral("Sıralı")}, p.order);
    m_order->setToolTip(QStringLiteral("En yakına: bir sonraki paso en yakın olandan seçilir. Sıralı: üretim sırasıyla."));
    field(c, 0, QStringLiteral("Sırala"), m_order);
    next(c);
    m_zigzag = num(p.zigzagWidth, 0, 1000, 2);
    m_zigzag->setToolTip(QStringLiteral("Forma Gör: bundan dar bölgeler (en geniş iç çember çapı) halkalar yerine zikzakla işlenir."));
    field(c, 0, QStringLiteral("Zigzag Genişliği"), m_zigzag);
    next(c);
    m_prism = check(c, 0, QStringLiteral("Prizmatik Geometri"), p.prismatic);
    m_prism->setToolTip(QStringLiteral("Düz duvarlı parçalar: her düz taban tam bir seviye olur, aradaki derinlik eşit pasolara bölünür."));
    next(c);
    m_smooth = check(c, 0, QStringLiteral("Köşeleri Yumuşat"), p.smoothCorners);
    m_smooth->setToolTip(QStringLiteral("Ofset halkalarının köşeleri Minimum Yarıçap ile yuvarlatılır."));
    next(c);
    m_regional = check(c, 0, QStringLiteral("Bölgesel İşle"), p.regional);
    m_regional->setToolTip(QStringLiteral("Her bölge tabanına kadar bitirilip diğerine geçilir."));
    next(c);
    m_closeOpen = check(c, 0, QStringLiteral("Açık Cepleri Kapa"), p.closeOpenPockets);
    m_closeOpen->setToolTip(QStringLiteral("İşaretli: takım ham parça dışına çıkmaz, içeriden girer."));
    next(c);
    m_minR = num(p.minRadius, 0, 100, 3, QStringLiteral(" "));
    m_minR->setToolTip(QStringLiteral("Köşe yumuşatma yarıçapı. Boş: takım yarıçapının %20'si."));
    field(c, 0, QStringLiteral("Minimum Yarıçap"), m_minR);
    m_ncOut = combo({QStringLiteral("Yok"), QStringLiteral("Doğrusal"), QStringLiteral("Yay")}, p.ncOutput);
    m_ncOut->setToolTip(QStringLiteral("Yok: post ayarı. Doğrusal: yalnız G1. Yay: yaya oturan noktalar G2/G3."));
    field(c, 1, QStringLiteral("NC Çıktı Tipi"), m_ncOut);
    next(c);
    section(c, QStringLiteral("Sınır Kontrolü"));
    m_bctrl = combo({QStringLiteral("Merkezde"), QStringLiteral("İçinde"), QStringLiteral("Dışında")}, p.boundaryCtrl);
    m_bctrl->setToolTip(QStringLiteral("Sınır (çizgi / unsur) üzerinde takım merkezi, takım sınırın içinde veya dışında."));
    field(c, 0, QStringLiteral("Takım Kontrolü"), m_bctrl);
    m_bofs = num(p.boundaryOffset, -100, 100, 3);
    m_bofs->setToolTip(QStringLiteral("Sınırı bu kadar büyüt (+) veya küçült (-)."));
    field(c, 1, QStringLiteral("Offset"), m_bofs);
    next(c);
    section(c, QStringLiteral("Dalgaformu Seçenekleri"));
    m_highFeed = check(c, 0, QStringLiteral("Geçişte Yüksek İlerleme"), p.linkHighFeed);
    m_highFeed->setToolTip(QStringLiteral("Temizlenmiş bölgedeki bağlantı hareketleri kesme ilerlemesinin %300'ü ile."));
    m_smoothR = num(p.smoothRadius, 0, 100, 3, QStringLiteral(" "));
    m_smoothR->setToolTip(QStringLiteral("Dalgaformu yolunun köşeleri bu yarıçapla yuvarlatılır (bölge dışına taşmıyorsa)."));
    field(c, 1, QStringLiteral("Radyus Yumuşat"), m_smoothR);
    next(c);
    m_linkLift = num(p.linkLift, 0, 50, 3);
    m_linkLift->setToolTip(QStringLiteral("Bağlantılarda tabandan bu kadar kalkarak geçer (sürtmeyi önler)."));
    field(c, 0, QStringLiteral("Geçiş Yüksekliği"), m_linkLift);
    m_cleanup = check(c, 1, QStringLiteral("Temizleme Pasosu"), p.cleanupPass);
    m_cleanup->setToolTip(QStringLiteral("Her seviyede duvar boyunca temizleme pasosu."));
    next(c);
    m_avoidSlot = check(c, 0, QStringLiteral("Talaş Önle"), p.avoidSlot);
    m_avoidSlot->setToolTip(QStringLiteral("Tam genişlikte (kanal gibi) kesimler trokoidal döngülerle yapılır."));
    m_autoStart = check(c, 1, QStringLiteral("Otomatik Başlangıç Noktası"), p.autoStart);
    m_autoStart->setToolTip(QStringLiteral("İşaretsiz: işleme Başlangıç X / Y noktasına en yakın yerden başlar."));
    next(c);
    m_slotFeed = num(p.slotFeedPct, 1, 1000, 1);
    m_slotFeed->setToolTip(QStringLiteral("Tam genişlikteki kesimlerin ilerlemesi, kesme ilerlemesinin yüzdesi."));
    field(c, 0, QStringLiteral("Talaş İlerlemesi"), m_slotFeed);
    m_slotW = num(p.slotWidth2, 0, 100, 3, QStringLiteral(" "));
    m_slotW->setToolTip(QStringLiteral("Trokoidal döngü genişliği (mm). Boş: takım çapının %20'si."));
    field(c, 1, QStringLiteral("Talaş Genişliği"), m_slotW);
    next(c);
    m_slotNoRound = check(c, 0, QStringLiteral("Talaş Yuvarlamasını Önle"), p.slotNoRound);
    m_slotNoRound->setToolTip(QStringLiteral("Trokoidal döngüler yay yerine köşeli (6 kenar) yapılır."));
    m_startX = num(p.startX, -10000, 10000, 3);
    field(c, 1, QStringLiteral("Başlangıç X"), m_startX);
    next(c);
    m_startY = num(p.startY, -10000, 10000, 3);
    field(c, 1, QStringLiteral("Başlangıç Y"), m_startY);
    next(c);
    section(c, QStringLiteral("Tam Genişlikte Kesim"));
    m_trochBtn = editButton(QString());
    connect(m_trochBtn, &QPushButton::clicked, this, &RoughDialog::editTrochoidal);
    field(c, 0, QStringLiteral("Trokodial"), m_trochBtn);
    m_fixBtn = editButton(QString());
    connect(m_fixBtn, &QPushButton::clicked, this, &RoughDialog::editFixtures);
    field(c, 1, QStringLiteral("Fikstür Kontrolü"), m_fixBtn);
    next(c);
    m_adaptBtn = editButton(QString());
    connect(m_adaptBtn, &QPushButton::clicked, this, &RoughDialog::editAdaptFeed);
    field(c, 0, QStringLiteral("İlerlemeyi Uyarla"), m_adaptBtn);
    m_angledBtn = editButton(QString());
    connect(m_angledBtn, &QPushButton::clicked, this, &RoughDialog::editAngled);
    field(c, 1, QStringLiteral("Açılı Kesim"), m_angledBtn);
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 6);
    auto autoOn = [this](QDoubleSpinBox *s) {
        connect(s, &QDoubleSpinBox::valueChanged, this, [this, s] {
            if (s->hasFocus() && m_autoStart->isChecked()) m_autoStart->setChecked(false);
        });
    };
    autoOn(m_startX);
    autoOn(m_startY);
    connect(m_minR, &QDoubleSpinBox::valueChanged, this, [this] {
        if (m_minR->hasFocus() && !m_smooth->isChecked()) m_smooth->setChecked(true);
    });

    // =================== YAKLAŞMA ===================
    Form a = newForm();
    m_appType = combo({QStringLiteral("Otomatik"), QStringLiteral("Helis"), QStringLiteral("Rampa"), QStringLiteral("Dik Dalış")}, p.approach);
    m_appType->setToolTip(QStringLiteral("Malzemeye giriş: otomatik (Forma Gör / Paralel'de rampa, Dalgaformunda helis), helis, rampa veya dik dalış."));
    field(a, 0, QStringLiteral("Yaklaşma Tipi"), m_appType);
    next(a);
    m_preCreate = check(a, 0, QStringLiteral("Ön Delik Çizgileri Oluştur"), p.preDrillCreate);
    m_preCreate->setToolTip(QStringLiteral("Dalış yerleri ön delik olarak çizime (daire) eklenir; takım rampa / helis yerine bu deliklerden dik dalar.\n"
                                           "Delikler G-koda yorum olarak da yazılır; önce bunları delen bir delik işlemi ekleyin."));
    next(a);
    m_preGroup = new QLineEdit(p.preDrillGroup);
    m_preGroup->setToolTip(QStringLiteral("Oluşturulan ön delik çizgilerinin grup adı."));
    field(a, 0, QStringLiteral("Ön Delik Grubu"), m_preGroup);
    next(a);
    m_preLayer = new QComboBox;
    m_preLayer->setEditable(true);
    m_preLayer->addItems({QStringLiteral("0"), QStringLiteral("ON DELIK"), QStringLiteral("DELIK")});
    m_preLayer->setCurrentText(p.preDrillLayer);
    m_preLayer->setToolTip(QStringLiteral("Ön delik çizgilerinin katmanı."));
    field(a, 0, QStringLiteral("Ön Delik Katmanı"), m_preLayer);
    next(a);
    m_maxPlunge = num(p.maxPlunge, 0, 100, 3);
    m_maxPlunge->setToolTip(QStringLiteral("Malzeme bu derinlikten sığsa doğrudan dalınır (rampa / helis gerekmez)."));
    field(a, 0, QStringLiteral("Maksimum Dalma Derinliği"), m_maxPlunge);
    next(a);
    m_center = check(a, 0, QStringLiteral("Takım Merkezi İşler"), p.centerCutting);
    m_center->setToolTip(QStringLiteral("Takım merkezden keser: dik dalışa izin verilir, uyarı verilmez."));
    next(a);
    m_ramp = num(p.rampAngle, 0.5, 45, 2);
    m_ramp->setToolTip(QStringLiteral("Rampa ve helis iniş açısı (derece)."));
    field(a, 0, QStringLiteral("Rampa Açısı"), m_ramp);
    m_minHelix = num(p.minHelixPct, 1, 100, 1);
    m_minHelix->setToolTip(QStringLiteral("Sığmazsa helis bu çapa kadar küçültülür (% takım çapı)."));
    field(a, 1, QStringLiteral("Minimum Helis (%Takım çapı)"), m_minHelix);
    next(a);
    m_maxHelix = num(p.maxHelixPct, 1, 200, 1);
    m_maxHelix->setToolTip(QStringLiteral("Helis çapı (% takım çapı)."));
    field(a, 0, QStringLiteral("Maksimum Helis (%Takım çapı)"), m_maxHelix);
    m_noRound = check(a, 1, QStringLiteral("Yuvarlamayı Önle"), p.noHelixRound);
    m_noRound->setToolTip(QStringLiteral("Helis (dairesel iniş) yerine düz zikzak rampa kullanılır."));
    next(a);
    m_fromSafety = check(a, 0, QStringLiteral("Emniyet Mesafesinden Yaklaş"), p.approachFromSafety);
    m_fromSafety->setToolTip(QStringLiteral("İşaretli: malzemenin pasoya yaklaşma mesafesi üstüne kadar hızlı iner. Değilse emniyetten iner."));
    m_appFeedPct = num(p.approachFeedPct, 1, 1000, 1);
    m_appFeedPct->setToolTip(QStringLiteral("Rampa / helis inişinin ilerlemesi, kesme ilerlemesinin yüzdesi."));
    field(a, 1, QStringLiteral("İlerleme Yüzdesi"), m_appFeedPct);
    next(a);
    m_plungePct = num(p.plungeFeedPct, 1, 1000, 1);
    m_plungePct->setToolTip(QStringLiteral("Dik dalışların ilerlemesi, dalma ilerlemesinin yüzdesi."));
    field(a, 0, QStringLiteral("Dalma İlerlemesi Yüzdesi"), m_plungePct);
    m_rpmPct = num(p.approachRpmPct, 10, 200, 1);
    m_rpmPct->setToolTip(QStringLiteral("Dalış / rampa / helis sırasında devir, işlem devrinin yüzdesi (G-kodda S değişir)."));
    field(a, 1, QStringLiteral("Devir Yüzdesi"), m_rpmPct);
    next(a);
    section(a, QStringLiteral("Bağlantılar"));
    int mode = 2, tip = p.linkTip;
    if (p.linkMethod == 2) mode = 0, tip = 0;
    else if (p.linkMethod == 1) mode = 0, tip = 1;
    else if (p.linkMethod == 3) mode = 1;
    m_linkMode = combo({QStringLiteral("Her Zaman Kalk"), QStringLiteral("Dipte Kal"), QStringLiteral("Otomatik")}, mode);
    m_linkMode->setToolTip(QStringLiteral("Her zaman kalk: her geçişte Tip yüksekliğine kalkar.\nDipte kal: yol temizse uzunluğa bakmadan seviyede geçer.\n"
                                          "Otomatik: kısa ve temiz geçişlerde seviyede kalır, diğerlerinde Tip yüksekliğine kalkar."));
    field(a, 0, QStringLiteral("Bağlantı Metodu"), m_linkMode);
    m_linkTip = combo({QStringLiteral("Emniyet M"), QStringLiteral("Güvenlik M")}, tip);
    m_linkTip->setToolTip(QStringLiteral("Kalkışlarda: emniyet yüksekliği veya malzemenin güvenlik mesafesi kadar üstü."));
    field(a, 1, QStringLiteral("Tip"), m_linkTip);
    next(a);
    m_clear = num(p.approachDist, 0.05, 100, 2);
    m_clear->setToolTip(QStringLiteral("Bağlantılarda malzeme üstünde bırakılan boşluk."));
    field(a, 0, QStringLiteral("Güvenlik Mesafesi"), m_clear);
    m_passApp = num(p.passApproach, -1, 100, 2, QStringLiteral(" "));
    m_passApp->setToolTip(QStringLiteral("Girişte hızlı inişin malzeme üstünde durduğu yükseklik; buradan dalma / rampa başlar. Boş: güvenlik mesafesi."));
    field(a, 1, QStringLiteral("Pasoya Yaklaşma"), m_passApp);
    next(a);
    m_plungeFeed = check(a, 0, QStringLiteral("İlerleme Hızıyla Dal"), p.plungeAtFeed);
    m_plungeFeed->setToolTip(QStringLiteral("İşaretli: emniyetten dalma ilerlemesiyle iner. Değilse pasoya yaklaşma yüksekliğine hızlı iner."));
    m_xyApp = num(p.xyApproach, 0, 100, 2);
    m_xyApp->setToolTip(QStringLiteral("Açık pasolara kesme yönünde bu kadar geriden girilir (yandan yaklaşma)."));
    field(a, 1, QStringLiteral("XY Yaklaşma"), m_xyApp);
    next(a);
    m_partBtn = editButton(QString());
    connect(m_partBtn, &QPushButton::clicked, this, &RoughDialog::editPartial);
    field(a, 0, QStringLiteral("Kısmi İşleme"), m_partBtn);
    next(a);
    m_picApp = addTab(QStringLiteral("Yaklaşma"), a, 6);

    finish(true, QStringLiteral("Çizgi (model tipi Çizgi iken işlenecek kapalı çizimler)"));
    updateTips();
    refresh();
}

QPushButton *RoughDialog::editButton(const QString &tip) {
    auto *b = new QPushButton(QStringLiteral("Düzenle..."));
    b->setToolTip(tip);
    b->setMinimumWidth(120);
    return b;
}

void RoughDialog::updateTips() {
    m_islandBtn->setToolTip(QStringLiteral("Ada ofseti: %1 mm").arg(m_x.islandOffset, 0, 'f', 2));
    m_interBtn->setToolTip(QStringLiteral("Ara dilimleme: %1").arg(m_x.interStep > 0 ? QStringLiteral("%1 mm").arg(m_x.interStep, 0, 'f', 2) : QStringLiteral("paso / 2")));
    m_trochBtn->setToolTip(m_x.trochoidal ? QStringLiteral("Trokoidal açık, adım %%1").arg(m_x.trochStepPct, 0, 'f', 0) : QStringLiteral("Trokoidal kapalı"));
    m_adaptBtn->setToolTip(m_x.adaptFeed ? QStringLiteral("İlerlemeyi uyarla açık: %%1 – %%2").arg(m_x.adaptMinPct, 0, 'f', 0).arg(m_x.adaptMaxPct, 0, 'f', 0)
                                         : QStringLiteral("İlerlemeyi uyarla kapalı"));
    m_fixBtn->setToolTip(m_x.fixtureCheck ? QStringLiteral("Fikstür kontrolü açık: %1 fikstür").arg(m_x.fixtures.size()) : QStringLiteral("Fikstür kontrolü kapalı"));
    m_angledBtn->setToolTip(m_x.angledCut ? QStringLiteral("Açılı kesim açık: %1°").arg(m_x.angledDeg, 0, 'f', 1) : QStringLiteral("Açılı kesim kapalı"));
    m_partBtn->setToolTip(m_x.partial ? QStringLiteral("Kısmi işleme: X %1..%2  Y %3..%4").arg(m_x.partX0).arg(m_x.partX1).arg(m_x.partY0).arg(m_x.partY1)
                                      : QStringLiteral("Kısmi işleme kapalı (tüm alan)"));
    auto mark = [](QPushButton *b, bool on) { b->setText(on ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle...")); };
    mark(m_islandBtn, m_x.islandOffset > 1e-9);
    mark(m_interBtn, m_x.interStep > 1e-9);
    mark(m_trochBtn, m_x.trochoidal);
    mark(m_adaptBtn, m_x.adaptFeed);
    mark(m_fixBtn, m_x.fixtureCheck);
    mark(m_angledBtn, m_x.angledCut);
    mark(m_partBtn, m_x.partial);
}

void RoughDialog::editIsland() {
    SubDialog s(this, QStringLiteral("Ada Ofseti"), QStringLiteral("Cebin içinde kalan adaların (çevresi kesilen model çıkıntıları) çevresinde ek pay bırakılır."));
    auto *v = spin(m_x.islandOffset, 0, 100, 3, QStringLiteral(" mm"));
    s.form->addRow(QStringLiteral("Ada ofseti"), v);
    if (!s.run()) return;
    m_x.islandOffset = v->value();
    updateTips();
}

void RoughDialog::editInterSlice() {
    SubDialog s(this, QStringLiteral("Ara Dilimleme"), QStringLiteral("Ara kaba işaretliyken ana seviyeler arasındaki ara seviye aralığı. 0: paso miktarının yarısı."));
    auto *v = spin(m_x.interStep, 0, 100, 3, QStringLiteral(" mm"));
    s.form->addRow(QStringLiteral("Ara paso"), v);
    if (!s.run()) return;
    m_x.interStep = v->value();
    if (m_x.interStep > 0 && !m_inter->isChecked()) m_inter->setChecked(true);
    updateTips();
}

void RoughDialog::editTrochoidal() {
    SubDialog s(this, QStringLiteral("Trokodial"), QStringLiteral("Tam genişlikte (takım çapı kadar kanal açan) kesimler, takım merkezi döngüler çizerek yapılır. "
                                                                 "Döngü genişliği Kontrol > Talaş Genişliği."));
    auto *on = new QCheckBox(QStringLiteral("Trokoidal kullan"));
    on->setChecked(m_x.trochoidal);
    auto *st = spin(m_x.trochStepPct, 1, 100, 1, QStringLiteral(" %"));
    s.form->addRow(on);
    s.form->addRow(QStringLiteral("İlerleme adımı (% çap)"), st);
    if (!s.run()) return;
    m_x.trochoidal = on->isChecked();
    m_x.trochStepPct = st->value();
    updateTips();
}

void RoughDialog::editAdaptFeed() {
    SubDialog s(this, QStringLiteral("İlerlemeyi Uyarla"), QStringLiteral("İlerleme, takımın kavradığı malzemeye göre ayarlanır: az malzemede hızlanır, "
                                                                         "çok malzemede (köşe, tam genişlik) yavaşlar. Yüzdeler kesme ilerlemesine göre."));
    auto *on = new QCheckBox(QStringLiteral("İlerlemeyi uyarla"));
    on->setChecked(m_x.adaptFeed);
    auto *mn = spin(m_x.adaptMinPct, 1, 100, 0, QStringLiteral(" %"));
    auto *mx = spin(m_x.adaptMaxPct, 100, 500, 0, QStringLiteral(" %"));
    s.form->addRow(on);
    s.form->addRow(QStringLiteral("En düşük"), mn);
    s.form->addRow(QStringLiteral("En yüksek"), mx);
    if (!s.run()) return;
    m_x.adaptFeed = on->isChecked();
    m_x.adaptMinPct = mn->value();
    m_x.adaptMaxPct = mx->value();
    updateTips();
}

void RoughDialog::editAngled() {
    SubDialog s(this, QStringLiteral("Açılı Kesim"), QStringLiteral("Tam genişlikteki kesimler bir üst seviyeden bu açıyla zikzak rampa yapılarak inilir, "
                                                                   "sonra seviyede tamamlanır."));
    auto *on = new QCheckBox(QStringLiteral("Açılı kesim"));
    on->setChecked(m_x.angledCut);
    auto *ang = spin(m_x.angledDeg, 0.5, 45, 1, QStringLiteral(" °"));
    s.form->addRow(on);
    s.form->addRow(QStringLiteral("Açı"), ang);
    if (!s.run()) return;
    m_x.angledCut = on->isChecked();
    m_x.angledDeg = ang->value();
    updateTips();
}

void RoughDialog::editPartial() {
    SubDialog s(this, QStringLiteral("Kısmi İşleme"), QStringLiteral("Yalnız bu XY kutusunun içi işlenir (model koordinatı)."));
    auto *on = new QCheckBox(QStringLiteral("Kısmi işleme"));
    on->setChecked(m_x.partial);
    const Bounds &st = m_ctx.stock;
    const bool fresh = !m_x.partial && std::abs(m_x.partX1 - m_x.partX0) < 1e-6;
    auto *x0 = spin(fresh && st.valid ? st.min.x() : m_x.partX0, -10000, 10000, 3);
    auto *x1 = spin(fresh && st.valid ? st.max.x() : m_x.partX1, -10000, 10000, 3);
    auto *y0 = spin(fresh && st.valid ? st.min.y() : m_x.partY0, -10000, 10000, 3);
    auto *y1 = spin(fresh && st.valid ? st.max.y() : m_x.partY1, -10000, 10000, 3);
    s.form->addRow(on);
    s.form->addRow(QStringLiteral("X en az"), x0);
    s.form->addRow(QStringLiteral("X en çok"), x1);
    s.form->addRow(QStringLiteral("Y en az"), y0);
    s.form->addRow(QStringLiteral("Y en çok"), y1);
    if (!s.run()) return;
    m_x.partial = on->isChecked();
    m_x.partX0 = x0->value();
    m_x.partX1 = x1->value();
    m_x.partY0 = y0->value();
    m_x.partY1 = y1->value();
    updateTips();
}

void RoughDialog::editFixtures() {
    SubDialog s(this, QStringLiteral("Fikstür Kontrolü"), QStringLiteral("Mengene, pabuç gibi bağlama elemanları kutu olarak girilir. Takım bunlardan Pay kadar uzak durur, "
                                                                        "bağlantılar üstlerinden geçer."));
    auto *on = new QCheckBox(QStringLiteral("Fikstür kontrolü"));
    on->setChecked(m_x.fixtureCheck);
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({QStringLiteral("X1"), QStringLiteral("Y1"), QStringLiteral("X2"), QStringLiteral("Y2"), QStringLiteral("Üst Z")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->setMinimumSize(460, 180);
    auto addRow = [table](const OpParams::Fixture &f) {
        const int r = table->rowCount();
        table->insertRow(r);
        const double v[5] = {f.x0, f.y0, f.x1, f.y1, f.top};
        for (int k = 0; k < 5; ++k) table->setItem(r, k, new QTableWidgetItem(QString::number(v[k], 'f', 3)));
    };
    for (const auto &f : m_x.fixtures) addRow(f);
    auto *btns = new QHBoxLayout;
    auto *add = new QPushButton(QStringLiteral("Ekle"));
    auto *del = new QPushButton(QStringLiteral("Sil"));
    btns->addWidget(add);
    btns->addWidget(del);
    btns->addStretch();
    const Bounds st = m_ctx.stock;
    connect(add, &QPushButton::clicked, table, [addRow, st] {
        OpParams::Fixture f;
        if (st.valid) {
            f.x0 = st.min.x() - 30;
            f.x1 = st.min.x() - 5;
            f.y0 = st.min.y();
            f.y1 = st.max.y();
            f.top = st.max.z() - 5;
        }
        addRow(f);
    });
    connect(del, &QPushButton::clicked, table, [table] {
        if (table->currentRow() >= 0) table->removeRow(table->currentRow());
    });
    auto *clear = spin(m_x.fixtureClear, 0, 100, 2, QStringLiteral(" mm"));
    s.form->addRow(on);
    s.form->addRow(table);
    s.form->addRow(btns);
    s.form->addRow(QStringLiteral("Pay"), clear);
    if (!s.run()) return;
    m_x.fixtureCheck = on->isChecked();
    m_x.fixtureClear = clear->value();
    m_x.fixtures.clear();
    for (int r = 0; r < table->rowCount(); ++r) {
        OpParams::Fixture f;
        double v[5] = {0, 0, 0, 0, 0};
        for (int k = 0; k < 5; ++k)
            if (table->item(r, k)) v[k] = table->item(r, k)->text().replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        f.x0 = v[0];
        f.y0 = v[1];
        f.x1 = v[2];
        f.y1 = v[3];
        f.top = v[4];
        m_x.fixtures.push_back(f);
    }
    updateTips();
}

void RoughDialog::refresh() {
    if (!m_picApp) return;  // kurulum sürüyor
    m_picGen->setPixmap(oppic::general(m_strategy->currentIndex(), 230, 165));
    m_picDepth->setPixmap(oppic::depth(m_flats->isChecked() || m_prism->isChecked(), 230, 165));
    m_picCtrl->setPixmap(oppic::control(m_order->currentIndex(), m_regional->isChecked(), 230, 165));
    m_picApp->setPixmap(oppic::approach(m_appType->currentIndex(), 230, 165));
}

Operation RoughDialog::result() const {
    Operation op = EcDialog::result();
    const QString oldName = m_op.typeName();
    if (m_strategy->currentIndex() == 2) op.type = OpType::AdaptiveRough;
    else op.type = m_stockType->currentIndex() == 1 ? OpType::RestRough : OpType::ZLevelRough;
    if (op.type != m_op.type && (op.name.isEmpty() || op.name == oldName || op.name.startsWith(oldName))) {
        op.name = op.name.isEmpty() || op.name == oldName ? op.typeName() : op.typeName() + op.name.mid(oldName.size());
    }
    return op;
}

void RoughDialog::applyParams(OpParams &p) const {
    // Düzenle... pencereleri
    p.islandOffset = m_x.islandOffset;
    p.interStep = m_x.interStep;
    p.trochoidal = m_x.trochoidal;
    p.trochStepPct = m_x.trochStepPct;
    p.adaptFeed = m_x.adaptFeed;
    p.adaptMinPct = m_x.adaptMinPct;
    p.adaptMaxPct = m_x.adaptMaxPct;
    p.fixtureCheck = m_x.fixtureCheck;
    p.fixtures = m_x.fixtures;
    p.fixtureClear = m_x.fixtureClear;
    p.angledCut = m_x.angledCut;
    p.angledDeg = m_x.angledDeg;
    p.partial = m_x.partial;
    p.partX0 = m_x.partX0;
    p.partX1 = m_x.partX1;
    p.partY0 = m_x.partY0;
    p.partY1 = m_x.partY1;
    // Genel
    p.modelType = m_model->checkedId() == 0 ? 1 : 0;
    if (m_strategy->currentIndex() < 2) p.roughStrategy = m_strategy->currentIndex();
    p.cutDir = m_cutDir->currentIndex();
    p.climb = p.cutDir != 1;
    p.allowance = m_ofs->value();
    const bool xy = m_xyOfs->value() > kBlank + 1e-9, z = m_zOfs->value() > kBlank + 1e-9;
    p.useXYZAllowance = xy || z;
    p.xyAllowance = xy ? m_xyOfs->value() : p.allowance;
    p.zAllowance = z ? m_zOfs->value() : p.allowance;
    p.resolution = m_tol->value();
    p.finalStepPct = m_finalStep->value();
    p.comment = m_comment->text();
    p.interRough = m_inter->isChecked();
    p.stepOverPct = m_stepOver->value();
    p.angleDeg = m_angle->value();
    p.stockOffset = m_stockOffset->value();
    p.findUndercut = m_undercut->isChecked();
    if (m_refTool->count() > 0) p.refToolNumber = m_refTool->currentData().toInt();
    p.refAllowance = m_refAllow->value();
    // Derinlik
    p.endRetract = m_end->currentIndex() == 1 ? 2 : m_end->currentIndex() == 2 ? 1 : 0;
    p.useSubprogram = m_sub->isChecked();
    p.detectFlats = m_flats->isChecked();
    p.flatMinWidth = m_flatW->value();
    p.flatsFirst = m_flatsFirst->isChecked();
    p.safeZ = m_safe->value();
    p.topZ = m_top->value();
    p.useStockTop = m_useStockTop->isChecked();
    p.limitBottom = m_bottom->value() > m_bottom->minimum() + 1e-9;
    if (p.limitBottom) p.bottomZ = m_bottom->value();
    p.stepDown = m_step->value();
    p.evenSteps = m_even->isChecked();
    // Kontrol
    p.order = m_order->currentIndex();
    p.zigzagWidth = m_zigzag->value();
    p.prismatic = m_prism->isChecked();
    p.smoothCorners = m_smooth->isChecked();
    p.regional = m_regional->isChecked();
    p.closeOpenPockets = m_closeOpen->isChecked();
    p.minRadius = m_minR->value();
    p.ncOutput = m_ncOut->currentIndex();
    p.boundaryCtrl = m_bctrl->currentIndex();
    p.boundaryOffset = m_bofs->value();
    p.linkHighFeed = m_highFeed->isChecked();
    p.smoothRadius = m_smoothR->value();
    p.linkLift = m_linkLift->value();
    p.cleanupPass = m_cleanup->isChecked();
    p.avoidSlot = m_avoidSlot->isChecked();
    p.autoStart = m_autoStart->isChecked();
    p.slotFeedPct = m_slotFeed->value();
    p.slotWidth2 = m_slotW->value();
    p.slotNoRound = m_slotNoRound->isChecked();
    p.startX = m_startX->value();
    p.startY = m_startY->value();
    // Yaklaşma
    p.approach = m_appType->currentIndex();
    p.preDrillCreate = m_preCreate->isChecked();
    p.preDrillGroup = m_preGroup->text();
    p.preDrillLayer = m_preLayer->currentText();
    p.maxPlunge = m_maxPlunge->value();
    p.centerCutting = m_center->isChecked();
    p.rampAngle = m_ramp->value();
    p.minHelixPct = m_minHelix->value();
    p.maxHelixPct = m_maxHelix->value();
    p.noHelixRound = m_noRound->isChecked();
    p.approachFromSafety = m_fromSafety->isChecked();
    p.approachFeedPct = m_appFeedPct->value();
    p.plungeFeedPct = m_plungePct->value();
    p.approachRpmPct = m_rpmPct->value();
    const int mode = m_linkMode->currentIndex(), tip = m_linkTip->currentIndex();
    p.linkTip = tip;
    p.linkMethod = mode == 0 ? (tip == 0 ? 2 : 1) : mode == 1 ? 3 : 0;
    p.approachDist = m_clear->value();
    p.passApproach = m_passApp->value() <= m_passApp->minimum() + 1e-9 ? -1 : m_passApp->value();
    p.plungeAtFeed = m_plungeFeed->isChecked();
    p.xyApproach = m_xyApp->value();
}

QString RoughDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul>"
            "<li><b>Model tipi</b>: Çizgi = Sınır sayfasındaki kapalı çizimlerin içi; Yüzey = tüm model (veya seçili unsurlar).</li>"
            "<li><b>Strateji</b>: Forma Gör (ofset halkaları), Paralel (açılı tarama), Dalgaformu (sabit kavramalı adaptif).</li>"
            "<li><b>İşleme yönü</b>: aynı yönlü (tırmanma), ters yönlü, karışık (zikzak).</li>"
            "<li><b>Ofset / XY / Z ofset</b>: model payı; XY veya Z girilirse ayrı uygulanır.</li>"
            "<li><b>Kaba işlemeyi seç / Kütük tipi Önceki Takım</b>: önceki takımın bıraktığı malzeme (artık kaba).</li>"
            "<li><b>Tolerans</b>: hesap ızgarası. <b>Son paso % yana kayma</b>: duvarda ayrı son paso.</li>"
            "<li><b>Ara kaba</b>: basamaklarda kalan malzeme ara seviyelerde. <b>Yana kayma %</b>: yan paso. <b>Paralellik açısı</b>: tarama yönü.</li>"
            "<li><b>Ada ofseti</b>: cep içindeki adaların çevresine ek pay.</li>"
            "<li><b>Kütük ofseti</b>: ham parçayı büyütür. <b>Terskesim bul</b>: alttan görünen yüzeyler bildirilir (G-kod yorumu).</li></ul>");
    case 1:
        return QStringLiteral(
            "<b>Derinlik</b><ul>"
            "<li><b>İşlem sonunda</b>: emniyet yüksekliği, güvenlik mesafesi (malzeme üstü) veya yerinde kal.</li>"
            "<li><b>Altprogram kullan</b>: aynı tekrar eden seviyeler bir kez yerel altprogram olarak yazılır, M98 H ile çağrılır.</li>"
            "<li><b>Düzlemsel alan algıla</b>: düz tabanlara ek seviye. <b>Minimum genişlik</b>: en küçük düz alan. "
            "<b>Ek kesimleri öncele</b>: ek seviyeler sıraya katılır (değilse sonda).</li>"
            "<li><b>Emniyet mesafesi</b>: hızlı hareket yüksekliği. <b>Başlangıç derinliği / Kütük seviyesini kullan</b>: ilk seviyenin üstü.</li>"
            "<li><b>Kesme derinliği</b>: en alt seviye (en küçük değer: model tabanı). <b>Paso miktarı</b>: seviye aralığı. "
            "<b>Pasoları eşit dağıt</b>.</li>"
            "<li><b>Ara dilimleme</b>: ara kaba seviye aralığı.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul>"
            "<li><b>Sırala</b>: en yakına veya sıralı. <b>Zigzag genişliği</b>: Forma Gör'de bundan dar bölgeler zikzakla.</li>"
            "<li><b>Prizmatik geometri</b>: her düz taban tam seviye, aralar eşit pasolar.</li>"
            "<li><b>Köşeleri yumuşat / Minimum yarıçap</b>, <b>Bölgesel işle</b>, <b>Açık cepleri kapa</b>.</li>"
            "<li><b>NC çıktı tipi</b>: post ayarı, yalnız G1 veya G2/G3 yay.</li>"
            "<li><b>Sınır kontrolü</b>: takım sınırda / içinde / dışında, ofset.</li>"
            "<li><b>Dalgaformu</b>: geçişte yüksek ilerleme (%300), geçiş yüksekliği, temizleme pasosu, radyus yumuşat, başlangıç noktası.</li>"
            "<li><b>Talaş önle</b>: tam genişlikte kesimler trokoidal; <b>talaş ilerlemesi</b>: tam genişlikte F yüzdesi; "
            "<b>talaş genişliği</b>: döngü genişliği; <b>yuvarlamasını önle</b>: köşeli döngü.</li>"
            "<li><b>Tam genişlikte kesim</b>: trokoidal, ilerlemeyi uyarla (kavramaya göre F), fikstür kontrolü, açılı kesim (rampa).</li></ul>");
    default:
        return QStringLiteral(
            "<b>Yaklaşma</b><ul>"
            "<li><b>Yaklaşma tipi</b>: otomatik, helis, rampa, dik dalış. <b>Maksimum dalma derinliği</b>: bundan sığsa doğrudan dalar.</li>"
            "<li><b>Ön delik çizgileri oluştur</b>: dalış yerleri çizime daire olarak eklenir (grup / katman), takım bu deliklerden dalar.</li>"
            "<li><b>Takım merkezi işler</b>, <b>rampa açısı</b>, <b>helis çapı</b> (en az / en çok), <b>yuvarlamayı önle</b> (helis yerine düz rampa).</li>"
            "<li><b>İlerleme / dalma ilerlemesi / devir yüzdesi</b>: girişte F ve S değişir.</li>"
            "<li><b>Bağlantı metodu</b>: her zaman kalk, dipte kal, otomatik; <b>Tip</b>: emniyet veya güvenlik mesafesi.</li>"
            "<li><b>Güvenlik mesafesi</b>, <b>pasoya yaklaşma</b> (hızlı inişin durduğu yükseklik), <b>XY yaklaşma</b> (yandan giriş), "
            "<b>ilerleme hızıyla dal</b>.</li>"
            "<li><b>Kısmi işleme</b>: yalnız seçilen XY kutusu.</li></ul>");
    }
}
