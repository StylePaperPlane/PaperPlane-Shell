#include "internal/shell_dialect.h"

#include <cctype>
#include <utility>

#include "shell_protocol.h"

namespace {

std::string Lower(std::string value) {
    for (char& ch : value) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return value;
}

// Parsing here only identifies a direct launch. It is not a shell interpreter.
std::optional<std::string> ReadToken(std::string_view& input) {
    const auto start = input.find_first_not_of(" \t");
    if (start == std::string_view::npos) {
        input = {};
        return std::string{};
    }
    input.remove_prefix(start);
    std::string token;
    char quote = 0;
    std::size_t i = 0;
    for (; i < input.size(); ++i) {
        const char ch = input[i];
        if (quote != 0) {
            if (ch == quote) quote = 0;
            else token += ch;
        } else if (ch == '\'' || ch == '"') {
            quote = ch;
        } else if (ch == ' ' || ch == '\t') {
            break;
        } else if (std::string_view("&|;<>\r\n()").find(ch) !=
                   std::string_view::npos) {
            return std::nullopt;
        } else {
            token += ch;
        }
    }
    if (quote != 0 || token.empty()) return std::nullopt;
    input.remove_prefix(i);
    return token;
}

std::string QuoteArgument(std::string_view text, ShellKind parent) {
    if (parent == ShellKind::Cmd) return "\"" + std::string(text) + "\"";
    std::string result = "'";
    for (char ch : text) {
        result += ch;
        if (ch == '\'') result += ch;
    }
    return result + "'";
}

}  // namespace

std::optional<ShellLaunchCommand> PrepareShellLaunch(
    std::string_view input, ShellKind parent, std::string_view promptToken) {
    // PowerShell's invocation operator is allowed only before a direct launch.
    while (!input.empty() && (input.front() == ' ' || input.front() == '\t')) {
        input.remove_prefix(1);
    }
    if (parent != ShellKind::Cmd && input.starts_with("& ")) {
        input.remove_prefix(2);
    }
    const auto program = ReadToken(input);
    if (!program || program->empty()) return std::nullopt;
    auto executable = Lower(*program);
    const auto slash = executable.find_last_of("\\/");
    if (slash != std::string::npos) executable.erase(0, slash + 1);
    if (executable.ends_with(".exe")) executable.resize(executable.size() - 4);

    ShellKind kind;
    if (executable == "cmd") kind = ShellKind::Cmd;
    else if (executable == "powershell") kind = ShellKind::WindowsPowerShell;
    else if (executable == "pwsh") kind = ShellKind::PowerShell;
    else return std::nullopt;

    // Keep flags which run a script and then exit outside the session stack.
    std::string arguments;
    std::string cmdStartup;
    while (!input.empty()) {
        const auto token = ReadToken(input);
        if (!token) return std::nullopt;
        if (token->empty()) break;
        const auto argument = Lower(*token);
        if (kind == ShellKind::Cmd) {
            if (argument == "/k") {
                const auto begin = input.find_first_not_of(" \t");
                if (begin != std::string_view::npos) {
                    cmdStartup = input.substr(begin);
                    // Preserve the payload after /K, including built-in commands.
                    if (cmdStartup.size() > 1 && cmdStartup.front() == '"' &&
                        cmdStartup.back() == '"') {
                        cmdStartup = cmdStartup.substr(1, cmdStartup.size() - 2);
                    }
                }
                break;
            }
            if (argument != "/q" && argument != "/d" &&
                argument != "/a" && argument != "/u" &&
                argument != "/e:on" && argument != "/e:off" &&
                argument != "/f:on" && argument != "/f:off" &&
                argument != "/v:on" && argument != "/v:off") {
                return std::nullopt;
            }
        } else if (argument != "-nologo" && argument != "-noprofile" &&
                   argument != "-noexit" && argument != "-sta" &&
                   argument != "-mta") {
            return std::nullopt;
        }
        arguments += " " + *token;
    }

    std::string command;
    if (kind == ShellKind::Cmd && parent != ShellKind::Cmd) {
        command = "$env:PROMPT = " +
            QuoteArgument(BuildShellPromptValue(promptToken, true), parent) +
            "; ";
    }
    if (parent != ShellKind::Cmd) command += "& ";
    command += QuoteArgument(*program, parent) + arguments;
    // Do not put a complete token on the input channel: ConPTY can echo it.
    // Only execution of the prompt must produce the contiguous token.
    const std::string prefix(promptToken.substr(0, promptToken.size() - 1));
    if (kind == ShellKind::Cmd) {
        if (parent == ShellKind::Cmd) {
            auto startup = BuildShellPromptCommand(promptToken, true);
            if (!cmdStartup.empty()) startup += " & " + cmdStartup;
            command += " /Q /S /K " + QuoteArgument(startup, parent);
        } else {
            command += " /Q";
            if (!cmdStartup.empty()) {
                command += " /S /K " + QuoteArgument(cmdStartup, parent);
            }
        }
    } else {
        command += " -NoLogo -NoExit -Command " + QuoteArgument(
            // Host input is already line-edited. A second editor redraws long
            // prompts with cursor sequences and can split private tokens.
            "Remove-Module PSReadLine -ErrorAction SilentlyContinue; "
            "function global:prompt { [Environment]::NewLine + '" + prefix +
                "' + [char]62 + [Environment]::NewLine + 'PS ' + "
                "$executionContext.SessionState.Path.CurrentLocation + '> ' }", parent);
    }
    return ShellLaunchCommand{kind, std::move(command)};
}
