#pragma once

// Transport-independent host/Core contract. No RPC engine or Windows UI dependency.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "server_event_sink.h"
#include "terminal_size.h"

enum class ServerControlStatus {
    Success,
    ClientNotFound,
    ClientOffline,
    ClientUnsupported,
    Busy,
    InvalidRequest,
    InternalError,
};

struct ServerTaskSnapshot {
    std::string taskId;
    std::string command;
    std::string phase;
    std::string outcome;
};

struct SubmitCommandResult {
    ServerControlStatus status = ServerControlStatus::InternalError;
    std::string taskId;
};

class ServerControl {
public:
    virtual ~ServerControl() = default;

    virtual std::vector<ServerClientSnapshot> Clients() const = 0;
    virtual std::optional<ServerTaskSnapshot> TaskStatus(
        std::string_view clientId) const = 0;
    virtual SubmitCommandResult SubmitCommand(
        std::string_view clientId,
        std::string_view command,
        std::optional<std::uint32_t> timeoutSeconds) = 0;
    virtual bool CancelCommand(std::string_view clientId) = 0;
    virtual bool ResizeTerminal(std::string_view clientId, TerminalSize size) = 0;
    virtual bool SendInput(
        std::string_view clientId,
        std::string_view taskId,
        std::string text) = 0;
};
