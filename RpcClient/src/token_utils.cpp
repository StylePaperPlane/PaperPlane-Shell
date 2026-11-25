#include "pch.h"
#include "token_utils.h"
#include <vector>
#include <sddl.h>

#include "api_resolver.h"
#include "obfuscated_string.h"

namespace {

constexpr rpc::api::ObfuscatedAscii kSeDebugPrivilege{"SeDebugPrivilege"};

}  // namespace

BOOL IsRunAsAdmin() {
    const auto allocateAndInitializeSid =
        rpc::api::Resolve<decltype(&AllocateAndInitializeSid)>(
            rpc::api::H_AllocateAndInitializeSid);
    const auto checkTokenMembership =
        rpc::api::Resolve<decltype(&CheckTokenMembership)>(
            rpc::api::H_CheckTokenMembership);
    const auto freeSid =
        rpc::api::Resolve<decltype(&FreeSid)>(rpc::api::H_FreeSid);
    if (allocateAndInitializeSid == nullptr ||
        checkTokenMembership == nullptr ||
        freeSid == nullptr) {
        return FALSE;
    }

    BOOL fIsRunAsAdmin = FALSE;
    PSID pAdminSID = NULL;
    SID_IDENTIFIER_AUTHORITY NtAuthority = SECURITY_NT_AUTHORITY;

    if (allocateAndInitializeSid(
        &NtAuthority,
        2,
        SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS,
        0, 0, 0, 0, 0, 0,
        &pAdminSID)) {
        if (!checkTokenMembership(NULL, pAdminSID, &fIsRunAsAdmin)) {
            fIsRunAsAdmin = FALSE;
        }
        freeSid(pAdminSID);
    }
    return fIsRunAsAdmin;
}

bool EnableDebugPrivilege() {
    const auto openProcessToken =
        rpc::api::Resolve<decltype(&OpenProcessToken)>(
            rpc::api::H_OpenProcessToken);
    const auto getCurrentProcess =
        rpc::api::Resolve<decltype(&GetCurrentProcess)>(
            rpc::api::H_GetCurrentProcess);
    const auto lookupPrivilegeValueW =
        rpc::api::Resolve<decltype(&LookupPrivilegeValueW)>(
            rpc::api::H_LookupPrivilegeValueW);
    const auto adjustTokenPrivileges =
        rpc::api::Resolve<decltype(&AdjustTokenPrivileges)>(
            rpc::api::H_AdjustTokenPrivileges);
    const auto closeHandle =
        rpc::api::Resolve<decltype(&CloseHandle)>(rpc::api::H_CloseHandle);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (openProcessToken == nullptr ||
        getCurrentProcess == nullptr ||
        lookupPrivilegeValueW == nullptr ||
        adjustTokenPrivileges == nullptr ||
        closeHandle == nullptr ||
        getLastError == nullptr) {
        return false;
    }

    HANDLE hToken = NULL;
    if (!openProcessToken(getCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken)) {
        return false;
    }

    TOKEN_PRIVILEGES tp;
    LUID luid;
    const std::wstring privilegeName =
        rpc::api::DecodeWideString(kSeDebugPrivilege);
    if (!lookupPrivilegeValueW(NULL, privilegeName.c_str(), &luid)) {
        closeHandle(hToken);
        return false;
    }

    tp.PrivilegeCount = 1;
    tp.Privileges[0].Luid = luid;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    bool result = adjustTokenPrivileges(hToken, FALSE, &tp, sizeof(TOKEN_PRIVILEGES), NULL, NULL);
    closeHandle(hToken);
    return result && (getLastError() == ERROR_SUCCESS);
}

bool EnableAllPrivilegesForToken(HANDLE hToken) {
    if (!hToken) return false;
    const auto getTokenInformation =
        rpc::api::Resolve<decltype(&GetTokenInformation)>(
            rpc::api::H_GetTokenInformation);
    const auto adjustTokenPrivileges =
        rpc::api::Resolve<decltype(&AdjustTokenPrivileges)>(
            rpc::api::H_AdjustTokenPrivileges);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (getTokenInformation == nullptr ||
        adjustTokenPrivileges == nullptr ||
        getLastError == nullptr) {
        return false;
    }

    DWORD dwSize = 0;
    getTokenInformation(hToken, TokenPrivileges, NULL, 0, &dwSize);
    if (getLastError() != ERROR_INSUFFICIENT_BUFFER) return false;

    std::vector<BYTE> buffer(dwSize);
    PTOKEN_PRIVILEGES pPrivileges = (PTOKEN_PRIVILEGES)buffer.data();

    if (!getTokenInformation(hToken, TokenPrivileges, pPrivileges, dwSize, &dwSize)) {
        return false;
    }

    for (DWORD i = 0; i < pPrivileges->PrivilegeCount; i++) {
        pPrivileges->Privileges[i].Attributes |= SE_PRIVILEGE_ENABLED;
    }
    return adjustTokenPrivileges(hToken, FALSE, pPrivileges, 0, NULL, NULL);
}

PSID GetSidForService(const std::wstring& serviceName) {
    const auto lookupAccountNameW =
        rpc::api::Resolve<decltype(&LookupAccountNameW)>(
            rpc::api::H_LookupAccountNameW);
    const auto localAlloc =
        rpc::api::Resolve<decltype(&LocalAlloc)>(rpc::api::H_LocalAlloc);
    const auto localFree =
        rpc::api::Resolve<decltype(&LocalFree)>(rpc::api::H_LocalFree);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (lookupAccountNameW == nullptr ||
        localAlloc == nullptr ||
        localFree == nullptr ||
        getLastError == nullptr) {
        return nullptr;
    }

    DWORD cbSid = 0;
    DWORD cbDomain = 0;
    SID_NAME_USE peUse;

    lookupAccountNameW(
        NULL,
        serviceName.c_str(),
        NULL, &cbSid,
        NULL,
        &cbDomain,
        &peUse);

    if (getLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return nullptr;
    }

    PSID pSid = (PSID)localAlloc(LPTR, cbSid);
    if (!pSid) {
        return nullptr;
    }
    std::vector<wchar_t> domainName(cbDomain);

    if (!lookupAccountNameW(
        NULL,
        serviceName.c_str(),
        pSid,
        &cbSid,
        domainName.data(),
        &cbDomain,
        &peUse)) {
        localFree(pSid);
        return nullptr;
    }

    return pSid;
}

bool GetTokenInfo(HANDLE hToken, TOKEN_INFORMATION_CLASS infoClass, std::vector<BYTE>& buffer) {
    const auto getTokenInformation =
        rpc::api::Resolve<decltype(&GetTokenInformation)>(
            rpc::api::H_GetTokenInformation);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (getTokenInformation == nullptr || getLastError == nullptr) {
        return false;
    }

    DWORD len = 0;
    getTokenInformation(hToken, infoClass, NULL, 0, &len);
    if (getLastError() != ERROR_INSUFFICIENT_BUFFER) return false;

    buffer.resize(len);
    return getTokenInformation(hToken, infoClass, buffer.data(), len, &len);
}

bool GetTokenIntegritySid(HANDLE hToken, std::vector<BYTE>& buffer, PSID* integritySid) {
    if (!hToken || !integritySid) {
        return false;
    }

    const auto getTokenInformation =
        rpc::api::Resolve<decltype(&GetTokenInformation)>(
            rpc::api::H_GetTokenInformation);
    const auto isValidSid =
        rpc::api::Resolve<decltype(&IsValidSid)>(rpc::api::H_IsValidSid);
    const auto getLastError =
        rpc::api::Resolve<decltype(&GetLastError)>(rpc::api::H_GetLastError);
    if (getTokenInformation == nullptr ||
        isValidSid == nullptr ||
        getLastError == nullptr) {
        return false;
    }

    *integritySid = nullptr;

    DWORD required = 0;
    if (!getTokenInformation(hToken, TokenIntegrityLevel, nullptr, 0, &required) &&
        getLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return false;
    }
    if (required < sizeof(TOKEN_MANDATORY_LABEL)) {
        return false;
    }

    buffer.resize(required);
    DWORD returned = 0;
    if (!getTokenInformation(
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
    if (label->Label.Sid == nullptr || !isValidSid(label->Label.Sid)) {
        buffer.clear();
        return false;
    }

    *integritySid = label->Label.Sid;
    return true;
}

bool IsMandatoryLabelSid(PSID integritySid) {
    const auto isValidSid =
        rpc::api::Resolve<decltype(&IsValidSid)>(rpc::api::H_IsValidSid);
    const auto getSidIdentifierAuthority =
        rpc::api::Resolve<decltype(&GetSidIdentifierAuthority)>(
            rpc::api::H_GetSidIdentifierAuthority);
    const auto getSidSubAuthorityCount =
        rpc::api::Resolve<decltype(&GetSidSubAuthorityCount)>(
            rpc::api::H_GetSidSubAuthorityCount);
    if (isValidSid == nullptr ||
        getSidIdentifierAuthority == nullptr ||
        getSidSubAuthorityCount == nullptr ||
        integritySid == nullptr ||
        !isValidSid(integritySid)) {
        return false;
    }

    PSID_IDENTIFIER_AUTHORITY authority =
        getSidIdentifierAuthority(integritySid);
    PUCHAR subAuthorityCount =
        getSidSubAuthorityCount(integritySid);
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

    const auto getSidSubAuthority =
        rpc::api::Resolve<decltype(&GetSidSubAuthority)>(
            rpc::api::H_GetSidSubAuthority);
    if (getSidSubAuthority == nullptr) {
        return false;
    }

    PDWORD systemRid = getSidSubAuthority(integritySid, 0);
    return systemRid != nullptr &&
        *systemRid == SECURITY_MANDATORY_SYSTEM_RID;
}
