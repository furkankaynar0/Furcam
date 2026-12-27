#include "PhotoReliefDialog.h"
#include "DialogUndo.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {

const Tool *firstOf(const ToolLibrary &lib, std::initializer_list<ToolType> types, bool smallest) {
    const Tool *best = nullptr;
    for (ToolType tt : types) {
        for (const Tool &t : lib.tools)
            if (t.type == tt && (!best || (smallest ? t.diameter < best->diameter : t.diameter > best->diameter))) best = &t;
        if (best) return best;
    }
    return nullptr;
}

QDoubleSpinBox *spin(double lo, double hi, double v, int dec, const QString &suffix, double step = 0) {
    auto *s = new QDoubleSpinBox;
    s->setRange(lo, hi);
    s->setDecimals(dec);
    s->setValue(v);
    s->setSuffix(suffix);
    if (step > 0) s->setSingleStep(step);
    s->setMinimumWidth(110);
    return s;
}

}  // namespace

PhotoReliefSetup defaultPhotoReliefSetup(const ToolLibrary &lib, PhotoReliefSetup::Mode mode) {
    PhotoReliefSetup s;
    s.mode = mode;
    if (mode == PhotoReliefSetup::VLines) {
        s.rp.depthMm = 0.7;  // 60° uçta en koyu yerde ~1 mm genişlik: çizgiler ayrı kalır (videodaki görünüm)
        s.rp.minDepthMm = 0.1;
        s.rp.frameMm = 3;
        s.rp.baseMm = 3;
        s.rp.smoothMm = 0.5;
        s.rp.resolution = 0.2;
        s.stepMm = 1.0;
        if (const Tool *t = firstOf(lib, {ToolType::Engraver}, true)) s.finishTool = t->number;
    } else {
        s.rp.depthMm = 3;
        s.rp.minDepthMm = 0;
        s.rp.frameMm = 0;
        s.rp.baseMm = 3;
        s.rp.smoothMm = 0.3;
        s.rp.resolution = 0.2;
        s.stepMm = 0.3;
        if (const Tool *t = firstOf(lib, {ToolType::BallEndMill, ToolType::BullNose}, true)) s.finishTool = t->number;
    }
    if (const Tool *t = firstOf(lib, {ToolType::FlatEndMill, ToolType::BullNose, ToolType::SlotDrill}, false)) s.roughTool = t->number;
    if (s.finishTool == 0 && !lib.tools.empty()) s.finishTool = lib.tools.front().number;
    s.addRough = mode == PhotoReliefSetup::Relief && s.rp.depthMm > 2.0;
    return s;
}

PhotoReliefDialog::PhotoReliefDialog(const ToolLibrary &lib, const QString &imagePath, QWidget *parent)
    : QDialog(parent), m_lib(lib), m_s(defaultPhotoReliefSetup(lib, PhotoReliefSetup::Relief)) {
    setWindowTitle(QStringLiteral("Fotoğraftan Kabartma"));
    setWindowIcon(photoReliefIcon(32));
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(250);
    connect(m_timer, &QTimer::timeout, this, &PhotoReliefDialog::updatePreview);

    auto *root = new QHBoxLayout(this);
    // ---- Sol: önizleme ----
    auto *left = new QVBoxLayout;
    m_preview = new QLabel;
    m_preview->setFixedSize(420, 420);
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setStyleSheet(QStringLiteral("QLabel { background: #202428; border: 1px solid #555; color: #bbb; }"));
    m_preview->setText(QStringLiteral("Fotoğraf seçin\n(JPG, PNG, BMP)"));
    left->addWidget(m_preview);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setMaximumWidth(420);
    left->addWidget(m_info);
    auto *hint = new QLabel(QStringLiteral("Önizlemede beyaz = yüksek (kesilmez), siyah = en derin. "
                                           "Yüz ve detay için yüksek kontrastlı, düz arka planlı fotoğraf en iyi sonucu verir."));
    hint->setWordWrap(true);
    hint->setMaximumWidth(420);
    hint->setStyleSheet(QStringLiteral("color: palette(dark);"));
    left->addWidget(hint);
    left->addStretch();
    root->addLayout(left);

    // ---- Sağ: ayarlar ----
    auto *right = new QVBoxLayout;
    auto *gFile = new QGroupBox(QStringLiteral("Fotoğraf"));
    auto *fl = new QHBoxLayout(gFile);
    m_path = new QLineEdit;
    m_path->setReadOnly(true);
    m_path->setMinimumWidth(260);
    auto *bBrowse = new QPushButton(QStringLiteral("Gözat..."));
    fl->addWidget(m_path, 1);
    fl->addWidget(bBrowse);
    right->addWidget(gFile);

    auto *gSize = new QGroupBox(QStringLiteral("Boyut"));
    auto *fs = new QFormLayout(gSize);
    m_w = spin(5, 2000, 100, 1, QStringLiteral(" mm"));
    m_h = spin(5, 2000, 75, 1, QStringLiteral(" mm"));
    m_keep = new QCheckBox(QStringLiteral("Fotoğraf oranını koru"));
    m_keep->setChecked(true);
    m_depth = spin(0.05, 50, m_s.rp.depthMm, 2, QStringLiteral(" mm"), 0.1);
    m_minDepth = spin(0, 20, m_s.rp.minDepthMm, 2, QStringLiteral(" mm"), 0.05);
    m_minDepth->setToolTip(QStringLiteral("En açık tonun derinliği. Foto gravürde 0.05-0.15 mm: beyaz yerlerde de ince çizgi kalır, çizgiler kesintisiz olur."));
    m_base = spin(0, 100, m_s.rp.baseMm, 1, QStringLiteral(" mm"));
    m_frame = spin(0, 100, m_s.rp.frameMm, 1, QStringLiteral(" mm"));
    m_frame->setToolTip(QStringLiteral("Resmin çevresinde kesilmeyen kenar. Çerçeve varsa takım çerçevede malzemeye değmez, çizgiler kenardan içeride başlayıp biter."));
    fs->addRow(QStringLiteral("Genişlik (X)"), m_w);
    fs->addRow(QStringLiteral("Yükseklik (Y)"), m_h);
    fs->addRow(QString(), m_keep);
    fs->addRow(QStringLiteral("Derinlik (en koyu)"), m_depth);
    fs->addRow(QStringLiteral("En az derinlik (en açık)"), m_minDepth);
    fs->addRow(QStringLiteral("Taban kalınlığı"), m_base);
    fs->addRow(QStringLiteral("Düz çerçeve"), m_frame);
    right->addWidget(gSize);

    auto *gTone = new QGroupBox(QStringLiteral("Ton ve ayrıntı"));
    auto *ft = new QFormLayout(gTone);
    m_invert = new QCheckBox(QStringLiteral("Ters çevir (koyu renk yüksek)"));
    m_contrast = new QCheckBox(QStringLiteral("Kontrastı otomatik ayarla"));
    m_contrast->setChecked(true);
    m_gamma = spin(0.2, 5, 1.0, 2, QString(), 0.1);
    m_gamma->setToolTip(QStringLiteral("1'den büyük: koyu tonlar daha derin, ayrıntı açık tonlarda. 1'den küçük: tersi."));
    m_smooth = spin(0, 5, m_s.rp.smoothMm, 2, QStringLiteral(" mm"), 0.1);
    m_smooth->setToolTip(QStringLiteral("Fotoğraf gürültüsünü siler; takım çapından küçük ayrıntılar zaten işlenemez."));
    m_res = spin(0.05, 2, m_s.rp.resolution, 2, QStringLiteral(" mm"), 0.05);
    m_res->setToolTip(QStringLiteral("Model ızgara aralığı. Küçük değer daha ince ayrıntı, daha büyük model."));
    ft->addRow(QString(), m_invert);
    ft->addRow(QString(), m_contrast);
    ft->addRow(QStringLiteral("Ton eğrisi (gama)"), m_gamma);
    ft->addRow(QStringLiteral("Yumuşatma"), m_smooth);
    ft->addRow(QStringLiteral("Model çözünürlüğü"), m_res);
    right->addWidget(gTone);

    auto *gOp = new QGroupBox(QStringLiteral("İşleme"));
    auto *fo = new QFormLayout(gOp);
    m_mode = new QComboBox;
    m_mode->addItem(QStringLiteral("Kabartma: küre uç, paralel bitirme"));
    m_mode->addItem(QStringLiteral("Foto gravür: V uç, değişken derinlikte çizgiler"));
    m_mode->addItem(QStringLiteral("Yalnız model oluştur (işlem ekleme)"));
    m_tool = new QComboBox;
    m_step = spin(0.02, 10, m_s.stepMm, 2, QStringLiteral(" mm"), 0.05);
    m_dir = new QComboBox;
    m_dir->addItem(QStringLiteral("X boyunca"));
    m_dir->addItem(QStringLiteral("Y boyunca"));
    m_cross = new QCheckBox(QStringLiteral("Çapraz bitirme (ikinci yönde de)"));
    m_rough = new QCheckBox(QStringLiteral("Önce Z-seviye kaba işlem"));
    m_roughTool = new QComboBox;
    auto autoSpin = [](double hi, const QString &suffix) {
        QDoubleSpinBox *s = spin(0, hi, 0, 0, suffix);
        s->setSpecialValueText(QStringLiteral("Otomatik (malzemeye göre)"));
        s->setMinimumWidth(190);
        return s;
    };
    m_rpm = autoSpin(60000, QStringLiteral(" dev/dk"));
    m_feed = autoSpin(20000, QStringLiteral(" mm/dk"));
    m_plunge = autoSpin(20000, QStringLiteral(" mm/dk"));
    m_fit = new QCheckBox(QStringLiteral("Kütüğü resme eşitle (üst pay 0, yan pay = çerçeve)"));
    m_fit->setChecked(true);
    m_fit->setToolTip(QStringLiteral("Kabartmanın en yüksek noktası kütük üstü (Z0) olur. Kütüğü önceden alnından düzleyin."));
    fo->addRow(QStringLiteral("Yöntem"), m_mode);
    fo->addRow(QStringLiteral("Bitirme takımı"), m_tool);
    fo->addRow(QStringLiteral("Yan paso / çizgi aralığı"), m_step);
    fo->addRow(QStringLiteral("Yön"), m_dir);
    fo->addRow(QStringLiteral("Devir"), m_rpm);
    fo->addRow(QStringLiteral("İlerleme"), m_feed);
    fo->addRow(QStringLiteral("Dalma ilerlemesi"), m_plunge);
    fo->addRow(QString(), m_cross);
    fo->addRow(QString(), m_rough);
    fo->addRow(QStringLiteral("Kaba takımı"), m_roughTool);
    fo->addRow(QString(), m_fit);
    right->addWidget(gOp);

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Oluştur"));
    bb->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Vazgeç"));
    right->addStretch();
    right->addWidget(bb);
    root->addLayout(right);

    fillTools();
    m_rough->setChecked(m_s.addRough);

    connect(bBrowse, &QPushButton::clicked, this, &PhotoReliefDialog::browse);
    connect(bb, &QDialogButtonBox::accepted, this, [this] {
        sync();
        if (m_s.image.isNull()) {
            m_info->setText(QStringLiteral("<b>Önce bir fotoğraf seçin.</b>"));
            return;
        }
        accept();
    });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this, &PhotoReliefDialog::modeChanged);
    connect(m_w, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] {
        heightFromWidth();
        sync();
    });
    connect(m_keep, &QCheckBox::toggled, this, [this] {
        heightFromWidth();
        sync();
    });
    for (QDoubleSpinBox *s : {m_h, m_depth, m_minDepth, m_base, m_frame, m_res, m_smooth, m_gamma, m_step, m_rpm, m_feed, m_plunge})
        connect(s, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &PhotoReliefDialog::sync);
    for (QCheckBox *c : {m_invert, m_contrast, m_cross, m_rough, m_fit}) connect(c, &QCheckBox::toggled, this, &PhotoReliefDialog::sync);
    for (QComboBox *c : {m_tool, m_roughTool, m_dir}) connect(c, qOverload<int>(&QComboBox::currentIndexChanged), this, &PhotoReliefDialog::sync);

    // Son kullanılan yöntem hatırlanır
    const int lastMode = QSettings().value(QStringLiteral("relief/mode"), 0).toInt();
    if (lastMode > 0 && lastMode < m_mode->count()) m_mode->setCurrentIndex(lastMode);
    if (!imagePath.isEmpty()) loadImage(imagePath);
    sync();
    dialogundo::keep(this, &m_s, [this] { return m_s.path.toUtf8(); }, [this] {  // başka fotoğraf seçimi
        m_path->setText(QFileInfo(m_s.path).fileName());
        m_path->setToolTip(m_s.path);
        heightFromWidth();
        sync();
    });
    connect(this, &QDialog::accepted, this, [this] { QSettings().setValue(QStringLiteral("relief/mode"), m_mode->currentIndex()); });
}

void PhotoReliefDialog::browse() {
    QSettings st;
    const QString dir = st.value(QStringLiteral("relief/lastDir")).toString();
    const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("Fotoğraf seç"), dir,
                                                   QStringLiteral("Resimler (*.jpg *.jpeg *.png *.bmp *.gif *.tif *.tiff *.webp);;Tüm dosyalar (*)"));
    if (p.isEmpty()) return;
    st.setValue(QStringLiteral("relief/lastDir"), QFileInfo(p).absolutePath());
    loadImage(p);
    sync();
}

bool PhotoReliefDialog::loadImage(const QString &path) {
    QImageReader r(path);
    r.setAutoTransform(true);  // Telefon fotoğraflarında EXIF yönü
    QImage img = r.read();
    if (img.isNull()) {
        m_info->setText(QStringLiteral("<b>Fotoğraf açılamadı:</b> %1").arg(r.errorString()));
        return false;
    }
    m_s.image = img;
    m_s.path = path;
    m_path->setText(QFileInfo(path).fileName());
    m_path->setToolTip(path);
    heightFromWidth();
    return true;
}

void PhotoReliefDialog::heightFromWidth() {
    m_h->setEnabled(!m_keep->isChecked());
    if (!m_keep->isChecked() || m_s.image.isNull()) return;
    const QSignalBlocker b(m_h);
    m_h->setValue(m_w->value() * m_s.image.height() / std::max(1, m_s.image.width()));
}

void PhotoReliefDialog::fillTools() {
    auto fill = [this](QComboBox *c, std::initializer_list<ToolType> pref, int current) {
        const QSignalBlocker b(c);
        c->clear();
        std::vector<const Tool *> list;
        for (ToolType tt : pref)
            for (const Tool &t : m_lib.tools)
                if (t.type == tt) list.push_back(&t);
        for (const Tool &t : m_lib.tools)
            if (isCuttingMill(t.type) && std::find(list.begin(), list.end(), &t) == list.end()) list.push_back(&t);
        for (const Tool *t : list)
            c->addItem(QStringLiteral("%1%2").arg(toolNumberPrefix(t->number), t->name.isEmpty() ? toolTypeName(t->type) : t->name), t->number);
        const int at = c->findData(current);
        c->setCurrentIndex(at >= 0 ? at : 0);
    };
    if (m_s.mode == PhotoReliefSetup::VLines) fill(m_tool, {ToolType::Engraver}, m_s.finishTool);
    else fill(m_tool, {ToolType::BallEndMill, ToolType::BullNose}, m_s.finishTool);
    fill(m_roughTool, {ToolType::FlatEndMill, ToolType::BullNose, ToolType::SlotDrill}, m_s.roughTool);
}

void PhotoReliefDialog::modeChanged() {
    const auto mode = static_cast<PhotoReliefSetup::Mode>(m_mode->currentIndex());
    if (mode != PhotoReliefSetup::ModelOnly) {
        // Yönteme uygun varsayılanlar (boyut ve fotoğraf korunur)
        const PhotoReliefSetup d = defaultPhotoReliefSetup(m_lib, mode);
        m_busy = true;
        m_depth->setValue(d.rp.depthMm);
        m_minDepth->setValue(d.rp.minDepthMm);
        m_frame->setValue(d.rp.frameMm);
        m_smooth->setValue(d.rp.smoothMm);
        m_step->setValue(d.stepMm);
        m_rough->setChecked(d.addRough);
        m_cross->setChecked(false);
        m_s.finishTool = d.finishTool;
        m_busy = false;
    }
    m_s.mode = mode;
    fillTools();
    sync();
}

void PhotoReliefDialog::sync() {
    if (m_busy) return;
    m_s.rp.widthMm = m_w->value();
    m_s.rp.heightMm = m_h->value();
    m_s.rp.depthMm = m_depth->value();
    m_s.rp.minDepthMm = std::min(m_minDepth->value(), m_depth->value());
    m_s.rp.baseMm = m_base->value();
    m_s.rp.frameMm = m_frame->value();
    m_s.rp.resolution = m_res->value();
    m_s.rp.smoothMm = m_smooth->value();
    m_s.rp.gamma = m_gamma->value();
    m_s.rp.invert = m_invert->isChecked();
    m_s.rp.autoContrast = m_contrast->isChecked();
    m_s.mode = static_cast<PhotoReliefSetup::Mode>(m_mode->currentIndex());
    m_s.finishTool = m_tool->currentData().toInt();
    m_s.roughTool = m_roughTool->currentData().toInt();
    m_s.stepMm = m_step->value();
    m_s.direction = m_dir->currentIndex();
    m_s.crossPass = m_cross->isChecked();
    m_s.addRough = m_rough->isChecked();
    m_s.fitStock = m_fit->isChecked();
    m_s.rpm = static_cast<int>(m_rpm->value());
    m_s.feed = m_feed->value();
    m_s.plungeFeed = m_plunge->value();

    const bool ops = m_s.mode != PhotoReliefSetup::ModelOnly;
    for (QWidget *w : {static_cast<QWidget *>(m_tool), static_cast<QWidget *>(m_step), static_cast<QWidget *>(m_dir),
                       static_cast<QWidget *>(m_cross), static_cast<QWidget *>(m_rough), static_cast<QWidget *>(m_rpm),
                       static_cast<QWidget *>(m_feed), static_cast<QWidget *>(m_plunge)})
        w->setEnabled(ops);
    m_cross->setEnabled(ops);
    m_roughTool->setEnabled(ops && m_rough->isChecked());
    m_timer->start();
}

void PhotoReliefDialog::updatePreview() {
    int nx = 0, ny = 0;
    const double res = reliefGridSize(m_s.rp, nx, ny);
    QString info = QStringLiteral("Model: %1 x %2 mm, derinlik %3 mm. Izgara %4 x %5 (%6 mm), yaklaşık %7 bin üçgen.")
                       .arg(m_s.rp.widthMm, 0, 'f', 1)
                       .arg(m_s.rp.heightMm, 0, 'f', 1)
                       .arg(m_s.rp.depthMm, 0, 'f', 2)
                       .arg(nx)
                       .arg(ny)
                       .arg(res, 0, 'f', 2)
                       .arg((static_cast<long long>(nx) * ny * 2) / 1000);
    if (res > m_s.rp.resolution + 1e-6) info += QStringLiteral(" Çözünürlük sınır nedeniyle büyütüldü.");
    if (m_s.mode == PhotoReliefSetup::VLines) {
        if (const Tool *t = m_lib.find(m_s.finishTool)) {
            if (t->type == ToolType::Engraver) {
                const double w = 2.0 * m_s.rp.depthMm * std::tan(t->pointAngle / 2.0 * 3.14159265358979323846 / 180.0) + t->smallDiameter;
                const double w0 = 2.0 * m_s.rp.minDepthMm * std::tan(t->pointAngle / 2.0 * 3.14159265358979323846 / 180.0) + t->smallDiameter;
                info += QStringLiteral("<br>Çizgi genişliği: en açık yerde ~%1 mm, en koyu yerde ~%2 mm (aralık %3 mm).")
                            .arg(w0, 0, 'f', 2).arg(w, 0, 'f', 2).arg(m_s.stepMm, 0, 'f', 2);
                if (w > m_s.stepMm * 1.05) info += QStringLiteral(" En koyu yerde çizgiler birleşir.");
                if (w < m_s.stepMm * 0.8) info += QStringLiteral(" Koyu yerlerde de çizgiler ayrı kalır; daha koyu görünüm için derinliği artırın veya aralığı azaltın.");
            } else {
                info += QStringLiteral("<br><b>Foto gravür için V uçlu (gravür) takım seçin.</b>");
            }
        }
    }
    m_info->setText(info);
    if (m_s.image.isNull()) return;
    const QImage pv = reliefPreview(m_s.image, m_s.rp, 400);
    m_preview->setPixmap(QPixmap::fromImage(pv));
}

QIcon photoReliefIcon(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const double s = size / 32.0;
    p.scale(s, s);
    // Çerçeve
    p.setPen(QPen(QColor(0x5a, 0x6b, 0x7d), 1.6));
    p.setBrush(QColor(0xe8, 0xf1, 0xfa));
    p.drawRoundedRect(QRectF(3, 5, 26, 22), 2, 2);
    // Dağ / kabartma silueti
    QPainterPath m;
    m.moveTo(4, 26);
    m.lineTo(11, 15);
    m.lineTo(15, 20);
    m.lineTo(21, 11);
    m.lineTo(28, 26);
    m.closeSubpath();
    QLinearGradient g(0, 11, 0, 26);
    g.setColorAt(0, QColor(0x8a, 0x5a, 0x2b));
    g.setColorAt(1, QColor(0x3d, 0x28, 0x14));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(m);
    // Güneş
    p.setBrush(QColor(0xf2, 0xb1, 0x1d));
    p.drawEllipse(QPointF(9, 10), 2.6, 2.6);
    // Takım yolu çizgileri
    p.setPen(QPen(QColor(0x1e, 0x88, 0xe5), 1.1));
    for (int k = 0; k < 3; ++k) p.drawLine(QPointF(6, 18.5 + 3 * k), QPointF(26, 18.5 + 3 * k));
    return QIcon(pm);
}
