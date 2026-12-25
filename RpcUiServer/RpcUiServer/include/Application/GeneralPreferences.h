#pragma once

#include <cstdint>

#include "async_command_types.h"

namespace rpc::ui {

inline constexpr std::uint16_t kDefaultCorePort = 49379;

struct GeneralPreferences {
    std::uint16_t corePort = kDefaultCorePort;
    std::uint32_t commandTimeoutSeconds = 0;
    bool minimizeToTray = false;
    bool minimizeOnClose = false;
    bool notifyDeviceOnline = false;
    bool notifyDeviceOffline = false;
    ShellCodePage codePage = ShellCodePage::Utf8;
};

}
