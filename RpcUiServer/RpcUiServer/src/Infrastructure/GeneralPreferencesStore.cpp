#include <windows.h>

#include <array>

#include "Infrastructure/ExecutablePath.h"
#include "Infrastructure/RegistrySettingsStore.h"

#pragma comment(lib, "Advapi32.lib")

namespace rpc::ui {
namespace {

constexpr wchar_t kSettingsKey[] = L"Software\\RpcUiServer";
constexpr wchar_t kGeneralValue[] = L"General.v1";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"PaperPlane-Shel";
constexpr DWORD kMinimizeToTray = 1;
constexpr DWORD kMinimizeOnClose = 2;
constexpr DWORD kNotifyOnline = 4;
constexpr DWORD kNotifyOffline = 8;
constexpr DWORD kGbk = 16;

}

GeneralPreferences RegistrySettingsStore::LoadGeneralPreferences() const {
    std::array<DWORD, 3> data{};
    DWORD size = sizeof(data);
    if (RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, kGeneralValue, RRF_RT_REG_BINARY,
            nullptr, data.data(), &size) != ERROR_SUCCESS ||
            (size != sizeof(DWORD) * 2 && size != sizeof(data))) return {};

    GeneralPreferences preferences;
    if (data[0] > 0 && data[0] <= UINT16_MAX) preferences.corePort = static_cast<std::uint16_t>(data[0]);
    preferences.minimizeToTray = (data[1] & kMinimizeToTray) != 0;
    preferences.minimizeOnClose = (data[1] & kMinimizeOnClose) != 0;
    preferences.notifyDeviceOnline = (data[1] & kNotifyOnline) != 0;
    preferences.notifyDeviceOffline = (data[1] & kNotifyOffline) != 0;
    if (data[1] & kGbk) preferences.codePage = ShellCodePage::Gbk;
    preferences.commandTimeoutSeconds = data[2];
    return preferences;
}

bool RegistrySettingsStore::SaveGeneralPreferences(const GeneralPreferences& preferences) {
    const std::array data{static_cast<DWORD>(preferences.corePort),
        (preferences.minimizeToTray ? kMinimizeToTray : 0) |
        (preferences.minimizeOnClose ? kMinimizeOnClose : 0) |
        (preferences.notifyDeviceOnline ? kNotifyOnline : 0) |
        (preferences.notifyDeviceOffline ? kNotifyOffline : 0) |
        (preferences.codePage == ShellCodePage::Gbk ? kGbk : 0),
        static_cast<DWORD>(preferences.commandTimeoutSeconds)};
    return RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, kGeneralValue,
        REG_BINARY, data.data(), sizeof(data)) == ERROR_SUCCESS;
}

bool RegistrySettingsStore::IsAutoStartEnabled() const {
    return RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, RRF_RT_REG_SZ,
        nullptr, nullptr, nullptr) == ERROR_SUCCESS;
}

bool RegistrySettingsStore::SetAutoStartEnabled(bool enabled) {
    if (!enabled) {
        const auto status = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND || status == ERROR_PATH_NOT_FOUND;
    }

    const auto path = ApplicationPath().native();
    const auto command = L'"' + path + L'"';
    if (path.empty() || command.size() > 260) return false;
    return RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue, REG_SZ,
        command.c_str(), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

}
