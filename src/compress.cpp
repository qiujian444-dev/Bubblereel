#include "compress.h"
#include "ffmpeg_embed.h"
#include "child_process.h"

const CompressPresetInfo kCompressPresets[3] = {
    { L"轻度压缩", L"几乎无损，体积小幅下降", L"CRF 20 · 保持原分辨率与帧率", 20, 0 },
    { L"均衡（推荐）", L"体积明显变小，观感依然清晰", L"CRF 25 · 最长边不超过 1920", 25, 1920 },
    { L"强力压缩", L"体积最小，适合分享与存档", L"CRF 29 · 最长边不超过 1280", 29, 1280 },
};
const int kCompressPresetCount = 3;

std::wstring BuildCompressArgs(const CompressRequest& req, const std::wstring& outPath) {
    int p = std::max(0, std::min(kCompressPresetCount - 1, req.preset));
    const auto& pi = kCompressPresets[p];
    std::vector<std::wstring> a;
    auto add = [&](const std::wstring& s) { a.push_back(s); };
    add(L"-hide_banner"); add(L"-nostats"); add(L"-y"); add(L"-loglevel"); add(L"warning");
    add(L"-i"); add(req.input);
    add(L"-map"); add(L"0:v:0"); add(L"-map"); add(L"0:a:0?");
    add(L"-sn"); add(L"-dn");
    add(L"-c:v"); add(L"libx264"); add(L"-preset"); add(L"medium"); add(L"-crf"); add(std::to_wstring(pi.crf));
    add(L"-pix_fmt"); add(L"yuv420p");
    if (pi.maxLong > 0) {
        add(L"-vf"); add(WFormat(L"scale=w='if(gt(iw,ih),min(%d,iw),-2)':h='if(gt(iw,ih),-2,min(%d,ih))':flags=lanczos", pi.maxLong, pi.maxLong));
    }
    add(L"-c:a"); add(L"aac"); add(L"-b:a"); add(L"128k");
    add(L"-movflags"); add(L"+faststart");
    add(L"-progress"); add(L"pipe:1");
    add(L"-f"); add(L"mp4");
    add(outPath);
    return BuildCommandLine(L"ffmpeg.exe", a);
}

static bool ParseClockDuration(const std::wstring& s, double& sec) {
    // HH:MM:SS.xx
    int hh = 0, mm = 0; double ss = 0;
    if (swscanf_s(s.c_str(), L"%d:%d:%lf", &hh, &mm, &ss) == 3) { sec = hh * 3600.0 + mm * 60.0 + ss; return sec > 0; }
    return false;
}

Compressor::Compressor() {}
Compressor::~Compressor() { Cancel(); WaitForFinished(); }

void Compressor::SetStatus(std::function<void(CompressStatus&)> fn) {
    std::lock_guard<std::mutex> lk(mtx_);
    fn(status_);
}
CompressStatus Compressor::Snapshot() const { std::lock_guard<std::mutex> lk(mtx_); return status_; }
bool Compressor::IsActive() const { return active_.load(); }
void Compressor::Cancel() { cancel_ = true; }

bool Compressor::Start(const CompressRequest& req) {
    if (active_.load()) return false;
    if (thread_.joinable()) thread_.join();
    cancel_ = false;
    active_ = true;
    startedMs_ = NowSteadyMs();
    {
        std::lock_guard<std::mutex> lk(mtx_);
        status_ = CompressStatus{};
        status_.state = CompressState::Probing;
        status_.message = L"正在分析视频…";
        status_.input = req.input;
        status_.inBytes = GetFileSizeU64(req.input);
    }
    try { thread_ = std::thread(&Compressor::Worker, this, req); }
    catch (...) { active_ = false; SetStatus([](CompressStatus& s) { s.state = CompressState::Failed; s.message = L"无法创建压缩线程"; }); return false; }
    return true;
}

void Compressor::WaitForFinished() { if (thread_.joinable()) thread_.join(); }

void Compressor::Worker(CompressRequest req) {
    std::wstring err, ffmpegPath, outPath, logPath, probeLog;
    ChildProcess ff;
    HANDLE hOutRead = nullptr, hOutWrite = nullptr, hLog = nullptr, hNul = nullptr, hProbeLog = nullptr;
    bool ffStarted = false;
    std::wstring output;
    CompressState finalState = CompressState::Failed;

    auto cleanupHandles = [&]() {
        if (hOutWrite) { CloseHandle(hOutWrite); hOutWrite = nullptr; }
        if (hOutRead) { CloseHandle(hOutRead); hOutRead = nullptr; }
        if (hLog) { CloseHandle(hLog); hLog = nullptr; }
        if (hNul) { CloseHandle(hNul); hNul = nullptr; }
        if (hProbeLog) { CloseHandle(hProbeLog); hProbeLog = nullptr; }
    };

    do {
        uint64_t inSize = GetFileSizeU64(req.input);
        if (!FileExists(req.input) || inSize == 0) { err = L"找不到输入视频文件，或文件为空"; break; }
        if (!EnsureFFmpeg(ffmpegPath, err, [&](const std::wstring& s) { SetStatus([&](CompressStatus& st) { st.message = s; }); })) { err = L"编码引擎准备失败：" + err; break; }
        {
            std::wstring logsDir = JoinPath(JoinPath(GetLocalAppDataDir(), L"DaFeiYuRecorder"), L"logs");
            EnsureDirectory(logsDir);
            SYSTEMTIME stW{}; GetLocalTime(&stW);
            logPath = JoinPath(logsDir, WFormat(L"compress_%04d%02d%02d_%02d%02d%02d_%03d.log", stW.wYear, stW.wMonth, stW.wDay, stW.wHour, stW.wMinute, stW.wSecond, stW.wMilliseconds));
            SetStatus([&](CompressStatus& st) { st.logPath = logPath; st.inBytes = inSize; });
        }
        // ---- probe duration / resolution via ffmpeg -i ----
        {
            probeLog = logPath + L".probe";
            hProbeLog = OpenInheritableLogFile(probeLog, true);
            if (hProbeLog) {
                SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
                hNul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                std::wstring pcmd = BuildCommandLine(ffmpegPath, { L"-hide_banner", L"-nostats", L"-i", req.input });
                if (hNul != INVALID_HANDLE_VALUE && ff.Start(pcmd, hNul, hProbeLog, hProbeLog, nullptr, 0)) {
                    if (!ff.Wait(15000)) { ff.Terminate(1); ff.Wait(1000); }
                    ff.Close();
                }
                if (hNul != INVALID_HANDLE_VALUE) { CloseHandle(hNul); hNul = nullptr; }
                CloseHandle(hProbeLog); hProbeLog = nullptr;
                std::wstring probeTail = TailOfFileUtf8(probeLog, 0);
                std::string plog = WideToUtf8(TailOfFileUtf8(probeLog, 128 * 1024));
                DeleteFileW(probeLog.c_str());
                // parse Duration and first video dimension
                double dur = 0; int vw = 0, vh = 0;
                size_t dp = plog.find("Duration:");
                if (dp != std::string::npos) { std::string ds = plog.substr(dp + 9, 32); ParseClockDuration(Utf8ToWide(ds), dur); }
                size_t vp = plog.find("Video:");
                if (vp != std::string::npos) {
                    std::string rest = plog.substr(vp + 6, 200);
                    // find first occurrence of digit+x+digit
                    for (size_t i = 0; i + 2 < rest.size(); ++i) {
                        if (rest[i] >= '0' && rest[i] <= '9') {
                            size_t j = i; while (j < rest.size() && isdigit((unsigned char)rest[j])) ++j;
                            if (j < rest.size() && rest[j] == 'x') {
                                size_t k = j + 1; while (k < rest.size() && isdigit((unsigned char)rest[k])) ++k;
                                if (k > j + 1) {
                                    int cw = atoi(rest.substr(i, j - i).c_str());
                                    int ch = atoi(rest.substr(j + 1, k - j - 1).c_str());
                                    // Codec tags like avc1 / 0x31637661 look like "0x..."; only accept a real WxH pair.
                                    if (cw > 0 && ch > 0) { vw = cw; vh = ch; break; }
                                }
                            }
                        }
                    }
                }
                if (vw <= 0 || vh <= 0 || dur <= 0) {
                    // No video stream or unreadable media: let ffmpeg report details on real run.
                    if (vw <= 0 || vh <= 0) { err = L"无法识别输入文件中的视频画面，可能不是受支持的视频文件。\n" + TrimWs(probeTail); }
                }
                SetStatus([&](CompressStatus& st) { st.durationSec = dur; st.srcW = vw; st.srcH = vh; });
                if (!err.empty()) break;
            }
        }
        // ---- output path ----
        {
            output = outPath = MakeUniquePath(req.output);
            std::wstring dir = DirNameOf(output);
            if (!dir.empty()) EnsureDirectory(dir);
            SetStatus([&](CompressStatus& st) { st.output = output; st.state = CompressState::Running; st.message = L"正在压缩…"; });
        }
        // ---- start real encode ----
        {
            SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
            hNul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            hLog = OpenInheritableLogFile(logPath, true);
            if (!CreatePipe(&hOutRead, &hOutWrite, &sa, 256 * 1024)) { err = L"无法创建进度管道：" + GetLastErrorText(GetLastError()); break; }
            SetHandleInformation(hOutRead, HANDLE_FLAG_INHERIT, 0);
            if (hNul == INVALID_HANDLE_VALUE || !hLog || hLog == INVALID_HANDLE_VALUE) { err = L"无法打开压缩所需的文件句柄"; break; }
            std::wstring cmd = PrefixCommandWithExe(BuildCompressArgs(req, outPath), ffmpegPath);
            std::string cmdU = WideToUtf8(cmd) + "\n";
            DWORD wr = 0; WriteFile(hLog, cmdU.data(), (DWORD)cmdU.size(), &wr, nullptr);
            if (!ff.Start(cmd, hNul, hOutWrite, hLog, nullptr, 0)) { err = L"无法启动编码引擎：" + GetLastErrorText(GetLastError()); break; }
            ffStarted = true;
            CloseHandle(hOutWrite); hOutWrite = nullptr;
            CloseHandle(hLog); hLog = nullptr;
            CloseHandle(hNul); hNul = nullptr;
        }
        {
            double duration = Snapshot().durationSec;
            std::string buf;
            auto t0 = std::chrono::steady_clock::now();
            bool sawEnd = false;
            double lastProgress = 0;
            auto processLines = [&]() {
                size_t nl;
                while ((nl = buf.find('\n')) != std::string::npos) {
                    std::string line = buf.substr(0, nl); buf.erase(0, nl + 1);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    size_t eq = line.find('=');
                    if (eq == std::string::npos) continue;
                    std::string k = line.substr(0, eq), v = line.substr(eq + 1);
                    if (k == "out_time_us" || k == "out_time_ms") {
                        long long us = atoll(v.c_str());
                        if (us < 0) us = 0;
                        if (duration > 0) lastProgress = std::max(lastProgress, std::min(99.9, (us / 1000000.0) / duration * 100.0));
                        SetStatus([&](CompressStatus& st) { st.progress = lastProgress; st.elapsedSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); });
                    } else if (k == "speed") {
                        double sp = 0; if (swscanf_s(Utf8ToWide(v).c_str(), L"%lf", &sp) == 1) { SetStatus([&](CompressStatus& st) { st.speed = sp; }); }
                    } else if (k == "progress" && v == "end") {
                        sawEnd = true;
                    }
                }
            };
            char tmp[4096];
            bool cancelled = false;
            while (true) {
                if (cancel_.load()) { cancelled = true; break; }
                DWORD avail = 0;
                if (PeekNamedPipe(hOutRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                    DWORD rd = 0;
                    if (ReadFile(hOutRead, tmp, (DWORD)std::min<DWORD>(avail, sizeof(tmp)), &rd, nullptr) && rd > 0) { buf.append(tmp, rd); processLines(); }
                }
                if (!ff.Running()) {
                    // drain
                    while (PeekNamedPipe(hOutRead, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
                        DWORD rd = 0;
                        if (ReadFile(hOutRead, tmp, (DWORD)std::min<DWORD>(avail, sizeof(tmp)), &rd, nullptr) && rd > 0) { buf.append(tmp, rd); processLines(); }
                        else break;
                    }
                    break;
                }
                Sleep(40);
            }
            if (cancelled) {
                ff.Terminate(1); ff.Wait(3000);
                if (FileExists(outPath)) DeleteFileW(outPath.c_str());
                SetStatus([&](CompressStatus& st) { st.state = CompressState::Cancelled; st.message = L"已取消压缩"; st.progress = 0; st.outBytes = 0; });
                finalState = CompressState::Cancelled;
                break;
            }
            DWORD code = ff.ExitCode();
            if (!ff.Wait(15000)) { ff.Terminate(1); ff.Wait(2000); }
            double totalElapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            uint64_t osz = FileExists(outPath) ? GetFileSizeU64(outPath) : 0;
            if (code == 0 && osz > 0 && (sawEnd || true)) {
                double pct = 100.0;
                std::wstring msg = L"压缩完成";
                if (inSize > 0) {
                    if (osz < inSize) msg += WFormat(L" · 体积变为原来的 %.0f%%", osz * 100.0 / inSize);
                    else msg += WFormat(L" · 新体积为原来的 %.0f%%，未能进一步减小", osz * 100.0 / inSize);
                }
                if (totalElapsed > 0.05) msg += WFormat(L" · 用时 %.1f 秒", totalElapsed);
                SetStatus([&](CompressStatus& st) { st.state = CompressState::Completed; st.progress = pct; st.outBytes = osz; st.elapsedSec = totalElapsed; st.message = msg; });
                finalState = CompressState::Completed;
            } else {
                if (FileExists(outPath)) DeleteFileW(outPath.c_str());
                std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 1200));
                err = WFormat(L"压缩失败（编码器退出码 %u）", code);
                if (!tail.empty()) err += L"\n" + tail;
            }
        }
    } while (false);

    if (finalState == CompressState::Failed) {
        if (ffStarted && ff.hProcess) { if (!ff.Wait(500)) { ff.Terminate(1); ff.Wait(2000); } }
        if (!outPath.empty() && FileExists(outPath) && FileExists(logPath)) DeleteFileW(outPath.c_str());
        if (err.empty()) err = L"压缩失败";
        std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 1200));
        if (!tail.empty() && err.find(tail) == std::wstring::npos) err += L"\n" + tail;
        SetStatus([&](CompressStatus& st) { st.state = CompressState::Failed; st.message = err; st.output.clear(); });
    }
    cleanupHandles();
    ff.Close();
    active_ = false;
}
