#pragma once

#include <string>

struct ClientLoaderOptions {
    std::string serverAddress;
    std::string endpoint;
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
