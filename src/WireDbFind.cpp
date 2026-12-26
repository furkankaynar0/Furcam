#include "WireDbFind.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QThread>

namespace wiredb {

QString csvPath(bool sodick) {
    if (qEnvironmentVariableIsSet("FURCAM_TELDB")) return qEnvironmentVariable("FURCAM_TELDB");  // sınama
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    const QString name = sodick ? QStringLiteral("/tel-kosul-sodick.csv") : QStringLiteral("/tel-kosul-mitsubishi.csv");
    const QString file = dir + name, own = QStringLiteral(":/ozel") + name;  // programa gömülü tablo (varsa) ilk seferde yerine konur
    if (QFile::exists(own) && !ready(file, sodick)) {
        QFile::remove(file);
        QFile::copy(own, file);
        QFile::setPermissions(file, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    }
    return file;
}

bool ready(const QString &csv, bool sodick) {
    QFile f(csv);
    if (!f.open(QIODevice::ReadOnly)) return false;
    f.readLine();
    return f.readLine().contains(sodick ? ";aic" : ";a_deg;");
}

QStringList roots() {
    QStringList out;
    const auto add = [&](const QString &d) {
        if (!d.isEmpty() && QFileInfo(d).isDir() && !out.contains(d, Qt::CaseInsensitive)) out << d;
    };
    const auto named = [&](const QString &base, const QStringList &pats) {
        if (base.isEmpty()) return;
        for (const QFileInfo &i : QDir(base).entryInfoList(pats, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) add(i.absoluteFilePath());
    };
    const QString desk = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    named(desk, {QStringLiteral("*claude*")});
    add(QSettings().value(QStringLiteral("wire/mdbDir")).toString());
    add(desk);
    const QStringList cam{QStringLiteral("*edgecam*"), QStringLiteral("*hexagon*"), QStringLiteral("*vero*"), QStringLiteral("*planit*"), QStringLiteral("*sodick*")};
    const QString drive = qEnvironmentVariable("SystemDrive", QStringLiteral("C:")) + QLatin1Char('/');
    for (const QString &b : {qEnvironmentVariable("PUBLIC") + QStringLiteral("/Documents"), qEnvironmentVariable("ProgramData"), qEnvironmentVariable("ProgramFiles"),
                             qEnvironmentVariable("ProgramFiles(x86)"), drive, QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)})
        if (QDir::isAbsolutePath(b)) named(b, cam);
    add(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    return out;
}

QString find(const QString &name, const QStringList &roots, const std::function<bool()> &stop) {
    for (const QString &root : roots) {
        QStringList level{root};
        int seen = 0;
        for (int depth = 0; depth < 8 && !level.isEmpty(); ++depth) {
            QStringList below;
            for (const QString &d : std::as_const(level)) {
                if (stop && stop()) return {};
                if (++seen > 20000) break;
                const QDir dir(d);
                for (const QFileInfo &f : dir.entryInfoList({name}, QDir::Files | QDir::Readable))  // büyük / küçük harf fark etmez
                    if (f.size() > 0) return f.absoluteFilePath();
                for (const QFileInfo &s : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
                    if (s.fileName() != QLatin1String("node_modules") && !s.fileName().startsWith(QLatin1Char('.'))) below << s.absoluteFilePath();
            }
            level = below;
        }
    }
    return {};
}

QProcess *startExport(const QString &mdb, const QString &out, bool sodick, QObject *parent) {
#ifdef Q_OS_WIN
    // Jet OLEDB yalnız 32 bit: aktarıcı betik 32 bit PowerShell ile çalışır, .mdb'nin kopyasını okur.
    static int n = 0;
    const QString script = QDir::temp().filePath(QStringLiteral("furcam-tel-kosul-aktar-%1-%2.ps1").arg(QCoreApplication::applicationPid()).arg(++n));
    QFile::remove(script);
    QFile::copy(QStringLiteral(":/tel-kosul-aktar.ps1"), script);
    QFile::setPermissions(script, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    const QString ps = QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows"))).filePath(QStringLiteral("SysWOW64/WindowsPowerShell/v1.0/powershell.exe"));
    auto *p = new QProcess(parent);
    p->setProgram(QFileInfo::exists(ps) ? ps : QStringLiteral("powershell.exe"));
    p->setArguments({QStringLiteral("-NoProfile"), QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"), QStringLiteral("-File"), script,
                     QStringLiteral("-Mdb"), QDir::toNativeSeparators(mdb), QStringLiteral("-Out"), QDir::toNativeSeparators(out),
                     QStringLiteral("-Like"), sodick ? QStringLiteral("%VZ%,%VL%") : QStringLiteral("FX%")});
    p->setProperty("script", script);
    p->start();
    return p;
#else
    Q_UNUSED(mdb) Q_UNUSED(out) Q_UNUSED(sodick) Q_UNUSED(parent)
    return nullptr;
#endif
}

bool exported(QProcess *p, QString *log) {
    const QString t = QString::fromLocal8Bit(p->readAllStandardOutput() + p->readAllStandardError()).trimmed();
    if (log) *log = t;
    QFile::remove(p->property("script").toString());
    return p->state() == QProcess::NotRunning && p->error() != QProcess::FailedToStart && p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0 &&
           t.contains(QLatin1String("OK"));
}

Finder::~Finder() {
    m_stop->store(true);
    if (m_thread) m_thread->wait();
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->kill();
        m_proc->waitForFinished(3000);
        QFile::remove(m_proc->property("script").toString());
    }
}

void Finder::start(const QStringList &where) {
    if (m_thread || m_proc || !m_todo.isEmpty()) return;
    // Yarıda kesilen aktarmadan kalan geçici kopyalar
    for (const QFileInfo &f : QDir::temp().entryInfoList({QStringLiteral("furcam-tel-*.mdb")}, QDir::Files))
        if (f.lastModified().secsTo(QDateTime::currentDateTime()) > 6 * 3600) QFile::remove(f.absoluteFilePath());
    m_roots = where;
    for (bool sodick : {true, false})
        if (!ready(csvPath(sodick), sodick)) m_todo << sodick;
    next();
}

void Finder::next() {
    if (m_todo.isEmpty()) {
        emit finished();
        return;
    }
    const bool sodick = m_todo.takeFirst();
    const auto file = std::make_shared<QString>();
    m_thread = QThread::create([file, sodick, where = m_roots, stop = m_stop] {
        *file = find(sodick ? QStringLiteral("Sodick.mdb") : QStringLiteral("Mitsubishi.mdb"), where, [stop] { return stop->load(); });
    });
    m_thread->setParent(this);
    connect(m_thread, &QThread::finished, this, [this, file, sodick] {
        m_thread->deleteLater();
        m_thread = nullptr;
        if (file->isEmpty()) next();
        else importFile(sodick, *file);
    });
    m_thread->start(QThread::LowPriority);
}

void Finder::importFile(bool sodick, const QString &mdb) {
    // Okunamayan aynı dosya her açılışta yeniden denenmez
    const QFileInfo info(mdb);
    const QString id = QStringLiteral("%1|%2|%3").arg(mdb).arg(info.size()).arg(info.lastModified().toSecsSinceEpoch());
    const QString key = sodick ? QStringLiteral("wire/mdbBadSodick") : QStringLiteral("wire/mdbBadMitsubishi");
    if (QSettings().value(key).toString() == id) return next();
    const QString out = csvPath(sodick), tmp = out + QStringLiteral(".auto");
    QFile::remove(tmp);
    m_proc = startExport(mdb, tmp, sodick, this);
    if (!m_proc) return next();
    emit found(sodick, mdb);
    const auto end = [this, sodick, id, key, out, tmp] {
        if (!m_proc) return;
        QProcess *p = m_proc;
        m_proc = nullptr;
        p->disconnect(this);
        bool ok = exported(p) && ready(tmp, sodick);
        p->deleteLater();
        if (ok && !ready(out, sodick)) {  // bu arada elle aktarıldıysa o kalır
            QFile::remove(out);
            ok = QFile::rename(tmp, out);
        }
        QFile::remove(tmp);
        if (!ok) QSettings().setValue(key, id);
        emit done(sodick, ok);
        next();
    };
    connect(m_proc, &QProcess::finished, this, end);
    connect(m_proc, &QProcess::errorOccurred, this, [end](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) end(); });
    if (m_proc->error() == QProcess::FailedToStart) end();
}

}
