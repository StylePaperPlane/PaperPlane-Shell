#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "async_command_types.h"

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
};

class CommandRegistry {
public:
    bool Submit(const std::string& clientId, AsyncCommandOffer offer);
    bool Cancel(const std::string& clientId);
    bool SendInput(
        const std::string& clientId,
        std::string_view taskId,
        std::string text);
    std::optional<AsyncCommandStatus> Status(
        const std::string& clientId) const;
    CommandPoll Poll(
        const std::string& clientId,
        const std::optional<AsyncCommandEvent>& event);

private:
    struct ClientTasks {
        std::optional<AsyncCommandOffer> active;
        std::optional<AsyncCommandStatus> lastCompleted;
        std::uint32_t sequence = 0;
        std::uint32_t inputSequence = 0;

        CommandReportDisposition Apply(
            const AsyncCommandEvent& event);
    };

    mutable std::mutex mutex_;
    std::unordered_map<std::string, ClientTasks> clients_;
};
