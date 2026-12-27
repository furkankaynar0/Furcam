#include "TechDrawDialog.h"
#include "Art.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace techdraw {
namespace {
struct Material { const char *name; double density; };
const Material kMaterials[] = {{"Çelik", 7.85}, {"Paslanmaz çelik", 7.95}, {"Alüminyum", 2.7}, {"Pirinç", 8.5}, {"Bakır", 8.95}, {"ABS", 1.05}, {"PP", 0.91}, {"POM", 1.41}, {"PA6", 1.13}};
double densityOf(const QString &n) {
    for (const auto &m : kMaterials)
        if (n == QString::fromUtf8(m.name)) return m.density;
    return 7.85;
}
}  // namespace

class SheetView : public QWidget {
public:
    SheetView() {
        setMinimumSize(560, 400);
        setCursor(Qt::OpenHandCursor);
        setToolTip(QStringLiteral("Tekerlek: yakınlaştır. Sürükle: kaydır. Çift tık: sığdır"));
    }
    void show(const Sheet *s) {
        if (m_s && s && m_size != s->size) m_zoom = 1, m_pan = {};
        m_s = s;
        if (s) m_size = s->size;
        update();
    }

protected:
    double fit() const { return m_s ? std::min((width() - 24) / m_s->size.width(), (height() - 24) / m_s->size.height()) : 1; }
    QPointF origin(double k) const { return QPointF((width() - m_s->size.width() * k) / 2, (height() - m_s->size.height() * k) / 2) + m_pan; }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), palette().mid());
        if (!m_s) return;
        const double k = fit() * m_zoom;
        p.translate(origin(k));
        p.scale(k, k);
        p.fillRect(QRectF(QPointF(0, 0), m_s->size), Qt::white);
        paint(p, *m_s);
    }
    void wheelEvent(QWheelEvent *e) override {
        if (!m_s) return;
        const double k0 = fit() * m_zoom;
        const QPointF at = (e->position() - origin(k0)) / k0;
        m_zoom = std::clamp(m_zoom * std::pow(1.0015, e->angleDelta().y()), 1.0, 12.0);
        const double k = fit() * m_zoom;
        m_pan = m_zoom <= 1 ? QPointF() : m_pan + e->position() - (origin(k) + at * k);
        update();
        e->accept();
    }
    void mousePressEvent(QMouseEvent *e) override {
        m_last = e->position();
        setCursor(Qt::ClosedHandCursor);
    }
    void mouseReleaseEvent(QMouseEvent *) override { setCursor(Qt::OpenHandCursor); }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!(e->buttons() & Qt::LeftButton) || m_zoom <= 1) return;
        m_pan += e->position() - m_last;
        m_last = e->position();
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent *) override {
        m_zoom = 1;
        m_pan = {};
        update();
    }

private:
    const Sheet *m_s = nullptr;
    QSizeF m_size;
    double m_zoom = 1;
    QPointF m_pan, m_last;
};

Dialog::Dialog(const SolidModel &model, const QString &partName, const QString &folder, QWidget *parent) : QDialog(parent), m_model(model), m_folder(folder) {
    setWindowTitle(QStringLiteral("Teknik Resim"));
    setWindowIcon(art::line(QStringLiteral("pencil-ruler")));
    const QSettings st;
    auto *lay = new QHBoxLayout(this);
    m_view = new SheetView;
    lay->addWidget(m_view, 1);
    auto *side = new QWidget;
    side->setFixedWidth(330);
    auto *v = new QVBoxLayout(side);
    v->setContentsMargins(4, 0, 0, 0);
    v->setSpacing(10);
    lay->addWidget(side);

    auto *g1 = new QGroupBox(QStringLiteral("Kağıt"));
    auto *f1 = new QFormLayout(g1);
    m_paper = new QComboBox;
    m_paper->addItems({QStringLiteral("A4 yatay"), QStringLiteral("A3 yatay"), QStringLiteral("A2 yatay"), QStringLiteral("A1 yatay")});
    m_paper->setCurrentIndex(std::clamp(st.value(QStringLiteral("resim/paper"), 0).toInt(), 0, 3));
    m_scale = new QComboBox;
    m_scale->addItem(QStringLiteral("Kendiliğinden"), 0.0);
    for (double s : {10.0, 5.0, 2.0, 1.0, 0.5, 0.4, 0.2, 0.1, 0.05, 0.02}) m_scale->addItem(scaleText(s), s);
    f1->addRow(QStringLiteral("Boyut"), m_paper);
    f1->addRow(QStringLiteral("Ölçek"), m_scale);
    v->addWidget(g1);

    auto *g2 = new QGroupBox(QStringLiteral("Görünüşler"));
    auto *q = new QGridLayout(g2);
    q->setVerticalSpacing(8);
    const auto box = [&](const QString &t, int r, int c, bool on, const char *key, const QString &tip = QString()) {
        auto *b = new QCheckBox(t);
        b->setChecked(key ? st.value(QStringLiteral("resim/") + QLatin1String(key), on).toBool() : on);
        b->setToolTip(tip);
        q->addWidget(b, r, c);
        return b;
    };
    m_front = box(QStringLiteral("Ön"), 0, 0, true, nullptr);
    m_top = box(QStringLiteral("Üst"), 0, 1, true, nullptr);
    m_left = box(QStringLiteral("Soldan"), 1, 0, true, nullptr);
    m_iso = box(QStringLiteral("Perspektif"), 1, 1, true, nullptr);
    m_dims = box(QStringLiteral("Ölçüler"), 2, 0, true, "dims", QStringLiteral("Toplam ölçüler, basamaklar, delik yerleri ve çapları. 8'den çok delikte çizelge yapılır"));
    m_hidden = box(QStringLiteral("Gizli çizgiler"), 2, 1, true, "hidden", QStringLiteral("Arkada kalan kenarlar kesik çizgiyle"));
    m_section = new QComboBox;
    m_section->addItems({QStringLiteral("Kesit yok"), QStringLiteral("Y'ye dik (önden bakış)"), QStringLiteral("X'e dik (soldan bakış)"), QStringLiteral("Z'ye dik (üstten bakış)")});
    m_at = new QDoubleSpinBox;
    m_at->setDecimals(2);
    m_at->setSuffix(QStringLiteral(" mm"));
    m_at->setEnabled(false);
    m_at->setKeyboardTracking(false);
    q->addWidget(new QLabel(QStringLiteral("Kesit A-A")), 3, 0);
    q->addWidget(m_section, 3, 1);
    q->addWidget(new QLabel(QStringLiteral("Kesit yeri")), 4, 0);
    q->addWidget(m_at, 4, 1);
    q->setColumnStretch(1, 1);
    v->addWidget(g2);

    auto *g3 = new QGroupBox(QStringLiteral("Antet"));
    auto *f3 = new QFormLayout(g3);
    m_part = new QLineEdit(partName);
    m_material = new QComboBox;
    m_material->setEditable(true);
    for (const auto &m : kMaterials) m_material->addItem(QString::fromUtf8(m.name));
    m_material->setCurrentText(st.value(QStringLiteral("resim/material"), QStringLiteral("Çelik")).toString());
    m_drawer = new QLineEdit(st.value(QStringLiteral("resim/drawer")).toString());
    m_note = new QLineEdit(st.value(QStringLiteral("resim/note"), Options().note).toString());
    f3->addRow(QStringLiteral("Parça"), m_part);
    f3->addRow(QStringLiteral("Malzeme"), m_material);
    f3->addRow(QStringLiteral("Çizen"), m_drawer);
    f3->addRow(QStringLiteral("Not"), m_note);
    v->addWidget(g3);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    v->addWidget(m_info);
    v->addStretch(1);
    auto *pdf = new QPushButton(art::line(QStringLiteral("printer"), Qt::white), QStringLiteral(" PDF kaydet ve aç"));
    pdf->setObjectName(QStringLiteral("ok"));
    auto *dxf = new QPushButton(art::line(QStringLiteral("download")), QStringLiteral(" DXF kaydet (1:1)"));
    dxf->setToolTip(QStringLiteral("Çizgiler parçanın gerçek ölçüsünde yazılır; görünüş, ölçü ve gizli çizgiler ayrı katmanda"));
    auto *close = new QPushButton(QStringLiteral("Kapat"));
    for (auto *b : {pdf, dxf, close}) {
        b->setMinimumHeight(34);
        b->setAutoDefault(false);
        v->addWidget(b);
    }
    connect(pdf, &QPushButton::clicked, this, [this] { saveDialog(false); });
    connect(dxf, &QPushButton::clicked, this, [this] { saveDialog(true); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);

    for (auto *c : {m_paper, m_scale}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { changed(false); });
    for (auto *c : {m_front, m_top, m_left, m_iso, m_dims}) connect(c, &QCheckBox::toggled, this, [this] { changed(false); });
    connect(m_hidden, &QCheckBox::toggled, this, [this] { changed(true); });
    connect(m_section, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        sectionRange();
        changed(true);
    });
    connect(m_at, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { changed(true); });
    connect(m_material, &QComboBox::currentTextChanged, this, [this] { changed(false); });
    for (auto *e : {m_part, m_drawer, m_note}) connect(e, &QLineEdit::textChanged, this, [this] { changed(false); });
    resize(1240, 800);
    m_loading = false;
    changed(true);
}

void Dialog::setSection(int kind) { m_section->setCurrentIndex(kind); }

void Dialog::sectionRange() {
    const int k = m_section->currentIndex();
    m_at->setEnabled(k > 0);
    const QSignalBlocker block(m_at);
    if (!k) {  // kesitsiz: açılıştaki hali
        m_at->setRange(-1e5, 1e5);
        m_at->setValue(0);
        return;
    }
    const Bounds b = m_model.exactBounds();
    const int a = k == 1 ? 1 : k == 2 ? 0 : 2;
    m_at->setRange(double(b.min[a]) + 0.01, double(b.max[a]) - 0.01);
    m_at->setValue(double(b.min[a] + b.max[a]) / 2);
}

void Dialog::changed(bool reproject) {
    if (m_loading) return;
    Options o;
    o.paper = m_paper->currentIndex();
    o.scale = m_scale->currentData().toDouble();
    o.hidden = m_hidden->isChecked();
    o.dims = m_dims->isChecked();
    o.section = m_section->currentIndex();
    o.at = m_at->value();
    o.part = m_part->text();
    o.material = m_material->currentText();
    o.drawer = m_drawer->text();
    o.note = m_note->text();
    const double ro = densityOf(o.material);
    if (reproject) {  // bütün görünüşler çıkarılır; aç / kapat beklemesin
        QApplication::setOverrideCursor(Qt::WaitCursor);
        m_views = project(m_model, o, 7.85);
        QApplication::restoreOverrideCursor();
    }
    o.front = m_front->isChecked();
    o.top = m_top->isChecked();
    o.left = m_left->isChecked();
    o.iso = m_iso->isChecked();
    Views v = m_views;
    v.kg *= ro / 7.85;
    if (!v.ok) o.front = o.top = o.left = o.iso = false, o.section = 0;
    m_sheet = compose(v, o);
    m_view->show(&m_sheet);
    m_info->setText(!v.ok ? v.error : m_sheet.notes.isEmpty() ? QStringLiteral("Ölçek %1. Ölçüler modelden alınır; bastırmadan önce göz atın.").arg(scaleText(m_sheet.scale)) : m_sheet.notes.join(QLatin1Char(' ')));
    QSettings st;
    st.setValue(QStringLiteral("resim/paper"), o.paper);
    st.setValue(QStringLiteral("resim/hidden"), o.hidden);
    st.setValue(QStringLiteral("resim/dims"), o.dims);
    st.setValue(QStringLiteral("resim/material"), o.material);
    st.setValue(QStringLiteral("resim/drawer"), o.drawer);
    st.setValue(QStringLiteral("resim/note"), o.note);
}

void Dialog::saveDialog(bool dxf) {
    const QString ext = dxf ? QStringLiteral("dxf") : QStringLiteral("pdf");
    QString base = m_part->text().trimmed();
    for (const QChar c : QStringLiteral("\\/:*?\"<>|")) base.replace(c, QLatin1Char('-'));
    QString f = QFileDialog::getSaveFileName(this, dxf ? QStringLiteral("DXF kaydet") : QStringLiteral("PDF kaydet"), QDir(m_folder).filePath((base.isEmpty() ? QStringLiteral("resim") : base) + QLatin1Char('.') + ext), ext.toUpper() + QStringLiteral(" (*.") + ext + QLatin1Char(')'));
    if (f.isEmpty()) return;
    if (QFileInfo(f).suffix().isEmpty()) f += QLatin1Char('.') + ext;
    if (!(dxf ? writeDxf(m_sheet, f) : writePdf(m_sheet, f, m_part->text()))) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Dosya yazılamadı (başka programda açık olabilir):\n%1").arg(f));
        return;
    }
    m_folder = QFileInfo(f).absolutePath();
    m_info->setText(QStringLiteral("Kaydedildi: %1").arg(QFileInfo(f).fileName()));
    if (!dxf) QDesktopServices::openUrl(QUrl::fromLocalFile(f));
}
}  // namespace techdraw
