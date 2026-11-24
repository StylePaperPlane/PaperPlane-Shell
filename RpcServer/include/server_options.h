#pragma once

#include <string>
#include "pipe_config.h"

struct ServerOptions {
    std::string pipeName = server_ipc::kDefaultPipeName;
    bool showHelp = false;
};

bool ParseServerOptions(
    int argc,
    char** argv,
    ServerOptions& options,
    std::string& error);

void PrintServerUsage();
