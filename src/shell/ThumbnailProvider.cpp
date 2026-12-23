// Windows Gezgini / masaüstü parça önizlemesi (IThumbnailProvider).
// Gezgin bu DLL'i ayrı bir yardımcı süreçte yükler. DLL dosyayı geçici klasöre yazar, resmi
// "FurCam.exe --onizleme" çizer: okuma hatası ya da çökme Gezgin'i etkilemez, DLL'in Qt / OpenCASCADE bağımlılığı olmaz.
#ifndef UNICODE
#define UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <thumbcache.h>

#include <cstdint>
#include <cstring>
#include <new>
#include <string>
#include <vector>

namespace {
// {7C1D5B0E-52A4-4E0B-9C63-3F0E2B7A61D4}: installer/FurCAM.iss ile aynı olmalı
constexpr CLSID kClsid = {0x7c1d5b0e, 0x52a4, 0x4e0b, {0x9c, 0x63, 0x3f, 0x0e, 0x2b, 0x7a, 0x61, 0xd4}};
constexpr ULONGLONG kMaxFile = 200ull * 1024 * 1024;
constexpr DWORD kTimeoutMs = 30000;

HMODULE g_module = nullptr;
long g_refs = 0;

bool contains(const std::string &s, const char *t) { return s.find(t) != std::string::npos; }

// Dosya türü içeriğinden anlaşılır (Gezgin yalnız veri akışı verir, uzantı her zaman bilinmez)
const wchar_t *suffixFor(const std::string &head) {
    if (head.compare(0, 8, "FURCAMPJ") == 0) return L".fcam";
    if (head.compare(0, 8, "FURCAMTC") == 0) return L".tcam";
    if (head.compare(0, 8, "FURCAMTL") == 0) return L".telcam";
    if (contains(head, "ISO-10303-21")) return L".step";
    if (head.size() > 73 && head[72] == 'S') return L".igs";
    if (contains(head, "SECTION") && (contains(head, "HEADER") || contains(head, "ENTITIES") || contains(head, "TABLES"))) return L".dxf";
    return nullptr;
}

struct TempFile {
    std::wstring path;
    ~TempFile() {
        if (!path.empty()) DeleteFileW(path.c_str());
    }
};

// Yardımcı süreç düşük yetkiyle çalışabilir: LocalLow her durumda yazılabilir
std::wstring tempBase() {
    PWSTR p = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, nullptr, &p))) dir = p;
    CoTaskMemFree(p);
    if (dir.empty()) return {};
    dir += L"\\FurCAM";
    CreateDirectoryW(dir.c_str(), nullptr);
    GUID g;
    wchar_t name[64];
    if (FAILED(CoCreateGuid(&g)) || !StringFromGUID2(g, name, 64)) return {};
    return dir + L"\\" + name;
}

bool copyStream(IStream *s, HANDLE out, const std::string &head) {
    DWORD w = 0;
    if (!WriteFile(out, head.data(), DWORD(head.size()), &w, nullptr) || w != head.size()) return false;
    std::vector<char> buf(1 << 20);
    for (;;) {
        ULONG n = 0;
        const HRESULT hr = s->Read(buf.data(), ULONG(buf.size()), &n);
        if (FAILED(hr)) return false;
        if (n == 0) return true;
        if (!WriteFile(out, buf.data(), n, &w, nullptr) || w != n) return false;
    }
}

bool runRenderer(const std::wstring &in, const std::wstring &out, UINT size) {
    wchar_t mod[MAX_PATH * 4];
    const DWORD len = GetModuleFileNameW(g_module, mod, ARRAYSIZE(mod));
    if (len == 0 || len >= ARRAYSIZE(mod)) return false;
    std::wstring dir(mod, len);
    dir.resize(dir.find_last_of(L'\\'));
    const std::wstring exe = dir + L"\\FurCam.exe";
    std::wstring cmd = L"\"" + exe + L"\" --onizleme \"" + in + L"\" \"" + out + L"\" " + std::to_wstring(size);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS, nullptr, dir.c_str(), &si, &pi)) return false;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, kTimeoutMs) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

// Ham resim: "FCTH", genişlik, yükseklik (uint32), ardından önceden çarpılmış BGRA satırları (üstten alta)
HBITMAP readBitmap(const std::wstring &path) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return nullptr;
    HBITMAP bmp = nullptr;
    char magic[4];
    uint32_t wh[2] = {};
    DWORD n = 0;
    if (ReadFile(f, magic, 4, &n, nullptr) && n == 4 && std::memcmp(magic, "FCTH", 4) == 0 && ReadFile(f, wh, 8, &n, nullptr) && n == 8 &&
        wh[0] > 0 && wh[1] > 0 && wh[0] <= 4096 && wh[1] <= 4096) {
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = LONG(wh[0]);
        bi.bmiHeader.biHeight = -LONG(wh[1]);
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void *bits = nullptr;
        bmp = CreateDIBSection(nullptr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        const DWORD want = wh[0] * wh[1] * 4;
        if (bmp && (!ReadFile(f, bits, want, &n, nullptr) || n != want)) {
            DeleteObject(bmp);
            bmp = nullptr;
        }
    }
    CloseHandle(f);
    return bmp;
}

class Provider final : public IInitializeWithStream, public IThumbnailProvider {
public:
    Provider() { InterlockedIncrement(&g_refs); }

    IFACEMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        if (iid == IID_IUnknown || iid == __uuidof(IInitializeWithStream)) *out = static_cast<IInitializeWithStream *>(this);
        else if (iid == __uuidof(IThumbnailProvider)) *out = static_cast<IThumbnailProvider *>(this);
        else {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&m_ref)); }
    IFACEMETHODIMP_(ULONG) Release() override {
        const long r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return ULONG(r);
    }

    IFACEMETHODIMP Initialize(IStream *s, DWORD) override {
        if (!s) return E_INVALIDARG;
        if (m_stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        m_stream = s;
        m_stream->AddRef();
        return S_OK;
    }

    IFACEMETHODIMP GetThumbnail(UINT cx, HBITMAP *bmp, WTS_ALPHATYPE *alpha) override {
        if (!bmp || !alpha) return E_POINTER;
        *bmp = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if (!m_stream) return E_UNEXPECTED;
        try {
            return make(cx, bmp, alpha);
        } catch (...) {
            return E_FAIL;
        }
    }

private:
    ~Provider() {
        if (m_stream) m_stream->Release();
        InterlockedDecrement(&g_refs);
    }

    HRESULT make(UINT cx, HBITMAP *bmp, WTS_ALPHATYPE *alpha) {
        STATSTG st{};
        if (SUCCEEDED(m_stream->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart > kMaxFile) return E_FAIL;
        std::string head(4096, '\0');
        size_t got = 0;
        while (got < head.size()) {
            ULONG n = 0;
            if (FAILED(m_stream->Read(&head[got], ULONG(head.size() - got), &n))) return E_FAIL;
            if (n == 0) break;
            got += n;
        }
        head.resize(got);
        const wchar_t *suffix = suffixFor(head);
        const std::wstring base = tempBase();
        if (!suffix || base.empty()) return E_FAIL;

        TempFile in{base + suffix}, out{base + L".fcth"};
        HANDLE f = CreateFileW(in.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr);
        if (f == INVALID_HANDLE_VALUE) return E_FAIL;
        const bool copied = copyStream(m_stream, f, head);
        CloseHandle(f);
        if (!copied || !runRenderer(in.path, out.path, cx < 16 ? 16 : cx > 1024 ? 1024 : cx)) return E_FAIL;
        *bmp = readBitmap(out.path);
        if (!*bmp) return E_FAIL;
        *alpha = WTSAT_ARGB;
        return S_OK;
    }

    long m_ref = 1;
    IStream *m_stream = nullptr;
};

class Factory final : public IClassFactory {
public:
    Factory() { InterlockedIncrement(&g_refs); }
    IFACEMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        *out = static_cast<IClassFactory *>(this);
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP_(ULONG) AddRef() override { return ULONG(InterlockedIncrement(&m_ref)); }
    IFACEMETHODIMP_(ULONG) Release() override {
        const long r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return ULONG(r);
    }
    IFACEMETHODIMP CreateInstance(IUnknown *outer, REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto *p = new (std::nothrow) Provider;
        if (!p) return E_OUTOFMEMORY;
        const HRESULT hr = p->QueryInterface(iid, out);
        p->Release();
        return hr;
    }
    IFACEMETHODIMP LockServer(BOOL lock) override {
        if (lock) InterlockedIncrement(&g_refs);
        else InterlockedDecrement(&g_refs);
        return S_OK;
    }

private:
    ~Factory() { InterlockedDecrement(&g_refs); }
    long m_ref = 1;
};
}  // namespace

BOOL APIENTRY DllMain(HMODULE m, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = m;
        DisableThreadLibraryCalls(m);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow() { return g_refs == 0 ? S_OK : S_FALSE; }

STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != kClsid) return CLASS_E_CLASSNOTAVAILABLE;
    auto *f = new (std::nothrow) Factory;
    if (!f) return E_OUTOFMEMORY;
    const HRESULT hr = f->QueryInterface(iid, out);
    f->Release();
    return hr;
}
