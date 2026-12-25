#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include "terminal_size.h"

namespace rpc::ui {

class TerminalScreen {
public:
    explicit TerminalScreen(int columns = TerminalSize{}.columns, int rows = TerminalSize{}.rows);
    static int CellWidth(char32_t point);
    void Write(std::string_view utf8);
    void Control(char ch);
    void Move(char operation, int first, int second, bool privateMode);
    std::string Text() const;
    void Reset();

private:
    struct Line {
        std::vector<std::string> cells;
        bool continued = false;
    };
    struct Buffer {
        std::deque<Line> lines;
        int x = 0, y = 0, savedX = 0, savedY = 0;
        bool wrap = false;
    };
    Buffer& Active() { return alternate_ ? other_ : main_; }
    void Advance(bool continued);
    void Put(std::string_view glyph, int width);
    static void Erase(Line& line, int first, int end);
    static void AppendLine(std::string& out, const Line& line);
    int columns_, rows_;
    Buffer main_, other_;
    bool alternate_ = false;
    bool autowrap_ = true;
    std::string history_;
    std::string pending_;
};

}
