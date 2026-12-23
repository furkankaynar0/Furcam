#include "CostDialog.h"
#include "Art.h"
#include "OpMemory.h"
#include "SetupSheet.h"
#include "Theme.h"

#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace cost {
namespace {
const QString kFile = QStringLiteral("maliyet.json");  // ücretler, malzeme fiyatları, firma bilgisi (yalnız bu bilgisayarda)

QJsonObject load() {
    QFile f(opmem::dataFile(kFile));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
QString hours(double h) {
    const int m = int(std::lround(h * 60));
    return m < 60 ? QStringLiteral("%1 dk").arg(m) : QStringLiteral("%1 sa %2 dk").arg(m / 60).arg(m % 60);
}
QString trNum(double v, int d) {
    QLocale l(QLocale::Turkish, QLocale::Turkey);
    QString s = l.toString(v, 'f', d);
    if (d > 0) {
        while (s.endsWith(QLatin1Char('0'))) s.chop(1);
        if (s.endsWith(l.decimalPoint())) s.chop(1);
    }
    return s;
}
}  // namespace

void paintQuote(QPainter &p, const Quote &q) {
    const QColor ink(0x1B, 0x22, 0x2B), dim(0x5E, 0x69, 0x75), line(0xC9, 0xD0, 0xD8);
    const int R = Qt::AlignRight | Qt::AlignVCenter, L = Qt::AlignLeft | Qt::AlignVCenter;
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(QRectF(0, 0, 210, 3), q.accent);
    sheet::label(p, {15, 14, 115, 9}, q.company.isEmpty() ? QStringLiteral("Firma adı") : q.company, 6.4, ink, true, L);
    sheet::label(p, {15, 24, 115, 14}, q.contact, 3.2, dim, false, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap);
    sheet::label(p, {130, 13, 65, 11}, QStringLiteral("TEKLİF"), 9, q.accent.darker(110), true, R);
    sheet::label(p, {130, 25, 65, 5}, QStringLiteral("No: %1").arg(q.number), 3.3, ink, false, R);
    sheet::label(p, {130, 30, 65, 5}, QStringLiteral("Tarih: %1").arg(q.date), 3.3, ink, false, R);
    p.setPen(QPen(line, 0.3));
    p.drawLine(QPointF(15, 42), QPointF(195, 42));
    sheet::label(p, {15, 46, 100, 5}, QStringLiteral("Müşteri"), 3, dim, false, L);
    sheet::label(p, {15, 51, 180, 7}, q.customer.isEmpty() ? QStringLiteral("-") : q.customer, 4.6, ink, true, L);

    double y = 64;
    if (!q.picture.isNull()) {
        const QRectF box(15, y, 70, 58);
        p.setPen(QPen(line, 0.25));
        p.setBrush(QColor(0xFB, 0xFC, 0xFD));
        p.drawRoundedRect(box, 1.5, 1.5);
        p.setBrush(Qt::NoBrush);
        const double k = std::min(66.0 / q.picture.width(), 54.0 / q.picture.height());
        const QSizeF sz(q.picture.width() * k, q.picture.height() * k);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        // Çok küçülen resim önce yumuşak küçültülür (önizlemede çizgiler kopmasın)
        const int px = int(std::ceil(sz.width() * std::abs(p.deviceTransform().m11())));
        const QImage pic = px > 0 && px < q.picture.width() ? q.picture.scaledToWidth(px, Qt::SmoothTransformation) : q.picture;
        p.drawImage(QRectF(box.center() - QPointF(sz.width() / 2, sz.height() / 2), sz), pic);
    }
    const double ix = q.picture.isNull() ? 15 : 92;
    double iy = y + 1;
    for (const auto &kv : {std::pair<QString, QString>{QStringLiteral("Parça"), q.part}, {QStringLiteral("Malzeme"), q.material}, {QStringLiteral("Kütük"), q.size},
                           {QStringLiteral("Adet"), QString::number(q.quantity)}, {QStringLiteral("Teslim"), q.delivery}}) {
        if (kv.second.isEmpty()) continue;
        sheet::label(p, {ix, iy, 24, 6}, kv.first, 3.2, dim, false, L);
        sheet::label(p, {ix + 24, iy, 195 - ix - 24, 6}, kv.second, 3.8, ink, true, L);
        iy += 8;
    }
    y = std::max(iy, q.picture.isNull() ? 0.0 : y + 58) + 10;

    // Fiyat tablosu
    p.fillRect(QRectF(15, y, 180, 8), QColor(0x2A, 0x33, 0x3E));
    const double cx[5] = {15, 97, 115, 155, 195};
    const char *head[4] = {"Açıklama", "Adet", "Birim fiyat", "Tutar"};
    for (int i = 0; i < 4; ++i) sheet::label(p, {cx[i] + 2, y, cx[i + 1] - cx[i] - 4, 8}, QString::fromUtf8(head[i]), 3.2, Qt::white, true, i ? R : L);
    y += 8;
    const QString cells[4] = {q.part + QStringLiteral(" işleme"), QString::number(q.quantity), money(q.r.unit, q.currency), money(q.r.net, q.currency)};
    for (int i = 0; i < 4; ++i) sheet::label(p, {cx[i] + 2, y, cx[i + 1] - cx[i] - 4, 10}, cells[i], 3.8, ink, false, i ? R : L);
    y += 10;
    p.setPen(QPen(line, 0.3));
    p.drawLine(QPointF(15, y), QPointF(195, y));
    y += 3;
    const auto sum = [&](const QString &a, const QString &b, bool big) {
        const double h = big ? 10 : 7;
        if (big) p.fillRect(QRectF(115, y, 80, h), QColor(q.accent.red(), q.accent.green(), q.accent.blue(), 46));
        sheet::label(p, {117, y, 36, h}, a, big ? 4 : 3.4, big ? ink : dim, big, L);
        sheet::label(p, {145, y, 48, h}, b, big ? 4.8 : 3.8, ink, big, R);
        y += h;
    };
    sum(QStringLiteral("Ara toplam"), money(q.r.net, q.currency), false);
    if (q.vatPct > 0) sum(QStringLiteral("KDV %%1").arg(trNum(q.vatPct, 1)), money(q.r.vat, q.currency), false);
    y += 1;
    sum(QStringLiteral("Toplam"), money(q.r.total, q.currency), true);
    if (q.vatPct <= 0) {
        sheet::label(p, {115, y + 1, 78, 5}, QStringLiteral("KDV dahil değildir."), 3, dim, false, R);
        y += 6;
    }
    y += 10;
    if (!q.valid.isEmpty()) sheet::label(p, {15, y, 180, 5}, QStringLiteral("Teklif %1 tarihine kadar geçerlidir.").arg(q.valid), 3.4, ink, false, L);
    if (!q.note.isEmpty()) sheet::label(p, {15, y + 8, 180, std::max(10.0, 262 - y)}, q.note, 3.4, ink, false, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap);
}

bool writeQuote(const Quote &q, const QString &path) {
    QPdfWriter w(path);
    w.setPageSize(QPageSize(QPageSize::A4));
    w.setPageMargins(QMarginsF(0, 0, 0, 0));
    w.setResolution(300);
    w.setTitle(QStringLiteral("Teklif %1").arg(q.number));
    w.setCreator(QStringLiteral("FurCam"));
    QPainter p;
    if (!p.begin(&w)) return false;
    p.scale(w.width() / 210.0, w.height() / 297.0);
    paintQuote(p, q);
    return p.end();
}

Dialog::Dialog(Job job, QWidget *parent) : QDialog(parent), m_job(std::move(job)) {
    setWindowTitle(QStringLiteral("Süre ve Maliyet"));
    resize(1080, 780);
    const QJsonObject all = load(), mine = all[m_job.module].toObject(), firm = all[QStringLiteral("firma")].toObject();
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(14, 14, 14, 14);
    m_tabs = new QTabWidget;
    v->addWidget(m_tabs, 1);
    const auto spin = [this](double max, int dec, double value, const QString &suffix) {
        auto *s = new QDoubleSpinBox;
        s->setRange(0, max);
        s->setDecimals(dec);
        s->setValue(value);
        s->setSuffix(suffix);
        s->setMinimumWidth(130);
        connect(s, &QDoubleSpinBox::valueChanged, this, [this] { update(); });
        return s;
    };
    const auto title = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setStyleSheet(QStringLiteral("font-family: '%1'; font-size: 19px; font-weight: bold; padding-top: 4px;").arg(art::condensed()));
        return l;
    };
    const auto hint = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setWordWrap(t.size() > 45);
        l->setStyleSheet(QStringLiteral("color: palette(dark);"));
        return l;
    };

    // ---- Maliyet ----
    m_lines = nullptr;  // kurulurken update() çağrılmasın
    auto *page = new QWidget;
    auto *h = new QHBoxLayout(page);
    h->setSpacing(24);
    auto *f = new QFormLayout;
    f->setVerticalSpacing(7);
    f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_qty = new QSpinBox;
    m_qty->setRange(1, 100000);
    m_qty->setMinimumWidth(130);
    connect(m_qty, &QSpinBox::valueChanged, this, [this] { update(); });
    m_cur = new QComboBox;
    m_cur->addItems({QStringLiteral("TL"), QStringLiteral("EUR"), QStringLiteral("USD")});
    m_cur->setCurrentText(all[QStringLiteral("para")].toString(QStringLiteral("TL")));
    connect(m_cur, &QComboBox::currentTextChanged, this, [this] { update(); });
    f->addRow(title(QStringLiteral("İş")));
    f->addRow(QStringLiteral("Adet"), m_qty);
    f->addRow(QStringLiteral("Para birimi"), m_cur);
    f->addRow(title(QStringLiteral("Süre")));
    m_cycle = spin(100000, 1, m_job.cycleMin, QStringLiteral(" dk"));
    f->addRow(QStringLiteral("Parça başı işleme"), m_cycle);
    if (!m_job.cycleNote.isEmpty()) f->addRow(QString(), hint(m_job.cycleNote));
    m_load = spin(10000, 1, mine[QStringLiteral("baglama")].toDouble(3), QStringLiteral(" dk"));
    f->addRow(QStringLiteral("Parça bağlama / çözme"), m_load);
    m_setup = spin(100000, 0, mine[QStringLiteral("hazirlik")].toDouble(60), QStringLiteral(" dk"));
    f->addRow(QStringLiteral("Hazırlık (bir kez)"), m_setup);
    m_rate = spin(1e7, 0, mine[QStringLiteral("saat")].toDouble(), QString());
    m_rate->setToolTip(QStringLiteral("Tezgah + işçilik, bir saat"));
    f->addRow(QStringLiteral("Saat ücreti"), m_rate);
    f->addRow(title(QStringLiteral("Malzeme")));
    m_mat = new QComboBox;
    m_mat->addItems(m_job.materials);
    m_mat->setCurrentIndex(std::clamp(m_job.material, 0, std::max(0, int(m_job.materials.size()) - 1)));
    m_mat->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_mat->setMinimumContentsLength(22);
    f->addRow(QStringLiteral("Cinsi"), m_mat);
    if (!m_job.stockText.isEmpty()) f->addRow(QStringLiteral("Kütük"), new QLabel(m_job.stockText));
    if (m_job.areaCm2 > 0) {
        m_thick = spin(1000, 1, m_job.thickness, QStringLiteral(" mm"));
        connect(m_thick, &QDoubleSpinBox::valueChanged, this, [this] { weigh(); });
        f->addRow(QStringLiteral("Kalınlık"), m_thick);
    }
    m_kg = spin(100000, 3, 0, QStringLiteral(" kg"));
    f->addRow(QStringLiteral("Ağırlık"), m_kg);
    m_kgPrice = spin(1e7, 2, 0, QString());
    f->addRow(QStringLiteral("Kilo fiyatı"), m_kgPrice);
    f->addRow(title(QStringLiteral("Parça başı diğer")));
    m_tool = spin(1e7, 2, m_job.toolPerPart, QString());
    f->addRow(m_job.module == QStringLiteral("tel") ? QStringLiteral("Tel ve sarf") : QStringLiteral("Takım"), m_tool);
    if (m_job.module != QStringLiteral("tel"))
        f->addRow(QString(), hint(m_job.toolPerPart > 0 ? QStringLiteral("Takım Ömrü'nden geldi.") : QStringLiteral("Takım Ömrü'nden de gelebilir.")));
    m_other = spin(1e7, 2, 0, QString());
    m_other->setToolTip(QStringLiteral("Isıl işlem, kaplama, taşlama, nakliye..."));
    f->addRow(QStringLiteral("Kaplama, ısıl işlem"), m_other);
    f->addRow(title(QStringLiteral("Fiyat")));
    m_profit = spin(1000, 0, mine[QStringLiteral("kar")].toDouble(25), QStringLiteral(" %"));
    f->addRow(QStringLiteral("Kâr"), m_profit);
    m_vat = spin(100, 0, all[QStringLiteral("kdv")].toDouble(20), QStringLiteral(" %"));
    f->addRow(QStringLiteral("KDV"), m_vat);
    h->addLayout(f, 4);

    auto *right = new QVBoxLayout;
    right->setSpacing(10);
    m_sum = new QLabel;
    m_sum->setTextFormat(Qt::RichText);
    right->addWidget(m_sum);
    const auto table = [](const QStringList &heads) {
        auto *t = new QTableWidget(0, int(heads.size()));
        t->setHorizontalHeaderLabels(heads);
        t->verticalHeader()->hide();
        t->verticalHeader()->setDefaultSectionSize(30);
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setSelectionMode(QAbstractItemView::NoSelection);
        t->setFocusPolicy(Qt::NoFocus);
        t->setAlternatingRowColors(true);
        t->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        return t;
    };
    auto *lines = table({QStringLiteral("Maliyet"), QStringLiteral("Parça başı"), QStringLiteral("Toplam")});
    lines->setFixedHeight(40 + 7 * 30);
    right->addWidget(lines);
    right->addWidget(title(QStringLiteral("Adet arttıkça")));
    m_breaks = table({QStringLiteral("Adet"), QStringLiteral("Birim fiyat"), QStringLiteral("Toplam (KDV hariç)")});
    m_breaks->setFixedHeight(40 + 5 * 30);
    right->addWidget(m_breaks);
    right->addStretch(1);
    h->addLayout(right, 5);
    m_tabs->addTab(page, QStringLiteral("Maliyet"));

    // ---- Teklif ----
    auto *qp = new QWidget;
    auto *qh = new QHBoxLayout(qp);
    qh->setSpacing(20);
    auto *qf = new QFormLayout;
    const auto edit = [this](const QString &s, const QString &ph) {
        auto *e = new QLineEdit(s);
        e->setPlaceholderText(ph);
        connect(e, &QLineEdit::textChanged, this, [this] { update(); });
        return e;
    };
    m_company = edit(firm[QStringLiteral("ad")].toString(), QStringLiteral("Firma adı"));
    m_contact = edit(firm[QStringLiteral("iletisim")].toString(), QStringLiteral("Adres, telefon"));
    m_customer = edit(QString(), QStringLiteral("Müşteri adı"));
    m_number = edit(QDate::currentDate().toString(QStringLiteral("yyyyMMdd")) + QStringLiteral("-1"), QString());
    m_delivery = edit(QString(), QStringLiteral("ör. 10 iş günü"));
    m_valid = new QSpinBox;
    m_valid->setRange(0, 365);
    m_valid->setValue(all[QStringLiteral("gecerli")].toInt(15));
    m_valid->setSuffix(QStringLiteral(" gün"));
    m_valid->setSpecialValueText(QStringLiteral("yazılmasın"));
    connect(m_valid, &QSpinBox::valueChanged, this, [this] { update(); });
    m_note = new QPlainTextEdit(all[QStringLiteral("not")].toString());
    m_note->setMaximumHeight(110);
    connect(m_note, &QPlainTextEdit::textChanged, this, [this] { update(); });
    qf->addRow(QStringLiteral("Firmanız"), m_company);
    qf->addRow(QStringLiteral("İletişim"), m_contact);
    qf->addRow(QStringLiteral("Müşteri"), m_customer);
    qf->addRow(QStringLiteral("Teklif no"), m_number);
    qf->addRow(QStringLiteral("Teslim"), m_delivery);
    qf->addRow(QStringLiteral("Geçerlilik"), m_valid);
    qf->addRow(QStringLiteral("Not"), m_note);
    auto *qv = new QVBoxLayout;
    qv->addLayout(qf);
    qv->addWidget(hint(QStringLiteral("Teklifte yalnız birim fiyat, KDV ve toplam görünür. Saat ücreti, malzeme maliyeti ve kâr oranı yazılmaz.")));
    qv->addStretch(1);
    qh->addLayout(qv, 4);
    m_preview = new QLabel;
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setFixedSize(440, 624);
    m_preview->setStyleSheet(QStringLiteral("border: 1px solid palette(mid); background: white;"));
    qh->addWidget(m_preview, 0, Qt::AlignTop);
    m_tabs->addTab(qp, QStringLiteral("Teklif"));

    auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
    auto *save = bb->addButton(QStringLiteral("Teklif PDF kaydet…"), QDialogButtonBox::ActionRole);
    auto *open = bb->addButton(QStringLiteral("Kaydet ve aç"), QDialogButtonBox::ActionRole);
    save->setIcon(art::line(QStringLiteral("save")));
    open->setIcon(art::line(QStringLiteral("printer")));
    connect(save, &QPushButton::clicked, this, [this] { savePdf(false); });
    connect(open, &QPushButton::clicked, this, [this] { savePdf(true); });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(bb);
    m_lines = lines;
    connect(m_mat, &QComboBox::currentIndexChanged, this, [this] { materialChanged(); });
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] { update(); });
    materialChanged();
    weigh();
}

void Dialog::materialChanged() {
    m_kgPrice->setValue(load()[QStringLiteral("kilo")].toObject()[m_mat->currentText()].toDouble());
    weigh();
}

void Dialog::weigh() {
    const double vol = m_thick ? m_job.areaCm2 * m_thick->value() / 10 : m_job.volumeCm3;
    const size_t k = size_t(std::max(0, m_mat->currentIndex()));
    if (vol > 0) m_kg->setValue(weightKg(vol, k < m_job.densities.size() ? m_job.densities[k] : 7.85));
    update();
}

Input Dialog::input() const {
    Input in;
    in.quantity = m_qty->value();
    in.cycleMin = m_cycle->value();
    in.loadMin = m_load->value();
    in.setupMin = m_setup->value();
    in.hourRate = m_rate->value();
    in.kg = m_kg->value();
    in.kgPrice = m_kgPrice->value();
    in.toolPerPart = m_tool->value();
    in.otherPerPart = m_other->value();
    in.profitPct = m_profit->value();
    in.vatPct = m_vat->value();
    return in;
}

Quote Dialog::quote() const {
    Quote q;
    q.company = m_company->text().trimmed();
    q.contact = m_contact->text().trimmed();
    q.customer = m_customer->text().trimmed();
    q.number = m_number->text().trimmed();
    q.date = QDate::currentDate().toString(QStringLiteral("dd.MM.yyyy"));
    if (m_valid->value() > 0) q.valid = QDate::currentDate().addDays(m_valid->value()).toString(QStringLiteral("dd.MM.yyyy"));
    q.delivery = m_delivery->text().trimmed();
    q.note = m_note->toPlainText().trimmed();
    q.part = m_job.part.isEmpty() ? QStringLiteral("Parça") : m_job.part;
    if (!m_mat->currentText().startsWith(QLatin1Char('<'))) q.material = m_mat->currentText();  // "< Yok >"
    q.size = m_job.stockText;
    if (m_thick) q.size += QStringLiteral(" × %1 mm").arg(trNum(m_thick->value(), 1));
    q.currency = m_cur->currentText();
    q.quantity = m_qty->value();
    q.vatPct = m_vat->value();
    q.r = compute(input());
    q.picture = m_job.picture;
    q.accent = m_job.accent;
    return q;
}

void Dialog::update() {
    if (!m_lines) return;
    const Input in = input();
    const Result r = compute(in);
    const QString c = m_cur->currentText();
    const int n = in.quantity;
    m_sum->setText(QStringLiteral("<div style='font-size:15px'>Birim fiyat</div><div style='font-size:34px; font-weight:bold'>%1</div>"
                                  "<div style='font-size:15px'>%2 adet: <b>%3</b> + KDV = <b>%4</b><br>İşin tezgahta süresi: %5</div>")
                       .arg(money(r.unit, c)).arg(n).arg(money(r.net, c), money(r.total, c), hours(r.lotHours)) +
                   (in.hourRate <= 0 ? QStringLiteral("<div style='color:#c05a00; font-size:15px'>Saat ücretini girin, sonraki açılışta hazır gelir.</div>") : QString()));
    const std::pair<QString, double> rows[] = {{QStringLiteral("Tezgah ve işçilik"), r.machine}, {QStringLiteral("Hazırlık"), r.setup}, {QStringLiteral("Malzeme"), r.material},
                                               {m_job.module == QStringLiteral("tel") ? QStringLiteral("Tel ve sarf") : QStringLiteral("Takım"), r.tool},
                                               {QStringLiteral("Kaplama, ısıl işlem"), r.other}, {QStringLiteral("Toplam maliyet"), r.cost}, {QStringLiteral("Kâr"), r.profit}};
    const auto put = [](QTableWidget *t, int row, const QStringList &cells, bool bold) {
        for (int k = 0; k < cells.size(); ++k) {
            auto *i = new QTableWidgetItem(cells[k]);
            i->setTextAlignment(Qt::AlignVCenter | (k ? Qt::AlignRight : Qt::AlignLeft));
            QFont f = i->font();
            f.setBold(bold);
            i->setFont(f);
            t->setItem(row, k, i);
        }
    };
    m_lines->setRowCount(7);
    for (int i = 0; i < 7; ++i) put(m_lines, i, {rows[i].first, money(rows[i].second, c), money(rows[i].second * n, c)}, i == 5);
    std::vector<int> qs{1, 5, 10, 50, 100};
    if (std::find(qs.begin(), qs.end(), n) == qs.end()) {
        qs[size_t(std::min_element(qs.begin(), qs.end(), [n](int a, int b) { return std::abs(a - n) < std::abs(b - n); }) - qs.begin())] = n;
        std::sort(qs.begin(), qs.end());
    }
    m_lines->setCurrentItem(nullptr);
    m_breaks->setCurrentItem(nullptr);
    m_breaks->setRowCount(int(qs.size()));
    for (int i = 0; i < int(qs.size()); ++i) {
        Input k = in;
        k.quantity = qs[size_t(i)];
        const Result b = compute(k);
        put(m_breaks, i, {QString::number(k.quantity), money(b.unit, c), money(b.net, c)}, k.quantity == n);
    }
    if (m_tabs->currentIndex() == 1) {
        const double dpr = devicePixelRatioF();
        QImage img(QSize(438, 620) * dpr, QImage::Format_RGB32);
        img.fill(Qt::white);
        QPainter p(&img);
        p.scale(img.width() / 210.0, img.width() / 210.0);
        paintQuote(p, quote());
        p.end();
        img.setDevicePixelRatio(dpr);
        m_preview->setPixmap(QPixmap::fromImage(img));
    }
}

void Dialog::showQuote() { m_tabs->setCurrentIndex(1); }

void Dialog::done(int r) {
    // Ücretler ve firma bilgisi sonraki iş için saklanır
    QJsonObject all = load(), mine = all[m_job.module].toObject(), firm, kilo = all[QStringLiteral("kilo")].toObject();
    mine[QStringLiteral("saat")] = m_rate->value();
    mine[QStringLiteral("baglama")] = m_load->value();
    mine[QStringLiteral("hazirlik")] = m_setup->value();
    mine[QStringLiteral("kar")] = m_profit->value();
    all[m_job.module] = mine;
    if (m_kgPrice->value() > 0) kilo[m_mat->currentText()] = m_kgPrice->value();
    all[QStringLiteral("kilo")] = kilo;
    firm[QStringLiteral("ad")] = m_company->text();
    firm[QStringLiteral("iletisim")] = m_contact->text();
    all[QStringLiteral("firma")] = firm;
    all[QStringLiteral("para")] = m_cur->currentText();
    all[QStringLiteral("kdv")] = m_vat->value();
    all[QStringLiteral("gecerli")] = m_valid->value();
    all[QStringLiteral("not")] = m_note->toPlainText();
    QSaveFile f(opmem::dataFile(kFile));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(all).toJson());
        f.commit();
    }
    QDialog::done(r);
}

void Dialog::savePdf(bool open) {
    const Quote q = quote();
    if (q.r.unit <= 0) {
        QMessageBox::information(this, windowTitle(), QStringLiteral("Fiyat sıfır. Önce saat ücretini ve malzemeyi girin."));
        return;
    }
    const QString f = QFileDialog::getSaveFileName(this, QStringLiteral("Teklif PDF kaydet"), m_job.path + QStringLiteral("Teklif %1 %2.pdf").arg(q.number, q.part), QStringLiteral("PDF (*.pdf)"));
    if (f.isEmpty()) return;
    if (!writeQuote(q, f)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Dosya yazılamadı (başka programda açık olabilir):\n%1").arg(f));
        return;
    }
    if (open) QDesktopServices::openUrl(QUrl::fromLocalFile(f));
}

}  // namespace cost
