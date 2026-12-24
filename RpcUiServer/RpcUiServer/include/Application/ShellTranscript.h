#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "Application/TerminalScreen.h"

namespace rpc::ui {

// Reduces the terminal stream to selectable text, retaining parse state
// across output events. The stored transcript is independent of display style.
class ShellTranscript {
public:
    ShellTranscript() = default;
    ShellTranscript(int columns, int rows) : screen_(columns, rows) {}
    void Append(std::string_view bytes);
    void Resize(TerminalSize size);
    void AppendCommand(std::string_view prompt, std::string_view command);
    void FinishOutput();
    void FinishCommand();
    void Clear();
    const std::string& Text() const { return text_; }
    std::uint64_t FirstByte() const { return firstByte_; }
    std::string_view TrailingPrompt() const;

private:
    void Trim();
    void Render(bool finished);
    void ApplyOutput(std::string_view bytes);
    std::string activeOutput_;
    enum class Escape { Text, Start, Csi, String, StringEnd, Intermediate };
    Escape escape_ = Escape::Text;
    std::string csiParameters_;
    TerminalScreen screen_;
    std::size_t committed_ = 0;
    std::string text_;
    std::uint64_t firstByte_ = 0;
};

}
