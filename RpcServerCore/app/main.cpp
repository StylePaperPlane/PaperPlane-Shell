#include <Windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "pipe_server.h"
#include "rpc_client_config.h"
#include "rpc_server_core.h"

namespace {
HANDLE stopEvent = nullptr;

struct StopEvent {
    HANDLE value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~StopEvent() { if (value) CloseHandle(value); }
};

struct CoreLifetime {
    RpcServerCore& core;
    server_ipc::PipeServer& ipc;
    ~CoreLifetime() { ipc.Stop(); core.Stop(); }
};

BOOL WINAPI OnConsoleControl(DWORD control) {
    if (control == CTRL_C_EVENT || control == CTRL_BREAK_EVENT ||
        control == CTRL_CLOSE_EVENT || control == CTRL_SHUTDOWN_EVENT) {
        SetEvent(stopEvent);
        return TRUE;
    }
    return FALSE;
}

void Usage() {
        std::printf("Usage: RpcServerCore.exe --endpoint <port> [--pipe <name>]\n"
        "  --endpoint <port>  Existing RPC listener TCP port (1-65535)\n"
        "  --pipe <name>      Local host pipe (default: PaperPlane-Shel.Core.v1)\n"
        "  -h, --help         Show this help\n"
        "Core remains running when hosts disconnect. Ctrl+C stops Core.\n");
}
} // namespace

int main(int argc, char** argv) {
    std::string endpoint;
    std::string pipeName = server_ipc::kDefaultPipeName;
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--help") == 0 || std::strcmp(argv[index], "-h") == 0) {
            Usage(); return 0;
        }
        if ((std::strcmp(argv[index], "--endpoint") == 0 ||
             std::strcmp(argv[index], "--pipe") == 0) && index + 1 < argc) {
            const bool isEndpoint = std::strcmp(argv[index], "--endpoint") == 0;
            (isEndpoint ? endpoint : pipeName) = argv[++index];
        } else {
            std::fprintf(stderr, "Invalid or incomplete argument: %s\n", argv[index]);
            Usage(); return 1;
        }
    }
    if (!IsValidRpcEndpoint(endpoint)) {
        std::fprintf(stderr, "--endpoint must be a TCP port in the range 1-65535.\n");
        Usage(); return 1;
    }
    if (!server_ipc::IsValidPipeName(pipeName)) {
        std::fprintf(stderr, "Invalid local pipe name.\n"); return 1;
    }
    try {
        StopEvent stop;
        if (!stop.value) return 1;
        stopEvent = stop.value;
        if (!SetConsoleCtrlHandler(OnConsoleControl, TRUE)) return 1;

        RpcServerCore core({endpoint});
        server_ipc::PipeServer ipc(core);
        CoreLifetime lifetime{core, ipc};
        int result = 0;
        if (!ipc.Start(pipeName)) {
            std::fprintf(stderr, "[CORE] Cannot start local pipe (error %lu).\n", ipc.LastError());
            result = 1;
        } else if (!core.Start(ipc)) {
            std::fprintf(stderr, "[CORE] Cannot start RPC listener (error %lu).\n", core.LastError());
            result = 1;
        } else {
            std::printf("[CORE] RPC port %s; local pipe %s. Ctrl+C to stop.\n",
                endpoint.c_str(), pipeName.c_str());
            std::fflush(stdout);
            WaitForSingleObject(stop.value, INFINITE);
        }
        ipc.Stop();
        core.Stop();
        SetConsoleCtrlHandler(OnConsoleControl, FALSE);
        stopEvent = nullptr;
        return result;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "[CORE] %s\n", error.what());
        SetConsoleCtrlHandler(OnConsoleControl, FALSE);
        return 1;
    }
}
