#include "session.h"
#include "capture.h"
#include "audio.h"
#include "ffmpeg_embed.h"
#include "child_process.h"
#include <winrt/base.h>

static std::wstring FmtPipe(const std::wstring& s) { return s; }

std::wstring RecordRequestToCommandArgs(const RecordRequest& req, int w, int h, const std::wstring& audioPipeName, const std::wstring& outPath) {
    std::vector<std::wstring> a;
    auto add = [&](const std::wstring& s) { a.push_back(s); };
    bool audio = req.sysAudio || req.mic;
    int fps = req.fps > 0 ? req.fps : 30;
    VideoFormat fmt = (VideoFormat)req.format;
    int q = std::max(0, std::min(3, req.quality));
    add(L"-hide_banner"); add(L"-y"); add(L"-loglevel"); add(L"warning"); add(L"-nostats");
    add(L"-f"); add(L"rawvideo"); add(L"-pixel_format"); add(L"bgra");
    add(L"-video_size"); add(WFormat(L"%dx%d", w, h));
    add(L"-framerate"); add(std::to_wstring(fps));
    add(L"-i"); add(L"pipe:0");
    if (audio) {
        add(L"-f"); add(L"s16le"); add(L"-ar"); add(L"48000"); add(L"-ac"); add(L"2");
        add(L"-i"); add(FmtPipe(audioPipeName));
    }
    add(L"-map"); add(L"0:v:0");
    if (audio) { add(L"-map"); add(L"1:a:0"); }
    if ((w & 1) || (h & 1)) {
        int ew = (w + 1) & ~1, eh = (h + 1) & ~1;
        add(L"-vf"); add(WFormat(L"pad=%d:%d:0:0:black", ew, eh));
    }
    if (fmt == VideoFormat::WebM) {
        static const int crf[] = { 18, 30, 38, 46 };
        add(L"-c:v"); add(L"libvpx-vp9"); add(L"-deadline"); add(L"realtime"); add(L"-cpu-used"); add(L"8");
        add(L"-row-mt"); add(L"1"); add(L"-b:v"); add(L"0"); add(L"-crf"); add(std::to_wstring(crf[q]));
        add(L"-pix_fmt"); add(L"yuv420p"); add(L"-g"); add(std::to_wstring(fps * 2));
        if (audio) { add(L"-c:a"); add(L"libopus"); add(L"-b:a"); add(L"128k"); }
        add(L"-f"); add(L"webm");
    } else if (fmt == VideoFormat::AVI) {
        static const int qv[] = { 2, 4, 6, 9 };
        add(L"-c:v"); add(L"mpeg4"); add(L"-q:v"); add(std::to_wstring(qv[q]));
        add(L"-pix_fmt"); add(L"yuv420p"); add(L"-g"); add(std::to_wstring(fps * 2));
        if (audio) { add(L"-c:a"); add(L"libmp3lame"); add(L"-b:a"); add(L"192k"); }
        add(L"-f"); add(L"avi");
    } else {
        static const int crf[] = { 17, 22, 27, 32 };
        add(L"-c:v"); add(L"libx264"); add(L"-preset"); add(L"veryfast"); add(L"-crf"); add(std::to_wstring(crf[q]));
        add(L"-pix_fmt"); add(L"yuv420p"); add(L"-g"); add(std::to_wstring(fps * 2));
        if (audio) { add(L"-c:a"); add(L"aac"); add(L"-b:a"); add(L"160k"); }
        if (fmt == VideoFormat::MKV) { add(L"-f"); add(L"matroska"); }
        else { add(L"-movflags"); add(L"+faststart"); add(L"-f"); add(fmt == VideoFormat::MOV ? L"mov" : L"mp4"); }
    }
    add(outPath);
    return BuildCommandLine(L"ffmpeg.exe", a);
}

struct ActiveClock {
    std::chrono::steady_clock::time_point seg{};
    double accum = 0.0;
    bool running = false;
    void Start() { seg = std::chrono::steady_clock::now(); accum = 0.0; running = true; }
    void Pause() { if (running) { accum += std::chrono::duration<double>(std::chrono::steady_clock::now() - seg).count(); running = false; } }
    void Resume() { if (!running) { seg = std::chrono::steady_clock::now(); running = true; } }
    double Elapsed() const {
        double e = accum;
        if (running) e += std::chrono::duration<double>(std::chrono::steady_clock::now() - seg).count();
        return e;
    }
};

Recorder::Recorder() {}
Recorder::~Recorder() { RequestStop(); WaitForFinished(); }

void Recorder::SetStatus(std::function<void(RecordStatus&)> fn) {
    std::lock_guard<std::mutex> lk(mtx_);
    fn(status_);
}

RecordStatus Recorder::Snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return status_;
}

bool Recorder::IsActive() const { return active_.load(); }
uint64_t Recorder::LastElapsedMs() const { return startedAtMs_ > 0 ? (uint64_t)std::max<int64_t>(0, NowSteadyMs() - startedAtMs_) : 0; }

bool Recorder::Start(const RecordRequest& req) {
    if (active_.load()) return false;
    if (thread_.joinable()) thread_.join();
    stopReq_ = false;
    pauseReq_ = false;
    active_ = true;
    startedAtMs_ = NowSteadyMs();
    {
        std::lock_guard<std::mutex> lk(mtx_);
        status_ = RecordStatus{};
        status_.state = RecState::Preparing;
        status_.message = L"正在准备…";
        status_.fps = req.fps;
        status_.totalSec = (double)req.durationSec;
        status_.audioEnabled = req.sysAudio || req.mic;
    }
    try {
        thread_ = std::thread(&Recorder::Worker, this, req);
    } catch (...) {
        active_ = false;
        SetStatus([](RecordStatus& s) { s.state = RecState::Failed; s.reason = RecStopReason::Error; s.message = L"无法创建录制线程"; });
        return false;
    }
    return true;
}

void Recorder::RequestStop() { stopReq_ = true; }

void Recorder::SetPaused(bool paused) {
    if (!active_.load()) return;
    RecState st = Snapshot().state;
    if (st != RecState::Recording && st != RecState::Paused) return;
    pauseReq_ = paused;
}

void Recorder::TogglePause() {
    RecState st = Snapshot().state;
    if (st == RecState::Recording) pauseReq_ = true;
    else if (st == RecState::Paused) pauseReq_ = false;
}

void Recorder::WaitForFinished() {
    if (thread_.joinable()) thread_.join();
}

static void JoinAudioThread(std::thread& t, std::atomic<bool>& audioStop, std::atomic<bool>& audioPaused, HANDLE hPipe) {
    audioPaused = false;
    audioStop = true;
    if (t.joinable()) {
        DWORD w = WaitForSingleObject((HANDLE)t.native_handle(), 1500);
        if (w != WAIT_OBJECT_0 && hPipe) { try { CancelIoEx(hPipe, nullptr); } catch (...) {} }
        t.join();
    }
}

void Recorder::Worker(RecordRequest req) {
    bool apartmentInit = false;
    try { winrt::init_apartment(winrt::apartment_type::multi_threaded); apartmentInit = true; } catch (...) {}

    std::unique_ptr<CaptureSource> source;
    AudioMixer mixer;
    ChildProcess ff;
    HANDLE hVideoRead = nullptr, hVideoWrite = nullptr, hLog = nullptr, hPipe = nullptr;
    std::thread audioThread;
    std::atomic<bool> audioStop{ false }, audioPaused{ false }, audioActive{ false };
    std::atomic<uint64_t> diagChunks{ 0 }, diagFlowWaitUs{ 0 }, diagIoUs{ 0 };
    std::atomic<int64_t> diagActiveAt{ 0 };
    std::atomic<uint64_t> audioFrameLimit{ 0 };
    bool mixerStarted = false;
    bool sourceStarted = false;
    std::wstring err, info, logPath, outPath, ffmpegPath;
    uint64_t framesWritten = 0;
    int w = 0, h = 0;
    RecStopReason reason = RecStopReason::None;
    bool graceful = false;
    bool cancelled = false;
    std::wstring audioPipeName;

    auto closeAll = [&]() {
        // Called once at the end before ff.Close()
        if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
        if (hVideoRead) { CloseHandle(hVideoRead); hVideoRead = nullptr; }
        if (hLog) { CloseHandle(hLog); hLog = nullptr; }
        if (mixerStarted) { mixer.Stop(); mixerStarted = false; }
        if (source) { source->Stop(); source.reset(); }
    };

    try {
        // 1. ensure encoder engine
        bool ok = EnsureFFmpeg(ffmpegPath, err, [&](const std::wstring& s) { SetStatus([&](RecordStatus& st) { st.message = s; }); });
        if (!ok) { err = L"编码引擎准备失败：" + err; goto failed; }

        // 2. capture source
        SetStatus([](RecordStatus& st) { st.message = L"正在初始化画面捕获…"; });
        if (req.mode == (int)RecMode::Window) {
            if (!req.hwnd || !IsWindow(req.hwnd)) { err = L"目标窗口不存在或已关闭，请重新选择窗口"; goto failed; }
            if (IsIconic(req.hwnd)) { err = L"目标窗口已最小化，无法捕获。请先恢复窗口（可以被其他窗口遮挡）。"; goto failed; }
            source.reset(new WgcCapture(req.hwnd));
        } else {
            // Fullscreen / region: use Windows.Graphics.Capture on the monitor for a GPU-composited,
            // low-latency frame (GDI BitBlt at 1080p costs 30-100 ms per frame on some machines).
            // Regions outside a single monitor or systems where WGC fails fall back to GDI.
            RECT rc{};
            HMONITOR hm = nullptr;
            if (req.mode == (int)RecMode::Region) {
                RECT vrc{ GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN), GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN) };
                RECT inter{};
                if (!IntersectRect(&inter, &req.region, &vrc) || (inter.right - inter.left) < 2 || (inter.bottom - inter.top) < 2) { err = L"所选录制区域不在屏幕范围内，请重新框选"; goto failed; }
                rc = inter;
                MONITORINFO mi{ sizeof(mi) };
                HMONITOR candidate = MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);
                if (candidate && GetMonitorInfoW(candidate, &mi) && rc.left >= mi.rcMonitor.left && rc.top >= mi.rcMonitor.top && rc.right <= mi.rcMonitor.right && rc.bottom <= mi.rcMonitor.bottom) hm = candidate;
            } else {
                POINT origin{ 0, 0 };
                hm = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
                rc = RECT{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
            }
            bool started = false;
            if (hm) {
                std::wstring wgcErr;
                try {
                    source.reset(new WgcCapture(hm, rc));
                    started = source->Start(wgcErr);
                } catch (...) { started = false; }
                if (!started) { err.clear(); source.reset(); }
            }
            if (!started) {
                source.reset(new GdiCapture(rc));
                started = source->Start(err);
            }
            if (!started) { err = L"画面捕获初始化失败：" + err; goto failed; }
        }
        if (source && req.mode == (int)RecMode::Window && !source->Start(err)) { err = L"画面捕获初始化失败：" + err; goto failed; }
        sourceStarted = true;
        w = source->Width(); h = source->Height();
        SetStatus([&](RecordStatus& st) { st.width = w; st.height = h; });

        // 3. output + log paths
        if (req.outPath.empty()) { err = L"未指定输出文件路径"; goto failed; }
        {
            std::wstring dir = DirNameOf(req.outPath);
            if (!dir.empty()) EnsureDirectory(dir);
            outPath = MakeUniquePath(req.outPath);
        }
        {
            std::wstring logsDir = JoinPath(JoinPath(GetLocalAppDataDir(), L"DaFeiYuRecorder"), L"logs");
            EnsureDirectory(logsDir);
            SYSTEMTIME stW{}; GetLocalTime(&stW);
            logPath = JoinPath(logsDir, WFormat(L"record_%04d%02d%02d_%02d%02d%02d_%03d.log", stW.wYear, stW.wMonth, stW.wDay, stW.wHour, stW.wMinute, stW.wSecond, stW.wMilliseconds));
            hLog = OpenInheritableLogFile(logPath, true);
            if (hLog == INVALID_HANDLE_VALUE) { hLog = nullptr; err = L"无法创建录制日志文件：" + GetLastErrorText(GetLastError()); goto failed; }
            SetStatus([&](RecordStatus& st) { st.outPath = outPath; st.logPath = logPath; });
        }

        // 4. audio
        if (req.sysAudio || req.mic) {
            SetStatus([](RecordStatus& st) { st.message = L"正在初始化音频设备…"; });
            if (!mixer.Start(req.sysAudio, req.mic, err)) { err = L"音频初始化失败：" + err; goto failed; }
            mixerStarted = true;
        }

        // 5. pipes
        {
            SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
            if (!CreatePipe(&hVideoRead, &hVideoWrite, &sa, 16 * 1024 * 1024)) { err = L"无法创建视频管道：" + GetLastErrorText(GetLastError()); goto failed; }
            if (!SetHandleInformation(hVideoWrite, HANDLE_FLAG_INHERIT, 0)) { err = L"无法设置管道继承属性"; goto failed; }
            if (!SetHandleInformation(hVideoRead, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) { /* already inheritable */ }
        }
        if (req.sysAudio || req.mic) {
            audioPipeName = WFormat(L"\\\\.\\pipe\\DaFeiYuRec_Audio_%u_%llu", (unsigned)GetCurrentProcessId(), (unsigned long long)GetTickCount64());
            hPipe = CreateNamedPipeW(audioPipeName.c_str(), PIPE_ACCESS_OUTBOUND | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 1 << 20, 1 << 20, 0, nullptr);
            if (hPipe == INVALID_HANDLE_VALUE) { hPipe = nullptr; err = L"无法创建音频管道：" + GetLastErrorText(GetLastError()); goto failed; }
        }

        // 6. start encoder
        SetStatus([](RecordStatus& st) { st.message = L"正在启动编码引擎…"; });
        {
            std::vector<wchar_t> logBuf(64 * 1024, 0);
            DWORD ln = GetModuleFileNameW(nullptr, logBuf.data(), (DWORD)logBuf.size());
            (void)ln;
            std::wstring cmd = PrefixCommandWithExe(RecordRequestToCommandArgs(req, w, h, audioPipeName, outPath), ffmpegPath);
            // Write command (debugging aid; contains no secrets).
            std::string cmdU = WideToUtf8(cmd) + "\r\n";
            DWORD wr = 0; WriteFile(hLog, cmdU.data(), (DWORD)cmdU.size(), &wr, nullptr);
            if (!ff.Start(cmd, hVideoRead, hLog, hLog, nullptr, 0)) {
                err = L"无法启动编码引擎：" + GetLastErrorText(GetLastError()); goto failed;
            }
            CloseHandle(hVideoRead); hVideoRead = nullptr;
            CloseHandle(hLog); hLog = nullptr;
        }

        // 7. audio writer thread (real-time paced, pauses with recording)
        if (hPipe && mixerStarted) {
            audioThread = std::thread([this, &mixer, &audioStop, &audioPaused, &audioActive, &audioFrameLimit, &diagChunks, &diagFlowWaitUs, &diagIoUs, hPipe]() {
                HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                auto waitIo = [&](OVERLAPPED& ov) -> bool {
                    while (true) {
                        DWORD wtr = WaitForSingleObject(ov.hEvent, 40);
                        if (wtr == WAIT_OBJECT_0) return true;
                        if (audioStop.load()) { CancelIoEx(hPipe, &ov); return false; }
                    }
                };
                OVERLAPPED ov{};
                ov.hEvent = ev;
                BOOL connected = ConnectNamedPipe(hPipe, &ov);
                bool okConn = false;
                if (connected) okConn = true;
                else {
                    DWORD e = GetLastError();
                    if (e == ERROR_PIPE_CONNECTED) okConn = true;
                    else if (e == ERROR_IO_PENDING) {
                        if (waitIo(ov)) { DWORD dw = 0; okConn = GetOverlappedResult(hPipe, &ov, &dw, FALSE) != FALSE; }
                    }
                }
                if (!okConn) { CloseHandle(ev); return; }
                std::vector<int16_t> pcm(480 * 2);
                const size_t chunkBytes = pcm.size() * sizeof(int16_t);
                auto next = std::chrono::steady_clock::now();
                bool pacing = false;
                while (!audioStop.load()) {
                    uint64_t limitFrames = audioFrameLimit.load();
                    if (limitFrames > 0 && diagChunks.load() * 480 >= limitFrames) break;
                    // Hold the first packet until the first video frame is on the wire;
                    // otherwise Setup time shifts audio ahead of picture.
                    if (audioPaused.load() || !audioActive.load()) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                        pacing = false;
                        continue;
                    }
                    if (!pacing) { next = std::chrono::steady_clock::now(); pacing = true; }
                    auto loopStart = std::chrono::steady_clock::now();
                    mixer.ReadS16(pcm.data(), 480);
                    auto writeStart = std::chrono::steady_clock::now();
                    OVERLAPPED wov{};
                    wov.hEvent = ev;
                    ResetEvent(ev);
                    BOOL wok = WriteFile(hPipe, pcm.data(), (DWORD)chunkBytes, nullptr, &wov);
                    if (!wok) {
                        DWORD e = GetLastError();
                        if (e == ERROR_IO_PENDING) {
                            if (!waitIo(wov)) break;
                            DWORD dw = 0;
                            if (!GetOverlappedResult(hPipe, &wov, &dw, FALSE) || dw != chunkBytes) break;
                        } else break;
                    } else {
                        DWORD dw = 0; GetOverlappedResult(hPipe, &wov, &dw, TRUE);
                        if (dw != chunkBytes) break;
                    }
                    auto writeEnd = std::chrono::steady_clock::now();
                    diagFlowWaitUs += std::chrono::duration_cast<std::chrono::microseconds>(writeStart - loopStart).count();
                    diagIoUs += std::chrono::duration_cast<std::chrono::microseconds>(writeEnd - writeStart).count();
                    diagChunks++;
                    next += std::chrono::milliseconds(10);
                    auto now = std::chrono::steady_clock::now();
                    // Keep a monotonic 10 ms sample schedule. If the writer was preempted,
                    // catch up from the capture ring instead of dropping audio time.
                    if (next > now) std::this_thread::sleep_until(next);
                }
                CloseHandle(ev);
            });
        }

        // 8. wait for the first frame
        {
            std::vector<uint8_t> latest;
            std::wstring acqErr;
            auto firstStart = std::chrono::steady_clock::now();
            while (true) {
                if (stopReq_.load() && framesWritten == 0) { cancelled = true; reason = RecStopReason::Cancelled; break; }
                bool got = source->Acquire(latest, acqErr);
                if (got) break;
                if (!acqErr.empty()) { err = acqErr; goto failed; }
                if (req.mode == (int)RecMode::Window) {
                    if (!IsWindow(req.hwnd)) { err = L"目标窗口已关闭"; goto failed; }
                    if (IsIconic(req.hwnd)) { err = L"目标窗口已最小化，无法捕获。请恢复窗口后重试。"; goto failed; }
                }
                if (std::chrono::duration<double>(std::chrono::steady_clock::now() - firstStart).count() > 6.0) { err = L"等待窗口画面超时：目标窗口没有产生可捕获的画面"; goto failed; }
                if (!ff.Running()) { err = L"编码引擎提前退出"; goto failed; }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if (cancelled) goto finish;

            // 9. frame clock loop
            ActiveClock clock;
            clock.Start();
            uint64_t k = 0;
            uint64_t totalFrames = req.durationSec > 0 ? (uint64_t)req.durationSec * (uint64_t)req.fps : 0;
            // For a timed recording, keep the audio track exactly as long as the timed video track.
            if (totalFrames > 0) audioFrameLimit = (uint64_t)std::llround((double)totalFrames / (double)req.fps * 48000.0);
            auto writeFrame = [&]() -> bool {
                DWORD wr = 0;
                bool wok = WriteAllHandle(hVideoWrite, latest.data(), latest.size());
                (void)wr;
                if (!wok) {
                    DWORD e = GetLastError();
                    err = WFormat(L"编码引擎意外退出或视频数据写入失败：%s", GetLastErrorText(e).c_str());
                    if (!ff.Running()) err += WFormat(L"（编码器退出码 %u）", ff.ExitCode());
                    std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 900));
                    if (!tail.empty()) err += L"\n" + tail;
                    return false;
                }
                framesWritten++; k++;
                return true;
            };
            SetStatus([&](RecordStatus& st) { st.state = RecState::Recording; st.message = L"录制中"; st.elapsedSec = 0.0; st.frames = 0; });
            if (!writeFrame()) { reason = RecStopReason::Error; goto finish; }
            if (mixerStarted) {
                // Audio must begin with the first frame, not with encoder startup.
                mixer.ClearPending();
                audioActive = true;
                diagActiveAt = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            }

            bool fatal = false;
            while (true) {
                if (stopReq_.load()) { reason = RecStopReason::UserStopped; break; }
                // Timed recordings always contain exactly duration*fps frames. A slow capture
                // tick must never extend the recording beyond the duration the user chose.
                if (totalFrames > 0 && k >= totalFrames) { reason = RecStopReason::DurationReached; break; }
                if (pauseReq_.load()) {
                    clock.Pause();
                    audioPaused = true;
                    SetStatus([&](RecordStatus& st) { st.state = RecState::Paused; st.message = L"已暂停 · 按快捷键或点击继续"; st.elapsedSec = clock.Elapsed(); st.frames = framesWritten; st.fileBytes = GetFileSizeU64(outPath); });
                    bool stopWhilePaused = false;
                    while (pauseReq_.load()) {
                        if (stopReq_.load()) { stopWhilePaused = true; break; }
                        source->DiscardPending();
                        SetStatus([&](RecordStatus& st) { st.elapsedSec = clock.Elapsed(); st.frames = framesWritten; st.fileBytes = GetFileSizeU64(outPath); });
                        std::this_thread::sleep_for(std::chrono::milliseconds(12));
                    }
                    if (stopWhilePaused) { reason = RecStopReason::UserStopped; break; }
                    if (mixerStarted) mixer.ClearPending();
                    audioPaused = false;
                    clock.Resume();
                    SetStatus([&](RecordStatus& st) { st.state = RecState::Recording; st.message = L"录制中"; });
                }
                // wait for frame k's slot on the active clock
                double due = (double)k / (double)req.fps;
                bool interrupted = false;
                while (clock.Elapsed() < due) {
                    if (stopReq_.load()) { interrupted = true; break; }
                    if (pauseReq_.load()) { interrupted = true; break; }
                    double rem = due - clock.Elapsed();
                    if (rem > 0.0005) {
                        DWORD ms = (DWORD)std::min(4.0, rem * 1000.0);
                        if (ms == 0) ms = 1;
                        Sleep(ms);
                    }
                }
                if (interrupted) continue;
                // capture newest frame
                std::wstring acqErr2;
                bool got = source->Acquire(latest, acqErr2);
                if (!got && !acqErr2.empty()) {
                    if (req.mode == (int)RecMode::Window && sourceStarted) {
                        // Resize / window vanished / minimized => graceful finish with explanation.
                        auto* wgc = static_cast<WgcCapture*>(source.get());
                        if (wgc->WasResized() || !IsWindow(req.hwnd) || IsIconic(req.hwnd)) {
                            info = wgc->WasResized() ? L"目标窗口尺寸已变化，录制已自动结束并保存" : (!IsWindow(req.hwnd) ? L"目标窗口已关闭，录制已自动结束并保存" : L"目标窗口已最小化，录制已自动结束并保存");
                            reason = RecStopReason::SourceEnded; break;
                        }
                    }
                    err = acqErr2; reason = RecStopReason::Error; fatal = true; break;
                }
                if (req.mode == (int)RecMode::Window) {
                    if (!IsWindow(req.hwnd)) { info = L"目标窗口已关闭，录制已自动结束并保存"; reason = RecStopReason::SourceEnded; break; }
                    if (IsIconic(req.hwnd)) { info = L"目标窗口已最小化，录制已自动结束并保存"; reason = RecStopReason::SourceEnded; break; }
                }
                if (!writeFrame()) { reason = RecStopReason::Error; fatal = true; break; }
                double el = clock.Elapsed();
                SetStatus([&](RecordStatus& st) { st.elapsedSec = el; st.frames = framesWritten; st.fileBytes = GetFileSizeU64(outPath); });
            }
            if (fatal) goto finish;
            SetStatus([&](RecordStatus& st) { st.elapsedSec = clock.Elapsed(); st.frames = framesWritten; st.fileBytes = GetFileSizeU64(outPath); });
            graceful = true;
            goto finish;
        }

    failed:
        reason = RecStopReason::Error;
        graceful = false;

    finish:
        if (framesWritten == 0 && reason != RecStopReason::Error) { cancelled = true; }
        if (graceful && framesWritten > 0) {
            SetStatus([&](RecordStatus& st) { st.state = RecState::Finalizing; st.message = L"正在收尾封装视频…"; st.frames = framesWritten; });
            // EOF video
            CloseHandle(hVideoWrite); hVideoWrite = nullptr;
            // stop audio pacing then EOF audio
            JoinAudioThread(audioThread, audioStop, audioPaused, hPipe);
            {
                int64_t activeAt = diagActiveAt.load();
                auto endUs = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                std::string d = WideToUtf8(WFormat(L"\r\n[recorder] frames=%llu chunks=%llu audioWallMs=%lld flowWaitMs=%lld ioWaitMs=%lld\r\n", (unsigned long long)framesWritten, (unsigned long long)diagChunks.load(), activeAt > 0 ? (long long)((endUs - activeAt) / 1000) : -1LL, (long long)(diagFlowWaitUs.load() / 1000), (long long)(diagIoUs.load() / 1000)));
                HANDLE hd = CreateFileW(logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (hd != INVALID_HANDLE_VALUE) { DWORD dw = 0; WriteFile(hd, d.data(), (DWORD)d.size(), &dw, nullptr); CloseHandle(hd); }
            }
            if (hPipe) { CloseHandle(hPipe); hPipe = nullptr; }
            bool exited = ff.Wait(25000);
            DWORD code = ff.ExitCode();
            if (!exited) { ff.Terminate(1); ff.Wait(3000); }
            if (exited && code == 0 && FileExists(outPath) && GetFileSizeU64(outPath) > 0) {
                uint64_t finalSize = GetFileSizeU64(outPath);
                SetStatus([&](RecordStatus& st) {
                    st.state = RecState::Completed;
                    st.reason = reason;
                    st.frames = framesWritten;
                    st.fileBytes = finalSize;
                    if (reason == RecStopReason::DurationReached) st.message = L"录制完成 · 已按设定时长自动停止";
                    else if (reason == RecStopReason::SourceEnded) st.message = L"录制完成 · " + info;
                    else st.message = L"录制完成 · 已手动停止";
                });
            } else {
                std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 900));
                std::wstring msg = exited ? WFormat(L"视频封装失败（编码器退出码 %u）", code) : L"视频封装超时，编码器已被终止";
                if (!tail.empty()) msg += L"\n" + tail;
                DeleteFileW(outPath.c_str());
                SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = msg; st.frames = framesWritten; st.fileBytes = 0; });
            }
        } else {
            // failure / early cancel: tear down cleanly
            if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
            JoinAudioThread(audioThread, audioStop, audioPaused, hPipe);
            if (hPipe) { CloseHandle(hPipe); hPipe = nullptr; }
            if (ff.hProcess) {
                if (!ff.Wait(1200)) { ff.Terminate(1); ff.Wait(2500); }
            }
            if (!outPath.empty()) DeleteFileW(outPath.c_str());
            if (cancelled) {
                SetStatus([&](RecordStatus& st) { st.state = RecState::Cancelled; st.reason = RecStopReason::Cancelled; st.message = L"已取消录制，未生成文件"; st.fileBytes = 0; });
            } else {
                if (err.empty()) err = L"录制失败";
                std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 700));
                if (!tail.empty() && err.find(tail) == std::wstring::npos) err += L"\n" + tail;
                SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = err; st.frames = framesWritten; st.fileBytes = 0; });
            }
        }
    } catch (const std::exception& e) {
        if (!stopReq_.load() || framesWritten == 0) {
            std::wstring msg = L"录制过程发生异常：" + Utf8ToWide(e.what());
            if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
            audioStop = true;
            if (audioThread.joinable()) audioThread.join();
            if (hPipe) { CloseHandle(hPipe); hPipe = nullptr; }
            if (ff.hProcess) { ff.Terminate(1); ff.Wait(2000); }
            if (!outPath.empty()) DeleteFileW(outPath.c_str());
            SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = msg; });
        }
    } catch (...) {
        if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
        audioStop = true;
        if (audioThread.joinable()) audioThread.join();
        if (hPipe) { CloseHandle(hPipe); hPipe = nullptr; }
        ff.Terminate(1);
        SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = L"录制过程发生未知异常"; });
    }
    closeAll();
    ff.Close();
    active_ = false;
    if (apartmentInit) { try { winrt::uninit_apartment(); } catch (...) {} }
}
