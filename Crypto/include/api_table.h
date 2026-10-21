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
    H_WriteProcessMemory = HashDjb2("WriteProcessMemory"),
    H_CreateRemoteThread = HashDjb2("CreateRemoteThread"),
    H_WaitForSingleObject = HashDjb2("WaitForSingleObject"),
    H_LoadLibraryA = HashDjb2("LoadLibraryA"),
};

bool InitializeApiTable();
FARPROC LookupApi(ApiHash hash);

template <typename T>
T ResolveApi(ApiHash hash) {
    return reinterpret_cast<T>(LookupApi(hash));
}
