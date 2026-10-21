#pragma once

#include <string>

struct ServerOptions {
    std::string endpoint;
    bool showHelp = false;
};

bool ParseServerOptions(
    int argc,
    char** argv,
    ServerOptions& options,
    std::string& error);

void PrintServerUsage();
