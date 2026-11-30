#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "Application/ShellTraceFilter.h"

namespace rpc::ui {

// Reduces the terminal stream to selectable text, retaining parse state
// across output events. The stored transcript is independent of display style.
class ShellTranscript {
public:
    void Append(std::string_view bytes);
    void AppendCommand(std::string_view prompt, std::string_view command);
    void FinishOutput();
    void FinishCommand();
    void Clear();
    const std::string& Text() const { return text_; }
    std::uint64_t FirstByte() const { return firstByte_; }
    std::string_view TrailingPrompt() const;

private:
    void SeparatePrompt(std::size_t position);
    void Trim();
    enum class Escape { Text, Start, Csi, String, StringEnd, Intermediate };
    Escape escape_ = Escape::Text;
    bool carriageReturn_ = false;
    std::optional<ShellTraceFilter::LineBreak> cursorBreak_;
    std::string csiParameters_;
    ShellTraceFilter traceFilter_;
    std::string text_;
    std::uint64_t firstByte_ = 0;
};

}
