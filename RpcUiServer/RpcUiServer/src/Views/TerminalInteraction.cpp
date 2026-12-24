#include "pch.h"
#include "Views/TerminalInteraction.h"
#include "Views/TerminalEditor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include <winrt/Microsoft.UI.Input.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>

namespace rpc::ui::views {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Controls;
using namespace Documents;
using namespace Media;

namespace {

constexpr float kDragThreshold = 4.0f;
constexpr double kEdgeZone = 28.0;

SolidColorBrush SystemBrush(int index) {
    const auto rgb = GetSysColor(index);
    return SolidColorBrush(Windows::UI::Color{255, GetRValue(rgb), GetGValue(rgb), GetBValue(rgb)});
}

template<typename TextControl>
bool Copy(const TextControl& source) {
    if (source.SelectedText().empty()) return false;
    source.CopySelectionToClipboard();
    return true;
}

template<typename TextControl>
void Deselect(const TextControl& source, const TextHighlighter& highlight) {
    if (!source.SelectedText().empty()) {
        const auto start = source.ContentStart();
        source.Select(start, start);
    }
    highlight.Ranges().Clear();
}

// TextPointer offsets also count inline boundaries, unlike TextHighlighter indices.
int CharacterIndex(const InlineCollection& inlines, int offset) {
    int index = 0;
    for (const auto& element : inlines) {
        const auto run = element.as<Run>();
        const auto start = run.ContentStart().Offset();
        const auto length = static_cast<int>(run.Text().size());
        if (offset <= start + length) return index + (std::max)(0, offset - start);
        index += length;
    }
    return index;
}

template<typename TextControl>
void ShowSelection(const TextControl& source, const InlineCollection& inlines, const TextHighlighter& highlight) {
    highlight.Ranges().Clear();
    if (source.SelectedText().empty()) return;
    const auto start = CharacterIndex(inlines, source.SelectionStart().Offset());
    const auto end = CharacterIndex(inlines, source.SelectionEnd().Offset());
    if (start < end) highlight.Ranges().Append({start, end - start});
}

auto SelectionEvents() {
    return std::array{UIElement::PointerPressedEvent(), UIElement::PointerMovedEvent(),
        UIElement::PointerReleasedEvent(), UIElement::PointerCanceledEvent(), UIElement::PointerCaptureLostEvent()};
}

bool IsScrollBarSource(const Input::PointerRoutedEventArgs& args, const Border& surface) {
    for (auto source = args.OriginalSource().try_as<DependencyObject>(); source && source != surface;
         source = VisualTreeHelper::GetParent(source)) {
        if (source.try_as<Primitives::ScrollBar>()) return true;
    }
    return false;
}

void ReleaseChildCapture(DependencyObject source, const Border& surface, const Input::Pointer& pointer) {
    for (; source && source != surface; source = VisualTreeHelper::GetParent(source)) {
        const auto element = source.try_as<UIElement>();
        if (element && element.PointerCaptures()) element.ReleasePointerCapture(pointer);
    }
}

}

TerminalInteraction::TerminalInteraction(const Border& surface, Control input, RichTextBlock history, RichTextBlock prompt,
    FrameworkElement separator, const TerminalEditor& editor)
    : surface_(surface), scroll_(surface.Child().as<ScrollViewer>()), input_(std::move(input)),
      history_(std::move(history)), prompt_(std::move(prompt)), editor_(editor),
      combined_(surface_, history_, prompt_, input_, std::move(separator), editor_) {
    for (const auto& highlight : {historyHighlight_, promptHighlight_}) {
        highlight.Background(SystemBrush(COLOR_HIGHLIGHT));
        highlight.Foreground(SystemBrush(COLOR_HIGHLIGHTTEXT));
    }
    history_.TextHighlighters().Append(historyHighlight_);
    prompt_.TextHighlighters().Append(promptHighlight_);

    inputLoaded_ = input_.Loaded(auto_revoke, [this](auto const&, auto const&) { FocusInput(); });
    historySelection_ = history_.SelectionChanged(auto_revoke, [this](auto const&, auto const&) {
        if (history_.SelectedText().empty()) historyHighlight_.Ranges().Clear();
    });
    promptSelection_ = prompt_.SelectionChanged(auto_revoke, [this](auto const&, auto const&) {
        if (prompt_.SelectedText().empty()) promptHighlight_.Ranges().Clear();
    });
    const auto suppressMenu = [](auto const&, ContextMenuEventArgs const& args) { args.Handled(true); };
    historyMenu_ = history_.ContextMenuOpening(auto_revoke, suppressMenu);
    promptMenu_ = prompt_.ContextMenuOpening(auto_revoke, suppressMenu);
    rightTap_ = box_value(Input::RightTappedEventHandler([this](auto const&, Input::RightTappedRoutedEventArgs const& args) {
        args.Handled(true);
        RightClick();
    }));
    surface_.AddHandler(UIElement::RightTappedEvent(), rightTap_, true);
    using Microsoft::UI::Input::PointerDeviceType;
    using Microsoft::UI::Input::PointerUpdateKind;
    edgeTimer_.Interval(std::chrono::milliseconds(30));
    edgeTick_ = edgeTimer_.Tick(auto_revoke,
        [this](auto const&, auto const&) { ScrollSelection(edgeStep_); });
    scrolled_ = scroll_.ViewChanged(auto_revoke, [this](auto const&, auto const&) {
        if (dragging_) combined_.Extend(dragPosition_);
    });
    unloaded_ = surface_.Unloaded(auto_revoke,
        [this](auto const&, auto const&) { EndDrag(); });
    wheel_ = box_value(Input::PointerEventHandler(
        [this](auto const&, Input::PointerRoutedEventArgs const& args) {
            if (!dragging_ && !HasSelection()) return;
            const auto properties = args.GetCurrentPoint(surface_).Properties();
            if (properties.IsHorizontalMouseWheel()) return;
            UINT lines = 0;
            check_bool(SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0));
            const double step = lines == WHEEL_PAGESCROLL
                ? scroll_.ViewportHeight() : lines * prompt_.ActualHeight();
            ScrollSelection(-properties.MouseWheelDelta() * step / WHEEL_DELTA);
            args.Handled(true);
        }));
    surface_.AddHandler(UIElement::PointerWheelChangedEvent(), wheel_, true);
    selectionHandlers_[0] = box_value(Input::PointerEventHandler([this](auto const&, const Input::PointerRoutedEventArgs& args) {
        if (args.Pointer().PointerDeviceType() != PointerDeviceType::Mouse || IsScrollBarSource(args, surface_)) return;
        const auto point = args.GetCurrentPoint(surface_);
        if (point.Properties().PointerUpdateKind() != PointerUpdateKind::LeftButtonPressed) return;
        dragPointer_ = args.Pointer();
        pressSource_ = args.OriginalSource().try_as<DependencyObject>();
        pressPosition_ = point.Position();
        combined_.Begin(pressPosition_);
    }));
    selectionHandlers_[1] = box_value(Input::PointerEventHandler([this](auto const&, const Input::PointerRoutedEventArgs& args) {
        if (!dragPointer_ || args.Pointer().PointerId() != dragPointer_.PointerId()) return;
        const auto point = args.GetCurrentPoint(surface_);
        if (!point.Properties().IsLeftButtonPressed()) {
            EndDrag();
            return;
        }
        if (!dragging_) {
            const auto position = point.Position();
            if (std::hypot(position.X - pressPosition_.X, position.Y - pressPosition_.Y) < kDragThreshold) return;
            dragging_ = true;
            ReleaseChildCapture(pressSource_, surface_, dragPointer_);
            surface_.CapturePointer(dragPointer_);
            ClearNativeSelection();
        }
        UpdateDrag(point.Position());
        args.Handled(true);
    }));
    selectionHandlers_[2] = box_value(Input::PointerEventHandler([this](auto const&, const Input::PointerRoutedEventArgs& args) {
        if (!dragPointer_ || args.Pointer().PointerId() != dragPointer_.PointerId()) return;
        const auto point = args.GetCurrentPoint(surface_);
        if (point.Properties().PointerUpdateKind() != PointerUpdateKind::LeftButtonReleased) return;
        if (dragging_) {
            combined_.Extend(point.Position());
            args.Handled(true);
        }
        EndDrag();
    }));
    selectionHandlers_[3] = box_value(Input::PointerEventHandler([this](auto const&, const Input::PointerRoutedEventArgs& args) {
        if (dragPointer_ && args.Pointer().PointerId() == dragPointer_.PointerId()) EndDrag();
    }));
    selectionHandlers_[4] = box_value(Input::PointerEventHandler([this](auto const&, const Input::PointerRoutedEventArgs& args) {
        if (args.OriginalSource() == surface_ && dragPointer_ && args.Pointer().PointerId() == dragPointer_.PointerId()) EndDrag();
    }));
    const auto events = SelectionEvents();
    for (std::size_t i = 0; i < events.size(); ++i) surface_.AddHandler(events[i], selectionHandlers_[i], true);
    historyRelease_ = history_.PointerCaptureLost(auto_revoke, [this](auto const&, Input::PointerRoutedEventArgs const& args) {
        if (!dragging_ && args.Pointer().PointerDeviceType() == Microsoft::UI::Input::PointerDeviceType::Mouse) {
            Deselect(prompt_, promptHighlight_);
            ShowSelection(history_, history_.Blocks().GetAt(0).as<Paragraph>().Inlines(), historyHighlight_);
            FocusInput();
        }
    });
    promptRelease_ = prompt_.PointerCaptureLost(auto_revoke, [this](auto const&, Input::PointerRoutedEventArgs const& args) {
        if (!dragging_ && args.Pointer().PointerDeviceType() == Microsoft::UI::Input::PointerDeviceType::Mouse) {
            Deselect(history_, historyHighlight_);
            ShowSelection(prompt_, prompt_.Blocks().GetAt(0).as<Paragraph>().Inlines(), promptHighlight_);
            FocusInput();
        }
    });
    surfaceTap_ = surface.Tapped(auto_revoke, [this, surface](auto const&, Input::TappedRoutedEventArgs const& args) {
        for (auto source = args.OriginalSource().try_as<DependencyObject>(); source && source != surface;
             source = VisualTreeHelper::GetParent(source)) {
            if (source == input_ || source == history_ || source == prompt_ || source.try_as<Primitives::ScrollBar>()) return;
        }
        FocusInput();
    });
    bringInputIntoView_ = input_.BringIntoViewRequested(auto_revoke, [this](auto const&, BringIntoViewRequestedEventArgs const& args) {
        if (HasSelection()) args.Handled(true);
    });
}

TerminalInteraction::~TerminalInteraction() {
    edgeTimer_.Stop();
    surface_.RemoveHandler(UIElement::PointerWheelChangedEvent(), wheel_);
    const auto events = SelectionEvents();
    for (std::size_t i = 0; i < events.size(); ++i) surface_.RemoveHandler(events[i], selectionHandlers_[i]);
    surface_.RemoveHandler(UIElement::RightTappedEvent(), rightTap_);
}

void TerminalInteraction::RightClick() {
    if (CopyCombinedSelection() || Copy(prompt_) || Copy(history_) || editor_.CopyAndDeselect()) {
        combined_.Clear();
        ClearNativeSelection();
    } else editor_.Paste();
    FocusInput();
}

void TerminalInteraction::ClearNativeSelection() {
    Deselect(prompt_, promptHighlight_);
    Deselect(history_, historyHighlight_);
    editor_.Deselect();
}

void TerminalInteraction::UpdateDrag(Windows::Foundation::Point position) {
    dragPosition_ = position;
    combined_.Extend(position);
    const double bottom = surface_.ActualHeight() - position.Y;
    const auto penetration = position.Y < kEdgeZone
        ? position.Y - kEdgeZone : (std::max)(0.0, kEdgeZone - bottom);
    edgeStep_ = std::clamp(penetration, -kEdgeZone, kEdgeZone);
    if (!edgeStep_) edgeTimer_.Stop();
    else if (!edgeTimer_.IsEnabled()) edgeTimer_.Start();
}

void TerminalInteraction::ScrollSelection(double distance) {
    const auto offset = scroll_.VerticalOffset();
    const auto target = std::clamp(offset + distance, 0.0, scroll_.ScrollableHeight());
    if (target != offset) scroll_.ChangeView(nullptr, target, nullptr, true);
}

void TerminalInteraction::EndDrag() {
    edgeTimer_.Stop();
    edgeStep_ = 0;
    const auto pointer = std::exchange(dragPointer_, nullptr);
    pressSource_ = nullptr;
    combined_.End();
    if (std::exchange(dragging_, false)) {
        surface_.ReleasePointerCapture(pointer);
        FocusInput();
    }
}

void TerminalInteraction::FocusInput() const {
    input_.DispatcherQueue().TryEnqueue([input = input_] {
        if (input.IsLoaded() && input.FocusState() == FocusState::Unfocused) input.Focus(FocusState::Programmatic);
    });
}

bool TerminalInteraction::HasSelection() const {
    return combined_.HasSelection() || !history_.SelectedText().empty() || !prompt_.SelectedText().empty();
}

bool TerminalInteraction::CopyCombinedSelection() const {
    const auto text = combined_.SelectedText();
    if (text.empty()) return false;
    using namespace Windows::ApplicationModel::DataTransfer;
    DataPackage data;
    data.SetText(text);
    Clipboard::SetContent(data);
    Clipboard::Flush();
    return true;
}

bool TerminalInteraction::CopySelection(bool editorFocused) const {
    return CopyCombinedSelection() || ((!editorFocused || !editor_.HasSelection()) && (Copy(prompt_) || Copy(history_)));
}

void TerminalInteraction::ClearCombinedSelection() { combined_.Clear(); }

}
