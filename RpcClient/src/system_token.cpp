#include "pch.h"
#include "system_token.h"
#include "nt_defs.h"
#include "token_utils.h"
#include <vector>
#include <iostream>

bool IsSystemToken(HANDLE hToken) {
    UCHAR buffer[1024];
    DWORD len = 0;
    if (!GetTokenInformation(hToken, TokenUser, buffer, sizeof(buffer), &len)) {
        return false;
    }
    PTOKEN_USER user = (PTOKEN_USER)buffer;
    return IsWellKnownSid(user->User.Sid, WinLocalSystemSid);
}

HANDLE GetSystemTokenViaBruteForce() {
    HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
    if (!hNtdll) return NULL;

    auto pNtQuerySystemInformation = (P_NT_QUERY_SYSTEM_INFO)GetProcAddress(hNtdll, "NtQuerySystemInformation");
    if (!pNtQuerySystemInformation) return NULL;

    // 1. Get our own token handle's ObjectTypeIndex to filter system handles safely.
    HANDLE hMyToken = NULL;
    UCHAR tokenTypeIndex = 0xFF;
    bool hasTypeIndex = false;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hMyToken)) {
        // We will locate it in the handles list.
    }

    ULONG bufferSize = 0x20000;
    std::vector<BYTE> handleInfoBuffer(bufferSize);
    NTSTATUS status;

    while ((status = pNtQuerySystemInformation(
        SystemHandleInformation,
        handleInfoBuffer.data(),
        bufferSize,
        &bufferSize)) == STATUS_INFO_LENGTH_MISMATCH) {
        handleInfoBuffer.resize(bufferSize);
    }

    if (status != 0) {
        if (hMyToken) CloseHandle(hMyToken);
        return NULL;
    }

    PSYSTEM_HANDLE_INFORMATION handleInfo = (PSYSTEM_HANDLE_INFORMATION)handleInfoBuffer.data();
    DWORD myPid = GetCurrentProcessId();

    // Find the ObjectTypeIndex for Token objects.
    if (hMyToken) {
        for (ULONG i = 0; i < handleInfo->NumberOfHandles; i++) {
            const SYSTEM_HANDLE_TABLE_ENTRY_INFO& entry = handleInfo->Handles[i];
            if (entry.UniqueProcessId == myPid && (HANDLE)(uintptr_t)entry.HandleValue == hMyToken) {
                tokenTypeIndex = entry.ObjectTypeIndex;
                hasTypeIndex = true;
                break;
            }
        }
        CloseHandle(hMyToken);
    }

    HANDLE hBestToken = NULL;

    // Loop through all handles and duplicate ONLY Token handles from other processes.
    for (ULONG i = 0; i < handleInfo->NumberOfHandles; i++) {
        const SYSTEM_HANDLE_TABLE_ENTRY_INFO& entry = handleInfo->Handles[i];
        if (entry.UniqueProcessId == myPid) continue;

        // Skip non-Token handles using the pre-acquired index.
        if (hasTypeIndex && entry.ObjectTypeIndex != tokenTypeIndex) {
            continue;
        }

        HANDLE hSourceProcess = OpenProcess(PROCESS_DUP_HANDLE, FALSE, entry.UniqueProcessId);
        if (!hSourceProcess) continue;

        HANDLE hDupHandle = NULL;
        if (!DuplicateHandle(
            hSourceProcess,
            (HANDLE)(uintptr_t)entry.HandleValue,
            GetCurrentProcess(),
            &hDupHandle,
            0,
            FALSE,
            DUPLICATE_SAME_ACCESS)) {
            CloseHandle(hSourceProcess);
            continue;
        }

        if (!IsSystemToken(hDupHandle)) {
            CloseHandle(hDupHandle);
            CloseHandle(hSourceProcess);
            continue;
        }

        TOKEN_STATISTICS stats;
        DWORD len;
        if (!GetTokenInformation(
            hDupHandle,
            TokenStatistics,
            &stats,
            sizeof(stats),
            &len) ||
            stats.TokenType != TokenPrimary) {
            CloseHandle(hDupHandle);
            CloseHandle(hSourceProcess);
            continue;
        }

        DuplicateTokenEx(
            hDupHandle,
            TOKEN_ALL_ACCESS,
            NULL,
            SecurityImpersonation,
            TokenPrimary,
            &hBestToken);

        if (hBestToken) {
            EnableAllPrivilegesForToken(hBestToken);
        }

        CloseHandle(hDupHandle);
        CloseHandle(hSourceProcess);

        if (hBestToken) {
            break; // Found the SYSTEM token
        }
    }

    return hBestToken;
}
