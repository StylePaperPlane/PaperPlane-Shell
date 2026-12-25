#include "shell_protocol.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <random>
#include <utility>

namespace {

constexpr std::string_view kCompletionTerminator = ":END";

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

std::string BuildShellPromptValue(std::string_view promptToken, bool showDirectory) {
    // Start control prompts at column zero, independently of the previous
    // program's final line length. ConPTY must not wrap inside the token.
    return "$_" +
        std::string(promptToken.substr(0, promptToken.size() - 1)) +
        "$G" + (showDirectory ? "$_$P$G" : "");
}

std::string BuildShellPromptCommand(std::string_view promptToken, bool showDirectory) {
    return "prompt " + BuildShellPromptValue(promptToken, showDirectory);
}

std::string BuildShellCommandLine(
    std::string_view command,
    std::string_view promptToken,
    bool showDirectory) {
    // PROMPT is an environment variable. Clear the private value before
    // running a command so an opaque child cmd cannot emit its parent's token.
    return "prompt $P$G & " + std::string(command) +
        " & " +
        BuildShellPromptCommand(promptToken, showDirectory);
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
    // Cmd echoes the input line in some ConPTY modes. The caret disappears
    // during evaluation, so only actual command output has the full marker.
    return "@echo " + std::string(marker.substr(0, 1)) + "^" +
        std::string(marker.substr(1)) + ":%ERRORLEVEL%" +
        std::string(kCompletionTerminator);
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
    // ConPTY may move the cursor to the next prompt without writing LF.
    const auto statusBoundary = raw.find_first_of("\r\n\x1b", statusStart);
    const auto terminator = raw.find(kCompletionTerminator, statusStart);
    const bool framed = terminator != std::string_view::npos &&
        terminator < statusBoundary;
    const auto lineEnd = raw.find('\n', statusStart);
    if (!framed && lineEnd == std::string_view::npos) {
        return std::nullopt;
    }

    ShellCompletionLine result;
    result.markerPosition = markerPosition;
    result.consumed = framed ? terminator + kCompletionTerminator.size() : lineEnd + 1;

    const auto statusEnd = framed ? terminator : statusBoundary;
    auto status = raw.substr(statusStart, statusEnd - statusStart);
    if (!status.empty() && status.front() == ':') {
        status.remove_prefix(1);
    }
    if (status.starts_with('-')) {
        std::int32_t exitCode = 0;
        const auto parsed = std::from_chars(status.data(), status.data() + status.size(), exitCode);
        if (parsed.ec == std::errc{} && parsed.ptr == status.data() + status.size()) {
            result.exitCode = static_cast<std::uint32_t>(exitCode);
        }
    } else if (!status.empty()) {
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

ShellCommandOutputFilter::ShellCommandOutputFilter(std::string_view echo)
    : echo_(echo) {
    echo_ += "\r\n";
}

void ShellCommandOutputFilter::Append(
    std::string_view bytes,
    std::string& output) {
    if (pendingEcho_) {
        prefix_.append(bytes);
        if (prefix_.size() < echo_.size() && echo_.starts_with(prefix_)) {
            return;
        }
        pendingEcho_ = false;
        if (prefix_.starts_with(echo_)) {
            prefix_.erase(0, echo_.size());
        }
        const auto ready = std::exchange(prefix_, {});
        AppendWithTail(ready, output);
        return;
    }
    AppendWithTail(bytes, output);
}

void ShellCommandOutputFilter::Finish(std::string& output) {
    if (pendingEcho_) {
        pendingEcho_ = false;
        if (prefix_.starts_with(echo_)) {
            prefix_.erase(0, echo_.size());
        }
        tail_.append(prefix_);
        prefix_.clear();
    }
    if (tail_.ends_with("\r\n\r\n")) {
        tail_.resize(tail_.size() - 4);
    }
    Flush(output);
}

void ShellCommandOutputFilter::Flush(std::string& output) {
    output.append(tail_);
    tail_.clear();
}

void ShellCommandOutputFilter::AppendWithTail(
    std::string_view bytes,
    std::string& output) {
    tail_.append(bytes);
    // Only a trailing line-break run can belong to the private prompt separator.
    std::size_t lineBytes = 0;
    while (lineBytes < tail_.size() &&
        lineBytes < 4 &&
        (tail_[tail_.size() - 1 - lineBytes] == '\r' ||
            tail_[tail_.size() - 1 - lineBytes] == '\n')) {
        ++lineBytes;
    }
    if (lineBytes == tail_.size()) {
        return;
    }
    const auto ready = tail_.size() - lineBytes;
    output.append(tail_, 0, ready);
    tail_.erase(0, ready);
}
