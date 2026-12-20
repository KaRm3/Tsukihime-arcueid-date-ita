#define _WIN32_WINNT 0x0A00
#define WINVER       0x0A00
#define UNICODE
#define _UNICODE
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "dwmapi.lib")
#endif

namespace fs = std::filesystem;

// ============================================================================
// Resource IDs & Custom Messages
// ============================================================================
#define IDR_PATCH_BUNDLE 102

enum ControlId : int {
    IDC_PATH_EDIT = 1001,
    IDC_BROWSE_BTN,
    IDC_PATH_STATUS,
    IDC_PAYLOAD_STATUS,
    IDC_CHK_UPDATE,
    IDC_CHK_BACKUP,
    IDC_PROGRESS_LABEL,
    IDC_PROGRESS_PCT,
    IDC_PROGRESS_BAR,
    IDC_LOG_EDIT,
    IDC_UNINSTALL_BTN,
    IDC_LAUNCH_BTN,
    IDC_INSTALL_BTN
};

constexpr UINT WM_APP_LOG      = WM_APP + 1;
constexpr UINT WM_APP_PROGRESS = WM_APP + 2;
constexpr UINT WM_APP_DONE     = WM_APP + 3;

// ============================================================================
// Color Palette (Tsukihime Midnight & Crimson)
// ============================================================================
constexpr COLORREF CLR_BG           = RGB(18, 20, 26);
constexpr COLORREF CLR_HEADER       = RGB(12, 14, 19);
constexpr COLORREF CLR_CARD         = RGB(27, 31, 42);
constexpr COLORREF CLR_EDIT_BG      = RGB(14, 16, 22);
constexpr COLORREF CLR_BORDER       = RGB(48, 56, 74);
constexpr COLORREF CLR_TEXT         = RGB(232, 236, 244);
constexpr COLORREF CLR_TEXT_MUTED   = RGB(150, 160, 180);
constexpr COLORREF CLR_ACCENT       = RGB(201, 42, 62);
constexpr COLORREF CLR_ACCENT_HOVER = RGB(224, 58, 78);
constexpr COLORREF CLR_ACCENT_PRESS = RGB(166, 30, 48);
constexpr COLORREF CLR_BTN_SEC      = RGB(34, 40, 54);
constexpr COLORREF CLR_BTN_SEC_HOV  = RGB(46, 54, 72);
constexpr COLORREF CLR_BTN_SEC_PRS  = RGB(26, 30, 42);
constexpr COLORREF CLR_BTN_DISABLED = RGB(36, 39, 48);
constexpr COLORREF CLR_OK           = RGB(82, 209, 138);
constexpr COLORREF CLR_WARN         = RGB(242, 184, 75);
constexpr COLORREF CLR_ERR          = RGB(235, 87, 87);

// ============================================================================
// Global State
// ============================================================================
struct AppState {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    HWND hPathEdit = nullptr;
    HWND hBrowseBtn = nullptr;
    HWND hPathStatus = nullptr;
    HWND hPayloadStatus = nullptr;
    HWND hChkUpdate = nullptr;
    HWND hChkBackup = nullptr;
    HWND hProgLabel = nullptr;
    HWND hProgPct = nullptr;
    HWND hProgress = nullptr;
    HWND hLogEdit = nullptr;
    HWND hUninstallBtn = nullptr;
    HWND hLaunchBtn = nullptr;
    HWND hInstallBtn = nullptr;

    HFONT hFontTitle = nullptr;
    HFONT hFontSub = nullptr;
    HFONT hFontBadge = nullptr;
    HFONT hFontUI = nullptr;
    HFONT hFontUIBold = nullptr;
    HFONT hFontMono = nullptr;

    HBRUSH hBrBg = nullptr;
    HBRUSH hBrEdit = nullptr;

    UINT dpi = 96;
    bool optDisableUpdate = true;
    bool optCreateBackup = true;
    bool pathValid = false;
    bool payloadAvailable = false;
    bool payloadIsEmbedded = false;
    std::wstring externalPayloadPath;
    std::atomic<bool> busy{false};
    std::thread worker;
};

static AppState g_app;

// ============================================================================
// Helpers: DPI, Strings, Theme, Process Check
// ============================================================================
static int S(int px) {
    return MulDiv(px, static_cast<int>(g_app.dpi), 96);
}

static UINT GetEffectiveDpi(HWND hwnd) {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(hUser32, "GetDpiForWindow"));
        if (fn && hwnd) {
            UINT d = fn(hwnd);
            if (d > 0) return d;
        }
    }
    HDC hdc = GetDC(hwnd);
    UINT dpi = hdc ? static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSY)) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);
    return dpi > 0 ? dpi : 96;
}

static void EnableDpiAwareness() {
    HMODULE hUser32 = GetModuleHandleW(L"user32.dll");
    if (hUser32) {
        using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(hUser32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)));
            return;
        }
    }
    SetProcessDPIAware();
}

static void DisableVisualTheme(HWND ctrl) {
    HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
    if (!hUx) return;
    using SetThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
    auto fn = reinterpret_cast<SetThemeFn>(GetProcAddress(hUx, "SetWindowTheme"));
    if (fn) fn(ctrl, L"", L"");
    FreeLibrary(hUx);
}

static void ApplyDarkTitleBar(HWND hwnd) {
    BOOL dark = TRUE;
    constexpr DWORD kAttr20 = 20;
    constexpr DWORD kAttr19 = 19;
    if (FAILED(DwmSetWindowAttribute(hwnd, kAttr20, &dark, sizeof(dark)))) {
        DwmSetWindowAttribute(hwnd, kAttr19, &dark, sizeof(dark));
    }
}

static std::wstring GetExeDir() {
    std::wstring buf(MAX_PATH, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    while (len >= buf.size() - 1) {
        buf.resize(buf.size() * 2);
        len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    }
    buf.resize(len);
    return fs::path(buf).parent_path().wstring();
}

static std::wstring GetEnvVarW(const wchar_t* name) {
    DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return L"";
    std::wstring val(needed, L'\0');
    DWORD written = GetEnvironmentVariableW(name, val.data(), needed);
    val.resize(written);
    return val;
}

static std::wstring TimestampNow() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::wostringstream oss;
    oss << std::setfill(L'0')
        << std::setw(4) << st.wYear
        << std::setw(2) << st.wMonth
        << std::setw(2) << st.wDay << L"_"
        << std::setw(2) << st.wHour
        << std::setw(2) << st.wMinute
        << std::setw(2) << st.wSecond;
    return oss.str();
}

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

static bool EndsWithCI(const std::string& s, const char* suffix) {
    size_t slen = std::strlen(suffix);
    if (s.size() < slen) return false;
    for (size_t i = 0; i < slen; ++i) {
        char a = s[s.size() - slen + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

static bool IsProcessRunning(const wchar_t* exeName) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool found = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, exeName) == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return found;
}

static bool ReadFileBytes(const fs::path& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return f.good() || f.eof();
}

static bool WriteFileBytesRaw(const fs::path& p, const std::string& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    if (!data.empty()) {
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
    }
    return f.good();
}

static bool WriteFileBytesNoBom(const fs::path& p, const std::string& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    size_t offset = 0;
    if (data.size() >= 3 &&
        static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        offset = 3;
    }
    if (data.size() > offset) {
        f.write(data.data() + offset, static_cast<std::streamsize>(data.size() - offset));
    }
    return f.good();
}

static void StripBomInPlace(std::string& s) {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEF &&
        static_cast<unsigned char>(s[1]) == 0xBB &&
        static_cast<unsigned char>(s[2]) == 0xBF) {
        s.erase(0, 3);
    }
}

// ============================================================================
// Binary Bundle Parser (TSUKIPK1)
// ============================================================================
struct BundleEntry {
    std::string relPath; // relative to resources/www, forward slashes
    std::string data;
};

static bool IsSafeRelPath(const std::string& p) {
    if (p.empty() || p.size() > 512) return false;
    if (p[0] == '/' || p[0] == '\\') return false;
    if (p.find(':') != std::string::npos) return false;
    if (p.find("..") != std::string::npos) return false;
    return true;
}

static fs::path RelPathToFs(const fs::path& base, const std::string& rel) {
    std::wstring w = Utf8ToWide(rel);
    std::replace(w.begin(), w.end(), L'/', L'\\');
    return base / w;
}

static bool ParsePatchBundle(const std::string& raw, std::vector<BundleEntry>& out, std::wstring& errOut) {
    out.clear();
    if (raw.size() < 12 || std::memcmp(raw.data(), "TSUKIPK1", 8) != 0) {
        errOut = L"Intestazione pacchetto patch non valida (atteso TSUKIPK1).";
        return false;
    }

    size_t pos = 8;
    uint32_t count = 0;
    std::memcpy(&count, raw.data() + pos, sizeof(count));
    pos += sizeof(count);

    if (count == 0 || count > 10000) {
        errOut = L"Numero di file nel pacchetto patch non valido.";
        return false;
    }

    out.reserve(count);
    for (uint32_t idx = 0; idx < count; ++idx) {
        if (pos + sizeof(uint32_t) > raw.size()) {
            errOut = L"Pacchetto patch troncato (lunghezza percorso).";
            return false;
        }
        uint32_t pathLen = 0;
        std::memcpy(&pathLen, raw.data() + pos, sizeof(pathLen));
        pos += sizeof(pathLen);

        if (pathLen == 0 || pathLen > 512 || pos + pathLen > raw.size()) {
            errOut = L"Percorso non valido nel pacchetto patch.";
            return false;
        }
        std::string relPath(raw.data() + pos, pathLen);
        pos += pathLen;

        if (!IsSafeRelPath(relPath)) {
            errOut = L"Percorso non consentito nel pacchetto patch: " + Utf8ToWide(relPath);
            return false;
        }

        if (pos + sizeof(uint64_t) > raw.size()) {
            errOut = L"Pacchetto patch troncato (dimensione file).";
            return false;
        }
        uint64_t dataLen = 0;
        std::memcpy(&dataLen, raw.data() + pos, sizeof(dataLen));
        pos += sizeof(dataLen);

        if (dataLen > raw.size() - pos) {
            errOut = L"Pacchetto patch troncato (dati file).";
            return false;
        }
        std::string data(raw.data() + pos, static_cast<size_t>(dataLen));
        pos += static_cast<size_t>(dataLen);

        out.push_back(BundleEntry{ std::move(relPath), std::move(data) });
    }
    return true;
}

// ============================================================================
// Lightweight Strict JSON String-Array Validator (RFC-8259)
// ============================================================================
static int CountJsonStringArray(const std::string& raw, std::string& errOut) {
    size_t n = raw.size();
    size_t i = 0;
    if (n >= 3 &&
        static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        i = 3;
    }
    auto skipWs = [&]() {
        while (i < n && (raw[i] == ' ' || raw[i] == '\t' || raw[i] == '\r' || raw[i] == '\n')) ++i;
    };

    skipWs();
    if (i >= n || raw[i] != '[') {
        errOut = "Il file JSON non inizia con '['.";
        return -1;
    }
    ++i;
    skipWs();
    if (i < n && raw[i] == ']') {
        ++i;
        skipWs();
        if (i != n) {
            errOut = "Caratteri extra dopo la chiusura dell'array JSON.";
            return -1;
        }
        return 0;
    }

    int count = 0;
    while (i < n) {
        skipWs();
        if (i >= n || raw[i] != '"') {
            errOut = "Elemento non stringa o sintassi non valida all'indice " + std::to_string(count) + ".";
            return -1;
        }
        ++i;
        bool closed = false;
        while (i < n) {
            unsigned char ch = static_cast<unsigned char>(raw[i]);
            if (ch == '\\') {
                if (i + 1 >= n) {
                    errOut = "Sequenza di escape incompleta all'indice " + std::to_string(count) + ".";
                    return -1;
                }
                i += 2;
                continue;
            }
            if (ch == '"') {
                ++i;
                closed = true;
                break;
            }
            if (ch < 0x20) {
                errOut = "Carattere di controllo non escapato all'indice " + std::to_string(count) + ".";
                return -1;
            }
            ++i;
        }
        if (!closed) {
            errOut = "Stringa non chiusa all'indice " + std::to_string(count) + ".";
            return -1;
        }
        ++count;
        skipWs();
        if (i < n && raw[i] == ',') {
            ++i;
            continue;
        }
        if (i < n && raw[i] == ']') {
            ++i;
            break;
        }
        errOut = "Attesa ',' o ']' dopo l'indice " + std::to_string(count - 1) + ".";
        return -1;
    }

    skipWs();
    if (i != n) {
        errOut = "Caratteri imprevisti dopo la fine dell'array JSON.";
        return -1;
    }
    return count;
}

// ============================================================================
// Payload Discovery (Embedded RCDATA or External payload_bundle.bin)
// ============================================================================
static bool LoadEmbeddedPayload(std::string& out) {
    HRSRC hRes = FindResourceW(g_app.hInst, MAKEINTRESOURCEW(IDR_PATCH_BUNDLE), RT_RCDATA);
    if (!hRes) return false;
    HGLOBAL hMem = LoadResource(g_app.hInst, hRes);
    if (!hMem) return false;
    DWORD sz = SizeofResource(g_app.hInst, hRes);
    if (sz == 0) return false;
    const void* ptr = LockResource(hMem);
    if (!ptr) return false;
    out.assign(reinterpret_cast<const char*>(ptr), sz);
    return true;
}

static void DetectPayloadSource() {
    g_app.payloadAvailable = false;
    g_app.payloadIsEmbedded = false;
    g_app.externalPayloadPath.clear();

    // 1. Check embedded RCDATA first (standalone mode)
    HRSRC hRes = FindResourceW(g_app.hInst, MAKEINTRESOURCEW(IDR_PATCH_BUNDLE), RT_RCDATA);
    if (hRes && SizeofResource(g_app.hInst, hRes) > 1000) {
        g_app.payloadAvailable = true;
        g_app.payloadIsEmbedded = true;
    }

    // 2. External payload_bundle.bin next to installer overrides embedded payload if present
    fs::path exeDir(GetExeDir());
    std::vector<fs::path> candidates = {
        exeDir / L"payload_bundle.bin",
        exeDir / L"patch" / L"payload_bundle.bin",
        exeDir / L"patch ita" / L"payload_bundle.bin"
    };
    for (const auto& c : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(c, ec)) {
            g_app.payloadAvailable = true;
            g_app.payloadIsEmbedded = false;
            g_app.externalPayloadPath = c.wstring();
            break;
        }
    }
}

static bool IsValidGameRoot(const fs::path& root) {
    std::error_code ec;
    return fs::is_regular_file(root / L"resources" / L"www" / L"assets" / L"text.json", ec) &&
           fs::is_regular_file(root / L"resources" / L"www" / L"js" / L"languages.js", ec);
}

static std::wstring AutoDetectGameRoot() {
    std::wstring userProfile = GetEnvVarW(L"USERPROFILE");
    fs::path exeDir(GetExeDir());
    std::vector<fs::path> candidates = {
        exeDir,
        exeDir.parent_path(),
        fs::path(userProfile) / L"Downloads" / L"Tsukihime-win-x64",
        fs::path(userProfile) / L"Desktop" / L"Tsukihime-win-x64",
        fs::path(L"C:\\Games\\Tsukihime-win-x64")
    };
    for (const auto& c : candidates) {
        if (!c.empty() && IsValidGameRoot(c)) {
            return c.wstring();
        }
    }
    if (!userProfile.empty()) {
        return (fs::path(userProfile) / L"Downloads" / L"Tsukihime-win-x64").wstring();
    }
    return L"";
}

// ============================================================================

// Patching style.css (append/remove Italian prologue subtitle rules)
static const char* kStyleItBegin = "/* Italian subtitles for the prologue movie. */";
static const char* kStyleItBlock =
    "\n/* Italian subtitles for the prologue movie. */\n"
    "html[lang=\"it\"] #movie-subs .sub { font-family: var(--story-font); letter-spacing: 0; }\n"
    "html[lang=\"it\"] #movie-subs .pic { color: #b8c8e8; font-family: var(--story-font); font-size: 42px; letter-spacing: 0; }\n";

static bool PatchStyleCss(const fs::path& cssPath, std::wstring& statusMsg) {
    std::error_code ec;
    if (!fs::is_regular_file(cssPath, ec)) {
        statusMsg = L"style.css non trovato (regole sottotitoli saltate).";
        return true;
    }
    std::ifstream in(cssPath, std::ios::binary);
    if (!in) {
        statusMsg = L"Impossibile leggere style.css.";
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    if (content.find("html[lang=\"it\"] #movie-subs") != std::string::npos) {
        statusMsg = L"style.css contiene gia le regole per i sottotitoli italiani.";
        return true;
    }
    if (!content.empty() && content.back() != '\n') content.push_back('\n');
    content += kStyleItBlock;
    std::ofstream out(cssPath, std::ios::binary | std::ios::trunc);
    if (!out || !out.write(content.data(), static_cast<std::streamsize>(content.size()))) {
        statusMsg = L"Errore durante la scrittura di style.css.";
        return false;
    }
    statusMsg = L"Regole sottotitoli italiani aggiunte a style.css.";
    return true;
}

static bool RemoveItalianFromStyleCss(const fs::path& cssPath) {
    std::error_code ec;
    if (!fs::is_regular_file(cssPath, ec)) return true;
    std::ifstream in(cssPath, std::ios::binary);
    if (!in) return false;
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();
    size_t pos = content.find(kStyleItBegin);
    if (pos == std::string::npos) return true;
    size_t end = content.find("#movie-subs .pic", pos);
    if (end != std::string::npos) {
        size_t nl = content.find('\n', end);
        end = (nl == std::string::npos) ? content.size() : nl + 1;
    } else {
        end = content.size();
    }
    while (pos > 0 && (content[pos - 1] == '\n' || content[pos - 1] == '\r')) --pos;
    std::string rebuilt = content.substr(0, pos) + "\n" + content.substr(end);
    std::ofstream out(cssPath, std::ios::binary | std::ios::trunc);
    return static_cast<bool>(out && out.write(rebuilt.data(), static_cast<std::streamsize>(rebuilt.size())));
}

// Patching js\languages.js (JSON-safe between /* languages: */ marks)
// ============================================================================
static const char* kItalianRow =
    "  { \"code\": \"it\", \"plate\": \"ITALIANO\", \"name\": \"Italian\", "
    "\"row\": \"Traduzione italiana amatoriale.\", "
    "\"start\": \"The game starts in ITALIANO.\", "
    "\"layers\": [\"it\"], \"scripts\": \"en\", \"html\": \"it\", \"device\": true }";

static bool PatchLanguagesJs(const fs::path& langJsPath, std::wstring& statusMsg) {
    std::string content;
    if (!ReadFileBytes(langJsPath, content)) {
        statusMsg = L"Impossibile leggere js\\languages.js.";
        return false;
    }
    StripBomInPlace(content);

    size_t startMark = content.find("/* languages: */");
    size_t endMark = content.find("/* :languages */");
    if (startMark == std::string::npos || endMark == std::string::npos || endMark <= startMark) {
        statusMsg = L"Struttura LANGUAGE_TABLE non riconosciuta in js\\languages.js.";
        return false;
    }

    std::string tableRegion = content.substr(startMark, endMark - startMark);
    if (tableRegion.find("\"code\": \"it\"") != std::string::npos ||
        tableRegion.find("\"code\":\"it\"") != std::string::npos) {
        statusMsg = L"js\\languages.js contiene gia la configurazione italiana.";
        return true;
    }

    size_t esPos = content.find("\"code\": \"es\"", startMark);
    if (esPos == std::string::npos) esPos = content.find("\"code\":\"es\"", startMark);

    if (esPos != std::string::npos && esPos < endMark) {
        size_t lineStart = content.rfind('\n', esPos);
        size_t insertPos = (lineStart == std::string::npos) ? esPos : lineStart + 1;
        std::string row = std::string(kItalianRow) + ",\n";
        content.insert(insertPos, row);
    } else {
        size_t closeBracket = content.rfind(']', endMark);
        if (closeBracket == std::string::npos || closeBracket <= startMark) {
            statusMsg = L"Chiusura array non trovata in js\\languages.js.";
            return false;
        }
        size_t lastBrace = content.rfind('}', closeBracket);
        if (lastBrace == std::string::npos || lastBrace <= startMark) {
            statusMsg = L"Nessuna voce valida trovata in LANGUAGE_TABLE.";
            return false;
        }
        size_t afterBrace = lastBrace + 1;
        while (afterBrace < closeBracket &&
               (content[afterBrace] == ' ' || content[afterBrace] == '\t' ||
                content[afterBrace] == '\r' || content[afterBrace] == '\n')) {
            ++afterBrace;
        }
        if (afterBrace >= closeBracket || content[afterBrace] != ',') {
            content.insert(lastBrace + 1, ",");
            closeBracket += 1;
        }
        std::string row = std::string("\n") + kItalianRow + "\n";
        content.insert(closeBracket, row);
    }

    if (!WriteFileBytesNoBom(langJsPath, content)) {
        statusMsg = L"Errore durante la scrittura di js\\languages.js.";
        return false;
    }
    statusMsg = L"Voce ITALIANO aggiunta con successo in js\\languages.js.";
    return true;
}

static bool RemoveItalianFromLanguagesJs(const fs::path& langJsPath) {
    std::string content;
    if (!ReadFileBytes(langJsPath, content)) return false;
    StripBomInPlace(content);

    std::istringstream iss(content);
    std::vector<std::string> lines;
    std::string line;
    bool removed = false;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find("\"code\": \"it\"") != std::string::npos ||
            line.find("\"code\":\"it\"") != std::string::npos) {
            removed = true;
            continue;
        }
        lines.push_back(line);
    }
    if (!removed) return true;

    std::ostringstream oss;
    for (size_t idx = 0; idx < lines.size(); ++idx) {
        oss << lines[idx];
        if (idx + 1 < lines.size()) oss << "\n";
    }
    std::string rebuilt = oss.str();

    size_t endMark = rebuilt.find("/* :languages */");
    if (endMark != std::string::npos) {
        size_t closeBracket = rebuilt.rfind(']', endMark);
        if (closeBracket != std::string::npos && closeBracket > 0) {
            size_t pos = closeBracket - 1;
            while (pos > 0 && (rebuilt[pos] == ' ' || rebuilt[pos] == '\t' ||
                               rebuilt[pos] == '\r' || rebuilt[pos] == '\n')) {
                --pos;
            }
            if (rebuilt[pos] == ',') {
                rebuilt.erase(pos, 1);
            }
        }
    }
    return WriteFileBytesNoBom(langJsPath, rebuilt);
}

// ============================================================================
// UI Thread Messaging Helpers
// ============================================================================
static void PostLog(const std::wstring& msg) {
    auto* copy = new std::wstring(msg);
    PostMessageW(g_app.hwnd, WM_APP_LOG, 0, reinterpret_cast<LPARAM>(copy));
}

static void PostProgress(int pct, const std::wstring& statusText) {
    auto* copy = new std::wstring(statusText);
    PostMessageW(g_app.hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(pct), reinterpret_cast<LPARAM>(copy));
}

static void PostDone(bool ok, const std::wstring& summary) {
    auto* copy = new std::wstring(summary);
    PostMessageW(g_app.hwnd, WM_APP_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(copy));
}

// ============================================================================
// Background Worker: Install
// ============================================================================
static void RunInstallWorker(std::wstring gameRootStr, bool disableUpdate, bool createBackup,
                             bool useEmbedded, std::wstring extPayload) {
    fs::path root(gameRootStr);
    fs::path www = root / L"resources" / L"www";
    fs::path enJsonPath = www / L"assets" / L"text.json";
    fs::path langJsPath = www / L"js" / L"languages.js";
    fs::path origJsDir  = root / L"backups_it" / L"orig_js";

    PostProgress(5, L"Controllo processi e cartelle...");
    PostLog(L"[INFO] Cartella gioco: " + root.wstring());

    if (IsProcessRunning(L"Tsukihime.exe")) {
        PostLog(L"[ERRORE] Tsukihime.exe risulta attualmente aperto.");
        PostDone(false, L"Chiudi completamente Tsukihime prima di installare la patch.");
        return;
    }

    if (!IsValidGameRoot(root)) {
        PostLog(L"[ERRORE] Struttura webapp non trovata in resources\\www.");
        PostDone(false, L"Cartella di gioco non valida. Seleziona la cartella principale di Tsukihime-win-x64.");
        return;
    }

    // 1. Load & unpack patch bundle
    PostProgress(16, L"Caricamento pacchetto patch italiana...");
    std::string rawBundle;
    if (useEmbedded) {
        PostLog(L"[INFO] Sorgente traduzione: pacchetto completo integrato (.exe).");
        if (!LoadEmbeddedPayload(rawBundle)) {
            PostLog(L"[ERRORE] Impossibile estrarre la risorsa integrata della patch.");
            PostDone(false, L"Risorsa interna della patch non trovata.");
            return;
        }
    } else {
        PostLog(L"[INFO] Sorgente traduzione esterna: " + extPayload);
        if (!ReadFileBytes(extPayload, rawBundle)) {
            PostLog(L"[ERRORE] Impossibile leggere il pacchetto esterno payload_bundle.bin.");
            PostDone(false, L"Impossibile leggere il pacchetto esterno payload_bundle.bin.");
            return;
        }
    }

    std::vector<BundleEntry> entries;
    std::wstring parseErr;
    if (!ParsePatchBundle(rawBundle, entries, parseErr)) {
        PostLog(L"[ERRORE] " + parseErr);
        PostDone(false, parseErr);
        return;
    }
    rawBundle.clear();
    rawBundle.shrink_to_fit();
    PostLog(L"[OK] Pacchetto letto: " + std::to_wstring(entries.size()) + L" file (testi, menu grafici e script UI).");

    // Locate assets/it/text.json inside the bundle for strict validation
    const BundleEntry* textEntry = nullptr;
    for (const auto& e : entries) {
        if (e.relPath == "assets/it/text.json") {
            textEntry = &e;
            break;
        }
    }
    if (!textEntry) {
        PostLog(L"[ERRORE] assets/it/text.json mancante nel pacchetto.");
        PostDone(false, L"Pacchetto patch incompleto: manca assets/it/text.json.");
        return;
    }

    // 2. Validate EN & IT JSON alignment
    PostProgress(32, L"Validazione integrita JSON (43.960 stringhe)...");
    std::string enRaw;
    if (!ReadFileBytes(enJsonPath, enRaw)) {
        PostLog(L"[ERRORE] Impossibile leggere assets\\text.json originale.");
        PostDone(false, L"Errore di lettura su assets\\text.json originale.");
        return;
    }

    std::string jsonErr;
    int enCount = CountJsonStringArray(enRaw, jsonErr);
    if (enCount <= 0) {
        PostLog(L"[ERRORE] JSON originale non valido: " + Utf8ToWide(jsonErr));
        PostDone(false, L"Il file originale assets\\text.json sembra danneggiato.");
        return;
    }

    int itCount = CountJsonStringArray(textEntry->data, jsonErr);
    if (itCount <= 0) {
        PostLog(L"[ERRORE] JSON italiano non valido: " + Utf8ToWide(jsonErr));
        PostDone(false, L"Il file tradotto contiene un errore di sintassi JSON.");
        return;
    }

    if (itCount != enCount) {
        PostLog(L"[BLOCCO] Disallineamento stringhe: EN=" + std::to_wstring(enCount) +
                L" vs IT=" + std::to_wstring(itCount));
        PostDone(false, L"Installazione annullata: il numero di stringhe non corrisponde all'originale.");
        return;
    }
    PostLog(L"[OK] JSON validato: " + std::to_wstring(itCount) + L"/" + std::to_wstring(enCount) + L" stringhe integre.");

    // 3. Backup existing files + preserve pristine JS originals for clean uninstall
    PostProgress(48, L"Backup file esistenti e script originali...");
    std::error_code ec;
    fs::create_directories(origJsDir, ec);
    fs::path bakDir;
    if (createBackup) {
        bakDir = root / L"backups_it" / (L"installer_" + TimestampNow());
        fs::create_directories(bakDir, ec);
        if (fs::is_regular_file(langJsPath, ec)) {
            fs::create_directories(bakDir / L"js", ec);
            fs::copy_file(langJsPath, bakDir / L"js" / L"languages.js.bak",
                          fs::copy_options::overwrite_existing, ec);
        }
    }

    int origSaved = 0;
    for (const auto& e : entries) {
        fs::path target = RelPathToFs(www, e.relPath);
        if (!fs::is_regular_file(target, ec)) continue;

        if (createBackup) {
            fs::path bakDst = RelPathToFs(bakDir, e.relPath);
            fs::create_directories(bakDst.parent_path(), ec);
            fs::copy_file(target, bakDst, fs::copy_options::overwrite_existing, ec);
        }

        // Save first clean copy of overwritten JS files so Uninstall can always restore them
        if (e.relPath.rfind("js/", 0) == 0) {
            fs::path origCopy = origJsDir / target.filename();
            if (!fs::is_regular_file(origCopy, ec)) {
                fs::copy_file(target, origCopy, fs::copy_options::none, ec);
                if (!ec) ++origSaved;
            }
        }
    }
    if (createBackup) {
        PostLog(L"[BACKUP] Salvato in: " + bakDir.wstring());
    }
    if (origSaved > 0) {
        PostLog(L"[BACKUP] Salvati " + std::to_wstring(origSaved) + L" script JS originali per eventuale disinstallazione.");
    }

    // 4. Write all files from bundle (assets\it\* + js\*.js)
    PostProgress(62, L"Installazione testi, menu grafici e script interfaccia...");
    int writtenAssets = 0;
    int writtenJs = 0;
    size_t total = entries.size();
    for (size_t i = 0; i < total; ++i) {
        const auto& e = entries[i];
        fs::path dst = RelPathToFs(www, e.relPath);
        bool isText = EndsWithCI(e.relPath, ".json") || EndsWithCI(e.relPath, ".js");
        bool ok = isText ? WriteFileBytesNoBom(dst, e.data) : WriteFileBytesRaw(dst, e.data);
        if (!ok) {
            PostLog(L"[ERRORE] Scrittura fallita su: " + dst.wstring());
            PostDone(false, L"Impossibile scrivere: " + dst.wstring() + L"\nVerifica permessi o file bloccati.");
            return;
        }
        if (e.relPath.rfind("js/", 0) == 0) ++writtenJs;
        else ++writtenAssets;

        int pct = 62 + static_cast<int>(((i + 1) * 20) / total);
        PostProgress(pct, L"Installazione file (" + std::to_wstring(i + 1) + L"/" + std::to_wstring(total) + L")...");
    }
    PostLog(L"[OK] Installati " + std::to_wstring(writtenAssets) + L" file in assets\\it\\ (testo, sistema e menu grafici) e " +
            std::to_wstring(writtenJs) + L" script in js\\.");

    // 5. Patch js\languages.js
    PostProgress(86, L"Configurazione selettore lingua (js\\languages.js)...");
    std::wstring langMsg;
    if (!PatchLanguagesJs(langJsPath, langMsg)) {
        PostLog(L"[ERRORE] " + langMsg);
        PostDone(false, langMsg);
        return;
    }
    PostLog(L"[OK] " + langMsg);
    std::wstring cssMsg;
    if (!PatchStyleCss(www / L"style.css", cssMsg)) {
        PostLog(L"[AVVISO] " + cssMsg);
    } else {
        PostLog(L"[OK] " + cssMsg);
    }

    // 6. Disable %APPDATA%\Tsukihime\update if requested
    if (disableUpdate) {
        PostProgress(94, L"Verifica cartella AppData\\Tsukihime\\update...");
        std::wstring appData = GetEnvVarW(L"APPDATA");
        if (!appData.empty()) {
            fs::path updDir = fs::path(appData) / L"Tsukihime" / L"update";
            if (fs::is_directory(updDir, ec)) {
                fs::path bakUpd = fs::path(appData) / L"Tsukihime" / (L"update_bak_" + TimestampNow());
                fs::rename(updDir, bakUpd, ec);
                if (!ec) {
                    PostLog(L"[OK] Cartella AppData\\Tsukihime\\update spostata in: " + bakUpd.filename().wstring());
                } else {
                    PostLog(L"[AVVISO] Impossibile rinominare AppData\\Tsukihime\\update (chiudi il gioco e riprova).");
                }
            } else {
                PostLog(L"[OK] Nessun aggiornamento AppData attivo che oscuri la patch.");
            }
        }
    }

    PostProgress(100, L"Installazione completata!");
    PostLog(L"[FATTO] Patch italiana completa pronta (testi + menu + interfaccia). Avvia Tsukihime e seleziona ITALIANO in LANGUAGE.");
    PostDone(true, L"Installazione completata con successo!\n\nTesti, menu di gioco, impostazioni e galleria sono ora pronti in italiano.\nAvvia Tsukihime e scegli ITALIANO nella schermata LANGUAGE (evita 'Check for Updates').");
}

// ============================================================================
// Background Worker: Uninstall / Restore
// ============================================================================
static void RunUninstallWorker(std::wstring gameRootStr) {
    fs::path root(gameRootStr);
    fs::path www = root / L"resources" / L"www";
    fs::path itDir = www / L"assets" / L"it";
    fs::path jsDir = www / L"js";
    fs::path langJsPath = jsDir / L"languages.js";
    fs::path origJsDir = root / L"backups_it" / L"orig_js";

    PostProgress(15, L"Controllo processo Tsukihime.exe...");
    if (IsProcessRunning(L"Tsukihime.exe")) {
        PostLog(L"[ERRORE] Chiudi Tsukihime.exe prima di disinstallare.");
        PostDone(false, L"Chiudi Tsukihime prima di procedere con la disinstallazione.");
        return;
    }

    PostProgress(40, L"Rimozione cartella assets\\it...");
    std::error_code ec;
    if (fs::exists(itDir, ec)) {
        fs::remove_all(itDir, ec);
        if (ec) {
            PostLog(L"[ERRORE] Impossibile rimuovere assets\\it.");
            PostDone(false, L"Errore durante la rimozione di assets\\it.");
            return;
        }
        PostLog(L"[OK] Cartella resources\\www\\assets\\it rimossa.");
    } else {
        PostLog(L"[INFO] Nessuna cartella assets\\it presente.");
    }

    PostProgress(65, L"Ripristino js\\languages.js...");
    if (fs::is_regular_file(langJsPath, ec)) {
        if (RemoveItalianFromLanguagesJs(langJsPath)) {
            PostLog(L"[OK] Voce ITALIANO rimossa da js\\languages.js.");
        } else {
            PostLog(L"[AVVISO] Impossibile aggiornare js\\languages.js automaticamente.");
        }
    }

    if (RemoveItalianFromStyleCss(www / L"style.css")) {
        PostLog(L"[OK] Regole sottotitoli italiani rimosse da style.css.");
    } else {
        PostLog(L"[AVVISO] Impossibile aggiornare style.css automaticamente.");
    }

    PostProgress(85, L"Ripristino script originali in js\\...");
    int restoredJs = 0;
    if (fs::is_directory(origJsDir, ec)) {
        for (const auto& entry : fs::directory_iterator(origJsDir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            fs::path dst = jsDir / entry.path().filename();
            fs::copy_file(entry.path(), dst, fs::copy_options::overwrite_existing, ec);
            if (!ec) ++restoredJs;
        }
        if (restoredJs > 0) {
            fs::remove_all(origJsDir, ec);
            PostLog(L"[OK] Ripristinati " + std::to_wstring(restoredJs) + L" script JS originali.");
        }
    } else {
        PostLog(L"[INFO] Nessuna copia orig_js trovata (solo rimozione assets\\it e languages.js).");
    }

    PostProgress(100, L"Disinstallazione completata.");
    PostLog(L"[FATTO] Patch italiana rimossa. I backup restano in backups_it\\.");
    PostDone(true, L"Patch italiana disinstallata con successo.\nI tuoi salvataggi e i backup in backups_it\\ non sono stati toccati.");
}

// ============================================================================
// Folder Picker Dialog (Modern Vista+ IFileOpenDialog)
// ============================================================================
static bool BrowseForFolder(HWND owner, std::wstring& outPath) {
    IFileOpenDialog* pDlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&pDlg));
    if (FAILED(hr) || !pDlg) return false;

    DWORD opts = 0;
    if (SUCCEEDED(pDlg->GetOptions(&opts))) {
        pDlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }
    pDlg->SetTitle(L"Seleziona la cartella principale di Tsukihime-win-x64");

    bool ok = false;
    if (SUCCEEDED(pDlg->Show(owner))) {
        IShellItem* pItem = nullptr;
        if (SUCCEEDED(pDlg->GetResult(&pItem)) && pItem) {
            PWSTR pszPath = nullptr;
            if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                outPath = pszPath;
                CoTaskMemFree(pszPath);
                ok = true;
            }
            pItem->Release();
        }
    }
    pDlg->Release();
    return ok;
}

// ============================================================================
// Hover Subclass for Custom Owner-Drawn Controls
// ============================================================================
static LRESULT CALLBACK HoverBtnSubclass(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                         UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    (void)uIdSubclass;
    (void)dwRefData;
    switch (msg) {
        case WM_MOUSEMOVE: {
            if (!GetPropW(hwnd, L"Hover")) {
                SetPropW(hwnd, L"Hover", reinterpret_cast<HANDLE>(1));
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        }
        case WM_MOUSELEAVE:
            RemovePropW(hwnd, L"Hover");
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        case WM_NCDESTROY:
            RemovePropW(hwnd, L"Hover");
            RemoveWindowSubclass(hwnd, HoverBtnSubclass, uIdSubclass);
            break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// ============================================================================
// UI State Refresh
// ============================================================================
static std::wstring GetEditText(HWND hEdit) {
    int len = GetWindowTextLengthW(hEdit);
    std::wstring s(len, L'\0');
    if (len > 0) GetWindowTextW(hEdit, s.data(), len + 1);
    return s;
}

static void AppendLogLine(const std::wstring& line) {
    int len = GetWindowTextLengthW(g_app.hLogEdit);
    SendMessageW(g_app.hLogEdit, EM_SETSEL, len, len);
    std::wstring text = (len > 0 ? L"\r\n" : L"") + line;
    SendMessageW(g_app.hLogEdit, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(g_app.hLogEdit, EM_SCROLLCARET, 0, 0);
}

static void RefreshValidationUI() {
    std::wstring pathStr = GetEditText(g_app.hPathEdit);
    fs::path p(pathStr);
    g_app.pathValid = !pathStr.empty() && IsValidGameRoot(p);

    if (g_app.pathValid) {
        SetWindowTextW(g_app.hPathStatus, L"\u2713 Cartella Tsukihime valida (resources\\www rilevata)");
    } else {
        SetWindowTextW(g_app.hPathStatus, L"\u26A0 Seleziona la cartella principale contenente resources\\www");
    }

    if (g_app.payloadAvailable) {
        if (g_app.payloadIsEmbedded) {
            SetWindowTextW(g_app.hPayloadStatus, L"Sorgente: Patch completa integrata (.exe)");
        } else {
            SetWindowTextW(g_app.hPayloadStatus, L"Sorgente: payload_bundle.bin esterno");
        }
    } else {
        SetWindowTextW(g_app.hPayloadStatus, L"Sorgente: payload_bundle.bin mancante!");
    }

    bool busy = g_app.busy.load();
    EnableWindow(g_app.hInstallBtn, !busy && g_app.pathValid && g_app.payloadAvailable);
    EnableWindow(g_app.hUninstallBtn, !busy && g_app.pathValid);
    EnableWindow(g_app.hBrowseBtn, !busy);
    EnableWindow(g_app.hPathEdit, !busy);

    std::error_code ec;
    bool hasExe = g_app.pathValid && fs::is_regular_file(p / L"Tsukihime.exe", ec);
    EnableWindow(g_app.hLaunchBtn, !busy && hasExe);

    InvalidateRect(g_app.hPathStatus, nullptr, TRUE);
    InvalidateRect(g_app.hPayloadStatus, nullptr, TRUE);
    InvalidateRect(g_app.hInstallBtn, nullptr, TRUE);
    InvalidateRect(g_app.hUninstallBtn, nullptr, TRUE);
    InvalidateRect(g_app.hLaunchBtn, nullptr, TRUE);
}

// ============================================================================
// Custom Painting: Header, Owner-Drawn Buttons & Checkboxes
// ============================================================================
static void FillRoundRect(HDC hdc, const RECT& r, int radius, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

static void DrawCustomButton(const DRAWITEMSTRUCT* dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool hovered = GetPropW(dis->hwndItem, L"Hover") != nullptr;
    bool primary = (dis->CtlID == IDC_INSTALL_BTN);

    FillRect(hdc, &rc, g_app.hBrBg);

    COLORREF bg, brd, fg;
    if (disabled) {
        bg = CLR_BTN_DISABLED;
        brd = RGB(52, 56, 68);
        fg = RGB(105, 112, 128);
    } else if (primary) {
        bg = pressed ? CLR_ACCENT_PRESS : (hovered ? CLR_ACCENT_HOVER : CLR_ACCENT);
        brd = hovered ? RGB(240, 88, 108) : CLR_ACCENT;
        fg = RGB(255, 255, 255);
    } else {
        bg = pressed ? CLR_BTN_SEC_PRS : (hovered ? CLR_BTN_SEC_HOV : CLR_BTN_SEC);
        brd = hovered ? RGB(82, 94, 120) : CLR_BORDER;
        fg = CLR_TEXT;
    }

    FillRoundRect(hdc, rc, S(8), bg, brd);

    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    HGDIOBJ oldFont = SelectObject(hdc, primary ? g_app.hFontUIBold : g_app.hFontUI);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
}

static void DrawCustomCheckbox(const DRAWITEMSTRUCT* dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    FillRect(hdc, &rc, g_app.hBrBg);

    bool checked = (dis->CtlID == IDC_CHK_UPDATE) ? g_app.optDisableUpdate : g_app.optCreateBackup;
    bool hovered = GetPropW(dis->hwndItem, L"Hover") != nullptr;

    int boxSz = S(18);
    int top = (rc.bottom - rc.top - boxSz) / 2;
    RECT box{ rc.left, top, rc.left + boxSz, top + boxSz };

    COLORREF fill = checked ? CLR_ACCENT : CLR_CARD;
    COLORREF border = checked ? CLR_ACCENT_HOVER : (hovered ? RGB(120, 132, 158) : CLR_BORDER);
    FillRoundRect(hdc, box, S(5), fill, border);

    if (checked) {
        HPEN pen = CreatePen(PS_SOLID, std::max(2, S(2)), RGB(255, 255, 255));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        MoveToEx(hdc, box.left + S(4), box.top + S(9), nullptr);
        LineTo(hdc, box.left + S(7), box.top + S(13));
        LineTo(hdc, box.left + S(14), box.top + S(5));
        SelectObject(hdc, oldPen);
        DeleteObject(pen);
    }

    wchar_t label[256]{};
    GetWindowTextW(dis->hwndItem, label, 256);
    RECT txtRc = rc;
    txtRc.left = box.right + S(10);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, hovered ? RGB(255, 255, 255) : CLR_TEXT);
    HGDIOBJ oldFont = SelectObject(hdc, g_app.hFontUI);
    DrawTextW(hdc, label, -1, &txtRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldFont);
}

static void PaintWindow(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT cli{};
    GetClientRect(hwnd, &cli);

    FillRect(hdc, &cli, g_app.hBrBg);

    // Top Header Banner
    int hdrH = S(86);
    RECT hdrRc{ 0, 0, cli.right, hdrH };
    HBRUSH hHdr = CreateSolidBrush(CLR_HEADER);
    FillRect(hdc, &hdrRc, hHdr);
    DeleteObject(hHdr);

    // Crimson bottom accent stripe
    RECT stripe{ 0, hdrH - S(2), cli.right, hdrH };
    HBRUSH hAcc = CreateSolidBrush(CLR_ACCENT);
    FillRect(hdc, &stripe, hAcc);
    DeleteObject(hAcc);

    // Minimalist Crescent Moon emblem on left
    int cx = S(46), cy = S(42), r = S(20);
    HBRUSH moonBr = CreateSolidBrush(CLR_ACCENT);
    HPEN nullPen = static_cast<HPEN>(GetStockObject(NULL_PEN));
    HGDIOBJ oldBr = SelectObject(hdc, moonBr);
    HGDIOBJ oldPen = SelectObject(hdc, nullPen);
    Ellipse(hdc, cx - r, cy - r, cx + r, cy + r);

    HBRUSH cutBr = CreateSolidBrush(CLR_HEADER);
    SelectObject(hdc, cutBr);
    Ellipse(hdc, cx - r + S(9), cy - r - S(3), cx + r + S(9), cy + r - S(3));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(moonBr);
    DeleteObject(cutBr);

    // Header Title & Subtitle
    SetBkMode(hdc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(hdc, g_app.hFontTitle);
    SetTextColor(hdc, RGB(246, 248, 252));
    RECT titleRc{ S(80), S(16), cli.right - S(190), S(48) };
    DrawTextW(hdc, L"TSUKIHIME REMAKE", -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, g_app.hFontSub);
    SetTextColor(hdc, CLR_TEXT_MUTED);
    RECT subRc{ S(80), S(47), cli.right - S(190), S(70) };
    DrawTextW(hdc, L"Installer Patch Italiana  \u2022  Testi, Menu e UI", -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Right-aligned version pill
    RECT pillRc{ cli.right - S(178), S(28), cli.right - S(24), S(56) };
    FillRoundRect(hdc, pillRc, S(14), CLR_CARD, CLR_BORDER);
    SelectObject(hdc, g_app.hFontBadge);
    SetTextColor(hdc, RGB(215, 222, 236));
    DrawTextW(hdc, L"Patch ITA \u2022 Completa", -1, &pillRc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    // Section Label
    SelectObject(hdc, g_app.hFontUIBold);
    SetTextColor(hdc, CLR_TEXT);
    RECT sec1{ S(24), S(100), S(360), S(122) };
    DrawTextW(hdc, L"Cartella di gioco (Tsukihime-win-x64)", -1, &sec1, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // Subtle border around Path Edit and Log Edit
    auto drawFrameAround = [&](HWND child) {
        if (!child) return;
        RECT r{};
        GetWindowRect(child, &r);
        MapWindowPoints(HWND_DESKTOP, hwnd, reinterpret_cast<LPPOINT>(&r), 2);
        InflateRect(&r, 1, 1);
        HBRUSH brd = CreateSolidBrush(CLR_BORDER);
        FrameRect(hdc, &r, brd);
        DeleteObject(brd);
    };
    drawFrameAround(g_app.hPathEdit);
    drawFrameAround(g_app.hLogEdit);

    SelectObject(hdc, oldFont);
    EndPaint(hwnd, &ps);
}

// ============================================================================
// Window Procedure
// ============================================================================
static HFONT MakeFont(const wchar_t* face, int ptSize, int weight = FW_NORMAL) {
    int height = -MulDiv(ptSize, static_cast<int>(g_app.dpi), 72);
    return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, face);
}

static LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_app.hwnd = hwnd;
            g_app.dpi = GetEffectiveDpi(hwnd);
            ApplyDarkTitleBar(hwnd);

            g_app.hBrBg   = CreateSolidBrush(CLR_BG);
            g_app.hBrEdit = CreateSolidBrush(CLR_EDIT_BG);

            g_app.hFontTitle  = MakeFont(L"Segoe UI", 16, FW_BOLD);
            g_app.hFontSub    = MakeFont(L"Segoe UI", 9, FW_NORMAL);
            g_app.hFontBadge  = MakeFont(L"Segoe UI", 8, FW_SEMIBOLD);
            g_app.hFontUI     = MakeFont(L"Segoe UI", 9, FW_NORMAL);
            g_app.hFontUIBold = MakeFont(L"Segoe UI", 9, FW_SEMIBOLD);
            g_app.hFontMono   = MakeFont(L"Consolas", 9, FW_NORMAL);

            DetectPayloadSource();
            std::wstring initialPath = AutoDetectGameRoot();

            g_app.hPayloadStatus = CreateWindowExW(
                0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_RIGHT,
                S(350), S(102), S(286), S(20), hwnd,
                reinterpret_cast<HMENU>(IDC_PAYLOAD_STATUS), g_app.hInst, nullptr);
            SendMessageW(g_app.hPayloadStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontBadge), TRUE);

            g_app.hPathEdit = CreateWindowExW(
                0, L"EDIT", initialPath.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
                S(25), S(127), S(502), S(28), hwnd,
                reinterpret_cast<HMENU>(IDC_PATH_EDIT), g_app.hInst, nullptr);
            SendMessageW(g_app.hPathEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontUI), TRUE);
            SendMessageW(g_app.hPathEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(6), S(6)));

            g_app.hBrowseBtn = CreateWindowExW(
                0, L"BUTTON", L"Sfoglia...",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                S(538), S(126), S(98), S(30), hwnd,
                reinterpret_cast<HMENU>(IDC_BROWSE_BTN), g_app.hInst, nullptr);
            SetWindowSubclass(g_app.hBrowseBtn, HoverBtnSubclass, 1, 0);

            g_app.hPathStatus = CreateWindowExW(
                0, L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                S(24), S(162), S(612), S(20), hwnd,
                reinterpret_cast<HMENU>(IDC_PATH_STATUS), g_app.hInst, nullptr);
            SendMessageW(g_app.hPathStatus, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontBadge), TRUE);

            g_app.hChkUpdate = CreateWindowExW(
                0, L"BUTTON", L"Disattiva cartella AppData\\Tsukihime\\update (consigliato per mostrare ITALIANO)",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                S(24), S(194), S(612), S(26), hwnd,
                reinterpret_cast<HMENU>(IDC_CHK_UPDATE), g_app.hInst, nullptr);
            SetWindowSubclass(g_app.hChkUpdate, HoverBtnSubclass, 2, 0);

            g_app.hChkBackup = CreateWindowExW(
                0, L"BUTTON", L"Crea backup automatico dei file esistenti prima di installare",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                S(24), S(224), S(612), S(26), hwnd,
                reinterpret_cast<HMENU>(IDC_CHK_BACKUP), g_app.hInst, nullptr);
            SetWindowSubclass(g_app.hChkBackup, HoverBtnSubclass, 3, 0);

            g_app.hProgLabel = CreateWindowExW(
                0, L"STATIC", L"Pronto per l'installazione.", WS_CHILD | WS_VISIBLE,
                S(24), S(264), S(520), S(20), hwnd,
                reinterpret_cast<HMENU>(IDC_PROGRESS_LABEL), g_app.hInst, nullptr);
            SendMessageW(g_app.hProgLabel, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontUI), TRUE);

            g_app.hProgPct = CreateWindowExW(
                0, L"STATIC", L"0%", WS_CHILD | WS_VISIBLE | SS_RIGHT,
                S(556), S(264), S(80), S(20), hwnd,
                reinterpret_cast<HMENU>(IDC_PROGRESS_PCT), g_app.hInst, nullptr);
            SendMessageW(g_app.hProgPct, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontUIBold), TRUE);

            g_app.hProgress = CreateWindowExW(
                0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                S(24), S(288), S(612), S(16), hwnd,
                reinterpret_cast<HMENU>(IDC_PROGRESS_BAR), g_app.hInst, nullptr);
            DisableVisualTheme(g_app.hProgress);
            SendMessageW(g_app.hProgress, PBM_SETRANGE, 0, MAKELPARAM(0, 100));
            SendMessageW(g_app.hProgress, PBM_SETBARCOLOR, 0, static_cast<LPARAM>(CLR_ACCENT));
            SendMessageW(g_app.hProgress, PBM_SETBKCOLOR, 0, static_cast<LPARAM>(CLR_CARD));

            g_app.hLogEdit = CreateWindowExW(
                0, L"EDIT", L"",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                S(25), S(318), S(610), S(156), hwnd,
                reinterpret_cast<HMENU>(IDC_LOG_EDIT), g_app.hInst, nullptr);
            SendMessageW(g_app.hLogEdit, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.hFontMono), TRUE);
            SendMessageW(g_app.hLogEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(S(6), S(6)));

            g_app.hUninstallBtn = CreateWindowExW(
                0, L"BUTTON", L"Disinstalla Patch",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                S(24), S(492), S(156), S(38), hwnd,
                reinterpret_cast<HMENU>(IDC_UNINSTALL_BTN), g_app.hInst, nullptr);
            SetWindowSubclass(g_app.hUninstallBtn, HoverBtnSubclass, 4, 0);

            g_app.hLaunchBtn = CreateWindowExW(
                0, L"BUTTON", L"Avvia Gioco",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                S(320), S(492), S(124), S(38), hwnd,
                reinterpret_cast<HMENU>(IDC_LAUNCH_BTN), g_app.hInst, nullptr);
            SetWindowSubclass(g_app.hLaunchBtn, HoverBtnSubclass, 5, 0);

            g_app.hInstallBtn = CreateWindowExW(
                0, L"BUTTON", L"Installa Patch ITA",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                S(456), S(492), S(180), S(38), hwnd,
                reinterpret_cast<HMENU>(IDC_INSTALL_BTN), g_app.hInst, nullptr);
            SetWindowSubclass(g_app.hInstallBtn, HoverBtnSubclass, 6, 0);

            AppendLogLine(L"=== Tsukihime Remake - Installer Patch Italiana (Completa) ===");
            if (g_app.payloadAvailable) {
                AppendLogLine(g_app.payloadIsEmbedded
                    ? L"[OK] Pacchetto patch completo integrato nell'EXE rilevato."
                    : L"[OK] Pacchetto esterno rilevato: " + g_app.externalPayloadPath);
            } else {
                AppendLogLine(L"[AVVISO] Nessun payload_bundle.bin trovato. Compila con build.ps1 oppure affianca payload_bundle.bin all'EXE.");
            }
            RefreshValidationUI();
            return 0;
        }

        case WM_PAINT:
            PaintWindow(hwnd);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lp);
            if (dis->CtlID == IDC_CHK_UPDATE || dis->CtlID == IDC_CHK_BACKUP) {
                DrawCustomCheckbox(dis);
            } else {
                DrawCustomButton(dis);
            }
            return TRUE;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            HWND ctrl = reinterpret_cast<HWND>(lp);
            int id = GetDlgCtrlID(ctrl);
            if (id == IDC_LOG_EDIT) {
                SetTextColor(hdc, RGB(212, 220, 234));
                SetBkColor(hdc, CLR_EDIT_BG);
                return reinterpret_cast<INT_PTR>(g_app.hBrEdit);
            }
            SetBkColor(hdc, CLR_BG);
            if (id == IDC_PATH_STATUS) {
                SetTextColor(hdc, g_app.pathValid ? CLR_OK : CLR_WARN);
            } else if (id == IDC_PAYLOAD_STATUS) {
                SetTextColor(hdc, g_app.payloadAvailable ? CLR_OK : CLR_ERR);
            } else if (id == IDC_PROGRESS_PCT) {
                SetTextColor(hdc, CLR_TEXT);
            } else {
                SetTextColor(hdc, CLR_TEXT_MUTED);
            }
            return reinterpret_cast<INT_PTR>(g_app.hBrBg);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetTextColor(hdc, CLR_TEXT);
            SetBkColor(hdc, CLR_EDIT_BG);
            return reinterpret_cast<INT_PTR>(g_app.hBrEdit);
        }

        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);

            if (id == IDC_PATH_EDIT && code == EN_CHANGE) {
                RefreshValidationUI();
                return 0;
            }

            if (code == BN_CLICKED) {
                if (id == IDC_CHK_UPDATE && !g_app.busy.load()) {
                    g_app.optDisableUpdate = !g_app.optDisableUpdate;
                    InvalidateRect(g_app.hChkUpdate, nullptr, TRUE);
                } else if (id == IDC_CHK_BACKUP && !g_app.busy.load()) {
                    g_app.optCreateBackup = !g_app.optCreateBackup;
                    InvalidateRect(g_app.hChkBackup, nullptr, TRUE);
                } else if (id == IDC_BROWSE_BTN && !g_app.busy.load()) {
                    std::wstring chosen;
                    if (BrowseForFolder(hwnd, chosen)) {
                        SetWindowTextW(g_app.hPathEdit, chosen.c_str());
                        RefreshValidationUI();
                    }
                } else if (id == IDC_INSTALL_BTN && !g_app.busy.load()) {
                    if (g_app.worker.joinable()) g_app.worker.join();
                    g_app.busy.store(true);
                    RefreshValidationUI();
                    SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
                    SetWindowTextW(g_app.hProgPct, L"0%");
                    AppendLogLine(L"--- Avvio installazione ---");

                    std::wstring rootPath = GetEditText(g_app.hPathEdit);
                    g_app.worker = std::thread(
                        RunInstallWorker, rootPath,
                        g_app.optDisableUpdate, g_app.optCreateBackup,
                        g_app.payloadIsEmbedded, g_app.externalPayloadPath);
                } else if (id == IDC_UNINSTALL_BTN && !g_app.busy.load()) {
                    int ans = MessageBoxW(
                        hwnd,
                        L"Vuoi rimuovere la patch italiana (assets\\it, menu grafici e script JS) e ripristinare i file originali?\n\n"
                        L"I salvataggi e i backup in backups_it\\ resteranno intatti.",
                        L"Conferma disinstallazione",
                        MB_YESNO | MB_ICONQUESTION);
                    if (ans == IDYES) {
                        if (g_app.worker.joinable()) g_app.worker.join();
                        g_app.busy.store(true);
                        RefreshValidationUI();
                        SendMessageW(g_app.hProgress, PBM_SETPOS, 0, 0);
                        AppendLogLine(L"--- Avvio disinstallazione ---");
                        std::wstring rootPath = GetEditText(g_app.hPathEdit);
                        g_app.worker = std::thread(RunUninstallWorker, rootPath);
                    }
                } else if (id == IDC_LAUNCH_BTN && !g_app.busy.load()) {
                    fs::path exePath = fs::path(GetEditText(g_app.hPathEdit)) / L"Tsukihime.exe";
                    ShellExecuteW(hwnd, L"open", exePath.c_str(), nullptr,
                                  exePath.parent_path().c_str(), SW_SHOWNORMAL);
                }
            }
            return 0;
        }

        case WM_APP_LOG: {
            auto* msgPtr = reinterpret_cast<std::wstring*>(lp);
            if (msgPtr) {
                AppendLogLine(*msgPtr);
                delete msgPtr;
            }
            return 0;
        }

        case WM_APP_PROGRESS: {
            int pct = static_cast<int>(wp);
            SendMessageW(g_app.hProgress, PBM_SETPOS, pct, 0);
            std::wstring pctStr = std::to_wstring(pct) + L"%";
            SetWindowTextW(g_app.hProgPct, pctStr.c_str());
            auto* labelPtr = reinterpret_cast<std::wstring*>(lp);
            if (labelPtr) {
                SetWindowTextW(g_app.hProgLabel, labelPtr->c_str());
                delete labelPtr;
            }
            return 0;
        }

        case WM_APP_DONE: {
            bool ok = (wp != 0);
            auto* summaryPtr = reinterpret_cast<std::wstring*>(lp);
            std::wstring summary = summaryPtr ? *summaryPtr : L"";
            delete summaryPtr;

            g_app.busy.store(false);
            RefreshValidationUI();
            MessageBoxW(hwnd, summary.c_str(),
                        ok ? L"Operazione completata" : L"Attenzione",
                        MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONWARNING));
            return 0;
        }

        case WM_CLOSE:
            if (g_app.busy.load()) {
                MessageBoxW(hwnd, L"Attendi il completamento dell'operazione in corso.",
                            L"Operazione attiva", MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (g_app.worker.joinable()) g_app.worker.join();
            DeleteObject(g_app.hFontTitle);
            DeleteObject(g_app.hFontSub);
            DeleteObject(g_app.hFontBadge);
            DeleteObject(g_app.hFontUI);
            DeleteObject(g_app.hFontUIBold);
            DeleteObject(g_app.hFontMono);
            DeleteObject(g_app.hBrBg);
            DeleteObject(g_app.hBrEdit);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// ============================================================================
// Entry Point
// ============================================================================
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    g_app.hInst = hInstance;

    const wchar_t* kClassName = L"TsukihimeItaInstallerWnd";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) {
        CoUninitialize();
        return 1;
    }

    g_app.dpi = GetEffectiveDpi(nullptr);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{ 0, 0, S(660), S(554) };
    AdjustWindowRectEx(&rc, style, FALSE, 0);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    int x = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int y = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    HWND hwnd = CreateWindowExW(
        0, kClassName, L"Tsukihime Remake - Installer Patch Italiana",
        style, x, y, winW, winH, nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) {
        CoUninitialize();
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}