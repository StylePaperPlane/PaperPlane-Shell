#include <Windows.h>
#include <rpc.h>
#include <stdio.h>

#include "command_console.h"
#include "message.h"
#include "rpc_service.h"
#include "server_state.h"
#include "transport_config.h"

#pragma comment(lib, "Rpcrt4.lib")

int main() {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    HANDLE stdinHandle = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    GetConsoleMode(stdinHandle, &mode);
    mode &= ~ENABLE_QUICK_EDIT_MODE;
    mode &= ~ENABLE_MOUSE_INPUT;
    mode |= ENABLE_EXTENDED_FLAGS;
    SetConsoleMode(stdinHandle, mode);

    ServerState state;
    InitializeRpcService(state);
    StartConsoleThreads(state);

    RpcServerUseProtseqEpA(
        reinterpret_cast<RPC_CSTR>(const_cast<char*>(rpcconfig::kProtocolA)),
        RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
        reinterpret_cast<RPC_CSTR>(const_cast<char*>(rpcconfig::kEndpointA)),
        NULL);

    RpcServerRegisterAuthInfoA(NULL, RPC_C_AUTHN_WINNT, NULL, NULL);
    RpcServerRegisterIfEx(
        MessageRPC_v2_0_s_ifspec,
        NULL,
        NULL,
        RPC_IF_AUTOLISTEN | RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
        RPC_C_LISTEN_MAX_CALLS_DEFAULT,
        RpcSecurityCallback);

    printf("[SERVER] RPC-JSON 交互服务器已启动 (端口 %s)\n", rpcconfig::kEndpointA);
    fflush(stdout);

    RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, FALSE);
    return 0;
}
