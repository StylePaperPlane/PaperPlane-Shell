#pragma once

#include <array>
#include <functional>
#include <memory>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include "Application/SettingsStore.h"

namespace rpc::ui::views {

class WindowDialogs;

class WindowSettings : public std::enable_shared_from_this<WindowSettings> {
public:
    WindowSettings(winrt::Microsoft::UI::Xaml::FrameworkElement root,
        winrt::Microsoft::UI::Windowing::AppWindow window, std::shared_ptr<WindowDialogs> dialogs,
        std::unique_ptr<SettingsStore> store,
        std::function<void(const GeneralPreferences&)> generalChanged,
        std::function<void(const Appearance&, bool)> appearanceChanged);
    const GeneralPreferences& General() const { return general_; }
    void PollContrast();

private:
    template<typename T>
    T Find(const wchar_t* name) const { return root_.FindName(name).as<T>(); }
    void ShowNotice(winrt::hstring const& message, bool show);
    void ApplyGeneralPreferences();
    void SaveGeneralPreferences(const GeneralPreferences& preferences);
    void ChangeToggles(const winrt::Windows::Foundation::IInspectable& sender);
    void ChangeCorePort(double port);
    void ChangeCommandTimeout(double seconds);
    void BindAppearanceControls();
    void ApplyAppearance();
    void SaveAppearance();
    winrt::fire_and_forget ChooseColor(ShellColor field, winrt::hstring title);

    winrt::Microsoft::UI::Xaml::FrameworkElement root_;
    winrt::Microsoft::UI::Windowing::AppWindow window_;
    std::shared_ptr<WindowDialogs> dialogs_;
    std::unique_ptr<SettingsStore> store_;
    std::function<void(const GeneralPreferences&)> generalChanged_;
    std::function<void(const Appearance&, bool)> appearanceChanged_;
    winrt::Windows::UI::ViewManagement::AccessibilitySettings accessibility_;
    GeneralPreferences general_;
    Appearance appearance_;
    bool highContrast_;
    bool updatingGeneral_ = false;
    bool updatingAppearance_ = false;
    std::array<winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch::Toggled_revoker, 5> toggled_;
    std::array<winrt::Microsoft::UI::Xaml::Controls::NumberBox::ValueChanged_revoker, 2> valuesChanged_;
    winrt::Microsoft::UI::Xaml::Controls::ComboBox::SelectionChanged_revoker codePageChanged_;
    std::array<winrt::Microsoft::UI::Xaml::Controls::ComboBox::SelectionChanged_revoker, 3> appearanceSelections_;
    std::array<winrt::Microsoft::UI::Xaml::Controls::Button::Click_revoker, 9> colorClicked_;
};

}
