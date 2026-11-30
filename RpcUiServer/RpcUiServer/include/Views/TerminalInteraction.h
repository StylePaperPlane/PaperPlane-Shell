#pragma once

#include <array>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

#include "Views/TerminalSelection.h"

namespace rpc::ui::views {

class TerminalEditor;

class TerminalInteraction {
public:
    TerminalInteraction(const winrt::Microsoft::UI::Xaml::Controls::Border& surface,
        winrt::Microsoft::UI::Xaml::Controls::Control input,
        winrt::Microsoft::UI::Xaml::Controls::RichTextBlock history,
        winrt::Microsoft::UI::Xaml::Controls::RichTextBlock prompt,
        winrt::Microsoft::UI::Xaml::FrameworkElement separator, const TerminalEditor& editor);
    ~TerminalInteraction();
    void FocusInput() const;
    bool HasSelection() const;
    bool CopySelection(bool editorFocused) const;
    void ClearCombinedSelection();

private:
    bool CopyCombinedSelection() const;
    void ClearNativeSelection();
    void EndDrag();
    void RightClick();
    winrt::Microsoft::UI::Xaml::Controls::Border surface_;
    winrt::Microsoft::UI::Xaml::Controls::Control input_;
    winrt::Microsoft::UI::Xaml::Controls::RichTextBlock history_, prompt_;
    const TerminalEditor& editor_;
    TerminalSelection combined_;
    winrt::Microsoft::UI::Xaml::Input::Pointer dragPointer_{nullptr};
    winrt::Microsoft::UI::Xaml::DependencyObject pressSource_{nullptr};
    winrt::Windows::Foundation::Point pressPosition_{};
    bool dragging_ = false;
    winrt::Windows::Foundation::IInspectable rightTap_{nullptr};
    std::array<winrt::Windows::Foundation::IInspectable, 5> selectionHandlers_{nullptr, nullptr, nullptr, nullptr, nullptr};
    winrt::Microsoft::UI::Xaml::Documents::TextHighlighter historyHighlight_, promptHighlight_;
    winrt::Microsoft::UI::Xaml::FrameworkElement::Loaded_revoker inputLoaded_;
    winrt::Microsoft::UI::Xaml::UIElement::Tapped_revoker surfaceTap_;
    winrt::Microsoft::UI::Xaml::UIElement::PointerCaptureLost_revoker historyRelease_, promptRelease_;
    winrt::Microsoft::UI::Xaml::UIElement::BringIntoViewRequested_revoker bringInputIntoView_;
    winrt::Microsoft::UI::Xaml::Controls::RichTextBlock::SelectionChanged_revoker historySelection_, promptSelection_;
    winrt::Microsoft::UI::Xaml::Controls::RichTextBlock::ContextMenuOpening_revoker historyMenu_, promptMenu_;
};

}
