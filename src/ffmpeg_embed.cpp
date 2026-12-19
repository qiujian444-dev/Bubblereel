#include "ffmpeg_embed.h"
#include "payload_info.h"
#include "child_process.h"
#include <vector>

extern "C" {
#include "third_party/lzma/LzmaDec.h"
}

static void* DFY_SzAlloc(ISzAllocPtr, size_t size) { return malloc(size); }
static void DFY_SzFree(ISzAllocPtr, void* address) { free(address); }
static const ISzAlloc g_LzmaAlloc = { DFY_SzAlloc, DFY_SzFree };

std::wstring EmbeddedFFmpegVersion() { return FFMPEG_VERSION; }

static bool LooksLikeExe(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return false;
    if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    ULARGE_INTEGER sz; sz.HighPart = d.nFileSizeHigh; sz.LowPart = d.nFileSizeLow;
    if (sz.QuadPart < 1024 * 1024) return false;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    unsigned char mz[2] = { 0, 0 }; DWORD rd = 0;
    ReadFile(h, mz, 2, &rd, nullptr); CloseHandle(h);
    return rd == 2 && mz[0] == 'M' && mz[1] == 'Z';
}

static bool IsPayloadCacheValid(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA d{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) return false;
    ULARGE_INTEGER sz; sz.HighPart = d.nFileSizeHigh; sz.LowPart = d.nFileSizeLow;
    if (sz.QuadPart != FFMPEG_BIN_SIZE) return false;
    return LooksLikeExe(path);
}

static std::wstring EngineDir() {
    std::wstring d = JoinPath(JoinPath(GetLocalAppDataDir(), L"DaFeiYuRecorder"), L"engine");
    EnsureDirectory(d);
    return d;
}

static std::wstring EngineCachePath() {
    return JoinPath(EngineDir(), WFormat(L"ffmpeg-%s.exe", FFMPEG_VERSION));
}

static bool ExtractEmbedded(std::wstring& cachePath, std::wstring& err, const std::function<void(const std::wstring&)>& onStatus) {
    if (onStatus) onStatus(L"首次使用：正在释放内置编码引擎…");
    HRSRC hrs = FindResourceW(nullptr, MAKEINTRESOURCEW(301), RT_RCDATA);
    if (!hrs) { err = L"内置编码引擎资源缺失（资源 ID 301）"; return false; }
    DWORD rsize = SizeofResource(nullptr, hrs);
    HGLOBAL hglob = LoadResource(nullptr, hrs);
    const unsigned char* src = hglob ? (const unsigned char*)LockResource(hglob) : nullptr;
    if (!src || rsize != FFMPEG_PAYLOAD_SIZE) {
        err = WFormat(L"内置编码引擎数据损坏（资源 %u 字节，期望 %llu 字节）", rsize, (unsigned long long)FFMPEG_PAYLOAD_SIZE);
        return false;
    }
    std::vector<unsigned char> out;
    try { out.resize((size_t)FFMPEG_BIN_SIZE); } catch (...) { err = L"内存不足，无法释放编码引擎"; return false; }
    unsigned char props[LZMA_PROPS_SIZE] = { 0x5D, 0x00, 0x00, 0x00, 0x04 };
    SizeT destLen = (SizeT)out.size();
    SizeT srcLen = (SizeT)rsize;
    ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
    SRes res = LzmaDecode(out.data(), &destLen, src, &srcLen, props, LZMA_PROPS_SIZE, LZMA_FINISH_END, &status, &g_LzmaAlloc);
    if (res != SZ_OK || destLen != FFMPEG_BIN_SIZE || (status != LZMA_STATUS_FINISHED_WITH_MARK && status != LZMA_STATUS_MAYBE_FINISHED_WITHOUT_MARK)) {
        err = WFormat(L"内置编码引擎解压失败（code=%d status=%d）", (int)res, (int)status);
        return false;
    }
    std::wstring dir = DirNameOf(cachePath);
    EnsureDirectory(dir);
    std::wstring tmp = cachePath + WFormat(L".tmp%d", (int)GetCurrentProcessId());
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        err = WFormat(L"无法写入编码引擎缓存：%s", GetLastErrorText(GetLastError()));
        return false;
    }
    if (onStatus) onStatus(L"首次使用：正在释放内置编码引擎…");
    bool wok = WriteAllHandle(h, out.data(), out.size());
    FlushFileBuffers(h);
    CloseHandle(h);
    if (!wok) { DeleteFileW(tmp.c_str()); err = L"写入编码引擎缓存失败（磁盘空间不足？）"; return false; }
    if (!MoveFileExW(tmp.c_str(), cachePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD e = GetLastError();
        // Another instance may have extracted it concurrently, or it is in use by a running encoder.
        if (IsPayloadCacheValid(cachePath)) { DeleteFileW(tmp.c_str()); return true; }
        DeleteFileW(tmp.c_str());
        err = WFormat(L"无法保存编码引擎缓存：%s", GetLastErrorText(e));
        return false;
    }
    if (!IsPayloadCacheValid(cachePath)) { err = L"编码引擎缓存校验失败"; return false; }
    return true;
}

bool EnsureFFmpeg(std::wstring& outPath, std::wstring& err, const std::function<void(const std::wstring&)>& onStatus) {
    outPath.clear(); err.clear();
    // 1. explicit environment override (portable / testing)
    wchar_t envBuf[4096];
    DWORD en = GetEnvironmentVariableW(L"DFYREC_FFMPEG", envBuf, 4096);
    if (en > 0 && en < 4096) {
        std::wstring envPath(envBuf, en);
        if (LooksLikeExe(envPath)) { outPath = envPath; return true; }
    }
    // 2. portable override: ffmpeg.exe beside the green exe
    std::wstring sibling = JoinPath(GetModuleDir(), L"ffmpeg.exe");
    if (LooksLikeExe(sibling)) { outPath = sibling; return true; }
    // 3. cache
    std::wstring cache = EngineCachePath();
    if (IsPayloadCacheValid(cache)) { outPath = cache; return true; }
    // 4. extract embedded payload
    if (!ExtractEmbedded(cache, err, onStatus)) return false;
    outPath = cache;
    return true;
}
