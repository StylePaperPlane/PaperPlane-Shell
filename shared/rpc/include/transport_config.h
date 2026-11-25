#pragma once

#include <Windows.h>

#include <string>

#include "obfuscated_string.h"

namespace rpcconfig {

static constexpr wchar_t kProtocolW[] = L"ncacn_ip_tcp";
static constexpr char kProtocolA[] = "ncacn_ip_tcp";

static constexpr rpc::api::ObfuscatedAscii kAuthTokenEncoded{
    "RpcSecretToken2026"};

inline std::string AuthToken() {
    return rpc::api::DecodeString(kAuthTokenEncoded);
}

static constexpr DWORD kHeartbeatIntervalMs = 1000;
static constexpr DWORD kActiveCommandHeartbeatIntervalMs = 50;
static constexpr DWORD kRpcResponseTimeoutMs = 4000;
static constexpr ULONGLONG kClientTimeoutMs = 15000;

}  // namespace rpcconfig
