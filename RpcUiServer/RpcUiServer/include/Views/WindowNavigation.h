#pragma once

#include <map>
#include <memory>
#include <winrt/Microsoft.UI.Xaml.Controls.h>

#include "Views/ShellView.h"

namespace rpc::ui::views {

class WindowDialogs;

class WindowNavigation : public std::enable_shared_from_this<WindowNavigation> {
public:
    WindowNavigation(winrt::Microsoft::UI::Xaml::FrameworkElement root,
        std::shared_ptr<HostWorkspace> workspace, std::shared_ptr<WindowDialogs> dialogs);
    void ShowHome();
    void Render();
    void ApplyAppearance(const Appearance& appearance, bool highContrast);
    void SetCommandOptions(ShellCommandOptions options) { commandOptions_ = options; }

private:
    template<typename T>
    T Find(const wchar_t* name) const { return root_.FindName(name).as<T>(); }
    struct OpenView {
        winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem item;
        winrt::Microsoft::UI::Xaml::Controls::Button close;
        std::unique_ptr<ShellView> view;
    };

    void SelectPage(winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem item);
    std::string SelectedHost() const;
    void UpdateOpenButton();
    void RenderHosts();
    void OpenHost(const std::string& id);
    void RemoveView(const std::string& id);
    winrt::fire_and_forget ConfirmDestroy(std::string client);

    winrt::Microsoft::UI::Xaml::FrameworkElement root_;
    std::shared_ptr<HostWorkspace> workspace_;
    std::shared_ptr<WindowDialogs> dialogs_;
    winrt::Microsoft::UI::Xaml::Controls::NavigationView navigation_;
    winrt::Microsoft::UI::Xaml::Controls::NavigationViewItem homeItem_, settingsItem_, activeItem_{nullptr};
    winrt::Microsoft::UI::Xaml::Controls::ListView hostList_;
    winrt::Microsoft::UI::Xaml::Controls::Button openButton_;
    std::map<std::string, OpenView> views_;
    Appearance appearance_;
    std::uint64_t clientsRevision_ = 0;
    ShellCommandOptions commandOptions_;
    bool highContrast_ = false;
    winrt::Microsoft::UI::Xaml::Controls::NavigationView::SelectionChanged_revoker navigationChanged_;
    winrt::Microsoft::UI::Xaml::Controls::ListView::SelectionChanged_revoker hostSelectionChanged_;
    winrt::Microsoft::UI::Xaml::Controls::Button::Click_revoker openClicked_;
};

}
