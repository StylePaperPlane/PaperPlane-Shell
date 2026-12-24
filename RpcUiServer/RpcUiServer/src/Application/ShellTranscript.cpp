#include "Application/ShellTranscript.h"

#include <algorithm>
#include <charconv>

#include "Application/ShellTraceFilter.h"

namespace rpc::ui {
namespace {

int Parameter(std::string_view value) {
    if (value.empty()) return 0;
    int number = 0;
    const auto end = value.data() + value.size();
    const auto result = std::from_chars(value.data(), end, number);
    return result.ec == std::errc{} && result.ptr == end ? number : 0;
}

}

void ShellTranscript::Append(std::string_view bytes) {
    activeOutput_.append(bytes);
    ApplyOutput(bytes);
}

void ShellTranscript::Resize(TerminalSize size) {
    screen_ = TerminalScreen(size.columns, size.rows);
    escape_ = Escape::Text;
    csiParameters_.clear();
    ApplyOutput(activeOutput_);
}

void ShellTranscript::ApplyOutput(std::string_view bytes) {
    std::size_t start = 0;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        const auto value = bytes[i];
        const auto ch = static_cast<unsigned char>(value);
        if (escape_ == Escape::Text && ch >= 0x20 && ch != 0x7f) continue;
        if (i > start) screen_.Write(bytes.substr(start, i - start));
        start = i + 1;
        switch (escape_) {
        case Escape::Text:
            if (ch == 0x1b) escape_ = Escape::Start;
            else screen_.Control(value);
            break;
        case Escape::Start:
            if (ch == '[') {
                csiParameters_.clear();
                escape_ = Escape::Csi;
            } else if (ch == ']' || ch == 'P' || ch == 'X' || ch == '^' || ch == '_') {
                escape_ = Escape::String;
            } else if (ch >= 0x20 && ch <= 0x2f) {
                escape_ = Escape::Intermediate;
            } else {
                if (ch == '7' || ch == '8') {
                    screen_.Move(ch == '7' ? 's' : 'u', 0, 0, false);
                }
                escape_ = Escape::Text;
            }
            break;
        case Escape::Csi:
            if (ch >= 0x40 && ch <= 0x7e) {
                escape_ = Escape::Text;
                std::string_view args = csiParameters_;
                const bool mode = args.starts_with('?');
                if (mode) args.remove_prefix(1);
                const auto separator = args.find(';');
                screen_.Move(
                    value,
                    Parameter(args.substr(0, separator)),
                    separator == args.npos ? 0 : Parameter(args.substr(separator + 1)),
                    mode);
            } else if (csiParameters_.size() < 64) {
                csiParameters_ += value;
            }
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
    if (start < bytes.size()) screen_.Write(bytes.substr(start));
    Render(false);
}

void ShellTranscript::Render(bool finished) {
    text_.resize(committed_);
    text_ += ShellTraceFilter::VisibleText(screen_.Text(), finished);
    Trim();
}

void ShellTranscript::AppendCommand(std::string_view prompt, std::string_view command) {
    FinishOutput();
    const auto visible = TrailingPrompt();
    if (visible.empty() || visible != prompt) {
        if (!text_.empty() && text_.back() != '\n') text_ += '\n';
        text_.append(prompt);
    } else {
        text_.resize(visible.data() - text_.data() + visible.size());
    }
    text_ += ' ';
    text_.append(command);
    text_ += '\n';
    committed_ = text_.size();
    Trim();
}

void ShellTranscript::FinishOutput() {
    Render(true);
    activeOutput_.clear();
    committed_ = text_.size();
    screen_.Reset();
    escape_ = Escape::Text;
    csiParameters_.clear();
}

void ShellTranscript::FinishCommand() {
    FinishOutput();
    if (!text_.empty() && text_.back() != '\n' && TrailingPrompt().empty()) text_ += '\n';
    committed_ = text_.size();
}

std::string_view ShellTranscript::TrailingPrompt() const {
    const auto last = text_.find_last_not_of(" \t\n");
    if (last == std::string::npos || text_[last] != '>') return {};
    const auto newline = text_.rfind('\n', last);
    const auto start = newline == std::string::npos ? 0 : newline + 1;
    const auto line = std::string_view(text_).substr(start, last - start + 1);
    const auto prompt = WindowsShellPrompt(line);
    return prompt.size() == line.size() ? prompt : std::string_view{};
}

void ShellTranscript::Trim() {
    constexpr std::size_t maxBytes = 4 * 1024 * 1024;
    if (text_.size() <= maxBytes) return;
    auto first = text_.size() - maxBytes + 64 * 1024;
    const auto nextLine = text_.find('\n', first);
    if (nextLine != std::string::npos && nextLine - first < 4096) first = nextLine + 1;
    while (first < text_.size() &&
        (static_cast<unsigned char>(text_[first]) & 0xc0) == 0x80) {
        ++first;
    }
    firstByte_ += first;
    text_.erase(0, first);
    committed_ -= (std::min)(first, committed_);
}

void ShellTranscript::Clear() {
    activeOutput_.clear();
    firstByte_ += text_.size();
    text_.clear();
    committed_ = 0;
    screen_.Reset();
    escape_ = Escape::Text;
    csiParameters_.clear();
}

}
