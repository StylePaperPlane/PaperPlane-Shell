#pragma once

#include <string_view>

#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace rpc::ui::views {

winrt::Microsoft::UI::Xaml::Controls::FontIcon MakeSessionIcon(std::string_view id);

}
