#include "CrashGuard.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>

#include <csignal>
#include <cstdio>
#include <cstring>
#include <exception>
#include <mutex>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
char g_logPath[1024] = {0};
char g_crashPath[1024] = {0};
std::mutex g_mutex;

void appendRaw(const char *path, const char *text) {
    if (!path[0]) return;
    FILE *f = std::fopen(path, "ab");
    if (!f) return;
    std::fputs(text, f);
    std::fclose(f);
}

volatile int g_written = 0;

void writeCrash(const char *what) {
    if (g_written) return;  // ilk (en bilgilendirici) kayıt korunur
    g_written = 1;
    char buf[512];
    std::snprintf(buf, sizeof buf, "\n=== ÇÖKME: %s ===\n", what);
    // Son yapılan işlemler zaten last-session.log içinde; crash.log'a kopyala
    if (FILE *src = std::fopen(g_logPath, "rb")) {
        if (FILE *dst = std::fopen(g_crashPath, "wb")) {
            char tmp[4096];
            size_t n;
            while ((n = std::fread(tmp, 1, sizeof tmp, src)) > 0) std::fwrite(tmp, 1, n, dst);
            std::fputs(buf, dst);
            std::fclose(dst);
        }
        std::fclose(src);
    } else {
        appendRaw(g_crashPath, buf);
    }
}

void onSignal(int sig) {
    char what[64];
    std::snprintf(what, sizeof what, "sinyal %d", sig);
    writeCrash(what);
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

void onTerminate() {
    std::string what = "yakalanmamış özel durum";
    try {
        if (auto ep = std::current_exception()) std::rethrow_exception(ep);
    } catch (const std::exception &e) {
        what = std::string("yakalanmamış özel durum: ") + e.what();
    } catch (...) {
    }
    writeCrash(what.c_str());
    std::abort();
}

#ifdef _WIN32
LONG WINAPI onWinException(EXCEPTION_POINTERS *ep) {
    char what[256];
    HMODULE mod = nullptr;
    char modName[MAX_PATH] = "?";
    unsigned long long off = 0;
    if (ep && ep->ExceptionRecord) {
        const auto addr = reinterpret_cast<const char *>(ep->ExceptionRecord->ExceptionAddress);
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, addr, &mod) && mod) {
            GetModuleFileNameA(mod, modName, sizeof modName);
            off = static_cast<unsigned long long>(addr - reinterpret_cast<const char *>(mod));
        }
        std::snprintf(what, sizeof what, "Windows istisnası 0x%08lX, modül %s + 0x%llX", ep->ExceptionRecord->ExceptionCode, modName, off);
    } else {
        std::snprintf(what, sizeof what, "Windows istisnası");
    }
    writeCrash(what);
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
}  // namespace

namespace CrashGuard {

void install() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    const QByteArray log = QDir::toNativeSeparators(dir + QStringLiteral("/last-session.log")).toLocal8Bit();
    const QByteArray crash = QDir::toNativeSeparators(dir + QStringLiteral("/crash.log")).toLocal8Bit();
    std::snprintf(g_logPath, sizeof g_logPath, "%s", log.constData());
    std::snprintf(g_crashPath, sizeof g_crashPath, "%s", crash.constData());
    QFile::remove(QString::fromLocal8Bit(g_logPath));  // her oturum temiz başlar
    breadcrumb(QStringLiteral("Oturum başladı, sürüm %1").arg(QStringLiteral(FURCAM_VERSION)));
    std::set_terminate(onTerminate);
    std::signal(SIGSEGV, onSignal);
    std::signal(SIGABRT, onSignal);
    std::signal(SIGFPE, onSignal);
#ifdef _WIN32
    SetUnhandledExceptionFilter(onWinException);
#endif
}

void breadcrumb(const QString &msg) {
    if (!g_logPath[0]) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    const QByteArray line = (QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz")) + QStringLiteral("  ") + msg + QStringLiteral("\n")).toUtf8();
    appendRaw(g_logPath, line.constData());
}

QString pendingReport() {
    if (!g_crashPath[0]) return {};
    const QString path = QString::fromLocal8Bit(g_crashPath);
    QFile f(path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) return {};
    const QString text = QString::fromUtf8(f.readAll());
    f.close();
    QFile::remove(path + QStringLiteral(".eski"));
    f.rename(path + QStringLiteral(".eski"));
    return text;
}

}  // namespace CrashGuard
