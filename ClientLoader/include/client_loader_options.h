#pragma once

#include <cstdint>
#include <optional>
#include <string>

struct ClientLoaderOptions {
    std::string serverAddress;
    std::string endpoint;
    std::string targetProcessName;
    std::optional<std::uint32_t> targetProcessId;
    bool requestElevation = true;
    bool elevatedInstance = false;
    bool showHelp = false;
};

bool ParseClientLoaderOptions(
    int argc,
    char** argv,
    ClientLoaderOptions& options,
    std::string& error);

void PrintClientLoaderUsage();
