#include "child_process.h"

bool ChildProcess::Start(const std::wstring& cmdLine, HANDLE hStdIn, HANDLE hStdOut, HANDLE hStdErr,
                         const wchar_t* cwd, DWORD extraFlags) {
    Close();
    std::wstring cmd = cmdLine;
    cmd.reserve(cmd.size() + 32);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = hStdIn;
    si.hStdOutput = hStdOut;
    si.hStdError = hStdErr;
    PROCESS_INFORMATION pi{};
    DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | extraFlags;
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, flags, nullptr, cwd, &si, &pi);
    if (!ok) return false;
    hProcess = pi.hProcess;
    pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    return true;
}

bool ChildProcess::Running() const {
    if (!hProcess) return false;
    return WaitForSingleObject(hProcess, 0) == WAIT_TIMEOUT;
}

bool ChildProcess::Wait(DWORD timeoutMs) {
    if (!hProcess) return true;
    return WaitForSingleObject(hProcess, timeoutMs) == WAIT_OBJECT_0;
}

DWORD ChildProcess::ExitCode() const {
    DWORD code = (DWORD)-1;
    if (hProcess) GetExitCodeProcess(hProcess, &code);
    return code;
}

void ChildProcess::Terminate(UINT code) {
    if (hProcess) TerminateProcess(hProcess, code);
}

void ChildProcess::Close() {
    if (hProcess) { CloseHandle(hProcess); hProcess = nullptr; }
    pid = 0;
}

HANDLE OpenInheritableLogFile(const std::wstring& path, bool forWrite) {
    SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
    DWORD disp = forWrite ? CREATE_ALWAYS : OPEN_EXISTING;
    DWORD access = forWrite ? (GENERIC_WRITE | GENERIC_READ) : GENERIC_READ;
    return CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa, disp, FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool WriteAllHandle(HANDLE h, const void* data, size_t bytes) {
    const unsigned char* p = (const unsigned char*)data;
    size_t left = bytes;
    while (left > 0) {
        DWORD chunk = (DWORD)std::min<size_t>(left, 1u << 20);
        DWORD wr = 0;
        if (!WriteFile(h, p, chunk, &wr, nullptr) || wr == 0) return false;
        p += wr; left -= wr;
    }
    return true;
}
