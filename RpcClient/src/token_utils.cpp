#include "pch.h"
#include "token_utils.h"
#include <vector>
#include <sddl.h>

BOOL IsRunAsAdmin() {
    BOOL fIsRunAsAdmin = FALSE;
    PSID pAdminSID = NULL;
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;

    if (AllocateAndInitializeSid(
        &NtAuthority,
        2,
        SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS,
        0, 0, 0, 0, 0, 0,
        &pAdminSID)) {
        if (!CheckTokenMembership(NULL, pAdminSID, &fIsRunAsAdmin)) {
            fIsRunAsAdmin = FALSE;
        }
        FreeSid(pAdminSID);
    }
    return fIsRunAsAdmin;
}

bool EnableDebugPrivilege() {
    HANDLE hToken = NULL;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        return false;
    }

    TOKEN_PRIVILEGES tp;
    LUID luid;
    if (!LookupPrivilegeValue(NULL, SE_DEBUG_NAME, &luid)) {
        CloseHandle(hToken);
        return false;
    }

    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    bool result = AdjustTokenPrivileges(hToken, FALSE, &tp, sizeof(TOKEN_PRIVILEGES), NULL, NULL);
    CloseHandle(hToken);
    return result && (GetLastError() == ERROR_SUCCESS);
}

bool EnableAllPrivilegesForToken(HANDLE hToken) {
    if (!hToken) return false;
    DWORD dwSize = 0;
    GetTokenInformation(hToken, TokenPrivileges, NULL, 0, &dwSize);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return false;

    std::vector<BYTE> buffer(dwSize);
    PTOKEN_PRIVILEGES pPrivileges = (PTOKEN_PRIVILEGES)buffer.data();

    if (!GetTokenInformation(hToken, TokenPrivileges, pPrivileges, dwSize, &dwSize)) {
        return false;
    }

    for (DWORD i = 0; i < pPrivileges->PrivilegeCount; i++) {
        pPrivileges->Privileges[i].Attributes |= SE_PRIVILEGE_ENABLED;
    }
    return AdjustTokenPrivileges(hToken, FALSE, pPrivileges, 0, NULL, NULL);
}

PSID GetSidForService(const std::wstring& serviceName) {
    DWORD cbSid = 0;
    DWORD cbDomain = 0;
    SID_NAME_USE peUse;

    LookupAccountNameW(
        NULL,
        serviceName.c_str(),
        NULL, &cbSid,
        NULL,
        &cbDomain,
        &peUse);

    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return nullptr;
    }

    PSID pSid = (PSID)LocalAlloc(LPTR, cbSid);
    if (!pSid) {
        return nullptr;
    }
    std::vector<wchar_t> domainName(cbDomain);

    if (!LookupAccountNameW(
        NULL,
        serviceName.c_str(),
        pSid,
        &cbSid,
        domainName.data(),
        &cbDomain,
        &peUse)) {
        LocalFree(pSid);
        return nullptr;
    }

    return pSid;
}

bool GetTokenInfo(HANDLE hToken, TOKEN_INFORMATION_CLASS infoClass, std::vector<BYTE>& buffer) {
    DWORD len = 0;
    GetTokenInformation(hToken, infoClass, NULL, 0, &len);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return false;

    buffer.resize(len);
    return GetTokenInformation(hToken, infoClass, buffer.data(), len, &len);
}

bool GetTokenIntegritySid(HANDLE hToken, std::vector<BYTE>& buffer, PSID* integritySid) {
    if (!hToken || !integritySid) {
        return false;
    }

    *integritySid = nullptr;

    DWORD required = 0;
    if (!GetTokenInformation(hToken, TokenIntegrityLevel, nullptr, 0, &required) &&
        GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }
    if (required < sizeof(TOKEN_MANDATORY_LABEL)) {
        return false;
    }

    buffer.resize(required);
    DWORD returned = 0;
    if (!GetTokenInformation(
            hToken,
            TokenIntegrityLevel,
            buffer.data(),
            static_cast<DWORD>(buffer.size()),
            &returned)) {
        buffer.clear();
        return false;
    }

    PTOKEN_MANDATORY_LABEL label =
        reinterpret_cast<PTOKEN_MANDATORY_LABEL>(buffer.data());
    if (label->Label.Sid == nullptr || !IsValidSid(label->Label.Sid)) {
        buffer.clear();
        return false;
    }

    *integritySid = label->Label.Sid;
    return true;
}

bool IsMandatoryLabelSid(PSID integritySid) {
    if (integritySid == nullptr || !IsValidSid(integritySid)) {
        return false;
    }

    PSID_IDENTIFIER_AUTHORITY authority =
        GetSidIdentifierAuthority(integritySid);
    PUCHAR subAuthorityCount =
        GetSidSubAuthorityCount(integritySid);
    if (authority == nullptr || subAuthorityCount == nullptr ||
        *subAuthorityCount != 1) {
        return false;
    }

    constexpr UCHAR kMandatoryLabelAuthority = 16;
    return authority->Value[0] == 0 &&
        authority->Value[1] == 0 &&
        authority->Value[2] == 0 &&
        authority->Value[3] == 0 &&
        authority->Value[4] == 0 &&
        authority->Value[5] == kMandatoryLabelAuthority;
}

bool IsSystemIntegritySid(PSID integritySid) {
    if (!IsMandatoryLabelSid(integritySid)) {
        return false;
    }

    PDWORD systemRid = GetSidSubAuthority(integritySid, 0);
    return systemRid != nullptr &&
        *systemRid == SECURITY_MANDATORY_SYSTEM_RID;
}
