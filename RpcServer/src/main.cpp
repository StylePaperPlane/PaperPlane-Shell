#include <Windows.h>
#include <rpc.h>

#include "command_console.h"
#include "diag_log.h"
#include "message.h"
#include "rpc_service.h"
#include "server_options.h"
#include "server_state.h"
#include "transport_config.h"

#pragma comment(lib, "Rpcrt4.lib")

int main(int argc, char** argv) {
    ServerOptions options;
    std::string optionError;
    if (!ParseServerOptions(argc, argv, options, optionError)) {
        DEBUG_ERROR(optionError, "\n\n");
        PrintServerUsage();
        return 1;
    }
    if (options.showHelp) {
        PrintServerUsage();
        return 0;
    }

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

    const RPC_STATUS bindStatus = RpcServerUseProtseqEpA(
        reinterpret_cast<RPC_CSTR>(const_cast<char*>(rpcconfig::kProtocolA)),
        RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
        reinterpret_cast<RPC_CSTR>(const_cast<char*>(options.endpoint.c_str())),
        NULL);
    if (bindStatus != RPC_S_OK) {
        DEBUG_ERROR(
            "[SERVER] Failed to bind RPC endpoint ",
            options.endpoint,
            " (status ",
            static_cast<unsigned long>(bindStatus),
            ").\n");
        return 1;
    }

    RpcServerRegisterAuthInfoA(NULL, RPC_C_AUTHN_WINNT, NULL, NULL);
    RpcServerRegisterIfEx(
        MessageRPC_v2_0_s_ifspec,
        NULL,
        NULL,
        RPC_IF_AUTOLISTEN | RPC_IF_ALLOW_CALLBACKS_WITH_NO_AUTH,
        RPC_C_LISTEN_MAX_CALLS_DEFAULT,
        RpcSecurityCallback);

    DEBUG_LOG(
        "[SERVER] RPC-JSON 交互服务器已启动 (端口 ",
        options.endpoint,
        ")\n");

    RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, FALSE);
    return 0;
}
