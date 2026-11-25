#pragma once

#include <Windows.h>

#include <string>
#include <string_view>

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

    ConsoleInputResult ReadLine(std::string& line);

private:
    void Echo(std::wstring_view text);
    ConsoleInputResult ReadConsoleLine(std::string& line);
    ConsoleInputResult ReadRedirectedLine(std::string& line);

    HANDLE input_;
    HANDLE output_;
    DWORD originalMode_ = 0;
    bool console_ = false;
};
