#include "pch.h"
#include "Views/WorkspaceTray.h"

#include <commctrl.h>
#include <shellapi.h>
#include <strsafe.h>
#include <windowsx.h>
#include <winrt/Microsoft.UI.Interop.h>

#include "Assets/ResourceIds.h"

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Shell32.lib")

namespace rpc::ui::views {
namespace {

constexpr UINT kCallbackMessage = WM_APP + 20;
constexpr UINT_PTR kSubclassId = 1;
constexpr UINT kTrayIcon = 1;
constexpr UINT kRestore = 1;
constexpr wchar_t kTitle[] = L"PaperPlane Remote Shell";

NOTIFYICONDATAW IconData(HWND window) {
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = window;
    data.uID = kTrayIcon;
    return data;
}

}

WorkspaceTray::WorkspaceTray(const winrt::Microsoft::UI::Windowing::AppWindow& window, WorkspaceTrayActions actions)
    : window_(winrt::Microsoft::UI::GetWindowFromWindowId(window.Id())),
      icon_(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_PAPER_PLANE))), actions_(std::move(actions)),
      taskbarCreated_(RegisterWindowMessageW(L"TaskbarCreated")) {
    winrt::check_bool(icon_ != nullptr);
    winrt::check_bool(SetWindowSubclass(window_, Subclass, kSubclassId, reinterpret_cast<DWORD_PTR>(this)));
    EnsureIcon();
}

WorkspaceTray::~WorkspaceTray() {
    RemoveIcon();
    if (window_) RemoveWindowSubclass(window_, Subclass, kSubclassId);
}

bool WorkspaceTray::EnsureIcon() {
    if (registered_) return true;
    auto data = IconData(window_);
    data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    data.uCallbackMessage = kCallbackMessage;
    data.hIcon = icon_;
    StringCchCopyW(data.szTip, ARRAYSIZE(data.szTip), kTitle);
    if (!Shell_NotifyIconW(NIM_ADD, &data)) return false;
    data.uVersion = NOTIFYICON_VERSION_4;
    if (!Shell_NotifyIconW(NIM_SETVERSION, &data)) {
        Shell_NotifyIconW(NIM_DELETE, &data);
        return false;
    }
    registered_ = true;
    return true;
}

void WorkspaceTray::RemoveIcon() {
    if (!registered_) return;
    auto data = IconData(window_);
    Shell_NotifyIconW(NIM_DELETE, &data);
    registered_ = false;
}

void WorkspaceTray::Notify(std::wstring_view title, std::wstring_view message) {
    if (!EnsureIcon()) return;
    auto data = IconData(window_);
    data.uFlags = NIF_INFO;
    data.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME;
    StringCchCopyNW(data.szInfoTitle, ARRAYSIZE(data.szInfoTitle), title.data(),
        (std::min)(title.size(), ARRAYSIZE(data.szInfoTitle) - 1));
    StringCchCopyNW(data.szInfo, ARRAYSIZE(data.szInfo), message.data(),
        (std::min)(message.size(), ARRAYSIZE(data.szInfo) - 1));
    Shell_NotifyIconW(NIM_MODIFY, &data);
}

void WorkspaceTray::Restore() {
    ShowWindow(window_, IsIconic(window_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(window_);
}

void WorkspaceTray::ShowMenu(POINT point) {
    const auto menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kRestore, L"打开 PaperPlane Remote Shell");
    AppendMenuW(menu, MF_STRING, static_cast<UINT>(TrayCommand::OpenConsole), L"打开控制台程序");
    const bool coreAction = coreState_ == TrayCoreState::Owned || coreState_ == TrayCoreState::Stopped;
    const auto coreText = coreState_ == TrayCoreState::Owned ? L"关闭 Core"
        : coreState_ == TrayCoreState::Stopped ? L"启动 Core"
        : coreState_ == TrayCoreState::External ? L"Core 正由外部运行" : L"Core 正在切换状态…";
    AppendMenuW(menu, coreAction ? MF_STRING : MF_STRING | MF_GRAYED,
        static_cast<UINT>(TrayCommand::StartOrStopCore), coreText);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, static_cast<UINT>(TrayCommand::Exit), L"退出程序");
    SetMenuDefaultItem(menu, kRestore, FALSE);
    SetForegroundWindow(window_);
    const auto selected = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON,
        point.x, point.y, window_, nullptr);
    DestroyMenu(menu);
    PostMessageW(window_, WM_NULL, 0, 0);
    auto data = IconData(window_);
    Shell_NotifyIconW(NIM_SETFOCUS, &data);
    if (selected == kRestore) {
        Restore();
    } else if (selected == static_cast<UINT>(TrayCommand::Exit)) {
        exiting_ = true;
        PostMessageW(window_, WM_CLOSE, 0, 0);
    } else if (selected) {
        HandleCommand(static_cast<TrayCommand>(selected));
    }
}

LRESULT CALLBACK WorkspaceTray::Subclass(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR, DWORD_PTR data) {
    auto& tray = *reinterpret_cast<WorkspaceTray*>(data);
    if (message == WM_SYSCOMMAND && (wParam & 0xFFF0) == SC_MINIMIZE && tray.minimizeToTray_ &&
            tray.EnsureIcon()) {
        ShowWindow(window, SW_HIDE);
        return 0;
    }
    if (message == WM_CLOSE && !tray.exiting_ && tray.minimizeOnClose_) {
        ShowWindow(window, tray.minimizeToTray_ && tray.EnsureIcon() ? SW_HIDE : SW_MINIMIZE);
        return 0;
    }
    if (message == kCallbackMessage && HIWORD(lParam) == kTrayIcon) {
        const auto event = LOWORD(lParam);
        if (event == NIN_SELECT || event == NIN_KEYSELECT || event == NIN_BALLOONUSERCLICK) {
            tray.Restore();
        } else if (event == WM_CONTEXTMENU) {
            POINT point{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)};
            if (point.x == -1 && point.y == -1) GetCursorPos(&point);
            tray.ShowMenu(point);
        }
        return 0;
    }
    if (tray.taskbarCreated_ && message == tray.taskbarCreated_) {
        tray.registered_ = false;
        if (!tray.EnsureIcon() && !IsWindowVisible(window)) tray.Restore();
    } else if (message == WM_NCDESTROY) {
        tray.RemoveIcon();
        RemoveWindowSubclass(window, Subclass, kSubclassId);
        tray.window_ = nullptr;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

}
