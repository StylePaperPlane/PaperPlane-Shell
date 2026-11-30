#pragma once

#include <string>

#include "async_command_protocol.h"
#include "server_event_sink.h"
#include "server_state.h"

class ClientOnlineTimes;

class RpcRequestRouter {
public:
    RpcRequestRouter(ServerState& state, ServerEventSink& events, ClientOnlineTimes& onlineTimes);

    std::string HandleRequest(const std::string& requestJson);

private:
    std::string HandleAuthRequest(
        const async_command_protocol::Request& request);
    std::string HandleHeartbeat(
        const async_command_protocol::Request& request);

    ServerState& state_;
    ServerEventSink& events_;
    ClientOnlineTimes& onlineTimes_;
};
