#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Documents.h>

namespace rpc::ui::views {

class TerminalHistoryView {
public:
    explicit TerminalHistoryView(winrt::Microsoft::UI::Xaml::Controls::RichTextBlock surface);
    bool Render(std::string_view text, std::uint64_t firstByte);
    void SetColors(winrt::Windows::UI::Color foreground, winrt::Windows::UI::Color accent);

private:
    bool HasSelection() const;
    winrt::Microsoft::UI::Xaml::Controls::RichTextBlock surface_;
    winrt::Microsoft::UI::Xaml::Documents::Paragraph output_;
    winrt::Microsoft::UI::Xaml::Documents::TextHighlighter prompts_;
    std::uint64_t firstByte_ = 0;
    std::size_t byteCount_ = 0;
    std::string rendered_;
    std::int32_t characterCount_ = 0;
};

}
