#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

inline constexpr std::size_t kAsyncCommandOutputBufferLimit = 64 * 1024;
inline constexpr std::size_t kAsyncCommandMaxLength = 8 * 1024;
inline constexpr std::size_t kAsyncCommandInputMaxLength = 4 * 1024;
inline constexpr std::size_t kShellInstanceIdMaxLength = 64;
inline constexpr std::size_t kShellWorkingDirectoryMaxLength = 32 * 1024;

// Session state reported by the process that actually owns the persistent
// shell. An empty workingDirectory means the directory is not currently known.
struct AsyncShellDirectory {
    std::uint64_t generation = 0;
    std::string instanceId;
    std::string workingDirectory;
};

struct AsyncCommandInput {
    std::uint32_t id = 0;
    std::string text;
};

struct AsyncCommandOffer {
    std::string id;
    std::string command;
    std::optional<std::uint32_t> timeoutSeconds;
    bool cancelRequested = false;
    std::optional<AsyncCommandInput> input;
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
