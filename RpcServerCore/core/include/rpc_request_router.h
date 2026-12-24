#pragma once

#include <string>
#include <rpc.h>

#include "async_command_protocol.h"
#include "server_event_sink.h"
#include "server_state.h"

class ClientOnlineTimes;

class RpcRequestRouter {
public:
    RpcRequestRouter(ServerState& state, ServerEventSink& events, ClientOnlineTimes& onlineTimes);

    std::string HandleRequest(
        const std::string& requestJson,
        RPC_BINDING_HANDLE binding);

private:
    std::string HandleAuthRequest(
        const async_command_protocol::Request& request,
        RPC_BINDING_HANDLE binding);
    std::string HandleHeartbeat(
        const async_command_protocol::Request& request);

    ServerState& state_;
    ServerEventSink& events_;
    ClientOnlineTimes& onlineTimes_;
};
