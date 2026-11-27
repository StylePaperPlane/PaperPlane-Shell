#pragma once

#include <Windows.h>

#include "rpc_client_config.h"

enum class InjectionStatus {
    Success,
    TargetNotFound,
    ConfigurationFailed,
    AccessDenied,
    OpenProcessFailed,
    AllocationFailed,
    WriteFailed,
    ThreadFailed,
};

InjectionStatus InjectLibraryIntoProcess(
    const wchar_t* processName,
    DWORD processId,
    const wchar_t* dllPath,
    const RpcClientConfig& clientConfig,
    DWORD* lastError = nullptr,
    bool selfOnly = false);
