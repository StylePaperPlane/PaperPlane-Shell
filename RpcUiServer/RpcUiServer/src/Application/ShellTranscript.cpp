#include "Application/ShellTranscript.h"

#include <charconv>

namespace rpc::ui {
namespace {

bool IsCursorInsideLine(std::string_view parameters) {
    const auto separator = parameters.find(';');
    if (separator == std::string_view::npos) return false;
    const auto column = parameters.substr(separator + 1);
    const auto end = column.data() + column.size();
    unsigned value = 0;
    const auto result = std::from_chars(column.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end && value > 1;
}

}

void ShellTranscript::Append(std::string_view bytes) {
    using Break = ShellTraceFilter::LineBreak;
    for (const auto value : bytes) {
        const auto ch = static_cast<unsigned char>(value);
        switch (escape_) {
        case Escape::Text:
            if (ch == 0x1b) escape_ = Escape::Start;
            else if (ch == '\r') carriageReturn_ = true;
            else if (ch == '\n') {
                traceFilter_.Break(carriageReturn_ ? Break::CarriageReturn : Break::LineFeed, text_);
                carriageReturn_ = false;
                cursorBreak_.reset();
            } else if (ch == '\t' || (ch >= 0x20 && ch != 0x7f)) {
                if (cursorBreak_) traceFilter_.Break(*cursorBreak_, text_);
                carriageReturn_ = false;
                cursorBreak_.reset();
                traceFilter_.Append(value, text_);
            }
            break;
        case Escape::Start:
            if (ch == '[') {
                csiParameters_.clear();
                escape_ = Escape::Csi;
            }
            else if (ch == ']' || ch == 'P' || ch == 'X' || ch == '^' || ch == '_') escape_ = Escape::String;
            else if (ch >= 0x20 && ch <= 0x2f) escape_ = Escape::Intermediate;
            else escape_ = Escape::Text;
            break;
        case Escape::Csi:
            if (ch >= 0x40 && ch <= 0x7e) {
                escape_ = Escape::Text;
                // A line feed can describe the same transition as the cursor move.
                if (ch == 'H') cursorBreak_ = csiParameters_.size() < 32 && IsCursorInsideLine(csiParameters_)
                    ? Break::CursorInLine : Break::Cursor;
            } else if (csiParameters_.size() < 32) csiParameters_ += value;
            break;
        case Escape::String:
            if (ch == 7) escape_ = Escape::Text;
            else if (ch == 0x1b) escape_ = Escape::StringEnd;
            break;
        case Escape::StringEnd:
            escape_ = ch == '\\' || ch == 7 ? Escape::Text : Escape::String;
            break;
        case Escape::Intermediate:
            if (ch >= 0x30 && ch <= 0x7e) escape_ = Escape::Text;
            break;
        }
    }
    if (const auto prompt = TrailingPrompt(); !prompt.empty()) SeparatePrompt(prompt.data() - text_.data());
    Trim();
}

void ShellTranscript::AppendCommand(std::string_view prompt, std::string_view command) {
    FinishOutput();
    if (const auto visible = TrailingPrompt(); !visible.empty() && visible == prompt) {
        text_.resize(visible.data() - text_.data() + visible.size());
    } else {
        if (!text_.empty() && text_.back() != '\n') text_ += '\n';
        text_.append(prompt);
    }
    text_ += ' ';
    text_.append(command);
    text_ += '\n';
    Trim();
}

void ShellTranscript::FinishOutput() {
    if (cursorBreak_) traceFilter_.Break(*cursorBreak_, text_);
    carriageReturn_ = false;
    cursorBreak_.reset();
    traceFilter_.Finish(text_);
    Trim();
}

void ShellTranscript::FinishCommand() {
    FinishOutput();
    const auto prompt = TrailingPrompt();
    SeparatePrompt(prompt.empty() ? text_.size() : prompt.data() - text_.data());
    Trim();
}

void ShellTranscript::SeparatePrompt(std::size_t position) {
    if (position == 0) return;
    const auto previous = std::string_view(text_).substr(0, position);
    if (!previous.ends_with("\n\n")) text_.insert(position, previous.ends_with('\n') ? "\n" : "\n\n");
}

std::string_view ShellTranscript::TrailingPrompt() const {
    const auto last = text_.find_last_not_of(" \t\n");
    if (last == std::string::npos || text_[last] != '>') return {};
    const auto start = text_.rfind('\n', last) + 1;
    const auto line = std::string_view(text_).substr(start, last - start + 1);
    const auto prompt = WindowsShellPrompt(line);
    return prompt.size() == line.size() ? prompt : std::string_view{};
}

void ShellTranscript::Trim() {
    constexpr std::size_t maxBytes = 4 * 1024 * 1024;
    if (text_.size() > maxBytes) {
        auto first = text_.size() - maxBytes + 64 * 1024;
        const auto nextLine = text_.find('\n', first);
        if (nextLine != std::string::npos && nextLine - first < 4096) first = nextLine + 1;
        while (first < text_.size() && (static_cast<unsigned char>(text_[first]) & 0xc0) == 0x80) ++first;
        firstByte_ += first;
        text_.erase(0, first);
    }
}

void ShellTranscript::Clear() {
    firstByte_ += text_.size();
    text_.clear();
    carriageReturn_ = false;
    cursorBreak_.reset();
    traceFilter_ = {};
}

}
