#include <Windows.h>
#include <algorithm>
#include "Infrastructure/RegistrySettingsStore.h"

#pragma comment(lib, "Advapi32.lib")

namespace rpc::ui {
namespace {

constexpr wchar_t kSettingsKey[] = L"Software\\RpcUiServer";
constexpr wchar_t kAppearanceValue[] = L"Appearance.v2";
constexpr wchar_t kLegacyAppearanceValue[] = L"Appearance.v1";

}

Appearance RegistrySettingsStore::LoadAppearance() const {
    std::array<std::uint32_t, 12> data{};
    DWORD size = static_cast<DWORD>(sizeof(data));
    auto status = RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, kAppearanceValue, RRF_RT_REG_BINARY,
        nullptr, data.data(), &size);
    const bool legacy = status == ERROR_FILE_NOT_FOUND;
    if (legacy) {
        size = 6 * sizeof(std::uint32_t);
        status = RegGetValueW(HKEY_CURRENT_USER, kSettingsKey, kLegacyAppearanceValue, RRF_RT_REG_BINARY,
            nullptr, data.data(), &size);
    }
    if (status != ERROR_SUCCESS || size != (legacy ? 6 * sizeof(std::uint32_t) : sizeof(data)) ||
        data[0] > static_cast<std::uint32_t>(AppTheme::Light) ||
        data[1] > kCustomPalette || data[2] > 0xFFFFFF ||
        data[3] > 0xFFFFFF || data[4] > 0xFFFFFF || data[5] >= kShellFonts.size() ||
        std::any_of(data.begin() + 6, data.end(), [](auto value) { return value > 0xFFFFFF; })) {
        return {};
    }
    const auto background = data[2];
    const bool dark = 299 * ((background >> 16) & 255) + 587 * ((background >> 8) & 255) + 114 * (background & 255) < 128000;
    const auto syntax = legacy ? kPalettes[dark ? 0 : 2].syntax :
        ShellSyntaxPalette{data[6], data[7], data[8], data[9], data[10], data[11]};
    return {static_cast<AppTheme>(data[0]), data[1], {background, data[3], data[4], syntax}, data[5]};
}

bool RegistrySettingsStore::SaveAppearance(const Appearance& appearance) {
    const auto& syntax = appearance.customPalette.syntax;
    const std::array data{static_cast<std::uint32_t>(appearance.theme), appearance.paletteIndex,
        appearance.customPalette.background, appearance.customPalette.foreground,
        appearance.customPalette.highlight, appearance.font, syntax.command, syntax.variable,
        syntax.string, syntax.number, syntax.operatorColor, syntax.comment};
    return RegSetKeyValueW(HKEY_CURRENT_USER, kSettingsKey, kAppearanceValue,
        REG_BINARY, data.data(), static_cast<DWORD>(sizeof(data))) == ERROR_SUCCESS;
}

}
