#pragma once

#include <Windows.h>

#include <functional>
#include <string>
#include <string_view>
#include "terminal_size.h"

enum class ConsoleInputResult { Line, Interrupt, End };

// Owns native input mode and control-handler registration for the host loop.
// The handler only signals an event. All IPC and host state stay on Run's thread.
class ConsoleInput {
public:
    explicit ConsoleInput(
        HANDLE input = GetStdHandle(STD_INPUT_HANDLE),
        HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE));
    ~ConsoleInput();
    ConsoleInput(const ConsoleInput&) = delete;
    ConsoleInput& operator=(const ConsoleInput&) = delete;

    using ResizeHandler = std::function<void(TerminalSize)>;
    ConsoleInputResult ReadLine(std::string& line, const ResizeHandler& resized = {});
    bool IsInteractive() const { return console_; }

private:
    void Echo(std::wstring_view text);
    void ReportSize(const ResizeHandler& resized) const;
    ConsoleInputResult ReadConsoleLine(std::string& line, const ResizeHandler& resized);
    ConsoleInputResult ReadRedirectedLine(std::string& line);

    HANDLE input_;
    HANDLE output_;
    DWORD originalMode_ = 0;
    bool console_ = false;
};
