#pragma once

#include <Windows.h>

#include <memory>
#include <string>

#include "server_control.h"

struct RpcServerCoreOptions {
    std::string endpoint;
};

class RpcServerCore final : public ServerControl {
public:
    RpcServerCore(
        RpcServerCoreOptions options);
    ~RpcServerCore() override;

    RpcServerCore(const RpcServerCore&) = delete;
    RpcServerCore& operator=(const RpcServerCore&) = delete;

    // Start may be called once. Stop is idempotent and waits for listener and
    // watchdog shutdown before returning.
    bool Start(ServerEventSink& eventSink);
    void Stop();
    bool IsRunning() const;
    DWORD LastError() const;

    std::vector<ServerClientSnapshot> Clients() const override;
    std::optional<ServerTaskSnapshot> TaskStatus(
        std::string_view clientId) const override;
    SubmitCommandResult SubmitCommand(
        std::string_view clientId,
        std::string_view command,
        std::optional<std::uint32_t> timeoutSeconds) override;
    bool CancelCommand(std::string_view clientId) override;
    bool ResizeTerminal(std::string_view clientId, TerminalSize size) override;
    bool SendInput(
        std::string_view clientId,
        std::string_view taskId,
        std::string text) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
