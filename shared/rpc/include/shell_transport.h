#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "terminal_size.h"

namespace rpc::shell_transport {

enum class FrameKind : std::uint8_t {
    Input = 1,
    Interrupt,
    Resize,
};

struct Frame {
    FrameKind kind = FrameKind::Input;
    std::string payload;
};

inline constexpr std::size_t kHeaderSize = 5;
inline constexpr std::size_t kMaxPayload = 1024 * 1024;

inline std::string Encode(FrameKind kind, std::string_view payload) {
    std::string frame;
    frame.reserve(kHeaderSize + payload.size());
    frame.push_back(static_cast<char>(kind));
    const auto length = static_cast<std::uint32_t>(payload.size());
    for (int shift = 0; shift < 32; shift += 8)
        frame.push_back(static_cast<char>(length >> shift));
    frame.append(payload);
    return frame;
}

inline std::string Input(std::string_view bytes) {
    return Encode(FrameKind::Input, bytes);
}

inline std::string Interrupt() {
    return Encode(FrameKind::Interrupt, {});
}

inline std::string Resize(TerminalSize size) {
    const std::uint32_t packed = size.Packed();
    char payload[4]{};
    for (int shift = 0; shift < 32; shift += 8)
        payload[shift / 8] = static_cast<char>(packed >> shift);
    return Encode(FrameKind::Resize, std::string_view(payload, sizeof(payload)));
}

enum class TakeResult {
    NeedMore,
    Frame,
    Invalid,
};

inline TakeResult Take(std::string& bytes, Frame& frame) {
    if (bytes.size() < kHeaderSize) return TakeResult::NeedMore;
    const auto kind = static_cast<std::uint8_t>(bytes[0]);
    if (kind < static_cast<std::uint8_t>(FrameKind::Input) ||
        kind > static_cast<std::uint8_t>(FrameKind::Resize)) return TakeResult::Invalid;

    std::uint32_t length = 0;
    for (int index = 0; index < 4; ++index)
        length |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[index + 1])) << (index * 8);
    if (length > kMaxPayload) return TakeResult::Invalid;
    if (bytes.size() < kHeaderSize + length) return TakeResult::NeedMore;

    Frame decoded;
    decoded.kind = static_cast<FrameKind>(kind);
    decoded.payload.assign(bytes, kHeaderSize, length);
    if (decoded.kind == FrameKind::Resize) {
        if (decoded.payload.size() != 4) return TakeResult::Invalid;
        std::uint32_t packed = 0;
        for (int index = 0; index < 4; ++index)
            packed |= static_cast<std::uint32_t>(static_cast<unsigned char>(decoded.payload[index])) << (index * 8);
        if (!TerminalSize::Decode(packed)) return TakeResult::Invalid;
    } else if (decoded.kind == FrameKind::Interrupt && !decoded.payload.empty()) {
        return TakeResult::Invalid;
    }
    bytes.erase(0, kHeaderSize + length);
    frame = std::move(decoded);
    return TakeResult::Frame;
}

inline std::optional<TerminalSize> DecodeResize(const Frame& frame) {
    if (frame.kind != FrameKind::Resize || frame.payload.size() != 4) return std::nullopt;
    std::uint32_t packed = 0;
    for (int index = 0; index < 4; ++index) {
        packed |= static_cast<std::uint32_t>(
            static_cast<unsigned char>(frame.payload[index])) << (index * 8);
    }
    return TerminalSize::Decode(packed);
}

}
