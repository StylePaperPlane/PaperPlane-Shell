#include "pch.h"
#include "Views/TerminalHistoryView.h"

#include <cmath>
#include <icu.h>
#include <limits>
#include <utility>

#include "Application/ShellTraceFilter.h"
#include "Application/TerminalScreen.h"
#include "Views/ShellView.h"

namespace rpc::ui::views {
using namespace winrt;
using winrt::Microsoft::UI::Xaml::Visibility;
using winrt::Microsoft::UI::Xaml::Controls::RichTextBlock;
using winrt::Microsoft::UI::Xaml::Documents::Run;
using winrt::Microsoft::UI::Xaml::Media::SolidColorBrush;

namespace {

std::string_view CompleteUtf8Prefix(std::string_view text) {
    if (text.empty() || static_cast<unsigned char>(text.back()) < 0x80) return text;
    auto start = text.size() - 1;
    while (start > 0 && text.size() - start < 4 && (static_cast<unsigned char>(text[start]) & 0xc0) == 0x80) --start;
    const auto byte = static_cast<unsigned char>(text[start]);
    const std::size_t width = byte >= 0xf0 && byte <= 0xf4 ? 4 :
        byte >= 0xe0 && byte <= 0xef ? 3 : byte >= 0xc2 && byte <= 0xdf ? 2 : 1;
    return text.size() - start < width ? text.substr(0, start) : text;
}

}

TerminalHistoryView::TerminalHistoryView(RichTextBlock surface) : surface_(std::move(surface)) {
    prompts_.Background(SolidColorBrush(winrt::Windows::UI::Color{}));
    surface_.TextHighlighters().Append(prompts_);
    surface_.Blocks().Append(output_);
}

bool TerminalHistoryView::HasSelection() const { return !surface_.SelectedText().empty(); }

void TerminalHistoryView::SetFont(const Microsoft::UI::Xaml::Media::FontFamily& family) {
    surface_.FontFamily(family);
    Microsoft::UI::Xaml::Controls::TextBlock sample;
    sample.FontFamily(family);
    sample.FontSize(surface_.FontSize());
    sample.UseLayoutRounding(false);
    const auto advance = [&](wchar_t glyph) {
        constexpr float infinity = std::numeric_limits<float>::infinity();
        constexpr int count = 128;
        sample.Text(hstring{ std::wstring(count, glyph) });
        sample.Measure({ infinity, infinity });
        return sample.DesiredSize().Width / count;
        };
    // XAML measures CharacterSpacing in thousandths of an em.
    const auto gap = 2 * advance(L'0') - advance(L'中');
    wideSpacing_ = static_cast<int>(std::lround(1000 * gap / sample.FontSize()));
    for (const auto& run : wideRuns_) run.CharacterSpacing(wideSpacing_);
}

void TerminalHistoryView::AppendRuns(std::wstring_view text) {
    const auto inlines = output_.Inlines();
    const auto length = static_cast<std::int32_t>(text.size());
    std::int32_t start = 0;
    bool wide = false;
    const auto append = [&](std::int32_t end) {
        Run run;
        run.Text(hstring{ text.substr(start, end - start) });
        if (wide) {
            run.CharacterSpacing(wideSpacing_);
            wideRuns_.push_back(run);
        }
        inlines.Append(run);
        };
    // Keep trailing ASCII spaces out of the fallback font used for wide glyphs.
    for (std::int32_t i = 0; i < length;) {
        const auto pos = i;
        UChar32 point;
        U16_NEXT(text.data(), i, length, point);
        const auto width = TerminalScreen::CellWidth(point);
        if (!width || (width == 2) == wide) continue;
        if (pos > start) append(pos);
        start = pos;
        wide = width == 2;
    }
    if (start < length) append(length);
}

bool TerminalHistoryView::Render(std::string_view text, std::uint64_t firstByte) {
    text = CompleteUtf8Prefix(text);
    const bool extends = firstByte == firstByte_ && text.starts_with(rendered_);
    if (extends && text.size() == byteCount_) return false;

    const bool selected = HasSelection();
    const auto selectionStart = selected ? surface_.SelectionStart() : nullptr;
    const auto selectionEnd = selected ? surface_.SelectionEnd() : nullptr;

    const bool reset = !extends;
    if (reset) {
        output_.Inlines().Clear();
        wideRuns_.clear();
        byteCount_ = 0;
        characterCount_ = 0;
        prompts_.Ranges().Clear();
    }

    if (byteCount_ < text.size()) {
        const auto tail = DisplayText(text.substr(byteCount_));
        const auto start = characterCount_;
        characterCount_ += static_cast<std::int32_t>(tail.size());
        AppendRuns(tail);

        std::size_t lineStart = byteCount_ == 0 ? 0 : text.rfind('\n', byteCount_ - 1) + 1;
        auto linePosition = start - static_cast<std::int32_t>(DisplayText(text.substr(lineStart, byteCount_ - lineStart)).size());
        while (lineStart < text.size()) {
            const auto newline = text.find('\n', lineStart);
            const auto line = text.substr(lineStart, newline == std::string_view::npos ? newline : newline - lineStart);
            if (const auto prompt = WindowsShellPrompt(line); !prompt.empty() && lineStart + prompt.size() > byteCount_) {
                prompts_.Ranges().Append({linePosition, static_cast<std::int32_t>(DisplayText(prompt).size())});
            }
            if (newline == std::string_view::npos) break;
            linePosition += static_cast<std::int32_t>(DisplayText(line).size()) + 1;
            lineStart = newline + 1;
        }
    }

    if (selected && !reset && !HasSelection()) surface_.Select(selectionStart, selectionEnd);
    firstByte_ = firstByte;
    rendered_.assign(text);
    byteCount_ = text.size();
    surface_.Visibility(text.empty() ? Visibility::Collapsed : Visibility::Visible);
    return true;
}

void TerminalHistoryView::SetColors(Windows::UI::Color foreground, Windows::UI::Color accent) {
    surface_.Foreground(SolidColorBrush(foreground));
    prompts_.Foreground(SolidColorBrush(accent));
}

}
