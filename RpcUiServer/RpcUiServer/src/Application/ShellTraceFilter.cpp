#include "Application/ShellTraceFilter.h"

#include <algorithm>
#include <array>
#include <regex>

namespace rpc::ui {
namespace {

constexpr std::string_view kMarkerEcho = "@echo _^_RPC_ASYNC_DONE_";
constexpr std::string_view kMarker = "__RPC_ASYNC_DONE_";
constexpr std::string_view kPrompt = "__RPC_SHELL_";
constexpr std::string_view kPromptCommand = "prompt $___RPC_SHELL_";
constexpr std::string_view kWrappedCommand = "prompt $P$G & ";
constexpr std::string_view kPowerShellCommand = " -NoLogo -NoExit -Command ";
constexpr std::string_view kPowerShellStartup = "Remove-Module PSReadLine";
constexpr std::string_view kPromptSuffix = "_PROMPT__";
constexpr std::string_view kCmdStartup = " /Q /S /K ";
constexpr std::array kPrefixes{kMarkerEcho, kMarker, kPrompt, kPromptCommand, kWrappedCommand,
    std::string_view{"& '"}, std::string_view{"\""}};

enum class Trace { None, Candidate, Partial, Complete };

bool IsPrivate(Trace trace) {
    return trace == Trace::Partial || trace == Trace::Complete;
}

bool IsCodePageInitialize(std::string_view line) {
    static const std::regex pattern(
        R"(^"%SystemRoot%\\System32\\chcp\.com" (?:65001|936)>nul & prompt \$___RPC_SHELL_[\w-]{1,128}\$G$)");
    return std::regex_match(line.begin(), line.end(), pattern);
}

Trace IdentifyTrace(std::string_view line) {
    line = line.substr(0, line.find_last_not_of(" \t") + 1);
    if (IsCodePageInitialize(line)) return Trace::Complete;
    if (line.starts_with(kMarkerEcho) || line.starts_with(kMarker)) {
        const bool echo = line.starts_with(kMarkerEcho);
        const auto prefixLength = echo ? kMarkerEcho.size() : kMarker.size();
        const auto separator = line.find(echo ? "__:%ERRORLEVEL%:" : "__:", prefixLength);
        if (separator != std::string_view::npos) return line.ends_with(":END") || (echo && line.ends_with("END"))
            ? Trace::Complete : Trace::Partial;
        const auto id = line.substr(prefixLength);
        return !id.empty() && id.find_first_not_of("0123456789abcdef-_%ERRORLV:") == std::string_view::npos
            ? Trace::Candidate : Trace::None;
    }
    if (line.starts_with(kPrompt)) {
        if (line.ends_with("__>") && line.find(kPromptSuffix, kPrompt.size()) != std::string_view::npos)
            return Trace::Complete;
        const auto instance = line.substr(kPrompt.size());
        if (!instance.empty() && instance.front() >= '0' && instance.front() <= '9') return Trace::Candidate;
    }
    const auto token = line.find(kPromptCommand);
    const bool wrappedCommand = line.starts_with(kWrappedCommand);
    const bool childCommand = line.starts_with("& '") || line.starts_with('"');
    const auto cmdStartup = childCommand ? line.find(kCmdStartup) : std::string_view::npos;
    if (token != std::string_view::npos && (token == 0 || cmdStartup < token ||
        (wrappedCommand && line.substr(0, token).ends_with(" & ")))) {
        const auto instance = line.substr(token + kPromptCommand.size());
        if (!instance.empty() && instance.front() >= '0' && instance.front() <= '9') {
            if (instance.find(kPromptSuffix) != std::string_view::npos && instance.find("__$G") != std::string_view::npos &&
                (line.ends_with("$G") || (cmdStartup < token && (line.ends_with('\'') || line.ends_with('"')))))
                return Trace::Complete;
            return Trace::Partial;
        }
    }
    const auto launch = line.find(kPowerShellCommand);
    if (launch != std::string_view::npos && (wrappedCommand || childCommand)) {
        auto script = line.substr(launch + kPowerShellCommand.size());
        if (script.starts_with('"') || script.starts_with('\'')) {
            script.remove_prefix(1);
            if (script.starts_with(kPowerShellStartup) || kPowerShellStartup.starts_with(script)) {
                if (script.find(kPrompt) == std::string_view::npos) return Trace::Candidate;
                const bool ended = wrappedCommand ? token != std::string_view::npos && line.ends_with("$G") :
                    line.ends_with("}\"") || line.ends_with("}'");
                return ended ? Trace::Complete : Trace::Partial;
            }
        }
    }
    return wrappedCommand || cmdStartup != std::string_view::npos ? Trace::Candidate : Trace::None;
}

Trace IdentifyWrappedTrace(std::string_view text) {
    if (text.find('\n') == std::string::npos) return IdentifyTrace(text);
    std::string compact;
    compact.reserve(text.size());
    for (const auto character : text) if (character != '\n') compact += character;
    const auto trace = IdentifyTrace(compact);
    if (trace == Trace::Complete) return trace;

    // At the right margin ConPTY can repaint the last cell before the wrapped text.
    compact.clear();
    bool wrapped = false;
    for (const auto character : text) {
        if (character == '\n') wrapped = true;
        else {
            if (!wrapped || compact.empty() || compact.back() != character) compact += character;
            wrapped = false;
        }
    }
    return IdentifyTrace(compact) == Trace::Complete ? Trace::Complete : trace;
}

Trace ExtractTrace(std::string& pending, std::string& output, std::size_t& layoutBreaks) {
    const auto trace = IdentifyWrappedTrace(pending);
    if (trace == Trace::Complete) return trace;
    const auto line = pending.rfind('\n');
    if (line == std::string::npos) return trace;
    const std::string_view bytes = pending;
    const auto previous = bytes.substr(0, line);
    const auto current = bytes.substr(line + 1);
    const auto independent = IdentifyTrace(current);
    const bool markerStarts = independent == Trace::Candidate &&
        (current.starts_with(kMarkerEcho) || current.starts_with(kMarker));
    if ((!IsPrivate(independent) && !markerStarts) ||
        (previous.ends_with(" & ") && current.starts_with(kPromptCommand))) return trace;
    if (!IsPrivate(IdentifyWrappedTrace(previous))) {
        output.append(layoutBreaks, '\n');
        output.append(pending, 0, line + 1);
        layoutBreaks = 0;
    }
    pending.erase(0, line + 1);
    return independent;
}

}

std::string_view WindowsShellPrompt(std::string_view line) {
    const auto offset = line.starts_with("PS ") ? 3U : 0U;
    const auto path = line.substr(offset);
    const auto endsAt = path.find_first_of(">\r\n");
    if (endsAt == std::string_view::npos || path[endsAt] != '>') return {};
    const auto letter = !path.empty() && ((path[0] >= 'a' && path[0] <= 'z') || (path[0] >= 'A' && path[0] <= 'Z'));
    const bool drive = letter && endsAt >= 3 && path.substr(1, 2) == ":\\";
    const bool network = endsAt > 2 && path.starts_with("\\\\");
    return drive || network ? line.substr(0, offset + endsAt + 1) : std::string_view{};
}

void ShellTraceFilter::Append(char character, std::string& output) {
    if (mode_ == Mode::AfterRepaint) mode_ = Mode::Probe;
    if (mode_ == Mode::Repaint) {
        if (pending_.empty() && character == lastTraceCell_) {
            pending_ += character;
            return;
        }
        mode_ = pending_.empty() ? Mode::Probe : Mode::Plain;
        if (mode_ == Mode::Plain) {
            FlushLayout(output);
            output.append(pending_);
            pending_.clear();
        }
    }
    lastTraceCell_ = '\0';
    if (mode_ == Mode::Plain) {
        output += character;
        return;
    }

    pending_ += character;
    if (mode_ == Mode::Probe) {
        const std::string_view probe = pending_;
        if (std::ranges::find(kPrefixes, probe) != kPrefixes.end()) mode_ = Mode::Trace;
        else if (std::ranges::none_of(kPrefixes, [probe](auto prefix) { return prefix.starts_with(probe); })) {
            FlushLayout(output);
            output.append(pending_);
            pending_.clear();
            mode_ = Mode::Plain;
        }
    } else if (pending_.size() >= 64 * 1024) {
        Finish(output);
        mode_ = Mode::Plain;
    }
}

void ShellTraceFilter::Break(LineBreak kind, std::string& output) {
    if ((kind == LineBreak::Cursor || kind == LineBreak::CursorInLine) && pending_.ends_with('\n')) return;
    if (mode_ == Mode::Repaint && !pending_.empty()) {
        // The cursor revisited the final cell of a control line that was already consumed.
        pending_.clear();
        layoutBreaks_ = 0;
        mode_ = Mode::AfterRepaint;
        return;
    }
    if (mode_ == Mode::AfterRepaint && kind == LineBreak::LineFeed) return;
    if (mode_ == Mode::Plain) {
        output += '\n';
    } else if (pending_.empty()) {
        // ConPTY also emits bare line feeds to position its private prompt and completion echo.
        if (kind == LineBreak::CursorInLine && lastTraceCell_ != '\0') {
            mode_ = Mode::Repaint;
            return;
        }
        if (kind == LineBreak::LineFeed) ++layoutBreaks_;
        else if (kind == LineBreak::CarriageReturn) {
            lastTraceCell_ = '\0';
            FlushLayout(output);
            output += '\n';
        }
    } else {
        const auto trace = mode_ == Mode::Trace ? ExtractTrace(pending_, output, layoutBreaks_) : Trace::None;
        if (trace == Trace::Partial || trace == Trace::Candidate) {
            pending_ += '\n';
            return;
        }
        if (trace == Trace::Complete) {
            lastTraceCell_ = pending_[pending_.find_last_not_of(" \t\n")];
            layoutBreaks_ = 0;
            pending_.clear();
            mode_ = kind == LineBreak::CursorInLine ? Mode::Repaint : Mode::Probe;
            return;
        }
        FlushLayout(output);
        output.append(pending_);
        output += '\n';
    }
    pending_.clear();
    mode_ = Mode::Probe;
}

void ShellTraceFilter::Finish(std::string& output) {
    const auto trace = ExtractTrace(pending_, output, layoutBreaks_);
    if (mode_ != Mode::Repaint && !pending_.empty() && !IsPrivate(trace)) {
        FlushLayout(output);
        output.append(pending_);
    }
    pending_.clear();
    layoutBreaks_ = 0;
    lastTraceCell_ = '\0';
    mode_ = Mode::Probe;
}

void ShellTraceFilter::FlushLayout(std::string& output) {
    output.append(layoutBreaks_, '\n');
    layoutBreaks_ = 0;
}

std::string ShellTraceFilter::VisibleText(std::string_view screen, bool finished) {
    constexpr std::string_view redirect = "cd > \"";
    constexpr std::string_view setPrompt = "prompt $___RPC_SHELL_";
    static const std::regex promptPrefix(R"(^__RPC_SHELL_[\w-]{1,128}>[ \t]*(?=\S))");
    static const std::regex fragment(
        R"((?:@echo _\^_RPC_ASYNC_DONE_[\w-]{0,128}(?::[%A-Z:]{0,16})?|__RPC_ASYNC_DONE_[\w-]{0,128}(?::-?\d{0,10}(?::(?:E(?:ND?)?)?)?)?|__RPC_SHELL_[\w-]{0,128}|prompt \$___RPC_SHELL_[\w-]{0,128}\$?|prompt \$P\$G & .{0,512}))");
    static const std::regex internal(
        R"((?:@echo _\^_RPC_ASYNC_DONE_[\w-]{0,128}__?:%ERRORLEVEL%:END|__RPC_ASYNC_DONE_[\w-]{0,128}__?:-?\d{1,10}:END|(?:prompt \$P\$G & .{0,512} & )?prompt \$___RPC_SHELL_[\w-]{1,128}\$G|__RPC_SHELL_[\w-]{1,128}>)[ \t]*)");
    const auto possible = [&](std::string_view text) {
        if (text.empty()) return false;
        for (const auto prefix : kPrefixes) {
            if (prefix.starts_with(text)) return true;
            if (text.starts_with(prefix) || text.starts_with(redirect)) {
                return text.size() <= 4096;
            }
        }
        return false;
    };

    std::string result;
    result.reserve(screen.size());
    while (!screen.empty()) {
        const auto end = screen.find('\n');
        auto length = end == screen.npos ? screen.size() : end + 1;
        const auto line = screen.substr(0, end);
        auto start = line.find_first_not_of(" \t");
        if (start != line.npos && !possible(line.substr(start))) {
            start = line.find("__RPC_", start);
        }
        if (start != line.npos && possible(line.substr(start))) {
            const auto body = line.substr(0, start).find_first_not_of(" \t") == line.npos
                ? std::string_view{}
                : line.substr(0, start);
            std::string joined(line.substr(start));
            auto consumed = length;
            while (possible(joined)) {
                std::smatch prompt;
                if (joined.starts_with("__RPC_SHELL_") &&
                    std::regex_search(joined, prompt, promptPrefix)) {
                    joined.erase(0, prompt.length());
                    if (!possible(joined)) break;
                }
                bool probeFragment = false;
                if (joined.starts_with(redirect)) {
                    constexpr std::string_view suffix = "\" & prompt $___RPC_SHELL_";
                    const auto quote = joined.find('"', redirect.size());
                    const auto tail = quote == joined.npos
                        ? std::string_view{}
                        : std::string_view(joined).substr(quote);
                    if (tail.starts_with(suffix)) {
                        joined.erase(0, quote + suffix.size() - setPrompt.size());
                    } else {
                        probeFragment = suffix.starts_with(tail);
                    }
                }
                const auto trace = IdentifyWrappedTrace(joined);
                if (trace == Trace::Complete ||
                    (!finished && (trace == Trace::Partial || trace == Trace::Candidate)) ||
                    IsCodePageInitialize(joined) ||
                    std::regex_match(joined, internal)) {
                    result.append(body);
                    if (!body.empty() && screen[consumed - 1] == '\n') result += '\n';
                    screen.remove_prefix(consumed);
                    length = 0;
                    break;
                }
                const bool partial = std::any_of(
                    kPrefixes.begin(),
                    kPrefixes.end(),
                    [&](auto prefix) { return prefix.starts_with(joined); });
                if (!partial && !probeFragment &&
                    !std::regex_match(joined, fragment)) {
                    break;
                }
                if (consumed == screen.size()) {
                    if (!finished || joined.starts_with("__RPC_ASYNC_DONE_") ||
                        joined.starts_with("@echo _^_RPC_ASYNC_DONE_")) {
                        result.append(body);
                        return result;
                    }
                    break;
                }
                const auto rest = screen.substr(consumed);
                const auto next = rest.find('\n');
                const auto part = rest.substr(0, next);
                if (part.empty() || joined.size() + part.size() > 8192) break;
                joined.append(part);
                consumed += part.size() + (next != rest.npos);
            }
        }
        if (length) {
            result.append(screen.substr(0, length));
            screen.remove_prefix(length);
        }
    }
    return result;
}

}
