#pragma once

#include <Windows.h>

enum class ShellLaunchMode {
    CurrentToken,
    ElevatedToken,
};

struct ShellLaunchSpec {
    const wchar_t* application = nullptr;
    wchar_t* commandLine = nullptr;
    STARTUPINFOW* startupInfo = nullptr;
    PROCESS_INFORMATION* processInfo = nullptr;
    DWORD creationFlags = CREATE_UNICODE_ENVIRONMENT;
};

struct ShellLaunchResult {
    bool succeeded = false;
    DWORD win32Error = ERROR_SUCCESS;
    ShellLaunchMode mode = ShellLaunchMode::CurrentToken;
};

class ShellProcessLauncher {
public:
    virtual ~ShellProcessLauncher() = default;
    virtual ShellLaunchResult Launch(const ShellLaunchSpec& spec) = 0;
};
