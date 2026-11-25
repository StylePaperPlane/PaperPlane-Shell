#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

struct ShellCompletionLine {
    std::size_t markerPosition = 0;
    std::size_t consumed = 0;
    std::optional<std::uint32_t> exitCode;
};

std::string CreateShellPromptToken(std::uint32_t processId);
std::string CreateShellInstanceId(std::uint32_t processId);
std::string BuildShellPromptCommand(
    std::string_view promptToken, bool showDirectory = false);
std::string BuildShellCommandLine(
    std::string_view command,
    std::string_view promptToken,
    bool showDirectory = false);
std::string BuildShellDirectoryProbeCommand(std::string_view path);
std::string BuildShellDirectoryReadyCommand(
    std::string_view path,
    std::string_view promptToken);
std::string BuildShellMarker(std::string_view taskId);
std::string BuildShellMarkerCommand(std::string_view marker);

std::optional<std::size_t> FindShellToken(
    std::string_view raw,
    std::string_view token);

std::size_t PendingShellTokenPrefixLength(
    std::string_view raw,
    std::string_view token);

std::optional<ShellCompletionLine> ParseShellCompletionLine(
    std::string_view raw,
    std::string_view marker);
