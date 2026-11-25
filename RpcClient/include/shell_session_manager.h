#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "internal/shell_dialect.h"
#include "async_command_types.h"

enum class ShellInputKind { Line, Interrupt, Ignore };

struct ShellSessionInput {
    ShellInputKind kind = ShellInputKind::Ignore;
    std::string text;
};

struct ShellSessionOutput {
    std::string text;
    // Root is depth zero. Absent means no prompt handshake in this output.
    std::optional<std::size_t> readyDepth;
};

// Single worker-thread owner. No Windows, transport, console rendering or locks.
// A frame is provisional until its prompt handshake arrives; returning to an
// ancestor's prompt reconciles failed launches and native `exit` commands.
// A normal output line ending in '>' never changes session state.
class ShellSessionManager {
public:
    explicit ShellSessionManager(std::string rootPromptToken);

    ShellSessionInput Submit(std::string_view input);
    ShellSessionInput ApplyInput(const AsyncCommandInput& input);
    std::uint32_t IdlePrompt() const;
    // Removes private prompts and retains fragmented tokens in pendingOutput.
    // Stops at a root prompt, leaving its suffix for the task completion parser.
    ShellSessionOutput Consume(std::string& pendingOutput);

private:
    enum class Phase { Ready, Running, Starting, Interrupting, Leaving };
    struct Frame {
        ShellKind kind;
        std::string prompt;
        Phase phase;
    };

    std::vector<Frame> frames_;
    std::uint64_t nextFrame_ = 0;
    std::uint32_t promptSequence_ = 0;
};
