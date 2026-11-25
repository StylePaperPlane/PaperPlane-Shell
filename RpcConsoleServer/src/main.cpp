#include <Windows.h>

#include <cstdio>
#include <string>

#include "console_host.h"
#include "pipe_client.h"
#include "server_options.h"

int main(int argc, char** argv) {
    ServerOptions options;
    std::string optionError;
    if (!ParseServerOptions(argc, argv, options, optionError)) {
        std::fprintf(stderr, "%s\n\n", optionError.c_str());
        PrintServerUsage();
        return 1;
    }
    if (options.showHelp) {
        PrintServerUsage();
        return 0;
    }

    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    HANDLE stdoutHandle = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD outputMode = 0;
    if (GetConsoleMode(stdoutHandle, &outputMode)) {
        SetConsoleMode(
            stdoutHandle,
            outputMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    HANDLE stdinHandle = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    GetConsoleMode(stdinHandle, &mode);
    mode &= ~ENABLE_QUICK_EDIT_MODE;
    mode &= ~ENABLE_MOUSE_INPUT;
    mode |= ENABLE_EXTENDED_FLAGS;
    SetConsoleMode(stdinHandle, mode);

    server_ipc::PipeClient control;
    ConsoleHost host(control);
    try {
        control.Connect(options.pipeName, host);
        std::printf("[HOST] Connected to Core through pipe %s.\n", options.pipeName.c_str());
        const int result = host.Run();
        control.Disconnect();
        return result;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "[HOST] %s\nStart RpcServerCore.exe first.\n", error.what());
        control.Disconnect();
        return 1;
    }
}
