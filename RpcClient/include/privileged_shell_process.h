#pragma once

#include <Windows.h>

#include <atomic>
#include <string>
#include <string_view>

#include "terminal_size.h"

class ShellProcessLauncher;

enum class ShellReadResult {
    Data,
    NoData,
    Closed,
    Error,
};

class PrivilegedShellProcess {
public:
    ~PrivilegedShellProcess();

    PrivilegedShellProcess(const PrivilegedShellProcess&) = delete;
    PrivilegedShellProcess& operator=(const PrivilegedShellProcess&) = delete;

    explicit PrivilegedShellProcess(ShellProcessLauncher& launcher);

    bool Start();
    void Stop();
    bool IsRunning(DWORD* exitCode = nullptr) const;
    bool ExitCode(DWORD& exitCode) const;
    bool WriteLine(std::string_view text);
    bool Resize(TerminalSize size);
    bool Interrupt();
    ShellReadResult Read(std::string& bytes, DWORD maximumBytes);
    DWORD LastErrorValue() const;

private:
    void Reset();
    bool WriteFrame(std::string_view frame);

    HANDLE stdinRead_ = NULL;
    HANDLE stdinWrite_ = NULL;
    HANDLE stdoutRead_ = NULL;
    HANDLE stdoutWrite_ = NULL;
    PROCESS_INFORMATION processInfo_{};
    SRWLOCK stdinLock_{};
    std::atomic<DWORD> lastError_{ERROR_SUCCESS};
    ShellProcessLauncher& launcher_;
};
