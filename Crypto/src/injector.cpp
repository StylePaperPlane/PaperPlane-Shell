#include "injector.h"

#include <Windows.h>
#include <tlhelp32.h>

#include <cstring>

#include "api_table.h"

namespace {

typedef HANDLE(WINAPI* CreateToolhelp32SnapshotFn)(DWORD, DWORD);
typedef BOOL(WINAPI* Process32FirstWFn)(HANDLE, LPPROCESSENTRY32W);
typedef BOOL(WINAPI* Process32NextWFn)(HANDLE, LPPROCESSENTRY32W);
typedef BOOL(WINAPI* CloseHandleFn)(HANDLE);
typedef HANDLE(WINAPI* OpenProcessFn)(DWORD, BOOL, DWORD);
typedef LPVOID(WINAPI* VirtualAllocExFn)(HANDLE, LPVOID, SIZE_T, DWORD, DWORD);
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
typedef HMODULE(WINAPI* LoadLibraryAFn)(LPCSTR);

DWORD GetProcessIdByName(const wchar_t* processName) {
    const auto createSnapshot = ResolveApi<CreateToolhelp32SnapshotFn>(H_CreateToolhelp32Snapshot);
    const auto processFirst = ResolveApi<Process32FirstWFn>(H_Process32FirstW);
    const auto processNext = ResolveApi<Process32NextWFn>(H_Process32NextW);
    const auto closeHandle = ResolveApi<CloseHandleFn>(H_CloseHandle);

    DWORD processId = 0;
    HANDLE snapshot = createSnapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }

    PROCESSENTRY32W processEntry{};
    processEntry.dwSize = sizeof(processEntry);

    if (processFirst(snapshot, &processEntry)) {
        do {
            if (_wcsicmp(processEntry.szExeFile, processName) == 0) {
                processId = processEntry.th32ProcessID;
                break;
            }
        } while (processNext(snapshot, &processEntry));
    }

    closeHandle(snapshot);
    return processId;
}

}  // namespace

bool InjectLibraryIntoProcess(const wchar_t* processName, const char* dllPath) {
    const DWORD processId = GetProcessIdByName(processName);
    if (processId == 0) {
        return false;
    }

    const auto openProcess = ResolveApi<OpenProcessFn>(H_OpenProcess);
    const auto virtualAllocEx = ResolveApi<VirtualAllocExFn>(H_VirtualAllocEx);
    const auto writeProcessMemory = ResolveApi<WriteProcessMemoryFn>(H_WriteProcessMemory);
    const auto createRemoteThread = ResolveApi<CreateRemoteThreadFn>(H_CreateRemoteThread);
    const auto waitForSingleObject = ResolveApi<WaitForSingleObjectFn>(H_WaitForSingleObject);
    const auto closeHandle = ResolveApi<CloseHandleFn>(H_CloseHandle);
    const auto loadLibraryA = ResolveApi<LoadLibraryAFn>(H_LoadLibraryA);

    HANDLE processHandle = openProcess(PROCESS_ALL_ACCESS, FALSE, processId);
    if (processHandle == NULL) {
        return false;
    }

    const SIZE_T pathLength = std::strlen(dllPath) + 1;
    LPVOID remotePath = virtualAllocEx(processHandle, NULL, pathLength, MEM_COMMIT, PAGE_READWRITE);
    if (remotePath == NULL) {
        closeHandle(processHandle);
        return false;
    }

    if (!writeProcessMemory(processHandle, remotePath, dllPath, pathLength, NULL)) {
        closeHandle(processHandle);
        return false;
    }

    HANDLE threadHandle = createRemoteThread(
        processHandle,
        NULL,
        0,
        reinterpret_cast<LPTHREAD_START_ROUTINE>(loadLibraryA),
        remotePath,
        0,
        NULL);
    if (threadHandle == NULL) {
        closeHandle(processHandle);
        return false;
    }

    waitForSingleObject(threadHandle, INFINITE);
    closeHandle(threadHandle);
    closeHandle(processHandle);
    return true;
}
