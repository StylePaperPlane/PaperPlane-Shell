#define _CRT_SECURE_NO_WARNINGS

#include "rpc_service.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "client_registry.h"
#include "message.h"
#include "transport_config.h"
#include "transport_crypto.h"

namespace {

ServerState* g_serverState = nullptr;

std::string BuildErrorResponse(const char* message) {
    return std::string("{\"status\": \"error\", \"msg\": \"") + message + "\"}";
}

std::string HandleAuthRequest(ServerState& state, const std::string& request, const std::string& clientId) {
    std::string token;
    if (clientId.empty() ||
        !transportcrypto::ExtractJsonStringField(request, "token", token) ||
        token != rpcconfig::kAuthToken) {
        return "{\"status\": \"failed\", \"msg\": \"Invalid token\"}";
    }

    const ClientRegistration registration = RegisterClient(state, clientId);
    if (registration.isNew) {
        const std::shared_ptr<ClientState>& client = registration.client;
        printf("\n[SUCCESS] 新客户端上线: [%d] %s\n", client->sessionIndex, client->id.c_str());
        if (!state.inCommandMode.load()) {
            printf("RPC-Remote-Shell > ");
        }
        fflush(stdout);
    }

    return "{\"status\": \"success\", \"msg\": \"Authenticated\"}";
}

std::string HandleHeartbeat(const std::shared_ptr<ClientState>& client) {
    std::string command;
    if (client->TryDequeueCommand(command)) {
        return "{\"status\": \"success\", \"task\": \"exec\", \"command\": \"" +
            transportcrypto::EscapeJsonString(command) + "\"}";
    }

    return "{\"status\": \"success\", \"task\": \"none\"}";
}

std::string HandleResult(ServerState& state, const std::shared_ptr<ClientState>& client, const std::string& request) {
    std::string command;
    std::string output;
    transportcrypto::ExtractJsonStringField(request, "command", command);
    transportcrypto::ExtractJsonStringField(request, "output", output);

    if (IsForegroundClient(state, client->id)) {
        if (!output.empty()) {
            printf("\n%s", output.c_str());
        }
    } else {
        printf("\n[来自客户端 [%d] %s 的后台命令反馈]: %s", client->sessionIndex, client->id.c_str(), command.c_str());
        printf("\n[输出内容]:\n%s", output.c_str());
        if (!state.inCommandMode.load()) {
            printf("RPC-Remote-Shell > ");
        }
    }
    fflush(stdout);

    client->MarkCommandCompleted();
    return "{\"status\": \"received\"}";
}

}  // namespace

void InitializeRpcService(ServerState& state) {
    g_serverState = &state;
}

void JsonCall(handle_t IDL_handle, unsigned char* jsonInput, unsigned char** jsonOutput) {
    UNREFERENCED_PARAMETER(IDL_handle);

    std::string responseJson = "{\"status\": \"error\"}";
    if (g_serverState == nullptr || jsonInput == nullptr || jsonOutput == nullptr) {
        responseJson = BuildErrorResponse("Server state unavailable");
    } else {
        const std::string requestEnvelope(reinterpret_cast<char*>(jsonInput));
        std::string request;
        std::string clientId;

        if (!transportcrypto::DecodeTransportMessage(requestEnvelope, request)) {
            responseJson = BuildErrorResponse("Invalid encrypted payload");
        } else {
            transportcrypto::ExtractJsonStringField(request, "id", clientId);
            std::string requestType;
            transportcrypto::ExtractJsonStringField(request, "type", requestType);

            if (requestType == "auth") {
                responseJson = HandleAuthRequest(*g_serverState, request, clientId);
            } else if (!clientId.empty()) {
                const std::shared_ptr<ClientState> client = FindClientById(*g_serverState, clientId);
                if (client == nullptr || !client->isAuthenticated.load()) {
                    responseJson = BuildErrorResponse("Unauthenticated or disconnected");
                } else {
                    client->lastActiveTime = GetTickCount64();

                    if (requestType == "heartbeat") {
                        responseJson = HandleHeartbeat(client);
                    } else if (requestType == "result") {
                        responseJson = HandleResult(*g_serverState, client, request);
                    } else {
                        responseJson = BuildErrorResponse("Unknown request type");
                    }
                }
            } else {
                responseJson = BuildErrorResponse("Missing client id");
            }
        }
    }

    const std::string responseEnvelope = transportcrypto::EncodeTransportMessage(responseJson);
    *jsonOutput = reinterpret_cast<unsigned char*>(midl_user_allocate(responseEnvelope.length() + 1));
    strcpy(reinterpret_cast<char*>(*jsonOutput), responseEnvelope.c_str());
}

void* __RPC_USER midl_user_allocate(size_t len) {
    return malloc(len);
}

void __RPC_USER midl_user_free(void* ptr) {
    free(ptr);
}

RPC_STATUS CALLBACK RpcSecurityCallback(RPC_IF_HANDLE interfaceHandle, void* context) {
    UNREFERENCED_PARAMETER(interfaceHandle);
    UNREFERENCED_PARAMETER(context);
    return RPC_S_OK;
}
