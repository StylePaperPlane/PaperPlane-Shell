#pragma once

#include <compare>
#include <cstdint>
#include <optional>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>
#include <winrt/WinUIEditor.h>

namespace rpc::ui::views {

class TerminalEditor;

class TerminalSelection {
public:
    TerminalSelection(winrt::Microsoft::UI::Xaml::Controls::Border surface,
        winrt::Microsoft::UI::Xaml::Controls::RichTextBlock history,
        winrt::Microsoft::UI::Xaml::Controls::RichTextBlock prompt,
        winrt::Microsoft::UI::Xaml::FrameworkElement input,
        winrt::Microsoft::UI::Xaml::FrameworkElement separator, const TerminalEditor& editor);

    void Begin(winrt::Windows::Foundation::Point point);
    bool Extend(winrt::Windows::Foundation::Point point);
    void End();
    bool HasSelection() const;
    winrt::hstring SelectedText() const;
    void Clear();

private:
    enum class Part { History, Prompt, Input };
    struct Position {
        Part part;
        std::int64_t offset;
        auto operator<=>(const Position&) const = default;
    };
    struct Range {
        Position first, last;
    };
    struct Span {
        std::int64_t first = 0, last = 0;
    };
    Position PositionAt(winrt::Windows::Foundation::Point point) const;
    Span SelectedSpan(Part part, std::int64_t length) const;
    void Draw();

    winrt::Microsoft::UI::Xaml::Controls::Border surface_;
    winrt::Microsoft::UI::Xaml::Controls::RichTextBlock history_, prompt_;
    winrt::Microsoft::UI::Xaml::FrameworkElement input_, separator_;
    const TerminalEditor& editor_;
    winrt::Microsoft::UI::Xaml::Documents::TextHighlighter historyHighlight_, promptHighlight_;
    std::optional<Position> anchor_;
    std::optional<Range> range_;
    winrt::WinUIEditor::Editor::Modified_revoker draftChanged_;
};

}
