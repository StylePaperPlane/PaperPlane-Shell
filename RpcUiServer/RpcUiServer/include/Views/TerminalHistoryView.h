#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

namespace rpc::ui::views {

class TerminalHistoryView {
public:
    explicit TerminalHistoryView(winrt::Microsoft::UI::Xaml::Controls::RichTextBlock surface);
    bool Render(std::string_view text, std::uint64_t firstByte);
    void SetFont(const winrt::Microsoft::UI::Xaml::Media::FontFamily& family);
    void SetColors(winrt::Windows::UI::Color foreground, winrt::Windows::UI::Color accent);

private:
    bool HasSelection() const;
    void AppendRuns(std::wstring_view text);
    winrt::Microsoft::UI::Xaml::Controls::RichTextBlock surface_;
    winrt::Microsoft::UI::Xaml::Documents::Paragraph output_;
    winrt::Microsoft::UI::Xaml::Documents::TextHighlighter prompts_;
    std::vector<winrt::Microsoft::UI::Xaml::Documents::Run> wideRuns_;
    int wideSpacing_ = 0;
    std::uint64_t firstByte_ = 0;
    std::size_t byteCount_ = 0;
    std::string rendered_;
    std::int32_t characterCount_ = 0;
};

}
