#include "DrillDialog.h"
#include "TopDepth.h"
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

DrillDialog::DrillDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : EcDialog(op, ctx, material, maxRpm, parent), m_x(op.p) {
    setWindowTitle(QStringLiteral("Delik"));
    const OpParams &p = op.p;
    int strat = p.holeStrategy;
    if (strat < 0) strat = op.type == OpType::GunDrill ? 5 : p.cycle == DrillCycle::Peck ? 1 : 0;
    auto onOff = [this](bool on) { return combo({QStringLiteral("Kapalı"), QStringLiteral("Açık")}, on ? 1 : 0); };
    auto dirCombo = [this](int d) { return combo({QStringLiteral("Dur"), QStringLiteral("Saat Yönü"), QStringLiteral("Saat Yönü Tersi")}, std::clamp(d, 0, 2)); };

    // =================== GENEL ===================
    Form g = newForm();
    m_model = radios(g, 0, QStringLiteral("Model Tipi"), {QStringLiteral("Çizgi"), QStringLiteral("Unsur")}, p.modelType == 0 ? 1 : 0);
    m_model->button(0)->setToolTip(QStringLiteral("Çizgi: Sınır sayfasında seçili daireler (ve yaylar)."));
    m_model->button(1)->setToolTip(QStringLiteral("Unsur: modeldeki delik unsurları; derinlikler unsurdan alınır."));
    next(g);
    next(g);
    m_strategy = radios(g, 0, QStringLiteral("Strateji"),
                        {QStringLiteral("Del"), QStringLiteral("Talaşkır"), QStringLiteral("Rayba"), QStringLiteral("Bara"), QStringLiteral("Helisel"), QStringLiteral("Derin Delik")},
                        strat, 6);
    m_strategy->button(0)->setToolTip(QStringLiteral("G81 (bekleme varsa G82). Gagalama verilirse talaş kırma G73."));
    m_strategy->button(1)->setToolTip(QStringLiteral("Gagalama ile tam geri çekilme G83."));
    m_strategy->button(2)->setToolTip(QStringLiteral("Rayba: ilerlemeyle in, ilerlemeyle çık G85 (bekleme varsa G89)."));
    m_strategy->button(3)->setToolTip(QStringLiteral("Bara: dipte iş mili durur, hızlı çıkış G86."));
    m_strategy->button(4)->setToolTip(QStringLiteral("Freze ile helisel delik (Helisel sekmesi)."));
    m_strategy->button(5)->setToolTip(QStringLiteral("Namlu matkabı sırası (Derin Delik sekmesi): yaklaşma, ilk derinlik, delme, başlangıca dön."));
    for (int k = 0; k < 6; ++k) next(g);
    m_comment = new QLineEdit(p.comment);
    m_comment->setToolTip(QStringLiteral("G-koda yorum satırı olarak yazılır."));
    field(g, 0, QStringLiteral("Açıklama"), m_comment);
    m_dwell = num(p.dwell, 0, 100, 2, QStringLiteral(" "));
    m_dwell->setToolTip(QStringLiteral("Dipte bekleme (sn): G82 / G89 / P."));
    field(g, 1, QStringLiteral("Bekleme Süresi"), m_dwell);
    next(g);
    m_holeDia = num(p.holeDia, 0, 1000, 3, QStringLiteral("Çizimden"));
    m_holeDia->setToolTip(QStringLiteral("Helisel delik çapı. Boş: çizimdeki / unsurdaki daire çapı."));
    field(g, 0, QStringLiteral("Delik Çapı"), m_holeDia);
    next(g);
    section(g, QStringLiteral("Kılavuz Seçenekleri"));
    m_tapType = combo({QStringLiteral("Serbest"), QStringLiteral("Rijit")}, p.tapRigid == 0 ? 0 : 1);
    m_tapType->setToolTip(QStringLiteral("Serbest: yüzer pens (,R1 yok). Rijit: senkron kılavuz (,R1)."));
    field(g, 0, QStringLiteral("Çevrim Tipi"), m_tapType);
    m_tapDir = combo({QStringLiteral("Sağ El"), QStringLiteral("Sol El")}, p.tapLeft ? 1 : 0);
    m_tapDir->setToolTip(QStringLiteral("Sağ el G84, sol el G74."));
    field(g, 1, QStringLiteral("Çevrim Yönü"), m_tapDir);
    next(g);
    m_tapPct = num(p.tapFeedPct, 1, 200, 1);
    m_tapPct->setToolTip(QStringLiteral("Kılavuz F = devir × adım × yüzde. Yüzer pensle %95–98 kullanılabilir."));
    field(g, 0, QStringLiteral("İlerleme Yüzdesi"), m_tapPct);
    next(g);
    section(g, QStringLiteral("Post Seçenekleri"));
    feedSection(g);
    m_picGen = addTab(QStringLiteral("Genel"), g, 8);
    connect(m_strategy, &QButtonGroup::idClicked, this, &DrillDialog::refresh);

    // =================== DERİNLİK ===================
    Form d = newForm();
    m_rRef = radios(d, 0, QStringLiteral("Emniyet Mesafesi"), {QStringLiteral("Unsur"), QStringLiteral("Model"), QStringLiteral("Mevcut Kütüğü Kullan")}, std::clamp(p.rRef, 0, 2), 3);
    m_rRef->button(0)->setToolTip(QStringLiteral("R düzlemi delik ağzından Geri Çekilme kadar yukarıda."));
    m_rRef->button(1)->setToolTip(QStringLiteral("R düzlemi model üstünden Geri Çekilme kadar yukarıda."));
    m_rRef->button(2)->setToolTip(QStringLiteral("R düzlemi ham parça üstünden Geri Çekilme kadar yukarıda."));
    for (int k = 0; k < 3; ++k) next(d);
    m_depthMode = radios(d, 0, QStringLiteral("Derinlik"), {QStringLiteral("Tam"), QStringLiteral("Şapka"), QStringLiteral("Diş")}, std::clamp(p.depthMode, 0, 2), 3);
    m_depthMode->button(1)->setToolTip(QStringLiteral("Şapka: uçlu takım havşa çapına kadar iner (Seçenekler)."));
    m_depthMode->button(2)->setToolTip(QStringLiteral("Diş: delik ağzından diş boyu kadar (Seçenekler)."));
    for (int k = 0; k < 3; ++k) next(d);
    m_depthType = radios(d, 0, QStringLiteral("Derinlik Tipi"), {QStringLiteral("Uç Nokta"), QStringLiteral("Tam Çap")}, std::clamp(p.depthType, 0, 1), 2);
    m_depthType->button(1)->setToolTip(QStringLiteral("Tam çap: derinlik tam çaplı kısma göre (matkap uç boyu kadar daha derin)."));
    next(d);
    next(d);
    m_optBtn = new QPushButton(QStringLiteral("Düzenle..."));
    connect(m_optBtn, &QPushButton::clicked, this, &DrillDialog::editDepthOptions);
    field(d, 0, QStringLiteral("Seçenekler"), m_optBtn);
    next(d);
    m_safe = num(p.safeZ, 0.5, 500, 2);
    m_safe->setToolTip(QStringLiteral("Başlangıç seviyesi (G98): ham parça üstünden yukarı."));
    field(d, 0, QStringLiteral("Emniyet Mesafesi"), m_safe);
    next(d);
    m_retract = num(p.approachDist, 0.1, 100, 2);
    m_retract->setToolTip(QStringLiteral("R düzlemi: seçilen referansın bu kadar üstü."));
    field(d, 0, QStringLiteral("Geri Çekilme"), m_retract);
    next(d);
    m_top = num(topdepth::toUi(p, ctx), -2000, 2000, 3);
    m_top->setToolTip(QStringLiteral("Delik ağzı (Model tipi Unsur iken unsurdan). ") + QString::fromUtf8(topdepth::tip()));
    field(d, 0, QStringLiteral("Başlangıç Derinliği"), m_top);
    next(d);
    m_bottom = num(topdepth::depthToUi(p, ctx, false), 0, 2000, 3);
    m_bottom->setToolTip(QStringLiteral("Başlangıç derinliğinden aşağı mm (ör. 5 = 5 mm derin)."));
    field(d, 0, QStringLiteral("Kesme Derinliği"), m_bottom);
    next(d);
    m_peck = num(p.peck, 0, 100, 3, QStringLiteral(" "));
    m_peck->setToolTip(QStringLiteral("Gaga boyu (Q). Del stratejisinde verilirse G73."));
    field(d, 0, QStringLiteral("Gagalama"), m_peck);
    m_reduce = num(p.peckReduce, 0, 50, 3, QStringLiteral(" "));
    m_reduce->setToolTip(QStringLiteral("Her gagada gaga boyu bu kadar azalır (en az %25). Verilirse gagalar açık G0/G1 yazılır."));
    field(d, 1, QStringLiteral("Azalma"), m_reduce);
    next(d);
    m_peckClear = num(p.peckClear, 0, 50, 3, QStringLiteral(" "));
    m_peckClear->setToolTip(QStringLiteral("Gaga dönüşünde bir önceki dibin bu kadar üstüne hızlı inilir. Verilirse gagalar açık G0/G1 yazılır."));
    field(d, 0, QStringLiteral("Gagalama Güvenlik Mesafesi"), m_peckClear);
    next(d);
    m_entryD = num(p.entryDepth, 0, 500, 3, QStringLiteral(" "));
    m_entryD->setToolTip(QStringLiteral("Delik ağzından bu kadar derinliğe kadar düşük ilerleme (eğri / eğik yüzeye giriş, puntasız delme).\n"
                                        "Verilirse delik açık G0/G1 ile yazılır."));
    field(d, 0, QStringLiteral("Giriş Derinliği"), m_entryD);
    m_entryF = num(p.entryFeedPct, 1, 1000, 0, QStringLiteral(" %"));
    field(d, 1, QStringLiteral("Giriş İlerlemesi"), m_entryF);
    next(d);
    m_breakD = num(p.breakDepth, 0, 500, 3, QStringLiteral(" "));
    m_breakD->setToolTip(QStringLiteral("Dipten önceki bu kadar mm düşük ilerlemeyle (boydan boya delikte delip çıkarken çapak ve kırılma azalır)."));
    field(d, 0, QStringLiteral("Delip Çıkış Mesafesi"), m_breakD);
    m_breakF = num(p.breakFeedPct, 1, 1000, 0, QStringLiteral(" %"));
    field(d, 1, QStringLiteral("Çıkış İlerlemesi"), m_breakF);
    next(d);
    m_voidA = num(p.voidFrom, 0, 500, 3, QStringLiteral(" "));
    m_voidA->setToolTip(QStringLiteral("Boşluk geçişi (çapraz delik, kanal): delik ağzından derinlik aralığı. Bu aralıkta ilerleme değişir."));
    field(d, 0, QStringLiteral("Boşluk Başlangıcı"), m_voidA);
    m_voidB = num(p.voidTo, 0, 500, 3, QStringLiteral(" "));
    field(d, 1, QStringLiteral("Boşluk Bitişi"), m_voidB);
    next(d);
    m_voidF = num(p.voidFeedPct, 1, 1000, 0, QStringLiteral(" %"));
    m_voidF->setToolTip(QStringLiteral("Boşluktan geçerken ilerleme yüzdesi (çıkış ve yeniden giriş kenarında matkap sapmasın diye düşük)."));
    field(d, 0, QStringLiteral("Boşluk İlerlemesi"), m_voidF);
    next(d);
    m_picDepth = addTab(QStringLiteral("Derinlik"), d, 8);

    // =================== KONTROL ===================
    Form c = newForm();
    int ord = p.holeOrder >= 0 ? p.holeOrder : (p.order == 0 ? 2 : 0);
    m_order = combo({QStringLiteral("Yok"), QStringLiteral("Başa Dön"), QStringLiteral("En Yakına"), QStringLiteral("X Çift Yön"), QStringLiteral("X Tek Yön"),
                     QStringLiteral("Y Çift Yön"), QStringLiteral("Y Tek Yön"), QStringLiteral("Ters")},
                    std::clamp(ord, 0, 7));
    m_order->setToolTip(QStringLiteral("Yok: seçim sırası. Başa dön: seçim sırası, sonunda ilk deliğin üstüne döner. En yakına.\n"
                                       "X / Y çift yön: satırlar zikzak; tek yön: her satır aynı taraftan. Ters: seçim sırasının tersi."));
    field(c, 0, QStringLiteral("Sırala"), m_order);
    next(c);
    m_zigzag = num(p.holeZigzag, 0, 1000, 3, QStringLiteral(" "));
    m_zigzag->setToolTip(QStringLiteral("X / Y sıralamada bu genişlikteki bant aynı satır sayılır. Boş: takım çapının yarısı."));
    field(c, 0, QStringLiteral("Zigzag Genişliği"), m_zigzag);
    next(c);
    m_startPos = combo({QStringLiteral("Sol Alt"), QStringLiteral("Sağ Alt"), QStringLiteral("Sol Üst"), QStringLiteral("Sağ Üst")}, std::clamp(p.holeStartPos, 0, 3));
    m_startPos->setToolTip(QStringLiteral("Sıralamanın başladığı köşe."));
    field(c, 0, QStringLiteral("Başlangıç Pozisyonu"), m_startPos);
    next(c);
    m_curPlane = check(c, 0, QStringLiteral("Mevcut Düzlemi Kullan"), p.useCurrentPlane || p.endRetract == 1);
    m_curPlane->setToolTip(QStringLiteral("Delikler arası R düzleminde geçilir (G99). Değilse başlangıç seviyesine (G98)."));
    next(c);
    m_alt = check(c, 0, QStringLiteral("Alternatif Çözüm"), p.altSolution);
    m_alt->setToolTip(QStringLiteral("Diğer köşelerden başlayan sıralar da denenir, en kısa yol seçilir."));
    next(c);
    m_sub = check(c, 0, QStringLiteral("Altprogram"), p.holeSub);
    m_sub->setToolTip(QStringLiteral("İlk delikten sonraki konumlar yerel altprogramda (M98 H ... M99)."));
    next(c);
    m_noCycle = check(c, 0, QStringLiteral("Çevrimsiz"), p.noCycle);
    m_noCycle->setToolTip(QStringLiteral("G8x çevrimi yerine açık G0 / G1 hareketleri (kılavuz hariç)."));
    next(c);
    m_picCtrl = addTab(QStringLiteral("Kontrol"), c, 6);
    connect(m_order, &QComboBox::currentIndexChanged, this, &DrillDialog::refresh);

    // =================== FİLTRE ===================
    Form f = newForm();
    m_fTool = check(f, 0, QStringLiteral("Takım Çapı"), p.filterToolDia);
    m_fTool->setToolTip(QStringLiteral("Yalnız takım çapındaki (tolerans içinde) delikler."));
    next(f);
    m_fArc = check(f, 0, QStringLiteral("Tamamlanmamış Yay"), p.filterArcs);
    m_fArc->setToolTip(QStringLiteral("Tam daire olmayan, çembere oturan açık yaylar da delik sayılır."));
    next(f);
    m_fMin = num(p.filterMinDia, 0, 1000, 3, QStringLiteral(" "));
    field(f, 0, QStringLiteral("Minimum Çap"), m_fMin);
    next(f);
    m_fMax = num(p.filterMaxDia, 0, 1000, 3, QStringLiteral(" "));
    field(f, 0, QStringLiteral("Maksimum Çap"), m_fMax);
    next(f);
    m_fTol = num(p.filterTol, 0.0001, 10, 4);
    field(f, 0, QStringLiteral("Tolerans"), m_fTol);
    next(f);
    m_fVert = check(f, 0, QStringLiteral("Dikey"), p.filterVertical);
    m_fVert->setToolTip(QStringLiteral("Yalnız dik (Z eksenli) delikler. 3 eksende tüm delik unsurları diktir."));
    next(f);
    m_picFilt = addTab(QStringLiteral("Filtre"), f, 6);

    // =================== HELİSEL ===================
    Form h = newForm();
    m_hFloor = check(h, 0, QStringLiteral("Tabanı İşle"), p.helixFloor);
    m_hFloor->setToolTip(QStringLiteral("Dipte içe doğru halkalarla taban temizlenir."));
    next(h);
    m_toolNo = new QSpinBox;
    m_toolNo->setRange(0, 999);
    m_toolNo->setValue(p.toolNumber);
    m_toolNo->setToolTip(QStringLiteral("Takım sayfasıyla eşli."));
    field(h, 0, QStringLiteral("Takım No"), m_toolNo);
    next(h);
    m_hAng = num(p.helixChamferAngle, 10, 170, 1);
    m_hAng->setToolTip(QStringLiteral("Pahın dahil (tepe) açısı. 90: 45° pah."));
    field(h, 0, QStringLiteral("Pah Açısı Dahil"), m_hAng);
    next(h);
    m_hDia = num(p.helixChamferDia, 0, 1000, 3, QStringLiteral(" "));
    m_hDia->setToolTip(QStringLiteral("Delik ağzındaki pah çapı. Boş: pah yok."));
    field(h, 0, QStringLiteral("Pah Çapı"), m_hDia);
    next(h);
    m_hAppAng = num(p.helixApproachAngle, 0, 60, 1, QStringLiteral(" "));
    m_hAppAng->setToolTip(QStringLiteral("Duvara yaklaşırken bu açıyla inilir. Boş: seviyede yaklaşma."));
    field(h, 0, QStringLiteral("Yaklaşma Açısı"), m_hAppAng);
    next(h);
    m_hAppW = num(p.helixApproachWidth, 0, 500, 3, QStringLiteral(" "));
    m_hAppW->setToolTip(QStringLiteral("Duvardan bu kadar içeriden yayla girilir. Boş: merkezden düz."));
    field(h, 0, QStringLiteral("Yaklaşma Genişliği"), m_hAppW);
    next(h);
    m_hCPitch = num(p.helixChamferPitch, 0, 50, 3, QStringLiteral(" "));
    m_hCPitch->setToolTip(QStringLiteral("Pah helisinin tur başına inişi. Boş: delik hatvesi."));
    field(h, 0, QStringLiteral("Pah Hatvesi"), m_hCPitch);
    m_hXY = num(p.helixXYOffset, -50, 50, 3);
    m_hXY->setToolTip(QStringLiteral("Duvarda bırakılan pay."));
    field(h, 1, QStringLiteral("XY Ofset"), m_hXY);
    next(h);
    m_hPitch = num(p.helixPitch, 0, 50, 3, QStringLiteral(" "));
    m_hPitch->setToolTip(QStringLiteral("Helisin tur başına inişi. Boş: takım çapının %10'u."));
    field(h, 0, QStringLiteral("Delik Hatvesi"), m_hPitch);
    m_hDir = combo({QStringLiteral("Saat Yönü"), QStringLiteral("Saat Yönü Tersi")}, p.helixCW ? 0 : 1);
    m_hDir->setToolTip(QStringLiteral("Saat yönü (G2) delikte ters yönlü frezeleme; saat yönü tersi (G3) tırmanma."));
    field(h, 1, QStringLiteral("Yön"), m_hDir);
    next(h);
    m_hRet = combo({QStringLiteral("Boşta"), QStringLiteral("Duvarda")}, std::clamp(p.helixRetract, 0, 1));
    m_hRet->setToolTip(QStringLiteral("Boşta: merkeze gelip çıkar (duvarda iz kalmaz). Duvarda: bulunduğu yerden hızlı çıkar."));
    field(h, 0, QStringLiteral("Geri Çekilme"), m_hRet);
    m_hComp = combo({QStringLiteral("Yok"), QStringLiteral("Sol (G41)"), QStringLiteral("Sağ (G42)")}, std::clamp(p.radiusComp, 0, 2));
    field(h, 1, QStringLiteral("Radyus Telafisi"), m_hComp);
    next(h);
    m_picHel = addTab(QStringLiteral("Helisel"), h, 6);

    // =================== DERİN DELİK ===================
    Form gd = newForm();
    section(gd, QStringLiteral("Yaklaşma"));
    m_gAppDir = dirCombo(p.gunAppDir);
    field(gd, 0, QStringLiteral("Yön"), m_gAppDir);
    next(gd);
    m_gAppFeed = num(p.gunAppFeed, 1, 20000, 0);
    field(gd, 0, QStringLiteral("İlerleme"), m_gAppFeed);
    next(gd);
    m_gAppRpm = num(p.gunAppRpm, 0, 30000, 0);
    field(gd, 0, QStringLiteral("Devir"), m_gAppRpm);
    next(gd);
    m_gAppIn = onOff(p.gunAppInCool);
    field(gd, 0, QStringLiteral("İçten Soğutma"), m_gAppIn);
    next(gd);
    m_gAppCool = onOff(p.gunAppCool);
    field(gd, 0, QStringLiteral("Soğutma"), m_gAppCool);
    next(gd);
    section(gd, QStringLiteral("İlk Derinlik"));
    m_gToolDia = check(gd, 0, QStringLiteral("Takım Çapı"), p.gunFirstToolDia);
    m_gToolDia->setToolTip(QStringLiteral("İlk derinlik = takım çapı (Giriş Derinliği yerine)."));
    m_gFirstDepth = num(p.gunFirstDepth, 0, 1000, 3, QStringLiteral(" "));
    field(gd, 1, QStringLiteral("Giriş Derinliği"), m_gFirstDepth);
    next(gd);
    m_gFirstFeed = num(p.gunFirstFeed, 1, 20000, 0);
    field(gd, 0, QStringLiteral("İlerleme"), m_gFirstFeed);
    m_gFirstRpm = num(p.gunFirstRpm, 0, 30000, 0);
    field(gd, 1, QStringLiteral("Devir"), m_gFirstRpm);
    next(gd);
    m_gFirstCool = onOff(p.gunFirstCool);
    field(gd, 0, QStringLiteral("Soğutma"), m_gFirstCool);
    m_gFirstIn = onOff(p.gunFirstInCool);
    field(gd, 1, QStringLiteral("İçten Soğutma"), m_gFirstIn);
    next(gd);
    section(gd, QStringLiteral("Başlangıca Dön"));
    m_gRetDir = dirCombo(p.gunRetDir);
    field(gd, 0, QStringLiteral("Yön"), m_gRetDir);
    m_gRetFeed = num(p.gunRetFeed, 1, 20000, 0);
    field(gd, 1, QStringLiteral("İlerleme"), m_gRetFeed);
    next(gd);
    m_gRetRpm = num(p.gunRetRpm, 0, 30000, 0);
    field(gd, 0, QStringLiteral("Devir"), m_gRetRpm);
    m_gRetIn = onOff(p.gunRetInCool);
    field(gd, 1, QStringLiteral("İçten Soğutma"), m_gRetIn);
    next(gd);
    m_gRetCool = onOff(p.gunRetCool);
    field(gd, 0, QStringLiteral("Soğutma"), m_gRetCool);
    next(gd);
    m_picGun = addTab(QStringLiteral("Derin Delik"), gd, 1);
    m_picGun->hide();  // EdgeCAM'de bu sekmede resim yok

    finish(true, QStringLiteral("Delikler (model tipi Çizgi iken çizimdeki daireler)"));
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
    refresh();
}

void DrillDialog::editDepthOptions() {
    ecsub::SubDialog s(this, QStringLiteral("Derinlik Seçenekleri"), QStringLiteral("Şapka: uçlu takımın (matkap / pah / punta) havşa çapına ineceği derinlik hesaplanır. "
                                                                                  "Diş: delik ağzından diş boyu kadar delinir."));
    auto *cs = ecsub::spin(m_x.csDia, 0, 1000, 3, QStringLiteral(" mm"));
    auto *tl = ecsub::spin(m_x.threadLen, 0, 1000, 3, QStringLiteral(" mm"));
    s.form->addRow(QStringLiteral("Şapka çapı"), cs);
    s.form->addRow(QStringLiteral("Diş boyu"), tl);
    if (!s.run()) return;
    m_x.csDia = cs->value();
    m_x.threadLen = tl->value();
    m_optBtn->setText(m_x.csDia > 1e-9 || m_x.threadLen > 1e-9 ? QStringLiteral("Düzenle... ✓") : QStringLiteral("Düzenle..."));
    m_optBtn->setToolTip(QStringLiteral("Şapka çapı %1 mm, diş boyu %2 mm").arg(m_x.csDia).arg(m_x.threadLen));
}

void DrillDialog::refresh() {
    if (!m_picGun) return;  // kurulum sürüyor
    const int st = m_strategy->checkedId();
    m_picGen->setPixmap(oppic::drill(st, 230, 165));
    m_picDepth->setPixmap(oppic::drill(st == 4 ? 0 : st, 230, 165));
    m_picCtrl->setPixmap(oppic::control(m_order->currentIndex() == 2 ? 0 : 1, false, 230, 165));
    m_picFilt->setPixmap(oppic::drill(0, 230, 165));
    m_picHel->setPixmap(oppic::drill(4, 230, 165));
}

Operation DrillDialog::result() const {
    Operation op = EcDialog::result();
    const QString oldName = m_op.typeName();
    op.type = m_strategy->checkedId() == 5 ? OpType::GunDrill : OpType::Drilling;
    if (op.type != m_op.type && (op.name.isEmpty() || op.name == oldName || op.name.startsWith(oldName)))
        op.name = op.name.isEmpty() || op.name == oldName ? op.typeName() : op.typeName() + op.name.mid(oldName.size());
    return op;
}

void DrillDialog::applyParams(OpParams &p) const {
    p.csDia = m_x.csDia;
    p.threadLen = m_x.threadLen;
    // Genel
    p.modelType = m_model->checkedId() == 0 ? 1 : 0;
    p.zFromFeatures = p.modelType == 0;
    p.holeStrategy = m_strategy->checkedId();
    p.cycle = p.holeStrategy == 1 ? DrillCycle::Peck : DrillCycle::Spot;
    p.comment = m_comment->text();
    p.dwell = m_dwell->value();
    p.holeDia = m_holeDia->value();
    p.tapRigid = m_tapType->currentIndex();
    p.tapLeft = m_tapDir->currentIndex() == 1;
    p.tapFeedPct = m_tapPct->value();
    // Derinlik
    p.rRef = m_rRef->checkedId();
    p.depthMode = m_depthMode->checkedId();
    p.depthType = m_depthType->checkedId();
    p.safeZ = m_safe->value();
    p.approachDist = m_retract->value();
    topdepth::fromUi(p, topdepth::ref(m_ctx), m_top->value());
    topdepth::depthFromUi(p, m_bottom->value(), false);
    p.peck = m_peck->value();
    p.peckReduce = m_reduce->value();
    p.entryDepth = m_entryD->value();
    p.entryFeedPct = m_entryF->value();
    p.breakDepth = m_breakD->value();
    p.breakFeedPct = m_breakF->value();
    p.voidFrom = m_voidA->value();
    p.voidTo = m_voidB->value();
    p.voidFeedPct = m_voidF->value();
    p.peckClear = m_peckClear->value();
    // Kontrol
    p.holeOrder = m_order->currentIndex();
    p.order = p.holeOrder == 2 ? 0 : 1;
    p.holeZigzag = m_zigzag->value();
    p.holeStartPos = m_startPos->currentIndex();
    p.useCurrentPlane = m_curPlane->isChecked();
    p.endRetract = p.useCurrentPlane ? 1 : 0;
    p.altSolution = m_alt->isChecked();
    p.holeSub = m_sub->isChecked();
    p.noCycle = m_noCycle->isChecked();
    // Filtre
    p.filterToolDia = m_fTool->isChecked();
    p.filterArcs = m_fArc->isChecked();
    p.filterMinDia = m_fMin->value();
    p.filterMaxDia = m_fMax->value();
    p.filterTol = m_fTol->value();
    p.filterVertical = m_fVert->isChecked();
    // Helisel
    p.helixFloor = m_hFloor->isChecked();
    p.helixChamferAngle = m_hAng->value();
    p.helixChamferDia = m_hDia->value();
    p.helixApproachAngle = m_hAppAng->value();
    p.helixApproachWidth = m_hAppW->value();
    p.helixChamferPitch = m_hCPitch->value();
    p.helixPitch = m_hPitch->value();
    p.helixRetract = m_hRet->currentIndex();
    p.helixXYOffset = m_hXY->value();
    p.helixCW = m_hDir->currentIndex() == 0;
    p.radiusComp = m_hComp->currentIndex();
    // Derin delik
    p.gunAppDir = m_gAppDir->currentIndex();
    p.gunAppFeed = m_gAppFeed->value();
    p.gunAppRpm = m_gAppRpm->value();
    p.gunAppInCool = m_gAppIn->currentIndex() == 1;
    p.gunAppCool = m_gAppCool->currentIndex() == 1;
    p.gunFirstToolDia = m_gToolDia->isChecked();
    p.gunFirstDepth = m_gFirstDepth->value();
    p.gunFirstFeed = m_gFirstFeed->value();
    p.gunFirstRpm = m_gFirstRpm->value();
    p.gunFirstCool = m_gFirstCool->currentIndex() == 1;
    p.gunFirstInCool = m_gFirstIn->currentIndex() == 1;
    p.gunRetDir = m_gRetDir->currentIndex();
    p.gunRetFeed = m_gRetFeed->value();
    p.gunRetRpm = m_gRetRpm->value();
    p.gunRetCool = m_gRetCool->currentIndex() == 1;
    p.gunRetInCool = m_gRetIn->currentIndex() == 1;
}

QString DrillDialog::helpText(int tab) const {
    switch (tab) {
    case 0:
        return QStringLiteral(
            "<b>Genel</b><ul>"
            "<li><b>Model tipi</b>: Çizgi (seçili daireler) / Unsur (modeldeki delikler, derinlik unsurdan).</li>"
            "<li><b>Strateji</b>: Del G81/G82 (gagalama varsa G73), Talaşkır G83, Rayba G85/G89, Bara G86, Helisel frezeleme, Derin delik.</li>"
            "<li>Kılavuz takımında G84 (sol el G74); <b>Çevrim tipi</b> rijit = ,R1; <b>İlerleme yüzdesi</b> F = S × adım × %.</li>"
            "<li><b>Bekleme süresi</b>: dipte P. <b>Delik çapı</b>: helisel için.</li></ul>");
    case 1:
        return QStringLiteral(
            "<b>Derinlik</b><ul>"
            "<li><b>Emniyet mesafesi referansı</b>: R düzlemi unsur / model / kütük üstünden Geri Çekilme kadar.</li>"
            "<li><b>Derinlik</b>: tam, şapka (havşa çapına), diş (diş boyu). <b>Derinlik tipi</b>: uç nokta / tam çap.</li>"
            "<li><b>Gagalama</b> Q; <b>Gagalama güvenlik mesafesi</b> ve <b>Azalma</b> verilirse gagalar açık hareketle yazılır.</li>"
            "<li><b>Giriş / Delip çıkış / Boşluk</b>: bu bölgelerde ilerleme yüzdesi değişir; delik açık G0/G1 ile yazılır.</li></ul>");
    case 2:
        return QStringLiteral(
            "<b>Kontrol</b><ul>"
            "<li><b>Sırala</b>: yok, başa dön, en yakına, X / Y çift ve tek yön (bant = zigzag genişliği), ters.</li>"
            "<li><b>Başlangıç pozisyonu</b>: köşe. <b>Mevcut düzlemi kullan</b>: G99. <b>Alternatif çözüm</b>: en kısa sıra.</li>"
            "<li><b>Altprogram</b>: konumlar M98 H. <b>Çevrimsiz</b>: açık G0 / G1.</li></ul>");
    case 3:
        return QStringLiteral("<b>Filtre</b><ul><li>Takım çapı, tamamlanmamış yaylar, en küçük / en büyük çap, tolerans, dikey.</li></ul>");
    case 4:
        return QStringLiteral(
            "<b>Helisel</b><ul>"
            "<li>Freze ile helisel delik: hatve, yön, XY ofset, radyus telafisi.</li>"
            "<li><b>Yaklaşma açısı / genişliği</b>: duvara eğimle ve yayla giriş. <b>Tabanı işle</b>: dipte içe halkalar.</li>"
            "<li><b>Pah çapı / açısı / hatvesi</b>: ağızda konik helisle pah. <b>Geri çekilme</b>: boşta (merkezden) / duvarda.</li></ul>");
    default:
        return QStringLiteral(
            "<b>Derin Delik</b><ul>"
            "<li>Yaklaşma: delik ağzına kadar yön (M5 / M3 / M4), devir, ilerleme, soğutma (M8 / M9), içten soğutma (M88 / M89).</li>"
            "<li>İlk derinlik: giriş derinliği (veya takım çapı) kadar ayrı devir / ilerleme.</li>"
            "<li>Delme: Genel sekmesindeki ilerleme ve devir. Başlangıca dön: ayrı yön / devir / ilerleme.</li></ul>");
    }
}
