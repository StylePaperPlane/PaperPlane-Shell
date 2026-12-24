#include "pch.h"
#include "Views/WorkspaceTray.h"

#include "Application/GeneralPreferences.h"
#include "Application/HostWorkspace.h"
#include "Views/ShellView.h"

namespace rpc::ui::views {

void WorkspaceTray::ApplyPreferences(const GeneralPreferences& preferences) {
    minimizeToTray_ = preferences.minimizeToTray;
    minimizeOnClose_ = preferences.minimizeOnClose;
    notifyOnline_ = preferences.notifyDeviceOnline;
    notifyOffline_ = preferences.notifyDeviceOffline;
}

void WorkspaceTray::Render(CoreState state, bool ownsCore, std::span<const DevicePresenceChange> changes) {
    switch (state) {
    case CoreState::Offline: coreState_ = TrayCoreState::Stopped; break;
    case CoreState::Connecting:
    case CoreState::Disconnecting: coreState_ = TrayCoreState::StartingOrStopping; break;
    case CoreState::Online: coreState_ = ownsCore ? TrayCoreState::Owned : TrayCoreState::External; break;
    }
    for (const auto& change : changes) {
        if (change.online ? notifyOnline_ : notifyOffline_) {
            Notify(change.online ? L"设备上线" : L"设备下线", DisplayText(change.name));
        }
    }
}

void WorkspaceTray::HandleCommand(TrayCommand command) {
    if (command == TrayCommand::OpenConsole) {
        if (const auto error = actions_.openConsole()) Notify(L"控制台程序", DisplayText(*error));
    } else if (command == TrayCommand::StartOrStopCore) {
        actions_.toggleCore();
    }
}

}
