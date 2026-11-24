#define _CRT_SECURE_NO_WARNINGS

#include "command_console.h"

#include <rpc.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <thread>

#include "client_directory.h"
#include "console_command.h"
#include "console_output.h"
#include "console_renderer.h"
#include "transport_config.h"

namespace {

void PrintClientPrompt(const std::string& selectedClientId) {
    if (!selectedClientId.empty()) {
        rpc::console::Write(
            std::cout,
            "\nRPC-Async-Shell [",
            server_console::SanitizeText(selectedClientId),
            "] > ");
    }
}

void WatchdogLoop(ServerState* state) {
    while (true) {
        Sleep(1000);
        const auto removedClients = state->clients.RemoveTimedOut(
            GetTickCount64(),
            rpcconfig::kClientTimeoutMs);
        for (const auto& client : removedClients) {
            rpc::console::Write(
                std::cerr,
                "\n[WARNING] 客户端 [",
                client->sessionIndex,
                "] ",
                server_console::SanitizeText(client->id),
                " 断开连接 (超时>",
                rpcconfig::kClientTimeoutMs,
                "ms)\n");
        }
    }
}

void PrintClientList(ServerState& state) {
    const auto clients = state.clients.Snapshot();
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
                client->sessionIndex,
                "] ID: ",
                server_console::SanitizeText(client->id),
                '\n');
        }
    }
    rpc::console::Write(
        std::cout,
        "------------------------\n");
}

std::shared_ptr<ClientState> ResolveClient(
    ServerState& state,
    const std::string& target) {
    const bool numeric = !target.empty() && std::all_of(
        target.begin(),
        target.end(),
        [](unsigned char character) {
            return std::isdigit(character) != 0;
        });
    return numeric
        ? state.clients.FindBySessionIndex(
            std::atoi(target.c_str()))
        : state.clients.Find(target);
}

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
        "--timeout <秒数> <命令>、exit。\n");
}

void PrintStatus(
    ServerState& state,
    const std::string& clientId) {
    const auto status = state.commands.Status(clientId);
    if (!status) {
        rpc::console::Write(
            std::cout,
            "[SERVER] 当前没有任务。\n");
        return;
    }
    rpc::console::Write(
        std::cout,
        "[SERVER] [",
        status->id,
        "] ",
        status->phase,
        status->outcome.empty() ? "" : " ",
        server_console::SanitizeText(status->outcome),
        "\n[SERVER] command: ",
        server_console::SanitizeText(status->command),
        '\n');
}

void SubmitCommand(
    ServerState& state,
    const std::string& clientId,
    const ConsoleCommand& command) {
    const auto client = state.clients.Find(clientId);
    if (!client || !client->isAuthenticated.load()) {
        rpc::console::Write(
            std::cerr,
            "[SERVER] 客户端当前离线。\n");
        return;
    }
    if (!client->asyncCommandsReady.load()) {
        rpc::console::Write(
            std::cerr,
            "[SERVER] 客户端尚未建立异步命令通道。\n");
        return;
    }

    UUID uuid{};
    const RPC_STATUS status = UuidCreate(&uuid);
    RPC_CSTR text = nullptr;
    if ((status != RPC_S_OK &&
            status != RPC_S_UUID_LOCAL_ONLY) ||
        UuidToStringA(&uuid, &text) != RPC_S_OK) {
        rpc::console::Write(
            std::cerr,
            "[SERVER] 无法生成任务 ID。\n");
        return;
    }
    const std::string taskId(reinterpret_cast<const char*>(text));
    RpcStringFreeA(&text);

    if (state.commands.Submit(
            clientId,
            {taskId, command.command, command.timeoutSeconds})) {
        rpc::console::Write(
            std::cout,
            "[SERVER] 已提交 [",
            taskId,
            "] ",
            server_console::SanitizeText(command.command),
            "\n");
    } else {
        rpc::console::Write(
            std::cout,
            "[SERVER] 当前已有任务在运行。\n");
    }
}

void HandleCommand(
    ServerState& state,
    std::string& selectedClientId,
    const ConsoleCommand& command) {
    switch (command.kind) {
    case ConsoleCommandKind::Empty:
        return;
    case ConsoleCommandKind::ExitApplication:
        exit(0);
    case ConsoleCommandKind::ListClients:
        PrintClientList(state);
        return;
    case ConsoleCommandKind::SelectClient: {
        const auto client = ResolveClient(state, command.target);
        if (!client) {
            rpc::console::Write(
                std::cerr,
                "[SERVER] 未找到客户端 ID 或序号: ",
                server_console::SanitizeText(command.target),
                '\n');
            return;
        }
        selectedClientId = client->id;
        rpc::console::Write(
            std::cout,
            "[SERVER] 已进入异步命令模式。\n");
        return;
    }
    case ConsoleCommandKind::LeaveClient:
        selectedClientId.clear();
        return;
    case ConsoleCommandKind::ShowStatus:
        PrintStatus(state, selectedClientId);
        return;
    case ConsoleCommandKind::CancelTask:
        if (state.commands.Cancel(selectedClientId)) {
            rpc::console::Write(
                std::cout,
                "[SERVER] 已请求取消当前任务。\n");
        } else {
            rpc::console::Write(
                std::cout,
                "[SERVER] 当前没有可取消的任务。\n");
        }
        return;
    case ConsoleCommandKind::SendInput:
        if (state.commands.SendInput(
                selectedClientId,
                command.taskId,
                command.input)) {
            rpc::console::Write(
                std::cout,
                "[SERVER] 输入已排队，将在客户端心跳时发送。\n");
        } else {
            rpc::console::Write(
                std::cerr,
                "[SERVER] 任务不存在、已经取消，或输入过长。\n");
        }
        return;
    case ConsoleCommandKind::RunCommand:
        SubmitCommand(state, selectedClientId, command);
        return;
    case ConsoleCommandKind::Invalid:
        rpc::console::Write(
            std::cerr,
            "[SERVER] ",
            command.error,
            '\n');
        return;
    case ConsoleCommandKind::Help:
        if (selectedClientId.empty()) {
            PrintOuterHelp();
        } else {
            PrintInnerHelp();
        }
        return;
    }
}

void CommandInputLoop(ServerState* state) {
    rpc::console::Write(
        std::cout,
        "[SERVER] 等待客户端连接...\n");
    std::string selectedClientId;

    while (true) {
        char buffer[4096] = {};
        if (selectedClientId.empty()) {
            rpc::console::Write(
                std::cout,
                "\nRPC-Async-Client > ");
        } else {
            PrintClientPrompt(selectedClientId);
        }

        if (!fgets(buffer, sizeof(buffer), stdin)) {
            clearerr(stdin);
            Sleep(50);
            continue;
        }

        std::string input(buffer);
        const auto end = input.find_last_not_of(" \n\r\t");
        if (end == std::string::npos) {
            input.clear();
        } else {
            input.erase(end + 1);
        }

        const ConsoleCommand command =
            ParseConsoleCommand(input, !selectedClientId.empty());
        HandleCommand(*state, selectedClientId, command);
    }
}

}  // namespace

ServerEvents MakeConsoleEvents() {
    return {
        [](const ClientState& client) {
            rpc::console::Write(
                std::cout,
                "\n[SUCCESS] 客户端上线: [",
                client.sessionIndex,
                "] ",
                server_console::SanitizeText(client.id),
                '\n');
        },
        server_console::PrintCommandEvent,
    };
}

void StartConsoleThreads(ServerState& state) {
    std::thread(WatchdogLoop, &state).detach();
    std::thread(CommandInputLoop, &state).detach();
}
