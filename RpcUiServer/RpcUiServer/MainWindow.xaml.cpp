#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif

#include <chrono>

#include "Application/HostWorkspace.h"
#include "Infrastructure/CoreConnection.h"
#include "Infrastructure/CoreProcess.h"
#include "Infrastructure/RegistrySettingsStore.h"
#include "Views/EntranceMotion.h"
#include "Views/WindowDialogs.h"
#include "Views/WindowNavigation.h"
#include "Views/WindowSettings.h"
#include "Views/WorkspaceTray.h"

namespace winrt::RpcUiServer::implementation {
using namespace Microsoft::UI::Xaml;
using namespace rpc::ui;
using namespace rpc::ui::views;

MainWindow::MainWindow() : workspace_(std::make_shared<HostWorkspace>(std::make_unique<CoreConnection>())) {}

MainWindow::~MainWindow() {
    if (dialogs_) dialogs_->Close();
}

void MainWindow::WorkspaceLoaded(Sender const&, Routed const&) {
    if (navigation_) return;
    const auto weak = get_weak();
    dialogs_ = std::make_shared<WindowDialogs>();
    navigation_ = std::make_shared<WindowNavigation>(Root(), workspace_, dialogs_);
    tray_ = std::make_unique<WorkspaceTray>(AppWindow(), WorkspaceTrayActions{OpenConsoleHost, [weak] {
        if (auto self = weak.get()) self->ToggleCore();
    }});
    settings_ = std::make_shared<WindowSettings>(Root(), AppWindow(), dialogs_,
        std::make_unique<RegistrySettingsStore>(),
        [weak](const GeneralPreferences& preferences) {
            if (auto self = weak.get()) {
                self->tray_->ApplyPreferences(preferences);
                ShellCommandOptions options;
                if (preferences.commandTimeoutSeconds) options.timeoutSeconds = preferences.commandTimeoutSeconds;
                options.codePage = preferences.codePage;
                self->navigation_->SetCommandOptions(options);
            }
        },
        [weak](const Appearance& appearance, bool highContrast) {
            if (auto self = weak.get()) self->navigation_->ApplyAppearance(appearance, highContrast);
        });
    navigation_->ShowHome();
    ConnectCore();

    timer_ = DispatcherTimer();
    timer_.Interval(std::chrono::milliseconds(100));
    timer_.Tick([weak](auto const&, auto const&) {
        if (auto self = weak.get()) {
            if (self->workspace_->Poll()) self->Render();
            self->settings_->PollContrast();
        }
    });
    Closed([weak](auto const&, auto const&) {
        if (auto self = weak.get()) {
            self->dialogs_->Close();
            self->timer_.Stop();
            self->workspace_->Disconnect();
        }
    });
    timer_.Start();
}

void MainWindow::ConnectCore() {
    workspace_->Connect(settings_->General().corePort);
    Render();
}

void MainWindow::ToggleCore() {
    if (workspace_->State() == CoreState::Offline) {
        ConnectCore();
    } else {
        workspace_->StopCore();
        Render();
    }
}

void MainWindow::ConnectClicked(Sender const&, Routed const&) { ConnectCore(); }

void MainWindow::CoreNoticeDismissed(Sender const&, Routed const&) {
    workspace_->DismissNotice();
    Render();
}

void MainWindow::RefreshClicked(Sender const&, Routed const&) {
    if (workspace_->State() == CoreState::Offline) ConnectCore();
    else workspace_->Refresh();
}

void MainWindow::Render() {
    const auto state = workspace_->State();
    const bool transition = state == CoreState::Connecting || state == CoreState::Disconnecting;
    ConnectButton().Visibility(state == CoreState::Online ? Visibility::Collapsed : Visibility::Visible);
    ConnectButton().IsEnabled(state == CoreState::Offline);
    RefreshButton().IsEnabled(!transition);
    const auto notice = CoreNotice();
    const auto visibility = workspace_->Notice().empty() ? Visibility::Collapsed : Visibility::Visible;
    const bool appearing = visibility == Visibility::Visible && notice.Visibility() == Visibility::Collapsed;
    CoreNoticeMessage().Text(DisplayText(workspace_->Notice()));
    notice.Visibility(visibility);
    if (appearing) PlayEntrance(notice, 0, 18, std::chrono::milliseconds(220));
    navigation_->Render();
    tray_->Render(state, workspace_->OwnsCore(), workspace_->TakeDeviceChanges());
}

}
