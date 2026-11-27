#include "injector.h"

#include <Windows.h>
#include <tlhelp32.h>

#include <cwchar>

#include "api_resolver.h"
#include "diag_log.h"

using namespace rpc::api;

namespace {

typedef HANDLE(WINAPI* CreateToolhelp32SnapshotFn)(DWORD, DWORD);
typedef BOOL(WINAPI* Process32FirstWFn)(HANDLE, LPPROCESSENTRY32W);
typedef BOOL(WINAPI* Process32NextWFn)(HANDLE, LPPROCESSENTRY32W);
typedef BOOL(WINAPI* CloseHandleFn)(HANDLE);
typedef HANDLE(WINAPI* OpenProcessFn)(DWORD, BOOL, DWORD);
typedef LPVOID(WINAPI* VirtualAllocExFn)(HANDLE, LPVOID, SIZE_T, DWORD, DWORD);
typedef BOOL(WINAPI* VirtualFreeExFn)(HANDLE, LPVOID, SIZE_T, DWORD);
typedef BOOL(WINAPI* WriteProcessMemoryFn)(HANDLE, LPVOID, LPCVOID, SIZE_T, SIZE_T*);
typedef HANDLE(WINAPI* CreateRemoteThreadFn)(
    HANDLE,
    LPSECURITY_ATTRIBUTES,
    SIZE_T,
    LPTHREAD_START_ROUTINE,
    LPVOID,
    DWORD,
    LPDWORD);
typedef DWORD(WINAPI* WaitForSingleObjectFn)(HANDLE, DWORD);
typedef HMODULE(WINAPI* LoadLibraryWFn)(LPCWSTR);

// The exact rights the remote-thread sequence needs, nothing more:
//   VirtualAllocEx / VirtualFreeEx  -> PROCESS_VM_OPERATION
//   WriteProcessMemory              -> PROCESS_VM_WRITE (+ VM_OPERATION)
//   CreateRemoteThread              -> PROCESS_CREATE_THREAD
// PROCESS_VM_READ, PROCESS_QUERY_INFORMATION and PROCESS_ALL_ACCESS are
// deliberately absent: they add no capability to this sequence and are the
// rights that turn a same-user, same-integrity target into an access-denied
// failure once a Windows 11 process is protected or sits one level higher.
constexpr DWORD kInjectionAccess =
    PROCESS_CREATE_THREAD | PROCESS_VM_OPERATION | PROCESS_VM_WRITE;

void SetLastErrorValue(DWORD* lastError, DWORD value) {
    if (lastError != nullptr) {
        *lastError = value;
    }
}

DWORD GetProcessIdByName(const wchar_t* processName, bool* isCurrentProcess) {
    const auto createSnapshot =
        Resolve<CreateToolhelp32SnapshotFn>(H_CreateToolhelp32Snapshot);
    const auto processFirst =
        Resolve<Process32FirstWFn>(H_Process32FirstW);
    const auto processNext =
        Resolve<Process32NextWFn>(H_Process32NextW);
    const auto closeHandle =
        Resolve<CloseHandleFn>(H_CloseHandle);
    const auto getCurrentProcessId =
        Resolve<decltype(&GetCurrentProcessId)>(H_GetCurrentProcessId);

    if (isCurrentProcess != nullptr) {
        *isCurrentProcess = false;
    }

    if (createSnapshot == nullptr ||
        processFirst == nullptr ||
        processNext == nullptr ||
        closeHandle == nullptr ||
        getCurrentProcessId == nullptr) {
        return 0;
    }

    DWORD currentProcessId = getCurrentProcessId();
    DWORD processId = 0;
    HANDLE snapshot = createSnapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }

    PROCESSENTRY32W processEntry{};
    processEntry.dwSize = sizeof(processEntry);

    if (processFirst(snapshot, &processEntry)) {
        do {
            if (_wcsicmp(processEntry.szExeFile, processName) != 0) {
                continue;
            }

            // Self wins: the loader and the injection target share the image
            // name, and a leftover instance (for example an elevated one from
            // a previous run) must never become the target. Picking that one
            // produced the "Access denied while opening the target process"
            // failure on every re-run.
            if (processEntry.th32ProcessID == currentProcessId) {
                processId = currentProcessId;
                if (isCurrentProcess != nullptr) {
                    *isCurrentProcess = true;
                }
                break;
            }
        } while (processNext(snapshot, &processEntry));
    }

    closeHandle(snapshot);
    return processId;
}

}  // namespace

InjectionStatus InjectLibraryIntoProcess(
    const wchar_t* processName,
    DWORD explicitProcessId,
    const wchar_t* dllPath,
    const RpcClientConfig& clientConfig,
    DWORD* lastError,
    bool selfOnly) {
    SetLastErrorValue(lastError, ERROR_SUCCESS);

    const auto getCurrentProcessId =
        Resolve<decltype(&GetCurrentProcessId)>(H_GetCurrentProcessId);
    const auto getCurrentProcess =
        Resolve<decltype(&GetCurrentProcess)>(H_GetCurrentProcess);
    const auto getLastError =
        Resolve<decltype(&GetLastError)>(H_GetLastError);
    if (getCurrentProcessId == nullptr ||
        getCurrentProcess == nullptr ||
        getLastError == nullptr) {
        SetLastErrorValue(lastError, ERROR_PROC_NOT_FOUND);
        return InjectionStatus::OpenProcessFailed;
    }

    const DWORD currentProcessId = getCurrentProcessId();

    bool injectedIntoCurrentProcess = selfOnly;
    const DWORD processId = selfOnly
        ? currentProcessId
        : explicitProcessId != 0
            ? explicitProcessId
            : GetProcessIdByName(
                processName,
                &injectedIntoCurrentProcess);
    if (!selfOnly) {
        injectedIntoCurrentProcess = processId == currentProcessId;
    }
    DEBUG_LOG(
        "stage=inject_lookup target=",
        selfOnly
            ? "<self>"
            : explicitProcessId != 0
                ? "<pid>"
                : rpc::diagnostics::Narrow(processName),
        " pid=",
        processId,
        " self=",
        injectedIntoCurrentProcess ? 1 : 0,
        '\n');
    if (processId == 0) {
        SetLastErrorValue(lastError, ERROR_NOT_FOUND);
        return InjectionStatus::TargetNotFound;
    }

    RpcClientConfigPublisher configPublisher;
    if (!configPublisher.Publish(processId, clientConfig)) {
        SetLastErrorValue(lastError, getLastError());
        DEBUG_ERROR(
            "stage=inject_config result=failed pid=",
            processId,
            '\n');
        return InjectionStatus::ConfigurationFailed;
    }

    const auto openProcess = Resolve<OpenProcessFn>(H_OpenProcess);
    const auto virtualAllocEx =
        Resolve<VirtualAllocExFn>(H_VirtualAllocEx);
    const auto virtualFreeEx =
        Resolve<VirtualFreeExFn>(H_VirtualFreeEx);
    const auto writeProcessMemory =
        Resolve<WriteProcessMemoryFn>(H_WriteProcessMemory);
    const auto createRemoteThread =
        Resolve<CreateRemoteThreadFn>(H_CreateRemoteThread);
    const auto waitForSingleObject =
        Resolve<WaitForSingleObjectFn>(H_WaitForSingleObject);
    const auto closeHandle = Resolve<CloseHandleFn>(H_CloseHandle);
    const auto loadLibraryW = Resolve<LoadLibraryWFn>(H_LoadLibraryW);

    if (openProcess == nullptr ||
        virtualAllocEx == nullptr ||
        writeProcessMemory == nullptr ||
        createRemoteThread == nullptr ||
        waitForSingleObject == nullptr ||
        closeHandle == nullptr ||
        loadLibraryW == nullptr) {
        SetLastErrorValue(lastError, ERROR_PROC_NOT_FOUND);
        return InjectionStatus::OpenProcessFailed;
    }

    // Self-injection never needs OpenProcess: the current-process pseudo
    // handle carries every right, so a standard user token can always inject
    // into the loader itself. Only a separate target goes through OpenProcess
    // with the minimal access mask.
    const bool selfInjection = processId == currentProcessId;
    HANDLE processHandle = selfInjection ? getCurrentProcess() : nullptr;
    if (!selfInjection || processHandle == nullptr) {
        processHandle = openProcess(kInjectionAccess, FALSE, processId);
    }
    if (processHandle == nullptr) {
        const DWORD error = getLastError();
        SetLastErrorValue(lastError, error);
        DEBUG_ERROR(
            "stage=inject_open result=failed pid=",
            processId,
            " error=",
            error,
            '\n');
        return error == ERROR_ACCESS_DENIED
            ? InjectionStatus::AccessDenied
            : InjectionStatus::OpenProcessFailed;
    }

    const auto releaseProcess = [&]() {
        if (!selfInjection) {
            closeHandle(processHandle);
        }
    };

    const SIZE_T pathLength = (std::wcslen(dllPath) + 1) * sizeof(wchar_t);
    LPVOID remotePath = virtualAllocEx(
        processHandle,
        nullptr,
        pathLength,
        MEM_COMMIT | MEM_RESERVE,
        PAGE_READWRITE);
    if (remotePath == nullptr) {
        const DWORD error = getLastError();
        SetLastErrorValue(lastError, error);
        releaseProcess();
        DEBUG_ERROR(
            "stage=inject_alloc result=failed error=",
            error,
            '\n');
        return InjectionStatus::AllocationFailed;
    }

    if (!writeProcessMemory(
            processHandle,
            remotePath,
            dllPath,
            pathLength,
            nullptr)) {
        const DWORD error = getLastError();
        SetLastErrorValue(lastError, error);
        if (virtualFreeEx != nullptr) {
            virtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
        }
        releaseProcess();
        DEBUG_ERROR(
            "stage=inject_write result=failed error=",
            error,
            '\n');
        return InjectionStatus::WriteFailed;
    }

    HANDLE threadHandle = createRemoteThread(
        processHandle,
        nullptr,
        0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(loadLibraryW),
        remotePath,
        0,
        nullptr);
    if (threadHandle == nullptr) {
        const DWORD error = getLastError();
        SetLastErrorValue(lastError, error);
        if (virtualFreeEx != nullptr) {
            virtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
        }
        releaseProcess();
        DEBUG_ERROR(
            "stage=inject_thread result=failed error=",
            error,
            '\n');
        return InjectionStatus::ThreadFailed;
    }

    const DWORD waitResult = waitForSingleObject(threadHandle, INFINITE);
    if (waitResult == WAIT_FAILED) {
        SetLastErrorValue(lastError, getLastError());
    }

    closeHandle(threadHandle);
    if (virtualFreeEx != nullptr) {
        virtualFreeEx(processHandle, remotePath, 0, MEM_RELEASE);
    }
    releaseProcess();

    if (waitResult == WAIT_FAILED) {
        return InjectionStatus::ThreadFailed;
    }

    DEBUG_LOG("stage=inject_thread result=done pid=", processId, '\n');
    return InjectionStatus::Success;
}
