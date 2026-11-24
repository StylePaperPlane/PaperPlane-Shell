#include "pch.h"
#include "privileged_shell_process.h"

#include <algorithm>

#include "diag_log.h"
#include "shell_process_launcher.h"

namespace {

void CloseIfValid(HANDLE& handle) {
    if (handle != NULL) {
        CloseHandle(handle);
        handle = NULL;
    }
}

}  // namespace

PrivilegedShellProcess::PrivilegedShellProcess(
    ShellProcessLauncher& launcher)
    : launcher_(launcher) {}

PrivilegedShellProcess::~PrivilegedShellProcess() {
    Stop();
}

bool PrivilegedShellProcess::Start() {
    Stop();
    lastError_ = ERROR_SUCCESS;

    SECURITY_ATTRIBUTES securityAttributes{};
    securityAttributes.nLength = sizeof(securityAttributes);
    securityAttributes.bInheritHandle = TRUE;

    if (!CreatePipe(&stdoutRead_, &stdoutWrite_, &securityAttributes, 0)) {
        lastError_ = GetLastError();
        return false;
    }
    SetHandleInformation(stdoutRead_, HANDLE_FLAG_INHERIT, 0);

    if (!CreatePipe(&stdinRead_, &stdinWrite_, &securityAttributes, 0)) {
        lastError_ = GetLastError();
        Reset();
        return false;
    }
    SetHandleInformation(stdinWrite_, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    startupInfo.hStdError = stdoutWrite_;
    startupInfo.hStdOutput = stdoutWrite_;
    startupInfo.hStdInput = stdinRead_;
    startupInfo.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startupInfo.wShowWindow = SW_HIDE;
    startupInfo.lpDesktop = const_cast<LPWSTR>(L"Winsta0\\Default");

    WCHAR cmdLine[] = L"cmd.exe /Q";
    const ShellLaunchResult launch = launcher_.Launch({
        L"C:\\Windows\\System32\\cmd.exe",
        cmdLine,
        &startupInfo,
        &processInfo_});
    if (!launch.succeeded) {
        lastError_ = launch.win32Error;
        DEBUG_OUTPUT(
            "[AGENT] CreateProcess failed with error code: ",
            lastError_,
            '\n');
        Reset();
        return false;
    }

    CloseIfValid(stdoutWrite_);
    CloseIfValid(stdinRead_);
    CloseIfValid(processInfo_.hThread);
    return true;
}

bool PrivilegedShellProcess::IsRunning(DWORD* exitCode) const {
    if (processInfo_.hProcess == NULL) {
        return false;
    }
    const DWORD wait = WaitForSingleObject(processInfo_.hProcess, 0);
    if (wait == WAIT_TIMEOUT) {
        return true;
    }
    if (wait == WAIT_OBJECT_0 && exitCode != nullptr) {
        (void)GetExitCodeProcess(processInfo_.hProcess, exitCode);
    }
    return false;
}

bool PrivilegedShellProcess::ExitCode(DWORD& exitCode) const {
    if (processInfo_.hProcess == NULL) {
        return false;
    }
    return GetExitCodeProcess(processInfo_.hProcess, &exitCode) != FALSE;
}

bool PrivilegedShellProcess::WriteLine(std::string_view text) {
    AcquireSRWLockExclusive(&stdinLock_);
    if (stdinWrite_ == NULL) {
        ReleaseSRWLockExclusive(&stdinLock_);
        lastError_ = ERROR_BROKEN_PIPE;
        return false;
    }

    std::string line(text);
    line += "\r\n";
    std::size_t offset = 0;
    while (offset < line.size()) {
        DWORD written = 0;
        const DWORD remaining = static_cast<DWORD>(line.size() - offset);
        if (!WriteFile(
                stdinWrite_,
                line.data() + offset,
                remaining,
                &written,
                nullptr) ||
            written == 0) {
            lastError_ = GetLastError();
            ReleaseSRWLockExclusive(&stdinLock_);
            return false;
        }
        offset += written;
    }
    ReleaseSRWLockExclusive(&stdinLock_);
    return true;
}

ShellReadResult PrivilegedShellProcess::Read(
    std::string& bytes,
    DWORD maximumBytes) {
    if (stdoutRead_ == NULL) {
        lastError_ = ERROR_BROKEN_PIPE;
        return ShellReadResult::Closed;
    }

    DWORD available = 0;
    if (!PeekNamedPipe(
            stdoutRead_,
            nullptr,
            0,
            nullptr,
            &available,
            nullptr)) {
        lastError_ = GetLastError();
        return lastError_ == ERROR_BROKEN_PIPE
            ? ShellReadResult::Closed
            : ShellReadResult::Error;
    }
    if (available == 0) {
        return ShellReadResult::NoData;
    }

    const DWORD size = (std::min)(available, maximumBytes);
    std::string chunk(size, '\0');
    DWORD read = 0;
    if (!ReadFile(
            stdoutRead_,
            chunk.data(),
            size,
            &read,
            nullptr)) {
        lastError_ = GetLastError();
        return lastError_ == ERROR_BROKEN_PIPE
            ? ShellReadResult::Closed
            : ShellReadResult::Error;
    }
    chunk.resize(read);
    bytes.append(chunk);
    return read == 0 ? ShellReadResult::NoData : ShellReadResult::Data;
}

DWORD PrivilegedShellProcess::LastErrorValue() const {
    return lastError_;
}

void PrivilegedShellProcess::Stop() {
    if (processInfo_.hProcess != NULL) {
        TerminateProcess(processInfo_.hProcess, 0);
        WaitForSingleObject(processInfo_.hProcess, 2000);
    }
    Reset();
}

void PrivilegedShellProcess::Reset() {
    CloseIfValid(stdinWrite_);
    CloseIfValid(stdinRead_);
    CloseIfValid(stdoutRead_);
    CloseIfValid(stdoutWrite_);
    CloseIfValid(processInfo_.hProcess);
    CloseIfValid(processInfo_.hThread);
    ZeroMemory(&processInfo_, sizeof(processInfo_));
}
