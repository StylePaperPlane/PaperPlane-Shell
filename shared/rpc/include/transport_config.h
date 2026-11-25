#pragma once

#include <Windows.h>

namespace rpcconfig {

static constexpr wchar_t kProtocolW[] = L"ncacn_ip_tcp";
static constexpr char kProtocolA[] = "ncacn_ip_tcp";

static constexpr char kAuthToken[] = "RpcSecretToken2026";

static constexpr DWORD kHeartbeatIntervalMs = 1000;
static constexpr DWORD kActiveCommandHeartbeatIntervalMs = 50;
static constexpr DWORD kRpcResponseTimeoutMs = 4000;
static constexpr ULONGLONG kClientTimeoutMs = 15000;

}  // namespace rpcconfig
