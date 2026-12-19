#include "config.h"
#include <map>

static const FormatInfo kFormats[] = {
    { VideoFormat::MP4,  L"mp4",  L"MP4",  L"H.264 + AAC · 通用兼容", true },
    { VideoFormat::MKV,  L"mkv",  L"MKV",  L"H.264 + AAC · 开放容器", true },
    { VideoFormat::MOV,  L"mov",  L"MOV",  L"H.264 + AAC · 苹果兼容", true },
    { VideoFormat::WebM, L"webm", L"WebM", L"VP9 + Opus · 网页友好", true },
    { VideoFormat::AVI,  L"avi",  L"AVI",  L"MPEG-4 + MP3 · 老设备友好", true },
};

const FormatInfo& GetFormatInfo(VideoFormat f) {
    for (const auto& x : kFormats) if (x.format == f) return x;
    return kFormats[0];
}
int FormatCount() { return (int)(sizeof(kFormats) / sizeof(kFormats[0])); }

const wchar_t* const kRecQualityNames[4] = { L"原画", L"高清（推荐）", L"标准", L"小体积" };
const wchar_t* const kRecQualityHints[4] = {
    L"画质优先，文件最大",
    L"画质与体积均衡，推荐日常使用",
    L"更省空间，适合教程与演示",
    L"体积最小，细节略有损失",
};
const int kFpsOptions[4] = { 24, 30, 60, 15 };

static bool ParseKeyToken(const std::wstring& tok, UINT& vk) {
    std::wstring t = TrimWs(tok);
    std::wstring u = t;
    for (auto& c : u) c = (wchar_t)towupper(c);
    if (u.size() == 1) {
        wchar_t c = u[0];
        if ((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9')) { vk = (UINT)c; return true; }
    }
    if (u.size() >= 2 && u[0] == L'F') {
        int n = _wtoi(u.c_str() + 1);
        if (n >= 1 && n <= 24) { vk = VK_F1 + (n - 1); return true; }
    }
    if (u == L"SPACE") { vk = VK_SPACE; return true; }
    if (u == L"PAUSE") { vk = VK_PAUSE; return true; }
    if (u == L"PRINTSCREEN" || u == L"PRTSC") { vk = VK_SNAPSHOT; return true; }
    if (u == L"INSERT" || u == L"INS") { vk = VK_INSERT; return true; }
    if (u == L"HOME") { vk = VK_HOME; return true; }
    if (u == L"END") { vk = VK_END; return true; }
    if (u == L"PAGEUP" || u == L"PGUP") { vk = VK_PRIOR; return true; }
    if (u == L"PAGEDOWN" || u == L"PGDN") { vk = VK_NEXT; return true; }
    return false;
}

bool ParseHotkey(const std::wstring& text, HotkeySpec& out) {
    out = HotkeySpec{};
    std::wstring w = TrimWs(text);
    if (w.empty()) return false;
    // split by '+'
    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start <= w.size()) {
        size_t p = w.find(L'+', start);
        if (p == std::wstring::npos) p = w.size();
        parts.push_back(TrimWs(w.substr(start, p - start)));
        if (p == w.size()) break;
        start = p + 1;
    }
    if (parts.empty()) return false;
    UINT mods = 0, vk = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        std::wstring u;
        for (auto c : parts[i]) u += (wchar_t)towupper(c);
        bool isLast = (i + 1 == parts.size());
        if (!isLast) {
            if (u == L"CTRL" || u == L"CONTROL") mods |= MOD_CONTROL;
            else if (u == L"ALT" || u == L"MENU") mods |= MOD_ALT;
            else if (u == L"SHIFT") mods |= MOD_SHIFT;
            else if (u == L"WIN" || u == L"WINDOWS") mods |= MOD_WIN;
            else return false;
        } else {
            if (!ParseKeyToken(parts[i], vk)) return false;
        }
    }
    if (vk == 0) return false;
    out.mods = mods; out.vk = vk; out.valid = true;
    return true;
}

std::wstring FormatHotkey(UINT mods, UINT vk) {
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Ctrl+";
    if (mods & MOD_ALT) s += L"Alt+";
    if (mods & MOD_SHIFT) s += L"Shift+";
    if (mods & MOD_WIN) s += L"Win+";
    if (vk >= VK_F1 && vk <= VK_F24) { s += WFormat(L"F%u", vk - VK_F1 + 1); return s; }
    if ((vk >= L'A' && vk <= L'Z') || (vk >= L'0' && vk <= L'9')) { s += (wchar_t)vk; return s; }
    if (vk == VK_SPACE) { s += L"Space"; return s; }
    if (vk == VK_PAUSE) { s += L"Pause"; return s; }
    if (vk == VK_SNAPSHOT) { s += L"PrintScreen"; return s; }
    if (vk == VK_INSERT) { s += L"Insert"; return s; }
    if (vk == VK_HOME) { s += L"Home"; return s; }
    if (vk == VK_END) { s += L"End"; return s; }
    if (vk == VK_PRIOR) { s += L"PageUp"; return s; }
    if (vk == VK_NEXT) { s += L"PageDown"; return s; }
    s += WFormat(L"0x%02X", vk);
    return s;
}

std::wstring CanonicalHotkey(const std::wstring& text) {
    HotkeySpec h;
    if (!ParseHotkey(text, h)) return L"";
    return FormatHotkey(h.mods, h.vk);
}

void FillDefaultConfig(Config& cfg) {
    cfg = Config{};
    cfg.outDir = JoinPath(GetVideosDir(), L"大肥鱼录屏");
}

static std::wstring MakeSettingsPath() {
    std::wstring dir = GetModuleDir();
    std::wstring portable = JoinPath(dir, L"大肥鱼录屏.ini");
    if (FileExists(portable)) return portable;
    if (IsDirectoryWritable(dir)) return portable;
    std::wstring app = JoinPath(GetLocalAppDataDir(), L"DaFeiYuRecorder");
    EnsureDirectory(app);
    return JoinPath(app, L"settings.ini");
}

static void EnsureUnicodeIni(const std::wstring& path) {
    if (FileExists(path)) return;
    std::wstring dir = DirNameOf(path);
    if (!dir.empty()) EnsureDirectory(dir);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        const unsigned char bom[2] = { 0xFF, 0xFE };
        DWORD wr = 0; WriteFile(h, bom, 2, &wr, nullptr); CloseHandle(h);
    }
}

std::wstring GetSettingsFilePath(bool createIfPossible) {
    std::wstring p = MakeSettingsPath();
    if (createIfPossible) EnsureUnicodeIni(p);
    return p;
}

static std::wstring ReadIniStr(const std::wstring& path, const wchar_t* sec, const wchar_t* key, const std::wstring& def) {
    wchar_t buf[2048];
    DWORD n = GetPrivateProfileStringW(sec, key, L"", buf, 2048, path.c_str());
    if (n == 0) return def;
    return std::wstring(buf, n);
}

static int ReadIniInt(const std::wstring& path, const wchar_t* sec, const wchar_t* key, int def) {
    return (int)GetPrivateProfileIntW(sec, key, def, path.c_str());
}

Config LoadConfig() {
    Config cfg; FillDefaultConfig(cfg);
    std::wstring path = GetSettingsFilePath(false);
    if (!FileExists(path)) return cfg;
    cfg.mode = ReadIniInt(path, L"General", L"Mode", cfg.mode);
    if (cfg.mode < 0 || cfg.mode > 2) cfg.mode = 0;
    cfg.format = ReadIniInt(path, L"General", L"Format", cfg.format);
    if (cfg.format < 0 || cfg.format >= FormatCount()) cfg.format = 0;
    cfg.quality = ReadIniInt(path, L"General", L"Quality", cfg.quality);
    if (cfg.quality < 0 || cfg.quality > 3) cfg.quality = 1;
    cfg.fps = ReadIniInt(path, L"General", L"Fps", cfg.fps);
    if (cfg.fps <= 0 || cfg.fps > 120) cfg.fps = 30;
    cfg.durationSec = ReadIniInt(path, L"General", L"DurationSec", cfg.durationSec);
    if (cfg.durationSec < 0 || cfg.durationSec > 86400 * 12) cfg.durationSec = 0;
    cfg.sysAudio = ReadIniInt(path, L"Audio", L"System", cfg.sysAudio ? 1 : 0) != 0;
    cfg.mic = ReadIniInt(path, L"Audio", L"Microphone", cfg.mic ? 1 : 0) != 0;
    std::wstring od = ReadIniStr(path, L"Output", L"Dir", L"");
    if (!od.empty()) cfg.outDir = od;
    cfg.region.valid = ReadIniInt(path, L"Region", L"Valid", 0) != 0;
    cfg.region.x = ReadIniInt(path, L"Region", L"X", 0);
    cfg.region.y = ReadIniInt(path, L"Region", L"Y", 0);
    cfg.region.w = ReadIniInt(path, L"Region", L"W", 0);
    cfg.region.h = ReadIniInt(path, L"Region", L"H", 0);
    if (cfg.region.w <= 0 || cfg.region.h <= 0) cfg.region.valid = false;
    std::wstring tk = ReadIniStr(path, L"Hotkeys", L"Toggle", L"");
    if (!tk.empty()) { std::wstring c = CanonicalHotkey(tk); if (!c.empty()) cfg.toggleKey = c; }
    std::wstring pk = ReadIniStr(path, L"Hotkeys", L"Pause", L"");
    if (!pk.empty()) { std::wstring c = CanonicalHotkey(pk); if (!c.empty()) cfg.pauseKey = c; }
    return cfg;
}

bool SaveConfig(const Config& cfg) {
    std::wstring path = GetSettingsFilePath(true);
    if (path.empty()) return false;
    EnsureUnicodeIni(path);
    auto ws = [&](const wchar_t* sec, const wchar_t* key, const std::wstring& val) {
        WritePrivateProfileStringW(sec, key, val.c_str(), path.c_str());
    };
    ws(L"General", L"Mode", std::to_wstring(cfg.mode));
    ws(L"General", L"Format", std::to_wstring(cfg.format));
    ws(L"General", L"Quality", std::to_wstring(cfg.quality));
    ws(L"General", L"Fps", std::to_wstring(cfg.fps));
    ws(L"General", L"DurationSec", std::to_wstring(cfg.durationSec));
    ws(L"Audio", L"System", cfg.sysAudio ? L"1" : L"0");
    ws(L"Audio", L"Microphone", cfg.mic ? L"1" : L"0");
    ws(L"Output", L"Dir", cfg.outDir);
    ws(L"Region", L"Valid", cfg.region.valid ? L"1" : L"0");
    ws(L"Region", L"X", std::to_wstring(cfg.region.x));
    ws(L"Region", L"Y", std::to_wstring(cfg.region.y));
    ws(L"Region", L"W", std::to_wstring(cfg.region.w));
    ws(L"Region", L"H", std::to_wstring(cfg.region.h));
    ws(L"Hotkeys", L"Toggle", cfg.toggleKey);
    ws(L"Hotkeys", L"Pause", cfg.pauseKey);
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, path.c_str());
    return true;
}
