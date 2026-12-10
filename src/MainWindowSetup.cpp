// Ayar paneli: tezgah tipi, malzeme, sıfırlama (G54), taşı, döndür
#include "MainWindow.h"
#include "Pictograms.h"
#include "Viewer.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMatrix4x4>
#include <QPushButton>
#include <QLineEdit>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>

#include <cmath>

QWidget *MainWindow::buildAyarWidget() {
    auto *box = new QGroupBox(QStringLiteral("Ayar"));
    auto *lay = new QVBoxLayout(box);

    auto *top = new QFormLayout;
    top->addRow(QStringLiteral("Tezgah tipi"), new QLabel(QStringLiteral("Frezeleme (3 eksen dikey işleme merkezi)")));
    m_materialCombo = new QComboBox;
    m_materialCombo->addItems(materialNames());
    connect(m_materialCombo, &QComboBox::currentIndexChanged, this, [this](int i) { m_material = static_cast<MaterialGroup>(i); });
    top->addRow(QStringLiteral("Malzeme"), m_materialCombo);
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
    top->addRow(QStringLiteral("İş mili sınırı"), m_maxRpmSpin);
    // G-code (post) ayarları kalıcıdır
    {
        QSettings st;
        m_postTolerance = st.value(QStringLiteral("post/tolerance"), m_postTolerance).toDouble();
        m_postArcs = st.value(QStringLiteral("post/arcs"), m_postArcs).toBool();
        m_shopName = st.value(QStringLiteral("post/shopName"), m_shopName).toString();
        m_postHighSpeed = st.value(QStringLiteral("post/highSpeed"), m_postHighSpeed).toBool();
    }
    auto *tolSpin = new QDoubleSpinBox;
    tolSpin->setDecimals(3);
    tolSpin->setRange(0, 0.1);
    tolSpin->setSingleStep(0.005);
    tolSpin->setValue(m_postTolerance);
    tolSpin->setSuffix(QStringLiteral(" mm"));
    tolSpin->setSpecialValueText(QStringLiteral("Kapalı (her nokta)"));
    tolSpin->setToolTip(QStringLiteral("G-code çıkışında aynı doğrudaki noktalar tek G1'de birleşir, yaya oturanlar G2/G3 olur.\n"
                                       "Yol, hesaplanan noktalardan en fazla bu kadar sapar. EdgeCAM postunda da 0.01 mm."));
    connect(tolSpin, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        m_postTolerance = v;
        QSettings().setValue(QStringLiteral("post/tolerance"), v);
    });
    top->addRow(QStringLiteral("G-code toleransı"), tolSpin);
    auto *arcChk = new QCheckBox(QStringLiteral("Yayları G2/G3 olarak yaz"));
    arcChk->setChecked(m_postArcs);
    connect(arcChk, &QCheckBox::toggled, this, [this](bool on) {
        m_postArcs = on;
        QSettings().setValue(QStringLiteral("post/arcs"), on);
    });
    top->addRow(QString(), arcChk);
    auto *hsChk = new QCheckBox(QStringLiteral("Yüksek hız modu (G5 P10000)"));
    hsChk->setChecked(m_postHighSpeed);
    hsChk->setToolTip(QStringLiteral("Mitsubishi M80 yüksek hızlı yüksek hassasiyet kontrolü. Takım değişiminden sonra açılır, değişimden önce G5 P0 ile kapanır.\n"
                                     "Makinenizde bu opsiyon yoksa alarm verir; emin değilseniz kapalı bırakın."));
    connect(hsChk, &QCheckBox::toggled, this, [this](bool on) {
        m_postHighSpeed = on;
        QSettings().setValue(QStringLiteral("post/highSpeed"), on);
    });
    top->addRow(QString(), hsChk);
    auto *shopEdit = new QLineEdit(m_shopName);
    shopEdit->setPlaceholderText(QStringLiteral("Program başlığına yazılır (boş bırakılabilir)"));
    connect(shopEdit, &QLineEdit::textChanged, this, [this](const QString &t) {
        m_shopName = t;
        QSettings().setValue(QStringLiteral("post/shopName"), t);
    });
    top->addRow(QStringLiteral("Firma adı"), shopEdit);
    lay->addLayout(top);

    // ---- Sıfırlama ----
    auto *zero = new QGroupBox(QStringLiteral("Sıfırlama (G54)"));
    auto *zl = new QHBoxLayout(zero);
    auto *xyGrid = new QGridLayout;
    auto *xyGroup = new QButtonGroup(this);
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) {
            auto *rb = new QRadioButton;
            rb->setToolTip(QStringLiteral("X %1, Y %2").arg(col == 0 ? "min" : col == 1 ? "orta" : "maks", row == 0 ? "maks" : row == 1 ? "orta" : "min"));
            xyGroup->addButton(rb);
            xyGrid->addWidget(rb, row, col);
            m_gridXY.push_back(rb);
        }
    m_gridXY[4]->setChecked(true);  // orta
    {
        auto *pl = new QLabel;
        pl->setPixmap(pictoZero(96, 72));
        pl->setToolTip(QStringLiteral("G54 sıfır noktası: 3×3 ızgaradan kütük/parça üzerindeki konumu seçin"));
        zl->addWidget(pl);
    }
    zl->addWidget(new QLabel(QStringLiteral("XY")));
    zl->addLayout(xyGrid);
    auto *zCol = new QVBoxLayout;
    auto *zGroup = new QButtonGroup(this);
    const char *zNames[3] = {"Z üst", "Z orta", "Z alt"};
    for (int k = 0; k < 3; ++k) {
        auto *rb = new QRadioButton(QString::fromUtf8(zNames[k]));
        zGroup->addButton(rb);
        zCol->addWidget(rb);
        m_gridZ.push_back(rb);
    }
    m_gridZ[0]->setChecked(true);
    zl->addLayout(zCol);
    auto *refCol = new QVBoxLayout;
    m_refStock = new QRadioButton(QStringLiteral("Kütük"));
    m_refPartBtn = new QRadioButton(QStringLiteral("Parça"));
    m_refStock->setChecked(true);
    m_refStock->setToolTip(QStringLiteral("Sıfır, ham parçanın (kütüğün) köşe/yüzeyine göre"));
    m_refPartBtn->setToolTip(QStringLiteral("Sıfır, modelin (parçanın) köşe/yüzeyine göre"));
    refCol->addWidget(m_refStock);
    refCol->addWidget(m_refPartBtn);
    zl->addLayout(refCol);
    lay->addWidget(zero);
    for (auto *rb : m_gridXY) connect(rb, &QRadioButton::toggled, this, [this](bool on) { if (on) { m_stock.useCustom = false; onStockChanged(); } });
    for (auto *rb : m_gridZ) connect(rb, &QRadioButton::toggled, this, [this](bool on) { if (on) { m_stock.useCustom = false; onStockChanged(); } });
    connect(m_refPartBtn, &QRadioButton::toggled, this, [this](bool) { m_stock.useCustom = false; onStockChanged(); });
    auto *pickZero = new QPushButton(QStringLiteral("Nokta seç (modelde tıklayın)"));
    connect(pickZero, &QPushButton::clicked, this, [this] {
        m_pickMode = 1;
        statusBar()->showMessage(QStringLiteral("Sıfır noktası için 3D modelde bir noktaya tıklayın."));
    });
    lay->addWidget(pickZero);

    // ---- Taşı ----
    auto *mv = new QGroupBox(QStringLiteral("Taşı"));
    auto *ml = new QGridLayout(mv);
    {
        auto *pl = new QLabel;
        pl->setPixmap(pictoMove(96, 56));
        pl->setToolTip(QStringLiteral("Parçayı veya kütüğü eksenler boyunca kaydırır"));
        ml->addWidget(pl, 5, 0, 1, 3);
    }
    m_movePart = new QCheckBox(QStringLiteral("Parça"));
    m_moveStock = new QCheckBox(QStringLiteral("Kütük"));
    m_movePart->setChecked(true);
    m_moveStock->setChecked(true);
    m_moveStep = new QDoubleSpinBox;
    m_moveStep->setRange(0.001, 5000);
    m_moveStep->setDecimals(3);
    m_moveStep->setValue(1);
    m_moveStep->setSuffix(QStringLiteral(" mm"));
    ml->addWidget(m_movePart, 0, 0);
    ml->addWidget(m_moveStock, 0, 1);
    ml->addWidget(m_moveStep, 0, 2, 1, 2);
    const char *axisNames[3] = {"X", "Y", "Z"};
    for (int a = 0; a < 3; ++a)
        for (int sgn : {-1, 1}) {
            auto *b = new QPushButton(QString::fromUtf8(axisNames[a]) + (sgn < 0 ? QStringLiteral("−") : QStringLiteral("+")));
            connect(b, &QPushButton::clicked, this, [this, a, sgn] {
                QVector3D d;
                d[a] = float(sgn * m_moveStep->value());
                moveSetup(d, m_movePart->isChecked(), m_moveStock->isChecked());
            });
            ml->addWidget(b, 1 + a, sgn < 0 ? 0 : 1);
        }
    lay->addWidget(mv);

    // ---- Döndür ----
    auto *rt = new QGroupBox(QStringLiteral("Döndür"));
    auto *rl = new QGridLayout(rt);
    {
        auto *pl = new QLabel;
        pl->setPixmap(pictoRotate(96, 56));
        pl->setToolTip(QStringLiteral("Parçayı veya kütüğü seçili eksen etrafında döndürür"));
        rl->addWidget(pl, 5, 0, 1, 3);
    }
    m_rotPart = new QCheckBox(QStringLiteral("Parça"));
    m_rotStock = new QCheckBox(QStringLiteral("Kütük"));
    m_rotPart->setChecked(true);
    m_rotStock->setChecked(true);
    m_rotAngle = new QDoubleSpinBox;
    m_rotAngle->setRange(0.01, 360);
    m_rotAngle->setValue(90);
    m_rotAngle->setSuffix(QStringLiteral(" derece"));
    rl->addWidget(m_rotPart, 0, 0);
    rl->addWidget(m_rotStock, 0, 1);
    rl->addWidget(m_rotAngle, 0, 2, 1, 2);
    for (int a = 0; a < 3; ++a)
        for (int sgn : {1, -1}) {
            auto *b = new QPushButton(QString::fromUtf8(axisNames[a]) + (sgn > 0 ? QStringLiteral(" ⟲") : QStringLiteral(" ⟳")));
            b->setToolTip(QStringLiteral("%1 ekseni etrafında döndür").arg(QString::fromUtf8(axisNames[a])));
            connect(b, &QPushButton::clicked, this, [this, a, sgn] {
                rotateSetup(a, sgn * m_rotAngle->value(), m_rotPart->isChecked(), m_rotStock->isChecked());
            });
            rl->addWidget(b, 1 + a, sgn > 0 ? 0 : 1);
        }
    auto *pickC = new QPushButton(QStringLiteral("Dönme merkezini seç"));
    connect(pickC, &QPushButton::clicked, this, [this] {
        m_pickMode = 2;
        statusBar()->showMessage(QStringLiteral("Dönme merkezi için 3D modelde bir noktaya tıklayın (varsayılan: parça merkezi)."));
    });
    rl->addWidget(pickC, 4, 0, 1, 4);
    lay->addWidget(rt);
    return box;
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
    m_stock.manual = false;  // pay değişti: kütük yeniden modelden türetilir
    onStockChanged();
}

void MainWindow::invalidateAfterTransform() {
    m_stock.useCustom = false;
    m_showingSim = false;
    m_viewer->setMesh(m_mesh);
    recomputeFeatures();
    for (auto &op : m_ops) {
        op.dirty = true;
        op.p.features.clear();  // unsur numaraları değişti
    }
    onStockChanged();
}

void MainWindow::moveSetup(const QVector3D &d, bool part, bool stock) {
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
    auto shifted = [&](Bounds b) { b.min += d; b.max += d; return b; };
    if (part && stock) {
        if (m_stock.manual) m_stock.manualBox = shifted(m_stock.manualBox);
    } else if (part) {
        m_stock.manual = true;
        m_stock.manualBox = sb;  // kütük yerinde kalır
    } else {
        m_stock.manual = true;
        m_stock.manualBox = shifted(sb);
    }
    if (!m_mesh.empty()) {
        invalidateAfterTransform();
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
        if (m_stock.manual) m_stock.manualBox = rotatedBox(m_stock.manualBox);
    } else if (part) {
        m_stock.manual = true;
        m_stock.manualBox = sb;
    } else {
        m_stock.manual = true;
        m_stock.manualBox = rotatedBox(sb);
    }
    if (!m_mesh.empty()) invalidateAfterTransform();
    else onStockChanged();
    statusBar()->showMessage(QStringLiteral("Döndürüldü: %1 derece").arg(degrees), 4000);
}
