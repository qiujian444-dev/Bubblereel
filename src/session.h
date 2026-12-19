#pragma once
#include "common.h"
#include "config.h"

enum class RecState { Idle, Preparing, Recording, Paused, Finalizing, Completed, Failed, Cancelled };
enum class RecStopReason { None, UserStopped, DurationReached, SourceEnded, Error, Cancelled };

struct RecordRequest {
    int mode = (int)RecMode::Window;
    HWND hwnd = nullptr;
    RECT region{};
    int fps = 30;
    int durationSec = 0;
    bool sysAudio = true;
    bool mic = false;
    int format = (int)VideoFormat::MP4;
    int quality = 1;
    std::wstring outPath;
};

struct RecordStatus {
    RecState state = RecState::Idle;
    RecStopReason reason = RecStopReason::None;
    std::wstring message;
    std::wstring outPath;
    std::wstring logPath;
    double elapsedSec = 0.0;
    double totalSec = 0.0;
    int width = 0, height = 0;
    int fps = 30;
    uint64_t frames = 0;
    uint64_t fileBytes = 0;
    bool audioEnabled = false;
};

std::wstring RecordRequestToCommandArgs(const RecordRequest& req, int w, int h, const std::wstring& audioPipeName, const std::wstring& outPath);

class Recorder {
public:
    Recorder();
    ~Recorder();
    Recorder(const Recorder&) = delete;
    Recorder& operator=(const Recorder&) = delete;

    bool Start(const RecordRequest& req);
    void RequestStop();
    void SetPaused(bool paused);
    void TogglePause();
    RecordStatus Snapshot() const;
    bool IsActive() const;
    void WaitForFinished();
    uint64_t LastElapsedMs() const;

private:
    void Worker(RecordRequest req);
    void SetStatus(std::function<void(RecordStatus&)> fn);
    mutable std::mutex mtx_;
    RecordStatus status_;
    std::thread thread_;
    std::atomic<bool> stopReq_{ false };
    std::atomic<bool> pauseReq_{ false };
    std::atomic<bool> active_{ false };
    int64_t startedAtMs_ = 0;

    friend struct RecorderWorkerAccess;
};
