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

// Removes the echoed input line and final private separators without rewriting output bytes.
class ShellCommandOutputFilter {
public:
    explicit ShellCommandOutputFilter(std::string_view echo);
    void Append(std::string_view bytes, std::string& output);
    void Flush(std::string& output);
    void Finish(std::string& output);

private:
    void AppendWithTail(std::string_view bytes, std::string& output);

    std::string echo_;
    std::string prefix_;
    std::string tail_;
    bool pendingEcho_ = true;
};

std::string CreateShellPromptToken(std::uint32_t processId);
std::string CreateShellInstanceId(std::uint32_t processId);
std::string BuildShellPromptValue(
    std::string_view promptToken, bool showDirectory = false);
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
