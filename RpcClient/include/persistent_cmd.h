#pragma once

#include <Windows.h>

#include <string>

class PersistentCmd {
public:
    PersistentCmd();
    ~PersistentCmd();

    bool Init();
    std::string Execute(const std::string& command);
    void Cleanup();

private:
    HANDLE stdinRead_ = NULL;
    HANDLE stdinWrite_ = NULL;
    HANDLE stdoutRead_ = NULL;
    HANDLE stdoutWrite_ = NULL;
    PROCESS_INFORMATION processInfo_{};
    const std::string endToken_ = "___RPC_CMD_DONE___";
};

std::string CmdOutputToUtf8(const std::string& input);
