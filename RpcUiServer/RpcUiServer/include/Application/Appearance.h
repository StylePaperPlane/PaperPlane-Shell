#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace rpc::ui {

enum class AppTheme : std::uint32_t { System, Dark, Light };
enum class ShellColor { Background, Foreground, Highlight, Command, Variable, String, Number, Operator, Comment };

struct ShellSyntaxPalette {
    std::uint32_t command;
    std::uint32_t variable;
    std::uint32_t string;
    std::uint32_t number;
    std::uint32_t operatorColor;
    std::uint32_t comment;
    bool operator==(const ShellSyntaxPalette&) const = default;
};

struct ShellPalette {
    std::uint32_t background;
    std::uint32_t foreground;
    std::uint32_t highlight;
    ShellSyntaxPalette syntax;
    bool operator==(const ShellPalette&) const = default;
};

inline constexpr std::array kPalettes{
    ShellPalette{0x141A23, 0xDCE5EE, 0x75D5B0, {0x8BBEFF, 0x86D9C1, 0xFFB983, 0xE7D38B, 0xDDB6FF, 0x9EBA9B}},
    ShellPalette{0x211911, 0xF1DAC2, 0xFFC36B, {0xFFD082, 0x99DCC3, 0xFFAA8F, 0xFFF1AB, 0xE2ADEB, 0xB4B48C}},
    ShellPalette{0xF6F4EE, 0x342F28, 0x005B85, {0x185A99, 0x00674F, 0x894009, 0x775515, 0x733C99, 0x456647}}
};
inline constexpr std::array<std::wstring_view, 3> kShellFonts{
    L"Cascadia Mono", L"Consolas", L"Courier New"
};
inline constexpr auto kCustomPalette = static_cast<std::uint32_t>(kPalettes.size());

struct Appearance {
    AppTheme theme = AppTheme::System;
    std::uint32_t paletteIndex = 0;
    ShellPalette customPalette = kPalettes[0];
    std::uint32_t font = 0;

    const ShellPalette& Palette() const;
    std::uint32_t Color(ShellColor field) const;
    void SetColor(ShellColor field, std::uint32_t rgb);
};

}
