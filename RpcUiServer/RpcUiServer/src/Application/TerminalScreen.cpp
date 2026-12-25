#include "Application/TerminalScreen.h"

#include <algorithm>
#include <icu.h>

#pragma comment(lib, "icu.lib")

namespace rpc::ui {

int TerminalScreen::CellWidth(char32_t point) {
    if (point < 128) return 1;
    const auto type = u_charType(point);
    if (type == U_NON_SPACING_MARK || type == U_ENCLOSING_MARK || type == U_FORMAT_CHAR ||
        u_hasBinaryProperty(point, UCHAR_EMOJI_MODIFIER)) return 0;
    const auto east = u_getIntPropertyValue(point, UCHAR_EAST_ASIAN_WIDTH);
    return east == U_EA_WIDE || east == U_EA_FULLWIDTH ||
        u_hasBinaryProperty(point, UCHAR_EMOJI_PRESENTATION) ? 2 : 1;
}



TerminalScreen::TerminalScreen(int columns, int rows)
    : columns_(std::max(2, columns)), rows_(std::max(1, rows)) {
    Reset();
}

void TerminalScreen::Reset() {
    main_ = {};
    main_.lines.resize(rows_);
    other_ = {};
    alternate_ = false;
    autowrap_ = true;
    pending_.clear();
    history_.clear();
}

void TerminalScreen::AppendLine(std::string& out, const Line& line) {
    for (const auto& cell : line.cells) out.append(cell);
}

void TerminalScreen::Advance(bool continued) {
    auto& b = Active();
    if (++b.y == rows_) {
        if (!alternate_) {
            AppendLine(history_, b.lines.front());
            if (!(rows_ == 1 ? continued : b.lines[1].continued)) history_ += '\n';
        }
        b.lines.pop_front();
        b.lines.emplace_back();
        --b.y;
    }
    b.x = 0;
    b.wrap = false;
    b.lines[b.y].continued = continued;
}

void TerminalScreen::Erase(Line& line, int first, int end) {
    auto& cells = line.cells;
    const int count = static_cast<int>(cells.size());
    if (first >= count || first >= end) return;
    // A wide character owns both its leading cell and an empty continuation.
    if (first && cells[first].empty()) --first;
    if (end < count && cells[end].empty()) ++end;
    if (end >= count) cells.resize(first);
    else std::fill(cells.begin() + first, cells.begin() + end, " ");
}

void TerminalScreen::Put(std::string_view glyph, int width) {
    auto& b = Active();
    auto& previous = b.lines[b.y].cells;
    int last = b.wrap ? b.x : b.x - 1;
    if (last >= 0 && last < static_cast<int>(previous.size())) {
        if (previous[last].empty()) --last;
        if (last >= 0 && (!width || previous[last].ends_with("\xe2\x80\x8d"))) {
            previous[last].append(glyph);
            return;
        }
    }
    if (!width) return;
    if (autowrap_ && (b.wrap || b.x + width > columns_)) Advance(true);
    b.x = std::min(b.x, columns_ - width);
    auto& line = b.lines[b.y];
    auto& cells = line.cells;
    Erase(line, b.x, b.x + width);
    if (static_cast<int>(cells.size()) < b.x + width) cells.resize(b.x + width, " ");
    cells[b.x].assign(glyph);
    if (width == 2) cells[b.x + 1].clear();
    b.x += width;
    b.wrap = b.x == columns_;
    if (b.wrap) --b.x;
}

void TerminalScreen::Write(std::string_view utf8) {
    pending_.append(utf8);
    const auto* data = reinterpret_cast<const std::uint8_t*>(pending_.data());
    const int size = static_cast<int>(pending_.size());
    int offset = 0;
    while (offset < size) {
        const int start = offset;
        if (U8_IS_LEAD(data[offset]) && offset + U8_COUNT_TRAIL_BYTES(data[offset]) >= size) break;
        UChar32 point;
        U8_NEXT(data, offset, size, point);
        if (point < 0) Put("\xef\xbf\xbd", 1);
        else Put(std::string_view(pending_).substr(start, offset - start), CellWidth(point));
    }
    pending_.erase(0, offset);
}

void TerminalScreen::Control(char ch) {
    auto& b = Active();
    switch (ch) {
    case '\r': b.x = 0; break;
    case '\n': Advance(false); return;
    case '\b': b.x = std::max(0, b.x - 1); break;
    case '\t': b.x = std::min(columns_ - 1, (b.x / 8 + 1) * 8); break;
    default: return;
    }
    b.wrap = false;
}

void TerminalScreen::Move(char op, int first, int second, bool privateMode) {
    if (privateMode) {
        if (op != 'h' && op != 'l') return;
        if (first == 7) autowrap_ = op == 'h';
        if (first == 1049 || first == 47 || first == 1047) {
            alternate_ = op == 'h';
            other_ = {};
            if (alternate_) other_.lines.resize(rows_);
        }
        return;
    }
    auto& b = Active();
    auto& line = b.lines[b.y];
    const int n = std::clamp(first, 1, std::max(rows_, columns_));
    switch (op) {
    case 'A': b.y -= n; break;
    case 'B': b.y += n; break;
    case 'C': b.x += n; break;
    case 'D': b.x -= n; break;
    case 'E': b.y += n; b.x = 0; break;
    case 'F': b.y -= n; b.x = 0; break;
    case 'G': b.x = n - 1; break;
    case 'd': b.y = n - 1; break;
    case 'H': case 'f': b.y = n - 1; b.x = std::max(1, second) - 1; break;
    case 's': b.savedX = b.x; b.savedY = b.y; return;
    case 'u': b.x = b.savedX; b.y = b.savedY; break;
    case 'X': Erase(line, b.x, b.x + n); break;
    case 'K':
        if (first == 0) Erase(line, b.x, columns_);
        if (first == 1) Erase(line, 0, b.x + 1);
        if (first == 2) line = {};
        break;
    case 'J':
        if (first == 0) {
            Erase(line, b.x, columns_);
            for (int i = b.y + 1; i < rows_; ++i) b.lines[i] = {};
        } else if (first == 1) {
            Erase(line, 0, b.x + 1);
            for (int i = 0; i < b.y; ++i) b.lines[i] = {};
        } else if (first == 2) b.lines.assign(rows_, Line{});
        else if (first == 3 && !alternate_) history_.clear();
        break;
    default: return;
    }
    b.x = std::clamp(b.x, 0, columns_ - 1);
    b.y = std::clamp(b.y, 0, rows_ - 1);
    b.wrap = false;
}

std::string TerminalScreen::Text() const {
    const auto& b = alternate_ ? other_ : main_;
    std::string out = alternate_ ? std::string{} : history_;
    int last = rows_ - 1;
    while (last > b.y && b.lines[last].cells.empty()) --last;
    for (int i = 0; i <= last; ++i) {
        if (i && !b.lines[i].continued) out += '\n';
        AppendLine(out, b.lines[i]);
    }
    return out;
}

}
