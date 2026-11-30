#pragma once

#include <chrono>
#include <winrt/Microsoft.UI.Xaml.h>

namespace rpc::ui::views {

void PlayEntrance(winrt::Microsoft::UI::Xaml::UIElement const& element,
    float horizontalOffset, float verticalOffset, std::chrono::milliseconds duration);

}
