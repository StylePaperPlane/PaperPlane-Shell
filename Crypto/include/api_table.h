#pragma once

#include <Windows.h>

constexpr DWORD HashDjb2(const char* value) {
    DWORD hash = 5381;
    while (*value != '\0') {
        hash = ((hash << 5) + hash) + static_cast<unsigned char>(*value);
        ++value;
    }
    return hash;
}

enum ApiHash : DWORD {
    H_CreateToolhelp32Snapshot = HashDjb2("CreateToolhelp32Snapshot"),
    H_Process32FirstW = HashDjb2("Process32FirstW"),
    H_Process32NextW = HashDjb2("Process32NextW"),
    H_CloseHandle = HashDjb2("CloseHandle"),
    H_OpenProcess = HashDjb2("OpenProcess"),
    H_VirtualAllocEx = HashDjb2("VirtualAllocEx"),
    H_VirtualFreeEx = HashDjb2("VirtualFreeEx"),
    H_WriteProcessMemory = HashDjb2("WriteProcessMemory"),
    H_CreateRemoteThread = HashDjb2("CreateRemoteThread"),
    H_WaitForSingleObject = HashDjb2("WaitForSingleObject"),
    H_LoadLibraryA = HashDjb2("LoadLibraryA"),
    H_LoadLibraryW = HashDjb2("LoadLibraryW"),
    H_GetProcAddress = HashDjb2("GetProcAddress"),
    H_GetModuleHandleW = HashDjb2("GetModuleHandleW"),
    H_GetModuleFileNameW = HashDjb2("GetModuleFileNameW"),
    H_GetCurrentProcess = HashDjb2("GetCurrentProcess"),
    H_GetSystemDirectoryW = HashDjb2("GetSystemDirectoryW"),
    H_GetWindowsDirectoryW = HashDjb2("GetWindowsDirectoryW"),
    H_CreateProcessW = HashDjb2("CreateProcessW"),
    H_WaitForDebugEvent = HashDjb2("WaitForDebugEvent"),
    H_ContinueDebugEvent = HashDjb2("ContinueDebugEvent"),
    H_TerminateProcess = HashDjb2("TerminateProcess"),
    H_CreateEventW = HashDjb2("CreateEventW"),
    H_InitializeProcThreadAttributeList = HashDjb2("InitializeProcThreadAttributeList"),
    H_UpdateProcThreadAttribute = HashDjb2("UpdateProcThreadAttribute"),
    H_DeleteProcThreadAttributeList = HashDjb2("DeleteProcThreadAttributeList"),
    H_Sleep = HashDjb2("Sleep"),
    H_GetProcessHeap = HashDjb2("GetProcessHeap"),
    H_HeapAlloc = HashDjb2("HeapAlloc"),
    H_HeapFree = HashDjb2("HeapFree"),
    H_LocalAlloc = HashDjb2("LocalAlloc"),
    H_LocalFree = HashDjb2("LocalFree"),
    H_GetLastError = HashDjb2("GetLastError"),

    H_OpenProcessToken = HashDjb2("OpenProcessToken"),
    H_GetTokenInformation = HashDjb2("GetTokenInformation"),
    H_RegOpenKeyExW = HashDjb2("RegOpenKeyExW"),
    H_RegQueryValueExW = HashDjb2("RegQueryValueExW"),
    H_RegSetValueExW = HashDjb2("RegSetValueExW"),
    H_RegDeleteValueW = HashDjb2("RegDeleteValueW"),
    H_RegCloseKey = HashDjb2("RegCloseKey"),
    H_CreateWellKnownSid = HashDjb2("CreateWellKnownSid"),

    H_SendMessageTimeoutW = HashDjb2("SendMessageTimeoutW"),

    H_CoInitializeEx = HashDjb2("CoInitializeEx"),
    H_CoUninitialize = HashDjb2("CoUninitialize"),
    H_CoGetObject = HashDjb2("CoGetObject"),
    H_CoCreateInstance = HashDjb2("CoCreateInstance"),

    H_SysAllocString = HashDjb2("SysAllocString"),
    H_SysFreeString = HashDjb2("SysFreeString"),

    H_RpcStringBindingComposeW = HashDjb2("RpcStringBindingComposeW"),
    H_RpcBindingFromStringBindingW = HashDjb2("RpcBindingFromStringBindingW"),
    H_RpcStringFreeW = HashDjb2("RpcStringFreeW"),
    H_RpcBindingFree = HashDjb2("RpcBindingFree"),
    H_RpcBindingSetAuthInfoExW = HashDjb2("RpcBindingSetAuthInfoExW"),
    H_RpcAsyncInitializeHandle = HashDjb2("RpcAsyncInitializeHandle"),
    H_RpcAsyncCompleteCall = HashDjb2("RpcAsyncCompleteCall"),

    H_NtQueryInformationProcess = HashDjb2("NtQueryInformationProcess"),
    H_NtRemoveProcessDebug = HashDjb2("NtRemoveProcessDebug"),
    H_NtDuplicateObject = HashDjb2("NtDuplicateObject"),
    H_DbgUiSetThreadDebugObject = HashDjb2("DbgUiSetThreadDebugObject"),
    H_RtlGetVersion = HashDjb2("RtlGetVersion"),
};

bool InitializeApiTable();
FARPROC LookupApi(ApiHash hash);

template <typename T>
T ResolveApi(ApiHash hash) {
    return reinterpret_cast<T>(LookupApi(hash));
}
