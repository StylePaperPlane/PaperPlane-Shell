#include "shell_protocol.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <random>

namespace {

std::uint64_t NextShellControlId() {
    static std::atomic<std::uint64_t> counter{0};
    static const std::uint64_t processEntropy =
        static_cast<std::uint64_t>(std::random_device{}()) ^
        static_cast<std::uint64_t>(
            std::chrono::steady_clock::now().time_since_epoch().count());
    return processEntropy ^ (++counter * 0x9E3779B97F4A7C15ULL);
}

std::string ControlSuffix() {
    char text[32] = {};
    std::snprintf(
        text,
        sizeof(text),
        "%016llx",
        static_cast<unsigned long long>(NextShellControlId()));
    return text;
}

std::string QuoteShellPath(std::string_view path) {
    std::string quoted;
    quoted.reserve(path.size() + 2);
    quoted.push_back('"');
    for (const char character : path) {
        // Percent expansion happens inside quotes. Doubling preserves literal
        // percent signs in uncommon temporary-directory names.
        if (character == '%') {
            quoted.push_back('%');
        }
        quoted.push_back(character);
    }
    quoted.push_back('"');
    return quoted;
}

}  // namespace

std::string CreateShellPromptToken(std::uint32_t processId) {
    return "__RPC_SHELL_" + std::to_string(processId) + "_" +
        ControlSuffix() + "_PROMPT__>";
}

std::string CreateShellInstanceId(std::uint32_t processId) {
    return std::to_string(processId) + "-" + ControlSuffix();
}

std::string BuildShellPromptCommand(std::string_view promptToken) {
    return "prompt " +
        std::string(promptToken.substr(0, promptToken.size() - 1)) +
        "$G";
}

std::string BuildShellCommandLine(
    std::string_view command,
    std::string_view promptToken) {
    return std::string(command) +
        " & " +
        BuildShellPromptCommand(promptToken);
}

std::string BuildShellDirectoryProbeCommand(std::string_view path) {
    return "cd > " + QuoteShellPath(path);
}

std::string BuildShellDirectoryReadyCommand(
    std::string_view path,
    std::string_view promptToken) {
    return BuildShellDirectoryProbeCommand(path) +
        " & " +
        BuildShellPromptCommand(promptToken);
}

std::string BuildShellMarker(std::string_view taskId) {
    return "__RPC_ASYNC_DONE_" + std::string(taskId) + "__";
}

std::string BuildShellMarkerCommand(std::string_view marker) {
    return "@echo " + std::string(marker) + ":%ERRORLEVEL%";
}

std::optional<std::size_t> FindShellToken(
    std::string_view raw,
    std::string_view token) {
    const auto position = raw.find(token);
    if (position == std::string_view::npos) {
        return std::nullopt;
    }
    return position;
}

std::size_t PendingShellTokenPrefixLength(
    std::string_view raw,
    std::string_view token) {
    if (token.empty()) {
        return 0;
    }
    const std::size_t maximum =
        (std::min)(raw.size(), token.size() - 1);
    for (std::size_t length = maximum; length != 0; --length) {
        if (raw.substr(raw.size() - length) ==
            token.substr(0, length)) {
            return length;
        }
    }
    return 0;
}

std::optional<ShellCompletionLine> ParseShellCompletionLine(
    std::string_view raw,
    std::string_view marker) {
    const auto markerPosition = raw.find(marker);
    if (markerPosition == std::string_view::npos) {
        return std::nullopt;
    }

    const auto statusStart = markerPosition + marker.size();
    const auto lineEnd = raw.find('\n', statusStart);
    if (lineEnd == std::string_view::npos) {
        return std::nullopt;
    }

    ShellCompletionLine result;
    result.markerPosition = markerPosition;
    result.consumed = lineEnd + 1;

    std::size_t statusEnd = lineEnd;
    if (statusEnd > statusStart && raw[statusEnd - 1] == '\r') {
        --statusEnd;
    }
    auto status = raw.substr(statusStart, statusEnd - statusStart);
    if (!status.empty() && status.front() == ':') {
        status.remove_prefix(1);
    }
    if (!status.empty()) {
        std::uint32_t exitCode = 0;
        const auto parsed = std::from_chars(
            status.data(),
            status.data() + status.size(),
            exitCode);
        if (parsed.ec == std::errc{} &&
            parsed.ptr == status.data() + status.size()) {
            result.exitCode = exitCode;
        }
    }
    return result;
}
