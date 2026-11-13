#define _CRT_SECURE_NO_WARNINGS

#include "rpc_request_router.h"

#include <string>

#include "client_registry.h"
#include "diag_log.h"
#include "transport_config.h"
#include "transport_crypto.h"

RpcRequestRouter::RpcRequestRouter(ServerState& state) : state_(state) {
}

std::string RpcRequestRouter::BuildErrorResponse(const char* message) const {
    return std::string("{\"status\": \"error\", \"msg\": \"") +
        transportcrypto::EscapeJsonString(message == nullptr ? "" : message) +
        "\"}";
}

std::string RpcRequestRouter::HandleAuthRequest(
    const std::string& request,
    const std::string& clientId) {
    std::string token;
    if (clientId.empty() ||
        !transportcrypto::ExtractJsonStringField(request, "token", token) ||
        token != rpcconfig::kAuthToken) {
        return "{\"status\": \"failed\", \"msg\": \"Invalid token\"}";
    }

    const ClientRegistration registration = RegisterClient(state_, clientId);
    if (registration.isNew) {
        const std::shared_ptr<ClientState>& client = registration.client;
        DEBUG_LOG(
            "\n[SUCCESS] 新客户端上线: [",
            client->sessionIndex,
            "] ",
            client->id,
            '\n');
        if (!state_.inCommandMode.load()) {
            DEBUG_LOG("RPC-Remote-Shell > ");
        }
    }

    return "{\"status\": \"success\", \"msg\": \"Authenticated\"}";
}

std::string RpcRequestRouter::HandleHeartbeat(
    const std::shared_ptr<ClientState>& client) const {
    std::string command;
    if (client->TryDequeueCommand(command)) {
        return "{\"status\": \"success\", \"task\": \"exec\", \"command\": \"" +
            transportcrypto::EscapeJsonString(command) + "\"}";
    }

    return "{\"status\": \"success\", \"task\": \"none\"}";
}

std::string RpcRequestRouter::HandleResult(
    const std::shared_ptr<ClientState>& client,
    const std::string& request) {
    std::string command;
    std::string output;
    transportcrypto::ExtractJsonStringField(request, "command", command);
    transportcrypto::ExtractJsonStringField(request, "output", output);

    if (IsForegroundClient(state_, client->id)) {
        if (!output.empty()) {
            DEBUG_LOG('\n', output);
        }
    } else {
        DEBUG_LOG(
            "\n[来自客户端 [",
            client->sessionIndex,
            "] ",
            client->id,
            " 的后台命令反馈]: ",
            command);
        DEBUG_LOG("\n[输出内容]:\n", output);
        if (!state_.inCommandMode.load()) {
            DEBUG_LOG("RPC-Remote-Shell > ");
        }
    }

    client->MarkCommandCompleted();
    return "{\"status\": \"received\"}";
}

std::string RpcRequestRouter::HandleEnvelope(
    const std::string& encryptedEnvelope) {
    std::string request;
    if (!transportcrypto::DecodeTransportMessage(encryptedEnvelope, request)) {
        return BuildErrorResponse("Invalid encrypted payload");
    }

    std::string clientId;
    std::string requestType;
    transportcrypto::ExtractJsonStringField(request, "id", clientId);
    transportcrypto::ExtractJsonStringField(request, "type", requestType);

    if (requestType == "auth") {
        return HandleAuthRequest(request, clientId);
    }

    if (clientId.empty()) {
        return BuildErrorResponse("Missing client id");
    }

    const std::shared_ptr<ClientState> client = FindClientById(state_, clientId);
    if (client == nullptr || !client->isAuthenticated.load()) {
        return BuildErrorResponse("Unauthenticated or disconnected");
    }

    client->lastActiveTime = GetTickCount64();
    if (requestType == "heartbeat") {
        return HandleHeartbeat(client);
    }
    if (requestType == "result") {
        return HandleResult(client, request);
    }
    return BuildErrorResponse("Unknown request type");
}
