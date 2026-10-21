#define _CRT_SECURE_NO_WARNINGS

#include "rpc_service.h"

#include <stdlib.h>
#include <string.h>

#include <memory>
#include <string>

#include "rpc_request_router.h"
#include "transport_crypto.h"

namespace {

std::unique_ptr<RpcRequestRouter> g_requestRouter;

}  // namespace

void InitializeRpcService(ServerState& state) {
    g_requestRouter = std::make_unique<RpcRequestRouter>(state);
}

void JsonCall(handle_t IDL_handle, unsigned char* jsonInput, unsigned char** jsonOutput) {
    UNREFERENCED_PARAMETER(IDL_handle);

    if (jsonOutput == nullptr) {
        return;
    }

    std::string responseJson = "{\"status\": \"error\", \"msg\": \"Server state unavailable\"}";
    if (g_requestRouter != nullptr && jsonInput != nullptr) {
        responseJson = g_requestRouter->HandleEnvelope(
            reinterpret_cast<char*>(jsonInput));
    }

    const std::string responseEnvelope =
        transportcrypto::EncodeTransportMessage(responseJson);
    unsigned char* responseBuffer = reinterpret_cast<unsigned char*>(
        midl_user_allocate(responseEnvelope.length() + 1));
    if (responseBuffer == nullptr) {
        *jsonOutput = nullptr;
        return;
    }

    strcpy(reinterpret_cast<char*>(responseBuffer), responseEnvelope.c_str());
    *jsonOutput = responseBuffer;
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
