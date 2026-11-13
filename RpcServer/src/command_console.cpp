#define _CRT_SECURE_NO_WARNINGS

#include "command_console.h"

#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "client_registry.h"
#include "diag_log.h"
#include "transport_config.h"

namespace {

void PrintPrompt(const ServerState& state) {
    if (!state.inCommandMode.load()) {
        DEBUG_LOG("\nRPC-Remote-Shell > ");
    }
}

void WatchdogLoop(ServerState* state) {
    while (true) {
        Sleep(1000);
        const ULONGLONG now = GetTickCount64();
        const std::vector<std::shared_ptr<ClientState>> removedClients =
            RemoveTimedOutClients(*state, now, rpcconfig::kClientTimeoutMs);

        for (const auto& client : removedClients) {
            DEBUG_ERROR(
                "\n[WARNING] 客户端 [",
                client->sessionIndex,
                "] ",
                client->id,
                " 断开连接 (超时>",
                rpcconfig::kClientTimeoutMs,
                "ms)\n");
        }

        if (!removedClients.empty()) {
            PrintPrompt(*state);
        }
    }
}

void PrintClientList(ServerState& state) {
    const std::vector<std::shared_ptr<ClientState>> clients = SnapshotClients(state);
    DEBUG_LOG("\n--- 当前连接的客户端 ---\n");
    if (clients.empty()) {
        DEBUG_LOG("无连接\n");
    } else {
        for (const auto& client : clients) {
            DEBUG_LOG(
                '[',
                client->sessionIndex,
                "] ID: ",
                client->id,
                '\n');
        }
    }
    DEBUG_LOG("------------------------\n");
}

std::shared_ptr<ClientState> ResolveClient(ServerState& state, const std::string& target) {
    const bool numeric = !target.empty() && std::all_of(
        target.begin(),
        target.end(),
        [](unsigned char c) { return std::isdigit(c) != 0; });

    if (numeric) {
        return FindClientBySessionIndex(state, std::atoi(target.c_str()));
    }

    return FindClientById(state, target);
}

void EnterClientCommandMode(ServerState& state, const std::shared_ptr<ClientState>& client) {
    ActivateClient(state, client->id);
    client->EnqueueCommand("echo.");
}

void HandleOuterCommand(ServerState& state, const std::string& command) {
    if (command.empty()) {
        return;
    }

    if (command == "exit") {
        exit(0);
    }

    if (command == "list") {
        PrintClientList(state);
        return;
    }

    if (command.rfind("cmd ", 0) == 0) {
        std::string target = command.substr(4);
        target.erase(0, target.find_first_not_of(" \t"));

        const std::shared_ptr<ClientState> client = ResolveClient(state, target);
        if (client == nullptr) {
            DEBUG_ERROR(
                "[SERVER] 未找到客户端 ID 或序号: ",
                target,
                '\n');
            return;
        }

        EnterClientCommandMode(state, client);
        return;
    }

    DEBUG_LOG(
        "[SERVER] 可用指令:\n"
        "  list          - 列出所有客户端\n"
        "  cmd <id/序号> - 切换到指定客户端\n"
        "  exit          - 退出\n");
}

void HandleInnerCommand(ServerState& state, std::string command) {
    if (command == "exit") {
        ExitCommandMode(state);
        return;
    }

    if (command.empty()) {
        command = "echo.";
    }

    const std::string activeClientId = GetActiveClientId(state);
    const std::shared_ptr<ClientState> client = FindClientById(state, activeClientId);
    if (client == nullptr) {
        DEBUG_ERROR("\n[WARNING] 客户端已断开。\n");
        ExitCommandMode(state);
        return;
    }

    client->EnqueueCommand(command);
    if (!client->WaitForCommandCompletion()) {
        DEBUG_ERROR("\n[WARNING] 客户端执行期间已断开。\n");
        ExitCommandMode(state);
    }
}

void CommandInputLoop(ServerState* state) {
    DEBUG_LOG("[SERVER] 等待客户端连接...\n");

    while (true) {
        char buffer[256] = {};
        PrintPrompt(*state);

        if (!fgets(buffer, sizeof(buffer), stdin)) {
            clearerr(stdin);
            Sleep(50);
            continue;
        }

        std::string command(buffer);
        const size_t end = command.find_last_not_of(" \n\r\t");
        if (end == std::string::npos) {
            command.clear();
        } else {
            command.erase(end + 1);
        }

        if (!state->inCommandMode.load()) {
            HandleOuterCommand(*state, command);
        } else {
            HandleInnerCommand(*state, command);
        }
    }
}

}  // namespace

void StartConsoleThreads(ServerState& state) {
    std::thread(WatchdogLoop, &state).detach();
    std::thread(CommandInputLoop, &state).detach();
}
