#include "pch.h"
#include "rpc_agent.h"

#include <Windows.h>

#include <stdlib.h>

#include "persistent_cmd.h"
#include "rpc_client_config.h"
#include "rpc_session_client.h"
#include "transport_config.h"

#pragma comment(lib, "Rpcrt4.lib")

extern "C" void* __RPC_USER midl_user_allocate(size_t size) {
    return malloc(size);
}

extern "C" void __RPC_USER midl_user_free(void* ptr) {
    free(ptr);
}

namespace {

void RunRpcAgent(const RpcClientConfig& config) {
    PersistentCmd shell;
    if (!shell.Init()) {
        OutputDebugStringA("[AGENT] Failed to initialize persistent shell.");
        return;
    }

    RpcSessionClient session(config, shell);
    if (!session.Open()) {
        OutputDebugStringA("[AGENT] Failed to create RPC binding.");
        return;
    }

    bool authenticated = false;
    while (true) {
        if (!authenticated) {
            authenticated = session.Authenticate();
        } else {
            const HeartbeatResult heartbeat = session.Heartbeat();
            if (heartbeat == HeartbeatResult::Reauthenticate) {
                authenticated = false;
            }
        }

        Sleep(rpcconfig::kHeartbeatIntervalMs);
    }
}

DWORD WINAPI RpcAgentThreadProc(LPVOID lpParam) {
    RpcClientConfig* config = static_cast<RpcClientConfig*>(lpParam);
    if (config != nullptr) {
        RunRpcAgent(*config);
        free(config);
    }
    return 0;
}

}  // namespace

void StartRpcAgent() {
    RpcClientConfig* config = static_cast<RpcClientConfig*>(
        malloc(sizeof(RpcClientConfig)));
    if (config == nullptr) {
        return;
    }

    if (!LoadRpcClientConfig(*config)) {
        free(config);
        OutputDebugStringA("[AGENT] Missing RPC client configuration.");
        return;
    }

    HANDLE thread = CreateThread(
        nullptr,
        0,
        RpcAgentThreadProc,
        config,
        0,
        nullptr);
    if (thread != nullptr) {
        CloseHandle(thread);
    } else {
        free(config);
    }
}
