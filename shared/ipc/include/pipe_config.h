#pragma once

#include <algorithm>
#include <string_view>

namespace server_ipc {
inline constexpr char kDefaultPipeName[] = "PaperPlane-Shel.Core.v1";

inline bool IsValidPipeName(std::string_view name) {
    return !name.empty() && name.size() <= 128 &&
        std::all_of(name.begin(), name.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        });
}
} // namespace server_ipc
