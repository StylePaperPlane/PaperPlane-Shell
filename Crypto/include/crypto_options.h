#pragma once

#include <string>

struct CryptoOptions {
    std::string serverAddress;
    std::string endpoint;
    bool requestElevation = true;
    bool elevatedInstance = false;
    bool showHelp = false;
};

bool ParseCryptoOptions(
    int argc,
    char** argv,
    CryptoOptions& options,
    std::string& error);

void PrintCryptoUsage();
