#include "TrialDialog.h"
#include "DialogUndo.h"
#include "Art.h"
#include "SafeFile.h"
#include "Theme.h"

#include <QButtonGroup>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSpinBox>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace trial {
namespace {

QString stateText(const Result &r) {
    const QString day = r.date.isValid() ? QStringLiteral(" · ") + r.date.toString(QStringLiteral("dd.MM.yyyy")) : QString();
    return r.state == State::Works ? QStringLiteral("Çalıştı") + day : r.state == State::Problem ? QStringLiteral("Sorun var") + day : QStringLiteral("Denenmedi");
}
QString stateColor(State s) {
    const bool dark = currentTheme().dark;
    return s == State::Works ? (dark ? QStringLiteral("#5CC98A") : QStringLiteral("#1D7F46")) : s == State::Problem ? (dark ? QStringLiteral("#FF8A7A") : QStringLiteral("#C0392B")) : currentTheme().ribbon.dim.name();
}
QLabel *heading(const QString &t) {
    auto *l = new QLabel(t);
    l->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 16px;").arg(art::condensed()));
    return l;
}

}  // namespace

Dialog::Dialog(Program p, Machine m, QWidget *parent) : QDialog(parent), m_program(p), m_m(std::move(m)) {
    setWindowTitle(QStringLiteral("Tezgah Denemeleri"));
    const QSize room = parent ? parent->screen()->availableSize() * 0.92 : QSize(1080, 720);
    resize(QSize(1080, 720).boundedTo(room));
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *lead = new QLabel(QStringLiteral("Bu kodlar tezgahta henüz doğrulanmadı. Kısa programı boşta çalıştır, sonucu işaretle. "
                                           "\"Çalıştı\" dediğin kod için kaydederken uyarı çıkmaz."));
    lead->setWordWrap(true);
    v->addWidget(lead);
    auto *h = new QHBoxLayout;
    h->setSpacing(14);
    v->addLayout(h, 1);
    m_list = new QListWidget;
    m_list->setFixedWidth(290);
    m_list->setWordWrap(true);
    m_list->setSpacing(3);
    h->addWidget(m_list);
    auto *mid = new QVBoxLayout;
    mid->setSpacing(8);
    h->addLayout(mid, 5);
    m_title = heading(QString());
    m_title->setWordWrap(true);
    mid->addWidget(m_title);
    m_state = new QLabel;
    mid->addWidget(m_state);
    m_info = new QTextBrowser;
    m_info->setFrameShape(QFrame::NoFrame);
    m_info->viewport()->setAutoFillBackground(false);
    mid->addWidget(m_info, 1);
    mid->addWidget(heading(QStringLiteral("Sonuç")));
    auto *row = new QHBoxLayout;
    mid->addLayout(row);
    auto *group = new QButtonGroup(this);
    const char *names[] = {"Denenmedi", "Çalıştı", "Sorun var"};
    for (int i : {1, 2, 0}) {
        auto *b = m_buttons[i] = new QPushButton(QString::fromUtf8(names[i]));
        b->setCheckable(true);
        b->setAutoDefault(false);
        group->addButton(b, i);
        row->addWidget(b);
    }
    row->addStretch(1);
    m_note = new QLineEdit;
    m_note->setPlaceholderText(QStringLiteral("Not: alarm numarası, ne oldu"));
    mid->addWidget(m_note);
    auto *right = new QVBoxLayout;
    right->setSpacing(8);
    h->addLayout(right, 4);
    auto *top = new QHBoxLayout;
    right->addLayout(top);
    top->addWidget(heading(QStringLiteral("Deneme programı")), 1);
    if (p == Program::Lathe) {
        top->addWidget(new QLabel(QStringLiteral("İstasyon")));
        m_station = new QSpinBox;
        m_station->setRange(1, 24);
        m_station->setValue(m_m.station);
        top->addWidget(m_station);
        connect(m_station, &QSpinBox::valueChanged, this, [this](int n) { m_m.station = n, refreshCode(); });
    }
    m_code = new QPlainTextEdit;
    m_code->setReadOnly(true);
    m_code->setFont(QFont(QStringLiteral("FurCam Mono"), 10));
    m_code->setLineWrapMode(QPlainTextEdit::NoWrap);
    right->addWidget(m_code, 1);
    auto *foot = new QHBoxLayout;
    v->addLayout(foot);
    foot->addStretch(1);
    auto *close = new QPushButton(QStringLiteral("Kapat"));
    close->setAutoDefault(false);
    auto *write = new QPushButton(QStringLiteral("Programı kaydet…"));
    write->setObjectName(QStringLiteral("ok"));
    write->setAutoDefault(false);
    foot->addWidget(close);
    foot->addWidget(write);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(this, &QDialog::finished, this, &Dialog::keepNote);
    connect(write, &QPushButton::clicked, this, &Dialog::save);
    connect(group, &QButtonGroup::idClicked, this, [this](int i) { mark(State(i)); });
    connect(m_note, &QLineEdit::editingFinished, this, &Dialog::keepNote);
    for (const Item *i : trial::items(p)) {
        auto *it = new QListWidgetItem(m_list);
        it->setData(Qt::UserRole, i->id);
    }
    refreshList();
    connect(m_list, &QListWidget::currentRowChanged, this, &Dialog::showItem);
    m_list->setCurrentRow(0);
    // İşaretler ve notlar: açık satır değişince alanlar da değişir, bu yüzden alanlar değil sonuçlar izlenir
    setProperty("fcOnlyKept", true);
    m_note->setProperty("fcKept", true);
    using Results = std::vector<std::pair<QString, Result>>;
    const auto results = [p] {
        Results l;
        for (const Item *i : trial::items(p)) l.push_back({i->id, trial::result(i->id)});
        return l;
    };
    dialogundo::addExtra(this, {[this, results] {
                                    keepNote();
                                    QByteArray k;
                                    for (const auto &[id, r] : results()) k += id.toUtf8() + ' ' + QByteArray::number(int(r.state)) + ' ' + r.note.toUtf8() + '\n';
                                    return k;
                                },
                                [results] { return std::make_shared<const Results>(results()); },
                                [this](const void *q) {
                                    int row = m_list->currentRow(), i = 0;
                                    for (const auto &[id, r] : *static_cast<const Results *>(q)) {
                                        const Result now = trial::result(id);
                                        if (now.state != r.state || now.note != r.note) row = i;  // değişen satır açılır
                                        trial::setResult(id, r);
                                        ++i;
                                    }
                                    m_id.clear();  // eski not yeniden yazılmasın
                                    refreshList();
                                    const QSignalBlocker quiet(m_list);
                                    m_list->setCurrentRow(row);
                                    showItem(row);
                                }});
}

void Dialog::refreshList() {
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem *it = m_list->item(i);
        const QString id = it->data(Qt::UserRole).toString();
        const Result r = trial::result(id);
        it->setText(trial::find(id)->title + QLatin1Char('\n') + stateText(r));
        it->setIcon(art::line(r.state == State::Works ? QStringLiteral("circle-check") : r.state == State::Problem ? QStringLiteral("triangle-alert") : QStringLiteral("circle")));
    }
}

void Dialog::showItem(int row) {
    keepNote();
    const QListWidgetItem *it = m_list->item(row);
    if (!it) return;
    m_id = it->data(Qt::UserRole).toString();
    const Item &i = *trial::find(m_id);
    const Result r = trial::result(m_id);
    m_title->setText(i.title);
    m_state->setText(QStringLiteral("<span style='color:%1'><b>%2</b></span>").arg(stateColor(r.state), stateText(r)));
    auto list = [](const QString &tag, const QStringList &l) {
        QString h = QStringLiteral("<%1 style='margin-top:2px'>").arg(tag);
        for (const QString &s : l) h += QStringLiteral("<li style='margin-bottom:4px'>%1</li>").arg(s.toHtmlEscaped());
        return h + QStringLiteral("</%1>").arg(tag);
    };
    m_info->setHtml(QStringLiteral("<p>%1</p><p style='margin-bottom:0'><b>Çalıştırmadan önce</b></p>%2<p style='margin-bottom:0'><b>Görmen gereken</b></p>%3")
                        .arg(i.what.toHtmlEscaped(), list(QStringLiteral("ol"), i.prepare), list(QStringLiteral("ul"), i.expect)));
    m_note->setText(r.note);
    m_buttons[int(r.state)]->setChecked(true);
    refreshCode();
}

void Dialog::refreshCode() { m_code->setPlainText(trial::code(m_id, m_m)); }
QString Dialog::text() const { return m_code->toPlainText(); }

void Dialog::select(const QString &id) {
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->data(Qt::UserRole).toString() == id) m_list->setCurrentRow(i);
}

void Dialog::keepNote() {
    if (m_id.isEmpty()) return;
    Result r = trial::result(m_id);
    if (r.note == m_note->text().trimmed()) return;
    r.note = m_note->text().trimmed();
    trial::setResult(m_id, r);
}

void Dialog::mark(State s) {
    keepNote();
    Result r = trial::result(m_id);
    r.state = s;
    r.date = s == State::Untried ? QDate() : QDate::currentDate();
    trial::setResult(m_id, r);
    m_buttons[int(s)]->setChecked(true);
    m_state->setText(QStringLiteral("<span style='color:%1'><b>%2</b></span>").arg(stateColor(s), stateText(r)));
    refreshList();
}

void Dialog::save() {
    QSettings q;
    const QString dir = q.value(QStringLiteral("deneme/klasor")).toString();
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Deneme programını kaydet"), (dir.isEmpty() ? QString() : dir + QLatin1Char('/')) + QStringLiteral("deneme-%1.nc").arg(m_id),
                                                      QStringLiteral("NC (*.nc *.tap *.txt);;Tüm dosyalar (*)"));
    if (path.isEmpty()) return;
    q.setValue(QStringLiteral("deneme/klasor"), QFileInfo(path).absolutePath());
    QString out = trial::code(m_id, m_m), err;
    out.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    if (!safefile::write(path, out.toLatin1(), &err)) QMessageBox::warning(this, windowTitle(), err);
}

}  // namespace trial
