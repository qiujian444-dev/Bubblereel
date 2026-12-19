#pragma once
#include "common.h"

// Captures system loopback and/or microphone through WASAPI in shared mode,
// converts to 48 kHz stereo float, resamples linearly and mixes to s16le stereo.
class AudioMixer {
public:
    AudioMixer();
    ~AudioMixer();
    AudioMixer(const AudioMixer&) = delete;
    AudioMixer& operator=(const AudioMixer&) = delete;

    // Starts capture threads. Returns false with a user-readable error if a requested source cannot be opened.
    bool Start(bool systemAudio, bool microphone, std::wstring& err);
    void Stop();
    bool IsRunning() const;

    // Fills exactly 'frames' stereo frames. Sources that underrun contribute silence.
    void ReadS16(int16_t* dst, size_t frames);
    // Drop captured but not yet encoded audio (start/preroll/pause gaps).
    void ClearPending();

    bool HasSystem() const;
    bool HasMicrophone() const;
    size_t SystemBufferedFrames() const;
    size_t MicBufferedFrames() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
