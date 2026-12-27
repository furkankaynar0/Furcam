#include "FeatureDialogs.h"
#include "DialogUndo.h"
#include "Pictograms.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
QLabel *image(const QPixmap &pm) {
    auto *l = new QLabel;
    l->setPixmap(pm);
    l->setFixedSize(pm.size());
    return l;
}

// Resim + onay kutusu satırı: neyi bulduğu resimden de anlaşılır
QCheckBox *addRow(QGridLayout *g, int row, FeatureView v, const QString &text, bool on, const QString &tip) {
    auto *img = image(featureFound(v, 64, 44));
    auto *cb = new QCheckBox(text);
    cb->setChecked(on);
    cb->setToolTip(tip);
    g->addWidget(img, row, 0);
    g->addWidget(cb, row, 1);
    return cb;
}

QWidget *banner(const QPixmap &left, const QPixmap &right) {
    auto *w = new QWidget;
    auto *h = new QHBoxLayout(w);
    h->addStretch();
    h->addWidget(image(left));
    h->addWidget(image(pictoArrow(48, 28)));
    h->addWidget(image(right));
    h->addStretch();
    return w;
}
}  // namespace

FeatureFindDialog::FeatureFindDialog(const FeatureSearchOptions &opts, QWidget *parent) : QDialog(parent), m_opts(opts) {
    setWindowTitle(QStringLiteral("Unsur bul"));
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(banner(featurePart(260, 170), featureFound(FeatureView::AllPart, 260, 170)));

    auto *cols = new QHBoxLayout;
    auto *box = new QGroupBox(QStringLiteral("Frezeleme seçenekleri"));
    auto *g = new QGridLayout(box);
    m_pocket2D = addRow(g, 0, FeatureView::Pocket, QStringLiteral("2 boyut cep"), opts.pocket2D, QStringLiteral("Dik duvarlı, dairesel olmayan açıklıklar"));
    m_island = addRow(g, 1, FeatureView::Island, QStringLiteral("2 boyut ada"), opts.island2D, QStringLiteral("Çevresinden yükselen düz tepeli bölgeler"));
    m_open = addRow(g, 2, FeatureView::OpenPocket, QStringLiteral("Açık cep"), opts.openPocket, QStringLiteral("Parçanın kenarına açılan basamaklar"));
    m_contour = addRow(g, 3, FeatureView::Wall, QStringLiteral("Açık kontür"), opts.openContour, QStringLiteral("Parçanın dış kontürü"));
    m_flat = addRow(g, 4, FeatureView::Flat, QStringLiteral("Düzlemsel yüzeyler"), opts.flatSurfaces, QStringLiteral("Yukarı bakan düz yüzeyler"));
    m_holes = addRow(g, 5, FeatureView::Holes, QStringLiteral("Dik delikler"), opts.holes, QStringLiteral("Z eksenine paralel dairesel delikler"));
    m_pocket3D = addRow(g, 6, FeatureView::Pocket, QStringLiteral("3 boyut cep (serbest form)"), opts.pocket3D, QStringLiteral("Eğimli duvarlı, kalıp gözü gibi boşluklar"));
    cols->addWidget(box, 2);

    auto *side = new QVBoxLayout;
    auto *mill = new QPushButton(QStringLiteral("Freze seçenekleri…"));
    auto *hole = new QPushButton(QStringLiteral("Delik seçenekleri…"));
    auto *planes = new QPushButton(QStringLiteral("Düzlemleri seç…"));
    connect(mill, &QPushButton::clicked, this, [this] {
        collect();
        MillOptionsDialog d(m_opts, this);
        d.exec();
    });
    connect(hole, &QPushButton::clicked, this, [this] {
        collect();
        HoleOptionsDialog d(m_opts, this);
        d.exec();
    });
    connect(planes, &QPushButton::clicked, this, [this] {
        QMessageBox::information(this, QStringLiteral("Düzlemleri seç"),
                                 QStringLiteral("Tamam'a basıp unsurları bulduktan sonra 3D modelde bir yüzeye (Ctrl ile birkaçına) tıklayarak veya soldaki listeden seçebilirsiniz."));
    });
    side->addWidget(mill);
    side->addWidget(hole);
    side->addWidget(planes);
    side->addStretch();
    cols->addLayout(side, 1);
    lay->addLayout(cols);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    connect(bb, &QDialogButtonBox::accepted, this, [this] {
        collect();
        accept();
    });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
    // Freze / delik seçenekleri ayrı pencerelerde girilir
    dialogundo::keep(this, &m_opts, [this] {
        const FeatureSearchOptions &o = m_opts;
        QByteArray k;
        for (bool b : {o.capPockets, o.contourPocket, o.contourIsland, o.island3D, o.throughHoles, o.blindHoles, o.radialHoles, o.groupSimilarHoles, o.mergeCoaxial}) k += b ? '1' : '0';
        return k + QByteArray::number(double(o.maxHoleDiameter));
    });
}

void FeatureFindDialog::collect() {
    m_opts.pocket2D = m_pocket2D->isChecked();
    m_opts.island2D = m_island->isChecked();
    m_opts.openPocket = m_open->isChecked();
    m_opts.openContour = m_contour->isChecked();
    m_opts.flatSurfaces = m_flat->isChecked();
    m_opts.holes = m_holes->isChecked();
    m_opts.pocket3D = m_pocket3D->isChecked();
}

MillOptionsDialog::MillOptionsDialog(FeatureSearchOptions &opts, QWidget *parent) : QDialog(parent), m_opts(opts) {
    setWindowTitle(QStringLiteral("Freze seçenekleri"));
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(banner(featurePart(220, 150), featureFound(FeatureView::Pocket, 220, 150)));
    auto *g = new QGridLayout;
    m_cap = addRow(g, 0, FeatureView::Pocket, QStringLiteral("Cep ört"), opts.capPockets,
                   QStringLiteral("Düz yüzeylerdeki delik ve cep ağızları kapalı sayılır: takım üstlerinden kesintisiz geçer."));
    m_contourPocket = addRow(g, 1, FeatureView::Pocket, QStringLiteral("Kontür cep"), opts.contourPocket,
                             QStringLiteral("Boydan boya cepler tümüyle boşaltılmaz, yalnız çevresi kesilir. Ortadaki parça için tutma köprüsü ekleyin."));
    m_contourIsland = addRow(g, 2, FeatureView::Island, QStringLiteral("Kontür ada"), opts.contourIsland,
                             QStringLiteral("Modelin kenarına dayanan, çevresinden yüksek düz tepeli çıkıntılar da bulunur."));
    m_island3D = addRow(g, 3, FeatureView::Island, QStringLiteral("3 boyut ada"), opts.island3D,
                        QStringLiteral("Tepesi kubbeli ya da eğimli çıkıntılar da bulunur, serbest form gibi işlenir."));
    lay->addLayout(g);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    connect(bb, &QDialogButtonBox::accepted, this, [this] {
        m_opts.capPockets = m_cap->isChecked();
        m_opts.contourPocket = m_contourPocket->isChecked();
        m_opts.contourIsland = m_contourIsland->isChecked();
        m_opts.island3D = m_island3D->isChecked();
        accept();
    });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
}

HoleOptionsDialog::HoleOptionsDialog(FeatureSearchOptions &opts, QWidget *parent) : QDialog(parent), m_opts(opts) {
    setWindowTitle(QStringLiteral("Delik seçenekleri"));
    auto *lay = new QVBoxLayout(this);
    lay->addWidget(banner(featurePart(220, 150), featureFound(FeatureView::Holes, 220, 150)));
    auto *g = new QGridLayout;
    m_through = addRow(g, 0, FeatureView::Holes, QStringLiteral("Boydan boya delikler"), opts.throughHoles, QStringLiteral("Parçayı delip geçen delikler"));
    m_blind = addRow(g, 1, FeatureView::Holes, QStringLiteral("Kör delikler"), opts.blindHoles, QStringLiteral("Dibi kapalı delikler"));
    m_radial = addRow(g, 2, FeatureView::Holes, QStringLiteral("Radyal delikler"), opts.radialHoles,
                      QStringLiteral("Yandan açılan delikler. Unsur İşle, 4. eksen döner tablayı deliğin açısına çevirip üstten deler."));
    m_coaxial = addRow(g, 3, FeatureView::Holes, QStringLiteral("Eşmerkezli delikleri birleştir"), opts.mergeCoaxial,
                       QStringLiteral("Havuzlu ve havşalı cıvata deliği tek kademeli delik sayılır: matkap, havuz ve havşa birlikte programlanır."));
    m_group = addRow(g, 4, FeatureView::Holes, QStringLiteral("Benzer delikleri grupla"), opts.groupSimilarHoles,
                     QStringLiteral("İşaretliyse aynı çaplı delikler tek işlemde delinir; değilse her delik ayrı işlem."));
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("Maksimum delik çapı")));
    m_maxDia = new QDoubleSpinBox;
    m_maxDia->setRange(0.5, 500);
    m_maxDia->setValue(opts.maxHoleDiameter);
    m_maxDia->setSuffix(QStringLiteral(" mm"));
    m_maxDia->setToolTip(QStringLiteral("Bundan büyük dairesel açıklıklar delik değil cep sayılır (frezeyle işlenir)."));
    row->addWidget(m_maxDia);
    row->addStretch();
    g->addLayout(row, 5, 0, 1, 2);
    lay->addLayout(g);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Tamam"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("İptal"));
    connect(bb, &QDialogButtonBox::accepted, this, [this] {
        m_opts.throughHoles = m_through->isChecked();
        m_opts.blindHoles = m_blind->isChecked();
        m_opts.radialHoles = m_radial->isChecked();
        m_opts.groupSimilarHoles = m_group->isChecked();
        m_opts.mergeCoaxial = m_coaxial->isChecked();
        m_opts.maxHoleDiameter = m_maxDia->value();
        accept();
    });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(bb);
}
