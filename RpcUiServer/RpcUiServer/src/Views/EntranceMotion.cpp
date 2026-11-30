#include "pch.h"
#include "Views/EntranceMotion.h"

namespace rpc::ui::views {

void PlayEntrance(winrt::Microsoft::UI::Xaml::UIElement const& element,
    float horizontalOffset, float verticalOffset, std::chrono::milliseconds duration) {
    if (!winrt::Windows::UI::ViewManagement::UISettings().AnimationsEnabled()) return;

    const auto compositor = winrt::Microsoft::UI::Xaml::Media::CompositionTarget::GetCompositorForCurrentThread();
    const auto easing = compositor.CreateCubicBezierEasingFunction({0.15f, 0.85f}, {0.30f, 1.0f});
    const auto move = compositor.CreateVector3KeyFrameAnimation();
    move.Target(L"Translation");
    move.InsertKeyFrame(0, {horizontalOffset, verticalOffset, 0});
    move.InsertKeyFrame(1, {0, 0, 0}, easing);
    move.Duration(duration);
    element.StartAnimation(move);

    const auto fade = compositor.CreateScalarKeyFrameAnimation();
    fade.Target(L"Opacity");
    fade.InsertKeyFrame(0, 0);
    fade.InsertKeyFrame(1, 1, easing);
    fade.Duration(duration);
    element.StartAnimation(fade);
}

}
