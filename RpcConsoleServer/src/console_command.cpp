#include "console_command.h"

#include <charconv>
#include <utility>

#include "async_command_types.h"

namespace {

std::string_view TrimLeft(std::string_view text) {
    const auto offset = text.find_first_not_of(" \t");
    return offset == std::string_view::npos
        ? std::string_view{}
        : text.substr(offset);
}

ConsoleCommand Invalid(std::string message) {
    ConsoleCommand command;
    command.kind = ConsoleCommandKind::Invalid;
    command.error = std::move(message);
    return command;
}

ConsoleCommand ParseSend(std::string_view input) {
    ConsoleCommand command;
    command.kind = ConsoleCommandKind::SendInput;

    if (input.size() <= 5) {
        return Invalid("用法: send <任务ID> <输入文本>");
    }

    std::string_view rest = input;
    rest.remove_prefix(5);
    rest = TrimLeft(rest);
    const auto separator = rest.find_first_of(" \t");
    if (separator == std::string_view::npos) {
        command.taskId = rest;
        return command;
    }

    command.taskId = rest.substr(0, separator);
    command.input = std::string(TrimLeft(rest.substr(separator)));
    if (command.taskId.empty() ||
        command.input.size() > kAsyncCommandInputMaxLength) {
        return Invalid("用法: send <任务ID> <输入文本>");
    }
    return command;
}
ConsoleCommand ParseRun(std::string_view input) {
    ConsoleCommand command;
    command.kind = ConsoleCommandKind::RunCommand;
    command.command = std::string(input);

    constexpr std::string_view timeoutPrefix = "--timeout ";
    if (!input.starts_with(timeoutPrefix)) {
        return command;
    }

    std::string_view rest = input;
    rest.remove_prefix(timeoutPrefix.size());
    const auto separator = rest.find_first_of(" \t");
    if (separator == std::string_view::npos) {
        return Invalid("用法: --timeout <秒数> <命令>");
    }

    std::uint32_t seconds = 0;
    const auto number = rest.substr(0, separator);
    const auto parsed = std::from_chars(
        number.data(),
        number.data() + number.size(),
        seconds);
    if (parsed.ec != std::errc{} ||
        parsed.ptr != number.data() + number.size() ||
        seconds == 0) {
        return Invalid("--timeout 需要正整数秒数。");
    }

    rest = TrimLeft(rest.substr(separator));
    if (rest.empty() || rest.size() > kAsyncCommandMaxLength) {
        return Invalid(
            rest.empty() ? "命令不能为空。" : "命令过长。");
    }
    command.timeoutSeconds = seconds;
    command.command = std::string(rest);
    return command;
}

}  // namespace

ConsoleCommand ParseConsoleCommand(
    std::string_view input,
    bool clientSelected,
    bool taskActive) {
    ConsoleCommand command;
    if (input.empty()) {
        return command;
    }

    if (!clientSelected) {
        if (input == "exit") {
            command.kind = ConsoleCommandKind::ExitApplication;
            return command;
        }
        if (input == "list") {
            command.kind = ConsoleCommandKind::ListClients;
            return command;
        }
        if (input.starts_with("cmd ")) {
            command.kind = ConsoleCommandKind::SelectClient;
            command.target = std::string(TrimLeft(input.substr(4)));
            return command.target.empty()
                ? Invalid("用法: cmd <客户端ID或序号>")
                : command;
        }
        command.kind = ConsoleCommandKind::Help;
        return command;
    }

    if (input == "leave") {
        command.kind = ConsoleCommandKind::LeaveClient;
    } else if (taskActive) {
        if (input == "status") {
            command.kind = ConsoleCommandKind::ShowStatus;
        } else if (input == "cancel") {
            command.kind = ConsoleCommandKind::CancelTask;
        } else if (input == "send" || input.starts_with("send ")) {
            return ParseSend(input);
        } else {
            command.kind = ConsoleCommandKind::RunCommand;
            command.command = std::string(input);
        }
    } else if (input == "exit") {
        command.kind = ConsoleCommandKind::LeaveClient;
    } else if (input == "status") {
        command.kind = ConsoleCommandKind::ShowStatus;
    } else if (input == "cancel") {
        command.kind = ConsoleCommandKind::CancelTask;
    } else if (input == "send" || input.starts_with("send ")) {
        return ParseSend(input);
    } else {
        return ParseRun(input);
    }
    return command;
}
