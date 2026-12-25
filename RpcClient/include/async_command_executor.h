#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

#include "async_command_types.h"
#include "terminal_size.h"

struct AsyncCommandInvocation {
    std::string taskId;
    std::string command;
    std::optional<std::uint32_t> timeoutSeconds;
    // Called on the worker thread after applying input or observing a prompt.
    std::function<void(std::uint32_t appliedInput, std::uint32_t idlePrompt)> reportProgress;
    ShellCodePage codePage = ShellCodePage::Utf8;
};

using AsyncCommandOutput = std::function<void(std::string_view)>;
using AsyncCommandInputProvider = std::function<std::optional<AsyncCommandInput>()>;

class AsyncCommandExecutor {
public:
    virtual ~AsyncCommandExecutor() = default;

    // Returns the latest execution-layer view. The generation and instance ID
    // let the session owner reject late reports from a previous shell.
    virtual AsyncShellDirectory ShellDirectory() const = 0;
    virtual bool ResizeTerminal(TerminalSize) { return false; }

    virtual AsyncCommandCompletion Run(
        const AsyncCommandInvocation& invocation,
        std::stop_token stop,
        const AsyncCommandOutput& onOutput,
        const AsyncCommandInputProvider& takeInput) = 0;
};
