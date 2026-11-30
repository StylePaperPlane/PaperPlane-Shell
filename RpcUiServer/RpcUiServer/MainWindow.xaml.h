#pragma once

#include <memory>

#include "MainWindow.g.h"

namespace rpc::ui {
class HostWorkspace;
namespace views {
class WindowDialogs;
class WindowNavigation;
class WindowSettings;
class WorkspaceTray;
}
}

namespace winrt::RpcUiServer::implementation {

struct MainWindow : MainWindowT<MainWindow> {
    using Sender = Windows::Foundation::IInspectable;
    using Routed = Microsoft::UI::Xaml::RoutedEventArgs;

    MainWindow();
    ~MainWindow();

    void WorkspaceLoaded(Sender const&, Routed const&);
    void ConnectClicked(Sender const&, Routed const&);
    void CoreNoticeDismissed(Sender const&, Routed const&);
    void RefreshClicked(Sender const&, Routed const&);

private:
    void ConnectCore();
    void ToggleCore();
    void Render();

    std::shared_ptr<rpc::ui::HostWorkspace> workspace_;
    std::shared_ptr<rpc::ui::views::WindowDialogs> dialogs_;
    std::shared_ptr<rpc::ui::views::WindowNavigation> navigation_;
    std::shared_ptr<rpc::ui::views::WindowSettings> settings_;
    std::unique_ptr<rpc::ui::views::WorkspaceTray> tray_;
    Microsoft::UI::Xaml::DispatcherTimer timer_{nullptr};
};

}

namespace winrt::RpcUiServer::factory_implementation {
struct MainWindow : MainWindowT<MainWindow, implementation::MainWindow> {};
}
