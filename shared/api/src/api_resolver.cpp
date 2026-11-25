#include "api_resolver.h"

#include <winternl.h>

#include <cstddef>
#include <cwchar>
#include <iterator>

#include "midl_api_bridge.h"
#include "obfuscated_string.h"

namespace rpc::api {
namespace {

enum RbColor : unsigned char { kRed, kBlack };

struct RbNode {
    DWORD key;
    FARPROC value;
    RbNode* left;
    RbNode* right;
    RbNode* parent;
    RbColor color;
};

struct ApiModule {
    HMODULE handle;
    RbNode* root;
};

using GetProcAddressFn = FARPROC(WINAPI*)(HMODULE, LPCSTR);

struct LdrDataTableEntry {
    LIST_ENTRY inLoadOrderLinks;
    LIST_ENTRY inMemoryOrderLinks;
    LIST_ENTRY inInitializationOrderLinks;
    PVOID dllBase;
    PVOID entryPoint;
    ULONG sizeOfImage;
    UNICODE_STRING fullDllName;
    UNICODE_STRING baseDllName;
};

constexpr size_t kNodeCapacity = 256;
constexpr size_t kModuleCapacity = 16;

RbNode g_nodePool[kNodeCapacity];
size_t g_poolIndex = 0;
RbNode g_sentinel = {0, nullptr, nullptr, nullptr, nullptr, kBlack};
ApiModule g_modules[kModuleCapacity]{};
size_t g_moduleCount = 0;
bool g_kernelInitialized = false;
bool g_fullInitialized = false;

RbNode* Nil() {
    return &g_sentinel;
}

RbNode* AllocateNode(DWORD key, FARPROC value) {
    if (g_poolIndex >= kNodeCapacity) {
        return nullptr;
    }

    RbNode* node = &g_nodePool[g_poolIndex++];
    node->key = key;
    node->value = value;
    node->left = Nil();
    node->right = Nil();
    node->parent = Nil();
    node->color = kRed;
    return node;
}

void RotateLeft(RbNode*& root, RbNode* node) {
    RbNode* child = node->right;
    node->right = child->left;
    if (child->left != Nil()) {
        child->left->parent = node;
    }

    child->parent = node->parent;
    if (node->parent == Nil()) {
        root = child;
    } else if (node == node->parent->left) {
        node->parent->left = child;
    } else {
        node->parent->right = child;
    }

    child->left = node;
    node->parent = child;
}

void RotateRight(RbNode*& root, RbNode* node) {
    RbNode* child = node->left;
    node->left = child->right;
    if (child->right != Nil()) {
        child->right->parent = node;
    }

    child->parent = node->parent;
    if (node->parent == Nil()) {
        root = child;
    } else if (node == node->parent->right) {
        node->parent->right = child;
    } else {
        node->parent->left = child;
    }

    child->right = node;
    node->parent = child;
}

void InsertFixup(RbNode*& root, RbNode* node) {
    while (node->parent->color == kRed) {
        if (node->parent == node->parent->parent->left) {
            RbNode* uncle = node->parent->parent->right;
            if (uncle->color == kRed) {
                node->parent->color = kBlack;
                uncle->color = kBlack;
                node->parent->parent->color = kRed;
                node = node->parent->parent;
            } else {
                if (node == node->parent->right) {
                    node = node->parent;
                    RotateLeft(root, node);
                }

                node->parent->color = kBlack;
                node->parent->parent->color = kRed;
                RotateRight(root, node->parent->parent);
            }
        } else {
            RbNode* uncle = node->parent->parent->left;
            if (uncle->color == kRed) {
                node->parent->color = kBlack;
                uncle->color = kBlack;
                node->parent->parent->color = kRed;
                node = node->parent->parent;
            } else {
                if (node == node->parent->left) {
                    node = node->parent;
                    RotateRight(root, node);
                }

                node->parent->color = kBlack;
                node->parent->parent->color = kRed;
                RotateLeft(root, node->parent->parent);
            }
        }
    }

    root->color = kBlack;
}

RbNode* Search(RbNode* root, DWORD key) {
    RbNode* current = root;
    while (current != Nil()) {
        if (key == current->key) {
            return current;
        }

        current = (key < current->key) ? current->left : current->right;
    }

    return Nil();
}

bool Insert(RbNode*& root, DWORD key, FARPROC value) {
    RbNode* existing = Search(root, key);
    if (existing != Nil()) {
        existing->value = value;
        return true;
    }

    RbNode* node = AllocateNode(key, value);
    if (node == nullptr) {
        return false;
    }

    RbNode* parent = Nil();
    RbNode* current = root;
    while (current != Nil()) {
        parent = current;
        current = (key < current->key) ? current->left : current->right;
    }

    node->parent = parent;
    if (parent == Nil()) {
        root = node;
    } else if (key < parent->key) {
        parent->left = node;
    } else {
        parent->right = node;
    }

    InsertFixup(root, node);
    return true;
}

FARPROC ResolveByHash(
    HMODULE module,
    DWORD targetHash,
    GetProcAddressFn getProcAddress) {
    if (module == nullptr) {
        return nullptr;
    }

    BYTE* base = reinterpret_cast<BYTE*>(module);
    IMAGE_DOS_HEADER* dosHeader = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE) {
        return nullptr;
    }

    const DWORD ntOffset = static_cast<DWORD>(dosHeader->e_lfanew);
    IMAGE_NT_HEADERS* ntHeaders =
        reinterpret_cast<IMAGE_NT_HEADERS*>(base + ntOffset);
    if (ntHeaders->Signature != IMAGE_NT_SIGNATURE) {
        return nullptr;
    }

    const IMAGE_DATA_DIRECTORY& exportData =
        ntHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    const DWORD exportRva = exportData.VirtualAddress;
    const DWORD exportSize = exportData.Size;
    if (exportRva == 0) {
        return nullptr;
    }

    IMAGE_EXPORT_DIRECTORY* exportDirectory =
        reinterpret_cast<IMAGE_EXPORT_DIRECTORY*>(base + exportRva);
    DWORD* names =
        reinterpret_cast<DWORD*>(base + exportDirectory->AddressOfNames);
    WORD* ordinals =
        reinterpret_cast<WORD*>(base + exportDirectory->AddressOfNameOrdinals);
    DWORD* functions =
        reinterpret_cast<DWORD*>(base + exportDirectory->AddressOfFunctions);

    for (DWORD index = 0; index < exportDirectory->NumberOfNames; ++index) {
        const char* functionName =
            reinterpret_cast<const char*>(base + names[index]);
        if (HashName(functionName) != targetHash) {
            continue;
        }

        const DWORD functionRva = functions[ordinals[index]];
        if (getProcAddress != nullptr) {
            FARPROC resolved = getProcAddress(module, functionName);
            if (resolved != nullptr) {
                return resolved;
            }
        }

        const DWORD exportEnd = exportRva + exportSize;
        if (functionRva < exportRva || functionRva >= exportEnd) {
            return reinterpret_cast<FARPROC>(base + functionRva);
        }
        return nullptr;
    }

    return nullptr;
}

void InsertIntoTree(RbNode*& root, DWORD hash, FARPROC address) {
    if (address != nullptr) {
        Insert(root, hash, address);
    }
}

bool FindOrAddModule(HMODULE module, size_t& moduleIndex) {
    if (module == nullptr) {
        return false;
    }

    for (size_t index = 0; index < g_moduleCount; ++index) {
        if (g_modules[index].handle == module) {
            moduleIndex = index;
            return true;
        }
    }

    if (g_moduleCount >= kModuleCapacity) {
        return false;
    }

    moduleIndex = g_moduleCount;
    g_modules[g_moduleCount].handle = module;
    g_modules[g_moduleCount].root = Nil();
    ++g_moduleCount;
    return true;
}

bool ResolveModule(
    HMODULE module,
    const DWORD* hashes,
    size_t hashCount,
    bool requireAll,
    GetProcAddressFn getProcAddress) {
    size_t moduleIndex = 0;
    if (!FindOrAddModule(module, moduleIndex)) {
        return false;
    }

    ApiModule& entry = g_modules[moduleIndex];
    for (size_t index = 0; index < hashCount; ++index) {
        FARPROC address =
            ResolveByHash(module, hashes[index], getProcAddress);
        if (address == nullptr && requireAll) {
            return false;
        }
        InsertIntoTree(entry.root, hashes[index], address);
    }

    return true;
}

template <size_t Capacity>
bool LoadAndResolveModule(
    const ObfuscatedAscii<Capacity>& encodedName,
    const DWORD* hashes,
    size_t hashCount,
    bool requireAll) {
    const auto loadLibraryW =
        Resolve<decltype(&LoadLibraryW)>(H_LoadLibraryW);
    const auto getSystemDirectoryW =
        Resolve<decltype(&GetSystemDirectoryW)>(H_GetSystemDirectoryW);
    const auto getProcAddress =
        Resolve<GetProcAddressFn>(H_GetProcAddress);
    if (loadLibraryW == nullptr ||
        getSystemDirectoryW == nullptr ||
        getProcAddress == nullptr) {
        return false;
    }

    wchar_t moduleName[32];
    wchar_t systemDirectory[MAX_PATH];
    wchar_t modulePath[MAX_PATH * 2];
    encodedName.Decode(moduleName);
    if (getSystemDirectoryW(systemDirectory, MAX_PATH) == 0) {
        SecureWipe(moduleName);
        return false;
    }

    swprintf_s(modulePath, L"%s\\%s", systemDirectory, moduleName);
    HMODULE module = loadLibraryW(modulePath);
    SecureWipe(moduleName);
    SecureWipe(systemDirectory);
    SecureWipe(modulePath);
    return ResolveModule(
        module,
        hashes,
        hashCount,
        requireAll,
        getProcAddress);
}

HMODULE GetKernel32FromPeb() {
#ifdef _M_X64
    PEB* peb = reinterpret_cast<PEB*>(__readgsqword(0x60));
#else
    PEB* peb = reinterpret_cast<PEB*>(__readfsdword(0x30));
#endif
    if (peb == nullptr || peb->Ldr == nullptr) {
        return nullptr;
    }

    PEB_LDR_DATA* ldr = peb->Ldr;
    LIST_ENTRY* head = &ldr->InMemoryOrderModuleList;
    LIST_ENTRY* current = head->Flink;

    while (current != head) {
        LdrDataTableEntry* entry =
            CONTAINING_RECORD(current, LdrDataTableEntry, inMemoryOrderLinks);
        if (entry->baseDllName.Buffer != nullptr &&
            entry->baseDllName.Length >= 12 * sizeof(wchar_t)) {
            const wchar_t* name = entry->baseDllName.Buffer;
            if ((name[0] == L'K' || name[0] == L'k') &&
                (name[1] == L'E' || name[1] == L'e') &&
                name[6] == L'3' &&
                name[7] == L'2' &&
                name[8] == L'.' &&
                (name[9] == L'D' || name[9] == L'd')) {
                return reinterpret_cast<HMODULE>(entry->dllBase);
            }
        }

        current = current->Flink;
    }

    return nullptr;
}

constexpr DWORD kKernel32Hashes[] = {
    H_GetProcAddress,
    H_LoadLibraryW,
    H_LoadLibraryA,
    H_GetSystemDirectoryW,
    H_GetWindowsDirectoryW,
    H_GetModuleHandleW,
    H_GetModuleFileNameW,
    H_GetCurrentProcess,
    H_GetCurrentProcessId,
    H_GetStdHandle,
    H_GetCommandLineW,
    H_GetFileAttributesW,
    H_CreateToolhelp32Snapshot,
    H_Process32FirstW,
    H_Process32NextW,
    H_CloseHandle,
    H_DuplicateHandle,
    H_CreateThread,
    H_OpenProcess,
    H_VirtualAllocEx,
    H_VirtualFreeEx,
    H_WriteProcessMemory,
    H_CreateRemoteThread,
    H_WaitForSingleObject,
    H_CancelSynchronousIo,
    H_CreateProcessW,
    H_WaitForDebugEvent,
    H_ContinueDebugEvent,
    H_TerminateProcess,
    H_CreateEventW,
    H_InitializeProcThreadAttributeList,
    H_UpdateProcThreadAttribute,
    H_DeleteProcThreadAttributeList,
    H_Sleep,
    H_GetProcessHeap,
    H_HeapAlloc,
    H_HeapFree,
    H_LocalAlloc,
    H_LocalFree,
    H_GetLastError,
    H_CreatePipe,
    H_CreateFileW,
    H_SetHandleInformation,
    H_PeekNamedPipe,
    H_ReadFile,
    H_WriteFile,
    H_GetExitCodeProcess,
    H_DeleteFileW,
    H_GetTempPathW,
    H_GetTempFileNameW,
    H_GetTickCount64,
    H_GenerateConsoleCtrlEvent,
    H_CreatePseudoConsole,
    H_ClosePseudoConsole,
    H_ResizePseudoConsole,
    H_GetComputerNameA,
    H_CreateFileMappingW,
    H_OpenFileMappingW,
    H_MapViewOfFile,
    H_UnmapViewOfFile,
    H_FlushViewOfFile,
    H_MultiByteToWideChar,
    H_WideCharToMultiByte,
    H_IsDBCSLeadByteEx,
};

constexpr DWORD kAdvapi32Hashes[] = {
    H_OpenProcessToken,
    H_GetTokenInformation,
    H_AdjustTokenPrivileges,
    H_AllocateAndInitializeSid,
    H_CheckTokenMembership,
    H_CloseServiceHandle,
    H_CreateProcessWithTokenW,
    H_DuplicateTokenEx,
    H_FreeSid,
    H_GetSidIdentifierAuthority,
    H_GetSidSubAuthority,
    H_GetSidSubAuthorityCount,
    H_ImpersonateLoggedOnUser,
    H_IsValidSid,
    H_IsWellKnownSid,
    H_LookupAccountNameW,
    H_LookupPrivilegeNameW,
    H_LookupPrivilegeValueW,
    H_OpenSCManagerW,
    H_OpenServiceW,
    H_QueryServiceStatusEx,
    H_RevertToSelf,
    H_StartServiceW,
    H_ChangeServiceConfigW,
    H_ControlService,
    H_GetSecurityInfo,
    H_SetSecurityInfo,
    H_SetEntriesInAclW,
    H_RegOpenKeyExW,
    H_RegQueryValueExW,
    H_RegSetValueExW,
    H_RegDeleteValueW,
    H_RegCloseKey,
    H_CreateWellKnownSid,
};

constexpr DWORD kUser32Hashes[] = {
    H_SendMessageTimeoutW,
};

constexpr DWORD kCombaseHashes[] = {
    H_CoInitializeEx,
    H_CoUninitialize,
    H_CoCreateInstance,
};

constexpr DWORD kOle32Hashes[] = {
    H_CoGetObject,
};

constexpr DWORD kOleaut32Hashes[] = {
    H_SysAllocString,
    H_SysFreeString,
};

constexpr DWORD kRpcrt4Hashes[] = {
    H_NdrClientCall2,
    H_NdrAsyncClientCall,
    H_RpcStringBindingComposeW,
    H_RpcBindingFromStringBindingW,
    H_RpcStringFreeW,
    H_RpcBindingFree,
    H_RpcBindingSetOption,
    H_RpcBindingSetAuthInfoExW,
    H_RpcAsyncInitializeHandle,
    H_RpcAsyncCompleteCall,
};

constexpr DWORD kNtdllHashes[] = {
    H_NtQueryInformationProcess,
    H_NtQuerySystemInformation,
    H_NtCreateToken,
    H_NtRemoveProcessDebug,
    H_NtDuplicateObject,
    H_DbgUiSetThreadDebugObject,
    H_RtlGetVersion,
};

constexpr DWORD kBCryptHashes[] = {
    H_BCryptCloseAlgorithmProvider,
    H_BCryptCreateHash,
    H_BCryptDestroyHash,
    H_BCryptFinishHash,
    H_BCryptGenRandom,
    H_BCryptGetProperty,
    H_BCryptHashData,
    H_BCryptOpenAlgorithmProvider,
};

constexpr DWORD kRequiredRuntimeHashes[] = {
    H_CloseHandle,
    H_DuplicateHandle,
    H_CreateThread,
    H_GetCurrentProcess,
    H_GetCurrentProcessId,
    H_GetStdHandle,
    H_GetLastError,
    H_Sleep,
    H_WaitForSingleObject,
    H_CancelSynchronousIo,
    H_CreateToolhelp32Snapshot,
    H_Process32FirstW,
    H_Process32NextW,
    H_OpenProcess,
    H_CreatePipe,
    H_SetHandleInformation,
    H_WriteFile,
    H_PeekNamedPipe,
    H_ReadFile,
    H_GetExitCodeProcess,
    H_TerminateProcess,
    H_CreateProcessW,
    H_CreateFileW,
    H_DeleteFileW,
    H_GetTempPathW,
    H_GetTempFileNameW,
    H_GetTickCount64,
    H_GenerateConsoleCtrlEvent,
    H_CreatePseudoConsole,
    H_ClosePseudoConsole,
    H_GetComputerNameA,
    H_CreateFileMappingW,
    H_OpenFileMappingW,
    H_MapViewOfFile,
    H_UnmapViewOfFile,
    H_FlushViewOfFile,
    H_MultiByteToWideChar,
    H_WideCharToMultiByte,
    H_IsDBCSLeadByteEx,
    H_OpenProcessToken,
    H_GetTokenInformation,
    H_AdjustTokenPrivileges,
    H_AllocateAndInitializeSid,
    H_CheckTokenMembership,
    H_CloseServiceHandle,
    H_CreateProcessWithTokenW,
    H_DuplicateTokenEx,
    H_FreeSid,
    H_GetSidIdentifierAuthority,
    H_GetSidSubAuthority,
    H_GetSidSubAuthorityCount,
    H_ImpersonateLoggedOnUser,
    H_IsValidSid,
    H_IsWellKnownSid,
    H_LookupAccountNameW,
    H_LookupPrivilegeNameW,
    H_LookupPrivilegeValueW,
    H_OpenSCManagerW,
    H_OpenServiceW,
    H_QueryServiceStatusEx,
    H_RevertToSelf,
    H_StartServiceW,
    H_NdrClientCall2,
    H_NdrAsyncClientCall,
    H_RpcStringBindingComposeW,
    H_RpcBindingFromStringBindingW,
    H_RpcStringFreeW,
    H_RpcBindingFree,
    H_RpcBindingSetOption,
    H_NtQueryInformationProcess,
    H_NtQuerySystemInformation,
    H_NtCreateToken,
    H_BCryptCloseAlgorithmProvider,
    H_BCryptCreateHash,
    H_BCryptDestroyHash,
    H_BCryptFinishHash,
    H_BCryptGenRandom,
    H_BCryptGetProperty,
    H_BCryptHashData,
    H_BCryptOpenAlgorithmProvider,
};

}  // namespace

bool BootstrapKernelTable() {
    if (g_kernelInitialized) {
        return true;
    }

    HMODULE kernel32 = GetKernel32FromPeb();
    if (kernel32 == nullptr) {
        return false;
    }

    g_poolIndex = 0;
    g_moduleCount = 0;
    g_fullInitialized = false;

    FARPROC getProcAddressAddress =
        ResolveByHash(kernel32, H_GetProcAddress, nullptr);
    if (getProcAddressAddress == nullptr) {
        return false;
    }

    const auto getProcAddress =
        reinterpret_cast<GetProcAddressFn>(getProcAddressAddress);
    if (!ResolveModule(
            kernel32,
            kKernel32Hashes,
            std::size(kKernel32Hashes),
            false,
            getProcAddress)) {
        return false;
    }

    constexpr DWORD kBootstrapRequiredHashes[] = {
        H_GetProcAddress,
        H_LoadLibraryW,
        H_GetSystemDirectoryW,
        H_CloseHandle,
        H_CreateThread,
    };
    for (DWORD hash : kBootstrapRequiredHashes) {
        if (Lookup(static_cast<ApiHash>(hash)) == nullptr) {
            g_moduleCount = 0;
            g_poolIndex = 0;
            return false;
        }
    }

    g_kernelInitialized = true;
    return true;
}

bool Initialize() {
    if (g_fullInitialized) {
        return true;
    }
    if (!BootstrapKernelTable()) {
        return false;
    }

    constexpr ObfuscatedAscii kAdvapi32{"advapi32.dll"};
    constexpr ObfuscatedAscii kUser32{"user32.dll"};
    constexpr ObfuscatedAscii kCombase{"combase.dll"};
    constexpr ObfuscatedAscii kOle32{"ole32.dll"};
    constexpr ObfuscatedAscii kOleaut32{"oleaut32.dll"};
    constexpr ObfuscatedAscii kRpcrt4{"rpcrt4.dll"};
    constexpr ObfuscatedAscii kNtdll{"ntdll.dll"};
    constexpr ObfuscatedAscii kBCrypt{"bcrypt.dll"};

    if (!LoadAndResolveModule(
            kAdvapi32,
            kAdvapi32Hashes,
            std::size(kAdvapi32Hashes),
            false) ||
        !LoadAndResolveModule(
            kUser32,
            kUser32Hashes,
            std::size(kUser32Hashes),
            false) ||
        !LoadAndResolveModule(
            kCombase,
            kCombaseHashes,
            std::size(kCombaseHashes),
            false) ||
        !LoadAndResolveModule(
            kOle32,
            kOle32Hashes,
            std::size(kOle32Hashes),
            false) ||
        !LoadAndResolveModule(
            kOleaut32,
            kOleaut32Hashes,
            std::size(kOleaut32Hashes),
            false) ||
        !LoadAndResolveModule(
            kRpcrt4,
            kRpcrt4Hashes,
            std::size(kRpcrt4Hashes),
            false) ||
        !LoadAndResolveModule(
            kNtdll,
            kNtdllHashes,
            std::size(kNtdllHashes),
            false) ||
        !LoadAndResolveModule(
            kBCrypt,
            kBCryptHashes,
            std::size(kBCryptHashes),
            false)) {
        return false;
    }

    for (DWORD hash : kRequiredRuntimeHashes) {
        if (Lookup(static_cast<ApiHash>(hash)) == nullptr) {
            return false;
        }
    }

    g_fullInitialized = true;
    return true;
}

FARPROC Lookup(ApiHash hash) {
    for (size_t index = 0; index < g_moduleCount; ++index) {
        RbNode* result = Search(g_modules[index].root, hash);
        if (result != Nil()) {
            return result->value;
        }
    }

    return nullptr;
}

}  // namespace rpc::api

extern "C" FARPROC __cdecl ResolveNdrClientCall2Api(void) {
    return rpc::api::Lookup(rpc::api::H_NdrClientCall2);
}

extern "C" FARPROC __cdecl ResolveNdrAsyncClientCallApi(void) {
    return rpc::api::Lookup(rpc::api::H_NdrAsyncClientCall);
}
