#pragma once

#include <Windows.h>
#include <rpc.h>

#include <string>

#include "rpc_client_config.h"

class PersistentCmd;

enum class HeartbeatResult {
    Ready,
    Retry,
    Reauthenticate,
};

class RpcSessionClient {
public:
    RpcSessionClient(
        const RpcClientConfig& config,
        PersistentCmd& shell);
    ~RpcSessionClient();

    RpcSessionClient(const RpcSessionClient&) = delete;
    RpcSessionClient& operator=(const RpcSessionClient&) = delete;

    bool Open();
    bool Authenticate();
    HeartbeatResult Heartbeat();

private:
    RPC_BINDING_HANDLE binding_ = nullptr;
    PersistentCmd& shell_;
    std::string clientId_;
};
