#include "rpc_request_router.h"

#include <utility>

#include "client_directory.h"
#include "client_online_times.h"
#include "transport_config.h"

namespace protocol = async_command_protocol;

RpcRequestRouter::RpcRequestRouter(
    ServerState& state,
    ServerEventSink& events,
    ClientOnlineTimes& onlineTimes)
    : state_(state),
      events_(events),
      onlineTimes_(onlineTimes) {}

std::string RpcRequestRouter::HandleAuthRequest(
    const protocol::Request& request) {
    if (request.clientId.empty() ||
        request.token != rpcconfig::AuthToken()) {
        return protocol::EncodeAuthenticationResponse(false);
    }

    const auto registration =
        state_.clients.Register(request.clientId);
    if (registration.isNew) {
        events_.OnClientConnected(onlineTimes_.Record(SnapshotClient(*registration.client)));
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
        events_.OnClientStateChanged(onlineTimes_.WithTime(SnapshotClient(*client)));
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
