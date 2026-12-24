#include "pch.h"
#include "client_identity.h"

#include <rpc.h>
#include <system_error>

#pragma comment(lib, "Advapi32.lib")

namespace {

void CheckStatus(long status) {
    if (status != ERROR_SUCCESS) throw std::system_error(status, std::system_category());
}

std::string Fingerprint() {
    constexpr auto key = L"Software\\PaperPlane-Shel\\Client";
    constexpr auto name = L"InstallationId";
    UUID id{};
    DWORD size = sizeof(id);
    const auto status = RegGetValueW(HKEY_CURRENT_USER, key, name, RRF_RT_REG_BINARY, nullptr, &id, &size);
    if (status == ERROR_FILE_NOT_FOUND) {
        const auto created = UuidCreate(&id);
        if (created != RPC_S_UUID_LOCAL_ONLY) CheckStatus(created);
        CheckStatus(RegSetKeyValueW(HKEY_CURRENT_USER, key, name, REG_BINARY, &id, sizeof(id)));
    } else {
        CheckStatus(status);
        if (size != sizeof(id)) CheckStatus(ERROR_INVALID_DATA);
    }
    RPC_CSTR text = nullptr;
    CheckStatus(UuidToStringA(&id, &text));
    std::string result(reinterpret_cast<const char*>(text));
    RpcStringFreeA(&text);
    return result;
}

}

ClientIdentity LoadClientIdentity() {
    wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
    DWORD length = MAX_COMPUTERNAME_LENGTH + 1;
    if (!GetComputerNameW(name, &length)) CheckStatus(GetLastError());
    char utf8[sizeof(name) * 2]{};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, name, length, utf8, sizeof(utf8), nullptr, nullptr);
    if (!bytes) CheckStatus(GetLastError());
    return {Fingerprint(), std::string(utf8, bytes)};
}
