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
#include <string>

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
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
    std::string buf = std::string("\n=== CRASH: ") + what + " ===\n";
    // Son yapılan işlemler zaten last-session.log içinde; crash.log'a kopyala
    if (FILE *src = std::fopen(g_logPath, "rb")) {
        if (FILE *dst = std::fopen(g_crashPath, "wb")) {
            char tmp[4096];
            size_t n;
            while ((n = std::fread(tmp, 1, sizeof tmp, src)) > 0) std::fwrite(tmp, 1, n, dst);
            std::fputs(buf.c_str(), dst);
            std::fclose(dst);
        }
        std::fclose(src);
    } else {
        appendRaw(g_crashPath, buf.c_str());
    }
}

void onSignal(int sig) {
    char what[64];
    std::snprintf(what, sizeof what, "signal %d", sig);
    writeCrash(what);
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

void onTerminate() {
    std::string what = "uncaught exception (unknown)";
    try {
        if (auto ep = std::current_exception()) std::rethrow_exception(ep);
    } catch (const std::exception &e) {
        what = std::string("uncaught exception: ") + e.what();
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
        std::snprintf(what, sizeof what, "Windows exception 0x%08lX, module %s + 0x%llX", ep->ExceptionRecord->ExceptionCode, modName, off);
    } else {
        std::snprintf(what, sizeof what, "Windows exception");
    }
    // Çağrı yığını: modül + ofset (PDB ile çözülür)
    std::string frames;
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
    const bool symOk = SymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
    void *stack[24];
    const USHORT n = CaptureStackBackTrace(0, 24, stack, nullptr);
    for (USHORT i = 0; i < n; ++i) {
        HMODULE fm = nullptr;
        char fn[MAX_PATH] = "?";
        unsigned long long fo = 0;
        const auto fa = reinterpret_cast<const char *>(stack[i]);
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, fa, &fm) && fm) {
            GetModuleFileNameA(fm, fn, sizeof fn);
            fo = static_cast<unsigned long long>(fa - reinterpret_cast<const char *>(fm));
        }
        const char *base = std::strrchr(fn, '\\');
        char line[400];
        std::snprintf(line, sizeof line, "\n  #%u %s+0x%llX", static_cast<unsigned>(i), base ? base + 1 : fn, fo);
        frames += line;
        // Sembol (FurCAM.pdb exe'nin yanındaysa) : fonksiyon ve satir
        alignas(SYMBOL_INFO) char sbuf[sizeof(SYMBOL_INFO) + 256];
        auto *sym = reinterpret_cast<SYMBOL_INFO *>(sbuf);
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 disp = 0;
        if (symOk && SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(stack[i]), &disp, sym)) {
            frames += std::string("  ") + sym->Name;
            IMAGEHLP_LINE64 il;
            il.SizeOfStruct = sizeof il;
            DWORD ldisp = 0;
            if (SymGetLineFromAddr64(GetCurrentProcess(), reinterpret_cast<DWORD64>(stack[i]), &ldisp, &il))
                frames += std::string(" (") + il.FileName + ":" + std::to_string(il.LineNumber) + ")";
        }
    }
    std::string full = std::string(what) + frames;
    writeCrash(full.c_str());
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif
}  // namespace

namespace CrashGuard {

void install(const QString &prefix) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    const QByteArray log = QDir::toNativeSeparators(dir + QLatin1Char('/') + prefix + QStringLiteral("last-session.log")).toLocal8Bit();
    const QByteArray crash = QDir::toNativeSeparators(dir + QLatin1Char('/') + prefix + QStringLiteral("crash.log")).toLocal8Bit();
    std::snprintf(g_logPath, sizeof g_logPath, "%s", log.constData());
    std::snprintf(g_crashPath, sizeof g_crashPath, "%s", crash.constData());
    QFile::remove(QString::fromLocal8Bit(g_logPath));  // her oturum temiz başlar
    breadcrumb(QStringLiteral("Oturum başladı, sürüm %1").arg(QStringLiteral(FURCAM_VERSION)));
    std::set_terminate(onTerminate);
#ifndef _WIN32
    std::signal(SIGSEGV, onSignal);  // Windows'ta SEH filtresi (yigin izli) kullanilir
#endif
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

static QByteArray readAll(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
QByteArray sessionLog() { return g_logPath[0] ? readAll(QString::fromLocal8Bit(g_logPath)) : QByteArray(); }
QByteArray lastCrash() { return g_crashPath[0] ? readAll(QString::fromLocal8Bit(g_crashPath) + QStringLiteral(".eski")) : QByteArray(); }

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
