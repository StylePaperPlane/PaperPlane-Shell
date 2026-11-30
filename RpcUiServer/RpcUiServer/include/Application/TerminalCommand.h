#pragma once

#include <algorithm>
#include <string_view>

namespace rpc::ui {

enum class ShellDialect { Cmd, PowerShell };

inline ShellDialect DialectForPrompt(std::string_view prompt) {
    return prompt.starts_with("PS ") ? ShellDialect::PowerShell : ShellDialect::Cmd;
}

inline bool IsClearCommand(std::string_view text) {
    const auto start = text.find_first_not_of(" \t");
    if (start == std::string_view::npos) return false;
    const auto end = text.find_last_not_of(" \t");
    return std::ranges::equal(text.substr(start, end - start + 1), std::string_view{"clear"},
        [](char actual, char expected) { return actual == expected || actual == expected - 'a' + 'A'; });
}

}
