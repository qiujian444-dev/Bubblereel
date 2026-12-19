#pragma once
#include "common.h"

enum class CompressState { Idle, Probing, Running, Finalizing, Completed, Failed, Cancelled };

struct CompressPresetInfo {
    const wchar_t* name;
    const wchar_t* desc;
    const wchar_t* detail;
    int crf;
    int maxLong; // 0 = keep original resolution
};
extern const CompressPresetInfo kCompressPresets[3];
extern const int kCompressPresetCount;

struct CompressRequest {
    std::wstring input;
    std::wstring output;   // desired output path (.mp4); made unique automatically
    int preset = 1;
};

struct CompressStatus {
    CompressState state = CompressState::Idle;
    std::wstring message;
    std::wstring input;
    std::wstring output;
    std::wstring logPath;
    double progress = 0.0;   // 0..100
    double speed = 0.0;      // e.g. 1.85 (x realtime), 0 = unknown
    double elapsedSec = 0.0;
    int srcW = 0, srcH = 0;
    double durationSec = 0.0;
    uint64_t inBytes = 0, outBytes = 0;
};

std::wstring BuildCompressArgs(const CompressRequest& req, const std::wstring& outPath);

class Compressor {
public:
    Compressor();
    ~Compressor();
    Compressor(const Compressor&) = delete;
    Compressor& operator=(const Compressor&) = delete;

    bool Start(const CompressRequest& req);
    void Cancel();
    CompressStatus Snapshot() const;
    bool IsActive() const;
    void WaitForFinished();

private:
    void Worker(CompressRequest req);
    void SetStatus(std::function<void(CompressStatus&)> fn);
    mutable std::mutex mtx_;
    CompressStatus status_;
    std::thread thread_;
    std::atomic<bool> cancel_{ false };
    std::atomic<bool> active_{ false };
    int64_t startedMs_ = 0;
};
