#pragma once

#include <Windows.h>

#include <string>
#include <string_view>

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
    bool Interrupt();
    ShellReadResult Read(std::string& bytes, DWORD maximumBytes);
    DWORD LastErrorValue() const;

private:
    void Reset();

    HANDLE stdinRead_ = NULL;
    HANDLE stdinWrite_ = NULL;
    HANDLE stdoutRead_ = NULL;
    HANDLE stdoutWrite_ = NULL;
    PROCESS_INFORMATION processInfo_{};
    HPCON pseudoConsole_ = nullptr;
    SRWLOCK stdinLock_{};
    DWORD lastError_ = ERROR_SUCCESS;
    ShellProcessLauncher& launcher_;
};
