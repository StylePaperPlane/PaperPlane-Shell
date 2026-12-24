#pragma once

#include <functional>

#include "Application/Appearance.h"
#include "Application/HostWorkspace.h"

namespace rpc::ui::views {

winrt::Windows::UI::Color ToColor(std::uint32_t rgb);
std::uint32_t ToRgb(winrt::Windows::UI::Color color);
winrt::hstring DisplayText(std::string_view utf8);

struct ShellActions {
    std::function<bool(std::string)> send;
    std::function<void()> interrupt;
    std::function<void()> clear;
    std::function<void()> destroy;
    std::function<void(TerminalSize)> resize;
};

class ShellView {
public:
    ShellView(winrt::Microsoft::UI::Xaml::DataTemplate markup,
        winrt::hstring title, ShellActions actions);
    ~ShellView();
    ShellView(const ShellView&) = delete;
    ShellView& operator=(const ShellView&) = delete;

    winrt::Microsoft::UI::Xaml::FrameworkElement Element() const;
    void FocusInput();
    void Render(const HostTab& tab);
    void ApplyAppearance(const Appearance& appearance, bool highContrast);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}
