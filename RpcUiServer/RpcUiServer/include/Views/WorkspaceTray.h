#pragma once

#include <windows.h>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <winrt/Microsoft.UI.Windowing.h>

namespace rpc::ui {
enum class CoreState;
struct DevicePresenceChange;
struct GeneralPreferences;
}

namespace rpc::ui::views {

enum class TrayCommand : UINT { OpenConsole = 2, StartOrStopCore, Exit };
enum class TrayCoreState { Stopped, StartingOrStopping, Owned, External };

struct WorkspaceTrayActions {
    std::function<std::optional<std::string>()> openConsole;
    std::function<void()> toggleCore;
};

class WorkspaceTray {
public:
    WorkspaceTray(const winrt::Microsoft::UI::Windowing::AppWindow& window, WorkspaceTrayActions actions);
    ~WorkspaceTray();
    WorkspaceTray(const WorkspaceTray&) = delete;
    WorkspaceTray& operator=(const WorkspaceTray&) = delete;

    void ApplyPreferences(const GeneralPreferences& preferences);
    void Render(CoreState state, bool ownsCore, std::span<const DevicePresenceChange> changes);

private:
    static LRESULT CALLBACK Subclass(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclass, DWORD_PTR data);
    bool EnsureIcon();
    void RemoveIcon();
    void Restore();
    void ShowMenu(POINT point);
    void HandleCommand(TrayCommand command);
    void Notify(std::wstring_view title, std::wstring_view message);

    HWND window_;
    HICON icon_;
    WorkspaceTrayActions actions_;
    UINT taskbarCreated_;
    TrayCoreState coreState_ = TrayCoreState::Stopped;
    bool registered_ = false;
    bool minimizeToTray_ = false;
    bool minimizeOnClose_ = false;
    bool notifyOnline_ = false;
    bool notifyOffline_ = false;
    bool exiting_ = false;
};

}
