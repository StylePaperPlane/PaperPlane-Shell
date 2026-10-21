#pragma once

#include <memory>
#include <string>

#include "server_state.h"

class RpcRequestRouter {
public:
    explicit RpcRequestRouter(ServerState& state);

    std::string HandleEnvelope(const std::string& encryptedEnvelope);

private:
    std::string BuildErrorResponse(const char* message) const;
    std::string HandleAuthRequest(
        const std::string& request,
        const std::string& clientId);
    std::string HandleHeartbeat(
        const std::shared_ptr<ClientState>& client) const;
    std::string HandleResult(
        const std::shared_ptr<ClientState>& client,
        const std::string& request);

    ServerState& state_;
};
