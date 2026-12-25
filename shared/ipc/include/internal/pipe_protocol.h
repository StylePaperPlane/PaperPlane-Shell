#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "server_control.h"

namespace server_ipc::wire {

inline constexpr std::uint32_t kVersion = 5;
inline constexpr std::uint32_t kMaxFrame = 1024 * 1024;
enum class Kind : std::uint32_t {
    Hello = 1, Clients, TaskStatus, Submit, Cancel, Input, ResizeTerminal,
    Connected = 0x100, Disconnected, ClientUpdated, CommandEvent,
};
inline constexpr std::uint32_t kResponse = 0x80000000;

class Writer {
public:
    void U32(std::uint32_t value) {
        for (int i = 0; i < 4; ++i) bytes += static_cast<char>(value >> (8 * i));
    }
    void U64(std::uint64_t value) {
        for (int i = 0; i < 8; ++i) bytes += static_cast<char>(value >> (8 * i));
    }
    void Bool(bool value) { U32(value ? 1 : 0); }
    void String(std::string_view value) {
        if (value.size() > kMaxFrame) throw std::runtime_error("IPC string too large");
        U32(static_cast<std::uint32_t>(value.size()));
        bytes.append(value);
    }
    std::string bytes;
};

class Reader {
public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {}
    std::uint32_t U32() {
        if (bytes_.size() < 4) throw std::runtime_error("Truncated IPC integer");
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i)
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes_[i])) << (8 * i);
        bytes_.remove_prefix(4);
        return value;
    }
    std::uint64_t U64() {
        if (bytes_.size() < 8) throw std::runtime_error("Truncated IPC integer");
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i)
            value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes_[i])) << (8 * i);
        bytes_.remove_prefix(8);
        return value;
    }
    bool Bool() {
        const auto value = U32();
        if (value > 1) throw std::runtime_error("Invalid IPC boolean");
        return value != 0;
    }
    std::string String() {
        const auto size = U32();
        if (size > bytes_.size()) throw std::runtime_error("Truncated IPC string");
        std::string result(bytes_.substr(0, size));
        bytes_.remove_prefix(size);
        return result;
    }
    void End() const {
        if (!bytes_.empty()) throw std::runtime_error("Trailing IPC data");
    }
private:
    std::string_view bytes_;
};

inline Writer Message(Kind kind, std::uint32_t id = 0, bool response = false) {
    Writer result;
    result.U32(kVersion);
    result.U32(static_cast<std::uint32_t>(kind) | (response ? kResponse : 0));
    result.U32(id);
    return result;
}

inline void Encode(Writer& out, const ServerClientSnapshot& value) {
    out.String(value.id);
    out.U32(static_cast<std::uint32_t>(value.sessionIndex));
    out.Bool(value.authenticated);
    out.Bool(value.asyncCommandsReady);
    out.String(value.shellDirectory.instanceId);
    out.U64(value.shellDirectory.generation);
    out.String(value.shellDirectory.workingDirectory);
    out.U64(value.onlineSinceUnixSeconds);
    out.String(value.hostName);
    out.String(value.ipAddress);
}
inline ServerClientSnapshot Client(Reader& in) {
    ServerClientSnapshot value;
    value.id = in.String();
    value.sessionIndex = static_cast<int>(in.U32());
    value.authenticated = in.Bool();
    value.asyncCommandsReady = in.Bool();
    value.shellDirectory.instanceId = in.String();
    value.shellDirectory.generation = in.U64();
    value.shellDirectory.workingDirectory = in.String();
    value.onlineSinceUnixSeconds = in.U64();
    value.hostName = in.String();
    value.ipAddress = in.String();
    return value;
}
inline void Encode(Writer& out, const ServerTaskSnapshot& value) {
    out.String(value.taskId); out.String(value.command);
    out.String(value.phase); out.String(value.outcome);
}
inline ServerTaskSnapshot Task(Reader& in) {
    ServerTaskSnapshot value;
    value.taskId = in.String(); value.command = in.String();
    value.phase = in.String(); value.outcome = in.String();
    return value;
}
inline void Encode(Writer& out, const AsyncCommandEvent& value) {
    out.String(value.taskId); out.U32(value.sequence);
    out.U32(static_cast<std::uint32_t>(value.kind));
    out.String(value.output); out.Bool(value.truncated);
    out.Bool(value.completion.has_value());
    if (value.completion) {
        out.String(value.completion->outcome);
        out.Bool(value.completion->exitCode.has_value());
        if (value.completion->exitCode) out.U32(*value.completion->exitCode);
        out.U32(value.completion->win32Error);
    }
}
inline AsyncCommandEvent Event(Reader& in) {
    AsyncCommandEvent value;
    value.taskId = in.String(); value.sequence = in.U32();
    const auto kind = in.U32();
    if (kind > 2) throw std::runtime_error("Invalid IPC event kind");
    value.kind = static_cast<AsyncCommandEventKind>(kind);
    value.output = in.String(); value.truncated = in.Bool();
    if (in.Bool()) {
        AsyncCommandCompletion completion;
        completion.outcome = in.String();
        if (in.Bool()) completion.exitCode = in.U32();
        completion.win32Error = in.U32();
        value.completion = std::move(completion);
    }
    return value;
}

} // namespace server_ipc::wire
