#pragma once

#include <string>

#include "async_command_protocol.h"
#include "server_event_sink.h"
#include "server_state.h"

class RpcRequestRouter {
public:
    RpcRequestRouter(ServerState& state, ServerEventSink& events);

    std::string HandleRequest(const std::string& requestJson);

private:
    std::string HandleAuthRequest(
        const async_command_protocol::Request& request);
    std::string HandleHeartbeat(
        const async_command_protocol::Request& request);

    ServerState& state_;
    ServerEventSink& events_;
};
