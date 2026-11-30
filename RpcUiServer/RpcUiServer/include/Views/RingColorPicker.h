#pragma once

namespace rpc::ui::views {

winrt::Windows::Foundation::IAsyncOperation<bool> PickColor(
    winrt::Microsoft::UI::Xaml::FrameworkElement root,
    winrt::hstring title, winrt::Windows::UI::Color initial,
    std::shared_ptr<winrt::Windows::UI::Color> selection);

}
