#pragma once
#include "common.h"

enum class RecMode : int { Window = 0, Region = 1, Fullscreen = 2 };
enum class VideoFormat : int { MP4 = 0, MKV = 1, MOV = 2, WebM = 3, AVI = 4 };

struct Region { int x = 0, y = 0, w = 0, h = 0; bool valid = false; };

struct FormatInfo {
    VideoFormat format;
    const wchar_t* id;      // ffmpeg name / extension
    const wchar_t* label;   // UI label
    const wchar_t* desc;    // codec summary
    bool supportsAudio;
};

const FormatInfo& GetFormatInfo(VideoFormat f);
int FormatCount();

extern const wchar_t* const kRecQualityNames[4];
extern const wchar_t* const kRecQualityHints[4];
extern const int kFpsOptions[4];

struct Config {
    int mode = (int)RecMode::Window;
    int format = (int)VideoFormat::MP4;
    int quality = 1;          // 0 original, 1 high(recommended), 2 standard, 3 small
    int fps = 30;
    int durationSec = 0;      // 0 = unlimited
    bool sysAudio = true;
    bool mic = false;
    std::wstring outDir;
    Region region;
    std::wstring toggleKey = L"F9";
    std::wstring pauseKey = L"F10";
};

struct HotkeySpec { UINT mods = 0; UINT vk = 0; bool valid = false; };

bool ParseHotkey(const std::wstring& text, HotkeySpec& out);
std::wstring FormatHotkey(UINT mods, UINT vk);
std::wstring CanonicalHotkey(const std::wstring& text);

std::wstring GetSettingsFilePath(bool createIfPossible);
Config LoadConfig();
bool SaveConfig(const Config& cfg);
void FillDefaultConfig(Config& cfg);
