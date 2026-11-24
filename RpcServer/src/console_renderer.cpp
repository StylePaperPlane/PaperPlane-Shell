#include "console_renderer.h"

#include <iostream>

#include "console_output.h"
#include "diag_log.h"

namespace server_console {

std::string SanitizeText(std::string text) {
    for (char& character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if ((byte < 32 &&
                character != '\r' &&
                character != '\n' &&
                character != '\t') ||
            byte == 127) {
            character = '?';
        }
    }
    return text;
}

std::string FormatShellPrompt(const ServerClientSnapshot& client) {
    const bool directoryKnown =
        client.authenticated &&
        client.asyncCommandsReady &&
        !client.shellDirectory.workingDirectory.empty();
    const std::string path = directoryKnown
        ? SanitizeText(client.shellDirectory.workingDirectory)
        : std::string("路径未知");
    return "\n\x1b[93m(" + SanitizeText(client.id) +
        ")\x1b[0m \x1b[92m" + path + ">\x1b[0m ";
}

void PrintCommandEvent(int session, const AsyncCommandEvent& event) {
    switch (event.kind) {
    case AsyncCommandEventKind::Accepted:
        DEBUG_LOG(
            "\n[",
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
