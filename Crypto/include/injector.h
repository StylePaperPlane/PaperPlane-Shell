#pragma once

#include <Windows.h>

enum class InjectionStatus {
    Success,
    TargetNotFound,
    AccessDenied,
    OpenProcessFailed,
    AllocationFailed,
    WriteFailed,
    ThreadFailed,
};

InjectionStatus InjectLibraryIntoProcess(
    const wchar_t* processName,
    const wchar_t* dllPath,
    DWORD* lastError = nullptr,
    bool selfOnly = false);
