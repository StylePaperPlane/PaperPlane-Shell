#pragma once

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "server_control.h"
#include "server_event_sink.h"

class ConsoleHost final : public ServerEventSink {
public:
    explicit ConsoleHost(ServerControl& control);

    int Run(class ConsoleInput& input);
    bool HandleInterrupt();

    void OnClientConnected(const ServerClientSnapshot& client) override;
    void OnClientDisconnected(const ServerClientSnapshot& client) override;
    void OnClientStateChanged(const ServerClientSnapshot& client) override;
    void OnCommandEvent(
        int sessionIndex,
        const AsyncCommandEvent& event) override;

private:
    void HandleCommand(const struct ConsoleCommand& command);
    void PrintClientList() const;
    void PrintStatus() const;
    void PrintPrompt() const;
    void ClearPrompt() const;
    bool HasActiveTask() const;
    std::optional<ServerClientSnapshot> SelectedClient() const;
    std::string SelectedClientId() const;
    std::optional<ServerClientSnapshot> ResolveClient(
        const std::string& target) const;

    ServerControl& control_;
    mutable std::mutex selectedMutex_;
    std::optional<ServerClientSnapshot> selectedClient_;
    std::atomic<bool> waitingForInput_{false};
    mutable std::atomic<bool> promptVisible_{false};
};
