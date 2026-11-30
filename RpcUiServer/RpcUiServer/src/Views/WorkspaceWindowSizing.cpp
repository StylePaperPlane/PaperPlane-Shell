#include "pch.h"
#include "Views/WorkspaceWindowSizing.h"

#include <algorithm>
#include <winrt/Microsoft.UI.Interop.h>

namespace rpc::ui::views {
namespace {

using namespace winrt::Microsoft::UI::Windowing;
using winrt::Windows::Graphics::RectInt32;
using winrt::Windows::Graphics::SizeInt32;

constexpr SizeInt32 kInitialSize{1240, 756};
constexpr SizeInt32 kMinimumSize{760, 560};

DisplayArea WindowDisplay(AppWindow const& window) {
    return DisplayArea::GetFromWindowId(window.Id(), DisplayAreaFallback::Primary);
}

SizeInt32 FitToWorkArea(SizeInt32 logicalSize, RectInt32 area, UINT dpi) {
    return {
        (std::min)(area.Width, MulDiv(logicalSize.Width, dpi, USER_DEFAULT_SCREEN_DPI)),
        (std::min)(area.Height, MulDiv(logicalSize.Height, dpi, USER_DEFAULT_SCREEN_DPI))
    };
}

void SetMinimumSize(AppWindow const& window, SizeInt32 size) {
    const auto presenter = window.Presenter().as<OverlappedPresenter>();
    const auto width = presenter.PreferredMinimumWidth();
    if (!width || width.Value() != size.Width) presenter.PreferredMinimumWidth(size.Width);
    const auto height = presenter.PreferredMinimumHeight();
    if (!height || height.Value() != size.Height) presenter.PreferredMinimumHeight(size.Height);
}

}

void ConfigureWorkspaceWindowSizing(AppWindow const& window) {
    const HWND handle = winrt::Microsoft::UI::GetWindowFromWindowId(window.Id());
    const auto display = WindowDisplay(window);
    const auto area = display.WorkArea();
    const auto dpi = GetDpiForWindow(handle);
    SetMinimumSize(window, FitToWorkArea(kMinimumSize, area, dpi));
    const auto size = FitToWorkArea(kInitialSize, area, dpi);
    window.MoveAndResize({
        area.X + (area.Width - size.Width) / 2,
        area.Y + (area.Height - size.Height) / 2,
        size.Width,
        size.Height
    }, display);

    window.Changed([handle](AppWindow const& sender, AppWindowChangedEventArgs const& args) {
        if (args.DidPositionChange() || args.DidSizeChange()) {
            SetMinimumSize(sender, FitToWorkArea(kMinimumSize, WindowDisplay(sender).WorkArea(),
                GetDpiForWindow(handle)));
        }
    });
}

}
