#include "common.h"
#include <bcrypt.h>
#include <knownfolders.h>
#include <sstream>
#include <cwctype>

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) {
        n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
        if (n <= 0) return L"";
        std::wstring w(n, L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), w.data(), n);
        return w;
    }
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string WideToUtf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), (int)s.size(), r.data(), n, nullptr, nullptr);
    return r;
}

std::wstring WFormat(const wchar_t* fmt, ...) {
    wchar_t buf[2048];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnwprintf_s(buf, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) return std::wstring(buf, 2047);
    return std::wstring(buf, n);
}

std::wstring TrimWs(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && iswspace(s[a])) ++a;
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::wstring ToLowerAscii(std::wstring s) {
    for (auto& c : s) if (c >= L'A' && c <= L'Z') c = (wchar_t)(c - L'A' + L'a');
    return s;
}

bool StartsWithI(const std::wstring& s, const std::wstring& prefix) {
    if (s.size() < prefix.size()) return false;
    return _wcsnicmp(s.c_str(), prefix.c_str(), prefix.size()) == 0;
}

bool EndsWithI(const std::wstring& s, const std::wstring& suffix) {
    if (s.size() < suffix.size()) return false;
    return _wcsnicmp(s.c_str() + s.size() - suffix.size(), suffix.c_str(), suffix.size()) == 0;
}

std::wstring EllipsizeText(const std::wstring& s, size_t maxChars) {
    if (s.size() <= maxChars) return s;
    if (maxChars <= 1) return s.substr(0, maxChars);
    return s.substr(0, maxChars - 1) + L"…";
}

std::wstring GetModuleFilePath() {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
        if (n < buf.size() - 1) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
        if (buf.size() > 32768) return L"";
    }
}

std::wstring GetModuleDir() { return DirNameOf(GetModuleFilePath()); }
std::wstring GetExeName() { return FileNameOf(GetModuleFilePath()); }

std::wstring JoinPath(const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    if (b.size() >= 2 && b[1] == L':') return b;
    if (b[0] == L'\\' && b.size() > 1 && b[1] == L'\\') return b;
    std::wstring r = a;
    if (r.back() != L'\\' && r.back() != L'/') r += L'\\';
    if (b[0] == L'\\' || b[0] == L'/') r += b.substr(1); else r += b;
    return r;
}

std::wstring FileNameOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}

std::wstring DirNameOf(const std::wstring& path) {
    size_t p = path.find_last_of(L"\\/");
    if (p == std::wstring::npos) return L"";
    if (p == 2 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, p);
}

std::wstring StemOf(const std::wstring& path) {
    std::wstring name = FileNameOf(path);
    size_t p = name.find_last_of(L'.');
    if (p == std::wstring::npos || p == 0) return name;
    return name.substr(0, p);
}

std::wstring GetEnvW(const wchar_t* name) {
    DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return L"";
    std::wstring s(n, L'\0');
    DWORD m = GetEnvironmentVariableW(name, s.data(), n);
    s.resize(m);
    return s;
}

bool EnsureDirectory(const std::wstring& dir) {
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) return (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
    std::wstring parent = DirNameOf(dir);
    if (!parent.empty() && parent != dir) EnsureDirectory(parent);
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS && (GetFileAttributesW(dir.c_str()) & FILE_ATTRIBUTE_DIRECTORY);
}

bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

uint64_t GetFileSizeU64(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad)) return 0;
    ULARGE_INTEGER u; u.HighPart = fad.nFileSizeHigh; u.LowPart = fad.nFileSizeLow;
    return u.QuadPart;
}

bool IsDirectoryWritable(const std::wstring& dir) {
    std::wstring probe = JoinPath(dir, L".dfy_write_probe_" + std::to_wstring(GetCurrentProcessId()));
    HANDLE h = CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

std::wstring GetLocalAppDataDir() {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &p)) && p) {
        std::wstring r(p); CoTaskMemFree(p); return r;
    }
    return GetEnvW(L"LOCALAPPDATA");
}

std::wstring GetVideosDir() {
    PWSTR p = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, KF_FLAG_DEFAULT, nullptr, &p)) && p) {
        std::wstring r(p); CoTaskMemFree(p); return r;
    }
    std::wstring up = GetEnvW(L"USERPROFILE");
    if (!up.empty()) return JoinPath(up, L"Videos");
    return GetModuleDir();
}

std::wstring SanitizeFileName(const std::wstring& s) {
    std::wstring r;
    for (wchar_t c : s) {
        if (c < 32 || wcschr(L"<>:\"/\\|?*", c)) r += L'_';
        else r += c;
    }
    r = TrimWs(r);
    while (!r.empty() && (r.back() == L'.' || r.back() == L' ')) r.pop_back();
    if (r.size() > 80) r = r.substr(0, 80);
    return r;
}

std::wstring MakeUniquePath(const std::wstring& desired) {
    if (!FileExists(desired)) return desired;
    std::wstring dir = DirNameOf(desired);
    std::wstring name = FileNameOf(desired);
    size_t dot = name.find_last_of(L'.');
    std::wstring stem = dot == std::wstring::npos ? name : name.substr(0, dot);
    std::wstring ext = dot == std::wstring::npos ? L"" : name.substr(dot);
    for (int i = 2; i < 10000; ++i) {
        std::wstring cand = JoinPath(dir, stem + L" (" + std::to_wstring(i) + L")" + ext);
        if (!FileExists(cand)) return cand;
    }
    return desired;
}

int64_t NowSteadyNs() {
    static LARGE_INTEGER freq = []() { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    // convert to ns using 128-bit to avoid overflow (c.QuadPart up to ~ 10^15 * 10^7)
    unsigned __int64 ticks = (unsigned __int64)c.QuadPart;
    unsigned __int64 sec = ticks / (unsigned __int64)freq.QuadPart;
    unsigned __int64 rem = ticks % (unsigned __int64)freq.QuadPart;
    return (int64_t)(sec * 1000000000ULL + rem * 1000000000ULL / (unsigned __int64)freq.QuadPart);
}

int64_t NowSteadyMs() { return NowSteadyNs() / 1000000LL; }

std::wstring FormatClock(uint64_t ms) {
    uint64_t totalSec = ms / 1000;
    uint64_t h = totalSec / 3600, m = (totalSec % 3600) / 60, s = totalSec % 60;
    if (h > 0) return WFormat(L"%02llu:%02llu:%02llu", (unsigned long long)h, (unsigned long long)m, (unsigned long long)s);
    return WFormat(L"%02llu:%02llu", (unsigned long long)m, (unsigned long long)s);
}

std::wstring FormatBytes(uint64_t bytes) {
    if (bytes >= 1024ULL * 1024 * 1024) return WFormat(L"%.2f GB", bytes / (1024.0 * 1024 * 1024));
    if (bytes >= 1024ULL * 1024) return WFormat(L"%.1f MB", bytes / (1024.0 * 1024));
    if (bytes >= 1024ULL) return WFormat(L"%.1f KB", bytes / 1024.0);
    return WFormat(L"%llu B", (unsigned long long)bytes);
}

std::wstring FormatFileTimeForName(const SYSTEMTIME& st) {
    return WFormat(L"%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

std::wstring TailOfFileUtf8(const std::wstring& path, size_t maxBytes) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return L"";
    LARGE_INTEGER sz{}; GetFileSizeEx(h, &sz);
    // maxBytes == 0 means the whole file (used for diagnostics); otherwise keep the last maxBytes.
    uint64_t start = (maxBytes > 0 && sz.QuadPart > (int64_t)maxBytes) ? (uint64_t)sz.QuadPart - maxBytes : 0;
    LARGE_INTEGER li{}; li.QuadPart = (LONGLONG)start;
    SetFilePointerEx(h, li, nullptr, FILE_BEGIN);
    std::string data((size_t)(sz.QuadPart - (int64_t)start), '\0');
    DWORD read = 0;
    if (!data.empty()) ReadFile(h, data.data(), (DWORD)data.size(), &read, nullptr);
    CloseHandle(h);
    data.resize(read);
    return TrimWs(Utf8ToWide(data));
}

std::wstring QuoteArg(const std::wstring& arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
    std::wstring r = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { backslashes++; }
        else if (c == L'"') { r.append(backslashes * 2 + 1, L'\\'); r += L'"'; backslashes = 0; }
        else { r.append(backslashes, L'\\'); backslashes = 0; r += c; }
    }
    r.append(backslashes * 2, L'\\');
    r += L'"';
    return r;
}

std::wstring BuildCommandLine(const std::wstring& exe, const std::vector<std::wstring>& args) {
    std::wstring cmd = QuoteArg(exe);
    for (const auto& a : args) { cmd += L' '; cmd += QuoteArg(a); }
    return cmd;
}

// Replaces a leading unquoted placeholder executable (e.g. "ffmpeg.exe") with a resolved absolute path.
std::wstring PrefixCommandWithExe(const std::wstring& cmdLine, const std::wstring& exePath) {
    const std::wstring prefix = L"ffmpeg.exe";
    if (exePath.empty()) return cmdLine;
    if (cmdLine.compare(0, prefix.size(), prefix) == 0 && (cmdLine.size() == prefix.size() || cmdLine[prefix.size()] == L' ')) {
        return QuoteArg(exePath) + cmdLine.substr(prefix.size());
    }
    return cmdLine;
}

std::wstring GetLastErrorText(DWORD err) {
    wchar_t* buf = nullptr;
    DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPWSTR)&buf, 0, nullptr);
    std::wstring s = n && buf ? TrimWs(std::wstring(buf, n)) : WFormat(L"错误码 %lu", err);
    if (buf) LocalFree(buf);
    return s;
}

std::wstring EscapeIniValue(const std::wstring& s) { return s; }
