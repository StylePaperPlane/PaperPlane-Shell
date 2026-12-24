#pragma once

#include <Windows.h>
#include <rpc.h>

#include <string>

#include "command_task.h"
#include "client_identity.h"
#include "rpc_client_config.h"

class AsyncCommandExecutor;

enum class HeartbeatResult {
    Ready,
    Retry,
    Reauthenticate,
};

class RpcSessionClient {
public:
    RpcSessionClient(const RpcClientConfig& config, AsyncCommandExecutor& executor);
    ~RpcSessionClient();

    RpcSessionClient(const RpcSessionClient&) = delete;
    RpcSessionClient& operator=(const RpcSessionClient&) = delete;

    bool Open();
    bool Authenticate();
    HeartbeatResult Heartbeat();
    DWORD HeartbeatIntervalMs() const;
    void ResetCommandSession();

private:
    RPC_BINDING_HANDLE binding_ = nullptr;
    AsyncCommandExecutor& executor_;
    CommandTask commandTask_;
    ClientIdentity identity_;
    RpcClientConfig config_{};
};
