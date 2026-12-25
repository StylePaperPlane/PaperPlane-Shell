#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

inline constexpr std::size_t kAsyncCommandOutputBufferLimit = 64 * 1024;
inline constexpr std::size_t kAsyncCommandMaxLength = 8 * 1024;
inline constexpr std::size_t kAsyncCommandInputMaxLength = 4 * 1024;
inline constexpr std::size_t kAsyncCommandInputQueueLimit = 64;
inline constexpr std::size_t kShellInstanceIdMaxLength = 64;
inline constexpr std::size_t kShellWorkingDirectoryMaxLength = 32 * 1024;
// A sequenced input intent. The client session owner decides whether to
// interrupt foreground work or leave an idle nested shell.
inline constexpr std::string_view kAsyncCommandInterruptInput = "\x03";

struct AsyncCommandProgress {
    std::string taskId;
    std::uint32_t receivedInput = 0;
    std::uint32_t appliedInput = 0;
    std::uint32_t idlePrompt = 0;
};

// Session state reported by the process that actually owns the persistent
// shell. An empty workingDirectory means the directory is not currently known.
struct AsyncShellDirectory {
    std::uint64_t generation = 0;
    std::string instanceId;
    std::string workingDirectory;
    // Carried by the existing heartbeat snapshot, separately from directory data.
    std::optional<AsyncCommandProgress> commandProgress = std::nullopt;
};

struct AsyncCommandInput {
    std::uint32_t id = 0;
    std::string text;
    // A nonzero value permits leaving only the matching idle prompt.
    std::uint32_t idlePrompt = 0;
};

enum class ShellCodePage : std::uint32_t { Utf8 = 65001, Gbk = 936 };

struct ShellCommandOptions {
    std::optional<std::uint32_t> timeoutSeconds;
    ShellCodePage codePage = ShellCodePage::Utf8;
};

struct AsyncCommandOffer {
    std::string id;
    std::string command;
    std::optional<std::uint32_t> timeoutSeconds;
    bool cancelRequested = false;
    std::optional<AsyncCommandInput> input;
    ShellCodePage codePage = ShellCodePage::Utf8;
};

struct AsyncCommandCompletion {
    std::string outcome;
    std::optional<std::uint32_t> exitCode;
    std::uint32_t win32Error = 0;
};

enum class AsyncCommandEventKind {
    Accepted,
    Output,
    Completed,
};

struct AsyncCommandEvent {
    std::string taskId;
    std::uint32_t sequence = 0;
    AsyncCommandEventKind kind = AsyncCommandEventKind::Accepted;
    std::string output;
    std::optional<AsyncCommandCompletion> completion;
    bool truncated = false;
};

struct AsyncCommandAcknowledgment {
    std::string taskId;
    std::uint32_t sequence = 0;
};
