#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "async_command_executor.h"

class PrivilegedShellProcess;
class ShellProcessLauncher;

class PersistentCmd final : public AsyncCommandExecutor {
public:
    PersistentCmd();
    ~PersistentCmd() override;

    PersistentCmd(const PersistentCmd&) = delete;
    PersistentCmd& operator=(const PersistentCmd&) = delete;

    bool Init();
    AsyncCommandCompletion Run(
        const AsyncCommandInvocation& invocation,
        std::stop_token stop,
        const AsyncCommandOutput& onOutput,
        const AsyncCommandInputProvider& takeInput) override;
    void Cleanup();

private:
    bool EnsureShell();
    bool WaitForReady();
    bool WriteInputLine(std::string_view text);

    std::unique_ptr<ShellProcessLauncher> launcher_;
    std::unique_ptr<PrivilegedShellProcess> process_;
    std::string promptToken_;
    std::string pendingRead_;
};
