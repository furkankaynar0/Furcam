#include "JobArchiveDialog.h"
#include "Art.h"
#include "ProjectGuard.h"
#include "SafeFile.h"
#include "Theme.h"
#include "Thumbnail.h"

#include <QApplication>
#include <QCheckBox>
#include <QCompleter>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>

namespace archive {
namespace {

const char kProp[] = "furcamArsiv";  // pencerede açık işin arşiv kimliği: müşteri, parça, revizyon, iş adı

QString jobName(const Hooks &h) {
    const QString n = h.guard ? h.guard->hooks().displayName() : QString();
    return n.endsWith(QLatin1Char('.') + h.suffix, Qt::CaseInsensitive) ? n.chopped(h.suffix.size() + 1) : n;
}
void remember(QWidget *w, const Info &i, const QString &name) { w->setProperty(kProp, QStringList{i.customer, i.part, i.revision, name}); }

QLabel *heading(const QString &t) {
    auto *l = new QLabel(t);
    l->setStyleSheet(QStringLiteral("font-family: '%1'; font-weight: bold; font-size: 16px;").arg(art::condensed()));
    return l;
}
QString revText(const QString &r) { return r.isEmpty() ? QString() : QStringLiteral("Rev %1").arg(r); }
void status(QWidget *w, const QString &t) {
    if (auto *m = qobject_cast<QMainWindow *>(w)) m->statusBar()->showMessage(t, 12000);
}
}  // namespace

// ---------------------------------------------------------------------------- Arşive kaydet
SaveDialog::SaveDialog(const Hooks &h, QWidget *window) : QDialog(window), m_h(h), m_window(window), m_jobs(scan(root(), h.program)) {
    setWindowTitle(QStringLiteral("Arşive Kaydet"));
    setMinimumWidth(560);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    v->addWidget(heading(jobName(h)));
    auto *f = new QFormLayout;
    f->setHorizontalSpacing(16);
    f->setVerticalSpacing(8);
    v->addLayout(f);
    auto line = [&](const QString &label, const QString &hint) {
        auto *e = new QLineEdit;
        e->setPlaceholderText(hint);
        f->addRow(label, e);
        connect(e, &QLineEdit::textChanged, this, &SaveDialog::refresh);
        return e;
    };
    m_customer = line(QStringLiteral("Müşteri"), QStringLiteral("boş bırakılabilir"));
    m_part = line(QStringLiteral("Parça no / adı"), QString());
    m_revision = line(QStringLiteral("Revizyon"), QStringLiteral("ör. A, 2"));
    m_note = line(QStringLiteral("Not"), QStringLiteral("bu kayıtta ne değişti"));
    QStringList customers;
    for (const Job &j : m_jobs)
        if (!j.info.customer.isEmpty() && !customers.contains(j.info.customer)) customers << j.info.customer;
    auto *comp = new QCompleter(customers, this);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    m_customer->setCompleter(comp);
    m_nc = new QCheckBox(QStringLiteral("NC kodunu da koy"));
    m_nc->setChecked(true);
    makeSwitch(m_nc);
    f->addRow(QString(), m_nc);
    if (h.sheet) {
        m_sheet = new QCheckBox(QStringLiteral("Tezgah kağıdını (PDF) da koy"));
        m_sheet->setChecked(true);
        makeSwitch(m_sheet);
        f->addRow(QString(), m_sheet);
    }
    m_state = new QLabel;
    m_state->setWordWrap(true);
    m_state->setMinimumHeight(44);
    m_state->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    v->addWidget(m_state);
    auto *box = new QDialogButtonBox;
    v->addWidget(box);
    m_ok = box->addButton(QStringLiteral("Arşive kaydet"), QDialogButtonBox::AcceptRole);
    m_ok->setObjectName(QStringLiteral("ok"));
    m_ok->setDefault(true);
    box->addButton(QStringLiteral("Vazgeç"), QDialogButtonBox::RejectRole)->setAutoDefault(false);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Bu iş arşivden açıldıysa ya da aynı adla kaydı varsa bilgileri gelir
    Info i;
    i.part = jobName(h);
    const QStringList p = window ? window->property(kProp).toStringList() : QStringList();
    if (p.size() == 4 && p[3] == jobName(h)) i.customer = p[0], i.part = p[1], i.revision = p[2];
    else
        for (const Job &j : m_jobs)
            if (j.info.name == jobName(h)) {
                i = j.info;
                break;
            }
    fill(i);
}

void SaveDialog::fill(const Info &i) {
    m_customer->setText(i.customer);
    m_part->setText(i.part);
    m_revision->setText(i.revision);
    refresh();
}

void SaveDialog::refresh() {
    if (!m_ok) return;
    m_ok->setEnabled(!m_part->text().trimmed().isEmpty());
    int saves = 0;
    QDateTime last;
    const auto same = [](const QString &a, const QString &b) { return safeName(a).compare(safeName(b), Qt::CaseInsensitive) == 0; };
    for (const Job &j : m_jobs)
        if (same(j.info.customer, m_customer->text()) && same(j.info.part, m_part->text()) && same(j.info.revision, m_revision->text())) saves = int(j.saves.size()), last = j.saves.front().when;
    m_state->setText((saves ? QStringLiteral("Bu işin %1 kaydı var, sonuncusu %2. Yenisi yanına eklenir, eskiler durur.").arg(saves).arg(last.toString(QStringLiteral("dd.MM.yyyy HH:mm")))
                            : QStringLiteral("Arşivde yeni iş olarak açılır.")) +
                     QStringLiteral("<br><span style='color:%1'>%2</span>").arg(currentTheme().ribbon.dim.name(), QDir::toNativeSeparators(root()).toHtmlEscaped()));
}

bool SaveDialog::run(Save *out, QString *error) {
    Info i;
    i.customer = m_customer->text().trimmed();
    i.part = m_part->text().trimmed();
    i.revision = m_revision->text().trimmed();
    i.note = m_note->text().trimmed();
    i.name = jobName(m_h);
    i.program = m_h.program;
    const QString base = safeName(i.part + (i.revision.isEmpty() ? QString() : QStringLiteral(" Rev ") + i.revision));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    // NC önce: hesaplanmamış yollar hesaplanır, projeye de girer
    QString ext = QStringLiteral("nc");
    const QString code = m_nc->isChecked() && m_h.nc ? m_h.nc(&ext) : QString();
    const bool ok = store(root(), i, QApplication::applicationVersion(), [&](const QString &dir) {
        Written w;
        const QString project = base + QLatin1Char('.') + m_h.suffix;
        if (!m_h.guard->hooks().writer()(dir + QLatin1Char('/') + project)) {
            w.error = QStringLiteral("Proje arşive yazılamadı. Diskte yer var mı?");
            return w;
        }
        w.project = project;
        QImage img = thumb::forFile(dir + QLatin1Char('/') + project, 420);
        if (img.isNull() && m_h.picture) img = m_h.picture();
        if (!img.isNull() && img.save(dir + QStringLiteral("/resim.png"))) w.picture = QStringLiteral("resim.png");
        if (!code.isEmpty()) {
            QString text = code;
#ifdef Q_OS_WIN
            text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
#endif
            if (!safefile::write(dir + QLatin1Char('/') + base + QLatin1Char('.') + ext, text.toLatin1(), &w.error)) return w;
            w.files << base + QLatin1Char('.') + ext;
        }
        if (m_sheet && m_sheet->isChecked() && m_h.sheet(dir + QLatin1Char('/') + base + QStringLiteral(" - tezgah kagidi.pdf"))) w.files << base + QStringLiteral(" - tezgah kagidi.pdf");
        return w;
    }, out, error);
    QApplication::restoreOverrideCursor();
    if (ok) remember(m_window, i, i.name);
    return ok;
}

// ---------------------------------------------------------------------------- Arşivde ara / aç
BrowseDialog::BrowseDialog(const Hooks &h, QWidget *window) : QDialog(window), m_h(h), m_window(window) {
    setWindowTitle(QStringLiteral("İş Arşivi"));
    resize(1040, 660);
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(16, 14, 16, 14);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    v->addLayout(top);
    m_search = new QLineEdit;
    m_search->setPlaceholderText(QStringLiteral("Müşteri, parça no, revizyon ya da nota göre ara"));
    m_search->setClearButtonEnabled(true);
    top->addWidget(m_search, 1);
    auto *add = new QPushButton(QStringLiteral("Açık işi arşive kaydet…"));
    add->setAutoDefault(false);
    top->addWidget(add);
    auto *h2 = new QHBoxLayout;
    h2->setSpacing(14);
    v->addLayout(h2, 1);
    auto *left = new QVBoxLayout;
    h2->addLayout(left, 5);
    m_list = new QListWidget;
    m_list->setIconSize(QSize(64, 64));
    m_list->setSpacing(2);
    m_list->setWordWrap(true);
    left->addWidget(m_list, 1);
    m_empty = new QLabel;
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    left->addWidget(m_empty, 1);

    auto *right = new QVBoxLayout;
    right->setSpacing(8);
    h2->addLayout(right, 4);
    m_picture = new QLabel;
    m_picture->setFixedHeight(200);
    m_picture->setAlignment(Qt::AlignCenter);
    right->addWidget(m_picture);
    m_head = new QLabel;
    m_head->setWordWrap(true);
    right->addWidget(m_head);
    right->addWidget(heading(QStringLiteral("Kayıtlar")));
    m_saves = new QListWidget;
    right->addWidget(m_saves, 3);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    right->addWidget(m_note);
    right->addWidget(heading(QStringLiteral("Dosyalar (çift tıklayınca açılır)")));
    m_files = new QListWidget;
    right->addWidget(m_files, 2);

    auto *foot = new QHBoxLayout;
    v->addLayout(foot);
    m_root = new QLabel;
    m_root->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *rootBtn = new QPushButton(QStringLiteral("Arşiv klasörü…"));
    rootBtn->setAutoDefault(false);
    foot->addWidget(rootBtn);
    foot->addWidget(m_root, 1);
    m_delete = new QPushButton(QStringLiteral("Kaydı sil"));
    m_folder = new QPushButton(QStringLiteral("Klasörü aç"));
    auto *close = new QPushButton(QStringLiteral("Kapat"));
    m_open = new QPushButton(QStringLiteral("Bu kaydı aç"));
    m_open->setObjectName(QStringLiteral("ok"));
    m_open->setDefault(true);
    m_open->setToolTip(QStringLiteral("Kaydın kopyası açılır, arşivdeki dosya değişmez"));
    for (QPushButton *b : {m_delete, m_folder, close}) b->setAutoDefault(false);
    for (QPushButton *b : {m_delete, m_folder, close, m_open}) foot->addWidget(b);

    connect(m_search, &QLineEdit::textChanged, this, &BrowseDialog::search);
    connect(m_list, &QListWidget::currentRowChanged, this, &BrowseDialog::showJob);
    connect(m_saves, &QListWidget::currentRowChanged, this, &BrowseDialog::showSave);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] { openCurrent(); });
    connect(m_saves, &QListWidget::itemDoubleClicked, this, [this] { openCurrent(); });
    connect(m_open, &QPushButton::clicked, this, [this] { openCurrent(); });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(rootBtn, &QPushButton::clicked, this, &BrowseDialog::changeRoot);
    connect(m_delete, &QPushButton::clicked, this, &BrowseDialog::removeCurrent);
    connect(m_folder, &QPushButton::clicked, this, [this] { if (const Save *s = current()) QDesktopServices::openUrl(QUrl::fromLocalFile(s->dir)); });
    connect(m_files, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem *it) {
        if (const Save *s = current()) QDesktopServices::openUrl(QUrl::fromLocalFile(s->dir + QLatin1Char('/') + it->text()));
    });
    connect(add, &QPushButton::clicked, this, [this] {
        saveCurrent(m_h, m_window);
        reload();
    });
    reload();
}

void BrowseDialog::reload() {
    m_all = scan(root(), m_h.program);
    m_root->setText(QStringLiteral("<span style='color:%1'>%2</span>").arg(currentTheme().ribbon.dim.name(), QDir::toNativeSeparators(root()).toHtmlEscaped()));
    search(m_search->text());
}

int BrowseDialog::count() const { return int(m_jobs.size()); }

void BrowseDialog::search(const QString &words) {
    m_jobs = filter(m_all, words);
    {
        const QSignalBlocker b(m_list);
        m_list->clear();
        for (const Job &j : m_jobs) {
            const Save &s = j.saves.front();
            QStringList head{j.info.part};
            if (!j.info.revision.isEmpty()) head << revText(j.info.revision);
            auto *it = new QListWidgetItem(QStringLiteral("%1\n%2\n%3 · %4 kayıt")
                                               .arg(head.join(QStringLiteral("  ·  ")), j.info.customer.isEmpty() ? QStringLiteral("Müşteri yazılmamış") : j.info.customer,
                                                    s.when.toString(QStringLiteral("dd.MM.yyyy")))
                                               .arg(j.saves.size()));
            QPixmap pm(s.dir + QLatin1Char('/') + s.picture);
            if (s.picture.isEmpty() || pm.isNull()) pm = art::canvas(64, 64, Qt::transparent);
            it->setIcon(QIcon(pm));
            m_list->addItem(it);
        }
    }
    m_list->setVisible(!m_jobs.empty());
    m_empty->setVisible(m_jobs.empty());
    m_empty->setText(m_all.empty() ? QStringLiteral("Arşivde henüz iş yok.\n\"Açık işi arşive kaydet\" ile ilk işi ekleyin.") : QStringLiteral("Aramaya uyan iş yok."));
    if (!m_jobs.empty()) m_list->setCurrentRow(0);
    showJob();
}

void BrowseDialog::showJob() {
    const int r = m_jobs.empty() ? -1 : m_list->currentRow();
    {
        const QSignalBlocker b(m_saves);
        m_saves->clear();
        if (r >= 0)
            for (const Save &s : m_jobs[size_t(r)].saves)
                m_saves->addItem(s.when.toString(QStringLiteral("dd.MM.yyyy HH:mm")) + (s.info.note.isEmpty() ? QString() : QStringLiteral("  ·  ") + s.info.note));
        if (m_saves->count()) m_saves->setCurrentRow(0);
    }
    showSave();
}

const Save *BrowseDialog::current() const {
    const int r = m_list->currentRow(), k = m_saves->currentRow();
    if (m_jobs.empty() || r < 0 || r >= int(m_jobs.size()) || k < 0 || k >= int(m_jobs[size_t(r)].saves.size())) return nullptr;
    return &m_jobs[size_t(r)].saves[size_t(k)];
}

void BrowseDialog::showSave() {
    const Save *s = current();
    for (QPushButton *b : {m_open, m_folder, m_delete}) b->setEnabled(s);
    m_files->clear();
    m_picture->clear();
    m_head->clear();
    m_note->clear();
    if (!s) return;
    if (QPixmap pm(s->dir + QLatin1Char('/') + s->picture); !s->picture.isEmpty() && !pm.isNull()) {
        const double dpr = devicePixelRatioF();
        pm = pm.scaled(QSize(420, 200) * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        pm.setDevicePixelRatio(dpr);
        m_picture->setPixmap(pm);
    }
    m_head->setText(QStringLiteral("<span style='font-size:17px;font-weight:bold'>%1</span><br>%2").arg(s->info.part.toHtmlEscaped(),
                    QStringList{s->info.customer.toHtmlEscaped(), revText(s->info.revision).toHtmlEscaped(), QStringLiteral("FurCam %1").arg(s->version)}.filter(QRegularExpression(QStringLiteral("\\S"))).join(QStringLiteral(" · "))));
    m_note->setText(s->info.note.isEmpty() ? QString() : QStringLiteral("Not: %1").arg(s->info.note.toHtmlEscaped()));
    m_files->addItem(s->project);
    for (const QString &f : s->files) m_files->addItem(f);
}

bool BrowseDialog::openCurrent() {
    const Save *s = current();
    if (!s) return false;
    const Save k = *s;
    if (!m_h.guard->maybeSave()) return false;
    if (!m_h.guard->hooks().restore(k.dir + QLatin1Char('/') + k.project, QString())) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("Kayıt açılamadı:\n%1").arg(QDir::toNativeSeparators(k.dir + QLatin1Char('/') + k.project)));
        return false;
    }
    m_h.guard->markSaved();
    remember(m_window, k.info, jobName(m_h));
    status(m_window, QStringLiteral("Arşivden açıldı: %1, %2. Bu bir kopya: Projeyi Kaydet yeni dosya sorar, Arşive Kaydet yeni kayıt ekler.")
                         .arg(k.info.part, k.when.toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
    accept();
    return true;
}

void BrowseDialog::changeRoot() {
    const QString d = QFileDialog::getExistingDirectory(this, QStringLiteral("Arşiv klasörünü seç (ağ sürücüsü de olur)"), root());
    if (d.isEmpty()) return;
    setRoot(d);
    reload();
}

void BrowseDialog::removeCurrent() {
    const Save *s = current();
    if (!s) return;
    QMessageBox box(QMessageBox::Question, windowTitle(), QStringLiteral("%1 işinin %2 tarihli kaydı silinsin mi?\n\nKlasör geri dönüşüm kutusuna gider.").arg(s->info.part, s->when.toString(QStringLiteral("dd.MM.yyyy HH:mm"))),
                    QMessageBox::NoButton, this);
    QPushButton *yes = box.addButton(QStringLiteral("Sil"), QMessageBox::AcceptRole);
    box.setDefaultButton(box.addButton(QStringLiteral("Vazgeç"), QMessageBox::RejectRole));
    box.exec();
    if (box.clickedButton() != yes) return;
    if (!QFile::moveToTrash(s->dir)) QMessageBox::warning(this, windowTitle(), QStringLiteral("Silinemedi. Klasör açık bir programda olabilir."));
    reload();
}

void saveCurrent(const Hooks &h, QWidget *window) {
    if (h.guard->hooks().fingerprint().isEmpty()) {
        QMessageBox::information(window, QStringLiteral("Arşive Kaydet"), QStringLiteral("Arşive koyacak iş yok. Önce bir parça açıp işlem ekleyin."));
        return;
    }
    SaveDialog d(h, window);
    if (d.exec() != QDialog::Accepted) return;
    Save s;
    QString err;
    if (!d.run(&s, &err)) {
        QMessageBox::warning(window, QStringLiteral("Arşive Kaydet"), err);
        return;
    }
    status(window, QStringLiteral("Arşive kaydedildi: %1").arg(QDir::toNativeSeparators(s.dir)));
}

void browse(const Hooks &h, QWidget *window) {
    BrowseDialog d(h, window);
    d.exec();
}

}  // namespace archive
