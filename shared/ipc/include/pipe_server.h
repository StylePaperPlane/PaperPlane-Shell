#pragma once

#include <memory>
#include <string>

#include "server_control.h"
#include "pipe_config.h"

namespace server_ipc {

// The sink must outlive RpcServerCore::Stop(). IPC shutdown never stops Core.
class PipeServer final : public ServerEventSink {
public:
    explicit PipeServer(ServerControl& control);
    ~PipeServer() override;
    bool Start(const std::string& pipeName);
    void Stop();
    unsigned long LastError() const;
    void OnClientConnected(const ServerClientSnapshot& client) override;
    void OnClientDisconnected(const ServerClientSnapshot& client) override;
    void OnClientStateChanged(const ServerClientSnapshot& client) override;
    void OnCommandEvent(int sessionIndex, const AsyncCommandEvent& event) override;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace server_ipc
