#include "server_options.h"

#include <cstring>

#include "diag_log.h"
#include "rpc_client_config.h"

bool ParseServerOptions(
    int argc,
    char** argv,
    ServerOptions& options,
    std::string& error) {
    options = {};
    error.clear();

    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--endpoint") == 0) {
            if (index + 1 >= argc || argv[index + 1][0] == '\0') {
                error = "--endpoint requires a value.";
                return false;
            }
            options.endpoint = argv[++index];
        } else if (std::strcmp(argv[index], "--help") == 0 ||
                   std::strcmp(argv[index], "-h") == 0) {
            options.showHelp = true;
            return true;
        } else {
            error = std::string("Unknown argument: ") + argv[index];
            return false;
        }
    }

    if (!IsValidRpcEndpoint(options.endpoint)) {
        error = "--endpoint must be a TCP port in the range 1-65535.";
        return false;
    }
    return true;
}

void PrintServerUsage() {
    DEBUG_LOG(
        "Usage: RpcServer.exe --endpoint <port>\n"
        "  --endpoint <port>  TCP port used by the RPC listener\n"
        "  -h, --help         Show this help\n");
}
