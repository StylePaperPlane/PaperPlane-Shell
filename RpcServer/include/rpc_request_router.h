#pragma once

#include <string>

#include "async_command_protocol.h"
#include "server_events.h"
#include "server_state.h"

class RpcRequestRouter {
public:
    RpcRequestRouter(ServerState& state, ServerEvents events);

    std::string HandleRequest(const std::string& requestJson);

private:
    std::string HandleAuthRequest(
        const async_command_protocol::Request& request);
    std::string HandleHeartbeat(
        const async_command_protocol::Request& request);

    ServerState& state_;
    ServerEvents events_;
};
