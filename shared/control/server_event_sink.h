#pragma once

#include <cstdint>
#include <string>

#include "async_command_types.h"

struct ServerClientSnapshot {
    std::string id;
    int sessionIndex = 0;
    bool authenticated = false;
    bool asyncCommandsReady = false;
    AsyncShellDirectory shellDirectory;
    std::uint64_t onlineSinceUnixSeconds = 0;
};

class ServerEventSink {
public:
    virtual ~ServerEventSink() = default;

    // Callbacks may run on RPC or watchdog threads. Hosts must marshal them
    // to their own UI/event thread and keep this object alive until the producer
    // stops (RpcServerCore::Stop or PipeClient::Disconnect).
    virtual void OnClientConnected(const ServerClientSnapshot& client) = 0;
    virtual void OnClientDisconnected(const ServerClientSnapshot& client) = 0;
    virtual void OnClientStateChanged(const ServerClientSnapshot& client) = 0;
    virtual void OnCommandEvent(
        int sessionIndex,
        const AsyncCommandEvent& event) = 0;
};
