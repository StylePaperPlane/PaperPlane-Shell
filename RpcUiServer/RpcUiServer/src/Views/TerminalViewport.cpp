#include "pch.h"
#include "Views/TerminalViewport.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Views/TerminalInteraction.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Controls;

namespace {
constexpr double kInputInset = 10.0;
constexpr double kLayoutTolerance = 2.0;
}

TerminalViewport::TerminalViewport(ScrollViewer scroll, FrameworkElement inputLine, FrameworkElement reserve,
    const TerminalInteraction& interaction)
    : scroll_(std::move(scroll)), inputLine_(std::move(inputLine)), reserve_(std::move(reserve)),
      interaction_(interaction) {
    loaded_ = scroll_.Loaded(auto_revoke, [this](auto const&, auto const&) { UpdateReserve(); });
    resized_ = scroll_.SizeChanged(auto_revoke, [this](auto const&, auto const&) { UpdateReserve(); });
    inputResized_ = inputLine_.SizeChanged(auto_revoke, [this](auto const&, auto const&) { UpdateReserve(); });
    scrolled_ = scroll_.ViewChanged(auto_revoke, [this](auto const&, ScrollViewerViewChangedEventArgs const& args) {
        if (!args.IsIntermediate() && !revealPending_ && scroll_.IsLoaded() &&
            std::abs(scroll_.ViewportHeight() - scroll_.ActualHeight()) < kLayoutTolerance) {
            following_ = InputBottom() <= scroll_.ViewportHeight() + kLayoutTolerance;
        }
    });
}

void TerminalViewport::UpdateReserve() {
    // At maximum scroll the middle of the input row meets the viewport midpoint.
    const auto height = (std::max)(kInputInset, (scroll_.ActualHeight() - inputLine_.ActualHeight()) / 2);
    if (reserve_.Height() != height) reserve_.Height(height);
    ContentChanged();
}

double TerminalViewport::InputBottom() const {
    return inputLine_.TransformToVisual(scroll_).TransformPoint({0, 0}).Y + inputLine_.ActualHeight();
}

void TerminalViewport::ContentChanged() {
    if (revealPending_ || !scroll_.IsLoaded() || interaction_.HasSelection()) return;
    revealPending_ = true;
    layoutUpdated_ = scroll_.LayoutUpdated(auto_revoke, [this](auto const&, auto const&) {
        layoutUpdated_.revoke();
        revealPending_ = false;
        if (!scroll_.IsLoaded() || interaction_.HasSelection()) return;
        const auto missing = InputBottom() - scroll_.ViewportHeight();
        if (!following_) {
            following_ = missing <= kLayoutTolerance;
        } else if (missing + kInputInset > kLayoutTolerance) {
            scroll_.ChangeView(nullptr, scroll_.VerticalOffset() + missing + kInputInset, nullptr, true);
        }
    });
    scroll_.InvalidateArrange();
}

void TerminalViewport::FollowInput() {
    following_ = true;
    ContentChanged();
}

}
