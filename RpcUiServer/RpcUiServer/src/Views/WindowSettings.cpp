#include "pch.h"
#include "Views/WindowSettings.h"

#include <cmath>

namespace rpc::ui::views {
using namespace winrt;
using namespace winrt::Microsoft::UI::Xaml;
using namespace Controls;
using winrt::Microsoft::UI::Windowing::AppWindow;

WindowSettings::WindowSettings(FrameworkElement root, AppWindow window, std::shared_ptr<WindowDialogs> dialogs,
    std::unique_ptr<SettingsStore> store,
    std::function<void(const GeneralPreferences&)> generalChanged,
    std::function<void(const Appearance&, bool)> appearanceChanged)
    : root_(std::move(root)), window_(std::move(window)), dialogs_(std::move(dialogs)), store_(std::move(store)),
      generalChanged_(std::move(generalChanged)), appearanceChanged_(std::move(appearanceChanged)),
      general_(store_->LoadGeneralPreferences()), appearance_(store_->LoadAppearance()), highContrast_(accessibility_.HighContrast()) {
    ApplyAppearance();
    ApplyGeneralPreferences();
    generalChanged_(general_);

    constexpr std::array toggles{L"AutoStartChoice", L"MinimizeToTrayChoice", L"MinimizeOnCloseChoice",
        L"NotifyOnlineChoice", L"NotifyOfflineChoice"};
    for (std::size_t i = 0; i < toggles.size(); ++i) {
        toggled_[i] = Find<ToggleSwitch>(toggles[i]).Toggled(auto_revoke,
            [this](const auto& sender, const auto&) { ChangeToggles(sender); });
    }
    valuesChanged_[0] = Find<NumberBox>(L"CorePortChoice").ValueChanged(auto_revoke,
        [this](const auto&, const NumberBoxValueChangedEventArgs& args) { ChangeCorePort(args.NewValue()); });
    valuesChanged_[1] = Find<NumberBox>(L"CommandTimeoutChoice").ValueChanged(auto_revoke,
        [this](const auto&, const NumberBoxValueChangedEventArgs& args) { ChangeCommandTimeout(args.NewValue()); });
    codePageChanged_ = Find<ComboBox>(L"CodePageChoice").SelectionChanged(auto_revoke,
        [this](const Windows::Foundation::IInspectable& sender, const auto&) {
            const auto index = sender.as<ComboBox>().SelectedIndex();
            if (updatingGeneral_ || index < 0) return;
            auto preferences = general_;
            preferences.codePage = index == 1 ? ShellCodePage::Gbk : ShellCodePage::Utf8;
            SaveGeneralPreferences(preferences);
        });
    BindAppearanceControls();
}

void WindowSettings::PollContrast() {
    const bool contrast = accessibility_.HighContrast();
    if (std::exchange(highContrast_, contrast) != contrast) ApplyAppearance();
}

void WindowSettings::ShowNotice(hstring const& message, bool show) {
    const auto notice = Find<InfoBar>(L"SettingsNotice");
    notice.Message(message);
    notice.IsOpen(show);
}

void WindowSettings::ApplyGeneralPreferences() {
    updatingGeneral_ = true;
    Find<ToggleSwitch>(L"AutoStartChoice").IsOn(store_->IsAutoStartEnabled());
    Find<ToggleSwitch>(L"MinimizeToTrayChoice").IsOn(general_.minimizeToTray);
    Find<ToggleSwitch>(L"MinimizeOnCloseChoice").IsOn(general_.minimizeOnClose);
    Find<ToggleSwitch>(L"NotifyOnlineChoice").IsOn(general_.notifyDeviceOnline);
    Find<ToggleSwitch>(L"NotifyOfflineChoice").IsOn(general_.notifyDeviceOffline);
    Find<NumberBox>(L"CorePortChoice").Value(general_.corePort);
    Find<NumberBox>(L"CommandTimeoutChoice").Value(general_.commandTimeoutSeconds);
    Find<ComboBox>(L"CodePageChoice").SelectedIndex(general_.codePage == ShellCodePage::Gbk ? 1 : 0);
    updatingGeneral_ = false;
}

void WindowSettings::SaveGeneralPreferences(const GeneralPreferences& preferences) {
    const bool saved = store_->SaveGeneralPreferences(preferences);
    if (saved) {
        general_ = preferences;
        generalChanged_(general_);
    } else {
        ApplyGeneralPreferences();
    }
    ShowNotice(L"无法保存通用设置。", !saved);
}

void WindowSettings::ChangeToggles(const Windows::Foundation::IInspectable& sender) {
    if (updatingGeneral_) return;
    const auto autoStart = Find<ToggleSwitch>(L"AutoStartChoice");
    if (sender == autoStart) {
        const bool saved = store_->SetAutoStartEnabled(autoStart.IsOn());
        if (!saved) ApplyGeneralPreferences();
        ShowNotice(L"无法更新开机自启设置。", !saved);
        return;
    }

    auto preferences = general_;
    preferences.minimizeToTray = Find<ToggleSwitch>(L"MinimizeToTrayChoice").IsOn();
    preferences.minimizeOnClose = Find<ToggleSwitch>(L"MinimizeOnCloseChoice").IsOn();
    preferences.notifyDeviceOnline = Find<ToggleSwitch>(L"NotifyOnlineChoice").IsOn();
    preferences.notifyDeviceOffline = Find<ToggleSwitch>(L"NotifyOfflineChoice").IsOn();
    SaveGeneralPreferences(preferences);
}

void WindowSettings::ChangeCorePort(double port) {
    if (updatingGeneral_) return;
    if (!std::isfinite(port) || std::trunc(port) != port || port < 1 || port > UINT16_MAX) {
        ApplyGeneralPreferences();
        ShowNotice(L"端口必须是 1 到 65535 之间的整数。", true);
        return;
    }
    auto preferences = general_;
    preferences.corePort = static_cast<std::uint16_t>(port);
    SaveGeneralPreferences(preferences);
}

void WindowSettings::ChangeCommandTimeout(double seconds) {
    if (updatingGeneral_) return;
    if (!std::isfinite(seconds) || std::trunc(seconds) != seconds || seconds < 0 || seconds > UINT32_MAX) {
        ApplyGeneralPreferences();
        ShowNotice(L"命令超时必须是非负整数。", true);
        return;
    }
    auto preferences = general_;
    preferences.commandTimeoutSeconds = static_cast<std::uint32_t>(seconds);
    SaveGeneralPreferences(preferences);
}

}
