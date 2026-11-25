#pragma once

#include <Windows.h>

namespace rpc::api {

constexpr DWORD HashName(const char* value) {
    DWORD hash = 5381;
    while (*value != '\0') {
        hash = ((hash << 5) + hash) + static_cast<unsigned char>(*value);
        ++value;
    }
    return hash;
}

enum ApiHash : DWORD {
    H_CreateToolhelp32Snapshot = HashName("CreateToolhelp32Snapshot"),
    H_Process32FirstW = HashName("Process32FirstW"),
    H_Process32NextW = HashName("Process32NextW"),
    H_CloseHandle = HashName("CloseHandle"),
    H_DuplicateHandle = HashName("DuplicateHandle"),
    H_OpenProcess = HashName("OpenProcess"),
    H_VirtualAllocEx = HashName("VirtualAllocEx"),
    H_VirtualFreeEx = HashName("VirtualFreeEx"),
    H_WriteProcessMemory = HashName("WriteProcessMemory"),
    H_CreateRemoteThread = HashName("CreateRemoteThread"),
    H_CreateThread = HashName("CreateThread"),
    H_WaitForSingleObject = HashName("WaitForSingleObject"),
    H_CancelSynchronousIo = HashName("CancelSynchronousIo"),
    H_LoadLibraryA = HashName("LoadLibraryA"),
    H_LoadLibraryW = HashName("LoadLibraryW"),
    H_GetProcAddress = HashName("GetProcAddress"),
    H_GetModuleHandleW = HashName("GetModuleHandleW"),
    H_GetModuleFileNameW = HashName("GetModuleFileNameW"),
    H_GetCurrentProcess = HashName("GetCurrentProcess"),
    H_GetCurrentProcessId = HashName("GetCurrentProcessId"),
    H_GetStdHandle = HashName("GetStdHandle"),
    H_GetCommandLineW = HashName("GetCommandLineW"),
    H_GetSystemDirectoryW = HashName("GetSystemDirectoryW"),
    H_GetWindowsDirectoryW = HashName("GetWindowsDirectoryW"),
    H_GetFileAttributesW = HashName("GetFileAttributesW"),
    H_CreateProcessW = HashName("CreateProcessW"),
    H_WaitForDebugEvent = HashName("WaitForDebugEvent"),
    H_ContinueDebugEvent = HashName("ContinueDebugEvent"),
    H_TerminateProcess = HashName("TerminateProcess"),
    H_CreateEventW = HashName("CreateEventW"),
    H_InitializeProcThreadAttributeList = HashName("InitializeProcThreadAttributeList"),
    H_UpdateProcThreadAttribute = HashName("UpdateProcThreadAttribute"),
    H_DeleteProcThreadAttributeList = HashName("DeleteProcThreadAttributeList"),
    H_Sleep = HashName("Sleep"),
    H_GetProcessHeap = HashName("GetProcessHeap"),
    H_HeapAlloc = HashName("HeapAlloc"),
    H_HeapFree = HashName("HeapFree"),
    H_LocalAlloc = HashName("LocalAlloc"),
    H_LocalFree = HashName("LocalFree"),
    H_GetLastError = HashName("GetLastError"),
    H_CreatePipe = HashName("CreatePipe"),
    H_CreateFileW = HashName("CreateFileW"),
    H_SetHandleInformation = HashName("SetHandleInformation"),
    H_PeekNamedPipe = HashName("PeekNamedPipe"),
    H_ReadFile = HashName("ReadFile"),
    H_WriteFile = HashName("WriteFile"),
    H_GetExitCodeProcess = HashName("GetExitCodeProcess"),
    H_DeleteFileW = HashName("DeleteFileW"),
    H_GetTempPathW = HashName("GetTempPathW"),
    H_GetTempFileNameW = HashName("GetTempFileNameW"),
    H_GetTickCount64 = HashName("GetTickCount64"),
    H_GenerateConsoleCtrlEvent = HashName("GenerateConsoleCtrlEvent"),
    H_CreatePseudoConsole = HashName("CreatePseudoConsole"),
    H_ClosePseudoConsole = HashName("ClosePseudoConsole"),
    H_ResizePseudoConsole = HashName("ResizePseudoConsole"),
    H_GetComputerNameA = HashName("GetComputerNameA"),
    H_CreateFileMappingW = HashName("CreateFileMappingW"),
    H_OpenFileMappingW = HashName("OpenFileMappingW"),
    H_MapViewOfFile = HashName("MapViewOfFile"),
    H_UnmapViewOfFile = HashName("UnmapViewOfFile"),
    H_FlushViewOfFile = HashName("FlushViewOfFile"),
    H_MultiByteToWideChar = HashName("MultiByteToWideChar"),
    H_WideCharToMultiByte = HashName("WideCharToMultiByte"),
    H_IsDBCSLeadByteEx = HashName("IsDBCSLeadByteEx"),

    H_OpenProcessToken = HashName("OpenProcessToken"),
    H_GetTokenInformation = HashName("GetTokenInformation"),
    H_AdjustTokenPrivileges = HashName("AdjustTokenPrivileges"),
    H_AllocateAndInitializeSid = HashName("AllocateAndInitializeSid"),
    H_CheckTokenMembership = HashName("CheckTokenMembership"),
    H_CloseServiceHandle = HashName("CloseServiceHandle"),
    H_CreateProcessWithTokenW = HashName("CreateProcessWithTokenW"),
    H_DuplicateTokenEx = HashName("DuplicateTokenEx"),
    H_FreeSid = HashName("FreeSid"),
    H_GetSidIdentifierAuthority = HashName("GetSidIdentifierAuthority"),
    H_GetSidSubAuthority = HashName("GetSidSubAuthority"),
    H_GetSidSubAuthorityCount = HashName("GetSidSubAuthorityCount"),
    H_ImpersonateLoggedOnUser = HashName("ImpersonateLoggedOnUser"),
    H_IsValidSid = HashName("IsValidSid"),
    H_IsWellKnownSid = HashName("IsWellKnownSid"),
    H_LookupAccountNameW = HashName("LookupAccountNameW"),
    H_LookupPrivilegeNameW = HashName("LookupPrivilegeNameW"),
    H_LookupPrivilegeValueW = HashName("LookupPrivilegeValueW"),
    H_OpenSCManagerW = HashName("OpenSCManagerW"),
    H_OpenServiceW = HashName("OpenServiceW"),
    H_QueryServiceStatusEx = HashName("QueryServiceStatusEx"),
    H_RevertToSelf = HashName("RevertToSelf"),
    H_StartServiceW = HashName("StartServiceW"),
    H_ChangeServiceConfigW = HashName("ChangeServiceConfigW"),
    H_ControlService = HashName("ControlService"),
    H_GetSecurityInfo = HashName("GetSecurityInfo"),
    H_SetSecurityInfo = HashName("SetSecurityInfo"),
    H_SetEntriesInAclW = HashName("SetEntriesInAclW"),
    H_RegOpenKeyExW = HashName("RegOpenKeyExW"),
    H_RegQueryValueExW = HashName("RegQueryValueExW"),
    H_RegSetValueExW = HashName("RegSetValueExW"),
    H_RegDeleteValueW = HashName("RegDeleteValueW"),
    H_RegCloseKey = HashName("RegCloseKey"),
    H_CreateWellKnownSid = HashName("CreateWellKnownSid"),

    H_SendMessageTimeoutW = HashName("SendMessageTimeoutW"),
    H_CoInitializeEx = HashName("CoInitializeEx"),
    H_CoUninitialize = HashName("CoUninitialize"),
    H_CoGetObject = HashName("CoGetObject"),
    H_CoCreateInstance = HashName("CoCreateInstance"),
    H_SysAllocString = HashName("SysAllocString"),
    H_SysFreeString = HashName("SysFreeString"),

    H_NdrClientCall2 = HashName("NdrClientCall2"),
    H_NdrAsyncClientCall = HashName("NdrAsyncClientCall"),
    H_RpcStringBindingComposeW = HashName("RpcStringBindingComposeW"),
    H_RpcBindingFromStringBindingW = HashName("RpcBindingFromStringBindingW"),
    H_RpcStringFreeW = HashName("RpcStringFreeW"),
    H_RpcBindingFree = HashName("RpcBindingFree"),
    H_RpcBindingSetOption = HashName("RpcBindingSetOption"),
    H_RpcBindingSetAuthInfoExW = HashName("RpcBindingSetAuthInfoExW"),
    H_RpcAsyncInitializeHandle = HashName("RpcAsyncInitializeHandle"),
    H_RpcAsyncCompleteCall = HashName("RpcAsyncCompleteCall"),

    H_NtQueryInformationProcess = HashName("NtQueryInformationProcess"),
    H_NtQuerySystemInformation = HashName("NtQuerySystemInformation"),
    H_NtCreateToken = HashName("NtCreateToken"),
    H_NtRemoveProcessDebug = HashName("NtRemoveProcessDebug"),
    H_NtDuplicateObject = HashName("NtDuplicateObject"),
    H_DbgUiSetThreadDebugObject = HashName("DbgUiSetThreadDebugObject"),
    H_RtlGetVersion = HashName("RtlGetVersion"),

    H_BCryptCloseAlgorithmProvider = HashName("BCryptCloseAlgorithmProvider"),
    H_BCryptCreateHash = HashName("BCryptCreateHash"),
    H_BCryptDestroyHash = HashName("BCryptDestroyHash"),
    H_BCryptFinishHash = HashName("BCryptFinishHash"),
    H_BCryptGenRandom = HashName("BCryptGenRandom"),
    H_BCryptGetProperty = HashName("BCryptGetProperty"),
    H_BCryptHashData = HashName("BCryptHashData"),
    H_BCryptOpenAlgorithmProvider = HashName("BCryptOpenAlgorithmProvider"),
};

// Resolves only kernel32 exports from the PEB. This is the only initialization
// allowed from DllMain because it does not call the loader.
bool BootstrapKernelTable();

// Resolves the remaining runtime modules and validates the complete table.
// Call after DllMain/process startup, before any Hashed API is needed.
bool Initialize();

FARPROC Lookup(ApiHash hash);

template <typename T>
T Resolve(ApiHash hash) {
    return reinterpret_cast<T>(Lookup(hash));
}

}  // namespace rpc::api
