// Ayar paneli (EdgeCAM düzeni): Oturum (ortam, tezgah tipi, malzeme), Ayar (parça; sıfırlama, taşı, döndür),
// Kütük payları ve en altta bileşen listesi. Resimler programın kendi çizimidir (RibbonIcons, Pictograms).
#include "MainWindow.h"
#include "Art.h"
#include "Pictograms.h"
#include "RibbonIcons.h"
#include "Viewer.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMatrix4x4>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>

namespace {
// Koyu gri başlık çubuğu: açılır/kapanır ok + simge + büyük başlık. Gövdeyi gizleyip gösterir.
QWidget *section(Cmd icon, const QString &title, QWidget *body) {
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 6);
    v->setSpacing(0);
    auto *head = new QToolButton;
    head->setCheckable(true);
    head->setChecked(true);
    head->setText(QStringLiteral("  ") + title);
    head->setIcon(cmdIcon(icon));
    head->setIconSize(QSize(19, 19));
    head->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    head->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    head->setProperty("sectionHead", true);
    auto *arrow = new QLabel;
    auto turn = [arrow](bool open) { arrow->setPixmap(art::line(open ? QStringLiteral("chevron-down") : QStringLiteral("chevron-right"), QColor(0x7A8A96)).pixmap(QSize(16, 16), arrow->devicePixelRatioF())); };
    turn(true);
    arrow->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *hl = new QHBoxLayout(head);
    hl->setContentsMargins(0, 0, 8, 0);
    hl->addStretch(1);
    hl->addWidget(arrow);
    head->setMinimumHeight(36);
    body->setObjectName(QStringLiteral("sectionBody"));
    QObject::connect(head, &QToolButton::toggled, body, [body, turn](bool on) {
        body->setVisible(on);
        turn(on);
    });
    v->addWidget(head);
    v->addWidget(body);
    return w;
}

// Mavi "?" yardım simgesi: üzerine gelince açıklama
QLabel *helpMark(const QString &tip) {
    auto *l = new QLabel;
    l->setPixmap(art::line(QStringLiteral("circle-help")).pixmap(16, 16));
    l->setToolTip(tip);
    return l;
}

QLabel *bold(const QString &t) {
    auto *l = new QLabel(t);
    l->setStyleSheet(QStringLiteral("font-weight: 600;"));
    return l;
}

// Büyük yuvarlak simgeli düğme + yanında yazı (Nokta Seç, Dönme Merkezini Seç)
QToolButton *roundAction(Cmd icon, const QString &text) {
    auto *b = new QToolButton;
    b->setIcon(cmdIcon(icon));
    b->setIconSize(QSize(20, 20));
    b->setText(QStringLiteral(" ") + text);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setAutoRaise(true);
    return b;
}

QLabel *picture(const QPixmap &pm, const QString &tip) {
    auto *l = new QLabel;
    l->setPixmap(pm);
    l->setToolTip(tip);
    l->setAlignment(Qt::AlignCenter);
    return l;
}

QFrame *hline() {
    auto *f = new QFrame;
    f->setFrameShape(QFrame::HLine);
    f->setStyleSheet(QStringLiteral("color: palette(dark);"));
    return f;
}
}  // namespace

QWidget *MainWindow::buildAyarWidget() {
    auto *panel = new QWidget;
    panel->setStyleSheet(QStringLiteral("QWidget#ayarPanel { background: palette(button); }"));
    panel->setObjectName(QStringLiteral("ayarPanel"));
    auto *lay = new QVBoxLayout(panel);
    lay->setContentsMargins(4, 4, 4, 4);
    lay->setSpacing(4);

    // ================= Oturum =================
    auto *ses = new QWidget;
    auto *sf = new QFormLayout(ses);
    sf->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sf->setContentsMargins(14, 10, 14, 10);
    sf->setVerticalSpacing(10);
    {
        auto *env = new QWidget;
        auto *el = new QVBoxLayout(env);
        el->setContentsMargins(0, 0, 0, 0);
        el->setSpacing(2);
        el->addWidget(new QLabel(QStringLiteral("Frezeleme")));
        sf->addRow(bold(QStringLiteral("Ortam")), env);
    }
    {
        auto *mt = new QLabel(QStringLiteral("Frezeleme · 3 eksen dikey işleme merkezi"));
        mt->setWordWrap(true);
        sf->addRow(bold(QStringLiteral("Tezgah Tipi")), mt);
    }
    m_materialCombo = new QComboBox;
    m_materialCombo->addItems(materialNames());
    m_materialCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_materialCombo->setMinimumContentsLength(12);
    m_materialCombo->setCurrentIndex(static_cast<int>(m_material));
    connect(m_materialCombo, &QComboBox::currentIndexChanged, this, [this](int i) { m_material = static_cast<MaterialGroup>(i); });
    sf->addRow(bold(QStringLiteral("Malzeme")), m_materialCombo);
    m_maxRpm = QSettings().value(QStringLiteral("machine/maxRpm"), m_maxRpm).toInt();
    m_maxRpmSpin = new QSpinBox;
    m_maxRpmSpin->setRange(1000, 30000);
    m_maxRpmSpin->setSingleStep(500);
    m_maxRpmSpin->setValue(m_maxRpm);
    m_maxRpmSpin->setSuffix(QStringLiteral(" dev/dk"));
    m_maxRpmSpin->setToolTip(QStringLiteral("Wellon VMC 1160 iş mili en yüksek devri. Makinenizin etiketine göre düzeltin."));
    connect(m_maxRpmSpin, &QSpinBox::valueChanged, this, [this](int v) {
        m_maxRpm = v;
        QSettings().setValue(QStringLiteral("machine/maxRpm"), v);
    });
    sf->addRow(bold(QStringLiteral("İş Mili Sınırı")), m_maxRpmSpin);
    lay->addWidget(section(Cmd::Session, QStringLiteral("Oturum"), ses));

    // ================= Ayar =================
    auto *ayar = new QWidget;
    auto *al = new QVBoxLayout(ayar);
    al->setContentsMargins(0, 0, 0, 6);
    al->setSpacing(4);
    {
        // "Parça" satırı: mavi başlık + sağda kısayollar
        auto *row = new QWidget;
        row->setStyleSheet(QStringLiteral("background: palette(alternate-base);"));
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(8, 3, 6, 3);
        auto *ic = new QLabel;
        ic->setPixmap(cmdIcon(Cmd::Part).pixmap(18, 18));
        rl->addWidget(ic);
        auto *t = new QLabel(QStringLiteral("Parça"));
        t->setStyleSheet(QStringLiteral("color: palette(link); font-weight: 600;"));
        rl->addWidget(t, 1);
        rl->addWidget(helpMark(QStringLiteral("Parça ve kütük konumu: sıfır noktası (G54), taşıma ve döndürme")));
        al->addWidget(row);
    }

    // ---- Sıfırlama ----
    {
        auto *head = new QHBoxLayout;
        head->setContentsMargins(10, 6, 10, 0);
        head->addWidget(bold(QStringLiteral("Sıfırlama")));
        head->addWidget(helpMark(QStringLiteral("G54 iş sıfırı. XY ızgarasında kütüğün / parçanın köşesini veya ortasını, Z sütununda üst / orta / alt seviyeyi seçin.\n"
                                                "Seçili düğmede sıfır işareti görünür.")));
        head->addStretch(1);
        auto *pl = new QLabel;
        pl->setPixmap(cmdIcon(Cmd::Origin).pixmap(22, 22));
        head->addWidget(pl);
        al->addLayout(head);
    }
    {
        auto *g = new QGridLayout;
        g->setContentsMargins(18, 0, 10, 0);
        g->setHorizontalSpacing(4);
        g->setVerticalSpacing(2);
        g->addWidget(new QLabel(QStringLiteral("XY")), 0, 0, 1, 3, Qt::AlignCenter);
        g->addWidget(new QLabel(QStringLiteral("Z")), 0, 4, Qt::AlignCenter);
        g->addWidget(new QLabel(QStringLiteral("Sıfırlama")), 0, 6);
        const QIcon oi = originRadioIcon();
        auto mk = [&](const QString &tip) {
            auto *b = new QToolButton;
            b->setCheckable(true);
            b->setAutoRaise(true);
            b->setIcon(oi);
            b->setIconSize(QSize(20, 20));
            b->setToolTip(tip);
            b->setStyleSheet(QStringLiteral("QToolButton { border: none; padding: 1px; } QToolButton:hover { background: palette(highlight); border-radius: 10px; }"));
            return b;
        };
        auto *xyGroup = new QButtonGroup(this);
        const char *xs[3] = {"sol (X min)", "orta", "sağ (X maks)"}, *ys[3] = {"arka (Y maks)", "orta", "ön (Y min)"};
        for (int row = 0; row < 3; ++row)
            for (int col = 0; col < 3; ++col) {
                auto *b = mk(QStringLiteral("X %1 · Y %2").arg(QString::fromUtf8(xs[col]), QString::fromUtf8(ys[row])));
                xyGroup->addButton(b);
                g->addWidget(b, 1 + row, col);
                m_gridXY.push_back(b);
            }
        g->setColumnMinimumWidth(3, 14);
        auto *zGroup = new QButtonGroup(this);
        const char *zNames[3] = {"Z üst", "Z orta", "Z alt"};
        for (int k = 0; k < 3; ++k) {
            auto *b = mk(QString::fromUtf8(zNames[k]));
            zGroup->addButton(b);
            g->addWidget(b, 1 + k, 4);
            m_gridZ.push_back(b);
        }
        g->setColumnMinimumWidth(5, 14);
        m_refStock = new QRadioButton(QStringLiteral("Kütük"));
        m_refPartBtn = new QRadioButton(QStringLiteral("Parça"));
        m_refStock->setChecked(true);
        m_refStock->setToolTip(QStringLiteral("Sıfır, ham parçanın (kütüğün) köşe/yüzeyine göre"));
        m_refPartBtn->setToolTip(QStringLiteral("Sıfır, modelin (parçanın) köşe/yüzeyine göre"));
        g->addWidget(m_refStock, 1, 6);
        g->addWidget(m_refPartBtn, 2, 6);
        g->setColumnStretch(7, 1);
        al->addLayout(g);
        m_gridXY[4]->setChecked(true);  // orta
        m_gridZ[0]->setChecked(true);   // üst
        for (auto *b : m_gridXY) connect(b, &QAbstractButton::toggled, this, [this](bool on) { if (on) { m_stock.useCustom = false; onStockChanged(); } });
        for (auto *b : m_gridZ) connect(b, &QAbstractButton::toggled, this, [this](bool on) { if (on) { m_stock.useCustom = false; onStockChanged(); } });
        connect(m_refPartBtn, &QRadioButton::toggled, this, [this](bool) { m_stock.useCustom = false; onStockChanged(); });
    }
    {
        auto *pickZero = roundAction(Cmd::PickPoint, QStringLiteral("Nokta Seç"));
        pickZero->setToolTip(QStringLiteral("Sıfır noktasını 3D modelde tıklayarak seçin"));
        connect(pickZero, &QToolButton::clicked, this, [this] {
            m_pickMode = 1;
            statusBar()->showMessage(QStringLiteral("Sıfır noktası için 3D modelde bir noktaya tıklayın."));
        });
        auto *h = new QHBoxLayout;
        h->setContentsMargins(12, 2, 0, 2);
        h->addWidget(pickZero);
        h->addStretch(1);
        al->addLayout(h);
    }
    al->addWidget(hline());

    // ---- Taşı / Döndür: solda büyük resim, sağda seçenekler, altta eksen düğmeleri ----
    const char *axisNames[3] = {"X", "Y", "Z"};
    auto transformBlock = [&](const QString &title, const QString &help, Cmd icon, QCheckBox *&part, QCheckBox *&stock,
                              QCheckBox *&fix, QDoubleSpinBox *&val, bool rotate) {
        auto *head = new QHBoxLayout;
        head->setContentsMargins(10, 4, 10, 0);
        head->addWidget(bold(title));
        head->addWidget(helpMark(help));
        head->addStretch(1);
        al->addLayout(head);
        auto *g = new QGridLayout;
        g->setContentsMargins(10, 0, 10, 0);
        g->addWidget(picture(cmdIcon(icon).pixmap(64, 64), help), 0, 0, 4, 1);
        g->addWidget(new QLabel(QStringLiteral("Taşı")), 0, 1);
        part = new QCheckBox(QStringLiteral("Parça"));
        stock = new QCheckBox(QStringLiteral("Kütük"));
        fix = new QCheckBox(QStringLiteral("Fikstür"));
        fix->setToolTip(rotate ? QStringLiteral("Mengeneyi de çevir (yalnız Z ekseninde 90 derece)")
                               : QStringLiteral("Mengeneyi de kaydır: çene boyunca ya da yukarı aşağı"));
        part->setChecked(true);
        stock->setChecked(true);
        if (!rotate) {  // mengene normalde kütükle birlikte gider
            fix->setChecked(true);
            connect(stock, &QCheckBox::toggled, fix, &QCheckBox::setChecked);
        }
        g->addWidget(part, 1, 1);
        g->addWidget(stock, 2, 1);
        g->addWidget(fix, 3, 1);
        val = new QDoubleSpinBox;
        if (rotate) {
            val->setRange(0.01, 360);
            val->setValue(90);
            val->setSuffix(QStringLiteral(" derece"));
        } else {
            val->setRange(0.001, 5000);
            val->setDecimals(3);
            val->setValue(1);
            val->setSuffix(QStringLiteral(" mm"));
        }
        g->addWidget(val, 1, 2);
        g->setColumnStretch(3, 1);
        al->addLayout(g);
        auto *axes = new QGridLayout;
        axes->setContentsMargins(10, 2, 10, 2);
        axes->setSpacing(3);
        for (int a = 0; a < 3; ++a)
            for (int k = 0; k < 2; ++k) {
                const int sgn = rotate ? (k == 0 ? 1 : -1) : (k == 0 ? -1 : 1);
                const QString name = QString::fromUtf8(axisNames[a]);
                auto *b = new QPushButton(rotate ? name + (sgn > 0 ? QStringLiteral(" ⟲") : QStringLiteral(" ⟳"))
                                                 : name + (sgn < 0 ? QStringLiteral("−") : QStringLiteral("+")));
                const QColor axisCol = a == 0 ? QColor(206, 52, 46) : a == 1 ? QColor(58, 150, 70) : QColor(31, 95, 168);
                b->setStyleSheet(QStringLiteral("QPushButton { color: %1; font-weight: 700; padding: 3px; }").arg(axisCol.name()));
                b->setMinimumWidth(36);
                b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
                if (rotate) {
                    b->setToolTip(QStringLiteral("%1 ekseni etrafında döndür").arg(name));
                    connect(b, &QPushButton::clicked, this, [this, a, sgn] {
                        rotateSetup(a, sgn * m_rotAngle->value(), m_rotPart->isChecked(), m_rotStock->isChecked());
                        if (m_rotFix->isChecked()) turnFixture(a == 2 ? m_rotAngle->value() : 0);
                    });
                } else {
                    b->setToolTip(QStringLiteral("%1 yönünde %2").arg(name, sgn < 0 ? QStringLiteral("eksi") : QStringLiteral("artı")));
                    connect(b, &QPushButton::clicked, this, [this, a, sgn] {
                        QVector3D d;
                        d[a] = float(sgn * m_moveStep->value());
                        moveSetup(d, m_movePart->isChecked(), m_moveStock->isChecked(), m_moveFix->isChecked());
                    });
                }
                axes->addWidget(b, k, a);
            }
        al->addLayout(axes);
    };
    transformBlock(QStringLiteral("Taşı"), QStringLiteral("Parçayı ve/veya kütüğü eksenler boyunca kaydırır"), Cmd::Move, m_movePart,
                   m_moveStock, m_moveFix, m_moveStep, false);
    transformBlock(QStringLiteral("Döndür"), QStringLiteral("Parçayı ve/veya kütüğü seçili eksen etrafında döndürür"), Cmd::Rotate, m_rotPart,
                   m_rotStock, m_rotFix, m_rotAngle, true);
    {
        auto *pickC = roundAction(Cmd::RotCenter, QStringLiteral("Dönme Merkezini Seç"));
        pickC->setToolTip(QStringLiteral("Varsayılan dönme merkezi parçanın ortasıdır"));
        connect(pickC, &QToolButton::clicked, this, [this] {
            m_pickMode = 2;
            statusBar()->showMessage(QStringLiteral("Dönme merkezi için 3D modelde bir noktaya tıklayın (varsayılan: parça merkezi)."));
        });
        auto *h = new QHBoxLayout;
        h->setContentsMargins(12, 2, 0, 2);
        h->addWidget(pickC);
        h->addStretch(1);
        al->addLayout(h);
    }
    lay->addWidget(section(Cmd::Setup, QStringLiteral("Ayar"), ayar));

    // ================= Kütük =================
    auto *stockW = new QWidget;
    auto *form = new QFormLayout(stockW);
    form->setContentsMargins(14, 8, 14, 8);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto spin = [this](double v) {
        auto *s = new QDoubleSpinBox;
        s->setRange(0, 500);
        s->setDecimals(2);
        s->setSingleStep(0.5);
        s->setSuffix(QStringLiteral(" mm"));
        s->setValue(v);
        connect(s, &QDoubleSpinBox::valueChanged, this, &MainWindow::onStockOffsetEdited);
        return s;
    };
    m_offXY = spin(m_stock.offsetXY);
    m_offTop = spin(m_stock.offsetTop);
    m_offBottom = spin(m_stock.offsetBottom);
    m_dxfThickness = spin(20);
    m_dxfThickness->setToolTip(QStringLiteral("3D model yokken DXF çizimi için parça kalınlığı. Çizim Z = kalınlık seviyesine yerleşir."));
    form->addRow(picture(cmdIcon(Cmd::Stock).pixmap(48, 48), QStringLiteral("Kütük = parça + paylar")),
                 new QLabel(QStringLiteral("Kütük, parçanın etrafına\nverilen paylarla oluşur.")));
    m_stockShape = new QComboBox;
    m_stockShape->addItems({QStringLiteral("Dörtgen"), QStringLiteral("Silindir")});
    m_stockShape->setToolTip(QStringLiteral("Silindir: ekseni Z, parçanın XY merkezinde. Çap 0 ise parçanın köşegeni + 2 x XY payı."));
    m_stockDia = new QDoubleSpinBox;
    m_stockDia->setRange(0, 2000);
    m_stockDia->setDecimals(2);
    m_stockDia->setSuffix(QStringLiteral(" mm"));
    m_stockDia->setSpecialValueText(QStringLiteral("Otomatik"));
    m_stockDia->setEnabled(false);
    connect(m_stockDia, &QDoubleSpinBox::valueChanged, this, &MainWindow::onStockOffsetEdited);
    m_stockInner = new QDoubleSpinBox;
    m_stockInner->setRange(0, 2000);
    m_stockInner->setDecimals(2);
    m_stockInner->setSuffix(QStringLiteral(" mm"));
    m_stockInner->setSpecialValueText(QStringLiteral("Dolu"));
    m_stockInner->setToolTip(QStringLiteral("Boru kütük: silindirin iç çapı. 0 = dolu silindir. Simülasyon ve hava kesim kontrolü bunu kullanır."));
    m_stockInner->setEnabled(false);
    connect(m_stockInner, &QDoubleSpinBox::valueChanged, this, &MainWindow::onStockOffsetEdited);
    connect(m_stockShape, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_stockDia->setEnabled(i == 1);
        m_stockInner->setEnabled(i == 1);
        onStockOffsetEdited();
    });
    form->addRow(bold(QStringLiteral("Şekil")), m_stockShape);
    form->addRow(bold(QStringLiteral("Çap (silindir)")), m_stockDia);
    form->addRow(bold(QStringLiteral("İç çap (boru)")), m_stockInner);
    m_bodyInfo = new QLabel;
    m_bodyInfo->setWordWrap(true);
    m_bodyFile = new QPushButton(QStringLiteral("Dosyadan…"));
    m_bodyFile->setToolTip(QStringLiteral("Döküm ya da kaba kesilmiş parça: STL veya STEP dosyası kütük olur.\nHesap ve simülasyon kutudan değil, bu biçimden başlar."));
    m_bodyPrev = new QPushButton(QStringLiteral("Önceki bağlamadan"));
    m_bodyPrev->setToolTip(QStringLiteral("Önceki bağlamanın simülasyonu yapılır, ondan kalan parça bu bağlamanın kütüğü olur."));
    m_bodyClear = new QPushButton(QStringLiteral("Kaldır"));
    m_bodyClear->setToolTip(QStringLiteral("Kütük yeniden kutu ya da silindir olur"));
    connect(m_bodyFile, &QPushButton::clicked, this, &MainWindow::loadStockBody);
    connect(m_bodyPrev, &QPushButton::clicked, this, [this] { stockFromPrevious(); });
    connect(m_bodyClear, &QPushButton::clicked, this, [this] {
        m_stock.clearBody();
        onStockChanged();
    });
    auto *bodyBox = new QWidget;
    auto *bv = new QVBoxLayout(bodyBox);
    bv->setContentsMargins(0, 0, 0, 0);
    bv->setSpacing(4);
    bv->addWidget(m_bodyInfo);
    bv->addWidget(m_bodyFile);
    bv->addWidget(m_bodyPrev);
    bv->addWidget(m_bodyClear);
    form->addRow(bold(QStringLiteral("Gerçek kütük")), bodyBox);
    form->addRow(bold(QStringLiteral("X/Y payı (her yana)")), m_offXY);
    form->addRow(bold(QStringLiteral("Üst pay")), m_offTop);
    form->addRow(bold(QStringLiteral("Alt pay")), m_offBottom);
    form->addRow(bold(QStringLiteral("Kalınlık (yalnız DXF)")), m_dxfThickness);
    m_showStock = new QCheckBox(QStringLiteral("Kütüğü göster"));
    m_showStock->setChecked(true);
    connect(m_showStock, &QCheckBox::toggled, m_viewer, &Viewer::setStockVisible);
    form->addRow(m_showStock);
    // 4. eksen (A): X'e paralel döner eksen
    m_rotary = new QCheckBox(QStringLiteral("4. eksen döner tabla (A, X etrafında)"));
    m_rotary->setToolTip(QStringLiteral("İşleme > 4 Eksen: döner kaba, döner bitirme, çok yüzlü (3+1), silindire sarma. Posta A ekseni yazılır.\n"
                                        "G54 Y0 Z0 otomatik olarak döner eksenin merkezine alınır (X seçilen sıfırdan)."));
    m_rotAuto = new QCheckBox(QStringLiteral("Eksen merkezi = parça merkezi (Y, Z)"));
    m_rotAuto->setChecked(true);
    m_rotY = new QDoubleSpinBox;
    m_rotZ = new QDoubleSpinBox;
    for (QDoubleSpinBox *b : {m_rotY, m_rotZ}) {
        b->setRange(-5000, 5000);
        b->setDecimals(3);
        b->setSuffix(QStringLiteral(" mm"));
        b->setEnabled(false);
        connect(b, &QDoubleSpinBox::valueChanged, this, &MainWindow::onStockOffsetEdited);
    }
    auto syncRot = [this] {
        m_rotAuto->setEnabled(m_rotary->isChecked());
        m_rotY->setEnabled(m_rotary->isChecked() && !m_rotAuto->isChecked());
        m_rotZ->setEnabled(m_rotary->isChecked() && !m_rotAuto->isChecked());
    };
    connect(m_rotary, &QCheckBox::toggled, this, [this, syncRot] { syncRot(); onStockOffsetEdited(); });
    connect(m_rotAuto, &QCheckBox::toggled, this, [this, syncRot] { syncRot(); onStockOffsetEdited(); });
    syncRot();
    form->addRow(m_rotary);
    form->addRow(m_rotAuto);
    form->addRow(bold(QStringLiteral("Eksen Y / Z (model)")), [&] {
        auto *w2 = new QWidget;
        auto *h2 = new QHBoxLayout(w2);
        h2->setContentsMargins(0, 0, 0, 0);
        h2->addWidget(m_rotY);
        h2->addWidget(m_rotZ);
        return w2;
    }());
    m_stockSection = section(Cmd::StockSetup, QStringLiteral("Kütük"), stockW);
    lay->addWidget(m_stockSection);

    // ================= Bileşenler =================
    m_compTree = new QTreeWidget;
    m_compTree->setHeaderHidden(true);
    m_compTree->setRootIsDecorated(false);
    m_compTree->setIconSize(QSize(18, 18));
    m_compTree->setMinimumHeight(90);
    m_compTree->setStyleSheet(QStringLiteral("QTreeWidget { border: 1px solid palette(mid); color: palette(link); }"));
    lay->addWidget(m_compTree);
    lay->addStretch(1);
    return panel;
}

void MainWindow::refreshComponents() {
    if (!m_compTree) return;
    m_compTree->clear();
    auto add = [this](Cmd ic, const QString &t) {
        auto *it = new QTreeWidgetItem(m_compTree, {t});
        it->setIcon(0, cmdIcon(ic));
    };
    const Bounds mb = modelBounds();
    add(Cmd::Origin, QStringLiteral("G54 sıfırı: %1").arg(originDescription()));
    if (!m_mesh.empty()) add(Cmd::Part, QStringLiteral("Parça: %1").arg(m_mesh.name));
    if (!m_drawing.empty()) add(Cmd::ImportDxf, QStringLiteral("Çizim: %1").arg(m_drawing.name));
    if (mb.valid) {
        const QVector3D s = m_stock.box(mb).size();
        add(Cmd::Stock, QStringLiteral("Kütük: %1 × %2 × %3 mm").arg(s.x(), 0, 'f', 1).arg(s.y(), 0, 'f', 1).arg(s.z(), 0, 'f', 1));
    }
    add(Cmd::Machine, QStringLiteral("Tezgah: %1").arg(m_machine.name));
}


void MainWindow::syncOriginFromUi() {
    if (m_gridXY.size() != 9 || m_gridZ.size() != 3) return;
    m_stock.useGrid = true;
    for (int i = 0; i < 9; ++i)
        if (m_gridXY[size_t(i)]->isChecked()) {
            const int row = i / 3, col = i % 3;
            m_stock.gridX = col;       // 0 = min
            m_stock.gridY = 2 - row;   // üst satır = Y maks
        }
    for (int k = 0; k < 3; ++k)
        if (m_gridZ[size_t(k)]->isChecked()) m_stock.gridZ = 2 - k;  // üst = 2
    m_stock.refPart = m_refPartBtn && m_refPartBtn->isChecked();
}

QString MainWindow::originDescription() const {
    if (m_stock.useCustom) return QStringLiteral("seçilen nokta (%1, %2, %3)").arg(m_stock.customPoint.x(), 0, 'f', 2).arg(m_stock.customPoint.y(), 0, 'f', 2).arg(m_stock.customPoint.z(), 0, 'f', 2);
    if (!m_stock.useGrid) return originModeNames().value(static_cast<int>(m_stock.origin));
    const QStringList xs = {QStringLiteral("sol"), QStringLiteral("orta"), QStringLiteral("sağ")};
    const QStringList ys = {QStringLiteral("ön"), QStringLiteral("orta"), QStringLiteral("arka")};
    const QStringList zs = {QStringLiteral("alt"), QStringLiteral("orta"), QStringLiteral("üst")};
    return QStringLiteral("%1 / %2, Z %3 (%4)").arg(xs[m_stock.gridX], ys[m_stock.gridY], zs[m_stock.gridZ], m_stock.refPart ? QStringLiteral("parça") : QStringLiteral("kütük"));
}

void MainWindow::onStockOffsetEdited() {
    if (!m_stock.body) m_stock.manual = false;  // pay değişti: kütük yeniden modelden türetilir
    onStockChanged();
}

void MainWindow::invalidateAfterTransform(const QMatrix4x4 &moved) {
    m_stock.useCustom = false;
    simClose();
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    std::vector<Feature> old = m_features;
    const bool same = revise::transform(old, moved);  // parça yan yatarsa üstten görünen unsurlar başkadır
    recomputeFeatures();
    const auto links = revise::match(same ? old : std::vector<Feature>(), m_features);
    for (auto &op : m_ops) {
        op.dirty = true;
        if (!op.p.featAtA) op.p.features = revise::remap(op.p.features, links);
    }
    m_revMarks.clear();
    onStockChanged();
}

bool MainWindow::moveFixture(const QVector3D &d) {
    const Bounds mb = modelBounds();
    machine::Fixture &live = m_setups[size_t(m_setup)].fixture;
    machine::Fixture f = live;
    if (!mb.valid) return false;
    const Bounds sb = m_stock.box(mb);
    if (f.kind == machine::Fixture::Auto && machine::buildMill(sb, f).vise) f.kind = machine::Fixture::Vise;
    const double along = f.turned ? d.y() : d.x(), across = f.turned ? d.x() : d.y();
    if (f.kind != machine::Fixture::Vise || std::abs(across) > 1e-9) {
        statusBar()->showMessage(f.kind != machine::Fixture::Vise ? QStringLiteral("Yalnız mengene kaydırılabilir.")
                                                                  : QStringLiteral("Çeneler parçaya kapanır: mengene yalnız çene boyunca (%1) ve Z yönünde kayar.").arg(f.turned ? QStringLiteral("Y") : QStringLiteral("X")), 6000);
        return false;
    }
    f.shift += along;
    if (d.z() != 0) f.grip = std::clamp(f.gripFor(sb) + double(d.z()), 1.0, 300.0);
    live = f;
    simClose();
    onShowModel();
    updateInfo();
    const QStringList bad = machine::fixtureIssues(sb, f);
    statusBar()->showMessage(bad.isEmpty() ? QStringLiteral("Mengene: kaydırma %1 mm, tutma %2 mm").arg(f.shift, 0, 'g', 6).arg(f.gripFor(sb), 0, 'g', 4) : bad.join(' '), 8000);
    return true;
}

void MainWindow::turnFixture(double degrees) {
    machine::Fixture &f = m_setups[size_t(m_setup)].fixture;
    const Bounds mb = modelBounds();
    if (!mb.valid) return;
    if (f.kind == machine::Fixture::Auto && machine::buildMill(m_stock.box(mb), f).vise) f.kind = machine::Fixture::Vise;
    const double q = std::abs(degrees) / 90;
    if (f.kind != machine::Fixture::Vise || q < 1 || std::abs(q - std::round(q)) > 1e-6) {
        statusBar()->showMessage(QStringLiteral("Mengene yalnız Z ekseninde 90 derece ve katlarında çevrilir."), 6000);
        return;
    }
    if (int(std::round(q)) % 2) f.turned = !f.turned;
    simClose();
    onShowModel();
    updateInfo();
}

void MainWindow::moveSetup(const QVector3D &d, bool part, bool stock, int fixture) {
    // Mengene kütüğe göre durur: ikisi birlikte giderse aradaki yer değişmez
    const bool fix = fixture < 0 ? stock : fixture > 0;
    if (fix != stock && !moveFixture(fix ? d : -d) && !part && !stock) return;
    if (!part && !stock) return;
    const Bounds mb = modelBounds();
    if (!mb.valid) return;
    const Bounds sb = m_stock.box(mb);
    if (part) {
        m_mesh.translate(d);
        for (auto &pl : m_drawing.items) {
            for (auto &p : pl.pts) p += QPointF(d.x(), d.y());
            pl.center += QPointF(d.x(), d.y());
        }
    }
    if (stock) {
        QMatrix4x4 t;
        t.translate(d);
        m_stock.transformBody(t);
    }
    auto shifted = [&](Bounds b) { b.min += d; b.max += d; return b; };
    if (part && stock) {
        if (m_stock.manual && !m_stock.body) m_stock.manualBox = shifted(m_stock.manualBox);
    } else if (part) {
        m_stock.manual = true;
        m_stock.manualBox = sb;  // kütük yerinde kalır
    } else {
        m_stock.manual = true;
        if (!m_stock.body) m_stock.manualBox = shifted(sb);
    }
    if (!m_mesh.empty()) {
        QMatrix4x4 moved;
        if (part) moved.translate(d);
        invalidateAfterTransform(moved);
    } else {
        onStockChanged();
    }
    statusBar()->showMessage(QStringLiteral("Taşındı: X%1 Y%2 Z%3 mm").arg(d.x()).arg(d.y()).arg(d.z()), 4000);
}

void MainWindow::rotateSetup(int axis, double degrees, bool part, bool stock) {
    if (!part && !stock) return;
    const Bounds mb = modelBounds();
    if (!mb.valid) return;
    const Bounds sb = m_stock.box(mb);
    const QVector3D c = m_rotCenterSet ? m_rotCenter : mb.center();
    QVector3D ax(0, 0, 0);
    ax[axis] = 1;
    QMatrix4x4 m;
    m.translate(c);
    m.rotate(float(degrees), ax);
    m.translate(-c);
    auto rotatedBox = [&](const Bounds &b) {
        Bounds r;
        for (int i = 0; i < 8; ++i)
            r.expand(m.map(QVector3D((i & 1) ? b.max.x() : b.min.x(), (i & 2) ? b.max.y() : b.min.y(), (i & 4) ? b.max.z() : b.min.z())));
        return r;
    };
    if (stock) m_stock.transformBody(m);
    if (part) {
        m_mesh.transform(m);
        if (axis == 2) {  // DXF çizimi yalnız Z ekseni etrafında döner
            for (auto &pl : m_drawing.items) {
                for (auto &p : pl.pts) {
                    const QVector3D q = m.map(QVector3D(float(p.x()), float(p.y()), 0));
                    p = QPointF(q.x(), q.y());
                }
                const QVector3D q = m.map(QVector3D(float(pl.center.x()), float(pl.center.y()), 0));
                pl.center = QPointF(q.x(), q.y());
            }
        }
    }
    if (part && stock) {
        if (m_stock.manual && !m_stock.body) m_stock.manualBox = rotatedBox(m_stock.manualBox);
    } else if (part) {
        m_stock.manual = true;
        m_stock.manualBox = sb;
    } else {
        m_stock.manual = true;
        if (!m_stock.body) m_stock.manualBox = rotatedBox(sb);
    }
    if (!m_mesh.empty()) invalidateAfterTransform(part ? m : QMatrix4x4());
    else onStockChanged();
    statusBar()->showMessage(QStringLiteral("Döndürüldü: %1 derece").arg(degrees), 4000);
}
