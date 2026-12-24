#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

struct TerminalSize {
    int columns = 80;
    int rows = 25;
    static constexpr int maxColumns = 1024;
    static constexpr int maxRows = 512;

    bool operator==(const TerminalSize&) const = default;

    static constexpr TerminalSize Fit(int width, int height) {
        return {std::clamp(width, 2, maxColumns), std::clamp(height, 1, maxRows)};
    }

    constexpr std::uint32_t Packed() const {
        return (static_cast<std::uint32_t>(rows) << 16) | static_cast<std::uint32_t>(columns);
    }

    static constexpr std::optional<TerminalSize> Decode(std::uint32_t value) {
        const TerminalSize size{static_cast<int>(value & 0xffff), static_cast<int>(value >> 16)};
        if (Fit(size.columns, size.rows) != size) return std::nullopt;
        return size;
    }
};
