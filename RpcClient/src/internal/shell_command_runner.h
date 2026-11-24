#pragma once

#include "async_command_executor.h"

class ShellProcessSession;

// Executes one asynchronous command over an already prepared shell session.
// It owns marker framing, output decoding, timeout/cancel, and stdin forwarding.
class ShellCommandRunner {
public:
    explicit ShellCommandRunner(ShellProcessSession& shell);

    AsyncCommandCompletion Run(
        const AsyncCommandInvocation& invocation,
        std::stop_token stop,
        const AsyncCommandOutput& onOutput,
        const AsyncCommandInputProvider& takeInput);

private:
    ShellProcessSession& shell_;
};
