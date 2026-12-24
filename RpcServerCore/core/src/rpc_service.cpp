#define _CRT_SECURE_NO_WARNINGS

#include "rpc_service.h"

#include <stdlib.h>
#include <string.h>

#include <string>

#include "rpc_request_router.h"
#include "transport_crypto.h"

namespace {

RpcRequestRouter* g_requestRouter = nullptr;

}  // namespace

void SetRpcRequestRouter(RpcRequestRouter* router) {
    g_requestRouter = router;
}

std::string RpcPeerAddress(RPC_BINDING_HANDLE binding) {
    RPC_BINDING_HANDLE peer = nullptr;
    if (RpcBindingServerFromClient(binding, &peer) != RPC_S_OK) return {};
    RPC_CSTR text = nullptr;
    const auto converted = RpcBindingToStringBindingA(peer, &text);
    RpcBindingFree(&peer);
    if (converted != RPC_S_OK) return {};
    RPC_CSTR address = nullptr;
    const auto parsed = RpcStringBindingParseA(
        text, nullptr, nullptr, &address, nullptr, nullptr);
    RpcStringFreeA(&text);
    if (parsed != RPC_S_OK || !address) return {};
    std::string result(reinterpret_cast<const char*>(address));
    RpcStringFreeA(&address);
    return result;
}

void JsonCall(
    handle_t IDL_handle,
    unsigned char* jsonInput,
    unsigned char** jsonOutput) {
    if (jsonOutput == nullptr) {
        return;
    }

    std::string responseJson =
        async_command_protocol::EncodeError("Server state unavailable");
    if (g_requestRouter != nullptr && jsonInput != nullptr) {
        std::string requestJson;
        if (transportcrypto::DecodeTransportMessage(
                reinterpret_cast<char*>(jsonInput),
                requestJson)) {
            responseJson =
                g_requestRouter->HandleRequest(requestJson, IDL_handle);
        } else {
            responseJson = async_command_protocol::EncodeError(
                "Invalid encrypted payload");
        }
    }

    const std::string responseEnvelope =
        transportcrypto::EncodeTransportMessage(responseJson);
    if (responseEnvelope.empty()) {
        *jsonOutput = nullptr;
        return;
    }

    unsigned char* responseBuffer = reinterpret_cast<unsigned char*>(
        midl_user_allocate(responseEnvelope.length() + 1));
    if (responseBuffer == nullptr) {
        *jsonOutput = nullptr;
        return;
    }

    strcpy(
        reinterpret_cast<char*>(responseBuffer),
        responseEnvelope.c_str());
    *jsonOutput = responseBuffer;
}

void* __RPC_USER midl_user_allocate(size_t len) {
    return malloc(len);
}

void __RPC_USER midl_user_free(void* ptr) {
    free(ptr);
}

RPC_STATUS CALLBACK RpcSecurityCallback(
    RPC_IF_HANDLE interfaceHandle,
    void* context) {
    UNREFERENCED_PARAMETER(interfaceHandle);
    UNREFERENCED_PARAMETER(context);
    return RPC_S_OK;
}
