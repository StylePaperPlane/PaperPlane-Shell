#pragma once

#include <Windows.h>

#include <cstddef>
#include <string>

constexpr size_t kRpcServerAddressCapacity = 256;
constexpr size_t kRpcEndpointCapacity = 64;
constexpr DWORD kRpcClientConfigMagic = 0x52504943;
constexpr DWORD kRpcClientConfigVersion = 1;

struct RpcClientConfig {
    DWORD magic = kRpcClientConfigMagic;
    DWORD version = kRpcClientConfigVersion;
    wchar_t serverAddress[kRpcServerAddressCapacity]{};
    wchar_t endpoint[kRpcEndpointCapacity]{};
};

class RpcClientConfigPublisher {
public:
    RpcClientConfigPublisher() = default;
    ~RpcClientConfigPublisher();

    RpcClientConfigPublisher(const RpcClientConfigPublisher&) = delete;
    RpcClientConfigPublisher& operator=(const RpcClientConfigPublisher&) = delete;

    bool Publish(DWORD targetProcessId, const RpcClientConfig& config);

private:
    HANDLE mapping_ = nullptr;
};

bool BuildRpcClientConfig(
    const std::string& serverAddress,
    const std::string& endpoint,
    RpcClientConfig& config,
    std::string& error);

bool IsValidRpcEndpoint(const std::string& endpoint);
bool LoadRpcClientConfig(RpcClientConfig& config);
