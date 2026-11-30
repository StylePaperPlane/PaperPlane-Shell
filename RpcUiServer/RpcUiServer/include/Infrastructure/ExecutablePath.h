#pragma once

#include <windows.h>
#include <filesystem>

namespace rpc::ui {

inline std::filesystem::path ApplicationPath() {
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size()) return {};
    path.resize(length);
    return path;
}

}
