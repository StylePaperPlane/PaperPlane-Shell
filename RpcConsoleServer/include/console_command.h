#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

enum class ConsoleCommandKind {
    Empty,
    ExitApplication,
    ListClients,
    SelectClient,
    LeaveClient,
    ShowStatus,
    CancelTask,
    SendInput,
    RunCommand,
    Help,
    Invalid,
};

struct ConsoleCommand {
    ConsoleCommandKind kind = ConsoleCommandKind::Empty;
    std::string target;
    std::string taskId;
    std::string input;
    std::string command;
    std::optional<std::uint32_t> timeoutSeconds;
    std::string error;
};

ConsoleCommand ParseConsoleCommand(
    std::string_view input,
    bool clientSelected,
    bool taskActive = false);
