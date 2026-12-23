#include "server_options.h"

#include <cstring>
#include <cstdio>
#include "pipe_config.h"

bool ParseServerOptions(
    int argc,
    char** argv,
    ServerOptions& options,
    std::string& error) {
    options = {};
    error.clear();

    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--pipe") == 0) {
            if (index + 1 >= argc || argv[index + 1][0] == '\0') {
                error = "--pipe requires a value.";
                return false;
            }
            options.pipeName = argv[++index];
        } else if (std::strcmp(argv[index], "--help") == 0 ||
                   std::strcmp(argv[index], "-h") == 0) {
            options.showHelp = true;
            return true;
        } else {
            error = std::string("Unknown argument: ") + argv[index];
            return false;
        }
    }

    if (!server_ipc::IsValidPipeName(options.pipeName)) {
        error = "--pipe requires 1-128 ASCII letters, digits, '.', '_' or '-'.";
        return false;
    }
    return true;
}

void PrintServerUsage() {
    std::printf(
        "Usage: ConsoleHost.exe [--pipe <name>]\n"
        "  --pipe <name>     Local Core pipe (default: PaperPlane-Shel.Core.v1)\n"
        "  -h, --help        Show this help\n");
}
