#pragma once

#include <winrt/Microsoft.UI.Xaml.Controls.h>

namespace rpc::ui::views {

class TerminalInteraction;

class TerminalViewport {
public:
    TerminalViewport(winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroll,
        winrt::Microsoft::UI::Xaml::FrameworkElement inputLine,
        winrt::Microsoft::UI::Xaml::FrameworkElement reserve, const TerminalInteraction& interaction);

    void ContentChanged();
    void FollowInput();

private:
    void UpdateReserve();
    double InputBottom() const;

    winrt::Microsoft::UI::Xaml::Controls::ScrollViewer scroll_;
    winrt::Microsoft::UI::Xaml::FrameworkElement inputLine_, reserve_;
    const TerminalInteraction& interaction_;
    bool following_ = true;
    bool revealPending_ = false;
    double lastOffset_ = 0;
    winrt::Microsoft::UI::Xaml::FrameworkElement::Loaded_revoker loaded_;
    winrt::Microsoft::UI::Xaml::FrameworkElement::SizeChanged_revoker resized_, inputResized_, contentResized_;
    winrt::Microsoft::UI::Xaml::FrameworkElement::LayoutUpdated_revoker layoutUpdated_;
    winrt::Microsoft::UI::Xaml::Controls::ScrollViewer::ViewChanged_revoker scrolled_;
};

}
