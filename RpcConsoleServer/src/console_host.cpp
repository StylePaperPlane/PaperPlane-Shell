#define _CRT_SECURE_NO_WARNINGS

#include "console_host.h"

#include <Windows.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <cctype>
#include <exception>
#include <iostream>
#include <optional>
#include <string>

#include "console_command.h"
#include "console_input.h"
#include "async_command_types.h"
#include "diag_log.h"
#include "console_output.h"
#include "console_renderer.h"

namespace {

void PrintOuterHelp() {
    rpc::console::Write(
        std::cout,
        "[SERVER] 可用指令:\n"
        "  list          - 列出所有客户端\n"
        "  cmd <id/序号> - 切换到指定客户端\n"
        "  exit          - 退出\n");
}

void PrintInnerHelp() {
    rpc::console::Write(
        std::cout,
        "[SERVER] status、cancel、send <任务ID> <输入>、"
        "--timeout <秒数> <命令>、leave。\n"
        "[SERVER] 任务运行中直接输入内容会发送到当前任务。\n");
}

std::string ControlError(ServerControlStatus status) {
    switch (status) {
    case ServerControlStatus::ClientNotFound:
        return "未找到客户端。";
    case ServerControlStatus::ClientOffline:
        return "客户端当前离线。";
    case ServerControlStatus::ClientUnsupported:
        return "客户端尚未建立异步命令通道。";
    case ServerControlStatus::Busy:
        return "当前已有任务在运行。";
    case ServerControlStatus::InvalidRequest:
        return "命令或客户端参数无效。";
    case ServerControlStatus::InternalError:
        return "服务端内部错误。";
    case ServerControlStatus::Success:
        break;
    }
    return {};
}

}  // namespace

ConsoleHost::ConsoleHost(ServerControl& control)
    : control_(control) {}

int ConsoleHost::Run(ConsoleInput& consoleInput) {
    rpc::console::Write(
        std::cout,
        "[SERVER] 等待客户端连接...\n");

    std::optional<TerminalSize> lastSize;
    std::string lastClient;
    const auto resize = [&](TerminalSize size) {
        const auto client = SelectedClientId();
        if (client.empty() || (client == lastClient && size == lastSize)) return;
        if (control_.ResizeTerminal(client, size)) {
            lastClient = client;
            lastSize = size;
        }
    };
    while (true) {
        waitingForInput_ = consoleInput.IsInteractive();
        if (consoleInput.IsInteractive() && !SelectedClient()) {
            rpc::console::Write(
                std::cout,
                "\nRPC-Async-Client > ");
            promptVisible_ = true;
        } else if (consoleInput.IsInteractive() && !HasActiveTask()) {
            PrintPrompt();
        }

        std::string input;
        const auto inputResult = consoleInput.ReadLine(input, resize);
        waitingForInput_ = false;
        promptVisible_ = false;
        if (inputResult == ConsoleInputResult::Interrupt) {
            HandleInterrupt();
            continue;
        }
        if (inputResult == ConsoleInputResult::End) return 0;

        const auto end = input.find_last_not_of(" \n\r\t");
        if (end == std::string::npos) {
            input.clear();
        } else {
            input.erase(end + 1);
        }

        const ConsoleCommand command =
            ParseConsoleCommand(
                input,
                SelectedClient().has_value(),
                HasActiveTask());
        if (command.kind == ConsoleCommandKind::ExitApplication) {
            return 0;
        }
        if (command.kind == ConsoleCommandKind::SelectClient) lastSize.reset();
        HandleCommand(command);
    }
}

bool ConsoleHost::HandleInterrupt() {
    const auto client = SelectedClient();
    if (!client) {
        return true;
    }

    try {
        ClearPrompt();
        const auto status = control_.TaskStatus(client->id);
        if (status && status->phase != "completed") {
            // Each keypress has its own input sequence. cancelRequested is a
            // sticky flag and cannot represent multiple interrupts in a shell.
            if (!control_.SendInput(client->id, status->taskId,
                    std::string(kAsyncCommandInterruptInput))) {
                rpc::console::Write(std::cerr,
                    "\n[HOST] 中断未排队，请等待任务状态更新。\n");
            }
            return true;
        }

        {
            const std::lock_guard lock(selectedMutex_);
            selectedClient_.reset();
        }
        return true;
    } catch (const std::exception& error) {
        rpc::console::Write(
            std::cerr,
            "\n[HOST] ",
            error.what(),
            '\n');
        return true;
    }
}

void ConsoleHost::OnClientConnected(
    const ServerClientSnapshot& client) {
    ClearPrompt();
    {
        const std::lock_guard lock(selectedMutex_);
        if (selectedClient_ && selectedClient_->id == client.id) {
            selectedClient_ = client;
        }
    }
    rpc::console::Write(
        std::cout,
        "\n[SUCCESS] 客户端上线: [",
        client.sessionIndex,
        "] ",
        server_console::SanitizeText(client.id),
        '\n');
    if (waitingForInput_.load() && SelectedClient() && !HasActiveTask()) {
        PrintPrompt();
    }
}

void ConsoleHost::OnClientDisconnected(
    const ServerClientSnapshot& client) {
    ClearPrompt();
    bool selectedClientDropped = false;
    {
        const std::lock_guard lock(selectedMutex_);
        if (selectedClient_ && selectedClient_->id == client.id) {
            selectedClient_.reset();
            selectedClientDropped = true;
        }
    }
    rpc::console::Write(
        std::cerr,
        "\n[WARNING] 客户端 [",
        client.sessionIndex,
        "] ",
        server_console::SanitizeText(client.id),
        " 已断开连接\n");
    if (selectedClientDropped && waitingForInput_.load()) {
        rpc::console::Write(std::cout, "\nRPC-Async-Client > ");
        promptVisible_ = true;
    } else if (waitingForInput_.load() &&
               SelectedClient() &&
               !HasActiveTask()) {
        PrintPrompt();
    }
}

void ConsoleHost::OnClientStateChanged(
    const ServerClientSnapshot& client) {
    const std::lock_guard lock(selectedMutex_);
    if (selectedClient_ && selectedClient_->id == client.id) {
        selectedClient_ = client;
    }
}

void ConsoleHost::OnCommandEvent(
    int sessionIndex,
    const AsyncCommandEvent& event) {
    ClearPrompt();
    server_console::PrintCommandEvent(sessionIndex, event);
    if (waitingForInput_.load() &&
        SelectedClient() &&
        !HasActiveTask()) {
        PrintPrompt();
    }
}

std::optional<ServerClientSnapshot> ConsoleHost::SelectedClient() const {
    const std::lock_guard lock(selectedMutex_);
    return selectedClient_;
}

std::string ConsoleHost::SelectedClientId() const {
    const auto client = SelectedClient();
    return client ? client->id : std::string{};
}

void ConsoleHost::PrintPrompt() const {
    const auto client = SelectedClient();
    if (!client) {
        rpc::console::Write(
            std::cout,
            "RPC-Async-Client > ");
        promptVisible_ = true;
        return;
    }
    rpc::console::Write(
        std::cout,
        server_console::FormatShellPrompt(*client));
    promptVisible_ = true;
}

void ConsoleHost::ClearPrompt() const {
    if (promptVisible_.exchange(false)) {
        rpc::console::Write(std::cout, "\r\x1b[2K");
    }
}

bool ConsoleHost::HasActiveTask() const {
    const auto status = control_.TaskStatus(SelectedClientId());
    return status && status->phase != "completed";
}

std::optional<ServerClientSnapshot> ConsoleHost::ResolveClient(
    const std::string& target) const {
    const bool numeric = !target.empty() && std::all_of(
        target.begin(),
        target.end(),
        [](unsigned char character) {
            return std::isdigit(character) != 0;
        });
    const int sessionIndex = numeric ? std::atoi(target.c_str()) : -1;
    for (const auto& client : control_.Clients()) {
        if ((numeric && client.sessionIndex == sessionIndex) ||
            (!numeric && client.id == target)) {
            return client;
        }
    }
    return std::nullopt;
}

void ConsoleHost::PrintClientList() const {
    const auto clients = control_.Clients();
    rpc::console::Write(
        std::cout,
        "\n--- 当前连接的客户端 ---\n");
    if (clients.empty()) {
        rpc::console::Write(std::cout, "无连接\n");
    } else {
        for (const auto& client : clients) {
            rpc::console::Write(
                std::cout,
                '[',
                client.sessionIndex,
                "] ID: ",
                server_console::SanitizeText(client.id),
                '\n');
        }
    }
    rpc::console::Write(
        std::cout,
        "------------------------\n");
}

void ConsoleHost::PrintStatus() const {
    const auto status = control_.TaskStatus(SelectedClientId());
    if (!status) {
        rpc::console::Write(
            std::cout,
            "[SERVER] 当前没有任务。\n");
        return;
    }
    rpc::console::Write(
        std::cout,
        "[SERVER] [",
        status->taskId,
        "] ",
        status->phase,
        status->outcome.empty() ? "" : " ",
        server_console::SanitizeText(status->outcome),
        "\n[SERVER] command: ",
        server_console::SanitizeText(status->command),
        '\n');
}

void ConsoleHost::HandleCommand(const ConsoleCommand& command) {
    switch (command.kind) {
    case ConsoleCommandKind::Empty:
        return;
    case ConsoleCommandKind::ExitApplication:
        return;
    case ConsoleCommandKind::ListClients:
        PrintClientList();
        return;
    case ConsoleCommandKind::SelectClient: {
        const auto client = ResolveClient(command.target);
        if (!client) {
            rpc::console::Write(
                std::cerr,
                "[SERVER] 未找到客户端 ID 或序号: ",
                server_console::SanitizeText(command.target),
                '\n');
            return;
        }
        {
            const std::lock_guard lock(selectedMutex_);
            selectedClient_ = *client;
        }
        rpc::console::Write(
            std::cout,
            "[SERVER] 已进入异步命令模式。\n");
        return;
    }
    case ConsoleCommandKind::LeaveClient:
        {
            const std::lock_guard lock(selectedMutex_);
            selectedClient_.reset();
        }
        return;
    case ConsoleCommandKind::ShowStatus:
        PrintStatus();
        return;
    case ConsoleCommandKind::CancelTask:
        rpc::console::Write(
            std::cout,
            control_.CancelCommand(SelectedClientId())
                ? "[SERVER] 已请求取消当前任务。\n"
                : "[SERVER] 当前没有可取消的任务。\n");
        return;
    case ConsoleCommandKind::SendInput:
        if (control_.SendInput(
                SelectedClientId(),
                command.taskId,
                command.input)) {
            rpc::console::Write(
                std::cout,
                "[SERVER] 输入已排队，将在客户端心跳时发送。\n");
        } else {
            rpc::console::Write(
                std::cerr,
                "[SERVER] 无法排队输入。请检查任务状态、队列容量和输入长度。\n");
        }
        return;
    case ConsoleCommandKind::RunCommand: {
        const auto active = control_.TaskStatus(SelectedClientId());
        if (active && active->phase != "completed") {
            if (!control_.SendInput(SelectedClientId(), active->taskId, command.command)) {
                rpc::console::Write(std::cerr, "[SERVER] 无法排队输入，请检查任务状态。\n");
            }
            return;
        }
        const auto result = control_.SubmitCommand(
            SelectedClientId(),
            command.command,
            {command.timeoutSeconds});
        if (result.status == ServerControlStatus::Success) {
            DEBUG_LOG(
                "[SERVER] 已提交 [",
                result.taskId,
                "] ",
                server_console::SanitizeText(command.command),
                '\n');
        } else {
            rpc::console::Write(
                std::cerr,
                "[SERVER] ",
                ControlError(result.status),
                '\n');
        }
        return;
    }
    case ConsoleCommandKind::Invalid:
        rpc::console::Write(
            std::cerr,
            "[SERVER] ",
            command.error,
            '\n');
        return;
    case ConsoleCommandKind::Help:
        if (!SelectedClient()) {
            PrintOuterHelp();
        } else {
            PrintInnerHelp();
        }
        return;
    }
}
