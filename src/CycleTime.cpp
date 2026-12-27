#include "CycleTime.h"
#include "DialogUndo.h"
#include "Art.h"
#include "Theme.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace cycle {
namespace {
QString key(const QString &module) { return QStringLiteral("sure/") + module; }

QString clock(double s) {
    const long t = std::lround(std::max(0.0, s));
    if (t >= 3600) return QStringLiteral("%1:%2:%3").arg(t / 3600).arg(t % 3600 / 60, 2, 10, QLatin1Char('0')).arg(t % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QLatin1Char('0'));
}
QString times(double f) { return QStringLiteral("×%1").arg(QString::number(f, 'f', 2).replace(QLatin1Char('.'), QLatin1Char(','))); }

bool usable(const Measured &m) { return m.cut > 1 && m.measured > m.change + 1; }
double ratio(const Measured &m) { return (m.measured - m.change) / m.cut; }
}  // namespace

double Settings::factor() const {
    if (!correct) return 1;
    std::vector<double> r;
    for (const Measured &m : list)
        if (usable(m)) r.push_back(ratio(m));
    if (r.empty()) return 1;
    std::sort(r.begin(), r.end());
    const size_t n = r.size();
    return std::clamp(n % 2 ? r[n / 2] : 0.5 * (r[n / 2 - 1] + r[n / 2]), 0.3, 5.0);
}

Settings defaults(const QString &module) {
    Settings s;
    if (module == QStringLiteral("torna")) s.toolChange = 3;
    return s;
}

Settings load(const QString &module) {
    Settings s = defaults(module);
    const QJsonObject o = QJsonDocument::fromJson(QSettings().value(key(module)).toByteArray()).object();
    s.rapidXY = std::clamp(o["hizliXY"].toDouble(s.rapidXY), 500.0, 200000.0);
    s.rapidZ = std::clamp(o["hizliZ"].toDouble(s.rapidZ), 500.0, 200000.0);
    s.accel = std::clamp(o["ivme"].toDouble(s.accel), 50.0, 30000.0);
    s.toolChange = std::clamp(o["takim"].toDouble(s.toolChange), 0.0, 600.0);
    s.correct = o["duzelt"].toBool(true);
    for (const QJsonValue &v : o["olcum"].toArray()) {
        const QJsonObject m = v.toObject();
        s.list.push_back({QDate::fromString(m["tarih"].toString(), Qt::ISODate), m["ad"].toString(), m["kesme"].toDouble(), m["degisim"].toDouble(), m["olculen"].toDouble()});
    }
    return s;
}

void save(const QString &module, const Settings &s) {
    QJsonObject o;
    o["hizliXY"] = s.rapidXY;
    o["hizliZ"] = s.rapidZ;
    o["ivme"] = s.accel;
    o["takim"] = s.toolChange;
    o["duzelt"] = s.correct;
    QJsonArray a;
    for (const Measured &m : s.list) {
        QJsonObject x;
        x["tarih"] = m.date.toString(Qt::ISODate);
        x["ad"] = m.name;
        x["kesme"] = m.cut;
        x["degisim"] = m.change;
        x["olculen"] = m.measured;
        a.append(x);
    }
    o["olcum"] = a;
    QSettings().setValue(key(module), QJsonDocument(o).toJson(QJsonDocument::Compact));
}

double parseTime(const QString &text) {
    const QStringList p = text.trimmed().split(QLatin1Char(':'));
    if (p.size() > 3 || p.isEmpty()) return -1;
    double t = 0;
    for (int i = 0; i < p.size(); ++i) {
        bool ok = false;
        const double v = QString(p[i]).trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        if (!ok || v < 0 || (i > 0 && v >= 60)) return -1;
        t = t * 60 + v;
    }
    return p.size() == 1 ? t * 60 : t;  // tek sayı: dakika
}

Dialog::Dialog(const QString &module, const QString &program, std::function<Estimate(const Settings &)> estimate, QWidget *parent)
    : QDialog(parent), m_module(module), m_program(program), m_estimate(std::move(estimate)) {
    setWindowTitle(QStringLiteral("Tezgah Süresi"));
    resize(680, 620);
    const Settings s = load(module);
    m_list = s.list;
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto title = [&](const QString &t) {
        auto *l = new QLabel(t);
        l->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 16px;").arg(art::condensed()));
        v->addWidget(l);
    };
    auto spin = [&](double lo, double hi, double step, int dec, double val, const QString &suffix) {
        auto *b = new QDoubleSpinBox;
        b->setRange(lo, hi);
        b->setSingleStep(step);
        b->setDecimals(dec);
        b->setValue(val);
        b->setSuffix(suffix);
        b->setMinimumWidth(150);
        connect(b, &QDoubleSpinBox::valueChanged, this, &Dialog::refresh);
        return b;
    };
    const bool mill = module == QStringLiteral("freze");
    title(QStringLiteral("Tezgahın hızları"));
    auto *f = new QFormLayout;
    f->setHorizontalSpacing(18);
    m_rapidXY = spin(0.5, 200, 1, 1, s.rapidXY / 1000, QStringLiteral(" m/dk"));
    m_rapidZ = spin(0.5, 200, 1, 1, s.rapidZ / 1000, QStringLiteral(" m/dk"));
    m_accel = spin(50, 30000, 100, 0, s.accel, QStringLiteral(" mm/sn²"));
    m_accel->setToolTip(QStringLiteral("Kısa hareketli 3D işlerde süreyi en çok bu belirler. Bilmiyorsanız olduğu gibi bırakın, ölçülen süre düzeltir."));
    m_change = spin(0, 600, 0.5, 1, s.toolChange, QStringLiteral(" sn"));
    f->addRow(mill ? QStringLiteral("Hızlı hareket X / Y") : QStringLiteral("Hızlı hareket"), m_rapidXY);
    if (mill) {
        f->addRow(QStringLiteral("Hızlı hareket Z"), m_rapidZ);
        f->addRow(QStringLiteral("İvme"), m_accel);
    } else {
        m_rapidZ->setParent(this);
        m_accel->setParent(this);
        m_rapidZ->hide();
        m_accel->hide();
    }
    f->addRow(QStringLiteral("Takım değişimi"), m_change);
    v->addLayout(f);

    title(QStringLiteral("Tezgahta ölçülen süreler"));
    auto *info = new QLabel(QStringLiteral("Program bitince tezgahın gösterdiği süreyi yazın. Sonraki tahminler ve maliyet hesabı bu ölçümlere göre düzeltilir."));
    info->setWordWrap(true);
    v->addWidget(info);
    auto *row = new QHBoxLayout;
    auto *name = new QLabel(program.isEmpty() ? QStringLiteral("Açık program yok") : program);
    name->setStyleSheet(QStringLiteral("font-weight: bold;"));
    row->addWidget(name, 1);
    m_time = new QLineEdit;
    m_time->setObjectName(QStringLiteral("olculen"));
    m_time->setPlaceholderText(QStringLiteral("dk:sn  ör. 14:30"));
    m_time->setFixedWidth(150);
    row->addWidget(m_time);
    auto *add = new QPushButton(QStringLiteral("Ölçümü ekle"));
    add->setAutoDefault(false);
    add->setObjectName(QStringLiteral("olcumEkle"));
    row->addWidget(add);
    v->addLayout(row);
    connect(add, &QPushButton::clicked, this, &Dialog::addMeasured);
    connect(m_time, &QLineEdit::returnPressed, this, &Dialog::addMeasured);
    m_table = new QTableWidget(0, 6);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Tarih"), QStringLiteral("Program"), QStringLiteral("Tahmin"), QStringLiteral("Ölçülen"), QStringLiteral("Oran"), QString()});
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(32);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (const auto &w : {std::pair<int, int>{0, 100}, {2, 85}, {3, 85}, {4, 75}, {5, 44}}) m_table->setColumnWidth(w.first, w.second);
    v->addWidget(m_table, 1);
    m_correct = new QCheckBox(QStringLiteral("Tahminleri ölçümlere göre düzelt"));
    m_correct->setChecked(s.correct);
    makeSwitch(m_correct);
    connect(m_correct, &QCheckBox::toggled, this, &Dialog::refresh);
    v->addWidget(m_correct);
    m_result = new QLabel;
    m_result->setWordWrap(true);
    v->addWidget(m_result);
    auto *box = new QDialogButtonBox;
    v->addWidget(box);
    QPushButton *ok = box->addButton(QStringLiteral("Tamam"), QDialogButtonBox::AcceptRole);
    ok->setObjectName(QStringLiteral("ok"));
    ok->setDefault(true);
    box->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole)->setAutoDefault(false);
    connect(box, &QDialogButtonBox::accepted, this, [this] {
        if (!m_time->text().trimmed().isEmpty()) {  // yazılıp eklenmemiş ölçüm (Enter Tamam'a da basar)
            const size_t n = m_list.size();
            addMeasured();
            if (m_list.size() == n) return;
        }
        save(m_module, settings());
        accept();
    });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    refresh();
    m_table->setProperty("fcKept", true);
    dialogundo::keep(this, &m_list, [this] {
        QByteArray k;
        for (const Measured &m : m_list) k += m.date.toString(Qt::ISODate).toUtf8() + m.name.toUtf8() + ' ' + QByteArray::number(m.cut) + ' ' + QByteArray::number(m.measured) + '\n';
        return k;
    }, [this] { refresh(); });
}

Settings Dialog::settings() const {
    Settings s;
    s.rapidXY = m_rapidXY->value() * 1000;
    s.rapidZ = m_rapidZ->value() * 1000;
    s.accel = m_accel->value();
    s.toolChange = m_change->value();
    s.correct = m_correct->isChecked();
    s.list = m_list;
    return s;
}

void Dialog::addMeasured() {
    if (m_time->text().trimmed().isEmpty()) return;
    const double t = parseTime(m_time->text());
    const Estimate e = m_estimate(settings());
    Measured m{QDate::currentDate(), m_program, e.cut, e.change, t};
    if (t < 0 || !usable(m)) {
        m_result->setText(e.cut <= 1 ? QStringLiteral("⚠ Önce programı hesaplayın: ölçüm tahminle karşılaştırılır.")
                                     : QStringLiteral("⚠ Süre anlaşılmadı. Dakika:saniye yazın, ör. 14:30 (takım değişimleri dahil)."));
        return;
    }
    if (ratio(m) < 0.2 || ratio(m) > 8) {
        m_result->setText(QStringLiteral("⚠ Ölçülen süre tahminin çok dışında (tahmin %1). Yazdığınız süreyi kontrol edin.").arg(clock(e.cut + e.change)));
        return;
    }
    // Aynı program yeniden ölçüldüyse yenisi geçerli
    m_list.erase(std::remove_if(m_list.begin(), m_list.end(), [&](const Measured &x) { return x.name == m.name && std::abs(x.cut - m.cut) < 0.5; }), m_list.end());
    m_list.insert(m_list.begin(), m);
    if (m_list.size() > 50) m_list.resize(50);
    m_time->clear();
    refresh();
}

void Dialog::refresh() {
    if (!m_result) return;
    m_table->setRowCount(int(m_list.size()));
    for (int r = 0; r < int(m_list.size()); ++r) {
        const Measured &m = m_list[size_t(r)];
        const QStringList cells{m.date.toString(QStringLiteral("dd.MM.yyyy")), m.name, clock(m.cut + m.change), clock(m.measured), usable(m) ? times(ratio(m)) : QStringLiteral("?")};
        for (int c = 0; c < cells.size(); ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            if (c >= 2) it->setTextAlignment(Qt::AlignCenter);
            m_table->setItem(r, c, it);
        }
        auto *del = new QToolButton;
        del->setIcon(art::line(QStringLiteral("trash-2")));
        del->setToolTip(QStringLiteral("Bu ölçümü sil"));
        del->setAutoRaise(true);
        connect(del, &QToolButton::clicked, this, [this, r] {
            m_list.erase(m_list.begin() + r);
            QMetaObject::invokeMethod(this, &Dialog::refresh, Qt::QueuedConnection);  // düğme kendi işlevi içinde silinmesin
        });
        if (QWidget *old = m_table->cellWidget(r, 5)) old->hide();  // silinene kadar ilk hücrede görünmesin
        m_table->setCellWidget(r, 5, del);
    }
    const Settings s = settings();
    const Estimate e = m_estimate(s);
    const double k = s.factor();
    QString t;
    if (e.cut > 0) t = QStringLiteral("Bu programın tahmini: <b>%1</b>").arg(clock(e.cut * k + e.change));
    if (std::abs(k - 1) > 0.004) t += (t.isEmpty() ? QString() : QStringLiteral(" &nbsp; ")) + QStringLiteral("(kesme süresi %1, ölçümlerin ortancası)").arg(times(k));
    m_result->setText(t);
}

}  // namespace cycle
