#include "console_renderer.h"

#include <iostream>

#include "console_output.h"
#include "diag_log.h"

namespace server_console {

std::string SanitizeText(std::string text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t index = 0; index < text.size(); ++index) {
        const auto character = text[index];
        if (character == '\r' && index + 1 < text.size() && text[index + 1] == '\n') continue;
        if (character == '\x1b') {
            if (index + 1 < text.size() && text[index + 1] == '[') {
                index += 2;
                while (index < text.size()) {
                    const auto byte =
                        static_cast<unsigned char>(text[index]);
                    if (byte >= 0x40 && byte <= 0x7e) {
                        break;
                    }
                    ++index;
                }
                continue;
            }
            if (index + 1 < text.size() && text[index + 1] == ']') {
                index += 2;
                while (index < text.size()) {
                    if (text[index] == '\a') {
                        break;
                    }
                    if (text[index] == '\x1b' &&
                        index + 1 < text.size() &&
                        text[index + 1] == '\\') {
                        ++index;
                        break;
                    }
                    ++index;
                }
                continue;
            }
            if (index + 1 < text.size()) {
                ++index;
            }
            continue;
        }

        const auto byte = static_cast<unsigned char>(character);
        if ((byte < 32 &&
                character != '\r' &&
                character != '\n' &&
                character != '\t') ||
            byte == 127) {
            continue;
        }
        result.push_back(character);
    }
    return result;
}

std::string FormatShellPrompt(const ServerClientSnapshot& client) {
    const bool directoryKnown =
        client.authenticated &&
        client.asyncCommandsReady &&
        !client.shellDirectory.workingDirectory.empty();
    const std::string path = directoryKnown
        ? SanitizeText(client.shellDirectory.workingDirectory)
        : std::string("路径未知");
    return "\x1b[93m(" + SanitizeText(client.id) +
        ")\x1b[0m \x1b[92m" + path + ">\x1b[0m ";
}

void PrintCommandEvent(int session, const AsyncCommandEvent& event) {
    switch (event.kind) {
    case AsyncCommandEventKind::Accepted:
        DEBUG_LOG(
            "[",
            session,
            " / ",
            event.taskId,
            "] ACCEPTED\n");
        break;
    case AsyncCommandEventKind::Output:
        rpc::console::Write(
            std::cout,
            SanitizeText(event.output),
            event.truncated ? "\n[部分输出已丢弃]\n" : "");
        break;
    case AsyncCommandEventKind::Completed: {
        if (!event.completion) {
            break;
        }
        const auto& completion = *event.completion;
        if (completion.outcome == "succeeded" &&
            completion.exitCode == 0 && completion.win32Error == 0) {
            if (event.truncated) {
                rpc::console::Write(std::cout, "\n[输出已截断]\n");
            }
            break;
        }
        const auto exit = completion.exitCode
            ? " exit=" + std::to_string(*completion.exitCode)
            : "";
        const auto error = completion.win32Error
            ? " win32=" + std::to_string(completion.win32Error)
            : "";
        rpc::console::Write(
            std::cout,
            "\n[",
            session,
            " / ",
            event.taskId,
            "] COMPLETED ",
            SanitizeText(completion.outcome),
            exit,
            error,
            event.truncated ? " [输出已截断]" : "",
            '\n');
        break;
    }
    }
}

}  // namespace server_console
