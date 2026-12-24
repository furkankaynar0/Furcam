#include "ToolEditDialog.h"

#include "CadImport.h"
#include "OpForm.h"
#include "Art.h"
#include "Theme.h"
#include <QTimer>

#include "ToolFromModel.h"
#include "ToolLibraryDialog.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
constexpr int kPicW = 230, kPicH = 190;
constexpr int kPrevW = 220, kPrevH = 380;

QFrame *hline() {
    auto *f = new QFrame;
    f->setFrameShape(QFrame::HLine);
    f->setFixedHeight(1);
    f->setStyleSheet(QStringLiteral("background: palette(mid); border: none;"));
    f->setFrameShadow(QFrame::Sunken);
    return f;
}

QLabel *rlabel(const QString &s) {
    auto *l = new QLabel(sentenceCase(s));
    l->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return l;
}

QLabel *picLabel() {
    auto *l = new QLabel;
    l->setFixedSize(kPicW, kPicH);
    l->setAlignment(Qt::AlignCenter);
    l->setStyleSheet(QStringLiteral("QLabel{background:white;border:1px solid palette(mid);border-radius:8px;}"));
    return l;
}

bool usesAngle(ToolType t) {
    switch (t) {
    case ToolType::Drill:
    case ToolType::Chamfer:
    case ToolType::Engraver:
    case ToolType::TaperMill:
    case ToolType::Dovetail:
    case ToolType::CenterDrill:
    case ToolType::Countersink: return true;
    default: return false;
    }
}
bool usesSmall(ToolType t) {
    switch (t) {
    case ToolType::Chamfer:
    case ToolType::Engraver:
    case ToolType::TaperMill:
    case ToolType::Dovetail:
    case ToolType::TSlot:
    case ToolType::Lollipop:
    case ToolType::ThreadMill:
    case ToolType::CenterDrill:
    case ToolType::Nozzle: return true;
    default: return false;
    }
}
bool usesRadius(ToolType t) {
    switch (t) {
    case ToolType::FlatEndMill:
    case ToolType::BullNose:
    case ToolType::FaceMill:
    case ToolType::SlotDrill:
    case ToolType::TSlot:
    case ToolType::TaperMill:
    case ToolType::Dovetail:
    case ToolType::Engraver:
    case ToolType::Boring: return true;
    default: return false;
    }
}
bool usesThread(ToolType t) { return t == ToolType::ThreadMill || t == ToolType::Tap; }
bool isSphere(ToolType t) { return t == ToolType::BallEndMill || t == ToolType::Lollipop || t == ToolType::Probe; }
}  // namespace

ToolEditDialog::ToolEditDialog(const Tool &tool, const ToolLibrary *lib, QWidget *parent, MaterialGroup material, int maxRpm, int atcSize)
    : QDialog(parent), m_tool(tool), m_lib(lib), m_material(material), m_maxRpm(maxRpm), m_atcSize(atcSize) {
    setWindowTitle(QStringLiteral("%1 Takımları").arg(toolCategoryName(tool.category())));
    resize(800, 520);

    m_title = new QLabel(windowTitle());
    m_title->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 20px;").arg(art::condensed()));

    m_tabs = new QTabWidget;
    QWidget *pages[6];
    const QStringList names = {QStringLiteral("Genel"),       QStringLiteral("Ölçüler"), QStringLiteral("Tutucu"),
                               QStringLiteral("Takım deposu"), QStringLiteral("Kesme değerleri"), QStringLiteral("Açılı kafa")};
    for (int i = 0; i < 6; ++i) {
        pages[i] = new QWidget;
        m_tabs->addTab(pages[i], names[i]);
    }
    buildGeneral(pages[0]);
    buildOther(pages[1]);
    buildLoading(pages[2]);
    buildAtc(pages[3]);
    m_tabs->setTabVisible(3, false);  // magazin dizilimi tutulmaz: takımları tezgahta kullanıcı yerleştirir
    buildSpindle(pages[4]);
    buildAngleHead(pages[5]);

    // Alt çubuk: solda yardım, sağda TAMAM / İptal
    auto *bar = new QFrame;
    bar->setObjectName(QStringLiteral("fcBottom"));
    bar->setStyleSheet(dialogFootStyle());
    auto *helpBtn = new QToolButton;
    helpBtn->setObjectName(QStringLiteral("help"));
    helpBtn->setText(QStringLiteral("?"));
    helpBtn->setToolTip(QStringLiteral("Yardım"));
    auto *ok = new QPushButton(QStringLiteral("TAMAM"));
    ok->setObjectName(QStringLiteral("ok"));
    ok->setDefault(true);
    auto *cancel = new QPushButton(QStringLiteral("İptal"));
    auto *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(10, 8, 10, 8);
    bl->addWidget(helpBtn);
    bl->addStretch();
    bl->addWidget(cancel);
    bl->addSpacing(8);
    bl->addWidget(ok);
    connect(helpBtn, &QToolButton::clicked, this, &ToolEditDialog::help);
    connect(ok, &QPushButton::clicked, this, &ToolEditDialog::tryAccept);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 6, 0, 0);
    auto *top = new QVBoxLayout;
    top->setContentsMargins(10, 0, 10, 6);
    top->addWidget(m_title);
    // Sağda kalıcı önizleme: takım tutucuda, her değişiklikte anında güncellenir
    auto *pv = new QFrame;
    pv->setObjectName(QStringLiteral("toolCard"));
    pv->setStyleSheet(QStringLiteral("#toolCard { background: palette(button); border: 1px solid palette(mid); border-radius: 10px; }"));
    auto *pvl = new QVBoxLayout(pv);
    pvl->setContentsMargins(6, 6, 6, 6);
    auto *pvt = new QLabel(QStringLiteral("<b>Takım ve tutucu</b>"));
    m_preview = new QLabel;
    m_preview->setFixedSize(kPrevW, kPrevH);
    m_preview->setAlignment(Qt::AlignCenter);
    m_previewInfo = new QLabel;
    m_previewInfo->setWordWrap(true);
    m_previewInfo->setFixedWidth(kPrevW);
    pvl->addWidget(pvt);
    pvl->addWidget(m_preview);
    pvl->addWidget(m_previewInfo);
    pvl->addStretch();
    auto *mid = new QHBoxLayout;
    mid->addWidget(m_tabs, 1);
    mid->addWidget(pv);
    top->addLayout(mid, 1);
    lay->addLayout(top, 1);
    lay->addWidget(bar);

    // Enter her zaman TAMAM: "Bul…" gibi düğmeler varsayılan olmasın
    for (QPushButton *b : findChildren<QPushButton *>()) b->setAutoDefault(b == ok);
    ok->setDefault(true);
    load(tool);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { updatePictures(); });
}

void ToolEditDialog::setTitle(const QString &t) {
    setWindowTitle(t);
    m_title->setText(t);
}

QDoubleSpinBox *ToolEditDialog::len(double lo, double hi) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(3);
    s->setSuffix(QStringLiteral(" mm"));
    s->setAccelerated(true);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s->setMinimumWidth(80);
    m_lengths.push_back(s);
    s->installEventFilter(this);
    connect(s, &QDoubleSpinBox::valueChanged, this, [this] {
        if (!m_loading) updatePictures();
    });
    return s;
}

double ToolEditDialog::mm(const QDoubleSpinBox *s) const { return m_inch ? s->value() * 25.4 : s->value(); }
void ToolEditDialog::setMm(QDoubleSpinBox *s, double v) { s->setValue(m_inch ? v / 25.4 : v); }

void ToolEditDialog::setUnits(bool inch) {
    if (inch == m_inch) return;
    const bool was = m_loading;
    m_loading = true;
    for (QDoubleSpinBox *s : m_lengths) {
        const double v = mm(s);
        const QSignalBlocker b(s);
        s->setDecimals(inch ? 4 : 3);
        s->setRange(s->minimum() * (inch ? 1 / 25.4 : 25.4), s->maximum() * (inch ? 1 / 25.4 : 25.4));
        s->setSuffix(inch ? QStringLiteral(" inç") : QStringLiteral(" mm"));
        s->setValue(inch ? v / 25.4 : v);
    }
    m_inch = inch;
    m_loading = was;
}

void ToolEditDialog::buildGeneral(QWidget *w) {
    auto *g = new QGridLayout;
    g->setHorizontalSpacing(10);
    m_name = new QLineEdit;
    m_name->setToolTip(QStringLiteral("Takımın kütüphanedeki adı (Takım Tanımı)."));
    auto *find = new QPushButton(QStringLiteral("Bul…"));
    find->setToolTip(QStringLiteral("Kütüphanedeki bir takımın ölçülerini bu takıma kopyala."));
    connect(find, &QPushButton::clicked, this, &ToolEditDialog::findInLibrary);
    m_mount = new QLineEdit;
    m_mount->setMinimumWidth(110);
    m_mount->setToolTip(QStringLiteral("Bağlama tanımı: takımın hangi tutucuya bağlandığı (ör. BT40 ER32)."));
    auto *fromModel = new QPushButton(QStringLiteral("Modelden al…"));
    fromModel->setToolTip(QStringLiteral("Takımın STEP, IGES ya da STL çiziminden çapı, köşeyi, uç açısını, sapı ve kesme boyunu oku."));
    connect(fromModel, &QPushButton::clicked, this, &ToolEditDialog::readFromModel);
    m_desc = new QLineEdit;
    m_number = new QSpinBox;
    m_number->setRange(1, 999);
    m_number->setToolTip(QStringLiteral("Takımın bu programdaki T numarası."));
    m_offset = new QSpinBox;
    m_offset->setRange(0, 999);
    m_offset->setSpecialValueText(QStringLiteral("= Takım No"));
    m_offset->setToolTip(QStringLiteral("Boy ofset numarası (G43 H). 0 ise takım numarası kullanılır."));
    m_group = new QLineEdit;
    m_code = new QLineEdit;
    for (QWidget *x : {static_cast<QWidget *>(m_number), static_cast<QWidget *>(m_offset)}) x->installEventFilter(this);

    int r = 0;
    g->addWidget(rlabel(QStringLiteral("Takım adı")), r, 0);
    g->addWidget(m_name, r, 1, 1, 3);
    g->addWidget(find, r, 4);
    ++r;
    g->addWidget(rlabel(QStringLiteral("Bağlama Tanımı")), r, 0);
    g->addWidget(m_mount, r, 1);
    g->addWidget(fromModel, r, 4);
    ++r;
    g->addWidget(rlabel(QStringLiteral("Açıklama")), r, 0);
    g->addWidget(m_desc, r, 1, 1, 4);
    ++r;
    // Takım numarası: programda en önemli alan, renkli kutuda
    m_numberBox = new QFrame;
    m_numberBox->setObjectName(QStringLiteral("tBox"));
    m_numberBox->setStyleSheet(QStringLiteral("#tBox { background: palette(highlight); border: none; border-radius: 10px; }"));
    auto *nb = new QGridLayout(m_numberBox);
    nb->setContentsMargins(12, 9, 12, 9);
    m_numberLabel = new QLabel(QStringLiteral("Takım No  T"));
    m_numberLabel->setStyleSheet(QStringLiteral("font-weight: bold;"));
    m_number->setStyleSheet(QStringLiteral("QSpinBox { font-size: 20px; font-weight: bold; color: palette(link); min-height: 30px; }"));
    m_number->setFixedWidth(92);
    m_offsetLabel = rlabel(QStringLiteral("Ofset"));
    m_numberNote = new QLabel;
    m_numberNote->setWordWrap(true);
    m_numberNote->hide();
    nb->addWidget(m_numberLabel, 0, 0);
    nb->addWidget(m_number, 0, 1);
    nb->addWidget(m_offsetLabel, 0, 2);
    nb->addWidget(m_offset, 0, 3);
    nb->addWidget(m_numberNote, 1, 0, 1, 5);
    nb->setColumnStretch(4, 1);
    g->addWidget(m_numberBox, r, 0, 1, 5);
    ++r;
    g->addWidget(rlabel(QStringLiteral("Grup Kodu")), r, 0);
    g->addWidget(m_group, r, 1);
    g->addWidget(rlabel(QStringLiteral("Kod No")), r, 2);
    g->addWidget(m_code, r, 3);
    ++r;
    g->addWidget(hline(), r, 0, 1, 5);
    ++r;
    // Takım tipi
    m_catGroup = new QButtonGroup(this);
    auto *radios = new QVBoxLayout;
    radios->setSpacing(1);
    for (ToolCategory c : {ToolCategory::Milling, ToolCategory::Hole, ToolCategory::Probe, ToolCategory::Additive}) {
        auto *rb = new QRadioButton(toolCategoryName(c));
        m_catGroup->addButton(rb, static_cast<int>(c));
        radios->addWidget(rb);
    }
    m_type = new QComboBox;
    m_type->setIconSize(QSize(20, 20));
    m_type->setMinimumWidth(170);
    g->addWidget(rlabel(QStringLiteral("Takım Tipi")), r, 0, Qt::AlignTop);
    g->addLayout(radios, r, 1);
    g->addWidget(rlabel(QStringLiteral("Tip")), r, 2, Qt::AlignTop);
    g->addWidget(m_type, r, 3, 1, 2, Qt::AlignTop);
    ++r;
    g->setColumnStretch(1, 1);
    g->setColumnStretch(3, 1);

    m_picGeneral = picLabel();
    auto *topRow = new QHBoxLayout;
    topRow->addLayout(g, 1);
    topRow->addSpacing(12);
    topRow->addWidget(m_picGeneral, 0, Qt::AlignTop);

    // Ölçüler
    auto *d = new QGridLayout;
    d->setHorizontalSpacing(10);
    m_dia = len(0.01, 500);
    m_rad = len(0, 250);
    m_angle = new QDoubleSpinBox;
    m_angle->setRange(0, 180);
    m_angle->setDecimals(2);
    m_angle->setSuffix(QStringLiteral("°"));
    m_angle->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_threadAngle = new QDoubleSpinBox;
    m_threadAngle->setRange(0, 180);
    m_threadAngle->setDecimals(2);
    m_threadAngle->setSuffix(QStringLiteral("°"));
    m_threadAngle->setButtonSymbols(QAbstractSpinBox::NoButtons);
    for (QWidget *x : {static_cast<QWidget *>(m_angle), static_cast<QWidget *>(m_threadAngle)}) x->installEventFilter(this);
    connect(m_angle, &QDoubleSpinBox::valueChanged, this, [this] {
        if (!m_loading) updatePictures();
    });
    connect(m_threadAngle, &QDoubleSpinBox::valueChanged, this, [this] {
        if (!m_loading) updatePictures();
    });
    m_small = len(0, 500);
    m_sphere = new QCheckBox;
    m_sphere->setToolTip(QStringLiteral("Küre takım: uç radyusu çapın yarısıdır (küre uçlu / lolipop)."));
    m_units = new QComboBox;
    m_units->addItems({QStringLiteral("Milimetre"), QStringLiteral("İnç")});
    m_feedMode = new QComboBox;
    m_feedMode->addItems({QStringLiteral("Dakikada"), QStringLiteral("Devirde")});
    m_feedMode->setToolTip(QStringLiteral("Kesme değerleri sekmesindeki varsayılan ilerlemenin birimi: mm/dk veya mm/dev."));

    d->addWidget(rlabel(QStringLiteral("Çap")), 0, 0);
    d->addWidget(m_dia, 0, 1);
    d->addWidget(rlabel(QStringLiteral("Uç Radyusu")), 0, 2);
    d->addWidget(m_rad, 0, 3);
    d->addWidget(rlabel(QStringLiteral("Açı")), 0, 4);
    d->addWidget(m_angle, 0, 5);
    d->addWidget(rlabel(QStringLiteral("Diş Açısı")), 1, 0);
    d->addWidget(m_threadAngle, 1, 1);
    d->addWidget(rlabel(QStringLiteral("Küçük Çap")), 1, 2);
    d->addWidget(m_small, 1, 3);
    d->addWidget(rlabel(QStringLiteral("Küre Takım")), 1, 4);
    d->addWidget(m_sphere, 1, 5);
    d->addWidget(rlabel(QStringLiteral("Birimler")), 2, 0);
    d->addWidget(m_units, 2, 1);
    d->addWidget(rlabel(QStringLiteral("İlerleme Tipi")), 2, 2);
    d->addWidget(m_feedMode, 2, 3);
    for (int c : {1, 3, 5}) d->setColumnStretch(c, 1);

    auto *v = new QVBoxLayout(w);
    v->addLayout(topRow);
    v->addWidget(hline());
    v->addLayout(d);
    v->addStretch();

    connect(m_catGroup, &QButtonGroup::idClicked, this, [this](int id) {
        if (m_loading) return;
        fillTypeCombo();
        const auto types = toolTypesIn(static_cast<ToolCategory>(id));
        m_type->setCurrentIndex(0);
        Q_UNUSED(types);
        setTitle(QStringLiteral("%1 Takımları").arg(toolCategoryName(static_cast<ToolCategory>(id))));
        updateEnabled();
        updatePictures();
    });
    connect(m_type, &QComboBox::currentIndexChanged, this, [this] {
        if (m_loading) return;
        const ToolType t = currentType();
        {
            const QSignalBlocker b(m_sphere);
            m_sphere->setChecked(isSphere(t));
        }
        if (isSphere(t)) setMm(m_rad, mm(m_dia) / 2.0);
        if (t == ToolType::Drill && m_angle->value() == 0) m_angle->setValue(118);
        if (t == ToolType::Chamfer && (m_angle->value() == 0 || m_angle->value() == 118)) m_angle->setValue(90);
        updateEnabled();
        updatePictures();
    });
    connect(m_sphere, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading) return;
        const ToolType t = currentType();
        if (on && !isSphere(t)) {
            const int i = m_type->findData(static_cast<int>(ToolType::BallEndMill));
            if (i >= 0) m_type->setCurrentIndex(i);
        } else if (!on && (t == ToolType::BallEndMill)) {
            const int i = m_type->findData(static_cast<int>(ToolType::BullNose));
            if (i >= 0) m_type->setCurrentIndex(i);
        }
        updateEnabled();
    });
    connect(m_dia, &QDoubleSpinBox::valueChanged, this, [this] {
        if (!m_loading && isSphere(currentType())) setMm(m_rad, mm(m_dia) / 2.0);
    });
    connect(m_units, &QComboBox::currentIndexChanged, this, [this](int i) { setUnits(i == 1); });
    connect(m_feedMode, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_feed->setSuffix(i == 1 ? QStringLiteral(" mm/dev") : QStringLiteral(" mm/dk"));
        m_feed->setDecimals(i == 1 ? 3 : 0);
    });
    connect(m_number, &QSpinBox::valueChanged, this, [this] {
        updateNumberNote();
        if (!m_loading) updatePictures();
    });
}

void ToolEditDialog::buildOther(QWidget *w) {
    auto *g = new QGridLayout;
    m_flutes = new QSpinBox;
    m_flutes->setRange(1, 40);
    m_shank = len(0.5, 100);
    m_flute = len(0.1, 500);
    m_stick = len(0.5, 600);
    m_pitch = len(0, 20);
    m_pitch->setToolTip(QStringLiteral("Diş adımı (kılavuz, diş frezesi)."));
    m_toolMat = new QComboBox;
    m_toolMat->setEditable(true);
    m_toolMat->addItems({QStringLiteral("Karbür"), QStringLiteral("Kaplamalı karbür"), QStringLiteral("HSS"), QStringLiteral("HSS-Co"),
                         QStringLiteral("Sermet"), QStringLiteral("Seramik"), QStringLiteral("PCD / Elmas"), QStringLiteral("CBN")});
    m_note = new QPlainTextEdit;
    m_note->setMaximumHeight(80);
    int r = 0;
    auto row = [&](const QString &l, QWidget *x) {
        g->addWidget(rlabel(l), r, 0);
        g->addWidget(x, r, 1);
        ++r;
    };
    row(QStringLiteral("Ağız Sayısı"), m_flutes);
    row(QStringLiteral("Sap Çapı"), m_shank);
    row(QStringLiteral("Takım Kesme Boyu"), m_flute);
    row(QStringLiteral("Max Kesme Boyu"), m_stick);
    row(QStringLiteral("Adım"), m_pitch);
    row(QStringLiteral("Takım Malzemesi"), m_toolMat);
    g->addWidget(rlabel(QStringLiteral("Not")), r, 0, Qt::AlignTop);
    g->addWidget(m_note, r, 1);
    g->setColumnStretch(1, 1);
    m_picOther = picLabel();
    auto *h = new QHBoxLayout(w);
    auto *left = new QVBoxLayout;
    left->addLayout(g);
    left->addStretch();
    h->addLayout(left, 1);
    h->addSpacing(12);
    h->addWidget(m_picOther, 0, Qt::AlignTop);
}

void ToolEditDialog::buildLoading(QWidget *w) {
    auto *g = new QGridLayout;
    m_holder = new QComboBox;
    m_holder->setEditable(true);
    m_holder->addItems({QStringLiteral("BT40 ER32"), QStringLiteral("BT40 ER16"), QStringLiteral("BT40 ER40"), QStringLiteral("BT40 Weldon"),
                        QStringLiteral("BT40 Hidrolik"), QStringLiteral("BT40 Shrink-fit"), QStringLiteral("BT40 Matkap mandreni"),
                        QStringLiteral("BT40 Kılavuz tutucu"), QStringLiteral("BT40 Kabuk frezesi")});
    m_holderMin = len(0.5, 60);
    m_holderMax = len(0.5, 60);
    m_noseDia = len(5, 200);
    m_noseLen = len(5, 300);
    m_stick2 = len(0.5, 600);
    m_gauge = new QLabel;
    int r = 0;
    auto row = [&](const QString &l, QWidget *x) {
        g->addWidget(rlabel(l), r, 0);
        g->addWidget(x, r, 1);
        ++r;
    };
    row(QStringLiteral("Tutucu"), m_holder);
    row(QStringLiteral("Pens En Küçük Sap"), m_holderMin);
    row(QStringLiteral("Pens En Büyük Sap"), m_holderMax);
    row(QStringLiteral("Somun Çapı"), m_noseDia);
    row(QStringLiteral("Tutucu Boyu"), m_noseLen);
    row(QStringLiteral("Pensten Taşma"), m_stick2);
    row(QStringLiteral("Ölçme Boyu"), m_gauge);
    g->setColumnStretch(1, 1);
    auto *note = new QLabel(QStringLiteral("Tutucu ölçüleri çarpışma kontrolünde kullanılır. Pensten taşma, Ölçüler sekmesindeki Max Kesme Boyu ile aynıdır."));
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: palette(dark);"));
    m_picLoad = picLabel();
    auto *h = new QHBoxLayout(w);
    auto *left = new QVBoxLayout;
    left->addLayout(g);
    left->addWidget(note);
    left->addStretch();
    h->addLayout(left, 1);
    h->addSpacing(12);
    h->addWidget(m_picLoad, 0, Qt::AlignTop);
    // İki taşma alanı birbirini izler
    connect(m_stick, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        const QSignalBlocker b(m_stick2);
        m_stick2->setValue(v);
    });
    connect(m_stick2, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        const QSignalBlocker b(m_stick);
        m_stick->setValue(v);
    });
    connect(m_holder, &QComboBox::currentTextChanged, this, [this](const QString &s) {
        if (m_loading) return;
        // Yaygın pens tutucuların sap aralığı
        double lo = -1, hi = -1;
        if (s.contains(QStringLiteral("ER16"))) lo = 1, hi = 10;
        else if (s.contains(QStringLiteral("ER32"))) lo = 2, hi = 20;
        else if (s.contains(QStringLiteral("ER40"))) lo = 3, hi = 26;
        if (lo > 0) {
            setMm(m_holderMin, lo);
            setMm(m_holderMax, hi);
        }
        if (m_mount->text().isEmpty() || m_mount->text().startsWith(QStringLiteral("BT40"))) m_mount->setText(s);
        updatePictures();
    });
}

void ToolEditDialog::buildAtc(QWidget *w) {
    m_pocket = new QSpinBox;
    m_pocket->setRange(0, 999);
    m_pocket->setSpecialValueText(QStringLiteral("= Takım No"));
    m_fixedPocket = new QCheckBox(QStringLiteral("Sabit cep"));
    m_fixedPocket->setToolTip(QStringLiteral("Takım hep aynı cebe döner (büyük çaplı takımlar için)."));
    m_atcInfo = new QLabel;
    m_atcInfo->setWordWrap(true);
    m_pockets = new QTableWidget(m_atcSize, 2);
    m_pockets->setHorizontalHeaderLabels({QStringLiteral("Cep"), QStringLiteral("Takım")});
    m_pockets->verticalHeader()->hide();
    m_pockets->horizontalHeader()->setStretchLastSection(true);
    m_pockets->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_pockets->setSelectionMode(QAbstractItemView::NoSelection);
    m_pockets->verticalHeader()->setDefaultSectionSize(20);
    auto *g = new QGridLayout;
    g->addWidget(rlabel(QStringLiteral("Magazin Cebi")), 0, 0);
    g->addWidget(m_pocket, 0, 1);
    g->addWidget(m_fixedPocket, 1, 1);
    g->addWidget(m_atcInfo, 2, 0, 1, 2);
    g->addWidget(m_pockets, 3, 0, 1, 2);
    g->setColumnStretch(1, 1);
    m_picAtc = picLabel();
    auto *h = new QHBoxLayout(w);
    h->addLayout(g, 1);
    h->addSpacing(12);
    h->addWidget(m_picAtc, 0, Qt::AlignTop);
    connect(m_pocket, &QSpinBox::valueChanged, this, [this] {
        if (!m_loading) updatePictures();
    });
}

void ToolEditDialog::buildSpindle(QWidget *w) {
    m_cw = new QRadioButton(QStringLiteral("Saat yönü (M3)"));
    m_ccw = new QRadioButton(QStringLiteral("Ters (M4)"));
    auto *dirs = new QVBoxLayout;
    dirs->addWidget(m_cw);
    dirs->addWidget(m_ccw);
    m_rpm = new QSpinBox;
    m_rpm->setRange(0, 60000);
    m_rpm->setSingleStep(100);
    m_rpm->setSuffix(QStringLiteral(" dev/dk"));
    m_rpm->setSpecialValueText(QStringLiteral("Otomatik (malzemeye göre)"));
    m_feed = new QDoubleSpinBox;
    m_feed->setRange(0, 50000);
    m_feed->setDecimals(0);
    m_feed->setSuffix(QStringLiteral(" mm/dk"));
    m_feed->setSpecialValueText(QStringLiteral("Otomatik"));
    m_plunge = new QDoubleSpinBox;
    m_plunge->setRange(0, 50000);
    m_plunge->setDecimals(0);
    m_plunge->setSuffix(QStringLiteral(" mm/dk"));
    m_plunge->setSpecialValueText(QStringLiteral("Otomatik"));
    m_coolant = new QComboBox;
    m_coolant->addItems({QStringLiteral("Yok"), QStringLiteral("Sıvı (M8)"), QStringLiteral("Hava"), QStringLiteral("Takım içinden")});
    auto *sug = new QPushButton(QStringLiteral("Önerilen değerleri yaz"));
    m_suggestInfo = new QLabel;
    m_suggestInfo->setWordWrap(true);
    m_suggestInfo->setStyleSheet(QStringLiteral("color: palette(dark);"));
    connect(sug, &QPushButton::clicked, this, &ToolEditDialog::suggestCuts);
    auto *g = new QGridLayout;
    int r = 0;
    g->addWidget(rlabel(QStringLiteral("Dönüş Yönü")), r, 0, Qt::AlignTop);
    g->addLayout(dirs, r++, 1);
    g->addWidget(rlabel(QStringLiteral("Devir")), r, 0);
    g->addWidget(m_rpm, r++, 1);
    g->addWidget(rlabel(QStringLiteral("İlerleme")), r, 0);
    g->addWidget(m_feed, r++, 1);
    g->addWidget(rlabel(QStringLiteral("Dalma İlerlemesi")), r, 0);
    g->addWidget(m_plunge, r++, 1);
    g->addWidget(rlabel(QStringLiteral("Soğutma")), r, 0);
    g->addWidget(m_coolant, r++, 1);
    g->addWidget(sug, r++, 1);
    g->addWidget(m_suggestInfo, r++, 0, 1, 2);
    g->setColumnStretch(1, 1);
    m_picSpindle = picLabel();
    auto *h = new QHBoxLayout(w);
    auto *left = new QVBoxLayout;
    left->addLayout(g);
    left->addStretch();
    h->addLayout(left, 1);
    h->addSpacing(12);
    h->addWidget(m_picSpindle, 0, Qt::AlignTop);
    connect(m_ccw, &QRadioButton::toggled, this, [this] {
        if (!m_loading) updatePictures();
    });
}

void ToolEditDialog::buildAngleHead(QWidget *w) {
    m_angleHead = new QCheckBox(QStringLiteral("Açılı kafa kullan"));
    m_ahAngle = new QDoubleSpinBox;
    m_ahAngle->setRange(0, 180);
    m_ahAngle->setSuffix(QStringLiteral("°"));
    m_ahOffset = len(-500, 500);
    auto *g = new QGridLayout;
    g->addWidget(m_angleHead, 0, 1);
    g->addWidget(rlabel(QStringLiteral("Açı")), 1, 0);
    g->addWidget(m_ahAngle, 1, 1);
    g->addWidget(rlabel(QStringLiteral("Kafa Ofseti")), 2, 0);
    g->addWidget(m_ahOffset, 2, 1);
    auto *note = new QLabel(QStringLiteral("Wellon VMC 1160'ta açılı kafa yok. Bilgi kütüphanede saklanır ama post açılı kafa kodu üretmez."));
    note->setWordWrap(true);
    note->setStyleSheet(QStringLiteral("color: palette(dark);"));
    g->addWidget(note, 3, 0, 1, 2);
    g->setColumnStretch(1, 1);
    m_picAngle = picLabel();
    auto *h = new QHBoxLayout(w);
    auto *left = new QVBoxLayout;
    left->addLayout(g);
    left->addStretch();
    h->addLayout(left, 1);
    h->addSpacing(12);
    h->addWidget(m_picAngle, 0, Qt::AlignTop);
    auto en = [this] {
        m_ahAngle->setEnabled(m_angleHead->isChecked());
        m_ahOffset->setEnabled(m_angleHead->isChecked());
        if (!m_loading) updatePictures();
    };
    connect(m_angleHead, &QCheckBox::toggled, this, en);
    connect(m_ahAngle, &QDoubleSpinBox::valueChanged, this, en);
}

ToolCategory ToolEditDialog::currentCategory() const {
    const int id = m_catGroup->checkedId();
    return id < 0 ? ToolCategory::Milling : static_cast<ToolCategory>(id);
}

ToolType ToolEditDialog::currentType() const {
    const QVariant v = m_type->currentData();
    return v.isValid() ? static_cast<ToolType>(v.toInt()) : ToolType::FlatEndMill;
}

void ToolEditDialog::fillTypeCombo() {
    const QSignalBlocker b(m_type);
    m_type->clear();
    for (ToolType t : toolTypesIn(currentCategory())) m_type->addItem(toolTypeIcon(t, 20), toolTypeName(t), static_cast<int>(t));
}

void ToolEditDialog::load(const Tool &t) {
    m_loading = true;
    m_units->setCurrentIndex(t.inchUnits ? 1 : 0);
    setUnits(t.inchUnits);
    m_name->setText(t.name);
    m_mount->setText(t.mountName.isEmpty() ? t.holder.name : t.mountName);
    m_desc->setText(t.description);
    m_number->setValue(t.number);
    m_offset->setValue(t.offset);
    m_group->setText(t.groupCode);
    m_code->setText(t.codeNo);
    m_catGroup->button(static_cast<int>(t.category()))->setChecked(true);
    fillTypeCombo();
    m_type->setCurrentIndex(std::max(0, m_type->findData(static_cast<int>(t.type))));
    setMm(m_dia, t.diameter);
    setMm(m_rad, t.cornerRadius);
    m_angle->setValue(t.pointAngle);
    m_threadAngle->setValue(t.threadAngle);
    setMm(m_small, t.smallDiameter);
    m_sphere->setChecked(isSphere(t.type));
    m_feedMode->setCurrentIndex(t.feedMode == FeedMode::PerRev ? 1 : 0);
    m_flutes->setValue(t.flutes);
    setMm(m_shank, t.shankDiameter);
    setMm(m_flute, t.fluteLength);
    setMm(m_stick, t.stickout);
    setMm(m_stick2, t.stickout);
    setMm(m_pitch, t.pitch);
    m_toolMat->setCurrentText(t.toolMaterial);
    m_note->setPlainText(t.note);
    m_holder->setCurrentText(t.holder.name);
    setMm(m_holderMin, t.holder.minShankDiameter);
    setMm(m_holderMax, t.holder.maxShankDiameter);
    setMm(m_noseDia, t.holder.noseDiameter);
    setMm(m_noseLen, t.holder.noseLength);
    m_pocket->setValue(t.pocket);
    m_fixedPocket->setChecked(t.fixedPocket);
    (t.spindleCCW ? m_ccw : m_cw)->setChecked(true);
    m_rpm->setValue(t.defaultRpm);
    m_feed->setSuffix(t.feedMode == FeedMode::PerRev ? QStringLiteral(" mm/dev") : QStringLiteral(" mm/dk"));
    m_feed->setDecimals(t.feedMode == FeedMode::PerRev ? 3 : 0);
    m_feed->setValue(t.defaultFeed);
    m_plunge->setValue(t.defaultPlunge);
    m_coolant->setCurrentIndex(static_cast<int>(t.coolant));
    m_angleHead->setChecked(t.angleHead);
    m_ahAngle->setValue(t.angleHeadAngle);
    setMm(m_ahOffset, t.angleHeadOffset);
    m_ahAngle->setEnabled(t.angleHead);
    m_ahOffset->setEnabled(t.angleHead);
    m_loading = false;
    setTitle(QStringLiteral("%1 Takımları").arg(toolCategoryName(t.category())));
    updateEnabled();
    updatePictures();
}

Tool ToolEditDialog::collect() const {
    Tool t = m_tool;
    t.name = m_name->text().trimmed();
    t.mountName = m_mount->text().trimmed();
    t.description = m_desc->text().trimmed();
    t.number = m_number->value();
    t.offset = m_offset->value();
    t.groupCode = m_group->text().trimmed();
    t.codeNo = m_code->text().trimmed();
    t.type = currentType();
    t.diameter = mm(m_dia);
    t.cornerRadius = isSphere(t.type) ? t.diameter / 2.0 : (m_rad->isEnabled() ? mm(m_rad) : 0.0);
    t.pointAngle = m_angle->value();
    t.threadAngle = m_threadAngle->value();
    t.smallDiameter = m_small->isEnabled() ? mm(m_small) : 0.0;
    t.inchUnits = m_inch;
    t.feedMode = m_feedMode->currentIndex() == 1 ? FeedMode::PerRev : FeedMode::PerMinute;
    t.flutes = m_flutes->value();
    t.shankDiameter = mm(m_shank);
    t.fluteLength = mm(m_flute);
    t.stickout = mm(m_stick);
    t.pitch = mm(m_pitch);
    t.toolMaterial = m_toolMat->currentText().trimmed();
    t.note = m_note->toPlainText();
    t.holder.name = m_holder->currentText().trimmed();
    t.holder.minShankDiameter = mm(m_holderMin);
    t.holder.maxShankDiameter = mm(m_holderMax);
    t.holder.noseDiameter = mm(m_noseDia);
    t.holder.noseLength = mm(m_noseLen);
    t.pocket = m_pocket->value();
    t.fixedPocket = m_fixedPocket->isChecked();
    t.spindleCCW = m_ccw->isChecked();
    t.defaultRpm = m_rpm->value();
    t.defaultFeed = m_feed->value();
    t.defaultPlunge = m_plunge->value();
    t.coolant = static_cast<Coolant>(m_coolant->currentIndex());
    t.angleHead = m_angleHead->isChecked();
    t.angleHeadAngle = m_ahAngle->value();
    t.angleHeadOffset = mm(m_ahOffset);
    return t;
}

void ToolEditDialog::updateEnabled() {
    const ToolType t = currentType();
    m_rad->setEnabled(usesRadius(t));
    m_angle->setEnabled(usesAngle(t));
    m_threadAngle->setEnabled(usesThread(t));
    m_small->setEnabled(usesSmall(t));
    m_sphere->setEnabled(toolCategory(t) == ToolCategory::Milling);
    const QSignalBlocker b(m_sphere);
    m_sphere->setChecked(isSphere(t));
    m_pitch->setEnabled(usesThread(t));
}

bool ToolEditDialog::eventFilter(QObject *o, QEvent *e) {
    if (e->type() == QEvent::FocusIn) {
        m_focusAtc = o == m_number || o == m_offset;
        ToolDim d = ToolDim::None;
        if (o == m_dia) d = ToolDim::Diameter;
        else if (o == m_rad) d = ToolDim::CornerRadius;
        else if (o == m_angle) d = ToolDim::Angle;
        else if (o == m_threadAngle) d = ToolDim::ThreadAngle;
        else if (o == m_small) d = ToolDim::SmallDiameter;
        else if (o == m_flute) d = ToolDim::FluteLength;
        else if (o == m_stick || o == m_stick2) d = ToolDim::Stickout;
        else if (o == m_shank || o == m_holderMin || o == m_holderMax) d = ToolDim::Shank;
        else if (o == m_noseDia || o == m_noseLen) d = ToolDim::Holder;
        if (d != ToolDim::None || m_focusAtc) {
            m_focusDim = d;
            updatePictures();
        }
    }
    return QDialog::eventFilter(o, e);
}

void ToolEditDialog::updatePictures() {
    if (m_loading || !m_picGeneral) return;
    const Tool t = collect();
    const int tab = m_tabs->currentIndex();
    const int pocket = t.atcPocket();
    if (m_preview) {
        m_preview->setPixmap(toolProfilePicture(t, m_focusDim, kPrevW, kPrevH, true));
        m_previewInfo->setText(QStringLiteral("%1<br>Ø%2 mm · kesme boyu %3 mm<br>Taşma %4 mm · ölçme boyu %5 mm<br>Tutucu: %6")
                                   .arg(toolTypeName(t.type).toHtmlEscaped())
                                   .arg(t.diameter, 0, 'g', 4)
                                   .arg(t.fluteLength, 0, 'g', 4)
                                   .arg(t.stickout, 0, 'g', 4)
                                   .arg(t.stickout + t.holder.noseLength, 0, 'f', 1)
                                   .arg(t.holder.name.toHtmlEscaped()));
    }
    if (tab == 0) {
        m_picGeneral->setPixmap(toolProfilePicture(t, m_focusDim, kPicW, kPicH));
    } else if (tab == 1) {
        m_picOther->setPixmap(toolProfilePicture(t, m_focusDim, kPicW, kPicH));
    } else if (tab == 2) {
        m_picLoad->setPixmap(toolProfilePicture(t, m_focusDim, kPicW, kPicH, true));
        m_gauge->setText(QStringLiteral("%1 mm  (taşma + tutucu boyu, mil burnundan uca)").arg(QString::number(t.stickout + t.holder.noseLength, 'f', 1)));
    } else if (tab == 3) {
        m_picAtc->setPixmap(atcPicture(std::min(pocket, m_atcSize), m_atcSize, kPicW, kPicH, QStringLiteral("#%1").arg(pocket)));
        for (int i = 0; i < m_atcSize; ++i) {
            QString who;
            if (m_programMode) {
                if (const auto it = m_used.find(i + 1); it != m_used.end()) who = QStringLiteral("T%1  %2").arg(it->first).arg(it->second);
            } else if (m_lib)
                for (const Tool &o : m_lib->tools)
                    if (o.atcPocket() == i + 1 && o.number != m_tool.number) who = QStringLiteral("T%1  %2").arg(o.number).arg(o.name);
            if (pocket == i + 1) who = QStringLiteral("► Bu takım") + (who.isEmpty() ? QString() : QStringLiteral("   (çakışma: %1)").arg(who));
            auto *a = new QTableWidgetItem(QString::number(i + 1));
            auto *b = new QTableWidgetItem(who);
            if (pocket == i + 1) {
                a->setBackground(QColor(210, 228, 250));
                b->setBackground(QColor(210, 228, 250));
            }
            m_pockets->setItem(i, 0, a);
            m_pockets->setItem(i, 1, b);
        }
        m_atcInfo->setText(pocket > m_atcSize
                               ? QStringLiteral("<span style='color:#c00'>Cep %1 makinede yok (%2 cep). Takım elle takılmalı.</span>").arg(pocket).arg(m_atcSize)
                               : QStringLiteral("Wellon VMC 1160 takım deposu: %1 cep. Cep boşsa takım numarası kullanılır.").arg(m_atcSize));
    } else if (tab == 4) {
        m_picSpindle->setPixmap(spindlePicture(t, kPicW, kPicH));
        const CuttingData c = suggestCutting([&] {
            Tool x = t;
            x.defaultRpm = 0;
            x.defaultFeed = 0;
            x.defaultPlunge = 0;
            return x;
        }(), m_material, m_maxRpm);
        m_suggestInfo->setText(QStringLiteral("Seçili malzemeye göre öneri: %1 dev/dk, %2 mm/dk ilerleme, %3 mm/dk dalma. İş mili sınırı %4 dev/dk.")
                                   .arg(c.rpm)
                                   .arg(c.feed)
                                   .arg(c.plungeFeed)
                                   .arg(m_maxRpm));
    } else if (tab == 5) {
        m_picAngle->setPixmap(angleHeadPicture(t.angleHeadAngle, kPicW, kPicH));
    }
}

void ToolEditDialog::suggestCuts() {
    Tool t = collect();
    t.defaultRpm = 0;
    t.defaultFeed = 0;
    t.defaultPlunge = 0;
    const CuttingData c = suggestCutting(t, m_material, m_maxRpm);
    m_rpm->setValue(c.rpm);
    m_feed->setValue(t.feedMode == FeedMode::PerRev ? c.feed / std::max(1, c.rpm) : c.feed);
    m_plunge->setValue(c.plungeFeed);
}

void ToolEditDialog::findInLibrary() {
    if (!m_lib) return;
    ToolLibraryDialog dlg(*m_lib, this, ToolLibraryDialog::Mode::Select, currentCategory());
    dlg.setReadOnly(true);
    if (dlg.exec() != QDialog::Accepted) return;
    const Tool *src = m_lib->find(dlg.selectedNumber());
    if (!src) return;
    Tool t = *src;
    // Numara, ofset ve cep bu takımda kalır; geometri ve tanımlar kopyalanır
    const Tool cur = collect();
    t.number = cur.number;
    t.offset = cur.offset;
    t.pocket = cur.pocket;
    load(t);
}

void ToolEditDialog::readFromModel() {
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Takım çizimi"), QString(), QStringLiteral("Takım çizimi (*.step *.stp *.igs *.iges *.stl)"));
    if (path.isEmpty()) return;
    Mesh mesh;
    QString err;
    toolmodel::Result r;
    const bool ok = (cadimport::isCadFile(path) ? cadimport::load(path, mesh, 0.01, &err) : mesh.loadStl(path, &err)) && toolmodel::read(mesh, r, &err);
    if (!ok) {
        QMessageBox::warning(this, QStringLiteral("Modelden al"), err.isEmpty() ? QStringLiteral("Dosya okunamadı.") : err);
        return;
    }
    Tool t = collect();
    const QStringList found = toolmodel::apply(r, t);
    if (t.name.isEmpty()) t.name = QFileInfo(path).completeBaseName();
    load(t);
    QMessageBox::information(this, QStringLiteral("Modelden al"), QStringLiteral("Çizimden okunanlar:\n• ") + found.join(QStringLiteral("\n• ")));
}

void ToolEditDialog::help() {
    QMessageBox::information(
        this, QStringLiteral("Takım düzenleme"),
        QStringLiteral("<b>Genel</b>: takımın adı, numarası (T), boy ofseti (H), tipi ve kesici ölçüleri. Bir alana tıklayınca sağdaki resimde o ölçü kırmızı gösterilir.<br>"
                       "<b>Ölçüler</b>: ağız sayısı, sap çapı, kesme boyları, diş adımı.<br>"
                       "<b>Tutucu</b>: tutucu (BT40 ER32) ve taşma; çarpışma kontrolü bunları kullanır.<br>"
                       "<b>Kesme değerleri</b>: dönüş yönü, takıma özel devir/ilerleme ve soğutma. Boş bırakılırsa malzemeye göre önerilir.<br>"
                       "<b>Açılı Kafa</b>: yalnız bilgi amaçlı."));
}

void ToolEditDialog::tryAccept() {
    const Tool t = collect();
    if (m_programMode) {
        if (t.number <= 0) {
            QMessageBox::information(this, QStringLiteral("Takım No"), QStringLiteral("Takım No yazın: bu takımın programdaki T numarası."));
            focusNumber();
            return;
        }
        if (const auto it = m_used.find(t.number); it != m_used.end())
            if (QMessageBox::question(this, QStringLiteral("Takım No"),
                                      m_currentNumber > 0
                                          ? QStringLiteral("T%1 bu programda \"%2\" takımında.\nİki takımın numaraları takas edilsin mi? (\"%2\" T%3 olur)").arg(t.number).arg(it->second).arg(m_currentNumber)
                                          : QStringLiteral("T%1 bu programda \"%2\" takımında.\nOnun yerine bu takım konsun mu?").arg(t.number).arg(it->second)) != QMessageBox::Yes) {
                focusNumber();
                return;
            }
    }
    QStringList errs = t.validate();
    if (m_extraCheck) errs << m_extraCheck(t);
    if (!errs.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Geçersiz takım"), errs.join('\n'));
        return;
    }
    const QStringList warns = t.warnings(m_atcSize, m_maxRpm);
    if (!warns.isEmpty() &&
        QMessageBox::question(this, QStringLiteral("Uyarı"), warns.join('\n') + QStringLiteral("\n\nYine de kaydedilsin mi?")) != QMessageBox::Yes)
        return;
    m_tool = t;
    accept();
}

void ToolEditDialog::setDepotMode() {
    m_depotMode = true;
    for (QWidget *x : {static_cast<QWidget *>(m_numberLabel), static_cast<QWidget *>(m_number), static_cast<QWidget *>(m_offsetLabel), static_cast<QWidget *>(m_offset)}) x->hide();
    updatePictures();
}

void ToolEditDialog::setProgramMode(const std::map<int, QString> &used, int current) {
    m_currentNumber = current;
    m_programMode = true;
    m_used = used;
    m_number->setRange(0, 999);
    m_number->setSpecialValueText(QStringLiteral(" "));  // boş görünür: numarayı kullanıcı verir
    m_number->setValue(current);
    if (current <= 0) m_offset->setValue(0);
    m_pocket->setValue(0);
    m_numberNote->show();
    updateNumberNote();
    updatePictures();
    focusNumber();
}

void ToolEditDialog::updateNumberNote() {
    if (!m_programMode) return;
    const int n = m_number->value();
    const auto it = m_used.find(n);
    QString list;
    for (const auto &kv : m_used) list += (list.isEmpty() ? QString() : QStringLiteral(", ")) + QStringLiteral("T%1").arg(kv.first);
    if (n <= 0)
        m_numberNote->setText(QStringLiteral("<span style='color:#b04a00'>Takım No yazın.</span>") +
                              (list.isEmpty() ? QString() : QStringLiteral(" Programda kullanılan: %1").arg(list)));
    else if (it != m_used.end())
        m_numberNote->setText(QStringLiteral("<span style='color:#b04a00'><b>T%1 kullanılıyor:</b> %2</span>").arg(n).arg(it->second.toHtmlEscaped()));
    else if (n == m_currentNumber)
        m_numberNote->setText(QStringLiteral("Takımın şu anki numarası."));
    else
        m_numberNote->setText(QStringLiteral("<span style='color:#1d7a3a'>T%1 bu programda boş.</span>").arg(n));
}

void ToolEditDialog::focusNumber() {
    m_tabs->setCurrentIndex(0);
    QTimer::singleShot(0, this, [this] {
        m_number->setFocus(Qt::OtherFocusReason);
        m_number->selectAll();
    });
}
