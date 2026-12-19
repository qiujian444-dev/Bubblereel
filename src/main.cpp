#include "common.h"
#include "config.h"
#include "session.h"
#include "compress.h"
#include "capture.h"
#include "ffmpeg_embed.h"
#include "ui.h"
#include <cstdlib>
#include <cstdio>

static HANDLE g_out = nullptr;
static void OutInit() {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!h || h == INVALID_HANDLE_VALUE) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            h = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        }
    }
    g_out = h;
}
static void Out(const std::wstring& line) {
    if (!g_out) return;
    std::string u = WideToUtf8(line) + "\r\n";
    DWORD wr = 0; WriteFile(g_out, u.data(), (DWORD)u.size(), &wr, nullptr);
}

static const wchar_t* StateName(RecState s) {
    switch (s) {
    case RecState::Idle: return L"Idle"; case RecState::Preparing: return L"Preparing"; case RecState::Recording: return L"Recording";
    case RecState::Paused: return L"Paused"; case RecState::Finalizing: return L"Finalizing"; case RecState::Completed: return L"Completed";
    case RecState::Failed: return L"Failed"; case RecState::Cancelled: return L"Cancelled";
    }
    return L"?";
}
static const wchar_t* ReasonName(RecStopReason r) {
    switch (r) {
    case RecStopReason::None: return L"None"; case RecStopReason::UserStopped: return L"UserStopped"; case RecStopReason::DurationReached: return L"DurationReached";
    case RecStopReason::SourceEnded: return L"SourceEnded"; case RecStopReason::Error: return L"Error"; case RecStopReason::Cancelled: return L"Cancelled";
    }
    return L"?";
}
static const wchar_t* CStateName(CompressState s) {
    switch (s) {
    case CompressState::Idle: return L"Idle"; case CompressState::Probing: return L"Probing"; case CompressState::Running: return L"Running";
    case CompressState::Finalizing: return L"Finalizing"; case CompressState::Completed: return L"Completed"; case CompressState::Failed: return L"Failed"; case CompressState::Cancelled: return L"Cancelled";
    }
    return L"?";
}
static std::wstring OneLine(const std::wstring& s) { std::wstring r = s; for (auto& c : r) if (c == L'\n' || c == L'\r') c = L' '; return r; }

static void PrintUsage() {
    Out(L"大肥鱼录屏 — 简单、高效、小巧的 Windows 屏幕录像工具");
    Out(L"用法:");
    Out(L"  大肥鱼录屏.exe                                启动图形界面");
    Out(L"  大肥鱼录屏.exe --cli [选项]                   无界面命令行录制（自动化/脚本）");
    Out(L"      --mode window|region|fullscreen           录制类型（默认 window）");
    Out(L"      --hwnd <十进制或0x十六进制>               指定窗口句柄（window 模式）");
    Out(L"      --title <标题关键字>                      按标题查找窗口（window 模式）");
    Out(L"      --region x,y,w,h                          指定录制区域（region 模式，物理像素）");
    Out(L"      --duration <秒>                           录制时长，0 表示不限（默认 0）");
    Out(L"      --format mp4|mkv|mov|webm|avi             视频格式（默认 mp4）");
    Out(L"      --fps <1-120>                             帧率（默认 30）");
    Out(L"      --quality 0..3                            0原画 1高清 2标准 3小体积（默认 1）");
    Out(L"      --sysaudio 0|1                            录制系统声音（默认 1）");
    Out(L"      --mic 0|1                                 录制麦克风（默认 0）");
    Out(L"      --out <文件路径>                          输出文件路径");
    Out(L"  大肥鱼录屏.exe --cli-compress <输入> [输出] [--preset 0|1|2] [--no-audio]");
    Out(L"      preset: 0轻度 1均衡(默认) 2强力；输出默认与输入同目录 *_压缩.mp4");
    Out(L"  大肥鱼录屏.exe --cli-list-windows            列出可录制的窗口");
    Out(L"  大肥鱼录屏.exe --cli-version                 显示内置引擎版本");
}

static int CliListWindows() {
    auto ws = EnumerateWindows(GetCurrentProcessId());
    for (auto& w : ws) {
        Out(WFormat(L"HWND=%llu PID=%u MIN=%d TITLE=%s", (unsigned long long)(uintptr_t)w.hwnd, w.pid, w.minimized ? 1 : 0, w.title.c_str()));
    }
    Out(WFormat(L"COUNT=%d", (int)ws.size()));
    return 0;
}

static bool ParseOnOff(const wchar_t* v, bool& out) {
    std::wstring s = ToLowerAscii(TrimWs(v));
    if (s == L"1" || s == L"on" || s == L"true" || s == L"yes") { out = true; return true; }
    if (s == L"0" || s == L"off" || s == L"false" || s == L"no") { out = false; return true; }
    return false;
}

static int CliRecord(int argc, wchar_t** argv) {
    RecordRequest req;
    req.outPath = JoinPath(GetVideosDir(), L"大肥鱼录屏");
    bool sysSet = false, micSet = false;
    bool hasHwnd = false, hasTitle = false;
    HWND hwnd = nullptr; std::wstring titleQuery;
    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        auto next = [&](std::wstring& dst) -> bool { if (i + 1 >= argc) { Out(L"参数缺少值: " + a); return false; } dst = argv[++i]; return true; };
        std::wstring v;
        if (a == L"--mode") {
            if (!next(v)) return 2;
            v = ToLowerAscii(v);
            if (v == L"window") req.mode = (int)RecMode::Window;
            else if (v == L"region") req.mode = (int)RecMode::Region;
            else if (v == L"fullscreen") req.mode = (int)RecMode::Fullscreen;
            else { Out(L"未知录制类型: " + v); return 2; }
        } else if (a == L"--hwnd") { if (!next(v)) return 2; if (!ParseHwndText(v, hwnd)) { Out(L"无效或已关闭的窗口句柄: " + v); return 2; } hasHwnd = true; }
        else if (a == L"--title") { if (!next(v)) return 2; titleQuery = v; hasTitle = true; }
        else if (a == L"--region") {
            if (!next(v)) return 2;
            RECT rc{};
            if (swscanf_s(v.c_str(), L"%ld,%ld,%ld,%ld", &rc.left, &rc.top, &rc.right, &rc.bottom) != 4) { Out(L"区域格式应为 x,y,w,h"); return 2; }
            rc.right = rc.left + rc.right; rc.bottom = rc.top + rc.bottom;
            if (rc.right - rc.left < 2 || rc.bottom - rc.top < 2) { Out(L"区域宽高至少为 2"); return 2; }
            req.region = rc;
        } else if (a == L"--duration") { if (!next(v)) return 2; req.durationSec = _wtoi(v.c_str()); if (req.durationSec < 0 || req.durationSec > 86400 * 12) { Out(L"录制时长超出范围"); return 2; } }
        else if (a == L"--format") {
            if (!next(v)) return 2;
            v = ToLowerAscii(v);
            int found = -1;
            for (int f = 0; f < FormatCount(); ++f) if (v == GetFormatInfo((VideoFormat)f).id) found = f;
            if (found < 0) { Out(L"不支持的格式: " + v); return 2; }
            req.format = found;
        } else if (a == L"--fps") { if (!next(v)) return 2; req.fps = _wtoi(v.c_str()); if (req.fps < 1 || req.fps > 120) { Out(L"帧率范围 1-120"); return 2; } }
        else if (a == L"--quality") {
            if (!next(v)) return 2;
            std::wstring lv = ToLowerAscii(v);
            if (lv == L"original" || lv == L"原画") req.quality = 0;
            else if (lv == L"high" || lv == L"高清") req.quality = 1;
            else if (lv == L"standard" || lv == L"标准") req.quality = 2;
            else if (lv == L"small" || lv == L"小体积") req.quality = 3;
            else { req.quality = _wtoi(v.c_str()); if (req.quality < 0 || req.quality > 3) { Out(L"画质取值 0-3"); return 2; } }
        } else if (a == L"--sysaudio") { if (!next(v)) return 2; if (!ParseOnOff(v.c_str(), req.sysAudio)) { Out(L"--sysaudio 取值 0|1"); return 2; } sysSet = true; }
        else if (a == L"--mic") { if (!next(v)) return 2; if (!ParseOnOff(v.c_str(), req.mic)) { Out(L"--mic 取值 0|1"); return 2; } micSet = true; }
        else if (a == L"--no-sysaudio") { req.sysAudio = false; sysSet = true; }
        else if (a == L"--out") { if (!next(v)) return 2; req.outPath = v; }
        else { Out(L"未知参数: " + a); return 2; }
    }
    (void)sysSet; (void)micSet;
    if (req.mode == (int)RecMode::Window) {
        if (hasHwnd) req.hwnd = hwnd;
        else if (hasTitle) {
            bool amb = false; std::wstring mt;
            req.hwnd = FindWindowByTitle(titleQuery, &mt, &amb);
            if (!req.hwnd) { Out(L"找不到标题包含该关键字的窗口: " + titleQuery); return 2; }
            if (amb) Out(L"提示: 有多个窗口匹配，已选择最靠前的一个: " + mt);
        } else { Out(L"window 模式需要 --hwnd 或 --title；可用 --cli-list-windows 查看窗口列表"); return 2; }
    }
    if (req.mode == (int)RecMode::Region && (req.region.right - req.region.left < 2 || req.region.bottom - req.region.top < 2)) { Out(L"region 模式需要 --region x,y,w,h"); return 2; }
    if (req.outPath.empty()) { Out(L"--out 不能为空"); return 2; }
    std::wstring outLower = ToLowerAscii(req.outPath);
    std::wstring ext = L"." + std::wstring(GetFormatInfo((VideoFormat)req.format).id);
    if (!EndsWithI(req.outPath, ext)) {
        // treat as directory (or path without matching extension): append default file name
        if (FileExists(req.outPath) && DirNameOf(req.outPath) != req.outPath) req.outPath += ext; // existing file basename
        else {
            SYSTEMTIME st{}; GetLocalTime(&st);
            std::wstring name = WFormat(L"录屏_%04d%02d%02d_%02d%02d%02d_%u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, GetCurrentProcessId()) + ext;
            req.outPath = JoinPath(req.outPath, name);
        }
    }
    // ensure parent directory exists before starting
    { std::wstring d = DirNameOf(req.outPath); if (!d.empty()) EnsureDirectory(d); }

    TimeBeginPeriodGuard timerGuard;
    Recorder rec;
    if (!rec.Start(req)) { Out(L"RESULT state=Failed message=无法启动录制"); return 1; }
    Out(WFormat(L"STARTED mode=%d fps=%d duration=%d format=%s", req.mode, req.fps, req.durationSec, GetFormatInfo((VideoFormat)req.format).id));
    RecState lastState = RecState::Idle;
    double lastElapsed = -1; std::wstring lastMsg;
    while (true) {
        RecordStatus st = rec.Snapshot();
        bool active = rec.IsActive();
        if (st.state != lastState) {
            Out(WFormat(L"STATE %s %s", StateName(st.state), OneLine(st.message).c_str()));
            lastState = st.state;
        } else if (st.state == RecState::Recording && st.elapsedSec - lastElapsed >= 1.0) {
            lastElapsed = st.elapsedSec;
            Out(WFormat(L"PROGRESS %.2fs frames=%llu size=%llu", st.elapsedSec, (unsigned long long)st.frames, (unsigned long long)st.fileBytes));
        } else if (st.state == RecState::Paused && st.elapsedSec != lastElapsed) {
            lastElapsed = st.elapsedSec;
            Out(WFormat(L"PROGRESS paused %.2fs frames=%llu", st.elapsedSec, (unsigned long long)st.frames));
        }
        if (!active && st.state != RecState::Preparing && st.state != RecState::Recording && st.state != RecState::Paused && st.state != RecState::Finalizing) {
            rec.WaitForFinished();
            st = rec.Snapshot();
            Out(WFormat(L"RESULT state=%s reason=%s width=%d height=%d frames=%llu elapsed=%.3f bytes=%llu out=%s message=%s",
                StateName(st.state), ReasonName(st.reason), st.width, st.height, (unsigned long long)st.frames, st.elapsedSec, (unsigned long long)st.fileBytes, st.outPath.c_str(), OneLine(st.message).c_str()));
            if (!st.logPath.empty() && !FileExists(st.logPath)) Out(L"LOGLESS");
            if (st.state == RecState::Completed) return 0;
            if (st.state == RecState::Cancelled) return 130;
            return 1;
        }
        Sleep(50);
    }
}

static std::wstring DefaultCompressOutput(const std::wstring& input) {
    std::wstring dir = DirNameOf(input);
    std::wstring stem = StemOf(input);
    return JoinPath(dir, stem + L"_压缩.mp4");
}

static int CliCompress(int argc, wchar_t** argv) {
    CompressRequest req;
    std::vector<std::wstring> pos;
    for (int i = 2; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--preset") {
            if (i + 1 >= argc) { Out(L"--preset 缺少值"); return 2; }
            std::wstring v = argv[++i];
            std::wstring lv = ToLowerAscii(v);
            if (lv == L"light") req.preset = 0; else if (lv == L"balanced") req.preset = 1; else if (lv == L"strong") req.preset = 2;
            else { req.preset = _wtoi(v.c_str()); if (req.preset < 0 || req.preset > 2) { Out(L"--preset 取值 0|1|2"); return 2; } }
        } else if (a == L"--out") {
            if (i + 1 >= argc) { Out(L"--out 缺少值"); return 2; }
            pos.push_back(L"__OUT__" + std::wstring(argv[++i]));
        } else if (a == L"--no-audio") {
            // accepted for compatibility; compression always preserves audio when present
        } else if (a.rfind(L"--", 0) == 0) { Out(L"未知参数: " + a); return 2; }
        else pos.push_back(a);
    }
    std::wstring outOverride;
    std::vector<std::wstring> plain;
    for (auto& p : pos) { if (p.rfind(L"__OUT__", 0) == 0) outOverride = p.substr(7); else plain.push_back(p); }
    if (plain.empty()) { Out(L"缺少输入视频路径"); return 2; }
    req.input = plain[0];
    if (!outOverride.empty()) req.output = outOverride;
    else if (plain.size() >= 2) req.output = plain[1];
    else req.output = DefaultCompressOutput(req.input);
    if (!EndsWithI(req.output, L".mp4")) {
        // If output is an existing directory or ends with slash, put a default file inside
        if (EndsWithI(req.output, L"\\") || EndsWithI(req.output, L"/") || (GetFileAttributesW(req.output.c_str()) != INVALID_FILE_ATTRIBUTES && (GetFileAttributesW(req.output.c_str()) & FILE_ATTRIBUTE_DIRECTORY))) {
            req.output = JoinPath(req.output, StemOf(req.input) + L"_压缩.mp4");
        } else req.output += L".mp4";
    }
    Compressor comp;
    if (!comp.Start(req)) { Out(L"RESULT state=Failed message=无法启动压缩"); return 1; }
    CompressState last = CompressState::Idle; double lastPct = -1; auto lastPrint = std::chrono::steady_clock::now();
    while (true) {
        CompressStatus st = comp.Snapshot();
        bool active = comp.IsActive();
        if (st.state != last) { Out(WFormat(L"STATE %s %s", CStateName(st.state), OneLine(st.message).c_str())); last = st.state; }
        else if (st.state == CompressState::Running) {
            auto now = std::chrono::steady_clock::now();
            if (st.progress - lastPct >= 5.0 || std::chrono::duration<double>(now - lastPrint).count() >= 1.0) {
                lastPct = st.progress; lastPrint = now;
                Out(WFormat(L"PROGRESS %.1f%% speed=%.2fx elapsed=%.1fs", st.progress, st.speed, st.elapsedSec));
            }
        }
        if (!active && st.state != CompressState::Probing && st.state != CompressState::Running && st.state != CompressState::Finalizing) {
            comp.WaitForFinished(); st = comp.Snapshot();
            Out(WFormat(L"RESULT state=%s progress=%.1f inputBytes=%llu outputBytes=%llu elapsed=%.3f output=%s message=%s",
                CStateName(st.state), st.progress, (unsigned long long)st.inBytes, (unsigned long long)st.outBytes, st.elapsedSec, st.output.c_str(), OneLine(st.message).c_str()));
            if (st.state == CompressState::Completed) return 0;
            if (st.state == CompressState::Cancelled) return 130;
            return 1;
        }
        Sleep(50);
    }
}

int RunCliMain(int argc, wchar_t** argv) {
    OutInit();
    std::wstring cmd = argv[1];
    if (cmd == L"--cli") return CliRecord(argc, argv);
    if (cmd == L"--cli-compress") return CliCompress(argc, argv);
    if (cmd == L"--cli-list-windows") return CliListWindows();
    if (cmd == L"--cli-version") { Out(L"大肥鱼录屏 1.0.1 · FFmpeg " + EmbeddedFFmpegVersion()); return 0; }
    if (cmd == L"--help" || cmd == L"-h" || cmd == L"/?") { PrintUsage(); return 0; }
    Out(L"未知命令: " + cmd); PrintUsage(); return 2;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    int code = 0;
    std::wstring first = argc > 1 ? argv[1] : L"";
    if (first == L"--cli" || first == L"--cli-compress" || first == L"--cli-list-windows" || first == L"--cli-version" || first == L"--help" || first == L"-h" || first == L"/?") {
        code = RunCliMain(argc, argv);
        LocalFree(argv);
        return code;
    }
    if (first == L"--ui-selftest" && argc > 2) {
        std::wstring dir = argv[2];
        LocalFree(argv);
        return RunGuiSelfTest(hInstance, dir);
    }
    LocalFree(argv);
    return RunGuiApp(hInstance, nCmdShow);
}
