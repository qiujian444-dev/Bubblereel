#include "session.h"
#include "capture.h"
#include "audio.h"
#include "ffmpeg_embed.h"
#include "child_process.h"
#include <winrt/base.h>
#include <deque>
#include <condition_variable>
#include <limits>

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

// The live stage receives only raw picture frames. Audio is captured to PCM independently
// and muxed after recording, so a busy encoder can never block the audio timeline.
static const wchar_t* const kLiveX264Preset = L"veryfast";

static std::wstring RecordVideoStageArgs(const RecordRequest& req, int w, int h, const std::wstring& outPath) {
    std::vector<std::wstring> a;
    auto add = [&](const std::wstring& s) { a.push_back(s); };
    int fps = req.fps > 0 ? req.fps : 30;
    VideoFormat fmt = (VideoFormat)req.format;
    int q = std::max(0, std::min(3, req.quality));
    add(L"-hide_banner"); add(L"-y"); add(L"-loglevel"); add(L"warning"); add(L"-nostats");
    add(L"-f"); add(L"rawvideo"); add(L"-pixel_format"); add(L"bgra");
    add(L"-video_size"); add(WFormat(L"%dx%d", w, h));
    add(L"-framerate"); add(std::to_wstring(fps));
    add(L"-i"); add(L"pipe:0");
    add(L"-map"); add(L"0:v:0"); add(L"-an");
    if ((w & 1) || (h & 1)) {
        int ew = (w + 1) & ~1, eh = (h + 1) & ~1;
        add(L"-vf"); add(WFormat(L"pad=%d:%d:0:0:black", ew, eh));
    }
    if (fmt == VideoFormat::WebM) {
        static const int crf[] = { 18, 30, 38, 46 };
        add(L"-c:v"); add(L"libvpx-vp9"); add(L"-deadline"); add(L"realtime"); add(L"-cpu-used"); add(L"8");
        add(L"-row-mt"); add(L"1"); add(L"-b:v"); add(L"0"); add(L"-crf"); add(std::to_wstring(crf[q]));
        add(L"-pix_fmt"); add(L"yuv420p"); add(L"-g"); add(std::to_wstring(fps * 2));
        add(L"-f"); add(L"webm");
    } else if (fmt == VideoFormat::AVI) {
        static const int qv[] = { 2, 4, 6, 9 };
        add(L"-c:v"); add(L"mpeg4"); add(L"-q:v"); add(std::to_wstring(qv[q]));
        add(L"-pix_fmt"); add(L"yuv420p"); add(L"-g"); add(std::to_wstring(fps * 2));
        add(L"-f"); add(L"avi");
    } else {
        static const int crf[] = { 17, 22, 27, 32 };
        add(L"-c:v"); add(L"libx264"); add(L"-preset"); add(kLiveX264Preset); add(L"-crf"); add(std::to_wstring(crf[q]));
        add(L"-pix_fmt"); add(L"yuv420p"); add(L"-g"); add(std::to_wstring(fps * 2));
        if (fmt == VideoFormat::MKV) { add(L"-f"); add(L"matroska"); }
        else { add(L"-f"); add(fmt == VideoFormat::MOV ? L"mov" : L"mp4"); }
    }
    add(outPath);
    return BuildCommandLine(L"ffmpeg.exe", a);
}

static std::wstring AudioMuxArgs(const RecordRequest& req, const std::wstring& videoPath, const std::wstring& wavPath, const std::wstring& outPath) {
    std::vector<std::wstring> a;
    auto add = [&](const std::wstring& s) { a.push_back(s); };
    VideoFormat fmt = (VideoFormat)req.format;
    add(L"-hide_banner"); add(L"-y"); add(L"-loglevel"); add(L"warning"); add(L"-nostats");
    add(L"-i"); add(videoPath); add(L"-i"); add(wavPath);
    add(L"-map"); add(L"0:v:0"); add(L"-map"); add(L"1:a:0"); add(L"-c:v"); add(L"copy");
    if (fmt == VideoFormat::WebM) {
        add(L"-c:a"); add(L"libopus"); add(L"-b:a"); add(L"128k"); add(L"-f"); add(L"webm");
    } else if (fmt == VideoFormat::AVI) {
        add(L"-c:a"); add(L"libmp3lame"); add(L"-b:a"); add(L"192k"); add(L"-f"); add(L"avi");
    } else {
        add(L"-c:a"); add(L"aac"); add(L"-b:a"); add(L"160k");
        if (fmt == VideoFormat::MKV) { add(L"-f"); add(L"matroska"); }
        else { add(L"-movflags"); add(L"+faststart"); add(L"-f"); add(fmt == VideoFormat::MOV ? L"mov" : L"mp4"); }
    }
    add(outPath);
    return BuildCommandLine(L"ffmpeg.exe", a);
}

static void PutLe16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8); }
static void PutLe32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; ++i) p[i] = (uint8_t)((v >> (8 * i)) & 0xFF); }
static bool WriteWavHeader(HANDLE h, uint64_t pcmBytes) {
    uint64_t dataBytes = std::min<uint64_t>(pcmBytes, 0xFFFFFFFFull - 36ull);
    uint8_t hd[44] = {};
    memcpy(hd, "RIFF", 4); PutLe32(hd + 4, (uint32_t)(36 + dataBytes)); memcpy(hd + 8, "WAVEfmt ", 8);
    PutLe32(hd + 16, 16); PutLe16(hd + 20, 1); PutLe16(hd + 22, 2); PutLe32(hd + 24, 48000);
    PutLe32(hd + 28, 48000 * 4); PutLe16(hd + 32, 4); PutLe16(hd + 34, 16); memcpy(hd + 36, "data", 4); PutLe32(hd + 40, (uint32_t)dataBytes);
    LARGE_INTEGER zero{}; if (!SetFilePointerEx(h, zero, nullptr, FILE_BEGIN)) return false;
    return WriteAllHandle(h, hd, sizeof(hd));
}

static HANDLE OpenInheritableAppend(const std::wstring& path) {
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    return CreateFileW(path.c_str(), FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

static void AppendRecorderLog(const std::wstring& path, const std::wstring& line) {
    std::string u = WideToUtf8(line);
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) { DWORD wr = 0; WriteFile(h, u.data(), (DWORD)u.size(), &wr, nullptr); CloseHandle(h); }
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

static void JoinAudioThread(std::thread& t, std::atomic<bool>& audioStop, std::atomic<bool>& audioPaused) {
    audioPaused = false;
    audioStop = true;
    if (t.joinable()) t.join();
}

void Recorder::Worker(RecordRequest req) {
    bool apartmentInit = false;
    try { winrt::init_apartment(winrt::apartment_type::multi_threaded); apartmentInit = true; } catch (...) {}

    std::unique_ptr<CaptureSource> source;
    AudioMixer mixer;
    ChildProcess ff;
    HANDLE hVideoRead = nullptr, hVideoWrite = nullptr, hLog = nullptr, hWav = nullptr;
    std::thread audioThread, writerThread;
    std::atomic<bool> audioStop{ false }, audioPaused{ false }, audioActive{ false };
    std::atomic<uint64_t> diagChunks{ 0 }, diagFlowWaitUs{ 0 }, diagIoUs{ 0 };
    std::atomic<int64_t> diagActiveAt{ 0 };
    std::atomic<uint64_t> audioFrameLimit{ 0 };
    std::atomic<uint64_t> diagCaptured{ 0 }, diagSent{ 0 }, diagSynth{ 0 }, diagDropped{ 0 };
    std::atomic<bool> writerFailed{ false }, wavFailed{ false }, abortWriter{ false }, writerFinalizing{ false };
    std::mutex qmtx, errMtx;
    std::condition_variable qcv;
    struct PendingFrame { uint64_t slot = 0; std::vector<uint8_t> pixels; };
    std::deque<PendingFrame> pending;
    bool producerDone = false;
    uint64_t finalSlots = 0;
    std::wstring writerErr, wavErr;
    bool mixerStarted = false;
    bool sourceStarted = false;
    bool audioEnabled = req.sysAudio || req.mic;
    std::wstring err, info, logPath, outPath, ffmpegPath, tempVideoPath, wavPath, liveOutputPath;
    uint64_t framesWritten = 0;
    uint64_t totalFramesRequested = 0;
    int w = 0, h = 0;
    int fpsSafe = req.fps > 0 ? req.fps : 30;
    RecStopReason reason = RecStopReason::None;
    bool graceful = false;
    bool cancelled = false;
    double activeElapsedAtFinish = 0.0;

    auto WriterError = [&]() -> std::wstring { std::lock_guard<std::mutex> lk(errMtx); return writerErr.empty() ? L"视频编码写入线程异常终止" : writerErr; };
    auto WavError = [&]() -> std::wstring { return wavErr.empty() ? L"音频临时文件写入失败" : wavErr; };

    auto closeAll = [&]() {
        if (hWav && hWav != INVALID_HANDLE_VALUE) { CloseHandle(hWav); hWav = nullptr; }
        if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
        if (hVideoRead) { CloseHandle(hVideoRead); hVideoRead = nullptr; }
        if (hLog) { CloseHandle(hLog); hLog = nullptr; }
        if (mixerStarted) { mixer.Stop(); mixerStarted = false; }
        if (source) { source->Stop(); source.reset(); }
    };
    auto cleanupFiles = [&]() {
        if (!tempVideoPath.empty()) DeleteFileW(tempVideoPath.c_str());
        if (!wavPath.empty()) DeleteFileW(wavPath.c_str());
        if (!outPath.empty()) DeleteFileW(outPath.c_str());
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
                try {
                    source.reset(new WgcCapture(hm, rc));
                    started = source->Start(err);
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
        if (w < 2 || h < 2 || (uint64_t)w * (uint64_t)h * 4ull > (256ull << 20)) { err = L"画面尺寸无效或过大"; goto failed; }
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

        // 4. audio capture -> local PCM file. No FFmpeg pipe back-pressure is possible here.
        tempVideoPath = outPath + L".dfyv.tmp";
        wavPath = outPath + L".dfya.tmp";
        liveOutputPath = outPath;
        if (audioEnabled) {
            SetStatus([](RecordStatus& st) { st.message = L"正在初始化音频设备…"; });
            if (!mixer.Start(req.sysAudio, req.mic, err)) { err = L"音画初始化失败：" + err; goto failed; }
            mixerStarted = true;
            liveOutputPath = tempVideoPath;
            hWav = CreateFileW(wavPath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
            if (hWav == INVALID_HANDLE_VALUE) { hWav = nullptr; err = L"无法创建音频临时文件：" + GetLastErrorText(GetLastError()); goto failed; }
            uint8_t placeholder[44] = {};
            if (!WriteAllHandle(hWav, placeholder, sizeof(placeholder))) { err = L"无法写入音频临时文件：" + GetLastErrorText(GetLastError()); goto failed; }
        }

        // 5. raw video pipe
        {
            SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
            if (!CreatePipe(&hVideoRead, &hVideoWrite, &sa, 16 * 1024 * 1024)) { err = L"无法创建视频管道：" + GetLastErrorText(GetLastError()); goto failed; }
            if (!SetHandleInformation(hVideoWrite, HANDLE_FLAG_INHERIT, 0)) { err = L"无法设置管道继承属性"; goto failed; }
        }

        // 6. start encoder (video only during live capture)
        SetStatus([](RecordStatus& st) { st.message = L"正在启动编码引擎…"; });
        {
            std::wstring cmd = PrefixCommandWithExe(RecordVideoStageArgs(req, w, h, liveOutputPath), ffmpegPath);
            std::string cmdU = WideToUtf8(cmd) + "\r\n";
            DWORD wr = 0; WriteFile(hLog, cmdU.data(), (DWORD)cmdU.size(), &wr, nullptr);
            if (!ff.Start(cmd, hVideoRead, hLog, hLog, nullptr, 0)) {
                err = L"无法启动编码引擎：" + GetLastErrorText(GetLastError()); goto failed;
            }
            CloseHandle(hVideoRead); hVideoRead = nullptr;
            CloseHandle(hLog); hLog = nullptr;
        }

        // 7. audio writer thread: paced by the active clock, persisted locally and independent of the encoder.
        if (hWav && mixerStarted) {
            audioThread = std::thread([this, &mixer, &audioStop, &audioPaused, &audioActive, &audioFrameLimit, &diagChunks, &diagFlowWaitUs, &diagIoUs, &wavFailed, &wavErr, hWav]() {
                try {
                    std::vector<int16_t> pcm(480 * 2);
                    const DWORD chunkBytes = (DWORD)(pcm.size() * sizeof(int16_t));
                    auto next = std::chrono::steady_clock::now();
                    bool pacing = false;
                    while (!audioStop.load()) {
                        uint64_t limitFrames = audioFrameLimit.load();
                        if (limitFrames > 0 && diagChunks.load() * 480 >= limitFrames) break;
                        if (audioPaused.load() || !audioActive.load()) {
                            std::this_thread::sleep_for(std::chrono::milliseconds(5));
                            pacing = false;
                            continue;
                        }
                        if (!pacing) { next = std::chrono::steady_clock::now(); pacing = true; }
                        auto loopStart = std::chrono::steady_clock::now();
                        mixer.ReadS16(pcm.data(), 480);
                        auto writeStart = std::chrono::steady_clock::now();
                        DWORD written = 0;
                        BOOL wok = WriteFile(hWav, pcm.data(), chunkBytes, &written, nullptr);
                        auto writeEnd = std::chrono::steady_clock::now();
                        if (!wok || written != chunkBytes) {
                            DWORD e = GetLastError();
                            wavErr = WFormat(L"音频临时文件写入失败（错误码 %lu，磁盘空间可能不足）", e);
                            wavFailed = true;
                            break;
                        }
                        diagFlowWaitUs += std::chrono::duration_cast<std::chrono::microseconds>(writeStart - loopStart).count();
                        diagIoUs += std::chrono::duration_cast<std::chrono::microseconds>(writeEnd - writeStart).count();
                        diagChunks++;
                        next += std::chrono::milliseconds(10);
                        auto now = std::chrono::steady_clock::now();
                        if (next > now) std::this_thread::sleep_until(next);
                    }
                } catch (const std::exception& e) {
                    wavErr = L"音频采样线程异常：" + Utf8ToWide(e.what());
                    wavFailed = true;
                } catch (...) {
                    wavErr = L"音频采样线程发生未知异常";
                    wavFailed = true;
                }
            });
        }

        // 8. wait for the first frame
        {
            std::vector<uint8_t> latest;
            std::wstring acqErr;
            auto firstStart = std::chrono::steady_clock::now();
            while (true) {
                if (stopReq_.load()) { cancelled = true; reason = RecStopReason::Cancelled; break; }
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
            if (latest.size() != (size_t)w * (size_t)h * 4) { err = L"首帧图像尺寸异常"; goto failed; }

            const size_t frameBytes = (size_t)w * (size_t)h * 4;
            const size_t maxPending = std::max<size_t>(2, std::min<size_t>(8, (size_t)(96ull * 1024 * 1024 / std::max<size_t>(1, frameBytes))));
            ActiveClock clock;
            clock.Start();
            totalFramesRequested = req.durationSec > 0 ? (uint64_t)req.durationSec * (uint64_t)fpsSafe : 0;
            if (totalFramesRequested > 0) audioFrameLimit = (uint64_t)std::llround((double)totalFramesRequested / (double)fpsSafe * 48000.0);

            // 9. encoder writer thread. It consumes timestamped slots and repeats the last real
            // picture ONLY for missed slots, so output time always follows the wall clock.
            writerThread = std::thread([&]() {
                std::vector<uint8_t> held;
                uint64_t nextSlot = 0;
                auto fail = [&](const std::wstring& msg) {
                    { std::lock_guard<std::mutex> lk(errMtx); if (writerErr.empty()) writerErr = msg; }
                    writerFailed = true;
                    qcv.notify_all();
                };
                try {
                    while (true) {
                        bool done = false, isActual = false;
                        {
                            std::unique_lock<std::mutex> lk(qmtx);
                            qcv.wait(lk, [&] { return abortWriter.load() || !pending.empty() || producerDone; });
                            if (abortWriter.load()) break;
                            while (!pending.empty() && pending.front().slot < nextSlot) { pending.pop_front(); diagDropped++; }
                            if (!pending.empty() && pending.front().slot == nextSlot) {
                                held.swap(pending.front().pixels);
                                pending.pop_front();
                                diagCaptured++;
                                isActual = true;
                            } else if (pending.empty() && producerDone && nextSlot >= finalSlots) {
                                done = true;
                            } else if (held.empty() && !pending.empty() && pending.front().slot > nextSlot) {
                                // Startup only: the writer was descheduled while the bounded queue discarded early frames.
                                held.swap(pending.front().pixels);
                                pending.pop_front();
                                diagDropped++;
                                diagCaptured++;
                                isActual = true;
                            } else if (held.empty()) {
                                if (producerDone) { lk.unlock(); fail(L"录制没有取得可用的画面"); break; }
                                continue;
                            }
                        }
                        if (done) break;
                        if (abortWriter.load()) break;
                        if (!WriteAllHandle(hVideoWrite, held.data(), held.size())) {
                            DWORD e = GetLastError();
                            std::wstring msg = WFormat(L"编码引擎意外退出或视频数据写入失败：%s", GetLastErrorText(e).c_str());
                            if (!ff.Running()) msg += WFormat(L"（编码器退出码 %u）", ff.ExitCode());
                            std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 900));
                            if (!tail.empty()) msg += L"\n" + tail;
                            fail(msg);
                            break;
                        }
                        if (!isActual) diagSynth++;
                        diagSent++;
                        nextSlot++;
                        if ((diagSent.load() & 15) == 0 && writerFinalizing.load()) {
                            SetStatus([&](RecordStatus& st) { st.frames = diagSent.load(); });
                        }
                    }
                } catch (const std::exception& e) { fail(L"视频写入线程异常：" + Utf8ToWide(e.what())); }
                catch (...) { fail(L"视频写入线程发生未知异常"); }
            });

            // Slot 0 is the first real frame. Every later real frame carries its floor(activeTime*fps).
            {
                std::lock_guard<std::mutex> lk(qmtx);
                pending.push_back(PendingFrame{ 0, std::move(latest) });
            }
            qcv.notify_one();
            framesWritten = 1;
            SetStatus([&](RecordStatus& st) { st.state = RecState::Recording; st.message = L"录制中"; st.elapsedSec = 0.0; st.frames = 1; });
            if (mixerStarted) {
                mixer.ClearPending();
                audioActive = true;
                diagActiveAt = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            }

            bool fatal = false;
            double lastUiFileCheck = -1.0;
            while (true) {
                if (stopReq_.load()) { reason = RecStopReason::UserStopped; break; }
                if (totalFramesRequested > 0 && framesWritten >= totalFramesRequested) { reason = RecStopReason::DurationReached; break; }
                if (writerFailed.load()) { err = WriterError(); reason = RecStopReason::Error; fatal = true; break; }
                if (wavFailed.load()) { err = WavError(); reason = RecStopReason::Error; fatal = true; break; }
                if (pauseReq_.load()) {
                    clock.Pause();
                    audioPaused = true;
                    SetStatus([&](RecordStatus& st) { st.state = RecState::Paused; st.message = L"已暂停 · 按快捷键或点击继续"; st.elapsedSec = clock.Elapsed(); st.frames = framesWritten; st.fileBytes = GetFileSizeU64(liveOutputPath); });
                    bool stopWhilePaused = false, fatalWhilePaused = false;
                    while (pauseReq_.load()) {
                        if (stopReq_.load()) { stopWhilePaused = true; break; }
                        if (writerFailed.load()) { err = WriterError(); fatalWhilePaused = true; break; }
                        if (wavFailed.load()) { err = WavError(); fatalWhilePaused = true; break; }
                        source->DiscardPending();
                        SetStatus([&](RecordStatus& st) { st.elapsedSec = clock.Elapsed(); st.frames = framesWritten; st.fileBytes = GetFileSizeU64(liveOutputPath); });
                        std::this_thread::sleep_for(std::chrono::milliseconds(12));
                    }
                    if (stopWhilePaused) { reason = RecStopReason::UserStopped; break; }
                    if (fatalWhilePaused) { reason = RecStopReason::Error; fatal = true; break; }
                    if (mixerStarted) mixer.ClearPending();
                    audioPaused = false;
                    clock.Resume();
                    SetStatus([&](RecordStatus& st) { st.state = RecState::Recording; st.message = L"录制中"; st.frames = framesWritten; });
                }
                // Absolute active-clock slot schedule: a late capture never creates a growing backlog.
                double due = (double)framesWritten / (double)fpsSafe;
                bool interrupted = false;
                while (clock.Elapsed() < due) {
                    if (stopReq_.load() || pauseReq_.load() || writerFailed.load() || wavFailed.load()) { interrupted = true; break; }
                    double rem = due - clock.Elapsed();
                    if (rem > 0.0005) {
                        DWORD ms = (DWORD)std::min(4.0, rem * 1000.0);
                        if (ms == 0) ms = 1;
                        Sleep(ms);
                    }
                }
                if (interrupted) continue;
                std::vector<uint8_t> latest;
                std::wstring acqErr2;
                bool got = source->Acquire(latest, acqErr2);
                if (!got && !acqErr2.empty()) {
                    if (req.mode == (int)RecMode::Window && sourceStarted) {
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
                double elAfter = clock.Elapsed();
                uint64_t slot = (uint64_t)std::floor(elAfter * (double)fpsSafe + 1e-6);
                if (slot < framesWritten) slot = framesWritten;
                if (totalFramesRequested > 0 && slot >= totalFramesRequested) { reason = RecStopReason::DurationReached; break; }
                bool enqueued = false;
                if (got) {
                    if (latest.size() != frameBytes) { err = L"捕获帧尺寸与初始化不一致"; reason = RecStopReason::Error; fatal = true; break; }
                    {
                        std::lock_guard<std::mutex> lk(qmtx);
                        while (pending.size() >= maxPending) { pending.pop_front(); diagDropped++; }
                        pending.push_back(PendingFrame{ slot, std::move(latest) });
                    }
                    qcv.notify_one();
                    enqueued = true;
                }
                (void)enqueued;
                framesWritten = slot + 1;
                double el = clock.Elapsed();
                bool checkSize = lastUiFileCheck < 0.0 || el - lastUiFileCheck >= 0.20;
                if (checkSize) lastUiFileCheck = el;
                uint64_t displayBytes = checkSize ? GetFileSizeU64(liveOutputPath) : 0;
                SetStatus([&](RecordStatus& st) { st.elapsedSec = el; st.frames = framesWritten; if (checkSize) st.fileBytes = displayBytes; });
            }
            activeElapsedAtFinish = clock.Elapsed();
            if (fatal) goto finish;
            SetStatus([&](RecordStatus& st) { st.elapsedSec = activeElapsedAtFinish; st.frames = framesWritten; st.fileBytes = GetFileSizeU64(liveOutputPath); });
            graceful = true;
            goto finish;
        }

    failed:
        reason = RecStopReason::Error;
        graceful = false;

    finish:
        if (framesWritten == 0 && reason != RecStopReason::Error) cancelled = true;
        if (graceful && framesWritten > 0) {
            uint64_t finalOutFrames = (reason == RecStopReason::DurationReached && totalFramesRequested > 0) ? totalFramesRequested : framesWritten;
            framesWritten = finalOutFrames;
            SetStatus([&](RecordStatus& st) { st.state = RecState::Finalizing; st.message = L"正在收尾封装视频…"; st.frames = finalOutFrames; });

            // Stop the audio sampler first; it never waits for the encoder.
            if (mixerStarted) JoinAudioThread(audioThread, audioStop, audioPaused);
            uint64_t targetSamples = (uint64_t)std::llround((double)finalOutFrames / (double)fpsSafe * 48000.0);
            uint64_t targetPcmBytes = targetSamples * 4ull;
            if (hWav) {
                uint64_t writtenBytes = diagChunks.load() * 480ull * 4ull;
                uint64_t keepBytes = std::min(writtenBytes, targetPcmBytes);
                bool wavOk = !wavFailed.load();
                if (wavOk) {
                    if (!WriteWavHeader(hWav, targetPcmBytes)) wavOk = false;
                    if (wavOk) {
                        LARGE_INTEGER pos{}; pos.QuadPart = (LONGLONG)(44ull + keepBytes);
                        if (!SetFilePointerEx(hWav, pos, nullptr, FILE_BEGIN)) wavOk = false;
                    }
                    std::vector<uint8_t> zeros(64 * 1024, 0);
                    uint64_t padLeft = targetPcmBytes > keepBytes ? targetPcmBytes - keepBytes : 0;
                    while (wavOk && padLeft > 0) {
                        DWORD chunk = (DWORD)std::min<uint64_t>(padLeft, zeros.size());
                        DWORD dw = 0;
                        if (!WriteFile(hWav, zeros.data(), chunk, &dw, nullptr) || dw != chunk) { wavOk = false; break; }
                        padLeft -= chunk;
                    }
                    LARGE_INTEGER endPos{}; endPos.QuadPart = (LONGLONG)(44ull + targetPcmBytes);
                    if (wavOk && (!SetFilePointerEx(hWav, endPos, nullptr, FILE_BEGIN) || !SetEndOfFile(hWav))) wavOk = false;
                    if (wavOk && !FlushFileBuffers(hWav)) wavOk = false;
                }
                CloseHandle(hWav); hWav = nullptr;
                if (!wavOk) {
                    if (wavErr.empty()) wavErr = L"音频临时文件收尾失败（错误码 " + std::to_wstring(GetLastError()) + L"）";
                    wavFailed = true;
                }
            }

            // Let the writer fill every missed slot up to the end of the active timeline.
            {
                std::lock_guard<std::mutex> lk(qmtx);
                finalSlots = finalOutFrames;
                producerDone = true;
                writerFinalizing = true;
            }
            qcv.notify_all();
            bool writerTimedOut = false;
            if (writerThread.joinable()) {
                DWORD wr = WaitForSingleObject((HANDLE)writerThread.native_handle(), 120000);
                if (wr != WAIT_OBJECT_0) {
                    writerTimedOut = true;
                    if (ff.hProcess) { ff.Terminate(1); ff.Wait(3000); }
                }
                writerThread.join();
            }
            if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }

            bool stageOk = false;
            DWORD code = (DWORD)-1;
            bool exited = false;
            if (!writerTimedOut) {
                exited = ff.Wait(30000);
                code = ff.ExitCode();
                if (!exited) { ff.Terminate(1); ff.Wait(3000); }
                stageOk = exited && code == 0 && !writerFailed.load() && !wavFailed.load() && FileExists(liveOutputPath) && GetFileSizeU64(liveOutputPath) > 0;
            }

            bool muxOk = stageOk;
            DWORD muxCode = 0;
            bool muxExited = true;
            if (stageOk && audioEnabled) {
                SetStatus([&](RecordStatus& st) { st.message = L"正在把声音与画面合并封装…"; });
                ff.Close();
                HANDLE hLog2 = OpenInheritableAppend(logPath);
                if (hLog2 == INVALID_HANDLE_VALUE) {
                    err = L"无法打开录制日志进行音视频封装";
                    muxOk = false;
                } else {
                    std::wstring muxCmd = PrefixCommandWithExe(AudioMuxArgs(req, tempVideoPath, wavPath, outPath), ffmpegPath);
                    std::string muxU = WideToUtf8(muxCmd) + "\r\n";
                    DWORD dw = 0; WriteFile(hLog2, muxU.data(), (DWORD)muxU.size(), &dw, nullptr);
                    if (!ff.Start(muxCmd, nullptr, hLog2, hLog2, nullptr, 0)) {
                        err = L"无法启动音视频封装：" + GetLastErrorText(GetLastError());
                        muxOk = false;
                    }
                    CloseHandle(hLog2);
                    if (muxOk) {
                        muxExited = ff.Wait(30000);
                        muxCode = ff.ExitCode();
                        if (!muxExited) { ff.Terminate(1); ff.Wait(3000); }
                        muxOk = muxExited && muxCode == 0 && FileExists(outPath) && GetFileSizeU64(outPath) > 0;
                    }
                }
            }

            // Diagnostics contain counts only, never screen pixels, window titles or audio samples.
            {
                int64_t activeAt = diagActiveAt.load();
                auto endUs = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
                std::wstring d = WFormat(L"\r\n[recorder] mode=clock-slots finalFrames=%llu captured=%llu sent=%llu synthesized=%llu dropped=%llu chunks=%llu activeMs=%.1f audioWallMs=%lld flowWaitMs=%lld ioWaitMs=%lld writerTimeout=%d\r\n", (unsigned long long)finalOutFrames, (unsigned long long)diagCaptured.load(), (unsigned long long)diagSent.load(), (unsigned long long)diagSynth.load(), (unsigned long long)diagDropped.load(), (unsigned long long)diagChunks.load(), activeElapsedAtFinish * 1000.0, activeAt > 0 ? (long long)((endUs - activeAt) / 1000) : -1LL, (long long)(diagFlowWaitUs.load() / 1000), (long long)(diagIoUs.load() / 1000), writerTimedOut ? 1 : 0);
                AppendRecorderLog(logPath, d);
            }

            if (stageOk && muxOk) {
                DeleteFileW(tempVideoPath.c_str()); DeleteFileW(wavPath.c_str());
                uint64_t finalSize = GetFileSizeU64(outPath);
                SetStatus([&](RecordStatus& st) {
                    st.state = RecState::Completed;
                    st.reason = reason;
                    st.frames = finalOutFrames;
                    st.elapsedSec = activeElapsedAtFinish;
                    st.fileBytes = finalSize;
                    if (reason == RecStopReason::DurationReached) st.message = L"录制完成 · 已按设定时长自动停止";
                    else if (reason == RecStopReason::SourceEnded) st.message = L"录制完成 · " + info;
                    else st.message = L"录制完成 · 已手动停止";
                });
            } else {
                std::wstring tail = TrimWs(TailOfFileUtf8(logPath, 1200));
                std::wstring msg;
                if (writerTimedOut) msg = L"视频收尾超时，编码器已被终止";
                else if (writerFailed.load()) msg = WriterError();
                else if (wavFailed.load()) msg = WavError();
                else if (!stageOk && exited && code != 0) msg = WFormat(L"视频封装失败（编码器退出码 %u）", code);
                else if (!stageOk && !exited) msg = L"视频收尾超时，编码器已被终止";
                else if (!stageOk) msg = err.empty() ? L"视频封装未生成有效文件" : err;
                else if (!muxOk && muxExited && muxCode != 0) msg = WFormat(L"音视频封装失败（退出码 %u）", muxCode);
                else if (!muxOk) msg = err.empty() ? L"音视频封装超时或未生成有效文件" : err;
                if (!tail.empty() && msg.find(tail) == std::wstring::npos) msg += L"\n" + tail;
                cleanupFiles();
                SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = msg; st.frames = finalOutFrames; st.fileBytes = 0; });
            }
        } else {
            // failure / early cancel: tear down cleanly
            abortWriter = true;
            producerDone = true;
            qcv.notify_all();
            if (writerThread.joinable()) {
                DWORD wr = WaitForSingleObject((HANDLE)writerThread.native_handle(), 2500);
                if (wr != WAIT_OBJECT_0 && ff.hProcess) { ff.Terminate(1); ff.Wait(2500); }
                writerThread.join();
            }
            if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
            if (mixerStarted) JoinAudioThread(audioThread, audioStop, audioPaused);
            if (ff.hProcess) {
                if (ff.Running()) {
                    if (!ff.Wait(1200)) { ff.Terminate(1); ff.Wait(2500); }
                }
            }
            cleanupFiles();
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
        abortWriter = true;
        qcv.notify_all();
        if (writerThread.joinable()) {
            if (ff.hProcess) { ff.Terminate(1); ff.Wait(2000); }
            writerThread.join();
        }
        audioPaused = false; audioStop = true;
        if (audioThread.joinable()) audioThread.join();
        if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
        if (ff.hProcess) { ff.Terminate(1); ff.Wait(2000); }
        cleanupFiles();
        std::wstring msg = L"录制过程发生异常：" + Utf8ToWide(e.what());
        SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = msg; st.fileBytes = 0; });
    } catch (...) {
        abortWriter = true;
        qcv.notify_all();
        if (writerThread.joinable()) {
            if (ff.hProcess) { ff.Terminate(1); ff.Wait(2000); }
            writerThread.join();
        }
        audioPaused = false; audioStop = true;
        if (audioThread.joinable()) audioThread.join();
        if (hVideoWrite) { CloseHandle(hVideoWrite); hVideoWrite = nullptr; }
        if (ff.hProcess) { ff.Terminate(1); ff.Wait(2000); }
        cleanupFiles();
        SetStatus([&](RecordStatus& st) { st.state = RecState::Failed; st.reason = RecStopReason::Error; st.message = L"录制过程发生未知异常"; st.fileBytes = 0; });
    }
    closeAll();
    ff.Close();
    active_ = false;
    if (apartmentInit) { try { winrt::uninit_apartment(); } catch (...) {} }
}
