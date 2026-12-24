#pragma once

#include <string>
#include <string_view>

namespace rpc::ui {

// Recognizes Windows shell prompts at the beginning of a terminal line.
std::string_view WindowsShellPrompt(std::string_view line);

// Drops the client's echoed control lines while passing normal output through as it arrives.
class ShellTraceFilter {
public:
    static std::string VisibleText(std::string_view screen, bool finished);

    enum class LineBreak { CarriageReturn, LineFeed, Cursor, CursorInLine };
    void Append(char character, std::string& output);
    void Break(LineBreak kind, std::string& output);
    void Finish(std::string& output);

private:
    void FlushLayout(std::string& output);
    enum class Mode { Probe, Plain, Trace, Repaint, AfterRepaint };
    Mode mode_ = Mode::Probe;
    std::string pending_;
    std::size_t layoutBreaks_ = 0;
    char lastTraceCell_ = '\0';
};

}
