#pragma once
#include "common.h"
#include <functional>

// Resolves a usable ffmpeg.exe. Order: env DFYREC_FFMPEG -> ffmpeg.exe beside our exe ->
// verified cached extraction -> decompress the embedded LZMA payload (resource RCDATA 301).
bool EnsureFFmpeg(std::wstring& outPath, std::wstring& err, const std::function<void(const std::wstring&)>& onStatus = {});

// Returns the embedded engine version string, e.g. L"9.1-essentials".
std::wstring EmbeddedFFmpegVersion();
