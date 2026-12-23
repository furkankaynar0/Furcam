#include "PartLayoutDialog.h"
#include "Art.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>
#include <cmath>

PartLayoutDialog::PartLayoutDialog(const PartLayout &l, const QVector3D &stock, double toolDia, std::function<Info(const PartLayout &)> info, QWidget *parent)
    : QDialog(parent), m_infoOf(std::move(info)) {
    setWindowTitle(QStringLiteral("Çoklu Parça"));
    setWindowIcon(art::line(QStringLiteral("grip")));
    setMinimumWidth(430);
    auto *v = new QVBoxLayout(this);
    auto *head = new QLabel(QStringLiteral("Tablaya aynı parçadan birden çok bağlanır. Her takım bütün parçaları işler, sonra değişir."));
    head->setWordWrap(true);
    v->addWidget(head);
    auto *f = new QFormLayout;
    v->addLayout(f);
    m_kind = new QComboBox;
    m_kind->addItems({QStringLiteral("Tek parça"), QStringLiteral("Dizi: eşit aralıklı, tek sıfır (G52)"), QStringLiteral("Her parçanın kendi sıfırı (G54, G55 …)")});
    f->addRow(QStringLiteral("Düzen"), m_kind);

    const auto count = [](int lo, int hi, int val) {
        auto *s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(val);
        return s;
    };
    const auto dist = [](double val) {
        auto *s = new QDoubleSpinBox;
        s->setRange(1, 5000);
        s->setDecimals(3);
        s->setSuffix(QStringLiteral(" mm"));
        s->setValue(val);
        return s;
    };
    // İlk öneri: kütük + takım çapı + 10, 5 mm'ye yuvarlı
    const auto suggest = [toolDia](double size) { return std::ceil((size + toolDia + 10) / 5) * 5; };
    m_grid = new QWidget;
    auto *g = new QFormLayout(m_grid);
    g->setContentsMargins(0, 0, 0, 0);
    m_nx = count(1, 20, l.nx);
    m_ny = count(1, 20, l.ny);
    m_dx = dist(l.dx > 0 ? l.dx : suggest(stock.x()));
    m_dy = dist(l.dy > 0 ? l.dy : suggest(stock.y()));
    for (QDoubleSpinBox *s : {m_dx, m_dy}) s->setToolTip(QStringLiteral("Bir parçanın bir noktasından yandaki parçanın aynı noktasına uzaklık"));
    g->addRow(QStringLiteral("X'te adet"), m_nx);
    g->addRow(QStringLiteral("Y'de adet"), m_ny);
    g->addRow(QStringLiteral("X aralığı"), m_dx);
    g->addRow(QStringLiteral("Y aralığı"), m_dy);
    v->addWidget(m_grid);

    m_offs = new QWidget;
    auto *o = new QFormLayout(m_offs);
    o->setContentsMargins(0, 0, 0, 0);
    m_count = count(2, 48, std::max(2, l.count));
    m_ext = new QCheckBox(QStringLiteral("G54.1 P sıfırları (6'dan çok parça için)"));
    m_ext->setChecked(l.extended);
    m_firstP = count(1, 48, l.firstP);
    m_firstPLabel = new QLabel(QStringLiteral("İlk P"));
    o->addRow(QStringLiteral("Parça adedi"), m_count);
    o->addRow(m_ext);
    o->addRow(m_firstPLabel, m_firstP);
    v->addWidget(m_offs);

    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextFormat(Qt::RichText);
    m_info->setMinimumHeight(70);
    m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    v->addWidget(m_info);
    v->addStretch();
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);

    m_kind->setCurrentIndex(int(l.kind));
    connect(m_kind, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    for (QSpinBox *s : {m_nx, m_ny, m_count, m_firstP}) connect(s, &QSpinBox::valueChanged, this, [this] { refresh(); });
    for (QDoubleSpinBox *s : {m_dx, m_dy}) connect(s, &QDoubleSpinBox::valueChanged, this, [this] { refresh(); });
    connect(m_ext, &QCheckBox::toggled, this, [this] { refresh(); });
    refresh();
}

PartLayout PartLayoutDialog::layout() const {
    PartLayout l;
    l.kind = PartLayout::Kind(m_kind->currentIndex());
    l.nx = m_nx->value();
    l.ny = m_ny->value();
    l.dx = m_dx->value();
    l.dy = m_dy->value();
    l.count = m_count->value();
    l.extended = m_ext->isChecked();
    l.firstP = m_firstP->value();
    if (l.kind == PartLayout::Grid && l.parts() < 2) l.kind = PartLayout::Single;
    return l;
}

void PartLayoutDialog::refresh() {
    m_grid->setVisible(m_kind->currentIndex() == PartLayout::Grid);
    m_offs->setVisible(m_kind->currentIndex() == PartLayout::Offsets);
    m_firstP->setVisible(m_ext->isChecked());
    m_firstPLabel->setVisible(m_ext->isChecked());
    const Info i = m_infoOf ? m_infoOf(layout()) : Info();
    QString t = i.text;
    for (const QString &w : i.issues) t += QStringLiteral("<br><span style='color:#d07000'>• %1</span>").arg(w.toHtmlEscaped());
    m_info->setText(t);
}
