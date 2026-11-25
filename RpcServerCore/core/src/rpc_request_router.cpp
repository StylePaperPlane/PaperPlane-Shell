#include "rpc_request_router.h"

#include <utility>

#include "client_directory.h"
#include "transport_config.h"

namespace protocol = async_command_protocol;

RpcRequestRouter::RpcRequestRouter(
    ServerState& state,
    ServerEventSink& events)
    : state_(state),
      events_(events) {}

std::string RpcRequestRouter::HandleAuthRequest(
    const protocol::Request& request) {
    if (request.clientId.empty() ||
        request.token != rpcconfig::AuthToken()) {
        return protocol::EncodeAuthenticationResponse(false);
    }

    const auto registration =
        state_.clients.Register(request.clientId);
    if (registration.isNew) {
        events_.OnClientConnected(SnapshotClient(*registration.client));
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

    bool stateChanged =
        client->asyncCommandsReady.exchange(request.asyncCommandsSupported) !=
        request.asyncCommandsSupported;
    if (request.directory) {
        stateChanged =
            client->ApplyShellDirectory(*request.directory) ||
            stateChanged;
    }
    if (stateChanged) {
        events_.OnClientStateChanged(SnapshotClient(*client));
    }
    if (!request.asyncCommandsSupported) {
        return protocol::EncodeHeartbeatResponse(
            std::nullopt,
            std::nullopt);
    }

    const auto poll =
        state_.commands.Poll(client->id, request.event, request.commandProgress);
    if (poll.report == CommandReportDisposition::Invalid) {
        return protocol::EncodeError("Unexpected command report");
    }

    std::optional<AsyncCommandAcknowledgment> acknowledgment;
    if (request.event) {
        const auto& event = *request.event;
        if (poll.report == CommandReportDisposition::Applied) {
            events_.OnCommandEvent(client->sessionIndex, event);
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
