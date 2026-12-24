#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <string_view>

#include "async_command_executor.h"

class ShellCommandRunner;
class ShellDirectoryProbe;
class ShellProcessSession;

class PersistentCmd final : public AsyncCommandExecutor {
public:
    PersistentCmd();
    ~PersistentCmd() override;

    PersistentCmd(const PersistentCmd&) = delete;
    PersistentCmd& operator=(const PersistentCmd&) = delete;

    bool Init();
    bool ResizeTerminal(TerminalSize size) override;
    AsyncShellDirectory ShellDirectory() const override;
    AsyncCommandCompletion Run(
        const AsyncCommandInvocation& invocation,
        std::stop_token stop,
        const AsyncCommandOutput& onOutput,
        const AsyncCommandInputProvider& takeInput) override;
    void Cleanup();

private:
    bool EnsureShell();
    bool RefreshDirectoryState();
    void SetDirectoryPath(std::string path);

    std::unique_ptr<ShellProcessSession> shell_;
    std::unique_ptr<ShellDirectoryProbe> directoryProbe_;
    std::unique_ptr<ShellCommandRunner> commandRunner_;
    std::uint64_t shellGeneration_ = 0;
    std::string shellInstanceId_;
    mutable std::mutex directoryMutex_;
    AsyncShellDirectory shellDirectory_;
};
