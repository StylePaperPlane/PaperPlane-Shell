#pragma once

#include <optional>
#include <string>
#include <string_view>

enum class ShellKind { Cmd, WindowsPowerShell, PowerShell };

// Recognizes direct interactive launches, not commands/scripts or compound lines.
// The parent dialect determines quoting of the initialization argument.
struct ShellLaunchCommand {
    ShellKind kind;
    std::string command;
};

std::optional<ShellLaunchCommand> PrepareShellLaunch(
    std::string_view input, ShellKind parent, std::string_view promptToken);
