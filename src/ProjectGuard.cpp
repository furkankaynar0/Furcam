#include "ProjectGuard.h"

#include <QActionGroup>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <QWidget>

#include <chrono>

namespace {
QString metaOf(const QString &file) { return file + QStringLiteral(".json"); }
QString lockOf(const QString &file) { return file + QStringLiteral(".lock"); }
}  // namespace

QString ProjectGuard::folder() {
    const QString over = qEnvironmentVariable("FURCAM_AUTOSAVE_DIR");  // sınama
    return over.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/otomatik") : over;
}

int ProjectGuard::savedInterval() { return QSettings().value(QStringLiteral("project/autoSaveSec"), 120).toInt(); }
void ProjectGuard::setSavedInterval(int s) { QSettings().setValue(QStringLiteral("project/autoSaveSec"), s); }

bool ProjectGuard::unattended() {
    if (qEnvironmentVariableIsSet("FURCAM_NO_SAVE_PROMPT")) return true;
    const QStringList a = QCoreApplication::arguments();
    return a.contains(QStringLiteral("--shot")) || a.contains(QStringLiteral("--selftest"));
}

ProjectGuard::ProjectGuard(QWidget *window, const QString &program, const QString &suffix, Hooks hooks)
    : QObject(window), m_window(window), m_program(program), m_suffix(suffix), m_h(std::move(hooks)) {
    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &ProjectGuard::tick);
    if (!unattended()) setInterval(savedInterval());
    // Başlıktaki "kaydedilmedi" işareti
    m_titleTimer = new QTimer(this);
    m_titleTimer->setInterval(3000);
    connect(m_titleTimer, &QTimer::timeout, this, [this] {
        if (m_h.busy && m_h.busy()) return;
        const bool m = isModified();
        if (m == m_lastModified) return;
        m_lastModified = m;
        emit modifiedChanged(m);
    });
    m_titleTimer->start();
}

ProjectGuard::~ProjectGuard() {
    if (m_job.valid()) m_job.wait();
}

void ProjectGuard::setInterval(int s) {
    if (s <= 0) m_timer->stop();
    else m_timer->start(s * 1000);
}

QMenu *ProjectGuard::makeMenu(QWidget *parent) {
    auto *m = new QMenu(QStringLiteral("Otomatik kayıt"), parent);
    auto *g = new QActionGroup(m);
    for (int min : {0, 1, 2, 5, 10}) {
        QAction *a = m->addAction(min ? QStringLiteral("%1 dakikada bir").arg(min) : QStringLiteral("Kapalı"));
        a->setCheckable(true);
        a->setData(min * 60);
        g->addAction(a);
        connect(a, &QAction::triggered, this, [this, min] {
            setSavedInterval(min * 60);
            setInterval(min * 60);
        });
    }
    connect(m, &QMenu::aboutToShow, this, [g] {
        for (QAction *a : g->actions()) a->setChecked(a->data().toInt() == savedInterval());
    });
    return m;
}

void ProjectGuard::markSaved() {
    m_forced = false;
    m_saved = m_auto = m_h.fingerprint();
    // Asıl dosya güncel: kurtarma kopyasına gerek kalmadı
    if (m_job.valid()) m_job.wait(), m_job.get();
    if (!m_file.isEmpty()) {
        QFile::remove(m_file);
        QFile::remove(metaOf(m_file));
    }
    if (m_lastModified) {
        m_lastModified = false;
        emit modifiedChanged(false);
    }
}

void ProjectGuard::markUnsaved() {
    m_forced = true;
    m_auto.clear();
    m_lastModified = true;
    emit modifiedChanged(true);
}

bool ProjectGuard::isModified() const {
    const QByteArray now = m_h.fingerprint();
    if (now.isEmpty()) return false;  // boş iş
    return m_forced || now != m_saved;
}

bool ProjectGuard::maybeSave() {
    if (unattended() || !isModified()) return true;
    QMessageBox box(QMessageBox::Question, QCoreApplication::applicationName(), QStringLiteral("Kaydedilmemiş değişiklik var. Kaydedilsin mi?"),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, m_window);
    box.setWindowTitle(m_window->windowTitle());
    box.setInformativeText(QStringLiteral("%1 kaydedilmezse yaptığınız değişiklikler kaybolur.").arg(m_h.displayName()));
    box.button(QMessageBox::Save)->setText(QStringLiteral("Kaydet"));
    box.button(QMessageBox::Discard)->setText(QStringLiteral("Kaydetme"));
    box.button(QMessageBox::Cancel)->setText(QStringLiteral("Vazgeç"));
    box.setDefaultButton(QMessageBox::Save);
    const int r = box.exec();
    if (r == QMessageBox::Save) return m_h.save();
    return r == QMessageBox::Discard;
}

bool ProjectGuard::startSession() {
    if (m_lock) return true;
    const QString dir = folder();
    if (!QDir().mkpath(dir)) return false;
    m_file = QStringLiteral("%1/%2-%3.%4").arg(dir, m_program, QUuid::createUuid().toString(QUuid::Id128).left(12), m_suffix);
    m_lock = std::make_unique<QLockFile>(lockOf(m_file));
    m_lock->setStaleLockTime(0);  // yalnız sahibi ölünce bayatlar (süreyle değil)
    if (m_lock->tryLock(0)) return true;
    m_lock.reset();
    m_file.clear();
    return false;
}

void ProjectGuard::tick() {
    if (m_h.busy && m_h.busy()) return;  // hesap / simülasyon sürüyor: bir sonraki sefere
    autoSaveNow();
}

bool ProjectGuard::autoSaveNow(bool wait) {
    if (m_closed) return false;
    if (m_job.valid()) {
        if (!wait && m_job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;  // önceki yazma sürüyor
        if (!m_job.get()) m_auto.clear();  // yazılamadı: yeniden dene
    }
    const QByteArray now = m_h.fingerprint();
    if (now.isEmpty() || now == m_auto || (!m_forced && now == m_saved)) return false;
    if (!startSession()) return false;
    const QString file = m_file, time = QDateTime::currentDateTime().toString(Qt::ISODate);
    const QJsonObject meta{{"original", m_h.projectPath()}, {"name", m_h.displayName()}, {"time", time}};
    auto write = m_h.writer();
    m_job = std::async(std::launch::async, [file, meta, write] {
        if (!write(file)) return false;
        QSaveFile f(metaOf(file));
        return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(meta).toJson()) > 0 && f.commit();
    });
    m_auto = now;
    if (wait) {
        const bool ok = m_job.get();
        if (!ok) m_auto.clear();
        return ok;
    }
    emit autoSaved(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm")));
    return true;
}

QStringList ProjectGuard::orphans() const {
    QStringList out;
    const QDir d(folder());
    for (const QFileInfo &fi : d.entryInfoList({m_program + QStringLiteral("-*.") + m_suffix}, QDir::Files, QDir::Time)) {
        const QString file = fi.absoluteFilePath();
        if (!m_file.isEmpty() && fi == QFileInfo(m_file)) continue;
        QLockFile l(lockOf(file));
        l.setStaleLockTime(0);
        if (!l.tryLock(0)) continue;  // başka açık pencerenin dosyası
        l.unlock();
        out << file;
    }
    return out;
}

void ProjectGuard::removeAuto(const QString &file) const {
    QFile::remove(file);
    QFile::remove(metaOf(file));
    QFile::remove(lockOf(file));
}

bool ProjectGuard::offerRecovery() {
    if (unattended()) return false;
    for (const QString &file : orphans()) {
        QFile mf(metaOf(file));
        const QJsonObject meta = mf.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(mf.readAll()).object() : QJsonObject();
        mf.close();
        const QDateTime t = QDateTime::fromString(meta["time"].toString(), Qt::ISODate);
        const QString original = meta["original"].toString();
        QMessageBox box(QMessageBox::Question, m_window->windowTitle(), QStringLiteral("Kaydedilmemiş iş bulundu"), QMessageBox::NoButton, m_window);
        box.setInformativeText(QStringLiteral("%1\nOtomatik kayıt: %2\n\nProgram önceki sefer kaydetmeden kapanmış. İş geri yüklensin mi?")
                                   .arg(meta["name"].toString(QStringLiteral("Adsız")),
                                        (t.isValid() ? t : QFileInfo(file).lastModified()).toString(QStringLiteral("dd.MM.yyyy HH:mm"))));
        QPushButton *yes = box.addButton(QStringLiteral("Geri yükle"), QMessageBox::AcceptRole);
        QPushButton *no = box.addButton(QStringLiteral("Sil"), QMessageBox::DestructiveRole);
        QPushButton *later = box.addButton(QStringLiteral("Sonra sor"), QMessageBox::RejectRole);
        box.setDefaultButton(yes);
        box.setEscapeButton(later);
        box.exec();
        if (box.clickedButton() == no) removeAuto(file);
        else if (box.clickedButton() == yes && m_h.restore(file, original)) {
            markUnsaved();
            if (autoSaveNow(true)) removeAuto(file);  // yeni oturumun kendi kopyası yazıldı
            return true;
        }
    }
    return false;
}

void ProjectGuard::closed() {
    m_closed = true;
    m_timer->stop();
    m_titleTimer->stop();
    if (m_job.valid()) m_job.wait(), m_job.get();
    m_lock.reset();  // önce bırak: açık kilit dosyası Windows'ta silinemez
    if (!m_file.isEmpty()) removeAuto(m_file);
}
