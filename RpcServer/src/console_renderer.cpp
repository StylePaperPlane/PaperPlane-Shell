#include "console_renderer.h"

#include <iostream>

#include "console_output.h"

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

void PrintCommandEvent(int session, const AsyncCommandEvent& event) {
    switch (event.kind) {
    case AsyncCommandEventKind::Accepted:
        rpc::console::Write(
            std::cout,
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
        const auto& completion = *event.completion;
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
