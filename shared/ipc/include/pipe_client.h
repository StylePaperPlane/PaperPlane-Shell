#pragma once

#include <memory>
#include <string>

#include "server_control.h"
#include "pipe_config.h"

namespace server_ipc {

// Reusable by console and native WinUI hosts. No RPC engine is linked into a host.
// Callbacks are serialized on a background thread; marshal to the UI as needed.
// They may call ServerControl methods, but must not call Connect/Disconnect.
// The sink must remain alive until Disconnect returns. Recreate after disconnect.
// Transport/protocol errors throw std::runtime_error; requests are never replayed.
class PipeClient final : public ServerControl {
public:
    PipeClient();
    ~PipeClient() override;
    void Connect(const std::string& pipeName, ServerEventSink& sink);
    void Disconnect();
    bool IsConnected() const;

    std::vector<ServerClientSnapshot> Clients() const override;
    std::optional<ServerTaskSnapshot> TaskStatus(std::string_view clientId) const override;
    SubmitCommandResult SubmitCommand(std::string_view clientId, std::string_view command,
        std::optional<std::uint32_t> timeoutSeconds) override;
    bool CancelCommand(std::string_view clientId) override;
    bool ResizeTerminal(std::string_view clientId, TerminalSize size) override;
    bool SendInput(std::string_view clientId, std::string_view taskId, std::string text) override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace server_ipc
