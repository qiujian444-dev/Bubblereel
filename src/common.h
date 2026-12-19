#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <mmsystem.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <string>
#include <vector>
#include <atomic>
#include <thread>
#include <mutex>
#include <functional>
#include <memory>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <chrono>
#include <cstring>

// ---------- string helpers ----------
std::wstring Utf8ToWide(const std::string& s);
std::string WideToUtf8(const std::wstring& s);
std::wstring WFormat(const wchar_t* fmt, ...);
std::wstring TrimWs(const std::wstring& s);
std::wstring ToLowerAscii(std::wstring s);
bool StartsWithI(const std::wstring& s, const std::wstring& prefix);
bool EndsWithI(const std::wstring& s, const std::wstring& suffix);
std::wstring EllipsizeText(const std::wstring& s, size_t maxChars);

// ---------- path helpers ----------
std::wstring GetModuleFilePath();
std::wstring GetModuleDir();
std::wstring GetExeName();
std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
std::wstring FileNameOf(const std::wstring& path);
std::wstring StemOf(const std::wstring& path);
std::wstring DirNameOf(const std::wstring& path);
std::wstring GetEnvW(const wchar_t* name);
bool EnsureDirectory(const std::wstring& dir);
bool FileExists(const std::wstring& path);
uint64_t GetFileSizeU64(const std::wstring& path);
bool IsDirectoryWritable(const std::wstring& dir);
std::wstring GetLocalAppDataDir();
std::wstring GetVideosDir();
std::wstring SanitizeFileName(const std::wstring& s);
std::wstring MakeUniquePath(const std::wstring& desired);

// ---------- misc ----------
int64_t NowSteadyNs();
int64_t NowSteadyMs();
std::wstring FormatClock(uint64_t ms);       // MM:SS or HH:MM:SS
std::wstring FormatBytes(uint64_t bytes);    // e.g. 12.3 MB
std::wstring FormatFileTimeForName(const SYSTEMTIME& st);
std::wstring TailOfFileUtf8(const std::wstring& path, size_t maxBytes);
std::wstring QuoteArg(const std::wstring& arg);
std::wstring BuildCommandLine(const std::wstring& exe, const std::vector<std::wstring>& args);
std::wstring PrefixCommandWithExe(const std::wstring& cmdLine, const std::wstring& exePath);
std::wstring GetLastErrorText(DWORD err);
std::wstring EscapeIniValue(const std::wstring& s);

// Raises the system timer resolution to 1 ms for accurate frame pacing.
struct TimeBeginPeriodGuard {
    UINT period;
    explicit TimeBeginPeriodGuard(UINT ms = 1) : period(ms) { timeBeginPeriod(period); }
    ~TimeBeginPeriodGuard() { timeEndPeriod(period); }
    TimeBeginPeriodGuard(const TimeBeginPeriodGuard&) = delete;
    TimeBeginPeriodGuard& operator=(const TimeBeginPeriodGuard&) = delete;
};

