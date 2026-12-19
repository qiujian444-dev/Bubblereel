#pragma once
#include "common.h"

struct ChildProcess {
    HANDLE hProcess = nullptr;
    DWORD pid = 0;

    bool Start(const std::wstring& cmdLine, HANDLE hStdIn, HANDLE hStdOut, HANDLE hStdErr,
               const wchar_t* cwd = nullptr, DWORD extraFlags = 0);
    bool Running() const;
    bool Wait(DWORD timeoutMs);
    DWORD ExitCode() const;
    void Terminate(UINT code = 1);
    void Close();
    ~ChildProcess() { Close(); }
};

HANDLE OpenInheritableLogFile(const std::wstring& path, bool forWrite);
bool WriteAllHandle(HANDLE h, const void* data, size_t bytes);
