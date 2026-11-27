#include "client_loader_options.h"

#include <charconv>
#include <cstring>

#include "diag_log.h"
#include "rpc_client_config.h"

namespace {

bool ReadValue(
    int argc,
    char** argv,
    int& index,
    std::string& value,
    std::string& error,
    const char* optionName) {
    if (index + 1 >= argc) {
        error = std::string(optionName) + " requires a value.";
        return false;
    }

    value = argv[++index];
    if (value.empty()) {
        error = std::string(optionName) + " cannot be empty.";
        return false;
    }
    return true;
}

}  // namespace

bool ParseClientLoaderOptions(
    int argc,
    char** argv,
    ClientLoaderOptions& options,
    std::string& error) {
    options = {};
    error.clear();

    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--server") == 0) {
            if (!ReadValue(
                    argc,
                    argv,
                    index,
                    options.serverAddress,
                    error,
                    "--server")) {
                return false;
            }
        } else if (std::strcmp(argv[index], "--endpoint") == 0) {
            if (!ReadValue(
                    argc,
                    argv,
                    index,
                    options.endpoint,
                    error,
                    "--endpoint")) {
                return false;
            }
        } else if (std::strcmp(argv[index], "--target") == 0) {
            if (!ReadValue(
                    argc,
                    argv,
                    index,
                    options.targetProcessName,
                    error,
                    "--target")) {
                return false;
            }
        } else if (std::strcmp(argv[index], "--pid") == 0) {
            std::string value;
            if (!ReadValue(
                    argc,
                    argv,
                    index,
                    value,
                    error,
                    "--pid")) {
                return false;
            }
            std::uint32_t processId = 0;
            const auto parsed = std::from_chars(
                value.data(),
                value.data() + value.size(),
                processId);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != value.data() + value.size() ||
                processId == 0) {
                error = "--pid requires a positive process ID.";
                return false;
            }
            options.targetProcessId = processId;
        } else if (std::strcmp(argv[index], "--no-elevate") == 0) {
            options.requestElevation = false;
        } else if (std::strcmp(argv[index], "--elevated-instance") == 0) {
            options.elevatedInstance = true;
            options.requestElevation = false;
        } else if (std::strcmp(argv[index], "--help") == 0 ||
                   std::strcmp(argv[index], "-h") == 0) {
            options.showHelp = true;
            return true;
        } else {
            error = std::string("Unknown argument: ") + argv[index];
            return false;
        }
    }

    if (options.serverAddress.empty()) {
        error = "--server is required.";
        return false;
    }
    if (!IsValidRpcEndpoint(options.endpoint)) {
        error = "--endpoint must be a TCP port in the range 1-65535.";
        return false;
    }
    if (!options.targetProcessName.empty() &&
        options.targetProcessId.has_value()) {
        error = "--target and --pid cannot be used together.";
        return false;
    }
    return true;
}

void PrintClientLoaderUsage() {
    DEBUG_LOG(
        "Usage: ClientLoader.exe --server <address> --endpoint <port> [options]\n"
        "  --server <address>       RPC server IP address or host name\n"
        "  --endpoint <port>        RPC server TCP port\n"
        "  --target <process.exe>   Inject into the named process\n"
        "  --pid <process-id>       Inject into the specified process ID\n"
        "                           Both options default to self-injection\n"
        "  --no-elevate             Inject with the current token\n"
        "  --elevated-instance      Internal UAC hand-off marker\n"
        "  -h, --help               Show this help\n");
}
