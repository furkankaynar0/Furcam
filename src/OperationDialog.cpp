#include "OperationDialog.h"
#include "TopDepth.h"
#include "OpPictures.h"
#include "ToolLibraryDialog.h"
#include "ToolPictures.h"
#include "Snap.h"
#include "Viewer.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
QDoubleSpinBox *dspin(double v, double lo, double hi, const QString &suffix, int dec = 3) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    s->setAccelerated(true);
    s->setMinimumWidth(90);
    return s;
}

QLabel *rlabel(const QString &t) {
    auto *l = new QLabel(t);
    l->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    l->setWordWrap(true);
    return l;
}

// İki sütunlu (etiket + alan, etiket + alan) form. Etiket alanla birlikte soluklaşır.
struct Grid {
    QGridLayout *g;
    int row = 0;
    explicit Grid(QWidget *w) : g(new QGridLayout(w)) {
        g->setHorizontalSpacing(8);
        g->setVerticalSpacing(5);
        g->setColumnStretch(1, 1);
        g->setColumnStretch(3, 1);
    }
    void field(int col, const QString &label, QWidget *w) {
        if (!label.isEmpty()) {
            QLabel *l = rlabel(label);
            l->setBuddy(w);
            g->addWidget(l, row, col * 2);
            w->setProperty("fcLabel", QVariant::fromValue(static_cast<QObject *>(l)));
        }
        g->addWidget(w, row, col * 2 + 1);
    }
    void left(const QString &label, QWidget *w) { field(0, label, w); }
    void right(const QString &label, QWidget *w) { field(1, label, w); }
    void next() { ++row; }
    void pair(const QString &l1, QWidget *w1, const QString &l2 = {}, QWidget *w2 = nullptr) {
        if (w1) left(l1, w1);
        if (w2) right(l2, w2);
        ++row;
    }
    void section(const QString &title) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 6, 0, 0);
        auto *t = new QLabel(QStringLiteral("<b>%1</b>").arg(title));
        auto *line = new QFrame;
        line->setFrameShape(QFrame::HLine);
        line->setFrameShadow(QFrame::Sunken);
        h->addWidget(t);
        h->addWidget(line, 1);
        g->addWidget(w, row++, 0, 1, 4);
    }
    void wide(QWidget *w) { g->addWidget(w, row++, 0, 1, 4); }
};


QLineEdit *optEdit(bool set, double v) {
    auto *e = new QLineEdit;
    e->setValidator(new QDoubleValidator(-50, 50, 3, e));
    e->setPlaceholderText(QStringLiteral("Ofset ile aynı"));
    if (set) e->setText(QString::number(v, 'f', 3));
    e->setMinimumWidth(90);
    return e;
}

double editVal(const QLineEdit *e, double fallback) {
    if (!e || e->text().trimmed().isEmpty()) return fallback;
    bool ok = false;
    const double v = QLocale().toDouble(e->text(), &ok);
    if (ok) return v;
    const double v2 = e->text().toDouble(&ok);
    return ok ? v2 : fallback;
}

QLabel *picLabel() {
    auto *l = new QLabel;
    l->setFixedSize(200, 140);
    l->setAlignment(Qt::AlignCenter);
    l->setStyleSheet(QStringLiteral("QLabel{background:white;border:1px solid #c8c8c8;}"));
    return l;
}

QWidget *picBox(QLabel *pic, QPushButton *help) {
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->addStretch();
    h->addWidget(help, 0, Qt::AlignTop);
    h->addWidget(pic, 0, Qt::AlignTop);
    return w;
}

QWidget *scrolled(QWidget *form) {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->addWidget(form);
    v->addStretch();
    auto *sc = new QScrollArea;
    sc->setWidget(w);
    sc->setWidgetResizable(true);
    sc->setFrameShape(QFrame::NoFrame);
    return sc;
}
}  // namespace

OperationDialog::OperationDialog(const Operation &op, const MachiningContext &ctx, MaterialGroup material, int maxRpm, QWidget *parent)
    : OpDialogBase(parent), m_op(op), m_ctx(ctx), m_material(material), m_maxRpm(maxRpm) {
    setWindowTitle(op.typeName());
    const OpParams &p = op.p;
    const OpType t = op.type;
    const bool troch = t == OpType::TrochoidalSlot, adaptive = t == OpType::AdaptiveRough;
    const bool gun = t == OpType::GunDrill, thread = t == OpType::ThreadMill, engr = t == OpType::Engrave, txt = t == OpType::TextEngrave;
    const bool drillLike = t == OpType::Drilling || gun;
    const bool proj = t == OpType::ProjectCurve || t == OpType::ProjectBoundary || t == OpType::ProjectFlow || t == OpType::ProjectCircular;
    const bool zl = t == OpType::ZLevelRough || t == OpType::RestRough;
    m_roughFamily = zl || adaptive;
    m_is2D = t == OpType::Facing || t == OpType::Contour2D || t == OpType::Pocket2D || drillLike || t == OpType::Chamfer2D || troch || thread || engr || txt;
    m_is3D = !m_is2D;
    const bool needsGeom = t == OpType::Contour2D || t == OpType::Pocket2D || drillLike || t == OpType::Chamfer2D || troch || thread || engr || proj;
    const QString mm = QStringLiteral(" mm");

    auto helpBtn = [this] {
        auto *b = new QPushButton(QStringLiteral("?"));
        b->setFixedSize(28, 28);
        b->setToolTip(QStringLiteral("Bu sekmedeki ayarların açıklaması"));
        b->setStyleSheet(QStringLiteral("QPushButton{border-radius:14px;background:#1f5fa8;color:white;font-weight:bold;font-size:15px;}"));
        connect(b, &QPushButton::clicked, this, &OperationDialog::showHelp);
        return b;
    };

    // =================== GENEL ===================
    auto *genForm = new QWidget;
    Grid gg(genForm);
    m_name = new QLineEdit(op.name);
    gg.pair(QStringLiteral("İşlem adı"), m_name);
    {
        auto *mt = new QWidget;
        auto *mh = new QVBoxLayout(mt);
        mh->setContentsMargins(0, 0, 0, 0);
        m_modelLine = new QRadioButton(QStringLiteral("Çizgi"));
        m_modelSurface = new QRadioButton(QStringLiteral("Yüzey"));
        const bool line = p.modelType >= 0 ? p.modelType == 1 : (m_is2D || proj);
        (line ? m_modelLine : m_modelSurface)->setChecked(true);
        mh->addWidget(m_modelLine);
        mh->addWidget(m_modelSurface);
        mt->setToolTip(QStringLiteral("Çizgi: 3D işlemde Sınır sayfasında seçili kapalı çizimler işleme sınırı olur; 2D işlemde çizim kullanılır.\n"
                                      "Yüzey: 3D işlemde tüm model yüzeyi; 2D işlemde unsur seçilmemişse modeldeki uygun unsurların tümü (delik, cep...) işlenir."));
        gg.pair(QStringLiteral("Model Tipi"), mt);
    }
    m_strategy = new QComboBox;
    if (m_roughFamily) {
        m_strategy->addItems({QStringLiteral("Forma Göre"), QStringLiteral("Paralel"), QStringLiteral("Dalgaformu (adaptif)")});
        m_strategy->setCurrentIndex(adaptive ? 2 : std::clamp(p.roughStrategy, 0, 1));
        m_strategy->setToolTip(QStringLiteral("Forma Göre: her seviyede duvarlara paralel ofset halkaları.\nParalel: seviyede açılı tarama.\n"
                                              "Dalgaformu: sabit kavramalı (trokoidal) adaptif boşaltma."));
    } else {
        // Aynı aileden stratejiye geçilebilir (ayarlar korunur)
        static const std::vector<std::vector<OpType>> families = {
            {OpType::ParallelFinish, OpType::ZConstFinish, OpType::SurfaceForm, OpType::FloorFinish, OpType::CornerClean, OpType::SpringPass, OpType::Scallop},
            {OpType::ProjectCurve, OpType::ProjectBoundary, OpType::ProjectFlow, OpType::ProjectCircular},
            {OpType::Contour2D, OpType::Pocket2D, OpType::Engrave, OpType::Facing},
            {OpType::Drilling, OpType::GunDrill},
            {OpType::Chamfer2D},
            {OpType::TrochoidalSlot},
            {OpType::ThreadMill},
            {OpType::TextEngrave},
            {OpType::PlungeRough}};
        const QStringList names = opTypeNames();
        for (const auto &fam : families)
            if (std::find(fam.begin(), fam.end(), t) != fam.end())
                for (OpType ft : fam) m_strategy->addItem(names.value(static_cast<int>(ft)), static_cast<int>(ft));
        if (m_strategy->count() == 0) m_strategy->addItem(op.typeName(), static_cast<int>(t));
        m_strategy->setCurrentIndex(std::max(0, m_strategy->findData(static_cast<int>(t))));
        m_strategy->setToolTip(QStringLiteral("Aynı türden başka bir stratejiye geç (ayarlar korunur, TAMAM'da yeniden hesaplanır)."));
    }
    m_cutDir = new QComboBox;
    m_cutDir->addItems({QStringLiteral("Aynı Yönlü"), QStringLiteral("Ters Yönlü"), QStringLiteral("Karışık")});
    m_cutDir->setToolTip(QStringLiteral("Aynı yönlü: tırmanma frezeleme (malzeme takımın sağında; önerilen). Ters yönlü: karşı frezeleme.\n"
                                        "Karışık: taramalarda zikzak, konturda paso paso yön değiştirir, en kısa boşta gezme."));
    m_cutDir->setCurrentIndex(m_roughFamily ? (zl && p.cutDir == 2 ? 2 : (p.climb ? 0 : 1)) : std::clamp(p.cutDir, 0, 2));
    gg.pair(QStringLiteral("Strateji"), m_strategy);
    gg.pair(QStringLiteral("İşleme Yönü"), m_cutDir);
    m_allow = dspin(p.allowance, -5, 20, mm);
    m_allow->setToolTip(QStringLiteral("Yüzeyde bırakılacak pay (bitirme için)."));
    m_interRough = new QCheckBox;
    m_interRough->setChecked(p.interRough);
    m_interRough->setToolTip(QStringLiteral("Ana seviyeler arasında ara seviyeler (Derinlik > Ara dilim paso): kabada basamaklarda kalan malzeme,\n"
                                            "Z-sabit tipi bitirmede yalnız sığ yerlerde (seviyeler arası açık kalan yerlerde) ek kontur."));
    gg.pair(QStringLiteral("Ofset"), m_allow, QStringLiteral("Ara Kaba"), m_interRough);
    m_xyAllow = optEdit(p.useXYZAllowance, p.xyAllowance);
    m_zAllow = optEdit(p.useXYZAllowance, p.zAllowance);
    m_xyAllow->setToolTip(QStringLiteral("Boş bırakılırsa Ofset kullanılır. Duvarlarda (yanda) bırakılacak pay."));
    m_zAllow->setToolTip(QStringLiteral("Boş bırakılırsa Ofset kullanılır. Tabanlarda (Z'de) bırakılacak pay."));
    m_stepOver = dspin(p.stepOverPct, 1, 100, QStringLiteral(" %"), 1);
    m_stepOver->setToolTip(QStringLiteral("Yan paso, takım çapının yüzdesi. Dalgaformu (adaptif) için radyal kavrama: %8–15 önerilir."));
    gg.pair(QStringLiteral("XY Ofset"), m_xyAllow, QStringLiteral("Yana Kayma %"), m_stepOver);
    m_angle = dspin(p.angleDeg, -180, 180, QStringLiteral("°"), 1);
    m_angle->setToolTip(QStringLiteral("Paralel tarama açısı (X eksenine göre). Paralel bitirme yalnız X (0°) veya Y (90°) yönünde çalışır."));
    gg.pair(QStringLiteral("Z Ofset"), m_zAllow, QStringLiteral("Paralellik Açısı"), m_angle);
    m_res = dspin(p.resolution, 0.02, 2, mm, 3);
    m_res->setToolTip(QStringLiteral("Hesap ızgarası (tolerans). Küçük değer daha hassas ama daha yavaş. Kabada 0,25–0,5, bitirmede 0,05–0,1 mm."));
    gg.pair(QStringLiteral("Tolerans"), m_res);
    m_finalStep = dspin(p.finalStepPct, 0, 100, QStringLiteral(" %"), 1);
    m_finalStep->setToolTip(QStringLiteral("0'dan büyükse duvar pasosu iki kez yapılır: önce duvardan bu kadar (çapın %'si) uzakta, sonra duvarda (son paso).\n"
                                           "Kaba, kontur, cep ve Z-sabit tipi pasolarda."));
    gg.pair(QStringLiteral("Son Paso % Yana Kayma"), m_finalStep);
    m_comment = new QLineEdit(p.comment);
    gg.pair(QStringLiteral("Açıklama"), m_comment);

    gg.section(QStringLiteral("Kütük"));
    m_stockType = new QComboBox;
    m_stockType->addItems({QStringLiteral("Ham parça (kutu)"), QStringLiteral("Önceki takımın bıraktığı (artık)")});
    m_stockType->setCurrentIndex(m_roughFamily ? (t == OpType::RestRough ? 1 : 0) : std::clamp(p.stockType, 0, 1));
    m_stockType->setToolTip(QStringLiteral("Önceki takımın bıraktığı: yalnız Kaba İşlemeyi Seç'teki büyük takımın giremediği yerler işlenir (artık malzeme).\n"
                                           "Önceki Pay: önceki işlemin bıraktığı pay; Paso miktarından büyükse yüzeye paralel ön pasolar eklenir."));
    m_stockOffset = dspin(p.stockOffset, 0, 100, mm, 2);
    m_stockOffset->setToolTip(QStringLiteral("Ham parça kutusunu üstte ve yanlarda bu kadar büyüt (emniyet yüksekliği ve yüzey frezede genişlik buna göre).\n"
                                             "3D bitirmede işleme sınırı model kenarından bu kadar dışarı taşar."));
    gg.pair(QStringLiteral("Kütük Tipi"), m_stockType, QStringLiteral("Kütük Ofseti"), m_stockOffset);
    m_refTool = new QComboBox;
    m_refTool->setIconSize(QSize(20, 20));
    fillToolCombo(m_refTool, p.refToolNumber);
    m_refAllow = dspin(p.refAllowance, 0, 10, mm);
    gg.pair(QStringLiteral("Kaba İşlemeyi Seç"), m_refTool, QStringLiteral("Önceki Pay"), m_refAllow);

    gg.section(QStringLiteral("İlerleme"));
    m_feed = dspin(p.feed, 1, 20000, QString(), 0);
    m_plunge = dspin(p.plungeFeed, 1, 20000, QString(), 0);
    gg.pair(QStringLiteral("İlerleme (mm/dk)"), m_feed, QStringLiteral("Dalma İlerlemesi (mm/dk)"), m_plunge);
    m_rpm = new QSpinBox;
    m_rpm->setRange(50, std::max(50, maxRpm));
    m_rpm->setValue(std::min(p.rpm, std::max(50, maxRpm)));
    m_rpm->setToolTip(QStringLiteral("En yüksek devir: %1 dev/dk (makine ayarı).").arg(maxRpm));
    m_tech = new QComboBox;
    m_tech->addItems({QStringLiteral("Yok"), QStringLiteral("Malzemeye göre")});
    m_tech->setToolTip(QStringLiteral("Malzemeye göre: seçili takım ve malzemeden devir / ilerleme önerilir."));
    connect(m_tech, &QComboBox::activated, this, [this](int i) {
        if (i == 1) suggest();
    });
    gg.pair(QStringLiteral("Devir (RPM)"), m_rpm, QStringLiteral("Teknoloji"), m_tech);

    // Stratejiye özel alanlar
    bool special = false;
    auto specialSection = [&] {
        if (!special) gg.section(QStringLiteral("Strateji ayrıntıları"));
        special = true;
    };
    if (t == OpType::Contour2D || t == OpType::Chamfer2D) {
        specialSection();
        m_side = new QComboBox;
        m_side->addItems({QStringLiteral("Dış (takım konturun dışında)"), QStringLiteral("İç (takım konturun içinde)")});
        if (t == OpType::Contour2D) m_side->addItem(QStringLiteral("Çizgi üzerinde"));
        m_side->setCurrentIndex(static_cast<int>(p.side));
        gg.pair(QStringLiteral("Taraf"), m_side);
    }
    if (t == OpType::Chamfer2D) {
        m_chamferW = dspin(p.chamferWidth, 0.05, 20, mm);
        m_chamferTip = dspin(p.chamferTipClear, 0, 5, mm);
        m_chamferTip->setToolTip(QStringLiteral("Takımın sivri ucu kesmesin diye pahın altına inilen ek derinlik."));
        gg.pair(QStringLiteral("Pah genişliği"), m_chamferW, QStringLiteral("Uç payı"), m_chamferTip);
    }
    if (troch) {
        specialSection();
        m_slotWidth = dspin(p.slotWidth, 1, 200, mm, 2);
        m_slotWidth->setToolTip(QStringLiteral("Kanal genişliği takım çapından büyük olmalı (öneri: çapın 1,3–1,8 katı)."));
        gg.pair(QStringLiteral("Kanal genişliği"), m_slotWidth);
    }
    if (thread) {
        specialSection();
        m_threadDia = dspin(p.threadDia, 1, 200, mm, 2);
        m_threadPitch = dspin(p.threadPitch, 0.1, 10, mm, 3);
        gg.pair(QStringLiteral("Diş nominal çapı"), m_threadDia, QStringLiteral("Diş adımı"), m_threadPitch);
        m_threadInt = new QComboBox;
        m_threadInt->addItems({QStringLiteral("İç diş (delik)"), QStringLiteral("Dış diş (zımba)")});
        m_threadInt->setCurrentIndex(p.threadInternal ? 0 : 1);
        m_threadStarts = new QSpinBox;
        m_threadStarts->setRange(1, 12);
        m_threadStarts->setValue(std::max(1, p.threadStarts));
        m_threadStarts->setToolTip(QStringLiteral("Çok ağızlı diş: her ağız 360/n derece kaydırılmış ayrı helisle açılır; helis hatvesi = adım × ağız sayısı."));
        gg.pair(QStringLiteral("Diş tipi"), m_threadInt, QStringLiteral("Ağız sayısı"), m_threadStarts);
    }
    if (txt) {
        specialSection();
        m_text = new QLineEdit(p.text);
        m_textFont = new QLineEdit(p.textFont);
        gg.pair(QStringLiteral("Yazı"), m_text, QStringLiteral("Yazı tipi"), m_textFont);
        m_textHeight = dspin(p.textHeight, 0.5, 200, mm, 2);
        m_textAngle = dspin(p.textAngle, -360, 360, QStringLiteral("°"), 1);
        gg.pair(QStringLiteral("Harf yüksekliği"), m_textHeight, QStringLiteral("Açı"), m_textAngle);
        m_textX = dspin(p.textX, -2000, 2000, mm, 2);
        m_textY = dspin(p.textY, -2000, 2000, mm, 2);
        gg.pair(QStringLiteral("Başlangıç X"), m_textX, QStringLiteral("Başlangıç Y"), m_textY);
    }
    if (t == OpType::Scallop || t == OpType::ProjectBoundary || t == OpType::ProjectFlow || t == OpType::ProjectCircular) {
        specialSection();
        m_passes = new QSpinBox;
        m_passes->setRange(0, 5000);
        m_passes->setSpecialValueText(QStringLiteral("Otomatik (tamamı)"));
        m_passes->setValue(p.passes);
        m_insideOut = new QCheckBox(QStringLiteral("İçten dışa"));
        m_insideOut->setChecked(p.insideOut);
        gg.pair(QStringLiteral("Paso sayısı"), m_passes, QString(), m_insideOut);
    }

    // =================== DERİNLİK ===================
    auto *depForm = new QWidget;
    Grid gd(depForm);
    m_endRetract = new QComboBox;
    m_endRetract->addItems({QStringLiteral("Emniyet Mesafesi"), QStringLiteral("Yerinde Kal")});
    m_endRetract->setCurrentIndex(std::clamp(p.endRetract, 0, 1));
    m_endRetract->setToolTip(QStringLiteral("İşlem bitince takım emniyet yüksekliğine çıkar ya da son noktada kalır."));
    gd.pair(QStringLiteral("İşlem Sonunda"), m_endRetract);
    m_detectFlats = new QCheckBox;
    m_detectFlats->setChecked(p.detectFlats);
    m_detectFlats->setToolTip(QStringLiteral("Modelin düz tabanları paso seviyesine denk gelmiyorsa o yükseklikte ayrıca seviye eklenir; tabanda basamak kalmaz."));
    gd.pair(QStringLiteral("Düzlemsel Alan Algıla"), m_detectFlats);
    m_flatMinW = dspin(p.flatMinWidth, 0, 500, mm, 2);
    m_flatMinW->setSpecialValueText(QStringLiteral("Takım çapı"));
    gd.pair(QStringLiteral("Minimum Genişlik"), m_flatMinW);
    m_flatsFirst = new QCheckBox;
    m_flatsFirst->setChecked(p.flatsFirst);
    m_flatsFirst->setToolTip(QStringLiteral("İşaretli: düz alan seviyeleri sıraya katılır. Değilse ana seviyeler bitince en sona kesilir."));
    gd.pair(QStringLiteral("Ek Kesimleri Öncele"), m_flatsFirst);
    gd.section(QStringLiteral("Seviyeler"));
    m_safeZ = dspin(p.safeZ, 1, 200, mm, 2);
    m_safeZ->setToolTip(QStringLiteral("Hızlı hareket (G00) yüksekliği: ham parça üstünden yukarı."));
    gd.pair(QStringLiteral("Emniyet Mesafesi"), m_safeZ);
    const double modelBottom = ctx.model.valid ? ctx.model.min.z() : 0.0;
    m_topRef = topdepth::ref(ctx);
    m_topZ = dspin(topdepth::toUi(p, ctx), -1000, 1000, mm);
    m_topZ->setToolTip(QString::fromUtf8(topdepth::tip()));
    m_useStockTop = new QCheckBox(QStringLiteral("Kütük Seviyesini Kullan"));
    m_useStockTop->setChecked(p.useStockTop);
    connect(m_useStockTop, &QCheckBox::toggled, this, [this](bool on) {
        if (on) m_topZ->setValue(0.0);
    });
    gd.pair(QStringLiteral("Başlangıç Derinliği (Z)"), m_topZ, QString(), m_useStockTop);
    // Kesme derinliği göreli: başlangıçtan aşağı mm. Model tabanı işaretliyse modelin en derin yerine kadar.
    auto modelDepth = [this, modelBottom] { return std::max(0.0, m_topRef + m_topZ->value() - modelBottom); };
    m_bottomZ = dspin(p.limitBottom ? topdepth::depthToUi(p, ctx, false) : std::max(0.0, topdepth::startZ(p, ctx) - modelBottom), 0, 2000, mm);
    m_bottomZ->setToolTip(QStringLiteral("Başlangıç derinliğinden aşağı mm (ör. 5 = 5 mm derin)."));
    m_toModelBottom = new QCheckBox(QStringLiteral("Model Tabanına Kadar"));
    m_toModelBottom->setChecked(!p.limitBottom);
    connect(m_toModelBottom, &QCheckBox::toggled, this, [this, modelDepth](bool on) {
        if (on) m_bottomZ->setValue(modelDepth());
    });
    gd.pair(drillLike ? QStringLiteral("Delik Derinliği (uç)") : QStringLiteral("Kesme Derinliği"), m_bottomZ, QString(), m_toModelBottom);
    m_stepDown = dspin(p.stepDown, 0.01, 100, mm);
    m_stepDown->setToolTip(QStringLiteral("Paso derinliği. 3D bitirmede: Önceki Pay bundan büyükse yüzeye paralel, bu kadar aralıklı ön pasolar atılır."));
    m_evenSteps = new QCheckBox;
    m_evenSteps->setChecked(p.evenSteps);
    m_evenSteps->setToolTip(QStringLiteral("Toplam derinlik eşit pasolara bölünür (son paso ince kalmaz). İşaretsiz: tam paso, kalan en sonda.\n"
                                           "Z-sabit tipi bitirmede Z adımı aralığa eşit dağıtılır."));
    gd.pair(QStringLiteral("Paso Miktarı"), m_stepDown, QStringLiteral("Pasoları Eşit Dağıt"), m_evenSteps);
    m_interStep = dspin(p.interStep, 0, 50, mm, 2);
    m_interStep->setSpecialValueText(QStringLiteral("Paso / 2"));
    m_interStep->setToolTip(QStringLiteral("Ara kaba seviyelerinin aralığı."));
    gd.pair(QStringLiteral("Ara Dilim Paso"), m_interStep);
    m_zStep = dspin(p.zStep, 0.01, 10, mm);
    m_zStep->setToolTip(QStringLiteral("Z-sabit seviyeleri arası mesafe. Küre uçta 0,2–0,4 mm iyi yüzey verir."));
    gd.pair(QStringLiteral("Z Adımı (bitirme)"), m_zStep);
    if (drillLike) {
        gd.section(QStringLiteral("Delme çevrimi"));
        m_cycle = new QComboBox;
        m_cycle->addItems({QStringLiteral("G81 / G82 normal delme"), QStringLiteral("G83 gagalama"), QStringLiteral("G84 kılavuz çekme")});
        m_cycle->setCurrentIndex(static_cast<int>(p.cycle));
        gd.pair(QStringLiteral("Çevrim"), m_cycle);
        m_peck = dspin(p.peck, 0.1, 50, mm);
        m_dwell = dspin(p.dwell, 0, 10, QStringLiteral(" sn"), 2);
        gd.pair(QStringLiteral("Gagalama (Q)"), m_peck, QStringLiteral("Dipte Bekleme"), m_dwell);
    }

    // =================== KONTROL ===================
    auto *conForm = new QWidget;
    Grid gc(conForm);
    m_order = new QComboBox;
    m_order->addItems({QStringLiteral("En Yakına"), QStringLiteral("Sıralı")});
    m_order->setCurrentIndex(std::clamp(p.order, 0, 1));
    m_order->setToolTip(QStringLiteral("En yakına: her seviyede bir sonraki paso, takımın bulunduğu yere en yakın olandır (boşta gezme az).\n"
                                       "Sıralı: satır / halka sırası."));
    gc.pair(QStringLiteral("Sırala"), m_order);
    m_smooth = new QCheckBox;
    m_smooth->setChecked(p.smoothCorners);
    m_smooth->setToolTip(QStringLiteral("Keskin köşeler Minimum yarıçap ile yuvarlatılır (takım yükü azalır; köşede biraz malzeme kalır).\n"
                                        "Yol hep boş tarafa kayar, parça oyulmaz; oyacak köşeler yuvarlatılmaz."));
    gc.pair(QStringLiteral("Köşeleri Yumuşat"), m_smooth);
    m_regional = new QCheckBox;
    m_regional->setChecked(p.regional);
    m_regional->setToolTip(QStringLiteral("Her cep / bölge / kontur tabanına kadar bitirilir, sonra diğerine geçilir (seviye seviye bütün parçayı gezmez)."));
    gc.pair(QStringLiteral("Bölgesel İşle"), m_regional);
    m_closeOpen = new QCheckBox;
    m_closeOpen->setChecked(p.closeOpenPockets);
    m_closeOpen->setToolTip(QStringLiteral("Takım merkezi ham parça / model sınırı dışına çıkmaz; açık kenarlardan dalmak yerine malzemeye içeriden (rampa / helis) girer.\n"
                                           "3D bitirmede işaretsizse takım kenarları tam bitirmek için model sınırını yarıçapı kadar aşar."));
    gc.pair(QStringLiteral("Açık Cepleri Kapa"), m_closeOpen);
    m_minRadius = dspin(p.minRadius, 0, 50, mm, 2);
    m_minRadius->setSpecialValueText(QStringLiteral("Otomatik"));
    gc.pair(QStringLiteral("Minimum Yarıçap"), m_minRadius);
    m_contourCorner = new QComboBox;
    m_contourCorner->addItems({QStringLiteral("Yuvarlak"), QStringLiteral("Keskin"), QStringLiteral("Döngü")});
    m_contourCorner->setCurrentIndex(std::clamp(p.contourCorner, 0, 2));
    m_contourCorner->setToolTip(QStringLiteral("2D konturda boş tarafa bakan köşeler:\n"
                                               "Yuvarlak: takım köşenin çevresinde yay çizer.\n"
                                               "Keskin: kenarlar uzatılıp kesişir (takım köşede yön değiştirir).\n"
                                               "Döngü: takım kenarın uzantısında ilerleyip bir döngüyle sonraki kenara döner, durmadan keskin köşe."));
    gc.pair(QStringLiteral("Kontur Köşe Tipi"), m_contourCorner);
    m_chipThin = new QCheckBox;
    m_chipThin->setChecked(p.chipThinning);
    m_chipThin->setToolTip(QStringLiteral("Cep / kanal / kaba: yan paso takım yarıçapından azsa talaş incelir; kesme ilerlemesi buna göre artırılır\n"
                                          "(ör. %10 yan pasoda ×1,67). Dalma, rampa ve bağlantı hareketleri değişmez."));
    m_chipThinMax = dspin(p.chipThinMax, 1, 4, {}, 2);
    m_chipThinMax->setPrefix(QStringLiteral("× "));
    gc.pair(QStringLiteral("Talaş İnceltme"), m_chipThin, QStringLiteral("En Fazla"), m_chipThinMax);
    {
        m_slopeMode = new QComboBox;
        m_slopeMode->addItems({QStringLiteral("Tüm yüzey"), QStringLiteral("Yalnız yatık alanlar"), QStringLiteral("Yalnız dik alanlar")});
        m_slopeMode->setCurrentIndex(p.slopeMode);
        m_slopeLimit = dspin(p.slopeLimitDeg, 0.5, 89, QStringLiteral("°"), 1);
        m_slopeLimit->setToolTip(t == OpType::FloorFinish ? QStringLiteral("Bu açıdan yatık alanlar 'taban' sayılır.")
                                                          : QStringLiteral("Yataydan bu açıdan dik yüzeyler 'dik' sayılır."));
        m_slopeMode->setToolTip(QStringLiteral("3D yollarda yalnız seçili eğimdeki alanlar işlenir (tüm 3D stratejilerde)."));
        gc.pair(QStringLiteral("Alan Seçimi (eğim)"), m_slopeMode, QStringLiteral("Dik / Yatık Sınırı"), m_slopeLimit);
    }
    gc.section(QStringLiteral("Sınır Kontrolü"));
    m_boundaryCtrl = new QComboBox;
    m_boundaryCtrl->addItems({QStringLiteral("Merkezde"), QStringLiteral("İçinde"), QStringLiteral("Dışında")});
    m_boundaryCtrl->setCurrentIndex(std::clamp(p.boundaryCtrl, 0, 2));
    m_boundaryCtrl->setToolTip(QStringLiteral("Seçili unsur sınırına göre takım: merkezi sınırda, tamamen içinde veya sınırı bir yarıçap aşarak."));
    m_boundaryOff = dspin(p.boundaryOffset, -100, 100, mm, 2);
    gc.pair(QStringLiteral("Takım Kontrolü"), m_boundaryCtrl, QStringLiteral("Offset"), m_boundaryOff);
    gc.section(QStringLiteral("Dalgaformu Seçenekleri"));
    m_linkLift = dspin(p.linkLift, 0, 5, mm, 2);
    m_linkLift->setToolTip(QStringLiteral("Yakın pasolar arası ilerlemeli geçişte takım yüzeyden bu kadar kalkar (yüzeye sürtmez)."));
    m_cleanup = new QCheckBox;
    m_cleanup->setChecked(p.cleanupPass);
    m_cleanup->setToolTip(QStringLiteral("Duvar pasoları bir tur daha (boşa paso): takım esnemesinden kalan malzeme alınır. Dalgaformunda her seviyede duvar konturu."));
    gc.pair(QStringLiteral("Geçiş Yüksekliği"), m_linkLift, QStringLiteral("Temizleme Pasosu"), m_cleanup);

    // =================== YAKLAŞMA ===================
    auto *appForm = new QWidget;
    Grid ga(appForm);
    m_approach = new QComboBox;
    m_approach->addItems({QStringLiteral("Otomatik"), QStringLiteral("Helis"), QStringLiteral("Rampa"), QStringLiteral("Dik Dalış")});
    m_approach->setCurrentIndex(std::clamp(p.approach, 0, 3));
    m_approach->setToolTip(QStringLiteral("Otomatik: malzemeye paso boyunca rampa (dalgaformunda helis), malzeme dışından / havadan dik iner.\nHelis: sarmal iniş (sığmazsa rampa).\n"
                                          "Rampa: paso boyunca eğimli iniş.\nDik dalış: doğrudan iner (merkezden kesen takım gerekir). Tüm frezeleme stratejilerinde."));
    ga.pair(QStringLiteral("Yaklaşma Tipi"), m_approach);
    m_maxPlunge = dspin(p.maxPlunge, 0, 50, mm, 2);
    m_maxPlunge->setToolTip(QStringLiteral("Takımın altındaki malzeme bu kalınlıktan azsa rampa / helis yapılmadan doğrudan dalınır."));
    ga.pair(QStringLiteral("Maksimum Dalma Derinliği"), m_maxPlunge);
    m_centerCut = new QCheckBox;
    m_centerCut->setChecked(p.centerCutting);
    m_centerCut->setToolTip(QStringLiteral("Takım merkezden kesebiliyor (dik dalışta uyarı verilmez)."));
    ga.pair(QStringLiteral("Takım Merkezi İşler"), m_centerCut);
    m_ramp = dspin(p.rampAngle, 0.5, 45, QStringLiteral("°"), 1);
    m_minHelix = dspin(p.minHelixPct, 1, 200, QStringLiteral(" %"), 0);
    m_minHelix->setToolTip(QStringLiteral("Helis çapı en az takım çapının bu yüzdesi; sığmazsa rampa yapılır."));
    ga.pair(QStringLiteral("Rampa Açısı"), m_ramp, QStringLiteral("Minimum Helis (%Takım çapı)"), m_minHelix);
    m_maxHelix = dspin(p.maxHelixPct, 5, 200, QStringLiteral(" %"), 0);
    m_maxHelix->setToolTip(QStringLiteral("Helis çapı en çok takım çapının bu yüzdesi."));
    ga.pair(QStringLiteral("Maksimum Helis (%Takım çapı)"), m_maxHelix);
    m_fromSafety = new QCheckBox;
    m_fromSafety->setChecked(p.approachFromSafety);
    m_fromSafety->setToolTip(QStringLiteral("İşaretli: takım malzemenin hemen üstüne (güvenlik mesafesi) hızlı iner. Değilse emniyet yüksekliğinden ilerlemeyle iner."));
    ga.pair(QStringLiteral("Emniyet Mesafesinden Yaklaş"), m_fromSafety);
    ga.section(QStringLiteral("Bağlantılar"));
    m_linkMethod = new QComboBox;
    m_linkMethod->addItems({QStringLiteral("Otomatik"), QStringLiteral("Güvenlik Mesafesi"), QStringLiteral("Her Zaman Emniyet")});
    m_linkMethod->setCurrentIndex(std::clamp(p.linkMethod, 0, 2));
    m_linkMethod->setToolTip(QStringLiteral("Otomatik: temizlenmiş bölgede seviyede geçer, gerekirse malzeme üstünden atlar.\n"
                                            "Güvenlik mesafesi: her geçişte malzemenin güvenlik mesafesi kadar üstünden.\n"
                                            "Her zaman emniyet: her geçişte emniyet yüksekliğine çıkar."));
    m_approachDist = dspin(p.approachDist, 0.1, 50, mm, 2);
    m_approachDist->setToolTip(QStringLiteral("Malzemeye yaklaşırken ve atlarken malzemenin üstünde bırakılan boşluk."));
    ga.pair(QStringLiteral("Bağlantı Metodu"), m_linkMethod, QStringLiteral("Güvenlik Mesafesi"), m_approachDist);
    m_plungeAtFeed = new QCheckBox;
    m_plungeAtFeed->setChecked(p.plungeAtFeed);
    m_plungeAtFeed->setToolTip(QStringLiteral("Boş bölgeye inerken baştan dalma ilerlemesi kullanılır. Değilse güvenlik mesafesine kadar hızlı (G00) iner."));
    ga.pair(QStringLiteral("İlerleme Hızıyla Dal"), m_plungeAtFeed);

    // Resim, her sekmenin sağ üstünde (sağ sütunu boş ilk satırların yanında), EdgeCAM düzeninde
    m_picGeneral = picLabel();
    m_picDepth = picLabel();
    m_picControl = picLabel();
    m_picApproach = picLabel();
    gg.g->addWidget(picBox(m_picGeneral, helpBtn()), 1, 2, 3, 2, Qt::AlignRight | Qt::AlignTop);
    gd.g->addWidget(picBox(m_picDepth, helpBtn()), 0, 2, 4, 2, Qt::AlignRight | Qt::AlignTop);
    gc.g->addWidget(picBox(m_picControl, helpBtn()), 0, 2, 5, 2, Qt::AlignRight | Qt::AlignTop);
    ga.g->addWidget(picBox(m_picApproach, helpBtn()), 0, 2, 3, 2, Qt::AlignRight | Qt::AlignTop);
    m_tabs = new QTabWidget;
    m_tabs->addTab(scrolled(genForm), QStringLiteral("Genel"));
    m_tabs->addTab(scrolled(depForm), QStringLiteral("Derinlik"));
    m_tabs->addTab(scrolled(conForm), QStringLiteral("Kontrol"));
    m_tabs->addTab(scrolled(appForm), QStringLiteral("Yaklaşma"));

    // =================== TAKIM SAYFASI ===================
    auto *toolPage = new QWidget;
    {
        Grid gt(toolPage);
        m_tool = new QComboBox;
        m_tool->setIconSize(QSize(20, 20));
        fillToolCombo(m_tool, p.toolNumber);
        auto *libBtn = new QPushButton(QStringLiteral("Kütüphane…"));
        libBtn->setToolTip(QStringLiteral("Takım deposunu aç: takım seç, yeni takım oluştur veya düzenle."));
        connect(libBtn, &QPushButton::clicked, this, &OperationDialog::openLibrary);
        gt.pair(QStringLiteral("Takım"), m_tool, QString(), libBtn);
        m_toolInfo = new QLabel;
        m_toolInfo->setWordWrap(true);
        gt.wide(m_toolInfo);
        auto *sug = new QPushButton(QStringLiteral("Malzemeye göre devir / ilerleme öner"));
        connect(sug, &QPushButton::clicked, this, &OperationDialog::suggest);
        gt.wide(sug);
        m_coolant = new QCheckBox(QStringLiteral("Soğutma sıvısı (M08)"));
        m_coolant->setChecked(p.coolant);
        gt.wide(m_coolant);
        gt.g->setRowStretch(gt.row, 1);
    }

    // =================== SINIR SAYFASI ===================
    auto *bndPage = new QWidget;
    auto *bndRow = new QHBoxLayout(bndPage);
    bndRow->setContentsMargins(0, 0, 0, 0);
    auto *bndLeft = new QWidget;
    bndLeft->setMinimumWidth(300);
    bndLeft->setMaximumWidth(380);
    auto *bndLay = new QVBoxLayout(bndLeft);
    bndLay->setContentsMargins(0, 0, 0, 0);
    bndRow->addWidget(bndLeft);
    m_pctx = ctx;
    m_picker = new Viewer;
    m_picker->setMinimumSize(360, 360);
    bndRow->addWidget(m_picker, 1);
    const bool hasFeatures = ctx.features && !ctx.features->empty() && t != OpType::Facing;
    const bool hasDrawing = ctx.drawing && !ctx.drawing->items.empty();
    if (needsGeom && (hasDrawing || !hasFeatures)) {
        auto *geo = new QGroupBox((drillLike || thread) ? QStringLiteral("Delikler (daireler)") : troch ? QStringLiteral("Kanal orta çizgisi") : QStringLiteral("Konturlar"));
        auto *gl = new QVBoxLayout(geo);
        m_geom = new QListWidget;
        if (ctx.drawing) {
            for (int i = 0; i < static_cast<int>(ctx.drawing->items.size()); ++i) {
                const Polyline2D &pl = ctx.drawing->items[static_cast<size_t>(i)];
                if ((drillLike || thread) && !pl.isCircle) continue;
                if ((t == OpType::Pocket2D || t == OpType::Chamfer2D) && !pl.closed) continue;
                auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(pl.describe()), m_geom);
                it->setData(Qt::UserRole, i);
                it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
                const bool on = std::find(p.geometry.begin(), p.geometry.end(), i) != p.geometry.end();
                it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
            }
        }
        if (m_geom->count() == 0) gl->addWidget(new QLabel(QStringLiteral("Uygun çizim yok. Önce Dosya > DXF içe aktar ile çizim açın.")));
        auto *all = new QPushButton(QStringLiteral("Tümünü seç"));
        connect(all, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_geom->count(); ++i) m_geom->item(i)->setCheckState(Qt::Checked);
        });
        gl->addWidget(m_geom);
        gl->addWidget(all);
        bndLay->addWidget(geo);
    }
    if (hasFeatures) {
        auto *fg = new QGroupBox(QStringLiteral("Unsurlar (hiçbiri seçilmezse tüm parça)"));
        auto *fl = new QVBoxLayout(fg);
        m_feat = new QListWidget;
        for (int i = 0; i < static_cast<int>(ctx.features->size()); ++i) {
            const Feature &f = (*ctx.features)[static_cast<size_t>(i)];
            if ((drillLike || thread) && f.type != Feature::Hole) continue;
            if ((t == OpType::Pocket2D || troch) && f.type == Feature::Flat) continue;
            auto *it = new QListWidgetItem(QStringLiteral("%1. %2").arg(i + 1).arg(f.describe()), m_feat);
            it->setData(Qt::UserRole, i);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            const bool on = std::find(p.features.begin(), p.features.end(), i) != p.features.end();
            it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        }
        fl->addWidget(m_feat);
        auto *row = new QHBoxLayout;
        auto *all = new QPushButton(QStringLiteral("Tümü"));
        auto *none = new QPushButton(QStringLiteral("Hiçbiri"));
        connect(all, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_feat->count(); ++i) m_feat->item(i)->setCheckState(Qt::Checked);
        });
        connect(none, &QPushButton::clicked, this, [this] {
            for (int i = 0; i < m_feat->count(); ++i) m_feat->item(i)->setCheckState(Qt::Unchecked);
        });
        connect(m_feat, &QListWidget::itemChanged, this, &OperationDialog::updateState);
        connect(m_feat, &QListWidget::itemChanged, this, [this] { refreshPicker(); });
        row->addWidget(all);
        row->addWidget(none);
        fl->addLayout(row);
        if (m_is2D) {
            m_zFromFeat = new QCheckBox(QStringLiteral("Üst/alt Z'yi unsurdan al"));
            m_zFromFeat->setChecked(p.zFromFeatures);
            m_zFromFeat->setToolTip(QStringLiteral("İşaretliyse delik/cep ağzı ve tabanı modelden alınır; Derinlik sekmesindeki Z değerleri kullanılmaz."));
            fl->addWidget(m_zFromFeat);
        }
        bndLay->addWidget(fg);
    }
    if (!m_geom && !m_feat)
        bndLay->addWidget(new QLabel(QStringLiteral("Bu işlem tüm parçada çalışır. Sınırlamak için önce Unsur bul ile unsurları bulun.")));
    bndLay->addStretch();

    // =================== BAŞLANGIÇ NOKTASI ===================
    auto *startPage = new QWidget;
    {
        Grid gs(startPage);
        m_autoStart = new QCheckBox(QStringLiteral("Otomatik Başlangıç Noktası"));
        m_autoStart->setChecked(p.autoStart);
        gs.wide(m_autoStart);
        m_startX = dspin(p.startX, -5000, 5000, mm, 2);
        m_startY = dspin(p.startY, -5000, 5000, mm, 2);
        gs.pair(QStringLiteral("X"), m_startX, QStringLiteral("Y"), m_startY);
        auto *pickS = new QPushButton(QStringLiteral("Başlangıç noktasını parçadan seç"));
        connect(pickS, &QPushButton::clicked, this, [this] { startPick(1); });
        gs.wide(pickS);
        auto *info = new QLabel(QStringLiteral("İlk paso bu noktaya en yakın yerden başlar; takım önce bu noktanın üstüne gelir (model koordinatı). Sırala = En yakına iken."));
        info->setWordWrap(true);
        gs.wide(info);
        m_exitOn = new QCheckBox(QStringLiteral("Çıkış noktası (işlem bitince takım emniyet yüksekliğinde buraya gider)"));
        m_exitOn->setChecked(p.exitMode == 1);
        gs.wide(m_exitOn);
        m_exitX = dspin(p.exitX, -5000, 5000, mm, 2);
        m_exitY = dspin(p.exitY, -5000, 5000, mm, 2);
        gs.pair(QStringLiteral("X"), m_exitX, QStringLiteral("Y"), m_exitY);
        auto *pickE = new QPushButton(QStringLiteral("Çıkış noktasını parçadan seç"));
        connect(pickE, &QPushButton::clicked, this, [this] { startPick(2); });
        gs.wide(pickE);
        for (QDoubleSpinBox *sb : {m_startX, m_startY, m_exitX, m_exitY}) connect(sb, &QDoubleSpinBox::valueChanged, this, [this] { refreshPicker(); });
        connect(m_autoStart, &QCheckBox::toggled, this, [this] { refreshPicker(); });
        connect(m_exitOn, &QCheckBox::toggled, this, [this] { refreshPicker(); });
        gs.g->setRowStretch(gs.row, 1);
    }

    // =================== BİLGİ ===================
    auto *infoPage = new QWidget;
    {
        auto *il = new QVBoxLayout(infoPage);
        QString s = QStringLiteral("<b>%1</b><br>").arg(op.typeName().toHtmlEscaped());
        if (!op.path.empty())
            s += QStringLiteral("Son hesap: %1 hareket, kesme yolu %2 mm, hızlı %3 mm<br>")
                     .arg(op.path.moves.size())
                     .arg(op.path.feedLength(), 0, 'f', 0)
                     .arg(op.path.rapidLength(), 0, 'f', 0);
        else
            s += QStringLiteral("Henüz hesaplanmadı.<br>");
        if (!op.warnings.isEmpty()) {
            s += QStringLiteral("<br><b>Uyarılar</b><ul>");
            for (const QString &w : op.warnings) s += QStringLiteral("<li>%1</li>").arg(w.toHtmlEscaped());
            s += QStringLiteral("</ul>");
        }
        auto *l = new QLabel(s);
        l->setWordWrap(true);
        l->setAlignment(Qt::AlignTop | Qt::AlignLeft);
        il->addWidget(l);
        il->addStretch();
    }

    // =================== ŞERİT + SAYFALAR ===================
    m_stack = new QStackedWidget;
    m_stack->addWidget(m_tabs);
    m_stack->addWidget(toolPage);
    m_stack->addWidget(bndPage);
    m_stack->addWidget(startPage);
    m_stack->addWidget(infoPage);
    auto *strip = new QWidget;
    strip->setObjectName(QStringLiteral("fcStrip"));
    strip->setStyleSheet(QStringLiteral("#fcStrip{background:#000;}"
                                        "QToolButton{background:#2a2a2a;border:none;margin:0 1px 0 0;}"
                                        "QToolButton:hover{background:#3d3d3d;}"
                                        "QToolButton:checked{background:#d4a90c;border-bottom:3px solid white;}"));
    auto *sl = new QHBoxLayout(strip);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(0);
    m_pages = new QButtonGroup(this);
    const struct {
        oppic::Strip s;
        const char *tip;
    } stripDefs[] = {{oppic::Strip::Operation, "İşlem parametreleri"},
                     {oppic::Strip::Tool, "Takım"},
                     {oppic::Strip::Boundary, "Sınır / unsurlar"},
                     {oppic::Strip::Start, "Başlangıç noktası"},
                     {oppic::Strip::Info, "Bilgi ve uyarılar"}};
    for (int k = 0; k < 5; ++k) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setIcon(oppic::stripIcon(stripDefs[k].s, 30));
        b->setIconSize(QSize(30, 30));
        b->setFixedSize(64, 44);
        b->setToolTip(QString::fromUtf8(stripDefs[k].tip));
        m_pages->addButton(b, k);
        sl->addWidget(b);
    }
    sl->addStretch();
    m_pages->button(0)->setChecked(true);
    connect(m_pages, &QButtonGroup::idClicked, this, [this](int id) {
        if (id != 2) m_pickTarget = 0;
        m_stack->setCurrentIndex(id);
        if (id == 2) buildPicker();
    });
    connect(m_picker, &Viewer::pointPicked, this, [this](QVector3D pt, bool) {
        if (m_pickTarget == 1 || m_pickTarget == 2) {
            (m_pickTarget == 1 ? m_startX : m_exitX)->setValue(pt.x());
            (m_pickTarget == 1 ? m_startY : m_exitY)->setValue(pt.y());
            (m_pickTarget == 1 ? static_cast<QCheckBox *>(m_autoStart) : m_exitOn)->setChecked(m_pickTarget == 2);
            m_pickTarget = 0;
            m_picker->setHint(QString());
            refreshPicker();
            showPage(m_returnPage);
            return;
        }
        if (!m_feat || !m_pctx.features) return;
        const int k = featureAtPoint(*m_pctx.features, pt);
        for (int i = 0; i < m_feat->count(); ++i)
            if (m_feat->item(i)->data(Qt::UserRole).toInt() == k) {
                QListWidgetItem *it = m_feat->item(i);
                it->setCheckState(it->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
                m_feat->scrollToItem(it);
            }
    });

    // Alt çubuk
    auto *bottom = new QWidget;
    bottom->setObjectName(QStringLiteral("fcBottom"));
    bottom->setStyleSheet(QStringLiteral("#fcBottom{background:#000;}"
                                         "QPushButton#ok{background:#0a63d8;color:white;border:1px solid white;min-width:110px;min-height:28px;}"
                                         "QPushButton#cancel{background:#000;color:white;border:1px solid white;min-width:110px;min-height:28px;}"));
    auto *bl = new QHBoxLayout(bottom);
    bl->setContentsMargins(10, 6, 10, 6);
    auto *helpB = new QPushButton(QStringLiteral("?"));
    helpB->setFixedSize(28, 28);
    helpB->setStyleSheet(QStringLiteral("QPushButton{border-radius:14px;background:#1f5fa8;color:white;font-weight:bold;font-size:15px;border:1px solid white;}"));
    connect(helpB, &QPushButton::clicked, this, &OperationDialog::showHelp);
    auto *okB = new QPushButton(QStringLiteral("TAMAM"));
    okB->setObjectName(QStringLiteral("ok"));
    okB->setToolTip(QStringLiteral("Ayarları kaydet ve takım yolunu hesapla"));
    okB->setDefault(true);
    auto *cancelB = new QPushButton(QStringLiteral("İptal"));
    cancelB->setObjectName(QStringLiteral("cancel"));
    connect(okB, &QPushButton::clicked, this, &QDialog::accept);
    connect(cancelB, &QPushButton::clicked, this, &QDialog::reject);
    bl->addWidget(helpB);
    bl->addStretch();
    bl->addWidget(okB);
    bl->addWidget(cancelB);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    lay->addWidget(strip);
    auto *mid = new QWidget;
    auto *ml = new QVBoxLayout(mid);
    ml->setContentsMargins(8, 6, 8, 6);
    ml->addWidget(m_stack);
    lay->addWidget(mid, 1);
    lay->addWidget(bottom);
    resize(640, 760);

    // Tüm ayarlar her stratejide açık; yalnız bir onay kutusuna bağlı alanlar (updateState) soluklaşır.

    if (m_roughFamily) {
        // Strateji değişince yan paso / paso derinliği o stratejinin önerisine çekilir
        connect(m_strategy, &QComboBox::currentIndexChanged, this, [this](int i) {
            const bool toAd = i == 2;
            if (toAd && m_stepOver->value() > 20) {
                m_stepOver->setValue(10);
                m_stepDown->setValue(std::max(m_stepDown->value(), 8.0));
            } else if (!toAd && m_stepOver->value() < 20) {
                m_stepOver->setValue(40);
                m_stepDown->setValue(std::min(m_stepDown->value(), 1.0));
            }
            if (toAd) m_stockType->setCurrentIndex(0);
            if (m_op.type == OpType::AdaptiveRough || toAd) suggest();
        });
    }
    for (QComboBox *c : {m_strategy, m_stockType, m_approach, m_order, m_cutDir})
        connect(c, &QComboBox::currentIndexChanged, this, &OperationDialog::updateState);
    for (QCheckBox *c : {m_interRough, m_detectFlats, m_useStockTop, m_toModelBottom, m_smooth, m_regional, m_autoStart})
        connect(c, &QCheckBox::toggled, this, &OperationDialog::updateState);
    // Tüm alanlar açık: bir onay kutusuna bağlı alan elle değiştirilince o kutu kendiliğinden ayarlanır
    auto follow = [this](QDoubleSpinBox *sb, QCheckBox *cb, bool want) {
        connect(sb, &QDoubleSpinBox::valueChanged, this, [sb, cb, want] {
            if (sb->hasFocus() && cb->isChecked() != want) cb->setChecked(want);
        });
    };
    follow(m_minRadius, m_smooth, true);
    follow(m_interStep, m_interRough, true);
    follow(m_flatMinW, m_detectFlats, true);
    connect(m_topZ, &QDoubleSpinBox::valueChanged, this, [this](double v) {  // 0 = kütük üstü
        if (m_topZ->hasFocus()) m_useStockTop->setChecked(std::abs(v) < 5e-4);
    });
    follow(m_bottomZ, m_toModelBottom, false);
    follow(m_startX, m_autoStart, false);
    follow(m_startY, m_autoStart, false);
    connect(m_xyAllow, &QLineEdit::textChanged, this, &OperationDialog::updateState);
    connect(m_zAllow, &QLineEdit::textChanged, this, &OperationDialog::updateState);
    connect(m_stepOver, &QDoubleSpinBox::valueChanged, this, [this] {
        if (currentType() == OpType::AdaptiveRough || m_op.type == OpType::TrochoidalSlot) suggest();
    });
    connect(m_tool, &QComboBox::currentIndexChanged, this, &OperationDialog::suggest);
    connect(m_tool, &QComboBox::currentIndexChanged, this, &OperationDialog::updateState);

    // Yeni işlemde devir/ilerleme öner
    if (op.name.isEmpty()) {
        m_name->setText(op.typeName());
        suggest();
    }
    updateState();
}

void OperationDialog::fillToolCombo(QComboBox *c, int selectNumber) {
    const QSignalBlocker b(c);
    c->clear();
    int sel = 0;
    if (m_ctx.tools) {
        std::vector<const Tool *> list;
        for (const Tool &tl : m_ctx.tools->tools) list.push_back(&tl);
        std::sort(list.begin(), list.end(), [](const Tool *a, const Tool *b) { return a->number < b->number; });
        for (const Tool *tl : list) {
            if (tl->number == selectNumber) sel = c->count();
            c->addItem(toolTypeIcon(tl->type, 20), QStringLiteral("T%1  %2").arg(tl->number).arg(tl->name), tl->number);
            c->setItemData(c->count() - 1, QStringLiteral("%1, Ø%2 mm, kesme boyu %3 mm, taşma %4 mm")
                                                   .arg(toolTypeName(tl->type))
                                                   .arg(tl->diameter)
                                                   .arg(tl->fluteLength)
                                                   .arg(tl->stickout),
                           Qt::ToolTipRole);
        }
    }
    c->setCurrentIndex(sel);
}

void OperationDialog::openLibrary() {
    if (!m_ctx.tools) return;
    const bool hole = m_op.type == OpType::Drilling || m_op.type == OpType::GunDrill;
    int cur = m_tool->currentData().toInt();
    ToolCategory cat = hole ? ToolCategory::Hole : ToolCategory::Milling;
    if (const Tool *t = m_ctx.tools->find(cur)) cat = t->category();
    ToolLibraryDialog dlg(*m_ctx.tools, this, ToolLibraryDialog::Mode::Select, cat, cur);
    dlg.setMachine(m_material, m_maxRpm, 24);
    if (!m_editLib) dlg.setReadOnly(true);
    const bool ok = dlg.exec() == QDialog::Accepted;
    if (m_editLib && dlg.modified()) {
        *m_editLib = dlg.library();
        m_ctx.tools = m_editLib;
        m_libChanged = true;
        const int ref = m_refTool ? m_refTool->currentData().toInt() : 0;
        fillToolCombo(m_tool, cur);
        if (m_refTool) fillToolCombo(m_refTool, ref);
    }
    if (ok && dlg.selectedNumber() > 0) {
        const int i = m_tool->findData(dlg.selectedNumber());
        if (i >= 0) {
            if (i == m_tool->currentIndex()) suggest();
            m_tool->setCurrentIndex(i);
        }
    } else if (m_libChanged) {
        suggest();
    }
    updateState();
}

int OperationDialog::pageCount() const { return m_stack->count(); }
int OperationDialog::tabCount() const { return m_tabs->count(); }
void OperationDialog::showPage(int page, int tab) {
    if (page >= 0 && page < m_stack->count()) {
        m_stack->setCurrentIndex(page);
        m_pages->button(page)->setChecked(true);
        if (page == 2) buildPicker();
    }
    if (tab >= 0 && tab < m_tabs->count()) m_tabs->setCurrentIndex(tab);
}

OpType OperationDialog::currentType() const {
    if (!m_roughFamily) return m_strategy->currentData().isValid() ? static_cast<OpType>(m_strategy->currentData().toInt()) : m_op.type;
    if (m_strategy->currentIndex() == 2) return OpType::AdaptiveRough;
    return m_stockType->currentIndex() == 1 ? OpType::RestRough : OpType::ZLevelRough;
}

void OperationDialog::updateState() {
    const OpType t = currentType();
    const bool ad = t == OpType::AdaptiveRough, zl = t == OpType::ZLevelRough || t == OpType::RestRough;
    const bool rough = ad || zl;
    const int strat = m_roughFamily ? m_strategy->currentIndex() : 3;
    // Dalgaformu artık işlemeyi desteklemez
    if (auto *mdl = qobject_cast<QStandardItemModel *>(m_stockType->model()))
        if (QStandardItem *it = mdl->item(1)) it->setEnabled(!ad);
    setWindowTitle(opTypeNames().value(static_cast<int>(t)));

    // Takım bilgisi
    if (m_ctx.tools) {
        const int num = m_tool->currentData().toInt();
        for (const Tool &tl : m_ctx.tools->tools)
            if (tl.number == num) {
                m_toolInfo->setText(QStringLiteral("%1\nÇap %2 mm, köşe R%3, kesme boyu %4 mm, taşma %5 mm, %6 ağız")
                                        .arg(toolTypeName(tl.type))
                                        .arg(tl.diameter)
                                        .arg(tl.cornerRadius)
                                        .arg(tl.fluteLength)
                                        .arg(tl.stickout)
                                        .arg(tl.flutes));
            }
    }

    // Resimler
    const int picStrat = ad ? 2 : zl ? strat : (t == OpType::ParallelFinish ? 1 : t == OpType::Scallop || t == OpType::Pocket2D ? 0 : 3);
    m_picGeneral->setPixmap(oppic::general(picStrat, 200, 140));
    m_picDepth->setPixmap(oppic::depth(rough && m_detectFlats->isChecked(), 200, 140));
    m_picControl->setPixmap(oppic::control(m_order->currentIndex(), zl && m_regional->isChecked(), 200, 140));
    const int appr = rough ? m_approach->currentIndex() : (t == OpType::TrochoidalSlot ? 1 : t == OpType::Contour2D || t == OpType::Pocket2D ? 2 : 3);
    m_picApproach->setPixmap(oppic::approach(ad && appr == 2 ? 1 : appr, 200, 140));
}

void OperationDialog::showHelp() {
    static const char *help[] = {
        "<b>Genel</b><ul>"
        "<li>Bu penceredeki tüm ayarlar <b>tüm stratejilerde</b> takım yoluna ve G-koda yansır.</li>"
        "<li><b>Strateji</b>: aynı türden başka stratejiye geç (kabada Forma göre / Paralel / Dalgaformu).</li>"
        "<li><b>Model tipi</b>: Çizgi = seçili kapalı çizim sınırı; Yüzey = model / tüm uygun unsurlar.</li>"
        "<li><b>İşleme yönü</b>: aynı yönlü = tırmanma frezeleme. Karışık: paralel taramada zikzak.</li>"
        "<li><b>Ofset / XY / Z ofset</b>: bırakılacak pay. XY veya Z boşsa Ofset kullanılır.</li>"
        "<li><b>Tolerans</b>: hesap ızgarası. <b>Son paso % yana kayma</b>: duvarda ayrı son kontur pasosu.</li>"
        "<li><b>Ara kaba</b>: ana seviyeler arasında ara seviyeler (Z-sabit bitirmede yalnız sığ yerlerde).</li>"
        "<li><b>Açıklama</b>: G-koda yorum satırı olarak yazılır.</li>"
        "<li><b>Kütük tipi</b>: ham parça veya önceki takımın bıraktığı (yalnız artık bölge işlenir). <b>Kütük ofseti</b>: ham parçayı büyütür. "
        "<b>Önceki pay</b> paso miktarından büyükse 3D bitirmede ön pasolar eklenir.</li>"
        "<li><b>Teknoloji</b>: Malzemeye göre seçilirse devir / ilerleme önerilir.</li></ul>",
        "<b>Derinlik</b><ul>"
        "<li><b>İşlem sonunda</b>: emniyet yüksekliğine çık veya yerinde kal (delikte G98 / G99).</li>"
        "<li><b>Düzlemsel alan algıla</b>: düz tabanlara ayrıca seviye ekler; <b>minimum genişlik</b>ten küçük düzlükler atlanır.</li>"
        "<li><b>Ek kesimleri öncele</b>: bu seviyeler sıraya katılır; işaretsizse en sona kesilir.</li>"
        "<li><b>Emniyet mesafesi</b>: G00 yüksekliği (ham parça üstü). <b>Başlangıç / kesme derinliği</b>: işlenecek Z aralığı.</li>"
        "<li><b>Paso miktarı</b>, <b>pasoları eşit dağıt</b>, <b>ara dilim paso</b> (ara kaba için).</li></ul>",
        "<b>Kontrol</b><ul>"
        "<li><b>Sırala</b>: en yakına (boşta gezmeyi azaltır) veya sıralı.</li>"
        "<li><b>Köşeleri yumuşat</b> / <b>minimum yarıçap</b>: köşe yuvarlatma; yol boş tarafa kayar, parça oyulmaz.</li>"
        "<li><b>Bölgesel işle</b>: her cep tabanına kadar bitirilir, sonra diğerine geçilir.</li>"
        "<li><b>Açık cepleri kapa</b>: takım ham parça dışına çıkmadan içeriden girer.</li>"
        "<li><b>Takım kontrolü</b>: seçili unsur sınırına göre takım merkezde, içinde veya dışında; <b>offset</b> ile büyüt / küçült.</li>"
        "<li><b>Geçiş yüksekliği</b>: yakın pasolar arası geçişte kalkma. <b>Temizleme pasosu</b>: duvar pasosu bir tur daha.</li>"
        "<li><b>Alan seçimi</b>: 3D yollarda yalnız dik / yatık alanlar.</li></ul>",
        "<b>Yaklaşma</b><ul>"
        "<li><b>Yaklaşma tipi</b>: otomatik, helis, rampa, dik dalış.</li>"
        "<li><b>Maksimum dalma derinliği</b>: altındaki malzeme bundan inceyse doğrudan dalınır.</li>"
        "<li><b>Takım merkezi işler</b>: merkezden kesen takım (dik dalış uyarısı kapanır).</li>"
        "<li><b>Rampa açısı</b>, <b>helis çapı</b> (takım çapının %'si, en az / en çok).</li>"
        "<li><b>Bağlantılar</b>: otomatik, güvenlik mesafesi üstünden ya da her zaman emniyet yüksekliğinden; "
        "<b>güvenlik mesafesi</b> malzeme üstü boşluktur. <b>İlerleme hızıyla dal</b>: boş yere inişte G01.</li></ul>"};
    const int page = m_stack->currentIndex();
    QString text;
    if (page == 0) text = QString::fromUtf8(help[std::clamp(m_tabs->currentIndex(), 0, 3)]);
    else if (page == 1) text = QStringLiteral("<b>Takım</b><br>İşlemin takımı. Devir ve ilerleme Genel sekmesindedir; öner düğmesi malzemeye göre doldurur.");
    else if (page == 2) text = QStringLiteral("<b>Sınır</b><br>İşlem yalnız seçili unsurlarda / çizimlerde çalışır. Takımın sınıra göre konumu Kontrol sekmesindedir.");
    else if (page == 3) text = QStringLiteral("<b>Başlangıç noktası</b><br>Otomatik değilse kaba işleme bu noktaya en yakın yerden başlar.");
    else text = QStringLiteral("<b>Bilgi</b><br>Son hesabın özeti ve uyarıları.");
    QMessageBox::information(this, QStringLiteral("Yardım"), text);
}

void OperationDialog::suggest() {
    if (!m_ctx.tools) return;
    const int num = m_tool->currentData().toInt();
    const OpType t = currentType();
    for (const Tool &tl : m_ctx.tools->tools)
        if (tl.number == num) {
            CuttingData c = suggestCutting(tl, m_material, m_maxRpm);
            m_rpm->setValue(std::min(c.rpm, m_maxRpm));
            double feed = c.feed;
            // Küçük radyal kavramada talaş incelir: aynı talaş kalınlığı için ilerleme artırılır (en fazla 2 kat)
            if (t == OpType::AdaptiveRough || t == OpType::TrochoidalSlot) {
                const double ae = std::clamp(m_stepOver->value() / 100.0, 0.02, 0.5);
                const double k = 1.0 - 2.0 * ae;
                feed *= std::min(2.0, 1.0 / std::sqrt(std::max(1e-6, 1.0 - k * k)));
            }
            m_feed->setValue(std::round(feed));
            m_plunge->setValue(c.plungeFeed);
            if ((t == OpType::Drilling || t == OpType::GunDrill) && tl.type == ToolType::Tap && m_cycle) m_cycle->setCurrentIndex(2);
            return;
        }
}

Operation OperationDialog::result() const {
    Operation op = m_op;
    const OpType newType = currentType();
    if (newType != op.type) {
        const QString oldName = op.typeName();
        op.type = newType;
        if (m_name->text().trimmed() == oldName) const_cast<QLineEdit *>(m_name)->setText(op.typeName());
    }
    OpParams &p = op.p;
    op.name = m_name->text().trimmed().isEmpty() ? op.typeName() : m_name->text().trimmed();
    p.toolNumber = m_tool->currentData().toInt();
    p.rpm = m_rpm->value();
    p.feed = m_feed->value();
    p.plungeFeed = m_plunge->value();
    p.coolant = m_coolant->isChecked();
    p.comment = m_comment->text();
    p.modelType = m_modelLine->isChecked() ? 1 : 0;
    if (!m_roughFamily) p.stockType = m_stockType->currentIndex();
    // Genel
    if (m_roughFamily && m_strategy->currentIndex() < 2) p.roughStrategy = m_strategy->currentIndex();
    const int cd = m_cutDir->currentIndex();
    p.climb = cd != 1;
    p.cutDir = cd;
    p.allowance = m_allow->value();
    p.useXYZAllowance = !m_xyAllow->text().trimmed().isEmpty() || !m_zAllow->text().trimmed().isEmpty();
    p.xyAllowance = editVal(m_xyAllow, p.allowance);
    p.zAllowance = editVal(m_zAllow, p.allowance);
    p.resolution = m_res->value();
    p.finalStepPct = m_finalStep->value();
    p.interRough = m_interRough->isChecked();
    p.stepOverPct = m_stepOver->value();
    p.angleDeg = m_angle->value();
    p.stockOffset = m_stockOffset->value();
    p.refToolNumber = m_refTool->currentData().toInt();
    p.refAllowance = m_refAllow->value();
    // Derinlik
    p.endRetract = m_endRetract->currentIndex();
    p.detectFlats = m_detectFlats->isChecked();
    p.flatMinWidth = m_flatMinW->value();
    p.flatsFirst = m_flatsFirst->isChecked();
    p.safeZ = m_safeZ->value();
    topdepth::fromUi(p, m_topRef, m_topZ->value());
    p.bottomZ = p.topZ - m_bottomZ->value();
    p.limitBottom = !m_toModelBottom->isChecked();
    p.stepDown = m_stepDown->value();
    p.evenSteps = m_evenSteps->isChecked();
    p.interStep = m_interStep->value();
    p.zStep = m_zStep->value();
    if (m_cycle) p.cycle = static_cast<DrillCycle::Kind>(m_cycle->currentIndex());
    if (m_peck) p.peck = m_peck->value();
    if (m_dwell) p.dwell = m_dwell->value();
    // Kontrol
    p.order = m_order->currentIndex();
    p.smoothCorners = m_smooth->isChecked();
    p.contourCorner = m_contourCorner->currentIndex();
    p.chipThinning = m_chipThin->isChecked();
    p.chipThinMax = m_chipThinMax->value();
    p.minRadius = m_minRadius->value();
    p.regional = m_regional->isChecked();
    p.closeOpenPockets = m_closeOpen->isChecked();
    p.boundaryCtrl = m_boundaryCtrl->currentIndex();
    p.boundaryOffset = m_boundaryOff->value();
    if (m_slopeMode) p.slopeMode = m_slopeMode->currentIndex();
    if (m_slopeLimit) p.slopeLimitDeg = m_slopeLimit->value();
    p.linkLift = m_linkLift->value();
    p.cleanupPass = m_cleanup->isChecked();
    // Yaklaşma
    p.approach = m_approach->currentIndex();
    p.maxPlunge = m_maxPlunge->value();
    p.centerCutting = m_centerCut->isChecked();
    p.rampAngle = m_ramp->value();
    p.minHelixPct = m_minHelix->value();
    p.maxHelixPct = m_maxHelix->value();
    p.approachFromSafety = m_fromSafety->isChecked();
    p.linkMethod = m_linkMethod->currentIndex();
    p.approachDist = m_approachDist->value();
    p.plungeAtFeed = m_plungeAtFeed->isChecked();
    // Başlangıç noktası
    p.autoStart = m_autoStart->isChecked();
    p.startX = m_startX->value();
    p.startY = m_startY->value();
    p.exitMode = m_exitOn->isChecked() ? 1 : 0;
    p.exitX = m_exitX->value();
    p.exitY = m_exitY->value();
    // Stratejiye özel
    if (m_side) p.side = static_cast<ContourSide>(m_side->currentIndex());
    if (m_chamferW) p.chamferWidth = m_chamferW->value();
    if (m_chamferTip) p.chamferTipClear = m_chamferTip->value();
    if (m_slotWidth) p.slotWidth = m_slotWidth->value();
    if (m_threadDia) p.threadDia = m_threadDia->value();
    if (m_threadPitch) p.threadPitch = m_threadPitch->value();
    if (m_threadInt) p.threadInternal = m_threadInt->currentIndex() == 0;
    if (m_threadStarts) p.threadStarts = m_threadStarts->value();
    if (m_text) p.text = m_text->text();
    if (m_textFont) p.textFont = m_textFont->text();
    if (m_textHeight) p.textHeight = m_textHeight->value();
    if (m_textX) p.textX = m_textX->value();
    if (m_textY) p.textY = m_textY->value();
    if (m_textAngle) p.textAngle = m_textAngle->value();
    if (m_passes) p.passes = m_passes->value();
    if (m_insideOut) p.insideOut = m_insideOut->isChecked();
    if (m_geom) {
        p.geometry.clear();
        for (int i = 0; i < m_geom->count(); ++i)
            if (m_geom->item(i)->checkState() == Qt::Checked) p.geometry.push_back(m_geom->item(i)->data(Qt::UserRole).toInt());
    }
    if (m_feat) {
        p.features.clear();
        for (int i = 0; i < m_feat->count(); ++i)
            if (m_feat->item(i)->checkState() == Qt::Checked) p.features.push_back(m_feat->item(i)->data(Qt::UserRole).toInt());
    }
    if (m_zFromFeat) p.zFromFeatures = m_zFromFeat->isChecked();
    op.dirty = true;
    return op;
}

void OperationDialog::startPick(int target) {
    m_returnPage = m_stack->currentIndex();
    m_pickTarget = target;
    showPage(2);
    m_picker->setHint(target == 1 ? QStringLiteral("Parçaya tıklayarak başlangıç noktasını seçin (yeşil işaret: yakalama)")
                                  : QStringLiteral("Parçaya tıklayarak çıkış noktasını seçin (yeşil işaret: yakalama)"));
}

void OperationDialog::buildPicker() {
    if (!m_picker) return;
    if (!m_pickerBuilt) {
        m_pickerBuilt = true;
        if (width() < 1000) resize(1000, std::max(height(), 720));
        const double dz = m_pctx.model.valid ? m_pctx.model.max.z() : 0.0;
        if (m_pctx.mesh && !m_pctx.mesh->empty()) m_picker->setMesh(*m_pctx.mesh);
        m_picker->setStock(m_pctx.stock);
        m_picker->setSnapPoints(snapCandidates(m_pctx.mesh && !m_pctx.mesh->empty() ? m_pctx.mesh : nullptr,
                                               m_pctx.drawing && !m_pctx.drawing->empty() ? m_pctx.drawing : nullptr, dz, m_pctx.features));
        m_picker->setPickPlane(m_pctx.drawing && !m_pctx.drawing->empty(), dz);
        refreshPicker();
        m_picker->setView(Viewer::View::Iso);
    }
    if (m_pickTarget == 0) m_picker->setHint(m_feat ? QStringLiteral("Unsur seçmek için parçaya tıklayın (tekrar tıklama seçimi kaldırır)") : QString());
}

void OperationDialog::refreshPicker() {
    if (!m_picker || !m_pickerBuilt) return;
    std::vector<Viewer::Segment> segs;
    const double dz = m_pctx.model.valid ? m_pctx.model.max.z() : 0.0;
    if (m_pctx.drawing)
        for (const Polyline2D &pl : m_pctx.drawing->items) {
            const size_t n = pl.pts.size();
            for (size_t i = 0; i + 1 < n + (pl.closed ? 1 : 0); ++i) {
                const QPointF a = pl.pts[i], b = pl.pts[(i + 1) % n];
                segs.push_back({QVector3D(float(a.x()), float(a.y()), float(dz)), QVector3D(float(b.x()), float(b.y()), float(dz)), QVector3D(0.75f, 0.75f, 0.8f)});
            }
        }
    if (m_pctx.features) {
        std::vector<char> sel(m_pctx.features->size(), 0);
        if (m_feat)
            for (int i = 0; i < m_feat->count(); ++i)
                if (m_feat->item(i)->checkState() == Qt::Checked) {
                    const int k = m_feat->item(i)->data(Qt::UserRole).toInt();
                    if (k >= 0 && k < int(sel.size())) sel[size_t(k)] = 1;
                }
        for (size_t k = 0; k < m_pctx.features->size(); ++k) {
            const Feature &f = (*m_pctx.features)[k];
            if (!sel[k] && f.type == Feature::Flat) continue;
            const QVector3D col = sel[k] ? QVector3D(1.0f, 0.55f, 0.05f) : QVector3D(0.3f, 0.7f, 0.95f);
            for (size_t i = 0; i < f.boundary.size(); ++i) {
                const QPointF a = f.boundary[i], b = f.boundary[(i + 1) % f.boundary.size()];
                segs.push_back({QVector3D(float(a.x()), float(a.y()), float(f.topZ) + 0.05f), QVector3D(float(b.x()), float(b.y()), float(f.topZ) + 0.05f), col});
            }
        }
    }
    const float top = m_pctx.stock.valid ? m_pctx.stock.max.z() : float(dz);
    auto marker = [&](double x, double y, QVector3D col) {
        const QVector3D pt(float(x), float(y), top);
        segs.push_back({pt, pt + QVector3D(0, 0, 25), col});
        segs.push_back({pt - QVector3D(4, 0, 0), pt + QVector3D(4, 0, 0), col});
        segs.push_back({pt - QVector3D(0, 4, 0), pt + QVector3D(0, 4, 0), col});
    };
    if (m_autoStart && !m_autoStart->isChecked()) marker(m_startX->value(), m_startY->value(), QVector3D(0.15f, 0.8f, 0.3f));
    if (m_exitOn && m_exitOn->isChecked()) marker(m_exitX->value(), m_exitY->value(), QVector3D(0.9f, 0.25f, 0.25f));
    m_picker->setOverlay(std::move(segs));
}
