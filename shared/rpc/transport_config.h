#pragma once

#include <Windows.h>

namespace rpcconfig {

static constexpr wchar_t kProtocolW[] = L"ncacn_ip_tcp";
static constexpr char kProtocolA[] = "ncacn_ip_tcp";

static constexpr wchar_t kEndpointW[] = L"8888";
static constexpr char kEndpointA[] = "8888";

static constexpr wchar_t kServerAddressW[] = L"152.136.214.237";
static constexpr char kAuthToken[] = "RpcSecretToken2026";

static constexpr DWORD kHeartbeatIntervalMs = 5000;
static constexpr ULONGLONG kClientTimeoutMs = 15000;

}  // namespace rpcconfig
