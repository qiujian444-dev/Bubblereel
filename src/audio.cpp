#include "audio.h"
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>
#include <wrl/client.h>
#include <process.h>
#include <thread>
#include <mutex>
#include <deque>
#include <atomic>
#include <vector>
#include <cmath>

using Microsoft::WRL::ComPtr;

static const int kOutRate = 48000;
static const int kOutChannels = 2;
static const size_t kMaxRingFrames = 48000 * 12;

struct CaptureChannel {
    bool loopback = false;
    std::thread thread;
    HANDLE readyEvent = nullptr;
    HANDLE stopEvent = nullptr;
    std::atomic<bool> running{ false };
    std::wstring error;
    std::mutex mtx;
    std::deque<float> ring; // interleaved stereo
    // resampler state (thread-local use)
    bool havePrev = false;
    float prevL = 0, prevR = 0;
    double phase = 0.0;
    double step = 1.0;

    ~CaptureChannel() {
        if (readyEvent) CloseHandle(readyEvent);
        if (stopEvent) CloseHandle(stopEvent);
    }
    void PushFrames(const float* lr, size_t frames) {
        std::lock_guard<std::mutex> lk(mtx);
        while (ring.size() / 2 + frames > kMaxRingFrames && ring.size() >= 2) {
            ring.pop_front(); ring.pop_front();
        }
        for (size_t i = 0; i < frames * 2; ++i) ring.push_back(lr[i]);
    }
    size_t BufferedFrames() {
        std::lock_guard<std::mutex> lk(mtx);
        return ring.size() / 2;
    }
    // Appends converted frames to out (interleaved stereo).
    void ConvertPacket(const BYTE* data, UINT32 frames, const WAVEFORMATEX* fmt, bool silent, std::vector<float>& out) {
        int ch = fmt->nChannels;
        int bits = fmt->wBitsPerSample;
        bool isFloat = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
        if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
            const WAVEFORMATEXTENSIBLE* ex = (const WAVEFORMATEXTENSIBLE*)fmt;
            isFloat = IsEqualGUID(ex->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
        }
        int bytesPerSample = bits / 8;
        size_t blockAlign = fmt->nBlockAlign;
        if (blockAlign == 0) blockAlign = (size_t)ch * bytesPerSample;
        for (UINT32 i = 0; i < frames; ++i) {
            float l = 0, r = 0;
            if (!silent && data) {
                const BYTE* f = data + (size_t)i * blockAlign;
                auto readOne = [&](int c) -> float {
                    const BYTE* p = f + (size_t)c * bytesPerSample;
                    if (isFloat) {
                        if (bits == 32) { float v; memcpy(&v, p, 4); return v; }
                        if (bits == 64) { double v; memcpy(&v, p, 8); return (float)v; }
                    } else {
                        if (bits == 16) { int16_t v; memcpy(&v, p, 2); return v / 32768.0f; }
                        if (bits == 24) { int32_t v = p[0] | (p[1] << 8) | ((signed char)p[2] << 16); return v / 8388608.0f; }
                        if (bits == 32) { int32_t v; memcpy(&v, p, 4); return (float)(v / 2147483648.0); }
                    }
                    return 0.0f;
                };
                if (ch <= 1) { l = r = readOne(0); }
                else { l = readOne(0); r = readOne(1); }
            }
            if (!havePrev) { prevL = l; prevR = r; havePrev = true; phase = 0.0; continue; }
            while (phase < 1.0) {
                float a = (float)phase;
                out.push_back(prevL + (l - prevL) * a);
                out.push_back(prevR + (r - prevR) * a);
                phase += step;
            }
            phase -= 1.0;
            prevL = l; prevR = r;
        }
    }
};

struct AudioMixer::Impl {
    CaptureChannel sys;
    CaptureChannel mic;
    bool running = false;

    static void Worker(CaptureChannel* c) {
        HRESULT hrInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool needUninit = SUCCEEDED(hrInit);
        c->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        auto finish = [&](bool ok, const std::wstring& msg) {
            c->error = msg;
            c->running = ok;
            SetEvent(c->readyEvent);
            if (needUninit) CoUninitialize();
        };
        ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (FAILED(hr)) { finish(false, L"无法初始化音频设备枚举器 (" + WFormat(L"0x%08X", (unsigned)hr) + L")"); return; }
        ComPtr<IMMDevice> device;
        EDataFlow flow = c->loopback ? eRender : eCapture;
        hr = enumerator->GetDefaultAudioEndpoint(flow, c->loopback ? eConsole : eCommunications, &device);
        if (FAILED(hr)) {
            if (!c->loopback) hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
        }
        if (FAILED(hr)) {
            finish(false, c->loopback ? L"未找到可用的系统音频输出设备（扬声器/耳机）" : L"未检测到可用的麦克风设备");
            return;
        }
        ComPtr<IAudioClient> client;
        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)client.GetAddressOf());
        if (FAILED(hr)) { finish(false, L"无法激活音频客户端 (" + WFormat(L"0x%08X", (unsigned)hr) + L")"); return; }
        WAVEFORMATEX* pwfx = nullptr;
        hr = client->GetMixFormat(&pwfx);
        if (FAILED(hr) || !pwfx) { finish(false, L"无法获取音频设备混音格式"); return; }
        DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_NOPERSIST;
        if (c->loopback) flags |= AUDCLNT_STREAMFLAGS_LOOPBACK;
        const REFERENCE_TIME bufDur = 2000000; // 200 ms
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufDur, 0, pwfx, nullptr);
        if (FAILED(hr)) {
            CoTaskMemFree(pwfx);
            finish(false, L"音频设备初始化失败 (" + WFormat(L"0x%08X", (unsigned)hr) + L")");
            return;
        }
        HANDLE audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ComPtr<IAudioCaptureClient> capture;
        hr = client->GetService(IID_PPV_ARGS(&capture));
        if (FAILED(hr) || !audioEvent) {
            if (audioEvent) CloseHandle(audioEvent);
            CoTaskMemFree(pwfx);
            finish(false, L"无法创建音频采集服务");
            return;
        }
        hr = client->SetEventHandle(audioEvent);
        if (FAILED(hr)) { CloseHandle(audioEvent); CoTaskMemFree(pwfx); finish(false, L"无法绑定音频事件"); return; }
        c->step = (double)pwfx->nSamplesPerSec / (double)kOutRate;
        hr = client->Start();
        if (FAILED(hr)) { CloseHandle(audioEvent); CoTaskMemFree(pwfx); finish(false, L"无法启动音频采集 (" + WFormat(L"0x%08X", (unsigned)hr) + L")"); return; }
        c->running = true;
        SetEvent(c->readyEvent);
        std::vector<float> scratch;
        while (true) {
            HANDLE waits[2] = { c->stopEvent, audioEvent };
            DWORD w = WaitForMultipleObjects(2, waits, FALSE, 1000);
            if (w == WAIT_OBJECT_0) break;
            if (w == WAIT_TIMEOUT) continue;
            if (w != WAIT_OBJECT_0 + 1) break;
            UINT32 packet = 0;
            while (SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0) {
                BYTE* data = nullptr; UINT32 frames = 0; DWORD rflags = 0;
                hr = capture->GetBuffer(&data, &frames, &rflags, nullptr, nullptr);
                if (FAILED(hr)) break;
                bool silent = (rflags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                scratch.clear();
                scratch.reserve((size_t)(frames / c->step + 4) * 2);
                c->ConvertPacket(data, frames, pwfx, silent, scratch);
                capture->ReleaseBuffer(frames);
                if (!scratch.empty()) c->PushFrames(scratch.data(), scratch.size() / 2);
            }
        }
        client->Stop();
        c->running = false;
        CloseHandle(audioEvent);
        CoTaskMemFree(pwfx);
        capture.Reset(); client.Reset(); device.Reset(); enumerator.Reset();
        if (needUninit) CoUninitialize();
    }

    bool StartOne(CaptureChannel& c, bool loopback, std::wstring& err) {
        c.loopback = loopback;
        c.error.clear();
        if (!c.readyEvent) c.readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        ResetEvent(c.readyEvent);
        c.thread = std::thread(Worker, &c);
        WaitForSingleObject(c.readyEvent, 8000);
        if (!c.running.load()) {
            DWORD w = WaitForSingleObject(c.thread.native_handle(), 0);
            if (w != WAIT_OBJECT_0) {
                // Worker still blocked (rare). Ask it to stop.
                if (c.stopEvent) SetEvent(c.stopEvent);
            }
            if (c.thread.joinable()) c.thread.join();
            err = c.error.empty() ? L"音频设备启动超时" : c.error;
            return false;
        }
        return true;
    }

    void StopOne(CaptureChannel& c) {
        if (c.thread.joinable()) {
            if (c.stopEvent) SetEvent(c.stopEvent);
            c.thread.join();
        }
        c.running = false;
        std::lock_guard<std::mutex> lk(c.mtx);
        c.ring.clear();
    }
};

AudioMixer::AudioMixer() : impl(new Impl()) {}
AudioMixer::~AudioMixer() { Stop(); }

bool AudioMixer::Start(bool systemAudio, bool microphone, std::wstring& err) {
    Stop();
    err.clear();
    if (!systemAudio && !microphone) return true;
    if (systemAudio) {
        if (!impl->StartOne(impl->sys, true, err)) { Stop(); return false; }
    }
    if (microphone) {
        std::wstring e2;
        if (!impl->StartOne(impl->mic, false, e2)) { Stop(); err = e2; return false; }
    }
    impl->running = true;
    return true;
}

void AudioMixer::Stop() {
    impl->running = false;
    impl->StopOne(impl->sys);
    impl->StopOne(impl->mic);
}

bool AudioMixer::IsRunning() const { return impl->running; }
bool AudioMixer::HasSystem() const { return impl->sys.running.load(); }
bool AudioMixer::HasMicrophone() const { return impl->mic.running.load(); }
size_t AudioMixer::SystemBufferedFrames() const { return impl->sys.BufferedFrames(); }
size_t AudioMixer::MicBufferedFrames() const { return impl->mic.BufferedFrames(); }

void AudioMixer::ClearPending() {
    { std::lock_guard<std::mutex> lk(impl->sys.mtx); impl->sys.ring.clear(); }
    { std::lock_guard<std::mutex> lk(impl->mic.mtx); impl->mic.ring.clear(); }
}

void AudioMixer::ReadS16(int16_t* dst, size_t frames) {
    size_t sysAvail = impl->sys.running.load() ? impl->sys.BufferedFrames() : 0;
    size_t micAvail = impl->mic.running.load() ? impl->mic.BufferedFrames() : 0;
    size_t takeSys = std::min(frames, sysAvail);
    size_t takeMic = std::min(frames, micAvail);
    static thread_local std::vector<float> sysBuf, micBuf;
    sysBuf.assign(takeSys * 2, 0.0f);
    micBuf.assign(takeMic * 2, 0.0f);
    if (takeSys) { std::lock_guard<std::mutex> lk(impl->sys.mtx); for (size_t i = 0; i < takeSys * 2; ++i) { sysBuf[i] = impl->sys.ring.front(); impl->sys.ring.pop_front(); } }
    if (takeMic) { std::lock_guard<std::mutex> lk(impl->mic.mtx); for (size_t i = 0; i < takeMic * 2; ++i) { micBuf[i] = impl->mic.ring.front(); impl->mic.ring.pop_front(); } }
    for (size_t i = 0; i < frames; ++i) {
        float l = 0, r = 0;
        if (i < takeSys) { l += sysBuf[i * 2]; r += sysBuf[i * 2 + 1]; }
        if (i < takeMic) { l += micBuf[i * 2]; r += micBuf[i * 2 + 1]; }
        l = std::max(-1.0f, std::min(1.0f, l));
        r = std::max(-1.0f, std::min(1.0f, r));
        dst[i * 2] = (int16_t)lrintf(l * 32767.0f);
        dst[i * 2 + 1] = (int16_t)lrintf(r * 32767.0f);
    }
}
