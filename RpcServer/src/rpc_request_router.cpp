#include "rpc_request_router.h"

#include <utility>

#include "client_directory.h"
#include "transport_config.h"

namespace protocol = async_command_protocol;

RpcRequestRouter::RpcRequestRouter(
    ServerState& state,
    ServerEvents events)
    : state_(state),
      events_(std::move(events)) {}

std::string RpcRequestRouter::HandleAuthRequest(
    const protocol::Request& request) {
    if (request.clientId.empty() ||
        request.token != rpcconfig::kAuthToken) {
        return protocol::EncodeAuthenticationResponse(false);
    }

    const auto registration =
        state_.clients.Register(request.clientId);
    if (registration.isNew && events_.onConnected) {
        events_.onConnected(*registration.client);
    }
    return protocol::EncodeAuthenticationResponse(true);
}

std::string RpcRequestRouter::HandleHeartbeat(
    const protocol::Request& request) {
    const auto client =
        state_.clients.TouchAuthenticated(request.clientId);
    if (!client) {
        return protocol::EncodeReauthenticate();
    }

    client->asyncCommandsReady = request.asyncCommandsSupported;
    if (!request.asyncCommandsSupported) {
        return protocol::EncodeHeartbeatResponse(
            std::nullopt,
            std::nullopt);
    }

    const auto poll =
        state_.commands.Poll(client->id, request.event);
    if (poll.report == CommandReportDisposition::Invalid) {
        return protocol::EncodeError("Unexpected command report");
    }

    std::optional<AsyncCommandAcknowledgment> acknowledgment;
    if (request.event) {
        const auto& event = *request.event;
        if (poll.report == CommandReportDisposition::Applied &&
            events_.onCommandEvent) {
            events_.onCommandEvent(client->sessionIndex, event);
        }
        acknowledgment =
            AsyncCommandAcknowledgment{event.taskId, event.sequence};
    }

    return protocol::EncodeHeartbeatResponse(
        acknowledgment,
        poll.offer);
}

std::string RpcRequestRouter::HandleRequest(
    const std::string& requestJson) {
    std::string_view error;
    const auto request =
        protocol::DecodeRequest(requestJson, error);
    if (!request) {
        return protocol::EncodeError(error);
    }
    if (request->kind == protocol::RequestKind::Authenticate) {
        return HandleAuthRequest(*request);
    }
    return HandleHeartbeat(*request);
}
