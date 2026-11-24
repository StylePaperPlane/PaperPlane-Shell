#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

#include "async_command_types.h"

struct AsyncCommandInvocation {
    std::string taskId;
    std::string command;
    std::optional<std::uint32_t> timeoutSeconds;
};

using AsyncCommandOutput = std::function<void(std::string_view)>;
using AsyncCommandInputProvider = std::function<std::optional<std::string>()>;

class AsyncCommandExecutor {
public:
    virtual ~AsyncCommandExecutor() = default;

    virtual AsyncCommandCompletion Run(
        const AsyncCommandInvocation& invocation,
        std::stop_token stop,
        const AsyncCommandOutput& onOutput,
        const AsyncCommandInputProvider& takeInput) = 0;
};
