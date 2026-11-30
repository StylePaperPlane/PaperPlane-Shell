#include "pch.h"
#include "Views/TerminalSelection.h"

#include <algorithm>
#include <utility>

#include "Views/TerminalEditor.h"

namespace rpc::ui::views {
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Controls;
using namespace Documents;
using Windows::Foundation::Point;

namespace {

InlineCollection Runs(const RichTextBlock& block) {
    return block.Blocks().GetAt(0).as<Paragraph>().Inlines();
}

std::int64_t CharacterIndex(const RichTextBlock& block, std::int32_t offset) {
    std::int64_t index = 0;
    for (const auto& element : Runs(block)) {
        const auto run = element.as<Run>();
        const auto start = run.ContentStart().Offset();
        const auto length = static_cast<std::int32_t>(run.Text().size());
        if (offset <= start + length) return index + (std::max)(0, offset - start);
        index += length;
    }
    return index;
}

std::wstring Text(const RichTextBlock& block) {
    std::wstring text;
    for (const auto& element : Runs(block)) text.append(element.as<Run>().Text());
    return text;
}

std::int64_t Hit(const RichTextBlock& block, Point point) {
    if (point.Y < 0 || block.Visibility() == Visibility::Collapsed) return 0;
    if (point.Y < block.ActualHeight()) {
        point.X = std::clamp(point.X, 0.0f, static_cast<float>(block.ActualWidth()));
        if (const auto position = block.GetPositionFromPoint(point)) return CharacterIndex(block, position.Offset());
    }
    return CharacterIndex(block, block.ContentEnd().Offset());
}

void Highlight(const RichTextBlock& block, const TextHighlighter& highlighter, std::int64_t first, std::int64_t last) {
    const auto ranges = highlighter.Ranges();
    const TextRange range{static_cast<std::int32_t>(first), static_cast<std::int32_t>(last - first)};
    const auto hasRange = ranges.Size() != 0;
    if (!hasRange && range.Length == 0) return;
    if (hasRange) {
        const auto current = ranges.GetAt(0);
        if (current.StartIndex == range.StartIndex && current.Length == range.Length) return;
    }
    // Updating the control's highlighter collection refreshes the rendered selection.
    const auto highlights = block.TextHighlighters();
    std::uint32_t index{};
    if (highlights.IndexOf(highlighter, index)) highlights.RemoveAt(index);
    ranges.Clear();
    if (range.Length > 0) {
        ranges.Append(range);
        highlights.Append(highlighter);
    }
}

}

TerminalSelection::TerminalSelection(Border surface, RichTextBlock history, RichTextBlock prompt,
    FrameworkElement input, FrameworkElement separator, const TerminalEditor& editor)
    : surface_(std::move(surface)), history_(std::move(history)), prompt_(std::move(prompt)),
      input_(std::move(input)), separator_(std::move(separator)), editor_(editor) {
    const auto brush = [](int index) {
        const auto rgb = GetSysColor(index);
        return Media::SolidColorBrush(Windows::UI::Color{255, GetRValue(rgb), GetGValue(rgb), GetBValue(rgb)});
    };
    for (const auto& highlighter : {historyHighlight_, promptHighlight_}) {
        highlighter.Background(brush(COLOR_HIGHLIGHT));
        highlighter.Foreground(brush(COLOR_HIGHLIGHTTEXT));
    }
    draftChanged_ = input_.as<WinUIEditor::EditorBaseControl>().Editor().Modified(auto_revoke,
        [this](auto const&, const WinUIEditor::ModifiedEventArgs& args) {
            constexpr auto edits = WinUIEditor::ModificationFlags::InsertText | WinUIEditor::ModificationFlags::DeleteText;
            if (args.ModificationType() & static_cast<int>(edits)) Clear();
        });
}

TerminalSelection::Position TerminalSelection::PositionAt(Point point) const {
    const auto edit = surface_.TransformToVisual(input_).TransformPoint(point);
    if (edit.Y < 0) {
        return {Part::History, Hit(history_, surface_.TransformToVisual(history_).TransformPoint(point))};
    }
    if (edit.Y >= input_.ActualHeight()) return {Part::Input, editor_.Length()};
    if (prompt_.Visibility() == Visibility::Visible) {
        const auto prompt = surface_.TransformToVisual(prompt_).TransformPoint(point);
        if (prompt.X < prompt_.ActualWidth() && prompt.Y < prompt_.ActualHeight()) {
            return {Part::Prompt, Hit(prompt_, prompt)};
        }
    }
    return {Part::Input, editor_.PositionAt(edit, input_.XamlRoot().RasterizationScale())};
}

void TerminalSelection::Begin(Point point) {
    Clear();
    anchor_ = PositionAt(point);
}

bool TerminalSelection::Extend(Point point) {
    if (!anchor_) return false;
    const auto position = PositionAt(point);
    if (!range_ && position == *anchor_) return false;
    const Range range{(std::min)(position, *anchor_), (std::max)(position, *anchor_)};
    if (range_ && range_->first == range.first && range_->last == range.last) return true;
    range_ = range;
    Draw();
    return true;
}

void TerminalSelection::End() {
    if (!anchor_) return;
    anchor_.reset();
    if (!range_) return;
    for (const auto& block : {history_, prompt_}) {
        if (!block.SelectedText().empty()) block.Select(block.ContentStart(), block.ContentStart());
    }
    editor_.Deselect();
}

bool TerminalSelection::HasSelection() const { return range_ && range_->first != range_->last; }

TerminalSelection::Span TerminalSelection::SelectedSpan(Part part, std::int64_t length) const {
    if (part < range_->first.part || part > range_->last.part) return {};
    const auto first = part == range_->first.part ? (std::min)(length, range_->first.offset) : 0;
    const auto last = part == range_->last.part ? (std::min)(length, range_->last.offset) : length;
    return {first, last};
}

void TerminalSelection::Draw() {
    const auto history = SelectedSpan(Part::History, CharacterIndex(history_, history_.ContentEnd().Offset()));
    const auto prompt = SelectedSpan(Part::Prompt, CharacterIndex(prompt_, prompt_.ContentEnd().Offset()));
    const auto input = SelectedSpan(Part::Input, editor_.Length());
    Highlight(history_, historyHighlight_, history.first, history.last);
    Highlight(prompt_, promptHighlight_, prompt.first, prompt.last);
    editor_.HighlightRange(input.first, input.last);
}

winrt::hstring TerminalSelection::SelectedText() const {
    if (!HasSelection()) return {};
    std::wstring copied;
    if (range_->first.part == Part::History) {
        const auto text = Text(history_);
        const auto span = SelectedSpan(Part::History, text.size());
        copied.append(text, static_cast<std::size_t>(span.first), static_cast<std::size_t>(span.last - span.first));
        if (range_->last.part != Part::History && !text.empty()) {
            copied += separator_.Visibility() == Visibility::Visible ? L"\n\n" : L"\n";
        }
    }
    const auto prompt = Text(prompt_);
    const auto promptSpan = SelectedSpan(Part::Prompt, prompt.size());
    copied.append(prompt, static_cast<std::size_t>(promptSpan.first),
        static_cast<std::size_t>(promptSpan.last - promptSpan.first));
    if (range_->last.part == Part::Input) {
        const auto text = editor_.Text();
        const auto span = SelectedSpan(Part::Input, text.size());
        if (range_->first.part != Part::Input && promptSpan.first < promptSpan.last && span.first < span.last) copied += L' ';
        copied += to_hstring(std::string_view{text}.substr(static_cast<std::size_t>(span.first),
            static_cast<std::size_t>(span.last - span.first)));
    }
    return hstring{copied};
}

void TerminalSelection::Clear() {
    anchor_.reset();
    if (!range_) return;
    range_.reset();
    Highlight(history_, historyHighlight_, 0, 0);
    Highlight(prompt_, promptHighlight_, 0, 0);
    editor_.HighlightRange(0, 0);
}

}
