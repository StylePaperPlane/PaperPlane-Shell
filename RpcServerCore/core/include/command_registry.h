#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "async_command_types.h"
#include "terminal_size.h"

struct AsyncCommandStatus {
    std::string id;
    std::string command;
    std::string phase;
    std::string outcome;
};

enum class CommandReportDisposition {
    None,
    Invalid,
    Duplicate,
    Unknown,
    Applied,
};

struct CommandPoll {
    std::optional<AsyncCommandOffer> offer;
    CommandReportDisposition report = CommandReportDisposition::None;
    std::optional<TerminalSize> terminal = std::nullopt;
};

class CommandRegistry {
public:
    void Reset(const std::string& clientId);
    bool Submit(const std::string& clientId, AsyncCommandOffer offer);
    void ResizeTerminal(const std::string& clientId, TerminalSize size);
    bool Cancel(const std::string& clientId);
    bool SendInput(
        const std::string& clientId,
        std::string_view taskId,
        std::string text);
    std::optional<AsyncCommandStatus> Status(
        const std::string& clientId) const;
    CommandPoll Poll(
        const std::string& clientId,
        const std::optional<AsyncCommandEvent>& event,
        const std::optional<AsyncCommandProgress>& progress = std::nullopt);

private:
    struct ClientTasks {
        std::optional<TerminalSize> terminal;
        std::optional<AsyncCommandOffer> active;
        std::optional<AsyncCommandStatus> lastCompleted;
        std::uint32_t sequence = 0;
        std::uint32_t inputSequence = 0;
        std::uint32_t offeredInput = 0;
        std::uint32_t lastLine = 0;
        std::deque<AsyncCommandInput> pending;
        AsyncCommandProgress progress;

        void UpdateProgress(const AsyncCommandProgress& report);

        CommandReportDisposition Apply(
            const AsyncCommandEvent& event);
    };

    mutable std::mutex mutex_;
    std::unordered_map<std::string, ClientTasks> clients_;
};
